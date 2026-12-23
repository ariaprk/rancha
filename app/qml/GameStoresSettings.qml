import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Rancha

// Settings > Game stores: connect Steam and Epic Games, refresh the recognized games.
// The recognized games always live in the Games section: installed ones normal, owned-only ones faded, and an
// owned game can be installed from its game screen (or its right-click menu).
ColumnLayout {
  id: root
  Layout.fillWidth: true
  spacing: 16

  SettingsCard {
    title: "Connected stores"
    note: "All games owned by the connected accounts appear in Games automatically. Installed games show normally; games that are only in the account are faded until you install them from the app. Every launch checks the stores once when the internet is available."
    RowLayout {
      Layout.fillWidth: true
      spacing: 14
      ColumnLayout {
        Layout.fillWidth: true
        spacing: 3
        Text {
          text: GameStoresBridge.gameCount + (GameStoresBridge.gameCount === 1 ? " game recognized" : " games recognized")
          color: ThemeBridge.text
          font.family: ThemeBridge.fontBold
          font.weight: Font.DemiBold
          font.pixelSize: 15
        }
        Text {
          text: GameStoresBridge.installedCount + " installed on this computer" +
                (GameStoresBridge.lastRefresh !== "" ? "  ·  last refreshed " + GameStoresBridge.lastRefresh : "")
          color: ThemeBridge.textDim
          font.pixelSize: 12
        }
        Text {
          visible: GameStoresBridge.status !== ""
          text: GameStoresBridge.status
          color: ThemeBridge.textDim
          font.pixelSize: 12
          wrapMode: Text.WordWrap
          Layout.fillWidth: true
        }
      }
      RButton {
        text: GameStoresBridge.busy ? "Refreshing…" : "Refresh now"
        icon: "refresh"
        enabled: !GameStoresBridge.busy
        onClicked: GameStoresBridge.refreshNow()
      }
    }
  }

  // ---- Steam
  SettingsCard {
    title: "Steam"
    note: "Steam games are started through steam:// links, so Steam itself chooses and runs Proton for them. Games you own but have not installed are shown faded; press Install on the game screen or right-click the game to ask Steam to install it."
    RowLayout {
      visible: !GameStoresBridge.steamLinked
      Layout.fillWidth: true
      spacing: 10
      RButton {
        icon: "store"
        text: "Open Steam API key page"
        onClicked: GameStoresBridge.openSteamKeyPage()
      }
      Text {
        Layout.fillWidth: true
        text: "Sign in to Steam in your browser, create a free Web API key, and paste it here with your 64-bit Steam ID. Your Steam ID is filled in automatically when Steam is installed on this PC."
        color: ThemeBridge.textDim
        font.pixelSize: 12
        wrapMode: Text.WordWrap
      }
    }
    RowLayout {
      visible: !GameStoresBridge.steamLinked
      Layout.fillWidth: true
      spacing: 10
      RTextField {
        id: steamKeyField
        Layout.fillWidth: true
        placeholderText: "Steam Web API key"
        echoMode: TextInput.Password
      }
      RTextField {
        id: steamIdField
        Layout.preferredWidth: 230
        placeholderText: "Steam ID (7656119…)"
        text: GameStoresBridge.suggestedSteamId
      }
      RButton {
        primary: true
        text: "Connect Steam"
        enabled: !GameStoresBridge.busy
        onClicked: GameStoresBridge.connectSteam(steamKeyField.text, steamIdField.text)
      }
    }
    Text {
      visible: !GameStoresBridge.steamLinked && GameStoresBridge.steamError !== ""
      Layout.fillWidth: true
      text: GameStoresBridge.steamError
      color: "#ff6b6b"
      font.pixelSize: 12
      wrapMode: Text.WordWrap
    }
    RowLayout {
      visible: GameStoresBridge.steamLinked
      Layout.fillWidth: true
      spacing: 12
      Icon { name: "check"; size: 20; lineWidth: 2.4; color: "#2fd37a" }
      ColumnLayout {
        Layout.fillWidth: true
        spacing: 2
        Text { text: "Connected"; color: ThemeBridge.text; font.weight: Font.DemiBold; font.pixelSize: 14 }
        Text { text: "Steam ID " + GameStoresBridge.steamId; color: ThemeBridge.textDim; font.pixelSize: 12 }
      }
      RButton {
        danger: true
        icon: "trash"
        text: "Disconnect"
        onClicked: GameStoresBridge.disconnectSteam()
      }
    }
    Connections {
      target: GameStoresBridge
      function onSteamLinkedChanged() {
        if (GameStoresBridge.steamLinked) steamKeyField.text = ""
      }
    }
  }

  // ---- Epic Games
  SettingsCard {
    title: "Epic Games"
    note: "Open Epic's sign-in page, sign in, then copy the authorization code (the 32-character code, the whole JSON block, or the redirected address) and paste it below. Installed Epic games are found through Legendary / Heroic; a game you own but have not installed can be installed with Legendary when it is installed on this PC."
    RowLayout {
      visible: !GameStoresBridge.epicLinked
      Layout.fillWidth: true
      spacing: 10
      RButton {
        icon: "store"
        text: "Open Epic sign-in page"
        onClicked: GameStoresBridge.openEpicLoginPage()
      }
      Text {
        Layout.fillWidth: true
        text: "The page ends on a JSON answer or a new address. Copy it with Ctrl+A and Ctrl+C, then paste it into the box below."
        color: ThemeBridge.textDim
        font.pixelSize: 12
        wrapMode: Text.WordWrap
      }
    }
    RowLayout {
      visible: !GameStoresBridge.epicLinked
      Layout.fillWidth: true
      spacing: 10
      RTextField {
        id: epicCodeField
        Layout.fillWidth: true
        placeholderText: "Paste the authorization code or the copied JSON / address"
      }
      RButton {
        primary: true
        text: "Connect Epic"
        enabled: !GameStoresBridge.busy
        onClicked: GameStoresBridge.connectEpic(epicCodeField.text)
      }
    }
    Text {
      visible: !GameStoresBridge.epicLinked && GameStoresBridge.epicError !== ""
      Layout.fillWidth: true
      text: GameStoresBridge.epicError
      color: "#ff6b6b"
      font.pixelSize: 12
      wrapMode: Text.WordWrap
    }
    RowLayout {
      visible: GameStoresBridge.epicLinked
      Layout.fillWidth: true
      spacing: 12
      Icon { name: "check"; size: 20; lineWidth: 2.4; color: "#2fd37a" }
      ColumnLayout {
        Layout.fillWidth: true
        spacing: 2
        Text {
          text: GameStoresBridge.epicAccountName !== "" ? "Connected as " + GameStoresBridge.epicAccountName : "Connected"
          color: ThemeBridge.text
          font.weight: Font.DemiBold
          font.pixelSize: 14
        }
        Text {
          visible: GameStoresBridge.epicError !== ""
          text: GameStoresBridge.epicError
          color: "#ff6b6b"
          font.pixelSize: 12
          wrapMode: Text.WordWrap
          Layout.fillWidth: true
        }
      }
      RButton {
        danger: true
        icon: "trash"
        text: "Disconnect"
        onClicked: GameStoresBridge.disconnectEpic()
      }
    }
    Connections {
      target: GameStoresBridge
      function onEpicLinkedChanged() {
        if (GameStoresBridge.epicLinked) epicCodeField.text = ""
      }
    }
  }
}
