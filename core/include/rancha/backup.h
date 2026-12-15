#pragma once
// BACKUP AND RESTORE.
//
// A backup is an ordinary folder you can see in the file manager and copy to a USB stick or a
// cloud folder:
//   library.db        - a consistent snapshot of the whole library
//   covers/            - the cover pictures
//   settings.json     - your appearance settings
//   backup-info.json  - when it was made and how many items it holds
//
// RESTORE never swaps files while the app is running (the database file may be locked, and on
// Windows an open file cannot be replaced). Instead the chosen backup is copied into a
// "restore-pending" folder and the app restarts; at the very start of the next run, BEFORE the
// database is opened, the current library is moved to backups/before-restore-<time> (nothing is
// ever deleted) and the backup's files take its place.
//
// Port of src/main/backup.ts. Plain C++ (no Qt), so it is tested without a window.
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>

namespace rancha {

/// What a backup needs from the library (ItemRepository provides both; wrap it in a BackupSource,
/// e.g. BackupSource{[&]( const std::string& f){ repo.snapshotTo(f); }, [&]{ return repo.countItems(); }}).
struct BackupSource {
  std::function<void(const std::string& filePath)> snapshotTo;
  std::function<int()> countItems;
};

struct BackupResult {
  std::string folder;  // the new backup folder
  int items = 0;
  int covers = 0;
};

struct BackupInfo {
  std::string folder;
  std::optional<std::int64_t> createdAt;
  int items = 0;
  std::optional<std::string> appVersion;
};

struct BackupStatus {
  std::string backupsFolder;  // where automatic backups and safety copies live
  std::optional<std::int64_t> lastAutoBackup;
};

/// "<appId>-backup-YYYY-MM-DD_HHMMSS" from local time.
std::string backupFolderName(const std::string& appId, std::int64_t nowMs);

/// Makes a new backup folder inside destinationParent. Throws std::runtime_error on failure (the
/// half-made folder is removed first, never left behind).
BackupResult createBackup(const BackupSource& source, const std::filesystem::path& userData,
                           const std::filesystem::path& destinationParent, const std::string& appId,
                           std::int64_t nowMs, const std::string& appVersion = "");

/// Checks that a folder really is a usable backup. Throws std::runtime_error with a readable
/// message if not (missing library.db, damaged database, or made by a newer app).
BackupInfo validateBackup(const std::filesystem::path& folder);

/// Step 1 of a restore: validates the backup and copies it next to the library, ready for the next start.
BackupInfo stageRestore(const std::filesystem::path& userData, const std::filesystem::path& backupFolder);

/// Step 2 of a restore, run at startup BEFORE the database is opened. Moves the current library to
/// backups/before-restore-<time> and puts the staged backup in its place. Returns true if a restore
/// was applied.
bool applyPendingRestore(const std::filesystem::path& userData, std::int64_t nowMs);

/// When the newest automatic backup was made (ms since epoch), if there is one.
std::optional<std::int64_t> lastAutoBackupTime(const std::filesystem::path& userData);

/// Makes an automatic backup unless a recent one exists, and keeps only the newest `keep` of them.
/// Returns the new folder, or nullopt if none was needed.
std::optional<std::string> runAutoBackup(const BackupSource& source, const std::filesystem::path& userData,
                                          const std::string& appId, std::int64_t nowMs, int keep = 5,
                                          int minHoursBetween = 20);

}  // namespace rancha
