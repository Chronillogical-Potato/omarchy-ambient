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

const renderer = new THREE.WebGLRenderer({ antialias: false, powerPreference: 'low-power' })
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
const drift = []
for (let i = 0; i < COUNT; i++) {
  drift.push({
    x: random(-16, 16), y: random(-11, 11), z: random(-18, 5),
    size: random(0.2, 1), rise: random(0.12, 0.4), sway: random(0, Math.PI * 2),
    rotation: new THREE.Euler(random(0, 6), random(0, 6), random(0, 6)),
    spin: new THREE.Vector3(random(-0.25, 0.25), random(-0.4, 0.4), random(-0.25, 0.25)),
  })
  crystals.setColorAt(i, new THREE.Color(palette[i % palette.length]))
}
scene.add(crystals)

// ------------------------------------------------------------ stars
const STARS = 600
const starPositions = new Float32Array(STARS * 3)
for (let i = 0; i < STARS; i++) starPositions.set([random(-40, 40), random(-25, 25), random(-45, -20)], i * 3)
const stars = new THREE.Points(
  new THREE.BufferGeometry().setAttribute('position', new THREE.BufferAttribute(starPositions, 3)),
  new THREE.PointsMaterial({ color: first('foreground') || '#a9b1d6', size: 0.08, transparent: true, opacity: 0.6, fog: false, depthWrite: false }),
)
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
const matrix = new THREE.Matrix4()
const quaternion = new THREE.Quaternion()
const position = new THREE.Vector3()
const scale = new THREE.Vector3()
let last = performance.now()

renderer.setAnimationLoop(now => {
  // A paused background resumes with a long gap; take it as one short step.
  const dt = Math.min(0.1, (now - last) / 1000)
  last = now
  aim.lerp(pointer, 1 - Math.exp(-dt * 1.5))
  camera.position.set(aim.x * 1.8, aim.y * 1.1, 12)
  camera.lookAt(0, 0, -4)
  glow.position.set(aim.x * 10, aim.y * 6, 3)

  for (let i = 0; i < COUNT; i++) {
    const c = drift[i]
    c.y += c.rise * dt
    if (c.y > 12) { c.y = -12; c.x = random(-16, 16) }
    c.rotation.x += c.spin.x * dt
    c.rotation.y += c.spin.y * dt
    c.rotation.z += c.spin.z * dt
    quaternion.setFromEuler(c.rotation)
    position.set(c.x + Math.sin(now / 5000 + c.sway) * 0.4, c.y, c.z)
    scale.set(c.size * 0.55, c.size * 1.35, c.size * 0.55)
    crystals.setMatrixAt(i, matrix.compose(position, quaternion, scale))
  }
  crystals.instanceMatrix.needsUpdate = true
  stars.rotation.z = now / 400000
  renderer.render(scene, camera)
})
