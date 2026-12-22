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
  out.hwdec = oneOf(field(raw, "hwdec"), {"no", "auto-safe", "auto"}, base.hwdec);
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
  return out;
}

}  // namespace rancha
