import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Rancha

// The full Settings window (Q7), replacing the temporary LookPanel. Port of the Electron app's
// SettingsPage.tsx: the same eight tabs, in the same order. Appearance keeps using ThemeBridge
// (Q2/Q3); everything else is SettingsBridge (Q7) or, for the Backup tab, LibraryModel.backup.
Popup {
  id: root
  modal: true
  focus: true
  closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
  anchors.centerIn: Overlay.overlay
  width: Math.min(760, Overlay.overlay ? Overlay.overlay.width - 40 : 760)
  height: Math.min(640, Overlay.overlay ? Overlay.overlay.height - 40 : 640)
  padding: 0

  background: Rectangle { radius: ThemeBridge.radius; color: ThemeBridge.surface; border.color: ThemeBridge.border }
  Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.45) }

  property int tab: 0
  readonly property var tabs: ["Appearance", "Size and motion", "Comic reader", "Music", "Emulators", "Online covers", "Backup", "About"]

  component Caption: Text { color: ThemeBridge.textDim; font.pixelSize: 12; Layout.topMargin: 10 }
  component SectionTitle: Text { color: ThemeBridge.text; font.family: ThemeBridge.fontBold; font.weight: Font.Bold; font.pixelSize: 16; Layout.topMargin: 4 }
  component RowItem: ColumnLayout {
    Layout.fillWidth: true
    spacing: 4
    property alias name: nameText.text
    property alias note: noteText.text
    Text { id: nameText; color: ThemeBridge.text; font.pixelSize: 13 }
    Text { id: noteText; visible: text !== ""; color: ThemeBridge.textDim; font.pixelSize: 12; wrapMode: Text.WordWrap; Layout.fillWidth: true }
  }

  contentItem: RowLayout {
    spacing: 0

    // ---- left: the tab list ----
    ColumnLayout {
      Layout.preferredWidth: 180
      Layout.fillHeight: true
      spacing: 2
      Layout.margins: 12
      Text {
        text: "Settings"
        color: ThemeBridge.text
        font.family: ThemeBridge.fontBold
        font.weight: Font.Bold
        font.pixelSize: 18
        Layout.bottomMargin: 8
      }
      Repeater {
        model: root.tabs
        delegate: Rectangle {
          required property string modelData
          required property int index
          Layout.fillWidth: true
          height: 34
          radius: ThemeBridge.radiusSmall
          color: root.tab === index ? ThemeBridge.accentColor : (tabArea.containsMouse ? ThemeBridge.surface2 : "transparent")
          Text {
            anchors.left: parent.left
            anchors.leftMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            text: modelData
            color: root.tab === index ? "white" : ThemeBridge.text
            font.pixelSize: 13
          }
          MouseArea { id: tabArea; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.tab = index }
        }
      }
      Item { Layout.fillHeight: true }
    }

    Rectangle { Layout.preferredWidth: 1; Layout.fillHeight: true; color: ThemeBridge.border }

    // ---- right: the open tab's content ----
    ScrollView {
      id: settingsScroll
      Layout.fillWidth: true
      Layout.fillHeight: true
      clip: true
      contentWidth: availableWidth

      ColumnLayout {
        id: pane
        x: 20
        width: settingsScroll.availableWidth - 40
        spacing: 14

        Item { height: 6 }

        // ===== Appearance (ThemeBridge; same fields as the old LookPanel) =====
        ColumnLayout {
          visible: root.tab === 0
          Layout.fillWidth: true
          spacing: 10
          SectionTitle { text: "Colors" }
          RowItem { name: "Theme"; note: "Dark is the default. Light is plain; Airy is a bright, frosted-glass look." }
          Flow {
            Layout.fillWidth: true
            spacing: 6
            Repeater {
              model: ["dark", "light", "airy"]
              delegate: Chip { required property string modelData; label: modelData; selected: ThemeBridge.mode === modelData; onClicked: ThemeBridge.mode = modelData }
            }
          }
          RowItem { name: "Accent color"; note: "Used for highlights, selection and glow." }
          Flow {
            Layout.fillWidth: true
            spacing: 8
            Repeater {
              model: ThemeBridge.accentPresets()
              delegate: Rectangle {
                required property var modelData
                width: 26; height: 26; radius: 13
                gradient: Gradient {
                  GradientStop { position: 0; color: modelData.from }
                  GradientStop { position: 1; color: modelData.to }
                }
                border.width: ThemeBridge.accent === modelData.main ? 2 : 0
                border.color: ThemeBridge.text
                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: ThemeBridge.accent = modelData.main }
              }
            }
          }
          SectionTitle { text: "Shape and effects" }
          RowItem { name: "Corners"; note: "How rounded covers, buttons and panels are." }
          Flow {
            Layout.fillWidth: true
            spacing: 6
            Repeater {
              model: ["sharp", "soft", "round"]
              delegate: Chip { required property string modelData; label: modelData; selected: ThemeBridge.corners === modelData; onClicked: ThemeBridge.corners = modelData }
            }
          }
          RowItem { name: "Frosted glass"; note: "The blur behind the sidebar and toolbar. Turn it off on older PCs for a more solid look." }
          Flow {
            Layout.fillWidth: true
            spacing: 6
            Repeater {
              model: ["off", "normal", "strong"]
              delegate: Chip { required property string modelData; label: modelData; selected: ThemeBridge.glass === modelData; onClicked: ThemeBridge.glass = modelData }
            }
          }
          RowItem { name: "Background glow"; note: "A soft light in your accent color behind everything." }
          Flow {
            Layout.fillWidth: true
            spacing: 6
            Chip { label: "on"; selected: ThemeBridge.ambientGlow; onClicked: ThemeBridge.ambientGlow = true }
            Chip { label: "off"; selected: !ThemeBridge.ambientGlow; onClicked: ThemeBridge.ambientGlow = false }
          }
          Button { text: "Reset appearance to defaults"; Layout.topMargin: 6; onClicked: SettingsBridge.resetAppearance() }
        }

        // ===== Size and motion =====
        ColumnLayout {
          visible: root.tab === 1
          Layout.fillWidth: true
          spacing: 10
          SectionTitle { text: "Size" }
          RowItem { name: "Interface size (" + SettingsBridge.uiScale + "%)"; note: "Makes everything bigger or smaller. Handy on large or high-resolution screens." }
          Slider {
            Layout.fillWidth: true
            from: SettingsBridge.uiScaleMin; to: SettingsBridge.uiScaleMax; stepSize: 5
            value: SettingsBridge.uiScale
            onMoved: SettingsBridge.uiScale = value
          }
          RowItem { name: "Card size (" + SettingsBridge.cardSize + "px)"; note: "Width of covers in the grid." }
          Slider {
            Layout.fillWidth: true
            from: SettingsBridge.cardSizeMin; to: SettingsBridge.cardSizeMax; stepSize: 5
            value: SettingsBridge.cardSize
            onMoved: SettingsBridge.cardSize = value
          }
          SectionTitle { text: "Animation and sound" }
          RowItem { name: "Motion"; note: "Full: hover grow, glow and fades. Subtle: gentler. Off: no animation at all." }
          Flow {
            Layout.fillWidth: true
            spacing: 6
            Repeater {
              model: ["full", "subtle", "off"]
              delegate: Chip { required property string modelData; label: modelData; selected: ThemeBridge.motion === modelData; onClicked: ThemeBridge.motion = modelData }
            }
          }
          RowItem { name: "Sounds"; note: "Soft clicks, pops and whooshes for actions and transitions. Off by default." }
          Flow {
            Layout.fillWidth: true
            spacing: 6
            Chip { label: "on"; selected: SettingsBridge.sounds; onClicked: SettingsBridge.sounds = true }
            Chip { label: "off"; selected: !SettingsBridge.sounds; onClicked: SettingsBridge.sounds = false }
          }
        }

        // ===== Comic reader =====
        ColumnLayout {
          visible: root.tab === 2
          Layout.fillWidth: true
          spacing: 10
          SectionTitle { text: "Comic reader" }
          RowItem { name: "Page layout"; note: "Also changeable inside the reader." }
          Flow {
            Layout.fillWidth: true
            spacing: 6
            Repeater {
              model: [{ v: "single", l: "Single" }, { v: "double", l: "Double" }, { v: "scroll", l: "Strip" }]
              delegate: Chip { required property var modelData; label: modelData.l; selected: SettingsBridge.readerLayout === modelData.v; onClicked: SettingsBridge.readerLayout = modelData.v }
            }
          }
          RowItem { name: "Page size" }
          Flow {
            Layout.fillWidth: true
            spacing: 6
            Repeater {
              model: [{ v: "page", l: "Fit page" }, { v: "width", l: "Fit width" }]
              delegate: Chip { required property var modelData; label: modelData.l; selected: SettingsBridge.readerFit === modelData.v; onClicked: SettingsBridge.readerFit = modelData.v }
            }
          }
          RowItem { name: "Reading direction for new comics"; note: "Each comic remembers its own direction once you have opened it. Manga reads right to left." }
          Flow {
            Layout.fillWidth: true
            spacing: 6
            Repeater {
              model: [{ v: "ltr", l: "Left to right" }, { v: "rtl", l: "Right to left" }]
              delegate: Chip { required property var modelData; label: modelData.l; selected: SettingsBridge.readerDirection === modelData.v; onClicked: SettingsBridge.readerDirection = modelData.v }
            }
          }
        }

        // ===== Music =====
        ColumnLayout {
          visible: root.tab === 3
          Layout.fillWidth: true
          spacing: 10
          SectionTitle { text: "Music" }
          RowItem { name: "Small player over other screens"; note: "Shown while a song is loaded. Also changeable from the player itself and from Big Picture." }
          Flow {
            Layout.fillWidth: true
            spacing: 6
            Repeater {
              model: [{ v: "compact", l: "Small" }, { v: "expanded", l: "Expanded" }, { v: "hidden", l: "Hidden" }]
              delegate: Chip { required property var modelData; label: modelData.l; selected: SettingsBridge.musicOverlay === modelData.v; onClicked: SettingsBridge.musicOverlay = modelData.v }
            }
          }
          RowItem { name: "Where it sits" }
          Flow {
            Layout.fillWidth: true
            spacing: 6
            Repeater {
              model: [{ v: "top-left", l: "↖" }, { v: "top-right", l: "↗" }, { v: "bottom-left", l: "↙" }, { v: "bottom-right", l: "↘" }]
              delegate: Chip { required property var modelData; label: modelData.l; selected: SettingsBridge.musicCorner === modelData.v; onClicked: SettingsBridge.musicCorner = modelData.v }
            }
          }
          RowItem { name: "Continue with the next song" }
          CheckBox { checked: SettingsBridge.musicAutoplayNext; onToggled: SettingsBridge.musicAutoplayNext = checked }
        }

        // ===== Emulators (EmulatorsPanel.tsx): pick an emulator, point to its program, done =====
        ColumnLayout {
          id: emulatorsTab
          visible: root.tab === 4
          Layout.fillWidth: true
          spacing: 10

          property string error: ""
          property string pickFor: ""    // the profile whose program is chosen, "" = a new one
          property string addPreset: ""
          property var openIds: ({})     // profiles with "Advanced" open (kept when the list is read again)

          SectionTitle { text: "Emulators" }
          Text {
            Layout.fillWidth: true
            text: "To play console games: add the emulator, choose its program, then pick it when adding a game (Add > Console game)."
            color: ThemeBridge.textDim
            font.pixelSize: 12
            wrapMode: Text.WordWrap
          }

          Repeater {
            model: SettingsBridge.emulators
            delegate: Rectangle {
              id: card
              required property var modelData
              readonly property bool advanced: emulatorsTab.openIds[modelData.id] === true
              Layout.fillWidth: true
              implicitHeight: cardColumn.implicitHeight + 20
              radius: ThemeBridge.radiusSmall
              color: ThemeBridge.surface2
              border.color: ThemeBridge.border

              ColumnLayout {
                id: cardColumn
                x: 10
                y: 10
                width: parent.width - 20
                spacing: 6
                RowLayout {
                  Layout.fillWidth: true
                  spacing: 8
                  ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Text { Layout.fillWidth: true; text: card.modelData.name; color: ThemeBridge.text; font.pixelSize: 13; font.weight: Font.DemiBold; elide: Text.ElideRight }
                    Text {
                      Layout.fillWidth: true
                      text: card.modelData.exe === "" ? "Program not chosen yet" : card.modelData.exe
                      color: card.modelData.exe === "" ? "#ffb454" : ThemeBridge.textDim
                      font.pixelSize: 12
                      elide: Text.ElideMiddle
                    }
                  }
                  Button {
                    text: card.modelData.exe === "" ? "Choose program…" : "Change…"
                    highlighted: card.modelData.exe === ""
                    onClicked: { emulatorsTab.error = ""; emulatorsTab.pickFor = card.modelData.id; programDialog.open() }
                  }
                  Button {
                    text: "✕"
                    ToolTip.visible: hovered
                    ToolTip.text: "Remove this emulator"
                    onClicked: { emulatorsTab.error = ""; SettingsBridge.removeEmulator(card.modelData.id) }
                  }
                }
                Text {
                  text: (card.advanced ? "▾ " : "▸ ") + "Advanced"
                  color: ThemeBridge.textDim
                  font.pixelSize: 12
                  MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                      const open = Object.assign({}, emulatorsTab.openIds)
                      open[card.modelData.id] = !card.advanced
                      emulatorsTab.openIds = open
                    }
                  }
                }
                ColumnLayout {
                  visible: card.advanced
                  Layout.fillWidth: true
                  spacing: 4
                  Text { text: "Name"; color: ThemeBridge.text; font.pixelSize: 12 }
                  TextField {
                    Layout.fillWidth: true
                    maximumLength: 80
                    text: card.modelData.name
                    onEditingFinished: emulatorsTab.error = SettingsBridge.changeEmulator(card.modelData.id, "name", text)
                  }
                  Text { text: "Command-line arguments"; color: ThemeBridge.text; font.pixelSize: 12 }
                  TextField {
                    Layout.fillWidth: true
                    maximumLength: 1000
                    text: card.modelData.args
                    placeholderText: '-f "{rom}"'
                    onEditingFinished: emulatorsTab.error = SettingsBridge.changeEmulator(card.modelData.id, "args", text)
                  }
                  Text { text: "Main file inside a game folder (only for games kept as folders)"; color: ThemeBridge.text; font.pixelSize: 12 }
                  TextField {
                    Layout.fillWidth: true
                    maximumLength: 200
                    text: card.modelData.entry
                    placeholderText: "for example code\\*.rpx   (empty = give the folder itself)"
                    onEditingFinished: emulatorsTab.error = SettingsBridge.changeEmulator(card.modelData.id, "entry", text)
                  }
                  Text {
                    Layout.fillWidth: true
                    text: "{rom} = the game file or folder, {entry} = the main file found inside the folder"
                          + (card.modelData.retroarch ? ", {core} = the RetroArch core (read from the \"cores\" folder next to the program)" : "") + "."
                          + (card.modelData.preset === "custom" ? "" : " These arguments are a starting point and not verified: check the emulator’s documentation if a game does not start.")
                    color: ThemeBridge.textDim
                    font.pixelSize: 11
                    wrapMode: Text.WordWrap
                  }
                }
              }
            }
          }

          Text {
            Layout.fillWidth: true
            visible: emulatorsTab.error !== ""
            text: emulatorsTab.error
            color: "#ff6b6b"
            font.pixelSize: 12
            wrapMode: Text.WordWrap
          }

          RowLayout {
            visible: SettingsBridge.emulators.length < SettingsBridge.maxEmulators
            Layout.fillWidth: true
            spacing: 8
            ComboBox {
              id: presetBox
              Layout.fillWidth: true
              textRole: "label"
              valueRole: "id"
              model: SettingsBridge.emulatorPresets.map(p => ({ id: p.id, label: p.name + " · " + p.systems }))
            }
            Button {
              text: "+ Add"
              highlighted: true
              // Asks for the program right away; when that is cancelled the emulator is added without one.
              onClicked: { emulatorsTab.error = ""; emulatorsTab.pickFor = ""; emulatorsTab.addPreset = presetBox.currentValue; programDialog.open() }
            }
          }

          FileDialog {
            id: programDialog
            title: "Choose the emulator program"
            nameFilters: LibraryModel.fileFilters("launchable", false)
            onAccepted: {
              const path = LibraryModel.localPath(selectedFile)
              emulatorsTab.error = emulatorsTab.pickFor === "" ? SettingsBridge.addEmulator(emulatorsTab.addPreset, path)
                                                              : SettingsBridge.changeEmulator(emulatorsTab.pickFor, "exe", path)
            }
            onRejected: if (emulatorsTab.pickFor === "") emulatorsTab.error = SettingsBridge.addEmulator(emulatorsTab.addPreset, "")
          }
        }

        // ===== Online covers =====
        ColumnLayout {
          visible: root.tab === 5
          Layout.fillWidth: true
          spacing: 10
          SectionTitle { text: "Online covers and wallpapers" }
          RowItem { name: "SteamGridDB API key (games)"; note: "Free: make an account at steamgriddb.com, then copy the key from your preferences." }
          TextField { Layout.fillWidth: true; echoMode: TextInput.Password; text: SettingsBridge.steamGridDbKey; placeholderText: "Paste key here"; onEditingFinished: SettingsBridge.steamGridDbKey = text }
          RowItem { name: "TMDB API key (movies and series)"; note: "Free: make an account at themoviedb.org, then Settings > API > request a key (personal use)." }
          TextField { Layout.fillWidth: true; echoMode: TextInput.Password; text: SettingsBridge.tmdbKey; placeholderText: "Paste key here"; onEditingFinished: SettingsBridge.tmdbKey = text }
          RowItem { name: "AniList and TVmaze"; note: "Anime, manga and TV series: no key needed." }
          Text {
            Layout.fillWidth: true
            text: "Keys stay on this computer. The app only goes online when you search for art in an item's edit window. Pictures come from TMDB, AniList, TVmaze and SteamGridDB. This product uses the TMDB API but is not endorsed or certified by TMDB."
            color: ThemeBridge.textDim
            font.pixelSize: 11
            wrapMode: Text.WordWrap
          }
        }

        // ===== Backup =====
        ColumnLayout {
          visible: root.tab === 6
          Layout.fillWidth: true
          spacing: 10

          property string message: ""
          property bool messageIsError: false
          property bool working: false

          SectionTitle { text: "Backup and restore" }

          RowItem { name: "Back up your library"; note: "Saves your whole library (items, covers and settings) into a new folder you choose, e.g. on a USB drive or in a cloud-synced folder. Your actual games, videos and comics are not copied, only the library that organizes them." }
          Button {
            text: "Create backup…"
            enabled: LibraryModel.backup.available && !parent.working
            onClicked: backupDestinationDialog.open()
          }
          Text { visible: !LibraryModel.backup.available; text: "The sample library is shown, so there is nothing to back up yet."; color: ThemeBridge.textDim; font.pixelSize: 12 }

          RowItem { name: "Restore from a backup"; note: "Choose a backup folder made earlier. Your current library is kept safe in the backups folder first, so a restore can always be undone." }
          Button { text: "Restore…"; onClicked: restoreSourceDialog.open() }

          RowItem {
            name: "Automatic backups"
            note: "Keeps the newest 5 backups, made when the app starts (at most one per day)."
                  + (LibraryModel.backup.lastAutoBackupText !== "" ? " Latest: " + LibraryModel.backup.lastAutoBackupText + "." : " None made yet.")
          }
          Flow {
            Layout.fillWidth: true
            spacing: 6
            Chip { label: "on"; selected: SettingsBridge.autoBackup; onClicked: SettingsBridge.autoBackup = true }
            Chip { label: "off"; selected: !SettingsBridge.autoBackup; onClicked: SettingsBridge.autoBackup = false }
          }

          RowItem { name: "Backups folder"; note: LibraryModel.backup.backupsFolder }

          Text {
            Layout.fillWidth: true
            visible: parent.message !== ""
            text: parent.message
            color: parent.messageIsError ? "#ff6b6b" : ThemeBridge.textDim
            font.pixelSize: 12
            wrapMode: Text.WordWrap
          }

          FolderDialog {
            id: backupDestinationDialog
            title: "Choose where to save the backup (a new folder is created inside it)"
            onAccepted: {
              parent.working = true
              const text = LibraryModel.backup.createBackup(selectedFolder)
              parent.message = text
              parent.messageIsError = text.indexOf("ERROR:") === 0
              parent.working = false
            }
          }
        }

        // ===== About =====
        ColumnLayout {
          visible: root.tab === 7
          Layout.fillWidth: true
          spacing: 10
          SectionTitle { text: "About" }
          RowItem { name: "Rancha"; note: "Version " + CoreInfo.version }
          SectionTitle { text: "Your data" }
          RowItem { name: "Library data folder"; note: CoreInfo.dataFolder }
          Text {
            Layout.fillWidth: true
            text: "Your library is saved here automatically after every change."
            color: ThemeBridge.textDim
            font.pixelSize: 12
            wrapMode: Text.WordWrap
          }
        }

        Item { height: 10 }
      }
    }
  }

  // Restore flow: choose a folder, validate it, confirm, then stage + tell the user to restart.
  FolderDialog {
    id: restoreSourceDialog
    title: "Choose a backup folder to restore"
    onAccepted: {
      const info = LibraryModel.backup.validateRestoreCandidate(selectedFolder)
      if (!info.ok) { restoreError.text = info.error; restoreErrorPopup.open(); return }
      restoreConfirm.info = info
      restoreConfirm.open()
    }
  }

  Popup {
    id: restoreErrorPopup
    modal: true
    anchors.centerIn: Overlay.overlay
    width: 380
    padding: 16
    background: Rectangle { radius: ThemeBridge.radius; color: ThemeBridge.surface; border.color: ThemeBridge.border }
    contentItem: ColumnLayout {
      Text { id: restoreError; Layout.fillWidth: true; color: ThemeBridge.text; wrapMode: Text.WordWrap; font.pixelSize: 13 }
      Button { text: "OK"; onClicked: restoreErrorPopup.close() }
    }
  }

  Popup {
    id: restoreConfirm
    modal: true
    focus: true
    anchors.centerIn: Overlay.overlay
    width: 440
    padding: 20
    property var info: ({})
    background: Rectangle { radius: ThemeBridge.radius; color: ThemeBridge.surface; border.color: ThemeBridge.border }
    contentItem: ColumnLayout {
      spacing: 10
      Text { text: "Restore this backup?"; color: ThemeBridge.text; font.family: ThemeBridge.fontBold; font.weight: Font.Bold; font.pixelSize: 16 }
      Text {
        Layout.fillWidth: true
        color: ThemeBridge.text
        font.pixelSize: 13
        wrapMode: Text.WordWrap
        text: (restoreConfirm.info.items !== undefined ? restoreConfirm.info.items + " items" : "")
              + (restoreConfirm.info.createdAt ? " · made " + restoreConfirm.info.createdAt : "")
      }
      Text { Layout.fillWidth: true; color: ThemeBridge.textDim; font.pixelSize: 12; wrapMode: Text.WordWrap; text: restoreConfirm.info.folder || "" }
      Text {
        Layout.fillWidth: true
        color: ThemeBridge.text
        font.pixelSize: 13
        wrapMode: Text.WordWrap
        text: "Your current library will be replaced by this backup, and the app will close. A copy of your current library is kept in the backups folder, so nothing is lost. Start Rancha again afterwards."
      }
      RowLayout {
        Layout.fillWidth: true
        Item { Layout.fillWidth: true }
        Button { text: "Cancel"; onClicked: restoreConfirm.close() }
        Button {
          text: "Restore and close"
          palette.button: "#c0392b"
          palette.buttonText: "white"
          onClicked: {
            if (LibraryModel.backup.stageRestore(restoreConfirm.info.folder)) {
              restoreConfirm.close()
              Qt.quit()  // the user restarts the app by hand; the swap finishes at the next start
            }
          }
        }
      }
    }
  }
}
