import QtQuick
import Rancha

// The pause between two synced lyric lines (an instrumental break): a small capsule that fills
// with a moving liquid wave as the next line comes closer, and swells a little just before it.
// (The file keeps its old name so the lyric views need no change.)
Item {
  id: root
  property real progress: 0            // 0 = the break just began, 1 = the next line starts
  property real dotSize: 10            // the old dots' size: sets the capsule's height
  property color color: ThemeBridge.accentColor

  readonly property real shown: Math.max(0, Math.min(1, progress))
  property real phase: 0
  // 0 until the capsule is almost full, then eases up to 1: no sudden size jump at the threshold.
  readonly property real swell: {
    const t = Math.max(0, Math.min(1, (shown - 0.8) / 0.2))
    return t * t * (3 - 2 * t)
  }

  implicitWidth: dotSize * 9
  implicitHeight: dotSize * 1.4

  NumberAnimation on phase {
    from: 0
    to: 2 * Math.PI
    duration: 1500
    loops: Animation.Infinite
    running: root.visible
  }
  onPhaseChanged: wave.requestPaint()
  onShownChanged: wave.requestPaint()
  onColorChanged: wave.requestPaint()

  // A soft swell when the next line is about to start.
  scale: 1 + 0.06 * swell * (0.5 + 0.5 * Math.sin(phase * 2))

  Canvas {
    id: wave
    anchors.fill: parent
    antialiasing: true
    onWidthChanged: requestPaint()
    onHeightChanged: requestPaint()

    onPaint: {
      const ctx = getContext("2d")
      ctx.reset()
      const w = width, h = height, r = h / 2
      if (w <= 0 || h <= 0) return
      const c = root.color

      // The capsule: a faint track.
      ctx.beginPath()
      ctx.moveTo(r, 0)
      ctx.lineTo(w - r, 0)
      ctx.arc(w - r, r, r, -Math.PI / 2, Math.PI / 2, false)
      ctx.lineTo(r, h)
      ctx.arc(r, r, r, Math.PI / 2, Math.PI * 1.5, false)
      ctx.closePath()
      ctx.fillStyle = Qt.rgba(c.r, c.g, c.b, 0.16)
      ctx.fill()
      ctx.save()
      ctx.clip()

      // The liquid: its front edge is a wave that moves while it fills. At progress 0 it sits fully
      // left of the capsule (wave and all), so the fill does not pop in a moment after the gap starts.
      const edge = -h + root.shown * (w + 1.5 * h)
      const amp = h * 0.3
      function liquid(front, freq, ph, alpha) {
        ctx.beginPath()
        ctx.moveTo(0, 0)
        for (let y = 0; y <= h; y += 1)
          ctx.lineTo(front + amp * Math.sin(y / h * freq * 2 * Math.PI + ph), y)
        ctx.lineTo(0, h)
        ctx.closePath()
        ctx.fillStyle = Qt.rgba(c.r, c.g, c.b, alpha)
        ctx.fill()
      }
      // Both wave terms repeat every 2*pi of phase, so when the animation loops (2*pi -> 0) the waves
      // carry on from the same shape instead of jumping.
      liquid(edge + h * 0.35, 1.5, -root.phase * 2, 0.35)  // a lighter wave a little ahead
      liquid(edge, 1, root.phase, 0.95)

      // A shine that runs through the liquid. One pass takes 1.5 s; its brightness eases to zero at both
      // ends of the pass (sin(0) = sin(pi) = 0), so the end of one pass and the start of the next join
      // without the sudden disappear / re-appear the loop used to have.
      const pass = root.phase / (2 * Math.PI)  // 0..1 over one loop
      const shineAlpha = 0.28 * Math.max(0, Math.sin(pass * Math.PI))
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
    }
  }
}
