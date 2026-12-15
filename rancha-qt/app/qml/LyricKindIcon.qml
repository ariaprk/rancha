import QtQuick
import QtQuick.Controls
import Rancha

// Small mark for the lyric column of the song list:
//   "Word"  - word-synced (lit pieces inside the middle line, like words lighting up one by one)
//   "Line"  - line-synced (one whole lit line between two dim ones)
//   "Plain" - plain text (three even dim lines)
// Anything else draws nothing. Hovering shows the kind in words.
Item {
  id: root
  property string kind: ""
  property color accent: ThemeBridge.accentColor
  readonly property color dim: Qt.rgba(ThemeBridge.textDim.r, ThemeBridge.textDim.g, ThemeBridge.textDim.b, 0.75)
  implicitWidth: 22
  implicitHeight: 14
  visible: kind === "Word" || kind === "Line" || kind === "Plain"

  Column {
    anchors.centerIn: parent
    spacing: 3
    Rectangle { width: 16; height: 2; radius: 1; color: root.dim }
    Row {
      spacing: 2
      visible: root.kind === "Word"
      Rectangle { width: 5; height: 3; radius: 1.5; color: root.accent }
      Rectangle { width: 4; height: 3; radius: 1.5; color: root.accent }
      Rectangle { width: 5; height: 3; radius: 1.5; color: root.dim }
    }
    Rectangle {
      visible: root.kind !== "Word"
      width: root.kind === "Line" ? 18 : 12
      height: root.kind === "Line" ? 3 : 2
      radius: height / 2
      color: root.kind === "Line" ? root.accent : root.dim
    }
    Rectangle { width: root.kind === "Plain" ? 14 : 11; height: 2; radius: 1; color: root.dim }
  }

  HoverHandler { id: hover }
  ToolTip.visible: hover.hovered && root.visible
  ToolTip.delay: 600
  ToolTip.text: kind === "Word" ? "Synced word by word" : kind === "Line" ? "Synced by line" : "Plain text"
}
