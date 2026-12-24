import QtQuick
import QtQuick.Layouts
import Rancha

// An option name with its description (when there is one) moved into a small accent info button beside it.
// Hovering the button shows the description in a temporary popup, so the settings stay compact.
Item {
  id: root
  property string text: ""
  property string note: ""
  property real labelSize: 14
  property int labelWeight: Font.DemiBold
  property color labelColor: ThemeBridge.text
  property bool uppercase: false
  property real infoSize: 18
  Layout.fillWidth: true
  implicitHeight: labelText.implicitHeight

  Text {
    id: labelText
    anchors.left: parent.left
    anchors.top: parent.top
    width: Math.min(implicitWidth, Math.max(40, root.width - root.infoSize - 10))
    text: root.text
    color: root.labelColor
    font.pixelSize: root.labelSize
    font.weight: root.labelWeight
    font.letterSpacing: root.uppercase ? 0.8 : 0
    font.capitalization: root.uppercase ? Font.AllUppercase : Font.MixedCase
    wrapMode: Text.WordWrap
  }

  Rectangle {
    id: info
    visible: root.note !== ""
    x: labelText.width + 6
    y: Math.round((labelText.height - height) / 2)
    width: root.infoSize
    height: root.infoSize
    radius: width / 2
    color: Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.12)
    border.width: 1.5
    border.color: ThemeBridge.tint

    Text {
      anchors.centerIn: parent
      text: "!"
      color: ThemeBridge.tint
      font.family: ThemeBridge.fontBold
      font.weight: Font.Bold
      font.pixelSize: Math.round(root.infoSize * 0.61)
    }
    MouseArea {
      id: area
      anchors.fill: parent
      hoverEnabled: true
      acceptedButtons: Qt.LeftButton | Qt.RightButton
      cursorShape: Qt.PointingHandCursor
      onClicked: (mouse) => mouse.accepted = true
    }
    RToolTip {
      shown: area.containsMouse && root.note !== ""
      text: root.note
      delay: 120
      maxWidth: 360
    }
  }
}
