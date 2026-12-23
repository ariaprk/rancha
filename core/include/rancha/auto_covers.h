#pragma once
// AUTOMATIC COVERS: a readable item (comic folder, .cbz, .cbr, PDF) that has no cover picture of its own shows the
// first page of the book; a video (or video collection) shows a frame of the video. The picture is made once and
// cached in its own folder ("cover-cache" in the data folder), separate from covers the user chose (those always win
// and are never touched here).
//
// Port of the cache part of the Electron app's src/main/autoCovers.ts. The cache file name holds the SHA-1 of the item
// id plus the book file's change stamp and size ("<sha1>-<mtime ms>-<size>.jpg", the same as Electron), so replacing
// the file makes a fresh cover, and both apps share one cache. The pictures themselves (first page decoded, resized,
// encoded as JPEG) are made by the app with Qt; this class only names, stores, finds and tidies the files.
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

#include "rancha/item.h"

namespace rancha {

/// sha1(item id) as 40 hex digits: the first part of every cache name of that item.
std::string autoCoverIdHash(std::string_view itemId);

/// "<hash>-<mtimeMs>-<size>.jpg" for a book file or folder; none when it cannot be read (missing).
/// mtimeMs is whole milliseconds since 1970 (like Math.floor(stat.mtimeMs)), size is stat's size (folders too).
std::optional<std::string> autoCoverName(std::string_view itemId, const std::filesystem::path& bookPath);

class AutoCoverStore {
 public:
  /// Creates the folder when it is missing. Throws std::filesystem::filesystem_error when that fails.
  explicit AutoCoverStore(std::filesystem::path dir);

  const std::filesystem::path& dir() const { return dir_; }

  /// Can this item have an automatic cover at all? Readable and video items with a target and no cover of their own.
  /// (Electron also makes them for songs; those come with the music step.)
  static bool wants(const Item& item);
  /// The cache name of an item's cover now (see autoCoverName), none when the item has none or its file is missing.
  std::optional<std::string> nameFor(const Item& item) const;

  /// The full path of a cached cover, or none if the name is invalid or the file is not there.
  std::optional<std::filesystem::path> pathOf(std::string_view name) const;
  /// Saves finished JPEG bytes under `name`, removing older versions of the same item's cover. False on failure.
  bool store(std::string_view name, std::string_view jpegBytes) const;

  /// A name whose cover could not be made this session: it is not tried again until the app restarts.
  void markFailed(const std::string& name) { failed_.insert(name); }
  bool failed(const std::string& name) const { return failed_.count(name) != 0; }

  /// Deletes cached covers of items that no longer exist, and files that are not cache names.
  /// Returns how many were removed.
  int sweep(const std::vector<std::string>& itemIds) const;

 private:
  std::filesystem::path dir_;
  std::unordered_set<std::string> failed_;
};

}  // namespace rancha
