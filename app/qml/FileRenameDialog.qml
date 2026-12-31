import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Rancha

// Renames a real file (or folder) on disk and keeps the library, tags and watched folders in step.
Popup {
  id: root
  signal done()
  onAboutToShow: SoundBridge.play("open")
  onAboutToHide: SoundBridge.play("close")
  modal: true
  focus: true
  closePolicy: Popup.CloseOnEscape
  anchors.centerIn: Overlay.overlay
  width: 460
  padding: 20

  property string itemId: ""
  property string fileName: ""
  property string error: ""
  readonly property string clean: field.text.trim()

  function start(id) {
    const item = LibraryModel.itemById(id)
    if (!item.id) return
    itemId = id
    const parts = String(item.target || "").split(/[\\/]/).filter(p => p.length > 0)
    field.text = parts.length > 0 ? parts[parts.length - 1] : ""
    error = ""
    open()
    field.forceActiveFocus()
    field.selectAll()
  }
  function apply() {
    if (root.clean === "") { root.error = "Type a new name."; return }
    root.error = LibraryModel.renameFile(root.itemId, root.clean)
    if (root.error === "") {
      root.done()
      root.close()
    }
  }

  background: Rectangle { radius: ThemeBridge.radius; color: ThemeBridge.surface; border.color: ThemeBridge.border; SurfaceGloss {} }
  Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.45) }

  contentItem: ColumnLayout {
    spacing: 10
    RowLayout {
      spacing: 8
      Icon { name: "edit"; size: 18; color: ThemeBridge.text }
      Text {
        Layout.fillWidth: true
        text: "Rename file"
        color: ThemeBridge.text
        font.family: ThemeBridge.fontBold
        font.weight: Font.Bold
        font.pixelSize: 18
      }
    }
    Text {
      Layout.fillWidth: true
      text: "The real file or folder on disk is renamed. Its library entry, tags, covers and reading progress stay with it."
      color: ThemeBridge.textDim
      font.pixelSize: 13
      wrapMode: Text.WordWrap
    }
    RTextField {
      id: field
      Layout.fillWidth: true
      placeholderText: "New name"
      onAccepted: root.apply()
    }
    Text {
      Layout.fillWidth: true
      visible: root.error !== ""
      text: root.error
      color: "#ff6b6b"
      font.pixelSize: 13
      wrapMode: Text.WordWrap
    }
    RowLayout {
      Layout.fillWidth: true
      Item { Layout.fillWidth: true }
      RButton { text: "Cancel"; onClicked: root.close() }
      RButton { text: "Rename"; enabled: root.clean !== ""; onClicked: root.apply() }
    }
  }
}
