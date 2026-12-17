#pragma once
// ONLINE TAG FIX (R11): looks a song up in two open catalogues and offers its tags (title, artist, album, album artist,
// genre, year, track and disc numbers) for the tag editor. Written from scratch from the public API descriptions.
//   MusicBrainz (https://musicbrainz.org/doc/MusicBrainz_API): recording search, no key, at most one request per
//   second. Its data is CC0. The tags of a recording give the genre.
//   Apple Music / iTunes Search (https://performance-partners.apple.com/search-api): song search, no key. Gives
//   genre, year and track numbers for most commercial releases.
// Core builds the URLs and reads the replies; the app moves the bytes (User-Agent "Rancha"; only the title, artist
// and album are sent). A field a source does not know comes back empty (0 for numbers) and is never written over
// the song's own value.
#include <string>
#include <vector>

namespace rancha {

struct TagCandidate {
  std::string source;       // "MusicBrainz" or "iTunes"
  std::string title;
  std::string artist;
  std::string album;
  std::string albumArtist;  // "" when the source did not say
  std::string genre;
  int year = 0;
  int track = 0;
  int trackTotal = 0;
  int disc = 0;             // 0 for a single-disc album
  int discTotal = 0;
  std::string coverUrl;     // the picture written into the song (iTunes 600 px, or a Cover Art Archive front cover), "" if none
  std::string thumbUrl;     // a small picture of it for the list of matches, "" if none
};

// MusicBrainz recording search for a song; "" when the title is empty. The album only helps to rank the releases.
std::string musicBrainzTagUrl(const std::string& artist, const std::string& album, const std::string& title);

// iTunes song search; "" when the title is empty.
std::string itunesTagUrl(const std::string& artist, const std::string& title);

// Up to 12 (MusicBrainz) or 10 (iTunes) matches, best first. A broken or unexpected body gives none.
std::vector<TagCandidate> parseMusicBrainzTags(const std::string& body);
std::vector<TagCandidate> parseItunesTags(const std::string& body);

// Accepts only https URLs on musicbrainz.org and itunes.apple.com (also checked after every redirect).
bool isTagHost(const std::string& url);

}  // namespace rancha
