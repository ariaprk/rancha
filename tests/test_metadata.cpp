// Metadata fetch: requests, answers and picture-address checks of the metadata databases, with made-up answers
// shaped like the real ones (AniList, Steam and TVmaze answers checked against the live services).
#include <string>
#include <vector>

#include "check.h"
#include "rancha/metadata.h"

using nlohmann::json;
using namespace rancha;
using namespace rancha::metadata;

namespace {

std::string header(const Request& request, const std::string& name) {
  for (const auto& [key, value] : request.headers)
    if (key == name) return value;
  return {};
}

template <typename F>
std::string errorOf(F&& call) {
  try {
    call();
  } catch (const OnlineError& error) {
    return error.what();
  }
  return {};
}

void testNames() {
  CHECK(sourceFromId("anilist") == Source::AniList);
  CHECK(sourceFromId("kitsu") == Source::Kitsu);
  CHECK(sourceFromId("steam") == Source::Steam);
  CHECK(sourceFromId("tvmaze") == Source::TvMaze);
  CHECK(sourceFromId("tmdb") == Source::Tmdb);
  CHECK(sourceFromId("steamgriddb") == Source::SteamGridDb);
  CHECK(!sourceFromId("AniList"));
  CHECK(std::string(sourceId(Source::Steam)) == "steam");
  CHECK(std::string(sourceId(Source::Kitsu)) == "kitsu");
  CHECK(std::string(sourceName(Source::SteamGridDb)) == "SteamGridDB");
  CHECK(std::string(sourceName(Source::Kitsu)) == "Kitsu");
  CHECK(!sourceNeedsKey(Source::AniList) && !sourceNeedsKey(Source::Kitsu) && !sourceNeedsKey(Source::Steam) &&
        !sourceNeedsKey(Source::TvMaze));
  CHECK(sourceNeedsKey(Source::Tmdb) && sourceNeedsKey(Source::SteamGridDb));

  const auto games = sourcesForKind("launchable");
  CHECK(games.size() == 2 && games[0] == Source::Steam && games[1] == Source::SteamGridDb);
  const auto videos = sourcesForKind("video");
  CHECK(videos.size() == 4 && videos[0] == Source::AniList && videos[1] == Source::Kitsu &&
        videos[2] == Source::TvMaze && videos[3] == Source::Tmdb);
  const auto books = sourcesForKind("readable");
  CHECK(books.size() == 1 && books[0] == Source::AniList);
  CHECK(sourcesForKind("audio").empty());
  CHECK(sourcesForKind("collection").empty());
}

void testHtml() {
  CHECK(htmlToText("Hello <b>world</b>") == "Hello world");
  CHECK(htmlToText("<p>One</p><p>Two</p>") == "One\nTwo");
  CHECK(htmlToText("Tom &amp; Jerry &quot;quoted&quot;") == "Tom & Jerry \"quoted\"");
  CHECK(htmlToText("Line<br>Break<br/>Next") == "Line\nBreak\nNext");
  CHECK(htmlToText("<script>bad()</script>Good") == "Good");
  CHECK(htmlToText("  many   spaces \n\n\n\n end ") == "many spaces\n\nend");
  CHECK(htmlToText("&#72;&#105; &#x21;") == "Hi !");
  CHECK(htmlToText("سلام <b>دنیا</b>") == "سلام دنیا");
  CHECK(htmlToText("&nbsp;text") == "text");
  CHECK(htmlToText("") == "");
  CHECK(htmlToText("a &unknown; b") == "a &unknown; b");
}

void testRequests() {
  CHECK(errorOf([] { searchRequest(Source::Tmdb, "x", ""); }) == "Enter your TMDB API key in Settings first.");
  CHECK(errorOf([] { searchRequest(Source::SteamGridDb, "x", "  "); }) ==
        "Enter your SteamGridDB API key in Settings first.");

  const Request ani = searchRequest(Source::AniList, "frieren", "ignored");
  CHECK(ani.method == "POST" && ani.url == "https://graphql.anilist.co");
  const json aniBody = json::parse(ani.body);
  CHECK(aniBody["variables"]["q"] == "frieren");
  CHECK(aniBody["query"].get<std::string>().find("coverImage") != std::string::npos);
  // A video folder searches anime only; books search manga only, so a manga cover never lands on an anime.
  const Request aniVideo = searchRequest(Source::AniList, "golden time", "", "video");
  CHECK(json::parse(aniVideo.body)["query"].get<std::string>().find("type: ANIME") != std::string::npos);
  const Request aniBook = searchRequest(Source::AniList, "golden time", "", "readable");
  CHECK(json::parse(aniBook.body)["query"].get<std::string>().find("type: MANGA") != std::string::npos);

  const Request kitsu = searchRequest(Source::Kitsu, "toradora", "");
  CHECK(kitsu.method == "GET");
  CHECK(kitsu.url == "https://kitsu.io/api/edge/anime?filter%5Btext%5D=toradora&page%5Blimit%5D=20");

  const Request steam = searchRequest(Source::Steam, "hollow knight", "");
  CHECK(steam.method == "GET");
  CHECK(steam.url == "https://store.steampowered.com/api/storesearch/?term=hollow%20knight&cc=us&l=en");

  CHECK(searchRequest(Source::TvMaze, "dark", "").url == "https://api.tvmaze.com/search/shows?q=dark");
  const Request tmdb = searchRequest(Source::Tmdb, "dark", "abc123");
  CHECK(tmdb.url == "https://api.themoviedb.org/3/search/multi?include_adult=false&query=dark&api_key=abc123");
  const std::string token(80, 't');
  const Request tmdbLong = searchRequest(Source::Tmdb, "dark", token);
  CHECK(tmdbLong.url == "https://api.themoviedb.org/3/search/multi?include_adult=false&query=dark");
  CHECK(header(tmdbLong, "Authorization") == "Bearer " + token);

  const Request grid = searchRequest(Source::SteamGridDb, "half life", " KEY ");
  CHECK(grid.url == "https://www.steamgriddb.com/api/v2/search/autocomplete/half%20life");
  CHECK(header(grid, "Authorization") == "Bearer KEY");
}

void testDetailRequests() {
  const auto ani = detailsRequests(Source::AniList, "154587", "");
  CHECK(ani.size() == 1 && ani[0].method == "POST");
  const json aniBody = json::parse(ani[0].body);
  CHECK(aniBody["variables"]["id"] == 154587);
  CHECK(aniBody["query"].get<std::string>().find("bannerImage") != std::string::npos);

  const auto kitsu = detailsRequests(Source::Kitsu, "3532", "");
  CHECK(kitsu.size() == 2);
  CHECK(kitsu[0].url == "https://kitsu.io/api/edge/anime/3532");
  CHECK(kitsu[1].url == "https://kitsu.io/api/edge/anime/3532/genres");

  const auto steam = detailsRequests(Source::Steam, "367520", "");
  CHECK(steam.size() == 1);
  CHECK(steam[0].url == "https://store.steampowered.com/api/appdetails?appids=367520&l=en&cc=us");

  const auto maze = detailsRequests(Source::TvMaze, "17861", "");
  CHECK(maze.size() == 2);
  CHECK(maze[0].url == "https://api.tvmaze.com/shows/17861");
  CHECK(maze[1].url == "https://api.tvmaze.com/shows/17861/images");

  const auto tmdb = detailsRequests(Source::Tmdb, "tv:70523", "k");
  CHECK(tmdb.size() == 1);
  CHECK(tmdb[0].url.find("https://api.themoviedb.org/3/tv/70523?append_to_response=images") == 0);
  CHECK(tmdb[0].url.find("api_key=k") != std::string::npos);

  const auto sgdb = detailsRequests(Source::SteamGridDb, "42", "k");
  CHECK(sgdb.size() == 2);
  CHECK(sgdb[0].url == "https://www.steamgriddb.com/api/v2/grids/game/42?dimensions=600x900,342x482,660x930&types=static");
  CHECK(sgdb[1].url == "https://www.steamgriddb.com/api/v2/heroes/game/42?types=static");

  CHECK(errorOf([] { detailsRequests(Source::AniList, "x", ""); }) == "Invalid title.");
  CHECK(errorOf([] { detailsRequests(Source::Kitsu, "../1", ""); }) == "Invalid title.");
  CHECK(errorOf([] { detailsRequests(Source::Steam, "x", ""); }) == "Invalid game.");
  CHECK(errorOf([] { detailsRequests(Source::TvMaze, "../1", ""); }) == "Invalid title.");
  CHECK(errorOf([] { detailsRequests(Source::Tmdb, "person:1", "k"); }) == "Invalid title.");
  CHECK(errorOf([] { detailsRequests(Source::SteamGridDb, "0", "k"); }) == "Invalid game.");
  CHECK(errorOf([] { detailsRequests(Source::Tmdb, "movie:1", ""); }) == "Enter your TMDB API key in Settings first.");
}

void testSearchAnswers() {
  const auto ani = parseSearch(Source::AniList, json::parse(R"({"data":{"Page":{"media":[
      {"id":154587,"type":"ANIME","seasonYear":2023,"title":{"romaji":"Sousou no Frieren","english":"Frieren: Beyond Journey's End"},
       "coverImage":{"medium":"https://s4.anilist.co/file/x.jpg"}},
      {"id":118586,"type":"MANGA","seasonYear":null,"title":{"romaji":"Sousou no Frieren","english":null},
       "coverImage":{"medium":"https://evil.example/x.jpg"}}]}}})"));
  CHECK(ani.size() == 2);
  CHECK(ani[0].source == Source::AniList && ani[0].id == "154587" && ani[0].note == "Anime" && ani[0].year == 2023);
  CHECK(ani[0].thumb == "https://s4.anilist.co/file/x.jpg");
  CHECK(ani[1].name == "Sousou no Frieren" && ani[1].note == "Manga" && ani[1].thumb.empty());

  const auto kitsu = parseSearch(Source::Kitsu, json::parse(R"({"data":[
      {"id":"3532","type":"anime","attributes":{"canonicalTitle":"Toradora!","startDate":"2008-10-02",
       "posterImage":{"medium":"https://media.kitsu.app/anime/poster_images/3532/medium.jpg"}}},
      {"id":"2","attributes":{"titles":{"en":"Fallback"},"startDate":null,
       "posterImage":{"medium":"https://evil.example/x.jpg"}}}]})"));
  CHECK(kitsu.size() == 2);
  CHECK(kitsu[0].source == Source::Kitsu && kitsu[0].id == "3532" && kitsu[0].name == "Toradora!" &&
        kitsu[0].year == 2008 && kitsu[0].note == "Anime");
  CHECK(kitsu[0].thumb == "https://media.kitsu.app/anime/poster_images/3532/medium.jpg");
  CHECK(kitsu[1].name == "Fallback" && kitsu[1].thumb.empty() && !kitsu[1].year);

  const auto steam = parseSearch(Source::Steam, json::parse(R"({"items":[
      {"type":"app","name":"Hollow Knight","id":367520,
       "tiny_image":"https://shared.akamai.steamstatic.com/store_item_assets/steam/apps/367520/x.jpg"},
      {"type":"app","name":"No id"}]})"));
  CHECK(steam.size() == 1 && steam[0].id == "367520" && steam[0].name == "Hollow Knight" && steam[0].note == "Game");
  CHECK(steam[0].thumb.find("steamstatic.com") != std::string::npos);

  const auto maze = parseSearch(Source::TvMaze, json::parse(R"([
      {"show":{"id":17861,"name":"Dark","premiered":"2017-12-01","image":{"medium":"https://static.tvmaze.com/m.jpg"}}},
      {"show":{"id":2,"name":"Dark Side","premiered":null,"image":null}}])"));
  CHECK(maze.size() == 2 && maze[0].year == 2017 && maze[0].thumb == "https://static.tvmaze.com/m.jpg");
  CHECK(maze[1].thumb.empty() && !maze[1].year);

  const auto tmdb = parseSearch(Source::Tmdb, json::parse(R"({"results":[
      {"media_type":"movie","id":5,"title":"Dark City","release_date":"1998-02-27","poster_path":"/p.jpg"},
      {"media_type":"person","id":6,"name":"Someone"},
      {"media_type":"tv","id":70523,"name":"Dark","first_air_date":"2017-12-01","poster_path":null}]})"));
  CHECK(tmdb.size() == 2);
  CHECK(tmdb[0].id == "movie:5" && tmdb[0].year == 1998 && tmdb[0].thumb == "https://image.tmdb.org/t/p/w185/p.jpg");
  CHECK(tmdb[1].id == "tv:70523" && tmdb[1].thumb.empty());

  const auto grid = parseSearch(Source::SteamGridDb, json::parse(R"({"data":[
      {"id":1,"name":"Half-Life","release_date":910396800},{"id":"2","name":"bad"}]})"));
  CHECK(grid.size() == 1 && grid[0].year == 1998 && grid[0].name == "Half-Life");

  json many = json::array();
  for (int i = 0; i < 30; ++i) many.push_back({{"show", {{"id", i}, {"name", "S"}}}});
  CHECK(parseSearch(Source::TvMaze, many).size() == 20);
  CHECK(parseSearch(Source::Steam, json("nonsense")).empty());
}

