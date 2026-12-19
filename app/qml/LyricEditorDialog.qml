import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Rancha

// "Edit lyrics" (R11): an LRC editor for the song LyricsBridge holds, in two modes.
// Synced: Ctrl+Enter stamps the line under the cursor with the playing position and moves to the next line;
// Ctrl+Shift+Enter stamps the next word ("<mm:ss.xx>", word-by-word lyrics). The preview on the right follows
// the song; a click on a preview line seeks there. Plain: just text ("Remove times" turns synced lyrics plain).
// LyricsBridge parses and saves; the editor keeps its own copy until Save.
Popup {
  id: root
  onAboutToShow: SoundBridge.play("open")
  onAboutToHide: SoundBridge.play("close")
  modal: true
  focus: true
  closePolicy: Popup.CloseOnEscape
  anchors.centerIn: Overlay.overlay
  width: Math.min(1000, (Overlay.overlay ? Overlay.overlay.width : 1040) - 40)
  height: Math.min(700, (Overlay.overlay ? Overlay.overlay.height : 740) - 40)
  padding: 20

  property string mode: "line"  // plain | line | word
  property bool intoTags: false
  property string error: ""
  property var parsed: ({ synced: false, wordSynced: false, lines: [] })
  // Word stamping walks the words of one line; these say where the last stamp left off.
  property int wordLine: -1
  property int wordNext: 0
  property int wordCursor: -1

  readonly property bool playingThis: LyricsBridge.path !== "" && MusicPlayer.currentPath === LyricsBridge.path
  readonly property double pos: playingThis ? MusicPlayer.position : 0
  readonly property int previewLine: {
    const lines = parsed.lines || []
    let found = -1
    for (let i = 0; i < lines.length; ++i) {
      if (lines[i].start >= 0 && lines[i].start <= pos * 1000) found = i
      else if (lines[i].start > pos * 1000) break
    }
    return found
  }

  property string originalText: ""
  readonly property bool dirty: editor.text !== originalText
  function start() {
    error = ""
    wordLine = -1
    originalText = LyricsBridge.text
    editor.text = LyricsBridge.text
    mode = LyricsBridge.wordSynced ? "word" : LyricsBridge.synced || editor.text === "" ? "line" : "plain"
    reparse()
    if (!opened) open()
    editor.cursorPosition = 0
    editor.forceActiveFocus()
  }
  function reparse() { parsed = LyricsBridge.parse(editor.text) }
  function cursorLine() { return editor.text.substring(0, editor.cursorPosition).split("\n").length - 1 }
  function lineStart(text, line) {
    let at = 0
    for (let i = 0; i < line; ++i) {
      const nl = text.indexOf("\n", at)
      if (nl < 0) return text.length
      at = nl + 1
    }
    return at
  }
  function stripTags(s) { return s.replace(/\[[^\]]*\]|<[^>]*>/g, " ") }
  function wordsOf(s) { return stripTags(s).split(/\s+/).filter(w => w.length > 0) }
  function wordAtCursor(line) {
    const prefix = stripTags(editor.text.substring(lineStart(editor.text, line), editor.cursorPosition))
    const words = wordsOf(prefix)
    if (words.length === 0) return 0
    return /\s$/.test(prefix) ? words.length : words.length - 1
  }
  function setText(text, cursorAt) {
    editor.text = text
    editor.cursorPosition = Math.max(0, Math.min(cursorAt, text.length))
    reparse()
  }
  function needPlaying() {
    if (playingThis) return true
    error = "Play this song first: the times come from the playing position."
    return false
  }
  function stampLine() {
    if (!needPlaying()) return
    error = ""
    const line = cursorLine()
    const t = LyricsBridge.stampLine(editor.text, line, MusicPlayer.position)
    wordLine = -1
    setText(t, lineStart(t, line + 1))
  }
  function stampWord() {
    if (!needPlaying()) return
    error = ""
    const line = cursorLine()
    const word = line === wordLine && editor.cursorPosition === wordCursor ? wordNext : wordAtCursor(line)
    const t = LyricsBridge.stampWord(editor.text, line, word, MusicPlayer.position)
    const count = wordsOf(t.split("\n")[line] || "").length
    if (word + 1 >= count) {
      wordLine = -1
      setText(t, lineStart(t, line + 1))
    } else {
      setText(t, lineStart(t, line))
      wordLine = line
      wordNext = word + 1
      wordCursor = editor.cursorPosition
    }
  }
  function clearLine() {
    const line = cursorLine()
    const t = LyricsBridge.clearLineTimes(editor.text, line)
    wordLine = -1
    setText(t, lineStart(t, line))
  }
  function shift(ms) { setText(LyricsBridge.shiftAll(editor.text, ms), editor.cursorPosition) }
  function seekBy(s) { if (playingThis) MusicPlayer.seek(Math.max(0, MusicPlayer.position + s)) }
  function playThis() {
    const song = { path: LyricsBridge.path, itemId: LyricsBridge.itemId }
    if (!MusicPlayer.loaded) MusicPlayer.playList([song], 0)
    else { MusicPlayer.enqueueNext([song]); MusicPlayer.next() }
    error = ""
  }
  // hand-edited lyrics: ask each time whether they go to a .lrc file or into the tags
  // (lyrics found online always go into the tags, see LyricsBridge::keepFound)
  function save() { saveAsk.open() }
  function cancel() { editor.text = originalText; reparse(); close() }
  Shortcut { sequence: "Ctrl+S"; enabled: root.opened && root.dirty; onActivated: root.save() }
  function saveTo(tags) {
    intoTags = tags  // the last choice is the highlighted one next time
    const e = LyricsBridge.save(editor.text, tags)
    if (e !== "") { error = e; return }
    close()
  }

  Popup {
    id: saveAsk
    parent: Overlay.overlay
    anchors.centerIn: parent
    modal: true
    focus: true
    padding: 18
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    background: Rectangle { radius: ThemeBridge.radius; color: ThemeBridge.surface; border.color: ThemeBridge.border }
    contentItem: ColumnLayout {
      spacing: 12
      Text { text: "Where should these lyrics be saved?"; color: ThemeBridge.text; font.pixelSize: 15; font.bold: true }
      Text {
        text: "A .lrc file sits next to the song. Tags are written inside the song file."
        color: ThemeBridge.textDim
        font.pixelSize: 12
      }
      RowLayout {
        spacing: 8
        RButton { text: ".lrc file"; primary: !root.intoTags; onClicked: { saveAsk.close(); root.saveTo(false) } }
        RButton { text: "Song's tags"; primary: root.intoTags; onClicked: { saveAsk.close(); root.saveTo(true) } }
        Item { Layout.fillWidth: true }
        RButton { text: "Cancel"; onClicked: saveAsk.close() }
      }
    }
  }

  Shortcut { sequence: "Ctrl+Space"; enabled: root.opened; onActivated: root.playingThis ? MusicPlayer.togglePause() : root.playThis() }
  Shortcut { sequence: "Alt+Left"; enabled: root.opened; onActivated: root.seekBy(-2) }
  Shortcut { sequence: "Alt+Right"; enabled: root.opened; onActivated: root.seekBy(2) }
  Timer { id: reparseTimer; interval: 250; onTriggered: root.reparse() }

  background: Rectangle { radius: ThemeBridge.radius; color: ThemeBridge.surface; border.color: ThemeBridge.border }
  Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.45) }

  contentItem: ColumnLayout {
    spacing: 12

    RowLayout {
      Layout.fillWidth: true
      spacing: 10
      Text { text: "Edit lyrics"; color: ThemeBridge.text; font.pixelSize: 18; font.weight: Font.DemiBold }
      Text {
        Layout.fillWidth: true
        text: root.playingThis && MusicPlayer.title !== ""
              ? MusicPlayer.title + (MusicPlayer.artist !== "" ? "  -  " + MusicPlayer.artist : "")
              : LyricsBridge.path.split("/").pop()
        color: ThemeBridge.textDim
        font.pixelSize: 13
        elide: Text.ElideRight
      }
      // any mode can be written here, whatever the song had before
      LyricModeButton { mode: "plain"; on: root.mode === "plain"; tip: "Plain text"; onPicked: root.mode = "plain" }
      LyricModeButton { mode: "line"; on: root.mode === "line"; tip: "Synced by line"; onPicked: root.mode = "line" }
      LyricModeButton { mode: "word"; on: root.mode === "word"; tip: "Synced word by word"; onPicked: root.mode = "word" }
    }

    RowLayout {
      visible: root.mode !== "plain"
      Layout.fillWidth: true
      spacing: 6
      RButton {
        icon: MusicPlayer.playing && root.playingThis ? "pause" : "play"
        small: true
        tip: "Play / pause (Ctrl+Space)"
        onClicked: root.playingThis ? MusicPlayer.togglePause() : root.playThis()
      }
      RButton { text: "-2 s"; small: true; tip: "Back 2 seconds (Alt+Left)"; enabled: root.playingThis; onClicked: root.seekBy(-2) }
      RButton { text: "+2 s"; small: true; tip: "On 2 seconds (Alt+Right)"; enabled: root.playingThis; onClicked: root.seekBy(2) }
      Text {
        Layout.leftMargin: 6
        Layout.rightMargin: 6
        text: root.playingThis ? LyricsBridge.formatTime(root.pos) : "Not playing"
        color: root.playingThis ? ThemeBridge.text : ThemeBridge.textDim
        font.family: "monospace"
        font.pixelSize: 13
      }
      RButton { text: "Stamp line"; primary: true; small: true; tip: "Ctrl+Enter"; onClicked: root.stampLine() }
      RButton { text: "Stamp word"; small: true; visible: root.mode === "word"; tip: "Ctrl+Shift+Enter: word-by-word times"; onClicked: root.stampWord() }
      RButton { text: "Clear line"; small: true; tip: "Remove the times of the line under the cursor"; onClicked: root.clearLine() }
      Item { Layout.fillWidth: true }
      RButton { text: "-0.1 s"; small: true; tip: "Every time earlier"; onClicked: root.shift(-100) }
      RButton { text: "+0.1 s"; small: true; tip: "Every time later"; onClicked: root.shift(100) }
    }

    RowLayout {
      visible: root.mode === "plain"
      Layout.fillWidth: true
      spacing: 8
      Text {
        Layout.fillWidth: true
        text: root.parsed.synced ? "These lyrics have times. They stay unless you remove them."
                                 : "Plain lyrics: one line of text per line of the song."
        color: ThemeBridge.textDim
        font.pixelSize: 12
        wrapMode: Text.Wrap
      }
      RButton {
        text: "Remove times"
        small: true
        visible: root.parsed.synced
        onClicked: root.setText(LyricsBridge.stripTimes(editor.text), 0)
      }
    }

    RowLayout {
      Layout.fillWidth: true
      Layout.fillHeight: true
      spacing: 12

      ScrollView {
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        ScrollBar.vertical: RScrollBar {}
        ScrollBar.horizontal: RScrollBar {}
        TextArea {
          id: editor
          font.family: "monospace"
          font.pixelSize: 13
          color: ThemeBridge.text
          selectByMouse: true
          wrapMode: TextEdit.NoWrap
          placeholderText: root.mode !== "plain"
                           ? "Paste or type the lyrics, one line per line. Then play the song and stamp each line."
                           : "Type or paste the lyrics."
          placeholderTextColor: ThemeBridge.textDim
          background: Rectangle {
            radius: ThemeBridge.radiusSmall
            color: "transparent"
            border.color: editor.activeFocus ? ThemeBridge.accentColor : ThemeBridge.border
          }
          onTextChanged: reparseTimer.restart()
          Keys.onPressed: (event) => {
            if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && (event.modifiers & Qt.ControlModifier)
                && root.mode !== "plain") {
              if (event.modifiers & Qt.ShiftModifier) root.stampWord()
              else root.stampLine()
              event.accepted = true
            }
          }
        }
      }

      Rectangle {
        visible: root.mode !== "plain"
        Layout.preferredWidth: Math.min(360, parent.width * 0.4)
        Layout.fillHeight: true
        radius: ThemeBridge.radiusSmall
        color: "transparent"
        border.color: ThemeBridge.border

        ListView {
          id: preview
          anchors.fill: parent
          anchors.margins: 8
          clip: true
          model: root.parsed.lines || []
          currentIndex: root.previewLine
          highlightFollowsCurrentItem: false
          onCurrentIndexChanged: if (currentIndex >= 0) positionViewAtIndex(currentIndex, ListView.Center)
          delegate: Text {
            id: line
            required property var modelData
            required property int index
            width: preview.width
            text: modelData.text === "" ? "..." : modelData.text
            wrapMode: Text.Wrap
            topPadding: 3
            bottomPadding: 3
            font.pixelSize: 13
            font.weight: index === root.previewLine ? Font.DemiBold : Font.Normal
            color: index === root.previewLine ? ThemeBridge.accentColor
                 : (modelData.start >= 0 ? ThemeBridge.text : ThemeBridge.textDim)
            MouseArea {
              anchors.fill: parent
              enabled: root.playingThis && line.modelData.start >= 0
              cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
              onClicked: MusicPlayer.seek(line.modelData.start / 1000)
            }
          }
        }
        Text {
          anchors.centerIn: parent
          visible: preview.count === 0
          text: "No lines yet"
          color: ThemeBridge.textDim
          font.pixelSize: 12
        }
      }
    }

    Text {
      Layout.fillWidth: true
      visible: root.error !== ""
      text: root.error
      color: "#e5484d"
      font.pixelSize: 12
      wrapMode: Text.Wrap
    }

    // Save writes (asking .lrc or tags); Cancel throws every edit away and leaves the lyrics as they were
    RowLayout {
      Layout.fillWidth: true
      spacing: 8
      Text {
        Layout.fillWidth: true
        text: root.dirty ? "Unsaved changes" : ""
        color: ThemeBridge.textDim
        font.pixelSize: 12
      }
      RButton { text: "Cancel"; tip: "Close without changing the lyrics (Esc)"; onClicked: root.cancel() }
      RButton { text: "Save"; primary: true; tip: "Ctrl+S"; enabled: root.dirty; onClicked: root.save() }
    }

  }
}
