import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Rancha

// The Settings screen (Q7, port of the Electron app's SettingsPage.tsx). It covers the whole window, so every tab has
// room: a slim title bar (drag it to move the window, Back or Esc to return), the tabs on the left, the open tab's
// cards on the right. Appearance uses ThemeBridge; everything else SettingsBridge, the Backup tab LibraryModel.backup
// and the Linux gaming tab (Linux only) GamingBridge.
Popup {
  onAboutToShow: {
    SoundBridge.play("open")
    if (root.tab === "store" && StoreBridge.status === "idle") StoreBridge.refresh()
  }
  onAboutToHide: SoundBridge.play("close")
  id: root
  parent: Overlay.overlay
  x: 0
  y: 0
  width: parent ? parent.width : 0
  height: parent ? parent.height : 0
  modal: true
  focus: true
  closePolicy: Popup.CloseOnEscape
  padding: 0

  enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: ThemeBridge.medMs; easing.type: Easing.OutCubic } }
  exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: ThemeBridge.fastMs } }

  background: Rectangle {
    color: ThemeBridge.bg
    clip: true
    AmbientBackground { anchors.fill: parent }
  }
  Overlay.modal: Item {}

  property string tab: "appearance"
  property bool miniPlayerOn: false  // Main: the mini player stays in the title bar while Settings is open
  property string undoToken: ""
  property string trashToken: ""
  property string trashPendingName: ""
  function makeFileToken(prefix) { return prefix + "-" + Date.now() + "-" + Math.floor(Math.random() * 1000000) }
  Connections {
    target: LibraryModel
    function onFileOperationFinished(token, operation, ok, error, result) {
      if (token === root.undoToken) {
        root.undoToken = ""
        if (!ok) LibraryModel.showStatus(error)
      }
      if (token === root.trashToken) {
        root.trashToken = ""
        if (!ok) {
          trashTab.message = error
          LibraryModel.showStatus(error)
        } else if (operation === "restore") {
          trashTab.message = root.trashPendingName !== "" ? "Restored “" + root.trashPendingName + "”." : "Restored from Trash."
        }
        root.trashPendingName = ""
      }
    }
  }
  function pickTab(id: string) {
    if (root.tab !== id) SoundBridge.play("tap")
    root.tab = id
    settingsScroll.contentItem.contentY = 0
    if (id === "store" && StoreBridge.status === "idle") StoreBridge.refresh()
  }

  // ---- Settings > Manage sidebar
  readonly property var sidebarBuiltInIcons: ({
    "games": "gamepad", "reading": "book", "video": "film", "apps": "apps", "music": "note"
  })
  property string sidebarDeleteId: ""
  property string sidebarDeleteName: ""
  property string sidebarCreateError: ""
  property string sidebarDeleteError: ""
  function setSidebarSectionHidden(id: string, hidden: bool) {
    // If the section being hidden is open behind Settings, leave it for Home rather than an unreachable page.
    if (hidden && LibraryModel.viewType === "folder" && LibraryModel.breadcrumb.length > 0
        && String(LibraryModel.breadcrumb[0].id) === String(id))
      LibraryModel.open("")
    SettingsBridge.setSectionHidden(String(id), hidden)
  }
  function createSidebarSection(field) {
    const problem = LibraryModel.createSection(field.text)
    if (problem !== "") { root.sidebarCreateError = problem; return }
    root.sidebarCreateError = ""
    field.text = ""
  }
  function askDeleteSidebarSection(id: string, name: string) {
    root.sidebarDeleteId = id
    root.sidebarDeleteName = name
    root.sidebarDeleteError = ""
  }
  function confirmDeleteSidebarSection() {
    const problem = LibraryModel.deleteSection(root.sidebarDeleteId)
    if (problem !== "") { root.sidebarDeleteError = problem; return }
    root.sidebarDeleteId = ""
    root.sidebarDeleteName = ""
    root.sidebarDeleteError = ""
  }
  function updateBytes(bytes) {
    if (!bytes || bytes <= 0) return "0 MB"
    if (bytes >= 1024 * 1024 * 1024) return (bytes / (1024 * 1024 * 1024)).toFixed(2) + " GB"
    if (bytes >= 1024 * 1024) return (bytes / (1024 * 1024)).toFixed(1) + " MB"
    if (bytes >= 1024) return Math.round(bytes / 1024) + " KB"
    return bytes + " B"
  }
  function updateEta() {
    if (UpdateBridge.etaSeconds < 0) return ""
    if (UpdateBridge.etaSeconds === 0) return "Almost done"
    const s = UpdateBridge.etaSeconds
    if (s >= 3600) return Math.ceil(s / 3600) + " h left"
    if (s >= 60) return Math.ceil(s / 60) + " min left"
    return s + " s left"
  }
  readonly property bool updateHasPartial: UpdateBridge.receivedBytes > 0
                                           && UpdateBridge.totalBytes > UpdateBridge.receivedBytes
  readonly property var tabs: [
    { id: "appearance", label: "Appearance", icon: "palette", note: "Colors, shapes and effects." },
    { id: "sidebar", label: "Manage sidebar", icon: "list", note: "Show or hide built-in tabs, create collections and change the tab order." },
    { id: "store", label: "Themes & Sounds", icon: "store", note: "Theme and sound packs from the Rancha Store." },
    { id: "gameStores", label: "Game stores", icon: "gamepad", note: "Steam and Epic Games accounts and their games." },
    { id: "size", label: "Size and motion", icon: "sliders", note: "How big things are, and how they move and sound." },
    { id: "reader", label: "Comic reader", icon: "book", note: "How comics, manga and PDFs open." },
    { id: "music", label: "Music", icon: "note", note: "Playback, lyrics, folders and the small player." },
    { id: "video", label: "Video player", icon: "film", note: "Player choice, subtitles, HDR, audio and shortcuts." },
    { id: "emulators", label: "Emulators", icon: "gamepad", note: "The programs that run your console games." },
    { id: "games", label: "Games", icon: "play", note: "How games and apps are started." },
    { id: "controller", label: "Controller", icon: "gamepad", note: "Button glyphs, remaps and a live tester for gamepads." },
    { id: "tray", label: "Tray & startup", icon: "tray", note: "Tray icon, closing to the tray and starting with the system." }
  ].concat(GamingBridge.available ? [{ id: "gaming", label: "Linux gaming", icon: "wine", note: "Wine and Proton for Windows games." }] : [])
   .concat([
    { id: "covers", label: "Online covers", icon: "image", note: "Keys for finding covers and wallpapers online." },
    { id: "folders", label: "Watched folders", icon: "folder", note: "Folder sync status, ignore rules and recent file activity." },
    { id: "trash", label: "Trash", icon: "trash", note: "DELETE-ed items are kept here for 30 days." },
    { id: "backup", label: "Backup", icon: "save", note: "Keep a copy of your library somewhere safe." },
    { id: "downloads", label: "Downloads", icon: "folder", note: "Unfinished downloads that can go on later." },
    { id: "about", label: "About", icon: "info", note: "The version and where your data lives." }
  ])
  readonly property var current: tabs.find(t => t.id === tab) || tabs[0]
  readonly property var videoShortcuts: [
    { keys: "Space / K", what: "Play or pause" },
    { keys: "← / →", what: "Seek 10 seconds back or forward" },
    { keys: "Shift + ← / →", what: "Seek 30 seconds back or forward" },
    { keys: "↑ / ↓", what: "Volume up or down" },
    { keys: "M", what: "Mute or unmute" },
    { keys: "F / F11 / Alt + Enter", what: "Full screen on or off" },
    { keys: "N / Page Down", what: "Next video in the playlist" },
    { keys: "P / Page Up", what: "Previous video in the playlist" },
    { keys: "S", what: "Save a screenshot to Pictures/Rancha" },
    { keys: "C", what: "Subtitles on or off" },
    { keys: "V", what: "Switch to the next subtitle track" },
    { keys: "[  /  ]", what: "Set loop point A / B" },
    { keys: "\\ / Backspace", what: "Clear the A-B loop" },
    { keys: ", / .", what: "Step one frame back or forward (pauses)" },
    { keys: "Ctrl + O", what: "Open video files" },
    { keys: "0 – 9", what: "Jump to 0% – 90% of the video" },
    { keys: "? / F1", what: "Show or hide the keyboard shortcuts" },
    { keys: "Esc", what: "Close shortcuts, the panel, full screen, the mini player, or the player" }
  ]

  // ---- small building blocks
  component Divider: Rectangle {
    Layout.fillWidth: true
    Layout.preferredHeight: 1
    color: ThemeBridge.border
    opacity: 0.55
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
  // A name with an optional note, then a row of choices (each {v, l}); reports the picked value.
  component Choices: ColumnLayout {
    id: choices
    property string name
    property string note: ""
    property var options: []
    property var value
    signal picked(var value)
    Layout.fillWidth: true
    spacing: 8
    Divider {}
    OptionLabel { text: choices.name; note: choices.note }
    Flow {
      Layout.fillWidth: true
      spacing: 8
      Repeater {
        model: choices.options
        delegate: Chip {
          required property var modelData
          label: modelData.l
          selected: choices.value === modelData.v
          onClicked: choices.picked(modelData.v)
        }
      }
    }
  }
  component SliderRow: ColumnLayout {
    id: sliderRow
    property string name
    property string note: ""
    property string shown: ""
    property real from: 0
    property real to: 100
    property real step: 1
    property real value: 0
    signal moved(real value)
    Layout.fillWidth: true
    spacing: 8
    Divider {}
    RowLayout {
      Layout.fillWidth: true
      spacing: 12
      OptionLabel { Layout.fillWidth: true; text: sliderRow.name; note: sliderRow.note }
      Text { text: sliderRow.shown; color: ThemeBridge.tint; font.pixelSize: 13; font.weight: Font.DemiBold }
    }
    RSlider {
      Layout.fillWidth: true
      Layout.topMargin: 2
      from: sliderRow.from
      to: sliderRow.to
      stepSize: sliderRow.step
      value: sliderRow.value
      onMoved: sliderRow.moved(value)
    }
  }
  component PathText: Text { Layout.fillWidth: true; color: ThemeBridge.text; font.pixelSize: 13; wrapMode: Text.WrapAnywhere }

  contentItem: Item {
    ColumnLayout {
      anchors.fill: parent
      spacing: 0

      // ---- the title bar: drag to move, Back, the window buttons
      Item {
        Layout.fillWidth: true
        Layout.preferredHeight: 56
        DragArea { anchors.fill: parent }
        RowLayout {
          anchors.fill: parent
          anchors.leftMargin: 16
          anchors.rightMargin: 8
          spacing: 14
          RButton { icon: "chevL"; text: "Back"; tip: "Back to the library (Esc)"; onClicked: root.close() }
          Text {
            text: "Settings"
            color: ThemeBridge.text
            font.family: ThemeBridge.fontBold
            font.weight: Font.Bold
            font.pixelSize: 20
          }
          Item { Layout.fillWidth: true }
          MiniPlayer { open: root.miniPlayerOn; Layout.alignment: Qt.AlignVCenter }
          WindowControls {}
        }
      }
      Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: ThemeBridge.border }

      RowLayout {
        Layout.fillWidth: true
        Layout.fillHeight: true
        spacing: 0

        // ---- left: the tabs
        Rectangle {
          Layout.preferredWidth: 248
          Layout.fillHeight: true
          color: ThemeBridge.sidebarColor
          Behavior on color { ColorAnimation { duration: ThemeBridge.medMs } }
          RScrollView {
            anchors.fill: parent
            anchors.margins: 12
            clip: true
            rightPadding: 3
            contentWidth: availableWidth
            contentHeight: tabList.implicitHeight
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            ColumnLayout {
              id: tabList
              width: parent.width
              spacing: 3
              Repeater {
                model: root.tabs
                delegate: Rectangle {
                id: tabRow
                required property var modelData
                readonly property bool selected: root.tab === modelData.id
                Layout.fillWidth: true
                Layout.preferredHeight: 40
                radius: ThemeBridge.radiusSmall
                color: selected ? Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.2)
                       : tabArea.containsMouse ? Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.07) : "transparent"
                Behavior on color { ColorAnimation { duration: ThemeBridge.fastMs } }
                Rectangle {
                  visible: tabRow.selected
                  x: 0
                  width: 3
                  height: parent.height - 16
                  anchors.verticalCenter: parent.verticalCenter
                  radius: 2
                  color: ThemeBridge.tint
                }
                Row {
                  anchors.left: parent.left
                  anchors.leftMargin: 14
                  anchors.verticalCenter: parent.verticalCenter
                  spacing: 11
                  Icon {
                    anchors.verticalCenter: parent.verticalCenter
                    name: tabRow.modelData.icon
                    size: 17
                    color: tabRow.selected ? ThemeBridge.tint : ThemeBridge.textDim
                  }
                  Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: tabRow.modelData.label
                    color: ThemeBridge.text
                    font.pixelSize: 13
                    font.weight: tabRow.selected ? Font.DemiBold : Font.Normal
                  }
                }
                MouseArea {
                  id: tabArea
                  anchors.fill: parent
                  hoverEnabled: true
                  cursorShape: Qt.PointingHandCursor
                  onClicked: root.pickTab(tabRow.modelData.id)
                }
                }
              }
            }
          }
          Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: ThemeBridge.border }
        }

        // ---- right: the open tab
        RScrollView {
          id: settingsScroll
          Layout.fillWidth: true
          Layout.fillHeight: true
          clip: true
          contentWidth: availableWidth
          ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
  
          ColumnLayout {
            id: pane
            readonly property real sidePad: settingsScroll.availableWidth >= 1100 ? 48 : 24
            readonly property real wanted: Math.min(1340, Math.max(320, settingsScroll.availableWidth - sidePad * 2))
            x: Math.round((settingsScroll.availableWidth - wanted) / 2)
            width: wanted
            spacing: 20

            Item { Layout.preferredHeight: 20 }
            ColumnLayout {
              Layout.fillWidth: true
              Layout.bottomMargin: 6
              spacing: 7
              Text {
                text: root.current.label
                color: ThemeBridge.text
                font.family: ThemeBridge.fontBold
                font.weight: Font.Bold
                font.pixelSize: 26
              }
              Note { text: root.current.note; font.pixelSize: 13 }
            }

            // ===== Appearance =====
            ColumnLayout {
              visible: root.tab === "appearance"
              Layout.fillWidth: true
              spacing: 20
              SettingsCard {
                title: "Colors"
                Divider {}
                OptionLabel {
                  text: "Theme pack"
                  note: "Each pack brings one or more looks. The Rancha pack comes with the app; download more packs from the Store. The Rancha pack lets you change its accent color, corners and effects. Other packs use their own look."
                }
                ToggleRow {
                  name: "System default"
                  note: "Pick the active theme pack's dark or light look from whether your system is in dark or light mode."
                  checked: ThemeBridge.followSystem
                  onToggled: (value) => ThemeBridge.followSystem = value
                }
                ColumnLayout {
                  Layout.fillWidth: true
                  spacing: 6
                  Repeater {
                    model: ThemeBridge.packs
                    delegate: Rectangle {
                      id: themePackRow
                      required property var modelData
                      readonly property bool broken: modelData.error !== ""
                      readonly property bool chosen: !broken && ThemeBridge.activePack === modelData.id
                      readonly property var variants: modelData.variants || []
                      readonly property var shownVariant: {
                        if (chosen) {
                          const current = variants.find(v => v.id === ThemeBridge.activeVariant)
                          if (current) return current
                        }
                        return variants.length ? variants[0] : ({})
                      }
                      readonly property string thumb: shownVariant && shownVariant.preview ? shownVariant.preview : ""
                      Layout.fillWidth: true
                      implicitHeight: packBody.implicitHeight + 16
                      radius: ThemeBridge.radius
                      color: chosen ? Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.12)
                                    : "transparent"
                      border.color: chosen ? ThemeBridge.tint : ThemeBridge.border
                      opacity: broken ? 0.6 : 1

                      MouseArea {
                        anchors.fill: parent
                        enabled: !themePackRow.broken
                        cursorShape: themePackRow.broken ? Qt.ArrowCursor : Qt.PointingHandCursor
                        onClicked: {
                          ThemeBridge.pack = themePackRow.modelData.id
                          SoundBridge.play("tap")
                        }
                      }
                      RowLayout {
                        id: packBody
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: 8
                        spacing: 10
                        Rectangle {
                          Layout.preferredWidth: 78
                          Layout.preferredHeight: 50
                          Layout.alignment: Qt.AlignTop
                          radius: ThemeBridge.radiusSmall
                          color: ThemeBridge.surface2
                          clip: true
                          Image {
                            anchors.fill: parent
                            visible: themePackRow.thumb !== ""
                            source: themePackRow.thumb
                            fillMode: Image.PreserveAspectCrop
                            asynchronous: true
                            cache: true
                            sourceSize: Qt.size(156, 100)
                          }
                          Icon {
                            anchors.centerIn: parent
                            visible: themePackRow.thumb === "" || !themePackRow.variants.length
                            name: "palette"
                            size: 20
                            color: ThemeBridge.textDim
                          }
                        }
                        ColumnLayout {
                          Layout.fillWidth: true
                          spacing: 2
                          RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Text {
                              Layout.fillWidth: true
                              text: themePackRow.modelData.name
                                  + (themePackRow.modelData.author !== "" ? "  ·  " + themePackRow.modelData.author : "")
                              color: ThemeBridge.text
                              font.pixelSize: 13
                              font.bold: themePackRow.chosen
                              elide: Text.ElideRight
                            }
                            RButton {
                              visible: themePackRow.chosen
                              small: true
                              icon: "check"
                              text: "In use"
                              enabled: false
                            }
                          }
                          Text {
                            Layout.fillWidth: true
                            text: themePackRow.broken ? themePackRow.modelData.error
                                : (themePackRow.modelData.description !== "" ? themePackRow.modelData.description + "  " : "")
                                  + (themePackRow.modelData.builtIn ? "Comes with Rancha."
                                     : (themePackRow.variants.length === 1 ? "1 look." : themePackRow.variants.length + " looks."))
                            color: themePackRow.broken ? (ThemeBridge.isDark ? "#ff8080" : "#c0392b") : ThemeBridge.textDim
                            font.pixelSize: 12
                            wrapMode: Text.WordWrap
                          }
                          Flow {
                            visible: themePackRow.chosen && themePackRow.variants.length > 1
                            Layout.fillWidth: true
                            Layout.topMargin: 4
                            spacing: 6
                            Repeater {
                              model: themePackRow.variants
                              delegate: Chip {
                                required property var modelData
                                label: modelData.name
                                selected: ThemeBridge.activePack === themePackRow.modelData.id && ThemeBridge.activeVariant === modelData.id
                                onClicked: ThemeBridge.usePack(themePackRow.modelData.id, modelData.id)
                              }
                            }
                          }
                        }
                      }
                    }
                  }
                }
                RowLayout {
                  Layout.topMargin: 4
                  spacing: 8
                  RButton {
                    icon: "store"
                    text: "Browse Themes & Sounds"
                    tip: "Download more theme packs"
                    onClicked: root.pickTab("store")
                  }
                }
                Divider {}
                OptionLabel { text: "Accent color"; note: "Used for highlights, selection and glow. Picking a color turns Icon color back to Accent."; enabled: (ThemeBridge.activePack === "" || ThemeBridge.activePack === "rancha"); opacity: enabled ? 1 : 0.4 }
                Flow {
                  enabled: (ThemeBridge.activePack === "" || ThemeBridge.activePack === "rancha")
                  opacity: enabled ? 1 : 0.4
                  Layout.fillWidth: true
                  spacing: 10
                  Repeater {
                    model: ThemeBridge.accentPresets()
                    delegate: Rectangle {
                      id: swatch
                      required property var modelData
                      readonly property bool chosen: ThemeBridge.iconTone === "accent" && ThemeBridge.accent === modelData.main
                      width: 30
                      height: 30
                      radius: 4
                      gradient: Gradient {
                        GradientStop { position: 0; color: swatch.modelData.from }
                        GradientStop { position: 1; color: ThemeBridge.colorStyle === "flat" ? swatch.modelData.from : swatch.modelData.to }
                      }
                      border.width: chosen ? 3 : 0
                      border.color: ThemeBridge.text
                      scale: swatchArea.containsMouse ? 1.1 : 1
                      Behavior on scale { NumberAnimation { duration: ThemeBridge.fastMs } }
                      Icon { anchors.centerIn: parent; visible: swatch.chosen; name: "check"; size: 14; lineWidth: 2.4; color: "white" }
                      MouseArea { id: swatchArea; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: { ThemeBridge.iconTone = "accent"; ThemeBridge.accent = swatch.modelData.main } }
                    }
                  }
                }
                Divider {}
                OptionLabel { text: "Custom colors"; note: "Pick any color you like; right-click one to remove it."; enabled: (ThemeBridge.activePack === "" || ThemeBridge.activePack === "rancha"); opacity: enabled ? 1 : 0.4 }
                Flow {
                  enabled: (ThemeBridge.activePack === "" || ThemeBridge.activePack === "rancha")
                  opacity: enabled ? 1 : 0.4
                  Layout.fillWidth: true
                  spacing: 10
                  Repeater {
                    model: ThemeBridge.customAccents
                    delegate: Rectangle {
                      id: customSwatch
                      required property string modelData
                      readonly property bool chosen: ThemeBridge.iconTone === "accent" && ThemeBridge.accent === modelData
                      width: 30
                      height: 30
                      radius: 4
                      color: modelData
                      border.width: chosen ? 3 : 0
                      border.color: ThemeBridge.text
                      scale: customSwatchArea.containsMouse ? 1.1 : 1
                      Behavior on scale { NumberAnimation { duration: ThemeBridge.fastMs } }
                      Icon { anchors.centerIn: parent; visible: customSwatch.chosen; name: "check"; size: 14; lineWidth: 2.4; color: "white" }
                      MouseArea {
                        id: customSwatchArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        onClicked: (mouse) => {
                          if (mouse.button === Qt.RightButton) ThemeBridge.removeCustomAccent(customSwatch.modelData)
                          else { ThemeBridge.iconTone = "accent"; ThemeBridge.accent = customSwatch.modelData }
                        }
                      }
                      Rectangle {
                        visible: customSwatchArea.containsMouse
                        anchors { right: parent.right; top: parent.top; rightMargin: -4; topMargin: -4 }
                        width: 16; height: 16; radius: 8
                        color: ThemeBridge.surface
                        border.width: 1; border.color: ThemeBridge.border
                        Icon { anchors.centerIn: parent; name: "close"; size: 9; color: ThemeBridge.textDim }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: ThemeBridge.removeCustomAccent(customSwatch.modelData) }
                      }
                    }
                  }
                  Rectangle {
                    id: addCustomSwatch
                    width: 30
                    height: 30
                    radius: 4
                    color: "transparent"
                    border.width: 1.5
                    border.color: ThemeBridge.border
                    scale: addCustomSwatchArea.containsMouse ? 1.1 : 1
                    Behavior on scale { NumberAnimation { duration: ThemeBridge.fastMs } }
                    Icon { anchors.centerIn: parent; name: "plus"; size: 14; color: ThemeBridge.textDim }
                    MouseArea {
                      id: addCustomSwatchArea
                      anchors.fill: parent
                      hoverEnabled: true
                      cursorShape: Qt.PointingHandCursor
                      onClicked: customColorDialog.open()
                    }
                  }
                }
                ColorDialog {
                  id: customColorDialog
                  title: "Choose a custom accent color"
                  selectedColor: ThemeBridge.accentColor
                  onAccepted: { ThemeBridge.iconTone = "accent"; ThemeBridge.addCustomAccent(selectedColor.toString()) }
                }
                Choices {
                  Layout.topMargin: 6
                  name: "Color style"
                  enabled: (ThemeBridge.activePack === "" || ThemeBridge.activePack === "rancha")
                  opacity: enabled ? 1 : 0.4
                  note: "Render the accent — and the icon tone it drives everywhere — as a two-tone gradient or one flat color."
                  options: [{ v: "gradient", l: "Gradient" }, { v: "flat", l: "Flat" }]
                  value: ThemeBridge.colorStyle
                  onPicked: (value) => ThemeBridge.colorStyle = value
                }
                Choices {
                  Layout.topMargin: 6
                  name: "Icon color"
                  enabled: (ThemeBridge.activePack === "" || ThemeBridge.activePack === "rancha")
                  opacity: enabled ? 1 : 0.4
                  note: "Applies everywhere an accent is used — highlights, selection borders, buttons, links and icons. White or black makes them all white or black; Colorful gives each section and sidebar entry its own color."
                  options: [{ v: "accent", l: "Accent" }, { v: "white", l: "White" }, { v: "black", l: "Black" }, { v: "colorful", l: "Colorful" }]
                  value: ThemeBridge.iconTone
                  onPicked: (value) => ThemeBridge.iconTone = value
                }
              }
              SettingsCard {
                title: "Shape and effects"
                enabled: (ThemeBridge.activePack === "" || ThemeBridge.activePack === "rancha")
                opacity: enabled ? 1 : 0.4
                Choices {
                  name: "Corners"
                  note: "How rounded covers, buttons and panels are."
                  options: [{ v: "sharp", l: "Sharp" }, { v: "soft", l: "Soft" }, { v: "round", l: "Round" }]
                  value: ThemeBridge.corners
                  onPicked: (value) => ThemeBridge.corners = value
                }
                Choices {
                  Layout.topMargin: 6
                  name: "Frosted glass"
                  note: "The blur behind the sidebar and toolbar. Turn it off on older PCs for a more solid look."
                  options: [{ v: "off", l: "Off" }, { v: "normal", l: "Normal" }, { v: "strong", l: "Strong" }]
                  value: ThemeBridge.glass
                  onPicked: (value) => ThemeBridge.glass = value
                }
                ToggleRow {
                  Layout.topMargin: 4
                  name: "Background glow"
                  note: "A soft light in your accent color behind everything."
                  checked: ThemeBridge.ambientGlow
                  onToggled: (value) => ThemeBridge.ambientGlow = value
                }
              }
              RButton { icon: "refresh"; text: "Reset appearance to defaults"; onClicked: { SettingsBridge.resetAppearance(); ThemeBridge.reload() } }
            }

            // ===== Manage sidebar =====
            ColumnLayout {
              id: manageSidebarTab
              visible: root.tab === "sidebar"
              Layout.fillWidth: true
              spacing: 20
              SettingsCard {
                title: "Sidebar tabs"
                note: "Hide a built-in section to take its tab off the sidebar; its items stay in the library, and the eye button here shows it again at any time. Use the arrow buttons to change the order of the tabs. All items, Favorites, Recent, Video player, Big Picture and Settings are fixed and cannot be hidden or moved."
                ColumnLayout {
                  Layout.fillWidth: true
                  spacing: 8
                  Repeater {
                    model: LibraryModel.sections
                    delegate: Rectangle {
                      id: sidebarSectionRow
                      required property var modelData
                      required property int index
                      readonly property string sectionKey: String(modelData.id)
                      readonly property bool builtIn: root.sidebarBuiltInIcons[sectionKey] !== undefined
                      readonly property bool hidden: builtIn && (SettingsBridge.sidebarHiddenSections || []).indexOf(sectionKey) >= 0
                      readonly property int total: (LibraryModel.sections || []).length
                      Layout.fillWidth: true
                      implicitHeight: 58
                      radius: ThemeBridge.radiusSmall
                      color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, hidden ? 0.025 : 0.045)
                      border.width: 1
                      border.color: ThemeBridge.border
                      opacity: hidden ? 0.72 : 1
                      RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 10
                        spacing: 8
                        Icon {
                          name: sidebarSectionRow.builtIn ? root.sidebarBuiltInIcons[sidebarSectionRow.sectionKey] : "folder"
                          size: 18
                          color: sidebarSectionRow.hidden ? ThemeBridge.textDim : ThemeBridge.tint
                        }
                        ColumnLayout {
                          Layout.fillWidth: true
                          spacing: 1
                          Text {
                            Layout.fillWidth: true
                            text: sidebarSectionRow.modelData.name
                            color: ThemeBridge.text
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                          }
                          Text {
                            Layout.fillWidth: true
                            text: sidebarSectionRow.builtIn
                                  ? (sidebarSectionRow.hidden ? "Built-in section · hidden" : "Built-in section")
                                  : "Collection"
                            color: ThemeBridge.textDim
                            font.pixelSize: 11
                            elide: Text.ElideRight
                          }
                        }
                        RButton {
                          small: true
                          icon: "chevUp"
                          tip: "Move up"
                          enabled: sidebarSectionRow.index > 0
                          onClicked: LibraryModel.moveSection(sidebarSectionRow.sectionKey, -1)
                        }
                        RButton {
                          small: true
                          icon: "chevDown"
                          tip: "Move down"
                          enabled: sidebarSectionRow.index < sidebarSectionRow.total - 1
                          onClicked: LibraryModel.moveSection(sidebarSectionRow.sectionKey, 1)
                        }
                        RButton {
                          visible: sidebarSectionRow.builtIn
                          small: true
                          icon: sidebarSectionRow.hidden ? "eye" : "eyeOff"
                          text: sidebarSectionRow.hidden ? "Show" : "Hide"
                          tip: sidebarSectionRow.hidden ? "Show in the sidebar" : "Hide from the sidebar"
                          onClicked: root.setSidebarSectionHidden(sidebarSectionRow.sectionKey, !sidebarSectionRow.hidden)
                        }
                        RButton {
                          visible: !sidebarSectionRow.builtIn
                          small: true
                          danger: true
                          icon: "trash"
                          text: "Delete"
                          tip: "Delete this collection"
                          onClicked: root.askDeleteSidebarSection(sidebarSectionRow.sectionKey, String(sidebarSectionRow.modelData.name))
                        }
                      }
                    }
                  }
                }
                RowLayout {
                  visible: root.sidebarDeleteId !== ""
                  Layout.fillWidth: true
                  spacing: 8
                  Icon { name: "trash"; size: 16; color: "#ff7b7b" }
                  Text {
                    Layout.fillWidth: true
                    text: "Delete “" + root.sidebarDeleteName + "”? The collection and everything inside it will be removed from the library. This cannot be undone."
                    color: "#ff7b7b"
                    font.pixelSize: 13
                    wrapMode: Text.WordWrap
                  }
                  RButton { text: "Cancel"; onClicked: { root.sidebarDeleteId = ""; root.sidebarDeleteError = "" } }
                  RButton {
                    danger: true
                    icon: "trash"
                    text: "Delete"
                    onClicked: root.confirmDeleteSidebarSection()
                  }
                }
                Text {
                  visible: root.sidebarDeleteError !== ""
                  Layout.fillWidth: true
                  text: root.sidebarDeleteError
                  color: "#ff7b7b"
                  font.pixelSize: 12
                  wrapMode: Text.WordWrap
                }
              }
              SettingsCard {
                title: "New tab"
                note: "Create a new collection tab in the sidebar. You can rename it or delete it later from its right-click menu in the sidebar, or delete it above."
                RowLayout {
                  Layout.fillWidth: true
                  spacing: 8
                  RTextField {
                    id: newSidebarSectionField
                    Layout.fillWidth: true
                    placeholderText: "Collection name"
                    invalid: root.sidebarCreateError !== ""
                    onAccepted: root.createSidebarSection(newSidebarSectionField)
                  }
                  RButton {
                    primary: true
                    icon: "plus"
                    text: "Create"
                    onClicked: root.createSidebarSection(newSidebarSectionField)
                  }
                }
                Text {
                  visible: root.sidebarCreateError !== ""
                  Layout.fillWidth: true
                  text: root.sidebarCreateError
                  color: "#ff7b7b"
                  font.pixelSize: 12
                  wrapMode: Text.WordWrap
                }
              }
            }

            // ===== Size and motion =====
            ColumnLayout {
              visible: root.tab === "size"
              Layout.fillWidth: true
              spacing: 20
              SettingsCard {
                title: "Size"
                SliderRow {
                  name: "Interface size"
                  shown: SettingsBridge.uiScale + "%"
                  note: "Makes everything bigger or smaller, lyrics included. Handy on large or high-resolution screens. Applies the next time Rancha starts."
                  from: SettingsBridge.uiScaleMin
                  to: SettingsBridge.uiScaleMax
                  step: 5
                  value: SettingsBridge.uiScale
                  onMoved: (value) => SettingsBridge.uiScale = value
                }
                RButton {  // the size is read at start, so offer to restart right away
                  visible: SettingsBridge.uiScaleAtStart >= 0 && SettingsBridge.uiScale !== SettingsBridge.uiScaleAtStart
                  text: "Restart now to apply"
                  small: true
                  primary: true
                  onClicked: SettingsBridge.restartApp()
                }
                SliderRow {
                  Layout.topMargin: 6
                  name: "Card size"
                  shown: SettingsBridge.cardSize + " px"
                  note: "Default width of covers. The layout button in the top bar saves a size for each tab separately."
                  from: SettingsBridge.cardSizeMin
                  to: SettingsBridge.cardSizeMax
                  step: 5
                  value: SettingsBridge.cardSize
                  onMoved: (value) => SettingsBridge.cardSize = value
                }
              }
              SettingsCard {
                title: "Animation and sound"
                Choices {
                  name: "Motion"
                  note: "Full: hover grow, glow and fades. Subtle: gentler. Off: no animation at all."
                  options: [{ v: "full", l: "Full" }, { v: "subtle", l: "Subtle" }, { v: "off", l: "Off" }]
                  value: ThemeBridge.motion
                  onPicked: (value) => ThemeBridge.motion = value
                }
                ToggleRow {
                  Layout.topMargin: 4
                  name: "Sounds"
                  note: SoundBridge.available
                        ? "Short, quiet sounds for clicks, menus, downloads and Big Picture. Off by default."
                        : "This build of Rancha has no sound support (it was built without Qt Multimedia)."
                  enabled: SoundBridge.available
                  checked: SettingsBridge.sounds
                  onToggled: (value) => SettingsBridge.sounds = value
                }
              }
              SettingsCard {
                id: soundPacks
                title: "Sound pack"
                note: "Which sounds Rancha plays. A pack can leave some sounds out; those come from Soft Marimba."
                visible: SoundBridge.available
                opacity: SettingsBridge.sounds ? 1 : 0.6

                Repeater {
                  model: SoundBridge.packs
                  delegate: Rectangle {
                    id: packRow
                    required property var modelData
                    readonly property bool broken: modelData.error !== ""
                    readonly property bool chosen: !broken && SoundBridge.activePack === modelData.id
                    Layout.fillWidth: true
                    implicitHeight: packText.implicitHeight + 18
                    radius: ThemeBridge.radius
                    color: chosen ? Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.12)
                                  : "transparent"
                    border.color: chosen ? ThemeBridge.tint : ThemeBridge.border
                    opacity: broken ? 0.6 : 1

                    MouseArea {
                      anchors.fill: parent
                      enabled: !packRow.broken
                      cursorShape: packRow.broken ? Qt.ArrowCursor : Qt.PointingHandCursor
                      onClicked: {
                        SettingsBridge.soundPack = packRow.modelData.id
                        SoundBridge.play("tap")
                      }
                    }
                    RowLayout {
                      anchors.fill: parent
                      anchors.leftMargin: 12
                      anchors.rightMargin: 8
                      spacing: 10
                      ColumnLayout {
                        id: packText
                        Layout.fillWidth: true
                        spacing: 1
                        Text {
                          Layout.fillWidth: true
                          text: packRow.modelData.name + (packRow.modelData.author !== "" ? "  ·  " + packRow.modelData.author : "")
                          color: ThemeBridge.text
                          font.pixelSize: 13
                          font.bold: packRow.chosen
                          elide: Text.ElideRight
                        }
                        Text {
                          Layout.fillWidth: true
                          text: packRow.broken ? packRow.modelData.error
                              : (packRow.modelData.description !== "" ? packRow.modelData.description + "  " : "")
                                + (packRow.modelData.builtIn ? "Comes with Rancha."
                                   : packRow.modelData.count + " of " + SoundBridge.soundCount + " sounds.")
                          color: packRow.broken ? "#ff6b6b" : ThemeBridge.textDim
                          font.pixelSize: 12
                          wrapMode: Text.WordWrap
                        }
                      }
                      RButton {
                        visible: packRow.chosen
                        small: true
                        icon: "play"
                        text: "Try"
                        tip: "Play a few of its sounds (even with sounds off)"
                        sound: ""
                        onClicked: SoundBridge.preview()
                      }
                    }
                  }
                }
                RowLayout {
                  Layout.topMargin: 4
                  spacing: 8
                  RButton {
                    icon: "folder"
                    text: "Open sound packs folder"
                    tip: "Put a pack here: a folder with a pack.json and its .wav files (HOW-TO.txt in the folder says how)"
                    onClicked: SoundBridge.openPacksFolder()
                  }
                  RButton {
                    icon: "refresh"
                    text: "Look again"
                    onClicked: SoundBridge.rescan()
                  }
                }
              }
            }

            // ===== Game stores =====
            GameStoresSettings {
              visible: root.tab === "gameStores"
            }

            // ===== Themes & Sounds (the Rancha store) =====
            StorePage {
              visible: root.tab === "store"
              Layout.fillWidth: true
            }

            // ===== Comic reader =====
            SettingsCard {
              visible: root.tab === "reader"
              title: "Opening a book"
              Choices {
                name: "Page layout"
                note: "Also changeable inside the reader."
                options: [{ v: "single", l: "Single" }, { v: "double", l: "Double" }, { v: "scroll", l: "Strip" }]
                value: SettingsBridge.readerLayout
                onPicked: (value) => SettingsBridge.readerLayout = value
              }
              Choices {
                Layout.topMargin: 6
                name: "Page size"
                options: [{ v: "page", l: "Fit page" }, { v: "width", l: "Fit width" }]
                value: SettingsBridge.readerFit
                onPicked: (value) => SettingsBridge.readerFit = value
              }
              ToggleRow {
                Layout.topMargin: 4
                name: "First page alone"
                note: "Two-page layout keeps the cover by itself and pairs the pages after it, like a printed book."
                checked: SettingsBridge.readerCoverAlone
                onToggled: (value) => SettingsBridge.readerCoverAlone = value
              }
              Choices {
                Layout.topMargin: 6
                name: "Reading direction for new comics"
                note: "Each comic remembers its own direction once you have opened it. Manga reads right to left."
                options: [{ v: "ltr", l: "Left to right" }, { v: "rtl", l: "Right to left" }]
                value: SettingsBridge.readerDirection
                onPicked: (value) => SettingsBridge.readerDirection = value
              }
            }
            SettingsCard {
              visible: root.tab === "reader"
              title: "Turning pages"
              note: "The page curl when you click, drag or use the arrow keys. Wide (double-page) scans always stand alone."
              Choices {
                name: "Page turn"
                options: [{ v: "full", l: "Curl" }, { v: "subtle", l: "Subtle" }, { v: "off", l: "Off" }]
                value: SettingsBridge.readerPageTurn
                onPicked: (value) => SettingsBridge.readerPageTurn = value
              }
              Choices {
                Layout.topMargin: 6
                name: "Speed"
                note: "Off when Motion is off (Size and motion)."
                options: [{ v: "slow", l: "Slow" }, { v: "normal", l: "Normal" }, { v: "fast", l: "Fast" }]
                value: SettingsBridge.readerPageTurnSpeed
                onPicked: (value) => SettingsBridge.readerPageTurnSpeed = value
              }
              ToggleRow {
                Layout.topMargin: 4
                name: "Extra detail"
                note: "A softer shadow under the leaf, a light edge on the paper and a short blur on the page beneath it at the top of the turn."
                checked: SettingsBridge.readerPageTurnEffects
                onToggled: (value) => SettingsBridge.readerPageTurnEffects = value
              }
              ToggleRow {
                Layout.topMargin: 4
                name: "Hide the bars in full screen"
                note: "The title bar and page slider fade away while reading and come back when the mouse moves."
                checked: SettingsBridge.readerHideBars
                onToggled: (value) => SettingsBridge.readerHideBars = value
              }
            }

            // ===== Music =====
            SettingsCard {
              visible: root.tab === "music"
              title: "The small player"
              Choices {
                name: "Over other screens"
                note: "Shown while a song is loaded. Also changeable from the player itself and from Big Picture."
                options: [{ v: "compact", l: "Small" }, { v: "expanded", l: "Expanded" }, { v: "hidden", l: "Hidden" }]
                value: SettingsBridge.musicOverlay
                onPicked: (value) => SettingsBridge.musicOverlay = value
              }
              Choices {
                Layout.topMargin: 6
                name: "Where it sits"
                options: [{ v: "top-left", l: "↖  Top left" }, { v: "top-right", l: "↗  Top right" },
                          { v: "bottom-left", l: "↙  Bottom left" }, { v: "bottom-right", l: "↘  Bottom right" }]
                value: SettingsBridge.musicCorner
                onPicked: (value) => SettingsBridge.musicCorner = value
              }
              ToggleRow {
                Layout.topMargin: 4
                name: "Continue with the next song"
                checked: SettingsBridge.musicAutoplayNext
                onToggled: (value) => SettingsBridge.musicAutoplayNext = value
              }
            }

            // ===== Music: playback (R11, Qt app only) =====
            SettingsCard {
              visible: root.tab === "music"
              title: "Playback"
              Choices {
                name: "Even out loudness (ReplayGain)"
                note: "Uses the ReplayGain values saved in the songs. Songs without them play as they are."
                options: [{ v: "track", l: "Per song" }, { v: "album", l: "Per album" }, { v: "off", l: "Off" }]
                value: SettingsBridge.musicReplayGain
                onPicked: (value) => SettingsBridge.musicReplayGain = value
              }
              ToggleRow {
                Layout.topMargin: 4
                name: "No gap between songs"
                note: "The next song starts the moment the last one ends (gapless). Used when crossfade is off."
                checked: SettingsBridge.musicGapless
                onToggled: (value) => SettingsBridge.musicGapless = value
              }
              SliderRow {
                Layout.topMargin: 4
                name: "Crossfade"
                note: "The end of a song fades into the start of the next. Never longer than half of a short song."
                shown: SettingsBridge.musicCrossfade === 0 ? "Off" : SettingsBridge.musicCrossfade + " s"
                from: 0
                to: 12
                step: 1
                value: SettingsBridge.musicCrossfade
                onMoved: (value) => SettingsBridge.musicCrossfade = Math.round(value)
              }
            }

            // ===== Music: sound output and equalizer (Qt app only) =====
            SettingsCard {
              id: soundCard
              visible: root.tab === "music"
              title: "Sound"
              // "Automatic" first, then mpv's outputs; the chosen device is kept even when it is unplugged right now.
              readonly property var deviceChoices: {
                const list = [{ v: "", l: "Automatic (system default)" }]
                for (const d of MusicPlayer.audioDevices()) list.push({ v: d.name, l: d.label })
                const chosen = SettingsBridge.musicAudioDevice
                if (chosen !== "" && !list.some(x => x.v === chosen)) list.push({ v: chosen, l: chosen + " (not found)" })
                return list
              }
              Choices {
                name: "Output device"
                note: "Which sound card or headset the player uses. Automatic follows the system default."
                options: soundCard.deviceChoices
                value: SettingsBridge.musicAudioDevice
                onPicked: (value) => SettingsBridge.musicAudioDevice = value
              }
              ToggleRow {
                Layout.topMargin: 4
                name: "Exclusive audio output"
                note: "The player takes the device for itself, so other programs and system sounds do not mix in. Can fail on some setups; turn it off if no sound plays."
                checked: SettingsBridge.musicAudioExclusive
                onToggled: (value) => SettingsBridge.musicAudioExclusive = value
              }
              Choices {
                name: "Equalizer"
                note: "A 10-band tone shape for every song. ReplayGain stays separate (above)."
                options: [{ v: "off", l: "Off" }, { v: "flat", l: "Flat" }, { v: "bass", l: "Bass boost" },
                          { v: "bassCut", l: "Less bass" }, { v: "treble", l: "Treble boost" }, { v: "vocal", l: "Vocal" },
                          { v: "rock", l: "Rock" }, { v: "pop", l: "Pop" }, { v: "electronic", l: "Electronic" }]
                value: SettingsBridge.musicEqualizer
                onPicked: (value) => SettingsBridge.musicEqualizer = value
              }
            }

            // ===== Music: lyrics, the sources and their order =====
            SettingsCard {
              id: lyricCard
              visible: root.tab === "music"
              title: "Lyrics"

              Choices {
                name: "Lyric text size"
                note: "Each size follows the width of the right pane a little, but never grows past its own limit."
                options: [{ v: "small", l: "Small" }, { v: "medium", l: "Medium" }, { v: "large", l: "Large" }]
                value: SettingsBridge.musicLyricSize
                onPicked: (value) => SettingsBridge.musicLyricSize = value
              }

              // Switched-on sources in the user's order, then the switched-off ones in the default order.
              function rows() {
                const on = SettingsBridge.musicLyricSources
                const all = SettingsBridge.lyricSourceChoices
                const list = []
                for (const id of on) {
                  const c = all.find(x => x.id === id)
                  if (c) list.push({ id: c.id, name: c.name, on: true, pos: list.length })
                }
                for (const c of all)
                  if (on.indexOf(c.id) < 0) list.push({ id: c.id, name: c.name, on: false, pos: -1 })
                return list
              }
              function setOn(id, value) {
                const list = SettingsBridge.musicLyricSources.slice()
                const i = list.indexOf(id)
                if (value && i < 0) list.push(id)
                else if (!value && i >= 0) list.splice(i, 1)
                SettingsBridge.musicLyricSources = list
              }
              function move(id, delta) {
                const list = SettingsBridge.musicLyricSources.slice()
                const i = list.indexOf(id)
                const j = i + delta
                if (i < 0 || j < 0 || j >= list.length) return
                list[i] = list[j]
                list[j] = id
                SettingsBridge.musicLyricSources = list
              }

              ToggleRow {
                name: "Look for lyrics online"
                note: "When a song has no lyrics of its own. Only the artist, title, album and length are sent."
                checked: SettingsBridge.musicLyricsAutoFetch
                onToggled: (value) => SettingsBridge.musicLyricsAutoFetch = value
              }
              ToggleRow {
                name: "Show lyrics in Big Picture"
                note: "The lyrics pane beside the song while it plays in Big Picture. A button there can hide or show it for the moment too."
                checked: SettingsBridge.bigPictureShowLyrics
                onToggled: (value) => SettingsBridge.bigPictureShowLyrics = value
              }
              Divider {}
              OptionLabel {
                text: "Where to look, in this order"
                note: "The first source that has the song wins. \"Local file\" is a .lrc next to the song or lyrics inside its tags."
              }
              Repeater {
                model: lyricCard.rows()
                delegate: RowLayout {
                  required property var modelData
                  Layout.fillWidth: true
                  spacing: 8
                  Text {
                    Layout.preferredWidth: 18
                    text: modelData.on ? (modelData.pos + 1) + "." : ""
                    color: ThemeBridge.textDim
                    font.pixelSize: 13
                  }
                  ToggleRow {
                    Layout.fillWidth: true
                    name: modelData.name
                    checked: modelData.on
                    onToggled: (value) => lyricCard.setOn(modelData.id, value)
                  }
                  RButton {
                    text: "↑"
                    tip: "Look here earlier"
                    enabled: modelData.on && modelData.pos > 0
                    onClicked: lyricCard.move(modelData.id, -1)
                  }
                  RButton {
                    text: "↓"
                    tip: "Look here later"
                    enabled: modelData.on && modelData.pos < SettingsBridge.musicLyricSources.length - 1
                    onClicked: lyricCard.move(modelData.id, 1)
                  }
                }
              }
            }

            // ===== Music: library and look =====
            SettingsCard {
              visible: root.tab === "music"
              title: "Library and look"
              ToggleRow {
                name: "Watch music folders"
                note: "Songs added to a folder you imported show up on their own, and removed ones go away."
                checked: SettingsBridge.musicWatchFolders
                onToggled: (value) => SettingsBridge.musicWatchFolders = value
              }
              ToggleRow {
                name: "Notify when the song changes"
                note: "While a song is playing and Rancha is not the focused window, a desktop notification shows the new song (Windows and Linux)."
                checked: SettingsBridge.musicTrackNotifications
                onToggled: (value) => SettingsBridge.musicTrackNotifications = value
              }
            }

            // ===== Music: the song list, its columns and the panes (the same choices as Edit layout) =====
            SettingsCard {
              visible: root.tab === "music"
              title: "Song list and layout"
              SliderRow {
                name: "Row height"
                note: "Covers in the rows grow with the row height."
                shown: SettingsBridge.musicRowHeight + " px"
                from: 24
                to: 96
                step: 2
                value: SettingsBridge.musicRowHeight
                onMoved: (value) => SettingsBridge.musicRowHeight = Math.round(value)
              }
              ToggleRow {
                name: "Striped rows"
                checked: SettingsBridge.musicRowStripes
                onToggled: (value) => SettingsBridge.musicRowStripes = value
              }
              // Each column is a chip in one compact flow, so the list stays short. The title column is
              // always shown (the same rule as the header's right-click menu and Edit layout).
              Divider {}
              Label { text: "Columns in the song list" }
              Flow {
                Layout.fillWidth: true
                spacing: 6
                Repeater {
                  model: SongListModel.allColumns
                  delegate: Chip {
                    required property var modelData
                    label: modelData.name
                    selected: SongListModel.columnShown(modelData.id)
                    enabled: modelData.id !== "title"
                    opacity: enabled ? 1 : 0.55
                    tip: enabled ? "" : "The title column is always shown"
                    onClicked: SongListModel.toggleColumn(modelData.id)
                  }
                }
              }
              ToggleRow {
                Layout.topMargin: 6
                name: "Show the queue"
                checked: SettingsBridge.musicShowQueue
                onToggled: (value) => SettingsBridge.musicShowQueue = value
              }
              ToggleRow {
                name: "Show the lyrics"
                checked: SettingsBridge.musicShowLyrics
                onToggled: (value) => SettingsBridge.musicShowLyrics = value
              }
              SliderRow {
                name: "Queue width"
                shown: SettingsBridge.musicQueueWidth + " px"
                from: 180
                to: 560
                step: 10
                value: SettingsBridge.musicQueueWidth
                onMoved: (value) => SettingsBridge.musicQueueWidth = Math.round(value)
              }
              SliderRow {
                name: "Now playing and lyrics width"
                shown: SettingsBridge.musicNowWidth + " px"
                from: 260
                to: 640
                step: 10
                value: SettingsBridge.musicNowWidth
                onMoved: (value) => SettingsBridge.musicNowWidth = Math.round(value)
              }
            }

            // ===== Emulators (EmulatorsPanel.tsx): pick an emulator, point to its program, done =====
            ColumnLayout {
              id: emulatorsTab
              visible: root.tab === "emulators"
              Layout.fillWidth: true
              spacing: 20

              property string error: ""
              property string pickFor: ""    // the profile whose program is chosen, "" = a new one
              property string addPreset: ""
              property var openIds: ({})     // profiles with "Advanced" open (kept when the list is read again)
              property var detected: []
              property bool looked: false

              // ===== Emulators already installed on this PC (found by their usual program names) =====
              SettingsCard {
                title: "Emulators on this PC"
                note: "Look for emulators that are already installed, by their usual program names (PATH and the common bin folders). Nothing is guessed: only programs found there are shown."
                RowLayout {
                  Layout.fillWidth: true
                  spacing: 8
                  Text {
                    Layout.fillWidth: true
                    visible: emulatorsTab.looked
                    text: emulatorsTab.detected.length === 0 ? "No new emulator was found."
                          : emulatorsTab.detected.length === 1 ? "1 emulator found." : emulatorsTab.detected.length + " emulators found."
                    color: ThemeBridge.textDim
                    font.pixelSize: 12
                  }
                  RButton {
                    small: true
                    icon: "search"
                    text: "Look for emulators"
                    onClicked: { emulatorsTab.error = ""; emulatorsTab.detected = SettingsBridge.detectEmulators(); emulatorsTab.looked = true }
                  }
                  RButton {
                    small: true
                    primary: true
                    visible: emulatorsTab.detected.some(d => !d.added)
                    icon: "plus"
                    text: "Add all"
                    onClicked: {
                      emulatorsTab.error = SettingsBridge.addDetectedEmulators()
                      emulatorsTab.detected = SettingsBridge.detectEmulators()
                    }
                  }
                }
                Repeater {
                  model: emulatorsTab.detected
                  delegate: Rectangle {
                    id: detectedRow
                    required property var modelData
                    Layout.fillWidth: true
                    implicitHeight: 44
                    radius: ThemeBridge.radiusSmall
                    color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.04)
                    border.color: ThemeBridge.border
                    RowLayout {
                      anchors.fill: parent
                      anchors.leftMargin: 10
                      anchors.rightMargin: 8
                      spacing: 8
                      EmulatorLogo { preset: detectedRow.modelData.preset || ""; name: detectedRow.modelData.name || ""; exe: detectedRow.modelData.path || ""; size: 28 }
                      ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 0
                        Text { Layout.fillWidth: true; text: detectedRow.modelData.name || ""; color: ThemeBridge.text; font.pixelSize: 13; elide: Text.ElideRight }
                        Text { Layout.fillWidth: true; text: detectedRow.modelData.path || ""; color: ThemeBridge.textDim; font.pixelSize: 11; elide: Text.ElideMiddle }
                      }
                      Text {
                        visible: detectedRow.modelData.added === true
                        text: "Added"
                        color: ThemeBridge.tint
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                      }
                      Text {
                        visible: detectedRow.modelData.added !== true
                        text: "Found"
                        color: ThemeBridge.textDim
                        font.pixelSize: 12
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
              }

              // ===== Every emulator Rancha knows (R10f): pick one, then download it or point to its program =====
              EmulatorDownloads {
                id: emuDownloads
                Layout.fillWidth: true
                // From a console's gear menu: choose the program of an emulator already in the list.
                onChooseProgram: id => {
                  emulatorsTab.error = ""
                  emulatorsTab.pickFor = id
                  programDialog.open()
                }
                // Asks for the program right away; when that is cancelled the emulator is added without one.
                onAddManually: preset => {
                  emulatorsTab.error = ""
                  emulatorsTab.pickFor = ""
                  emulatorsTab.addPreset = preset
                  programDialog.open()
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

              Repeater {
                // Emulators that play a console are in its gear menu; only the others (your own, "custom") are listed here.
                model: (SettingsBridge.emulators || []).filter(e => !emuDownloads.inConsoleMenu(e))
                delegate: SettingsCard {
                  id: card
                  required property var modelData
                  readonly property bool advanced: emulatorsTab.openIds[modelData.id] === true
                  RowLayout {
                    Layout.fillWidth: true
                    spacing: 10
                    EmulatorLogo {
                      preset: card.modelData.preset || ""
                      name: card.modelData.name || ""
                      exe: card.modelData.exe || ""
                      size: 36
                    }
                    ColumnLayout {
                      Layout.fillWidth: true
                      spacing: 2
                      Text { Layout.fillWidth: true; text: card.modelData.name; color: ThemeBridge.text; font.pixelSize: 14; font.weight: Font.DemiBold; elide: Text.ElideRight }
                      Text {
                        Layout.fillWidth: true
                        text: card.modelData.exe === "" ? "Program not chosen yet" : card.modelData.exe
                        color: card.modelData.exe === "" ? "#ffb454" : ThemeBridge.textDim
                        font.pixelSize: 12
                        elide: Text.ElideMiddle
                      }
                    }
                    RButton {
                      small: true
                      primary: card.modelData.exe === ""
                      icon: "folder"
                      text: card.modelData.exe === "" ? "Choose program…" : "Change…"
                      onClicked: { emulatorsTab.error = ""; emulatorsTab.pickFor = card.modelData.id; programDialog.open() }
                    }
                    RButton {
                      small: true
                      icon: "close"
                      tip: "Remove this emulator"
                      onClicked: { emulatorsTab.error = ""; SettingsBridge.removeEmulator(card.modelData.id) }
                    }
                  }
                  Item {
                    Layout.fillWidth: true
                    implicitHeight: advancedRow.implicitHeight + 4
                    Row {
                      id: advancedRow
                      spacing: 6
                      Icon {
                        anchors.verticalCenter: parent.verticalCenter
                        name: "chevR"
                        size: 13
                        color: ThemeBridge.textDim
                        rotation: card.advanced ? 90 : 0
                        Behavior on rotation { NumberAnimation { duration: ThemeBridge.fastMs } }
                      }
                      Text { text: "Advanced"; color: ThemeBridge.textDim; font.pixelSize: 12 }
                    }
                    MouseArea {
                      anchors.fill: advancedRow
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
                    spacing: 6
                    Label { text: "Name" }
                    RTextField {
                      Layout.fillWidth: true
                      maximumLength: 80
                      text: card.modelData.name
                      onEditingFinished: emulatorsTab.error = SettingsBridge.changeEmulator(card.modelData.id, "name", text)
                    }
                    Divider {}
                    OptionLabel {
                      text: "Command-line arguments"
                      note: "{rom} = the game file or folder, {entry} = the main file found inside the folder"
                            + (card.modelData.retroarch ? ", {core} = the RetroArch core (read from the \"cores\" folder next to the program)" : "") + "."
                            + (card.modelData.preset === "custom" ? "" : " These arguments are a starting point and not verified: check the emulator’s documentation if a game does not start.")
                    }
                    RTextField {
                      Layout.fillWidth: true
                      maximumLength: 1000
                      text: card.modelData.args
                      placeholderText: '-f "{rom}"'
                      onEditingFinished: emulatorsTab.error = SettingsBridge.changeEmulator(card.modelData.id, "args", text)
                    }
                    Label { text: "Main file inside a game folder (only for games kept as folders)"; Layout.topMargin: 4 }
                    RTextField {
                      Layout.fillWidth: true
                      maximumLength: 200
                      text: card.modelData.entry
                      placeholderText: "for example code\\*.rpx   (empty = give the folder itself)"
                      onEditingFinished: emulatorsTab.error = SettingsBridge.changeEmulator(card.modelData.id, "entry", text)
                    }
                  }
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


            // ===== Video player: opening videos, subtitles, HDR, audio, series helpers and shortcuts =====
            ColumnLayout {
              visible: root.tab === "video"
              Layout.fillWidth: true
              spacing: 20

              SettingsCard {
                title: "Opening videos"
                note: "Choose which player opens films and anime from your library. Asking each time gives you both buttons in a small dialog."
                Choices {
                  name: "When a video is opened"
                  options: [
                    { v: "ask", l: "Ask me" },
                    { v: "builtin", l: "Rancha player" },
                    { v: "external", l: "My own player" }
                  ]
                  value: SettingsBridge.videoPlayerChoice
                  onPicked: (v) => SettingsBridge.videoPlayerChoice = v
                  note: SettingsBridge.videoPlayerChoice === "ask"
                        ? "A dialog asks Rancha player or your own player every time, with a “Remember my choice” box."
                        : SettingsBridge.videoPlayerChoice === "builtin"
                          ? "Rancha's built-in libmpv player opens videos directly, with subtitles, resume and the playlist."
                          : "Your own installed video player opens videos directly. Leave the path empty to use the system default app for video files."
                }
                Divider {}
                OptionLabel { text: "My video player program" }
                RowLayout {
                  Layout.fillWidth: true
                  spacing: 6
                  RTextField {
                    Layout.fillWidth: true
                    maximumLength: 500
                    text: SettingsBridge.videoExternalPlayer
                    placeholderText: "Path to mpv, VLC, MPC-HC… (empty = system default)"
                    onEditingFinished: SettingsBridge.videoExternalPlayer = text
                  }
                  RButton { icon: "folder"; text: "Browse…"; onClicked: externalPlayerDialog.open() }
                }
                Divider {}
                OptionLabel {
                  text: "Arguments"
                  note: "Use {path} where the video file should go, e.g. \"{path}\" or --fullscreen \"{path}\". Start options such as full screen for a particular player go here. On Linux the program must be executable."
                }
                RTextField {
                  Layout.fillWidth: true
                  maximumLength: 500
                  text: SettingsBridge.videoExternalArgs
                  placeholderText: '"{path}"'
                  onEditingFinished: SettingsBridge.videoExternalArgs = text
                }
              }

              SettingsCard {
                title: "Hardware decoding (GPU)"
                note: "Decoding on the graphics card instead of the CPU lowers CPU use, heat and fan noise and helps 4K playback. The decoded picture is identical — no quality is lost. Auto (safe) only uses a GPU path that is reliable for that codec and falls back to software if it fails."
                Choices {
                  name: "Decoder"
                  options: [
                    { v: "auto-safe", l: "Auto (safe)" }, { v: "auto", l: "Auto" }, { v: "no", l: "Off (software)" },
                    { v: "vaapi", l: "VA-API" }, { v: "nvdec", l: "NVDEC" }, { v: "vdpau", l: "VDPAU" },
                    { v: "d3d11va", l: "D3D11VA" }, { v: "dxva2", l: "DXVA2" }, { v: "videotoolbox", l: "VideoToolbox" }
                  ]
                  value: VideoPlayer.hwdec
                  onPicked: (v) => VideoPlayer.hwdec = v
                  note: "Platform-specific options only work on that platform. A changed choice applies the next time a video is opened; the player panel has the same setting for the current video."
                }
                ToggleRow {
                  name: "Fall back to software if hardware decoding fails"
                  note: "If the GPU rejects a file, the same video is retried once with CPU decoding instead of an error."
                  checked: VideoPlayer.hwdecFallback
                  onToggled: (v) => VideoPlayer.hwdecFallback = v
                }
                RowLayout {
                  Layout.fillWidth: true
                  spacing: 8
                  RButton { icon: "gauge"; text: "Detect hardware"; onClicked: VideoPlayer.detectHwdec() }
                  RButton {
                    icon: "play"
                    text: VideoPlayer.hwdecTestRunning ? "Testing…" : "Test with the open video"
                    enabled: VideoPlayer.loaded && !VideoPlayer.hwdecTestRunning
                    onClicked: VideoPlayer.testHwdec()
                  }
                }
                Note {
                  visible: VideoPlayer.hwdecReport && VideoPlayer.hwdecReport.detail ? true : false
                  text: VideoPlayer.hwdecReport && VideoPlayer.hwdecReport.detail ? String(VideoPlayer.hwdecReport.detail) : ""
                }
                Note {
                  visible: VideoPlayer.hwdecReport && VideoPlayer.hwdecReport.testMessage ? true : false
                  text: VideoPlayer.hwdecReport && VideoPlayer.hwdecReport.testMessage ? String(VideoPlayer.hwdecReport.testMessage) : ""
                }
              }

              SettingsCard {
                title: "HDR, 10-bit and tone mapping"
                note: "For HDR10, HLG and wide-color (10-bit) files, mpv maps highlights and colors onto your screen with the chosen curve. Auto picks the best curve for the file and leaves normal 8-bit video untouched."
                Choices {
                  name: "HDR to SDR curve"
                  options: [
                    { v: "auto", l: "Auto" }, { v: "bt.2390", l: "BT.2390" }, { v: "bt.2446a", l: "BT.2446a" },
                    { v: "spline", l: "Spline" }, { v: "hable", l: "Hable" }, { v: "mobius", l: "Mobius" },
                    { v: "reinhard", l: "Reinhard" }, { v: "clip", l: "Clip" }, { v: "gamma", l: "Gamma" },
                    { v: "linear", l: "Linear" }, { v: "st2094-40", l: "ST 2094-40" }, { v: "st2094-10", l: "ST 2094-10" }
                  ]
                  value: VideoPlayer.toneMapping
                  onPicked: (v) => VideoPlayer.toneMapping = v
                }
                SliderRow {
                  name: "Screen brightness target"
                  note: "0 lets mpv decide. Otherwise the peak brightness of your SDR screen in nits (100 older screens, 250–400 typical, 600+ bright HDR screens)."
                  from: 0
                  to: 2000
                  step: 50
                  value: VideoPlayer.targetPeak
                  shown: VideoPlayer.targetPeak <= 0 ? "Auto" : Math.round(VideoPlayer.targetPeak) + " nits"
                  onMoved: (v) => VideoPlayer.targetPeak = Math.round(v)
                }
                ToggleRow {
                  name: "Measure scene brightness while playing"
                  note: "Computes the brightest scene per frame for a more even tone map. Very slightly more GPU work; fine on modern cards."
                  checked: VideoPlayer.hdrComputePeak
                  onToggled: (v) => VideoPlayer.hdrComputePeak = v
                }
                Note {
                  font.pixelSize: 11
                  text: "The player's Tracks panel shows the active decoding mode and the video's bit depth, HDR format and color primaries. Brightness, contrast, saturation, gamma, hue, zoom, rotation, aspect and deinterlacing are in the player's Video panel."
                }
              }

              SettingsCard {
                title: "Online subtitles (SubDL)"
                note: "Optional. Local subtitle files next to the video and in the downloaded subtitles folder work without any account. Online search uses SubDL; your API key stays on this computer and is only sent to SubDL."
                Label { text: "SubDL API key (your own key)"; Layout.topMargin: 4 }
                RTextField {
                  Layout.fillWidth: true
                  maximumLength: 200
                  echoMode: TextInput.Password
                  text: SettingsBridge.subdlApiKey
                  placeholderText: "Your SubDL API key from subdl.com"
                  onEditingFinished: SettingsBridge.subdlApiKey = text
                }
                Note {
                  font.pixelSize: 11
                  text: "SubDL limits for a free API key: 2,000 search requests and 50 subtitle downloads per day (SubDL Pro raises them to 30,000 searches and 2,000 downloads per day). Create or copy your key in your <a href=\"https://subdl.com\">subdl.com account</a>."
                }
              }

              SettingsCard {
                title: "Audio output and effects"
                note: "Choose the output device and equalizer in the player's Video panel. These are the sound processing defaults."
                Choices {
                  name: "Sound effect"
                  options: [
                    { v: "off", l: "Off" }, { v: "night", l: "Night mode" },
                    { v: "normalize", l: "Normalize volume" }, { v: "loudnorm", l: "Loudness (EBU R128)" }
                  ]
                  value: VideoPlayer.audioEffect
                  onPicked: (v) => VideoPlayer.audioEffect = v
                  note: "Night mode evens out quiet dialogue and loud effects for low-volume listening. Normalize lifts quiet tracks; Loudness targets EBU R128."
                }
                ToggleRow {
                  name: "10-band equalizer"
                  note: "Adjust the bass, mids and treble in the player's Video panel; presets include Flat, Bass, Voice and Cinema."
                  checked: VideoPlayer.equalizerOn
                  onToggled: (v) => VideoPlayer.equalizerOn = v
                }
              }

              SettingsCard {
                title: "Series and anime helpers"
                ToggleRow {
                  name: "Skip intro chapters automatically"
                  note: "Jumps past chapters named Intro / Opening / OP, or a saved intro range for that file."
                  checked: VideoPlayer.skipIntroAuto
                  onToggled: (v) => VideoPlayer.skipIntroAuto = v
                }
                ToggleRow {
                  name: "Skip ending or credits automatically"
                  note: "Jumps past chapters named Outro / Ending / Credits, or a saved outro range."
                  checked: VideoPlayer.skipOutroAuto
                  onToggled: (v) => VideoPlayer.skipOutroAuto = v
                }
                ToggleRow {
                  name: "Remember subtitle and audio language per show"
                  note: "Picking an English main subtitle and a Persian second subtitle on episode 1 picks the same languages again on episode 2. The choice is stored per show, not per file."
                  checked: VideoPlayer.rememberTracks
                  onToggled: (v) => VideoPlayer.rememberTracks = v
                }
                Note {
                  font.pixelSize: 11
                  text: "While watching, save the start and end of each opening or ending once per file from the player's Video panel. Skip buttons also appear over the picture when a jump is available."
                }
              }

              SettingsCard {
                title: "Stability and diagnostics"
                ToggleRow {
                  name: "Write an mpv diagnostic log"
                  note: "Only needed when a video does not play and you want to report it. The log is rotated at 4 MB so it cannot grow without limit."
                  checked: VideoPlayer.mpvLog
                  onToggled: (v) => VideoPlayer.mpvLog = v
                }
                Note { text: "Log file:"; Layout.topMargin: 4 }
                PathText { text: VideoPlayer.logPath }
              }

              SettingsCard {
                title: "Keyboard shortcuts"
                note: "Shortcuts work while the built-in video player is open and no dialog is showing. Click the picture once if a text field is capturing typing."
                ColumnLayout {
                  Layout.fillWidth: true
                  spacing: 7
                  Repeater {
                    model: root.videoShortcuts
                    delegate: RowLayout {
                      id: shortcutRow
                      required property var modelData
                      Layout.fillWidth: true
                      spacing: 12
                      Rectangle {
                        Layout.preferredWidth: 170
                        Layout.preferredHeight: 26
                        radius: 6
                        color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.07)
                        border.width: 1
                        border.color: ThemeBridge.border
                        Text {
                          anchors.centerIn: parent
                          text: shortcutRow.modelData.keys
                          color: ThemeBridge.text
                          font.family: ThemeBridge.fontMedium
                          font.pixelSize: 11
                        }
                      }
                      Text {
                        Layout.fillWidth: true
                        text: shortcutRow.modelData.what
                        color: ThemeBridge.textDim
                        font.pixelSize: 12
                        wrapMode: Text.WordWrap
                      }
                    }
                  }
                }
              }

              FileDialog {
                id: externalPlayerDialog
                title: "Choose your video player program"
                nameFilters: LibraryModel.fileFilters("launchable", false)
                onAccepted: SettingsBridge.videoExternalPlayer = LibraryModel.localPath(selectedFile)
              }
            }

            // ===== Linux gaming (R10a, Linux only) =====
            LinuxGamingSettings { visible: root.tab === "gaming" }

            // ===== Games: how games are started (R10e, every platform) =====
            GameSettings { visible: root.tab === "games" }

            // ===== Controller (R10): glyph style, confirm button, remaps and the live tester =====
            ControllerSettings { visible: root.tab === "controller" }

            // ===== Tray and startup (R10): close/minimize to the tray, tray icon, login entry =====
            ColumnLayout {
              visible: root.tab === "tray"
              Layout.fillWidth: true
              spacing: 20

              SettingsCard {
                title: "System tray"
                note: TrayBridge.available
                      ? "Rancha's tray icon has Show/Hide Rancha, music controls (previous, play/pause, next) and Quit. Click the icon to show or hide the window; middle-click toggles music."
                      : "This desktop did not provide a system tray right now. Without a tray icon, closing and minimizing behave as usual and games fall back to minimizing."
                ToggleRow {
                  name: "Show the tray icon"
                  note: "Needed for closing to the tray, minimizing to the tray and starting hidden."
                  checked: SettingsBridge.showTrayIcon
                  onToggled: (value) => SettingsBridge.showTrayIcon = value
                }
                ToggleRow {
                  name: "Hide in the tray when closing the window"
                  note: "The Close button hides Rancha instead of quitting, so music and running tasks keep going. Use Quit Rancha in the tray menu to really close it."
                  checked: SettingsBridge.closeToTray
                  onToggled: (value) => SettingsBridge.closeToTray = value
                }
                ToggleRow {
                  name: "Minimize to the tray"
                  note: "The Minimize button hides Rancha in the tray instead of the taskbar."
                  checked: SettingsBridge.minimizeToTray
                  onToggled: (value) => SettingsBridge.minimizeToTray = value
                }
              }

              SettingsCard {
                title: "Startup"
                ToggleRow {
                  name: "Start with the system"
                  note: "Starts Rancha when you sign in (the Windows Run key, or ~/.config/autostart/rancha.desktop on Linux)."
                  checked: SettingsBridge.startWithSystem
                  onToggled: (value) => SettingsBridge.startWithSystem = value
                }
                ToggleRow {
                  name: "Start hidden in the tray"
                  note: "Rancha opens with only its tray icon. If the tray icon is off or unavailable, the window opens minimized."
                  checked: SettingsBridge.startInTray
                  onToggled: (value) => SettingsBridge.startInTray = value
                }
                ToggleRow {
                  name: "Start minimized"
                  note: "Rancha opens minimized to the taskbar instead of a full window (no tray icon needed)."
                  checked: SettingsBridge.startMinimized
                  onToggled: (value) => SettingsBridge.startMinimized = value
                }
              }

              SettingsCard {
                title: "While a game runs"
                note: "Each game and the defaults for new games can choose Stay open, Minimize, Hide to the tray, or Close Rancha when it starts."
                ToggleRow {
                  name: "Notify when a game closes"
                  note: "A desktop notification with the game's name when Rancha sees it close (Windows and Linux)."
                  checked: SettingsBridge.gameEndNotifications
                  onToggled: (value) => SettingsBridge.gameEndNotifications = value
                }
                RButton {
                  icon: "gamepad"
                  text: "Open game start settings"
                  onClicked: root.pickTab("games")
                }
              }
            }

            // ===== Online covers =====
            ColumnLayout {
              visible: root.tab === "covers"
              Layout.fillWidth: true
              spacing: 20
              SettingsCard {
                title: "SteamGridDB (games)"
                note: "Free: make an account at <a href=\"https://www.steamgriddb.com\">steamgriddb.com</a>, then copy the API key from your preferences."
                RTextField { Layout.fillWidth: true; echoMode: TextInput.Password; text: SettingsBridge.steamGridDbKey; placeholderText: "Paste the key here"; onEditingFinished: SettingsBridge.steamGridDbKey = text }
              }
              SettingsCard {
                title: "TMDB (movies and series)"
                note: "Free: make an account at <a href=\"https://www.themoviedb.org\">themoviedb.org</a>, then <a href=\"https://www.themoviedb.org/settings/api\">Settings > API</a> > request a key (personal use)."
                RTextField { Layout.fillWidth: true; echoMode: TextInput.Password; text: SettingsBridge.tmdbKey; placeholderText: "Paste the key here"; onEditingFinished: SettingsBridge.tmdbKey = text }
              }
              SettingsCard {
                title: "AniList and TVmaze"
                note: "Anime, manga and TV series: no key needed."
              }
              Note {
                font.pixelSize: 11
                text: "Keys stay on this computer. The app only goes online when you search for art in an item's edit window. Pictures come from TMDB, AniList, TVmaze and SteamGridDB. This product uses the TMDB API but is not endorsed or certified by TMDB."
              }
            }

            // ===== Watched folders: sync status, ignore patterns, activity log =====
            ColumnLayout {
              id: foldersTab
              visible: root.tab === "folders"
              Layout.fillWidth: true
              spacing: 20
              SettingsCard {
                title: "Folder sync"
                note: "Rancha watches every folder you added and keeps the library in step with it: renames and moves keep their tags, covers and reading progress, and a disconnected drive is only marked unavailable."
                RowLayout {
                  Layout.fillWidth: true
                  Text {
                    Layout.fillWidth: true
                    text: LibraryModel.syncSummary
                    color: ThemeBridge.text
                    font.pixelSize: 13
                    wrapMode: Text.WordWrap
                  }
                  RButton {
                    visible: LibraryModel.canUndoFileOperation
                    icon: "refresh"
                    text: root.undoToken !== "" ? "Undoing…" : "Undo"
                    enabled: !LibraryModel.fileBusy && root.undoToken === ""
                    onClicked: {
                      const token = root.makeFileToken("undo")
                      root.undoToken = token
                      const problem = LibraryModel.undoFileOperationAsync(token)
                      if (problem !== "") {
                        root.undoToken = ""
                        LibraryModel.showStatus(problem)
                      }
                    }
                  }
                  RButton {
                    icon: "refresh"
                    text: LibraryModel.syncRunning ? "Checking…" : "Check now"
                    enabled: !LibraryModel.syncRunning
                    onClicked: LibraryModel.rescanAddedFolders()
                  }
                }
                Text {
                  visible: LibraryModel.fileBusy && root.undoToken !== ""
                  Layout.fillWidth: true
                  text: LibraryModel.fileBusyText
                  color: ThemeBridge.textDim
                  font.pixelSize: 12
                  elide: Text.ElideRight
                }
                Text {
                  visible: LibraryModel.canUndoFileOperation && LibraryModel.undoLabel !== ""
                  Layout.fillWidth: true
                  text: "Undo: " + LibraryModel.undoLabel
                  color: ThemeBridge.textDim
                  font.pixelSize: 12
                  elide: Text.ElideRight
                }
                Label { text: "Managed folder (standalone files are organized here)"; Layout.topMargin: 4 }
                PathText { text: LibraryModel.managedRootPath; color: ThemeBridge.textDim; font.pixelSize: 12 }
              }
              SettingsCard {
                title: "Watched folders and ignore rules"
                note: "Noise files (Thumbs.db, .DS_Store, temporary and partial downloads, system folders) are ignored automatically. Add comma-separated patterns per folder to skip more, e.g. *.tmp, extras/, **/cache."
                Text {
                  visible: LibraryModel.syncSourceList.length === 0
                  text: "No folders are watched yet. Use “Add a folder” to import a folder."
                  color: ThemeBridge.textDim
                  font.pixelSize: 13
                  wrapMode: Text.WordWrap
                  Layout.fillWidth: true
                }
                Column {
                  Layout.fillWidth: true
                  spacing: 14
                  Repeater {
                    model: LibraryModel.syncSourceList
                    delegate: ColumnLayout {
                      required property var modelData
                      width: parent.width
                      spacing: 6
                      RowLayout {
                        Layout.fillWidth: true
                        Text {
                          Layout.fillWidth: true
                          text: modelData.root
                          color: ThemeBridge.text
                          font.pixelSize: 13
                          elide: Text.ElideMiddle
                        }
                        Text {
                          text: modelData.available ? "available" : "not connected"
                          color: modelData.available ? ThemeBridge.textDim : "#ffa64d"
                          font.pixelSize: 12
                        }
                      }
                      RTextField {
                        Layout.fillWidth: true
                        placeholderText: "Ignored patterns (comma separated)"
                        text: (modelData.ignorePatterns || []).join(", ")
                        onEditingFinished: {
                          const list = text.split(",").map(p => p.trim()).filter(p => p.length > 0)
                          const problem = LibraryModel.setSourceIgnorePatterns(modelData.root, list)
                          if (problem !== "") LibraryModel.showStatus(problem)
                        }
                      }
                    }
                  }
                }
              }
              SettingsCard {
                title: "Recent file activity"
                note: "The latest sync, rename, move, DELETE and Trash actions on this computer."
                Text {
                  visible: LibraryModel.activityLogList.length === 0
                  text: "Nothing yet."
                  color: ThemeBridge.textDim
                  font.pixelSize: 13
                }
                Column {
                  Layout.fillWidth: true
                  spacing: 8
                  Repeater {
                    model: (LibraryModel.activityLogList || []).slice(0, 40)
                    delegate: RowLayout {
                      required property var modelData
                      width: parent.width
                      spacing: 10
                      Text {
                        text: Qt.formatDateTime(new Date(modelData.time), "MMM d, HH:mm")
                        color: ThemeBridge.textDim
                        font.pixelSize: 12
                      }
                      Text {
                        Layout.fillWidth: true
                        text: modelData.text
                        color: ThemeBridge.text
                        font.pixelSize: 12
                        wrapMode: Text.WordWrap
                      }
                    }
                  }
                }
              }
            }

            // ===== Trash: DELETE-ed items kept for 30 days =====
            ColumnLayout {
              id: trashTab
              visible: root.tab === "trash"
              Layout.fillWidth: true
              spacing: 20
              property bool confirming: false
              property string message: ""
              onVisibleChanged: if (visible) { message = ""; LibraryModel.purgeTrashAsync(root.makeFileToken("purge")) }
              SettingsCard {
                title: "Trash"
                note: "Items removed with DELETE are moved to a hidden .trash folder inside Rancha and kept for 30 days. After that they are permanently deleted. You can restore one any time, or empty the Trash earlier."
                RowLayout {
                  Layout.fillWidth: true
                  Text {
                    Layout.fillWidth: true
                    text: LibraryModel.trashCount === 0
                          ? "The Trash is empty."
                          : LibraryModel.trashCount + (LibraryModel.trashCount === 1 ? " item · " : " items · ") + LibraryModel.trashSizeText
                    color: ThemeBridge.text
                    font.pixelSize: 13
                    wrapMode: Text.WordWrap
                  }
                  RButton {
                    icon: "trash"
                    text: root.trashToken !== "" && LibraryModel.fileBusy ? "Working…" : "Empty Trash"
                    danger: true
                    enabled: LibraryModel.trashCount > 0 && !LibraryModel.fileBusy && root.trashToken === ""
                    onClicked: trashTab.confirming = true
                  }
                }
                Label { text: "Trash folder"; Layout.topMargin: 4 }
                PathText { text: LibraryModel.trashRoot; color: ThemeBridge.textDim; font.pixelSize: 12 }
                RowLayout {
                  visible: trashTab.confirming
                  Layout.fillWidth: true
                  spacing: 8
                  Text {
                    Layout.fillWidth: true
                    text: "Permanently delete all " + LibraryModel.trashCount + " Trash items now? This cannot be undone."
                    color: "#ff7b7b"
                    font.pixelSize: 13
                    wrapMode: Text.WordWrap
                  }
                  RButton { text: "Cancel"; onClicked: trashTab.confirming = false }
                  RButton {
                    text: "Delete permanently"
                    danger: true
                    enabled: !LibraryModel.fileBusy && root.trashToken === ""
                    onClicked: {
                      trashTab.confirming = false
                      const token = root.makeFileToken("empty")
                      root.trashToken = token
                      const problem = LibraryModel.emptyTrashAsync(token)
                      if (problem !== "") {
                        root.trashToken = ""
                        trashTab.message = problem
                        LibraryModel.showStatus(problem)
                      }
                    }
                  }
                }
                Text {
                  visible: LibraryModel.fileBusy
                  Layout.fillWidth: true
                  text: LibraryModel.fileBusyText
                  color: ThemeBridge.textDim
                  font.pixelSize: 12
                  elide: Text.ElideRight
                }
                Note { visible: trashTab.message !== ""; text: trashTab.message }
              }
              SettingsCard {
                title: "Items in Trash"
                Text {
                  visible: LibraryModel.trashEntries.length === 0
                  text: "Deleted items will appear here."
                  color: ThemeBridge.textDim
                  font.pixelSize: 13
                }
                Column {
                  Layout.fillWidth: true
                  spacing: 10
                  Repeater {
                    model: LibraryModel.trashEntries
                    delegate: RowLayout {
                      required property var modelData
                      width: parent.width
                      spacing: 10
                      Icon { name: "trash"; size: 16; color: ThemeBridge.textDim }
                      ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 1
                        Text {
                          Layout.fillWidth: true
                          text: modelData.name
                          color: ThemeBridge.text
                          font.pixelSize: 13
                          elide: Text.ElideRight
                        }
                        Text {
                          Layout.fillWidth: true
                          text: modelData.sizeText + " · " + (modelData.daysLeft <= 0 ? "deleted on next clean-up" : modelData.daysLeft + (modelData.daysLeft === 1 ? " day left" : " days left"))
                                + (modelData.originalPath !== "" ? " · " + modelData.originalPath : "")
                          color: ThemeBridge.textDim
                          font.pixelSize: 11
                          elide: Text.ElideMiddle
                        }
                      }
                      RButton {
                        small: true
                        text: "Restore"
                        enabled: !LibraryModel.fileBusy && root.trashToken === ""
                        onClicked: {
                          const token = root.makeFileToken("restore")
                          root.trashToken = token
                          root.trashPendingName = modelData.name
                          const problem = LibraryModel.restoreTrashAsync(modelData.id, token)
                          if (problem !== "") {
                            root.trashToken = ""
                            root.trashPendingName = ""
                            trashTab.message = problem
                            LibraryModel.showStatus(problem)
                          }
                        }
                      }
                    }
                  }
                }
              }
            }

            // ===== Backup =====
            ColumnLayout {
              id: backupTab
              visible: root.tab === "backup"
              Layout.fillWidth: true
              spacing: 20

              property string message: ""
              property bool messageIsError: false
              property bool working: false

              SettingsCard {
                title: "Back up your library"
                note: "Saves your whole library (items, covers and settings) into a new folder you choose, e.g. on a USB drive or in a cloud-synced folder. Your actual games, videos and comics are not copied, only the library that organizes them."
                RButton {
                  primary: true
                  icon: "save"
                  text: "Create backup…"
                  enabled: LibraryModel.backup.available && !backupTab.working
                  onClicked: backupDestinationDialog.open()
                }
                Note { visible: !LibraryModel.backup.available; text: "The sample library is shown, so there is nothing to back up yet." }
              }
              SettingsCard {
                title: "Restore from a backup"
                note: "Choose a backup folder made earlier. Your current library is kept safe in the backups folder first, so a restore can always be undone."
                RButton { icon: "folder"; text: "Restore…"; onClicked: restoreSourceDialog.open() }
              }
              SettingsCard {
                title: "Automatic backups"
                ToggleRow {
                  name: "Back up when the app starts"
                  note: "Keeps the newest 5 backups, at most one per day."
                        + (LibraryModel.backup.lastAutoBackupText !== "" ? " Latest: " + LibraryModel.backup.lastAutoBackupText + "." : " None made yet.")
                  checked: SettingsBridge.autoBackup
                  onToggled: (value) => SettingsBridge.autoBackup = value
                }
                Label { text: "Backups folder"; Layout.topMargin: 4 }
                PathText { text: LibraryModel.backup.backupsFolder; color: ThemeBridge.textDim; font.pixelSize: 12 }
              }

              Text {
                Layout.fillWidth: true
                visible: backupTab.message !== ""
                text: backupTab.message
                color: backupTab.messageIsError ? "#ff6b6b" : ThemeBridge.textDim
                font.pixelSize: 12
                wrapMode: Text.WordWrap
              }

              FolderDialog {
                id: backupDestinationDialog
                title: "Choose where to save the backup (a new folder is created inside it)"
                onAccepted: {
                  backupTab.working = true
                  const text = LibraryModel.backup.createBackup(selectedFolder)
                  backupTab.message = text
                  backupTab.messageIsError = text.indexOf("ERROR:") === 0
                  backupTab.working = false
                }
              }
            }

            // ===== Downloads: the unfinished ones Rancha keeps so Download goes on from where it stopped =====
            ColumnLayout {
              id: downloadsTab
              visible: root.tab === "downloads"
              Layout.fillWidth: true
              spacing: 20
              property string message: ""
              // Nothing is removed while something downloads: its file is one of them.
              function going(j) { return !!j && ["downloading", "checking", "unpacking"].indexOf(j.stage) >= 0 }
              readonly property bool downloading: going(EmulatorDownloadsBridge.job) || going(RetroArchDownloadsBridge.job)
                  || (ToolDownloadsBridge.jobs || []).some(j => going(j))
              function size(bytes) {
                return bytes >= 1073741824 ? (bytes / 1073741824).toFixed(2) + " GB"
                     : bytes >= 1048576 ? Math.round(bytes / 1048576) + " MB"
                     : bytes > 0 ? Math.max(1, Math.round(bytes / 1024)) + " KB" : "0 MB"
              }
              onVisibleChanged: if (visible) { message = ""; DownloadCacheBridge.refresh() }
              SettingsCard {
                title: "Unfinished downloads"
                note: "When a download is cancelled or cut off, what came so far is kept. Press Download again and it goes on from there, on Linux and on Windows."
                Text {
                  Layout.fillWidth: true
                  text: DownloadCacheBridge.files === 0 ? "There are none now."
                      : DownloadCacheBridge.files + (DownloadCacheBridge.files === 1 ? " unfinished download, " : " unfinished downloads, ")
                        + downloadsTab.size(DownloadCacheBridge.bytes) + "."
                  color: ThemeBridge.text
                  font.pixelSize: 13
                  wrapMode: Text.WordWrap
                }
                RButton {
                  icon: "close"
                  text: "Remove unfinished downloads"
                  enabled: DownloadCacheBridge.files > 0 && !downloadsTab.downloading
                  onClicked: {
                    const removed = DownloadCacheBridge.clear()
                    downloadsTab.message = removed > 0 ? downloadsTab.size(removed) + " removed." : "Nothing was removed."
                  }
                }
                Note { visible: downloadsTab.downloading; text: "Something is downloading now. Wait for it, or cancel it, to remove these." }
                Note { visible: downloadsTab.message !== ""; text: downloadsTab.message }
              }
              SettingsCard {
                title: "Automatic clean-up"
                ToggleRow {
                  name: "Remove old unfinished downloads"
                  note: "When the app starts, the ones not touched for " + DownloadCacheBridge.oldDays + " days are removed."
                  checked: SettingsBridge.cleanOldDownloads
                  onToggled: (value) => SettingsBridge.cleanOldDownloads = value
                }
              }
            }

            // ===== About =====
            ColumnLayout {
              visible: root.tab === "about"
              Layout.fillWidth: true
              spacing: 20
              SettingsCard {
                title: "About Rancha"
                RowLayout {
                  Layout.fillWidth: true
                  spacing: 26
                  RanchaIcon {
                    size: 164
                    Layout.preferredWidth: 164
                    Layout.preferredHeight: 164
                    Layout.alignment: Qt.AlignVCenter
                  }
                  ColumnLayout {
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignVCenter
                    spacing: 7
                    Text {
                      Layout.fillWidth: true
                      text: "Rancha"
                      color: ThemeBridge.text
                      font.family: ThemeBridge.fontBold
                      font.weight: Font.Bold
                      font.pixelSize: 25
                    }
                    Text {
                      Layout.fillWidth: true
                      text: "Version " + CoreInfo.version
                      color: ThemeBridge.textDim
                      font.pixelSize: 14
                    }
                    Text {
                      Layout.fillWidth: true
                      text: "Your personal library and launcher for games, comics, music and video."
                      color: ThemeBridge.textDim
                      font.pixelSize: 13
                      lineHeight: 1.35
                      wrapMode: Text.WordWrap
                    }
                  }
                }
              }
              SettingsCard {
                title: "Updates"
                note: !UpdateBridge.updatesSupported
                      ? (UpdateBridge.backupCopy
                         ? "You are running the kept backup copy of a previous version. Update checks are disabled for backup copies; open the installed Rancha to get updates."
                         : "Update checks run only in the installed release build (the Linux AppImage or the Windows release), not in development builds.")
                      : "Rancha checks GitHub for a newer version when it starts and every 24 hours while it is open. When one is found, Rancha tells you; clicking Download update downloads and installs the matching build for this system after a restart. One backup of the previous version is kept."
                RowLayout {
                  spacing: 10
                  RButton {
                    text: UpdateBridge.checking ? "Checking…" : "Check now"
                    enabled: UpdateBridge.updatesSupported && !UpdateBridge.backupCopy && !UpdateBridge.checking
                             && !UpdateBridge.downloading && !UpdateBridge.installing && !UpdateBridge.updateReady
                    onClicked: UpdateBridge.checkNow()
                  }
                  RButton {
                    text: "View releases"
                    onClicked: UpdateBridge.openReleasesPage()
                  }
                }
                ColumnLayout {
                  Layout.fillWidth: true
                  spacing: 8
                  visible: UpdateBridge.status === "failed" || UpdateBridge.status === "upToDate"
                           || UpdateBridge.status === "available" || UpdateBridge.status === "downloading"
                           || UpdateBridge.status === "installing" || UpdateBridge.status === "ready"
                  RowLayout {
                    Layout.fillWidth: true
                    spacing: 10
                    visible: UpdateBridge.status === "failed"
                    Text {
                      Layout.fillWidth: true
                      text: UpdateBridge.errorMessage !== "" ? UpdateBridge.errorMessage : "Update check failed."
                      color: "#ff6b6b"
                      font.pixelSize: 13
                      wrapMode: Text.WordWrap
                    }
                    RButton {
                      visible: UpdateBridge.updateAvailable
                      primary: true
                      text: root.updateHasPartial ? "Resume download" : "Try again"
                      onClicked: UpdateBridge.downloadUpdate()
                    }
                  }
                  Text {
                    Layout.fillWidth: true
                    visible: UpdateBridge.status === "failed" && UpdateBridge.updateAvailable && root.updateHasPartial
                    text: root.updateBytes(UpdateBridge.receivedBytes) + " of "
                          + root.updateBytes(UpdateBridge.totalBytes) + " downloaded — Resume continues from here."
                    color: ThemeBridge.textDim
                    font.pixelSize: 12
                    wrapMode: Text.WordWrap
                  }
                  RowLayout {
                    Layout.fillWidth: true
                    spacing: 10
                    visible: UpdateBridge.status === "available"
                    ColumnLayout {
                      Layout.fillWidth: true
                      spacing: 4
                      Text {
                        Layout.fillWidth: true
                        text: "Version " + UpdateBridge.latestVersion + " is available."
                        color: ThemeBridge.tint
                        font.pixelSize: 13
                        wrapMode: Text.WordWrap
                      }
                      Text {
                        Layout.fillWidth: true
                        visible: UpdateBridge.updateSize > 0
                        text: "Download size: " + root.updateBytes(UpdateBridge.updateSize)
                        color: ThemeBridge.textDim
                        font.pixelSize: 12
                      }
                      Text {
                        Layout.fillWidth: true
                        visible: root.updateHasPartial
                        text: root.updateBytes(UpdateBridge.receivedBytes) + " of "
                              + root.updateBytes(UpdateBridge.totalBytes) + " already downloaded ("
                              + Math.round(UpdateBridge.downloadProgress * 100)
                              + "%). Resume continues from here."
                        color: ThemeBridge.textDim
                        font.pixelSize: 12
                        wrapMode: Text.WordWrap
                      }
                    }
                    RButton {
                      primary: true
                      text: root.updateHasPartial ? "Resume download" : "Download update"
                      onClicked: UpdateBridge.downloadUpdate()
                    }
                  }
                  Text {
                    Layout.fillWidth: true
                    visible: UpdateBridge.status === "available" && UpdateBridge.errorMessage !== ""
                    text: UpdateBridge.errorMessage
                    color: "#ff6b6b"
                    font.pixelSize: 13
                    wrapMode: Text.WordWrap
                  }
                  Text {
                    Layout.fillWidth: true
                    visible: UpdateBridge.status === "upToDate"
                    text: "The latest released version is installed."
                    color: "#3fb950"
                    font.pixelSize: 13
                    wrapMode: Text.WordWrap
                  }
                  ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 6
                    visible: UpdateBridge.status === "downloading"
                    RProgressBar {
                      id: aboutDownloadProgress
                      Layout.fillWidth: true
                      Layout.preferredHeight: 8
                      from: 0
                      to: 1
                      value: UpdateBridge.downloadProgress
                      background: Rectangle {
                        implicitHeight: 8
                        radius: 4
                        color: ThemeBridge.isDark ? Qt.rgba(1, 1, 1, 0.1) : Qt.rgba(0, 0, 0, 0.08)
                      }
                      contentItem: Item {
                        implicitHeight: 8
                        Rectangle {
                          width: parent.width * aboutDownloadProgress.visualPosition
                          height: parent.height
                          radius: 4
                          color: ThemeBridge.tint
                        }
                      }
                    }
                    RowLayout {
                      Layout.fillWidth: true
                      spacing: 10
                      Text {
                        Layout.fillWidth: true
                        text: UpdateBridge.retrying
                              ? "Connection interrupted — retrying in " + UpdateBridge.retrySecondsLeft
                                + " s (" + UpdateBridge.retryCount + "/" + UpdateBridge.retryLimit + ")…"
                              : (UpdateBridge.totalBytes > 0
                                 ? "Downloading Rancha " + UpdateBridge.latestVersion + "… "
                                   + Math.round(UpdateBridge.downloadProgress * 100) + "%"
                                 : "Downloading Rancha " + UpdateBridge.latestVersion + "…")
                        color: ThemeBridge.tint
                        font.pixelSize: 13
                        wrapMode: Text.WordWrap
                      }
                      RButton { text: "Cancel"; onClicked: UpdateBridge.cancelDownload() }
                    }
                    Text {
                      Layout.fillWidth: true
                      visible: UpdateBridge.status === "downloading" && UpdateBridge.totalBytes > 0
                      text: root.updateBytes(UpdateBridge.receivedBytes) + " of "
                            + root.updateBytes(UpdateBridge.totalBytes) + " downloaded"
                      color: ThemeBridge.textDim
                      font.pixelSize: 12
                    }
                    Text {
                      Layout.fillWidth: true
                      visible: !UpdateBridge.retrying && UpdateBridge.bytesPerSecond > 0
                      text: "Average speed: " + root.updateBytes(UpdateBridge.bytesPerSecond) + "/s"
                            + (root.updateEta() !== "" ? " · " + root.updateEta() : "")
                      color: ThemeBridge.textDim
                      font.pixelSize: 12
                    }
                  }
                  Text {
                    Layout.fillWidth: true
                    visible: UpdateBridge.status === "installing"
                    text: "Installing Rancha " + UpdateBridge.latestVersion + "… Please wait."
                    color: ThemeBridge.tint
                    font.pixelSize: 13
                    wrapMode: Text.WordWrap
                  }
                  Text {
                    Layout.fillWidth: true
                    visible: UpdateBridge.status === "ready"
                    text: "Rancha " + UpdateBridge.latestVersion + " has been downloaded and is waiting for a restart to apply it. Update checks are paused until you restart."
                    color: "#3fb950"
                    font.pixelSize: 13
                    wrapMode: Text.WordWrap
                  }
                  RButton {
                    visible: UpdateBridge.status === "ready"
                    primary: true
                    enabled: false
                    text: "Update downloaded — restart Rancha to apply"
                  }
                }
                Text {
                  Layout.fillWidth: true
                  visible: UpdateBridge.backupPath !== ""
                  text: "A backup of the previous version is kept at: " + UpdateBridge.backupPath
                  color: ThemeBridge.textDim
                  font.pixelSize: 12
                  wrapMode: Text.WordWrap
                }
                ToggleRow {
                  name: "Check for updates automatically"
                  note: "Ask GitHub for the newest release every 24 hours (and at start). When one is found, Rancha tells you and waits for you to click Download update; checks pause while an update is waiting for a restart."
                  checked: SettingsBridge.updateAutoCheck
                  enabled: UpdateBridge.updatesSupported && !UpdateBridge.backupCopy
                           && !UpdateBridge.downloading && !UpdateBridge.installing && !UpdateBridge.updateReady
                  onToggled: (value) => SettingsBridge.updateAutoCheck = value
                }
              }
              SettingsCard {
                title: "Uninstall"
                note: UninstallBridge.backupCopy
                      ? "You are running the kept backup copy of a previous version. Open the installed Rancha and use its Uninstall button to remove Rancha."
                      : (!UninstallBridge.supported
                         ? "Uninstall is available in the installed release build (the Linux AppImage or the Windows release), not in development builds."
                         : "Remove Rancha from this computer. Only the program, its launcher/backup and temporary update files are removed. Your games, manga, music, videos, saves, library and settings are NOT touched.")
                RowLayout {
                  spacing: 10
                  RButton {
                    danger: true
                    text: UninstallBridge.busy ? "Uninstalling…" : "Uninstall Rancha…"
                    enabled: UninstallBridge.supported && !UninstallBridge.busy
                             && !UpdateBridge.downloading && !UpdateBridge.installing && !UpdateBridge.updateReady
                    onClicked: {
                      UninstallBridge.resetError()
                      uninstallConfirm.open()
                    }
                  }
                }
              }
              SettingsCard {
                title: "Credits and licenses"
                note: "Rancha uses open-source software (Qt, libmpv, FFmpeg, TagLib, libarchive, zlib, SQLite, nlohmann/json and optional SDL2), fonts (Poppins and Inter, SIL Open Font License 1.1) and icons whose authors are credited in THIRD_PARTY_NOTICES.md, included beside the program. Online services (TMDB, AniList, TVmaze, SteamGridDB, SubDL and others) belong to their respective owners and are not affiliated with Rancha."
              }
              SettingsCard {
                title: "Your data"
                note: "Your library is saved here automatically after every change."
                PathText { text: CoreInfo.dataFolder }
              }
            }

            Item { Layout.preferredHeight: 24 }
          }
        }
      }
    }

    // The window has no frame, so the edges keep resizing it while Settings covers it.
    ResizeEdges { anchors.fill: parent; z: 100 }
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
    width: 400
    padding: 20
    background: Rectangle { radius: ThemeBridge.radius; color: ThemeBridge.surface; border.color: ThemeBridge.border; SurfaceGloss {} }
    Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.45) }
    contentItem: ColumnLayout {
      spacing: 14
      Text { id: restoreError; Layout.fillWidth: true; color: ThemeBridge.text; wrapMode: Text.WordWrap; font.pixelSize: 13 }
      RButton { Layout.alignment: Qt.AlignRight; primary: true; text: "OK"; onClicked: restoreErrorPopup.close() }
    }
  }

  Popup {
    id: uninstallConfirm
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape
    anchors.centerIn: Overlay.overlay
    width: Math.min(500, Overlay.overlay ? Overlay.overlay.width - 40 : 500)
    padding: 22
    background: Rectangle { radius: ThemeBridge.radius; color: ThemeBridge.surface; border.color: ThemeBridge.border; SurfaceGloss {} }
    Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.45) }
    contentItem: ColumnLayout {
      spacing: 12
      Text {
        text: "Uninstall Rancha?"
        color: ThemeBridge.text
        font.family: ThemeBridge.fontBold
        font.weight: Font.Bold
        font.pixelSize: 17
      }
      Text {
        Layout.fillWidth: true
        color: ThemeBridge.text
        font.pixelSize: 13
        wrapMode: Text.WordWrap
        text: "Rancha will close and its installed program will be removed from this computer. This also removes the backup copy of the previous version, the Start Menu / applications-list launcher and temporary update files."
      }
      Text {
        Layout.fillWidth: true
        color: ThemeBridge.text
        font.pixelSize: 13
        font.weight: Font.DemiBold
        wrapMode: Text.WordWrap
        text: "Your personal files are not touched. Games, manga, music, videos, saves, covers, your library and settings stay exactly where they are."
      }
      Text {
        Layout.fillWidth: true
        color: ThemeBridge.textDim
        font.pixelSize: 12
        lineHeight: 1.3
        wrapMode: Text.WrapAnywhere
        text: "Program: " + UninstallBridge.installPath
              + (UninstallBridge.backupPath !== "" ? "\nBackup: " + UninstallBridge.backupPath : "")
              + (UninstallBridge.dataPath !== "" ? "\nKept: " + UninstallBridge.dataPath : "")
      }
      Text {
        Layout.fillWidth: true
        visible: UninstallBridge.errorMessage !== ""
        text: UninstallBridge.errorMessage
        color: "#ff6b6b"
        font.pixelSize: 13
        wrapMode: Text.WordWrap
      }
      RowLayout {
        Layout.fillWidth: true
        Layout.topMargin: 4
        spacing: 8
        Item { Layout.fillWidth: true }
        RButton {
          text: "Cancel"
          enabled: !UninstallBridge.busy
          onClicked: uninstallConfirm.close()
        }
        RButton {
          danger: true
          text: UninstallBridge.busy ? "Uninstalling…" : "Uninstall Rancha"
          enabled: !UninstallBridge.busy
          onClicked: {
            if (UninstallBridge.uninstall()) uninstallConfirm.close()
          }
        }
      }
    }
  }

  Popup {
    id: restoreConfirm
    modal: true
    focus: true
    anchors.centerIn: Overlay.overlay
    width: 460
    padding: 22
    property var info: ({})
    background: Rectangle { radius: ThemeBridge.radius; color: ThemeBridge.surface; border.color: ThemeBridge.border; SurfaceGloss {} }
    Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.45) }
    contentItem: ColumnLayout {
      spacing: 10
      Text { text: "Restore this backup?"; color: ThemeBridge.text; font.family: ThemeBridge.fontBold; font.weight: Font.Bold; font.pixelSize: 17 }
      Text {
        Layout.fillWidth: true
        color: ThemeBridge.text
        font.pixelSize: 13
        wrapMode: Text.WordWrap
        text: (restoreConfirm.info.items !== undefined ? restoreConfirm.info.items + " items" : "")
              + (restoreConfirm.info.createdAt ? " · made " + restoreConfirm.info.createdAt : "")
      }
      Text { Layout.fillWidth: true; color: ThemeBridge.textDim; font.pixelSize: 12; wrapMode: Text.WrapAnywhere; text: restoreConfirm.info.folder || "" }
      Text {
        Layout.fillWidth: true
        color: ThemeBridge.text
        font.pixelSize: 13
        wrapMode: Text.WordWrap
        text: "Your current library will be replaced by this backup, and the app will close. A copy of your current library is kept in the backups folder, so nothing is lost. Start Rancha again afterwards."
      }
      RowLayout {
        Layout.fillWidth: true
        Layout.topMargin: 6
        spacing: 8
        Item { Layout.fillWidth: true }
        RButton { text: "Cancel"; onClicked: restoreConfirm.close() }
        RButton {
          danger: true
          text: "Restore and close"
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
