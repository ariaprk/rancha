#pragma once
// SETTINGS: the user's preferences, their defaults, and a checker that turns ANYTHING
// (a damaged file, a hand-edited value, an old version) into a valid set of settings.
//
// Port of src/shared/settings.ts (sanitizeSettings), src/shared/emulators.ts (sanitizeEmulators)
// and src/main/settingsStore.ts. settings.json must stay readable by both apps, so the field
// names, allowed values, ranges and defaults are the same. Choice fields are kept as their text
// value ("dark", "covers"...), exactly as they are written in the file.
#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

namespace rancha {

/// The columns the Music section's song list can show, always in this order.
/// "year", "track" and "disc" are no longer offered (they were of little use for sorting or display; saved
/// settings naming them drop them on load). "lyrics", "rating", "plays" and "lastPlayed" are Qt app only (R11; the
/// Electron app drops them from the list when it saves, which only hides them again).
inline constexpr std::array<const char*, 14> kMusicColumns{
    "cover", "title", "artist", "album", "albumArtist", "genre",
    "duration", "fileName", "added", "tags", "lyrics", "rating", "plays", "lastPlayed"};

struct Range {
  int min;
  int max;
};
inline constexpr Range kCardSizeRange{110, 260};
inline constexpr Range kUiScaleRange{80, 140};
inline constexpr Range kMusicQueueRange{180, 560};
inline constexpr Range kMusicNowRange{260, 640};
inline constexpr Range kMusicColumnWidthRange{40, 800};
inline constexpr Range kMusicRowHeightRange{24, 96};
inline constexpr std::size_t kMaxEmulators = 30;
inline constexpr std::size_t kMaxCustomAccents = 30;

/// All columns but the picture and the title can be made wider or narrower.
bool isResizableColumn(std::string_view column);

struct EmulatorProfile {
  std::string id;      // lowercase letters, digits and dashes
  std::string name;
  std::string preset;  // id of the preset it was made from ("custom" for none)
  std::string exe;     // full path of the emulator program
  std::string args;    // command-line template: {rom}, {core}, {romdir}, {romname}
  bool retroarch = false;
  std::string entry;   // games kept as folders: the main file inside ("" = the folder itself)
  bool operator==(const EmulatorProfile&) const = default;
};

struct MusicSort {
  std::string column = "title";
  bool desc = false;
  bool operator==(const MusicSort&) const = default;
};

struct Settings {
  std::string theme = "dark";  // dark | light (an old "airy" is read as light; mirrors the Rancha pack's variant)
  // Qt app only: the chosen theme pack (rancha/theme_packs.h) and its variant. Older files have neither; their
  // "theme" becomes the Rancha pack's variant.
  std::string themePack = "rancha";
  std::string themeVariant = "dark";
  bool themeFollowSystem = false;  // pick the active pack's dark/light variant from the system's light or dark mode
  std::string accent = "#6c8cff";
  std::string colorStyle = "gradient";  // gradient | flat: the accent (and the tint it drives elsewhere) as a two-tone gradient or one flat color
  std::vector<std::string> customAccents;  // colors the user picked with the custom color picker ("#rrggbb", lower case), newest first
  int cardSize = 170;
  std::string viewMode = "covers";  // covers | compact | list
  // Qt app only: the layout and cover size chosen for each sidebar tab (key -> covers|compact|list / px).
  // The fields above are the defaults for tabs that have no entry yet.
  std::map<std::string, std::string> sectionViewModes;
  std::map<std::string, int> sectionCardSizes;
  // Qt app only: built-in sidebar sections the user chose to hide ("games", "reading", "video", "apps", "music").
  // Hiding only takes the tab off the sidebar; the section and its items stay in the library.
  std::vector<std::string> sidebarHiddenSections;
  std::string sort = "custom";      // custom | name | nameDesc | added | addedOld | opened | type | played | store
  std::string motion = "full";      // full | subtle | off
  bool sidebarCollapsed = false;
  int uiScale = 100;
  std::string corners = "soft";  // sharp | soft | round
  std::string glass = "normal";  // off | normal | strong
  bool ambientGlow = true;
  bool sounds = false;
  std::string soundPack = "marimba";  // a folder under sounds/ (rancha/sound_packs.h)
  bool autoBackup = true;
  bool cleanOldDownloads = true;  // unfinished downloads older than kOldDownloadDays are removed at start
  bool updateAutoCheck = true;    // check GitHub for a newer release on start and every 24 hours
  long long updateLastCheck = 0;  // epoch milliseconds of the last update check
  // Qt app only: version checks (the Electron app does not know these fields).
  std::string updateLastCheckVersion;  // installed version at the last successful check ("" = none)
  std::string updatePendingVersion;    // newer release found by the last check; forces a check on every start
  std::string readerLayout = "double";  // single | double | scroll
  std::string readerFit = "page";       // page | width
  std::string readerDirection = "ltr";  // ltr | rtl
  // Qt app only (R6 page turn); the Electron app does not know these fields.
  std::string readerPageTurn = "full";       // full | subtle | off
  std::string readerPageTurnSpeed = "normal";  // slow | normal | fast
  bool readerPageTurnEffects = false;        // soft shadow, paper edge highlight and blur under the leaf
  bool readerCoverAlone = true;              // two-page layout: show the first page alone (printed-book rule)
  bool readerHideBars = false;               // full screen: fade the bars away after a moment of no input
  std::vector<EmulatorProfile> emulators;
  std::string iconTone = "accent";  // accent | white | black | colorful
  std::string steamGridDbKey;
  std::string tmdbKey;
  // Qt app only (video player): how videos open, the user's own player, and the SubDL API key.
  std::string videoPlayerChoice = "ask";  // ask | builtin | external
  std::string videoExternalPlayer;        // full path of the user's video player program ("" = system default)
  std::string videoExternalArgs = "\"{path}\"";  // arguments; {path} is replaced with the video file
  std::string subdlApiKey;                // user's own SubDL.com API key (kept only on this computer)
  int musicVolume = 70;
  std::string musicOverlay = "compact";      // hidden | compact | expanded
  std::string musicCorner = "bottom-right";  // top-left | top-right | bottom-left | bottom-right
  bool musicShuffle = false;
  std::string musicRepeat = "off";  // off | all | one
  bool musicAutoplayNext = true;
  bool musicShowQueue = true;
  bool musicShowLyrics = true;  // lyric pane on at first start; the user's later choice is kept
  bool bigPictureShowLyrics = true;  // show the lyrics pane in Big Picture while a song plays
  bool miniPlayerOn = true;          // the mini player pill in the top bar, on at first start, remembered after
  bool musicPlayerHidden = false;    // Qt app only: the Music page player panes are hidden (shown at first start)
  bool musicUseQueue = true;    // on: the queue plays next before repeat-one/shuffle; off: only those rules
  std::vector<std::string> musicColumns{"cover", "title", "artist", "album", "duration", "lyrics"};
  MusicSort musicSort;
  std::map<std::string, int> musicColumnWidths;  // columns the user resized (or the first-launch fit)
  int musicQueueWidth = 260;
  int musicNowWidth = 420;
  int musicRowHeight = 44;      // height of a song row; covers in rows grow with it
  bool musicRowStripes = true;  // every other row slightly tinted
  // Qt app only (R11); the Electron app does not know these fields.
  std::string musicReplayGain = "track";  // off | track | album
  std::string musicLyricSize = "medium";  // small | medium | large (scaled to the right pane, capped)
  bool musicGapless = true;
  int musicCrossfade = 0;  // seconds, 0..12; 0 = off (gapless instead)
  std::vector<std::string> musicLyricSources{"local", "lrclib", "lrcmux", "lyricsovh"};  // order = priority
  bool musicLyricsAutoFetch = false;  // look online when a song has no lyrics
  bool musicWatchFolders = true;     // songs added to imported folders show up on their own
  // Qt app only: mpv audio output and equalizer.
  std::string musicAudioDevice;           // mpv audio-device name; "" = automatic
  bool musicAudioExclusive = false;       // exclusive audio output (no mixing with other programs)
  std::string musicEqualizer = "off";     // off | flat | bass | bassCut | treble | vocal | rock | pop | electronic
  // Qt app only: the controller (Settings > Controller).
  bool gamepadNavigation = false;         // the controller also drives the library and the game screen
  bool gamepadOpenBigPicture = false;     // open Big Picture when a controller connects
  std::string gamepadGlyphs = "auto";     // auto | xbox | playstation | nintendo | steam
  std::string gamepadConfirm = "auto";    // auto | south | east
  std::string gamepadPreset = "default";  // default | bumperJumper | souls | nintendo | custom
  std::string gamepadMapping = "0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15";  // logical button -> physical button
  bool gamepadVibration = true;
  int gamepadVibrationStrength = 100;     // 0..100
  int gamepadDeadzone = 55;               // left stick threshold in percent (20..90)
  // Qt app only: the user queue (songs added with Add to queue / Play next and not played yet, and the queued song
  // that was playing), kept between launches: [{path, itemId, title, artist, duration}].
  nlohmann::json musicQueue = nlohmann::json::array();
  // Qt app only (R10): tray and startup behaviour; the Electron app does not know these fields.
  bool closeToTray = true;      // the window's close button hides to the tray instead of quitting
  bool minimizeToTray = false;  // the minimize button hides to the tray
  bool startInTray = false;     // start hidden with only the tray icon
  bool startMinimized = false;  // start minimized to the taskbar (no tray needed)
  bool startWithSystem = false; // start Rancha when the user signs in
  bool showTrayIcon = true;     // show the tray icon while Rancha runs
  bool musicTrackNotifications = true;  // desktop notification when the track changes while Rancha is not focused
  bool gameEndNotifications = true;     // desktop notification when a game closes
  bool operator==(const Settings&) const = default;
};

/// Valid emulator profiles from anything; invalid ones are dropped (sanitizeEmulators).
std::vector<EmulatorProfile> sanitizeEmulators(const nlohmann::json& raw, const std::vector<EmulatorProfile>& fallback);

/// Builds valid settings from unknown input. Every missing or invalid field keeps its value from `base`.
Settings sanitizeSettings(const nlohmann::json& raw, const Settings& base = Settings{});

/// The settings as JSON, fields in the same order as the Electron app writes them.
nlohmann::ordered_json toJson(const Settings& settings);

/// JavaScript's String.prototype.trim for UTF-8 text (ASCII and Unicode white space).
std::string jsTrim(std::string_view text);
/// The length JavaScript would report (UTF-16 code units) for UTF-8 text.
std::size_t jsLength(std::string_view text);

/// settings.json in the data folder. Saved safely: first to "<file>.tmp", then renamed.
class SettingsStore {
 public:
  explicit SettingsStore(std::filesystem::path file);

  const Settings& get() const { return current_; }
  /// False when there was no usable file (first run, or a damaged file moved aside).
  bool existed() const { return existed_; }

  /// Applies a partial change (a JSON object; invalid values are ignored) and saves it.
  /// Throws std::invalid_argument("Invalid request.") when the patch is not an object.
  const Settings& update(const nlohmann::json& patch);
  /// Back to the defaults, but keeps the backup choice, the API keys and the emulators.
  const Settings& reset();

 private:
  void save() const;
  std::filesystem::path file_;
  Settings current_;
  bool existed_ = false;
};

}  // namespace rancha
