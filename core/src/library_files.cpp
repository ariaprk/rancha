#include "rancha/library_files.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <system_error>

#include "rancha/data_paths.h"
#include "rancha/file_kinds.h"
#include "rancha/item_repository.h"
#include "rancha/sha1.h"

namespace rancha::files {

namespace fs = std::filesystem;

std::int64_t nowMs() {
  using namespace std::chrono;
  return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

std::filesystem::path managedRoot() { return rancha::ranchaFolder(); }

std::filesystem::path trashFolder(const std::filesystem::path& root) { return root / ".trash"; }

std::filesystem::path manifestsFolder(const std::filesystem::path& appDataRoot) { return appDataRoot / "manifests"; }

std::string managedSectionName(ItemKind kind, const std::string& libraryParentId) {
  switch (kind) {
    case ItemKind::Audio: return "Music";
    case ItemKind::Video: return "Video";
    case ItemKind::Readable: return "Reading";
    case ItemKind::Launchable: return libraryParentId == "apps" ? "Applications" : "Games";
    case ItemKind::Collection: break;
  }
  return "Collections";
}

std::filesystem::path managedSectionFolder(ItemKind kind, const std::string& libraryParentId,
                                           const std::filesystem::path& root) {
  return root / managedSectionName(kind, libraryParentId);
}

std::filesystem::path uniqueDestination(const std::filesystem::path& folder, const std::string& name, bool isDirectory) {
  const fs::path base = folder / pathFromUtf8(name);
  std::error_code ec;
  if (!fs::exists(base, ec)) return base;
  fs::path stem = base.stem();
  const fs::path extension = isDirectory ? fs::path() : base.extension();
  for (int n = 2; n < 100000; ++n) {
    fs::path candidate = folder / (utf8Of(stem) + " (" + std::to_string(n) + ")" + utf8Of(extension));
    if (!fs::exists(candidate, ec)) return candidate;
  }
  return base;
}

bool copyPath(const std::filesystem::path& from, const std::filesystem::path& to, std::string* error) {
  std::error_code ec;
  const fs::file_status status = fs::symlink_status(from, ec);
  if (ec) {
    if (error) *error = "Could not read " + utf8Of(from) + ": " + ec.message();
    return false;
  }
  if (to.has_parent_path()) fs::create_directories(to.parent_path(), ec);
  ec.clear();
  if (fs::is_symlink(status)) {
    const fs::path target = fs::read_symlink(from, ec);
    if (ec) {
      if (error) *error = ec.message();
      return false;
    }
    fs::copy_symlink(from, to, ec);
  } else if (fs::is_directory(status)) {
    fs::copy(from, to, fs::copy_options::recursive | fs::copy_options::copy_symlinks, ec);
  } else {
    fs::copy_file(from, to, fs::copy_options::none, ec);
  }
  if (ec) {
    if (error) *error = "Could not copy " + utf8Of(from) + " to " + utf8Of(to) + ": " + ec.message();
    std::error_code ignored;
    fs::remove_all(to, ignored);
    return false;
  }
  return true;
}

bool movePath(const std::filesystem::path& from, const std::filesystem::path& to, std::string* error) {
  std::error_code ec;
  fs::file_status status = fs::symlink_status(from, ec);
  if (ec || !fs::exists(status)) {
    if (error) *error = "The file no longer exists: " + utf8Of(from);
    return false;
  }
  if (fs::exists(fs::symlink_status(to, ec)) && !ec) {
    if (error) *error = "The destination already exists: " + utf8Of(to);
    return false;
  }
  ec.clear();
  if (to.has_parent_path()) fs::create_directories(to.parent_path(), ec);
  ec.clear();
  fs::rename(from, to, ec);
  if (!ec) return true;
  // A move across drives/filesystems cannot be renamed: copy everything, then remove the old path.
  ec.clear();
  if (!copyPath(from, to, error)) return false;
  ec.clear();
  fs::remove_all(from, ec);
  if (ec) {
    if (error) *error = "Copied the file, but could not remove the old one: " + ec.message();
    return false;
  }
  return true;
}

std::uint64_t pathSize(const std::filesystem::path& path) {
  std::error_code ec;
  const fs::file_status status = fs::symlink_status(path, ec);
  if (ec) return 0;
  if (fs::is_regular_file(status)) {
    std::uintmax_t size = fs::file_size(path, ec);
    return ec ? 0 : static_cast<std::uint64_t>(size);
  }
  if (!fs::is_directory(status)) return 0;
  std::uint64_t total = 0;
  fs::recursive_directory_iterator it(path, fs::directory_options::skip_permission_denied, ec);
  if (ec) return 0;
  for (const auto end = fs::recursive_directory_iterator(); it != end; it.increment(ec)) {
    if (ec) break;
    std::error_code entryError;
    const fs::file_status entryStatus = it->symlink_status(entryError);
    if (entryError || !fs::is_regular_file(entryStatus)) continue;
    const std::uintmax_t size = it->file_size(entryError);
    if (!entryError) total += size;
  }
  return total;
}

std::optional<std::filesystem::path> importStandaloneFile(const std::filesystem::path& source, ItemKind kind,
                                                          const std::string& libraryParentId,
                                                          const std::optional<std::filesystem::path>& rootOverride,
                                                          std::string* error) {
  const fs::path root = rootOverride && !rootOverride->empty() ? *rootOverride : managedRoot();
  if (root.empty()) {
    if (error) *error = "Could not find the home folder for the Rancha folder.";
    return std::nullopt;
  }
  if (pathIsUnder(source, root)) return source;  // already inside Rancha's managed folder
  std::error_code ec;
  if (!fs::exists(fs::symlink_status(source, ec)) || ec) {
    if (error) *error = "The file no longer exists: " + utf8Of(source);
    return std::nullopt;
  }
  const fs::path section = managedSectionFolder(kind, libraryParentId, root);
  if (section != root) fs::create_directories(section, ec);
  if (ec) {
    if (error) *error = "Could not make the Rancha folder: " + ec.message();
    return std::nullopt;
  }
  const fs::path destination = uniqueDestination(section, utf8Of(source.filename()), false);
  if (!movePath(source, destination, error)) return std::nullopt;
  return destination;
}

// ------------------------------------------------------------------ manifest

namespace {

std::string stateFromString(const std::string& value) {
  if (value == "missing" || value == "unplugged" || value == "moved" || value == "deleted") return value;
  return "available";
}

nlohmann::json infoToJson(const PathInfo& info) {
  return nlohmann::json{{"exists", info.exists},         {"isDirectory", info.isDirectory},
                        {"isSymlink", info.isSymlink},   {"readable", info.readable},
                        {"device", info.device},         {"inode", info.inode},
                        {"volume", info.volume},         {"size", info.size},
                        {"mtimeNs", info.mtimeNs}};
}
PathInfo infoFromJson(const nlohmann::json& j) {
  PathInfo info;
  if (!j.is_object()) return info;
  info.exists = j.value("exists", false);
  info.isDirectory = j.value("isDirectory", false);
  info.isSymlink = j.value("isSymlink", false);
  info.readable = j.value("readable", true);
  info.device = j.value("device", std::uint64_t{0});
  info.inode = j.value("inode", std::uint64_t{0});
  info.volume = j.value("volume", std::uint64_t{0});
  info.size = j.value("size", std::int64_t{0});
  info.mtimeNs = j.value("mtimeNs", std::int64_t{0});
  return info;
}

nlohmann::json cacheToJson(const DirCache& cache) {
  nlohmann::json out = nlohmann::json::object();
  for (const auto& [path, entry] : cache) {
    nlohmann::json entries = nlohmann::json::array();
    for (const CachedDirent& dirent : entry.entries)
      entries.push_back({{"name", dirent.name},
                         {"isFile", dirent.isFile},
                         {"isDirectory", dirent.isDirectory},
                         {"isSymlink", dirent.isSymlink}});
    out[path] = {{"mtimeNs", entry.mtimeNs}, {"device", entry.device}, {"inode", entry.inode},
                 {"valid", entry.valid},     {"entries", entries}};
  }
  return out;
}

DirCache cacheFromJson(const nlohmann::json& j) {
  DirCache cache;
  if (!j.is_object()) return cache;
  for (auto it = j.begin(); it != j.end(); ++it) {
    if (!it.value().is_object()) continue;
    const nlohmann::json& value = it.value();
    DirCacheEntry entry;
    entry.mtimeNs = value.value("mtimeNs", std::int64_t{0});
    entry.device = value.value("device", std::uint64_t{0});
    entry.inode = value.value("inode", std::uint64_t{0});
    entry.valid = value.value("valid", false);
    if (value.contains("entries") && value["entries"].is_array()) {
      for (const auto& raw : value["entries"]) {
        if (!raw.is_object()) continue;
        entry.entries.push_back(CachedDirent{raw.value("name", std::string()),
                                             raw.value("isFile", false),
                                             raw.value("isDirectory", false),
                                             raw.value("isSymlink", false)});
      }
    }
    cache.emplace(it.key(), std::move(entry));
  }
  return cache;
}

}  // namespace

nlohmann::json ManifestEntry::toJson() const {
  return nlohmann::json{{"itemId", itemId},
                        {"collectionId", collectionId},
                        {"relativePath", relativePath},
                        {"absolutePath", absolutePath},
                        {"kind", kind},
                        {"scanName", scanName},
                        {"info", infoToJson(info)},
                        {"partialHash", partialHash},
                        {"state", state},
                        {"missingSince", missingSince},
                        {"autoName", autoName}};
}

ManifestEntry ManifestEntry::fromJson(const nlohmann::json& j) {
  ManifestEntry entry;
  if (!j.is_object()) return entry;
  entry.itemId = j.value("itemId", std::string());
  entry.collectionId = j.value("collectionId", std::string());
  entry.relativePath = j.value("relativePath", std::string());
  entry.absolutePath = j.value("absolutePath", std::string());
  entry.kind = j.value("kind", std::string("file"));
  entry.scanName = j.value("scanName", std::string());
  entry.info = infoFromJson(j.value("info", nlohmann::json::object()));
  entry.partialHash = j.value("partialHash", std::string());
  entry.state = stateFromString(j.value("state", std::string("available")));
  entry.missingSince = j.value("missingSince", std::int64_t{0});
  entry.autoName = j.value("autoName", false);
  return entry;
}

nlohmann::json SourceManifest::toJson() const {
  nlohmann::json list = nlohmann::json::array();
  for (const ManifestEntry& entry : entries) list.push_back(entry.toJson());
  return nlohmann::json{{"version", version},   {"root", root},
                        {"volumeId", volumeId}, {"content", content},
                        {"entries", list},      {"dirCache", cacheToJson(dirCache)},
                        {"updatedAt", updatedAt}};
}

SourceManifest SourceManifest::fromJson(const nlohmann::json& j) {
  SourceManifest manifest;
  if (!j.is_object()) return manifest;
  manifest.version = j.value("version", 1);
  manifest.root = j.value("root", std::string());
  manifest.volumeId = j.value("volumeId", std::string());
  manifest.content = j.value("content", std::string());
  manifest.updatedAt = j.value("updatedAt", std::int64_t{0});
  if (j.contains("entries") && j["entries"].is_array())
    for (const auto& entry : j["entries"]) manifest.entries.push_back(ManifestEntry::fromJson(entry));
  manifest.dirCache = cacheFromJson(j.value("dirCache", nlohmann::json::object()));
  return manifest;
}

std::string manifestKey(const std::string& sourceRoot, const std::string& content) {
  return sha1Hex(normalizedPathKey(sourceRoot) + "\n" + content);
}

std::filesystem::path manifestFile(const std::filesystem::path& directory, const std::string& sourceRoot,
                                   const std::string& content) {
  return directory / (manifestKey(sourceRoot, content) + ".json");
}

SourceManifest loadManifest(const std::filesystem::path& file) {
  std::ifstream in(file, std::ios::binary);
  if (!in) return {};
  try {
    nlohmann::json j = nlohmann::json::parse(in, nullptr, false);
    if (j.is_discarded()) return {};
    return SourceManifest::fromJson(j);
  } catch (...) {
    return {};
  }
}

bool saveManifest(const std::filesystem::path& file, const SourceManifest& manifest, std::string* error) {
  std::error_code ec;
  if (file.has_parent_path()) fs::create_directories(file.parent_path(), ec);
  const fs::path temp = file.string() + ".tmp";
  {
    std::ofstream out(temp, std::ios::binary | std::ios::trunc);
    if (!out) {
      if (error) *error = "Could not write " + utf8Of(file);
      return false;
    }
    out << manifest.toJson().dump(1);
    if (!out.good()) {
      if (error) *error = "Could not write " + utf8Of(file);
      return false;
    }
  }
  ec.clear();
  fs::rename(temp, file, ec);
  if (ec) {
    std::error_code removeError;
    fs::remove(file, removeError);
    ec.clear();
    fs::rename(temp, file, ec);
  }
  if (ec) {
    if (error) *error = ec.message();
    return false;
  }
  return true;
}

// ------------------------------------------------------------------ matching

std::vector<ScanEntry> flattenScan(const FolderScan& scan) {
  std::vector<ScanEntry> out;
  std::function<void(const ScanNode&, int)> walk = [&](const ScanNode& node, int depth) {
    const bool collection = node.kind == ItemKind::Collection;
    const std::string path = node.target && !node.target->empty() ? *node.target : node.id;
    ScanEntry entry;
    entry.relativePath = relativeToUtf8(collection ? node.id : path, scan.rootPath);
    entry.absolutePath = path;
    entry.name = node.name;
    entry.isDirectory = collection;
    entry.kind = node.kind;
    entry.suggested = node.suggested;
    entry.duplicate = node.duplicate;
    entry.depth = depth;
    entry.info.device = node.device;
    entry.info.inode = node.inode;
    entry.info.size = node.size;
    entry.info.mtimeNs = node.mtimeNs;
    entry.info.exists = node.infoValid;
    entry.info.readable = node.infoValid;
    entry.info.isDirectory = collection;
    if (!collection && !node.children.empty()) entry.isDirectory = true;
    if (!collection) {
      const PathInfo disk = pathInfoUtf8(path, true);
      if (node.infoValid) {
        entry.info.isDirectory = disk.isDirectory;
        entry.info.isSymlink = disk.isSymlink;
      }
      if (!entry.info.isDirectory && entry.info.readable) entry.partialHash = partialFileHashUtf8(path);
    }
    if (!entry.relativePath.empty()) out.push_back(std::move(entry));
    for (const ScanNode& child : node.children) walk(child, depth + 1);
  };
  for (const ScanNode& node : scan.nodes) walk(node, 0);
  return out;
}

ManifestMatch matchManifest(const SourceManifest& manifest, const std::vector<ScanEntry>& scan, bool computeHashes) {
  ManifestMatch match;
  match.oldToNew.assign(manifest.entries.size(), std::nullopt);
  match.newToOld.assign(scan.size(), std::nullopt);
  match.reasons.assign(manifest.entries.size(), MatchReason::None);

  auto oldMatchesKind = [&](const ManifestEntry& old, const ScanEntry& entry) {
    const bool oldDir = old.kind == "directory";
    return oldDir == entry.isDirectory;
  };
  auto pair = [&](std::size_t oldIndex, std::size_t newIndex, MatchReason reason) {
    match.oldToNew[oldIndex] = newIndex;
    match.newToOld[newIndex] = oldIndex;
    match.reasons[oldIndex] = reason;
  };

  // 1. The same relative path.
  for (std::size_t oi = 0; oi < manifest.entries.size(); ++oi) {
    const ManifestEntry& old = manifest.entries[oi];
    if (old.state == "deleted" || old.relativePath.empty()) continue;
    const std::string oldPath = normalizedPathKey(old.relativePath);
    for (std::size_t ni = 0; ni < scan.size(); ++ni) {
      if (match.newToOld[ni] || !oldMatchesKind(old, scan[ni])) continue;
      if (normalizedPathKey(scan[ni].relativePath) == oldPath) {
        pair(oi, ni, MatchReason::Path);
        break;
      }
    }
  }

  // 2. The same file-system identity (survives a rename or a move on the same volume).
  for (std::size_t oi = 0; oi < manifest.entries.size(); ++oi) {
    if (match.oldToNew[oi]) continue;
    const ManifestEntry& old = manifest.entries[oi];
    if (old.state == "deleted" || old.info.device == 0 || old.info.inode == 0) continue;
    for (std::size_t ni = 0; ni < scan.size(); ++ni) {
      if (match.newToOld[ni] || !oldMatchesKind(old, scan[ni])) continue;
      const ScanEntry& entry = scan[ni];
      if (entry.info.device == old.info.device && entry.info.inode == old.info.inode) {
        pair(oi, ni, MatchReason::Identity);
        break;
      }
    }
  }

  // 3. Same size and modification time (a move to another volume changes the inode/device).
  for (std::size_t oi = 0; oi < manifest.entries.size(); ++oi) {
    if (match.oldToNew[oi]) continue;
    const ManifestEntry& old = manifest.entries[oi];
    if (old.kind == "directory" || old.state == "deleted" || old.info.mtimeNs == 0) continue;
    for (std::size_t ni = 0; ni < scan.size(); ++ni) {
      if (match.newToOld[ni] || scan[ni].isDirectory) continue;
      const ScanEntry& entry = scan[ni];
      if (entry.info.size == old.info.size && entry.info.mtimeNs == old.info.mtimeNs) {
        pair(oi, ni, MatchReason::SizeAndMtime);
        break;
      }
    }
  }

  // 4. Partial content hash (catches a renamed copy whose times changed too).
  if (computeHashes) {
    for (std::size_t oi = 0; oi < manifest.entries.size(); ++oi) {
      if (match.oldToNew[oi]) continue;
      const ManifestEntry& old = manifest.entries[oi];
      if (old.kind == "directory" || old.state == "deleted") continue;
      std::string oldHash = old.partialHash;
      if (oldHash.empty() && !old.absolutePath.empty()) {
        const PathInfo info = pathInfoUtf8(old.absolutePath, true);
        if (info.exists && !info.isDirectory && info.readable) oldHash = partialFileHashUtf8(old.absolutePath);
      }
      if (oldHash.empty()) continue;
      for (std::size_t ni = 0; ni < scan.size(); ++ni) {
        if (match.newToOld[ni] || scan[ni].isDirectory) continue;
        const std::string newHash = partialFileHashUtf8(scan[ni].absolutePath);
        if (!newHash.empty() && newHash == oldHash) {
          pair(oi, ni, MatchReason::PartialHash);
          break;
        }
      }
    }
  }
  return match;
}

// ------------------------------------------------------------------ Trash

nlohmann::json TrashEntry::toJson() const {
  return nlohmann::json{{"id", id},
                        {"name", name},
                        {"kind", rancha::toString(kind)},
                        {"itemId", itemId},
                        {"originalPath", originalPath},
                        {"storedPath", storedPath},
                        {"sizeBytes", sizeBytes},
                        {"deletedAt", deletedAt},
                        {"expiresAt", expiresAt},
                        {"isDirectory", isDirectory},
                        {"snapshot", snapshot}};
}

TrashEntry TrashEntry::fromJson(const nlohmann::json& j) {
  TrashEntry entry;
  if (!j.is_object()) return entry;
  entry.id = j.value("id", std::string());
  entry.name = j.value("name", std::string());
  entry.kind = rancha::itemKindFromString(j.value("kind", std::string()));
  entry.itemId = j.value("itemId", std::string());
  entry.originalPath = j.value("originalPath", std::string());
  entry.storedPath = j.value("storedPath", std::string());
  entry.sizeBytes = j.value("sizeBytes", std::int64_t{0});
  entry.deletedAt = j.value("deletedAt", std::int64_t{0});
  entry.expiresAt = j.value("expiresAt", std::int64_t{0});
  entry.isDirectory = j.value("isDirectory", false);
  entry.snapshot = j.value("snapshot", std::string());
  return entry;
}

TrashStore::TrashStore(std::filesystem::path managedRoot) : root_(std::move(managedRoot)) {}

void TrashStore::setRoot(std::filesystem::path managedRoot) {
  if (root_ != managedRoot) {
    root_ = std::move(managedRoot);
    entries_.clear();
    loaded_ = false;
  }
}

std::filesystem::path TrashStore::trashDir() const { return trashFolder(root_); }
std::filesystem::path TrashStore::itemsDir() const { return trashDir() / "items"; }
std::filesystem::path TrashStore::indexPath() const { return trashDir() / "trash.json"; }

std::filesystem::path TrashStore::storedAbsolute(const TrashEntry& entry) const {
  return trashDir() / pathFromUtf8(entry.storedPath);
}

bool TrashStore::load(std::string* error) {
  entries_.clear();
  loaded_ = true;
  std::ifstream in(indexPath(), std::ios::binary);
  if (!in) return true;  // no Trash yet
  try {
    nlohmann::json j = nlohmann::json::parse(in, nullptr, false);
    if (j.is_discarded() || !j.is_object()) {
      if (error) *error = "The Trash index is damaged.";
      return false;
    }
    if (j.contains("entries") && j["entries"].is_array())
      for (const auto& raw : j["entries"]) entries_.push_back(TrashEntry::fromJson(raw));
    return true;
  } catch (const std::exception& exception) {
    if (error) *error = exception.what();
    return false;
  }
}

bool TrashStore::save(std::string* error) const {
  std::error_code ec;
  fs::create_directories(trashDir(), ec);
  if (ec) {
    if (error) *error = "Could not make the Trash folder: " + ec.message();
    return false;
  }
  nlohmann::json list = nlohmann::json::array();
  for (const TrashEntry& entry : entries_) list.push_back(entry.toJson());
  nlohmann::json root = {{"version", 1}, {"entries", list}};
  const fs::path temp = indexPath().string() + ".tmp";
  {
    std::ofstream out(temp, std::ios::binary | std::ios::trunc);
    if (!out) {
      if (error) *error = "Could not write the Trash index.";
      return false;
    }
    out << root.dump(1);
    if (!out.good()) {
      if (error) *error = "Could not write the Trash index.";
      return false;
    }
  }
  ec.clear();
  fs::rename(temp, indexPath(), ec);
  if (ec) {
    std::error_code removeError;
    fs::remove(indexPath(), removeError);
    ec.clear();
    fs::rename(temp, indexPath(), ec);
  }
  if (ec) {
    if (error) *error = ec.message();
    return false;
  }
  return true;
}

std::uint64_t TrashStore::totalBytes() const {
  std::uint64_t total = 0;
  for (const TrashEntry& entry : entries_) total += static_cast<std::uint64_t>(std::max<std::int64_t>(0, entry.sizeBytes));
  return total;
}

bool TrashStore::contains(const std::string& id) const {
  return std::any_of(entries_.begin(), entries_.end(), [&](const TrashEntry& entry) { return entry.id == id; });
}

std::optional<TrashEntry> TrashStore::moveToTrash(const std::filesystem::path& source, const std::string& itemId,
                                                  const std::string& name, ItemKind kind, const std::string& snapshot,
                                                  std::int64_t now, std::string* error) {
  if (!loaded_) load();
  std::error_code ec;
  const fs::file_status status = fs::symlink_status(source, ec);
  if (ec || !fs::exists(status)) {
    if (error) *error = "The file no longer exists: " + utf8Of(source);
    return std::nullopt;
  }
  if (root_.empty()) {
    if (error) *error = "Could not find the Rancha folder for the Trash.";
    return std::nullopt;
  }
  fs::create_directories(itemsDir(), ec);
  if (ec) {
    if (error) *error = "Could not make the Trash folder: " + ec.message();
    return std::nullopt;
  }
  TrashEntry entry;
  entry.id = randomUuid();
  entry.name = name.empty() ? utf8Of(source.filename()) : name;
  entry.kind = kind;
  entry.itemId = itemId;
  entry.originalPath = utf8Of(source.lexically_normal());
  std::string cleanName = utf8Of(source.filename());
  for (char& c : cleanName)
    if (c == '/' || c == '\\' || c == ':') c = '_';
  if (cleanName.empty()) cleanName = "item";
  entry.storedPath = "items/" + entry.id + "-" + cleanName;
  entry.sizeBytes = static_cast<std::int64_t>(pathSize(source));
  entry.deletedAt = now;
  entry.expiresAt = now + kTrashRetentionMs;
  entry.isDirectory = fs::is_directory(status);
  entry.snapshot = snapshot;
  const fs::path destination = storedAbsolute(entry);
  if (!movePath(source, destination, error)) return std::nullopt;
  entries_.push_back(entry);
  std::string saveError;
  if (!save(&saveError)) {
    entries_.pop_back();
    std::string rollbackError;
    movePath(destination, source, &rollbackError);
    if (error) *error = "Could not update the Trash list: " + saveError;
    return std::nullopt;
  }
  return entry;
}

std::optional<TrashEntry> TrashStore::addSnapshotOnly(const std::string& itemId, const std::string& name,
                                                      ItemKind kind, const std::string& snapshot, std::int64_t now,
                                                      std::string* error) {
  if (!loaded_) load();
  TrashEntry entry;
  entry.id = randomUuid();
  entry.name = name;
  entry.kind = kind;
  entry.itemId = itemId;
  entry.deletedAt = now;
  entry.expiresAt = now + kTrashRetentionMs;
  entry.snapshot = snapshot;
  entry.isDirectory = kind == ItemKind::Collection;
  entries_.push_back(entry);
  std::string saveError;
  if (!save(&saveError)) {
    entries_.pop_back();
    if (error) *error = "Could not update the Trash list: " + saveError;
    return std::nullopt;
  }
  return entry;
}

std::optional<std::filesystem::path> TrashStore::restore(const std::string& entryId,
                                                         const std::optional<std::filesystem::path>& destination,
                                                         std::string* error) {
  if (!loaded_) load();
  const auto found = std::find_if(entries_.begin(), entries_.end(), [&](const TrashEntry& entry) { return entry.id == entryId; });
  if (found == entries_.end()) {
    if (error) *error = "This Trash entry no longer exists.";
    return std::nullopt;
  }
  std::error_code ec;
  fs::path target = destination && !destination->empty() ? *destination : pathFromUtf8(found->originalPath);
  if (!found->storedPath.empty()) {
    const fs::path stored = storedAbsolute(*found);
    if (!fs::exists(fs::symlink_status(stored, ec)) || ec) {
      if (error) *error = "The Trashed file is no longer in the Trash folder.";
      return std::nullopt;
    }
    if (target.has_parent_path()) fs::create_directories(target.parent_path(), ec);
    if (fs::exists(fs::symlink_status(target, ec)) && !ec)
      target = uniqueDestination(target.parent_path(), utf8Of(target.filename()), found->isDirectory);
    if (!movePath(stored, target, error)) return std::nullopt;
  }
  const TrashEntry backup = *found;
  const std::size_t index = static_cast<std::size_t>(found - entries_.begin());
  entries_.erase(found);
  std::string saveError;
  if (!save(&saveError)) {
    // The file is back in place, but the index could not be updated. Put the file back in the Trash
    // so the on-disk index and the files stay in sync.
    if (!backup.storedPath.empty()) {
      const fs::path stored = storedAbsolute(backup);
      std::string rollbackError;
      movePath(target, stored, &rollbackError);
    }
    entries_.insert(entries_.begin() + static_cast<std::ptrdiff_t>(index), backup);
    if (error) *error = "Could not update the Trash list: " + saveError;
    return std::nullopt;
  }
  return target;
}

TrashPurgeResult TrashStore::purgeExpired(std::int64_t now) {
  if (!loaded_) load();
  TrashPurgeResult result;
  std::vector<TrashEntry> kept;
  bool changed = false;
  for (TrashEntry entry : entries_) {
    const std::int64_t expires = entry.expiresAt > 0 ? entry.expiresAt : entry.deletedAt + kTrashRetentionMs;
    if (expires <= now) {
      std::error_code ec;
      if (!entry.storedPath.empty()) fs::remove_all(storedAbsolute(entry), ec);
      if (ec) {
        // Keep entries whose files could not be removed (in use, read-only, drive disconnected, ...)
        // so a later pass can retry instead of losing track of the files.
        result.failed += 1;
        if (result.error.empty()) result.error = ec.message();
        kept.push_back(std::move(entry));
        continue;
      }
      result.entries += 1;
      result.bytes += static_cast<std::uint64_t>(std::max<std::int64_t>(0, entry.sizeBytes));
      changed = true;
    } else {
      kept.push_back(std::move(entry));
    }
  }
  if (changed) {
    entries_ = std::move(kept);
    std::string saveError;
    if (!save(&saveError)) {
      result.error = result.error.empty() ? "Could not update the Trash list: " + saveError
                                          : result.error + "; could not update the Trash list: " + saveError;
      // Reload the index so memory matches what is on disk.
      load();
    }
  }
  return result;
}

TrashPurgeResult TrashStore::emptyAll() {
  if (!loaded_) load();
  TrashPurgeResult result;
  std::vector<TrashEntry> kept;
  bool changed = false;
  for (TrashEntry entry : entries_) {
    std::error_code ec;
    if (!entry.storedPath.empty()) fs::remove_all(storedAbsolute(entry), ec);
    if (ec) {
      result.failed += 1;
      if (result.error.empty()) result.error = ec.message();
      kept.push_back(std::move(entry));
      continue;
    }
    result.entries += 1;
    result.bytes += static_cast<std::uint64_t>(std::max<std::int64_t>(0, entry.sizeBytes));
    changed = true;
  }
  if (changed) {
    entries_ = std::move(kept);
    std::string saveError;
    if (!save(&saveError)) {
      result.error = result.error.empty() ? "Could not update the Trash list: " + saveError
                                          : result.error + "; could not update the Trash list: " + saveError;
      load();
    }
  }
  return result;
}

bool TrashStore::removeEntry(const std::string& entryId, bool deleteFiles) {
  if (!loaded_) load();
  const auto found = std::find_if(entries_.begin(), entries_.end(), [&](const TrashEntry& entry) { return entry.id == entryId; });
  if (found == entries_.end()) return false;
  if (deleteFiles) {
    std::error_code ec;
    if (!found->storedPath.empty()) fs::remove_all(storedAbsolute(*found), ec);
    if (ec) return false;
  }
  const TrashEntry backup = *found;
  const std::size_t index = static_cast<std::size_t>(found - entries_.begin());
  entries_.erase(found);
  if (!save()) {
    entries_.insert(entries_.begin() + static_cast<std::ptrdiff_t>(index), backup);
    return false;
  }
  return true;
}

TrashPurgeResult TrashStore::dropEntry(const std::string& entryId) {
  TrashPurgeResult result;
  if (!loaded_) load();
  const auto found = std::find_if(entries_.begin(), entries_.end(), [&](const TrashEntry& entry) { return entry.id == entryId; });
  if (found == entries_.end()) return result;
  const TrashEntry backup = *found;
  const std::size_t index = static_cast<std::size_t>(found - entries_.begin());
  entries_.erase(found);
  if (!save(&result.error)) {
    entries_.insert(entries_.begin() + static_cast<std::ptrdiff_t>(index), backup);
    result.failed = 1;
    return result;
  }
  result.entries = 1;
  result.bytes = static_cast<std::uint64_t>(std::max<std::int64_t>(0, backup.sizeBytes));
  return result;
}

}  // namespace rancha::files
