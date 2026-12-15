import QtQuick
import Rancha

// One tab of the Music page's playlist bar ("Library" or a playlist). Click = show it, double-click = rename,
// right-click = its menu. Songs dragged from the song list can be dropped on a playlist tab to add them
// (the drag source carries `songs`: [{itemId, path, title, ...}]).
Rectangle {
  id: tab
  property string tabId          // "" = the Library
  property string label
  property int count
  signal menuRequested
  signal renameRequested
  readonly property bool active: PlaylistModel.currentId === tabId

  height: 34
  width: tabText.implicitWidth + 28
  radius: ThemeBridge.radiusSmall
  color: tabDrop.containsDrag ? Qt.rgba(ThemeBridge.accentColor.r, ThemeBridge.accentColor.g, ThemeBridge.accentColor.b, 0.28)
         : active ? Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.14)
         : tabArea.containsMouse ? Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.07) : "transparent"
  border.width: tabDrop.containsDrag ? 2 : 0
  border.color: ThemeBridge.accentColor

  Text {
    id: tabText
    anchors.centerIn: parent
    text: tab.label + "  " + tab.count
    color: tab.active ? ThemeBridge.text : ThemeBridge.textDim
    font.pixelSize: 13
    font.weight: tab.active ? Font.DemiBold : Font.Normal
  }
  MouseArea {
    id: tabArea
    anchors.fill: parent
    hoverEnabled: true
    cursorShape: Qt.PointingHandCursor
    acceptedButtons: Qt.LeftButton | Qt.RightButton
    onClicked: (mouse) => {
      if (mouse.button === Qt.RightButton) { if (tab.tabId !== "") tab.menuRequested() }
      else PlaylistModel.select(tab.tabId)
    }
    onDoubleClicked: if (tab.tabId !== "") tab.renameRequested()
  }
  DropArea {
    id: tabDrop
    anchors.fill: parent
    keys: ["rancha/songs"]
    enabled: tab.tabId !== ""
    onDropped: (drop) => {
      const songs = drop.source && drop.source.songs ? drop.source.songs : []
      PlaylistModel.addSongs(tab.tabId, songs.map(s => s.itemId))
      drop.accept()
    }
  }
}
