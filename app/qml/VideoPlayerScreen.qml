import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Effects
import QtQuick.Layouts
import Rancha

// The built-in film / anime player: full-window overlay, dark cinematic chrome over the theme's accent color.
// libmpv draws the video in VideoSurface; this screen drives VideoPlayer (playlist, tracks, subtitles, picture
// adjustments, A-B loop, screenshots, resume). It is loaded lazily by Main.qml on the first use so no OpenGL
// render context is created at startup.
Item {
  id: root
  anchors.fill: parent
  visible: VideoPlayer.active
  clip: true
  focus: true

  readonly property var win: Window.window
  readonly property bool isFullScreen: win !== null && win.visibility === Window.FullScreen
  readonly property bool dialogVisible: openDialog.visible || folderDialog.visible || subtitleDialog.visible || subtitleSearchPopup.visible
  readonly property bool comboOpen: secondaryCombo.popup.visible || hwCombo.popup.visible || toneCombo.popup.visible || audioDeviceCombo.popup.visible || audioEffectCombo.popup.visible
  readonly property bool shortcutsActive: VideoPlayer.active && !dialogVisible && !comboOpen && !helpVisible
  readonly property bool transportKeys: shortcutsActive && panel === ""
  readonly property bool escActive: VideoPlayer.active && !dialogVisible && !comboOpen
  readonly property bool compact: root.miniMode || root.width < 640

  property string panel: ""            // "", "playlist", "subtitles", "tracks", "video"
  property string shownPanel: ""       // last tab, kept on screen while the drawer slides out
  property bool chromeVisible: true
  property bool seekDragging: false
  property bool dropActive: false
  property int savedVisibility: Window.Windowed
  property int fullscreenSavedX: 0
  property int fullscreenSavedY: 0
  property int fullscreenSavedW: 0
  property int fullscreenSavedH: 0
  property int fullscreenRestoreToken: 0
  property string toastText: ""
  property bool toastVisible: false
  property bool resumeBannerVisible: false
  property double resumedAt: 0
  property string previewPath: ""
  property bool miniMode: false
  property int miniRestoreToken: 0
  property int savedX: 0
  property int savedY: 0
  property int savedW: 0
  property int savedH: 0
  property int savedWindowVisibility: Window.Windowed
  property real savedMinW: 900
  property real savedMinH: 600
  property var savedFlags: null
  property bool topBarHovered: false
  property bool bottomBarHovered: false
  property bool helpVisible: false
  property int playlistDragIndex: -1
  property int playlistDropIndex: -1

  readonly property var secondaryOptions: {
    const list = [{ text: "Off", value: 0 }];
    const tracks = VideoPlayer.subtitleTracks;
    for (let i = 0; i < tracks.length; ++i) {
      const t = tracks[i];
      list.push({ text: t.label, value: t.id });
    }
    return list;
  }
  readonly property int secondaryIndex: {
    const list = secondaryOptions;
    for (let i = 0; i < list.length; ++i)
      if (list[i].value === VideoPlayer.secondarySubtitleTrack) return i;
    return 0;
  }
  readonly property var hwdecOptions: [
    { text: "Auto (safe)", value: "auto-safe" },
    { text: "Auto", value: "auto" },
    { text: "Off (software)", value: "no" },
    { text: "VA-API (Linux)", value: "vaapi" },
    { text: "NVDEC (NVIDIA)", value: "nvdec" },
    { text: "VDPAU (Linux)", value: "vdpau" },
    { text: "D3D11VA (Windows)", value: "d3d11va" },
    { text: "DXVA2 (Windows)", value: "dxva2" },
    { text: "VideoToolbox (macOS)", value: "videotoolbox" }
  ]
  readonly property var toneMappingOptions: [
    { text: "Auto (recommended)", value: "auto" },
    { text: "BT.2390 (HDR)", value: "bt.2390" },
    { text: "BT.2446a", value: "bt.2446a" },
    { text: "Spline", value: "spline" },
    { text: "Hable", value: "hable" },
    { text: "Mobius", value: "mobius" },
    { text: "Reinhard", value: "reinhard" },
    { text: "Gamma", value: "gamma" },
    { text: "Linear", value: "linear" },
    { text: "ST 2094-40", value: "st2094-40" },
    { text: "ST 2094-10", value: "st2094-10" },
    { text: "Clip", value: "clip" }
  ]
  readonly property var audioEffectOptions: [
    { text: "Off", value: "off" },
    { text: "Night mode (quiet dialogue)", value: "night" },
    { text: "Normalize volume", value: "normalize" },
    { text: "Loudness (EBU R128)", value: "loudnorm" }
  ]
  readonly property var eqFrequencies: [31, 62, 125, 250, 500, 1000, 2000, 4000, 8000, 16000]
  readonly property var eqPresets: [
    { text: "Flat", bands: [0, 0, 0, 0, 0, 0, 0, 0, 0, 0] },
    { text: "Bass", bands: [6, 5, 4, 2, 0, 0, 0, 0, 0, 0] },
    { text: "Voice", bands: [-2, -1, 0, 2, 4, 4, 3, 2, 0, 0] },
    { text: "Cinema", bands: [3, 2, 0, -1, -1, 1, 2, 4, 4, 3] }
  ]
  readonly property var hwReport: VideoPlayer.hwdecReport
  readonly property var audioDeviceOptions: {
    const list = [{ id: "auto", label: "System default" }];
    const devices = VideoPlayer.audioDevices;
    for (let i = 0; i < devices.length; ++i) {
      const d = devices[i];
      if (!d || !d.id || d.id === "auto") continue;
      list.push({ id: String(d.id), label: String(d.label || d.id) });
    }
    return list;
  }
  readonly property int audioDeviceIndex: {
    const list = root.audioDeviceOptions;
    for (let i = 0; i < list.length; ++i)
      if (list[i].id === VideoPlayer.audioDevice) return i;
    return 0;
  }
  readonly property int toneMappingIndex: {
    const list = root.toneMappingOptions;
    for (let i = 0; i < list.length; ++i)
      if (list[i].value === VideoPlayer.toneMapping) return i;
    return 0;
  }
  readonly property int audioEffectIndex: {
    const list = root.audioEffectOptions;
    for (let i = 0; i < list.length; ++i)
      if (list[i].value === VideoPlayer.audioEffect) return i;
    return 0;
  }
  function eqValue(index) {
    const bands = VideoPlayer.equalizer;
    return bands && index < bands.length ? Number(bands[index]) : 0;
  }
  readonly property int hwdecIndex: {
    for (let i = 0; i < hwdecOptions.length; ++i)
      if (hwdecOptions[i].value === VideoPlayer.hwdec) return i;
    return 0;
  }
  readonly property var infoRows: {
    const info = VideoPlayer.mediaInfo;
    const rows = [];
    if (!info) return rows;
    if (info.width > 0 || info.height > 0) rows.push({ label: "Resolution", value: (info.width || 0) + " × " + (info.height || 0) });
    if (info.fps > 0) rows.push({ label: "Frame rate", value: (Math.round(info.fps * 1000) / 1000) + " fps" });
    if (info.videoCodec) rows.push({ label: "Video codec", value: String(info.videoCodec) });
    if (info.pixelFormat) rows.push({ label: "Pixel format", value: String(info.pixelFormat) });
    if (info.bitDepth && info.bitDepth > 0) rows.push({ label: "Bit depth", value: info.bitDepth + "-bit" });
    if (info.hdr === true) rows.push({ label: "Dynamic range", value: "HDR · " + String(info.hdrText || "High dynamic range") });
    else if (info.hdrText) rows.push({ label: "Dynamic range", value: String(info.hdrText) });
    if (info.colorPrimaries) rows.push({ label: "Color primaries", value: String(info.colorPrimaries) + (info.transfer ? " · " + String(info.transfer) : "") });
    if (info.sigPeak && info.sigPeak > 0 && info.hdr === true) rows.push({ label: "HDR peak", value: Math.round(info.sigPeak) + " nits signaling" });
    if (info.audioCodec) rows.push({ label: "Audio codec", value: String(info.audioCodec) });
    if (info.channels > 0) {
      let text = info.channels + (info.channels === 1 ? " channel" : " channels");
      if (info.sampleRate > 0) text += " · " + (info.sampleRate / 1000).toFixed(1) + " kHz";
      rows.push({ label: "Audio", value: text });
    }
    if (info.container) rows.push({ label: "Container", value: String(info.container) });
    if (info.hwdec) rows.push({ label: "Decoding", value: String(info.hwdec).toLowerCase() === "no" ? "Software" : String(info.hwdec) });
    if (info.videoBitrateText) rows.push({ label: "Video bitrate", value: String(info.videoBitrateText) });
    if (info.audioBitrateText) rows.push({ label: "Audio bitrate", value: String(info.audioBitrateText) });
    if (info.fileSizeText) rows.push({ label: "File size", value: String(info.fileSizeText) });
    return rows;
  }

  // ---- helpers ------------------------------------------------------------------------------------------------

  function canAutoHide() {
    return VideoPlayer.playing && root.panel === "" && !root.seekDragging && !root.dropActive && !root.dialogVisible &&
           !root.topBarHovered && !root.bottomBarHovered && !root.comboOpen && !root.helpVisible;
  }
  function scheduleHide() {
    if (!root.canAutoHide()) {
      hideTimer.stop();
      if (!VideoPlayer.playing || root.panel !== "" || root.seekDragging || root.dropActive)
        root.chromeVisible = true;
      return;
    }
    root.chromeVisible = true;
    hideTimer.restart();
  }
  function showChrome() {
    root.chromeVisible = true;
    if (root.canAutoHide()) hideTimer.restart();
    else hideTimer.stop();
  }
  function togglePanel(name) {
    root.panel = root.panel === name ? "" : name;
    root.showChrome();
  }
  function showToast(text, ms) {
    root.toastText = text;
    root.toastVisible = true;
    toastTimer.interval = ms || 3000;
    toastTimer.restart();
  }
  function enterFullscreen() {
    if (!root.win || root.isFullScreen) return;
    root.fullscreenRestoreToken += 1
    root.savedVisibility = root.win.visibility;
    root.fullscreenSavedX = root.win.x;
    root.fullscreenSavedY = root.win.y;
    root.fullscreenSavedW = root.win.width;
    root.fullscreenSavedH = root.win.height;
    root.win.showFullScreen();
  }
  function exitFullscreen() {
    if (!root.win) return;
    const win = root.win;
    const wasMaximized = root.savedVisibility === Window.Maximized;
    const token = ++root.fullscreenRestoreToken;
    // Leave full screen first, then restore the size and state once the window manager has handled that.
    // Going straight from FullScreen to Maximized on a frameless window can leave it full-screen sized over the
    // taskbar on X11, even though the full-screen state is gone.
    win.showNormal();
    Qt.callLater(function () {
      if (!root.win || token !== root.fullscreenRestoreToken) return;
      if (wasMaximized) {
        if (!root.isFullScreen) root.win.showMaximized();
      } else if (!root.isFullScreen && root.fullscreenSavedW > 0 && root.fullscreenSavedH > 0) {
        root.win.x = root.fullscreenSavedX;
        root.win.y = root.fullscreenSavedY;
        root.win.width = root.fullscreenSavedW;
        root.win.height = root.fullscreenSavedH;
      }
      if (wasMaximized) Qt.callLater(function () {
        if (!root.win || token !== root.fullscreenRestoreToken) return;
        if (!root.isFullScreen && root.win.visibility !== Window.Maximized) root.win.showMaximized();
      });
    });
  }
  function toggleFullscreen() {
    if (!root.win) return;
    if (root.isFullScreen) root.exitFullscreen();
    else root.enterFullscreen();
    root.showChrome();
  }
  function nextVideoTitle() {
    return VideoPlayer.nextTitle();
  }
  function playlistIndexAt(rootY) {
    let best = -1;
    let bestDist = 1e9;
    for (let i = 0; i < VideoPlayer.playlistCount; ++i) {
      const item = playlistRepeater.itemAt(i);
      if (!item) continue;
      const top = item.mapToItem(root, 0, 0).y;
      const d = Math.abs(rootY - (top + item.height / 2));
      if (d < bestDist) { bestDist = d; best = i; }
    }
    return best;
  }
  function scrollPlaylistToCurrent() {
    if (root.panel !== "playlist") return;
    const item = playlistRepeater.itemAt(VideoPlayer.currentIndex);
    const view = panelScroll;
    const flick = view ? view.contentItem : null;
    if (!item || !flick) return;
    const viewY = item.mapToItem(view, 0, 0).y;
    const viewH = view.height;
    if (viewY >= 8 && viewY + item.height <= viewH - 8) return;
    const maxY = Math.max(0, flick.contentHeight - flick.height);
    flick.contentY = Math.max(0, Math.min(maxY, flick.contentY + viewY - 60));
  }
  function restoreFromMini() {
    if (!root.win || !root.miniMode) return;
    root.miniMode = false;
    const win = root.win;
    win.minimumWidth = root.savedMinW;
    win.minimumHeight = root.savedMinH;
    if (root.savedFlags !== null) win.flags = root.savedFlags;
    const token = ++root.miniRestoreToken;
    const restore = function() {
      if (!root.win || root.miniMode || token !== root.miniRestoreToken) return;
      if (root.savedWindowVisibility === Window.Maximized) {
        root.win.showMaximized();
      } else {
        root.win.showNormal();
        if (root.savedW > 0 && root.savedH > 0) {
          root.win.width = root.savedW;
          root.win.height = root.savedH;
          root.win.x = root.savedX;
          root.win.y = root.savedY;
        }
      }
    };
    restore();
    Qt.callLater(restore);
    root.showChrome();
  }
  function toggleMiniPlayer() {
    if (!root.win) return;
    if (root.miniMode) { root.restoreFromMini(); return; }
    const win = root.win;
    let baseX = win.x, baseY = win.y, baseW = win.width, baseH = win.height;
    let baseVisibility = win.visibility === Window.Maximized ? Window.Maximized : Window.Windowed;
    if (root.isFullScreen) {
      // Cancel any queued full-screen restore and leave full screen before saving the normal geometry.
      root.fullscreenRestoreToken += 1;
      win.showNormal();
      if (root.fullscreenSavedW > 0 && root.fullscreenSavedH > 0) {
        baseX = root.fullscreenSavedX;
        baseY = root.fullscreenSavedY;
        baseW = root.fullscreenSavedW;
        baseH = root.fullscreenSavedH;
      }
      baseVisibility = root.savedVisibility === Window.Maximized ? Window.Maximized : Window.Windowed;
    }
    root.savedX = baseX;
    root.savedY = baseY;
    root.savedW = baseW;
    root.savedH = baseH;
    root.savedWindowVisibility = baseVisibility;
    root.savedMinW = win.minimumWidth;
    root.savedMinH = win.minimumHeight;
    root.savedFlags = win.flags;
    root.miniMode = true;
    win.minimumWidth = 320;
    win.minimumHeight = 180;
    win.flags = Qt.Window | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint;
    const screen = win.screen;
    const availW = screen ? screen.width : 1280;
    const availH = screen ? screen.height : 720;
    let aspect = 9 / 16;
    const info = VideoPlayer.mediaInfo;
    if (info && info.width > 0 && info.height > 0) aspect = info.height / info.width;
    let targetW = Math.min(480, Math.max(320, availW - 48));
    let targetH = Math.round(targetW * aspect);
    const maxH = Math.max(200, Math.min(Math.round(availH * 0.72), 720));
    if (targetH > maxH) {
      targetH = maxH;
      targetW = Math.max(320, Math.round(targetH / aspect));
    }
    targetH = Math.max(180, targetH);
    targetW = Math.min(targetW, Math.max(320, availW - 24));
    win.width = targetW;
    win.height = targetH;
    if (screen) {
      const sx = screen.virtualX !== undefined ? screen.virtualX : 0;
      const sy = screen.virtualY !== undefined ? screen.virtualY : 0;
      win.x = Math.max(sx, sx + screen.width - targetW - 24);
      win.y = Math.max(sy, sy + screen.height - targetH - 70);
    }
    win.show();
    root.showChrome();
  }
  function closePlayer() {
    clickTimer.stop();
    root.helpVisible = false;
    if (root.miniMode) root.restoreFromMini();
    if (root.isFullScreen) root.exitFullscreen();
    root.panel = "";
    root.chromeVisible = true;
    hideTimer.stop();
    VideoPlayer.close();
  }
  function handleEscape() {
    if (root.helpVisible) {
      root.helpVisible = false;
      return;
    }
    if (root.miniMode) {
      root.restoreFromMini();
      return;
    }
    if (root.panel !== "") {
      root.panel = "";
      root.showChrome();
      return;
    }
    if (root.isFullScreen) {
      root.exitFullscreen();
      root.showChrome();
      return;
    }
    root.closePlayer();
  }
  function clampVolume(v) { return Math.max(0, Math.min(100, Math.round(v))); }
  function adjustVolume(delta) {
    const next = root.clampVolume(VideoPlayer.volume + delta);
    VideoPlayer.volume = next;
    if (VideoPlayer.muted && next > 0) VideoPlayer.muted = false;
    root.showToast("Volume " + next + "%", 1200);
  }
  function speedText(v) {
    const n = Math.round(v * 100) / 100;
    return n + "×";
  }
  function cycleSpeed() {
    const speeds = [0.5, 0.75, 1, 1.25, 1.5, 1.75, 2, 2.5, 3, 4];
    let best = 0;
    let diff = 1e9;
    for (let i = 0; i < speeds.length; ++i) {
      const d = Math.abs(speeds[i] - VideoPlayer.speed);
      if (d < diff) { diff = d; best = i; }
    }
    VideoPlayer.speed = speeds[(best + 1) % speeds.length];
  }
  function cycleRepeat() {
    VideoPlayer.repeat = VideoPlayer.repeat === "off" ? "all" : VideoPlayer.repeat === "all" ? "one" : "off";
  }
  function repeatTip() {
    if (VideoPlayer.repeat === "one") return "Repeat: this video";
    if (VideoPlayer.repeat === "all") return "Repeat: whole playlist";
    return "Repeat: off";
  }
  function delayText(value) {
    return (value > 0 ? "+" : "") + Number(value).toFixed(2) + " s";
  }
  function resetSubtitleLook() {
    VideoPlayer.subFontSize = 38;
    VideoPlayer.subPos = 100;
    VideoPlayer.subScale = 1;
    VideoPlayer.subOutline = 3;
    VideoPlayer.subBackground = 0;
    VideoPlayer.subColor = "#FFFFFF";
    VideoPlayer.subBold = false;
    VideoPlayer.forceSubStyle = false;
  }
  function resetSecondSubtitleLook() {
    VideoPlayer.sub2FontSize = 38;
    VideoPlayer.sub2Pos = 0;
    VideoPlayer.sub2Scale = 1;
    VideoPlayer.sub2Background = 0;
    VideoPlayer.sub2Color = "#FFFFFF";
    VideoPlayer.sub2Bold = false;
  }
  function loopStatus() {
    if (VideoPlayer.abLoopActive)
      return "Looping " + VideoPlayer.formatTime(VideoPlayer.loopA) + " – " + VideoPlayer.formatTime(VideoPlayer.loopB);
    if (VideoPlayer.loopA >= 0)
      return "A is at " + VideoPlayer.formatTime(VideoPlayer.loopA) + ". Move forward, then set B.";
    return "Press [ for A and ] for B while watching; Backspace clears it.";
  }
  function loopTip() {
    if (VideoPlayer.abLoopActive) return "Clear A-B loop";
    if (VideoPlayer.loopA >= 0) return "Set loop point B (])";
    return "Set loop point A ([)";
  }
  function cycleLoopButton() {
    if (VideoPlayer.abLoopActive) VideoPlayer.clearLoopAB();
    else if (VideoPlayer.loopA < 0) VideoPlayer.setLoopA();
    else VideoPlayer.setLoopB();
  }
  function currentChapterTitle() {
    const list = VideoPlayer.chapters;
    const idx = VideoPlayer.currentChapter;
    if (idx >= 0 && idx < list.length) return list[idx].title;
    return "";
  }
  function topSubtitle() {
    const parts = [];
    if (VideoPlayer.playlistCount > 1)
      parts.push((VideoPlayer.currentIndex + 1) + " / " + VideoPlayer.playlistCount);
    const chapter = root.currentChapterTitle();
    if (chapter !== "") parts.push(chapter);
    if (VideoPlayer.loaded && VideoPlayer.mediaInfo.width > 0)
      parts.push(VideoPlayer.mediaInfo.width + " × " + VideoPlayer.mediaInfo.height);
    return parts.join("   ·   ");
  }
  function seekPercent(p) {
    if (VideoPlayer.duration > 0) VideoPlayer.seek(VideoPlayer.duration * p);
  }
  function isSubtitlePath(path) {
    const lower = path.toLowerCase();
    const exts = [".srt", ".ass", ".ssa", ".sub", ".idx", ".sup", ".vtt", ".smi", ".sbv", ".srv3", ".scc", ".mks", ".pgs", ".lrc", ".txt"];
    for (let i = 0; i < exts.length; ++i) if (lower.endsWith(exts[i])) return true;
    return false;
  }
  function wouldBeSubtitle(url) { return root.isSubtitlePath(LibraryModel.localPath(url)); }

  // ---- inline components --------------------------------------------------------------------------------------

  component PlayerIconButton: Rectangle {
    id: btn
    property string iconName: ""
    property string label: ""
    property string tip: ""
    property bool active: false
    property real iconSize: 20
    signal clicked
    width: label === "" ? 36 : Math.max(36, btnRow.implicitWidth + 20)
    height: 36
    radius: 18
    color: active ? Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.28)
                  : btnArea.containsMouse ? Qt.rgba(1, 1, 1, 0.15) : "transparent"
    opacity: enabled ? 1 : 0.35
    scale: btnArea.pressed ? 0.92 : 1
    Behavior on color { ColorAnimation { duration: ThemeBridge.fastMs } }
    Behavior on scale { NumberAnimation { duration: 90; easing.type: Easing.OutCubic } }
    Row {
      id: btnRow
      anchors.centerIn: parent
      spacing: 5
      Icon {
        anchors.verticalCenter: parent.verticalCenter
        name: btn.iconName
        size: btn.iconSize
        color: btn.active ? ThemeBridge.tint : "white"
      }
      Text {
        visible: btn.label !== ""
        anchors.verticalCenter: parent.verticalCenter
        text: btn.label
        color: btn.active ? ThemeBridge.tint : "white"
        font.family: ThemeBridge.fontMedium
        font.pixelSize: 12
        font.weight: Font.DemiBold
      }
    }
    MouseArea {
      id: btnArea
      anchors.fill: parent
      hoverEnabled: true
      cursorShape: Qt.PointingHandCursor
      onClicked: { SoundBridge.play("tap"); btn.clicked(); }
    }
    RToolTip { shown: btn.tip !== "" && btnArea.containsMouse; text: btn.tip; delay: 550 }
  }

  component OverlayButton: Rectangle {
    id: ob
    property string label: ""
    property string iconName: ""
    property bool primary: false
    property bool danger: false
    signal clicked
    implicitHeight: 36
    implicitWidth: obRow.implicitWidth + 28
    radius: ThemeBridge.radiusSmall
    opacity: enabled ? 1 : 0.45
    scale: obArea.pressed ? 0.97 : 1
    color: primary ? (obArea.containsMouse ? Qt.lighter(ThemeBridge.tint, 1.12) : ThemeBridge.tint)
         : danger ? (obArea.containsMouse ? "#d94b4b" : "#c0392b")
         : (obArea.containsMouse ? Qt.rgba(1, 1, 1, 0.2) : Qt.rgba(1, 1, 1, 0.1))
    border.width: primary || danger ? 0 : 1
    border.color: Qt.rgba(1, 1, 1, 0.16)
    Behavior on color { ColorAnimation { duration: ThemeBridge.fastMs } }
    Behavior on scale { NumberAnimation { duration: 90; easing.type: Easing.OutCubic } }
    Row {
      id: obRow
      anchors.centerIn: parent
      spacing: 7
      Icon { visible: ob.iconName !== ""; anchors.verticalCenter: parent.verticalCenter; name: ob.iconName; size: 16; color: ob.primary ? ThemeBridge.tintInk : "white" }
      Text {
        text: ob.label
        color: ob.primary ? ThemeBridge.tintInk : "white"
        font.pixelSize: 13
        font.family: ThemeBridge.fontMedium
        font.weight: Font.DemiBold
      }
    }
    MouseArea {
      id: obArea
      anchors.fill: parent
      hoverEnabled: true
      cursorShape: Qt.PointingHandCursor
      onClicked: { SoundBridge.play("tap"); ob.clicked(); }
    }
  }

  component PlayerWinButton: Rectangle {
    id: wb
    property string iconName: ""
    property bool isClose: false
    property string tip: ""
    signal clicked
    width: 34
    height: 32
    radius: 16
    color: wb.isClose ? (wbArea.pressed ? "#c93a3f" : wbArea.containsMouse ? "#e5484d" : "transparent")
                      : wbArea.containsMouse ? Qt.rgba(1, 1, 1, 0.14) : "transparent"
    scale: wbArea.pressed ? 0.9 : 1
    Behavior on color { ColorAnimation { duration: ThemeBridge.fastMs } }
    Behavior on scale { NumberAnimation { duration: 90; easing.type: Easing.OutCubic } }
    Icon {  // ordinary glyphs (minimize, close, ...)
      visible: wb.iconName !== "maximize" && wb.iconName !== "restore"
      anchors.centerIn: parent
      name: wb.iconName
      size: 15
      lineWidth: 1.6
      color: wbArea.containsMouse ? "white" : Qt.rgba(1, 1, 1, 0.78)
    }
    Icon {  // maximize / restore crossfade, so the control does not flicker when the window state changes
      anchors.centerIn: parent
      name: "maximize"
      size: 15
      lineWidth: 1.6
      color: wbArea.containsMouse ? "white" : Qt.rgba(1, 1, 1, 0.78)
      visible: wb.iconName === "maximize" || wb.iconName === "restore"
      opacity: wb.iconName === "maximize" ? 1 : 0
      scale: wb.iconName === "maximize" ? 1 : 0.72
      Behavior on opacity { NumberAnimation { duration: ThemeBridge.fastMs } }
      Behavior on scale { NumberAnimation { duration: ThemeBridge.medMs; easing.type: Easing.OutCubic } }
    }
    Icon {
      anchors.centerIn: parent
      name: "restore"
      size: 15
      lineWidth: 1.6
      color: wbArea.containsMouse ? "white" : Qt.rgba(1, 1, 1, 0.78)
      visible: wb.iconName === "maximize" || wb.iconName === "restore"
      opacity: wb.iconName === "restore" ? 1 : 0
      scale: wb.iconName === "restore" ? 1 : 0.72
      Behavior on opacity { NumberAnimation { duration: ThemeBridge.fastMs } }
      Behavior on scale { NumberAnimation { duration: ThemeBridge.medMs; easing.type: Easing.OutCubic } }
    }
    MouseArea {
      id: wbArea
      anchors.fill: parent
      hoverEnabled: true
      cursorShape: Qt.PointingHandCursor
      onClicked: { wb.clicked(); }
    }
    RToolTip { shown: wb.tip !== "" && wbArea.containsMouse; text: wb.tip; delay: 600 }
  }

  component MiniButton: Rectangle {
    id: mb
    property string label: ""
    property bool selected: false
    property bool danger: false
    property string tip: ""
    property int boxHeight: 28
    property int fontSize: 12
    property int hPadding: 18
    signal clicked
    implicitWidth: Math.max(34, mbText.implicitWidth + hPadding)
    implicitHeight: boxHeight
    radius: ThemeBridge.radiusSmall
    opacity: enabled ? 1 : 0.4
    color: selected ? ThemeBridge.tint
         : mbArea.containsMouse ? Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.11)
         : Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.06)
    border.width: selected ? 0 : 1
    border.color: ThemeBridge.border
    Behavior on color { ColorAnimation { duration: ThemeBridge.fastMs } }
    Text {
      id: mbText
      anchors.centerIn: parent
      text: mb.label
      color: mb.selected ? ThemeBridge.tintInk : mb.danger ? "#ff7b7b" : ThemeBridge.text
      font.pixelSize: mb.fontSize
      font.family: ThemeBridge.fontMedium
      font.weight: Font.Medium
    }
    MouseArea {
      id: mbArea
      anchors.fill: parent
      hoverEnabled: true
      cursorShape: Qt.PointingHandCursor
      onClicked: { SoundBridge.play("tap"); mb.clicked(); }
    }
    RToolTip { shown: mb.tip !== "" && mbArea.containsMouse; text: mb.tip; delay: 550 }
  }

  component TuneSlider: ColumnLayout {
    id: ts
    property string label: ""
    property real from: 0
    property real to: 100
    property real stepSize: 1
    property real current: 0
    property string display: ""
    signal moved(real value)
    Layout.fillWidth: true
    spacing: 3
    RowLayout {
      Layout.fillWidth: true
      spacing: 8
      Text {
        Layout.fillWidth: true
        text: ts.label
        color: ThemeBridge.text
        font.pixelSize: 13
        elide: Text.ElideRight
      }
      Text {
        text: ts.display
        color: ThemeBridge.textDim
        font.pixelSize: 12
      }
    }
    RSlider {
      id: tsSlider
      Layout.fillWidth: true
      implicitHeight: 32
      from: ts.from
      to: ts.to
      stepSize: ts.stepSize
      onMoved: ts.moved(value)
    }
    Binding {
      target: tsSlider
      property: "value"
      value: ts.current
      when: !tsSlider.pressed
      restoreMode: Binding.RestoreBindingOrValue
    }
  }

  // ---- background and video ----------------------------------------------------------------------------------

  Rectangle { anchors.fill: parent; color: "#050507"; z: 0 }

  VideoSurface {
    id: surface
    anchors.fill: parent
    z: 0
    visible: (VideoPlayer.loaded || VideoPlayer.loading) && !VideoPlayer.audioOnly
    player: VideoPlayer
  }

  // Audio-only mode: the sound keeps playing while the picture is switched off (saves power on music/anime OSTs).
  Rectangle {
    visible: VideoPlayer.audioOnly && (VideoPlayer.loaded || VideoPlayer.loading)
    anchors.fill: parent
    z: 0
    color: "#0b0b10"
    ColumnLayout {
      anchors.centerIn: parent
      spacing: 10
      Icon { Layout.alignment: Qt.AlignHCenter; name: "volume"; size: 44; color: ThemeBridge.tint }
      Text { Layout.alignment: Qt.AlignHCenter; Layout.maximumWidth: root.width * 0.7; text: "Audio only"; color: "white"; font.family: ThemeBridge.fontBold; font.pixelSize: 18 }
      Text { Layout.alignment: Qt.AlignHCenter; Layout.maximumWidth: root.width * 0.7; text: VideoPlayer.title; color: Qt.rgba(1, 1, 1, 0.6); font.pixelSize: 13; elide: Text.ElideRight }
      Text { Layout.alignment: Qt.AlignHCenter; text: "The video picture is off. Toggle audio-only from the player bar."; color: Qt.rgba(1, 1, 1, 0.4); font.pixelSize: 11 }
    }
  }

  // The second (dual) subtitle is drawn here with its own style. mpv still decodes the selected secondary track
  // (secondary-sub-visibility is off) and reports its current line through secondarySubtitleText.
  Item {
    id: secondarySubtitleLayer
    anchors.fill: parent
    z: 2
    visible: VideoPlayer.loaded && !VideoPlayer.audioOnly && VideoPlayer.secondarySubtitleTrack > 0
             && VideoPlayer.secondarySubtitleText !== ""
    TextMetrics {
      id: secondarySubtitleMetrics
      font.family: secondarySubtitleTextItem.font.family
      font.pixelSize: secondarySubtitleTextItem.font.pixelSize
      font.bold: secondarySubtitleTextItem.font.bold
      text: VideoPlayer.secondarySubtitleText
    }
    Rectangle {
      id: secondarySubtitleBox
      anchors.horizontalCenter: parent.horizontalCenter
      width: Math.min(secondarySubtitleLayer.width * 0.86, secondarySubtitleMetrics.width + 28)
      height: secondarySubtitleTextItem.implicitHeight + 14
      radius: 6
      color: VideoPlayer.sub2Background > 0 ? Qt.rgba(0, 0, 0, VideoPlayer.sub2Background / 100) : "transparent"
      y: {
        const margin = 12;
        const track = Math.max(0, secondarySubtitleLayer.height - height - margin * 2);
        return margin + Math.min(1, Math.max(0, VideoPlayer.sub2Pos / 100)) * track;
      }
      Text {
        id: secondarySubtitleTextItem
        anchors.centerIn: parent
        width: Math.min(secondarySubtitleBox.width - 20, secondarySubtitleMetrics.width)
        horizontalAlignment: Text.AlignHCenter
        text: VideoPlayer.secondarySubtitleText
        color: VideoPlayer.sub2Color
        wrapMode: Text.Wrap
        font.pixelSize: Math.max(10, VideoPlayer.sub2FontSize * (secondarySubtitleLayer.height / 720) * VideoPlayer.sub2Scale)
        font.bold: VideoPlayer.sub2Bold
        style: VideoPlayer.sub2Background > 0 ? Text.Normal : Text.Outline
        styleColor: "#000000"
      }
    }
  }

  // Skip intro / outro suggestion while a known range or chapter is under the playhead.
  RowLayout {
    z: 9
    anchors.horizontalCenter: parent.horizontalCenter
    anchors.top: topBar.bottom
    anchors.topMargin: 4
    spacing: 8
    visible: VideoPlayer.active && !root.dropActive && (VideoPlayer.skipIntroAvailable || VideoPlayer.skipOutroAvailable)
    Rectangle {
      visible: VideoPlayer.skipIntroAvailable
      implicitWidth: skipIntroRow.implicitWidth + 22
      implicitHeight: 34
      radius: 17
      color: "#e614141a"
      border.width: 1
      border.color: Qt.rgba(1, 1, 1, 0.16)
      RowLayout {
        id: skipIntroRow
        anchors.centerIn: parent
        spacing: 6
        Text { text: "Intro"; color: "white"; font.pixelSize: 12; font.family: ThemeBridge.fontMedium }
        MiniButton { label: "Skip intro"; selected: true; boxHeight: 24; onClicked: VideoPlayer.skipIntro() }
      }
    }
    Rectangle {
      visible: VideoPlayer.skipOutroAvailable
      implicitWidth: skipOutroRow.implicitWidth + 22
      implicitHeight: 34
      radius: 17
      color: "#e614141a"
      border.width: 1
      border.color: Qt.rgba(1, 1, 1, 0.16)
      RowLayout {
        id: skipOutroRow
        anchors.centerIn: parent
        spacing: 6
        Text { text: "Ending"; color: "white"; font.pixelSize: 12; font.family: ThemeBridge.fontMedium }
        MiniButton { label: "Skip ending"; selected: true; boxHeight: 24; onClicked: VideoPlayer.skipOutro() }
      }
    }
  }

  // Clicks, double-clicks, wheel and mouse moves on the picture.
  MouseArea {
    id: background
    anchors.fill: parent
    z: 1
    hoverEnabled: true
    acceptedButtons: Qt.LeftButton | Qt.RightButton
    cursorShape: (!root.chromeVisible && VideoPlayer.playing && !root.helpVisible) ? Qt.BlankCursor : Qt.ArrowCursor
    onPositionChanged: root.showChrome()
    onPressed: {
      clickTimer.stop();
      root.showChrome();
    }
    onClicked: (mouse) => {
      if (mouse.button === Qt.RightButton) {
        root.showChrome();
        return;
      }
      if (VideoPlayer.loaded || VideoPlayer.ended) clickTimer.restart();
    }
    onDoubleClicked: (mouse) => {
      if (mouse.button !== Qt.LeftButton) return;
      clickTimer.stop();
      root.toggleFullscreen();
    }
    onWheel: (wheel) => {
      wheel.accepted = true;
      if (wheel.modifiers & Qt.ControlModifier) {
        VideoPlayer.setVideoZoom(VideoPlayer.videoZoom + (wheel.angleDelta.y > 0 ? 0.1 : -0.1));
        root.showToast("Zoom " + Math.round(Math.pow(2, VideoPlayer.videoZoom) * 100) + "%", 1200);
      } else if (wheel.modifiers & Qt.ShiftModifier) {
        VideoPlayer.seekBy(wheel.angleDelta.y > 0 ? 10 : -10);
      } else {
        root.adjustVolume(wheel.angleDelta.y > 0 ? 5 : -5);
      }
      root.showChrome();
    }
  }
  Timer {
    id: clickTimer
    // Wait the system double-click interval, so a second click always cancels the single click
    // instead of pausing and then toggling full screen.
    interval: Qt.styleHints ? Math.max(250, Qt.styleHints.mouseDoubleClickInterval) : 400
    onTriggered: {
      if (VideoPlayer.ended) VideoPlayer.restart();
      else VideoPlayer.togglePause();
      root.scheduleHide();
    }
  }

  // ---- welcome, loading, ended, error ------------------------------------------------------------------------

  Item {
    id: welcome
    anchors.fill: parent
    z: 3
    visible: !VideoPlayer.loaded && !VideoPlayer.loading && VideoPlayer.error === ""
    Rectangle {
      anchors.fill: parent
      gradient: Gradient {
        GradientStop { position: 0.0; color: "#14141c" }
        GradientStop { position: 1.0; color: "#050507" }
      }
    }
    ColumnLayout {
      anchors.centerIn: parent
      width: Math.min(540, root.width - 64)
      spacing: 12
      Rectangle {
        Layout.alignment: Qt.AlignHCenter
        width: 94
        height: 94
        radius: 47
        color: Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.18)
        border.width: 1
        border.color: Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.55)
        Icon { anchors.centerIn: parent; name: "film"; size: 44; color: ThemeBridge.tint }
      }
      Text {
        Layout.alignment: Qt.AlignHCenter
        Layout.topMargin: 4
        text: "Rancha Video"
        color: "white"
        font.family: ThemeBridge.fontBold
        font.weight: Font.Bold
        font.pixelSize: 30
      }
      Text {
        Layout.fillWidth: true
        horizontalAlignment: Text.AlignHCenter
        text: "Drop a video here, or open a file or folder. MKV, MP4, AVI, MOV, WebM and many more, with embedded and external subtitles."
        color: Qt.rgba(1, 1, 1, 0.65)
        font.pixelSize: 13
        wrapMode: Text.WordWrap
        lineHeight: 1.3
      }
      RowLayout {
        Layout.alignment: Qt.AlignHCenter
        Layout.topMargin: 8
        spacing: 10
        OverlayButton {
          label: "Open videos…"
          iconName: "folder"
          primary: true
          onClicked: { openDialog.addMode = false; openDialog.open(); }
        }
        OverlayButton {
          label: "Open folder…"
          iconName: "folder"
          onClicked: folderDialog.open()
        }
      }
      Text {
        Layout.alignment: Qt.AlignHCenter
        Layout.topMargin: 8
        text: "Space: play / pause   ·   ← →: seek   ·   F: full screen   ·   C: subtitles"
        color: Qt.rgba(1, 1, 1, 0.42)
        font.pixelSize: 11
      }
    }
  }

  // End of video (nothing followed): replay or go to the next one.
  Item {
    id: endedOverlay
    anchors.fill: parent
    z: 4
    visible: VideoPlayer.ended && !VideoPlayer.loading && !root.dropActive
    Rectangle {
      anchors.fill: parent
      color: Qt.rgba(0, 0, 0, 0.45)
      MouseArea { anchors.fill: parent; onClicked: VideoPlayer.restart() }
    }
    Rectangle {
      anchors.centerIn: parent
      width: Math.min(430, root.width - 48)
      height: endedColumn.implicitHeight + 40
      radius: 18
      color: "#f2131318"
      border.width: 1
      border.color: Qt.rgba(1, 1, 1, 0.12)
      ColumnLayout {
        id: endedColumn
        anchors.fill: parent
        anchors.margins: 20
        spacing: 10
        Text { Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter; text: "Finished"; color: "white"; font.family: ThemeBridge.fontBold; font.weight: Font.Bold; font.pixelSize: 20 }
        Text { Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter; text: VideoPlayer.title; color: Qt.rgba(1, 1, 1, 0.65); font.pixelSize: 13; elide: Text.ElideRight }
        Text {
          visible: VideoPlayer.canNext() && (root.nextVideoTitle() !== "" || VideoPlayer.shuffle)
          Layout.fillWidth: true
          horizontalAlignment: Text.AlignHCenter
          text: root.nextVideoTitle() !== "" ? "Up next: " + root.nextVideoTitle() : "Shuffle is on"
          color: ThemeBridge.tint
          font.pixelSize: 12
          elide: Text.ElideRight
        }
        RowLayout {
          Layout.alignment: Qt.AlignHCenter
          Layout.topMargin: 6
          spacing: 10
          OverlayButton { label: "Play again"; iconName: "refresh"; primary: true; onClicked: VideoPlayer.restart() }
          OverlayButton {
            visible: VideoPlayer.canNext()
            label: "Next video"
            iconName: "next"
            onClicked: VideoPlayer.next()
          }
          OverlayButton { label: "Close"; iconName: "close"; onClicked: root.closePlayer() }
        }
      }
    }
  }

  // Loading / buffering spinner.
  Item {
    id: spinner
    anchors.centerIn: parent
    z: 6
    width: 64
    height: 64
    visible: !VideoPlayer.error && (VideoPlayer.loading || (VideoPlayer.buffering && VideoPlayer.playing)) && !root.dropActive
    Rectangle { anchors.fill: parent; radius: width / 2; color: Qt.rgba(0, 0, 0, 0.45) }
    Icon {
      id: spinIcon
      anchors.centerIn: parent
      name: "refresh"
      size: 30
      color: "white"
      RotationAnimation {
        target: spinIcon
        from: 0
        to: 360
        duration: 900
        loops: Animation.Infinite
        running: spinner.visible
      }
    }
  }

  // ---- top bar -----------------------------------------------------------------------------------------------

  Rectangle {
    id: topBar
    anchors.left: parent.left
    anchors.right: parent.right
    anchors.top: parent.top
    height: root.compact ? 64 : 88
    z: 10
    HoverHandler {
      id: topBarHover
      onHoveredChanged: { root.topBarHovered = hovered; root.scheduleHide(); }
    }
    opacity: root.chromeVisible ? 1 : 0
    enabled: root.chromeVisible
    gradient: Gradient {
      GradientStop { position: 0.0; color: "#e6050508" }
      GradientStop { position: 0.45; color: "#99050508" }
      GradientStop { position: 1.0; color: "#00050508" }
    }
    Behavior on opacity { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }

    DragArea { anchors.fill: parent; enabled: !root.isFullScreen }

    RowLayout {
      anchors.fill: parent
      anchors.leftMargin: root.compact ? 8 : 16
      anchors.rightMargin: root.compact ? 8 : 12
      anchors.topMargin: root.compact ? 8 : 10
      anchors.bottomMargin: root.compact ? 10 : 24
      spacing: root.compact ? 2 : 8
      PlayerIconButton {
        iconName: "chevL"
        tip: "Back to library (Esc)"
        onClicked: root.closePlayer()
      }
      ColumnLayout {
        Layout.fillWidth: true
        Layout.leftMargin: 4
        spacing: 0
        Text {
          Layout.fillWidth: true
          text: (VideoPlayer.loaded || VideoPlayer.loading) ? VideoPlayer.title : "Video player"
          color: "white"
          font.family: ThemeBridge.fontBold
          font.weight: Font.DemiBold
          font.pixelSize: 16
          elide: Text.ElideRight
          maximumLineCount: 1
        }
        Text {
          Layout.fillWidth: true
          visible: text !== "" && !root.compact
          text: root.topSubtitle()
          color: Qt.rgba(1, 1, 1, 0.6)
          font.family: ThemeBridge.fontMedium
          font.pixelSize: 11
          elide: Text.ElideRight
          maximumLineCount: 1
        }
      }
      PlayerIconButton {
        visible: !root.compact && (VideoPlayer.loaded || VideoPlayer.loading)
        iconName: "volume"
        active: VideoPlayer.audioOnly
        tip: VideoPlayer.audioOnly ? "Show the picture again" : "Audio-only mode (picture off)"
        onClicked: VideoPlayer.audioOnly = !VideoPlayer.audioOnly
      }
      PlayerIconButton {
        iconName: "mini"
        active: root.miniMode
        tip: root.miniMode ? "Leave the mini player" : "Mini player (always on top)"
        onClicked: root.toggleMiniPlayer()
      }
      PlayerIconButton {
        visible: !root.compact && (VideoPlayer.loaded || VideoPlayer.loading || VideoPlayer.error !== "")
        iconName: "subtitles"
        active: root.panel === "subtitles" || VideoPlayer.subtitleTrack > 0
        tip: "Subtitles, delays and appearance"
        onClicked: root.togglePanel("subtitles")
      }
      PlayerIconButton {
        visible: !root.compact && (VideoPlayer.loaded || VideoPlayer.loading || VideoPlayer.error !== "")
        iconName: "audio"
        active: root.panel === "tracks"
        tip: "Audio tracks, chapters and media info"
        onClicked: root.togglePanel("tracks")
      }
      PlayerIconButton {
        visible: !root.compact && (VideoPlayer.loaded || VideoPlayer.loading || VideoPlayer.error !== "")
        iconName: "sliders"
        active: root.panel === "video"
        tip: "Playback, picture and A-B loop"
        onClicked: root.togglePanel("video")
      }
      PlayerIconButton {
        visible: VideoPlayer.playlistCount > 0
        iconName: "queue"
        label: root.compact ? "" : String(VideoPlayer.playlistCount)
        active: root.panel === "playlist"
        tip: "Playlist"
        onClicked: root.togglePanel("playlist")
      }
      PlayerIconButton {
        iconName: root.isFullScreen ? "fullscreenExit" : "fullscreen"
        tip: root.isFullScreen ? "Leave full screen (F)" : "Full screen (F)"
        onClicked: root.toggleFullscreen()
      }
      Row {
        visible: !root.isFullScreen
        Layout.alignment: Qt.AlignVCenter
        spacing: 2
        PlayerWinButton {
          visible: !root.miniMode
          iconName: "minimize"
          tip: "Minimize"
          onClicked: {
            if (!root.win) return;
            if (TrayBridge.available && SettingsBridge.minimizeToTray) TrayBridge.hideToTray();
            else root.win.showMinimized();
          }
        }
        PlayerWinButton {
          visible: !root.miniMode
          iconName: root.win && root.win.visibility === Window.Maximized ? "restore" : "maximize"
          tip: root.win && root.win.visibility === Window.Maximized ? "Restore" : "Maximize"
          onClicked: {
            if (!root.win) return;
            if (root.win.toggleMaximized) root.win.toggleMaximized();
            else if (root.win.visibility === Window.Maximized) root.win.showNormal();
            else root.win.showMaximized();
          }
        }
        PlayerWinButton {
          iconName: "close"
          isClose: true
          tip: "Close window"
          onClicked: if (root.win) root.win.close();
        }
      }
    }
  }

  // ---- bottom controls ---------------------------------------------------------------------------------------

  Rectangle {
    id: bottomBar
    anchors.left: parent.left
    anchors.right: parent.right
    anchors.bottom: parent.bottom
    height: root.compact ? 96 : 136
    z: 10
    HoverHandler {
      id: bottomBarHover
      onHoveredChanged: { root.bottomBarHovered = hovered; root.scheduleHide(); }
    }
    opacity: root.chromeVisible && (VideoPlayer.loaded || VideoPlayer.loading) ? 1 : 0
    enabled: visible
    visible: opacity > 0.01
    gradient: Gradient {
      GradientStop { position: 0.0; color: "#00050508" }
      GradientStop { position: 0.55; color: "#b3050508" }
      GradientStop { position: 1.0; color: "#ee050508" }
    }
    Behavior on opacity { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }

    ColumnLayout {
      anchors.fill: parent
      anchors.leftMargin: root.compact ? 10 : 22
      anchors.rightMargin: root.compact ? 10 : 22
      anchors.topMargin: root.compact ? 8 : 16
      anchors.bottomMargin: root.compact ? 6 : 12
      spacing: root.compact ? 2 : 8

      RowLayout {
        Layout.fillWidth: true
        spacing: root.compact ? 6 : 12
        Text {
          Layout.preferredWidth: root.compact ? 42 : 56
          horizontalAlignment: Text.AlignRight
          text: VideoPlayer.formatTime(seekBar.dragging ? seekBar.shownTime : VideoPlayer.position)
          color: "white"
          font.family: ThemeBridge.fontMedium
          font.pixelSize: root.compact ? 11 : 12
        }
        Item {
          id: seekBar
          Layout.fillWidth: true
          implicitHeight: 28
          property bool hovered: false
          property bool dragging: false
          property real hoverRatio: 0
          property real dragRatio: 0
          readonly property real ratio: VideoPlayer.duration > 0 ? Math.max(0, Math.min(1, VideoPlayer.position / VideoPlayer.duration)) : 0
          readonly property real shownRatio: dragging ? dragRatio : (hovered ? hoverRatio : ratio)
          readonly property real shownTime: Math.max(0, Math.min(VideoPlayer.duration || 0, shownRatio * (VideoPlayer.duration || 0)))
          function ratioAt(px) {
            const pad = 7;
            return Math.max(0, Math.min(1, (px - pad) / Math.max(1, width - pad * 2)));
          }
          property int previewBucket: -1
          function requestPreviewAt(px) {
            if (!VideoPlayer.loaded || VideoPlayer.duration <= 0 || VideoPlayer.audioOnly) {
              root.previewPath = "";
              return;
            }
            const t = Math.max(0, Math.min(VideoPlayer.duration, ratioAt(px) * VideoPlayer.duration));
            const bucket = Math.floor(t);
            if (bucket === previewBucket) return;
            previewBucket = bucket;
            VideoPlayer.requestPreview(t);
          }

          Rectangle {
            id: track
            x: 7
            width: parent.width - 14
            height: 5
            radius: 2.5
            y: (parent.height - height) / 2
            color: Qt.rgba(1, 1, 1, 0.24)
            Rectangle {
              width: track.width * (seekBar.dragging ? seekBar.dragRatio : seekBar.ratio)
              height: parent.height
              radius: parent.radius
              color: ThemeBridge.tint
            }
            Repeater {
              model: VideoPlayer.chapters
              delegate: Rectangle {
                required property var modelData
                visible: VideoPlayer.duration > 0
                x: (VideoPlayer.duration > 0 ? modelData.time / VideoPlayer.duration : 0) * track.width - 1
                width: 2
                height: track.height + 4
                y: -2
                radius: 1
                color: Qt.rgba(1, 1, 1, 0.75)
              }
            }
            Rectangle {
              visible: VideoPlayer.loopA >= 0
              x: (VideoPlayer.duration > 0 ? VideoPlayer.loopA / VideoPlayer.duration : 0) * track.width - 1
              width: 2
              height: track.height + 8
              y: -4
              color: "#ffd166"
            }
            Rectangle {
              visible: VideoPlayer.loopB >= 0
              x: (VideoPlayer.duration > 0 ? VideoPlayer.loopB / VideoPlayer.duration : 0) * track.width - 1
              width: 2
              height: track.height + 8
              y: -4
              color: "#ffd166"
            }
            Rectangle {
              visible: seekBar.dragging
              x: Math.max(0, Math.min(track.width, seekBar.dragRatio * track.width)) - 1
              width: 2
              height: track.height + 10
              y: -5
              color: "white"
            }
            Rectangle {
              visible: seekBar.hovered || seekBar.dragging
              width: seekBar.dragging ? 16 : 12
              height: width
              radius: width / 2
              color: "white"
              border.width: 2
              border.color: ThemeBridge.tint
              y: (track.height - height) / 2
              x: (seekBar.dragging ? seekBar.dragRatio : seekBar.ratio) * track.width - width / 2
            }
          }

          Rectangle {
            visible: seekBar.hovered && root.previewPath !== "" && !VideoPlayer.audioOnly
            z: 4
            width: root.compact ? 128 : 192
            height: root.compact ? 72 : 108
            radius: 6
            color: "#f0121218"
            border.width: 1
            border.color: Qt.rgba(1, 1, 1, 0.22)
            clip: true
            x: Math.max(0, Math.min(seekBar.width - width, 7 + seekBar.shownRatio * (seekBar.width - 14) - width / 2))
            y: -22 - height - 8
            Rectangle {
              id: previewMask
              anchors.fill: parent
              anchors.margins: 1
              radius: 5
              visible: false
              layer.enabled: true
              layer.smooth: true
            }
            Image {
              id: previewImage
              anchors.fill: parent
              anchors.margins: 1
              source: root.previewPath
              visible: status === Image.Ready
              fillMode: Image.PreserveAspectFit
              asynchronous: true
              cache: false
              smooth: true
              layer.enabled: previewImage.visible
              layer.smooth: true
              layer.effect: MultiEffect { maskEnabled: true; maskSource: previewMask; maskThresholdMin: 0.5; maskSpreadAtMin: 1.0 }
            }
          }

          Rectangle {
            visible: seekBar.hovered || seekBar.dragging
            z: 5
            width: seekTipLabel.implicitWidth + 14
            height: 22
            radius: 6
            color: "#f0121218"
            border.width: 1
            border.color: Qt.rgba(1, 1, 1, 0.18)
            x: Math.max(0, Math.min(seekBar.width - width, 7 + seekBar.shownRatio * (seekBar.width - 14) - width / 2))
            y: -22
            Text {
              id: seekTipLabel
              anchors.centerIn: parent
              text: VideoPlayer.formatTime(seekBar.shownTime)
              color: "white"
              font.family: ThemeBridge.fontMedium
              font.pixelSize: 11
            }
          }

          MouseArea {
            id: seekMouse
            anchors.fill: parent
            hoverEnabled: true
            acceptedButtons: Qt.LeftButton
            preventStealing: true
            onEntered: { seekBar.hovered = true; seekBar.hoverRatio = seekBar.ratioAt(seekMouse.mouseX); seekBar.requestPreviewAt(seekMouse.mouseX); root.showChrome(); }
            onExited: { if (!seekBar.dragging) { seekBar.hovered = false; seekBar.previewBucket = -1; } }
            onPositionChanged: (mouse) => {
              seekBar.hoverRatio = seekBar.ratioAt(mouse.x);
              seekBar.requestPreviewAt(mouse.x);
              if (seekBar.dragging) {
                seekBar.dragRatio = seekBar.hoverRatio;
                root.showChrome();
              }
            }
            onPressed: (mouse) => {
              if (VideoPlayer.duration <= 0) return;
              seekBar.dragging = true;
              seekBar.dragRatio = seekBar.ratioAt(mouse.x);
              root.seekDragging = true;
              seekBar.hovered = true;
              root.showChrome();
            }
            onReleased: (mouse) => {
              if (!seekBar.dragging) return;
              seekBar.dragging = false;
              root.seekDragging = false;
              const r = seekBar.ratioAt(mouse.x);
              VideoPlayer.seek(Math.max(0, Math.min(VideoPlayer.duration, r * VideoPlayer.duration)));
              seekBar.hovered = seekMouse.containsMouse;
              if (seekBar.hovered) seekBar.requestPreviewAt(mouse.x);
              root.scheduleHide();
            }
            onCanceled: {
              seekBar.dragging = false;
              root.seekDragging = false;
              seekBar.hovered = false;
              seekBar.previewBucket = -1;
              root.scheduleHide();
            }
            onWheel: (wheel) => {
              wheel.accepted = true;
              if (wheel.modifiers & Qt.ShiftModifier)
                VideoPlayer.seekBy(wheel.angleDelta.y > 0 ? 10 : -10);
              else
                VideoPlayer.seekBy(wheel.angleDelta.y > 0 ? 5 : -5);
            }
          }
        }
        Text {
          Layout.preferredWidth: root.compact ? 42 : 56
          text: VideoPlayer.formatTime(VideoPlayer.duration)
          color: Qt.rgba(1, 1, 1, 0.72)
          font.family: ThemeBridge.fontMedium
          font.pixelSize: root.compact ? 11 : 12
        }
      }

      RowLayout {
        Layout.fillWidth: true
        spacing: root.compact ? 0 : 4
        PlayerIconButton { iconName: "prev"; tip: "Previous video / restart (P)"; onClicked: VideoPlayer.previous() }
        PlayerIconButton { iconName: "rewind"; tip: "Back 10 seconds (←)"; onClicked: VideoPlayer.seekBy(-10) }
        Rectangle {
          width: 46
          height: 46
          radius: 23
          color: playArea.pressed ? Qt.darker(ThemeBridge.tint, 1.15)
               : playArea.containsMouse ? Qt.lighter(ThemeBridge.tint, 1.12)
               : ThemeBridge.tint
          scale: playArea.pressed ? 0.93 : 1
          Behavior on color { ColorAnimation { duration: ThemeBridge.fastMs } }
          Behavior on scale { NumberAnimation { duration: 90; easing.type: Easing.OutCubic } }
          Icon {
            anchors.centerIn: parent
            name: VideoPlayer.ended ? "refresh" : (VideoPlayer.playing ? "pause" : "play")
            size: 22
            color: ThemeBridge.tintInk
          }
          MouseArea {
            id: playArea
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: {
              SoundBridge.play("tap");
              if (VideoPlayer.ended) VideoPlayer.restart();
              else VideoPlayer.togglePause();
              root.scheduleHide();
            }
          }
          RToolTip { shown: playArea.containsMouse; text: VideoPlayer.playing ? "Pause (Space)" : "Play (Space)"; delay: 550 }
        }
        PlayerIconButton { iconName: "forward"; tip: "Forward 10 seconds (→)"; onClicked: VideoPlayer.seekBy(10) }
        PlayerIconButton {
          iconName: "next"
          tip: "Next video (N)"
          enabled: VideoPlayer.canNext()
          onClicked: VideoPlayer.next()
        }
        Item { Layout.fillWidth: true }
        PlayerIconButton {
          visible: !root.compact
          iconName: "camera"
          tip: "Save a screenshot (S)"
          onClicked: VideoPlayer.takeScreenshot()
        }
        Item {
          visible: !root.compact
          width: 36
          height: 36
          PlayerIconButton {
            anchors.fill: parent
            iconName: "loopAB"
            active: VideoPlayer.abLoopActive || VideoPlayer.loopA >= 0
            tip: root.loopTip()
            onClicked: root.cycleLoopButton()
          }
          Rectangle {
            visible: !VideoPlayer.abLoopActive && VideoPlayer.loopA >= 0
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 3
            width: 7
            height: 7
            radius: 3.5
            color: "#ffd166"
          }
        }
        Item {
          visible: !root.compact
          width: 36
          height: 36
          PlayerIconButton {
            anchors.fill: parent
            iconName: "repeat"
            active: VideoPlayer.repeat !== "off"
            tip: root.repeatTip() + " (click to change)"
            onClicked: root.cycleRepeat()
          }
          Text {
            visible: VideoPlayer.repeat === "one"
            text: "1"
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 3
            color: ThemeBridge.tint
            font.pixelSize: 10
            font.bold: true
          }
        }
        PlayerIconButton {
          visible: !root.compact
          iconName: "shuffle"
          active: VideoPlayer.shuffle
          tip: "Shuffle playlist"
          onClicked: VideoPlayer.shuffle = !VideoPlayer.shuffle
        }
        PlayerIconButton {
          visible: !root.compact
          iconName: "gauge"
          label: root.speedText(VideoPlayer.speed)
          tip: "Playback speed (click to cycle)"
          onClicked: root.cycleSpeed()
        }
        RowLayout {
          spacing: 2
          PlayerIconButton {
            iconName: (VideoPlayer.muted || VideoPlayer.volume === 0) ? "mute" : "volume"
            tip: "Mute (M)"
            onClicked: VideoPlayer.muted = !VideoPlayer.muted
          }
          RSlider {
            id: volumeSlider
            visible: !root.compact
            Layout.preferredWidth: 84
            from: 0
            to: 100
            stepSize: 1
            onMoved: {
              const v = Math.round(value);
              VideoPlayer.volume = v;
              if (VideoPlayer.muted && v > 0) VideoPlayer.muted = false;
            }
          }
          Binding {
            target: volumeSlider
            property: "value"
            value: VideoPlayer.volume
            when: !volumeSlider.pressed
            restoreMode: Binding.RestoreBindingOrValue
          }
          Text {
            visible: !root.compact
            Layout.preferredWidth: 28
            text: VideoPlayer.volume + "%"
            color: Qt.rgba(1, 1, 1, 0.68)
            font.pixelSize: 11
          }
        }
      }
    }
  }

  // ---- side panel: playlist, subtitles, tracks, picture ------------------------------------------------------

  // A right-hand drawer that slides in from the screen edge and runs the full height, so the settings get
  // more room and read like a page of their own. The scroll area keeps a gutter for its pill (RScrollView's
  // rightPadding); its AlwaysOn bar and the bottom fade make it clear when more settings are below.
  Rectangle {
    id: sidePanel
    readonly property bool open: root.panel !== ""
    // 0 when docked at the right edge; width + 16 when fully off-screen. Anchoring right means a window
    // resize moves the open drawer with the edge instead of fighting the slide animation.
    property real slideOffset: open ? 0 : width + 16
    anchors.top: parent.top
    anchors.bottom: parent.bottom
    anchors.right: parent.right
    anchors.rightMargin: -slideOffset
    width: root.compact ? Math.min(root.width, 420) : Math.min(600, Math.max(460, root.width * 0.42))
    z: 12
    color: ThemeBridge.surface
    border.width: 1
    border.color: ThemeBridge.border
    topLeftRadius: 18
    bottomLeftRadius: 18
    visible: open || slideOffset < width + 15.5
    enabled: open
    clip: true
    Behavior on slideOffset {
      NumberAnimation { duration: ThemeBridge.fastMs > 0 ? 220 : 0; easing.type: Easing.OutCubic }
    }

    ColumnLayout {
      anchors.fill: parent
      anchors.margins: 16
      spacing: 14
      RowLayout {
        Layout.fillWidth: true
        spacing: 8
        MiniButton { label: "Playlist"; boxHeight: 38; fontSize: 14; hPadding: 16; selected: root.shownPanel === "playlist"; onClicked: root.panel = "playlist" }
        MiniButton { label: "Subtitles"; boxHeight: 38; fontSize: 14; hPadding: 16; selected: root.shownPanel === "subtitles"; onClicked: root.panel = "subtitles" }
        MiniButton { label: "Tracks"; boxHeight: 38; fontSize: 14; hPadding: 16; selected: root.shownPanel === "tracks"; onClicked: root.panel = "tracks" }
        MiniButton { label: "Video"; boxHeight: 38; fontSize: 14; hPadding: 16; selected: root.shownPanel === "video"; onClicked: root.panel = "video" }
        Item { Layout.fillWidth: true }
        MiniButton { label: "Done"; boxHeight: 38; fontSize: 14; hPadding: 14; onClicked: root.panel = "" }
      }

      Item {
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true

        RScrollView {
          id: panelScroll
          anchors.fill: parent
          clip: true
          contentWidth: availableWidth
          ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
          ScrollBar.vertical.policy: ScrollBar.AlwaysOn

          ColumnLayout {
            width: panelScroll.availableWidth
            spacing: 12

          // ------------------------------ playlist ------------------------------
          ColumnLayout {
            visible: root.shownPanel === "playlist"
            Layout.fillWidth: true
            spacing: 12
            RowLayout {
              Layout.fillWidth: true
              spacing: 6
              Text {
                Layout.fillWidth: true
                text: VideoPlayer.playlistCount === 1 ? "1 video" : VideoPlayer.playlistCount + " videos"
                color: ThemeBridge.textDim
                font.pixelSize: 13
              }
              MiniButton { label: "Add…"; boxHeight: 32; onClicked: { openDialog.addMode = true; openDialog.open(); } }
              MiniButton { visible: VideoPlayer.playlistCount > 0; label: "Clear"; boxHeight: 32; danger: true; onClicked: VideoPlayer.clearPlaylist() }
            }
            Text {
              visible: VideoPlayer.playlistCount === 0
              Layout.fillWidth: true
              text: "The playlist is empty. Add videos here, or open a folder from the start screen."
              color: ThemeBridge.textDim
              font.pixelSize: 13
              wrapMode: Text.WordWrap
            }
            Repeater {
              id: playlistRepeater
              model: VideoPlayer.playlist
              delegate: Rectangle {
                id: plRow
                required property var modelData
                required property int index
                readonly property bool current: VideoPlayer.currentIndex === plRow.index
                readonly property bool dropTarget: root.playlistDragIndex >= 0 && root.playlistDragIndex !== plRow.index && root.playlistDropIndex === plRow.index
                readonly property var libItem: modelData.itemId ? LibraryModel.itemById(modelData.itemId) : null
                Layout.fillWidth: true
                Layout.preferredHeight: 64
                radius: ThemeBridge.radiusSmall
                border.width: dropTarget ? 2 : 0
                border.color: ThemeBridge.tint
                opacity: root.playlistDragIndex === plRow.index ? 0.55 : 1
                color: current ? Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.22)
                     : plMouse.containsMouse ? Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.07) : "transparent"
                MouseArea {
                  id: plMouse
                  anchors.fill: parent
                  hoverEnabled: true
                  cursorShape: Qt.PointingHandCursor
                  onClicked: { if (!plRow.current) VideoPlayer.playAt(plRow.index); }
                }
                RowLayout {
                  anchors.fill: parent
                  anchors.leftMargin: 6
                  anchors.rightMargin: 6
                  spacing: 8
                  Rectangle {
                    Layout.preferredWidth: 18
                    Layout.fillHeight: true
                    color: "transparent"
                    Text {
                      anchors.centerIn: parent
                      text: "≡"
                      color: ThemeBridge.textDim
                      font.pixelSize: 16
                    }
                    MouseArea {
                      id: plDragMouse
                      anchors.fill: parent
                      hoverEnabled: true
                      cursorShape: Qt.SizeVerCursor
                      preventStealing: true
                      onPressed: (mouse) => {
                        root.playlistDragIndex = plRow.index;
                        root.playlistDropIndex = plRow.index;
                      }
                      onPositionChanged: (mouse) => {
                        if (root.playlistDragIndex < 0) return;
                        const p = mapToItem(root, mouse.x, mouse.y);
                        root.playlistDropIndex = root.playlistIndexAt(p.y);
                      }
                      onReleased: () => {
                        if (root.playlistDragIndex >= 0 && root.playlistDropIndex >= 0 && root.playlistDropIndex !== root.playlistDragIndex)
                          VideoPlayer.moveEntry(root.playlistDragIndex, root.playlistDropIndex);
                        root.playlistDragIndex = -1;
                        root.playlistDropIndex = -1;
                      }
                      onCanceled: { root.playlistDragIndex = -1; root.playlistDropIndex = -1; }
                    }
                  }
                  Item {
                    Layout.preferredWidth: 34
                    Layout.preferredHeight: 48
                    Rectangle {
                      anchors.fill: parent
                      radius: 4
                      color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.08)
                      clip: true
                      Image {
                        anchors.fill: parent
                        source: plRow.libItem && plRow.libItem.coverUrl ? plRow.libItem.coverUrl : ""
                        fillMode: Image.PreserveAspectCrop
                        asynchronous: true
                        visible: status === Image.Ready
                      }
                      Icon {
                        anchors.centerIn: parent
                        visible: !plRow.libItem || !plRow.libItem.coverUrl
                        name: "film"
                        size: 14
                        color: ThemeBridge.textDim
                      }
                    }
                    Rectangle {
                      anchors.centerIn: parent
                      visible: plRow.current
                      width: 20
                      height: 20
                      radius: 10
                      color: "#cc000000"
                      Icon {
                        anchors.centerIn: parent
                        name: VideoPlayer.playing ? "volume" : "play"
                        size: 12
                        color: ThemeBridge.tint
                      }
                    }
                    Text {
                      anchors.left: parent.left
                      anchors.top: parent.top
                      anchors.margins: 1
                      visible: !plRow.current
                      text: String(plRow.index + 1)
                      color: "white"
                      font.pixelSize: 9
                      style: Text.Outline
                      styleColor: "#cc000000"
                    }
                  }
                  ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 0
                    Text {
                      Layout.fillWidth: true
                      text: plRow.modelData.title
                      color: plRow.current ? ThemeBridge.text : ThemeBridge.textDim
                      elide: Text.ElideRight
                      font.pixelSize: 14
                      font.weight: plRow.current ? Font.DemiBold : Font.Normal
                    }
                    Text {
                      Layout.fillWidth: true
                      visible: plRow.libItem && plRow.libItem.year ? true : false
                      text: plRow.libItem && plRow.libItem.year ? String(plRow.libItem.year) + (plRow.libItem.kindLabel ? " · " + String(plRow.libItem.kindLabel) : "") : ""
                      color: ThemeBridge.textDim
                      font.pixelSize: 11
                      elide: Text.ElideRight
                    }
                  }
                  MiniButton { visible: plMouse.containsMouse && plRow.index > 0; label: "↑"; boxHeight: 30; tip: "Move up"; onClicked: VideoPlayer.moveEntry(plRow.index, plRow.index - 1) }
                  MiniButton { visible: plMouse.containsMouse && plRow.index < VideoPlayer.playlistCount - 1; label: "↓"; boxHeight: 30; tip: "Move down"; onClicked: VideoPlayer.moveEntry(plRow.index, plRow.index + 1) }
                  MiniButton { visible: plMouse.containsMouse; label: "×"; boxHeight: 30; danger: true; tip: "Remove from playlist"; onClicked: VideoPlayer.removeAt(plRow.index) }
                }
              }
            }
          }

          // ------------------------------ subtitles -----------------------------
          ColumnLayout {
            visible: root.shownPanel === "subtitles"
            Layout.fillWidth: true
            spacing: 12
            RowLayout {
              Layout.fillWidth: true
              spacing: 10
              Text {
                Layout.fillWidth: true
                text: "Subtitles"
                color: ThemeBridge.text
                font.family: ThemeBridge.fontMedium
                font.pixelSize: 15
                font.weight: Font.DemiBold
              }
              RSwitch {
                checked: VideoPlayer.subtitleTrack > 0
                enabled: VideoPlayer.subtitleTracks.length > 0
                onToggled: (value) => {
                  if (value) { if (VideoPlayer.subtitleTrack === 0) VideoPlayer.toggleSubtitles(); }
                  else VideoPlayer.setSubtitleTrack(0);
                }
              }
            }
            Text {
              visible: VideoPlayer.subtitleTracks.length === 0
              Layout.fillWidth: true
              text: "No embedded subtitles in this video. Load an external .srt, .ass or .vtt file below."
              color: ThemeBridge.textDim
              font.pixelSize: 13
              wrapMode: Text.WordWrap
            }
            Rectangle {
              visible: VideoPlayer.subtitleTracks.length > 0
              Layout.fillWidth: true
              Layout.preferredHeight: 48
              radius: ThemeBridge.radiusSmall
              color: VideoPlayer.subtitleTrack === 0 ? Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.18) : "transparent"
              border.width: 1
              border.color: VideoPlayer.subtitleTrack === 0 ? ThemeBridge.tint : "transparent"
              RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                spacing: 10
                Icon { visible: VideoPlayer.subtitleTrack === 0; name: "check"; size: 16; color: ThemeBridge.tint }
                Text { Layout.fillWidth: true; text: "Off"; color: ThemeBridge.text; font.pixelSize: 14 }
              }
              MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: VideoPlayer.setSubtitleTrack(0)
              }
            }
            Repeater {
              model: VideoPlayer.subtitleTracks
              delegate: Rectangle {
                id: subRow
                required property var modelData
                readonly property bool selected: VideoPlayer.subtitleTrack === modelData.id
                Layout.fillWidth: true
                Layout.preferredHeight: 48
                radius: ThemeBridge.radiusSmall
                color: selected ? Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.22)
                     : subMouse.containsMouse ? Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.07) : "transparent"
                border.width: 1
                border.color: selected ? Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.6) : "transparent"
                MouseArea {
                  id: subMouse
                  anchors.fill: parent
                  hoverEnabled: true
                  cursorShape: Qt.PointingHandCursor
                  onClicked: VideoPlayer.setSubtitleTrack(subRow.modelData.id)
                }
                RowLayout {
                  anchors.fill: parent
                  anchors.leftMargin: 12
                  anchors.rightMargin: 12
                  spacing: 10
                  Icon { visible: subRow.selected; name: "check"; size: 16; color: ThemeBridge.tint }
                  Text {
                    Layout.fillWidth: true
                    text: subRow.modelData.label
                    color: ThemeBridge.text
                    elide: Text.ElideRight
                    font.pixelSize: 14
                    font.weight: subRow.selected ? Font.DemiBold : Font.Normal
                  }
                  Text {
                    visible: subRow.modelData.default === true
                    text: "default"
                    color: ThemeBridge.textDim
                    font.pixelSize: 11
                  }
                  MiniButton {
                    visible: subRow.modelData.external === true
                    label: "×"
                    danger: true
                    boxHeight: 30
                    hPadding: 10
                    tip: "Remove this loaded subtitle track"
                    onClicked: VideoPlayer.removeSubtitleTrack(subRow.modelData.id)
                  }
                }
              }
            }
            RowLayout {
              Layout.fillWidth: true
              spacing: 8
              RButton { Layout.fillWidth: true; text: "Load subtitle…"; icon: "folder"; onClicked: subtitleDialog.open() }
              RButton { text: "Next"; icon: "next"; enabled: VideoPlayer.subtitleTracks.length > 0; tip: "Switch to the next subtitle track"; onClicked: VideoPlayer.cycleSubtitleTrack() }
            }

            // ---- subtitle search: local files and SubDL (opens in its own popup) -----------------------
            RButton {
              Layout.fillWidth: true
              text: SubtitleBridge.searching ? "Searching subtitles…" : "Find subtitles…"
              icon: "search"
              onClicked: subtitleSearchPopup.open()
            }

            ColumnLayout {
              Layout.fillWidth: true
              spacing: 5
              Text { text: "Second subtitle (dual subtitles)"; color: ThemeBridge.textDim; font.pixelSize: 13 }
              RComboBox {
                id: secondaryCombo
                Layout.fillWidth: true
                implicitHeight: 38
                font.pixelSize: 14
                textRole: "text"
                valueRole: "value"
                model: root.secondaryOptions
                onActivated: (index) => {
                  if (index >= 0 && index < root.secondaryOptions.length)
                    VideoPlayer.setSecondarySubtitleTrack(root.secondaryOptions[index].value);
                }
              }
              Binding {
                target: secondaryCombo
                property: "currentIndex"
                value: root.secondaryIndex
                when: !secondaryCombo.popup.visible
                restoreMode: Binding.RestoreBindingOrValue
              }
            }

            // ---- subtitles found next to this video or already downloaded for it ----------------------
            Text {
              Layout.fillWidth: true
              Layout.topMargin: 4
              text: "Available subtitles for this video"
              color: ThemeBridge.text
              font.family: ThemeBridge.fontMedium
              font.pixelSize: 14
              font.weight: Font.DemiBold
            }
            Text {
              Layout.fillWidth: true
              visible: SubtitleBridge.localResults.length === 0
              text: "No subtitle files next to this video or downloaded for it yet. Use Find subtitles… to search online."
              color: ThemeBridge.textDim
              font.pixelSize: 12
              wrapMode: Text.WordWrap
            }
            Repeater {
              model: SubtitleBridge.localResults
              delegate: Rectangle {
                id: localSubRowCard
                required property var modelData
                required property int index
                readonly property string sourceLabel: modelData.source === "downloaded" ? "Downloaded"
                                                       : modelData.source === "sidecar" ? "Next to video" : "Cached"
                Layout.fillWidth: true
                Layout.preferredHeight: localSubRowLayout.implicitHeight + 22
                radius: ThemeBridge.radiusSmall
                color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.045)
                border.width: 1
                border.color: ThemeBridge.border
                RowLayout {
                  id: localSubRowLayout
                  anchors.left: parent.left
                  anchors.right: parent.right
                  anchors.verticalCenter: parent.verticalCenter
                  anchors.leftMargin: 12
                  anchors.rightMargin: 10
                  spacing: 10
                  Icon { name: "subtitles"; size: 17; color: ThemeBridge.textDim }
                  ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Text {
                      Layout.fillWidth: true
                      text: localSubRowCard.modelData.name
                      color: ThemeBridge.text
                      font.pixelSize: 13
                      elide: Text.ElideMiddle
                    }
                    Text {
                      Layout.fillWidth: true
                      text: String(localSubRowCard.modelData.language || "Unknown") + " · " + localSubRowCard.sourceLabel
                      color: ThemeBridge.textDim
                      font.pixelSize: 11
                      elide: Text.ElideRight
                    }
                  }
                  RButton { text: "Main"; tip: "Use as the main subtitle"; onClicked: SubtitleBridge.loadLocal(localSubRowCard.index, false) }
                  RButton { text: "Second"; tip: "Use as the second subtitle (dual subtitles)"; onClicked: SubtitleBridge.loadLocal(localSubRowCard.index, true) }
                  MiniButton {
                    visible: localSubRowCard.modelData.source !== "sidecar"
                    label: "×"
                    danger: true
                    boxHeight: 30
                    hPadding: 10
                    tip: "Delete this subtitle from the cache"
                    onClicked: SubtitleBridge.removeLocal(localSubRowCard.index)
                  }
                }
              }
            }

            RowLayout {
              Layout.fillWidth: true
              spacing: 10
              Text { text: "Subtitle delay"; color: ThemeBridge.text; font.pixelSize: 13; font.weight: Font.DemiBold }
              Item { Layout.fillWidth: true }
              Text { text: root.delayText(VideoPlayer.subDelay); color: ThemeBridge.textDim; font.pixelSize: 13 }
            }
            RowLayout {
              Layout.fillWidth: true
              spacing: 6
              MiniButton { boxHeight: 34; hPadding: 12; label: "-1s"; onClicked: VideoPlayer.setSubDelay(VideoPlayer.subDelay - 1) }
              MiniButton { boxHeight: 34; hPadding: 12; label: "-0.1s"; onClicked: VideoPlayer.nudgeSubDelay(-100) }
              MiniButton { boxHeight: 34; hPadding: 12; label: "-0.05"; onClicked: VideoPlayer.nudgeSubDelay(-50) }
              MiniButton { boxHeight: 34; hPadding: 12; label: "Reset"; onClicked: VideoPlayer.setSubDelay(0) }
              MiniButton { boxHeight: 34; hPadding: 12; label: "+0.05"; onClicked: VideoPlayer.nudgeSubDelay(50) }
              MiniButton { boxHeight: 34; hPadding: 12; label: "+0.1s"; onClicked: VideoPlayer.nudgeSubDelay(100) }
              MiniButton { boxHeight: 34; hPadding: 12; label: "+1s"; onClicked: VideoPlayer.setSubDelay(VideoPlayer.subDelay + 1) }
            }

            RowLayout {
              visible: VideoPlayer.secondarySubtitleTrack > 0
              Layout.fillWidth: true
              Layout.topMargin: 4
              spacing: 10
              Text { text: "Second subtitle delay"; color: ThemeBridge.text; font.pixelSize: 13; font.weight: Font.DemiBold }
              Item { Layout.fillWidth: true }
              Text { text: root.delayText(VideoPlayer.sub2Delay); color: ThemeBridge.textDim; font.pixelSize: 13 }
            }
            RowLayout {
              visible: VideoPlayer.secondarySubtitleTrack > 0
              Layout.fillWidth: true
              spacing: 6
              MiniButton { boxHeight: 34; hPadding: 12; label: "-1s"; onClicked: VideoPlayer.setSub2Delay(VideoPlayer.sub2Delay - 1) }
              MiniButton { boxHeight: 34; hPadding: 12; label: "-0.1s"; onClicked: VideoPlayer.nudgeSub2Delay(-100) }
              MiniButton { boxHeight: 34; hPadding: 12; label: "-0.05"; onClicked: VideoPlayer.nudgeSub2Delay(-50) }
              MiniButton { boxHeight: 34; hPadding: 12; label: "Reset"; onClicked: VideoPlayer.setSub2Delay(0) }
              MiniButton { boxHeight: 34; hPadding: 12; label: "+0.05"; onClicked: VideoPlayer.nudgeSub2Delay(50) }
              MiniButton { boxHeight: 34; hPadding: 12; label: "+0.1s"; onClicked: VideoPlayer.nudgeSub2Delay(100) }
              MiniButton { boxHeight: 34; hPadding: 12; label: "+1s"; onClicked: VideoPlayer.setSub2Delay(VideoPlayer.sub2Delay + 1) }
            }

            // ---- main subtitle appearance ------------------------------------------------------------
            RowLayout {
              Layout.fillWidth: true
              Layout.topMargin: 6
              spacing: 10
              Text {
                Layout.fillWidth: true
                text: "Main subtitle appearance"
                color: ThemeBridge.text
                font.family: ThemeBridge.fontMedium
                font.pixelSize: 15
                font.weight: Font.DemiBold
              }
              MiniButton { label: "Reset"; boxHeight: 32; fontSize: 13; onClicked: root.resetSubtitleLook() }
            }
            TuneSlider { label: "Text size"; from: 20; to: 90; stepSize: 1; current: VideoPlayer.subFontSize; display: Math.round(VideoPlayer.subFontSize) + " px"; onMoved: (v) => VideoPlayer.subFontSize = Math.round(v) }
            TuneSlider { label: "Vertical position (0 = top, 100 = bottom)"; from: 0; to: 150; stepSize: 1; current: VideoPlayer.subPos; display: Math.round(VideoPlayer.subPos) + "%"; onMoved: (v) => VideoPlayer.subPos = Math.round(v) }
            TuneSlider { label: "Scale"; from: 0.5; to: 2.5; stepSize: 0.05; current: VideoPlayer.subScale; display: Number(VideoPlayer.subScale).toFixed(2) + "×"; onMoved: (v) => VideoPlayer.subScale = Math.round(v * 100) / 100 }
            TuneSlider { label: "Outline"; enabled: VideoPlayer.subBackground === 0; opacity: enabled ? 1 : 0.45; from: 0; to: 8; stepSize: 0.5; current: VideoPlayer.subOutline; display: Number(VideoPlayer.subOutline).toFixed(1); onMoved: (v) => VideoPlayer.subOutline = v }
            TuneSlider { label: "Background box"; from: 0; to: 100; stepSize: 1; current: VideoPlayer.subBackground; display: VideoPlayer.subBackground + "%"; onMoved: (v) => VideoPlayer.subBackground = Math.round(v) }
            RowLayout {
              Layout.fillWidth: true
              spacing: 10
              Text { text: "Text color"; color: ThemeBridge.text; font.pixelSize: 13 }
              Item { Layout.fillWidth: true }
              Row {
                spacing: 8
                Repeater {
                  model: ["#FFFFFF", "#FFE066", "#66E0FF", "#7CFF8A", "#FF8AD8", "#FFB347"]
                  delegate: Rectangle {
                    required property string modelData
                    width: 28
                    height: 28
                    radius: 14
                    color: modelData
                    border.width: VideoPlayer.subColor.toUpperCase() === modelData ? 3 : 1
                    border.color: VideoPlayer.subColor.toUpperCase() === modelData ? ThemeBridge.tint : Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.25)
                    scale: swMouse.containsMouse ? 1.12 : 1
                    Behavior on scale { NumberAnimation { duration: ThemeBridge.fastMs } }
                    MouseArea {
                      id: swMouse
                      anchors.fill: parent
                      hoverEnabled: true
                      cursorShape: Qt.PointingHandCursor
                      onClicked: VideoPlayer.subColor = modelData
                    }
                  }
                }
              }
            }
            RowLayout {
              Layout.fillWidth: true
              spacing: 10
              Text { Layout.fillWidth: true; text: "Bold"; color: ThemeBridge.text; font.pixelSize: 13 }
              RSwitch { checked: VideoPlayer.subBold; onToggled: (v) => VideoPlayer.subBold = v }
            }
            RowLayout {
              Layout.fillWidth: true
              spacing: 10
              Text { Layout.fillWidth: true; text: "Override ASS/SSA styling (main subtitle)"; color: ThemeBridge.text; font.pixelSize: 13; wrapMode: Text.WordWrap }
              RSwitch { checked: VideoPlayer.forceSubStyle; onToggled: (v) => VideoPlayer.forceSubStyle = v }
            }
            Text {
              Layout.fillWidth: true
              text: "Off keeps the main subtitle's own ASS design (with your scale). On forces your font, color and outline on anime subtitles too."
              color: ThemeBridge.textDim
              font.pixelSize: 12
              wrapMode: Text.WordWrap
            }

            // ---- second subtitle appearance (only while a second subtitle is active) --------------
            ColumnLayout {
              visible: VideoPlayer.secondarySubtitleTrack > 0
              Layout.fillWidth: true
              spacing: 12
              RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 6
                spacing: 10
                Text {
                  Layout.fillWidth: true
                  text: "Second subtitle appearance"
                  color: ThemeBridge.text
                  font.family: ThemeBridge.fontMedium
                  font.pixelSize: 15
                  font.weight: Font.DemiBold
                }
                MiniButton { label: "Reset"; boxHeight: 32; fontSize: 13; onClicked: root.resetSecondSubtitleLook() }
              }
              TuneSlider { label: "Text size"; from: 20; to: 90; stepSize: 1; current: VideoPlayer.sub2FontSize; display: Math.round(VideoPlayer.sub2FontSize) + " px"; onMoved: (v) => VideoPlayer.sub2FontSize = Math.round(v) }
              TuneSlider { label: "Vertical position (0 = top, 100 = bottom)"; from: 0; to: 100; stepSize: 1; current: VideoPlayer.sub2Pos; display: Math.round(VideoPlayer.sub2Pos) + "%"; onMoved: (v) => VideoPlayer.sub2Pos = Math.round(v) }
              TuneSlider { label: "Scale"; from: 0.5; to: 2.5; stepSize: 0.05; current: VideoPlayer.sub2Scale; display: Number(VideoPlayer.sub2Scale).toFixed(2) + "×"; onMoved: (v) => VideoPlayer.sub2Scale = Math.round(v * 100) / 100 }
              TuneSlider { label: "Background box"; from: 0; to: 100; stepSize: 1; current: VideoPlayer.sub2Background; display: VideoPlayer.sub2Background + "%"; onMoved: (v) => VideoPlayer.sub2Background = Math.round(v) }
              RowLayout {
                Layout.fillWidth: true
                spacing: 10
                Text { text: "Text color"; color: ThemeBridge.text; font.pixelSize: 13 }
                Item { Layout.fillWidth: true }
                Row {
                  spacing: 8
                  Repeater {
                    model: ["#FFFFFF", "#FFE066", "#66E0FF", "#7CFF8A", "#FF8AD8", "#FFB347"]
                    delegate: Rectangle {
                      required property string modelData
                      width: 28
                      height: 28
                      radius: 14
                      color: modelData
                      border.width: VideoPlayer.sub2Color.toUpperCase() === modelData ? 3 : 1
                      border.color: VideoPlayer.sub2Color.toUpperCase() === modelData ? ThemeBridge.tint : Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.25)
                      scale: sw2Mouse.containsMouse ? 1.12 : 1
                      Behavior on scale { NumberAnimation { duration: ThemeBridge.fastMs } }
                      MouseArea {
                        id: sw2Mouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: VideoPlayer.sub2Color = modelData
                      }
                    }
                  }
                }
              }
              RowLayout {
                Layout.fillWidth: true
                spacing: 10
                Text { Layout.fillWidth: true; text: "Bold"; color: ThemeBridge.text; font.pixelSize: 13 }
                RSwitch { checked: VideoPlayer.sub2Bold; onToggled: (v) => VideoPlayer.sub2Bold = v }
              }
              Text {
                Layout.fillWidth: true
                text: "The second subtitle is drawn over the picture with its own style, so its color, size, bold and position stay independent from the main subtitle."
                color: ThemeBridge.textDim
                font.pixelSize: 12
                wrapMode: Text.WordWrap
              }
            }
          }

          // ------------------------------ tracks, chapters, info ----------------
          ColumnLayout {
            visible: root.shownPanel === "tracks"
            Layout.fillWidth: true
            spacing: 10
            Text { text: "Audio"; color: ThemeBridge.text; font.family: ThemeBridge.fontMedium; font.pixelSize: 15; font.weight: Font.DemiBold }
            Text { visible: VideoPlayer.audioTracks.length === 0; text: "No audio tracks"; color: ThemeBridge.textDim; font.pixelSize: 13 }
            Repeater {
              model: VideoPlayer.audioTracks
              delegate: Rectangle {
                id: audRow
                required property var modelData
                readonly property bool selected: VideoPlayer.audioTrack === modelData.id
                Layout.fillWidth: true
                Layout.preferredHeight: 48
                radius: ThemeBridge.radiusSmall
                color: selected ? Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.22)
                     : audMouse.containsMouse ? Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.07) : "transparent"
                border.width: 1
                border.color: selected ? Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.6) : "transparent"
                MouseArea {
                  id: audMouse
                  anchors.fill: parent
                  hoverEnabled: true
                  cursorShape: Qt.PointingHandCursor
                  onClicked: VideoPlayer.setAudioTrack(audRow.modelData.id)
                }
                RowLayout {
                  anchors.fill: parent
                  anchors.leftMargin: 12
                  anchors.rightMargin: 12
                  spacing: 10
                  Icon { visible: audRow.selected; name: "check"; size: 14; color: ThemeBridge.tint }
                  Text {
                    Layout.fillWidth: true
                    text: audRow.modelData.label
                    color: ThemeBridge.text
                    elide: Text.ElideRight
                    font.pixelSize: 14
                    font.weight: audRow.selected ? Font.DemiBold : Font.Normal
                  }
                }
              }
            }
            RowLayout {
              Layout.fillWidth: true
              spacing: 10
              Text { text: "Audio delay"; color: ThemeBridge.text; font.pixelSize: 13; font.weight: Font.DemiBold }
              Item { Layout.fillWidth: true }
              Text { text: root.delayText(VideoPlayer.audioDelay); color: ThemeBridge.textDim; font.pixelSize: 13 }
            }
            RowLayout {
              Layout.fillWidth: true
              spacing: 7
              MiniButton { boxHeight: 32; hPadding: 12; label: "-1s"; onClicked: VideoPlayer.setAudioDelay(VideoPlayer.audioDelay - 1) }
              MiniButton { boxHeight: 32; hPadding: 12; label: "-0.1s"; onClicked: VideoPlayer.nudgeAudioDelay(-100) }
              MiniButton { boxHeight: 32; hPadding: 12; label: "-0.05"; onClicked: VideoPlayer.nudgeAudioDelay(-50) }
              MiniButton { boxHeight: 32; hPadding: 12; label: "Reset"; onClicked: VideoPlayer.setAudioDelay(0) }
              MiniButton { boxHeight: 32; hPadding: 12; label: "+0.05"; onClicked: VideoPlayer.nudgeAudioDelay(50) }
              MiniButton { boxHeight: 32; hPadding: 12; label: "+0.1s"; onClicked: VideoPlayer.nudgeAudioDelay(100) }
              MiniButton { boxHeight: 32; hPadding: 12; label: "+1s"; onClicked: VideoPlayer.setAudioDelay(VideoPlayer.audioDelay + 1) }
            }

            Text { Layout.topMargin: 4; text: "Chapters"; color: ThemeBridge.text; font.family: ThemeBridge.fontMedium; font.pixelSize: 15; font.weight: Font.DemiBold }
            Text { visible: VideoPlayer.chapters.length === 0; text: "This video has no chapters."; color: ThemeBridge.textDim; font.pixelSize: 13 }
            Repeater {
              model: VideoPlayer.chapters
              delegate: Rectangle {
                id: chRow
                required property var modelData
                required property int index
                readonly property bool current: VideoPlayer.currentChapter === chRow.index
                Layout.fillWidth: true
                Layout.preferredHeight: 44
                radius: ThemeBridge.radiusSmall
                color: current ? Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.2)
                     : chMouse.containsMouse ? Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.07) : "transparent"
                MouseArea {
                  id: chMouse
                  anchors.fill: parent
                  hoverEnabled: true
                  cursorShape: Qt.PointingHandCursor
                  onClicked: VideoPlayer.seekToChapter(chRow.index)
                }
                RowLayout {
                  anchors.fill: parent
                  anchors.leftMargin: 12
                  anchors.rightMargin: 12
                  spacing: 10
                  Text {
                    Layout.preferredWidth: 54
                    text: VideoPlayer.formatTime(chRow.modelData.time)
                    color: chRow.current ? ThemeBridge.tint : ThemeBridge.textDim
                    font.pixelSize: 12
                  }
                  Text {
                    Layout.fillWidth: true
                    text: chRow.modelData.title
                    color: ThemeBridge.text
                    elide: Text.ElideRight
                    font.pixelSize: 13
                    font.weight: chRow.current ? Font.DemiBold : Font.Normal
                  }
                }
              }
            }

            Text { Layout.topMargin: 4; text: "Media info"; color: ThemeBridge.text; font.family: ThemeBridge.fontMedium; font.pixelSize: 15; font.weight: Font.DemiBold }
            Repeater {
              model: root.infoRows
              delegate: RowLayout {
                required property var modelData
                Layout.fillWidth: true
                spacing: 10
                Text {
                  Layout.preferredWidth: 102
                  text: modelData.label
                  color: ThemeBridge.textDim
                  font.pixelSize: 13
                }
                Text {
                  Layout.fillWidth: true
                  text: modelData.value
                  color: ThemeBridge.text
                  font.pixelSize: 13
                  wrapMode: Text.WordWrap
                }
              }
            }
            Text {
              visible: root.infoRows.length === 0 && VideoPlayer.loaded
              text: "No media details reported by mpv."
              color: ThemeBridge.textDim
              font.pixelSize: 13
            }
          }

          // ------------------------------ video settings ------------------------
          ColumnLayout {
            visible: root.shownPanel === "video"
            Layout.fillWidth: true
            spacing: 10
            Text { text: "Playback"; color: ThemeBridge.text; font.family: ThemeBridge.fontMedium; font.pixelSize: 15; font.weight: Font.DemiBold }
            RowLayout {
              Layout.fillWidth: true
              spacing: 10
              Text { Layout.fillWidth: true; text: "Hardware decoding"; color: ThemeBridge.text; font.pixelSize: 13; wrapMode: Text.WordWrap }
              RComboBox {
                id: hwCombo
                implicitHeight: 38
                font.pixelSize: 14
                Layout.preferredWidth: 190
                textRole: "text"
                valueRole: "value"
                model: root.hwdecOptions
                onActivated: (index) => {
                  if (index >= 0 && index < root.hwdecOptions.length)
                    VideoPlayer.hwdec = root.hwdecOptions[index].value;
                }
              }
              Binding {
                target: hwCombo
                property: "currentIndex"
                value: root.hwdecIndex
                when: !hwCombo.popup.visible
                restoreMode: Binding.RestoreBindingOrValue
              }
            }
            RowLayout {
              Layout.fillWidth: true
              spacing: 10
              Text { Layout.fillWidth: true; text: "Fall back to software if hardware decoding fails"; color: ThemeBridge.text; font.pixelSize: 13; wrapMode: Text.WordWrap }
              RSwitch { checked: VideoPlayer.hwdecFallback; onToggled: (v) => VideoPlayer.hwdecFallback = v }
            }
            Text {
              Layout.fillWidth: true
              text: "Hardware decoding lets the graphics card decode the video instead of the CPU: lower CPU use, less heat and fan noise, smoother 4K. The picture is the same — no quality is lost. Auto (safe) only enables a GPU path that is reliable for that codec and falls back to software by itself. A different choice applies to the next video opened; software is always available."
              color: ThemeBridge.textDim
              font.pixelSize: 12
              wrapMode: Text.WordWrap
            }
            RowLayout {
              Layout.fillWidth: true
              spacing: 6
              RButton { text: "Detect hardware"; icon: "gauge"; small: true; onClicked: VideoPlayer.detectHwdec() }
              RButton {
                text: VideoPlayer.hwdecTestRunning ? "Testing…" : "Test with this video"
                icon: "play"
                small: true
                enabled: VideoPlayer.loaded && !VideoPlayer.hwdecTestRunning
                onClicked: VideoPlayer.testHwdec()
              }
            }
            Text {
              visible: root.hwReport && root.hwReport.detail ? true : false
              Layout.fillWidth: true
              text: root.hwReport && root.hwReport.detail ? String(root.hwReport.detail) : ""
              color: ThemeBridge.textDim
              font.pixelSize: 12
              wrapMode: Text.WordWrap
            }
            Text {
              visible: root.hwReport && root.hwReport.testMessage ? true : false
              Layout.fillWidth: true
              text: root.hwReport && root.hwReport.testMessage ? String(root.hwReport.testMessage) : ""
              color: root.hwReport && root.hwReport.testHardware === true ? ThemeBridge.tint : ThemeBridge.textDim
              font.pixelSize: 12
              wrapMode: Text.WordWrap
            }
            Text {
              visible: root.hwReport && root.hwReport.active ? true : false
              Layout.fillWidth: true
              text: root.hwReport && root.hwReport.active ? "Currently decoding with: " + String(root.hwReport.active) : ""
              color: ThemeBridge.textDim
              font.pixelSize: 12
              wrapMode: Text.WordWrap
            }
            RowLayout {
              Layout.fillWidth: true
              spacing: 10
              Text { Layout.fillWidth: true; text: "Auto-play next video"; color: ThemeBridge.text; font.pixelSize: 13 }
              RSwitch { checked: VideoPlayer.autoPlayNext; onToggled: (v) => VideoPlayer.autoPlayNext = v }
            }
            RowLayout {
              Layout.fillWidth: true
              spacing: 10
              Text { Layout.fillWidth: true; text: "Resume where I left off"; color: ThemeBridge.text; font.pixelSize: 13 }
              RSwitch { checked: VideoPlayer.resumePlayback; onToggled: (v) => VideoPlayer.resumePlayback = v }
            }
            RowLayout {
              Layout.fillWidth: true
              spacing: 10
              Text { Layout.fillWidth: true; text: "Shuffle playlist"; color: ThemeBridge.text; font.pixelSize: 13 }
              RSwitch { checked: VideoPlayer.shuffle; onToggled: (v) => VideoPlayer.shuffle = v }
            }
            Text { text: "Repeat mode"; color: ThemeBridge.text; font.pixelSize: 13 }
            Row {
              spacing: 7
              Repeater {
                model: [{ label: "Off", value: "off" }, { label: "All", value: "all" }, { label: "One", value: "one" }]
                delegate: MiniButton {
                  required property var modelData
                  label: modelData.label
                  selected: VideoPlayer.repeat === modelData.value
                  onClicked: VideoPlayer.repeat = modelData.value
                }
              }
            }
            RowLayout {
              Layout.fillWidth: true
              spacing: 6
              MiniButton { label: "− 1 frame"; tip: "Step one frame back (pauses)"; onClicked: VideoPlayer.frameBackStep() }
              MiniButton { label: "+ 1 frame"; tip: "Step one frame forward (pauses)"; onClicked: VideoPlayer.frameStep() }
            }

            RowLayout {
              Layout.fillWidth: true
              Layout.topMargin: 4
              Text {
                Layout.fillWidth: true
                text: "Picture"
                color: ThemeBridge.text
                font.family: ThemeBridge.fontMedium
                font.pixelSize: 15
                font.weight: Font.DemiBold
              }
              MiniButton { label: "Reset"; tip: "Reset zoom, rotation, aspect and colors"; onClicked: VideoPlayer.resetVideoAdjustments() }
            }
            TuneSlider { label: "Brightness"; from: -100; to: 100; stepSize: 1; current: VideoPlayer.brightness; display: "" + Math.round(VideoPlayer.brightness); onMoved: (v) => VideoPlayer.brightness = Math.round(v) }
            TuneSlider { label: "Contrast"; from: -100; to: 100; stepSize: 1; current: VideoPlayer.contrast; display: "" + Math.round(VideoPlayer.contrast); onMoved: (v) => VideoPlayer.contrast = Math.round(v) }
            TuneSlider { label: "Saturation"; from: -100; to: 100; stepSize: 1; current: VideoPlayer.saturation; display: "" + Math.round(VideoPlayer.saturation); onMoved: (v) => VideoPlayer.saturation = Math.round(v) }
            TuneSlider { label: "Gamma"; from: -100; to: 100; stepSize: 1; current: VideoPlayer.gamma; display: "" + Math.round(VideoPlayer.gamma); onMoved: (v) => VideoPlayer.gamma = Math.round(v) }
            TuneSlider { label: "Hue"; from: -100; to: 100; stepSize: 1; current: VideoPlayer.hue; display: "" + Math.round(VideoPlayer.hue); onMoved: (v) => VideoPlayer.hue = Math.round(v) }

            Text { Layout.topMargin: 4; text: "Aspect ratio"; color: ThemeBridge.text; font.pixelSize: 13 }
            Row {
              spacing: 7
              Repeater {
                model: ["auto", "16:9", "4:3", "21:9", "1:1"]
                delegate: MiniButton {
                  required property string modelData
                  label: modelData === "auto" ? "Auto" : modelData
                  selected: VideoPlayer.aspect === modelData
                  onClicked: VideoPlayer.aspect = modelData
                }
              }
            }
            Text { Layout.topMargin: 4; text: "Rotation"; color: ThemeBridge.text; font.pixelSize: 13 }
            Row {
              spacing: 7
              Repeater {
                model: [0, 90, 180, 270]
                delegate: MiniButton {
                  required property int modelData
                  label: modelData + "°"
                  selected: VideoPlayer.videoRotation === modelData
                  onClicked: VideoPlayer.videoRotation = modelData
                }
              }
            }
            RowLayout {
              Layout.fillWidth: true
              spacing: 6
              Text { Layout.fillWidth: true; text: "Zoom"; color: ThemeBridge.text; font.pixelSize: 13 }
              MiniButton { label: "−"; tip: "Zoom out"; onClicked: VideoPlayer.setVideoZoom(VideoPlayer.videoZoom - 0.1) }
              Text {
                Layout.preferredWidth: 48
                horizontalAlignment: Text.AlignHCenter
                text: Math.round(Math.pow(2, VideoPlayer.videoZoom) * 100) + "%"
                color: ThemeBridge.text
                font.pixelSize: 13
              }
              MiniButton { label: "+"; tip: "Zoom in"; onClicked: VideoPlayer.setVideoZoom(VideoPlayer.videoZoom + 0.1) }
              MiniButton { label: "100%"; tip: "Reset zoom"; onClicked: VideoPlayer.setVideoZoom(0) }
            }
            Text { Layout.topMargin: 4; text: "Deinterlacing"; color: ThemeBridge.text; font.pixelSize: 13 }
            Row {
              spacing: 7
              Repeater {
                model: [{ label: "Off", value: "no" }, { label: "Auto", value: "auto" }, { label: "On", value: "yes" }]
                delegate: MiniButton {
                  required property var modelData
                  label: modelData.label
                  selected: VideoPlayer.deinterlace === modelData.value
                  onClicked: VideoPlayer.deinterlace = modelData.value
                }
              }
            }

            RowLayout {
              Layout.fillWidth: true
              Layout.topMargin: 4
              Text {
                Layout.fillWidth: true
                text: "HDR & tone mapping"
                color: ThemeBridge.text
                font.family: ThemeBridge.fontMedium
                font.pixelSize: 15
                font.weight: Font.DemiBold
              }
            }
            RowLayout {
              Layout.fillWidth: true
              spacing: 10
              Text { Layout.fillWidth: true; text: "HDR to SDR curve"; color: ThemeBridge.text; font.pixelSize: 13; wrapMode: Text.WordWrap }
              RComboBox {
                id: toneCombo
                implicitHeight: 38
                font.pixelSize: 14
                Layout.preferredWidth: 190
                textRole: "text"
                valueRole: "value"
                model: root.toneMappingOptions
                onActivated: (index) => {
                  if (index >= 0 && index < root.toneMappingOptions.length)
                    VideoPlayer.toneMapping = root.toneMappingOptions[index].value;
                }
              }
              Binding {
                target: toneCombo
                property: "currentIndex"
                value: root.toneMappingIndex
                when: !toneCombo.popup.visible
                restoreMode: Binding.RestoreBindingOrValue
              }
            }
            TuneSlider {
              label: "Screen brightness target"
              from: 0
              to: 2000
              stepSize: 50
              current: VideoPlayer.targetPeak
              display: VideoPlayer.targetPeak <= 0 ? "Auto" : Math.round(VideoPlayer.targetPeak) + " nits"
              onMoved: (v) => VideoPlayer.targetPeak = Math.round(v)
            }
            RowLayout {
              Layout.fillWidth: true
              spacing: 10
              Text { Layout.fillWidth: true; text: "Measure scene brightness while playing"; color: ThemeBridge.text; font.pixelSize: 13; wrapMode: Text.WordWrap }
              RSwitch { checked: VideoPlayer.hdrComputePeak; onToggled: (v) => VideoPlayer.hdrComputePeak = v }
            }
            Text {
              Layout.fillWidth: true
              text: "Only matters for HDR or wide-color (10-bit) files: mpv maps bright highlights and colors onto your SDR screen with the chosen curve. Auto picks the best curve for the file and leaves normal 8-bit video untouched."
              color: ThemeBridge.textDim
              font.pixelSize: 12
              wrapMode: Text.WordWrap
            }

            RowLayout {
              Layout.fillWidth: true
              Layout.topMargin: 4
              Text {
                Layout.fillWidth: true
                text: "Audio output & effects"
                color: ThemeBridge.text
                font.family: ThemeBridge.fontMedium
                font.pixelSize: 15
                font.weight: Font.DemiBold
              }
            }
            Text { text: "Output device"; color: ThemeBridge.text; font.pixelSize: 13 }
            RComboBox {
              id: audioDeviceCombo
              implicitHeight: 38
              font.pixelSize: 14
              Layout.fillWidth: true
              textRole: "label"
              valueRole: "id"
              model: root.audioDeviceOptions
              onActivated: (index) => {
                if (index >= 0 && index < root.audioDeviceOptions.length)
                  VideoPlayer.audioDevice = root.audioDeviceOptions[index].id;
              }
            }
            Binding {
              target: audioDeviceCombo
              property: "currentIndex"
              value: root.audioDeviceIndex
              when: !audioDeviceCombo.popup.visible
              restoreMode: Binding.RestoreBindingOrValue
            }
            Text { Layout.topMargin: 2; text: "Sound effect"; color: ThemeBridge.text; font.pixelSize: 13 }
            RComboBox {
              id: audioEffectCombo
              implicitHeight: 38
              font.pixelSize: 14
              Layout.fillWidth: true
              textRole: "text"
              valueRole: "value"
              model: root.audioEffectOptions
              onActivated: (index) => {
                if (index >= 0 && index < root.audioEffectOptions.length)
                  VideoPlayer.audioEffect = root.audioEffectOptions[index].value;
              }
            }
            Binding {
              target: audioEffectCombo
              property: "currentIndex"
              value: root.audioEffectIndex
              when: !audioEffectCombo.popup.visible
              restoreMode: Binding.RestoreBindingOrValue
            }
            Text {
              Layout.fillWidth: true
              text: "Night mode even-outs quiet dialogue and loud explosions so you can listen at low volume. Normalize lifts quiet tracks; Loudness targets EBU R128."
              color: ThemeBridge.textDim
              font.pixelSize: 12
              wrapMode: Text.WordWrap
            }
            RowLayout {
              Layout.fillWidth: true
              Layout.topMargin: 2
              spacing: 10
              Text { Layout.fillWidth: true; text: "Equalizer"; color: ThemeBridge.text; font.pixelSize: 13; font.weight: Font.DemiBold }
              RSwitch { checked: VideoPlayer.equalizerOn; onToggled: (v) => VideoPlayer.equalizerOn = v }
            }
            RowLayout {
              visible: VideoPlayer.equalizerOn
              Layout.fillWidth: true
              spacing: 7
              Repeater {
                model: root.eqPresets
                delegate: MiniButton {
                  required property var modelData
                  label: modelData.text
                  boxHeight: 24
                  tip: "Apply the " + modelData.text + " preset"
                  onClicked: {
                    VideoPlayer.equalizer = modelData.bands.slice();
                    VideoPlayer.equalizerOn = true;
                  }
                }
              }
            }
            Repeater {
              model: 10
              delegate: TuneSlider {
                required property int index
                visible: VideoPlayer.equalizerOn
                label: (root.eqFrequencies[index] >= 1000 ? (root.eqFrequencies[index] / 1000) + " kHz" : root.eqFrequencies[index] + " Hz")
                from: -12
                to: 12
                stepSize: 1
                current: root.eqValue(index)
                display: (root.eqValue(index) > 0 ? "+" : "") + root.eqValue(index) + " dB"
                onMoved: (v) => VideoPlayer.setEqualizerBand(index, Math.round(v))
              }
            }

            RowLayout {
              Layout.fillWidth: true
              Layout.topMargin: 4
              Text {
                Layout.fillWidth: true
                text: "Series & anime"
                color: ThemeBridge.text
                font.family: ThemeBridge.fontMedium
                font.pixelSize: 15
                font.weight: Font.DemiBold
              }
            }
            RowLayout {
              Layout.fillWidth: true
              spacing: 10
              Text { Layout.fillWidth: true; text: "Skip intro chapters automatically"; color: ThemeBridge.text; font.pixelSize: 13; wrapMode: Text.WordWrap }
              RSwitch { checked: VideoPlayer.skipIntroAuto; onToggled: (v) => VideoPlayer.skipIntroAuto = v }
            }
            RowLayout {
              Layout.fillWidth: true
              spacing: 10
              Text { Layout.fillWidth: true; text: "Skip ending / credits automatically"; color: ThemeBridge.text; font.pixelSize: 13; wrapMode: Text.WordWrap }
              RSwitch { checked: VideoPlayer.skipOutroAuto; onToggled: (v) => VideoPlayer.skipOutroAuto = v }
            }
            Text {
              Layout.fillWidth: true
              text: "Save the opening and ending points once at their start and end while watching; they are kept per file. Chapter names such as Intro / Opening / Ending / Credits are detected too. Buttons appear over the video whenever a jump is available."
              color: ThemeBridge.textDim
              font.pixelSize: 12
              wrapMode: Text.WordWrap
            }
            Text { Layout.topMargin: 2; text: "Intro"; color: ThemeBridge.text; font.pixelSize: 13; font.weight: Font.DemiBold }
            RowLayout {
              Layout.fillWidth: true
              spacing: 7
              MiniButton { label: "Set start"; tip: "Save the current position as intro start"; onClicked: VideoPlayer.setSkipPoint("introStart") }
              MiniButton { label: "Set end"; tip: "Save the current position as intro end"; onClicked: VideoPlayer.setSkipPoint("introEnd") }
              MiniButton { label: "Skip"; tip: "Jump past the intro now"; onClicked: VideoPlayer.skipIntro() }
              MiniButton { label: "Clear"; danger: true; tip: "Forget the saved intro range"; onClicked: VideoPlayer.clearSkipRange("intro") }
            }
            Text { Layout.topMargin: 2; text: "Outro"; color: ThemeBridge.text; font.pixelSize: 13; font.weight: Font.DemiBold }
            RowLayout {
              Layout.fillWidth: true
              spacing: 7
              MiniButton { label: "Set start"; tip: "Save the current position as outro start"; onClicked: VideoPlayer.setSkipPoint("outroStart") }
              MiniButton { label: "Set end"; tip: "Save the current position as outro end"; onClicked: VideoPlayer.setSkipPoint("outroEnd") }
              MiniButton { label: "Skip"; tip: "Jump past the ending now"; onClicked: VideoPlayer.skipOutro() }
              MiniButton { label: "Clear"; danger: true; tip: "Forget the saved outro range"; onClicked: VideoPlayer.clearSkipRange("outro") }
            }
            RowLayout {
              Layout.fillWidth: true
              spacing: 10
              Text { Layout.fillWidth: true; text: "Remember chosen subtitle / audio language per show"; color: ThemeBridge.text; font.pixelSize: 13; wrapMode: Text.WordWrap }
              RSwitch { checked: VideoPlayer.rememberTracks; onToggled: (v) => VideoPlayer.rememberTracks = v }
            }

            RowLayout {
              Layout.fillWidth: true
              Layout.topMargin: 4
              Text {
                Layout.fillWidth: true
                text: "Diagnostics"
                color: ThemeBridge.text
                font.family: ThemeBridge.fontMedium
                font.pixelSize: 15
                font.weight: Font.DemiBold
              }
            }
            RowLayout {
              Layout.fillWidth: true
              spacing: 10
              Text { Layout.fillWidth: true; text: "Write mpv diagnostic log"; color: ThemeBridge.text; font.pixelSize: 13; wrapMode: Text.WordWrap }
              RSwitch { checked: VideoPlayer.mpvLog; onToggled: (v) => VideoPlayer.mpvLog = v }
            }
            Text {
              visible: VideoPlayer.mpvLog
              Layout.fillWidth: true
              text: "Log file: " + VideoPlayer.logPath
              color: ThemeBridge.textDim
              font.pixelSize: 12
              wrapMode: Text.WrapAnywhere
            }

            RowLayout {
              Layout.fillWidth: true
              Layout.topMargin: 4
              Text {
                Layout.fillWidth: true
                text: "A-B loop"
                color: ThemeBridge.text
                font.family: ThemeBridge.fontMedium
                font.pixelSize: 15
                font.weight: Font.DemiBold
              }
              MiniButton { visible: VideoPlayer.abLoopActive || VideoPlayer.loopA >= 0; label: "Clear"; onClicked: VideoPlayer.clearLoopAB() }
            }
            Text {
              Layout.fillWidth: true
              text: root.loopStatus()
              color: ThemeBridge.textDim
              font.pixelSize: 12
              wrapMode: Text.WordWrap
            }
            RowLayout {
              Layout.fillWidth: true
              spacing: 6
              MiniButton { label: "Set A at current"; onClicked: VideoPlayer.setLoopA() }
              MiniButton { label: "Set B at current"; onClicked: VideoPlayer.setLoopB() }
            }

            RowLayout {
              Layout.fillWidth: true
              Layout.topMargin: 4
              spacing: 10
              RButton { text: "Save screenshot"; icon: "camera"; small: true; onClicked: VideoPlayer.takeScreenshot() }
              Text {
                Layout.fillWidth: true
                text: "Saved to Pictures/Rancha"
                color: ThemeBridge.textDim
                font.pixelSize: 12
                wrapMode: Text.WordWrap
              }
            }
            Item { Layout.preferredHeight: 6 }
          }
        }
      }

        // Fades the last lines under the panel edge while more content is below; hidden at the bottom.
        Rectangle {
          id: panelScrollFade
          anchors.left: parent.left
          anchors.right: parent.right
          anchors.rightMargin: 20
          anchors.bottom: parent.bottom
          height: 30
          enabled: false
          visible: opacity > 0.01
          opacity: {
            const f = panelScroll.contentItem
            if (!f || f.contentHeight <= f.height + 1) return 0
            return f.contentY < f.contentHeight - f.height - 2 ? 1 : 0
          }
          Behavior on opacity { NumberAnimation { duration: ThemeBridge.fastMs } }
          gradient: Gradient {
            GradientStop { position: 0.0; color: Qt.rgba(ThemeBridge.surface.r, ThemeBridge.surface.g, ThemeBridge.surface.b, 0.0) }
            GradientStop { position: 1.0; color: ThemeBridge.surface }
          }
        }
      }
    }
  }

  Timer {
    id: panelCloseTimer
    interval: ThemeBridge.fastMs > 0 ? 220 : 0
    onTriggered: if (root.panel === "") root.shownPanel = ""
  }

  // ---- resume banner and toasts ------------------------------------------------------------------------------

  Rectangle {
    id: resumeBanner
    z: 11
    anchors.horizontalCenter: parent.horizontalCenter
    anchors.bottom: bottomBar.top
    anchors.bottomMargin: 14
    visible: root.resumeBannerVisible
    width: resumeRow.implicitWidth + 28
    height: 40
    radius: 20
    color: "#f014141a"
    border.width: 1
    border.color: Qt.rgba(1, 1, 1, 0.14)
    RowLayout {
      id: resumeRow
      anchors.centerIn: parent
      spacing: 10
      Icon { name: "clock"; size: 15; color: ThemeBridge.tint }
      Text { text: "Resumed at " + VideoPlayer.formatTime(root.resumedAt); color: "white"; font.pixelSize: 12; font.family: ThemeBridge.fontMedium }
      OverlayButton { label: "Start over"; onClicked: { VideoPlayer.restart(); root.resumeBannerVisible = false; } }
    }
  }
  Timer {
    id: resumeTimer
    interval: 6000
    onTriggered: root.resumeBannerVisible = false
  }

  Rectangle {
    id: toast
    z: 30
    anchors.horizontalCenter: parent.horizontalCenter
    anchors.bottom: parent.bottom
    anchors.bottomMargin: 150
    visible: root.toastVisible
    width: Math.min(toastLabel.implicitWidth + 32, root.width - 48)
    height: toastLabel.implicitHeight + 18
    radius: ThemeBridge.radius
    color: "#f018181f"
    border.width: 1
    border.color: Qt.rgba(1, 1, 1, 0.15)
    Text {
      id: toastLabel
      anchors.centerIn: parent
      width: parent.width - 32
      text: root.toastText
      color: "white"
      font.pixelSize: 12
      wrapMode: Text.WordWrap
      horizontalAlignment: Text.AlignHCenter
    }
    MouseArea { anchors.fill: parent; onClicked: root.toastVisible = false }
  }
  Timer {
    id: toastTimer
    onTriggered: root.toastVisible = false
  }

  Timer {
    id: hideTimer
    interval: 2800
    onTriggered: if (root.canAutoHide()) root.chromeVisible = false;
  }

  // ---- error overlay -----------------------------------------------------------------------------------------

  Item {
    id: errorOverlay
    anchors.fill: parent
    z: 18
    visible: VideoPlayer.error !== ""
    Rectangle { anchors.fill: parent; color: Qt.rgba(0, 0, 0, 0.55) }
    MouseArea { anchors.fill: parent; hoverEnabled: true; acceptedButtons: Qt.AllButtons; onWheel: (w) => { w.accepted = true; } }
    Rectangle {
      anchors.centerIn: parent
      width: Math.min(480, root.width - 48)
      height: errorColumn.implicitHeight + 44
      radius: 18
      color: "#f214141a"
      border.width: 1
      border.color: Qt.rgba(1, 1, 1, 0.12)
      ColumnLayout {
        id: errorColumn
        anchors.fill: parent
        anchors.margins: 22
        spacing: 12
        RowLayout {
          Layout.fillWidth: true
          spacing: 10
          Rectangle {
            width: 36
            height: 36
            radius: 18
            color: Qt.rgba(1, 0.35, 0.35, 0.16)
            Icon { anchors.centerIn: parent; name: "info"; size: 20; color: "#ff7b7b" }
          }
          Text {
            Layout.fillWidth: true
            text: "Could not play this video"
            color: "white"
            font.family: ThemeBridge.fontBold
            font.weight: Font.DemiBold
            font.pixelSize: 17
          }
        }
        Text {
          Layout.fillWidth: true
          text: VideoPlayer.error
          color: Qt.rgba(1, 1, 1, 0.72)
          font.pixelSize: 13
          wrapMode: Text.WordWrap
        }
        RowLayout {
          Layout.topMargin: 4
          spacing: 10
          OverlayButton {
            visible: VideoPlayer.playlistCount > 0 && VideoPlayer.currentIndex >= 0
            label: "Try again"
            iconName: "refresh"
            primary: true
            onClicked: VideoPlayer.playAt(VideoPlayer.currentIndex)
          }
          OverlayButton {
            visible: VideoPlayer.canNext()
            label: "Next video"
            iconName: "next"
            onClicked: VideoPlayer.next()
          }
          OverlayButton {
            label: "Open another file…"
            iconName: "folder"
            onClicked: { openDialog.addMode = false; openDialog.open(); }
          }
          OverlayButton { label: "Close"; iconName: "close"; onClicked: root.closePlayer() }
        }
      }
    }
  }

  // ---- drag and drop -----------------------------------------------------------------------------------------

  DropArea {
    id: videoDrop
    anchors.fill: parent
    z: 50
    keys: ["text/uri-list"]
    onEntered: (drag) => {
      if (!drag.hasUrls) { drag.accepted = false; return; }
      root.dropActive = true;
      drag.accepted = true;
      root.showChrome();
    }
    onExited: root.dropActive = false
    onDropped: (drop) => {
      root.dropActive = false;
      if (!drop.hasUrls) return;
      drop.acceptProposedAction();
      const videos = [];
      const subtitles = [];
      for (let i = 0; i < drop.urls.length; ++i) {
        const path = LibraryModel.localPath(drop.urls[i]);
        if (path === "") continue;
        if (root.isSubtitlePath(path)) subtitles.push(path);
        else videos.push(path);
      }
      for (let i = 0; i < subtitles.length; ++i) VideoPlayer.addSubtitleFile(subtitles[i]);
      if (videos.length > 0) {
        if (VideoPlayer.loaded || VideoPlayer.loading) VideoPlayer.addToPlaylist(videos);
        else {
          if (!VideoPlayer.openList(videos, 0) && videos.length === 1) VideoPlayer.openFolder(videos[0]);
        }
      }
      root.scheduleHide();
    }
  }
  Rectangle {
    id: dropOverlay
    anchors.fill: parent
    z: 40
    visible: root.dropActive
    color: Qt.rgba(0, 0, 0, 0.55)
    Rectangle {
      anchors.fill: parent
      anchors.margins: 24
      radius: 20
      color: "transparent"
      border.width: 2
      border.color: ThemeBridge.tint
      ColumnLayout {
        anchors.centerIn: parent
        spacing: 12
        Icon { Layout.alignment: Qt.AlignHCenter; name: "film"; size: 54; color: ThemeBridge.tint }
        Text {
          Layout.alignment: Qt.AlignHCenter
          text: "Drop videos to play"
          color: "white"
          font.family: ThemeBridge.fontBold
          font.weight: Font.Bold
          font.pixelSize: 22
        }
        Text {
          Layout.alignment: Qt.AlignHCenter
          text: "While a video is open they are added to the playlist. Subtitle files are loaded onto the current video."
          color: Qt.rgba(1, 1, 1, 0.65)
          font.pixelSize: 13
        }
      }
    }
  }

  // ---- subtitle search popup (SubDL) -------------------------------------------------------------------------
  Popup {
    id: subtitleSearchPopup
    onAboutToShow: SoundBridge.play("open")
    onAboutToHide: SoundBridge.play("close")
    modal: true
    focus: true
    dim: true
    padding: 20
    closePolicy: Popup.CloseOnEscape
    anchors.centerIn: Overlay.overlay
    width: Math.min(820, (Overlay.overlay ? Overlay.overlay.width : 940) - 48)
    height: Math.min(720, (Overlay.overlay ? Overlay.overlay.height : 760) - 48)
    property string activeTab: "download"
    property string filterText: subPopupFilter.text
    property string cachedFilterText: subCachedSearch.text
    property var filteredCached: {
      const all = SubtitleBridge.cachedResults || [];
      const query = cachedFilterText.trim().toLowerCase();
      const words = query === "" ? [] : query.split(/\s+/);
      const out = [];
      for (let i = 0; i < all.length; ++i) {
        const r = all[i];
        if (words.length > 0) {
          const hay = [r.name, r.video, r.language, r.langLabel,
                       r.source === "downloaded" ? "downloaded" : "cached earlier"]
                        .filter(function(x) { return x !== undefined && x !== null; })
                        .join(" ").toLowerCase();
          let matched = true;
          for (let w = 0; w < words.length; ++w)
            if (hay.indexOf(words[w]) < 0) { matched = false; break; }
          if (!matched) continue;
        }
        out.push({ row: r, originalIndex: i });
      }
      return out;
    }
    property var filteredResults: {
      const all = SubtitleBridge.results || [];
      const query = filterText.trim().toLowerCase();
      const words = query === "" ? [] : query.split(/\s+/);
      function pad2(n) { return (n < 10 ? "0" : "") + n; }
      const out = [];
      for (let i = 0; i < all.length; ++i) {
        const r = all[i];
        if (words.length > 0) {
          const tags = [];
          if (r.season > 0) tags.push("s" + r.season, "s" + pad2(r.season), "season " + r.season);
          if (r.episode > 0) tags.push("e" + r.episode, "ep" + r.episode, "e" + pad2(r.episode), "ep" + pad2(r.episode), "episode " + r.episode);
          if (r.season > 0 && r.episode > 0) tags.push("s" + r.season + "e" + r.episode, "s" + pad2(r.season) + "e" + pad2(r.episode));
          const hay = [r.title, r.year ? String(r.year) : "", r.release, r.language, r.langLabel, r.format, r.entryName]
                        .concat(tags).filter(function(x) { return x !== undefined && x !== null && String(x) !== ""; })
                        .join(" ").toLowerCase();
          let matched = true;
          for (let w = 0; w < words.length; ++w)
            if (hay.indexOf(words[w]) < 0) { matched = false; break; }
          if (!matched) continue;
        }
        out.push({ row: r, originalIndex: i });
      }
      return out;
    }
    function runSearch() {
      if (subPopupSearch.text.trim() === "" || SubtitleBridge.searching) return;
      subPopupFilter.text = "";
      SubtitleBridge.search(subPopupSearch.text, VideoPlayer.subSearchLang);
    }
    onOpened: {
      SubtitleBridge.refreshLocal();
      // Keep the chosen tab, filters and search text so reopening the popup continues where it was.
      if (subPopupSearch.text.trim() === "") subPopupSearch.text = SubtitleBridge.suggestedQuery();
      if (subtitleSearchPopup.activeTab === "cached") subCachedSearch.forceActiveFocus();
      else subPopupSearch.forceActiveFocus();
    }
    Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.45) }
    background: Rectangle { radius: ThemeBridge.radius; color: ThemeBridge.surface; border.width: 1; border.color: ThemeBridge.border; SurfaceGloss {} }
    contentItem: ColumnLayout {
      spacing: 12
      RowLayout {
        Layout.fillWidth: true
        spacing: 10
        Icon { name: "subtitles"; size: 18; color: ThemeBridge.tint }
        Text {
          Layout.fillWidth: true
          text: "Search subtitles"
          color: ThemeBridge.text
          font.family: ThemeBridge.fontBold
          font.pixelSize: 18
          font.weight: Font.Bold
        }
        Text {
          text: "SubDL"
          color: ThemeBridge.textDim
          font.pixelSize: 12
        }
        RButton { text: "Close"; small: true; onClicked: subtitleSearchPopup.close() }
      }
      Rectangle { Layout.fillWidth: true; height: 1; color: ThemeBridge.border }
      RowLayout {
        Layout.fillWidth: true
        spacing: 8
        MiniButton {
          label: "Cached (" + SubtitleBridge.cachedResults.length + ")"
          boxHeight: 36
          fontSize: 13
          hPadding: 16
          selected: subtitleSearchPopup.activeTab === "cached"
          onClicked: {
            subtitleSearchPopup.activeTab = "cached";
            subCachedSearch.forceActiveFocus();
          }
        }
        MiniButton {
          label: "New download"
          boxHeight: 36
          fontSize: 13
          hPadding: 16
          selected: subtitleSearchPopup.activeTab === "download"
          onClicked: {
            subtitleSearchPopup.activeTab = "download";
            subPopupSearch.forceActiveFocus();
          }
        }
        Item { Layout.fillWidth: true }
        RButton {
          visible: subtitleSearchPopup.activeTab === "cached"
          text: "Refresh"
          small: true
          onClicked: SubtitleBridge.refreshLocal()
        }
      }

      // ---- cached tab: every subtitle downloaded/cached in the data folder, searchable and removable --------
      ColumnLayout {
        visible: subtitleSearchPopup.activeTab === "cached"
        Layout.fillWidth: true
        Layout.fillHeight: true
        spacing: 10
        RTextField {
          id: subCachedSearch
          Layout.fillWidth: true
          placeholderText: "Search cached subtitles (name, video, episode, language…)"
        }
        Text {
          Layout.fillWidth: true
          text: "Downloaded subtitles are grouped by video. Older cache files appear here too; delete what you no longer need."
          color: ThemeBridge.textDim
          font.pixelSize: 12
          wrapMode: Text.WordWrap
        }
        Text {
          visible: SubtitleBridge.cachedResults.length === 0
          Layout.fillWidth: true
          text: "No cached subtitles yet. Use New download to search online."
          color: ThemeBridge.textDim
          font.pixelSize: 13
          wrapMode: Text.WordWrap
        }
        Text {
          visible: SubtitleBridge.cachedResults.length > 0 && subtitleSearchPopup.filteredCached.length === 0
          Layout.fillWidth: true
          text: "No cached subtitles match your search."
          color: ThemeBridge.textDim
          font.pixelSize: 13
        }
        RScrollView {
          id: subCachedScroll
          visible: SubtitleBridge.cachedResults.length > 0
          Layout.fillWidth: true
          Layout.fillHeight: true
          clip: true
          ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
          ColumnLayout {
            width: Math.max(0, subCachedScroll.availableWidth)
            spacing: 8
            Repeater {
              model: subtitleSearchPopup.filteredCached
              delegate: Rectangle {
                id: cachedSubCard
                required property var modelData
                readonly property var row: modelData.row
                Layout.fillWidth: true
                implicitHeight: cachedSubRow.implicitHeight + 20
                radius: ThemeBridge.radiusSmall
                color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.045)
                border.width: 1
                border.color: ThemeBridge.border
                RowLayout {
                  id: cachedSubRow
                  anchors.left: parent.left
                  anchors.right: parent.right
                  anchors.verticalCenter: parent.verticalCenter
                  anchors.leftMargin: 12
                  anchors.rightMargin: 10
                  spacing: 10
                  Icon { name: "subtitles"; size: 16; color: ThemeBridge.textDim }
                  ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Text {
                      Layout.fillWidth: true
                      text: cachedSubCard.row.name
                      color: ThemeBridge.text
                      font.pixelSize: 13
                      elide: Text.ElideMiddle
                    }
                    Text {
                      Layout.fillWidth: true
                      text: String(cachedSubCard.row.language || "Unknown") + " · " +
                            (cachedSubCard.row.source === "downloaded"
                             ? ("Downloaded" + (cachedSubCard.row.video ? " · " + cachedSubCard.row.video : ""))
                             : "Earlier cache")
                      color: ThemeBridge.textDim
                      font.pixelSize: 11
                      elide: Text.ElideRight
                    }
                  }
                  RButton { text: "Main"; small: true; tip: "Load as the main subtitle"; onClicked: SubtitleBridge.loadCached(cachedSubCard.modelData.originalIndex, false) }
                  RButton { text: "Second"; small: true; tip: "Load as the second subtitle"; onClicked: SubtitleBridge.loadCached(cachedSubCard.modelData.originalIndex, true) }
                  MiniButton {
                    label: "×"
                    danger: true
                    boxHeight: 30
                    hPadding: 10
                    tip: "Delete this subtitle from the cache"
                    onClicked: SubtitleBridge.removeCached(cachedSubCard.modelData.originalIndex)
                  }
                }
              }
            }
          }
        }
      }

      // ---- new download tab: SubDL online search -----------------------------------------------------------
      ColumnLayout {
        visible: subtitleSearchPopup.activeTab === "download"
        Layout.fillWidth: true
        Layout.fillHeight: true
        spacing: 10
        RowLayout {
          Layout.fillWidth: true
          spacing: 8
          RTextField {
            id: subPopupSearch
            Layout.fillWidth: true
            placeholderText: "Film or show name (e.g. Show S01E01 or Show S1 Ep01)"
            onAccepted: subtitleSearchPopup.runSearch()
          }
          RButton {
            text: SubtitleBridge.searching ? "Searching…" : "Search"
            icon: "search"
            primary: true
            enabled: !SubtitleBridge.searching && subPopupSearch.text.trim() !== ""
            onClicked: subtitleSearchPopup.runSearch()
          }
        }
        Text {
          text: "Language"
          color: ThemeBridge.textDim
          font.pixelSize: 12
        }
        Flow {
          Layout.fillWidth: true
          spacing: 6
          Repeater {
            model: [
              { label: "English", value: "en" }, { label: "فارسی", value: "fa" },
              { label: "English + فارسی", value: "en,fa" }, { label: "العربية", value: "ar" },
              { label: "Türkçe", value: "tr" }, { label: "Français", value: "fr" },
              { label: "Español", value: "es" }, { label: "Deutsch", value: "de" },
              { label: "Русский", value: "ru" }, { label: "日本語", value: "ja" },
              { label: "한국어", value: "ko" }, { label: "中文", value: "zh" }
            ]
            delegate: Chip {
              required property var modelData
              label: modelData.label
              selected: VideoPlayer.subSearchLang === modelData.value
              onClicked: VideoPlayer.subSearchLang = modelData.value
            }
          }
        }
        RTextField {
          id: subPopupFilter
          Layout.fillWidth: true
          enabled: SubtitleBridge.results.length > 0
          placeholderText: "Filter results (episode, language, release…)"
        }
        Text {
          visible: SettingsBridge.subdlApiKey.trim() === ""
          Layout.fillWidth: true
          text: "Online search is not configured yet: add your SubDL API key in Settings > Video player. Cached and local subtitle files still work."
          color: ThemeBridge.textDim
          font.pixelSize: 12
          wrapMode: Text.WordWrap
        }
        Text {
          visible: SubtitleBridge.error !== ""
          Layout.fillWidth: true
          text: SubtitleBridge.error
          color: SubtitleBridge.status === "error" ? "#ff8a8a" : ThemeBridge.textDim
          font.pixelSize: 12
          wrapMode: Text.WordWrap
        }
        Text {
          visible: SubtitleBridge.downloadError !== ""
          Layout.fillWidth: true
          text: SubtitleBridge.downloadError
          color: "#ff8a8a"
          font.pixelSize: 12
          wrapMode: Text.WordWrap
        }
        RowLayout {
          Layout.fillWidth: true
          visible: SubtitleBridge.results.length > 0
          spacing: 8
          Text {
            Layout.fillWidth: true
            text: "Results: " + subtitleSearchPopup.filteredResults.length + " of " + SubtitleBridge.results.length
            color: ThemeBridge.textDim
            font.pixelSize: 12
          }
          Text {
            visible: SubtitleBridge.searching
            text: "Searching…"
            color: ThemeBridge.textDim
            font.pixelSize: 12
          }
        }
        RScrollView {
          id: subResultsScroll
          Layout.fillWidth: true
          Layout.fillHeight: true
          clip: true
          ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
          ColumnLayout {
            width: Math.max(0, subResultsScroll.availableWidth)
            spacing: 8
            Text {
              visible: SubtitleBridge.results.length > 0 && subtitleSearchPopup.filteredResults.length === 0
              Layout.fillWidth: true
              text: "No results match the filter."
              color: ThemeBridge.textDim
              font.pixelSize: 12
            }
            Repeater {
              model: subtitleSearchPopup.filteredResults
              delegate: Rectangle {
                id: subPopupResult
                required property var modelData
                readonly property var row: modelData.row
                Layout.fillWidth: true
                implicitHeight: subPopupResultColumn.implicitHeight + 24
                radius: ThemeBridge.radiusSmall
                color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.045)
                border.width: 1
                border.color: ThemeBridge.border
                ColumnLayout {
                  id: subPopupResultColumn
                  anchors.left: parent.left
                  anchors.right: parent.right
                  anchors.verticalCenter: parent.verticalCenter
                  anchors.leftMargin: 12
                  anchors.rightMargin: 12
                  spacing: 7
                  Text {
                    Layout.fillWidth: true
                    text: (subPopupResult.row.title ? subPopupResult.row.title + (subPopupResult.row.year ? " (" + subPopupResult.row.year + ")" : "") + " · " : "") + String(subPopupResult.row.release || "")
                    color: ThemeBridge.text
                    font.pixelSize: 13
                    font.weight: Font.Medium
                    elide: Text.ElideRight
                  }
                  RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    Rectangle {
                      implicitWidth: langBadge.implicitWidth + 14
                      implicitHeight: 22
                      radius: ThemeBridge.radiusSmall
                      color: Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.18)
                      Text {
                        id: langBadge
                        anchors.centerIn: parent
                        text: String(subPopupResult.row.langLabel || subPopupResult.row.language || "?")
                        color: ThemeBridge.tint
                        font.pixelSize: 11
                        font.weight: Font.Medium
                      }
                    }
                    Text {
                      Layout.fillWidth: true
                      text: [
                        subPopupResult.row.season > 0 ? "S" + (subPopupResult.row.season < 10 ? "0" : "") + subPopupResult.row.season : "",
                        subPopupResult.row.episode > 0 ? "E" + (subPopupResult.row.episode < 10 ? "0" : "") + subPopupResult.row.episode : "",
                        String(subPopupResult.row.format || ""),
                        (subPopupResult.row.downloads || 0) > 0 ? subPopupResult.row.downloads + " downloads" : "",
                        subPopupResult.row.hearingImpaired ? "HI" : ""
                      ].filter(function(x) { return x !== ""; }).join(" · ")
                      color: ThemeBridge.textDim
                      font.pixelSize: 11
                      elide: Text.ElideRight
                    }
                    RButton {
                      text: (SubtitleBridge.downloadStatus === "downloading" && SubtitleBridge.downloadingIndex === subPopupResult.modelData.originalIndex && !SubtitleBridge.downloadingSecondary) ? "…" : "Main"
                      small: true
                      enabled: SubtitleBridge.downloadingIndex !== subPopupResult.modelData.originalIndex
                      tip: "Download and use as the main subtitle"
                      onClicked: SubtitleBridge.download(subPopupResult.modelData.originalIndex, false)
                    }
                    RButton {
                      text: (SubtitleBridge.downloadStatus === "downloading" && SubtitleBridge.downloadingIndex === subPopupResult.modelData.originalIndex && SubtitleBridge.downloadingSecondary) ? "…" : "Second"
                      small: true
                      enabled: SubtitleBridge.downloadingIndex !== subPopupResult.modelData.originalIndex
                      tip: "Download and use as the second subtitle (dual subtitles)"
                      onClicked: SubtitleBridge.download(subPopupResult.modelData.originalIndex, true)
                    }
                  }
                }
              }
            }
          }
        }
      }
    }
  }

  // ---- file dialogs ------------------------------------------------------------------------------------------

  FileDialog {
    id: openDialog
    property bool addMode: false
    title: addMode ? "Add videos to the playlist" : "Open videos"
    fileMode: FileDialog.OpenFiles
    nameFilters: LibraryModel.fileFilters("video", false)
    onAccepted: {
      const files = [];
      for (let i = 0; i < selectedFiles.length; ++i) files.push(LibraryModel.localPath(selectedFiles[i]));
      if (files.length === 0) return;
      if (openDialog.addMode && (VideoPlayer.loaded || VideoPlayer.loading)) VideoPlayer.addToPlaylist(files);
      else VideoPlayer.openList(files, 0);
    }
  }
  FolderDialog {
    id: folderDialog
    title: "Open a video folder"
    onAccepted: VideoPlayer.openFolder(selectedFolder)
  }
  FileDialog {
    id: subtitleDialog
    title: "Load a subtitle file"
    fileMode: FileDialog.OpenFile
    nameFilters: ["Subtitle files (*.srt *.ass *.ssa *.sub *.idx *.sup *.vtt *.smi *.sbv *.srv3 *.scc *.mks *.pgs *.lrc *.txt)", "All files (*)"]
    onAccepted: if (selectedFile) VideoPlayer.addSubtitleFile(LibraryModel.localPath(selectedFile))
  }

  // ---- keyboard shortcuts help overlay ------------------------------------------------------------------------

  Rectangle {
    id: helpOverlay
    anchors.fill: parent
    z: 26
    visible: root.helpVisible
    color: Qt.rgba(0, 0, 0, 0.62)
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onClicked: root.helpVisible = false; onWheel: (w) => { w.accepted = true; } }
    Rectangle {
      anchors.centerIn: parent
      width: Math.min(620, root.width - 48)
      height: Math.min(root.height - 64, 600)
      radius: ThemeBridge.radius
      color: "#f216161d"
      border.width: 1
      border.color: Qt.rgba(1, 1, 1, 0.16)
      MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onWheel: (w) => { w.accepted = true; } }
      ColumnLayout {
        anchors.fill: parent
        anchors.margins: 20
        spacing: 12
        RowLayout {
          Layout.fillWidth: true
          spacing: 10
          Icon { name: "info"; size: 18; color: ThemeBridge.tint }
          Text {
            Layout.fillWidth: true
            text: "Keyboard shortcuts"
            color: "white"
            font.family: ThemeBridge.fontBold
            font.weight: Font.DemiBold
            font.pixelSize: 18
          }
          OverlayButton { label: "Close"; iconName: "close"; onClicked: root.helpVisible = false }
        }
        Rectangle { Layout.fillWidth: true; height: 1; color: Qt.rgba(1, 1, 1, 0.12) }
        RScrollView {
          id: helpScroll
          Layout.fillWidth: true
          Layout.fillHeight: true
          clip: true
          ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
          ColumnLayout {
            width: Math.max(0, helpScroll.availableWidth)
            spacing: 6
            Repeater {
              model: [
                ["Space / K", "Play / pause"], ["← / →", "Seek back / forward 10 seconds"],
                ["Shift + ← / →", "Seek back / forward 30 seconds"], ["↑ / ↓", "Volume up / down"],
                ["M", "Mute"], ["F / F11 / Alt + Enter", "Full screen"],
                ["N / Page Down", "Next video"], ["P / Page Up", "Previous video / restart"],
                ["S", "Save a screenshot"], ["C", "Subtitles on / off"],
                ["V", "Next subtitle track"], ["[ / ]", "Set A / B loop point"],
                ["Backspace / \\", "Clear the A-B loop"], [", / .", "Step one frame back / forward"],
                ["0 – 9", "Jump to 0% – 90% of the video"], ["Ctrl + O", "Open videos"],
                ["Mouse wheel", "Volume (Shift: seek 10 seconds, Ctrl: zoom)"],
                ["Double click", "Full screen"], ["Right click / move", "Show the controls"],
                ["? / F1", "This list"], ["Esc", "Close panel / leave full screen / back"]
              ]
              delegate: RowLayout {
                required property var modelData
                Layout.fillWidth: true
                spacing: 12
                Text {
                  Layout.preferredWidth: 150
                  text: modelData[0]
                  color: ThemeBridge.tint
                  font.family: ThemeBridge.fontMedium
                  font.pixelSize: 13
                }
                Text {
                  Layout.fillWidth: true
                  text: modelData[1]
                  color: Qt.rgba(1, 1, 1, 0.82)
                  font.pixelSize: 13
                  wrapMode: Text.WordWrap
                }
              }
            }
          }
        }
      }
    }
  }

  // ---- shortcuts ---------------------------------------------------------------------------------------------

  Shortcut { sequence: "Esc"; enabled: root.escActive; onActivated: root.handleEscape() }
  Shortcut { sequence: "Space"; enabled: root.transportKeys; onActivated: { if (VideoPlayer.ended) VideoPlayer.restart(); else VideoPlayer.togglePause(); root.scheduleHide(); } }
  Shortcut { sequence: "K"; enabled: root.transportKeys; onActivated: { if (VideoPlayer.ended) VideoPlayer.restart(); else VideoPlayer.togglePause(); root.scheduleHide(); } }
  Shortcut { sequence: "Left"; enabled: root.transportKeys; onActivated: VideoPlayer.seekBy(-10) }
  Shortcut { sequence: "Right"; enabled: root.transportKeys; onActivated: VideoPlayer.seekBy(10) }
  Shortcut { sequence: "Shift+Left"; enabled: root.transportKeys; onActivated: VideoPlayer.seekBy(-30) }
  Shortcut { sequence: "Shift+Right"; enabled: root.transportKeys; onActivated: VideoPlayer.seekBy(30) }
  Shortcut { sequence: "Up"; enabled: root.transportKeys; onActivated: root.adjustVolume(5) }
  Shortcut { sequence: "Down"; enabled: root.transportKeys; onActivated: root.adjustVolume(-5) }
  Shortcut { sequence: "M"; enabled: root.transportKeys; onActivated: VideoPlayer.muted = !VideoPlayer.muted }
  Shortcut { sequence: "F"; enabled: root.transportKeys; onActivated: root.toggleFullscreen() }
  Shortcut { sequence: "F11"; enabled: root.transportKeys; onActivated: root.toggleFullscreen() }
  Shortcut { sequence: "Alt+Return"; enabled: root.transportKeys; onActivated: root.toggleFullscreen() }
  Shortcut { sequence: "N"; enabled: root.transportKeys; onActivated: VideoPlayer.next() }
  Shortcut { sequence: "PgDown"; enabled: root.transportKeys; onActivated: VideoPlayer.next() }
  Shortcut { sequence: "P"; enabled: root.transportKeys; onActivated: VideoPlayer.previous() }
  Shortcut { sequence: "PgUp"; enabled: root.transportKeys; onActivated: VideoPlayer.previous() }
  Shortcut { sequence: "S"; enabled: root.transportKeys; onActivated: VideoPlayer.takeScreenshot() }
  Shortcut { sequence: "C"; enabled: root.transportKeys; onActivated: VideoPlayer.toggleSubtitles() }
  Shortcut { sequence: "V"; enabled: root.transportKeys; onActivated: VideoPlayer.cycleSubtitleTrack() }
  Shortcut { sequence: "["; enabled: root.transportKeys; onActivated: VideoPlayer.setLoopA() }
  Shortcut { sequence: "]"; enabled: root.transportKeys; onActivated: VideoPlayer.setLoopB() }
  Shortcut { sequence: "\\"; enabled: root.transportKeys; onActivated: VideoPlayer.clearLoopAB() }
  Shortcut { sequence: "Backspace"; enabled: root.transportKeys; onActivated: VideoPlayer.clearLoopAB() }
  Shortcut { sequence: ","; enabled: root.transportKeys; onActivated: VideoPlayer.frameBackStep() }
  Shortcut { sequence: "."; enabled: root.transportKeys; onActivated: VideoPlayer.frameStep() }
  Shortcut { sequence: "Ctrl+O"; enabled: root.transportKeys; onActivated: { openDialog.addMode = false; openDialog.open(); } }
  Shortcut { sequence: "0"; enabled: root.transportKeys; onActivated: root.seekPercent(0.0) }
  Shortcut { sequence: "1"; enabled: root.transportKeys; onActivated: root.seekPercent(0.1) }
  Shortcut { sequence: "2"; enabled: root.transportKeys; onActivated: root.seekPercent(0.2) }
  Shortcut { sequence: "3"; enabled: root.transportKeys; onActivated: root.seekPercent(0.3) }
  Shortcut { sequence: "4"; enabled: root.transportKeys; onActivated: root.seekPercent(0.4) }
  Shortcut { sequence: "5"; enabled: root.transportKeys; onActivated: root.seekPercent(0.5) }
  Shortcut { sequence: "6"; enabled: root.transportKeys; onActivated: root.seekPercent(0.6) }
  Shortcut { sequence: "7"; enabled: root.transportKeys; onActivated: root.seekPercent(0.7) }
  Shortcut { sequence: "8"; enabled: root.transportKeys; onActivated: root.seekPercent(0.8) }
  Shortcut { sequence: "9"; enabled: root.transportKeys; onActivated: root.seekPercent(0.9) }
  Shortcut { sequence: "?"; enabled: root.transportKeys; onActivated: root.helpVisible = !root.helpVisible }
  Shortcut { sequence: "F1"; enabled: root.transportKeys; onActivated: root.helpVisible = !root.helpVisible }

  // ---- player state ------------------------------------------------------------------------------------------

  Connections {
    target: VideoPlayer
    function onActiveChanged() {
      if (VideoPlayer.active) {
        root.panel = "";
        root.chromeVisible = true;
        root.toastVisible = false;
        root.resumeBannerVisible = false;
        root.resumedAt = 0;
        root.helpVisible = false;
        root.playlistDragIndex = -1;
        root.playlistDropIndex = -1;
        root.forceActiveFocus();
        root.scheduleHide();
      } else {
        clickTimer.stop();
        openDialog.close();
        folderDialog.close();
        subtitleDialog.close();
        subtitleSearchPopup.close();
        root.helpVisible = false;
        root.panel = "";
        root.chromeVisible = true;
        root.dropActive = false;
        root.resumeBannerVisible = false;
        root.resumedAt = 0;
        root.playlistDragIndex = -1;
        root.playlistDropIndex = -1;
        root.restoreFromMini();
        hideTimer.stop();
        if (root.isFullScreen) root.exitFullscreen();
      }
    }
    function onStateChanged() {
      if (VideoPlayer.active) root.scheduleHide();
    }
    function onNotice(message) { root.showToast(message, 2800); }
    function onScreenshotSaved(path) { root.showToast("Screenshot saved: " + path, 4000); }
    function onScreenshotFailed(message) { root.showToast(message, 4000); }
    function onResumed(seconds) {
      root.resumedAt = seconds;
      root.resumeBannerVisible = true;
      resumeTimer.restart();
    }
    function onCurrentChanged() {
      root.resumeBannerVisible = false;
      root.resumedAt = 0;
      root.previewPath = "";
      seekBar.previewBucket = -1;
      SubtitleBridge.refreshLocal();
      Qt.callLater(root.scrollPlaylistToCurrent);
    }
    function onPreviewReady(seconds, fileUrl) {
      if (!(seekBar.hovered || seekBar.dragging)) return;
      if (Math.round(seconds) !== seekBar.previewBucket) return;
      if (!fileUrl.startsWith("file://")) return;
      root.previewPath = fileUrl;
    }
    function onErrorChanged() { if (VideoPlayer.error !== "") root.chromeVisible = true; }
  }
  onPanelChanged: {
    root.showChrome();
    if (panel !== "") {
      root.shownPanel = panel;
      panelCloseTimer.stop();
      // Every tab starts at its top, so a short tab does not inherit a long tab's scroll position.
      if (panelScroll.contentItem) panelScroll.contentItem.contentY = 0;
    } else {
      panelCloseTimer.restart();
    }
    if (panel === "subtitles") {
      SubtitleBridge.refreshLocal();
      if (subPopupSearch.text === "") subPopupSearch.text = SubtitleBridge.suggestedQuery();
    }
    if (panel === "playlist") Qt.callLater(root.scrollPlaylistToCurrent);
  }
  onSeekDraggingChanged: root.scheduleHide()
  onDropActiveChanged: root.scheduleHide()
  onDialogVisibleChanged: root.scheduleHide()

  Component.onCompleted: {
    if (VideoPlayer.active) {
      root.forceActiveFocus();
      root.scheduleHide();
    }
  }
}
