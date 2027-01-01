import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Rancha

// A drop-down list in the app's colors. Works with a list of strings, or a list of objects with textRole / valueRole
// (the way every list in the app is made). With showEmulatorLogos on, each entry that has a "preset" role (the
// emulator lists) shows its EmulatorLogo (bundled logo, program icon or initials) next to its name.
ComboBox {
  id: root
  property bool showEmulatorLogos: false
  function entryAt(index) {
    if (!root.model || index < 0) return null
    if (typeof root.model.get === "function") return root.model.get(index)
    return root.model[index] !== undefined ? root.model[index] : null
  }
  readonly property var currentEntry: root.entryAt(root.currentIndex)
  readonly property bool currentHasLogo: root.showEmulatorLogos && root.currentEntry !== null
      && typeof root.currentEntry === "object" && root.currentEntry.preset !== undefined
  implicitHeight: 34
  leftPadding: 10
  rightPadding: 32
  font.pixelSize: 13
  opacity: enabled ? 1 : 0.5
  // "pop" when the list opens, "tap" when a row is picked (as the Electron app's menus).
  onActivated: SoundBridge.play("tap")
  Connections {
    target: root.popup
    function onAboutToShow() { SoundBridge.play("pop") }
  }

  delegate: ItemDelegate {
    id: option
    required property var model
    required property var modelData
    required property int index
    width: ListView.view ? ListView.view.width : root.width
    implicitHeight: 32
    hoverEnabled: true
    highlighted: root.highlightedIndex === index
    contentItem: RowLayout {
      spacing: 6
      EmulatorLogo {
        visible: root.showEmulatorLogos && option.modelData !== null && option.modelData !== undefined
                 && typeof option.modelData === "object" && option.modelData.preset !== undefined
        Layout.preferredWidth: 20
        Layout.preferredHeight: 20
        preset: visible ? (option.modelData.preset || "") : ""
        name: visible ? (option.modelData.name || "") : ""
        exe: visible ? (option.modelData.exe || "") : ""
        size: 20
      }
      Text {
        Layout.fillWidth: true
        text: {
          const entry = option.modelData
          if (root.textRole === "") return String(entry)
          if (entry !== null && entry !== undefined && typeof entry === "object") return String(entry[root.textRole])
          return String(option.model[root.textRole])
        }
        color: ThemeBridge.text
        font.pixelSize: 13
        font.weight: root.currentIndex === option.index ? Font.DemiBold : Font.Normal
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
      }
    }
    background: Rectangle {
      radius: Math.max(0, ThemeBridge.radiusSmall - 2)
      color: option.highlighted ? Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.25)
             : option.hovered ? Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.08) : "transparent"
    }
  }

  indicator: Icon {
    x: root.width - width - 11
    y: (root.height - height) / 2
    name: "chevDown"
    size: 14
    color: ThemeBridge.textDim
    rotation: root.popup.visible ? 180 : 0
    Behavior on rotation { NumberAnimation { duration: ThemeBridge.fastMs } }
  }

  contentItem: RowLayout {
    spacing: 6
    EmulatorLogo {
      visible: root.currentHasLogo
      Layout.preferredWidth: 20
      Layout.preferredHeight: 20
      preset: root.currentHasLogo ? (root.currentEntry.preset || "") : ""
      name: root.currentHasLogo ? (root.currentEntry.name || "") : ""
      exe: root.currentHasLogo ? (root.currentEntry.exe || "") : ""
      size: 20
    }
    Text {
      Layout.fillWidth: true
      text: root.displayText
      color: ThemeBridge.text
      font: root.font
      verticalAlignment: Text.AlignVCenter
      elide: Text.ElideRight
    }
  }

  background: Rectangle {
    radius: ThemeBridge.radiusSmall
    color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, root.hovered ? 0.10 : 0.06)
    border.width: root.activeFocus || root.popup.visible ? 1.5 : 1
    border.color: root.activeFocus || root.popup.visible ? ThemeBridge.tint : ThemeBridge.border
    Rectangle {  // the aero look: a gloss over the top half (ThemeBridge.buttonLook / surfaceLook)
      anchors.left: parent.left
      anchors.right: parent.right
      anchors.top: parent.top
      anchors.margins: 1
      height: parent.height * 0.5
      radius: ThemeBridge.radiusSmall
      visible: ThemeBridge.buttonLook === "aero"
      gradient: Gradient {
        GradientStop { position: 0.0; color: Qt.rgba(1, 1, 1, 0.35) }
        GradientStop { position: 1.0; color: "transparent" }
      }
    }
  }

  popup: Popup {
    y: root.height + 4
    width: root.width
    height: Math.min(contentItem.implicitHeight + topPadding + bottomPadding, 340)
    padding: 4
    contentItem: ListView {
      id: popupList
      clip: true
      implicitHeight: contentHeight
      model: root.popup.visible ? root.delegateModel : null
      currentIndex: root.highlightedIndex
      boundsBehavior: Flickable.StopAtBounds
      ScrollIndicator.vertical: ScrollIndicator {}
      SmoothWheel { flickable: popupList }
    }
    background: Rectangle {
      radius: ThemeBridge.radiusSmall
      color: ThemeBridge.surface
      border.color: ThemeBridge.border
    }
  }
}
