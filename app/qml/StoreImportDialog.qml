pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Rancha

// Import PC games that Heroic (Epic Games, GOG) or Lutris installed on this PC: pick the ones to add.
Popup {
  onAboutToShow: SoundBridge.play("open")
  onAboutToHide: SoundBridge.play("close")
  id: root
  modal: true
  focus: true
  anchors.centerIn: Overlay.overlay
  width: Math.min(680, Overlay.overlay ? Overlay.overlay.width - 40 : 680)
  height: Math.min(720, Overlay.overlay ? Overlay.overlay.height - 40 : 720)
  padding: 20

  property var games: []
  property var checked: ({})
  property string error: ""

  function openScan() {
    error = ""
    games = LibraryModel.storeImportList()
    const marks = {}
    for (let i = 0; i < games.length; ++i) marks[i] = games[i].duplicate !== true
    checked = marks
    open()
  }
  function selectedCount() {
    let n = 0
    for (let i = 0; i < games.length; ++i) if (checked[i] === true) ++n
    return n
  }
  function toggle(index, value) {
    const next = Object.assign({}, checked)
    next[index] = value
    checked = next
  }
  function importPicked() {
    const picks = []
    for (let i = 0; i < games.length; ++i)
      if (checked[i] === true) picks.push({ name: games[i].name, target: games[i].target, prefix: games[i].prefix })
    error = LibraryModel.importStoreGames(picks)
    if (error === "") close()
  }

  background: Rectangle {
    radius: ThemeBridge.radius
    color: ThemeBridge.surface
    SurfaceGloss {}
    border.color: ThemeBridge.border
  }
  Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.45) }

  contentItem: ColumnLayout {
    spacing: 10
    RowLayout {
      Layout.fillWidth: true
      Text {
        Layout.fillWidth: true
        text: "Import from Heroic and Lutris"
        color: ThemeBridge.text
        font.family: ThemeBridge.fontBold
        font.weight: Font.Bold
        font.pixelSize: 18
      }
      RButton { small: true; icon: "refresh"; text: "Look again"; onClicked: root.openScan() }
    }
    Text {
      Layout.fillWidth: true
      color: ThemeBridge.textDim
      font.pixelSize: 12
      wrapMode: Text.WordWrap
      text: "PC games that Heroic (Epic Games and GOG) or Lutris has installed. Rancha reads their installed lists; nothing is changed in those programs. Games already in the library are not ticked."
    }
    Text {
      Layout.fillWidth: true
      visible: root.games.length === 0
      text: "No installed Heroic or Lutris games were found."
      color: ThemeBridge.textDim
      font.pixelSize: 13
    }
    ListView {
      id: gamesList
      Layout.fillWidth: true
      Layout.fillHeight: true
      Layout.minimumHeight: 120
      visible: root.games.length > 0
      clip: true
      boundsBehavior: Flickable.StopAtBounds
      model: root.games
      spacing: 4
      ScrollBar.vertical: RScrollBar {}
      SmoothWheel { flickable: gamesList }
      delegate: Rectangle {
        id: row
        required property var modelData
        required property int index
        implicitWidth: ListView.view.width
        implicitHeight: 52
        radius: ThemeBridge.radiusSmall
        color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.04)
        border.color: ThemeBridge.border
        RowLayout {
          anchors.fill: parent
          anchors.leftMargin: 8
          anchors.rightMargin: 12
          spacing: 8
          RCheckBox {
            checked: root.checked[row.index] === true
            enabled: row.modelData.duplicate !== true
            onToggled: root.toggle(row.index, checked)
          }
          ColumnLayout {
            Layout.fillWidth: true
            spacing: 1
            Text {
              Layout.fillWidth: true
              text: (row.modelData.name || "") + (row.modelData.duplicate === true ? "  ·  already in the library" : "")
              color: ThemeBridge.text
              font.pixelSize: 13
              elide: Text.ElideRight
            }
            Text {
              Layout.fillWidth: true
              text: (row.modelData.store || "") + "  ·  " + (row.modelData.target || "")
                    + ((row.modelData.prefix || "") !== "" ? "  ·  prefix: " + row.modelData.prefix : "")
              color: ThemeBridge.textDim
              font.pixelSize: 11
              elide: Text.ElideMiddle
            }
          }
        }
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
    RowLayout {
      Layout.fillWidth: true
      spacing: 8
      Item { Layout.fillWidth: true }
      RButton { text: "Cancel"; onClicked: root.close() }
      RButton {
        primary: true
        icon: "plus"
        text: "Import " + root.selectedCount()
        enabled: root.selectedCount() > 0
        onClicked: root.importPicked()
      }
    }
  }
}
