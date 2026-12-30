import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import QtQuick.Layouts
import QtQuick.Shapes
import Rancha

// The startup screen, shown over the main window while the app settles in and the launch update check runs.
// It follows the active theme's background (ThemeBridge + AmbientBackground). The large Rancha illustration is
// accent-colored like the rest of the app, and a bright band sweeps over the bold lines of the girl (hair, face
// outline and hand), the gamepad and the star book. The accent color also drives the ring, the orbiting elements and the progress capsule below.
Item {
  id: root
  anchors.fill: parent
  z: 6000
  visible: running || fading
  opacity: fade
  focus: true

  property bool running: false
  property bool fading: false
  readonly property bool covering: running || fading

  // animation phases (0..1), driven by the animations below
  property real intro: 0
  property real iconPop: 0
  property real chrome: 0
  property real progress: 0
  property real hairGlow: 0
  property real girlTrace: 0
  property real gameTrace: 0
  property real bookTrace: 0
  property real ringPhase: 0
  property real bob: 0
  property real elapsed: 0
  property real fade: 1

  // the bar can finish filling while a slow update check is still returning; wait for it, but never forever
  readonly property int minMs: 1530
  readonly property int hardMaxMs: 2350
  readonly property int iconPx: Math.round(Math.max(202, Math.min(268, height * 0.305)))
  readonly property real ringRadius: iconPx * 0.665
  readonly property real stageDiameter: ringRadius * 2 + 38
  readonly property color accentA: ThemeBridge.accentFrom
  readonly property color accentB: ThemeBridge.accentTo
  readonly property color accent: ThemeBridge.accentColor
  readonly property string statusText: UpdateBridge.checking ? "Checking for updates…" : "Preparing Rancha"

  signal finished()

  function start() {
    if (running) return
    elapsed = 0
    intro = 0
    iconPop = 0
    chrome = 0
    progress = 0
    hairGlow = 0
    girlTrace = 0
    gameTrace = 0
    bookTrace = 0
    ringPhase = 0
    bob = 0
    fade = 1
    fading = false
    // Start the launch update check now; its result waits for the splash to finish before showing.
    UpdateBridge.checkOnLaunch()
    running = true
    introAnim.restart()
    iconAnim.restart()
    chromeAnim.restart()
    progressAnim.restart()
    hairAnim.restart()
    girlTraceAnim.restart()
    gameTraceAnim.restart()
    bookTraceAnim.restart()
    tickTimer.restart()
  }

  function finish() {
    if (!running || fading) return
    tickTimer.stop()
    fading = true
    exitAnim.restart()
  }

  // ---- timeline ---------------------------------------------------------------------------------
  NumberAnimation {
    id: introAnim
    target: root
    property: "intro"
    from: 0; to: 1; duration: 520; easing.type: Easing.OutCubic
  }
  NumberAnimation {
    id: iconAnim
    target: root
    property: "iconPop"
    from: 0; to: 1; duration: 540; easing.type: Easing.OutBack; easing.overshoot: 1.05
  }
  NumberAnimation {
    id: chromeAnim
    target: root
    property: "chrome"
    from: 0; to: 1; duration: 620; easing.type: Easing.OutCubic
  }
  SequentialAnimation {
    id: progressAnim
    PauseAnimation { duration: 60 }
    NumberAnimation {
      target: root
      property: "progress"
      from: 0; to: 1; duration: 1440; easing.type: Easing.InOutCubic
    }
  }
  SequentialAnimation {
    id: hairAnim
    // after the orbiting elements have made their round, the hair catches the light
    PauseAnimation { duration: 680 }
    NumberAnimation {
      target: root
      property: "hairGlow"
      from: 0; to: 1; duration: 220; easing.type: Easing.OutCubic
    }
    NumberAnimation {
      target: root
      property: "hairGlow"
      from: 1; to: 0.42; duration: 600; easing.type: Easing.InOutSine
    }
  }
  SequentialAnimation {
    id: girlTraceAnim
    PauseAnimation { duration: 680 }
    NumberAnimation {
      target: root
      property: "girlTrace"
      from: 0; to: 1; duration: 360; easing.type: Easing.InOutSine
    }
  }
  SequentialAnimation {
    id: gameTraceAnim
    PauseAnimation { duration: 1050 }
    NumberAnimation {
      target: root
      property: "gameTrace"
      from: 0; to: 1; duration: 230; easing.type: Easing.OutCubic
    }
  }
  SequentialAnimation {
    id: bookTraceAnim
    PauseAnimation { duration: 1290 }
    NumberAnimation {
      target: root
      property: "bookTrace"
      from: 0; to: 1; duration: 230; easing.type: Easing.OutCubic
    }
  }
  NumberAnimation {
    id: exitAnim
    target: root
    property: "fade"
    from: 1; to: 0; duration: 300; easing.type: Easing.InCubic
    onFinished: {
      root.running = false
      root.fading = false
      root.fade = 1
      root.finished()
    }
  }
  NumberAnimation on ringPhase {
    from: 0; to: Math.PI * 2; duration: 7200; loops: Animation.Infinite; running: root.running
  }
  NumberAnimation on bob {
    from: 0; to: Math.PI * 2; duration: 3600; loops: Animation.Infinite; running: root.running
  }
  Timer {
    id: tickTimer
    interval: 60
    repeat: true
    onTriggered: {
      root.elapsed += interval
      if (root.elapsed >= root.minMs && (!UpdateBridge.checking || root.elapsed >= root.hardMaxMs))
        root.finish()
    }
  }

  // deterministic drifting dust and bokeh
  readonly property var dust: {
    const out = []
    let seed = 9127
    function rnd() {
      seed = (seed * 9301 + 49297) % 233280
      return seed / 233280
    }
    for (let i = 0; i < 30; ++i) {
      out.push({
        x: rnd(), y: rnd(), size: 1.1 + rnd() * 2.4,
        rise: 0.045 + rnd() * 0.09, sway: 6 + rnd() * 22,
        phase: rnd(), dur: 4200 + rnd() * 3600,
        soft: rnd() > 0.72
      })
    }
    return out
  }
  readonly property var sparkles: [
    { x: 0.20, y: 0.31, s: 11 },
    { x: 0.43, y: 0.12, s: 9 },
    { x: 0.15, y: 0.70, s: 12 },
    { x: 0.58, y: 0.25, s: 8 }
  ]

  // One static luminous arc, painted once and then rotated by the GPU as ringPhase advances.
  // (Before, one Canvas repainted ~136 arc segments + dots every frame, which stuttered in release builds.)
  component ArcCanvas: Canvas {
    id: arcCanvas
    property color arcFrom: root.accentA
    property color arcTo: root.accentB
    property real arcSweep: 122
    property real arcWidth: 2.2
    property real arcAlpha: 0.9
    property bool arcReverse: false
    anchors.fill: parent
    antialiasing: true
    renderTarget: Canvas.Image
    onWidthChanged: requestPaint()
    onHeightChanged: requestPaint()
    onArcFromChanged: requestPaint()
    onArcToChanged: requestPaint()
    onPaint: {
      const ctx = getContext("2d")
      ctx.reset()
      const w = width, h = height
      if (w <= 0 || h <= 0 || root.ringRadius <= 0) return
      const R = root.ringRadius
      const dir = arcCanvas.arcReverse ? -1 : 1
      const startRad = -Math.PI / 2
      const sweepRad = arcCanvas.arcSweep * Math.PI / 180
      const first = arcCanvas.arcFrom
      const second = arcCanvas.arcTo
      ctx.save()
      ctx.translate(w / 2, h / 2)
      ctx.lineCap = "round"
      const segs = 56
      for (let i = 0; i < segs; ++i) {
        const t0 = i / segs
        const t1 = (i + 0.82) / segs
        const a0 = startRad + dir * t0 * sweepRad
        const a1 = startRad + dir * t1 * sweepRad
        const mid = (t0 + t1) / 2
        const env = Math.pow(Math.sin(Math.PI * mid), 1.35)
        const cr = first.r + (second.r - first.r) * mid
        const cg = first.g + (second.g - first.g) * mid
        const cb = first.b + (second.b - first.b) * mid
        ctx.beginPath()
        ctx.arc(0, 0, R, a0, a1, dir < 0)
        ctx.lineWidth = arcCanvas.arcWidth
        ctx.strokeStyle = Qt.rgba(cr, cg, cb, arcCanvas.arcAlpha * env)
        ctx.stroke()
      }
      const headRad = startRad + dir * sweepRad
      const hx = Math.cos(headRad) * R
      const hy = Math.sin(headRad) * R
      const rg = ctx.createRadialGradient(hx, hy, 0, hx, hy, arcCanvas.arcWidth * 6.5)
      rg.addColorStop(0, Qt.rgba(1, 1, 1, 0.85))
      rg.addColorStop(0.35, Qt.rgba(second.r, second.g, second.b, 0.65))
      rg.addColorStop(1, Qt.rgba(second.r, second.g, second.b, 0))
      ctx.beginPath()
      ctx.arc(hx, hy, arcCanvas.arcWidth * 6.5, 0, Math.PI * 2)
      ctx.fillStyle = rg
      ctx.fill()
      ctx.restore()
    }
  }

  component SoftGlow: Item {
    id: glow
    property real cx: 0
    property real cy: 0
    property real rx: 1
    property real ry: 1
    property color inner: "transparent"
    property real fade: 0.7
    x: cx - rx
    y: cy - ry
    width: 2 * rx
    height: 2 * ry
    Shape {
      width: 2 * glow.rx
      height: 2 * glow.rx
      anchors.centerIn: parent
      transform: Scale { origin.x: glow.rx; origin.y: glow.rx; yScale: glow.ry / glow.rx }
      ShapePath {
        strokeColor: "transparent"
        fillGradient: RadialGradient {
          centerX: glow.rx
          centerY: glow.rx
          centerRadius: glow.rx
          focalX: glow.rx
          focalY: glow.rx
          GradientStop { position: 0.0; color: glow.inner }
          GradientStop { position: glow.fade; color: Qt.rgba(glow.inner.r, glow.inner.g, glow.inner.b, 0) }
          GradientStop { position: 1.0; color: Qt.rgba(glow.inner.r, glow.inner.g, glow.inner.b, 0) }
        }
        startX: 0; startY: 0
        PathLine { x: 2 * glow.rx; y: 0 }
        PathLine { x: 2 * glow.rx; y: 2 * glow.rx }
        PathLine { x: 0; y: 2 * glow.rx }
        PathLine { x: 0; y: 0 }
      }
    }
  }

  // the splash is opaque from its first frame so the app never flashes through
  Rectangle {
    anchors.fill: parent
    color: ThemeBridge.bg
  }
  AmbientBackground { anchors.fill: parent }

  // a soft accent wash around the stage and a brighter one behind the icon when the hair catches the light
  SoftGlow {
    cx: root.width / 2
    cy: root.height / 2 - Math.min(20, root.height * 0.025)
    rx: root.ringRadius * 2.8
    ry: rx * 0.82
    inner: Qt.rgba(root.accent.r, root.accent.g, root.accent.b,
                   (ThemeBridge.isDark ? 0.17 : 0.12) + 0.05 * root.hairGlow)
    opacity: root.chrome
  }
  SoftGlow {
    cx: root.width / 2
    cy: root.height / 2 - Math.min(20, root.height * 0.025)
    rx: root.ringRadius * 1.45
    ry: rx
    inner: Qt.rgba(root.accentB.r, root.accentB.g, root.accentB.b, 0.12)
    opacity: root.chrome
  }
  SoftGlow {
    cx: root.width / 2
    cy: root.height / 2 - Math.min(20, root.height * 0.025)
    rx: root.ringRadius * 1.45
    ry: rx
    inner: Qt.rgba(root.accentB.r, root.accentB.g, root.accentB.b, 0.16)
    opacity: root.chrome * root.hairGlow
  }

  // drifting light dust
  Repeater {
    model: root.dust
    delegate: Rectangle {
      required property var modelData
      width: modelData.soft ? modelData.size * 2.6 : modelData.size
      height: width
      radius: width / 2
      color: modelData.soft ? root.accentB : (modelData.x > 0.5 ? root.accentA : root.accentB)
      property real t: 0
      x: modelData.x * root.width + Math.sin((t + modelData.phase) * Math.PI * 2) * modelData.sway
      y: modelData.y * root.height - t * (root.height * modelData.rise)
      opacity: {
        const fade = Math.sin(Math.max(0, Math.min(1, t)) * Math.PI)
        const twinkle = 0.55 + 0.45 * Math.sin((t * 2.4 + modelData.phase) * Math.PI * 2)
        const base = modelData.soft ? 0.10 : 0.42
        return root.chrome * fade * twinkle * base * (1 + 0.45 * root.hairGlow)
      }
      visible: opacity > 0.006
      NumberAnimation on t {
        from: 0; to: 1; duration: modelData.dur; loops: Animation.Infinite; running: root.running
      }
    }
  }

  // ---- centre stage ------------------------------------------------------------------------------
  ColumnLayout {
    id: centerColumn
    anchors.centerIn: parent
    anchors.verticalCenterOffset: -Math.min(14, root.height * 0.018)
    spacing: 0

    Item {
      id: iconStage
      Layout.preferredWidth: root.stageDiameter
      Layout.preferredHeight: root.stageDiameter
      Layout.alignment: Qt.AlignHCenter

      // faint halo close to the icon
      SoftGlow {
        cx: parent.width / 2
        cy: parent.height / 2
        rx: root.iconPx * 0.72
        ry: rx
        inner: Qt.rgba(1, 1, 1, ThemeBridge.isDark ? 0.05 : 0.16)
      }

      // Rotating orbit: a base ring with slowly turning dots, painted once and rotated around its centre.
      Canvas {
        id: ringBaseCanvas
        anchors.fill: parent
        antialiasing: true
        renderTarget: Canvas.Image
        visible: root.chrome > 0.001
        opacity: root.chrome * (0.88 + 0.12 * Math.sin(root.ringPhase * 2))
        transform: Rotation {
          origin.x: ringBaseCanvas.width / 2
          origin.y: ringBaseCanvas.height / 2
          angle: root.ringPhase * 180 / Math.PI * 0.16
        }
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        onVisibleChanged: if (visible) requestPaint()
        Connections {
          target: root
          function onAccentAChanged() { ringBaseCanvas.requestPaint() }
          function onAccentBChanged() { ringBaseCanvas.requestPaint() }
        }
        onPaint: {
          const ctx = getContext("2d")
          ctx.reset()
          const w = width, h = height
          if (w <= 0 || h <= 0 || root.ringRadius <= 0) return
          const R = root.ringRadius
          const textCol = ThemeBridge.text
          const cA = root.accentA, cB = root.accentB
          ctx.save()
          ctx.translate(w / 2, h / 2)
          ctx.lineCap = "round"

          // base ring
          ctx.beginPath()
          ctx.arc(0, 0, R, 0, Math.PI * 2)
          ctx.lineWidth = 1.2
          ctx.strokeStyle = Qt.rgba(textCol.r, textCol.g, textCol.b, 0.16)
          ctx.stroke()

          // inner hairline
          ctx.beginPath()
          ctx.arc(0, 0, R - 9, 0, Math.PI * 2)
          ctx.lineWidth = 0.8
          ctx.strokeStyle = Qt.rgba(cA.r, cA.g, cA.b, 0.10)
          ctx.stroke()

          // outer dots (their twinkle is approximated by the layer's soft opacity pulse above)
          const dots = 48
          for (let i = 0; i < dots; ++i) {
            const a = i / dots * Math.PI * 2
            const rr = R + 11
            ctx.beginPath()
            ctx.arc(Math.cos(a) * rr, Math.sin(a) * rr, 0.95, 0, Math.PI * 2)
            ctx.fillStyle = Qt.rgba(cB.r, cB.g, cB.b, 0.17)
            ctx.fill()
          }
          ctx.restore()
        }
      }

      // Two luminous arcs: each static canvas is painted once, then rotated by the scene graph.
      Item {
        anchors.fill: parent
        opacity: root.chrome
        transform: Rotation {
          origin.x: iconStage.width / 2
          origin.y: iconStage.height / 2
          angle: root.ringPhase * 180 / Math.PI
        }
        ArcCanvas {
          arcFrom: root.accentA
          arcTo: root.accentB
          arcSweep: 122
          arcWidth: 2.2
          arcAlpha: 0.92
          arcReverse: false
        }
      }
      Item {
        anchors.fill: parent
        opacity: root.chrome
        transform: Rotation {
          origin.x: iconStage.width / 2
          origin.y: iconStage.height / 2
          angle: -root.ringPhase * 180 / Math.PI * 0.64 + 46
        }
        ArcCanvas {
          arcFrom: root.accentB
          arcTo: root.accentA
          arcSweep: 74
          arcWidth: 1.35
          arcAlpha: 0.48
          arcReverse: true
        }
      }

      // pulses released when the hair glows
      Repeater {
        model: 2
        delegate: Rectangle {
          id: pulse
          required property int index
          anchors.centerIn: parent
          width: root.iconPx * 0.94
          height: width
          radius: width / 2
          color: "transparent"
          border.width: 1.5
          border.color: index === 0 ? root.accentA : root.accentB
          opacity: 0
          scale: 1
          SequentialAnimation {
            running: root.running
            PauseAnimation { duration: 760 + index * 100 }
            PropertyAction { target: pulse; property: "opacity"; value: 0.55 - index * 0.15 }
            ParallelAnimation {
              NumberAnimation { target: pulse; property: "scale"; from: 1.0; to: 1.42; duration: 760; easing.type: Easing.OutCubic }
              NumberAnimation { target: pulse; property: "opacity"; from: 0.55 - index * 0.15; to: 0; duration: 760; easing.type: Easing.OutCubic }
            }
          }
        }
      }

      // the orbiting elements: six motes evenly spaced around the ring, each making a full lap in turn
      Repeater {
        model: 6
        delegate: Item {
          id: mote
          required property int index
          width: iconStage.width
          height: iconStage.height
          property real travel: 0
          property real lit: 0
          readonly property real angle: index * 60 + travel * 360
          readonly property real rad: (angle - 90) * Math.PI / 180
          readonly property real cx: width / 2 + Math.cos(rad) * root.ringRadius
          readonly property real cy: height / 2 + Math.sin(rad) * root.ringRadius

          // a short fading tail behind the moving mote
          Repeater {
            model: 3
            delegate: Rectangle {
              required property int index
              readonly property real tailAngle: (mote.angle - 8 * (index + 1)) * Math.PI / 180 - Math.PI / 2
              width: 4 - index * 0.5
              height: width
              radius: width / 2
              x: mote.width / 2 + Math.cos(tailAngle) * root.ringRadius - width / 2
              y: mote.height / 2 + Math.sin(tailAngle) * root.ringRadius - height / 2
              color: mote.index % 2 === 0 ? root.accentA : root.accentB
              opacity: mote.lit > 0.01 ? 0
                      : Math.sin(Math.PI * Math.max(0, Math.min(1, mote.travel))) * (0.34 - index * 0.09) * root.intro
              visible: opacity > 0.01
            }
          }

          Rectangle {
            width: 8 + 4 * mote.lit
            height: width
            radius: width / 2
            x: mote.cx - width / 2
            y: mote.cy - height / 2
            color: mote.index % 2 === 0 ? root.accentA : root.accentB
            opacity: Math.max((0.16 + 0.45 * Math.sin(Math.PI * Math.max(0, Math.min(1, mote.travel)))) * root.intro,
                              mote.lit * (0.72 + 0.28 * Math.sin(root.bob * 2 + mote.index)))
            scale: 0.7 + 0.35 * mote.lit
          }

          SequentialAnimation {
            running: root.running
            PauseAnimation { duration: 80 + mote.index * 60 }
            NumberAnimation {
              target: mote
              property: "travel"
              from: 0; to: 1; duration: 520; easing.type: Easing.InOutCubic
            }
            NumberAnimation {
              target: mote
              property: "lit"
              from: 0; to: 1; duration: 140; easing.type: Easing.OutBack
            }
          }
        }
      }

      // the illustration, accent-colored with no white tile, and the line-tracing lights over it
      Item {
        id: iconWrap
        width: root.iconPx
        height: root.iconPx
        x: (parent.width - width) / 2
        y: (parent.height - height) / 2 + Math.sin(root.bob) * 3
        scale: 0.86 + 0.14 * root.iconPop
        opacity: Math.min(1, root.iconPop * 1.5)

        RanchaIcon {
          anchors.fill: parent
          size: root.iconPx
        }
        RanchaLineTrace {
          anchors.fill: parent
          maskSource: "../assets/icons/rancha-trace-girl.png"
          sweep: root.girlTrace
          tilt: -24
          color: root.accentA
        }
        RanchaLineTrace {
          anchors.fill: parent
          maskSource: "../assets/icons/rancha-trace-gamepad.png"
          sweep: root.gameTrace
          tilt: -12
          color: root.accentB
        }
        RanchaLineTrace {
          anchors.fill: parent
          maskSource: "../assets/icons/rancha-trace-book.png"
          sweep: root.bookTrace
          tilt: -12
          color: root.accentB
        }

        // tiny sparkles that appear with the hair light
        Repeater {
          model: root.sparkles
          delegate: Item {
            id: star
            required property var modelData
            required property int index
            width: modelData.s
            height: width
            x: root.iconPx * modelData.x - width / 2
            y: root.iconPx * modelData.y - height / 2
            opacity: 0
            scale: 0.2
            Rectangle {
              anchors.centerIn: parent
              width: parent.width
              height: 1.7
              radius: 0.85
              color: root.accentB
            }
            Rectangle {
              anchors.centerIn: parent
              width: 1.7
              height: parent.height
              radius: 0.85
              color: root.accentB
            }
            SequentialAnimation {
              running: root.running
              PauseAnimation { duration: 720 + index * 60 }
              ParallelAnimation {
                NumberAnimation { target: star; property: "opacity"; from: 0; to: 1; duration: 160; easing.type: Easing.OutCubic }
                NumberAnimation { target: star; property: "scale"; from: 0.2; to: 1.0; duration: 300; easing.type: Easing.OutBack }
              }
              ParallelAnimation {
                NumberAnimation { target: star; property: "opacity"; from: 1; to: 0.28; duration: 520; easing.type: Easing.InOutSine }
                NumberAnimation { target: star; property: "scale"; from: 1.0; to: 0.72; duration: 520; easing.type: Easing.InOutSine }
              }
              NumberAnimation { target: star; property: "scale"; from: 0.72; to: 0.95; duration: 560; easing.type: Easing.InOutSine }
            }
          }
        }
      }
    }

    Item { Layout.preferredHeight: 26 }

    SplashProgressBar {
      Layout.preferredWidth: 310
      Layout.preferredHeight: 14
      Layout.alignment: Qt.AlignHCenter
      progress: root.progress
      leadingGlow: root.hairGlow
      opacity: root.chrome
    }

    Item { Layout.preferredHeight: 22 }

    Text {
      Layout.alignment: Qt.AlignHCenter
      text: "RANCHA"
      color: ThemeBridge.text
      opacity: 0.92 * root.chrome
      font.family: ThemeBridge.fontBold
      font.weight: Font.Bold
      font.pixelSize: 15
      font.letterSpacing: 6.5
    }
    Item { Layout.preferredHeight: 7 }
    Text {
      Layout.alignment: Qt.AlignHCenter
      text: root.statusText
      color: ThemeBridge.textDim
      opacity: 0.9 * root.chrome
      font.pixelSize: 11
      font.letterSpacing: 1.1
    }
  }

  // block clicks and wheel while the splash covers the window
  MouseArea {
    anchors.fill: parent
    acceptedButtons: Qt.AllButtons
    hoverEnabled: true
    preventStealing: true
    onWheel: (wheel) => { wheel.accepted = true }
  }
}
