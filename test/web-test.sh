#!/bin/bash

# HTML scenes: a source with a page and no run, drawn by omarchy-ambient web.
# The check knows them, the supervisor runs the host for them, the host
# serves nothing outside the scene and never writes through a link, and the
# runtime keeps them to the frame rate and the scale (in Node, when there is
# one).

source "$(dirname "$0")/lib.sh"

builtin=$scratch/builtin
export OMARCHY_AMBIENT_PATH=$builtin

# Native web host stub answers whether WebKitGTK is there as WEB_READY says,
# and records how the host was run.
fake_web=$scratch/omarchy-ambient-web
cat >"$fake_web" <<EOF
#!/bin/bash
[[ \$1 == --check ]] && exit \${WEB_READY:-0}
echo \$\$ >'$scratch/host.pid'
printf '%s\n' "omarchy-ambient-web\${*:+ \$*}" "\$OMARCHY_AMBIENT_SOURCE_DIR" "\$OMARCHY_AMBIENT_REFRESH" "\$LD_PRELOAD" >>'$scratch/host.runs'
printf '%s\n' "\$OMARCHY_AMBIENT_RECT" "\$OMARCHY_AMBIENT_LAYER" "\$OMARCHY_AMBIENT_KEYBOARD" "\$OMARCHY_AMBIENT_NAMESPACE" \
  "\$OMARCHY_AMBIENT_SETTING_PAGE" "\$OMARCHY_AMBIENT_ON_BATTERY" "\$OMARCHY_AMBIENT_SETTING_FPS" "\$OMARCHY_AMBIENT_OUTPUT" >>'$scratch/host.runs'
exec sleep infinity
EOF
chmod +x "$fake_web"
export OMARCHY_AMBIENT_WEB_BIN=$fake_web

mkdir -p "$builtin/glow"
printf 'name=Glow\nfps=30\n' >"$builtin/glow/source.conf"
echo '<!doctype html>' >"$builtin/glow/index.html"

assert_eq "an HTML scene needs no run" "$("$AMBIENT" check "$builtin/glow" 2>&1)" "glow: ok"
assert_eq "a source is checked from inside it, as the guide does" "$(cd "$builtin/glow" && "$AMBIENT" check . 2>&1)" "glow: ok"
assert_eq "without WebKitGTK the check names it" "$(WEB_READY=1 "$AMBIENT" check "$builtin/glow" 2>&1)" \
  "glow: this computer lacks webkit2gtk-4.1"

# Native web_ready calls the host binary's --check (zero Python).
eval "$(sed -n '/^web_bin() {/,/^}/p; /^web_ready() {/,/^}/p' "$AMBIENT")"
assert "web_ready succeeds when omarchy-ambient-web --check exits 0" web_ready
assert "and says no when --check fails" bash -c "$(declare -f web_bin web_ready); ! WEB_READY=1 web_ready"
assert "and says no when no host binary exists" bash -c "$(declare -f web_bin web_ready); ! OMARCHY_AMBIENT_WEB_BIN= web_ready"

mkdir -p "$scratch/odd/lost"
printf 'name=Lost\npage=missing.html\n' >"$scratch/odd/lost/source.conf"
assert_eq "a page that is not there is named" "$("$AMBIENT" check "$scratch/odd/lost" 2>&1)" \
  "lost: page names missing.html, which is not in the directory"
mkdir -p "$scratch/odd/fast"
printf 'name=Fast\nfps=900\n' >"$scratch/odd/fast/source.conf"
touch "$scratch/odd/fast/index.html"
assert_eq "a frame rate past 240 is named" "$("$AMBIENT" check "$scratch/odd/fast" 2>&1)" \
  "fast: fps is 900, not auto or 1 to 240"

# ------------------------------------------------------------ the supervisor
if [[ -r $ROOT/build/omarchy-ambient-layer.so ]]; then
  events=$scratch/events
  mkfifo "$events"
  stub systemctl 'exit 0'
  stub socat "exec cat '$events'"
  stub inotifywait 'exec sleep infinity'
  stub owe 'exit 1'
  monitors '[{"name":"eDP-1","width":2880,"height":1800,"scale":2,"refreshRate":120.0,"focused":true,"dpmsStatus":true,"activeWorkspace":{"id":1}}]'
  workspaces '[{"id":1,"hasfullscreen":false}]'
  exec 9<>"$events"
  "$AMBIENT" run glow >"$scratch/log" 2>&1 &
  supervisor=$!
  assert "the supervisor runs the host for an HTML scene" eventually test -s "$scratch/host.runs"
  mapfile -t run <"$scratch/host.runs"
  assert "the host draws the scene's directory" test "${run[1]}" == "$builtin/glow"
  assert "the host learns the display's refresh rate" test "${run[2]}" == 120.0
  assert "the host draws through the layer library" grep -qF omarchy-ambient-layer.so <<<"${run[3]}"
  kill -TERM "$supervisor"
  wait "$supervisor" 2>/dev/null
  assert "the host ends with the supervisor" eventually bash -c "! kill -0 $(cat "$scratch/host.pid") 2>/dev/null"
  exec 9>&-
