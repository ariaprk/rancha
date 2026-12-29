import QtQuick
import Rancha

// Minimize / maximize (restore) / close, drawn from plain rounded rectangles (no vector Shape: those were
// re-tessellated while animating, which made the old hover stutter and blurred the lines).
// Round 32 px buttons. On hover a soft disc grows in behind the glyph (close: red disc, white glyph, and the cross
// makes a quarter turn); pressing squeezes the button a little.
Row {
  id: root
  property bool captionStyle: false   // the Windows 7 title-bar group (AeroTitleBar): compact, flush in the corner
  spacing: root.captionStyle ? 0 : 4
  readonly property bool aero: ThemeBridge.buttonLook === "aero"
  readonly property var win: Window.window
  readonly property bool maximized: win !== null && win.visibility === Window.Maximized

  component WcButton: Item {
    id: btn
    property bool isClose: false
    default property alias glyphs: glyph.data
    readonly property bool darkLook: ThemeBridge.isDark
    readonly property bool hot: area.containsMouse
    // Windows 7 caption glyphs are dark navy on the glass; the close cross turns white on the red hover
    readonly property color glyphColor: root.captionStyle && root.aero
                                        ? (btn.isClose && btn.hot ? "white" : "#16365c")
                                        : (hot ? (isClose ? "white" : ThemeBridge.text) : ThemeBridge.textDim)
    signal clicked
    width: root.captionStyle ? (btn.isClose ? 46 : 30) : 36
    height: root.captionStyle ? 22 : 36
    scale: area.pressed ? (root.captionStyle ? 0.97 : 0.9) : 1.0
    Behavior on scale { NumberAnimation { duration: 90; easing.type: Easing.OutCubic } }

    Rectangle {  // the 36x36 rounded button behind the glyph
      anchors.centerIn: parent
      width: 36
      height: 36
      radius: ThemeBridge.radiusSmall
      antialiasing: true
      visible: !root.aero
      color: btn.isClose && btn.hot
             ? (area.pressed ? "#c93a3f" : "#e5484d")
             : btn.darkLook
               ? Qt.rgba(1, 1, 1, (btn.hot || area.pressed) ? 0.08 : 0.04)
               : Qt.rgba(ThemeBridge.text.r, ThemeBridge.text.g, ThemeBridge.text.b, (btn.hot || area.pressed) ? 0.12 : 0.06)
    }
    Rectangle {  // the aero look: a Windows 7 caption button, blue glass; the close button turns red when hot
      anchors.centerIn: parent
      width: root.captionStyle ? btn.width : 36
      height: root.captionStyle ? btn.height : 36
      radius: root.captionStyle ? 2 : 3
      antialiasing: true
      visible: root.aero
      border.width: 1
      border.color: btn.isClose && btn.hot ? "#7a2a1e" : (btn.hot || area.pressed ? "#4f86bf" : "#7f9db9")
      gradient: Gradient {
        GradientStop {
          position: 0.0
          color: btn.isClose && btn.hot
                 ? (area.pressed ? "#c4543a" : (root.captionStyle ? "#f0a080" : "#e98a6a"))
                 : (area.pressed ? "#b5d8f3" : (btn.hot ? "#e4f4ff" : (root.captionStyle ? "#eef5fb" : "#eef4fa")))
        }
        GradientStop {
          position: 1.0
          color: btn.isClose && btn.hot
                 ? (area.pressed ? "#a8331b" : (root.captionStyle ? "#c23a1e" : "#b43c20"))
                 : (area.pressed ? "#7fb2de" : (btn.hot ? "#9fd3f5" : (root.captionStyle ? "#c4d8ec" : "#c9d9e8")))
        }
      }
    }
    Rectangle {  // the aero look: a gloss over the top of the button (ThemeBridge.buttonLook)
      anchors.horizontalCenter: parent.horizontalCenter
      anchors.top: parent.top
      anchors.topMargin: 3
      width: 30
      height: 14
      radius: Math.min(7, ThemeBridge.radiusSmall)
      visible: root.aero && !root.captionStyle
      gradient: Gradient {
        GradientStop { position: 0.0; color: Qt.rgba(1, 1, 1, 0.4) }
        GradientStop { position: 1.0; color: "transparent" }
      }
    }
    Item {  // 14 x 14 area for the glyph
      id: glyph
      anchors.centerIn: parent
      width: 14
      height: 14
      scale: root.captionStyle ? 0.85 : 1.0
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
      visible: opacity > 0
      anchors.centerIn: parent
      width: 11; height: 11; radius: 3; antialiasing: true
      color: "transparent"
      border.width: 1.8
      border.color: maxBtn.glyphColor
      opacity: root.maximized ? 0 : 1
      scale: root.maximized ? 0.72 : 1
      Behavior on opacity { NumberAnimation { duration: ThemeBridge.fastMs } }
      Behavior on scale { NumberAnimation { duration: ThemeBridge.medMs; easing.type: Easing.OutCubic } }
      Behavior on border.color { ColorAnimation { duration: ThemeBridge.fastMs } }
    }
    Item {  // restore: a square in front, two edges of the one behind
      visible: opacity > 0
      anchors.fill: parent
      opacity: root.maximized ? 1 : 0
      scale: root.maximized ? 1 : 0.72
      Behavior on opacity { NumberAnimation { duration: ThemeBridge.fastMs } }
      Behavior on scale { NumberAnimation { duration: ThemeBridge.medMs; easing.type: Easing.OutCubic } }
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
