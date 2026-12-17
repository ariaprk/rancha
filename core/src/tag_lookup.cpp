// Online tag fix (R11), see rancha/tag_lookup.h.
#include "rancha/tag_lookup.h"

#include <algorithm>
#include <cctype>

#include <nlohmann/json.hpp>

#include "rancha/cover_search.h"
#include "rancha/lyric_sources.h"

namespace rancha {

namespace {

using nlohmann::json;

constexpr std::size_t kMaxMusicBrainz = 12;
constexpr std::size_t kMaxItunes = 10;
constexpr std::size_t kReleasesPerRecording = 3;

std::string trimmed(const std::string& s) {
  std::size_t a = 0;
  std::size_t b = s.size();
  while (a < b && std::isspace(static_cast<unsigned char>(s[a])) != 0) ++a;
  while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1])) != 0) --b;
  return s.substr(a, b - a);
}

std::string lower(std::string s) {
  for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

std::string jsonString(const json& j, const char* key) {
  if (!j.is_object()) return {};
  const auto it = j.find(key);
  if (it == j.end() || !it->is_string()) return {};
  return it->get<std::string>();
}

// A whole number from a JSON number, or from a string of digits; 0 when missing or silly.
int jsonInt(const json& j, const char* key) {
  if (!j.is_object()) return 0;
  const auto it = j.find(key);
  if (it == j.end()) return 0;
  if (it->is_number()) {
    const double v = it->get<double>();
    return v > 0 && v < 100000 ? static_cast<int>(v) : 0;
  }
  if (it->is_string()) {
    const std::string s = trimmed(it->get<std::string>());
    if (s.empty() || s.size() > 5) return 0;
    if (!std::all_of(s.begin(), s.end(), [](unsigned char c) { return std::isdigit(c) != 0; })) return 0;
    return std::stoi(s);
  }
  return 0;
}

// "Artist A feat. Artist B" from an artist-credit list.
std::string creditText(const json& holder) {
  if (!holder.is_object()) return {};
  const auto it = holder.find("artist-credit");
  if (it == holder.end() || !it->is_array()) return {};
  std::string out;
  for (const auto& part : *it) {
    if (part.is_string()) {
      out += part.get<std::string>();
      continue;
    }
    std::string name = jsonString(part, "name");
    if (name.empty() && part.is_object() && part.contains("artist")) name = jsonString(part["artist"], "name");
    out += name;
    out += jsonString(part, "joinphrase");
  }
  return trimmed(out);
}

// The year from "2019", "2019-05" or "2019-05-02T10:00:00Z".
int yearOf(const std::string& date) {
  const std::string t = trimmed(date);
  if (t.size() < 4) return 0;
  for (int i = 0; i < 4; ++i)
    if (std::isdigit(static_cast<unsigned char>(t[static_cast<std::size_t>(i)])) == 0) return 0;
  return std::stoi(t.substr(0, 4));
}

// "classic rock" -> "Classic Rock", "r&b" -> "R&B". Bytes of non-ASCII letters are left alone.
std::string titleCase(std::string s) {
  bool start = true;
  for (char& c : s) {
    const unsigned char u = static_cast<unsigned char>(c);
    if (u >= 0x80) {
      start = false;
    } else if (std::isalnum(u) != 0) {
      if (start && std::isalpha(u) != 0) c = static_cast<char>(std::toupper(u));
      start = false;
    } else {
      start = c != '\'';
    }
  }
  return s;
}

// Compilations ("Greatest Hits") are listed after the albums and singles.
bool isCompilation(const json& release) {
  const auto g = release.find("release-group");
  if (g == release.end() || !g->is_object()) return false;
  const auto types = g->find("secondary-types");
  if (types == g->end() || !types->is_array()) return false;
  return std::any_of(types->begin(), types->end(), [](const json& t) { return t.is_string() && t.get<std::string>() == "Compilation"; });
}

bool sameCandidate(const TagCandidate& a, const TagCandidate& b) {
  return lower(a.title) == lower(b.title) && lower(a.artist) == lower(b.artist) && lower(a.album) == lower(b.album) &&
         a.year == b.year && a.track == b.track;
}

bool hasSame(const std::vector<TagCandidate>& list, const TagCandidate& c) {
  return std::any_of(list.begin(), list.end(), [&](const TagCandidate& o) { return sameCandidate(o, c); });
}

bool validId(const std::string& id) {
  if (id.empty() || id.size() > 64) return false;
  return std::all_of(id.begin(), id.end(), [](char c) {
    return std::isxdigit(static_cast<unsigned char>(c)) != 0 || c == '-';
  });
}

// The most used tag of a recording as a genre ("" when it has none).
std::string genreOf(const json& recording) {
  const auto it = recording.find("tags");
  if (it == recording.end() || !it->is_array()) return {};
  std::string best;
  int bestCount = -1;
  for (const auto& tag : *it) {
    const std::string name = trimmed(jsonString(tag, "name"));
    const int count = tag.is_object() && tag.contains("count") && tag["count"].is_number() ? tag["count"].get<int>() : 0;
    if (name.empty() || count <= bestCount) continue;
    best = name;
    bestCount = count;
  }
  return titleCase(best);
}

}  // namespace

