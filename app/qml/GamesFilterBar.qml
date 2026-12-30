import QtQuick
import Rancha

// Single-select filter above the Games page: All games / Installed / Emulated.
// It is independent from the tag filter and the store filter, and only one choice is active at a time.
Item {
  id: root
  implicitHeight: 50
  visible: false

  readonly property var filters: [
    { value: "all", label: "All games", icon: "viewCovers" },
    { value: "installed", label: "Installed", icon: "check" },
    { value: "emulated", label: "Emulated", icon: "gamepad" }
  ]

  Rectangle {
    id: segmentTrack
    anchors.left: parent.left
    anchors.leftMargin: 15 + 15
    anchors.verticalCenter: parent.verticalCenter
    height: 34
    width: segmentRow.implicitWidth + 8
    radius: 12
    color: ThemeBridge.isDark ? Qt.rgba(1, 1, 1, 0.055) : Qt.rgba(0, 0, 0, 0.045)
    border.width: 1
    border.color: ThemeBridge.border

    Row {
      id: segmentRow
      anchors.centerIn: parent
      spacing: 2

      Repeater {
        model: root.filters
        delegate: Item {
          id: segment
          required property var modelData
          readonly property bool active: LibraryModel.gameFilter === modelData.value
          width: Math.max(92, label.implicitWidth + icon.implicitWidth + 34)
          height: 28

          Rectangle {
            anchors.fill: parent
            radius: 9
            color: segment.active
                   ? Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.20)
                   : (hover.containsMouse ? Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.07)
                                          : "transparent")
            border.width: segment.active ? 1 : 0
            border.color: Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.35)
            Behavior on color { ColorAnimation { duration: ThemeBridge.fastMs } }
          }

          Row {
            anchors.centerIn: parent
            spacing: 6
            Icon {
              id: icon
              anchors.verticalCenter: parent.verticalCenter
              name: segment.modelData.icon
              size: 14
              color: segment.active ? ThemeBridge.tint : ThemeBridge.textDim
            }
            Text {
              id: label
              anchors.verticalCenter: parent.verticalCenter
              text: segment.modelData.label
              color: segment.active ? ThemeBridge.text : ThemeBridge.textDim
              font.pixelSize: 13
              font.family: segment.active ? ThemeBridge.fontBold : ThemeBridge.fontMedium
              font.weight: segment.active ? Font.DemiBold : Font.Normal
            }
          }

          // The accent underline of the active segment.
          Rectangle {
            visible: segment.active
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 1
            width: Math.min(parent.width - 22, label.implicitWidth + 10)
            height: 2
            radius: 1
            color: ThemeBridge.tint
          }

          MouseArea {
            id: hover
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: {
              SoundBridge.play("tap")
              LibraryModel.gameFilter = segment.modelData.value
            }
          }
        }
      }
    }
  }
}
