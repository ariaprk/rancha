import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import Rancha

// The app's pop-up menu (right-click menus, Add, Tags, Sort), styled like the Electron app's ContextMenu:
// a rounded surface with a thin glass border and a deep shadow, 6 px padding, rows with a rounded accent
// highlight under the pointer, red rows for dangerous actions, a dimmed hint at the right ("Middle click")
// and a check mark for on/off rows. It grows out of the clicked corner and stays 8 px inside the window.
// Put RMenuItem and RMenuSeparator inside it. The width follows the widest row, at least 210 px.
Menu {
  onAboutToShow: { SoundBridge.play("open"); measure() }
  // the widest visible row sets the width, so a row with a hint ("Middle click") is not cut off
  property real widest: 0
  function measure() {
    let w = 0
    for (let i = 0; i < count; ++i) { const it = itemAt(i); if (it && it.visible) w = Math.max(w, it.implicitWidth) }
    widest = w
  }
  width: Math.min(460, Math.max(210, widest + leftPadding + rightPadding))
  onAboutToHide: SoundBridge.play("close")
  id: root
  padding: 6
  margins: 8
  transformOrigin: Popup.TopLeft

  delegate: RMenuItem {}

  background: Rectangle {
    implicitWidth: 210
    radius: ThemeBridge.radius
    color: ThemeBridge.surface
    border.width: ThemeBridge.borderWidth
    border.color: ThemeBridge.surfaceLook === "aero" ? Qt.rgba(1, 1, 1, 0.5) : ThemeBridge.glassBorder
    // box-shadow: 0 18px 44px rgba(0,0,0,.5)
    Rectangle {  // the aero look: a gloss over the top half of the menu (ThemeBridge.surfaceLook)
      anchors.left: parent.left
      anchors.right: parent.right
      anchors.top: parent.top
      height: parent.height * 0.5
      radius: parent.radius
      visible: ThemeBridge.surfaceLook === "aero"
      gradient: Gradient {
        GradientStop { position: 0.0; color: Qt.rgba(1, 1, 1, 0.18) }
        GradientStop { position: 1.0; color: "transparent" }
      }
    }
    layer.enabled: true
    layer.effect: MultiEffect {
      shadowEnabled: true
      shadowVerticalOffset: 18
      shadowBlur: 1.0
      blurMax: 44
      shadowColor: Qt.rgba(0, 0, 0, ThemeBridge.isDark ? 0.5 : 0.22)
    }
  }

  // menu-in: from 98 % size and transparent to its place, in the fast time of the theme
  enter: Transition {
    ParallelAnimation {
      NumberAnimation { property: "opacity"; from: 0; to: 1; duration: ThemeBridge.fastMs; easing.type: Easing.OutCubic }
      NumberAnimation { property: "scale"; from: 0.98; to: 1; duration: ThemeBridge.fastMs; easing.type: Easing.OutCubic }
    }
  }
  exit: Transition {
    NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Math.round(ThemeBridge.fastMs * 0.6) }
  }
}
