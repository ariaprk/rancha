import QtQuick
import QtQuick.Effects

// A small line icon (same drawings as the Electron app, 24x24 grid), drawn as a vector path in the given color.
// The paths are baked into one high-resolution mask atlas (assets/icons/icon-atlas.png): the atlas cell is used as
// an alpha mask over a solid fill, so the strokes stay crisp at small sizes and on high-DPI screens.
Item {
  id: root
  property string name
  property color color: "white"
  property real size: 20
  property real lineWidth: 1.8   // kept for compatibility; the atlas uses one balanced stroke weight
  implicitWidth: size
  implicitHeight: size
  width: size
  height: size

  readonly property int cell: 128
  readonly property int columns: 10
  readonly property var cells: ({
    "home": 0, "list": 1, "star": 2, "clock": 3, "sliders": 4, "search": 5, "folder": 6,
    "play": 7, "film": 8, "book": 9, "note": 10, "chevL": 11, "chevR": 12, "collapse": 13,
    "expand": 14, "plus": 15, "check": 16, "viewCovers": 17, "viewCompact": 18, "viewList": 19,
    "sort": 20, "apps": 21, "tag": 22, "chevDown": 23, "close": 24, "pause": 25, "next": 26,
    "prev": 27, "shuffle": 28, "repeat": 29, "volume": 30, "mute": 31, "lyrics": 32, "queue": 33,
    "trash": 34, "edit": 35, "mini": 36, "tray": 37, "refresh": 38, "palette": 39, "gamepad": 40,
    "wine": 41, "image": 42, "save": 43, "download": 44, "store": 45, "eye": 46, "info": 47,
    "fullscreen": 48, "fullscreenExit": 49, "subtitles": 50, "rewind": 51, "forward": 52,
    "camera": 53, "rotate": 54, "gauge": 55, "stats": 56, "zoomIn": 57, "zoomOut": 58, "loopAB": 59,
    "chevUp": 60, "aspect": 61, "monitor": 62, "audio": 63, "minimize": 64, "maximize": 65,
    "restore": 66, "eyeOff": 46
  })
  readonly property int index: cells[name] === undefined ? -1 : cells[name]
  readonly property int col: index < 0 ? 0 : index % columns
  readonly property int row: index < 0 ? 0 : Math.floor(index / columns)
  readonly property int texturePx: Math.max(16, Math.ceil(Math.max(width, height) * 4))

  Image {
    id: maskImage
    anchors.fill: parent
    source: "../assets/icons/icon-atlas.png"
    sourceClipRect: Qt.rect(root.col * root.cell, root.row * root.cell, root.cell, root.cell)
    fillMode: Image.Stretch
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
    color: root.color
    layer.enabled: true
    layer.textureSize: Qt.size(root.texturePx, root.texturePx)
    layer.smooth: true
  }
  MultiEffect {
    anchors.fill: parent
    visible: root.index >= 0
    source: fill
    maskEnabled: true
    maskSource: maskImage
    maskThresholdMin: 0.5
    maskSpreadAtMin: 1.0
  }
  Rectangle {  // the slash of "eyeOff" (hidden / removed from the library)
    visible: root.name === "eyeOff"
    anchors.centerIn: parent
    width: root.width * 0.78
    height: Math.max(1.6, root.width * 0.095)
    radius: height / 2
    color: root.color
    rotation: -45
  }
  Canvas {  // "pin": a map pin drawn here because the atlas has no pin cell
    id: pinCanvas
    anchors.fill: parent
    visible: root.name === "pin"
    antialiasing: true
    onWidthChanged: requestPaint()
    onHeightChanged: requestPaint()
    onPaint: {
      const ctx = getContext("2d")
      ctx.clearRect(0, 0, width, height)
      const s = Math.min(width, height) / 24
      ctx.save()
      ctx.scale(s, s)
      ctx.lineWidth = 2
      ctx.lineJoin = "round"
      ctx.lineCap = "round"
      ctx.strokeStyle = root.color.toString()
      ctx.fillStyle = root.color.toString()
      ctx.beginPath()
      ctx.moveTo(12, 21.2)
      ctx.bezierCurveTo(10.2, 18.8, 5, 13.7, 5, 9.4)
      ctx.bezierCurveTo(5, 5.7, 8.1, 2.8, 12, 2.8)
      ctx.bezierCurveTo(15.9, 2.8, 19, 5.7, 19, 9.4)
      ctx.bezierCurveTo(19, 13.7, 13.8, 18.8, 12, 21.2)
      ctx.closePath()
      ctx.stroke()
      ctx.beginPath()
      ctx.arc(12, 9.4, 2.7, 0, Math.PI * 2)
      ctx.fill()
      ctx.restore()
    }
    Connections {
      target: root
      function onColorChanged() { pinCanvas.requestPaint() }
    }
  }
}
