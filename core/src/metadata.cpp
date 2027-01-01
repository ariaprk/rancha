#include "rancha/metadata.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <set>

namespace rancha::metadata {
namespace {

using nlohmann::json;

constexpr const char* kAniListUrl = "https://graphql.anilist.co";
constexpr const char* kKitsuApi = "https://kitsu.io/api/edge";
constexpr const char* kSteamApi = "https://store.steampowered.com/api";
constexpr const char* kTvMazeApi = "https://api.tvmaze.com";
constexpr const char* kTmdbApi = "https://api.themoviedb.org/3";
constexpr const char* kSteamGridDbApi = "https://www.steamgriddb.com/api/v2";
constexpr std::size_t kMaxCandidates = 20;
constexpr std::size_t kMaxArtwork = 30;

// ---------------------------------------------------------------- reading JSON answers loosely

const json* field(const json& object, const char* key) {
  if (!object.is_object()) return nullptr;
  const auto it = object.find(key);
  return it == object.end() ? nullptr : &*it;
}
const json& objectAt(const json* value) {
  static const json empty = json::object();
  return value && value->is_object() ? *value : empty;
}
const json& listAt(const json* value) {
  static const json empty = json::array();
  return value && value->is_array() ? *value : empty;
}
bool isNumber(const json* value) { return value && value->is_number(); }

std::string trim(std::string_view text) {
  std::size_t start = 0;
  while (start < text.size() && std::isspace(static_cast<unsigned char>(text[start]))) ++start;
  std::size_t end = text.size();
  while (end > start && std::isspace(static_cast<unsigned char>(text[end - 1]))) --end;
  return std::string(text.substr(start, end - start));
}

std::optional<std::string> text(const json* value) {
  if (!value || !value->is_string()) return std::nullopt;
  const auto& s = value->get_ref<const std::string&>();
  if (trim(s).empty()) return std::nullopt;
  return s;
}

int num(const json* value) {
  if (!isNumber(value)) return 0;
  const double d = value->get<double>();
  if (!std::isfinite(d)) return 0;
  if (d >= static_cast<double>(std::numeric_limits<int>::max())) return std::numeric_limits<int>::max();
  if (d <= static_cast<double>(std::numeric_limits<int>::min())) return std::numeric_limits<int>::min();
  return static_cast<int>(d);
}

std::string idText(const json& value) {
  if (value.is_number_integer()) return value.dump();
  const double d = value.get<double>();
  if (std::isfinite(d) && std::floor(d) == d && std::abs(d) < 1e21) {
    char buffer[32];
    std::snprintf(buffer, sizeof buffer, "%.0f", d);
    return buffer;
  }
  return value.dump();
}

std::optional<int> yearOf(const json* value) {
  if (!value || !value->is_string()) return std::nullopt;
  const auto& s = value->get_ref<const std::string&>();
  if (s.size() < 4) return std::nullopt;
  int year = 0;
  for (std::size_t i = 0; i < 4; ++i) {
    if (s[i] < '0' || s[i] > '9') return std::nullopt;
    year = year * 10 + (s[i] - '0');
  }
  return year;
}

std::optional<int> utcYear(double seconds) {
  const double ms = seconds * 1000;
  if (!std::isfinite(ms) || std::abs(ms) > 8.64e15) return std::nullopt;
  const auto days = static_cast<long long>(std::floor(ms / 86400000.0));
  const long long z = days + 719468;
  const long long era = (z >= 0 ? z : z - 146096) / 146097;
  const long long doe = z - era * 146097;
  const long long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const long long doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const long long mp = (5 * doy + 2) / 153;
  const long long month = mp < 10 ? mp + 3 : mp - 9;
  return static_cast<int>(yoe + era * 400 + (month <= 2 ? 1 : 0));
}

bool allDigits(std::string_view s) {
  if (s.empty()) return false;
  for (char c : s)
    if (c < '0' || c > '9') return false;
  return true;
}

std::optional<long long> smallNumber(std::string_view id) {
  if (!allDigits(id) || id.size() > 15) return std::nullopt;
  long long value = 0;
  for (char c : id) value = value * 10 + (c - '0');
  return value;
}

// ---------------------------------------------------------------- text helpers

void appendUtf8(std::string& out, char32_t cp) {
  if (cp <= 0x7F) {
    out += static_cast<char>(cp);
  } else if (cp <= 0x7FF) {
    out += static_cast<char>(0xC0 | (cp >> 6));
    out += static_cast<char>(0x80 | (cp & 0x3F));
  } else if (cp <= 0xFFFF) {
    out += static_cast<char>(0xE0 | (cp >> 12));
    out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
    out += static_cast<char>(0x80 | (cp & 0x3F));
  } else if (cp <= 0x10FFFF) {
    out += static_cast<char>(0xF0 | (cp >> 18));
    out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
    out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
    out += static_cast<char>(0x80 | (cp & 0x3F));
  }
}

std::string decodeEntities(std::string_view input) {
  struct Named {
    const char* name;
    char32_t value;
  };
  static constexpr Named kNamed[] = {{"amp", '&'},   {"lt", '<'},    {"gt", '>'},    {"quot", '"'},
                                     {"apos", '\''}, {"nbsp", ' '},  {"ndash", 0x2013}, {"mdash", 0x2014},
                                     {"hellip", 0x2026}, {"rsquo", 0x2019}, {"lsquo", 0x2018}, {"ldquo", 0x201C},
                                     {"rdquo", 0x201D}};
  std::string out;
  out.reserve(input.size());
  for (std::size_t i = 0; i < input.size();) {
    if (input[i] != '&') {
      out += input[i++];
      continue;
    }
    const std::size_t semi = input.find(';', i + 1);
    if (semi == std::string_view::npos || semi - i > 12) {
      out += input[i++];
      continue;
    }
    const std::string_view entity = input.substr(i + 1, semi - i - 1);
    bool handled = false;
    if (!entity.empty() && entity[0] == '#') {
      char32_t cp = 0;
      bool ok = false;
      if (entity.size() > 2 && (entity[1] == 'x' || entity[1] == 'X')) {
        ok = true;
        for (std::size_t k = 2; k < entity.size(); ++k) {
          const char c = entity[k];
          int digit = -1;
          if (c >= '0' && c <= '9') digit = c - '0';
          else if (c >= 'a' && c <= 'f') digit = c - 'a' + 10;
          else if (c >= 'A' && c <= 'F') digit = c - 'A' + 10;
          if (digit < 0 || cp > 0x10FFFF) { ok = false; break; }
          cp = cp * 16 + static_cast<char32_t>(digit);
        }
      } else if (entity.size() > 1) {
        ok = true;
        for (std::size_t k = 1; k < entity.size(); ++k) {
          if (entity[k] < '0' || entity[k] > '9' || cp > 0x10FFFF) { ok = false; break; }
          cp = cp * 10 + static_cast<char32_t>(entity[k] - '0');
        }
      }
      if (ok && cp > 0 && cp <= 0x10FFFF) {
        appendUtf8(out, cp == 0x00A0 ? U' ' : cp);
        handled = true;
      }
    } else {
      for (const Named& named : kNamed) {
        if (entity == named.name) {
          appendUtf8(out, named.value);
          handled = true;
          break;
        }
      }
    }
    if (handled) i = semi + 1;
    else out += input[i++];
  }
  return out;
}

bool isBlockTag(std::string_view lower) {
  static const std::string_view kBlocks[] = {"br", "p",  "div", "li", "ul", "ol", "h1", "h2",
                                             "h3", "h4", "h5", "h6", "tr", "blockquote", "pre", "section"};
  for (const std::string_view tag : kBlocks)
    if (lower == tag) return true;
  return false;
}

}  // namespace

std::string htmlToText(std::string_view html) {
  std::string withBreaks;
  withBreaks.reserve(html.size());
  bool skipping = false;
  std::string skipTag;
  for (std::size_t i = 0; i < html.size();) {
    if (html[i] != '<') {
      if (!skipping) withBreaks += html[i];
      ++i;
      continue;
    }
    const std::size_t end = html.find('>', i + 1);
    if (end == std::string_view::npos) break;
    std::string tag(html.substr(i + 1, end - i - 1));
    bool closing = false;
    if (!tag.empty() && tag[0] == '/') {
      closing = true;
      tag.erase(0, 1);
    }
    std::size_t nameEnd = 0;
    while (nameEnd < tag.size() && (std::isalnum(static_cast<unsigned char>(tag[nameEnd])) || tag[nameEnd] == '-'))
      ++nameEnd;
    std::string lower(tag.substr(0, nameEnd));
    for (char& c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (!closing && (lower == "script" || lower == "style")) {
      skipping = true;
      skipTag = lower;
    } else if (closing && skipping && lower == skipTag) {
      skipping = false;
    } else if (!skipping && isBlockTag(lower)) {
      if (withBreaks.empty() || withBreaks.back() != '\n') withBreaks += '\n';
    }
    i = end + 1;
  }
  std::string decoded = decodeEntities(withBreaks);

  std::string out;
  out.reserve(decoded.size());
  bool lastWasSpace = true;
  int newlines = 0;
  for (char ch : decoded) {
    const unsigned char c = static_cast<unsigned char>(ch);
    if (c == '\r') continue;
    if (c == '\n') {
      while (!out.empty() && out.back() == ' ') out.pop_back();
      if (!out.empty() && newlines < 2) {
        out += '\n';
        ++newlines;
      }
      lastWasSpace = true;
      continue;
    }
    if (c == ' ' || c == '\t') {
      if (!lastWasSpace) out += ' ';
      lastWasSpace = true;
      continue;
    }
    out += ch;
    lastWasSpace = false;
    newlines = 0;
  }
  while (!out.empty() && (out.back() == ' ' || out.back() == '\n')) out.pop_back();
  return out;
}

namespace {

std::string encodeQuery(std::string_view text) { return online::encodeUriComponent(text); }

std::string needKey(Source source, std::string_view raw) {
  const std::string key = trim(raw);
  if (key.empty()) throw OnlineError(std::string("Enter your ") + sourceName(source) + " API key in Settings first.");
  return key;
}

Request steamGridDbRequest(const std::string& path, std::string_view rawKey) {
  const std::string key = needKey(Source::SteamGridDb, rawKey);
  Request request;
  request.url = std::string(kSteamGridDbApi) + path;
  request.headers.emplace_back("Authorization", "Bearer " + key);
  return request;
}

Request tmdbRequest(const std::string& path, std::string_view rawKey) {
  const std::string key = needKey(Source::Tmdb, rawKey);
  Request request;
  request.url = std::string(kTmdbApi) + path;
  if (key.size() > 60) {
    request.headers.emplace_back("Authorization", "Bearer " + key);
  } else {
    request.url += path.find('?') != std::string::npos ? "&" : "?";
    request.url += "api_key=" + encodeQuery(key);
  }
  return request;
}

Request aniListRequest(const char* query, json variables) {
  Request request;
  request.method = "POST";
  request.url = kAniListUrl;
  request.headers.emplace_back("Content-Type", "application/json");
  request.headers.emplace_back("Accept", "application/json");
  const json body = {{"query", query}, {"variables", std::move(variables)}};
  request.body = body.dump(-1, ' ', false, json::error_handler_t::replace);
  return request;
}

const std::vector<std::string>& imageHosts(Source source) {
  static const std::vector<std::string> aniList{"anilist.co"};
  static const std::vector<std::string> kitsu{"kitsu.app"};
  static const std::vector<std::string> steam{"steamstatic.com", "akamaihd.net"};
  static const std::vector<std::string> tvMaze{"tvmaze.com"};
  static const std::vector<std::string> tmdb{"image.tmdb.org"};
  static const std::vector<std::string> steamGridDb{"steamgriddb.com"};
  switch (source) {
    case Source::AniList: return aniList;
    case Source::Kitsu: return kitsu;
    case Source::Steam: return steam;
    case Source::TvMaze: return tvMaze;
    case Source::Tmdb: return tmdb;
    case Source::SteamGridDb: return steamGridDb;
  }
  return aniList;
}

std::string safeHost(const std::string& url, Source source) {
  return downloadAllowed(source, url) ? url : std::string();
}

std::string cleanDescription(std::string_view raw) {
  std::string text = htmlToText(raw);
  // Keep the stored description within the item editor's limit, never cutting a UTF-8 sequence in half.
  constexpr std::size_t kMaxBytes = 4600;
  if (text.size() > kMaxBytes) {
    std::size_t cut = kMaxBytes;
    while (cut > 0 && (static_cast<unsigned char>(text[cut]) & 0xC0) == 0x80) --cut;
    text.resize(cut);
    text += "…";
  }
  return text;
}

void addTags(Details& details, const std::vector<std::string>& tags) {
  std::set<std::string> seen;
  for (const std::string& raw : tags) {
    const std::string tag = trim(raw);
    if (tag.empty()) continue;
    const std::string key = [&] {
      std::string lower = tag;
      for (char& c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
      return lower;
    }();
    if (!seen.insert(key).second) continue;
    details.tags.push_back(tag);
    if (details.tags.size() == 15) break;
  }
}

void addArtwork(std::vector<Artwork>& list, Artwork art, Source source) {
  if (list.size() >= kMaxArtwork) return;
  if (art.url.empty() || !downloadAllowed(source, art.url)) return;
  if (art.thumb.empty() || !downloadAllowed(source, art.thumb)) art.thumb = art.url;
  for (const Artwork& existing : list)
    if (existing.url == art.url) return;
  list.push_back(std::move(art));
}

std::string joinInfo(const std::vector<std::string>& parts) {
  std::string out;
  for (const std::string& part : parts) {
    if (part.empty()) continue;
    if (!out.empty()) out += " · ";
    out += part;
  }
  return out;
}

// ---------------------------------------------------------------- answers: search

std::vector<Candidate> searchAniList(const json& body) {
  std::vector<Candidate> found;
  const json& page = objectAt(field(objectAt(field(body, "data")), "Page"));
  for (const auto& row : listAt(field(page, "media"))) {
    const json* id = field(row, "id");
    if (!isNumber(id)) continue;
    const json& title = objectAt(field(row, "title"));
    auto name = text(field(title, "english"));
    if (!name) name = text(field(title, "romaji"));
    if (!name) continue;
    const json* season = field(row, "seasonYear");
    const json* type = field(row, "type");
    const bool manga = type && type->is_string() && type->get<std::string>() == "MANGA";
    std::string thumb;
    if (const auto picture = text(field(objectAt(field(row, "coverImage")), "medium")))
      thumb = safeHost(*picture, Source::AniList);
    found.push_back({Source::AniList, idText(*id), *name,
                     isNumber(season) ? std::optional<int>(num(season)) : std::nullopt,
                     manga ? "Manga" : "Anime", thumb});
    if (found.size() == kMaxCandidates) break;
  }
  return found;
}

std::vector<Candidate> searchKitsu(const json& body) {
  std::vector<Candidate> found;
  for (const auto& row : listAt(field(body, "data"))) {
    const auto id = text(field(row, "id"));
    if (!id) continue;
    const json& attrs = objectAt(field(row, "attributes"));
    auto name = text(field(attrs, "canonicalTitle"));
    if (!name) {
      const json& titles = objectAt(field(attrs, "titles"));
      name = text(field(titles, "en"));
      if (!name) name = text(field(titles, "en_jp"));
      if (!name) name = text(field(titles, "ja_jp"));
    }
    if (!name) continue;
    std::string thumb;
    const json& poster = objectAt(field(attrs, "posterImage"));
    auto picture = text(field(poster, "medium"));
    if (!picture) picture = text(field(poster, "small"));
    if (!picture) picture = text(field(poster, "tiny"));
    if (picture) thumb = safeHost(*picture, Source::Kitsu);
    found.push_back({Source::Kitsu, *id, *name, yearOf(field(attrs, "startDate")), "Anime", thumb});
    if (found.size() == kMaxCandidates) break;
  }
  return found;
}

std::vector<Candidate> searchSteam(const json& body) {
  std::vector<Candidate> found;
  for (const auto& row : listAt(field(body, "items"))) {
    const json* id = field(row, "id");
    if (!isNumber(id)) continue;
    const auto name = text(field(row, "name"));
    if (!name) continue;
    std::string thumb;
    if (const auto picture = text(field(row, "tiny_image"))) thumb = safeHost(*picture, Source::Steam);
    found.push_back({Source::Steam, idText(*id), *name, std::nullopt, "Game", thumb});
    if (found.size() == kMaxCandidates) break;
  }
  return found;
}

std::vector<Candidate> searchTvMaze(const json& body) {
  std::vector<Candidate> found;
  for (const auto& entry : listAt(&body)) {
    const json& show = objectAt(field(entry, "show"));
    const json* id = field(show, "id");
    if (!isNumber(id)) continue;
    const auto name = text(field(show, "name"));
    if (!name) continue;
    std::string thumb;
    if (const auto picture = text(field(objectAt(field(show, "image")), "medium")))
      thumb = safeHost(*picture, Source::TvMaze);
    found.push_back({Source::TvMaze, idText(*id), *name, yearOf(field(show, "premiered")), "Series", thumb});
    if (found.size() == kMaxCandidates) break;
  }
  return found;
}

std::vector<Candidate> searchTmdb(const json& body) {
  std::vector<Candidate> found;
  for (const auto& row : listAt(field(body, "results"))) {
    const json* type = field(row, "media_type");
    const json* id = field(row, "id");
    if (!type || !type->is_string() || !isNumber(id)) continue;
    const std::string media = type->get<std::string>();
    if (media != "movie" && media != "tv") continue;
    auto name = text(field(row, "title"));
    if (!name) name = text(field(row, "name"));
    if (!name) continue;
    auto year = yearOf(field(row, "release_date"));
    if (!year) year = yearOf(field(row, "first_air_date"));
    std::string thumb;
    if (const auto poster = text(field(row, "poster_path")); poster && poster->front() == '/')
      thumb = safeHost("https://image.tmdb.org/t/p/w185" + *poster, Source::Tmdb);
    found.push_back({Source::Tmdb, media + ":" + idText(*id), *name, year, media == "movie" ? "Movie" : "Series", thumb});
    if (found.size() == kMaxCandidates) break;
  }
  return found;
}

std::vector<Candidate> searchSteamGridDb(const json& body) {
  std::vector<Candidate> found;
  for (const auto& row : listAt(field(body, "data"))) {
    const json* id = field(row, "id");
    const json* name = field(row, "name");
    if (!isNumber(id) || !name || !name->is_string()) continue;
    std::optional<int> year;
    const json* stamp = field(row, "release_date");
    if (isNumber(stamp) && stamp->get<double>() > 0) year = utcYear(stamp->get<double>());
    found.push_back({Source::SteamGridDb, idText(*id), name->get<std::string>(), year, "Game", ""});
    if (found.size() == kMaxCandidates) break;
  }
  return found;
}

// ---------------------------------------------------------------- answers: details

Details detailsAniList(const json& body) {
  Details details;
  const json& data = objectAt(field(body, "data"));
  const json& media = objectAt(field(data, "Media"));
  const json& title = objectAt(field(media, "title"));
  auto name = text(field(title, "english"));
  if (!name) name = text(field(title, "romaji"));
  if (name) details.title = *name;
  if (const auto description = text(field(media, "description"))) details.description = cleanDescription(*description);
  std::vector<std::string> tags;
  for (const auto& genre : listAt(field(media, "genres")))
    if (genre.is_string()) tags.push_back(genre.get<std::string>());
  addTags(details, tags);

  std::vector<std::string> info;
  const json* season = field(media, "seasonYear");
  if (isNumber(season) && num(season) > 0) info.push_back(std::to_string(num(season)));
  if (const auto format = text(field(media, "format"))) info.push_back(*format);
  const json* episodes = field(media, "episodes");
  if (isNumber(episodes) && num(episodes) > 0) info.push_back(std::to_string(num(episodes)) + " episodes");
  details.info = joinInfo(info);

  const json& cover = objectAt(field(media, "coverImage"));
  auto full = text(field(cover, "extraLarge"));
  if (!full) full = text(field(cover, "large"));
  if (!full) full = text(field(cover, "medium"));
  if (full) {
    const std::string thumb = text(field(cover, "large")).value_or(*full);
    addArtwork(details.covers, {"cover", thumb, *full, 0, 0, ""}, Source::AniList);
  }
  if (const auto banner = text(field(media, "bannerImage")))
    addArtwork(details.wallpapers, {"banner", *banner, *banner, 0, 0, "banner"}, Source::AniList);
  return details;
}

Details detailsKitsu(const std::vector<nlohmann::json>& answers) {
  Details details;
  const json& root = answers.empty() ? json() : answers[0];
  const json& attrs = objectAt(field(objectAt(field(root, "data")), "attributes"));
  auto name = text(field(attrs, "canonicalTitle"));
  if (!name) {
    const json& titles = objectAt(field(attrs, "titles"));
    name = text(field(titles, "en"));
    if (!name) name = text(field(titles, "en_jp"));
    if (!name) name = text(field(titles, "ja_jp"));
  }
  if (name) details.title = *name;
  auto description = text(field(attrs, "synopsis"));
  if (!description) description = text(field(attrs, "description"));
  if (description) details.description = cleanDescription(*description);

  std::vector<std::string> tags;
  if (answers.size() > 1)
    for (const auto& row : listAt(field(answers[1], "data")))
      if (const auto tag = text(field(objectAt(field(row, "attributes")), "name"))) tags.push_back(*tag);
  addTags(details, tags);

  std::vector<std::string> info;
  if (const auto year = yearOf(field(attrs, "startDate"))) info.push_back(std::to_string(*year));
  if (const auto subtype = text(field(attrs, "subtype"))) info.push_back(*subtype);
  const json* episodes = field(attrs, "episodeCount");
  if (isNumber(episodes) && num(episodes) > 0) info.push_back(std::to_string(num(episodes)) + " episodes");
  details.info = joinInfo(info);

  const json& poster = objectAt(field(attrs, "posterImage"));
  auto full = text(field(poster, "large"));
  if (!full) full = text(field(poster, "medium"));
  if (!full) full = text(field(poster, "small"));
  if (full) {
    auto thumb = text(field(poster, "medium"));
    if (!thumb) thumb = text(field(poster, "small"));
    if (!thumb) thumb = text(field(poster, "tiny"));
    addArtwork(details.covers, {"cover", thumb.value_or(*full), *full, 0, 0, ""}, Source::Kitsu);
  }
  const json& cover = objectAt(field(attrs, "coverImage"));
  if (const auto banner = text(field(cover, "large")); banner) {
    const std::string thumb = text(field(cover, "small")).value_or(*banner);
    addArtwork(details.wallpapers, {"banner", thumb, *banner, 0, 0, "banner"}, Source::Kitsu);
  }
  return details;
}

Details detailsSteam(std::string_view id, const json& body) {
  Details details;
  const std::string key(id);
  const json* entry = field(body, key.c_str());
  if (!entry && body.is_object() && !body.empty()) entry = &body.begin().value();
  const json& root = objectAt(entry);
  const json* ok = field(root, "success");
  if (!ok || !ok->is_boolean() || !ok->get<bool>()) return details;
  const json& data = objectAt(field(root, "data"));
  if (const auto name = text(field(data, "name"))) details.title = *name;
  std::string description;
  if (const auto shortText = text(field(data, "short_description"))) description = cleanDescription(*shortText);
  if (description.empty()) {
    if (const auto longText = text(field(data, "about_the_game"))) description = cleanDescription(*longText);
    else if (const auto detailed = text(field(data, "detailed_description"))) description = cleanDescription(*detailed);
  }
  details.description = description;

  std::vector<std::string> tags;
  for (const auto& genre : listAt(field(data, "genres")))
    if (const auto label = text(field(genre, "description"))) tags.push_back(*label);
  addTags(details, tags);

  std::vector<std::string> info;
  if (const auto date = text(field(objectAt(field(data, "release_date")), "date"))) info.push_back(*date);
  for (const auto& dev : listAt(field(data, "developers")))
    if (dev.is_string() && !trim(dev.get<std::string>()).empty()) {
      info.push_back(dev.get<std::string>());
      break;
    }
  details.info = joinInfo(info);

  if (allDigits(id)) {
    const std::string base =
        "https://shared.akamai.steamstatic.com/store_item_assets/steam/apps/" + std::string(id) + "/";
    addArtwork(details.covers, {"library", base + "library_600x900.jpg", base + "library_600x900.jpg", 600, 900, ""},
               Source::Steam);
  }

  std::string headerUrl;
  if (const auto header = text(field(data, "header_image"))) headerUrl = *header;
  if (allDigits(id)) {
    std::string hero = "https://shared.akamai.steamstatic.com/store_item_assets/steam/apps/" + std::string(id) +
                       "/library_hero.jpg";
    addArtwork(details.wallpapers, {"hero", headerUrl.empty() ? hero : headerUrl, hero, 3840, 1240, "hero"},
               Source::Steam);
  }
  if (!headerUrl.empty())
    addArtwork(details.wallpapers, {"header", headerUrl, headerUrl, 460, 215, "header"}, Source::Steam);
  int shotIndex = 0;
  for (const auto& shot : listAt(field(data, "screenshots"))) {
    const auto full = text(field(shot, "path_full"));
    if (!full) continue;
    const std::string thumb = text(field(shot, "path_thumbnail")).value_or(*full);
    addArtwork(details.wallpapers,
               {"shot-" + std::to_string(shotIndex++), thumb, *full, 1920, 1080, "screenshot"}, Source::Steam);
  }
  return details;
}

Details detailsTvMaze(const std::vector<json>& answers) {
  Details details;
  const json& show = answers.empty() ? json() : answers[0];
  const json& images = answers.size() > 1 ? answers[1] : json();
  if (const auto name = text(field(show, "name"))) details.title = *name;
  if (const auto summary = text(field(show, "summary"))) details.description = cleanDescription(*summary);
  std::vector<std::string> tags;
  for (const auto& genre : listAt(field(show, "genres")))
    if (genre.is_string()) tags.push_back(genre.get<std::string>());
  addTags(details, tags);

  std::vector<std::string> info;
  const auto premiered = text(field(show, "premiered"));
  if (premiered) {
    if (const auto year = yearOf(field(show, "premiered"))) info.push_back(std::to_string(*year));
  }
  if (const auto status = text(field(show, "status"))) info.push_back(*status);
  details.info = joinInfo(info);

  if (const auto url = text(field(objectAt(field(show, "image")), "original"))) {
    const std::string thumb = text(field(objectAt(field(show, "image")), "medium")).value_or(*url);
    addArtwork(details.covers, {"show", thumb, *url, 0, 0, "poster"}, Source::TvMaze);
  }
  for (const auto& row : listAt(&images)) {
    const auto type = text(field(row, "type"));
    const json* id = field(row, "id");
    if (!type || !isNumber(id)) continue;
    const json& resolutions = objectAt(field(row, "resolutions"));
    const json& original = objectAt(field(resolutions, "original"));
    const auto url = text(field(original, "url"));
    if (!url) continue;
    const std::string thumb = text(field(objectAt(field(resolutions, "medium")), "url")).value_or(*url);
    const std::string artId = idText(*id);
    const int width = num(field(original, "width"));
    const int height = num(field(original, "height"));
    if (*type == "poster") {
      addArtwork(details.covers, {artId, thumb, *url, width, height, *type}, Source::TvMaze);
    } else if (*type == "background" || *type == "banner") {
      addArtwork(details.wallpapers, {artId, thumb, *url, width, height, *type}, Source::TvMaze);
    }
  }
  return details;
}

Details detailsTmdb(const json& body) {
  Details details;
  if (const auto title = text(field(body, "title"))) details.title = *title;
  else if (const auto name = text(field(body, "name"))) details.title = *name;
  if (const auto overview = text(field(body, "overview"))) details.description = cleanDescription(*overview);
  std::vector<std::string> tags;
  for (const auto& genre : listAt(field(body, "genres")))
    if (const auto label = text(field(genre, "name"))) tags.push_back(*label);
  addTags(details, tags);

  std::vector<std::string> info;
  if (const auto date = text(field(body, "release_date")); date && date->size() >= 4) info.push_back(date->substr(0, 4));
  else if (const auto date = text(field(body, "first_air_date")); date && date->size() >= 4) info.push_back(date->substr(0, 4));
  details.info = joinInfo(info);

  const json* images = field(body, "images");
  int posterIndex = 0;
  for (const auto& row : listAt(field(objectAt(images), "posters"))) {
    const auto path = text(field(row, "file_path"));
    if (!path || path->front() != '/') continue;
    addArtwork(details.covers,
               {"poster-" + std::to_string(posterIndex++), "https://image.tmdb.org/t/p/w185" + *path,
                "https://image.tmdb.org/t/p/w780" + *path, num(field(row, "width")), num(field(row, "height")),
                text(field(row, "iso_639_1")).value_or("")},
               Source::Tmdb);
  }
  if (const auto poster = text(field(body, "poster_path")); poster && poster->front() == '/') {
    addArtwork(details.covers,
               {"poster-own", "https://image.tmdb.org/t/p/w185" + *poster, "https://image.tmdb.org/t/p/w780" + *poster, 0,
                0, ""},
               Source::Tmdb);
  }
  int backdropIndex = 0;
  for (const auto& row : listAt(field(objectAt(images), "backdrops"))) {
    const auto path = text(field(row, "file_path"));
    if (!path || path->front() != '/') continue;
    addArtwork(details.wallpapers,
               {"backdrop-" + std::to_string(backdropIndex++), "https://image.tmdb.org/t/p/w500" + *path,
                "https://image.tmdb.org/t/p/w1280" + *path, num(field(row, "width")), num(field(row, "height")),
                text(field(row, "iso_639_1")).value_or("")},
               Source::Tmdb);
  }
  if (const auto backdrop = text(field(body, "backdrop_path")); backdrop && backdrop->front() == '/') {
    addArtwork(details.wallpapers,
               {"backdrop-own", "https://image.tmdb.org/t/p/w500" + *backdrop, "https://image.tmdb.org/t/p/w1280" + *backdrop,
                0, 0, ""},
               Source::Tmdb);
  }
  return details;
}

Details detailsSteamGridDb(const std::vector<json>& answers) {
  Details details;
  const json& grids = answers.empty() ? json() : answers[0];
  const json& heroes = answers.size() > 1 ? answers[1] : json();
  for (const auto& row : listAt(field(grids, "data"))) {
    const json* id = field(row, "id");
    const auto url = text(field(row, "url"));
    if (!isNumber(id) || !url) continue;
    const std::string thumb = text(field(row, "thumb")).value_or(*url);
    addArtwork(details.covers,
               {idText(*id), thumb, *url, num(field(row, "width")), num(field(row, "height")),
                text(field(row, "style")).value_or("")},
               Source::SteamGridDb);
  }
  for (const auto& row : listAt(field(heroes, "data"))) {
    const json* id = field(row, "id");
    const auto url = text(field(row, "url"));
    if (!isNumber(id) || !url) continue;
    const std::string thumb = text(field(row, "thumb")).value_or(*url);
    addArtwork(details.wallpapers,
               {idText(*id), thumb, *url, num(field(row, "width")), num(field(row, "height")),
                text(field(row, "style")).value_or("")},
               Source::SteamGridDb);
  }
  return details;
}

}  // namespace

// ---------------------------------------------------------------- names

std::optional<Source> sourceFromId(std::string_view id) {
  if (id == "anilist") return Source::AniList;
  if (id == "kitsu") return Source::Kitsu;
  if (id == "steam") return Source::Steam;
  if (id == "tvmaze") return Source::TvMaze;
  if (id == "tmdb") return Source::Tmdb;
  if (id == "steamgriddb") return Source::SteamGridDb;
  return std::nullopt;
}

const char* sourceId(Source source) {
  switch (source) {
    case Source::AniList: return "anilist";
    case Source::Kitsu: return "kitsu";
    case Source::Steam: return "steam";
    case Source::TvMaze: return "tvmaze";
    case Source::Tmdb: return "tmdb";
    case Source::SteamGridDb: return "steamgriddb";
  }
  return "anilist";
}

const char* sourceName(Source source) {
  switch (source) {
    case Source::AniList: return "AniList";
    case Source::Kitsu: return "Kitsu";
    case Source::Steam: return "Steam";
    case Source::TvMaze: return "TVmaze";
    case Source::Tmdb: return "TMDB";
    case Source::SteamGridDb: return "SteamGridDB";
  }
  return "AniList";
}

bool sourceNeedsKey(Source source) { return source == Source::Tmdb || source == Source::SteamGridDb; }

std::vector<Source> sourcesForKind(std::string_view itemKind) {
  if (itemKind == "launchable") return {Source::Steam, Source::SteamGridDb};
  if (itemKind == "video") return {Source::AniList, Source::Kitsu, Source::TvMaze, Source::Tmdb};
  if (itemKind == "readable") return {Source::AniList};
  return {};
}

// ---------------------------------------------------------------- requests

Request searchRequest(Source source, std::string_view term, std::string_view key, std::string_view itemKind) {
  const std::string q = encodeQuery(term);
  switch (source) {
    case Source::AniList: {
      // A video folder must never get a manga cover: AniList returns both anime and manga unless the type is
      // given, and a manga entry with the same name can rank first. Books/comics ask for manga instead.
      std::string typeFilter;
      if (itemKind == "video") typeFilter = ", type: ANIME";
      else if (itemKind == "readable") typeFilter = ", type: MANGA";
      return aniListRequest(
          ("query ($q: String) { Page(perPage: 20) { media(search: $q, sort: SEARCH_MATCH" + typeFilter +
           ") { id type format seasonYear title { romaji english } coverImage { medium } } } }")
              .c_str(),
          json{{"q", std::string(term)}});
    }
    case Source::Kitsu: {
      Request request;
      request.url = std::string(kKitsuApi) + "/anime?filter%5Btext%5D=" + q + "&page%5Blimit%5D=20";
      return request;
    }
    case Source::Steam: {
      Request request;
      request.url = std::string(kSteamApi) + "/storesearch/?term=" + q + "&cc=us&l=en";
      return request;
    }
    case Source::TvMaze: {
      Request request;
      request.url = std::string(kTvMazeApi) + "/search/shows?q=" + q;
      return request;
    }
    case Source::Tmdb:
      return tmdbRequest("/search/multi?include_adult=false&query=" + q, key);
    case Source::SteamGridDb:
      return steamGridDbRequest("/search/autocomplete/" + q, key);
  }
  throw OnlineError("Unknown metadata database.");
}

std::vector<Request> detailsRequests(Source source, std::string_view id, std::string_view key) {
  switch (source) {
    case Source::AniList: {
      const auto number = smallNumber(id);
      if (!number) throw OnlineError("Invalid title.");
      return {aniListRequest(
          "query ($id: Int) { Media(id: $id) { id title { romaji english } description(asHtml: false) genres "
          "seasonYear format episodes coverImage { extraLarge large medium } bannerImage } }",
          json{{"id", *number}})};
    }
    case Source::Kitsu: {
      if (!allDigits(id)) throw OnlineError("Invalid title.");
      Request info;
      info.url = std::string(kKitsuApi) + "/anime/" + std::string(id);
      Request genres;
      genres.url = std::string(kKitsuApi) + "/anime/" + std::string(id) + "/genres";
      return {info, genres};
    }
    case Source::Steam: {
      if (!allDigits(id)) throw OnlineError("Invalid game.");
      Request request;
      request.url = std::string(kSteamApi) + "/appdetails?appids=" + std::string(id) + "&l=en&cc=us";
      return {request};
    }
    case Source::TvMaze: {
      if (!allDigits(id)) throw OnlineError("Invalid title.");
      Request show;
      show.url = std::string(kTvMazeApi) + "/shows/" + std::string(id);
      Request images;
      images.url = std::string(kTvMazeApi) + "/shows/" + std::string(id) + "/images";
      return {show, images};
    }
    case Source::Tmdb: {
      const auto colon = id.find(':');
      const std::string_view type = id.substr(0, colon == std::string_view::npos ? 0 : colon);
      const std::string_view number = colon == std::string_view::npos ? std::string_view() : id.substr(colon + 1);
      if ((type != "movie" && type != "tv") || !allDigits(number)) throw OnlineError("Invalid title.");
      return {tmdbRequest("/" + std::string(type) + "/" + std::string(number) +
                              "?append_to_response=images&include_image_language=en,null&language=en-US",
                          key)};
    }
    case Source::SteamGridDb: {
      const auto gameId = smallNumber(id);
      if (!gameId || *gameId <= 0) throw OnlineError("Invalid game.");
      const std::string number = std::to_string(*gameId);
      return {steamGridDbRequest("/grids/game/" + number + "?dimensions=600x900,342x482,660x930&types=static", key),
              steamGridDbRequest("/heroes/game/" + number + "?types=static", key)};
    }
  }
  throw OnlineError("Unknown metadata database.");
}

// ---------------------------------------------------------------- parsers

std::vector<Candidate> parseSearch(Source source, const nlohmann::json& body) {
  switch (source) {
    case Source::AniList: return searchAniList(body);
    case Source::Kitsu: return searchKitsu(body);
    case Source::Steam: return searchSteam(body);
    case Source::TvMaze: return searchTvMaze(body);
    case Source::Tmdb: return searchTmdb(body);
    case Source::SteamGridDb: return searchSteamGridDb(body);
  }
  return {};
}

Details parseDetails(Source source, std::string_view id, const std::vector<nlohmann::json>& answers) {
  switch (source) {
    case Source::AniList: return detailsAniList(answers.empty() ? json() : answers[0]);
    case Source::Kitsu: return detailsKitsu(answers);
    case Source::Steam: return detailsSteam(id, answers.empty() ? json() : answers[0]);
    case Source::TvMaze: return detailsTvMaze(answers);
    case Source::Tmdb: return detailsTmdb(answers.empty() ? json() : answers[0]);
    case Source::SteamGridDb: return detailsSteamGridDb(answers);
  }
  return {};
}

// ---------------------------------------------------------------- addresses and errors

bool downloadAllowed(Source source, std::string_view url) { return online::hostAllowed(url, imageHosts(source)); }

std::string statusError(Source source, int status) {
  const std::string who = sourceName(source);
  if (status >= 200 && status < 300) return {};
  if (status == 401 || status == 403) return who + " did not accept the API key. Check it in Settings.";
  if (status == 429) return who + " says: too many requests. Try again in a minute.";
  return who + " answered with an error (" + std::to_string(status) + ").";
}

std::string unreachableError(Source source) {
  return std::string("Could not reach ") + sourceName(source) + ". Check your internet connection.";
}

}  // namespace rancha::metadata
