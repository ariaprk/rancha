import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Rancha

// The top bar: Add, search, tag filter, sort and the layout control (which also holds card size).
// Q5: search (Ctrl+K, Esc clears), "only here / everywhere" and the tag filter work.
// Q4: Add opens a small menu; "Add a folder…" works (adding one item comes with the item editor).
Rectangle {
  id: root
  property string viewMode: "covers"
  property real cardWidth: 170
  // On Home and on the Music page the library's sort and layout controls do not apply, so they hide
  // and the search field takes their room. (The Music page has its own layout; Home is the spotlight page.)
  // Music's Add menu gets the music items (playlist, songs, folder).
  property bool musicMode: false
  // The mini player pill (when on) sits left of the window buttons; the search gives up some of its width for it.
  property bool miniPlayerOn: false
  signal viewModeSelected(string mode)
  function pickView(mode: string) {
    if (root.viewMode !== mode) SoundBridge.play("tap")
    root.viewModeSelected(mode)
  }
  signal cardWidthSelected(real value)
  signal addFolderClicked
  signal addFilesClicked
  signal createClicked(string kind, bool rom)

  // This bar IS the top of the window (title bar and toolbar in one, 48 px, like the Electron app): no frame of
  // the system, our own window buttons at the right end, and no line under it.
  implicitHeight: 56
  // A soft band of its own (a little darker than the page, fading out below, no hard line), so it reads as the top
  // of the window and still belongs to the page.
  color: ThemeBridge.topBarColor
  Behavior on color { ColorAnimation { duration: ThemeBridge.medMs } }
  Rectangle {
    anchors.top: parent.bottom
    anchors.left: parent.left
    anchors.right: parent.right
    height: 8
    gradient: Gradient {
      GradientStop { position: 0.0; color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, ThemeBridge.isDark ? 0.07 : 0.05) }
      GradientStop { position: 1.0; color: "transparent" }
    }
  }

  DragArea { anchors.fill: parent }  // empty parts move the window; double-click maximizes

  readonly property var sortNames: ({
    "custom": "Custom order", "name": "Name A-Z", "nameDesc": "Name Z-A", "added": "Newest added",
    "addedOld": "Oldest added", "opened": "Recently opened", "type": "Type"
  })

  // The Add menu fits where you are: Home gets collections and the bulk adds, each built-in section only its own
  // kind of item (and the bulk adds), Favorites / Recent / All items / search get no Add button at all.
  // addSection = the top-level folder the open folder is in ("" = Home); a folder the user made at the top shows
  // the full menu, as before.
  readonly property bool addVisible: LibraryModel.viewType === "folder" && !LibraryModel.flat
  readonly property string addSection: {
    const crumbs = LibraryModel.breadcrumb
    return LibraryModel.viewType === "folder" && crumbs.length > 0 ? String(crumbs[0].id) : ""
  }
  readonly property var addMenus: ({
    "": ["collection", "files", "folder"],
    // every section can hold its own collections too (Games > Racing, Video > Series...)
    "games": ["collection", "pc", "rom", "files", "folder", "steam"],
    "apps": ["collection", "pc", "files", "folder"],
    "video": ["collection", "video", "files", "folder"],
    "music": ["musicPlaylist", "collection", "audio", "files", "folder"],
    "reading": ["collection", "readable", "files", "folder"]
  })
  readonly property var addShown: addMenus[addSection]
                                  ?? ["collection", "pc", "rom", "video", "readable", "audio", "files", "folder", "steam"]
  function adds(what) { return addShown.indexOf(what) >= 0 }
  readonly property bool addsOne: ["collection", "pc", "rom", "video", "readable", "audio"].some(k => adds(k))

  RowLayout {
    anchors.fill: parent
    anchors.leftMargin: 20
    anchors.rightMargin: 8
    spacing: 10

    Rectangle {  // Add (hidden where nothing can be added)
      visible: root.addVisible
      implicitWidth: addRow.implicitWidth + 30
      implicitHeight: 38
      radius: 12
      // "a clear, fresh green button (the one thing that always stands out)": the same in every theme
      gradient: Gradient {
        GradientStop { position: 0.0; color: "#2fd37a" }
        GradientStop { position: 1.0; color: "#14a455" }
      }
      scale: addArea.containsMouse ? 1.03 : 1.0
      Behavior on scale { NumberAnimation { duration: ThemeBridge.fastMs } }
      Row {
        id: addRow
        anchors.centerIn: parent
        spacing: 6
        Icon {
          anchors.verticalCenter: parent.verticalCenter; name: "plus"; size: 18; lineWidth: 2.8; color: "white"
          rotation: addArea.containsMouse ? 90 : 0
          Behavior on rotation { NumberAnimation { duration: ThemeBridge.medMs; easing.type: Easing.OutBack } }
        }
        Text { anchors.verticalCenter: parent.verticalCenter; text: "Add"; color: "white"; font.family: ThemeBridge.fontBold; font.weight: Font.Bold; font.pixelSize: 15 }
      }
      MouseArea { id: addArea; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: addMenu.popup(0, parent.height + 4) }
      RMenu {
        id: addMenu
        // Only what fits the open section (see addShown); a hidden row takes no room in the menu.
        // Music: the old three buttons beside the playlist tabs live here now.
        RMenuItem {
          text: "New playlist…"
          visible: root.adds("musicPlaylist")
          height: visible ? implicitHeight : 0
          onTriggered: PlaylistModel.select(PlaylistModel.create(""))
        }
        RMenuItem { text: "New collection…"; visible: root.adds("collection"); height: visible ? implicitHeight : 0; enabled: LibraryModel.canAdd; onTriggered: root.createClicked("collection", false) }
        RMenuItem {
          text: root.addSection === "games" ? "PC game…" : root.addSection === "apps" ? "App…" : "PC game or app…"
          visible: root.adds("pc"); height: visible ? implicitHeight : 0; enabled: LibraryModel.canAdd; onTriggered: root.createClicked("launchable", false)
        }
        RMenuItem { text: "Console game (ROM)…"; visible: root.adds("rom"); height: visible ? implicitHeight : 0; enabled: LibraryModel.canAdd; onTriggered: root.createClicked("launchable", true) }
        RMenuItem { text: "Video…"; visible: root.adds("video"); height: visible ? implicitHeight : 0; enabled: LibraryModel.canAdd; onTriggered: root.createClicked("video", false) }
        RMenuItem { text: "Comic, manga or PDF…"; visible: root.adds("readable"); height: visible ? implicitHeight : 0; enabled: LibraryModel.canAdd; onTriggered: root.createClicked("readable", false) }
        RMenuItem { text: "Music file…"; visible: root.adds("audio"); height: visible ? implicitHeight : 0; enabled: LibraryModel.canAdd; onTriggered: root.createClicked("audio", false) }
        RMenuSeparator { visible: root.addsOne && root.adds("files"); height: visible ? implicitHeight : 0 }
        RMenuItem { text: root.addSection === "music" ? "Add songs…" : "Add several files at once…"; visible: root.adds("files"); height: visible ? implicitHeight : 0; enabled: LibraryModel.canAdd; onTriggered: root.addFilesClicked() }
        RMenuItem { text: root.addSection === "music" ? "Add a folder…" : "Add a whole folder…"; visible: root.adds("folder"); height: visible ? implicitHeight : 0; enabled: LibraryModel.canAdd; onTriggered: root.addFolderClicked() }
        RMenuSeparator { visible: root.adds("steam"); height: visible ? implicitHeight : 0 }
        RMenuItem { text: "Steam games…"; visible: root.adds("steam"); height: visible ? implicitHeight : 0; enabled: LibraryModel.canAdd; onTriggered: LibraryModel.steamImport.start() }
        RMenuItem {
          text: "Heroic / Lutris games…"
          visible: root.adds("steam") && GamingBridge.available
          height: visible ? implicitHeight : 0
          enabled: LibraryModel.canAdd
          onTriggered: storeImport.openScan()
        }
      }
    }

    Rectangle {  // search
      Layout.fillWidth: true
      // on the Music page the card size, sort and view buttons are hidden, so the search stretches into that room
      Layout.maximumWidth: root.musicMode ? 100000 : (root.miniPlayerOn ? 280 : 440)
      Layout.minimumWidth: root.miniPlayerOn ? 110 : 140
      implicitHeight: 32
      radius: 16
      // frosted glass in every theme; clicking it does not change its color (as in Electron). No real blur yet.
      gradient: Gradient {
        GradientStop { position: 0.0; color: ThemeBridge.isDark ? Qt.rgba(1, 1, 1, 0.16) : Qt.rgba(1, 1, 1, 0.82) }
        GradientStop { position: 1.0; color: ThemeBridge.isDark ? Qt.rgba(1, 1, 1, 0.05) : Qt.rgba(1, 1, 1, 0.55) }
      }
      border.width: 1
      border.color: ThemeBridge.isDark ? Qt.rgba(1, 1, 1, 0.22) : Qt.rgba(1, 1, 1, 0.95)
      Icon { id: searchIcon; x: 12; anchors.verticalCenter: parent.verticalCenter; name: "search"; size: 18; color: ThemeBridge.textDim }
      TextField {
        id: searchField
        anchors.left: searchIcon.right
        anchors.leftMargin: 6
        anchors.right: parent.right
        anchors.rightMargin: 10
        anchors.verticalCenter: parent.verticalCenter
        placeholderText: "Search everything  (Ctrl+K)"
        placeholderTextColor: ThemeBridge.textDim
        color: ThemeBridge.text
        font.pixelSize: 14
        background: null
        // The model clears the search when another place opens; typing sends every change to the model.
        text: LibraryModel.query
        onTextEdited: LibraryModel.query = text
        Keys.onEscapePressed: { LibraryModel.query = ""; focus = false }
      }
      Shortcut { sequence: "Ctrl+K"; onActivated: { searchField.forceActiveFocus(); searchField.selectAll() } }
    }

    Rectangle {  // search only inside the open folder, or everywhere (shown while searching in a folder)
      readonly property bool inFolder: LibraryModel.viewType === "folder" && LibraryModel.currentId !== ""
      visible: inFolder && LibraryModel.query.trim() !== ""
      implicitWidth: hereText.implicitWidth + 24
      implicitHeight: 32
      radius: 16
      color: LibraryModel.searchHere ? Qt.rgba(ThemeBridge.accentColor.r, ThemeBridge.accentColor.g, ThemeBridge.accentColor.b, 0.25)
                                     : Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.07)
      Text {
        id: hereText
        anchors.centerIn: parent
        text: LibraryModel.searchHere ? "Only here" : "Everywhere"
        color: LibraryModel.searchHere ? ThemeBridge.text : ThemeBridge.textDim
        font.pixelSize: 13
      }
      MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { SoundBridge.play("tap"); LibraryModel.searchHere = !LibraryModel.searchHere } }
    }

    Rectangle {  // tag filter: an item must have every chosen tag
      implicitWidth: tagRow.implicitWidth + 28
      implicitHeight: 32
      radius: ThemeBridge.radiusSmall
      readonly property int chosen: LibraryModel.selectedTags.length
      color: chosen > 0 ? Qt.rgba(ThemeBridge.accentColor.r, ThemeBridge.accentColor.g, ThemeBridge.accentColor.b, 0.25)
                        : Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, tagArea.containsMouse ? 0.12 : 0.07)
      visible: root.width > 900 && !root.musicMode
      Row {
        id: tagRow
        anchors.centerIn: parent
        spacing: 8
        Text {
          anchors.verticalCenter: parent.verticalCenter
          text: LibraryModel.allTags.length === 0 ? "No tags yet"
                : parent.parent.chosen === 0 ? "Tags"
                : parent.parent.chosen === 1 ? LibraryModel.selectedTags[0]
                : parent.parent.chosen + " tags"
          color: parent.parent.chosen > 0 ? ThemeBridge.text : ThemeBridge.textDim
          font.pixelSize: 14
        }
        Icon { anchors.verticalCenter: parent.verticalCenter; name: "chevDown"; size: 14; color: ThemeBridge.textDim }
      }
      MouseArea {
        id: tagArea
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        enabled: LibraryModel.allTags.length > 0
        onClicked: tagMenu.popup()
      }
      RMenu {
        id: tagMenu
        Instantiator {
          model: LibraryModel.allTags
          delegate: RMenuItem {
            required property var modelData
            // not "checkable": a click would replace the binding below
            showCheck: true
            on: LibraryModel.selectedTags.indexOf(modelData.tag) >= 0
            text: modelData.tag
            hint: String(modelData.count)
            onTriggered: LibraryModel.toggleTag(modelData.tag)
          }
          onObjectAdded: (index, object) => tagMenu.insertItem(index, object)
          onObjectRemoved: (index, object) => tagMenu.removeItem(object)
        }
        RMenuSeparator {}
        RMenuItem { text: "Clear tags"; enabled: LibraryModel.selectedTags.length > 0; onTriggered: LibraryModel.clearTags() }
      }
    }

    Item { Layout.fillWidth: true; visible: !root.musicMode }

    Rectangle {  // sort
      visible: !root.musicMode
      implicitWidth: sortRow.implicitWidth + 24
      implicitHeight: 34
      radius: 10
      color: sortArea.containsMouse ? Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.12)
                                    : Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.06)
      border.width: 1
      border.color: ThemeBridge.border
      Behavior on color { ColorAnimation { duration: ThemeBridge.fastMs } }
      Row {
        id: sortRow
        anchors.centerIn: parent
        spacing: 7
        Icon { anchors.verticalCenter: parent.verticalCenter; name: "sort"; size: 16; lineWidth: 1.9; color: ThemeBridge.textDim }
        Text { anchors.verticalCenter: parent.verticalCenter; text: "Sort: " + root.sortNames[LibraryModel.sortMode]; color: ThemeBridge.text; font.family: ThemeBridge.fontMedium; font.weight: Font.Medium; font.pixelSize: 13 }
        Icon { anchors.verticalCenter: parent.verticalCenter; name: "chevDown"; size: 13; color: ThemeBridge.textDim }
      }
      MouseArea { id: sortArea; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: sortMenu.popup() }
      RToolTip { shown: sortArea.containsMouse && !sortMenu.opened; text: "Change the order of items in this folder"; delay: 600 }
      RMenu {
        id: sortMenu
        RMenuItem { text: "Custom order"; showCheck: true; on: LibraryModel.sortMode === "custom"; onTriggered: LibraryModel.sortMode = "custom" }
        RMenuItem { text: "Name A-Z"; showCheck: true; on: LibraryModel.sortMode === "name"; onTriggered: LibraryModel.sortMode = "name" }
        RMenuItem { text: "Name Z-A"; showCheck: true; on: LibraryModel.sortMode === "nameDesc"; onTriggered: LibraryModel.sortMode = "nameDesc" }
        RMenuItem { text: "Newest added"; showCheck: true; on: LibraryModel.sortMode === "added"; onTriggered: LibraryModel.sortMode = "added" }
        RMenuItem { text: "Oldest added"; showCheck: true; on: LibraryModel.sortMode === "addedOld"; onTriggered: LibraryModel.sortMode = "addedOld" }
        RMenuItem { text: "Recently opened"; showCheck: true; on: LibraryModel.sortMode === "opened"; onTriggered: LibraryModel.sortMode = "opened" }
        RMenuItem { text: "Type"; showCheck: true; on: LibraryModel.sortMode === "type"; onTriggered: LibraryModel.sortMode = "type" }
      }
    }

    ViewSwitcher {  // labelled layout button with previews and card size
      visible: !root.musicMode
      viewMode: root.viewMode
      cardWidth: root.cardWidth
      onPicked: mode => root.pickView(mode)
      onCardWidthSelected: value => root.cardWidthSelected(value)
    }

    MiniPlayer { open: root.miniPlayerOn; Layout.alignment: Qt.AlignVCenter; Layout.leftMargin: 2 }
    WindowControls { Layout.leftMargin: root.miniPlayerOn ? 4 : 10 }
  }

  StoreImportDialog { id: storeImport }
}
