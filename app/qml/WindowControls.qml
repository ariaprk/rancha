import QtQuick
import Rancha

// Minimize / maximize (restore) / close, drawn from plain rounded rectangles (no vector Shape: those were
// re-tessellated while animating, which made the old hover stutter and blurred the lines).
// Round 32 px buttons. On hover a soft disc grows in behind the glyph (close: red disc, white glyph, and the cross
// makes a quarter turn); pressing squeezes the button a little.
Row {
  id: root
  spacing: 4
  readonly property var win: Window.window
  readonly property bool maximized: win !== null && win.visibility === Window.Maximized

  component WcButton: Item {
    id: btn
    property bool isClose: false
    default property alias glyphs: glyph.data
    readonly property bool hot: area.containsMouse
    readonly property color glyphColor: hot ? (isClose ? "white" : ThemeBridge.text) : ThemeBridge.textDim
    signal clicked
    width: 34
    height: 32
    scale: area.pressed ? 0.9 : 1.0
    Behavior on scale { NumberAnimation { duration: 90; easing.type: Easing.OutCubic } }

    Rectangle {  // the disc behind the glyph
      anchors.centerIn: parent
      width: 32
      height: 32
      radius: 16
      antialiasing: true
      color: btn.isClose ? (area.pressed ? "#c93a3f" : "#e5484d")
                         : Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, area.pressed ? 0.20 : 0.12)
      opacity: btn.hot ? 1 : 0
      scale: btn.hot ? 1 : 0.7
      Behavior on opacity { NumberAnimation { duration: ThemeBridge.fastMs } }
      Behavior on scale { NumberAnimation { duration: ThemeBridge.medMs; easing.type: Easing.OutBack; easing.overshoot: 1.2 } }
    }
    Item {  // 14 x 14 area for the glyph
      id: glyph
      anchors.centerIn: parent
      width: 14
      height: 14
      rotation: btn.isClose && btn.hot ? 90 : 0
      Behavior on rotation { NumberAnimation { duration: 260; easing.type: Easing.OutCubic } }
    }
    MouseArea {
      id: area
      anchors.fill: parent
      hoverEnabled: true
      cursorShape: Qt.PointingHandCursor
      onClicked: btn.clicked()
    }
  }

  WcButton {  // minimize
    id: minBtn
    onClicked: {
      if (!root.win) return
      if (TrayBridge.available && SettingsBridge.minimizeToTray) TrayBridge.hideToTray()
      else root.win.showMinimized()
    }
    Rectangle {
      anchors.centerIn: parent
      width: 11; height: 2; radius: 1; antialiasing: true
      color: minBtn.glyphColor
      Behavior on color { ColorAnimation { duration: ThemeBridge.fastMs } }
    }
  }
  WcButton {  // maximize / restore
    id: maxBtn
    onClicked: if (root.win) {
      if (root.win.toggleMaximized) root.win.toggleMaximized()
      else if (root.maximized) root.win.showNormal()
      else root.win.showMaximized()
    }
    Rectangle {  // maximize: one rounded square
      visible: !root.maximized
      anchors.centerIn: parent
      width: 11; height: 11; radius: 3; antialiasing: true
      color: "transparent"
      border.width: 1.8
      border.color: maxBtn.glyphColor
      Behavior on border.color { ColorAnimation { duration: ThemeBridge.fastMs } }
    }
    Item {  // restore: a square in front, two edges of the one behind
      visible: root.maximized
      anchors.fill: parent
      Rectangle {
        x: 1; y: 4; width: 9; height: 9; radius: 2.5; antialiasing: true
        color: "transparent"
        border.width: 1.8
        border.color: maxBtn.glyphColor
        Behavior on border.color { ColorAnimation { duration: ThemeBridge.fastMs } }
      }
      Rectangle {
        x: 4; y: 0.5; width: 9.5; height: 1.8; radius: 0.9; antialiasing: true
        color: maxBtn.glyphColor
        Behavior on color { ColorAnimation { duration: ThemeBridge.fastMs } }
      }
      Rectangle {
        x: 11.7; y: 0.5; width: 1.8; height: 8.5; radius: 0.9; antialiasing: true
        color: maxBtn.glyphColor
        Behavior on color { ColorAnimation { duration: ThemeBridge.fastMs } }
      }
    }
  }
  WcButton {  // close
    id: closeBtn
    isClose: true
    onClicked: if (root.win) root.win.close()
    Rectangle {
      anchors.centerIn: parent
      width: 14; height: 2; radius: 1; antialiasing: true
      rotation: 45
      color: closeBtn.glyphColor
      Behavior on color { ColorAnimation { duration: ThemeBridge.fastMs } }
    }
    Rectangle {
      anchors.centerIn: parent
      width: 14; height: 2; radius: 1; antialiasing: true
      rotation: -45
      color: closeBtn.glyphColor
      Behavior on color { ColorAnimation { duration: ThemeBridge.fastMs } }
    }
  }
}
