pragma Singleton
import QtQuick

// One frame ticker shared by every SmoothWheel in the app. A wheel handler registers itself when a scroll
// starts and is dropped again once its motion (momentum and/or touchpad smoothing) has settled, so nothing
// runs while the user is not scrolling.
QtObject {
  id: root

  property var clients: []
  property bool ticking: false

  property FrameAnimation ticker: FrameAnimation {
    running: root.ticking
    onTriggered: root.frameTick()
  }

  function register(client) {
    if (clients.indexOf(client) >= 0) return
    const next = clients.slice()
    next.push(client)
    clients = next
    ticking = true
  }

  function unregister(client) {
    const at = clients.indexOf(client)
    if (at < 0) return
    const next = clients.slice()
    next.splice(at, 1)
    clients = next
    if (next.length === 0) ticking = false
  }

  function frameTick() {
    // frameTime is the actual time since the previous frame, in seconds. Do not use smoothFrameTime
    // here: it is scaled down for smoothing and would stretch the momentum over far more time.
    const dt = Math.max(0.001, Math.min(0.05, ticker.frameTime))
    const list = clients.slice()
    const keep = []
    for (let i = 0; i < list.length; ++i) {
      const c = list[i]
      if (c && c.step && c.step(dt)) keep.push(c)
    }
    clients = keep
    if (keep.length === 0) ticking = false
  }
}
