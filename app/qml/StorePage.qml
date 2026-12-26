import QtQuick
import QtQuick.Layouts
import Rancha

// The Store tab of Settings: theme packs and sound packs listed in the Rancha Store repository
// (catalog.json; see rancha-store/README.md). Every card shows what the pack looks like or sounds like,
// and downloads / switches to it. The built-in packs (Rancha, Soft Marimba) are always listed.
ColumnLayout {
  id: store
  property string subTab: "themes"
  Layout.fillWidth: true
  spacing: 14

  Connections {
    target: StoreBridge
    function onPreviewReady(path) { SoundBridge.playFile(path) }
  }

  component StoreLabel: Text {
    Layout.fillWidth: true
    color: ThemeBridge.textDim
    font.pixelSize: 12
    wrapMode: Text.WordWrap
  }

  // ---- Themes / Sounds switch + Refresh
  RowLayout {
    Layout.fillWidth: true
    spacing: 10
    Rectangle {
      Layout.fillWidth: true
      implicitHeight: 44
      radius: ThemeBridge.radius
      color: ThemeBridge.cardColor
      border.color: ThemeBridge.border
      RowLayout {
        anchors.fill: parent
        anchors.margins: 4
        spacing: 4
        Repeater {
          model: [{ id: "themes", label: "Themes", icon: "palette" },
                  { id: "sounds", label: "Sounds", icon: "note" }]
          delegate: Rectangle {
            id: subTabButton
            required property var modelData
            readonly property bool chosen: store.subTab === modelData.id
            Layout.fillWidth: true
            Layout.fillHeight: true
            radius: ThemeBridge.radiusSmall
            color: chosen ? Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.16)
                          : (subMouse.containsMouse ? Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.07) : "transparent")
            border.color: chosen ? ThemeBridge.tint : "transparent"
            Behavior on color { ColorAnimation { duration: ThemeBridge.fastMs } }
            Row {
              anchors.centerIn: parent
              spacing: 7
              Icon {
                anchors.verticalCenter: parent.verticalCenter
                name: subTabButton.modelData.icon
                size: 15
                color: subTabButton.chosen ? ThemeBridge.tint : ThemeBridge.textDim
              }
              Text {
                anchors.verticalCenter: parent.verticalCenter
                text: subTabButton.modelData.label
                color: ThemeBridge.text
                font.pixelSize: 13
                font.weight: subTabButton.chosen ? Font.DemiBold : Font.Normal
              }
            }
            MouseArea {
              id: subMouse
              anchors.fill: parent
              hoverEnabled: true
              cursorShape: Qt.PointingHandCursor
              onClicked: {
                if (store.subTab !== subTabButton.modelData.id) SoundBridge.play("tap")
                store.subTab = subTabButton.modelData.id
              }
            }
          }
        }
      }
    }
    RButton {
      icon: "refresh"
      text: StoreBridge.status === "loading" ? "Checking…" : "Refresh"
      tip: "Ask the Rancha Store for the newest list of packs"
      enabled: StoreBridge.status !== "loading" && StoreBridge.busyId === ""
      onClicked: StoreBridge.refresh()
    }
  }

  // ---- status banner
  Rectangle {
    visible: StoreBridge.message !== "" || StoreBridge.status === "loading"
    Layout.fillWidth: true
    implicitHeight: statusRow.implicitHeight + 24
    radius: ThemeBridge.radius
    color: ThemeBridge.cardColor
    border.color: ThemeBridge.border
    RowLayout {
      id: statusRow
      anchors.left: parent.left
      anchors.right: parent.right
      anchors.verticalCenter: parent.verticalCenter
      anchors.leftMargin: 14
      anchors.rightMargin: 14
      spacing: 10
      Icon {
        Layout.alignment: Qt.AlignTop
        anchors.topMargin: 1
        name: StoreBridge.status === "loading" ? "refresh" : "info"
        size: 16
        color: StoreBridge.status === "offline" ? ThemeBridge.tint : ThemeBridge.textDim
        RotationAnimator on rotation {
          from: 0; to: 360; duration: 1200; loops: Animation.Infinite
          running: StoreBridge.status === "loading"
        }
      }
      StoreLabel {
        Layout.fillWidth: true
        text: StoreBridge.status === "loading" ? "Looking for packs in the Rancha Store…" : StoreBridge.message
        color: ThemeBridge.textDim
      }
    }
  }

  // ===== Themes =====
  Item {
    visible: store.subTab === "themes"
    Layout.fillWidth: true
    implicitHeight: themeFlow.childrenRect.height
    Flow {
      id: themeFlow
      width: parent.width
      spacing: 16
      readonly property real cardW: width >= 640 ? (width - spacing) / 2 : width
      Repeater {
        model: StoreBridge.themes
        delegate: Rectangle {
          id: themeCard
          required property var modelData
          property string pickedVariant: ""
          property bool previewFailed: false
          readonly property var variants: modelData.variants || []
          readonly property string shownVariant: {
            if (pickedVariant !== "" && variants.some(v => v.id === pickedVariant)) return pickedVariant
            if (ThemeBridge.activePack === modelData.id) {
              const current = variants.find(v => v.id === ThemeBridge.activeVariant)
              if (current) return current.id
            }
            return variants.length ? variants[0].id : ""
          }
          readonly property var shown: variants.find(v => v.id === shownVariant) || ({})
          readonly property string previewSource: shown && shown.preview ? shown.preview : ""
          readonly property bool installed: modelData.installed
          readonly property bool compatible: modelData.compatible !== false
          readonly property string minRancha: modelData.minRancha || ""
          readonly property bool inUse: ThemeBridge.activePack === modelData.id
                                      && ThemeBridge.activeVariant === shownVariant
          readonly property bool busy: StoreBridge.busyKind === "theme" && StoreBridge.busyId === modelData.id
          readonly property bool haveKnownUpdate: UpdateBridge.updateAvailable || UpdateBridge.downloading
                                                 || UpdateBridge.installing || UpdateBridge.updateReady
          readonly property string badge: modelData.builtIn ? "Comes with Rancha"
                                         : (!compatible ? "Update required" : (installed ? "Installed" : ""))
          width: themeFlow.cardW
          implicitHeight: previewBox.height + themeBody.implicitHeight + 32
          radius: ThemeBridge.radius
          color: ThemeBridge.cardColor
          border.width: inUse ? 2 : 1
          border.color: inUse ? ThemeBridge.tint : ThemeBridge.border
          clip: true
          onPreviewSourceChanged: previewFailed = false

          // preview picture
          Rectangle {
            id: previewBox
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            height: 190
            color: ThemeBridge.surface2
            Image {
              anchors.fill: parent
              source: themeCard.previewSource
              fillMode: Image.PreserveAspectCrop
              asynchronous: true
              cache: true
              sourceSize: Qt.size(780, 470)
              onStatusChanged: if (status === Image.Error) themeCard.previewFailed = true
            }
            Rectangle {
              anchors.fill: parent
              visible: themeCard.previewSource === "" || themeCard.previewFailed
              color: "transparent"
              gradient: Gradient {
                GradientStop { position: 0; color: ThemeBridge.tintFrom }
                GradientStop { position: 1; color: ThemeBridge.tintTo }
              }
              opacity: 0.28
            }
            Icon {
              anchors.centerIn: parent
              visible: themeCard.previewSource === "" || themeCard.previewFailed
              name: "palette"
              size: 34
              color: ThemeBridge.textDim
            }
            Rectangle {
              visible: themeCard.badge !== ""
              anchors.top: parent.top
              anchors.right: parent.right
              anchors.margins: 10
              height: 22
              width: badgeText.implicitWidth + 18
              radius: 11
              color: Qt.rgba(0, 0, 0, 0.48)
              Text {
                id: badgeText
                anchors.centerIn: parent
                text: themeCard.badge
                color: "white"
                font.pixelSize: 10
                font.weight: Font.DemiBold
              }
            }
          }

          ColumnLayout {
            id: themeBody
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: previewBox.bottom
            anchors.margins: 16
            spacing: 7

            RowLayout {
              Layout.fillWidth: true
              spacing: 8
              Text {
                Layout.fillWidth: true
                text: themeCard.modelData.name
                color: ThemeBridge.text
                font.family: ThemeBridge.fontBold
                font.weight: Font.Bold
                font.pixelSize: 16
                elide: Text.ElideRight
              }
              Text {
                visible: themeCard.modelData.author !== ""
                text: themeCard.modelData.author
                color: ThemeBridge.textDim
                font.pixelSize: 11
                elide: Text.ElideRight
                Layout.maximumWidth: 150
              }
            }
            StoreLabel {
              visible: themeCard.modelData.description !== ""
              text: themeCard.modelData.description
              maximumLineCount: 3
              elide: Text.ElideRight
            }
            Flow {
              visible: themeCard.variants.length > 1
              Layout.fillWidth: true
              spacing: 6
              Repeater {
                model: themeCard.variants
                delegate: Chip {
                  required property var modelData
                  label: modelData.name
                  selected: themeCard.shownVariant === modelData.id
                  onClicked: {
                    themeCard.pickedVariant = modelData.id
                    themeCard.previewFailed = false
                  }
                }
              }
            }
            Text {
              visible: !themeCard.compatible
              Layout.fillWidth: true
              text: "This theme needs Rancha " + themeCard.minRancha + " or newer (you have "
                    + CoreInfo.version + "). Please update Rancha to the latest version to use it."
              color: ThemeBridge.isDark ? "#ffb86b" : "#a15c00"
              font.pixelSize: 12
              wrapMode: Text.WordWrap
            }
            Text {
              visible: !themeCard.compatible && UpdateBridge.status === "upToDate"
              Layout.fillWidth: true
              text: "You already have the latest Rancha release; this theme needs a newer one."
              color: ThemeBridge.textDim
              font.pixelSize: 11
              wrapMode: Text.WordWrap
            }
            Text {
              visible: themeCard.modelData.error !== ""
              Layout.fillWidth: true
              text: themeCard.modelData.error
              color: ThemeBridge.isDark ? "#ff8080" : "#c0392b"
              font.pixelSize: 11
              wrapMode: Text.WordWrap
            }
            RowLayout {
              Layout.fillWidth: true
              Layout.topMargin: 3
              spacing: 8
              Item { Layout.fillWidth: true }
              RButton {
                visible: !themeCard.compatible
                primary: true
                small: true
                icon: "refresh"
                text: UpdateBridge.checking ? "Checking…"
                    : (themeCard.haveKnownUpdate ? "Update Rancha" : "Check for updates")
                tip: UpdateBridge.updatesSupported
                     ? "Check GitHub for the latest Rancha release and install it to use this theme"
                     : "Update checks run only in the installed release build (the Linux AppImage or the Windows release)."
                enabled: UpdateBridge.updatesSupported && !UpdateBridge.backupCopy && !UpdateBridge.checking
                onClicked: {
                  if (themeCard.haveKnownUpdate) UpdateBridge.showUpdateDialog()
                  else UpdateBridge.checkNow()
                }
              }
              RButton {
                visible: themeCard.installed && themeCard.compatible
                primary: !themeCard.inUse
                small: true
                icon: themeCard.inUse ? "check" : "palette"
                text: themeCard.inUse ? "In use" : "Use"
                tip: "Use " + themeCard.modelData.name + " · " + (themeCard.shown.name || themeCard.shownVariant)
                enabled: !themeCard.inUse && StoreBridge.busyId === ""
                onClicked: ThemeBridge.usePack(themeCard.modelData.id, themeCard.shownVariant)
              }
              RButton {
                visible: !themeCard.installed && themeCard.compatible
                primary: true
                small: true
                icon: "download"
                text: themeCard.busy ? "Downloading…" : "Download"
                tip: "Download this theme pack and keep it on this PC"
                enabled: StoreBridge.busyId === ""
                onClicked: StoreBridge.installTheme(themeCard.modelData.id)
              }
            }
          }
        }
      }
    }
  }

  // ===== Sounds =====
  Item {
    visible: store.subTab === "sounds"
    Layout.fillWidth: true
    implicitHeight: soundFlow.childrenRect.height
    Flow {
      id: soundFlow
      width: parent.width
      spacing: 16
      readonly property real cardW: width >= 640 ? (width - spacing) / 2 : width
      Repeater {
        model: StoreBridge.sounds
        delegate: Rectangle {
          id: soundCard
          required property var modelData
          readonly property bool installed: modelData.installed
          readonly property bool inUse: SettingsBridge.soundPack === modelData.id
          readonly property bool busy: StoreBridge.busyKind === "sound" && StoreBridge.busyId === modelData.id
          readonly property bool loadingSample: StoreBridge.previewing === modelData.id
          readonly property string badge: modelData.builtIn ? "Comes with Rancha" : (installed ? "Installed" : "")
          width: soundFlow.cardW
          implicitHeight: soundBody.implicitHeight + 32
          radius: ThemeBridge.radius
          color: ThemeBridge.cardColor
          border.width: inUse ? 2 : 1
          border.color: inUse ? ThemeBridge.tint : ThemeBridge.border
          clip: true

          ColumnLayout {
            id: soundBody
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 16
            spacing: 8

            RowLayout {
              Layout.fillWidth: true
              spacing: 12
              Rectangle {
                Layout.preferredWidth: 58
                Layout.preferredHeight: 58
                radius: ThemeBridge.radiusSmall
                gradient: Gradient {
                  GradientStop { position: 0; color: ThemeBridge.tintFrom }
                  GradientStop { position: 1; color: ThemeBridge.tintTo }
                }
                opacity: soundCard.modelData.previewAvailable ? 1 : 0.55
                Icon {
                  anchors.centerIn: parent
                  name: "note"
                  size: 26
                  color: ThemeBridge.tintInk
                }
              }
              ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                RowLayout {
                  Layout.fillWidth: true
                  spacing: 8
                  Text {
                    Layout.fillWidth: true
                    text: soundCard.modelData.name
                    color: ThemeBridge.text
                    font.family: ThemeBridge.fontBold
                    font.weight: Font.Bold
                    font.pixelSize: 15
                    elide: Text.ElideRight
                  }
                  Rectangle {
                    visible: soundCard.badge !== ""
                    height: 20
                    width: badgeTxt.implicitWidth + 16
                    radius: 10
                    color: ThemeBridge.pillColor
                    Text {
                      id: badgeTxt
                      anchors.centerIn: parent
                      text: soundCard.badge
                      color: ThemeBridge.textDim
                      font.pixelSize: 9
                      font.weight: Font.DemiBold
                    }
                  }
                }
                Text {
                  visible: soundCard.modelData.author !== ""
                  Layout.fillWidth: true
                  text: "by " + soundCard.modelData.author
                  color: ThemeBridge.textDim
                  font.pixelSize: 11
                  elide: Text.ElideRight
                }
                Text {
                  Layout.fillWidth: true
                  text: soundCard.modelData.count > 0
                        ? soundCard.modelData.count + (soundCard.modelData.count === 1 ? " sound" : " sounds")
                        : "Fallback sounds only"
                  color: ThemeBridge.textDim
                  font.pixelSize: 11
                }
              }
            }
            StoreLabel {
              visible: soundCard.modelData.description !== ""
              text: soundCard.modelData.description
              maximumLineCount: 3
              elide: Text.ElideRight
            }
            Text {
              visible: soundCard.modelData.error !== ""
              Layout.fillWidth: true
              text: soundCard.modelData.error
              color: ThemeBridge.isDark ? "#ff8080" : "#c0392b"
              font.pixelSize: 11
              wrapMode: Text.WordWrap
            }
            RowLayout {
              Layout.fillWidth: true
              Layout.topMargin: 3
              spacing: 8
              RButton {
                small: true
                icon: soundCard.loadingSample ? "refresh" : "play"
                sound: ""
                text: soundCard.loadingSample ? "Loading…"
                    : (!soundCard.modelData.previewAvailable ? "No sample" : "Play sample")
                tip: soundCard.modelData.previewAvailable
                     ? "Hear a short sample of this sound pack (works even with sounds off)"
                     : "This sound pack has no sample sound"
                enabled: soundCard.modelData.previewAvailable
                         && StoreBridge.previewing === "" && !soundCard.loadingSample
                onClicked: StoreBridge.previewSound(soundCard.modelData.id)
              }
              Item { Layout.fillWidth: true }
              RButton {
                visible: soundCard.installed
                primary: !soundCard.inUse
                small: true
                icon: soundCard.inUse ? "check" : "note"
                text: soundCard.inUse ? "In use" : "Use"
                tip: "Use " + soundCard.modelData.name + " for Rancha's sounds"
                enabled: !soundCard.inUse && StoreBridge.busyId === ""
                onClicked: SettingsBridge.soundPack = soundCard.modelData.id
              }
              RButton {
                visible: !soundCard.installed
                primary: true
                small: true
                icon: "download"
                text: soundCard.busy ? "Downloading…" : "Download"
                tip: "Download this sound pack and keep it on this PC"
                enabled: StoreBridge.busyId === ""
                onClicked: StoreBridge.installSound(soundCard.modelData.id)
              }
            }
          }
        }
      }
    }
  }

  // ---- empty states
  Rectangle {
    visible: store.subTab === "themes" && StoreBridge.status !== "loading" && StoreBridge.themes.length === 0
    Layout.fillWidth: true
    implicitHeight: 92
    radius: ThemeBridge.radius
    color: ThemeBridge.cardColor
    border.color: ThemeBridge.border
    StoreLabel {
      anchors.centerIn: parent
      width: parent.width - 48
      horizontalAlignment: Text.AlignHCenter
      text: "No theme packs were found yet. Press Refresh or check the Rancha Store repository."
    }
  }
  Rectangle {
    visible: store.subTab === "sounds" && StoreBridge.status !== "loading" && StoreBridge.sounds.length === 0
    Layout.fillWidth: true
    implicitHeight: 92
    radius: ThemeBridge.radius
    color: ThemeBridge.cardColor
    border.color: ThemeBridge.border
    StoreLabel {
      anchors.centerIn: parent
      width: parent.width - 48
      horizontalAlignment: Text.AlignHCenter
      text: "No sound packs were found yet. Press Refresh or check the Rancha Store repository."
    }
  }
  Item { Layout.preferredHeight: 2 }
}
