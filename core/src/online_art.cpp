#include "rancha/online_art.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>

namespace rancha::online {
namespace {

using nlohmann::json;

constexpr const char* kSteamGridDbApi = "https://www.steamgriddb.com/api/v2";
constexpr const char* kTmdbApi = "https://api.themoviedb.org/3";
constexpr const char* kAniListUrl = "https://graphql.anilist.co";
constexpr const char* kTvMazeApi = "https://api.tvmaze.com";
constexpr std::size_t kMaxGames = 20;
constexpr std::size_t kMaxImages = 60;

// ---------------------------------------------------------------- UTF-8 text, like JavaScript strings

struct CodePoint {
  char32_t value;
  std::size_t size;  // bytes
};

// One code point; a broken byte counts as one U+FFFD of one byte.
CodePoint decodeAt(std::string_view text, std::size_t at) {
  const auto first = static_cast<unsigned char>(text[at]);
  if (first < 0x80) return {first, 1};
  std::size_t size = 0;
  if (first >= 0xC0 && first < 0xE0) size = 2;
  else if (first >= 0xE0 && first < 0xF0) size = 3;
  else if (first >= 0xF0 && first < 0xF8) size = 4;
  if (size == 0 || at + size > text.size()) return {0xFFFD, 1};
  char32_t value = first & (size == 2 ? 0x1F : size == 3 ? 0x0F : 0x07);
  for (std::size_t i = 1; i < size; ++i) {
    const auto next = static_cast<unsigned char>(text[at + i]);
    if ((next & 0xC0) != 0x80) return {0xFFFD, 1};
    value = (value << 6) | (next & 0x3F);
  }
  return {value, size};
}

// The characters JavaScript's trim() removes.
bool isJsSpace(char32_t c) {
  return (c >= 0x09 && c <= 0x0D) || c == 0x20 || c == 0xA0 || c == 0x1680 || (c >= 0x2000 && c <= 0x200A) ||
         c == 0x2028 || c == 0x2029 || c == 0x202F || c == 0x205F || c == 0x3000 || c == 0xFEFF;
}

std::string_view trimJs(std::string_view text) {
  std::size_t start = 0;
  while (start < text.size()) {
    const CodePoint cp = decodeAt(text, start);
    if (!isJsSpace(cp.value)) break;
    start += cp.size;
  }
  std::size_t end = start;
  for (std::size_t at = start; at < text.size();) {
    const CodePoint cp = decodeAt(text, at);
    at += cp.size;
    if (!isJsSpace(cp.value)) end = at;
  }
  return text.substr(start, end - start);
}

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

// A string with something in it besides spaces (the text is kept as it is).
std::optional<std::string> text(const json* value) {
  if (!value || !value->is_string()) return std::nullopt;
  const auto& s = value->get_ref<const std::string&>();
  if (trimJs(s).empty()) return std::nullopt;
  return s;
}

// A finite number as a whole number, else 0.
int num(const json* value) {
  if (!isNumber(value)) return 0;
  const double d = value->get<double>();
  if (!std::isfinite(d)) return 0;
  if (d >= static_cast<double>(std::numeric_limits<int>::max())) return std::numeric_limits<int>::max();
  if (d <= static_cast<double>(std::numeric_limits<int>::min())) return std::numeric_limits<int>::min();
  return static_cast<int>(d);
}

// JavaScript's String(number) for the ids databases send (whole numbers in practice).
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

// "2017-12-01" -> 2017 (four digits at the start).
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

// The UTC year of a Unix time in seconds, like new Date(seconds * 1000).getUTCFullYear().
std::optional<int> utcYear(double seconds) {
  const double ms = seconds * 1000;
  if (!std::isfinite(ms) || std::abs(ms) > 8.64e15) return std::nullopt;  // outside a JavaScript Date
  const auto days = static_cast<long long>(std::floor(ms / 86400000.0));
  // Howard Hinnant's civil_from_days.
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

// A whole number id of at most 15 digits (exact in a double, as JavaScript reads it). None when it is not one.
std::optional<long long> smallNumber(std::string_view id) {
  if (!allDigits(id) || id.size() > 15) return std::nullopt;
  long long value = 0;
  for (char c : id) value = value * 10 + (c - '0');
  return value;
}

// ---------------------------------------------------------------- requests

std::string needKey(Provider provider, std::string_view raw) {
  const std::string key(trimJs(raw));
  if (key.empty()) throw OnlineError(std::string("Enter your ") + providerName(provider) + " API key in Settings first.");
  return key;
}

Request steamGridDbRequest(const std::string& path, std::string_view rawKey) {
  const std::string key = needKey(Provider::SteamGridDb, rawKey);
  Request request;
  request.url = std::string(kSteamGridDbApi) + path;
  request.headers.emplace_back("Authorization", "Bearer " + key);
  return request;
}

Request tmdbRequest(const std::string& path, std::string_view rawKey) {
  const std::string key = needKey(Provider::Tmdb, rawKey);
  Request request;
  request.url = std::string(kTmdbApi) + path;
  // A long key is the "read access token" (sent as a header); a short one is the classic API key.
  if (key.size() > 60) {
    request.headers.emplace_back("Authorization", "Bearer " + key);
  } else {
    request.url += path.find('?') != std::string::npos ? "&" : "?";
    request.url += "api_key=" + encodeUriComponent(key);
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

const std::vector<std::string>& imageHosts(Provider provider) {
  static const std::vector<std::string> steamGridDb{"steamgriddb.com"};
  static const std::vector<std::string> tmdb{"image.tmdb.org"};
  static const std::vector<std::string> aniList{"anilist.co"};
  static const std::vector<std::string> tvMaze{"tvmaze.com"};
  switch (provider) {
    case Provider::SteamGridDb: return steamGridDb;
    case Provider::Tmdb: return tmdb;
    case Provider::AniList: return aniList;
    case Provider::TvMaze: return tvMaze;
  }
  return steamGridDb;
}

// ---------------------------------------------------------------- answers

std::vector<ArtGame> searchSteamGridDb(const json& body) {
  std::vector<ArtGame> games;
  for (const auto& row : listAt(field(body, "data"))) {
    const json* id = field(row, "id");
    const json* name = field(row, "name");
    if (!isNumber(id) || !name || !name->is_string()) continue;
    ArtGame game{idText(*id), name->get<std::string>(), std::nullopt, ""};
    const json* stamp = field(row, "release_date");
    if (isNumber(stamp) && stamp->get<double>() > 0) game.year = utcYear(stamp->get<double>());
    games.push_back(std::move(game));
    if (games.size() == kMaxGames) break;
  }
  return games;
}

std::vector<ArtGame> searchTmdb(const json& body) {
  std::vector<ArtGame> games;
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
    games.push_back({media + ":" + idText(*id), *name, year, media == "movie" ? "Movie" : "Series"});
    if (games.size() == kMaxGames) break;
  }
  return games;
}

std::vector<ArtGame> searchAniList(const json& body) {
  std::vector<ArtGame> games;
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
    games.push_back({idText(*id), *name, isNumber(season) ? std::optional<int>(num(season)) : std::nullopt,
                     manga ? "Manga" : "Anime"});
    if (games.size() == kMaxGames) break;
  }
  return games;
}

std::vector<ArtGame> searchTvMaze(const json& body) {
  std::vector<ArtGame> games;
  for (const auto& entry : listAt(&body)) {
    const json& show = objectAt(field(entry, "show"));
    const json* id = field(show, "id");
    if (!isNumber(id)) continue;
    const auto name = text(field(show, "name"));
    if (!name) continue;
    games.push_back({idText(*id), *name, yearOf(field(show, "premiered")), "Series"});
    if (games.size() == kMaxGames) break;
  }
  return games;
}

std::vector<ArtImage> imagesSteamGridDb(const json& body) {
  std::vector<ArtImage> images;
  for (const auto& row : listAt(field(body, "data"))) {
    const json* id = field(row, "id");
    const json* url = field(row, "url");
    if (!isNumber(id) || !url || !url->is_string()) continue;
    const json* thumbField = field(row, "thumb");
    const std::string full = url->get<std::string>();
    const std::string thumb = thumbField && thumbField->is_string() ? thumbField->get<std::string>() : full;
    if (!downloadAllowed(Provider::SteamGridDb, full) || !downloadAllowed(Provider::SteamGridDb, thumb)) continue;
    const json* style = field(row, "style");
    images.push_back({idText(*id), thumb, full, num(field(row, "width")), num(field(row, "height")),
                      style && style->is_string() ? style->get<std::string>() : std::string()});
    if (images.size() == kMaxImages) break;
  }
  return images;
}

std::vector<ArtImage> imagesTmdb(ArtKind kind, const json& body) {
  std::vector<ArtImage> images;
  const bool cover = kind == ArtKind::Cover;
  // Covers: a mid-size picture is plenty (a card is small); wallpapers: wide.
  const std::string size = cover ? "w780" : "w1280";
  const std::string thumbSize = cover ? "w342" : "w500";
  for (const auto& row : listAt(field(body, cover ? "posters" : "backdrops"))) {
    const auto path = text(field(row, "file_path"));
    if (!path || path->front() != '/') continue;
    images.push_back({*path, "https://image.tmdb.org/t/p/" + thumbSize + *path, "https://image.tmdb.org/t/p/" + size + *path,
                      num(field(row, "width")), num(field(row, "height")), text(field(row, "iso_639_1")).value_or("")});
    if (images.size() == kMaxImages) break;
  }
  return images;
}

std::vector<ArtImage> imagesAniList(ArtKind kind, const json& body) {
  const json& media = objectAt(field(objectAt(field(body, "data")), "Media"));
  std::vector<ArtImage> pictures;
  if (kind == ArtKind::Cover) {
    const json& cover = objectAt(field(media, "coverImage"));
    auto full = text(field(cover, "extraLarge"));
    if (!full) full = text(field(cover, "large"));
    if (!full) full = text(field(cover, "medium"));
    if (full) pictures.push_back({"cover", text(field(cover, "large")).value_or(*full), *full, 0, 0, ""});
  } else if (const auto banner = text(field(media, "bannerImage"))) {
    pictures.push_back({"banner", *banner, *banner, 0, 0, ""});
  }
  std::vector<ArtImage> allowed;
  for (auto& picture : pictures)
    if (downloadAllowed(Provider::AniList, picture.url) && downloadAllowed(Provider::AniList, picture.thumb))
      allowed.push_back(std::move(picture));
  return allowed;
}

std::vector<ArtImage> imagesTvMaze(ArtKind kind, const json& body) {
  std::vector<ArtImage> images;
  for (const auto& row : listAt(&body)) {
    const auto type = text(field(row, "type"));
    const json* id = field(row, "id");
    if (!type || !isNumber(id)) continue;
    const bool wanted = kind == ArtKind::Cover ? *type == "poster" : (*type == "background" || *type == "banner");
    if (!wanted) continue;
    const json& sizes = objectAt(field(row, "resolutions"));
    const json& original = objectAt(field(sizes, "original"));
    const auto url = text(field(original, "url"));
    if (!url) continue;
    const std::string thumb = text(field(objectAt(field(sizes, "medium")), "url")).value_or(*url);
    if (!downloadAllowed(Provider::TvMaze, *url) || !downloadAllowed(Provider::TvMaze, thumb)) continue;
    images.push_back({idText(*id), thumb, *url, num(field(original, "width")), num(field(original, "height")), *type});
    if (images.size() == kMaxImages) break;
  }
  return images;
}

}  // namespace

// ---------------------------------------------------------------- names

std::optional<Provider> providerFromId(std::string_view id) {
  if (id == "steamgriddb") return Provider::SteamGridDb;
  if (id == "tmdb") return Provider::Tmdb;
  if (id == "anilist") return Provider::AniList;
  if (id == "tvmaze") return Provider::TvMaze;
  return std::nullopt;
}

const char* providerId(Provider provider) {
  switch (provider) {
    case Provider::SteamGridDb: return "steamgriddb";
    case Provider::Tmdb: return "tmdb";
    case Provider::AniList: return "anilist";
    case Provider::TvMaze: return "tvmaze";
  }
  return "steamgriddb";
}

const char* providerName(Provider provider) {
  switch (provider) {
    case Provider::SteamGridDb: return "SteamGridDB";
    case Provider::Tmdb: return "TMDB";
    case Provider::AniList: return "AniList";
    case Provider::TvMaze: return "TVmaze";
  }
  return "SteamGridDB";
}

std::optional<ArtKind> artKindFromId(std::string_view id) {
  if (id == "cover") return ArtKind::Cover;
  if (id == "wallpaper") return ArtKind::Wallpaper;
  return std::nullopt;
}

std::vector<Provider> recommendedProviders(std::string_view itemKind) {
  // SteamGridDB is for games (and their launchers) only: movies, series, anime and books use the three
  // metadata sources below.
  if (itemKind == "launchable") return {Provider::SteamGridDb, Provider::Tmdb, Provider::AniList, Provider::TvMaze};
  if (itemKind == "video") return {Provider::Tmdb, Provider::AniList, Provider::TvMaze};
  if (itemKind == "readable") return {Provider::AniList, Provider::Tmdb, Provider::TvMaze};
  return {Provider::Tmdb, Provider::AniList, Provider::TvMaze};
}

// ---------------------------------------------------------------- text

std::string cleanTerm(std::string_view term) {
  const std::string_view trimmed = trimJs(term);
  std::size_t units = 0;
  std::size_t at = 0;
  while (at < trimmed.size()) {
    const CodePoint cp = decodeAt(trimmed, at);
    const std::size_t width = cp.value > 0xFFFF ? 2 : 1;  // UTF-16 units
    if (units + width > kMaxTermLength) break;
    units += width;
    at += cp.size;
  }
  return std::string(trimmed.substr(0, at));
}

std::string encodeUriComponent(std::string_view text) {
  static constexpr char kHex[] = "0123456789ABCDEF";
  static constexpr std::string_view kKeep = "-_.!~*'()";
  std::string out;
  out.reserve(text.size() * 3);
  for (char ch : text) {
    const auto c = static_cast<unsigned char>(ch);
    const bool plain = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                       kKeep.find(static_cast<char>(c)) != std::string_view::npos;
    if (plain) {
      out += static_cast<char>(c);
    } else {
      out += '%';
      out += kHex[c >> 4];
      out += kHex[c & 0x0F];
    }
  }
  return out;
}

// ---------------------------------------------------------------- requests

Request searchRequest(Provider provider, std::string_view term, std::string_view key) {
  const std::string q = encodeUriComponent(term);
  switch (provider) {
    case Provider::SteamGridDb: return steamGridDbRequest("/search/autocomplete/" + q, key);
    case Provider::Tmdb: return tmdbRequest("/search/multi?include_adult=false&query=" + q, key);
    case Provider::AniList:
      return aniListRequest(
          "query ($q: String) { Page(perPage: 20) { media(search: $q, sort: SEARCH_MATCH) { id type format seasonYear "
          "title { romaji english } } } }",
          json{{"q", std::string(term)}});
    case Provider::TvMaze: {
      Request request;
      request.url = std::string(kTvMazeApi) + "/search/shows?q=" + q;
      return request;
    }
  }
  throw OnlineError("Unknown picture database.");
}

Request imagesRequest(Provider provider, std::string_view id, ArtKind kind, std::string_view key) {
  const bool cover = kind == ArtKind::Cover;
  switch (provider) {
    case Provider::SteamGridDb: {
      const auto gameId = smallNumber(id);
      if (!gameId || *gameId <= 0) throw OnlineError("Invalid game.");
      // Covers: tall grids. Wallpapers: SteamGridDB "heroes" (wide pictures).
      const std::string number = std::to_string(*gameId);
      return steamGridDbRequest(cover ? "/grids/game/" + number + "?dimensions=600x900,342x482,660x930&types=static"
                                      : "/heroes/game/" + number + "?types=static",
                                key);
    }
    case Provider::Tmdb: {
      const auto colon = id.find(':');
      const std::string_view type = id.substr(0, colon == std::string_view::npos ? 0 : colon);
      const std::string_view number = colon == std::string_view::npos ? std::string_view() : id.substr(colon + 1);
      if ((type != "movie" && type != "tv") || !allDigits(number)) throw OnlineError("Invalid title.");
      return tmdbRequest("/" + std::string(type) + "/" + std::string(number) + "/images", key);
    }
    case Provider::AniList: {
      const auto number = smallNumber(id);
      if (!number) throw OnlineError("Invalid title.");
      return aniListRequest("query ($id: Int) { Media(id: $id) { id bannerImage coverImage { extraLarge large medium } } }",
                            json{{"id", *number}});
    }
    case Provider::TvMaze: {
      if (!allDigits(id)) throw OnlineError("Invalid title.");
      Request request;
      request.url = std::string(kTvMazeApi) + "/shows/" + std::string(id) + "/images";
      return request;
    }
  }
  throw OnlineError("Unknown picture database.");
}

std::vector<ArtGame> parseSearch(Provider provider, const nlohmann::json& body) {
  switch (provider) {
    case Provider::SteamGridDb: return searchSteamGridDb(body);
    case Provider::Tmdb: return searchTmdb(body);
    case Provider::AniList: return searchAniList(body);
    case Provider::TvMaze: return searchTvMaze(body);
  }
  return {};
}

std::vector<ArtImage> parseImages(Provider provider, ArtKind kind, const nlohmann::json& body) {
  switch (provider) {
    case Provider::SteamGridDb: return imagesSteamGridDb(body);
    case Provider::Tmdb: return imagesTmdb(kind, body);
    case Provider::AniList: return imagesAniList(kind, body);
    case Provider::TvMaze: return imagesTvMaze(kind, body);
  }
  return {};
}

// ---------------------------------------------------------------- addresses and errors

bool hostAllowed(std::string_view url, const std::vector<std::string>& domains) {
  // Spaces and control characters are never part of a picture address (a browser would quietly drop some of them).
  for (char ch : url)
    if (static_cast<unsigned char>(ch) <= 0x20 || ch == 0x7F) return false;
  constexpr std::string_view kScheme = "https://";
  if (url.size() < kScheme.size()) return false;
  for (std::size_t i = 0; i < kScheme.size(); ++i) {
    char c = url[i];
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    if (c != kScheme[i]) return false;
  }
  std::string_view authority = url.substr(kScheme.size());
  authority = authority.substr(0, authority.find_first_of("/?#\\"));
  if (const auto at = authority.rfind('@'); at != std::string_view::npos) authority = authority.substr(at + 1);
  if (authority.empty() || authority.front() == '[') return false;  // no host, or an IPv6 address
  std::string_view hostPart = authority;
  if (const auto colon = hostPart.rfind(':'); colon != std::string_view::npos) {
    const std::string_view port = hostPart.substr(colon + 1);
    if (!port.empty() && !allDigits(port)) return false;
    hostPart = hostPart.substr(0, colon);
  }
  std::string host(hostPart);
  for (char& c : host)
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  if (host.empty()) return false;
  for (const auto& domain : domains) {
    if (host == domain) return true;
    const std::string dotted = "." + domain;
    if (host.size() > dotted.size() && host.compare(host.size() - dotted.size(), dotted.size(), dotted) == 0) return true;
  }
  return false;
}

bool downloadAllowed(Provider provider, std::string_view url) { return hostAllowed(url, imageHosts(provider)); }

std::string statusError(Provider provider, int status) {
  const std::string who = providerName(provider);
  if (status >= 200 && status < 300) return {};
  if (status == 401 || status == 403) return who + " did not accept the API key. Check it in Settings.";
  if (status == 429) return who + " says: too many requests. Try again in a minute.";
  return who + " answered with an error (" + std::to_string(status) + ").";
}

std::string unreachableError(Provider provider) {
  return std::string("Could not reach ") + providerName(provider) + ". Check your internet connection.";
}

}  // namespace rancha::online
