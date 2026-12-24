import QtQuick
import QtQuick.Controls
import Rancha

// The app's ScrollView: the view itself plus the app's scrollbars with their geometry. Overriding
// ScrollBar.vertical on a plain ScrollView drops the style's geometry bindings, leaving the bar at its
// implicit size (a tiny dot in the corner), so the geometry lives here once for every page and dialog.
ScrollView {
  id: control

  // Keep a gutter on the right for the vertical pill so it never sits on top of the content (settings,
  // the video player's panel, dialogs). `availableWidth` and the content's "width: availableWidth" both
  // follow it automatically.
  rightPadding: 20

  ScrollBar.vertical: RScrollBar {
    parent: control
    x: control.mirrored ? 8 : control.width - width - 4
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

  // Smooth wheel/touchpad scrolling with Tauon-like momentum, respecting the OS wheel-scroll setting.
  SmoothWheel {
    flickable: control.contentItem
  }
}
