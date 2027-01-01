import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Rancha

// The form for adding a new item or editing an existing one. Port of the Electron app's ItemDialog.tsx.
// Saving goes through LibraryModel.saveItem (ItemRepository in the core); pictures go through CropDialog.
// Online artwork search arrives with R8.
Popup {
  onAboutToShow: SoundBridge.play("open")
  onAboutToHide: SoundBridge.play("close")
  id: root
  modal: true
  focus: true
  closePolicy: busy ? Popup.NoAutoClose : Popup.CloseOnEscape
  anchors.centerIn: Overlay.overlay
  width: Math.min(780, Overlay.overlay ? Overlay.overlay.width - 40 : 780)
  height: Math.min(820, Overlay.overlay ? Overlay.overlay.height - 40 : 820)
  padding: 22

  signal itemSaved(string id, bool metadataApplied)
  property bool metadataApplied: false

  // ---- the item being edited (a copy of LibraryModel.itemById / newItemDefaults)
  property var original: null       // null = a new item
  readonly property bool tagsShown: !LibraryModel.inGamesSection(root.original && root.original.id ? String(root.original.id) : root.parentId)
  property string kind: "collection"
  property bool rom: false          // adding a console game
  property string parentId: ""
  property string itemName: ""
  property string description: ""
  property string target: ""
  property string tagsText: ""
  property int hue: 0
  property string coverFile: ""
  property string coverUrl: ""
  property string wallpaperFile: ""
  property string wallpaperUrl: ""
  property string emulator: ""
  property string core: ""
  property var profiles: []
  property bool busy: false
  property string error: ""
  property string missing: ""      // "emulator" | "core" | ""
  property var cores: []           // installed RetroArch cores [{core, label, likely}], likely ones first
  property bool loading: false

  // ---- Wine / Proton (R10, Linux): the game's own choices, saved through GamingBridge after the item itself.
  // Only saved when changed here, so an untouched game keeps following Settings > Linux gaming.
  property string wineBuild: ""      // "" = the default build
  property string winePrefix: ""     // "" = made at the first start
  property var wineOptions: ({})
  property bool wineOwn: false       // the game already has its own choices
  property bool wineTouched: false
  property string prefixError: ""
  property bool confirmCache: false
  property var cacheInfo: ({})
  function refreshPrefixTools() {
    prefixError = ""
    confirmCache = false
    cacheInfo = original ? GamingBridge.shaderCacheInfo(original.id) : ({})
  }
  function prefixCacheText() {
    const bytes = Number(cacheInfo.prefixBytes || 0)
    if (bytes <= 0) return "No shader cache in the prefix yet."
    const mb = bytes / 1048576
    return (mb >= 1024 ? (mb / 1024).toFixed(2) + " GB" : Math.max(1, Math.round(mb)) + " MB") + " in " + Number(cacheInfo.prefixFiles || 0) + " files"
  }
  // "Why didn't it start?": the fixes found by the Look button, and using one (it changes wineOptions like an edit).
  property var fixes: []
  // AreWeAntiCheatYet entry for a Windows game, {} when not listed (re-read when the cached list changes).
  readonly property var antiCheat: AntiCheatBridge.revision >= 0 && GamingBridge.runsWithWine(root.target)
      ? AntiCheatBridge.lookup(root.itemName, "") : ({})
  function useFix(fix) {
    const next = Object.assign({}, wineOptions)
    if (fix.kind === "env") {
      const at = fix.value.indexOf("=")
      if (at <= 0) return
      const key = fix.value.slice(0, at)
      const env = (next.env || []).filter(e => e.key !== key)
      env.push({ key: key, value: fix.value.slice(at + 1) })
      next.env = env
    } else if (fix.kind === "wrapperOff") {
      const wrappers = Object.assign({}, next.wrappers || {})
      wrappers[fix.value] = false
      next.wrappers = wrappers
    } else if (fix.kind === "winetricks") {
      // Added to the game's verbs; installed in its prefix before its next start.
      const have = (next.verbs || "").split(/[\s,]+/).filter(v => v !== "")
      for (const verb of fix.value.split(/[\s,]+/))
        if (verb !== "" && have.indexOf(verb) < 0) have.push(verb)
      next.verbs = have.join(" ")
    } else {
      return
    }
    wineOptions = next
    wineTouched = true
    fixes = fixes.filter(f => !(f.kind === fix.kind && f.value === fix.value))
  }
  // ---- How the game is started (R10e, every platform): saved the same way, and only when changed here.
  property var startOptions: ({})
  property bool startTouched: false
  readonly property bool startShown: kind === "launchable" && !rom && emulator === ""
  readonly property bool wineShown: GamingBridge.available && kind === "launchable" && !rom && emulator === ""
                                    && (GamingBridge.runsWithWine(target) ||
                                        (original !== null && original.storeNotInstalled === true))
  onWineShownChanged: if (wineShown) GamingBridge.ensureScanned()
  // "Default (…)" first, then every build found, then this game's build when it is not installed any more.
  readonly property var wineBuildChoices: [{
      bin: "",
      label: "Default · " + (GamingBridge.defaultBuild === ""
                             ? "automatic" + (GamingBridge.recommended !== "" ? ", now " + GamingBridge.buildLabel(GamingBridge.recommended) : "")
                             : (GamingBridge.buildLabel(GamingBridge.defaultBuild) || "not found"))
    }]
    .concat(GamingBridge.builds.map(b => ({ bin: b.bin, label: b.label + " · " + b.source })))
    .concat(wineBuild !== "" && !GamingBridge.builds.some(b => b.bin === wineBuild) ? [{ bin: wineBuild, label: wineBuild + " (not found)" }] : [])

  function loadWine() {
    const wine = original && GamingBridge.available ? GamingBridge.game(original.id) : null
    wineBuild = wine ? (wine.build || "") : ""
    winePrefix = wine ? (wine.prefix || "") : ""
    wineOwn = wine ? wine.own === true : false
    wineOptions = wine ? wine.options : GamingBridge.defaults
    wineTouched = false
    wineEditor.loadRows()
    const game = original ? GamingBridge.game(original.id) : null
    startOptions = game && game.start ? game.start : GamingBridge.startDefaults
    startTouched = false
    startEditor.loadRows()
    if (wineShown) GamingBridge.ensureScanned()
    refreshPrefixTools()
  }
  function wineToDefaults() {
    wineBuild = ""
    wineOptions = GamingBridge.defaults
    wineTouched = true
    wineEditor.loadRows()
  }

  readonly property bool isCollection: kind === "collection"
  readonly property bool hasWallpaper: LibraryModel.hasWallpaper(kind, parentId)
  readonly property bool canEmulate: hasWallpaper || rom
  readonly property var selectedProfile: profiles.find(p => p.id === emulator) || null
  readonly property bool isRetroArch: selectedProfile !== null && selectedProfile.retroarch === true
  // The core list: "Choose a core…", the installed cores (★ = usually plays this kind of file), and the item's own
  // core when it is not installed (so it is not lost by opening the dialog).
  readonly property var coreChoices: [{ core: "", label: cores.length === 0 ? "No cores found" : "Choose a core…" }]
      .concat(cores.map(c => ({ core: c.core, label: (c.likely ? "★ " : "") + c.label })))
      .concat(core !== "" && !cores.some(c => c.core === core) ? [{ core: core, label: core + " (not found)" }] : [])

  // ItemDialog.tsx: the cores follow the emulator and the file; with no core chosen yet the most likely one is
  // taken, but never for files that fit several consoles (.iso, .chd...).
  // Reads the profile itself: when the emulator changes this can run before isRetroArch is updated.
  function refreshCores() {
    const profile = profiles.find(p => p.id === emulator)
    if (!profile || profile.retroarch !== true) { cores = []; return }
    const found = LibraryModel.emulatorCores(emulator, target.trim())
    cores = found.cores
    if (core === "" && found.likely !== "") core = found.likely
  }
  onTargetChanged: if (!loading) refreshCores()
  onSelectedProfileChanged: if (!loading) refreshCores()
  // cores put in by hand show up as soon as the user comes back to Rancha
  Connections {
    target: Qt.application
    function onStateChanged() {
      if (Qt.application.state === Qt.ApplicationActive && root.visible && !root.loading) root.refreshCores() // qmllint disable missing-property
    }
  }

  readonly property var face: LibraryModel.placeholder(hue, itemName.trim() === "" ? "Untitled" : itemName.trim())

  function loadFrom(map) {
    loading = true
    kind = map.kind
    parentId = map.parentId || ""
    itemName = map.name || ""
    description = map.description || ""
    target = map.target || ""
    tagsText = (map.tags || []).join(", ")
    hue = map.hue
    coverFile = map.coverFile || ""
    coverUrl = map.coverUrl || ""
    wallpaperFile = map.wallpaperFile || ""
    wallpaperUrl = map.wallpaperUrl || ""
    emulator = map.emulator || ""
    core = map.core || ""
    profiles = LibraryModel.emulatorProfiles()
    error = ""
    missing = ""
    busy = false
    metadataApplied = false
    loading = false
    refreshCores()
    loadWine()
  }
  // A new item of this kind in the open folder (Home on the flat pages).
  function create(newKind, asRom) {
    original = null
    rom = asRom === true
    loadFrom(LibraryModel.newItemDefaults(newKind))
    open()
    nameField.forceActiveFocus()
  }
  function edit(id) {
    const map = LibraryModel.itemById(id)
    if (!map.id) return
    original = map
    rom = false
    loadFrom(map)
    open()
    nameField.forceActiveFocus()
  }

  function splitTags(text) { return text.split(",").map(t => t.trim()).filter(t => t !== "") }

  function save() {
    // A text field still being typed in only hands its text over when it loses focus (editingFinished), and the
    // Save button does not take focus: move it away first, so what was typed last is saved too.
    root.contentItem.forceActiveFocus()
    if (itemName.trim() === "") { error = "Please enter a name."; return }
    // A console game never gets an emulator by default: the user must choose it.
    if (rom && emulator === "") {
      missing = "emulator"
      error = profiles.length === 0 ? "There is no emulator yet. Add one in Settings > Emulators, then choose it here."
                                     : "Choose the emulator that runs this game."
      return
    }
    if (rom && isRetroArch && core.trim() === "") { missing = "core"; error = "Choose the RetroArch core that runs this game."; return }
    const data = {
      kind: kind,
      parentId: parentId,
      name: itemName.trim(),
      description: description.trim().slice(0, 5000),
      target: isCollection ? "" : target.trim(),
      tags: splitTags(tagsText),
      hue: hue,
      coverFile: coverFile,
      // fields this item cannot show keep what they had
      wallpaperFile: hasWallpaper ? wallpaperFile : (original ? (original.wallpaperFile || "") : ""),
      emulator: canEmulate ? emulator : (original ? (original.emulator || "") : ""),
      core: canEmulate ? (emulator !== "" && isRetroArch ? core.trim() : "") : (original ? (original.core || "") : "")
    }
    if (original) data.id = original.id
    busy = true
    error = ""
    const problem = LibraryModel.saveItem(data)
    if (problem !== "") { busy = false; error = problem; return }
    const saveWine = wineShown && wineTouched
    const saveStart = startShown && startTouched
    if (saveWine || saveStart) {
      // a new item's id is only known now; what is not sent keeps the game's own values
      const id = original ? original.id : LibraryModel.lastSavedId()
      const choices = {}
      if (saveWine) { choices.build = wineBuild; choices.prefix = winePrefix; choices.options = wineOptions }
      if (saveStart) choices.start = startOptions
      const wineProblem = GamingBridge.saveGame(id, choices)
      if (wineProblem !== "") {
        // The item is saved: from now on this window edits it (so Save again does not add it twice).
        original = LibraryModel.itemById(id)
        busy = false
        error = "The item is saved, but not its game options: " + wineProblem
        return
      }
    }
    busy = false
    const savedId = original ? original.id : LibraryModel.lastSavedId()
    close()
    if (savedId !== "") root.itemSaved(savedId, root.metadataApplied)
  }

  // ---- pictures: chosen, pasted or dropped, then cropped
  function takePicture(picture, shape) {
    if (!picture.ok) { error = picture.error; return }
    error = ""
    cropper.start(picture, shape)
  }
  CropDialog {
    id: cropper
    onDone: (file, url) => {
      if (shape === "wallpaper") { root.wallpaperFile = file; root.wallpaperUrl = url }
      else { root.coverFile = file; root.coverUrl = url }
    }
  }
  // "Find online…": the picked picture goes to the crop step like a chosen file (ItemDialog.tsx).
  OnlineArtDialog {
    id: onlineArt
    onPicked: (picture) => root.takePicture(picture, onlineArt.kind === "wallpaper" ? "wallpaper" : "cover")
  }
  // "Fetch metadata": searches the metadata databases for this title, then applies the chosen details,
  // cover and landscape wallpaper directly (the pictures are downloaded and saved with the crop rules).
  readonly property var metadataSources: MetadataBridge.sources(kind)
  readonly property bool metadataAvailable: metadataSources.length > 0
  function openMetadata() {
    metadataFetch.start(root.kind, root.itemName.trim(),
                        { name: root.itemName, description: root.description, tagsText: root.tagsText },
                        root.hasWallpaper)
  }
  MetadataFetchDialog {
    id: metadataFetch
    onApplied: (result) => {
      root.metadataApplied = true
      if (result.name !== undefined) root.itemName = result.name
      if (result.description !== undefined) root.description = result.description
      if (result.tags !== undefined) root.tagsText = result.tags.join(", ")
      if (result.coverFile !== undefined) { root.coverFile = result.coverFile; root.coverUrl = result.coverUrl }
      if (result.wallpaperFile !== undefined) { root.wallpaperFile = result.wallpaperFile; root.wallpaperUrl = result.wallpaperUrl }
    }
  }
  // ROM covers (R10): a picture of this game from libretro-thumbnails, found by the ROM's file name; it goes to the
  // crop step like a chosen file. 0 = no search running.
  property int romThumbTicket: 0
  function findRomThumb(kind) {
    error = ""
    romThumbTicket = RomThumbBridge.find(core, target.trim(), kind)
  }
  Connections {
    target: RomThumbBridge
    function onFound(ticket, url, message) {
      if (ticket !== root.romThumbTicket) return
      root.romThumbTicket = 0
      if (message !== "") { root.error = message; return }
      root.takePicture(LibraryModel.openPicture(url), "cover")
    }
  }
  property string pictureShape: "cover"
  FileDialog {
    id: picturePicker
    title: "Choose a picture"
    nameFilters: LibraryModel.pictureFilters()
    onAccepted: root.takePicture(LibraryModel.openPicture(selectedFile), root.pictureShape)
  }
  FileDialog {
    id: targetPicker
    title: "Choose a file"
    nameFilters: LibraryModel.fileFilters(root.kind, root.rom || root.emulator !== "")
    onAccepted: root.useTarget(LibraryModel.localPath(selectedFile), false)
  }
  FolderDialog {
    id: targetFolderPicker
    title: "Choose a folder"
    onAccepted: root.useTarget(LibraryModel.localPath(selectedFolder), true)
  }
  function useTarget(path, folder) {
    if (path === "") return
    target = path
    if (itemName.trim() === "") itemName = LibraryModel.suggestName(path, folder, rom || emulator !== "")
  }

  // Ctrl+V: a picture on the clipboard becomes the cover; ordinary text pasting is left alone.
  Shortcut {
    sequences: [StandardKey.Paste]  // every Paste key of the system (Ctrl+V, Shift+Insert)
    enabled: root.opened && !cropper.opened
    onActivated: if (LibraryModel.clipboardHasPicture()) root.takePicture(LibraryModel.pastePicture(), "cover")
  }

  background: Rectangle { radius: ThemeBridge.radius; color: ThemeBridge.surface; border.color: ThemeBridge.border; SurfaceGloss {} }
  Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.45) }

  component FieldLabel: Text { color: ThemeBridge.text; font.pixelSize: 13; font.weight: Font.DemiBold }
  component Hint: Text { color: ThemeBridge.textDim; font.pixelSize: 12; wrapMode: Text.WordWrap; Layout.fillWidth: true }
  component Field: RTextField {
    signal picturePasted(var picture)
    Layout.fillWidth: true
    // Ctrl+V with a picture on the clipboard: the picture becomes the cover; ordinary text pasting is left alone.
    Keys.onPressed: (event) => {
      if (event.matches(StandardKey.Paste) && LibraryModel.clipboardHasPicture()) {
        picturePasted(LibraryModel.pastePicture())
        event.accepted = true
      }
    }
  }

  contentItem: ColumnLayout {
    spacing: 10
    Text {
      text: root.original ? "Edit “" + root.original.name + "”"
            : root.rom ? "Add a console game (ROM)"
            : root.kind === "launchable" ? "Add a PC game or app"
            : root.kind === "collection" ? "New collection"
            : root.kind === "video" ? "Add a video"
            : root.kind === "readable" ? "Add a comic, manga or PDF" : "Add a music file"
      color: ThemeBridge.text
      font.family: ThemeBridge.fontBold
      font.weight: Font.Bold
      font.pixelSize: 18
      elide: Text.ElideRight
      Layout.fillWidth: true
    }

    RowLayout {
      Layout.fillWidth: true
      Layout.fillHeight: true
      spacing: 18

      // ---- the cover
      ColumnLayout {
        Layout.alignment: Qt.AlignTop
        Layout.preferredWidth: 160
        spacing: 6
        Rectangle {
          implicitWidth: 160
          implicitHeight: 240
          radius: ThemeBridge.radius
          clip: true
          border.width: coverDrop.containsDrag ? 2 : 0
          border.color: ThemeBridge.tint
          gradient: Gradient {
            GradientStop { position: 0; color: root.face.top }
            GradientStop { position: 1; color: root.face.bottom }
          }
          Text {
            anchors.centerIn: parent
            visible: root.coverUrl === ""
            text: root.face.initials
            color: Qt.rgba(1, 1, 1, 0.92)
            font.family: ThemeBridge.fontBold
            font.weight: Font.Bold
            font.pixelSize: 28
          }
          Image {
            anchors.fill: parent
            visible: root.coverUrl !== ""
            source: root.coverUrl
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
          }
          DropArea {
            id: coverDrop
            anchors.fill: parent
            onDropped: (drop) => {
              if (drop.hasUrls) root.takePicture(LibraryModel.openPicture(drop.urls[0]), "cover")
              else root.error = "Drop a picture file (PNG, JPG, WebP…) here."
            }
          }
        }
        RButton { Layout.fillWidth: true; Layout.topMargin: 4; icon: "image"; text: "Choose image…"; onClicked: { root.pictureShape = "cover"; picturePicker.open() } }
        RButton { Layout.fillWidth: true; visible: root.metadataAvailable; icon: "search"; text: "Fetch metadata"; primary: true; onClicked: root.openMetadata() }
        // Kinds with a metadata source (games, anime, videos, books) fetch covers and wallpapers with Fetch metadata.
        // The older generic online-cover search stays only for kinds without a metadata source.
        RButton { Layout.fillWidth: true; visible: !root.metadataAvailable; icon: "search"; text: "Find online…"; onClicked: onlineArt.start("cover", root.kind, root.itemName.trim()) }
        // ROM covers (R10): box art, title screen or in-game snap of this game (libretro-thumbnails).
        RowLayout {
          visible: root.isRetroArch && root.target.trim() !== "" && RomThumbBridge.available(root.core)
          Layout.fillWidth: true
          spacing: 4
          RButton { Layout.fillWidth: true; small: true; enabled: root.romThumbTicket === 0; text: "Box art"; onClicked: root.findRomThumb("boxart") }
          RButton { Layout.fillWidth: true; small: true; enabled: root.romThumbTicket === 0; text: "Title"; onClicked: root.findRomThumb("title") }
          RButton { Layout.fillWidth: true; small: true; enabled: root.romThumbTicket === 0; text: "Snap"; onClicked: root.findRomThumb("snap") }
        }
        Hint { text: "or paste (Ctrl+V) / drop a picture on the cover"; font.pixelSize: 11; horizontalAlignment: Text.AlignHCenter }
        RButton { Layout.fillWidth: true; visible: root.coverFile !== ""; icon: "close"; text: "Remove image"; onClicked: { root.coverFile = ""; root.coverUrl = "" } }
        ColumnLayout {
          visible: root.coverFile === ""
          Layout.fillWidth: true
          Layout.topMargin: 4
          spacing: 0
          Hint { text: "Color" }
          RSlider { Layout.fillWidth: true; from: 0; to: 359; stepSize: 1; value: root.hue; onMoved: root.hue = Math.round(value) }
        }
      }

      // ---- the fields
      RScrollView {
        id: fieldsScroll
        Layout.fillWidth: true
        Layout.fillHeight: true
        contentWidth: availableWidth
        clip: true
        ColumnLayout {
          width: fieldsScroll.availableWidth
          spacing: 6
          Hint { text: LibraryModel.kindLabel(root.kind) }

          FieldLabel { text: "Name" }
          Field {
            id: nameField
            maximumLength: 200
            text: root.itemName
            onTextEdited: root.itemName = text
            onAccepted: root.save()
            onPicturePasted: (picture) => root.takePicture(picture, "cover")
          }

          FieldLabel { visible: !root.isCollection; text: "Location"; Layout.topMargin: 6 }
          RowLayout {
            visible: !root.isCollection
            Layout.fillWidth: true
            Field {
              text: root.target
              onTextEdited: root.target = text
              onPicturePasted: (picture) => root.takePicture(picture, "cover")
              placeholderText: root.rom ? "/home/you/ROMs/SNES/game.sfc"
                               : root.kind === "launchable" ? "/home/you/Games/MyGame/start.sh"
                               : root.kind === "video" ? "/home/you/Videos/episode01.mkv"
                               : root.kind === "readable" ? "/home/you/Comics/volume1.cbz  (or a folder of images)"
                               : "/home/you/Music/song.mp3"
            }
            RButton { icon: "folder"; text: "Browse…"; onClicked: targetPicker.open() }
            RButton {
              visible: root.rom || root.emulator !== "" || root.kind === "readable"
              icon: "folder"
              text: root.kind === "readable" ? "Folder…" : "Choose folder…"
              onClicked: targetFolderPicker.open()
            }
          }
          Hint { visible: !root.isCollection; text: "Your file stays where it is; the library only remembers its location." }

          FieldLabel { visible: root.canEmulate && !root.isCollection; text: root.rom ? "Emulator" : "Run with"; Layout.topMargin: 6 }
          RowLayout {
            visible: root.canEmulate && !root.isCollection
            Layout.fillWidth: true
            RComboBox {
              Layout.fillWidth: true
              showEmulatorLogos: true
              textRole: "name"
              valueRole: "id"
              model: [{ id: "", name: root.rom ? "Choose an emulator…" : "Run the file directly (a PC game)" }]
                     .concat(root.profiles)
                     .concat(root.emulator !== "" && root.selectedProfile === null ? [{ id: root.emulator, name: "(removed emulator)" }] : [])
              // found in the list itself: indexOfValue can run before the new list is in the box
              currentIndex: Math.max(0, model.findIndex(m => m.id === root.emulator))
              // the core first: the new emulator then fills in its likely core
              onActivated: {
                root.core = ""; root.missing = ""; root.emulator = currentValue
                // choosing may break the binding; without it the box goes back to the first row when the list changes
                currentIndex = Qt.binding(() => Math.max(0, model.findIndex(m => m.id === root.emulator)))
              }
            }
            RComboBox {
              visible: root.isRetroArch
              Layout.preferredWidth: 200
              textRole: "label"
              valueRole: "core"
              model: root.coreChoices
              currentIndex: Math.max(0, root.coreChoices.findIndex(c => c.core === root.core))
              onActivated: { root.core = currentValue; root.missing = "" }
            }
          }
          Text {
            visible: root.missing !== ""
            text: root.missing === "emulator" ? "! Required: choose an emulator" : "! Required: choose a core"
            color: "#ffb454"
            font.pixelSize: 12
          }
          Hint {
            visible: root.canEmulate && !root.isCollection
            text: root.profiles.length === 0 ? "For ROMs (Nintendo, PlayStation…): add an emulator first in Settings > Emulators."
                  : root.isRetroArch && root.cores.length === 0 ? "No cores found next to RetroArch. Download one in RetroArch: Online Updater > Core Downloader."
                  : "Choose the emulator for a ROM file. ★ marks cores that usually play this kind of file."
          }

          // ---- Wine / Proton: a Windows program run directly on Linux (R10)
          ColumnLayout {
            visible: root.wineShown
            Layout.fillWidth: true
            Layout.topMargin: 12
            spacing: 6
            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: ThemeBridge.border }
            RowLayout {
              Layout.fillWidth: true
              Layout.topMargin: 6
              spacing: 8
              Icon { name: "wine"; size: 18; color: ThemeBridge.tint }
              FieldLabel { text: "Wine / Proton"; font.pixelSize: 15; Layout.fillWidth: true }
              RButton {
                small: true
                visible: root.wineTouched || root.wineOwn
                icon: "refresh"
                text: "Reset to the defaults"
                tip: "Take the version and options of Settings > Linux gaming again (the prefix stays)"
                onClicked: root.wineToDefaults()
              }
            }
            Hint { text: "This Windows program starts through Wine or Proton. Until you change something here, it follows Settings > Linux gaming." }

            FieldLabel { text: "Version"; Layout.topMargin: 4 }
            RComboBox {
              Layout.fillWidth: true
              textRole: "label"
              valueRole: "bin"
              model: root.wineBuildChoices
              currentIndex: Math.max(0, root.wineBuildChoices.findIndex(c => c.bin === root.wineBuild))
              onActivated: { root.wineBuild = currentValue; root.wineTouched = true }
            }
            Hint {
              visible: GamingBridge.scanned && GamingBridge.builds.length === 0
              text: "No Wine or Proton found yet. Install one (for example Proton-GE), or add it in Settings > Linux gaming."
            }

            FieldLabel { text: "Prefix (the game's own Windows folder)"; Layout.topMargin: 4 }
            RowLayout {
              Layout.fillWidth: true
              spacing: 8
              Text {
                Layout.fillWidth: true
                text: root.winePrefix !== "" ? root.winePrefix
                      : root.original ? GamingBridge.plannedPrefix(root.original.id, root.itemName)
                      : (GamingBridge.prefixesFolder !== "" ? GamingBridge.prefixesFolder : GamingBridge.defaultPrefixesFolder)
                color: root.winePrefix !== "" ? ThemeBridge.text : ThemeBridge.textDim
                font.pixelSize: 12
                elide: Text.ElideMiddle
              }
              RButton { small: true; icon: "folder"; text: "Change…"; onClicked: winePrefixPicker.open() }
              RButton {
                small: true
                visible: root.winePrefix !== "" && GamingBridge.folderExists(root.winePrefix)
                text: "Open"
                onClicked: GamingBridge.openFolder(root.winePrefix)
              }
            }
            RowLayout {
              visible: root.original !== null && root.winePrefix !== "" && GamingBridge.folderExists(root.winePrefix)
              Layout.fillWidth: true
              spacing: 8
              RButton {
                small: true
                text: "Terminal here"
                tip: "Open a terminal in the prefix folder with WINEPREFIX set"
                onClicked: root.prefixError = GamingBridge.openGamePrefixTerminal(root.original.id)
              }
              RButton {
                small: true
                icon: "folder"
                text: "Make a copy…"
                tip: "Copy this prefix to another folder and use the copy for this game"
                onClicked: clonePrefixPicker.open()
              }
              RButton {
                small: true
                text: "Use as template"
                tip: "Copy this prefix into each new game's prefix when it starts for the first time (Settings > Linux gaming > Prefixes)"
                onClicked: root.prefixError = GamingBridge.useGamePrefixAsTemplate(root.original.id)
              }
              RButton {
                small: true
                icon: "save"
                text: GamingBridge.prefixBusy ? "Copying…" : "Back up"
                enabled: !GamingBridge.prefixBusy
                tip: "Copy this prefix into Rancha's backup folder (restore it from Settings > Linux gaming > Prefixes)"
                onClicked: root.prefixError = GamingBridge.backupPrefix(root.original.id)
              }
            }
            RowLayout {
              visible: root.original !== null && root.winePrefix !== "" && GamingBridge.folderExists(root.winePrefix)
              Layout.fillWidth: true
              spacing: 8
              Hint { Layout.fillWidth: true; text: "Shader cache: " + root.prefixCacheText() }
              RButton {
                small: true
                icon: "close"
                enabled: Number(root.cacheInfo.prefixBytes || 0) > 0
                text: root.confirmCache ? "Clear for sure" : "Clear cache"
                onClicked: {
                  if (!root.confirmCache) { root.confirmCache = true; return }
                  root.prefixError = GamingBridge.clearGameShaderCache(root.original.id)
                  root.refreshPrefixTools()
                }
              }
            }
            Hint {
              visible: root.prefixError !== ""
              text: root.prefixError
              color: "#ff6b6b"
            }
            Hint {
              visible: root.winePrefix === ""
              text: root.original ? "Made here when the game starts for the first time."
                                  : "A new folder is made in here when the game starts for the first time."
            }

            WineOptionsEditor {
              id: wineEditor
              Layout.topMargin: 6
              options: root.wineOptions
              umuAllowed: GamingBridge.useUmu && GamingBridge.umuRun !== ""
              onEdited: (next) => { root.wineOptions = next; root.wineTouched = true }
            }

            // ---- Anti-cheat (R10): AreWeAntiCheatYet's word on this game, by name. Only shown when it is listed.
            Rectangle {
              id: acBox
              readonly property var info: root.antiCheat
              visible: info.status !== undefined
              Layout.fillWidth: true
              Layout.topMargin: 6
              implicitHeight: acColumn.implicitHeight + 16
              radius: ThemeBridge.radiusSmall
              color: "transparent"
              border.width: 1
              border.color: info.blocks === true ? "#e5484d" : ThemeBridge.border
              ColumnLayout {
                id: acColumn
                anchors.fill: parent
                anchors.margins: 8
                spacing: 2
                Text {
                  Layout.fillWidth: true
                  text: acBox.info.blocks === true
                      ? "Anti-cheat: online play probably won't work on Linux (" + acBox.info.status + ")"
                      : "Anti-cheat: " + acBox.info.status + " on Linux"
                  color: ThemeBridge.text
                  font.pixelSize: 12
                  font.weight: Font.DemiBold
                  wrapMode: Text.Wrap
                }
                Text {
                  Layout.fillWidth: true
                  visible: text !== ""
                  text: (acBox.info.antiCheats || []).join(", ")
                  color: ThemeBridge.textDim
                  font.pixelSize: 11
                  wrapMode: Text.Wrap
                }
                Text {
                  Layout.fillWidth: true
                  text: "From AreWeAntiCheatYet, matched by name."
                  color: ThemeBridge.textDim
                  font.pixelSize: 11
                  wrapMode: Text.Wrap
                }
              }
            }
            // ---- "Why didn't the game start?" (R10): fixes from the last log, the .exe's DLLs and its folder.
            // An env or wrapper fix changes the options above (saved with the rest); nothing is saved on its own.
            RowLayout {
              visible: root.original !== null
              Layout.fillWidth: true
              Layout.topMargin: 6
              spacing: 8
              FieldLabel { text: "Why didn't it start?" }
              Item { Layout.fillWidth: true }
              RButton {
                small: true
                icon: "search"
                text: "Look"
                onClicked: root.fixes = GamingBridge.diagnose(root.original.id, root.target)
              }
            }
            LaunchFixList {
              fixes: root.fixes
              onUse: (fix) => root.useFix(fix)
            }
          }

          // ---- How the game is started (R10e, every platform)
          ColumnLayout {
            visible: root.startShown
            Layout.fillWidth: true
            Layout.topMargin: 12
            spacing: 6
            FieldLabel { text: "Starting the game" }
            GameStartEditor {
              id: startEditor
              options: root.startOptions
              withWine: root.wineShown
              onEdited: (next) => { root.startOptions = next; root.startTouched = true }
            }
          }

          FieldLabel { text: "Description"; Layout.topMargin: 6 }
          TextArea {
            id: descriptionArea
            Layout.fillWidth: true
            Layout.preferredHeight: 90
            wrapMode: TextEdit.Wrap
            padding: 10
            color: ThemeBridge.text
            selectionColor: ThemeBridge.tint
            selectedTextColor: ThemeBridge.tintInk
            font.pixelSize: 13
            text: root.description
            onTextChanged: root.description = text
            background: Rectangle {
              radius: ThemeBridge.radiusSmall
              color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, descriptionArea.activeFocus ? 0.08 : 0.05)
              border.width: descriptionArea.activeFocus ? 1.5 : 1
              border.color: descriptionArea.activeFocus ? ThemeBridge.tint : ThemeBridge.border
            }
          }

          FieldLabel { visible: root.hasWallpaper; text: "Wallpaper"; Layout.topMargin: 6 }
          Rectangle {
            visible: root.hasWallpaper
            Layout.fillWidth: true
            Layout.preferredHeight: width * 9 / 16
            radius: ThemeBridge.radiusSmall
            color: ThemeBridge.surface2
            clip: true
            border.width: wallpaperDrop.containsDrag ? 2 : 1
            border.color: wallpaperDrop.containsDrag ? ThemeBridge.tint : ThemeBridge.border
            Image { anchors.fill: parent; visible: root.wallpaperUrl !== ""; source: root.wallpaperUrl; fillMode: Image.PreserveAspectCrop; asynchronous: true }
            Hint {
              anchors.centerIn: parent
              width: parent.width - 20
              horizontalAlignment: Text.AlignHCenter
              visible: root.wallpaperUrl === ""
              text: "No wallpaper. The game screen blurs the cover instead."
            }
            DropArea {
              id: wallpaperDrop
              anchors.fill: parent
              onDropped: (drop) => {
                if (drop.hasUrls) root.takePicture(LibraryModel.openPicture(drop.urls[0]), "wallpaper")
                else root.error = "Drop a picture file (PNG, JPG, WebP…) here."
              }
            }
          }
          RowLayout {
            visible: root.hasWallpaper
            spacing: 8
            RButton { icon: "image"; text: "Choose image…"; onClicked: { root.pictureShape = "wallpaper"; picturePicker.open() } }
            RButton { visible: !root.metadataAvailable; icon: "search"; text: "Find online…"; onClicked: onlineArt.start("wallpaper", root.kind, root.itemName.trim()) }
            RButton { visible: root.wallpaperFile !== ""; icon: "close"; text: "Remove wallpaper"; onClicked: { root.wallpaperFile = ""; root.wallpaperUrl = "" } }
          }
          Hint {
            visible: root.hasWallpaper
            text: "Shown full-screen when you double-click the game. Drop a picture on the box above, or use a 16:9 picture for the best fit."
          }

          FieldLabel { visible: root.tagsShown; text: "Tags"; Layout.topMargin: 6 }
          Field { visible: root.tagsShown; text: root.tagsText; onTextEdited: root.tagsText = text; placeholderText: "rpg, co-op, favorite series"; onAccepted: root.save(); onPicturePasted: (picture) => root.takePicture(picture, "cover") }
          Hint { visible: root.tagsShown; text: "Separate tags with commas." }
        }
      }
    }

    Text { visible: root.error !== ""; text: root.error; color: "#ff6b6b"; font.pixelSize: 13; wrapMode: Text.WordWrap; Layout.fillWidth: true }
    RowLayout {
      Layout.fillWidth: true
      Layout.topMargin: 4
      spacing: 8
      Item { Layout.fillWidth: true }
      RButton { text: "Cancel"; enabled: !root.busy; onClicked: root.close() }
      RButton {
        primary: true
        icon: root.original ? "save" : "plus"
        text: root.busy ? "Saving…" : root.original ? "Save" : "Add"
        enabled: !root.busy
        onClicked: root.save()
      }
    }
  }

  FolderDialog {
    id: winePrefixPicker
    title: "Choose the folder for this game's Wine prefix"
    onAccepted: {
      const path = LibraryModel.localPath(selectedFolder)
      if (path === "") return
      root.winePrefix = path
      root.wineTouched = true
      root.refreshPrefixTools()
    }
  }
  FolderDialog {
    id: clonePrefixPicker
    title: "Choose a new or empty folder for the copy of this prefix"
    onAccepted: {
      const path = LibraryModel.localPath(selectedFolder)
      if (path === "") return
      root.prefixError = GamingBridge.cloneGamePrefix(root.original.id, path)
      if (root.prefixError === "") {
        root.winePrefix = path
        root.wineTouched = true
        root.refreshPrefixTools()
      }
    }
  }
}
