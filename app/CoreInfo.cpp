#include "CoreInfo.h"

#include <QCursor>
#include <QEasingCurve>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QMetaObject>
#include <QMutex>
#include <QMutexLocker>
#include <QPointer>
#include <QQuickWindow>
#include <QScreen>
#include <QTimer>
#include <QtMath>

#include <algorithm>
#include <string>
#include <vector>

#include "rancha/natural_compare.h"
#include "rancha/data_paths.h"
#include "rancha/version.h"

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dwmapi.h>
#ifndef DWMWA_TRANSITIONS_FORCEDISABLED
#define DWMWA_TRANSITIONS_FORCEDISABLED 3
#endif
#endif

namespace {
// Windows (DWM) normally plays its own maximize / restore animation when the window state changes. While the
// app resizes the real window frame by frame that animation would fight ours and show a second, stretched
// picture at the end, so it is muted for the duration of the move (restored afterwards).
void setSystemTransitions(QWindow* window, bool allowed) {
#ifdef Q_OS_WIN
  if (!window) return;
  const HWND hwnd = reinterpret_cast<HWND>(window->winId());
  if (!hwnd) return;
  const BOOL disabled = allowed ? FALSE : TRUE;
  DwmSetWindowAttribute(hwnd, DWMWA_TRANSITIONS_FORCEDISABLED, &disabled, sizeof(disabled));
#else
  Q_UNUSED(window);
  Q_UNUSED(allowed);
#endif
}
}  // namespace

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
  bool done = false;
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

QString CoreInfo::windowMotion() const {
#if defined(Q_OS_WIN)
  // Resize the real window once per displayed frame: the QML layout reflows continuously and the final frame
  // is the real maximized window, so there is no jump when a snapshot would show the old layout scaled.
  return QStringLiteral("live");
#elif defined(Q_OS_LINUX) || defined(Q_OS_FREEBSD)
  // Use the compositor's own maximize/restore animation on X11 as well as Wayland (KWin's native effect).
  return QStringLiteral("none");
#else
  return QStringLiteral("none");
#endif
}

bool CoreInfo::customWindowMotion() const { return windowMotion() != QLatin1String("none"); }

QPointF CoreInfo::cursorPos() const { return QPointF(QCursor::pos()); }

void CoreInfo::moveWindow(QWindow* window, qreal x, qreal y) const {
  if (window) window->setPosition(qRound(x), qRound(y));
}

void CoreInfo::setWindowRect(QWindow* window, const QRectF& rect) const {
  if (window) window->setGeometry(rect.toRect());
}

QRectF CoreInfo::windowRect(QWindow* window) const {
  return window ? QRectF(window->geometry()) : QRectF();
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
  g_windowShots.clear();  // only the newest shot is ever shown; free the older full-size picture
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

void CoreInfo::releaseWindowShots() {
  QMutexLocker lock(&g_windowShotMutex);
  g_windowShots.clear();
}

QImage CoreInfo::windowShot(const QString& id, QSize* size) {
  QMutexLocker lock(&g_windowShotMutex);
  const auto it = g_windowShots.constFind(id);
  if (it == g_windowShots.constEnd()) return {};
  if (size) *size = it->size();
  return *it;
}

void CoreInfo::animateWindow(QWindow* window, const QRectF& from, const QRectF& to, int ms, bool maximizeAtEnd,
                             bool restoreFromMaximized) {
  if (!window) return;
  if (WindowAnimation* old = animations_.take(window)) {
    old->done = true;  // a stopped animation must not run its end step
    old->watchdog.stop();
    QObject::disconnect(old->frameConn);
    old->window = nullptr;
    old->deleteLater();
  }
  const QRect startRect = from.toRect();
  const QRect endRect = to.toRect();
  const bool isMaximized = (window->windowState() & Qt::WindowMaximized) != 0;
  if (restoreFromMaximized && isMaximized) {
    // Leave the maximized state without a visible jump: the system transition is muted and the window is put
    // back at the maximized rectangle before the next paint, then the live resize starts from there.
    setSystemTransitions(window, false);
    window->showNormal();
    window->setGeometry(startRect);
  } else if (window->geometry() != startRect) {
    window->setGeometry(startRect);
  }
  if (ms <= 0) {
    window->setGeometry(endRect);
    if (maximizeAtEnd) window->showMaximized();
    setSystemTransitions(window, true);
    emit windowAnimationFinished();
    return;
  }

  auto* animation = new WindowAnimation;
  animation->window = window;
  animation->from = from;
  animation->to = to;
  animation->duration = ms;
  animation->maximizeAtEnd = maximizeAtEnd;
  animation->lastRect = startRect;
  animation->clock.start();

  QPointer<WindowAnimation> keep(animation);
  auto cleanup = [this, animation = keep]() {
    if (!animation) return;
    animation->watchdog.stop();
    QObject::disconnect(animation->frameConn);
    animations_.remove(animations_.key(animation));
    animation->deleteLater();
  };
  auto finish = [this, animation = keep, cleanup]() {
    if (!animation || animation->done) return;
    animation->done = true;
    if (animation->window) {
      if (animation->maximizeAtEnd) animation->window->showMaximized();
      // Give the state change its synchronous handling first, then allow system transitions again.
      setSystemTransitions(animation->window, true);
    }
    cleanup();
    emit windowAnimationFinished();
  };
  auto step = [animation = keep, finish]() {
    if (!animation || animation->done) return;
    if (!animation->window) {  // the window went away mid-flight
      finish();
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
    if (done || animation->clock.elapsed() >= animation->duration) finish();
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

void CoreInfo::stopWindowAnimation(QWindow* window) {
  if (!window) return;
  if (WindowAnimation* old = animations_.take(window)) {
    old->done = true;
    old->watchdog.stop();
    QObject::disconnect(old->frameConn);
    old->window = nullptr;
    old->deleteLater();
  }
  setSystemTransitions(window, true);
}
