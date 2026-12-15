// Tests for the Steam library scan (core/src/steam_library.cpp): VDF files, where Steam is, libraries, games, covers
// and the steam:// links.
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "rancha/steam_library.h"

namespace steam = rancha::steam;

namespace {

/// A file system in memory. A link maps one folder onto another, like a symlink.
struct FakeFs {
  std::set<std::string> dirs;
  std::map<std::string, std::string> files;               // path -> text
  std::vector<std::pair<std::string, std::string>> links;  // link -> target

  void dir(const std::string& path) {
    std::string p = path;
    while (!p.empty()) {
      dirs.insert(p);
      const auto slash = p.rfind('/');
      if (slash == std::string::npos || slash == 0) break;
      p = p.substr(0, slash);
    }
  }
  void file(const std::string& path, std::string text) {
    dir(path.substr(0, path.rfind('/')));
    files[path] = std::move(text);
  }
  std::string resolve(const std::string& path) const {
    for (const auto& [link, target] : links) {
      if (path == link) return target;
      if (path.rfind(link + "/", 0) == 0) return target + path.substr(link.size());
    }
    return path;
  }
  std::vector<std::string> children(const std::string& folder, bool wantDirs) const {
    const std::string prefix = resolve(folder) + "/";
    std::vector<std::string> out;
    const auto take = [&](const std::string& path) {
      if (path.rfind(prefix, 0) != 0) return;
      const std::string rest = path.substr(prefix.size());
      if (!rest.empty() && rest.find('/') == std::string::npos) out.push_back(rest);
    };
    if (wantDirs) {
      for (const std::string& d : dirs) take(d);
    } else {
      for (const auto& [path, text] : files) take(path);
    }
    return out;
  }
  steam::SteamFs api() const {
    steam::SteamFs fs;
    fs.isDir = [this](const std::string& p) { return dirs.count(resolve(p)) > 0; };
    fs.files = [this](const std::string& p) { return children(p, false); };
    fs.folders = [this](const std::string& p) { return children(p, true); };
    fs.readText = [this](const std::string& p) -> std::optional<std::string> {
      const auto it = files.find(resolve(p));
      if (it == files.end()) return std::nullopt;
      return it->second;
    };
    fs.canonical = [this](const std::string& p) { return resolve(p); };
    return fs;
  }
};

std::string manifest(const std::string& id, const std::string& name, const std::string& dir,
                     const std::string& flags = "4") {
  return "\"AppState\"\n{\n  \"appid\"  \"" + id + "\"\n  \"name\"  \"" + name + "\"\n  \"StateFlags\"  \"" + flags +
         "\"\n  \"installdir\"  \"" + dir + "\"\n  \"SizeOnDisk\"  \"1234\"\n  \"LastUpdated\"  \"1700000000\"\n}\n";
}

void testVdf() {
  const steam::Vdf doc = steam::parseVdf(
      "// a comment\n\"Root\"\n{\n  \"Key\"  \"value\"\n  \"Inner\" { \"a\" \"1\" }\n  \"Quote\" \"say \\\"hi\\\"\"\n}\n");
  CHECK(doc.isObject);
  const steam::Vdf* root = doc.get("root");  // keys ignore case
  CHECK(root != nullptr);
  if (!root) return;
  CHECK(root->isObject);
  CHECK(root->value("KEY") && *root->value("KEY") == "value");
  CHECK(root->value("Inner") == nullptr);  // an object, not a value
  CHECK(root->get("Inner") && root->get("Inner")->value("a") && *root->get("Inner")->value("a") == "1");
  CHECK(root->value("Quote") && *root->value("Quote") == "say \"hi\"");
  CHECK(root->get("missing") == nullptr);
  // Broken input does not crash and keeps what it could read.
  const steam::Vdf broken = steam::parseVdf("\"A\" { \"b\" \"c\"");
  CHECK(broken.get("A") && broken.get("A")->value("b") && *broken.get("A")->value("b") == "c");
  CHECK(steam::parseVdf("").children.empty());
}

void testWindowsPaths() {
  CHECK(steam::normalizeWindowsPath("D:/Steam/") == std::optional<std::string>("D:\\Steam"));
  CHECK(steam::normalizeWindowsPath("D:") == std::optional<std::string>("D:\\"));
  CHECK(!steam::normalizeWindowsPath(""));
  CHECK(!steam::normalizeWindowsPath("   "));

  const auto list = steam::windowsSteamCandidates({"c:/program files (x86)/steam", ""}, "C:\\Program Files (x86)",
                                                  "C:\\Program Files");
  CHECK(list.size() == 2);  // the registry value and Program Files (x86) are the same folder
  if (list.size() == 2) {
    CHECK(list[0] == "c:\\program files (x86)\\steam");
    CHECK(list[1] == "C:\\Program Files\\Steam");
  }
  CHECK(!steam::windowsSteamCandidates({}, "", "").empty());  // falls back to the usual place
}

void testInstallsAndLibraries() {
  FakeFs fake;
  fake.dir("/home/u/.local/share/Steam/steamapps");
  fake.links.push_back({"/home/u/.steam/steam", "/home/u/.local/share/Steam"});
  fake.dir("/home/u/.var/app/com.valvesoftware.Steam");  // no steamapps: not a Steam
  fake.dir("/mnt/games/SteamLibrary/steamapps");
  fake.dir("/mnt/old/steamapps");
  fake.file("/home/u/.local/share/Steam/steamapps/libraryfolders.vdf",
            "\"libraryfolders\"\n{\n \"0\" { \"path\" \"/home/u/.local/share/Steam\" }\n"
            " \"1\" { \"path\" \"/mnt/games/SteamLibrary\" }\n \"2\" { \"path\" \"/mnt/gone\" }\n}\n");
  fake.file("/home/u/.local/share/Steam/config/config.vdf",
            "\"InstallConfigStore\" { \"Software\" { \"Valve\" { \"Steam\" {"
            " \"BaseInstallFolder_1\" \"/mnt/old\" } } } }");
  const auto fs = fake.api();

  const auto installs = steam::steamInstalls(
      {"/home/u/.steam/steam", "/home/u/.local/share/Steam", "/home/u/.var/app/com.valvesoftware.Steam", "/nowhere"}, fs);
  CHECK(installs.size() == 1);  // the link and its target count once

  const auto libraries = steam::steamLibraries(installs, fs);
  const std::set<std::string> got(libraries.begin(), libraries.end());
  CHECK(libraries.size() == 3);
  CHECK(got.count("/mnt/games/SteamLibrary") == 1);
  CHECK(got.count("/mnt/old") == 1);
  CHECK(got.count("/mnt/gone") == 0);  // no steamapps folder
}

void testManifests() {
  const auto game = steam::parseManifest(manifest("620", "Portal 2", "Portal 2"), "/lib");
  CHECK(game.has_value());
  if (game) {
    CHECK(game->appId == "620");
    CHECK(game->name == "Portal 2");
    CHECK(game->installPath == "/lib/steamapps/common/Portal 2");
    CHECK(game->sizeOnDisk == 1234);
    CHECK(game->lastUpdated == std::optional<std::int64_t>(1700000000));
  }
  CHECK(steam::parseManifest(manifest("620", "Portal 2", "Portal 2", "6"), "/lib"));      // updating: still installed
  CHECK(!steam::parseManifest(manifest("620", "Portal 2", "Portal 2", "1026"), "/lib"));  // not fully installed
  CHECK(!steam::parseManifest(manifest("1493710", "Proton Experimental", "Proton - Experimental"), "/lib"));
  CHECK(!steam::parseManifest(manifest("228980", "Steamworks Common Redistributables", "Steamworks Shared"), "/lib"));
  CHECK(!steam::parseManifest(manifest("620", "Portal 2", "../../etc"), "/lib"));  // leaves steamapps/common
  CHECK(!steam::parseManifest(manifest("620", "Portal 2", ".."), "/lib"));
  CHECK(!steam::parseManifest(manifest("abc", "Portal 2", "Portal 2"), "/lib"));
  CHECK(!steam::parseManifest("garbage", "/lib"));

  CHECK(steam::isSteamTool("1628350", "Steam Linux Runtime 3.0 (sniper)"));
  CHECK(steam::isSteamTool("1", "Proton 9.0"));
  CHECK(!steam::isSteamTool("620", "Portal 2"));
}

void testInstalledGames() {
  FakeFs fake;
  fake.file("/a/steamapps/appmanifest_620.acf", manifest("620", "portal 2", "Portal 2"));
  fake.file("/a/steamapps/appmanifest_400.acf", manifest("400", "Portal", "Portal"));
  fake.file("/a/steamapps/appmanifest_228980.acf", manifest("228980", "Steamworks Common Redistributables", "S"));
  fake.file("/a/steamapps/libraryfolders.vdf", "\"libraryfolders\" {}");
  // 70 moved to /b half way: /a still has its manifest but only /b has the folder.
  fake.file("/a/steamapps/appmanifest_70.acf", manifest("70", "Half-Life", "Half-Life"));
  fake.file("/b/steamapps/appmanifest_70.acf", manifest("70", "Half-Life", "Half-Life"));
  fake.dir("/b/steamapps/common/Half-Life");
  const auto games = steam::installedGames({"/a", "/b"}, fake.api());
  CHECK(games.size() == 3);
  if (games.size() == 3) {
    CHECK(games[0].name == "Half-Life");
    CHECK(games[0].installPath == "/b/steamapps/common/Half-Life");
    CHECK(games[1].name == "Portal");
    CHECK(games[2].name == "portal 2");  // sorted without regard to case
  }
}

void testCovers() {
  FakeFs fake;
  fake.file("/s1/appcache/librarycache/620/library_capsule.jpg", "x");
  fake.file("/s2/appcache/librarycache/620/abc123/library_600x900.jpg", "x");
  fake.file("/s1/appcache/librarycache/400/header.jpg", "x");
  const auto fs = fake.api();
  CHECK(steam::cachedCover({"/s1", "/s2"}, "620", fs) ==
        std::optional<std::string>("/s2/appcache/librarycache/620/abc123/library_600x900.jpg"));  // best size first
  CHECK(steam::cachedCover({"/s1"}, "620", fs) ==
        std::optional<std::string>("/s1/appcache/librarycache/620/library_capsule.jpg"));
  CHECK(!steam::cachedCover({"/s1"}, "400", fs));
  CHECK(!steam::cachedCover({"/s1"}, "../620", fs));
}

void testLinks() {
  CHECK(steam::gameLink("620") == "steam://rungameid/620");
  CHECK(steam::appIdOfLink("steam://rungameid/620") == std::optional<std::string>("620"));
  CHECK(steam::appIdOfLink(steam::gameLink("1091500")) == std::optional<std::string>("1091500"));
  CHECK(!steam::appIdOfLink("steam://run/620"));
  CHECK(!steam::appIdOfLink("/home/u/game.exe"));
  CHECK(!steam::appIdOfLink("steam://rungameid/abc"));
}

}  // namespace

void testSteamLibrary() {
  testVdf();
  testWindowsPaths();
  testInstallsAndLibraries();
  testManifests();
  testInstalledGames();
  testCovers();
  testLinks();
}
