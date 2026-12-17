import QtQuick
import QtQuick.Shapes
import Rancha

// The soft light behind the whole window, ported from the Electron CSS (.ambient and .app::before in styles.css):
//  - an accent glow in the top left and a fainter one in the bottom right (the "ambient" setting),
//  - airy theme only: a glow of the accent mixed with white in the top right and one in the bottom left,
//  - a soft light around the middle, and a gentle shade over the lower half.
// Each glow is an ellipse (radii in pixels, like CSS radial-gradient(Rx Ry at X Y)): full color in the middle,
// fully clear at 70% of the radius.
Item {
  id: root
  anchors.fill: parent

  component Glow: Item {
    id: glow
    property real cx          // centre, in pixels from the left of the window
    property real cy          // centre, in pixels from the top
    property real rx
    property real ry
    property color inner
    property real fade: 0.7   // where the color has become clear (share of the radius)
    x: cx - rx
    y: cy - ry
    width: 2 * rx
    height: 2 * ry
    Shape {
      // a circle of radius rx, squashed to the ellipse by yScale
      width: 2 * glow.rx
      height: 2 * glow.rx
      anchors.centerIn: parent
      transform: Scale { origin.x: glow.rx; origin.y: glow.rx; yScale: glow.ry / glow.rx }
      ShapePath {
        strokeColor: "transparent"
        fillGradient: RadialGradient {
          centerX: glow.rx
          centerY: glow.rx
          centerRadius: glow.rx
          focalX: glow.rx
          focalY: glow.rx
          GradientStop { position: 0.0; color: glow.inner }
          GradientStop { position: glow.fade; color: Qt.rgba(glow.inner.r, glow.inner.g, glow.inner.b, 0) }
          GradientStop { position: 1.0; color: Qt.rgba(glow.inner.r, glow.inner.g, glow.inner.b, 0) }
        }
        startX: 0; startY: 0
        PathLine { x: 2 * glow.rx; y: 0 }
        PathLine { x: 2 * glow.rx; y: 2 * glow.rx }
        PathLine { x: 0; y: 2 * glow.rx }
        PathLine { x: 0; y: 0 }
      }
    }
  }

  readonly property color accent: ThemeBridge.accentColor
  readonly property bool airy: ThemeBridge.mode === "airy"
  function accentOnWhite(share) {   // color-mix(in srgb, accent share, #fff)
    return Qt.rgba(accent.r * share + (1 - share), accent.g * share + (1 - share), accent.b * share + (1 - share), 1)
  }

  // the accent light of the "ambient" setting: top left strong, bottom right faint
  Glow {
    visible: ThemeBridge.ambientStrength > 0
    cx: root.width * 0.08; cy: root.height * -0.10; rx: 900; ry: 600
    inner: Qt.rgba(root.accent.r, root.accent.g, root.accent.b, ThemeBridge.ambientStrength)
  }
  Glow {
    visible: ThemeBridge.ambientStrength > 0
    cx: root.width; cy: root.height * 1.10; rx: 700; ry: 500
    inner: Qt.rgba(root.accent.r, root.accent.g, root.accent.b, 0.12)
  }

  // the gentle shade over the lower half (linear-gradient(180deg, transparent 55%, shade-bottom))
  Rectangle {
    anchors.fill: parent
    gradient: Gradient {
      GradientStop { position: 0.0; color: Qt.rgba(ThemeBridge.shadeBottom.r, ThemeBridge.shadeBottom.g, ThemeBridge.shadeBottom.b, 0) }
      GradientStop { position: 0.55; color: Qt.rgba(ThemeBridge.shadeBottom.r, ThemeBridge.shadeBottom.g, ThemeBridge.shadeBottom.b, 0) }
      GradientStop { position: 1.0; color: ThemeBridge.shadeBottom }
    }
  }

  // the soft light around the middle
  Glow {
    cx: root.width * 0.58; cy: root.height * (root.airy ? 0.40 : 0.44); rx: 1150; ry: 780
    inner: ThemeBridge.lightCenter
    fade: 0.72
  }

  // airy: the accent mixed with white, top right and bottom left
  Glow {
    visible: root.airy
    cx: root.width * 0.92; cy: root.height * 0.04; rx: 760; ry: 560
    inner: root.accentOnWhite(0.22)
  }
  Glow {
    visible: root.airy
    cx: root.width * 0.04; cy: root.height; rx: 700; ry: 520
    inner: root.accentOnWhite(0.14)
  }
}
