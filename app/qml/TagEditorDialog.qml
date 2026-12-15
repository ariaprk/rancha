import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import Rancha

// "Edit tags" (R11): the tags and the cover of the songs picked in the song list (right-click > Edit tags).
// One song: every field. Several songs: a field they don't share shows "Several values" and is only written when
// the user types into it. The cover can come from a picture file or from the Cover Art Archive (MusicBrainz search
// by artist + album). TagEditorBridge does the TagLib and network work; `saved` tells the page which songs changed.
Popup {
  id: root
  onAboutToShow: SoundBridge.play("open")
  onAboutToHide: SoundBridge.play("close")
  modal: true
  focus: true
  closePolicy: Popup.CloseOnEscape
  anchors.centerIn: Overlay.overlay
  width: Math.min(900, (Overlay.overlay ? Overlay.overlay.width : 940) - 40)
  height: Math.min(660, (Overlay.overlay ? Overlay.overlay.height : 700) - 40)
  padding: 20

  property var songs: []          // [{itemId, path, ...}] from SongListModel.songsAt
  property var info: ({})         // TagEditorBridge.readCommon
  property var mixed: []
  property var touched: ({})      // field -> true once the user typed into it
  property string coverPreview: ""
  property string coverChoice: "keep"  // keep | online | file | remove
  property string coverUrl: ""         // online: the downloaded picture's URL; file: the picture file
  property var covers: null            // null = not searched yet
  property var thumbs: ({})            // thumbUrl -> data: URL
  property string selectedRelease: ""
  property bool searching: false
  property bool downloading: false
  property string error: ""
  property int searchTicket: -1
  property int downloadTicket: -1
  property var thumbTickets: ({})      // ticket -> thumbUrl
  signal saved(var itemIds)

  readonly property var paths: songs.map(s => s.path)
  readonly property bool several: songs.length > 1

  function start(list) {
    songs = list.filter(s => s && s.path)
    if (songs.length === 0) return
    info = TagEditorBridge.readCommon(paths)
    mixed = info.mixed || []
    touched = ({})
    for (const f of fieldsModel) f.target.text = valueText(f.key)
    coverPreview = several && mixed.indexOf("cover") >= 0 ? "" : TagEditorBridge.coverDataUrl(songs[0].path)
    coverChoice = "keep"
    coverUrl = ""
    covers = null
    thumbs = ({})
    selectedRelease = ""
    searching = false
    downloading = false
    error = info.ok ? "" : qsTr("Some of these files can't be read as songs.")
    searchTicket = -1
    downloadTicket = -1
    thumbTickets = ({})
    open()
    titleField.forceActiveFocus()
  }
  function valueText(key) {
    if (mixed.indexOf(key) >= 0) return ""
    const v = info[key]
    if (typeof v === "number") return v > 0 ? String(v) : ""
    return v || ""
  }
  function placeholderFor(key) { return mixed.indexOf(key) >= 0 ? qsTr("Several values") : "" }
  function touch(key) {
    const t = Object.assign({}, touched)
    t[key] = true
    touched = t
  }
  function searchCovers() {
    error = ""
    searching = true
    covers = null
    selectedRelease = ""
    searchTicket = TagEditorBridge.searchCovers(artistField.text, albumField.text, titleField.text)
  }
  function pickRelease(c) {
    selectedRelease = c.releaseId
    downloading = true
    error = ""
    downloadTicket = TagEditorBridge.downloadCover(c.imageUrl)
  }
  function save() {
    const fields = {}
    for (const f of fieldsModel)
      if (!several || touched[f.key] || mixed.indexOf(f.key) < 0) {
        if (several && !touched[f.key]) continue  // several songs: only what the user changed
        fields[f.key] = f.target.text
      }
    let failed = []
    if (Object.keys(fields).length > 0) failed = failed.concat(TagEditorBridge.writeSongs(paths, fields))
    if (coverChoice === "online") failed = failed.concat(TagEditorBridge.applyCover(paths, coverUrl))
    else if (coverChoice === "file") failed = failed.concat(TagEditorBridge.applyCoverFile(paths, coverUrl))
    else if (coverChoice === "remove") failed = failed.concat(TagEditorBridge.removeCover(paths))
    const ids = songs.map(s => s.itemId)
    saved(ids)
    if (failed.length > 0) {
      const unique = failed.filter((p, i) => failed.indexOf(p) === i)
      error = qsTr("%n song(s) could not be saved (read-only, open elsewhere or not supported).", "", unique.length)
      SoundBridge.play("error")
      return
    }
    TagEditorBridge.clearDownloads()
    close()
  }
  onClosed: {
    searchTicket = -1
    downloadTicket = -1
    thumbTickets = ({})
    TagEditorBridge.clearDownloads()
  }

  Connections {
    target: TagEditorBridge
    function onSearchDone(ticket, found, message) {
      if (ticket !== root.searchTicket) return
      root.searching = false
      root.covers = found
      if (message !== "") root.error = message
      const tickets = {}
      for (const c of found) tickets[TagEditorBridge.downloadCover(c.thumbUrl)] = c.thumbUrl
      root.thumbTickets = tickets
    }
    function onCoverDownloaded(ticket, url, dataUrl, width, height, message) {
      if (root.thumbTickets[ticket] !== undefined) {
        if (message === "") {
          const t = Object.assign({}, root.thumbs)
          t[url] = dataUrl
          root.thumbs = t
        }
        return
      }
      if (ticket !== root.downloadTicket) return
      root.downloadTicket = -1
      root.downloading = false
      if (message !== "") { root.error = message; return }
      root.coverPreview = dataUrl
      root.coverChoice = "online"
      root.coverUrl = url
      root.error = ""
      sizeText.text = width + " × " + height
    }
  }

  FileDialog {
    id: pictureDialog
    title: qsTr("Choose a cover picture")
    nameFilters: [qsTr("Pictures (*.jpg *.jpeg *.png *.webp)")]
    onAccepted: {
      const url = selectedFile.toString()
      root.coverChoice = "file"
      root.coverUrl = url
      root.coverPreview = url
      sizeText.text = ""
    }
  }

  Shortcut {
    sequences: ["Ctrl+Return", "Ctrl+Enter", "Ctrl+S"]
    enabled: root.opened
    onActivated: root.save()
  }

  // The text fields, in the order of the form (target = the RTextField).
  readonly property var fieldsModel: [
    {key: "title", target: titleField}, {key: "artist", target: artistField}, {key: "album", target: albumField},
    {key: "albumArtist", target: albumArtistField}, {key: "genre", target: genreField}, {key: "year", target: yearField},
    {key: "track", target: trackField}, {key: "trackTotal", target: trackTotalField}, {key: "disc", target: discField},
    {key: "discTotal", target: discTotalField}, {key: "comment", target: commentField}
  ]

  background: Rectangle { radius: ThemeBridge.radius; color: ThemeBridge.surface; border.color: ThemeBridge.border }
  Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.45) }

  component Label2: Text {
    color: ThemeBridge.textDim
    font.pixelSize: 12
    Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
  }

  contentItem: ColumnLayout {
    spacing: 12

    RowLayout {
      Layout.fillWidth: true
      Text {
        text: root.several ? qsTr("Edit tags of %n songs", "", root.songs.length) : qsTr("Edit tags")
        color: ThemeBridge.text
        font.pixelSize: 18
        font.family: ThemeBridge.fontBold
        Layout.fillWidth: true
      }
      Text {
        visible: !root.several && root.info.format !== undefined
        text: (root.info.format || "").toUpperCase()
              + (root.info.bitrateKbps > 0 ? " · " + root.info.bitrateKbps + " kbps" : "")
              + (root.info.sampleRate > 0 ? " · " + (root.info.sampleRate / 1000).toFixed(1) + " kHz" : "")
        color: ThemeBridge.textDim
        font.pixelSize: 12
      }
    }

    RowLayout {
      Layout.fillWidth: true
      Layout.fillHeight: true
      spacing: 20

      // The fields.
      GridLayout {
        Layout.fillWidth: true
        Layout.alignment: Qt.AlignTop
        columns: 2
        columnSpacing: 10
        rowSpacing: 8

        Label2 { text: qsTr("Title") }
        RTextField { id: titleField; Layout.fillWidth: true; placeholderText: root.placeholderFor("title"); onTextEdited: root.touch("title") }
        Label2 { text: qsTr("Artist") }
        RTextField { id: artistField; Layout.fillWidth: true; placeholderText: root.placeholderFor("artist"); onTextEdited: root.touch("artist") }
        Label2 { text: qsTr("Album") }
        RTextField { id: albumField; Layout.fillWidth: true; placeholderText: root.placeholderFor("album"); onTextEdited: root.touch("album") }
        Label2 { text: qsTr("Album artist") }
        RTextField { id: albumArtistField; Layout.fillWidth: true; placeholderText: root.placeholderFor("albumArtist"); onTextEdited: root.touch("albumArtist") }
        Label2 { text: qsTr("Genre") }
        RTextField { id: genreField; Layout.fillWidth: true; placeholderText: root.placeholderFor("genre"); onTextEdited: root.touch("genre") }
        Label2 { text: qsTr("Year") }
        RTextField {
          id: yearField
          Layout.preferredWidth: 90
          placeholderText: root.placeholderFor("year")
          validator: IntValidator { bottom: 0; top: 9999 }
          onTextEdited: root.touch("year")
        }
        Label2 { text: qsTr("Track") }
        RowLayout {
          spacing: 6
          RTextField { id: trackField; Layout.preferredWidth: 64; placeholderText: root.placeholderFor("track"); validator: IntValidator { bottom: 0; top: 9999 }
            onTextEdited: root.touch("track") }
          Text { text: qsTr("of"); color: ThemeBridge.textDim; font.pixelSize: 12 }
          RTextField { id: trackTotalField; Layout.preferredWidth: 64; placeholderText: root.placeholderFor("trackTotal"); validator: IntValidator { bottom: 0; top: 9999 }
            onTextEdited: root.touch("trackTotal") }
          Item { width: 14 }
          Text { text: qsTr("Disc"); color: ThemeBridge.textDim; font.pixelSize: 12 }
          RTextField { id: discField; Layout.preferredWidth: 54; placeholderText: root.placeholderFor("disc"); validator: IntValidator { bottom: 0; top: 999 }
            onTextEdited: root.touch("disc") }
          Text { text: qsTr("of"); color: ThemeBridge.textDim; font.pixelSize: 12 }
          RTextField { id: discTotalField; Layout.preferredWidth: 54; placeholderText: root.placeholderFor("discTotal"); validator: IntValidator { bottom: 0; top: 999 }
            onTextEdited: root.touch("discTotal") }
        }
        Label2 { text: qsTr("Comment") }
        RTextField { id: commentField; Layout.fillWidth: true; placeholderText: root.placeholderFor("comment"); onTextEdited: root.touch("comment") }
        Item { width: 1 }
        Text {
          text: root.several ? qsTr("Only the fields you change are written into every song.")
                             : qsTr("An empty field removes that tag. Lyrics are edited in the lyrics pane.")
          color: ThemeBridge.textDim
          font.pixelSize: 11
          wrapMode: Text.Wrap
          Layout.fillWidth: true
        }
      }

      // The cover.
      ColumnLayout {
        Layout.preferredWidth: 340
        Layout.fillHeight: true
        spacing: 8

        RowLayout {
          spacing: 10
          Rectangle {
            width: 140; height: 140
            radius: ThemeBridge.radiusSmall
            color: ThemeBridge.surface2
            border.color: ThemeBridge.border
            clip: true
            Image {
              anchors.fill: parent
              anchors.margins: 1
              source: root.coverChoice === "remove" ? "" : root.coverPreview
              fillMode: Image.PreserveAspectCrop
              asynchronous: true
              sourceSize.width: 280
            }
            Text {
              anchors.centerIn: parent
              visible: root.coverChoice === "remove" || root.coverPreview === ""
              text: root.several && root.mixed.indexOf("cover") >= 0 && root.coverChoice === "keep"
                    ? qsTr("Several covers") : qsTr("No cover")
              color: ThemeBridge.textDim
              font.pixelSize: 12
            }
          }
          ColumnLayout {
            spacing: 6
            RButton { text: qsTr("Picture file…"); icon: "folder"; small: true; onClicked: pictureDialog.open() }
            RButton {
              text: qsTr("Remove cover"); small: true; danger: root.coverChoice === "remove"
              onClicked: root.coverChoice = root.coverChoice === "remove" ? "keep" : "remove"
            }
            RButton {
              text: qsTr("Undo cover change"); small: true
              visible: root.coverChoice !== "keep"
              onClicked: {
                root.coverChoice = "keep"
                root.coverUrl = ""
                root.selectedRelease = ""
                root.coverPreview = root.several && root.mixed.indexOf("cover") >= 0 ? "" : TagEditorBridge.coverDataUrl(root.songs[0].path)
              }
            }
            Text { id: sizeText; color: ThemeBridge.textDim; font.pixelSize: 11 }
          }
        }

        RowLayout {
          Layout.fillWidth: true
          Text {
            text: qsTr("Find the album cover online")
            color: ThemeBridge.text
            font.pixelSize: 13
            font.family: ThemeBridge.fontMedium
            Layout.fillWidth: true
          }
          RButton {
            text: root.searching ? qsTr("Searching…") : qsTr("Search")
            icon: "search"; small: true
            enabled: !root.searching && (albumField.text.trim() !== "" || titleField.text.trim() !== "")
            onClicked: root.searchCovers()
          }
        }
        Text {
          text: qsTr("MusicBrainz + Cover Art Archive. Sends only the artist and album.")
          color: ThemeBridge.textDim
          font.pixelSize: 11
          wrapMode: Text.Wrap
          Layout.fillWidth: true
        }

        GridView {
          id: coverGrid
          Layout.fillWidth: true
          Layout.fillHeight: true
          clip: true
          cellWidth: Math.floor(width / 3)
          cellHeight: cellWidth + 34
          model: root.covers || []
          ScrollBar.vertical: ScrollBar {}
          delegate: Item {
            required property var modelData
            width: coverGrid.cellWidth
            height: coverGrid.cellHeight
            Rectangle {
              anchors.fill: parent
              anchors.margins: 4
              radius: ThemeBridge.radiusSmall
              color: hover.containsMouse ? ThemeBridge.glassColor : "transparent"
              border.width: root.selectedRelease === modelData.releaseId ? 2 : 0
              border.color: ThemeBridge.accentColor
              ColumnLayout {
                anchors.fill: parent
                anchors.margins: 4
                spacing: 2
                Rectangle {
                  Layout.fillWidth: true
                  Layout.preferredHeight: width
                  color: ThemeBridge.surface2
                  radius: 4
                  clip: true
                  Image {
                    anchors.fill: parent
                    source: root.thumbs[modelData.thumbUrl] || ""
                    fillMode: Image.PreserveAspectCrop
                  }
                  Text {
                    anchors.centerIn: parent
                    visible: !root.thumbs[modelData.thumbUrl]
                    text: "♪"
                    color: ThemeBridge.textDim
                    font.pixelSize: 20
                  }
                }
                Text {
                  text: modelData.title
                  color: ThemeBridge.text
                  font.pixelSize: 11
                  elide: Text.ElideRight
                  Layout.fillWidth: true
                }
                Text {
                  text: [modelData.date.slice(0, 4), modelData.country].filter(s => s).join(" · ")
                  color: ThemeBridge.textDim
                  font.pixelSize: 10
                  elide: Text.ElideRight
                  Layout.fillWidth: true
                }
              }
              MouseArea {
                id: hover
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                enabled: !root.downloading
                onClicked: root.pickRelease(modelData)
                ToolTip.visible: containsMouse
                ToolTip.delay: 600
                ToolTip.text: modelData.title + (modelData.artist ? " — " + modelData.artist : "")
              }
            }
          }
          Text {
            anchors.centerIn: parent
            visible: root.covers !== null && root.covers.length === 0 && !root.searching
            text: qsTr("No cover found for this title and artist.")
            color: ThemeBridge.textDim
            font.pixelSize: 12
          }
          BusyIndicator { anchors.centerIn: parent; running: root.searching || root.downloading; visible: running }
        }
      }
    }

    RowLayout {
      Layout.fillWidth: true
      spacing: 8
      Text {
        text: root.error
        color: "#ff6b6b"
        font.pixelSize: 12
        wrapMode: Text.Wrap
        Layout.fillWidth: true
      }
      RButton { text: qsTr("Cancel"); onClicked: root.close() }
      RButton { text: qsTr("Save"); primary: true; enabled: !root.downloading; onClicked: root.save() }
    }
  }
}
