pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Rancha

// Asked before a folder is scanned: what kind of things does it hold? The answer decides what the scan looks for
// (a games folder is full of helper programs that should not be listed; a video folder has none of that).
// Then the system's folder picker opens. Port of the Electron app's ContentTypeDialog.tsx.
Popup {
  onAboutToShow: SoundBridge.play("open")
  onAboutToHide: SoundBridge.play("close")
  id: root
  modal: true
  focus: true
  closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
  anchors.centerIn: Overlay.overlay
  width: 460
  padding: 20

  property string chosen: "all"
  property var pendingPaths: []  // folders dropped or picked elsewhere: no folder picker, they are scanned at once
  property var allowed: []       // the content values offered here; empty = all of them

  // What a whole folder can hold in each built-in section (TopBar.addSection); Home and the user's own top folders
  // offer everything. With one choice left the question is skipped.
  readonly property var sectionContents: ({
    "games": ["games", "roms"], "apps": ["games"], "video": ["videos"], "music": ["music"], "reading": ["comics"]
  })
  readonly property var choices: LibraryModel.folderImport.contentChoices.filter(
                                   c => allowed.length === 0 || allowed.indexOf(c.value) >= 0)

  // Asks what the folder holds (only what fits the section), then opens the folder picker.
  function ask(section) {
    pendingPaths = []
    allowed = sectionContents[section ?? ""] ?? []
    if (allowed.length === 1) {
      chosen = allowed[0]
      picker.open()
    } else {
      open()
    }
  }
  // Asks what these folders hold (LibraryModel.foldersToScan), then scans them one after another.
  function askFor(paths) { pendingPaths = paths; allowed = []; open() }

  background: Rectangle {
    radius: ThemeBridge.radius
    color: ThemeBridge.surface
    SurfaceGloss {}
    border.color: ThemeBridge.border
  }
  Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.45) }

  FolderDialog {
    id: picker
    title: "Choose the folder to add"
    // a picker declared inside a Popup finds no window by itself and Qt then shows its own plain fallback;
    // giving it the app window lets the desktop (portal) picker open over it
    parentWindow: root.parent ? root.parent.Window.window : null
    onAccepted: LibraryModel.addFolder(selectedFolder, root.chosen)
  }

  contentItem: ColumnLayout {
    spacing: 8
    Text {
      text: "What are you adding?"
      color: ThemeBridge.text
      font.family: ThemeBridge.fontBold
      font.weight: Font.Bold
      font.pixelSize: 18
    }
    Text {
      text: "This decides what the app looks for in the folder you choose next."
      color: ThemeBridge.textDim
      font.pixelSize: 12
      wrapMode: Text.WordWrap
      Layout.fillWidth: true
    }
    Repeater {
      model: root.choices
      delegate: Rectangle {
        id: choiceItem
        required property var modelData
        required property int index
        Layout.fillWidth: true
        implicitHeight: choiceColumn.implicitHeight + 18
        radius: ThemeBridge.radiusSmall
        color: choiceArea.containsMouse || activeFocus ? ThemeBridge.surface2 : "transparent"
        border.color: activeFocus ? ThemeBridge.tint : ThemeBridge.border
        activeFocusOnTab: true
        focus: index === 0
        Keys.onReturnPressed: pick()
        Keys.onEnterPressed: pick()
        Keys.onSpacePressed: pick()
        function pick() {
          root.chosen = modelData.value
          root.close()
          if (root.pendingPaths.length > 0) LibraryModel.addFolders(root.pendingPaths, root.chosen)
          else picker.open()
          root.pendingPaths = []
        }
        Column {
          id: choiceColumn
          anchors.left: parent.left
          anchors.right: parent.right
          anchors.verticalCenter: parent.verticalCenter
          anchors.leftMargin: 14
          anchors.rightMargin: 14
          spacing: 2
          Text { text: choiceItem.modelData.label; color: ThemeBridge.text; font.family: ThemeBridge.fontBold; font.weight: Font.DemiBold; font.pixelSize: 14 }
          Text { text: choiceItem.modelData.hint; color: ThemeBridge.textDim; font.pixelSize: 12; width: parent.width; wrapMode: Text.WordWrap }
        }
        MouseArea { id: choiceArea; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: parent.pick() }
      }
    }
    RowLayout {
      Layout.topMargin: 6
      Item { Layout.fillWidth: true }
      RButton { text: "Cancel"; onClicked: root.close() }
    }
  }
}
