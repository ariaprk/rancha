import QtQuick
import Rancha

// The aero look for surfaces (dialogs, menus, panels): a soft gloss over the top half of the parent surface.
// It is drawn only when the theme's surfaceLook is "aero"; in the flat look it is invisible.
// Put it as the last child of a Rectangle background that has a radius.
Rectangle {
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
