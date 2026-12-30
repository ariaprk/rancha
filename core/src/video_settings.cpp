// Video player settings: video-settings.json, checked like settings.json. See video_settings.h.
#include "rancha/video_settings.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>

namespace rancha {
namespace {

using nlohmann::json;
using nlohmann::ordered_json;

const json* field(const json& object, const char* key) {
  if (!object.is_object()) return nullptr;
  const auto it = object.find(key);
  return it == object.end() ? nullptr : &*it;
}

bool flag(const json* value, bool fallback) { return value && value->is_boolean() ? value->get<bool>() : fallback; }

int whole(const json* value, int low, int high, int fallback) {
  if (!value || !value->is_number()) return fallback;
  const double raw = value->get<double>();
  if (!std::isfinite(raw)) return fallback;
  const double rounded = std::round(raw);
  return static_cast<int>(std::clamp(rounded, static_cast<double>(low), static_cast<double>(high)));
}

double number(const json* value, double low, double high, double fallback) {
  if (!value || !value->is_number()) return fallback;
  const double raw = value->get<double>();
  if (!std::isfinite(raw)) return fallback;
  return std::clamp(raw, low, high);
}

std::string oneOf(const json* value, std::initializer_list<std::string_view> allowed, const std::string& fallback) {
  if (!value || !value->is_string()) return fallback;
  const std::string text = value->get<std::string>();
  for (const std::string_view option : allowed)
    if (text == option) return text;
  return fallback;
}

bool hexDigit(char c) {
  return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

/// "#RRGGBB" in upper case, or the fallback.
std::string colorHex(const json* value, const std::string& fallback) {
  if (!value || !value->is_string()) return fallback;
  const std::string text = value->get<std::string>();
  if (text.size() != 7 || text.front() != '#') return fallback;
  if (!std::all_of(text.begin() + 1, text.end(), hexDigit)) return fallback;
  std::string out = text;
  for (std::size_t i = 1; i < out.size(); ++i) {
    if (out[i] >= 'a' && out[i] <= 'f') out[i] = static_cast<char>(out[i] - 'a' + 'A');
  }
  return out;
}

}  // namespace

VideoSettings sanitizeVideoSettings(const json& raw, const VideoSettings& base) {
  if (!raw.is_object()) return base;
  VideoSettings out = base;
  out.volume = whole(field(raw, "volume"), 0, 100, base.volume);
  out.muted = flag(field(raw, "muted"), base.muted);
  out.repeat = oneOf(field(raw, "repeat"), {"off", "all", "one"}, base.repeat);
  out.shuffle = flag(field(raw, "shuffle"), base.shuffle);
  out.autoPlayNext = flag(field(raw, "autoPlayNext"), base.autoPlayNext);
  out.hwdec = oneOf(field(raw, "hwdec"),
                    {"no", "auto-safe", "auto", "vaapi", "nvdec", "vdpau", "d3d11va", "dxva2", "videotoolbox"},
                    base.hwdec);
  out.hwdecFallback = flag(field(raw, "hwdecFallback"), base.hwdecFallback);
  out.autoLoadSubs = flag(field(raw, "autoLoadSubs"), base.autoLoadSubs);
  out.resumePlayback = flag(field(raw, "resumePlayback"), base.resumePlayback);
  out.speed = std::round(number(field(raw, "speed"), 0.25, 4.0, base.speed) * 100.0) / 100.0;
  out.subScale = std::round(number(field(raw, "subScale"), 0.5, 2.5, base.subScale) * 100.0) / 100.0;
  out.subPos = std::round(number(field(raw, "subPos"), 0.0, 150.0, base.subPos));
  out.subFontSize = std::round(number(field(raw, "subFontSize"), 20.0, 90.0, base.subFontSize));
  out.subBold = flag(field(raw, "subBold"), base.subBold);
  out.subColor = colorHex(field(raw, "subColor"), base.subColor);
  out.subBackground = whole(field(raw, "subBackground"), 0, 100, base.subBackground);
  out.subOutline = std::round(number(field(raw, "subOutline"), 0.0, 8.0, base.subOutline) * 10.0) / 10.0;
  out.forceSubStyle = flag(field(raw, "forceSubStyle"), base.forceSubStyle);
  out.sub2Scale = std::round(number(field(raw, "sub2Scale"), 0.5, 2.5, base.sub2Scale) * 100.0) / 100.0;
  out.sub2Pos = std::round(number(field(raw, "sub2Pos"), 0.0, 150.0, base.sub2Pos));
  out.sub2FontSize = std::round(number(field(raw, "sub2FontSize"), 20.0, 90.0, base.sub2FontSize));
  out.sub2Bold = flag(field(raw, "sub2Bold"), base.sub2Bold);
  out.sub2Color = colorHex(field(raw, "sub2Color"), base.sub2Color);
  out.sub2Background = whole(field(raw, "sub2Background"), 0, 100, base.sub2Background);
  out.toneMapping = oneOf(field(raw, "toneMapping"),
                          {"auto", "clip", "mobius", "reinhard", "hable", "gamma", "linear", "spline",
                           "bt.2390", "bt.2446a", "st2094-40", "st2094-10"},
                          base.toneMapping);
  {
    const int peak = whole(field(raw, "targetPeak"), 0, 4000, base.targetPeak);
    out.targetPeak = peak <= 0 ? 0 : std::max(100, peak);
  }
  out.hdrComputePeak = flag(field(raw, "hdrComputePeak"), base.hdrComputePeak);
  {
    const json* device = field(raw, "audioDevice");
    if (device && device->is_string()) {
      const std::string text = device->get<std::string>();
      if (text.size() <= 200) out.audioDevice = text.empty() ? "auto" : text;
    }
  }
  out.audioEffect = oneOf(field(raw, "audioEffect"), {"off", "night", "normalize", "loudnorm"}, base.audioEffect);
  out.equalizerOn = flag(field(raw, "equalizerOn"), base.equalizerOn);
  if (const json* eq = field(raw, "equalizer"); eq && eq->is_array()) {
    std::vector<int> bands(10, 0);
    for (std::size_t i = 0; i < bands.size() && i < eq->size(); ++i) {
      const json& entry = (*eq)[i];
      if (!entry.is_number()) continue;
      const double rawGain = entry.get<double>();
      if (!std::isfinite(rawGain)) continue;
      bands[i] = static_cast<int>(std::clamp(std::round(rawGain), -12.0, 12.0));
    }
    out.equalizer = bands;
  }
  out.skipIntroAuto = flag(field(raw, "skipIntroAuto"), base.skipIntroAuto);
  out.skipOutroAuto = flag(field(raw, "skipOutroAuto"), base.skipOutroAuto);
  out.rememberTracks = flag(field(raw, "rememberTracks"), base.rememberTracks);
  out.mpvLog = flag(field(raw, "mpvLog"), base.mpvLog);
  out.audioOnly = flag(field(raw, "audioOnly"), base.audioOnly);
  out.subSearchLang = oneOf(field(raw, "subSearchLang"),
                            {"en", "fa", "en,fa", "ar", "tr", "fr", "es", "de", "ru", "ja", "ko", "zh"},
                            base.subSearchLang);
  return out;
}

ordered_json videoSettingsToJson(const VideoSettings& settings) {
  ordered_json out;
  out["volume"] = settings.volume;
  out["muted"] = settings.muted;
  out["repeat"] = settings.repeat;
  out["shuffle"] = settings.shuffle;
  out["autoPlayNext"] = settings.autoPlayNext;
  out["hwdec"] = settings.hwdec;
  out["hwdecFallback"] = settings.hwdecFallback;
  out["autoLoadSubs"] = settings.autoLoadSubs;
  out["resumePlayback"] = settings.resumePlayback;
  out["speed"] = settings.speed;
  out["subScale"] = settings.subScale;
  out["subPos"] = settings.subPos;
  out["subFontSize"] = settings.subFontSize;
  out["subBold"] = settings.subBold;
  out["subColor"] = settings.subColor;
  out["subBackground"] = settings.subBackground;
  out["subOutline"] = settings.subOutline;
  out["forceSubStyle"] = settings.forceSubStyle;
  out["sub2Scale"] = settings.sub2Scale;
  out["sub2Pos"] = settings.sub2Pos;
  out["sub2FontSize"] = settings.sub2FontSize;
  out["sub2Bold"] = settings.sub2Bold;
  out["sub2Color"] = settings.sub2Color;
  out["sub2Background"] = settings.sub2Background;
  out["toneMapping"] = settings.toneMapping;
  out["targetPeak"] = settings.targetPeak;
  out["hdrComputePeak"] = settings.hdrComputePeak;
  out["audioDevice"] = settings.audioDevice;
  out["audioEffect"] = settings.audioEffect;
  out["equalizerOn"] = settings.equalizerOn;
  out["equalizer"] = settings.equalizer;
  out["skipIntroAuto"] = settings.skipIntroAuto;
  out["skipOutroAuto"] = settings.skipOutroAuto;
  out["rememberTracks"] = settings.rememberTracks;
  out["mpvLog"] = settings.mpvLog;
  out["audioOnly"] = settings.audioOnly;
  out["subSearchLang"] = settings.subSearchLang;
  return out;
}

}  // namespace rancha
