#include "CoreInfo.h"

#include <QCursor>
#include <QEasingCurve>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QGuiApplication>
#include <QMetaObject>
#include <QMutex>
#include <QMutexLocker>
#include <QPointer>
#include <QQuickWindow>
#include <QScreen>
#include <QTimer>
#include <QtMath>

#ifdef Q_OS_WIN
#include <dwmapi.h>
#include <windows.h>
#endif

#include <algorithm>
#include <string>
#include <vector>

#include "rancha/natural_compare.h"
#include "rancha/data_paths.h"
#include "rancha/version.h"

// One window move/resize animation. For a Quick window it is stepped once per rendered frame (frameSwapped, so on
// a 120 Hz screen it runs at 120 fps and never does two resizes between two frames, which only made it choppier);
// a slow watchdog timer keeps it moving and makes sure it ends even when frames stop arriving (hidden window).
struct CoreInfo::WindowAnimation : public QObject {
  QPointer<QWindow> window;
  QRectF from;
  QRectF to;
  int duration = 0;
  bool maximizeAtEnd = false;
  QElapsedTimer clock;
  QTimer watchdog;
  QMetaObject::Connection frameConn;
  QRect lastRect;
  QEasingCurve curve = QEasingCurve(QEasingCurve::OutCubic);
};

CoreInfo::CoreInfo(QObject* parent) : QObject(parent) {}

QString CoreInfo::version() const { return QString::fromLatin1(rancha::kVersion); }

QString CoreInfo::sortDemo() const {
  std::vector<std::string> names = {"Episode 10", "Episode 2", "Episode 1", "Episode 11"};
  std::sort(names.begin(), names.end(), [](const std::string& a, const std::string& b) { return rancha::naturalCompare(a, b) < 0; });
  QStringList parts;
  for (const auto& name : names) parts << QString::fromStdString(name);
  return parts.join(QStringLiteral(" · "));
}

QString CoreInfo::dataFolder() const {
  try {
    return QString::fromStdString(rancha::dataPaths().root.string());
  } catch (const std::exception&) {
    return {};
  }
}

QPointF CoreInfo::cursorPos() const { return QPointF(QCursor::pos()); }

void CoreInfo::moveWindow(QWindow* window, qreal x, qreal y) const {
  if (window) window->setPosition(qRound(x), qRound(y));
}

QRectF CoreInfo::availableRect(QWindow* window) const {
  const QScreen* screen = window && window->screen() ? window->screen() : QGuiApplication::primaryScreen();
  return screen ? QRectF(screen->availableGeometry()) : QRectF();
}

bool CoreInfo::windowAnimating(QWindow* window) const { return animations_.contains(window); }

namespace {
QMutex g_windowShotMutex;
QHash<QString, QImage> g_windowShots;
int g_windowShotSerial = 0;

QString storeShot(const QImage& shot) {
  if (shot.isNull()) return {};
  QMutexLocker lock(&g_windowShotMutex);
  if (g_windowShots.size() > 8) g_windowShots.clear();  // only the last shots are ever shown
  const QString id = QString::number(++g_windowShotSerial);
  g_windowShots.insert(id, shot);
  return id;
}
}  // namespace

QString CoreInfo::captureWindow(QWindow* window) {
  auto* quick = qobject_cast<QQuickWindow*>(window);
  if (!quick) return {};
  return storeShot(quick->grabWindow());
}

namespace {
#ifdef Q_OS_WIN
// Hides or shows the window at the desktop compositor level (DWM cloak): it keeps its place in the taskbar and
// its focus, receives resizes and renders normally, but nothing of it is drawn on screen.
void cloakWindow(WId id, bool on) {
  const BOOL value = on ? TRUE : FALSE;
  DwmSetWindowAttribute(reinterpret_cast<HWND>(id), DWMWA_CLOAK, &value, sizeof(value));
}
#endif
// Pumps posted events (layout requests, polish) and waits for a couple of rendered frames, without taking in
// user input. Returns false when the window stopped rendering (the caller carries on after the timeout).
bool waitForFrames(QQuickWindow* quick, int frames, int timeoutMs) {
  QEventLoop loop;
  QTimer timeout;
  timeout.setSingleShot(true);
  timeout.setInterval(timeoutMs);
  QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
  int seen = 0;
  const auto conn = QObject::connect(quick, &QQuickWindow::frameSwapped, &loop, [&] {
    if (++seen >= frames) loop.quit();
  }, Qt::QueuedConnection);
  QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
  if (seen < frames) {
    timeout.start();
    loop.exec(QEventLoop::ExcludeUserInputEvents);
  }
  QObject::disconnect(conn);
  return seen >= frames;
}
}  // namespace

