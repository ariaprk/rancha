#pragma once
// LINUX GAMING (R10a): the Wine and Proton builds on this PC, and how a Windows game is started with one.
//
// The ideas come from the Irori launcher (runtime/src/discovery.rs, env.rs, prefix.rs: where builds are looked for,
// how they are sorted, which variables a launch gets, umu-run or Proton directly). Irori is GPL-3.0 and Rancha is
// not, so no code was copied: everything here is written from scratch.
//
// Pure logic: the file system is passed in, so everything is tested on its own. The game is started WITHOUT a
// shell, with the arguments as a list. Paths use "/" (Wine and Proton only run on Linux here).
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "rancha/emulators.h"  // LaunchError
#include "rancha/launch_wrappers.h"
#include "rancha/settings.h"   // Range

namespace rancha {

enum class WineKind { Wine, Proton };
const char* toString(WineKind kind);  // "wine" | "proton"

/// Where a build was found, in the order the list shows them.
enum class WineSource { Rancha, Heroic, Steam, Lutris, Bottles, System, Custom };
const char* toString(WineSource source);  // "Rancha", "Heroic", "Steam"...

struct WineBuild {
  std::string bin;   // Wine: its bin/wine (or bin/wine64). Proton: its "proton" script
  std::string name;  // the folder name, or what `wine --version` printed
  WineKind kind = WineKind::Wine;
  std::string wineserver;  // Wine only: the wineserver that belongs to it ("" = not found)
  WineSource source = WineSource::Custom;
  bool operator==(const WineBuild&) const = default;
};

/// The file system, passed in so the search can be tested.
struct WineFs {
  /// The names of the folders inside a folder (empty when it cannot be read).
  std::function<std::vector<std::string>(const std::string&)> folders;
  std::function<bool(const std::string&)> isFile;
  /// The real path with links resolved, to spot one build reached twice (the path itself when it fails).
  std::function<std::string(const std::string&)> canonical;
};
/// The real file system.
WineFs realWineFs();

// ---- where builds are looked for
/// The folders of this user that matter. Made by wineHost().
struct WineHost {
  std::string home;
  std::string dataHome;    // $XDG_DATA_HOME or ~/.local/share
  std::string configHome;  // $XDG_CONFIG_HOME or ~/.config
  std::string toolsFolder;      // Rancha's own downloads: ~/Rancha/.data/tools (proton/, wine/, umu/ inside)
  std::string prefixesFolder;   // ~/Rancha/.data/prefixes (where games' Wine prefixes go)
  std::string extraCompatTools;  // $STEAM_EXTRA_COMPAT_TOOLS_PATHS (":"-separated)
};
/// Empty or relative XDG values are ignored, as the XDG rules say.
WineHost wineHost(const std::string& home, const std::string& xdgDataHome, const std::string& xdgConfigHome,
                  const std::string& extraCompatTools);
/// Where each game's own Wine prefix goes unless the user picks another folder: ~/Rancha/.data/prefixes.
std::string defaultPrefixesFolder(const WineHost& host);

/// The places Steam is installed on Linux (native, Flatpak, Snap), best first.
std::vector<std::string> linuxSteamDirs(const std::string& home);
/// Every folder of Steam compatibility tools (GE-Proton and friends): each Steam's compatibilitytools.d, the
/// folders of STEAM_EXTRA_COMPAT_TOOLS_PATHS, and the system's.
std::vector<std::string> steamCompatDirs(const std::string& home, std::string_view extraPaths);

struct WineScanRoots {
  std::vector<std::string> ranchaProton, ranchaWine;
  std::vector<std::string> heroicProton, heroicWine;
  std::vector<std::string> steamLibraries;   // each may hold compatibilitytools.d and steamapps/common
  std::vector<std::string> steamCompatDirs;  // folders of builds, or a single build
  bool showValveProton = false;              // Valve's own Proton in steamapps/common
  std::vector<std::string> lutris;           // Lutris data folders (runners/wine, runners/proton inside)
  std::vector<std::string> bottles;          // Bottles runners folders
  std::vector<std::string> custom;           // programs the user added by hand
};
/// The real places on Linux. Steam libraries on other drives come with the Steam library (R10c).
WineScanRoots linuxScanRoots(const WineHost& host, bool showValveProton, std::vector<std::string> custom);

/// Every build in the folders (unchecked, unsorted: see finalizeWineBuilds).
std::vector<WineBuild> scanWineBuilds(const WineScanRoots& roots, const WineFs& fs);
/// The distribution's Wine, from the program found on PATH and the first line `wine --version` printed.
/// `wineserverOnPath` = the wineserver found on PATH ("" = none). nullopt when the version text is empty.
std::optional<WineBuild> systemWineBuild(const std::string& bin, std::string_view versionOutput,
                                         const std::string& wineserverOnPath, const WineFs& fs);
/// A build can run: its program exists, and for Wine its wineserver too.
bool isUsableBuild(const WineBuild& build, const WineFs& fs);
/// Usable builds only, each real program once, sorted: Proton first, then by where they were found, newest first.
std::vector<WineBuild> finalizeWineBuilds(std::vector<WineBuild> found, const WineFs& fs);

/// Version-aware name order: digit runs compare as numbers (GE-Proton10-2 > GE-Proton9-27) and a "latest" build
/// is newest. <0, 0 or >0.
int versionCompare(std::string_view a, std::string_view b);
/// The build to use when none was chosen: a GE or CachyOS Proton, else any Proton, else Wine (list order decides).
const WineBuild* recommendedBuild(const std::vector<WineBuild>& builds);
/// The build with this program, or nullptr.
const WineBuild* findBuild(const std::vector<WineBuild>& builds, std::string_view bin);
/// The build a game runs with: its own choice (nullptr when that one is gone, so the user is told instead of the
/// game quietly switching), else the default choice, else the recommended build.
const WineBuild* pickBuild(const std::vector<WineBuild>& builds, const std::string& gameChoice,
                           const std::string& defaultChoice);
/// The name for a list: "GE-Proton10-2", or "GE-Proton10-2 (Steam)" when another build has the same name.
std::string buildLabel(const WineBuild& build, const std::vector<WineBuild>& all);

// ---- umu-run
/// umu-run to use: the one on PATH (`onPath`, "" = none), else Rancha's download, else Heroic's. "" = none.
std::string findUmuRun(const std::string& onPath, const WineHost& host, const WineFs& fs);

// ---- one game
inline constexpr Range kFsrStrengthRange{0, 5};
inline constexpr std::size_t kMaxEnvVars = 64;

/// A game's Wine/Proton options.
struct WineOptions {
  bool esync = true;
  bool fsync = true;
  bool ntsync = true;
  bool fsr = false;     // Wine's fullscreen FSR upscaling
  int fsrStrength = 2;  // 0 (sharpest) - 5
  bool showFps = false;
  bool useUmu = true;   // run Proton through umu-run when it is installed; never required, can be turned off
  // R10 extras (R10x): graphics, drivers, debugging and custom DX translation layers.
  bool vsync = true;          // false = turn vertical sync off (vblank_mode / __GL_SYNC_TO_VBLANK)
  bool hdr = false;           // HDR output (gamescope --hdr-enabled, PROTON_FORCE_HDR / DXVK_HDR)
  bool nvidiaOffload = false; // NVIDIA Prime render offload variables
  bool wayland = false;       // Proton Wayland driver (PROTON_ENABLE_WAYLAND=1)
  bool wow64 = false;         // Proton WoW64 (PROTON_USE_WOW64=1)
  bool verboseLogs = false;   // detailed logs: PROTON_LOG=1 (Proton) or a full WINEDEBUG (Wine)
  std::string dxvkVersion;    // installed DXVK version folder ("" = the build's own)
  std::string vkd3dVersion;   // installed VKD3D-Proton version folder ("" = the build's own)
  std::vector<std::pair<std::string, std::string>> env;  // the user's own variables; they win over Rancha's
  std::string args;     // extra arguments for the game, split like a command line
  std::string verbs;    // winetricks verbs installed in the prefix before the game starts ("vcrun2022 d3dx9")
  WrapperOptions wrappers;  // gamescope, the user's wrappers, MangoHud, GameMode and the frame limit (all off)
  bool operator==(const WineOptions&) const = default;
};

/// Windows programs that are started through Wine/Proton on Linux.
bool runsWithWine(std::string_view path);
/// A folder name that is safe on every file system ("a/b" -> "a_b"; "" or ".." -> "_").
std::string safeFolderName(std::string_view name);
/// A new game's prefix: <folder>/<name>-<first 8 characters of the item id>, so two games with the same name never
/// share one. Rancha remembers it once it is made, so renaming the game later does not move it.
std::string defaultPrefix(const std::string& prefixesFolder, std::string_view gameName, std::string_view itemId);
/// Proton through umu-run, for this build and these options (`umuRun` = "" when umu is off or not installed).
bool usesUmu(const WineBuild& build, const WineOptions& options, const std::string& umuRun);
/// The folder that holds drive_c: <prefix>/pfx when Proton runs directly, the prefix itself otherwise.
std::string winePrefixFolder(const std::string& prefix, const WineBuild& build, bool umu);

using EnvVars = std::map<std::string, std::string>;
/// The variables a launch gets. `steamClient` = the Steam folder (Proton wants it even without Steam).
EnvVars wineEnv(const WineBuild& build, const WineOptions& options, const std::string& prefix,
                const std::string& steamClient, bool umu);

struct WineLaunch {
  std::string command;
  std::vector<std::string> args;
  std::string cwd;
  EnvVars env;  // added to the environment Rancha itself runs with
  std::vector<std::string> notes;  // wrappers that were skipped and why, for the game's log
  bool operator==(const WineLaunch&) const = default;
};
/// How to start a Windows game. Throws LaunchError when the program, the build or the prefix is missing.
/// `tools` = gamescope, MangoHud and GameMode found on this computer (none = the game runs without them).
WineLaunch buildWineLaunch(const std::string& exe, const WineBuild& build, const WineOptions& options,
                           const std::string& prefix, const std::string& steamClient, const std::string& umuRun,
                           const WrapperTools& tools = {});

}  // namespace rancha
