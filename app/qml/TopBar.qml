import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Shapes
import Rancha

// The full-width top bar: Home (over the sidebar column), back / forward, the breadcrumb, search, tag filter,
// sort, layout control, Add, the mini player and the window buttons. One layout for both themes; the colors follow
// the active palette.
Rectangle {
  id: root
  property string viewMode: "covers"
  property real cardWidth: 170
  // On Home and on the Music page the library's sort and layout controls do not apply, so they hide.
  property bool musicMode: false
  // On the Music page with the player hidden the songs are shown as a library, so the layout switcher comes back.
  property bool musicLibraryMode: false
  // The mini player pill (when on) sits left of the window buttons; the search gives up some of its width for it.
  property bool miniPlayerOn: false
  property bool homeMode: false
  property int shownCount: 0
  property var dragState: null
  property real sidebarWidth: 250
  property bool sidebarExpanded: true
  // 0 = compact icon rail (78 px), 1 = full sidebar (250 px). Everything in the left column follows the animated
  // sidebarWidth, so the collapse/expand motion is one smooth resize with nothing jumping.
  readonly property real collapseProgress: Math.max(0, Math.min(1, (root.sidebarWidth - 78) / (250 - 78)))
  signal viewModeSelected(string mode)
  signal hiddenGamesClicked
  signal manageStoresClicked
  signal tagsManageRequested(string folderId)
  signal homeContextRequested(real x, real y)
  function pickView(mode: string) {
    if (root.viewMode !== mode) SoundBridge.play("tap")
    root.viewModeSelected(mode)
  }
  signal cardWidthSelected(real value)
  signal addFolderClicked
  signal addFilesClicked
  signal createClicked(string kind, bool rom)

  readonly property bool darkLook: ThemeBridge.isDark
  readonly property bool darkStyle: ThemeBridge.isDark && ThemeBridge.activePack === "rancha"
  // The aero look (Windows 7): the blue glass title bar is AeroTitleBar above this toolbar; this bar becomes the
  // pale glass toolbar under it, as in Windows 7 Explorer.
  readonly property bool aero: ThemeBridge.surfaceLook === "aero"
  readonly property color searchBg: darkLook ? "#1F1F1F" : "#FFFFFF"
  readonly property color searchFg: darkLook ? "#FFFFFF" : ThemeBridge.text
  readonly property color searchDim: darkLook ? "#999999" : ThemeBridge.textDim
  readonly property color searchHint: darkLook ? "#777777" : ThemeBridge.textDim
  readonly property color addInk: {
    const c = ThemeBridge.accentColor
    const luma = 0.299 * c.r + 0.587 * c.g + 0.114 * c.b
    return luma > 0.6 ? "#0b0d12" : "#ffffff"
  }
  function buttonBg(hovered) {
    if (root.darkLook) return hovered ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(1, 1, 1, 0.04)
    return hovered ? Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.12)
                   : Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.06)
  }

  implicitHeight: 60
  color: ThemeBridge.topBarColor
  Behavior on color { ColorAnimation { duration: ThemeBridge.medMs } }
  Rectangle {  // the aero look (Windows 7): the pale glass toolbar under the blue glass title bar
    anchors.fill: parent
    visible: root.aero
    gradient: Gradient {
      GradientStop { position: 0.0; color: "#fbfdff" }
      GradientStop { position: 0.45; color: "#eff6fd" }
      GradientStop { position: 1.0; color: "#ddeaf8" }
    }
  }
  Rectangle {  // aero: the bright top line of the toolbar glass
    visible: root.aero
    anchors { left: parent.left; right: parent.right; top: parent.top }
    height: 1
    color: "#ffffff"
  }
  Rectangle {  // aero: the blue line under the toolbar
    visible: root.aero
    anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
    height: 1
    color: "#8fb0d0"
  }
  Rectangle {  // the soft fade under the light bar
    visible: !root.darkLook
    anchors.top: parent.bottom
    anchors.left: parent.left
    anchors.right: parent.right
    height: 8
    gradient: Gradient {
      GradientStop { position: 0.0; color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.05) }
      GradientStop { position: 1.0; color: "transparent" }
    }
  }

  DragArea { anchors.fill: parent }  // empty parts move the window; double-click maximizes

  readonly property var sortNames: ({
    "custom": "Custom order", "name": "Name A-Z", "nameDesc": "Name Z-A", "added": "Newest added",
    "addedOld": "Oldest added", "opened": "Recently opened", "type": "Type",
    "played": "Most played", "store": "Store"
  })
  // The Games section (and the flat lists): where the store filter button is offered.
  readonly property bool gamesSection: {
    const crumbs = LibraryModel.breadcrumb
    return LibraryModel.viewType === "folder" && crumbs.length > 0 && String(crumbs[0].id) === "games"
  }
  // Video and Reading have their own per-folder tags (the Tags button), not genre filters.
  readonly property bool videoReadingSection: {
    const crumbs = LibraryModel.breadcrumb
    if (LibraryModel.viewType !== "folder" || crumbs.length === 0) return false
    const top = String(crumbs[0].id)
    return top === "video" || top === "reading"
  }
  readonly property string tagsFolderId: root.gamesSection ? "games" : LibraryModel.currentId
  readonly property bool showStoreFilter: !root.musicMode && (root.gamesSection || LibraryModel.availableStores.length > 0)
  readonly property string storeFilterName: {
    const f = LibraryModel.storeFilter
    if (f === "") return "All stores"
    if (f === "__manual__") return "Added by hand"
    return f
  }

  // The Add menu fits where you are: Home gets collections and the bulk adds, each built-in section only its own
  // kind of item (and the bulk adds), Favorites / Recent / All items / search get no Add button at all.
  readonly property bool addVisible: LibraryModel.viewType === "folder" && !LibraryModel.flat
  readonly property string addSection: {
    const crumbs = LibraryModel.breadcrumb
    return LibraryModel.viewType === "folder" && crumbs.length > 0 ? String(crumbs[0].id) : ""
  }
  readonly property var addMenus: ({
    "": ["collection", "files", "folder"],
    "games": ["collection", "pc", "rom", "files", "folder"],
    "apps": ["collection", "pc", "files", "folder"],
    "video": ["collection", "video", "files", "folder"],
    "music": ["musicPlaylist", "audio", "files", "folder"],
    "reading": ["collection", "readable", "files", "folder"]
  })
  readonly property var addShown: addMenus[addSection]
                                  ?? ["collection", "pc", "rom", "video", "readable", "audio", "files", "folder"]
  function adds(what) { return addShown.indexOf(what) >= 0 }
  readonly property bool addsOne: ["collection", "pc", "rom", "video", "readable", "audio"].some(k => adds(k))

  // Hit tests for drag-to-reorder (window coords): the Home entry in the left column and the breadcrumb path.
  function homeDropTargetAt(x, y) {
    const p = homeButton.mapFromItem(null, x, y)
    return p.x >= 0 && p.y >= 0 && p.x <= homeButton.width && p.y <= homeButton.height
           ? { id: "@home", item: homeButton } : null
  }
  function crumbTargetAt(x, y) {
    if (root.homeMode || root.width <= 1030) return null
    const here = LibraryModel.currentId === "" ? "@home" : LibraryModel.currentId
    const hit = (it) => {
      if (!it || !it.visible) return false
      const p = it.mapFromItem(null, x, y)
      return p.x >= 0 && p.y >= 0 && p.x <= it.width && p.y <= it.height
    }
    if (!LibraryModel.flat && hit(darkCrumbHome)) return here !== "@home" ? { id: "@home", item: darkCrumbHome } : null
    if (!LibraryModel.flat) {
      for (let i = 0; i < darkCrumbRepeater.count; ++i) {
        const crumb = darkCrumbRepeater.itemAt(i)
        if (hit(crumb) && crumb.crumbId !== here) return { id: crumb.crumbId, item: crumb }
      }
    }
    return null
  }

  // The top search is hidden on the Music page while the player is shown: the player has its own search box.
  readonly property bool searchShown: !(root.musicMode && !root.musicLibraryMode && !root.homeMode)
  readonly property string searchPlaceholder: (root.musicMode && !root.homeMode)
      ? "Search in musics" : LibraryModel.searchPlaceholder

  Shortcut {
    sequence: "Ctrl+K"
    enabled: root.searchShown
    onActivated: {
      searchField.forceActiveFocus()
      searchField.selectAll()
    }
  }

  // ---- Home, in the left column above the other sidebar entries
  Rectangle {
    id: homeButton
    x: 11 * root.collapseProgress
    width: 78 + 120 * root.collapseProgress
    height: 44
    anchors.verticalCenter: parent.verticalCenter
    clip: true
    radius: ThemeBridge.radiusSmall
    readonly property bool active: LibraryModel.viewType === "folder" && LibraryModel.currentId === ""
    readonly property bool dropHot: root.dragState !== null && root.dragState.sideHot === "@home"
    border.width: dropHot ? 2 : 0
    border.color: ThemeBridge.tint
    color: dropHot ? Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.28)
         : (homeArea.containsMouse
            ? Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, root.darkStyle ? 0.05 : 0.07)
            : "transparent")
    Behavior on color { ColorAnimation { duration: ThemeBridge.fastMs } }
    Item {
      id: homeIconBox
      x: 25 - 11 * root.collapseProgress
      anchors.verticalCenter: parent.verticalCenter
      width: 28
      height: 28
      Icon {
        anchors.centerIn: parent
        visible: !root.aero
        name: "home"
        size: 26
        lineWidth: 2.3
        color: root.darkStyle
               ? ThemeBridge.accentColor
               : ThemeBridge.iconTone === "white" || ThemeBridge.iconTone === "black" ? ThemeBridge.iconFrom : ThemeBridge.tint
        opacity: root.darkStyle ? (homeButton.active || homeArea.containsMouse ? 1.0 : 0.9)
                                : (homeButton.active || homeArea.containsMouse ? 1.0 : 0.8)
      }
      AeroIconBadge {  // the aero look: the Home entry gets the same glass tile as the sidebar entries
        anchors.centerIn: parent
        visible: root.aero
        active: homeButton.active
        Icon {
          anchors.centerIn: parent
          name: "home"
          size: 17
          color: "#ffffff"
          opacity: homeButton.active || homeArea.containsMouse ? 1.0 : 0.92
        }
      }
    }
    Text {
      anchors.left: homeIconBox.right
      anchors.leftMargin: 12
      anchors.verticalCenter: parent.verticalCenter
      text: "Home"
      color: root.darkStyle
             ? (homeButton.active ? "#ffffff" : homeArea.containsMouse ? "#BBBBBB" : "#999999")
             : (homeButton.active || homeArea.containsMouse ? ThemeBridge.text : ThemeBridge.textDim)
      Behavior on color { ColorAnimation { duration: ThemeBridge.fastMs } }
      opacity: root.sidebarExpanded ? 1 : 0
      Behavior on opacity { NumberAnimation { duration: ThemeBridge.fastMs } }
      renderType: Text.NativeRendering
      font.family: ThemeBridge.fontMedium
      font.weight: homeButton.active ? Font.Bold : Font.Medium
      font.pixelSize: 15
    }
    MouseArea {
      id: homeArea
      anchors.fill: parent
      hoverEnabled: true
      acceptedButtons: Qt.LeftButton | Qt.RightButton
      cursorShape: Qt.PointingHandCursor
      onClicked: (mouse) => {
        if (mouse.button === Qt.RightButton) {
          const p = homeButton.mapToItem(null, mouse.x, mouse.y)
          root.homeContextRequested(p.x, p.y)
          return
        }
        SoundBridge.play("tap")
        LibraryModel.open("")
      }
    }
  }

  // ---- collapse / expand the sidebar: the small chevron beside Home in the left column
  Rectangle {
    id: sidebarToggle
    x: 52 + 161 * root.collapseProgress
    width: 22 + 4 * root.collapseProgress
    height: width
    anchors.verticalCenter: parent.verticalCenter
    radius: ThemeBridge.radiusSmall
    z: 2
    color: toggleArea.containsMouse ? root.buttonBg(true) : "transparent"
    Behavior on color { ColorAnimation { duration: ThemeBridge.fastMs } }
    Accessible.role: Accessible.Button
    Accessible.name: root.sidebarExpanded ? "Collapse sidebar" : "Expand sidebar"
    Icon {
      anchors.centerIn: parent
      name: root.sidebarExpanded ? "chevL" : "chevR"
      size: 18
      lineWidth: 2.3
      color: root.darkStyle
             ? ThemeBridge.accentColor
             : ThemeBridge.iconTone === "white" || ThemeBridge.iconTone === "black" ? ThemeBridge.iconFrom : ThemeBridge.tint
      opacity: toggleArea.containsMouse ? 1.0 : 0.9
      Behavior on opacity { NumberAnimation { duration: ThemeBridge.fastMs } }
    }
    MouseArea {
      id: toggleArea
      anchors.fill: parent
      hoverEnabled: true
      cursorShape: Qt.PointingHandCursor
      onClicked: {
        SoundBridge.play("tap")
        SettingsBridge.sidebarCollapsed = !SettingsBridge.sidebarCollapsed
      }
    }
    RToolTip {
      shown: toggleArea.containsMouse
      text: root.sidebarExpanded ? "Collapse sidebar" : "Expand sidebar"
      delay: 600
    }
  }

  // ---- the rest of the bar, starting after the sidebar column
  RowLayout {
    id: mainRow
    anchors.left: parent.left
    anchors.leftMargin: root.sidebarWidth + 8
    anchors.right: parent.right
    anchors.rightMargin: 8
    anchors.top: parent.top
    anchors.bottom: parent.bottom
    spacing: 8

    Rectangle {  // back: 36x36, radius 8
      visible: !root.homeMode
      implicitWidth: 36
      implicitHeight: 36
      radius: ThemeBridge.radiusSmall
      color: root.buttonBg(backArea.containsMouse)
      opacity: LibraryModel.canGoBack ? 1 : (root.darkLook ? 0.35 : 0.4)
      Icon { anchors.centerIn: parent; name: "chevL"; size: 22; lineWidth: 2.4; color: ThemeBridge.text }
      MouseArea { id: backArea; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: LibraryModel.back() }
    }
    Rectangle {  // forward
      visible: !root.homeMode
      implicitWidth: 36
      implicitHeight: 36
      radius: ThemeBridge.radiusSmall
      color: root.buttonBg(forwardArea.containsMouse)
      opacity: LibraryModel.canGoForward ? 1 : (root.darkLook ? 0.35 : 0.4)
      Icon { anchors.centerIn: parent; name: "chevR"; size: 22; lineWidth: 2.4; color: ThemeBridge.text }
      MouseArea { id: forwardArea; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: LibraryModel.forward() }
    }

    // breadcrumb (elides and collapses when the bar gets narrow)
    RowLayout {
      visible: !root.homeMode && root.width > 1030
      spacing: 6
      Layout.maximumWidth: Math.max(80, Math.min(280, root.width - 990))
      Text {  // a flat list (search, tag filter, All items, Favorites, Recent) shows its title instead of the path
        visible: LibraryModel.flat
        Layout.fillWidth: true
        text: LibraryModel.title + "  •  " + root.shownCount + (root.shownCount === 1 ? " item" : " items")
        color: ThemeBridge.text
        font.family: ThemeBridge.fontBold
        font.weight: Font.Bold
        font.pixelSize: 16
        elide: Text.ElideRight
      }
      Text {
        id: darkCrumbHome
        visible: !LibraryModel.flat
        text: "Home"
        color: LibraryModel.currentId === "" ? ThemeBridge.text : ThemeBridge.textDim
        font.family: ThemeBridge.fontBold
        font.weight: LibraryModel.currentId === "" ? Font.Bold : Font.Medium
        font.pixelSize: 16
        Rectangle {  // a dragged item will go to Home
          z: -1
          anchors.fill: parent
          anchors.margins: -6
          radius: ThemeBridge.radiusSmall
          visible: root.dragState !== null && root.dragState.sideItem === darkCrumbHome
          color: Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.28)
          border.width: 2
          border.color: ThemeBridge.tint
        }
        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: LibraryModel.open("") }
      }
      Repeater {
        id: darkCrumbRepeater
        model: LibraryModel.flat ? [] : LibraryModel.breadcrumb
        delegate: RowLayout {
          id: darkCrumb
          required property var modelData
          required property int index
          readonly property string crumbId: modelData.id
          spacing: 6
          Icon { name: "chevR"; size: 16; color: ThemeBridge.textDim }
          Text {
            Layout.maximumWidth: 140
            elide: Text.ElideRight
            Rectangle {
              z: -1
              anchors.fill: parent
              anchors.margins: -6
              radius: ThemeBridge.radiusSmall
              visible: root.dragState !== null && root.dragState.sideItem === darkCrumb
              color: Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.28)
              border.width: 2
              border.color: ThemeBridge.tint
            }
            text: modelData.name
            color: index === LibraryModel.breadcrumb.length - 1 ? ThemeBridge.text : ThemeBridge.textDim
            renderType: Text.NativeRendering
            font.family: ThemeBridge.fontMedium
            font.weight: index === LibraryModel.breadcrumb.length - 1 ? Font.Bold : Font.Medium
            font.pixelSize: 16
            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: LibraryModel.open(modelData.id) }
          }
        }
      }
    }

    // Hidden games / Manage game stores: compact icon buttons on the games section
    Rectangle {
      visible: root.addSection === "games"
      implicitWidth: 36
      implicitHeight: 36
      radius: ThemeBridge.radiusSmall
      color: root.buttonBg(hiddenArea.containsMouse)
      Icon { anchors.centerIn: parent; name: "eye"; size: 22; lineWidth: 2; color: ThemeBridge.text }
      MouseArea { id: hiddenArea; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.hiddenGamesClicked() }
      RToolTip { shown: hiddenArea.containsMouse; text: LibraryModel.hiddenCount > 0 ? "Hidden games (" + LibraryModel.hiddenCount + ")" : "Hidden games"; delay: 600 }
    }
    Rectangle {
      visible: root.addSection === "games"
      implicitWidth: 36
      implicitHeight: 36
      radius: ThemeBridge.radiusSmall
      color: root.buttonBg(storesArea.containsMouse)
      Icon { anchors.centerIn: parent; name: "store"; size: 22; lineWidth: 2; color: ThemeBridge.text }
      MouseArea { id: storesArea; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.manageStoresClicked() }
      RToolTip { shown: storesArea.containsMouse; text: "Manage game stores"; delay: 600 }
    }

    Item { Layout.fillWidth: true }

    Rectangle {  // search
      id: searchBox
      visible: root.searchShown
      Layout.fillWidth: true
      Layout.preferredWidth: 270
      Layout.maximumWidth: 270
      Layout.minimumWidth: 64
      implicitHeight: 36
      radius: ThemeBridge.radiusSmall
      color: root.searchBg
      Behavior on color { ColorAnimation { duration: ThemeBridge.medMs } }
      border.width: searchField.activeFocus ? 2 : 0
      border.color: ThemeBridge.accentColor
      AeroGloss { }  // the aero look: a gloss on the search box
      Icon { id: searchIcon; x: 12; anchors.verticalCenter: parent.verticalCenter; name: "search"; size: 20; color: root.searchDim }
      TextField {
        id: searchField
        anchors.left: searchIcon.right
        anchors.leftMargin: 8
        anchors.right: searchRight.left
        anchors.rightMargin: 6
        anchors.verticalCenter: parent.verticalCenter
        placeholderText: root.searchPlaceholder
        placeholderTextColor: root.searchDim
        color: root.searchFg
        font.pixelSize: 14
        background: null
        text: LibraryModel.query
        onTextEdited: LibraryModel.query = text
        Keys.onEscapePressed: { LibraryModel.query = ""; focus = false }
      }
      Item {
        id: searchRight
        anchors.right: parent.right
        anchors.rightMargin: 10
        anchors.verticalCenter: parent.verticalCenter
        width: 42
        height: 24
        Text {
          anchors.centerIn: parent
          visible: LibraryModel.query.length === 0
          text: "Ctrl K"
          color: root.searchHint
          font.family: ThemeBridge.fontMedium
          font.pixelSize: 11
        }
        Item {
          anchors.fill: parent
          visible: LibraryModel.query.length > 0
          Icon { anchors.centerIn: parent; name: "close"; size: 16; lineWidth: 2.2; color: root.searchDim }
          MouseArea {
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            onClicked: { LibraryModel.query = ""; searchField.forceActiveFocus() }
          }
        }
      }
    }

    Rectangle {  // search only inside the open folder, or everywhere (not for a tab's own search)
      readonly property bool inFolder: LibraryModel.viewType === "folder" && LibraryModel.currentId !== ""
      visible: inFolder && !LibraryModel.tabSearch && LibraryModel.query.trim() !== ""
      implicitWidth: hereText.implicitWidth + 20
      implicitHeight: 36
      radius: ThemeBridge.radiusSmall
      color: LibraryModel.searchHere ? Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.25)
                                     : root.buttonBg(false)
      Text {
        id: hereText
        anchors.centerIn: parent
        text: LibraryModel.searchHere ? "Only here" : "Everywhere"
        color: LibraryModel.searchHere ? ThemeBridge.text : ThemeBridge.textDim
        font.pixelSize: 13
      }
      MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { SoundBridge.play("tap"); LibraryModel.searchHere = !LibraryModel.searchHere } }
    }

    Rectangle {  // store filter (Games section): Steam, Epic Games, other connected stores or the games added by hand
      id: storeButton
      visible: root.showStoreFilter && root.width > 1150
      implicitWidth: 36
      implicitHeight: 36
      radius: ThemeBridge.radiusSmall
      readonly property bool active: LibraryModel.storeFilter !== ""
      color: active ? Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.20)
                    : root.buttonBg(storeArea.containsMouse)
      Icon { anchors.centerIn: parent; name: "store"; size: 20; lineWidth: 2; color: storeButton.active ? ThemeBridge.tint : ThemeBridge.textDim }
      MouseArea {
        id: storeArea
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: storeMenu.popup()
      }
      RToolTip { shown: storeArea.containsMouse && !storeMenu.opened; text: "Store: " + root.storeFilterName; delay: 600 }
      RMenu {
        id: storeMenu
        RMenuItem { text: "All stores"; showCheck: true; on: LibraryModel.storeFilter === ""; onTriggered: LibraryModel.storeFilter = "" }
        RMenuSeparator {}
        Instantiator {
          model: LibraryModel.availableStores
          delegate: RMenuItem {
            required property string modelData
            showCheck: true
            on: LibraryModel.storeFilter === modelData
            text: modelData
            onTriggered: LibraryModel.storeFilter = modelData
          }
          onObjectAdded: (index, object) => storeMenu.insertItem(index + 2, object)
          onObjectRemoved: (index, object) => storeMenu.removeItem(object)
        }
        RMenuSeparator {}
        RMenuItem { text: "Added by hand (no store)"; showCheck: true; on: LibraryModel.storeFilter === "__manual__"; onTriggered: LibraryModel.storeFilter = "__manual__" }
      }
    }

    Rectangle {  // Filters (Games only): pick the genre tags of the games to show (funnel icon)
      id: filterButton
      visible: root.width > 1150 && !root.musicMode && root.gamesSection
      implicitWidth: 36
      implicitHeight: 36
      radius: ThemeBridge.radiusSmall
      readonly property int chosen: LibraryModel.selectedTags.length
      color: chosen > 0 ? Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.20)
                        : root.buttonBg(filterArea.containsMouse)
      Shape {
        anchors.centerIn: parent
        width: 22
        height: 22
        ShapePath {
          strokeColor: filterButton.chosen > 0 ? ThemeBridge.tint : ThemeBridge.textDim
          strokeWidth: 2
          fillColor: "transparent"
          capStyle: ShapePath.RoundCap
          joinStyle: ShapePath.RoundJoin
          startX: 2; startY: 4
          PathLine { x: 20; y: 4 }
          PathLine { x: 13.5; y: 11 }
          PathLine { x: 13.5; y: 18 }
          PathLine { x: 9; y: 20.5 }
          PathLine { x: 9; y: 11 }
          PathLine { x: 2; y: 4 }
        }
      }
      MouseArea {
        id: filterArea
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        enabled: LibraryModel.allTags.length > 0
        onClicked: filterMenu.popup()
      }
      RToolTip { shown: filterArea.containsMouse && !filterMenu.opened; text: LibraryModel.selectedTags.length === 0 ? "Filter games by genre" : "Filters: " + LibraryModel.selectedTags.join(", "); delay: 600 }
      RMenu {
        id: filterMenu
        Instantiator {
          model: LibraryModel.allTags
          delegate: RMenuItem {
            required property var modelData
            showCheck: true
            on: LibraryModel.selectedTags.indexOf(modelData.tag) >= 0
            text: modelData.tag
            hint: String(modelData.count)
            onTriggered: LibraryModel.toggleTag(modelData.tag)
          }
          onObjectAdded: (index, object) => filterMenu.insertItem(index, object)
          onObjectRemoved: (index, object) => filterMenu.removeItem(object)
        }
        RMenuSeparator {}
        RMenuItem { text: "Clear filters"; enabled: LibraryModel.selectedTags.length > 0; onTriggered: LibraryModel.clearTags() }
      }
    }

    Rectangle {  // Tags (Games / Video / Reading): create, reorder and delete the group tags of this folder
      id: manageTagsButton
      visible: root.width > 1050 && !root.musicMode && (root.gamesSection || root.videoReadingSection)
      implicitWidth: 36
      implicitHeight: 36
      radius: ThemeBridge.radiusSmall
      color: root.buttonBg(manageTagsArea.containsMouse)
      Icon { anchors.centerIn: parent; name: "tag"; size: 22; lineWidth: 2; color: ThemeBridge.textDim }
      MouseArea {
        id: manageTagsArea
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: root.tagsManageRequested(root.tagsFolderId)
      }
      RToolTip { shown: manageTagsArea.containsMouse; text: root.gamesSection ? "Manage game tags" : "Tags of this folder"; delay: 600 }
    }

    Rectangle {  // sort (compact icon button)
      visible: !root.musicMode
      implicitWidth: 36
      implicitHeight: 36
      radius: ThemeBridge.radiusSmall
      color: root.buttonBg(sortArea.containsMouse)
      Icon { anchors.centerIn: parent; name: "sort"; size: 22; lineWidth: 2; color: ThemeBridge.textDim }
      MouseArea { id: sortArea; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: sortMenu.popup() }
      RToolTip { shown: sortArea.containsMouse && !sortMenu.opened; text: "Sort: " + root.sortNames[LibraryModel.sortMode]; delay: 600 }
      RMenu {
        id: sortMenu
        RMenuItem { text: "Custom order"; showCheck: true; on: LibraryModel.sortMode === "custom"; onTriggered: LibraryModel.sortMode = "custom" }
        RMenuItem { text: "Name A-Z"; showCheck: true; on: LibraryModel.sortMode === "name"; onTriggered: LibraryModel.sortMode = "name" }
        RMenuItem { text: "Name Z-A"; showCheck: true; on: LibraryModel.sortMode === "nameDesc"; onTriggered: LibraryModel.sortMode = "nameDesc" }
        RMenuItem { text: "Newest added"; showCheck: true; on: LibraryModel.sortMode === "added"; onTriggered: LibraryModel.sortMode = "added" }
        RMenuItem { text: "Oldest added"; showCheck: true; on: LibraryModel.sortMode === "addedOld"; onTriggered: LibraryModel.sortMode = "addedOld" }
        RMenuItem { text: "Recently opened"; showCheck: true; on: LibraryModel.sortMode === "opened"; onTriggered: LibraryModel.sortMode = "opened" }
        RMenuItem { text: "Type"; showCheck: true; on: LibraryModel.sortMode === "type"; onTriggered: LibraryModel.sortMode = "type" }
        RMenuSeparator {}
        RMenuItem { text: "Most played"; showCheck: true; on: LibraryModel.sortMode === "played"; onTriggered: LibraryModel.sortMode = "played" }
        RMenuItem { text: "Store"; showCheck: true; on: LibraryModel.sortMode === "store"; onTriggered: LibraryModel.sortMode = "store" }
      }
    }

    ViewSwitcher {  // compact layout button (same popup with previews and card size)
      visible: !root.musicMode || root.musicLibraryMode
      compact: true
      viewMode: root.viewMode
      cardWidth: root.cardWidth
      onPicked: mode => root.pickView(mode)
      onCardWidthSelected: value => root.cardWidthSelected(value)
    }

    Rectangle {  // Add: accent instead of green
      visible: root.addVisible
      implicitWidth: root.width < 1010 ? 36 : addRow.implicitWidth + 24
      implicitHeight: 36
      radius: ThemeBridge.radiusSmall
      gradient: Gradient {
        GradientStop { position: 0.0; color: ThemeBridge.accentFrom }
        GradientStop { position: 1.0; color: ThemeBridge.accentTo }
      }
      scale: addArea.containsMouse ? 1.03 : 1.0
      Behavior on scale { NumberAnimation { duration: ThemeBridge.fastMs } }
      Row {
        id: addRow
        anchors.centerIn: parent
        spacing: 6
        Icon {
          anchors.verticalCenter: parent.verticalCenter; name: "plus"; size: 22; lineWidth: 2.8; color: root.addInk
          rotation: addArea.containsMouse ? 90 : 0
          Behavior on rotation { NumberAnimation { duration: ThemeBridge.medMs; easing.type: Easing.OutBack } }
        }
        Text {
          visible: root.width >= 1010
          anchors.verticalCenter: parent.verticalCenter; text: "Add"; color: root.addInk
          font.family: ThemeBridge.fontBold; font.weight: Font.Bold; font.pixelSize: 15
        }
      }
      MouseArea { id: addArea; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: addMenu.popup(0, parent.height + 4) }
      RMenu {
        id: addMenu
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
      }
    }

    MiniPlayer { open: root.miniPlayerOn; compact: root.width < 1150; Layout.alignment: Qt.AlignVCenter; Layout.leftMargin: 2 }
    // In the aero look the window buttons live in the blue glass title bar (AeroTitleBar), as on Windows 7.
    WindowControls { visible: !root.aero; Layout.leftMargin: root.miniPlayerOn ? 4 : 10 }
  }
}
