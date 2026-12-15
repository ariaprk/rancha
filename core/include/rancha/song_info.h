#pragma once
// SONG INFO (R11): the details of each song in the library, read from the file's own tags and kept in
// song-info.json in the data folder. Same file and format as the Electron app (src/main/songInfo.ts):
//   {"version": 1, "songs": {"<item id>": {"stamp": "<mtime ms>-<size>", "info": {title, artist, album,
//    albumArtist, year (text), genre, track, disc, duration (s, one decimal), hasPicture}}}}
// so both apps share one cache. A changed stamp (replaced or re-tagged file) reads the file again.
//
// SONG STATS (Qt app only): play count, last played and rating, in song-stats.json. A separate file, because
// the Electron app rewrites song-info.json with only the fields it knows.
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "rancha/music_tags.h"

namespace rancha {

struct SongInfo {
  std::string title, artist, album, albumArtist, year, genre;  // "" = unknown
  int track = 0;
  int disc = 0;
  double duration = 0;  // seconds, 0 = unknown
  bool hasPicture = false;
  bool hasLyrics = false;     // the tags hold lyrics
  bool syncedLyrics = false;  // ... with line times
  bool wordSynced = false;    // ... and word times (beats line times)
  bool operator==(const SongInfo&) const = default;
};

// What the cache keeps from a file's tags (texts cut to 300 characters, duration to one decimal).
SongInfo toSongInfo(const MusicInfo& info);
nlohmann::json songInfoToJson(const SongInfo& info);  // empty fields are left out, as in the Electron app
SongInfo songInfoFromJson(const nlohmann::json& j);   // wrong types are ignored

// "<mtime ms>-<size>" of a file, "" when it does not exist (the Electron app's stamp).
std::string fileStamp(const std::string& path);

class SongInfoCache {
 public:
  using Reader = std::function<MusicInfo(const std::string& path)>;
  using Stamper = std::function<std::string(const std::string& path)>;

  // Loads `file` (a missing, damaged or other-version file gives an empty cache).
  explicit SongInfoCache(std::filesystem::path file, Reader read = readMusicInfo, Stamper stamp = fileStamp);

  // The details of one song; reads the file when it is new or changed. nullopt when the file is missing or
  // TagLib cannot open it.
  std::optional<SongInfo> lookup(const std::string& itemId, const std::string& path);
  // Forget one song (its tags were just edited, so the next lookup reads them again).
  void forget(const std::string& itemId);
  // Forgets songs that are no longer in the library.
  void sweep(const std::vector<std::string>& keepIds);
  int size() const { return static_cast<int>(entries_.size()); }
  bool dirty() const { return dirty_; }
  // Writes the file when something changed (to "<file>.tmp", then renamed). False when writing failed.
  bool save();

 private:
  struct Entry {
    std::string stamp;
    SongInfo info;
  };
  std::filesystem::path file_;
  Reader read_;
  Stamper stamp_;
  std::map<std::string, Entry> entries_;
  bool dirty_ = false;
};

struct SongStats {
  int playCount = 0;
  std::int64_t lastPlayedMs = 0;  // 0 = never
  int rating = 0;                 // 0 (none) .. 5 stars
  bool operator==(const SongStats&) const = default;
};

int clampRating(int stars);

class SongStatsStore {
 public:
  explicit SongStatsStore(std::filesystem::path file);
  SongStats get(const std::string& itemId) const;
  void recordPlay(const std::string& itemId, std::int64_t nowMs);
  void setRating(const std::string& itemId, int stars);
  void sweep(const std::vector<std::string>& keepIds);
  bool dirty() const { return dirty_; }
  bool save();

 private:
  std::filesystem::path file_;
  std::map<std::string, SongStats> stats_;
  bool dirty_ = false;
};

// A song counts as played once this much of it was heard: half of it, or 4 minutes (what Last.fm uses).
bool countsAsPlayed(double heardSeconds, double durationSeconds);

}  // namespace rancha
