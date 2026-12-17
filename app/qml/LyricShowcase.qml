import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Rancha

// Full-screen lyrics (R11): the playing song's cover, name and the lyrics, filling the window, for when you only
// listen. The idea comes from Tauon's showcase view (no code taken). Esc, the close button or a click on the
// cover closes it; right-click on the lyrics opens the page's lyric menu.
Popup {
  id: root
  property string mode: "plain"
  property string coverUrl: ""
  property int fontPx: 22
  readonly property real seekTimeWidth: Math.ceil(showSeekMetrics.advanceWidth)
  signal menuRequested()

  parent: Overlay.overlay
  x: 0
  y: 0
  width: parent ? parent.width : 800
  height: parent ? parent.height : 600
  modal: true
  focus: true
  closePolicy: Popup.CloseOnEscape
  padding: 0
  enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 200 } }
  exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: 160 } }
  background: Rectangle { color: ThemeBridge.bg }

  contentItem: Item {
    TextMetrics {
      id: showSeekMetrics
      font.pixelSize: 12
      text: MusicPlayer.formatTime(MusicPlayer.duration).replace(/\d/g, "8")
    }
    RowLayout {
      anchors.fill: parent
      anchors.margins: 40
      anchors.bottomMargin: 118  // room for the player controls
      spacing: 40
      ColumnLayout {
        // a nested layout fills by default when a child does; without this the cover column took the
        // whole width and the lyrics got almost none
        Layout.fillWidth: false
        Layout.preferredWidth: Math.min(parent.width * 0.34, parent.height * 0.62)
        Layout.maximumWidth: Layout.preferredWidth
        Layout.fillHeight: true
        spacing: 12
        Item { Layout.fillHeight: true }
        Rectangle {
          Layout.fillWidth: true
          Layout.preferredHeight: width
          radius: ThemeBridge.radius
          color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.07)
          clip: true
          Image {
            id: cover
            anchors.fill: parent
            fillMode: Image.PreserveAspectFit
            asynchronous: true
            sourceSize.width: 900
            source: root.coverUrl
          }
          Icon { anchors.centerIn: parent; visible: cover.status !== Image.Ready; name: "note"; size: 72; color: ThemeBridge.textDim }
          MouseArea { anchors.fill: parent; onClicked: root.close() }
        }
        Text {
          Layout.fillWidth: true
          horizontalAlignment: Text.AlignHCenter
          elide: Text.ElideRight
          text: MusicPlayer.loaded ? MusicPlayer.title : "Nothing playing"
          color: ThemeBridge.text
          font.family: ThemeBridge.fontBold
          font.weight: Font.DemiBold
          font.pixelSize: 22
        }
        Text {
          Layout.fillWidth: true
          horizontalAlignment: Text.AlignHCenter
          elide: Text.ElideRight
          visible: MusicPlayer.loaded
          text: MusicPlayer.artist + (MusicPlayer.album !== "" ? "  •  " + MusicPlayer.album : "")
          color: ThemeBridge.textDim
          font.pixelSize: 15
        }
        Item { Layout.fillHeight: true }
      }
      LyricView {
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.preferredWidth: parent.width * 0.6
        Layout.minimumWidth: 240
        mode: root.mode
        fontPx: root.fontPx
        fade: 0.2
        onMenuRequested: root.menuRequested()
      }
    }
    // The sync nudge: a small quiet pill under the lyrics, clearer under the pointer (only this song, not saved)
    Rectangle {
      id: syncPill
      anchors.right: parent.right
      anchors.bottom: controls.top
      anchors.rightMargin: 40
      anchors.bottomMargin: 10
      visible: MusicPlayer.loaded && root.mode !== "plain"
      width: syncRow.implicitWidth + 12
      height: 26
      radius: 13
      color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.06)
      opacity: syncHover.hovered || LyricsBridge.offsetMs !== 0 ? 1 : 0.45
      Behavior on opacity { NumberAnimation { duration: 160 } }
      HoverHandler { id: syncHover }
      Row {
        id: syncRow
        anchors.centerIn: parent
        spacing: 2
        component Nudge: Text {
          property int delta: 0
          width: 24; height: 22
          horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
          color: nudgeArea.containsMouse ? ThemeBridge.accentColor : ThemeBridge.textDim
          font.pixelSize: 14; font.weight: Font.DemiBold
          MouseArea {
            id: nudgeArea
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: { SoundBridge.play("tap"); LyricsBridge.nudge(parent.delta) }
          }
        }
        Nudge { text: "\u2212"; delta: -100 }
        Text {
          height: 22
          verticalAlignment: Text.AlignVCenter
          text: LyricsBridge.offsetMs === 0 ? "sync" : (LyricsBridge.offsetMs > 0 ? "+" : "") + (LyricsBridge.offsetMs / 1000).toFixed(1) + " s"
          color: LyricsBridge.offsetMs === 0 ? ThemeBridge.textDim : ThemeBridge.accentColor
          font.pixelSize: 12
          MouseArea {
            anchors.fill: parent
            enabled: LyricsBridge.offsetMs !== 0
            cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
            onClicked: LyricsBridge.offsetMs = 0
          }
        }
        Nudge { text: "+"; delta: 100 }
      }
    }

    // The player controls stay in full screen: time, seek bar, previous / play / next, shuffle.
    ColumnLayout {
      id: controls
      anchors.left: parent.left
      anchors.right: parent.right
      anchors.bottom: parent.bottom
      anchors.leftMargin: 40
      anchors.rightMargin: 40
      anchors.bottomMargin: 18
      spacing: 6
      RowLayout {
        Layout.fillWidth: true
        spacing: 10
        Text {
          Layout.preferredWidth: root.seekTimeWidth
          Layout.minimumWidth: root.seekTimeWidth
          horizontalAlignment: Text.AlignLeft
          text: MusicPlayer.formatTime(showSeek.pressed ? showSeek.value : MusicPlayer.position)
          color: ThemeBridge.textDim
          font.pixelSize: 12
        }
        RSlider {
          id: showSeek
          Layout.fillWidth: true
          from: 0
          to: Math.max(1, MusicPlayer.duration)
          enabled: MusicPlayer.loaded && MusicPlayer.duration > 0
          property real heldAt: -1  // same as the page's bar: ignore the player while held or just let go
          Binding on value {
            when: !showSeek.pressed && showSeek.heldAt < 0
            value: MusicPlayer.position
            restoreMode: Binding.RestoreNone
          }
          onPressedChanged: {
            if (pressed) return
            heldAt = value
            MusicPlayer.seek(value)
            showHold.restart()
          }
          Timer { id: showHold; interval: 450; onTriggered: showSeek.heldAt = -1 }
        }
        Text {
          Layout.preferredWidth: root.seekTimeWidth
          Layout.minimumWidth: root.seekTimeWidth
          horizontalAlignment: Text.AlignRight
          text: MusicPlayer.formatTime(MusicPlayer.duration)
          color: ThemeBridge.textDim
          font.pixelSize: 12
        }
      }
      Row {
        Layout.alignment: Qt.AlignHCenter
        spacing: 8
        MusicTransportButton { iconName: "shuffle"; on: MusicPlayer.shuffle; tip: "Shuffle"; onClicked: MusicPlayer.shuffle = !MusicPlayer.shuffle }
        MusicTransportButton { iconName: "prev"; tip: "Previous"; onClicked: MusicPlayer.previous() }
        MusicTransportButton { iconName: MusicPlayer.playing ? "pause" : "play"; big: true; tip: "Play / pause (Space)"; onClicked: MusicPlayer.togglePause() }
        MusicTransportButton { iconName: "next"; tip: "Next"; onClicked: MusicPlayer.next() }
      }
    }
    RButton {
      anchors.top: parent.top
      anchors.right: parent.right
      anchors.margins: 12
      icon: "close"
      small: true
      tip: "Close (Esc)"
      onClicked: root.close()
    }
  }
}
