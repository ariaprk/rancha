#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

#include "check.h"
#include "rancha/download_cache.h"

void testDownloadCache() {
  using namespace rancha;
  namespace fs = std::filesystem;

  // Where a partial answer starts
  CHECK(contentRangeStart("bytes 100-199/200") == std::optional<std::uint64_t>(100));
  CHECK(contentRangeStart("Bytes 0-9/*") == std::optional<std::uint64_t>(0));
  CHECK(!contentRangeStart("bytes */200").has_value());
  CHECK(!contentRangeStart("bytes 100").has_value());
  CHECK(!contentRangeStart("items 1-2/3").has_value());
  CHECK(!contentRangeStart("").has_value());
  CHECK(!contentRangeStart("bytes -5/9").has_value());

  // A folder of unfinished downloads, made in the build folder
  const fs::path root = fs::current_path() / "download_cache_test";
  std::error_code ec;
  fs::remove_all(root, ec);
  const fs::path a = root / "emulators";
  const fs::path b = root / "tools";
  fs::create_directories(a / "inner");
  fs::create_directories(b);
  const auto write = [](const fs::path& path, std::size_t size) {
    std::ofstream(path, std::ios::binary) << std::string(size, 'x');
  };
  write(a / "old.7z.part", 10);
  write(a / "new.zip.part", 20);
  write(a / "inner" / "below.part", 40);  // below the folder: not one of them
  write(b / "tool.tar.part", 5);
  const auto now = fs::last_write_time(a / "new.zip.part");
  fs::last_write_time(a / "old.7z.part", now - std::chrono::hours(24 * 8));
  const std::vector<fs::path> folders{a, b, root / "missing"};

  const DownloadCacheSummary all = downloadCacheSize(folders);
  CHECK(all.files == 3 && all.bytes == 35);

  // Only the old one
  const DownloadCacheSummary old = clearDownloadCache(folders, std::chrono::hours(24 * kOldDownloadDays), now);
  CHECK(old.files == 1 && old.bytes == 10);
  CHECK(!fs::exists(a / "old.7z.part") && fs::exists(a / "new.zip.part"));

  // Everything
  const DownloadCacheSummary rest = clearDownloadCache(folders, std::nullopt, now);
  CHECK(rest.files == 2 && rest.bytes == 25);
  CHECK(downloadCacheSize(folders).files == 0);
  CHECK(fs::exists(a / "inner" / "below.part"));  // never below

  fs::remove_all(root, ec);
}
