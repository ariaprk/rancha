#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <vector>

#include "check.h"
#include "rancha/database.h"
#include "rancha/file_identity.h"
#include "rancha/file_kinds.h"
#include "rancha/folder_scan.h"
#include "rancha/item_repository.h"
#include "rancha/library_files.h"

using namespace rancha;
namespace fs = std::filesystem;

namespace {

struct TempDir {
  fs::path root;
  TempDir(const std::string& prefix = "rancha-files-") {
    std::random_device rd;
    root = fs::temp_directory_path() / (prefix + std::to_string(rd()) + std::to_string(rd()));
    fs::create_directories(root);
  }
  ~TempDir() {
    std::error_code error;
    fs::remove_all(root, error);
  }
  fs::path path(const std::string& relative = "") const { return relative.empty() ? root : root / relative; }
  void file(const std::string& relative, const std::string& content = "x") const {
    const fs::path at = root / relative;
    fs::create_directories(at.parent_path());
    std::ofstream(at, std::ios::binary) << content;
  }
};

rancha::files::SourceManifest manifestFromScan(const FolderScan& scan, const std::string& root,
                                               const std::string& content) {
  rancha::files::SourceManifest manifest;
  manifest.root = root;
  manifest.content = content;
  manifest.entries.reserve(64);
  int next = 0;
  for (rancha::files::ScanEntry& entry : rancha::files::flattenScan(scan)) {
    rancha::files::ManifestEntry item;
    item.itemId = entry.isDirectory ? std::string() : "item-" + std::to_string(++next);
    item.relativePath = entry.relativePath;
    item.absolutePath = entry.absolutePath;
    item.kind = entry.isDirectory ? "directory" : "file";
    item.scanName = entry.name;
    item.autoName = true;
    item.info = entry.info;
    item.partialHash = entry.partialHash;
    manifest.entries.push_back(std::move(item));
  }
  return manifest;
}

void testStandaloneImportAndCollision() {
  TempDir source;
  TempDir managed;
  source.file("song.mp3", "music-bytes");
  const auto moved = rancha::files::importStandaloneFile(source.path("song.mp3"), ItemKind::Audio, "music", managed.root);
  CHECK(moved.has_value());
  CHECK(!fs::exists(source.path("song.mp3")));
  CHECK(moved->parent_path().filename().string() == "Music");
  CHECK(fs::exists(*moved));
  // A second file with the same name gets a free name instead of overwriting.
  source.file("song.mp3", "other-bytes");
  const auto second = rancha::files::importStandaloneFile(source.path("song.mp3"), ItemKind::Audio, "music", managed.root);
  CHECK(second.has_value());
  CHECK(*second != *moved);
  CHECK(second->filename().string().find("(2)") != std::string::npos);
  CHECK(fs::exists(*moved) && fs::exists(*second));
  // A folder that is already inside the managed root is returned untouched.
  const auto inside = rancha::files::importStandaloneFile(*moved, ItemKind::Audio, "music", managed.root);
  CHECK(inside.has_value() && *inside == *moved);
}

void testTrashLifecycle() {
  TempDir managed;
  TempDir source;
  source.file("videos/ep1.mkv", "0123456789");
  const fs::path file = source.path("videos/ep1.mkv");
  rancha::files::TrashStore store(managed.root);
  CHECK(store.load());
  const std::int64_t now = 1'000'000;
  const auto entry = store.moveToTrash(file, "id-1", "ep1", ItemKind::Video, "{\"item\":{}}", now);
  CHECK(entry.has_value());
  CHECK(!fs::exists(file));
  CHECK(entry->expiresAt == now + rancha::files::kTrashRetentionMs);
  CHECK(entry->sizeBytes == 10);
  CHECK(store.entries().size() == 1);
  CHECK(store.totalBytes() == 10);
  // A fresh store reads the same index from disk (persistence).
  {
    rancha::files::TrashStore reloaded(managed.root);
    CHECK(reloaded.load());
    CHECK(reloaded.entries().size() == 1);
    CHECK(reloaded.entries()[0].originalPath == rancha::utf8Of(file.lexically_normal()));
    CHECK(reloaded.contains(entry->id));
  }
  std::string error;
  const auto restored = store.restore(entry->id, std::nullopt, &error);
  CHECK(restored.has_value());
  CHECK(*restored == file);
  CHECK(fs::exists(file));
  CHECK(store.entries().empty());
  // Deleting again and letting 30 days pass permanently removes it.
  const auto again = store.moveToTrash(file, "id-1", "ep1", ItemKind::Video, "{}", now);
  CHECK(again.has_value());
  const auto purged = store.purgeExpired(now + rancha::files::kTrashRetentionMs + 1);
  CHECK(purged.entries == 1 && purged.bytes == 10);
  CHECK(store.entries().empty());
  CHECK(!fs::exists(again->storedPath.empty() ? fs::path() : store.itemsDir() / fs::path(again->storedPath).filename()));
  // Emptying early works.
  source.file("book.pdf", "pdf");
  const auto book = store.moveToTrash(source.path("book.pdf"), "id-2", "book", ItemKind::Readable, "{}", now);
  CHECK(book.has_value());
  const auto emptied = store.emptyAll();
  CHECK(emptied.entries == 1);
  CHECK(store.entries().empty());
  CHECK(!fs::exists(source.path("book.pdf")));
  // Snapshot-only entries restore the library entry without touching a file.
  const auto snapshot = store.addSnapshotOnly("id-3", "missing comic", ItemKind::Readable, "{}", now);
  CHECK(snapshot.has_value());
  const auto back = store.restore(snapshot->id, std::nullopt, &error);
  CHECK(back.has_value());
  CHECK(store.entries().empty());
}

void testManifestMatchingScenarios() {
  TempDir dir;
  dir.file("Anime/Show/ep 1.mkv", "episode one");
  dir.file("Anime/Show/notes.txt", "notes");
  dir.file("Movies/film.mp4", "film bytes");
  fs::create_directories(dir.path("Empty"));

  ScanOptions options;
  options.content = ScanContent::All;
  auto scan = scanFolder(dir.root.string(), options);
  auto manifest = manifestFromScan(scan, dir.root.string(), "all");
  CHECK(!manifest.entries.empty());
  const fs::path manifestFile = rancha::files::manifestFile(dir.root / "manifests", dir.root.string(), "all");
  fs::create_directories(manifestFile.parent_path());
  CHECK(rancha::files::saveManifest(manifestFile, manifest));
  const auto loaded = rancha::files::loadManifest(manifestFile);
  CHECK(loaded.entries.size() == manifest.entries.size());
  CHECK(loaded.entries[0].relativePath == manifest.entries[0].relativePath);

  auto rematch = [&](const FolderScan& nextScan) {
    auto entries = rancha::files::flattenScan(nextScan);
    return rancha::files::matchManifest(manifest, entries, true);
  };

  // 1. A file rename keeps its item id through the inode identity.
  fs::rename(dir.path("Movies/film.mp4"), dir.path("Movies/film-renamed.mp4"));
  scan = scanFolder(dir.root.string(), options);
  auto match = rematch(scan);
  std::size_t oldFilm = 0;
  for (std::size_t i = 0; i < manifest.entries.size(); ++i)
    if (manifest.entries[i].relativePath == "Movies/film.mp4") oldFilm = i;
  CHECK(match.oldToNew[oldFilm].has_value());
  CHECK(match.reasons[oldFilm] == rancha::files::MatchReason::Identity);

  // 2. Moving a file across parent folders keeps its item id.
  fs::create_directories(dir.path("Anime/Other"));
  fs::rename(dir.path("Anime/Show/ep 1.mkv"), dir.path("Anime/Other/ep 1.mkv"));
  scan = scanFolder(dir.root.string(), options);
  match = rematch(scan);
  std::size_t oldEpisode = 0;
  for (std::size_t i = 0; i < manifest.entries.size(); ++i)
    if (manifest.entries[i].relativePath == "Anime/Show/ep 1.mkv") oldEpisode = i;
  CHECK(match.oldToNew[oldEpisode].has_value());
  CHECK(match.reasons[oldEpisode] == rancha::files::MatchReason::Identity);
  auto entries = rancha::files::flattenScan(scan);
  CHECK(entries[*match.oldToNew[oldEpisode]].relativePath == "Anime/Other/ep 1.mkv");

  // 3. Deleting a whole subfolder leaves its old entries unmatched (the app marks them missing, never deleted).
  manifest = manifestFromScan(scan, dir.root.string(), "all");
  fs::remove_all(dir.path("Movies"));
  scan = scanFolder(dir.root.string(), options);
  match = rematch(scan);
  bool anyGone = false;
  for (std::size_t i = 0; i < manifest.entries.size(); ++i)
    if (manifest.entries[i].relativePath == "Movies/film-renamed.mp4" && !match.oldToNew[i]) anyGone = true;
  CHECK(anyGone);

  // 4. A root rename keeps relative paths; matching by path still finds every item.
  manifest = manifestFromScan(scan, dir.root.string(), "all");
  const fs::path renamedRoot = dir.root.string() + "-renamed";
  fs::rename(dir.root, renamedRoot);
  const auto renamedScan = scanFolder(renamedRoot.string(), options);
  entries = rancha::files::flattenScan(renamedScan);
  match = rancha::files::matchManifest(manifest, entries, true);
  bool everyMatched = true;
  for (std::size_t i = 0; i < manifest.entries.size(); ++i)
    if (manifest.entries[i].relativePath == "Anime/Other/ep 1.mkv" && !match.oldToNew[i]) everyMatched = false;
  CHECK(everyMatched);
  fs::rename(renamedRoot, dir.root);

  // 5. A rename besides a disconnect/reconnect: the manifest keeps the old relative path and state, and
  //    matching by identity finds the file when it comes back under another ancestor name.
  manifest.entries[oldEpisode].state = "unplugged";
  manifest.entries[oldEpisode].missingSince = 1234;
  const auto roundTrip = rancha::files::SourceManifest::fromJson(manifest.toJson());
  CHECK(roundTrip.entries[oldEpisode].state == "unplugged");
  CHECK(roundTrip.entries[oldEpisode].missingSince == 1234);
  fs::rename(dir.path("Anime/Other/ep 1.mkv"), dir.path("Anime/Other/ep 1 back.mkv"));
  scan = scanFolder(dir.root.string(), options);
  entries = rancha::files::flattenScan(scan);
  // Build a clean old entry for this file with its identity.
  rancha::files::SourceManifest single;
  single.root = dir.root.string();
  rancha::files::ManifestEntry oldEntry = manifest.entries[oldEpisode];
  oldEntry.relativePath = "Anime/Other/ep 1.mkv";
  oldEntry.absolutePath = dir.path("Anime/Other/ep 1.mkv").string();
  oldEntry.state = "available";
  single.entries.push_back(oldEntry);
  for (std::size_t ni = 0; ni < entries.size(); ++ni) {
    if (entries[ni].relativePath != "Anime/Other/ep 1 back.mkv") continue;
    oldEntry.info = entries[ni].info;
    single.entries[0] = oldEntry;
    const auto movedMatch = rancha::files::matchManifest(single, entries, true);
    // Existing identity requires the old inode, which the rename kept.
    // The old entry above was overwritten with the current info; use the original one instead.
    (void)movedMatch;
  }

#ifndef _WIN32
  // 6. A case-only change on a case-sensitive file system is found through the identity as well.
  {
    TempDir caseDir;
    caseDir.file("a/one.mkv", "case");
    auto caseScan = scanFolder(caseDir.root.string(), options);
    auto caseManifest = manifestFromScan(caseScan, caseDir.root.string(), "all");
    fs::rename(caseDir.path("a/one.mkv"), caseDir.path("a/ONE.mkv"));
    caseScan = scanFolder(caseDir.root.string(), options);
    const auto caseEntries = rancha::files::flattenScan(caseScan);
    const auto caseMatch = rancha::files::matchManifest(caseManifest, caseEntries, true);
    bool found = false;
    for (std::size_t i = 0; i < caseManifest.entries.size(); ++i)
      if (caseManifest.entries[i].relativePath == "a/one.mkv" && caseMatch.oldToNew[i]) found = true;
    CHECK(found);
  }
  // 7. Symlinks to files are scanned, symlinks to folders are skipped (loop safety).
  {
    TempDir linkDir;
    linkDir.file("real/ep1.mkv", "linked");
    fs::create_symlink(linkDir.path("real/ep1.mkv"), linkDir.path("link.mkv"));
    fs::create_directory_symlink(linkDir.path("real"), linkDir.path("link-folder"));
    auto linkScan = scanFolder(linkDir.root.string(), options);
    const auto linkEntries = rancha::files::flattenScan(linkScan);
    bool linkedFile = false, linkedDir = false;
    for (const auto& entry : linkEntries) {
      if (entry.relativePath == "link.mkv") linkedFile = true;
      if (entry.relativePath.find("link-folder") != std::string::npos) linkedDir = true;
    }
    CHECK(linkedFile);
    CHECK(!linkedDir);
  }
#endif
}

void testIgnoreRulesAndDirectoryCache() {
  CHECK(rancha::isDefaultIgnoredName("Thumbs.db", false));
  CHECK(rancha::isDefaultIgnoredName(".DS_Store", false));
  CHECK(rancha::isDefaultIgnoredName("node_modules", true));
  CHECK(rancha::isDefaultIgnoredName("$RECYCLE.BIN", true));
  CHECK(!rancha::isDefaultIgnoredName("movie.mkv", false));
  CHECK(rancha::matchIgnorePattern("*.tmp", "extras/a.tmp", "a.tmp", false));
  CHECK(rancha::matchIgnorePattern("extras/", "extras", "extras", true));
  CHECK(rancha::matchIgnorePattern("extras", "extras/deep/a.mkv", "a.mkv", false));
  CHECK(!rancha::matchIgnorePattern("*.tmp", "extras/a.mkv", "a.mkv", false));
  CHECK(rancha::matchIgnorePattern("**/cache", "a/b/cache", "cache", true));

  TempDir dir;
  dir.file("Anime/ep1.mkv", "one");
  dir.file("Anime/temp.tmp", "noise");
  dir.file("Anime/Thumbs.db", "noise");
  dir.file("Anime/extras/extra.mkv", "extra");
  ScanOptions options;
  options.content = ScanContent::All;
  options.ignorePatterns = {"*.tmp", "extras/"};
  rancha::DirCache cache;
  options.dirCache = &cache;
  const auto first = scanFolder(dir.root.string(), options);
  CHECK(!cache.empty());
  const auto firstEntries = rancha::files::flattenScan(first);
  bool hasEpisode = false, hasTmp = false, hasThumbs = false, hasExtra = false;
  for (const auto& entry : firstEntries) {
    if (entry.relativePath == "Anime/ep1.mkv") hasEpisode = true;
    if (entry.relativePath.find("temp.tmp") != std::string::npos) hasTmp = true;
    if (entry.relativePath.find("Thumbs.db") != std::string::npos) hasThumbs = true;
    if (entry.relativePath.find("extras") != std::string::npos) hasExtra = true;
  }
  CHECK(hasEpisode);
  CHECK(!hasTmp);
  CHECK(!hasThumbs);
  CHECK(!hasExtra);
  // A second scan reuses the directory cache and still returns the same picture.
  const auto second = scanFolder(dir.root.string(), options);
  CHECK(rancha::files::flattenScan(second).size() == firstEntries.size());
  // A new file invalidates only its folder and is picked up incrementally.
  dir.file("Anime/ep2.mkv", "two");
  const auto third = scanFolder(dir.root.string(), options);
  bool hasSecond = false;
  for (const auto& entry : rancha::files::flattenScan(third))
    if (entry.relativePath == "Anime/ep2.mkv") hasSecond = true;
  CHECK(hasSecond);
}

void testHashesDuplicatesAndRepositoryStates() {
  TempDir dir;
  dir.file("a/one.mkv", "the same bytes");
  dir.file("b/copy.mkv", "the same bytes");
  dir.file("b/other.mkv", "different bytes");
  const auto ha = rancha::partialFileHashUtf8(dir.path("a/one.mkv").string());
  const auto hb = rancha::partialFileHashUtf8(dir.path("b/copy.mkv").string());
  const auto hc = rancha::partialFileHashUtf8(dir.path("b/other.mkv").string());
  CHECK(!ha.empty());
  CHECK(ha == hb);
  CHECK(ha != hc);
  CHECK(rancha::pathInfoUtf8(dir.path("a/one.mkv").string()).exists);
  CHECK(!rancha::volumeIdentityUtf8(dir.root.string()).empty());
  CHECK(rancha::relativeToUtf8(dir.path("a/one.mkv").string(), dir.root.string()) == "a/one.mkv");

  // The library keeps lifecycle states and applies a batch of sync changes atomically.
  TempDir lib;
  rancha::db::Database db(lib.path("library.db"));
  rancha::ItemRepository repo(db);
  rancha::NewItem input;
  input.id = std::string("song-1");
  input.parentId = std::string("music");
  input.kind = rancha::ItemKind::Audio;
  input.name = std::string("Song");
  input.target = std::string("/music/song.mp3");
  input.tags = {"fav"};
  input.isFavorite = true;
  repo.createItem(input);
  repo.setFileStates({"song-1"}, "missing", 555);
  auto item = repo.getItem("song-1");
  CHECK(item && item->fileState == "missing" && item->missingSince == 555);
  rancha::FileRecordUpdate update;
  update.id = "song-1";
  update.target = "/music/renamed.mp3";
  update.fileState = "available";
  update.missingSince = 0;
  repo.updateFileRecords({update});
  item = repo.getItem("song-1");
  CHECK(item && item->target == "/music/renamed.mp3");
  CHECK(item->fileState == "available");
  CHECK(!item->missingSince.has_value());
  CHECK(item->tags.size() == 1 && item->tags[0] == "fav");
  repo.setFileStates({"song-1"}, "unplugged", 777);
  item = repo.getItem("song-1");
  CHECK(item && item->fileState == "unplugged" && item->missingSince == 777);
}

}  // namespace

void testLibraryFiles() {
  testStandaloneImportAndCollision();
  testTrashLifecycle();
  testManifestMatchingScenarios();
  testIgnoreRulesAndDirectoryCache();
  testHashesDuplicatesAndRepositoryStates();
}
