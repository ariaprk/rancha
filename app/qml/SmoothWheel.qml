import QtQuick
import Rancha

// Smooth, momentum-based wheel scrolling for a Flickable (Flickable, ListView, GridView or a
// ScrollView's contentItem). Mouse wheel notches follow the OS "wheel scroll lines" setting and
// push a velocity that glides out under friction; true pixel-only touchpad deltas (no angleDelta)
// feed a short exponential buffer so they arrive smoothly without adding inertia.
// The feel is inspired by Tauon Music Box's scroll physics (original implementation).
WheelHandler {
  id: root

  property var flickable: null
  property bool verticalEnabled: true
  property bool horizontalEnabled: true
  // Optional page-specific distance for one wheel notch (for example 2.5 cards in a grid). The OS
  // wheel-lines setting still scales it relative to its default of 3 lines.
  property real notchPixels: 0
  // List the wheel-capable pointing devices explicitly: Qt's default filter dropped the Wayland wheel events
  // this app receives (touchpad-typed devices), so scrolling never reached the handler.
  acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad

  // Only plain and Shift+wheel reach this handler (Shift turns a vertical wheel sideways). Ctrl/Alt
  // combinations are left alone for handlers such as the reader's Ctrl+wheel zoom.

  // Motion constants (logical pixels and seconds). One mouse notch glides roughly `wheelLines * 88` px, or
  // `notchPixels` when a view sets it; friction `WHEEL_DECAY` sets how long that glide takes. Precise input
  // is smoothed with `PRECISE_TAU`.
  readonly property real wheelLines: {
    const raw = Qt.styleHints ? Qt.styleHints.wheelScrollLines : 3
    return Math.max(1, Math.min(12, raw > 0 ? raw : 3))
  }
  readonly property real pxPerNotch: notchPixels > 0 ? notchPixels * (wheelLines / 3) : wheelLines * 88
  readonly property real pxPerAngleUnit: pxPerNotch / 120
  readonly property real maxVelocity: Math.max(3200, pxPerNotch * 6.0 * 5)

  property real velocityX: 0
  property real velocityY: 0
  property real preciseX: 0
  property real preciseY: 0
  property real expectX: 0
  property real expectY: 0
  property bool active: false
  property int streak: 0
  property real lastWheelMs: -1e9

  Component.onDestruction: SmoothScroll.unregister(root)

  function _view() {
    return flickable
  }

  function _resetMotion() {
    velocityX = 0
    velocityY = 0
    preciseX = 0
    preciseY = 0
    streak = 0
  }

  function _stop() {
    _resetMotion()
    active = false
    SmoothScroll.unregister(root)
  }

  // Called before adding new movement: starts a fresh track, or drops stale momentum if something else
  // (drag, scrollbar, keyboard) moved the view since the previous frame.
  function _begin(view) {
    if (!active) {
      expectX = view.contentX
      expectY = view.contentY
      active = true
    } else if (Math.abs(view.contentX - expectX) > 0.75 || Math.abs(view.contentY - expectY) > 0.75) {
      _resetMotion()
      expectX = view.contentX
      expectY = view.contentY
    }
    SmoothScroll.register(root)
  }

  function _bounds(view) {
    const minY = Math.min(0, view.originY || 0)
    const maxY = Math.max(minY, view.contentHeight - view.height + minY)
    const minX = Math.min(0, view.originX || 0)
    const maxX = Math.max(minX, view.contentWidth - view.width + minX)
    return { minX: minX, maxX: maxX, minY: minY, maxY: maxY }
  }

  function _applyDirect(view, dx, dy) {
    const b = _bounds(view)
    if (dy !== 0 && verticalEnabled) {
      view.contentY = Math.max(b.minY, Math.min(b.maxY, view.contentY + dy))
    }
    if (dx !== 0 && horizontalEnabled) {
      view.contentX = Math.max(b.minX, Math.min(b.maxX, view.contentX + dx))
    }
  }

  function _pushVelocity(v, d, boost) {
    if (d === 0) return v
    const impulse = d * 6.0 * boost
    let next
    if (v === 0) next = impulse
    else if (v * d > 0) next = v + impulse * 1.10   // same direction: add with a little extra drive
    else next = impulse + v * 0.12                  // reversal: the new notch takes over at once
    return Math.max(-maxVelocity, Math.min(maxVelocity, next))
  }

  function handleWheel(event) {
    const view = _view()
    if (!view) return false

    let dxAngle = event.angleDelta.x || 0
    let dyAngle = event.angleDelta.y || 0
    let dxPix = event.pixelDelta.x || 0
    let dyPix = event.pixelDelta.y || 0
    if (dxAngle === 0 && dyAngle === 0 && dxPix === 0 && dyPix === 0) return false

    if (event.modifiers & Qt.ShiftModifier) {
      // Shift + a vertical wheel scrolls sideways when the view actually overflows horizontally.
      const canX = horizontalEnabled && view.contentWidth > view.width + 0.5
      if (canX && dxAngle === 0 && dxPix === 0) {
        dxAngle = dyAngle
        dxPix = dyPix
        dyAngle = 0
        dyPix = 0
      }
    }
    if (!verticalEnabled) { dyAngle = 0; dyPix = 0 }
    if (!horizontalEnabled) { dxAngle = 0; dxPix = 0 }
    if (dxAngle === 0 && dyAngle === 0 && dxPix === 0 && dyPix === 0) return false

    // angleDelta is the canonical wheel-notch signal. Some Linux/Wayland mice send pixelDelta too (and may be
    // typed as a finger/touchpad device), so pixelDelta must never override angleDelta: otherwise notch
    // distance, wheelScrollLines and the view's notchPixels would all be bypassed. Only true pixel-only
    // input (touchpad / trackpad gestures) takes the smoothed, inertia-free path below.
    const hasAngle = dxAngle !== 0 || dyAngle !== 0
    const precise = !hasAngle && (dxPix !== 0 || dyPix !== 0)

    // Content deltas for this event (positive moves content down / right).
    let contentDx = 0
    let contentDy = 0
    let boost = 1

    if (precise) {
      contentDx = -dxPix * 2.0
      contentDy = -dyPix * 2.0
      const still = ThemeBridge.fastMs <= 0
      if (still) {
        _applyDirect(view, contentDx, contentDy)
        return true
      }
      _begin(view)
      velocityX = 0
      velocityY = 0
      preciseX += contentDx
      preciseY += contentDy
      return true
    }

    contentDx = -dxAngle * pxPerAngleUnit
    contentDy = -dyAngle * pxPerAngleUnit

    const notches = Math.max(Math.abs(dxAngle), Math.abs(dyAngle)) / 120
    if (notches >= 0.4) {
      const now = Date.now()
      if (now - lastWheelMs < 220) streak = Math.min(streak + 1, 7)
      else streak = 0
      lastWheelMs = now
      boost += streak * 0.10 + Math.max(0, streak - 1) * 0.035
      boost += Math.min(Math.max(notches - 1, 0), 4) * 0.12
    }

    if (ThemeBridge.fastMs <= 0) {
      _applyDirect(view, contentDx, contentDy)
      return true
    }

    _begin(view)
    velocityX = _pushVelocity(velocityX, contentDx, boost)
    velocityY = _pushVelocity(velocityY, contentDy, boost)
    return true
  }

  // One frame: integrate wheel velocity exactly over dt, then ease the touchpad buffer toward zero.
  // Returns true while there is still motion left; SmoothScroll drops the handler when it returns false.
  function step(dt) {
    const view = _view()
    if (!view) {
      _stop()
      return false
    }
    if (Math.abs(view.contentX - expectX) > 0.75 || Math.abs(view.contentY - expectY) > 0.75) {
      _stop()
      return false
    }

    const b = _bounds(view)
    const decay = 6.0
    let newX = view.contentX
    let newY = view.contentY

    if (velocityY !== 0) {
      const e = Math.exp(-decay * dt)
      const d = velocityY * (1 - e) / decay
      velocityY *= e
      if (Math.abs(velocityY) < 16) velocityY = 0
      newY += d
    }
    if (preciseY !== 0) {
      const a = 1 - Math.exp(-dt / 0.028)
      let d = preciseY * a
      preciseY -= d
      if (Math.abs(preciseY) < 0.3) { d += preciseY; preciseY = 0 }
      newY += d
    }
    if (newY < b.minY) {
      newY = b.minY
      if (velocityY < 0) velocityY = 0
      if (preciseY < 0) preciseY = 0
    } else if (newY > b.maxY) {
      newY = b.maxY
      if (velocityY > 0) velocityY = 0
      if (preciseY > 0) preciseY = 0
    }

    if (velocityX !== 0) {
      const e = Math.exp(-decay * dt)
      const d = velocityX * (1 - e) / decay
      velocityX *= e
      if (Math.abs(velocityX) < 16) velocityX = 0
      newX += d
    }
    if (preciseX !== 0) {
      const a = 1 - Math.exp(-dt / 0.028)
      let d = preciseX * a
      preciseX -= d
      if (Math.abs(preciseX) < 0.3) { d += preciseX; preciseX = 0 }
      newX += d
    }
    if (newX < b.minX) {
      newX = b.minX
      if (velocityX < 0) velocityX = 0
      if (preciseX < 0) preciseX = 0
    } else if (newX > b.maxX) {
      newX = b.maxX
      if (velocityX > 0) velocityX = 0
      if (preciseX > 0) preciseX = 0
    }

    if (verticalEnabled && newY !== view.contentY) view.contentY = newY
    if (horizontalEnabled && newX !== view.contentX) view.contentX = newX
    expectX = view.contentX
    expectY = view.contentY

    if (velocityX === 0 && velocityY === 0 && preciseX === 0 && preciseY === 0) {
      active = false
      return false
    }
    return true
  }

  onWheel: (event) => {
    // Ctrl/Alt/Meta gestures belong to other handlers (reader zoom, desktop shortcuts), never to scrolling.
    if (event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier)) {
      event.accepted = false
      return
    }
    if (handleWheel(event)) event.accepted = true
  }
}
