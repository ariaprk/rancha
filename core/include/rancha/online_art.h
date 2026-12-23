#pragma once
// ONLINE ARTWORK: cover and wallpaper search in four picture databases (SteamGridDB, TMDB, AniList, TVmaze).
// Port of the Electron app's src/main/steamGridDb.ts, src/main/onlineArt.ts and src/shared/online.ts.
//
// The core does not talk to the network: it builds each request (address, headers, body), reads the JSON answers
// and checks picture addresses. The app sends the requests with Qt Network. Nothing here runs unless the user starts
// a search. Every user brings their own free key for SteamGridDB and TMDB; AniList and TVmaze need none.
#include <cstddef>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

namespace rancha::online {

enum class Provider { SteamGridDb, Tmdb, AniList, TvMaze };
enum class ArtKind { Cover, Wallpaper };

/// "steamgriddb", "tmdb", "anilist", "tvmaze" (the ids the Electron app uses).
std::optional<Provider> providerFromId(std::string_view id);
const char* providerId(Provider provider);
/// "SteamGridDB", "TMDB", "AniList", "TVmaze": used in messages.
const char* providerName(Provider provider);
std::optional<ArtKind> artKindFromId(std::string_view id);  // "cover" / "wallpaper"

/// Which databases suit an item, best first (the first one is shown as "Recommended"). `itemKind` is the kind's id.
std::vector<Provider> recommendedProviders(std::string_view itemKind);

/// A readable error (shown to the user as it is).
class OnlineError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

struct ArtGame {
  std::string id;  // the database's own id (text, so every database fits)
  std::string name;
  std::optional<int> year;  // release year, when known
  std::string note;         // a short hint, e.g. "Movie" or "Series" ("" = none)
};

struct ArtImage {
  std::string id;
  std::string thumb;  // small preview picture (https URL)
  std::string url;    // full picture
  int width = 0;
  int height = 0;
  std::string style;  // "" = none
};

struct Request {
  std::string method = "GET";
  std::string url;
  std::vector<std::pair<std::string, std::string>> headers;
  std::string body;  // POST only
};

inline constexpr std::size_t kMaxArtBytes = 15 * 1024 * 1024;  // a bigger picture is refused
inline constexpr int kTimeoutMs = 20000;
inline constexpr int kPictureTimeoutMs = 45000;  // picture hosts can be much slower than the JSON APIs
inline constexpr std::size_t kMaxTermLength = 120;  // in UTF-16 units, like JavaScript's slice(0, 120)

/// The search text as it is sent: trimmed, at most 120 characters. "" = nothing to search (no request is made).
std::string cleanTerm(std::string_view term);

/// The request that searches a title. `term` must already be cleaned and not empty. `key` is the user's API key
/// (ignored by AniList and TVmaze). Throws OnlineError when a needed key is missing.
Request searchRequest(Provider provider, std::string_view term, std::string_view key);
/// The titles found in a search answer (at most 20). Entries that do not look right are skipped.
std::vector<ArtGame> parseSearch(Provider provider, const nlohmann::json& body);

/// The request that lists the pictures of one title. Throws OnlineError for an invalid id or a missing key.
Request imagesRequest(Provider provider, std::string_view id, ArtKind kind, std::string_view key);
/// The pictures in an answer (at most 60). Pictures on hosts other than the database's own are dropped.
std::vector<ArtImage> parseImages(Provider provider, ArtKind kind, const nlohmann::json& body);

/// Only pictures hosted by the database itself may be downloaded (https, its domain or a sub-domain).
bool downloadAllowed(Provider provider, std::string_view url);
/// https and the host is one of `domains` or a sub-domain of one.
bool hostAllowed(std::string_view url, const std::vector<std::string>& domains);

/// The message for an HTTP answer that is not a success ("" for 200-299).
std::string statusError(Provider provider, int status);
/// "Could not reach <name>. Check your internet connection."
std::string unreachableError(Provider provider);

/// JavaScript's encodeURIComponent (UTF-8, upper-case hex).
std::string encodeUriComponent(std::string_view text);

}  // namespace rancha::online
