import QtQuick
import QtQuick.Layouts
import Rancha

// One on / off setting: a switch, then its name and a short note under it. A click anywhere on the row flips it.
// Keeping the switch beside the text (instead of at the far edge of a wide card) keeps the two visually connected.
// Like RSwitch it only reports the wish (toggled), so the owner keeps the value.
Item {
  id: root
  property string name
  property string note: ""
  property bool checked: false
  signal toggled(bool value)
  Layout.fillWidth: true
  implicitHeight: Math.max(row.implicitHeight, 34) + 16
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
    spacing: 12
    RSwitch {
      Layout.alignment: Qt.AlignTop
      Layout.topMargin: 1
      checked: root.checked
      onToggled: (value) => root.toggled(value)
    }
    ColumnLayout {
      Layout.fillWidth: true
      spacing: 5
      Text { Layout.fillWidth: true; text: root.name; color: ThemeBridge.text; font.pixelSize: 14; wrapMode: Text.WordWrap }
      Text {
        Layout.fillWidth: true
        visible: root.note !== ""
        text: root.note
        color: ThemeBridge.textDim
        font.pixelSize: 13
        lineHeight: 1.35
        wrapMode: Text.WordWrap
      }
    }
  }
}
