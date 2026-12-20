// The runtime omarchy-ambient puts in front of every HTML scene, before the
// page's own scripts run. The host prepends `const config = {...}`.
//
// It keeps a scene within the same budget as the GPU scenes:
//
// - requestAnimationFrame runs at most at the frame rate limit (fps= in the
//   source, the carousel's + and -, 20 fps on battery). Frames that are not
//   due never wake the page: it sleeps on a timer until one vsync before the
//   next one.
// - devicePixelRatio is the scale the scene draws at. resolution=auto keeps
//   a 4K screen to about the pixels of a 1080p one and lowers the scale while
//   the scene can't hold its frame rate, raising it again when it has room;
//   auto+N and auto-N set it by hand, in steps of a factor of the square root
//   of 2. Canvas and WebGL scenes that size themselves by devicePixelRatio,
//   as Three.js does, draw fewer pixels and the compositor scales them up.
// - window.ambient tells the scene what it runs as and hands it the theme's
//   colors. See docs/creating-sources.md.
(() => {
  'use strict'
  const nativeRAF = window.requestAnimationFrame.bind(window)
  const nativeDPR = window.devicePixelRatio || 1
  const post = message => {
    try { window.webkit.messageHandlers.ambient.postMessage(JSON.stringify(message)) } catch (_) {}
  }

  // ------------------------------------------------------------ frame rate
  let hostCap = config.fps // 0: no limit, the display's own rate
  let onBattery = config.onBattery
  let powerSaver = !!config.powerSaver
  let hostResting = !!config.resting
  let paused = !!config.paused
  const restFpsAC = config.restFps > 0 ? config.restFps : 0
  const restFpsBattery = config.restBatteryFps > 0 ? config.restBatteryFps : 6
  const IDLE_REST_MS = 8000
  let idleResting = config.placement === 'background' && restFpsAC > 0
  const isResting = () => hostResting || idleResting
  const effectiveCap = () => {
    let c = hostCap
    if (idleResting && restFpsAC > 0) {
      const rest = onBattery ? restFpsBattery : restFpsAC
      c = c > 0 ? Math.min(c, rest) : rest
    }
    return c
  }
  let cap = effectiveCap()
  // The display's own rate, from the supervisor: a scene too heavy for it
  // gets its frames late, so they can't tell it.
  const vsync = 1000 / (config.refresh > 0 ? config.refresh : 60)
  let last = -Infinity
  // Double-buffered callback maps avoid per-frame Map allocation and GC churn.
  let queue = new Map()
  let spare = new Map()
  let nextId = 1
  let pending = false
  let timer = 0
  let idleTimer = 0

  const due = () => (cap > 0 ? last + 1000 / cap : 0)
  const wakeRaf = () => { timer = 0; nativeRAF(flush) }

  function schedule() {
    if (paused || pending || queue.size === 0) return
    pending = true
    // Wake half a vsync early: the frame asked for then comes on the vsync
    // it is due, without waking for the one before.
    const wait = due() - performance.now() - vsync / 2
    if (wait > 1) timer = setTimeout(wakeRaf, wait)
    else nativeRAF(flush)
  }

  function flush(now) {
    pending = false
    if (paused || queue.size === 0) return
    if (cap > 0) {
      const interval = 1000 / cap
      // Not due before half a vsync ahead of its time; sleep via timer when
      // more than a frame remains instead of spinning on every vsync.
      if (now < last + interval - vsync / 2) {
        pending = true
        const remaining = last + interval - now - vsync / 2
        if (remaining > 1) timer = setTimeout(wakeRaf, remaining)
        else nativeRAF(flush)
        return
      }
      last = now - last > 2 * interval ? now : Math.max(last + interval, now - vsync)
    } else last = now
    const callbacks = queue
    queue = spare
    spare = callbacks
    try {
      for (const callback of callbacks.values()) {
        try { callback(now) } catch (error) { setTimeout(() => { throw error }) }
      }
    } finally {
      callbacks.clear()
    }
    meter.frame(now)
    schedule()
  }

  window.requestAnimationFrame = callback => {
    const id = nextId++
    queue.set(id, callback)
    schedule()
    return id
  }
  window.cancelAnimationFrame = id => {
    queue.delete(id)
    if (queue.size === 0 && timer) { clearTimeout(timer); timer = 0; pending = false }
  }

  // ------------------------------------------------------------ resolution
  const LOWEST = -4 // a quarter of the scale it may reach
  // About the pixels of a 1080p screen on AC, and 900p on battery or
  // power-saver: more than that costs power and shows little on a background.
  const PIXEL_BUDGET_AC = 1920 * 1080
  const PIXEL_BUDGET_LOW = 1600 * 900
  let hostPixelBudget = config.pixelBudget > 0 ? config.pixelBudget : 0
  const pixelBudget = () => {
    const powerCap = onBattery || powerSaver ? PIXEL_BUDGET_LOW : PIXEL_BUDGET_AC
    return hostPixelBudget > 0 ? Math.min(hostPixelBudget, powerCap) : powerCap
  }
  const physical = () => Math.max(1, innerWidth * innerHeight * nativeDPR * nativeDPR)
  const base = () => Math.min(1, Math.sqrt(pixelBudget() / physical()))
  // auto+N and auto-N move the finest level the scene may reach; the meter
  // works below it, down to four steps under, and starts where it last
  // settled. A bare number fixes the level.
  const ceiling = config.resolution.steps
  const floor = ceiling + LOWEST
  let level = config.resolution.auto ? Math.max(floor, Math.min(ceiling, ceiling + config.learnedLevel)) : ceiling
  const factor = () => Math.min(1, base() * Math.pow(2, level / 2))
  let ratio = nativeDPR * factor()
  Object.defineProperty(window, 'devicePixelRatio', { get: () => ratio, configurable: true })

  function rescale() {
    const next = nativeDPR * factor()
    if (Math.abs(next - ratio) < 1e-6) return
    ratio = next
    events.dispatchEvent(new CustomEvent('scale', { detail: ratio }))
    window.dispatchEvent(new Event('resize'))
  }

  // ------------------------------------------------------------ the meter
  // Counts the frames the scene asks for, two seconds at a time. Only spans
  // when it kept asking count: a scene that rests isn't struggling.
  const meter = {
    frames: 0, since: 0, fps: 0, slow: 0, steady: 0, probeAfter: 30, sent: 0,
    frame(now) {
      if (!this.since) this.since = now
      if (now - this.since > 4000) { this.frames = 0; this.since = now; return } // resumed after a pause
      this.frames++
      if (now - this.since >= 2000) {
        this.fps = this.frames * 1000 / (now - this.since)
        this.frames = 0
        this.since = now
        this.judge()
      }
    },
    judge() {
      const throttled = isResting() || powerSaver || onBattery
      const target = cap > 0 ? Math.min(cap, 1000 / vsync) : 1000 / vsync
      if (config.resolution.auto) {
        if (this.fps < target * 0.8) {
          this.steady = 0
          if (++this.slow >= 3 && level > floor) { level--; this.slow = 0; this.probeAfter = Math.min(this.probeAfter * 2, 300); this.learn() }
        } else {
          this.slow = 0
          // Room to spare for a minute: try one step finer, waiting longer
          // each time that step turned out too much.
          if (!throttled && this.fps >= target * 0.95 && level < ceiling && ++this.steady * 2 >= this.probeAfter) { level++; this.steady = 0; this.learn() }
        }
      }
      if (!throttled && cap === 0 && Math.abs(this.fps - this.sent) >= 2) { this.sent = Math.round(this.fps); post({ learned: { fps: this.sent } }) }
      overlay.update()
    },
    learn() {
      rescale()
      if (!(isResting() || powerSaver || onBattery)) post({ learned: { level: level - ceiling } })
    },
  }

  // ------------------------------------------------------------ fps counter
  const overlay = {
    node: null, shown: false,
    show(on) {
      this.shown = on
      if (!on) { this.node?.remove(); this.node = null; return }
      if (!this.node) {
        this.node = document.createElement('div')
        this.node.style.cssText = 'position:fixed;left:12px;bottom:10px;z-index:2147483647;pointer-events:none;' +
          'font:bold 12px/1.4 monospace;padding:3px 8px;border-radius:4px;' +
          'color:#eeeeee;background:rgba(8,10,14,0.82);border:1px solid rgba(255,255,255,0.18)'
        ;(document.body || document.documentElement).appendChild(this.node)
      }
      this.update()
    },
    update() {
      if (!this.node) return
      const fpsLabel = meter.fps > 0 ? Math.round(meter.fps) : '--'
      const hint = config.vibes && config.placement === 'screensaver' ? ' · Esc pause · Q exit' : ''
      this.node.textContent = `FPS ${fpsLabel} · limit ${cap > 0 ? cap : 'auto'}${onBattery && config.batteryMode === '20fps' ? ' on battery' : ''} · scale ${factor().toFixed(2)}${hint}`
    },
  }

  // ------------------------------------------------------------ the API
  const events = new EventTarget()
  window.ambient = Object.freeze({
    version: 1,
    source: config.source,
    placement: config.placement,
    output: config.output,
    settings: Object.freeze({ ...config.settings }),
    theme: Object.freeze({ ...config.theme }),
    get fps() { return cap },
    get onBattery() { return onBattery },
    get scale() { return factor() },
    get measuredFps() { return meter.fps },
    on(type, listener) { events.addEventListener(type, event => listener(event.detail)) },
  })

  function applyCap() {
    const next = effectiveCap()
    if (next === cap) return
    cap = next
    meter.frames = 0
    meter.since = 0
    if (timer) { clearTimeout(timer); timer = 0; pending = false }
    schedule()
    events.dispatchEvent(new CustomEvent('fps', { detail: cap }))
    overlay.update()
  }

  let lastX = null
  let lastY = null

  function resetIdleTimer() {
    if (config.placement !== 'background' || !(restFpsAC > 0)) return
    if (idleTimer) { clearTimeout(idleTimer); idleTimer = 0 }
    if (idleResting) {
      idleResting = false
      applyCap()
    }
    idleTimer = setTimeout(() => {
      idleTimer = 0
      if (!idleResting) {
        idleResting = true
        applyCap()
      }
    }, IDLE_REST_MS)
  }

  function enterIdleRest() {
    if (config.placement !== 'background' || !(restFpsAC > 0)) return
    if (idleTimer) { clearTimeout(idleTimer); idleTimer = 0 }
    idleResting = true
    applyCap()
  }

  function onPointerMove(event) {
    // GTK 3 synthesizes a pointermove from wl_pointer.enter when the layer
    // surface maps under a stationary cursor: record that starting point and
    // wake only once real pointer motion (>= 2 px Manhattan) occurs.
    if (Number.isFinite(event.clientX) && Number.isFinite(event.clientY)) {
      if (lastX === null || lastY === null) {
        lastX = event.clientX
        lastY = event.clientY
        return
      }
      if (Math.abs(event.clientX - lastX) + Math.abs(event.clientY - lastY) < 2) return
      lastX = event.clientX
      lastY = event.clientY
    }
    resetIdleTimer()
  }

  function onPointerLeave(event) {
    // pointerleave does not bubble to window; capture catches root/document
    // exits while ignoring transitions between inner elements of the scene.
    if (event?.target && event.target !== window && event.target !== document && event.target !== document.documentElement) return
    lastX = null
    lastY = null
    enterIdleRest()
  }

  // What the host says: the battery, power profile, rest/pause state, budget, limit, counter.
  window.__ambientHost = message => {
    let budgetChanged = false
    if ('resting' in message) {
      hostResting = !!message.resting
    }
    if ('paused' in message && !!message.paused !== paused) {
      paused = !!message.paused
      meter.frames = 0
      meter.since = 0
      if (paused) {
        if (timer) { clearTimeout(timer); timer = 0; pending = false }
      } else {
        schedule()
      }
    }
    if ('fps' in message && message.fps !== hostCap) {
      hostCap = message.fps
      applyCap()
    }
    if ('onBattery' in message && message.onBattery !== onBattery) {
      onBattery = message.onBattery
      budgetChanged = true
      applyCap()
      events.dispatchEvent(new CustomEvent('power', { detail: { onBattery } }))
    }
    if ('powerSaver' in message && !!message.powerSaver !== powerSaver) {
      powerSaver = !!message.powerSaver
      budgetChanged = true
    }
    if ('pixelBudget' in message && message.pixelBudget > 0 && message.pixelBudget !== hostPixelBudget) {
      hostPixelBudget = message.pixelBudget
      budgetChanged = true
    }
    if (budgetChanged) rescale()
    if ('counter' in message) overlay.show(message.counter)
    if (config.vibes && message.theme && typeof message.theme === 'object') {
      const rootStyle = document.documentElement?.style
      if (rootStyle) {
        for (const [k, v] of Object.entries(message.theme)) {
          if (typeof v === 'string') rootStyle.setProperty(`--${k}`, v)
        }
      }
      try { window.dispatchEvent(new CustomEvent('vibes:palette', { detail: message.theme })) } catch (_) {}
      try { window.postMessage({ type: 'vibes:palette', palette: message.theme }, '*') } catch (_) {}
    }
    overlay.update()
  }

  if (config.vibes) {
    // Guard AudioContext.resume() against missing GStreamer sinks (autoaudiosink):
    // if resume() rejects once, short-circuit future calls instead of stalling FPS
    // or spamming InvalidStateError on every key-repeat event.
    const AudioCtx = window.AudioContext || window.webkitAudioContext
    if (AudioCtx && AudioCtx.prototype && typeof AudioCtx.prototype.resume === 'function') {
      const origResume = AudioCtx.prototype.resume
      let audioDead = !config.audioAvailable
      AudioCtx.prototype.resume = function () {
        if (audioDead) return Promise.resolve()
        try {
          return Promise.resolve(origResume.call(this)).catch(() => { audioDead = true })
        } catch (_) {
          audioDead = true
          return Promise.resolve()
        }
      }
    }
    // Seed CSS custom properties from the desktop palette before page paint.
    const seedPalette = () => {
      const rootStyle = document.documentElement?.style
      if (!rootStyle || !config.theme) return
      for (const [k, v] of Object.entries(config.theme)) {
        if (typeof v === 'string') rootStyle.setProperty(`--${k}`, v)
      }
    }
    seedPalette()
    if (config.placement === 'screensaver') {
      let audioUnlocked = false
      const bootAt = performance.now()
      let titleOriginX = null
      let titleOriginY = null
      const unlockAudio = () => {
        if (audioUnlocked) return
        audioUnlocked = true
        post({ audio: true })
      }
      addEventListener('message', event => {
        if (event?.data && event.data.type === 'vibes:leave') post({ quit: true })
      })
      addEventListener('DOMContentLoaded', () => {
        // Stock Game Vibes games hide `.leave` when history.length <= 1; reveal
        // it in screensaver mode so the pause overlay clearly shows Q to exit.
        for (const el of document.querySelectorAll('.leave')) {
          el.hidden = false
          el.innerHTML = 'Press <span class="key">Q</span> to exit'
          el.style.pointerEvents = 'auto'
          el.style.cursor = 'pointer'
          el.addEventListener('click', () => post({ quit: true }))
        }
        // Always show a subtle exit hint pill when the FPS counter is off.
        if (!config.counter && !document.querySelector('#attractPill')) {
          const pill = document.createElement('div')
          pill.style.cssText = 'position:fixed;left:12px;bottom:10px;z-index:2147483646;pointer-events:none;' +
            'font:bold 12px/1.4 monospace;padding:3px 8px;border-radius:4px;' +
            'color:#eeeeee;background:rgba(8,10,14,0.72);border:1px solid rgba(255,255,255,0.16)'
          pill.textContent = 'Esc pause · Q exit'
          ;(document.body || document.documentElement).appendChild(pill)
        }
      }, { once: true })
      addEventListener('keydown', event => {
        const code = event.code || ''
        if (code === 'Space' || code === 'Enter') {
          unlockAudio()
          return
        }
        if (code === 'KeyQ' && !event.ctrlKey && !event.metaKey && !event.altKey) {
          event.preventDefault()
          post({ quit: true })
          return
        }
        // Standard Omarchy Game Vibes overlays (#title / #over): Esc exits.
        const onTitle = !!document.querySelector('#title.show')
        const onOver = !!document.querySelector('#over.show')
        if ((onTitle || onOver) && code === 'Escape') {
          event.preventDefault()
          post({ quit: true })
        }
      }, true)
      addEventListener('pointerdown', () => unlockAudio(), true)
      addEventListener('pointermove', event => {
        if (audioUnlocked || performance.now() - bootAt < 600) return
        // Only dismiss on pointer motion for standard Game Vibes title screens;
        // Arcade screensavers with #attractPill handle dismissal via /__exit.
        if (!document.querySelector('#title.show') || document.querySelector('#attractPill')) return
        if (!Number.isFinite(event.clientX) || !Number.isFinite(event.clientY)) return
        if (titleOriginX === null) { titleOriginX = event.clientX; titleOriginY = event.clientY; return }
        if (Math.hypot(event.clientX - titleOriginX, event.clientY - titleOriginY) >= 24) post({ quit: true })
      }, { passive: true })
    }
  }

  if (config.placement === 'background' && restFpsAC > 0) {
    addEventListener('pointermove', onPointerMove, { passive: true })
    addEventListener('pointerleave', onPointerLeave, { capture: true, passive: true })
    addEventListener('blur', enterIdleRest, { passive: true })
  }

  // A background is not a page to use: nothing to select, scroll or follow.
  let readySent = false
  const notifyReady = () => {
    if (readySent) return
    readySent = true
    if (config.counter) overlay.show(true)
    post({ ready: true })
  }
  if (document.readyState === 'interactive' || document.readyState === 'complete') {
    notifyReady()
  } else {
    addEventListener('DOMContentLoaded', notifyReady, { once: true })
  }
  addEventListener('error', event => post({ error: String(event.message || event.error) }))
  addEventListener('unhandledrejection', event => post({ error: String(event.reason) }))
})()
