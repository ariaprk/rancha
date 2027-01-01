import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Rancha

// The left bar: All items / Favorites / Recent, the sections, and Video player / Big Picture / Settings at the bottom.
// Home lives in the top bar above the same column. Right-clicking an entry or empty space opens its menu: custom
// collections can be renamed and deleted, the five built-in sections can be hidden (and shown again from Settings >
// Manage sidebar) but never deleted. All items / Favorites / Recent / Video player / Big Picture / Settings are fixed.
Rectangle {
  id: root
  // drag-to-reorder: the entry a dragged item will go into ("@home" = Home, otherwise a section id; "" = none)
  property string dropHot: ""
  signal settingsClicked
  signal manageSidebarClicked

  // A section entry under a window point, or null. Its dropId says where to. (Home is tested in the top bar.)
  function dropTargetAt(x, y) {
    for (let i = 0; i < sectionRepeater.count; ++i) {
      const it = sectionRepeater.itemAt(i)
      if (!it || !it.visible || it.dropId === "") continue
      const p = it.mapFromItem(null, x, y)
      if (p.x >= 0 && p.y >= 0 && p.x <= it.width && p.y <= it.height) return it
    }
    return null
  }
  signal bigPictureClicked

  readonly property int expandedWidth: 250
  readonly property int collapsedWidth: 78
  readonly property bool expanded: !SettingsBridge.sidebarCollapsed
  // Dark restyle (built-in Rancha dark variant only; light and theme packs keep their look).
  readonly property bool darkStyle: ThemeBridge.isDark && ThemeBridge.activePack === "rancha"
  // The aero look (Windows 7 navigation pane): the open entry gets a blue glass highlight. Read from the skin engine.
  readonly property var skin: { ThemeBridge.surfaceLook; return ThemeBridge.rendererStyle("surface", "") }
  readonly property bool aero: skin.look === "aero"
  implicitWidth: expanded ? expandedWidth : collapsedWidth
  color: "transparent"
  z: 100   // above the library, below the drag ghost (900), game screen (1100) and reader (1200)

  // The sidebar's font: Poppins, as in the Electron app.
  readonly property string navFamily: ThemeBridge.fontMedium  // Poppins, as the Electron sidebar
  readonly property var sectionIcons: ({
    "games": "video-game", "reading": "book", "video": "play", "apps": "apps", "music": "music"
  })
  // Windows 7 icon colors (Aero look): every entry keeps its own color on a glass tile, like the Windows 7
  // navigation pane: gold star for Favorites, orange note for Music, pink gamepad for Games, yellow folders...
  readonly property var aeroSectionTones: ({
    "games": { from: "#ff9aa8", to: "#c92f4e" },
    "reading": { from: "#8fd0fb", to: "#1c63b8" },
    "video": { from: "#9ea8ff", to: "#3f46c2" },
    "apps": { from: "#6fd3ff", to: "#1577cc" },
    "music": { from: "#ffbe6b", to: "#d2700e" }
  })
  readonly property var aeroIconTones: ({
    "star": { from: "#ffe07a", to: "#cf8f0c" },
    "clock": { from: "#8fd0fb", to: "#1f66bd" },
    "list": { from: "#9be0ff", to: "#1f7fd0" },
    "film": { from: "#b59cff", to: "#4b3bc7" },
    "sliders": { from: "#c4d0dd", to: "#56718f" },
    "folder": { from: "#ffd27a", to: "#cf8a12" }
  })
  readonly property var aeroDefaultTone: ({ from: "#8fd0fb", to: "#1a5eb0" })

  function isCustomSection(id) {
    return id !== "" && sectionIcons[id] === undefined
  }
  function isBuiltInSection(id) {
    return id !== "" && sectionIcons[id] !== undefined
  }
  readonly property var hiddenSections: SettingsBridge.sidebarHiddenSections || []
  function isSectionHidden(id) {
    return root.isBuiltInSection(id) && root.hiddenSections.indexOf(String(id)) >= 0
  }
  // The sections shown in the sidebar: built-in sections the user hid are left out, custom collections always show.
  readonly property var visibleSections: (LibraryModel.sections || []).filter(s => !root.isSectionHidden(s.id))
  function hideSection(id) {
    if (!root.isBuiltInSection(id)) return
    // Leaving a section as it disappears keeps the library on something the sidebar still shows.
    if (LibraryModel.viewType === "folder" && LibraryModel.breadcrumb.length > 0
        && String(LibraryModel.breadcrumb[0].id) === String(id))
      LibraryModel.open("")
    SettingsBridge.setSectionHidden(id, true)
  }
  // Colorful: a custom collection has no fixed tone, so give it one derived from its id (same color every run).
  function collectionTone(id) {
    let hash = 0
    for (let i = 0; i < id.length; ++i) hash = (hash * 31 + id.charCodeAt(i)) % 360
    return { from: Qt.hsla(hash / 360, 0.62, 0.6, 1), to: Qt.hsla(((hash + 28) % 360) / 360, 0.62, 0.45, 1) }
  }
  function openSectionMenu(id, name, px, py) {
    sectionMenu.targetId = id
    sectionMenu.targetName = name
    sectionMenu.popup(px, py)
  }

  // The sidebar collapse / expand logo: a small window panel with its side column filled in the theme's icon colors
  // and a chevron (left to collapse, right to expand). It follows every look of the other sidebar icons: accent,
  // white, black or a Colorful tone, flat or gradient, and white inside the Aero glass tile.
  component SidebarLogo: Item {
    id: logo
    property real size: 26
    property color from: ThemeBridge.iconFrom
    property color to: ThemeBridge.iconTo
    property bool flat: false
    property bool expanded: true
    width: size
    height: size
    Canvas {
      id: logoCanvas
      anchors.fill: parent
      antialiasing: true
      onWidthChanged: requestPaint()
      onHeightChanged: requestPaint()
      Connections {
        target: logo
        function onFromChanged() { logoCanvas.requestPaint() }
        function onToChanged() { logoCanvas.requestPaint() }
        function onFlatChanged() { logoCanvas.requestPaint() }
        function onExpandedChanged() { logoCanvas.requestPaint() }
      }
      onPaint: {
        const ctx = getContext("2d")
        ctx.clearRect(0, 0, width, height)
        const s = Math.min(width, height) / 24
        ctx.save()
        ctx.scale(s, s)
        ctx.lineCap = "round"
        ctx.lineJoin = "round"
        const x = 3.4, y = 4.8, w = 17.2, h = 14.4, r = 3.1
        const split = 9.6
        const grad = ctx.createLinearGradient(0, y, 0, y + h)
        grad.addColorStop(0, logo.from)
        grad.addColorStop(1, logo.flat ? logo.from : logo.to)
        // the filled side pane (rounded on the left)
        ctx.fillStyle = grad
        ctx.beginPath()
        ctx.moveTo(x + r, y)
        ctx.lineTo(split, y)
        ctx.lineTo(split, y + h)
        ctx.lineTo(x + r, y + h)
        ctx.quadraticCurveTo(x, y + h, x, y + h - r)
        ctx.lineTo(x, y + r)
        ctx.quadraticCurveTo(x, y, x + r, y)
        ctx.closePath()
        ctx.fill()
        // the panel outline and the divider
        ctx.strokeStyle = grad
        ctx.lineWidth = 1.75
        ctx.beginPath()
        ctx.moveTo(x + r, y)
        ctx.lineTo(x + w - r, y)
        ctx.quadraticCurveTo(x + w, y, x + w, y + r)
        ctx.lineTo(x + w, y + h - r)
        ctx.quadraticCurveTo(x + w, y + h, x + w - r, y + h)
        ctx.lineTo(x + r, y + h)
        ctx.quadraticCurveTo(x, y + h, x, y + h - r)
        ctx.lineTo(x, y + r)
        ctx.quadraticCurveTo(x, y, x + r, y)
        ctx.closePath()
        ctx.stroke()
        ctx.beginPath()
        ctx.moveTo(split, y)
        ctx.lineTo(split, y + h)
        ctx.stroke()
        // the chevron in the main pane: points left to collapse, right to expand
        const dir = logo.expanded ? -1 : 1
        ctx.lineWidth = 2.0
        ctx.beginPath()
        ctx.moveTo(15.4 + 1.7 * dir, 9.4)
        ctx.lineTo(13.7 + 1.7 * dir, 12)
        ctx.lineTo(15.4 + 1.7 * dir, 14.6)
        ctx.stroke()
        ctx.restore()
      }
    }
  }

  component NavItem: Rectangle {
    id: item
    property string label
    property string iconName       // a line icon
    property string pngName        // or a designed icon (file name without .png)
    property bool toggleLogo: false  // the sidebar collapse / expand logo instead of a line icon
    property string tip: ""
    property bool active: false
    property string dropId: ""     // takes dragged items ("@home" = Home); "" = not a drop target
    property string section: ""    // a section's id: its own colors when the icon color is "Colorful"
    property string toneKey: ""    // a non-section entry's key in ThemeBridge.sectionTones ("all", "favorites", ...)
    property string sectionId: ""  // the section shown by this entry (for its right-click menu); "" = built-in page
    readonly property var tone: {
      if (ThemeBridge.iconTone !== "colorful") return null
      if (section !== "") return ThemeBridge.sectionTones[section] || root.collectionTone(section)
      return toneKey !== "" ? (ThemeBridge.sectionTones[toneKey] || null) : null
    }
    readonly property var aeroTone: root.aeroSectionTones[item.section] || root.aeroIconTones[item.iconName] || root.aeroDefaultTone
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
                  : (area.containsMouse
                     ? Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, root.darkStyle ? 0.05 : 0.07)
                     : "transparent")
    Behavior on color { ColorAnimation { duration: ThemeBridge.fastMs } }
    Rectangle {  // the aero look: the open entry gets a blue glass highlight
      anchors.fill: parent
      radius: item.radius
      visible: root.aero && item.active
      border.width: 1
      border.color: "#7eb4ea"
      gradient: Gradient {
        GradientStop { position: 0.0; color: "#e6f3fd" }
        GradientStop { position: 0.5; color: "#c8e3fa" }
        GradientStop { position: 1.0; color: "#aed5f6" }
      }
    }
    Item {
      id: iconBox
      x: 14
      anchors.verticalCenter: parent.verticalCenter
      width: 28
      height: 28
      Icon {
        anchors.centerIn: parent
        visible: !root.aero && !item.toggleLogo && item.pngName === ""
        name: item.iconName
        size: 26
        lineWidth: 2.3   // as the Electron .nav-icon svg (24 px, stroke 2.3): as bold as the designed section icons
        // follows the Icon color setting in both light and dark (white/black, the accent, or Colorful's own tone)
        color: item.tone ? item.tone.from : ThemeBridge.tint
        opacity: root.darkStyle ? (item.active || area.containsMouse ? 1.0 : 0.9)
                                : (item.active || area.containsMouse ? 1.0 : 0.8)
      }
      SidebarLogo {
        anchors.centerIn: parent
        visible: !root.aero && item.toggleLogo
        size: 27
        from: item.tone ? item.tone.from : ThemeBridge.iconFrom
        to: item.tone ? item.tone.to : ThemeBridge.iconTo
        expanded: root.expanded
        opacity: root.darkStyle ? (item.active || area.containsMouse ? 1.0 : 0.9)
                                : (item.active || area.containsMouse ? 1.0 : 0.8)
      }
      SectionIcon {
        anchors.centerIn: parent
        visible: !root.aero && !item.toggleLogo && item.pngName !== ""
        size: 28
        source: item.pngName === "" ? "" : "../assets/icons/" + item.pngName + ".png"
        tint: item.tone ? item.tone.from : ThemeBridge.iconFrom
        tint2: item.tone ? item.tone.to : ThemeBridge.iconTo
        opacity: root.darkStyle ? (item.active || area.containsMouse ? 1.0 : 0.9)
                                : (item.active || area.containsMouse ? 1.0 : 0.8)
      }
      AeroIconBadge {  // the aero look: a colored glass tile behind the icon (Windows 7 style)
        anchors.centerIn: parent
        visible: root.aero
        from: item.aeroTone.from
        to: item.aeroTone.to
        active: item.active
        Icon {
          anchors.centerIn: parent
          visible: !item.toggleLogo && item.pngName === ""
          name: item.iconName
          size: 17
          color: "#ffffff"
          opacity: item.active || area.containsMouse ? 1.0 : 0.92
        }
        SidebarLogo {
          anchors.centerIn: parent
          visible: item.toggleLogo
          size: 19
          from: "#ffffff"
          to: "#d9edff"
          expanded: root.expanded
          opacity: item.active || area.containsMouse ? 1.0 : 0.92
        }
        SectionIcon {
          anchors.centerIn: parent
          visible: !item.toggleLogo && item.pngName !== ""
          size: 19
          source: item.pngName === "" ? "" : "../assets/icons/" + item.pngName + ".png"
          tint: "#ffffff"
          tint2: "#d9edff"
          opacity: item.active || area.containsMouse ? 1.0 : 0.92
        }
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
      color: root.darkStyle
             ? (item.active ? "#ffffff" : area.containsMouse ? "#BBBBBB" : "#999999")
             : (item.active || area.containsMouse ? ThemeBridge.text : ThemeBridge.textDim)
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
    RToolTip {
      shown: area.containsMouse && (root.expanded ? item.tip !== "" : true)
      text: item.tip !== "" ? item.tip : item.label
      delay: 600
    }
  }

  Rectangle {
    id: panel
    anchors.left: parent.left
    anchors.top: parent.top
    anchors.bottom: parent.bottom
    width: root.width
    color: root.darkStyle ? "transparent" : ThemeBridge.bg
    Behavior on color { ColorAnimation { duration: ThemeBridge.medMs } }
    clip: true

    Rectangle {
      anchors.fill: parent
      visible: !root.darkStyle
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

    ColumnLayout {
      anchors.left: parent.left
      anchors.leftMargin: 11
      anchors.top: parent.top
      anchors.topMargin: 2
      anchors.bottom: parent.bottom
      anchors.bottomMargin: 11
      width: Math.max(0, panel.width - 22)
      spacing: 2

      NavItem { label: "Favorites"; iconName: "star"; toneKey: "favorites"; active: LibraryModel.viewType === "favorites"; onClicked: LibraryModel.showFavorites(); onContextRequested: (x, y) => root.openSectionMenu("", "", x, y) }
      NavItem { label: "Recent"; iconName: "clock"; toneKey: "recent"; active: LibraryModel.viewType === "recent"; onClicked: LibraryModel.showRecent(); onContextRequested: (x, y) => root.openSectionMenu("", "", x, y) }

      Rectangle {  // a small divider instead of the heading on the compact rail
        visible: !root.expanded
        Layout.alignment: Qt.AlignHCenter
        Layout.topMargin: 10
        Layout.bottomMargin: 4
        width: 24
        height: 1
        radius: 1
        color: root.darkStyle ? Qt.rgba(1, 1, 1, 0.12) : ThemeBridge.border
      }

      Text {
        id: collectionsHeading
        visible: root.expanded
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
        model: root.visibleSections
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

      NavItem {
        label: "Collapse sidebar"
        tip: root.expanded ? "Collapse sidebar" : "Expand sidebar"
        toneKey: "sidebarToggle"
        toggleLogo: true
        Accessible.role: Accessible.Button
        Accessible.name: root.expanded ? "Collapse sidebar" : "Expand sidebar"
        onClicked: SettingsBridge.sidebarCollapsed = !SettingsBridge.sidebarCollapsed
        onContextRequested: (x, y) => root.openSectionMenu("", "", x, y)
      }
      NavItem { label: "Big Picture"; pngName: "game"; toneKey: "bigPicture"; onClicked: root.bigPictureClicked(); onContextRequested: (x, y) => root.openSectionMenu("", "", x, y) }
      NavItem { label: "Settings"; iconName: "sliders"; toneKey: "settings"; onClicked: root.settingsClicked(); onContextRequested: (x, y) => root.openSectionMenu("", "", x, y) }
    }
  }

  // ---- right-click menu of the sidebar
  RMenu {
    id: sectionMenu
    property string targetId: ""
    property string targetName: ""
    readonly property bool custom: root.isCustomSection(targetId)
    readonly property bool builtIn: root.isBuiltInSection(targetId)
    RMenuItem {
      text: "New collection…"
      onTriggered: sectionEdit.startCreate()
    }
    RMenuItem {
      text: "Hide from sidebar"
      visible: sectionMenu.builtIn && !root.isSectionHidden(sectionMenu.targetId)
      height: visible ? implicitHeight : 0
      onTriggered: root.hideSection(sectionMenu.targetId)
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
    RMenuSeparator {}
    RMenuItem {
      text: "Manage sidebar…"
      iconName: "list"
      onTriggered: root.manageSidebarClicked()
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
      SurfaceGloss {}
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
      SurfaceGloss {}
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
