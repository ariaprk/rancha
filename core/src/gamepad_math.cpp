#include "rancha/gamepad_math.h"

#include <algorithm>
#include <cmath>

namespace rancha {

const char* toString(PadAction action) {
  switch (action) {
    case PadAction::Left: return "left";
    case PadAction::Right: return "right";
    case PadAction::Up: return "up";
    case PadAction::Down: return "down";
    case PadAction::Confirm: return "confirm";
    case PadAction::Back: return "back";
    case PadAction::X: return "x";
    case PadAction::Y: return "y";
    case PadAction::Prev: return "prev";
    case PadAction::Next: return "next";
    case PadAction::PageUp: return "pageUp";
    case PadAction::PageDown: return "pageDown";
    case PadAction::Select: return "select";
    case PadAction::Start: return "start";
  }
  return "";
}

std::optional<PadAction> padActionFromString(std::string_view text) {
  for (int i = 0; i <= static_cast<int>(PadAction::Start); ++i) {
    const auto action = static_cast<PadAction>(i);
    if (text == toString(action)) return action;
  }
  return std::nullopt;
}

std::optional<PadAction> padActionForButton(int index) {
  switch (index) {
    case 0: return PadAction::Confirm;
    case 1: return PadAction::Back;
    case 2: return PadAction::X;
    case 3: return PadAction::Y;
    case 4: return PadAction::Prev;
    case 5: return PadAction::Next;
    case 6: return PadAction::PageUp;
    case 7: return PadAction::PageDown;
    case 8: return PadAction::Select;
    case 9: return PadAction::Start;
    case 12: return PadAction::Up;
    case 13: return PadAction::Down;
    case 14: return PadAction::Left;
    case 15: return PadAction::Right;
    default: return std::nullopt;
  }
}

namespace {

bool repeats(PadAction action) {
  switch (action) {
    case PadAction::Left:
    case PadAction::Right:
    case PadAction::Up:
    case PadAction::Down:
    case PadAction::PageUp:
    case PadAction::PageDown: return true;
    default: return false;
  }
}

}  // namespace

std::set<PadAction> heldPadActions(const PadSnapshot& snapshot, double stickThreshold) {
  const double threshold = std::isfinite(stickThreshold) ? std::clamp(stickThreshold, 0.05, 0.99) : kPadStickThreshold;
  std::set<PadAction> held;
  for (int index = 0; index < static_cast<int>(snapshot.buttons.size()); ++index) {
    if (!snapshot.buttons[static_cast<std::size_t>(index)]) continue;
    if (const auto action = padActionForButton(index)) held.insert(*action);
  }
  const double x = snapshot.axes[0];
  const double y = snapshot.axes[1];
  // The stick moves along its stronger direction only (no diagonals).
  if (std::abs(x) >= std::abs(y)) {
    if (x <= -threshold) held.insert(PadAction::Left);
    else if (x >= threshold) held.insert(PadAction::Right);
  } else if (y <= -threshold) {
    held.insert(PadAction::Up);
  } else if (y >= threshold) {
    held.insert(PadAction::Down);
  }
  return held;
}

std::vector<PadAction> stepPadRepeat(PadRepeatState& state, const std::set<PadAction>& held, std::int64_t nowMs) {
  std::vector<PadAction> fired;
  for (auto it = state.held.begin(); it != state.held.end();) {
    if (!held.count(it->first)) it = state.held.erase(it);
    else ++it;
  }
  for (const PadAction action : held) {
    const auto found = state.held.find(action);
    if (found == state.held.end()) {
      state.held.emplace(action, PadRepeatState::Entry{nowMs, nowMs});
      fired.push_back(action);
    } else if (repeats(action) && nowMs - found->second.since >= kPadRepeatDelayMs &&
               nowMs - found->second.last >= kPadRepeatEveryMs) {
      found->second.last = nowMs;
      fired.push_back(action);
    }
  }
  return fired;
}

std::string_view padActionKey(PadAction action) {
  switch (action) {
    case PadAction::Left: return "Left";
    case PadAction::Right: return "Right";
    case PadAction::Up: return "Up";
    case PadAction::Down: return "Down";
    case PadAction::Confirm: return "Return";
    case PadAction::Back: return "Escape";
    case PadAction::PageUp: return "PageUp";
    case PadAction::PageDown: return "PageDown";
    default: return {};
  }
}

}  // namespace rancha
