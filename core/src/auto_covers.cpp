// Port of the cache part of src/main/autoCovers.ts.
#include "rancha/auto_covers.h"

#include <chrono>
#include <cmath>
#include <fstream>
#include <system_error>
#include <unordered_set>

#ifndef _WIN32
#include <sys/stat.h>
#endif

#include "rancha/cover_store.h"  // isAutoCoverName
#include "rancha/file_kinds.h"
#include "rancha/launch.h"  // splitChapterTarget
#include "rancha/sha1.h"

namespace fs = std::filesystem;

namespace rancha {
namespace {

struct Stamp {
  long long mtimeMs = 0;
  unsigned long long size = 0;
};

// Like Node's fs.stat: the change time in whole milliseconds and the size (folders too).
std::optional<Stamp> stampOf(const fs::path& path) {
#ifdef _WIN32
  std::error_code ec;
  const auto status = fs::status(path, ec);
  if (ec || !fs::exists(status)) return std::nullopt;
  const auto written = fs::last_write_time(path, ec);
  if (ec) return std::nullopt;
  const auto system = std::chrono::clock_cast<std::chrono::system_clock>(written);
  Stamp stamp;
  stamp.mtimeMs = std::chrono::floor<std::chrono::milliseconds>(system.time_since_epoch()).count();
  if (!fs::is_directory(status)) {  // Node reports 0 for a folder on Windows
    stamp.size = fs::file_size(path, ec);
    if (ec) return std::nullopt;
  }
  return stamp;
#else
  struct stat info {};
  if (::stat(path.c_str(), &info) != 0) return std::nullopt;
  Stamp stamp;
  // Node: mtimeMs = sec * 1000 + nsec / 1e6, then Math.floor in autoCovers.ts.
  const double ms = static_cast<double>(info.st_mtim.tv_sec) * 1000.0 + static_cast<double>(info.st_mtim.tv_nsec) / 1e6;
  stamp.mtimeMs = static_cast<long long>(std::floor(ms));
  stamp.size = static_cast<unsigned long long>(info.st_size);
  return stamp;
#endif
}

void removeQuietly(const fs::path& path) {
  std::error_code ec;
  fs::remove(path, ec);
}

}  // namespace

std::string autoCoverIdHash(std::string_view itemId) { return sha1Hex(itemId); }

std::optional<std::string> autoCoverName(std::string_view itemId, const fs::path& bookPath) {
  const auto stamp = stampOf(bookPath);
  if (!stamp || stamp->mtimeMs < 0) return std::nullopt;  // a name never holds a minus sign
  std::string name = autoCoverIdHash(itemId) + "-" + std::to_string(stamp->mtimeMs) + "-" + std::to_string(stamp->size) + ".jpg";
  if (!isAutoCoverName(name)) return std::nullopt;  // a number too long for the pattern
  return name;
}

AutoCoverStore::AutoCoverStore(fs::path dir) : dir_(std::move(dir)) { fs::create_directories(dir_); }

bool AutoCoverStore::wants(const Item& item) {
  return (item.kind == ItemKind::Readable || item.kind == ItemKind::Video) && item.target && !item.target->empty() &&
         !item.coverFile;
}

std::optional<std::string> AutoCoverStore::nameFor(const Item& item) const {
  if (!wants(item)) return std::nullopt;
  return autoCoverName(item.id, pathFromUtf8(splitChapterTarget(*item.target).path));
}

std::optional<fs::path> AutoCoverStore::pathOf(std::string_view name) const {
  if (!isAutoCoverName(name)) return std::nullopt;
  fs::path path = dir_ / fs::path(std::string(name));
  std::error_code ec;
  if (!fs::is_regular_file(path, ec)) return std::nullopt;
  return path;
}

bool AutoCoverStore::store(std::string_view name, std::string_view jpegBytes) const {
  if (!isAutoCoverName(name) || jpegBytes.empty()) return false;
  const std::string prefix = std::string(name.substr(0, 40)) + "-";
  std::error_code ec;
  for (fs::directory_iterator it(dir_, ec), end; !ec && it != end; it.increment(ec)) {
    const std::string old = utf8Of(it->path().filename());
    if (old != name && old.rfind(prefix, 0) == 0) removeQuietly(it->path());  // an older version of this cover
  }
  const fs::path target = dir_ / fs::path(std::string(name));
  const fs::path temp = dir_ / fs::path(std::string(name) + ".tmp");
  {
    std::ofstream file(temp, std::ios::binary | std::ios::trunc);
    if (!file) return false;
    file.write(jpegBytes.data(), static_cast<std::streamsize>(jpegBytes.size()));
    if (!file) {
      file.close();
      removeQuietly(temp);
      return false;
    }
  }
  fs::rename(temp, target, ec);
  if (ec) {
    removeQuietly(temp);
    return false;
  }
  return true;
}

int AutoCoverStore::sweep(const std::vector<std::string>& itemIds) const {
  std::unordered_set<std::string> keep;
  for (const auto& id : itemIds) keep.insert(autoCoverIdHash(id));
  std::vector<fs::path> doomed;
  std::error_code ec;
  for (fs::directory_iterator it(dir_, ec), end; !ec && it != end; it.increment(ec)) {
    const std::string name = utf8Of(it->path().filename());
    std::error_code typeError;
    if (fs::is_directory(it->path(), typeError)) continue;  // only files are ever ours
    if (!isAutoCoverName(name) || keep.count(name.substr(0, 40)) == 0) doomed.push_back(it->path());
  }
  int removed = 0;
  for (const auto& path : doomed) {
    std::error_code removeError;
    if (fs::remove(path, removeError)) ++removed;
  }
  return removed;
}

}  // namespace rancha
