#pragma once
// METADATA FETCH: search a title in a database, then fetch its details (name, description, genres) and its
// artwork (portrait covers and landscape wallpapers/backdrops) for the item editor. All sources are public
// HTTP APIs; AniList, Steam, Kitsu and TVmaze need no key, TMDB and SteamGridDB use the user's free key from Settings.
//
// The core does not touch the network: it builds requests, reads JSON answers and checks picture addresses,
// exactly like rancha/online_art.h. The app sends the requests with Qt Network.
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "rancha/online_art.h"

namespace rancha::metadata {

using online::OnlineError;
using online::Request;

enum class Source { AniList, Kitsu, Steam, TvMaze, Tmdb, SteamGridDb };

/// "anilist", "kitsu", "steam", "tvmaze", "tmdb", "steamgriddb"
std::optional<Source> sourceFromId(std::string_view id);
const char* sourceId(Source source);
/// "AniList", "Kitsu", "Steam", "TVmaze", "TMDB", "SteamGridDB": used in messages and badges.
const char* sourceName(Source source);
/// True for the databases that take the user's own API key.
bool sourceNeedsKey(Source source);

/// The sources that fit an item kind (best first). `itemKind` is "launchable", "video", "readable"...
std::vector<Source> sourcesForKind(std::string_view itemKind);

struct Candidate {
  Source source = Source::AniList;
  std::string id;
  std::string name;
  std::optional<int> year;
  std::string note;   // "Anime", "Manga", "Game", "Series", "Movie" ("" = none)
  std::string thumb;  // small preview picture (https URL, possibly empty)
};

struct Artwork {
  std::string id;
  std::string thumb;  // small preview picture (https URL)
  std::string url;    // full picture (https URL)
  int width = 0;
  int height = 0;
  std::string style;
};

struct Details {
  std::string title;
  std::string description;  // plain text (HTML removed)
  std::vector<std::string> tags;  // genres
  std::vector<Artwork> covers;
  std::vector<Artwork> wallpapers;
  std::string info;  // short fact line, e.g. "2023 · TV · 28 episodes"
};

/// The request that searches a title. `term` must be cleaned (online::cleanTerm) and not empty. `itemKind`
/// ("video", "readable"...) lets AniList ask for anime or manga only; empty keeps every media type. Throws
/// OnlineError when a needed key is missing.
Request searchRequest(Source source, std::string_view term, std::string_view key, std::string_view itemKind = "");
/// The titles found in a search answer (at most 20).
std::vector<Candidate> parseSearch(Source source, const nlohmann::json& body);

/// The requests that fetch the details and artwork of one title (1 or 2 requests; see parseDetails for the
/// order of the answers). Throws OnlineError for an invalid id or a missing key.
std::vector<Request> detailsRequests(Source source, std::string_view id, std::string_view key);
/// Reads the answers of detailsRequests (in the same order; a missing/failed answer is a null JSON value).
Details parseDetails(Source source, std::string_view id, const std::vector<nlohmann::json>& answers);

/// Only pictures hosted by the database itself may be downloaded (https, its domain or a sub-domain).
bool downloadAllowed(Source source, std::string_view url);

/// The message for an HTTP answer that is not a success ("" for 200-299).
std::string statusError(Source source, int status);
std::string unreachableError(Source source);

/// HTML to plain text: tags become breaks/spaces, common entities are decoded, blank lines collapsed.
std::string htmlToText(std::string_view html);

}  // namespace rancha::metadata
