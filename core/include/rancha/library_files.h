#pragma once
// LIBRARY FILES: Rancha's managed folder, the recoverable Trash, per-source manifests and the matching rules
// that follow renames/moves while keeping item ids, tags, covers, progress and reading state.
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "rancha/file_identity.h"
#include "rancha/folder_scan.h"
#include "rancha/item.h"

namespace rancha::files {

inline constexpr int kTrashRetentionDays = 30;
inline constexpr std::int64_t kTrashRetentionMs = 30LL * 24 * 60 * 60 * 1000;

/// Milliseconds since 1970-01-01 (UTC), the same clock the library database uses.
std::int64_t nowMs();

/// The folder Rancha manages: ~/Rancha (or %USERPROFILE%\Rancha on Windows). RANCHA_MANAGED_ROOT overrides it
/// (used by tests). The hidden Trash is inside it at .trash.
std::filesystem::path managedRoot();
std::filesystem::path trashFolder(const std::filesystem::path& root);
std::filesystem::path manifestsFolder(const std::filesystem::path& appDataRoot);

/// Where standalone (parentless) files are kept, classified by kind and library section ("Video", "Music"...).
std::string managedSectionName(ItemKind kind, const std::string& libraryParentId);
std::filesystem::path managedSectionFolder(ItemKind kind, const std::string& libraryParentId,
                                           const std::filesystem::path& root);

/// Moves a standalone file into the managed folder, picking a free name on a clash.
/// Returns the new path, or nullopt with `error` explaining what went wrong.
std::optional<std::filesystem::path> importStandaloneFile(const std::filesystem::path& source, ItemKind kind,
                                                          const std::string& libraryParentId,
                                                          const std::optional<std::filesystem::path>& rootOverride = std::nullopt,
                                                          std::string* error = nullptr);

// ---- small safe file-system helpers
std::filesystem::path uniqueDestination(const std::filesystem::path& folder, const std::string& name,
                                        bool isDirectory = false);
bool movePath(const std::filesystem::path& from, const std::filesystem::path& to, std::string* error = nullptr);
bool copyPath(const std::filesystem::path& from, const std::filesystem::path& to, std::string* error = nullptr);
std::uint64_t pathSize(const std::filesystem::path& path);

// ---- per-source manifest (itemId <-> relative path, identity, size, mtime, partial hash, lifecycle state)
struct ManifestEntry {
  std::string itemId;
  std::string collectionId;  // directories: the library collection that shows this folder
  std::string relativePath;  // '/' separated, relative to the source root
  std::string absolutePath;
  std::string kind = "file";  // "file" | "directory"
  std::string scanName;       // the name the scanner/menu derives from the file name
  PathInfo info;
  std::string partialHash;
  std::string state = "available";  // available | missing | unplugged | moved | deleted
  std::int64_t missingSince = 0;
  bool autoName = false;  // the item name was still derived from the file/folder name (safe to follow a rename)
  nlohmann::json toJson() const;
  static ManifestEntry fromJson(const nlohmann::json& json);
};
struct SourceManifest {
  int version = 1;
  std::string root;
  std::string volumeId;
  std::string content;
  std::vector<ManifestEntry> entries;
  DirCache dirCache;
  std::int64_t updatedAt = 0;
  nlohmann::json toJson() const;
  static SourceManifest fromJson(const nlohmann::json& json);
};
std::string manifestKey(const std::string& sourceRoot, const std::string& content);
std::filesystem::path manifestFile(const std::filesystem::path& directory, const std::string& sourceRoot,
                                   const std::string& content);
SourceManifest loadManifest(const std::filesystem::path& file);
bool saveManifest(const std::filesystem::path& file, const SourceManifest& manifest, std::string* error = nullptr);

// ---- scan flattening and rename/move matching
struct ScanEntry {
  std::string relativePath;
  std::string absolutePath;
  std::string name;
  bool isDirectory = false;
  ItemKind kind = ItemKind::Collection;
  PathInfo info;
  bool suggested = true;
  bool duplicate = false;
  bool isComicFolder = false;
  std::string partialHash;
  int depth = 0;
};
std::vector<ScanEntry> flattenScan(const FolderScan& scan);

enum class MatchReason { None, Path, Identity, SizeAndMtime, PartialHash };
struct ManifestMatch {
  // One slot per manifest entry and per scan entry; nullopt means "nothing matched".
  std::vector<std::optional<std::size_t>> oldToNew;
  std::vector<std::optional<std::size_t>> newToOld;
  std::vector<MatchReason> reasons;  // aligned with oldToNew
};
ManifestMatch matchManifest(const SourceManifest& manifest, const std::vector<ScanEntry>& scan,
                            bool computeHashes = true);

// ---- Trash (.trash inside the managed folder), kept for 30 days and emptyable earlier
struct TrashEntry {
  std::string id;
  std::string name;
  ItemKind kind = ItemKind::Collection;
  std::string itemId;
  std::string originalPath;
  std::string storedPath;  // relative to the .trash folder ("items/<id>")
  std::int64_t sizeBytes = 0;
  std::int64_t deletedAt = 0;
  std::int64_t expiresAt = 0;
  bool isDirectory = false;
  std::string snapshot;  // JSON: the deleted library item and its reading state (for restore/undo)
  nlohmann::json toJson() const;
  static TrashEntry fromJson(const nlohmann::json& json);
};
struct TrashPurgeResult {
  int entries = 0;
  std::uint64_t bytes = 0;
  int failed = 0;
  std::string error;
};
class TrashStore {
 public:
  explicit TrashStore(std::filesystem::path managedRoot);

  void setRoot(std::filesystem::path managedRoot);
  const std::filesystem::path& root() const { return root_; }
  std::filesystem::path trashDir() const;
  std::filesystem::path itemsDir() const;
  std::filesystem::path indexPath() const;

  bool load(std::string* error = nullptr);
  bool save(std::string* error = nullptr) const;
  const std::vector<TrashEntry>& entries() const { return entries_; }
  std::uint64_t totalBytes() const;
  bool contains(const std::string& id) const;

  std::optional<TrashEntry> moveToTrash(const std::filesystem::path& source, const std::string& itemId,
                                        const std::string& name, ItemKind kind, const std::string& snapshot,
                                        std::int64_t now, std::string* error = nullptr);
  /// Keeps only a library snapshot (the file was already missing). Restoring brings the library entry back.
  std::optional<TrashEntry> addSnapshotOnly(const std::string& itemId, const std::string& name, ItemKind kind,
                                            const std::string& snapshot, std::int64_t now,
                                            std::string* error = nullptr);
  std::optional<std::filesystem::path> restore(const std::string& entryId,
                                               const std::optional<std::filesystem::path>& destination = std::nullopt,
                                               std::string* error = nullptr);
  TrashPurgeResult purgeExpired(std::int64_t now);
  TrashPurgeResult emptyAll();
  bool removeEntry(const std::string& entryId, bool deleteFiles = true);
  TrashPurgeResult dropEntry(const std::string& entryId);  // remove from index only, keep files (used for rollback)

 private:
  std::filesystem::path storedAbsolute(const TrashEntry& entry) const;
  std::filesystem::path root_;
  std::vector<TrashEntry> entries_;
  bool loaded_ = false;
};

}  // namespace rancha::files
