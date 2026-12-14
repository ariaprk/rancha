import QtQuick
import QtQuick.Controls
import Rancha

// The app's own button (instead of the plain Basic-style one): quiet by default, filled with the accent color when
// primary, red when danger. An optional line icon (Icon.qml) goes before the text; an icon alone makes a square button.
Rectangle {
  id: root
  property string text
  property string icon: ""
  property string tip: ""
  property bool primary: false
  property bool danger: false
  property bool small: false
  // Which app sound a press plays (SoundBridge ids); "" plays none. It only plays when sounds are on in Settings.
  property string sound: danger ? "delete" : "tap"
  signal clicked
  readonly property bool hovered: area.containsMouse
  readonly property color ink: primary || danger ? "white" : ThemeBridge.text

  function press() {
    if (root.sound !== "")
      SoundBridge.play(root.sound)
    root.clicked()
  }

  implicitHeight: small ? 28 : 34
  implicitWidth: text === "" ? implicitHeight : content.implicitWidth + (small ? 20 : 28)
  radius: ThemeBridge.radiusSmall
  opacity: enabled ? 1 : 0.45
  activeFocusOnTab: enabled
  color: danger ? (hovered ? "#d94b4b" : "#c0392b")
         : primary ? (hovered ? Qt.lighter(ThemeBridge.accentColor, 1.12) : ThemeBridge.accentColor)
         : Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, hovered ? 0.13 : 0.07)
  border.width: activeFocus ? 2 : (primary || danger ? 0 : 1)
  border.color: activeFocus ? Qt.lighter(ThemeBridge.accentColor, 1.3) : ThemeBridge.border
  scale: area.pressed ? 0.97 : 1
  Behavior on color { ColorAnimation { duration: ThemeBridge.fastMs } }
  Behavior on scale { NumberAnimation { duration: ThemeBridge.fastMs } }

  Keys.onSpacePressed: if (enabled) root.press()
  Keys.onReturnPressed: if (enabled) root.press()
  ToolTip.visible: root.tip !== "" && area.containsMouse
  ToolTip.text: root.tip
  ToolTip.delay: 600

  Row {
    id: content
    anchors.centerIn: parent
    spacing: 7
    Icon {
      visible: root.icon !== ""
      anchors.verticalCenter: parent.verticalCenter
      name: root.icon
      size: root.small ? 14 : 16
      color: root.ink
    }
    Text {
      visible: root.text !== ""
      anchors.verticalCenter: parent.verticalCenter
      text: root.text
      color: root.ink
      font.pixelSize: root.small ? 12 : 13
      font.weight: root.primary || root.danger ? Font.DemiBold : Font.Normal
    }
  }
  MouseArea {
    id: area
    anchors.fill: parent
    hoverEnabled: true
    cursorShape: Qt.PointingHandCursor
    onClicked: root.press()
  }
}
