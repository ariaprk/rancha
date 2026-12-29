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
  // The look of the button (see docs/THEME_STYLES.md). By default it is the theme's look (ThemeBridge.buttonLook);
  // a button can set its own. Behavior (press, keys, focus, tooltip, sound) is the same for every look.
  property string look: ThemeBridge.buttonLook
  // Which app sound a press plays (SoundBridge ids); "" plays none. It only plays when sounds are on in Settings.
  property string sound: danger ? "delete" : "tap"
  signal clicked
  readonly property bool hovered: area.containsMouse
  readonly property color ink: primary ? ThemeBridge.tintInk : danger ? "white" : ThemeBridge.text

  // The look's numbers come from the skin engine (core/src/skin.cpp, through ThemeBridge.rendererStyle). Reading
  // ThemeBridge.buttonLook keeps this binding up to date when the pack changes.
  readonly property var lookStyle: { ThemeBridge.buttonLook; return ThemeBridge.rendererStyle("button", look) }

  function press() {
    if (root.sound !== "")
      SoundBridge.play(root.sound)
    root.clicked()
  }

  implicitHeight: small ? ThemeBridge.controlSizes.buttonSmall : ThemeBridge.controlSizes.button
  implicitWidth: text === "" ? implicitHeight : content.implicitWidth + (small ? 20 : 28)
  radius: ThemeBridge.radiusSmall
  opacity: enabled ? 1 : 0.45
  activeFocusOnTab: enabled
  color: danger ? (hovered ? "#d94b4b" : "#c0392b")
         : primary ? (hovered ? Qt.lighter(ThemeBridge.tint, 1.12) : ThemeBridge.tint)
         : Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, hovered ? 0.13 : 0.07)
  border.width: activeFocus ? 2 : (primary || danger ? 0 : ThemeBridge.borderWidth)
  border.color: activeFocus ? Qt.lighter(ThemeBridge.tint, 1.3)
              : root.lookStyle.edge ? Qt.rgba(1, 1, 1, root.lookStyle.edgeAlpha) : ThemeBridge.border
  scale: area.pressed ? 0.97 : 1
  Behavior on color { ColorAnimation { duration: ThemeBridge.fastMs } }
  Behavior on scale { NumberAnimation { duration: ThemeBridge.fastMs } }

  // The Aero fill: a gradient over the button color. Its states are Normal, Hover (the lighter base color from the
  // binding above), Pressed (a darker gradient) and Disabled (the opacity above). Only the aero look shows it.
  Rectangle {
    visible: root.lookStyle.look === "aero"
    anchors.fill: parent
    anchors.margins: 1
    radius: root.radius
    gradient: Gradient {
      GradientStop { position: 0.0; color: area.pressed ? Qt.darker(root.color, 1.05) : Qt.lighter(root.color, 1.18) }
      GradientStop { position: 0.5; color: area.pressed ? Qt.darker(root.color, 1.12) : root.color }
      GradientStop { position: 1.0; color: area.pressed ? Qt.darker(root.color, 1.25) : Qt.darker(root.color, 1.06) }
    }
  }

  // The sheen of the look: a glossy top half over the fill. Drawn above the Aero fill, so the label and the mouse area sit above both.
  Rectangle {
    visible: root.lookStyle.sheen > 0
    anchors.left: parent.left
    anchors.right: parent.right
    anchors.top: parent.top
    anchors.margins: 1
    height: parent.height * 0.5
    radius: root.radius
    gradient: Gradient {
      GradientStop { position: 0.0; color: Qt.rgba(1, 1, 1, root.lookStyle.sheen) }
      GradientStop { position: 1.0; color: Qt.rgba(1, 1, 1, 0.0) }
    }
  }

  Keys.onSpacePressed: if (enabled) root.press()
  Keys.onReturnPressed: if (enabled) root.press()
  RToolTip { shown: root.tip !== "" && area.containsMouse; text: root.tip; delay: 600 }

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
      font.pixelSize: root.small ? ThemeBridge.typeScale.small : ThemeBridge.typeScale.body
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
