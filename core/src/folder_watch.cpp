// Watching music folders: see rancha/folder_watch.h.
#include "rancha/folder_watch.h"

#include "rancha/file_kinds.h"
#include "rancha/item.h"

namespace rancha {

WatchPick pickNewSongs(const std::vector<WatchCandidate>& files,
                       const std::unordered_set<std::string>& known, long long settleMs,
                       std::size_t limit) {
  WatchPick out;
  std::unordered_set<std::string> seen;
  for (const auto& f : files) {
    if (out.ready.size() >= limit) break;
    if (f.path.empty() || known.count(f.path) || seen.count(f.path)) continue;
    const auto kind = detectKind(f.path);
    if (!kind || *kind != ItemKind::Audio) continue;
    if (f.ageMs < settleMs) {  // still being written
      out.waiting = true;
      continue;
    }
    seen.insert(f.path);
    out.ready.push_back(f.path);
  }
  return out;
}

bool isUnderFolder(std::string_view path, std::string_view folder) {
  while (folder.size() > 1 && (folder.back() == '/' || folder.back() == '\\'))
    folder.remove_suffix(1);
  if (folder.empty()) return false;
  if (path == folder) return true;
  return path.size() > folder.size() && path.compare(0, folder.size(), folder) == 0 &&
         (path[folder.size()] == '/' || path[folder.size()] == '\\' || folder.back() == '/');
}

}  // namespace rancha
