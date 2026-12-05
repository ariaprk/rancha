#pragma once
// GAMEPAD (R7): watches the first connected controller and reports the same actions as the
// Electron app's gamepad.ts (A = confirm, B = back, X = favorite, stick / D-pad = directions...).
// SDL2 is optional: without it the class still exists, `available` is false and only the
// keyboard / mouse work. Big Picture switches `enabled` on while it is open.
#include <QElapsedTimer>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

#include "rancha/gamepad_math.h"

struct _SDL_GameController;
typedef struct _SDL_GameController SDL_GameController;

class GamepadWatcher : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON

  Q_PROPERTY(bool available READ available CONSTANT)  // built with SDL2 support
  Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY enabledChanged)
  Q_PROPERTY(bool connected READ connected NOTIFY connectedChanged)

 public:
  explicit GamepadWatcher(QObject* parent = nullptr);
  ~GamepadWatcher() override;

  bool available() const;
  bool enabled() const { return enabled_; }
  void setEnabled(bool value);
  bool connected() const { return connected_; }

  /// The key a pad action stands for in screens that only know the keyboard ("" = none).
  Q_INVOKABLE QString keyForAction(const QString& action) const;

 signals:
  void enabledChanged();
  void connectedChanged();
  void action(const QString& action);  // left | right | up | down | confirm | back | x | y | ...

 private:
  void poll();
  bool ensureSdl();
  void openFirst();
  void closeController();
  void setConnected(bool value);
  void resetHeld();

  bool enabled_ = false;
  bool connected_ = false;
  bool sdlTried_ = false;
  bool sdlReady_ = false;
  SDL_GameController* pad_ = nullptr;
  QTimer timer_;
  QElapsedTimer clock_;
  rancha::PadRepeatState repeat_;
};
