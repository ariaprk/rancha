import QtQuick
import Rancha

// One tab of the Music page's playlist bar (a playlist). Click = show it, double-click = rename,
// right-click = its menu. Songs dragged from the song list can be dropped on a playlist tab to add them
// (the drag source carries `songs`: [{itemId, path, title, ...}]).
// Flat tab: a soft rounded block and an accent line under the open one, so the active playlist reads at once.
Rectangle {
  id: tab
  property string tabId          // "" = the Library
  property string label
  property int count
  signal menuRequested
  signal renameRequested
  readonly property bool active: PlaylistModel.currentId === tabId

  height: 34
  width: tabContent.implicitWidth + 26
  radius: 8
  color: tabDrop.containsDrag ? Qt.rgba(ThemeBridge.accentColor.r, ThemeBridge.accentColor.g, ThemeBridge.accentColor.b, 0.28)
         : active ? Qt.rgba(ThemeBridge.accentColor.r, ThemeBridge.accentColor.g, ThemeBridge.accentColor.b, 0.14)
         : tabArea.containsMouse ? Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.06) : "transparent"
  Behavior on color { ColorAnimation { duration: ThemeBridge.fastMs } }
  border.width: tabDrop.containsDrag ? 2 : 0
  border.color: ThemeBridge.accentColor

  // name and song count as one centred row, the count in a small soft badge so it stays inside the tab
  Row {
    id: tabContent
    anchors.centerIn: parent
    spacing: 6
    Text {
      id: tabText
      anchors.verticalCenter: parent.verticalCenter
      text: tab.label
      color: tab.active ? ThemeBridge.text : ThemeBridge.textDim
      font.pixelSize: 13
      font.weight: tab.active ? Font.DemiBold : Font.Normal
    }
    Rectangle {
      anchors.verticalCenter: parent.verticalCenter
      width: tabCount.implicitWidth + 10
      height: 18
      radius: 6
      color: tab.active
             ? Qt.rgba(ThemeBridge.accentColor.r, ThemeBridge.accentColor.g, ThemeBridge.accentColor.b, 0.18)
             : Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.07)
      Behavior on color { ColorAnimation { duration: ThemeBridge.fastMs } }
      Text {
        id: tabCount
        anchors.centerIn: parent
        text: String(tab.count)
        color: tab.active ? ThemeBridge.accentColor : ThemeBridge.textDim
        font.pixelSize: 11
        font.weight: Font.DemiBold
      }
    }
  }
  // the open playlist: an accent line along the bottom edge instead of a heavy pill
  Rectangle {
    anchors.bottom: parent.bottom
    anchors.bottomMargin: 2
    anchors.horizontalCenter: parent.horizontalCenter
    width: tab.active ? parent.width - 14 : 0
    height: 3
    radius: 1.5
    color: ThemeBridge.accentColor
    Behavior on width { NumberAnimation { duration: ThemeBridge.fastMs; easing.type: Easing.OutCubic } }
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
