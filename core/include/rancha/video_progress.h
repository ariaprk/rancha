#pragma once
// VIDEO RESUME POINTS: where each video was left, kept in "video-progress.json" in the data folder.
// A file counts as watched when it ended near the end (or with mpv's EOF), and is forgotten then.
// A place near the start is not worth remembering, so short clips simply start from the beginning.
#include <cstdint>
#include <map>
#include <string>
#include <nlohmann/json.hpp>

namespace rancha {

struct VideoPosition {
  double seconds = 0;  // where to continue
  double duration = 0; // length of the file when it was saved (0 = unknown)
  std::int64_t updated = 0;  // milliseconds since the epoch, newest entries are kept when pruning
  bool operator==(const VideoPosition&) const = default;
};

using VideoPositions = std::map<std::string, VideoPosition>;

inline constexpr int kMaxVideoPositions = 500;
inline constexpr double kVideoResumeStartSeconds = 10.0;  // closer to the start than this: start over
inline constexpr double kVideoResumeEndSeconds = 20.0;    // closer to the end than this: start over

/// Reads the saved map, dropping invalid rows, places too close to either end, and old rows beyond the limit.
VideoPositions sanitizeVideoPositions(const nlohmann::json& raw);
nlohmann::ordered_json videoPositionsToJson(const VideoPositions& positions);

/// Where to continue this file, or 0 when there is nothing worth resuming. `duration` is the file's
/// real length (0 when not known yet); the saved duration is only used to detect a finished file.
double videoResumeAt(const VideoPositions& positions, const std::string& path, double duration);

/// Remembers where a file is. Near the start nothing is stored; near the end the entry is removed
/// (the file was watched). Keeps at most kMaxVideoPositions entries, oldest first to go.
void rememberVideoPosition(VideoPositions& positions, const std::string& path, double position, double duration,
                           std::int64_t nowMs);

/// The file reached its end: it will start over next time.
void finishVideoPosition(VideoPositions& positions, const std::string& path);

}  // namespace rancha
