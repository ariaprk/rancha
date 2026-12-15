#pragma once
// Music tags (R11): read and write tags, embedded lyrics and the embedded cover of one song with TagLib 2.
// Works for every format TagLib knows (mp3, flac, ogg, opus, m4a/aac, wav, wv, ape, ...) through its unified
// property map and the "PICTURE" complex property, so there is no per-format code here.
// Linux only for now: the MinGW core_tests build has no TagLib and leaves this file out (see .devtools/mingw/build.sh).
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace rancha {

struct MusicTags {
  std::string title;
  std::string artist;
  std::string album;
  std::string albumArtist;
  std::string genre;
  std::string comment;
  std::string lyrics;  // embedded lyrics (USLT / LYRICS / ©lyr), plain or LRC
  int year = 0;
  int track = 0;
  int trackTotal = 0;
  int disc = 0;
  int discTotal = 0;
};

struct MusicInfo {
  bool ok = false;      // TagLib could open the file
  std::string format;   // lowercase file extension: "mp3", "flac", ...
  MusicTags tags;
  std::int64_t durationMs = 0;
  int bitrateKbps = 0;
  int sampleRate = 0;
  int channels = 0;
  bool hasCover = false;
};

struct MusicCover {
  std::vector<unsigned char> data;
  std::string mimeType;  // "image/jpeg", "image/png"
};

// Reads tags and audio properties. ok = false when the file can't be opened (missing, not audio, broken).
MusicInfo readMusicInfo(const std::string& path);

// The first embedded picture (the front cover when there are several), or empty data.
MusicCover readMusicCover(const std::string& path);

// Writes all fields of `tags` (an empty string or 0 clears that field). Returns false when TagLib can't save.
bool writeMusicTags(const std::string& path, const MusicTags& tags);

// Replaces every embedded picture with this one as the front cover; empty data removes the pictures.
bool writeMusicCover(const std::string& path, const MusicCover& cover);

// "image/jpeg" / "image/png" / "image/webp" from the first bytes, or "" for anything else.
std::string imageMimeType(const std::vector<unsigned char>& data);

// "3/12" -> {3, 12}, "7" -> {7, 0}; anything else -> {0, 0}.
std::pair<int, int> parseNumberPair(const std::string& s);

}  // namespace rancha
