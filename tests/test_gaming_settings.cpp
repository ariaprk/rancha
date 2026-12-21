// Tests for the gaming settings (core/src/gaming_settings.cpp): gaming.json, checked like settings.json.
#include <filesystem>
#include <fstream>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

#include "check.h"
#include "rancha/gaming_settings.h"

namespace fs = std::filesystem;
using nlohmann::json;
using rancha::GameGaming;
using rancha::GamingSettings;
using rancha::GamingStore;
using rancha::gameGaming;
using rancha::sanitizeGaming;

namespace {

fs::path freshFolder() {
  std::random_device device;
  const auto folder = fs::temp_directory_path() / ("rancha-gaming-test-" + std::to_string(device()));
  fs::remove_all(folder);
  fs::create_directories(folder);
  return folder;
}

void writeAll(const fs::path& file, const std::string& text) {
  std::ofstream out(file, std::ios::binary | std::ios::trunc);
  out << text;
}

void testSanitize() {
  const GamingSettings defaults;
  CHECK(sanitizeGaming(json(nullptr)) == defaults);
  CHECK(sanitizeGaming(json::array({1, 2})) == defaults);
  CHECK(sanitizeGaming(json::object()) == defaults);
  CHECK(defaults.useUmu);  // umu-run is used when installed, until the user turns it off
  CHECK(!defaults.showValveProton);

  const json raw = json::parse(R"({
    "defaultBuild": "  /opt/w/bin/wine  ",
    "prefixesFolder": 7,
    "useUmu": false,
    "showValveProton": true,
    "customBuilds": [" /opt/w/bin/wine ", "/opt/w/bin/wine", "", 5, "   "],
    "defaults": {
      "esync": false, "fsrStrength": 9, "args": "-dx11", "verbs": "vcrun2022 d3dx9", "useUmu": "no",
      "env": [{"key": " DXVK_HUD ", "value": "fps"}, {"key": "1BAD", "value": "x"}, {"key": "OK", "value": 3},
              "junk", {"key": "A=B", "value": "y"}, {"key": "DXVK_HUD", "value": "second"}]
    },
    "games": {
      "game-1": {"build": " /opt/p/proton ", "prefix": "/pf/g1"},
      "../bad": {"build": "/x"},
      "g2": "not an object",
      "g3": {"options": {"env": [], "useUmu": false}}
    }
  })");
  const GamingSettings s = sanitizeGaming(raw);
  CHECK(s.defaultBuild == "/opt/w/bin/wine");
  CHECK(s.prefixesFolder.empty());
  CHECK(!s.useUmu);
  CHECK(s.showValveProton);
  CHECK(s.customBuilds == std::vector<std::string>{"/opt/w/bin/wine"});
  CHECK(!s.defaults.esync);
  CHECK(s.defaults.fsync);
  CHECK(s.defaults.fsrStrength == 5);
  CHECK(s.defaults.args == "-dx11");
  CHECK(s.defaults.verbs == "vcrun2022 d3dx9");
  CHECK(s.defaults.useUmu);  // "no" is not a boolean
  CHECK(s.defaults.env.size() == 1);
  CHECK(s.defaults.env.size() == 1 && s.defaults.env[0].first == "DXVK_HUD" && s.defaults.env[0].second == "fps");

  CHECK(s.games.size() == 2);
  CHECK(s.games.count("game-1") == 1 && s.games.count("g3") == 1);
  const GameGaming first = gameGaming(s, "game-1");
  CHECK(first.build == "/opt/p/proton");
  CHECK(first.prefix == "/pf/g1");
  CHECK(first.options == s.defaults);  // no options of its own: it starts from the defaults
  const GameGaming third = gameGaming(s, "g3");
  CHECK(third.options.env.empty());
  CHECK(!third.options.useUmu);
  CHECK(!third.options.esync);
  CHECK(third.options.fsrStrength == 5);

  CHECK(sanitizeGaming(json{{"defaults", {{"fsrStrength", -3}}}}).defaults.fsrStrength == 0);
  CHECK(sanitizeGaming(json{{"defaults", {{"fsrStrength", 2.6}}}}).defaults.fsrStrength == 3);

  // The names the settings screen accepts are the ones the file keeps.
  CHECK(rancha::isEnvVarName("DXVK_HUD"));
  CHECK(rancha::isEnvVarName("_x1"));
  CHECK(rancha::isEnvVarName(std::string(128, 'A')));
  CHECK(!rancha::isEnvVarName(std::string(129, 'A')));
  CHECK(!rancha::isEnvVarName(""));
  CHECK(!rancha::isEnvVarName("1BAD"));
  CHECK(!rancha::isEnvVarName("A=B"));
  CHECK(!rancha::isEnvVarName("A B"));

