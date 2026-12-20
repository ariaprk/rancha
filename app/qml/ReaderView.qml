import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window
import Rancha

// The built-in comic / manga / PDF reader (R6, port of the Electron app's ReaderView.tsx).
// Full-window screen with three layouts (single page, two pages, continuous strip), two fit
// modes, manga right-to-left reading, zoom and the remembered position. Pages come from the
// "rancha-pages" image provider by page number; the real file path never reaches QML.
Item {
  id: root
  anchors.fill: parent
  z: 1200
  visible: LibraryModel.reader.active
  focus: visible
  Accessible.role: Accessible.Dialog
  Accessible.name: reader.title

  readonly property var reader: LibraryModel.reader
  readonly property int count: reader.pageCount
  readonly property bool rtl: reader.direction === "rtl"
  readonly property string layout: SettingsBridge.readerLayout
  readonly property string fit: SettingsBridge.readerFit
  readonly property int dpr: Screen.devicePixelRatio > 0 ? Screen.devicePixelRatio : 1
  readonly property bool isFullscreen: Window.window !== null && Window.window.visibility === Window.FullScreen
  readonly property bool still: ThemeBridge.medMs === 0

  // Reader colours, from the Electron styles (theme-specific).
  readonly property color readerBg: ThemeBridge.isDark ? "#0b0c10" : (ThemeBridge.mode === "airy" ? "#d6def2" : "#dfe3ec")
  readonly property color readerBar: ThemeBridge.isDark ? Qt.rgba(20 / 255, 22 / 255, 28 / 255, 0.94)
                                                       : Qt.rgba(247 / 255, 249 / 255, 252 / 255, 0.96)
  readonly property color readerText: ThemeBridge.isDark ? "#e9ebf2" : (ThemeBridge.mode === "airy" ? "#1c2644" : "#1a1d26")
  readonly property color readerDim: ThemeBridge.isDark ? "#9097a8" : (ThemeBridge.mode === "airy" ? "#5a6786" : "#5c6375")
  readonly property color paper: ThemeBridge.isDark ? "#2a2d36" : (ThemeBridge.mode === "airy" ? "#f6f4ee" : "#f3f1ea")

  property int page: 0
  property real zoom: 1
  // The page is decoded/rendered at this size; it follows `zoom` after a short pause (so a PDF is
  // not re-rendered on every wheel tick), capped at 2x for pictures and 6x for PDFs.
  property real renderZoom: 1
  readonly property real wantedRenderZoom: Math.min(zoom, reader.format === "pdf" ? 6 : 2)
  property bool syncingScroll: false
  // A page turn waiting for its new pages, and the size each of those pages will be drawn at.
  property var pendingTurn: null
  property var targetSizes: ({})
  property var flipTargetPages: []

  // `page` is the first page of the spread. In two-page mode the cover stays alone and the rest
  // are paired, exactly as in the tested core (rancha::reader_math).
  readonly property int at: count > 0 ? reader.spreadStart(page, layout) : 0
  readonly property var shown: count > 0 ? (layout === "scroll" ? [page] : reader.pagesInSpread(at, count, layout)) : []
  readonly property var ordered: rtl ? shown.slice().reverse() : shown
  readonly property string pageText: count > 0 ? reader.pageLabel(shown, count) : ""

  Rectangle {
    anchors.fill: parent
    color: root.readerBg
  }

  function startReading() {
    finishFlip()
    page = reader.startPage
    zoom = 1
    renderZoom = 1
    zoomSettle.stop()
    Qt.callLater(function () {
      if (!visible) return
      if (layout === "scroll") strip.positionViewAtIndex(page, ListView.Beginning)
    })
    saveTimer.restart()
  }

  function goTo(target) {
    if (count <= 0) return
    const clamped = reader.clampPage(target, count)
    if (layout === "scroll") {
      page = clamped
      strip.positionViewAtIndex(page, ListView.Beginning)
    } else {
      applyTurn(reader.spreadStart(clamped, layout))
    }
  }

  function forward() {
    if (count <= 0) return
    if (layout === "scroll") {
      strip.contentY = Math.min(Math.max(0, strip.contentHeight - strip.height), strip.contentY + strip.height * 0.9)
      return
    }
    turnTo(reader.nextStart(at, count, layout))
  }

  function backward() {
    if (count <= 0) return
    if (layout === "scroll") {
      strip.contentY = Math.max(0, strip.contentY - strip.height * 0.9)
      return
    }
    turnTo(reader.prevStart(at, layout))
  }

  // While zoomed in, the arrow/space keys move the page first and only turn it at an edge (as in
  // the Electron reader). Returns true when the view actually moved.
  function pan(dx, dy) {
    if (zoom <= 1) return false
    const nx = Math.max(0, Math.min(flick.contentWidth - flick.width, flick.contentX + dx))
    const ny = Math.max(0, Math.min(flick.contentHeight - flick.height, flick.contentY + dy))
    if (Math.abs(nx - flick.contentX) < 0.5 && Math.abs(ny - flick.contentY) < 0.5) return false
    flick.contentX = nx
    flick.contentY = ny
    return true
  }

  function keyLeft() {
    if (layout === "scroll") { backward(); return }
    if (pan(-140, 0)) return
    if (rtl) forward(); else backward()
  }
  function keyRight() {
    if (layout === "scroll") { forward(); return }
    if (pan(140, 0)) return
    if (rtl) backward(); else forward()
  }
  function keyDown() {
    if (layout === "scroll") { forward(); return }
    if (pan(0, stage.height * 0.85)) return
    forward()
  }
  function keyUp() {
    if (layout === "scroll") { backward(); return }
    if (pan(0, -stage.height * 0.85)) return
    backward()
  }

  function save() {
    if (reader.active && count > 0) reader.saveState(at, count)
  }

  function closeReader() {
    finishFlip()
    save()
    if (isFullscreen && Window.window) Window.window.showNormal()
    reader.close()
  }

  function setZoom(value) {
    if (layout === "scroll") return
    finishFlip()
    zoom = Math.max(1, Math.min(6, value))
    if (zoom === 1) {
      flick.contentX = 0
      flick.contentY = 0
    }
  }

  readonly property var zoomSteps: [1, 1.25, 1.5, 2, 2.5, 3, 4, 5, 6]
  function zoomIn() {
    for (let i = 0; i < zoomSteps.length; ++i)
      if (zoomSteps[i] > zoom + 0.01) return setZoom(zoomSteps[i])
    setZoom(6)
  }
  function zoomOut() {
    for (let i = zoomSteps.length - 1; i >= 0; --i)
      if (zoomSteps[i] < zoom - 0.01) return setZoom(zoomSteps[i])
    setZoom(1)
  }
  function toggleFullscreen() {
    const win = Window.window
    if (!win) return
    if (win.visibility === Window.FullScreen) win.showNormal()
    else win.showFullScreen()
  }
  function toggleDirection() {
    finishFlip()
    reader.direction = rtl ? "ltr" : "rtl"
    saveTimer.restart()
  }

  onVisibleChanged: if (visible) {
    startReading()
    forceActiveFocus()
  }
  onLayoutChanged: {
    finishFlip()
    zoom = 1
    renderZoom = 1
    zoomSettle.stop()
    saveTimer.restart()
  }
  onFitChanged: {
    finishFlip()
    zoom = 1
    renderZoom = 1
    zoomSettle.stop()
    saveTimer.restart()
  }
  onZoomChanged: zoomSettle.restart()
  onRtlChanged: finishFlip()
  onAtChanged: {
    if (!visible) return
    if (zoom > 1) {
      // A new page starts at its top-left corner (top-right in manga), as in the Electron reader.
      flick.contentY = 0
      flick.contentX = rtl ? Math.max(0, flick.contentWidth - flick.width) : 0
    }
    saveTimer.restart()
    if (layout === "scroll" && !syncingScroll) strip.positionViewAtIndex(page, ListView.Beginning)
  }

  Connections {
    target: reader
    function onChanged() { if (reader.active) root.startReading() }
  }

  Timer {
    id: saveTimer
    interval: 600
    onTriggered: root.save()
  }

  Timer {
    id: zoomSettle
    interval: 180
    onTriggered: root.renderZoom = root.wantedRenderZoom
  }

  // ---- the page-turn effect (two-page mode, fit page, not zoomed) ------------------------------
  // Port of lib/pageFlip.ts. The new pages are loaded off-screen first, so the leaf never shows a
  // blank picture; then the old spread is copied over the new one and one page swings around the
  // book's spine. Every rectangle comes from the pages actually on screen, so the effect lines up
  // with the reader exactly (the old version guessed the size and was clipped by the bars).
  readonly property bool flipPossible: layout === "double" && fit === "page" && zoom === 1 && renderZoom === 1 && !still

  function turnTo(target) {
    if (count <= 0) return
    const start = reader.spreadStart(reader.clampPage(target, count), layout)
    if (start === at) return
    SoundBridge.play("page")
    finishFlip()
    if (!flipPossible || Math.abs(start - at) > 2) { applyTurn(start); return }
    const oldOrdered = ordered.slice()
    const targetOrdered = rtl ? reader.pagesInSpread(start, count, layout).slice().reverse()
                                : reader.pagesInSpread(start, count, layout)
    const oldRects = currentRects()
    if (oldOrdered.length !== 2 || targetOrdered.length !== 2 || !oldRects) { applyTurn(start); return }
    pendingTurn = { target: start, forward: start > at, oldOrdered: oldOrdered,
                    targetOrdered: targetOrdered, oldRects: oldRects }
    targetSizes = ({})
    flipTargetPages = targetOrdered.slice()
    preloadTimer.restart()
    maybeBeginFlip()
  }

  // The rectangle each page picture fills right now, in stage coordinates (what the Electron
  // snapshot gets from getBoundingClientRect). Null while a picture is still loading.
  function currentRects() {
    if (!flipPossible) return null
    const rects = {}
    for (let i = 0; i < spreadRow.children.length; ++i) {
      const item = spreadRow.children[i]
      if (item.modelData === undefined) continue
      if (item.status !== Image.Ready || item.paintedWidth < 2 || item.paintedHeight < 2) return null
      const paintedX = item.horizontalAlignment === Image.AlignRight ? item.width - item.paintedWidth
                     : item.horizontalAlignment === Image.AlignLeft ? 0
                     : (item.width - item.paintedWidth) / 2
      const point = item.mapToItem(stage, paintedX, (item.height - item.paintedHeight) / 2)
      rects[item.modelData] = { x: point.x, y: point.y, w: item.paintedWidth, h: item.paintedHeight }
    }
    for (let i = 0; i < shown.length; ++i) if (!rects[shown[i]]) return null
    return rects
  }

  function maybeBeginFlip() {
    const turn = pendingTurn
    if (!turn || flipOverlay.visible) return
    for (let i = 0; i < turn.targetOrdered.length; ++i)
      if (!targetSizes[turn.targetOrdered[i]]) return
    // Where the new pages will sit: the same two slots as the visible spread, meeting at the spine.
    const slotWidth = stage.width / 2
    const targetRects = {}
    for (let i = 0; i < turn.targetOrdered.length; ++i) {
      const page = turn.targetOrdered[i], size = targetSizes[page]
      targetRects[page] = { x: i * slotWidth + (i === 0 ? slotWidth - size.w : 0),
                            y: (stage.height - size.h) / 2, w: size.w, h: size.h }
    }
    beginFlip(turn, targetRects)
  }

  function beginFlip(turn, targetRects) {
    const forward = turn.forward
    const oldTurn = rtl ? turn.oldOrdered[0] : turn.oldOrdered[1]
    const oldStay = rtl ? turn.oldOrdered[1] : turn.oldOrdered[0]
    const newTurn = rtl ? turn.targetOrdered[0] : turn.targetOrdered[1]
    const newStay = rtl ? turn.targetOrdered[1] : turn.targetOrdered[0]
    const oldStayRect = turn.oldRects[oldStay]
    const oldTurnRect = turn.oldRects[oldTurn]
    const newStayRect = targetRects[newStay]
    const newTurnRect = targetRects[newTurn]
    if (!oldStayRect || !oldTurnRect || !newStayRect || !newTurnRect) { applyTurn(turn.target); return }
    pendingTurn = null
    preloadTimer.stop()
    flipOverlay.oldStayRect = oldStayRect
    flipOverlay.oldTurnRect = oldTurnRect
    flipOverlay.newStayRect = newStayRect
    flipOverlay.newTurnRect = newTurnRect
    flipOverlay.newStayPage = newStay
    flipOverlay.newTurnPage = newTurn
    flipOverlay.staticPage = forward ? oldStay : oldTurn
    flipOverlay.staticRect = forward ? oldStayRect : oldTurnRect
    flipOverlay.frontPage = forward ? oldTurn : newTurn
    flipOverlay.backPage = forward ? newStay : oldStay
    flipOverlay.forwardTurn = forward
    flipOverlay.t = forward ? 0 : 1
    flipOverlay.visible = true
    root.page = turn.target        // its pages are already loaded, so the new spread is ready underneath
    flipAnim.restart()
  }

  function applyTurn(start) {
    finishFlip()
    root.page = start
  }

  function finishFlip() {
    if (flipAnim.running) flipAnim.stop()
    flipOverlay.visible = false
    pendingTurn = null
    flipTargetPages = []
    preloadTimer.stop()
  }

  // The pages of the pending turn, loaded off-screen so the leaf never shows a blank picture.
  Item {
    id: flipPreload
    visible: false
    Repeater {
      model: root.flipTargetPages
      delegate: Image {
        required property var modelData
        width: stage.width / 2
        height: stage.height
        source: root.reader.pageUrl(modelData)
        sourceSize.width: Math.ceil(width * root.dpr)
        sourceSize.height: Math.ceil(height * root.dpr)
        fillMode: Image.PreserveAspectFit
        asynchronous: true
        cache: true
        onStatusChanged: {
          if (status !== Image.Ready || paintedWidth < 2 || paintedHeight < 2) return
          const sizes = Object.assign({}, root.targetSizes)
          sizes[modelData] = { w: paintedWidth, h: paintedHeight }
          root.targetSizes = sizes
          root.maybeBeginFlip()
        }
      }
    }
  }

  Timer {
    id: preloadTimer
    interval: 600
    onTriggered: if (root.pendingTurn) root.applyTurn(root.pendingTurn.target)
  }

  Item {
    id: flipOverlay
    anchors.fill: stage
    z: 30
    visible: false
    enabled: false
    property int staticPage: -1
    property var staticRect: null        // where the old page that stays put sits (stage coordinates)
    property int frontPage: -1
    property int backPage: -1
    property int newStayPage: -1
    property int newTurnPage: -1
    property var oldStayRect: null       // the old spread's two page rectangles
    property var oldTurnRect: null
    property var newStayRect: null       // the new spread's two page rectangles
    property var newTurnRect: null
    property bool forwardTurn: true
    property real t: 0                 // how far the leaf is turned: 0 = lying on its own side, 1 = turned over
    readonly property real slotWidth: stage.width / 2
    readonly property real slotHeight: stage.height

    function lerpRect(a, b, s) {
      if (!a || !b) return { x: 0, y: 0, w: 0, h: 0 }
      return { x: a.x + (b.x - a.x) * s, y: a.y + (b.y - a.y) * s,
               w: a.w + (b.w - a.w) * s, h: a.h + (b.h - a.h) * s }
    }
    readonly property real clampedT: Math.max(0, Math.min(1, t))
    // 0 while the old spread is still fully on screen, 1 once the new spread is (follows the animation).
    readonly property real pass: forwardTurn ? clampedT : 1 - clampedT
    // The new pages are only shown inside masks that start exactly at the old pages and grow with the
    // turn: nothing of the incoming spread can peek out before the leaf has moved, and nothing jumps
    // in at the end either. Pages whose size differs from the old ones settle into their own rectangle
    // while the leaf turns, instead of sticking out or being letterboxed.
    readonly property var maskStay: lerpRect(oldStayRect, newStayRect, pass)
    readonly property var maskTurn: lerpRect(oldTurnRect, newTurnRect, pass)
    readonly property var staticMask: forwardTurn ? maskStay : maskTurn
    // The leaf itself: it starts lying on its slot of the old spread and lands on the stay slot of the
    // new one, so its rectangle eases from the old page's size/aspect to the new page's while it turns.
    readonly property var turnRect: forwardTurn ? oldTurnRect : newTurnRect
    readonly property var stayRect: forwardTurn ? newStayRect : oldStayRect
    readonly property var sheet: lerpRect(turnRect, stayRect, clampedT)

    // Opaque backdrop: the real spread underneath already holds the new pages (so the turn is instant
    // if the effect is interrupted); the overlay composes the whole picture by itself until it ends.
    Rectangle {
      anchors.fill: parent
      color: root.readerBg
    }

    // The new spread at its real place, clipped to the masks: one copy per slot.
    Item {
      id: stayReveal
      visible: flipOverlay.newStayPage >= 0 && flipOverlay.newStayRect !== null
      x: flipOverlay.maskStay.x
      y: flipOverlay.maskStay.y
      width: Math.max(0, flipOverlay.maskStay.w)
      height: Math.max(0, flipOverlay.maskStay.h)
      clip: true
      Image {
        x: (flipOverlay.newStayRect ? flipOverlay.newStayRect.x : 0) - stayReveal.x
        y: (flipOverlay.newStayRect ? flipOverlay.newStayRect.y : 0) - stayReveal.y
        width: flipOverlay.newStayRect ? flipOverlay.newStayRect.w : 0
        height: flipOverlay.newStayRect ? flipOverlay.newStayRect.h : 0
        source: flipOverlay.newStayPage >= 0 ? root.reader.pageUrl(flipOverlay.newStayPage) : ""
        sourceSize.width: Math.ceil(flipOverlay.slotWidth * root.dpr)
        sourceSize.height: Math.ceil(flipOverlay.slotHeight * root.dpr)
        fillMode: Image.PreserveAspectFit
        asynchronous: true
        cache: true
      }
    }
    Item {
      id: turnReveal
      visible: flipOverlay.newTurnPage >= 0 && flipOverlay.newTurnRect !== null
      x: flipOverlay.maskTurn.x
      y: flipOverlay.maskTurn.y
      width: Math.max(0, flipOverlay.maskTurn.w)
      height: Math.max(0, flipOverlay.maskTurn.h)
      clip: true
      Image {
        x: (flipOverlay.newTurnRect ? flipOverlay.newTurnRect.x : 0) - turnReveal.x
        y: (flipOverlay.newTurnRect ? flipOverlay.newTurnRect.y : 0) - turnReveal.y
        width: flipOverlay.newTurnRect ? flipOverlay.newTurnRect.w : 0
        height: flipOverlay.newTurnRect ? flipOverlay.newTurnRect.h : 0
        source: flipOverlay.newTurnPage >= 0 ? root.reader.pageUrl(flipOverlay.newTurnPage) : ""
        sourceSize.width: Math.ceil(flipOverlay.slotWidth * root.dpr)
        sourceSize.height: Math.ceil(flipOverlay.slotHeight * root.dpr)
        fillMode: Image.PreserveAspectFit
        asynchronous: true
        cache: true
      }
    }

    // The old page that stays put (the old stay page when turning forward, the old turn page back),
    // clipped to its own mask so it can never outlive the new page that replaces it.
    Item {
      id: staticClip
      visible: flipOverlay.staticPage >= 0 && flipOverlay.staticRect !== null
      x: flipOverlay.staticMask.x
      y: flipOverlay.staticMask.y
      width: Math.max(0, flipOverlay.staticMask.w)
      height: Math.max(0, flipOverlay.staticMask.h)
      clip: true
      Image {
        x: (flipOverlay.staticRect ? flipOverlay.staticRect.x : 0) - staticClip.x
        y: (flipOverlay.staticRect ? flipOverlay.staticRect.y : 0) - staticClip.y
        width: flipOverlay.staticRect ? flipOverlay.staticRect.w : 0
        height: flipOverlay.staticRect ? flipOverlay.staticRect.h : 0
        source: flipOverlay.staticPage >= 0 ? root.reader.pageUrl(flipOverlay.staticPage) : ""
        sourceSize.width: Math.ceil(flipOverlay.slotWidth * root.dpr)
        sourceSize.height: Math.ceil(flipOverlay.slotHeight * root.dpr)
        fillMode: Image.PreserveAspectFit
        asynchronous: true
        cache: true
      }
    }

    // The two faces of the swinging leaf, only used as pictures for the curl shader: front is the old turn page
    // (forward) or the new one (backward), back is the page that lands on the other side. Each is drawn at the
    // size of the place it rests at, so the shader maps it onto the sheet without bars.
    Image {
      id: frontImg
      visible: false
      layer.enabled: true
      width: flipOverlay.turnRect ? flipOverlay.turnRect.w : 1
      height: flipOverlay.turnRect ? flipOverlay.turnRect.h : 1
      source: flipOverlay.frontPage >= 0 ? root.reader.pageUrl(flipOverlay.frontPage) : ""
      sourceSize.width: Math.ceil(flipOverlay.slotWidth * root.dpr)
      sourceSize.height: Math.ceil(flipOverlay.slotHeight * root.dpr)
      fillMode: Image.PreserveAspectFit
      asynchronous: true
      cache: true
    }
    Image {
      id: backImg
      visible: false
      layer.enabled: true
      width: flipOverlay.stayRect ? flipOverlay.stayRect.w : 1
      height: flipOverlay.stayRect ? flipOverlay.stayRect.h : 1
      source: flipOverlay.backPage >= 0 ? root.reader.pageUrl(flipOverlay.backPage) : ""
      sourceSize.width: Math.ceil(flipOverlay.slotWidth * root.dpr)
      sourceSize.height: Math.ceil(flipOverlay.slotHeight * root.dpr)
      fillMode: Image.PreserveAspectFit
      asynchronous: true
      cache: true
    }

    // The leaf, curled by shaders/pagecurl.frag. The item is two pages wide (the back of the leaf lands on the
    // other side of the spine) and taller than the page (a lifted corner goes above or below it); it is sized
    // for the larger of the old and new pages, since the sheet itself grows or shrinks while it turns. The
    // held corner is the outer bottom corner; its path (the finger) comes from t, so a drag can later drive
    // the same shader with the real mouse position.
    ShaderEffect {
      id: curl
      readonly property var turnR: flipOverlay.turnRect
      readonly property var stayR: flipOverlay.stayRect
      readonly property var sh: flipOverlay.sheet
      readonly property real sw: sh && sh.w > 0 ? sh.w : 1
      readonly property real shh: sh && sh.h > 0 ? sh.h : 1
      visible: flipOverlay.turnRect !== null && flipOverlay.stayRect !== null
      readonly property real spineX: turnR ? (root.rtl ? turnR.x + turnR.w : turnR.x) : 0
      readonly property real maxW: Math.max(turnR ? turnR.w : 1, stayR ? stayR.w : 1)
      readonly property real margin: 0.35 * maxW
      readonly property real areaTop: Math.min(turnR ? turnR.y : 0, stayR ? stayR.y : 0)
      readonly property real areaBottom: Math.max(turnR ? turnR.y + turnR.h : 0, stayR ? stayR.y + stayR.h : 0)
      readonly property real prog: Math.max(0.0005, Math.min(1, flipOverlay.t))
      readonly property real reach: 2 * sw * prog                // how far the corner has been carried
      readonly property real slant: 0.45 * (1 - prog)             // the corner starts out lifted at an angle and ends level
      x: spineX - maxW
      y: areaTop - margin
      width: 2 * maxW
      height: (areaBottom - areaTop) + 2 * margin
      property variant frontTex: frontImg
      property variant backTex: backImg
      property vector2d itemSize: Qt.vector2d(width, height)
      property real spine: maxW
      property real dirSign: root.rtl ? -1 : 1
      property vector2d pageSize: Qt.vector2d(sw, shh)
      property vector2d cornerPos: Qt.vector2d(sw, shh)
      property vector2d heldPos: Qt.vector2d(sw - reach * Math.cos(slant), shh - reach * Math.sin(slant))
      property real marginY: sh ? sh.y - y : 0
      property real radius0: Math.max(14, 0.06 * sw)
      property real hasBack: flipOverlay.backPage >= 0 ? 1 : 0
      property color paper: root.paper
      fragmentShader: "qrc:/shaders/pagecurl.frag.qsb"
    }
  }

  NumberAnimation {
    id: flipAnim
    target: flipOverlay
    property: "t"
    from: flipOverlay.forwardTurn ? 0 : 1
    to: flipOverlay.forwardTurn ? 1 : 0
    duration: ThemeBridge.motion === "subtle" ? 380 : 650
    easing.type: Easing.InOutSine
    onFinished: root.finishFlip()
  }

  // ---- top bar (title, page counter, layout, fit, zoom, direction, full screen, window buttons)
  Rectangle {
    id: bar
    anchors.left: parent.left
    anchors.right: parent.right
    anchors.top: parent.top
    height: 52
    color: readerBar

    DragArea { anchors.fill: parent }

    WindowControls {
      id: windowButtons
      anchors.right: parent.right
      anchors.rightMargin: 8
      anchors.verticalCenter: parent.verticalCenter
    }

    RowLayout {
      anchors.left: parent.left
      anchors.right: windowButtons.left
      anchors.top: parent.top
      anchors.bottom: parent.bottom
      anchors.leftMargin: 12
      anchors.rightMargin: 8
      spacing: 6
      clip: true

      BarButton { label: "←"; tip: "Back to the library (Esc)"; textColor: root.readerText; onClicked: root.closeReader() }

      Text {
        Layout.fillWidth: true
        Layout.minimumWidth: 50
        text: reader.title
        color: root.readerText
        font.family: ThemeBridge.fontBold
        font.weight: Font.DemiBold
        font.pixelSize: 14
        elide: Text.ElideRight
      }

      Text {
        text: root.pageText
        color: root.readerDim
        font.pixelSize: 13
        font.family: ThemeBridge.fontBold
      }

      Row {
        spacing: 2
        Repeater {
          model: [{ v: "single", l: "1", t: "One page" },
                  { v: "double", l: "2", t: "Two pages side by side" },
                  { v: "scroll", l: "≡", t: "Continuous strip" }]
          delegate: Chip {
            required property var modelData
            label: modelData.l
            tip: modelData.t
            selected: root.layout === modelData.v
            onClicked: SettingsBridge.readerLayout = modelData.v
          }
        }
      }

      Row {
        spacing: 2
        Repeater {
          model: [{ v: "page", l: "Page", t: "Fit the whole page" },
                  { v: "width", l: "Width", t: "Fit the width" }]
          delegate: Chip {
            required property var modelData
            label: modelData.l
            tip: modelData.t
            selected: root.fit === modelData.v
            onClicked: SettingsBridge.readerFit = modelData.v
          }
        }
      }

      Row {
        spacing: 2
        BarButton {
          label: "−"
          tip: "Zoom out (Ctrl+-)"
          textColor: root.readerText
          enabled: root.layout !== "scroll" && root.zoom > 1
          opacity: enabled ? 1 : 0.4
          onClicked: root.zoomOut()
        }
        BarButton {
          label: Math.round(root.zoom * 100) + "%"
          tip: "Reset zoom (Ctrl+0)"
          textColor: root.readerText
          enabled: root.layout !== "scroll"
          onClicked: root.setZoom(1)
        }
        BarButton {
          label: "+"
          tip: "Zoom in (Ctrl+=)"
          textColor: root.readerText
          enabled: root.layout !== "scroll" && root.zoom < 6
          opacity: enabled ? 1 : 0.4
          onClicked: root.zoomIn()
        }
      }

      BarButton {
        label: root.rtl ? "RTL" : "LTR"
        tip: "Reading direction (D): manga reads right to left"
        textColor: root.readerText
        enabled: root.layout !== "scroll"
        opacity: enabled ? 1 : 0.4
        onClicked: root.toggleDirection()
      }

      BarButton {
        label: root.isFullscreen ? "Exit" : "Full"
        tip: "Full screen (F or F11)"
        textColor: root.readerText
        onClicked: root.toggleFullscreen()
      }
    }
  }

  // ---- the stage: two-page/single view, or the continuous strip
  Item {
    id: stage
    anchors.left: parent.left
    anchors.right: parent.right
    anchors.top: bar.bottom
    anchors.bottom: foot.top
    anchors.margins: 4   // a small gap, so a page never looks like it slides under a bar
    clip: true

    Flickable {
      id: flick
      anchors.fill: parent
      visible: root.layout !== "scroll"
      // The page fits the space BETWEEN the two bars, never the whole window: the old code used
      // root.height, so in fit-page mode the top and bottom of every page were cut off by the bars.
      contentWidth: stage.width * root.zoom
      contentHeight: spread.height * root.zoom
      boundsBehavior: Flickable.StopAtBounds
      interactive: root.zoom > 1 || (root.fit === "width" && contentHeight > height)
      clip: true

      Item {
        id: spread
        width: stage.width
        height: root.fit === "width" ? Math.max(stage.height, spreadRow.implicitHeight) : stage.height
        scale: root.zoom
        transformOrigin: Item.TopLeft

        Row {
          id: spreadRow
          anchors.horizontalCenter: parent.horizontalCenter
          anchors.top: root.fit === "width" ? parent.top : undefined
          anchors.verticalCenter: root.fit === "page" ? parent.verticalCenter : undefined
          spacing: 0

          Repeater {
            model: root.ordered
            delegate: Image {
              id: pageImage
              required property var modelData
              required property int index
              readonly property real slotWidth: stage.width / Math.max(1, root.ordered.length)
              width: slotWidth
              height: root.fit === "page" ? stage.height : implicitHeight
              // In a two-page spread the pages meet at the book's spine (the middle of the stage),
              // exactly like the Electron reader; a lone cover stays centred.
              horizontalAlignment: root.ordered.length < 2 ? Image.AlignHCenter
                                   : index === 0 ? Image.AlignRight : Image.AlignLeft
              source: root.reader.pageUrl(modelData)
              sourceSize.width: Math.ceil(width * root.dpr * root.renderZoom)
              sourceSize.height: root.fit === "page" ? Math.ceil(height * root.dpr * root.renderZoom) : 0
              fillMode: Image.PreserveAspectFit
              asynchronous: true
              cache: true
              Text {
                visible: pageImage.status === Image.Error
                anchors.centerIn: parent
                width: parent.width * 0.8
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: "This page could not be read."
                color: root.readerDim
                font.pixelSize: 13
              }
            }
          }
        }
      }

      WheelHandler {
        acceptedModifiers: Qt.ControlModifier
        onWheel: (event) => root.setZoom(root.zoom * Math.exp(-event.angleDelta.y * 0.0022))
      }

      // Clicking the left/right third turns the page (only when nothing needs scrolling).
      MouseArea {
        anchors.fill: parent
        enabled: root.zoom === 1 && root.fit === "page"
        acceptedButtons: Qt.LeftButton
        onClicked: (mouse) => {
          const x = mouse.x / width
          if (x < 0.33) { if (root.rtl) root.forward(); else root.backward() }
          else if (x > 0.67) { if (root.rtl) root.backward(); else root.forward() }
        }
      }
    }

    ListView {
      id: strip
      anchors.fill: parent
      visible: root.layout === "scroll"
      model: root.count
      clip: true
      boundsBehavior: Flickable.StopAtBounds
      cacheBuffer: 2000
      delegate: Image {
        id: stripPage
        required property int index
        width: strip.width
        // A page is as tall as its picture once loaded; before that, a 2:3 placeholder keeps the
        // strip scrollable so the visible pages actually get requested.
        height: implicitHeight > 0 ? implicitHeight : width * 1.5
        source: root.reader.pageUrl(index)
        sourceSize.width: Math.ceil(width * root.dpr * root.renderZoom)
        fillMode: Image.PreserveAspectFit
        asynchronous: true
        cache: true
        Text {
          visible: stripPage.status === Image.Error
          anchors.centerIn: parent
          width: parent.width * 0.8
          horizontalAlignment: Text.AlignHCenter
          wrapMode: Text.Wrap
          text: "This page could not be read."
          color: root.readerDim
          font.pixelSize: 13
        }
      }
      onContentYChanged: {
        if (!visible || syncingScroll) return
        const i = indexAt(width / 2, contentY + height / 2)
        if (i >= 0 && i !== root.page) {
          syncingScroll = true
          root.page = i
          syncingScroll = false
        }
      }
    }
  }

  // ---- bottom: page slider
  Rectangle {
    id: foot
    anchors.left: parent.left
    anchors.right: parent.right
    anchors.bottom: parent.bottom
    height: 46
    color: readerBar

    Slider {
      id: pageSlider
      anchors.fill: parent
      anchors.leftMargin: 18
      anchors.rightMargin: 18
      from: 0
      to: Math.max(0, root.count - 1)
      value: root.at
      enabled: root.count > 1
      LayoutMirroring.enabled: root.rtl
      LayoutMirroring.childrenInherit: true
      onMoved: root.goTo(value)
    }
  }

  // ---- keyboard shortcuts (the same list as the Electron reader)
  Shortcut { sequence: "Escape"; enabled: root.visible; onActivated: root.closeReader() }
  Shortcut { sequence: "Left"; enabled: root.visible; onActivated: root.keyLeft() }
  Shortcut { sequence: "Right"; enabled: root.visible; onActivated: root.keyRight() }
  Shortcut { sequence: "Down"; enabled: root.visible; onActivated: root.keyDown() }
  Shortcut { sequence: "Up"; enabled: root.visible; onActivated: root.keyUp() }
  Shortcut { sequence: "Space"; enabled: root.visible; onActivated: root.keyDown() }
  Shortcut { sequence: "Shift+Space"; enabled: root.visible; onActivated: root.keyUp() }
  Shortcut { sequence: "PgDown"; enabled: root.visible; onActivated: root.keyDown() }
  Shortcut { sequence: "PgUp"; enabled: root.visible; onActivated: root.keyUp() }
  Shortcut { sequence: "Backspace"; enabled: root.visible; onActivated: root.keyUp() }
  Shortcut { sequence: "Home"; enabled: root.visible; onActivated: root.goTo(0) }
  Shortcut { sequence: "End"; enabled: root.visible; onActivated: root.goTo(root.count - 1) }
  Shortcut { sequence: "F"; enabled: root.visible; onActivated: root.toggleFullscreen() }
  Shortcut { sequence: "F11"; enabled: root.visible; onActivated: root.toggleFullscreen() }
  Shortcut { sequence: "D"; enabled: root.visible; onActivated: root.toggleDirection() }
  Shortcut { sequence: "Ctrl+="; enabled: root.visible; onActivated: root.zoomIn() }
  Shortcut { sequence: "Ctrl+-"; enabled: root.visible; onActivated: root.zoomOut() }
  Shortcut { sequence: "Ctrl+0"; enabled: root.visible; onActivated: root.setZoom(1) }

  Keys.onPressed: (event) => {
    if (event.key === Qt.Key_Plus || event.key === Qt.Key_Equal) { root.zoomIn(); event.accepted = true }
    else if (event.key === Qt.Key_Minus) { root.zoomOut(); event.accepted = true }
    else if (event.key === Qt.Key_0) { root.setZoom(1); event.accepted = true }
  }

  component BarButton: Rectangle {
    id: button
    property string label: ""
    property string tip: ""
    property color textColor: ThemeBridge.text
    signal clicked
    implicitWidth: buttonText.implicitWidth + 22
    implicitHeight: 30
    radius: 8
    color: area.containsMouse && button.enabled ? Qt.rgba(button.textColor.r, button.textColor.g, button.textColor.b, 0.12) : "transparent"
    RToolTip { shown: button.tip !== "" && area.containsMouse; text: button.tip; delay: 600 }
    Text {
      id: buttonText
      anchors.centerIn: parent
      text: button.label
      color: button.textColor
      font.pixelSize: 13
    }
    MouseArea {
      id: area
      anchors.fill: parent
      hoverEnabled: true
      cursorShape: Qt.PointingHandCursor
      enabled: button.enabled
      onClicked: button.clicked()
    }
  }
}
