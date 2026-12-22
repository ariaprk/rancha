#pragma once
// VIDEO PLAYER SETTINGS: the preferences of the built-in video player, kept in their own file
// "video-settings.json" in the data folder. Like gaming.json and settings.json, anything read is
// checked first: a damaged file, a hand-edited value or an old version always gives valid settings.
#include <string>
#include <nlohmann/json.hpp>

namespace rancha {

struct VideoSettings {
  int volume = 75;             // 0..100
  bool muted = false;
  std::string repeat = "off";  // off | all | one (the playlist repeat, as the music player)
  bool shuffle = false;
  bool autoPlayNext = true;    // play the next file in the playlist when one ends
  std::string hwdec = "auto-safe";  // no | auto-safe | auto (libmpv hardware decoding)
  bool autoLoadSubs = true;    // load sidecar subtitle files (same name / folder, fuzzy)
  bool resumePlayback = true;  // remember where each file was left and offer to continue there
  double speed = 1.0;          // 0.25..4.0
  double subScale = 1.0;       // 0.5..2.5
  double subPos = 100.0;       // 0..150 (100 = bottom, 0 = top)
  double subFontSize = 38.0;   // 20..90
  bool subBold = false;
  std::string subColor = "#FFFFFF";  // "#RRGGBB", plain text subtitles
  int subBackground = 0;       // 0..100 % opacity of the box behind subtitles (0 = outline/shadow only)
  double subOutline = 3.0;     // 0..8 px outline
  bool forceSubStyle = false;  // apply the style above to ASS/SSA subtitles too (mpv sub-ass-override=force)
  bool operator==(const VideoSettings&) const = default;
};

VideoSettings sanitizeVideoSettings(const nlohmann::json& raw, const VideoSettings& base = VideoSettings{});
nlohmann::ordered_json videoSettingsToJson(const VideoSettings& settings);

}  // namespace rancha
