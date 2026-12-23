import QtQuick
import Rancha

// An on / off switch in the app's colors. It only reports the wish (toggled); the owner keeps the value, so a binding
// to a setting is never broken by a click.
Item {
  id: root
  property bool checked: false
  signal toggled(bool value)
  // Asks for the change and plays its sound (only when sounds are on in Settings).
  function flip() {
    SoundBridge.play(root.checked ? "toggle_off" : "toggle_on")
    root.toggled(!root.checked)
  }
  implicitWidth: 42
  implicitHeight: 24
  opacity: enabled ? 1 : 0.45
  activeFocusOnTab: enabled
  Keys.onSpacePressed: root.flip()

  Rectangle {
    anchors.fill: parent
    radius: height / 2
    color: root.checked ? ThemeBridge.tint
                        : Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, area.containsMouse ? 0.24 : 0.16)
    border.width: root.activeFocus ? 2 : 0
    border.color: Qt.lighter(ThemeBridge.tint, 1.3)
    Behavior on color { ColorAnimation { duration: ThemeBridge.fastMs } }
    Rectangle {
      width: parent.height - 6
      height: width
      radius: width / 2
      y: 3
      x: root.checked ? parent.width - width - 3 : 3
      color: root.checked ? ThemeBridge.tintInk : "white"
      Behavior on x { NumberAnimation { duration: ThemeBridge.medMs; easing.type: Easing.OutCubic } }
    }
  }
  MouseArea {
    id: area
    anchors.fill: parent
    hoverEnabled: true
    cursorShape: Qt.PointingHandCursor
    onClicked: root.flip()
  }
}
