import QtQuick
import QtQuick.Controls
import Rancha

// A round button of the Music page's bottom bar (play / pause, next, shuffle, repeat, volume, lyrics, mini player).
// `big` = the accent-filled play button; `on` lights the icon in the accent color; `badge` is a tiny label ("1").
Rectangle {
  id: root
  property string iconName
  property bool on: false
  property bool big: false
  property string tip: ""
  property string badge: ""
  signal clicked

  implicitWidth: big ? 44 : 34
  implicitHeight: implicitWidth
  radius: width / 2
  color: big ? ThemeBridge.accentColor
             : area.containsMouse ? Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.08) : "transparent"
  opacity: enabled ? 1 : 0.45

  Icon {
    anchors.centerIn: parent
    name: root.iconName
    size: root.big ? 22 : 18
    color: root.big ? "white" : root.on ? ThemeBridge.accentColor : ThemeBridge.text
  }
  Text {
    visible: root.badge !== ""
    text: root.badge
    anchors.right: parent.right
    anchors.top: parent.top
    anchors.margins: 3
    color: ThemeBridge.accentColor
    font.pixelSize: 10
    font.bold: true
  }
  MouseArea {
    id: area
    anchors.fill: parent
    hoverEnabled: true
    cursorShape: Qt.PointingHandCursor
    onClicked: { SoundBridge.play("tap"); root.clicked() }
  }
  ToolTip.visible: tip !== "" && area.containsMouse
  ToolTip.text: tip
  ToolTip.delay: 600
}
