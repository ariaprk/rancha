import QtQuick
import QtQuick.Controls
import Rancha

// One button of the lyric mode switch (plain | line | word). The icon is drawn here: three text lines,
// none lit (plain), the middle line lit (line synced), or the first words of the middle line lit (word synced).
Rectangle {
  id: root
  property string mode: "plain"
  property bool on: false
  property bool available: true
  property string tip: ""
  signal picked()

  implicitWidth: 30
  implicitHeight: 24
  radius: ThemeBridge.radiusSmall
  color: on ? Qt.rgba(ThemeBridge.accentColor.r, ThemeBridge.accentColor.g, ThemeBridge.accentColor.b, 0.22)
            : area.containsMouse && available ? Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.08)
            : "transparent"
  opacity: available ? 1 : 0.35
  Behavior on color { ColorAnimation { duration: 140 } }
  scale: area.pressed && available ? 0.9 : 1
  Behavior on scale { NumberAnimation { duration: 90 } }

  readonly property color lit: on ? ThemeBridge.accentColor : ThemeBridge.text
  readonly property color dim: Qt.rgba(ThemeBridge.textDim.r, ThemeBridge.textDim.g, ThemeBridge.textDim.b, 0.8)

  Column {
    anchors.centerIn: parent
    spacing: 3
    Rectangle { width: 14; height: 2; radius: 1; color: root.dim; anchors.horizontalCenter: parent.horizontalCenter }
    Row {
      anchors.horizontalCenter: parent.horizontalCenter
      spacing: 2
      // word: two lit pieces and a dim one; line: one lit bar; plain: one dim bar
      Rectangle { width: root.mode === "word" ? 5 : 18; height: 3; radius: 1.5
                  color: root.mode === "plain" ? root.dim : root.lit }
      Rectangle { visible: root.mode === "word"; width: 5; height: 3; radius: 1.5; color: root.lit }
      Rectangle { visible: root.mode === "word"; width: 6; height: 3; radius: 1.5; color: root.dim }
    }
    Rectangle { width: 11; height: 2; radius: 1; color: root.dim; anchors.horizontalCenter: parent.horizontalCenter }
  }

  MouseArea {
    id: area
    anchors.fill: parent
    hoverEnabled: true
    cursorShape: root.available ? Qt.PointingHandCursor : Qt.ArrowCursor
    onClicked: if (root.available) { SoundBridge.play("tap"); root.picked() }
  }
  ToolTip.visible: tip !== "" && area.containsMouse
  ToolTip.text: tip
  ToolTip.delay: 600
}