QString CoreInfo::captureWindowAt(QWindow* window, const QRectF& layoutRect, bool maximized) {
#ifdef Q_OS_WIN
  auto* quick = qobject_cast<QQuickWindow*>(window);
  if (!quick || layoutRect.width() < 1 || layoutRect.height() < 1) return {};
  const WId hwnd = quick->winId();
  const bool wasMaximized = quick->windowStates().testFlag(Qt::WindowMaximized);
  const QRect oldGeom = quick->geometry();
  cloakWindow(hwnd, true);
  DwmFlush();  // let the compositor apply the cloak before the window changes shape
  // the real final state too: a maximized window also draws the "restore" control instead of "maximize"
  quick->setWindowState(maximized ? Qt::WindowMaximized : Qt::WindowNoState);
  quick->setGeometry(layoutRect.toRect());
  waitForFrames(quick, 3, 150);  // layout and render at the final size, hidden (new cover delegates load their pictures)
  const QImage shot = quick->grabWindow();
  // put the window back exactly as it was and let it draw its old look again, still hidden, before showing it
  quick->setGeometry(oldGeom);
  quick->setWindowState(wasMaximized ? Qt::WindowMaximized : Qt::WindowNoState);
  waitForFrames(quick, 2, 100);
  cloakWindow(hwnd, false);
  return storeShot(shot);
#else
  Q_UNUSED(window);
  Q_UNUSED(layoutRect);
  Q_UNUSED(maximized);
  return {};
#endif
}

QImage CoreInfo::windowShot(const QString& id, QSize* size) {
  QMutexLocker lock(&g_windowShotMutex);
  const auto it = g_windowShots.constFind(id);
  if (it == g_windowShots.constEnd()) return {};
  if (size) *size = it->size();
  return *it;
}

void CoreInfo::animateWindow(QWindow* window, const QRectF& from, const QRectF& to, int ms, bool maximizeAtEnd) {
  if (!window) return;
  if (WindowAnimation* old = animations_.take(window)) {
    old->watchdog.stop();  // a stopped animation must not run its end step
    QObject::disconnect(old->frameConn);
    old->window = nullptr;
    old->deleteLater();
  }
  window->setGeometry(from.toRect());
  if (ms <= 0) {
    window->setGeometry(to.toRect());
    if (maximizeAtEnd) window->showMaximized();
    return;
  }
  auto* animation = new WindowAnimation;
  animation->window = window;
  animation->from = from;
  animation->to = to;
  animation->duration = ms;
  animation->maximizeAtEnd = maximizeAtEnd;
  animation->lastRect = from.toRect();
  animation->clock.start();

  QPointer<WindowAnimation> keep(animation);
  auto step = [this, animation = keep]() {
    if (!animation) return;
    if (!animation->window) {  // the window went away mid-flight
      animation->watchdog.stop();
      QObject::disconnect(animation->frameConn);
      animations_.remove(animations_.key(animation));
      animation->deleteLater();
      return;
    }
    const qreal t = qMin<qreal>(1.0, qreal(animation->clock.elapsed()) / qreal(animation->duration));
    const qreal eased = animation->curve.valueForProgress(t);
    const QRectF rect(animation->from.x() + (animation->to.x() - animation->from.x()) * eased,
                      animation->from.y() + (animation->to.y() - animation->from.y()) * eased,
                      animation->from.width() + (animation->to.width() - animation->from.width()) * eased,
                      animation->from.height() + (animation->to.height() - animation->from.height()) * eased);
    const bool done = t >= 1.0;
    const QRect target = (done ? animation->to : rect).toRect();
    if (target != animation->lastRect) {  // one geometry change per frame, never a duplicate between two frames
      animation->lastRect = target;
      animation->window->setGeometry(target);
    }
    if (done || animation->clock.elapsed() >= animation->duration) {
      if (animation->maximizeAtEnd) animation->window->showMaximized();
      animation->watchdog.stop();
      QObject::disconnect(animation->frameConn);
      animations_.remove(animations_.key(animation));
      animation->deleteLater();
    }
  };

  if (auto* quick = qobject_cast<QQuickWindow*>(window)) {
    // frameSwapped is emitted on the render thread after a frame is on screen: queue the next step to the GUI
    // thread, so the geometry changes exactly once per displayed frame (the screen's own refresh rate).
    animation->frameConn = QObject::connect(quick, &QQuickWindow::frameSwapped, this, step, Qt::QueuedConnection);
  }
  // Fallback: a slow timer keeps time-based progress if frames stop (window hidden) and guarantees the end.
  animation->watchdog.setTimerType(Qt::CoarseTimer);
  animation->watchdog.setInterval(100);
  QObject::connect(&animation->watchdog, &QTimer::timeout, this, step);
  animation->watchdog.start();

  animations_.insert(window, animation);
}
