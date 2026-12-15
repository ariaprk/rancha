pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Rancha

// "Add Steam games" (R10c): the games the Steam client installed on this PC, with tick boxes. Only what is ticked is
// added; each game is started through Steam (steam://rungameid/<id>). The state lives in LibraryModel.steamImport
// (C++), this file only draws it.
Popup {
  onAboutToShow: SoundBridge.play("open")
  onAboutToHide: SoundBridge.play("close")
  id: root
  readonly property var si: LibraryModel.steamImport
  modal: true
  focus: true
  closePolicy: si.busy ? Popup.NoAutoClose : Popup.CloseOnEscape
  // Opened and closed from the C++ state (a "visible" binding would be broken by Esc).
  Connections {
    target: root.si
    function onChanged() {
      if (root.si.active && !root.visible) root.open()
      else if (!root.si.active && root.visible) root.close()
    }
  }
  onClosed: if (si.active) si.cancel()
  anchors.centerIn: Overlay.overlay
  width: Math.min(640, Overlay.overlay ? Overlay.overlay.width - 40 : 640)
  height: Math.min(720, Overlay.overlay ? Overlay.overlay.height - 40 : 720)
  padding: 20

  background: Rectangle {
    radius: ThemeBridge.radius
    color: ThemeBridge.surface
    border.color: ThemeBridge.border
  }
  Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.45) }

  component DimText: Text { color: ThemeBridge.textDim; font.pixelSize: 12; wrapMode: Text.WordWrap; Layout.fillWidth: true }
  component LinkButton: Text {
    signal clicked
    color: linkArea.containsMouse ? ThemeBridge.text : ThemeBridge.accentColor
    font.pixelSize: 12
    MouseArea { id: linkArea; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: parent.clicked() }
  }

  contentItem: ColumnLayout {
    spacing: 8

    RowLayout {
      Layout.fillWidth: true
      Text {
        Layout.fillWidth: true
        text: "Add Steam games"
        color: ThemeBridge.text
        font.family: ThemeBridge.fontBold
        font.weight: Font.Bold
        font.pixelSize: 18
      }
      LinkButton { visible: !root.si.scanning && !root.si.busy; text: "Look again"; onClicked: root.si.rescan() }
    }
    DimText { text: "Games installed by Steam on this computer. Steam starts them, so Steam must be installed and signed in." }
    Text {
      visible: root.si.error !== ""
      text: root.si.error
      color: "#ff6b6b"
      font.pixelSize: 13
      wrapMode: Text.WordWrap
      Layout.fillWidth: true
    }
    DimText { visible: root.si.emptyText !== "" && (root.si.scanning || root.si.total === 0); text: root.si.emptyText; font.pixelSize: 13 }

    ColumnLayout {
      visible: !root.si.scanning && root.si.total > 0
      Layout.fillWidth: true
      Layout.fillHeight: true
      spacing: 6

      RowLayout {
        Layout.fillWidth: true
        spacing: 12
        DimText {
          text: "Selected " + root.si.selectedCount + " of " + root.si.newCount + " new games ("
                + root.si.total + " found)." + (root.si.search !== "" ? " Showing " + root.si.shownCount + "." : "")
        }
        LinkButton { text: root.si.search !== "" ? "Select shown" : "Select all"; onClicked: root.si.selectShown(true) }
        LinkButton { text: root.si.search !== "" ? "Unselect shown" : "Select none"; onClicked: root.si.selectShown(false) }
      }
      TextField {
        Layout.fillWidth: true
        placeholderText: "Search these games…"
        placeholderTextColor: ThemeBridge.textDim
        color: ThemeBridge.text
        font.pixelSize: 13
        text: root.si.search
        onTextEdited: root.si.search = text
        // clear the search first; a second Esc closes the dialog
        Keys.onEscapePressed: (event) => {
          if (text !== "") { root.si.search = ""; event.accepted = true }
          else event.accepted = false
        }
      }
      DimText { visible: root.si.search !== "" && root.si.shownCount === 0; text: root.si.emptyText; font.pixelSize: 13 }

      ListView {
        id: rows
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.minimumHeight: 120
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: root.si
        spacing: 2
        ScrollBar.vertical: ScrollBar {}
        delegate: Rectangle {
          id: row
          required property int index
          required property string name
          required property string detail
          required property bool checked
          required property bool duplicate
          required property string cover
          required property string tip
          width: rows.width - 10
          height: 56
          radius: ThemeBridge.radiusSmall
          color: rowArea.containsMouse && !duplicate ? Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.06) : "transparent"
          opacity: duplicate ? 0.55 : 1

          MouseArea {
            id: rowArea
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: row.duplicate ? Qt.ArrowCursor : Qt.PointingHandCursor
            onClicked: root.si.toggleRow(row.index)
          }
          ToolTip.visible: rowArea.containsMouse && tip !== ""
          ToolTip.delay: 700
          ToolTip.text: tip

          RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 8
            anchors.rightMargin: 8
            spacing: 10
            CheckBox {
              padding: 0
              enabled: !row.duplicate
              checked: row.checked
              nextCheckState: function() { return checkState }  // the model decides; it is redrawn from "checked"
              onClicked: root.si.toggleRow(row.index)
            }
            Rectangle {  // the cover Steam keeps (2:3), or a plain tile
              implicitWidth: 32
              implicitHeight: 48
              radius: 3
              color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.08)
              clip: true
              Image {
                anchors.fill: parent
                visible: row.cover !== ""
                source: row.cover
                sourceSize.width: 64
                sourceSize.height: 96
                fillMode: Image.PreserveAspectCrop
                asynchronous: true
              }
            }
            Text {
              Layout.fillWidth: true
              text: row.name
              color: ThemeBridge.text
              font.pixelSize: 13
              elide: Text.ElideRight
            }
            Text {
              text: row.detail
              color: row.duplicate ? "#ffb454" : ThemeBridge.textDim
              font.pixelSize: 12
            }
          }
        }
      }
    }

    Item { visible: root.si.scanning || root.si.total === 0; Layout.fillHeight: true }

    RowLayout {
      Layout.fillWidth: true
      Item { Layout.fillWidth: true }
      Button { text: "Cancel"; enabled: !root.si.busy; onClicked: root.si.cancel() }
      Button {
        text: root.si.addLabel
        enabled: root.si.canAdd
        highlighted: true
        onClicked: root.si.add()
      }
    }
  }
}
