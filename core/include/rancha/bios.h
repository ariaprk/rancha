#pragma once

#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "rancha/emulators.h"

namespace rancha {

/// How many of a console's BIOS files are needed.
enum class BiosRule {
  Optional,  // the console plays without them (some games or features need them)
  AnyOf,     // one of them is enough (usually one per region)
  All,       // every file is needed
};

struct BiosFile {
  std::string name;              // the file name the emulators look for
  std::string region;            // "US", "EU", "JP"... or ""
  std::vector<std::string> md5;  // known good copies (lowercase hex); empty = not checked
};

struct BiosSpec {
  std::string system;  // the console id of retroArchSystems()
  BiosRule rule = BiosRule::Optional;
  std::vector<BiosFile> files;
};

/// The BIOS files of the consoles that use them. The user brings these files: Rancha never downloads them.
const std::vector<BiosSpec>& biosSpecs();
/// The BIOS files of this console, or nullptr when it needs none.
const BiosSpec* findBiosSpec(std::string_view system);

enum class BiosState {
  None,        // the console needs no BIOS
  Ready,       // enough files are there, and they are known good copies
  Partial,     // optional files: some are missing
  Missing,     // the console cannot play without the missing files
  Unverified,  // enough files are there, but some are not a known good copy (another version, or damaged)
};

struct BiosStatus {
  BiosState state = BiosState::None;
  std::vector<std::string> found;    // there, and a known good copy (or not checked)
  std::vector<std::string> bad;      // there, but not a known good copy
  std::vector<std::string> missing;  // not there
};

/// The MD5 of a file as lowercase hex, or "" when it cannot be read.
using FileMd5 = std::function<std::string(const std::string& path)>;

/// Which BIOS files of this console are in `folder` (file names compared without case, as on Windows).
/// Without `md5` the files are not checked: every file that is there counts as found.
BiosStatus biosStatus(std::string_view system, const std::string& folder, const ListFolder& list,
                      const FileMd5& md5 = {});

/// The file name to copy an added file to: the BIOS name it matches (without case), or "" when it is not one of
/// this console's BIOS files.
std::string biosTargetName(std::string_view system, std::string_view fileName);

/// Legal guidance for consoles whose emulators need firmware or keys that are not simple BIOS files (3DS, Switch,
/// PS3, Vita). "" when the console is not one of them. The user brings these files from their own console or the
/// maker's official update: Rancha never downloads them.
std::string firmwareGuide(std::string_view system);
/// Whether `md5` is a known good copy of this BIOS file. True when Rancha knows no MD5 for it.
bool biosMd5Known(std::string_view system, std::string_view fileName, std::string_view md5);

/// A file in a folder the user scans for BIOS files.
struct BiosScanFile {
  std::string path;
  unsigned long long size = 0;
};

/// A BIOS file found by a scan, to copy to `target` in the BIOS folder.
struct BiosFind {
  std::string system;  // the first console that uses it
  std::string source;  // the path of the found file
  std::string target;  // the BIOS file name to copy it to
  bool checked = false;  // its MD5 is a known good copy (false: found by name, and Rancha knows no MD5 for it)
};

/// Files bigger than this are matched by name only: their MD5 is not read.
inline constexpr unsigned long long kBiosHashLimit = 64ULL * 1024 * 1024;

/// The BIOS files among `files`. A file is found by its name (without case), or, when `md5` is given and it is not
/// too big, by a known good MD5 under any name. A file whose name matches but whose MD5 is not a known good copy is
/// left out. Each target is found once (a checked copy wins over one found by name only).
std::vector<BiosFind> biosScan(const std::vector<BiosScanFile>& files, const FileMd5& md5 = {});

// ---- One BIOS folder per console (R10h). The idea comes from Irori (engines/src/bios.rs and launch.rs: the user's
// files are kept in one place and put into each emulator's own BIOS folder when it starts). Written from scratch.
// Rancha copies instead of linking, so it works the same on Windows (no admin rights) and in a Flatpak sandbox.

/// Rancha's folder for one console's BIOS files: `<root>/<system>`. "" when `system` is not a plain console id.
std::string consoleBiosFolder(const std::string& root, std::string_view system);

/// A BIOS file to copy from a console's folder into an emulator's BIOS folder.
struct BiosCopy {
  std::string source;  // the file in the console's folder
  std::string target;  // the file in the emulator's folder, under the name the emulators look for
  bool operator==(const BiosCopy&) const = default;
};

/// The BIOS files of `system` that are in `from` but not in `to` (names compared without case). A file already in
/// `to` is never replaced: it may be one the user put there.
std::vector<BiosCopy> biosSyncPlan(std::string_view system, const std::string& from, const std::string& to,
                                   const ListFolder& list);

/// The consoles whose BIOS files an emulator gets, by its preset: RetroArch every console it plays, any other
/// emulator the consoles that name it. Only consoles that have BIOS files; in list order.
std::vector<std::string> biosSystemsOf(std::string_view preset);

/// What emulatorBiosFolder() needs to know about this computer.
struct BiosPlaces {
  bool windows = false;
  std::string home;       // the user's home folder
  std::string xdgData;    // $XDG_DATA_HOME ("" = ~/.local/share)
  std::string xdgConfig;  // $XDG_CONFIG_HOME ("" = ~/.config)
  std::string documents;     // Windows: the user's Documents folder
  std::string localAppData;  // Windows: %LOCALAPPDATA%
  std::function<bool(const std::string&)> exists;          // a file or folder is there
  std::function<std::string(const std::string&)> readText;  // a small text file ("" when it cannot be read)
};

/// The folder an emulator reads its BIOS files from (paths joined with '/'). "" when Rancha does not know it: the
/// emulator has no such folder, or it is set up by hand inside the emulator.
/// Follows each emulator's own rules (read in their source, December 2026):
/// - RetroArch: `system_directory` of its retroarch.cfg, else <config>/retroarch/system (Windows: next to the .exe);
/// - DuckStation: portable (portable.txt or settings.ini next to the program) -> <program folder>/bios; Windows:
///   Documents\DuckStation when it is there, else %LOCALAPPDATA%\DuckStation; Linux: $XDG_CONFIG_HOME/duckstation,
///   else ~/.local/share/duckstation;
/// - PCSX2: portable (portable.ini, or portable.txt naming a folder inside the program folder; never an AppImage)
///   -> <program folder>[/<that folder>]/bios; Windows: Documents\PCSX2; Linux: $XDG_CONFIG_HOME/PCSX2, else
///   ~/.config/PCSX2.
/// A folder changed by hand inside the emulator is not read: the files then also land in the default folder.
/// An AppImage with a "<AppImage>.home" folder next to it runs with that folder as its home.
std::string emulatorBiosFolder(std::string_view preset, const std::string& exe, const BiosPlaces& places);

/// The BIOS files to copy before `profile` starts: for each console it gets (biosSystemsOf), the files in
/// `<root>/<console>` that its BIOS folder does not have yet. Empty when the folder is not known.
std::vector<BiosCopy> biosLaunchPlan(const EmulatorProfile& profile, const std::string& root, const BiosPlaces& places,
                                     const ListFolder& list);

}  // namespace rancha
