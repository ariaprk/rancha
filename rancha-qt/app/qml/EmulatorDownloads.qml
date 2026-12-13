pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Rancha

// Settings > Emulators > Download (R10f). Pick an emulator, see its newest releases on the project's own GitHub,
// install one into Rancha's emulators folder, and the emulator is added (or its missing program filled in) for you.
// All the work is EmulatorDownloadsBridge's; one download runs at a time.
ColumnLayout {
  id: downloads
  spacing: 16

  property string emulator: EmulatorDownloadsBridge.emulators.length > 0 ? EmulatorDownloadsBridge.emulators[0].id : ""
  property bool showPrereleases: false
  property int shownCount: 6
  property string error: ""
  property string confirmRemove: ""  // the installed folder whose Remove waits for a second press

  readonly property var job: EmulatorDownloadsBridge.job
  readonly property bool jobRunning: job.stage === "downloading" || job.stage === "checking" || job.stage === "unpacking"
  // read again whenever the bridge's revision changes (releases() itself has no change signal)
  readonly property var listing: {
    const revision = EmulatorDownloadsBridge.revision
    return revision >= 0 ? EmulatorDownloadsBridge.releases(downloads.emulator) : ({})
  }
  readonly property var shownReleases: (listing.list || []).filter(r => downloads.showPrereleases || !r.prerelease)
  readonly property var current: EmulatorDownloadsBridge.emulators.find(e => e.id === downloads.emulator) || ({})

  function size(bytes) {
    if (!bytes) return ""
    return bytes >= 1073741824 ? (bytes / 1073741824).toFixed(2) + " GB" : Math.max(1, Math.round(bytes / 1048576)) + " MB"
  }
  function ensureListed() {
    if (visible && emulator !== "" && !listing.fetched && !listing.loading && (listing.error || "") === "")
      EmulatorDownloadsBridge.refresh(emulator)
  }
  function stageText(j) {
    switch (j.stage) {
    case "downloading": return j.total > 0 ? size(j.received) + " of " + size(j.total) : size(j.received)
    case "checking": return "Checking the checksum…"
    case "unpacking": return "Unpacking…"
    case "done": return "Installed and added to your emulators"
    case "cancelled": return "Cancelled"
    default: return j.error || ""
    }
  }
  function fraction(j) {
    if (j.stage === "done") return 1
    if ((j.stage === "downloading" || j.stage === "checking") && j.total > 0) return Math.min(1, j.received / j.total)
    return 0
  }

  onVisibleChanged: if (visible) { EmulatorDownloadsBridge.rescanInstalled(); ensureListed() }
  onEmulatorChanged: { shownCount = 6; ensureListed() }
  Component.onCompleted: ensureListed()

  // A finished download fills in an emulator of the same kind that has no program yet, or adds a new one.
  Connections {
    target: EmulatorDownloadsBridge
    function onProgramReady(id: string, name: string, preset: string, program: string) {
      const waiting = SettingsBridge.emulators.find(e => e.preset === preset && !e.exe)
      downloads.error = waiting ? SettingsBridge.changeEmulator(waiting.id, "exe", program)
                                : SettingsBridge.addEmulator(preset, program)
    }
  }

  component Badge: Rectangle {
    property string label
    property bool strong: false
    property bool warn: false
    implicitWidth: badgeText.implicitWidth + 14
    implicitHeight: 20
    radius: 10
    color: warn ? Qt.rgba(1, 0.71, 0.33, 0.16)
         : strong ? Qt.rgba(ThemeBridge.accentColor.r, ThemeBridge.accentColor.g, ThemeBridge.accentColor.b, 0.22)
         : Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.08)
    Text {
      id: badgeText
      anchors.centerIn: parent
      text: parent.label
      color: parent.warn ? "#ffb454" : parent.strong ? ThemeBridge.accentColor : ThemeBridge.textDim
      font.pixelSize: 11
      font.weight: Font.DemiBold
    }
  }
  component Note: Text { Layout.fillWidth: true; color: ThemeBridge.textDim; font.pixelSize: 12; wrapMode: Text.WordWrap }
  component Row2: Rectangle {
    Layout.fillWidth: true
    implicitHeight: 50
    radius: ThemeBridge.radiusSmall
    color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.04)
    border.color: ThemeBridge.border
  }

  Rectangle {
    visible: downloads.error !== ""
    Layout.fillWidth: true
    implicitHeight: errorText.implicitHeight + 20
    radius: ThemeBridge.radiusSmall
    color: Qt.rgba(1, 0.42, 0.42, 0.12)
    border.color: Qt.rgba(1, 0.42, 0.42, 0.5)
    Text {
      id: errorText
      x: 12
      y: 10
      width: parent.width - 24
      text: downloads.error
      color: "#ff6b6b"
      font.pixelSize: 12
      wrapMode: Text.WordWrap
    }
  }

  SettingsCard {
    title: "Download an emulator"
    note: "Rancha downloads only from each emulator's own GitHub releases, checks the file against its published checksum when there is one, and unpacks it into its own folder."

    Flow {
      Layout.fillWidth: true
      spacing: 8
      Repeater {
        model: EmulatorDownloadsBridge.emulators
        delegate: RButton {
          id: emuButton
          required property var modelData
          small: true
          primary: downloads.emulator === emuButton.modelData.id
          text: emuButton.modelData.name
          onClicked: { downloads.error = ""; downloads.emulator = emuButton.modelData.id }
        }
      }
    }
    Note {
      visible: downloads.current.repo !== undefined
      text: "github.com/" + (downloads.current.repo || "") + "  ·  " + (downloads.current.license || "")
    }

    // ---- the download in progress (one at a time)
    Row2 {
      visible: downloads.job.stage !== undefined
      implicitHeight: 62
      border.color: downloads.job.stage === "failed" ? Qt.rgba(1, 0.42, 0.42, 0.5) : ThemeBridge.border
      RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 12
        anchors.rightMargin: 8
        spacing: 10
        Icon {
          name: downloads.job.stage === "done" ? "check" : "gamepad"
          size: 16
          color: downloads.job.stage === "done" ? "#3ecf8e" : ThemeBridge.accentColor
        }
        ColumnLayout {
          Layout.fillWidth: true
          spacing: 4
          Text {
            Layout.fillWidth: true
            text: (downloads.job.name || "") + "  ·  " + (downloads.job.tag || "")
            color: ThemeBridge.text
            font.pixelSize: 13
            elide: Text.ElideRight
          }
          Rectangle {
            visible: downloads.jobRunning
            Layout.fillWidth: true
            implicitHeight: 5
            radius: 2.5
            color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.1)
            Rectangle {
              id: fill
              readonly property real part: downloads.fraction(downloads.job)
              // unpacking has no known end: a short bar slides along instead
              width: part > 0 ? parent.width * part : parent.width * 0.25
              height: parent.height
              radius: parent.radius
              color: ThemeBridge.accentColor
              Behavior on width { NumberAnimation { duration: ThemeBridge.fastMs } }
              SequentialAnimation on x {
                running: fill.part === 0 && fill.visible
                loops: Animation.Infinite
                NumberAnimation { from: 0; to: fill.parent.width * 0.75; duration: 900; easing.type: Easing.InOutQuad }
                NumberAnimation { from: fill.parent.width * 0.75; to: 0; duration: 900; easing.type: Easing.InOutQuad }
              }
              onPartChanged: if (part > 0) x = 0
            }
          }
          Text {
            Layout.fillWidth: true
            text: downloads.stageText(downloads.job)
            color: downloads.job.stage === "failed" ? "#ff6b6b" : ThemeBridge.textDim
            font.pixelSize: 11
            elide: Text.ElideRight
          }
        }
        RButton {
          small: true
          visible: downloads.jobRunning
          text: "Cancel"
          onClicked: EmulatorDownloadsBridge.cancel()
        }
        RButton {
          small: true
          visible: !downloads.jobRunning
          icon: "close"
          tip: "Clear"
          onClicked: EmulatorDownloadsBridge.dismiss()
        }
      }
    }

    RowLayout {
      Layout.fillWidth: true
      spacing: 8
      Text {
        Layout.fillWidth: true
        text: downloads.listing.loading ? "Asking GitHub…"
              : (downloads.listing.error || "") !== "" ? downloads.listing.error
              : !downloads.listing.fetched ? ""
              : downloads.shownReleases.length === 0 ? "No version to download for this system."
              : downloads.shownReleases.length + " versions"
        color: (downloads.listing.error || "") !== "" ? "#ff6b6b" : ThemeBridge.text
        font.pixelSize: 13
        wrapMode: Text.WordWrap
      }
      RButton {
        small: true
        icon: "refresh"
        text: "Check again"
        enabled: !downloads.listing.loading
        onClicked: { downloads.error = ""; EmulatorDownloadsBridge.refresh(downloads.emulator) }
      }
    }

    Repeater {
      model: downloads.shownReleases.slice(0, downloads.shownCount)
      delegate: Row2 {
        id: releaseRow
        required property var modelData
        border.color: modelData.installed ? ThemeBridge.accentColor : ThemeBridge.border
        RowLayout {
          anchors.fill: parent
          anchors.leftMargin: 12
          anchors.rightMargin: 8
          spacing: 10
          ColumnLayout {
            Layout.fillWidth: true
            spacing: 1
            Text { Layout.fillWidth: true; text: releaseRow.modelData.tag; color: ThemeBridge.text; font.pixelSize: 13; elide: Text.ElideRight }
            Text {
              Layout.fillWidth: true
              text: [releaseRow.modelData.date, downloads.size(releaseRow.modelData.size), releaseRow.modelData.fileName].filter(t => t !== "").join("  ·  ")
              color: ThemeBridge.textDim
              font.pixelSize: 11
              elide: Text.ElideRight
            }
          }
          Badge { visible: releaseRow.modelData.prerelease; label: "Pre-release"; warn: true }
          Badge { visible: !releaseRow.modelData.checked; label: "No checksum"; warn: true }
          Badge { visible: releaseRow.modelData.installed; label: "Installed"; strong: true }
          RButton {
            visible: releaseRow.modelData.notes !== ""
            small: true
            icon: "info"
            tip: "Release notes on GitHub"
            onClicked: Qt.openUrlExternally(releaseRow.modelData.notes)
          }
          RButton {
            visible: !releaseRow.modelData.installed
            enabled: !downloads.jobRunning
            small: true
            primary: true
            icon: "plus"
            text: "Install"
            onClicked: downloads.error = EmulatorDownloadsBridge.install(downloads.emulator, releaseRow.modelData.tag)
          }
        }
      }
    }

    RButton {
      visible: downloads.shownReleases.length > downloads.shownCount
      small: true
      text: "Show more"
      onClicked: downloads.shownCount += 10
    }
    ToggleRow {
      name: "Show pre-releases"
      note: "Test builds the project has not called finished yet."
      checked: downloads.showPrereleases
      onToggled: (value) => downloads.showPrereleases = value
    }
  }

  // ---- what Rancha installed
  SettingsCard {
    title: "Emulators downloaded by Rancha"
    note: EmulatorDownloadsBridge.folder

    Repeater {
      model: EmulatorDownloadsBridge.installed
      delegate: Row2 {
        id: installedRow
        required property var modelData
        RowLayout {
          anchors.fill: parent
          anchors.leftMargin: 12
          anchors.rightMargin: 8
          spacing: 10
          Icon { name: "gamepad"; size: 16; color: ThemeBridge.accentColor }
          ColumnLayout {
            Layout.fillWidth: true
            spacing: 1
            Text { Layout.fillWidth: true; text: installedRow.modelData.name + "  ·  " + installedRow.modelData.tag; color: ThemeBridge.text; font.pixelSize: 13; elide: Text.ElideRight }
            Text { Layout.fillWidth: true; text: installedRow.modelData.program || "No program found in it"; color: ThemeBridge.textDim; font.pixelSize: 11; elide: Text.ElideMiddle }
          }
          RButton {
            small: true
            visible: (installedRow.modelData.program || "") !== ""
            text: "Add"
            tip: "Add it to your emulators"
            onClicked: downloads.error = SettingsBridge.addEmulator(installedRow.modelData.preset, installedRow.modelData.program)
          }
          RButton {
            small: true
            danger: downloads.confirmRemove === installedRow.modelData.folder
            text: downloads.confirmRemove === installedRow.modelData.folder ? "Really remove?" : "Remove"
            onClicked: {
              if (downloads.confirmRemove === installedRow.modelData.folder) {
                downloads.confirmRemove = ""
                downloads.error = EmulatorDownloadsBridge.remove(installedRow.modelData.folder)
              } else {
                downloads.confirmRemove = installedRow.modelData.folder
              }
            }
          }
        }
      }
    }
    Note { visible: EmulatorDownloadsBridge.installed.length === 0; text: "Nothing downloaded yet." }
    RButton { small: true; icon: "folder"; text: "Open the folder"; onClicked: EmulatorDownloadsBridge.openFolder() }
  }
}
