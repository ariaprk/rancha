// Tests for lyrics parsing and writing (core/src/lyrics.cpp).
#include <string>

#include "check.h"
#include "rancha/lyrics.h"

void testLyrics() {
  using namespace rancha;

  // Times.
  CHECK(formatLyricTime(0) == "00:00.00");
  CHECK(formatLyricTime(12340) == "00:12.34");
  CHECK(formatLyricTime(61005) == "01:01.00");
  CHECK(formatLyricTime(-5) == "00:00.00");
  CHECK(formatLyricTime(100 * 60000) == "100:00.00");

  // Plain lyrics: no times, blank lines at the ends dropped, verse breaks kept, "[Chorus]" stays text.
  {
    const Lyrics l = parseLyrics("\n\nFirst line\n\n[Chorus]\r\nSecond line\n\n");
    CHECK(!l.synced);
    CHECK(!l.wordSynced);
    CHECK(l.lines.size() == 4);
    CHECK(l.lines[0].text == "First line");
    CHECK(l.lines[1].text.empty());
    CHECK(l.lines[2].text == "[Chorus]");
    CHECK(l.lines[3].text == "Second line");
    CHECK(l.lines[0].startMs == -1);
    CHECK(lyricLineAt(l, 5000) == -1);
    CHECK(formatLyrics(l) == "First line\n\n[Chorus]\nSecond line\n");
  }

  // Line-synced LRC with tags, a repeated chorus, unsorted lines and every time form.
  {
    const std::string lrc =
        "\xEF\xBB\xBF[ar: Someone]\n[ti:Song]\n[00:20.5]Third\n[00:05.00][00:30.123]Chorus\n[00:10]Second\n[00:12:50]Colon\n";
    const Lyrics l = parseLyrics(lrc);
    CHECK(l.synced);
    CHECK(!l.wordSynced);
    CHECK(l.tags.at("ar") == "Someone");
    CHECK(l.tags.at("ti") == "Song");
    CHECK(l.lines.size() == 5);
    CHECK(l.lines[0].startMs == 5000 && l.lines[0].text == "Chorus");
    CHECK(l.lines[1].startMs == 10000 && l.lines[1].text == "Second");
    CHECK(l.lines[2].startMs == 12500 && l.lines[2].text == "Colon");
    CHECK(l.lines[3].startMs == 20500 && l.lines[3].text == "Third");
    CHECK(l.lines[4].startMs == 30123 && l.lines[4].text == "Chorus");
    CHECK(l.lines[0].endMs == 10000);
    CHECK(l.lines[4].endMs == -1);
    CHECK(lyricLineAt(l, 0) == -1);
    CHECK(lyricLineAt(l, 5000) == 0);
    CHECK(lyricLineAt(l, 9999) == 0);
    CHECK(lyricLineAt(l, 10000) == 1);
    CHECK(lyricLineAt(l, 999999) == 4);
    // Written back sorted, tags first; parsing it again gives the same lines.
    const std::string out = formatLyrics(l);
    CHECK(out.rfind("[ar:Someone]\n[ti:Song]\n[00:05.00]Chorus\n", 0) == 0);
    const Lyrics again = parseLyrics(out);
    CHECK(again.lines.size() == 5);
    CHECK(again.lines[3].startMs == 20500 && again.lines[3].text == "Third");
  }

  // Offset: positive shows the lyrics earlier, never below zero; the tag is applied, not kept.
  {
    const Lyrics l = parseLyrics("[offset:+500]\n[00:00.20]A\n[00:02.00]B\n");
    CHECK(l.lines[0].startMs == 0);
    CHECK(l.lines[1].startMs == 1500);
    CHECK(l.tags.count("offset") == 0);
    const Lyrics m = parseLyrics("[offset:-250]\n[00:01.00]A\n");
    CHECK(m.lines[0].startMs == 1250);
  }

  // Word-synced (enhanced) LRC.
  {
    const Lyrics l = parseLyrics("[00:10.00]<00:10.00>Word <00:10.50>by <00:11.00>word\n[00:12.00]Plain line\n");
    CHECK(l.synced);
    CHECK(l.wordSynced);
    CHECK(l.lines.size() == 2);
    CHECK(l.lines[0].text == "Word by word");
    CHECK(l.lines[0].words.size() == 3);
    CHECK(l.lines[0].words[0].text == "Word ");
    CHECK(l.lines[0].words[1].startMs == 10500);
    CHECK(l.lines[0].words[2].text == "word");
    CHECK(l.lines[1].words.empty());
    CHECK(lyricWordAt(l, 0, 9000) == -1);
    CHECK(lyricWordAt(l, 0, 10000) == 0);
    CHECK(lyricWordAt(l, 0, 10700) == 1);
    CHECK(lyricWordAt(l, 0, 11500) == 2);
    CHECK(lyricWordAt(l, 1, 12500) == -1);
    CHECK(lyricWordAt(l, 7, 0) == -1);
    const std::string out = formatLyrics(l);
    CHECK(out == "[00:10.00]<00:10.00>Word <00:10.50>by <00:11.00>word\n[00:12.00]Plain line\n");
    // Text before the first word time belongs to the line start.
    const Lyrics m = parseLyrics("[00:01.00]Hey <00:01.40>you\n");
    CHECK(m.lines[0].words.size() == 2);
    CHECK(m.lines[0].words[0].startMs == 1000 && m.lines[0].words[0].text == "Hey ");
  }

  // Broken tags stay text and never throw.
  {
    const Lyrics l = parseLyrics("[00:99.00]Bad seconds\n[ab:cd:ef\n<00:01.00>\n[]x\n");
    CHECK(!l.synced);
    CHECK(l.lines.size() == 4);
    CHECK(l.lines[0].text == "[00:99.00]Bad seconds");
    CHECK(parseLyrics("").lines.empty());
  }
}
