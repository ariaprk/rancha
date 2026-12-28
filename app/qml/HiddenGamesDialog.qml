import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Rancha

// "Hidden games": the launchable items the user hid from the library. Hiding keeps an item out of every page and
// out of store rescans; this list brings one back (or all of them at once).
Popup {
  id: root
  onAboutToShow: {
    SoundBridge.play("open")
    entries = LibraryModel.hiddenItems()
    problem = ""
  }
  onAboutToHide: SoundBridge.play("close")
  modal: true
  focus: true
  closePolicy: Popup.CloseOnEscape
  anchors.centerIn: Overlay.overlay
  width: 560
  height: Math.min(560, Overlay.overlay ? Overlay.overlay.height - 40 : 560)
  padding: 20

  property var entries: []
  property string problem: ""

  background: Rectangle { radius: ThemeBridge.radius; color: ThemeBridge.surface; border.color: ThemeBridge.border; SurfaceGloss {} }
  Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.45) }

  contentItem: ColumnLayout {
    spacing: 10
    RowLayout {
      spacing: 10
      Icon { name: "eye"; size: 20; color: ThemeBridge.text }
      Text {
        text: "Hidden games"
        color: ThemeBridge.text
        font.family: ThemeBridge.fontBold
        font.weight: Font.Bold
        font.pixelSize: 18
      }
      Item { Layout.fillWidth: true }
      Text {
        visible: root.entries.length > 0
        text: root.entries.length === 1 ? "1 item" : root.entries.length + " items"
        color: ThemeBridge.textDim
        font.pixelSize: 12
      }
    }
    Text {
      Layout.fillWidth: true
      text: "Hidden games stay out of the library and out of store rescans. Press Show to put one back."
      color: ThemeBridge.textDim
      font.pixelSize: 13
      wrapMode: Text.WordWrap
    }
    ListView {
      id: list
      Layout.fillWidth: true
      Layout.fillHeight: true
      visible: root.entries.length > 0
      clip: true
      spacing: 6
      boundsBehavior: Flickable.StopAtBounds
      model: root.entries
      ScrollBar.vertical: RScrollBar {}
      SmoothWheel { flickable: list }
      delegate: Rectangle {
        required property var modelData
        width: list.width - 10
        height: 60
        radius: ThemeBridge.radiusSmall
        color: rowHover.hovered ? ThemeBridge.surface2 : Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.04)
        border.width: 1
        border.color: ThemeBridge.border
        HoverHandler { id: rowHover }
        RowLayout {
          anchors.fill: parent
          anchors.leftMargin: 10
          anchors.rightMargin: 10
          spacing: 12
          Rectangle {
            width: 34
            height: 46
            radius: 6
            clip: true
            color: ThemeBridge.surface2
            Image {
              id: thumbImage
              anchors.fill: parent
              source: modelData.cover || ""
              fillMode: Image.PreserveAspectCrop
              asynchronous: true
              visible: status === Image.Ready
            }
            Icon {
              anchors.centerIn: parent
              visible: thumbImage.status !== Image.Ready
              name: "play"
              size: 15
              color: ThemeBridge.textDim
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
                text: modelData.name || modelData.target || "Hidden item"
                color: ThemeBridge.text
                font.family: ThemeBridge.fontBold
                font.weight: Font.DemiBold
                font.pixelSize: 14
                elide: Text.ElideRight
              }
              Rectangle {
                visible: (modelData.store || "") !== ""
                width: storeText.implicitWidth + 14
                height: 20
                radius: 10
                color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.1)
                Text {
                  id: storeText
                  anchors.centerIn: parent
                  text: modelData.store || ""
                  color: ThemeBridge.textDim
                  font.pixelSize: 11
                  font.weight: Font.DemiBold
                }
              }
            }
            Text {
              Layout.fillWidth: true
              text: modelData.target || ""
              color: ThemeBridge.textDim
              font.pixelSize: 11
              elide: Text.ElideMiddle
            }
          }
          RButton {
            small: true
            text: "Show"
            onClicked: root.show([modelData.key])
          }
        }
      }
    }
    Item {
      visible: root.entries.length === 0
      Layout.fillWidth: true
      Layout.fillHeight: true
      Text {
        anchors.centerIn: parent
        text: "No hidden games"
        color: ThemeBridge.textDim
        font.pixelSize: 14
      }
    }
    Text {
      visible: root.problem !== ""
      Layout.fillWidth: true
      text: root.problem
      color: "#ff6b6b"
      font.pixelSize: 13
      wrapMode: Text.WordWrap
    }
    RowLayout {
      Layout.fillWidth: true
      RButton {
        visible: root.entries.length > 1
        text: "Show all"
        onClicked: root.show(root.entries.map(e => e.key))
      }
      Item { Layout.fillWidth: true }
      RButton {
        text: "Close"
        primary: true
        onClicked: root.close()
      }
    }
  }

  function show(keys) {
    const failure = LibraryModel.unhideItems(keys)
    problem = failure
    entries = LibraryModel.hiddenItems()
  }
  Connections {
    target: LibraryModel
    function onHiddenChanged() {
      if (root.visible) root.entries = LibraryModel.hiddenItems()
    }
  }
}
