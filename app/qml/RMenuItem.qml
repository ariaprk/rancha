import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Rancha

// One row of an RMenu (the Electron app's .menu-item): 8 x 12 px padding, 14.5 px medium text, a rounded
// accent highlight under the pointer or the keyboard, red text and highlight for "danger" rows, 40 % opacity
// when disabled, an optional check mark column ("showCheck" + "on", kept apart from MenuItem.checkable so a
// click never breaks a binding) and an optional dimmed hint at the right.
// With "separator: true" the row is drawn as the thin dividing line instead (for menus built from a list,
// where one delegate has to cover both kinds of rows).
MenuItem {
  id: control
  property bool separator: false
  property string hint: ""
  property bool danger: false
  property bool showCheck: false
  property bool on: false
  property string iconName: ""
  property string tone: ""   // "" | "remove" (orange) | "danger" (red) | "shortcut" (accent)
  // Every chosen row clicks like a button; a "danger" row sounds like a delete. "" = silent.
  property string sound: danger ? "delete" : "tap"
  onTriggered: if (control.sound !== "") SoundBridge.play(control.sound)

  readonly property color dangerColor: tone === "shortcut" ? ThemeBridge.tint : tone === "remove" || tone === "orange" ? "#ffa64d" : "#ff7b7b"
  readonly property bool isDangerTone: tone !== "" || danger

  leftPadding: separator ? 6 : 12
  rightPadding: separator ? 6 : 12
  topPadding: separator ? 5 : 8
  bottomPadding: separator ? 5 : 8
  spacing: 10
  enabled: !separator
  implicitWidth: leftPadding + rightPadding + (separator ? 0 : contentItem.implicitWidth)
  implicitHeight: topPadding + bottomPadding + (separator ? 1 : contentItem.implicitHeight)
  opacity: enabled || separator ? 1 : 0.4

  Rectangle {  // the dividing line of a separator row
    visible: control.separator
    x: control.leftPadding
    y: control.topPadding
    width: control.width - control.leftPadding - control.rightPadding
    height: 1
    color: ThemeBridge.border
  }

  contentItem: RowLayout {
    visible: !control.separator
    spacing: control.spacing
    Item {  // the check mark column
      visible: control.showCheck
      Layout.preferredWidth: 14
      Layout.preferredHeight: 14
      Icon {
        anchors.centerIn: parent
        visible: control.on
        name: "check"
        size: 14
        lineWidth: 2.2
        color: ThemeBridge.tint
      }
    }
    Icon {
      visible: control.iconName !== ""
      name: control.iconName
      size: 16
      color: control.isDangerTone ? control.dangerColor : ThemeBridge.text
      Layout.preferredWidth: 16
      Layout.preferredHeight: 16
    }
    Text {
      Layout.fillWidth: true
      text: control.text
      color: control.isDangerTone ? control.dangerColor : ThemeBridge.text
      font.pixelSize: 15
      font.weight: Font.Medium
      elide: Text.ElideRight
    }
    Text {
      visible: control.hint !== ""
      Layout.leftMargin: 14
      text: control.hint
      color: ThemeBridge.textDim
      font.pixelSize: 13
    }
  }

  background: Rectangle {
    radius: 7
    color: !control.highlighted || !control.enabled || control.separator ? "transparent"
           : control.tone === "remove" || control.tone === "orange" ? Qt.rgba(1, 0.62, 0.22, 0.20)
           : control.isDangerTone ? Qt.rgba(1, 0.36, 0.36, 0.22)
           : Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.24)
    Rectangle {  // the aero look: a gloss over the top half of a lit row (ThemeBridge.buttonLook)
      anchors.left: parent.left
      anchors.right: parent.right
      anchors.top: parent.top
      height: parent.height * 0.5
      radius: parent.radius
      visible: ThemeBridge.buttonLook === "aero" && control.highlighted && control.enabled && !control.separator
      gradient: Gradient {
        GradientStop { position: 0.0; color: Qt.rgba(1, 1, 1, 0.35) }
        GradientStop { position: 1.0; color: "transparent" }
      }
    }
    Behavior on color { ColorAnimation { duration: ThemeBridge.fastMs } }
  }
}
