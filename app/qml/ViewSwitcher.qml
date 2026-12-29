import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Rancha

// The layout control: a labelled button ("Covers", "Compact" or "List") with a clear popup that shows
// what each layout looks like and a labelled card-size slider. In the old three-icon capsule nobody could
// tell at a glance what the buttons did or where card size was changed.
Item {
  id: root
  property string viewMode: "covers"
  property real cardWidth: 170
  property bool compact: false   // dark top bar: a 36x36 icon button that opens the same popup
  signal picked(string mode)
  signal cardWidthSelected(real value)

  readonly property var modes: [
    { m: "covers", icon: "viewCovers", label: "Covers", note: "Tall posters" },
    { m: "compact", icon: "viewCompact", label: "Compact", note: "Small squares" },
    { m: "list", icon: "viewList", label: "List", note: "One line each" }
  ]
  readonly property var currentMode: modes.find(x => x.m === viewMode) || modes[0]

  implicitWidth: compact ? 36 : layoutButton.width
  implicitHeight: compact ? 36 : 34

  Rectangle {
    id: layoutButton
    width: root.compact ? 36 : layoutRow.implicitWidth + 24
    height: root.compact ? 36 : 34
    radius: root.compact ? 8 : 10
    color: root.compact
           ? (panel.opened
              ? Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.20)
              : ThemeBridge.isDark
                ? (layoutMouse.containsMouse ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(1, 1, 1, 0.04))
                : Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, layoutMouse.containsMouse ? 0.12 : 0.06))
           : panel.opened
             ? Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.20)
             : layoutMouse.containsMouse
               ? Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.12)
               : Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.06)
    border.width: root.compact ? 0 : 1
    border.color: panel.opened ? Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.65) : ThemeBridge.border
    Behavior on color { ColorAnimation { duration: ThemeBridge.fastMs } }

    Row {
      id: layoutRow
      anchors.centerIn: parent
      spacing: root.compact ? 0 : 7
      Icon {
        anchors.verticalCenter: parent.verticalCenter
        name: root.currentMode.icon
        size: root.compact ? 22 : 17
        lineWidth: 2
        color: panel.opened ? ThemeBridge.tint : root.compact ? ThemeBridge.textDim : ThemeBridge.text
      }
      Text {
        visible: !root.compact
        anchors.verticalCenter: parent.verticalCenter
        text: root.currentMode.label
        color: ThemeBridge.text
        font.family: ThemeBridge.fontMedium
        font.weight: Font.Medium
        font.pixelSize: 13
      }
      Icon {
        visible: !root.compact
        anchors.verticalCenter: parent.verticalCenter
        name: "chevDown"
        size: 13
        color: ThemeBridge.textDim
        rotation: panel.opened ? 180 : 0
        Behavior on rotation { NumberAnimation { duration: ThemeBridge.fastMs } }
      }
    }

    MouseArea {
      id: layoutMouse
      anchors.fill: parent
      hoverEnabled: true
      cursorShape: Qt.PointingHandCursor
      onClicked: panel.opened ? panel.close() : panel.open()
    }
    RToolTip {
      shown: layoutMouse.containsMouse && !panel.opened
      text: "Change the layout and the size of the cards"
      delay: 600
    }
  }

  Popup {
    id: panel
    parent: root
    width: 388
    padding: 16
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    x: {
      if (!parent) return 0
      const win = root.Window.window
      const p = root.mapToItem(null, 0, 0)
      const maxX = win ? win.width - width - 10 : p.x
      return Math.round(Math.min(maxX, Math.max(10, p.x + root.width - width)) - p.x)
    }
    y: root.height + 8
    onAboutToShow: SoundBridge.play("open")
    onAboutToHide: SoundBridge.play("close")
    enter: Transition {
      NumberAnimation { property: "opacity"; from: 0; to: 1; duration: ThemeBridge.fastMs }
    }
    exit: Transition {
      NumberAnimation { property: "opacity"; from: 1; to: 0; duration: ThemeBridge.fastMs }
    }
    background: Rectangle {
      radius: 16
      color: ThemeBridge.surface
      SurfaceGloss {}
      border.width: 1
      border.color: ThemeBridge.border
    }

    contentItem: ColumnLayout {
      width: 356
      spacing: 12

      RowLayout {
        Layout.fillWidth: true
        spacing: 8
        Text {
          text: "Layout"
          color: ThemeBridge.text
          font.family: ThemeBridge.fontBold
          font.weight: Font.Bold
          font.pixelSize: 16
        }
        Item { Layout.fillWidth: true }
        Text {
          text: "Saved for this tab"
          color: ThemeBridge.textDim
          font.pixelSize: 11
        }
      }
      Text {
        text: "Choose how items look and how large their covers are."
        color: ThemeBridge.textDim
        font.pixelSize: 12
        wrapMode: Text.Wrap
        Layout.fillWidth: true
      }

      RowLayout {
        Layout.fillWidth: true
        spacing: 8
        Repeater {
          model: root.modes
          delegate: Rectangle {
            id: option
            required property var modelData
            readonly property bool selected: root.viewMode === modelData.m
            Layout.fillWidth: true
            Layout.preferredWidth: 108
            Layout.preferredHeight: 116
            radius: ThemeBridge.radius
            color: selected
                   ? Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.17)
                   : optionMouse.containsMouse
                     ? Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.10)
                     : Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.04)
            border.width: selected ? 2 : 1
            border.color: selected ? ThemeBridge.tint : optionMouse.containsMouse ? Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.24) : ThemeBridge.border
            Behavior on color { ColorAnimation { duration: ThemeBridge.fastMs } }

            Item {
              x: 10
              y: 10
              width: parent.width - 20
              height: 42

              // Covers preview: two tall posters
              Row {
                visible: option.modelData.m === "covers"
                anchors.centerIn: parent
                spacing: 5
                Rectangle { width: 17; height: 29; radius: 3; color: option.selected ? ThemeBridge.tintFrom : Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.30) }
                Rectangle { width: 17; height: 29; radius: 3; color: option.selected ? ThemeBridge.tintTo : Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.16) }
              }
              // Compact preview: three small squares
              Row {
                visible: option.modelData.m === "compact"
                anchors.centerIn: parent
                spacing: 4
                Repeater {
                  model: 3
                  Rectangle {
                    required property int index
                    width: 15
                    height: 15
                    radius: 3
                    color: option.selected
                           ? (index === 1 ? ThemeBridge.tintTo : ThemeBridge.tintFrom)
                           : Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, index === 1 ? 0.28 : 0.16)
                  }
                }
              }
              // List preview: three rows with a small dot and a line
              Column {
                visible: option.modelData.m === "list"
                anchors.centerIn: parent
                spacing: 6
                Repeater {
                  model: 3
                  Row {
                    required property int index
                    spacing: 5
                    Rectangle {
                      anchors.verticalCenter: parent.verticalCenter
                      width: 8
                      height: 8
                      radius: 2
                      color: option.selected ? ThemeBridge.tintFrom : Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.25)
                    }
                    Rectangle {
                      width: 32
                      height: 6
                      radius: 3
                      color: option.selected ? ThemeBridge.tintTo : Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.16)
                    }
                  }
                }
              }
            }

            Text {
              anchors.top: parent.top
              anchors.topMargin: 57
              width: parent.width
              horizontalAlignment: Text.AlignHCenter
              text: option.modelData.label
              color: ThemeBridge.text
              font.family: ThemeBridge.fontBold
              font.weight: Font.DemiBold
              font.pixelSize: 13
            }
            Text {
              anchors.top: parent.top
              anchors.topMargin: 76
              width: parent.width
              horizontalAlignment: Text.AlignHCenter
              text: option.modelData.note
              color: ThemeBridge.textDim
              font.pixelSize: 11
            }
            Icon {
              visible: option.selected
              anchors.right: parent.right
              anchors.top: parent.top
              anchors.margins: 7
              name: "check"
              size: 12
              lineWidth: 2.4
              color: ThemeBridge.tint
            }

            MouseArea {
              id: optionMouse
              anchors.fill: parent
              hoverEnabled: true
              cursorShape: Qt.PointingHandCursor
              onClicked: root.picked(option.modelData.m)
            }
          }
        }
      }

      Rectangle {
        Layout.fillWidth: true
        Layout.preferredHeight: 1
        color: ThemeBridge.border
      }

      RowLayout {
        Layout.fillWidth: true
        spacing: 10
        ColumnLayout {
          Layout.fillWidth: true
          spacing: 1
          Text {
            text: "Card size"
            color: ThemeBridge.text
            font.family: ThemeBridge.fontBold
            font.weight: Font.DemiBold
            font.pixelSize: 13
          }
          Text {
            text: root.viewMode === "list"
                  ? "Card size is used by Covers and Compact."
                  : "Drag to make posters and tiles larger or smaller."
            color: ThemeBridge.textDim
            font.pixelSize: 11
            wrapMode: Text.Wrap
            Layout.fillWidth: true
          }
        }
        Text {
          text: Math.round(root.cardWidth) + " px"
          color: root.viewMode === "list" ? ThemeBridge.textDim : ThemeBridge.tint
          font.family: ThemeBridge.fontBold
          font.weight: Font.Bold
          font.pixelSize: 13
          Layout.alignment: Qt.AlignVCenter
        }
      }

      RowLayout {
        Layout.fillWidth: true
        spacing: 8
        Text {
          text: "Small"
          color: ThemeBridge.textDim
          font.pixelSize: 11
        }
        RSlider {
          id: sizeSlider
          Layout.fillWidth: true
          from: SettingsBridge.cardSizeMin
          to: SettingsBridge.cardSizeMax
          stepSize: 5
          snapMode: Slider.SnapAlways
          value: root.cardWidth
          enabled: root.viewMode !== "list"
          opacity: enabled ? 1 : 0.45
          onMoved: root.cardWidthSelected(value)
        }
        Text {
          text: "Large"
          color: ThemeBridge.textDim
          font.pixelSize: 11
        }
      }
    }
  }
}
