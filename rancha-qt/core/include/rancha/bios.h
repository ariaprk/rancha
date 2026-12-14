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

}  // namespace rancha