void testDetailAnswers() {
  const Details ani = parseDetails(Source::AniList, "154587", {json::parse(R"({"data":{"Media":{
      "id":154587,"title":{"romaji":"Sousou no Frieren","english":"Frieren: Beyond Journey's End"},
      "description":"A <b>mage</b> and her party.<br>Second line.",
      "genres":["Adventure","Drama","Adventure"],"seasonYear":2023,"format":"TV","episodes":28,
      "coverImage":{"extraLarge":"https://s4.anilist.co/xl.jpg","large":"https://s4.anilist.co/l.jpg"},
      "bannerImage":"https://s4.anilist.co/banner.jpg"}}})")});
  CHECK(ani.title == "Frieren: Beyond Journey's End");
  CHECK(ani.description == "A mage and her party.\nSecond line.");
  CHECK(ani.tags.size() == 2 && ani.tags[0] == "Adventure" && ani.tags[1] == "Drama");
  CHECK(ani.info == "2023 · TV · 28 episodes");
  CHECK(ani.covers.size() == 1 && ani.covers[0].url == "https://s4.anilist.co/xl.jpg" &&
        ani.covers[0].thumb == "https://s4.anilist.co/l.jpg");
  CHECK(ani.wallpapers.size() == 1 && ani.wallpapers[0].url == "https://s4.anilist.co/banner.jpg");

  const Details kitsu = parseDetails(Source::Kitsu, "3532",
      {json::parse(R"({"data":{"id":"3532","attributes":{
          "canonicalTitle":"Toradora!","synopsis":"A gentle student meets a fierce girl.",
          "startDate":"2008-10-02","subtype":"TV","episodeCount":25,
          "posterImage":{"large":"https://media.kitsu.app/anime/poster_images/3532/large.jpg",
                         "medium":"https://media.kitsu.app/anime/poster_images/3532/medium.jpg"},
          "coverImage":{"large":"https://media.kitsu.app/anime/cover_images/3532/large.jpg",
                        "small":"https://media.kitsu.app/anime/cover_images/3532/small.jpg"}}}})"),
       json::parse(R"({"data":[{"attributes":{"name":"Romance"}},{"attributes":{"name":"Comedy"}},
                               {"attributes":{"name":"Romance"}}]})")});
  CHECK(kitsu.title == "Toradora!" && kitsu.description == "A gentle student meets a fierce girl.");
  CHECK(kitsu.tags.size() == 2 && kitsu.tags[0] == "Romance" && kitsu.tags[1] == "Comedy");
  CHECK(kitsu.info == "2008 · TV · 25 episodes");
  CHECK(kitsu.covers.size() == 1 &&
        kitsu.covers[0].url == "https://media.kitsu.app/anime/poster_images/3532/large.jpg" &&
        kitsu.covers[0].thumb == "https://media.kitsu.app/anime/poster_images/3532/medium.jpg");
  CHECK(kitsu.wallpapers.size() == 1 &&
        kitsu.wallpapers[0].url == "https://media.kitsu.app/anime/cover_images/3532/large.jpg");

  const Details steam = parseDetails(Source::Steam, "367520", {json::parse(R"({"367520":{"success":true,"data":{
      "name":"Hollow Knight","short_description":"Forge your own path.",
      "genres":[{"id":"1","description":"Action"},{"id":"25","description":"Adventure"}],
      "release_date":{"date":"Feb 24, 2017"},"developers":["Team Cherry"],
      "header_image":"https://shared.akamai.steamstatic.com/store_item_assets/steam/apps/367520/h/header.jpg",
      "screenshots":[{"path_thumbnail":"https://shared.akamai.steamstatic.com/ss_thumb.jpg",
                      "path_full":"https://shared.akamai.steamstatic.com/ss_full.jpg"}]}}})")});
  CHECK(steam.title == "Hollow Knight" && steam.description == "Forge your own path.");
  CHECK(steam.tags.size() == 2 && steam.tags[0] == "Action");
  CHECK(steam.info == "Feb 24, 2017 · Team Cherry");
  CHECK(steam.covers.size() == 1 && steam.covers[0].width == 600 && steam.covers[0].height == 900);
  CHECK(steam.covers[0].url ==
        "https://shared.akamai.steamstatic.com/store_item_assets/steam/apps/367520/library_600x900.jpg");
  // hero, header and the screenshot are wide pictures
  CHECK(steam.wallpapers.size() == 3);
  CHECK(steam.wallpapers[0].url.find("library_hero.jpg") != std::string::npos);
  CHECK(steam.wallpapers[1].url.find("header.jpg") != std::string::npos);
  CHECK(steam.wallpapers[2].url == "https://shared.akamai.steamstatic.com/ss_full.jpg");
  CHECK(steam.wallpapers[2].thumb == "https://shared.akamai.steamstatic.com/ss_thumb.jpg");
  const Details failed = parseDetails(Source::Steam, "999", {json::parse(R"({"999":{"success":false}})")});
  CHECK(failed.title.empty() && failed.covers.empty());

  const Details maze = parseDetails(Source::TvMaze, "17861",
      {json::parse(R"({"name":"Dark","summary":"<p>A missing child.</p>","genres":["Drama","Mystery"],
                       "premiered":"2017-12-01","status":"Ended",
                       "image":{"medium":"https://static.tvmaze.com/m.jpg","original":"https://static.tvmaze.com/o.jpg"}})"),
       json::parse(R"([
          {"id":1,"type":"poster","resolutions":{"medium":{"url":"https://static.tvmaze.com/m1.jpg"},
                                                 "original":{"url":"https://static.tvmaze.com/o1.jpg","width":680,"height":1000}}},
          {"id":2,"type":"background","resolutions":{"original":{"url":"https://static.tvmaze.com/bg.jpg","width":1920,"height":1080}}},
          {"id":3,"type":"typography","resolutions":{"original":{"url":"https://static.tvmaze.com/t.jpg"}}}])")});
  CHECK(maze.title == "Dark" && maze.description == "A missing child.");
  CHECK(maze.tags.size() == 2 && maze.info == "2017 · Ended");
  CHECK(maze.covers.size() == 2 && maze.wallpapers.size() == 1 && maze.wallpapers[0].url == "https://static.tvmaze.com/bg.jpg");

  const Details tmdb = parseDetails(Source::Tmdb, "tv:70523", {json::parse(R"({
      "name":"Dark","overview":"A family saga.","genres":[{"id":18,"name":"Drama"}],"first_air_date":"2017-12-01",
      "poster_path":"/own.jpg","backdrop_path":"/ownb.jpg",
      "images":{"posters":[{"file_path":"/p.jpg","width":2000,"height":3000,"iso_639_1":"en"}],
                "backdrops":[{"file_path":"/b.jpg","width":1920,"height":1080,"iso_639_1":null}]}})")});
  CHECK(tmdb.title == "Dark" && tmdb.description == "A family saga." && tmdb.tags[0] == "Drama" && tmdb.info == "2017");
  CHECK(tmdb.covers.size() == 2 && tmdb.covers[0].url == "https://image.tmdb.org/t/p/w780/p.jpg");
  CHECK(tmdb.covers[1].url == "https://image.tmdb.org/t/p/w780/own.jpg");
  CHECK(tmdb.wallpapers.size() == 2 && tmdb.wallpapers[0].url == "https://image.tmdb.org/t/p/w1280/b.jpg");
  CHECK(tmdb.wallpapers[1].url == "https://image.tmdb.org/t/p/w1280/ownb.jpg");

  const Details grid = parseDetails(Source::SteamGridDb, "42", {json::parse(R"({"data":[
      {"id":1,"url":"https://cdn2.steamgriddb.com/grid/a.png","thumb":"https://cdn2.steamgriddb.com/thumb/a.jpg",
       "width":600,"height":900,"style":"alternate"},
      {"id":2,"url":"https://evil.example/a.png"}]})"),
      json::parse(R"({"data":[{"id":3,"url":"https://cdn2.steamgriddb.com/hero/a.png","width":1920,"height":620}]})")});
  CHECK(grid.covers.size() == 1 && grid.covers[0].width == 600);
  CHECK(grid.wallpapers.size() == 1 && grid.wallpapers[0].thumb == grid.wallpapers[0].url);
  CHECK(grid.title.empty() && grid.description.empty());
}

void testAddresses() {
  CHECK(downloadAllowed(Source::AniList, "https://s4.anilist.co/file/x.jpg"));
  CHECK(downloadAllowed(Source::Kitsu, "https://media.kitsu.app/anime/poster_images/3532/large.jpg"));
  CHECK(!downloadAllowed(Source::Kitsu, "https://kitsu.io/api/edge/anime/3532"));
  CHECK(downloadAllowed(Source::Steam, "https://shared.akamai.steamstatic.com/x.jpg"));
  CHECK(downloadAllowed(Source::Steam, "https://store.akamai.steamstatic.com/x.jpg"));
  CHECK(downloadAllowed(Source::Steam, "https://steamcdn-a.akamaihd.net/steam/apps/1/header.jpg"));
  CHECK(!downloadAllowed(Source::Steam, "https://evil.example/x.jpg"));
  CHECK(downloadAllowed(Source::TvMaze, "https://static.tvmaze.com/x.jpg"));
  CHECK(downloadAllowed(Source::Tmdb, "https://image.tmdb.org/t/p/w780/x.jpg"));
  CHECK(!downloadAllowed(Source::Tmdb, "https://api.themoviedb.org/3/x"));
  CHECK(downloadAllowed(Source::SteamGridDb, "https://cdn2.steamgriddb.com/grid/a.png"));
  CHECK(!downloadAllowed(Source::SteamGridDb, "https://image.tmdb.org/x.jpg"));

  CHECK(statusError(Source::Steam, 200).empty());
  CHECK(statusError(Source::Tmdb, 401) == "TMDB did not accept the API key. Check it in Settings.");
  CHECK(statusError(Source::AniList, 429) == "AniList says: too many requests. Try again in a minute.");
  CHECK(statusError(Source::Steam, 500) == "Steam answered with an error (500).");
  CHECK(unreachableError(Source::TvMaze) == "Could not reach TVmaze. Check your internet connection.");
}

}  // namespace

void testMetadata() {
  testNames();
  testHtml();
  testRequests();
  testDetailRequests();
  testSearchAnswers();
  testDetailAnswers();
  testAddresses();
}
