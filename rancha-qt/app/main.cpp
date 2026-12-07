#include <QFont>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickStyle>

#include "PageImageProvider.h"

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
  QGuiApplication app(argc, argv);
  QGuiApplication::setApplicationName(QStringLiteral("Rancha"));
  QGuiApplication::setOrganizationName(QStringLiteral("Rancha"));
  // The desktop entry / Wayland app id, the same as the Electron app's (APP_ID "rancha").
  // The data folder is NOT taken from Qt (see rancha/data_paths.h).
  QGuiApplication::setDesktopFileName(QStringLiteral("rancha"));
  // Poppins (bundled, like the Electron app). Medium registers as its own family "Poppins Medium"; it is the normal text.
  // If a font cannot be loaded the system font is used instead.
  for (const char* file : {"poppins-400.woff", "poppins-500.woff", "poppins-700.woff"}) {
    if (QFontDatabase::addApplicationFont(QStringLiteral(":/qt/qml/Rancha/assets/fonts/") + QLatin1String(file)) < 0)
      qWarning("Could not load font %s", file);
  }
  if (QFontDatabase::families().contains(QStringLiteral("Poppins Medium"))) {
    QFont font(QStringLiteral("Poppins Medium"));
    font.setPixelSize(15);
    QGuiApplication::setFont(font);
  }
  QQuickStyle::setStyle(QStringLiteral("Basic"));  // a plain, fully themeable style (our own look comes later)

  QQmlApplicationEngine engine;
  // The reader's pages: QML asks for "image://rancha-pages/page/N" (never a file path).
  engine.addImageProvider(QStringLiteral("rancha-pages"), new PageImageProvider);
  QObject::connect(
      &engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
  engine.loadFromModule("Rancha", "Main");
  return app.exec();
}
