import QtQuick
import Rancha

// The Windows 7 Aero gloss: a white sheen over the top half of its parent, the way Aero buttons and panels are lit.
// Put it as the last child of the item it lights. It is drawn only when the card look is "aero".
// The look and the sheen strength come from the skin engine's card renderer (core/src/skin.cpp, through
// ThemeBridge.rendererStyle). An empty look name means the active pack's card look.
Rectangle {
  id: root
  readonly property var skin: { ThemeBridge.cardLook; return ThemeBridge.rendererStyle("card", "") }
  anchors.left: parent.left
  anchors.right: parent.right
  anchors.top: parent.top
  anchors.margins: 1
  height: parent.height * 0.5
  radius: Math.max(0, Math.min(parent.radius !== undefined ? parent.radius : 0, height))
  color: "transparent"
  visible: root.skin.look === "aero"
  gradient: Gradient {
    GradientStop { position: 0.0; color: Qt.rgba(1, 1, 1, root.skin.sheen) }
    GradientStop { position: 1.0; color: "transparent" }
  }
}
