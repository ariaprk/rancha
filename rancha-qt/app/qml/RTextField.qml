import QtQuick
import QtQuick.Controls
import Rancha

// A text box in the app's colors: a soft fill, the accent color around it while typing, red when `invalid`.
TextField {
  id: root
  property bool invalid: false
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
    border.width: root.activeFocus || root.invalid ? 1.5 : 1
    border.color: root.invalid ? "#ff6b6b" : root.activeFocus ? ThemeBridge.accentColor : ThemeBridge.border
    Behavior on border.color { ColorAnimation { duration: ThemeBridge.fastMs } }
  }
}
