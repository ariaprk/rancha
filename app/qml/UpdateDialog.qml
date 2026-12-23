import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Rancha

// The "Update available" popup (raised by UpdateBridge.updateFound): the version you have, the newest one on
// GitHub and its release notes. Download update opens the Rancha GitHub page, whose README links the new builds.
Popup {
  id: root
  onAboutToShow: SoundBridge.play("open")
  onAboutToHide: SoundBridge.play("close")
  modal: true
  focus: true
  closePolicy: Popup.CloseOnEscape
  anchors.centerIn: Overlay.overlay
  width: Math.min(680, Overlay.overlay ? Overlay.overlay.width - 40 : 680)
  height: Math.min(620, Overlay.overlay ? Overlay.overlay.height - 40 : 620)
  padding: 26

  background: Rectangle {
    radius: ThemeBridge.radius
    color: ThemeBridge.surface
    border.color: ThemeBridge.border
  }
  Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.5) }

  contentItem: ColumnLayout {
    spacing: 14

    RowLayout {
      Layout.fillWidth: true
      spacing: 18
      Image {
        source: "../assets/icons/rancha-256.png"
        sourceSize.width: 144
        sourceSize.height: 144
        Layout.preferredWidth: 76
        Layout.preferredHeight: 76
        Layout.alignment: Qt.AlignVCenter
        fillMode: Image.PreserveAspectFit
        smooth: true
        mipmap: true
      }
      ColumnLayout {
        Layout.fillWidth: true
        spacing: 5
        Text {
          Layout.fillWidth: true
          text: "Update available"
          color: ThemeBridge.text
          font.family: ThemeBridge.fontBold
          font.weight: Font.Bold
          font.pixelSize: 24
        }
        Text {
          Layout.fillWidth: true
          text: "You have Rancha " + UpdateBridge.currentVersion + ". The latest version is "
                + UpdateBridge.latestVersion + "."
          color: ThemeBridge.text
          font.pixelSize: 14
          wrapMode: Text.WordWrap
        }
        Text {
          Layout.fillWidth: true
          visible: UpdateBridge.latestName !== "" && UpdateBridge.latestName !== UpdateBridge.latestTag
          text: UpdateBridge.latestName
          color: ThemeBridge.textDim
          font.pixelSize: 12
          wrapMode: Text.WordWrap
        }
      }
    }

    Rectangle {
      visible: UpdateBridge.releaseNotes.trim() !== ""
      Layout.fillWidth: true
      Layout.fillHeight: true
      radius: ThemeBridge.radiusSmall
      color: ThemeBridge.isDark ? Qt.rgba(1, 1, 1, 0.05) : Qt.rgba(0, 0, 0, 0.035)
      border.color: ThemeBridge.border
      Flickable {
        id: notesFlick
        anchors.fill: parent
        anchors.margins: 14
        contentWidth: width
        contentHeight: notesText.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Text {
          id: notesText
          width: notesFlick.width
          text: UpdateBridge.releaseNotes
          color: ThemeBridge.text
          font.pixelSize: 13
          lineHeight: 1.15
          wrapMode: Text.WordWrap
          textFormat: Text.MarkdownText
        }
      }
    }
    Item { Layout.fillHeight: true; visible: UpdateBridge.releaseNotes.trim() === "" }

    RowLayout {
      Layout.fillWidth: true
      spacing: 10
      Text {
        Layout.fillWidth: true
        text: "The release notes come from GitHub."
        color: ThemeBridge.textDim
        font.pixelSize: 12
        elide: Text.ElideRight
      }
      RButton { text: "Close"; onClicked: root.close() }
      RButton {
        primary: true
        text: "Download update"
        onClicked: {
          UpdateBridge.openDownloadPage()
          root.close()
        }
      }
    }
  }
}
