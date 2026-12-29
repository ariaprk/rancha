// game-stats.json: game playtime kept between launches (Qt app only).
#include <filesystem>
#include <fstream>
#include <random>
#include <string>

#include "check.h"
#include "rancha/game_stats.h"

namespace fs = std::filesystem;

namespace {

struct GameTempDir {
  fs::path root;
  GameTempDir() {
    std::random_device rd;
    root = fs::temp_directory_path() / ("rancha-gamestats-" + std::to_string(rd()) + std::to_string(rd()));
    fs::create_directories(root);
  }
  ~GameTempDir() {
    std::error_code ec;
    fs::remove_all(root, ec);
  }
};

void writeText(const fs::path& p, const std::string& text) {
  std::ofstream out(p, std::ios::binary | std::ios::trunc);
  out << text;
}

}  // namespace

void testGameStats() {
  using namespace rancha;

  GameTempDir dir;
  const fs::path file = dir.root / "game-stats.json";
  {
    GameStatsStore store(file);
    CHECK(store.get("a") == GameStats{});
    store.recordSession("a", 90);
    store.recordSession("a", 30);
    store.recordSession("", 100);   // no item: nothing to keep
    store.recordSession("b", 0);    // an empty session
    store.recordSession("b", -5);
    CHECK(store.get("a").playSeconds == 120 && store.get("a").launches == 2);
    CHECK(store.get("b") == GameStats{});
    CHECK(store.save());
  }
  {
    GameStatsStore store(file);
    CHECK(!store.dirty());
    CHECK(store.get("a").playSeconds == 120 && store.get("a").launches == 2);
  }
  writeText(file, R"({"games": {"a": {"seconds": "x", "launches": 2.9}, "b": {"seconds": 60}}})");
  {
    const GameStatsStore store(file);
    CHECK(store.get("a").playSeconds == 0 && store.get("a").launches == 2);
    CHECK(store.get("b").playSeconds == 60 && store.get("b").launches == 0);
  }
  writeText(file, "not json");
  CHECK(GameStatsStore(file).get("a") == GameStats{});

  CHECK(playtimeText(0) == "\xE2\x80\x94");
  CHECK(playtimeText(45) == "Less than 1 min");
  CHECK(playtimeText(60) == "1 min");
  CHECK(playtimeText(59 * 60) == "59 min");
  CHECK(playtimeText(3600) == "1 h");
  CHECK(playtimeText(3600 + 15 * 60) == "1 h 15 min");
  CHECK(playtimeText(25 * 3600 + 59 * 60) == "25 h 59 min");
}
