import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Rancha

// Settings > Linux gaming (R10a). Split into sections picked from a tab bar at the top, so the page stays short:
// Versions (the Wine / Proton builds found and the default one), Downloads (R10b: get GE-Proton and others), umu-launcher (never required), Prefixes (where the
// games' Windows folders go) and Game options (what new games start with). Everything goes through GamingBridge,
// which has the core check it before gaming.json is saved.
ColumnLayout {
  id: gaming
  Layout.fillWidth: true
  spacing: 20

  property string error: ""
  property string section: "versions"  // the open section (kept while the app runs)
  readonly property var sections: [
    { id: "versions", label: "Versions", icon: "wine" },
    { id: "downloads", label: "Downloads", icon: "save" },
    { id: "graphics", label: "Graphics", icon: "image" },
    { id: "umu", label: "umu-launcher", icon: "play" },
    { id: "prefixes", label: "Prefixes", icon: "folder" },
    { id: "options", label: "Game options", icon: "sliders" },
    { id: "system", label: "System", icon: "info" }
  ]
  // Read when the System section is first opened (vulkaninfo and the --version calls take a moment).
  property var systemLines: []
  property var cacheInfo: ({})
  property bool confirmCache: false
  // ---- Prefix manager (R10, Irori-inspired): the known prefixes, their backups and a restore in one click
  property string prefixError: ""
  property var prefixRows: []
  property string backupOpenPath: ""
  property string backupOpenGame: ""
  property var backupRows: []
  property string confirmRestore: ""
  function sizeText(bytes) {
    const n = Number(bytes || 0)
    if (n <= 0) return "0 MB"
    const mb = n / 1048576
    return mb >= 1024 ? (mb / 1024).toFixed(2) + " GB" : Math.max(1, Math.round(mb)) + " MB"
  }
  function refreshPrefixes() {
    const rows = GamingBridge.prefixes().map(r => {
      const hasGame = r.gameId !== "" && !r.isTemplate
      let displayName = r.name
      if (hasGame) {
        const it = LibraryModel.itemById(r.gameId)
        if (it && it.name) displayName = it.name
      }
      const backups = hasGame ? GamingBridge.listPrefixBackups(r.gameId) : []
      return Object.assign({}, r, { hasGame: hasGame, displayName: displayName, backupCount: backups.length })
    })
    prefixRows = rows
    if (backupOpenPath !== "") {
      const open = rows.find(r => r.path === backupOpenPath)
      if (open && open.hasGame) backupRows = GamingBridge.listPrefixBackups(open.gameId)
      else { backupOpenPath = ""; backupOpenGame = ""; backupRows = [] }
    }
  }
  function toggleBackups(row) {
    confirmRestore = ""
    if (backupOpenPath === row.path) { backupOpenPath = ""; backupOpenGame = ""; backupRows = []; return }
    backupOpenPath = row.path
    backupOpenGame = row.gameId
    backupRows = row.hasGame ? GamingBridge.listPrefixBackups(row.gameId) : []
  }
  onSectionChanged: if (section === "prefixes") refreshPrefixes()
  Connections {
    target: GamingBridge
    function onPrefixesChanged() {
      if (gaming.visible && gaming.section === "prefixes") gaming.refreshPrefixes()
    }
  }
  function refreshCache() { confirmCache = false; cacheInfo = GamingBridge.shaderCacheInfo("") }
  function cacheSizeText(info) {
    const bytes = Number(info.globalBytes || 0)
    const files = Number(info.globalFiles || 0)
    if (bytes <= 0) return "Empty"
    const mb = bytes / 1048576
    return (mb >= 1024 ? (mb / 1024).toFixed(2) + " GB" : Math.max(1, Math.round(mb)) + " MB") + "  ·  " + files + " files"
  }
  function pick(id) {
    error = ""
    section = id
    if (id === "system") {
      if (systemLines.length === 0) systemLines = GamingBridge.systemInfo(false)
      refreshCache()
    }
  }

  readonly property bool umuFound: GamingBridge.umuRun !== ""
  readonly property string prefixesShown: GamingBridge.prefixesFolder !== "" ? GamingBridge.prefixesFolder
                                                                             : GamingBridge.defaultPrefixesFolder
  // "Automatic" first, then every version found, then the chosen one when it is not installed any more.
  readonly property var buildChoices: {
    const builds = GamingBridge.builds
    const best = GamingBridge.recommended
    const chosen = GamingBridge.defaultBuild
    return [{ bin: "", label: "Automatic" + (best !== "" ? " (now " + GamingBridge.buildLabel(best) + ")" : "") }]
      .concat(builds.map(b => ({ bin: b.bin, label: b.label + " · " + b.source })))
      .concat(chosen !== "" && !builds.some(b => b.bin === chosen) ? [{ bin: chosen, label: chosen + " (not found)" }] : [])
  }

  Component.onCompleted: {
    if (visible) GamingBridge.ensureScanned()
    if (visible && section === "prefixes") refreshPrefixes()
  }
  onVisibleChanged: {
    if (visible) GamingBridge.ensureScanned()
    if (visible && section === "prefixes") refreshPrefixes()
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
  component Label: Text {
    Layout.fillWidth: true
    color: ThemeBridge.text
    font.pixelSize: 14
    font.weight: Font.DemiBold
    wrapMode: Text.WordWrap
  }

  // ---- the section tabs
  Rectangle {
    Layout.fillWidth: true
    implicitHeight: 46
    radius: ThemeBridge.radiusSmall + 3
    color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.05)
    border.color: ThemeBridge.border
    RowLayout {
      anchors.fill: parent
      anchors.margins: 4
      spacing: 4
      Repeater {
        model: gaming.sections
        delegate: Rectangle {
          id: sectionTab
          required property var modelData
          readonly property bool selected: gaming.section === modelData.id
          Layout.fillWidth: true
          Layout.fillHeight: true
          radius: ThemeBridge.radiusSmall
          color: selected ? Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.22)
                 : sectionArea.containsMouse ? Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.07) : "transparent"
          border.width: selected ? 1 : 0
          border.color: Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.55)
          Behavior on color { ColorAnimation { duration: ThemeBridge.fastMs } }
          Accessible.role: Accessible.PageTab
          Accessible.name: modelData.label
          Row {
            anchors.centerIn: parent
            spacing: 8
            Icon {
              anchors.verticalCenter: parent.verticalCenter
              name: sectionTab.modelData.icon
              size: 15
              color: sectionTab.selected ? ThemeBridge.tint : ThemeBridge.textDim
            }
            Text {
              anchors.verticalCenter: parent.verticalCenter
              text: sectionTab.modelData.label
              color: sectionTab.selected ? ThemeBridge.text : ThemeBridge.textDim
              font.pixelSize: 13
              font.weight: sectionTab.selected ? Font.DemiBold : Font.Normal
            }
            // the number of versions found, or a dot when umu is not installed
            Badge {
              anchors.verticalCenter: parent.verticalCenter
              visible: sectionTab.modelData.id === "versions" && GamingBridge.scanned
              label: String(GamingBridge.builds.length)
              strong: sectionTab.selected
            }
            Rectangle {
              anchors.verticalCenter: parent.verticalCenter
              visible: sectionTab.modelData.id === "umu"
              width: 7
              height: 7
              radius: 3.5
              color: gaming.umuFound ? (GamingBridge.useUmu ? "#3ecf8e" : ThemeBridge.textDim) : "#ffb454"
            }
          }
          MouseArea {
            id: sectionArea
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: { SoundBridge.play("tap"); gaming.pick(sectionTab.modelData.id) }
          }
        }
      }
    }
  }

  Rectangle {
    visible: gaming.error !== ""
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
      text: gaming.error
      color: "#ff6b6b"
      font.pixelSize: 12
      wrapMode: Text.WordWrap
    }
  }

  // ===== Versions =====
  ColumnLayout {
    visible: gaming.section === "versions"
    Layout.fillWidth: true
    spacing: 20

    SettingsCard {
      title: "Used by default"
      note: "The version a game starts with unless it picks its own in its edit window."
      RComboBox {
        Layout.fillWidth: true
        textRole: "label"
        valueRole: "bin"
        model: gaming.buildChoices
        currentIndex: Math.max(0, gaming.buildChoices.findIndex(c => c.bin === GamingBridge.defaultBuild))
        onActivated: GamingBridge.defaultBuild = currentValue
      }
      Note { text: "Automatic takes the newest Proton-GE, then other Proton builds, then Wine." }
    }

    SettingsCard {
      title: "Found on this PC"
      note: "Rancha looks in its own folder and in the folders of Steam, Heroic, Lutris and Bottles, and uses your distribution's Wine too. Nothing is changed there; new versions come from the Downloads tab."

      RowLayout {
        Layout.fillWidth: true
        spacing: 8
        Text {
          Layout.fillWidth: true
          text: !GamingBridge.scanned ? "Looking…"
                : GamingBridge.builds.length === 0 ? "None found yet."
                : GamingBridge.builds.length === 1 ? "1 version found." : GamingBridge.builds.length + " versions found."
          color: ThemeBridge.text
          font.pixelSize: 13
        }
        RButton { small: true; icon: "refresh"; text: "Look again"; onClicked: { gaming.error = ""; GamingBridge.rescan() } }
        RButton { small: true; icon: "plus"; text: "Add by hand…"; onClicked: { gaming.error = ""; customPicker.open() } }
      }

      Repeater {
        model: GamingBridge.builds
        delegate: Rectangle {
          id: buildRow
          required property var modelData
          Layout.fillWidth: true
          implicitHeight: 50
          radius: ThemeBridge.radiusSmall
          color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.04)
          border.color: buildRow.modelData.bin === GamingBridge.defaultBuild ? ThemeBridge.tint : ThemeBridge.border
          RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 12
            anchors.rightMargin: 8
            spacing: 10
            Icon {
              name: "wine"
              size: 16
              color: buildRow.modelData.kind === "proton" ? ThemeBridge.tint : ThemeBridge.textDim
            }
            ColumnLayout {
              Layout.fillWidth: true
              spacing: 1
              Text { Layout.fillWidth: true; text: buildRow.modelData.label; color: ThemeBridge.text; font.pixelSize: 13; elide: Text.ElideRight }
              Text { Layout.fillWidth: true; text: buildRow.modelData.bin; color: ThemeBridge.textDim; font.pixelSize: 11; elide: Text.ElideMiddle }
            }
            Badge { visible: buildRow.modelData.bin === GamingBridge.defaultBuild; label: "Default"; strong: true }
            Badge { visible: buildRow.modelData.recommended; label: "Recommended"; strong: true }
            Badge { label: buildRow.modelData.kind === "proton" ? "Proton" : "Wine" }
            Badge { label: buildRow.modelData.source }
            RButton {
              visible: buildRow.modelData.custom
              small: true
              icon: "close"
              tip: "Remove this version from the list (the files stay)"
              onClicked: GamingBridge.removeCustomBuild(buildRow.modelData.bin)
            }
          }
        }
      }

      Note {
        visible: GamingBridge.scanned && GamingBridge.builds.length === 0
        text: "Get one in the Downloads tab, install Wine from your distribution, or put a Proton build (for example GE-Proton) into ~/.steam/root/compatibilitytools.d, then press Look again."
      }

      ToggleRow {
        Layout.topMargin: 4
        name: "Also list Valve's Proton"
        note: "The Proton versions Steam installs in steamapps/common. They work best through Steam itself, so they are hidden unless you want them."
        checked: GamingBridge.showValveProton
        onToggled: (value) => GamingBridge.showValveProton = value
      }
    }
  }

  // ===== Downloads =====
  ToolDownloads {
    visible: gaming.section === "downloads"
    Layout.fillWidth: true
  }

  // ===== Graphics (DXVK / VKD3D-Proton) =====
  GraphicsTools {
    visible: gaming.section === "graphics"
    Layout.fillWidth: true
  }

  // ===== umu-launcher =====
  SettingsCard {
    visible: gaming.section === "umu"
    title: "umu-launcher"
    note: "Starts Proton games inside Steam's runtime, the way Steam does, which helps some games. It is never required."

    RowLayout {
      Layout.fillWidth: true
      spacing: 8
      Rectangle {
        Layout.alignment: Qt.AlignTop
        Layout.topMargin: 5
        width: 8
        height: 8
        radius: 4
        color: gaming.umuFound ? "#3ecf8e" : "#ffb454"
      }
      Text {
        Layout.fillWidth: true
        text: gaming.umuFound ? "Installed: " + GamingBridge.umuRun
                              : "Not installed. Proton games start with Proton alone; install umu-launcher from your distribution to use it."
        color: ThemeBridge.text
        font.pixelSize: 12
        wrapMode: Text.WrapAnywhere
      }
    }
    ToggleRow {
      name: "Use umu-run for Proton games"
      note: "When this is off, or a game turns it off in its own options, Proton starts the game directly."
      checked: GamingBridge.useUmu
      onToggled: (value) => GamingBridge.useUmu = value
    }
  }

  // ===== Prefixes =====
  SettingsCard {
    visible: gaming.section === "prefixes"
    title: "Where prefixes go"
    note: "Every game gets its own Windows folder (a prefix) with its saves and settings, made at its first start."

    Text {
      Layout.fillWidth: true
      text: gaming.prefixesShown
      color: ThemeBridge.text
      font.pixelSize: 13
      wrapMode: Text.WrapAnywhere
    }
    Note { visible: GamingBridge.prefixesFolder === ""; text: "The default folder." }
    Flow {
      Layout.fillWidth: true
      spacing: 8
      RButton { small: true; icon: "folder"; text: "Change…"; onClicked: prefixesPicker.open() }
      RButton {
        small: true
        visible: GamingBridge.folderExists(gaming.prefixesShown)
        text: "Open"
        onClicked: GamingBridge.openFolder(gaming.prefixesShown)
      }
      RButton { small: true; visible: GamingBridge.prefixesFolder !== ""; text: "Back to the default"; onClicked: GamingBridge.prefixesFolder = "" }
    }
    Note { text: "Only new prefixes go to a new folder; games that have one keep it. A game can also use its own folder, chosen in its edit window." }
  }

  // The prefixes themselves, in the style of Irori's Prefixes page: one row each (name, path, size, badges) with
  // Open / Backup / Backups; a backup can be put back or deleted from the expanded list.
  SettingsCard {
    visible: gaming.section === "prefixes"
    title: "Your prefixes"
    note: "Every prefix Rancha knows. Make a backup before a big change (winetricks, a driver update) and restore it if the game stops starting. Backups are kept in the Rancha data folder, under prefix-backups."

    Text {
      visible: GamingBridge.prefixBusy
      Layout.fillWidth: true
      text: "Copying the prefix… this can take a while for a big prefix."
      color: ThemeBridge.tint
      font.pixelSize: 13
      font.weight: Font.DemiBold
    }
    Text {
      visible: gaming.prefixError !== ""
      Layout.fillWidth: true
      text: gaming.prefixError
      color: "#ff6b6b"
      font.pixelSize: 13
      wrapMode: Text.WrapAnywhere
    }
    Flow {
      Layout.fillWidth: true
      spacing: 8
      RButton { small: true; icon: "refresh"; text: "Look again"; enabled: !GamingBridge.prefixBusy; onClicked: gaming.refreshPrefixes() }
    }

    ColumnLayout {
      Layout.fillWidth: true
      spacing: 8
      Repeater {
        model: gaming.prefixRows
        delegate: Rectangle {
          id: prefixRow
          required property var modelData
          Layout.fillWidth: true
          implicitHeight: rowColumn.implicitHeight + 22
          radius: ThemeBridge.radiusSmall
          color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.04)
          border.color: gaming.backupOpenPath === modelData.path ? Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.5) : ThemeBridge.border
          ColumnLayout {
            id: rowColumn
            x: 14
            y: 11
            width: parent.width - 28
            spacing: 8
            RowLayout {
              Layout.fillWidth: true
              spacing: 8
              ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                RowLayout {
                  Layout.fillWidth: true
                  spacing: 8
                  Text {
                    Layout.fillWidth: true
                    text: prefixRow.modelData.displayName
                    color: ThemeBridge.text
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                  }
                  Badge { visible: prefixRow.modelData.isTemplate; label: "Template"; strong: true }
                  Badge { visible: !prefixRow.modelData.exists; label: "Missing" }
                  Badge { visible: prefixRow.modelData.exists; label: gaming.sizeText(prefixRow.modelData.sizeBytes) }
                  Badge { visible: prefixRow.modelData.backupCount > 0; label: prefixRow.modelData.backupCount + (prefixRow.modelData.backupCount === 1 ? " backup" : " backups"); strong: gaming.backupOpenPath === prefixRow.modelData.path }
                }
                Text {
                  Layout.fillWidth: true
                  text: prefixRow.modelData.path
                  color: ThemeBridge.textDim
                  font.pixelSize: 12
                  elide: Text.ElideMiddle
                }
              }
              RButton {
                small: true
                text: "Open"
                enabled: prefixRow.modelData.exists
                onClicked: GamingBridge.openFolder(prefixRow.modelData.path)
              }
              RButton {
                small: true
                text: "Backup"
                visible: prefixRow.modelData.hasGame && prefixRow.modelData.exists
                enabled: !GamingBridge.prefixBusy
                tip: "Copy this prefix into the backup folder (needs as much free space as the prefix)"
                onClicked: {
                  gaming.prefixError = GamingBridge.backupPrefix(prefixRow.modelData.gameId)
                  gaming.backupOpenPath = prefixRow.modelData.path
                  gaming.backupOpenGame = prefixRow.modelData.gameId
                }
              }
              RButton {
                small: true
                text: prefixRow.modelData.backupCount > 0 ? (gaming.backupOpenPath === prefixRow.modelData.path ? "Hide" : "Backups (" + prefixRow.modelData.backupCount + ")") : "Backups"
                visible: prefixRow.modelData.hasGame
                onClicked: gaming.toggleBackups(prefixRow.modelData)
              }
            }
            ColumnLayout {
              visible: gaming.backupOpenPath === prefixRow.modelData.path
              Layout.fillWidth: true
              spacing: 6
              Repeater {
                model: gaming.backupRows
                delegate: Rectangle {
                  required property var modelData
                  Layout.fillWidth: true
                  implicitHeight: 40
                  radius: ThemeBridge.radiusSmall
                  color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.07)
                  RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 6
                    spacing: 8
                    Text {
                      Layout.fillWidth: true
                      text: modelData.name + "   ·   " + new Date(Number(modelData.created) * 1000).toLocaleString() + "   ·   " + gaming.sizeText(modelData.sizeBytes)
                      color: ThemeBridge.text
                      font.pixelSize: 12
                      elide: Text.ElideRight
                    }
                    RButton {
                      small: true
                      danger: gaming.confirmRestore === modelData.path
                      text: gaming.confirmRestore === modelData.path ? "Replace the prefix for sure" : "Restore"
                      enabled: !GamingBridge.prefixBusy
                      tip: "Put this backup back as the game's prefix. The current prefix is kept aside until the copy has worked."
                      onClicked: {
                        if (gaming.confirmRestore !== modelData.path) { gaming.confirmRestore = modelData.path; return }
                        gaming.confirmRestore = ""
                        gaming.prefixError = GamingBridge.restorePrefixBackup(gaming.backupOpenGame, modelData.path)
                      }
                    }
                    RButton {
                      small: true
                      danger: true
                      icon: "trash"
                      tip: "Delete this backup"
                      enabled: !GamingBridge.prefixBusy
                      onClicked: gaming.prefixError = GamingBridge.deletePrefixBackup(modelData.path)
                    }
                  }
                }
              }
              Text {
                visible: gaming.backupRows.length === 0
                text: "No backups of this prefix yet. Press Backup to make one."
                color: ThemeBridge.textDim
                font.pixelSize: 12
              }
            }
          }
        }
      }
      Text {
        visible: gaming.prefixRows.length === 0
        Layout.fillWidth: true
        text: "No prefixes found yet. A game's prefix is made the first time the game starts; folders in the prefixes folder above are listed here too."
        color: ThemeBridge.textDim
        font.pixelSize: 13
        wrapMode: Text.WordWrap
      }
    }
  }

  SettingsCard {
    visible: gaming.section === "prefixes"
    title: "New prefix from a template"
    note: "A prefix you prepared (for example with winetricks or a DirectX package) is copied into each new game's prefix the first time it starts. Existing prefixes are not changed."

    Text {
      Layout.fillWidth: true
      text: GamingBridge.prefixTemplate !== "" ? GamingBridge.prefixTemplate : "No template chosen."
      color: GamingBridge.prefixTemplate !== "" ? ThemeBridge.text : ThemeBridge.textDim
      font.pixelSize: 13
      wrapMode: Text.WrapAnywhere
    }
    Flow {
      Layout.fillWidth: true
      spacing: 8
      RButton { small: true; icon: "folder"; text: "Change…"; onClicked: templatePicker.open() }
      RButton {
        small: true
        visible: GamingBridge.prefixTemplate !== "" && GamingBridge.folderExists(GamingBridge.prefixTemplate)
        text: "Open"
        onClicked: GamingBridge.openFolder(GamingBridge.prefixTemplate)
      }
      RButton { small: true; visible: GamingBridge.prefixTemplate !== ""; text: "Clear"; onClicked: GamingBridge.clearPrefixTemplate() }
    }
    Note { text: "In a game's edit window you can use that game's prefix as the template, or make a copy of it." }
  }

  // ===== Game options =====
  SettingsCard {
    visible: gaming.section === "options"
    title: "Options for new games"
    note: "A game takes a copy of these at its first start or when you change its options in its edit window; after that, change them there."

    WineOptionsEditor {
      id: defaultsEditor
      options: GamingBridge.defaults
      umuAllowed: GamingBridge.useUmu && gaming.umuFound
      onEdited: (next) => gaming.error = GamingBridge.setDefaults(next)
    }
  }

  // ===== System =====
  SettingsCard {
    visible: gaming.section === "system"
    title: "System"
    note: "What this PC has for games. The same lines are written at the top of each game's log; select them to copy."

    RowLayout {
      Layout.fillWidth: true
      Item { Layout.fillWidth: true }
      RButton { small: true; icon: "refresh"; text: "Read again"; onClicked: gaming.systemLines = GamingBridge.systemInfo(true) }
    }
    TextEdit {
      Layout.fillWidth: true
      readOnly: true
      selectByMouse: true
      text: gaming.systemLines.join("\n")
      color: ThemeBridge.text
      selectionColor: ThemeBridge.accent
      font.pixelSize: 12
      wrapMode: TextEdit.WrapAnywhere
    }
  }

  SettingsCard {
    visible: gaming.section === "system"
    title: "Shader cache"
    note: "DXVK saves compiled shaders here so games start faster the next time. Clearing it frees space; games rebuild it as they run."

    Text {
      Layout.fillWidth: true
      text: GamingBridge.shaderCacheInfo("").globalPath || ""
      color: ThemeBridge.textDim
      font.pixelSize: 11
      elide: Text.ElideMiddle
    }
    RowLayout {
      Layout.fillWidth: true
      spacing: 8
      Text { Layout.fillWidth: true; text: gaming.cacheSizeText(gaming.cacheInfo); color: ThemeBridge.text; font.pixelSize: 13 }
      RButton {
        small: true
        icon: "refresh"
        text: "Read again"
        onClicked: gaming.refreshCache()
      }
      RButton {
        small: true
        icon: "close"
        enabled: Number(gaming.cacheInfo.globalBytes || 0) > 0
        text: gaming.confirmCache ? "Clear for sure" : "Clear"
        onClicked: {
          if (!gaming.confirmCache) { gaming.confirmCache = true; return }
          gaming.confirmCache = false
          gaming.error = GamingBridge.clearGlobalShaderCache()
          gaming.refreshCache()
        }
      }
    }
    Note { text: "A game's own cache in its prefix can be cleared from the game's edit window." }
    Note { visible: gaming.error !== ""; text: gaming.error; color: "#ff6b6b" }
  }

  FileDialog {
    id: customPicker
    title: "Choose the \"proton\" file of a Proton build, or bin/wine of a Wine build"
    onAccepted: gaming.error = GamingBridge.addCustomBuild(LibraryModel.localPath(selectedFile))
  }
  FolderDialog {
    id: prefixesPicker
    title: "Choose the folder for new prefixes"
    onAccepted: GamingBridge.prefixesFolder = LibraryModel.localPath(selectedFolder)
  }
  FolderDialog {
    id: templatePicker
    title: "Choose a prepared Wine prefix to copy into new games"
    onAccepted: GamingBridge.prefixTemplate = LibraryModel.localPath(selectedFolder)
  }
}
