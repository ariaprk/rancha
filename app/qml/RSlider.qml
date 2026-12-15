import QtQuick
import QtQuick.Controls
import Rancha

// A slider in the app's colors: a thin track filled with the accent color, a round white knob.
Slider {
  id: root
  implicitHeight: 28
  opacity: enabled ? 1 : 0.5
  background: Rectangle {
    x: root.leftPadding
    y: root.topPadding + root.availableHeight / 2 - height / 2
    width: root.availableWidth
    height: 4
    radius: 2
    color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.15)
    Rectangle {
      width: root.visualPosition * parent.width
      height: parent.height
      radius: 2
      color: ThemeBridge.accentColor
    }
  }
  handle: Rectangle {
    x: root.leftPadding + root.visualPosition * (root.availableWidth - width)
    y: root.topPadding + root.availableHeight / 2 - height / 2
    width: 18
    height: 18
    radius: 9
    color: "white"
    border.width: 3
    border.color: ThemeBridge.accentColor
    scale: root.pressed ? 1.15 : (root.hovered ? 1.07 : 1)
    Behavior on scale { NumberAnimation { duration: ThemeBridge.fastMs } }
  }
}
