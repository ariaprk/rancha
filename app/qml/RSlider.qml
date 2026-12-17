import QtQuick
import QtQuick.Controls
import Rancha

// A slider in the app's colors: a thin track filled with the accent color, a round white knob.
// chunky: the look of the Electron card-size slider (a thick rounded track, dark where empty, a solid accent knob).
Slider {
  id: root
  property bool chunky: false
  implicitHeight: 28
  opacity: enabled ? 1 : 0.5
  background: Rectangle {
    x: root.leftPadding
    y: root.topPadding + root.availableHeight / 2 - height / 2
    width: root.availableWidth
    height: root.chunky ? 10 : 4
    radius: height / 2
    color: root.chunky ? (ThemeBridge.isDark ? "#4b4f58" : "#404040") : Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.15)
    Rectangle {
      width: root.visualPosition * parent.width
      height: parent.height
      radius: height / 2
      color: ThemeBridge.accentColor
    }
  }
  handle: Rectangle {
    x: root.leftPadding + root.visualPosition * (root.availableWidth - width)
    y: root.topPadding + root.availableHeight / 2 - height / 2
    width: root.chunky ? 20 : 18
    height: width
    radius: width / 2
    color: root.chunky ? ThemeBridge.accentColor : "white"
    border.width: root.chunky ? 0 : 3
    border.color: ThemeBridge.accentColor
    scale: root.pressed ? 1.15 : (root.hovered ? 1.07 : 1)
    Behavior on scale { NumberAnimation { duration: ThemeBridge.fastMs } }
  }
}
