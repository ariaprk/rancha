#include "GamepadWatcher.h"

#include <QGuiApplication>
#include <QWindow>

#include <algorithm>
#include <array>
#include <cmath>

#include "SettingsAccess.h"

#ifdef RANCHA_HAVE_SDL2
#include <SDL.h>
#endif

namespace {

constexpr std::array<int, 16> kIdentity{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};

// "0,1,2,...": 16 comma-separated button indexes, each 0..15 once (logical -> physical). Bad text = identity.
std::array<int, 16> parseMapping(const std::string& text) {
  std::array<int, 16> out{};
  std::array<bool, 16> seen{};
  std::size_t start = 0;
  int count = 0;
  while (start <= text.size() && count < 16) {
    const std::size_t comma = text.find(',', start);
    const std::string part = text.substr(start, comma == std::string::npos ? std::string::npos : comma - start);
    if (part.empty() || part.size() > 2) return kIdentity;
    for (const char c : part)
      if (c < '0' || c > '9') return kIdentity;
    const int number = std::stoi(part);
    if (number < 0 || number > 15 || seen[static_cast<std::size_t>(number)]) return kIdentity;
    seen[static_cast<std::size_t>(number)] = true;
    out[static_cast<std::size_t>(count++)] = number;
    if (comma == std::string::npos) break;
    start = comma + 1;
  }
  if (count != 16) return kIdentity;
  return out;
}

}  // namespace

GamepadWatcher::GamepadWatcher(QObject* parent) : QObject(parent) {
  timer_.setInterval(16);  // about one frame
  timer_.setTimerType(Qt::PreciseTimer);
  connect(&timer_, &QTimer::timeout, this, &GamepadWatcher::poll);
  clock_.start();
  reloadSettings();
}

GamepadWatcher::~GamepadWatcher() {
#ifdef RANCHA_HAVE_SDL2
  closeController();
  if (sdlReady_) SDL_QuitSubSystem(SDL_INIT_GAMECONTROLLER);
#endif
}

bool GamepadWatcher::available() const {
#ifdef RANCHA_HAVE_SDL2
  return true;
#else
  return false;
#endif
}

void GamepadWatcher::setEnabled(bool value) {
  if (value == bigPicture_) return;
  bigPicture_ = value;
  updateTimer();
  emit enabledChanged();
}

void GamepadWatcher::setNavigation(bool value) {
  if (value == navigation_) return;
  navigation_ = value;
  updateTimer();
  emit enabledChanged();
}

void GamepadWatcher::setTesting(bool value) {
  if (value == testing_) return;
  testing_ = value;
  updateTimer();
  emit enabledChanged();
}

void GamepadWatcher::beginCapture() {
  if (!available() || capturing_) return;
  capturing_ = true;
  capturePrev_.fill(false);
  resetHeld();
  updateTimer();
  emit captureChanged();
}

void GamepadWatcher::cancelCapture() {
  if (!capturing_) return;
  capturing_ = false;
  capturePrev_.fill(false);
  resetHeld();
  if (!enabled()) {
    timer_.stop();
    if (!stickState_.isEmpty()) {
      stickState_.clear();
      emit stickStateChanged();
    }
  }
  emit captureChanged();
}

void GamepadWatcher::updateTimer() {
  if (enabled()) {
    ensureSdl();
    openFirst();
    resetHeld();
    if (!timer_.isActive()) timer_.start();
    poll();
  } else {
    timer_.stop();
    resetHeld();
    if (!stickState_.isEmpty()) {
      stickState_.clear();
      emit stickStateChanged();
    }
  }
}

void GamepadWatcher::reloadSettings() {
  auto* store = sharedSettingsStoreOrNull();
  if (!store) {
    applySettings();
    emit layoutChanged();
    return;
  }
  const rancha::Settings& s = store->get();
  glyphs_ = s.gamepadGlyphs;
  confirm_ = s.gamepadConfirm;
  mappingText_ = s.gamepadMapping;
  vibration_ = s.gamepadVibration;
  vibrationStrength_ = s.gamepadVibrationStrength;
  deadzone_ = s.gamepadDeadzone;
  applySettings();
  emit layoutChanged();
}

void GamepadWatcher::applySettings() {
  logicalToPhysical_ = parseMapping(mappingText_);
  // The confirm button is the south button (A / cross), or the east one (B / circle) when chosen or on Nintendo
  // controllers: the two swap. A remap of those buttons is kept: the swap applies on top of it.
  if (confirmLayout() == QLatin1String("east")) std::swap(logicalToPhysical_[0], logicalToPhysical_[1]);
}

