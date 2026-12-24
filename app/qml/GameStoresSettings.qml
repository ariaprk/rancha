import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Rancha

// Settings > Game stores: connect one or more Steam and Epic Games accounts, choose where Epic games are
// installed, refresh the recognized games. The recognized games always live in the Games section: installed ones
// normal, owned-only ones faded. A game owned by several accounts appears once (like Irori's game owners).
ColumnLayout {
  id: root
  Layout.fillWidth: true
  spacing: 16

  SettingsCard {
    title: "Connected stores"
    note: "All games owned by every connected account appear in Games automatically. A game owned by more than one account is shown once; it can be installed with any account that owns it. Epic games are downloaded directly by Rancha, without the Epic Games Launcher."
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

  // ---- Epic install folder and current install
  SettingsCard {
    title: "Epic install folder"
    note: "Where Rancha downloads and installs Epic games directly. Each game gets its own folder inside it. After installing, open the game's Edit window to choose a separate Proton version for it (Settings > Linux gaming lists the versions found on this PC)."
    RowLayout {
      Layout.fillWidth: true
      spacing: 10
      RTextField {
        id: installFolderField
        Layout.fillWidth: true
        text: GameStoresBridge.installFolder
        placeholderText: "Install folder"
        onEditingFinished: GameStoresBridge.installFolder = text
      }
      RButton {
        icon: "folder"
        text: "Browse…"
        onClicked: installFolderDialog.open()
      }
    }
    ColumnLayout {
      visible: GameStoresBridge.installBusy
      Layout.fillWidth: true
      spacing: 6
      RowLayout {
        Layout.fillWidth: true
        spacing: 10
        Text {
          Layout.fillWidth: true
          text: "Installing “" + GameStoresBridge.installName + "” — " + (GameStoresBridge.installStage !== "" ? GameStoresBridge.installStage : "…")
          color: ThemeBridge.text
          font.pixelSize: 13
          elide: Text.ElideRight
        }
        Text {
          text: GameStoresBridge.installProgress + "%"
          color: ThemeBridge.textDim
          font.pixelSize: 12
        }
        RButton {
          small: true
          text: "Cancel"
          onClicked: GameStoresBridge.cancelInstall()
        }
      }
      Rectangle {
        Layout.fillWidth: true
        height: 6
        radius: 3
        color: ThemeBridge.border
        Rectangle {
          height: parent.height
          radius: parent.radius
          width: parent.width * Math.max(0, Math.min(100, GameStoresBridge.installProgress)) / 100
          color: ThemeBridge.tint
        }
      }
    }
    Text {
      visible: !GameStoresBridge.installBusy && GameStoresBridge.installError !== ""
      Layout.fillWidth: true
      text: GameStoresBridge.installError
      color: "#ff6b6b"
      font.pixelSize: 12
      wrapMode: Text.WordWrap
    }
  }

  // ---- Steam
  SettingsCard {
    title: "Steam"
    note: "Steam games are started through steam:// links, so Steam itself chooses and runs Proton for them. You can connect several Steam accounts (a Web API key and 64-bit Steam ID for each); their libraries are merged into Games, and a game owned by more than one account is shown once."
    Repeater {
      model: GameStoresBridge.steamAccounts
      delegate: ColumnLayout {
        required property var modelData
        Layout.fillWidth: true
        spacing: 4
        RowLayout {
          Layout.fillWidth: true
          spacing: 12
          Icon { name: "check"; size: 20; lineWidth: 2.4; color: "#2fd37a" }
          ColumnLayout {
            Layout.fillWidth: true
            spacing: 2
            Text { text: "Connected · Steam ID " + modelData.steamId; color: ThemeBridge.text; font.weight: Font.DemiBold; font.pixelSize: 14 }
            Text { text: modelData.games + (modelData.games === 1 ? " game" : " games"); color: ThemeBridge.textDim; font.pixelSize: 12 }
          }
          RButton {
            danger: true
            icon: "trash"
            text: "Remove"
            onClicked: GameStoresBridge.removeSteamAccount(modelData.id)
          }
        }
        Text {
          visible: modelData.error !== ""
          Layout.fillWidth: true
          text: modelData.error
          color: "#ff6b6b"
          font.pixelSize: 12
          wrapMode: Text.WordWrap
        }
      }
    }
    RowLayout {
      Layout.fillWidth: true
      spacing: 10
      RButton {
        icon: "store"
        text: "Open Steam API key page"
        onClicked: GameStoresBridge.openSteamKeyPage()
      }
      Text {
        Layout.fillWidth: true
        text: "Sign in to the Steam account in your browser, create a free Web API key, and paste it here with the account's 64-bit Steam ID. Each account needs its own key and ID."
        color: ThemeBridge.textDim
        font.pixelSize: 12
        wrapMode: Text.WordWrap
      }
    }
    RowLayout {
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
        text: GameStoresBridge.steamLinked ? "Add Steam account" : "Connect Steam"
        enabled: !GameStoresBridge.busy
        onClicked: GameStoresBridge.connectSteam(steamKeyField.text, steamIdField.text)
      }
    }
    Text {
      visible: GameStoresBridge.steamError !== ""
      Layout.fillWidth: true
      text: GameStoresBridge.steamError
      color: "#ff6b6b"
      font.pixelSize: 12
      wrapMode: Text.WordWrap
    }
  }

  // ---- Epic Games
  SettingsCard {
    title: "Epic Games"
    note: "Open Epic's sign-in page, sign in, then copy the authorization code (the 32-character code, the whole JSON block, or the redirected address) and paste it below. You can connect several Epic accounts; their libraries are merged into Games. Installing an owned game downloads it directly with Rancha — no Epic Games Launcher, Legendary or Heroic needed."
    Repeater {
      model: GameStoresBridge.epicAccounts
      delegate: ColumnLayout {
        required property var modelData
        Layout.fillWidth: true
        spacing: 4
        RowLayout {
          Layout.fillWidth: true
          spacing: 12
          Icon { name: "check"; size: 20; lineWidth: 2.4; color: "#2fd37a" }
          ColumnLayout {
            Layout.fillWidth: true
            spacing: 2
            Text {
              text: modelData.displayName !== "" ? "Connected as " + modelData.displayName : "Connected"
              color: ThemeBridge.text
              font.weight: Font.DemiBold
              font.pixelSize: 14
            }
            Text { text: modelData.games + (modelData.games === 1 ? " game" : " games"); color: ThemeBridge.textDim; font.pixelSize: 12 }
          }
          RButton {
            danger: true
            icon: "trash"
            text: "Remove"
            onClicked: GameStoresBridge.removeEpicAccount(modelData.id)
          }
        }
        Text {
          visible: modelData.error !== ""
          Layout.fillWidth: true
          text: modelData.error
          color: "#ff6b6b"
          font.pixelSize: 12
          wrapMode: Text.WordWrap
        }
      }
    }
    RowLayout {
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
      Layout.fillWidth: true
      spacing: 10
      RTextField {
        id: epicCodeField
        Layout.fillWidth: true
        placeholderText: "Paste the authorization code or the copied JSON / address"
      }
      RButton {
        primary: true
        text: GameStoresBridge.epicLinked ? "Add Epic account" : "Connect Epic"
        enabled: !GameStoresBridge.busy
        onClicked: GameStoresBridge.connectEpic(epicCodeField.text)
      }
    }
    Text {
      visible: GameStoresBridge.epicError !== ""
      Layout.fillWidth: true
      text: GameStoresBridge.epicError
      color: "#ff6b6b"
      font.pixelSize: 12
      wrapMode: Text.WordWrap
    }
  }

  FolderDialog {
    id: installFolderDialog
    title: "Epic install folder"
    onAccepted: GameStoresBridge.installFolder = LibraryModel.localPath(selectedFolder)
  }
}
