#pragma once
// Watching music folders (Settings > Music > watch folders): the pure rules the app uses when a
// watched folder changes. The app lists the files and their ages; this decides which are new songs.
#include <cstddef>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace rancha {

struct WatchCandidate {
  std::string path;     // a file in a changed folder
  long long ageMs = 0;  // time since it was last written
};

struct WatchPick {
  std::vector<std::string> ready;  // new songs to add, in the order given
  bool waiting = false;            // a new song is still being written: look again soon
};

// New audio files that are not in `known`. A file written less than settleMs ago waits.
// At most `limit` files are returned.
WatchPick pickNewSongs(const std::vector<WatchCandidate>& files,
                       const std::unordered_set<std::string>& known, long long settleMs,
                       std::size_t limit);

// The path is the folder itself or inside it ('/' or '\' after it). An empty folder is never.
bool isUnderFolder(std::string_view path, std::string_view folder);

}  // namespace rancha
