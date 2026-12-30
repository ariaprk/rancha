#include "rancha/music_list.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numeric>

#include "rancha/file_kinds.h"
#include "rancha/natural_compare.h"

namespace rancha {

namespace {

std::string lower(std::string_view s) {
  std::string out(s);
  for (char& c : out)
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  return out;
}

bool blank(std::string_view s) {
  return std::all_of(s.begin(), s.end(), [](char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; });
}

// "2026-12-15" for a time in milliseconds (UTC; Howard Hinnant's civil-from-days).
std::string dateText(std::int64_t ms) {
  if (ms <= 0) return {};
  std::int64_t days = ms / 86'400'000;
  days += 719468;
  const std::int64_t era = (days >= 0 ? days : days - 146096) / 146097;
  const std::int64_t doe = days - era * 146097;
  const std::int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  std::int64_t y = yoe + era * 400;
  const std::int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const std::int64_t mp = (5 * doy + 2) / 153;
  const std::int64_t d = doy - (153 * mp + 2) / 5 + 1;
  const std::int64_t m = mp < 10 ? mp + 3 : mp - 9;
  if (m <= 2) ++y;
  char buf[80];  // room for any 64-bit numbers, so the compiler sees no truncation
  std::snprintf(buf, sizeof buf, "%04lld-%02lld-%02lld", static_cast<long long>(y), static_cast<long long>(m),
                static_cast<long long>(d));
  return buf;
}

std::string joinTags(const std::vector<std::string>& tags) {
  std::string out;
  for (const auto& t : tags) {
    if (!out.empty()) out += ", ";
    out += t;
  }
  return out;
}

// Number columns: the value, or a negative number when the song has none.
bool numberColumn(std::string_view c) {
  return c == "track" || c == "disc" || c == "duration" || c == "added" || c == "rating" || c == "plays" ||
         c == "lastPlayed" || c == "lyrics";
}

double numberOf(const SongRow& r, std::string_view c) {
  if (c == "track") return r.info.track > 0 ? r.info.track : -1;
  if (c == "disc") return r.info.disc > 0 ? r.info.disc : -1;
  if (c == "duration") return r.info.duration > 0 ? r.info.duration : -1;
  if (c == "added") return r.addedMs > 0 ? static_cast<double>(r.addedMs) : -1;
  if (c == "rating") return r.stats.rating > 0 ? r.stats.rating : -1;
  if (c == "plays") return r.stats.playCount > 0 ? r.stats.playCount : -1;
  if (c == "lastPlayed") return r.stats.lastPlayedMs > 0 ? static_cast<double>(r.stats.lastPlayedMs) : -1;
  if (c == "lyrics") return r.wordSynced ? 3 : r.syncedLyrics ? 2 : r.hasLyrics ? 1 : -1;
  return -1;
}

bool emptyIn(const SongRow& r, std::string_view c) {
  if (numberColumn(c)) return numberOf(r, c) < 0;
  return songColumnText(r, c).empty();
}

int tieBreak(const SongRow& a, const SongRow& b) {
  if (const int t = naturalCompare(songTitle(a), songTitle(b)); t != 0) return t;
  return a.path < b.path ? -1 : a.path > b.path ? 1 : 0;
}

}  // namespace

std::string songTitle(const SongRow& row) {
  if (!blank(row.info.title)) return row.info.title;
  if (!blank(row.name)) return row.name;
  return stemOf(row.fileName.empty() ? baseName(row.path) : row.fileName);
}

std::string formatSongDuration(double seconds) {
  if (!(seconds > 0)) return {};
  const long long total = static_cast<long long>(std::llround(seconds));
  const long long h = total / 3600, m = (total / 60) % 60, s = total % 60;
  char buf[32];
  if (h > 0) std::snprintf(buf, sizeof buf, "%lld:%02lld:%02lld", h, m, s);
  else std::snprintf(buf, sizeof buf, "%lld:%02lld", m, s);
  return buf;
}

std::string songColumnText(const SongRow& row, std::string_view c) {
  if (c == "title") return songTitle(row);
  if (c == "artist") return row.info.artist;
  if (c == "album") return row.info.album;
  if (c == "albumArtist") return row.info.albumArtist;
  if (c == "year") return row.info.year;
  if (c == "genre") return row.info.genre;
  if (c == "track") return row.info.track > 0 ? std::to_string(row.info.track) : std::string();
  if (c == "disc") return row.info.disc > 0 ? std::to_string(row.info.disc) : std::string();
  if (c == "duration") return formatSongDuration(row.info.duration);
  if (c == "fileName") return row.fileName.empty() ? baseName(row.path) : row.fileName;
  if (c == "added") return dateText(row.addedMs);
  if (c == "tags") return joinTags(row.tags);
  if (c == "lyrics") return row.wordSynced ? "Word" : row.syncedLyrics ? "Line" : row.hasLyrics ? "Plain" : "";
  if (c == "rating") {
    std::string stars;
    for (int i = 0; i < clampRating(row.stats.rating); ++i) stars += "★";
    return stars;
  }
  if (c == "plays") return row.stats.playCount > 0 ? std::to_string(row.stats.playCount) : std::string();
  if (c == "lastPlayed") return dateText(row.stats.lastPlayedMs);
  return {};
}

int compareSongs(const SongRow& a, const SongRow& b, std::string_view c) {
  if (numberColumn(c)) {
    const double x = numberOf(a, c), y = numberOf(b, c);
    return x < y ? -1 : x > y ? 1 : 0;
  }
  if (c == "year") {  // "1999" before "2005"; a year text that is not a number sorts as text
    return naturalCompare(a.info.year, b.info.year);
  }
  return naturalCompare(songColumnText(a, c), songColumnText(b, c));
}

std::vector<std::size_t> sortedSongOrder(const std::vector<SongRow>& rows, std::string_view column, bool desc) {
  static constexpr std::string_view kKnown[] = {"title", "artist", "album", "albumArtist", "year", "genre",
                                                "track", "disc", "duration", "fileName", "added", "tags",
                                                "lyrics", "rating", "plays", "lastPlayed"};
  std::string_view c = "title";
  for (std::string_view k : kKnown)
    if (k == column) c = k;
  std::vector<std::size_t> order(rows.size());
  std::iota(order.begin(), order.end(), std::size_t{0});
  std::stable_sort(order.begin(), order.end(), [&](std::size_t i, std::size_t j) {
    const SongRow& a = rows[i];
    const SongRow& b = rows[j];
    const bool ea = emptyIn(a, c), eb = emptyIn(b, c);
    if (ea != eb) return eb;  // empty values last, in both directions
    if (!ea) {
      int r = compareSongs(a, b, c);
      if (desc) r = -r;
      if (r != 0) return r < 0;
    }
    // Album order inside an album: disc, then track (the usual wish when sorting by album or album artist).
    if (c == "album" || c == "albumArtist") {
      if (a.info.disc != b.info.disc) return a.info.disc < b.info.disc;
      if (a.info.track != b.info.track) return a.info.track < b.info.track;
    }
    return tieBreak(a, b) < 0;
  });
  return order;
}

std::string songSearchText(const SongRow& row) {
  return lower(songTitle(row) + '\n' + row.info.artist + '\n' + row.info.album + '\n' + row.info.albumArtist + '\n' +
               row.info.genre + '\n' + songColumnText(row, "fileName") + '\n' + joinTags(row.tags));
}

bool searchTextMatches(std::string_view text, std::string_view query) {
  const std::string q = lower(query);
  std::size_t i = 0;
  while (i < q.size()) {
    while (i < q.size() && (q[i] == ' ' || q[i] == '\t')) ++i;
    std::size_t j = i;
    while (j < q.size() && q[j] != ' ' && q[j] != '\t') ++j;
    if (j > i && text.find(q.substr(i, j - i)) == std::string_view::npos) return false;
    i = j;
  }
  return true;
}

bool songMatches(const SongRow& row, std::string_view query) { return searchTextMatches(songSearchText(row), query); }

namespace {

bool asciiAlphaNumeric(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

// A word's score inside one lower-cased field; 0 when the word is not there. The field's weight keeps a title match
// above an artist match, an artist match above an album match, and so on.
int fieldMatchScore(const std::string& field, const std::string& word, int weight) {
  if (field.empty() || word.empty()) return 0;
  const std::size_t at = field.find(word);
  if (at == std::string::npos) return 0;
  int bonus = 30;  // anywhere inside the field
  if (field.size() == word.size()) bonus = 120;  // the whole field
  else if (at == 0) bonus = 90;  // the start of the field
  else if (!asciiAlphaNumeric(field[at - 1])) bonus = 65;  // the start of a word inside the field
  bonus += std::max(0, 10 - static_cast<int>(at));  // earlier in the field wins a tie
  return weight + bonus;
}

}  // namespace

int songSearchScore(const SongRow& row, std::string_view query) {
  const std::string q = lower(query);
  std::vector<std::string> words;
  std::size_t i = 0;
  while (i < q.size()) {
    while (i < q.size() && (q[i] == ' ' || q[i] == '\t')) ++i;
    std::size_t j = i;
    while (j < q.size() && q[j] != ' ' && q[j] != '\t') ++j;
    if (j > i) words.push_back(q.substr(i, j - i));
    i = j;
  }
  if (words.empty()) return 0;
  const std::string title = lower(songTitle(row));
  const std::string artist = lower(row.info.artist);
  const std::string albumArtist = lower(row.info.albumArtist);
  const std::string album = lower(row.info.album);
  const std::string genre = lower(row.info.genre);
  const std::string fileName = lower(songColumnText(row, "fileName"));
  const std::string tags = lower(joinTags(row.tags));
  int total = 0;
  for (const std::string& word : words) {
    int best = 0;
    best = std::max(best, fieldMatchScore(title, word, 10000));
    best = std::max(best, fieldMatchScore(artist, word, 6000));
    best = std::max(best, fieldMatchScore(albumArtist, word, 5000));
    best = std::max(best, fieldMatchScore(album, word, 4000));
    best = std::max(best, fieldMatchScore(genre, word, 1500));
    best = std::max(best, fieldMatchScore(fileName, word, 1200));
    best = std::max(best, fieldMatchScore(tags, word, 800));
    if (best == 0) return 0;
    total += best;
  }
  return total;
}

std::string lyricFileFor(const std::string& songPath) {
  const std::size_t slash = songPath.find_last_of("/\\");
  const std::size_t dot = songPath.find_last_of('.');
  if (dot == std::string::npos || (slash != std::string::npos && dot < slash) || dot == slash + 1)
    return songPath + ".lrc";
  return songPath.substr(0, dot) + ".lrc";
}

}  // namespace rancha
