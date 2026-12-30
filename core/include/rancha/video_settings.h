#pragma once
// VIDEO PLAYER SETTINGS: the preferences of the built-in video player, kept in their own file
// "video-settings.json" in the data folder. Like gaming.json and settings.json, anything read is
// checked first: a damaged file, a hand-edited value or an old version always gives valid settings.
#include <string>
#include <vector>
#include <nlohmann/json.hpp>

namespace rancha {

struct VideoSettings {
  int volume = 75;             // 0..100
  bool muted = false;
  std::string repeat = "off";  // off | all | one (the playlist repeat, as the music player)
  bool shuffle = false;
  bool autoPlayNext = true;    // play the next file in the playlist when one ends
  std::string hwdec = "auto-safe";  // no | auto-safe | auto | vaapi | nvdec | vdpau | d3d11va | dxva2 | videotoolbox
  bool hwdecFallback = true;   // if hardware decoding fails to open a file, retry once in software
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
  // Second (dual) subtitle track. It is drawn by the player itself, so it has its own style.
  double sub2Scale = 1.0;          // 0.5..2.5
  double sub2Pos = 0.0;            // 0..150 (0 = top, 100 = bottom)
  double sub2FontSize = 38.0;      // 20..90
  bool sub2Bold = false;
  std::string sub2Color = "#FFFFFF";  // "#RRGGBB"
  int sub2Background = 0;          // 0..100 % opacity of the box behind the second subtitle
  // HDR / 10-bit output. mpv's libplacebo tone-maps HDR to the SDR screen; "auto" picks the best curve for the file.
  std::string toneMapping = "auto";  // auto | clip | mobius | reinhard | hable | gamma | linear | spline | bt.2390 | bt.2446a | st2094-40 | st2094-10
  int targetPeak = 0;                // nits; 0 = let mpv detect/use its default, otherwise 100..4000
  bool hdrComputePeak = true;        // measure the brightest scene while playing for better tone mapping
  // Audio output. Device "" or "auto" = system default; anything else is an mpv audio-device id (saved per PC).
  std::string audioDevice = "auto";
  std::string audioEffect = "off";   // off | night (compression) | normalize | loudnorm
  bool equalizerOn = false;          // 10-band equalizer
  std::vector<int> equalizer{0, 0, 0, 0, 0, 0, 0, 0, 0, 0};  // -12..12 dB for 31,62,125,250,500,1k,2k,4k,8k,16k Hz
  // Anime / series helpers.
  bool skipIntroAuto = false;  // skip a chapter named Intro/Opening automatically
  bool skipOutroAuto = false;  // skip a chapter named Outro/Ending/Credits automatically
  bool rememberTracks = true;  // remember the subtitle/audio language chosen for a show and reuse it next episode
  // Stability / diagnostics.
  bool mpvLog = false;         // write libmpv's diagnostic messages to logs/mpv.log in the data folder
  bool audioOnly = false;      // audio-only mode (picture off), remembered like the other player preferences
  std::string subSearchLang = "en";  // last language filter used in the subtitle search popup
  bool operator==(const VideoSettings&) const = default;
};

VideoSettings sanitizeVideoSettings(const nlohmann::json& raw, const VideoSettings& base = VideoSettings{});
nlohmann::ordered_json videoSettingsToJson(const VideoSettings& settings);

}  // namespace rancha
