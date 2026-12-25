import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Rancha

// The update popup: release notes and the Download button, live download/install progress, and the
// restart prompt after the new version has been downloaded and installed/backed up.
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

  readonly property bool ready: UpdateBridge.status === "ready"
  readonly property bool downloading: UpdateBridge.status === "downloading"
  readonly property bool installing: UpdateBridge.status === "installing"
  readonly property bool failed: UpdateBridge.status === "failed"
  readonly property bool available: UpdateBridge.status === "available"
  readonly property bool hasError: UpdateBridge.errorMessage !== ""
  readonly property bool hasPartial: UpdateBridge.receivedBytes > 0 && UpdateBridge.totalBytes > 0
                                    && UpdateBridge.receivedBytes < UpdateBridge.totalBytes
                                    && (available || failed)

  function formatBytes(bytes) {
    if (!bytes || bytes <= 0) return "0 MB"
    if (bytes >= 1024 * 1024 * 1024) return (bytes / (1024 * 1024 * 1024)).toFixed(2) + " GB"
    if (bytes >= 1024 * 1024) return (bytes / (1024 * 1024)).toFixed(1) + " MB"
    if (bytes >= 1024) return Math.round(bytes / 1024) + " KB"
    return bytes + " B"
  }
  function formatSpeed(bytes) {
    return bytes > 0 ? formatBytes(bytes) + "/s" : ""
  }
  function etaText() {
    if (UpdateBridge.etaSeconds < 0) return ""
    if (UpdateBridge.etaSeconds === 0) return "Almost done"
    const s = UpdateBridge.etaSeconds
    if (s >= 3600) return Math.ceil(s / 3600) + " h left"
    if (s >= 60) return Math.ceil(s / 60) + " min left"
    return s + " s left"
  }
  function titleText() {
    if (ready) return "Update ready"
    if (installing) return "Installing update"
    if (downloading) return "Downloading update"
    if (failed) return "Update failed"
    return "Update available"
  }
  function summaryText() {
    if (ready) return "Rancha " + UpdateBridge.latestVersion + " has been downloaded and is ready to install."
    if (installing) return "Installing Rancha " + UpdateBridge.latestVersion + "…"
    if (downloading) {
      if (UpdateBridge.retrying)
        return "Reconnecting to download Rancha " + UpdateBridge.latestVersion + "…"
      return "Downloading Rancha " + UpdateBridge.latestVersion + " for this system…"
    }
    if (failed) {
      return UpdateBridge.latestVersion !== ""
          ? "Rancha " + UpdateBridge.latestVersion + " could not be downloaded or installed."
          : "The update could not be completed."
    }
    return "You have Rancha " + UpdateBridge.currentVersion + ". The latest version is "
        + UpdateBridge.latestVersion + "."
  }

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
          text: root.titleText()
          color: ThemeBridge.text
          font.family: ThemeBridge.fontBold
          font.weight: Font.Bold
          font.pixelSize: 24
        }
        Text {
          Layout.fillWidth: true
          text: root.summaryText()
          color: ThemeBridge.text
          font.pixelSize: 14
          wrapMode: Text.WordWrap
        }
        Text {
          Layout.fillWidth: true
          visible: !root.ready && UpdateBridge.latestName !== "" && UpdateBridge.latestName !== UpdateBridge.latestTag
          text: UpdateBridge.latestName
          color: ThemeBridge.textDim
          font.pixelSize: 12
          wrapMode: Text.WordWrap
        }
      }
    }

    Rectangle {
      visible: (root.available || root.downloading || root.installing) && UpdateBridge.releaseNotes.trim() !== ""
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
        SmoothWheel { flickable: notesFlick }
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
    Item {
      Layout.fillHeight: true
      visible: !(root.available || root.downloading || root.installing) || UpdateBridge.releaseNotes.trim() === ""
    }

    ColumnLayout {
      visible: root.downloading
      Layout.fillWidth: true
      spacing: 8
      ProgressBar {
        id: downloadProgress
        Layout.fillWidth: true
        Layout.preferredHeight: 8
        from: 0
        to: 1
        value: UpdateBridge.downloadProgress
        background: Rectangle {
          implicitHeight: 8
          radius: 4
          color: ThemeBridge.isDark ? Qt.rgba(1, 1, 1, 0.1) : Qt.rgba(0, 0, 0, 0.08)
        }
        contentItem: Item {
          implicitHeight: 8
          Rectangle {
            width: parent.width * downloadProgress.visualPosition
            height: parent.height
            radius: 4
            color: ThemeBridge.tint
          }
        }
      }
      RowLayout {
        Layout.fillWidth: true
        spacing: 10
        Text {
          Layout.fillWidth: true
          text: UpdateBridge.totalBytes > 0
              ? root.formatBytes(UpdateBridge.receivedBytes) + " of " + root.formatBytes(UpdateBridge.totalBytes)
              : root.formatBytes(UpdateBridge.receivedBytes) + " downloaded"
          color: ThemeBridge.textDim
          font.pixelSize: 12
          elide: Text.ElideRight
        }
        Text {
          visible: UpdateBridge.bytesPerSecond > 0 && !UpdateBridge.retrying
          text: root.formatSpeed(UpdateBridge.bytesPerSecond)
          color: ThemeBridge.textDim
          font.pixelSize: 12
        }
        Text {
          visible: root.etaText() !== "" && !UpdateBridge.retrying
          text: root.etaText()
          color: ThemeBridge.textDim
          font.pixelSize: 12
        }
        Text {
          text: UpdateBridge.totalBytes > 0 ? Math.round(UpdateBridge.downloadProgress * 100) + "%" : ""
          color: ThemeBridge.textDim
          font.pixelSize: 12
        }
      }
      Text {
        Layout.fillWidth: true
        visible: UpdateBridge.retrying
        text: "Connection interrupted. Retrying in " + UpdateBridge.retrySecondsLeft
              + " s… (" + UpdateBridge.retryCount + "/" + UpdateBridge.retryLimit + ")"
        color: ThemeBridge.textDim
        font.pixelSize: 12
        wrapMode: Text.WordWrap
      }
    }

    ColumnLayout {
      visible: root.installing
      Layout.fillWidth: true
      spacing: 8
      Text {
        Layout.fillWidth: true
        text: "Preparing the new version. This may take a moment."
        color: ThemeBridge.textDim
        font.pixelSize: 13
        wrapMode: Text.WordWrap
      }
    }

    ColumnLayout {
      visible: root.available
      Layout.fillWidth: true
      spacing: 4
      Text {
        Layout.fillWidth: true
        visible: UpdateBridge.updateSize > 0
        text: "Download size: " + root.formatBytes(UpdateBridge.updateSize)
        color: ThemeBridge.textDim
        font.pixelSize: 12
      }
      Text {
        Layout.fillWidth: true
        visible: root.hasPartial
        text: root.formatBytes(UpdateBridge.receivedBytes) + " of " + root.formatBytes(UpdateBridge.totalBytes)
              + " already downloaded (" + Math.round(UpdateBridge.downloadProgress * 100)
              + "%). The download resumes from here."
        color: ThemeBridge.textDim
        font.pixelSize: 12
        wrapMode: Text.WordWrap
      }
    }

    ColumnLayout {
      visible: root.ready
      Layout.fillWidth: true
      spacing: 10
      Rectangle {
        Layout.fillWidth: true
        implicitHeight: readyText.implicitHeight + 28
        radius: ThemeBridge.radiusSmall
        color: ThemeBridge.isDark ? Qt.rgba(1, 1, 1, 0.05) : Qt.rgba(0, 0, 0, 0.035)
        border.color: ThemeBridge.border
        Text {
          id: readyText
          x: 14
          y: 14
          width: parent.width - 28
          text: "Restart Rancha now to start using Rancha " + UpdateBridge.latestVersion
              + ", or choose Later. If you choose Later, the update is applied the next time you open Rancha; "
              + "update checks stay paused until then."
          color: ThemeBridge.text
          font.pixelSize: 13
          lineHeight: 1.25
          wrapMode: Text.WordWrap
        }
      }
      Text {
        Layout.fillWidth: true
        visible: UpdateBridge.backupPath !== ""
        text: "A backup of the previous version is kept at:\n" + UpdateBridge.backupPath
            + "\nIf the new version has a problem, you can run that backup manually."
        color: ThemeBridge.textDim
        font.pixelSize: 12
        lineHeight: 1.3
        wrapMode: Text.WordWrap
      }
    }

    Text {
      Layout.fillWidth: true
      visible: root.hasError && (root.failed || root.available || root.ready)
      text: UpdateBridge.errorMessage
      color: "#ff6b6b"
      font.pixelSize: 13
      wrapMode: Text.WordWrap
    }

    RowLayout {
      Layout.fillWidth: true
      spacing: 10
      Text {
        Layout.fillWidth: true
        text: root.ready
              ? "Your library and settings are kept."
              : (root.failed
                 ? (UpdateBridge.updateAvailable
                    ? (root.hasPartial
                       ? root.formatBytes(UpdateBridge.receivedBytes) + " of " + root.formatBytes(UpdateBridge.totalBytes)
                         + " kept — Try again resumes it."
                       : "The download did not finish — Try again starts it again.")
                    : "Check your connection and try again.")
                 : "Updates come from GitHub and are checked before use.")
        color: ThemeBridge.textDim
        font.pixelSize: 12
        elide: Text.ElideRight
      }
      // Ready: ask whether to restart now or later.
      RButton { visible: root.ready; text: "Later"; onClicked: root.close() }
      RButton {
        visible: root.ready
        primary: true
        text: "Restart now"
        onClicked: UpdateBridge.restartNow()
      }
      // Failed: retry when a release is still known.
      RButton { visible: root.failed; text: "Close"; onClicked: root.close() }
      RButton {
        visible: root.failed && UpdateBridge.updateAvailable
        primary: true
        text: root.hasPartial ? "Resume download" : "Try again"
        onClicked: UpdateBridge.downloadUpdate()
      }
      // Available: start the download without leaving the app.
      RButton { visible: root.available; text: "Close"; onClicked: root.close() }
      RButton {
        visible: root.available
        primary: true
        text: root.hasPartial ? "Resume download" : "Download update"
        onClicked: UpdateBridge.downloadUpdate()
      }
      // Downloading keeps running if the popup is hidden; the About page shows its progress.
      RButton { visible: root.downloading; text: "Cancel download"; onClicked: UpdateBridge.cancelDownload() }
      RButton { visible: root.downloading || root.installing; primary: true; text: "Hide"; onClicked: root.close() }
      RButton {
        visible: !root.ready && !root.failed && !root.available && !root.downloading && !root.installing
        text: "Close"
        onClicked: root.close()
      }
    }
  }
}
