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
  implicitHeight: body.implicitHeight + 40
  radius: ThemeBridge.radius
  color: Qt.rgba(ThemeBridge.surface.r, ThemeBridge.surface.g, ThemeBridge.surface.b, ThemeBridge.isDark ? 0.72 : 0.9)
  border.color: ThemeBridge.border

  ColumnLayout {
    id: body
    x: 20
    y: 20
    width: card.width - 40
    spacing: 10
    Text {
      visible: card.title !== ""
      Layout.fillWidth: true
      text: card.title
      color: ThemeBridge.text
      font.family: ThemeBridge.fontBold
      font.weight: Font.Bold
      font.pixelSize: 15
      elide: Text.ElideRight
    }
    Text {
      visible: card.note !== ""
      Layout.fillWidth: true
      text: card.note
      color: ThemeBridge.textDim
      font.pixelSize: 12
      wrapMode: Text.WordWrap
    }
  }
}
