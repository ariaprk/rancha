import QtQuick
import QtQuick.Controls
import Rancha

// A slider in the app's colors: a thin track filled with the accent color, a round white knob.
// chunky: the look of the Electron card-size slider (a thick rounded track, dark where empty, a solid accent knob).
// The aero look is the Windows 7 slider: a grey glass track with a blue fill and a glossy round knob.
Slider {
  id: root
  property bool chunky: false
  readonly property var skin: { ThemeBridge.buttonLook; return ThemeBridge.rendererStyle("button", "") }
  readonly property bool aero: skin.look === "aero"
  implicitHeight: 28
  opacity: enabled ? 1 : 0.5
  background: Rectangle {
    x: root.leftPadding
    y: root.topPadding + root.availableHeight / 2 - height / 2
    width: root.availableWidth
    height: root.chunky ? 10 : (root.aero ? 6 : 4)
    radius: height / 2
    color: root.chunky ? (ThemeBridge.isDark ? "#4b4f58" : "#404040") : Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.15)
    Rectangle {  // the aero look: the grey glass of the empty track
      anchors.fill: parent
      radius: parent.radius
      visible: root.aero
      border.width: 1
      border.color: "#8e9fb1"
      gradient: Gradient {
        GradientStop { position: 0.0; color: "#e4ebf2" }
        GradientStop { position: 1.0; color: "#c3d0dd" }
      }
    }
    Rectangle {
      // `position` is the logical value (0 = start, 1 = end). When the slider is mirrored (RTL) the
      // fill grows from the right edge instead of the left, while the handle follows visualPosition.
      width: root.position * parent.width
      x: root.mirrored ? parent.width - width : 0
      height: parent.height
      radius: height / 2
      color: ThemeBridge.tint
      Rectangle {  // the aero look: the blue glass fill
        anchors.fill: parent
        radius: parent.radius
        visible: root.aero
        gradient: Gradient {
          GradientStop { position: 0.0; color: "#a9dcff" }
          GradientStop { position: 1.0; color: "#2f8fe0" }
        }
      }
    }
  }
  handle: Rectangle {
    x: root.leftPadding + root.visualPosition * (root.availableWidth - width)
    y: root.topPadding + root.availableHeight / 2 - height / 2
    width: root.chunky ? 20 : 18
    height: width
    radius: width / 2
    color: root.chunky ? ThemeBridge.tint : "white"
    border.width: root.chunky ? 0 : (root.aero ? 1 : 3)
    border.color: root.aero ? "#6d8aa6" : ThemeBridge.tint
    Rectangle {  // the aero look: a gloss over the top half of the knob
      anchors.left: parent.left
      anchors.right: parent.right
      anchors.top: parent.top
      anchors.margins: 2
      height: parent.height * 0.5
      radius: width / 2
      visible: root.aero && !root.chunky
      gradient: Gradient {
        GradientStop { position: 0.0; color: Qt.rgba(1, 1, 1, 0.45) }
        GradientStop { position: 1.0; color: "transparent" }
      }
    }
    scale: root.pressed ? 1.15 : (root.hovered ? 1.07 : 1)
    Behavior on scale { NumberAnimation { duration: ThemeBridge.fastMs } }
  }
}