QString GamepadWatcher::glyphStyle() const {
  if (glyphs_ != "auto") return QString::fromStdString(glyphs_);
  const QString name = deviceName_.toLower();
  if (name.contains("dualsense") || name.contains("dualshock") || name.contains("playstation") ||
      name.contains("sony") || name.contains("ps5") || name.contains("ps4") || name.contains("ps3"))
    return QStringLiteral("playstation");
  if (name.contains("nintendo") || name.contains("switch") || name.contains("joy-con") ||
      name.contains("pro controller"))
    return QStringLiteral("nintendo");
  if (name.contains("steam")) return QStringLiteral("steam");
  return QStringLiteral("xbox");
}

QString GamepadWatcher::confirmLayout() const {
  if (confirm_ == "south" || confirm_ == "east") return QString::fromStdString(confirm_);
  return glyphStyle() == QLatin1String("nintendo") ? QStringLiteral("east") : QStringLiteral("south");
}

void GamepadWatcher::resetHeld() { repeat_.held.clear(); }

QString GamepadWatcher::keyForAction(const QString& action) const {
  const auto parsed = rancha::padActionFromString(action.toStdString());
  if (!parsed) return {};
  return QString::fromLatin1(rancha::padActionKey(*parsed));
}

bool GamepadWatcher::ensureSdl() {
#ifdef RANCHA_HAVE_SDL2
  if (sdlTried_) return sdlReady_;
  sdlTried_ = true;
  if (SDL_Init(SDL_INIT_GAMECONTROLLER) != 0) {
    qWarning("The game controller support could not start: %s", SDL_GetError());
    return false;
  }
  SDL_GameControllerEventState(SDL_ENABLE);
  sdlReady_ = true;
  return true;
#else
  return false;
#endif
}

void GamepadWatcher::setConnected(bool value) {
  if (value == connected_) return;
  connected_ = value;
  emit connectedChanged();
}

void GamepadWatcher::openFirst() {
#ifdef RANCHA_HAVE_SDL2
  if (!sdlReady_) return;
  if (pad_) return;
  const int count = SDL_NumJoysticks();
  for (int i = 0; i < count; ++i) {
    if (!SDL_IsGameController(i)) continue;
    pad_ = SDL_GameControllerOpen(i);
    if (pad_) {
      SDL_GameControllerEventState(SDL_ENABLE);
      const char* name = SDL_GameControllerName(pad_);
      deviceName_ = QString::fromUtf8(name ? name : "Controller");
      break;
    }
  }
  if (pad_) {
    configureController();
    const bool wasConnected = connected_;
    setConnected(true);
    refreshDevices();
    updateBattery();
    emit deviceChanged();
    emit layoutChanged();
    if (!wasConnected) emit controllerConnected(deviceName_);
  }
#endif
}

void GamepadWatcher::configureController() {
#ifdef RANCHA_HAVE_SDL2
  rawStickAxis_ = {-1, -1, -1, -1};
  triggerRest_ = {-32768.0, -32768.0};
  if (!pad_) return;
  SDL_Joystick* joystick = SDL_GameControllerGetJoystick(pad_);
  if (!joystick) return;
  const int numAxes = SDL_JoystickNumAxes(joystick);
  const int numButtons = SDL_JoystickNumButtons(joystick);
  // Some Linux controller mappings point a stick at a joystick axis the device does not have (for example the
  // DragonRise / Microntek USB Joystick maps right stick Y to a missing axis 4, so the right stick is dead or
  // moves the wrong way). When any stick axis is missing or out of range, use the standard 4-axis layout instead.
  const std::array<SDL_GameControllerAxis, 4> stickAxes{SDL_CONTROLLER_AXIS_LEFTX, SDL_CONTROLLER_AXIS_LEFTY,
                                                        SDL_CONTROLLER_AXIS_RIGHTX,
                                                        SDL_CONTROLLER_AXIS_RIGHTY};
  bool broken = false;
  for (const SDL_GameControllerAxis axis : stickAxes) {
    const SDL_GameControllerButtonBind bind = SDL_GameControllerGetBindForAxis(pad_, axis);
    if (bind.bindType != SDL_CONTROLLER_BINDTYPE_AXIS || bind.value.axis < 0 || bind.value.axis >= numAxes)
      broken = true;
  }
  if (broken && numAxes >= 4) rawStickAxis_ = {0, 1, 2, 3};

  // Trigger axes do not always rest at -32768: many pads center them at 0 (which would read 50% untouched).
  // Remember each trigger axis' resting value and measure the pull from there.
  const std::array<SDL_GameControllerAxis, 2> triggerAxes{SDL_CONTROLLER_AXIS_TRIGGERLEFT,
                                                          SDL_CONTROLLER_AXIS_TRIGGERRIGHT};
  for (std::size_t i = 0; i < triggerAxes.size(); ++i) {
    const SDL_GameControllerButtonBind bind = SDL_GameControllerGetBindForAxis(pad_, triggerAxes[i]);
    if (bind.bindType == SDL_CONTROLLER_BINDTYPE_AXIS && bind.value.axis >= 0 && bind.value.axis < numAxes) {
#if SDL_VERSION_ATLEAST(2, 0, 9)
      Sint16 initial = 0;
      if (SDL_JoystickGetAxisInitialState(joystick, bind.value.axis, &initial))
        triggerRest_[i] = std::clamp(static_cast<double>(initial), -32768.0, 32767.0);
#endif
    } else if (bind.bindType == SDL_CONTROLLER_BINDTYPE_BUTTON && bind.value.button >= 0 &&
               bind.value.button < numButtons) {
      // Digital trigger (a plain button): it reads 0 or 100%, never 50% at rest.
      triggerRest_[i] = -32768.0;
    }
  }
#endif
}

