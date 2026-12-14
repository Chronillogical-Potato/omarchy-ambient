// A field of points rolling in waves, in the theme's colors, with ripples
// running out from wherever the cursor moves. The waves are computed on the
// GPU: each frame sends two numbers and draws once.
import * as THREE from 'three'

// Outside omarchy-ambient (a browser, say) there is no window.ambient.
const ambient = window.ambient ?? { theme: {}, on() {} }
const theme = ambient.theme
const first = (...names) => names.map(name => theme[name]).find(Boolean)
const background = new THREE.Color(first('background') || '#0b0d14')
document.body.style.background = background.getStyle()

const renderer = new THREE.WebGLRenderer({ antialias: false, depth: false, stencil: false, powerPreference: 'low-power' })
document.body.appendChild(renderer.domElement)

const scene = new THREE.Scene()
const low = new THREE.Color(first('blue', 'accent') || '#7aa2f7')
const high = new THREE.Color(first('bright_magenta', 'magenta') || '#bb9af7')
// The sky: the theme's background, glowing faintly towards the horizon. A
// gradient a pixel wide, stretched behind everything.
const sky = document.createElement('canvas')
sky.width = 1
sky.height = 256
const paint = sky.getContext('2d')
const gradient = paint.createLinearGradient(0, 0, 0, 256)
gradient.addColorStop(0, background.getStyle())
gradient.addColorStop(0.3, background.clone().lerp(high, 0.1).getStyle())
gradient.addColorStop(0.38, background.clone().lerp(low, 0.22).getStyle())
gradient.addColorStop(0.75, background.getStyle())
paint.fillStyle = gradient
paint.fillRect(0, 0, 1, 256)
scene.background = new THREE.CanvasTexture(sky)
scene.background.colorSpace = THREE.SRGBColorSpace
const camera = new THREE.PerspectiveCamera(50, 1, 0.1, 100)

// ------------------------------------------------------------ the field
const COLUMNS = 200
const ROWS = 120
const positions = new Float32Array(COLUMNS * ROWS * 3)
for (let row = 0; row < ROWS; row++) {
  for (let column = 0; column < COLUMNS; column++) {
    const i = (row * COLUMNS + column) * 3
    positions[i] = (column / (COLUMNS - 1) - 0.5) * 44
    positions[i + 2] = 6 - row / (ROWS - 1) * 46
  }
}

const uniforms = {
  time: { value: 0 },
  pointer: { value: new THREE.Vector2(0, -6) },
  pulse: { value: 0 },
  size: { value: 1 },
  low: { value: low },
  high: { value: high },
}

const field = new THREE.Points(
  new THREE.BufferGeometry().setAttribute('position', new THREE.BufferAttribute(positions, 3)),
  new THREE.ShaderMaterial({
    uniforms,
    transparent: true,
    depthWrite: false,
    blending: THREE.AdditiveBlending,
    vertexShader: /* glsl */ `
      uniform float time, pulse, size;
      uniform vec2 pointer;
      varying float height, distance_;
      void main() {
        vec3 p = position;
        float h = sin(p.x * 0.32 + time * 0.55) * 0.55
                + sin(p.z * 0.22 - time * 0.40) * 0.75
                + sin((p.x + p.z) * 0.13 + time * 0.25) * 0.5;
        float d = distance(p.xz, pointer);
        h += pulse * sin(d * 1.5 - time * 3.5) * exp(-d * 0.22) * 1.3;
        p.y = h;
        height = h;
        vec4 view = modelViewMatrix * vec4(p, 1.0);
        distance_ = -view.z;
        gl_PointSize = size * 34.0 / distance_;
        gl_Position = projectionMatrix * view;
      }`,
    fragmentShader: /* glsl */ `
      uniform vec3 low, high;
      varying float height, distance_;
      void main() {
        vec2 c = gl_PointCoord - 0.5;
        float r = dot(c, c);
        float far = smoothstep(6.0, 44.0, distance_);
        vec3 color = mix(low, high, smoothstep(-1.4, 1.9, height)) * (0.55 + 0.45 * smoothstep(-1.0, 2.0, height));
        float glow = smoothstep(0.25, 0.0, r);
        gl_FragColor = vec4(color, glow * glow * (1.0 - far));
        #include <colorspace_fragment>
      }`,
  }),
)
scene.add(field)

// ------------------------------------------------------------ the cursor
// The background gets the pointer wherever no window covers it. Moving it
// starts ripples where it points on the field; they fade once it rests.
const ground = new THREE.Plane(new THREE.Vector3(0, 1, 0), 0)
const ray = new THREE.Raycaster()
const screen = new THREE.Vector2()
const hit = new THREE.Vector3()
const lean = new THREE.Vector2()
const target = new THREE.Vector2()
let stir = 0
let pointerDirty = false
addEventListener('pointermove', event => {
  screen.set(event.clientX / innerWidth * 2 - 1, -(event.clientY / innerHeight * 2 - 1))
  target.copy(screen)
  pointerDirty = true
  stir = 1
})

// devicePixelRatio is the scale omarchy-ambient chose; it says when it
// changes with a resize event.
function fit() {
  renderer.setPixelRatio(devicePixelRatio)
  renderer.setSize(innerWidth, innerHeight)
  uniforms.size.value = devicePixelRatio * Math.min(innerWidth, innerHeight) / 540
  camera.aspect = innerWidth / innerHeight
  camera.updateProjectionMatrix()
}
addEventListener('resize', fit)
fit()

// ------------------------------------------------------------ frames
let last = performance.now()
let time = 0
renderer.setAnimationLoop(now => {
  // A paused background resumes with a long gap; take it as one short step.
  const dt = Math.min(0.1, (now - last) / 1000)
  last = now
  time += dt
  uniforms.time.value = time
  uniforms.pulse.value += (stir - uniforms.pulse.value) * (1 - Math.exp(-dt * 3))
  stir *= Math.exp(-dt * 0.8)
  lean.lerp(target, 1 - Math.exp(-dt * 1.2))
  camera.position.set(Math.sin(time * 0.05) * 2 + lean.x * 1.5, 5.2 + lean.y * 0.8, 11)
  camera.lookAt(0, -0.5, -10)
  if (pointerDirty) {
    pointerDirty = false
    camera.updateMatrixWorld()
    ray.setFromCamera(screen, camera)
    if (ray.ray.intersectPlane(ground, hit)) uniforms.pointer.value.set(hit.x, hit.z)
  }
  renderer.render(scene, camera)
})
