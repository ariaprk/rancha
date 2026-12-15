import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import Rancha

// The playing song's lyric lines (R11): synced lines follow the song, lit word by word when the lyrics have word
// times; a click on a synced line jumps there. Used in the right pane of the Music page and in its full-screen
// lyric view. The top and bottom edges fade out, so lines come and go softly (an idea from Tauon, no code taken).
Item {
  id: root
  property string mode: "plain"  // plain | line | word (already checked against what the lyrics have)
  property int fontPx: 15
  property real fade: 0.14       // part of the height that fades out at each edge
  readonly property bool timed: mode !== "plain"
  signal menuRequested()         // right-click: the page shows its lyric menu

  function wordHtml(words, upTo) {
    const esc = s => String(s).trim().replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
    return words.map((w, i) => "<font color=\"" + (i <= upTo ? ThemeBridge.accentColor : ThemeBridge.text) + "\">"
                     + esc(w.text) + "</font>").join(" ")
  }

  ListView {
    id: list
    anchors.fill: parent
    clip: true
    spacing: Math.round(root.fontPx * 0.4)
    model: LyricsBridge.lines
    highlightRangeMode: root.timed ? ListView.ApplyRange : ListView.NoHighlightRange
    preferredHighlightBegin: height * 0.4
    preferredHighlightEnd: height * 0.4 + 40
    highlightMoveDuration: 420
    highlightMoveVelocity: -1
    currentIndex: root.timed ? Math.max(0, LyricsBridge.currentLine) : -1
    // room above the first line (out of the fade) and below the last one (so it can reach the middle)
    header: Item { width: 1; height: list.height * root.fade }
    footer: Item { width: 1; height: list.height * 0.45 }
    ScrollBar.vertical: ScrollBar {}
    // a new song: the lines fade in
    add: Transition { NumberAnimation { properties: "opacity"; from: 0; to: 1; duration: 260 } }
    layer.enabled: root.fade > 0
    layer.effect: MultiEffect {
      maskEnabled: true
      maskSource: fadeMask
      maskThresholdMin: 0.0
      maskSpreadAtMin: 1.0
    }
    delegate: Item {
      id: lyricLine
      required property var modelData
      required property int index
      readonly property bool current: root.timed && index === LyricsBridge.currentLine
      readonly property bool past: root.timed && index < LyricsBridge.currentLine
      readonly property bool byWord: current && root.mode === "word" && !!modelData.words && modelData.words.length > 0
      width: list.width
      height: lineText.implicitHeight + 8
      Behavior on height { NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }
      Text {
        id: lineText
        anchors.centerIn: parent
        width: parent.width - 16
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        // word by word: the words already sung light up; otherwise the whole line is one piece
        textFormat: lyricLine.byWord ? Text.StyledText : Text.PlainText
        text: lyricLine.byWord ? root.wordHtml(lyricLine.modelData.words, LyricsBridge.currentWord)
                               : lyricLine.modelData.text
        font.pixelSize: root.fontPx
        font.weight: lyricLine.current ? Font.DemiBold : Font.Normal
        opacity: !root.timed || lyricLine.current ? 1 : lyricLine.past ? 0.45 : 0.7
        Behavior on opacity { NumberAnimation { duration: 260 } }
        color: lyricLine.current && !lyricLine.byWord ? ThemeBridge.accentColor : ThemeBridge.text
        Behavior on color { ColorAnimation { duration: 220 } }
      }
      MouseArea {  // a synced line: jump there
        anchors.fill: parent
        enabled: root.timed
        cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
        onClicked: MusicPlayer.seek(lyricLine.modelData.start / 1000)
      }
    }
  }

  // the fade mask: opaque in the middle, clear at the top and bottom edges (only used by the effect above)
  Item {
    id: fadeMask
    anchors.fill: list
    visible: false
    layer.enabled: true
    Rectangle {
      anchors.fill: parent
      gradient: Gradient {
        GradientStop { position: 0.0; color: "transparent" }
        GradientStop { position: root.fade; color: "black" }
        GradientStop { position: 1.0 - root.fade; color: "black" }
        GradientStop { position: 1.0; color: "transparent" }
      }
    }
  }

  Text {
    anchors.centerIn: parent
    width: parent.width - 20
    horizontalAlignment: Text.AlignHCenter
    wrapMode: Text.Wrap
    visible: list.count === 0 && MusicPlayer.loaded && LyricsBridge.status !== "loading"
    color: ThemeBridge.textDim
    font.pixelSize: 13
    text: "No lyrics yet. Right-click here to search the sources or write them with the editor."
  }

  MouseArea {  // right-click anywhere on the lyrics: the lyric menu (left clicks and the wheel go through)
    anchors.fill: parent
    acceptedButtons: Qt.RightButton
    onClicked: root.menuRequested()
  }
}