void GamepadWatcher::closeController() {
#ifdef RANCHA_HAVE_SDL2
  if (pad_) {
    SDL_GameControllerClose(pad_);
    pad_ = nullptr;
  }
  rawStickAxis_ = {-1, -1, -1, -1};
  triggerRest_ = {-32768.0, -32768.0};
  deviceName_.clear();
  battery_ = -1;
  refreshDevices();
  updateBattery();
  emit deviceChanged();
  emit layoutChanged();
  setConnected(false);
#endif
}

void GamepadWatcher::refreshDevices() {
  QVariantList list;
#ifdef RANCHA_HAVE_SDL2
  if (sdlReady_) {
    const int count = SDL_NumJoysticks();
    for (int i = 0; i < count; ++i) {
      if (!SDL_IsGameController(i)) continue;
      const char* name = SDL_GameControllerNameForIndex(i);
      QVariantMap entry{{QStringLiteral("index"), i},
                        {QStringLiteral("name"), QString::fromUtf8(name ? name : "Controller")},
                        {QStringLiteral("connected"), false}};
#if SDL_VERSION_ATLEAST(2, 0, 6)
      entry[QStringLiteral("vendor")] = SDL_JoystickGetDeviceVendor(i);
      entry[QStringLiteral("product")] = SDL_JoystickGetDeviceProduct(i);
#endif
#if SDL_VERSION_ATLEAST(2, 0, 4)
      if (pad_) {
        SDL_Joystick* joystick = SDL_GameControllerGetJoystick(pad_);
        if (joystick && SDL_JoystickInstanceID(joystick) == SDL_JoystickGetDeviceInstanceID(i))
          entry[QStringLiteral("connected")] = true;
      }
#endif
      list.append(entry);
    }
  }
#endif
  if (list != controllers_) {
    controllers_ = list;
    emit deviceChanged();
  }
}

void GamepadWatcher::updateBattery() {
  int level = -1;
#ifdef RANCHA_HAVE_SDL2
#if SDL_VERSION_ATLEAST(2, 0, 4)
  if (pad_) {
    if (SDL_Joystick* joystick = SDL_GameControllerGetJoystick(pad_)) {
      switch (SDL_JoystickCurrentPowerLevel(joystick)) {
        case SDL_JOYSTICK_POWER_WIRED:
        case SDL_JOYSTICK_POWER_FULL: level = 100; break;
        case SDL_JOYSTICK_POWER_MEDIUM: level = 50; break;
        case SDL_JOYSTICK_POWER_LOW: level = 15; break;
        case SDL_JOYSTICK_POWER_EMPTY: level = 5; break;
        default: level = -1; break;
      }
    }
  }
#endif
#endif
  if (level != battery_) {
    battery_ = level;
    emit deviceChanged();
  }
}

