#pragma once
// STEAM LIBRARY (R10c): the games the Steam client installed on this PC (Linux and Windows), so they can be added
// to the library and started through Steam.
//
// The ideas come from the Irori launcher (runtime/src/vdf.rs, store-steam/src/scan.rs, scan/art.rs, client.rs and
// core/src/platform.rs: which files Steam keeps, which apps are tools and not games, where the cached covers are,
// which steam:// link starts a game). Irori is GPL-3.0 and Rancha is not, so no code was copied: everything here is
// written from scratch.
//
// Pure logic: the file system is passed in, so everything is tested without a real Steam.
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace rancha::steam {

// ---- Valve's text KeyValues files (libraryfolders.vdf, appmanifest_<id>.acf, config.vdf)
/// One node: a text value, or an object whose children keep the file's order.
struct Vdf {
  bool isObject = false;
  std::string text;                                  // a value
  std::vector<std::pair<std::string, Vdf>> children;  // an object
  /// The first child with this key; Steam ignores upper/lower case in keys. nullptr when there is none.
  const Vdf* get(std::string_view key) const;
  /// The text of the child with this key, or nullptr when it is missing or is an object.
  const std::string* value(std::string_view key) const;
};
/// The whole file as one object. Broken input is read as far as it makes sense (Steam does the same).
Vdf parseVdf(std::string_view text);

// ---- where Steam is
/// Windows: a path from the registry or a file, tidied ("D:/Steam/" -> "D:\Steam", "D:" -> "D:\"). nullopt when empty.
std::optional<std::string> normalizeWindowsPath(std::string_view raw);
/// Windows: the places to look for Steam, best first: the registry values (HKCU SteamPath, then HKLM InstallPath),
/// then <Program Files (x86)>\Steam and <Program Files>\Steam. Empty and repeated entries are left out.
std::vector<std::string> windowsSteamCandidates(const std::vector<std::string>& registryValues,
                                                const std::string& programFilesX86, const std::string& programFiles);

/// The file system, passed in so the scan can be tested.
struct SteamFs {
  std::function<bool(const std::string&)> isDir;
  /// The names of the files (not folders) inside a folder; empty when it cannot be read.
  std::function<std::vector<std::string>(const std::string&)> files;
  /// The names of the folders inside a folder; empty when it cannot be read.
  std::function<std::vector<std::string>(const std::string&)> folders;
  std::function<std::optional<std::string>(const std::string&)> readText;  // none = could not be read
  /// The real path with links resolved, so ~/.steam/steam and ~/.local/share/Steam count once.
  std::function<std::string(const std::string&)> canonical;
};
/// The real file system.
SteamFs realSteamFs();

/// The candidates (linuxSteamDirs or windowsSteamCandidates) that really hold a Steam, each real folder once.
std::vector<std::string> steamInstalls(const std::vector<std::string>& candidates, const SteamFs& fs);

// ---- the libraries
/// The folders listed in a libraryfolders.vdf: the current format ("0" { "path" "..." }) and the old one ("1" "...").
std::vector<std::string> libraryFolders(const Vdf& doc);
/// The old BaseInstallFolder_<n> entries of config/config.vdf.
std::vector<std::string> configLibraryFolders(const Vdf& doc);
/// Each Steam install plus every library it lists (config/libraryfolders.vdf, steamapps/libraryfolders.vdf,
/// config/config.vdf), only those with a steamapps folder, each real folder once.
std::vector<std::string> steamLibraries(const std::vector<std::string>& installs, const SteamFs& fs);

// ---- the games
struct SteamGame {
  std::string appId;
  std::string name;
  std::string installPath;  // <library>/steamapps/common/<installdir>
  std::uint64_t sizeOnDisk = 0;
  std::optional<std::int64_t> lastUpdated;  // seconds since 1970
  bool operator==(const SteamGame&) const = default;
};
/// Proton, the Steam Linux Runtimes, the shared redistributables and SteamVR are installed like games but are not.
bool isSteamTool(std::string_view appId, std::string_view name);
/// One appmanifest_<id>.acf of `library`. nullopt for tools, apps that are not fully installed and broken files.
std::optional<SteamGame> parseManifest(std::string_view text, const std::string& library);
/// Every game in these libraries, sorted by name. A game found in two libraries (a move to another drive that
/// stopped half way) is listed once: from the library that has its folder, else the first.
std::vector<SteamGame> installedGames(const std::vector<std::string>& libraries, const SteamFs& fs);

// ---- covers
/// The cover Steam keeps for a game (appcache/librarycache/<id>, the folder or one level down), best size first.
/// nullopt when Steam has none yet.
std::optional<std::string> cachedCover(const std::vector<std::string>& installs, std::string_view appId, const SteamFs& fs);

// ---- starting
/// What an added Steam game points at: steam://rungameid/<id>. Steam itself starts it (Proton included).
std::string gameLink(std::string_view appId);
/// The app id of a steam://rungameid/<id> link, nullopt for anything else.
std::optional<std::string> appIdOfLink(std::string_view target);

}  // namespace rancha::steam
