import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import QtQuick.Layouts
import QtQuick.Shapes
import QtQuick.Window
import Rancha

// BIG PICTURE (R7, the Electron app's BigPicture.tsx): a full-screen, controller-friendly cross
// menu. The categories (Favorites, Recent, the top-level collections, Desktop) sit in one row;
// Left/Right change category, Up/Down move through the items, A / Enter opens, B / Esc goes
// back, X / F marks a favorite and Start exits. The mouse works too (click, right-click, wheel).
//
// The list is a ListView, so only the visible rows are built; the rest of the rules (categories,
// folder lists, labels) come from the tested core (rancha::bigPicture*).
Item {
  id: root
  objectName: "bigPictureScreen"
  anchors.fill: parent
  z: 1050  // above the library (900/1000), below the game screen (1100) and the reader (1200)
  visible: opened
  focus: opened
  Accessible.role: Accessible.Application
  Accessible.name: "Big Picture"

  property bool opened: false
  property bool overlayOpen: false  // set by Main: a game screen, the reader or a dialog is over it
  property bool miniPlayerOn: false  // Main: the mini player pill in the top bar while it is on
  signal miniPlayerToggled             // the mini-mode button in the top bar: Main flips miniPlayerOn
  property var categories: []
  property int catIndex: 0
  property var paths: ({})        // category id -> folder ids opened inside it
  property var focusMemory: ({})  // "category/folder" -> row
  property var list: []
  property string listKey: ""
  property int focusIndex: 0
  property string device: "key"   // key | pad (which hint glyphs are shown)
  property var now: new Date()
  property real wheelCarriedY: 0
  property real wheelCarriedX: 0
  property bool wasMaximized: false
  property bool wasFullScreen: false

  signal exited

  readonly property var win: Window.window
  readonly property var sectionIcons: ({
    "games": "video-game", "reading": "book", "video": "play", "apps": "apps", "music": "music"
  })
  readonly property var category: root.categories.length > 0
      ? root.categories[Math.max(0, Math.min(root.catIndex, root.categories.length - 1))]
      : ({ id: "desktop", kind: "desktop", label: "Desktop", sectionId: "" })
  readonly property var pathIds: root.paths[root.category.id] || []
  readonly property string folderId: root.pathIds.length > 0 ? root.pathIds[root.pathIds.length - 1] : ""
  readonly property bool desktopRow: root.category.kind === "desktop"
  readonly property bool onMusicCategory: root.category.id === "music"
  readonly property int rowCount: root.desktopRow ? 1 : root.list.length
  readonly property var focusedItem: (!root.desktopRow && root.list.length > 0)
      ? root.list[Math.max(0, Math.min(root.focusIndex, root.list.length - 1))] : null
  readonly property var crumbNames: {
    const out = [root.category.label || ""]
    for (let i = 0; i < root.pathIds.length; ++i) {
      const found = LibraryModel.itemById(root.pathIds[i])
      if (found && found.name) out.push(found.name)
    }
    return out
  }
  readonly property var previewBadges: {
    const item = root.focusedItem
    if (!item) return []
    const out = []
    if (item.durationText) out.push(item.durationText)
    if (item.kindText) out.push(item.kindText)
    if (item.isFavorite) out.push("★ Favorite")
    if (item.progressText) out.push("Read " + item.progressText)
    if (item.isDone) out.push("Done")
    if (item.lastPlayed && !item.isFolder) out.push(item.lastPlayed)
    return out
  }

  // The right panel: only on the Music tab while a song plays does it belong to the song (cover, lyrics,
  // seek, transport), as on the Music page; every other tab (and Music with nothing loaded) previews the
  // focused item.
  readonly property bool nowPlaying: root.onMusicCategory && MusicPlayer.loaded && root.width > 1000
  property string bpLyricChoice: "word"  // plain | line | word; one the lyrics do not have falls back
  readonly property string bpLyricMode: {
    if (root.bpLyricChoice === "word" && LyricsBridge.wordSynced) return "word"
    if (root.bpLyricChoice !== "plain" && LyricsBridge.synced) return "line"
    return "plain"
  }
  readonly property string nowCoverUrl: MusicPlayer.hasCover && MusicPlayer.currentPath !== ""
      ? "image://rancha-songcover/" + encodeURIComponent(MusicPlayer.currentPath) + "#" + MusicPlayer.coverVersion : ""
  readonly property real nowWidth: Math.min(Math.min(460, root.width * 0.28), root.height * 0.62)
  function bpLyricPx() { return Math.max(15, Math.min(24, root.height * 0.022)) }

  // the sizes from the Electron CSS (clamp(56px, 7.8vh, 86px) and friends)
  readonly property real rowHeight: Math.max(56, Math.min(86, root.height * 0.078))
  readonly property real rowGap: Math.max(12, Math.min(30, root.height * 0.022))
  readonly property real catWidth: Math.max(108, Math.min(190, root.width * 0.12))
  readonly property real catIconSize: Math.max(52, Math.min(78, root.height * 0.08))
  readonly property real previewWidth: Math.min(Math.min(400, root.width * 0.23), root.height * 0.5 / 1.5)
  readonly property color bpBackgroundTop: ThemeBridge.isDark ? "#0d1424" : "#e2ebfd"
  readonly property color bpBackgroundMid: ThemeBridge.isDark ? "#171c35" : "#eadff5"
  readonly property color bpBackgroundBottom: ThemeBridge.isDark ? "#281d40" : "#fbe6ee"
  readonly property real waveAlpha: ThemeBridge.isDark ? 0.14 : 0.60

  function wavePath(amplitude, periods, width, height) {
    const steps = periods * 32
    let path = "M0 " + (height / 2).toFixed(1)
    for (let i = 1; i <= steps; ++i) {
      const x = (i / steps) * width
      const y = height / 2 + Math.sin((i / steps) * periods * Math.PI * 2) * amplitude
      path += " L" + x.toFixed(1) + " " + y.toFixed(1)
    }
    return path + " V" + height + " H0 Z"
  }

  // "Colorful": the tone of a Big Picture category (built-in section or fixed category; custom collections get one
  // derived from their id so they never fall back to the accent color).
  function categoryTone(category) {
    const tones = ThemeBridge.sectionTones
    if (category.kind === "favorites") return tones["favorites"] || null
    if (category.kind === "recent") return tones["recent"] || null
    if (category.kind === "desktop") return tones["home"] || null
    if (category.id && tones[category.id]) return tones[category.id]
    if (category.id) {
      const id = String(category.id)
      let hash = 0
      for (let i = 0; i < id.length; ++i) hash = (hash * 31 + id.charCodeAt(i)) % 360
      return { from: Qt.hsla(hash / 360, 0.62, 0.6, 1), to: Qt.hsla(((hash + 28) % 360) / 360, 0.62, 0.45, 1) }
    }
    return tones["all"] || null
  }
  function reload() {
    root.categories = LibraryModel.bigPictureCategories()
    if (root.categories.length === 0) return
    if (root.catIndex >= root.categories.length) root.catIndex = root.categories.length - 1
    if (root.catIndex < 0) root.catIndex = 0
    const cat = root.categories[root.catIndex]
    const ids = root.paths[cat.id] || []
    const folder = ids.length > 0 ? ids[ids.length - 1] : ""
    root.listKey = cat.id + "/" + folder
    root.list = LibraryModel.bigPictureList(cat.id, folder)
    const remembered = root.focusMemory[root.listKey]
    const wanted = remembered !== undefined ? remembered : 0
    root.focusIndex = Math.max(0, Math.min(wanted, Math.max(0, root.list.length - 1)))
    if (cat.kind === "desktop") root.focusIndex = 0
    Qt.callLater(function () {
      if (root.opened && listView) listView.positionViewAtIndex(root.focusIndex, ListView.Beginning)
    })
  }

  function setFocus(index) {
    const next = Math.max(0, Math.min(index, Math.max(0, root.rowCount - 1)))
    if (next === root.focusIndex) {
      if (index !== next) SoundBridge.play("bp_edge")
      return
    }
    SoundBridge.play("bp_move")
    root.focusIndex = next
    root.focusMemory[root.listKey] = next
  }

  function selectCategory(index) {
    const next = Math.max(0, Math.min(index, root.categories.length - 1))
    if (next === root.catIndex) {
      if (index !== next) SoundBridge.play("bp_edge")
      return
    }
    SoundBridge.play("bp_row")
    root.catIndex = next
    root.device = "key"
    root.reload()
  }

  function activate(item) {
    if (!item || !item.id) return
    if (item.isFolder) {
      SoundBridge.play("bp_select")
      const next = (root.paths[root.category.id] || []).slice()
      next.push(item.id)
      const copy = {}
      for (const key in root.paths) copy[key] = root.paths[key]
      copy[root.category.id] = next
      root.paths = copy
      root.reload()
      return
    }
    SoundBridge.play("bp_launch")
    LibraryModel.activateItem(item.id)
  }

  function back(fromKeyboard) {
    if (root.pathIds.length > 0) {
      SoundBridge.play("bp_back")
      const ids = root.pathIds.slice(0, root.pathIds.length - 1)
      const copy = {}
      for (const key in root.paths) copy[key] = root.paths[key]
      copy[root.category.id] = ids
      root.paths = copy
      root.reload()
    } else if (fromKeyboard) {
      root.close()
    }
  }

  function act(action, fromKeyboard) {
    if (!root.opened) return
    switch (action) {
    case "left":
    case "prev":
      root.selectCategory(root.catIndex - 1)
      break
    case "right":
    case "next":
      root.selectCategory(root.catIndex + 1)
      break
    case "up":
    case "down":
    case "pageUp":
    case "pageDown": {
      const step = action === "up" ? -1 : action === "down" ? 1 : action === "pageUp" ? -6 : 6
      root.setFocus(root.focusIndex + step)
      break
    }
    case "confirm":
      if (root.desktopRow) root.close()
      else if (root.focusedItem) root.activate(root.focusedItem)
      break
    case "back":
      root.back(fromKeyboard)
      break
    case "x":
      if (root.focusedItem && !root.focusedItem.isFolder) {
        SoundBridge.play("pop")
        LibraryModel.toggleFavoriteById(root.focusedItem.id)
      }
      break
    case "start":
      root.close()
      break
    }
  }

  function open() {
    if (root.opened) return
    root.categories = LibraryModel.bigPictureCategories()
    root.catIndex = Math.min(2, Math.max(0, root.categories.length - 1))
    root.paths = ({})
    root.focusMemory = ({})
    root.list = []
    root.focusIndex = 0
    root.listKey = ""
    root.device = "key"
    root.now = new Date()
    root.wasMaximized = root.win !== null && root.win.visibility === Window.Maximized
    root.wasFullScreen = root.win !== null && root.win.visibility === Window.FullScreen
    root.opened = true
    SoundBridge.play("bp_enter")
    root.reload()
    clockTimer.restart()
    GamepadWatcher.enabled = true
    Qt.callLater(function () {
      if (!root.opened) return
      if (root.win) root.win.showFullScreen()
      listView.forceActiveFocus()
    })
  }

  function restoreWindow() {
    const w = root.win
    if (!w) return
    if (root.wasFullScreen) {
      w.showFullScreen()
      return
    }
    if (!root.wasMaximized) {
      w.showNormal()
      return
    }
    // Some window managers keep the old (smaller) geometry when a full-screen window is
    // maximized directly. Leaving full screen first and maximizing on the next turn works.
    w.showNormal()
    Qt.callLater(function () {
      if (root.win && !root.opened) root.win.showMaximized()
    })
  }

  function close() {
    if (!root.opened) return
    root.opened = false
    SoundBridge.play("bp_exit")
    GamepadWatcher.enabled = false
    clockTimer.stop()
    root.restoreWindow()
    root.exited()
  }

  // A game screen, the reader or a dialog may leave full screen when it closes (the reader does
  // that itself). Big Picture is still open below, so it goes back to full screen.
  onOverlayOpenChanged: {
    if (root.opened && !root.overlayOpen) {
      Qt.callLater(function () {
        if (root.opened && !root.overlayOpen && root.win) root.win.showFullScreen()
      })
    }
  }

  function subtitleFor(item, focused) {
    if (!item) return ""
    if (item.isFolder) return item.kindText || ""
    if (item.kind === "audio") return item.artist || item.album || item.kindText || ""
    if (item.progressText) return "Read " + item.progressText
    return item.lastPlayed || item.kindText || ""
  }

  // ---------------------------------------------------------------- keys and wheel
  Shortcut { sequence: "Left"; enabled: root.opened && !root.overlayOpen; autoRepeat: true; onActivated: { root.device = "key"; root.act("left", true) } }
  Shortcut { sequence: "Right"; enabled: root.opened && !root.overlayOpen; autoRepeat: true; onActivated: { root.device = "key"; root.act("right", true) } }
  Shortcut { sequence: "Up"; enabled: root.opened && !root.overlayOpen; autoRepeat: true; onActivated: { root.device = "key"; root.act("up", true) } }
  Shortcut { sequence: "Down"; enabled: root.opened && !root.overlayOpen; autoRepeat: true; onActivated: { root.device = "key"; root.act("down", true) } }
  Shortcut { sequence: "PageUp"; enabled: root.opened && !root.overlayOpen; autoRepeat: true; onActivated: { root.device = "key"; root.act("pageUp", true) } }
  Shortcut { sequence: "PageDown"; enabled: root.opened && !root.overlayOpen; autoRepeat: true; onActivated: { root.device = "key"; root.act("pageDown", true) } }
  Shortcut { sequences: ["Return", "Enter", "Space"]; enabled: root.opened && !root.overlayOpen; autoRepeat: false; onActivated: { root.device = "key"; root.act("confirm", true) } }
  Shortcut { sequence: "Escape"; enabled: root.opened && !root.overlayOpen; autoRepeat: false; onActivated: { root.device = "key"; root.act("back", true) } }
  Shortcut { sequence: "Backspace"; enabled: root.opened && !root.overlayOpen; autoRepeat: false; onActivated: { root.device = "key"; root.act("back", true) } }
  Shortcut { sequence: "F"; enabled: root.opened && !root.overlayOpen; autoRepeat: false; onActivated: { root.device = "key"; root.act("x", true) } }
  Shortcut { sequence: "Q"; enabled: root.opened && !root.overlayOpen; autoRepeat: true; onActivated: { root.device = "key"; root.act("prev", true) } }
  Shortcut { sequence: "E"; enabled: root.opened && !root.overlayOpen; autoRepeat: true; onActivated: { root.device = "key"; root.act("next", true) } }

  // One place for the wheel, shared by every part of the screen: a notch moves the list, and
  // Shift / a sideways wheel / the wheel over the category strip changes the category.
  // (Qt reports a positive vertical delta for scrolling up, the browser the other way round.)
  function handleWheel(event) {
    if (!root.opened || root.overlayOpen) return
    root.device = "key"
    const vertical = -event.angleDelta.y
    const horizontal = event.angleDelta.x
    const overCategories = event.y >= catStrip.y && event.y <= catStrip.y + catStrip.height
    const sideways = (event.modifiers & Qt.ShiftModifier) !== 0
        || Math.abs(horizontal) > Math.abs(vertical) || overCategories
    if (sideways) {
      const delta = Math.abs(horizontal) > Math.abs(vertical) ? horizontal : vertical
      root.wheelCarriedX += delta
      const steps = Math.trunc(root.wheelCarriedX / 90)
      root.wheelCarriedX -= steps * 90
      if (steps !== 0) root.act(steps > 0 ? "right" : "left", false)
    } else {
      root.wheelCarriedY += vertical
      let steps = Math.trunc(root.wheelCarriedY / 40)
      root.wheelCarriedY -= steps * 40
      steps = Math.max(-6, Math.min(6, steps))
      for (let i = 0; i < Math.abs(steps); ++i) root.act(steps > 0 ? "down" : "up", false)
    }
  }

  Connections {
    target: GamepadWatcher
    function onAction(action) {
      if (!root.opened || root.overlayOpen) return
      root.device = "pad"
      root.act(action, false)
    }
  }

  Connections {
    target: LibraryModel
    function onDataReset() { if (root.opened) root.reload() }
    function onBigPictureChanged() { if (root.opened) root.reload() }
  }

  Timer {
    id: clockTimer
    interval: 15000
    repeat: true
    onTriggered: root.now = new Date()
  }

  // ---------------------------------------------------------------- background
  Rectangle {
    anchors.fill: parent
    gradient: Gradient {
      GradientStop { position: 0.0; color: root.bpBackgroundTop }
      GradientStop { position: 0.55; color: root.bpBackgroundMid }
      GradientStop { position: 1.0; color: root.bpBackgroundBottom }
    }
  }

  // Two soft glows (the Electron .bp-blob circles, blurred once and then only moved).
  Rectangle {
    id: blob1
    width: root.width * 0.62
    height: width
    radius: width / 2
    color: Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.34)
    opacity: 0.45
    layer.enabled: true
    layer.effect: MultiEffect { blurEnabled: true; blur: 1.0; blurMax: 90 }

    SequentialAnimation on x {
      running: root.opened && ThemeBridge.medMs > 0
      loops: Animation.Infinite
      NumberAnimation { from: -root.width * 0.22; to: root.width * 0.02; duration: 26000; easing.type: Easing.InOutSine }
      NumberAnimation { from: root.width * 0.02; to: -root.width * 0.22; duration: 26000; easing.type: Easing.InOutSine }
    }
    SequentialAnimation on y {
      running: root.opened && ThemeBridge.medMs > 0
      loops: Animation.Infinite
      NumberAnimation { from: -root.height * 0.25; to: -root.height * 0.08; duration: 26000; easing.type: Easing.InOutSine }
      NumberAnimation { from: -root.height * 0.08; to: -root.height * 0.25; duration: 26000; easing.type: Easing.InOutSine }
    }
    x: -root.width * 0.22
    y: -root.height * 0.25
  }
  Rectangle {
    id: blob2
    width: root.width * 0.55
    height: width
    radius: width / 2
    color: Qt.rgba(0.6, 0.36, 1.0, 0.28)
    opacity: 0.4
    layer.enabled: true
    layer.effect: MultiEffect { blurEnabled: true; blur: 1.0; blurMax: 90 }

    SequentialAnimation on x {
      running: root.opened && ThemeBridge.medMs > 0
      loops: Animation.Infinite
      NumberAnimation { from: root.width * 0.55; to: root.width * 0.42; duration: 32000; easing.type: Easing.InOutSine }
      NumberAnimation { from: root.width * 0.42; to: root.width * 0.55; duration: 32000; easing.type: Easing.InOutSine }
    }
    SequentialAnimation on y {
      running: root.opened && ThemeBridge.medMs > 0
      loops: Animation.Infinite
      NumberAnimation { from: root.height * 0.25; to: root.height * 0.42; duration: 32000; easing.type: Easing.InOutSine }
      NumberAnimation { from: root.height * 0.42; to: root.height * 0.25; duration: 32000; easing.type: Easing.InOutSine }
    }
    x: root.width * 0.55
    y: root.height * 0.25
  }

  // Three slow waves along the bottom (drawn once as sine paths and moved).
  component Wave: Shape {
    id: wave
    property real amplitude: 46
    property real periods: 4
    property real alpha: 1.0
    property int duration: 38000
    property bool reverse: false
    property real bottomOffset: 0.04
    width: root.width * 2
    height: root.height * 0.34
    y: root.height * (1.0 - wave.bottomOffset) - wave.height
    ShapePath {
      strokeWidth: -1
      fillColor: Qt.rgba(1, 1, 1, root.waveAlpha * wave.alpha)
      PathSvg { path: root.wavePath(wave.amplitude, wave.periods, root.width * 2, wave.height) }
    }
    SequentialAnimation on x {
      running: root.opened && ThemeBridge.medMs > 0
      loops: Animation.Infinite
      NumberAnimation {
        from: wave.reverse ? -root.width : 0
        to: wave.reverse ? 0 : -root.width
        duration: wave.duration
      }
    }
  }
  Wave { amplitude: 46; periods: 4; alpha: 1.0; duration: 38000; bottomOffset: 0.04 }
  Wave { amplitude: 34; periods: 6; alpha: 0.7; duration: 56000; reverse: true; bottomOffset: -0.02 }
  Wave { amplitude: 58; periods: 3; alpha: 0.5; duration: 80000; bottomOffset: 0.12 }

  // Blocks the library underneath; a right-click on empty space goes back (as in Electron).
  MouseArea {
    anchors.fill: parent
    acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.BackButton
    onClicked: (mouse) => {
      if (mouse.button === Qt.RightButton || mouse.button === Qt.BackButton) root.act("back", false)
      else root.forceActiveFocus()
    }
  }

  // ---------------------------------------------------------------- top bar
  Item {
    anchors.left: parent.left
    anchors.right: parent.right
    anchors.top: parent.top
    anchors.leftMargin: root.width * 0.05
    anchors.rightMargin: root.width * 0.05
    anchors.topMargin: root.height * 0.045
    height: Math.max(64, root.height * 0.10)

    Row {
      anchors.left: parent.left
      anchors.verticalCenter: parent.verticalCenter
      spacing: 0
      Repeater {
        model: root.crumbNames
        delegate: Row {
          required property var modelData
          required property int index
          spacing: 8
          Text {
            text: index > 0 ? "›" : ""
            color: ThemeBridge.textDim
            font.family: ThemeBridge.fontBold
            font.weight: Font.Bold
            font.pixelSize: Math.max(16, Math.min(24, root.height * 0.024))
            opacity: index > 0 ? 1 : 0
          }
          Text {
            text: modelData
            color: index === root.crumbNames.length - 1 ? ThemeBridge.text : ThemeBridge.textDim
            font.family: ThemeBridge.fontBold
            font.weight: Font.Bold
            font.pixelSize: Math.max(16, Math.min(24, root.height * 0.024))
          }
        }
      }
    }

    Column {
      id: clockBlock
      anchors.right: parent.right
      anchors.verticalCenter: parent.verticalCenter
      spacing: 2
      Text {
        anchors.right: parent.right
        text: Qt.formatTime(root.now, "hh:mm")
        color: ThemeBridge.text
        font.family: ThemeBridge.fontBold
        font.weight: Font.Bold
        font.pixelSize: Math.max(26, Math.min(44, root.height * 0.044))
        font.letterSpacing: -0.02 * Math.max(26, Math.min(44, root.height * 0.044))
      }
      Text {
        anchors.right: parent.right
        text: Qt.formatDate(root.now, "dddd, MMMM d")
        color: ThemeBridge.textDim
        font.pixelSize: Math.max(12, Math.min(17, root.height * 0.018))
        font.weight: Font.Medium
      }
    }

    RowLayout {
      anchors.right: clockBlock.left
      anchors.rightMargin: 24
      anchors.verticalCenter: parent.verticalCenter
      spacing: 12

      MiniPlayer {
        Layout.alignment: Qt.AlignVCenter
        open: root.miniPlayerOn
      }

      // Mini mode on/off, left of the clock: same as the "Mini player" button on the Music page.
      Item {
        id: miniToggle
        Layout.alignment: Qt.AlignVCenter
        Layout.preferredWidth: toggleSize
        Layout.preferredHeight: toggleSize
        readonly property real toggleSize: Math.max(40, Math.min(50, root.height * 0.05))
        Rectangle {
          anchors.fill: parent
          radius: width / 2
          color: root.miniPlayerOn
                 ? Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.25)
                 : (miniToggleArea.containsMouse ? Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.14)
                                                 : Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.07))
          border.width: 1
          border.color: root.miniPlayerOn ? ThemeBridge.tint
                      : Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.12)
        }
        Icon {
          anchors.centerIn: parent
          name: "mini"
          size: Math.round(parent.width * 0.46)
          lineWidth: 2.2
          color: root.miniPlayerOn ? ThemeBridge.tint : ThemeBridge.text
        }
        MouseArea {
          id: miniToggleArea
          anchors.fill: parent
          hoverEnabled: true
          cursorShape: Qt.PointingHandCursor
          onClicked: { SoundBridge.play("tap"); root.miniPlayerToggled() }
        }
        RToolTip {
          shown: miniToggleArea.containsMouse
          text: root.miniPlayerOn ? "Turn mini player off" : "Turn mini player on"
          delay: 600
        }
      }
    }
  }

  // ---------------------------------------------------------------- categories
  Item {
    id: catStrip
    anchors.left: parent.left
    anchors.right: parent.right
    anchors.top: parent.top
    anchors.topMargin: root.height * 0.17
    height: root.height * 0.20

    Repeater {
      model: root.categories
      delegate: Item {
        id: catItem
        required property var modelData
        required property int index
        readonly property int d: index - root.catIndex
        width: root.catWidth
        height: catStrip.height
        x: root.width * 0.15 + d * root.catWidth + Math.max(-1, Math.min(1, d)) * 30 - width / 2
        scale: d === 0 ? 1.3 : 0.78
        opacity: d === 0 ? 1 : Math.max(0.18, 0.75 - Math.abs(d) * 0.16)
        Behavior on x { NumberAnimation { duration: ThemeBridge.medMs; easing.type: Easing.OutCubic } }
        Behavior on scale { NumberAnimation { duration: ThemeBridge.medMs; easing.type: Easing.OutCubic } }
        Behavior on opacity { NumberAnimation { duration: ThemeBridge.medMs } }

        Column {
          anchors.centerIn: parent
          spacing: 8
          CategoryIcon {
            anchors.horizontalCenter: parent.horizontalCenter
            category: catItem.modelData
            iconSize: root.catIconSize
          }
          Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: catItem.modelData.label
            color: ThemeBridge.text
            font.family: ThemeBridge.fontBold
            font.weight: Font.Bold
            font.pixelSize: Math.max(14, Math.min(20, root.height * 0.02))
            opacity: catItem.d === 0 ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: ThemeBridge.medMs } }
          }
        }
        MouseArea {
          anchors.fill: parent
          cursorShape: Qt.PointingHandCursor
          onClicked: root.selectCategory(index)
        }
      }
    }
  }

  // ---------------------------------------------------------------- the item list
  ListView {
    id: listView
    anchors.left: parent.left
    anchors.top: parent.top
    anchors.leftMargin: root.width * 0.08
    anchors.topMargin: root.height * 0.45
    width: Math.min(root.width * 0.46, 660)
    height: root.desktopRow ? root.rowHeight + root.rowGap : root.height * 0.43
    visible: !root.desktopRow
    clip: true
    interactive: false
    boundsBehavior: Flickable.StopAtBounds
    model: root.list
    currentIndex: root.focusIndex
    highlightRangeMode: ListView.StrictlyEnforceRange
    preferredHighlightBegin: 0
    preferredHighlightEnd: root.rowHeight + root.rowGap
    highlightMoveDuration: ThemeBridge.medMs
    spacing: 0

    delegate: Item {
      id: row
      required property var modelData
      required property int index
      readonly property int d: index - root.focusIndex
      readonly property bool focused: d === 0
      // the focused row grows to 105 % from its left edge: at the list's full width its right end (the rounded
      // border, the star) was cut off by the list's clip
      width: Math.floor(listView.width / 1.05)
      height: root.rowHeight + root.rowGap
      opacity: d < 0 ? 0.3 : Math.max(0, 1 - d * 0.17)
      scale: focused ? 1.05 : 0.94
      transformOrigin: Item.Left
      Behavior on opacity { NumberAnimation { duration: ThemeBridge.medMs } }
      Behavior on scale { NumberAnimation { duration: ThemeBridge.medMs; easing.type: Easing.OutCubic } }

      Rectangle {
        anchors.fill: parent
        anchors.topMargin: root.rowGap / 2
        anchors.bottomMargin: root.rowGap / 2
        radius: 24
        color: row.focused ? Qt.rgba(1, 1, 1, ThemeBridge.isDark ? 0.14 : 0.55)
                           : (rowArea.containsMouse ? Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.06) : "transparent")
        border.width: row.focused ? 2 : 0
        border.color: Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.55)
      }

      Row {
        anchors.fill: parent
        anchors.leftMargin: 10
        anchors.rightMargin: 24
        anchors.topMargin: root.rowGap / 2
        anchors.bottomMargin: root.rowGap / 2
        spacing: 18

        BpCover {
          anchors.verticalCenter: parent.verticalCenter
          width: Math.max(40, root.rowHeight - 16)
          height: width
          radius: 16
          url: row.modelData.coverUrl || ""
          initials: row.modelData.initials || ""
          kind: row.modelData.kind || "collection"
          topColor: row.modelData.topColor || "#2c3040"
          bottomColor: row.modelData.bottomColor || "#171a22"
          glowColor: row.modelData.glowColor || "#4b566f"
          iconScale: 0.46
        }

        Column {
          anchors.verticalCenter: parent.verticalCenter
          width: parent.width - 10 - Math.max(40, root.rowHeight - 16) - 18 - (star.visible ? 28 : 0)
          spacing: 1
          Text {
            width: parent.width
            text: row.modelData.name || ""
            color: ThemeBridge.text
            elide: Text.ElideRight
            font.family: ThemeBridge.fontBold
            font.weight: Font.Bold
            font.pixelSize: Math.max(17, Math.min(27, root.height * 0.025))
          }
          Text {
            width: parent.width
            text: root.subtitleFor(row.modelData, row.focused)
            color: ThemeBridge.textDim
            elide: Text.ElideRight
            font.pixelSize: Math.max(12, Math.min(17, root.height * 0.018))
            font.weight: Font.Medium
            opacity: row.focused ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: ThemeBridge.fastMs } }
          }
        }

        Text {
          id: star
          anchors.verticalCenter: parent.verticalCenter
          visible: row.modelData.isFavorite === true
          text: "★"
          color: "#f4b92f"
          font.pixelSize: Math.max(18, Math.min(26, root.height * 0.026))
        }
      }

      MouseArea {
        id: rowArea
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onClicked: (mouse) => {
          root.setFocus(index)
          root.device = "key"
          if (mouse.button === Qt.RightButton) {
            if (!row.modelData.isFolder) LibraryModel.toggleFavoriteById(row.modelData.id)
          } else {
            root.activate(row.modelData)
          }
        }
      }
    }
  }

  // The "Desktop" category has one virtual row: leave Big Picture.
  Item {
    anchors.left: parent.left
    anchors.top: parent.top
    anchors.leftMargin: root.width * 0.08
    anchors.topMargin: root.height * 0.45
    width: Math.min(root.width * 0.46, 660)
    height: root.rowHeight + root.rowGap
    visible: root.desktopRow

    Rectangle {
      anchors.fill: parent
      anchors.topMargin: root.rowGap / 2
      anchors.bottomMargin: root.rowGap / 2
      radius: 24
      color: Qt.rgba(1, 1, 1, ThemeBridge.isDark ? 0.14 : 0.55)
      border.width: 2
      border.color: Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.55)
    }
    Row {
      anchors.fill: parent
      anchors.leftMargin: 10
      anchors.rightMargin: 24
      anchors.topMargin: root.rowGap / 2
      anchors.bottomMargin: root.rowGap / 2
      spacing: 18
      Rectangle {
        anchors.verticalCenter: parent.verticalCenter
        width: Math.max(40, root.rowHeight - 16)
        height: width
        radius: 16
        color: Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.22)
        Icon { anchors.centerIn: parent; name: "home"; size: parent.width * 0.5; color: ThemeBridge.iconFrom }  // .bp-thumb-icon: var(--icon-1)
      }
      Column {
        anchors.verticalCenter: parent.verticalCenter
        spacing: 1
        Text {
          text: "Back to desktop"
          color: ThemeBridge.text
          font.family: ThemeBridge.fontBold
          font.weight: Font.Bold
          font.pixelSize: Math.max(17, Math.min(27, root.height * 0.025))
        }
        Text {
          text: "Leave Big Picture"
          color: ThemeBridge.textDim
          font.pixelSize: Math.max(12, Math.min(17, root.height * 0.018))
          font.weight: Font.Medium
        }
      }
    }
    MouseArea {
      anchors.fill: parent
      cursorShape: Qt.PointingHandCursor
      onClicked: root.close()
    }
  }

  Text {
    anchors.left: parent.left
    anchors.top: parent.top
    anchors.leftMargin: root.width * 0.08
    anchors.topMargin: root.height * 0.45
    width: Math.min(root.width * 0.46, 660)
    visible: !root.desktopRow && root.list.length === 0
    text: root.category.kind === "favorites" ? "No favorites yet. Press the star on an item to add one."
        : root.category.kind === "recent" ? "Nothing opened yet."
        : "Nothing here yet. Add items in desktop mode."
    color: ThemeBridge.textDim
    wrapMode: Text.Wrap
    font.pixelSize: Math.max(16, Math.min(24, root.height * 0.024))
    font.weight: Font.DemiBold
  }

  // ---------------------------------------------------------------- preview / now playing
  Item {
    id: preview
    anchors.right: parent.right
    anchors.top: parent.top
    anchors.rightMargin: root.width * 0.07
    anchors.topMargin: root.height * 0.21
    width: root.previewWidth
    visible: !root.nowPlaying && root.focusedItem !== null && root.width > 1000

    BpCover {
      id: previewCover
      anchors.horizontalCenter: parent.horizontalCenter
      width: parent.width
      height: width * 1.5
      radius: 24
      url: root.focusedItem ? (root.focusedItem.coverUrl || "") : ""
      initials: root.focusedItem ? (root.focusedItem.initials || "") : ""
      kind: root.focusedItem ? (root.focusedItem.kind || "collection") : "collection"
      topColor: root.focusedItem ? (root.focusedItem.topColor || "#2c3040") : "#2c3040"
      bottomColor: root.focusedItem ? (root.focusedItem.bottomColor || "#171a22") : "#171a22"
      glowColor: root.focusedItem ? (root.focusedItem.glowColor || "#4b566f") : "#4b566f"
      iconScale: 0.40
      MouseArea {
        anchors.fill: parent
        cursorShape: Qt.PointingHandCursor
        onClicked: if (root.focusedItem) root.activate(root.focusedItem)
      }
    }

    Text {
      id: previewTitle
      anchors.top: previewCover.bottom
      anchors.topMargin: 18
      width: parent.width
      text: root.focusedItem ? (root.focusedItem.name || "") : ""
      color: ThemeBridge.text
      wrapMode: Text.Wrap
      font.family: ThemeBridge.fontBold
      font.weight: Font.Bold
      font.pixelSize: Math.max(20, Math.min(32, root.height * 0.032))
      lineHeight: 1.15
    }

    Text {
      id: previewSubtitle
      anchors.top: previewTitle.bottom
      anchors.topMargin: 6
      width: parent.width
      visible: root.focusedItem && root.focusedItem.kind === "audio" && text !== ""
      text: root.focusedItem ? (root.focusedItem.artist || "")
            + (root.focusedItem.album ? "  •  " + root.focusedItem.album : "") : ""
      color: ThemeBridge.textDim
      wrapMode: Text.Wrap
      font.pixelSize: Math.max(14, Math.min(20, root.height * 0.02))
      font.weight: Font.DemiBold
    }

    Flow {
      id: badges
      anchors.top: previewSubtitle.visible ? previewSubtitle.bottom : previewTitle.bottom
      anchors.topMargin: 12
      width: parent.width
      spacing: 8
      visible: root.focusedItem !== null
      Repeater {
        model: root.previewBadges
        delegate: Rectangle {
          required property var modelData
          height: badgeText.implicitHeight + 10
          width: badgeText.implicitWidth + 28
          radius: height / 2
          color: modelData.indexOf("Read ") === 0 || modelData === "★ Favorite"
                 ? (modelData === "★ Favorite" ? Qt.rgba(1, 0.82, 0.4, 0.35)
                                               : Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.85))
                 : Qt.rgba(1, 1, 1, ThemeBridge.isDark ? 0.14 : 0.55)
          Text {
            id: badgeText
            anchors.centerIn: parent
            text: modelData
            color: modelData.indexOf("Read ") === 0 ? ThemeBridge.tintInk : ThemeBridge.text
            font.pixelSize: Math.max(12, Math.min(15, root.height * 0.017))
            font.weight: Font.Bold
          }
        }
      }
    }

    Text {
      anchors.top: badges.bottom
      anchors.topMargin: 12
      width: parent.width
      visible: root.focusedItem && (root.focusedItem.description || "") !== ""
      text: visible ? root.focusedItem.description : ""
      color: ThemeBridge.textDim
      wrapMode: Text.Wrap
      maximumLineCount: 3
      elide: Text.ElideRight
      font.pixelSize: Math.max(13, Math.min(17, root.height * 0.019))
      lineHeight: 1.4
    }
  }

  // While a song plays, the right side belongs to it: cover, title, lyrics (synced like the Music page),
  // a seek bar and the transport, with big targets that suit a TV or a controller screen.
  Item {
    id: nowPanel
    anchors.right: parent.right
    anchors.top: parent.top
    anchors.rightMargin: root.width * 0.07
    anchors.topMargin: root.height * 0.16
    anchors.bottom: parent.bottom
    anchors.bottomMargin: root.height * 0.10
    width: root.nowWidth
    visible: root.nowPlaying

    ColumnLayout {
      anchors.fill: parent
      spacing: Math.max(6, root.height * 0.01)

      BpCover {
        id: npCover
        Layout.alignment: Qt.AlignHCenter
        readonly property real side: Math.max(96, Math.min(nowPanel.width * 0.52, nowPanel.height * 0.28))
        Layout.preferredWidth: side
        Layout.preferredHeight: side
        radius: 22
        url: root.nowCoverUrl
        initials: MusicPlayer.title.slice(0, 1).toUpperCase()
        kind: "audio"
        iconScale: 0.40
      }

      ColumnLayout {
        Layout.fillWidth: true
        spacing: 2
        Text {
          Layout.fillWidth: true
          horizontalAlignment: Text.AlignHCenter
          text: MusicPlayer.title
          color: ThemeBridge.text
          elide: Text.ElideRight
          font.family: ThemeBridge.fontBold
          font.weight: Font.Bold
          font.pixelSize: Math.max(19, Math.min(30, root.height * 0.028))
        }
        Text {
          Layout.fillWidth: true
          horizontalAlignment: Text.AlignHCenter
          visible: text !== ""
          text: MusicPlayer.artist + (MusicPlayer.album !== "" ? "  •  " + MusicPlayer.album : "")
          color: ThemeBridge.textDim
          elide: Text.ElideRight
          font.pixelSize: Math.max(13, Math.min(18, root.height * 0.017))
          font.weight: Font.Medium
        }
      }

      RowLayout {
        Layout.fillWidth: true
        spacing: 6
        Row {
          spacing: 6
          visible: SettingsBridge.bigPictureShowLyrics && LyricsBridge.status === "found"
          BpModeButton { label: "Plain"; chosen: root.bpLyricMode === "plain"; onClicked: root.bpLyricChoice = "plain" }
          BpModeButton { label: "Line"; chosen: root.bpLyricMode === "line"; enabled: LyricsBridge.synced; onClicked: root.bpLyricChoice = "line" }
          BpModeButton { label: "Word"; chosen: root.bpLyricMode === "word"; enabled: LyricsBridge.wordSynced; onClicked: root.bpLyricChoice = "word" }
        }
        Item { Layout.fillWidth: true }
        BpModeButton {
          label: SettingsBridge.bigPictureShowLyrics ? "Hide lyrics" : "Show lyrics"
          tip: SettingsBridge.bigPictureShowLyrics ? "Hide the lyrics in Big Picture" : "Show the lyrics in Big Picture"
          onClicked: SettingsBridge.bigPictureShowLyrics = !SettingsBridge.bigPictureShowLyrics
        }
      }

      // The manual lyric sync nudge, the same as the Music page: the offset can be reset by clicking the value.
      Row {
        Layout.alignment: Qt.AlignHCenter
        spacing: 4
        visible: SettingsBridge.bigPictureShowLyrics && LyricsBridge.status === "found" && LyricsBridge.synced
        BpModeButton { label: "−0.1"; tip: "Lyrics a little later"; onClicked: LyricsBridge.nudge(-100) }
        BpModeButton {
          label: (LyricsBridge.offsetMs > 0 ? "+" : "") + (LyricsBridge.offsetMs / 1000).toFixed(1) + " s"
          chosen: LyricsBridge.offsetMs !== 0
          enabled: LyricsBridge.offsetMs !== 0
          tip: "Reset lyric sync"
          onClicked: LyricsBridge.offsetMs = 0
        }
        BpModeButton { label: "+0.1"; tip: "Lyrics a little sooner"; onClicked: LyricsBridge.nudge(100) }
      }

      LyricView {
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.minimumHeight: 64
        visible: SettingsBridge.bigPictureShowLyrics
        mode: root.bpLyricMode
        fontPx: root.bpLyricPx()
        fade: 0.16
      }
      Item {
        Layout.fillHeight: true
        visible: !SettingsBridge.bigPictureShowLyrics
      }

      RowLayout {
        Layout.fillWidth: true
        spacing: 10
        RSlider {
          id: bpSeek
          Layout.fillWidth: true
          from: 0
          to: Math.max(1, MusicPlayer.duration)
          enabled: MusicPlayer.loaded && MusicPlayer.duration > 0
          property real heldAt: -1
          Binding on value {
            when: !bpSeek.pressed && bpSeek.heldAt < 0
            value: MusicPlayer.position
            restoreMode: Binding.RestoreNone
          }
          onPressedChanged: {
            if (pressed) return
            heldAt = value
            MusicPlayer.seek(value)
            bpSeekHold.restart()
          }
          Timer { id: bpSeekHold; interval: 450; onTriggered: bpSeek.heldAt = -1 }
        }
        Text {
          text: MusicPlayer.formatTime(bpSeek.pressed ? bpSeek.value : MusicPlayer.position)
                + " / " + MusicPlayer.formatTime(MusicPlayer.duration)
          color: ThemeBridge.textDim
          font.pixelSize: Math.max(12, Math.min(15, root.height * 0.015))
        }
      }

      Row {
        Layout.alignment: Qt.AlignHCenter
        spacing: Math.max(7, root.width * 0.008)
        BpTransportButton {
          iconName: "shuffle"; active: MusicPlayer.shuffle
          tip: MusicPlayer.shuffle ? "Shuffle: on" : "Shuffle: off"
          onClicked: MusicPlayer.shuffle = !MusicPlayer.shuffle
        }
        BpTransportButton { iconName: "prev"; tip: "Previous"; onClicked: MusicPlayer.previous() }
        BpTransportButton {
          iconName: MusicPlayer.playing ? "pause" : "play"; primary: true; big: true
          tip: MusicPlayer.playing ? "Pause" : "Play"; onClicked: MusicPlayer.togglePause()
        }
        BpTransportButton { iconName: "next"; tip: "Next"; onClicked: MusicPlayer.next() }
        BpTransportButton {
          iconName: "repeat"; active: MusicPlayer.repeat !== "off"
          badge: MusicPlayer.repeat === "one" ? "1" : ""
          tip: MusicPlayer.repeat === "off" ? "Repeat: off"
               : MusicPlayer.repeat === "all" ? "Repeat: all" : "Repeat: this song"
          onClicked: MusicPlayer.repeat = MusicPlayer.repeat === "off" ? "all"
                      : MusicPlayer.repeat === "all" ? "one" : "off"
        }
      }
    }
  }

  // ---------------------------------------------------------------- hints
  component BpTransportButton: Item {
    id: btn
    property string iconName: ""
    property string tip: ""
    property bool active: false
    property bool primary: false
    property bool big: false
    property string badge: ""
    signal clicked
    width: big ? Math.max(52, Math.min(64, root.height * 0.052))
               : Math.max(42, Math.min(52, root.height * 0.042))
    height: width

    Rectangle {
      anchors.fill: parent
      radius: width / 2
      color: btn.primary
             ? (area.containsMouse ? Qt.lighter(ThemeBridge.tint, 1.1) : ThemeBridge.tint)
             : area.containsMouse ? Qt.rgba(1, 1, 1, ThemeBridge.isDark ? 0.14 : 0.5)
             : Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.07)
      border.width: btn.primary ? 0 : 1
      border.color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.10)
    }
    Icon {
      anchors.centerIn: parent
      name: btn.iconName
      size: btn.width * (btn.big ? 0.48 : 0.46)
      lineWidth: btn.big ? 2.4 : 2.0
      color: btn.primary ? ThemeBridge.tintInk : btn.active ? ThemeBridge.tint : ThemeBridge.text
    }
    Text {
      visible: btn.badge !== ""
      text: btn.badge
      anchors.right: parent.right
      anchors.top: parent.top
      anchors.margins: 4
      color: ThemeBridge.tint
      font.pixelSize: 11
      font.bold: true
    }
    MouseArea {
      id: area
      anchors.fill: parent
      hoverEnabled: true
      cursorShape: Qt.PointingHandCursor
      onClicked: { SoundBridge.play("tap"); btn.clicked() }
    }
    RToolTip { shown: btn.tip !== "" && area.containsMouse; text: btn.tip; delay: 600 }
  }

  component BpModeButton: Rectangle {
    id: modeBtn
    property string label: ""
    property bool chosen: false
    property string tip: ""
    signal clicked
    implicitWidth: labelText.implicitWidth + 22
    implicitHeight: 28
    radius: height / 2
    opacity: enabled ? 1 : 0.4
    color: chosen ? Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.28)
                  : Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, modeArea.containsMouse ? 0.12 : 0.06)
    Text {
      id: labelText
      anchors.centerIn: parent
      text: modeBtn.label
      color: modeBtn.chosen ? ThemeBridge.text : ThemeBridge.textDim
      font.pixelSize: 12
      font.weight: Font.DemiBold
    }
    MouseArea {
      id: modeArea
      anchors.fill: parent
      hoverEnabled: true
      enabled: modeBtn.enabled
      cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
      onClicked: { SoundBridge.play("tap"); modeBtn.clicked() }
    }
    RToolTip { shown: modeBtn.tip !== "" && modeArea.containsMouse; text: modeBtn.tip; delay: 600 }
  }

  component Hint: Item {
    id: hint
    property string glyph: ""
    property string label: ""
    property string actionName: ""
    implicitWidth: hintRow.implicitWidth
    implicitHeight: hintRow.implicitHeight
    visible: label !== ""
    Row {
      id: hintRow
      spacing: 9
      Rectangle {
        width: Math.max(28, glyphText.implicitWidth + 16)
        height: 28
        radius: hint.glyph.length === 1 ? 14 : 9
        color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.14)
        Text {
          id: glyphText
          anchors.centerIn: parent
          text: hint.glyph
          color: ThemeBridge.text
          font.family: ThemeBridge.fontBold
          font.weight: Font.Bold
          font.pixelSize: 13
        }
      }
      Text {
        anchors.verticalCenter: parent.verticalCenter
        text: hint.label
        color: ThemeBridge.text
        font.family: ThemeBridge.fontBold
        font.weight: Font.DemiBold
        font.pixelSize: Math.max(13, Math.min(17, root.height * 0.018))
        opacity: 0.85
      }
    }
    MouseArea {
      anchors.fill: parent
      cursorShape: Qt.PointingHandCursor
      onClicked: root.act(hint.actionName, true)
    }
  }

  Row {
    anchors.left: parent.left
    anchors.bottom: parent.bottom
    anchors.leftMargin: root.width * 0.03
    anchors.bottomMargin: root.height * 0.03
    spacing: 18

    Hint {
      glyph: root.device === "pad" ? "A" : "Enter"
      label: root.focusedItem && root.focusedItem.isFolder ? "Open folder"
           : root.desktopRow ? "Leave"
           : root.focusedItem && root.focusedItem.kind === "audio" ? "Play" : "Open"
      actionName: "confirm"
    }
    Hint {
      glyph: root.device === "pad" ? "B" : "Esc"
      label: root.pathIds.length > 0 ? "Back" : (root.device === "pad" ? "" : "Exit")
      actionName: "back"
    }
    Hint {
      glyph: root.device === "pad" ? "X" : "F"
      label: root.focusedItem && !root.focusedItem.isFolder
             ? (root.focusedItem.isFavorite ? "Unfavorite" : "Favorite") : ""
      actionName: "x"
    }
    Hint {
      glyph: root.device === "pad" ? "Start" : ""
      label: root.device === "pad" ? "Exit" : ""
      actionName: "start"
    }
  }

  // ---------------------------------------------------------------- category icon
  component CategoryIcon: Item {
    id: iconRoot
    property var category: ({})
    property real iconSize: 64
    width: iconSize
    height: iconSize
    readonly property string pngName: category.kind === "section" ? (root.sectionIcons[category.id] || "") : ""
    // the Icon color setting; "Colorful" gives each section and each fixed category its own gradient
    readonly property var tone: ThemeBridge.iconTone === "colorful" ? root.categoryTone(category) : null

    SectionIcon {
      anchors.fill: parent
      visible: iconRoot.pngName !== ""
      source: iconRoot.pngName !== "" ? "../assets/icons/" + iconRoot.pngName + ".png" : ""
      tint: iconRoot.tone ? iconRoot.tone.from : ThemeBridge.iconFrom
      tint2: iconRoot.tone ? iconRoot.tone.to : ThemeBridge.iconTo
      size: iconRoot.iconSize
    }
    Icon {
      anchors.centerIn: parent
      visible: iconRoot.pngName === ""
      name: iconRoot.category.kind === "favorites" ? "star"
          : iconRoot.category.kind === "recent" ? "clock"
          : iconRoot.category.kind === "desktop" ? "home" : "folder"
      size: iconRoot.iconSize * 0.86
      color: iconRoot.tone ? iconRoot.tone.from : ThemeBridge.iconFrom  // .bp-line-icon: var(--icon-1)
    }
  }

  // Topmost (but invisible and click-through) layer for the wheel only: it sits above the
  // ListView and the preview, so their flickable areas cannot swallow the wheel first.
  Item {
    anchors.fill: parent
    z: 100
    WheelHandler {
      enabled: root.opened && !root.overlayOpen
      acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
      onWheel: (event) => { root.handleWheel(event); event.accepted = true }
    }
  }
}
