import QtQuick
import QtQuick.Effects

// A frosted Aero glass surface: a live, blurred copy of `source` (the part in `sourceRect`) with a soft tint on top.
// MultiEffect does the blur on the GPU. Where the blur cannot run (the Qt Quick software backend), the same tint is
// drawn as a plain gradient, so the glass still reads as glass and nothing breaks.
Item {
  id: root
  property Item source: null
  property rect sourceRect: Qt.rect(0, 0, width, height)
  property real blurAmount: 0.7   // 0 (no blur) to 1 (strongest)
  property color tintTop: Qt.rgba(0.86, 0.93, 0.99, 0.80)
  property color tintMid: Qt.rgba(0.72, 0.85, 0.96, 0.72)
  property color tintBottom: Qt.rgba(0.63, 0.79, 0.93, 0.82)
  // With QT_QUICK_BACKEND=software (GraphicsInfo.Software) MultiEffect has no GPU to work on: then only the tint
  // gradient is drawn. There is no ShaderEffectSource in that case either, so no cost.
  readonly property bool blurAvailable: source !== null && GraphicsInfo.api !== GraphicsInfo.Software
  clip: true

  // fallback: no GPU blur, just the glass tint gradient
  Rectangle {
    anchors.fill: parent
    visible: !root.blurAvailable
    gradient: Gradient {
      GradientStop { position: 0.0; color: root.tintTop }
      GradientStop { position: 0.5; color: root.tintMid }
      GradientStop { position: 1.0; color: root.tintBottom }
    }
  }
  Loader {
    anchors.fill: parent
    active: root.blurAvailable
    visible: active
    sourceComponent: Item {
      ShaderEffectSource {
        id: shot
        anchors.fill: parent
        sourceItem: root.source
        sourceRect: root.sourceRect
        live: true
        hideSource: false
        recursive: false
        visible: false
      }
      MultiEffect {
        anchors.fill: parent
        source: shot
        blurEnabled: true
        blur: root.blurAmount
        blurMax: 32
        autoPaddingEnabled: false
      }
      // the tint over the blurred background, with the same top-to-bottom glass shading as the fallback
      Rectangle {
        anchors.fill: parent
        gradient: Gradient {
          GradientStop { position: 0.0; color: root.tintTop }
          GradientStop { position: 0.5; color: root.tintMid }
          GradientStop { position: 1.0; color: root.tintBottom }
        }
      }
    }
  }
}
