import QtQuick
import Rancha

// The aero look for surfaces (dialogs, menus, panels): a soft gloss over the top half of the parent surface.
// The skin engine gives the look and the gloss strength (core/src/skin.cpp). It is drawn only when the surface look
// is "aero"; in the flat look it is invisible. Put it as the last child of a Rectangle background that has a radius.
Rectangle {
  // Reading ThemeBridge.surfaceLook keeps this binding up to date when the pack changes.
  readonly property var skin: { ThemeBridge.surfaceLook; return ThemeBridge.rendererStyle("surface", "") }
  anchors.left: parent.left
  anchors.right: parent.right
  anchors.top: parent.top
  height: parent.height * 0.5
  radius: parent.radius
  visible: skin.look === "aero"
  gradient: Gradient {
    GradientStop { position: 0.0; color: Qt.rgba(1, 1, 1, skin.sheen) }
    GradientStop { position: 1.0; color: "transparent" }
  }
}
