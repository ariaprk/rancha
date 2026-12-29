#include "TrayBridge.h"

#include <QAction>
#include <QCoreApplication>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QMenu>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>

#ifdef Q_OS_WIN
#include <windows.h>
#include <roapi.h>
#include <winstring.h>
#endif

#ifdef RANCHA_MPRIS
#include <QDBusConnection>
#include <QDBusMessage>
#endif

#include "Autostart.h"
#include "GameRunner.h"
#include "MusicPlayer.h"
#include "NotificationCover.h"
#include "SettingsAccess.h"
#include "rancha/settings.h"

namespace {
TrayBridge* g_instance = nullptr;

#ifdef Q_OS_WIN
// Windows toast notification with a picture (QSystemTrayIcon::showMessage has no picture). Only the few WinRT
// interfaces needed are declared here (ABI layout matches Windows.UI.Notifications and Windows.Data.Xml.Dom), so no
// C++/WinRT or WRL headers are needed. Returns false when Windows refuses it; the caller then falls back to the tray.
struct IToastNotification : IInspectable {};
struct IXmlDocument : IInspectable {};
struct IToastNotifier : IInspectable {
  virtual HRESULT STDMETHODCALLTYPE Show(IToastNotification* notification) = 0;
};
struct IToastNotificationFactory : IInspectable {
  virtual HRESULT STDMETHODCALLTYPE CreateToastNotification(IXmlDocument* content, IToastNotification** value) = 0;
};
struct IToastNotificationManagerStatics : IInspectable {
  virtual HRESULT STDMETHODCALLTYPE CreateToastNotifier(IToastNotifier** result) = 0;
  virtual HRESULT STDMETHODCALLTYPE CreateToastNotifierWithId(HSTRING applicationId, IToastNotifier** result) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetTemplateContent(int type, IXmlDocument** result) = 0;
};
struct IXmlDocumentIO : IInspectable {
  virtual HRESULT STDMETHODCALLTYPE LoadXml(HSTRING xml) = 0;
};

const IID kIidToastNotificationManagerStatics = {0x50ac103f, 0xd235, 0x4598,
                                                 {0xbb, 0xef, 0x98, 0xfe, 0x4d, 0x1a, 0x3a, 0xd4}};
const IID kIidToastNotificationFactory = {0x04124b20, 0x82c6, 0x4229,
                                          {0xb1, 0x09, 0xfd, 0x9e, 0xd4, 0x66, 0x2b, 0x53}};
const IID kIidXmlDocument = {0xf7f3a506, 0x1e87, 0x42d6, {0xbc, 0xfb, 0xb8, 0xc8, 0x09, 0xfa, 0x54, 0x94}};
const IID kIidXmlDocumentIO = {0x6cd0e74e, 0xee65, 0x4489, {0x9e, 0xbf, 0xca, 0x43, 0xe8, 0x7b, 0xa6, 0x37}};

template <typename T>
struct ComRef {
  T* ptr = nullptr;
  ~ComRef() { if (ptr) ptr->Release(); }
  ComRef() = default;
  ComRef(const ComRef&) = delete;
  ComRef& operator=(const ComRef&) = delete;
  T* operator->() const { return ptr; }
  explicit operator bool() const { return ptr != nullptr; }
  void** out() { return reinterpret_cast<void**>(&ptr); }
};

struct WinString {
  HSTRING value = nullptr;
  WinString(const QString& text) {
    if (!text.isEmpty()) WindowsCreateString(reinterpret_cast<LPCWSTR>(text.utf16()), static_cast<UINT32>(text.size()), &value);
  }
  ~WinString() { if (value) WindowsDeleteString(value); }
  WinString(const WinString&) = delete;
  WinString& operator=(const WinString&) = delete;
};

QString xmlEscape(const QString& text) {
  QString out;
  out.reserve(text.size());
  for (const QChar ch : text) {
    switch (ch.unicode()) {
      case '&': out += QStringLiteral("&amp;"); break;
      case '<': out += QStringLiteral("&lt;"); break;
      case '>': out += QStringLiteral("&gt;"); break;
      case '"': out += QStringLiteral("&quot;"); break;
      case '\'': out += QStringLiteral("&apos;"); break;
      default: out += ch;
    }
  }
  return out;
}

bool showWindowsToast(const QString& title, const QString& body, const QString& imagePath) {
  const HRESULT ro = RoInitialize(RO_INIT_MULTITHREADED);
  if (FAILED(ro) && ro != RPC_E_CHANGED_MODE) return false;
  struct Uninitialize {
    HRESULT hr;
    ~Uninitialize() { if (SUCCEEDED(hr)) RoUninitialize(); }
  } uninitialize{ro};

  ComRef<IToastNotificationManagerStatics> manager;
  {
    const WinString name(QStringLiteral("Windows.UI.Notifications.ToastNotificationManager"));
    if (!name.value || FAILED(RoGetActivationFactory(name.value, kIidToastNotificationManagerStatics, manager.out())))
      return false;
  }
  ComRef<IInspectable> documentObject;
  {
    const WinString name(QStringLiteral("Windows.Data.Xml.Dom.XmlDocument"));
    if (!name.value || FAILED(RoActivateInstance(name.value, &documentObject.ptr))) return false;
  }
  ComRef<IXmlDocumentIO> documentIo;
  if (FAILED(documentObject.ptr->QueryInterface(kIidXmlDocumentIO, documentIo.out()))) return false;
  const QString imageUri = QUrl::fromLocalFile(imagePath).toString(QUrl::FullyEncoded);
  const QString xml = QStringLiteral(
                          "<toast><visual><binding template=\"ToastImageAndText02\">"
                          "<image id=\"1\" src=\"%1\"/>"
                          "<text id=\"1\">%2</text><text id=\"2\">%3</text>"
                          "</binding></visual></toast>")
                          .arg(xmlEscape(imageUri), xmlEscape(title.left(120)), xmlEscape(body.left(240)));
  const WinString xmlString(xml);
  if (!xmlString.value || FAILED(documentIo.ptr->LoadXml(xmlString.value))) return false;
  ComRef<IXmlDocument> document;
  if (FAILED(documentObject.ptr->QueryInterface(kIidXmlDocument, document.out()))) return false;
  ComRef<IToastNotificationFactory> factory;
  {
    const WinString name(QStringLiteral("Windows.UI.Notifications.ToastNotification"));
    if (!name.value || FAILED(RoGetActivationFactory(name.value, kIidToastNotificationFactory, factory.out())))
      return false;
  }
  ComRef<IToastNotification> toast;
  if (FAILED(factory.ptr->CreateToastNotification(document.ptr, &toast.ptr))) return false;
  ComRef<IToastNotifier> notifier;
  {
    const WinString appId(QStringLiteral("Rancha.Rancha"));
    if (!appId.value || FAILED(manager.ptr->CreateToastNotifierWithId(appId.value, &notifier.ptr))) return false;
  }
  return SUCCEEDED(notifier.ptr->Show(toast.ptr));
}
#endif
}  // namespace

