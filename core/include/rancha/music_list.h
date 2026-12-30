#pragma once
// SONG LIST (R11): the rows of the Music page's middle pane, written from scratch.
//   - the text of every column (rancha::kMusicColumns) for one song;
//   - sorting by any column: text columns in natural order (rancha::naturalCompare), number columns by value;
//     songs with an empty value always go last (in both directions); ties fall back to title, then the path,
//     so the order never jumps around;
//   - the instant search: every word of the query must be found (ASCII case ignored) in the title, artist,
//     album, album artist, genre, file name or tags.
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "rancha/song_info.h"

namespace rancha {

struct SongRow {
  std::string itemId;
  std::string path;      // the song file (UTF-8)
  std::string fileName;  // "Song.flac"
  std::string name;      // the library item's name: the title when the file has no title tag
  SongInfo info;
  std::vector<std::string> tags;  // the library item's tags
  std::int64_t addedMs = 0;       // when it was added to the library
  bool hasLyrics = false;         // a .lrc next to it or lyrics in its tags
  bool syncedLyrics = false;      // ... and they have times
  bool wordSynced = false;        // ... and word times
  SongStats stats;
  bool missing = false;  // the file was not found
};

// The title shown: the tag, else the item's name, else the file name without its extension.
std::string songTitle(const SongRow& row);

// "3:07", "1:02:03"; "" for 0 or less.
std::string formatSongDuration(double seconds);

// The text shown in one column ("" when the song has no value there). "cover" gives "".
std::string songColumnText(const SongRow& row, std::string_view column);

// < 0 when `a` comes before `b` in ascending order of `column` (empty values excluded: see sortedSongOrder).
int compareSongs(const SongRow& a, const SongRow& b, std::string_view column);

// Indexes into `rows` in the order shown. An unknown column sorts by title.
std::vector<std::size_t> sortedSongOrder(const std::vector<SongRow>& rows, std::string_view column, bool desc);

// The instant search. An empty (or blank) query matches every song.
// The lower-cased text the search looks through for a song: title, artist, album, album artist, genre, file name, tags.
std::string songSearchText(const SongRow& row);
// True when every word of `query` (blanks split the words, case is ignored) is inside `text`, a songSearchText() result.
bool searchTextMatches(std::string_view text, std::string_view query);
bool songMatches(const SongRow& row, std::string_view query);
// How well `row` matches `query`: 0 when a word of `query` is missing, otherwise a positive score.
// The title weighs most, then the artist / album artist, then the album, then the other searchable fields;
// an exact or starting match in a field beats one in the middle of it. Used to order search results.
int songSearchScore(const SongRow& row, std::string_view query);

// The lyric file next to a song: "/music/a.flac" -> "/music/a.lrc".
std::string lyricFileFor(const std::string& songPath);

}  // namespace rancha
