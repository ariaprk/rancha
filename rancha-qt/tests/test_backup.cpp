// Tests for the backup/restore port (core/src/backup.cpp): the same rules as src/main/backup.ts
// in the Electron app, checked against a fake "userData" folder and a fake library source.
#include <filesystem>
#include <fstream>
#include <random>
#include <sqlite3.h>
#include <string>

#include "check.h"
#include "rancha/backup.h"

namespace fs = std::filesystem;
using rancha::applyPendingRestore;
using rancha::backupFolderName;
using rancha::BackupSource;
using rancha::createBackup;
using rancha::lastAutoBackupTime;
using rancha::runAutoBackup;
using rancha::stageRestore;
using rancha::validateBackup;

namespace {

fs::path freshFolder() {
  std::random_device device;
  const auto folder = fs::temp_directory_path() / ("rancha-backup-test-" + std::to_string(device()));
  fs::remove_all(folder);
  fs::create_directories(folder);
  return folder;
}

// Writes a minimal valid library.db (schema v11, one "items" table, N rows) at `path`.
void writeFakeLibrary(const fs::path& path, int items, int userVersion = 11) {
  sqlite3* db = nullptr;
  sqlite3_open(path.string().c_str(), &db);
  sqlite3_exec(db, ("PRAGMA user_version = " + std::to_string(userVersion) + ";").c_str(), nullptr, nullptr, nullptr);
  sqlite3_exec(db, "CREATE TABLE items (id TEXT PRIMARY KEY);", nullptr, nullptr, nullptr);
  for (int i = 0; i < items; ++i) {
    sqlite3_exec(db, ("INSERT INTO items (id) VALUES ('" + std::to_string(i) + "');").c_str(), nullptr, nullptr, nullptr);
  }
  sqlite3_close(db);
}

// A BackupSource backed by a fake library file: snapshotTo just copies it, countItems is fixed.
BackupSource fakeSource(const fs::path& libraryFile, int items) {
  return BackupSource{[libraryFile](const std::string& dest) { fs::copy_file(libraryFile, dest); },
                       [items] { return items; }};
}

template <class Work>
bool throwsWith(Work&& work, const std::string& text = {}) {
  try {
    work();
  } catch (const std::exception& error) {
    return text.empty() || std::string(error.what()).find(text) != std::string::npos;
  }
  return false;
}

}  // namespace

