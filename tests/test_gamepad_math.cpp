#include <set>
#include <string>

#include "check.h"
#include "rancha/gamepad_math.h"

using namespace rancha;

void testGamepadMath() {
  PadSnapshot snapshot;
  snapshot.buttons[0] = true;   // A -> confirm
  snapshot.buttons[1] = true;   // B -> back
  snapshot.buttons[2] = true;   // X -> favorite
  snapshot.buttons[9] = true;   // start
  snapshot.buttons[12] = true;  // D-pad up
  snapshot.buttons[14] = true;  // D-pad left
  const auto held = heldPadActions(snapshot);
  CHECK(held.count(PadAction::Confirm) == 1);
  CHECK(held.count(PadAction::Back) == 1);
  CHECK(held.count(PadAction::X) == 1);
  CHECK(held.count(PadAction::Start) == 1);
  CHECK(held.count(PadAction::Up) == 1);
  CHECK(held.count(PadAction::Left) == 1);
  CHECK(held.count(PadAction::Right) == 0);

  // The left stick: the stronger direction wins; the threshold is exact.
  PadSnapshot stick;
  stick.axes = {0.90, -0.80, 0.0, 0.0};
  const auto sideways = heldPadActions(stick);
  CHECK(sideways.count(PadAction::Right) == 1);
  CHECK(sideways.count(PadAction::Up) == 0);
  stick.axes = {0.20, -0.60, 0.0, 0.0};
  CHECK(heldPadActions(stick).count(PadAction::Up) == 1);
  stick.axes = {kPadStickThreshold, 0.0, 0.0, 0.0};
  CHECK(heldPadActions(stick).count(PadAction::Right) == 1);
  stick.axes = {kPadStickThreshold - 0.01, 0.0, 0.0, 0.0};
  CHECK(heldPadActions(stick).empty());

  // Button mapping (browser indexes; GamepadWatcher maps SDL onto these).
  CHECK(padActionForButton(0) == std::optional<PadAction>(PadAction::Confirm));
  CHECK(padActionForButton(4) == std::optional<PadAction>(PadAction::Prev));
  CHECK(padActionForButton(6) == std::optional<PadAction>(PadAction::PageUp));
  CHECK(padActionForButton(15) == std::optional<PadAction>(PadAction::Right));
  CHECK(!padActionForButton(10).has_value() && !padActionForButton(-1).has_value());

  // Repeating: once on press, then after 380 ms, at most every 95 ms.
  PadRepeatState state;
  std::set<PadAction> directions = {PadAction::Down};
  auto fired = stepPadRepeat(state, directions, 1000);
  CHECK(fired.size() == 1 && fired[0] == PadAction::Down);
  CHECK(stepPadRepeat(state, directions, 1200).empty());
  CHECK(stepPadRepeat(state, directions, 1379).empty());
  fired = stepPadRepeat(state, directions, 1380);
  CHECK(fired.size() == 1 && fired[0] == PadAction::Down);
  CHECK(stepPadRepeat(state, directions, 1470).empty());
  fired = stepPadRepeat(state, directions, 1475);
  CHECK(fired.size() == 1 && fired[0] == PadAction::Down);
  // Released, then pressed again: fires at once.
  stepPadRepeat(state, {}, 1500);
  fired = stepPadRepeat(state, directions, 1600);
  CHECK(fired.size() == 1);

  // A button that is not a direction does not repeat while held.
  PadRepeatState buttonState;
  const std::set<PadAction> confirm = {PadAction::Confirm};
  CHECK(stepPadRepeat(buttonState, confirm, 0).size() == 1);
  CHECK(stepPadRepeat(buttonState, confirm, 5000).empty());

  // String names and the keyboard keys used over the reader / game page.
  CHECK(std::string(toString(PadAction::PageDown)) == "pageDown");
  CHECK(padActionFromString("pageDown") == std::optional<PadAction>(PadAction::PageDown));
  CHECK(!padActionFromString("nope").has_value());
  CHECK(padActionKey(PadAction::Confirm) == "Return");
  CHECK(padActionKey(PadAction::Back) == "Escape");
  CHECK(padActionKey(PadAction::X).empty());
}
