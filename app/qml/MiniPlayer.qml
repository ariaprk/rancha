import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window
import Rancha

// The mini player (R11): a small always-on-top window with the cover, the song, a seek bar and the transport.
// Drag it anywhere by its body; the page's "Mini player" button shows and hides it.
Window {
  id: root
  width: 380
  height: 120
  minimumWidth: 300
  minimumHeight: 110
  title: MusicPlayer.title !== "" ? MusicPlayer.title + " - Rancha" : "Rancha"
  flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint
  color: "transparent"

  readonly property string coverUrl: MusicPlayer.hasCover && MusicPlayer.currentPath !== ""
      ? "image://rancha-songcover/" + encodeURIComponent(MusicPlayer.currentPath) + "#" + MusicPlayer.coverVersion : ""
  readonly property real timeWidth: Math.ceil(miniTimeMetrics.advanceWidth)

  Rectangle {
    anchors.fill: parent
    radius: ThemeBridge.radius
    color: ThemeBridge.surface
    border.color: ThemeBridge.border
    clip: true

    TextMetrics {
      id: miniTimeMetrics
      font.pixelSize: 11
      text: MusicPlayer.formatTime(MusicPlayer.duration).replace(/\d/g, "8")
    }

    MouseArea {
      anchors.fill: parent
      onPressed: root.startSystemMove()
    }

    RowLayout {
      anchors.fill: parent
      anchors.margins: 10
      spacing: 10

      Rectangle {
        Layout.preferredWidth: parent.height
        Layout.preferredHeight: parent.height
        radius: ThemeBridge.radiusSmall
        color: Qt.rgba(0.5, 0.5, 0.5, 0.15)
        clip: true
        Image {
          anchors.fill: parent
          source: root.coverUrl
          fillMode: Image.PreserveAspectCrop
          asynchronous: true
          sourceSize.width: 200
          sourceSize.height: 200
        }
        Icon {
          anchors.centerIn: parent
          visible: root.coverUrl === ""
          name: "note"
          size: 28
          color: ThemeBridge.textDim
        }
      }

      ColumnLayout {
        Layout.fillWidth: true
        Layout.fillHeight: true
        spacing: 2

        RowLayout {
          Layout.fillWidth: true
          Text {
            Layout.fillWidth: true
            text: MusicPlayer.title !== "" ? MusicPlayer.title : "Nothing playing"
            color: ThemeBridge.text
            font.pixelSize: 14
            font.weight: Font.DemiBold
            elide: Text.ElideRight
          }
          MusicTransportButton { iconName: "close"; tip: "Close the mini player"; onClicked: root.close() }
        }
        Text {
          Layout.fillWidth: true
          text: MusicPlayer.artist
          color: ThemeBridge.textDim
          font.pixelSize: 12
          elide: Text.ElideRight
        }
        Item { Layout.fillHeight: true }
        RSlider {
          Layout.fillWidth: true
          from: 0
          to: Math.max(1, MusicPlayer.duration)
          value: MusicPlayer.position
          enabled: MusicPlayer.loaded && MusicPlayer.duration > 0
          onMoved: MusicPlayer.seek(value)
        }
        RowLayout {
          Layout.fillWidth: true
          spacing: 4
          Text {
            Layout.preferredWidth: root.timeWidth
            Layout.minimumWidth: root.timeWidth
            horizontalAlignment: Text.AlignLeft
            text: MusicPlayer.formatTime(MusicPlayer.position)
            color: ThemeBridge.textDim
            font.pixelSize: 11
          }
          Item { Layout.fillWidth: true }
          MusicTransportButton { iconName: "prev"; tip: "Previous"; onClicked: MusicPlayer.previous() }
          MusicTransportButton {
            iconName: MusicPlayer.playing ? "pause" : "play"
            tip: MusicPlayer.playing ? "Pause" : "Play"
            onClicked: MusicPlayer.togglePause()
          }
          MusicTransportButton { iconName: "next"; tip: "Next"; onClicked: MusicPlayer.next() }
          Item { Layout.fillWidth: true }
          Text {
            Layout.preferredWidth: root.timeWidth
            Layout.minimumWidth: root.timeWidth
            horizontalAlignment: Text.AlignRight
            text: MusicPlayer.duration > 0 ? MusicPlayer.formatTime(MusicPlayer.duration) : ""
            color: ThemeBridge.textDim
            font.pixelSize: 11
          }
        }
      }
    }
  }
}
