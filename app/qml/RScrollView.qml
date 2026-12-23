import QtQuick
import QtQuick.Controls

// The app's ScrollView: the view itself plus the app's scrollbars with their geometry. Overriding
// ScrollBar.vertical on a plain ScrollView drops the style's geometry bindings, leaving the bar at its
// implicit size (a tiny dot in the corner), so the geometry lives here once for every page and dialog.
ScrollView {
  id: control

  ScrollBar.vertical: RScrollBar {
    parent: control
    x: control.mirrored ? 8 : control.width - width - 8
    y: control.topPadding
    height: control.availableHeight
    active: control.ScrollBar.horizontal.active
  }
  ScrollBar.horizontal: RScrollBar {
    parent: control
    x: control.leftPadding
    y: control.height - height - 8
    width: control.availableWidth
    active: control.ScrollBar.vertical.active
  }

  // The wheel scrolls faster than Qt's default (about 43 px per notch): 120 px per notch, smooth for touchpads.
  WheelHandler {
    acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
    onWheel: (event) => {
      const flick = control.contentItem
      if (!flick) return
      const dy = event.pixelDelta.y !== 0 ? event.pixelDelta.y * 2 : event.angleDelta.y
      const maxY = Math.max(0, flick.contentHeight - flick.height)
      flick.contentY = Math.max(0, Math.min(maxY, flick.contentY - dy))
      event.accepted = true
    }
  }
}
