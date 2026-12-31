pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Rancha

// Assign the one group tag of the selected items (Video / Reading folder tags, or game tags).
// An existing tag can be picked from the chips or a new one typed; assigning a new tag creates it.
Popup {
  onAboutToShow: SoundBridge.play("open")
  onAboutToHide: SoundBridge.play("close")
  id: root
  modal: true
  focus: true
  anchors.centerIn: Overlay.overlay
  width: Math.min(500, Overlay.overlay ? Overlay.overlay.width - 40 : 500)
  padding: 20

  property var ids: []
  property string folderId: ""
  property var tags: []
  property string currentTag: ""
  property bool hasAnyTag: false
  property string error: ""
  readonly property bool gamesMode: folderId === "games"
  readonly property string clean: field.text.trim().replace(/\s+/g, " ")

  function start(itemIds, folder) {
    ids = (itemIds || []).slice()
    folderId = folder || (ids.length > 0 ? LibraryModel.groupTagFolderFor(ids[0]) : "")
    error = ""
    refresh()
    field.text = ids.length === 1 ? currentTag : ""
    open()
    field.forceActiveFocus()
  }
  function refresh() {
    tags = folderId === "" ? [] : LibraryModel.folderTagList(folderId)
    let first = ""
    let mixed = false
    let any = false
    for (let i = 0; i < ids.length; ++i) {
      const tag = LibraryModel.assignedGroupTag(ids[i])
      if (tag !== "") any = true
      if (i === 0) first = tag
      else if (tag !== first) mixed = true
    }
    hasAnyTag = any
    currentTag = mixed ? "" : first
  }
  function apply() {
    if (clean === "") return
    error = LibraryModel.assignGroupTag(ids, clean)
    if (error === "") close()
  }
  function clearTag() {
    error = LibraryModel.assignGroupTag(ids, "")
    if (error === "") close()
  }

  background: Rectangle { radius: ThemeBridge.radius; color: ThemeBridge.surface; border.color: ThemeBridge.border; SurfaceGloss {} }
  Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.45) }

  contentItem: ColumnLayout {
    spacing: 10
    Text {
      Layout.fillWidth: true
      text: root.ids.length === 1 ? "Add a tag" : "Add a tag to " + root.ids.length + " items"
      color: ThemeBridge.text
      font.family: ThemeBridge.fontBold
      font.weight: Font.Bold
      font.pixelSize: 18
    }
    Text {
      Layout.fillWidth: true
      color: ThemeBridge.textDim
      font.pixelSize: 12
      wrapMode: Text.WordWrap
      text: "Each item has one tag. Pick a tag below or type a new one; a new name is created in this folder."
    }
    RTextField {
      id: field
      Layout.fillWidth: true
      maximumLength: 60
      placeholderText: root.gamesMode ? "Pick or type a game tag" : "Pick or type a tag"
      onAccepted: root.apply()
    }
    Text {
      Layout.fillWidth: true
      visible: root.tags.length === 0
      text: root.gamesMode ? "No game tags yet. Type a new one above." : "No tags in this folder yet. Type a new one above, or create them with the Tags button."
      color: ThemeBridge.textDim
      font.pixelSize: 12
      wrapMode: Text.WordWrap
    }
    Flickable {
      id: chipsFlick
      Layout.fillWidth: true
      Layout.preferredHeight: Math.min(180, chipsFlow.implicitHeight)
      visible: root.tags.length > 0
      contentWidth: width
      contentHeight: chipsFlow.implicitHeight
      clip: true
      boundsBehavior: Flickable.StopAtBounds
      ScrollBar.vertical: RScrollBar { policy: chipsFlick.contentHeight > chipsFlick.height ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff }
      SmoothWheel { flickable: chipsFlick }
      Flow {
        id: chipsFlow
        width: chipsFlick.width
        spacing: 6
        Repeater {
          model: root.tags
          delegate: Chip {
            required property var modelData
            label: modelData.tag + (modelData.count > 0 ? "  " + modelData.count : "") + (modelData.builtin === true ? "  ·  built-in" : "")
            tip: modelData.count + (modelData.count === 1 ? " item" : " items")
            selected: modelData.tag.toLowerCase() === root.clean.toLowerCase()
            onClicked: { field.text = modelData.tag; field.forceActiveFocus() }
          }
        }
      }
    }
    Text {
      Layout.fillWidth: true
      visible: root.currentTag !== ""
      text: "Current tag: " + root.currentTag
      color: ThemeBridge.textDim
      font.pixelSize: 12
    }
    Text {
      Layout.fillWidth: true
      visible: root.error !== ""
      text: root.error
      color: "#ff6b6b"
      font.pixelSize: 12
      wrapMode: Text.WordWrap
    }
    RowLayout {
      Layout.fillWidth: true
      spacing: 8
      RButton {
        visible: root.hasAnyTag
        text: "Remove tag"
        onClicked: root.clearTag()
      }
      Item { Layout.fillWidth: true }
      RButton { text: "Cancel"; onClicked: root.close() }
      RButton {
        primary: true
        icon: "tag"
        text: "Apply"
        enabled: root.clean !== ""
        onClicked: root.apply()
      }
    }
  }
}