std::string musicBrainzTagUrl(const std::string& artist, const std::string& album, const std::string& title) {
  const std::string t = trimmed(title);
  if (t.empty()) return {};
  const std::string a = trimmed(artist);
  const std::string r = trimmed(album);
  std::string query = "recording:\"" + luceneQuote(t) + "\"";
  if (!a.empty()) query += " AND artist:\"" + luceneQuote(a) + "\"";
  if (!r.empty()) query += " release:\"" + luceneQuote(r) + "\"";  // no AND: only ranks the matching releases higher
  return "https://musicbrainz.org/ws/2/recording/?fmt=json&limit=10&query=" + urlEncode(query);
}

std::string itunesTagUrl(const std::string& artist, const std::string& title) {
  const std::string t = trimmed(title);
  if (t.empty()) return {};
  const std::string a = trimmed(artist);
  const std::string term = a.empty() ? t : a + " " + t;
  return "https://itunes.apple.com/search?media=music&entity=song&limit=10&term=" + urlEncode(term);
}

std::vector<TagCandidate> parseMusicBrainzTags(const std::string& body) {
  std::vector<TagCandidate> out;
  const json j = json::parse(body, nullptr, false);
  if (j.is_discarded() || !j.is_object()) return out;
  const auto recordings = j.find("recordings");
  if (recordings == j.end() || !recordings->is_array()) return out;
  for (const auto& rec : *recordings) {
    if (!rec.is_object() || out.size() >= kMaxMusicBrainz) break;
    const std::string title = trimmed(jsonString(rec, "title"));
    if (title.empty()) continue;
    TagCandidate base;
    base.source = "MusicBrainz";
    base.title = title;
    base.artist = creditText(rec);
    base.genre = genreOf(rec);
    const int firstYear = yearOf(jsonString(rec, "first-release-date"));

    std::size_t added = 0;
    const auto releases = rec.find("releases");
    if (releases != rec.end() && releases->is_array()) {
      for (int pass = 0; pass < 2; ++pass) {  // albums and singles first, then compilations
        for (const auto& release : *releases) {
          if (!release.is_object() || added >= kReleasesPerRecording || out.size() >= kMaxMusicBrainz) break;
          if (isCompilation(release) != (pass == 1)) continue;
          TagCandidate c = base;
          c.album = trimmed(jsonString(release, "title"));
          c.albumArtist = creditText(release);
          c.year = yearOf(jsonString(release, "date"));
          if (c.year == 0) c.year = firstYear;
          {  // The Cover Art Archive front cover of the album (release group) or of this release; it may not exist.
            const std::string releaseId = lower(jsonString(release, "id"));
            std::string groupId;
            if (const auto g = release.find("release-group"); g != release.end()) groupId = lower(jsonString(*g, "id"));
            const std::string archive = validId(groupId)     ? "https://coverartarchive.org/release-group/" + groupId
                                        : validId(releaseId) ? "https://coverartarchive.org/release/" + releaseId
                                                             : std::string();
            if (!archive.empty()) {
              c.thumbUrl = archive + "/front-250";
              c.coverUrl = archive + "/front-500";
            }
          }
          c.trackTotal = jsonInt(release, "track-count");
          const auto media = release.find("media");
          if (media != release.end() && media->is_array() && !media->empty() && (*media)[0].is_object()) {
            const json& m = (*media)[0];
            c.disc = jsonInt(m, "position");
            if (const int n = jsonInt(m, "track-count"); n > 0) c.trackTotal = n;
            if (const auto tracks = m.find("track"); tracks != m.end() && tracks->is_array() && !tracks->empty())
              c.track = jsonInt((*tracks)[0], "number");  // "A1" on vinyl is not a number: stays 0
          }
          const int discs = jsonInt(release, "medium-count");
          if (c.disc <= 1 && discs <= 1) c.disc = 0;
          c.discTotal = discs > 1 ? discs : 0;
          if (hasSame(out, c)) continue;
          out.push_back(std::move(c));
          ++added;
        }
      }
    }
    if (added == 0) {  // a recording without releases still fixes the title and the artist
      base.year = firstYear;
      if (!hasSame(out, base)) out.push_back(base);
    }
  }
  return out;
}

