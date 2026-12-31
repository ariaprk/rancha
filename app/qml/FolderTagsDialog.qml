pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Rancha

// Manage the group tags of one folder (Video / Reading) or the game tags (Games: Epic Games, Steam,
// Added manually + custom). Tags are listed in display order and can be moved up/down; custom tags can be
// deleted (which clears them from the items that had them), built-in game tags always exist.
Popup {
  onAboutToShow: SoundBridge.play("open")
  onAboutToHide: SoundBridge.play("close")
  id: root
  modal: true
  focus: true
  anchors.centerIn: Overlay.overlay
  width: Math.min(520, Overlay.overlay ? Overlay.overlay.width - 40 : 520)
  padding: 20

  property string folderId: ""
  property string folderName: ""
  property var tags: []
  property string pendingDelete: ""
  property string error: ""
  readonly property bool gamesMode: folderId === "games"
  readonly property string clean: field.text.trim().replace(/\s+/g, " ")

  function start(id, name) {
    folderId = id
    folderName = name || ""
    pendingDelete = ""
    error = ""
    field.text = ""
    refresh()
    open()
    field.forceActiveFocus()
  }
  function refresh() {
    if (folderId === "") tags = []
    else tags = LibraryModel.folderTagList(folderId)
  }
  function submitAdd() {
    if (clean === "") return
    error = LibraryModel.addFolderTag(folderId, clean)
    if (error === "") field.text = ""
    refresh()
  }
  function removeTag(tag) {
    const problem = LibraryModel.removeFolderTag(folderId, tag)
    pendingDelete = ""
    if (problem !== "") error = problem
    refresh()
  }
  function moveTag(tag, delta) {
    const problem = LibraryModel.moveFolderTag(folderId, tag, delta)
    if (problem !== "") error = problem
    refresh()
  }

  Connections {
    target: LibraryModel
    function onFolderTagsChanged() { if (root.opened) root.refresh() }
  }

  background: Rectangle { radius: ThemeBridge.radius; color: ThemeBridge.surface; border.color: ThemeBridge.border; SurfaceGloss {} }
  Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.45) }

  contentItem: ColumnLayout {
    spacing: 10
    Text {
      Layout.fillWidth: true
      text: root.gamesMode ? "Game tags" : (root.folderName !== "" ? "Tags of " + root.folderName : "Tags of this folder")
      color: ThemeBridge.text
      font.family: ThemeBridge.fontBold
      font.weight: Font.Bold
      font.pixelSize: 18
      elide: Text.ElideRight
    }
    Text {
      Layout.fillWidth: true
      color: ThemeBridge.textDim
      font.pixelSize: 12
      wrapMode: Text.WordWrap
      text: root.gamesMode
            ? "Games are grouped by these headers. Epic Games, Steam and Added manually always exist and can be moved but not deleted; add your own tags too. Each game has one tag."
            : "Create tags such as Season 1, Season 2…, then right-click an item (or select several) and choose Add tag. Items without a tag always come after the tagged ones."
    }
    RowLayout {
      Layout.fillWidth: true
      spacing: 8
      RTextField {
        id: field
        Layout.fillWidth: true
        maximumLength: 60
        placeholderText: root.gamesMode ? "New game tag, e.g. Playing" : "New tag, e.g. Season 1"
        onAccepted: root.submitAdd()
      }
      RButton {
        primary: true
        icon: "plus"
        text: "Add"
        enabled: root.clean !== ""
        onClicked: root.submitAdd()
      }
    }
    Text {
      Layout.fillWidth: true
      visible: root.error !== ""
      text: root.error
      color: "#ff6b6b"
      font.pixelSize: 12
      wrapMode: Text.WordWrap
    }
    Text {
      Layout.fillWidth: true
      visible: root.tags.length === 0
      text: root.gamesMode ? "No game tags yet." : "No tags in this folder yet. Add one above."
      color: ThemeBridge.textDim
      font.pixelSize: 13
    }
    ListView {
      id: tagList
      Layout.fillWidth: true
      Layout.preferredHeight: Math.min(360, Math.max(0, root.tags.length * 48))
      visible: root.tags.length > 0
      clip: true
      interactive: contentHeight > height
      boundsBehavior: Flickable.StopAtBounds
      spacing: 4
      model: root.tags
      ScrollBar.vertical: RScrollBar {}
      SmoothWheel { flickable: tagList }
      delegate: Rectangle {
        id: row
        required property var modelData
        required property int index
        implicitWidth: tagList.width
        implicitHeight: 44
        radius: ThemeBridge.radiusSmall
        color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.04)
        border.color: ThemeBridge.border

        RowLayout {
          visible: root.pendingDelete !== String(row.modelData.tag)
          anchors.fill: parent
          anchors.leftMargin: 12
          anchors.rightMargin: 6
          spacing: 6
          Icon { name: "tag"; size: 16; color: ThemeBridge.textDim }
          Text {
            Layout.fillWidth: true
            text: row.modelData.tag
            color: ThemeBridge.text
            font.pixelSize: 13
            elide: Text.ElideRight
          }
          Text {
            visible: row.modelData.builtin === true
            text: "built-in"
            color: ThemeBridge.textDim
            font.pixelSize: 11
          }
          Rectangle {
            visible: row.modelData.count > 0
            implicitWidth: countText.implicitWidth + 14
            implicitHeight: 20
            radius: 10
            color: ThemeBridge.isDark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(0, 0, 0, 0.06)
            Text {
              id: countText
              anchors.centerIn: parent
              text: row.modelData.count
              color: ThemeBridge.textDim
              font.pixelSize: 11
            }
          }
          RButton {
            small: true
            icon: "chevUp"
            tip: "Move up"
            enabled: row.index > 0
            onClicked: root.moveTag(String(row.modelData.tag), -1)
          }
          RButton {
            small: true
            icon: "chevDown"
            tip: "Move down"
            enabled: row.index < root.tags.length - 1
            onClicked: root.moveTag(String(row.modelData.tag), 1)
          }
          RButton {
            small: true
            icon: "trash"
            tip: row.modelData.canDelete === true ? "Delete tag and clear it from its items" : "This tag always exists"
            enabled: row.modelData.canDelete === true
            onClicked: root.pendingDelete = String(row.modelData.tag)
          }
        }

        RowLayout {
          visible: root.pendingDelete === String(row.modelData.tag)
          anchors.fill: parent
          anchors.leftMargin: 12
          anchors.rightMargin: 6
          spacing: 8
          Text {
            Layout.fillWidth: true
            text: "Delete \"" + row.modelData.tag + "\"" + (row.modelData.count > 0 ? " and clear it from " + row.modelData.count + (row.modelData.count === 1 ? " item" : " items") + "?" : "?")
            color: ThemeBridge.text
            font.pixelSize: 12
            elide: Text.ElideRight
          }
          RButton { small: true; text: "Cancel"; onClicked: root.pendingDelete = "" }
          RButton { small: true; danger: true; text: "Delete"; onClicked: root.removeTag(String(row.modelData.tag)) }
        }
      }
    }
    RowLayout {
      Layout.fillWidth: true
      Item { Layout.fillWidth: true }
      RButton { text: "Done"; primary: true; onClicked: root.close() }
    }
  }
}
