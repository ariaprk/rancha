#pragma once
// GAME STATS (Qt app only): how long each game was played, kept in game-stats.json in the data folder, next to
// the library. A game's session is counted when the process Rancha started for it has closed.
//   {"version": 1, "games": {"<item id>": {"seconds": 5400, "launches": 3}}}
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>

namespace rancha {

struct GameStats {
  std::int64_t playSeconds = 0;  // total time the game was running
  int launches = 0;              // sessions that were recorded
  bool operator==(const GameStats&) const = default;
};

class GameStatsStore {
 public:
  explicit GameStatsStore(std::filesystem::path file);
  GameStats get(const std::string& itemId) const;
  // One finished session: whole seconds, counted per launch. A session shorter than a second is ignored.
  void recordSession(const std::string& itemId, std::int64_t seconds);
  bool dirty() const { return dirty_; }
  // Writes the file when something changed (to "<file>.tmp", then renamed). False when writing failed.
  bool save();

 private:
  std::filesystem::path file_;
  std::map<std::string, GameStats> stats_;
  bool dirty_ = false;
};

// "—" (not played yet), "Less than 1 min", "45 min", "2 h 15 min".
std::string playtimeText(std::int64_t seconds);

}  // namespace rancha
