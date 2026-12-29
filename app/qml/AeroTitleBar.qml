import QtQuick
import Rancha

// The Windows 7 title bar (Aero look only): a blue glass strip across the top of the window with the app icon and
// "Rancha" on the left, empty glass to drag the window, and the caption buttons (minimize / maximize / close) flush
// in the top-right corner. The toolbar (TopBar) follows underneath, as in Windows 7 Explorer.
Rectangle {
  id: root
  property Item backdrop: null   // the window's AmbientBackground: blurred behind the glass by GlassBlur
  // The glass app icon ships with the aero theme pack (a picture asset, like its fonts). A pack without it keeps
  // the bundled Rancha icon, so the title bar still has an icon.
  readonly property string packIcon: {
    ThemeBridge.activePack
    ThemeBridge.activeVariant
    return ThemeBridge.packAssetUrl("icons/rancha-aero-256.png")
  }
  implicitHeight: 30
  color: "#bfdbf4"
  clip: true

  // the glass itself: a live blur of the background behind the bar with a pale blue tint.
  // Without a GPU for the blur GlassBlur falls back to its plain gradient.
  GlassBlur {
    anchors.fill: parent
    source: root.backdrop
    sourceRect: Qt.rect(0, 0, width, height)
    blurAmount: 0.7
    tintTop: Qt.rgba(0.86, 0.93, 0.99, 0.78)
    tintMid: Qt.rgba(0.72, 0.85, 0.96, 0.72)
    tintBottom: Qt.rgba(0.63, 0.79, 0.93, 0.80)
  }
  // Aero glass highlights: a sheen along the top and two light streaks
  Rectangle {
    anchors { left: parent.left; right: parent.right; top: parent.top }
    height: 10
    gradient: Gradient {
      GradientStop { position: 0.0; color: Qt.rgba(1, 1, 1, 0.50) }
      GradientStop { position: 1.0; color: Qt.rgba(1, 1, 1, 0.0) }
    }
  }
  Rectangle {
    anchors { left: parent.left; right: parent.right; top: parent.top }
    height: 1
    color: Qt.rgba(1, 1, 1, 0.85)
  }
  Rectangle {
    x: parent.width * 0.12; y: -40
    width: 180; height: 120
    rotation: 24
    color: Qt.rgba(1, 1, 1, 0.10)
  }
  Rectangle {
    x: parent.width * 0.72; y: -40
    width: 90; height: 120
    rotation: 24
    color: Qt.rgba(1, 1, 1, 0.07)
  }
  Rectangle {  // the bottom edge of the glass, with a light line above it
    anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
    height: 1
    color: "#7f9db9"
  }
  Rectangle {
    anchors { left: parent.left; right: parent.right; bottom: parent.bottom; bottomMargin: 1 }
    height: 1
    color: Qt.rgba(1, 1, 1, 0.35)
  }

  DragArea { anchors.fill: parent }

  Row {
    anchors.left: parent.left
    anchors.leftMargin: 8
    anchors.verticalCenter: parent.verticalCenter
    spacing: 6
    Image {
      anchors.verticalCenter: parent.verticalCenter
      width: 16
      height: 16
      source: root.packIcon !== "" ? root.packIcon : "../assets/icons/rancha-256.png"
      sourceSize: Qt.size(32, 32)
      smooth: true
    }
    Text {  // Windows 7 draws the caption in the glass with a soft white glow
      anchors.verticalCenter: parent.verticalCenter
      text: "Rancha"
      color: "#16365c"
      font.family: ThemeBridge.fontMedium
      font.pixelSize: 13
      font.weight: Font.Medium
      style: Text.Raised
      styleColor: Qt.rgba(1, 1, 1, 0.7)
    }
  }

  WindowControls {
    anchors.right: parent.right
    anchors.top: parent.top
    anchors.topMargin: 4
    captionStyle: true
  }
}
