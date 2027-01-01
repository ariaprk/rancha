import QtQuick
import Rancha

// An emulator's own logo (app/assets/emulators/<preset>.png) on a small dark chip, so the light logos stay
// readable in both themes. A profile without a bundled logo ("Other emulator") shows the icon of its program
// (image://rancha-exeicon/...) and, when the program has no icon, its initials on a chip colored from its name.
Rectangle {
  id: logo
  property string preset: ""
  property string name: ""
  property string exe: ""    // the program path of the profile; its icon is used when there is no bundled logo
  property int size: 40
  readonly property var known: ["retroarch", "dolphin", "pcsx2", "duckstation", "ppsspp", "rpcs3", "cemu",
    "ryujinx", "melonds", "mgba", "azahar", "xemu", "flycast", "vita3k"]
  readonly property bool hasLogo: logo.known.indexOf(logo.preset) >= 0
  readonly property string imageSource: hasLogo ? "../assets/emulators/" + preset + ".png"
                                                : (exe !== "" ? "image://rancha-exeicon/" + encodeURIComponent(exe) : "")
  readonly property int hue: {
    const text = name !== "" ? name : (preset !== "" ? preset : "?")
    let h = 0
    for (let i = 0; i < text.length; ++i) h = (h * 31 + text.charCodeAt(i)) % 360
    return h
  }
  readonly property string initials: {
    const words = (logo.name || "").replace(/\(.*\)/, "").split(/[\s\/-]+/).filter(w => w !== "")
    if (words.length === 0) return "?"
    return (words.length > 1 ? words.slice(0, 3).map(w => w[0]).join("") : words[0].slice(0, 2)).toUpperCase()
  }
  implicitWidth: size
  implicitHeight: size
  radius: Math.max(6, Math.round(size * 0.24))
  color: hasLogo || mark.visible ? "#1d1e24" : Qt.hsla(hue / 360, 0.42, 0.30, 1)
  border.width: 1
  border.color: Qt.rgba(1, 1, 1, 0.09)
  clip: true

  Image {
    id: mark
    anchors.fill: parent
    anchors.margins: logo.hasLogo ? Math.max(2, Math.round(logo.size * 0.05)) : Math.max(3, Math.round(logo.size * 0.10))
    source: logo.imageSource
    sourceSize.width: Math.max(64, logo.size * 3)
    sourceSize.height: Math.max(64, logo.size * 3)
    fillMode: Image.PreserveAspectFit
    smooth: true
    mipmap: true
    visible: source !== "" && status === Image.Ready
  }
  Text {
    anchors.centerIn: parent
    visible: !mark.visible
    text: logo.initials
    color: "#ffffff"
    font.family: ThemeBridge.fontBold
    font.weight: Font.Bold
    font.pixelSize: Math.max(9, Math.round(logo.size * 0.34))
  }
}
