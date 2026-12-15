#pragma once
// Online lyric sources (R11), written from scratch. Core only builds the request URLs and reads the replies; the app
// does the network part (User-Agent "Rancha", no personal data sent: only artist, title, album and duration).
//
// Sources, in the default order (the user can reorder or switch them off in Settings > Music):
//   local      a .lrc next to the song, then lyrics inside the song's tags (checked by the app, never online)
//   lrclib     https://lrclib.net         open API, no key; plain, line-synced and sometimes word-synced lyrics
//   lrcmux     https://api.lrcmux.dev     open API; line- and word-synced lyrics as JSON
//   lyricsovh  https://api.lyrics.ovh     open API; plain lyrics only
// Every reply is turned into LRC text (enhanced LRC when there are word times), so rancha::parseLyrics reads them all.
#include <string>
#include <vector>

namespace rancha {

struct LyricQuery {
  std::string artist;
  std::string title;
  std::string album;
  int durationSec = 0;  // 0 = unknown
};

struct LyricResult {
  bool found = false;
  bool instrumental = false;  // the source knows the song and says it has no words
  std::string lrc;            // LRC / enhanced LRC / plain text, ready for parseLyrics
};

// Source ids, in the default order.
std::vector<std::string> defaultLyricSourceOrder();
// True for sources that can give line- or word-synced lyrics (LRCLIB, lrcmux).
bool lyricSourceGivesSynced(const std::string& id);
std::string lyricSourceName(const std::string& id);  // "LRCLIB", "lrcmux", "lyrics.ovh", "Local file"

// Keeps known ids once each, in the given order; drops unknown ones. An empty list stays empty (all switched off).
std::vector<std::string> cleanLyricSourceOrder(const std::vector<std::string>& ids);

// Percent-encoding for one URL query value or path part (RFC 3986 unreserved characters stay as they are).
std::string urlEncode(const std::string& s);

// Request URL for an online source, or "" when the source is unknown or the query has no artist or title.
std::string lyricRequestUrl(const std::string& sourceId, const LyricQuery& q);

// Reads a reply body (HTTP 200). A 404 or a broken body gives found = false. Never throws.
LyricResult parseLyricReply(const std::string& sourceId, const std::string& body);

// LRCLIB's word-synced "lyricsfile" (a small YAML document) to enhanced LRC; "" when it has no word times.
std::string lyricsfileToLrc(const std::string& yaml);

}  // namespace rancha
