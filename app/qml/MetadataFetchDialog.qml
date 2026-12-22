import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Rancha

// "Fetch metadata": search a title in the metadata databases (AniList, Steam, TVmaze, TMDB, SteamGridDB),
// pick the right match, review the details and artwork, and apply them to the item being edited.
//
// Step 1 (search): a search box, one chip per usable database, and the matches with a picture, year, kind and
// source. Step 2 (preview): the details that can be applied (name, description, tags) with tick boxes, the
// cover and wallpaper pictures to pick from, and one "Apply selected" button. Only what is ticked or picked is
// changed; the built-in pictures are downloaded, cropped with the item editor's own crop rules and saved as the
// item's cover/wallpaper, so the game screen gets a proper landscape wallpaper too.
Popup {
  onAboutToShow: SoundBridge.play("open")
  onAboutToHide: SoundBridge.play("close")
  id: root
  modal: true
  focus: true
  closePolicy: applying ? Popup.NoAutoClose : Popup.CloseOnEscape
  anchors.centerIn: Overlay.overlay
  width: Math.min(900, (Overlay.overlay ? Overlay.overlay.width : 980) - 40)
  height: Math.min(760, (Overlay.overlay ? Overlay.overlay.height : 820) - 40)
  padding: 20

  property string itemKind: "launchable"
  property string term: ""
  property var current: ({ name: "", description: "", tagsText: "" })
  property bool allowWallpaper: true

  // (re-read when the dialog opens: a key typed in Settings meanwhile counts)
  property var sources: []
  property var activeIds: []
  property string sourceFilter: ""   // "" = all sources
  property var candidates: null      // null = not searched yet
  property var shownCandidates: []
  property bool searching: false
  property string error: ""
  property int searchTicket: -1

  // ---- preview step
  property var chosen: null          // the candidate being previewed (null = search step)
  property var details: null         // {title, description, tags, info, covers, wallpapers}
  property bool loadingDetails: false
  property string detailsError: ""
  property int detailsTicket: -1
  property bool takeName: false
  property bool takeDescription: false
  property bool takeTags: false
  property var selectedCover: null
  property var selectedWallpaper: null
  property bool applying: false
  property string applyError: ""
  property int pendingTasks: 0
  property int coverTicket: -1
  property int wallpaperTicket: -1
  property string coverFile: ""
  property string coverUrl: ""
  property string wallpaperFile: ""
  property string wallpaperUrl: ""

  signal applied(var result)

  readonly property var shownCovers: details && details.covers ? details.covers.slice(0, 18) : []
  readonly property var shownWallpapers: details && details.wallpapers ? details.wallpapers.slice(0, 12) : []
  readonly property var missingKeyNames: sources.filter(s => s.needsKey && !s.hasKey).map(s => s.name)
  readonly property int chosenCount: (takeName ? 1 : 0) + (takeDescription ? 1 : 0) + (takeTags ? 1 : 0)
                                      + (selectedCover !== null ? 1 : 0)
                                      + (allowWallpaper && selectedWallpaper !== null ? 1 : 0)
  readonly property bool busy: searching || loadingDetails || applying

  function refreshSources() {
    sources = MetadataBridge.sources(itemKind)
    activeIds = sources.filter(s => !s.needsKey || s.hasKey).map(s => s.id)
  }

  function start(forKind, initialTerm, currentFields, withWallpaper) {
    itemKind = forKind
    term = initialTerm || ""
    current = currentFields || ({ name: "", description: "", tagsText: "" })
    allowWallpaper = withWallpaper === true
    refreshSources()
    sourceFilter = ""
    candidates = null
    shownCandidates = []
    chosen = null
    details = null
    loadingDetails = false
    detailsError = ""
    searching = false
    error = ""
    applyError = ""
    applying = false
    searchTicket = -1
    detailsTicket = -1
    coverTicket = -1
    wallpaperTicket = -1
    pendingTasks = 0
    open()
    if (term.trim() !== "" && activeIds.length > 0) Qt.callLater(() => root.search())
    else Qt.callLater(() => { if (root.opened && root.chosen === null) searchField.forceActiveFocus() })
  }

  function filterCandidates() {
    const list = candidates || []
    shownCandidates = sourceFilter === "" ? list : list.filter(c => c.source === sourceFilter)
  }
  function setFilter(id) {
    sourceFilter = id
    filterCandidates()
  }
  function search() {
    if (term.trim() === "" || searching) return
    refreshSources()
    if (activeIds.length === 0) {
      error = missingKeyNames.length > 0
            ? "Add a free API key for " + missingKeyNames.join(" or ") + " in Settings > Online covers, then try again."
            : "No metadata database fits this kind of item."
      return
    }
    searching = true
    error = ""
    candidates = null
    shownCandidates = []
    chosen = null
    details = null
    sourceFilter = ""
    searchTicket = MetadataBridge.search(term, activeIds)
  }
  function loadDetails(candidate) {
    if (!candidate) return
    chosen = candidate
    details = null
    loadingDetails = true
    detailsError = ""
    applyError = ""
    searchTicket = -1
    takeName = false
    takeDescription = false
    takeTags = false
    selectedCover = null
    selectedWallpaper = null
    detailsTicket = MetadataBridge.details(candidate.source, candidate.id)
  }
  function backToSearch() {
    detailsTicket = -1
    coverTicket = -1
    wallpaperTicket = -1
    applying = false
    pendingTasks = 0
    chosen = null
    details = null
    loadingDetails = false
    detailsError = ""
    applyError = ""
    selectedCover = null
    selectedWallpaper = null
  }
  function toggleCover(art) {
    if (applying) return
    selectedCover = (selectedCover !== null && selectedCover.url === art.url) ? null : art
  }
  function toggleWallpaper(art) {
    if (applying) return
    selectedWallpaper = (selectedWallpaper !== null && selectedWallpaper.url === art.url) ? null : art
  }
  function sameText(a, b) {
    return String(a || "").trim().toLowerCase() === String(b || "").trim().toLowerCase()
  }
  function receiveDetails(map) {
    details = map
    loadingDetails = false
    const title = map.title || ""
    const description = map.description || ""
    const tags = map.tags || []
    const cur = current || {}
    const curName = String(cur.name || "").trim()
    takeName = title !== "" && (curName === "" || sameText(curName, title))
    takeDescription = description !== "" && String(cur.description || "").trim() === ""
    takeTags = tags.length > 0 && String(cur.tagsText || "").trim() === ""
    selectedCover = (map.covers && map.covers.length > 0) ? map.covers[0] : null
    selectedWallpaper = (allowWallpaper && map.wallpapers && map.wallpapers.length > 0) ? map.wallpapers[0] : null
  }
  function storePicture(picture, shape) {
    if (!picture.ok) return picture.error
    const view = LibraryModel.cropStep(shape, picture.width, picture.height, {}, "fill", 0, 0)
    const saved = LibraryModel.saveCrop(picture.url, shape, view)
    if (!saved.ok) return saved.error
    if (shape === "wallpaper") { wallpaperFile = saved.file; wallpaperUrl = saved.url }
    else { coverFile = saved.file; coverUrl = saved.url }
    return ""
  }
  function taskFinished() {
    pendingTasks -= 1
    if (pendingTasks > 0) return
    applying = false
    if (applyError !== "") return
    const result = {}
    if (takeName && details && details.title) result.name = details.title
    if (takeDescription && details && details.description) result.description = details.description
    if (takeTags && details && details.tags && details.tags.length > 0) result.tags = details.tags
    if (coverFile !== "") { result.coverFile = coverFile; result.coverUrl = coverUrl }
    if (wallpaperFile !== "") { result.wallpaperFile = wallpaperFile; result.wallpaperUrl = wallpaperUrl }
    root.close()
    root.applied(result)
  }
  function apply() {
    if (applying || details === null) return
    applyError = ""
    coverFile = ""
    coverUrl = ""
    wallpaperFile = ""
    wallpaperUrl = ""
    const wantsCover = selectedCover !== null
    const wantsWallpaper = allowWallpaper && selectedWallpaper !== null
    if (!wantsCover && !wantsWallpaper) {
      pendingTasks = 0
      const result = {}
      if (takeName && details.title) result.name = details.title
      if (takeDescription && details.description) result.description = details.description
      if (takeTags && details.tags && details.tags.length > 0) result.tags = details.tags
      root.close()
      root.applied(result)
      return
    }
    applying = true
    pendingTasks = (wantsCover ? 1 : 0) + (wantsWallpaper ? 1 : 0)
    coverTicket = -1
    wallpaperTicket = -1
    if (wantsCover) coverTicket = MetadataBridge.download(chosen.source, selectedCover.url)
    if (wantsWallpaper) wallpaperTicket = MetadataBridge.download(chosen.source, selectedWallpaper.url)
  }
  onClosed: {
    searchTicket = -1
    detailsTicket = -1
    coverTicket = -1
    wallpaperTicket = -1
    searching = false
    loadingDetails = false
    applying = false
  }

  Connections {
    target: MetadataBridge
    function onSearchDone(ticket, found, message) {
      if (ticket !== root.searchTicket) return
      root.searchTicket = -1
      root.searching = false
      if (message !== "") {
        root.error = message
        root.candidates = []
        root.shownCandidates = []
        return
      }
      root.candidates = found
      root.filterCandidates()
    }
    function onDetailsDone(ticket, map, message) {
      if (ticket !== root.detailsTicket) return
      root.detailsTicket = -1
      root.loadingDetails = false
      if (message !== "") { root.detailsError = message; return }
      root.receiveDetails(map)
    }
    function onDownloadDone(ticket, url, message) {
      if (ticket === -1 || (ticket !== root.coverTicket && ticket !== root.wallpaperTicket)) return
      if (ticket === root.coverTicket) {
        root.coverTicket = -1
        if (message !== "") root.applyError = message
        else {
          const picture = LibraryModel.openPicture(url)
          const problem = root.storePicture(picture, "cover")
          if (problem !== "") root.applyError = problem
        }
        root.taskFinished()
      } else {
        root.wallpaperTicket = -1
        if (message !== "") root.applyError = message
        else {
          const picture = LibraryModel.openPicture(url)
          const problem = root.storePicture(picture, "wallpaper")
          if (problem !== "") root.applyError = problem
        }
        root.taskFinished()
      }
    }
  }

  Shortcut {
    sequences: ["Return", "Enter"]
    enabled: root.opened && root.chosen === null && !searchField.activeFocus && !root.searching && root.term.trim() !== ""
    onActivated: root.search()
  }

  background: Rectangle { radius: ThemeBridge.radius; color: ThemeBridge.surface; border.color: ThemeBridge.border }
  Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.45) }

  component Dim: Text { color: ThemeBridge.textDim; font.pixelSize: 12; wrapMode: Text.WordWrap; Layout.fillWidth: true }
  component SectionTitle: Text {
    color: ThemeBridge.text
    font.family: ThemeBridge.fontBold
    font.weight: Font.DemiBold
    font.pixelSize: 14
    Layout.fillWidth: true
    Layout.topMargin: 6
  }
  component Badge: Rectangle {
    property string label
    property string tone: ""
    implicitWidth: badgeText.implicitWidth + 12
    implicitHeight: badgeText.implicitHeight + 4
    radius: height / 2
    color: tone === "good" ? Qt.rgba(0.3, 0.75, 0.45, 0.28)
           : tone === "warn" ? Qt.rgba(0.95, 0.65, 0.2, 0.28)
           : Qt.rgba(0.5, 0.5, 0.5, 0.22)
    Text { id: badgeText; anchors.centerIn: parent; text: parent.label; color: ThemeBridge.text; font.pixelSize: 11 }
  }

  // One applicable detail: a tick box, the field's name and the new value.
  component MetaField: Rectangle {
    id: field
    property string label
    property string value
    property bool checked: false
    property bool available: true
    signal toggleRequested(bool next)
    visible: available
    Layout.fillWidth: true
    implicitHeight: fieldColumn.implicitHeight + 18
    radius: ThemeBridge.radiusSmall
    color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.04)
    border.width: 1
    border.color: ThemeBridge.border
    RowLayout {
      anchors.fill: parent
      anchors.leftMargin: 10
      anchors.rightMargin: 10
      anchors.topMargin: 8
      anchors.bottomMargin: 8
      spacing: 10
      RCheckBox {
        Layout.alignment: Qt.AlignTop
        checked: field.checked
        nextCheckState: function() { return checkState }
        onClicked: field.toggleRequested(!field.checked)
      }
      ColumnLayout {
        id: fieldColumn
        Layout.fillWidth: true
        spacing: 2
        Text {
          Layout.fillWidth: true
          text: field.label
          color: ThemeBridge.text
          font.pixelSize: 12
          font.weight: Font.DemiBold
        }
        Text {
          Layout.fillWidth: true
          text: field.value
          color: ThemeBridge.textDim
          font.pixelSize: 12
          wrapMode: Text.Wrap
          maximumLineCount: 4
          elide: Text.ElideRight
        }
      }
    }
    MouseArea {
      anchors.fill: parent
      acceptedButtons: Qt.LeftButton
      onClicked: field.toggleRequested(!field.checked)
      z: -1
    }
  }

  // One pickable picture tile (cover or wallpaper).
  component ArtTile: Rectangle {
    id: tile
    property var art
    property bool selected: false
    property real tileWidth: 86
    property real tileHeight: 124
    signal picked()
    width: tileWidth
    height: tileHeight
    radius: ThemeBridge.radiusSmall
    color: ThemeBridge.surface2
    border.width: selected ? 2.5 : 1
    border.color: selected ? ThemeBridge.accentColor : ThemeBridge.border
    clip: true
    Image {
      id: artImage
      anchors.fill: parent
      anchors.margins: tile.border.width
      source: tile.art ? (tile.art.thumb || tile.art.url || "") : ""
      sourceSize.width: Math.round(tile.tileWidth * 2)
      sourceSize.height: Math.round(tile.tileHeight * 2)
      fillMode: Image.PreserveAspectCrop
      asynchronous: true
      visible: status === Image.Ready
    }
    Icon {
      anchors.centerIn: parent
      visible: artImage.status !== Image.Ready
      name: "image"
      size: 26
      color: ThemeBridge.textDim
    }
    Rectangle {
      visible: tile.selected
      anchors.right: parent.right
      anchors.top: parent.top
      anchors.margins: 5
      width: 20
      height: 20
      radius: 10
      color: ThemeBridge.accentColor
      Icon { anchors.centerIn: parent; name: "check"; size: 12; color: "white"; lineWidth: 2.4 }
    }
    MouseArea {
      anchors.fill: parent
      hoverEnabled: true
      cursorShape: Qt.PointingHandCursor
      onClicked: tile.picked()
      RToolTip {
        shown: containsMouse && tile.art && tile.art.width > 0 && tile.art.height > 0
        text: tile.art.width + " × " + tile.art.height
        delay: 500
      }
    }
  }

  contentItem: ColumnLayout {
    spacing: 10

    // ---- header
    RowLayout {
      Layout.fillWidth: true
      spacing: 10
      RButton {
        visible: root.chosen !== null
        icon: "chevL"
        text: "Other matches"
        enabled: !root.applying
        onClicked: root.backToSearch()
      }
      ColumnLayout {
        Layout.fillWidth: true
        spacing: 1
        Text {
          Layout.fillWidth: true
          text: root.chosen === null ? "Fetch metadata" : (root.chosen.name || "")
          color: ThemeBridge.text
          font.family: ThemeBridge.fontBold
          font.weight: Font.Bold
          font.pixelSize: 18
          elide: Text.ElideRight
        }
        RowLayout {
          visible: root.chosen !== null
          spacing: 6
          Badge { label: root.chosen ? root.chosen.sourceName : "" }
          Badge { visible: root.chosen && root.chosen.year > 0; label: root.chosen ? String(root.chosen.year) : "" }
          Badge { visible: root.chosen && root.chosen.note !== ""; label: root.chosen ? root.chosen.note : "" }
          Text {
            visible: root.details && root.details.info !== ""
            text: root.details ? root.details.info : ""
            color: ThemeBridge.textDim
            font.pixelSize: 11
            elide: Text.ElideRight
            Layout.fillWidth: true
          }
        }
      }
    }

    // ================================================================ step 1: search and pick a match
    ColumnLayout {
      visible: root.chosen === null
      Layout.fillWidth: true
      Layout.fillHeight: true
      spacing: 8

      RowLayout {
        Layout.fillWidth: true
        spacing: 8
        RTextField {
          id: searchField
          Layout.fillWidth: true
          placeholderText: "Title to search for"
          text: root.term
          enabled: !root.searching
          onTextEdited: root.term = text
          onAccepted: root.search()
        }
        RButton {
          primary: true
          icon: "search"
          text: root.searching ? "Searching…" : "Search"
          enabled: !root.searching && root.term.trim() !== ""
          onClicked: root.search()
        }
      }
      RowLayout {
        visible: root.sources.length > 0
        Layout.fillWidth: true
        spacing: 6
        Text { text: "Sources"; color: ThemeBridge.textDim; font.pixelSize: 12 }
        Chip { label: "All"; selected: root.sourceFilter === ""; onClicked: root.setFilter("") }
        Repeater {
          model: root.sources.filter(s => !s.needsKey || s.hasKey)
          delegate: Chip {
            required property var modelData
            label: modelData.name
            selected: root.sourceFilter === modelData.id
            onClicked: root.setFilter(modelData.id)
          }
        }
        Item { Layout.fillWidth: true }
        Text {
          visible: root.missingKeyNames.length > 0
          text: root.missingKeyNames.join(", ") + " needs a key (Settings > Online covers)"
          color: ThemeBridge.textDim
          font.pixelSize: 11
        }
      }
      Dim { visible: root.searching; text: "Looking for matches…" }
      Dim {
        visible: !root.searching && root.candidates !== null && root.candidates.length === 0 && root.error === ""
        text: "No matches found. Try a shorter name or a different spelling."
      }
      Dim {
        visible: !root.searching && root.candidates !== null && root.candidates.length > 0 && root.shownCandidates.length === 0
        text: "No matches from this source."
      }

      ScrollView {
        visible: root.candidates !== null && root.shownCandidates.length > 0
        Layout.fillWidth: true
        Layout.fillHeight: true
        contentWidth: availableWidth
        clip: true
        ScrollBar.vertical: RScrollBar {}
        ColumnLayout {
          width: parent.width
          spacing: 6
          Repeater {
            model: root.shownCandidates
            delegate: Rectangle {
              id: candidateRow
              required property var modelData
              required property int index
              Layout.fillWidth: true
              implicitHeight: 76
              radius: ThemeBridge.radiusSmall
              color: rowArea.containsMouse ? ThemeBridge.surface2 : Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.03)
              border.width: 1
              border.color: rowArea.containsMouse ? ThemeBridge.accentColor : ThemeBridge.border
              RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 10
                anchors.rightMargin: 10
                spacing: 10
                Rectangle {
                  Layout.preferredWidth: 46
                  Layout.preferredHeight: 60
                  radius: 6
                  color: ThemeBridge.surface2
                  clip: true
                  Image {
                    id: candidateImage
                    anchors.fill: parent
                    source: candidateRow.modelData.thumb || ""
                    sourceSize.width: 92
                    sourceSize.height: 120
                    fillMode: Image.PreserveAspectCrop
                    asynchronous: true
                    visible: status === Image.Ready
                  }
                  Icon {
                    anchors.centerIn: parent
                    name: candidateRow.modelData.source === "steam" ? "gamepad" : "image"
                    size: 22
                    color: ThemeBridge.textDim
                    visible: candidateImage.status !== Image.Ready
                  }
                }
                ColumnLayout {
                  Layout.fillWidth: true
                  spacing: 3
                  Text {
                    Layout.fillWidth: true
                    text: candidateRow.modelData.name || ""
                    color: ThemeBridge.text
                    font.pixelSize: 14
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                  }
                  RowLayout {
                    spacing: 6
                    Badge { label: candidateRow.modelData.sourceName || ""; tone: "good" }
                    Badge { visible: candidateRow.modelData.year > 0; label: candidateRow.modelData.year > 0 ? String(candidateRow.modelData.year) : "" }
                    Badge { visible: (candidateRow.modelData.note || "") !== ""; label: candidateRow.modelData.note || "" }
                  }
                }
                Icon { name: "chevR"; size: 16; color: ThemeBridge.textDim }
              }
              MouseArea {
                id: rowArea
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: root.loadDetails(candidateRow.modelData)
              }
            }
          }
        }
      }
      Item { visible: root.candidates === null || root.shownCandidates.length === 0; Layout.fillHeight: true }
    }

    // ================================================================ step 2: preview and apply
    ColumnLayout {
      visible: root.chosen !== null
      Layout.fillWidth: true
      Layout.fillHeight: true
      spacing: 8
      Dim { visible: root.loadingDetails; text: "Loading details…" }

      ScrollView {
        visible: root.details !== null
        enabled: !root.applying
        Layout.fillWidth: true
        Layout.fillHeight: true
        contentWidth: availableWidth
        clip: true
        ScrollBar.vertical: RScrollBar {}
        ColumnLayout {
          width: parent.width
          spacing: 8

          SectionTitle { visible: root.details && (root.details.title !== "" || root.details.description !== "" || (root.details.tags && root.details.tags.length > 0)); text: "Details" }
          MetaField {
            label: "Name"
            value: root.details ? (root.details.title || "") : ""
            checked: root.takeName
            available: root.details !== null && (root.details.title || "") !== ""
            onToggleRequested: (next) => root.takeName = next
          }
          MetaField {
            label: "Description"
            value: root.details ? (root.details.description || "") : ""
            checked: root.takeDescription
            available: root.details !== null && (root.details.description || "") !== ""
            onToggleRequested: (next) => root.takeDescription = next
          }
          MetaField {
            label: "Tags (genres)"
            value: root.details && root.details.tags ? root.details.tags.join(", ") : ""
            checked: root.takeTags
            available: root.details !== null && root.details.tags && root.details.tags.length > 0
            onToggleRequested: (next) => root.takeTags = next
          }

          SectionTitle {
            visible: root.details !== null && (root.shownCovers.length > 0 || root.shownWallpapers.length > 0)
            text: "Artwork"
          }
          Text {
            Layout.fillWidth: true
            visible: root.details !== null && root.shownCovers.length > 0
            text: "Cover  ·  click to use it, click again to keep the current one"
            color: ThemeBridge.textDim
            font.pixelSize: 12
          }
          Flow {
            Layout.fillWidth: true
            visible: root.shownCovers.length > 0
            spacing: 8
            Repeater {
              model: root.shownCovers
              delegate: ArtTile {
                required property var modelData
                art: modelData
                tileWidth: 86
                tileHeight: 124
                selected: root.selectedCover !== null && root.selectedCover.url === modelData.url
                onPicked: root.toggleCover(modelData)
              }
            }
          }
          Text {
            Layout.fillWidth: true
            visible: root.allowWallpaper && root.shownWallpapers.length > 0
            text: "Wallpaper (game screen background)  ·  click to use it, click again to keep the current one"
            color: ThemeBridge.textDim
            font.pixelSize: 12
            wrapMode: Text.Wrap
          }
          Flow {
            Layout.fillWidth: true
            visible: root.allowWallpaper && root.shownWallpapers.length > 0
            spacing: 8
            Repeater {
              model: root.allowWallpaper ? root.shownWallpapers : []
              delegate: ArtTile {
                required property var modelData
                art: modelData
                tileWidth: 152
                tileHeight: 86
                selected: root.selectedWallpaper !== null && root.selectedWallpaper.url === modelData.url
                onPicked: root.toggleWallpaper(modelData)
              }
            }
          }
          Text {
            Layout.fillWidth: true
            visible: root.details !== null && root.shownCovers.length === 0 && (!root.allowWallpaper || root.shownWallpapers.length === 0)
            text: "No pictures were found for this title."
            color: ThemeBridge.textDim
            font.pixelSize: 12
          }
          Text {
            Layout.fillWidth: true
            visible: root.allowWallpaper && root.shownCovers.length > 0 && root.shownWallpapers.length === 0
            text: "No landscape wallpaper was found. The game screen will blur the cover instead."
            color: ThemeBridge.textDim
            font.pixelSize: 12
            wrapMode: Text.Wrap
          }
          Item { Layout.preferredHeight: 4 }
        }
      }
      Text {
        visible: root.detailsError !== ""
        text: root.detailsError
        color: "#ff6b6b"
        font.pixelSize: 13
        wrapMode: Text.WordWrap
        Layout.fillWidth: true
      }
      Item { visible: root.details === null; Layout.fillHeight: true }
    }

    Text {
      visible: root.error !== ""
      text: root.error
      color: "#ff6b6b"
      font.pixelSize: 13
      wrapMode: Text.WordWrap
      Layout.fillWidth: true
    }
    Text {
      visible: root.applyError !== ""
      text: root.applyError
      color: "#ff6b6b"
      font.pixelSize: 13
      wrapMode: Text.WordWrap
      Layout.fillWidth: true
    }

    RowLayout {
      Layout.fillWidth: true
      spacing: 8
      Text {
        visible: root.applying
        text: "Downloading and saving the pictures…"
        color: ThemeBridge.textDim
        font.pixelSize: 12
      }
      Item { Layout.fillWidth: true }
      RButton { text: "Cancel"; enabled: !root.applying; onClicked: root.close() }
      RButton {
        visible: root.chosen !== null && root.details !== null
        primary: true
        icon: "check"
        text: root.applying ? "Saving…" : (root.chosenCount > 0 ? "Apply " + root.chosenCount + " selected" : "Nothing selected")
        enabled: root.chosenCount > 0 && !root.applying
        onClicked: root.apply()
      }
    }
  }
}
