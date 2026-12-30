// The Music page's song list: column texts, sorting, instant search, the .lrc next to a song.
#include <string>
#include <vector>

#include "check.h"
#include "rancha/music_list.h"

namespace {

rancha::SongRow song(const std::string& title, const std::string& artist, const std::string& album = {}, int track = 0,
                     int disc = 0, const std::string& path = {}) {
  rancha::SongRow r;
  r.info.title = title;
  r.info.artist = artist;
  r.info.album = album;
  r.info.track = track;
  r.info.disc = disc;
  r.path = path.empty() ? "/music/" + title + ".flac" : path;
  return r;
}

std::vector<std::string> titles(const std::vector<rancha::SongRow>& rows, const std::vector<std::size_t>& order) {
  std::vector<std::string> out;
  for (std::size_t i : order) out.push_back(rancha::songTitle(rows[i]));
  return out;
}

}  // namespace

void testMusicList() {
  using namespace rancha;

  // Titles: the tag, else the item's name, else the file name without its extension.
  {
    SongRow r;
    r.path = "/music/Track 01.mp3";
    CHECK(songTitle(r) == "Track 01");
    r.name = "My Song";
    CHECK(songTitle(r) == "My Song");
    r.info.title = "Tagged";
    CHECK(songTitle(r) == "Tagged");
    r.info.title = "   ";
    CHECK(songTitle(r) == "My Song");
  }

  // Durations.
  CHECK(formatSongDuration(0).empty());
  CHECK(formatSongDuration(-3).empty());
  CHECK(formatSongDuration(187) == "3:07");
  CHECK(formatSongDuration(59.6) == "1:00");
  CHECK(formatSongDuration(3723) == "1:02:03");

  // Column texts.
  {
    SongRow r = song("Come Together", "The Beatles", "Abbey Road", 1, 1, "/music/come.flac");
    r.info.year = "1969";
    r.info.duration = 259.9;
    r.tags = {"rock", "60s"};
    r.addedMs = 1'700'000'000'000;  // 2023-11-14 22:13:20 UTC
    r.stats.rating = 3;
    r.stats.playCount = 12;
    CHECK(songColumnText(r, "title") == "Come Together");
    CHECK(songColumnText(r, "artist") == "The Beatles");
    CHECK(songColumnText(r, "year") == "1969");
    CHECK(songColumnText(r, "track") == "1");
    CHECK(songColumnText(r, "duration") == "4:20");
    CHECK(songColumnText(r, "fileName") == "come.flac");
    CHECK(songColumnText(r, "added") == "2023-11-14");
    CHECK(songColumnText(r, "tags") == "rock, 60s");
    CHECK(songColumnText(r, "rating") == "\u2605\u2605\u2605");
    CHECK(songColumnText(r, "plays") == "12");
    CHECK(songColumnText(r, "lastPlayed").empty());
    CHECK(songColumnText(r, "cover").empty());
    CHECK(songColumnText(r, "lyrics").empty());
    r.hasLyrics = true;
    CHECK(songColumnText(r, "lyrics") == "Plain");
    r.syncedLyrics = true;
    CHECK(songColumnText(r, "lyrics") == "Line");
    r.wordSynced = true;  // word times beat line times
    CHECK(songColumnText(r, "lyrics") == "Word");
    SongRow none;
    CHECK(songColumnText(none, "track").empty());
    CHECK(songColumnText(none, "rating").empty());
    CHECK(songColumnText(none, "added").empty());
  }

  // Sorting: natural order, ASCII case ignored, empty values last in both directions.
  {
    const std::vector<SongRow> rows = {song("Song 10", "b"), song("Song 2", ""), song("Song 1", "A")};
    CHECK(titles(rows, sortedSongOrder(rows, "title", false)) ==
          (std::vector<std::string>{"Song 1", "Song 2", "Song 10"}));
    CHECK(titles(rows, sortedSongOrder(rows, "title", true)) ==
          (std::vector<std::string>{"Song 10", "Song 2", "Song 1"}));
    CHECK(titles(rows, sortedSongOrder(rows, "artist", false)) ==
          (std::vector<std::string>{"Song 1", "Song 10", "Song 2"}));
    CHECK(titles(rows, sortedSongOrder(rows, "artist", true)) ==
          (std::vector<std::string>{"Song 10", "Song 1", "Song 2"}));
    // unknown column: by title
    CHECK(titles(rows, sortedSongOrder(rows, "nonsense", false)) ==
          (std::vector<std::string>{"Song 1", "Song 2", "Song 10"}));
    CHECK(sortedSongOrder({}, "title", false).empty());
  }

  // Album: disc, then track inside one album; songs without an album last.
  {
    const std::vector<SongRow> rows = {song("C", "x", "Album", 1, 2), song("B", "x", "Album", 2, 1),
                                       song("Z", "x", ""), song("A", "x", "Album", 1, 1),
                                       song("Y", "x", "Another", 5, 0)};
    CHECK(titles(rows, sortedSongOrder(rows, "album", false)) ==
          (std::vector<std::string>{"A", "B", "C", "Y", "Z"}));
  }

  // Number columns: by value; no value goes last.
  {
    std::vector<SongRow> rows = {song("a", ""), song("b", ""), song("c", "")};
    rows[0].info.duration = 300;
    rows[2].info.duration = 90;
    CHECK(titles(rows, sortedSongOrder(rows, "duration", false)) == (std::vector<std::string>{"c", "a", "b"}));
    CHECK(titles(rows, sortedSongOrder(rows, "duration", true)) == (std::vector<std::string>{"a", "c", "b"}));
    rows[1].syncedLyrics = rows[1].hasLyrics = true;
    rows[2].hasLyrics = true;
    CHECK(titles(rows, sortedSongOrder(rows, "lyrics", true)) == (std::vector<std::string>{"b", "c", "a"}));
  }

  // Instant search: every word somewhere, ASCII case ignored.
  {
    SongRow r = song("Come Together", "The Beatles", "Abbey Road");
    r.tags = {"Classic"};
    CHECK(songMatches(r, ""));
    CHECK(songMatches(r, "   "));
    CHECK(songMatches(r, "beat abbey"));
    CHECK(songMatches(r, "  TOGETHER  "));
    CHECK(songMatches(r, "classic"));
    CHECK(songMatches(r, "together.flac"));
    CHECK(!songMatches(r, "beatles stones"));
  }

  // Search scoring: the title comes before the artist, the artist before the album; an exact or starting match
  // inside a field beats one in the middle of it.
  {
    SongRow unethical = song("UNETHICAL", "Faouzia", "UNETHICAL");
    SongRow solitude = song("Solitude", "Karunesh", "Global Spirit");
    SongRow bruno = song("24K Magic", "Bruno Mars", "24K Magic");
    SongRow soundtrack = song("Free", "Various Artists", "Original Motion Picture Soundtrack");
    CHECK(songSearchScore(unethical, "unet") > 0);
    CHECK(songSearchScore(solitude, "unet") == 0);
    CHECK(songSearchScore(unethical, "une") > songSearchScore(solitude, "une"));
    CHECK(songSearchScore(unethical, "un") > songSearchScore(bruno, "un"));
    CHECK(songSearchScore(bruno, "un") > songSearchScore(soundtrack, "un"));
    CHECK(songSearchScore(unethical, "UN") == songSearchScore(unethical, "un"));
    CHECK(songSearchScore(unethical, "unethical faouzia") > 0);
    CHECK(songSearchScore(unethical, "unethical stones") == 0);
    CHECK(songSearchScore(unethical, "   ") == 0);
    const int exact = songSearchScore(song("un", "x", "y"), "un");
    const int prefix = songSearchScore(song("united", "x", "y"), "un");
    const int inside = songSearchScore(song("fun", "x", "y"), "un");
    CHECK(exact > prefix);
    CHECK(prefix > inside);
    CHECK(inside > 0);
  }

  // The .lrc next to a song.
  CHECK(lyricFileFor("/music/a.flac") == "/music/a.lrc");
  CHECK(lyricFileFor("/music/a.b.mp3") == "/music/a.b.lrc");
  CHECK(lyricFileFor("/music/noext") == "/music/noext.lrc");
  CHECK(lyricFileFor("/mu.sic/a") == "/mu.sic/a.lrc");
  CHECK(lyricFileFor("/music/.hidden") == "/music/.hidden.lrc");
  CHECK(lyricFileFor("C:\\Music\\x.m4a") == "C:\\Music\\x.lrc");
}
