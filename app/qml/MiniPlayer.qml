import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import QtQuick.Layouts
import QtQuick.Window
import Rancha

// The mini player: a small pill in the top bar, left of the window buttons, that stays in reach everywhere while
// it is on, including the Music page and Big Picture. The pill is quiet: cover, song name
// and play/pause; hovering it brings in previous / next. Clicking it opens two panels: the songs of the open
// playlist (with Up next and a right-click menu) and a small controller under them (seek, transport, shuffle,
// repeat, favorite and volume). Wheel over the pill or the controller changes the volume. The "Mini player"
// button at the bottom of the Music page, or the button in Big Picture, turns it on and off.
Item {
  id: root
  property bool open: false
  property bool compact: false   // narrow dark top bar: keep the cover and play/pause, drop the title
  visible: open
  // width/height follow the pill, so hosts that anchor the mini player to the right (the reader, the game
  // screen, Big Picture) place it correctly, and layouts (the top bar) measure it through implicitWidth.
  width: open ? pill.width : 0
  height: open ? pill.height : 0
  implicitWidth: width
  implicitHeight: height

  readonly property var hostWindow: Window.window
  readonly property string coverUrl: MusicPlayer.hasCover && MusicPlayer.currentPath !== ""
      ? "image://rancha-songcover/" + encodeURIComponent(MusicPlayer.currentPath) + "#" + MusicPlayer.coverVersion : ""

  // What plays next: the first user-queue entry, or the next song the player's shuffle/repeat settings pick.
  // Re-evaluated when the queue, the song or the playback modes change.
  readonly property var upNextInfo: {
    // List every input nextUp() reads so QML re-evaluates the binding when the song, the queue or the
    // playback modes change (standalone property reads alone can be dropped as unused expressions).
    const deps = [MusicPlayer.loaded, MusicPlayer.currentItemId, MusicPlayer.queue, MusicPlayer.shuffle,
                  MusicPlayer.repeat, MusicPlayer.stopAfterCurrent, SettingsBridge.musicUseQueue]
    return deps.length > 0 ? MusicPlayer.nextUp() : ({})
  }
  readonly property bool showUpNext: MusicPlayer.loaded && (root.upNextInfo.title || "") !== ""
  readonly property var upNextSong: root.showUpNext && root.upNextInfo.itemId
      ? SongListModel.songById(root.upNextInfo.itemId) : ({})
  readonly property string upNextCoverUrl: root.showUpNext && root.upNextSong.hasCover && root.upNextInfo.path
      ? "image://rancha-songcover/" + encodeURIComponent(root.upNextInfo.path) : ""

  property int currentRating: 0

  function stepVolume(deltaY) {
    if (!deltaY) return
    const dir = deltaY > 0 ? 1 : -1
    const amount = Math.max(1, Math.min(3, Math.round(Math.abs(deltaY) / 120)))
    MusicPlayer.volume = Math.max(0, Math.min(100, MusicPlayer.volume + dir * amount * 5))
  }
  function refreshRating() {
    const song = MusicPlayer.currentItemId !== "" ? SongListModel.songById(MusicPlayer.currentItemId) : ({})
    root.currentRating = song.rating || 0
  }
  function toggleCurrentRating() {
    if (MusicPlayer.currentItemId === "") return
    SoundBridge.play("tap")
    SongListModel.setRating(MusicPlayer.currentItemId, root.currentRating > 0 ? 0 : 5)
    root.refreshRating()
  }
  function playSong(itemId, index) {
    if (!itemId) return
    if (itemId !== MusicPlayer.currentItemId || !MusicPlayer.loaded) {
      SoundBridge.play("tap")
      const songs = SongListModel.allShown()
      let at = songs.findIndex(s => s.itemId === itemId)
      if (at < 0) at = index >= 0 ? index : 0
      if (songs.length > 0) MusicPlayer.playList(songs, at)
      else {
        const one = SongListModel.songById(itemId)
        if (one.path) MusicPlayer.playList([one], 0)
      }
    }
    listPopup.close()
  }
  function goToSong(itemId) {
    if (!itemId) return
    listPopup.close()
    const w = root.hostWindow
    if (w && typeof w.showSongInMusic === "function") w.showSongInMusic(itemId)
  }
  function toggleList() {
    if (listPopup.opened) { listPopup.close(); return }
    // show the whole open playlist in the list, not a narrowed search left over from the Music page
    if (SongListModel.query !== "") SongListModel.query = ""
    root.refreshRating()
    const ov = Overlay.overlay
    if (!ov) return
    const p = pill.mapToItem(ov, 0, 0)
    // leave room for the header, Up next row and the controller panel; the song list scrolls inside it
    listPopup.listMaxHeight = Math.max(96, Math.min(300, ov.height - p.y - pill.height - 20 - 260))
    listPopup.x = Math.max(8, Math.min(ov.width - listPopup.width - 8, p.x + pill.width - listPopup.width))
    const wantedY = p.y + pill.height + 6
    const contentH = Math.min(contentCol.implicitHeight, ov.height - 16)
    listPopup.y = Math.max(8, Math.min(ov.height - contentH - 8, wantedY))
    listPopup.open()
  }

  onOpenChanged: if (!open) { listPopup.close(); songMenu.close() }
  Component.onCompleted: root.refreshRating()
  Connections {
    target: MusicPlayer
    function onCurrentChanged() { root.refreshRating() }
  }
  Connections {
    target: SongListModel
    function onDataChanged() { root.refreshRating() }
    function onViewChanged() { root.refreshRating() }
  }

  Rectangle {
    id: pill
    width: pillRow.implicitWidth + 18
    height: 44
    radius: height / 2
    color: ThemeBridge.surface
    SurfaceGloss {}
    border.width: 1.5
    border.color: ThemeBridge.tint

    HoverHandler { id: pillHover }
    readonly property bool expanded: pillHover.hovered || listPopup.opened

    WheelHandler { onWheel: (event) => root.stepVolume(event.angleDelta.y) }

    // The whole pill opens the player panels; the buttons in the row sit on top and handle their own clicks.
    MouseArea {
      id: pillClick
      anchors.fill: parent
      acceptedButtons: Qt.LeftButton
      hoverEnabled: true
      cursorShape: Qt.PointingHandCursor
      onClicked: root.toggleList()
    }
    RToolTip { shown: pillClick.containsMouse && !listPopup.opened; text: "Open player controls"; delay: 700 }

    Row {
      id: pillRow
      anchors.centerIn: parent
      spacing: 3

      CoverImage {
        id: cover
        anchors.verticalCenter: parent.verticalCenter
        width: 30
        height: 30
        radius: 15
        url: root.coverUrl
        pixelSize: 90
        iconSize: 16
      }
      EqBars { visible: !root.compact; anchors.verticalCenter: parent.verticalCenter }
      Text {
        id: titleText
        visible: !root.compact
        anchors.verticalCenter: parent.verticalCenter
        width: root.compact ? 0 : Math.min(implicitWidth, 110)
        text: MusicPlayer.title !== "" ? MusicPlayer.title : "Nothing playing"
        color: ThemeBridge.text
        font.pixelSize: 13
        font.family: ThemeBridge.fontBold
        font.weight: Font.DemiBold
        elide: Text.ElideRight
      }

      PillButton {
        visible: pill.expanded
        iconName: "prev"
        buttonSize: 26
        tip: "Previous"
        onClicked: MusicPlayer.previous()
      }
      PillButton {
        iconName: MusicPlayer.playing ? "pause" : "play"
        primary: true
        buttonSize: 28
        tip: MusicPlayer.playing ? "Pause" : "Play"
        onClicked: MusicPlayer.togglePause()
      }
      PillButton {
        visible: pill.expanded
        iconName: "next"
        buttonSize: 26
        tip: "Next"
        onClicked: MusicPlayer.next()
      }
    }
  }

  component PillButton: Item {
    id: btn
    property string iconName
    property string tip: ""
    property bool active: false
    property bool primary: false
    property string badge: ""
    property bool needsSong: true
    property int buttonSize: 28
    signal clicked
    width: buttonSize
    height: buttonSize
    enabled: needsSong ? MusicPlayer.loaded : true
    opacity: enabled ? 1 : 0.4

    Rectangle {
      anchors.fill: parent
      radius: width / 2
      color: btn.primary
             ? (btnArea.containsMouse ? Qt.lighter(ThemeBridge.tint, 1.1) : ThemeBridge.tint)
             : btnArea.containsMouse ? Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.14)
             : "transparent"
    }
    Rectangle {  // the aero look: a gloss over the top half of the round button (ThemeBridge.buttonLook)
      anchors.left: parent.left
      anchors.right: parent.right
      anchors.top: parent.top
      anchors.margins: 2
      height: parent.height * 0.5
      radius: Math.min(width, height) / 2
      visible: ThemeBridge.buttonLook === "aero"
      gradient: Gradient {
        GradientStop { position: 0.0; color: Qt.rgba(1, 1, 1, 0.4) }
        GradientStop { position: 1.0; color: "transparent" }
      }
    }
    Icon {
      anchors.centerIn: parent
      name: btn.iconName
      size: Math.round(btn.buttonSize * 0.5)
      lineWidth: 2.2
      color: btn.primary ? ThemeBridge.tintInk : btn.active ? ThemeBridge.tint : ThemeBridge.text
    }
    Text {
      visible: btn.badge !== ""
      text: btn.badge
      anchors.right: parent.right
      anchors.top: parent.top
      anchors.rightMargin: 1
      anchors.topMargin: 0
      color: ThemeBridge.tint
      font.pixelSize: 9
      font.bold: true
    }
    MouseArea {
      id: btnArea
      anchors.fill: parent
      enabled: btn.enabled
      hoverEnabled: true
      cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
      onClicked: { SoundBridge.play("tap"); btn.clicked() }
    }
    RToolTip { shown: btn.tip !== "" && btnArea.containsMouse; text: btn.tip; delay: 600 }
  }

  // A tiny animated equalizer beside the title while a song plays.
  component EqBars: Item {
    id: eq
    width: 14
    height: 14
    opacity: MusicPlayer.playing ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: ThemeBridge.fastMs } }
    Row {
      anchors.centerIn: parent
      spacing: 2
      Repeater {
        model: 3
        delegate: Rectangle {
          required property int index
          width: 2
          height: 4
          radius: 1
          color: ThemeBridge.tint
          anchors.verticalCenter: parent.verticalCenter
          SequentialAnimation on height {
            running: MusicPlayer.playing && ThemeBridge.medMs > 0
            loops: Animation.Infinite
            NumberAnimation { from: 4; to: 12; duration: 280 + index * 90; easing.type: Easing.InOutSine }
            NumberAnimation { from: 12; to: 5; duration: 340 + index * 70; easing.type: Easing.InOutSine }
          }
        }
      }
    }
  }

  // A rounded cover picture: the image is masked with a rounded shape (a plain clip is always square).
  component CoverImage: Item {
    id: coverRoot
    property string url: ""
    property real radius: ThemeBridge.radiusSmall
    property int pixelSize: 96
    property int iconSize: 15

    Rectangle {
      anchors.fill: parent
      radius: coverRoot.radius
      antialiasing: true
      color: Qt.rgba(0.5, 0.5, 0.5, 0.15)
    }
    Icon {
      anchors.centerIn: parent
      visible: coverImage.status !== Image.Ready
      name: "note"
      size: coverRoot.iconSize
      color: ThemeBridge.textDim
    }
    Rectangle {
      id: coverMask
      anchors.fill: parent
      radius: coverRoot.radius
      visible: false
      layer.enabled: true
      layer.smooth: true
    }
    Image {
      id: coverImage
      anchors.fill: parent
      source: coverRoot.url
      visible: status === Image.Ready
      asynchronous: true
      fillMode: Image.PreserveAspectCrop
      smooth: true
      sourceSize.width: coverRoot.pixelSize
      sourceSize.height: coverRoot.pixelSize
      layer.enabled: visible
      layer.smooth: true
      layer.effect: MultiEffect {
        maskEnabled: true
        maskSource: coverMask
        maskThresholdMin: 0.5
        maskSpreadAtMin: 1.0
      }
    }
  }

  // ---- the two-panel menu under the pill: songs on top, the small controller below
  Popup {
    id: listPopup
    parent: Overlay.overlay
    padding: 0
    width: 360
    height: contentCol.implicitHeight
    property real listMaxHeight: 300
    closePolicy: songMenu.opened ? Popup.CloseOnEscape : (Popup.CloseOnEscape | Popup.CloseOnPressOutside)
    onAboutToShow: SoundBridge.play("open")
    onAboutToHide: SoundBridge.play("close")
    onClosed: songMenu.close()
    transformOrigin: Popup.TopRight

    background: Rectangle { color: "transparent" }

    enter: Transition {
      ParallelAnimation {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: ThemeBridge.fastMs; easing.type: Easing.OutCubic }
        NumberAnimation { property: "scale"; from: 0.98; to: 1; duration: ThemeBridge.fastMs; easing.type: Easing.OutCubic }
      }
    }
    exit: Transition {
      NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Math.round(ThemeBridge.fastMs * 0.6) }
    }

    contentItem: Column {
      id: contentCol
      width: 360
      spacing: 8

      // ---- panel 1: the songs of the open playlist (and what comes next)
      Rectangle {
        id: listPanel
        width: parent.width
        implicitHeight: listCol.implicitHeight
        radius: 14
        color: ThemeBridge.surface
        border.width: 1
        border.color: ThemeBridge.glassBorder

        Column {
          id: listCol
          width: parent.width

          Item {
            width: parent.width
            height: 42
            Text {
              anchors.left: parent.left
              anchors.leftMargin: 14
              anchors.right: countText.left
              anchors.rightMargin: 8
              anchors.verticalCenter: parent.verticalCenter
              text: PlaylistModel.currentId === "" ? "All songs" : (PlaylistModel.currentName !== "" ? PlaylistModel.currentName : "Songs")
              color: ThemeBridge.text
              font.family: ThemeBridge.fontBold
              font.weight: Font.DemiBold
              font.pixelSize: 13
              elide: Text.ElideRight
            }
            Text {
              id: countText
              anchors.right: parent.right
              anchors.rightMargin: 14
              anchors.verticalCenter: parent.verticalCenter
              text: SongListModel.count + (SongListModel.count === 1 ? " song" : " songs")
              color: ThemeBridge.textDim
              font.pixelSize: 12
            }
          }
          Rectangle { width: parent.width; height: 1; color: ThemeBridge.border }

          // what plays next: the first queue entry, or the next song the player would pick
          Rectangle {
            visible: root.showUpNext
            width: parent.width - 16
            x: 8
            implicitHeight: upNextRow.implicitHeight + 12
            radius: 10
            color: Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.12)
            Row {
              id: upNextRow
              anchors.left: parent.left
              anchors.right: parent.right
              anchors.verticalCenter: parent.verticalCenter
              anchors.leftMargin: 8
              anchors.rightMargin: 8
              spacing: 8
              CoverImage {
                anchors.verticalCenter: parent.verticalCenter
                width: 30
                height: 30
                radius: ThemeBridge.radiusSmall
                url: root.upNextCoverUrl
                pixelSize: 90
                iconSize: 14
              }
              Column {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 30 - 8 - 8
                spacing: 0
                Text {
                  text: "UP NEXT"
                  color: ThemeBridge.tint
                  font.pixelSize: 9
                  font.bold: true
                  font.letterSpacing: 0.8
                }
                Text {
                  width: parent.width
                  text: root.upNextInfo.title || ""
                  color: ThemeBridge.text
                  font.pixelSize: 12
                  font.weight: Font.DemiBold
                  elide: Text.ElideRight
                }
                Text {
                  width: parent.width
                  visible: text !== ""
                  text: root.upNextInfo.artist || ""
                  color: ThemeBridge.textDim
                  font.pixelSize: 10
                  elide: Text.ElideRight
                }
              }
            }
          }

          Item {
            width: parent.width
            height: SongListModel.count === 0 ? 76 : Math.min(listPopup.listMaxHeight, songList.contentHeight) + 12

            ListView {
              id: songList
              anchors.fill: parent
              anchors.margins: 6
              visible: SongListModel.count > 0
              clip: true
              model: SongListModel
              boundsBehavior: Flickable.StopAtBounds
              ScrollBar.vertical: RScrollBar {}
              SmoothWheel { flickable: songList }

              delegate: Rectangle {
                id: songItem
                required property int index
                required property string itemId
                required property string path
                required property string title
                required property string artist
                required property int duration
                required property bool hasCover
                required property bool missing
                readonly property bool current: MusicPlayer.currentItemId !== "" && MusicPlayer.currentItemId === itemId
                width: songList.width
                height: 50
                radius: ThemeBridge.radiusSmall
                color: rowArea.containsMouse ? Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.08)
                       : current ? Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.16)
                       : "transparent"
                opacity: missing ? 0.45 : 1

                CoverImage {
                  anchors.left: parent.left
                  anchors.leftMargin: 8
                  anchors.verticalCenter: parent.verticalCenter
                  width: 36
                  height: 36
                  radius: ThemeBridge.radiusSmall
                  url: songItem.hasCover && songItem.path !== ""
                       ? "image://rancha-songcover/" + encodeURIComponent(songItem.path) : ""
                  pixelSize: 108
                  iconSize: 16
                }

                Text {
                  anchors.left: parent.left
                  anchors.leftMargin: 54
                  anchors.right: rowTime.left
                  anchors.rightMargin: 8
                  anchors.verticalCenter: parent.verticalCenter
                  anchors.verticalCenterOffset: songItem.artist !== "" ? -7 : 0
                  text: songItem.title
                  color: songItem.current ? ThemeBridge.tint : ThemeBridge.text
                  font.pixelSize: 13
                  font.weight: songItem.current ? Font.DemiBold : Font.Normal
                  elide: Text.ElideRight
                }
                Text {
                  anchors.left: parent.left
                  anchors.leftMargin: 54
                  anchors.right: rowTime.left
                  anchors.rightMargin: 8
                  anchors.verticalCenter: parent.verticalCenter
                  anchors.verticalCenterOffset: 8
                  visible: text !== ""
                  text: songItem.artist
                  color: ThemeBridge.textDim
                  font.pixelSize: 11
                  elide: Text.ElideRight
                }
                Text {
                  id: rowTime
                  anchors.right: parent.right
                  anchors.rightMargin: 10
                  anchors.verticalCenter: parent.verticalCenter
                  text: songItem.duration > 0 ? MusicPlayer.formatTime(songItem.duration) : ""
                  color: ThemeBridge.textDim
                  font.pixelSize: 11
                }

                MouseArea {
                  id: rowArea
                  anchors.fill: parent
                  hoverEnabled: true
                  acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
                  enabled: !songItem.missing
                  cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                  onClicked: (mouse) => {
                    if (mouse.button === Qt.MiddleButton) {
                      MusicPlayer.enqueue([SongListModel.songById(songItem.itemId)])
                      return
                    }
                    if (mouse.button === Qt.RightButton) {
                      songMenu.songId = songItem.itemId
                      songMenu.songIndex = songItem.index
                      songMenu.popup()
                      return
                    }
                    root.playSong(songItem.itemId, songItem.index)
                  }
                }
              }
            }

            Text {
              anchors.centerIn: parent
              visible: SongListModel.count === 0
              text: "No songs here yet"
              color: ThemeBridge.textDim
              font.pixelSize: 13
            }
          }
        }
      }

      // ---- panel 2: the small controller (seek, transport, favorite, volume)
      Rectangle {
        id: controllerPanel
        width: parent.width
        implicitHeight: controllerCol.implicitHeight + 24
        radius: 14
        color: ThemeBridge.surface
        border.width: 1
        border.color: ThemeBridge.glassBorder

        WheelHandler { onWheel: (event) => root.stepVolume(event.angleDelta.y) }

        Column {
          id: controllerCol
          x: 12
          y: 12
          width: parent.width - 24
          spacing: 8

          RowLayout {
            width: parent.width
            spacing: 8
            RSlider {
              id: miniSeek
              Layout.fillWidth: true
              from: 0
              to: Math.max(1, MusicPlayer.duration)
              enabled: MusicPlayer.loaded && MusicPlayer.duration > 0
              property real heldAt: -1
              Binding on value {
                when: !miniSeek.pressed && miniSeek.heldAt < 0
                value: MusicPlayer.position
                restoreMode: Binding.RestoreNone
              }
              onPressedChanged: {
                if (pressed) return
                heldAt = value
                MusicPlayer.seek(value)
                miniSeekHold.restart()
              }
              Timer { id: miniSeekHold; interval: 450; onTriggered: miniSeek.heldAt = -1 }
            }
            Text {
              Layout.preferredWidth: 82
              horizontalAlignment: Text.AlignRight
              text: MusicPlayer.formatTime(miniSeek.pressed ? miniSeek.value : MusicPlayer.position)
                    + " / " + MusicPlayer.formatTime(MusicPlayer.duration)
              color: ThemeBridge.textDim
              font.pixelSize: 11
            }
          }

          Item {
            width: parent.width
            height: 36
            Row {
              anchors.centerIn: parent
              spacing: 4
              PillButton {
                iconName: "shuffle"
                active: MusicPlayer.shuffle
                buttonSize: 30
                needsSong: false
                tip: MusicPlayer.shuffle ? "Shuffle: on" : "Shuffle: off"
                onClicked: MusicPlayer.shuffle = !MusicPlayer.shuffle
              }
              PillButton { iconName: "prev"; buttonSize: 30; tip: "Previous"; onClicked: MusicPlayer.previous() }
              PillButton {
                iconName: MusicPlayer.playing ? "pause" : "play"
                primary: true
                buttonSize: 36
                tip: MusicPlayer.playing ? "Pause" : "Play"
                onClicked: MusicPlayer.togglePause()
              }
              PillButton { iconName: "next"; buttonSize: 30; tip: "Next"; onClicked: MusicPlayer.next() }
              PillButton {
                iconName: "repeat"
                active: MusicPlayer.repeat !== "off"
                badge: MusicPlayer.repeat === "one" ? "1" : ""
                buttonSize: 30
                needsSong: false
                tip: MusicPlayer.repeat === "off" ? "Repeat: off"
                     : MusicPlayer.repeat === "all" ? "Repeat: all" : "Repeat: this song"
                onClicked: MusicPlayer.repeat = MusicPlayer.repeat === "off" ? "all"
                            : MusicPlayer.repeat === "all" ? "one" : "off"
              }
            }
            PillButton {
              anchors.right: parent.right
              anchors.verticalCenter: parent.verticalCenter
              iconName: "star"
              active: root.currentRating > 0
              buttonSize: 28
              tip: root.currentRating > 0 ? "Favorite (" + root.currentRating + "★) — click to clear"
                                          : "Mark as favorite (5★)"
              onClicked: root.toggleCurrentRating()
            }
          }

          RowLayout {
            width: parent.width
            spacing: 6
            PillButton {
              iconName: MusicPlayer.muted || MusicPlayer.volume === 0 ? "mute" : "volume"
              buttonSize: 26
              needsSong: false
              tip: MusicPlayer.muted ? "Unmute" : "Mute"
              onClicked: MusicPlayer.muted = !MusicPlayer.muted
            }
            RSlider {
              Layout.fillWidth: true
              from: 0
              to: 100
              stepSize: 1
              value: MusicPlayer.volume
              onMoved: MusicPlayer.volume = Math.round(value)
              // The wheel over the volume slider itself steps the volume (and stops the controller panel
              // handler from stepping it a second time).
              WheelHandler {
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                onWheel: (event) => {
                  root.stepVolume(event.angleDelta.y)
                  event.accepted = true
                }
              }
            }
            Text {
              Layout.preferredWidth: 30
              horizontalAlignment: Text.AlignRight
              text: Math.round(MusicPlayer.volume) + "%"
              color: ThemeBridge.textDim
              font.pixelSize: 11
            }
          }
        }
      }
    }
  }

  // Right-click menu of a song in the mini player's list.
  RMenu {
    id: songMenu
    property string songId: ""
    property int songIndex: -1
    readonly property var song: songId !== "" ? SongListModel.songById(songId) : ({})
    RMenuItem { text: "Play"; onTriggered: root.playSong(songMenu.songId, songMenu.songIndex) }
    RMenuItem { text: "Play next"; enabled: !!songMenu.song.path; onTriggered: MusicPlayer.enqueueNext([songMenu.song]) }
    RMenuItem { text: "Add to queue"; hint: "Middle click"; enabled: !!songMenu.song.path; onTriggered: MusicPlayer.enqueue([songMenu.song]) }
    RMenuSeparator {}
    RMenu {
      id: addToMenu
      title: "Add to playlist"
      RMenuItem { text: "New playlist…"; onTriggered: PlaylistModel.create("", [songMenu.songId]) }
      RMenuSeparator {}
      Instantiator {
        model: PlaylistModel
        delegate: RMenuItem {
          required property string playlistId
          required property string name
          text: name
          showCheck: true
          on: {
            PlaylistModel.revision
            return songMenu.songId !== "" && PlaylistModel.hasAll(playlistId, [songMenu.songId])
          }
          onTriggered: PlaylistModel.toggleSongs(playlistId, [songMenu.songId])
        }
        onObjectAdded: (index, object) => addToMenu.insertItem(index + 2, object)
        onObjectRemoved: (index, object) => addToMenu.removeItem(object)
      }
    }
    RMenuSeparator {}
    RMenuItem { text: "Go to song in Music page"; enabled: songMenu.songId !== ""; onTriggered: root.goToSong(songMenu.songId) }
  }
}
