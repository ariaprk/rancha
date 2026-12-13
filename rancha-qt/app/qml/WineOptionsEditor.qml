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
  Component.onCompleted: loadRows()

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
  component Note: Text { Layout.fillWidth: true; color: ThemeBridge.textDim; font.pixelSize: 12; wrapMode: Text.WordWrap }

  Heading { text: "Speed"; Layout.topMargin: 0 }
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
      Text { text: String(editor.number("fsrStrength", 2)); color: ThemeBridge.accentColor; font.pixelSize: 13; font.weight: Font.DemiBold }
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

  Heading { text: "Steam runtime" }
  ToggleRow {
    name: "Use umu-run"
    note: editor.umuAllowed
          ? "Proton versions only: starts the game through umu-launcher with Steam's runtime, like Steam does. Turn it off if the game starts better with Proton alone."
          : "umu-launcher is turned off in Settings > Linux gaming or is not installed, so Proton starts the game directly for now."
    checked: editor.flag("useUmu")
    onToggled: (value) => editor.patch("useUmu", value)
  }

  Heading { text: "Environment variables" }
  Note { text: "Set when the game starts; yours win over the ones Rancha sets. A name is a letter or _ first, then letters, digits and _ (a name in red is not used)." }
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
}
