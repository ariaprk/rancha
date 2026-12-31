#pragma once
// STORAGE LAYOUT: everything Rancha saves lives inside one folder:
//   Linux:   ~/Rancha          Windows: %USERPROFILE%\Rancha
// RANCHA_MANAGED_ROOT overrides that folder (used by tests).
//
//   Rancha/
//     Music/ Video/ Reading/ Games/ Applications/ Collections/   managed media (standalone files)
//     .trash/                                                    recoverable Trash (30 days)
//     .data/                                                     all app data and caches
//       library.db, settings.json, logs, backups, manifests, ...
//       themes/ sounds/ tools/ prefixes/ store-cache/ cache/{previews,notification-covers}/
//
// Older builds scattered their files over ~/.config/rancha, ~/.local/share/rancha and
// ~/.cache/rancha (Windows: %APPDATA%\rancha, %LOCALAPPDATA%\rancha and the cache folder).
// migrateLegacyData() moves those into Rancha/.data on startup; run it only when this process
// is the single running instance.
#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace rancha {

/// The permanent app id (old Electron folder name, backup name and uninstall helper name).
inline constexpr const char* kAppId = "rancha";
/// The hidden folder inside ~/Rancha that holds the app's own files.
inline constexpr const char* kDataFolderName = ".data";

/// The files and folders inside the data folder (Rancha/.data).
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
  /// Installed themes (built-in "rancha" pack is compiled into the app; others come from the Store).
  std::filesystem::path themes() const { return root / "themes"; }
  /// Installed sound packs.
  std::filesystem::path sounds() const { return root / "sounds"; }
  /// Downloads Rancha manages: proton/, wine/, umu/, dxvk/, vkd3d/, emulators/, retroarch/, .downloads/.
  std::filesystem::path tools() const { return root / "tools"; }
  /// Default folder of the Wine / Proton prefixes.
  std::filesystem::path prefixes() const { return root / "prefixes"; }
  /// Store preview cache (store-cache/previews/).
  std::filesystem::path storeCache() const { return root / "store-cache"; }
  std::filesystem::path storePreviews() const { return storeCache() / "previews"; }
  /// Disposable caches Rancha can recreate (video thumbnails, notification covers).
  std::filesystem::path cache() const { return root / "cache"; }
  std::filesystem::path videoPreviews() const { return cache() / "previews"; }
  std::filesystem::path notificationCovers() const { return cache() / "notification-covers"; }
};

/// The user's Rancha folder (~/Rancha or %USERPROFILE%\Rancha). RANCHA_MANAGED_ROOT overrides it
/// (used by tests). Empty when no home folder can be found.
std::filesystem::path ranchaFolder();

/// The folder Electron called "appData". Kept for the old layout and migration; empty when the
/// system gives no usable answer. The arguments are the environment values, so this can be tested.
std::filesystem::path appDataFolder(const std::optional<std::filesystem::path>& appdata,
                                    const std::optional<std::filesystem::path>& xdgConfigHome,
                                    const std::optional<std::filesystem::path>& home);

/// The old main data folder (~/.config/rancha or %APPDATA%\rancha). Empty when unknown.
/// Used by the startup scale reader before migration has run.
std::filesystem::path legacyConfigFolder();

/// The data folder of this PC: Rancha/.data. Throws std::runtime_error when Rancha folder cannot
/// be found.
DataPaths dataPaths();

/// Moves one old layout into `newRoot` and rewrites absolute paths in top-level JSON files:
///   - legacyConfigRoot (~/.config/rancha or %APPDATA%\rancha) -> newRoot
///   - themes, sounds, tools, prefixes, store-cache of each legacyDataRoots entry -> newRoot
///   - previews, notification-covers of each legacyCacheRoots entry -> newRoot/cache
/// Existing files in newRoot are never overwritten; conflicting files stay at their old place so
/// nothing is lost. Returns how many source folders were moved/merged. Exposed for tests.
std::size_t migrateLegacyFolders(const std::filesystem::path& legacyConfigRoot,
                                 const std::vector<std::filesystem::path>& legacyDataRoots,
                                 const std::vector<std::filesystem::path>& legacyCacheRoots,
                                 const std::filesystem::path& newRoot);

/// Migrates this PC's old layout to Rancha/.data. Call once at startup after SingleInstance has
/// confirmed this is the only running copy. Does nothing when there is nothing old to move.
void migrateLegacyData();

}  // namespace rancha
