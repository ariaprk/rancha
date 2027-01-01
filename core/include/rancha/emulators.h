#pragma once
// Port of the Electron app's src/shared/emulators.ts (presets, ROM helpers), src/main/emulatorLaunch.ts (a ROM + an
// emulator profile -> a command to run, RetroArch cores) and runWithEmulator of src/main/ipc.ts.
// Pure logic: the file system and starting the program are passed in, so everything here is tested on its own.
// The program is started WITHOUT a shell, with the arguments as a list, so file names can never inject commands.
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "rancha/file_kinds.h"
#include "rancha/item.h"
#include "rancha/settings.h"

namespace rancha {

// ---- presets (EMULATOR_PRESETS). The arguments are a starting point from memory and NOT verified.
struct EmulatorPreset {
  std::string id;
  std::string name;
  std::string systems;  // what it plays, for the preset list
  std::string args;
  bool retroarch = false;
  std::string entry;  // games kept as folders: the main file inside
};
const std::vector<EmulatorPreset>& emulatorPresets();
/// The preset with this id, or nullptr.
const EmulatorPreset* findPreset(std::string_view id);
/// A new profile from a preset, with an id that is not taken yet ("retroarch", "retroarch-2"...). No program yet.
EmulatorProfile newProfile(const EmulatorPreset& preset, const std::vector<EmulatorProfile>& existing);
/// "C:/Emulators/eden.exe" -> "Eden": a readable profile name made from the program file name ("Other emulator"
/// profiles take it when a program is chosen). "" when the path has no usable name.
std::string emulatorNameFromProgram(std::string_view path);

// ---- ROM files
/// File types that can belong to several consoles (.iso, .cue, .chd, .m3u, .pbp, .ciso): a core is never guessed.
bool isAmbiguousRom(std::string_view path);
/// A RetroArch core file name as the library stores it (validate.ts CORE_FILE).
bool isCoreFileName(std::string_view name);

// ---- the command (emulatorLaunch.ts)
struct LaunchCommand {
  std::string command;
  std::vector<std::string> args;
  std::string cwd;
  bool operator==(const LaunchCommand&) const = default;
};
/// A problem the user can fix (its text is shown as it is).
class LaunchError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/// The names inside a folder; nullopt when it cannot be read (it does not exist...).
using ListFolder = std::function<std::optional<std::vector<std::string>>(const std::string&)>;

/// Finds the main file inside a game folder. `pattern` is a relative path whose parts may contain `*`
/// (e.g. code\*.rpx), matched without regard to case. nullopt when nothing matches or the pattern has "..".
std::optional<std::string> resolveEntry(const std::string& root, std::string_view pattern, const ListFolder& list,
                                        Platform platform = kPlatform);
/// Fills {rom} {core} {romdir} {romname} {entry} into the profile's arguments. Throws LaunchError when the program
/// is not set, or when a RetroArch profile has no core.
LaunchCommand buildLaunch(const EmulatorProfile& profile, const std::string& rom,
                          const std::optional<std::string>& corePath,
                          const std::optional<std::string>& entryPath = std::nullopt, Platform platform = kPlatform);

// ---- RetroArch cores
/// The core files (…_libretro.dll/.so/.dylib) among a folder's names, sorted.
std::vector<std::string> coreFiles(const std::vector<std::string>& names);
/// The "cores" folder next to the emulator program (the Windows layout).
std::string coresFolder(const EmulatorProfile& profile, Platform platform = kPlatform);
/// A program given by name only ("retroarch", "flatpak"), found through PATH instead of a full path.
bool isBareCommand(std::string_view exe);
/// The "cores" folders of the RetroArch versions Rancha downloaded into `root` (tools/retroarch), newest first:
/// root/retroarch-<v>/cores and root/retroarch-<v>/<one folder>/cores, only those that exist.
std::vector<std::string> ranchaCoresFolders(const std::string& root, const ListFolder& list, Platform platform = kPlatform);
/// Every folder where RetroArch cores may be, best first: Rancha's own folders (`ranchaCores`) always come first,
/// then the one next to the program, then the usual places. The Linux places are from memory and not verified.
std::vector<std::string> coresFolders(const EmulatorProfile& profile, Platform platform, const std::string& home,
                                      const std::vector<std::string>& ranchaCores = {});
/// Installed core file name -> full path, in the order found (the first folder wins).
std::vector<std::pair<std::string, std::string>> installedCores(const std::vector<std::string>& folders,
                                                                const ListFolder& list, Platform platform = kPlatform);
struct CoreChoice {
  std::string core;
  bool likely = false;  // usually plays this kind of file (shown with a star)
  bool operator==(const CoreChoice&) const = default;
};
/// The installed cores, the likely ones for this ROM first.
std::vector<CoreChoice> suggestCores(std::string_view romPath, const std::vector<std::string>& cores);
/// The core to fill in by itself (folder import, new game): the most likely one, never for ambiguous types.
std::optional<std::string> likelyCore(std::string_view romPath, const std::vector<std::string>& cores);
/// "snes9x_libretro.dll" -> "snes9x" (for the list).
std::string coreLabel(std::string_view core);

// ---- starting a console game (ipc.ts runWithEmulator)
struct EmulatorDeps {
  ListFolder list;
  std::function<bool(const std::string&)> exists;
  std::function<bool(const std::string&)> isFolder;
  /// Starts the program detached ('' = started, otherwise an error text).
  std::function<std::string(const LaunchCommand&)> start;
  Platform platform = kPlatform;
  std::string home;
  /// Rancha's own cores folders (ranchaCoresFolders), searched before every other place.
  std::vector<std::string> ranchaCores;
};
/// '' when the game was started, otherwise the text to show.
std::string runWithEmulator(const Item& item, const std::vector<EmulatorProfile>& profiles, const EmulatorDeps& deps);

/// The real file system for `ListFolder`: the names of the files and folders inside.
std::optional<std::vector<std::string>> listFolderNames(const std::string& folder);

}  // namespace rancha
