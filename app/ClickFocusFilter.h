#pragma once

#include <QEvent>
#include <QMouseEvent>
#include <QObject>
#include <QQuickItem>
#include <QQuickWindow>

// A mouse press anywhere outside the text box that has the keyboard takes focus away from it, so a field does not
// keep capturing typing after the pointer moves on. The press is only observed, never consumed: whichever control
// was clicked still receives it normally (and a text box that was clicked takes focus as usual).
class ClickFocusFilter : public QObject {
 public:
  explicit ClickFocusFilter(QQuickWindow* window) : QObject(window), window_(window) {
    window_->installEventFilter(this);
  }

 protected:
  bool eventFilter(QObject* watched, QEvent* event) override {
    if (watched != window_ || event->type() != QEvent::MouseButtonPress) return false;
    QQuickItem* focused = window_->activeFocusItem();
    if (!focused) return false;
    QQuickItem* editable = nullptr;
    for (QQuickItem* item = focused; item; item = item->parentItem()) {
      if (item->inherits("QQuickTextInput") || item->inherits("QQuickTextEdit")) {
        editable = item;
        break;
      }
    }
    if (!editable) return false;
    const QPointF scenePos = static_cast<QMouseEvent*>(event)->position();
    if (editable->contains(editable->mapFromScene(scenePos))) return false;
    // The clicked control will take focus itself when it should; until then the old text box must not keep it.
    focused->setFocus(false, Qt::MouseFocusReason);
    if (window_->activeFocusItem() == focused && editable != focused)
      editable->setFocus(false, Qt::MouseFocusReason);
    return false;
  }

 private:
  QQuickWindow* window_;
};
