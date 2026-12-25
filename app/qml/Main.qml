import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import QtQuick.Effects
import QtQuick.Shapes
import Rancha

ApplicationWindow {
  id: window

  property bool wasInGames: false

  // The sounds follow Settings (on/off, which sound pack).
  Binding { target: SoundBridge; property: "enabled"; value: SettingsBridge.sounds }
  Binding { target: SoundBridge; property: "pack"; value: SettingsBridge.soundPack }
  // Unfinished downloads not touched for a week are removed at start, unless the user turned it off (Settings > Downloads).
  Component.onCompleted: {
    if (SettingsBridge.cleanOldDownloads) DownloadCacheBridge.clearOld()
    TrayBridge.attachWindow(window)
    GameStoresBridge.start()
    const known = LibraryModel.syncStoreGames(GameStoresBridge.gamesForLibrary())
    GameStoresBridge.setItemIds(known)
    Qt.callLater(() => window.updateGameMetadataWatch())
    // A song whose file is no longer there (renamed or deleted) has no use: remove it from the library, Home's
    // Recent and every playlist. Songs on an unplugged drive are kept (until the folder is scanned again).
    Qt.callLater(function () {
      const removed = LibraryModel.removeMissingAudio()
      if (removed.length > 0) {
        PlaylistModel.forgetSongs(removed)
        SongListModel.reload()
      }
    })
  }
  // "success" when a download finishes, "error" when it fails. Each job's last stage is kept, so a sound plays once,
  // when the stage changes.
  QtObject {
    id: downloadSounds
    property var stages: ({})
    function check(group, jobs) {
      for (const job of (jobs || [])) {
        if (!job || !job.stage) continue
        const key = group + ":" + (job.id || "")
        if (stages[key] === job.stage) continue
        stages[key] = job.stage
        if (job.stage === "done") SoundBridge.play("success")
        else if (job.stage === "failed") SoundBridge.play("error")
      }
    }
  }
  Connections {
    target: EmulatorDownloadsBridge
    function onJobChanged() { downloadSounds.check("emu", [EmulatorDownloadsBridge.job]) }
  }
  Connections {
    target: RetroArchDownloadsBridge
    function onJobChanged() { downloadSounds.check("ra", [RetroArchDownloadsBridge.job]) }
  }
  Connections {
    target: ToolDownloadsBridge
    function onJobsChanged() { downloadSounds.check("tool", ToolDownloadsBridge.jobs) }
  }
  // "whoosh" when the library goes to another section or folder; "notify" when the status line shows a message.
  Connections {
    target: LibraryModel
    function onLocationChanged() {
      SoundBridge.play("whoosh")
      window.updateGameMetadataWatch()
    }
    function onStatusChanged() { if (LibraryModel.status !== "") SoundBridge.play("notify") }
    // Bringing a hidden store game back: rebuild its store state (and restore its entry if it was moved).
    function onHiddenChanged() {
      const games = GameStoresBridge.gamesForLibrary()
      if (games.length === 0) return
      const known = LibraryModel.syncStoreGames(games)
      GameStoresBridge.setItemIds(known)
    }
  }
  // Every game the connected stores know lives in Games automatically: installed normal, owned-only faded.
  Connections {
    target: GameStoresBridge
    function onGamesChanged() {
      const known = LibraryModel.syncStoreGames(GameStoresBridge.gamesForLibrary())
      GameStoresBridge.setItemIds(known)
      if (window.inGamesSection()) window.scheduleGameMetadata()
    }
    function onCoversChanged() {
      const known = LibraryModel.syncStoreGames(GameStoresBridge.gamesForLibrary())
      GameStoresBridge.setItemIds(known)
    }
  }

  function inGamesSection() {
    if (LibraryModel.viewType !== "folder") return false
    const crumbs = LibraryModel.breadcrumb || []
    return crumbs.length > 0 && String(crumbs[0].id) === "games"
  }
  function updateGameMetadataWatch() {
    const now = window.inGamesSection()
    if (now && !window.wasInGames) window.scheduleGameMetadata()
    window.wasInGames = now
  }
  function scheduleGameMetadata() {
    if (window.inGamesSection()) gameMetadataTimer.restart()
  }
  Timer {
    id: gameMetadataTimer
    interval: 600
    repeat: false
    onTriggered: {
      // Once entering Games started the check it keeps going in the background, even on another page.
      GameStoresBridge.retryMissingCovers()
      autoMetadata.checkGames()
    }
  }
  function openMetadataFor(id) {
    const item = LibraryModel.itemById(id)
    if (!item.id) return
    quickMetadata.itemId = id
    quickMetadata.start(item.kind, String(item.name || "").trim(),
                        { name: item.name || "", description: item.description || "",
                          tagsText: (item.tags || []).join(", ") },
                        LibraryModel.hasWallpaper(String(item.kind || ""), String(item.parentId || "")))
  }

  // "Add several files at once…": the file types of the open section (TopBar.addSection); Home and the user's own
  // top folders get every type. Games offers PC games and ROMs; "All files (*)" is kept once, at the end.
  function sectionFileFilters(section) {
    const kinds = ({
      "games": [["launchable", false], ["launchable", true]], "apps": [["launchable", false]],
      "video": [["video", false]], "music": [["audio", false]], "reading": [["readable", false]]
    })[section] ?? [["", false]]
    const out = []
    for (const k of kinds)
      for (const f of LibraryModel.fileFilters(k[0], k[1]))
        if (out.indexOf(f) < 0 && !f.startsWith("All files")) out.push(f)
    out.push("All files (*)")
    return out
  }

  // The mini player's song menu "Go to song in Music page": leave whatever is covering the library, open the
  // Music section and scroll the song list to that song (switching playlist when the open one lacks it).
  function showSongInMusic(itemId) {
    if (itemId === "") return
    if (bigPicture.opened) bigPicture.close()
    if (lookPanel.opened) lookPanel.close()
    if (LibraryModel.reader.active) readerView.closeReader()
    if (gameScreen.visible) { gameScreen.cancelLaunch(); gameScreen.close() }
    LibraryModel.open("music")
    Qt.callLater(function () { musicPage.locateSong(itemId) })
  }
  width: 1280
  height: 800
  minimumWidth: 900
  minimumHeight: 600
  // No frame of its own: the title bar and the toolbar are ONE slim bar (TopBar), with our own window buttons.
  flags: Qt.Window | Qt.FramelessWindowHint
  visible: false  // TrayBridge.attachWindow shows it, or keeps it hidden in the tray when starting there
  title: "Rancha"
  color: ThemeBridge.bg

  // Layout and cover size are saved per sidebar tab (the key below): Games can stay large posters while
  // Music is compact, for example. The global Settings values are the fallback for tabs without an entry.
  readonly property string layoutKey: {
    if (LibraryModel.viewType !== "folder") return LibraryModel.viewType   // all | favorites | recent
    const crumbs = LibraryModel.breadcrumb
    return crumbs.length > 0 ? "section:" + String(crumbs[0].id) : "home"
  }
  readonly property string viewMode: {
    const modes = SettingsBridge.sectionViewModes
    const chosen = modes[layoutKey]
    return chosen === undefined || chosen === "" ? SettingsBridge.viewMode : chosen
  }
  // Home shows the Spotlight page while we are at the top of the library, not searching and not filtering by tag.
  // Typing a search or opening Favorites/Recent/All items switches back to the regular grid/list.
  readonly property bool homeMode: LibraryModel.viewType === "folder" && LibraryModel.currentId === ""
                                   && LibraryModel.query.trim() === "" && LibraryModel.selectedTags.length === 0
  // Dark restyle (built-in Rancha dark variant only).
  readonly property bool darkStyle: ThemeBridge.isDark && ThemeBridge.activePack === "rancha"
  // Sidebar collapse/expand: 78 px compact icon rail or the full 250 px sidebar; the width is animated and
  // shared by the top bar's Home column/chevron and the sidebar itself so both move together.
  property real sidebarWidth: SettingsBridge.sidebarCollapsed ? 78 : 250
  Behavior on sidebarWidth { NumberAnimation { duration: ThemeBridge.medMs; easing.type: Easing.OutCubic } }
  // The mini player's on/off state lives in SettingsBridge.miniPlayerOn so it survives a restart. It is shown
  // in the top bar of every page, including the Music page and Big Picture.
  readonly property real cardWidth: {
    const sizes = SettingsBridge.sectionCardSizes
    const chosen = sizes[layoutKey]
    return chosen === undefined ? SettingsBridge.cardSize : chosen
  }

  Behavior on color { ColorAnimation { duration: ThemeBridge.medMs } }
  // Coming back to the window (maybe after plugging a drive in or moving a file) checks again which files exist.
  onActiveChanged: if (active) LibraryModel.checkMissing()
  // Quitting while reading keeps the last page: the reader saves on close as well as after a pause.
  // Closing to the tray hides the window and keeps music and running tasks alive; Quit from the tray menu
  // (TrayBridge.quitting) closes for real.
  onClosing: (close) => {
    window.endWindowAnim()
    readerView.save()
    if (!TrayBridge.quitting && SettingsBridge.closeToTray && TrayBridge.available) {
      close.accepted = false
      TrayBridge.hideToTray()
    }
  }

  // Back / forward with Alt+Left / Alt+Right and the mouse's side buttons (as in the Electron app).
  // Inside the search box Alt+arrows stay with the text field.
  Shortcut { sequence: "Alt+Left"; enabled: !gameScreen.visible && !LibraryModel.reader.active && !VideoPlayer.active && !bigPicture.opened && !(window.activeFocusItem instanceof TextInput); onActivated: LibraryModel.back() }
  Shortcut { sequence: "Alt+Right"; enabled: !gameScreen.visible && !LibraryModel.reader.active && !VideoPlayer.active && !bigPicture.opened && !(window.activeFocusItem instanceof TextInput); onActivated: LibraryModel.forward() }
  MouseArea {
    anchors.fill: parent
    z: 1000
    acceptedButtons: Qt.BackButton | Qt.ForwardButton
    onClicked: (mouse) => { if (VideoPlayer.active) return; if (mouse.button === Qt.BackButton) LibraryModel.back(); else LibraryModel.forward() }
  }

  ResizeEdges { anchors.fill: parent; z: 2000 }

  // ---- Maximize / restore motion ----------------------------------------------------------------
  // One snapshot of the window, one OutCubic move and one short crossfade. Windows plays the snapshot in a
  // transparent click-through top-level window over the desktop ("overlay"). Linux uses the compositor's own
  // maximize/restore animation ("none" from CoreInfo.windowMotion) on Wayland and X11 alike: a client-drawn
  // animation there froze or was followed by the window manager's own maximize jump. Motion > Off is instant.
  // If a snapshot fails, the state changes without animation.
  readonly property string windowMotion: ThemeBridge.medMs > 0 ? CoreInfo.windowMotion : "none"
  readonly property int windowAnimMs: windowMotion !== "none" ? Math.round(ThemeBridge.medMs * 0.95) : 0
  readonly property int windowRevealMs: windowMotion !== "none" ? Math.round(ThemeBridge.fastMs * 0.7) : 0
  property rect normalRect: Qt.rect(0, 0, 0, 0)   // size and place before maximizing
  property bool animatingWindow: false
  property bool animMaximize: false
  property bool animMoving: false
  property bool animRevealing: false
  property bool animRestoreShown: false
  property int animWaitFrames: 0
  property bool warmedUp: false
  property real animProgress: 0
  property real animReveal: 0
  property rect animFrom: Qt.rect(0, 0, 0, 0)
  property rect animTo: Qt.rect(0, 0, 0, 0)
  property real animOldW: 0
  property real animOldH: 0
  property real animGoalW: 0
  property real animGoalH: 0
  property string animShot: ""

  // Warm the overlay window once when the main window first appears, so the first maximize has no start-up hitch.
  onVisibleChanged: {
    if (!visible || warmedUp || windowMotion !== "overlay") return
    warmedUp = true
    const area = CoreInfo.availableRect(window)
    const ax = area.width > 0 ? area.x : 0
    const ay = area.height > 0 ? area.y : 0
    const aw = area.width > 0 ? area.width : width
    const ah = area.height > 0 ? area.height : height
    winAnim.x = ax
    winAnim.y = ay
    winAnim.width = Math.max(1, aw)
    winAnim.height = Math.max(1, ah)
    winAnim.warming = true
    winAnim.show()
  }
  onVisibilityChanged: {
    if (animatingWindow && (visibility === Window.Minimized || visibility === Window.Hidden)) endWindowAnim()
  }

  function toggleMaximized() {
    if (animatingWindow) return
    if (visibility === Window.Maximized) restoreSmooth()
    else if (visibility === Window.Windowed) maximizeSmooth()
    else showMaximized()
  }
  function maximizeSmooth() {
    normalRect = Qt.rect(x, y, width, height)
    if (windowAnimMs <= 0 || windowMotion === "none") { showMaximized(); return }
    const area = CoreInfo.availableRect(window)
    const to = area.width > 0 && area.height > 0
        ? Qt.rect(area.x, area.y, area.width, area.height)
        : Qt.rect(x, y, width, height)
    startWindowAnim(true, normalRect, to)
  }
  function restoreSmooth() {
    if (windowAnimMs <= 0 || windowMotion === "none") { showNormal(); return }
    const area = CoreInfo.availableRect(window)
    let goal = normalRect
    if (goal.width < minimumWidth || goal.height < minimumHeight) {
      const aw = area.width > 0 ? area.width : width
      const ah = area.height > 0 ? area.height : height
      const w = Math.min(1280, aw * 0.8)
      const h = Math.min(800, ah * 0.8)
      goal = Qt.rect((area.x || 0) + (aw - w) / 2, (area.y || 0) + (ah - h) / 2, w, h)
    }
    const from = area.width > 0 && area.height > 0
        ? Qt.rect(area.x, area.y, area.width, area.height)
        : Qt.rect(x, y, width, height)
    startWindowAnim(false, from, goal)
  }
  function startWindowAnim(maximize, fromRect, toRect) {
    if (animatingWindow) return
    const shot = CoreInfo.captureWindow(window)
    if (shot === "") {  // no snapshot on this setup: change state cleanly, no half animation
      if (maximize) showMaximized(); else showNormal()
      return
    }
    moveAnim.stop()
    revealAnim.stop()
    overlayStartTimer.stop()
    contentStartTimer.stop()
    maxFrameFallback.stop()
    animatingWindow = true
    animMaximize = maximize
    animMoving = false
    animRevealing = false
    animRestoreShown = false
    animWaitFrames = 0
    animProgress = 0
    animReveal = 0
    animFrom = fromRect
    animTo = toRect
    animOldW = fromRect.width
    animOldH = fromRect.height
    animGoalW = toRect.width
    animGoalH = toRect.height
    animShot = "image://rancha-windowshot/" + shot

    if (windowMotion === "overlay") {
      const ux = Math.min(fromRect.x, toRect.x)
      const uy = Math.min(fromRect.y, toRect.y)
      const uw = Math.max(fromRect.x + fromRect.width, toRect.x + toRect.width) - ux
      const uh = Math.max(fromRect.y + fromRect.height, toRect.y + toRect.height) - uy
      winAnim.hide()
      winAnim.x = ux
      winAnim.y = uy
      winAnim.width = Math.max(1, uw)
      winAnim.height = Math.max(1, uh)
      winAnim.warming = false
      winAnim.show()
      overlayStartTimer.restart()
    } else {
      // Wayland content mode: the overlay lives inside the window, so it survives the compositor's resize.
      contentAnim.visible = true
      contentAnim.update()
      if (maximize) showMaximized()
      contentStartTimer.restart()
    }
  }
  function beginWindowMove() {
    if (!animatingWindow || animMoving) return
    overlayStartTimer.stop()
    contentStartTimer.stop()
    animMoving = true
    if (windowMotion === "overlay" && !animMaximize) {
      // The snapshot covers the whole old window; move the real window home behind it.
      showNormal()
      CoreInfo.setWindowRect(window, animTo)
    }
    moveAnim.restart()
  }
  function finishWindowMove() {
    if (!animatingWindow) return
    animMoving = false
    if (windowMotion === "overlay") {
      if (animMaximize) {
        animWaitFrames = 2
        showMaximized()
        maxFrameFallback.restart()
      } else {
        startWindowReveal()
      }
      return
    }
    // Wayland content mode.
    if (animMaximize) {
      startWindowReveal()
    } else {
      // Shrink the snapshot inside the maximized window, then restore the real outer window at the same place.
      animRestoreShown = true
      animWaitFrames = 2
      showNormal()
      maxFrameFallback.restart()
    }
  }
  function startWindowReveal() {
    if (!animatingWindow || animRevealing) return
    maxFrameFallback.stop()
    animWaitFrames = 0
    if (windowRevealMs <= 0) { endWindowAnim(); return }
    animRevealing = true
    revealAnim.restart()
  }
  function endWindowAnim() {
    overlayStartTimer.stop()
    contentStartTimer.stop()
    maxFrameFallback.stop()
    moveAnim.stop()
    revealAnim.stop()
    winAnim.hide()
    contentAnim.visible = false
    animatingWindow = false
    animMoving = false
    animRevealing = false
    animRestoreShown = false
    animWaitFrames = 0
    animProgress = 0
    animReveal = 0
    animShot = ""
    CoreInfo.releaseWindowShots()
  }
  Timer {
    id: overlayStartTimer
    interval: 150
    onTriggered: window.beginWindowMove()
  }
  Timer {
    id: contentStartTimer
    // Give the compositor one frame to deliver the new window size before the snapshot starts moving.
    interval: 40
    onTriggered: window.beginWindowMove()
  }
  Timer {
    id: maxFrameFallback
    interval: 300
    onTriggered: {
      if (!window.animatingWindow) return
      if (window.animRestoreShown && window.windowMotion === "content") window.startWindowReveal()
      else if (!window.animMoving && !window.animRevealing) window.startWindowReveal()
    }
  }
  onFrameSwapped: {
    if (!animatingWindow) return
    if (windowMotion === "overlay" && animMaximize && animWaitFrames > 0) {
      // The maximized surface can differ from availableRect by a few pixels under DPI scaling; wait for the
      // window to actually take the maximized state/size, then for two painted frames before revealing it.
      if (visibility === Window.Maximized || Math.abs(width - animOldW) > 2 || Math.abs(height - animOldH) > 2) {
        animWaitFrames -= 1
        if (animWaitFrames === 0) startWindowReveal()
      }
    } else if (windowMotion === "content" && animRestoreShown && animWaitFrames > 0) {
      if (Math.abs(width - animGoalW) <= 4 && Math.abs(height - animGoalH) <= 4) {
        animWaitFrames -= 1
        if (animWaitFrames === 0) startWindowReveal()
      }
    }
  }
  NumberAnimation {
    id: moveAnim
    target: window
    property: "animProgress"
    from: 0
    to: 1
    duration: window.windowAnimMs
    easing.type: Easing.OutCubic
    onFinished: window.finishWindowMove()
  }
  NumberAnimation {
    id: revealAnim
    target: window
    property: "animReveal"
    from: 0
    to: 1
    duration: window.windowRevealMs
    easing.type: Easing.OutCubic
    onFinished: window.endWindowAnim()
  }

  // Overlay snapshot (Windows / X11): one click-through top-level window carrying the moving picture.
  Window {
    id: winAnim
    flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowTransparentForInput | Qt.WindowStaysOnTopHint | Qt.WindowDoesNotAcceptFocus
    color: "transparent"
    visible: false
    title: ""
    property bool warming: false
    Image {
      id: overlayShotImage
      source: window.windowMotion === "overlay" ? window.animShot : ""
      cache: false
      asynchronous: false
      smooth: true
      mipmap: true
      fillMode: Image.Stretch
      opacity: 1 - window.animReveal
      x: window.animFrom.x - winAnim.x + (window.animTo.x - window.animFrom.x) * window.animProgress
      y: window.animFrom.y - winAnim.y + (window.animTo.y - window.animFrom.y) * window.animProgress
      width: window.animFrom.width + (window.animTo.width - window.animFrom.width) * window.animProgress
      height: window.animFrom.height + (window.animTo.height - window.animFrom.height) * window.animProgress
    }
    onFrameSwapped: {
      if (winAnim.warming) {
        winAnim.warming = false
        if (!window.animatingWindow) winAnim.hide()
        return
      }
      if (window.animatingWindow && window.windowMotion === "overlay" && !window.animMoving &&
          overlayShotImage.status === Image.Ready)
        window.beginWindowMove()
    }
  }

  // Content snapshot (Wayland): the same picture drawn inside the real window, clipped to it.
  Item {
    id: contentAnim
    parent: Overlay.overlay
    anchors.fill: parent
    visible: false
    z: 10000
    clip: true
    opacity: 1 - window.animReveal
    Rectangle {
      anchors.fill: parent
      color: ThemeBridge.bg
    }
    Image {
      id: contentShotImage
      source: window.windowMotion === "content" ? window.animShot : ""
      cache: false
      asynchronous: false
      smooth: true
      mipmap: true
      fillMode: Image.Stretch
      readonly property real fromX: window.animMaximize ? Math.max(0, (window.width - window.animOldW) / 2) : 0
      readonly property real fromY: window.animMaximize ? Math.max(0, (window.height - window.animOldH) / 2) : 0
      readonly property real fromW: window.animMaximize ? Math.min(window.width, window.animOldW) : window.width
      readonly property real fromH: window.animMaximize ? Math.min(window.height, window.animOldH) : window.height
      readonly property real toX: window.animMaximize ? 0 : Math.max(0, (window.width - window.animGoalW) / 2)
      readonly property real toY: window.animMaximize ? 0 : Math.max(0, (window.height - window.animGoalH) / 2)
      readonly property real toW: window.animMaximize ? window.width : Math.min(window.width, window.animGoalW)
      readonly property real toH: window.animMaximize ? window.height : Math.min(window.height, window.animGoalH)
      x: fromX + (toX - fromX) * window.animProgress
      y: fromY + (toY - fromY) * window.animProgress
      width: fromW + (toW - fromW) * window.animProgress
      height: fromH + (toH - fromH) * window.animProgress
    }
  }

  // space around a card: 30 px across and 32 px down (compact 22 px), a little wider than Electron's gaps so the
  // empty space between cards is easier to grab for a selection rectangle
  readonly property real cardInsetX: viewMode === "compact" ? 11 : 15
  readonly property real cardInsetY: viewMode === "compact" ? 11 : 16

  // soft light and shade behind everything, as in the Electron app (values come from the core)
  AmbientBackground {}

  SettingsPanel {
    id: lookPanel
    miniPlayerOn: SettingsBridge.miniPlayerOn
  }

  ContentTypeDialog { id: contentDialog }  // "What are you adding?", then the folder picker
  UpdateDialog { id: updateDialog }
  // A newer release on GitHub, a finished download, or a failed download: the popup. A failed
  // check: the small red snackbar at the bottom.
  Connections {
    target: UpdateBridge
    function onUpdateFound() { updateDialog.open() }
    function onUpdateReady() { updateDialog.open() }
    function onDownloadFailed() { if (!updateDialog.opened) updateDialog.open() }
    function onCheckFailed() {
      updateSnackbar.opacity = 1
      updateSnackbarTimer.restart()
    }
  }
  Rectangle {
    id: updateSnackbar
    parent: Overlay.overlay
    z: 5000
    anchors.horizontalCenter: parent.horizontalCenter
    anchors.bottom: parent.bottom
    anchors.bottomMargin: 20
    width: Math.min(updateSnackbarText.implicitWidth + 28, window.width - 40)
    height: updateSnackbarText.implicitHeight + 12
    radius: height / 2
    color: "#d93025"
    opacity: 0
    visible: opacity > 0
    Behavior on opacity { NumberAnimation { duration: ThemeBridge.fastMs } }
    Text {
      id: updateSnackbarText
      anchors.centerIn: parent
      width: parent.width - 28
      text: UpdateBridge.errorMessage !== "" ? UpdateBridge.errorMessage : "Update check failed."
      color: "white"
      font.pixelSize: 12
      horizontalAlignment: Text.AlignHCenter
      wrapMode: Text.NoWrap
    }
  }
  Timer {
    id: updateSnackbarTimer
    interval: 3500
    onTriggered: updateSnackbar.opacity = 0
  }
  // "Rancha player or your own player?" when a video is opened with the "Ask me" preference.
  Connections {
    target: LibraryModel
    function onVideoChoiceRequested(name, path, hasCustomPlayer) {
      videoChoice.videoName = name
      videoChoice.videoPath = path
      videoChoice.hasCustomPlayer = hasCustomPlayer
      videoChoice.remember = false
      videoChoice.open()
    }
  }
  Popup {
    id: videoChoice
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape
    anchors.centerIn: Overlay.overlay
    width: Math.min(460, window.width - 40)
    padding: 22
    property string videoName: ""
    property string videoPath: ""
    property bool hasCustomPlayer: false
    property bool remember: false
    property bool answering: false
    onClosed: if (!videoChoice.answering) LibraryModel.cancelVideoChoice()
    Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.5) }
    background: Rectangle {
      radius: ThemeBridge.radius
      color: ThemeBridge.surface
      border.width: 1
      border.color: ThemeBridge.border
    }
    contentItem: ColumnLayout {
      spacing: 12
      Text { Layout.fillWidth: true; text: "Open this video with…"; color: ThemeBridge.text; font.family: ThemeBridge.fontBold; font.weight: Font.Bold; font.pixelSize: 18 }
      Text { Layout.fillWidth: true; text: videoChoice.videoName; color: ThemeBridge.text; font.pixelSize: 14; font.weight: Font.DemiBold; elide: Text.ElideRight }
      Text { Layout.fillWidth: true; text: videoChoice.videoPath; color: ThemeBridge.textDim; font.pixelSize: 11; wrapMode: Text.WrapAnywhere; maximumLineCount: 2; elide: Text.ElideMiddle }
      RowLayout {
        Layout.fillWidth: true
        Layout.topMargin: 4
        spacing: 10
        RButton {
          Layout.fillWidth: true
          primary: true
          icon: "film"
          text: "Rancha player"
          onClicked: {
            const remember = videoChoice.remember
            videoChoice.answering = true
            videoChoice.close()
            videoChoice.answering = false
            if (remember) SettingsBridge.videoPlayerChoice = "builtin"
            LibraryModel.answerVideoChoice(true)
          }
        }
        RButton {
          Layout.fillWidth: true
          icon: "play"
          text: videoChoice.hasCustomPlayer ? "My video player" : "System player"
          onClicked: {
            const remember = videoChoice.remember
            videoChoice.answering = true
            videoChoice.close()
            videoChoice.answering = false
            if (remember) SettingsBridge.videoPlayerChoice = "external"
            LibraryModel.answerVideoChoice(false)
          }
        }
      }
      RowLayout {
        Layout.fillWidth: true
        spacing: 10
        RSwitch { checked: videoChoice.remember; onToggled: (v) => videoChoice.remember = v }
        Text { Layout.fillWidth: true; text: "Remember my choice for next time"; color: ThemeBridge.text; font.pixelSize: 12; wrapMode: Text.WordWrap }
      }
      Text {
        Layout.fillWidth: true
        text: videoChoice.hasCustomPlayer
              ? "Your own player is set in Settings > Video player. You can change this choice there at any time."
              : "No external player is set, so the system's default video app will open it. Choose a player in Settings > Video player."
        color: ThemeBridge.textDim
        font.pixelSize: 11
        wrapMode: Text.WordWrap
      }
      RowLayout {
        Layout.fillWidth: true
        spacing: 8
        Item { Layout.fillWidth: true }
        RButton { text: "Cancel"; onClicked: videoChoice.close() }
      }
    }
  }
  FolderImportDialog {}                    // opens by itself while LibraryModel.folderImport is active
  SteamImportDialog {}                     // opens by itself while LibraryModel.steamImport is active (R10c)
  ItemEditorDialog {
    id: editor
    onItemSaved: (id, metadataApplied) => {
      if (id !== "" && !metadataApplied && LibraryModel.opensGameScreen(id)) autoMetadata.checkGame(id)
    }
  }
  // The right-click "Fetch metadata" for one item, without opening the full editor first.
  MetadataFetchDialog {
    id: quickMetadata
    property string itemId: ""
    onApplied: (result) => {
      const item = LibraryModel.itemById(quickMetadata.itemId)
      if (!item.id) return
      const data = {
        id: item.id,
        kind: item.kind,
        parentId: item.parentId || "",
        name: result.name !== undefined ? result.name : (item.name || ""),
        description: result.description !== undefined ? result.description : (item.description || ""),
        target: item.target || "",
        tags: result.tags !== undefined ? result.tags : (item.tags || []),
        hue: item.hue === undefined ? 0 : item.hue,
        coverFile: result.coverFile !== undefined ? result.coverFile : (item.coverFile || ""),
        wallpaperFile: result.wallpaperFile !== undefined ? result.wallpaperFile : (item.wallpaperFile || ""),
        emulator: item.emulator || "",
        core: item.core || ""
      }
      const problem = LibraryModel.saveItem(data)
      if (problem !== "") LibraryModel.showStatus(problem)
    }
  }
  MetadataAutoFetch {
    id: autoMetadata
    onFinished: (updated, failed, total, explicitRun) => {
      if (!explicitRun) return
      if (updated > 0)
        LibraryModel.showStatus(updated === 1 ? "Metadata fetched for 1 game."
                                              : "Metadata fetched for " + updated + " games.")
      else if (failed > 0)
        LibraryModel.showStatus("No metadata could be fetched for the selected games.")
    }
  }
  MoveDialog { id: moveDialog }
  HiddenGamesDialog { id: hiddenDialog }
  DeleteDialog { id: deleteDialog }
  BulkTagDialog { id: tagDialog }
  ItemMenu {
    id: itemMenu
    onEditRequested: (id) => editor.edit(id)
    onMoveRequested: (ids) => moveDialog.start(ids)
    onCopyRequested: (ids) => moveDialog.startCopy(ids)
    onDeleteRequested: (ids) => deleteDialog.start(ids)
    onTagRequested: (ids, mode) => tagDialog.start(ids, mode)
    onLaunchRequested: (id) => LibraryModel.launch(id)
    onHideRequested: (ids) => {
      const problem = LibraryModel.hideItems(ids)
      if (problem !== "") LibraryModel.showStatus(problem)
    }
    onFetchMetadataRequested: (ids) => {
      if (!ids || ids.length === 0) return
      if (ids.length === 1) window.openMetadataFor(ids[0])
      else autoMetadata.fetchForItems(ids)
    }
    onLocateRequested: (id, folder) => {
      if (folder) {
        locateFolder.itemId = id
        locateFolder.open()
        return
      }
      const item = LibraryModel.itemById(id)
      locateFile.itemId = id
      locateFile.nameFilters = LibraryModel.fileFilters(item.kind, (item.emulator || "") !== "")
      locateFile.open()
    }
  }
  FileDialog {  // "Locate file…": the new place of a missing item
    id: locateFile
    property string itemId: ""
    title: "Locate the file"
    fileMode: FileDialog.OpenFile
    onAccepted: LibraryModel.relocate(itemId, selectedFile)
  }
  FolderDialog {  // "Locate folder…" (a comic or book made of pictures)
    id: locateFolder
    property string itemId: ""
    title: "Locate the folder"
    onAccepted: LibraryModel.relocate(itemId, selectedFolder)
  }
  FileDialog {
    id: filesPicker
    title: "Choose the files to add"
    fileMode: FileDialog.OpenFiles
    nameFilters: LibraryModel.fileFilters("", false)
    onAccepted: LibraryModel.addFiles(selectedFiles)
  }
  Connections {
    target: LibraryModel
    function onFoldersToScan(paths) {
      // Music folders are taken whole: while the Music page is open, dropped folders are imported directly
      // (no content question, no tick-box preview).
      if (musicPage.visible) LibraryModel.addFolders(paths, "music")
      else contentDialog.askFor(paths)
    }
    function onRevealRow(row) { grid.positionViewAtIndex(row, GridView.Contain); list.positionViewAtIndex(row, ListView.Contain) }
    function onGameScreenRequested(id) { gameScreen.openFor(id) }
  }

  // Keys of the library (not while typing in a text field or while a dialog is open).
  readonly property bool libraryKeys: !gameScreen.visible && !LibraryModel.reader.active && !VideoPlayer.active && !bigPicture.opened && !(window.activeFocusItem instanceof TextInput) && !editor.opened && !moveDialog.opened
                                      && !deleteDialog.opened && !tagDialog.opened && !contentDialog.opened && !window.homeMode
  readonly property string singleId: LibraryModel.selectedCount === 1 ? LibraryModel.selectedIds[0] : ""
  Shortcut { sequence: "Ctrl+A"; enabled: window.libraryKeys; onActivated: LibraryModel.selectAllShown() }
  Shortcut { sequence: "Esc"; enabled: window.libraryKeys && LibraryModel.selectedCount > 0 && !reorderDrag.active; onActivated: LibraryModel.clearSelection() }
  Shortcut { sequence: "F2"; enabled: window.libraryKeys && window.singleId !== ""; onActivated: editor.edit(window.singleId) }
  Shortcut {
    sequence: "Del"
    enabled: window.libraryKeys && LibraryModel.selectedCount > 0
    onActivated: deleteDialog.start(LibraryModel.selectedIds)
  }
  Shortcut {
    sequences: ["Return", "Enter"]
    enabled: window.libraryKeys && window.singleId !== ""
    onActivated: { const row = LibraryModel.rowOf(window.singleId); if (row >= 0) LibraryModel.openRow(row) }
  }

  // a short message after a change ("Added 3 items in 1 collection."), gone after a few seconds
  Rectangle {
    id: toast
    parent: Overlay.overlay
    z: 10
    anchors.horizontalCenter: parent.horizontalCenter
    anchors.bottom: parent.bottom
    anchors.bottomMargin: 24
    visible: LibraryModel.status !== ""
    width: Math.min(toastText.implicitWidth + 36, window.width - 40)
    height: toastText.implicitHeight + 20
    radius: ThemeBridge.radiusSmall
    color: ThemeBridge.surface2
    border.color: ThemeBridge.border
    Text { id: toastText; anchors.centerIn: parent; width: parent.width - 36; text: LibraryModel.status; color: ThemeBridge.text; font.pixelSize: 13; wrapMode: Text.WordWrap; horizontalAlignment: Text.AlignHCenter }
    MouseArea { anchors.fill: parent; onClicked: LibraryModel.clearStatus() }
    Timer { running: toast.visible; interval: 5000; onTriggered: LibraryModel.clearStatus() }
  }

  // Files and folders dragged in from the file manager are added to the open folder (Home on the flat pages is
  // refused, as in the Electron app). Dialogs handle their own drops (a picture onto a cover), so a drop is not taken
  // while one is open. Folders go through "What are you adding?" and the preview, files are added at once.
  readonly property bool dialogOpen: editor.opened || moveDialog.opened || deleteDialog.opened || tagDialog.opened || videoChoice.opened
                                     || contentDialog.opened || LibraryModel.folderImport.active || gameScreen.visible
                                     || LibraryModel.reader.active || VideoPlayer.active
  DropArea {
    id: fileDrop
    anchors.fill: parent
    z: 999
    enabled: !window.dialogOpen && !bigPicture.opened && !VideoPlayer.active
    keys: ["text/uri-list"]
    onEntered: (drag) => { if (!drag.hasUrls) drag.accepted = false }
    onDropped: (drop) => {
      if (!drop.hasUrls) return
      if (!LibraryModel.canAdd) {
        LibraryModel.showStatus("Open Home or a collection first, then drop the files there.")
        return
      }
      drop.acceptProposedAction()
      LibraryModel.addFiles(drop.urls)
    }
  }
  Rectangle {  // the Electron .drop-overlay: the window dimmed, a dashed accent card in the middle
    parent: Overlay.overlay
    anchors.fill: parent
    z: 5
    visible: opacity > 0
    opacity: fileDrop.containsDrag ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: ThemeBridge.medMs; easing.type: Easing.OutCubic } }
    color: Qt.rgba(ThemeBridge.bg.r, ThemeBridge.bg.g, ThemeBridge.bg.b, 0.55)
    Rectangle {
      anchors.centerIn: parent
      width: dropText.implicitWidth + 80
      height: dropText.implicitHeight + 56
      radius: 18
      color: ThemeBridge.glassColor
      border.width: 2
      border.color: ThemeBridge.tint
      Text {
        id: dropText
        anchors.centerIn: parent
        text: LibraryModel.canAdd ? "Drop files to add them to “" + LibraryModel.folderName + "”"
                                  : "Open Home or a collection first, then drop the files there"
        color: ThemeBridge.text
        font.family: ThemeBridge.fontBold
        font.weight: Font.DemiBold
        font.pixelSize: 18
      }
    }
  }

  // A transparent layer BEHIND the cards/rows of a view: a press on empty space starts a file-manager style
  // selection rectangle. It sits inside the view's contentItem, so it scrolls with the items, and only takes
  // presses that miss every delegate. Holding Shift or Ctrl adds the rectangle's hits to the current selection.
  component MarqueeBackdrop: MouseArea {
    id: backdrop
    property var view
    property Item host
    acceptedButtons: Qt.LeftButton
    preventStealing: true
    property bool dragging: false
    property point startPoint: Qt.point(0, 0)
    property var baseIds: []

    function intersects(a, b) {
      return a.x < b.x + b.width && a.x + a.width > b.x && a.y < b.y + b.height && a.y + a.height > b.y
    }
    function applyRect(rect) {
      if (!view || !host) return
      host.marqueeRect = rect
      host.marqueeActive = true
      const hits = []
      for (let i = 0; i < view.count; ++i) {
        const it = view.itemAtIndex(i)
        if (!it) continue
        const p = it.mapToItem(host, 0, 0)
        const r = Qt.rect(p.x, p.y, it.width, it.height)
        if (!intersects(rect, r)) continue
        const data = LibraryModel.itemAt(i)
        if (data && data.id && hits.indexOf(data.id) < 0) hits.push(data.id)
      }
      let ids = baseIds.slice()
      for (const id of hits)
        if (ids.indexOf(id) < 0) ids.push(id)
      LibraryModel.setSelection(ids)
    }
    onPressed: (mouse) => {
      if (!view || !host || reorderDrag.engaged) return
      startPoint = mapToItem(host, mouse.x, mouse.y)
      dragging = false
      const keep = (mouse.modifiers & (Qt.ShiftModifier | Qt.ControlModifier)) !== 0
      baseIds = keep ? LibraryModel.selectedIds.slice() : []
    }
    onPositionChanged: (mouse) => {
      if (!pressed || !view || !host || reorderDrag.engaged || !host.marqueeEnabled) return
      const p = mapToItem(host, mouse.x, mouse.y)
      const dx = p.x - startPoint.x
      const dy = p.y - startPoint.y
      if (!dragging && Math.abs(dx) + Math.abs(dy) < 5) return
      dragging = true
      applyRect(Qt.rect(Math.min(startPoint.x, p.x), Math.min(startPoint.y, p.y), Math.abs(dx), Math.abs(dy)))
    }
    onReleased: (mouse) => {
      if (host) host.marqueeActive = false
      if (!view || !host) return
      if (dragging) {
        const p = mapToItem(host, mouse.x, mouse.y)
        const dx = p.x - startPoint.x
        const dy = p.y - startPoint.y
        applyRect(Qt.rect(Math.min(startPoint.x, p.x), Math.min(startPoint.y, p.y), Math.abs(dx), Math.abs(dy)))
        host.marqueeActive = false
      } else if ((mouse.modifiers & (Qt.ShiftModifier | Qt.ControlModifier)) === 0 && !reorderDrag.engaged) {
        LibraryModel.clearSelection()
      }
      dragging = false
    }
    onCanceled: {
      dragging = false
      if (host) host.marqueeActive = false
    }
  }

  // DRAG-TO-REORDER, as the Electron reorderDrag.ts: like moving apps on a phone's home screen. Pressing on a card and
  // moving 6 px lifts it: a copy (the ghost) follows the pointer while the other cards slide aside to open a gap, and
  // the dimmed original shows the place it will land in. Letting go glides the ghost into the gap and saves the order.
  // Held over the middle of a folder, a ring fills beside the pointer; after half a second the folder lights up and
  // letting go moves the item inside. Home and the sections in the sidebar, and the folders on the path above the
  // grid, take it at once. The selection travels together when the pressed item is part of it (a count on the ghost).
  // Near the top / bottom edge the view scrolls; Esc puts it back. Only in Custom order inside a folder
  // (LibraryModel.canReorder), like the Electron app.
  Item {
    id: reorderDrag
    anchors.fill: parent
    z: 900
    enabled: false  // never takes the mouse: the pressed card keeps it and reports every move

    property bool active: false     // following the pointer
    property bool engaged: false    // active, or the ghost is still gliding to its place
    property bool landing: false
    property bool lifted: false
    property bool stale: false      // the list was rebuilt while the ghost was gliding: its rows mean nothing now
    property bool snap: false       // the slid items go back to their places without an animation
    property real landScale: 1
    property var ids: []
    property var groupMap: ({})     // row -> true for the rows that travel
    property int groupSize: 0
    property int pressedRow: -1
    property int count: 0
    property var order: []          // the row shown at each place right now
    property var newIndex: null     // row -> its place right now; null = every row in its own place
    property int arrangedAt: 0      // the place of the first travelling row
    property int lastTarget: -1
    property int pendingTarget: -1
    property real pendingSince: 0
    property real px: 0             // the pointer in window coordinates...
    property real py: 0
    property real lx: 0             // ... and in this item's
    property real ly: 0
    property real offX: 0           // where the card was grabbed
    property real offY: 0
    property int hotRow: -1         // the folder under the pointer
    property bool hotReady: false   // ... held over it long enough
    property string sideHot: ""     // a folder in the sidebar or on the path ("@home" = Home)
    property Item sideItem: null
    property var ghostData: ({})
    property var folderCache: ({})

    readonly property var view: window.viewMode === "list" ? list : grid
    readonly property real rowPitch: 52 + list.spacing

    // How far the item of `row` is slid away from its own place (the delegates bind to this).
    function shiftOf(row, vertical) {
      const to = newIndex ? newIndex[row] : undefined
      if (to === undefined || to === row) return 0
      if (view === list) return vertical ? (to - row) * rowPitch : 0
      const c = grid.columns
      return vertical ? (Math.floor(to / c) - Math.floor(row / c)) * grid.cellHeight : (to % c - row % c) * grid.cellWidth
    }
    function slotRect(i) {  // a place, in the view's content coordinates
      if (view === list) return { x: 0, y: i * rowPitch, w: list.width - 12, h: 52 }
      const c = grid.columns
      return { x: (i % c) * grid.cellWidth, y: Math.floor(i / c) * grid.cellHeight, w: grid.cellWidth, h: grid.cellHeight }
    }
    function slotInWindow(i) {
      const r = slotRect(i)
      const p = view.contentItem.mapToItem(reorderDrag, r.x, r.y)
      return { x: p.x, y: p.y, w: r.w, h: r.h }
    }
    // The place under a content point, or -1; clamp: the nearest one (the space after the last item = the last place).
    function slotAt(cx, cy, clamp) {
      if (count === 0) return -1
      let i
      if (view === list) {
        const r = Math.floor(cy / rowPitch)
        if (!clamp && (r < 0 || cx < 0 || cx > list.width - 12)) return -1
        i = Math.max(0, r)
      } else {
        const c = grid.columns
        const col = Math.floor(cx / grid.cellWidth), r = Math.floor(cy / grid.cellHeight)
        if (!clamp && (col < 0 || col >= c || r < 0)) return -1
        i = Math.max(0, r) * c + Math.max(0, Math.min(c - 1, col))
      }
      if (i >= count) return clamp ? count - 1 : -1
      return i
    }
    function isFolderRow(row) {
      if (folderCache[row] === undefined) folderCache[row] = LibraryModel.itemAt(row).isFolder === true
      return folderCache[row]
    }
    // Home or a section in the sidebar, or a folder on the path, under a window point: {id, item}, or null.
    // The open folder itself takes nothing (the item is already there).
    function sideTargetAt(x, y) {
      const here = LibraryModel.currentId === "" ? "@home" : LibraryModel.currentId
      const entry = sidebar.dropTargetAt(x, y)
      if (entry) return entry.dropId !== here ? { id: entry.dropId, item: entry } : null
      const home = topBar.homeDropTargetAt(x, y)
      if (home) return here !== "@home" ? home : null
      const crumb = topBar.crumbTargetAt(x, y)
      if (crumb) return crumb
      return null
    }

    // d: the pressed delegate (its look is copied into the ghost)
    function start(row, x, y, d) {
      if (engaged || !d || !LibraryModel.canReorder()) return
      const item = LibraryModel.itemAt(row)
      if (!item.id) return
      ids = LibraryModel.dragGroup(item.id)
      const map = {}
      map[row] = true
      for (const id of ids) {
        const r = LibraryModel.rowOf(id)
        if (r >= 0) map[r] = true
      }
      groupSize = Math.max(ids.length, Object.keys(map).length)
      groupMap = map
      pressedRow = row
      count = view.count
      const o = []
      for (let r = 0; r < count; ++r) o.push(r)
      order = o
      newIndex = null
      arrangedAt = 0
      lastTarget = -1
      pendingTarget = -1
      folderCache = ({})
      stale = false
      ghostData = {
        name: d.name, kind: d.kind, initials: d.initials, subtitle: d.subtitle,
        coverUrl: d.coverUrl !== undefined ? d.coverUrl : "",
        topColor: d.topColor, bottomColor: d.bottomColor,
        glowColor: d.glowColor !== undefined ? d.glowColor : d.topColor,
        isFolder: d.isFolder, isFavorite: d.isFavorite, isMissing: d.isMissing
      }
      const q = reorderDrag.mapFromItem(null, x, y)
      const tl = d.mapToItem(reorderDrag, 0, 0)
      offX = q.x - tl.x
      offY = q.y - tl.y
      landAnim.stop()
      ghost.width = d.width
      ghost.height = d.height
      ghost.x = tl.x
      ghost.y = tl.y
      ghost.opacity = 0.96
      landing = false
      engaged = true
      active = true
      lifted = true
      SoundBridge.play("lift")
      move(x, y)
    }
    function move(x, y) {
      if (!active) return
      px = x
      py = y
      const q = reorderDrag.mapFromItem(null, x, y)
      lx = q.x
      ly = q.y
      update()
    }
    function update() {
      if (!active) return
      ghost.x = lx - offX
      ghost.y = ly - offY
      const side = sideTargetAt(px, py)
      if (side) {
        setHot(-1)
        sideHot = side.id
        sideItem = side.item
        return
      }
      sideHot = ""
      sideItem = null
      const v = view
      const vp = v.mapFromItem(null, px, py)
      if (vp.x < 0 || vp.x > v.width) { setHot(-1); return }  // beside the grid: everything stays where it is
      const c = v.contentItem.mapFromItem(null, px, py)
      const here = vp.y >= 0 && vp.y <= v.height ? slotAt(c.x, c.y, false) : -1
      const occupant = here >= 0 ? order[here] : -1
      let folderHot = -1
      if (occupant >= 0 && !groupMap[occupant] && isFolderRow(occupant)) {
        // the middle of a folder means "put it inside", its edges "next to it"
        const r = slotRect(here), inner = Math.min(r.w, r.h) * 0.2
        if (c.x > r.x + inner && c.x < r.x + r.w - inner && c.y > r.y + inner && c.y < r.y + r.h - inner) folderHot = occupant
      }
      setHot(folderHot)
      if (folderHot >= 0) return
      const target = slotAt(c.x, c.y, true)
      if (target < 0) return
      const there = order[target]
      if (target !== lastTarget && there !== undefined && !groupMap[there] && isFolderRow(there)) {
        // just brushing past a folder must not make it jump away: wait a moment before making room
        const now = Date.now()
        if (pendingTarget !== target) { pendingTarget = target; pendingSince = now }
        if (now - pendingSince >= 140) layout(target)
      } else {
        pendingTarget = -1
        layout(target)
      }
    }
    function setHot(row) {
      if (hotRow === row) return
      hotRow = row
      hotReady = false
      dwell.stop()
      ringFill.stop()
      ringProgress = 0
      if (row >= 0) { dwell.restart(); ringFill.restart() }
    }
    // Slides the items into the order for the travelling block placed at `target` (the Electron reorderMath.arrange).
    function layout(target) {
      if (target === lastTarget) return
      lastTarget = target
      const rest = [], moved = []
      for (let r = 0; r < count; ++r) (groupMap[r] ? moved : rest).push(r)
      const at = Math.max(0, Math.min(target, rest.length))
      const o = rest.slice(0, at).concat(moved, rest.slice(at))
      const index = []
      for (let i = 0; i < o.length; ++i) index[o[i]] = i
      order = o
      arrangedAt = at
      newIndex = index
    }
    function finish() {
      if (!active) return
      active = false
      dwell.stop()
      const moving = ids
      if (sideHot !== "" && sideItem) {  // into Home / a section / a folder on the path: it shrinks into it
        const target = sideHot === "@home" ? "" : sideHot
        const c = sideItem.mapToItem(reorderDrag, sideItem.width / 2, sideItem.height / 2)
        land(c.x - ghost.width / 2, c.y - ghost.height / 2, 0.2, true, () => moveInto(moving, target))
        return
      }
      if (hotRow >= 0 && hotReady) {  // into the folder under it
        const target = LibraryModel.itemAt(hotRow).id
        const s = slotInWindow(newIndex ? newIndex[hotRow] : hotRow)
        land(s.x + s.w / 2 - ghost.width / 2, s.y + s.h / 2 - ghost.height / 2, 0.2, true, () => moveInto(moving, target))
        return
      }
      setHot(-1)
      if (order.every((r, i) => r === i)) { goHome(); return }
      // glide into the gap, then save the order
      const s = slotInWindow(order.indexOf(pressedRow))
      const before = order[arrangedAt + groupSize]  // the row the block ends up right before (undefined = last)
      const last = count - 1
      land(s.x, s.y, 1, false, () => settle(() => {
        if (before !== undefined) LibraryModel.placeItems(moving, before, false)
        else LibraryModel.placeItems(moving, last, true)
        SoundBridge.play("drop")
      }))
    }
    // Ends the drag without sliding anything back: the slid cards drop their offsets in the same frame the new
    // order arrives, so nothing jumps (the Electron afterRefresh).
    function settle(action) {
      snap = true
      const changed = stale
      newIndex = null
      if (!changed && action) action()
      cleanup()
      snap = false
    }
    function goHome() {  // nothing changes: everything slides back and the ghost glides home
      active = false
      dwell.stop()
      setHot(-1)
      sideHot = ""
      sideItem = null
      newIndex = null
      lastTarget = -1
      const s = slotInWindow(pressedRow)
      land(s.x, s.y, 1, false, cleanup)
    }
    function cancel() { if (active) goHome() }
    function moveInto(moving, target) {
      settle(() => {
        const problem = LibraryModel.moveItems(moving, target)
        if (problem !== "") LibraryModel.showStatus(problem)  // the status line plays "notify"
        else SoundBridge.play("drop")
      })
    }
    function land(x, y, scale, fade, done) {
      landing = true
      landScale = scale
      landAnim.done = done
      landX.to = x
      landY.to = y
      landFade.to = fade ? 0 : ghost.opacity
      landAnim.restart()
    }
    function cleanup() {
      active = false
      engaged = false
      landing = false
      lifted = false
      stale = false
      dwell.stop()
      ringFill.stop()
      hotRow = -1
      hotReady = false
      sideHot = ""
      sideItem = null
      newIndex = null
      order = []
      groupMap = ({})
      groupSize = 0
      ids = []
      folderCache = ({})
      lastTarget = -1
      pendingTarget = -1
    }

    property real ringProgress: 0
    NumberAnimation { id: ringFill; target: reorderDrag; property: "ringProgress"; from: 0; to: 1; duration: 500 }
    Timer { id: dwell; interval: 500; onTriggered: reorderDrag.hotReady = true }
    // Every frame while dragging, in step with the screen (60, 144 Hz...; a 16 ms Timer was not, so the ghost and the
    // scroll stuttered): auto-scroll near the edges (64 px zone, up to 18 px per 1/60 s at any refresh rate), then look again.
    FrameAnimation {
      running: reorderDrag.active
      onTriggered: {
        const v = reorderDrag.view
        const p = v.mapFromItem(null, reorderDrag.px, reorderDrag.py)
        const k = Math.min(3, frameTime * 60)  // this frame's share of a 60 Hz frame
        if (p.x >= 0 && p.x <= v.width) {
          let step = 0
          if (p.y < 64) step = -18 * k * Math.min(1, (64 - p.y) / 64)
          else if (p.y > v.height - 64) step = 18 * k * Math.min(1, (p.y - v.height + 64) / 64)
          if (step !== 0) {
            const top = v.originY, bottom = v.originY + Math.max(0, v.contentHeight - v.height)
            v.contentY = Math.max(top, Math.min(bottom, v.contentY + step))
          }
        }
        reorderDrag.update()
      }
    }
    Shortcut { sequence: "Esc"; enabled: reorderDrag.active; onActivated: reorderDrag.cancel() }
    Connections {  // the list was rebuilt by something else: the rows of this drag mean nothing now
      target: LibraryModel
      function onModelReset() {
        if (!reorderDrag.engaged) return
        if (reorderDrag.landing) reorderDrag.stale = true
        else { landAnim.stop(); reorderDrag.settle(null) }
      }
    }
    ParallelAnimation {  // the ghost glides to where it lands (.reorder-ghost.landing: 260 ms)
      id: landAnim
      property var done: null
      NumberAnimation { id: landX; target: ghost; property: "x"; duration: 260; easing.type: Easing.OutQuint }
      NumberAnimation { id: landY; target: ghost; property: "y"; duration: 260; easing.type: Easing.OutQuint }
      NumberAnimation { id: landFade; target: ghost; property: "opacity"; duration: 260 }
      onFinished: {
        const f = done
        done = null
        if (f) f()
      }
    }

    Item {  // the ghost: a copy of the pressed card under the pointer
      id: ghost
      visible: reorderDrag.engaged
      opacity: 0.96
      Item {
        id: ghostBody
        // 64 px larger than the card on every side (same centre, so it still turns and grows around the card's middle)
        anchors.fill: parent
        anchors.margins: -64
        readonly property bool card: reorderDrag.view === grid
        // The whole lifted card is drawn flat into one texture first, with 64 px of empty room on every side, and
        // only that texture is turned and scaled. Rotating the cover itself left its picture's edges on the edge of
        // its own texture, where nothing is smoothed: the tilted right edge came out as a jagged, cut-off staircase.
        // Inside the padded texture every edge is surrounded by transparent pixels and is filtered like in a browser.
        // The room is large enough for the shadow (16 px down, 40 px blur). The room is real size here, not a
        // layer.sourceRect: a sourceRect larger than the item squeezes the whole texture into the item, which made
        // the lifted card shrink.
        layer.enabled: reorderDrag.engaged
        layer.smooth: true
        // .reorder-ghost.lifted: scale(1.07) rotate(-1.5deg); .into (over a folder): scale(.82); landing: back to 1
        scale: reorderDrag.landing ? reorderDrag.landScale
               : reorderDrag.hotReady || reorderDrag.sideHot !== "" ? 0.82 : reorderDrag.lifted ? (card ? 1.07 : 1.02) : 1
        rotation: reorderDrag.lifted && !reorderDrag.landing && card ? -1.5 : 0
        Behavior on scale { NumberAnimation { duration: 200; easing.type: Easing.BezierSpline; easing.bezierCurve: [0.34, 1.56, 0.64, 1, 1, 1] } }
        Behavior on rotation { NumberAnimation { duration: 180 } }

        Item {  // the card itself, at its own size inside the padded room
        anchors.fill: parent
        anchors.margins: 64

        Rectangle {  // its shadow (0 18px 38px rgba(0,0,0,.5)), under the cover only
          // 2 px inside the cover: at the cover's same size its dark fill peeked out as a dark rim around the
          // soft rounded edge of the picture
          readonly property real fullW: ghostBody.card ? parent.width - 2 * window.cardInsetX : parent.width
          readonly property real fullH: ghostBody.card ? (grid.compactView ? fullW : fullW * 1.5) : parent.height
          x: (ghostBody.card ? window.cardInsetX : 0) + 2
          y: (ghostBody.card ? window.cardInsetY : 0) + 2
          width: fullW - 4
          height: fullH - 4
          radius: ghostBody.card ? ThemeBridge.radius : ThemeBridge.radiusSmall
          antialiasing: true
          color: ThemeBridge.surface2
          opacity: reorderDrag.landing ? 0 : 1
          Behavior on opacity { NumberAnimation { duration: 200 } }
          layer.enabled: reorderDrag.engaged
          layer.smooth: true
          layer.effect: MultiEffect {
            shadowEnabled: true
            shadowColor: Qt.rgba(0, 0, 0, 0.5)
            shadowBlur: 1.0
            blurMax: 40
            shadowVerticalOffset: 16
            autoPaddingEnabled: true
          }
        }
        CoverCard {
          anchors.fill: parent
          visible: ghostBody.card
          name: reorderDrag.ghostData.name || ""
          kind: reorderDrag.ghostData.kind || ""
          initials: reorderDrag.ghostData.initials || ""
          subtitle: reorderDrag.ghostData.subtitle || ""
          coverUrl: reorderDrag.ghostData.coverUrl || ""
          topColor: reorderDrag.ghostData.topColor || "#5b6478"
          bottomColor: reorderDrag.ghostData.bottomColor || "#2b3040"
          glowColor: reorderDrag.ghostData.glowColor || "#5b6478"
          isFolder: reorderDrag.ghostData.isFolder === true
          isFavorite: reorderDrag.ghostData.isFavorite === true
          isSelected: false
          isMissing: reorderDrag.ghostData.isMissing === true
          storeNotInstalled: reorderDrag.ghostData.storeNotInstalled === true
          isRunning: reorderDrag.ghostData.isRunning === true
          compact: grid.compactView
          insetX: window.cardInsetX
          insetY: window.cardInsetY
        }
        Rectangle {  // a row of the list view
          anchors.fill: parent
          visible: !ghostBody.card
          radius: ThemeBridge.radiusSmall
          color: ThemeBridge.surface2
          border.width: 1
          border.color: ThemeBridge.tint
          Rectangle {
            id: ghostThumb
            x: 8
            anchors.verticalCenter: parent.verticalCenter
            width: 34; height: 40; radius: 7
            gradient: Gradient {
              GradientStop { position: 0; color: reorderDrag.ghostData.topColor || "#5b6478" }
              GradientStop { position: 1; color: reorderDrag.ghostData.bottomColor || "#2b3040" }
            }
            Text { anchors.centerIn: parent; text: reorderDrag.ghostData.initials || ""; color: "white"; font.pixelSize: 12; font.family: ThemeBridge.fontBold; font.weight: Font.Bold }
          }
          Text {
            anchors.left: ghostThumb.right; anchors.leftMargin: 14; anchors.right: parent.right; anchors.rightMargin: 14
            anchors.verticalCenter: parent.verticalCenter
            text: reorderDrag.ghostData.name || ""
            elide: Text.ElideRight
            color: ThemeBridge.text
            font.family: ThemeBridge.fontBold; font.weight: Font.DemiBold; font.pixelSize: 15
          }
        }
        Rectangle {  // .reorder-count: how many items travel
          visible: reorderDrag.groupSize > 1
          x: (ghostBody.card ? parent.width - window.cardInsetX : parent.width) - width + 8
          y: (ghostBody.card ? window.cardInsetY : 0) - 8
          width: Math.max(24, countText.implicitWidth + 14)
          height: 24
          radius: 12
          color: ThemeBridge.tint
          Text {
            id: countText
            anchors.centerIn: parent
            text: reorderDrag.groupSize
            color: ThemeBridge.tintInk
            font.pixelSize: 13
            font.weight: Font.Bold
          }
        }
        }  // the card
      }
    }

    Item {  // .reorder-badge: a folder beside the pointer; its ring fills while held over a folder, then it pops
      id: ringBadge
      readonly property bool ready: reorderDrag.hotReady || reorderDrag.sideHot !== ""
      visible: reorderDrag.active && (reorderDrag.hotRow >= 0 || reorderDrag.sideHot !== "")
      x: reorderDrag.lx + 16
      y: reorderDrag.ly + 16
      width: 44
      height: 44
      scale: !visible ? 0.6 : ready ? 1.18 : 1
      Behavior on scale { NumberAnimation { duration: 220; easing.type: Easing.BezierSpline; easing.bezierCurve: [0.34, 1.56, 0.64, 1, 1, 1] } }
      Rectangle {
        anchors.centerIn: parent
        width: 41
        height: 41
        radius: width / 2
        color: ringBadge.ready ? ThemeBridge.tint : Qt.rgba(20 / 255, 22 / 255, 30 / 255, 0.9)
        border.width: 3
        border.color: ringBadge.ready ? ThemeBridge.tint : Qt.rgba(1, 1, 1, 0.18)
      }
      Shape {
        anchors.fill: parent
        visible: !ringBadge.ready
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
          strokeColor: ThemeBridge.tint
          strokeWidth: 3
          fillColor: "transparent"
          capStyle: ShapePath.RoundCap
          PathAngleArc { centerX: 22; centerY: 22; radiusX: 19; radiusY: 19; startAngle: -90; sweepAngle: 360 * reorderDrag.ringProgress }
        }
      }
      Icon {
        anchors.centerIn: parent
        name: "folder"
        size: 20
        color: ringBadge.ready ? ThemeBridge.tintInk : Qt.rgba(1, 1, 1, 0.85)
      }
    }
  }

  // Song tags/covers changed (tag editor, rescan, lyrics): library views that show audio rows (All items,
  // Recent, Favorites, folders) repaint their title, initials, subtitle and cover.
  Connections {
    target: SongListModel
    function onDataChanged() { LibraryModel.refreshAudioMetadata() }
    function onModelReset() { LibraryModel.refreshAudioMetadata() }
  }

  ColumnLayout {
    anchors.fill: parent
    spacing: 0

    // A click anywhere outside the music search box takes the focus off it (clicks on MouseAreas do not
    // move the keyboard focus on their own). The handler only observes: it never takes the click.
    TapHandler {
      acceptedButtons: Qt.AllButtons
      onTapped: (point, button) => musicPage.blurSearchOutside(point.position.x, point.position.y)
    }

    TopBar {
      id: topBar
      Layout.fillWidth: true
      sidebarWidth: window.sidebarWidth
      sidebarExpanded: !SettingsBridge.sidebarCollapsed
      musicMode: musicPage.visible || window.homeMode
      musicLibraryMode: musicPage.visible && musicPage.playerHidden
      homeMode: window.homeMode
      shownCount: grid.count
      dragState: reorderDrag
      miniPlayerOn: SettingsBridge.miniPlayerOn
      viewMode: window.viewMode
      cardWidth: window.cardWidth
      onHomeContextRequested: (x, y) => sidebar.openSectionMenu("", "", x, y)
      onViewModeSelected: (mode) => SettingsBridge.setSectionViewMode(window.layoutKey, mode)
      onCardWidthSelected: (value) => SettingsBridge.setSectionCardSize(window.layoutKey, Math.round(value))
      onHiddenGamesClicked: hiddenDialog.open()
      onManageStoresClicked: {
        lookPanel.pickTab("gameStores")
        if (!lookPanel.opened) lookPanel.open()
      }
      // Both bulk adds fit the open section: the folder question only offers its kinds, the file picker its files.
      onAddFolderClicked: contentDialog.ask(topBar.addSection)
      onAddFilesClicked: {
        filesPicker.nameFilters = window.sectionFileFilters(topBar.addSection)
        filesPicker.open()
      }
      onCreateClicked: (kind, rom) => editor.create(kind, rom)
    }

    RowLayout {
      Layout.fillWidth: true
      Layout.fillHeight: true
      spacing: 0

      Sidebar {
        id: sidebar
        dropHot: reorderDrag.sideHot
        Layout.fillHeight: true
        Layout.preferredWidth: window.sidebarWidth
        onSettingsClicked: lookPanel.opened ? lookPanel.close() : lookPanel.open()
        onBigPictureClicked: bigPicture.open()
        onVideoPlayerClicked: { if (lookPanel.opened) lookPanel.close(); if (bigPicture.opened) bigPicture.close(); VideoPlayer.show() }
      }

      ColumnLayout {
        Layout.fillWidth: true
        Layout.fillHeight: true
        spacing: 0

      // The Music section (R11) shows its own page (playlists, queue, song list, now playing) instead of cards.
      MusicPage {
        id: musicPage
        visible: topBar.addVisible && topBar.addSection === "music"
        Layout.fillWidth: true
        Layout.fillHeight: true
        viewMode: window.viewMode
        cardWidth: window.cardWidth
        onAddFolderRequested: contentDialog.ask("music")
        miniPlayerOn: SettingsBridge.miniPlayerOn
        onMiniPlayerToggled: SettingsBridge.miniPlayerOn = !SettingsBridge.miniPlayerOn
        onMusicSettingsRequested: { lookPanel.pickTab("music"); if (!lookPanel.opened) lookPanel.open() }
        onAddFilesRequested: {
          filesPicker.nameFilters = window.sectionFileFilters("music")
          filesPicker.open()
        }
      }

      // Home: the spotlight page (greeting, hero, Continue and Recently added) built from the real library.
      HomePage {
        id: homePage
        visible: window.homeMode
        Layout.fillWidth: true
        Layout.fillHeight: true
        onAddFolderRequested: contentDialog.ask("")
        onAddFilesRequested: {
          filesPicker.nameFilters = window.sectionFileFilters("")
          filesPicker.open()
        }
      }

      // the items of the open folder
      Item {
        id: libraryArea
        visible: !musicPage.visible && !window.homeMode
        Layout.fillWidth: true
        Layout.fillHeight: true
        // The clip is here, around the margins of the grid, not on the grid itself: a hovered or selected card in the
        // first or last column, a lit-up folder and the cards sliding aside during a drag reach a few pixels past
        // the grid's own edges and were cut off there.
        clip: true
        // File-manager style mouse selection (drag a rectangle from empty space / the gaps between items) on
        // every library view, including All items, Favorites, Recent and search results.
        readonly property bool marqueeEnabled: true
        property bool marqueeActive: false
        property rect marqueeRect: Qt.rect(0, 0, 0, 0)
        // Smooth wheel/touchpad scrolling; the views are not draggable with the mouse (that gesture selects).
        GridView {
          id: grid
          anchors.fill: parent
          anchors.leftMargin: 15
          anchors.rightMargin: 6
          anchors.topMargin: 4
          visible: window.viewMode !== "list"
          clip: false
          interactive: false   // no click-drag scrolling: dragging on empty space draws the selection rectangle
          boundsBehavior: Flickable.StopAtBounds
          model: LibraryModel
          readonly property bool compactView: window.viewMode === "compact"
          readonly property real wanted: compactView ? window.cardWidth * 0.62 : window.cardWidth
          readonly property int columns: Math.max(1, Math.floor(width / wanted))
          cellWidth: Math.floor(width / columns)
          // cover (2:3, or square when compact) + 10 px + the text block (40 px; compact 20) + the gaps around the card
          cellHeight: (cellWidth - 2 * window.cardInsetX) * (compactView ? 1.0 : 1.5) + 2 * window.cardInsetY + 10 + (compactView ? 20 : 40)
          ScrollBar.vertical: RScrollBar {}
          SmoothWheel {
            flickable: grid
            notchPixels: Math.min(2.5 * grid.cellHeight, 0.5 * grid.height)
          }
          delegate: CoverCard {
            id: cardDelegate
            required property int index
            width: grid.cellWidth
            height: grid.cellHeight
            compact: grid.compactView
            insetX: window.cardInsetX
            insetY: window.cardInsetY
            reordering: reorderDrag.engaged
            dragOrigin: reorderDrag.engaged && reorderDrag.groupMap[index] === true
            dropHot: reorderDrag.hotReady && reorderDrag.hotRow === index
            // slides aside while another card is dragged (.reordering .card: translate 300 ms, a little overshoot)
            transform: Translate {
              x: reorderDrag.shiftOf(cardDelegate.index, false)
              y: reorderDrag.shiftOf(cardDelegate.index, true)
              Behavior on x { enabled: !reorderDrag.snap; NumberAnimation { duration: 300; easing.type: Easing.BezierSpline; easing.bezierCurve: [0.34, 1.35, 0.5, 1, 1, 1] } }
              Behavior on y { enabled: !reorderDrag.snap; NumberAnimation { duration: 300; easing.type: Easing.BezierSpline; easing.bezierCurve: [0.34, 1.35, 0.5, 1, 1, 1] } }
            }
            onActivated: LibraryModel.openRow(index)
            onClicked: (ctrl, shift) => LibraryModel.clickRow(index, ctrl, shift)
            onMenuRequested: itemMenu.popupFor(index)
            onFavoriteToggled: LibraryModel.toggleFavorite(index)
            onDragStarted: (x, y) => reorderDrag.start(index, x, y, cardDelegate)
            onDragMoved: (x, y) => reorderDrag.move(x, y)
            onDragEnded: reorderDrag.finish()
          }
        }

        ListView {
          id: list
          anchors.fill: parent
          anchors.leftMargin: 24
          anchors.rightMargin: 12
          anchors.topMargin: 4
          visible: window.viewMode === "list"
          clip: true
          spacing: 10
          interactive: false   // no click-drag scrolling: dragging on empty space draws the selection rectangle
          boundsBehavior: Flickable.StopAtBounds
          model: LibraryModel
          ScrollBar.vertical: RScrollBar {}
          SmoothWheel {
            flickable: list
            notchPixels: 2.5 * (52 + list.spacing)
          }
          delegate: Rectangle {
            id: rowDelegate
            required property int index
            required property string name
            required property string kind
            required property string initials
            required property string subtitle
            required property string coverUrl
            required property color topColor
            required property color bottomColor
            required property bool isFavorite
            required property bool isFolder
            required property bool isSelected
            required property bool isMissing
            required property bool storeNotInstalled
            required property bool isRunning
            readonly property bool dragOrigin: reorderDrag.engaged && reorderDrag.groupMap[index] === true
            readonly property bool dropHot: reorderDrag.hotReady && reorderDrag.hotRow === index
            width: list.width - 12
            height: 52
            radius: ThemeBridge.radiusSmall
            // the place it came from is dimmed; a folder that will take the dragged item lights up
            opacity: dragOrigin ? 0.28 : storeNotInstalled ? 0.68 : 1
            border.width: dropHot || dragOrigin || isRunning ? 2 : 0
            border.color: isRunning && !dropHot && !dragOrigin ? "#4ade80" : ThemeBridge.tint
            color: dropHot ? Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.28)
                   : isSelected ? Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.22)
                   : rowArea.containsMouse && !reorderDrag.engaged ? Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.07) : "transparent"
            transform: Translate {
              y: reorderDrag.shiftOf(rowDelegate.index, true)
              Behavior on y { enabled: !reorderDrag.snap; NumberAnimation { duration: 300; easing.type: Easing.BezierSpline; easing.bezierCurve: [0.34, 1.35, 0.5, 1, 1, 1] } }
            }
            MouseArea {
              id: rowArea
              anchors.fill: parent
              hoverEnabled: true
              cursorShape: Qt.PointingHandCursor
              acceptedButtons: Qt.LeftButton | Qt.RightButton
              preventStealing: true
              // drag-to-reorder, as on the cards
              property point pressPoint
              property bool dragging: false
              property bool justDragged: false
              onPressed: (event) => { pressPoint = Qt.point(event.x, event.y); dragging = false; justDragged = false }
              onPositionChanged: (event) => {
                if (!(event.buttons & Qt.LeftButton)) return
                const at = mapToItem(null, event.x, event.y)
                if (dragging) { reorderDrag.move(at.x, at.y); return }
                if (Math.abs(event.x - pressPoint.x) + Math.abs(event.y - pressPoint.y) < 6) return
                dragging = true
                reorderDrag.start(index, at.x, at.y, rowDelegate)
              }
              onReleased: if (dragging) { dragging = false; justDragged = true; reorderDrag.finish() }
              onCanceled: if (dragging) { dragging = false; reorderDrag.finish() }
              // the same rules as a card: a click selects (a folder opens), a double-click opens
              onClicked: (event) => {
                if (justDragged) { justDragged = false; return }
                if (event.button === Qt.RightButton) { itemMenu.popupFor(index); return }
                const ctrl = (event.modifiers & Qt.ControlModifier) !== 0
                const shift = (event.modifiers & Qt.ShiftModifier) !== 0
                if (isFolder && !ctrl && !shift) LibraryModel.openRow(index)
                else LibraryModel.clickRow(index, ctrl, shift)
              }
              onDoubleClicked: (event) => { if (event.button === Qt.LeftButton && !isFolder) LibraryModel.openRow(index) }
            }
            Item {
              id: thumb
              x: 8
              anchors.verticalCenter: parent.verticalCenter
              width: 34; height: 40
              opacity: isMissing ? 0.5 : 1
              Rectangle {
                anchors.fill: parent
                radius: 7
                visible: rowCover.status !== Image.Ready
                gradient: Gradient {
                  GradientStop { position: 0; color: topColor }
                  GradientStop { position: 1; color: bottomColor }
                }
              }
              Rectangle {
                id: rowCoverMask
                anchors.fill: parent
                radius: 7
                visible: false
                layer.enabled: true
                layer.smooth: true
              }
              Image {
                id: rowCover
                anchors.fill: parent
                source: coverUrl
                visible: status === Image.Ready
                asynchronous: true
                smooth: true
                fillMode: Image.PreserveAspectCrop
                sourceSize.width: 68
                sourceSize.height: 80
                layer.enabled: visible
                layer.smooth: true
                layer.effect: MultiEffect { maskEnabled: true; maskSource: rowCoverMask; maskThresholdMin: 0.5; maskSpreadAtMin: 1.0 }
              }
              Text {
                anchors.centerIn: parent
                visible: rowCover.status !== Image.Ready
                text: initials
                color: "white"
                font.pixelSize: 12
                font.family: ThemeBridge.fontBold
                font.weight: Font.Bold
              }
            }
            Text {
              id: rowName
              anchors.left: thumb.right; anchors.leftMargin: 14; anchors.verticalCenter: parent.verticalCenter
              text: name; color: isMissing || storeNotInstalled ? ThemeBridge.textDim : ThemeBridge.text
              font.family: ThemeBridge.fontBold; font.weight: Font.DemiBold; font.pixelSize: 15
            }
            Rectangle {  // "Missing": the file was not found
              visible: isMissing
              anchors.left: rowName.right; anchors.leftMargin: 8; anchors.verticalCenter: parent.verticalCenter
              width: pillText.implicitWidth + 16; height: pillText.implicitHeight + 2; radius: height / 2
              color: "#ffb454"
              Text { id: pillText; anchors.centerIn: parent; text: "Missing"; color: "#2b1500"; font.pixelSize: 11; font.weight: Font.Bold }
            }
            Rectangle {  // "Not installed": owned in a connected store but not installed
              visible: storeNotInstalled && !isMissing
              anchors.left: rowName.right; anchors.leftMargin: 8; anchors.verticalCenter: parent.verticalCenter
              width: notInstalledRowText.implicitWidth + 16; height: notInstalledRowText.implicitHeight + 2; radius: height / 2
              color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.12)
              border.width: 1
              border.color: ThemeBridge.border
              Text { id: notInstalledRowText; anchors.centerIn: parent; text: "Not installed"; color: ThemeBridge.textDim; font.pixelSize: 11; font.weight: Font.Bold }
            }
            Rectangle {  // "Playing": the game is running
              visible: isRunning
              anchors.left: rowName.right; anchors.leftMargin: 8; anchors.verticalCenter: parent.verticalCenter
              width: playingRowText.implicitWidth + 16; height: playingRowText.implicitHeight + 2; radius: height / 2
              color: "#4ade80"
              Text { id: playingRowText; anchors.centerIn: parent; text: "Playing"; color: "#052e16"; font.pixelSize: 11; font.weight: Font.Bold }
            }
            Text {
              anchors.right: star.left; anchors.rightMargin: 20; anchors.verticalCenter: parent.verticalCenter
              text: subtitle !== "" ? subtitle : LibraryModel.kindLabel(kind); color: ThemeBridge.textDim; font.pixelSize: 13
            }
            Item {
              id: star
              anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter
              width: 24; height: 24
              Icon { anchors.centerIn: parent; name: "star"; size: 18; lineWidth: 2; color: isFavorite ? "#ffd166" : ThemeBridge.textDim }
              MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: LibraryModel.toggleFavorite(index) }
            }
          }
        }

        // The selection box drawn over the cards/rows while dragging from empty space.
        Rectangle {
          visible: libraryArea.marqueeActive
          x: libraryArea.marqueeRect.x
          y: libraryArea.marqueeRect.y
          width: libraryArea.marqueeRect.width
          height: libraryArea.marqueeRect.height
          z: 50
          radius: 2
          antialiasing: true
          color: Qt.rgba(ThemeBridge.accentColor.r, ThemeBridge.accentColor.g, ThemeBridge.accentColor.b, 0.16)
          border.width: 1.5
          border.color: ThemeBridge.accentColor
          opacity: 0.95
        }
        // One hit area behind the views: a drag that starts on empty space (or the gaps between cards/rows)
        // reaches it because the views no longer scroll by click-dragging.
        MarqueeBackdrop {
          anchors.fill: parent
          z: -1
          host: libraryArea
          view: window.viewMode === "list" ? list : grid
        }

        Text {
          anchors.centerIn: parent
          visible: grid.count === 0
          text: LibraryModel.query.trim() !== "" ? "Nothing found"
                : LibraryModel.selectedTags.length > 0 ? "No items have all of these tags"
                : LibraryModel.viewType === "favorites" ? "No favorites yet"
                : LibraryModel.viewType === "recent" ? "Nothing opened yet"
                : "This folder is empty"
          color: ThemeBridge.textDim
        }
      }
    }
  }
  }

  // The console-style screen of a game (double-click a game; apps in Applications start at once). Above everything.
  GameScreen { id: gameScreen; miniPlayerOn: SettingsBridge.miniPlayerOn }
  ReaderView { id: readerView; miniPlayerOn: SettingsBridge.miniPlayerOn }  // the built-in comic / manga / PDF reader (R6); shows itself while a book is open

  // The built-in video player (libmpv): lazy-loaded on first use so no OpenGL render context exists at startup.
  property bool videoScreenLoaded: false
  Connections {
    target: VideoPlayer
    function onActiveChanged() { if (VideoPlayer.active) window.videoScreenLoaded = true }
  }
  Loader {
    id: videoScreenLoader
    anchors.fill: parent
    z: 1300
    active: window.videoScreenLoaded
    visible: VideoPlayer.active
    sourceComponent: VideoPlayerScreen { }
  }

  // Big Picture (R7): full-screen cross menu, opened from the sidebar. Games, the reader and the video player stay above it.
  BigPicture {
    id: bigPicture
    miniPlayerOn: SettingsBridge.miniPlayerOn
    onMiniPlayerToggled: SettingsBridge.miniPlayerOn = !SettingsBridge.miniPlayerOn
    // Only a game screen, the reader, the video player or a real dialog disables Big Picture's keys and pad. The
    // screen itself is NOT part of `dialogOpen` (that would switch its own shortcuts off).
    overlayOpen: gameScreen.visible || LibraryModel.reader.active || VideoPlayer.active || window.dialogOpen
  }
}
