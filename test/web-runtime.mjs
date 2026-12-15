// The runtime HTML scenes get, on a simulated clock: a display that ticks at
// a set rate, timers, and the page asking for frames. Prints one line per
// check, as the shell tests do, and exits 1 when any fails.
import { readFileSync } from 'node:fs'

const source = readFileSync(new URL('../web/runtime.js', import.meta.url), 'utf8')
let failures = 0
const check = (name, ok, detail = '') => {
  console.log(`${ok ? 'ok  ' : 'FAIL'} ${name}${ok || !detail ? '' : `: ${detail}`}`)
  if (!ok) failures++
}

// One page on its own clock. `display` is the screen's rate; `slow` makes
// every frame take that many vsyncs, as a scene too heavy for it would.
function page({ fps = 0, placement = 'background', resolution = { auto: true, steps: 0 }, learnedLevel = 0, dpr = 1, width = 1920, height = 1080,
  display = 60, onBattery = false, powerSaver = false, batteryMode = '20fps', restFps = 0, restBatteryFps = 6,
  resting = false, paused = false, pixelBudget = 0 } = {}) {
  let now = 0
  const vsync = 1000 / display
  let nativeQueue = []
  let timers = []
  let timerId = 0
  let wakes = 0
  const posted = []
  const listeners = {}
  const window = {
    devicePixelRatio: dpr, innerWidth: width, innerHeight: height,
    requestAnimationFrame: callback => { nativeQueue.push(callback); return nativeQueue.length },
    cancelAnimationFrame: () => {},
    addEventListener: (type, listener) => { (listeners[type] ??= []).push(listener) },
    dispatchEvent: event => { for (const listener of listeners[event.type] ?? []) listener(event) },
    webkit: { messageHandlers: { ambient: { postMessage: text => posted.push(JSON.parse(text)) } } },
  }
  const sandbox = {
    window, performance: { now: () => now }, document: {},
    setTimeout: (callback, delay = 0) => { const id = ++timerId; timers.push({ id, at: now + delay, callback }); return id },
    clearTimeout: id => { timers = timers.filter(t => t.id !== id) },
    EventTarget, CustomEvent: class extends Event { constructor(type, init) { super(type); this.detail = init?.detail } }, Event,
  }
  const config = { source: 'test', placement, output: 'eDP-1', settings: {}, theme: {}, fps, onBattery,
    powerSaver, resting, paused, restFps, restBatteryFps, pixelBudget, refresh: display,
    batteryMode, resolution, learnedLevel, counter: false }
  const run = new Function(...Object.keys(sandbox), 'innerWidth', 'innerHeight', 'addEventListener', 'config',
    `${source}`)
  run(...Object.values(sandbox), width, height, window.addEventListener, config)

  let slowness = 1
  let sinceFrame = 0
  return {
    window, posted,
    get now() { return now },
    set slow(n) { slowness = n },
    // The page draws every frame it gets, as Three.js's animation loop does.
    animate() { const loop = () => { this.frames++; window.requestAnimationFrame(loop) }; window.requestAnimationFrame(loop) },
    frames: 0,
    get wakes() { return wakes },
    run(ms) {
      const end = now + ms
      while (now < end) {
        now += vsync
        for (const timer of timers.filter(t => t.at <= now)) { timers.splice(timers.indexOf(timer), 1); timer.callback() }
        if (++sinceFrame < slowness) continue
        sinceFrame = 0
        const due = nativeQueue
        nativeQueue = []
        if (due.length) wakes++
        for (const callback of due) callback(now)
      }
    },
  }
}

const rate = (p, ms) => { const before = p.frames; p.run(ms); return p.frames * 1000 / ms - before * 1000 / ms }

