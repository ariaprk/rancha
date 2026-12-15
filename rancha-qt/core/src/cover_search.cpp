// Song cover search (R11), see rancha/cover_search.h. Written from scratch from the public MusicBrainz and
// Cover Art Archive API descriptions.
#include "rancha/cover_search.h"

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
  std::string r = trimmed(album);
  if (r.empty()) r = trimmed(title);
  if (r.empty()) return {};
  std::string query = "release:\"" + luceneQuote(r) + "\"";
  if (!a.empty()) query += " AND artist:\"" + luceneQuote(a) + "\"";
  return "https://musicbrainz.org/ws/2/release/?fmt=json&limit=12&query=" + urlEncode(query);
}

std::vector<CoverCandidate> parseCoverSearch(const std::string& body) {
  std::vector<CoverCandidate> out;
  const json j = json::parse(body, nullptr, false);
  if (j.is_discarded() || !j.is_object()) return out;
  const auto it = j.find("releases");
  if (it == j.end() || !it->is_array()) return out;
  for (const auto& release : *it) {
    if (!release.is_object()) continue;
    const std::string id = lower(jsonString(release, "id"));
    if (!validId(id)) continue;
    CoverCandidate c;
    c.releaseId = id;
    c.title = jsonString(release, "title");
    c.artist = creditText(release);
    c.date = jsonString(release, "date");
    c.country = jsonString(release, "country");
    const std::string base = "https://coverartarchive.org/release/" + id;
    c.thumbUrl = base + "/front-250";
    c.imageUrl = base + "/front-500";
    c.fullUrl = base + "/front";
    out.push_back(std::move(c));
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
  return host == "coverartarchive.org" || host == "archive.org" || endsWith(".archive.org");
}

}  // namespace rancha
