// Port of src/main/backup.ts. The folder layout and restore-staging protocol match the Electron
// app exactly, so a backup made by either app can be restored by the other.
#include "rancha/backup.h"

#include <sqlite3.h>

#include <chrono>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <sstream>
#include <system_error>

#include <nlohmann/json.hpp>

namespace rancha {

namespace fs = std::filesystem;

namespace {

constexpr const char* kBackupMark = "backup";
constexpr const char* kPending = "restore-pending";
constexpr int kLatestDbVersion = 11;  // rancha::db::kLatestVersion, duplicated to avoid a core<->db coupling cycle

std::string pad2(int n) {
  char buf[12];  // room for any int, so GCC's -Wformat-truncation stays quiet
  std::snprintf(buf, sizeof(buf), "%02d", n);
  return buf;
}

// Local time breakdown of a millisecond timestamp (matches new Date(ms) field access in JS).
std::tm localBreakdown(std::int64_t nowMs) {
  std::time_t seconds = static_cast<std::time_t>(nowMs / 1000);
  std::tm out{};
#ifdef _WIN32
  localtime_s(&out, &seconds);
#else
  localtime_r(&seconds, &out);
#endif
  return out;
}

std::string timeStamp(std::int64_t nowMs) {
  const std::tm t = localBreakdown(nowMs);
  std::ostringstream out;
  out << (1900 + t.tm_year) << '-' << pad2(t.tm_mon + 1) << '-' << pad2(t.tm_mday) << '_' << pad2(t.tm_hour)
      << pad2(t.tm_min) << pad2(t.tm_sec);
  return out.str();
}

std::string dateOnly(std::int64_t nowMs) {
  const std::tm t = localBreakdown(nowMs);
  std::ostringstream out;
  out << (1900 + t.tm_year) << '-' << pad2(t.tm_mon + 1) << '-' << pad2(t.tm_mday);
  return out.str();
}

int copyFolderFiles(const fs::path& from, const fs::path& to) {
  if (!fs::exists(from)) return 0;
  std::error_code ec;
  fs::create_directories(to, ec);
  int count = 0;
  for (const auto& entry : fs::directory_iterator(from)) {
    if (!entry.is_regular_file()) continue;
    fs::copy_file(entry.path(), to / entry.path().filename(), fs::copy_options::overwrite_existing, ec);
    if (!ec) ++count;
  }
  return count;
}

void removeAll(const fs::path& path) {
  std::error_code ec;
  fs::remove_all(path, ec);  // best effort, same as Node's rmSync(..., { force: true })
}

std::optional<std::int64_t> readCreatedAt(const fs::path& infoFile) {
  std::ifstream in(infoFile);
  if (!in) return std::nullopt;
  try {
    nlohmann::json j;
    in >> j;
    if (j.contains("createdAt") && j["createdAt"].is_number()) return j["createdAt"].get<std::int64_t>();
  } catch (...) {
    // backup-info.json is optional / may be damaged: fall through.
  }
  return std::nullopt;
}

std::optional<std::string> readAppVersion(const fs::path& infoFile) {
  std::ifstream in(infoFile);
  if (!in) return std::nullopt;
  try {
    nlohmann::json j;
    in >> j;
    if (j.contains("appVersion") && j["appVersion"].is_string()) {
      std::string v = j["appVersion"].get<std::string>();
      if (!v.empty()) return v;
    }
  } catch (...) {
  }
  return std::nullopt;
}

std::int64_t fileMtimeMs(const fs::path& path) {
  std::error_code ec;
  auto t = fs::last_write_time(path, ec);
  if (ec) return 0;
  return std::chrono::duration_cast<std::chrono::milliseconds>(t.time_since_epoch()).count();
}

std::vector<fs::path> autoFolders(const fs::path& userData) {
  const fs::path dir = userData / "backups" / "auto";
  std::vector<fs::path> out;
  if (!fs::exists(dir)) return out;
  const std::string needle = std::string("-") + kBackupMark + "-";
  for (const auto& entry : fs::directory_iterator(dir)) {
    if (!entry.is_directory()) continue;
    const std::string name = entry.path().filename().string();
    if (name.find(needle) != std::string::npos) out.push_back(entry.path());
  }
  std::sort(out.begin(), out.end());  // names start with the date: oldest -> newest
  return out;
}

std::int64_t createdAtOf(const fs::path& folder) {
  if (auto v = readCreatedAt(folder / "backup-info.json")) return *v;
  return fileMtimeMs(folder);
}

}  // namespace

std::string backupFolderName(const std::string& appId, std::int64_t nowMs) {
  return appId + "-" + kBackupMark + "-" + dateOnly(nowMs).substr(0) + "_" + timeStamp(nowMs).substr(11);
}

BackupResult createBackup(const BackupSource& source, const fs::path& userData, const fs::path& destinationParent,
                           const std::string& appId, std::int64_t nowMs, const std::string& appVersion) {
  const std::string baseName = appId + "-" + kBackupMark + "-" + dateOnly(nowMs) + "_" + timeStamp(nowMs).substr(11);
  fs::path folder = destinationParent / baseName;
  for (int n = 2; fs::exists(folder); ++n) folder = destinationParent / (baseName + "-" + std::to_string(n));

  std::error_code ec;
  fs::create_directories(folder, ec);
  if (ec) throw std::runtime_error("Could not create the backup folder: " + ec.message());

  try {
    source.snapshotTo((folder / "library.db").string());
    const int covers = copyFolderFiles(userData / "covers", folder / "covers");
    if (fs::exists(userData / "settings.json")) {
      fs::copy_file(userData / "settings.json", folder / "settings.json", fs::copy_options::overwrite_existing, ec);
    }
    const int items = source.countItems();
    nlohmann::json info{{"app", appId}, {"createdAt", nowMs}, {"items", items}, {"appVersion", appVersion}};
    std::ofstream out(folder / "backup-info.json");
    out << info.dump(2);
    out.close();
    return BackupResult{folder.string(), items, covers};
  } catch (...) {
    removeAll(folder);  // never leave a half-made backup
    throw;
  }
}

BackupInfo validateBackup(const fs::path& folder) {
  const fs::path databaseFile = folder / "library.db";
  if (!fs::exists(databaseFile)) {
    throw std::runtime_error("This folder does not look like a backup: it has no library.db file.");
  }

  int items = 0;
  {
    sqlite3* handle = nullptr;
    if (sqlite3_open_v2(databaseFile.string().c_str(), &handle, SQLITE_OPEN_READONLY, nullptr) != SQLITE_OK) {
      if (handle) sqlite3_close(handle);
      throw std::runtime_error("The database inside this backup is damaged or is not a library file.");
    }
    try {
      sqlite3_stmt* stmt = nullptr;
      if (sqlite3_prepare_v2(handle, "PRAGMA quick_check", -1, &stmt, nullptr) != SQLITE_OK) throw std::runtime_error("damaged");
      std::string check;
      if (sqlite3_step(stmt) == SQLITE_ROW) {
        const unsigned char* text = sqlite3_column_text(stmt, 0);
        check = text ? reinterpret_cast<const char*>(text) : "";
      }
      sqlite3_finalize(stmt);
      if (check != "ok") throw std::runtime_error("damaged");

      if (sqlite3_prepare_v2(handle, "PRAGMA user_version", -1, &stmt, nullptr) != SQLITE_OK) throw std::runtime_error("damaged");
      int version = 0;
      if (sqlite3_step(stmt) == SQLITE_ROW) version = sqlite3_column_int(stmt, 0);
      sqlite3_finalize(stmt);
      if (version > kLatestDbVersion) {
        throw std::runtime_error("This backup was made by a newer version of the app. Please update the app first.");
      }
      if (version < 1) throw std::runtime_error("not a library");

      if (sqlite3_prepare_v2(handle, "SELECT count(*) FROM items", -1, &stmt, nullptr) != SQLITE_OK)
        throw std::runtime_error("damaged");
      if (sqlite3_step(stmt) == SQLITE_ROW) items = sqlite3_column_int(stmt, 0);
      sqlite3_finalize(stmt);
    } catch (const std::exception& error) {
      const std::string message = error.what();
      sqlite3_close(handle);
      if (message.find("newer version") != std::string::npos) throw std::runtime_error(message);
      throw std::runtime_error("The database inside this backup is damaged or is not a library file.");
    }
    sqlite3_close(handle);
  }

  BackupInfo info;
  info.folder = folder.string();
  info.items = items;
  info.createdAt = readCreatedAt(folder / "backup-info.json");
  info.appVersion = readAppVersion(folder / "backup-info.json");
  return info;
}

BackupInfo stageRestore(const fs::path& userData, const fs::path& backupFolder) {
  BackupInfo info = validateBackup(backupFolder);  // throws if invalid; nothing is touched yet
  const fs::path pending = userData / kPending;
  removeAll(pending);
  std::error_code ec;
  fs::create_directories(pending, ec);
  if (ec) throw std::runtime_error("Could not prepare the restore: " + ec.message());

  try {
    fs::copy_file(backupFolder / "library.db", pending / "library.db", fs::copy_options::overwrite_existing);
    copyFolderFiles(backupFolder / "covers", pending / "covers");
    if (fs::exists(backupFolder / "settings.json")) {
      fs::copy_file(backupFolder / "settings.json", pending / "settings.json", fs::copy_options::overwrite_existing);
    }
  } catch (...) {
    removeAll(pending);
    throw;
  }
  return info;
}

bool applyPendingRestore(const fs::path& userData, std::int64_t nowMs) {
  const fs::path pending = userData / kPending;
  if (!fs::exists(pending)) return false;
  if (!fs::exists(pending / "library.db")) {
    removeAll(pending);  // incomplete: ignore it
    return false;
  }

  const fs::path safety = userData / "backups" / ("before-restore-" + dateOnly(nowMs) + "_" + timeStamp(nowMs).substr(11));
  std::error_code ec;
  fs::create_directories(safety, ec);
  if (ec) throw std::runtime_error("Could not prepare the safety copy: " + ec.message());

  static constexpr const char* kReplaced[] = {"library.db", "library.db-wal", "library.db-shm", "settings.json", "covers"};
  std::vector<std::string> movedAway;
  std::vector<std::string> placed;
  try {
    for (const char* name : kReplaced) {
      if (fs::exists(userData / name)) {
        fs::rename(userData / name, safety / name);
        movedAway.emplace_back(name);
      }
    }
    for (const char* name : {"library.db", "settings.json", "covers"}) {
      if (fs::exists(pending / name)) {
        fs::rename(pending / name, userData / name);
        placed.emplace_back(name);
      }
    }
  } catch (...) {
    // Put everything back the way it was.
    for (const auto& name : placed) removeAll(userData / name);
    for (const auto& name : movedAway) {
      if (fs::exists(safety / name)) fs::rename(safety / name, userData / name, ec);
    }
    throw;
  }
  removeAll(pending);
  return true;
}

std::optional<std::int64_t> lastAutoBackupTime(const fs::path& userData) {
  const auto folders = autoFolders(userData);
  if (folders.empty()) return std::nullopt;
  return createdAtOf(folders.back());
}

std::optional<std::string> runAutoBackup(const BackupSource& source, const fs::path& userData, const std::string& appId,
                                          std::int64_t nowMs, int keep, int minHoursBetween) {
  if (const auto last = lastAutoBackupTime(userData)) {
    if (nowMs - *last < static_cast<std::int64_t>(minHoursBetween) * 3'600'000) return std::nullopt;
  }

  const BackupResult result = createBackup(source, userData, userData / "backups" / "auto", appId, nowMs);
  auto folders = autoFolders(userData);
  const int excess = static_cast<int>(folders.size()) - keep;
  for (int i = 0; i < excess; ++i) removeAll(folders[static_cast<std::size_t>(i)]);
  return result.folder;
}

}  // namespace rancha
