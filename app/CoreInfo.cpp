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

QString CoreInfo::windowMotion() const {
#if defined(Q_OS_WIN)
  return QStringLiteral("overlay");
#elif defined(Q_OS_LINUX) || defined(Q_OS_FREEBSD)
  // Use the compositor's own maximize/restore animation on X11 as well as Wayland. An app-drawn overlay on X11
  // finished first and then the window manager's maximize animation moved the real window again (a one-frame
  // jump at the end). Native maximize is smooth on both (KWin's stretch effect on Wayland and XWayland).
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
