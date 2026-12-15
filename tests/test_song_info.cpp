// song-info.json (shared with the Electron app) and song-stats.json (Qt app only).
#include <filesystem>
#include <fstream>
#include <random>
#include <string>

#include "check.h"
#include "rancha/song_info.h"

namespace fs = std::filesystem;

namespace {

struct SongTempDir {
  fs::path root;
  SongTempDir() {
    std::random_device rd;
    root = fs::temp_directory_path() / ("rancha-songinfo-" + std::to_string(rd()) + std::to_string(rd()));
    fs::create_directories(root);
  }
  ~SongTempDir() {
    std::error_code ec;
    fs::remove_all(root, ec);
  }
};

void writeText(const fs::path& p, const std::string& text) {
  std::ofstream out(p, std::ios::binary | std::ios::trunc);
  out << text;
}

}  // namespace

void testSongInfo() {
  using namespace rancha;

  // toSongInfo: year as text, duration to one decimal, long texts cut to 300 UTF-16 units.
  {
    MusicInfo m;
    m.ok = true;
    m.tags.title = std::string(310, 'a');
    m.tags.artist = "Artist";
    m.tags.year = 1999;
    m.tags.track = 3;
    m.durationMs = 183456;
    m.hasCover = true;
    const SongInfo s = toSongInfo(m);
    CHECK(s.title.size() == 300);
    CHECK(s.artist == "Artist");
    CHECK(s.year == "1999");
    CHECK(s.track == 3);
    CHECK(s.duration == 183.5);
    CHECK(s.hasPicture);

    MusicInfo e;
    e.tags.title = std::string(299, 'b') + "\xF0\x9F\x8E\xB5";  // the emoji needs 2 units: it does not fit
    CHECK(toSongInfo(e).title == std::string(299, 'b'));
    e.tags.title = std::string(298, 'b') + "\xF0\x9F\x8E\xB5";
    CHECK(toSongInfo(e).title.size() == 302);
  }

  // JSON round trip; empty fields are left out; wrong types are ignored.
  {
    SongInfo s;
    s.title = "T";
    s.album = "Al";
    s.year = "2001";
    s.disc = 2;
    s.duration = 61.2;
    const nlohmann::json j = songInfoToJson(s);
    CHECK(!j.contains("artist"));
    CHECK(!j.contains("hasPicture"));
    CHECK(j["year"] == "2001");
    CHECK(songInfoFromJson(j) == s);
    CHECK(songInfoToJson(SongInfo{}).empty());

    const SongInfo bad = songInfoFromJson(nlohmann::json{{"title", 5}, {"track", "x"}, {"duration", -3}, {"year", 1987}});
    CHECK(bad.title.empty());
    CHECK(bad.track == 0);
    CHECK(bad.duration == 0);
    CHECK(bad.year == "1987");
    CHECK(songInfoFromJson(nlohmann::json::array()) == SongInfo{});
  }

  // The cache reads a file once, again when its stamp changes, and keeps the Electron format.
  {
    SongTempDir dir;
    const fs::path file = dir.root / "song-info.json";
    int reads = 0;
    std::string stamp = "100-5";
    auto reader = [&](const std::string& path) {
      ++reads;
      MusicInfo m;
      m.ok = path != "/broken.mp3";
      m.tags.title = "Song " + std::to_string(reads);
      m.durationMs = 2000;
      return m;
    };
    auto stamper = [&](const std::string& path) { return path == "/missing.mp3" ? std::string() : stamp; };
    {
      SongInfoCache cache(file, reader, stamper);
      CHECK(cache.size() == 0);
      auto a = cache.lookup("id1", "/a.mp3");
      CHECK(a && a->title == "Song 1");
      CHECK(cache.dirty());
      auto again = cache.lookup("id1", "/a.mp3");
      CHECK(again && again->title == "Song 1" && reads == 1);
      stamp = "200-5";
      auto changed = cache.lookup("id1", "/a.mp3");
      CHECK(changed && changed->title == "Song 2" && reads == 2);
      CHECK(!cache.lookup("id2", "/missing.mp3"));
      CHECK(!cache.lookup("id3", "/broken.mp3"));
      cache.lookup("id4", "/b.mp3");
      CHECK(cache.size() == 2);
      cache.forget("id4");
      CHECK(cache.size() == 1);
      CHECK(cache.save());
      CHECK(!cache.dirty());
    }
    std::ifstream in(file);
    const nlohmann::json saved = nlohmann::json::parse(in);
    CHECK(saved["version"] == 1);
    CHECK(saved["songs"]["id1"]["stamp"] == "200-5");
    CHECK(saved["songs"]["id1"]["info"]["title"] == "Song 2");
    CHECK(saved["songs"]["id1"]["info"]["duration"] == 2.0);
    {
      SongInfoCache cache(file, reader, stamper);
      CHECK(cache.size() == 1);
      const int before = reads;
      auto known = cache.lookup("id1", "/a.mp3");
      CHECK(known && known->title == "Song 2" && reads == before);
      cache.sweep({"other"});
      CHECK(cache.size() == 0 && cache.dirty());
    }
    // Another version or a damaged file: an empty cache.
    writeText(file, R"({"version": 2, "songs": {"x": {"stamp": "1-1", "info": {}}}})");
    CHECK(SongInfoCache(file, reader, stamper).size() == 0);
    writeText(file, "{not json");
    CHECK(SongInfoCache(file, reader, stamper).size() == 0);
    writeText(file, R"({"version": 1, "lyricTags": 2, "songs": {"x": {"stamp": 5, "info": {}}, "y": {"stamp": "1-1", "info": {}}}})");
    CHECK(SongInfoCache(file, reader, stamper).size() == 1);
    // A cache from before the lyric flags: read the tags again.
    writeText(file, R"({"version": 1, "songs": {"y": {"stamp": "1-1", "info": {}}}})");
    CHECK(SongInfoCache(file, reader, stamper).size() == 0);
    // Lyric flags from before LYRICS:<desc> / UNSYNCEDLYRICS were read: read the tags again.
    writeText(file, R"({"version": 1, "lyricTags": true, "songs": {"y": {"stamp": "1-1", "info": {}}}})");
    CHECK(SongInfoCache(file, reader, stamper).size() == 0);

    // fileStamp on a real file: "<ms>-<size>".
    const fs::path song = dir.root / "x.mp3";
    writeText(song, "12345");
    const std::string st = fileStamp(song.string());
    CHECK(st.size() > 2 && st.ends_with("-5"));
    CHECK(fileStamp((dir.root / "none.mp3").string()).empty());
    CHECK(fileStamp(dir.root.string()).empty());  // a folder is not a song
  }

  // Play count, last played and rating.
  {
    CHECK(!countsAsPlayed(0, 100));
    CHECK(!countsAsPlayed(49, 100));
    CHECK(countsAsPlayed(50, 100));
    CHECK(countsAsPlayed(240, 3600));
    CHECK(!countsAsPlayed(100, 0));
    CHECK(clampRating(-1) == 0 && clampRating(9) == 5 && clampRating(3) == 3);

    SongTempDir dir;
    const fs::path file = dir.root / "song-stats.json";
    {
      SongStatsStore store(file);
      CHECK(store.get("a") == SongStats{});
      store.recordPlay("a", 1000);
      store.recordPlay("a", 2000);
      store.recordPlay("", 3000);  // a file outside the library has no stats
      store.setRating("b", 7);
      CHECK(store.get("a").playCount == 2 && store.get("a").lastPlayedMs == 2000);
      CHECK(store.get("b").rating == 5);
      store.setRating("c", 2);
      store.setRating("c", 0);  // back to nothing: the entry goes
      CHECK(store.save());
    }
    {
      SongStatsStore store(file);
      CHECK(store.get("a").playCount == 2);
      CHECK(store.get("b").rating == 5);
      CHECK(store.get("c") == SongStats{});
      CHECK(!store.dirty());
      store.sweep({"a"});
      CHECK(store.get("b") == SongStats{} && store.dirty());
    }
    writeText(file, R"({"songs": {"a": {"plays": "x", "rating": 12, "lastPlayed": -4}}})");
    const SongStats odd = SongStatsStore(file).get("a");
    CHECK(odd.playCount == 0 && odd.rating == 5 && odd.lastPlayedMs == 0);
  }
}
