#include "TrayBridge.h"

#include <QAction>
#include <QCoreApplication>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QMenu>
#include <QTimer>
#include <QVariantMap>

#ifdef RANCHA_MPRIS
#include <QDBusConnection>
#include <QDBusMessage>
#endif

#include "Autostart.h"
#include "GameRunner.h"
#include "MusicPlayer.h"
#include "SettingsAccess.h"
#include "rancha/settings.h"

namespace {
TrayBridge* g_instance = nullptr;
}

TrayBridge* TrayBridge::instance() { return g_instance; }

TrayBridge::TrayBridge(QObject* parent) : QObject(parent) {
  g_instance = this;
  connectRunner();
}

TrayBridge::~TrayBridge() {
  if (g_instance == this) g_instance = nullptr;
  if (tray_) tray_->hide();
  delete menu_;
  menu_ = nullptr;
}

void TrayBridge::ensureTray() {
  if (tray_) return;
  tray_ = new QSystemTrayIcon(QIcon(QStringLiteral(":/qt/qml/Rancha/assets/icons/rancha-256.png")), this);
  tray_->setToolTip(QStringLiteral("Rancha"));
  menu_ = new QMenu();
  showAction_ = menu_->addAction(QStringLiteral("Hide Rancha"), this, &TrayBridge::toggleWindow);
  runningAction_ = menu_->addAction(QStringLiteral("Running: none"));
  runningAction_->setEnabled(false);
  runningAction_->setVisible(false);
  nowAction_ = menu_->addAction(QStringLiteral("Nothing playing"));
  nowAction_->setEnabled(false);
  nowAction_->setVisible(false);
  menu_->addSeparator();
  playAction_ = menu_->addAction(QStringLiteral("Play"), this, &TrayBridge::toggleMusic);
  prevAction_ = menu_->addAction(QStringLiteral("Previous"), this, [this] {
    if (music_) music_->previous();
  });
  nextAction_ = menu_->addAction(QStringLiteral("Next"), this, [this] {
    if (music_) music_->next();
  });
  menu_->addSeparator();
  menu_->addAction(QStringLiteral("Quit Rancha"), this, &TrayBridge::quitApp);
  connect(menu_, &QMenu::aboutToShow, this, &TrayBridge::updateMenu);
  tray_->setContextMenu(menu_);
  connect(tray_, &QSystemTrayIcon::activated, this, &TrayBridge::onActivated);
}

void TrayBridge::attachWindow(QObject* object) {
  auto* window = qobject_cast<QWindow*>(object);
  if (!window) return;
  if (window_ != window) {
    if (window_) disconnect(window_, nullptr, this, nullptr);
    window_ = window;
    connect(window_, &QWindow::visibleChanged, this, [this](bool) { emit windowHiddenChanged(); });
  }
  ensureTray();
  connectMusic();
  const rancha::Settings settings = sharedSettingsStoreOrNull() ? sharedSettingsStoreOrNull()->get() : rancha::Settings{};
  if (settings.startWithSystem) Autostart::apply(true, settings.startInTray || settings.startMinimized);
  const bool hiddenAtStart = QCoreApplication::arguments().contains(QStringLiteral("--minimized"));
  applySettings();
  if (settings.startInTray && trayAvailable_) {
    if (window_->isVisible()) {
      rememberVisibility();
      window_->hide();
    }
  } else if (settings.startInTray || settings.startMinimized || hiddenAtStart) {
    // No tray icon (or "start minimized"): the taskbar button is the way back.
    if (!window_->isVisible()) window_->show();
    window_->showMinimized();
  } else if (!window_->isVisible()) {
    window_->show();
  }
  updateMenu();
  emit windowHiddenChanged();
}

void TrayBridge::applySettings() {
  const rancha::Settings settings = sharedSettingsStoreOrNull() ? sharedSettingsStoreOrNull()->get() : rancha::Settings{};
  const bool canShow = settings.showTrayIcon && QSystemTrayIcon::isSystemTrayAvailable();
  if (canShow) {
    ensureTray();
    if (!trayAvailable_) {
      tray_->show();
      trayAvailable_ = true;
      emit changed();
    }
  } else {
    if (tray_) tray_->hide();
    if (trayAvailable_) {
      trayAvailable_ = false;
      emit changed();
    }
    // Never leave the window hidden with no tray icon to bring it back.
    if (window_ && !window_->isVisible() && !hiddenByGame_) showWindow();
  }
  connectMusic();
  updateMenu();
}

