import QtQuick
import QtQuick.Controls

// The app's ScrollView: the view itself plus the app's scrollbars with their geometry. Overriding
// ScrollBar.vertical on a plain ScrollView drops the style's geometry bindings, leaving the bar at its
// implicit size (a tiny dot in the corner), so the geometry lives here once for every page and dialog.
ScrollView {
  id: control

  ScrollBar.vertical: RScrollBar {
    parent: control
    x: control.mirrored ? 0 : control.width - width
    y: control.topPadding
    height: control.availableHeight
    active: control.ScrollBar.horizontal.active
  }
  ScrollBar.horizontal: RScrollBar {
    parent: control
    x: control.leftPadding
    y: control.height - height
    width: control.availableWidth
    active: control.ScrollBar.vertical.active
  }
}
