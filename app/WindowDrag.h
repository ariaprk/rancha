#pragma once
#include <QtGlobal>
#ifdef Q_OS_WIN
#include <QAbstractNativeEventFilter>

// Windows only: makes the empty part of the app's own title bars a real "caption" for the system, like Electron's
// -webkit-app-region: drag. The system then moves the window itself (smooth, and Aero Snap works) and a double-click
// maximizes it. The bars are the QML DragArea items (objectName "ranchaDragArea"); a place is a caption only if no
// item that takes the left mouse button (a button, the search box...) is on top of it.
class WindowDragFilter : public QAbstractNativeEventFilter {
 public:
  bool nativeEventFilter(const QByteArray& eventType, void* message, qintptr* result) override;
};
#endif
