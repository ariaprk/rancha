import QtQuick
import Rancha

// An emulator's own logo (app/assets/emulators/<preset>.png) on a small dark chip, so the light logos stay
// readable in both themes. Emulators without a bundled logo (custom profiles) fall back to their initials.
Rectangle {
  id: logo
  property string preset: ""
  property string name: ""
  property int size: 40
  readonly property var known: ["retroarch", "dolphin", "pcsx2", "duckstation", "ppsspp", "rpcs3", "cemu",
    "ryujinx", "melonds", "mgba", "azahar", "xemu", "flycast", "vita3k"]
  readonly property bool hasLogo: logo.known.indexOf(logo.preset) >= 0
  readonly property string initials: {
    const words = (logo.name || "").replace(/\(.*\)/, "").split(/[\s\/-]+/).filter(w => w !== "")
    if (words.length === 0) return "?"
    return (words.length > 1 ? words.slice(0, 3).map(w => w[0]).join("") : words[0].slice(0, 2)).toUpperCase()
  }
  implicitWidth: size
  implicitHeight: size
  radius: Math.max(6, Math.round(size * 0.24))
  color: "#1d1e24"
  border.width: 1
  border.color: Qt.rgba(1, 1, 1, 0.09)
  clip: true

  Image {
    id: mark
    anchors.fill: parent
    anchors.margins: logo.hasLogo ? Math.max(2, Math.round(logo.size * 0.05)) : 0
    source: logo.hasLogo ? "../assets/emulators/" + logo.preset + ".png" : ""
    sourceSize.width: Math.max(64, logo.size * 3)
    sourceSize.height: Math.max(64, logo.size * 3)
    fillMode: Image.PreserveAspectFit
    smooth: true
    mipmap: true
    visible: logo.hasLogo && mark.status === Image.Ready
  }
  Text {
    anchors.centerIn: parent
    visible: !logo.hasLogo || mark.status !== Image.Ready
    text: logo.initials
    color: "#ffffff"
    font.family: ThemeBridge.fontBold
    font.weight: Font.Bold
    font.pixelSize: Math.max(9, Math.round(logo.size * 0.34))
  }
}
