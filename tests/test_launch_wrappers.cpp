// Tests for the launch wrappers (core/src/launch_wrappers.cpp): order, each tool off or missing, one HUD, one frame
// limiter, gamescope FSR instead of Wine's, and the user's own variables winning.
#include <algorithm>
#include <set>
#include <string>
#include <vector>

#include "check.h"
#include "rancha/gaming_settings.h"
#include "rancha/launch_wrappers.h"
#include "rancha/wine.h"

using rancha::FpsLimiter;
using rancha::WrappedLaunch;
using rancha::WrapperOptions;
using rancha::WrapperTools;

namespace {

WrappedLaunch game() {
  WrappedLaunch inner;
  inner.command = "/usr/bin/umu-run";
  inner.args = {"/games/a/game.exe", "-windowed"};
  inner.env = {{"WINEPREFIX", "/p"}, {"DXVK_HUD", "fps"}, {"WINE_FULLSCREEN_FSR", "1"},
               {"WINE_FULLSCREEN_FSR_STRENGTH", "2"}};
  return inner;
}

WrapperTools all() { return {"/usr/bin/gamescope", "/usr/bin/mangohud", "/usr/bin/gamemoderun"}; }

std::vector<std::string> argv(const WrappedLaunch& l) {
  std::vector<std::string> out{l.command};
  out.insert(out.end(), l.args.begin(), l.args.end());
  return out;
}

bool has(const WrappedLaunch& l, const std::string& key) { return l.env.count(key) > 0; }
bool hasArg(const WrappedLaunch& l, const std::string& arg) {
  return std::find(l.args.begin(), l.args.end(), arg) != l.args.end();
}

}  // namespace

