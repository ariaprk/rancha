import QtQuick
import QtQuick.Effects
import Rancha

// Lights up one group of bold line-art pixels of the Rancha illustration (the girl figure, the gamepad, the star book)
// in the accent color. A soft band sweeps across the area; the lines glow behind it and the front burns bright.
// The mask is a white-on-transparent PNG at the illustration's 1024x1024 coordinates, so it lines up exactly
// when this item fills the same box as RanchaIcon.
Item {
  id: root
  property string maskSource: ""
  property real sweep: 0
  property real tilt: -20
  property color color: ThemeBridge.accentB
  readonly property color hot: Qt.rgba(root.color.r + (1 - root.color.r) * 0.42,
                                      root.color.g + (1 - root.color.g) * 0.42,
                                      root.color.b + (1 - root.color.b) * 0.42, 1)
  visible: opacity > 0.004
  opacity: sweep > 0 ? Math.min(1, sweep * 8) : 0

  Image {
    id: lineMask
    anchors.fill: parent
    source: root.maskSource
    sourceSize: Qt.size(Math.max(64, Math.round(width * 2)), Math.max(64, Math.round(height * 2)))
    fillMode: Image.PreserveAspectFit
    smooth: true
    mipmap: true
    visible: false
  }

  // White alpha preview of what part of the lines is lit right now: everything behind the moving front
  // stays softly lit, while the front itself is a bright soft-edged band.
  Item {
    id: sweepMask
    anchors.fill: parent
    visible: false
    layer.enabled: true
    layer.smooth: true
    Item {
      id: sweepInner
      width: parent.width * 1.7
      height: parent.height * 1.7
      anchors.centerIn: parent
      rotation: root.tilt

      Rectangle {
        x: 0
        y: 0
        width: sweepInner.width * Math.max(0, Math.min(1, root.sweep))
        height: sweepInner.height
        color: Qt.rgba(1, 1, 1, 0.56)
      }
      Rectangle {
        y: 0
        width: sweepInner.width * 0.30
        height: sweepInner.height
        x: sweepInner.width * root.sweep - width * 0.5
        opacity: root.sweep > 0.001 && root.sweep < 0.999 ? 1 : 0
        gradient: Gradient {
          orientation: Gradient.Horizontal
          GradientStop { position: 0.0; color: Qt.rgba(1, 1, 1, 0) }
          GradientStop { position: 0.42; color: Qt.rgba(1, 1, 1, 0.92) }
          GradientStop { position: 0.58; color: Qt.rgba(1, 1, 1, 1) }
          GradientStop { position: 1.0; color: Qt.rgba(1, 1, 1, 0) }
        }
      }
    }
  }

  MultiEffect {
    anchors.fill: parent
    source: lineMask
    autoPaddingEnabled: false
    colorization: 1.0
    colorizationColor: root.hot
    brightness: 0.08
    shadowEnabled: true
    shadowColor: root.color
    shadowOpacity: 0.55
    shadowBlur: 0.32
    shadowHorizontalOffset: 0
    shadowVerticalOffset: 0
    maskEnabled: true
    maskSource: sweepMask
  }
}
