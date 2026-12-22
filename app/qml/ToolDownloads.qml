pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Rancha

// Settings > Linux gaming > Downloads (R10b). Pick a project (GE-Proton, Proton-CachyOS, Kron4ek's Wine), see its
// newest releases from GitHub, install one (they wait in a queue and download one at a time), and remove what Rancha
// installed. All the work is ToolDownloadsBridge's; a new or removed build makes the version list look again.
ColumnLayout {
  id: downloads
  spacing: 20

  property string source: ToolDownloadsBridge.sources.length > 0 ? ToolDownloadsBridge.sources[0].id : ""
  property bool showPrereleases: false
  property int shownCount: 8
  property string error: ""
  property string confirmRemove: ""  // the installed build whose Remove waits for a second press

  // read again whenever the bridge's revision changes (releases() itself has no change signal)
  readonly property var listing: {
    const revision = ToolDownloadsBridge.revision
    return revision >= 0 ? ToolDownloadsBridge.releases(downloads.source) : ({})
  }
  readonly property var shownReleases: (listing.releases || []).filter(r => downloads.showPrereleases || !r.prerelease)

  function size(bytes) {
    if (!bytes) return ""
    return bytes >= 1073741824 ? (bytes / 1073741824).toFixed(2) + " GB" : Math.max(1, Math.round(bytes / 1048576)) + " MB"
  }
  function ensureListed() {
    if (visible && source !== "" && !listing.fetched && !listing.loading && listing.error === "")
      ToolDownloadsBridge.refresh(source)
  }
  function stageText(job) {
    if (job.cancelling) return "Cancelling…"
    switch (job.stage) {
    case "queued": return "Waiting for the download before it"
    case "downloading": return job.total > 0 ? size(job.received) + " of " + size(job.total) : size(job.received)
    case "checking": return "Checking the checksum…"
    case "unpacking": return "Unpacking… " + size(job.received)
    case "done": return "Installed"
    case "cancelled": return "Cancelled"
    default: return job.error
    }
  }
  function fraction(job) {
    if (job.stage === "done") return 1
    if ((job.stage === "downloading" || job.stage === "checking") && job.total > 0) return Math.min(1, job.received / job.total)
    return 0
  }

  onVisibleChanged: if (visible) { ToolDownloadsBridge.rescanInstalled(); ensureListed() }
  onSourceChanged: { shownCount = 8; ensureListed() }
  Component.onCompleted: ensureListed()

  Connections {
    target: ToolDownloadsBridge
    function onToolsChanged() { GamingBridge.rescan() }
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
  component Note: Text {
    Layout.fillWidth: true
    color: ThemeBridge.textDim
    font.pixelSize: 13
    lineHeight: 1.38
    wrapMode: Text.WordWrap
    linkColor: ThemeBridge.accentColor
    onLinkActivated: (link) => Qt.openUrlExternally(link)
    HoverHandler { cursorShape: parent.hoveredLink !== "" ? Qt.PointingHandCursor : Qt.ArrowCursor }
  }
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

  // ---- the queue (only while there is something in it)
  SettingsCard {
    visible: ToolDownloadsBridge.jobs.length > 0
    title: "Downloads"
    note: "One at a time, in order. A download that stops continues where it stopped when you press Install again."

    Repeater {
      model: ToolDownloadsBridge.jobs
      delegate: Row2 {
        id: jobRow
        required property var modelData
        readonly property bool ended: ["done", "failed", "cancelled"].indexOf(modelData.stage) >= 0
        implicitHeight: 62
        border.color: modelData.stage === "failed" ? Qt.rgba(1, 0.42, 0.42, 0.5) : ThemeBridge.border
        RowLayout {
          anchors.fill: parent
          anchors.leftMargin: 12
          anchors.rightMargin: 8
          spacing: 10
          Icon {
            name: jobRow.modelData.stage === "done" ? "check" : "wine"
            size: 16
            color: jobRow.modelData.stage === "done" ? "#3ecf8e" : ThemeBridge.accentColor
          }
          ColumnLayout {
            Layout.fillWidth: true
            spacing: 4
            Text {
              Layout.fillWidth: true
              text: jobRow.modelData.name + "  ·  " + jobRow.modelData.source
              color: ThemeBridge.text
              font.pixelSize: 13
              elide: Text.ElideRight
            }
            Rectangle {
              visible: !jobRow.ended && jobRow.modelData.stage !== "queued"
              Layout.fillWidth: true
              implicitHeight: 5
              radius: 2.5
              color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.1)
              Rectangle {
                id: fill
                readonly property real part: downloads.fraction(jobRow.modelData)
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
              text: downloads.stageText(jobRow.modelData)
              color: jobRow.modelData.stage === "failed" ? "#ff6b6b" : ThemeBridge.textDim
              font.pixelSize: 11
              elide: Text.ElideRight
            }
          }
          RButton {
            small: true
            visible: !jobRow.ended
            enabled: !jobRow.modelData.cancelling
            text: "Cancel"
            onClicked: ToolDownloadsBridge.cancel(jobRow.modelData.key)
          }
          RButton {
            small: true
            visible: jobRow.ended
            icon: "close"
            tip: "Clear from the list"
            onClicked: ToolDownloadsBridge.dismiss(jobRow.modelData.key)
          }
        }
      }
    }
  }

  // ---- what can be downloaded
  SettingsCard {
    title: "Get a version"
    note: "Rancha downloads only from each project's own GitHub releases, checks the file against its published checksum when there is one, and unpacks it into its own folder."

    Flow {
      Layout.fillWidth: true
      spacing: 8
      Repeater {
        model: ToolDownloadsBridge.sources
        delegate: RButton {
          id: sourceButton
          required property var modelData
          small: true
          primary: downloads.source === sourceButton.modelData.id
          text: sourceButton.modelData.name
          onClicked: { downloads.error = ""; downloads.source = sourceButton.modelData.id }
        }
      }
    }

    RowLayout {
      Layout.fillWidth: true
      spacing: 8
      Text {
        Layout.fillWidth: true
        text: downloads.listing.loading ? "Asking GitHub…"
              : downloads.listing.error !== "" ? downloads.listing.error
              : !downloads.listing.fetched ? ""
              : downloads.shownReleases.length === 0 ? "No version to download."
              : downloads.shownReleases.length + " versions"
        color: downloads.listing.error !== "" ? "#ff6b6b" : ThemeBridge.text
        font.pixelSize: 13
        wrapMode: Text.WordWrap
      }
      RButton {
        small: true
        icon: "refresh"
        text: "Check again"
        enabled: !downloads.listing.loading
        onClicked: { downloads.error = ""; ToolDownloadsBridge.refresh(downloads.source) }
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
            Text { Layout.fillWidth: true; text: releaseRow.modelData.folder; color: ThemeBridge.text; font.pixelSize: 13; elide: Text.ElideRight }
            Text {
              Layout.fillWidth: true
              text: [releaseRow.modelData.date, downloads.size(releaseRow.modelData.size)].filter(t => t !== "").join("  ·  ")
              color: ThemeBridge.textDim
              font.pixelSize: 11
            }
          }
          Badge { visible: releaseRow.modelData.prerelease; label: "Pre-release"; warn: true }
          Badge { visible: !releaseRow.modelData.checksum; label: "No checksum"; warn: true }
          Badge { visible: releaseRow.modelData.installed; label: "Installed"; strong: true }
          Badge { visible: releaseRow.modelData.busy; label: "In the queue" }
          RButton {
            visible: releaseRow.modelData.notes !== ""
            small: true
            icon: "info"
            tip: "Release notes on GitHub"
            onClicked: Qt.openUrlExternally(releaseRow.modelData.notes)
          }
          RButton {
            visible: !releaseRow.modelData.installed && !releaseRow.modelData.busy
            small: true
            primary: true
            icon: "plus"
            text: "Install"
            onClicked: downloads.error = ToolDownloadsBridge.install(downloads.source, releaseRow.modelData.tag)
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
    title: "Installed by Rancha"
    note: ToolDownloadsBridge.toolsFolder

    Repeater {
      model: ToolDownloadsBridge.installed
      delegate: Row2 {
        id: installedRow
        required property var modelData
        RowLayout {
          anchors.fill: parent
          anchors.leftMargin: 12
          anchors.rightMargin: 8
          spacing: 10
          Icon {
            name: "wine"
            size: 16
            color: installedRow.modelData.kind === "proton" ? ThemeBridge.accentColor : ThemeBridge.textDim
          }
          Text { Layout.fillWidth: true; text: installedRow.modelData.folder; color: ThemeBridge.text; font.pixelSize: 13; elide: Text.ElideRight }
          Badge { visible: !installedRow.modelData.works; label: "Incomplete"; warn: true }
          Badge { label: installedRow.modelData.kind === "proton" ? "Proton" : "Wine" }
          RButton {
            small: true
            danger: downloads.confirmRemove === installedRow.modelData.path
            text: downloads.confirmRemove === installedRow.modelData.path ? "Really remove?" : "Remove"
            onClicked: {
              if (downloads.confirmRemove === installedRow.modelData.path) {
                downloads.confirmRemove = ""
                downloads.error = ToolDownloadsBridge.remove(installedRow.modelData.kind, installedRow.modelData.folder)
              } else {
                downloads.confirmRemove = installedRow.modelData.path
              }
            }
          }
        }
      }
    }
    Note { visible: ToolDownloadsBridge.installed.length === 0; text: "Nothing downloaded yet." }
    RButton { small: true; icon: "folder"; text: "Open the folder"; onClicked: ToolDownloadsBridge.openToolsFolder() }
  }
}
