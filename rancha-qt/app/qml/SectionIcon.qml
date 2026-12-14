import QtQuick
import QtQuick.Effects
import Rancha

// The designed section icons (PNG shapes, as in the Electron app) painted in one color (or a two-color gradient).
// The PNG is used only as a MASK (like CSS -webkit-mask in the Electron app): its alpha cuts the shape out of a
// filled rectangle. So black and white PNGs both come out in the wanted color (colorization kept black shapes black).
//
// Sharpness: the mask and the fill are drawn into textures several times larger than the icon (`quality`), with
// smooth sampling and mipmaps. At the plain item size the mask texture was as small as the icon, so a large or
// zoomed icon (Big Picture scales the focused category up) showed jagged, blocky edges.
Item {
  id: root
  property string source
  property color tint: "white"
  property color tint2: tint   // the gradient's second color; the same as tint = one flat color
  property real size: 28
  property real quality: 4     // texture pixels per icon pixel (covers high-DPI screens and the Big Picture zoom)
  readonly property int texturePx: Math.max(16, Math.ceil(Math.max(width, height) * quality))
  width: size
  height: size
  Image {
    id: img
    anchors.fill: parent
    source: root.source
    sourceSize: Qt.size(root.texturePx, root.texturePx)
    smooth: true
    mipmap: true
    visible: false
    layer.enabled: true
    layer.textureSize: Qt.size(root.texturePx, root.texturePx)
    layer.smooth: true
    layer.mipmap: true
  }
  Rectangle {
    id: fill
    anchors.fill: parent
    visible: false
    layer.enabled: true
    layer.textureSize: Qt.size(root.texturePx, root.texturePx)
    layer.smooth: true
    gradient: Gradient {
      orientation: Gradient.Horizontal
      GradientStop { position: 0.0; color: root.tint }
      GradientStop { position: 1.0; color: root.tint2 }
    }
  }
  MultiEffect {
    anchors.fill: parent
    source: fill
    maskEnabled: true
    maskSource: img
    // Qt's documented soft-mask setting. With threshold 0 the spread reaches below alpha 0, so the whole square
    // passed and the icons showed as filled squares.
    maskThresholdMin: 0.5
    maskSpreadAtMin: 1.0
  }
}
