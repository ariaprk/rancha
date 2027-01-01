#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEvent>
#include <QFont>
#include <QFontDatabase>
#include <QApplication>
#include <QGuiApplication>
#include <QIcon>
#include <QPointer>
#include <QStyleHints>
#include <QUrl>
#include <QThread>
#ifdef RANCHA_HAVE_MULTIMEDIA
#include <QAudioDevice>
#include <QMediaDevices>
#endif
#include <QQmlApplicationEngine>
#include <QQuickStyle>

#include <fstream>
#include <nlohmann/json.hpp>

#include "rancha/data_paths.h"
#include "rancha/file_kinds.h"
#include "rancha/settings.h"

#include "AppInstall.h"
#include "AutoCoverProvider.h"
#include "ClickFocusFilter.h"
#include "CoreInfo.h"
#include "MusicCoverProvider.h"
#include "MusicPlayer.h"
#ifdef RANCHA_MPRIS
#include "Mpris.h"
#endif
#include "PageImageProvider.h"
#include "RanchaIconProvider.h"
#include "ExeIconProvider.h"
#include "SettingsAccess.h"
#include "SingleInstance.h"
#include "SoundBridge.h"
#include "TrayBridge.h"
#include "WindowDrag.h"
#include "ThemeBridge.h"

// TEMPORARY input smoke test (RANCHA_INPUT_TEST=1); removed before a build goes out.
#include <QQuickItem>
#include <QQuickWindow>
#include <QTimer>
#include <QVariantList>
#include <QtGui/qpa/qwindowsysteminterface.h>
namespace {
void sendMouse(QQuickWindow* win, const QPointF& p, bool press) {
  const QPointF global = win->mapToGlobal(p.toPoint());
  QWindowSystemInterface::handleMouseEvent(
      win, p, global, Qt::NoButton, Qt::NoButton, QEvent::MouseMove, Qt::NoModifier, Qt::MouseEventNotSynthesized);
  QWindowSystemInterface::handleMouseEvent(win, p, global, press ? Qt::LeftButton : Qt::NoButton, Qt::LeftButton,
                                           press ? QEvent::MouseButtonPress : QEvent::MouseButtonRelease,
                                           Qt::NoModifier, Qt::MouseEventNotSynthesized);
}
void sendClick(QQuickWindow* win, const QPointF& p) {
  sendMouse(win, p, true);
  sendMouse(win, p, false);
}
void sendWheel(QQuickWindow* win, const QPointF& p, int dy, int dx = 0) {
  QWindowSystemInterface::handleWheelEvent(win, p, win->mapToGlobal(p.toPoint()), QPoint(), QPoint(dx, dy),
                                           Qt::NoModifier, Qt::ScrollUpdate, Qt::MouseEventNotSynthesized);
}
// The snapshot of the window taken for the maximize / restore animation ("image://rancha-windowshot/<id>").
class WindowShotProvider : public QQuickImageProvider {
 public:
  WindowShotProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}
  QImage requestImage(const QString& id, QSize* size, const QSize&) override { return CoreInfo::windowShot(id, size); }
};
}  // namespace

