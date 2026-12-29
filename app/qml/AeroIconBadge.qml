import QtQuick

// Windows 7 Aero glass icon tile: a small rounded glass tile with a colored gradient, a bright gloss across the top
// half, a light inner rim and a soft shadow. It holds an icon (a line Icon or a designed SectionIcon) as its child.
// The colors come from `from` (top) and `to` (bottom), so every sidebar entry keeps its own color (gold star,
// orange music note, pink gamepad, ...) like the Windows 7 navigation pane, while sharing the glass finish.
Item {
  id: root
  property color from: "#8fd0fb"
  property color to: "#1a5eb0"
  property bool active: false
  default property alias content: holder.data
  implicitWidth: 28
  implicitHeight: 28

  Rectangle {  // a soft shadow under the tile, so it lifts off the pane
    anchors.fill: tile
    anchors.topMargin: 1
    anchors.bottomMargin: -2
    anchors.leftMargin: 0.5
    anchors.rightMargin: 0.5
    radius: tile.radius
    color: Qt.rgba(0.04, 0.16, 0.34, 0.28)
  }
  Rectangle {
    id: tile
    anchors.fill: parent
    radius: width * 0.24
    antialiasing: true
    border.width: 1
    border.color: Qt.darker(root.to, 1.55)
    gradient: Gradient {
      GradientStop { position: 0.0; color: Qt.lighter(root.from, root.active ? 1.12 : 1.0) }
      GradientStop { position: 0.5; color: root.from }
      GradientStop { position: 0.52; color: Qt.darker(root.from, 1.18) }
      GradientStop { position: 1.0; color: root.to }
    }
  }
  // the Aero gloss: a white sheen that fades out just past the middle
  Rectangle {
    anchors.fill: tile
    anchors.margins: 1
    radius: Math.max(0, tile.radius - 1)
    gradient: Gradient {
      GradientStop { position: 0.0; color: Qt.rgba(1, 1, 1, root.active ? 0.82 : 0.68) }
      GradientStop { position: 0.42; color: Qt.rgba(1, 1, 1, 0.22) }
      GradientStop { position: 0.52; color: Qt.rgba(1, 1, 1, 0.0) }
      GradientStop { position: 1.0; color: Qt.rgba(1, 1, 1, 0.10) }
    }
  }
  Rectangle {  // inner light rim
    anchors.fill: tile
    anchors.margins: 1
    radius: Math.max(0, tile.radius - 1)
    color: "transparent"
    border.width: 1
    border.color: Qt.rgba(1, 1, 1, root.active ? 0.78 : 0.55)
  }
  Item { id: holder; anchors.fill: parent }
}
