import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Rancha

// "Add shortcut to collection…": creates a pin inside a Rancha collection that points at the original item.
// Nothing is copied or moved on disk; the shortcut is only a pin in the library. Clicking the pin in the
// collection jumps to the original item's place in Rancha.
Popup {
  id: root
  signal done()
  onAboutToShow: SoundBridge.play("open")
  onAboutToHide: SoundBridge.play("close")
  modal: true
  focus: true
  closePolicy: Popup.CloseOnEscape
  anchors.centerIn: Overlay.overlay
  width: 480
  height: Math.min(580, Overlay.overlay ? Overlay.overlay.height - 40 : 580)
  padding: 20

  property var ids: []
  property var targets: []
  property string choice: ""
  property string heading: ""
  property string error: ""

  function start(itemIds) {
    const valid = []
    for (const id of itemIds) {
      const item = LibraryModel.itemById(id)
      if (item.id && !item.isShortcut && !item.protected) valid.push(id)
    }
    if (valid.length === 0) {
      LibraryModel.showStatus("Shortcuts can only point at library items, not at other shortcuts.")
      return
    }
    ids = valid
    targets = LibraryModel.shortcutTargets(ids)
    choice = ""
    error = ""
    if (ids.length === 1) {
      const item = LibraryModel.itemById(ids[0])
      heading = "Add “" + item.name + "” as a shortcut to…"
    } else {
      heading = "Add " + ids.length + " items as shortcuts to…"
    }
    open()
  }

  readonly property bool canAdd: choice !== "" && !(targets.find(t => t.id === choice) || {}).current

  background: Rectangle {
    radius: ThemeBridge.radius
    color: ThemeBridge.surface
    border.width: 2
    border.color: ThemeBridge.tint
    SurfaceGloss {}
  }
  Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.45) }

  contentItem: ColumnLayout {
    spacing: 10
    RowLayout {
      spacing: 9
      Rectangle {
        width: 34; height: 34; radius: width / 2
        color: Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.22)
        Icon { anchors.centerIn: parent; name: "pin"; size: 19; color: ThemeBridge.tint }
      }
      Text {
        Layout.fillWidth: true
        text: root.heading
        color: ThemeBridge.text
        font.family: ThemeBridge.fontBold
        font.weight: Font.Bold
        font.pixelSize: 18
        wrapMode: Text.WrapAtWordBoundaryOrAnywhere
        maximumLineCount: 2
        elide: Text.ElideRight
      }
    }
    Text {
      Layout.fillWidth: true
      text: "A shortcut is only a pin inside Rancha. The original file stays exactly where it is — nothing is copied or moved on disk."
      color: ThemeBridge.textDim
      font.pixelSize: 13
      wrapMode: Text.WordWrap
    }
    Text {
      visible: root.targets.length === 0
      Layout.fillWidth: true
      text: "There is no collection to put the shortcut in yet. Create a collection in the sidebar first."
      color: "#ffb454"
      font.pixelSize: 13
      wrapMode: Text.WordWrap
    }
    ListView {
      id: list
      Layout.fillWidth: true
      Layout.fillHeight: true
      visible: root.targets.length > 0
      clip: true
      boundsBehavior: Flickable.StopAtBounds
      model: root.targets
      ScrollBar.vertical: RScrollBar {}
      SmoothWheel { flickable: list }
      delegate: Rectangle {
        required property var modelData
        width: list.width - 10
        height: 38
        radius: ThemeBridge.radiusSmall
        readonly property bool chosen: root.choice === modelData.id
        readonly property bool unavailable: modelData.current === true
        color: chosen ? Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.28)
               : rowArea.containsMouse && !unavailable ? Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.06) : "transparent"
        opacity: unavailable ? 0.55 : 1
        RowLayout {
          anchors.fill: parent
          anchors.leftMargin: 12 + modelData.depth * 20
          anchors.rightMargin: 10
          spacing: 8
          Icon { name: "pin"; size: 15; color: chosen ? ThemeBridge.tint : ThemeBridge.textDim }
          Text {
            Layout.fillWidth: true
            text: modelData.name
            color: ThemeBridge.text
            font.pixelSize: 13
            elide: Text.ElideRight
          }
          Text { visible: modelData.current === true; text: "already here"; color: ThemeBridge.textDim; font.pixelSize: 11 }
        }
        MouseArea {
          id: rowArea
          anchors.fill: parent
          hoverEnabled: true
          enabled: !unavailable
          onClicked: root.choice = modelData.id
          onDoubleClicked: { root.choice = modelData.id; if (root.canAdd) root.add() }
        }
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
      RButton { text: "Cancel"; onClicked: root.close() }
      RButton {
        text: "Add shortcut"
        icon: "pin"
        enabled: root.canAdd
        primary: true
        onClicked: root.add()
      }
    }
  }

  function add() {
    const result = LibraryModel.addShortcuts(root.ids, root.choice)
    if ((result.error || "") !== "") { root.error = result.error; return }
    if ((result.added || 0) === 0) {
      root.error = "Those items already have a shortcut in that collection."
      return
    }
    LibraryModel.clearSelection()
    root.done()
    root.close()
  }
}
