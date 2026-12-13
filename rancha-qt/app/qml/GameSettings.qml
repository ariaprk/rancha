pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Rancha

// Settings > Games (R10e, every platform): how new games and apps are started. A game takes a copy of these when
// its start options are changed in its edit window; until then it follows this page. Saved through GamingBridge,
// which has the core check everything before gaming.json is written.
ColumnLayout {
  id: page
  Layout.fillWidth: true
  spacing: 16

  property string error: ""

  Text {
    visible: page.error !== ""
    Layout.fillWidth: true
    text: page.error
    color: "#ff6b6b"
    font.pixelSize: 13
    wrapMode: Text.WordWrap
  }

  SettingsCard {
    title: "Starting games"
    note: "What new games and apps start with. A game gets its own copy when you change these in its edit window."

    GameStartEditor {
      options: GamingBridge.startDefaults
      onEdited: (next) => page.error = GamingBridge.setStartDefaults(next)
    }
  }
}