else
  echo "skip the supervisor running the host: build the layer library first"
fi

# ------------------------------------------------------------ ~/Wallpapers/Web
# A folder with an index.html, or a loose page, is a scene: no source.conf.
web=$HOME/Wallpapers/Web
stub systemctl 'exit 1'
mkdir -p "$web/aurora" "$web/odd"
printf '<html><head><title> Aurora &amp; Sky </title>\n' >"$web/aurora/index.html"
echo 'one of its files, not a loose page' >"$web/aurora/aurora.html"
echo '<canvas></canvas>' >"$web/wave.html"
echo 'a name that cannot be run' >"$web/my wave.html"
printf '#!/bin/bash\n' >"$web/odd/run"
echo '<!doctype html>' >"$web/odd/index.html"
(
  unset OMARCHY_AMBIENT_PATH
  listed=$("$AMBIENT" list | cut -f1,2)
  assert "a folder in ~/Wallpapers/Web goes by its page's title" grep -qxF $'Aurora & Sky\taurora' <<<"$listed"
  assert "a loose page goes by its name" grep -qxF $'wave\twave' <<<"$listed"
  assert "a name with a space, a folder's own page and a program without a source.conf are not scenes" \
    test "$(grep -c -e 'my wave' -e $'\taurora.html' -e $'\todd' <<<"$listed")" == 0
  assert "they are offered as the screensaver too" grep -qx wave <("$AMBIENT" list screensaver | cut -f2)
  assert_eq "a folder without a source.conf checks out" "$("$AMBIENT" check "$web/aurora" 2>&1)" "aurora: ok"
  mkdir -p "$XDG_CONFIG_HOME/omarchy/ambient/sources/wave"
  printf 'name=Mine\n' >"$XDG_CONFIG_HOME/omarchy/ambient/sources/wave/source.conf"
  echo '<!doctype html>' >"$XDG_CONFIG_HOME/omarchy/ambient/sources/wave/index.html"
  assert "a source of the same name in ~/.config comes first" grep -qxF $'Mine\twave' <("$AMBIENT" list | cut -f1,2)
  rm -r "$XDG_CONFIG_HOME/omarchy/ambient/sources"
  OMARCHY_AMBIENT_WEB_DIR=$scratch/elsewhere
  export OMARCHY_AMBIENT_WEB_DIR
  assert "OMARCHY_AMBIENT_WEB_DIR moves the folder" bash -c "! '$AMBIENT' list | grep -q aurora"
)

