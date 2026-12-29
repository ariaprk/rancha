#pragma once
// TRAY (R10): a system tray icon for Windows and Linux, with music controls, hide/show and quit.
// Closing the window can hide Rancha in the tray instead of quitting (Settings > Tray & startup),
// so music and running tasks keep going. A game's "while playing" choice can hide the window here too.
#include <QIcon>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QSystemTrayIcon>
#include <QWindow>
#include <QtQml/qqmlregistration.h>

class QAction;
class QMenu;
class QWindow;
class MusicPlayer;

class TrayBridge : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON
  Q_PROPERTY(bool available READ available NOTIFY changed)
  Q_PROPERTY(bool quitting READ quitting NOTIFY changed)
  Q_PROPERTY(bool windowHidden READ windowHidden NOTIFY changed)
  Q_PROPERTY(QString nowPlaying READ nowPlaying NOTIFY musicChanged)
  Q_PROPERTY(bool playing READ playing NOTIFY musicChanged)
  Q_PROPERTY(bool loaded READ loaded NOTIFY musicChanged)

 public:
  explicit TrayBridge(QObject* parent = nullptr);
  ~TrayBridge() override;

  static TrayBridge* instance();

  bool available() const { return trayAvailable_; }
  bool quitting() const { return quitting_; }
  bool windowHidden() const { return window_ && !window_->isVisible(); }
  QString nowPlaying() const;
  bool playing() const;
  bool loaded() const;

  /// Called once from Main.qml's Component.onCompleted. Shows the window unless it should start in the tray.
  Q_INVOKABLE void attachWindow(QObject* window);
  Q_INVOKABLE void hideToTray();
  Q_INVOKABLE void showWindow();
  Q_INVOKABLE void toggleWindow();
  Q_INVOKABLE void quitApp();
  Q_INVOKABLE void toggleMusic();
  /// A desktop notification (Windows: tray balloon; Linux: org.freedesktop.Notifications). Ignored silently
  /// when the desktop has none. imagePath is an optional local picture (a song's cover) shown beside the text.
  Q_INVOKABLE void showNotification(const QString& title, const QString& body, const QString& imagePath = {});

  /// Settings changed (showTrayIcon, closeToTray, autostart): refresh the tray icon and login entry.
  void applySettings();
  /// The window icon follows the active theme: the aero look uses the glass Rancha icon (main.cpp calls this).
  void setIcon(const QIcon& icon);

  /// GameRunner: hide the window for a game. False when no tray is available (the caller minimizes instead).
  bool hideForGame();
  /// GameRunner: bring the window back when the last tray-hidden game closed, unless the user opened it.
  void restoreAfterGame();

 signals:
  void changed();
  void quittingChanged();
  void windowHiddenChanged();
  void musicChanged();

 private:
  void ensureTray();
  void updateMenu();
  void updateMusic();
  void connectMusic();
  void connectRunner();
  void onActivated(QSystemTrayIcon::ActivationReason reason);
  void rememberVisibility();
  void onGameStarted(const QString& name);
  void onGameFinished(const QString& name);

  QPointer<QWindow> window_;
  QSystemTrayIcon* tray_ = nullptr;
  QIcon icon_;
  QMenu* menu_ = nullptr;
  QAction* showAction_ = nullptr;
  QAction* runningAction_ = nullptr;
  QAction* nowAction_ = nullptr;
  QAction* playAction_ = nullptr;
  QAction* prevAction_ = nullptr;
  QAction* nextAction_ = nullptr;
  bool trayAvailable_ = false;
  bool quitting_ = false;
  bool hiddenByGame_ = false;
  QWindow::Visibility savedVisibility_ = QWindow::Windowed;
  QPointer<MusicPlayer> music_;
  QString lastNowPlaying_;
  bool lastPlaying_ = false;
  bool lastLoaded_ = false;
  int musicRetries_ = 0;
  QString lastTrackKey_;
  bool pendingTrackNotify_ = false;
  QStringList runningGames_;
};
