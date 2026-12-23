// Online artwork (R8): requests, answers and picture-address checks of the four databases, with made-up answers
// shaped like the real ones (TVmaze and AniList answers were checked against the live servers on 2026-12-12).
// Also the SHA-1 helper and the automatic-cover cache.
#include <filesystem>
#include <fstream>
#include <random>
#include <string>

#include "check.h"
#include "rancha/auto_covers.h"
#include "rancha/cover_store.h"
#include "rancha/file_kinds.h"
#include "rancha/launch.h"
#include "rancha/online_art.h"
#include "rancha/sha1.h"

namespace fs = std::filesystem;
using nlohmann::json;
using namespace rancha;
using namespace rancha::online;

namespace {

struct TempDir {
  fs::path root;
  TempDir() {
    std::random_device rd;
    root = fs::temp_directory_path() / ("rancha-online-" + std::to_string(rd()) + std::to_string(rd()));
    fs::create_directories(root);
  }
  ~TempDir() {
    std::error_code ec;
    fs::remove_all(root, ec);
  }
};

void write(const fs::path& path, const std::string& content) {
  std::ofstream file(path, std::ios::binary);
  file << content;
}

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

void testSha1() {
  CHECK(sha1Hex("") == "da39a3ee5e6b4b0d3255bfef95601890afd80709");
  CHECK(sha1Hex("abc") == "a9993e364706816aba3e25717850c26c9cd0d89d");
  CHECK(sha1Hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") ==
        "84983e441c3bd26ebaae4aa1f95129e5e54670f1");  // 56 bytes: the length needs a second block
  CHECK(sha1Hex(std::string(1000000, 'a')) == "34aa973cd4c4daa4f61eeb2bdbad27316534016f");
  CHECK(sha1Hex(std::string(55, 'x')).size() == 40);
}

void testNamesAndText() {
  CHECK(providerFromId("steamgriddb") == Provider::SteamGridDb);
  CHECK(providerFromId("tvmaze") == Provider::TvMaze);
  CHECK(!providerFromId("TMDB"));
  CHECK(!providerFromId(""));
  CHECK(std::string(providerId(Provider::AniList)) == "anilist");
  CHECK(artKindFromId("wallpaper") == ArtKind::Wallpaper);
  CHECK(!artKindFromId("banner"));
  CHECK(recommendedProviders("video").front() == Provider::Tmdb);
  CHECK(recommendedProviders("video").size() == 3);
  CHECK(recommendedProviders("readable").front() == Provider::AniList);
  CHECK(recommendedProviders("readable").size() == 3);
  CHECK(recommendedProviders("launchable").front() == Provider::SteamGridDb);
  CHECK(recommendedProviders("launchable").size() == 4);
  CHECK(recommendedProviders("audio").size() == 3);
  for (std::string_view kind : {"video", "readable", "audio", "collection"}) {
    for (const Provider p : recommendedProviders(kind)) CHECK(p != Provider::SteamGridDb);
  }

  CHECK(cleanTerm("  dark  ") == "dark");
  CHECK(cleanTerm("\xC2\xA0\t") == "");  // a no-break space is trimmed too, like JavaScript
  CHECK(cleanTerm(std::string(130, 'a')) == std::string(120, 'a'));
  // 119 letters and an emoji (two UTF-16 units): JavaScript's slice keeps 120 units, the emoji is not cut in half.
  CHECK(cleanTerm(std::string(119, 'a') + "\xF0\x9F\x98\x80") == std::string(119, 'a'));
  CHECK(cleanTerm("\xD8\xB3\xD9\x84\xD8\xA7\xD9\x85") == "\xD8\xB3\xD9\x84\xD8\xA7\xD9\x85");  // Persian stays as it is

  CHECK(encodeUriComponent("a b/c?&") == "a%20b%2Fc%3F%26");
  CHECK(encodeUriComponent("-_.!~*'()") == "-_.!~*'()");
  CHECK(encodeUriComponent("\xC3\xA9") == "%C3%A9");
}

void testRequests() {
  CHECK(errorOf([] { searchRequest(Provider::SteamGridDb, "x", "  "); }) ==
        "Enter your SteamGridDB API key in Settings first.");
  CHECK(errorOf([] { searchRequest(Provider::Tmdb, "x", ""); }) == "Enter your TMDB API key in Settings first.");

  const Request grid = searchRequest(Provider::SteamGridDb, "half life", " KEY1 ");
  CHECK(grid.method == "GET");
  CHECK(grid.url == "https://www.steamgriddb.com/api/v2/search/autocomplete/half%20life");
  CHECK(header(grid, "Authorization") == "Bearer KEY1");

  const Request tmdbShort = searchRequest(Provider::Tmdb, "dark", "abc123");
  CHECK(tmdbShort.url == "https://api.themoviedb.org/3/search/multi?include_adult=false&query=dark&api_key=abc123");
  CHECK(header(tmdbShort, "Authorization").empty());
  const std::string token(80, 't');
  const Request tmdbLong = searchRequest(Provider::Tmdb, "dark", token);
  CHECK(tmdbLong.url == "https://api.themoviedb.org/3/search/multi?include_adult=false&query=dark");
  CHECK(header(tmdbLong, "Authorization") == "Bearer " + token);
  CHECK(imagesRequest(Provider::Tmdb, "tv:70523", ArtKind::Cover, "k").url ==
        "https://api.themoviedb.org/3/tv/70523/images?api_key=k");

  const Request ani = searchRequest(Provider::AniList, "naruto", "ignored");
  CHECK(ani.method == "POST" && ani.url == "https://graphql.anilist.co");
  CHECK(header(ani, "Content-Type") == "application/json");
  const json aniBody = json::parse(ani.body);
  CHECK(aniBody["variables"]["q"] == "naruto");
  CHECK(aniBody["query"].get<std::string>().find("Page(perPage: 20)") != std::string::npos);
  CHECK(json::parse(imagesRequest(Provider::AniList, "30011", ArtKind::Cover, "").body)["variables"]["id"] == 30011);

  CHECK(searchRequest(Provider::TvMaze, "dark", "").url == "https://api.tvmaze.com/search/shows?q=dark");
  CHECK(imagesRequest(Provider::TvMaze, "17861", ArtKind::Wallpaper, "").url == "https://api.tvmaze.com/shows/17861/images");

  CHECK(imagesRequest(Provider::SteamGridDb, "42", ArtKind::Cover, "k").url ==
        "https://www.steamgriddb.com/api/v2/grids/game/42?dimensions=600x900,342x482,660x930&types=static");
  CHECK(imagesRequest(Provider::SteamGridDb, "42", ArtKind::Wallpaper, "k").url ==
        "https://www.steamgriddb.com/api/v2/heroes/game/42?types=static");
  CHECK(errorOf([] { imagesRequest(Provider::SteamGridDb, "0", ArtKind::Cover, "k"); }) == "Invalid game.");
  CHECK(errorOf([] { imagesRequest(Provider::SteamGridDb, "4a", ArtKind::Cover, "k"); }) == "Invalid game.");
  CHECK(errorOf([] { imagesRequest(Provider::Tmdb, "person:1", ArtKind::Cover, "k"); }) == "Invalid title.");
  CHECK(errorOf([] { imagesRequest(Provider::Tmdb, "movie:", ArtKind::Cover, "k"); }) == "Invalid title.");
  CHECK(errorOf([] { imagesRequest(Provider::TvMaze, "../1", ArtKind::Cover, ""); }) == "Invalid title.");
  CHECK(errorOf([] { imagesRequest(Provider::AniList, "", ArtKind::Cover, ""); }) == "Invalid title.");
}

void testSearchAnswers() {
  const auto grid = parseSearch(Provider::SteamGridDb, json::parse(R"({"data":[
      {"id":1,"name":"Half-Life","release_date":910396800},
      {"id":"2","name":"bad id"},
      {"id":3,"name":"No date"}]})"));
  CHECK(grid.size() == 2);
  CHECK(grid[0].id == "1" && grid[0].name == "Half-Life" && grid[0].year == 1998);
  CHECK(!grid[1].year);

