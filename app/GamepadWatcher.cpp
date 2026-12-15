#include "GamepadWatcher.h"

#include <QGuiApplication>
#include <QWindow>

#include <array>

#ifdef RANCHA_HAVE_SDL2
#include <SDL.h>
#endif

GamepadWatcher::GamepadWatcher(QObject* parent) : QObject(parent) {
  timer_.setInterval(16);  // about one frame
  timer_.setTimerType(Qt::PreciseTimer);
  connect(&timer_, &QTimer::timeout, this, &GamepadWatcher::poll);
  clock_.start();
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
  if (value == enabled_) return;
  enabled_ = value;
  if (enabled_) {
    ensureSdl();
    openFirst();
    resetHeld();
    timer_.start();
    poll();
  } else {
    timer_.stop();
    resetHeld();
  }
  emit enabledChanged();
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
      break;
    }
  }
  setConnected(pad_ != nullptr);
#endif
}

void GamepadWatcher::closeController() {
#ifdef RANCHA_HAVE_SDL2
  if (pad_) {
    SDL_GameControllerClose(pad_);
    pad_ = nullptr;
  }
  setConnected(false);
#endif
}

void GamepadWatcher::poll() {
#ifdef RANCHA_HAVE_SDL2
  if (!enabled_) return;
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
  if (!pad_) {
    openFirst();
    resetHeld();
    return;
  }

  // Only while this app is the active window (as document.hasFocus() in the Electron app):
  // the controller must not move Big Picture while the user is in another program.
  const QWindow* focused = QGuiApplication::focusWindow();
  const bool active = (focused && focused->isActive()) ||
                      QGuiApplication::applicationState() == Qt::ApplicationActive;
  if (!active) {
    resetHeld();
    return;
  }

  // The browser Gamepad API's micro-standard layout, so the tested core logic stays the same.
  rancha::PadSnapshot snapshot;
  const auto button = [this](SDL_GameControllerButton which) {
    return SDL_GameControllerGetButton(pad_, which) != 0;
  };
  const auto axis = [this](SDL_GameControllerAxis which) {
    return static_cast<double>(SDL_GameControllerGetAxis(pad_, which)) / 32767.0;
  };
  snapshot.buttons[0] = button(SDL_CONTROLLER_BUTTON_A);
  snapshot.buttons[1] = button(SDL_CONTROLLER_BUTTON_B);
  snapshot.buttons[2] = button(SDL_CONTROLLER_BUTTON_X);
  snapshot.buttons[3] = button(SDL_CONTROLLER_BUTTON_Y);
  snapshot.buttons[4] = button(SDL_CONTROLLER_BUTTON_LEFTSHOULDER);   // LB -> prev
  snapshot.buttons[5] = button(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER);  // RB -> next
  snapshot.buttons[6] = axis(SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 0.6;  // LT -> page up
  snapshot.buttons[7] = axis(SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 0.6; // RT -> page down
  snapshot.buttons[8] = button(SDL_CONTROLLER_BUTTON_BACK);           // select
  snapshot.buttons[9] = button(SDL_CONTROLLER_BUTTON_START);          // start
  snapshot.buttons[12] = button(SDL_CONTROLLER_BUTTON_DPAD_UP);
  snapshot.buttons[13] = button(SDL_CONTROLLER_BUTTON_DPAD_DOWN);
  snapshot.buttons[14] = button(SDL_CONTROLLER_BUTTON_DPAD_LEFT);
  snapshot.buttons[15] = button(SDL_CONTROLLER_BUTTON_DPAD_RIGHT);
  snapshot.axes[0] = axis(SDL_CONTROLLER_AXIS_LEFTX);
  snapshot.axes[1] = axis(SDL_CONTROLLER_AXIS_LEFTY);
  snapshot.axes[2] = axis(SDL_CONTROLLER_AXIS_RIGHTX);
  snapshot.axes[3] = axis(SDL_CONTROLLER_AXIS_RIGHTY);

  const auto held = rancha::heldPadActions(snapshot);
  for (const rancha::PadAction fired : rancha::stepPadRepeat(repeat_, held, clock_.elapsed()))
    emit action(QString::fromLatin1(rancha::toString(fired)));
#else
  Q_UNUSED(enabled_);
#endif
}
