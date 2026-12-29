import QtQuick
import QtQuick.Controls
import Rancha

// The app's scrollbar in place of Qt's plain default: a slim rounded pill in the theme colors, inset from
// the view's edge with a clear gap from the window border (so the window's resize strips along the edges
// never sit under it). It appears while scrolling or while the pointer is on it.
// The aero look is the Windows 7 scrollbar: a light channel, a small arrow button at each end and a blue glass
// thumb with a grip in the middle. It is shown whenever the content scrolls. The look comes from the skin engine.
ScrollBar {
  id: control
  readonly property var skin: { ThemeBridge.buttonLook; return ThemeBridge.rendererStyle("button", "") }
  readonly property bool aero: skin.look === "aero"
  readonly property int arrowSize: 14
  // One arrow press moves about 2% of the scroll range (a few lines), as Windows 7 does. Without a step, the
  // arrows jumped straight to the start or the end of the list.
  stepSize: 0.02
  implicitWidth: aero ? 14 : Math.max(implicitBackgroundWidth + leftInset + rightInset,
                          implicitContentWidth + leftPadding + rightPadding)
  implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset,
                           implicitContentHeight + topPadding + bottomPadding)
  padding: aero ? 0 : 4
  topPadding: aero ? arrowSize : 4
  bottomPadding: aero ? arrowSize : 4
  minimumSize: orientation === Qt.Horizontal ? height / width : width / height

  // The library views scroll with SmoothWheel, which sets contentY directly and have interactive: false,
  // so the attached flickable never reports moving and ScrollBar.active stayed false. Watching `position`
  // instead shows the pill for a moment after every wheel step or scrollbar drag.
  property bool scrolling: false
  Timer {
    id: scrollIdle
    interval: 900
    onTriggered: control.scrolling = false
  }
  onPositionChanged: {
    if (control.size < 1.0) {
      control.scrolling = true
      scrollIdle.restart()
    }
  }

  Gradient {
    id: aeroThumb
    GradientStop { position: 0.0; color: "#d4eefc" }
    GradientStop { position: 0.5; color: "#9ad4f7" }
    GradientStop { position: 1.0; color: "#6ab5ea" }
  }
  Gradient {
    id: aeroThumbHot
    GradientStop { position: 0.0; color: "#eef9ff" }
    GradientStop { position: 0.5; color: "#b5e2fb" }
    GradientStop { position: 1.0; color: "#7cc4f0" }
  }

  contentItem: Rectangle {
    implicitWidth: control.aero ? 14 : 6
    implicitHeight: control.aero ? 14 : 6
    radius: control.aero ? 0 : width / 2
    border.width: control.aero ? 1 : 0
    border.color: "#4f7aa2"
    color: control.aero ? "#9fd3f5" : (control.pressed || control.hovered ? ThemeBridge.tint : ThemeBridge.text)
    gradient: control.aero ? (control.pressed || control.hovered ? aeroThumbHot : aeroThumb) : null
    opacity: {
      if (control.size >= 1.0) return 0.0
      if (control.aero) return 1.0
      if (control.pressed || control.hovered) return 0.75
      if (control.active || control.scrolling || control.policy === ScrollBar.AlwaysOn) return 0.45
      return 0.0
    }
    Behavior on opacity { NumberAnimation { duration: ThemeBridge.fastMs } }
    Behavior on color { ColorAnimation { duration: ThemeBridge.fastMs } }
    Column {  // the grip: three short lines in the middle of the thumb
      anchors.centerIn: parent
      visible: control.aero
      spacing: 2
      Rectangle { width: 8; height: 1; color: "#4f7aa2" }
      Rectangle { width: 8; height: 1; color: "#4f7aa2" }
      Rectangle { width: 8; height: 1; color: "#4f7aa2" }
    }
  }

  background: Item {
    visible: control.aero
    opacity: control.size < 1.0 ? 1.0 : 0.0
    Rectangle {  // the light channel
      anchors.fill: parent
      color: "#f2f7fc"
      border.width: 1
      border.color: "#c5d3e1"
    }
    Rectangle {  // the top arrow button
      x: 0
      y: 0
      width: parent.width
      height: control.arrowSize
      border.width: 1
      border.color: "#9aabbd"
      gradient: Gradient {
        GradientStop { position: 0.0; color: "#ffffff" }
        GradientStop { position: 1.0; color: "#dfe7f0" }
      }
      Canvas {
        anchors.centerIn: parent
        width: 7
        height: 4
        Component.onCompleted: requestPaint()
        onPaint: {
          const c = getContext("2d")
          c.reset()
          c.fillStyle = "#3b4f66"
          c.beginPath()
          c.moveTo(0, 4)
          c.lineTo(3.5, 0)
          c.lineTo(7, 4)
          c.closePath()
          c.fill()
        }
      }
      MouseArea {
        anchors.fill: parent
        enabled: control.size < 1.0
        onPressed: { control.decrease(); upRepeat.start() }
        onReleased: upRepeat.stop()
        onCanceled: upRepeat.stop()
      }
      Timer { id: upRepeat; interval: 90; repeat: true; onTriggered: control.decrease() }
    }
    Rectangle {  // the bottom arrow button
      x: 0
      y: parent.height - control.arrowSize
      width: parent.width
      height: control.arrowSize
      border.width: 1
      border.color: "#9aabbd"
      gradient: Gradient {
        GradientStop { position: 0.0; color: "#ffffff" }
        GradientStop { position: 1.0; color: "#dfe7f0" }
      }
      Canvas {
        anchors.centerIn: parent
        width: 7
        height: 4
        Component.onCompleted: requestPaint()
        onPaint: {
          const c = getContext("2d")
          c.reset()
          c.fillStyle = "#3b4f66"
          c.beginPath()
          c.moveTo(0, 0)
          c.lineTo(3.5, 4)
          c.lineTo(7, 0)
          c.closePath()
          c.fill()
        }
      }
      MouseArea {
        anchors.fill: parent
        enabled: control.size < 1.0
        onPressed: { control.increase(); downRepeat.start() }
        onReleased: downRepeat.stop()
        onCanceled: downRepeat.stop()
      }
      Timer { id: downRepeat; interval: 90; repeat: true; onTriggered: control.increase() }
    }
  }
}