  const auto tmdb = parseSearch(Provider::Tmdb, json::parse(R"({"results":[
      {"media_type":"movie","id":5,"title":"Dark City","release_date":"1998-02-27"},
      {"media_type":"person","id":6,"name":"Someone"},
      {"media_type":"tv","id":70523,"name":"Dark","first_air_date":"2017-12-01"},
      {"media_type":"tv","id":7,"name":"   "}]})"));
  CHECK(tmdb.size() == 2);
  CHECK(tmdb[0].id == "movie:5" && tmdb[0].note == "Movie" && tmdb[0].year == 1998);
  CHECK(tmdb[1].id == "tv:70523" && tmdb[1].note == "Series" && tmdb[1].year == 2017);

  const auto ani = parseSearch(Provider::AniList, json::parse(R"({"data":{"Page":{"media":[
      {"id":30011,"type":"MANGA","format":"MANGA","seasonYear":null,"title":{"romaji":"NARUTO","english":"Naruto"}},
      {"id":20,"type":"ANIME","seasonYear":2002,"title":{"romaji":"NARUTO","english":null}}]}}})"));
  CHECK(ani.size() == 2);
  CHECK(ani[0].name == "Naruto" && ani[0].note == "Manga" && !ani[0].year);
  CHECK(ani[1].name == "NARUTO" && ani[1].note == "Anime" && ani[1].year == 2002);

  const auto maze = parseSearch(Provider::TvMaze, json::parse(R"([
      {"score":0.88,"show":{"id":17861,"name":"Dark","premiered":"2017-12-01"}},
      {"score":0.5,"show":{"id":2,"name":"Dark Side","premiered":null}}])"));
  CHECK(maze.size() == 2 && maze[0].id == "17861" && maze[0].year == 2017 && !maze[1].year);

  json many = json::array();
  for (int i = 0; i < 30; ++i) many.push_back({{"show", {{"id", i}, {"name", "S"}}}});
  CHECK(parseSearch(Provider::TvMaze, many).size() == 20);
  CHECK(parseSearch(Provider::SteamGridDb, json("nonsense")).empty());
  CHECK(parseSearch(Provider::AniList, json::object()).empty());
}

