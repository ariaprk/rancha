import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import QtQuick.Layouts
import Rancha

// Home, "Quick Board" (Concept D): a greeting with Favorites / Recent shortcuts, five colored section tiles,
// a Continue panel with Resume buttons and a 3x2 grid of recently added items. Everything comes from the real
// library (LibraryModel.homeFeed). Panels stack when the page is narrow.
Item {
  id: root
  signal addFolderRequested
  signal addFilesRequested

  property var feed: ({})
  property bool ready: false
  property var continueItems: []
  property var recentItems: []
  property var counts: ({})
  property int total: 0

  readonly property int pad: width < 600 ? 16 : 26
  readonly property bool stacked: width < 860
  readonly property int recentGap: 10
  readonly property var continueShown: continueItems.slice(0, 4)
  readonly property var recentShown: recentItems.slice(0, 6)
  readonly property int sectionCols: width < 700 ? 3 : 5
  // The same designed icon names as Sidebar.sectionIcons, so Home and the sidebar show the same pictures.
  readonly property var sectionIcons: ({
    "games": "video-game", "reading": "book", "video": "play", "apps": "apps", "music": "music"
  })
  readonly property var sectionDefs: [
    { id: "games",   label: "Games",   rgb: [108, 140, 255], countKey: "games",   unit: "item" },
    { id: "video",   label: "Video",   rgb: [255, 154, 133], countKey: "videos",  unit: "item" },
    { id: "reading", label: "Reading", rgb: [246, 183, 86],  countKey: "reading", unit: "item" },
    { id: "music",   label: "Music",   rgb: [217, 112, 240], countKey: "music",   unit: "song" },
    { id: "apps",    label: "Apps",    rgb: [79, 220, 149],  countKey: "apps",    unit: "item" }
  ]

  function mediaType(item) {
    return item && item.mediaType ? item.mediaType : "collection"
  }
  function mediaLabel(item) {
    switch (root.mediaType(item)) {
      case "game": return "Game"
      case "app": return "App"
      case "video": return "Video"
      case "reading": return "Reading"
      case "music": return "Music"
      default: return "Item"
    }
  }
  function mediaIcon(item) {
    switch (root.mediaType(item)) {
      case "game": return root.sectionIcons.games
      case "app": return root.sectionIcons.apps
      case "video": return root.sectionIcons.video
      case "reading": return root.sectionIcons.reading
      case "music": return root.sectionIcons.music
      default: return ""
    }
  }
  function mediaColor(item) {
    switch (root.mediaType(item)) {
      case "game": return "#6c8cff"
      case "app": return "#4fdc95"
      case "video": return "#ff9a85"
      case "reading": return "#f6b756"
      case "music": return "#d970f0"
      default: return "#9aa7bd"
    }
  }
  function mediaInk(item) {
    switch (root.mediaType(item)) {
      case "game": return "#d7e0ff"
      case "app": return "#c7f7df"
      case "video": return "#ffe0d8"
      case "reading": return "#ffe7bd"
      case "music": return "#f7d3ff"
      default: return "#e6ebf5"
    }
  }
  function mediaBorder(item) {
    const c = Qt.color(root.mediaColor(item))
    return Qt.rgba(c.r, c.g, c.b, 0.5)
  }
  function sectionColor(def, second) {
    if (ThemeBridge.iconTone === "colorful") {
      const tone = ThemeBridge.sectionTones[def.id]
      if (tone) return second ? Qt.color(tone.to) : Qt.color(tone.from)
    }
    return second ? ThemeBridge.tintTo : ThemeBridge.tintFrom
  }
  function tileColor(def, alpha) {
    const c = root.sectionColor(def, false)
    return Qt.rgba(c.r, c.g, c.b, alpha)
  }
  function tileColorSolid(def) {
    return root.sectionColor(def, false)
  }
  function sectionCount(def) {
    const c = root.counts || {}
    return c[def.countKey] || 0
  }
  function sectionSub(def) {
    const n = root.sectionCount(def)
    if (n <= 0) return "Empty"
    return n + " " + def.unit + (n === 1 ? "" : "s")
  }
  function greeting() {
    const h = new Date().getHours()
    if (h < 5) return "Good night"
    if (h < 12) return "Good morning"
    if (h < 18) return "Good afternoon"
    return "Good evening"
  }
  function subtitle() {
    return "Your library at a glance — jump to a section or resume instantly"
  }
  function clamp01(v) {
    return Math.max(0, Math.min(1, v || 0))
  }
  function percentText(progress) {
    return Math.round(root.clamp01(progress) * 100) + "%"
  }
  function lastPlace(item) {
    if (!item || !item.location) return ""
    return String(item.location).split(" › ").pop()
  }
  function continueSub(item) {
    if (!item) return ""
    const parts = []
    if (item.artist) parts.push(item.artist + (item.album ? " · " + item.album : ""))
    else {
      const place = root.lastPlace(item)
      if (place !== "") parts.push(place)
    }
    if (item.progressText) parts.push(item.progressText)
    if (item.lastPlayed) parts.push(item.lastPlayed)
    if (parts.length === 0) parts.push(root.mediaLabel(item))
    return parts.slice(0, 3).join(" · ")
  }
  function tileSub(item) {
    if (!item) return ""
    if (item.artist) return item.artist + (item.album ? " · " + item.album : "")
    const place = root.lastPlace(item)
    if (place !== "") return place
    if (item.progressText) return item.progressText
    if (item.durationText) return item.durationText
    if (item.lastPlayed) return item.lastPlayed
    return root.mediaLabel(item)
  }
  function actionLabel(item) {
    if (!item) return "Open"
    if (item.progress > 0 && item.progress < 1) return "Resume"
    switch (root.mediaType(item)) {
      case "video": return "Watch"
      case "game": return "Play"
      case "reading": return "Read"
      case "music": return "Play"
      case "app": return "Open"
      default: return "Open"
    }
  }
  function recentTileW(gridW) {
    return Math.floor((Math.max(1, gridW) - 2 * root.recentGap) / 3)
  }
  function recentTileH(gridW) {
    const w = root.recentTileW(gridW)
    return Math.round(Math.min(170, Math.max(96, w * 1.02))) + 37
  }
  function resumeInk() {
    return ThemeBridge.isDark ? Qt.lighter(ThemeBridge.tint, 1.45)
                              : Qt.darker(ThemeBridge.tint, 1.25)
  }

  function refresh() {
    const f = LibraryModel.homeFeed()
    root.feed = f
    root.counts = f.counts || {}
    root.total = f.total || 0
    root.continueItems = f.continueItems || []
    root.recentItems = f.recentlyAdded || []
    root.ready = true
  }

  Component.onCompleted: refresh()
  onVisibleChanged: if (visible) refresh()

  Connections {
    target: LibraryModel
    function onDataReset() { if (root.visible) root.refresh() }
    function onBigPictureChanged() { if (root.visible) root.refresh() }
    function onLocationChanged() { if (root.visible) root.refresh() }
  }
  Connections {
    target: VideoPlayer
    function onActiveChanged() { if (!VideoPlayer.active && root.visible) root.refresh() }
  }

  Flickable {
    id: scroll
    anchors.fill: parent
    clip: true
    contentWidth: width
    contentHeight: body.height + 44
    boundsBehavior: Flickable.StopAtBounds
    ScrollBar.vertical: RScrollBar {}
    SmoothWheel {
      flickable: scroll
    }

    Column {
      id: body
      x: root.pad
      y: 20
      width: scroll.width - 2 * root.pad
      spacing: 15

      // Greeting + Favorites / Recent shortcuts
      RowLayout {
        visible: root.ready && root.total > 0
        width: parent.width
        spacing: 11
        height: 38

        Text {
          text: root.greeting()
          color: ThemeBridge.text
          font.family: ThemeBridge.fontBold
          font.weight: Font.DemiBold
          font.pixelSize: 24
          font.letterSpacing: -0.3
          Layout.alignment: Qt.AlignBottom
        }
        Text {
          visible: root.width >= 680
          text: root.subtitle()
          color: ThemeBridge.textDim
          font.pixelSize: 13
          elide: Text.ElideRight
          Layout.fillWidth: true
          Layout.alignment: Qt.AlignBottom
          Layout.bottomMargin: 3
        }
        Item { Layout.fillWidth: true; visible: root.width < 680 }
        HeaderChip {
          icon: "list"
          label: "All items"
          Layout.alignment: Qt.AlignBottom
          Layout.bottomMargin: 2
          onClicked: { SoundBridge.play("tap"); LibraryModel.showAll() }
        }
        HeaderChip {
          icon: "film"
          label: "Video player"
          Layout.alignment: Qt.AlignBottom
          Layout.bottomMargin: 2
          onClicked: { SoundBridge.play("tap"); VideoPlayer.show() }
        }
        HeaderChip {
          icon: "star"
          label: "Favorites"
          Layout.alignment: Qt.AlignBottom
          Layout.bottomMargin: 2
          onClicked: { SoundBridge.play("tap"); LibraryModel.showFavorites() }
        }
        HeaderChip {
          icon: "clock"
          label: "Recent"
          Layout.alignment: Qt.AlignBottom
          Layout.bottomMargin: 2
          onClicked: { SoundBridge.play("tap"); LibraryModel.showRecent() }
        }
      }

      // Five colored section tiles
      Grid {
        id: sectionGrid
        visible: root.ready && root.total > 0
        width: parent.width
        columns: root.sectionCols
        spacing: 10
        height: Math.ceil(root.sectionDefs.length / root.sectionCols) * 132
                + (Math.ceil(root.sectionDefs.length / root.sectionCols) - 1) * 10
        Repeater {
          model: root.sectionDefs
          delegate: SectionTile {
            required property var modelData
            def: modelData
            width: Math.floor((sectionGrid.width - (root.sectionCols - 1) * sectionGrid.spacing) / root.sectionCols)
            height: 132
          }
        }
      }

      // Empty library
      Rectangle {
        visible: root.ready && root.total === 0
        width: parent.width
        height: emptyContent.height + 64
        radius: 18
        color: ThemeBridge.cardColor
        border.width: 1
        border.color: ThemeBridge.border

        Column {
          id: emptyContent
          y: 32
          x: 28
          width: parent.width - 56
          spacing: 12

          Item {
            width: parent.width
            height: 66
            Rectangle {
              anchors.centerIn: parent
              width: 66
              height: 66
              radius: 33
              color: Qt.rgba(ThemeBridge.tintFrom.r, ThemeBridge.tintFrom.g, ThemeBridge.tintFrom.b, 0.16)
              Icon {
                anchors.centerIn: parent
                name: "folder"
                size: 28
                lineWidth: 2
                color: ThemeBridge.tintFrom
              }
            }
          }
          Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: "Your library is ready for its first item"
            color: ThemeBridge.text
            font.family: ThemeBridge.fontBold
            font.weight: Font.Bold
            font.pixelSize: 21
            wrapMode: Text.WordWrap
          }
          Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: "Add a folder of games, films, manga, books or music — or pick a few files. Whatever you add will show up here."
            color: ThemeBridge.textDim
            font.pixelSize: 13
            lineHeight: 1.2
            wrapMode: Text.WordWrap
          }
          Item {
            width: parent.width
            height: btnRow.height + 6
            Row {
              id: btnRow
              anchors.horizontalCenter: parent.horizontalCenter
              y: 6
              spacing: 9

              Rectangle {
                height: 38
                radius: 11
                width: addFolderRow.implicitWidth + 32
                gradient: Gradient {
                  GradientStop { position: 0.0; color: ThemeBridge.tintFrom }
                  GradientStop { position: 1.0; color: ThemeBridge.tintTo }
                }
                scale: addFolderMouse.pressed ? 0.96 : (addFolderMouse.containsMouse ? 1.03 : 1.0)
                Behavior on scale { NumberAnimation { duration: ThemeBridge.fastMs } }
                Row {
                  id: addFolderRow
                  anchors.centerIn: parent
                  spacing: 7
                  Icon { anchors.verticalCenter: parent.verticalCenter; name: "plus"; size: 16; lineWidth: 2.4; color: ThemeBridge.tintInk }
                  Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Add a folder"
                    color: ThemeBridge.tintInk
                    font.family: ThemeBridge.fontBold
                    font.weight: Font.Bold
                    font.pixelSize: 13
                  }
                }
                MouseArea {
                  id: addFolderMouse
                  anchors.fill: parent
                  hoverEnabled: true
                  cursorShape: Qt.PointingHandCursor
                  onClicked: { SoundBridge.play("tap"); root.addFolderRequested() }
                }
              }
              Rectangle {
                height: 38
                radius: 11
                width: addFilesRow.implicitWidth + 28
                color: addFilesMouse.containsMouse
                       ? Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.12)
                       : Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.06)
                border.width: 1
                border.color: ThemeBridge.border
                Row {
                  id: addFilesRow
                  anchors.centerIn: parent
                  spacing: 6
                  Icon { anchors.verticalCenter: parent.verticalCenter; name: "plus"; size: 15; lineWidth: 2.2; color: ThemeBridge.text }
                  Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Add files"
                    color: ThemeBridge.text
                    font.family: ThemeBridge.fontMedium
                    font.weight: Font.Medium
                    font.pixelSize: 13
                  }
                }
                MouseArea {
                  id: addFilesMouse
                  anchors.fill: parent
                  hoverEnabled: true
                  cursorShape: Qt.PointingHandCursor
                  onClicked: { SoundBridge.play("tap"); root.addFilesRequested() }
                }
              }
            }
          }
        }
      }

      // Continue + Recently added
      Item {
        id: mainArea
        visible: root.ready && root.total > 0
        width: parent.width
        height: root.stacked ? contPanel.height + 16 + recentPanel.height
                             : Math.max(contPanel.height, recentPanel.height)
        readonly property real leftW: root.stacked ? width : Math.round((width - 16) * 0.592)
        readonly property real rightW: root.stacked ? width : width - 16 - leftW

        Item {
          id: contPanel
          x: 0
          y: 0
          width: mainArea.leftW
          height: contCol.height

          Column {
            id: contCol
            width: parent.width
            spacing: 10

            PanelHeader {
              width: parent.width
              title: "Continue"
              pill: root.continueItems.length + " in progress"
              linkText: "See all"
              onLinkClicked: { SoundBridge.play("tap"); LibraryModel.showRecent() }
            }

            Column {
              visible: root.continueShown.length > 0
              width: parent.width
              spacing: 8
              Repeater {
                model: root.continueShown
                delegate: ContinueRow {
                  required property var modelData
                  item: modelData
                  width: parent.width
                }
              }
            }

            Rectangle {
              visible: root.continueShown.length === 0
              width: parent.width
              height: 132
              radius: 14
              color: ThemeBridge.cardColor
              border.width: 1
              border.color: ThemeBridge.border
              Column {
                anchors.centerIn: parent
                width: parent.width - 40
                spacing: 6
                Icon {
                  anchors.horizontalCenter: parent.horizontalCenter
                  name: "play"
                  size: 22
                  lineWidth: 1.8
                  color: ThemeBridge.textDim
                }
                Text {
                  anchors.horizontalCenter: parent.horizontalCenter
                  text: "Nothing in progress yet"
                  color: ThemeBridge.text
                  font.family: ThemeBridge.fontBold
                  font.weight: Font.DemiBold
                  font.pixelSize: 14
                }
                Text {
                  width: parent.width
                  horizontalAlignment: Text.AlignHCenter
                  text: "Open a game, film, book or song and it will wait for you here."
                  color: ThemeBridge.textDim
                  font.pixelSize: 11
                  wrapMode: Text.WordWrap
                }
              }
            }
          }
        }

        Item {
          id: recentPanel
          x: root.stacked ? 0 : mainArea.leftW + 16
          y: root.stacked ? contPanel.height + 16 : 0
          width: mainArea.rightW
          height: recentCol.height

          Column {
            id: recentCol
            width: parent.width
            spacing: 10

            PanelHeader {
              width: parent.width
              title: "Recently added"
              linkText: "View library"
              onLinkClicked: { SoundBridge.play("tap"); LibraryModel.showAll() }
            }

            Grid {
              id: recentGrid
              width: parent.width
              columns: 3
              spacing: root.recentGap
              height: Math.ceil(Math.max(1, root.recentShown.length) / 3) * root.recentTileH(recentGrid.width)
                      + (Math.ceil(Math.max(1, root.recentShown.length) / 3) - 1) * root.recentGap
              Repeater {
                model: root.recentShown
                delegate: RecentTile {
                  required property var modelData
                  item: modelData
                  width: root.recentTileW(recentGrid.width)
                }
              }
            }
          }
        }
      }
    }
  }

  // A plain pill shortcut in the greeting ("Favorites", "Recent").
  component HeaderChip: Rectangle {
    id: chip
    property string icon: ""
    property string label: ""
    signal clicked
    implicitWidth: chipRow.implicitWidth + 24
    implicitHeight: 30
    radius: 15
    color: chipMouse.containsMouse ? Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.14)
                                   : ThemeBridge.pillColor
    border.width: 1
    border.color: chipMouse.containsMouse ? Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.35)
                                          : ThemeBridge.border
    Behavior on color { ColorAnimation { duration: ThemeBridge.fastMs } }

    Row {
      id: chipRow
      anchors.centerIn: parent
      spacing: 6
      Icon {
        anchors.verticalCenter: parent.verticalCenter
        name: chip.icon
        size: 13
        lineWidth: 1.9
        color: ThemeBridge.textDim
      }
      Text {
        anchors.verticalCenter: parent.verticalCenter
        text: chip.label
        color: ThemeBridge.text
        font.family: ThemeBridge.fontMedium
        font.weight: Font.Medium
        font.pixelSize: 12
      }
    }
    MouseArea {
      id: chipMouse
      anchors.fill: parent
      hoverEnabled: true
      cursorShape: Qt.PointingHandCursor
      onClicked: chip.clicked()
    }
  }

  // One colored section tile ("Games", "Video", ...).
  component SectionTile: Rectangle {
    id: tile
    property var def
    readonly property bool hovered: tileMouse.containsMouse
    readonly property int count: root.sectionCount(def)

    radius: 15
    antialiasing: true
    color: ThemeBridge.cardColor
    border.width: 1
    border.color: hovered ? root.tileColor(def, 0.52) : ThemeBridge.border
    scale: hovered ? 1.018 : 1.0
    Behavior on scale { NumberAnimation { duration: ThemeBridge.fastMs; easing.type: Easing.OutCubic } }
    Behavior on border.color { ColorAnimation { duration: ThemeBridge.fastMs } }

    // diagonal-looking tint: color from the top-left fading into the card (only with the background glow on)
    Rectangle {
      anchors.fill: parent
      radius: parent.radius
      antialiasing: true
      visible: ThemeBridge.ambientStrength > 0
      gradient: Gradient {
        orientation: Gradient.Horizontal
        GradientStop { position: 0.0; color: root.tileColor(tile.def, tile.hovered ? 0.25 : 0.19) }
        GradientStop { position: 0.62; color: "transparent" }
      }
    }
    Rectangle {
      anchors.fill: parent
      radius: parent.radius
      antialiasing: true
      visible: tile.hovered && ThemeBridge.ambientStrength > 0
      gradient: Gradient {
        orientation: Gradient.Vertical
        GradientStop { position: 0.0; color: root.tileColor(tile.def, 0.16) }
        GradientStop { position: 0.7; color: "transparent" }
      }
    }

    Item {
      anchors.fill: parent
      anchors.leftMargin: 14
      anchors.rightMargin: 12
      anchors.topMargin: 14
      anchors.bottomMargin: 14

      RowLayout {
        anchors.fill: parent
        spacing: 14

        SectionIcon {
          Layout.preferredWidth: 48
          Layout.preferredHeight: 48
          Layout.alignment: Qt.AlignVCenter
          size: 48
          source: "../assets/icons/" + root.sectionIcons[tile.def.id] + ".png"
          tint: root.sectionColor(tile.def, false)
          tint2: root.sectionColor(tile.def, true)
        }

        ColumnLayout {
          Layout.fillWidth: true
          Layout.alignment: Qt.AlignVCenter
          spacing: 3
          Text {
            Layout.fillWidth: true
            text: tile.def.label
            color: ThemeBridge.text
            font.family: ThemeBridge.fontBold
            font.weight: Font.DemiBold
            font.pixelSize: 17
            elide: Text.ElideRight
          }
          Text {
            Layout.fillWidth: true
            text: root.sectionSub(tile.def)
            color: ThemeBridge.textDim
            font.pixelSize: 12
            elide: Text.ElideRight
          }
        }

        Icon {
          Layout.alignment: Qt.AlignVCenter
          name: "chevR"
          size: 16
          lineWidth: 2
          color: ThemeBridge.textDim
          opacity: tile.hovered ? 1.0 : 0.55
        }
      }
    }

    MouseArea {
      id: tileMouse
      anchors.fill: parent
      hoverEnabled: true
      cursorShape: Qt.PointingHandCursor
      onClicked: { SoundBridge.play("tap"); LibraryModel.open(tile.def.id) }
    }
  }

  // Header of a home panel: title, optional count pill and a "See all" style link.
  component PanelHeader: RowLayout {
    id: head
    property string title: ""
    property string pill: ""
    property string linkText: ""
    signal linkClicked
    height: 26
    spacing: 9

    Text {
      text: head.title
      color: ThemeBridge.text
      font.family: ThemeBridge.fontBold
      font.weight: Font.DemiBold
      font.pixelSize: 16
      font.letterSpacing: -0.1
      Layout.alignment: Qt.AlignVCenter
    }
    Rectangle {
      visible: head.pill !== ""
      height: 22
      radius: 11
      color: ThemeBridge.pillColor
      Layout.alignment: Qt.AlignVCenter
      implicitWidth: pillText.implicitWidth + 18
      Text {
        id: pillText
        anchors.centerIn: parent
        text: head.pill
        color: ThemeBridge.textDim
        font.pixelSize: 11
      }
    }
    Item { Layout.fillWidth: true }
    Rectangle {
      visible: head.linkText !== ""
      width: linkRow.implicitWidth + 12
      height: 24
      radius: ThemeBridge.radiusSmall
      color: linkMouse.containsMouse ? Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.08) : "transparent"
      Layout.alignment: Qt.AlignVCenter
      Row {
        id: linkRow
        anchors.centerIn: parent
        spacing: 3
        Text {
          anchors.verticalCenter: parent.verticalCenter
          text: head.linkText
          color: ThemeBridge.textDim
          font.pixelSize: 12
        }
        Icon {
          anchors.verticalCenter: parent.verticalCenter
          name: "chevR"
          size: 14
          lineWidth: 2
          color: ThemeBridge.textDim
        }
      }
      MouseArea {
        id: linkMouse
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: head.linkClicked()
      }
    }
  }

  // One row of the Continue panel: thumb, title + badge, sub, progress and a Resume button.
  component ContinueRow: Rectangle {
    id: row
    property var item
    readonly property real prog: root.clamp01(item ? item.progress : 0)
    readonly property bool showProgress: (root.mediaType(row.item) === "reading"
                                          || root.mediaType(row.item) === "video") && row.prog > 0
    readonly property bool hovered: rowMouse.containsMouse

    height: 92
    radius: 14
    antialiasing: true
    color: ThemeBridge.cardColor
    border.width: 1
    border.color: hovered ? Qt.rgba(ThemeBridge.tintFrom.r, ThemeBridge.tintFrom.g, ThemeBridge.tintFrom.b, 0.45)
                          : ThemeBridge.border
    Behavior on border.color { ColorAnimation { duration: ThemeBridge.fastMs } }

    MouseArea {
      id: rowMouse
      anchors.fill: parent
      hoverEnabled: true
      cursorShape: Qt.PointingHandCursor
      onClicked: {
        SoundBridge.play("tap")
        if (row.item) LibraryModel.activateItem(row.item.id)
      }
    }

    RowLayout {
      anchors.fill: parent
      anchors.leftMargin: 13
      anchors.rightMargin: 13
      spacing: 12

      HomeCover {
        Layout.preferredWidth: 64
        Layout.preferredHeight: 64
        Layout.alignment: Qt.AlignVCenter
        item: row.item
        corner: 11
        border.width: 1
        border.color: ThemeBridge.border
      }

      ColumnLayout {
        Layout.fillWidth: true
        Layout.alignment: Qt.AlignVCenter
        spacing: 2

        RowLayout {
          Layout.fillWidth: true
          spacing: 7
          Text {
            Layout.fillWidth: true
            text: row.item ? (row.item.name || "") : ""
            color: ThemeBridge.text
            font.family: ThemeBridge.fontBold
            font.weight: Font.DemiBold
            font.pixelSize: 14
            elide: Text.ElideRight
          }
          KindPill {
            item: row.item
            small: true
            Layout.alignment: Qt.AlignVCenter
          }
        }
        Text {
          Layout.fillWidth: true
          text: root.continueSub(row.item)
          color: ThemeBridge.textDim
          font.pixelSize: 11
          elide: Text.ElideRight
        }
        RowLayout {
          visible: row.showProgress
          Layout.fillWidth: true
          Layout.topMargin: 4
          spacing: 8
          Rectangle {
            id: bar
            Layout.fillWidth: true
            Layout.maximumWidth: 260
            Layout.preferredHeight: 4
            Layout.alignment: Qt.AlignVCenter
            radius: 2
            color: ThemeBridge.pillColor
            Rectangle {
              width: Math.round(bar.width * row.prog)
              height: parent.height
              radius: 2
              color: root.mediaColor(row.item)
            }
          }
          Text {
            Layout.preferredWidth: 32
            horizontalAlignment: Text.AlignRight
            text: root.percentText(row.prog)
            color: ThemeBridge.textDim
            font.pixelSize: 11
            Layout.alignment: Qt.AlignVCenter
          }
        }
      }

      Rectangle {
        id: resumeBtn
        readonly property bool hovered: resumeMouse.containsMouse
        Layout.preferredWidth: resumeRow.implicitWidth + 22
        Layout.preferredHeight: 30
        Layout.alignment: Qt.AlignVCenter
        radius: 9
        color: Qt.rgba(ThemeBridge.tintFrom.r, ThemeBridge.tintFrom.g, ThemeBridge.tintFrom.b,
                       resumeMouse.containsMouse ? 0.25 : 0.16)
        border.width: 1
        border.color: Qt.rgba(ThemeBridge.tintFrom.r, ThemeBridge.tintFrom.g, ThemeBridge.tintFrom.b,
                              resumeMouse.containsMouse ? 0.55 : 0.30)
        Behavior on color { ColorAnimation { duration: ThemeBridge.fastMs } }
        scale: resumeMouse.pressed ? 0.96 : 1.0
        Behavior on scale { NumberAnimation { duration: ThemeBridge.fastMs } }

        Row {
          id: resumeRow
          anchors.centerIn: parent
          spacing: 5
          Icon {
            anchors.verticalCenter: parent.verticalCenter
            name: "play"
            size: 11
            lineWidth: 1.8
            color: root.resumeInk()
          }
          Text {
            anchors.verticalCenter: parent.verticalCenter
            text: root.actionLabel(row.item)
            color: root.resumeInk()
            font.family: ThemeBridge.fontBold
            font.weight: Font.DemiBold
            font.pixelSize: 11
          }
        }
        MouseArea {
          id: resumeMouse
          anchors.fill: parent
          hoverEnabled: true
          cursorShape: Qt.PointingHandCursor
          onClicked: {
            SoundBridge.play("tap")
            if (row.item) LibraryModel.activateItem(row.item.id)
          }
        }
      }
    }
  }

  // One tile of the Recently added grid.
  component RecentTile: Item {
    id: tile
    property var item
    readonly property bool hovered: tileMouse.containsMouse
    readonly property real coverH: Math.round(Math.min(170, Math.max(96, width * 1.02)))
    height: coverH + 37

    HomeCover {
      anchors.left: parent.left
      anchors.right: parent.right
      anchors.top: parent.top
      height: tile.coverH
      item: tile.item
      corner: 11
      border.width: 1
      border.color: tile.hovered ? Qt.rgba(ThemeBridge.tintFrom.r, ThemeBridge.tintFrom.g, ThemeBridge.tintFrom.b, 0.65)
                                 : ThemeBridge.border
      Behavior on border.color { ColorAnimation { duration: ThemeBridge.fastMs } }
    }
    KindPill {
      anchors.left: parent.left
      anchors.top: parent.top
      anchors.leftMargin: 6
      anchors.topMargin: 6
      item: tile.item
      small: true
    }
    Text {
      x: 1
      y: tile.coverH + 6
      width: parent.width - 2
      height: 16
      text: tile.item ? (tile.item.name || "") : ""
      color: ThemeBridge.text
      font.family: ThemeBridge.fontBold
      font.weight: Font.DemiBold
      font.pixelSize: 11
      elide: Text.ElideRight
    }
    Text {
      x: 1
      y: tile.coverH + 23
      width: parent.width - 2
      height: 14
      text: root.tileSub(tile.item)
      color: ThemeBridge.textDim
      font.pixelSize: 10
      elide: Text.ElideRight
    }
    MouseArea {
      id: tileMouse
      anchors.fill: parent
      hoverEnabled: true
      cursorShape: Qt.PointingHandCursor
      onClicked: {
        SoundBridge.play("tap")
        if (tile.item) LibraryModel.activateItem(tile.item.id)
      }
    }
  }

  // Small colored media pill ("GAME", "VIDEO", ...), always readable over artwork.
  component KindPill: Rectangle {
    id: pill
    property var item
    property bool small: false
    height: small ? 19 : 21
    width: pillText.implicitWidth + (small ? 14 : 18)
    radius: height / 2
    color: Qt.rgba(0.04, 0.06, 0.1, 0.58)
    border.width: 1
    border.color: root.mediaBorder(pill.item)
    Text {
      id: pillText
      anchors.centerIn: parent
      text: root.mediaLabel(pill.item).toUpperCase()
      color: root.mediaInk(pill.item)
      font.family: ThemeBridge.fontBold
      font.weight: Font.Bold
      font.pixelSize: pill.small ? 9 : 10
      font.letterSpacing: 0.5
    }
  }

  // A rounded cover with the app's gradient fallback, initials and line icon.
  component HomeCover: Rectangle {
    id: cover
    property var item
    property real corner: 10
    readonly property bool artReady: covImage.status === Image.Ready
    radius: corner
    antialiasing: true
    color: "transparent"
    gradient: Gradient {
      GradientStop { position: 0.0; color: cover.artReady ? "transparent" : (cover.item && cover.item.topColor ? cover.item.topColor : "#38405a") }
      GradientStop { position: 1.0; color: cover.artReady ? "transparent" : (cover.item && cover.item.bottomColor ? cover.item.bottomColor : "#1d2233") }
    }
    Rectangle {
      anchors.fill: parent
      radius: cover.corner
      visible: !cover.artReady
      gradient: Gradient {
        orientation: Gradient.Horizontal
        GradientStop {
          position: 0.0
          color: cover.item && cover.item.glowColor
                 ? Qt.rgba(cover.item.glowColor.r, cover.item.glowColor.g, cover.item.glowColor.b, 0.34)
                 : "transparent"
        }
        GradientStop { position: 0.7; color: "transparent" }
      }
    }
    SectionIcon {
      anchors.centerIn: parent
      visible: !cover.artReady && cover.item && root.mediaIcon(cover.item) !== ""
      size: Math.max(14, Math.min(cover.width, cover.height) * 0.42)
      source: visible ? "../assets/icons/" + root.mediaIcon(cover.item) + ".png" : ""
      tint: Qt.rgba(1, 1, 1, 0.18)
      tint2: tint
    }
    Icon {
      anchors.centerIn: parent
      visible: !cover.artReady && (!cover.item || root.mediaIcon(cover.item) === "")
      name: "folder"
      size: Math.max(14, Math.min(cover.width, cover.height) * 0.42)
      lineWidth: 1.5
      color: Qt.rgba(1, 1, 1, 0.18)
    }
    Text {
      anchors.centerIn: parent
      visible: !cover.artReady
      text: cover.item ? (cover.item.initials || "") : ""
      color: Qt.rgba(1, 1, 1, 0.92)
      font.family: ThemeBridge.fontBold
      font.weight: Font.Bold
      font.pixelSize: Math.round(Math.max(10, Math.min(30, Math.min(cover.width, cover.height) * 0.34)))
      font.letterSpacing: 0.5
    }
    Rectangle {
      id: covMask
      anchors.fill: parent
      radius: cover.corner
      visible: false
      layer.enabled: true
      layer.smooth: true
    }
    Image {
      id: covImage
      anchors.fill: parent
      source: cover.item && cover.item.coverUrl ? cover.item.coverUrl : ""
      visible: status === Image.Ready
      asynchronous: true
      smooth: true
      fillMode: Image.PreserveAspectCrop
      // fixed decode size: a sourceSize that followed the card size reloaded the picture on every resize
      sourceSize.width: 600
      sourceSize.height: 900
      layer.enabled: visible
      layer.smooth: true
      layer.effect: MultiEffect {
        maskEnabled: true
        maskSource: covMask
        maskThresholdMin: 0.5
        maskSpreadAtMin: 1.0
      }
    }
  }
}
