import QtQuick
import QtQuick.Controls
import Rancha

// A tick box in the app's colors: a small rounded square filled with the accent color when ticked.
// Works like CheckBox (checked and tristate checkState), but never shows Qt's default indicator.
// The aero look is the Windows 7 check box: a white glass square with a grey edge, blue when hovered.
CheckBox {
  id: root
  readonly property var skin: { ThemeBridge.buttonLook; return ThemeBridge.rendererStyle("button", "") }
  readonly property bool aero: skin.look === "aero"
  implicitHeight: 26
  spacing: 8
  padding: 0
  font.pixelSize: 13
  opacity: enabled ? 1 : 0.5

  indicator: Rectangle {
    implicitWidth: 18
    implicitHeight: 18
    x: root.leftPadding
    y: root.topPadding + (root.availableHeight - height) / 2
    radius: root.aero ? 2 : 5
    color: root.checkState === Qt.Unchecked
           ? Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, root.hovered ? 0.11 : 0.06)
           : ThemeBridge.tint
    border.width: 1.5
    border.color: root.aero
                  ? (root.activeFocus || root.hovered ? "#3c7fb1" : "#8e8f8f")
                  : (root.checkState !== Qt.Unchecked ? ThemeBridge.tint
                     : (root.activeFocus || root.hovered ? ThemeBridge.tint : ThemeBridge.border))
    Behavior on color { ColorAnimation { duration: ThemeBridge.fastMs } }
    Rectangle {  // the aero look: the white glass fill of the box
      anchors.fill: parent
      anchors.margins: 1
      radius: 1
      visible: root.aero
      gradient: Gradient {
        GradientStop { position: 0.0; color: "#ffffff" }
        GradientStop { position: 1.0; color: "#dcebf8" }
      }
    }
    Rectangle {  // the aero look: a gloss over the top half of the box
      anchors.left: parent.left
      anchors.right: parent.right
      anchors.top: parent.top
      anchors.margins: 1
      height: parent.height * 0.5
      radius: 4
      visible: root.aero
      gradient: Gradient {
        GradientStop { position: 0.0; color: Qt.rgba(1, 1, 1, 0.4) }
        GradientStop { position: 1.0; color: "transparent" }
      }
    }
    Icon {
      anchors.centerIn: parent
      visible: root.checkState !== Qt.Unchecked
      name: root.checkState === Qt.PartiallyChecked ? "list" : "check"
      size: 13
      color: root.aero ? ThemeBridge.text : ThemeBridge.tintInk
      lineWidth: 2.2
    }
  }
  contentItem: Text {
    leftPadding: root.indicator.width + root.spacing
    text: root.text
    color: ThemeBridge.text
    font: root.font
    wrapMode: Text.WordWrap
    verticalAlignment: Text.AlignVCenter
    elide: Text.ElideRight
  }
}
