import QtQuick
import QtQuick.Controls
import Rancha

// The right-click menu of an item, or of the whole selection when the item is part of a multi-selection.
// Port of the Electron app's menuEntriesFor / bulkMenuEntries (App.tsx). The dialogs are opened by Main.qml.
// Drawn with RMenu / RMenuItem (the look of the Electron ContextMenu).
RMenu {
  id: root
  signal editRequested(string id)
  signal moveRequested(var ids)        // physical move on disk
  signal copyRequested(var ids)        // physical copy on disk
  signal shortcutRequested(var ids)    // library-only pin to a collection
  signal removeRequested(var ids)
  signal deleteRequested(var ids)
  signal renameFileRequested(string id)
  signal tagRequested(var ids, string mode)
  signal groupTagRequested(var ids, string folderId)
  signal launchRequested(string id)
  signal hideRequested(var ids)
  signal locateRequested(string id, bool folder)  // a missing item: choose its new place
  signal fetchMetadataRequested(var ids)

  property var entries: []  // [{label, hint, run, separator, danger, tone, icon}]

  // Right-clicking something that is part of a multi-selection acts on all of them.
  function popupFor(row) {
    const item = LibraryModel.itemAt(row)
    if (!item.id) return
    if (LibraryModel.isSelectedRow(row) && LibraryModel.selectedCount > 1) entries = bulkEntries()
    else {
      if (!LibraryModel.isSelectedRow(row) || LibraryModel.selectedCount !== 1) LibraryModel.clickRow(row, false, false)
      entries = itemEntries(item)
    }
    popup()
  }

  readonly property var separator: ({ separator: true, label: "" })

  function itemEntries(item) {
    const list = []
    const removable = item.removable === true
    const fileBacked = item.fileBacked === true
    const isShortcut = item.isShortcut === true
    if (isShortcut) {
      // A shortcut is only a pin in Rancha: it points at its original item, never moves/copies/deletes files.
      list.push({ label: "Go to original", icon: "pin", tone: "shortcut", run: () => LibraryModel.showInFolder(item.id) })
      if (item.target !== "" && !item.missing)
        list.push({ label: "Show in file manager", run: () => LibraryModel.revealInFileManager(item.id) })
      list.push({
        label: item.isFavorite ? "Remove from favorites" : "Add to favorites",
        run: () => LibraryModel.toggleFavoriteById(item.id)
      })
      list.push(separator)
      list.push({ label: "Remove shortcut", icon: "eyeOff", tone: "remove", run: () => root.removeRequested([item.id]) })
      return list
    }
    if (item.isFolder) list.push({ label: "Open", run: () => LibraryModel.open(item.id) })
    else {
      if (item.storeNotInstalled) list.push({
        label: "Install",
        run: () => {
          const err = GameStoresBridge.installGame(item.target)
          if (err !== "") LibraryModel.showStatus(err)
        }
      })
      if (item.isRunning) list.push({ label: "Close", run: () => LibraryModel.stop(item.id) })
      else if (!item.storeNotInstalled)
        list.push({ label: LibraryModel.openLabel(item.kind), run: () => root.launchRequested(item.id) })
      if (item.target !== "" && !item.missing && !item.storeNotInstalled) list.push({ label: "Show in file manager", run: () => LibraryModel.revealInFileManager(item.id) })
      if (item.missing) {
        // A renamed song is a new song when the folder is rescanned; the old entry is removed, so "Locate" is
        // only offered for the other kinds.
        if (item.kind !== "audio") list.push({ label: "Locate file…", run: () => root.locateRequested(item.id, false) })
        if (item.kind === "readable") list.push({ label: "Locate folder…", run: () => root.locateRequested(item.id, true) })
      }
    }
    if (LibraryModel.flat) list.push({ label: "Show in its folder", run: () => LibraryModel.showInFolder(item.id) })
    list.push({ label: "Edit…", run: () => root.editRequested(item.id) })
    if (!item.protected && fileBacked && (item.target || "") !== "" && !item.missing)
      list.push({ label: "Rename file…", icon: "edit", run: () => root.renameFileRequested(item.id) })
    if (!item.isFolder && MetadataBridge.sources(String(item.kind || "")).length > 0)
      list.push({ label: "Fetch metadata", run: () => root.fetchMetadataRequested([item.id]) })
    if (!item.isFolder) {
      const tagFolder = LibraryModel.groupTagFolderFor(item.id)
      if (tagFolder !== "")
        list.push({
          label: LibraryModel.assignedGroupTag(item.id) !== "" ? "Change tag…" : "Add tag…",
          run: () => root.groupTagRequested([item.id], tagFolder)
        })
    }
    list.push({
      label: item.isFavorite ? "Remove from favorites" : "Add to favorites",
      run: () => LibraryModel.setFavorites([item.id], !item.isFavorite)
    })
    // Physical file operations: the real file/folder is moved or copied on disk.
    const canDisk = !item.protected && !item.missing && !item.storeNotInstalled
      && (item.isFolder || (item.target || "") !== "")
    if (canDisk) {
      list.push({ label: "Move on disk…", icon: "folder", hint: "file", run: () => root.moveRequested([item.id]) })
      list.push({ label: "Copy on disk…", icon: "folder", hint: "file", run: () => root.copyRequested([item.id]) })
    }
    // Library-only pin: nothing is copied or moved on disk.
    if (!item.protected)
      list.push({ label: "Add shortcut to collection…", icon: "pin", tone: "shortcut", hint: "no copy", run: () => root.shortcutRequested([item.id]) })
    if (!item.protected && !item.isFolder && item.kind === "launchable" && (item.target || "") !== "")
      list.push({ label: "Hide", run: () => root.hideRequested([item.id]) })
    list.push({ label: LibraryModel.markLabel(item.kind, item.isDone), run: () => LibraryModel.setDone([item.id], !item.isDone) })
    if (LibraryModel.canReorder()) {
      list.push(separator)
      list.push({ label: "Move earlier", run: () => LibraryModel.reorder(item.id, false) })
      list.push({ label: "Move later", run: () => LibraryModel.reorder(item.id, true) })
    }
    if (!item.protected) {
      list.push(separator)
      // Items inside an imported folder stay under control: only DELETE (to Trash). Manual items keep both;
      // an imported folder itself can still be removed from the library as well as deleted.
      if (removable)
        list.push({ label: "Remove", icon: "eyeOff", tone: "remove", run: () => root.removeRequested([item.id]) })
      if (fileBacked)
        list.push({ label: "DELETE", icon: "trash", tone: "danger", run: () => root.deleteRequested([item.id]) })
    }
    return list
  }

  function bulkEntries() {
    const ids = LibraryModel.selectedIds
    const info = LibraryModel.selectionInfo()
    const hideable = ids.filter(id => {
      const item = LibraryModel.itemById(id)
      return !item.protected && !item.isShortcut && !item.isFolder && item.kind === "launchable" && (item.target || "") !== ""
    })
    const fetchable = ids.filter(id => {
      const item = LibraryModel.itemById(id)
      return item.id && !item.isShortcut && !item.isFolder && MetadataBridge.sources(String(item.kind || "")).length > 0
    })
    const diskIds = ids.filter(id => {
      const item = LibraryModel.itemById(id)
      return item.id && !item.protected && !item.isShortcut && !item.missing && !item.storeNotInstalled
        && (item.isFolder || (item.target || "") !== "")
    })
    const shortcutIds = ids.filter(id => {
      const item = LibraryModel.itemById(id)
      return item.id && !item.protected && !item.isShortcut
    })
    // Folder tags are per folder: a mixed selection only offers the items that share the first folder.
    let tagFolder = ""
    let tagIds = []
    for (const id of ids) {
      const folder = LibraryModel.groupTagFolderFor(id)
      if (folder === "") continue
      if (tagFolder === "") tagFolder = folder
      if (folder === tagFolder) tagIds.push(id)
    }
    const list = [
      { label: info.everyFavorite ? "Remove from favorites" : "Add to favorites", run: () => LibraryModel.setFavorites(ids, !info.everyFavorite) },
      { label: info.everyDone ? "Mark as not done" : "Mark as done", run: () => LibraryModel.setDone(ids, !info.everyDone) }
    ]
    if (tagIds.length > 0)
      list.push({ label: "Add tag…", run: () => root.groupTagRequested(tagIds, tagFolder) })
    // Games have no tag system (the Games section is shown raw).
    if (!ids.some(id => LibraryModel.inGamesSection(id)))
      list.push(
        { label: "Add metadata tags…", run: () => root.tagRequested(ids, "add") },
        { label: "Remove metadata tags…", run: () => root.tagRequested(ids, "remove") }
      )
    if (fetchable.length > 0)
      list.push({ label: "Fetch metadata", run: () => root.fetchMetadataRequested(fetchable) })
    if (diskIds.length > 0) {
      list.push(
        { label: "Move on disk…", icon: "folder", hint: "file", run: () => root.moveRequested(diskIds) },
        { label: "Copy on disk…", icon: "folder", hint: "file", run: () => root.copyRequested(diskIds) }
      )
    }
    if (shortcutIds.length > 0)
      list.push({ label: "Add shortcut to collection…", icon: "pin", tone: "shortcut", hint: "no copy", run: () => root.shortcutRequested(shortcutIds) })
    list.push(separator)
    if (hideable.length > 0)
      list.push({ label: hideable.length === 1 ? "Hide" : "Hide " + hideable.length + " games", run: () => root.hideRequested(hideable) })
    const removable = info.removable || []
    const fileBacked = info.fileBacked || []
    if (removable.length > 0)
      list.push({ label: "Remove", icon: "eyeOff", tone: "remove", run: () => root.removeRequested(removable) })
    if (fileBacked.length > 0)
      list.push({ label: "DELETE", icon: "trash", tone: "danger", run: () => root.deleteRequested(fileBacked) })
    list.push(separator)
    list.push({ label: "Clear selection", run: () => LibraryModel.clearSelection() })
    return list
  }

  Instantiator {
    model: root.entries
    delegate: RMenuItem {
      required property var modelData
      separator: modelData.separator === true
      text: modelData.label
      danger: modelData.danger === true
      tone: modelData.tone || ""
      iconName: modelData.icon || ""
      hint: modelData.hint || ""
      onTriggered: if (modelData.run) modelData.run()
    }
    onObjectAdded: (index, object) => root.insertItem(index, object)
    onObjectRemoved: (index, object) => root.removeItem(object)
  }
}
