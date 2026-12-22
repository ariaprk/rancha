import QtQuick
import QtQuick.Controls
import Rancha

// A tick box in the app's colors: a small rounded square filled with the accent color when ticked.
// Works like CheckBox (checked and tristate checkState), but never shows Qt's default indicator.
CheckBox {
  id: root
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
    radius: 5
    color: root.checkState === Qt.Unchecked
           ? Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, root.hovered ? 0.11 : 0.06)
           : ThemeBridge.accentColor
    border.width: 1.5
    border.color: root.checkState !== Qt.Unchecked ? ThemeBridge.accentColor
                  : (root.activeFocus || root.hovered ? ThemeBridge.accentColor : ThemeBridge.border)
    Behavior on color { ColorAnimation { duration: ThemeBridge.fastMs } }
    Icon {
      anchors.centerIn: parent
      visible: root.checkState !== Qt.Unchecked
      name: root.checkState === Qt.PartiallyChecked ? "list" : "check"
      size: 13
      color: "white"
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