int main(int argc, char* argv[]) {
  // Animations in step with the screen's own refresh (60, 144 Hz...), as in Chromium: the threaded render loop
  // drives every animation from the vsync of the window's screen. The other loops tick animations from a ~16 ms
  // timer that drifts against the screen, which showed as uneven, stuttering motion. QSG_RENDER_LOOP set by
  // hand (for debugging) still wins.
  const bool ownRenderLoop = !qEnvironmentVariableIsSet("QSG_RENDER_LOOP");
  if (ownRenderLoop) qputenv("QSG_RENDER_LOOP", "threaded");
  bool ownRhiBackend = false;  // set below on Windows; both variables are removed again once the window exists
#ifdef Q_OS_WIN
  // OpenGL, the same as on Linux, instead of Qt's default on Windows (Direct3D 11): moving the window lagged with
  // Direct3D 11 and with the software renderer, while OpenGL and Direct3D 12 were smooth (tested with test-render.bat).
  // Set through the environment: QQuickWindow::setGraphicsApi() alone did not take effect on this machine (the lag stayed
  // until QSG_RHI_BACKEND=opengl was set). QSG_RHI_BACKEND set by hand (for debugging, e.g. d3d11 or d3d12) still wins.
  if (!qEnvironmentVariableIsSet("QSG_RHI_BACKEND")) {
    ownRhiBackend = true;
    qputenv("QSG_RHI_BACKEND", "opengl");
    QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
  }
#endif
#if defined(Q_OS_LINUX) || defined(Q_OS_FREEBSD)
  // File and folder pickers: the desktop's own one through the XDG portal (KDE, GNOME, …), not Qt's built-in one.
  // With QGuiApplication the KDE and other widget themes give no native picker, the portal does. If the portal is
  // not running, Qt falls back to the desktop theme. A QT_QPA_PLATFORMTHEME the user set is kept.
  const bool portalPicker = !qEnvironmentVariableIsSet("QT_QPA_PLATFORMTHEME");
  if (portalPicker) qputenv("QT_QPA_PLATFORMTHEME", "xdgdesktopportal");
#endif
  // Interface size (Settings > Appearance > Size): one scale for the whole app, lyrics included, as Qt's own
  // QT_SCALE_FACTOR. It is read before the app starts, so a change applies on the next start. A QT_SCALE_FACTOR
  // the user set is kept. It is unset again after start so games and emulators do not get it.
  // Read the saved size straight from the JSON file: the migration into ~/Rancha/.data has not run yet, and
  // on the first start after updating it the only settings file is still the old one. The file is small.
  const auto readUiScale = [] {
    const auto readOne = [](const std::filesystem::path& file) -> int {
      if (file.empty()) return 0;
      std::ifstream in(file, std::ios::binary);
      if (!in) return 0;
      const auto raw = nlohmann::json::parse(in, nullptr, false);
      if (raw.is_discarded() || !raw.is_object()) return 0;
      return rancha::sanitizeSettings(raw).uiScale;
    };
    try {
      const int saved = readOne(rancha::dataPaths().settings());
      if (saved != 0) return saved;
    } catch (const std::exception&) {
    }
    const int old = readOne(rancha::legacyConfigFolder() / "settings.json");
    return old != 0 ? old : 100;
  };
  const bool ownScale = !qEnvironmentVariableIsSet("QT_SCALE_FACTOR");
  int startScale = -1;  // the size this run uses; -1: the user's own QT_SCALE_FACTOR wins
  if (ownScale) {
    const int percent = readUiScale();
    startScale = percent;
    if (percent != 100) qputenv("QT_SCALE_FACTOR", QByteArray::number(percent / 100.0, 'f', 2));
  }
  QApplication app(argc, argv);  // QApplication: the tray menu uses Qt Widgets (QMenu)
  // The app icon (the same artwork the Electron app used): taskbar, window switcher and dialogs.
  const QIcon appIcon(QStringLiteral(":/qt/qml/Rancha/assets/icons/rancha-256.png"));
  QGuiApplication::setWindowIcon(appIcon);
#ifdef Q_OS_WIN
  // The title bars move the window through the system (see WindowDrag.h).
  WindowDragFilter windowDragFilter;
  app.installNativeEventFilter(&windowDragFilter);
#endif
  if (ownScale) qunsetenv("QT_SCALE_FACTOR");
  app.setProperty("ranchaStartScale", startScale);  // Settings offers a restart when the size changed
#if defined(Q_OS_LINUX) || defined(Q_OS_FREEBSD)
  // The theme is picked while the app starts: unset it again so games and emulators started by Rancha do not get it.
  if (portalPicker) qunsetenv("QT_QPA_PLATFORMTHEME");
#endif
  QGuiApplication::setApplicationName(QStringLiteral("Rancha"));
  QGuiApplication::setOrganizationName(QStringLiteral("Rancha"));
  // The desktop entry / Wayland app id, the same as the Electron app's (APP_ID "rancha").
  // The data folder is NOT taken from Qt (see rancha/data_paths.h).
  QGuiApplication::setDesktopFileName(QStringLiteral("rancha"));
  // Installer-free setup: a Windows zip installs itself and adds a Start Menu shortcut; an AppImage
  // installs itself and adds a desktop entry and icons. A portable exe or downloaded AppImage that
  // just installed itself launches the installed copy and lets this process exit.
  if (AppInstall::setupOnLaunch()) return 0;
  // One Rancha per user session: clicking the shortcut/launcher while Rancha is already running
  // brings that window forward instead of opening a second window and tray icon.
  SingleInstance singleInstance;
  if (singleInstance.start() == SingleInstance::Result::SignaledExisting) return 0;
  // Everything an older build saved under ~/.config/rancha, ~/.local/share/rancha and ~/.cache/rancha is moved
  // into ~/Rancha/.data once, before anything opens the database, settings or caches.
  try {
    rancha::migrateLegacyData();
  } catch (const std::exception& error) {
    qWarning("Could not move the old Rancha folders into ~/Rancha/.data: %s", error.what());
  }
#ifdef RANCHA_HAVE_MULTIMEDIA
  // Looking up the sound output the first time takes about 2.4 s on Windows. With sounds on, start it now on its own
  // thread, while the window is still being built, so the first click does not wait for it (SoundBridge drops sounds
  // until its own warm-up is done).
  if (const rancha::SettingsStore* soundStore = sharedSettingsStoreOrNull(); soundStore && soundStore->get().sounds) {
    SoundBridge::prefetchOutput();  // one lookup, on its own thread; the audio thread waits for this same result
  }
#endif
  // Poppins (bundled: Regular 400, Medium 500, Bold 700 - the same font and weights as the Electron app, see
  // assets/fonts/README-Poppins.txt). All three files carry the family name "Poppins", so font.weight picks the file
  // on Linux and Windows alike. Poppins has no 600: DemiBold draws the Bold file. Inter (assets/fonts/inter-*.ttf)
  // is no longer loaded. If a font cannot be loaded the system font is used instead.
  // The family names are taken from what each file really registers as, not guessed: a guessed name that does not
  // exist silently falls back to Segoe UI.
  QString regular, medium, semibold, bold;
  struct Face { const char* file; QString* family; };
  for (const Face& face : {Face{"poppins-400.ttf", &regular}, Face{"poppins-500.ttf", &medium},
                           Face{"poppins-700.ttf", &bold}}) {
    const int id =
        QFontDatabase::addApplicationFont(QStringLiteral(":/qt/qml/Rancha/assets/fonts/") + QLatin1String(face.file));
    const QStringList families = id < 0 ? QStringList() : QFontDatabase::applicationFontFamilies(id);
    if (families.isEmpty()) {
      qWarning("Could not load font %s", face.file);
      continue;
    }
    *face.family = families.first();
    qInfo("Font %s registered as \"%s\"", face.file, qPrintable(*face.family));
  }
  if (medium.isEmpty()) medium = regular;
  if (semibold.isEmpty()) semibold = bold;
  if (bold.isEmpty()) bold = semibold.isEmpty() ? regular : semibold;
  ThemeBridge::setFonts(bold, medium);
  if (!medium.isEmpty()) {
    // The normal text: Poppins Medium 15px, like the Electron body (the headings ask for Bold themselves).
    QFont font(medium);
    font.setPixelSize(15);
    font.setWeight(QFont::Medium);
    font.setHintingPreference(QFont::PreferNoHinting);  // the glyph shapes of Chromium, not squeezed onto the pixel grid
    QGuiApplication::setFont(font);
  }
  QQuickStyle::setStyle(QStringLiteral("Basic"));  // a plain, fully themeable style (our own look comes later)

  QQmlApplicationEngine engine;
  // The reader's pages: QML asks for "image://rancha-pages/page/N" (never a file path).
  engine.addImageProvider(QStringLiteral("rancha-pages"), new PageImageProvider);
  // Automatic covers (R8): "image://rancha-autocover/<name>/<target>", the first page of a book without a cover.
  engine.addImageProvider(QStringLiteral("rancha-autocover"), new AutoCoverProvider);
  // The detailed Rancha icon in the app's accent gradient: "image://rancha-icon/<from>/<to>".
  engine.addImageProvider(QStringLiteral("rancha-icon"), new RanchaIconProvider);
  // Emulator program icons (custom "Other emulator" profiles): "image://rancha-exeicon/<url-encoded path>".
  engine.addImageProvider(QStringLiteral("rancha-exeicon"), new ExeIconProvider);
  // Song covers (R11): "image://rancha-songcover/<url-encoded path>[#version]", the picture embedded in a song file.
  engine.addImageProvider(QStringLiteral("rancha-songcover"), new MusicCoverProvider);
  // The window snapshot for the maximize / restore move.
  engine.addImageProvider(QStringLiteral("rancha-windowshot"), new WindowShotProvider);
  QObject::connect(
      &engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
  engine.loadFromModule("Rancha", "Main");
  // A second launch (shortcut clicked again) asked this instance to show its window.
  QObject::connect(&singleInstance, &SingleInstance::activationRequested, &app, [&engine] {
    qInfo("Rancha: another launch asked the existing window to show");
    if (TrayBridge* tray = TrayBridge::instance()) {
      tray->showWindow();
    } else if (auto* existingWindow = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0))) {
      existingWindow->showNormal();
      existingWindow->raise();
      existingWindow->requestActivate();
    }
  });
  // Take our own render variables out of the environment again, so games and emulators started by Rancha do not get
  // them. Ones the user set are kept. Not before the scene graph has started: the window is made above, but the
  // graphics API is picked when it is first shown, from the event loop.
  auto dropRenderVariables = [ownRenderLoop, ownRhiBackend] {
    if (ownRenderLoop) qunsetenv("QSG_RENDER_LOOP");
    if (ownRhiBackend) qunsetenv("QSG_RHI_BACKEND");
  };
  if (auto* quickWindow = engine.rootObjects().isEmpty() ? nullptr : qobject_cast<QQuickWindow*>(engine.rootObjects().first())) {
    // The window and tray icon follow the active theme: the aero look (Windows 7 pack) uses the glass Rancha icon,
    // which ships with the pack as a picture asset. Without that asset (or in every other look) the bundled icon stays.
    auto applyAppIcon = [quickWindow] {
      ThemeBridge* bridge = ThemeBridge::instance();
      const bool aero = bridge && bridge->property("surfaceLook").toString() == QLatin1String("aero");
      QIcon icon;
      if (aero && bridge) {
        const QString url = bridge->packAssetUrl(QStringLiteral("icons/rancha-aero-256.png"));
        if (!url.isEmpty()) icon = QIcon(QUrl(url).toLocalFile());
      }
      if (icon.isNull()) icon = QIcon(QStringLiteral(":/qt/qml/Rancha/assets/icons/rancha-256.png"));
      quickWindow->setIcon(icon);
      if (TrayBridge* tray = TrayBridge::instance()) tray->setIcon(icon);
    };
    if (ThemeBridge* bridge = ThemeBridge::instance())
      QObject::connect(bridge, &ThemeBridge::changed, quickWindow, applyAppIcon);
    applyAppIcon();
    new ClickFocusFilter(quickWindow);
    QObject::connect(quickWindow, &QQuickWindow::sceneGraphInitialized, &app, dropRenderVariables, Qt::QueuedConnection);
  } else {
    dropRenderVariables();
  }
