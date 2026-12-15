#include "rancha/download_cache.h"

#include <charconv>
#include <system_error>

namespace rancha {

namespace fs = std::filesystem;

std::optional<std::uint64_t> contentRangeStart(std::string_view header) {
  constexpr std::string_view unit = "bytes ";
  if (header.size() <= unit.size()) return std::nullopt;
  for (std::size_t i = 0; i < unit.size(); ++i) {
    const char c = header[i];
    const char lower = (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
    if (lower != unit[i]) return std::nullopt;
  }
  const std::string_view rest = header.substr(unit.size());
  std::uint64_t start = 0;
  const auto [end, ec] = std::from_chars(rest.data(), rest.data() + rest.size(), start);
  if (ec != std::errc{} || end == rest.data() || end == rest.data() + rest.size() || *end != '-') return std::nullopt;
  return start;
}

namespace {

/// Calls `each(path, size, written)` for every real file right inside the folders.
template <typename Each>
void forEachCacheFile(const std::vector<fs::path>& folders, Each each) {
  for (const fs::path& folder : folders) {
    std::error_code ec;
    if (!fs::is_directory(fs::symlink_status(folder, ec))) continue;  // missing, or a link: left alone
    fs::directory_iterator it(folder, ec);
    if (ec) continue;
    for (; it != fs::directory_iterator(); it.increment(ec)) {
      if (ec) break;
      const fs::file_status status = it->symlink_status(ec);
      if (ec || !fs::is_regular_file(status)) continue;
      const std::uintmax_t size = it->file_size(ec);
      if (ec) continue;
      const fs::file_time_type written = it->last_write_time(ec);
      if (ec) continue;
      each(it->path(), static_cast<std::uint64_t>(size), written);
    }
  }
}

}  // namespace

DownloadCacheSummary downloadCacheSize(const std::vector<fs::path>& folders) {
  DownloadCacheSummary sum;
  forEachCacheFile(folders, [&sum](const fs::path&, std::uint64_t size, fs::file_time_type) {
    sum.bytes += size;
    ++sum.files;
  });
  return sum;
}

DownloadCacheSummary clearDownloadCache(const std::vector<fs::path>& folders, std::optional<std::chrono::hours> olderThan,
                                        fs::file_time_type now) {
  std::vector<std::pair<fs::path, std::uint64_t>> doomed;  // collected first: never removed while listing
  forEachCacheFile(folders, [&](const fs::path& path, std::uint64_t size, fs::file_time_type written) {
    if (olderThan && now - written <= *olderThan) return;
    doomed.emplace_back(path, size);
  });
  DownloadCacheSummary removed;
  for (const auto& [path, size] : doomed) {
    std::error_code ec;
    if (fs::remove(path, ec) && !ec) {
      removed.bytes += size;
      ++removed.files;
    }
  }
  return removed;
}

}  // namespace rancha
