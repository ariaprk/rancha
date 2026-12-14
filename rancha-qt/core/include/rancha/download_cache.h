#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string_view>
#include <vector>

namespace rancha {

// The files of downloads that did not finish (a ".downloads" folder next to emulators, RetroArch and the
// Linux gaming tools). They are kept so a download goes on from where it stopped; Settings can remove them.

/// Unfinished downloads older than this are removed when Rancha starts, if the user left that on.
inline constexpr int kOldDownloadDays = 7;

struct DownloadCacheSummary {
  std::uint64_t bytes = 0;
  std::size_t files = 0;
};

/// Where a "206 Partial Content" answer starts: "bytes 100-199/200" gives 100. Nothing for anything else.
std::optional<std::uint64_t> contentRangeStart(std::string_view header);

/// The real files right inside these folders (not below them, never through a link). A missing folder is empty.
DownloadCacheSummary downloadCacheSize(const std::vector<std::filesystem::path>& folders);

/// Removes those files: all of them, or only the ones last written more than `olderThan` before `now`.
/// Gives what was removed.
DownloadCacheSummary clearDownloadCache(const std::vector<std::filesystem::path>& folders,
                                        std::optional<std::chrono::hours> olderThan,
                                        std::filesystem::file_time_type now);

}  // namespace rancha
