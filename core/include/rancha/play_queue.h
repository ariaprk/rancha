#pragma once
// PLAY QUEUE (R11): the songs that play one after the other. Index based, and the same song may be in it more than
// once (each entry has its own id). Knows shuffle and repeat, and what comes next without moving (so the player can
// load the next song early for gapless playback or a crossfade). No Qt, no libmpv: core_tests checks all of it.
#include <cstdint>
#include <random>
#include <string>
#include <string_view>
#include <vector>

namespace rancha {

enum class RepeatMode { Off, All, One };
RepeatMode parseRepeat(std::string_view text);  // "off" | "all" | "one"; anything else gives Off
const char* repeatToText(RepeatMode mode);

struct QueueEntry {
  std::uint64_t id = 0;  // unique inside one queue, never reused
  std::string path;      // the song file
  std::string itemId;    // its library item ("" for a file that is not in the library)
  double duration = 0;   // seconds, when known (the Queue pane's total)
  bool operator==(const QueueEntry&) const = default;
};

class PlayQueue {
 public:
  explicit PlayQueue(std::uint32_t seed = std::random_device{}());

  const std::vector<QueueEntry>& entries() const { return entries_; }
  int size() const { return static_cast<int>(entries_.size()); }
  int current() const { return current_; }  // -1 = nothing chosen
  const QueueEntry* currentEntry() const;
  int indexOf(std::uint64_t id) const;  // -1 when not there

  // Replaces everything; `start` becomes current (-1 or out of range: nothing).
  void set(std::vector<QueueEntry> entries, int start);
  // Adds at the end (middle-click, "Add to queue"). Returns the index of the first new entry.
  int append(std::vector<QueueEntry> entries);
  // Puts them right after the current song ("Play next"). Returns the index of the first new entry.
  int insertNext(std::vector<QueueEntry> entries);
  // Removes one entry. Removing the current one makes the entry after it current (or -1 at the end).
  void remove(int index);
  // Moves one entry; the current song stays current wherever it goes.
  void move(int from, int to);
  void clear();
  // Jumps to an entry (a double-click in the queue). False when out of range.
  bool setCurrent(int index);

  bool shuffle() const { return shuffle_; }
  void setShuffle(bool on);  // a new random order; the current song stays and comes first
  RepeatMode repeat() const { return repeat_; }
  void setRepeat(RepeatMode mode) { repeat_ = mode; }

  // What plays after the current song when it ends (repeat one: the same one), -1 for nothing. Does not move.
  int peekNext() const;
  // The song ended: moves to peekNext() and returns it.
  int advance();
  // "Next" button: like advance(), but repeat one still goes to the next song.
  int next();
  // "Previous" button (the caller restarts the song instead when more than 3 s played). -1 at the start.
  int previous();

 private:
  int orderPos() const;  // where the current entry is in the play order, -1 if none
  int atOrder(int pos) const;  // entry index at a play-order position
  int stepFrom(int pos, int delta, bool wrap) const;
  void reshuffle();
  QueueEntry withId(QueueEntry entry);

  std::vector<QueueEntry> entries_;
  std::vector<std::uint64_t> order_;  // shuffle on: the entry ids in play order
  int current_ = -1;
  bool shuffle_ = false;
  RepeatMode repeat_ = RepeatMode::Off;
  std::uint64_t nextId_ = 1;
  std::mt19937 rng_;
};

}  // namespace rancha