void testBackup() {
  // ---- backupFolderName: "<app>-backup-YYYY-MM-DD_HHMMSS" ----
  // 2026-01-02 03:04:05 local time is not checked exactly (it depends on the test machine's zone),
  // but the shape and the literal pieces are.
  {
    const std::string name = backupFolderName("rancha", 1'700'000'000'000);
    CHECK(name.rfind("rancha-backup-", 0) == 0);
    CHECK(name.size() == std::string("rancha-backup-YYYY-MM-DD_HHMMSS").size());
  }

  // ---- createBackup: makes library.db, covers/, settings.json, backup-info.json ----
  {
    const fs::path userData = freshFolder();
    const fs::path library = userData / "fake-library.db";
    writeFakeLibrary(library, 3);
    fs::create_directories(userData / "covers");
    { std::ofstream(userData / "covers" / "a.jpg") << "x"; }
    { std::ofstream(userData / "covers" / "b.jpg") << "y"; }
    { std::ofstream(userData / "settings.json") << "{}"; }

    const fs::path destination = freshFolder();
    const auto result = createBackup(fakeSource(library, 3), userData, destination, "rancha", 1'700'000'000'000, "1.2.3");
    CHECK(fs::exists(fs::path(result.folder) / "library.db"));
    CHECK(fs::exists(fs::path(result.folder) / "settings.json"));
    CHECK(fs::exists(fs::path(result.folder) / "backup-info.json"));
    CHECK(result.items == 3);
    CHECK(result.covers == 2);

    // A second backup made at the same millisecond gets a "-2" suffix instead of colliding.
    const auto second = createBackup(fakeSource(library, 3), userData, destination, "rancha", 1'700'000'000'000, "1.2.3");
    CHECK(second.folder != result.folder);
    CHECK(second.folder.find("-2") != std::string::npos);

    // ---- validateBackup: reads it back ----
    const auto info = validateBackup(result.folder);
    CHECK(info.items == 3);
    CHECK(info.createdAt.has_value() && *info.createdAt == 1'700'000'000'000);
    CHECK(info.appVersion.has_value() && *info.appVersion == "1.2.3");

    // No library.db at all -> rejected.
    CHECK(throwsWith([&] { validateBackup(destination); }, "library.db"));

    // A damaged database -> rejected.
    const fs::path damaged = freshFolder();
    { std::ofstream(damaged / "library.db") << "not a database"; }
    CHECK(throwsWith([&] { validateBackup(damaged); }));

    // A newer app's database -> rejected with the specific message.
    const fs::path newer = freshFolder();
    writeFakeLibrary(newer / "library.db", 1, 999);
    CHECK(throwsWith([&] { validateBackup(newer); }, "newer version"));
  }

  // ---- stageRestore + applyPendingRestore: the two-step restore ----
  {
    const fs::path userData = freshFolder();
    // The "current" library before the restore.
    writeFakeLibrary(userData / "library.db", 1);
    { std::ofstream(userData / "settings.json") << "{\"theme\":\"old\"}"; }

    // A backup to restore from, with different content.
    const fs::path backupFolder = freshFolder();
    writeFakeLibrary(backupFolder / "library.db", 9);
    { std::ofstream(backupFolder / "settings.json") << "{\"theme\":\"new\"}"; }

    const auto staged = stageRestore(userData, backupFolder);
    CHECK(staged.items == 9);
    CHECK(fs::exists(userData / "restore-pending" / "library.db"));
    CHECK(fs::exists(userData / "restore-pending" / "settings.json"));
    // The current library must be untouched until applyPendingRestore runs.
    CHECK(fs::exists(userData / "library.db"));

    const bool applied = applyPendingRestore(userData, 1'700'000'000'000);
    CHECK(applied);
    CHECK(!fs::exists(userData / "restore-pending"));
    // The new library.db (9 items) replaced the old one (1 item).
    {
      sqlite3* db = nullptr;
      sqlite3_open((userData / "library.db").string().c_str(), &db);
      sqlite3_stmt* stmt = nullptr;
      sqlite3_prepare_v2(db, "SELECT count(*) FROM items", -1, &stmt, nullptr);
      sqlite3_step(stmt);
      CHECK(sqlite3_column_int(stmt, 0) == 9);
      sqlite3_finalize(stmt);
      sqlite3_close(db);
    }
    // The old library was moved into a before-restore-* safety folder, not deleted.
    bool foundSafety = false;
    for (const auto& entry : fs::directory_iterator(userData / "backups")) {
      if (entry.path().filename().string().rfind("before-restore-", 0) == 0) foundSafety = true;
    }
    CHECK(foundSafety);

    // No pending restore the second time: nothing to apply.
    CHECK(!applyPendingRestore(userData, 1'700'000'000'000));
  }

  // ---- lastAutoBackupTime / runAutoBackup: the "at most one per day" automatic backup ----
  {
    const fs::path userData = freshFolder();
    const fs::path library = userData / "fake-library.db";
    writeFakeLibrary(library, 2);
    CHECK(!lastAutoBackupTime(userData).has_value());

    const std::int64_t t0 = 1'700'000'000'000;
    const auto folder1 = runAutoBackup(fakeSource(library, 2), userData, "rancha", t0, /*keep=*/5, /*minHoursBetween=*/20);
    CHECK(folder1.has_value());
    CHECK(lastAutoBackupTime(userData).has_value());

    // Too soon (5 hours later, threshold is 20): no new backup.
    const auto folder2 = runAutoBackup(fakeSource(library, 2), userData, "rancha", t0 + 5 * 3'600'000, 5, 20);
    CHECK(!folder2.has_value());

    // Far enough later: a new one is made.
    const auto folder3 = runAutoBackup(fakeSource(library, 2), userData, "rancha", t0 + 25 * 3'600'000, 5, 20);
    CHECK(folder3.has_value());

    // keep=1: making a third backup drops the oldest, leaving only the newest.
    int count = 0;
    for (const auto& entry : fs::directory_iterator(userData / "backups" / "auto")) {
      if (entry.is_directory()) ++count;
    }
    CHECK(count == 2);  // folder1 and folder3 (folder2 was skipped)
    runAutoBackup(fakeSource(library, 2), userData, "rancha", t0 + 100 * 3'600'000, /*keep=*/1, 20);
    count = 0;
    for (const auto& entry : fs::directory_iterator(userData / "backups" / "auto")) {
      if (entry.is_directory()) ++count;
    }
    CHECK(count == 1);
  }
}