{
  const p = page({ fps: 0 })
  p.animate()
  const fps = rate(p, 4000)
  check('without a limit the scene gets every vsync', Math.abs(fps - 60) < 1, `${fps}`)
}
{
  const p = page({ fps: 30 })
  p.animate()
  p.run(1000)
  const before = p.wakes
  const fps = rate(p, 4000)
  check('a limit of 30 on a 60 Hz display gives 30 fps', Math.abs(fps - 30) < 1, `${fps}`)
  check('frames that are not due never wake the page', p.wakes - before <= 30 * 4 + 2, `${p.wakes - before} wakes`)
}
{
  const p = page({ fps: 20, display: 144 })
  p.animate()
  p.run(1000)
  const before = p.wakes
  const fps = rate(p, 5000)
  check('a limit the display rate does not divide still averages out', Math.abs(fps - 20) < 1, `${fps}`)
  check('a 20 fps scene on a 144 Hz display sleeps between frames', (p.wakes - before) / 5 < 25, `${(p.wakes - before) / 5} wakes a second`)
}
{
  const p = page({ fps: 0 })
  p.animate()
  p.run(1000)
  p.window.__ambientHost({ fps: 20, onBattery: true })
  p.run(500)
  check('unplugging takes the limit down at once', Math.abs(rate(p, 3000) - 20) < 1)
  p.window.__ambientHost({ fps: 0, onBattery: false })
  p.run(500)
  check('plugging in gives it back', Math.abs(rate(p, 3000) - 60) < 1)
}
{
  const p = page({ dpr: 1 })
  check('a 1080p screen draws at its own scale', p.window.devicePixelRatio === 1, `${p.window.devicePixelRatio}`)
  const hidpi = page({ dpr: 2, width: 1920, height: 1080 })
  check('a 4K screen is kept to about the pixels of 1440p', Math.abs(hidpi.window.devicePixelRatio - 2 * Math.sqrt(2560 * 1440 / (3840 * 2160))) < 1e-9,
    `${hidpi.window.devicePixelRatio}`)
  const lower = page({ dpr: 1, resolution: { auto: true, steps: -2 } })
  check('auto-2 draws at half the scale', lower.window.devicePixelRatio === 0.5, `${lower.window.devicePixelRatio}`)
  const higher = page({ dpr: 1, resolution: { auto: true, steps: 2 } })
  check('steps never go finer than the screen', higher.window.devicePixelRatio === 1, `${higher.window.devicePixelRatio}`)
  const learned = page({ dpr: 1, learnedLevel: -1 })
  check('auto starts where it last settled', Math.abs(learned.window.devicePixelRatio - Math.SQRT1_2) < 1e-9, `${learned.window.devicePixelRatio}`)
  const fixed = page({ dpr: 1, resolution: { auto: false, steps: -2 }, learnedLevel: -3 })
  check('a fixed level ignores what was learned', fixed.window.devicePixelRatio === 0.5, `${fixed.window.devicePixelRatio}`)
}
{
  const p = page({ fps: 0 })
  let resized = 0
  p.window.addEventListener('resize', () => resized++)
  p.animate()
  p.run(2000)
  p.slow = 3 // 20 fps where it could have 60
  p.run(7000)
  check('a scene that can not hold its rate draws at a lower scale', p.window.devicePixelRatio < 1, `${p.window.devicePixelRatio}`)
  check('and is told with a resize event', resized >= 1)
  check('and the host learns the level', p.posted.some(m => m.learned?.level === -1), JSON.stringify(p.posted))
  p.slow = 1
  p.run(70000)
  check('with room to spare for a while it climbs back', p.window.devicePixelRatio === 1, `${p.window.devicePixelRatio}`)
}
{
  const p = page({ fps: 0, resolution: { auto: false, steps: 0 } })
  p.animate()
  p.slow = 3
  p.run(10000)
  check('a fixed level stays put however slow the scene is', p.window.devicePixelRatio === 1)
}
{
  const p = page({ fps: 0 })
  p.animate()
  p.run(5000)
  check('auto tells the host the rate it reaches', p.posted.some(m => m.learned?.fps === 60), JSON.stringify(p.posted))
  const stillPage = page({ fps: 0 })
  stillPage.run(5000)
  check('a scene that asks for no frames is never woken', stillPage.wakes === 0)
}
{
  const p = page({ fps: 30 })
  p.animate()
  p.run(1000)
  p.window.__ambientHost({ paused: true })
  const framesAtPause = p.frames
  p.run(3000)
  check('paused stops animation frames completely', p.frames === framesAtPause, `${p.frames - framesAtPause} frames`)
  p.window.__ambientHost({ paused: false })
  p.run(500)
  check('unpausing resumes immediately', Math.abs(rate(p, 2000) - 30) < 1)
}
const pointerMove = (clientX, clientY) => Object.assign(new Event('pointermove'), { clientX, clientY })
{
  const p = page({ fps: 30, restFps: 10, restBatteryFps: 6 })
  p.animate()
  check('background boots directly in restFps on AC without an 8 s active burst', Math.abs(rate(p, 3000) - 10) < 1)
  p.window.dispatchEvent(pointerMove(400, 300))
  p.run(500)
  check('initial synthetic pointermove on surface map does not wake from rest', Math.abs(rate(p, 2000) - 10) < 1)
  p.window.dispatchEvent(pointerMove(401, 300))
  p.run(500)
  check('sub-2px pointer jitter does not wake from rest', Math.abs(rate(p, 2000) - 10) < 1)
  p.window.dispatchEvent(pointerMove(402, 300))
  p.run(500)
  check('real pointer motion (>= 2 px) wakes immediately to active limit', Math.abs(rate(p, 2000) - 30) < 1)
  p.run(6000) // past 8 s without pointermove
  check('8 s without pointer motion drops back to restFps on AC', Math.abs(rate(p, 3000) - 10) < 1)
  p.window.dispatchEvent(pointerMove(405, 300))
  p.run(500)
  check('real pointer motion after idle timeout wakes immediately', Math.abs(rate(p, 2000) - 30) < 1)

  const innerLeave = new Event('pointerleave')
  Object.defineProperty(innerLeave, 'target', { value: { tagName: 'CANVAS' } })
  p.window.dispatchEvent(innerLeave)
  p.run(300)
  check('pointerleave from an inner element does not put the scene to rest', Math.abs(rate(p, 1500) - 30) < 1)

  p.window.dispatchEvent(new Event('pointerleave'))
  p.run(300)
  check('pointerleave drops immediately to restFps without waiting 8 s', Math.abs(rate(p, 2000) - 10) < 1)
  p.window.dispatchEvent(pointerMove(900, 600))
  p.run(500)
  check('first pointermove on re-entry after pointerleave records coords without waking', Math.abs(rate(p, 2000) - 10) < 1)
  p.window.dispatchEvent(pointerMove(901, 601))
  p.run(500)
  check('real pointer motion after re-entry wakes to active limit', Math.abs(rate(p, 2000) - 30) < 1)

  p.window.dispatchEvent(new Event('blur'))
  p.run(300)
  check('blur drops immediately to restFps', Math.abs(rate(p, 2000) - 10) < 1)

  p.window.dispatchEvent(pointerMove(905, 601))
  p.run(500)
  p.window.__ambientHost({ onBattery: true, fps: 20 })
  p.run(9000)
  check('8 s idle rest on battery drops to restBatteryFps', Math.abs(rate(p, 3000) - 6) < 1)
}
{
  const batBoot = page({ fps: 20, onBattery: true, restFps: 10, restBatteryFps: 6 })
  batBoot.animate()
  check('background on battery boots directly in restBatteryFps', Math.abs(rate(batBoot, 3000) - 6) < 1)
  const saver = page({ placement: 'screensaver', fps: 30, restFps: 10 })
  saver.animate()
  check('screensaver placement starts active even if restFps is non-zero', Math.abs(rate(saver, 2000) - 30) < 1)
  const preview = page({ placement: 'background', fps: 30, restFps: 0 })
  preview.animate()
  check('preview / restFps=0 starts active at its configured limit', Math.abs(rate(preview, 2000) - 30) < 1)
  const lowExplicit = page({ placement: 'background', fps: 5, restFps: 10 })
  lowExplicit.animate()
  check('explicit fps lower than restFps is never raised by boot rest', Math.abs(rate(lowExplicit, 3000) - 5) < 1)
}
{
  const p = page({ dpr: 2, width: 1920, height: 1080 })
  p.window.__ambientHost({ pixelBudget: 1280 * 720 })
  check('coarse pixelBudget rescales devicePixelRatio',
    Math.abs(p.window.devicePixelRatio - 2 * Math.sqrt((1280 * 720) / (3840 * 2160))) < 1e-9,
    `${p.window.devicePixelRatio}`)
  p.window.__ambientHost({ powerSaver: true, pixelBudget: 2560 * 1440 })
  check('powerSaver caps pixelBudget at 1080p',
    Math.abs(p.window.devicePixelRatio - 2 * Math.sqrt((1920 * 1080) / (3840 * 2160))) < 1e-9,
    `${p.window.devicePixelRatio}`)
}
{
  const p = page({ fps: 0, learnedLevel: -1, resting: true })
  p.animate()
  p.run(70000)
  check('resting suppresses upward level probing and learned posts',
    p.window.devicePixelRatio < 1 && !p.posted.some(m => m.learned), JSON.stringify(p.posted))
}

process.exit(failures ? 1 : 0)
