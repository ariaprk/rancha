#pragma once
// GAMEPAD (R7): the controller, turned into "presses". Pure logic (no SDL, no window), so it can
// be tested. Port of the Electron app's src/renderer/src/lib/gamepadMath.ts.
//
// A standard controller layout is assumed (Xbox / PlayStation / Steam Deck all report it). The
// button indexes below are the browser Gamepad API indexes; GamepadWatcher maps SDL2's controller
// buttons onto them, so this logic stays the same on Linux and Windows.
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string_view>
#include <vector>

namespace rancha {

enum class PadAction {
  Left,
  Right,
  Up,
  Down,
  Confirm,  // A
  Back,     // B
  X,        // X: favorite
  Y,        // Y
  Prev,     // LB
  Next,     // RB
  PageUp,   // LT
  PageDown, // RT
  Select,
  Start
};

const char* toString(PadAction action);
std::optional<PadAction> padActionFromString(std::string_view text);

/// Which standard (browser layout) button belongs to which action.
std::optional<PadAction> padActionForButton(int index);

/// What the controller reports right now (a simplified `Gamepad`).
struct PadSnapshot {
  std::array<bool, 16> buttons{};
  std::array<double, 4> axes{};  // left stick x, y, right stick x, y
};

inline constexpr double kPadStickThreshold = 0.55;
inline constexpr std::int64_t kPadRepeatDelayMs = 380;
inline constexpr std::int64_t kPadRepeatEveryMs = 95;

/// Which actions are held in this snapshot. `stickThreshold` is how far the stick must lean (0..1);
/// the default is kPadStickThreshold; the Controller settings let the user pick it (deadzone).
std::set<PadAction> heldPadActions(const PadSnapshot& snapshot, double stickThreshold = kPadStickThreshold);

struct PadRepeatState {
  struct Entry {
    std::int64_t since = 0;
    std::int64_t last = 0;
  };
  std::map<PadAction, Entry> held;
};

/// Call once per frame with the held actions. Returns the actions that "fire" now: once when
/// pressed, and (for directions and triggers) again and again while held.
std::vector<PadAction> stepPadRepeat(PadRepeatState& state, const std::set<PadAction>& held, std::int64_t nowMs);

/// The key a pad action stands for in screens that only know the keyboard (reader, game page).
/// Empty for actions with no matching key.
std::string_view padActionKey(PadAction action);

}  // namespace rancha
