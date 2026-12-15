import QtQuick
import Rancha

// Shown in synced lyrics while the song plays with no words (an intro or an instrumental break):
// three dots that fill one after another as the next line comes closer, and breathe gently so the pause
// still feels alive. progress 0..1 is the part of the gap already played.
Item {
  id: root
  property real progress: 0
  property real dotSize: 10
  property color color: ThemeBridge.accentColor
  implicitWidth: dotSize * 3 + dotSize * 1.4 * 2
  implicitHeight: dotSize * 2

  // a slow "breath"; it gets quicker in the last part of the gap, like a count-in
  property real breath: 1
  SequentialAnimation on breath {
    running: root.visible
    loops: Animation.Infinite
    NumberAnimation { to: 1.18; duration: root.progress > 0.8 ? 380 : 900; easing.type: Easing.InOutSine }
    NumberAnimation { to: 1.0; duration: root.progress > 0.8 ? 380 : 900; easing.type: Easing.InOutSine }
  }

  Row {
    anchors.centerIn: parent
    spacing: root.dotSize * 1.4
    Repeater {
      model: 3
      delegate: Item {
        id: dot
        required property int index
        // each dot owns a third of the gap: 0 = not reached, 1 = full
        readonly property real fill: Math.max(0, Math.min(1, root.progress * 3 - index))
        width: root.dotSize
        height: root.dotSize
        scale: dot.fill > 0 && dot.fill < 1 ? root.breath : dot.fill >= 1 ? 1.08 : 1
        Behavior on scale { NumberAnimation { duration: 160 } }
        Rectangle {  // the empty dot
          anchors.fill: parent
          radius: width / 2
          color: Qt.rgba(ThemeBridge.textDim.r, ThemeBridge.textDim.g, ThemeBridge.textDim.b, 0.35)
        }
        Rectangle {  // the lit part grows from the middle
          anchors.centerIn: parent
          width: parent.width * dot.fill
          height: width
          radius: width / 2
          color: root.color
          opacity: 0.35 + 0.65 * dot.fill
        }
      }
    }
  }
}