void testImageAnswers() {
  const auto grid = parseImages(Provider::SteamGridDb, ArtKind::Cover, json::parse(R"({"data":[
      {"id":1,"url":"https://cdn2.steamgriddb.com/grid/a.png","thumb":"https://cdn2.steamgriddb.com/thumb/a.jpg",
       "width":600,"height":900,"style":"alternate"},
      {"id":2,"url":"https://evil.example/a.png"},
      {"id":3,"url":"http://cdn2.steamgriddb.com/grid/b.png"},
      {"id":4,"url":"https://steamgriddb.com/c.png"}]})"));
  CHECK(grid.size() == 2);
  CHECK(grid[0].thumb == "https://cdn2.steamgriddb.com/thumb/a.jpg" && grid[0].width == 600 && grid[0].style == "alternate");
  CHECK(grid[1].thumb == grid[1].url);  // no thumb: the picture itself

  const auto posters = parseImages(Provider::Tmdb, ArtKind::Cover, json::parse(R"({
      "posters":[{"file_path":"/p.jpg","width":2000,"height":3000,"iso_639_1":"en"},{"file_path":"x.jpg"}],
      "backdrops":[{"file_path":"/b.jpg"}]})"));
  CHECK(posters.size() == 1);
  CHECK(posters[0].url == "https://image.tmdb.org/t/p/w780/p.jpg");
  CHECK(posters[0].thumb == "https://image.tmdb.org/t/p/w342/p.jpg" && posters[0].style == "en");
  const auto backdrops = parseImages(Provider::Tmdb, ArtKind::Wallpaper, json::parse(R"({"backdrops":[{"file_path":"/b.jpg"}]})"));
  CHECK(backdrops.size() == 1 && backdrops[0].url == "https://image.tmdb.org/t/p/w1280/b.jpg");

  const json media = json::parse(R"({"data":{"Media":{"id":1,
      "bannerImage":"https://s4.anilist.co/file/banner.jpg",
      "coverImage":{"extraLarge":"https://s4.anilist.co/file/xl.jpg","large":"https://s4.anilist.co/file/l.jpg"}}}})");
  const auto aniCover = parseImages(Provider::AniList, ArtKind::Cover, media);
  CHECK(aniCover.size() == 1 && aniCover[0].url == "https://s4.anilist.co/file/xl.jpg" &&
        aniCover[0].thumb == "https://s4.anilist.co/file/l.jpg");
  const auto aniBanner = parseImages(Provider::AniList, ArtKind::Wallpaper, media);
  CHECK(aniBanner.size() == 1 && aniBanner[0].id == "banner");
  CHECK(parseImages(Provider::AniList, ArtKind::Wallpaper,
                    json::parse(R"({"data":{"Media":{"bannerImage":"https://other.site/b.jpg"}}})"))
            .empty());

  const json maze = json::parse(R"([
      {"id":1,"type":"poster","resolutions":{"original":{"url":"https://static.tvmaze.com/o/1.jpg","width":680,"height":1000},
                                             "medium":{"url":"https://static.tvmaze.com/m/1.jpg"}}},
      {"id":2,"type":"background","resolutions":{"original":{"url":"https://static.tvmaze.com/o/2.jpg"}}},
      {"id":3,"type":"banner","resolutions":{"original":{"url":"https://static.tvmaze.com/o/3.jpg"}}},
      {"id":4,"type":"typography","resolutions":{"original":{"url":"https://static.tvmaze.com/o/4.jpg"}}}])");
  const auto mazeCovers = parseImages(Provider::TvMaze, ArtKind::Cover, maze);
  CHECK(mazeCovers.size() == 1 && mazeCovers[0].thumb == "https://static.tvmaze.com/m/1.jpg" && mazeCovers[0].height == 1000);
  const auto mazeWide = parseImages(Provider::TvMaze, ArtKind::Wallpaper, maze);
  CHECK(mazeWide.size() == 2 && mazeWide[0].style == "background" && mazeWide[1].thumb == mazeWide[1].url);
}

