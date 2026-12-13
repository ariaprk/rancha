#pragma once

// RetroArch and its libretro cores from the libretro buildbot. RetroArch itself comes from the newest folder on
// the stable index; cores come from the nightly "latest" folder of this computer, checked against the CRC-32 the
// buildbot lists in its .index-extended file. No Qt here: the app does the network work.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "rancha/emulator_downloads.h"  // EmuHost

namespace rancha {

inline constexpr const char* kLibretroBuildbot = "https://buildbot.libretro.com/";
inline constexpr const char* kRetroArchStableIndex = "https://buildbot.libretro.com/stable/";

/// -1, 0 or 1 for two dotted versions ("1.9.0" < "1.21.0"). Parts that are not numbers count as 0.
int compareDottedVersions(std::string_view a, std::string_view b);

/// The newest "X.Y.Z/" folder linked from the stable index page (HTML), or nothing when none is listed.
std::optional<std::string> latestRetroArchVersion(std::string_view indexHtml);

/// Where the RetroArch build of `version` for `host` lives ("" for a version that is not X.Y.Z).
std::string retroArchDownloadUrl(std::string_view version, EmuHost host);

/// Only files on the libretro buildbot over https, with no ".." in them.
bool isLibretroUrl(std::string_view url);

/// The install folder of a RetroArch version: "retroarch-1.21.0".
std::string retroArchFolderName(std::string_view version);

/// The program inside the unpacked RetroArch: the AppImage (or a plain "retroarch") on Linux, retroarch.exe on
/// Windows. The least deep match wins; unsafe paths and paths more than kMaxProgramDepth folders deep are skipped.
std::string pickRetroArchProgram(EmuHost host, const std::vector<std::string>& files);

/// The nightly folder of this host's cores, ending in '/'.
std::string libretroCoresBase(EmuHost host);
/// The buildbot's list of those cores (date, CRC-32, file per line).
std::string libretroCoresIndexUrl(EmuHost host);

/// The file a core is kept as: "mgba_libretro.so" / "mgba_libretro.dll" ("" for an unsafe id).
std::string libretroCoreFile(std::string_view core, EmuHost host);

/// A core id is lower-case letters, digits and '_' only.
bool isSafeCoreId(std::string_view core);

struct LibretroCore {
  std::string id;       // "mgba"
  std::string date;     // "2026-12-01"
  std::uint32_t crc32;  // of the .zip
  std::string zipName;  // "mgba_libretro.so.zip"
};

/// The cores in an .index-extended file, sorted by id, each id once. Lines that do not fit are skipped.
std::vector<LibretroCore> parseLibretroIndex(std::string_view text, EmuHost host);

/// CRC-32 (the zip one). Start with 0 and feed the data in parts.
std::uint32_t crc32Update(std::uint32_t crc, const void* data, std::size_t size);

}  // namespace rancha
