import QtQuick
import QtQuick.Controls
import Rancha

// A progress bar in the app's colors: a thin rounded track and an accent fill.
// The aero look is the Windows 7 bar: a white glass track with a blue glass fill and a gloss on top.
ProgressBar {
  id: root
  readonly property var skin: { ThemeBridge.buttonLook; return ThemeBridge.rendererStyle("button", "") }
  readonly property bool aero: skin.look === "aero"
  implicitHeight: root.aero ? 12 : 8
  padding: 0
  background: Rectangle {
    implicitHeight: root.aero ? 12 : 8
    radius: root.aero ? 2 : height / 2
    color: root.aero ? "#ffffff" : (ThemeBridge.isDark ? Qt.rgba(1, 1, 1, 0.1) : Qt.rgba(0, 0, 0, 0.08))
    border.width: root.aero ? 1 : 0
    border.color: "#8e8f8f"
  }
  contentItem: Item {
    implicitHeight: root.aero ? 12 : 8
    Rectangle {
      x: root.aero ? 2 : 0
      y: root.aero ? 2 : 0
      width: Math.max(0, root.visualPosition * parent.width - (root.aero ? 4 : 0))
      height: parent.height - (root.aero ? 4 : 0)
      radius: root.aero ? 1 : height / 2
      color: ThemeBridge.tint
      Rectangle {  // the aero look: a light-to-deep glass fill
        anchors.fill: parent
        radius: parent.radius
        visible: root.aero
        gradient: Gradient {
          GradientStop { position: 0.0; color: Qt.lighter(ThemeBridge.tint, 1.35) }
          GradientStop { position: 1.0; color: ThemeBridge.tint }
        }
      }
      AeroGloss { }
    }
  }
}
