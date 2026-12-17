// Song cover search (R11), see rancha/cover_search.h. Written from scratch from the public MusicBrainz and
// Cover Art Archive API descriptions.
#include "rancha/cover_search.h"

#include <unordered_set>

#include <algorithm>
#include <cctype>

#include <nlohmann/json.hpp>

#include "rancha/lyric_sources.h"

namespace rancha {

namespace {

using nlohmann::json;

std::string trimmed(const std::string& s) {
  std::size_t a = 0;
  std::size_t b = s.size();
  while (a < b && std::isspace(static_cast<unsigned char>(s[a])) != 0) ++a;
  while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1])) != 0) --b;
  return s.substr(a, b - a);
}

std::string jsonString(const json& j, const char* key) {
  if (!j.is_object()) return {};
  const auto it = j.find(key);
  if (it == j.end() || !it->is_string()) return {};
  return it->get<std::string>();
}

std::string lower(std::string s) {
  for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

// "Artist A feat. Artist B" from the artist-credit list.
std::string creditText(const json& release) {
  const auto it = release.find("artist-credit");
  if (it == release.end() || !it->is_array()) return {};
  std::string out;
  for (const auto& part : *it) {
    if (part.is_string()) {
      out += part.get<std::string>();
      continue;
    }
    std::string name = jsonString(part, "name");
    if (name.empty() && part.contains("artist")) name = jsonString(part["artist"], "name");
    out += name;
    out += jsonString(part, "joinphrase");
  }
  return trimmed(out);
}

bool validId(const std::string& id) {
  if (id.empty() || id.size() > 64) return false;
  return std::all_of(id.begin(), id.end(), [](char c) {
    return std::isxdigit(static_cast<unsigned char>(c)) != 0 || c == '-';
  });
}

}  // namespace

std::string luceneQuote(const std::string& text) {
  std::string out;
  out.reserve(text.size() + 2);
  for (char c : text) {
    if (c == '\\' || c == '"') out += '\\';
    out += c;
  }
  return out;
}

std::string coverSearchUrl(const std::string& artist, const std::string& album, const std::string& title) {
  const std::string a = trimmed(artist);
  const std::string t = trimmed(title);
  const std::string r = trimmed(album);
  if (!t.empty()) {
    // The song itself: every release that has this recording, so a wrong or empty album tag does not matter.
    std::string query = "recording:\"" + luceneQuote(t) + "\"";
    if (!a.empty()) query += " AND artist:\"" + luceneQuote(a) + "\"";
    return "https://musicbrainz.org/ws/2/recording/?fmt=json&limit=25&query=" + urlEncode(query);
  }
  if (r.empty()) return {};
  std::string query = "release:\"" + luceneQuote(r) + "\"";
  if (!a.empty()) query += " AND artist:\"" + luceneQuote(a) + "\"";
  return "https://musicbrainz.org/ws/2/release/?fmt=json&limit=12&query=" + urlEncode(query);
}

std::vector<CoverCandidate> parseCoverSearch(const std::string& body) {
  std::vector<CoverCandidate> out;
  const json j = json::parse(body, nullptr, false);
  if (j.is_discarded() || !j.is_object()) return out;
  std::unordered_set<std::string> seen;  // release ids and release-group ids already shown
  const auto add = [&](const json& release, const json* recording) {
    if (!release.is_object() || out.size() >= 24) return;
    const std::string id = lower(jsonString(release, "id"));
    if (!validId(id) || !seen.insert(id).second) return;
    // The release group (the album over all its editions) has a chosen front cover more often than one edition.
    std::string group;
    if (const auto g = release.find("release-group"); g != release.end() && g->is_object()) {
      group = lower(jsonString(*g, "id"));
      if (!validId(group)) group.clear();
      else if (!seen.insert("g:" + group).second) return;  // this album is already in the list
    }
    CoverCandidate c;
    c.releaseId = id;
    c.title = jsonString(release, "title");
    c.artist = creditText(release);
    if (c.artist.empty() && recording) c.artist = creditText(*recording);
    c.date = jsonString(release, "date");
    c.country = jsonString(release, "country");
    const std::string base = group.empty() ? "https://coverartarchive.org/release/" + id
                                           : "https://coverartarchive.org/release-group/" + group;
    c.thumbUrl = base + "/front-250";
    c.imageUrl = base + "/front-500";
    c.fullUrl = base + "/front";
    out.push_back(std::move(c));
  };
  if (const auto it = j.find("releases"); it != j.end() && it->is_array())
    for (const auto& release : *it) add(release, nullptr);
  if (const auto it = j.find("recordings"); it != j.end() && it->is_array())
    for (const auto& recording : *it) {
      if (!recording.is_object()) continue;
      if (const auto rel = recording.find("releases"); rel != recording.end() && rel->is_array())
        for (const auto& release : *rel) add(release, &recording);
    }
  return out;
}

bool isCoverHost(const std::string& url) {
  const std::string prefix = "https://";
  if (url.size() <= prefix.size() || lower(url.substr(0, prefix.size())) != prefix) return false;
  std::string rest = url.substr(prefix.size());
  const std::size_t end = rest.find_first_of("/?#");
  std::string host = lower(rest.substr(0, end));
  if (host.find('@') != std::string::npos) return false;  // no user info
  const std::size_t colon = host.find(':');
  if (colon != std::string::npos) {
    if (host.substr(colon + 1) != "443") return false;
    host = host.substr(0, colon);
  }
  if (host.empty()) return false;
  auto endsWith = [&](const std::string& suffix) {
    return host.size() >= suffix.size() && host.compare(host.size() - suffix.size(), suffix.size(), suffix) == 0;
  };
  // mzstatic.com: the artwork host of the iTunes search (the online tag fix brings the cover along with the tags).
  return host == "coverartarchive.org" || host == "archive.org" || endsWith(".archive.org") || endsWith(".mzstatic.com");
}

}  // namespace rancha