void TrayBridge::rememberVisibility() {
  if (!window_) return;
  const QWindow::Visibility visibility = window_->visibility();
  if (visibility != QWindow::Hidden && visibility != QWindow::Minimized &&
      visibility != QWindow::AutomaticVisibility) {
    savedVisibility_ = visibility;
  }
}

void TrayBridge::hideToTray() {
  if (!window_ || !trayAvailable_ || !window_->isVisible()) return;
  rememberVisibility();
  window_->hide();
  hiddenByGame_ = false;
  emit windowHiddenChanged();
}

void TrayBridge::showWindow() {
  if (!window_) return;
  hiddenByGame_ = false;
  if (window_->isVisible() && window_->visibility() != QWindow::Minimized) {
    window_->raise();
    window_->requestActivate();
    return;
  }
  if (window_->visibility() == QWindow::Minimized) {
    window_->setVisibility(savedVisibility_ == QWindow::Maximized ? QWindow::Maximized
                              : savedVisibility_ == QWindow::FullScreen ? QWindow::FullScreen
                                                                        : QWindow::Windowed);
  } else if (savedVisibility_ == QWindow::Maximized) {
    window_->showMaximized();
  } else if (savedVisibility_ == QWindow::FullScreen) {
    window_->showFullScreen();
  } else {
    window_->showNormal();
  }
  window_->raise();
  window_->requestActivate();
  emit windowHiddenChanged();
}

void TrayBridge::toggleWindow() {
  if (!window_) return;
  if (window_->isVisible() && window_->visibility() != QWindow::Minimized) hideToTray();
  else showWindow();
}

void TrayBridge::quitApp() {
  if (quitting_) return;
  quitting_ = true;
  emit quittingChanged();
  emit changed();
  if (window_) window_->close();  // Main.qml saves the reader and accepts the close while quitting
  QTimer::singleShot(0, QCoreApplication::instance(), &QCoreApplication::quit);
}

void TrayBridge::toggleMusic() {
  if (music_ && music_->loaded()) music_->togglePause();
}

void TrayBridge::showNotification(const QString& title, const QString& body) {
  if (title.isEmpty() && body.isEmpty()) return;
#ifdef Q_OS_WIN
  if (tray_ && trayAvailable_ && QSystemTrayIcon::supportsMessages())
    tray_->showMessage(title, body, QSystemTrayIcon::Information, 5000);
  return;
#else
#ifdef RANCHA_MPRIS
  // The desktop's own notification service: works with and without a tray icon (GNOME, KDE, Xfce, ...).
  QDBusConnection bus = QDBusConnection::sessionBus();
  if (bus.isConnected()) {
    QDBusMessage call = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("/org/freedesktop/Notifications"),
        QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("Notify"));
    QVariantMap hints;
    hints[QStringLiteral("desktop-entry")] = QStringLiteral("rancha");
    call << QStringLiteral("Rancha") << 0u << QStringLiteral("rancha") << title << body << QStringList() << hints
         << 5000;
    if (bus.send(call)) return;
  }
#endif
  if (tray_ && trayAvailable_ && QSystemTrayIcon::supportsMessages())
    tray_->showMessage(title, body, QSystemTrayIcon::Information, 5000);
#endif
}

void TrayBridge::connectRunner() {
  GameRunner* runner = &GameRunner::instance();
  connect(runner, &GameRunner::gameStarted, this, &TrayBridge::onGameStarted);
  connect(runner, &GameRunner::gameFinished, this, &TrayBridge::onGameFinished);
}

void TrayBridge::onGameStarted(const QString& name) {
  runningGames_.append(name);
  updateMenu();
}

void TrayBridge::onGameFinished(const QString& name) {
  const int index = runningGames_.indexOf(name);
  if (index >= 0) runningGames_.removeAt(index);
  updateMenu();
  if (quitting_) return;
  const rancha::Settings settings = sharedSettingsStoreOrNull() ? sharedSettingsStoreOrNull()->get() : rancha::Settings{};
  if (!settings.gameEndNotifications || name.isEmpty()) return;
  showNotification(QStringLiteral("Game closed"), QStringLiteral("%1 has closed.").arg(name));
}

bool TrayBridge::hideForGame() {
  if (!window_ || !trayAvailable_) return false;
  if (!window_->isVisible()) {
    hiddenByGame_ = true;
    return true;
  }
  rememberVisibility();
  window_->hide();
  hiddenByGame_ = true;
  emit windowHiddenChanged();
  return true;
}

void TrayBridge::restoreAfterGame() {
  if (!hiddenByGame_) return;
  hiddenByGame_ = false;
  if (window_ && !window_->isVisible()) showWindow();
  else emit windowHiddenChanged();
}

