import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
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
  // Keyboard on the song list while the player is shown: Up/Down move the highlighted row, Enter (only) plays
  // it, Space only pauses / resumes. Typing a letter opens the temporary search page (Tauon Music Box style)
  // with that letter already in its field; the playlist's own rows and scroll never move.
  function handleListKey(event) {
    if (page.playerHidden || page.dialogsOpen() || searchOverlay.visible) return false
    if (event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier)) return false
    if (event.key === Qt.Key_Down || event.key === Qt.Key_Up) {
      page.navigateSongs(event.key === Qt.Key_Down ? 1 : -1)
      event.accepted = true
      return true
    }
    if (event.key === Qt.Key_Space) {
      if (event.isAutoRepeat) {
        event.accepted = true
        return true
      }
      MusicPlayer.togglePause()  // Space only pauses / resumes; Enter plays the highlighted song
      event.accepted = true
      return true
    }
    if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
      if (event.isAutoRepeat) {
        event.accepted = true
        return true
      }
      if (!page.playHighlighted()) return false
      event.accepted = true
      return true
    }
    // A printable character starts the search page with that character (Tauon style). Control characters and
    // Delete (0x7f) are keys, not text: they must never open the search page with an invisible character.
    const code = event.text.length > 0 ? event.text.charCodeAt(0) : 0
    if (code > 0x20 && code !== 0x7f) {
      page.openSearch(event.text)
      event.accepted = true
      return true
    }
    return false
  }
  Keys.onPressed: (event) => { page.handleListKey(event) }
  // A press anywhere in the page returns the keyboard to the song list; the press itself is rejected so the
  // control under the pointer still gets it (rows, buttons, sliders, scrollbars).
  MouseArea {
    anchors.fill: parent
    z: 900
    enabled: page.visible && !page.playerHidden
    acceptedButtons: Qt.AllButtons
    propagateComposedEvents: true
    onPressed: (mouse) => {
      page.focusSongList()
      mouse.accepted = false
    }
  }
  signal addFolderRequested
  signal addFilesRequested
  signal musicSettingsRequested  // the gear in the lyric pane: Settings > Music
  property bool miniPlayerOn: false
  signal miniPlayerToggled
  // "Hide music player": the player panes slide down out of view (only the bottom bar stays), and the
  // song library takes their place (same cover / compact / list layouts as the other sections). The choice
  // is saved in SettingsBridge.musicPlayerHidden; the player is shown on a fresh install.
  readonly property bool playerHidden: SettingsBridge.musicPlayerHidden
  // 0 = the player panes fill the stage, 1 = the song library fills it. One animated value drives both
  // layers: the player slides out downward and only fades near the edge, while the library fades/settles in
  // behind it. Driving both from the same value keeps them in step and avoids abrupt show/hide pops.
  readonly property int stageAnimMs: Math.max(1, Math.round(ThemeBridge.medMs))
  property real libraryReveal: page.playerHidden ? 1 : 0
  Behavior on libraryReveal {
    NumberAnimation { duration: page.stageAnimMs; easing.type: Easing.OutCubic }
  }
  property string viewMode: "covers"
  property real cardWidth: 170
  property var librarySongs: []
  // Lyric text size: Settings > Music (small | medium | large). Fixed sizes close to the rest of the app's text,
  // as in Tauon; the Interface size setting scales them with everything else. A narrow pane only steps them
  // down so a long line wraps instead of crowding the edges.
  function lyricPx(paneWidth) {
    const s = SettingsBridge.musicLyricSize
    const px = s === "small" ? 13 : s === "large" ? 17 : 15
    return paneWidth > 0 && paneWidth < 260 ? Math.max(12, px - 2) : px
  }

  readonly property bool showLyrics: SettingsBridge.musicShowLyrics  // saved; on at first start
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
    return words.map((w, i) => "<font color=\"" + (i <= upTo ? ThemeBridge.tint : ThemeBridge.text) + "\">"
                     + esc(w.text) + "</font>").join(" ")
  }
  property var selection: []      // rows of SongListModel
  property int anchorRow: -1      // Shift+click starts here
  property var liveWidths: ({})   // column -> px while a header edge is dragged
  // Refresh (a new song added, a folder rescanned, metadata read again) must not send the song list back to
  // the top: remember the first visible song and its offset across a model reset, and put it back afterwards.
  property string songScrollContext: ""
  property bool songScrollKeep: false
  property real songScrollY: 0
  property string songScrollItemId: ""
  property real songScrollItemY: 0
  property string libraryScrollQuery: ""
  function songContextKey() {
    return SongListModel.playlistId + "\n" + SongListModel.query + "\n"
         + SongListModel.sortColumn + (SongListModel.sortDesc ? "\n1" : "\n0")
  }
  function captureSongScroll() {
    page.songScrollKeep = false
    const key = page.songContextKey()
    if (page.songScrollContext === "") page.songScrollContext = key
    if (!page.visible || page.playerHidden || songView.count <= 0 || key !== page.songScrollContext) return
    page.songScrollKeep = true
    page.songScrollY = songView.contentY
    page.songScrollItemId = ""
    page.songScrollItemY = 0
    const row = songView.indexAt(10, songView.contentY + 5)
    if (row < 0) return
    const song = SongListModel.songAt(row)
    const item = songView.itemAtIndex(row)
    if (song && song.itemId) page.songScrollItemId = song.itemId
    if (item) page.songScrollItemY = item.mapToItem(songView, 0, 0).y
  }
  function restoreSongScroll() {
    const previous = page.songScrollContext
    const key = page.songContextKey()
    const keep = page.songScrollKeep && key === previous
    page.songScrollKeep = false
    page.songScrollContext = key
    if (!keep || !page.visible || page.playerHidden) return
    const savedY = page.songScrollY
    const itemId = page.songScrollItemId
    const savedItemY = page.songScrollItemY
    Qt.callLater(function() {
      if (!page.visible || page.playerHidden) return
      const maxY = Math.max(0, songView.contentHeight - songView.height)
      const row = itemId !== "" ? SongListModel.rowOfItem(itemId) : -1
      if (row >= 0) {
        songView.positionViewAtIndex(row, ListView.Beginning)
        const item = songView.itemAtIndex(row)
        const delta = item ? item.mapToItem(songView, 0, 0).y - savedItemY : 0
        songView.contentY = Math.max(0, Math.min(songView.contentY + delta, maxY))
      } else {
        songView.contentY = Math.max(0, Math.min(savedY, maxY))
      }
    })
  }
  // Fixed room for the seek bar's time label ("00:34 / 02:58"): the width of the longest value this song can
  // show, with every digit replaced by a wide one, so ticking seconds never resize the seek bar.
  TextMetrics {
    id: seekTimeMetrics
    font.pixelSize: 12
    readonly property string longest: MusicPlayer.formatTime(MusicPlayer.duration).replace(/\d/g, "8")
    text: longest + " / " + longest
  }
  readonly property real seekTimeWidth: Math.ceil(seekTimeMetrics.advanceWidth)

  // Columns: every time the Music page opens, and whenever the list's width or the shown columns change, the
  // columns share the list width by their natural sizes, so the table always fits the pane (the "Fit
  // columns" button in Edit layout does the same). The result is saved like a header drag.
  function fitColumns() {
    const cols = SongListModel.columns
    if (cols.length === 0 || songView.width <= 0) return
    const base = SongListModel.columnWidths
    const minW = 56
    const coverW = cols.indexOf("cover") >= 0 ? 44 : 0
    const avail = Math.max(260, Math.floor(songView.width - 2))
    let remaining = Math.max(0, avail - coverW)
    let pending = cols.filter(c => c !== "cover")
    const widths = {}
    while (pending.length > 0) {
      let sum = 0
      for (const c of pending) sum += (base[c] || 120)
      const scale = sum > 0 ? remaining / sum : 1
      const small = scale >= 1 ? [] : pending.filter(c => (base[c] || 120) * scale < minW)
      if (small.length === 0) {
        for (const c of pending) widths[c] = Math.max(minW, Math.round((base[c] || 120) * scale))
        break
      }
      for (const c of small) { widths[c] = minW; remaining -= minW }
      pending = pending.filter(c => small.indexOf(c) < 0)
    }
    for (const c of cols) if (c !== "cover") SongListModel.setColumnWidth(c, widths[c])
  }
  property string fittedColumns: ""
  Timer { id: fitTimer; interval: 80; onTriggered: page.fitColumns() }
  Timer { id: fitWidthTimer; interval: 300; onTriggered: page.fitColumns() }
  Connections {
    target: SongListModel
    function onColumnsChanged() {
      const key = SongListModel.columns.join(",")
      if (key === page.fittedColumns) return
      page.fittedColumns = key
      if (page.visible) fitTimer.restart()
    }
  }
  function dialogsOpen() {
    return tagEditor.opened || lyricEditor.opened || layoutDialog.opened || lyricShowcase.opened || renameDialog.opened
      || musicDeleteDialog.opened || musicRenameDialog.opened || musicMoveDialog.opened || musicShortcutDialog.opened
  }
  function focusSongList() {
    if (!page.visible || page.playerHidden) return
    songView.forceActiveFocus()
  }
  function focusPrimary() {
    if (!page.visible) return
    if (!page.playerHidden) songView.forceActiveFocus()
    else page.forceActiveFocus()
  }
  function navigateSongs(delta) {
    const count = SongListModel.count
    if (count <= 0) return
    let base = -1
    if (page.anchorRow >= 0 && page.anchorRow < count) base = page.anchorRow
    else if (page.selection.length > 0) base = page.selection[page.selection.length - 1]
    let next
    if (base < 0) next = delta > 0 ? 0 : count - 1
    else next = Math.max(0, Math.min(count - 1, base + delta))
    page.selection = [next]
    page.anchorRow = next
    songView.positionViewAtIndex(next, ListView.Contain)
  }
  function highlightedRow() {
    const count = SongListModel.count
    if (count <= 0) return -1
    if (page.anchorRow >= 0 && page.anchorRow < count) return page.anchorRow
    if (page.selection.length > 0) {
      const row = page.selection[page.selection.length - 1]
      if (row >= 0 && row < count) return row
    }
    return -1
  }
  function playHighlighted() {
    const row = page.highlightedRow()
    if (row < 0) return false
    page.playFrom(row)
    return true
  }
  function openSearch(initial) {
    searchOverlay.open(initial)
  }
  function closeSearch() {
    searchOverlay.close()
  }
  onPlayerHiddenChanged: {
    if (!page.visible) return
    if (page.playerHidden) page.closeSearch()
    if (!page.playerHidden) Qt.callLater(page.focusPrimary)
    else page.forceActiveFocus()
    page.refreshLibrary()
  }
  // The old inline list filter is no longer used by the player (the search page does not touch the list);
  // kept for the callers that still end a filter when a song starts playing.
  function clearSearch() {
    if (SongListModel.query !== "") SongListModel.query = ""
  }

  // Clear the queue and show the Undo note in the header (a click puts every cleared song back at the front).
  function clearQueueWithUndo() {
    const count = MusicPlayer.queue.length
    if (count === 0) return
    MusicPlayer.clearQueue()
    queueToast.showUndo(count)
  }

  // Mouse wheel over the player bar: volume in small steps (5% a notch, faster for a fast wheel spin).
  function stepVolume(deltaY) {
    if (!deltaY) return
    const dir = deltaY > 0 ? 1 : -1
    const amount = Math.max(1, Math.min(3, Math.round(Math.abs(deltaY) / 120)))
    MusicPlayer.volume = Math.max(0, Math.min(100, MusicPlayer.volume + dir * amount * 5))
  }

  // A click on the song in the bottom bar: show it in the list. Brings the player back when the song library is
  // covering it, switches to a playlist that has the song when the open one does not, clears a search that hides
  // it, then scrolls it to the middle.
  function locateCurrent() {
    const id = MusicPlayer.currentItemId
    if (id === "") return
    if (page.playerHidden) SettingsBridge.musicPlayerHidden = false  // the song list is only shown with the player
    // the open playlist does not have the song: switch to the first playlist that does
    if (PlaylistModel.currentId === "" || PlaylistModel.songsOf(PlaylistModel.currentId).indexOf(id) < 0) {
      for (const pl of PlaylistModel.all()) {
        if (PlaylistModel.songsOf(pl.id).indexOf(id) >= 0) { PlaylistModel.select(pl.id); break }
      }
    }
    if (SongListModel.query !== "" && SongListModel.rowOfItem(id) < 0) SongListModel.query = ""
    let row = SongListModel.rowOfItem(id)
    if (row < 0) { page.showPlaylist(); row = SongListModel.rowOfItem(id) }
    if (row >= 0) Qt.callLater(() => songView.positionViewAtIndex(row, ListView.Center))
  }

  // "Go to song in Music page" from the mini player: same idea as locateCurrent, for a song picked in the
  // mini player's list (which may be in another playlist).
  function locateSong(itemId) {
    if (itemId === "") return
    if (page.playerHidden) SettingsBridge.musicPlayerHidden = false  // the song list is only shown with the player
    if (PlaylistModel.currentId === "" || PlaylistModel.songsOf(PlaylistModel.currentId).indexOf(itemId) < 0) {
      for (const pl of PlaylistModel.all()) {
        if (PlaylistModel.songsOf(pl.id).indexOf(itemId) >= 0) { PlaylistModel.select(pl.id); break }
      }
    }
    page.showPlaylist()
    if (SongListModel.query !== "" && SongListModel.rowOfItem(itemId) < 0) page.clearSearch()
    let row = SongListModel.rowOfItem(itemId)
    if (row < 0) { page.showPlaylist(); row = SongListModel.rowOfItem(itemId) }
    if (row >= 0) {
      page.selection = [row]
      page.anchorRow = row
      Qt.callLater(() => songView.positionViewAtIndex(row, ListView.Center))
    }
  }

  // the queue's total length, shown in the Queue header next to the song count. A song without a known length
  // cannot be added up: the total then ends with "+" (or is "—" when no song has a length at all).
  readonly property real queueSeconds: {
    let total = 0
    for (const song of MusicPlayer.queue) total += song.duration || 0
    return total
  }
  readonly property bool queueLengthUnknown: {
    for (const song of MusicPlayer.queue) if (!(song.duration > 0)) return true
    return false
  }
  readonly property string queueLengthText: {
    if (MusicPlayer.queue.length === 0) return ""
    if (page.queueSeconds > 0) return MusicPlayer.formatTime(page.queueSeconds) + (page.queueLengthUnknown ? "+" : "")
    return page.queueLengthUnknown ? "—" : "0:00"
  }
  readonly property color tint: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.07)
  readonly property color accentSoft: Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.22)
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
  // Every selected row, missing files included: a missing song must still be removable from the playlist.
  function selectedRowIds() {
    const out = []
    for (const r of page.selection) {
      const s = SongListModel.songAt(r)
      if (s && s.itemId) out.push(s.itemId)
    }
    return out
  }
  property int favoriteRevision: 0
  function toggleFavoriteIds(ids) {
    const valid = ids.filter(id => id && String(id).length > 0)
    if (valid.length === 0) return
    let all = true
    for (const id of valid) {
      const it = LibraryModel.itemById(id)
      if (!it || !it.isFavorite) { all = false; break }
    }
    LibraryModel.setFavorites(valid, !all)
  }
  function allFavorite(ids) {
    if (ids.length === 0) return false
    for (const id of ids) {
      const it = LibraryModel.itemById(id)
      if (!it || !it.isFavorite) return false
    }
    return true
  }
  // ----- the song library shown while the player is hidden -----
  function refreshLibrary() {
    const all = SongListModel.allSongs()
    const trimmed = LibraryModel.query.trim()
    const q = trimmed.toLowerCase()
    const keep = q === page.libraryScrollQuery && page.visible && page.playerHidden
    if (keep && musicLibraryView) musicLibraryView.captureSongsScroll()
    page.libraryScrollQuery = q
    // The same search as the player's search page: every song metadata field, ranked title > artist > album.
    page.librarySongs = q === "" ? all : SongListModel.searchAllSongs(trimmed)
    if (keep && musicLibraryView) musicLibraryView.restoreSongsScroll()
  }
  function librarySelectedIds() { return musicLibraryView ? musicLibraryView.selectedIds() : [] }
  function librarySelectedSongs() { return musicLibraryView ? musicLibraryView.selectedSongs() : [] }
  // Remove only takes the entries out of the library; DELETE moves the real files to the 30-day Trash.
  // Items inside an imported folder / folder-source playlist only offer DELETE; manual items keep both.
  function removableIds(ids) {
    return (ids || []).filter(id => {
      const it = LibraryModel.itemById(id)
      return it && it.removable === true
    })
  }
  function deleteTargetIds(ids) {
    return (ids || []).filter(id => {
      const it = LibraryModel.itemById(id)
      return it && it.fileBacked === true
    })
  }
  // "Remove from playlist" follows the same rule: a song that came from the playlist's own folder (imported
  // folder) is not taken out of the playlist here; it can only be deleted from the hard drive with DELETE.
  function playlistRemovableIds() {
    return page.selectedRowIds().filter(id => {
      const it = LibraryModel.itemById(id)
      return !it || it.insideImportedFolder !== true
    })
  }
  function removeLibraryEntries(ids) {
    const removable = page.removableIds(ids)
    if (removable.length === 0) {
      LibraryModel.showStatus("Items in an imported folder can only be deleted with DELETE.")
      return
    }
    const problem = LibraryModel.removeItems(removable)
    if (problem !== "") { LibraryModel.showStatus(problem); return }
    page.selection = []
    if (musicLibraryView) musicLibraryView.clearSelection()
    SongListModel.reload()
    page.refreshLibrary()
  }
  function selectedForDelete() {
    const ids = page.selectedIds()
    return ids.length > 0 ? ids : page.selectedRowIds()
  }
  DeleteDialog {
    id: musicDeleteDialog
    onDone: {
      page.selection = []
      if (musicLibraryView) musicLibraryView.clearSelection()
      SongListModel.reload()
      page.refreshLibrary()
    }
  }
  FileRenameDialog { id: musicRenameDialog }
  MoveDialog { id: musicMoveDialog }
  ShortcutDialog { id: musicShortcutDialog }
  function playLibrarySong(index) {
    const song = page.librarySongs[index]
    if (!song || !song.itemId) return
    // Check the file at the moment it is played: if it was renamed or removed, it turns red and does not play.
    SongListModel.refreshSong(song.itemId)
    const fresh = SongListModel.songById(song.itemId)
    page.refreshLibrary()
    if (!fresh || fresh.missing) return
    const songs = page.librarySongs.filter(s => s && !s.missing)
    let start = 0
    for (let i = 0; i < songs.length; ++i) if (songs[i].itemId === song.itemId) { start = i; break }
    if (songs.length > 0) MusicPlayer.playList(songs, start)
  }
  function playLibrarySelected() {
    const songs = page.librarySelectedSongs()
    if (songs.length > 0) MusicPlayer.playList(songs, 0)
  }
  function openPlaylistInPlayer(id) {
    if (!id) return
    PlaylistModel.select(id)
    page.showPlaylist()
    SettingsBridge.musicPlayerHidden = false
  }
  Timer { id: libraryRefreshTimer; interval: 0; onTriggered: page.refreshLibrary() }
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
  // Playing a song from the list (double-click, Enter on the highlighted row, Play in the right-click menu, or
  // Enter on a song in the search page): the whole playlist plays on from there and any old list filter ends.
  // The list's own scroll position is left as it is.
  function playFrom(row) {
    const song = SongListModel.songAt(row)
    if (!song || !song.itemId) return
    // Stat the file again before playing: a song renamed or removed during this session turns red and is not
    // played (it is removed from the library on the next folder rescan / app start).
    SongListModel.refreshSong(song.itemId)
    const fresh = SongListModel.songById(song.itemId)
    if (!fresh || fresh.missing) return
    const songs = SongListModel.allShown()
    let start = songs.findIndex(s => s.itemId === song.itemId)
    if (start < 0) start = 0
    if (songs.length > 0) MusicPlayer.playList(songs, start)
    page.clearSearch()
  }
  function editTags(songs) {
    if (songs.length === 0) return
    tagEditor.start(songs)
    if (!tagEditor.opened) tagEditor.open()
  }
  function editLyrics(song) {
    if (song && song.path && song.path !== LyricsBridge.path) LyricsBridge.load(song)
    lyricEditor.start()
  }
  // There is no "all songs" view: the user makes playlists and adds folders to them (as on the other
  // pages). With no playlist open, the first one opens; with none at all, the list is empty.
  function showPlaylist() {
    let id = PlaylistModel.currentId
    if (id === "") {
      const all = PlaylistModel.all()
      if (all.length > 0) { PlaylistModel.select(all[0].id); id = PlaylistModel.currentId }
    }
    SongListModel.showPlaylist(id === "" ? "-" : id, id === "" ? [] : PlaylistModel.songsOf(id))
  }
  // Songs just added (Add folder, Add songs, files dropped on the window) go into the open playlist;
  // with no playlist yet, one named after the folder is made. Songs already in the library count too.
  // Settings > Music > watch folders: new songs in a folder-source playlist's folders join that playlist.
  // Only folders the playlist was explicitly given (PlaylistModel.foldersOf) count as a source. A manual
  // playlist that simply holds songs copied from a folder-source playlist must never watch that folder.
  function playlistFolders(id) {
    if (!id) return []
    const stored = PlaylistModel.foldersOf(id)
    return stored ? stored : []
  }
  function allPlaylistFolders() {
    const dirs = []
    for (const pl of PlaylistModel.all())
      for (const f of page.playlistFolders(pl.id))
        if (dirs.indexOf(f) < 0) dirs.push(f)
    return dirs
  }
  property var pendingWatch: null  // the playlists the next filesImported belongs to
  function refreshWatch() {
    if (!SettingsBridge.musicWatchFolders) { SongListModel.watchFolders([]); return }
    const dirs = []
    for (const pl of PlaylistModel.all())
      for (const f of page.playlistFolders(pl.id))
        if (dirs.indexOf(f) < 0) dirs.push(f)
    SongListModel.watchFolders(dirs)
  }
  Timer { id: watchRefresh; interval: 500; running: true; onTriggered: page.refreshWatch() }
  Connections {
    target: SongListModel
    function onNewSongsFound(roots, files) {
      if (!SettingsBridge.musicWatchFolders) return
      const targets = []
      for (const pl of PlaylistModel.all()) {
        const folders = page.playlistFolders(pl.id)
        if (roots.some(r => folders.indexOf(r) >= 0)) targets.push(pl.id)
      }
      if (targets.length === 0) return
      page.pendingWatch = targets
      LibraryModel.addFiles(files)  // answered by filesImported -> addImported
    }
  }
  Connections {
    target: SettingsBridge
    function onChanged() { watchRefresh.restart() }
  }
  Connections {
    target: PlaylistModel
    function onCountChanged() { watchRefresh.restart() }
    function onDataChanged() { watchRefresh.restart() }  // songs added or removed
  }
  function addWatched(paths) {
    const targets = page.pendingWatch
    page.pendingWatch = null
    SongListModel.reload()
    const ids = SongListModel.songsUnder(paths)
    for (const id of targets) {
      const have = PlaylistModel.songsOf(id)
      const fresh = ids.filter(i => have.indexOf(i) < 0)
      if (fresh.length > 0) PlaylistModel.addSongs(id, fresh)
    }
    if (ids.length > 0) LibraryModel.showStatus(ids.length === 1 ? "1 new song added" : ids.length + " new songs added")
  }
  function addImported(paths) {
    if (page.pendingWatch && paths && paths.length > 0) { page.addWatched(paths); return }
    if (!page.visible || !paths || paths.length === 0) return
    SongListModel.reload()
    const ids = SongListModel.songsUnder(paths)
    if (ids.length === 0) return
    let id = PlaylistModel.currentId
    if (id === "") {
      const name = String(paths[0]).replace(/[\\/]+$/, "").split(/[\\/]/).pop()
      id = PlaylistModel.create(paths.length === 1 && name ? name : "")
      PlaylistModel.select(id)
    }
    const have = PlaylistModel.songsOf(id)
    const fresh = ids.filter(i => have.indexOf(i) < 0)
    if (fresh.length > 0) PlaylistModel.addSongs(id, fresh)
    page.showPlaylist()
    watchRefresh.restart()
  }
  // ----- music folders: add them whole, rescan them in the background --------------------------------------
  property bool musicScanPending: false
  property bool musicScanSilent: true
  property bool openedRescan: false
  function startMusicRescan(folders, silent) {
    const list = []
    for (const raw of (folders || [])) {
      const f = String(raw)
      if (f !== "" && list.indexOf(f) < 0) list.push(f)
    }
    if (list.length === 0) {
      if (!silent) LibraryModel.showStatus("No folders to rescan")
      return
    }
    page.musicScanSilent = page.musicScanPending ? (page.musicScanSilent && silent) : silent
    page.musicScanPending = true
    LibraryModel.rescanMusicFolders(list)
  }
  function rescanAllMusic(silent) { page.startMusicRescan(page.allPlaylistFolders(), silent) }
  function rescanPlaylistMusic(id) {
    if (!id) { page.rescanAllMusic(false); return }
    const folders = page.playlistFolders(id)
    if (folders.length === 0) { LibraryModel.showStatus("This playlist has no folder to rescan"); return }
    page.startMusicRescan(folders, false)
  }
  function onMusicFoldersRescanned(result) {
    const wasSilent = page.musicScanSilent
    page.musicScanPending = false
    page.musicScanSilent = true
    if (!result) return
    if (!result.ok) {
      if (!wasSilent || result.add) LibraryModel.showStatus(result.error || "Could not scan the music folder.")
      return
    }
    const removed = (result.removedIds || []).map(String)
    const added = result.added || 0
    if (removed.length > 0) PlaylistModel.forgetSongs(removed)
    const changed = added > 0 || removed.length > 0
    if (changed || result.add) SongListModel.reload()
    const folders = (result.folders || []).map(String)
    if (result.add) {
      let id = PlaylistModel.currentId
      if (id === "") {
        const name = folders.length > 0 ? folders[0].replace(/[\\/]+$/, "").split(/[\\/]/).pop() : ""
        id = PlaylistModel.create(folders.length === 1 ? name : "")
      }
      if (id !== "") {
        PlaylistModel.addFolders(id, folders)
        const ids = SongListModel.songsUnder(folders)
        const have = PlaylistModel.songsOf(id)
        const fresh = ids.filter(i => have.indexOf(i) < 0)
        if (fresh.length > 0) PlaylistModel.addSongs(id, fresh)
        PlaylistModel.select(id)
      }
      page.showPlaylist()
    } else if (changed) {
      for (const pl of PlaylistModel.all()) {
        const plFolders = page.playlistFolders(pl.id)
        if (plFolders.length === 0) continue
        const ids = SongListModel.songsUnder(plFolders)
        const have = PlaylistModel.songsOf(pl.id)
        const fresh = ids.filter(i => have.indexOf(i) < 0)
        if (fresh.length > 0) PlaylistModel.addSongs(pl.id, fresh)
      }
      page.showPlaylist()
    }
    if (changed || result.add) {
      page.selection = page.selection.filter(r => r < SongListModel.count)
      page.refreshLibrary()
      watchRefresh.restart()
    }
    if (!wasSilent) {
      const gone = removed.length
      const parts = []
      if (added > 0) parts.push(added + (added === 1 ? " new song" : " new songs"))
      if (gone > 0) parts.push(gone + (gone === 1 ? " missing song removed" : " missing songs removed"))
      LibraryModel.showStatus(parts.length > 0 ? parts.join(", ") : "Folders are up to date")
    }
  }
  Connections {
    target: LibraryModel
    function onFolderImported(folder) { page.addImported([folder]) }
    function onFilesImported(paths) { page.addImported(paths) }
    function onMusicFoldersRescanned(result) { page.onMusicFoldersRescanned(result) }
  }
  function tabIndex(id) { return PlaylistModel.all().findIndex(p => p.id === id) }

  Component.onCompleted: {
    showPlaylist(); LyricsBridge.loadCurrent(); refreshLibrary()
    if (page.visible) {
      page.focusPrimary(); fitTimer.restart()
      if (!page.openedRescan) {
        page.openedRescan = true
        Qt.callLater(() => { if (page.visible) page.rescanAllMusic(true) })
      }
    }
  }
  Connections {
    target: SongListModel
    function onModelAboutToBeReset() { page.captureSongScroll() }
    function onModelReset() { page.restoreSongScroll(); libraryRefreshTimer.restart() }
    function onViewChanged() { page.songScrollContext = page.songContextKey(); libraryRefreshTimer.restart() }
    function onDataChanged() { libraryRefreshTimer.restart() }
  }
  Connections {
    target: PlaylistModel
    function onCurrentChanged() { page.selection = []; page.showPlaylist() }
  }
  Connections {  // a folder or files added to the library (Add folder, drops): show the new songs at once
    target: LibraryModel
    function onDataReset() { SongListModel.reload(); page.favoriteRevision++ }
    function onBigPictureChanged() { page.favoriteRevision++ }
    function onQueryChanged() { libraryRefreshTimer.restart() }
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

  readonly property bool songListFocused: songView.activeFocus
  Shortcut {
    sequence: "Space"
    enabled: page.visible && !page.songListFocused && !(page.Window.activeFocusItem instanceof TextInput)
             && !(page.Window.activeFocusItem instanceof TextEdit) && !tagEditor.opened && !lyricEditor.opened
             && !searchOverlay.visible
    onActivated: MusicPlayer.togglePause()
  }

  TagEditorDialog {
    id: tagEditor
    onSaved: (ids) => { for (const i of ids) SongListModel.refreshSong(i); MusicPlayer.refreshCurrentInfo() }
  }
  LyricEditorDialog { id: lyricEditor; onClosed: LyricsBridge.loadCurrent() }
  LyricShowcase {  // full-screen lyrics: a big cover and the lyrics, for when you only listen
    id: lyricShowcase
    mode: page.lyricMode
    coverUrl: page.coverUrl
    fontPx: Math.round(page.lyricPx(0) * 1.5)
    onMenuRequested: lyricMenu.popup()
  }

  // The songs being dragged (onto a playlist tab or the queue). Internal drag: only this page takes it.
  Rectangle {
    id: dragProxy
    property var songs: []
    visible: Drag.active
    z: 100
    width: dragLabel.implicitWidth + 24
    height: 30
    radius: 15
    color: ThemeBridge.tint
    Drag.keys: ["rancha/songs"]
    Drag.source: dragProxy
    Drag.hotSpot.x: 12
    Drag.hotSpot.y: 15
    Text {
      id: dragLabel
      anchors.centerIn: parent
      color: ThemeBridge.tintInk
      font.pixelSize: 13
      text: dragProxy.songs.length === 1 ? dragProxy.songs[0].title : dragProxy.songs.length + " songs"
    }
  }

  RMenu {
    id: librarySongMenu
    RMenuItem { text: "Play"; enabled: page.librarySelectedSongs().length > 0; onTriggered: page.playLibrarySelected() }
    RMenuItem { text: "Play next"; enabled: page.librarySelectedSongs().length > 0; onTriggered: MusicPlayer.enqueueNext(page.librarySelectedSongs()) }
    RMenuItem { text: "Add to queue"; hint: "Middle click"; enabled: page.librarySelectedSongs().length > 0; onTriggered: MusicPlayer.enqueue(page.librarySelectedSongs()) }
    RMenuItem {
      text: {
        page.favoriteRevision
        return page.allFavorite(page.librarySelectedIds()) ? "Remove from favorites" : "Add to favorites"
      }
      onTriggered: page.toggleFavoriteIds(page.librarySelectedIds())
    }
    RMenuSeparator {}
    RMenu {
      id: libraryAddToMenu
      title: "Add to playlist"
      RMenuItem { text: "New playlist…"; onTriggered: PlaylistModel.create("", page.librarySelectedIds()) }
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
            const ids = page.librarySelectedIds()
            return ids.length > 0 && PlaylistModel.hasAll(playlistId, ids)
          }
          onTriggered: PlaylistModel.toggleSongs(playlistId, page.librarySelectedIds())
        }
        onObjectAdded: (index, object) => libraryAddToMenu.insertItem(index + 2, object)
        onObjectRemoved: (index, object) => libraryAddToMenu.removeItem(object)
      }
    }
    RMenuSeparator {}
    RMenuItem { text: "Edit tags…"; enabled: page.librarySelectedIds().length > 0; onTriggered: page.editTags(page.librarySelectedSongs()) }
    RMenuItem { text: "Edit lyrics…"; enabled: page.librarySelectedIds().length === 1; onTriggered: page.editLyrics(page.librarySelectedSongs()[0]) }
    RMenuItem {
      text: "Rename file…"
      iconName: "edit"
      enabled: page.librarySelectedIds().length === 1
      onTriggered: musicRenameDialog.start(page.librarySelectedIds()[0])
    }
    RMenuItem {
      text: "Move on disk…"
      iconName: "folder"
      enabled: page.librarySelectedIds().length > 0
      onTriggered: musicMoveDialog.start(page.librarySelectedIds())
    }
    RMenuItem {
      text: "Copy on disk…"
      iconName: "folder"
      enabled: page.librarySelectedIds().length > 0
      onTriggered: musicMoveDialog.startCopy(page.librarySelectedIds())
    }
    RMenuItem {
      text: "Add shortcut to collection…"
      iconName: "pin"
      tone: "shortcut"
      enabled: page.librarySelectedIds().length > 0
      onTriggered: musicShortcutDialog.start(page.librarySelectedIds())
    }
    RMenuSeparator {}
    RMenu {
      id: libraryRateMenu
      title: "Rating"
      Instantiator {
        model: [5, 4, 3, 2, 1, 0]
        delegate: RMenuItem {
          required property int modelData
          text: modelData === 0 ? "No rating" : "★".repeat(modelData)
          onTriggered: { for (const id of page.librarySelectedIds()) SongListModel.setRating(id, modelData) }
        }
        onObjectAdded: (index, object) => libraryRateMenu.insertItem(index, object)
        onObjectRemoved: (index, object) => libraryRateMenu.removeItem(object)
      }
    }
    RMenuSeparator {}
    RMenuItem {
      text: "Remove"
      iconName: "eyeOff"
      tone: "remove"
      visible: page.removableIds(page.librarySelectedIds()).length > 0
      height: visible ? implicitHeight : 0
      enabled: page.removableIds(page.librarySelectedIds()).length > 0
      onTriggered: page.removeLibraryEntries(page.removableIds(page.librarySelectedIds()))
    }
    RMenuItem {
      text: "DELETE"
      iconName: "trash"
      tone: "danger"
      visible: page.deleteTargetIds(page.librarySelectedIds()).length > 0
      height: visible ? implicitHeight : 0
      enabled: page.deleteTargetIds(page.librarySelectedIds()).length > 0
      onTriggered: musicDeleteDialog.start(page.deleteTargetIds(page.librarySelectedIds()))
    }
  }

  ColumnLayout {
    anchors.fill: parent
    spacing: 0

    // Fixed row: the Hide / Show player button stays visible in both states.
    RowLayout {
      Layout.fillWidth: true
      Layout.leftMargin: 16
      Layout.rightMargin: 16
      Layout.topMargin: 8
      Layout.bottomMargin: 2
      spacing: 8
      Item { Layout.fillWidth: true }
      RButton {
        id: playerToggle
        small: true
        icon: page.playerHidden ? "expand" : "collapse"
        text: page.playerHidden ? "Show music player" : "Hide music player"
        tip: page.playerHidden ? "Bring the queue, song list and lyrics back"
                               : "Hide the player panes and browse songs as a library"
        onClicked: SettingsBridge.musicPlayerHidden = !SettingsBridge.musicPlayerHidden
      }
    }

    Item {
      id: stage
      Layout.fillWidth: true
      Layout.fillHeight: true
      clip: true

      // The song library takes the player's place while it is hidden (and is revealed as the player slides away).
      MusicLibraryView {
        id: musicLibraryView
        anchors.fill: parent
        visible: page.libraryReveal > 0.001 || page.playerHidden
        opacity: Math.min(1, page.libraryReveal / 0.55)
        scale: 0.985 + 0.015 * page.libraryReveal
        transformOrigin: Item.Center
        enabled: page.playerHidden
        viewMode: page.viewMode
        cardWidth: page.cardWidth
        songs: page.librarySongs
        onSongActivated: (index) => page.playLibrarySong(index)
        onMenuRequested: (index) => librarySongMenu.popup()
        onPlaylistOpenRequested: (playlistId) => page.openPlaylistInPlayer(playlistId)
      }

      ColumnLayout {
        id: playerStage
        width: stage.width
        height: stage.height
        visible: page.libraryReveal < 0.999 || !page.playerHidden
        y: page.libraryReveal * stage.height
        opacity: page.libraryReveal <= 0.78 ? 1 : Math.max(0, 1 - (page.libraryReveal - 0.78) / 0.22)
        enabled: !page.playerHidden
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
        id: tabFlick
        Layout.fillWidth: true
        implicitHeight: 34
        contentWidth: tabRow.implicitWidth
        clip: true
        flickableDirection: Flickable.HorizontalFlick
        boundsBehavior: Flickable.StopAtBounds
        SmoothWheel {
          flickable: tabFlick
          verticalEnabled: false
        }
        Row {
          id: tabRow
          spacing: 6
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
        // Never show a Linux package hint to a Windows user: the Windows build bundles libmpv-2.dll.
        text: !MusicPlayer.available
              ? (Qt.platform.os === "windows"
                 ? "The music player is not available in this build: libmpv-2.dll is missing from the installation."
                 : "Playback needs libmpv (on Arch: sudo pacman -S mpv). The library still works.")
              : MusicPlayer.error
      }
    }

    SplitView {
      id: split
      Layout.fillWidth: true
      Layout.fillHeight: true
      orientation: Qt.Horizontal
      // pane widths are remembered: saved once a drag on a pane edge ends, so the Music page opens as it was left
      onResizingChanged: {
        if (resizing) return
        if (queuePane.visible) SettingsBridge.musicQueueWidth = Math.round(queuePane.width)
        SettingsBridge.musicNowWidth = Math.round(nowPane.width)
      }
      handle: Rectangle {
        implicitWidth: 10
        color: SplitHandle.pressed || SplitHandle.hovered ? page.accentSoft : "transparent"
        // a thin line in the middle and a resize cursor, so the pane edges are easy to find and grab
        Rectangle { anchors.centerIn: parent; width: parent.SplitHandle.pressed || parent.SplitHandle.hovered ? 2 : 1; height: parent.height; color: parent.SplitHandle.pressed || parent.SplitHandle.hovered ? ThemeBridge.tint : ThemeBridge.border }
        HoverHandler { cursorShape: Qt.SizeHorCursor }
      }

      // ===== left: the queue =====
      Item {
        // hidden with the button left of the list title (saved in Settings), so only the songs show
        visible: SettingsBridge.musicShowQueue
        id: queuePane
        // right-click anywhere in the queue pane (empty part, header): the queue's own menu items
        MouseArea {
          anchors.fill: parent
          z: -1
          acceptedButtons: Qt.RightButton
          onClicked: { queueMenu.row = -1; queueMenu.popup() }
        }
        SplitView.preferredWidth: SettingsBridge.musicQueueWidth  // remembered; saved when a drag ends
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
              text: "Queue" + (MusicPlayer.queue.length ? "  •  " + MusicPlayer.queue.length + "  •  " + page.queueLengthText : "")
              color: ThemeBridge.text
              font.family: ThemeBridge.fontBold
              font.weight: Font.DemiBold
              font.pixelSize: 15
            }
            RButton { icon: "trash"; small: true; tip: "Clear the queue"; visible: MusicPlayer.queue.length > 0; onClicked: page.clearQueueWithUndo() }
          }
          ListView {
            id: queueView
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            property int dropAt: -1  // while a queued song is dragged: the row it lands on
            model: MusicPlayer.queue
            ScrollBar.vertical: RScrollBar {}
            SmoothWheel { flickable: queueView }
            delegate: Rectangle {
              id: qRow
              required property var modelData
              required property int index
              width: queueView.width
              height: 46
              radius: ThemeBridge.radiusSmall
              color: modelData.current ? page.accentSoft : qArea.containsMouse ? page.tint : "transparent"
              border.width: queueView.dropAt === index && !qArea.moving ? 2 : 0
              border.color: ThemeBridge.tint
              opacity: qArea.moving ? 0.5 : 1
              // the song's own cover, small; a note icon when it has none
              Rectangle {
                id: qCover
                anchors.left: parent.left
                anchors.leftMargin: 4
                anchors.verticalCenter: parent.verticalCenter
                width: 38
                height: 38
                radius: 4
                color: page.tint
                clip: true
                Icon { anchors.centerIn: parent; name: "note"; size: 16; color: ThemeBridge.textDim; visible: qImage.status !== Image.Ready }
                Image {
                  id: qImage
                  anchors.fill: parent
                  asynchronous: true
                  cache: true
                  fillMode: Image.PreserveAspectCrop
                  sourceSize: Qt.size(76, 76)
                  source: qRow.modelData.path ? "image://rancha-songcover/" + encodeURIComponent(qRow.modelData.path) : ""
                }
              }
              Column {
                anchors.fill: parent
                anchors.leftMargin: qCover.width + 12
                anchors.rightMargin: 8
                anchors.topMargin: 6
                Text { width: parent.width; elide: Text.ElideRight; text: qRow.modelData.title; color: ThemeBridge.text; font.pixelSize: 13 }
                Text { width: parent.width; elide: Text.ElideRight; text: qRow.modelData.artist; color: ThemeBridge.textDim; font.pixelSize: 12 }
              }
              MouseArea {
                id: qArea
                anchors.fill: parent
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
                preventStealing: true
                cursorShape: moving ? Qt.ClosedHandCursor : Qt.ArrowCursor
                // hold and drag a song up or down to move it in the queue (the row it lands on is outlined)
                property real pressY: 0
                property bool moving: false
                onPressed: (mouse) => { pressY = mouse.y; moving = false }
                onPositionChanged: (mouse) => {
                  if (!pressed || !(pressedButtons & Qt.LeftButton)) return
                  if (!moving && Math.abs(mouse.y - pressY) < 6) return
                  if (!moving) SoundBridge.play("lift")  // picked up, like the cards
                  moving = true
                  const p = mapToItem(queueView.contentItem, mouse.x, mouse.y)
                  let to = queueView.indexAt(10, p.y)
                  if (to < 0) to = p.y < 0 ? 0 : queueView.count - 1
                  queueView.dropAt = to
                }
                onReleased: {
                  if (moving && queueView.dropAt >= 0 && queueView.dropAt !== qRow.index) {
                    MusicPlayer.moveEntry(qRow.index, queueView.dropAt)
                    SoundBridge.play("drop")
                  }
                  moving = false
                  queueView.dropAt = -1
                }
                onCanceled: { moving = false; queueView.dropAt = -1 }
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
                const songs = (drop.source && drop.source.songs) ? drop.source.songs : dragProxy.songs
                if (songs.length) MusicPlayer.enqueue(songs)
                drop.accept()
              }
              Rectangle {
                anchors.fill: parent
                radius: ThemeBridge.radiusSmall
                color: "transparent"
                border.width: 2
                border.color: ThemeBridge.tint
                visible: queueDrop.containsDrag
              }
            }
          }
        }
        RMenu {
          id: queueMenu
          property int row: -1  // -1: opened on the empty part of the pane, so only the queue's own items show
          readonly property bool onSong: row >= 0
          readonly property string songId: {
            if (row < 0 || row >= MusicPlayer.queue.length) return ""
            const q = MusicPlayer.queue[row]
            return q && q.itemId ? q.itemId : ""
          }
          RMenuItem { visible: queueMenu.onSong; height: visible ? implicitHeight : 0; text: "Play"; onTriggered: MusicPlayer.playAt(queueMenu.row) }
          RMenuItem {
            visible: queueMenu.onSong && queueMenu.songId !== ""
            height: visible ? implicitHeight : 0
            text: {
              page.favoriteRevision
              return page.allFavorite([queueMenu.songId]) ? "Remove from favorites" : "Add to favorites"
            }
            onTriggered: page.toggleFavoriteIds([queueMenu.songId])
          }
          RMenuItem { visible: queueMenu.onSong; height: visible ? implicitHeight : 0; text: "Move up"; sound: "queue_move"; enabled: queueMenu.row > 0; onTriggered: MusicPlayer.moveEntry(queueMenu.row, queueMenu.row - 1) }
          RMenuItem { visible: queueMenu.onSong; height: visible ? implicitHeight : 0; text: "Move down"; sound: "queue_move"; enabled: queueMenu.row < MusicPlayer.queue.length - 1; onTriggered: MusicPlayer.moveEntry(queueMenu.row, queueMenu.row + 1) }
          RMenuItem { visible: queueMenu.onSong; height: visible ? implicitHeight : 0; text: "Remove"; hint: "Middle click"; danger: true; onTriggered: MusicPlayer.removeAt(queueMenu.row) }
          // the queue's own items: always at the end, a little apart from the song's items
          RMenuSeparator { visible: queueMenu.onSong; height: visible ? implicitHeight + 6 : 0 }
          RMenuItem {
            text: "Use the queue"
            showCheck: true
            on: SettingsBridge.musicUseQueue
            onTriggered: SettingsBridge.musicUseQueue = !SettingsBridge.musicUseQueue
          }
          RMenuItem { text: "Shuffle"; showCheck: true; on: MusicPlayer.shuffle; onTriggered: MusicPlayer.shuffle = !MusicPlayer.shuffle }
          RMenuItem { text: "Repeat this song"; showCheck: true; on: MusicPlayer.repeat === "one"; onTriggered: MusicPlayer.repeat = MusicPlayer.repeat === "one" ? "off" : "one" }
          RMenuItem { text: "Repeat the list"; showCheck: true; on: MusicPlayer.repeat === "all"; onTriggered: MusicPlayer.repeat = MusicPlayer.repeat === "all" ? "off" : "all" }
          RMenuItem { text: "Stop after current song"; showCheck: true; on: MusicPlayer.stopAfterCurrent; enabled: MusicPlayer.loaded; onTriggered: MusicPlayer.stopAfterCurrent = !MusicPlayer.stopAfterCurrent }
          RMenuSeparator {}
          RMenuItem { text: "Clear the queue"; danger: true; enabled: MusicPlayer.queue.length > 0; onTriggered: page.clearQueueWithUndo() }
          RMenuItem { text: "Hide the queue"; onTriggered: SettingsBridge.musicShowQueue = false }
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
            // show or hide the queue pane; the word "Queue" says what the button is for. When the pane is
            // hidden and a song is queued, the button gives a short accent blink (queueBlinkAnim).
            Item {
              Layout.preferredWidth: queueToggle.implicitWidth
              Layout.preferredHeight: queueToggle.implicitHeight
              RButton {
                id: queueToggle
                anchors.fill: parent
                icon: SettingsBridge.musicShowQueue ? "collapse" : "expand"
                text: "Queue"
                small: true
                tip: SettingsBridge.musicShowQueue ? "Hide the queue" : "Show the queue"
                onClicked: SettingsBridge.musicShowQueue = !SettingsBridge.musicShowQueue
              }
              Rectangle {
                id: queueBlink
                anchors.fill: parent
                radius: ThemeBridge.radiusSmall
                color: "transparent"
                border.width: 2
                border.color: ThemeBridge.tint
                opacity: 0
                visible: opacity > 0
                SequentialAnimation {
                  id: queueBlinkAnim
                  // the target is spelled out with an id: inside an animation `parent` is not this rectangle
                  NumberAnimation { target: queueBlink; property: "opacity"; from: 0; to: 0.9; duration: 130 }
                  NumberAnimation { target: queueBlink; property: "opacity"; from: 0.9; to: 0; duration: 220 }
                  NumberAnimation { target: queueBlink; property: "opacity"; from: 0; to: 0.9; duration: 130 }
                  NumberAnimation { target: queueBlink; property: "opacity"; from: 0.9; to: 0; duration: 300 }
                }
              }
            }
            Text {
              Layout.maximumWidth: Math.max(140, Math.round(page.width * 0.32))
              elide: Text.ElideRight
              text: (PlaylistModel.currentId === "" ? "No playlist" : PlaylistModel.currentName) + "  •  " + SongListModel.count
                    + (SongListModel.count === 1 ? " song" : " songs")
              color: ThemeBridge.text
              font.family: ThemeBridge.fontBold
              font.weight: Font.DemiBold
              font.pixelSize: 15
            }
            // A song was added to the queue: a small note right after the playlist name and count, fading away
            // on its own. Hidden when unused so it takes no room in the row.
            Rectangle {
              id: queueToast
              visible: opacity > 0
              opacity: 0
              implicitWidth: Math.min(380, queueToastRow.implicitWidth + 20)
              implicitHeight: 28
              Layout.preferredWidth: implicitWidth
              Layout.preferredHeight: implicitHeight
              radius: ThemeBridge.radiusSmall
              color: ThemeBridge.surface2
              border.width: 1
              border.color: ThemeBridge.border
              Behavior on opacity { NumberAnimation { duration: ThemeBridge.fastMs } }

              property bool undoMode: false
              function show(title, count, next) {
                undoMode = false
                queueToastText.text = count === 1
                    ? "Added to queue" + (next ? " (next)" : "") + ": " + title
                    : count + " songs added to queue" + (next ? " (next)" : "")
                opacity = 1
                hideTimer.restart()
              }
              function showUndo(count) {
                undoMode = true
                queueToastText.text = count === 1 ? "Queue cleared: 1 song" : "Queue cleared: " + count + " songs"
                opacity = 1
                hideTimer.restart()
              }
              Timer { id: hideTimer; interval: 2600; onTriggered: queueToast.opacity = 0 }
              RowLayout {
                id: queueToastRow
                anchors.fill: parent
                anchors.leftMargin: 10
                anchors.rightMargin: 10
                spacing: 6
                Icon { name: "queue"; size: 14; color: ThemeBridge.tint; Layout.alignment: Qt.AlignVCenter }
                Text {
                  id: queueToastText
                  Layout.fillWidth: true
                  elide: Text.ElideRight
                  color: ThemeBridge.text
                  font.pixelSize: 12
                }
                Text {  // Undo the clear: puts the songs back at the front of the queue
                  visible: queueToast.undoMode
                  text: "Undo"
                  color: ThemeBridge.tint
                  font.pixelSize: 12
                  font.weight: Font.DemiBold
                  MouseArea {
                    anchors.fill: parent
                    anchors.margins: -6
                    cursorShape: Qt.PointingHandCursor
                    onClicked: { MusicPlayer.undoClearQueue(); queueToast.opacity = 0; hideTimer.stop() }
                  }
                }
              }
            }
            Item { Layout.fillWidth: true }
            // The search page (Tauon style): type letters on the keyboard or press this button.
            RButton {
              icon: "search"
              small: true
              tip: "Search songs (or just type on the keyboard)"
              onClicked: page.openSearch("")
            }
            // row height, covers, striped rows and the column widths (the same dialog as the header menu)
            RButton {
              icon: "edit"
              small: true
              tip: "Edit layout: row height, cover, column widths…"
              onClicked: layoutDialog.open()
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
            keyNavigationEnabled: false
            Keys.onPressed: (event) => { page.handleListKey(event) }
            model: SongListModel
            contentWidth: Math.max(width, page.rowWidth)
            flickableDirection: Flickable.AutoFlickIfNeeded
            boundsBehavior: Flickable.StopAtBounds
            headerPositioning: ListView.OverlayHeader
            ScrollBar.vertical: RScrollBar {}
            ScrollBar.horizontal: RScrollBar {}
            SmoothWheel { flickable: songView }
            // the list got its width (first show, window or pane resize): share the width between the columns
            onWidthChanged: if (width > 0) fitWidthTimer.restart()

            header: Rectangle {
              z: 3
              width: Math.max(songView.width, page.rowWidth)
              height: 36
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
                    height: 36
                    Text {
                      anchors.verticalCenter: parent.verticalCenter
                      x: 10
                      width: parent.width - 28
                      elide: Text.ElideRight
                      text: SongListModel.columnName(head.modelData)
                      color: SongListModel.sortColumn === head.modelData ? ThemeBridge.text : ThemeBridge.textDim
                      font.pixelSize: 13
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
                    MouseArea {  // drag the right edge: this column grows, the next one gives way (like a table)
                      id: grip
                      width: 14
                      height: parent.height
                      x: parent.width - width / 2
                      z: 5
                      hoverEnabled: true
                      preventStealing: true
                      enabled: head.modelData !== "cover"
                      cursorShape: Qt.SizeHorCursor
                      readonly property string nextCol: {
                        const cols = SongListModel.columns
                        const i = cols.indexOf(head.modelData)
                        return i >= 0 && i + 1 < cols.length ? cols[i + 1] : ""
                      }
                      property real startX: 0
                      property real startW: 0
                      property real startNextW: 0
                      property string dragNext: ""
                      onPressed: (mouse) => {
                        startX = mapToItem(page, mouse.x, 0).x
                        startW = head.width
                        dragNext = nextCol !== "cover" ? nextCol : ""
                        startNextW = dragNext !== "" ? page.colWidth(dragNext) : 0
                      }
                      onPositionChanged: (mouse) => {
                        if (!grip.pressed) return  // hover also moves; only a held grip resizes
                        const minW = 56
                        let w = Math.max(minW, Math.round(startW + mapToItem(page, mouse.x, 0).x - startX))
                        const lw = Object.assign({}, page.liveWidths)
                        if (dragNext !== "") {
                          let nw = startNextW - (w - startW)
                          if (nw < minW) { nw = minW; w = startW + (startNextW - minW) }
                          lw[dragNext] = nw
                        }
                        lw[head.modelData] = w
                        page.liveWidths = lw
                      }
                      // keep the new widths: save them, then drop the live values only once the model has them
                      function commitWidth() {
                        const pairs = []
                        if (dragNext !== "" && page.liveWidths[dragNext] !== undefined) pairs.push([dragNext, page.liveWidths[dragNext]])
                        if (page.liveWidths[head.modelData] !== undefined) pairs.push([head.modelData, page.liveWidths[head.modelData]])
                        if (pairs.length === 0) return
                        const lw = Object.assign({}, page.liveWidths)
                        for (const p of pairs) { SongListModel.setColumnWidth(p[0], p[1]); delete lw[p[0]] }
                        page.liveWidths = lw
                      }
                      onReleased: commitWidth()
                      onCanceled: commitWidth()
                    }
                    Rectangle {
                      anchors.right: parent.right
                      anchors.verticalCenter: parent.verticalCenter
                      width: grip.containsMouse || grip.pressed ? 2 : 1
                      height: grip.containsMouse || grip.pressed ? parent.height - 6 : 16
                      color: grip.containsMouse || grip.pressed ? ThemeBridge.tint : ThemeBridge.border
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
              opacity: 1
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
                    LyricKindIcon {  // word / line / plain as a small drawn mark instead of a word
                      visible: cell.column === "lyrics" && kind !== ""
                      kind: cell.column === "lyrics" ? cell.modelData : ""
                      accent: songRow.playing ? ThemeBridge.tint : ThemeBridge.tint
                      anchors.verticalCenter: parent.verticalCenter
                      x: 10
                    }
                    Text {
                      visible: cell.column !== "cover" && cell.column !== "lyrics"
                      anchors.verticalCenter: parent.verticalCenter
                      x: 10
                      width: parent.width - 16
                      elide: Text.ElideRight
                      text: cell.modelData
                      color: songRow.playing ? ThemeBridge.tint
                             : songRow.missing && cell.column === "title" ? "#ff6b6b"
                             : cell.column === "title" ? ThemeBridge.text : ThemeBridge.textDim
                      font.pixelSize: 14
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
                  if (mouse.button === Qt.MiddleButton) {
                    const s = SongListModel.songAt(songRow.index)
                    if (s && s.itemId) {
                      SongListModel.refreshSong(s.itemId)
                      const fresh = SongListModel.songById(s.itemId)
                      if (fresh && !fresh.missing) MusicPlayer.enqueue([fresh])
                    }
                    return
                  }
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
                  if (drag.active) dragProxy.Drag.active = true
                  else dragProxy.Drag.drop()  // drop() itself ends the drag; turning Drag.active off first cancelled the drop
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
        MusicLayoutDialog { id: layoutDialog; onFitColumnsRequested: page.fitColumns() }

        RMenu {
          id: songMenu
          RMenuItem {
            text: "Play"
            onTriggered: {
              const s = page.selectedSongs()
              if (s.length > 1) { MusicPlayer.playList(s, 0); page.clearSearch() } else page.playFrom(page.selection[0])
            }
          }
          RMenuItem { text: "Play next"; onTriggered: MusicPlayer.enqueueNext(page.selectedSongs()) }
          RMenuItem { text: "Add to queue"; hint: "Middle click"; onTriggered: MusicPlayer.enqueue(page.selectedSongs()) }
          RMenuItem {
            text: {
              page.favoriteRevision
              return page.allFavorite(page.selectedIds()) ? "Remove from favorites" : "Add to favorites"
            }
            onTriggered: page.toggleFavoriteIds(page.selectedIds())
          }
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
                showCheck: true
                on: {
                  PlaylistModel.revision
                  const ids = page.selectedIds()
                  return ids.length > 0 && PlaylistModel.hasAll(playlistId, ids)
                }
                onTriggered: PlaylistModel.toggleSongs(playlistId, page.selectedIds())
              }
              onObjectAdded: (index, object) => addToMenu.insertItem(index + 2, object)
              onObjectRemoved: (index, object) => addToMenu.removeItem(object)
            }
          }
          RMenuItem {
            text: "Remove from playlist"
            danger: true
            visible: PlaylistModel.currentId !== "" && page.playlistRemovableIds().length > 0
            height: visible ? implicitHeight : 0
            enabled: PlaylistModel.currentId !== "" && page.playlistRemovableIds().length > 0
            onTriggered: PlaylistModel.removeSongs(PlaylistModel.currentId, page.playlistRemovableIds())
          }
          RMenuSeparator {}
          RMenuItem { text: "Edit tags…"; onTriggered: page.editTags(page.selectedSongs()) }
          RMenuItem { text: "Edit lyrics…"; enabled: page.selection.length === 1; onTriggered: page.editLyrics(page.selectedSongs()[0]) }
          RMenuItem {
            text: "Rename file…"
            iconName: "edit"
            enabled: page.selectedRowIds().length === 1
            onTriggered: musicRenameDialog.start(page.selectedRowIds()[0])
          }
          RMenuItem {
            text: "Move on disk…"
            iconName: "folder"
            enabled: page.selectedRowIds().length > 0
            onTriggered: musicMoveDialog.start(page.selectedRowIds())
          }
          RMenuItem {
            text: "Copy on disk…"
            iconName: "folder"
            enabled: page.selectedRowIds().length > 0
            onTriggered: musicMoveDialog.startCopy(page.selectedRowIds())
          }
          RMenuItem {
            text: "Add shortcut to collection…"
            iconName: "pin"
            tone: "shortcut"
            enabled: page.selectedRowIds().length > 0
            onTriggered: musicShortcutDialog.start(page.selectedRowIds())
          }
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
          RMenuSeparator {}
          RMenuItem {
            text: "Remove"
            iconName: "eyeOff"
            tone: "remove"
            visible: page.removableIds(page.selectedRowIds()).length > 0
            height: visible ? implicitHeight : 0
            enabled: page.removableIds(page.selectedRowIds()).length > 0
            onTriggered: page.removeLibraryEntries(page.removableIds(page.selectedRowIds()))
          }
          RMenuItem {
            text: "DELETE"
            iconName: "trash"
            tone: "danger"
            visible: page.deleteTargetIds(page.selectedRowIds()).length > 0
            height: visible ? implicitHeight : 0
            enabled: page.deleteTargetIds(page.selectedRowIds()).length > 0
            onTriggered: musicDeleteDialog.start(page.deleteTargetIds(page.selectedRowIds()))
          }
        }
      }

      // ===== right: now playing + lyrics =====
      Item {
        id: nowPane
        SplitView.preferredWidth: SettingsBridge.musicNowWidth  // remembered; saved when a drag ends
        SplitView.minimumWidth: 280
        // right-click on the pane's empty part / header: the lyric menu (the lyrics handle their own clicks)
        MouseArea {
          anchors.fill: parent
          z: -1
          acceptedButtons: Qt.RightButton
          onClicked: lyricMenu.popup()
        }
        ColumnLayout {
          id: nowPaneCol
          anchors.fill: parent
          anchors.margins: 10
          spacing: 8
          GridLayout {
            id: nowHead
            // with the lyrics open the cover and the song's details are hidden: the pane is the lyrics alone
            // (the song itself sits in the bottom player bar)
            visible: !page.showLyrics
            Layout.fillWidth: true
            // with the lyrics hidden the cover, title and artist sit lower, near the middle, so the pane is not
            // all empty space below them
            Layout.topMargin: Math.max(0, (nowPaneCol.height - nowHead.implicitHeight) * 0.3)
            Behavior on Layout.topMargin { NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }
            columns: 1
            rowSpacing: 8
            Rectangle {
              id: coverBox
              // a big square that follows the pane and leaves room for the song name below it
              readonly property real side: Math.max(80, Math.min(nowPaneCol.width, nowPaneCol.height - 90))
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
            ColumnLayout {
              Layout.fillWidth: true
              Layout.alignment: Qt.AlignTop
              spacing: 4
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
            }
          }
          // The lyric controls: the three lyric kinds in one compact switch and the manual sync nudge. They are
          // always here; search, full-screen and the other options are in the right-click menu of the pane.
          RowLayout {
            Layout.fillWidth: true
            visible: page.showLyrics && MusicPlayer.loaded
            spacing: 8
            Rectangle {
              visible: LyricsBridge.status === "found"
              implicitWidth: modeRow.implicitWidth + 4
              implicitHeight: modeRow.implicitHeight + 4
              radius: ThemeBridge.radiusSmall
              color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.06)
              Row {
                id: modeRow
                anchors.centerIn: parent
                spacing: 0
                LyricModeButton { mode: "plain"; on: page.lyricMode === "plain"; tip: "Plain text"; onPicked: page.setLyricMode("plain") }
                LyricModeButton { mode: "line"; on: page.lyricMode === "line"; available: LyricsBridge.synced; tip: LyricsBridge.synced ? "Synced by line" : "No line sync for this song"; onPicked: if (available) page.setLyricMode("line") }
                LyricModeButton { mode: "word"; on: page.lyricMode === "word"; available: LyricsBridge.wordSynced; tip: LyricsBridge.wordSynced ? "Synced word by word" : "No word sync for this song"; onPicked: if (available) page.setLyricMode("word") }
              }
            }
            Item { Layout.fillWidth: true }
            RowLayout {
              spacing: 2
              visible: LyricsBridge.status === "found" && LyricsBridge.synced
              RButton { text: "−0.1"; small: true; tip: "Lyrics a little later"; onClicked: LyricsBridge.nudge(-100) }
              Text {
                Layout.minimumWidth: 38
                horizontalAlignment: Text.AlignHCenter
                text: (LyricsBridge.offsetMs > 0 ? "+" : "") + (LyricsBridge.offsetMs / 1000).toFixed(1) + " s"
                color: LyricsBridge.offsetMs === 0 ? ThemeBridge.textDim : ThemeBridge.tint
                font.pixelSize: 12
                MouseArea {  // click the value to put the sync back
                  anchors.fill: parent
                  enabled: LyricsBridge.offsetMs !== 0
                  cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                  onClicked: LyricsBridge.offsetMs = 0
                }
              }
              RButton { text: "+0.1"; small: true; tip: "Lyrics a little sooner"; onClicked: LyricsBridge.nudge(100) }
            }
          }

          LyricView {
            id: lyricView
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: page.showLyrics
            mode: page.lyricMode
            fontPx: page.lyricPx(width)
            onMenuRequested: lyricMenu.popup()
          }
          Item { Layout.fillHeight: true; visible: !page.showLyrics }

          RMenu {
            id: lyricMenu
            RMenuItem { text: "Plain text"; showCheck: true; on: page.lyricMode === "plain"; enabled: LyricsBridge.status === "found"; onTriggered: page.setLyricMode("plain") }
            RMenuItem { text: "Synced by line"; showCheck: true; on: page.lyricMode === "line"; enabled: LyricsBridge.synced; onTriggered: page.setLyricMode("line") }
            RMenuItem { text: "Synced word by word"; showCheck: true; on: page.lyricMode === "word"; enabled: LyricsBridge.wordSynced; onTriggered: page.setLyricMode("word") }
            RMenuSeparator {}
            RMenuItem { text: "Small text"; showCheck: true; on: SettingsBridge.musicLyricSize === "small"; onTriggered: SettingsBridge.musicLyricSize = "small" }
            RMenuItem { text: "Medium text"; showCheck: true; on: SettingsBridge.musicLyricSize === "medium"; onTriggered: SettingsBridge.musicLyricSize = "medium" }
            RMenuItem { text: "Large text"; showCheck: true; on: SettingsBridge.musicLyricSize === "large"; onTriggered: SettingsBridge.musicLyricSize = "large" }
            RMenuSeparator {}
            RMenuItem { text: "Stop after current song"; showCheck: true; on: MusicPlayer.stopAfterCurrent; enabled: MusicPlayer.loaded; onTriggered: MusicPlayer.stopAfterCurrent = !MusicPlayer.stopAfterCurrent }
            RMenuItem { text: "Full-screen lyrics"; enabled: MusicPlayer.loaded; onTriggered: lyricShowcase.open() }
            RMenuItem { text: "Find lyrics"; enabled: MusicPlayer.loaded; onTriggered: LyricsBridge.search() }
            RMenuItem { text: "Edit lyrics…"; enabled: MusicPlayer.loaded; onTriggered: lyricEditor.start() }
            RMenuItem { text: "Put the sync back"; enabled: LyricsBridge.offsetMs !== 0; onTriggered: LyricsBridge.offsetMs = 0 }
            RMenuSeparator {}
            RMenuItem { text: "Music settings…"; onTriggered: page.musicSettingsRequested() }
          }
        }
      }
    }

      }  // playerStage
    }  // stage

    // ===== bottom: the player bar =====
    // Top row: the song (cover, title, artist), the transport buttons in the middle and the volume / lyrics /
    // mini player buttons; bottom row: a wide seek bar with "00:34 / 02:58" that grows with the window. It
    // stays right of the sidebar: it is part of the Music page.
    Rectangle {
      id: bar
      Layout.fillWidth: true
      implicitHeight: 104
      color: Qt.rgba(ThemeBridge.surface.r, ThemeBridge.surface.g, ThemeBridge.surface.b, 0.9)
      Rectangle { width: parent.width; height: 1; color: ThemeBridge.border }
      // The mouse wheel over the player bar changes the volume (the slider stays for direct jumps).
      WheelHandler { onWheel: (event) => page.stepVolume(event.angleDelta.y) }
      // both side blocks are equally wide, so the transport buttons sit in the middle of the bar; they
      // follow the window width
      readonly property real sideWidth: Math.max(190, Math.min(340, Math.round(width * 0.22)))
      ColumnLayout {
        anchors.fill: parent
        anchors.leftMargin: 16
        anchors.rightMargin: 16
        anchors.topMargin: 8
        anchors.bottomMargin: 10
        spacing: 4

        RowLayout {
          Layout.fillWidth: true
          Layout.fillHeight: true
          spacing: 12

        // the song in the bar: cover, title and artist. A click shows it in the song list (switching to a
        // playlist that has it when the open one does not).
        Item {
          Layout.preferredWidth: bar.sideWidth
          Layout.fillHeight: true
          RowLayout {
            anchors.fill: parent
            spacing: 10
            Rectangle {
              Layout.preferredWidth: 52
              Layout.preferredHeight: 52
              Layout.alignment: Qt.AlignVCenter
              radius: ThemeBridge.radiusSmall
              color: page.tint
              clip: true
              Image {
                id: barCover
                anchors.fill: parent
                fillMode: Image.PreserveAspectCrop
                asynchronous: true
                sourceSize: Qt.size(104, 104)
                source: page.coverUrl
              }
              Icon { anchors.centerIn: parent; visible: barCover.status !== Image.Ready; name: "note"; size: 22; color: ThemeBridge.textDim }
            }
            ColumnLayout {
              Layout.fillWidth: true
              Layout.alignment: Qt.AlignVCenter
              spacing: 2
              Text {
                Layout.fillWidth: true
                elide: Text.ElideRight
                text: MusicPlayer.loaded ? MusicPlayer.title : "Nothing playing"
                color: ThemeBridge.text
                font.family: ThemeBridge.fontBold
                font.weight: Font.DemiBold
                font.pixelSize: 14
              }
              Text {
                Layout.fillWidth: true
                elide: Text.ElideRight
                visible: MusicPlayer.loaded
                text: MusicPlayer.artist + (MusicPlayer.album !== "" ? "  •  " + MusicPlayer.album : "")
                color: ThemeBridge.textDim
                font.pixelSize: 12
              }
            }
          }
          MouseArea {
            id: barInfoArea
            anchors.fill: parent
            hoverEnabled: true
            enabled: MusicPlayer.loaded && MusicPlayer.currentItemId !== ""
            cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
            onClicked: page.locateCurrent()
          }
          RToolTip { shown: barInfoArea.containsMouse && barInfoArea.enabled; text: "Show the playing song in the list"; delay: 700 }
        }

        // center: the transport buttons, centred between the two equally wide side blocks
        RowLayout {
          Layout.fillWidth: true
          spacing: 4
          Item { Layout.fillWidth: true }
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
          Item { Layout.fillWidth: true }
        }

        // right: volume and the lyrics / mini player toggles. The contents are anchored to the right of a
        // plain fixed-width Item on purpose: a fillWidth spacer inside a nested RowLayout makes Qt hand the
        // outer RowLayout's spare space to that block instead of the middle one (verified in a layout test).
        Item {
          Layout.preferredWidth: bar.sideWidth
          Layout.fillHeight: true
          RowLayout {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            spacing: 4
            MusicTransportButton {
              iconName: MusicPlayer.muted || MusicPlayer.volume === 0 ? "mute" : "volume"
              tip: "Mute"
              onClicked: MusicPlayer.muted = !MusicPlayer.muted
            }
            RSlider {
              focusPolicy: Qt.NoFocus
              Layout.preferredWidth: Math.max(38, Math.min(110, bar.sideWidth - 152))
              from: 0
              to: 100
              stepSize: 1
              value: MusicPlayer.volume
              onMoved: MusicPlayer.volume = Math.round(value)
              // The wheel over the volume slider itself steps the volume (and stops the bar handler from
              // stepping it a second time).
              WheelHandler {
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                onWheel: (event) => {
                  page.stepVolume(event.angleDelta.y)
                  event.accepted = true
                }
              }
            }
            MusicTransportButton { iconName: "lyrics"; on: page.showLyrics; tip: "Lyrics"; onClicked: SettingsBridge.musicShowLyrics = !SettingsBridge.musicShowLyrics }
            MusicTransportButton { iconName: "fullscreen"; enabled: MusicPlayer.loaded; tip: "Full-screen lyrics"; onClicked: lyricShowcase.open() }
            MusicTransportButton { iconName: "mini"; on: page.miniPlayerOn; tip: page.miniPlayerOn ? "Hide mini player" : "Show mini player"; onClicked: page.miniPlayerToggled() }
          }
        }
        }

        // the seek bar spans the whole bar under the transport, with the elapsed / total time at its end
        RowLayout {
          Layout.fillWidth: true
          spacing: 10

          RSlider {
            id: seekBar
            focusPolicy: Qt.NoFocus
            Layout.fillWidth: true
            Layout.minimumWidth: 120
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
          // elapsed / length, one fixed-width label so ticking seconds never move the seek bar
          Text {
            Layout.preferredWidth: page.seekTimeWidth
            Layout.minimumWidth: page.seekTimeWidth
            horizontalAlignment: Text.AlignLeft
            text: MusicPlayer.formatTime(seekBar.pressed ? seekBar.value : MusicPlayer.position)
                  + " / " + MusicPlayer.formatTime(MusicPlayer.duration)
            color: ThemeBridge.textDim
            font.pixelSize: 12
          }
        }
      }
    }
  }

  // Automatic refresh: songs changed on disk while Rancha was in the background are read again.
  Connections {
    target: Qt.application
    function onStateChanged() { if (Qt.application.state === Qt.ApplicationActive && page.visible) SongListModel.refreshChanged() }
  }
  Connections {
    target: page
    function onVisibleChanged() {
      if (!page.visible) { page.openedRescan = false; page.closeSearch(); return }
      SongListModel.refreshChanged()
      // every time the Music section opens: the keyboard goes to the player's song list (or the page in
      // the song library view) and the columns are fitted to the list width again
      page.fittedColumns = SongListModel.columns.join(",")
      page.focusPrimary()
      fitTimer.restart()
      page.refreshLibrary()
      // Rescan every playlist folder once when the Music tab opens: new songs are added right away and
      // songs whose file is gone are removed from the library and the playlists.
      if (!page.openedRescan) {
        page.openedRescan = true
        Qt.callLater(() => { if (page.visible) page.rescanAllMusic(true) })
      }
    }
  }

  Connections {
    target: MusicPlayer
    function onQueued(title, count, next) {
      if (lyricEditor.opened) return  // the lyric editor's "play this song" queues it just to play it at once
      SoundBridge.play("queue_add")
      queueToast.show(title, count, next)
      if (!SettingsBridge.musicShowQueue) queueBlinkAnim.restart()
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
    RMenuItem { visible: tabMenu.tabId !== ""; height: visible ? implicitHeight : 0; text: "Rename…"; onTriggered: renameDialog.ask(tabMenu.tabId, tabMenu.tabName) }
    RMenuItem { visible: tabMenu.tabId !== ""; height: visible ? implicitHeight : 0; text: "Move left"; onTriggered: { const i = page.tabIndex(tabMenu.tabId); PlaylistModel.moveTab(i, i - 1) } }
    RMenuItem { visible: tabMenu.tabId !== ""; height: visible ? implicitHeight : 0; text: "Move right"; onTriggered: { const i = page.tabIndex(tabMenu.tabId); PlaylistModel.moveTab(i, i + 1) } }
    RMenuSeparator {}
    // Rescan the playlist's folders whole, like Tauon: every song added to the folder joins the list, missing
    // files are dropped. No picker or preview dialog.
    RMenuItem {
      text: "Rescan folder"
      onTriggered: {
        if (tabMenu.tabId !== "") { PlaylistModel.select(tabMenu.tabId); page.showPlaylist() }
        page.rescanPlaylistMusic(tabMenu.tabId)
      }
    }
    RMenuItem {
      text: "Rescan tags"
      onTriggered: {
        const n = SongListModel.rescanTags(tabMenu.tabId === "" ? [] : PlaylistModel.songsOf(tabMenu.tabId))
        LibraryModel.showStatus("Tags read again: " + n + (n === 1 ? " song" : " songs"))
      }
    }
    RMenuSeparator { visible: tabMenu.tabId !== ""; height: visible ? implicitHeight : 0 }
    RMenuItem { visible: tabMenu.tabId !== ""; height: visible ? implicitHeight : 0; text: "Delete playlist"; danger: true; onTriggered: PlaylistModel.remove(tabMenu.tabId) }
  }

  // THE SEARCH PAGE (Tauon Music Box style). Typing a letter in the player (or pressing the search button) opens
  // this temporary full-page search over the player instead of filtering the song list, so the playlist's rows
  // and scroll position never move. Songs appear from the second character; Up/Down move through the matches,
  // Enter plays the selected song and closes the page, a middle click adds it to the queue, Esc (or Backspace
  // on an empty field) closes it.
  Item {
    id: searchOverlay
    anchors.fill: parent
    z: 1500
    visible: false
    property var results: []
    property int searchIndex: -1
    property string notice: ""
    // The query the results belong to. Kept as a plain property updated in refresh(): reading a QML binding of
    // searchField.text inside onTextChanged still sees the previous text (bindings update after the handler), which
    // made every keystroke show the results of the one before it.
    property string trimmedQuery: ""
    readonly property bool enough: trimmedQuery.length >= 2

    function open(initial) {
      if (!page.visible || page.playerHidden) return
      notice = ""
      noticeTimer.stop()
      results = []
      searchIndex = -1
      const seed = initial && initial.length === 1 ? initial : ""
      searchField.text = seed
      trimmedQuery = seed.trim()
      visible = true
      refresh()
      searchField.forceActiveFocus()
      searchField.cursorPosition = searchField.text.length
    }
    function close() {
      if (!visible) return
      visible = false
      results = []
      searchIndex = -1
      notice = ""
      trimmedQuery = ""
      noticeTimer.stop()
      searchField.text = ""
      if (page.visible && !page.playerHidden) songView.forceActiveFocus()
    }
    function refresh(text) {
      const raw = text === undefined ? searchField.text : text
      const query = raw.trim()
      trimmedQuery = query
      // Like Tauon, a query shorter than two characters does not run a new search: while letters are being deleted
      // the list keeps the results of the last full query instead of flashing empty.
      if (query.length < 2) return
      results = SongListModel.searchSongs(query)
      searchIndex = results.length > 0 ? 0 : -1
      resultView.positionViewAtBeginning()
    }
    function move(delta) {
      const n = results.length
      if (n === 0) return
      if (searchIndex < 0) searchIndex = delta > 0 ? 0 : n - 1
      else searchIndex = (searchIndex + delta + n) % n
      resultView.positionViewAtIndex(searchIndex, ListView.Contain)
    }
    function playAt(index) {
      if (index < 0 || index >= results.length) return
      const song = results[index]
      if (!song || !song.itemId) return
      // Stat the file again: a song that went missing is not played and the page stays open to say so.
      SongListModel.refreshSong(song.itemId)
      const fresh = SongListModel.songById(song.itemId)
      if (!fresh || fresh.missing) {
        notice = "That song's file is missing"
        noticeTimer.restart()
        return
      }
      const itemId = song.itemId
      close()
      const row = SongListModel.rowOfItem(itemId)
      if (row >= 0) page.playFrom(row)
      else MusicPlayer.playList([fresh], 0)
    }
    function enqueueAt(index) {
      if (index < 0 || index >= results.length) return
      const song = results[index]
      if (!song || !song.itemId) return
      SongListModel.refreshSong(song.itemId)
      const fresh = SongListModel.songById(song.itemId)
      if (!fresh || fresh.missing) {
        notice = "That song's file is missing"
      } else {
        MusicPlayer.enqueue([fresh])
        notice = "Added to queue: " + (fresh.title || fresh.fileName || "")
      }
      noticeTimer.restart()
    }
    // A right click on a result: the page closes and the playlist shows that song, scrolled to it (the playlist that
    // has the song is opened first when the open one does not have it).
    function locateAt(index) {
      if (index < 0 || index >= results.length) return
      const itemId = results[index].itemId
      if (!itemId) return
      close()
      page.locateSong(itemId)
    }
    Timer { id: noticeTimer; interval: 2400; onTriggered: searchOverlay.notice = "" }

    Rectangle {
      anchors.fill: parent
      color: ThemeBridge.surface
      SurfaceGloss {}
      // clicks on the empty parts of the page keep the keyboard in the search field (and never reach the
      // controls of the player behind this page)
      MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        onPressed: (mouse) => { searchField.forceActiveFocus(); mouse.accepted = true }
        onWheel: (wheel) => { wheel.accepted = true }
      }
      ColumnLayout {
        anchors.fill: parent
        anchors.margins: 28
        spacing: 12
        RowLayout {
          Layout.fillWidth: true
          spacing: 12
          Icon { name: "search"; size: 26; color: ThemeBridge.tint; Layout.alignment: Qt.AlignVCenter }
          RTextField {
            id: searchField
            Layout.fillWidth: true
            implicitHeight: 48
            leftPadding: 14
            rightPadding: 14
            font.pixelSize: 21
            placeholderText: "Search songs in this playlist…"
            onTextChanged: if (searchOverlay.visible) searchOverlay.refresh(searchField.text)
            Keys.onPressed: (event) => {
              if (event.key === Qt.Key_Down || event.key === Qt.Key_Up) {
                if (event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier)) return
                searchOverlay.move(event.key === Qt.Key_Down ? 1 : -1)
                event.accepted = true
                return
              }
              if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                if (event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier)) return
                searchOverlay.playAt(searchOverlay.searchIndex)
                event.accepted = true
                return
              }
              if (event.key === Qt.Key_Escape) {
                searchOverlay.close()
                event.accepted = true
                return
              }
              if (event.key === Qt.Key_Backspace && searchField.text === "") {
                searchOverlay.close()
                event.accepted = true
              }
            }
          }
          RButton {
            icon: "close"
            small: true
            tip: "Close search (Esc)"
            onClicked: searchOverlay.close()
          }
        }
        Text {
          Layout.fillWidth: true
          elide: Text.ElideRight
          color: searchOverlay.notice !== "" ? ThemeBridge.tint : ThemeBridge.textDim
          font.pixelSize: 13
          text: {
            if (searchOverlay.notice !== "") return searchOverlay.notice
            if (searchOverlay.trimmedQuery.length < 2 && searchOverlay.results.length > 0)
              return searchOverlay.results.length + (searchOverlay.results.length === 1 ? " song" : " songs")
                   + " · type at least 2 characters to refine"
            if (searchOverlay.trimmedQuery.length === 0) return "Type to search this playlist · ↑ ↓ to move · Enter to play · Esc to close"
            if (!searchOverlay.enough) return "Type at least 2 characters…"
            if (searchOverlay.results.length === 0) return "No songs match “" + searchOverlay.trimmedQuery + "”"
            return searchOverlay.results.length + (searchOverlay.results.length === 1 ? " song" : " songs")
                 + " · ↑ ↓ to move · Enter to play · middle click to add to queue"
          }
        }
        Rectangle {
          Layout.fillWidth: true
          Layout.fillHeight: true
          radius: ThemeBridge.radiusSmall
          color: ThemeBridge.cardColor
          border.width: 1
          border.color: ThemeBridge.border
          clip: true
          ListView {
            id: resultView
            anchors.fill: parent
            anchors.margins: 2
            visible: searchOverlay.results.length > 0
            model: searchOverlay.results
            currentIndex: searchOverlay.searchIndex
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: RScrollBar {}
            SmoothWheel { flickable: resultView }
            delegate: Item {
              id: resultRow
              required property var modelData
              required property int index
              width: resultView.width
              height: 48
              Rectangle {
                anchors.fill: parent
                anchors.margins: 2
                radius: ThemeBridge.radiusSmall
                color: resultRow.index === searchOverlay.searchIndex ? page.accentSoft
                       : resultArea.containsMouse ? page.tint : "transparent"
                border.width: resultRow.index === searchOverlay.searchIndex ? 1 : 0
                border.color: ThemeBridge.tint
                Behavior on color { ColorAnimation { duration: ThemeBridge.fastMs } }
              }
              Rectangle {
                id: resultCover
                anchors.left: parent.left
                anchors.leftMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                width: 36
                height: 36
                radius: 4
                color: page.tint
                clip: true
                Icon { anchors.centerIn: parent; name: "note"; size: 16; color: ThemeBridge.textDim; visible: resultImage.status !== Image.Ready }
                Image {
                  id: resultImage
                  anchors.fill: parent
                  asynchronous: true
                  cache: true
                  fillMode: Image.PreserveAspectCrop
                  sourceSize: Qt.size(72, 72)
                  source: resultRow.modelData.hasCover ? "image://rancha-songcover/" + encodeURIComponent(resultRow.modelData.path) : ""
                }
              }
              Column {
                anchors.left: resultCover.right
                anchors.leftMargin: 12
                anchors.right: durationText.left
                anchors.rightMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                spacing: 1
                Text {
                  width: parent.width
                  elide: Text.ElideRight
                  text: resultRow.modelData.title || resultRow.modelData.fileName || ""
                  color: ThemeBridge.text
                  font.pixelSize: 15
                  font.weight: resultRow.index === searchOverlay.searchIndex ? Font.DemiBold : Font.Normal
                }
                Text {
                  width: parent.width
                  elide: Text.ElideRight
                  text: resultRow.modelData.artist && resultRow.modelData.album
                        ? resultRow.modelData.artist + " — " + resultRow.modelData.album
                        : (resultRow.modelData.artist || resultRow.modelData.album || "")
                  color: ThemeBridge.textDim
                  font.pixelSize: 12
                }
              }
              Text {
                id: durationText
                anchors.right: parent.right
                anchors.rightMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                text: resultRow.modelData.duration > 0 ? MusicPlayer.formatTime(resultRow.modelData.duration) : ""
                color: ThemeBridge.textDim
                font.pixelSize: 12
              }
              MouseArea {
                id: resultArea
                anchors.fill: parent
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton | Qt.MiddleButton | Qt.RightButton
                onPressed: (mouse) => {
                  if (mouse.button === Qt.LeftButton) searchOverlay.searchIndex = resultRow.index
                  searchField.forceActiveFocus()
                }
                onClicked: (mouse) => {
                  if (mouse.button === Qt.MiddleButton) searchOverlay.enqueueAt(resultRow.index)
                  if (mouse.button === Qt.RightButton) searchOverlay.locateAt(resultRow.index)
                }
                onDoubleClicked: (mouse) => {
                  if (mouse.button === Qt.LeftButton) searchOverlay.playAt(resultRow.index)
                }
              }
            }
          }
          Text {
            anchors.centerIn: parent
            width: parent.width - 48
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            visible: searchOverlay.results.length === 0
            color: ThemeBridge.textDim
            font.pixelSize: 14
            text: searchOverlay.trimmedQuery.length === 0 ? "Start typing to search the songs of this playlist."
                  : !searchOverlay.enough ? "Keep typing — songs appear from the second character."
                  : "No song matches “" + searchOverlay.trimmedQuery + "”."
          }
        }
      }
    }
  }

  Popup {
    id: renameDialog
    property string playlistId
    function ask(id, name) { playlistId = id; nameField.text = name; open(); nameField.selectAll(); nameField.forceActiveFocus() }
    function accept() { PlaylistModel.rename(playlistId, nameField.text); close() }
    anchors.centerIn: Overlay.overlay
    modal: true
    padding: 18
    background: Rectangle { radius: ThemeBridge.radius; color: ThemeBridge.surface; border.width: 1; border.color: ThemeBridge.glassBorder; SurfaceGloss {} }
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
