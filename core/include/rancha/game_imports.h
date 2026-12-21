#pragma once
// Store imports (R10x): read installed PC games from Heroic (Epic and GOG) and Lutris so they can be added to the
// library. The file formats were checked against the projects' own source (not guessed):
// - Heroic Epic: ~/.config/heroic/legendaryConfig/legendary/installed.json (map of app_name -> installed info).
// - Heroic GOG:  ~/.config/heroic/gog_store/installed.json ({"installed": [...]}) and store_cache/gog_library.json
//                for the titles (when it is there; otherwise the app name is used).
// - Lutris:      <data>/lutris/pga.db (SQLite "games" table, installed = 1) and <config>/lutris/games/<id>.yml
//                (the "game:" section holds exe, prefix, working_dir).
// Heroic's installed.json follows legendary's metadata (executable is relative to install_path when not absolute).
// Pure parsing functions and scanning functions are separate so the parsing is tested without a real installation.
#include <string>
#include <string_view>
#include <vector>

namespace rancha::imports {

struct StoreGame {
  std::string store;   // "Epic Games (Heroic)" | "GOG (Heroic)" | "Lutris"
  std::string name;
  std::string target;  // the program (or its folder for folders) to start
  std::string prefix;  // a known Wine prefix, "" when unknown
  bool operator==(const StoreGame&) const = default;
};

/// Heroic's legendaryConfig/legendary/installed.json.
std::vector<StoreGame> parseHeroicLegendary(std::string_view installedJson);
/// Heroic's gog_store/installed.json, with titles from store_cache/gog_library.json when given.
std::vector<StoreGame> parseHeroicGog(std::string_view installedJson, std::string_view libraryJson = {});

struct LutrisRow {
  std::string name;
  std::string runner;      // "wine", "linux", ...
  std::string directory;
  std::string configpath;  // <config>/lutris/games/<configpath>.yml
  std::string executable;  // old column, used when the YAML has no exe
  std::string yaml;        // the config file's text ("" when missing)
};
/// One key of a top-level section from a Lutris game YAML ("game" or "wine"), unquoted; "" when absent.
std::string lutrisConfigValue(std::string_view yaml, std::string_view section, std::string_view key);
/// Winning games from Lutris rows: wine and linux runners with a program.
std::vector<StoreGame> lutrisGames(const std::vector<LutrisRow>& rows);

/// Finds and reads Heroic's config folder under `home`/`configHome` (and Flatpak's folder under home).
std::vector<StoreGame> scanHeroic(const std::string& home, const std::string& configHome = {});
/// Finds and reads Lutris's database and game YAML files under `home`, `configHome` and `dataHome` (and Flatpak).
std::vector<StoreGame> scanLutris(const std::string& home, const std::string& configHome = {},
                                  const std::string& dataHome = {});

}  // namespace rancha::imports