void testAddresses() {
  const std::vector<std::string> domains{"tvmaze.com"};
  CHECK(hostAllowed("https://static.tvmaze.com/a.jpg", domains));
  CHECK(hostAllowed("https://tvmaze.com/a.jpg", domains));
  CHECK(hostAllowed("HTTPS://Static.TVmaze.com/a.jpg", domains));
  CHECK(hostAllowed("https://static.tvmaze.com:443/a.jpg", domains));
  CHECK(!hostAllowed("http://static.tvmaze.com/a.jpg", domains));
  CHECK(!hostAllowed("https://eviltvmaze.com/a.jpg", domains));
  CHECK(!hostAllowed("https://tvmaze.com.evil.example/a.jpg", domains));
  CHECK(!hostAllowed("https://tvmaze.com@evil.example/a.jpg", domains));
  CHECK(hostAllowed("https://evil.example@tvmaze.com/a.jpg", domains));  // the real host is after the @
  CHECK(!hostAllowed("https://evil.example\\@tvmaze.com/a.jpg", domains));
  CHECK(!hostAllowed("https://evil.example#@tvmaze.com/", domains));
  CHECK(!hostAllowed("https:///a.jpg", domains));
  CHECK(!hostAllowed("https://tvmaze.com:x/a.jpg", domains));
  CHECK(!hostAllowed("https://tv maze.com/a.jpg", domains));
  CHECK(!hostAllowed("file:///etc/passwd", domains));
  CHECK(!hostAllowed("", domains));
  CHECK(downloadAllowed(Provider::Tmdb, "https://image.tmdb.org/t/p/w780/p.jpg"));
  CHECK(!downloadAllowed(Provider::Tmdb, "https://api.themoviedb.org/3/x"));
  CHECK(!downloadAllowed(Provider::SteamGridDb, "https://image.tmdb.org/t/p/w780/p.jpg"));

  CHECK(statusError(Provider::Tmdb, 200).empty());
  CHECK(statusError(Provider::Tmdb, 401) == "TMDB did not accept the API key. Check it in Settings.");
  CHECK(statusError(Provider::SteamGridDb, 429) == "SteamGridDB says: too many requests. Try again in a minute.");
  CHECK(statusError(Provider::TvMaze, 500) == "TVmaze answered with an error (500).");
  CHECK(unreachableError(Provider::AniList) == "Could not reach AniList. Check your internet connection.");
}

