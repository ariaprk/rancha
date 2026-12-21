#pragma once
// GAMING SETTINGS (R10): the Wine/Proton choices, kept in their own file "gaming.json" in the data folder.
// The Electron app never had these, so settings.json stays exactly as both apps know it, and a damaged gaming file
// can never take the rest of the settings with it. Like settings.json, anything read is checked first: a damaged
// file, a hand-edited value or an old version always gives valid settings.
#include <filesystem>
#include <map>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>
#include "rancha/game_options.h"
#include "rancha/wine.h"
namespace rancha {
inline constexpr std::size_t kMaxCustomBuilds = 50;
struct GameGaming {
  std::string build;   // the program of the chosen build ("" = the default build)
  std::string prefix;  // the game's Wine prefix, kept once it is made ("" = not made yet)
  WineOptions options;
  GameOptions start;   // how the game is started: arguments, folder, commands, administrator... (R10e)
  bool operator==(const GameGaming&) const = default;
};
struct GamingSettings {
  std::string defaultBuild;      // "" = the recommended build
  std::string prefixesFolder;    // "" = <data home>/rancha/prefixes
  std::string prefixTemplate;    // "" = none; an existing prefix whose contents a new prefix starts with
  bool useUmu = true;            // umu-run for Proton games when it is installed; never required
  bool showValveProton = false;  // also list Valve's own Proton from steamapps/common
  std::vector<std::string> customBuilds;
  WineOptions defaults;                     // new games start with these
  GameOptions startDefaults;                // and with these start options
  std::map<std::string, GameGaming> games;  // item id -> its own choices
  bool operator==(const GamingSettings&) const = default;
};
/// A variable name a game may set: a letter or "_" first, then letters, digits and "_" (at most 128 characters).
bool isEnvVarName(std::string_view key);
GamingSettings sanitizeGaming(const nlohmann::json& raw);
nlohmann::ordered_json toJson(const GamingSettings& settings);
GameGaming gameGaming(const GamingSettings& settings, const std::string& itemId);
/// gaming.json. Saved safely (".tmp" then rename). A damaged file is moved aside to "<file>.damaged".
class GamingStore {
 public:
  explicit GamingStore(std::filesystem::path file);
  const GamingSettings& get() const { return current_; }
  bool existed() const { return existed_; }
  const GamingSettings& replace(const GamingSettings& next);
  /// Throws std::invalid_argument for an id that is not a valid item id.
  const GamingSettings& setGame(const std::string& itemId, const GameGaming& game);
  const GamingSettings& removeGame(const std::string& itemId);
 private:
  void save() const;
  std::filesystem::path file_;
  GamingSettings current_;
  bool existed_ = false;
};
}  // namespace rancha
