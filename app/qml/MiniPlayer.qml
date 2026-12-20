import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import QtQuick.Layouts
import Rancha

// The mini player: a small pill in the top bar, left of the window buttons, that stays in reach everywhere while
// it is on (every page, Settings, the reader, a game's screen and Big Picture). It shows the cover, the song,
// a seek bar and the transport (shuffle, previous, play/pause, next, repeat); clicking the cover or the title
// opens a small list of the songs of the open playlist to pick one. The "Mini player" button at the bottom of
// the Music page turns it on and off.
Item {
  id: root
  property bool open: false
  visible: open
  implicitWidth: open ? pill.width : 0
  implicitHeight: open ? pill.height : 0

  readonly property string coverUrl: MusicPlayer.hasCover && MusicPlayer.currentPath !== ""
      ? "image://rancha-songcover/" + encodeURIComponent(MusicPlayer.currentPath) + "#" + MusicPlayer.coverVersion : ""

  function toggleList() {
    if (listPopup.opened) { listPopup.close(); return }
    // show the whole open playlist in the list, not a narrowed search left over from the Music page
    if (SongListModel.query !== "") SongListModel.query = ""
    const ov = Overlay.overlay
    if (!ov) return
    const p = pill.mapToItem(ov, 0, 0)
    listPopup.x = Math.max(8, Math.min(ov.width - listPopup.width - 8, p.x + pill.width - listPopup.width))
    listPopup.y = Math.min(ov.height - listPopup.height - 8, p.y + pill.height + 6)
    listPopup.open()
  }

  onOpenChanged: if (!open) listPopup.close()

  Rectangle {
    id: pill
    width: pillRow.implicitWidth + 18
    height: 44
    radius: height / 2
    color: ThemeBridge.surface
    border.width: 1.5
    border.color: ThemeBridge.accentColor

    // the thin progress line along the bottom of the pill: click or drag it to seek
    Item {
      id: progress
      anchors.left: parent.left
      anchors.right: parent.right
      anchors.bottom: parent.bottom
      anchors.leftMargin: 18
      anchors.rightMargin: 18
      anchors.bottomMargin: 3
      height: 8
      visible: MusicPlayer.loaded && MusicPlayer.duration > 0
      property real heldValue: -1
      readonly property real shown: heldValue >= 0 ? heldValue : MusicPlayer.position
      readonly property real ratio: MusicPlayer.duration > 0 ? Math.max(0, Math.min(1, shown / MusicPlayer.duration)) : 0

      Rectangle {
        anchors.bottom: parent.bottom
        width: parent.width
        height: 2.5
        radius: height / 2
        color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.16)
      }
      Rectangle {
        anchors.bottom: parent.bottom
        width: parent.width * progress.ratio
        height: 2.5
        radius: height / 2
        color: ThemeBridge.accentColor
      }
      MouseArea {
        anchors.fill: parent
        hoverEnabled: true
        enabled: MusicPlayer.loaded && MusicPlayer.duration > 0
        cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
        function seekAt(x) {
          const value = Math.max(0, Math.min(1, x / width)) * MusicPlayer.duration
          progress.heldValue = value
          MusicPlayer.seek(value)
        }
        onPressed: (mouse) => { seekAt(mouse.x); holdTimer.restart() }
        onPositionChanged: (mouse) => { if (pressed) { seekAt(mouse.x); holdTimer.restart() } }
        onReleased: holdTimer.restart()
      }
      Timer { id: holdTimer; interval: 450; onTriggered: progress.heldValue = -1 }
    }

    Row {
      id: pillRow
      anchors.centerIn: parent
      spacing: 3

      Item {  // cover + title: click to open the song list
        id: head
        width: cover.width + 6 + titleText.width
        height: 30

        CoverImage {
          id: cover
          anchors.left: parent.left
          anchors.verticalCenter: parent.verticalCenter
          width: 30
          height: 30
          radius: 15
          url: root.coverUrl
          pixelSize: 90
          iconSize: 16
        }
        Text {
          id: titleText
          anchors.verticalCenter: parent.verticalCenter
          x: cover.width + 6
          width: Math.min(implicitWidth, 100)
          text: MusicPlayer.title !== "" ? MusicPlayer.title : "Nothing playing"
          color: ThemeBridge.text
          font.pixelSize: 13
          font.family: ThemeBridge.fontBold
          font.weight: Font.DemiBold
          elide: Text.ElideRight
        }
        Rectangle {
          anchors.fill: parent
          radius: 15
          color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, headArea.containsMouse ? 0.06 : 0)
        }
        MouseArea {
          id: headArea
          anchors.fill: parent
          hoverEnabled: true
          cursorShape: Qt.PointingHandCursor
          onClicked: root.toggleList()
        }
        RToolTip { shown: headArea.containsMouse; text: "Open the song list"; delay: 700 }
      }

      PillButton {
        iconName: "shuffle"
        active: MusicPlayer.shuffle
        needsSong: false
        tip: MusicPlayer.shuffle ? "Shuffle: on" : "Shuffle: off"
        onClicked: MusicPlayer.shuffle = !MusicPlayer.shuffle
      }
      PillButton { iconName: "prev"; tip: "Previous"; onClicked: MusicPlayer.previous() }
      PillButton {
        iconName: MusicPlayer.playing ? "pause" : "play"
        primary: true
        tip: MusicPlayer.playing ? "Pause" : "Play"
        onClicked: MusicPlayer.togglePause()
      }
      PillButton { iconName: "next"; tip: "Next"; onClicked: MusicPlayer.next() }
      PillButton {
        iconName: "repeat"
        active: MusicPlayer.repeat !== "off"
        badge: MusicPlayer.repeat === "one" ? "1" : ""
        needsSong: false
        tip: MusicPlayer.repeat === "off" ? "Repeat: off"
             : MusicPlayer.repeat === "all" ? "Repeat: all" : "Repeat: this song"
        onClicked: MusicPlayer.repeat = MusicPlayer.repeat === "off" ? "all"
                    : MusicPlayer.repeat === "all" ? "one" : "off"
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
    signal clicked
    width: 28
    height: 28
    enabled: needsSong ? MusicPlayer.loaded : true
    opacity: enabled ? 1 : 0.4

    Rectangle {
      anchors.fill: parent
      radius: width / 2
      color: btn.primary
             ? (btnArea.containsMouse ? Qt.lighter(ThemeBridge.accentColor, 1.1) : ThemeBridge.accentColor)
             : btnArea.containsMouse ? Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.14)
             : "transparent"
    }
    Icon {
      anchors.centerIn: parent
      name: btn.iconName
      size: 14
      lineWidth: 2.2
      color: btn.primary ? "white" : btn.active ? ThemeBridge.accentColor : ThemeBridge.text
    }
    Text {
      visible: btn.badge !== ""
      text: btn.badge
      anchors.right: parent.right
      anchors.top: parent.top
      anchors.rightMargin: 1
      anchors.topMargin: 0
      color: ThemeBridge.accentColor
      font.pixelSize: 9
      font.bold: true
    }
    MouseArea {
      id: btnArea
      anchors.fill: parent
      hoverEnabled: true
      cursorShape: Qt.PointingHandCursor
      onClicked: { SoundBridge.play("tap"); btn.clicked() }
    }
    RToolTip { shown: btn.tip !== "" && btnArea.containsMouse; text: btn.tip; delay: 600 }
  }

  // A rounded cover picture: the image is masked with a rounded shape (a plain clip is always square).
  component CoverImage: Item {
    id: coverRoot
    property string url: ""
    property real radius: 8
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

  // ---- the small song list under the pill
  Popup {
    id: listPopup
    parent: Overlay.overlay
    padding: 0
    width: 340
    height: contentCol.implicitHeight
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    onAboutToShow: SoundBridge.play("open")
    onAboutToHide: SoundBridge.play("close")
    transformOrigin: Popup.TopRight

    background: Rectangle {
      radius: 12
      color: ThemeBridge.surface
      border.width: 1
      border.color: ThemeBridge.glassBorder
      layer.enabled: true
      layer.effect: MultiEffect {
        shadowEnabled: true
        shadowVerticalOffset: 18
        shadowBlur: 1.0
        blurMax: 44
        shadowColor: Qt.rgba(0, 0, 0, ThemeBridge.isDark ? 0.5 : 0.22)
      }
    }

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
      width: 340

      Rectangle {
        width: parent.width
        height: 42
        color: "transparent"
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

      Item {
        width: parent.width
        height: SongListModel.count === 0 ? 76 : Math.min(336, songList.contentHeight) + 12

        ListView {
          id: songList
          anchors.fill: parent
          anchors.margins: 6
          visible: SongListModel.count > 0
          clip: true
          model: SongListModel
          boundsBehavior: Flickable.StopAtBounds
          ScrollBar.vertical: RScrollBar {}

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
            radius: 8
            color: rowArea.containsMouse ? Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.08)
                   : current ? Qt.rgba(ThemeBridge.accentColor.r, ThemeBridge.accentColor.g, ThemeBridge.accentColor.b, 0.16)
                   : "transparent"
            opacity: missing ? 0.45 : 1

            CoverImage {
              anchors.left: parent.left
              anchors.leftMargin: 8
              anchors.verticalCenter: parent.verticalCenter
              width: 36
              height: 36
              radius: 8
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
              color: songItem.current ? ThemeBridge.accentColor : ThemeBridge.text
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
              enabled: !songItem.missing
              cursorShape: Qt.PointingHandCursor
              onClicked: {
                if (songItem.itemId !== MusicPlayer.currentItemId || !MusicPlayer.loaded) {
                  SoundBridge.play("tap")
                  MusicPlayer.playList(SongListModel.allShown(), songItem.index)
                }
                listPopup.close()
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
}