std::vector<TagCandidate> parseItunesTags(const std::string& body) {
  std::vector<TagCandidate> out;
  const json j = json::parse(body, nullptr, false);
  if (j.is_discarded() || !j.is_object()) return out;
  const auto results = j.find("results");
  if (results == j.end() || !results->is_array()) return out;
  for (const auto& r : *results) {
    if (!r.is_object() || out.size() >= kMaxItunes) break;
    const std::string wrapper = jsonString(r, "wrapperType");
    if (!wrapper.empty() && wrapper != "track") continue;  // artists and albums are not songs
    TagCandidate c;
    c.source = "iTunes";
    c.title = trimmed(jsonString(r, "trackName"));
    if (c.title.empty()) continue;
    c.artist = trimmed(jsonString(r, "artistName"));
    c.album = trimmed(jsonString(r, "collectionName"));
    c.albumArtist = trimmed(jsonString(r, "collectionArtistName"));
    c.genre = trimmed(jsonString(r, "primaryGenreName"));
    c.year = yearOf(jsonString(r, "releaseDate"));
    c.track = jsonInt(r, "trackNumber");
    c.trackTotal = jsonInt(r, "trackCount");
    c.disc = jsonInt(r, "discNumber");
    c.discTotal = jsonInt(r, "discCount");
    // The reply gives a 100 px picture; the same file exists at other sizes by changing the size in its name.
    const std::string thumb = jsonString(r, "artworkUrl100");
    std::string art = thumb;
    const std::size_t sizeAt = art.rfind("/100x100bb");
    if (sizeAt != std::string::npos) art.replace(sizeAt, 10, "/600x600bb");
    if (isCoverHost(art)) c.coverUrl = art;
    if (isCoverHost(thumb)) c.thumbUrl = thumb;
    if (c.discTotal <= 1) {
      c.disc = 0;
      c.discTotal = 0;
    }
    if (hasSame(out, c)) continue;
    out.push_back(std::move(c));
  }
  return out;
}

bool isTagHost(const std::string& url) {
  const std::string prefix = "https://";
  if (url.size() <= prefix.size() || lower(url.substr(0, prefix.size())) != prefix) return false;
  const std::string rest = url.substr(prefix.size());
  const std::size_t end = rest.find_first_of("/?#");
  std::string host = lower(rest.substr(0, end));
  if (host.find('@') != std::string::npos) return false;  // no user info
  const std::size_t colon = host.find(':');
  if (colon != std::string::npos) {
    if (host.substr(colon + 1) != "443") return false;
    host = host.substr(0, colon);
  }
  return host == "musicbrainz.org" || host == "itunes.apple.com";
}

}  // namespace rancha
