#include "rancha/song_info.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <sstream>
#include <system_error>
#include <unordered_set>

#include "rancha/file_kinds.h"
#include "rancha/lyrics.h"

namespace rancha {

namespace {

constexpr int kLyricTags = 2;     // 2: lyrics under LYRICS:<desc> / UNSYNCEDLYRICS are found too
constexpr int kVersion = 1;       // the Electron app's VERSION
constexpr std::size_t kMaxText = 300;  // JavaScript's text.slice(0, 300): UTF-16 code units

// The first `limit` UTF-16 code units of UTF-8 text, never cutting a character in half.
std::string cutText(const std::string& text) {
  std::size_t units = 0;
  std::size_t i = 0;
  while (i < text.size()) {
    const unsigned char c = static_cast<unsigned char>(text[i]);
    const std::size_t len = c < 0x80 ? 1 : (c >> 5) == 0x6 ? 2 : (c >> 4) == 0xE ? 3 : (c >> 3) == 0x1E ? 4 : 1;
    const std::size_t u = len == 4 ? 2 : 1;  // a character above U+FFFF is two UTF-16 units
    if (units + u > kMaxText) break;
    units += u;
    i += std::min(len, text.size() - i);
  }
  return text.substr(0, i);
}

std::string textField(const nlohmann::json& j, const char* key) {
  const auto it = j.find(key);
  return it != j.end() && it->is_string() ? cutText(it->get<std::string>()) : std::string();
}

int intField(const nlohmann::json& j, const char* key) {
  const auto it = j.find(key);
  if (it == j.end() || !it->is_number()) return 0;
  const double v = it->get<double>();
  return std::isfinite(v) && v > 0 && v < 1e6 ? static_cast<int>(v) : 0;
}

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

}  // namespace

SongInfo toSongInfo(const MusicInfo& m) {
  SongInfo s;
  s.title = cutText(m.tags.title);
  s.artist = cutText(m.tags.artist);
  s.album = cutText(m.tags.album);
  s.albumArtist = cutText(m.tags.albumArtist);
  s.year = m.tags.year > 0 ? std::to_string(m.tags.year) : std::string();
  s.genre = cutText(m.tags.genre);
  s.track = std::max(0, m.tags.track);
  s.disc = std::max(0, m.tags.disc);
  s.duration = m.durationMs > 0 ? std::round(static_cast<double>(m.durationMs) / 100.0) / 10.0 : 0.0;
  s.hasPicture = m.hasCover;
  if (m.tags.lyrics.find_first_not_of(" \t\r\n") != std::string::npos) {
    s.hasLyrics = true;
    const auto parsed = parseLyrics(m.tags.lyrics);
    s.syncedLyrics = parsed.synced;
    s.wordSynced = parsed.wordSynced;
  }
  return s;
}

nlohmann::json songInfoToJson(const SongInfo& s) {
  nlohmann::json j = nlohmann::json::object();
  if (!s.title.empty()) j["title"] = s.title;
  if (!s.artist.empty()) j["artist"] = s.artist;
  if (!s.album.empty()) j["album"] = s.album;
  if (!s.albumArtist.empty()) j["albumArtist"] = s.albumArtist;
  if (!s.year.empty()) j["year"] = s.year;
  if (!s.genre.empty()) j["genre"] = s.genre;
  if (s.track > 0) j["track"] = s.track;
  if (s.disc > 0) j["disc"] = s.disc;
  if (s.duration > 0) j["duration"] = s.duration;
  if (s.hasPicture) j["hasPicture"] = true;
  if (s.hasLyrics) j["lyrics"] = s.wordSynced ? 3 : s.syncedLyrics ? 2 : 1;
  return j;
}

SongInfo songInfoFromJson(const nlohmann::json& j) {
  SongInfo s;
  if (!j.is_object()) return s;
  s.title = textField(j, "title");
  s.artist = textField(j, "artist");
  s.album = textField(j, "album");
  s.albumArtist = textField(j, "albumArtist");
  s.genre = textField(j, "genre");
  if (const auto it = j.find("year"); it != j.end()) {
    if (it->is_string()) s.year = cutText(it->get<std::string>());
    else if (it->is_number_integer() && it->get<long long>() > 0) s.year = std::to_string(it->get<long long>());
  }
  s.track = intField(j, "track");
  s.disc = intField(j, "disc");
  if (const auto it = j.find("duration"); it != j.end() && it->is_number()) {
    const double d = it->get<double>();
    s.duration = std::isfinite(d) && d > 0 ? d : 0.0;
  }
  if (const auto it = j.find("hasPicture"); it != j.end() && it->is_boolean()) s.hasPicture = it->get<bool>();
  if (const auto it = j.find("lyrics"); it != j.end() && it->is_number_integer() && it->get<int>() > 0) {
    s.hasLyrics = true;
    s.syncedLyrics = it->get<int>() >= 2;
    s.wordSynced = it->get<int>() == 3;
  }
  return s;
}

std::string fileStamp(const std::string& path) {
  std::error_code ec;
  const std::filesystem::path p = pathFromUtf8(path);
  if (!std::filesystem::is_regular_file(p, ec)) return {};
  const auto size = std::filesystem::file_size(p, ec);
  if (ec) return {};
  const auto time = std::filesystem::last_write_time(p, ec);
  if (ec) return {};
  const auto sys = std::chrono::clock_cast<std::chrono::system_clock>(time);
  const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(sys.time_since_epoch()).count();
  return std::to_string(ms) + "-" + std::to_string(size);
}

// ---- SongInfoCache --------------------------------------------------------------------------------------------

SongInfoCache::SongInfoCache(std::filesystem::path file, Reader read, Stamper stamp)
    : file_(std::move(file)), read_(std::move(read)), stamp_(std::move(stamp)) {
  const auto data = readJsonFile(file_);
  if (!data || !data->is_object()) return;
  const auto version = data->find("version");
  if (version == data->end() || !version->is_number_integer() || version->get<int>() != kVersion) return;
  // Older cache (no lyric flags, or flags from before other lyric keys were read): read the tags again.
  const auto lyricTags = data->find("lyricTags");
  if (lyricTags == data->end() || !lyricTags->is_number_integer() || lyricTags->get<int>() < kLyricTags)
    return;
  const auto songs = data->find("songs");
  if (songs == data->end() || !songs->is_object()) return;
  for (const auto& [id, entry] : songs->items()) {
    if (!entry.is_object()) continue;
    const auto st = entry.find("stamp");
    const auto info = entry.find("info");
    if (st == entry.end() || !st->is_string() || info == entry.end() || !info->is_object()) continue;
    entries_[id] = Entry{st->get<std::string>(), songInfoFromJson(*info)};
  }
}

std::optional<SongInfo> SongInfoCache::lookup(const std::string& itemId, const std::string& path) {
  const std::string stamp = stamp_(path);
  if (stamp.empty()) return std::nullopt;  // the file is missing
  if (const auto it = entries_.find(itemId); it != entries_.end() && it->second.stamp == stamp) return it->second.info;
  const MusicInfo m = read_(path);
  if (!m.ok) return std::nullopt;
  SongInfo info = toSongInfo(m);
  entries_[itemId] = Entry{stamp, info};
  dirty_ = true;
  return info;
}

void SongInfoCache::forget(const std::string& itemId) {
  if (entries_.erase(itemId) > 0) dirty_ = true;
}

void SongInfoCache::sweep(const std::vector<std::string>& keepIds) {
  const std::unordered_set<std::string> keep(keepIds.begin(), keepIds.end());
  for (auto it = entries_.begin(); it != entries_.end();) {
    if (keep.contains(it->first)) {
      ++it;
    } else {
      it = entries_.erase(it);
      dirty_ = true;
    }
  }
}

bool SongInfoCache::save() {
  if (!dirty_) return true;
  nlohmann::json songs = nlohmann::json::object();
  for (const auto& [id, e] : entries_) songs[id] = {{"stamp", e.stamp}, {"info", songInfoToJson(e.info)}};
  if (!writeJsonFile(file_, {{"version", kVersion}, {"lyricTags", kLyricTags}, {"songs", songs}})) return false;
  dirty_ = false;
  return true;
}

// ---- SongStatsStore -------------------------------------------------------------------------------------------

int clampRating(int stars) { return std::clamp(stars, 0, 5); }

bool countsAsPlayed(double heard, double duration) {
  if (!(heard > 0)) return false;
  if (heard >= 240.0) return true;
  return duration > 0 && heard >= duration / 2.0;
}

SongStatsStore::SongStatsStore(std::filesystem::path file) : file_(std::move(file)) {
  const auto data = readJsonFile(file_);
  if (!data || !data->is_object()) return;
  const auto songs = data->find("songs");
  if (songs == data->end() || !songs->is_object()) return;
  for (const auto& [id, j] : songs->items()) {
    if (!j.is_object()) continue;
    SongStats s;
    s.playCount = intField(j, "plays");
    if (const auto it = j.find("lastPlayed"); it != j.end() && it->is_number_integer() && it->get<long long>() > 0)
      s.lastPlayedMs = it->get<std::int64_t>();
    s.rating = clampRating(intField(j, "rating"));
    if (s != SongStats{}) stats_[id] = s;
  }
}

SongStats SongStatsStore::get(const std::string& itemId) const {
  const auto it = stats_.find(itemId);
  return it == stats_.end() ? SongStats{} : it->second;
}

void SongStatsStore::recordPlay(const std::string& itemId, std::int64_t nowMs) {
  if (itemId.empty()) return;
  SongStats& s = stats_[itemId];
  ++s.playCount;
  s.lastPlayedMs = nowMs;
  dirty_ = true;
}

void SongStatsStore::setRating(const std::string& itemId, int stars) {
  if (itemId.empty()) return;
  const int r = clampRating(stars);
  SongStats& s = stats_[itemId];
  if (s.rating == r) return;
  s.rating = r;
  if (s == SongStats{}) stats_.erase(itemId);
  dirty_ = true;
}

void SongStatsStore::sweep(const std::vector<std::string>& keepIds) {
  const std::unordered_set<std::string> keep(keepIds.begin(), keepIds.end());
  for (auto it = stats_.begin(); it != stats_.end();) {
    if (keep.contains(it->first)) {
      ++it;
    } else {
      it = stats_.erase(it);
      dirty_ = true;
    }
  }
}

bool SongStatsStore::save() {
  if (!dirty_) return true;
  nlohmann::json songs = nlohmann::json::object();
  for (const auto& [id, s] : stats_) {
    nlohmann::json j = nlohmann::json::object();
    if (s.playCount > 0) j["plays"] = s.playCount;
    if (s.lastPlayedMs > 0) j["lastPlayed"] = s.lastPlayedMs;
    if (s.rating > 0) j["rating"] = s.rating;
    songs[id] = j;
  }
  if (!writeJsonFile(file_, {{"version", 1}, {"songs", songs}})) return false;
  dirty_ = false;
  return true;
}

}  // namespace rancha
