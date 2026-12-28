import QtQuick
import QtQuick.Layouts
import Rancha

// A group of settings on a soft card: an optional title and note, then whatever is put inside (laid out in a column).
Rectangle {
  id: card
  property string title: ""
  property string note: ""
  default property alias content: body.data
  Layout.fillWidth: true
  implicitHeight: body.implicitHeight + 48
  radius: ThemeBridge.radius
  color: ThemeBridge.cardColor
  Behavior on color { ColorAnimation { duration: ThemeBridge.medMs } }
  border.color: ThemeBridge.cardLook === "aero" ? Qt.rgba(1, 1, 1, 0.5) : ThemeBridge.border

  Rectangle {  // the aero look: a gloss over the top half, drawn under the text
    anchors.left: parent.left
    anchors.right: parent.right
    anchors.top: parent.top
    height: parent.height * 0.5
    radius: card.radius
    visible: ThemeBridge.cardLook === "aero"
    gradient: Gradient {
      GradientStop { position: 0.0; color: Qt.rgba(1, 1, 1, 0.22) }
      GradientStop { position: 1.0; color: "transparent" }
    }
  }

  ColumnLayout {
    id: body
    x: 24
    y: 24
    width: card.width - 48
    spacing: 18
    Text {
      visible: card.title !== ""
      Layout.fillWidth: true
      text: card.title
      color: ThemeBridge.text
      font.family: ThemeBridge.fontBold
      font.weight: Font.Bold
      font.pixelSize: 16
      elide: Text.ElideRight
    }
    Text {
      visible: card.note !== ""
      Layout.fillWidth: true
      text: card.note
      color: ThemeBridge.textDim
      font.pixelSize: 13
      lineHeight: 1.38
      wrapMode: Text.WordWrap
      linkColor: ThemeBridge.tint
      onLinkActivated: (link) => Qt.openUrlExternally(link)
      HoverHandler { cursorShape: parent.hoveredLink !== "" ? Qt.PointingHandCursor : Qt.ArrowCursor }
    }
  }
}
