pragma ComponentBehavior: Bound
// "Why didn't the game start?" (R10): the fixes GamingBridge.diagnose() found, most likely first. An env or
// wrapperOff fix has a Use button; the dialog that shows the list applies it (use()).
import QtQuick
import QtQuick.Layouts
import Rancha

ColumnLayout {
  id: list
  property var fixes: []
  signal use(var fix)

  Layout.fillWidth: true
  spacing: 6

  Repeater {
    model: list.fixes
    delegate: RowLayout {
      id: fixRow
      required property var modelData
      Layout.fillWidth: true
      spacing: 8
      ColumnLayout {
        Layout.fillWidth: true
        spacing: 2
        Text {
          Layout.fillWidth: true
          text: fixRow.modelData.title
          color: ThemeBridge.text
          font.pixelSize: 12
          font.weight: Font.DemiBold
          wrapMode: Text.Wrap
        }
        Text {
          Layout.fillWidth: true
          text: fixRow.modelData.detail
          color: ThemeBridge.textDim
          font.pixelSize: 11
          wrapMode: Text.WrapAnywhere
        }
      }
      RButton {
        small: true
        visible: fixRow.modelData.kind === "env" || fixRow.modelData.kind === "wrapperOff" || fixRow.modelData.kind === "winetricks"
        text: "Use"
        onClicked: list.use(fixRow.modelData)
      }
    }
  }
}
