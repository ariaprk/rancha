#include "rancha/play_queue.h"

#include <algorithm>

namespace rancha {

RepeatMode parseRepeat(std::string_view text) {
  if (text == "all") return RepeatMode::All;
  if (text == "one") return RepeatMode::One;
  return RepeatMode::Off;
}

const char* repeatToText(RepeatMode mode) {
  switch (mode) {
    case RepeatMode::All: return "all";
    case RepeatMode::One: return "one";
    case RepeatMode::Off: break;
  }
  return "off";
}

PlayQueue::PlayQueue(std::uint32_t seed) : rng_(seed) {}

const QueueEntry* PlayQueue::currentEntry() const {
  return current_ >= 0 && current_ < size() ? &entries_[current_] : nullptr;
}

int PlayQueue::indexOf(std::uint64_t id) const {
  for (int i = 0; i < size(); ++i)
    if (entries_[i].id == id) return i;
  return -1;
}

QueueEntry PlayQueue::withId(QueueEntry entry) {
  entry.id = nextId_++;
  return entry;
}

void PlayQueue::reshuffle() {
  order_.clear();
  for (const auto& e : entries_) order_.push_back(e.id);
  std::shuffle(order_.begin(), order_.end(), rng_);
  if (const QueueEntry* cur = currentEntry()) {
    const auto it = std::find(order_.begin(), order_.end(), cur->id);
    if (it != order_.end()) std::rotate(order_.begin(), it, it + 1);  // the current song comes first
  }
}

void PlayQueue::set(std::vector<QueueEntry> entries, int start) {
  entries_.clear();
  for (auto& e : entries) entries_.push_back(withId(std::move(e)));
  current_ = start >= 0 && start < size() ? start : -1;
  if (shuffle_) reshuffle();
  else order_.clear();
}

int PlayQueue::append(std::vector<QueueEntry> entries) {
  const int first = size();
  std::vector<std::uint64_t> ids;
  for (auto& e : entries) {
    entries_.push_back(withId(std::move(e)));
    ids.push_back(entries_.back().id);
  }
  if (shuffle_) {
    std::shuffle(ids.begin(), ids.end(), rng_);
    order_.insert(order_.end(), ids.begin(), ids.end());
  }
  return first;
}

int PlayQueue::insertNext(std::vector<QueueEntry> entries) {
  const int first = current_ < 0 ? 0 : current_ + 1;
  std::vector<QueueEntry> fresh;
  std::vector<std::uint64_t> ids;
  for (auto& e : entries) {
    fresh.push_back(withId(std::move(e)));
    ids.push_back(fresh.back().id);
  }
  entries_.insert(entries_.begin() + first, fresh.begin(), fresh.end());
  if (shuffle_) {
    const int pos = orderPos();  // still valid: the current entry's id did not change
    order_.insert(order_.begin() + (pos < 0 ? 0 : pos + 1), ids.begin(), ids.end());
  }
  return first;
}

void PlayQueue::remove(int index) {
  if (index < 0 || index >= size()) return;
  const std::uint64_t id = entries_[index].id;
  std::uint64_t nextId = 0;  // shuffle on: the song after the removed current one in the play order
  if (index == current_ && shuffle_) {
    const int pos = orderPos();
    if (pos >= 0 && pos + 1 < static_cast<int>(order_.size())) nextId = order_[pos + 1];
  }
  entries_.erase(entries_.begin() + index);
  order_.erase(std::remove(order_.begin(), order_.end(), id), order_.end());
  if (index < current_) {
    --current_;
  } else if (index == current_) {
    if (shuffle_) current_ = nextId ? indexOf(nextId) : -1;
    else if (current_ >= size()) current_ = -1;  // otherwise the entry after it moved into its place
  }
}

void PlayQueue::move(int from, int to) {
  if (from < 0 || from >= size() || to < 0 || to >= size() || from == to) return;
  QueueEntry entry = std::move(entries_[from]);
  entries_.erase(entries_.begin() + from);
  entries_.insert(entries_.begin() + to, std::move(entry));
  if (current_ == from) current_ = to;
  else if (from < current_ && to >= current_) --current_;
  else if (from > current_ && to <= current_) ++current_;
}

void PlayQueue::clear() {
  entries_.clear();
  order_.clear();
  current_ = -1;
}

bool PlayQueue::setCurrent(int index) {
  if (index < 0 || index >= size()) return false;
  current_ = index;
  return true;
}

void PlayQueue::setShuffle(bool on) {
  shuffle_ = on;
  if (on) reshuffle();
  else order_.clear();
}

int PlayQueue::orderPos() const {
  if (current_ < 0) return -1;
  if (!shuffle_) return current_;
  const auto it = std::find(order_.begin(), order_.end(), entries_[current_].id);
  return it == order_.end() ? -1 : static_cast<int>(it - order_.begin());
}

int PlayQueue::atOrder(int pos) const {
  if (pos < 0 || pos >= size()) return -1;
  if (!shuffle_) return pos;
  return pos < static_cast<int>(order_.size()) ? indexOf(order_[pos]) : -1;
}

int PlayQueue::stepFrom(int pos, int delta, bool wrap) const {
  const int n = size();
  if (n == 0) return -1;
  int p = pos + delta;
  if (p < 0 || p >= n) {
    if (!wrap) return -1;
    p = ((p % n) + n) % n;
  }
  return atOrder(p);
}

int PlayQueue::peekNext() const {
  if (size() == 0) return -1;
  if (current_ < 0) return atOrder(0);
  if (repeat_ == RepeatMode::One) return current_;
  return stepFrom(orderPos(), 1, repeat_ == RepeatMode::All);
}

int PlayQueue::advance() {
  const int i = peekNext();
  if (i >= 0) current_ = i;  // the end of the queue: the last song stays chosen, the player stops
  return i;
}

int PlayQueue::next() {
  if (size() == 0) return -1;
  const int i = current_ < 0 ? atOrder(0) : stepFrom(orderPos(), 1, repeat_ != RepeatMode::Off);
  if (i >= 0) current_ = i;
  return i;
}

int PlayQueue::previous() {
  if (current_ < 0) return -1;
  const int i = stepFrom(orderPos(), -1, repeat_ != RepeatMode::Off);
  if (i >= 0) current_ = i;
  return i;
}

}  // namespace rancha