void TrayBridge::connectMusic() {
  if (music_) return;
  MusicPlayer* player = MusicPlayer::instance();
  if (!player) {
    if (musicRetries_++ < 20) QTimer::singleShot(300, this, &TrayBridge::connectMusic);
    return;
  }
  music_ = player;
  musicRetries_ = 0;
  connect(player, &MusicPlayer::stateChanged, this, &TrayBridge::updateMusic);
  connect(player, &MusicPlayer::currentChanged, this, &TrayBridge::updateMusic);
  connect(player, &MusicPlayer::queueChanged, this, &TrayBridge::updateMusic);
  connect(player, &MusicPlayer::errorChanged, this, &TrayBridge::updateMusic);
  updateMusic();
}

QString TrayBridge::nowPlaying() const {
  if (!music_) return {};
  QString title = music_->title();
  if (title.isEmpty() && !music_->currentPath().isEmpty())
    title = QFileInfo(music_->currentPath()).fileName();
  if (title.isEmpty()) return {};
  const QString artist = music_->artist();
  return artist.isEmpty() ? title : title + QStringLiteral(" — ") + artist;
}

bool TrayBridge::playing() const { return music_ && music_->playing(); }
bool TrayBridge::loaded() const { return music_ && music_->loaded(); }

void TrayBridge::updateMusic() {
  const QString now = nowPlaying();
  const bool isPlaying = playing();
  const bool isLoaded = loaded();
  // A different song (the queue's id or its path changed): note it when one song gives way to another.
  const QString trackKey =
      music_ ? music_->currentPath() + QLatin1Char('|') + music_->currentItemId() : QString();
  if (trackKey != lastTrackKey_) {
    if (!lastTrackKey_.isEmpty() && !trackKey.isEmpty()) pendingTrackNotify_ = true;
    lastTrackKey_ = trackKey;
    if (trackKey.isEmpty()) pendingTrackNotify_ = false;
  }
  if (pendingTrackNotify_ && isPlaying) {
    pendingTrackNotify_ = false;
    const rancha::Settings settings =
        sharedSettingsStoreOrNull() ? sharedSettingsStoreOrNull()->get() : rancha::Settings{};
    if (settings.musicTrackNotifications && QGuiApplication::applicationState() != Qt::ApplicationActive) {
      QString title = music_->title();
      if (title.isEmpty() && !music_->currentPath().isEmpty())
        title = QFileInfo(music_->currentPath()).completeBaseName();
      QString body = music_->artist();
      if (!music_->album().isEmpty()) body = body.isEmpty() ? music_->album() : body + QStringLiteral(" — ") + music_->album();
      if (body.isEmpty()) body = QStringLiteral("Now playing");
      showNotification(title.isEmpty() ? QStringLiteral("Now playing") : title, body);
    }
  }
  if (now == lastNowPlaying_ && isPlaying == lastPlaying_ && isLoaded == lastLoaded_) return;
  lastNowPlaying_ = now;
  lastPlaying_ = isPlaying;
  lastLoaded_ = isLoaded;
  if (tray_)
    tray_->setToolTip(now.isEmpty() ? QStringLiteral("Rancha") : QStringLiteral("Rancha — ") + now);
  updateMenu();
  emit musicChanged();
}

void TrayBridge::updateMenu() {
  if (!menu_) return;
  if (showAction_) showAction_->setText(windowHidden() ? QStringLiteral("Show Rancha") : QStringLiteral("Hide Rancha"));
  if (runningAction_) {
    runningAction_->setText(QStringLiteral("Running: ") + runningGames_.join(QStringLiteral(", ")));
    runningAction_->setVisible(!runningGames_.isEmpty());
  }
  const QString now = nowPlaying();
  if (nowAction_) {
    nowAction_->setText(now.isEmpty() ? QStringLiteral("Nothing playing") : now);
    nowAction_->setVisible(!now.isEmpty());
  }
  const bool isLoaded = loaded();
  if (playAction_) {
    playAction_->setEnabled(isLoaded);
    playAction_->setText(playing() ? QStringLiteral("Pause") : QStringLiteral("Play"));
  }
  if (prevAction_) prevAction_->setEnabled(isLoaded);
  if (nextAction_) nextAction_->setEnabled(isLoaded);
}

void TrayBridge::onActivated(QSystemTrayIcon::ActivationReason reason) {
  switch (reason) {
    case QSystemTrayIcon::Trigger:
      toggleWindow();
      break;
    case QSystemTrayIcon::MiddleClick:
      toggleMusic();
      break;
    case QSystemTrayIcon::DoubleClick:
      showWindow();
      break;
    default:
      break;
  }
}
