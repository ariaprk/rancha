import QtQuick
import QtQuick.Controls
import QtQuick.Effects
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
  readonly property color readerBg: ThemeBridge.isDark ? "#0d1424" : "#d9e2f3"
  readonly property color readerBar: ThemeBridge.isDark ? Qt.rgba(16 / 255, 24 / 255, 42 / 255, 0.94)
                                                       : Qt.rgba(248 / 255, 251 / 255, 255 / 255, 0.95)
  readonly property color readerText: ThemeBridge.isDark ? "#e9eefb" : "#19233f"
  readonly property color readerDim: ThemeBridge.isDark ? "#98a7c9" : "#5b6887"
  readonly property color paper: ThemeBridge.isDark ? "#232d45" : "#f6f4ee"

  property int page: 0
  property real zoom: 1
  property bool miniPlayerOn: false  // Main: the mini player pill in the reader's top bar while it is on
  // The page is decoded/rendered at this size; it follows `zoom` after a short pause (so a PDF is
  // not re-rendered on every wheel tick), capped at 2x for pictures and 6x for PDFs.
  property real renderZoom: 1
  readonly property real wantedRenderZoom: Math.min(zoom, reader.format === "pdf" ? 6 : 2)
  property bool syncingScroll: false
  property real savedZoom: 1
  property bool barsHidden: false
  property int preFullscreenVisibility: Window.Windowed
  readonly property bool bookmarked: reader.bookmarks.indexOf(at) >= 0

  // `page` is the first page of the spread. In two-page mode the cover stays alone and the rest
  // are paired, exactly as in the tested core (rancha::reader_math).
  readonly property int at: currentSpreadStart()
  readonly property var shown: currentShown()
  function currentSpreadStart() {
    void reader.dimensionsVersion
    void SettingsBridge.readerCoverAlone
    return count > 0 ? reader.spreadStart(page, layout) : 0
  }
  function currentShown() {
    void reader.dimensionsVersion
    void SettingsBridge.readerCoverAlone
    if (count <= 0) return []
    return layout === "scroll" ? [page] : reader.pagesInSpread(at, count, layout)
  }
  readonly property var ordered: rtl ? shown.slice().reverse() : shown
  readonly property string pageText: count > 0 ? reader.pageLabel(shown, count) : ""

  Rectangle {
    anchors.fill: parent
    color: root.readerBg
  }

  function pageUrlP(index) {
    void reader.serial
    void reader.renderVersion
    // The version changes when a book finishes opening, so a picture that failed while the book
    // was still loading is requested again instead of staying blank until the page is turned.
    return reader.pageUrl(index) + "&v=" + reader.renderVersion
  }

  function startReading() {
    finishFlip()
    knownSizes = ({})
    targetSizes = ({})
    page = reader.startPage
    zoom = 1
    renderZoom = 1
    savedZoom = 1
    barsHidden = false
    preFullscreenVisibility = Window.window ? Window.window.visibility : Window.Windowed
    zoomSettle.stop()
    if (SettingsBridge.readerHideBars && isFullscreen) barHideTimer.restart()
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

  function restoreWindow() {
    const win = Window.window
    if (!win) return
    if (preFullscreenVisibility === Window.Maximized) win.showMaximized()
    else win.showNormal()
  }

  function closeReader() {
    finishFlip()
    save()
    if (isFullscreen && Window.window) restoreWindow()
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
    if (win.visibility === Window.FullScreen) {
      restoreWindow()
      barsHidden = false
    } else {
      preFullscreenVisibility = win.visibility
      win.showFullScreen()
      if (SettingsBridge.readerHideBars) barHideTimer.restart()
    }
  }
  function toggleDirection() {
    if (layout === "scroll") return
    finishFlip()
    reader.direction = rtl ? "ltr" : "rtl"
    saveTimer.restart()
  }
  function showBars() {
    barsHidden = false
    if (isFullscreen && SettingsBridge.readerHideBars && !marksPopup.visible && !pageSlider.pressed)
      barHideTimer.restart()
  }

  onVisibleChanged: if (visible) {
    startReading()
    forceActiveFocus()
  }
  onLayoutChanged: {
    finishFlip()
    knownSizes = ({})
    targetSizes = ({})
    if (layout === "scroll") {
      if (zoom > 1) savedZoom = zoom
      zoom = 1
      renderZoom = 1
    } else if (savedZoom > 1) {
      zoom = savedZoom
      savedZoom = 1
      renderZoom = wantedRenderZoom
    }
    zoomSettle.stop()
    saveTimer.restart()
    // Keep the reading position when switching between the page and strip layouts.
    Qt.callLater(function () {
      if (!visible || count <= 0) return
      if (layout === "scroll") strip.positionViewAtIndex(root.page, ListView.Beginning)
      else root.page = root.reader.spreadStart(root.page, layout)
    })
  }
  onFitChanged: {
    finishFlip()
    knownSizes = ({})
    targetSizes = ({})
    renderZoom = wantedRenderZoom
    zoomSettle.stop()
    saveTimer.restart()
  }
  onIsFullscreenChanged: {
    barsHidden = false
    if (isFullscreen && SettingsBridge.readerHideBars) barHideTimer.restart()
    else barHideTimer.stop()
  }
  onZoomChanged: zoomSettle.restart()
  onRtlChanged: finishFlip()
  onAtChanged: {
    if (!visible) return
    if (zoom > 1) {
      // A new page starts at its top-left corner (top-right in manga), as in the Electron reader.
      flick.contentY = 0
      flick.contentX = rtl ? Math.max(0, flick.contentWidth - flick.width) : 0
    } else if (fit === "width") {
      flick.contentY = 0   // fit-width pages start at their top when the page changes
      flick.contentX = 0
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

  HoverHandler {
    id: readerHover
    onPointChanged: {
      if (!root.visible) return
      root.showBars()
    }
  }

  Timer {
    id: barHideTimer
    interval: 3200
    onTriggered: {
      if (!root.isFullscreen || !SettingsBridge.readerHideBars || marksPopup.visible || pageSlider.pressed)
        return
      const y = readerHover.point.position.y
      if (readerHover.hovered && (y < 56 || y > root.height - 52)) {
        barHideTimer.restart()
        return
      }
      if (readerHover.hovered && !root.barsHidden) {
        // Keep the bars up while the pointer is resting on them.
        barHideTimer.restart()
        return
      }
      root.barsHidden = true
    }
  }

  Timer {
    id: zoomSettle
    interval: 180
    onTriggered: root.renderZoom = root.wantedRenderZoom
  }

  // ---- the page-turn effect ----------------------------------------------------------------
  // Port of lib/pageFlip.ts, now covering the single-page layout, both fit modes and zoom as well.
  // The new pages are loaded and measured before the turn starts (the spreads next to the current
  // one are kept ready in the background), so the leaf never shows a blank picture or a different
  // page size. One leaf swings around the book's spine: its front is the page being lifted and its
  // back is either the page that lands on the other side or blank paper (a lone page, a cover or a
  // wide scan peels away and fades). Every rectangle comes from the pages actually on screen.
  // The mouse can grab a half of the stage and drag the leaf; a click on the other side while the
  // leaf is moving sends it back from where it is.
  readonly property string turnEffect: SettingsBridge.readerPageTurn
  readonly property bool effectsOn: SettingsBridge.readerPageTurnEffects
  readonly property bool flipPossible: !still && turnEffect !== "off" && (layout === "double" || layout === "single")
  readonly property int turnMs: {
    let ms = turnEffect === "subtle" ? 380 : (ThemeBridge.motion === "subtle" ? 440 : 650)
    if (SettingsBridge.readerPageTurnSpeed === "slow") ms = Math.round(ms * 1.4)
    else if (SettingsBridge.readerPageTurnSpeed === "fast") ms = Math.round(ms * 0.62)
    return ms
  }
  // Clicks and drags only where the page does not need to scroll under the pointer.
  readonly property bool pointerTurns: zoom === 1 && layout !== "scroll"
                                       && (fit === "page" || (fit === "width" && flick.contentHeight <= flick.height + 1))
  readonly property bool canBlur: GraphicsInfo.api !== GraphicsInfo.Software
                                  && GraphicsInfo.api !== GraphicsInfo.Null && GraphicsInfo.api !== GraphicsInfo.Unknown
  readonly property real blurAmount: flipOverlay.visible && effectsOn && canBlur
      ? Math.min(1, 0.9 * Math.pow(Math.sin(Math.PI * flipOverlay.clampedT), 2)) : 0

  // The size each page will be drawn at (zoom 1, logical stage pixels), kept for the pages of the
  // spreads beside the current one so a turn can start at once without waiting for a decode.
  property var knownSizes: ({})
  // A turn whose new pages were not measured yet, and the pages it is loading.
  property var pendingTurn: null
  property var targetSizes: ({})
  property var flipTargetPages: []
  property int flipOriginAt: -1
  property int flipTargetAt: -1
  property string pointerMode: "none"   // none | plain | drag | active
  property bool pointerPrepared: false
  property bool dragMoved: false
  property real pointerStartT: 0
  property real dragPressX: 0
  property real dragPressY: 0
  property real dragVelocity: 0
  property real dragLastTime: 0

  function smoothstep(a, b, x) {
    if (x <= a) return 0
    if (x >= b) return 1
    const s = (x - a) / (b - a)
    return s * s * (3 - 2 * s)
  }

  function noteSize(page, w, h) {
    if (!(w >= 2 && h >= 2)) return
    const prev = knownSizes[page]
    if (prev && Math.abs(prev.w - w) < 1.2 && Math.abs(prev.h - h) < 1.2) return
    const next = Object.assign({}, knownSizes)
    next[page] = { w: w, h: h }
    knownSizes = next
  }

  function sizeOf(page) {
    if (targetSizes[page]) return targetSizes[page]
    return knownSizes[page] || null
  }

  function stageSizeChanged() {
    finishFlip()
    knownSizes = ({})
    targetSizes = ({})
  }

  function orderedFor(start) {
    const pages = reader.pagesInSpread(start, count, layout)
    return rtl ? pages.slice().reverse() : pages
  }

  // Where the pages of the target spread will sit, in stage coordinates. The same rules as the
  // spreadRow delegates: two pages meet at the spine, a lone page is centred; fit-width pages sit
  // at the top of the spread; zoom and the scroll offset applied.
  function targetRectsFor(pages) {
    const n = pages.length
    if (n < 1) return null
    const slotWidth = stage.width / Math.max(1, n)
    const z = zoom
    const offX = zoom > 1 && rtl ? Math.max(0, stage.width * zoom - stage.width) : 0
    const rects = {}
    for (let i = 0; i < n; ++i) {
      const page = pages[i]
      const size = sizeOf(page)
      if (!size) return null
      let x
      if (n < 2) x = (stage.width - size.w) / 2
      else x = i * slotWidth + (i === 0 ? slotWidth - size.w : 0)
      const y = fit === "page" ? (stage.height - size.h) / 2 : 0
      rects[page] = { x: x * z - offX, y: y * z, w: size.w * z, h: size.h * z }
    }
    return rects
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
      const paintedY = (item.height - item.paintedHeight) / 2
      const p0 = item.mapToItem(stage, paintedX, paintedY)
      const p1 = item.mapToItem(stage, paintedX + item.paintedWidth, paintedY + item.paintedHeight)
      rects[item.modelData] = { x: p0.x, y: p0.y, w: p1.x - p0.x, h: p1.y - p0.y }
    }
    for (let i = 0; i < shown.length; ++i) if (!rects[shown[i]]) return null
    return rects
  }

  // Starts a turn to the spread that begins at `target`. With animate false the overlay is placed at
  // the start of the turn and left there for the mouse to drag. Returns true when the overlay is up.
  function startTurn(target, animate) {
    const start = reader.spreadStart(reader.clampPage(target, count), layout)
    if (start === at) return false
    const oldOrdered = ordered.slice()
    const targetOrdered = orderedFor(start)
    const oldRects = currentRects()
    if (!flipPossible || !oldRects || oldOrdered.length > 2 || !oldOrdered.length || !targetOrdered.length
        || Math.abs(start - at) > 2) {
      if (animate) applyTurn(start)
      return false
    }
    const turn = { target: start, forward: start > at, oldOrdered: oldOrdered, targetOrdered: targetOrdered,
                   oldRects: oldRects, animate: animate, originAt: at }
    const rects = targetRectsFor(targetOrdered)
    if (rects) {
      beginFlip(turn, rects)
      return true
    }
    if (!animate) return false
    pendingTurn = turn
    targetSizes = ({})
    flipTargetPages = targetOrdered.slice()
    preloadTimer.restart()
    return false
  }

  function maybeBeginFlip() {
    const turn = pendingTurn
    if (!turn || flipOverlay.visible) return
    const rects = targetRectsFor(turn.targetOrdered)
    if (!rects) return
    beginFlip(turn, rects)
  }

  function flipStartT() { return flipOverlay.forwardTurn ? 0 : 1 }
  function flipEndT() { return flipOverlay.forwardTurn ? 1 : 0 }

  function beginFlip(turn, targetRects) {
    pendingTurn = null
    preloadTimer.stop()
    const forward = turn.forward
    const oldOrdered = turn.oldOrdered, newOrdered = turn.targetOrdered
    const oldRects = turn.oldRects, newRects = targetRects
    const oldPair = oldOrdered.length === 2
    const newPair = newOrdered.length === 2
    const oldCount = oldPair ? 2 : 1
    const newCount = newPair ? 2 : 1
    // ordered[] is always left slot first, right slot second (RTL reverses it); the leaf turns on
    // the right slot for LTR and on the left slot for RTL, the other slot stays put.
    const oldStayPage = oldPair ? (rtl ? oldOrdered[1] : oldOrdered[0]) : -1
    const oldTurnPage = oldPair ? (rtl ? oldOrdered[0] : oldOrdered[1]) : oldOrdered[0]
    const newStayPage = newPair ? (rtl ? newOrdered[1] : newOrdered[0]) : -1
    const newTurnPage = newPair ? (rtl ? newOrdered[0] : newOrdered[1]) : newOrdered[0]
    const oldStayRect = oldPair ? oldRects[oldStayPage] : null
    const oldTurnRect = oldRects[oldTurnPage]
    const newStayRect = newPair ? newRects[newStayPage] : null
    const newTurnRect = newRects[newTurnPage]
    if (!oldTurnRect || !newTurnRect) { applyTurn(turn.target); return }
    // The hinge is the spine for a pair page, the binding edge for a lone page.
    const hinge = (rect) => (rtl ? rect.x + rect.w : rect.x)
    const mirrored = (rect, spineX) => ({ x: rtl ? spineX : spineX - rect.w, y: rect.y, w: rect.w, h: rect.h })
    const o = { front: -1, back: -1, leafBlank: true, turnRect: null, stayRect: null,
                stayInfo: null, turnInfo: null, overInfo: null, static1: null, static2: null,
                staticFade: false, forwardTurn: forward }
    if (forward) {
      if (oldPair && newPair) {
        // The right page lifts; its back is the new left page and lands on the other slot.
        o.front = oldTurnPage; o.back = newStayPage; o.leafBlank = false
        o.turnRect = oldTurnRect; o.stayRect = newStayRect
        o.stayInfo = { page: newStayPage, rect: newStayRect, from: oldStayRect, to: newStayRect, count: newCount }
        o.turnInfo = { page: newTurnPage, rect: newTurnRect, from: oldTurnRect, to: newTurnRect, count: newCount }
        o.static1 = { page: oldStayPage, rect: oldStayRect, from: oldStayRect, to: newStayRect, count: oldCount }
      } else if (!oldPair && !newPair) {
        // A lone page peels away over blank paper; the next lone page is underneath.
        o.front = oldTurnPage; o.leafBlank = true
        o.turnRect = oldTurnRect; o.stayRect = mirrored(oldTurnRect, hinge(oldTurnRect))
        o.turnInfo = { page: newTurnPage, rect: newTurnRect, from: oldTurnRect, to: newTurnRect, count: newCount }
      } else if (!oldPair && newPair) {
        // A lone page (cover or wide scan) peels away; the next pair is revealed underneath.
        o.front = oldTurnPage; o.leafBlank = true
        o.turnRect = oldTurnRect; o.stayRect = mirrored(oldTurnRect, hinge(oldTurnRect))
        o.stayInfo = { page: newStayPage, rect: newStayRect, from: oldTurnRect, to: newStayRect, count: newCount }
        o.turnInfo = { page: newTurnPage, rect: newTurnRect, from: oldTurnRect, to: newTurnRect, count: newCount }
      } else {
        // A pair to a lone page (last page, or a wide scan): the right page turns over with blank
        // paper while the next lone page is revealed under it; the old left page fades away.
        o.front = oldTurnPage; o.leafBlank = true
        o.turnRect = oldTurnRect; o.stayRect = oldStayRect ? oldStayRect : mirrored(oldTurnRect, hinge(oldTurnRect))
        o.overInfo = { page: newTurnPage, rect: newTurnRect, from: oldTurnRect, to: newTurnRect, count: newCount }
        if (oldStayRect) {
          o.static1 = { page: oldStayPage, rect: oldStayRect, from: oldStayRect, to: oldStayRect, count: oldCount }
          o.staticFade = true
        }
      }
    } else {
      if (oldPair && newPair) {
        // A page comes back from the left slot; its front is the new right page, its back the old left.
        o.front = newTurnPage; o.back = oldStayPage; o.leafBlank = false
        o.turnRect = newTurnRect; o.stayRect = oldStayRect
        o.stayInfo = { page: newStayPage, rect: newStayRect, from: oldStayRect, to: newStayRect, count: newCount }
        o.turnInfo = { page: newTurnPage, rect: newTurnRect, from: oldTurnRect, to: newTurnRect, count: newCount }
        o.static1 = { page: oldTurnPage, rect: oldTurnRect, from: oldTurnRect, to: newTurnRect, count: oldCount }
      } else if (!oldPair && !newPair) {
        // The previous lone page lands over the current one, which fades away underneath.
        o.front = newTurnPage; o.leafBlank = true
        o.turnRect = newTurnRect; o.stayRect = mirrored(newTurnRect, hinge(newTurnRect))
        o.static1 = { page: oldTurnPage, rect: oldTurnRect, from: oldTurnRect, to: oldTurnRect, count: oldCount }
        o.staticFade = true
      } else if (!oldPair && newPair) {
        // A lone page gives way to the previous pair: the new right page comes in from the left,
        // the new left page is revealed on the stay side.
        o.front = newTurnPage; o.leafBlank = true
        o.turnRect = newTurnRect; o.stayRect = mirrored(newTurnRect, hinge(newTurnRect))
        o.stayInfo = { page: newStayPage, rect: newStayRect, from: oldTurnRect, to: newStayRect, count: newCount }
        o.turnInfo = { page: newTurnPage, rect: newTurnRect, from: oldTurnRect, to: newTurnRect, count: newCount }
        o.static1 = { page: oldTurnPage, rect: oldTurnRect, from: oldTurnRect, to: oldTurnRect, count: oldCount }
        o.staticFade = true
      } else {
        // A pair comes back before a lone page: the lone page lands over both old pages, which fade.
        o.front = newTurnPage; o.leafBlank = true
        o.turnRect = newTurnRect; o.stayRect = mirrored(newTurnRect, hinge(newTurnRect))
        o.static1 = { page: oldStayPage, rect: oldStayRect, from: oldStayRect, to: oldStayRect, count: oldCount }
        o.static2 = { page: oldTurnPage, rect: oldTurnRect, from: oldTurnRect, to: oldTurnRect, count: oldCount }
        o.staticFade = true
      }
    }
    flipOverlay.frontPage = o.front
    flipOverlay.backPage = o.back
    flipOverlay.frontCount = forward ? oldCount : newCount
    flipOverlay.backCount = forward ? newCount : oldCount
    flipOverlay.leafBlank = o.leafBlank
    flipOverlay.turnRect = o.turnRect
    flipOverlay.stayRect = o.stayRect
    flipOverlay.stayInfo = o.stayInfo
    flipOverlay.turnInfo = o.turnInfo
    flipOverlay.overInfo = o.overInfo
    flipOverlay.static1 = o.static1
    flipOverlay.static2 = o.static2
    flipOverlay.staticFade = o.staticFade
    flipOverlay.forwardTurn = forward
    flipOverlay.t = flipStartT()
    flipOverlay.visible = true
    flipOriginAt = turn.originAt
    flipTargetAt = turn.target
    root.page = turn.target        // its pages are already loaded, so the new spread is ready underneath
    if (turn.animate) animateFullTurn()
  }

  function animateFullTurn() {
    flipAnim.action = "commit"
    flipAnim.easing.type = Easing.InOutSine
    flipAnim.from = flipStartT()
    flipAnim.to = flipEndT()
    flipAnim.duration = turnMs
    flipOverlay.t = flipAnim.from
    flipAnim.restart()
  }

  function commitFlip(withSound) {
    if (!flipOverlay.visible) return
    if (withSound !== false) SoundBridge.play("page")
    const to = flipEndT()
    const from = flipOverlay.t
    const remaining = Math.abs(to - from)
    if (remaining < 0.002) { finishFlip(); return }
    flipAnim.action = "commit"
    flipAnim.easing.type = Easing.OutCubic
    flipAnim.from = from
    flipAnim.to = to
    flipAnim.duration = Math.max(150, Math.round(turnMs * remaining))
    flipAnim.restart()
  }

  // Sends the leaf back to where it started, then puts the original spread back.
  function cancelFlip() {
    if (!flipOverlay.visible) return
    const to = flipStartT()
    const from = flipOverlay.t
    const remaining = Math.abs(to - from)
    if (remaining < 0.002) { restoreOrigin(); return }
    flipAnim.action = "cancel"
    flipAnim.easing.type = Easing.OutCubic
    flipAnim.from = from
    flipAnim.to = to
    flipAnim.duration = Math.max(130, Math.round(turnMs * 0.7 * remaining))
    flipAnim.restart()
  }

  function restoreOrigin() {
    if (flipAnim.running) flipAnim.stop()
    const origin = flipOriginAt
    flipOverlay.visible = false
    pendingTurn = null
    flipTargetPages = []
    preloadTimer.stop()
    flipOriginAt = -1
    flipTargetAt = -1
    pointerMode = "none"
    pointerPrepared = false
    dragMoved = false
    if (origin >= 0 && page !== origin) page = origin
  }

  function turnTo(target) {
    if (count <= 0) return
    const start = reader.spreadStart(reader.clampPage(target, count), layout)
    if (start === at) return
    if (flipOverlay.visible) {
      if (start === flipOriginAt) { cancelFlip(); return }   // opposite side while turning: send it back
      if (start === flipTargetAt) return
      finishFlip()                                            // somewhere else: end this turn at once
    }
    SoundBridge.play("page")
    if (flipPossible && Math.abs(start - at) <= 2) startTurn(start, true)
    else applyTurn(start)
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
    flipOriginAt = -1
    flipTargetAt = -1
    pointerMode = "none"
    pointerPrepared = false
    dragMoved = false
  }

  function clickAction(xNorm) {
    if (xNorm < 0.33) return rtl ? "forward" : "backward"
    if (xNorm > 0.67) return rtl ? "backward" : "forward"
    return ""
  }

  function pointerPressed(mouse) {
    pointerMode = "none"
    pointerPrepared = false
    dragMoved = false
    dragPressX = mouse.x
    dragPressY = mouse.y
    dragVelocity = 0
    dragLastTime = Date.now()
    if (!flipPossible) { pointerMode = "plain"; return }
    if (flipOverlay.visible) { pointerMode = "active"; return }
    // Grab the leaf on the half of the stage the mouse went down on (the turn side of the book).
    const forwardSide = rtl ? mouse.x < stage.width / 2 : mouse.x > stage.width / 2
    const target = forwardSide ? reader.nextStart(at, count, layout) : reader.prevStart(at, layout)
    if (target === at) { pointerMode = "plain"; return }
    if (startTurn(target, false)) {
      pointerMode = "drag"
      pointerPrepared = true
      pointerStartT = flipStartT()
    } else {
      pointerMode = "plain"
    }
  }

  function pointerMoved(mouse) {
    const dx = mouse.x - dragPressX
    const dy = mouse.y - dragPressY
    if (!dragMoved && dx * dx + dy * dy > 36) dragMoved = true
    if (pointerMode !== "drag" || !pointerPrepared || !dragMoved) return
    const rect = flipOverlay.turnRect
    if (!rect || rect.w <= 0) return
    const dir = rtl ? -1 : 1
    // The held corner travels 2 page widths while the leaf turns once, so the mouse position maps
    // straight to t (the same path the shader's held corner follows).
    const nt = Math.max(0, Math.min(1, pointerStartT - dir * dx / (2 * rect.w)))
    const now = Date.now()
    const dt = Math.max(1, now - dragLastTime)
    const vel = (nt - flipOverlay.t) / (dt / 1000)
    dragVelocity = dragVelocity * 0.45 + vel * 0.55
    dragLastTime = now
    flipOverlay.t = nt
  }

  function pointerReleased(mouse) {
    const mode = pointerMode
    pointerMode = "none"
    if (mode === "plain") {
      if (!dragMoved) {
        const act = clickAction(mouse.x / Math.max(1, stage.width))
        if (act === "forward") forward()
        else if (act === "backward") backward()
      }
      return
    }
    if (mode === "active") {
      // A turn was already moving: the same side finishes it quickly, the other side reverses it.
      if (!dragMoved) activeClick(mouse.x / Math.max(1, stage.width))
      return
    }
    if (mode !== "drag" || !pointerPrepared) return
    pointerPrepared = false
    if (!dragMoved) {
      const act = clickAction(mouse.x / Math.max(1, stage.width))
      const sameSide = (act === "forward" && flipOverlay.forwardTurn)
                    || (act === "backward" && !flipOverlay.forwardTurn)
      if (sameSide) commitFlip(true)
      else restoreOrigin()   // the middle third or the other side: the page was only prepared
      return
    }
    const forward = flipOverlay.forwardTurn
    const t = flipOverlay.t
    const progress = forward ? t : 1 - t
    const speed = forward ? dragVelocity : -dragVelocity
    if (progress > 0.35 || speed > 0.65) commitFlip(true)   // let go past the middle, or flicked on
    else cancelFlip()
  }

  function pointerCanceled() {
    if (pointerMode === "drag" && pointerPrepared) {
      pointerPrepared = false
      restoreOrigin()
    }
    pointerMode = "none"
  }

  function activeClick(xNorm) {
    const act = clickAction(xNorm)
    if (!act) return
    const wantForward = act === "forward"
    if (wantForward === flipOverlay.forwardTurn) commitFlip(false)
    else cancelFlip()
  }

  // The spreads next to the one on screen, loaded off-screen so a turn can start without waiting.
  readonly property var preloadPages: {
    if (!reader.active || count <= 0 || layout === "scroll" || zoom !== 1 || !flipPossible || renderZoom !== 1) return []
    const out = []
    const seen = {}
    const add = (start) => {
      if (start < 0 || start >= count) return
      const pages = orderedFor(start)
      for (let i = 0; i < pages.length; ++i) {
        const page = pages[i]
        if (seen[page]) continue
        seen[page] = true
        out.push({ page: page, slotWidth: stage.width / Math.max(1, pages.length) })
      }
    }
    const next = reader.nextStart(at, count, layout)
    if (next !== at) add(next)
    const prev = reader.prevStart(at, layout)
    if (prev !== at) add(prev)
    return out
  }

  Item {
    id: neighborPreload
    visible: false
    Repeater {
      model: root.preloadPages
      delegate: Image {
        required property var modelData
        width: modelData.slotWidth
        height: root.fit === "page" ? stage.height : implicitHeight
        source: root.pageUrlP(modelData.page)
        sourceSize.width: Math.ceil(width * root.dpr)
        sourceSize.height: root.fit === "page" ? Math.ceil(height * root.dpr) : 0
        fillMode: Image.PreserveAspectFit
        asynchronous: true
        cache: true
        onStatusChanged: if (status === Image.Ready) root.noteSize(modelData.page, paintedWidth, paintedHeight)
      }
    }
  }

  // The pages of the pending turn, loaded off-screen so the leaf never shows a blank picture.
  Item {
    id: flipPreload
    visible: false
    Repeater {
      model: root.flipTargetPages
      delegate: Image {
        required property var modelData
        width: stage.width / Math.max(1, root.flipTargetPages.length)
        height: root.fit === "page" ? stage.height : implicitHeight
        source: root.pageUrlP(modelData)
        sourceSize.width: Math.ceil(width * root.dpr)
        sourceSize.height: root.fit === "page" ? Math.ceil(height * root.dpr) : 0
        fillMode: Image.PreserveAspectFit
        asynchronous: true
        cache: true
        onStatusChanged: {
          if (status !== Image.Ready || paintedWidth < 2 || paintedHeight < 2) return
          root.noteSize(modelData, paintedWidth, paintedHeight)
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
    property int frontPage: -1
    property int backPage: -1
    property int frontCount: 1       // how many pages the front/back page's spread has (for the image request)
    property int backCount: 1
    property bool leafBlank: true    // true: the back of the leaf is blank paper (fades out at the end)
    property var turnRect: null      // where the leaf rests at t = 0 (its front)
    property var stayRect: null      // where the leaf rests at t = 1 (its back)
    property var stayInfo: null      // a revealed page: { page, rect, from, to, count }
    property var turnInfo: null
    property var overInfo: null
    property var static1: null       // an old page that stays put: { page, rect, from, to, count }
    property var static2: null
    property bool staticFade: false
    property bool forwardTurn: true
    property real t: 0               // how far the leaf is turned: 0 = on its own side, 1 = turned over
    readonly property real clampedT: Math.max(0, Math.min(1, t))
    // 0 while the old spread is fully on screen, 1 once the new spread is (follows the animation).
    readonly property real pass: forwardTurn ? clampedT : 1 - clampedT
    readonly property real staticOpacity: staticFade ? 1 - root.smoothstep(0.68, 0.96, pass) : 1
    readonly property real leafOpacity: leafBlank ? 1 - root.smoothstep(0.68, 0.98, clampedT) : 1
    readonly property var sheet: turnRect && stayRect ? lerpRect(turnRect, stayRect, clampedT) : null

    function lerpRect(a, b, s) {
      if (!a || !b) return { x: 0, y: 0, w: 0, h: 0 }
      return { x: a.x + (b.x - a.x) * s, y: a.y + (b.y - a.y) * s,
               w: a.w + (b.w - a.w) * s, h: a.h + (b.h - a.h) * s }
    }

    // Opaque backdrop: the real spread underneath already holds the new pages (so the turn is instant
    // if the effect is interrupted); the overlay composes the whole picture by itself until it ends.
    Rectangle {
      anchors.fill: parent
      color: root.readerBg
    }

    // The new pages at their real places, clipped to masks that start at the old page rectangles and
    // grow with the turn: nothing of the incoming spread peeks out before the leaf has moved, and
    // nothing jumps in at the end either. Pages whose size differs settle into their own rectangle
    // while the leaf turns instead of sticking out or being letterboxed.
    PageClip {
      id: stayReveal
      info: flipOverlay.stayInfo
      passValue: flipOverlay.pass
      url: flipOverlay.stayInfo && flipOverlay.stayInfo.page >= 0 ? root.pageUrlP(flipOverlay.stayInfo.page) : ""
      slotWidth: stage.width / Math.max(1, flipOverlay.stayInfo ? flipOverlay.stayInfo.count : 1)
      boxHeight: stage.height
      fitPage: root.fit === "page"
      pixelRatio: root.dpr
      renderScale: root.renderZoom
      blurAmount: root.blurAmount
    }
    PageClip {
      id: turnReveal
      info: flipOverlay.turnInfo
      passValue: flipOverlay.pass
      url: flipOverlay.turnInfo && flipOverlay.turnInfo.page >= 0 ? root.pageUrlP(flipOverlay.turnInfo.page) : ""
      slotWidth: stage.width / Math.max(1, flipOverlay.turnInfo ? flipOverlay.turnInfo.count : 1)
      boxHeight: stage.height
      fitPage: root.fit === "page"
      pixelRatio: root.dpr
      renderScale: root.renderZoom
      blurAmount: root.blurAmount
    }
    // A lone new page revealed under the old stay page (the pair-to-lone turn); the old page
    // stays opaque above it until the end, then fades to uncover the new page.
    PageClip {
      id: overReveal
      info: flipOverlay.overInfo
      passValue: flipOverlay.pass
      url: flipOverlay.overInfo && flipOverlay.overInfo.page >= 0 ? root.pageUrlP(flipOverlay.overInfo.page) : ""
      slotWidth: stage.width / Math.max(1, flipOverlay.overInfo ? flipOverlay.overInfo.count : 1)
      boxHeight: stage.height
      fitPage: root.fit === "page"
      pixelRatio: root.dpr
      renderScale: root.renderZoom
      blurAmount: root.blurAmount
    }
    // The old page(s) that stay put (or fade away under a lone page arriving), above the reveals
    // below them, so a new page on the same side only shows as the leaf uncovers it.
    PageClip {
      id: staticClip1
      info: flipOverlay.static1
      passValue: flipOverlay.pass
      url: flipOverlay.static1 && flipOverlay.static1.page >= 0 ? root.pageUrlP(flipOverlay.static1.page) : ""
      slotWidth: stage.width / Math.max(1, flipOverlay.static1 ? flipOverlay.static1.count : 1)
      boxHeight: stage.height
      fitPage: root.fit === "page"
      pixelRatio: root.dpr
      renderScale: root.renderZoom
      fadeOpacity: flipOverlay.staticOpacity
    }
    PageClip {
      id: staticClip2
      info: flipOverlay.static2
      passValue: flipOverlay.pass
      url: flipOverlay.static2 && flipOverlay.static2.page >= 0 ? root.pageUrlP(flipOverlay.static2.page) : ""
      slotWidth: stage.width / Math.max(1, flipOverlay.static2 ? flipOverlay.static2.count : 1)
      boxHeight: stage.height
      fitPage: root.fit === "page"
      pixelRatio: root.dpr
      renderScale: root.renderZoom
      fadeOpacity: flipOverlay.staticOpacity
    }

    // The two faces of the swinging leaf, only used as pictures for the curl shader: front is the old turn page
    // (forward) or the new one (backward), back is the page that lands on the other side. Each is drawn at the
    // size of the place it rests at, so the shader maps it onto the sheet without bars.
    Image {
      id: frontImg
      visible: false
      layer.enabled: true
      width: flipOverlay.turnRect ? Math.max(1, flipOverlay.turnRect.w) : 1
      height: flipOverlay.turnRect ? Math.max(1, flipOverlay.turnRect.h) : 1
      source: flipOverlay.frontPage >= 0 ? root.pageUrlP(flipOverlay.frontPage) : ""
      sourceSize.width: Math.ceil((stage.width / Math.max(1, flipOverlay.frontCount)) * root.dpr * root.renderZoom)
      sourceSize.height: root.fit === "page" ? Math.ceil(stage.height * root.dpr * root.renderZoom) : 0
      fillMode: Image.PreserveAspectFit
      asynchronous: true
      cache: true
    }
    Image {
      id: backImg
      visible: false
      layer.enabled: true
      width: flipOverlay.stayRect ? Math.max(1, flipOverlay.stayRect.w) : 1
      height: flipOverlay.stayRect ? Math.max(1, flipOverlay.stayRect.h) : 1
      source: flipOverlay.backPage >= 0 ? root.pageUrlP(flipOverlay.backPage) : ""
      sourceSize.width: Math.ceil((stage.width / Math.max(1, flipOverlay.backCount)) * root.dpr * root.renderZoom)
      sourceSize.height: root.fit === "page" ? Math.ceil(stage.height * root.dpr * root.renderZoom) : 0
      fillMode: Image.PreserveAspectFit
      asynchronous: true
      cache: true
    }

    // The leaf, curled by shaders/pagecurl.frag. The item is two pages wide (the back of the leaf lands on the
    // other side of the spine) and taller than the page (a lifted corner goes above or below it); it is sized
    // for the larger of the two places the leaf rests at, since the sheet itself may grow or shrink while it
    // turns. The held corner is the outer bottom corner; its path (the finger) comes from t, so the mouse drag
    // drives the same shader.
    ShaderEffect {
      id: curl
      readonly property var turnR: flipOverlay.turnRect
      readonly property var stayR: flipOverlay.stayRect
      readonly property var sh: flipOverlay.sheet
      readonly property real sw: sh && sh.w > 0 ? sh.w : 1
      readonly property real shh: sh && sh.h > 0 ? sh.h : 1
      visible: flipOverlay.turnRect !== null && flipOverlay.stayRect !== null
      opacity: flipOverlay.leafOpacity
      readonly property real spineX: turnR ? (root.rtl ? turnR.x + turnR.w : turnR.x) : 0
      readonly property real maxW: Math.max(turnR ? turnR.w : 1, stayR ? stayR.w : 1)
      readonly property real margin: 0.35 * maxW
      readonly property real areaTop: Math.min(turnR ? turnR.y : 0, stayR ? stayR.y : 0)
      readonly property real areaBottom: Math.max(turnR ? turnR.y + turnR.h : 0, stayR ? stayR.y + stayR.h : 0)
      readonly property real prog: Math.max(0, Math.min(1, flipOverlay.t))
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
      property real effects: root.effectsOn ? 1 : 0
      property color paper: root.paper
      fragmentShader: "qrc:/shaders/pagecurl.frag.qsb"
    }
  }

  NumberAnimation {
    id: flipAnim
    target: flipOverlay
    property: "t"
    property string action: "commit"   // commit: stay on the new spread; cancel: go back to the old one
    easing.type: Easing.InOutSine
    onFinished: {
      if (action === "cancel") root.restoreOrigin()
      else root.finishFlip()
    }
  }

  // ---- top bar (title, page counter, layout, fit, zoom, direction, full screen, window buttons)
  Rectangle {
    id: bar
    anchors.left: parent.left
    anchors.right: parent.right
    anchors.top: parent.top
    height: 52
    z: 40
    opacity: root.barsHidden ? 0 : 1
    enabled: !root.barsHidden
    Behavior on opacity { NumberAnimation { duration: ThemeBridge.fastMs } }
    color: readerBar

    DragArea { anchors.fill: parent }

    WindowControls {
      id: windowButtons
      anchors.right: parent.right
      anchors.rightMargin: 8
      anchors.verticalCenter: parent.verticalCenter
    }

    MiniPlayer {
      id: miniPill
      anchors.right: windowButtons.left
      anchors.rightMargin: 8
      anchors.verticalCenter: parent.verticalCenter
      open: root.miniPlayerOn
    }

    RowLayout {
      anchors.left: parent.left
      anchors.right: root.miniPlayerOn ? miniPill.left : windowButtons.left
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
        label: root.bookmarked ? "★" : "☆"
        tip: root.bookmarked ? "Remove bookmark from this page" : "Bookmark this page"
        textColor: root.readerText
        onClicked: root.reader.toggleBookmark(root.at)
      }
      BarButton {
        label: "Marks"
        tip: "Bookmarks" + (root.reader.bookmarks.length > 0 ? " (" + root.reader.bookmarks.length + ")" : "")
        textColor: root.readerText
        onClicked: root.openMarks(false)
      }
      BarButton {
        visible: root.reader.chapters.length > 1
        label: "Chapters"
        tip: "Jump to a chapter"
        textColor: root.readerText
        onClicked: root.openMarks(true)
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
    anchors.top: root.barsHidden ? parent.top : bar.bottom
    anchors.bottom: root.barsHidden ? parent.bottom : foot.top
    anchors.margins: 4   // a small gap, so a page never looks like it slides under a bar
    clip: true
    onWidthChanged: root.stageSizeChanged()
    onHeightChanged: root.stageSizeChanged()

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
              source: root.pageUrlP(modelData)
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
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
        acceptedModifiers: Qt.ControlModifier
        onWheel: (event) => root.setZoom(root.zoom * Math.exp(-event.angleDelta.y * 0.0022))
      }
      // Plain wheel/Shift+wheel scrolls smoothly; Ctrl+wheel stays with the zoom handler above.
      SmoothWheel {
        flickable: flick
        enabled: flick.interactive
      }

      // Clicking the left/right third turns the page; pressing and dragging turns the leaf by hand.
      // Only where the page does not need to scroll under the pointer (zoom 1, fit page or a fit-width
      // page that fits the stage).
      MouseArea {
        anchors.fill: parent
        enabled: root.pointerTurns
        acceptedButtons: Qt.LeftButton
        onPressed: (mouse) => root.pointerPressed(mouse)
        onPositionChanged: (mouse) => root.pointerMoved(mouse)
        onReleased: (mouse) => root.pointerReleased(mouse)
        onCanceled: root.pointerCanceled()
      }
    }

    ListView {
      id: strip
      anchors.fill: parent
      visible: root.layout === "scroll"
      model: root.count
      clip: true
      boundsBehavior: Flickable.StopAtBounds
      cacheBuffer: Math.max(3000, height * 2)
      delegate: Image {
        id: stripPage
        required property int index
        width: strip.width
        // A page is as tall as its picture once loaded; before that, a 2:3 placeholder keeps the
        // strip scrollable so the visible pages actually get requested.
        height: implicitHeight > 0 ? implicitHeight : width * 1.5
        source: root.pageUrlP(index)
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
      SmoothWheel { flickable: strip }
    }
  }

  // ---- bottom: page slider
  Rectangle {
    id: foot
    anchors.left: parent.left
    anchors.right: parent.right
    anchors.bottom: parent.bottom
    height: 46
    z: 40
    opacity: root.barsHidden ? 0 : 1
    enabled: !root.barsHidden
    Behavior on opacity { NumberAnimation { duration: ThemeBridge.fastMs } }
    color: readerBar

    RSlider {
      id: pageSlider
      anchors.fill: parent
      anchors.leftMargin: 18
      anchors.rightMargin: 18
      hoverEnabled: true
      from: 0
      to: Math.max(0, root.count - 1)
      value: root.at
      enabled: root.count > 1
      LayoutMirroring.enabled: root.rtl
      LayoutMirroring.childrenInherit: true
      onMoved: if (!pressed) root.goTo(value)
      onPressedChanged: if (!pressed) root.goTo(value)
    }

    // A small page preview above the slider while dragging (or hovering): the target page is
    // loaded through the thumbnail provider, so the slider feels like a scrubber.
    Rectangle {
      id: sliderPreview
      visible: root.count > 1 && (pageSlider.pressed || pageSlider.hovered) && !root.barsHidden
      x: Math.max(8, Math.min(root.width - width - 8,
             (pageSlider.x + pageSlider.leftPadding + pageSlider.visualPosition * pageSlider.availableWidth) - width / 2))
      y: -height - 6
      width: 132
      height: 188
      radius: 8
      color: root.paper
      border.width: 1
      border.color: ThemeBridge.border
      clip: true
      Image {
        anchors.fill: parent
        anchors.margins: 3
        source: root.count > 0 ? root.reader.thumbUrl(Math.round(pageSlider.value)) : ""
        sourceSize.width: 260
        sourceSize.height: 370
        fillMode: Image.PreserveAspectFit
        asynchronous: true
        cache: true
      }
      Text {
        anchors.bottom: parent.bottom
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottomMargin: 4
        text: Math.round(pageSlider.value) + 1 + " / " + root.count
        color: "white"
        font.pixelSize: 11
        style: Text.Outline
        styleColor: "#cc000000"
      }
    }
  }

  function openMarks(chaptersMode) {
    const rows = []
    if (chaptersMode) {
      for (let i = 0; i < reader.chapters.length; ++i) {
        const c = reader.chapters[i]
        rows.push({ label: c.name, detail: c.count + " pages", value: c.start })
      }
    } else {
      for (let i = 0; i < reader.bookmarks.length; ++i) {
        const p = reader.bookmarks[i]
        rows.push({ label: "Page " + (p + 1), detail: reader.pageLabel([p], count), value: p })
      }
    }
    marksPopup.chaptersMode = chaptersMode
    marksPopup.rows = rows
    marksPopup.open()
  }

  Popup {
    id: marksPopup
    z: 60
    modal: false
    focus: false
    padding: 10
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    x: Math.round((root.width - width) / 2)
    y: bar.height + 6
    width: 300
    height: Math.min(380, 24 + Math.max(1, rows.length) * 42)
    property bool chaptersMode: false
    property var rows: []
    onAboutToHide: root.showBars()
    background: Rectangle { radius: ThemeBridge.radius; color: ThemeBridge.surface; border.width: 1; border.color: ThemeBridge.border }
    contentItem: Column {
      spacing: 2
      Text {
        visible: marksPopup.rows.length === 0
        text: marksPopup.chaptersMode ? "This book has no chapters." : "No bookmarked pages yet. Press ☆ on a page to add it."
        color: ThemeBridge.textDim
        font.pixelSize: 12
        wrapMode: Text.WordWrap
        width: parent.width
        padding: 10
      }
      Repeater {
        model: marksPopup.rows
        delegate: Rectangle {
          required property var modelData
          width: parent.width
          height: 38
          radius: ThemeBridge.radiusSmall
          color: markMouse.containsMouse ? Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.09) : "transparent"
          Text {
            anchors.left: parent.left
            anchors.leftMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            text: modelData.label
            color: ThemeBridge.text
            font.pixelSize: 13
            elide: Text.ElideRight
            width: parent.width - 100
          }
          Text {
            anchors.right: parent.right
            anchors.rightMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            text: modelData.detail
            color: ThemeBridge.textDim
            font.pixelSize: 11
          }
          MouseArea {
            id: markMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: {
              marksPopup.close()
              root.goTo(modelData.value)
            }
          }
        }
      }
    }
  }

  // ---- loading overlay: opening a big archive or a PDF happens in the background, with a way out
  Rectangle {
    id: loadingOverlay
    anchors.fill: parent
    z: 100
    visible: root.reader.loading
    color: root.readerBg
    Column {
      anchors.centerIn: parent
      spacing: 14
      Text {
        anchors.horizontalCenter: parent.horizontalCenter
        text: "Opening " + root.reader.title + "…"
        color: root.readerText
        font.pixelSize: 16
        font.family: ThemeBridge.fontMedium
      }
      Text {
        anchors.horizontalCenter: parent.horizontalCenter
        visible: root.reader.format !== ""
        text: "Preparing the pages"
        color: root.readerDim
        font.pixelSize: 12
      }
      BarButton {
        anchors.horizontalCenter: parent.horizontalCenter
        label: "Cancel"
        textColor: root.readerText
        onClicked: root.closeReader()
      }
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
  Shortcut { sequence: "D"; enabled: root.visible && root.layout !== "scroll"; onActivated: root.toggleDirection() }
  Shortcut { sequence: "Ctrl+="; enabled: root.visible; onActivated: root.zoomIn() }
  Shortcut { sequence: "Ctrl+-"; enabled: root.visible; onActivated: root.zoomOut() }
  Shortcut { sequence: "Ctrl+0"; enabled: root.visible; onActivated: root.setZoom(1) }

  Keys.onPressed: (event) => {
    if (event.key === Qt.Key_Plus || event.key === Qt.Key_Equal) { root.zoomIn(); event.accepted = true }
    else if (event.key === Qt.Key_Minus) { root.zoomOut(); event.accepted = true }
    else if (event.key === Qt.Key_0) { root.setZoom(1); event.accepted = true }
  }

  // One page picture clipped to a moving rectangle (its mask): used by the turn overlay for the new
  // pages that are revealed, the old pages that stay put, and the optional blur under the leaf.
  component PageClip: Item {
    id: clipItem
    property var info: null          // { page, rect, from, to, count }
    property real passValue: 0       // 0 = at `from`, 1 = at `to`
    property string url: ""
    property real slotWidth: 1       // the slot width of that page's spread (for the image request)
    property real boxHeight: 1
    property bool fitPage: true
    property real pixelRatio: 1
    property real renderScale: 1
    property real fadeOpacity: 1
    property real blurAmount: 0
    readonly property var maskRect: {
      if (!info) return null
      const a = info.from || info.rect
      const b = info.to || info.rect
      if (!a || !b) return null
      const s = passValue
      return { x: a.x + (b.x - a.x) * s, y: a.y + (b.y - a.y) * s,
               w: a.w + (b.w - a.w) * s, h: a.h + (b.h - a.h) * s }
    }
    visible: info !== null && info.rect !== null && maskRect !== null && maskRect.w > 0 && maskRect.h > 0
    x: maskRect ? maskRect.x : 0
    y: maskRect ? maskRect.y : 0
    width: Math.max(0, maskRect ? maskRect.w : 0)
    height: Math.max(0, maskRect ? maskRect.h : 0)
    clip: true
    opacity: fadeOpacity
    Image {
      x: (clipItem.info && clipItem.info.rect ? clipItem.info.rect.x : 0) - clipItem.x
      y: (clipItem.info && clipItem.info.rect ? clipItem.info.rect.y : 0) - clipItem.y
      width: clipItem.info && clipItem.info.rect ? clipItem.info.rect.w : 0
      height: clipItem.info && clipItem.info.rect ? clipItem.info.rect.h : 0
      source: clipItem.url
      sourceSize.width: Math.max(1, Math.ceil(clipItem.slotWidth * clipItem.pixelRatio * clipItem.renderScale))
      sourceSize.height: clipItem.fitPage ? Math.max(1, Math.ceil(clipItem.boxHeight * clipItem.pixelRatio * clipItem.renderScale)) : 0
      fillMode: Image.PreserveAspectFit
      asynchronous: true
      cache: true
      layer.enabled: clipItem.blurAmount > 0.001
      layer.effect: MultiEffect {
        blurEnabled: true
        blur: Math.min(1, clipItem.blurAmount)
        blurMax: 16
        autoPaddingEnabled: false
      }
    }
  }

  component BarButton: Rectangle {
    id: button
    property string label: ""
    property string tip: ""
    property color textColor: ThemeBridge.text
    signal clicked
    implicitWidth: buttonText.implicitWidth + 22
    implicitHeight: 30
    radius: ThemeBridge.radiusSmall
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
