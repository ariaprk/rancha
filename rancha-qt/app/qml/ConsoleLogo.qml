pragma ComponentBehavior: Bound
import QtQuick

// A console's mark for its tile in Settings > Emulators. Drawn by Rancha (no logo file is copied from anywhere): the
// letters and colors people know the console by, on its own colored chip, so it reads the same in light and dark
// themes and is recognized from a distance. A console without its own look gets its initials.
Rectangle {
  id: logo
  property string consoleId: ""
  property string name: ""
  readonly property var look: logo.looks[logo.consoleId] || logo.fallback()
  // The consoles that have their real logo bundled (app/assets/consoles/<id>.svg); the rest keep the drawn mark.
  readonly property var svgIds: ["32x", "3do", "amiga", "amstradcpc", "arcade", "atari2600", "atari5200", "atari7800",
    "atari800", "atarist", "c64", "coleco", "dreamcast", "gamecube", "gamegear", "gb", "gba", "gbc", "genesis",
    "intellivision", "jaguar", "lynx", "n64", "nds", "neogeocd", "nes", "ngp", "odyssey2", "pce", "pcecd", "pcfx",
    "ps2", "psp", "psx", "saturn", "segacd", "sg1000", "sms", "snes", "vectrex", "virtualboy", "wii", "wonderswan",
    "x68000", "zxspectrum"]
  readonly property bool hasSvg: logo.svgIds.indexOf(logo.consoleId) >= 0 && svgImage.status === Image.Ready
  implicitWidth: 140
  implicitHeight: 60
  radius: 8
  // Most bundled logos are made for a dark backdrop (several are white or light grey), so they sit on a dark chip;
  // the few drawn in dark grey or black sit on a light one instead.
  readonly property var lightSvgIds: ["ngp", "intellivision", "vectrex", "atarist", "zxspectrum", "neogeocd", "atari800", "ps2", "x68000"]
  color: logo.hasSvg ? (logo.lightSvgIds.indexOf(logo.consoleId) >= 0 ? "#f1f1f4" : "#1c1d22") : logo.look.bg
  border.width: logo.hasSvg ? 0 : logo.look.edge ? 1 : 0
  border.color: Qt.rgba(0, 0, 0, 0.14)
  clip: true

  function fallback() {
    const words = logo.name.replace(/\(.*\)/, "").split(/[\s\/-]+/).filter(w => w !== "")
    const letters = words.length > 1 ? words.slice(0, 3).map(w => w[0]).join("") : (words[0] || "?").slice(0, 3)
    return { bg: "#3a3f4b", segs: [[letters.toUpperCase(), "#ffffff"]], size: 24 }
  }
  function escaped(text) { return text.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;") }
  function styled(segs) {
    return (segs || []).map(s => "<font color=\"" + s[1] + "\">" + logo.escaped(s[0]) + "</font>").join("")
  }

  // bg: the chip; segs: [text, color] parts of the word mark; sub: a small line under it; dots: colored dots under
  // it; joycons: the two-part Switch mark; edge: a thin border for light chips.
  readonly property var looks: ({
    nes: { bg: "#e4e4e4", segs: [["NES", "#d0101b"]], size: 30, spacing: 3, edge: true },
    snes: { bg: "#d9d9e3", segs: [["SUPER NES", "#4a4a63"]], size: 18, dots: ["#d62d20", "#f2c12e", "#2fa84f", "#2a5bd7"], edge: true },
    n64: { bg: "#ffffff", segs: [["N", "#1f5fd1"], ["6", "#e3262b"], ["4", "#2ea44f"]], size: 32, italic: true, edge: true },
    gamecube: { bg: "#5b4aa8", segs: [["GAMECUBE", "#ffffff"]], size: 18, spacing: 1 },
    wii: { bg: "#ffffff", segs: [["Wii", "#8a8d93"]], size: 32, weight: Font.Bold, edge: true },
    wiiu: { bg: "#ffffff", segs: [["Wii", "#8a8d93"], [" U", "#009ac7"]], size: 30, weight: Font.Bold, edge: true },
    "switch": { bg: "#e60012", joycons: true, sub: "SWITCH", subColor: "#ffffff" },
    gb: { bg: "#c5cba5", segs: [["GAME BOY", "#2f3a8a"]], size: 20, italic: true },
    gbc: { bg: "#ffffff", segs: [["GAME BOY ", "#2f3a8a"], ["C", "#e3262b"], ["O", "#f2a900"], ["L", "#2ea44f"],
                                  ["O", "#1f5fd1"], ["R", "#7b3fa0"]], size: 16, italic: true, edge: true },
    gba: { bg: "#4b3a9c", segs: [["GAME BOY", "#ffffff"]], size: 18, italic: true, sub: "ADVANCE", subColor: "#c9c1ff" },
    nds: { bg: "#f2f2f2", segs: [["DS", "#3a3a3a"]], size: 32, italic: true, sub: "NINTENDO", subColor: "#7a7a7a", edge: true },
    "3ds": { bg: "#ffffff", segs: [["3DS", "#ce181e"]], size: 32, edge: true },
    virtualboy: { bg: "#111111", segs: [["VIRTUAL BOY", "#e0001b"]], size: 16, italic: true },
    pokemini: { bg: "#2a62b8", segs: [["Pokémon", "#ffcb05"]], size: 20, sub: "mini", subColor: "#ffffff" },
    psx: { bg: "#ffffff", segs: [["P", "#e60012"], ["S", "#f5b800"]], size: 32, italic: true, sub: "PlayStation", subColor: "#333333", edge: true },
    ps2: { bg: "#0d1530", segs: [["PS2", "#5b8cff"]], size: 32, spacing: 1 },
    ps3: { bg: "#000000", segs: [["PS3", "#ffffff"]], size: 32, weight: Font.Light, spacing: 3 },
    ps4: { bg: "#003087", segs: [["PS4", "#ffffff"]], size: 32, weight: Font.Light, spacing: 3 },
    psp: { bg: "#000000", segs: [["PSP", "#ffffff"]], size: 32, weight: Font.Bold, spacing: 4 },
    psvita: { bg: "#0a3d91", segs: [["PS ", "#ffffff"], ["Vita", "#7fb3ff"]], size: 26, weight: Font.Bold },
    vita: { bg: "#0a3d91", segs: [["PS ", "#ffffff"], ["Vita", "#7fb3ff"]], size: 26, weight: Font.Bold },
    sg1000: { bg: "#1736a8", segs: [["SG-1000", "#ffffff"]], size: 22, sub: "SEGA", subColor: "#9fb4ff" },
    sms: { bg: "#111111", segs: [["MASTER SYSTEM", "#e3262b"]], size: 15, sub: "SEGA", subColor: "#4f7cff" },
    genesis: { bg: "#111111", segs: [["GENESIS", "#ff4a1c"]], size: 20, spacing: 2, sub: "SEGA", subColor: "#4f7cff" },
    gamegear: { bg: "#1b1b1b", segs: [["GAME GEAR", "#ffffff"]], size: 18, italic: true, sub: "SEGA", subColor: "#4f7cff" },
    segacd: { bg: "#111111", segs: [["SEGA ", "#4f7cff"], ["CD", "#ffffff"]], size: 26 },
    "32x": { bg: "#111111", segs: [["32X", "#e3262b"]], size: 32, sub: "SEGA", subColor: "#4f7cff" },
    saturn: { bg: "#1b1f5e", segs: [["SATURN", "#ffffff"]], size: 22, spacing: 3, sub: "SEGA", subColor: "#7fa2ff" },
    dreamcast: { bg: "#ffffff", segs: [["Dreamcast", "#f26b1d"]], size: 22, sub: "SEGA", subColor: "#1736a8", edge: true },
    pce: { bg: "#ffffff", segs: [["PC ", "#e3262b"], ["Engine", "#333333"]], size: 22, sub: "TurboGrafx-16", subColor: "#7a7a7a", edge: true },
    pcecd: { bg: "#ffffff", segs: [["PC ", "#e3262b"], ["Engine", "#333333"]], size: 22, sub: "CD-ROM²", subColor: "#7a7a7a", edge: true },
    pcfx: { bg: "#111111", segs: [["PC-FX", "#ffffff"]], size: 28, sub: "NEC", subColor: "#7fa2ff" },
    neogeocd: { bg: "#ffffff", segs: [["NEO", "#1f5fd1"], ["·", "#e3262b"], ["GEO", "#1f5fd1"]], size: 24, sub: "CD", subColor: "#e3262b", edge: true },
    ngp: { bg: "#1f5fd1", segs: [["NEOGEO", "#ffffff"]], size: 20, sub: "POCKET", subColor: "#ffd34d" },
    atari2600: { bg: "#111111", segs: [["ATARI", "#e4202e"]], size: 22, spacing: 4, sub: "2600", subColor: "#ffffff" },
    atari5200: { bg: "#111111", segs: [["ATARI", "#e4202e"]], size: 22, spacing: 4, sub: "5200", subColor: "#ffffff" },
    atari7800: { bg: "#111111", segs: [["ATARI", "#e4202e"]], size: 22, spacing: 4, sub: "7800", subColor: "#ffffff" },
    atari800: { bg: "#111111", segs: [["ATARI", "#e4202e"]], size: 22, spacing: 4, sub: "800 XL", subColor: "#ffffff" },
    atarist: { bg: "#111111", segs: [["ATARI", "#e4202e"]], size: 22, spacing: 4, sub: "ST", subColor: "#ffffff" },
    lynx: { bg: "#111111", segs: [["LYNX", "#ff8a00"]], size: 26, spacing: 3, sub: "ATARI", subColor: "#e4202e" },
    jaguar: { bg: "#111111", segs: [["JAGUAR", "#e4202e"]], size: 22, spacing: 2, sub: "ATARI", subColor: "#ffffff" },
    arcade: { bg: "#120a2a", segs: [["ARCADE", "#ff3cac"]], size: 22, spacing: 3, sub: "FinalBurn Neo", subColor: "#55e6ff" },
    naomi: { bg: "#ffffff", segs: [["NAOMI", "#1736a8"]], size: 24, spacing: 2, sub: "SEGA", subColor: "#1736a8", edge: true },
    wonderswan: { bg: "#ffffff", segs: [["WonderSwan", "#2b2b2b"]], size: 18, italic: true, weight: Font.Bold, sub: "BANDAI", subColor: "#e3262b", edge: true },
    xbox: { bg: "#107c10", segs: [["XBOX", "#ffffff"]], size: 26, spacing: 3 },
    "3do": { bg: "#111111", segs: [["3", "#e3262b"], ["D", "#f2c12e"], ["O", "#1f5fd1"]], size: 32 },
    cdi: { bg: "#0b2a6b", segs: [["CD-i", "#ffffff"]], size: 30, italic: true, sub: "PHILIPS", subColor: "#9fb4ff" },
    odyssey2: { bg: "#111111", segs: [["ODYSSEY²", "#f2a900"]], size: 20, spacing: 1, sub: "VIDEOPAC", subColor: "#ffffff" },
    coleco: { bg: "#1b1b1b", segs: [["Coleco", "#e3262b"], ["Vision", "#1f5fd1"]], size: 20, weight: Font.Bold },
    intellivision: { bg: "#3b2a1a", segs: [["INTELLIVISION", "#e8c27a"]], size: 15, spacing: 1, sub: "MATTEL", subColor: "#e3262b" },
    vectrex: { bg: "#000000", segs: [["VECTREX", "#ffffff"]], size: 22, weight: Font.Light, spacing: 4 },
    msx: { bg: "#ffffff", segs: [["MSX", "#1f2a8a"]], size: 32, italic: true, edge: true },
    zxspectrum: { bg: "#111111", segs: [["ZX ", "#ffffff"], ["Spectrum", "#ffffff"]], size: 20, sub: "▬▬▬▬", subColor: "#e3262b", dots: ["#e3262b", "#f2c12e", "#2ea44f", "#1fa0d8"] },
    amstradcpc: { bg: "#111111", segs: [["AMSTRAD", "#ffffff"]], size: 20, spacing: 2, sub: "CPC", subColor: "#e3262b", dots: ["#e3262b", "#2ea44f", "#1f5fd1"] },
    c64: { bg: "#d8cfb8", segs: [["C=", "#1f5fd1"], ["64", "#e3262b"]], size: 30, edge: true, sub: "COMMODORE", subColor: "#3a3a3a" },
    amiga: { bg: "#ffffff", segs: [["AMIGA", "#1f5fd1"]], size: 26, italic: true, dots: ["#e3262b", "#f2a900", "#2ea44f", "#1f5fd1"], edge: true },
    x68000: { bg: "#2b2b2b", segs: [["X68000", "#ffffff"]], size: 24, spacing: 1, sub: "SHARP", subColor: "#e3262b" }
  })

  Image {
    id: svgImage
    anchors.fill: parent
    anchors.margins: 7
    source: logo.svgIds.indexOf(logo.consoleId) >= 0 ? "../assets/consoles/" + logo.consoleId + ".svg" : ""
    sourceSize.width: width * 2
    sourceSize.height: height * 2
    fillMode: Image.PreserveAspectFit
    smooth: true
    mipmap: true
    visible: logo.hasSvg
  }

  Column {
    visible: !logo.hasSvg
    anchors.centerIn: parent
    width: parent.width - 12
    spacing: 2

    // The Switch: its two Joy-Cons, the left one an outline with a stick, the right one solid with a button.
    Row {
      visible: logo.look.joycons === true
      anchors.horizontalCenter: parent.horizontalCenter
      spacing: 3
      Rectangle {
        width: 14; height: 24; radius: 6
        color: "transparent"; border.color: "#ffffff"; border.width: 2.5
        Rectangle { x: 4; y: 5; width: 5; height: 5; radius: 2.5; color: "#ffffff" }
      }
      Rectangle {
        width: 14; height: 24; radius: 6
        color: "#ffffff"
        Rectangle { x: 5; y: 14; width: 5; height: 5; radius: 2.5; color: "#e60012" }
      }
    }
    Text {
      visible: (logo.look.segs || []).length > 0
      width: parent.width
      horizontalAlignment: Text.AlignHCenter
      textFormat: Text.StyledText
      text: logo.styled(logo.look.segs)
      font.pixelSize: logo.look.size || 22
      font.weight: logo.look.weight !== undefined ? logo.look.weight : Font.Black
      font.italic: logo.look.italic === true
      font.letterSpacing: logo.look.spacing || 0
      fontSizeMode: Text.HorizontalFit
      minimumPixelSize: 9
    }
    Row {
      visible: (logo.look.dots || []).length > 0
      anchors.horizontalCenter: parent.horizontalCenter
      spacing: 4
      Repeater {
        model: logo.look.dots || []
        delegate: Rectangle {
          required property string modelData
          width: 7; height: 7; radius: 3.5
          color: modelData
        }
      }
    }
    Text {
      visible: (logo.look.sub || "") !== ""
      width: parent.width
      horizontalAlignment: Text.AlignHCenter
      text: logo.look.sub || ""
      color: logo.look.subColor || "#ffffff"
      font.pixelSize: 10
      font.weight: Font.Bold
      font.letterSpacing: 1.5
      fontSizeMode: Text.HorizontalFit
      minimumPixelSize: 7
    }
  }
}
