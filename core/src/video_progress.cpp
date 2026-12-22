// Video resume points: video-progress.json. See video_progress.h.
#include "rancha/video_progress.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace rancha {
namespace {

using nlohmann::json;
using nlohmann::ordered_json;

bool validDouble(const json& value, double& out) {
  if (!value.is_number()) return false;
  const double raw = value.get<double>();
  if (!std::isfinite(raw)) return false;
  out = raw;
  return true;
}

bool worthKeeping(double seconds, double duration) {
  if (seconds < kVideoResumeStartSeconds) return false;
  if (duration > 0 && seconds >= duration - kVideoResumeEndSeconds) return false;
  return true;
}

void prune(VideoPositions& positions) {
  if (static_cast<int>(positions.size()) <= kMaxVideoPositions) return;
  std::vector<std::pair<std::int64_t, std::string>> byAge;
  byAge.reserve(positions.size());
  for (const auto& [path, entry] : positions) byAge.emplace_back(entry.updated, path);
  std::sort(byAge.begin(), byAge.end(), [](const auto& a, const auto& b) {
    if (a.first != b.first) return a.first < b.first;
    return a.second < b.second;
  });
  const std::size_t drop = byAge.size() - static_cast<std::size_t>(kMaxVideoPositions);
  for (std::size_t i = 0; i < drop; ++i) positions.erase(byAge[i].second);
}

}  // namespace

VideoPositions sanitizeVideoPositions(const json& raw) {
  VideoPositions out;
  if (!raw.is_object()) return out;
  for (const auto& [path, value] : raw.items()) {
    if (path.empty() || !value.is_object()) continue;
    const auto seconds = value.find("seconds");
    const auto duration = value.find("duration");
    double at = 0;
    if (seconds == value.end() || !validDouble(*seconds, at)) continue;
    double length = 0;
    if (duration != value.end() && !validDouble(*duration, length)) continue;
    if (length < 0) length = 0;
    std::int64_t updated = 0;
    if (const auto it = value.find("updated"); it != value.end()) {
      if (it->is_number()) {
        const double stamp = it->get<double>();
        if (std::isfinite(stamp) && stamp >= 0) updated = static_cast<std::int64_t>(stamp);
      }
    }
    if (!worthKeeping(at, length)) continue;
    if (out.size() >= static_cast<std::size_t>(kMaxVideoPositions) * 4) continue;  // never read huge files into memory
    out[path] = VideoPosition{at, length, updated};
  }
  prune(out);
  return out;
}

ordered_json videoPositionsToJson(const VideoPositions& positions) {
  ordered_json out = ordered_json::object();
  for (const auto& [path, entry] : positions) {
    ordered_json row;
    row["seconds"] = entry.seconds;
    row["duration"] = entry.duration;
    row["updated"] = entry.updated;
    out[path] = std::move(row);
  }
  return out;
}

double videoResumeAt(const VideoPositions& positions, const std::string& path, double duration) {
  const auto it = positions.find(path);
  if (it == positions.end()) return 0;
  const VideoPosition& entry = it->second;
  double length = duration;
  if (!(length > 0)) length = entry.duration;
  if (!worthKeeping(entry.seconds, length)) return 0;
  if (entry.seconds < 0) return 0;
  // A file that changed since the place was saved: if the saved place is beyond the real end, start over.
  if (length > 0 && entry.seconds >= length) return 0;
  return entry.seconds;
}

void rememberVideoPosition(VideoPositions& positions, const std::string& path, double position, double duration,
                           std::int64_t nowMs) {
  if (path.empty()) return;
  if (!std::isfinite(position) || !std::isfinite(duration)) return;
  if (!worthKeeping(position, duration)) {
    // Near the end means watched; near the start just means not worth remembering.
    if (duration > 0 && position >= duration - kVideoResumeEndSeconds) positions.erase(path);
    return;
  }
  positions[path] = VideoPosition{position, std::max(0.0, duration), nowMs};
  prune(positions);
}

void finishVideoPosition(VideoPositions& positions, const std::string& path) { positions.erase(path); }

}  // namespace rancha
