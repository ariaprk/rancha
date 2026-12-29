import QtQuick
import QtQuick.Controls
import Rancha

// A text box in the app's colors: a soft fill, the accent color around it while typing, red when `invalid`.
// With focusRing off the accent border is left out (the music search: focusing it by typing must not flash
// a colored ring around the box).
// The aero look is the Windows 7 text box: a white field with a grey edge that turns blue while typing.
TextField {
  id: root
  property bool invalid: false
  property bool focusRing: true
  readonly property var skin: { ThemeBridge.buttonLook; return ThemeBridge.rendererStyle("button", "") }
  readonly property bool aero: skin.look === "aero"
  implicitHeight: 34
  leftPadding: 10
  rightPadding: 10
  color: ThemeBridge.text
  placeholderTextColor: ThemeBridge.textDim
  selectionColor: ThemeBridge.tint
  selectedTextColor: ThemeBridge.tintInk
  font.pixelSize: 13
  verticalAlignment: TextInput.AlignVCenter
  opacity: enabled ? 1 : 0.5
  background: Rectangle {
    radius: ThemeBridge.radiusSmall
    color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, root.activeFocus ? 0.08 : 0.05)
    border.width: (root.activeFocus && root.focusRing) || root.invalid ? 1.5 : 1
    border.color: root.invalid ? "#ff6b6b" : (root.activeFocus && root.focusRing) ? ThemeBridge.tint : ThemeBridge.border
    Behavior on border.color { ColorAnimation { duration: ThemeBridge.fastMs } }
    Rectangle {  // the aero look: a white field with a grey edge, blue while typing
      anchors.fill: parent
      radius: parent.radius
      visible: root.aero
      color: "#ffffff"
      border.width: 1
      border.color: root.invalid ? "#ff6b6b" : (root.activeFocus && root.focusRing) ? "#3c9ae8" : "#abadb3"
    }
  }
}
