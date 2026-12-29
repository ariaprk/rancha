#pragma once
// GAMEPAD (R7, R10 controller settings): watches the connected controller(s) through SDL2 and reports the same
// actions as the Electron app's gamepad.ts (A = confirm, B = back, X = favorite, stick / D-pad = directions...).
// SDL2 is optional: without it the class still exists, `available` is false and only the keyboard / mouse work.
// Big Picture switches `enabled` on while it is open; `navigation` (Settings > Controller) keeps it on for the
// library and the game screen too; `testing` keeps it on for the live tester tab. The button remap (logical ->
// physical), confirm layout, stick deadzone and vibration strength come from settings.json (reloadSettings()).
#include <QElapsedTimer>
#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

#include <array>
#include <string>

#include "rancha/gamepad_math.h"

struct _SDL_GameController;
typedef struct _SDL_GameController SDL_GameController;

class GamepadWatcher : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON

  Q_PROPERTY(bool available READ available CONSTANT)  // built with SDL2 support
  // Big Picture open: the watcher is on together with `navigation` and `testing`.
  Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY enabledChanged)
  // Settings > Controller: the controller also drives the library and the game screen.
  Q_PROPERTY(bool navigation READ navigation WRITE setNavigation NOTIFY enabledChanged)
  // Settings > Controller > Test: live stick / trigger / button state for the tester, even with navigation off.
  Q_PROPERTY(bool testing READ testing WRITE setTesting NOTIFY enabledChanged)
  // Settings > Controller > Remaps: waiting for the next physical button press (the remap picker).
  Q_PROPERTY(bool capturing READ capturing NOTIFY captureChanged)
  Q_PROPERTY(bool connected READ connected NOTIFY connectedChanged)
  Q_PROPERTY(QString deviceName READ deviceName NOTIFY deviceChanged)
  Q_PROPERTY(int battery READ battery NOTIFY deviceChanged)  // -1 unknown, 0..100
  // The controllers SDL can see: [{index, name, vendor, product, connected}]
  Q_PROPERTY(QVariantList controllers READ controllers NOTIFY deviceChanged)
  // Live tester snapshot: {connected, leftX, leftY, rightX, rightY, lt, rt, buttons: [16 bool], held: [actions]}
  Q_PROPERTY(QVariantMap stickState READ stickState NOTIFY stickStateChanged)
  Q_PROPERTY(QString glyphStyle READ glyphStyle NOTIFY layoutChanged)      // xbox | playstation | nintendo | steam
  Q_PROPERTY(QString confirmLayout READ confirmLayout NOTIFY layoutChanged)  // south | east

 public:
  explicit GamepadWatcher(QObject* parent = nullptr);
  ~GamepadWatcher() override;

  bool available() const;
  bool enabled() const { return bigPicture_ || navigation_ || testing_ || capturing_; }
  void setEnabled(bool value);  // Big Picture only
  bool navigation() const { return navigation_; }
  void setNavigation(bool value);
  bool testing() const { return testing_; }
  void setTesting(bool value);
  bool capturing() const { return capturing_; }
  bool connected() const { return connected_; }
  QString deviceName() const { return deviceName_; }
  int battery() const { return battery_; }
  QVariantList controllers() const { return controllers_; }
  QVariantMap stickState() const { return stickState_; }
  QString glyphStyle() const;
  QString confirmLayout() const;

  /// The key a pad action stands for in screens that only know the keyboard ("" = none).
  Q_INVOKABLE QString keyForAction(const QString& action) const;
  /// Reads the controller options (remap, confirm layout, deadzone, vibration) from settings.json again.
  Q_INVOKABLE void reloadSettings();
  /// Vibrates the connected controller for the tester: 0..100 for each motor, for `ms` milliseconds.
  Q_INVOKABLE bool rumble(int low, int high, int ms);
  /// Looks for controllers right now (Settings > Controller opened, or "Look again").
  Q_INVOKABLE void rescanDevices();
  /// Waits for the next physical button press on the controller; it is reported once with captured(), then
  /// listening stops by itself. Cancel with cancelCapture(). While listening no pad actions are sent to the app.
  Q_INVOKABLE void beginCapture();
  Q_INVOKABLE void cancelCapture();

 signals:
  void enabledChanged();
  void connectedChanged();
  void deviceChanged();
  void stickStateChanged();
  void layoutChanged();
  void action(const QString& action);  // left | right | up | down | confirm | back | x | y | ...
  void controllerConnected(const QString& name);  // a controller was just found (after deviceChanged)
  void captureChanged();
  void captured(int physical);  // the physical button index (0..15) pressed while capturing

 private:
  void poll();
  bool ensureSdl();
  void openFirst();
  void closeController();
  void setConnected(bool value);
  void resetHeld();
  void updateTimer();
  void refreshDevices();
  void updateBattery();
  void applySettings();
  void configureController();

  bool bigPicture_ = false;
  bool navigation_ = false;
  bool testing_ = false;
  bool capturing_ = false;
  std::array<bool, 16> capturePrev_{};
  bool connected_ = false;
  bool sdlTried_ = false;
  bool sdlReady_ = false;
  SDL_GameController* pad_ = nullptr;
  // Raw joystick axis used for each stick (-1 = read through SDL's controller mapping). Some Linux pads have a
  // broken SDL mapping that points a stick at a raw axis the device does not have; then the plain layout is used.
  std::array<int, 4> rawStickAxis_{-1, -1, -1, -1};
  // Resting value of the left and right trigger axes, for controllers whose trigger does not rest at -32768.
  std::array<double, 2> triggerRest_{-32768.0, -32768.0};
  QTimer timer_;
  QElapsedTimer clock_;
  rancha::PadRepeatState repeat_;
  QString deviceName_;
  int battery_ = -1;
  QVariantList controllers_;
  QVariantMap stickState_;
  int tick_ = 0;
  // Settings (reloadSettings).
  std::string glyphs_ = "auto";
  std::string confirm_ = "auto";
  std::string mappingText_ = "0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15";
  std::array<int, 16> logicalToPhysical_{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
  bool vibration_ = true;
  int vibrationStrength_ = 100;
  int deadzone_ = 55;
};