# ------------------------------------------------------------ the preview
# The carousel's live preview: the host in a box over the selected slice.
if [[ -r $ROOT/build/omarchy-ambient-layer.so ]]; then
  monitors '[{"name":"DP-1","width":2560,"height":1440,"scale":1,"refreshRate":144.0,"focused":true,"dpmsStatus":true,"activeWorkspace":{"id":1}}]'
  : >"$scratch/host.runs"
  (
    unset OMARCHY_AMBIENT_PATH
    "$AMBIENT" preview wave DP-1 100,200,768,475 28 </dev/null >/dev/null 2>&1 &
    preview=$!
    assert "the preview runs the host" eventually test -s "$scratch/host.runs"
    kill "$preview" 2>/dev/null
    wait "$preview" 2>/dev/null
    mapfile -t run <"$scratch/host.runs"
    assert_eq "as a preview, slanted like the slices" "${run[0]}" "omarchy-ambient-web --preview 28"
    assert_eq "from the loose page's folder" "${run[1]}" "$web"
    assert_eq "at the output's refresh rate" "${run[2]}" 144.0
    assert_eq "in the slice's box" "${run[4]}" 100,200,768,475
    assert_eq "over the carousel, without the keyboard" "${run[5]} ${run[6]}" "overlay none"
    assert_eq "under its own namespace" "${run[7]}" omarchy-ambient-selector-web
    assert_eq "showing the loose page" "${run[8]}" wave.html
    assert_eq "at 20 fps on battery, whatever the scene does on battery" "${run[9]}" 20fps
    assert_eq "on the carousel's output" "${run[11]}" DP-1
    # Short of memory, a second WebKitGTK is not worth it: the preview ends
    # with 3 before anything starts, and the carousel keeps the poster.
    : >"$scratch/host.runs"
    assert_eq "under 700 MB available the preview is refused with 3" \
      "$(OMARCHY_AMBIENT_TEST_MEM_AVAIL_KB=716799 "$AMBIENT" preview wave DP-1 100,200,768,475 28 </dev/null 2>&1; echo $?)" \
      $'Not enough free memory for a live preview of wave (699 MB available): its poster stays\n3'
    assert "and the host never starts" test ! -s "$scratch/host.runs"
    OMARCHY_AMBIENT_TEST_MEM_AVAIL_KB=716800 "$AMBIENT" preview wave DP-1 100,200,768,475 28 </dev/null >/dev/null 2>&1 &
    preview=$!
    assert "with 700 MB available it runs" eventually test -s "$scratch/host.runs"
    kill "$preview" 2>/dev/null
    wait "$preview" 2>/dev/null
    : >"$scratch/host.runs"
    OMARCHY_AMBIENT_TEST_MEM_AVAIL_KB=0 "$AMBIENT" preview wave DP-1 100,200,768,475 28 </dev/null >/dev/null 2>&1 &
    preview=$!
    assert "and where the kernel does not say, too" eventually test -s "$scratch/host.runs"
    kill "$preview" 2>/dev/null
    wait "$preview" 2>/dev/null
    assert "the kernel's own figure is read without a test's help" \
      bash -c "eval \"\$(sed -n '/^mem_available_kb() {/,/^}/p' '$AMBIENT')\"; unset OMARCHY_AMBIENT_TEST_MEM_AVAIL_KB; [[ \$(mem_available_kb) -gt 0 ]]"
    assert_eq "a box that is not four numbers is refused" "$("$AMBIENT" preview wave DP-1 1,2,3 2>&1; echo $?)" \
      $'Usage: omarchy-ambient preview <source> <output> <x,y,width,height> [skew]\n1'
    assert_eq "a scene that is a program is refused" "$("$AMBIENT" preview neon-city DP-1 1,2,3,4 2>&1; echo $?)" \
      $'neon-city is not an HTML scene\n1'
  )
else
  echo "skip the preview: build the layer library first"
fi

# ------------------------------------------------------------ the native C11 host
real_web_bin=$ROOT/build/omarchy-ambient-web
if [[ -x $real_web_bin ]]; then
  assert "native omarchy-ambient-web links zero libpython" bash -c "! readelf -d '$real_web_bin' | grep -q libpython"
  assert "native omarchy-ambient-web --check succeeds without a display" env -u DISPLAY -u WAYLAND_DISPLAY "$real_web_bin" --check >/dev/null
  assert "native omarchy-ambient-web --self-test passes all pure-C unit tests" \
    bash -c "'$real_web_bin' --self-test >'$scratch/web-self-test.out' 2>&1 || { cat '$scratch/web-self-test.out'; false; }"
  assert "self-test reports >=90 passing checks" test "$(grep -c '^ok ' "$scratch/web-self-test.out")" -ge 90
else
  echo "skip the native web host self-test: build omarchy-ambient-web first"
fi

# ------------------------------------------------------------ the runtime & crystal-drift
if node --version >/dev/null 2>&1; then
  assert "runtime.js passes node syntax check" node --check "$ROOT/web/runtime.js"
  assert "crystal-drift scene.js passes node syntax check" node --check "$ROOT/sources/crystal-drift/scene.js"
  node "$ROOT/test/web-runtime.mjs" || failures=$((failures + 1))
  node --input-type=module - "$ROOT" <<'EOF' || failures=$((failures + 1))
import { readFileSync } from 'node:fs'
import { pathToFileURL } from 'node:url'

const root = process.argv[2]
const THREE = await import(pathToFileURL(`${root}/web/lib/three/three.module.js`).href)
const sceneSrc = readFileSync(`${root}/sources/crystal-drift/scene.js`, 'utf8')

let failures = 0
const check = (name, ok, detail = '') => {
  console.log(`${ok ? 'ok  ' : 'FAIL'} ${name}${ok || !detail ? '' : ` (${detail})`}`)
  if (!ok) failures++
}

check('crystal-drift de-churns Euler/Quaternion/Matrix4.compose/setMatrixAt from frame loop',
  !sceneSrc.includes('THREE.Euler') && !sceneSrc.includes('setFromEuler') &&
  !sceneSrc.includes('.compose(') && !sceneSrc.includes('setMatrixAt('))

function makeRng(seed) {
  let s = seed >>> 0
  return () => ((s = (1664525 * s + 1013904223) >>> 0) / 4294967296)
}

