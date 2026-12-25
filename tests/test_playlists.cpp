// Playlists of the Music page: the JSON file, names and ids, editing one playlist.
#include <filesystem>
#include <string>
#include <vector>

#include "check.h"
#include "rancha/playlists.h"

void testPlaylists() {
  using rancha::Playlist;

  // JSON round trip; a song written twice (an old file) is kept once.
  std::vector<Playlist> lists = {{"pl-1", "Road trip", {"a", "b"}, {"/music/rock", "/music/jazz"}}, {"pl-2", "Empty", {}, {}}};
  CHECK(rancha::playlistsFromJson(rancha::playlistsToJson(lists)) == lists);
  const auto deduped = rancha::playlistsFromJson(R"({"playlists":[{"id":"p","items":["a","b","a","","b"],"folders":[" /m/a ","/m/a","","/m/b"]}]})");
  CHECK(deduped.size() == 1);
  if (deduped.size() == 1) {
    CHECK((deduped[0].items == std::vector<std::string>{"a", "b"}));
    CHECK((deduped[0].folders == std::vector<std::string>{"/m/a", "/m/b"}));
  }

  // Broken or odd bodies.
  {
    // Version-1 files: a folder copied onto manual playlists is kept only on its real source.
    std::vector<Playlist> legacy = {{"pl-1", "Music", {"a"}, {"/media/Music"}},
                                    {"pl-2", "Chill", {"a"}, {"/media/Music"}},
                                    {"pl-3", "Mix", {"b"}, {"/media/Music"}}};
    rancha::migrateLegacyFolderSources(legacy);
    CHECK(legacy[0].folders.size() == 1 && legacy[1].folders.empty() && legacy[2].folders.empty());
  }
  CHECK(rancha::playlistsFromJson("").empty());
  CHECK(rancha::playlistsFromJson("nope").empty());
  CHECK(rancha::playlistsFromJson("[]").empty());
  CHECK(rancha::playlistsFromJson(R"({"playlists":{}})").empty());
  const auto odd = rancha::playlistsFromJson(R"({"playlists":[
    {"name":"no id"}, {"id":"  "}, {"id":"x","name":"  ","items":["s",5,"","t"]}, {"id":"x","name":"dup"}, 7]})");
  CHECK(odd.size() == 1);
  if (odd.size() == 1) {
    CHECK(odd[0].id == "x");
    CHECK(odd[0].name == "Playlist");
    CHECK((odd[0].items == std::vector<std::string>{"s", "t"}));
  }

  // File: missing gives none, save then load.
  const std::filesystem::path dir = std::filesystem::path("test_playlists_tmp");
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
  CHECK(rancha::loadPlaylists(dir / "playlists.json").empty());
  CHECK(rancha::savePlaylists(dir / "playlists.json", lists));
  CHECK(rancha::loadPlaylists(dir / "playlists.json") == lists);
  CHECK(!std::filesystem::exists(dir / "playlists.json.tmp"));
  std::filesystem::remove_all(dir, ec);

  // Ids and names.
  const std::string id = rancha::newPlaylistId(lists, 0xabc);
  CHECK(id == "pl-000000000abc");
  std::vector<Playlist> taken = {{"pl-000000000abc", "Playlist", {}}, {"pl-000000000abd", "playlist 2", {}}};
  CHECK(rancha::newPlaylistId(taken, 0xabc) == "pl-000000000abe");
  CHECK(rancha::uniquePlaylistName({}, "") == "Playlist");
  CHECK(rancha::uniquePlaylistName(taken, "PLAYLIST") == "PLAYLIST 3");
  CHECK(rancha::uniquePlaylistName(taken, " Chill ") == "Chill");
  CHECK(rancha::findPlaylist(taken, "pl-000000000abd") == 1);
  CHECK(rancha::findPlaylist(taken, "nope") == -1);

  // Editing.
  Playlist p{"pl", "P", {"a", "b", "c"}};
  rancha::insertSongs(p, {"x", "", "y"}, 1);
  CHECK((p.items == std::vector<std::string>{"a", "x", "y", "b", "c"}));
  rancha::insertSongs(p, {"z"}, -1);
  rancha::insertSongs(p, {"w"}, 99);
  CHECK((p.items == std::vector<std::string>{"a", "x", "y", "b", "c", "z", "w"}));
  rancha::removeSongsAt(p, {6, 1, 1, -3, 40});
  CHECK((p.items == std::vector<std::string>{"a", "y", "b", "c", "z"}));
  rancha::moveSong(p, 0, 4);
  CHECK((p.items == std::vector<std::string>{"y", "b", "c", "z", "a"}));
  rancha::moveSong(p, 4, 0);
  rancha::moveSong(p, 0, 9);  // out of range: nothing
  CHECK((p.items == std::vector<std::string>{"a", "y", "b", "c", "z"}));
  rancha::insertSongs(p, {"a"}, -1);  // already there: nothing added
  CHECK((p.items == std::vector<std::string>{"a", "y", "b", "c", "z"}));
  rancha::insertSongs(p, {"n", "y", "n", ""}, 0);  // only the new song is added
  CHECK((p.items == std::vector<std::string>{"n", "a", "y", "b", "c", "z"}));
  CHECK(rancha::forgetSongs(p, {"a", "c", "none"}) == 2);
  CHECK((p.items == std::vector<std::string>{"n", "y", "b", "z"}));
}
