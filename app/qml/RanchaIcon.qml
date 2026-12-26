import QtQuick
import Rancha

// The detailed Rancha illustration (transparent background, no tile) painted in the app's accent gradient.
// The native provider keeps the artwork's ink lines and soft fills, swapping only the blue drawing for the
// accent's two stops. Used in the startup splash, the About tab and the update dialog. Tray, taskbar and
// shortcut icons keep the fixed blue full-face girl from rancha-small.png / rancha-256.png.
Item {
  id: root
  property real size: 64
  property color from: ThemeBridge.accentFrom
  property color to: ThemeBridge.accentTo
  readonly property string fromHex: String(root.from).replace("#", "").slice(0, 6)
  readonly property string toHex: String(root.to).replace("#", "").slice(0, 6)
  implicitWidth: size
  implicitHeight: size
  width: size
  height: size

  Image {
    anchors.fill: parent
    source: "image://rancha-icon/" + root.fromHex + "/" + root.toHex
    sourceSize: Qt.size(Math.max(64, Math.round(root.width * 2)), Math.max(64, Math.round(root.height * 2)))
    fillMode: Image.PreserveAspectFit
    smooth: true
    mipmap: true
  }
}
