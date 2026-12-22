import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Rancha

// The left bar: brand, Home / All items / Favorites / Recent, the sections, and Big Picture / Settings at the bottom.
// It always sits collapsed at 72 px. Hovering over it slides it open over the page as a layer above the content
// (nothing beside it moves or resizes); leaving the bar returns it to the collapsed width.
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
  // The bar keeps the collapsed width in the layout; the panel inside opens over the page.
  implicitWidth: collapsedWidth
  color: "transparent"
  z: 100   // above the library, below the drag ghost (900), game screen (1100) and reader (1200)

  // The sidebar's font: Poppins, as in the Electron app.
  readonly property string navFamily: ThemeBridge.fontMedium  // Poppins, as the Electron sidebar
  readonly property var sectionIcons: ({
    "games": "video-game", "reading": "book", "video": "play", "apps": "apps", "music": "music"
  })

  component NavItem: Rectangle {
    id: item
    property string label
    property string iconName       // a line icon
    property string pngName        // or a designed icon (file name without .png)
    property string tip: ""
    property bool active: false
    property string dropId: ""     // takes dragged items ("@home" = Home); "" = not a drop target
    property string section: ""    // a section's id: its own colors when the icon color is "Colorful"
    readonly property var tone: ThemeBridge.iconTone === "colorful" && section !== "" ? (ThemeBridge.sectionTones[section] || null) : null
    readonly property bool dropHot: dropId !== "" && root.dropHot === dropId
    signal clicked
    Layout.fillWidth: true
    implicitHeight: 44
    radius: ThemeBridge.radiusSmall
    // .nav-item.reorder-hot: accent 28% and a 2 px accent outline
    border.width: dropHot ? 2 : 0
    border.color: ThemeBridge.accentColor
    color: dropHot ? Qt.rgba(ThemeBridge.accentColor.r, ThemeBridge.accentColor.g, ThemeBridge.accentColor.b, 0.28)
         : active ? Qt.rgba(ThemeBridge.accentColor.r, ThemeBridge.accentColor.g, ThemeBridge.accentColor.b, 0.20)
                  : (area.containsMouse ? Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.07) : "transparent")
    Behavior on color { ColorAnimation { duration: ThemeBridge.fastMs } }

    Rectangle {  // selection bar
      x: 0
      anchors.verticalCenter: parent.verticalCenter
      width: 3
      height: item.active ? parent.height - 18 : 0
      radius: 2
      color: ThemeBridge.accentColor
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
        color: ThemeBridge.iconTone === "white" || ThemeBridge.iconTone === "black" ? ThemeBridge.iconFrom : ThemeBridge.accentColor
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
    }
    MouseArea {
      id: area
      anchors.fill: parent
      hoverEnabled: true
      cursorShape: Qt.PointingHandCursor
      onClicked: { SoundBridge.play("tap"); item.clicked() }
    }
    RToolTip { shown: item.tip !== "" && area.containsMouse; text: item.tip; delay: 600 }
  }

  // The visible bar. It is as wide as the layout's 72 px at rest and opens to 250 px on hover; clip keeps the
  // hidden labels out of the page when collapsed, while the content stays laid out at full width.
  Rectangle {
    id: panel
    anchors.left: parent.left
    anchors.top: parent.top
    anchors.bottom: parent.bottom
    width: root.expanded ? root.expandedWidth : root.collapsedWidth
    // The theme's sidebar tone is translucent over the page; paint it over the solid background so the page
    // underneath does not show through while the bar is open as an overlay.
    color: ThemeBridge.bg
    Behavior on width { NumberAnimation { duration: ThemeBridge.medMs; easing.type: Easing.OutCubic } }
    Behavior on color { ColorAnimation { duration: ThemeBridge.medMs } }
    clip: true

    Rectangle {
      anchors.fill: parent
      color: ThemeBridge.sidebarColor
      Behavior on color { ColorAnimation { duration: ThemeBridge.medMs } }
    }

    // Entering any part of the bar opens it; leaving its bounds closes it again.
    HoverHandler { id: panelHover }

    DragArea { anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; height: 56 }  // the brand row moves the window

    ColumnLayout {
      anchors.left: parent.left
      anchors.leftMargin: 11
      anchors.top: parent.top
      anchors.topMargin: 0
      anchors.bottom: parent.bottom
      anchors.bottomMargin: 11
      width: root.expandedWidth - 22
      spacing: 2

      RowLayout {  // brand: as tall as the title bar (56 px)
        Layout.preferredHeight: 56
        Layout.bottomMargin: 4
        Layout.fillWidth: true
        Layout.leftMargin: 14
        spacing: 10
        Image {
          source: "../assets/icons/rancha-256.png"
          sourceSize.width: 56
          sourceSize.height: 56
          Layout.preferredWidth: 28
          Layout.preferredHeight: 28
          Layout.alignment: Qt.AlignVCenter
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
          opacity: root.expanded ? 1 : 0
          Behavior on opacity { NumberAnimation { duration: ThemeBridge.fastMs } }
        }
      }

      NavItem { id: navHome; dropId: "@home"; label: "Home"; iconName: "home"; active: LibraryModel.viewType === "folder" && LibraryModel.currentId === ""; onClicked: LibraryModel.open("") }
      NavItem { label: "All items"; iconName: "list"; active: LibraryModel.viewType === "all"; onClicked: LibraryModel.showAll() }
      NavItem { label: "Favorites"; iconName: "star"; active: LibraryModel.viewType === "favorites"; onClicked: LibraryModel.showFavorites() }
      NavItem { label: "Recent"; iconName: "clock"; active: LibraryModel.viewType === "recent"; onClicked: LibraryModel.showRecent() }

      Text {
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
      }

      Repeater {
        id: sectionRepeater
        model: LibraryModel.sections
        delegate: NavItem {
          required property var modelData
          dropId: modelData.id
          section: modelData.id
          label: modelData.name
          pngName: root.sectionIcons[modelData.id] || ""
          iconName: "folder"
          active: LibraryModel.breadcrumb.length > 0 && LibraryModel.breadcrumb[0].id === modelData.id
          onClicked: LibraryModel.open(modelData.id)
        }
      }

      Item { Layout.fillHeight: true }

      NavItem { label: "Video player"; iconName: "film"; tip: "Open the built-in video player"; onClicked: root.videoPlayerClicked() }
      NavItem { label: "Big Picture"; pngName: "game"; onClicked: root.bigPictureClicked() }
      NavItem { label: "Settings"; iconName: "sliders"; onClicked: root.settingsClicked() }
    }
  }

  // The mouse being anywhere on the visible bar opens it; leaving its bounds closes it.
  readonly property bool expanded: panelHover.hovered
}