let capturedMesh = null
let capturedLoop = null
class MockRenderer {
  constructor() { this.domElement = {} }
  setPixelRatio() {}
  setSize() {}
  setAnimationLoop(fn) { capturedLoop = fn }
  render(scene) {
    if (!capturedMesh) capturedMesh = scene.children.find(c => c.isInstancedMesh)
  }
}

const THREE_MOCK = new Proxy(THREE, {
  get(target, prop) { return prop === 'WebGLRenderer' ? MockRenderer : target[prop] },
})

const origRandom = Math.random
const origNow = performance.now.bind(performance)
Math.random = makeRng(42)
globalThis.window = { ambient: { theme: {}, on() {} } }
globalThis.document = { body: { style: {}, appendChild() {} } }
globalThis.innerWidth = 1920
globalThis.innerHeight = 1080
globalThis.devicePixelRatio = 1
globalThis.addEventListener = () => {}
performance.now = () => 1000

const body = sceneSrc.replace(/^import\s+\*\s+as\s+THREE\s+from\s+['"]three['"]\s*$/m, '')
new Function('THREE', body)(THREE_MOCK)

// Reference pre-Cycle-5 THREE.Euler + Quaternion.setFromEuler + Matrix4.compose pipeline
Math.random = makeRng(42)
// Consume identical UUID Math.random calls for Scene, Camera, 3 Lights, Geometry, Material, InstancedMesh
new THREE.Scene()
new THREE.PerspectiveCamera(55, 1, 0.1, 80)
new THREE.HemisphereLight('#c0caf5', '#0b0d14', 1.1)
new THREE.DirectionalLight('#ffffff', 1.4)
new THREE.PointLight('#7aa2f7', 60, 16, 1.5)
new THREE.InstancedMesh(new THREE.OctahedronGeometry(1, 0), new THREE.MeshPhongMaterial(), 90)

const COUNT = 90
const random = (low, high) => low + Math.random() * (high - low)
const refDrift = []
for (let i = 0; i < COUNT; i++) {
  refDrift.push({
    x: random(-16, 16), y: random(-11, 11), z: random(-18, 5),
    size: random(0.2, 1), rise: random(0.12, 0.4), sway: random(0, Math.PI * 2),
    rotation: new THREE.Euler(random(0, 6), random(0, 6), random(0, 6)),
    spin: new THREE.Vector3(random(-0.25, 0.25), random(-0.4, 0.4), random(-0.25, 0.25)),
  })
}
// Stars + pointer/aim consume remaining init randoms; sync frame RNG per step below
const refMat = new THREE.Matrix4()
const refQuat = new THREE.Quaternion()
const refPos = new THREE.Vector3()
const refScale = new THREE.Vector3()
const refArr = new Float32Array(COUNT * 16)
let refLast = 1000
let maxErr = 0

for (let step = 1; step <= 120; step++) {
  const t = 1000 + step * 60
  Math.random = makeRng(9000 + step)
  capturedLoop(t)

  Math.random = makeRng(9000 + step)
  const dt = Math.min(0.1, (t - refLast) / 1000)
  refLast = t
  for (let i = 0; i < COUNT; i++) {
    const c = refDrift[i]
    c.y += c.rise * dt
    if (c.y > 12) { c.y = -12; c.x = random(-16, 16) }
    c.rotation.x += c.spin.x * dt
    c.rotation.y += c.spin.y * dt
    c.rotation.z += c.spin.z * dt
    refQuat.setFromEuler(c.rotation)
    refPos.set(c.x + Math.sin(t / 5000 + c.sway) * 0.4, c.y, c.z)
    refScale.set(c.size * 0.55, c.size * 1.35, c.size * 0.55)
    refMat.compose(refPos, refQuat, refScale).toArray(refArr, i * 16)
  }
  const actual = capturedMesh.instanceMatrix.array
  for (let k = 0; k < actual.length; k++) {
    const err = Math.abs(actual[k] - refArr[k])
    if (err > maxErr) maxErr = err
  }
}

Math.random = origRandom
performance.now = origNow
check('crystal-drift inline XYZ Euler+scale+translation writer matches THREE.Matrix4.compose to < 1e-6',
  maxErr < 1e-6, `maxErr=${maxErr}`)
process.exit(failures ? 1 : 0)
EOF
else
  echo "skip the runtime: no node"
fi

for dir in "$ROOT"/sources/*; do
  [[ -e $dir/run ]] && continue
  assert "bundled $(basename "$dir") is an HTML, SVG or QML scene with a poster" test \( -f "$dir/index.html" -o -f "$dir/scene.svg" -o -f "$dir/scene.qml" \) -a -f "$dir/poster.jpg"
done

finish_tests
