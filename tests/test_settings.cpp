// Tests for the settings port (core/src/settings.cpp): the same rules as sanitizeSettings,
// sanitizeEmulators and SettingsStore in the Electron app.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <string>
#include <vector>

#include "check.h"
#include "rancha/settings.h"

namespace fs = std::filesystem;
using nlohmann::json;
using rancha::Settings;
using rancha::sanitizeSettings;

namespace {

fs::path freshFolder() {
  std::random_device device;
  const auto folder = fs::temp_directory_path() / ("rancha-settings-test-" + std::to_string(device()));
  fs::remove_all(folder);
  fs::create_directories(folder);
  return folder;
}

std::string readAll(const fs::path& file) {
  std::ifstream in(file, std::ios::binary);
  return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

void writeAll(const fs::path& file, const std::string& text) {
  std::ofstream out(file, std::ios::binary | std::ios::trunc);
  out << text;
}

void testDefaultsAndGarbage() {
  const Settings defaults;
  CHECK(sanitizeSettings(json(nullptr)) == defaults);
  CHECK(sanitizeSettings(json::array({1, 2})) == defaults);
  CHECK(sanitizeSettings(json("text")) == defaults);
  CHECK(sanitizeSettings(json::object()) == defaults);
  CHECK(defaults.musicColumns == (std::vector<std::string>{"cover", "title", "artist", "album", "duration", "lyrics"}));
  CHECK(sanitizeSettings(json{{"musicColumns", {"plays", "lyrics", "title"}}}).musicColumns ==
        (std::vector<std::string>{"title", "lyrics", "plays"}));
  CHECK(defaults.musicSort.column == "title" && !defaults.musicSort.desc);
  // Every field wrong: everything stays at its default.
  const json bad = {{"theme", "purple"}, {"accent", "#12345"}, {"cardSize", "big"}, {"viewMode", 3},
                    {"sidebarCollapsed", 1}, {"uiScale", nullptr}, {"emulators", "x"}, {"musicSort", nullptr},
                    {"musicColumns", "title"}, {"musicColumnWidths", json::array()}, {"steamGridDbKey", "has space"},
                    {"tmdbKey", "bad!"}};
  CHECK(sanitizeSettings(bad) == defaults);
}

void testValues() {
  const json input = {{"theme", "airy"}, {"accent", "#ABCDEF"}, {"cardSize", 999}, {"uiScale", 79.6},
                      {"musicVolume", -3}, {"musicQueueWidth", 300.5}, {"musicNowWidth", 10},
                      {"sort", "nameDesc"}, {"readerDirection", "rtl"}, {"musicRepeat", "one"},
                      {"steamGridDbKey", "  abc123  "}, {"tmdbKey", " eyJ.a_b-c "}};
  const Settings s = sanitizeSettings(input);
  CHECK(s.theme == "light");  // the old Airy theme becomes the new Light
  CHECK(s.accent == "#abcdef");  // lower case
  CHECK(s.cardSize == 260);      // kept inside the range
  CHECK(s.uiScale == 80);        // 79.6 rounds to 80
  CHECK(s.musicVolume == 0);
  CHECK(s.musicQueueWidth == 301);  // Math.round(300.5) = 301
  CHECK(s.musicNowWidth == 260);
  CHECK(s.sort == "nameDesc");
  CHECK(s.readerDirection == "rtl");
  CHECK(s.musicRepeat == "one");
  CHECK(s.steamGridDbKey == "abc123");  // trimmed
  CHECK(s.tmdbKey == "eyJ.a_b-c");

  // Built-in / external video player choice and the SubDL key.
  const Settings videoDefaults;
  CHECK(videoDefaults.videoPlayerChoice == "ask");
  CHECK(videoDefaults.videoExternalArgs == "\"{path}\"");
  const json videoInput = {{"videoPlayerChoice", "builtin"}, {"videoExternalPlayer", "  /usr/bin/mpv  "},
                           {"videoExternalArgs", "\"--fullscreen\" \"{path}\""},
                           {"subdlApiKey", "  abc123-key  "}};
  const Settings v = sanitizeSettings(videoInput);
  CHECK(v.videoPlayerChoice == "builtin");
  CHECK(v.videoExternalPlayer == "/usr/bin/mpv");
  CHECK(v.videoExternalArgs == "\"--fullscreen\" \"{path}\"");
  CHECK(v.subdlApiKey == "abc123-key");
  CHECK(sanitizeSettings(json{{"videoPlayerChoice", "mpc"}}).videoPlayerChoice == "ask");
  // Removed OpenSubtitles fields from older settings files are dropped.
  CHECK(!rancha::toJson(sanitizeSettings(json{{"openSubtitlesUsername", "old"}, {"openSubtitlesPassword", "old"}})).contains("openSubtitlesUsername"));
  CHECK(sanitizeSettings(json{{"videoExternalPlayer", std::string(501, 'a')}}).videoExternalPlayer.empty());
  CHECK(sanitizeSettings(json{{"subdlApiKey", "line\nbreak"}}).subdlApiKey.empty());
  CHECK(sanitizeSettings(json{{"steamGridDbKey", std::string(81, 'a')}}).steamGridDbKey.empty());  // too long
  CHECK(sanitizeSettings(json{{"steamGridDbKey", std::string(80, 'a')}}).steamGridDbKey.size() == 80);
  // A missing value keeps the BASE value, not the default.
  Settings base;
  base.theme = "light";
  CHECK(sanitizeSettings(json{{"theme", "nope"}}, base).theme == "light");

  // Accent color style and the saved custom accent colors.
  CHECK(sanitizeSettings(json{{"colorStyle", "flat"}}).colorStyle == "flat");
  CHECK(sanitizeSettings(json{{"colorStyle", "rainbow"}}).colorStyle == "gradient");
  const Settings accents = sanitizeSettings(json{{"customAccents", {"#AABBCC", "red", "#aabbcc", 5, "#112233"}}});
  CHECK(accents.customAccents == (std::vector<std::string>{"#aabbcc", "#112233"}));
  CHECK(sanitizeSettings(json{{"customAccents", "x"}}).customAccents.empty());
  std::vector<std::string> many;
  for (int i = 0; i < 40; ++i) {
    char color[8];
    std::snprintf(color, sizeof(color), "#%06x", i);
    many.emplace_back(color);
  }
  CHECK(sanitizeSettings(json{{"customAccents", many}}).customAccents.size() == rancha::kMaxCustomAccents);

  // Theme packs: old files (only "theme") become the Rancha pack's variant; new files carry both fields.
  CHECK(Settings{}.themePack == "rancha" && Settings{}.themeVariant == "dark");
  {
    const Settings old = sanitizeSettings(json{{"theme", "light"}});
    CHECK(old.theme == "light" && old.themePack == "rancha" && old.themeVariant == "light");
    const Settings oldAiry = sanitizeSettings(json{{"theme", "airy"}});
    CHECK(oldAiry.theme == "light" && oldAiry.themePack == "rancha" && oldAiry.themeVariant == "light");
    const Settings fresh = sanitizeSettings(json{{"themePack", "catppuccin"}, {"themeVariant", "mocha"}});
    CHECK(fresh.themePack == "catppuccin" && fresh.themeVariant == "mocha");
    CHECK(sanitizeSettings(json{{"themePack", "Bad Pack"}}).themePack == "rancha");
    CHECK(sanitizeSettings(json{{"themePack", "../x"}}).themePack == "rancha");
    CHECK(sanitizeSettings(json{{"themePack", 3}}).themePack == "rancha");
    CHECK(sanitizeSettings(json{{"themeVariant", "Mocha"}}).themeVariant == "dark");
    Settings withBase;
    withBase.themePack = "aurora";
    withBase.themeVariant = "night";
    CHECK(sanitizeSettings(json{{"themeVariant", "BAD"}}, withBase).themeVariant == "night");
    CHECK(sanitizeSettings(json{{"accent", "#ffffff"}}, withBase).themePack == "aurora");
    CHECK(sanitizeSettings(json{{"themePack", "other"}, {"themeVariant", "day"}}, withBase).themePack == "other");
    CHECK(sanitizeSettings(json{{"themePack", "other"}, {"themeVariant", "day"}}, withBase).themeVariant == "day");
    // System default theme mode.
    CHECK(!Settings{}.themeFollowSystem);
    CHECK(sanitizeSettings(json{{"themeFollowSystem", true}}).themeFollowSystem);
    CHECK(!sanitizeSettings(json{{"themeFollowSystem", false}}, Settings{}).themeFollowSystem);
    CHECK(!sanitizeSettings(json{{"themeFollowSystem", "yes"}}).themeFollowSystem);
    Settings followBase;
    followBase.themeFollowSystem = true;
    CHECK(sanitizeSettings(json{{"themeFollowSystem", "nope"}}, followBase).themeFollowSystem);
    const Settings follow = sanitizeSettings(json{{"themeFollowSystem", true}});
    // Saved and read back unchanged
    CHECK(sanitizeSettings(json::parse(toJson(follow).dump())) == follow);
    CHECK(toJson(follow).dump(2).find("\"themeFollowSystem\": true") != std::string::npos);
    CHECK(sanitizeSettings(json::parse(toJson(fresh).dump())) == fresh);
    CHECK(toJson(fresh).dump(2).find("\"themePack\": \"catppuccin\"") != std::string::npos);
    CHECK(toJson(fresh).dump(2).find("\"themeVariant\": \"mocha\"") != std::string::npos);
  }
  // Tray and startup settings: valid booleans, anything else keeps the default or base.
  CHECK(Settings{}.closeToTray && !Settings{}.minimizeToTray && !Settings{}.startInTray &&
        !Settings{}.startWithSystem && Settings{}.showTrayIcon);
  {
    const Settings tray = sanitizeSettings(json{{"closeToTray", false}, {"minimizeToTray", true},
                                                {"startInTray", true}, {"startWithSystem", true},
                                                {"showTrayIcon", false}});
    CHECK(!tray.closeToTray && tray.minimizeToTray && tray.startInTray && tray.startWithSystem && !tray.showTrayIcon);
    CHECK(sanitizeSettings(json{{"closeToTray", "no"}, {"minimizeToTray", 1}, {"showTrayIcon", nullptr}}) == Settings{});
    Settings trayBase;
    trayBase.closeToTray = false;
    trayBase.minimizeToTray = true;
    CHECK(!sanitizeSettings(json{{"closeToTray", "nope"}}, trayBase).closeToTray);
    CHECK(sanitizeSettings(json{{"minimizeToTray", "nope"}}, trayBase).minimizeToTray);
    CHECK(sanitizeSettings(json::parse(toJson(tray).dump())) == tray);
    CHECK(toJson(tray).dump(2).find("\"closeToTray\": false") != std::string::npos);
    CHECK(toJson(tray).dump(2).find("\"startWithSystem\": true") != std::string::npos);
  }
  // Hidden built-in sidebar sections: only the five main ids, each once; an empty array stays empty.
  CHECK(Settings{}.sidebarHiddenSections.empty());
  CHECK(sanitizeSettings(json{{"sidebarHiddenSections", {"games", "apps", "games", "nope", 5}}}).sidebarHiddenSections ==
        (std::vector<std::string>{"games", "apps"}));
  CHECK(sanitizeSettings(json{{"sidebarHiddenSections", json::array()}}).sidebarHiddenSections.empty());
  Settings hiddenBase;
  hiddenBase.sidebarHiddenSections = {"music"};
  CHECK(sanitizeSettings(json{{"sidebarHiddenSections", "bad"}}, hiddenBase).sidebarHiddenSections ==
        (std::vector<std::string>{"music"}));
  const Settings hidden = sanitizeSettings(json{{"sidebarHiddenSections", {"reading", "video"}}});
  CHECK(sanitizeSettings(json::parse(rancha::toJson(hidden).dump())) == hidden);

  // Starting minimized and desktop notifications (R10).
  CHECK(!Settings{}.startMinimized && Settings{}.musicTrackNotifications && Settings{}.gameEndNotifications);
  {
    const Settings s = sanitizeSettings(json{{"startMinimized", true}, {"musicTrackNotifications", false},
                                             {"gameEndNotifications", false}});
    CHECK(s.startMinimized && !s.musicTrackNotifications && !s.gameEndNotifications);
    CHECK(sanitizeSettings(json{{"startMinimized", "yes"}, {"musicTrackNotifications", 0},
                                {"gameEndNotifications", nullptr}}) == Settings{});
    CHECK(sanitizeSettings(json::parse(toJson(s).dump())) == s);
    CHECK(toJson(s).dump(2).find("\"musicTrackNotifications\": false") != std::string::npos);
    CHECK(toJson(s).dump(2).find("\"startMinimized\": true") != std::string::npos);
  }
}

void testMusicFields() {
  // Columns: known only, once, in the fixed order; the title is put first when missing.
  CHECK(sanitizeSettings(json{{"musicColumns", {"duration", "artist", "x", "artist"}}}).musicColumns ==
        (std::vector<std::string>{"title", "artist", "duration"}));
  CHECK(sanitizeSettings(json{{"musicColumns", {"tags", "title", "cover"}}}).musicColumns ==
        (std::vector<std::string>{"cover", "title", "tags"}));
  CHECK(sanitizeSettings(json{{"musicColumns", json::array()}}).musicColumns == (std::vector<std::string>{"title"}));
  // Sort: the picture cannot be sorted, null (old file) gives the fallback, desc only when exactly true.
  CHECK(sanitizeSettings(json{{"musicSort", {{"column", "cover"}, {"desc", true}}}}).musicSort.column == "title");
  CHECK(sanitizeSettings(json{{"musicSort", {{"column", "genre"}, {"desc", true}}}}).musicSort ==
        (rancha::MusicSort{"genre", true}));
  CHECK(sanitizeSettings(json{{"musicSort", {{"column", "genre"}, {"desc", 1}}}}).musicSort ==
        (rancha::MusicSort{"genre", false}));
  // Removed columns (year, track, disc): never kept in the shown columns, widths or sort.
  CHECK(sanitizeSettings(json{{"musicColumns", {"year", "track", "disc", "title"}}}).musicColumns ==
        (std::vector<std::string>{"title"}));
  CHECK(sanitizeSettings(json{{"musicSort", {{"column", "year"}, {"desc", true}}}}).musicSort ==
        rancha::MusicSort{});
  // Widths: resizable known columns only, rounded and kept inside 40..800.
  const auto widths = sanitizeSettings(json{{"musicColumnWidths",
                                             {{"artist", 10}, {"album", 900}, {"genre", 99.5}, {"title", 300},
                                              {"cover", 50}, {"nope", 100}, {"duration", "wide"}}}})
                          .musicColumnWidths;
  CHECK(widths == (std::map<std::string, int>{{"artist", 40}, {"album", 800}, {"title", 300}, {"genre", 100}}));

  // Playback and lyrics (Qt app only, R11).
  const Settings d;
  CHECK(d.musicReplayGain == "track");
  CHECK(d.musicGapless);
  CHECK(d.musicCrossfade == 0);
  CHECK(d.musicLyricSources == (std::vector<std::string>{"local", "lrclib", "lrcmux", "lyricsovh"}));
  CHECK(!d.musicLyricsAutoFetch && d.musicWatchFolders);
  const Settings m = sanitizeSettings(json{{"musicReplayGain", "album"}, {"musicGapless", false}, {"musicCrossfade", 20},
                                           {"musicLyricSources", {"lrclib", "nope", "local", "lrclib", 3}},
                                           {"musicLyricsAutoFetch", false}, {"musicWatchFolders", false}});
  CHECK(m.musicReplayGain == "album");
  CHECK(!m.musicGapless);
  CHECK(m.musicCrossfade == 12);
  CHECK(m.musicLyricSources == (std::vector<std::string>{"lrclib", "local"}));
  CHECK(!m.musicLyricsAutoFetch && !m.musicWatchFolders);
  CHECK(sanitizeSettings(json{{"musicReplayGain", "loud"}}).musicReplayGain == "track");
  CHECK(d.musicRowHeight == 44 && d.musicRowStripes);
  CHECK(d.bigPictureShowLyrics && d.miniPlayerOn);
  CHECK(!d.musicPlayerHidden);
  CHECK(sanitizeSettings(json{{"musicPlayerHidden", true}}).musicPlayerHidden);
  CHECK(sanitizeSettings(json{{"musicPlayerHidden", "yes"}}) == Settings{});
  CHECK(toJson(d).dump().find("\"musicPlayerHidden\":false") != std::string::npos);
  {
    const Settings bp = sanitizeSettings(json{{"bigPictureShowLyrics", false}, {"miniPlayerOn", true}});
    CHECK(!bp.bigPictureShowLyrics && bp.miniPlayerOn);
    CHECK(sanitizeSettings(json{{"bigPictureShowLyrics", "no"}, {"miniPlayerOn", 1}}) == Settings{});
    CHECK(sanitizeSettings(json::parse(toJson(bp).dump())) == bp);
    CHECK(toJson(bp).dump().find("\"miniPlayerOn\":true") != std::string::npos);
  }
  CHECK(d.musicLyricSize == "medium");
  CHECK(sanitizeSettings(json{{"musicLyricSize", "large"}}).musicLyricSize == "large");
  CHECK(sanitizeSettings(json{{"musicLyricSize", "huge"}}).musicLyricSize == "medium");
  CHECK(sanitizeSettings(json{{"musicRowHeight", 500}}).musicRowHeight == 96);
  CHECK(sanitizeSettings(json{{"musicRowHeight", 3}}).musicRowHeight == 24);
  CHECK(!sanitizeSettings(json{{"musicRowStripes", false}}).musicRowStripes);
  CHECK(sanitizeSettings(json{{"musicCrossfade", -4}}).musicCrossfade == 0);
  CHECK(sanitizeSettings(json{{"musicLyricSources", json::array()}}).musicLyricSources.empty());  // all off
  CHECK(sanitizeSettings(json{{"musicLyricSources", "lrclib"}}).musicLyricSources == d.musicLyricSources);
  // Written to the file and read back unchanged.
  CHECK(sanitizeSettings(json::parse(toJson(m).dump())) == m);

  // Page turn (Qt app only, R6).
  CHECK(d.readerPageTurn == "full" && d.readerPageTurnSpeed == "normal" && !d.readerPageTurnEffects);
  const Settings turn = sanitizeSettings(json{{"readerPageTurn", "subtle"}, {"readerPageTurnSpeed", "fast"},
                                              {"readerPageTurnEffects", false}});
  CHECK(turn.readerPageTurn == "subtle" && turn.readerPageTurnSpeed == "fast" && !turn.readerPageTurnEffects);
  CHECK(sanitizeSettings(json{{"readerPageTurn", "wild"}}).readerPageTurn == "full");
  CHECK(sanitizeSettings(json{{"readerPageTurnSpeed", 3}}).readerPageTurnSpeed == "normal");
  CHECK(sanitizeSettings(json{{"readerPageTurnEffects", true}}).readerPageTurnEffects);
  CHECK(d.updateAutoCheck && d.updateLastCheck == 0 && d.updateLastCheckVersion.empty() &&
        d.updatePendingVersion.empty());
  const Settings upd = sanitizeSettings(json{{"updateAutoCheck", false},
                                             {"updateLastCheck", 1700000000123LL},
                                             {"updateLastCheckVersion", " 2.0.1 "},
                                             {"updatePendingVersion", "2.1.0"}});
  CHECK(!upd.updateAutoCheck && upd.updateLastCheck == 1700000000123LL && upd.updateLastCheckVersion == "2.0.1" &&
        upd.updatePendingVersion == "2.1.0");
  CHECK(sanitizeSettings(json{{"updateLastCheck", -5}}).updateLastCheck == 0);
  CHECK(sanitizeSettings(json{{"updatePendingVersion", 5}}).updatePendingVersion.empty());
  Settings baseTurn;
  baseTurn.readerPageTurn = "off";
  CHECK(sanitizeSettings(json{{"readerPageTurn", "nope"}}, baseTurn).readerPageTurn == "off");
  CHECK(sanitizeSettings(json::parse(toJson(turn).dump())) == turn);
}

void testEmulators() {
  const json list = json::array({
      {{"id", "retro"}, {"name", "  RetroArch "}, {"exe", "/usr/bin/retroarch"}, {"args", "-L {core} {rom}"},
       {"retroarch", true}, {"preset", "retroarch"}},
      {{"id", "retro"}, {"name", "Again"}, {"exe", "x"}, {"args", ""}},                  // same id: dropped
      {{"id", "Bad"}, {"name", "Upper"}, {"exe", "x"}, {"args", ""}},                    // id pattern
      {{"id", "-x"}, {"name", "Dash"}, {"exe", "x"}, {"args", ""}},                      // id pattern
      {{"id", "blank"}, {"name", "   "}, {"exe", "x"}, {"args", ""}},                    // empty name
      {{"id", "nl"}, {"name", "A\nB"}, {"exe", "x"}, {"args", ""}},                      // line break
      {{"id", "cemu"}, {"name", "Cemu"}, {"exe", "C:/cemu.exe"}, {"args", "-g {rom}"}, {"entry", " code\\*.rpx "}},
      {{"id", "up"}, {"name", "Up"}, {"exe", "x"}, {"args", ""}, {"entry", "a/../b"}},  // ".." refused
      {{"id", "abs"}, {"name", "Abs"}, {"exe", "x"}, {"args", ""}, {"entry", "C:\\x"}},  // absolute refused
      {{"id", "noargs"}, {"name", "No args"}, {"exe", "x"}},                              // args missing
      42,
  });
  const auto profiles = rancha::sanitizeEmulators(list, {});
  CHECK(profiles.size() == 2);
  if (profiles.size() == 2) {
    CHECK(profiles[0].name == "RetroArch");
    CHECK(profiles[0].retroarch);
    CHECK(profiles[0].preset == "retroarch");
    CHECK(profiles[0].entry.empty());
    CHECK(profiles[1].id == "cemu");
    CHECK(profiles[1].preset == "custom");
    CHECK(!profiles[1].retroarch);
    CHECK(profiles[1].entry == "code\\*.rpx");  // trimmed
  }
  // Not a list: the fallback. More than 30: only the first 30 are looked at.
  CHECK(rancha::sanitizeEmulators(json::object(), profiles) == profiles);
  json many = json::array();
  for (int i = 0; i < 35; ++i)
    many.push_back({{"id", "e" + std::to_string(i)}, {"name", "E"}, {"exe", "x"}, {"args", ""}});
  CHECK(rancha::sanitizeEmulators(many, {}).size() == 30);
  // The name limit counts characters as JavaScript does: 80 Persian letters are fine, 81 are not.
  std::string persian;
  for (int i = 0; i < 80; ++i) persian += "\xd8\xa2";  // "آ"
  CHECK(rancha::sanitizeEmulators(json::array({{{"id", "p"}, {"name", persian}, {"exe", "x"}, {"args", ""}}}), {}).size() == 1);
  CHECK(rancha::sanitizeEmulators(json::array({{{"id", "p"}, {"name", persian + "\xd8\xa2"}, {"exe", "x"}, {"args", ""}}}), {}).empty());
}

void testTrim() {
  CHECK(rancha::jsTrim("  a b  ") == "a b");
  CHECK(rancha::jsTrim("\xc2\xa0x\xe3\x80\x80") == "x");  // no-break space and ideographic space
  CHECK(rancha::jsTrim("\xd8\xb3\xd9\x84\xd8\xa7\xd9\x85") == "\xd8\xb3\xd9\x84\xd8\xa7\xd9\x85");  // Persian text untouched
  CHECK(rancha::jsTrim("   ").empty());
  CHECK(rancha::jsLength("abc") == 3);
  CHECK(rancha::jsLength("\xf0\x9f\x8e\xae") == 2);  // an emoji is two UTF-16 units
}

void testStore() {
  const auto folder = freshFolder();
  const auto file = folder / "settings.json";
  {
    rancha::SettingsStore store(file);
    CHECK(!store.existed());
    CHECK(store.get() == Settings{});
    CHECK(!fs::exists(file));  // nothing is written until something changes
    store.update(json{{"theme", "light"}, {"cardSize", 200}, {"musicColumnWidths", {{"artist", 120}}}});
    CHECK(store.get().theme == "light");
    CHECK(store.get().themeVariant == "light");  // an old-style theme patch also picks the Rancha variant
    store.update(json{{"themePack", "aurora"}, {"themeVariant", "night"}});
    CHECK(store.get().themePack == "aurora" && store.get().themeVariant == "night");
    store.update(json{{"themeFollowSystem", true}});
    CHECK(store.get().themeFollowSystem);
    CHECK(fs::exists(file));
    CHECK(!fs::exists(folder / "settings.json.tmp"));
    // A nested object replaces the whole field (a top-level merge, as { ...current, ...patch }).
    store.update(json{{"musicColumnWidths", {{"album", 90}}}});
    CHECK(store.get().musicColumnWidths == (std::map<std::string, int>{{"album", 90}}));
    // Invalid values in a patch are ignored, the rest is applied.
    store.update(json{{"theme", "neon"}, {"motion", "off"}});
    CHECK(store.get().theme == "light");
    CHECK(store.get().motion == "off");
    bool refused = false;
    try {
      store.update(json::array());
    } catch (const std::invalid_argument&) {
      refused = true;
    }
    CHECK(refused);
  }
  {
    rancha::SettingsStore store(file);
    CHECK(store.existed());
    CHECK(store.get().theme == "light");
    CHECK(store.get().themePack == "aurora" && store.get().themeVariant == "night");
    CHECK(store.get().themeFollowSystem);
    CHECK(store.get().cardSize == 200);
    // reset keeps the backup choice, the keys and the emulators.
    CHECK(store.get().cleanOldDownloads);  // on unless the user turns it off
    store.update(json{{"autoBackup", false}, {"cleanOldDownloads", false}, {"tmdbKey", "k1"},
                      {"closeToTray", false}, {"startWithSystem", true}, {"startMinimized", true},
                      {"musicTrackNotifications", false}, {"gameEndNotifications", false},
                      {"emulators", json::array({{{"id", "e"}, {"name", "E"}, {"exe", "x"}, {"args", ""}}})}});
    store.reset();
    CHECK(store.get().theme == "dark");
    CHECK(store.get().themePack == "rancha" && store.get().themeVariant == "dark");
    CHECK(!store.get().themeFollowSystem);
    CHECK(!store.get().autoBackup);
    CHECK(!store.get().cleanOldDownloads);
    CHECK(store.get().tmdbKey == "k1");
    CHECK(store.get().emulators.size() == 1);
    CHECK(!store.get().closeToTray);
    CHECK(store.get().startWithSystem);
    CHECK(store.get().startMinimized);
    CHECK(!store.get().musicTrackNotifications && !store.get().gameEndNotifications);
  }
  // A damaged file is moved aside as settings.damaged-<time>.json and the defaults are used.
  writeAll(file, "{ not json");
  {
    rancha::SettingsStore store(file);
    CHECK(!store.existed());
    CHECK(store.get() == Settings{});
    CHECK(!fs::exists(file));
    int damaged = 0;
    for (const auto& entry : fs::directory_iterator(folder)) {
      const std::string name = entry.path().filename().string();
      if (name.rfind("settings.damaged-", 0) == 0 && name.size() > 5 && name.substr(name.size() - 5) == ".json") ++damaged;
    }
    CHECK(damaged == 1);
  }
  fs::remove_all(folder);
}

void testFileFormat() {
  // The file looks exactly like JSON.stringify(settings, null, 2): same order, two spaces, no newline at the end.
  const auto folder = freshFolder();
  const auto file = folder / "settings.json";
  {
    rancha::SettingsStore store(file);
    store.update(json{{"musicColumnWidths", {{"genre", 70}, {"artist", 150}}}});
  }
  const std::string text = readAll(file);
  CHECK(text.rfind("{\n  \"theme\": \"dark\",\n  \"accent\": \"#6c8cff\",\n  \"colorStyle\": \"gradient\",\n  \"customAccents\": [],\n  \"cardSize\": 170,", 0) == 0);
  CHECK(text.find("\"emulators\": [],") != std::string::npos);
  CHECK(text.find("\"themePack\": \"rancha\"") != std::string::npos);
  CHECK(text.find("\"themeVariant\": \"dark\"") != std::string::npos);
  CHECK(text.find("\"themeFollowSystem\": false") != std::string::npos);
  CHECK(text.find("\"closeToTray\": true") != std::string::npos);
  CHECK(text.find("\"showTrayIcon\": true") != std::string::npos);
  CHECK(text.find("\"musicColumnWidths\": {\n    \"artist\": 150,\n    \"genre\": 70\n  },") != std::string::npos);
  CHECK(text.find("\"musicSort\": {\n    \"column\": \"title\",\n    \"desc\": false\n  },") != std::string::npos);
  CHECK(text.size() > 2 && text.substr(text.size() - 2) == "\n}");
  fs::remove_all(folder);
}

}  // namespace

void testSettings() {
  testDefaultsAndGarbage();
  testValues();
  testMusicFields();
  testEmulators();
  testTrim();
  testStore();
  testFileFormat();
}
