import QtQuick
import QtQuick.Controls
import Rancha

// A text box in the app's colors: a soft fill, the accent color around it while typing, red when `invalid`.
// With focusRing off the accent border is left out (the music search: focusing it by typing must not flash
// a colored ring around the box).
TextField {
  id: root
  property bool invalid: false
  property bool focusRing: true
  implicitHeight: 34
  leftPadding: 10
  rightPadding: 10
  color: ThemeBridge.text
  placeholderTextColor: ThemeBridge.textDim
  selectionColor: ThemeBridge.accentColor
  selectedTextColor: "white"
  font.pixelSize: 13
  verticalAlignment: TextInput.AlignVCenter
  opacity: enabled ? 1 : 0.5
  background: Rectangle {
    radius: ThemeBridge.radiusSmall
    color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, root.activeFocus ? 0.08 : 0.05)
    border.width: (root.activeFocus && root.focusRing) || root.invalid ? 1.5 : 1
    border.color: root.invalid ? "#ff6b6b" : (root.activeFocus && root.focusRing) ? ThemeBridge.accentColor : ThemeBridge.border
    Behavior on border.color { ColorAnimation { duration: ThemeBridge.fastMs } }
  }
}
