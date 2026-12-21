// Tests for Linux gaming (core/src/wine.cpp): finding Wine/Proton builds, umu-run, prefixes and the launch itself.
#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "rancha/wine.h"

using rancha::WineBuild;
using rancha::WineFs;
using rancha::WineKind;
using rancha::WineOptions;
using rancha::WineSource;

namespace {

/// A file system in memory. A link maps one folder onto another, like a symlink.
struct FakeFs {
  std::map<std::string, std::vector<std::string>> folders;  // folder -> the folders inside it
  std::set<std::string> files;
  std::vector<std::pair<std::string, std::string>> links;  // link -> target

  std::string resolve(const std::string& path) const {
    for (const auto& [from, to] : links) {
      if (path == from) return to;
      if (path.size() > from.size() && path.compare(0, from.size(), from) == 0 && path[from.size()] == '/') {
        return to + path.substr(from.size());
      }
    }
    return path;
  }
  WineFs make() const {
    WineFs fs;
    fs.folders = [this](const std::string& dir) {
      const auto it = folders.find(resolve(dir));
      return it == folders.end() ? std::vector<std::string>{} : it->second;
    };
    fs.isFile = [this](const std::string& path) { return files.count(resolve(path)) > 0; };
    fs.canonical = [this](const std::string& path) { return resolve(path); };
    return fs;
  }
};

std::string envOf(const rancha::EnvVars& env, const std::string& key) {
  const auto it = env.find(key);
  return it == env.end() ? std::string("<none>") : it->second;
}

void testVersionCompare() {
  using rancha::versionCompare;
  CHECK(versionCompare("GE-Proton10-2", "GE-Proton9-27") > 0);
  CHECK(versionCompare("GE-Proton9-27", "GE-Proton10-2") < 0);
  CHECK(versionCompare("GE-Proton-latest", "GE-Proton10-2") > 0);
  CHECK(versionCompare("proton-cachyos-10.0", "Proton-CachyOS-9.0") > 0);
  CHECK(versionCompare("wine-9.0", "wine-09.0") == 0);
  CHECK(versionCompare("a", "ab") < 0);
}

void testHost() {
  const auto plain = rancha::wineHost("/h", "", "", "");
  CHECK(plain.dataHome == "/h/.local/share");
  CHECK(plain.configHome == "/h/.config");
  CHECK(plain.toolsFolder == "/h/.local/share/rancha/tools");
  CHECK(rancha::defaultPrefixesFolder(plain) == "/h/.local/share/rancha/prefixes");
  const auto relative = rancha::wineHost("/h", "relative/data", "conf", "");
  CHECK(relative.dataHome == "/h/.local/share");  // XDG values must be absolute
  CHECK(relative.configHome == "/h/.config");
  const auto xdg = rancha::wineHost("/h", "/x/data", "/x/conf", "");
  CHECK(xdg.toolsFolder == "/x/data/rancha/tools");
  CHECK(xdg.configHome == "/x/conf");
  CHECK(rancha::defaultPrefixesFolder(xdg) == "/x/data/rancha/prefixes");

  const auto compat = rancha::steamCompatDirs("/h", " ~/protons : /opt/p ::");
  CHECK(std::find(compat.begin(), compat.end(), "/h/protons") != compat.end());
  CHECK(std::find(compat.begin(), compat.end(), "/opt/p") != compat.end());
  CHECK(compat.size() == 9);
  CHECK(compat.front() == "/h/.steam/root/compatibilitytools.d");
  CHECK(compat.back() == "/usr/local/share/steam/compatibilitytools.d");
  const auto steam = rancha::linuxSteamDirs("/h");
  CHECK(steam.size() == 7);
  CHECK(steam.front() == "/h/.steam/steam");
}

FakeFs sampleFs() {
  FakeFs fake;
  const std::string tools = "/h/.local/share/rancha/tools/proton";
  fake.folders[tools] = {"GE-Proton9-27", "GE-Proton10-2", "broken"};
  fake.files.insert(tools + "/GE-Proton9-27/proton");
  fake.files.insert(tools + "/GE-Proton10-2/proton");

  // ~/.steam/steam is a link to ~/.local/share/Steam: the same builds are reached twice.
  fake.links.emplace_back("/h/.steam/steam", "/h/.local/share/Steam");
  const std::string compat = "/h/.local/share/Steam/compatibilitytools.d";
  fake.folders[compat] = {"GE-Proton10-2", "UMU-Latest"};
  fake.files.insert(compat + "/GE-Proton10-2/proton");
  fake.files.insert(compat + "/UMU-Latest/proton");
  const std::string common = "/h/.local/share/Steam/steamapps/common";
  fake.folders[common] = {"Proton 9.0"};
  fake.files.insert(common + "/Proton 9.0/proton");

  const std::string lutris = "/h/.local/share/lutris/runners/wine";
  fake.folders[lutris] = {"wine-ge-8-26", "no-server"};
  fake.files.insert(lutris + "/wine-ge-8-26/bin/wine");
  fake.files.insert(lutris + "/wine-ge-8-26/bin/wineserver");
  fake.files.insert(lutris + "/no-server/bin/wine64");

  fake.files.insert("/opt/mywine/bin/wine");
  fake.files.insert("/opt/mywine/bin/wineserver");
  fake.files.insert("/opt/myproton/proton");
  fake.files.insert("/usr/bin/wine");
  fake.files.insert("/usr/lib/wine/wineserver");
  return fake;
}

std::vector<WineBuild> discover(const WineFs& fs, bool showValve) {
  const auto host = rancha::wineHost("/h", "", "", "");
  const auto roots = rancha::linuxScanRoots(host, showValve, {"/opt/mywine/bin/wine", " /opt/myproton/proton ", "  "});
  auto found = rancha::scanWineBuilds(roots, fs);
  if (auto system = rancha::systemWineBuild("/usr/bin/wine", "wine-10.0 (Staging)\nmore\n", "", fs)) {
    found.push_back(*system);
  }
  return rancha::finalizeWineBuilds(std::move(found), fs);
}

void testDiscovery() {
  const FakeFs fake = sampleFs();
  const WineFs fs = fake.make();

  const auto system = rancha::systemWineBuild("/usr/bin/wine", "wine-10.0 (Staging)\n", "", fs);
  CHECK(system.has_value());
  CHECK(system && system->name == "wine-10.0 (Staging)");
  CHECK(system && system->wineserver == "/usr/lib/wine/wineserver");
  CHECK(system && system->source == WineSource::System);
  CHECK(!rancha::systemWineBuild("/usr/bin/wine", "  \n", "", fs).has_value());
  CHECK(!rancha::systemWineBuild("", "wine-10.0", "", fs).has_value());

  const auto builds = discover(fs, false);
  CHECK(builds.size() == 7);
  if (builds.size() == 7) {
    CHECK(builds[0].name == "GE-Proton10-2" && builds[0].source == WineSource::Rancha);
    CHECK(builds[1].name == "GE-Proton9-27" && builds[1].source == WineSource::Rancha);
    CHECK(builds[2].name == "GE-Proton10-2" && builds[2].source == WineSource::Steam);
    CHECK(builds[2].bin == "/h/.steam/steam/compatibilitytools.d/GE-Proton10-2/proton");
    CHECK(builds[3].bin == "/opt/myproton/proton" && builds[3].kind == WineKind::Proton);
    CHECK(builds[3].source == WineSource::Custom);
    CHECK(builds[4].name == "wine-ge-8-26" && builds[4].source == WineSource::Lutris);
    CHECK(builds[4].wineserver == "/h/.local/share/lutris/runners/wine/wine-ge-8-26/bin/wineserver");
    CHECK(builds[5].source == WineSource::System);
    CHECK(builds[6].bin == "/opt/mywine/bin/wine" && builds[6].kind == WineKind::Wine);
    CHECK(builds[6].wineserver == "/opt/mywine/bin/wineserver");

    CHECK(rancha::buildLabel(builds[0], builds) == "GE-Proton10-2 (Rancha)");
    CHECK(rancha::buildLabel(builds[2], builds) == "GE-Proton10-2 (Steam)");
    CHECK(rancha::buildLabel(builds[1], builds) == "GE-Proton9-27");

    CHECK(rancha::recommendedBuild(builds) == &builds[0]);
    CHECK(rancha::findBuild(builds, builds[5].bin) == &builds[5]);
    CHECK(rancha::findBuild(builds, "/nowhere") == nullptr);

    CHECK(rancha::pickBuild(builds, builds[2].bin, builds[5].bin) == &builds[2]);  // the game's own choice
    CHECK(rancha::pickBuild(builds, "/gone/proton", builds[5].bin) == nullptr);     // gone: the user is told
    CHECK(rancha::pickBuild(builds, "", builds[5].bin) == &builds[5]);              // the default choice
    CHECK(rancha::pickBuild(builds, "", "/gone/wine") == &builds[0]);              // else the recommended one
    CHECK(rancha::pickBuild(builds, "", "") == &builds[0]);
  }
  const auto hasName = [](const std::vector<WineBuild>& list, const std::string& name) {
    return std::count_if(list.begin(), list.end(), [&](const WineBuild& b) { return b.name == name; });
  };
  CHECK(hasName(builds, "UMU-Latest") == 0);  // umu's own copy is never listed
  CHECK(hasName(builds, "Proton 9.0") == 0);  // Valve's Proton only when asked for
  CHECK(hasName(builds, "no-server") == 0);   // a Wine without its wineserver cannot run

  const auto withValve = discover(fs, true);
  CHECK(hasName(withValve, "Proton 9.0") == 1);  // reached through both Steam folders, listed once
  CHECK(withValve.size() == 8);

  // STEAM_EXTRA_COMPAT_TOOLS_PATHS may name one build itself.
  FakeFs single;
  single.files.insert("/opt/single/proton");
  rancha::WineScanRoots roots;
  roots.steamCompatDirs = {"/opt/single"};
  const auto one = rancha::scanWineBuilds(roots, single.make());
  CHECK(one.size() == 1);
  CHECK(one.size() == 1 && one[0].name == "single" && one[0].source == WineSource::Steam);

  // The recommended build: GE or CachyOS Proton, else any Proton, else Wine.
  const std::vector<WineBuild> mixed{
      WineBuild{"/w/bin/wine", "wine-9", WineKind::Wine, "/w/bin/wineserver", WineSource::System},
      WineBuild{"/v/proton", "Proton 9.0", WineKind::Proton, "", WineSource::Steam},
      WineBuild{"/c/proton", "proton-cachyos-10", WineKind::Proton, "", WineSource::Steam}};
  CHECK(rancha::recommendedBuild(mixed) == &mixed[2]);
  const std::vector<WineBuild> plain{mixed[0], mixed[1]};
  CHECK(rancha::recommendedBuild(plain) == &plain[1]);
  const std::vector<WineBuild> onlyWine{mixed[0]};
  CHECK(rancha::recommendedBuild(onlyWine) == &onlyWine[0]);
  CHECK(rancha::recommendedBuild({}) == nullptr);
}

void testUmuLookup() {
  const auto host = rancha::wineHost("/h", "", "", "");
  const std::string onPath = "/usr/bin/umu-run";
  const std::string own = "/h/.local/share/rancha/tools/umu/umu_run.py";
  const std::string heroic = "/h/.config/heroic/tools/runtimes/umu/umu_run.py";
  FakeFs fake;
  fake.files = {onPath, own, heroic};
  CHECK(rancha::findUmuRun(onPath, host, fake.make()) == onPath);
  CHECK(rancha::findUmuRun("", host, fake.make()) == own);
  CHECK(rancha::findUmuRun("/missing/umu-run", host, fake.make()) == own);
  fake.files = {heroic};
  CHECK(rancha::findUmuRun("", host, fake.make()) == heroic);
  fake.files.clear();
  CHECK(rancha::findUmuRun("", host, fake.make()).empty());
}

void testPrefixes() {
  CHECK(rancha::runsWithWine("/games/X/GAME.EXE"));
  CHECK(rancha::runsWithWine("game.exe"));
  CHECK(!rancha::runsWithWine("game.sh"));
  CHECK(!rancha::runsWithWine("exe"));

  CHECK(rancha::safeFolderName("a/b:c*?") == "a_b_c__");
  CHECK(rancha::safeFolderName("..") == "_");
  CHECK(rancha::safeFolderName("") == "_");
  CHECK(rancha::safeFolderName("Hollow Knight") == "Hollow Knight");
  CHECK(rancha::safeFolderName(std::string(150, 'x')).size() == 100);
  const std::string accent = std::string(99, 'x') + "\xC3\xA9" + "yyy";  // "é" across the cut
  CHECK(rancha::safeFolderName(accent).size() == 99);

  CHECK(rancha::defaultPrefix("/p", "Hollow Knight", "1a2b3c4d-0000-4000-8000-000000000000") ==
        "/p/Hollow Knight-1a2b3c4d");
  CHECK(rancha::defaultPrefix("/p/", "a/b", "") == "/p/a_b");

  const WineBuild proton{"/t/GE/proton", "GE", WineKind::Proton, "", WineSource::Rancha};
  const WineBuild wine{"/w/bin/wine", "w", WineKind::Wine, "/w/bin/wineserver", WineSource::Lutris};
  CHECK(rancha::winePrefixFolder("/pf/g", proton, false) == "/pf/g/pfx");
  CHECK(rancha::winePrefixFolder("/pf/g", proton, true) == "/pf/g");
  CHECK(rancha::winePrefixFolder("/pf/g", wine, false) == "/pf/g");
}

void testWineLaunch() {
  const WineBuild proton{"/t/GE-Proton10-2/proton", "GE-Proton10-2", WineKind::Proton, "", WineSource::Rancha};
  const WineBuild wine{"/w/bin/wine", "wine-ge", WineKind::Wine, "/w/bin/wineserver", WineSource::Lutris};
  const std::string exe = "/games/X/x.exe";
  const std::string umuRun = "/usr/bin/umu-run";
  const WineOptions defaults;

  // Proton directly (no umu installed).
  const auto direct = rancha::buildWineLaunch(exe, proton, defaults, "/pf/x", "/h/.steam/steam", "");
  CHECK(direct.command == proton.bin);
  CHECK((direct.args == std::vector<std::string>{"waitforexitandrun", exe}));
  CHECK(direct.cwd == "/games/X");
  CHECK(envOf(direct.env, "WINEPREFIX") == "/pf/x");
  CHECK(envOf(direct.env, "STEAM_COMPAT_DATA_PATH") == "/pf/x");
  CHECK(envOf(direct.env, "STEAM_COMPAT_CLIENT_INSTALL_PATH") == "/h/.steam/steam");
  CHECK(envOf(direct.env, "PROTONPATH") == "/t/GE-Proton10-2");
  CHECK(envOf(direct.env, "PROTON_VERB") == "waitforexitandrun");
  CHECK(envOf(direct.env, "GAMEID") == "<none>");
  CHECK(envOf(direct.env, "WINE_FULLSCREEN_FSR") == "0");
  CHECK(envOf(direct.env, "PROTON_NO_ESYNC") == "<none>");
  CHECK(envOf(direct.env, "PROTON_NO_NTSYNC") == "<none>");
  CHECK(envOf(direct.env, "WINEESYNC") == "<none>");
  CHECK(envOf(direct.env, "WINEDLLOVERRIDES") == "<none>");
  CHECK(envOf(direct.env, "DXVK_HUD") == "<none>");

  // umu-run installed and allowed.
  const auto umu = rancha::buildWineLaunch(exe, proton, defaults, "/pf/x", "/h/.steam/steam", umuRun);
  CHECK(umu.command == umuRun);
  CHECK(umu.args == std::vector<std::string>{exe});
  CHECK(envOf(umu.env, "GAMEID") == "umu-0");
  CHECK(envOf(umu.env, "PROTONPATH") == "/t/GE-Proton10-2");

  // umu-run installed but turned off for this game: Proton runs directly.
  WineOptions noUmu;
  noUmu.useUmu = false;
  CHECK(!rancha::usesUmu(proton, noUmu, umuRun));
  const auto off = rancha::buildWineLaunch(exe, proton, noUmu, "/pf/x", "/h/.steam/steam", umuRun);
  CHECK(off.command == proton.bin);
  CHECK(off.args.size() == 2);
  CHECK(envOf(off.env, "GAMEID") == "<none>");

  // Plain Wine never uses umu.
  CHECK(!rancha::usesUmu(wine, defaults, umuRun));
  const auto plain = rancha::buildWineLaunch(exe, wine, defaults, "/pf/w", "", umuRun);
  CHECK(plain.command == wine.bin);
  CHECK(plain.args == std::vector<std::string>{exe});
  CHECK(envOf(plain.env, "WINEPREFIX") == "/pf/w");
  CHECK(envOf(plain.env, "WINEESYNC") == "1");
  CHECK(envOf(plain.env, "WINEFSYNC") == "1");
  CHECK(envOf(plain.env, "WINENTSYNC") == "1");
  CHECK(envOf(plain.env, "WINEDLLOVERRIDES") == "winemenubuilder.exe=d");
  CHECK(envOf(plain.env, "STEAM_COMPAT_DATA_PATH") == "<none>");
  CHECK(envOf(plain.env, "GAMEID") == "<none>");

  // Everything turned off, plus the user's own variables and arguments.
  WineOptions custom;
  custom.esync = false;
  custom.fsync = false;
  custom.ntsync = false;
  custom.fsr = true;
  custom.fsrStrength = 4;
  custom.showFps = true;
  custom.env = {{"DXVK_HUD", "fps,memory"}, {" WINEDLLOVERRIDES ", "\"d3d11=n,b;\""}, {"  ", "ignored"}};
  custom.args = "-dx11 \"-window mode\"";
  const auto mine = rancha::buildWineLaunch(exe, wine, custom, "/pf/w", "", "");
  CHECK(envOf(mine.env, "DXVK_HUD") == "fps,memory");  // the user's value wins
  CHECK(envOf(mine.env, "WINEDLLOVERRIDES") == "d3d11=n,b;winemenubuilder.exe=d");
  CHECK(envOf(mine.env, "WINE_FULLSCREEN_FSR") == "1");
  CHECK(envOf(mine.env, "WINE_FULLSCREEN_FSR_STRENGTH") == "4");
  CHECK(envOf(mine.env, "WINEESYNC") == "<none>");
  CHECK(envOf(mine.env, "WINENTSYNC") == "<none>");
  CHECK(envOf(mine.env, "PROTON_NO_NTSYNC") == "1");
  CHECK((mine.args == std::vector<std::string>{exe, "-dx11", "-window mode"}));

  const auto mineProton = rancha::buildWineLaunch(exe, proton, custom, "/pf/x", "/s", "");
  CHECK(envOf(mineProton.env, "PROTON_NO_ESYNC") == "1");
  CHECK(envOf(mineProton.env, "PROTON_NO_FSYNC") == "1");
  CHECK(envOf(mineProton.env, "PROTON_NO_NTSYNC") == "1");
  CHECK(envOf(mineProton.env, "WINEDLLOVERRIDES") == "d3d11=n,b;");  // Proton keeps the user's value as it is

  // R10 extras: vsync off, HDR, Prime offload, Wayland/WoW64 (Proton), verbose logs, DXVK/VKD3D versions.
  WineOptions extras;
  extras.vsync = false;
  extras.hdr = true;
  extras.nvidiaOffload = true;
  extras.wayland = true;
  extras.wow64 = true;
  extras.verboseLogs = true;
  extras.dxvkVersion = "v3.2.1";
  extras.vkd3dVersion = "v3.2";
  const auto wineExtras = rancha::buildWineLaunch(exe, wine, extras, "/pf/w", "", "");
  CHECK(envOf(wineExtras.env, "vblank_mode") == "0");
  CHECK(envOf(wineExtras.env, "__GL_SYNC_TO_VBLANK") == "0");
  CHECK(envOf(wineExtras.env, "DXVK_CONFIG") == "dxgi.syncInterval = 0; d3d9.presentInterval = 0");
  CHECK(envOf(wineExtras.env, "__NV_PRIME_RENDER_OFFLOAD") == "1");
  CHECK(envOf(wineExtras.env, "__GLX_VENDOR_LIBRARY_NAME") == "nvidia");
  CHECK(envOf(wineExtras.env, "__VK_LAYER_NV_optimus") == "NVIDIA_only");
  CHECK(envOf(wineExtras.env, "DXVK_HDR") == "1");
  CHECK(envOf(wineExtras.env, "PROTON_FORCE_HDR") == "<none>");
  CHECK(envOf(wineExtras.env, "PROTON_ENABLE_WAYLAND") == "<none>");  // Proton only
  CHECK(envOf(wineExtras.env, "PROTON_USE_WOW64") == "<none>");
  CHECK(envOf(wineExtras.env, "PROTON_LOG") == "<none>");
  CHECK(envOf(wineExtras.env, "WINEDEBUG") == "+timestamp,+pid,+tid,+seh,+loaddll,+err,+warn,+fixme");
  CHECK(envOf(wineExtras.env, "WINEDLLOVERRIDES") ==
        "d3d8=n;d3d9=n;d3d10core=n;d3d11=n;dxgi=n;d3d12=n;d3d12core=n;winemenubuilder.exe=d");
  const auto protonExtras = rancha::buildWineLaunch(exe, proton, extras, "/pf/x", "/s", "");
  CHECK(envOf(protonExtras.env, "PROTON_FORCE_HDR") == "1");
  CHECK(envOf(protonExtras.env, "DXVK_HDR") == "<none>");
  CHECK(envOf(protonExtras.env, "PROTON_ENABLE_WAYLAND") == "1");
  CHECK(envOf(protonExtras.env, "PROTON_USE_WOW64") == "1");
  CHECK(envOf(protonExtras.env, "PROTON_LOG") == "1");
  CHECK(envOf(protonExtras.env, "WINEDEBUG") == "<none>");
  CHECK(envOf(protonExtras.env, "WINEDLLOVERRIDES") ==
        "d3d8=n;d3d9=n;d3d10core=n;d3d11=n;dxgi=n;d3d12=n;d3d12core=n");
  // The user's own override survives next to the layer overrides (Wine) or is kept as it is (Proton).
  WineOptions extrasMine = extras;
  extrasMine.env = {{"WINEDLLOVERRIDES", "d3d11=b;foo=n"}};
  const auto wineMine = rancha::buildWineLaunch(exe, wine, extrasMine, "/pf/w", "", "");
  CHECK(envOf(wineMine.env, "WINEDLLOVERRIDES") ==
        "d3d8=n;d3d9=n;d3d10core=n;dxgi=n;d3d12=n;d3d12core=n;d3d11=b;foo=n;winemenubuilder.exe=d");
  const auto protonMine = rancha::buildWineLaunch(exe, proton, extrasMine, "/pf/x", "/s", "");
  CHECK(envOf(protonMine.env, "WINEDLLOVERRIDES") ==
        "d3d8=n;d3d9=n;d3d10core=n;dxgi=n;d3d12=n;d3d12core=n;d3d11=b;foo=n");
  // Defaults leave vsync, HDR and the rest off.
  CHECK(envOf(direct.env, "vblank_mode") == "<none>" && envOf(direct.env, "PROTON_FORCE_HDR") == "<none>");
  CHECK(envOf(direct.env, "PROTON_ENABLE_WAYLAND") == "<none>" && envOf(direct.env, "PROTON_USE_WOW64") == "<none>");
  CHECK(envOf(direct.env, "PROTON_LOG") == "<none>" && envOf(direct.env, "WINEDEBUG") == "<none>");

  const auto fails = [&](const std::string& program, const WineBuild& build, const std::string& prefix) {
    try {
      rancha::buildWineLaunch(program, build, defaults, prefix, "", "");
    } catch (const rancha::LaunchError&) {
      return true;
    }
    return false;
  };
  CHECK(fails("  ", proton, "/pf/x"));
  CHECK(fails(exe, WineBuild{}, "/pf/x"));
  CHECK(fails(exe, proton, ""));
  CHECK(!fails(exe, proton, "/pf/x"));
}

}  // namespace

void testWine() {
  testVersionCompare();
  testHost();
  testDiscovery();
  testUmuLookup();
  testPrefixes();
  testWineLaunch();
}
