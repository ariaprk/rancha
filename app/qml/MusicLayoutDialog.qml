import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Rancha

// "Edit…" from the song list header menu: how the rows look (height, cover in rows, stripes).
// Idea from Tauon's "layout" menu; no code taken.
Popup {
  id: root
  signal fitColumnsRequested()  // the song list shares its width between the columns again
  onAboutToShow: SoundBridge.play("open")
  onAboutToHide: SoundBridge.play("close")
  modal: true
  focus: true
  closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
  anchors.centerIn: Overlay.overlay
  width: 400
  padding: 20
  background: Rectangle { radius: ThemeBridge.radius; color: ThemeBridge.surface; border.color: ThemeBridge.border; SurfaceGloss {} }
  Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.45) }

  readonly property bool coverShown: SongListModel.columns.indexOf("cover") >= 0
  readonly property var presets: [["Compact", 28], ["Normal", 44], ["Roomy", 56], ["Big covers", 76]]

  contentItem: ColumnLayout {
    spacing: 14
    Text { text: "Edit layout"; color: ThemeBridge.text; font.pixelSize: 17; font.bold: true }

    RowLayout {
      Layout.fillWidth: true
      Text { text: "Row height"; color: ThemeBridge.text; Layout.fillWidth: true }
      Text { text: Math.round(height_.value) + " px"; color: ThemeBridge.textDim }
    }
    RSlider {
      id: height_
      Layout.fillWidth: true
      from: 24; to: 96; stepSize: 2
      value: SettingsBridge.musicRowHeight
      // saved when let go, so the settings file is not written on every pixel
      onPressedChanged: if (!pressed) SettingsBridge.musicRowHeight = Math.round(value)
      onMoved: if (!pressed) SettingsBridge.musicRowHeight = Math.round(value)
    }
    Flow {
      Layout.fillWidth: true
      spacing: 6
      Repeater {
        model: root.presets
        delegate: RButton {
          required property var modelData
          small: true
          primary: SettingsBridge.musicRowHeight === modelData[1]
          text: modelData[0]
          onClicked: SettingsBridge.musicRowHeight = modelData[1]
        }
      }
    }
    Text {
      Layout.fillWidth: true
      wrapMode: Text.Wrap
      color: ThemeBridge.textDim
      font.pixelSize: 12
      text: "Covers in the rows grow with the row height."
    }

    RowLayout {
      Layout.fillWidth: true
      Text { text: "Cover in each row"; color: ThemeBridge.text; Layout.fillWidth: true }
      RSwitch { checked: root.coverShown; onToggled: (v) => { if (v !== root.coverShown) SongListModel.toggleColumn("cover") } }
    }
    RowLayout {
      Layout.fillWidth: true
      Text { text: "Striped rows"; color: ThemeBridge.text; Layout.fillWidth: true }
      RSwitch { checked: SettingsBridge.musicRowStripes; onToggled: (v) => SettingsBridge.musicRowStripes = v }
    }

    RowLayout {
      Layout.fillWidth: true
      RButton { text: "Fit columns"; tip: "Share the list width between the columns again"; onClicked: { SongListModel.clearColumnWidths(); root.fitColumnsRequested() } }
      RButton { text: "Reset"; onClicked: { SettingsBridge.musicRowHeight = 44; SettingsBridge.musicRowStripes = true } }
      Item { Layout.fillWidth: true }
      RButton { text: "Done"; primary: true; onClicked: root.close() }
    }
  }
}
