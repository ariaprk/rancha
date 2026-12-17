#pragma once
// SONG COVER SEARCH (R11): album covers for the tag editor, written from scratch.
//   MusicBrainz (https://musicbrainz.org/doc/MusicBrainz_API): an open API, no key, at most one request per second.
//   Its data is CC0. The release search finds the album.
//   Cover Art Archive (https://coverartarchive.org): the front cover of a MusicBrainz release, by its id
//   ("/release/<id>/front-250" for the thumbnail, "/front-500" and "/front" for bigger ones).
// The pictures have their own owners: the app only downloads the one the user picks and writes it into their song.
// Core builds the URLs and reads the replies; the app moves the bytes (User-Agent "Rancha", and only artist, album
// and title are sent).
#include <string>
#include <vector>

namespace rancha {

struct CoverCandidate {
  std::string releaseId;  // MusicBrainz release id (a UUID)
  std::string title;      // the album
  std::string artist;
  std::string date;       // "1969-09-26", "1969" or ""
  std::string country;
  std::string thumbUrl;   // about 250 px
  std::string imageUrl;   // about 500 px, the one written into the song
  std::string fullUrl;    // the original size (can be several MB)
};

// Inside a Lucene phrase ("..."): backslashes and quotes get a backslash in front.
std::string luceneQuote(const std::string& text);

// The MusicBrainz release search, or "" when there is nothing to search for. Without an album the song title is
// used as the album name (a single is often its own release).
std::string coverSearchUrl(const std::string& artist, const std::string& album, const std::string& title);

// The releases of a reply, best match first. Releases without an id are skipped; a broken body gives none.
std::vector<CoverCandidate> parseCoverSearch(const std::string& body);

// Accepts only https URLs on coverartarchive.org, the archive.org hosts it sends the pictures from, and the
// *.mzstatic.com hosts that serve the iTunes artwork.
bool isCoverHost(const std::string& url);

}  // namespace rancha