bool GamepadWatcher::rumble(int low, int high, int ms) {
#ifdef RANCHA_HAVE_SDL2
#if SDL_VERSION_ATLEAST(2, 0, 9)
  if (!pad_ || !vibration_) return false;
  const double scale = std::clamp(vibrationStrength_, 0, 100) / 100.0;
  const auto lo = static_cast<Uint16>(std::clamp(low, 0, 100) * 655.35 * scale);
  const auto hi = static_cast<Uint16>(std::clamp(high, 0, 100) * 655.35 * scale);
  return SDL_GameControllerRumble(pad_, lo, hi, static_cast<Uint32>(std::max(0, ms))) == 0;
#else
  Q_UNUSED(low);
  Q_UNUSED(high);
  Q_UNUSED(ms);
#endif
#endif
  return false;
}

void GamepadWatcher::poll() {
#ifdef RANCHA_HAVE_SDL2
  if (!enabled()) return;
  if (!ensureSdl()) return;

  SDL_Event event;
  while (SDL_PollEvent(&event)) {
    if (event.type == SDL_CONTROLLERDEVICEADDED) {
      openFirst();
    } else if (event.type == SDL_CONTROLLERDEVICEREMOVED && pad_) {
      SDL_Joystick* joystick = SDL_GameControllerGetJoystick(pad_);
      if (joystick && SDL_JoystickInstanceID(joystick) == event.cdevice.which) closeController();
    }
  }
  ++tick_;
  if (tick_ % 60 == 0) {
    refreshDevices();
    updateBattery();
  }
  if (!pad_) {
    openFirst();
    resetHeld();
    QVariantMap empty{{QStringLiteral("connected"), false},
                      {QStringLiteral("leftX"), 0.0}, {QStringLiteral("leftY"), 0.0},
                      {QStringLiteral("rightX"), 0.0}, {QStringLiteral("rightY"), 0.0},
                      {QStringLiteral("lt"), 0.0}, {QStringLiteral("rt"), 0.0},
                      {QStringLiteral("buttons"), QVariantList{}},
                      {QStringLiteral("held"), QVariantList{}}};
    if (empty != stickState_ && (testing_ || !stickState_.isEmpty())) {
      stickState_ = empty;
      emit stickStateChanged();
    }
    return;
  }

  // Raw physical buttons (the standard controller layout), before the user's remap.
  SDL_Joystick* joystick = SDL_GameControllerGetJoystick(pad_);
  const int numButtons = joystick ? SDL_JoystickNumButtons(joystick) : 0;
  const auto button = [this](SDL_GameControllerButton which) {
    return SDL_GameControllerGetButton(pad_, which) != 0;
  };
  const auto stickAxis = [this, joystick](int index, SDL_GameControllerAxis which) {
    // The fallback raw axis (configureController) is read straight from the joystick; otherwise SDL's mapping.
    const int raw = rawStickAxis_[static_cast<std::size_t>(index)];
    const Sint16 value = (raw >= 0 && joystick) ? SDL_JoystickGetAxis(joystick, raw)
                                                : SDL_GameControllerGetAxis(pad_, which);
    return std::clamp(static_cast<double>(value) / 32767.0, -1.0, 1.0);
  };
  const auto trigger = [this, joystick, numButtons](std::size_t index, SDL_GameControllerAxis which) {
    const SDL_GameControllerButtonBind bind = SDL_GameControllerGetBindForAxis(pad_, which);
    if (bind.bindType == SDL_CONTROLLER_BINDTYPE_BUTTON) {
      // Digital trigger (a plain button, e.g. the DragonRise / Microntek pads): 0% or 100%, not 50% in between.
      if (joystick && bind.value.button >= 0 && bind.value.button < numButtons)
        return SDL_JoystickGetButton(joystick, bind.value.button) ? 1.0 : 0.0;
      return 0.0;
    }
    if (bind.bindType != SDL_CONTROLLER_BINDTYPE_AXIS) return 0.0;
    const double value = static_cast<double>(SDL_GameControllerGetAxis(pad_, which));
    const double rest = triggerRest_[index];
    const double span = 32767.0 - rest;
    if (span <= 1.0) return 0.0;
    return std::clamp((value - rest) / span, 0.0, 1.0);
  };
  std::array<bool, 16> physical{};
  physical[0] = button(SDL_CONTROLLER_BUTTON_A);
  physical[1] = button(SDL_CONTROLLER_BUTTON_B);
  physical[2] = button(SDL_CONTROLLER_BUTTON_X);
  physical[3] = button(SDL_CONTROLLER_BUTTON_Y);
  physical[4] = button(SDL_CONTROLLER_BUTTON_LEFTSHOULDER);
  physical[5] = button(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER);
  const double lt = trigger(0, SDL_CONTROLLER_AXIS_TRIGGERLEFT);
  const double rt = trigger(1, SDL_CONTROLLER_AXIS_TRIGGERRIGHT);
  physical[6] = lt > 0.65;
  physical[7] = rt > 0.65;
  physical[8] = button(SDL_CONTROLLER_BUTTON_BACK);
  physical[9] = button(SDL_CONTROLLER_BUTTON_START);
  physical[10] = button(SDL_CONTROLLER_BUTTON_LEFTSTICK);
  physical[11] = button(SDL_CONTROLLER_BUTTON_RIGHTSTICK);
  physical[12] = button(SDL_CONTROLLER_BUTTON_DPAD_UP);
  physical[13] = button(SDL_CONTROLLER_BUTTON_DPAD_DOWN);
  physical[14] = button(SDL_CONTROLLER_BUTTON_DPAD_LEFT);
  physical[15] = button(SDL_CONTROLLER_BUTTON_DPAD_RIGHT);
  const std::array<double, 4> axes{stickAxis(0, SDL_CONTROLLER_AXIS_LEFTX), stickAxis(1, SDL_CONTROLLER_AXIS_LEFTY),
                                   stickAxis(2, SDL_CONTROLLER_AXIS_RIGHTX), stickAxis(3, SDL_CONTROLLER_AXIS_RIGHTY)};

  // Only while this app is the active window (as document.hasFocus() in the Electron app):
  // the controller must not move the app while the user is in another program.
  const QWindow* focused = QGuiApplication::focusWindow();
  const bool active = (focused && focused->isActive()) ||
                      QGuiApplication::applicationState() == Qt::ApplicationActive;
  if (!active) {
    resetHeld();
    return;
  }

  // The remap picker (Settings > Controller): report the first physical button newly pressed and stop listening.
  if (capturing_) {
    resetHeld();
    for (int i = 0; i < 16; ++i) {
      if (physical[static_cast<std::size_t>(i)] && !capturePrev_[static_cast<std::size_t>(i)]) {
        capturePrev_ = physical;
        capturing_ = false;
        if (!enabled()) timer_.stop();
        emit captured(i);
        emit captureChanged();
        return;
      }
    }
    capturePrev_ = physical;
    return;
  }

  // The remap (logical -> physical) turns the physical buttons into the standard layout the tested core logic reads.
  rancha::PadSnapshot snapshot;
  for (int logical = 0; logical < 16; ++logical) {
    const int physicalIndex = logicalToPhysical_[static_cast<std::size_t>(logical)];
    snapshot.buttons[static_cast<std::size_t>(logical)] = physical[static_cast<std::size_t>(physicalIndex)];
  }
  snapshot.axes[0] = axes[0];
  snapshot.axes[1] = axes[1];
  snapshot.axes[2] = axes[2];
  snapshot.axes[3] = axes[3];

  const auto held = rancha::heldPadActions(snapshot, deadzone_ / 100.0);
  for (const rancha::PadAction fired : rancha::stepPadRepeat(repeat_, held, clock_.elapsed()))
    emit action(QString::fromLatin1(rancha::toString(fired)));

  // Live state for the Controller tester (and the diagram's pressed highlights).
  if (testing_ || !stickState_.isEmpty()) {
    QVariantMap state;
    state[QStringLiteral("connected")] = true;
    state[QStringLiteral("leftX")] = axes[0];
    state[QStringLiteral("leftY")] = axes[1];
    state[QStringLiteral("rightX")] = axes[2];
    state[QStringLiteral("rightY")] = axes[3];
    state[QStringLiteral("lt")] = lt;
    state[QStringLiteral("rt")] = rt;
    QVariantList buttons;
    for (int i = 0; i < 16; ++i) buttons.append(physical[static_cast<std::size_t>(i)]);
    state[QStringLiteral("buttons")] = buttons;
    QVariantList heldList;
    for (const rancha::PadAction action : held) heldList.append(QString::fromLatin1(rancha::toString(action)));
    state[QStringLiteral("held")] = heldList;
    if (state != stickState_ || (testing_ && tick_ % 2 == 0)) {
      stickState_ = state;
      emit stickStateChanged();
    }
  }
#endif
}

void GamepadWatcher::rescanDevices() {
  if (!ensureSdl()) return;
  openFirst();
  refreshDevices();
  updateBattery();
  emit deviceChanged();
}
