pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Dialogs
import Rancha

// Settings > Emulators (R10f). Every emulator Rancha knows, at the top. Pick one: download its newest working
// (stable) version, or add it by hand and point to its program. RetroArch also gets its libretro cores here.
// The work is EmulatorDownloadsBridge's (GitHub releases) and RetroArchDownloadsBridge's (libretro buildbot).
ColumnLayout {
  id: downloads
  spacing: 20

  /// "Add manually" was pressed: the panel asks for the program and adds the emulator.
  signal addManually(string preset)
  signal chooseProgram(string id)  // the console menu asks the settings page to choose this emulator's program

  property string consoleId: consoles.length > 0 ? consoles[0].id : ""
  property string selected: ""  // the way to play the picked console: none until the user clicks one
  property string error: ""
  property string confirmRemove: ""  // the installed folder (or "retroarch") whose Remove waits for a second press
  property string coreFilter: ""
  property string menuError: ""  // what went wrong in the console menu
  property var openIds: ({})     // emulators with "Advanced" open in the console menu
  // The emulators in Rancha's list that play the picked console (shown at the top of its window).
  readonly property var menuEmulators: (SettingsBridge.emulators || []).filter(e => playsConsole(e, picked))
  function playsConsole(e, c) {
    return (c.emulators || []).indexOf(e.preset) >= 0 || (e.preset === "retroarch" && (c.core || "") !== "")
  }
  // An emulator that some console's window shows at its end (the others stay on the page).
  function inConsoleMenu(e) { return consoles.some(c => playsConsole(e, c)) }

  // Every console Rancha knows (the idea of a console list comes from Irori), grouped by maker.
  readonly property var consoles: RetroArchDownloadsBridge.systems
  readonly property var makers: {
    const out = []
    for (const c of consoles) {
      if (out.indexOf(c.maker) < 0) out.push(c.maker)
    }
    return out
  }
  readonly property var picked: consoles.find(c => c.id === consoleId) || ({})
  // The ways to play the picked console: its own emulators first, then RetroArch (Rancha picks the core),
  // then any other emulator by hand.
  readonly property var ways: {
    const out = []
    for (const p of (picked.emulators || [])) {
      const own = (items || []).find(i => i.preset === p)
      if (own) out.push(own)
    }
    if ((picked.core || "") !== "") {
      const ra = (items || []).find(i => i.preset === "retroarch")
      if (ra) out.push(ra)
    }
    const other = (items || []).find(i => i.key === "custom")
    if (other) out.push(other)
    return out
  }
  // ways can still be undefined while the page is being built
  onConsoleIdChanged: { selected = ""; biosError = ""; menuError = "" }
  // What GitHub says about one way to play (only for emulators Rancha downloads): {} until asked.
  function wayListing(w) {
    const revision = EmulatorDownloadsBridge.revision
    return revision >= 0 && w && w.download ? EmulatorDownloadsBridge.releases(w.download.id) : ({})
  }
  function wayLatest(w) {
    const l = wayListing(w)
    return l.latest && l.latest.tag ? l.latest : null
  }
  // The version of it in use: the newest one Rancha downloaded, "" = none.
  function wayInstalled(w) {
    if (!w || !w.download) return null
    return EmulatorDownloadsBridge.installed.find(i => i.id === w.download.id && !i.older) || null
  }
  readonly property int waysWithUpdate: (ways || []).filter(w => { const l = wayLatest(w); return l !== null && l.update }).length
  // Every emulator of the console is asked about at once, so each card can say right away whether an update is out.
  function listWays() {
    for (const w of (ways || [])) {
      const l = wayListing(w)
      if (w.download && !l.fetched && !l.loading && (l.error || "") === "") EmulatorDownloadsBridge.refresh(w.download.id)
    }
  }
  // The page asks GitHub only about the emulators Rancha downloaded (a few requests, once), so a console tile can show
  // a small dot when one of them has a newer version. Irori marks the console the same way; nothing else tells the user.
  function listInstalled() {
    for (const i of EmulatorDownloadsBridge.installed) {
      if (i.older) continue
      const l = EmulatorDownloadsBridge.releases(i.id)
      if (!l.fetched && !l.loading && (l.error || "") === "") EmulatorDownloadsBridge.refresh(i.id)
    }
  }
  // An emulator Rancha downloaded for this console has a newer stable version.
  function consoleHasUpdate(c) {
    const revision = EmulatorDownloadsBridge.revision
    if (revision < 0) return false
    return EmulatorDownloadsBridge.emulators.some(e => (c.emulators || []).indexOf(e.preset) >= 0 && e.preset !== "custom"
        && EmulatorDownloadsBridge.installed.some(i => i.id === e.id && !i.older)
        && (EmulatorDownloadsBridge.releases(e.id).latest || {}).update === true)
  }
  // The picked console's BIOS files: {} or {state, rule, folder, files: [{name, region, found}]}.
  // Read again whenever the bridge changes (a rescan, or a file the user added).
  readonly property var bios: RetroArchDownloadsBridge.systems.length >= 0 ? RetroArchDownloadsBridge.biosOf(consoleId) : ({})
  readonly property string firmwareGuideText: consoleId !== "" ? RetroArchDownloadsBridge.firmwareGuide(consoleId) : ""
  // The emulators of the picked console that are added with a program: the console menu opens these.
  readonly property var openable: {
    const out = []
    const all = SettingsBridge.emulators || []
    for (const p of (picked.emulators || [])) {
      for (const e of all) {
        if (e.preset === p && e.exe !== "") out.push({ name: e.name || p, exe: e.exe })
      }
    }
    if ((picked.core || "") !== "") {
      for (const e of all) {
        if (e.preset === "retroarch" && e.exe !== "") out.push({ name: e.name || "RetroArch", exe: e.exe })
      }
    }
    return out
  }

  function waysText(c) {
    const names = []
    for (const p of (c.emulators || [])) {
      const own = items.find(i => i.preset === p)
      if (own) names.push(own.name)
    }
    if ((c.core || "") !== "") names.push("RetroArch")
    return names.join(" · ")
  }
  // Something in Rancha's list can already play this console.
  function consoleReady(c) {
    return (c.emulators || []).some(p => SettingsBridge.emulators.some(e => e.preset === p && e.exe !== ""))
        || (c.installed && SettingsBridge.emulators.some(e => e.preset === "retroarch" && e.exe !== ""))
  }

  // One entry per preset, plus downloads whose preset is unknown (for example an old custom "custom" profile).
  readonly property var items: {
    const list = []
    const presets = SettingsBridge.emulatorPresets
    const downloadable = EmulatorDownloadsBridge.emulators
    for (const p of presets) {
      if (p.id === "custom") continue
      list.push({ key: p.id, name: p.name, systems: p.systems, preset: p.id,
                  download: downloadable.find(e => e.preset === p.id) || null })
    }
    for (const e of downloadable) {
      if (e.preset === "custom" || !presets.some(p => p.id === e.preset))
        list.push({ key: "dl:" + e.id, name: e.name, systems: "", preset: e.preset, download: e })
    }
    const custom = presets.find(p => p.id === "custom")
    if (custom) list.push({ key: "custom", name: custom.name, systems: custom.systems, preset: "custom", download: null })
    return list
  }
  readonly property var item: items.find(i => i.key === selected) || ({})
  readonly property var download: item.download || null
  readonly property bool isRetroArch: item.preset === "retroarch"
  readonly property bool listFull: SettingsBridge.emulators.length >= SettingsBridge.maxEmulators

  readonly property var job: EmulatorDownloadsBridge.job
  readonly property bool jobRunning: running(job)
  readonly property var raJob: RetroArchDownloadsBridge.job
  readonly property bool raRunning: running(raJob)
  // read again whenever the bridge's revision changes (releases() itself has no change signal)
  readonly property var listing: {
    const revision = EmulatorDownloadsBridge.revision
    return revision >= 0 && download ? EmulatorDownloadsBridge.releases(download.id) : ({})
  }
  // Only the newest version that is not a pre-release is offered.
  readonly property var latest: listing.latest && listing.latest.tag ? listing.latest : null
  readonly property var installedHere: EmulatorDownloadsBridge.installed.filter(i => downloads.download && i.id === downloads.download.id)
  // What a cancelled or cut-off download of the offered version left: Download goes on from there.
  // Read again whenever a download starts or ends (the job changes) or the list is asked again.
  readonly property real unfinishedHere: {
    const j = job
    const revision = EmulatorDownloadsBridge.revision
    return j && revision >= 0 && download && latest ? EmulatorDownloadsBridge.unfinished(download.id, latest.tag) : 0
  }
  readonly property var shownCores: {
    const filter = coreFilter.trim().toLowerCase()
    const all = RetroArchDownloadsBridge.cores
    const match = filter === "" ? all.filter(c => c.installed) : all.filter(c => c.id.indexOf(filter) >= 0)
    return match.slice(0, 60)
  }

  function running(j) { return j.stage === "downloading" || j.stage === "checking" || j.stage === "unpacking" }
  function size(bytes) {
    if (!bytes) return ""
    return bytes >= 1073741824 ? (bytes / 1073741824).toFixed(2) + " GB" : Math.max(1, Math.round(bytes / 1048576)) + " MB"
  }
  function stageText(j, doneText) {
    switch (j.stage) {
    case "downloading": return j.total > 0 ? size(j.received) + " of " + size(j.total) : size(j.received)
    case "checking": return "Checking the checksum…"
    case "unpacking": return "Unpacking…"
    case "done": return doneText
    case "cancelled": return "Cancelled"
    default: return j.error || ""
    }
  }
  function fraction(j) {
    if (j.stage === "done") return 1
    if ((j.stage === "downloading" || j.stage === "checking") && j.total > 0) return Math.min(1, j.received / j.total)
    return 0
  }
  function isAdded(program) { return program !== "" && SettingsBridge.emulators.some(e => e.exe === program) }
  function hasPreset(preset) { return preset !== "custom" && SettingsBridge.emulators.some(e => e.preset === preset) }
  // Puts a program in Rancha's list without making a second entry: an emulator of the same kind that has
  // no program yet gets it; only when there is none is a new emulator added. "" = fine.
  function useProgram(preset, program, replaces) {
    if (isAdded(program)) return ""
    // An update: the entry that ran the version before (at its old place) moves to the new one.
    const norm = p => (p || "").replace(/\\/g, "/")
    const updated = replaces ? SettingsBridge.emulators.find(e => e.preset === preset && norm(e.exe) === norm(replaces)) : null
    if (updated) return SettingsBridge.changeEmulator(updated.id, "exe", program)
    const waiting = SettingsBridge.emulators.find(e => e.preset === preset && !e.exe)
    return waiting ? SettingsBridge.changeEmulator(waiting.id, "exe", program)
                   : SettingsBridge.addEmulator(preset, program)
  }
  function ensureListed() {
    if (!visible) return
    if (download && !listing.fetched && !listing.loading && (listing.error || "") === "")
      EmulatorDownloadsBridge.refresh(download.id)
    if (isRetroArch && !RetroArchDownloadsBridge.fetched && !RetroArchDownloadsBridge.loading
        && RetroArchDownloadsBridge.listError === "")
      RetroArchDownloadsBridge.refresh()
  }

  // Later, not now: when `selected` changes, `download` and `listing` may still hold the emulator picked before, so
  // the first click on an emulator asked GitHub for nothing.
  onVisibleChanged: if (visible) { EmulatorDownloadsBridge.rescanInstalled(); RetroArchDownloadsBridge.rescan(); Qt.callLater(ensureListed); Qt.callLater(listInstalled) }
  onSelectedChanged: { error = ""; confirmRemove = ""; coreFilter = ""; Qt.callLater(ensureListed) }
  Component.onCompleted: ensureListed()
  // files put in by hand (cores, programs) show up as soon as the user comes back to Rancha
  Connections {
    target: Qt.application
    function onStateChanged() {
      if (Qt.application.state !== Qt.ApplicationActive || !downloads.visible) return // qmllint disable missing-property
      EmulatorDownloadsBridge.rescanInstalled()
      RetroArchDownloadsBridge.rescan()
    }
  }

  // A finished download fills in an emulator of the same kind that has no program yet, or adds a new one.
  Connections {
    target: EmulatorDownloadsBridge
    function onProgramReady(id: string, name: string, preset: string, program: string, replaces: string) {
      downloads.error = downloads.useProgram(preset, program, replaces)
    }
  }
  // The same for RetroArch; a newer RetroArch replaces the one Rancha downloaded before, so that entry follows it.
  Connections {
    target: RetroArchDownloadsBridge
    function onRetroArchReady(program: string) {
      if (downloads.isAdded(program)) return
      const ours = SettingsBridge.emulators.find(e => {
        if (e.preset !== "retroarch") return false
        const p = String(e.exe || "").replace(/\\/g, "/").toLowerCase()
        return p.indexOf("/.data/tools/retroarch/") >= 0 || p.indexOf("/rancha/tools/retroarch/") >= 0
      })
      const waiting = ours || SettingsBridge.emulators.find(e => e.preset === "retroarch" && !e.exe)
      downloads.error = waiting ? SettingsBridge.changeEmulator(waiting.id, "exe", program)
                                : SettingsBridge.addEmulator("retroarch", program)
    }
  }

  component Badge: Rectangle {
    property string label
    property bool strong: false
    implicitWidth: badgeText.implicitWidth + 14
    implicitHeight: 20
    radius: 10
    color: strong ? Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.22)
                  : Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.08)
    Text {
      id: badgeText
      anchors.centerIn: parent
      text: parent.label
      color: parent.strong ? ThemeBridge.tint : ThemeBridge.textDim
      font.pixelSize: 11
      font.weight: Font.DemiBold
    }
  }
  component Note: Text {
    Layout.fillWidth: true
    color: ThemeBridge.textDim
    font.pixelSize: 13
    lineHeight: 1.38
    wrapMode: Text.WordWrap
    linkColor: ThemeBridge.tint
    onLinkActivated: (link) => Qt.openUrlExternally(link)
    HoverHandler { cursorShape: parent.hoveredLink !== "" ? Qt.PointingHandCursor : Qt.ArrowCursor }
  }
  // A pickable tile (a console, or an emulator for it).
  component ChoiceTile: Rectangle {
    id: choice
    property string title: ""
    property string subtitle: ""
    property bool current: false
    property bool marked: false
    property string mark: "Added"
    property bool update: false  // an emulator Rancha downloaded for it has a newer version: a small dot
    property string consoleId: ""  // set for a console's tile: its mark in the middle, its name at the bottom
    readonly property bool hasLogo: choice.consoleId !== ""
    signal chosen()
    implicitWidth: choice.hasLogo ? 208 : 196
    implicitHeight: choice.hasLogo ? 142 : 62
    radius: ThemeBridge.radiusSmall
    color: choice.current ? Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.16)
                          : choiceArea.containsMouse ? Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.07)
                                                     : Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.04)
    border.color: choice.current ? ThemeBridge.tint : choice.marked ? choice.readyColor : ThemeBridge.border
    border.width: choice.marked && !choice.current ? 2 : 1
    readonly property color readyColor: "#3fb950"  // green: this console is ready to play
    Rectangle {
      anchors.fill: parent
      radius: parent.radius
      color: choice.readyColor
      opacity: 0.12
      visible: choice.marked
    }
    // A console's tile: its mark centred, then its whole name (up to two lines) and how it plays at the bottom.
    ColumnLayout {
      visible: choice.hasLogo
      anchors.fill: parent
      anchors.margins: 8
      anchors.topMargin: 12
      spacing: 3
      ConsoleLogo {
        Layout.alignment: Qt.AlignHCenter
        Layout.preferredWidth: 156
        Layout.preferredHeight: 60
        consoleId: choice.consoleId
        name: choice.title
      }
      Item { Layout.fillHeight: true }
      Text {
        Layout.fillWidth: true
        horizontalAlignment: Text.AlignHCenter
        text: choice.title
        color: ThemeBridge.text
        font.pixelSize: 13
        font.weight: Font.DemiBold
        wrapMode: Text.WordWrap
        maximumLineCount: 2
        elide: Text.ElideRight
      }
      RowLayout {
        Layout.alignment: Qt.AlignHCenter
        Layout.maximumWidth: parent.width
        spacing: 6
        Badge {
          visible: choice.marked
          label: choice.mark
          strong: true
        }
        Rectangle {
          visible: choice.update
          implicitWidth: 8
          implicitHeight: 8
          radius: 4
          color: ThemeBridge.tint
        }
        Text {
          Layout.fillWidth: true
          Layout.maximumWidth: implicitWidth
          text: choice.update ? "Update available" : choice.subtitle
          color: ThemeBridge.textDim
          font.pixelSize: 11
          elide: Text.ElideRight
        }
      }
    }
    ColumnLayout {
      visible: !choice.hasLogo
      anchors.fill: parent
      anchors.margins: 10
      spacing: 2
      RowLayout {
        Layout.fillWidth: true
        spacing: 6
        Text {
          Layout.fillWidth: true
          text: choice.title
          color: ThemeBridge.text
          font.pixelSize: 13
          font.weight: Font.DemiBold
          elide: Text.ElideRight
        }
        Badge {
          visible: choice.marked
          label: choice.mark
          strong: true
        }
        // Quiet on purpose: a dot and a word, only here, never a notice anywhere else.
        Rectangle {
          visible: choice.update
          implicitWidth: 8
          implicitHeight: 8
          radius: 4
          color: ThemeBridge.tint
        }
      }
      Text {
        Layout.fillWidth: true
        text: choice.update ? "Update available" : choice.subtitle
        color: ThemeBridge.textDim
        font.pixelSize: 11
        elide: Text.ElideRight
      }
    }
    MouseArea {
      id: choiceArea
      anchors.fill: parent
      hoverEnabled: true
      cursorShape: Qt.PointingHandCursor
      onClicked: { SoundBridge.play("tap"); choice.chosen() }
    }
  }
  component Progress: ColumnLayout {
    id: progress
    property var info: ({})
    property string doneText: "Installed"
    Layout.fillWidth: true
    spacing: 6
    Rectangle {
      Layout.fillWidth: true
      implicitHeight: 6
      radius: 3
      color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.08)
      Rectangle {
        width: parent.width * downloads.fraction(progress.info)
        height: parent.height
        radius: 3
        color: progress.info.stage === "failed" ? "#ff6b6b" : ThemeBridge.tint
      }
    }
    Note { text: (parent.info.name || "") + "  ·  " + downloads.stageText(parent.info, parent.doneText) }
  }
  component ListRow: Rectangle {
    default property alias content: rowLayout.data
    Layout.fillWidth: true
    implicitHeight: 44
    radius: ThemeBridge.radiusSmall
    color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.04)
    border.color: ThemeBridge.border
    RowLayout {
      id: rowLayout
      anchors.fill: parent
      anchors.leftMargin: 12
      anchors.rightMargin: 8
      spacing: 8
    }
  }

  property string biosError: ""  // what went wrong adding BIOS files

  // Add BIOS files: the user picks their own copies; Rancha copies them into RetroArch's system folder.
  FileDialog {
    id: biosDialog
    title: "Add BIOS files for " + (downloads.picked.name || "")
    fileMode: FileDialog.OpenFiles
    onAccepted: downloads.biosError = RetroArchDownloadsBridge.addBios(downloads.consoleId, selectedFiles)
  }

  property string biosScanText: ""  // how the last folder scan went

  // Look through a folder of the user's own files for the BIOS of every console. Nothing is downloaded.
  FolderDialog {
    id: biosScanDialog
    title: "Look for BIOS files in a folder"
    onAccepted: {
      downloads.biosError = ""
      downloads.biosScanText = ""
      RetroArchDownloadsBridge.scanBios(selectedFolder)
    }
  }

  Connections {
    target: RetroArchDownloadsBridge
    function onBiosScanned(result: var) {
      if (result.error) downloads.biosError = result.error
      const copied = result.copied || []
      if (result.looked === undefined) return  // the scan did not start
      let text = copied.length > 0
          ? "Added " + copied.length + " BIOS file(s): " + copied.map(c => c.name).join(", ") + "."
          : "No new BIOS files found in " + result.looked + " file(s)."
      if ((result.kept || 0) > 0) text += " " + result.kept + " already there."
      if (result.tooMany) text += " The folder has too many files; only part of it was looked at."
      downloads.biosScanText = text
    }
  }


  // ===== Tabs: a few makers at a time, so the page stays short (the idea of filter pills comes from Irori) =====
  // makers: [] = every console; ["*"] = the makers no other tab has.
  readonly property var tabs: [
    {name: "All", makers: []},
    {name: "Sony", makers: ["Sony"]},
    {name: "Nintendo", makers: ["Nintendo"]},
    {name: "Sega", makers: ["Sega"]},
    {name: "Microsoft", makers: ["Microsoft"]},
    {name: "NEC & SNK", makers: ["NEC", "SNK"]},
    {name: "Atari", makers: ["Atari"]},
    {name: "PC & Arcade", makers: ["Arcade", "Computers"]},
    {name: "Other", makers: ["*"]}
  ]
  property int tabIndex: 0
  readonly property var currentTab: tabs[tabIndex]
  // A new tab: keep the picked console if it is in this tab, else this tab's first ready one, else none.
  onTabIndexChanged: {
    if (picked.id && inTab(picked, currentTab)) return
    // Nothing ready in this tab: show no console from another tab; the user picks one in More consoles.
    consoleId = shownReady.length > 0 ? shownReady[0].id : ""
  }
  // The picked console is one of this tab: only then are its settings shown.
  readonly property bool pickedHere: (picked.id || "") !== "" && shown(picked)
  // Search by console name (or maker). While something is typed, every tab is searched, not only this one.
  property string consoleFilter: ""
  function shown(c) {
    const q = consoleFilter.trim().toLowerCase()
    if (q === "") return inTab(c, currentTab)
    return (c.name || "").toLowerCase().indexOf(q) >= 0 || (c.maker || "").toLowerCase().indexOf(q) >= 0
  }
  function inTab(c, tab) {
    if (tab.makers.length === 0) return true
    if (tab.makers[0] === "*") return !tabs.some(t => t.makers.indexOf(c.maker) >= 0)
    return tab.makers.indexOf(c.maker) >= 0
  }
  // The consoles of this tab that are ready to play: shown first, in green, and not again in the list below.
  readonly property var shownReady: consoles.filter(c => shown(c) && consoleReady(c))
  function pickConsole(id) { consoleId = id; selected = ""; consoleDialog.open(); Qt.callLater(listWays) }

  Flow {
    Layout.fillWidth: true
    spacing: 6
    Repeater {
      model: downloads.tabs
      delegate: Rectangle {
        id: pill
        required property var modelData
        required property int index
        readonly property bool current: downloads.tabIndex === pill.index
        visible: downloads.consoles.some(c => downloads.inTab(c, pill.modelData))
        implicitWidth: pillText.implicitWidth + 26
        implicitHeight: 28
        radius: height / 2
        color: pill.current ? Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.18)
             : pillArea.containsMouse ? Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.08)
             : Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.04)
        border.color: pill.current ? ThemeBridge.tint : ThemeBridge.border
        Text {
          id: pillText
          anchors.centerIn: parent
          text: pill.modelData.name
          color: pill.current ? ThemeBridge.tint : ThemeBridge.text
          font.pixelSize: 12
          font.weight: pill.current ? Font.DemiBold : Font.Normal
        }
        MouseArea {
          id: pillArea
          anchors.fill: parent
          hoverEnabled: true
          cursorShape: Qt.PointingHandCursor
          onClicked: {
            if (downloads.tabIndex !== pill.index) SoundBridge.play("tap")
            downloads.tabIndex = pill.index
          }
        }
      }
    }
    // Find a console by name, next to the tabs (searches every tab).
    RTextField {
      width: 220
      height: 28
      placeholderText: "Find a console…"
      text: downloads.consoleFilter
      onTextChanged: downloads.consoleFilter = text
    }
  }

  Note {
    visible: downloads.consoleFilter.trim() !== "" && !downloads.consoles.some(c => downloads.shown(c))
    text: "No console with that name."
  }
  // ===== The consoles that are ready to play (green), at the top =====
  SettingsCard {
    visible: downloads.shownReady.length > 0
    title: "Ready to play"
    note: "These consoles have what they need. Pick one to change how it plays."

    Flow {
      Layout.fillWidth: true
      spacing: 8
      Repeater {
        model: downloads.shownReady
        delegate: ChoiceTile {
          id: readyTile
          required property var modelData
          title: readyTile.modelData.name
          consoleId: readyTile.modelData.id
          subtitle: downloads.waysText(readyTile.modelData)
          current: downloads.consoleId === readyTile.modelData.id
          marked: true
          mark: "Ready"
          update: downloads.consoleHasUpdate(readyTile.modelData)
          onChosen: downloads.pickConsole(readyTile.modelData.id)
        }
      }
    }
  }

  // ===== Every other console of this tab (the ready ones are at the top, not here) =====
  SettingsCard {
    id: moreConsoles
    readonly property var list: downloads.consoles.filter(c => downloads.shown(c) && !downloads.consoleReady(c))
    visible: moreConsoles.list.length > 0
    title: downloads.shownReady.length > 0 ? "More consoles" : "Consoles"
    note: "Pick a console, then how to play it. For RetroArch, Rancha downloads the right core by itself."

    Repeater {
      model: downloads.makers
      delegate: ColumnLayout {
        id: group
        required property string modelData
        readonly property var list: moreConsoles.list.filter(c => c.maker === group.modelData)
        visible: group.list.length > 0
        Layout.fillWidth: true
        spacing: 6
        Text {
          text: group.modelData
          color: ThemeBridge.textDim
          font.pixelSize: 11
          font.weight: Font.DemiBold
        }
        Flow {
          Layout.fillWidth: true
          spacing: 8
          Repeater {
            model: group.list
            delegate: ChoiceTile {
              id: consoleTile
              required property var modelData
              title: consoleTile.modelData.name
              consoleId: consoleTile.modelData.id
              subtitle: downloads.waysText(consoleTile.modelData)
              current: downloads.consoleId === consoleTile.modelData.id
              update: downloads.consoleHasUpdate(consoleTile.modelData)
              onChosen: downloads.pickConsole(consoleTile.modelData.id)
            }
          }
        }
      }
    }
  }

  // ===== One console in its own window (a click on its tile opens it): how to play it, its BIOS, the picked emulator =====
  Popup {
    id: consoleDialog
    onAboutToShow: SoundBridge.play("open")
    onAboutToHide: SoundBridge.play("close")
    parent: Overlay.overlay
    x: Math.round((parent.width - width) / 2)  // qmllint disable Quick.layout-positioning
    y: Math.round((parent.height - height) / 2)  // qmllint disable Quick.layout-positioning
    width: Math.min(780, parent.width - 80)  // qmllint disable Quick.layout-positioning
    height: Math.min(dialogColumn.implicitHeight + 32, parent.height - 80)  // qmllint disable Quick.layout-positioning
    modal: true
    focus: true
    padding: 16
    background: Rectangle {
      color: ThemeBridge.surface
      SurfaceGloss {}
      radius: ThemeBridge.radius
      border.color: ThemeBridge.border
    }
    contentItem: Flickable {
      id: dialogFlick
      clip: true
      contentWidth: width
      contentHeight: dialogColumn.implicitHeight
      boundsBehavior: Flickable.StopAtBounds
      ScrollBar.vertical: RScrollBar {}
      SmoothWheel { flickable: dialogFlick }

      ColumnLayout {
        id: dialogColumn
        width: parent.width
        spacing: 20
        RowLayout {
          Layout.fillWidth: true
          spacing: 8
          ColumnLayout {
            Layout.fillWidth: true
            spacing: 2
            RowLayout {
              spacing: 8
              Text {
                text: downloads.picked.name || ""
                color: ThemeBridge.text
                font.pixelSize: 18
                font.weight: Font.DemiBold
                elide: Text.ElideRight
              }
              // One state for the whole console, as Irori shows it: an update first, then what is missing, then ready.
              Badge {
                visible: label !== ""
                label: downloads.waysWithUpdate > 0 ? "Update"
                     : downloads.bios.state === "missing" ? "Missing BIOS"
                     : downloads.consoleReady(downloads.picked) ? "Ready" : ""
                strong: label === "Ready" || label === "Update"
              }
            }
            Text {
              text: downloads.ways.length === 1 ? "1 emulator" : downloads.ways.length + " emulators"
              color: ThemeBridge.textDim
              font.pixelSize: 12
            }
          }
          RButton {
            small: true
            icon: "close"
            text: "Close"
            onClicked: consoleDialog.close()
          }
        }

        // ===== The emulators added for this console (once in a gear menu): always first =====
        SettingsCard {
          visible: downloads.pickedHere
          title: "Your emulators for " + (downloads.picked.name || "")
          note: downloads.menuEmulators.length > 0
                ? "The emulators you added for " + (downloads.picked.name || "") + ". Open one without a game to change its settings (controls, video, sound…)."
                : "No emulator for " + (downloads.picked.name || "") + " is added yet. Download one or add it by hand first."

          Repeater {
            model: downloads.menuEmulators
            delegate: Rectangle {
              id: emuCard
              required property var modelData
              readonly property bool advanced: downloads.openIds[emuCard.modelData.id] === true
              readonly property bool hasExe: (emuCard.modelData.exe || "") !== ""
              Layout.fillWidth: true
              implicitHeight: emuColumn.implicitHeight + 20
              radius: ThemeBridge.radiusSmall
              color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.04)
              border.color: ThemeBridge.border

              ColumnLayout {
                id: emuColumn
                x: 10
                y: 10
                width: parent.width - 20
                spacing: 6
                RowLayout {
                  Layout.fillWidth: true
                  spacing: 10
                  EmulatorLogo {
                    preset: emuCard.modelData.preset || ""
                    name: emuCard.modelData.name || ""
                    exe: emuCard.modelData.exe || ""
                    size: 38
                  }
                  ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Text {
                      Layout.fillWidth: true
                      text: emuCard.modelData.name || ""
                      color: ThemeBridge.text
                      font.pixelSize: 14
                      font.weight: Font.DemiBold
                      elide: Text.ElideRight
                    }
                    Text {
                      Layout.fillWidth: true
                      text: emuCard.hasExe ? emuCard.modelData.exe : "Program not chosen yet"
                      color: emuCard.hasExe ? ThemeBridge.textDim : "#ffb454"
                      font.pixelSize: 12
                      elide: Text.ElideMiddle
                    }
                  }
                }
                RowLayout {
                  Layout.fillWidth: true
                  spacing: 6
                  RButton {
                    small: true
                    visible: emuCard.hasExe
                    icon: "sliders"
                    text: "Open"
                    onClicked: {
                      downloads.menuError = RetroArchDownloadsBridge.openEmulator(emuCard.modelData.exe)
                      if (downloads.menuError === "") consoleDialog.close()
                    }
                  }
                  RButton {
                    small: true
                    primary: !emuCard.hasExe
                    icon: "folder"
                    text: emuCard.hasExe ? "Change…" : "Choose program…"
                    onClicked: { downloads.menuError = ""; downloads.chooseProgram(emuCard.modelData.id) }
                  }
                  RButton {
                    small: true
                    icon: "close"
                    text: "Remove"
                    onClicked: { downloads.menuError = ""; SettingsBridge.removeEmulator(emuCard.modelData.id) }
                  }
                  Item { Layout.fillWidth: true }
                  RButton {
                    small: true
                    text: emuCard.advanced ? "Hide advanced" : "Advanced"
                    onClicked: {
                      const open = Object.assign({}, downloads.openIds)
                      open[emuCard.modelData.id] = !emuCard.advanced
                      downloads.openIds = open
                    }
                  }
                }
                ColumnLayout {
                  visible: emuCard.advanced
                  Layout.fillWidth: true
                  spacing: 6
                  Note { text: "Name" }
                  RTextField {
                    Layout.fillWidth: true
                    maximumLength: 80
                    text: emuCard.modelData.name || ""
                    onEditingFinished: downloads.menuError = SettingsBridge.changeEmulator(emuCard.modelData.id, "name", text)
                  }
                  Note { text: "Command-line arguments" }
                  RTextField {
                    Layout.fillWidth: true
                    maximumLength: 1000
                    text: emuCard.modelData.args || ""
                    placeholderText: '-f "{rom}"'
                    onEditingFinished: downloads.menuError = SettingsBridge.changeEmulator(emuCard.modelData.id, "args", text)
                  }
                  Note { text: "Main file inside a game folder (only for games kept as folders)" }
                  RTextField {
                    Layout.fillWidth: true
                    maximumLength: 200
                    text: emuCard.modelData.entry || ""
                    placeholderText: "for example code\\*.rpx   (empty = give the folder itself)"
                    onEditingFinished: downloads.menuError = SettingsBridge.changeEmulator(emuCard.modelData.id, "entry", text)
                  }
                  Note {
                    font.pixelSize: 11
                    text: "{rom} = the game file or folder, {entry} = the main file found inside the folder"
                          + (emuCard.modelData.retroarch ? ", {core} = the RetroArch core (read from the \"cores\" folder next to the program)" : "") + "."
                          + (emuCard.modelData.preset === "custom" ? "" : " These arguments are a starting point and not verified: check the emulator’s documentation if a game does not start.")
                  }
                }
              }
            }
          }
          Note {
            visible: downloads.menuError !== ""
            text: downloads.menuError
            color: "#ff6b6b"
          }
        }

        // ===== How to play the picked console =====
        SettingsCard {
          visible: downloads.pickedHere
          title: "Play " + (downloads.picked.name || "")
          note: "Pick an emulator: download it, or add one you already have."

          // One card per emulator, as Irori lays them out: its state, the version in use and its size, and an
          // update right on the card. Only versions Rancha downloaded have a version: a program the user picked does not.
          Repeater {
            model: downloads.ways
            delegate: Rectangle {
              id: wayCard
              required property var modelData
              readonly property var latest: downloads.wayLatest(modelData)
              readonly property var have: downloads.wayInstalled(modelData)
              readonly property bool here: downloads.selected === modelData.key
              readonly property bool working: modelData.download !== null && downloads.job.id === modelData.download.id && downloads.jobRunning
              Layout.fillWidth: true
              implicitHeight: cardRow.implicitHeight + 20
              radius: ThemeBridge.radiusSmall
              color: here ? Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.08) : Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.04)
              border.color: here ? ThemeBridge.tint : ThemeBridge.border
              MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: {
                  SoundBridge.play("tap")
                  downloads.selected = wayCard.here ? "" : wayCard.modelData.key
                }
              }
              RowLayout {
                id: cardRow
                x: 12
                y: 10
                width: parent.width - 24
                spacing: 10
                EmulatorLogo {
                  preset: wayCard.modelData.preset || ""
                  name: wayCard.modelData.name || ""
                  exe: wayCard.modelData.exe || ""
                  size: 42
                }
                ColumnLayout {
                  Layout.fillWidth: true
                  spacing: 3
                  RowLayout {
                    spacing: 6
                    Text {
                      text: wayCard.modelData.preset === "retroarch" ? "RetroArch · " + (downloads.picked.core || "") : wayCard.modelData.name
                      color: ThemeBridge.text
                      font.pixelSize: 14
                      font.weight: Font.DemiBold
                    }
                    Badge { visible: downloads.hasPreset(wayCard.modelData.preset); label: "Added"; strong: true }
                  }
                  Text {
                    Layout.fillWidth: true
                    text: wayCard.modelData.preset === "retroarch" ? "Built into RetroArch · " + (downloads.picked.installed ? "core downloaded" : "Rancha downloads the core")
                        : wayCard.modelData.download ? "Standalone emulator · " + wayCard.modelData.download.license
                        : "Rancha cannot download this one: add it and choose its program"
                    color: ThemeBridge.textDim
                    font.pixelSize: 12
                    elide: Text.ElideRight
                  }
                  Text {
                    Layout.fillWidth: true
                    visible: text !== ""
                    // Installed: the installed version ("Version 2026-11-26 · Downloaded by Rancha · 92 MB").
                    // Not installed yet: only the download size.
                    text: wayCard.have ? "Version " + wayCard.have.version + " · Downloaded by Rancha"
                                         + (wayCard.have.size ? " · " + downloads.size(wayCard.have.size) : "")
                        : wayCard.latest ? "Download size: " + downloads.size(wayCard.latest.size)
                        : downloads.wayListing(wayCard.modelData).loading ? "Asking GitHub…" : ""
                    color: ThemeBridge.textDim
                    font.pixelSize: 12
                    elide: Text.ElideRight
                  }
                }
                RButton {
                  small: true
                  primary: true
                  icon: "refresh"
                  visible: wayCard.latest !== null && wayCard.latest.update && !wayCard.working
                  enabled: !downloads.jobRunning
                  text: wayCard.latest ? "Update to " + wayCard.latest.version : ""
                  onClicked: {
                    downloads.selected = wayCard.modelData.key
                    downloads.error = ""
                    EmulatorDownloadsBridge.dismiss()
                    downloads.error = EmulatorDownloadsBridge.install(wayCard.modelData.download.id, wayCard.latest.tag)
                  }
                }
                Badge { visible: wayCard.working; label: "Downloading…" }
                RButton {
                  small: true
                  text: wayCard.here ? "Hide" : "Details"
                  onClicked: downloads.selected = wayCard.here ? "" : wayCard.modelData.key
                }
              }
            }
          }
          // RetroArch: the user never picks a core; Rancha downloads the one for this console.
          RowLayout {
            visible: downloads.isRetroArch && (downloads.picked.core || "") !== ""
            Layout.fillWidth: true
            spacing: 8
            Note {
              text: downloads.picked.installed ? "The core for " + (downloads.picked.name || "") + " is downloaded."
                    : RetroArchDownloadsBridge.program === ""
                    ? "Rancha downloads RetroArch and then the " + (downloads.picked.core || "") + " core, which plays " + (downloads.picked.name || "") + "."
                    : "Rancha downloads the " + (downloads.picked.core || "") + " core, which plays " + (downloads.picked.name || "") + "."
            }
            RButton {
              visible: !downloads.picked.installed
              icon: "plus"
              text: RetroArchDownloadsBridge.program === "" ? "Download RetroArch + core" : "Download core"
              enabled: !downloads.raRunning
              onClicked: downloads.error = RetroArchDownloadsBridge.installSystem(downloads.picked.id)
            }
          }
        }

        Rectangle {
          visible: downloads.error !== ""
          Layout.fillWidth: true
          implicitHeight: errorText.implicitHeight + 20
          radius: ThemeBridge.radiusSmall
          color: Qt.rgba(1, 0.42, 0.42, 0.12)
          border.color: Qt.rgba(1, 0.42, 0.42, 0.5)
          Text {
            id: errorText
            x: 12
            y: 10
            width: parent.width - 24
            text: downloads.error
            color: "#ff6b6b"
            font.pixelSize: 12
            wrapMode: Text.WordWrap
          }
        }

        // ===== The picked emulator =====
        SettingsCard {
          visible: downloads.pickedHere && downloads.selected !== ""
          title: downloads.item.name || ""
          note: downloads.download ? "<a href=\"https://github.com/" + downloads.download.repo + "\">github.com/" + downloads.download.repo + "</a>  ·  " + downloads.download.license
              : downloads.isRetroArch ? "From the libretro buildbot (buildbot.libretro.com)."
              : "Rancha cannot download this one. Add it and choose its program."

          // --- download from GitHub: the newest working version only ---
          ColumnLayout {
            visible: downloads.download !== null
            Layout.fillWidth: true
            spacing: 8
            Note {
              visible: downloads.listing.loading === true
              text: "Asking GitHub for the newest version…"
            }
            Note {
              visible: (downloads.listing.error || "") !== ""
              text: downloads.listing.error || ""
              color: "#ff6b6b"
            }
            Note {
              visible: downloads.listing.fetched === true && !downloads.listing.loading && downloads.latest === null
              text: "There is no ready build of this emulator for this computer right now."
            }
            ListRow {
              visible: downloads.latest !== null
              Text {
                Layout.fillWidth: true
                // Only the download size: the version of an emulator does not matter to the user.
                text: !downloads.latest ? ""
                      : (downloads.latest.installed ? "Up to date"
                         : downloads.installedHere.length > 0 ? "An update is ready" : "Ready to download")
                        + (downloads.latest.size && !downloads.latest.installed
                           ? "  ·  " + (downloads.unfinishedHere > 0 && !downloads.jobRunning
                                        ? downloads.size(downloads.unfinishedHere) + " of " + downloads.size(downloads.latest.size) + " downloaded"
                                        : downloads.size(downloads.latest.size)) : "")
                color: ThemeBridge.text
                font.pixelSize: 12
                elide: Text.ElideRight
              }
              Badge { visible: downloads.latest !== null && downloads.latest.checked; label: "Checksum" }
              RButton {
                small: true
                primary: true
                icon: "plus"
                visible: downloads.latest !== null && !downloads.latest.installed
                enabled: !downloads.jobRunning
                text: downloads.unfinishedHere > 0 ? "Resume" : downloads.installedHere.length > 0 ? "Update" : "Download"
                onClicked: {
                  downloads.error = ""
                  EmulatorDownloadsBridge.dismiss()
                  downloads.error = EmulatorDownloadsBridge.install(downloads.download.id, downloads.latest.tag)
                }
              }
              Badge { visible: downloads.latest !== null && downloads.latest.installed; label: "Installed"; strong: true }
            }
            RowLayout {
              visible: (downloads.listing.error || "") !== "" || downloads.listing.fetched === true
              spacing: 8
              RButton {
                small: true
                icon: "refresh"
                text: "Check again"
                enabled: !downloads.listing.loading
                onClicked: EmulatorDownloadsBridge.refresh(downloads.download.id)
              }
            }
            RowLayout {
              visible: downloads.download !== null && downloads.job.id === downloads.download.id
              Layout.fillWidth: true
              spacing: 8
              Progress { info: downloads.job; doneText: "Installed and added to your emulators" }
              RButton {
                small: true
                icon: "close"
                text: downloads.jobRunning ? "Cancel" : "Hide"
                onClicked: downloads.jobRunning ? EmulatorDownloadsBridge.cancel() : EmulatorDownloadsBridge.dismiss()
              }
            }
            Repeater {
              model: downloads.installedHere
              delegate: ListRow {
                id: installedRow
                required property var modelData
                Text {
                  Layout.fillWidth: true
                  // Once downloaded, the installed version is shown; before that, only the download size.
                  text: (installedRow.modelData.older ? "Older version " + installedRow.modelData.version + ", kept in case the new one has a problem"
                                                      : "Installed version " + installedRow.modelData.version)
                        + (installedRow.modelData.size ? "  ·  " + downloads.size(installedRow.modelData.size) : "")
                        + (installedRow.modelData.program ? "" : "  ·  no program found in it")
                  color: ThemeBridge.text
                  font.pixelSize: 12
                  elide: Text.ElideRight
                }
                Badge { visible: downloads.isAdded(installedRow.modelData.program); label: "Added"; strong: true }
                RButton {
                  small: true
                  icon: "plus"
                  text: "Add"
                  visible: installedRow.modelData.program !== "" && !downloads.isAdded(installedRow.modelData.program)
                  enabled: !downloads.listFull
                  onClicked: downloads.error = downloads.useProgram(installedRow.modelData.preset, installedRow.modelData.program, "")
                }
                RButton {
                  small: true
                  icon: "close"
                  text: downloads.confirmRemove === installedRow.modelData.folder ? "Remove for sure" : "Remove"
                  onClicked: {
                    if (downloads.confirmRemove !== installedRow.modelData.folder) {
                      downloads.confirmRemove = installedRow.modelData.folder
                      return
                    }
                    downloads.confirmRemove = ""
                    downloads.error = EmulatorDownloadsBridge.remove(installedRow.modelData.folder)
                  }
                }
              }
            }
          }

          // --- RetroArch from the libretro buildbot ---
          ColumnLayout {
            visible: downloads.isRetroArch
            Layout.fillWidth: true
            spacing: 8
            Note {
              visible: RetroArchDownloadsBridge.loading
              text: "Asking the libretro buildbot…"
            }
            Note {
              visible: RetroArchDownloadsBridge.listError !== ""
              text: RetroArchDownloadsBridge.listError
              color: "#ff6b6b"
            }
            ListRow {
              Text {
                Layout.fillWidth: true
                text: (RetroArchDownloadsBridge.latestVersion !== "" ? "Newest version " + RetroArchDownloadsBridge.latestVersion
                                                                    : "Newest version not known yet")
                      + (RetroArchDownloadsBridge.installedVersion !== "" ? "  ·  downloaded " + RetroArchDownloadsBridge.installedVersion : "")
                color: ThemeBridge.text
                font.pixelSize: 12
                elide: Text.ElideRight
              }
              RButton {
                small: true
                primary: true
                icon: "plus"
                visible: RetroArchDownloadsBridge.latestVersion !== ""
                         && RetroArchDownloadsBridge.installedVersion !== RetroArchDownloadsBridge.latestVersion
                enabled: !downloads.raRunning
                text: RetroArchDownloadsBridge.installedVersion !== "" ? "Update" : "Download"
                onClicked: {
                  downloads.error = ""
                  RetroArchDownloadsBridge.dismiss()
                  downloads.error = RetroArchDownloadsBridge.installRetroArch()
                }
              }
              Badge {
                visible: RetroArchDownloadsBridge.installedVersion !== ""
                         && RetroArchDownloadsBridge.installedVersion === RetroArchDownloadsBridge.latestVersion
                label: "Installed"
                strong: true
              }
              RButton {
                small: true
                icon: "plus"
                text: "Add"
                visible: RetroArchDownloadsBridge.program !== "" && !downloads.isAdded(RetroArchDownloadsBridge.program)
                enabled: !downloads.listFull
                onClicked: downloads.error = downloads.useProgram("retroarch", RetroArchDownloadsBridge.program)
              }
              RButton {
                small: true
                icon: "close"
                visible: RetroArchDownloadsBridge.installedVersion !== ""
                text: downloads.confirmRemove === "retroarch" ? "Remove for sure" : "Remove"
                onClicked: {
                  if (downloads.confirmRemove !== "retroarch") {
                    downloads.confirmRemove = "retroarch"
                    return
                  }
                  downloads.confirmRemove = ""
                  downloads.error = RetroArchDownloadsBridge.removeRetroArch()
                }
              }
            }
            RowLayout {
              visible: downloads.raJob.stage !== undefined
              Layout.fillWidth: true
              spacing: 8
              Progress {
                info: downloads.raJob
                doneText: downloads.raJob.kind === "retroarch" ? "Installed and added to your emulators" : "Installed"
              }
              RButton {
                small: true
                icon: "close"
                text: downloads.raRunning ? "Cancel" : "Hide"
                onClicked: downloads.raRunning ? RetroArchDownloadsBridge.cancel() : RetroArchDownloadsBridge.dismiss()
              }
            }

            Text {
              Layout.topMargin: 6
              text: "Cores"
              color: ThemeBridge.text
              font.pixelSize: 13
              font.weight: Font.DemiBold
            }
            Note {
              text: RetroArchDownloadsBridge.installedVersion !== ""
                    ? "Cores go next to the downloaded RetroArch. Each is checked against the buildbot's checksum."
                    : "Without a downloaded RetroArch, cores go to ~/.config/retroarch/cores (where RetroArch keeps them)."
            }
            RowLayout {
              Layout.fillWidth: true
              spacing: 8
              RTextField {
                Layout.fillWidth: true
                placeholderText: "Find a core (snes9x, mgba, mupen64plus_next…)"
                text: downloads.coreFilter
                onTextChanged: downloads.coreFilter = text
              }
              RButton {
                small: true
                icon: "refresh"
                text: "Check again"
                enabled: !RetroArchDownloadsBridge.loading
                onClicked: RetroArchDownloadsBridge.refresh()
              }
              RButton { small: true; icon: "folder"; text: "Open the folder"; onClicked: RetroArchDownloadsBridge.openFolder() }
            }
            Note {
              visible: downloads.shownCores.length === 0
              text: downloads.coreFilter.trim() === "" ? "No cores downloaded yet. Type a name to find one."
                                                       : "No core with that name for this computer."
            }
            Repeater {
              model: downloads.shownCores
              delegate: ListRow {
                id: coreRow
                required property var modelData
                implicitHeight: 38
                Text {
                  Layout.fillWidth: true
                  text: coreRow.modelData.id + (coreRow.modelData.date ? "  ·  " + coreRow.modelData.date : "")
                  color: ThemeBridge.text
                  font.pixelSize: 12
                  elide: Text.ElideRight
                }
                RButton {
                  small: true
                  icon: "plus"
                  visible: !coreRow.modelData.installed
                  enabled: !downloads.raRunning
                  text: "Download"
                  onClicked: {
                    downloads.error = ""
                    RetroArchDownloadsBridge.dismiss()
                    downloads.error = RetroArchDownloadsBridge.installCore(coreRow.modelData.id)
                  }
                }
                Badge { visible: coreRow.modelData.installed; label: "Installed"; strong: true }
                RButton {
                  small: true
                  icon: "close"
                  visible: coreRow.modelData.installed
                  text: "Remove"
                  onClicked: downloads.error = RetroArchDownloadsBridge.removeCore(coreRow.modelData.id)
                }
              }
            }
          }

          // --- by hand ---
          RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 4
            spacing: 8
            RButton {
              icon: "folder"
              text: "Add manually"
              enabled: !downloads.listFull
              onClicked: downloads.addManually(downloads.item.preset)
            }
            RButton {
              visible: downloads.download !== null
              small: true
              icon: "folder"
              text: "Open the downloads folder"
              onClicked: EmulatorDownloadsBridge.openFolder()
            }
            Note {
              visible: downloads.listFull
              text: "The list is full. Remove an emulator to add another one."
            }
          }
        }

        // ===== Firmware and keys for consoles whose files are not simple BIOS files (3DS, Switch, PS3, Vita) =====
        SettingsCard {
          visible: downloads.pickedHere && downloads.firmwareGuideText !== ""
          title: "Firmware and keys for " + (downloads.picked.name || "")
          Note { text: downloads.firmwareGuideText }
          Note { text: "Rancha does not include, check or download firmware, keys or games. Use only files from your own console or the maker's official update." }
        }

        // ===== The picked console's BIOS (the idea comes from Irori). The user brings the files: Rancha never downloads them =====
        SettingsCard {
          visible: downloads.pickedHere && (downloads.bios.files || []).length > 0
          title: "BIOS for " + (downloads.picked.name || "")
          note: downloads.bios.rule === "all" ? "Every file below is needed. Add your own copies: Rancha does not download BIOS files."
              : downloads.bios.rule === "anyOf" ? "One of these files is needed (usually the one of your region). Add your own copy: Rancha does not download BIOS files."
              : "Not needed to play, but some games or features use them. Add your own copies: Rancha does not download BIOS files."

          Repeater {
            model: downloads.bios.files || []
            delegate: ListRow {
              id: biosRow
              required property var modelData
              Text {
                Layout.fillWidth: true
                text: biosRow.modelData.name
                color: ThemeBridge.text
                font.pixelSize: 13
                elide: Text.ElideRight
              }
              Badge {
                visible: (biosRow.modelData.region || "") !== ""
                label: biosRow.modelData.region || ""
              }
              Badge {
                // found = a known good copy is there; bad = a file is there, but not a known good copy
                label: biosRow.modelData.found ? "Found" : biosRow.modelData.bad ? "Not verified" : "Missing"
                strong: biosRow.modelData.found
              }
            }
          }
          Note {
            text: downloads.bios.state === "ready" ? "Ready: " + (downloads.picked.name || "") + " has the BIOS it needs."
                : downloads.bios.state === "missing" ? (downloads.picked.name || "") + " cannot play until its BIOS is added."
                : downloads.bios.state === "unverified" ? "A file is there, but it is not a known good copy. It may be a bad dump or another version; games may not start."
                : downloads.bios.state === "partial" ? "Some optional files are missing."
                : ""
            visible: text !== ""
          }
          Note {
            visible: downloads.biosError !== ""
            text: downloads.biosError
          }
          Note {
            visible: RetroArchDownloadsBridge.biosScanning || downloads.biosScanText !== ""
            text: RetroArchDownloadsBridge.biosScanning ? "Looking for BIOS files…" : downloads.biosScanText
          }
          RowLayout {
            spacing: 8
            RButton {
              icon: "plus"
              text: "Add BIOS files…"
              onClicked: biosDialog.open()
            }
            RButton {
              icon: "search"
              text: "Find in a folder…"
              enabled: !RetroArchDownloadsBridge.biosScanning
              onClicked: biosScanDialog.open()
            }
            RButton {
              icon: "folder"
              text: "Open BIOS folder"
              onClicked: RetroArchDownloadsBridge.openBiosFolder(downloads.picked.id || "")
            }
          }
          Note {
            // One folder per console (R10h, the idea comes from Irori): copied, never linked, and never over a file
            text: "Rancha keeps these files in one folder for this console, and copies them into the emulator's own BIOS folder when a game starts. A file already there is never replaced."
          }
        }
      }
    }
  }
}
