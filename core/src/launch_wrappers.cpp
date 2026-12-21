// LAUNCH WRAPPERS (see rancha/launch_wrappers.h).
#include "rancha/launch_wrappers.h"

#include <algorithm>
#include <iterator>
#include <utility>

#include "rancha/launch.h"  // tokenize

namespace rancha {
namespace {

bool validFps(int fps) { return fps > 0 && fps <= kMaxFpsLimit; }
bool validSize(int size) { return size > 0 && size <= kMaxGamescopeSize; }

bool can(FpsLimiter by, const WrapperOptions& options, const WrapperTools& tools, bool wine) {
  switch (by) {
    case FpsLimiter::Gamescope: return options.gamescope && !tools.gamescope.empty();
    case FpsLimiter::MangoHud: return !tools.mangohud.empty();
    case FpsLimiter::Dxvk: return wine;
    case FpsLimiter::Auto: return false;
  }
  return false;
}

/// Sets `key` unless the user set it themselves.
void put(std::map<std::string, std::string>& env, const std::set<std::string>& userKeys, const std::string& key,
         const std::string& value) {
  if (!userKeys.count(key)) env[key] = value;
}

}  // namespace

FpsLimiter fpsLimiterFromName(const std::string& name) {
  if (name == "gamescope") return FpsLimiter::Gamescope;
  if (name == "mangohud") return FpsLimiter::MangoHud;
  if (name == "dxvk") return FpsLimiter::Dxvk;
  return FpsLimiter::Auto;
}

const char* fpsLimiterName(FpsLimiter limiter) {
  switch (limiter) {
    case FpsLimiter::Gamescope: return "gamescope";
    case FpsLimiter::MangoHud: return "mangohud";
    case FpsLimiter::Dxvk: return "dxvk";
    case FpsLimiter::Auto: return "auto";
  }
  return "auto";
}

std::optional<FrameLimit> resolveFrameLimit(const WrapperOptions& options, const WrapperTools& tools, bool wine,
                                            std::vector<std::string>* notes) {
  if (!validFps(options.fpsLimit)) return std::nullopt;
  const bool hudShown = options.mangohud && !tools.mangohud.empty();
  FrameLimit limit;
  limit.fps = options.fpsLimit;
  if (options.limiter != FpsLimiter::Auto) {
    if (can(options.limiter, options, tools, wine)) {
      limit.by = options.limiter;
      limit.hiddenHud = limit.by == FpsLimiter::MangoHud && !hudShown;
      return limit;
    }
    if (notes) {
      notes->push_back(std::string("Frame limit: ") + fpsLimiterName(options.limiter) +
                       " can't limit this game, so Rancha picked another limiter.");
    }
  }
  // Automatic: gamescope when the game runs in it, else MangoHud when it shows, else DXVK for a Windows game, else
  // MangoHud loaded hidden (the only limiter a native game has).
  if (can(FpsLimiter::Gamescope, options, tools, wine)) {
    limit.by = FpsLimiter::Gamescope;
  } else if (hudShown) {
    limit.by = FpsLimiter::MangoHud;
  } else if (wine) {
    limit.by = FpsLimiter::Dxvk;
  } else if (!tools.mangohud.empty()) {
    limit.by = FpsLimiter::MangoHud;
    limit.hiddenHud = true;
  } else {
    if (notes) notes->push_back("Frame limit: nothing can limit this game (install MangoHud or gamescope).");
    return std::nullopt;
  }
  return limit;
}

WrappedLaunch wrapLaunch(WrappedLaunch inner, const std::set<std::string>& userKeys, const WrapperOptions& options,
                         const WrapperTools& tools, bool wine, bool fsr, int fsrStrength, bool hdr) {
  WrappedLaunch out;
  out.env = std::move(inner.env);
  out.notes = std::move(inner.notes);

  const std::optional<FrameLimit> limit = resolveFrameLimit(options, tools, wine, &out.notes);
  const bool useGamescope = options.gamescope && !tools.gamescope.empty();
  const bool hudShown = options.mangohud && !tools.mangohud.empty();
  const bool hudHidden = limit && limit->hiddenHud;
  const bool useMangohud = hudShown || hudHidden;
  const bool useGamemode = options.gamemode && !tools.gamemode.empty();
  if (options.gamescope && !useGamescope) out.notes.push_back("gamescope is on for this game but isn't installed.");
  if (options.mangohud && !hudShown) out.notes.push_back("MangoHud is on for this game but isn't installed.");
  if (options.gamemode && !useGamemode) out.notes.push_back("GameMode is on for this game but isn't installed.");

  // ---- the variables each tool reads
  if (hudShown) {
    // One overlay: MangoHud's FPS counter replaces DXVK's own (the "Show FPS" option), unless the user set DXVK_HUD.
    if (!userKeys.count("DXVK_HUD")) out.env.erase("DXVK_HUD");
  }
  if (useMangohud) {
    std::string config;
    if (hudHidden) config = "no_display";
    if (limit && limit->by == FpsLimiter::MangoHud) {
      if (!config.empty()) config += ',';
      config += "fps_limit=" + std::to_string(limit->fps);
    }
    if (!userKeys.count("MANGOHUD_CONFIG")) {
      if (!config.empty()) out.env["MANGOHUD_CONFIG"] = config;
    } else if (limit && limit->by == FpsLimiter::MangoHud) {
      // The user's MangoHud settings stay; the limit is added only when they didn't set one.
      std::string& mine = out.env["MANGOHUD_CONFIG"];
      if (mine.find("fps_limit") == std::string::npos) {
        if (!mine.empty()) mine += ',';
        mine += "fps_limit=" + std::to_string(limit->fps);
      }
    }
  }
  if (limit && limit->by == FpsLimiter::Dxvk) {
    put(out.env, userKeys, "DXVK_FRAME_RATE", std::to_string(limit->fps));
    put(out.env, userKeys, "VKD3D_FRAME_RATE", std::to_string(limit->fps));
  }
  if (limit && limit->by != FpsLimiter::Dxvk &&
      (userKeys.count("DXVK_FRAME_RATE") || userKeys.count("VKD3D_FRAME_RATE"))) {
    out.notes.push_back("Frame limit: your own DXVK_FRAME_RATE/VKD3D_FRAME_RATE also limits this game.");
  }
  const bool gamescopeFsr = useGamescope && fsr;
  if (gamescopeFsr) {
    // gamescope upscales the whole window; Wine's FSR on top of it would upscale twice.
    put(out.env, userKeys, "WINE_FULLSCREEN_FSR", "0");
    if (!userKeys.count("WINE_FULLSCREEN_FSR_STRENGTH")) out.env.erase("WINE_FULLSCREEN_FSR_STRENGTH");
  }

  // ---- the command, outermost first: gamescope, the user's wrappers, MangoHud, GameMode, the game
  std::vector<std::string> argv;
  if (useGamescope) {
    argv.push_back(tools.gamescope);
    if (validSize(options.gamescopeWidth) && validSize(options.gamescopeHeight)) {
      argv.insert(argv.end(), {"-W", std::to_string(options.gamescopeWidth), "-H",
                               std::to_string(options.gamescopeHeight)});
    }
    if (validSize(options.gamescopeGameWidth) && validSize(options.gamescopeGameHeight)) {
      argv.insert(argv.end(), {"-w", std::to_string(options.gamescopeGameWidth), "-h",
                               std::to_string(options.gamescopeGameHeight)});
    }
    if (options.gamescopeFullscreen) argv.push_back("-f");
    const std::vector<std::string> extra = tokenize(options.gamescopeArgs);
    if (hdr && std::find(extra.begin(), extra.end(), "--hdr-enabled") == extra.end())
      argv.push_back("--hdr-enabled");
    if (limit && limit->by == FpsLimiter::Gamescope) argv.insert(argv.end(), {"-r", std::to_string(limit->fps)});
    if (gamescopeFsr) {
      // Wine's strength 0 (sharpest) - 5 maps onto gamescope's sharpness 0 (sharpest) - 20.
      const int strength = std::clamp(fsrStrength, 0, 5);
      argv.insert(argv.end(), {"-F", "fsr", "--fsr-sharpness", std::to_string(strength * 4)});
    }
    for (const std::string& word : extra) {
      if (word == "--") break;  // the separator is Rancha's; anything after it would land before the game
      argv.push_back(word);
    }
    argv.push_back("--");
  }
  for (std::string& word : tokenize(options.wrappers)) argv.push_back(std::move(word));
  if (useMangohud) argv.push_back(tools.mangohud);
  if (useGamemode) argv.push_back(tools.gamemode);
  argv.push_back(std::move(inner.command));
  for (std::string& arg : inner.args) argv.push_back(std::move(arg));

  out.command = std::move(argv.front());
  out.args.assign(std::make_move_iterator(argv.begin() + 1), std::make_move_iterator(argv.end()));
  return out;
}

}  // namespace rancha
