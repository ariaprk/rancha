import QtQuick
import QtQuick.Controls
import Rancha

// A radio button in the app's colors (the round twin of RCheckBox).
// The aero look is the Windows 7 radio: a white glass circle with a grey edge, blue when hovered.
RadioButton {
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
    radius: width / 2
    color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, root.hovered ? 0.11 : 0.06)
    border.width: 1.5
    border.color: root.aero
                  ? (root.checked || root.activeFocus || root.hovered ? "#3c7fb1" : "#8e8f8f")
                  : (root.checked || root.activeFocus || root.hovered ? ThemeBridge.tint : ThemeBridge.border)
    Rectangle {  // the aero look: the white glass fill of the circle
      anchors.fill: parent
      anchors.margins: 1
      radius: width / 2
      visible: root.aero
      gradient: Gradient {
        GradientStop { position: 0.0; color: "#ffffff" }
        GradientStop { position: 1.0; color: "#dcebf8" }
      }
    }
    Rectangle {  // the aero look: a gloss over the top half of the round indicator
      anchors.left: parent.left
      anchors.right: parent.right
      anchors.top: parent.top
      anchors.margins: 1
      height: parent.height * 0.5
      radius: width / 2
      visible: root.aero
      gradient: Gradient {
        GradientStop { position: 0.0; color: Qt.rgba(1, 1, 1, 0.4) }
        GradientStop { position: 1.0; color: "transparent" }
      }
    }
    Rectangle {
      anchors.centerIn: parent
      width: 9
      height: 9
      radius: width / 2
      color: root.aero ? ThemeBridge.text : ThemeBridge.tint
      visible: root.checked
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
