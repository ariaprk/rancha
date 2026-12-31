import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Rancha

// "DELETE …?": the destructive confirmation. Cancel has the keyboard focus so pressing Enter by accident
// deletes nothing. The actual files are moved to Rancha's Trash (kept for 30 days) and then permanently deleted.
Popup {
  id: root
  signal done()
  onAboutToShow: SoundBridge.play("open")
  onAboutToHide: SoundBridge.play("close")
  modal: true
  focus: true
  closePolicy: busy ? Popup.NoAutoClose : Popup.CloseOnEscape
  anchors.centerIn: Overlay.overlay
  width: 480
  padding: 20

  property var ids: []
  property int hidden: 0      // items inside the chosen collections that are not chosen themselves
  property var preview: ({ files: 0, sizeText: "0 B", missing: 0, collections: 0, items: 0 })
  property string heading: ""
  property bool busy: false
  property string error: ""

  function start(itemIds) {
    ids = LibraryModel.deletable(itemIds)  // the main sections are kept
    if (ids.length === 0) return
    hidden = LibraryModel.countHidden(ids)
    preview = LibraryModel.previewDelete(ids)
    heading = ids.length === 1 ? "DELETE “" + LibraryModel.itemById(ids[0]).name + "”?"
                               : "DELETE " + ids.length + " items?"
    error = ""
    busy = false
    open()
    cancelButton.forceActiveFocus()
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
      visible: root.preview.files > 0 || root.preview.collections > 0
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
      text: "This is not a library-only removal. The actual files are moved out of their place into Rancha's hidden Trash folder, "
            + "and are permanently deleted from your computer after 30 days. You can restore them from Settings › Trash during that time."
      color: ThemeBridge.textDim
      font.pixelSize: 13
      wrapMode: Text.WordWrap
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
      RButton { id: cancelButton; text: "Cancel"; enabled: !root.busy; onClicked: root.close() }
      RButton {
        text: root.busy ? "Working…" : "DELETE"
        enabled: !root.busy
        danger: true
        onClicked: {
          root.busy = true
          const problem = LibraryModel.deleteFiles(root.ids)
          root.busy = false
          if (problem !== "") { root.error = problem; return }
          LibraryModel.clearSelection()
          root.done()
          root.close()
        }
      }
    }
  }
}
