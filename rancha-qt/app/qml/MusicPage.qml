import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Rancha

// THE MUSIC PAGE (R11). The layout takes ideas from Tauon Music Box (no code or design files taken):
//   top     playlist tabs ("Library" + the user's playlists), drop songs on a tab to add them, Add folder / songs
//   left    the play queue (index based, the same song may be in it more than once)
//   middle  the song list: sortable, resizable columns; right-click a header to show / hide columns
//   right   the cover, title and artist of the playing song, and the lyrics (synced, word by word)
//   bottom  transport, seek, volume, lyrics toggle, mini player
// The three panes are a SplitView, so their widths can be dragged.
Item {
  id: page
  signal addFolderRequested
  signal addFilesRequested

  property bool showLyrics: true
  // Lyric display mode per song (plain | line | word). A mode the song's lyrics do not have falls back to the
  // next simpler one, and its button is greyed out.
  property var lyricModes: ({})
  readonly property string lyricKey: MusicPlayer.currentItemId || MusicPlayer.currentPath
  readonly property string lyricMode: {
    const want = lyricModes[lyricKey] || "word"
    if (want === "word" && LyricsBridge.wordSynced) return "word"
    if (want !== "plain" && LyricsBridge.synced) return "line"
    return "plain"
  }
  readonly property bool lyricTimed: lyricMode !== "plain"
  function setLyricMode(mode) {
    const o = Object.assign({}, lyricModes)
    o[lyricKey] = mode
    lyricModes = o
  }
  function wordHtml(words, upTo) {
    const esc = s => String(s).trim().replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
    return words.map((w, i) => "<font color=\"" + (i <= upTo ? ThemeBridge.accentColor : ThemeBridge.text) + "\">"
                     + esc(w.text) + "</font>").join(" ")
  }
  property var selection: []      // rows of SongListModel
  property int anchorRow: -1      // Shift+click starts here
  property var liveWidths: ({})   // column -> px while a header edge is dragged

  readonly property color tint: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.07)
  readonly property color accentSoft: Qt.rgba(ThemeBridge.accentColor.r, ThemeBridge.accentColor.g, ThemeBridge.accentColor.b, 0.22)
  readonly property string coverUrl: MusicPlayer.hasCover && MusicPlayer.currentPath !== ""
      ? "image://rancha-songcover/" + encodeURIComponent(MusicPlayer.currentPath) + "#" + MusicPlayer.coverVersion : ""

  function colWidth(id) {
    if (page.liveWidths[id] !== undefined) return page.liveWidths[id]
    return SongListModel.columnWidths[id] || 120
  }
  readonly property real rowWidth: {
    let w = 0
    for (const c of SongListModel.columns) w += colWidth(c)
    return w
  }
  function isSelected(row) { return page.selection.indexOf(row) >= 0 }
  function selectedSongs() { return SongListModel.songsAt(page.selection.slice().sort((a, b) => a - b)) }
  function selectedIds() { return selectedSongs().map(s => s.itemId) }
  function clickRow(row, modifiers) {
    if ((modifiers & Qt.ShiftModifier) && page.anchorRow >= 0) {
      const out = []
      for (let r = Math.min(page.anchorRow, row); r <= Math.max(page.anchorRow, row); ++r) out.push(r)
      page.selection = out
    } else if (modifiers & Qt.ControlModifier) {
      const out = page.selection.slice()
      const i = out.indexOf(row)
      if (i >= 0) out.splice(i, 1); else out.push(row)
      page.selection = out
      page.anchorRow = row
    } else {
      page.selection = [row]
      page.anchorRow = row
    }
  }
  function playFrom(row) { MusicPlayer.playList(SongListModel.allShown(), Math.max(0, row)) }
  function editTags(songs) {
    if (songs.length === 0) return
    tagEditor.start(songs)
    if (!tagEditor.opened) tagEditor.open()
  }
  function editLyrics(song) {
    if (song && song.path && song.path !== LyricsBridge.path) LyricsBridge.load(song)
    lyricEditor.start()
  }
  function showPlaylist() {
    const id = PlaylistModel.currentId
    SongListModel.showPlaylist(id, id === "" ? [] : PlaylistModel.songsOf(id))
  }
  function tabIndex(id) { return PlaylistModel.all().findIndex(p => p.id === id) }

  Component.onCompleted: { showPlaylist(); LyricsBridge.loadCurrent() }
  Connections {
    target: PlaylistModel
    function onCurrentChanged() { page.selection = []; page.showPlaylist() }
  }
  Connections {
    target: SongListModel
    function onViewChanged() { page.selection = page.selection.filter(r => r < SongListModel.count) }
  }
  Connections {
    target: MusicPlayer
    function onCurrentChanged() { LyricsBridge.loadCurrent() }
    function onPositionChanged() { LyricsBridge.setPosition(MusicPlayer.position) }
  }

  Shortcut {
    sequence: "Space"
    enabled: page.visible && !(page.Window.activeFocusItem instanceof TextInput)
             && !(page.Window.activeFocusItem instanceof TextEdit) && !tagEditor.opened && !lyricEditor.opened
    onActivated: MusicPlayer.togglePause()
  }

  TagEditorDialog {
    id: tagEditor
    onSaved: (ids) => { for (const i of ids) SongListModel.refreshSong(i); MusicPlayer.refreshCurrentInfo() }
  }
  LyricEditorDialog { id: lyricEditor; onClosed: LyricsBridge.loadCurrent() }
  MiniPlayer { id: miniPlayer }

  // The songs being dragged (onto a playlist tab or the queue). Internal drag: only this page takes it.
  Rectangle {
    id: dragProxy
    property var songs: []
    visible: Drag.active
    z: 100
    width: dragLabel.implicitWidth + 24
    height: 30
    radius: 15
    color: ThemeBridge.accentColor
    Drag.keys: ["rancha/songs"]
    Drag.hotSpot.x: 12
    Drag.hotSpot.y: 15
    Text {
      id: dragLabel
      anchors.centerIn: parent
      color: "white"
      font.pixelSize: 13
      text: dragProxy.songs.length === 1 ? dragProxy.songs[0].title : dragProxy.songs.length + " songs"
    }
  }

  ColumnLayout {
    anchors.fill: parent
    spacing: 0

    // ===== playlist tabs =====
    RowLayout {
      Layout.fillWidth: true
      Layout.leftMargin: 16
      Layout.rightMargin: 16
      Layout.topMargin: 10
      Layout.bottomMargin: 8
      spacing: 6

      Flickable {
        Layout.fillWidth: true
        implicitHeight: 34
        contentWidth: tabRow.implicitWidth
        clip: true
        flickableDirection: Flickable.HorizontalFlick
        boundsBehavior: Flickable.StopAtBounds
        Row {
          id: tabRow
          spacing: 6
          MusicPlaylistTab { tabId: ""; label: "Library"; count: SongListModel.totalCount }
          Repeater {
            model: PlaylistModel
            delegate: MusicPlaylistTab {
              required property string playlistId
              required property string name
              required property int songCount
              tabId: playlistId
              label: name
              count: songCount
              onMenuRequested: { tabMenu.tabId = playlistId; tabMenu.tabName = name; tabMenu.popup() }
              onRenameRequested: renameDialog.ask(playlistId, name)
            }
          }
        }
      }
      RButton { icon: "plus"; text: "Playlist"; small: true; tip: "New playlist"; onClicked: PlaylistModel.select(PlaylistModel.create("")) }
      RButton { icon: "folder"; text: "Add folder"; small: true; onClicked: page.addFolderRequested() }
      RButton { icon: "note"; text: "Add songs"; small: true; onClicked: page.addFilesRequested() }
    }

    Rectangle {  // no libmpv, or a playback error: the page still shows the library
      Layout.fillWidth: true
      Layout.leftMargin: 16
      Layout.rightMargin: 16
      visible: !MusicPlayer.available || MusicPlayer.error !== ""
      implicitHeight: warn.implicitHeight + 16
      radius: ThemeBridge.radiusSmall
      color: Qt.rgba(1, 0.48, 0.48, 0.16)
      Text {
        id: warn
        anchors.fill: parent
        anchors.margins: 8
        wrapMode: Text.Wrap
        color: ThemeBridge.text
        font.pixelSize: 13
        text: !MusicPlayer.available ? "Playback needs libmpv (on Arch: sudo pacman -S mpv). The library still works."
                                     : MusicPlayer.error
      }
    }

    SplitView {
      id: split
      Layout.fillWidth: true
      Layout.fillHeight: true
      orientation: Qt.Horizontal
      handle: Rectangle {
        implicitWidth: 10
        color: SplitHandle.pressed || SplitHandle.hovered ? page.accentSoft : "transparent"
        // a thin line in the middle and a resize cursor, so the pane edges are easy to find and grab
        Rectangle { anchors.centerIn: parent; width: parent.SplitHandle.pressed || parent.SplitHandle.hovered ? 2 : 1; height: parent.height; color: parent.SplitHandle.pressed || parent.SplitHandle.hovered ? ThemeBridge.accentColor : ThemeBridge.border }
        HoverHandler { cursorShape: Qt.SizeHorCursor }
      }

      // ===== left: the queue =====
      Item {
        SplitView.preferredWidth: 240
        SplitView.minimumWidth: 160
        ColumnLayout {
          anchors.fill: parent
          anchors.margins: 8
          spacing: 6
          RowLayout {
            Layout.fillWidth: true
            Icon { name: "queue"; size: 18; color: ThemeBridge.textDim }
            Text {
              Layout.fillWidth: true
              text: "Queue" + (MusicPlayer.queue.length ? "  •  " + MusicPlayer.queue.length : "")
              color: ThemeBridge.text
              font.family: ThemeBridge.fontBold
              font.weight: Font.DemiBold
              font.pixelSize: 15
            }
            RButton { icon: "trash"; small: true; tip: "Clear the queue"; visible: MusicPlayer.queue.length > 0; onClicked: MusicPlayer.clearQueue() }
          }
          ListView {
            id: queueView
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: MusicPlayer.queue
            ScrollBar.vertical: ScrollBar {}
            delegate: Rectangle {
              id: qRow
              required property var modelData
              required property int index
              width: queueView.width
              height: 42
              radius: ThemeBridge.radiusSmall
              color: modelData.current ? page.accentSoft : qArea.containsMouse ? page.tint : "transparent"
              Column {
                anchors.fill: parent
                anchors.leftMargin: 10
                anchors.rightMargin: 10
                anchors.topMargin: 4
                Text { width: parent.width; elide: Text.ElideRight; text: qRow.modelData.title; color: ThemeBridge.text; font.pixelSize: 13 }
                Text { width: parent.width; elide: Text.ElideRight; text: qRow.modelData.artist; color: ThemeBridge.textDim; font.pixelSize: 12 }
              }
              MouseArea {
                id: qArea
                anchors.fill: parent
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
                onDoubleClicked: MusicPlayer.playAt(qRow.index)
                onClicked: (mouse) => {
                  if (mouse.button === Qt.MiddleButton) MusicPlayer.removeAt(qRow.index)
                  else if (mouse.button === Qt.RightButton) { queueMenu.row = qRow.index; queueMenu.popup() }
                }
              }
            }
            Text {
              anchors.centerIn: parent
              width: parent.width - 20
              visible: queueView.count === 0
              horizontalAlignment: Text.AlignHCenter
              wrapMode: Text.Wrap
              color: ThemeBridge.textDim
              font.pixelSize: 13
              text: "Middle-click a song, or drop songs here, to queue them."
            }
            DropArea {
              id: queueDrop
              anchors.fill: parent
              keys: ["rancha/songs"]
              onDropped: (drop) => {
                const songs = drop.source && drop.source.songs ? drop.source.songs : []
                if (songs.length) MusicPlayer.enqueue(songs)
                drop.accept()
              }
              Rectangle {
                anchors.fill: parent
                radius: ThemeBridge.radiusSmall
                color: "transparent"
                border.width: 2
                border.color: ThemeBridge.accentColor
                visible: queueDrop.containsDrag
              }
            }
          }
        }
        RMenu {
          id: queueMenu
          property int row: -1
          RMenuItem { text: "Play"; onTriggered: MusicPlayer.playAt(queueMenu.row) }
          RMenuItem { text: "Move up"; enabled: queueMenu.row > 0; onTriggered: MusicPlayer.moveEntry(queueMenu.row, queueMenu.row - 1) }
          RMenuItem { text: "Move down"; enabled: queueMenu.row < MusicPlayer.queue.length - 1; onTriggered: MusicPlayer.moveEntry(queueMenu.row, queueMenu.row + 1) }
          RMenuSeparator {}
          RMenuItem { text: "Remove"; hint: "Middle click"; danger: true; onTriggered: MusicPlayer.removeAt(queueMenu.row) }
        }
      }

      // ===== middle: the song list =====
      Item {
        SplitView.fillWidth: true
        SplitView.minimumWidth: 320
        ColumnLayout {
          anchors.fill: parent
          anchors.margins: 8
          spacing: 6
          RowLayout {
            Layout.fillWidth: true
            Text {
              Layout.fillWidth: true
              elide: Text.ElideRight
              text: (PlaylistModel.currentId === "" ? "Library" : PlaylistModel.currentName) + "  •  " + SongListModel.count
                    + (SongListModel.count === 1 ? " song" : " songs")
              color: ThemeBridge.text
              font.family: ThemeBridge.fontBold
              font.weight: Font.DemiBold
              font.pixelSize: 15
            }
            RTextField {
              Layout.preferredWidth: 220
              placeholderText: "Search title, artist, album…"
              text: SongListModel.query
              onTextChanged: if (text !== SongListModel.query) SongListModel.query = text
            }
          }
          Text {
            visible: SongListModel.error !== ""
            text: SongListModel.error
            color: "#ff7b7b"
            font.pixelSize: 13
          }

          ListView {
            id: songView
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: SongListModel
            contentWidth: Math.max(width, page.rowWidth)
            flickableDirection: Flickable.AutoFlickIfNeeded
            boundsBehavior: Flickable.StopAtBounds
            headerPositioning: ListView.OverlayHeader
            ScrollBar.vertical: ScrollBar {}
            ScrollBar.horizontal: ScrollBar {}

            header: Rectangle {
              z: 3
              width: Math.max(songView.width, page.rowWidth)
              height: 32
              color: ThemeBridge.surface
              Row {
                height: parent.height
                Repeater {
                  model: SongListModel.columns
                  delegate: Item {
                    id: head
                    required property string modelData
                    required property int index
                    z: 100 - index  // the grip reaches into the next column, so earlier columns sit on top
                    width: page.colWidth(modelData)
                    height: 32
                    Text {
                      anchors.verticalCenter: parent.verticalCenter
                      x: 10
                      width: parent.width - 28
                      elide: Text.ElideRight
                      text: SongListModel.columnName(head.modelData)
                      color: SongListModel.sortColumn === head.modelData ? ThemeBridge.text : ThemeBridge.textDim
                      font.pixelSize: 12
                      font.weight: Font.DemiBold
                    }
                    Icon {
                      visible: SongListModel.sortColumn === head.modelData
                      anchors.right: parent.right
                      anchors.rightMargin: 10
                      anchors.verticalCenter: parent.verticalCenter
                      name: "chevDown"
                      size: 12
                      color: ThemeBridge.text
                      rotation: SongListModel.sortDesc ? 0 : 180
                    }
                    MouseArea {
                      anchors.fill: parent
                      acceptedButtons: Qt.LeftButton | Qt.RightButton
                      onClicked: (mouse) => {
                        if (mouse.button === Qt.RightButton) columnMenu.popup()
                        else SongListModel.sortBy(head.modelData)
                      }
                    }
                    MouseArea {  // drag the right edge to resize the column (a wide grip on both sides of the line)
                      id: grip
                      width: 14
                      height: parent.height
                      x: parent.width - width / 2
                      z: 5
                      hoverEnabled: true
                      preventStealing: true
                      cursorShape: Qt.SizeHorCursor
                      property real startX: 0
                      property real startW: 0
                      onPressed: (mouse) => { startX = mapToItem(page, mouse.x, 0).x; startW = head.width }
                      onPositionChanged: (mouse) => {
                        if (!grip.pressed) return  // hover also moves; only a held grip resizes
                        const w = Math.max(40, Math.round(startW + mapToItem(page, mouse.x, 0).x - startX))
                        const lw = Object.assign({}, page.liveWidths)
                        lw[head.modelData] = w
                        page.liveWidths = lw
                      }
                      onReleased: {
                        SongListModel.setColumnWidth(head.modelData, page.colWidth(head.modelData))
                        const lw = Object.assign({}, page.liveWidths)
                        delete lw[head.modelData]
                        page.liveWidths = lw
                      }
                    }
                    Rectangle {
                      anchors.right: parent.right
                      anchors.verticalCenter: parent.verticalCenter
                      width: grip.containsMouse || grip.pressed ? 2 : 1
                      height: grip.containsMouse || grip.pressed ? parent.height - 6 : 16
                      color: grip.containsMouse || grip.pressed ? ThemeBridge.accentColor : ThemeBridge.border
                      Behavior on height { NumberAnimation { duration: 120 } }
                    }
                  }
                }
              }
              Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: ThemeBridge.border }
            }

            delegate: Rectangle {
              id: songRow
              required property int index
              required property string itemId
              required property string path
              required property var cells
              required property bool hasCover
              required property bool missing
              readonly property bool playing: MusicPlayer.currentItemId !== "" && MusicPlayer.currentItemId === itemId
              width: Math.max(songView.width, page.rowWidth)
              height: SettingsBridge.musicRowHeight
              color: page.isSelected(index) ? page.accentSoft : rowArea.containsMouse ? page.tint
                     : SettingsBridge.musicRowStripes && index % 2 ? Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.025) : "transparent"
              opacity: missing ? 0.45 : 1
              Row {
                height: parent.height
                Repeater {
                  model: songRow.cells
                  delegate: Item {
                    id: cell
                    required property string modelData
                    required property int index
                    readonly property string column: SongListModel.columns[index] || ""
                    width: page.colWidth(column)
                    height: songRow.height
                    clip: true
                    Image {
                      visible: cell.column === "cover"
                      anchors.centerIn: parent
                      width: songRow.height - 8
                      height: songRow.height - 8
                      sourceSize.width: (songRow.height - 8) * 2
                      sourceSize.height: (songRow.height - 8) * 2
                      asynchronous: true
                      source: visible && songRow.hasCover ? "image://rancha-songcover/" + encodeURIComponent(songRow.path) : ""
                    }
                    Text {
                      visible: cell.column !== "cover"
                      anchors.verticalCenter: parent.verticalCenter
                      x: 10
                      width: parent.width - 16
                      elide: Text.ElideRight
                      text: cell.modelData
                      color: songRow.playing ? ThemeBridge.accentColor
                             : cell.column === "title" ? ThemeBridge.text : ThemeBridge.textDim
                      font.pixelSize: 13
                      font.weight: songRow.playing && cell.column === "title" ? Font.DemiBold : Font.Normal
                    }
                  }
                }
              }
              MouseArea {
                id: rowArea
                anchors.fill: parent
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
                drag.target: dragProxy
                drag.threshold: 12
                onPressed: (mouse) => {
                  if (mouse.button === Qt.LeftButton && !page.isSelected(songRow.index)
                      && !(mouse.modifiers & (Qt.ControlModifier | Qt.ShiftModifier)))
                    page.clickRow(songRow.index, 0)
                  const p = mapToItem(page, mouse.x, mouse.y)
                  dragProxy.x = p.x - 12
                  dragProxy.y = p.y - 15
                }
                onClicked: (mouse) => {
                  if (mouse.button === Qt.MiddleButton) { MusicPlayer.enqueue([SongListModel.songAt(songRow.index)]); return }
                  if (mouse.button === Qt.RightButton) {
                    if (!page.isSelected(songRow.index)) page.clickRow(songRow.index, 0)
                    songMenu.popup()
                    return
                  }
                  page.clickRow(songRow.index, mouse.modifiers)
                }
                onDoubleClicked: (mouse) => { if (mouse.button === Qt.LeftButton) page.playFrom(songRow.index) }
                drag.onActiveChanged: {
                  if (drag.active) dragProxy.songs = page.selectedSongs()
                  dragProxy.Drag.active = drag.active
                  if (!drag.active) dragProxy.Drag.drop()
                }
              }
            }

            Text {
              anchors.centerIn: parent
              visible: songView.count === 0
              width: parent.width - 40
              horizontalAlignment: Text.AlignHCenter
              wrapMode: Text.Wrap
              color: ThemeBridge.textDim
              font.pixelSize: 14
              text: SongListModel.query !== "" ? "No song matches the search."
                    : PlaylistModel.currentId !== "" ? "This playlist is empty. Drag songs from the Library onto its tab."
                    : "No songs yet. Add a folder, or drop music files on the window."
            }
          }
        }

        RMenu {  // right-click on a header: show or hide columns (the title always stays)
          id: columnMenu
          Instantiator {
            model: SongListModel.allColumns
            delegate: RMenuItem {
              required property var modelData
              text: modelData.name
              showCheck: true
              on: SongListModel.columns.indexOf(modelData.id) >= 0
              enabled: modelData.id !== "title"
              onTriggered: SongListModel.toggleColumn(modelData.id)
            }
            onObjectAdded: (index, object) => columnMenu.insertItem(index, object)
            onObjectRemoved: (index, object) => columnMenu.removeItem(object)
          }
          RMenuSeparator {}
          RMenuItem { text: "Edit…"; onTriggered: layoutDialog.open() }
        }
        MusicLayoutDialog { id: layoutDialog }

        RMenu {
          id: songMenu
          RMenuItem {
            text: "Play"
            onTriggered: {
              const s = page.selectedSongs()
              if (s.length > 1) MusicPlayer.playList(s, 0); else page.playFrom(page.selection[0])
            }
          }
          RMenuItem { text: "Play next"; onTriggered: MusicPlayer.enqueueNext(page.selectedSongs()) }
          RMenuItem { text: "Add to queue"; hint: "Middle click"; onTriggered: MusicPlayer.enqueue(page.selectedSongs()) }
          RMenuSeparator {}
          RMenu {
            id: addToMenu
            title: "Add to playlist"
            RMenuItem { text: "New playlist…"; onTriggered: PlaylistModel.create("", page.selectedIds()) }
            RMenuSeparator {}
            Instantiator {
              model: PlaylistModel
              delegate: RMenuItem {
                required property string playlistId
                required property string name
                text: name
                onTriggered: PlaylistModel.addSongs(playlistId, page.selectedIds())
              }
              onObjectAdded: (index, object) => addToMenu.insertItem(index + 2, object)
              onObjectRemoved: (index, object) => addToMenu.removeItem(object)
            }
          }
          RMenuItem {
            text: "Remove from playlist"
            danger: true
            enabled: PlaylistModel.currentId !== ""
            onTriggered: PlaylistModel.removeSongs(PlaylistModel.currentId, page.selectedIds())
          }
          RMenuSeparator {}
          RMenuItem { text: "Edit tags…"; onTriggered: page.editTags(page.selectedSongs()) }
          RMenuItem { text: "Edit lyrics…"; enabled: page.selection.length === 1; onTriggered: page.editLyrics(page.selectedSongs()[0]) }
          RMenuSeparator {}
          RMenu {
            id: rateMenu
            title: "Rating"
            Instantiator {
              model: [5, 4, 3, 2, 1, 0]
              delegate: RMenuItem {
                required property int modelData
                text: modelData === 0 ? "No rating" : "★".repeat(modelData)
                onTriggered: { for (const id of page.selectedIds()) SongListModel.setRating(id, modelData) }
              }
              onObjectAdded: (index, object) => rateMenu.insertItem(index, object)
              onObjectRemoved: (index, object) => rateMenu.removeItem(object)
            }
          }
        }
      }

      // ===== right: now playing + lyrics =====
      Item {
        SplitView.preferredWidth: 320
        SplitView.minimumWidth: 220
        ColumnLayout {
          anchors.fill: parent
          anchors.margins: 10
          spacing: 8
          Rectangle {
            id: coverBox
            // A square that follows the pane: as wide as the pane, but with lyrics open it leaves them room
            // (at most 45% of the pane's height), and without lyrics it leaves room for the song name.
            readonly property real side: Math.max(80, Math.min(parent.width,
                page.showLyrics ? parent.height * 0.45 : parent.height - 90))
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: side
            Layout.preferredHeight: side
            radius: ThemeBridge.radius
            color: page.tint
            clip: true
            Image {
              id: bigCover
              anchors.fill: parent
              fillMode: Image.PreserveAspectFit
              asynchronous: true
              sourceSize.width: 600
              source: page.coverUrl
            }
            Icon {
              anchors.centerIn: parent
              visible: bigCover.status !== Image.Ready
              name: "note"
              size: 56
              color: ThemeBridge.textDim
            }
          }
          Text {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
            text: MusicPlayer.loaded ? MusicPlayer.title : "Nothing playing"
            color: ThemeBridge.text
            font.family: ThemeBridge.fontBold
            font.weight: Font.DemiBold
            font.pixelSize: 17
          }
          Text {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
            visible: MusicPlayer.loaded
            text: MusicPlayer.artist + (MusicPlayer.album !== "" ? "  •  " + MusicPlayer.album : "")
            color: ThemeBridge.textDim
            font.pixelSize: 13
          }

          RowLayout {
            Layout.fillWidth: true
            visible: page.showLyrics && MusicPlayer.loaded
            Text {
              Layout.fillWidth: true
              elide: Text.ElideRight
              color: ThemeBridge.textDim
              font.pixelSize: 12
              text: LyricsBridge.status === "loading" ? "Looking for lyrics…"
                    : LyricsBridge.status === "found"
                      ? LyricsBridge.sourceName
                    : LyricsBridge.status === "instrumental" ? "Instrumental" : "No lyrics"
            }
            Row {
              spacing: 2
              visible: LyricsBridge.status === "found"
              LyricModeButton { mode: "plain"; on: page.lyricMode === "plain"; tip: "Plain text"
                                onPicked: page.setLyricMode("plain") }
              LyricModeButton { mode: "line"; on: page.lyricMode === "line"; available: LyricsBridge.synced
                                tip: LyricsBridge.synced ? "Synced by line" : "These lyrics have no line times"
                                onPicked: page.setLyricMode("line") }
              LyricModeButton { mode: "word"; on: page.lyricMode === "word"; available: LyricsBridge.wordSynced
                                tip: LyricsBridge.wordSynced ? "Synced word by word" : "These lyrics have no word times"
                                onPicked: page.setLyricMode("word") }
            }
            RButton { icon: "search"; small: true; tip: "Search the lyric sources again"; onClicked: LyricsBridge.search() }
            RButton { icon: "edit"; small: true; tip: "Edit the lyrics"; onClicked: lyricEditor.start() }
          }
          // hand nudge of the sync, for this song only: not saved, back to 0 when another song loads
          RowLayout {
            Layout.fillWidth: true
            visible: LyricsBridge.status === "found" && LyricsBridge.synced
            spacing: 4
            Text { text: "Sync"; color: ThemeBridge.textDim; font.pixelSize: 12 }
            RButton { text: "-0.1 s"; small: true; tip: "Lyrics a little later"; onClicked: LyricsBridge.nudge(-100) }
            Text {
              Layout.minimumWidth: 48
              horizontalAlignment: Text.AlignHCenter
              text: (LyricsBridge.offsetMs > 0 ? "+" : "") + (LyricsBridge.offsetMs / 1000).toFixed(1) + " s"
              color: LyricsBridge.offsetMs === 0 ? ThemeBridge.textDim : ThemeBridge.accentColor
              font.pixelSize: 12
            }
            RButton { text: "+0.1 s"; small: true; tip: "Lyrics a little sooner"; onClicked: LyricsBridge.nudge(100) }
            RButton { text: "Reset"; small: true; visible: LyricsBridge.offsetMs !== 0; onClicked: LyricsBridge.offsetMs = 0 }
            Item { Layout.fillWidth: true }
          }

          ListView {
            id: lyricView
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: page.showLyrics
            clip: true
            spacing: 6
            model: LyricsBridge.lines
            highlightRangeMode: page.lyricTimed ? ListView.ApplyRange : ListView.NoHighlightRange
            preferredHighlightBegin: height * 0.4
            preferredHighlightEnd: height * 0.4 + 40
            highlightMoveDuration: 420
            highlightMoveVelocity: -1
            currentIndex: page.lyricTimed ? Math.max(0, LyricsBridge.currentLine) : -1
            ScrollBar.vertical: ScrollBar {}
            // a new song: the lines fade and slide in
            add: Transition { NumberAnimation { properties: "opacity"; from: 0; to: 1; duration: 260 } }
            delegate: Item {
              id: lyricLine
              required property var modelData
              required property int index
              readonly property bool current: page.lyricTimed && index === LyricsBridge.currentLine
              readonly property bool past: page.lyricTimed && index < LyricsBridge.currentLine
              readonly property bool byWord: current && page.lyricMode === "word" && !!modelData.words
                                             && modelData.words.length > 0
              width: lyricView.width
              height: lineText.implicitHeight * (current ? 1.12 : 1) + 6
              Behavior on height { NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }
              Text {
                id: lineText
                anchors.centerIn: parent
                width: parent.width - 16
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                // word by word: the words already sung light up; otherwise the whole line is one piece
                textFormat: lyricLine.byWord ? Text.StyledText : Text.PlainText
                text: lyricLine.byWord ? page.wordHtml(lyricLine.modelData.words, LyricsBridge.currentWord)
                                       : lyricLine.modelData.text
                font.pixelSize: Math.round(Math.max(15, Math.min(30, lyricView.width / 17)))  // grows with the pane
                font.weight: lyricLine.current ? Font.DemiBold : Font.Normal
                scale: lyricLine.current ? 1.12 : 1
                Behavior on scale { NumberAnimation { duration: 260; easing.type: Easing.OutBack } }
                opacity: !page.lyricTimed || lyricLine.current ? 1 : lyricLine.past ? 0.45 : 0.7
                Behavior on opacity { NumberAnimation { duration: 260 } }
                color: lyricLine.current && !lyricLine.byWord ? ThemeBridge.accentColor : ThemeBridge.text
                Behavior on color { ColorAnimation { duration: 220 } }
              }
              MouseArea {  // a synced line: jump there
                anchors.fill: parent
                enabled: page.lyricTimed
                cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                onClicked: MusicPlayer.seek(lyricLine.modelData.start / 1000)
              }
            }
            Text {
              anchors.centerIn: parent
              width: parent.width - 20
              horizontalAlignment: Text.AlignHCenter
              wrapMode: Text.Wrap
              visible: lyricView.count === 0 && MusicPlayer.loaded && LyricsBridge.status !== "loading"
              color: ThemeBridge.textDim
              font.pixelSize: 13
              text: "No lyrics yet. Search the sources, or write them with the editor."
            }
          }
          Item { Layout.fillHeight: true; visible: !page.showLyrics }
        }
      }
    }

    // ===== bottom: transport =====
    Rectangle {
      Layout.fillWidth: true
      implicitHeight: 76
      color: Qt.rgba(ThemeBridge.surface.r, ThemeBridge.surface.g, ThemeBridge.surface.b, 0.85)
      Rectangle { width: parent.width; height: 1; color: ThemeBridge.border }
      RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 16
        anchors.rightMargin: 16
        spacing: 10

        RowLayout {
          spacing: 4
          MusicTransportButton { iconName: "shuffle"; on: MusicPlayer.shuffle; tip: "Shuffle"; onClicked: MusicPlayer.shuffle = !MusicPlayer.shuffle }
          MusicTransportButton { iconName: "prev"; tip: "Previous"; onClicked: MusicPlayer.previous() }
          MusicTransportButton { iconName: MusicPlayer.playing ? "pause" : "play"; big: true; tip: "Play / pause (Space)"; onClicked: MusicPlayer.togglePause() }
          MusicTransportButton { iconName: "next"; tip: "Next"; onClicked: MusicPlayer.next() }
          MusicTransportButton {
            iconName: "repeat"
            on: MusicPlayer.repeat !== "off"
            badge: MusicPlayer.repeat === "one" ? "1" : ""
            tip: MusicPlayer.repeat === "off" ? "Repeat: off" : MusicPlayer.repeat === "all" ? "Repeat: all" : "Repeat: this song"
            onClicked: MusicPlayer.repeat = MusicPlayer.repeat === "off" ? "all" : MusicPlayer.repeat === "all" ? "one" : "off"
          }
        }

        Text {
          text: MusicPlayer.formatTime(seekBar.pressed ? seekBar.value : MusicPlayer.position)
          color: ThemeBridge.textDim
          font.pixelSize: 12
        }
        RSlider {
          id: seekBar
          Layout.fillWidth: true
          from: 0
          to: Math.max(1, MusicPlayer.duration)
          enabled: MusicPlayer.loaded && MusicPlayer.duration > 0
          // While the user holds the handle (or just let go and mpv has not reached the new place yet) the
          // player's position updates are ignored, so the handle does not jump back and forth.
          property real heldAt: -1
          Binding on value {
            when: !seekBar.pressed && seekBar.heldAt < 0
            value: MusicPlayer.position
            restoreMode: Binding.RestoreNone
          }
          onPressedChanged: {
            if (pressed) return
            heldAt = value
            MusicPlayer.seek(value)
            seekHold.restart()
          }
          Timer { id: seekHold; interval: 450; onTriggered: seekBar.heldAt = -1 }
        }
        Text { text: MusicPlayer.formatTime(MusicPlayer.duration); color: ThemeBridge.textDim; font.pixelSize: 12 }

        MusicTransportButton {
          iconName: MusicPlayer.muted || MusicPlayer.volume === 0 ? "mute" : "volume"
          tip: "Mute"
          onClicked: MusicPlayer.muted = !MusicPlayer.muted
        }
        RSlider {
          Layout.preferredWidth: 110
          from: 0
          to: 100
          stepSize: 1
          value: MusicPlayer.volume
          onMoved: MusicPlayer.volume = Math.round(value)
        }
        MusicTransportButton { iconName: "lyrics"; on: page.showLyrics; tip: "Lyrics"; onClicked: page.showLyrics = !page.showLyrics }
        MusicTransportButton { iconName: "mini"; on: miniPlayer.visible; tip: "Mini player"; onClicked: miniPlayer.visible ? miniPlayer.close() : miniPlayer.show() }
      }
    }
  }

  RMenu {
    id: tabMenu
    property string tabId
    property string tabName
    RMenuItem { text: "Play"; onTriggered: { PlaylistModel.select(tabMenu.tabId); page.showPlaylist(); page.playFrom(0) } }
    RMenuItem {
      text: "Add to queue"
      onTriggered: MusicPlayer.enqueue(PlaylistModel.songsOf(tabMenu.tabId).map(i => SongListModel.songById(i)).filter(s => s && s.path))
    }
    RMenuItem { text: "Rename…"; onTriggered: renameDialog.ask(tabMenu.tabId, tabMenu.tabName) }
    RMenuItem { text: "Move left"; onTriggered: { const i = page.tabIndex(tabMenu.tabId); PlaylistModel.moveTab(i, i - 1) } }
    RMenuItem { text: "Move right"; onTriggered: { const i = page.tabIndex(tabMenu.tabId); PlaylistModel.moveTab(i, i + 1) } }
    RMenuSeparator {}
    RMenuItem { text: "Delete playlist"; danger: true; onTriggered: PlaylistModel.remove(tabMenu.tabId) }
  }

  Popup {
    id: renameDialog
    property string playlistId
    function ask(id, name) { playlistId = id; nameField.text = name; open(); nameField.selectAll(); nameField.forceActiveFocus() }
    function accept() { PlaylistModel.rename(playlistId, nameField.text); close() }
    anchors.centerIn: Overlay.overlay
    modal: true
    padding: 18
    background: Rectangle { radius: ThemeBridge.radius; color: ThemeBridge.surface; border.width: 1; border.color: ThemeBridge.glassBorder }
    contentItem: ColumnLayout {
      spacing: 12
      Text { text: "Rename playlist"; color: ThemeBridge.text; font.family: ThemeBridge.fontBold; font.weight: Font.DemiBold; font.pixelSize: 16 }
      RTextField { id: nameField; Layout.preferredWidth: 280; onAccepted: renameDialog.accept() }
      RowLayout {
        Layout.alignment: Qt.AlignRight
        RButton { text: "Cancel"; onClicked: renameDialog.close() }
        RButton { text: "Rename"; primary: true; onClicked: renameDialog.accept() }
      }
    }
  }
}
