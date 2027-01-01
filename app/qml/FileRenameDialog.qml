import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Rancha

// Renames a real file (or folder) on disk and keeps the library, tags and watched folders in step.
// The disk rename runs on a worker thread so a slow drive never freezes the window.
Popup {
  id: root
  signal done()
  onAboutToShow: SoundBridge.play("open")
  onAboutToHide: SoundBridge.play("close")
  modal: true
  focus: true
  closePolicy: busy || activeToken !== "" ? Popup.NoAutoClose : Popup.CloseOnEscape
  anchors.centerIn: Overlay.overlay
  width: 460
  padding: 20

  property string itemId: ""
  property string fileName: ""
  property string error: ""
  property bool busy: false
  property string activeToken: ""
  property string progressText: ""
  readonly property string clean: field.text.trim()

  function start(id) {
    const item = LibraryModel.itemById(id)
    if (!item.id) return
    if (item.isShortcut) {
      LibraryModel.showStatus("Shortcuts point at their original file; rename the original instead.")
      return
    }
    itemId = id
    const parts = String(item.target || "").split(/[\\/]/).filter(p => p.length > 0)
    field.text = parts.length > 0 ? parts[parts.length - 1] : ""
    error = ""
    busy = false
    activeToken = ""
    progressText = ""
    open()
    field.forceActiveFocus()
    field.selectAll()
  }

  Connections {
    target: LibraryModel
    function onFileOperationProgress(token, text, fraction) {
      if (token === root.activeToken) root.progressText = text
    }
    function onFileOperationFinished(token, operation, ok, error, result) {
      if (token !== root.activeToken) return
      root.activeToken = ""
      root.busy = false
      root.progressText = ""
      if (!ok) {
        root.error = error
        return
      }
      root.done()
      root.close()
    }
  }

  function apply() {
    if (root.busy || root.activeToken !== "") return
    if (root.clean === "") { root.error = "Type a new name."; return }
    root.error = ""
    const token = "rename-" + Date.now() + "-" + Math.floor(Math.random() * 1000000)
    root.busy = true
    root.activeToken = token
    const problem = LibraryModel.renameFileAsync(root.itemId, root.clean, token)
    if (problem !== "") {
      root.busy = false
      root.activeToken = ""
      root.error = problem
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
      enabled: !root.busy && root.activeToken === ""
      onAccepted: root.apply()
    }
    Text {
      Layout.fillWidth: true
      visible: root.activeToken !== "" || root.progressText !== ""
      text: root.progressText !== "" ? root.progressText : (LibraryModel.fileBusyText || "Renaming…")
      color: ThemeBridge.textDim
      font.pixelSize: 12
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
      RButton { text: "Cancel"; enabled: !root.busy && root.activeToken === ""; onClicked: root.close() }
      RButton {
        text: root.activeToken !== "" ? "Renaming…" : "Rename"
        enabled: root.clean !== "" && !root.busy && root.activeToken === ""
        primary: true
        onClicked: root.apply()
      }
    }
  }
}
