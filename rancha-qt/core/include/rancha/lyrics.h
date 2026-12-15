#pragma once
// Lyrics (R11): plain text, line-synced LRC and word-synced ("enhanced") LRC, written from scratch.
//
//   [ar:Artist]            metadata tags (ar, ti, al, by, length, offset, ...) are kept in `tags`
//   [offset:+250]          positive offset = lyrics shown earlier (the LRC convention), applied by parseLyrics
//   [00:12.34]Line text    one line, start time mm:ss.xx (also mm:ss, mm:ss.x, mm:ss.xxx)
//   [00:12.34][01:40.00]   one text repeated at several times (a chorus) becomes several lines
//   [00:12.34]<00:12.34>Word <00:12.80>by <00:13.10>word     word-synced line (enhanced LRC)
//
// Text without any time tag is plain lyrics: `synced` is false and every line has startMs = -1.
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace rancha {

struct LyricWord {
  std::int64_t startMs = -1;
  std::string text;  // includes its trailing space, so joining the words gives the line back
};

struct LyricLine {
  std::int64_t startMs = -1;  // -1 for plain lyrics
  std::int64_t endMs = -1;    // start of the next line, or -1 for the last one
  std::string text;
  std::vector<LyricWord> words;  // empty unless the line is word-synced
};

struct Lyrics {
  bool synced = false;      // at least one line has a time
  bool wordSynced = false;  // at least one line has word times
  std::map<std::string, std::string> tags;
  std::vector<LyricLine> lines;  // sorted by startMs when synced
};

// Parses any of the forms above. Never throws; unknown or broken tags are kept as text.
Lyrics parseLyrics(const std::string& text);

// Writes LRC back. Synced lyrics get [mm:ss.xx] per line (and <mm:ss.xx> per word when the line has words);
// plain lyrics are written as plain lines. Tags come first, except `offset`, which parseLyrics already applied.
std::string formatLyrics(const Lyrics& lyrics);

// "mm:ss.xx" for a time in milliseconds (minutes may grow past 99).
std::string formatLyricTime(std::int64_t ms);

// Index of the line playing at `ms` (the last line with startMs <= ms), or -1 before the first one or for plain lyrics.
int lyricLineAt(const Lyrics& lyrics, std::int64_t ms);

// Index of the word playing at `ms` inside line `line`, or -1.
int lyricWordAt(const Lyrics& lyrics, int line, std::int64_t ms);

}  // namespace rancha
