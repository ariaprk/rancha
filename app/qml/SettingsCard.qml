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
  border.color: ThemeBridge.border

  ColumnLayout {
    id: body
    x: 24
    y: 24
    width: card.width - 48
    spacing: 16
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
      linkColor: ThemeBridge.accentColor
      onLinkActivated: (link) => Qt.openUrlExternally(link)
      HoverHandler { cursorShape: parent.hoveredLink !== "" ? Qt.PointingHandCursor : Qt.ArrowCursor }
    }
  }
}
