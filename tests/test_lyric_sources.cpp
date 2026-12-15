// Tests for online lyric sources (core/src/lyric_sources.cpp): URLs and reply parsing, no network.
#include <string>
#include <vector>

#include "check.h"
#include "rancha/lyric_sources.h"
#include "rancha/lyrics.h"

void testLyricSources() {
  using namespace rancha;

  // Source order.
  CHECK(defaultLyricSourceOrder() == std::vector<std::string>({"local", "lrclib", "lrcmux", "lyricsovh"}));
  CHECK(cleanLyricSourceOrder({"lyricsovh", "bogus", "lrclib", "lyricsovh"}) ==
        std::vector<std::string>({"lyricsovh", "lrclib"}));
  CHECK(cleanLyricSourceOrder({}).empty());
  CHECK(lyricSourceName("lrclib") == "LRCLIB");
  CHECK(lyricSourceName("nope").empty());

  // URL encoding and request URLs.
  CHECK(urlEncode("AC/DC & Co") == "AC%2FDC%20%26%20Co");
  CHECK(urlEncode("a-b_c.d~e") == "a-b_c.d~e");
  CHECK(urlEncode("\xD8\xB3") == "%D8%B3");
  LyricQuery q{" Artist ", "Song Title", "Album", 215};
  CHECK(lyricRequestUrl("lrclib", q) ==
        "https://lrclib.net/api/get?artist_name=Artist&track_name=Song%20Title&album_name=Album&duration=215");
  CHECK(lyricRequestUrl("lrcmux", q) == "https://api.lrcmux.dev/get?artist=Artist&title=Song%20Title&format=json");
  CHECK(lyricRequestUrl("lyricsovh", q) == "https://api.lyrics.ovh/v1/Artist/Song%20Title");
  CHECK(lyricRequestUrl("local", q).empty());
  CHECK(lyricRequestUrl("lrclib", LyricQuery{"", "x", "", 0}).empty());
  CHECK(lyricRequestUrl("lrclib", LyricQuery{"a", "b", "", 0}) == "https://lrclib.net/api/get?artist_name=a&track_name=b");

  // LRCLIB word-synced lyricsfile (YAML) to enhanced LRC.
  {
    const std::string yaml =
        "version: '1.0'\nmetadata:\n  title: Song\nlines:\n- text: We're no\n  start_ms: 19220\n  words:\n"
        "  - text: 'We''re '\n    start_ms: 19220\n  - text: \"no\"\n    start_ms: 19485\n  end_ms: 21504\n"
        "- text: Plain line\n  start_ms: 65000\n";
    CHECK(lyricsfileToLrc(yaml) == "[00:19.22]<00:19.22>We're <00:19.48>no\n[01:05.00]Plain line\n");
    const std::string yaml2 =
        "version: \"1.0\"\nlines:\n- text: \"Hi there \"\n  words:\n  - text: \"Hi \"\n    start_ms: 1000\n"
        "    end_ms: 1400\n  - text: \"there \"\n    start_ms: 1400\n    end_ms: 2000\n- text: \"Broken\"\n"
        "  start_ms: null\nplain: |-\n  text: Hi there\n";
    CHECK(lyricsfileToLrc(yaml2) == "[00:01.00]<00:01.00>Hi <00:01.40>there \n");
    CHECK(lyricsfileToLrc("lines:\n- text: Hi\n  start_ms: 1000\n").empty());
    CHECK(lyricsfileToLrc("").empty());
  }

  // LRCLIB replies.
  {
    LyricResult r = parseLyricReply("lrclib", R"({"syncedLyrics":"[00:01.00]One\n[00:02.00]Two","plainLyrics":"One\nTwo"})");
    CHECK(r.found && !r.instrumental);
    CHECK(parseLyrics(r.lrc).synced);
    r = parseLyricReply("lrclib", R"({"syncedLyrics":null,"plainLyrics":"Only plain"})");
    CHECK(r.found && r.lrc == "Only plain");
    r = parseLyricReply("lrclib", R"({"instrumental":true,"syncedLyrics":null,"plainLyrics":null})");
    CHECK(r.found && r.instrumental && r.lrc.empty());
    r = parseLyricReply("lrclib", R"({"code":404,"name":"TrackNotFound"})");
    CHECK(!r.found);
    r = parseLyricReply("lrclib",
                        R"({"syncedLyrics":"[00:01.00]Hi","lyricsfile":"lines:\n- text: Hi\n  words:\n  - text: Hi\n    start_ms: 1000\n"})");
    CHECK(r.found && parseLyrics(r.lrc).wordSynced);
    CHECK(!parseLyricReply("lrclib", "not json").found);
    CHECK(!parseLyricReply("lrclib", "[1,2]").found);
  }

  // lrcmux replies.
  {
    const std::string word =
        R"({"meta":{"level":"word"},"lines":[{"text":"Hey you","start":1000,"end":2000,)"
        R"("words":[{"text":"Hey ","start":1000},{"text":"you","start":1400}]},{"text":"Next","start":3000}]})";
    LyricResult r = parseLyricReply("lrcmux", word);
    CHECK(r.found);
    CHECK(r.lrc == "[00:01.00]<00:01.00>Hey <00:01.40>you\n[00:03.00]Next\n");
    const Lyrics l = parseLyrics(r.lrc);
    CHECK(l.wordSynced && l.lines.size() == 2);
    r = parseLyricReply("lrcmux", R"({"meta":{"level":"line"},"lines":[{"text":"A","start":500,"words":[{"text":"A","start":500}]}]})");
    CHECK(r.lrc == "[00:00.50]A\n");
    r = parseLyricReply("lrcmux", R"({"meta":{"level":"none"},"lines":[{"text":"Plain"},{"text":"Two"}]})");
    CHECK(r.found && r.lrc == "Plain\nTwo\n");
    CHECK(parseLyricReply("lrcmux", R"({"meta":{"instrumental":true},"lines":[]})").instrumental);
    CHECK(!parseLyricReply("lrcmux", R"({"meta":{},"lines":[]})").found);
  }

  // lyrics.ovh replies.
  {
    LyricResult r = parseLyricReply("lyricsovh", R"({"lyrics":"Paroles de la chanson X par Y\r\nLine one\r\nLine two"})");
    CHECK(r.found && r.lrc == "Line one\nLine two");
    CHECK(!parseLyricReply("lyricsovh", R"({"error":"No lyrics found"})").found);
    CHECK(!parseLyricReply("lyricsovh", R"({"lyrics":"  "})").found);
  }
  CHECK(!parseLyricReply("unknown", R"({"lyrics":"x"})").found);
}
