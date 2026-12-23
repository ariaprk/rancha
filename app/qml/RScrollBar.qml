import QtQuick
import QtQuick.Controls
import Rancha

// The app's scrollbar in place of Qt's plain default: a slim rounded pill in the theme colors, inset from
// the view's edge with a clear gap from the window border (so the window's resize strips along the edges
// never sit under it). It appears while scrolling or while the pointer is on it.
ScrollBar {
  id: control
  implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset,
                          implicitContentWidth + leftPadding + rightPadding)
  implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset,
                           implicitContentHeight + topPadding + bottomPadding)
  padding: 4
  minimumSize: orientation === Qt.Horizontal ? height / width : width / height

  contentItem: Rectangle {
    implicitWidth: 6
    implicitHeight: 6
    radius: width / 2
    color: control.pressed || control.hovered ? ThemeBridge.tint : ThemeBridge.text
    opacity: {
      if (control.size >= 1.0) return 0.0
      if (control.pressed || control.hovered) return 0.75
      if (control.active || control.policy === ScrollBar.AlwaysOn) return 0.45
      return 0.0
    }
    Behavior on opacity { NumberAnimation { duration: ThemeBridge.fastMs } }
    Behavior on color { ColorAnimation { duration: ThemeBridge.fastMs } }
  }
  background: Item {}
}
