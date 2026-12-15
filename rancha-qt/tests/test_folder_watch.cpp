// Tests for watching music folders (core/src/folder_watch.cpp).
#include <string>
#include <unordered_set>
#include <vector>

#include "check.h"
#include "rancha/folder_watch.h"

using namespace rancha;

void testFolderWatch() {
  const std::unordered_set<std::string> known = {"/m/a.mp3"};
  const std::vector<WatchCandidate> files = {
      {"/m/a.mp3", 99999},  // already in the library
      {"/m/b.mp3", 99999},  // new
      {"/m/c.txt", 99999},  // not a song
      {"/m/d.flac", 100},   // still being written
      {"/m/b.mp3", 99999},  // listed twice
      {"/m/e.mp3", 99999},
  };
  WatchPick p = pickNewSongs(files, known, 3000, 100);
  CHECK(p.ready.size() == 2);
  CHECK(p.ready.size() == 2 && p.ready[0] == "/m/b.mp3" && p.ready[1] == "/m/e.mp3");
  CHECK(p.waiting);

  WatchPick limited = pickNewSongs(files, known, 3000, 1);
  CHECK(limited.ready.size() == 1);

  WatchPick none = pickNewSongs({{"/m/a.mp3", 99999}, {"", 99999}}, known, 3000, 100);
  CHECK(none.ready.empty() && !none.waiting);

  CHECK(isUnderFolder("/m/x/a.mp3", "/m/x"));
  CHECK(isUnderFolder("/m/x/a.mp3", "/m/x/"));
  CHECK(isUnderFolder("/m/x", "/m/x"));
  CHECK(!isUnderFolder("/m/xy/a.mp3", "/m/x"));
  CHECK(!isUnderFolder("/m/a.mp3", ""));
  CHECK(isUnderFolder("/m/a.mp3", "/"));
  CHECK(isUnderFolder("C:\\Music\\a.mp3", "C:\\Music"));
}
