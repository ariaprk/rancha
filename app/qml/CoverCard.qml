import QtQuick
import QtQuick.Effects
import QtQuick.Shapes
import Rancha

// One item as a card (like the Electron app): a cover with a soft gradient, a faint kind icon and the initials,
// then the name and a small line of text under it.
Item {
  id: root
  // filled by the model's roles of the same names
  required property string name
  required property string kind
  required property string initials
  required property string subtitle
  required property string coverUrl
  required property color topColor
  required property color bottomColor
  required property color glowColor
  required property bool isFolder
  required property bool isFavorite
  required property bool isSelected
  required property bool isMissing  // its file or folder was not found
  property bool missingRed: false  // music: a missing song's name is red (it cannot be played)
  required property bool storeNotInstalled  // owned in a connected store but not installed yet
  required property bool isRunning  // started by Rancha and still running
  property bool compact: false
  // drag-to-reorder (set by Main.qml): a card is being dragged; this is the place it came from; this folder will take it
  property bool reordering: false
  property bool dragOrigin: false
  property bool dropHot: false
  property real insetX: compact ? 11 : 15   // half of the column gap (30 px; compact 22 px)
  property real insetY: compact ? 11 : 16   // half of the row gap (32 px; compact 22 px)
  signal activated                              // double-click (a folder: one click)
  signal clicked(bool ctrl, bool shift)         // select
  signal menuRequested                          // right-click
  signal favoriteToggled
  // drag-to-reorder: positions are in window coordinates; Main.qml moves the ghost and places the items
  signal dragStarted(real x, real y)
  signal dragMoved(real x, real y)
  signal dragEnded

  readonly property string iconName: kind === "collection" ? "folder" : kind === "video" ? "film"
                                    : kind === "readable" ? "book" : kind === "audio" ? "note" : "play"

  // Text under the cover follows the card size: smaller cards get smaller, wrapped text so the full name fits.
  readonly property real textWidth: Math.max(24, root.width - 2 * root.insetX - 4)
  readonly property real textScale: Math.max(0.62, Math.min(1.0, textWidth / (root.compact ? 88 : 136)))
  readonly property real baseNameSize: root.compact ? Math.max(8.5, 12 * textScale)
                                                   : Math.max(9.5, 15 * textScale)
  readonly property real subtitleSize: Math.max(7.5, 13 * textScale)
  readonly property real subtitleLine: subtitleSize * 1.38
  readonly property real minNameSize: Math.max(7.2, 8.4 * textScale)
  readonly property real nameLineStep: root.compact ? 1.4 : 1.3333
  readonly property real textBlockHeight: root.compact ? 36 : 40
  readonly property real nameLineHeight: nameLayout.size * root.nameLineStep
  TextMetrics {
    id: nameMetrics
    font.family: ThemeBridge.fontBold
    font.weight: Font.Bold
    font.pixelSize: 100
    text: root.name
  }
  readonly property var nameLayout: {
    const base = root.baseNameSize
    const width = root.textWidth
    const raw100 = Math.max(1, nameMetrics.advanceWidth)
    const at = size => raw100 * size / 100
    const minSize = root.minNameSize
    const step = root.nameLineStep
    const fit1 = width * 0.95 * 100 / raw100
    const fit2 = width * 2 * 0.95 * 100 / raw100
    const fit3 = width * 3 * 0.95 * 100 / raw100
    if (root.compact) {
      if (at(base) <= width * 0.95) return { size: base, lines: 1, subtitle: false }
      const max2 = root.textBlockHeight / (2 * step)
      let size = Math.min(base, max2, fit2)
      if (size >= minSize) return { size: size, lines: 2, subtitle: false }
      const max3 = root.textBlockHeight / (3 * step)
      size = Math.max(7.0, Math.min(base, max3, fit3))
      return { size: size, lines: 3, subtitle: false }
    }
    if (root.subtitle === "") {
      if (at(base) <= width * 0.95) return { size: base, lines: 1, subtitle: false }
      if (at(base) <= width * 2 * 0.95) return { size: base, lines: 2, subtitle: false }
      let size = Math.min(base, fit2)
      if (size >= minSize) return { size: size, lines: 2, subtitle: false }
      const max3 = root.textBlockHeight / (3 * step)
      size = Math.max(7.0, Math.min(base, max3, fit3))
      return { size: size, lines: 3, subtitle: false }
    }
    const subH = root.subtitleLine
    const maxSingleByHeight = (root.textBlockHeight - subH) / step
    const singleLimit = Math.min(base, maxSingleByHeight)
    if (at(singleLimit) <= width * 0.95) return { size: singleLimit, lines: 1, subtitle: true }
    if (fit1 >= minSize) return { size: fit1, lines: 1, subtitle: true }
    const maxTwoByHeight = (root.textBlockHeight - subH) / (2 * step)
    const twoWithSub = Math.min(base, maxTwoByHeight, fit2)
    if (twoWithSub >= minSize) return { size: twoWithSub, lines: 2, subtitle: true }
    // Very long name at a small card: keep the full name readable and drop the small subtitle.
    const maxTwoNoSub = root.textBlockHeight / (2 * step)
    let size = Math.min(base, maxTwoNoSub, fit2)
    if (size >= minSize) return { size: size, lines: 2, subtitle: false }
    const maxThreeNoSub = root.textBlockHeight / (3 * step)
    size = Math.max(7.0, Math.min(base, maxThreeNoSub, fit3))
    return { size: size, lines: 3, subtitle: false }
  }

  Item {
    id: card
    anchors.fill: parent
    anchors.leftMargin: root.insetX
    anchors.rightMargin: root.insetX
    anchors.topMargin: root.insetY
    anchors.bottomMargin: root.insetY
    // .card.reorder-hot: scale(1.06) with a little overshoot; no hover lift while a card is being dragged
    scale: root.dropHot ? 1.06 : hover.hovered && !root.reordering ? ThemeBridge.hoverScale : 1.0
    Behavior on scale { NumberAnimation { duration: 200; easing.type: Easing.BezierSpline; easing.bezierCurve: [0.34, 1.56, 0.64, 1, 1, 1] } }

    HoverHandler { id: hover }


    // Running game: a green halo around the cover so it stands out from the rest of the library.
    Rectangle {
      anchors.fill: cover
      anchors.margins: -8
      radius: cover.radius + 8
      antialiasing: true
      color: Qt.rgba(74 / 255, 222 / 255, 128 / 255, 0.16)
      border.width: 3
      border.color: "#4ade80"
      opacity: root.isRunning ? 1 : 0
      visible: opacity > 0
      Behavior on opacity { NumberAnimation { duration: ThemeBridge.fastMs } }
    }

    // Selection ring, as the Electron .card.selected .card-cover: outline 4px solid accent, outline-offset 3px,
    // and a 7 px halo of the accent at 18% (box-shadow 0 0 0 7px) that tints the gap. Only on selected cards
    // (one or many), never on hover. One plain rounded rectangle under the cover: no blur layer, so no square
    // halo around rounded covers, and nothing of the ring is drawn over the cover's own corners.
    Rectangle {
      anchors.fill: cover
      anchors.margins: -7
      radius: cover.radius + 7
      antialiasing: true
      color: Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.18)
      border.width: 4
      border.color: ThemeBridge.tint
      opacity: root.isSelected ? 1 : 0
      visible: opacity > 0
      Behavior on opacity { NumberAnimation { duration: ThemeBridge.fastMs } }
    }

    Rectangle {  // .card.reorder-hot: a folder that will take the dragged item (outline 3px, offset 3px)
      anchors.fill: cover
      anchors.margins: -6
      radius: cover.radius + 6
      antialiasing: true
      color: "transparent"
      border.width: 3
      border.color: ThemeBridge.tint
      visible: root.dropHot
    }
    Shape {  // .card.reorder-origin: the empty place the dragged item will land in (dashed outline 2px)
      visible: root.dragOrigin
      x: cover.x - 4
      y: cover.y - 4
      width: cover.width + 8
      height: cover.height + 8
      preferredRendererType: Shape.CurveRenderer
      ShapePath {
        strokeColor: ThemeBridge.tint
        strokeWidth: 2
        fillColor: "transparent"
        strokeStyle: ShapePath.DashLine
        dashPattern: [3, 2]
        PathRectangle { x: 1; y: 1; width: cover.width + 6; height: cover.height + 6; radius: cover.radius + 3 }
      }
    }

    // the cover
    Rectangle {
      id: cover
      width: parent.width
      height: root.compact ? width : width * 1.5
      radius: ThemeBridge.radius
      // No clip here: everything inside already stays in the cover (the picture is masked). A clip on an item that
      // is rotated (the lifted ghost) becomes a hard, unsmoothed stencil cut, which showed as jagged, cut-off edges.
      antialiasing: true
      opacity: root.dragOrigin ? 0.28 : root.storeNotInstalled ? 0.72 : 1
      Behavior on opacity { NumberAnimation { duration: ThemeBridge.fastMs } }
      // a missing file: grayscale(.85) brightness(.7); a store game that is not installed is grey and lighter
      layer.enabled: root.isMissing || root.storeNotInstalled
      layer.smooth: true
      layer.effect: MultiEffect { saturation: -0.85; brightness: root.storeNotInstalled ? -0.18 : -0.3 }
      gradient: Gradient {
        // with a picture the placeholder colors are not drawn: they showed as dark slivers at the rounded corners
        GradientStop { position: 0.0; color: coverImage.status === Image.Ready ? "transparent" : root.topColor }
        GradientStop { position: 1.0; color: coverImage.status === Image.Ready ? "transparent" : root.bottomColor }
      }
      // light from the upper left (the glow of the Electron cover, simplified). It repeats the
      // corner radius, otherwise its square corners would show over the rounded card.
      Rectangle {
        anchors.fill: parent
        radius: cover.radius
        visible: coverImage.status !== Image.Ready  // under a picture it only peeked out at the corners
        gradient: Gradient {
          orientation: Gradient.Horizontal
          GradientStop { position: 0.0; color: Qt.rgba(root.glowColor.r, root.glowColor.g, root.glowColor.b, 0.30) }
          GradientStop { position: 0.7; color: "transparent" }
        }
      }
      Rectangle {  // the mask that gives the cover picture the same rounded corners
        id: coverMask
        anchors.fill: parent
        radius: cover.radius
        visible: false
        layer.enabled: true
        layer.smooth: true
      }
      Image {
        id: coverImage
        anchors.fill: parent
        source: root.coverUrl
        visible: status === Image.Ready
        asynchronous: true
        smooth: true
        fillMode: Image.PreserveAspectCrop
        // A fixed decode size (the size automatic covers are made in, 600 x 900): tying sourceSize to the card's
        // width made every window resize reload the picture on each frame. While it reloaded, status was not
        // Ready, so the card showed its gradient/initials for a moment and the covers jumped.
        sourceSize.width: 600
        sourceSize.height: 900
        layer.enabled: visible
        // Smooth filtering: a layer is drawn unfiltered by default, so a scaled (hover, lift) or rotated cover
        // looked stair-stepped with its rounded corners chopped off.
        layer.smooth: true
        // soft mask edge (Qt's documented setting): the default hard cut made the rounded corners jagged
        layer.effect: MultiEffect { maskEnabled: true; maskSource: coverMask; maskThresholdMin: 0.5; maskSpreadAtMin: 1.0 }
      }
      Icon {
        anchors.centerIn: parent
        visible: coverImage.status !== Image.Ready
        size: Math.min(parent.width, parent.height) * 0.46
        lineWidth: 1.5
        name: root.iconName
        color: Qt.rgba(1, 1, 1, 0.16)
      }
      Text {
        anchors.centerIn: parent
        visible: coverImage.status !== Image.Ready
        text: root.initials
        color: Qt.rgba(1, 1, 1, 0.92)
        font.family: ThemeBridge.fontBold
        font.weight: Font.Bold
        font.pixelSize: Math.max(16, Math.min(30, cover.width * 0.17))
        font.letterSpacing: 1
      }
      Rectangle {  // the aero look: a gloss over the upper half of the cover (ThemeBridge.cardLook)
        anchors.fill: parent
        radius: cover.radius
        visible: ThemeBridge.cardLook === "aero"
        gradient: Gradient {
          GradientStop { position: 0.0; color: Qt.rgba(1, 1, 1, 0.22) }
          GradientStop { position: 0.5; color: "transparent" }
        }
      }
      Rectangle {  // favorite badge
        width: 24
        height: 24
        radius: ThemeBridge.radius
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 8
        color: Qt.rgba(0, 0, 0, 0.45)
        visible: root.isFavorite || hover.hovered
        Icon {
          anchors.centerIn: parent
          size: 14
          name: "star"
          lineWidth: 2
          color: root.isFavorite ? "#ffd166" : "white"
        }
        MouseArea {
          anchors.fill: parent
          cursorShape: Qt.PointingHandCursor
          onClicked: { SoundBridge.play("pop"); root.favoriteToggled() }
        }
      }
    }

    Rectangle {  // "Playing": the game is running (green, like the ring around the cover)
      visible: root.isRunning
      anchors.left: cover.left
      anchors.top: cover.top
      anchors.margins: 8
      width: playingRow.implicitWidth + 16
      height: 22
      radius: height / 2
      color: "#4ade80"
      Row {
        id: playingRow
        anchors.centerIn: parent
        spacing: 5
        Rectangle {
          anchors.verticalCenter: parent.verticalCenter
          width: 6
          height: 6
          radius: 3
          color: "#052e16"
        }
        Text {
          anchors.verticalCenter: parent.verticalCenter
          text: "PLAYING"
          color: "#052e16"
          font.pixelSize: 10
          font.weight: Font.Bold
          font.letterSpacing: 0.6
        }
      }
    }

    Rectangle {  // "Missing": the file was not found
      visible: root.isMissing
      anchors.left: cover.left
      anchors.bottom: cover.bottom
      anchors.margins: 8
      width: missingText.implicitWidth + 16
      height: missingText.implicitHeight + 4
      radius: height / 2
      color: "#ffb454"
      Text {
        id: missingText
        anchors.centerIn: parent
        text: "Missing"
        color: "#2b1500"
        font.pixelSize: 11
        font.weight: Font.Bold
        font.letterSpacing: 0.33
      }
    }

    Rectangle {  // "Not installed": owned in the connected store, but not installed on this PC
      visible: root.storeNotInstalled && !root.isMissing
      anchors.left: cover.left
      anchors.bottom: cover.bottom
      anchors.margins: 8
      width: notInstalledText.implicitWidth + 16
      height: notInstalledText.implicitHeight + 4
      radius: height / 2
      color: Qt.rgba(0, 0, 0, 0.62)
      border.width: 1
      border.color: Qt.rgba(1, 1, 1, 0.22)
      Text {
        id: notInstalledText
        anchors.centerIn: parent
        text: "Not installed"
        color: "white"
        font.pixelSize: 11
        font.weight: Font.Bold
        font.letterSpacing: 0.33
      }
    }

    Column {  // the text block: scales with the card so the full name fits
      anchors.top: cover.bottom
      anchors.topMargin: 10
      anchors.left: parent.left
      anchors.right: parent.right
      anchors.leftMargin: 2
      anchors.rightMargin: 2
      height: root.textBlockHeight
      // no clip: elide and maximumLineCount already keep the name in its block, and the clip cut the
      // descenders (g, y, p) of the last line
      spacing: 0
      opacity: root.dragOrigin ? 0.3 : 1
      Text {
        width: parent.width
        text: root.name
        color: root.isMissing && root.missingRed ? "#ff6b6b"
               : root.isMissing || root.storeNotInstalled ? ThemeBridge.textDim : ThemeBridge.text
        // as .card-text-wrap in Electron (overflow-wrap: anywhere): break between words, inside a word only when it is too long
        wrapMode: root.nameLayout.lines > 1 ? Text.WrapAtWordBoundaryOrAnywhere : Text.NoWrap
        maximumLineCount: root.nameLayout.lines
        elide: Text.ElideRight
        lineHeightMode: Text.FixedHeight
        lineHeight: root.nameLineHeight
        renderType: Text.NativeRendering  // drawn by Windows itself, like Chromium (crisp, not the softer Qt glyphs)
        font.family: ThemeBridge.fontBold
        font.weight: Font.Bold
        font.pixelSize: root.nameLayout.size
      }
      Text {
        width: parent.width
        visible: !root.compact && root.subtitle !== "" && root.nameLayout.subtitle
        text: root.subtitle
        color: ThemeBridge.textDim
        elide: Text.ElideRight
        maximumLineCount: 1
        lineHeightMode: Text.FixedHeight
        lineHeight: root.subtitleLine
        renderType: Text.NativeRendering
        // .card-sub: 13px, weight 500
        font.family: ThemeBridge.fontMedium
        font.weight: Font.Medium
        font.pixelSize: root.subtitleSize
      }
    }

    MouseArea {
      id: mouse
      anchors.fill: parent
      z: -1
      hoverEnabled: true
      cursorShape: Qt.PointingHandCursor
      acceptedButtons: Qt.LeftButton | Qt.RightButton
      preventStealing: true  // a drag moves the card, it does not scroll the grid
      // Pressing and moving 6 px lifts the card (drag-to-reorder); the click that ends a drag is ignored.
      property point pressPoint
      property bool dragging: false
      property bool justDragged: false
      onPressed: (event) => { pressPoint = Qt.point(event.x, event.y); dragging = false; justDragged = false }
      onPositionChanged: (event) => {
        if (!(event.buttons & Qt.LeftButton)) return
        const at = mapToItem(null, event.x, event.y)
        if (dragging) { root.dragMoved(at.x, at.y); return }
        if (Math.abs(event.x - pressPoint.x) + Math.abs(event.y - pressPoint.y) < 6) return
        dragging = true
        root.dragStarted(at.x, at.y)
      }
      onReleased: if (dragging) { dragging = false; justDragged = true; root.dragEnded() }
      onCanceled: if (dragging) { dragging = false; root.dragEnded() }
      // As in the Electron app: a click selects (a folder opens), a double-click opens, Ctrl / Shift add to the selection.
      onClicked: (event) => {
        if (justDragged) { justDragged = false; return }
        if (event.button === Qt.RightButton) { root.menuRequested(); return }
        const ctrl = (event.modifiers & Qt.ControlModifier) !== 0
        const shift = (event.modifiers & Qt.ShiftModifier) !== 0
        if (root.isFolder && !ctrl && !shift) root.activated()
        else root.clicked(ctrl, shift)
      }
      onDoubleClicked: (event) => { if (event.button === Qt.LeftButton && !root.isFolder) root.activated() }
    }
  }
}
