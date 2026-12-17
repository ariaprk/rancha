#include <QtGlobal>
#ifdef Q_OS_WIN
#include "WindowDrag.h"

#include <QCursor>
#include <QGuiApplication>
#include <QMetaObject>
#include <QQuickItem>
#include <QQuickWindow>

#include <windows.h>

namespace {

constexpr const char* kDragArea = "ranchaDragArea";    // the DragArea item
constexpr const char* kDragMouse = "ranchaDragMouse";  // its own MouseArea (does not count as "something on top")
constexpr qreal kBarReach = 90;                        // the bars are at the top: only look there (saves work)

// Walks the visible items under one window point: inDrag = a DragArea is there, blocked = something that takes
// the left mouse button is there (the DragArea's own MouseArea and the full-window back/forward MouseArea do not).
void scan(QQuickItem* item, const QPointF& scenePoint, bool& inDrag, bool& blocked) {
  if (!item->isVisible()) return;
  const QString name = item->objectName();
  const bool hit = item->contains(item->mapFromScene(scenePoint));
  if (name == QLatin1String(kDragArea)) {
    if (hit) inDrag = true;
  } else if (name != QLatin1String(kDragMouse)) {
    if (hit && item->isEnabled() && (item->acceptedMouseButtons() & Qt::LeftButton)) {
      blocked = true;
      return;
    }
  }
  const auto children = item->childItems();
  for (QQuickItem* child : children) {
    scan(child, scenePoint, inDrag, blocked);
    if (blocked) return;
  }
}

QQuickWindow* windowOf(HWND hwnd) {
  const auto windows = QGuiApplication::allWindows();
  for (QWindow* w : windows)
    if (w->winId() == WId(hwnd)) return qobject_cast<QQuickWindow*>(w);
  return nullptr;
}

}  // namespace

bool WindowDragFilter::nativeEventFilter(const QByteArray& eventType, void* message, qintptr* result) {
  if (eventType != "windows_generic_MSG") return false;
  const MSG* msg = static_cast<const MSG*>(message);
  if (msg->message != WM_NCHITTEST && msg->message != WM_NCLBUTTONDBLCLK) return false;

  QQuickWindow* win = windowOf(msg->hwnd);
  if (!win || !win->isVisible() || win->visibility() == QWindow::FullScreen) return false;
  if (msg->message == WM_NCLBUTTONDBLCLK) {
    // a double-click on our caption: maximize / restore with the app's own smooth animation (Main.qml)
    if (msg->wParam != HTCAPTION) return false;
    QMetaObject::invokeMethod(win, "toggleMaximized", Qt::QueuedConnection);
    *result = 0;
    return true;
  }

  // the mouse in window coordinates (the window has no frame, so its geometry is its client area)
  const QPointF local = QPointF(QCursor::pos()) - QPointF(win->geometry().topLeft());
  if (local.y() < 0 || local.y() > kBarReach || local.x() < 0 || local.x() > win->width()) return false;
  bool inDrag = false;
  bool blocked = false;
  scan(win->contentItem(), local, inDrag, blocked);
  if (!inDrag || blocked) return false;
  *result = HTCAPTION;
  return true;
}
#endif
