import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Rancha

// Offered after a theme pack is picked. Some controls take their look once, when Rancha starts, so the rest of the
// window keeps the old look until a restart. The user decides: Later keeps the window as it is for now.
// Restart now uses the same restart as the interface size (SettingsBridge.restartApp).
Popup {
  id: root
  modal: true
  focus: true
  closePolicy: Popup.CloseOnEscape
  anchors.centerIn: Overlay.overlay
  width: 420
  padding: 20

  // The pack the dialog was last offered for, so a dismissed offer is not repeated for the same pick.
  property string offeredFor: ''

  Connections {
    target: ThemeBridge
    function onChanged() {
      // Switching variants (dark/light or another variant of the same pack) applies at once; only a new base
      // pack needs a restart for its fonts, icons and other startup-applied pieces.
      if (!ThemeBridge.restartPending) {
        root.offeredFor = ''
        if (root.opened) root.close()
        return
      }
      if (ThemeBridge.activePack !== root.offeredFor) {
        root.offeredFor = ThemeBridge.activePack
        root.open()
      }
    }
  }

  background: Rectangle { radius: ThemeBridge.radius; color: ThemeBridge.surface; border.color: ThemeBridge.border; SurfaceGloss {} }
  Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.45) }

  contentItem: ColumnLayout {
    spacing: 10
    Text {
      text: 'Restart Rancha to apply the theme'
      color: ThemeBridge.text
      font.family: ThemeBridge.fontBold
      font.weight: Font.Bold
      font.pixelSize: 18
      wrapMode: Text.WordWrap
      Layout.fillWidth: true
    }
    Text {
      text: 'This theme pack brings its own fonts, icons and other pieces that are read when Rancha starts. Restarting applies the whole pack everywhere. Your library is not changed.'
      color: ThemeBridge.textDim
      font.pixelSize: 13
      wrapMode: Text.WordWrap
      Layout.fillWidth: true
    }
    RowLayout {
      Layout.fillWidth: true
      Item { Layout.fillWidth: true }
      RButton { text: 'Later'; onClicked: root.close() }
      RButton {
        text: 'Restart now'
        primary: true
        onClicked: { root.close(); SettingsBridge.restartApp() }
      }
    }
  }
}
