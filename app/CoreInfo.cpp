#include "CoreInfo.h"

#include <QCursor>
#include <QEasingCurve>
#include <QGuiApplication>
#include <QPointer>
#include <QScreen>
#include <QVariantAnimation>

#include <algorithm>
#include <string>
#include <vector>

#include "rancha/natural_compare.h"
#include "rancha/data_paths.h"
#include "rancha/version.h"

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

void CoreInfo::animateWindow(QWindow* window, const QRectF& from, const QRectF& to, int ms, bool maximizeAtEnd) {
  if (!window) return;
  if (QVariantAnimation* old = animations_.take(window)) {
    old->disconnect(this);  // a stopped animation must not run its end step
    old->stop();
    old->deleteLater();
  }
  const QRect start = from.toRect();
  const QRect goal = to.toRect();
  window->setGeometry(start);
  if (ms <= 0) {
    window->setGeometry(goal);
    if (maximizeAtEnd) window->showMaximized();
    return;
  }
  auto* animation = new QVariantAnimation(this);
  animation->setStartValue(start);
  animation->setEndValue(goal);
  animation->setDuration(ms);
  animation->setEasingCurve(QEasingCurve::OutCubic);  // quick at first, then a soft landing
  const QPointer<QWindow> guard(window);
  connect(animation, &QVariantAnimation::valueChanged, this, [guard](const QVariant& value) {
    if (guard) guard->setGeometry(value.toRect());
  });
  connect(animation, &QVariantAnimation::finished, this, [this, guard, animation, window, goal, maximizeAtEnd] {
    if (animations_.value(window) == animation) animations_.remove(window);
    animation->deleteLater();
    if (!guard) return;
    guard->setGeometry(goal);
    if (maximizeAtEnd) guard->showMaximized();
  });
  animations_.insert(window, animation);
  animation->start();
}
