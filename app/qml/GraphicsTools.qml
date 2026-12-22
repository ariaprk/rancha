pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Rancha

// Settings > Linux gaming > Graphics: DXVK and VKD3D-Proton versions from GitHub. Rancha unpacks them into its tools
// folder (<tools folder>/dxvk/<tag>, <tools folder>/vkd3d/<tag>). A game's Wine options pick a version; Proton always
// uses the one it brings.
ColumnLayout {
  id: graphics
  spacing: 20

  property string toolId: "dxvk"
  property string error: ""
  property string confirmRemove: ""

  readonly property var tools: [
    { id: "dxvk", name: "DXVK", note: "DirectX 8 to 11 through Vulkan. For plain Wine builds." },
    { id: "vkd3d", name: "VKD3D-Proton", note: "DirectX 12 through Vulkan. For plain Wine builds." }
  ]
  readonly property string toolName: toolId === "vkd3d" ? "VKD3D-Proton" : "DXVK"
  readonly property var job: GraphicsToolsBridge.job
  readonly property bool jobRunning: job.stage === "downloading" || job.stage === "unpacking"
  // read again whenever the bridge changes (revision changes after a finished or removed version)
  readonly property var listing: {
    const revision = GraphicsToolsBridge.revision
    const running = GraphicsToolsBridge.job
    return revision >= 0 ? GraphicsToolsBridge.releases(graphics.toolId) : ({})
  }
  readonly property var versions: GraphicsToolsBridge.versions[toolId] || []
  readonly property var releases: listing.releases || []

  function size(bytes) {
    if (!bytes) return ""
    return bytes >= 1073741824 ? (bytes / 1073741824).toFixed(2) + " GB" : Math.max(1, Math.round(bytes / 1048576)) + " MB"
  }
  function stageText(j) {
    switch (j.stage) {
    case "downloading": return j.total > 0 ? graphics.size(j.received) + " of " + graphics.size(j.total) : graphics.size(j.received)
    case "unpacking": return "Unpacking…"
    case "done": return "Installed"
    case "cancelled": return "Cancelled"
    default: return j.error || ""
    }
  }
  function fraction(j) {
    if (j.stage === "done") return 1
    if (j.stage === "downloading" && j.total > 0) return Math.min(1, j.received / j.total)
    return 0
  }
  function ensureListed() {
    if (!visible || !GraphicsToolsBridge.available) return
    const l = listing
    if (!l.fetched && !l.loading && (l.error || "") === "") GraphicsToolsBridge.refresh(toolId)
  }
  onVisibleChanged: if (visible) ensureListed()
  onToolIdChanged: { error = ""; confirmRemove = ""; ensureListed() }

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
  component Badge: Rectangle {
    property string label
    property bool strong: false
    implicitWidth: badgeText.implicitWidth + 14
    implicitHeight: 20
    radius: 10
    color: strong ? Qt.rgba(ThemeBridge.accentColor.r, ThemeBridge.accentColor.g, ThemeBridge.accentColor.b, 0.22)
                  : Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.08)
    Text {
      id: badgeText
      anchors.centerIn: parent
      text: parent.label
      color: parent.strong ? ThemeBridge.accentColor : ThemeBridge.textDim
      font.pixelSize: 11
      font.weight: Font.DemiBold
    }
  }
  component Row2: Rectangle {
    Layout.fillWidth: true
    implicitHeight: 46
    radius: ThemeBridge.radiusSmall
    color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.04)
    border.color: ThemeBridge.border
  }

  Flow {
    Layout.fillWidth: true
    spacing: 6
    Repeater {
      model: graphics.tools
      delegate: Chip {
        required property var modelData
        label: modelData.name
        tip: modelData.note
        selected: graphics.toolId === modelData.id
        onClicked: { graphics.toolId = modelData.id; SoundBridge.play("tap") }
      }
    }
  }

  Rectangle {
    visible: graphics.error !== ""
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
      text: graphics.error
      color: "#ff6b6b"
      font.pixelSize: 12
      wrapMode: Text.WordWrap
    }
  }

  SettingsCard {
    title: "Download " + graphics.toolName
    note: "From GitHub (doitsujin/dxvk or HansKristian-Work/vkd3d-proton). Pick a version, then choose it in a game's Wine options. Versions stay in Rancha's tools folder."

    RowLayout {
      Layout.fillWidth: true
      spacing: 8
      Note {
        text: graphics.listing.loading ? "Asking GitHub…"
            : (graphics.listing.error || "") !== "" ? graphics.listing.error
            : graphics.releases.length === 0 ? "No versions were found."
            : graphics.job && graphics.job.tool === graphics.toolId ? graphics.toolName + " " + graphics.job.tag + " · " + graphics.stageText(graphics.job)
            : graphics.releases.length + " versions on GitHub."
      }
      RButton {
        small: true
        icon: "refresh"
        text: "Check again"
        enabled: !graphics.listing.loading && !graphics.jobRunning
        onClicked: { graphics.error = ""; GraphicsToolsBridge.refresh(graphics.toolId) }
      }
      RButton {
        small: true
        icon: "folder"
        text: "Open the folder"
        onClicked: GamingBridge.openFolder(GraphicsToolsBridge.toolsFolder)
      }
    }
    RowLayout {
      visible: graphics.job && graphics.job.tool === graphics.toolId && graphics.job.stage !== undefined
      Layout.fillWidth: true
      spacing: 8
      Rectangle {
        Layout.fillWidth: true
        implicitHeight: 6
        radius: 3
        color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.08)
        Rectangle {
          width: parent.width * graphics.fraction(graphics.job)
          height: parent.height
          radius: 3
          color: graphics.job.stage === "failed" ? "#ff6b6b" : ThemeBridge.accentColor
        }
      }
      RButton {
        small: true
        icon: "close"
        text: graphics.jobRunning ? "Cancel" : "Hide"
        onClicked: graphics.jobRunning ? GraphicsToolsBridge.cancel() : GraphicsToolsBridge.dismiss()
      }
    }
    Repeater {
      model: graphics.releases.slice(0, 14)
      delegate: Row2 {
        id: releaseRow
        required property var modelData
        Text {
          x: 12
          anchors.verticalCenter: parent.verticalCenter
          width: parent.width - 150
          text: (releaseRow.modelData.tag || "") + (releaseRow.modelData.prerelease ? "  ·  pre-release" : "")
                + (releaseRow.modelData.date ? "  ·  " + releaseRow.modelData.date.slice(0, 10) : "")
                + (releaseRow.modelData.size ? "  ·  " + graphics.size(releaseRow.modelData.size) : "")
          color: ThemeBridge.text
          font.pixelSize: 12
          elide: Text.ElideRight
        }
        RowLayout {
          anchors.right: parent.right
          anchors.rightMargin: 8
          anchors.verticalCenter: parent.verticalCenter
          spacing: 6
          Badge { visible: releaseRow.modelData.installed; label: "Installed"; strong: true }
          RButton {
            small: true
            icon: "plus"
            visible: !releaseRow.modelData.installed
            enabled: GraphicsToolsBridge.available && !graphics.jobRunning
            text: "Install"
            onClicked: {
              graphics.error = ""
              GraphicsToolsBridge.dismiss()
              graphics.error = GraphicsToolsBridge.install(graphics.toolId, releaseRow.modelData.tag)
            }
          }
        }
      }
    }
  }

  SettingsCard {
    visible: graphics.versions.length > 0
    title: "Installed " + graphics.toolName
    note: "Removing a version only deletes its files; a game that used it falls back to its build's own."

    Repeater {
      model: graphics.versions
      delegate: Row2 {
        id: versionRow
        required property var modelData
        Text {
          x: 12
          anchors.verticalCenter: parent.verticalCenter
          width: parent.width - 160
          text: versionRow.modelData
          color: ThemeBridge.text
          font.pixelSize: 13
          elide: Text.ElideRight
        }
        RowLayout {
          anchors.right: parent.right
          anchors.rightMargin: 8
          anchors.verticalCenter: parent.verticalCenter
          spacing: 6
          RButton {
            small: true
            icon: "close"
            enabled: !graphics.jobRunning
            text: graphics.confirmRemove === versionRow.modelData ? "Remove for sure" : "Remove"
            onClicked: {
              if (graphics.confirmRemove !== versionRow.modelData) { graphics.confirmRemove = versionRow.modelData; return }
              graphics.confirmRemove = ""
              graphics.error = ""
              const problem = GraphicsToolsBridge.remove(graphics.toolId, versionRow.modelData)
              if (problem !== "") graphics.error = problem
            }
          }
        }
      }
    }
  }

  SettingsCard {
    visible: !GraphicsToolsBridge.available
    title: "Not available"
    Note { text: "Graphics layer downloads are only available on Linux." }
  }
}
