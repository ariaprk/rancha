import QtQuick
import QtQuick.Effects
import Rancha

// A cover in Big Picture: the item's own picture, or the same calm gradient + initials + faint
// kind icon as the library cards. Used by the list rows and by the preview panel.
Item {
  id: root
  property string url: ""
  property string initials: ""
  property string kind: "collection"
  property color topColor: "#2c3040"
  property color bottomColor: "#171a22"
  property color glowColor: "#4b566f"
  property real radius: 16
  property real iconScale: 0.46

  readonly property string iconName: kind === "collection" ? "folder" : kind === "video" ? "film"
                                    : kind === "readable" ? "book" : kind === "audio" ? "note" : "play"

  Rectangle {
    anchors.fill: parent
    radius: root.radius
    antialiasing: true  // no clip: everything inside stays in the cover, and the picture is masked
    gradient: Gradient {
      GradientStop { position: 0.0; color: root.topColor }
      GradientStop { position: 1.0; color: root.bottomColor }
    }

    Rectangle {  // light from the upper left, as on the library cards
      anchors.fill: parent
      radius: root.radius
      gradient: Gradient {
        orientation: Gradient.Horizontal
        GradientStop { position: 0.0; color: Qt.rgba(root.glowColor.r, root.glowColor.g, root.glowColor.b, 0.30) }
        GradientStop { position: 0.7; color: "transparent" }
      }
    }

    Icon {
      anchors.centerIn: parent
      visible: image.status !== Image.Ready
      size: Math.min(parent.width, parent.height) * root.iconScale
      lineWidth: 1.5
      name: root.iconName
      color: Qt.rgba(1, 1, 1, 0.16)
    }

    Text {
      anchors.centerIn: parent
      visible: image.status !== Image.Ready
      text: root.initials
      color: Qt.rgba(1, 1, 1, 0.92)
      font.family: ThemeBridge.fontBold
      font.weight: Font.Bold
      font.pixelSize: Math.max(10, Math.min(30, parent.width * 0.17))
      font.letterSpacing: 1
    }

    Rectangle {  // the rounded mask of the cover picture (the card itself clips rectangularly)
      id: imageMask
      anchors.fill: parent
      radius: root.radius
      visible: false
      layer.enabled: true
      layer.smooth: true
    }

    Image {
      id: image
      anchors.fill: parent
      source: root.url
      visible: status === Image.Ready
      asynchronous: true
      fillMode: Image.PreserveAspectCrop
      smooth: true
      sourceSize.width: Math.max(1, Math.round(root.width * 2))
      sourceSize.height: Math.max(1, Math.round(root.height * 2))
      layer.enabled: visible
      layer.smooth: true  // the rows scale (focus): an unfiltered layer looked jagged
      // soft mask edge, as on the library cards: the hard cut made the rounded corners jagged
      layer.effect: MultiEffect { maskEnabled: true; maskSource: imageMask; maskThresholdMin: 0.5; maskSpreadAtMin: 1.0 }
    }
  }
}
