import QtQuick
import QtQuick.Layouts
import Rancha

// One on / off setting: its name, a short note under it, and a switch on the right. A click anywhere on the row
// flips it. Like RSwitch it only reports the wish (toggled), so the owner keeps the value.
Item {
  id: root
  property string name
  property string note: ""
  property bool checked: false
  signal toggled(bool value)
  Layout.fillWidth: true
  implicitHeight: Math.max(row.implicitHeight, 30) + 10
  opacity: enabled ? 1 : 0.5

  MouseArea {
    anchors.fill: parent
    cursorShape: Qt.PointingHandCursor
    onClicked: {
      SoundBridge.play(root.checked ? "toggle_off" : "toggle_on")
      root.toggled(!root.checked)
    }
  }
  RowLayout {
    id: row
    anchors.left: parent.left
    anchors.right: parent.right
    anchors.verticalCenter: parent.verticalCenter
    spacing: 16
    ColumnLayout {
      Layout.fillWidth: true
      spacing: 2
      Text { Layout.fillWidth: true; text: root.name; color: ThemeBridge.text; font.pixelSize: 13; wrapMode: Text.WordWrap }
      Text {
        Layout.fillWidth: true
        visible: root.note !== ""
        text: root.note
        color: ThemeBridge.textDim
        font.pixelSize: 12
        wrapMode: Text.WordWrap
      }
    }
    RSwitch { checked: root.checked; onToggled: (value) => root.toggled(value) }
  }
}
