// Crystals rise through fog in the theme's colors. A light follows the
// cursor, and the camera leans towards it. One instanced draw for all of
// them, and the stars are one more: cheap enough for any GPU.
import * as THREE from 'three'

// Outside omarchy-ambient (a browser, say) there is no window.ambient.
const ambient = window.ambient ?? { theme: {}, on() {} }
const theme = ambient.theme
const first = (...names) => names.map(name => theme[name]).find(Boolean)
const background = new THREE.Color(first('background') || '#0b0d14')
const palette = ['accent', 'blue', 'magenta', 'cyan', 'bright_blue', 'bright_magenta', 'green']
  .map(name => theme[name]).filter(Boolean)
if (palette.length === 0) palette.push('#7aa2f7', '#bb9af7', '#7dcfff', '#9ece6a')
document.body.style.background = background.getStyle()

const renderer = new THREE.WebGLRenderer({ antialias: false, powerPreference: 'low-power', stencil: false })
document.body.appendChild(renderer.domElement)

const scene = new THREE.Scene()
scene.background = background
scene.fog = new THREE.Fog(background, 9, 30)
const camera = new THREE.PerspectiveCamera(55, 1, 0.1, 80)
camera.position.set(0, 0, 12)

scene.add(new THREE.HemisphereLight(first('bright_foreground', 'foreground') || '#c0caf5', background, 1.1))
const key = new THREE.DirectionalLight('#ffffff', 1.4)
key.position.set(5, 8, 10)
scene.add(key)
const glow = new THREE.PointLight(first('accent', 'blue') || '#7aa2f7', 60, 16, 1.5)
glow.position.set(0, 0, 3)
scene.add(glow)

// ------------------------------------------------------------ crystals
const COUNT = 90
const random = (low, high) => low + Math.random() * (high - low)
const crystals = new THREE.InstancedMesh(
  new THREE.OctahedronGeometry(1, 0),
  new THREE.MeshPhongMaterial({ flatShading: true, shininess: 60, specular: 0x555555 }),
  COUNT,
)
crystals.instanceMatrix.setUsage(THREE.DynamicDrawUsage)
crystals.frustumCulled = false
const colors = palette.map(color => new THREE.Color(color))
const STRIDE = 13
const drift = new Float64Array(COUNT * STRIDE)
for (let i = 0; i < COUNT; i++) {
  const x = random(-16, 16), y = random(-11, 11), z = random(-18, 5)
  const size = random(0.2, 1)
  const o = i * STRIDE
  drift[o] = x
  drift[o + 1] = y
  drift[o + 2] = z
  drift[o + 3] = random(0.12, 0.4)
  drift[o + 4] = random(0, Math.PI * 2)
  drift[o + 5] = random(0, 6)
  drift[o + 6] = random(0, 6)
  drift[o + 7] = random(0, 6)
  drift[o + 8] = random(-0.25, 0.25)
  drift[o + 9] = random(-0.4, 0.4)
  drift[o + 10] = random(-0.25, 0.25)
  drift[o + 11] = size * 0.55
  drift[o + 12] = size * 1.35
  crystals.setColorAt(i, colors[i % colors.length])
}
scene.add(crystals)

// ------------------------------------------------------------ stars
const STARS = 600
const starPositions = new Float32Array(STARS * 3)
for (let i = 0, j = 0; i < STARS; i++, j += 3) {
  starPositions[j] = random(-40, 40)
  starPositions[j + 1] = random(-25, 25)
  starPositions[j + 2] = random(-45, -20)
}
const stars = new THREE.Points(
  new THREE.BufferGeometry().setAttribute('position', new THREE.BufferAttribute(starPositions, 3)),
  new THREE.PointsMaterial({ color: first('foreground') || '#a9b1d6', size: 0.08, transparent: true, opacity: 0.6, fog: false, depthWrite: false }),
)
stars.frustumCulled = false
scene.add(stars)

// ------------------------------------------------------------ the cursor
// The background gets the pointer wherever no window covers it.
const pointer = new THREE.Vector2()
const aim = new THREE.Vector2()
addEventListener('pointermove', event => {
  pointer.set(event.clientX / innerWidth * 2 - 1, -(event.clientY / innerHeight * 2 - 1))
})

// devicePixelRatio is the scale omarchy-ambient chose; it says when it
// changes with a resize event.
function fit() {
  renderer.setPixelRatio(devicePixelRatio)
  renderer.setSize(innerWidth, innerHeight)
  camera.aspect = innerWidth / innerHeight
  camera.updateProjectionMatrix()
}
addEventListener('resize', fit)
fit()

// ------------------------------------------------------------ frames
const cos = Math.cos
const sin = Math.sin
camera.lookAt(0, 0, -4)
let last = performance.now()

renderer.setAnimationLoop(now => {
  // A paused background resumes with a long gap; take it as one short step.
  const dt = Math.min(0.1, (now - last) / 1000)
  last = now
  if (Math.abs(pointer.x - aim.x) + Math.abs(pointer.y - aim.y) > 1e-6) {
    aim.lerp(pointer, 1 - Math.exp(-dt * 1.5))
    camera.position.set(aim.x * 1.8, aim.y * 1.1, 12)
    camera.lookAt(0, 0, -4)
    glow.position.set(aim.x * 10, aim.y * 6, 3)
  }

  const arr = crystals.instanceMatrix.array
  const swayTime = now / 5000
  for (let i = 0, o = 0, base = 0; i < COUNT; i++, o += STRIDE, base += 16) {
    let y = drift[o + 1] + drift[o + 3] * dt
    let x = drift[o]
    if (y > 12) {
      y = -12
      x = random(-16, 16)
      drift[o] = x
    }
    drift[o + 1] = y
    const rx = (drift[o + 5] += drift[o + 8] * dt)
    const ry = (drift[o + 6] += drift[o + 9] * dt)
    const rz = (drift[o + 7] += drift[o + 10] * dt)
    const a = cos(rx), b = sin(rx)
    const cy = cos(ry), dy = sin(ry)
    const e = cos(rz), f = sin(rz)
    const ae = a * e, af = a * f, be = b * e, bf = b * f
    const sxz = drift[o + 11], sy = drift[o + 12]
    arr[base] = (cy * e) * sxz
    arr[base + 1] = (af + be * dy) * sxz
    arr[base + 2] = (bf - ae * dy) * sxz
    arr[base + 3] = 0
    arr[base + 4] = (-cy * f) * sy
    arr[base + 5] = (ae - bf * dy) * sy
    arr[base + 6] = (be + af * dy) * sy
    arr[base + 7] = 0
    arr[base + 8] = dy * sxz
    arr[base + 9] = (-b * cy) * sxz
    arr[base + 10] = (a * cy) * sxz
    arr[base + 11] = 0
    arr[base + 12] = x + sin(swayTime + drift[o + 4]) * 0.4
    arr[base + 13] = y
    arr[base + 14] = drift[o + 2]
    arr[base + 15] = 1
  }
  crystals.instanceMatrix.needsUpdate = true
  stars.rotation.z = now / 400000
  renderer.render(scene, camera)
})
