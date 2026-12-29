import QtQuick

// The Windows 7 Aero window frame, drawn inside the frameless window: a thin dark outer line with rounded corners,
// a bright inner highlight, and a narrow glass band along the sides and the bottom. It takes no space and lets every
// mouse event through (it has no MouseArea). Hidden while the window is maximized or full screen, as on Windows 7.
Item {
  id: root
  readonly property bool windowed: Window.window !== null
      && Window.window.visibility !== Window.Maximized && Window.window.visibility !== Window.FullScreen
  visible: windowed
  z: 1990   // over the content and the title bar, under ResizeEdges (2000)

  Rectangle {  // outer frame line with rounded corners
    anchors.fill: parent
    radius: 6
    color: "transparent"
    border.width: 1
    border.color: "#3d5f83"
  }
  Rectangle {  // inner light highlight
    anchors.fill: parent
    anchors.margins: 1
    radius: 5
    color: "transparent"
    border.width: 1
    border.color: Qt.rgba(1, 1, 1, 0.6)
  }
  // the glass bands: a soft white sheen along the left, right and bottom edges
  Rectangle {
    x: 1; y: 7; width: 5; height: parent.height - 14
    gradient: Gradient {
      orientation: Gradient.Horizontal
      GradientStop { position: 0.0; color: Qt.rgba(1, 1, 1, 0.35) }
      GradientStop { position: 1.0; color: Qt.rgba(1, 1, 1, 0.0) }
    }
  }
  Rectangle {
    anchors.right: parent.right; anchors.rightMargin: 1; y: 7; width: 5; height: parent.height - 14
    gradient: Gradient {
      orientation: Gradient.Horizontal
      GradientStop { position: 0.0; color: Qt.rgba(1, 1, 1, 0.0) }
      GradientStop { position: 1.0; color: Qt.rgba(1, 1, 1, 0.35) }
    }
  }
  Rectangle {
    anchors.bottom: parent.bottom; anchors.bottomMargin: 1; x: 7; width: parent.width - 14; height: 4
    gradient: Gradient {
      orientation: Gradient.Vertical
      GradientStop { position: 0.0; color: Qt.rgba(1, 1, 1, 0.0) }
      GradientStop { position: 1.0; color: Qt.rgba(1, 1, 1, 0.35) }
    }
  }
}
