import QtQuick
import Rancha

// The startup splash's progress capsule. It follows the lyric gap capsule (LyricGapDots): a faint capsule
// track with two liquid waves and a moving shine that fill it as the splash progresses.
Item {
  id: root
  property real progress: 0
  property real phase: 0
  property real leadingGlow: 0
  readonly property real shown: Math.max(0, Math.min(1, progress))
  readonly property color accentA: ThemeBridge.accentFrom
  readonly property color accentB: ThemeBridge.accentTo

  NumberAnimation on phase {
    from: 0
    to: 2 * Math.PI
    duration: 1700
    loops: Animation.Infinite
    running: root.visible
  }
  onPhaseChanged: canvas.requestPaint()
  onShownChanged: canvas.requestPaint()
  onAccentAChanged: canvas.requestPaint()
  onAccentBChanged: canvas.requestPaint()
  onLeadingGlowChanged: canvas.requestPaint()

  Canvas {
    id: canvas
    anchors.fill: parent
    antialiasing: true
    onWidthChanged: requestPaint()
    onHeightChanged: requestPaint()

    onPaint: {
      const ctx = getContext("2d")
      ctx.reset()
      const w = width, h = height, r = h / 2
      if (w <= 0 || h <= 0) return
      const c0 = root.accentA, c1 = root.accentB

      ctx.save()
      // A soft halo under the capsule so it lifts off the background.
      ctx.shadowColor = Qt.rgba(c0.r, c0.g, c0.b, 0.35)
      ctx.shadowBlur = h * 1.1
      ctx.shadowOffsetY = 0
      ctx.beginPath()
      ctx.moveTo(r, 0)
      ctx.lineTo(w - r, 0)
      ctx.arc(w - r, r, r, -Math.PI / 2, Math.PI / 2, false)
      ctx.lineTo(r, h)
      ctx.arc(r, r, r, Math.PI / 2, Math.PI * 1.5, false)
      ctx.closePath()
      ctx.fillStyle = Qt.rgba(0.5, 0.5, 0.5, 0.10)
      ctx.fill()
      ctx.restore()

      // The capsule track: a faint fill and a hairline edge.
      ctx.beginPath()
      ctx.moveTo(r, 0)
      ctx.lineTo(w - r, 0)
      ctx.arc(w - r, r, r, -Math.PI / 2, Math.PI / 2, false)
      ctx.lineTo(r, h)
      ctx.arc(r, r, r, Math.PI / 2, Math.PI * 1.5, false)
      ctx.closePath()
      ctx.fillStyle = Qt.rgba(c0.r, c0.g, c0.b, 0.11)
      ctx.fill()
      ctx.strokeStyle = Qt.rgba(c0.r, c0.g, c0.b, 0.32)
      ctx.lineWidth = 1
      ctx.stroke()

      ctx.save()
      ctx.clip()

      // The liquid front, with a wave that keeps moving while it fills.
      const edge = -h + root.shown * (w + 1.5 * h)
      const amp = h * 0.30
      const grad = ctx.createLinearGradient(0, 0, w, 0)
      grad.addColorStop(0.0, Qt.rgba(c0.r, c0.g, c0.b, 0.95))
      grad.addColorStop(1.0, Qt.rgba(c1.r, c1.g, c1.b, 0.95))
      const gradSoft = ctx.createLinearGradient(0, 0, w, 0)
      gradSoft.addColorStop(0.0, Qt.rgba(c0.r, c0.g, c0.b, 0.36))
      gradSoft.addColorStop(1.0, Qt.rgba(c1.r, c1.g, c1.b, 0.36))

      function liquid(front, freq, ph, style) {
        ctx.beginPath()
        ctx.moveTo(0, 0)
        for (let y = 0; y <= h; y += 1)
          ctx.lineTo(front + amp * Math.sin(y / h * freq * Math.PI * 2 + ph), y)
        ctx.lineTo(0, h)
        ctx.closePath()
        ctx.fillStyle = style
        ctx.fill()
      }
      liquid(edge + h * 0.36, 1.5, -root.phase * 2, gradSoft)
      liquid(edge, 1, root.phase, grad)

      // A shine runs through the liquid once per wave cycle.
      const pass = root.phase / (2 * Math.PI)
      const shineAlpha = 0.30 * Math.max(0, Math.sin(pass * Math.PI))
      const shineX = pass * (w + h * 2) - h
      const left = Math.max(0, shineX - h)
      const right = Math.min(edge, shineX + h)
      if (right > left && shineAlpha > 0.002) {
        const g = ctx.createLinearGradient(shineX - h, 0, shineX + h, 0)
        g.addColorStop(0, Qt.rgba(1, 1, 1, 0))
        g.addColorStop(0.5, Qt.rgba(1, 1, 1, shineAlpha))
        g.addColorStop(1, Qt.rgba(1, 1, 1, 0))
        ctx.fillStyle = g
        ctx.fillRect(left, 0, right - left, h)
      }
      ctx.restore()

      // The front edge follows the liquid wave with a crisp bright rim. The old soft radial halo washed the
      // edge out and made the fill front hard to read; a tight accent rim plus a white-hot core stays sharp
      // on both the dark and the light theme.
      if (root.shown > 0.015 && root.shown < 0.995) {
        const rim = []
        for (let y = 2.5; y <= h - 2.5; y += 0.75) {
          const x = Math.min(w - r * 0.6, Math.max(r * 0.6,
                       edge + amp * Math.sin(y / h * Math.PI * 2 + root.phase)))
          rim.push([x, y])
        }
        ctx.save()
        ctx.lineCap = "round"
        ctx.lineJoin = "round"
        for (const [lineWidth, style] of [
          [5.5 + 1.5 * root.leadingGlow, Qt.rgba(c1.r, c1.g, c1.b, 0.22 + 0.10 * root.leadingGlow)],
          [2.2, Qt.rgba(1, 1, 1, 0.95)]
        ]) {
          ctx.beginPath()
          rim.forEach(([x, y], i) => i === 0 ? ctx.moveTo(x, y) : ctx.lineTo(x, y))
          ctx.lineWidth = lineWidth
          ctx.strokeStyle = style
          ctx.stroke()
        }
        ctx.restore()
      }
    }
  }
}
