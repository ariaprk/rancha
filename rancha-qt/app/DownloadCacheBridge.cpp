#include "DownloadCacheBridge.h"

#include <QStandardPaths>

#include <chrono>

#include "rancha/download_cache.h"

namespace fs = std::filesystem;

DownloadCacheBridge::DownloadCacheBridge(QObject* parent) : QObject(parent) {
  // The same ".downloads" folders the download bridges use. Wine/Proton keep theirs in rancha/tools, which
  // on Linux is this same data folder; on Windows that folder is never made, so it is simply empty.
  const fs::path data = fs::path(
      QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation).toStdU16String()) / "rancha" / "tools";
  folders_ = {data / "emulators" / ".downloads", data / "retroarch" / ".downloads", data / ".downloads"};
  refresh();
}

int DownloadCacheBridge::oldDays() const { return rancha::kOldDownloadDays; }

void DownloadCacheBridge::refresh() {
  const rancha::DownloadCacheSummary sum = rancha::downloadCacheSize(folders_);
  if (sum.bytes == bytes_ && static_cast<int>(sum.files) == files_) return;
  bytes_ = sum.bytes;
  files_ = static_cast<int>(sum.files);
  emit changed();
}

double DownloadCacheBridge::clear() {
  const auto removed = rancha::clearDownloadCache(folders_, std::nullopt, fs::file_time_type::clock::now());
  refresh();
  return static_cast<double>(removed.bytes);
}

double DownloadCacheBridge::clearOld() {
  const auto removed = rancha::clearDownloadCache(folders_, std::chrono::hours(24 * rancha::kOldDownloadDays),
                                                  fs::file_time_type::clock::now());
  refresh();
  return static_cast<double>(removed.bytes);
}
