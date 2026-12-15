#include <QFont>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickStyle>

#include "AutoCoverProvider.h"
#include "MusicCoverProvider.h"
#include "MusicPlayer.h"
#ifdef RANCHA_MPRIS
#include "Mpris.h"
#endif
#include "PageImageProvider.h"
#include "SettingsAccess.h"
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
}  // namespace

int main(int argc, char* argv[]) {
  // Animations in step with the screen's own refresh (60, 144 Hz...), as in Chromium: the threaded render loop
  // drives every animation from the vsync of the window's screen. The other loops tick animations from a ~16 ms
  // timer that drifts against the screen, which showed as uneven, stuttering motion. QSG_RENDER_LOOP set by
  // hand (for debugging) still wins.
  if (!qEnvironmentVariableIsSet("QSG_RENDER_LOOP")) qputenv("QSG_RENDER_LOOP", "threaded");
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
  const bool ownScale = !qEnvironmentVariableIsSet("QT_SCALE_FACTOR");
  int startScale = -1;  // the size this run uses; -1: the user's own QT_SCALE_FACTOR wins
  if (ownScale) {
    const rancha::SettingsStore* store = sharedSettingsStoreOrNull();
    const int percent = store ? store->get().uiScale : 100;
    startScale = percent;
    if (percent != 100) qputenv("QT_SCALE_FACTOR", QByteArray::number(percent / 100.0, 'f', 2));
  }
  QGuiApplication app(argc, argv);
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
  // Inter (bundled, see assets/fonts/README.txt): Regular, Medium, SemiBold and Bold. All four files carry the family
  // name "Inter", so font.weight picks the file on Linux and Windows alike; no ExtraBold/Black is bundled.
  // If a font cannot be loaded the system font is used instead.
  // The family names are taken from what each file really registers as, not guessed: a guessed name that does not
  // exist silently falls back to Segoe UI.
  QString regular, medium, semibold, bold;
  struct Face { const char* file; QString* family; };
  for (const Face& face : {Face{"inter-400.ttf", &regular}, Face{"inter-500.ttf", &medium},
                           Face{"inter-600.ttf", &semibold}, Face{"inter-700.ttf", &bold}}) {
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
  if (!regular.isEmpty()) {
    // The normal text: Inter Regular 15px (the headings ask for DemiBold/Bold themselves).
    QFont font(regular);
    font.setPixelSize(15);
    font.setWeight(QFont::Normal);
    font.setHintingPreference(QFont::PreferNoHinting);  // the glyph shapes of Chromium, not squeezed onto the pixel grid
    QGuiApplication::setFont(font);
  }
  QQuickStyle::setStyle(QStringLiteral("Basic"));  // a plain, fully themeable style (our own look comes later)

  QQmlApplicationEngine engine;
  // The reader's pages: QML asks for "image://rancha-pages/page/N" (never a file path).
  engine.addImageProvider(QStringLiteral("rancha-pages"), new PageImageProvider);
  // Automatic covers (R8): "image://rancha-autocover/<name>/<target>", the first page of a book without a cover.
  engine.addImageProvider(QStringLiteral("rancha-autocover"), new AutoCoverProvider);
  // Song covers (R11): "image://rancha-songcover/<url-encoded path>[#version]", the picture embedded in a song file.
  engine.addImageProvider(QStringLiteral("rancha-songcover"), new MusicCoverProvider);
  QObject::connect(
      &engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
  engine.loadFromModule("Rancha", "Main");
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
