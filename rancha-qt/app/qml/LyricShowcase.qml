import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Rancha

// Full-screen lyrics (R11): the playing song's cover, name and the lyrics, filling the window, for when you only
// listen. The idea comes from Tauon's showcase view (no code taken). Esc, the close button or a click on the
// cover closes it; right-click on the lyrics opens the page's lyric menu.
Popup {
  id: root
  property string mode: "plain"
  property string coverUrl: ""
  property int fontPx: 22
  signal menuRequested()

  parent: Overlay.overlay
  x: 0
  y: 0
  width: parent ? parent.width : 800
  height: parent ? parent.height : 600
  modal: true
  focus: true
  closePolicy: Popup.CloseOnEscape
  padding: 0
  enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 200 } }
  exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: 160 } }
  background: Rectangle { color: ThemeBridge.bg }

  contentItem: Item {
    RowLayout {
      anchors.fill: parent
      anchors.margins: 40
      spacing: 40
      ColumnLayout {
        // a nested layout fills by default when a child does; without this the cover column took the
        // whole width and the lyrics got almost none
        Layout.fillWidth: false
        Layout.preferredWidth: Math.min(parent.width * 0.34, parent.height * 0.62)
        Layout.maximumWidth: Layout.preferredWidth
        Layout.fillHeight: true
        spacing: 12
        Item { Layout.fillHeight: true }
        Rectangle {
          Layout.fillWidth: true
          Layout.preferredHeight: width
          radius: ThemeBridge.radius
          color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.07)
          clip: true
          Image {
            id: cover
            anchors.fill: parent
            fillMode: Image.PreserveAspectFit
            asynchronous: true
            sourceSize.width: 900
            source: root.coverUrl
          }
          Icon { anchors.centerIn: parent; visible: cover.status !== Image.Ready; name: "note"; size: 72; color: ThemeBridge.textDim }
          MouseArea { anchors.fill: parent; onClicked: root.close() }
        }
        Text {
          Layout.fillWidth: true
          horizontalAlignment: Text.AlignHCenter
          elide: Text.ElideRight
          text: MusicPlayer.loaded ? MusicPlayer.title : "Nothing playing"
          color: ThemeBridge.text
          font.family: ThemeBridge.fontBold
          font.weight: Font.DemiBold
          font.pixelSize: 22
        }
        Text {
          Layout.fillWidth: true
          horizontalAlignment: Text.AlignHCenter
          elide: Text.ElideRight
          visible: MusicPlayer.loaded
          text: MusicPlayer.artist + (MusicPlayer.album !== "" ? "  •  " + MusicPlayer.album : "")
          color: ThemeBridge.textDim
          font.pixelSize: 15
        }
        Item { Layout.fillHeight: true }
      }
      LyricView {
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.preferredWidth: parent.width * 0.6
        Layout.minimumWidth: 240
        mode: root.mode
        fontPx: root.fontPx
        fade: 0.2
        onMenuRequested: root.menuRequested()
      }
    }
    RButton {
      anchors.top: parent.top
      anchors.right: parent.right
      anchors.margins: 12
      icon: "close"
      small: true
      tip: "Close (Esc)"
      onClicked: root.close()
    }
  }
}
