import QtQuick
import QtQuick.Shapes
import Rancha

// The soft light behind the whole window:
//  - an accent glow in the top left (the "ambient" setting) and a fainter one in the bottom right,
//  - the airy halos in both themes: the accent mixed with white in Light, laid over the deep blue ink in Dark,
//    in the top right and a fainter one in the bottom left,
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

  readonly property bool darkStyle: ThemeBridge.isDark && ThemeBridge.activePack === "rancha"
  readonly property color accent: darkStyle ? ThemeBridge.accentColor : ThemeBridge.tint
  readonly property bool dark: ThemeBridge.isDark
  function accentOnWhite(share) {   // color-mix(in srgb, accent share, #fff)
    return Qt.rgba(accent.r * share + (1 - share), accent.g * share + (1 - share), accent.b * share + (1 - share), 1)
  }
  function accentAlpha(alpha) {
    return Qt.rgba(accent.r, accent.g, accent.b, alpha)
  }

  // Dark restyle: the flat #101010 background carries one very soft glow of the user's accent in the top right.
  Glow {
    visible: root.darkStyle && ThemeBridge.ambientStrength > 0
    cx: root.width * 0.94; cy: root.height * 0.02; rx: 980; ry: 700
    inner: root.accentAlpha(ThemeBridge.ambientStrength)
    fade: 0.72
  }

  // the accent light of the "ambient" setting: top left strong, bottom right faint
  Glow {
    visible: !root.darkStyle && ThemeBridge.ambientStrength > 0
    cx: root.width * 0.08; cy: root.height * -0.10; rx: 980; ry: 660
    inner: root.accentAlpha(ThemeBridge.ambientStrength)
  }
  Glow {
    visible: !root.darkStyle && ThemeBridge.ambientStrength > 0
    cx: root.width; cy: root.height * 1.10; rx: 760; ry: 540
    inner: root.accentAlpha(root.dark ? 0.18 : 0.12)
  }

  // the gentle shade over the lower half (linear-gradient(180deg, transparent 55%, shade-bottom))
  Rectangle {
    visible: !root.darkStyle
    anchors.fill: parent
    gradient: Gradient {
      GradientStop { position: 0.0; color: Qt.rgba(ThemeBridge.shadeBottom.r, ThemeBridge.shadeBottom.g, ThemeBridge.shadeBottom.b, 0) }
      GradientStop { position: 0.55; color: Qt.rgba(ThemeBridge.shadeBottom.r, ThemeBridge.shadeBottom.g, ThemeBridge.shadeBottom.b, 0) }
      GradientStop { position: 1.0; color: ThemeBridge.shadeBottom }
    }
  }

  // the soft light around the middle
  Glow {
    visible: !root.darkStyle
    cx: root.width * 0.58; cy: root.height * 0.42; rx: 1180; ry: 800
    inner: ThemeBridge.lightCenter
    fade: 0.72
  }

  // the airy halos: accent mixed with white in Light, a low accent glow in Dark
  Glow {
    visible: !root.darkStyle && ThemeBridge.ambientStrength > 0
    cx: root.width * 0.92; cy: root.height * 0.04; rx: 820; ry: 620
    inner: root.dark ? root.accentAlpha(0.22) : root.accentOnWhite(0.26)
  }
  Glow {
    visible: !root.darkStyle && ThemeBridge.ambientStrength > 0
    cx: root.width * 0.04; cy: root.height; rx: 740; ry: 560
    inner: root.dark ? root.accentAlpha(0.14) : root.accentOnWhite(0.16)
  }
}
