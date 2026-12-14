#pragma once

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
  std::string name;    // the file name the emulators look for
  std::string region;  // "US", "EU", "JP"... or ""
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
  None,      // the console needs no BIOS
  Ready,     // enough files are there
  Partial,   // optional files: some are missing
  Missing,   // the console cannot play without the missing files
};

struct BiosStatus {
  BiosState state = BiosState::None;
  std::vector<std::string> found;    // file names found in the folder
  std::vector<std::string> missing;  // file names not found
};

/// Which BIOS files of this console are in `folder` (file names compared without case, as on Windows).
BiosStatus biosStatus(std::string_view system, const std::string& folder, const ListFolder& list);

/// The file name to copy an added file to: the BIOS name it matches (without case), or "" when it is not one of
/// this console's BIOS files.
std::string biosTargetName(std::string_view system, std::string_view fileName);

}  // namespace rancha
