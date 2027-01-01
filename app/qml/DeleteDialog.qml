import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Rancha

// "DELETE …?": the destructive confirmation. Cancel has the keyboard focus so pressing Enter by accident
// deletes nothing. The actual files are moved to Rancha's Trash (kept for 30 days) and then permanently deleted.
// The slow disk work runs on a worker thread; the dialog shows progress and stays responsive.
Popup {
  id: root
  signal done()
  onAboutToShow: SoundBridge.play("open")
  onAboutToHide: SoundBridge.play("close")
  modal: true
  focus: true
  closePolicy: busy ? Popup.NoAutoClose : Popup.CloseOnEscape
  anchors.centerIn: Overlay.overlay
  width: 500
  padding: 20

  property var ids: []
  property int hidden: 0      // items inside the chosen collections that are not chosen themselves
  property var preview: ({ files: 0, sizeText: "0 B", missing: 0, collections: 0, items: 0 })
  property string heading: ""
  property bool busy: false
  property string error: ""
  property bool previewLoading: false
  property string previewError: ""
  property string previewToken: ""
  property string deleteToken: ""
  property string progressText: ""
  property real progress: 0

  function start(itemIds) {
    const valid = []
    for (const id of itemIds) {
      const item = LibraryModel.itemById(id)
      if (item.id && !item.isShortcut) valid.push(id)  // shortcuts are removed with Remove, not DELETE
    }
    ids = LibraryModel.deletable(valid)  // the main sections are kept
    if (ids.length === 0) return
    hidden = LibraryModel.countHidden(ids)
    preview = ({ files: 0, sizeText: "0 B", missing: 0, collections: 0, items: ids.length })
    heading = ids.length === 1 ? "DELETE “" + LibraryModel.itemById(ids[0]).name + "”?"
                               : "DELETE " + ids.length + " items?"
    error = ""
    previewError = ""
    progressText = ""
    progress = 0
    busy = false
    deleteToken = ""
    previewLoading = true
    previewToken = "preview-" + Date.now() + "-" + Math.floor(Math.random() * 1000000)
    open()
    cancelButton.forceActiveFocus()
    const problem = LibraryModel.previewDeleteAsync(ids, previewToken)
    if (problem !== "") {
      previewLoading = false
      previewToken = ""
      previewError = problem
    }
  }

  Connections {
    target: LibraryModel
    function onFileOperationProgress(token, text, fraction) {
      if (token !== root.deleteToken) return
      root.progressText = text
      root.progress = fraction
    }
    function onFileOperationFinished(token, operation, ok, error, result) {
      if (token === root.previewToken && operation === "preview") {
        root.previewToken = ""
        root.previewLoading = false
        if (ok) root.preview = result
        else root.previewError = error
        return
      }
      if (token === root.deleteToken && operation === "delete") {
        root.deleteToken = ""
        root.busy = false
        root.progressText = ""
        if (!ok) {
          root.error = error
          return
        }
        LibraryModel.clearSelection()
        root.done()
        root.close()
      }
    }
  }

  background: Rectangle { radius: ThemeBridge.radius; color: ThemeBridge.surface; border.color: ThemeBridge.border; SurfaceGloss {} }
  Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.45) }

  contentItem: ColumnLayout {
    spacing: 10
    RowLayout {
      spacing: 8
      Icon { name: "trash"; size: 20; color: "#ff7b7b" }
      Text {
        Layout.fillWidth: true
        text: root.heading
        color: ThemeBridge.text
        font.family: ThemeBridge.fontBold
        font.weight: Font.Bold
        font.pixelSize: 18
        elide: Text.ElideRight
      }
    }
    Text {
      visible: root.hidden > 0
      text: "This also deletes the " + root.hidden + (root.hidden === 1 ? " item" : " items")
            + (root.ids.length === 1 ? " inside it." : " inside the selected collections.")
      color: ThemeBridge.text
      font.pixelSize: 13
      wrapMode: Text.WordWrap
      Layout.fillWidth: true
    }
    Text {
      Layout.fillWidth: true
      visible: root.previewLoading
      text: "Checking the files on disk…"
      color: ThemeBridge.textDim
      font.pixelSize: 13
    }
    Text {
      Layout.fillWidth: true
      visible: !root.previewLoading && root.previewError === "" && (root.preview.files > 0 || root.preview.collections > 0)
      text: (root.preview.files > 0
             ? root.preview.files + (root.preview.files === 1 ? " file" : " files") + " (" + root.preview.sizeText + ")"
             : "No files on disk")
            + (root.preview.collections > 0 ? " · " + root.preview.collections + (root.preview.collections === 1 ? " folder" : " folders") : "")
      color: ThemeBridge.text
      font.pixelSize: 13
      wrapMode: Text.WordWrap
    }
    Text {
      Layout.fillWidth: true
      visible: !root.previewLoading && root.previewError !== ""
      text: root.previewError
      color: "#ffb454"
      font.pixelSize: 12
      wrapMode: Text.WordWrap
    }
    Text {
      Layout.fillWidth: true
      text: "This is not a library-only removal. The actual files are moved out of their place into Rancha's hidden Trash folder, "
            + "and are permanently deleted from your computer after 30 days. You can restore them from Settings › Trash during that time."
      color: ThemeBridge.textDim
      font.pixelSize: 13
      wrapMode: Text.WordWrap
    }
    ColumnLayout {
      Layout.fillWidth: true
      visible: root.busy || root.deleteToken !== ""
      spacing: 4
      RProgressBar { Layout.fillWidth: true; from: 0; to: 1; value: root.progress }
      Text {
        Layout.fillWidth: true
        text: root.progressText !== "" ? root.progressText : (LibraryModel.fileBusyText || "Working…")
        color: ThemeBridge.textDim
        font.pixelSize: 12
        elide: Text.ElideRight
      }
    }
    Text {
      visible: root.error !== ""
      text: root.error
      color: "#ff6b6b"
      font.pixelSize: 13
      wrapMode: Text.WordWrap
      Layout.fillWidth: true
    }
    RowLayout {
      Layout.fillWidth: true
      Item { Layout.fillWidth: true }
      RButton { id: cancelButton; text: "Cancel"; enabled: !root.busy && root.deleteToken === ""; onClicked: root.close() }
      RButton {
        text: root.busy || root.deleteToken !== "" ? "Working…" : "DELETE"
        enabled: !root.busy && root.deleteToken === ""
        danger: true
        onClicked: root.confirm()
      }
    }
  }

  function confirm() {
    if (root.busy || root.deleteToken !== "") return
    root.error = ""
    root.previewLoading = false
    root.previewToken = ""
    root.progressText = ""
    root.progress = 0
    const token = "delete-" + Date.now() + "-" + Math.floor(Math.random() * 1000000)
    root.busy = true
    root.deleteToken = token
    const problem = LibraryModel.deleteFilesAsync(root.ids, token)
    if (problem !== "") {
      root.busy = false
      root.deleteToken = ""
      root.error = problem
    }
  }
}
