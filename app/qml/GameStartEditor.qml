pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Rancha

// How a game is started (R10e): in Settings > Games (what new games start with) and in a game's own edit window.
// Like WineOptionsEditor it only reports the wish (edited, with the whole changed set); the owner keeps and saves it
// and gives it back through `options`. Call loadRows() when the options of another game are shown.
// `withWine` = the game runs through Wine/Proton, so its arguments and variables are set in the Wine options instead.
ColumnLayout {
  id: editor
  property var options: ({})
  property bool withWine: false
  signal edited(var next)

  property var rows: []  // [{key, value}] as typed

  Layout.fillWidth: true
  spacing: 2

  function text(name) { return options && options[name] !== undefined ? String(options[name]) : "" }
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
  function patchText(key, value) { if (value !== text(key)) patch(key, value) }
  function validKey(key) { return key.trim() !== "" && GamingBridge.isEnvName(key) }
  function commitRows() {
    patch("env", rows.filter(r => validKey(r.key)).map(r => ({ key: r.key.trim(), value: r.value })))
  }
  Component.onCompleted: loadRows()

  readonly property var whileChoices: [
    { label: "Stay open", value: "stay" },
    { label: "Minimize, and come back when the game closes", value: "minimize" },
    { label: "Hide to the tray, and come back when the game closes", value: "tray" },
    { label: "Close Rancha", value: "close" }
  ]
  readonly property var priorityChoices: [
    { label: "Normal", value: "normal" },
    { label: "High", value: "high" },
    { label: "Low", value: "low" }
  ]

  component Heading: OptionLabel {
    Layout.topMargin: 12
    Layout.bottomMargin: 2
    labelColor: ThemeBridge.textDim
    labelSize: 11
    labelWeight: Font.DemiBold
    uppercase: true
    infoSize: 14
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

  Heading {
    Layout.topMargin: 0
    text: "While the game runs"
    note: "Rancha can only tell when a program it starts itself has closed; a game opened through Steam or a link stays minimized or hidden until you bring Rancha back. If the tray icon is unavailable, \"Hide to the tray\" minimizes the window instead."
  }
  RComboBox {
    Layout.fillWidth: true
    textRole: "label"
    valueRole: "value"
    model: editor.whileChoices
    currentIndex: Math.max(0, editor.whileChoices.findIndex(c => c.value === (editor.text("whilePlaying") || "stay")))
    onActivated: editor.patchText("whilePlaying", currentValue)
  }

  Heading {
    text: "Game arguments"
    visible: !editor.withWine
    note: editor.withWine
          ? "This game runs through Wine / Proton: its arguments and variables are set in the Wine / Proton options."
          : "Added after the game's program, split like a command line (put quotes around a part that has spaces)."
  }
  RTextField {
    visible: !editor.withWine
    Layout.fillWidth: true
    placeholderText: "for example  -windowed -dx11"
    text: editor.text("args")
    onEditingFinished: editor.patchText("args", text)
  }

  Heading {
    text: "Working folder"
    note: "The folder the game starts in. Leave it empty for the folder its program is in."
  }
  RTextField {
    Layout.fillWidth: true
    placeholderText: "the game's own folder"
    text: editor.text("workingDir")
    onEditingFinished: editor.patchText("workingDir", text.trim())
  }

  Heading {
    text: "Environment variables"
    visible: !editor.withWine
    note: "Set when the game starts. A name is a letter or _ first, then letters, digits and _ (a name in red is not used)."
  }
  Repeater {
    model: editor.withWine ? [] : editor.rows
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
    visible: !editor.withWine && editor.rows.length < GamingBridge.maxEnvVars
    small: true
    icon: "plus"
    text: "Add a variable"
    onClicked: editor.rows = editor.rows.concat([{ key: "", value: "" }])
  }

  Heading {
    text: "Commands"
    note: "Run without a shell, split like a command line. The game waits for the command before it. The command after it only runs for a program Rancha starts itself."
  }
  RTextField {
    Layout.fillWidth: true
    placeholderText: "before the game, for example  sh ~/scripts/before.sh"
    text: editor.text("beforeCommand")
    onEditingFinished: editor.patchText("beforeCommand", text.trim())
  }
  RTextField {
    Layout.fillWidth: true
    Layout.topMargin: 4
    placeholderText: "after the game has closed"
    text: editor.text("afterCommand")
    onEditingFinished: editor.patchText("afterCommand", text.trim())
  }

  Heading { text: "Windows"; visible: GamingBridge.windows }
  ToggleRow {
    visible: GamingBridge.windows
    name: "Run as administrator"
    note: "Windows asks for permission each time. The game then gets Windows' own variables, not the ones above."
    checked: editor.options && editor.options.runAsAdmin === true
    onToggled: (value) => editor.patch("runAsAdmin", value)
  }
  RowLayout {
    visible: GamingBridge.windows
    Layout.fillWidth: true
    Layout.topMargin: 6
    spacing: 10
    Text { Layout.fillWidth: true; text: "Process priority"; color: ThemeBridge.text; font.pixelSize: 13 }
    RComboBox {
      Layout.preferredWidth: 160
      textRole: "label"
      valueRole: "value"
      model: editor.priorityChoices
      currentIndex: Math.max(0, editor.priorityChoices.findIndex(c => c.value === (editor.text("priority") || "normal")))
      onActivated: editor.patchText("priority", currentValue)
    }
  }
}
