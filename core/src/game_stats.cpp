#include "rancha/game_stats.h"

#include <cmath>
#include <fstream>
#include <optional>
#include <sstream>
#include <system_error>

#include <nlohmann/json.hpp>

namespace rancha {
namespace {

// The JSON helpers are the same small ones song_info.cpp uses for its files.
std::optional<nlohmann::json> readJsonFile(const std::filesystem::path& file) {
  std::error_code ec;
  if (!std::filesystem::exists(file, ec)) return std::nullopt;
  std::ifstream in(file, std::ios::binary);
  if (!in) return std::nullopt;
  std::stringstream buf;
  buf << in.rdbuf();
  try {
    return nlohmann::json::parse(buf.str());
  } catch (const std::exception&) {
    return std::nullopt;  // a damaged file is simply rebuilt
  }
}

bool writeJsonFile(const std::filesystem::path& file, const nlohmann::json& data) {
  std::error_code ec;
  std::filesystem::create_directories(file.parent_path(), ec);
  std::filesystem::path temp = file;
  temp += ".tmp";
  {
    std::ofstream out(temp, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out << data.dump();
    if (!out) return false;
  }
  std::filesystem::rename(temp, file, ec);  // never leaves a half-written file behind
  if (ec) {
    std::filesystem::remove(temp, ec);
    return false;
  }
  return true;
}

std::int64_t wholeField(const nlohmann::json& j, const char* key) {
  const auto it = j.find(key);
  if (it == j.end() || !it->is_number()) return 0;
  const double v = it->get<double>();
  return std::isfinite(v) && v > 0 && v < 1e12 ? static_cast<std::int64_t>(v) : 0;
}

}  // namespace

GameStatsStore::GameStatsStore(std::filesystem::path file) : file_(std::move(file)) {
  const auto data = readJsonFile(file_);
  if (!data || !data->is_object()) return;
  const auto games = data->find("games");
  if (games == data->end() || !games->is_object()) return;
  for (const auto& [id, j] : games->items()) {
    if (!j.is_object()) continue;
    GameStats s;
    s.playSeconds = wholeField(j, "seconds");
    s.launches = static_cast<int>(wholeField(j, "launches"));
    if (s != GameStats{}) stats_[id] = s;
  }
}

GameStats GameStatsStore::get(const std::string& itemId) const {
  const auto it = stats_.find(itemId);
  return it == stats_.end() ? GameStats{} : it->second;
}

void GameStatsStore::recordSession(const std::string& itemId, std::int64_t seconds) {
  if (itemId.empty() || seconds <= 0) return;
  GameStats& s = stats_[itemId];
  s.playSeconds += seconds;
  ++s.launches;
  dirty_ = true;
}

bool GameStatsStore::save() {
  if (!dirty_) return true;
  nlohmann::json games = nlohmann::json::object();
  for (const auto& [id, s] : stats_) games[id] = {{"seconds", s.playSeconds}, {"launches", s.launches}};
  if (!writeJsonFile(file_, {{"version", 1}, {"games", games}})) return false;
  dirty_ = false;
  return true;
}

std::string playtimeText(std::int64_t seconds) {
  if (seconds <= 0) return "\xE2\x80\x94";  // an em dash: not played yet
  if (seconds < 60) return "Less than 1 min";
  const std::int64_t minutes = seconds / 60;
  if (minutes < 60) return std::to_string(minutes) + " min";
  const std::int64_t hours = minutes / 60;
  const std::int64_t rest = minutes % 60;
  return std::to_string(hours) + " h" + (rest > 0 ? " " + std::to_string(rest) + " min" : "");
}

}  // namespace rancha
