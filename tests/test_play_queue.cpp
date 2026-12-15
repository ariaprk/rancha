// Tests for the music play queue (core/src/play_queue.cpp).
#include <algorithm>
#include <set>
#include <string>
#include <vector>

#include "check.h"
#include "rancha/play_queue.h"

namespace {

std::vector<rancha::QueueEntry> songs(std::initializer_list<const char*> paths) {
  std::vector<rancha::QueueEntry> list;
  for (const char* p : paths) list.push_back(rancha::QueueEntry{0, p, std::string("id-") + p});
  return list;
}

std::string pathAt(const rancha::PlayQueue& q, int i) { return i >= 0 && i < q.size() ? q.entries()[i].path : "-"; }

}  // namespace

void testPlayQueue() {
  using namespace rancha;

  CHECK(parseRepeat("all") == RepeatMode::All);
  CHECK(parseRepeat("one") == RepeatMode::One);
  CHECK(parseRepeat("x") == RepeatMode::Off);
  CHECK(std::string(repeatToText(RepeatMode::All)) == "all");
  CHECK(parseRepeat(repeatToText(RepeatMode::One)) == RepeatMode::One);

  // Empty queue.
  {
    PlayQueue q(1);
    CHECK(q.size() == 0 && q.current() == -1 && !q.currentEntry());
    CHECK(q.peekNext() == -1 && q.advance() == -1 && q.next() == -1 && q.previous() == -1);
    q.remove(0);
    q.move(0, 1);
    CHECK(!q.setCurrent(0));
  }

  // In order, duplicates allowed, unique ids.
  {
    PlayQueue q(1);
    q.set(songs({"a", "b", "a", "c"}), 0);
    CHECK(q.size() == 4 && q.current() == 0);
    std::set<std::uint64_t> ids;
    for (const auto& e : q.entries()) ids.insert(e.id);
    CHECK(ids.size() == 4);
    CHECK(q.entries()[0].itemId == "id-a");
    CHECK(q.indexOf(q.entries()[2].id) == 2);
    CHECK(q.indexOf(999999) == -1);
    CHECK(q.peekNext() == 1);
    CHECK(q.advance() == 1 && q.current() == 1);
    CHECK(q.advance() == 2 && pathAt(q, q.current()) == "a");
    CHECK(q.advance() == 3);
    CHECK(q.peekNext() == -1);  // the end, repeat off
    CHECK(q.advance() == -1 && q.current() == 3);
    CHECK(q.next() == -1);
    CHECK(q.previous() == 2);
    CHECK(q.setCurrent(0) && q.previous() == -1 && q.current() == 0);
  }

  // Repeat all / one.
  {
    PlayQueue q(1);
    q.set(songs({"a", "b", "c"}), 2);
    q.setRepeat(RepeatMode::All);
    CHECK(q.peekNext() == 0);
    CHECK(q.advance() == 0);
    CHECK(q.previous() == 2);  // wraps back
    q.setRepeat(RepeatMode::One);
    CHECK(q.peekNext() == 2 && q.advance() == 2);  // the song ends: the same one again
    CHECK(q.next() == 0);                          // the button still goes on
  }

  // Nothing chosen yet: the first song plays first.
  {
    PlayQueue q(1);
    q.set(songs({"a", "b"}), -1);
    CHECK(q.current() == -1 && q.peekNext() == 0);
    CHECK(q.next() == 0);
    q.set(songs({"a"}), 7);
    CHECK(q.current() == -1);
  }

  // Append and play next.
  {
    PlayQueue q(1);
    q.set(songs({"a", "b", "c"}), 1);
    CHECK(q.append(songs({"d", "e"})) == 3);
    CHECK(q.size() == 5 && pathAt(q, 4) == "e");
    CHECK(q.insertNext(songs({"x", "y"})) == 2);
    CHECK(pathAt(q, 1) == "b" && pathAt(q, 2) == "x" && pathAt(q, 3) == "y" && pathAt(q, 4) == "c");
    CHECK(q.current() == 1 && q.peekNext() == 2);
    PlayQueue empty(1);
    CHECK(empty.insertNext(songs({"z"})) == 0 && empty.size() == 1 && empty.current() == -1);
  }

  // Remove: before, after and the current one.
  {
    PlayQueue q(1);
    q.set(songs({"a", "b", "c", "d"}), 2);
    q.remove(0);
    CHECK(q.current() == 1 && pathAt(q, q.current()) == "c");
    q.remove(2);
    CHECK(q.current() == 1 && q.size() == 2);
    q.remove(1);  // the current, last one: nothing chosen
    CHECK(q.current() == -1 && q.size() == 1);
    q.set(songs({"a", "b", "c"}), 1);
    q.remove(1);  // the current: the one after it takes its place
    CHECK(pathAt(q, q.current()) == "c");
    q.remove(-1);
    q.remove(9);
    CHECK(q.size() == 2);
  }

  // Move: the current song stays current.
  {
    PlayQueue q(1);
    q.set(songs({"a", "b", "c", "d"}), 1);
    q.move(1, 3);
    CHECK(q.current() == 3 && pathAt(q, 3) == "b");
    q.move(0, 3);  // a goes after b
    CHECK(pathAt(q, q.current()) == "b" && q.current() == 2);
    q.move(3, 0);
    CHECK(pathAt(q, q.current()) == "b" && q.current() == 3);
    q.move(0, 0);
    q.move(0, 9);
    CHECK(q.current() == 3);
    q.clear();
    CHECK(q.size() == 0 && q.current() == -1);
  }

  // Shuffle: every song once per round, the current one first, repeat all wraps.
  {
    PlayQueue q(42);
    q.set(songs({"a", "b", "c", "d", "e", "f"}), 2);
    q.setShuffle(true);
    CHECK(q.shuffle() && q.current() == 2);
    std::set<int> seen{q.current()};
    for (int i = 0; i < 5; ++i) {
      const int n = q.advance();
      CHECK(n >= 0);
      seen.insert(n);
    }
    CHECK(seen.size() == 6);
    CHECK(q.peekNext() == -1);  // one round, repeat off
    q.setRepeat(RepeatMode::All);
    CHECK(q.peekNext() == 2);   // the round starts again with the first song of the order
    // Previous walks the same order back.
    q.setRepeat(RepeatMode::Off);
    const int last = q.current();
    const int before = q.previous();
    CHECK(before >= 0 && before != last);
    CHECK(q.next() == last);
    // Appended songs are played after the ones already there.
    const int added = q.append(songs({"g"}));
    CHECK(q.peekNext() == added);
    // Play next in shuffle: right after the current one.
    const int nextIdx = q.insertNext(songs({"h"}));
    CHECK(pathAt(q, nextIdx) == "h");
    CHECK(pathAt(q, q.peekNext()) == "h");
    // Removing the current one in shuffle: the next song of the order becomes current.
    q.remove(q.current());
    CHECK(pathAt(q, q.current()) == "h");
    // Off again: plain order from the current song.
    q.setShuffle(false);
    CHECK(!q.shuffle());
    const int cur = q.current();
    CHECK(q.peekNext() == (cur + 1 < q.size() ? cur + 1 : -1));
  }
}
