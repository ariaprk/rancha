import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import Rancha

// "Edit tags" (R11): the tags and the cover of the songs picked in the song list (right-click > Edit tags).
// One song: every field. Several songs: a field they don't share shows "Several values" and is only written when
// the user types into it. One song can also be fixed online: "Find tags" asks iTunes and MusicBrainz, and a click on a
// match fills the fields and brings its cover. The cover can also come from a picture file. TagEditorBridge does the
// TagLib and network work; `saved` tells the page which songs changed.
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
  property var thumbs: ({})            // thumbUrl -> data: URL (the small pictures of the matches)
  property bool downloading: false
  property string error: ""
  property int downloadTicket: -1
  property var thumbTickets: ({})      // ticket -> thumbUrl
  property var tagMatches: null        // online tag fix: null = not searched yet
  property bool tagSearching: false
  property int tagTicket: -1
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
    // A song with no tags at all: its file name stands in for the title, so the online fix has something to search.
    if (!several && fieldsModel.every(f => f.target.text === "")) {
      titleField.text = songs[0].path.split(/[\\/]/).pop().replace(/\.[^.]*$/, "")
      touch("title")
    }
    coverPreview = several && mixed.indexOf("cover") >= 0 ? "" : TagEditorBridge.coverDataUrl(songs[0].path)
    coverChoice = "keep"
    coverUrl = ""
    thumbs = ({})
    downloading = false
    error = info.ok ? "" : qsTr("Some of these files can't be read as songs.")
    downloadTicket = -1
    thumbTickets = ({})
    tagMatches = null
    tagSearching = false
    tagTicket = -1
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
  // Online tag fix: ask MusicBrainz and iTunes about the typed title / artist / album.
  function searchTags() {
    error = ""
    tagSearching = true
    tagMatches = null
    tagTicket = TagEditorBridge.searchTags(artistField.text, albumField.text, titleField.text)
  }
  // Puts a match into the fields. Only what the source knows is written; the rest stays as it is.
  // Nothing is saved until the user presses Save.
  function applyTag(c) {
    for (const f of fieldsModel) {
      const v = c[f.key]
      if (v === undefined || v === null) continue
      if (typeof v === "number" ? v <= 0 : String(v).trim() === "") continue
      f.target.text = String(v)
      touch(f.key)
    }
    // The cover comes along when the source has one (iTunes). It is only a pending change: "Undo cover change" drops it.
    if (c.coverUrl && c.coverUrl !== "") {
      downloading = true
      error = ""
      downloadTicket = TagEditorBridge.downloadCover(c.coverUrl)
    }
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
    downloadTicket = -1
    thumbTickets = ({})
    TagEditorBridge.clearDownloads()
  }

  Connections {
    target: TagEditorBridge
    function onTagsFound(ticket, matches, message) {
      if (ticket !== root.tagTicket) return
      root.tagSearching = false
      root.tagMatches = matches
      if (message !== "") root.error = message
      // The small pictures of the matches (a picture that is not there just leaves the note symbol).
      const tickets = {}
      const asked = {}
      for (const c of matches) {
        if (!c.thumbUrl || asked[c.thumbUrl]) continue
        asked[c.thumbUrl] = true
        tickets[TagEditorBridge.downloadCover(c.thumbUrl)] = c.thumbUrl
      }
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

  background: Rectangle { radius: ThemeBridge.radius; color: ThemeBridge.surface; border.color: ThemeBridge.border; SurfaceGloss {} }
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
        Layout.preferredWidth: 390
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
                root.coverPreview = root.several && root.mixed.indexOf("cover") >= 0 ? "" : TagEditorBridge.coverDataUrl(root.songs[0].path)
              }
            }
            Text { id: sizeText; color: ThemeBridge.textDim; font.pixelSize: 11 }
          }
        }

        // Fix tags and cover online (one song): one search; a click on a match fills the fields and brings its cover.
        // Save writes them.
        RowLayout {
          visible: !root.several
          Layout.fillWidth: true
          Text {
            text: qsTr("Fix tags and cover online")
            color: ThemeBridge.text
            font.pixelSize: 13
            font.family: ThemeBridge.fontMedium
            Layout.fillWidth: true
          }
          RButton {
            text: root.tagSearching ? qsTr("Searching…") : qsTr("Find tags")
            icon: "search"; small: true
            enabled: !root.tagSearching && titleField.text.trim() !== ""
            onClicked: root.searchTags()
          }
        }
        Text {
          visible: !root.several
          text: qsTr("iTunes + MusicBrainz. Sends only the title, artist and album. Pick a match, check the fields, then Save.")
          color: ThemeBridge.textDim
          font.pixelSize: 11
          wrapMode: Text.Wrap
          Layout.fillWidth: true
        }

        ListView {
          id: tagList
          visible: !root.several
          Layout.fillWidth: true
          Layout.fillHeight: true
          clip: true
          spacing: 2
          model: root.tagMatches || []
          ScrollBar.vertical: RScrollBar {}
          SmoothWheel { flickable: tagList }
          delegate: Rectangle {
            required property var modelData
            width: tagList.width
            height: 58
            radius: ThemeBridge.radiusSmall
            color: tagHover.containsMouse ? ThemeBridge.glassColor : "transparent"
            RowLayout {
              anchors.fill: parent
              anchors.margins: 4
              spacing: 8
              Rectangle {
                Layout.preferredWidth: 48
                Layout.preferredHeight: 48
                radius: 4
                color: ThemeBridge.surface2
                clip: true
                Image {
                  anchors.fill: parent
                  source: root.thumbs[modelData.thumbUrl] || ""
                  fillMode: Image.PreserveAspectCrop
                  asynchronous: true
                }
                Text {
                  anchors.centerIn: parent
                  visible: !root.thumbs[modelData.thumbUrl]
                  text: "♪"
                  color: ThemeBridge.textDim
                  font.pixelSize: 18
                }
              }
              ColumnLayout {
                Layout.fillWidth: true
                spacing: 1
                Text {
                  text: modelData.title + (modelData.artist ? " — " + modelData.artist : "")
                  color: ThemeBridge.text
                  font.pixelSize: 12
                  elide: Text.ElideRight
                  Layout.fillWidth: true
                }
                Text {
                  text: [modelData.album, modelData.year > 0 ? modelData.year : "", modelData.genre,
                         modelData.track > 0 ? "#" + modelData.track + (modelData.trackTotal > 0 ? "/" + modelData.trackTotal : "") : "",
                         modelData.source].filter(s => s !== "" && s !== undefined).join(" · ")
                  color: ThemeBridge.textDim
                  font.pixelSize: 10
                  elide: Text.ElideRight
                  Layout.fillWidth: true
                }
              }
            }
            MouseArea {
              id: tagHover
              anchors.fill: parent
              hoverEnabled: true
              cursorShape: Qt.PointingHandCursor
              onClicked: root.applyTag(modelData)
              RToolTip {
                shown: containsMouse
                delay: 600
                text: modelData.title + (modelData.artist ? " — " + modelData.artist : "") + (modelData.album ? "\n" + modelData.album : "")
              }
            }
          }
          Text {
            anchors.centerIn: parent
            visible: root.tagMatches !== null && root.tagMatches.length === 0 && !root.tagSearching
            text: qsTr("No match found online for this title and artist.")
            color: ThemeBridge.textDim
            font.pixelSize: 12
          }
          BusyIndicator { anchors.centerIn: parent; running: root.tagSearching || root.downloading; visible: running }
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
