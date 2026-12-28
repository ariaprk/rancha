import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtCore
import QtQuick.Effects
import Rancha

// "Find a cover online" / "Find a wallpaper online" (R8, port of OnlineArtDialog.tsx): choose a database, search a
// title, pick a picture. The first click selects a picture; a second click, a double click or Enter uses it.
// OnlineArtBridge downloads it to a temporary file and `picked` hands back the same {ok, url, width, height} map
// LibraryModel.openPicture gives, so the item editor sends it on to the crop step like a chosen file.
// Every control is one of the app's own (RButton, RTextField, Chip, RScrollBar): no default Qt widgets.
Popup {
  onAboutToShow: SoundBridge.play("open")
  onAboutToHide: SoundBridge.play("close")
  id: root
  modal: true
  focus: true
  closePolicy: downloading ? Popup.NoAutoClose : Popup.CloseOnEscape
  anchors.centerIn: Overlay.overlay
  width: Math.min(820, (Overlay.overlay ? Overlay.overlay.width : 900) - 40)
  height: Math.min(640, (Overlay.overlay ? Overlay.overlay.height : 700) - 40)
  padding: 20

  property string kind: "cover"     // cover | wallpaper
  property string itemKind: ""
  property string term: ""
  property var providers: []        // OnlineArtBridge.providers(itemKind)
  property var provider: null       // the chosen entry of `providers`
  property var games: null          // null = not searched yet
  property string gameId: ""
  property var images: null         // null = not loaded (yet)
  property var selected: null
  property bool busy: false
  property bool downloading: false
  property string error: ""
  // Answers with another ticket no longer matter (a newer search, another title, the dialog closed).
  property int searchTicket: -1
  property int imageTicket: -1
  property int downloadTicket: -1
  signal picked(var picture)

  Settings { id: memory; category: "onlineArt"; property string lastProvider: "" }

  function start(artKind, forItemKind, initialTerm) {
    kind = artKind
    itemKind = forItemKind
    term = initialTerm
    providers = OnlineArtBridge.providers(itemKind)
    provider = null
    games = null
    gameId = ""
    images = null
    selected = null
    busy = false
    downloading = false
    error = ""
    open()
  }
  function chooseProvider(info) {
    memory.lastProvider = info.id
    providers = OnlineArtBridge.providers(itemKind)  // a key typed in Settings meanwhile counts
    let fresh = info
    for (let i = 0; i < providers.length; ++i) if (providers[i].id === info.id) fresh = providers[i]
    provider = fresh
    games = null
    gameId = ""
    images = null
    selected = null
    error = ""
    if (provider.hasKey) search()
  }
  function signupHtml(line) {
    return String(line)
      .replace(/steamgriddb\.com/g, '<a href="https://www.steamgriddb.com">steamgriddb.com</a>')
      .replace(/themoviedb\.org/g, '<a href="https://www.themoviedb.org">themoviedb.org</a>')
      .replace(/Settings > API/g, '<a href="https://www.themoviedb.org/settings/api">Settings &gt; API</a>')
  }
  function backToDatabases() {
    searchTicket = -1
    imageTicket = -1
    provider = null
    busy = false
    error = ""
    providers = OnlineArtBridge.providers(itemKind)
  }
  function search() {
    if (!provider || term.trim() === "") return
    imageTicket = -1  // pictures of the previous title no longer matter
    busy = true
    error = ""
    images = null
    selected = null
    gameId = ""
    searchTicket = OnlineArtBridge.search(provider.id, term)
  }
  function loadImages(id) {
    gameId = id
    images = null
    selected = null
    error = ""
    imageTicket = OnlineArtBridge.listImages(provider.id, id, kind)
  }
  function useSelected(image) {
    const chosen = image || selected
    if (!provider || !chosen || downloading) return
    downloading = true
    error = ""
    const fallback = chosen.thumb && chosen.thumb !== chosen.url ? chosen.thumb : ""
    downloadTicket = OnlineArtBridge.download(provider.id, chosen.url, fallback)
  }
  onClosed: {
    searchTicket = -1
    imageTicket = -1
    downloadTicket = -1
    busy = false
    downloading = false
  }

  Connections {
    target: OnlineArtBridge
    function onSearchDone(ticket, found, message) {
      if (ticket !== root.searchTicket) return
      root.busy = false
      if (message !== "") { root.error = message; return }
      root.games = found
      if (found.length > 0) root.loadImages(found[0].id)
    }
    function onImagesDone(ticket, found, message) {
      if (ticket !== root.imageTicket) return
      if (message !== "") { root.error = message; return }
      root.images = found
    }
    function onDownloadDone(ticket, url, message) {
      if (ticket !== root.downloadTicket) return
      root.downloadTicket = -1
      root.downloading = false
      if (message !== "") { root.error = message; return }
      const picture = LibraryModel.openPicture(url)
      if (!picture.ok) { root.error = picture.error; return }
      root.close()
      root.picked(picture)
    }
  }

  // Enter uses the selected picture (unless the search box has the keyboard: there Enter searches).
  Shortcut {
    sequences: ["Return", "Enter"]
    enabled: root.opened && root.selected !== null && !root.downloading && !searchField.activeFocus
    onActivated: root.useSelected(null)
  }

  component Badge: Rectangle {
    property string label
    property string tone: ""  // "" | good | warn
    implicitWidth: badgeText.implicitWidth + 12
    implicitHeight: badgeText.implicitHeight + 4
    radius: height / 2
    color: tone === "good" ? Qt.rgba(0.3, 0.75, 0.45, 0.28) : tone === "warn" ? Qt.rgba(0.95, 0.65, 0.2, 0.28) : Qt.rgba(0.5, 0.5, 0.5, 0.22)
    Text { id: badgeText; anchors.centerIn: parent; text: parent.label; color: ThemeBridge.text; font.pixelSize: 11 }
  }
  component Dim: Text { color: ThemeBridge.textDim; font.pixelSize: 12; wrapMode: Text.WordWrap; Layout.fillWidth: true }

  background: Rectangle { radius: ThemeBridge.radius; color: ThemeBridge.surface; border.color: ThemeBridge.border; SurfaceGloss {} }
  Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.45) }

  contentItem: ColumnLayout {
    spacing: 10
    Text {
      text: root.kind === "cover" ? "Find a cover online" : "Find a wallpaper online"
      color: ThemeBridge.text
      font.family: ThemeBridge.fontBold
      font.weight: Font.DemiBold
      font.pixelSize: 17
    }

    // ---- 1. which database
    ColumnLayout {
      visible: root.provider === null
      Layout.fillWidth: true
      Layout.fillHeight: true
      spacing: 8
      Dim { text: "Which database should be searched?" }
      Repeater {
        model: root.providers
        delegate: Rectangle {
          id: providerRow
          required property var modelData
          required property int index
          Layout.fillWidth: true
          implicitHeight: providerColumn.implicitHeight + 18
          radius: ThemeBridge.radiusSmall
          color: providerArea.containsMouse ? ThemeBridge.surface2 : "transparent"
          border.width: 1
          border.color: providerArea.containsMouse ? ThemeBridge.tint : ThemeBridge.border
          activeFocusOnTab: true
          Keys.onReturnPressed: root.chooseProvider(providerRow.modelData)
          Keys.onEnterPressed: root.chooseProvider(providerRow.modelData)
          ColumnLayout {
            id: providerColumn
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            anchors.leftMargin: 12
            anchors.rightMargin: 12
            spacing: 3
            RowLayout {
              spacing: 6
              Text { text: providerRow.modelData.name; color: ThemeBridge.text; font.pixelSize: 14; font.weight: Font.DemiBold }
              Badge { visible: providerRow.index === 0; label: "Recommended"; tone: "good" }
              Badge { visible: providerRow.index !== 0 && providerRow.modelData.id === memory.lastProvider; label: "Used last" }
              Badge { visible: providerRow.modelData.needsKey && !providerRow.modelData.hasKey; label: "Key needed"; tone: "warn" }
              Item { Layout.fillWidth: true }
              Icon { name: "chevR"; size: 15; color: ThemeBridge.textDim }
            }
            Text { text: providerRow.modelData.about; color: ThemeBridge.textDim; font.pixelSize: 12; wrapMode: Text.Wrap; Layout.fillWidth: true }
          }
          MouseArea {
            id: providerArea
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: root.chooseProvider(providerRow.modelData)
          }
        }
      }
      Item { Layout.fillHeight: true }
    }

    // ---- 2a. the database needs a key that is not set yet
    ColumnLayout {
      visible: root.provider !== null && !root.provider.hasKey
      Layout.fillWidth: true
      Layout.fillHeight: true
      spacing: 8
      RButton { icon: "chevL"; text: "Databases"; onClicked: root.backToDatabases() }
      Text {
        text: "To search " + (root.provider ? root.provider.name : "") + " you need a free API key:"
        color: ThemeBridge.text
        font.pixelSize: 14
        wrapMode: Text.WordWrap
        Layout.fillWidth: true
      }
      Repeater {
        model: root.provider ? root.provider.signup : []
        delegate: Text {
          required property var modelData
          required property int index
          text: (index + 1) + ". " + root.signupHtml(modelData)
          textFormat: Text.RichText
          linkColor: ThemeBridge.tint
          onLinkActivated: (link) => Qt.openUrlExternally(link)
          color: ThemeBridge.text
          font.pixelSize: 13
          wrapMode: Text.WordWrap
          Layout.fillWidth: true
          HoverHandler { cursorShape: parent.hoveredLink !== "" ? Qt.PointingHandCursor : Qt.ArrowCursor }
        }
      }
      Dim { text: "The key stays on this computer. The app only talks to " + (root.provider ? root.provider.name : "") + " when you search." }
      Item { Layout.fillHeight: true }
    }

    // ---- 2b. search and pick
    ColumnLayout {
      visible: root.provider !== null && root.provider.hasKey
      enabled: !root.downloading
      Layout.fillWidth: true
      Layout.fillHeight: true
      spacing: 8
      RowLayout {
        spacing: 10
        RButton { icon: "chevL"; text: "Databases"; onClicked: root.backToDatabases() }
        Text { text: root.provider ? root.provider.name : ""; color: ThemeBridge.text; font.pixelSize: 14; font.weight: Font.DemiBold }
      }
      RowLayout {
        Layout.fillWidth: true
        spacing: 8
        RTextField {
          id: searchField
          Layout.fillWidth: true
          placeholderText: "Title"
          text: root.term
          onTextEdited: root.term = text
          onAccepted: root.search()
        }
        RButton {
          primary: true
          text: root.busy ? "Searching…" : "Search"
          enabled: !root.busy && root.term.trim() !== ""
          onClicked: root.search()
        }
      }
      Dim { visible: root.busy; text: "Searching…" }
      Dim { visible: !root.busy && root.games !== null && root.games.length === 0; text: "Nothing found with that name. Try a shorter name." }
      RScrollView {
        id: gamesScroll
        visible: root.games !== null && root.games.length > 0
        Layout.fillWidth: true
        Layout.preferredHeight: Math.min(gamesFlow.implicitHeight, 96)
        contentWidth: availableWidth
        clip: true
        Flow {
          id: gamesFlow
          width: gamesScroll.availableWidth
          spacing: 6
          Repeater {
            model: root.games || []
            delegate: Chip {
              required property var modelData
              label: modelData.name + (modelData.year ? " (" + modelData.year + ")" : "") + (modelData.note ? " · " + modelData.note : "")
              selected: modelData.id === root.gameId
              onClicked: root.loadImages(modelData.id)
            }
          }
        }
      }
      Dim { visible: root.gameId !== "" && root.images === null && root.error === ""; text: "Loading pictures…" }
      Dim {
        visible: root.images !== null && root.images.length === 0
        text: "No " + (root.kind === "cover" ? "covers" : "wallpapers") + " found here for this title. Try another database."
      }
      Dim {
        visible: root.images !== null && root.images.length > 0
        text: "Click a picture to select it, then click it again (or press Enter) to use it."
      }
      GridView {
        id: grid
        visible: root.images !== null && root.images.length > 0
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        readonly property real thumbWidth: root.kind === "cover" ? 120 : 220
        readonly property real thumbHeight: root.kind === "cover" ? 180 : 124
        cellWidth: Math.floor(width / Math.max(1, Math.floor(width / (thumbWidth + 10))))
        cellHeight: thumbHeight + 10
        model: root.images || []
        SmoothWheel { flickable: grid }
        delegate: Item {
          id: thumb
          required property var modelData
          width: grid.cellWidth
          height: grid.cellHeight
          readonly property bool isSelected: root.selected !== null && root.selected.id === modelData.id
          Rectangle {
            id: thumbFrame
            anchors.centerIn: parent
            width: grid.thumbWidth
            height: grid.thumbHeight
            radius: ThemeBridge.radiusSmall
            color: Qt.rgba(0, 0, 0, 0.25)
            border.width: thumb.isSelected ? 3 : 1
            border.color: thumb.isSelected ? ThemeBridge.tint : ThemeBridge.border
            // A rounded mask over the picture: clip only cuts a square corner, so the sharp picture used to stick
            // out of the rounded frame. The mask matches the inner edge of the selection border.
            Rectangle {
              id: thumbMask
              anchors.fill: parent
              anchors.margins: thumbFrame.border.width
              radius: Math.max(0, thumbFrame.radius - thumbFrame.border.width)
              visible: false
              layer.enabled: true
              layer.smooth: true
            }
            Image {
              id: thumbImage
              anchors.fill: parent
              anchors.margins: thumbFrame.border.width
              source: thumb.modelData.thumb
              sourceSize.width: Math.round(grid.thumbWidth * 2)
              sourceSize.height: Math.round(grid.thumbHeight * 2)
              fillMode: Image.PreserveAspectCrop
              visible: status === Image.Ready
              asynchronous: true
              smooth: true
              layer.enabled: visible
              layer.smooth: true
              layer.effect: MultiEffect {
                maskEnabled: true
                maskSource: thumbMask
                maskThresholdMin: 0.5
                maskSpreadAtMin: 1.0
              }
            }
          }
          MouseArea {
            anchors.fill: thumbFrame
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: {
              if (thumb.isSelected) root.useSelected(thumb.modelData)
              else root.selected = thumb.modelData
            }
            onDoubleClicked: root.useSelected(thumb.modelData)
            RToolTip {
              shown: containsMouse && thumb.modelData.width > 0 && thumb.modelData.height > 0
              text: thumb.modelData.width + " × " + thumb.modelData.height
              delay: 500
            }
          }
        }
      }
      Dim { visible: root.downloading; text: "Downloading the picture…" }
    }

    Text { visible: root.error !== ""; text: root.error; color: "#ff6b6b"; font.pixelSize: 13; wrapMode: Text.WordWrap; Layout.fillWidth: true }

    RowLayout {
      Layout.fillWidth: true
      spacing: 8
      Item { Layout.fillWidth: true }
      RButton { text: "Cancel"; enabled: !root.downloading; onClicked: root.close() }
      RButton {
        visible: root.provider !== null && root.provider.hasKey
        primary: true
        enabled: root.selected !== null && !root.downloading
        text: root.downloading ? "Downloading…" : root.selected !== null ? "Use this picture" : "Select a picture first"
        onClicked: root.useSelected(null)
      }
    }
  }
}
