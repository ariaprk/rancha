import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import QtQuick.Layouts
import Rancha

// The Music page's "no player" view: the same library layouts as the other sections (covers, compact, list)
// for every song, with the user's playlists shown as collection cards before the songs. It supports
// click / Ctrl+click / Shift+click selection, drag-selection (marquee), right-click menus, double-click to
// play, and dropping selected songs on a playlist card to add them.
Item {
  id: lib
  property string viewMode: "covers"
  property real cardWidth: 170
  property var songs: []
  property var selection: []        // item ids
  property int anchorIndex: -1      // Shift+click starts here
  property int favoriteRevision: 0  // bumped when LibraryModel favorites change
  readonly property real cardInsetX: viewMode === "compact" ? 11 : 15
  readonly property real cardInsetY: viewMode === "compact" ? 11 : 16
  property bool marqueeActive: false
  property rect marqueeRect: Qt.rect(0, 0, 0, 0)
  property var marqueeRects: []
  // When the song list is refreshed after a new song is added, keep the visible place in both layouts.
  property bool keepGrid: false
  property bool keepList: false
  property real keepGridY: 0
  property real keepListY: 0
  property string keepGridId: ""
  property string keepListId: ""
  property real keepGridItemY: 0
  property real keepListItemY: 0

  signal songActivated(int index)
  signal menuRequested(int index)
  signal playlistOpenRequested(string playlistId)

  onSongsChanged: {
    if (selection.length > 0) {
      const alive = {}
      for (const s of songs) if (s && s.itemId) alive[s.itemId] = true
      const kept = selection.filter(id => alive[id])
      if (kept.length !== selection.length) selection = kept
    }
    if (anchorIndex >= songs.length) anchorIndex = -1
  }

  function captureSongsScroll() {
    lib.keepGrid = false
    lib.keepList = false
    if (libGrid.visible && libGrid.count > 0) {
      lib.keepGrid = true
      lib.keepGridY = libGrid.contentY
      lib.keepGridId = ""
      lib.keepGridItemY = 0
      const row = libGrid.indexAt(10, libGrid.contentY + 5)
      if (row >= 0) {
        const song = lib.songs[row]
        const item = libGrid.itemAtIndex(row)
        if (song && song.itemId) lib.keepGridId = song.itemId
        if (item) lib.keepGridItemY = item.mapToItem(libGrid, 0, 0).y
      }
    }
    if (libList.visible && libList.count > 0) {
      lib.keepList = true
      lib.keepListY = libList.contentY
      lib.keepListId = ""
      lib.keepListItemY = 0
      const row = libList.indexAt(10, libList.contentY + 5)
      if (row >= 0) {
        const song = lib.songs[row]
        const item = libList.itemAtIndex(row)
        if (song && song.itemId) lib.keepListId = song.itemId
        if (item) lib.keepListItemY = item.mapToItem(libList, 0, 0).y
      }
    }
  }
  function restoreOneSongsScroll(view, keep, savedY, itemId, savedItemY, mode) {
    if (!keep || !view.visible) return
    const maxY = Math.max(0, view.contentHeight - view.height)
    let row = -1
    if (itemId !== "")
      for (let i = 0; i < lib.songs.length; ++i)
        if (lib.songs[i] && lib.songs[i].itemId === itemId) { row = i; break }
    if (row >= 0) {
      view.positionViewAtIndex(row, mode)
      const item = view.itemAtIndex(row)
      const delta = item ? item.mapToItem(view, 0, 0).y - savedItemY : 0
      view.contentY = Math.max(0, Math.min(view.contentY + delta, maxY))
    } else {
      view.contentY = Math.max(0, Math.min(savedY, maxY))
    }
  }
  function restoreSongsScroll() {
    const kGrid = lib.keepGrid
    const kList = lib.keepList
    const gy = lib.keepGridY
    const ly = lib.keepListY
    const gid = lib.keepGridId
    const lid = lib.keepListId
    const giy = lib.keepGridItemY
    const liy = lib.keepListItemY
    lib.keepGrid = false
    lib.keepList = false
    if (!kGrid && !kList) return
    Qt.callLater(function() {
      lib.restoreOneSongsScroll(libGrid, kGrid, gy, gid, giy, GridView.Beginning)
      lib.restoreOneSongsScroll(libList, kList, ly, lid, liy, ListView.Beginning)
    })
  }
  function isSelected(itemId) { return lib.selection.indexOf(itemId) >= 0 }
  function selectedIds() {
    const out = []
    for (const s of lib.songs) if (s && s.itemId && lib.selection.indexOf(s.itemId) >= 0) out.push(s.itemId)
    return out
  }
  function selectedSongs() {
    const out = []
    for (const s of lib.songs)
      if (s && !s.missing && lib.selection.indexOf(s.itemId) >= 0) out.push(s)
    return out
  }
  function clearSelection() {
    if (lib.selection.length === 0 && lib.anchorIndex < 0) return
    lib.selection = []
    lib.anchorIndex = -1
  }
  function selectIndex(index, modifiers) {
    const song = lib.songs[index]
    if (!song || !song.itemId) return
    const id = song.itemId
    if ((modifiers & Qt.ShiftModifier) && lib.anchorIndex >= 0 && lib.anchorIndex < lib.songs.length) {
      const from = Math.min(lib.anchorIndex, index)
      const to = Math.max(lib.anchorIndex, index)
      const out = []
      for (let i = from; i <= to; ++i) if (lib.songs[i] && lib.songs[i].itemId) out.push(lib.songs[i].itemId)
      lib.selection = out
    } else if (modifiers & Qt.ControlModifier) {
      const out = lib.selection.slice()
      const at = out.indexOf(id)
      if (at >= 0) out.splice(at, 1); else out.push(id)
      lib.selection = out
      lib.anchorIndex = index
    } else {
      lib.selection = [id]
      lib.anchorIndex = index
    }
  }

  function songCoverUrl(song) {
    if (!song || !song.hasCover || !song.path) return ""
    return "image://rancha-songcover/" + encodeURIComponent(song.path)
  }
  function songSubtitle(song) {
    if (!song) return ""
    const artist = song.artist || ""
    const album = song.album || ""
    if (artist !== "" && album !== "") return artist + " · " + album
    return artist !== "" ? artist : album
  }
  function songFace(song) {
    const name = song && song.title ? song.title : ""
    if (song && song.itemId) {
      const item = LibraryModel.itemById(song.itemId)
      if (item) return LibraryModel.placeholder(item.hue !== undefined ? item.hue : 270, name)
    }
    return LibraryModel.placeholder(270, name)
  }
  function songFavorite(itemId) {
    lib.favoriteRevision
    const item = LibraryModel.itemById(itemId)
    return !!(item && item.isFavorite)
  }
  function toggleFavorite(itemId) {
    if (!itemId) return
    lib.favoriteRevision
    const item = LibraryModel.itemById(itemId)
    LibraryModel.setFavorites([itemId], !(item && item.isFavorite))
  }
  function marqueeView() {
    return lib.viewMode === "list" ? libList : libGrid
  }
  function marqueeRefreshRects(view) {
    const content = view.contentItem
    if (!content) return
    const kids = content.children
    for (let i = 0; i < kids.length; ++i) {
      const it = kids[i]
      if (it.index === undefined || it.width <= 0 || it.height <= 0) continue
      const p = it.mapToItem(content, 0, 0)
      lib.marqueeRects[it.index] = Qt.rect(p.x, p.y, it.width, it.height)
    }
  }
  function marqueeApply(rect, baseIds) {
    const view = lib.marqueeView()
    if (!view) return
    lib.marqueeRefreshRects(view)
    const hits = []
    for (let i = 0; i < lib.marqueeRects.length; ++i) {
      const r = lib.marqueeRects[i]
      if (!r) continue
      if (!(rect.x < r.x + r.width && rect.x + rect.width > r.x
            && rect.y < r.y + r.height && rect.y + rect.height > r.y)) continue
      const song = lib.songs[i]
      if (song && song.itemId && hits.indexOf(song.itemId) < 0) hits.push(song.itemId)
    }
    const ids = baseIds.slice()
    for (const id of hits) if (ids.indexOf(id) < 0) ids.push(id)
    lib.selection = ids
    // The rectangle lives in content coordinates; show the part that is inside the viewport.
    const origin = view.mapToItem(lib, 0, 0)
    const left = origin.x + rect.x - view.contentX
    const top = origin.y + rect.y - view.contentY
    const x0 = Math.max(origin.x, left)
    const y0 = Math.max(origin.y, top)
    const x1 = Math.min(origin.x + view.width, left + rect.width)
    const y1 = Math.min(origin.y + view.height, top + rect.height)
    if (x1 <= x0 || y1 <= y0) {
      lib.marqueeActive = false
      return
    }
    lib.marqueeRect = Qt.rect(x0, y0, x1 - x0, y1 - y0)
    lib.marqueeActive = true
  }

  Connections {
    target: LibraryModel
    function onDataReset() { lib.favoriteRevision++ }
    function onBigPictureChanged() { lib.favoriteRevision++ }
  }

  // A playlist as a collection card before the songs. Click opens it in the player; drop songs to add them.
  // (The fields are named card* so the model roles playlistId / name / songCount never collide with them.)
  component PlaylistCard: Rectangle {
    id: card
    property string cardId
    property string cardName
    property int cardSongCount
    readonly property bool hot: cardDrop.containsDrag
    width: 176
    height: 84
    radius: ThemeBridge.radius
    color: hot ? Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.25)
               : cardArea.containsMouse ? Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.15)
               : ThemeBridge.surface
    border.width: hot ? 2 : 1
    border.color: hot ? ThemeBridge.tint : ThemeBridge.border
    Behavior on color { ColorAnimation { duration: ThemeBridge.fastMs } }

    // Icon on the left, name and song count beside it on the right (never over the icon).
    RowLayout {
      anchors.fill: parent
      anchors.leftMargin: 12
      anchors.rightMargin: 12
      spacing: 10
      Rectangle {
        Layout.preferredWidth: 40
        Layout.preferredHeight: 40
        Layout.alignment: Qt.AlignVCenter
        radius: 11
        color: Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.18)
        Icon { anchors.centerIn: parent; name: "folder"; size: 20; color: ThemeBridge.tint }
      }
      ColumnLayout {
        Layout.fillWidth: true
        Layout.alignment: Qt.AlignVCenter
        spacing: 1
        Text {
          Layout.fillWidth: true
          elide: Text.ElideRight
          maximumLineCount: 1
          text: card.cardName
          color: ThemeBridge.text
          font.family: ThemeBridge.fontBold
          font.weight: Font.DemiBold
          font.pixelSize: 13
        }
        Text {
          Layout.fillWidth: true
          elide: Text.ElideRight
          maximumLineCount: 1
          text: card.cardSongCount + (card.cardSongCount === 1 ? " song" : " songs")
          color: ThemeBridge.textDim
          font.pixelSize: 11
        }
      }
    }
    MouseArea {
      id: cardArea
      anchors.fill: parent
      hoverEnabled: true
      cursorShape: Qt.PointingHandCursor
      onClicked: lib.playlistOpenRequested(card.cardId)
    }
    RToolTip { shown: cardArea.containsMouse && !cardDrop.containsDrag; text: "Open playlist — drop songs here to add them"; delay: 700 }
    DropArea {
      id: cardDrop
      anchors.fill: parent
      keys: ["rancha/songs"]
      onDropped: (drop) => {
        const songs = (drop.source && drop.source.songs) ? drop.source.songs : libDragProxy.songs
        const ids = songs.map(s => s.itemId).filter(id => id && String(id).length > 0)
        if (ids.length > 0) {
          PlaylistModel.addSongs(card.cardId, ids)
          SoundBridge.play("drop")
        }
        drop.accept()
      }
    }
  }

  // The songs being dragged (onto a playlist card). Internal drag: only this view takes it.
  Rectangle {
    id: libDragProxy
    property var songs: []
    visible: Drag.active
    z: 100
    width: dragLabel.implicitWidth + 24
    height: 30
    radius: 15
    color: ThemeBridge.tint
    Drag.keys: ["rancha/songs"]
    Drag.source: libDragProxy
    Drag.hotSpot.x: 12
    Drag.hotSpot.y: 15
    Text {
      id: dragLabel
      anchors.centerIn: parent
      color: ThemeBridge.tintInk
      font.pixelSize: 13
      text: libDragProxy.songs.length === 1 ? libDragProxy.songs[0].title : libDragProxy.songs.length + " songs"
    }
  }

  GridView {
    id: libGrid
    anchors.fill: parent
    anchors.leftMargin: 15
    anchors.rightMargin: 6
    anchors.topMargin: 4
    visible: lib.viewMode !== "list"
    clip: false
    interactive: false
    boundsBehavior: Flickable.StopAtBounds
    model: lib.songs
    readonly property bool compactView: lib.viewMode === "compact"
    readonly property real wanted: compactView ? lib.cardWidth * 0.62 : lib.cardWidth
    readonly property int columns: Math.max(1, Math.floor(width / wanted))
    cellWidth: Math.floor(width / columns)
    cellHeight: (cellWidth - 2 * lib.cardInsetX) * (compactView ? 1.0 : 1.5)
                + 2 * lib.cardInsetY + 10 + (compactView ? 36 : 40)
    ScrollBar.vertical: RScrollBar {}
    // SmoothWheel clamps with originY, so a view with a header (the playlists) can scroll up to its top.
    SmoothWheel {
      flickable: libGrid
      notchPixels: Math.min(2.5 * libGrid.cellHeight, 0.5 * libGrid.height)
    }
    header: Item {
      width: libGrid.width
      readonly property real cardW: 176
      readonly property real cardH: 84
      readonly property real gap: 10
      readonly property int perRow: Math.max(1, Math.floor((width - 6 + gap) / (cardW + gap)))
      readonly property int rows: Math.max(1, Math.ceil(PlaylistModel.count / perRow))
      height: PlaylistModel.count > 0 ? rows * cardH + (rows - 1) * gap + 18 : 4
      Flow {
        id: playlistFlowGrid
        x: 3; y: 4
        width: parent.width - 6
        height: childrenRect.height
        spacing: parent.gap
        Repeater {
          model: PlaylistModel
          delegate: PlaylistCard {
            required property string playlistId
            required property string name
            required property int songCount
            cardId: playlistId
            cardName: name
            cardSongCount: songCount
          }
        }
      }
    }
    delegate: Item {
      id: gridItem
      required property int index
      required property var modelData
      width: libGrid.cellWidth
      height: libGrid.cellHeight
      readonly property var face: lib.songFace(modelData)
      CoverCard {
        anchors.fill: parent
        compact: libGrid.compactView
        insetX: lib.cardInsetX
        insetY: lib.cardInsetY
        name: gridItem.modelData.title || ""
        kind: "audio"
        initials: gridItem.face.initials || ""
        subtitle: lib.songSubtitle(gridItem.modelData)
        coverUrl: lib.songCoverUrl(gridItem.modelData)
        topColor: gridItem.face.top
        bottomColor: gridItem.face.bottom
        glowColor: gridItem.face.glow
        isFolder: false
        isFavorite: lib.songFavorite(gridItem.modelData.itemId)
        isSelected: lib.isSelected(gridItem.modelData.itemId)
        isMissing: gridItem.modelData.missing
        missingRed: true
        storeNotInstalled: false
        isRunning: false
        onActivated: lib.songActivated(gridItem.index)
        onClicked: (ctrl, shift) => lib.selectIndex(gridItem.index,
                        (ctrl ? Qt.ControlModifier : 0) | (shift ? Qt.ShiftModifier : 0))
        onMenuRequested: {
          if (!lib.isSelected(gridItem.modelData.itemId)) lib.selectIndex(gridItem.index, 0)
          lib.menuRequested(gridItem.index)
        }
        onFavoriteToggled: lib.toggleFavorite(gridItem.modelData.itemId)
      }
    }
  }

  ListView {
    id: libList
    anchors.fill: parent
    anchors.leftMargin: 24
    anchors.rightMargin: 12
    anchors.topMargin: 4
    visible: lib.viewMode === "list"
    clip: true
    spacing: 10
    interactive: false
    boundsBehavior: Flickable.StopAtBounds
    model: lib.songs
    ScrollBar.vertical: RScrollBar {}
    SmoothWheel {
      flickable: libList
      notchPixels: 2.5 * (52 + libList.spacing)
    }
    header: Item {
      width: libList.width
      readonly property real cardW: 176
      readonly property real cardH: 84
      readonly property real gap: 10
      readonly property int perRow: Math.max(1, Math.floor((width + gap) / (cardW + gap)))
      readonly property int rows: Math.max(1, Math.ceil(PlaylistModel.count / perRow))
      height: PlaylistModel.count > 0 ? rows * cardH + (rows - 1) * gap + 18 : 4
      Flow {
        id: playlistFlowList
        x: 0; y: 4
        width: parent.width
        height: childrenRect.height
        spacing: parent.gap
        Repeater {
          model: PlaylistModel
          delegate: PlaylistCard {
            required property string playlistId
            required property string name
            required property int songCount
            cardId: playlistId
            cardName: name
            cardSongCount: songCount
          }
        }
      }
    }
    delegate: Rectangle {
      id: songRow
      required property int index
      required property var modelData
      readonly property var face: lib.songFace(modelData)
      readonly property bool playing: MusicPlayer.currentItemId !== "" && MusicPlayer.currentItemId === modelData.itemId
      width: libList.width - 12
      height: 52
      radius: ThemeBridge.radiusSmall
      color: lib.isSelected(modelData.itemId)
             ? Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.22)
             : rowArea.containsMouse ? Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.07)
             : "transparent"
      opacity: 1

      MouseArea {
        id: rowArea
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
        preventStealing: true
        drag.target: libDragProxy
        drag.threshold: 12
        onPressed: (mouse) => {
          if (mouse.button === Qt.LeftButton && !lib.isSelected(songRow.modelData.itemId)
              && !(mouse.modifiers & (Qt.ControlModifier | Qt.ShiftModifier)))
            lib.selectIndex(songRow.index, 0)
          const p = mapToItem(lib, mouse.x, mouse.y)
          libDragProxy.x = p.x - 12
          libDragProxy.y = p.y - 15
        }
        onClicked: (mouse) => {
          if (mouse.button === Qt.MiddleButton) { MusicPlayer.enqueue(lib.selectedSongs()); return }
          if (mouse.button === Qt.RightButton) {
            if (!lib.isSelected(songRow.modelData.itemId)) lib.selectIndex(songRow.index, 0)
            lib.menuRequested(songRow.index)
            return
          }
          lib.selectIndex(songRow.index, mouse.modifiers)
        }
        onDoubleClicked: (mouse) => { if (mouse.button === Qt.LeftButton) lib.songActivated(songRow.index) }
        drag.onActiveChanged: {
          if (drag.active) libDragProxy.songs = lib.selectedSongs()
          if (drag.active) libDragProxy.Drag.active = true
          else libDragProxy.Drag.drop()
        }
      }

      RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 8
        anchors.rightMargin: 14
        spacing: 12

        Item {
          Layout.preferredWidth: 34
          Layout.preferredHeight: 40
          Layout.alignment: Qt.AlignVCenter
          Rectangle {
            anchors.fill: parent
            radius: 7
            visible: rowCover.status !== Image.Ready
            gradient: Gradient {
              GradientStop { position: 0; color: songRow.face.top }
              GradientStop { position: 1; color: songRow.face.bottom }
            }
          }
          Rectangle {
            id: rowCoverMask
            anchors.fill: parent
            radius: 7
            visible: false
            layer.enabled: true
            layer.smooth: true
          }
          Image {
            id: rowCover
            anchors.fill: parent
            source: lib.songCoverUrl(songRow.modelData)
            visible: status === Image.Ready
            asynchronous: true
            smooth: true
            fillMode: Image.PreserveAspectCrop
            sourceSize.width: 68
            sourceSize.height: 80
            layer.enabled: visible
            layer.smooth: true
            layer.effect: MultiEffect { maskEnabled: true; maskSource: rowCoverMask; maskThresholdMin: 0.5; maskSpreadAtMin: 1.0 }
          }
          Text {
            anchors.centerIn: parent
            visible: rowCover.status !== Image.Ready
            text: songRow.face.initials || ""
            color: "white"
            font.pixelSize: 12
            font.family: ThemeBridge.fontBold
            font.weight: Font.Bold
          }
        }

        ColumnLayout {
          Layout.fillWidth: true
          Layout.alignment: Qt.AlignVCenter
          spacing: 2
          RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Text {
              Layout.fillWidth: true
              elide: Text.ElideRight
              text: songRow.modelData.title || ""
              color: songRow.playing ? ThemeBridge.tint
                     : songRow.modelData.missing ? "#ff6b6b" : ThemeBridge.text
              font.family: ThemeBridge.fontBold
              font.weight: Font.DemiBold
              font.pixelSize: 15
            }
            Rectangle {
              visible: songRow.modelData.missing
              Layout.preferredWidth: missText.implicitWidth + 16
              Layout.preferredHeight: 20
              radius: 10
              color: "#ffb454"
              Text { id: missText; anchors.centerIn: parent; text: "Missing"; color: "#2b1500"; font.pixelSize: 11; font.weight: Font.Bold }
            }
          }
          Text {
            Layout.fillWidth: true
            elide: Text.ElideRight
            text: lib.songSubtitle(songRow.modelData)
            color: ThemeBridge.textDim
            font.pixelSize: 13
          }
        }

        Text {
          visible: songRow.modelData.duration > 0
          Layout.alignment: Qt.AlignVCenter
          text: MusicPlayer.formatTime(songRow.modelData.duration || 0)
          color: ThemeBridge.textDim
          font.pixelSize: 13
        }
        Item {
          Layout.preferredWidth: 24
          Layout.preferredHeight: 24
          Layout.alignment: Qt.AlignVCenter
          Icon {
            anchors.centerIn: parent
            name: "star"
            size: 18
            lineWidth: 2
            color: lib.songFavorite(songRow.modelData.itemId) ? "#ffd166" : ThemeBridge.textDim
          }
          MouseArea {
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            onClicked: lib.toggleFavorite(songRow.modelData.itemId)
          }
        }
      }
    }
  }

  // Selection rectangle.
  Rectangle {
    visible: lib.marqueeActive
    x: lib.marqueeRect.x
    y: lib.marqueeRect.y
    width: lib.marqueeRect.width
    height: lib.marqueeRect.height
    z: 60
    radius: 2
    antialiasing: true
    color: Qt.rgba(ThemeBridge.accentColor.r, ThemeBridge.accentColor.g, ThemeBridge.accentColor.b, 0.16)
    border.width: 1.5
    border.color: ThemeBridge.accentColor
    opacity: 0.95
  }

  // Drag-selection on empty space and in the gaps between cards/rows. The rectangle is anchored in content
  // coordinates, so scrolling does not change its hits, and dragging to an edge auto-scrolls the view.
  MouseArea {
    id: marqueeBackdrop
    anchors.fill: parent
    z: -1
    acceptedButtons: Qt.LeftButton
    preventStealing: true
    property bool dragging: false
    property point pressViewport: Qt.point(0, 0)
    property point lastPoint: Qt.point(0, 0)
    property point anchorContent: Qt.point(0, 0)
    property var baseIds: []

    function pointerContent() {
      const view = lib.marqueeView()
      if (!view) return Qt.point(0, 0)
      const vp = lib.mapToItem(view, lastPoint.x, lastPoint.y)
      return Qt.point(vp.x + view.contentX, vp.y + view.contentY)
    }
    function currentRect() {
      const cur = pointerContent()
      return Qt.rect(Math.min(anchorContent.x, cur.x), Math.min(anchorContent.y, cur.y),
                     Math.abs(cur.x - anchorContent.x), Math.abs(cur.y - anchorContent.y))
    }
    function refreshSelection() {
      if (!dragging) return
      lib.marqueeApply(currentRect(), baseIds)
    }
    function edgeScrollSpeed() {
      const view = lib.marqueeView()
      if (!view) return 0
      const vp = lib.mapToItem(view, lastPoint.x, lastPoint.y)
      const zone = Math.max(28, Math.min(60, view.height * 0.12))
      if (vp.y < zone) {
        const t = Math.max(0, Math.min(1, (zone - vp.y) / zone))
        return -Math.round(2 + t * 16)
      }
      if (vp.y > view.height - zone) {
        const t = Math.max(0, Math.min(1, (vp.y - (view.height - zone)) / zone))
        return Math.round(2 + t * 16)
      }
      return 0
    }
    function tickAutoScroll() {
      const view = lib.marqueeView()
      if (!dragging || !pressed || !view) {
        songMarqueeScroll.stop()
        return
      }
      const speed = edgeScrollSpeed()
      if (speed === 0) return
      const maxY = Math.max(0, view.contentHeight - view.height)
      const next = Math.max(0, Math.min(maxY, view.contentY + speed))
      if (Math.abs(next - view.contentY) < 0.01) return
      view.contentY = next
      refreshSelection()
      Qt.callLater(refreshSelection)
    }

    Timer {
      id: songMarqueeScroll
      interval: 16
      repeat: true
      onTriggered: marqueeBackdrop.tickAutoScroll()
    }
    Connections {
      target: lib.marqueeView()
      function onContentYChanged() { if (marqueeBackdrop.dragging) marqueeBackdrop.refreshSelection() }
    }

    onPressed: (mouse) => {
      const view = lib.marqueeView()
      if (!view) return
      songMarqueeScroll.stop()
      lastPoint = Qt.point(mouse.x, mouse.y)
      const vp = lib.mapToItem(view, lastPoint.x, lastPoint.y)
      pressViewport = Qt.point(vp.x, vp.y)
      anchorContent = Qt.point(vp.x + view.contentX, vp.y + view.contentY)
      dragging = false
      lib.marqueeRects = []
      const keep = (mouse.modifiers & (Qt.ShiftModifier | Qt.ControlModifier)) !== 0
      baseIds = keep ? lib.selection.slice() : []
    }
    onPositionChanged: (mouse) => {
      if (!pressed) return
      const view = lib.marqueeView()
      if (!view) return
      lastPoint = Qt.point(mouse.x, mouse.y)
      const vp = lib.mapToItem(view, lastPoint.x, lastPoint.y)
      if (!dragging && Math.abs(vp.x - pressViewport.x) + Math.abs(vp.y - pressViewport.y) < 5) return
      if (!dragging) {
        dragging = true
        songMarqueeScroll.start()
      }
      refreshSelection()
    }
    onReleased: (mouse) => {
      songMarqueeScroll.stop()
      if (dragging) {
        lastPoint = Qt.point(mouse.x, mouse.y)
        lib.marqueeApply(currentRect(), baseIds)
        lib.marqueeActive = false
      } else if ((mouse.modifiers & (Qt.ShiftModifier | Qt.ControlModifier)) === 0) {
        lib.clearSelection()
      }
      dragging = false
    }
    onCanceled: {
      songMarqueeScroll.stop()
      dragging = false
      lib.marqueeActive = false
    }
  }

  Text {
    anchors.centerIn: parent
    z: 5
    visible: lib.songs.length === 0
    text: "No songs yet. Add a folder, or drop music files on the window."
    color: ThemeBridge.textDim
    font.pixelSize: 14
  }
}