  // Wine options added in R10: vsync, HDR, Prime, Wayland, WoW64, logs, layer versions, prefix template.
  CHECK(defaults.defaults.vsync && !defaults.defaults.hdr && !defaults.defaults.nvidiaOffload &&
        !defaults.defaults.wayland && !defaults.defaults.wow64 && !defaults.defaults.verboseLogs);
  CHECK(defaults.defaults.dxvkVersion.empty() && defaults.defaults.vkd3dVersion.empty());
  CHECK(defaults.prefixTemplate.empty());
  const GamingSettings extras = sanitizeGaming(json{
      {"prefixTemplate", " /pf/tpl "},
      {"defaults", {{"vsync", false}, {"hdr", true}, {"nvidiaOffload", true}, {"wayland", true}, {"wow64", true},
                    {"verboseLogs", true}, {"dxvkVersion", " v3.2.1 "}, {"vkd3dVersion", "../bad"}}}});
  CHECK(extras.prefixTemplate == "/pf/tpl");
  CHECK(!extras.defaults.vsync && extras.defaults.hdr && extras.defaults.nvidiaOffload && extras.defaults.wayland &&
        extras.defaults.wow64 && extras.defaults.verboseLogs);
  CHECK(extras.defaults.dxvkVersion == "v3.2.1");
  CHECK(extras.defaults.vkd3dVersion.empty());  // an unsafe version is ignored
  CHECK(sanitizeGaming(json{{"defaults", {{"dxvkVersion", ".."}}}}).defaults.dxvkVersion.empty());
  CHECK(sanitizeGaming(json{{"defaults", {{"dxvkVersion", 5}}}}).defaults.dxvkVersion.empty());
  CHECK(sanitizeGaming(json{{"defaults", {{"hdr", "yes"}}}}).defaults.hdr == defaults.defaults.hdr);
  CHECK(sanitizeGaming(json::parse(rancha::toJson(extras).dump())) == extras);

  // What is written reads back the same, and the version comes first.
  CHECK(sanitizeGaming(json::parse(rancha::toJson(s).dump())) == s);
  CHECK(rancha::toJson(s).begin().key() == "version");

  // A game without its own entry gets the defaults.
  const GameGaming none = gameGaming(s, "unknown");
  CHECK(none.build.empty());
  CHECK(none.prefix.empty());
  CHECK(none.options == s.defaults);
}

void testStore() {
  const fs::path folder = freshFolder();
  const fs::path file = folder / "sub" / "gaming.json";
  const std::string id = "1a2b3c4d-0000-4000-8000-000000000000";
  GameGaming game;
  game.build = "/opt/p/proton";
  game.prefix = "/pf/a";
  game.options.useUmu = false;
  {
    GamingStore store(file);
    CHECK(!store.existed());
    CHECK(store.get() == GamingSettings{});
    store.setGame(id, game);
    CHECK(fs::exists(file));
    auto temporary = file;
    temporary += ".tmp";
    CHECK(!fs::exists(temporary));
    bool refused = false;
    try {
      store.setGame("../bad", game);
    } catch (const std::invalid_argument&) {
      refused = true;
    }
    CHECK(refused);
    CHECK(store.get().games.size() == 1);
    GamingSettings next = store.get();
    next.useUmu = false;
    store.replace(next);
  }
  {
    GamingStore again(file);
    CHECK(again.existed());
    CHECK(!again.get().useUmu);
    CHECK(gameGaming(again.get(), id) == game);
    again.removeGame(id);
    CHECK(again.get().games.empty());
  }
  {
    GamingStore third(file);
    CHECK(third.get().games.empty());
    CHECK(!third.get().useUmu);
  }
  // A damaged file is moved aside and the defaults are used.
  writeAll(file, "{ not json");
  {
    GamingStore damaged(file);
    CHECK(!damaged.existed());
    CHECK(damaged.get() == GamingSettings{});
  }
  auto damagedFile = file;
  damagedFile += ".damaged";
  CHECK(!fs::exists(file));
  CHECK(fs::exists(damagedFile));
  std::error_code error;
  fs::remove_all(folder, error);
}

}  // namespace

void testGamingSettings() {
  testSanitize();
  testStore();
}
