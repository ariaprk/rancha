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
      // `position` is the logical value (0 = start, 1 = end). When the slider is mirrored (RTL) the
      // fill grows from the right edge instead of the left, while the handle follows visualPosition.
      width: root.position * parent.width
      x: root.mirrored ? parent.width - width : 0
      height: parent.height
      radius: height / 2
      color: ThemeBridge.tint
    }
  }
  handle: Rectangle {
    x: root.leftPadding + root.visualPosition * (root.availableWidth - width)
    y: root.topPadding + root.availableHeight / 2 - height / 2
    width: root.chunky ? 20 : 18
    height: width
    radius: width / 2
    color: root.chunky ? ThemeBridge.tint : "white"
    border.width: root.chunky ? 0 : 3
    border.color: ThemeBridge.tint
    scale: root.pressed ? 1.15 : (root.hovered ? 1.07 : 1)
    Behavior on scale { NumberAnimation { duration: ThemeBridge.fastMs } }
  }
}
