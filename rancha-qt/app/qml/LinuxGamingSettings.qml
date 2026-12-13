import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Rancha

// Settings > Linux gaming (R10a): the Wine / Proton versions found on this PC, which one games use by default, umu-run
// (never required), where the prefixes go and the options new games start with. Everything goes through GamingBridge,
// which has the core check it before gaming.json is saved.
ColumnLayout {
  id: gaming
  Layout.fillWidth: true
  spacing: 16

  property string error: ""
  readonly property bool umuFound: GamingBridge.umuRun !== ""
  readonly property string prefixesShown: GamingBridge.prefixesFolder !== "" ? GamingBridge.prefixesFolder
                                                                             : GamingBridge.defaultPrefixesFolder
  // "Automatic" first, then every version found, then the chosen one when it is not installed any more.
  readonly property var buildChoices: {
    const builds = GamingBridge.builds
    const best = GamingBridge.recommended
    const chosen = GamingBridge.defaultBuild
    return [{ bin: "", label: "Automatic" + (best !== "" ? " (now " + GamingBridge.buildLabel(best) + ")" : "") }]
      .concat(builds.map(b => ({ bin: b.bin, label: b.label + " · " + b.source })))
      .concat(chosen !== "" && !builds.some(b => b.bin === chosen) ? [{ bin: chosen, label: chosen + " (not found)" }] : [])
  }

  onVisibleChanged: if (visible) GamingBridge.ensureScanned()
  Component.onCompleted: if (visible) GamingBridge.ensureScanned()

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
  component Note: Text { Layout.fillWidth: true; color: ThemeBridge.textDim; font.pixelSize: 12; wrapMode: Text.WordWrap }
  component Label: Text { Layout.fillWidth: true; color: ThemeBridge.text; font.pixelSize: 13; font.weight: Font.DemiBold }

  Rectangle {
    visible: gaming.error !== ""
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
      text: gaming.error
      color: "#ff6b6b"
      font.pixelSize: 12
      wrapMode: Text.WordWrap
    }
  }

  // ---- the versions
  SettingsCard {
    title: "Wine and Proton versions"
    note: "Rancha looks in its own folder and in the folders of Steam, Heroic, Lutris and Bottles, and uses your distribution's Wine too. Nothing is downloaded or changed."

    RowLayout {
      Layout.fillWidth: true
      spacing: 8
      Text {
        Layout.fillWidth: true
        text: !GamingBridge.scanned ? "Looking…"
              : GamingBridge.builds.length === 0 ? "None found yet."
              : GamingBridge.builds.length === 1 ? "1 version found." : GamingBridge.builds.length + " versions found."
        color: ThemeBridge.text
        font.pixelSize: 13
      }
      RButton { small: true; icon: "refresh"; text: "Look again"; onClicked: { gaming.error = ""; GamingBridge.rescan() } }
      RButton { small: true; icon: "plus"; text: "Add by hand…"; onClicked: { gaming.error = ""; customPicker.open() } }
    }

    Repeater {
      model: GamingBridge.builds
      delegate: Rectangle {
        id: buildRow
        required property var modelData
        Layout.fillWidth: true
        implicitHeight: 50
        radius: ThemeBridge.radiusSmall
        color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.04)
        border.color: buildRow.modelData.bin === GamingBridge.defaultBuild ? ThemeBridge.accentColor : ThemeBridge.border
        RowLayout {
          anchors.fill: parent
          anchors.leftMargin: 12
          anchors.rightMargin: 8
          spacing: 10
          Icon {
            name: "wine"
            size: 16
            color: buildRow.modelData.kind === "proton" ? ThemeBridge.accentColor : ThemeBridge.textDim
          }
          ColumnLayout {
            Layout.fillWidth: true
            spacing: 1
            Text { Layout.fillWidth: true; text: buildRow.modelData.label; color: ThemeBridge.text; font.pixelSize: 13; elide: Text.ElideRight }
            Text { Layout.fillWidth: true; text: buildRow.modelData.bin; color: ThemeBridge.textDim; font.pixelSize: 11; elide: Text.ElideMiddle }
          }
          Badge { visible: buildRow.modelData.recommended; label: "Recommended"; strong: true }
          Badge { label: buildRow.modelData.kind === "proton" ? "Proton" : "Wine" }
          Badge { label: buildRow.modelData.source }
          RButton {
            visible: buildRow.modelData.custom
            small: true
            icon: "close"
            tip: "Remove this version from the list (the files stay)"
            onClicked: GamingBridge.removeCustomBuild(buildRow.modelData.bin)
          }
        }
      }
    }

    Note {
      visible: GamingBridge.scanned && GamingBridge.builds.length === 0
      text: "Install Wine from your distribution, or put a Proton build (for example GE-Proton) into ~/.steam/root/compatibilitytools.d, then press Look again."
    }

    Label { text: "Used by default"; Layout.topMargin: 6 }
    RComboBox {
      Layout.fillWidth: true
      textRole: "label"
      valueRole: "bin"
      model: gaming.buildChoices
      currentIndex: Math.max(0, gaming.buildChoices.findIndex(c => c.bin === GamingBridge.defaultBuild))
      onActivated: GamingBridge.defaultBuild = currentValue
    }
    Note { text: "Automatic takes the newest Proton-GE, then other Proton builds, then Wine. A game can pick its own in its edit window." }

    ToggleRow {
      Layout.topMargin: 4
      name: "Also list Valve's Proton"
      note: "The Proton versions Steam installs in steamapps/common. They work best through Steam itself, so they are hidden unless you want them."
      checked: GamingBridge.showValveProton
      onToggled: (value) => GamingBridge.showValveProton = value
    }
  }

  // ---- umu
  SettingsCard {
    title: "umu-launcher"
    note: "Starts Proton games inside Steam's runtime, the way Steam does, which helps some games. It is never required."

    RowLayout {
      Layout.fillWidth: true
      spacing: 8
      Rectangle {
        Layout.alignment: Qt.AlignTop
        Layout.topMargin: 5
        width: 8
        height: 8
        radius: 4
        color: gaming.umuFound ? "#3ecf8e" : "#ffb454"
      }
      Text {
        Layout.fillWidth: true
        text: gaming.umuFound ? "Installed: " + GamingBridge.umuRun
                              : "Not installed. Proton games start with Proton alone; install umu-launcher from your distribution to use it."
        color: ThemeBridge.text
        font.pixelSize: 12
        wrapMode: Text.WrapAnywhere
      }
    }
    ToggleRow {
      name: "Use umu-run for Proton games"
      note: "When this is off, or a game turns it off in its own options, Proton starts the game directly."
      checked: GamingBridge.useUmu
      onToggled: (value) => GamingBridge.useUmu = value
    }
  }

  // ---- prefixes
  SettingsCard {
    title: "Prefixes"
    note: "Every game gets its own Windows folder (a prefix) with its saves and settings, made at its first start."

    Text {
      Layout.fillWidth: true
      text: gaming.prefixesShown
      color: ThemeBridge.text
      font.pixelSize: 13
      wrapMode: Text.WrapAnywhere
    }
    Note { visible: GamingBridge.prefixesFolder === ""; text: "The default folder." }
    Flow {
      Layout.fillWidth: true
      spacing: 8
      RButton { small: true; icon: "folder"; text: "Change…"; onClicked: prefixesPicker.open() }
      RButton {
        small: true
        visible: GamingBridge.folderExists(gaming.prefixesShown)
        text: "Open"
        onClicked: GamingBridge.openFolder(gaming.prefixesShown)
      }
      RButton { small: true; visible: GamingBridge.prefixesFolder !== ""; text: "Back to the default"; onClicked: GamingBridge.prefixesFolder = "" }
    }
    Note { text: "Only new prefixes go to a new folder; games that have one keep it." }
  }

  // ---- options for new games
  SettingsCard {
    title: "Options for new games"
    note: "A game takes a copy of these at its first start or when you change its options in its edit window; after that, change them there."

    WineOptionsEditor {
      id: defaultsEditor
      options: GamingBridge.defaults
      umuAllowed: GamingBridge.useUmu && gaming.umuFound
      onEdited: (next) => gaming.error = GamingBridge.setDefaults(next)
    }
  }

  FileDialog {
    id: customPicker
    title: "Choose the \"proton\" file of a Proton build, or bin/wine of a Wine build"
    onAccepted: gaming.error = GamingBridge.addCustomBuild(LibraryModel.localPath(selectedFile))
  }
  FolderDialog {
    id: prefixesPicker
    title: "Choose the folder for new prefixes"
    onAccepted: GamingBridge.prefixesFolder = LibraryModel.localPath(selectedFolder)
  }
}
