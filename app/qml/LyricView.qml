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
  // the time the lyrics see (with the sync nudge), for the dots shown in instrumental breaks
  readonly property real nowMs: MusicPlayer.position * 1000 + LyricsBridge.offsetMs
  readonly property int gapMinMs: 3000  // shorter pauses keep the plain empty line
  function lineEnd(i) {
    const lines = LyricsBridge.lines
    if (i + 1 < lines.length) return lines[i + 1].start
    return lines[i].end > lines[i].start ? lines[i].end : lines[i].start
  }
  function isGapText(t) { return (t || "").replace(/[\s\u266A\u266B\u2669\u266C.…-]/g, "") === "" }
  function gapProgress(start, end) { return end > start ? Math.max(0, Math.min(1, (nowMs - start) / (end - start))) : 0 }
  signal menuRequested()         // right-click: the page shows its lyric menu

  function wordHtml(words, upTo) {
    const esc = s => String(s).trim().replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
    return words.map((w, i) => "<font color=\"" + (i <= upTo ? ThemeBridge.tint : ThemeBridge.text) + "\">"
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
    footer: Item { width: 1; height: list.height * 0.45 }
    ScrollBar.vertical: RScrollBar {}
    SmoothWheel { flickable: list }
    // a new song: the lines fade in
    add: Transition { NumberAnimation { properties: "opacity"; from: 0; to: 1; duration: 260 } }
    layer.enabled: root.fade > 0
    layer.effect: MultiEffect {
      maskEnabled: true
      maskSource: fadeMask
      maskThresholdMin: 0.0
      maskSpreadAtMin: 1.0
    }
    header: Item {
      readonly property real firstStart: list.count > 0 ? LyricsBridge.lines[0].start : 0
      readonly property bool show: root.timed && LyricsBridge.currentLine < 0 && firstStart >= root.gapMinMs
                                   && root.nowMs < firstStart
      width: list.width
      height: list.height * root.fade + (show ? introDots.implicitHeight + 16 : 0)  // the top fade space, then the intro dots
      LyricGapDots {
        id: introDots
        anchors.horizontalCenter: parent.horizontalCenter; anchors.bottom: parent.bottom; anchors.bottomMargin: 8
        visible: parent.show
        dotSize: Math.max(7, root.fontPx * 0.55)
        progress: root.gapProgress(0, parent.firstStart)
      }
    }
    delegate: Item {
      id: lyricLine
      required property var modelData
      required property int index
      readonly property bool current: root.timed && index === LyricsBridge.currentLine
      readonly property bool past: root.timed && index < LyricsBridge.currentLine
      readonly property bool byWord: current && root.mode === "word" && !!modelData.words && modelData.words.length > 0
      readonly property real gapEnd: root.timed ? root.lineEnd(index) : 0
      readonly property bool gap: root.timed && root.isGapText(modelData.text) && gapEnd - modelData.start >= root.gapMinMs
      width: list.width
      height: gap ? gapDots.implicitHeight + 16 : lineText.implicitHeight + 8
      Behavior on height { NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }
      LyricGapDots {
        id: gapDots
        anchors.centerIn: parent
        visible: lyricLine.gap
        dotSize: Math.max(7, root.fontPx * 0.55)
        progress: lyricLine.past ? 1 : lyricLine.current ? root.gapProgress(lyricLine.modelData.start, lyricLine.gapEnd) : 0
        opacity: lyricLine.current ? 1 : 0.5
      }
      Text {
        id: lineText
        visible: !lyricLine.gap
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
        color: lyricLine.current && !lyricLine.byWord ? ThemeBridge.tint : ThemeBridge.text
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
    visible: list.count === 0 && MusicPlayer.loaded && LyricsBridge.status === "loading"
    color: ThemeBridge.textDim
    font.pixelSize: 13
    text: "Looking for lyrics…"
  }
  Text {
    anchors.centerIn: parent
    width: parent.width - 20
    horizontalAlignment: Text.AlignHCenter
    wrapMode: Text.Wrap
    visible: list.count === 0 && MusicPlayer.loaded
             && LyricsBridge.status !== "loading" && LyricsBridge.status !== "none"
    color: ThemeBridge.textDim
    font.pixelSize: 13
    text: LyricsBridge.status === "instrumental" ? "Instrumental" : "No lyrics found"
  }

  MouseArea {  // right-click anywhere on the lyrics: the lyric menu (left clicks and the wheel go through)
    anchors.fill: parent
    acceptedButtons: Qt.RightButton
    onClicked: root.menuRequested()
  }
}
