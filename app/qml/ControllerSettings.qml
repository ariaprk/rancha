import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Rancha

// Settings > Controller (R10 controller settings, inspired by Irori's Controller Studio): Overview (device, button
// glyph style, confirm button, desktop navigation, vibration, deadzone), Remaps (presets and a per-button remap)
// and Test (live sticks, triggers, buttons and a vibration test). The options live in settings.json and are read by
// GamepadWatcher (reloadSettings); SDL2 is optional, without it the page says so and only the settings remain.
ColumnLayout {
  id: ctrl
  Layout.fillWidth: true
  spacing: 16

  property string section: "overview"  // overview | remap | test
  readonly property var sections: [
    { id: "overview", label: "Overview" },
    { id: "remap", label: "Remaps" },
    { id: "test", label: "Test" }
  ]
  readonly property string glyphs: GamepadWatcher.glyphStyle
  readonly property var mapping: SettingsBridge.gamepadMapping.split(",").map(x => Number(x))
  readonly property var live: GamepadWatcher.stickState
  property int captureRow: -1  // logical button waiting for the next physical button press (-1 = not listening)

  // Logical button labels (index = the standard layout the core uses) in the chosen glyph style.
  function actionKey(index) {
    return ["confirm","back","x","y","prev","next","pageUp","pageDown","select","start","","","up","down","left","right"][index] || ""
  }
  function glyph(style, index) {
    const xbox = ["A", "B", "X", "Y", "LB", "RB", "LT", "RT", "View", "Menu", "LS", "RS", "↑", "↓", "←", "→"]
    if (style === "playstation")
      return ["✕", "○", "□", "△", "L1", "R1", "L2", "R2", "Create", "Options", "L3", "R3", "↑", "↓", "←", "→"][index] || ""
    if (style === "nintendo")
      return ["B", "A", "Y", "X", "L", "R", "ZL", "ZR", "−", "+", "L3", "R3", "↑", "↓", "←", "→"][index] || ""
    return xbox[index] || ""
  }
  function actionName(index) {
    return ["Confirm", "Back", "Favorite (X)", "Details (Y)", "Previous page", "Next page",
            "Previous collection", "Next collection", "Select", "Menu", "Left stick click", "Right stick click",
            "Up", "Down", "Left", "Right"][index] || ""
  }
  function presetMapping(preset) {
    const map = [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15]
    if (preset === "bumperJumper") { map[0] = 4; map[4] = 0 }       // A (confirm) <-> LB
    else if (preset === "souls") { map[1] = 4; map[4] = 1 }          // B (back) <-> LB
    else if (preset === "nintendo") { map[0] = 1; map[1] = 0 }       // A / B swap
    return map
  }
  function pickPreset(preset) {
    SoundBridge.play("tap")
    if (preset === "custom") { SettingsBridge.gamepadPreset = "custom"; return }
    SettingsBridge.gamepadMapping = presetMapping(preset).join(",")
    SettingsBridge.gamepadPreset = preset
  }
  // A logical button now reads another physical button: if that button was used by another action, the two swap.
  function remap(logical, physical) {
    if (logical === physical || logical < 0 || logical > 15 || physical < 0 || physical > 15) return
    const map = mapping.slice()
    const other = map.indexOf(physical)
    map[logical] = physical
    if (other >= 0 && other !== logical) map[other] = mapping[logical]
    SettingsBridge.gamepadMapping = map.join(",")
    SettingsBridge.gamepadPreset = "custom"
  }
  function resetMapping() {
    SettingsBridge.gamepadMapping = presetMapping("default").join(",")
    SettingsBridge.gamepadPreset = "default"
  }
  // Click-to-capture: the clicked button listens for the next controller button and binds it (Esc cancels).
  function beginCapture(logical) {
    if (!GamepadWatcher.available) return
    if (captureRow >= 0) GamepadWatcher.cancelCapture()
    captureRow = logical
    GamepadWatcher.beginCapture()
  }
  function cancelCapture() {
    if (captureRow < 0) return
    captureRow = -1
    GamepadWatcher.cancelCapture()
  }
  function refreshTesting() {
    const on = ctrl.visible && ctrl.section === "test"
    if (GamepadWatcher.testing !== on) GamepadWatcher.testing = on
  }
  onVisibleChanged: {
    if (!visible) cancelCapture()
    else GamepadWatcher.reloadSettings()
    refreshTesting()
  }
  Component.onCompleted: { GamepadWatcher.reloadSettings(); GamepadWatcher.rescanDevices() }

  // The first new physical button press while a BindButton is listening becomes the binding.
  Connections {
    target: GamepadWatcher
    function onCaptured(physical) {
      const row = ctrl.captureRow
      ctrl.captureRow = -1
      if (row >= 0) ctrl.remap(row, physical)
    }
    function onCaptureChanged() {
      if (!GamepadWatcher.capturing && ctrl.captureRow >= 0) ctrl.captureRow = -1
    }
  }
  Shortcut {
    sequence: "Escape"
    enabled: ctrl.captureRow >= 0
    onActivated: ctrl.cancelCapture()
  }
  Connections {
    target: SettingsBridge
    function onChanged() {
      if (GamepadWatcher.navigation !== SettingsBridge.gamepadNavigation)
        GamepadWatcher.navigation = SettingsBridge.gamepadNavigation
      GamepadWatcher.reloadSettings()
    }
  }

  // ---- small local UI pieces (the SettingsPanel ones are private to that file)
  component Note: Text {
    Layout.fillWidth: true
    color: ThemeBridge.textDim
    font.pixelSize: 13
    lineHeight: 1.38
    wrapMode: Text.WordWrap
  }
  component Heading: Text {
    Layout.fillWidth: true
    text: ""
    color: ThemeBridge.text
    font.pixelSize: 14
    font.weight: Font.DemiBold
    wrapMode: Text.WordWrap
  }
  component Chooser: ColumnLayout {
    id: chooser
    property string name
    property string note: ""
    property var options: []
    property var value
    signal picked(var value)
    Layout.fillWidth: true
    spacing: 8
    Text {
      Layout.fillWidth: true
      text: chooser.name
      color: ThemeBridge.text
      font.pixelSize: 13
      font.weight: Font.DemiBold
    }
    Text {
      visible: chooser.note !== ""
      Layout.fillWidth: true
      text: chooser.note
      color: ThemeBridge.textDim
      font.pixelSize: 12
      wrapMode: Text.WordWrap
    }
    Flow {
      Layout.fillWidth: true
      spacing: 8
      Repeater {
        model: chooser.options
        delegate: Chip {
          required property var modelData
          label: modelData.l
          selected: chooser.value === modelData.v
          onClicked: { SoundBridge.play("tap"); chooser.picked(modelData.v) }
        }
      }
    }
  }
  component SlideRow: ColumnLayout {
    id: slideRow
    property string name
    property string note: ""
    property string shown: ""
    property real from: 0
    property real to: 100
    property real step: 1
    property real value: 0
    signal moved(real value)
    Layout.fillWidth: true
    spacing: 6
    RowLayout {
      Layout.fillWidth: true
      spacing: 12
      Text { Layout.fillWidth: true; text: slideRow.name; color: ThemeBridge.text; font.pixelSize: 13; font.weight: Font.DemiBold }
      Text { text: slideRow.shown; color: ThemeBridge.tint; font.pixelSize: 13; font.weight: Font.DemiBold }
    }
    Text {
      visible: slideRow.note !== ""
      Layout.fillWidth: true
      text: slideRow.note
      color: ThemeBridge.textDim
      font.pixelSize: 12
      wrapMode: Text.WordWrap
    }
    RSlider {
      Layout.fillWidth: true
      from: slideRow.from
      to: slideRow.to
      stepSize: slideRow.step
      value: slideRow.value
      onMoved: slideRow.moved(value)
    }
  }
  component GlyphBadge: Rectangle {
    property string label
    property bool active: false
    implicitWidth: Math.max(28, badgeText.implicitWidth + 14)
    implicitHeight: 24
    radius: height / 2
    color: active ? Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.28)
                  : Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.08)
    border.width: active ? 1 : 0
    border.color: ThemeBridge.tint
    Text {
      id: badgeText
      anchors.centerIn: parent
      text: parent.label
      color: parent.active ? ThemeBridge.text : ThemeBridge.textDim
      font.pixelSize: 11
      font.weight: Font.DemiBold
    }
  }

  // A button badge: shows what a logical button is bound to; click it and press the button on the controller to
  // bind it (like Irori's Overview). While listening it says "Press a button…" and Esc cancels.
  component BindButton: Rectangle {
    id: bindButton
    property int logical: 0
    property bool wide: false
    readonly property bool listening: ctrl.captureRow === bindButton.logical
    readonly property bool active: !listening && ctrl.live.held !== undefined &&
                                   (ctrl.live.held || []).indexOf(ctrl.actionKey(bindButton.logical)) >= 0
    Layout.preferredWidth: listening ? 132 : (wide ? 148 : 96)
    Layout.preferredHeight: 30
    radius: height / 2
    color: listening || active ? Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.28)
           : area.containsMouse ? Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.13)
           : Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.08)
    border.width: listening || active ? 1 : 0
    border.color: ThemeBridge.tint
    Behavior on color { ColorAnimation { duration: ThemeBridge.fastMs } }
    opacity: !GamepadWatcher.connected && !listening ? 0.6 : 1
    Text {
      anchors.centerIn: parent
      width: parent.width - 14
      horizontalAlignment: Text.AlignHCenter
      elide: Text.ElideRight
      text: bindButton.listening ? "Press a button…"
            : ctrl.glyph(ctrl.glyphs, ctrl.mapping[bindButton.logical]) +
              (bindButton.wide || ctrl.glyphs !== "xbox"
                 ? "  " + ctrl.glyph("xbox", ctrl.mapping[bindButton.logical]) : "")
      color: bindButton.listening || bindButton.active ? ThemeBridge.text : ThemeBridge.textDim
      font.pixelSize: 11
      font.weight: Font.DemiBold
    }
    MouseArea {
      id: area
      anchors.fill: parent
      hoverEnabled: true
      cursorShape: Qt.PointingHandCursor
      onClicked: {
        SoundBridge.play("tap")
        if (bindButton.listening) ctrl.cancelCapture()
        else ctrl.beginCapture(bindButton.logical)
      }
    }
  }

  // ---- the section tabs
  Rectangle {
    Layout.fillWidth: true
    implicitHeight: 42
    radius: ThemeBridge.radiusSmall + 3
    color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.05)
    border.color: ThemeBridge.border
    RowLayout {
      anchors.fill: parent
      anchors.margins: 4
      spacing: 4
      Repeater {
        model: ctrl.sections
        delegate: Rectangle {
          id: tab
          required property var modelData
          readonly property bool selected: ctrl.section === modelData.id
          Layout.fillWidth: true
          Layout.fillHeight: true
          radius: ThemeBridge.radiusSmall
          color: selected ? Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.22)
                 : area.containsMouse ? Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.07) : "transparent"
          border.width: selected ? 1 : 0
          border.color: Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.55)
          Behavior on color { ColorAnimation { duration: ThemeBridge.fastMs } }
          Accessible.role: Accessible.PageTab
          Accessible.name: modelData.label
          Text {
            anchors.centerIn: parent
            text: tab.modelData.label
            color: tab.selected ? ThemeBridge.text : ThemeBridge.textDim
            font.pixelSize: 13
            font.weight: tab.selected ? Font.DemiBold : Font.Normal
          }
          MouseArea {
            id: area
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: { SoundBridge.play("tap"); ctrl.cancelCapture(); ctrl.section = tab.modelData.id; ctrl.refreshTesting() }
          }
        }
      }
    }
  }

  // ---- status strip (every section): the connected controller and battery
  Rectangle {
    Layout.fillWidth: true
    implicitHeight: 46
    radius: ThemeBridge.radiusSmall
    color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.04)
    border.color: GamepadWatcher.connected ? Qt.rgba(ThemeBridge.tint.r, ThemeBridge.tint.g, ThemeBridge.tint.b, 0.45) : ThemeBridge.border
    RowLayout {
      anchors.fill: parent
      anchors.leftMargin: 14
      anchors.rightMargin: 8
      spacing: 10
      Rectangle {
        width: 8; height: 8; radius: 4
        color: GamepadWatcher.connected ? "#3ecf8e" : ThemeBridge.textDim
      }
      Text {
        Layout.fillWidth: true
        elide: Text.ElideRight
        text: !GamepadWatcher.available ? "This build of Rancha has no controller support (built without SDL2)."
              : GamepadWatcher.connected
                ? GamepadWatcher.deviceName + (GamepadWatcher.battery >= 0
                    ? "  •  " + (GamepadWatcher.battery >= 100 ? "Wired / charged" : "Battery " + GamepadWatcher.battery + "%") : "")
                : GamepadWatcher.controllers.length > 0
                  ? GamepadWatcher.controllers.length + " controller found"
                  : "No controller found. Connect one by cable or Bluetooth."
        color: GamepadWatcher.connected ? ThemeBridge.text : ThemeBridge.textDim
        font.pixelSize: 13
        font.weight: GamepadWatcher.connected ? Font.DemiBold : Font.Normal
      }
      RButton { small: true; icon: "refresh"; tip: "Look for controllers again"; onClicked: GamepadWatcher.rescanDevices() }
    }
  }

  // ===== Overview =====
  ColumnLayout {
    visible: ctrl.section === "overview"
    Layout.fillWidth: true
    spacing: 16

    SettingsCard {
      title: "Buttons and navigation"
      note: "How the controller looks and behaves in Rancha. Remaps for the game itself are on the Remaps tab."

      Chooser {
        name: "Buttons shown as"
        note: "The button icons used on screen (Big Picture, game screen and the test page). Automatic matches the connected controller."
        options: [{ v: "auto", l: "Automatic" }, { v: "xbox", l: "Xbox" }, { v: "playstation", l: "PlayStation" },
                  { v: "nintendo", l: "Nintendo" }, { v: "steam", l: "Steam" }]
        value: SettingsBridge.gamepadGlyphs
        onPicked: (value) => SettingsBridge.gamepadGlyphs = value
      }
      Chooser {
        name: "Confirm button"
        note: "The button that confirms in Big Picture and the game screen; the other one goes back. Automatic uses the right button on Nintendo controllers."
        options: [{ v: "auto", l: "Automatic" }, { v: "south", l: "Bottom button (A / ✕)" }, { v: "east", l: "Right button (B / ○)" }]
        value: SettingsBridge.gamepadConfirm
        onPicked: (value) => SettingsBridge.gamepadConfirm = value
      }
      ToggleRow {
        name: "Use the controller outside Big Picture"
        note: "Navigate the library and the game screen with the controller too, while Rancha is the active window and no game is running."
        checked: SettingsBridge.gamepadNavigation
        onToggled: (value) => SettingsBridge.gamepadNavigation = value
      }
      ToggleRow {
        name: "Open Big Picture when a controller connects"
        note: "Enter full-screen Big Picture as soon as a controller is plugged in or wakes up, when no game is running."
        checked: SettingsBridge.gamepadOpenBigPicture
        onToggled: (value) => SettingsBridge.gamepadOpenBigPicture = value
      }
      ToggleRow {
        name: "Vibration"
        note: "Rumble in the tester. Games control their own rumble separately."
        checked: SettingsBridge.gamepadVibration
        onToggled: (value) => SettingsBridge.gamepadVibration = value
      }
      SlideRow {
        name: "Vibration strength"
        shown: SettingsBridge.gamepadVibrationStrength + "%"
        from: 0; to: 100; step: 5
        value: SettingsBridge.gamepadVibrationStrength
        onMoved: (value) => SettingsBridge.gamepadVibrationStrength = Math.round(value)
      }
      SlideRow {
        name: "Stick deadzone"
        note: "How far a stick must lean before it counts as a direction. Higher ignores small drifts."
        shown: SettingsBridge.gamepadDeadzone + "%"
        from: 20; to: 90; step: 5
        value: SettingsBridge.gamepadDeadzone
        onMoved: (value) => SettingsBridge.gamepadDeadzone = Math.round(value)
      }
    }

    SettingsCard {
      title: "What the buttons do"
      note: "The same actions as in Big Picture. Click a button badge and press the button you want on the controller; Esc cancels."

      GridLayout {
        Layout.fillWidth: true
        columns: 2
        columnSpacing: 16
        rowSpacing: 6
        Repeater {
          model: 16
          delegate: RowLayout {
            required property int index
            Layout.fillWidth: true
            spacing: 10
            BindButton { logical: index }
            Text {
              Layout.fillWidth: true
              text: ctrl.actionName(index)
              color: ThemeBridge.text
              font.pixelSize: 13
              elide: Text.ElideRight
            }
          }
        }
      }
      Note { text: "Stick and D-pad move the focus; the left stick works like the D-pad. In the tester you can check every button." }
    }
  }

  // ===== Remaps =====
  ColumnLayout {
    visible: ctrl.section === "remap"
    Layout.fillWidth: true
    spacing: 16

    SettingsCard {
      title: "Presets"
      note: "A ready-made layout. Picking one changes the button mapping below; editing a single button turns it into Custom."
      Chooser {
        name: "Layout"
        options: [{ v: "default", l: "Default" }, { v: "bumperJumper", l: "Bumper Jumper (A ↔ LB)" },
                  { v: "souls", l: "Souls (B ↔ LB)" }, { v: "nintendo", l: "Nintendo (A / B swap)" },
                  { v: "custom", l: "Custom" }]
        value: SettingsBridge.gamepadPreset
        onPicked: (value) => ctrl.pickPreset(value)
      }
      RowLayout {
        Layout.fillWidth: true
        spacing: 8
        Item { Layout.fillWidth: true }
        RButton { small: true; icon: "refresh"; text: "Reset to default"; onClicked: ctrl.resetMapping() }
      }
    }

    SettingsCard {
      title: "Buttons"
      note: "What each action reads. Click a button, then press the button you want on the controller; the action that had it gets the old one, so nothing is lost. Esc cancels."

      GridLayout {
        Layout.fillWidth: true
        columns: 2
        columnSpacing: 16
        rowSpacing: 8
        Repeater {
          model: 16
          delegate: RowLayout {
            required property int index
            Layout.fillWidth: true
            spacing: 10
            Text {
              Layout.fillWidth: true
              text: ctrl.actionName(index)
              color: ThemeBridge.text
              font.pixelSize: 13
              elide: Text.ElideRight
            }
            BindButton { logical: index; wide: true }
          }
        }
      }
      Note { text: "The confirm button option (Overview) is applied on top of this mapping. Remaps work in Big Picture, the library and the game screen." }
    }
  }

  // ===== Test =====
  ColumnLayout {
    visible: ctrl.section === "test"
    Layout.fillWidth: true
    spacing: 16

    SettingsCard {
      title: "Live test"
      note: "Move the sticks and pull the triggers while this tab is open. The controller only reports while Rancha is the active window."

      RowLayout {
        Layout.fillWidth: true
        spacing: 14
        // left stick
        ColumnLayout {
          spacing: 6
          Text { text: ctrl.glyph(ctrl.glyphs, 10) + "  Left stick"; color: ThemeBridge.textDim; font.pixelSize: 12 }
          Item {
            Layout.preferredWidth: 150; Layout.preferredHeight: 150
            Rectangle { anchors.fill: parent; radius: width / 2; color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.05); border.color: ThemeBridge.border }
            Rectangle { anchors.centerIn: parent; width: parent.width * 0.62; height: width; radius: width / 2; color: "transparent"; border.color: ThemeBridge.border; opacity: 0.6 }
            Rectangle {
              width: 16; height: 16; radius: 8
              color: ThemeBridge.tint
              x: parent.width / 2 + (ctrl.live.leftX || 0) * (parent.width / 2 - 16) - 8
              y: parent.height / 2 + (ctrl.live.leftY || 0) * (parent.height / 2 - 16) - 8
            }
          }
          Text {
            text: (ctrl.live.connected ? ((ctrl.live.leftX || 0).toFixed(2) + ", " + (ctrl.live.leftY || 0).toFixed(2)) : "—")
            color: ThemeBridge.textDim; font.pixelSize: 11
          }
        }
        // right stick
        ColumnLayout {
          spacing: 6
          Text { text: ctrl.glyph(ctrl.glyphs, 11) + "  Right stick"; color: ThemeBridge.textDim; font.pixelSize: 12 }
          Item {
            Layout.preferredWidth: 150; Layout.preferredHeight: 150
            Rectangle { anchors.fill: parent; radius: width / 2; color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.05); border.color: ThemeBridge.border }
            Rectangle { anchors.centerIn: parent; width: parent.width * 0.62; height: width; radius: width / 2; color: "transparent"; border.color: ThemeBridge.border; opacity: 0.6 }
            Rectangle {
              width: 16; height: 16; radius: 8
              color: ThemeBridge.tint
              x: parent.width / 2 + (ctrl.live.rightX || 0) * (parent.width / 2 - 16) - 8
              y: parent.height / 2 + (ctrl.live.rightY || 0) * (parent.height / 2 - 16) - 8
            }
          }
          Text {
            text: (ctrl.live.connected ? ((ctrl.live.rightX || 0).toFixed(2) + ", " + (ctrl.live.rightY || 0).toFixed(2)) : "—")
            color: ThemeBridge.textDim; font.pixelSize: 11
          }
        }
        // triggers
        ColumnLayout {
          Layout.fillWidth: true
          spacing: 14
          ColumnLayout {
            spacing: 4
            Text { text: ctrl.glyph(ctrl.glyphs, 6) + "  Left trigger  " + Math.round((ctrl.live.lt || 0) * 100) + "%"; color: ThemeBridge.text; font.pixelSize: 12 }
            Rectangle { Layout.fillWidth: true; height: 8; radius: 4; color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.12)
              Rectangle { width: parent.width * Math.max(0, Math.min(1, ctrl.live.lt || 0)); height: parent.height; radius: parent.radius; color: ThemeBridge.tint } }
          }
          ColumnLayout {
            spacing: 4
            Text { text: ctrl.glyph(ctrl.glyphs, 7) + "  Right trigger  " + Math.round((ctrl.live.rt || 0) * 100) + "%"; color: ThemeBridge.text; font.pixelSize: 12 }
            Rectangle { Layout.fillWidth: true; height: 8; radius: 4; color: Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, 0.12)
              Rectangle { width: parent.width * Math.max(0, Math.min(1, ctrl.live.rt || 0)); height: parent.height; radius: parent.radius; color: ThemeBridge.tint } }
          }
          Note { text: "The bars show how far each trigger is squeezed (0–100%). A pad with analog triggers fills the bar gradually; on pads whose L2 / R2 are plain buttons it jumps from 0% to 100%." }
          Note { text: GamepadWatcher.connected ? "Active: " + ((ctrl.live.held || []).join(", ") || "nothing pressed") : "Connect a controller to test sticks, triggers, buttons and vibration." }
        }
      }
    }

    SettingsCard {
      title: "Buttons"
      note: "Every physical button lights up while it is held."
      Flow {
        Layout.fillWidth: true
        spacing: 8
        Repeater {
          model: 16
          delegate: GlyphBadge {
            required property int index
            label: ctrl.glyph("xbox", index) + (ctrl.glyphs !== "xbox" ? "  " + ctrl.glyph(ctrl.glyphs, index) : "")
            active: ctrl.live.buttons !== undefined && (ctrl.live.buttons || [])[index] === true
          }
        }
      }
    }

    SettingsCard {
      title: "Vibration"
      note: "Fires the left motor, the right motor or both at the chosen strength."
      RowLayout {
        Layout.fillWidth: true
        spacing: 8
        RButton { small: true; text: "Left motor"; onClicked: GamepadWatcher.rumble(SettingsBridge.gamepadVibrationStrength, 0, 500) }
        RButton { small: true; text: "Right motor"; onClicked: GamepadWatcher.rumble(0, SettingsBridge.gamepadVibrationStrength, 500) }
        RButton { small: true; text: "Both"; onClicked: GamepadWatcher.rumble(SettingsBridge.gamepadVibrationStrength, SettingsBridge.gamepadVibrationStrength, 500) }
        Item { Layout.fillWidth: true }
        RButton { small: true; icon: "close"; text: "Stop"; onClicked: GamepadWatcher.rumble(0, 0, 0) }
      }
      Note { text: SettingsBridge.gamepadVibration ? "" : "Vibration is turned off in the Overview tab." }
    }
  }
}
