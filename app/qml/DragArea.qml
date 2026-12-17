import QtQuick
import Rancha

// An empty part of the title bar: drag it to move the window, double-click to maximize / restore (like the Electron
// -webkit-app-region: drag). Put it BEHIND the buttons (z: -1) so the buttons keep their own clicks.
//
// On Windows the system itself treats an empty part of the bar as its caption (WindowDrag.cpp, like Electron's drag
// region), so the move is native and smooth and this MouseArea is only a back-up there. Elsewhere:
// the window is moved by the system (startSystemMove): that is the smoothest way, the system does it with its own
// loop, and it is the only way on Wayland. If on Windows the system does not move the window (nothing moved 150 ms
// after the drag started although the mouse did), the window is moved by hand from the mouse position instead, and
// stays that way until the program is closed.
Item {
  id: root
  objectName: "ranchaDragArea"   // on Windows the system finds the bars by this name (WindowDrag.cpp)
  z: -1

  property bool manualMove: false   // true on Windows once the system move was seen not to work
  property bool byHand: false       // this drag is being moved by hand
  property real pressX: 0           // mouse position on the screen when the drag started
  property real pressY: 0
  property real startX: 0           // window position at that moment
  property real startY: 0
  property bool moving: false

  Timer {
    id: check
    interval: 150
    onTriggered: {
      const w = Window.window
      if (!w || !root.moving || root.byHand || Qt.platform.os !== "windows") return
      const c = CoreInfo.cursorPos()
      const mouseMoved = Math.abs(c.x - root.pressX) + Math.abs(c.y - root.pressY) > 16
      const windowMoved = Math.abs(w.x - root.startX) + Math.abs(w.y - root.startY) > 2
      if (mouseMoved && !windowMoved) {   // the system move did nothing: move it ourselves
        root.manualMove = true
        root.byHand = true
        root.pressX = c.x
        root.pressY = c.y
        root.startX = w.x
        root.startY = w.y
      }
    }
  }

  MouseArea {
    objectName: "ranchaDragMouse"
    anchors.fill: parent
    acceptedButtons: Qt.LeftButton

    onPressed: {
      const w = Window.window
      if (!w) return
      const g = CoreInfo.cursorPos()
      root.pressX = g.x
      root.pressY = g.y
      root.startX = w.x
      root.startY = w.y
      root.moving = false
      root.byHand = false
    }
    onPositionChanged: {
      const w = Window.window
      if (!w || !pressed || w.visibility !== Window.Windowed) return
      const g = CoreInfo.cursorPos()
      const dx = g.x - root.pressX
      const dy = g.y - root.pressY
      if (!root.moving) {
        if (Math.abs(dx) + Math.abs(dy) < 5) return   // a click or double-click with a shaky hand is not a move
        root.moving = true
        if (root.manualMove) {
          root.byHand = true
          root.pressX = g.x
          root.pressY = g.y
          root.startX = w.x
          root.startY = w.y
        } else {
          w.startSystemMove()
          check.restart()
        }
        return
      }
      if (root.byHand) CoreInfo.moveWindow(w, root.startX + dx, root.startY + dy)
    }
    onDoubleClicked: {
      const w = Window.window
      if (!w) return
      if (w.toggleMaximized) w.toggleMaximized()
      else if (w.visibility === Window.Maximized) w.showNormal()
      else w.showMaximized()
    }
  }
}