void testLaunchWrappers() {
  // Nothing on: the game's own command, untouched (umu stays where it was, nothing forced).
  {
    const WrappedLaunch l = rancha::wrapLaunch(game(), {}, WrapperOptions{}, all(), true, false, 2);
    CHECK((argv(l) == std::vector<std::string>{"/usr/bin/umu-run", "/games/a/game.exe", "-windowed"}));
    CHECK(l.env.at("DXVK_HUD") == "fps");
    CHECK(!has(l, "DXVK_FRAME_RATE") && !has(l, "MANGOHUD_CONFIG"));
    CHECK(l.notes.empty());
  }
  // Everything on: gamescope, the user's wrapper, MangoHud, GameMode, the game, in that order.
  {
    WrapperOptions o;
    o.gamescope = true;
    o.gamescopeWidth = 2560;
    o.gamescopeHeight = 1440;
    o.mangohud = true;
    o.gamemode = true;
    o.wrappers = "obs-gamecapture --flag";
    const WrappedLaunch l = rancha::wrapLaunch(game(), {}, o, all(), true, false, 2);
    CHECK((argv(l) == std::vector<std::string>{"/usr/bin/gamescope", "-W", "2560", "-H", "1440", "-f", "--",
                                               "obs-gamecapture", "--flag", "/usr/bin/mangohud",
                                               "/usr/bin/gamemoderun", "/usr/bin/umu-run", "/games/a/game.exe",
                                               "-windowed"}));
    CHECK(!has(l, "DXVK_HUD"));  // one overlay: MangoHud's
    CHECK(l.notes.empty());
  }
  // Tools that aren't installed are skipped with a note, and the game still starts.
  {
    WrapperOptions o;
    o.gamescope = o.mangohud = o.gamemode = true;
    const WrappedLaunch l = rancha::wrapLaunch(game(), {}, o, WrapperTools{}, true, false, 2);
    CHECK((argv(l) == std::vector<std::string>{"/usr/bin/umu-run", "/games/a/game.exe", "-windowed"}));
    CHECK(l.env.at("DXVK_HUD") == "fps");
    CHECK(l.notes.size() == 3);
  }
  // Frame limit, automatic: gamescope when it runs, else MangoHud when it shows, else DXVK, else MangoHud hidden.
  {
    WrapperOptions o;
    o.fpsLimit = 60;
    o.gamescope = o.mangohud = true;
    const WrappedLaunch l = rancha::wrapLaunch(game(), {}, o, all(), true, false, 2);
    CHECK(hasArg(l, "-r"));
    CHECK(!has(l, "DXVK_FRAME_RATE") && !has(l, "VKD3D_FRAME_RATE") && !has(l, "MANGOHUD_CONFIG"));
  }
  {
    WrapperOptions o;
    o.fpsLimit = 60;
    o.mangohud = true;
    const WrappedLaunch l = rancha::wrapLaunch(game(), {}, o, all(), true, false, 2);
    CHECK(l.env.at("MANGOHUD_CONFIG") == "fps_limit=60");
    CHECK(!has(l, "DXVK_FRAME_RATE"));
  }
  {
    WrapperOptions o;
    o.fpsLimit = 60;
    const WrappedLaunch l = rancha::wrapLaunch(game(), {}, o, all(), true, false, 2);
    CHECK(l.env.at("DXVK_FRAME_RATE") == "60" && l.env.at("VKD3D_FRAME_RATE") == "60");
    CHECK(l.command == "/usr/bin/umu-run" && !has(l, "MANGOHUD_CONFIG"));
    CHECK(l.env.at("DXVK_HUD") == "fps");
  }
  {
    // A native game (no Wine): MangoHud loaded only to limit, overlay hidden.
    WrapperOptions o;
    o.fpsLimit = 144;
    WrappedLaunch native;
    native.command = "/games/native/run.sh";
    const WrappedLaunch l = rancha::wrapLaunch(native, {}, o, all(), false, false, 2);
    CHECK((argv(l) == std::vector<std::string>{"/usr/bin/mangohud", "/games/native/run.sh"}));
    CHECK(l.env.at("MANGOHUD_CONFIG") == "no_display,fps_limit=144");
    CHECK(!has(l, "DXVK_FRAME_RATE"));
  }
  {
    // Nothing can limit: no limit at all, and a note.
    WrapperOptions o;
    o.fpsLimit = 60;
    WrappedLaunch native;
    native.command = "/games/native/run.sh";
    const WrappedLaunch l = rancha::wrapLaunch(native, {}, o, WrapperTools{}, false, false, 2);
    CHECK(argv(l).size() == 1 && l.env.empty() && l.notes.size() == 1);
  }
  // A chosen limiter that can't apply falls back to automatic; one that can is used even when another is around.
  {
    WrapperOptions o;
    o.fpsLimit = 60;
    o.limiter = FpsLimiter::Gamescope;  // gamescope is off for this game
    const auto limit = rancha::resolveFrameLimit(o, all(), true);
    CHECK(limit && limit->by == FpsLimiter::Dxvk);
    o.gamescope = true;
    o.mangohud = true;
    o.limiter = FpsLimiter::Dxvk;
    const WrappedLaunch l = rancha::wrapLaunch(game(), {}, o, all(), true, false, 2);
    CHECK(!hasArg(l, "-r"));
    CHECK(l.env.at("DXVK_FRAME_RATE") == "60" && !has(l, "MANGOHUD_CONFIG"));
  }
  // Out-of-range limits and sizes are ignored.
  {
    WrapperOptions o;
    o.fpsLimit = -5;
    CHECK(!rancha::resolveFrameLimit(o, all(), true));
    o.fpsLimit = rancha::kMaxFpsLimit + 1;
    CHECK(!rancha::resolveFrameLimit(o, all(), true));
    o.fpsLimit = 0;
    o.gamescope = true;
    o.gamescopeWidth = 1920;  // no height: no size at all
    o.gamescopeFullscreen = false;
    const WrappedLaunch l = rancha::wrapLaunch(game(), {}, o, all(), true, false, 2);
    CHECK((argv(l) == std::vector<std::string>{"/usr/bin/gamescope", "--", "/usr/bin/umu-run", "/games/a/game.exe",
                                               "-windowed"}));
  }
  // FSR inside gamescope: gamescope's FSR, Wine's off, so the picture is never upscaled twice.
  {
    WrapperOptions o;
    o.gamescope = true;
    o.gamescopeFullscreen = false;
    o.gamescopeArgs = "--adaptive-sync -- ignored";
    const WrappedLaunch l = rancha::wrapLaunch(game(), {}, o, all(), true, true, 3);
    CHECK((argv(l) == std::vector<std::string>{"/usr/bin/gamescope", "-F", "fsr", "--fsr-sharpness", "12",
                                               "--adaptive-sync", "--", "/usr/bin/umu-run", "/games/a/game.exe",
                                               "-windowed"}));
    CHECK(l.env.at("WINE_FULLSCREEN_FSR") == "0" && !has(l, "WINE_FULLSCREEN_FSR_STRENGTH"));
  }
  // The user's own variables win.
  {
    WrapperOptions o;
    o.fpsLimit = 90;
    o.mangohud = true;
    WrappedLaunch inner = game();
    inner.env["MANGOHUD_CONFIG"] = "position=top-right";
    inner.env["DXVK_FRAME_RATE"] = "30";
    const std::set<std::string> mine{"MANGOHUD_CONFIG", "DXVK_FRAME_RATE", "DXVK_HUD"};
    const WrappedLaunch l = rancha::wrapLaunch(inner, mine, o, all(), true, false, 2);
    CHECK(l.env.at("MANGOHUD_CONFIG") == "position=top-right,fps_limit=90");
    CHECK(l.env.at("DXVK_FRAME_RATE") == "30");
    CHECK(l.env.at("DXVK_HUD") == "fps");
    CHECK(l.notes.size() == 1);  // their DXVK_FRAME_RATE also limits
  }
  // The real Wine launch: wrappers around umu-run, the user's variables kept, nothing when the tools are missing.
  {
    rancha::WineBuild proton;
    proton.bin = "/c/GE-Proton9/proton";
    proton.kind = rancha::WineKind::Proton;
    rancha::WineOptions options;
    options.showFps = true;
    options.env = {{"DXVK_FRAME_RATE", "30"}};
    options.wrappers.gamemode = true;
    options.wrappers.mangohud = true;
    options.wrappers.fpsLimit = 60;
    const rancha::WineLaunch l =
        rancha::buildWineLaunch("/g/game.exe", proton, options, "/p", "/steam", "/u/umu-run", all());
    CHECK(l.command == "/usr/bin/mangohud");
    CHECK((l.args == std::vector<std::string>{"/usr/bin/gamemoderun", "/u/umu-run", "/g/game.exe"}));
    CHECK(l.env.at("MANGOHUD_CONFIG") == "fps_limit=60" && !l.env.count("DXVK_HUD"));
    CHECK(l.env.at("DXVK_FRAME_RATE") == "30");  // theirs
    CHECK(l.env.at("GAMEID") == "umu-0");
    // umu off: Proton directly, still wrapped.
    options.useUmu = false;
    const rancha::WineLaunch direct = rancha::buildWineLaunch("/g/game.exe", proton, options, "/p", "/steam", "", all());
    CHECK((direct.args == std::vector<std::string>{"/usr/bin/gamemoderun", "/c/GE-Proton9/proton",
                                                   "waitforexitandrun", "/g/game.exe"}));
    // No tools installed (and on Windows): exactly the launch from before, plus notes.
    const rancha::WineLaunch bare = rancha::buildWineLaunch("/g/game.exe", proton, options, "/p", "/steam", "");
    CHECK(bare.command == "/c/GE-Proton9/proton" && bare.env.at("DXVK_HUD") == "fps");
    CHECK(bare.notes.size() == 2);
  }
  // gaming.json keeps the wrapper choices, refuses bad values, and old files without them still load.
  {
    const nlohmann::json raw = nlohmann::json::parse(R"({"defaults": {"wrappers": {
        "gamescope": true, "gamescopeWidth": 2560, "gamescopeHeight": 99999, "mangohud": "yes",
        "gamemode": true, "fpsLimit": 5000, "limiter": "mangohud", "wrappers": "obs-gamecapture"}}})");
    const rancha::GamingSettings s = rancha::sanitizeGaming(raw);
    const WrapperOptions& w = s.defaults.wrappers;
    CHECK(w.gamescope && w.gamemode && !w.mangohud);
    CHECK(w.gamescopeWidth == 2560 && w.gamescopeHeight == rancha::kMaxGamescopeSize);
    CHECK(w.fpsLimit == rancha::kMaxFpsLimit && w.limiter == FpsLimiter::MangoHud);
    CHECK(w.wrappers == "obs-gamecapture" && w.gamescopeFullscreen);
    const rancha::GamingSettings again = rancha::sanitizeGaming(nlohmann::json::parse(rancha::toJson(s).dump()));
    CHECK(again.defaults.wrappers == w);
    const rancha::GamingSettings old = rancha::sanitizeGaming(nlohmann::json::parse(R"({"defaults": {"esync": false}})"));
    CHECK(old.defaults.wrappers == WrapperOptions{});
  }
  // HDR: gamescope gets --hdr-enabled once, unless the user already put it in gamescopeArgs.
  {
    WrapperOptions o;
    o.gamescope = true;
    o.gamescopeFullscreen = false;
    const WrappedLaunch l = rancha::wrapLaunch(game(), {}, o, all(), true, false, 2, true);
    CHECK(hasArg(l, "--hdr-enabled"));
    CHECK(std::count(l.args.begin(), l.args.end(), "--hdr-enabled") == 1);
    // Not asked: never added.
    const WrappedLaunch off = rancha::wrapLaunch(game(), {}, o, all(), true, false, 2, false);
    CHECK(!hasArg(off, "--hdr-enabled"));
    // Already in gamescopeArgs: not repeated.
    o.gamescopeArgs = "--hdr-enabled --adaptive-sync";
    const WrappedLaunch theirs = rancha::wrapLaunch(game(), {}, o, all(), true, false, 2, true);
    CHECK(std::count(theirs.args.begin(), theirs.args.end(), "--hdr-enabled") == 1);
    CHECK(hasArg(theirs, "--adaptive-sync"));
    // Without gamescope there is nowhere for the flag to go.
    WrapperOptions noScope = o;
    noScope.gamescope = false;
    const WrappedLaunch plain = rancha::wrapLaunch(game(), {}, noScope, all(), true, false, 2, true);
    CHECK(!hasArg(plain, "--hdr-enabled"));
  }
  // Limiter names.
  CHECK(rancha::fpsLimiterFromName("mangohud") == FpsLimiter::MangoHud);
  CHECK(rancha::fpsLimiterFromName("bogus") == FpsLimiter::Auto);
  CHECK(std::string(rancha::fpsLimiterName(FpsLimiter::Gamescope)) == "gamescope");
}
