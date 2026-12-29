import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Rancha

// The Wine / Proton options of a game: in Settings > Linux gaming (what new games start with) and in a game's own
// edit window. Like the switches it only reports the wish (edited, with the whole changed set); the owner keeps and
// saves it and gives it back through `options`. The variable rows live here while they are typed, so a half-written
// row is not thrown away when the rest is saved; call loadRows() when the options of another game are shown.
ColumnLayout {
  id: editor
  property var options: ({})
  property bool umuAllowed: true  // umu is on in Settings > Linux gaming and installed
  signal edited(var next)

  property var rows: []  // [{key, value}] as typed

  Layout.fillWidth: true
  spacing: 2

  function flag(name) { return options !== null && options !== undefined && options[name] === true }
  function flagDefault(name, fallback) {
    return options !== null && options !== undefined && options[name] !== undefined ? options[name] === true : fallback
  }
  function version(name) {
    return options !== null && options !== undefined && options[name] !== undefined ? String(options[name]) : ""
  }
  function versionChoices(list, current) {
    const choices = [{ label: "The build's own", value: "" }]
    const seen = {}
    for (const v of (list || [])) { seen[v] = true; choices.push({ label: v, value: v }) }
    if (current !== "" && !seen[current]) choices.push({ label: current + " (not installed)", value: current })
    return choices
  }
  readonly property var dxvkChoices: versionChoices(GraphicsToolsBridge.versions.dxvk, version("dxvkVersion"))
  readonly property var vkd3dChoices: versionChoices(GraphicsToolsBridge.versions.vkd3d, version("vkd3dVersion"))
  function number(name, fallback) {
    return options !== null && options !== undefined && options[name] !== undefined ? Number(options[name]) : fallback
  }
  function loadRows() {
    const env = options && options.env ? options.env : []
    const copy = []
    for (let i = 0; i < env.length; ++i) copy.push({ key: String(env[i].key), value: String(env[i].value) })
    rows = copy
  }
  function patch(key, value) {
    const next = Object.assign({}, options)
    next[key] = value
    edited(next)
  }
  function validKey(key) { return key.trim() !== "" && GamingBridge.isEnvName(key) }
  function commitRows() {
    patch("env", rows.filter(r => validKey(r.key)).map(r => ({ key: r.key.trim(), value: r.value })))
  }
  function addEnv(key, value) {
    if (rows.some(r => r.key.trim() === key)) return
    if (rows.length >= GamingBridge.maxEnvVars) return
    rows = rows.concat([{ key: key, value: value }])
    commitRows()
  }
  readonly property var envPresets: [
    { key: "DXVK_HUD", value: "1", tip: "DXVK overlay: FPS, frame times and GPU load" },
    { key: "MANGOHUD", value: "1", tip: "Show MangoHud without its wrapper" },
    { key: "DXVK_FRAME_RATE", value: "60", tip: "Limit frames a second through DXVK and VKD3D" },
    { key: "PROTON_USE_WINED3D", value: "1", tip: "Proton: run DirectX through Wine's OpenGL instead of Vulkan" },
    { key: "WINEDEBUG", value: "-all", tip: "Quiet Wine's own error messages" }
  ]
  // One click sets the usual choices together (launch presets, inspired by Irori); everything stays editable below.
  function applyPreset(id) {
    const next = Object.assign({}, options)
    const w = Object.assign({}, wrappers())
    if (id === "default") {
      next.esync = true; next.fsync = true; next.ntsync = false; next.fsr = false; next.fsrStrength = 2
      next.showFps = false; next.vsync = true; next.hdr = false; next.wayland = false; next.wow64 = false
      next.verboseLogs = false; next.nvidiaOffload = false
      w.gamescope = false; w.gamescopeFullscreen = true; w.gamescopeWidth = 0; w.gamescopeHeight = 0
      w.gamescopeGameWidth = 0; w.gamescopeGameHeight = 0; w.gamescopeArgs = ""
      w.mangohud = false; w.gamemode = false; w.fpsLimit = 0; w.limiter = "auto"
    } else if (id === "performance") {
      next.esync = true; next.fsync = true; next.ntsync = true; next.fsr = false; next.showFps = false
      next.vsync = false; next.verboseLogs = false
      w.gamemode = true; w.mangohud = false; w.gamescope = false; w.fpsLimit = 0; w.limiter = "auto"
    } else if (id === "720p") {
      next.fsr = true; next.fsrStrength = 2; next.vsync = false
      w.gamescope = true; w.gamescopeFullscreen = true; w.gamescopeWidth = 1920; w.gamescopeHeight = 1080
      w.gamescopeGameWidth = 1280; w.gamescopeGameHeight = 720; w.gamemode = true
    } else if (id === "1080p") {
      next.fsr = false; w.gamescope = true; w.gamescopeFullscreen = true
      w.gamescopeWidth = 1920; w.gamescopeHeight = 1080; w.gamescopeGameWidth = 0; w.gamescopeGameHeight = 0
    } else if (id === "diagnose") {
      next.verboseLogs = true; next.showFps = false; w.mangohud = true
    }
    next.wrappers = w
    edited(next)
  }
  Component.onCompleted: loadRows()

  // gamescope, MangoHud, GameMode and the frame limit live in options.wrappers.
  property var tools: GamingBridge.wrapperTools  // {gamescope, mangohud, gamemode}: "" = not installed
  function wrappers(): var { return options && options.wrappers ? options.wrappers : ({}) }
  function wflag(name: string): bool {
    const w = wrappers()
    // gamescope full screen is on until it is turned off, like in gaming.json.
    return w[name] === undefined ? name === "gamescopeFullscreen" : w[name] === true
  }
  function wnumber(name: string): int { const w = wrappers(); return w[name] !== undefined ? Number(w[name]) : 0 }
  function wtext(name: string): string { const w = wrappers(); return w[name] !== undefined ? String(w[name]) : "" }
  function wpatch(name: string, value: var) {
    const next = Object.assign({}, wrappers())
    next[name] = value
    patch("wrappers", next)
  }
  function limiterIs(id: string): bool { const now = wtext("limiter"); return (now === "" ? "auto" : now) === id }
  function pickLimiter(id: string) { if (!limiterIs(id)) wpatch("limiter", id) }

  component SizeField: RTextField {
    id: sizeField
    property int value: 0
    signal picked(int value)
    Layout.preferredWidth: 80
    maximumLength: 5
    validator: IntValidator { bottom: 0; top: 16384 }
    text: sizeField.value > 0 ? String(sizeField.value) : ""
    onEditingFinished: {
      const next = sizeField.text === "" ? 0 : Math.min(16384, Math.max(0, parseInt(sizeField.text, 10) || 0))
      if (next !== sizeField.value) sizeField.picked(next)
    }
  }

  component Heading: Text {
    Layout.fillWidth: true
    Layout.topMargin: 12
    Layout.bottomMargin: 2
    color: ThemeBridge.textDim
    font.pixelSize: 11
    font.weight: Font.DemiBold
    font.letterSpacing: 0.8
    font.capitalization: Font.AllUppercase
  }
  component Note: Text {
    Layout.fillWidth: true
    color: ThemeBridge.textDim
    font.pixelSize: 13
    lineHeight: 1.38
    wrapMode: Text.WordWrap
    linkColor: ThemeBridge.tint
    onLinkActivated: (link) => Qt.openUrlExternally(link)
    HoverHandler { cursorShape: parent.hoveredLink !== "" ? Qt.PointingHandCursor : Qt.ArrowCursor }
  }

  Heading { text: "Presets"; Layout.topMargin: 0 }
  Note { text: "One click sets the usual choices together; everything can still be changed below. The game keeps its own copy when it has one, otherwise it follows Settings > Linux gaming." }
  Flow {
    Layout.fillWidth: true
    spacing: 6
    Chip { label: "Default"; tip: "Esync and Fsync on, VSync on, no wrappers"; onClicked: { editor.applyPreset("default"); SoundBridge.play("tap") } }
    Chip { label: "Performance"; tip: "NTsync on, VSync off, GameMode on"; onClicked: { editor.applyPreset("performance"); SoundBridge.play("tap") } }
    Chip { label: "720p upscaled to 1080p"; tip: "gamescope renders at 1280×720 and upscales to 1080p with FSR"; onClicked: { editor.applyPreset("720p"); SoundBridge.play("tap") } }
    Chip { label: "1080p fullscreen"; tip: "gamescope in 1080p full screen"; onClicked: { editor.applyPreset("1080p"); SoundBridge.play("tap") } }
    Chip { label: "Find problems"; tip: "Verbose Wine logs and an FPS / frame time overlay"; onClicked: { editor.applyPreset("diagnose"); SoundBridge.play("tap") } }
  }

  Heading { text: "Speed" }
  ToggleRow {
    name: "Esync"
    note: "Faster syncing between a game's threads. Leave it on unless a game freezes or crashes."
    checked: editor.flag("esync")
    onToggled: (value) => editor.patch("esync", value)
  }
  ToggleRow {
    name: "Fsync"
    note: "A faster way of the same through the Linux kernel, used when the kernel and the version support it."
    checked: editor.flag("fsync")
    onToggled: (value) => editor.patch("fsync", value)
  }
  ToggleRow {
    name: "NTsync"
    note: "The newest way: needs Linux 6.14 or later and a Wine or Proton version that knows it; otherwise it is ignored."
    checked: editor.flag("ntsync")
    onToggled: (value) => editor.patch("ntsync", value)
  }

  Heading { text: "Picture" }
  ToggleRow {
    name: "AMD FSR upscaling"
    note: "A sharper picture when a full-screen game runs below your screen's resolution. Proton and GE versions; plain Wine ignores it."
    checked: editor.flag("fsr")
    onToggled: (value) => editor.patch("fsr", value)
  }
  ColumnLayout {
    visible: editor.flag("fsr")
    Layout.fillWidth: true
    Layout.bottomMargin: 4
    spacing: 2
    RowLayout {
      Layout.fillWidth: true
      Text { Layout.fillWidth: true; text: "Sharpening"; color: ThemeBridge.text; font.pixelSize: 13 }
      Text { text: String(editor.number("fsrStrength", 2)); color: ThemeBridge.tint; font.pixelSize: 13; font.weight: Font.DemiBold }
    }
    RSlider {
      Layout.fillWidth: true
      from: GamingBridge.fsrMin
      to: GamingBridge.fsrMax
      stepSize: 1
      snapMode: Slider.SnapAlways
      value: editor.number("fsrStrength", 2)
      onMoved: if (Math.round(value) !== editor.number("fsrStrength", 2)) editor.patch("fsrStrength", Math.round(value))
    }
    Note { text: "0 is the sharpest, 5 the softest." }
  }
  ToggleRow {
    name: "Show FPS"
    note: "A frame counter in the corner (DXVK, so games that use DirectX 9 to 11)."
    checked: editor.flag("showFps")
    onToggled: (value) => editor.patch("showFps", value)
  }
  ToggleRow {
    name: "VSync"
    note: "Off lets games draw as fast as the PC can (tearing possible). On keeps frames in step with the screen; turn it off for more frames or when a game has its own setting."
    checked: editor.flagDefault("vsync", true)
    onToggled: (value) => editor.patch("vsync", value)
  }
  ToggleRow {
    name: "HDR"
    note: "Needs an HDR screen and a compositor that supports it (gamescope with --hdr-enabled gets it when it runs the game). Proton and GE versions, or DXVK in plain Wine."
    checked: editor.flag("hdr")
    onToggled: (value) => editor.patch("hdr", value)
  }
  ToggleRow {
    name: "NVIDIA Prime render offload"
    note: "For a laptop with Intel/AMD and NVIDIA: makes the game run on the NVIDIA card instead of the built-in one."
    checked: editor.flag("nvidiaOffload")
    onToggled: (value) => editor.patch("nvidiaOffload", value)
  }

  Heading { text: "DirectX layers (DXVK and VKD3D-Proton)" }
  Note { text: "Rancha copies the chosen version into the game's prefix when it starts. Only plain Wine builds use this: Proton always brings and updates its own DXVK and VKD3D-Proton." }
  RowLayout {
    Layout.fillWidth: true
    spacing: 8
    Text { Layout.preferredWidth: 110; text: "DXVK"; color: ThemeBridge.text; font.pixelSize: 13 }
    RComboBox {
      Layout.fillWidth: true
      textRole: "label"
      valueRole: "value"
      model: editor.dxvkChoices
      currentIndex: Math.max(0, editor.dxvkChoices.findIndex(c => c.value === editor.version("dxvkVersion")))
      onActivated: editor.patch("dxvkVersion", currentValue)
    }
  }
  RowLayout {
    Layout.fillWidth: true
    spacing: 8
    Text { Layout.preferredWidth: 110; text: "VKD3D-Proton"; color: ThemeBridge.text; font.pixelSize: 13 }
    RComboBox {
      Layout.fillWidth: true
      textRole: "label"
      valueRole: "value"
      model: editor.vkd3dChoices
      currentIndex: Math.max(0, editor.vkd3dChoices.findIndex(c => c.value === editor.version("vkd3dVersion")))
      onActivated: editor.patch("vkd3dVersion", currentValue)
    }
  }
  Note { text: "Versions are downloaded in Settings > Linux gaming > Graphics. DXVK is for DirectX 8–11; VKD3D-Proton is for DirectX 12." }

  Heading { text: "Wine features" }
  ToggleRow {
    name: "Wine Wayland driver"
    note: "Proton and GE builds: uses the Wayland driver when the desktop runs Wayland (better scaling and input in some games). Plain Wine ignores it."
    checked: editor.flag("wayland")
    onToggled: (value) => editor.patch("wayland", value)
  }
  ToggleRow {
    name: "WoW64 (32-bit on 64-bit)"
    note: "Proton builds that support it: 32-bit Windows programs run without 32-bit libraries, which can help on newer Wine builds."
    checked: editor.flag("wow64")
    onToggled: (value) => editor.patch("wow64", value)
  }
  ToggleRow {
    name: "Verbose logs"
    note: "Writes Wine's own detailed messages to the game's log, for finding why a game fails. Slower and longer; turn it off for normal play."
    checked: editor.flag("verboseLogs")
    onToggled: (value) => editor.patch("verboseLogs", value)
  }

  Heading { text: "Steam runtime" }
  ToggleRow {
    name: "Use umu-run"
    note: editor.umuAllowed
          ? "Proton versions only: starts the game through umu-launcher with Steam's runtime, like Steam does. Turn it off if the game starts better with Proton alone."
          : "umu-launcher is turned off in Settings > Linux gaming or is not installed, so Proton starts the game directly for now."
    checked: editor.flag("useUmu")
    onToggled: (value) => editor.patch("useUmu", value)
  }

  Heading { text: "Wrappers" }
  Note { text: "Programs the game starts through, outermost first: gamescope, your own wrappers, MangoHud, GameMode. Each one is optional; one that isn't installed is skipped and the game still starts." }
  ToggleRow {
    name: "gamescope"
    note: editor.tools.gamescope !== "" ? "Runs the game in its own compositor window: a fixed size, upscaling and a frame limit that work for every game." : "Not installed (install gamescope from your distribution to use it)."
    checked: editor.wflag("gamescope")
    onToggled: (value) => editor.wpatch("gamescope", value)
  }
  GridLayout {
    visible: editor.wflag("gamescope")
    Layout.fillWidth: true
    Layout.leftMargin: 12
    columns: 4
    columnSpacing: 6
    rowSpacing: 4
    Text { text: "Window"; color: ThemeBridge.textDim; font.pixelSize: 12 }
    SizeField { placeholderText: "width"; value: editor.wnumber("gamescopeWidth"); onPicked: (v) => editor.wpatch("gamescopeWidth", v) }
    Text { text: "×"; color: ThemeBridge.textDim; font.pixelSize: 12 }
    SizeField { placeholderText: "height"; value: editor.wnumber("gamescopeHeight"); onPicked: (v) => editor.wpatch("gamescopeHeight", v) }
    Text { text: "Game renders at"; color: ThemeBridge.textDim; font.pixelSize: 12 }
    SizeField { placeholderText: "width"; value: editor.wnumber("gamescopeGameWidth"); onPicked: (v) => editor.wpatch("gamescopeGameWidth", v) }
    Text { text: "×"; color: ThemeBridge.textDim; font.pixelSize: 12 }
    SizeField { placeholderText: "height"; value: editor.wnumber("gamescopeGameHeight"); onPicked: (v) => editor.wpatch("gamescopeGameHeight", v) }
  }
  Note {
    visible: editor.wflag("gamescope")
    Layout.leftMargin: 12
    text: "Empty = gamescope decides. With Wine's FSR on (above), gamescope does the upscaling instead, so the picture is never upscaled twice."
  }
  ToggleRow {
    visible: editor.wflag("gamescope")
    name: "gamescope fullscreen"
    note: "Starts gamescope full screen (-f)."
    checked: editor.wflag("gamescopeFullscreen")
    onToggled: (value) => editor.wpatch("gamescopeFullscreen", value)
  }
  RTextField {
    visible: editor.wflag("gamescope")
    Layout.fillWidth: true
    Layout.leftMargin: 12
    placeholderText: "more gamescope options, for example  --adaptive-sync"
    text: editor.wtext("gamescopeArgs")
    onEditingFinished: if (text !== editor.wtext("gamescopeArgs")) editor.wpatch("gamescopeArgs", text)
  }
  ToggleRow {
    name: "MangoHud"
    note: editor.tools.mangohud !== "" ? "An overlay with FPS, frame times, CPU and GPU load. It replaces DXVK's \"Show FPS\" counter, so only one overlay shows." : "Not installed (install MangoHud from your distribution to use it)."
    checked: editor.wflag("mangohud")
    onToggled: (value) => editor.wpatch("mangohud", value)
  }
  ToggleRow {
    name: "GameMode"
    note: editor.tools.gamemode !== "" ? "Feral GameMode: asks the system for full CPU speed and priority while the game runs." : "Not installed (install gamemode from your distribution to use it)."
    checked: editor.wflag("gamemode")
    onToggled: (value) => editor.wpatch("gamemode", value)
  }
  RTextField {
    Layout.fillWidth: true
    Layout.topMargin: 4
    placeholderText: "your own wrapper, for example  obs-gamecapture"
    text: editor.wtext("wrappers")
    onEditingFinished: if (text !== editor.wtext("wrappers")) editor.wpatch("wrappers", text)
  }
  Note { text: "Runs inside gamescope and outside MangoHud, split like a command line." }

  Heading { text: "Frame limit" }
  RowLayout {
    Layout.fillWidth: true
    spacing: 6
    RTextField {
      Layout.preferredWidth: 90
      placeholderText: "off"
      maximumLength: 4
      validator: IntValidator { bottom: 0; top: 1000 }
      text: editor.wnumber("fpsLimit") > 0 ? String(editor.wnumber("fpsLimit")) : ""
      onEditingFinished: {
        const next = text === "" ? 0 : Math.min(1000, Math.max(0, parseInt(text, 10) || 0))
        if (next !== editor.wnumber("fpsLimit")) editor.wpatch("fpsLimit", next)
      }
    }
    Text { text: "frames a second, by"; color: ThemeBridge.textDim; font.pixelSize: 12 }
    Chip { label: "Automatic"; selected: editor.limiterIs("auto"); onClicked: editor.pickLimiter("auto") }
    Chip { label: "gamescope"; selected: editor.limiterIs("gamescope"); onClicked: editor.pickLimiter("gamescope") }
    Chip { label: "MangoHud"; selected: editor.limiterIs("mangohud"); onClicked: editor.pickLimiter("mangohud") }
    Chip { label: "DXVK"; selected: editor.limiterIs("dxvk"); onClicked: editor.pickLimiter("dxvk") }
  }
  Note { text: "One limiter applies the limit, never two. Automatic: gamescope when the game runs in it, else MangoHud when it shows, else DXVK. A limiter that can't apply to this game falls back to Automatic." }

  Heading { text: "Environment variables" }
  Note { text: "Set when the game starts; yours win over the ones Rancha sets. A name is a letter or _ first, then letters, digits and _ (a name in red is not used)." }
  Flow {
    Layout.fillWidth: true
    Layout.topMargin: 4
    spacing: 6
    Repeater {
      model: editor.envPresets
      delegate: Chip {
        required property var modelData
        label: modelData.key + "=" + modelData.value
        tip: modelData.tip || ""
        onClicked: editor.addEnv(modelData.key, modelData.value)
      }
    }
  }
  Repeater {
    model: editor.rows
    delegate: RowLayout {
      id: envRow
      required property var modelData
      required property int index
      property string keyText: modelData.key
      Layout.fillWidth: true
      Layout.topMargin: 4
      spacing: 6
      RTextField {
        Layout.preferredWidth: 220
        placeholderText: "NAME"
        maximumLength: 128
        text: envRow.modelData.key
        invalid: envRow.keyText.trim() !== "" && !GamingBridge.isEnvName(envRow.keyText)
        onTextEdited: { envRow.keyText = text; editor.rows[envRow.index].key = text }
        onEditingFinished: editor.commitRows()
      }
      Text { text: "="; color: ThemeBridge.textDim; font.pixelSize: 14 }
      RTextField {
        Layout.fillWidth: true
        placeholderText: "value"
        text: envRow.modelData.value
        onTextEdited: editor.rows[envRow.index].value = text
        onEditingFinished: editor.commitRows()
      }
      RButton {
        small: true
        icon: "close"
        tip: "Remove this variable"
        onClicked: {
          const gone = envRow.index
          editor.rows = editor.rows.filter((row, i) => i !== gone)
          editor.commitRows()
        }
      }
    }
  }
  RButton {
    Layout.topMargin: 6
    visible: editor.rows.length < GamingBridge.maxEnvVars
    small: true
    icon: "plus"
    text: "Add a variable"
    onClicked: editor.rows = editor.rows.concat([{ key: "", value: "" }])
  }

  Heading { text: "Game arguments" }
  RTextField {
    Layout.fillWidth: true
    placeholderText: "for example  -dx11 -windowed"
    text: editor.options && editor.options.args ? editor.options.args : ""
    onEditingFinished: if (text !== ((editor.options && editor.options.args) || "")) editor.patch("args", text)
  }
  Note { text: "Added after the game's program, split like a command line (put quotes around a part that has spaces)." }

  Heading { text: "Winetricks verbs" }
  RTextField {
    Layout.fillWidth: true
    placeholderText: "for example  vcrun2022 d3dx9 corefonts"
    text: editor.options && editor.options.verbs ? editor.options.verbs : ""
    onEditingFinished: if (text !== ((editor.options && editor.options.verbs) || "")) editor.patch("verbs", text)
  }
  Note { text: "Installed once in the game's prefix before it starts, with the game's own Wine/Proton (through umu when it is on). Verbs already in the prefix's winetricks.log are skipped. Needs winetricks, or umu for Proton." }
}