#ifdef RANCHA_MPRIS
  // Media keys (R11). The music page made the MusicPlayer singleton while Main loaded.
  if (MusicPlayer* player = MusicPlayer::instance()) new Mpris(player, &app);
#endif

  // TEMPORARY input smoke test (RANCHA_INPUT_TEST=1); removed before a build goes out.
  if (qEnvironmentVariableIsSet("RANCHA_INPUT_TEST")) {
    QTimer::singleShot(1200, &app, [&engine] {
      auto* win = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
      if (!win) {
        qWarning("INPUT: no window");
        QCoreApplication::exit(1);
        return;
      }
      auto* bp = win->findChild<QObject*>(QStringLiteral("bigPictureScreen"));
      if (!bp) {
        qWarning("INPUT: no Big Picture item");
        QCoreApplication::exit(1);
        return;
      }
      auto logState = [bp](const char* where) {
        const QVariantList rows = bp->property("list").toList();
        qInfo("INPUT %s opened=%d cat=%d rows=%d focus=%d", where, bp->property("opened").toBool(),
              bp->property("catIndex").toInt(), int(rows.size()), bp->property("focusIndex").toInt());
      };
      auto grab = [win](const char* file) {
        const bool ok = win->grabWindow().save(QString::fromLatin1(file));
        qInfo("INPUT grab %s ok=%d %dx%d vis=%d", file, ok, win->width(), win->height(), int(win->visibility()));
      };

      win->showMaximized();
      qInfo("INPUT maximized vis=%d %dx%d", int(win->visibility()), win->width(), win->height());
      QTimer::singleShot(300, [=] {
        sendClick(win, QPointF(100, 676));  // Sidebar > Big Picture
        QTimer::singleShot(500, [=] {
          logState("after sidebar click");
          grab("/tmp/smoke_bp.png");
          if (!bp->property("opened").toBool()) {
            qWarning("INPUT: sidebar click did not open Big Picture; opening directly");
            QMetaObject::invokeMethod(bp, "open");
          }
          // click the Music category in the carousel
          const qreal catW = bp->property("catWidth").toReal();
          const int cat = bp->property("catIndex").toInt();
          const qreal x = win->width() * 0.15 + (6 - cat) * catW + 30;
          sendClick(win, QPointF(x, win->height() * 0.27));
          QTimer::singleShot(400, [=] {
            logState("after category click");
            grab("/tmp/smoke_bp_music.png");
            // the wheel over the list moves the focused row
            for (int i = 0; i < 5; ++i) sendWheel(win, QPointF(300, 430), -120);
            QTimer::singleShot(400, [=] {
              logState("after list wheel");
              grab("/tmp/smoke_bp_wheel.png");
              // click the category just before the current one
              const qreal catW2 = bp->property("catWidth").toReal();
              const int cat2 = bp->property("catIndex").toInt();
              const qreal x2 = win->width() * 0.15 + (5 - cat2) * catW2 - 30;
              sendClick(win, QPointF(x2, win->height() * 0.27));
              QTimer::singleShot(400, [=] {
                logState("after second category click");
                // a wheel over the category strip changes category (the new rule)
                sendWheel(win, QPointF(win->width() * 0.5, win->height() * 0.27), -120);
                QTimer::singleShot(400, [=] {
                  logState("after category wheel");
                  grab("/tmp/smoke_bp_catwheel.png");
                  QMetaObject::invokeMethod(bp, "close");
                  QTimer::singleShot(700, [=] {
                    logState("after close");
                    grab("/tmp/smoke_after.png");
                    QCoreApplication::quit();
                  });
                });
              });
            });
          });
        });
      });
    });
  }

  return app.exec();
}
