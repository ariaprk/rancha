import QtQuick
import QtQuick.Controls
import Rancha

// The app's tooltip, in place of Qt's default ToolTip attached property (which uses Qt's own plain box):
// a small rounded box in the theme colors and the app font, shown above its parent item (below it when
// there is no room above) and kept inside the window.
//   RToolTip { shown: area.containsMouse && tip !== ""; text: tip; delay: 600 }
Popup {
  id: root
  property string text: ""
  property bool shown: false      // the owner's condition: true while the pointer rests on it
  property int delay: 600
  property int maxWidth: 300

  padding: 7
  margins: 6
  // Long hints wrap at maxWidth: the text is as wide as its content up to that, then wraps and the box
  // grows downwards.
  implicitWidth: Math.min(maxWidth, label.implicitWidth) + leftPadding + rightPadding
  implicitHeight: label.implicitHeight + topPadding + bottomPadding
  closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent | Popup.CloseOnReleaseOutsideParent

  // Centred on the parent, clamped to the window; above the parent, or below when the parent is near
  // the top edge.
  x: {
    if (!parent) return 0
    const p = parent.mapToItem(null, 0, 0)
    const winW = parent.Window.width
    const want = p.x + (parent.width - width) / 2
    const maxX = Math.max(8, winW - width - 8)
    return Math.round(Math.min(maxX, Math.max(8, want)) - p.x)
  }
  y: {
    if (!parent) return 0
    const p = parent.mapToItem(null, 0, 0)
    const above = p.y - height - 8
    return above >= 4 ? -height - 8 : parent.height + 8
  }

  Timer {
    id: showTimer
    interval: root.delay
    onTriggered: if (root.shown && root.text !== "") root.open()
  }
  onShownChanged: {
    if (!shown || text === "") {
      showTimer.stop()
      if (opened) close()
    } else if (!opened) {
      showTimer.restart()
    }
  }

  contentItem: Text {
    id: label
    text: root.text
    color: ThemeBridge.text
    wrapMode: Text.Wrap
    font.family: ThemeBridge.fontMedium
    font.pixelSize: 12
    font.weight: Font.Medium
  }
  background: Rectangle {
    radius: ThemeBridge.radiusSmall
    color: ThemeBridge.surface2
    border.width: 1
    border.color: ThemeBridge.border
    Rectangle {  // the aero look: a gloss over the top half (ThemeBridge.buttonLook / surfaceLook)
      anchors.left: parent.left
      anchors.right: parent.right
      anchors.top: parent.top
      anchors.margins: 1
      height: parent.height * 0.5
      radius: ThemeBridge.radiusSmall
      visible: ThemeBridge.surfaceLook === "aero"
      gradient: Gradient {
        GradientStop { position: 0.0; color: Qt.rgba(1, 1, 1, 0.3) }
        GradientStop { position: 1.0; color: "transparent" }
      }
    }
  }
}
