import QtQuick
import QtQuick.Controls
import Rancha

// A radio button in the app's colors (the round twin of RCheckBox).
RadioButton {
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
    radius: width / 2
    color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, root.hovered ? 0.11 : 0.06)
    border.width: 1.5
    border.color: root.checked || root.activeFocus || root.hovered ? ThemeBridge.accentColor : ThemeBridge.border
    Rectangle {
      anchors.centerIn: parent
      width: 9
      height: 9
      radius: width / 2
      color: ThemeBridge.accentColor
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
