#pragma once
#include <QHash>
#include <QImage>
#include <QObject>
#include <QPointF>
#include <QRectF>
#include <QWindow>
#include <QString>
#include <QtQml/qqmlregistration.h>

// The small bridge that lets the window ask the core things. Here: its version and a demonstration of natural sorting.
class CoreInfo : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON
  Q_PROPERTY(QString version READ version CONSTANT)
  Q_PROPERTY(QString sortDemo READ sortDemo CONSTANT)
  Q_PROPERTY(QString dataFolder READ dataFolder CONSTANT)  // Settings > About > "Your data" (Q7)
  // How the window animates maximize / restore: "live" on Windows (the real window is resized once per
  // displayed frame, so the layout reflows with it), "none" elsewhere (Linux lets the compositor animate).
  Q_PROPERTY(QString windowMotion READ windowMotion CONSTANT)
  Q_PROPERTY(bool customWindowMotion READ customWindowMotion CONSTANT)

 public:
  explicit CoreInfo(QObject* parent = nullptr);
  QString version() const;
  QString sortDemo() const;
  QString dataFolder() const;
  QString windowMotion() const;
  bool customWindowMotion() const;
  // The mouse position on the screen (device-independent pixels, like QWindow::x/y). DragArea moves the window by it
  // on Windows: the position inside the moving window would lag behind and make the window jump.
  Q_INVOKABLE QPointF cursorPos() const;
  // Moves the window to x, y with ONE call (setting Window.x and Window.y in QML makes two moves, which shows as a
  // zig-zag while dragging).
  Q_INVOKABLE void moveWindow(QWindow* window, qreal x, qreal y) const;
  // Sets the window's rectangle in one call (one geometry change instead of four).
  Q_INVOKABLE void setWindowRect(QWindow* window, const QRectF& rect) const;
  // The window's real rectangle right now (device-independent global pixels).
  Q_INVOKABLE QRectF windowRect(QWindow* window) const;
  // The part of the window's screen the apps may use (without the task bar), device-independent pixels.
  Q_INVOKABLE QRectF availableRect(QWindow* window) const;
  // Moves and sizes the window from one rectangle to another in `ms` milliseconds: ONE setGeometry per frame (not four
  // separate x / y / width / height changes), fast start and soft landing. maximizeAtEnd: the window is really
  // maximized when it arrives (so the system knows it is). restoreFromMaximized: leave the maximized state first
  // without moving visibly, then animate from `from`. The system's own maximize/restore transition is muted on
  // Windows while this runs. A new call replaces one still running.
  Q_INVOKABLE void animateWindow(QWindow* window, const QRectF& from, const QRectF& to, int ms, bool maximizeAtEnd,
                                 bool restoreFromMaximized = false);
  Q_INVOKABLE void stopWindowAnimation(QWindow* window);
  Q_INVOKABLE bool windowAnimating(QWindow* window) const;
  // A picture of the window as it is now, for the QML overlay that plays the maximize / restore move: the
  // snapshot is only scaled on the GPU (smooth at the screen's refresh rate, no relayout, no jitter). Returns
  // the id for "image://rancha-windowshot/<id>", or "" if grabbing failed (the caller then animates the window
  // itself with animateWindow).
  Q_INVOKABLE QString captureWindow(QWindow* window);
  Q_INVOKABLE void releaseWindowShots();  // free the full-window picture once the move is over
  static QImage windowShot(const QString& id, QSize* size);

 signals:
  // The live move/resize reached its end (or was stopped).
  void windowAnimationFinished();

 private:
  struct WindowAnimation;
  QHash<QWindow*, WindowAnimation*> animations_;
};
