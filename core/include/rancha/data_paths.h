#pragma once
// DATA FOLDER: where the library lives. Must be exactly the Electron app's folder, so both
// apps share one library (src/main/index.ts: app.setPath('userData', join(appData, APP_ID))).
//   Windows: %APPDATA%\rancha
//   Linux:   $XDG_CONFIG_HOME/rancha, or ~/.config/rancha when XDG_CONFIG_HOME is not set
// Lower-case "rancha" on purpose: it is the permanent APP_ID, not the display name.
// (Qt's QStandardPaths would give ".../Rancha/Rancha", a different folder, so it is not used.)
#include <filesystem>
#include <optional>
#include <string>

namespace rancha {

/// The permanent app id (src/main/appInfo.ts). Never change it: it names the data folder.
inline constexpr const char* kAppId = "rancha";

/// The files and folders inside the data folder (the same names as in the Electron app).
struct DataPaths {
  std::filesystem::path root;
  std::filesystem::path library() const { return root / "library.db"; }
  std::filesystem::path settings() const { return root / "settings.json"; }
  std::filesystem::path windowState() const { return root / "window.json"; }
  std::filesystem::path covers() const { return root / "covers"; }
  std::filesystem::path coverCache() const { return root / "cover-cache"; }
  std::filesystem::path songInfo() const { return root / "song-info.json"; }
  /// Qt app only (R11): play count, last played and rating of every song.
  std::filesystem::path songStats() const { return root / "song-stats.json"; }
  /// Qt app only (R11): lyrics downloaded from the online sources, one <item id>.lrc each.
  std::filesystem::path lyrics() const { return root / "lyrics"; }
  /// Qt app only (R11): the playlists of the Music page.
  std::filesystem::path playlists() const { return root / "playlists.json"; }
  std::filesystem::path backups() const { return root / "backups"; }
  std::filesystem::path bios() const { return root / "bios"; }  // one folder per console (R10h)
  /// Qt app only (R10, Linux gaming): the Electron app never had these settings.
  std::filesystem::path gaming() const { return root / "gaming.json"; }
  /// Qt app only: the output of each Wine/Proton game's last start, one <game id>.log each (R10).
  std::filesystem::path gameLogs() const { return root / "game-logs"; }
  /// Qt app only: how long each game was played (total seconds and launches), kept between launches.
  std::filesystem::path gameStats() const { return root / "game-stats.json"; }
  /// Qt app only: copies of Wine / Proton prefixes made from the game editor (one folder per game and backup).
  std::filesystem::path prefixBackups() const { return root / "prefix-backups"; }
  /// Qt app only: the cached AreWeAntiCheatYet games.json, downloaded at runtime (R10).
  std::filesystem::path antiCheatCache() const { return root / "anticheat.json"; }
  /// Qt app only: the built-in video player's preferences.
  std::filesystem::path videoSettings() const { return root / "video-settings.json"; }
  /// Qt app only: where each video was left (resume playback).
  std::filesystem::path videoProgress() const { return root / "video-progress.json"; }
  /// Qt app only: per-show video preferences and saved skip-intro/outro ranges.
  std::filesystem::path videoProfiles() const { return root / "video-profiles.json"; }
  /// Qt app only: subtitles downloaded inside the app.
  std::filesystem::path subtitles() const { return root / "subtitles"; }
  /// Qt app only: optional diagnostics written by the video player.
  std::filesystem::path logs() const { return root / "logs"; }
  /// Qt app only: bookmarked pages of comics and PDFs, keyed by item id.
  std::filesystem::path readerBookmarks() const { return root / "reader-bookmarks.json"; }
  /// Qt app only: connected game stores (Steam / Epic), their tokens and the games they know.
  std::filesystem::path gameStores() const { return root / "game-stores.json"; }
  /// Qt app only: downloaded covers of store games.
  std::filesystem::path storeCovers() const { return root / "store-covers"; }
  /// Qt app only: launchable items the user hid from the library (kept out of rescans too).
  std::filesystem::path hiddenGames() const { return root / "hidden-games.json"; }
  /// Qt app only: downloaded self-update payloads, staging, the updater helper copy and its state.
  std::filesystem::path updates() const { return root / "updates"; }
  /// Qt app only: imported folders watched for new or removed files (one entry per "Add a folder" import).
  std::filesystem::path folderSync() const { return root / "folder-sync.json"; }
  /// Qt app only: user-made tags of folders (Video / Reading / game groups), their order and each item's tag.
  std::filesystem::path folderTags() const { return root / "folder-tags.json"; }
  /// Qt app only: one manifest per watched folder (item id <-> relative path, identity, hashes, directory cache).
  std::filesystem::path manifests() const { return root / "manifests"; }
  /// Qt app only: recent file-system activity (sync results, renames, trash operations) for the sync log.
  std::filesystem::path activityLog() const { return root / "activity-log.json"; }
  /// Qt app only: the last undoable in-app file operations (rename / move / trash).
  std::filesystem::path fileUndo() const { return root / "file-undo.json"; }
};

/// The folder Electron calls "appData". Empty when the system gives no usable answer
/// (no %APPDATA% on Windows; neither XDG_CONFIG_HOME nor HOME on Linux).
/// The arguments are the environment values, so this can be tested; dataPaths() reads the real ones.
std::filesystem::path appDataFolder(const std::optional<std::filesystem::path>& appdata,
                                    const std::optional<std::filesystem::path>& xdgConfigHome,
                                    const std::optional<std::filesystem::path>& home);

/// The data folder of this PC. Throws std::runtime_error when it cannot be found.
DataPaths dataPaths();

}  // namespace rancha
