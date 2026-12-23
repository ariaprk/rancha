import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Rancha

// The left bar: brand, Home / All items / Favorites / Recent, the sections, and Big Picture / Settings at the bottom.
// It opens and collapses with the small button beside the Rancha name (the state is kept in SettingsBridge).
// When it is collapsed, an outward arrow sits right next to the logo: clicking the logo (or the arrow) opens it again.
// Right-clicking an entry or empty space opens its menu: custom collections can be renamed and deleted, the five
// built-in sections can never be deleted.
Rectangle {
  id: root
  // drag-to-reorder: the entry a dragged item will go into ("@home" = Home, otherwise a section id; "" = none)
  property string dropHot: ""
  signal settingsClicked

  // The entry that takes dragged items (Home or a section) under a window point, or null. Its dropId says where to.
  function dropTargetAt(x, y) {
    const entries = [navHome]
    for (let i = 0; i < sectionRepeater.count; ++i) entries.push(sectionRepeater.itemAt(i))
    for (const it of entries) {
      if (!it || !it.visible || it.dropId === "") continue
      const p = it.mapFromItem(null, x, y)
      if (p.x >= 0 && p.y >= 0 && p.x <= it.width && p.y <= it.height) return it
    }
    return null
  }
  signal bigPictureClicked
  signal videoPlayerClicked

  readonly property int collapsedWidth: 72
  readonly property int expandedWidth: 250
  readonly property bool collapsed: SettingsBridge.sidebarCollapsed
  readonly property bool expanded: !collapsed
  implicitWidth: collapsed ? collapsedWidth : expandedWidth
  color: "transparent"
  z: 100   // above the library, below the drag ghost (900), game screen (1100) and reader (1200)

  // The sidebar's font: Poppins, as in the Electron app.
  readonly property string navFamily: ThemeBridge.fontMedium  // Poppins, as the Electron sidebar
  readonly property var sectionIcons: ({
    "games": "video-game", "reading": "book", "video": "play", "apps": "apps", "music": "music"
  })

  function isCustomSection(id) {
    return id !== "" && sectionIcons[id] === undefined
  }
  function openSectionMenu(id, name, px, py) {
    sectionMenu.targetId = id
    sectionMenu.targetName = name
    sectionMenu.popup(px, py)
  }

  component NavItem: Rectangle {
    id: item
    property string label
    property string iconName       // a line icon
    property string pngName        // or a designed icon (file name without .png)
    property string tip: ""
    property bool active: false
    property string dropId: ""     // takes dragged items ("@home" = Home); "" = not a drop target
    property string section: ""    // a section's id: its own colors when the icon color is "Colorful"
    property string sectionId: ""  // the section shown by this entry (for its right-click menu); "" = built-in page
    readonly property var tone: ThemeBridge.iconTone === "colorful" && section !== "" ? (ThemeBridge.sectionTones[section] || null) : null
    readonly property bool dropHot: dropId !== "" && root.dropHot === dropId
    signal clicked
    signal contextRequested(real x, real y)
    Layout.fillWidth: true
    implicitHeight: 44
    radius: ThemeBridge.radiusSmall
    // .nav-item.reorder-hot: accent 28% and a 2 px accent outline
    border.width: dropHot ? 2 : 0
    border.color: ThemeBridge.tint
    color: dropHot ? Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.28)
         : active ? Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.20)
                  : (area.containsMouse ? Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.07) : "transparent")
    Behavior on color { ColorAnimation { duration: ThemeBridge.fastMs } }

    Rectangle {  // selection bar
      x: 0
      anchors.verticalCenter: parent.verticalCenter
      width: 3
      height: item.active ? parent.height - 18 : 0
      radius: 2
      color: ThemeBridge.tint
      Behavior on height { NumberAnimation { duration: ThemeBridge.medMs; easing.type: Easing.OutCubic } }
    }
    Item {
      id: iconBox
      x: 14
      anchors.verticalCenter: parent.verticalCenter
      width: 28
      height: 28
      Icon {
        anchors.centerIn: parent
        visible: item.pngName === ""
        name: item.iconName
        size: 24
        lineWidth: 2.3   // as the Electron .nav-icon svg (24 px, stroke 2.3): as bold as the designed section icons
        // the Icon color setting: plain white / black, otherwise the accent
        color: ThemeBridge.iconTone === "white" || ThemeBridge.iconTone === "black" ? ThemeBridge.iconFrom : ThemeBridge.tint
        opacity: item.active || area.containsMouse ? 1.0 : 0.8
      }
      SectionIcon {
        anchors.centerIn: parent
        visible: item.pngName !== ""
        size: 28
        source: item.pngName === "" ? "" : "../assets/icons/" + item.pngName + ".png"
        tint: item.tone ? item.tone.from : ThemeBridge.iconFrom
        tint2: item.tone ? item.tone.to : ThemeBridge.iconTo
        opacity: item.active || area.containsMouse ? 1.0 : 0.8
      }
    }
    Text {
      anchors.left: iconBox.right
      anchors.leftMargin: 12
      anchors.verticalCenter: parent.verticalCenter
      text: item.label
      // as the Electron .nav-item: the open entry bold in the full text color (white in dark, black in light),
      // the others a little lighter and dimmer, full color on hover. 15 px: its capitals are about half the height
      // of the 28 px icons, so text and icon read as one line.
      color: item.active || area.containsMouse ? ThemeBridge.text : ThemeBridge.textDim
      Behavior on color { ColorAnimation { duration: ThemeBridge.fastMs } }
      renderType: Text.NativeRendering
      font.family: root.navFamily
      font.weight: item.active ? Font.Bold : Font.Medium
      font.pixelSize: 15
      opacity: root.expanded ? 1 : 0
      Behavior on opacity { NumberAnimation { duration: ThemeBridge.fastMs } }
      elide: Text.ElideRight
    }
    MouseArea {
      id: area
      anchors.fill: parent
      hoverEnabled: true
      acceptedButtons: Qt.LeftButton | Qt.RightButton
      cursorShape: Qt.PointingHandCursor
      onClicked: (mouse) => {
        if (mouse.button === Qt.RightButton) {
          const p = item.mapToItem(root, mouse.x, mouse.y)
          item.contextRequested(p.x, p.y)
          return
        }
        SoundBridge.play("tap")
        item.clicked()
      }
    }
    RToolTip { shown: item.tip !== "" && area.containsMouse; text: item.tip; delay: 600 }
  }

  Rectangle {
    id: panel
    anchors.left: parent.left
    anchors.top: parent.top
    anchors.bottom: parent.bottom
    width: root.collapsed ? root.collapsedWidth : root.expandedWidth
    color: ThemeBridge.bg
    Behavior on width { NumberAnimation { duration: ThemeBridge.medMs; easing.type: Easing.OutCubic } }
    Behavior on color { ColorAnimation { duration: ThemeBridge.medMs } }
    clip: true

    Rectangle {
      anchors.fill: parent
      color: ThemeBridge.sidebarColor
      Behavior on color { ColorAnimation { duration: ThemeBridge.medMs } }
    }

    // Right-click on empty space: make a new collection. (Entries above handle their own right-clicks.)
    MouseArea {
      anchors.fill: parent
      acceptedButtons: Qt.RightButton
      onClicked: (mouse) => {
        const p = mapToItem(root, mouse.x, mouse.y)
        root.openSectionMenu("", "", p.x, p.y)
      }
    }

    DragArea { anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; height: 56 }  // the brand row moves the window

    ColumnLayout {
      anchors.left: parent.left
      anchors.leftMargin: 11
      anchors.top: parent.top
      anchors.topMargin: 0
      anchors.bottom: parent.bottom
      anchors.bottomMargin: 11
      width: Math.max(0, panel.width - 22)  // follow the collapsing panel so drop hit areas never extend past it
      spacing: 2

      Item {  // brand: as tall as the title bar (56 px)
        Layout.preferredHeight: 56
        Layout.bottomMargin: 4
        Layout.fillWidth: true
        Row {
          x: 14
          anchors.verticalCenter: parent.verticalCenter
          spacing: 10
          Image {
            source: "../assets/icons/rancha-256.png"
            sourceSize.width: 56
            sourceSize.height: 56
            width: 28
            height: 28
            anchors.verticalCenter: parent.verticalCenter
            fillMode: Image.PreserveAspectFit
            smooth: true
            mipmap: true
          }
          Text {
            text: "Rancha"
            color: ThemeBridge.text
            font.family: ThemeBridge.fontBold
            font.weight: Font.Bold
            font.pixelSize: 20
            anchors.verticalCenter: parent.verticalCenter
            opacity: root.expanded ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: ThemeBridge.fastMs } }
          }
        }
        // Collapsed: click the logo to open the sidebar, and an outward arrow right against the logo says so.
        MouseArea {
          x: 14
          anchors.verticalCenter: parent.verticalCenter
          width: 28
          height: 28
          enabled: root.collapsed
          cursorShape: root.collapsed ? Qt.PointingHandCursor : Qt.ArrowCursor
          onClicked: SettingsBridge.sidebarCollapsed = false
        }
        Icon {
          visible: root.collapsed
          x: 44
          anchors.verticalCenter: parent.verticalCenter
          name: "chevR"
          size: 14
          lineWidth: 2.4
          color: ThemeBridge.accentColor
        }
        MouseArea {
          visible: root.collapsed
          x: 44
          anchors.verticalCenter: parent.verticalCenter
          width: 18
          height: 28
          cursorShape: Qt.PointingHandCursor
          onClicked: SettingsBridge.sidebarCollapsed = false
        }
        // Expanded: the collapse button opposite the name and logo.
        Rectangle {
          visible: root.expanded
          anchors.right: parent.right
          anchors.rightMargin: 0
          anchors.verticalCenter: parent.verticalCenter
          width: 32
          height: 32
          radius: ThemeBridge.radiusSmall
          color: Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b,
                         collapseArea.containsMouse ? 0.24 : 0.12)
          border.width: 1
          border.color: Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b,
                                collapseArea.containsMouse ? 0.65 : 0.35)
          Behavior on color { ColorAnimation { duration: ThemeBridge.fastMs } }
          Behavior on border.color { ColorAnimation { duration: ThemeBridge.fastMs } }
          Icon {
            anchors.centerIn: parent
            name: "collapse"
            size: 18
            lineWidth: 2.2
            color: ThemeBridge.tint
          }
          MouseArea {
            id: collapseArea
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: { SoundBridge.play("tap"); SettingsBridge.sidebarCollapsed = true }
          }
          RToolTip { shown: collapseArea.containsMouse; text: "Collapse the sidebar"; delay: 600 }
        }
      }

      NavItem { id: navHome; dropId: "@home"; label: "Home"; iconName: "home"; active: LibraryModel.viewType === "folder" && LibraryModel.currentId === ""; onClicked: LibraryModel.open(""); onContextRequested: (x, y) => root.openSectionMenu("", "", x, y) }
      NavItem { label: "All items"; iconName: "list"; active: LibraryModel.viewType === "all"; onClicked: LibraryModel.showAll(); onContextRequested: (x, y) => root.openSectionMenu("", "", x, y) }
      NavItem { label: "Favorites"; iconName: "star"; active: LibraryModel.viewType === "favorites"; onClicked: LibraryModel.showFavorites(); onContextRequested: (x, y) => root.openSectionMenu("", "", x, y) }
      NavItem { label: "Recent"; iconName: "clock"; active: LibraryModel.viewType === "recent"; onClicked: LibraryModel.showRecent(); onContextRequested: (x, y) => root.openSectionMenu("", "", x, y) }

      Text {
        id: collectionsHeading
        Layout.topMargin: 14
        Layout.leftMargin: 14
        text: "COLLECTIONS"
        color: ThemeBridge.textDim
        // .nav-heading: 12px, weight 700, letter-spacing .08em
        renderType: Text.NativeRendering
        font.family: root.navFamily
        font.weight: Font.Bold
        font.pixelSize: 12
        font.letterSpacing: 0.96
        opacity: root.expanded ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: ThemeBridge.fastMs } }
        MouseArea {
          anchors.fill: parent
          anchors.leftMargin: -6
          anchors.rightMargin: -6
          anchors.topMargin: -4
          anchors.bottomMargin: -4
          acceptedButtons: Qt.RightButton
          onClicked: (mouse) => {
            const p = mapToItem(root, mouse.x, mouse.y)
            root.openSectionMenu("", "", p.x, p.y)
          }
        }
      }

      Repeater {
        id: sectionRepeater
        model: LibraryModel.sections
        delegate: NavItem {
          required property var modelData
          dropId: modelData.id
          section: modelData.id
          sectionId: modelData.id
          label: modelData.name
          pngName: root.sectionIcons[modelData.id] || ""
          iconName: "folder"
          active: LibraryModel.breadcrumb.length > 0 && LibraryModel.breadcrumb[0].id === modelData.id
          onClicked: LibraryModel.open(modelData.id)
          onContextRequested: (x, y) => root.openSectionMenu(modelData.id, modelData.name, x, y)
        }
      }

      Item { Layout.fillHeight: true }

      NavItem { label: "Video player"; iconName: "film"; tip: "Open the built-in video player"; onClicked: root.videoPlayerClicked(); onContextRequested: (x, y) => root.openSectionMenu("", "", x, y) }
      NavItem { label: "Big Picture"; pngName: "game"; onClicked: root.bigPictureClicked(); onContextRequested: (x, y) => root.openSectionMenu("", "", x, y) }
      NavItem { label: "Settings"; iconName: "sliders"; onClicked: root.settingsClicked(); onContextRequested: (x, y) => root.openSectionMenu("", "", x, y) }
    }
  }

  // ---- right-click menu of the sidebar
  RMenu {
    id: sectionMenu
    property string targetId: ""
    property string targetName: ""
    readonly property bool custom: root.isCustomSection(targetId)
    RMenuItem {
      text: "New collection…"
      onTriggered: sectionEdit.startCreate()
    }
    RMenuItem {
      text: "Rename…"
      visible: sectionMenu.custom
      height: visible ? implicitHeight : 0
      onTriggered: sectionEdit.startRename(sectionMenu.targetId, sectionMenu.targetName)
    }
    RMenuItem {
      text: "Delete collection…"
      danger: true
      visible: sectionMenu.custom
      height: visible ? implicitHeight : 0
      onTriggered: sectionDelete.openFor(sectionMenu.targetId, sectionMenu.targetName)
    }
  }

  Popup {
    id: sectionEdit
    parent: Overlay.overlay
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape
    anchors.centerIn: Overlay.overlay
    width: Math.min(420, (parent ? parent.width : 900) - 40)
    padding: 20
    property string mode: "create"
    property string targetId: ""
    property string error: ""
    function startCreate() {
      mode = "create"
      targetId = ""
      error = ""
      sectionNameField.text = ""
      open()
      sectionNameField.forceActiveFocus()
    }
    function startRename(id, name) {
      mode = "rename"
      targetId = id
      error = ""
      sectionNameField.text = name
      open()
      sectionNameField.forceActiveFocus()
      sectionNameField.selectAll()
    }
    function accept() {
      const err = mode === "rename" ? LibraryModel.renameSection(targetId, sectionNameField.text)
                                    : LibraryModel.createSection(sectionNameField.text)
      if (err !== "") { error = err; return }
      close()
    }
    Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.5) }
    background: Rectangle {
      radius: ThemeBridge.radius
      color: ThemeBridge.surface
      border.width: 1
      border.color: ThemeBridge.border
    }
    contentItem: ColumnLayout {
      spacing: 12
      Text {
        Layout.fillWidth: true
        text: sectionEdit.mode === "rename" ? "Rename collection" : "New collection"
        color: ThemeBridge.text
        font.family: ThemeBridge.fontBold
        font.weight: Font.Bold
        font.pixelSize: 17
      }
      Text {
        Layout.fillWidth: true
        text: sectionEdit.mode === "rename" ? "A new name for this collection in the sidebar."
                                            : "This makes a new tab in the sidebar. It can be removed again later from its right-click menu."
        color: ThemeBridge.textDim
        font.pixelSize: 12
        wrapMode: Text.WordWrap
      }
      RTextField {
        id: sectionNameField
        Layout.fillWidth: true
        placeholderText: "Collection name"
        invalid: sectionEdit.error !== ""
        onAccepted: sectionEdit.accept()
      }
      Text {
        visible: sectionEdit.error !== ""
        Layout.fillWidth: true
        text: sectionEdit.error
        color: "#ff6b6b"
        font.pixelSize: 12
        wrapMode: Text.WordWrap
      }
      RowLayout {
        Layout.fillWidth: true
        spacing: 8
        Item { Layout.fillWidth: true }
        RButton { text: "Cancel"; onClicked: sectionEdit.close() }
        RButton { primary: true; text: sectionEdit.mode === "rename" ? "Rename" : "Create"; onClicked: sectionEdit.accept() }
      }
    }
  }

  Popup {
    id: sectionDelete
    parent: Overlay.overlay
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape
    anchors.centerIn: Overlay.overlay
    width: Math.min(420, (parent ? parent.width : 900) - 40)
    padding: 20
    property string targetId: ""
    property string targetName: ""
    property string error: ""
    function openFor(id, name) {
      targetId = id
      targetName = name
      error = ""
      open()
    }
    Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.5) }
    background: Rectangle {
      radius: ThemeBridge.radius
      color: ThemeBridge.surface
      border.width: 1
      border.color: ThemeBridge.border
    }
    contentItem: ColumnLayout {
      spacing: 12
      Text {
        Layout.fillWidth: true
        text: "Delete “" + sectionDelete.targetName + "”?"
        color: ThemeBridge.text
        font.family: ThemeBridge.fontBold
        font.weight: Font.Bold
        font.pixelSize: 17
        elide: Text.ElideRight
      }
      Text {
        Layout.fillWidth: true
        text: "The collection and everything inside it will be removed from the library. This cannot be undone."
        color: ThemeBridge.textDim
        font.pixelSize: 12
        wrapMode: Text.WordWrap
      }
      Text {
        visible: sectionDelete.error !== ""
        Layout.fillWidth: true
        text: sectionDelete.error
        color: "#ff6b6b"
        font.pixelSize: 12
        wrapMode: Text.WordWrap
      }
      RowLayout {
        Layout.fillWidth: true
        spacing: 8
        Item { Layout.fillWidth: true }
        RButton { text: "Cancel"; onClicked: sectionDelete.close() }
        RButton {
          danger: true
          icon: "trash"
          text: "Delete"
          onClicked: {
            const err = LibraryModel.deleteSection(sectionDelete.targetId)
            if (err !== "") { sectionDelete.error = err; return }
            sectionDelete.close()
          }
        }
      }
    }
  }
}