void testAutoCovers() {
  TempDir dir;
  const fs::path book = dir.root / "book.cbz";
  write(book, "12345");
  const std::string hash = sha1Hex("item-1");
  CHECK(autoCoverIdHash("item-1") == hash);

  const auto name = autoCoverName("item-1", book);
  CHECK(name && isAutoCoverName(*name));
  CHECK(name->rfind(hash + "-", 0) == 0);
  CHECK(name->size() > 6 && name->substr(name->size() - 6) == "-5.jpg");  // the size is the last number
  CHECK(!autoCoverName("item-1", dir.root / "missing.cbz"));

  AutoCoverStore store(dir.root / "cover-cache");
  CHECK(fs::is_directory(dir.root / "cover-cache"));

  Item item;
  item.id = "item-1";
  item.kind = ItemKind::Readable;
  item.target = utf8Of(book);
  CHECK(AutoCoverStore::wants(item));
  CHECK(store.nameFor(item) == name);
  Item chapter = item;  // a chapter of a book: the book file's stamp
  chapter.target = joinChapterTarget(utf8Of(book), "Chapter 1");
  CHECK(store.nameFor(chapter) == name);
  Item withCover = item;
  withCover.coverFile = "0123abcd-0123-4abc-8def-0123456789ab.jpg";
  CHECK(!AutoCoverStore::wants(withCover) && !store.nameFor(withCover));
  Item game = item;
  game.kind = ItemKind::Launchable;
  CHECK(!AutoCoverStore::wants(game));
  Item video = item;
  video.kind = ItemKind::Video;
  CHECK(AutoCoverStore::wants(video));
  CHECK(store.nameFor(video) == name);  // a chapter/video target is named from the video file
  Item videoWithCover = video;
  videoWithCover.coverFile = withCover.coverFile;
  CHECK(!AutoCoverStore::wants(videoWithCover));
  Item noTarget = item;
  noTarget.target.reset();
  CHECK(!AutoCoverStore::wants(noTarget));

  CHECK(!store.pathOf(*name));  // not made yet
  CHECK(store.store(*name, "JPEG"));
  CHECK(store.pathOf(*name) && fs::file_size(*store.pathOf(*name)) == 4);
  CHECK(!store.store("../evil.jpg", "JPEG"));
  CHECK(!store.store(*name, ""));
  CHECK(!store.pathOf("../library.db"));

  // A newer version of the same item's cover replaces the old one.
  const std::string newer = hash + "-1-2.jpg";
  CHECK(store.store(newer, "NEW"));
  CHECK(!store.pathOf(*name) && store.pathOf(newer));

  store.markFailed(newer);
  CHECK(store.failed(newer) && !store.failed(*name));

  // Sweep: covers of removed items and stray files go, the rest stays.
  const std::string other = sha1Hex("item-2") + "-1-2.jpg";
  CHECK(store.store(other, "OTHER"));
  write(dir.root / "cover-cache" / "stray.txt", "x");
  fs::create_directories(dir.root / "cover-cache" / "a folder");
  CHECK(store.sweep({"item-1"}) == 2);
  CHECK(store.pathOf(newer) && !store.pathOf(other));
  CHECK(!fs::exists(dir.root / "cover-cache" / "stray.txt"));
  CHECK(fs::is_directory(dir.root / "cover-cache" / "a folder"));
  CHECK(store.sweep({}) == 1);
}

}  // namespace

void testOnlineArt() {
  testSha1();
  testNamesAndText();
  testRequests();
  testSearchAnswers();
  testImageAnswers();
  testAddresses();
  testAutoCovers();
}
