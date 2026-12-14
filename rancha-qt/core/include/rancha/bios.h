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

}  // namespace rancha
