import QtQuick
import Rancha

// The three view buttons (covers / compact / list) as one segmented capsule.
// One accent "thumb" slides between the buttons (a short spring), instead of each button repainting its own fill.
// Hovering a button fades a soft pill in behind its icon; the icon color fades too. Only plain rectangles are
// animated (cheap, always crisp), no vector shapes are scaled or rotated.
Rectangle {
  id: root
  property string viewMode: "covers"
  signal picked(string mode)

  readonly property var modes: [{ m: "covers", i: "viewCovers" }, { m: "compact", i: "viewCompact" }, { m: "list", i: "viewList" }]
  readonly property int current: Math.max(0, modes.findIndex(x => x.m === viewMode))
  readonly property int cell: 40
  readonly property int pad: 3

  implicitWidth: cell * 3 + pad * 2
  implicitHeight: 34
  radius: height / 2
  color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, ThemeBridge.isDark ? 0.09 : 0.07)

  Rectangle {  // the sliding accent thumb
    id: thumb
    x: root.pad + root.current * root.cell
    y: root.pad
    width: root.cell
    height: root.height - root.pad * 2
    radius: height / 2
    antialiasing: true
    gradient: Gradient {
      orientation: Gradient.Horizontal
      GradientStop { position: 0.0; color: ThemeBridge.accentFrom }
      GradientStop { position: 1.0; color: ThemeBridge.accentTo }
    }
    Behavior on x { NumberAnimation { duration: 300; easing.type: Easing.OutBack; easing.overshoot: 0.8 } }
  }

  Repeater {
    model: root.modes
    delegate: Item {
      id: cellItem
      required property var modelData
      required property int index
      readonly property bool selected: root.current === index
      x: root.pad + index * root.cell
      y: root.pad
      width: root.cell
      height: root.height - root.pad * 2

      Rectangle {  // hover pill (not on the selected one, the thumb is already there)
        anchors.fill: parent
        radius: height / 2
        color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.11)
        opacity: area.containsMouse && !cellItem.selected ? 1 : 0
        scale: area.containsMouse && !cellItem.selected ? 1 : 0.85
        Behavior on opacity { NumberAnimation { duration: ThemeBridge.fastMs } }
        Behavior on scale { NumberAnimation { duration: ThemeBridge.medMs; easing.type: Easing.OutCubic } }
      }
      Icon {
        anchors.centerIn: parent
        name: cellItem.modelData.i
        size: 19
        lineWidth: 2.2
        color: cellItem.selected ? "white" : area.containsMouse ? ThemeBridge.text : ThemeBridge.textDim
        Behavior on color { ColorAnimation { duration: ThemeBridge.medMs } }
      }
      MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: root.picked(cellItem.modelData.m)
      }
    }
  }
}