TrayBridge* TrayBridge::instance() { return g_instance; }

TrayBridge::TrayBridge(QObject* parent)
    : QObject(parent), icon_(QStringLiteral(":/qt/qml/Rancha/assets/icons/rancha-256.png")) {
  g_instance = this;
  connectRunner();
}

void TrayBridge::setIcon(const QIcon& icon) {
  icon_ = icon;
  if (tray_) tray_->setIcon(icon_);
}

TrayBridge::~TrayBridge() {
  if (g_instance == this) g_instance = nullptr;
  if (tray_) tray_->hide();
  delete menu_;
  menu_ = nullptr;
}

void TrayBridge::ensureTray() {
  if (tray_) return;
  tray_ = new QSystemTrayIcon(icon_, this);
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

void TrayBridge::showNotification(const QString& title, const QString& body, const QString& imagePath) {
  if (title.isEmpty() && body.isEmpty()) return;
#ifdef Q_OS_WIN
  if (!imagePath.isEmpty() && showWindowsToast(title, body, imagePath)) return;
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
    if (!imagePath.isEmpty()) {
      const QString uri = QUrl::fromLocalFile(imagePath).toString(QUrl::FullyEncoded);
      hints[QStringLiteral("image-path")] = uri;
      hints[QStringLiteral("image_path")] = uri;  // older notification services read the old name
    }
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
      const QString cover = notificationCoverPath(music_->currentPath());
      showNotification(title.isEmpty() ? QStringLiteral("Now playing") : title, body, cover);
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
