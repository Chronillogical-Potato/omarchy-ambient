#!/bin/bash

# Native Qt Quick / Qt Quick 3D runner (omarchy-ambient-qml) and custom `run`
# source discovery in omarchy-ambient and omarchy-ambient-selector.

# lib.sh moves XDG_RUNTIME_DIR: the display is named by its whole path.
display=${WAYLAND_DISPLAY:-}
[[ -z $display || $display == /* ]] || display=${XDG_RUNTIME_DIR:-}/$display
source "$(dirname "$0")/lib.sh"

QML_BIN=$ROOT/build/omarchy-ambient-qml
SELECTOR_BIN=$ROOT/build/omarchy-ambient-selector

if [[ ! -x $QML_BIN ]]; then
  echo "FAIL $QML_BIN is not built (run make first)"
  exit 1
fi

if [[ ! -x $SELECTOR_BIN ]]; then
  echo "FAIL $SELECTOR_BIN is not built (run make first)"
  exit 1
fi

# ------------------------------------------------------------ 0. Linkage check
needed=$(readelf -d "$QML_BIN" | grep NEEDED || true)
assert "omarchy-ambient-qml does not link Qt6Quick3D at compile time" bash -c "! grep -q 'Qt6Quick3D' <<<\"\$1\"" _ "$needed"
assert "omarchy-ambient-qml does not link libpython" bash -c "! grep -q 'libpython' <<<\"\$1\"" _ "$needed"
assert "omarchy-ambient-qml links LayerShellQtInterface" bash -c "grep -q 'LayerShellQtInterface' <<<\"\$1\"" _ "$needed"

# ------------------------------------------------------------ 1. --check plain QtQuick
plain_dir=$scratch/plain-qml
mkdir -p "$plain_dir"
cat >"$plain_dir/scene.qml" <<'QML'
import QtQuick
Rectangle {
    color: ambient.theme.background
}
QML

assert "omarchy-ambient-qml --check passes with no arguments" "$QML_BIN" --check
assert "omarchy-ambient-qml --check passes on a plain QtQuick scene" "$QML_BIN" --check "$plain_dir/scene.qml"

# ------------------------------------------------------------ 2. --check QtQuick3D (missing vs present)
q3d_dir=$scratch/cube-3d
mkdir -p "$q3d_dir"
cat >"$q3d_dir/scene.qml" <<'QML'
import QtQuick
import QtQuick3D
Item {}
QML

# Force missing QtQuick3D deterministically using an import override directory
# that contains QtQuick/qmldir but NOT QtQuick3D/qmldir.
fake_no3d=$scratch/qml-no3d
mkdir -p "$fake_no3d/QtQuick"
printf 'module QtQuick\n' >"$fake_no3d/QtQuick/qmldir"

missing_err=$(OMARCHY_AMBIENT_QML_IMPORT_OVERRIDE="$fake_no3d" "$QML_BIN" --check "$q3d_dir/scene.qml" 2>&1 >/dev/null || true)
missing_rc=0
OMARCHY_AMBIENT_QML_IMPORT_OVERRIDE="$fake_no3d" "$QML_BIN" --check "$q3d_dir/scene.qml" >/dev/null 2>&1 || missing_rc=$?
missing_pkgs=$(OMARCHY_AMBIENT_QML_IMPORT_OVERRIDE="$fake_no3d" "$QML_BIN" --check --print-packages "$q3d_dir/scene.qml" 2>/dev/null || true)

assert "omarchy-ambient-qml --check exits non-zero when QtQuick3D is missing" test "$missing_rc" -ne 0
assert "missing QtQuick3D error hints Arch package qt6-quick3d" grep -qF "qt6-quick3d" <<<"$missing_err"
assert_eq "--check --print-packages prints qt6-quick3d" "$missing_pkgs" "qt6-quick3d"

# Now provide a fake QML_IMPORT_PATH containing QtQuick3D/qmldir so --check passes.
fake_with3d=$scratch/qml-with3d
mkdir -p "$fake_with3d/QtQuick3D/Helpers"
printf 'module QtQuick3D\n' >"$fake_with3d/QtQuick3D/qmldir"
# qt6-quick3d ships the helpers too.
printf 'module QtQuick3D.Helpers\n' >"$fake_with3d/QtQuick3D/Helpers/qmldir"
assert "omarchy-ambient-qml --check passes when QML_IMPORT_PATH provides QtQuick3D" \
  env QML_IMPORT_PATH="$fake_with3d" "$QML_BIN" --check "$q3d_dir/scene.qml"

# Verify bin/omarchy-ambient's missing_needs() and prepare_source() map QtQuick3D -> qt6-quick3d.
mkdir -p "$XDG_CONFIG_HOME/omarchy/ambient/sources/prism-3d"
cat >"$XDG_CONFIG_HOME/omarchy/ambient/sources/prism-3d/source.conf" <<'CONF'
name=Prism 3D
placements=background screensaver
CONF
cp "$q3d_dir/scene.qml" "$XDG_CONFIG_HOME/omarchy/ambient/sources/prism-3d/scene.qml"

stub omarchy-launch-floating-terminal-with-presentation 'printf "%s\n" "$*" >"'"$scratch/install.cmd"'"'
prep_rc=0
OMARCHY_AMBIENT_QML_IMPORT_OVERRIDE="$fake_no3d" OMARCHY_AMBIENT_QML_BIN="$QML_BIN" \
  "$AMBIENT" start prism-3d >/dev/null 2>&1 || prep_rc=$?
assert "prepare_source triggers install prompt when QtQuick3D is missing" eventually test -s "$scratch/install.cmd"
assert "prepare_source automatically maps missing QtQuick3D to packages=qt6-quick3d" \
  grep -qF "omarchy-pkg-add qt6-quick3d" "$scratch/install.cmd"

check_missing=$(OMARCHY_AMBIENT_QML_IMPORT_OVERRIDE="$fake_no3d" OMARCHY_AMBIENT_QML_BIN="$QML_BIN" \
  "$AMBIENT" check "$XDG_CONFIG_HOME/omarchy/ambient/sources/prism-3d" 2>&1 || true)
assert "omarchy-ambient check reports missing qt6-quick3d for QtQuick3D scene" \
  grep -qF "this computer lacks qt6-quick3d" <<<"$check_missing"
assert_eq "omarchy-ambient check passes when QtQuick3D is available" \
  "$(QML_IMPORT_PATH="$fake_with3d" OMARCHY_AMBIENT_QML_BIN="$QML_BIN" "$AMBIENT" check "$XDG_CONFIG_HOME/omarchy/ambient/sources/prism-3d" 2>&1)" \
  "prism-3d: ok"

# ------------------------------------------------------------ 3. Headless offscreen --poster pixel test
theme_file=$scratch/colors.toml
cat >"$theme_file" <<'TOML'
background = "#182838"
foreground = "#d8e4f0"
accent = "#e05a47"
mode = "dark"
TOML

poster_scene=$scratch/poster-scene.qml
cat >"$poster_scene" <<'QML'
import QtQuick
Rectangle {
    color: ambient.theme.background
    Rectangle {
        anchors.centerIn: parent
        width: parent.width / 2
        height: parent.height / 2
        color: ambient.theme.accent
    }
}
QML

poster_out=$scratch/rendered-poster.png
assert "headless offscreen --poster renders a PNG" \
  env QT_QPA_PLATFORM=offscreen OMARCHY_AMBIENT_THEME_FILE="$theme_file" \
    "$QML_BIN" --scene "$poster_scene" --poster "$poster_out" --size 320x180
assert "rendered poster file exists and is non-empty" test -s "$poster_out"

# The shaders of old versions of a scene pile up in one file that every start reads
# whole; until 0.9.10 those of all scenes did.
old=$scratch/shaders/omarchy-ambient-qml
shaders=$old/scenes/$(basename "$(dirname "$poster_scene")")/q3dshadercache-test
mkdir -p "$shaders" "$old/q3dshadercache-test" "$old/qmlcache" "$old/models/some"
: >"$old/q3dshadercache-test/q3dshadercache.qsbc"
: >"$old/qmlcache/some.qmlc"
: >"$old/models/some/a.model"
for size in 6M 13M; do
  truncate -s "$size" "$shaders/q3dshadercache.qsbc"
  XDG_CACHE_HOME=$scratch/shaders QT_QPA_PLATFORM=offscreen OMARCHY_AMBIENT_THEME_FILE=$theme_file \
    "$QML_BIN" --scene "$poster_scene" --poster "$poster_out" --size 320x180 >/dev/null 2>&1
  if [[ $size == 6M ]]; then
    assert "the shader cache is kept" test -s "$shaders/q3dshadercache.qsbc"
  else
    assert "an overgrown shader cache starts over" test ! -e "$shaders/q3dshadercache.qsbc"
  fi
done
assert "the cache all scenes shared goes, and the models stay" \
  bash -c '[[ ! -e $1/q3dshadercache-test && ! -e $1/qmlcache && -f $1/models/some/a.model ]]' _ "$old"

pixel_check=$(python3 - "$poster_out" <<'PY'
import struct, sys, zlib

with open(sys.argv[1], "rb") as f:
    data = f.read()
assert data[:8] == b"\x89PNG\r\n\x1a\n", "not a PNG"
pos = 8
w = h = bd = ct = 0
idat = bytearray()
while pos < len(data):
    ln = struct.unpack(">I", data[pos:pos + 4])[0]
    tp = data[pos + 4:pos + 8]
    body = data[pos + 8:pos + 8 + ln]
    pos += 12 + ln
    if tp == b"IHDR":
        w, h, bd, ct = struct.unpack(">IIBB", body[:10])
    elif tp == b"IDAT":
        idat.extend(body)

raw = zlib.decompress(bytes(idat))
assert bd == 8 and ct in (2, 6), f"unexpected PNG format bd={bd} ct={ct}"
bpp = 4 if ct == 6 else 3
stride = w * bpp
prev = bytearray(stride)
rows = []
idx = 0
for _ in range(h):
    ft = raw[idx]
    idx += 1
    row = bytearray(raw[idx:idx + stride])
    idx += stride
    for x in range(stride):
        a = row[x - bpp] if x >= bpp else 0
        b = prev[x]
        c = prev[x - bpp] if x >= bpp else 0
        if ft == 1:
            row[x] = (row[x] + a) & 0xFF
        elif ft == 2:
            row[x] = (row[x] + b) & 0xFF
        elif ft == 3:
            row[x] = (row[x] + ((a + b) >> 1)) & 0xFF
        elif ft == 4:
            p = a + b - c
            pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
            pr = a if (pa <= pb and pa <= pc) else (b if pb <= pc else c)
            row[x] = (row[x] + pr) & 0xFF
    rows.append(row)
    prev = row

def hex_at(x, y):
    o = x * bpp
    return "#%02x%02x%02x" % (rows[y][o], rows[y][o + 1], rows[y][o + 2])

print(f"{w}x{h} corner={hex_at(5, 5)} center={hex_at(w // 2, h // 2)}")
PY
)
assert_eq "rendered poster matches colors.toml background and accent pixels" \
  "$pixel_check" "320x180 corner=#182838 center=#e05a47"

# ------------------------------------------------------------ 4. Discovery in omarchy-ambient & selector
user_sources=$XDG_CONFIG_HOME/omarchy/ambient/sources
rm -rf "$user_sources/prism-3d"

# Drop-in QML scene with source.conf + poster.png
mkdir -p "$user_sources/qml-aurora"
cat >"$user_sources/qml-aurora/source.conf" <<'CONF'
name=QML Aurora
order=11
placements=background screensaver
fps=60
CONF
cp "$poster_scene" "$user_sources/qml-aurora/scene.qml"
cp "$poster_out" "$user_sources/qml-aurora/poster.png"

# Loose drop-in .qml in ~/Wallpapers/QML (no source.conf, no poster yet)
mkdir -p "$HOME/Wallpapers/QML"
cp "$poster_scene" "$HOME/Wallpapers/QML/drop-in-qml.qml"

# Custom native `run` source (background-only + poster.png + preview.webm)
mkdir -p "$user_sources/native-cube"
cat >"$user_sources/native-cube/source.conf" <<'CONF'
name=Native Cube
order=12
placements=background
CONF
printf '#!/bin/bash\nexit 0\n' >"$user_sources/native-cube/run"
chmod +x "$user_sources/native-cube/run"
cp "$poster_out" "$user_sources/native-cube/poster.png"
printf 'webm' >"$user_sources/native-cube/preview.webm"

# Custom native `run` source (screensaver-only)
mkdir -p "$user_sources/native-ss"
cat >"$user_sources/native-ss/source.conf" <<'CONF'
name=Native Screensaver
order=13
placements=screensaver
CONF
printf '#!/bin/bash\nexit 0\n' >"$user_sources/native-ss/run"
chmod +x "$user_sources/native-ss/run"

assert_eq "omarchy-ambient check passes for QML scene" \
  "$(OMARCHY_AMBIENT_QML_BIN="$QML_BIN" "$AMBIENT" check "$user_sources/qml-aurora" 2>&1)" "qml-aurora: ok"
assert_eq "omarchy-ambient check passes for custom run source" \
  "$("$AMBIENT" check "$user_sources/native-cube" 2>&1)" "native-cube: ok"

listed_bg=$("$AMBIENT" list background | cut -f2)
assert "omarchy-ambient list discovers QML directory scene" grep -qx "qml-aurora" <<<"$listed_bg"
assert "omarchy-ambient list discovers loose ~/Wallpapers/QML scene" grep -qx "drop-in-qml" <<<"$listed_bg"
assert "omarchy-ambient list discovers custom run source" grep -qx "native-cube" <<<"$listed_bg"

# Selector discovery (background mode vs screensaver mode)
sel_bg=$(OMARCHY_AMBIENT_SOURCES="$ROOT/sources" OMARCHY_AMBIENT_CATALOG="$ROOT/contrib/background-selector/catalog.json" \
  OMARCHY_AMBIENT_QML_BIN="$QML_BIN" "$SELECTOR_BIN" --preview-list animated --for-background)
sel_native=$(OMARCHY_AMBIENT_SOURCES="$ROOT/sources" OMARCHY_AMBIENT_CATALOG="$ROOT/contrib/background-selector/catalog.json" \
  OMARCHY_AMBIENT_QML_BIN="$QML_BIN" "$SELECTOR_BIN" --preview-list native --for-background)
assert "selector lists QML directory scene with kind=qml and poster.png" \
  grep -qF $'qml\tqml-aurora\tQML Aurora\t'"$user_sources/qml-aurora/poster.png" <<<"$sel_native"
assert "selector lists loose QML scene in ~/Wallpapers/QML" \
  grep -qF $'qml\tdrop-in-qml\tdrop-in-qml\t' <<<"$sel_native"
assert "every bundled QML scene has its place in the Native tab" \
  bash -c 'for s in "$2"/*/scene.qml; do id=$(basename "$(dirname "$s")"); grep -q $'"'"'^qml\t'"'"'"$id"$'"'"'\t.*\tnative$'"'"' <<<"$1" || exit 1; done' _ "$sel_native" "$ROOT/sources"
assert "selector lists custom run source with kind=custom, poster.png and preview.webm" \
  grep -qF $'custom\tnative-cube\tNative Cube\t'"$user_sources/native-cube/poster.png"$'\t'"$user_sources/native-cube/preview.webm"$'\tnative-cube\t0\t0\t0\t0\tanimated' <<<"$sel_bg"
assert "selector hides screensaver-only custom source in background mode" \
  bash -c "! grep -qF $'\tnative-ss\t' <<<\"\$1\"" _ "$sel_bg"
assert "selector excludes internal meta sources (video, vibes, amiga, ttfx, screensaver)" \
  bash -c "! grep -qE \$'^custom\t(video|vibes|amiga|ttfx|screensaver)\t' <<<\"\$1\"" _ "$sel_bg"

sel_ss=$(OMARCHY_AMBIENT_SOURCES="$ROOT/sources" OMARCHY_AMBIENT_CATALOG="$ROOT/contrib/background-selector/catalog.json" \
  OMARCHY_AMBIENT_QML_BIN="$QML_BIN" "$SELECTOR_BIN" --preview-list animated --for-screensaver)
assert "selector includes screensaver-only custom source in screensaver mode" \
  grep -qF $'custom\tnative-ss\tNative Screensaver\t' <<<"$sel_ss"
assert "selector excludes background-only custom source in screensaver mode" \
  bash -c "! grep -qF $'\tnative-cube\t' <<<\"\$1\"" _ "$sel_ss"

# Verify selector --cache-posters generates a cached PNG poster for drop-in-qml
cached_out=$(OMARCHY_AMBIENT_THEME_FILE="$theme_file" OMARCHY_AMBIENT_SOURCES="$ROOT/sources" \
  OMARCHY_AMBIENT_CATALOG="$ROOT/contrib/background-selector/catalog.json" \
  OMARCHY_AMBIENT_QML_BIN="$QML_BIN" "$SELECTOR_BIN" --cache-posters)
assert "selector --cache-posters renders a poster for drop-in-qml" \
  grep -qF $'drop-in-qml\t'"$XDG_CACHE_HOME/omarchy-ambient/qml/posters/drop-in-qml.png" <<<"$cached_out"
assert "cached QML poster file exists and is non-empty" \
  test -s "$XDG_CACHE_HOME/omarchy-ambient/qml/posters/drop-in-qml.png"

# ------------------------------------------------------------ Live inputs and the frame clock
cat >"$scratch/probe.qml" <<'QML'
import QtQuick
import Omarchy.Ambient
Item {
    property int ticks: 0
    Pilot {
        autoFire: 0
        onFire: (x, y) => console.log("probe fire", x > 0.8 && y > 0.8)
        onCycle: step => console.log("probe cycle", step)
        onButton: name => console.log("probe button", name)
    }
    ThemeColors {}
    Connections {
        target: ambient
        function onTick(dt) { if (++parent.ticks === 20) console.log("probe ticking", dt <= ambient.maxDelta); }
        function onResumed(pause) { console.log("probe resumed", pause > 1); }
    }
    Component.onCompleted: console.log("probe keys", ambient.keys.focused, ambient.keys.held.length, ambient.pointer.buttons)
    Connections {
        target: ambient.gamepad
        function onConnectedChanged() { console.log("probe connected", ambient.gamepad.connected); }
    }
}
QML
sed -i 's/parent\.ticks/ticks/' "$scratch/probe.qml"
mkfifo "$scratch/pad"
# The kernel's input_event records, from a pad that is only a pipe.
python3 - "$scratch/pad" <<'PY' &
import struct, sys, time
pad = open(sys.argv[1], "wb", buffering=0)
def send(kind, code, value):
    pad.write(struct.pack("llHHi", 0, 0, kind, code, value) + struct.pack("llHHi", 0, 0, 0, 0, 0))
time.sleep(0.6)
send(3, 0, 32767); send(3, 1, -32768)
time.sleep(1.2)
for code in (0x130, 0x137, 0x131):
    send(1, code, 1); send(1, code, 0)
time.sleep(0.3)
PY
env OMARCHY_AMBIENT_GAMEPAD_DEVICE="$scratch/pad" OMARCHY_AMBIENT_THEME_FILE="$theme_file" \
  QT_QPA_PLATFORM=offscreen QT_FORCE_STDERR_LOGGING=1 "$QML_BIN" "$scratch/probe.qml" >"$scratch/probe.log" 2>&1 &
probe=$!
# The pad closes last: by then every button of it has been heard.
wait_for "probe connected false" "$scratch/probe.log"
wait_for "probe ticking" "$scratch/probe.log"
kill -STOP $probe
sleep 1.5
kill -CONT $probe
wait_for "probe resumed" "$scratch/probe.log"
kill $probe
wait
for line in "ticking true" "fire true" "cycle 1" "button b" "connected false" "resumed true" "keys false 0 0"; do
  assert "a QML scene hears: $line" grep -qF "probe $line" "$scratch/probe.log"
done

# ------------------------------------------------------------ Music
# A sound server of files: `song` is there while something plays. Its passive
# stream, the speakers' own, never ends.
mkdir -p "$scratch/sound"
cat >"$scratch/sound/pactl" <<SH
#!/bin/bash
echo "pactl \$*" >>"$scratch/sound.log"
case "\$1" in
  subscribe)
    was=no
    while sleep 0.05; do
      now=no; [[ -e "$scratch/song" ]] && now=yes
      [[ \$now == "\$was" ]] || echo "Event 'change' on sink-input #7"
      was=\$now
    done ;;
  get-default-sink) echo speakers ;;
  list) printf 'Sink Input #3\n\tCorked: no\n\t\tnode.passive = "true"\n'; echo "Sink Input #7"; if [[ -e "$scratch/song" ]]; then echo "	Corked: no"; else echo "	Corked: yes"; fi ;;
esac
SH
cat >"$scratch/sound/parec" <<SH
#!/bin/bash
echo "parec \$*" >>"$scratch/sound.log"
exec python3 "$scratch/song.py"
SH
cat >"$scratch/song.py" <<'PY'
import array, math, os, time
# Two thumps of 60 Hz a second under a faint 3 kHz tone, in real time.
rate, block, n, start = 24000, 480, 0, time.time()
while True:
    out = array.array("h")
    for i in range(n, n + block):
        t = i / rate
        out.append(int(20000 * math.exp(-(t % 0.5) * 14) * math.sin(376.99 * t) + 500 * math.sin(18849.6 * t)))
    os.write(1, out.tobytes())
    n += block
    time.sleep(max(0, start + n / rate - time.time()))
PY
chmod +x "$scratch/sound/pactl" "$scratch/sound/parec"
cat >"$scratch/listen.qml" <<'QML'
import QtQuick
Item {
    property int beats: 0
    property bool told: false
    Connections {
        target: ambient.audio
        function onPlayingChanged() { console.log("listen playing", ambient.audio.playing); }
        function onBeat(strength) { if (++beats === 3) console.log("listen beats", strength > 0 && strength <= 1); }
    }
    Connections {
        target: ambient
        function onTick(dt) {
            const a = ambient.audio;
            if (!told && a.energy > 0.2 && a.bass > a.mid && Math.abs(a.spectrum.m11 - a.band(0)) < 1e-6 && a.band(16) === 0) {
                told = true;
                console.log("listen spectrum", a.level > 0 && a.level <= 1);
            }
            if (told && !a.playing && a.energy === 0 && a.level === 0 && a.kick === 0) { told = false; console.log("listen still", true); }
        }
        function onResumed(pause) { beats = 0; console.log("listen resumed", true); }
    }
}
QML
listening() { pgrep -f "$scratch/song.py" >/dev/null; }
deaf() { ! listening; }
# Not a function: the process in the background has to be the scene itself.
listen=(env PATH="$scratch/sound:$PATH" OMARCHY_AMBIENT_THEME_FILE="$theme_file" QT_QPA_PLATFORM=offscreen
  QT_FORCE_STDERR_LOGGING=1)
: >"$scratch/sound.log"
"${listen[@]}" "$QML_BIN" "$scratch/listen.qml" >"$scratch/listen.log" 2>&1 &
probe=$!
sleep 1.2
assert "nothing is recorded while nothing plays" bash -c '! grep -q "^parec" "$1"' _ "$scratch/sound.log"
touch "$scratch/song"
wait_for "listen beats true" "$scratch/listen.log"
wait_for "listen spectrum true" "$scratch/listen.log"
assert "a scene hears the output's monitor, never a microphone" \
  grep -q -- '^parec --device=speakers.monitor ' "$scratch/sound.log"
for line in "playing true" "beats true" "spectrum true"; do
  assert "a scene moves to music: $line" grep -qF "listen $line" "$scratch/listen.log"
done
kill -STOP $probe
sleep 1.2
kill -CONT $probe
wait_for "parec --device" "$scratch/sound.log" 2
wait_for "listen beats true" "$scratch/listen.log" 2
assert "a scene picks the music up again after a pause" \
  bash -c '[[ $(grep -c "^parec" "$1") -ge 2 && $(grep -c "listen beats true" "$2") -ge 2 ]]' _ "$scratch/sound.log" "$scratch/listen.log"
[[ -n ${KEEP_LOGS:-} ]] && cp "$scratch/sound.log" "$scratch/listen.log" "$KEEP_LOGS"
rm "$scratch/song"
assert "recording ends with the music" eventually deaf
touch "$scratch/song"
assert "recording starts again with the music" eventually listening
kill -KILL $probe
wait $probe 2>/dev/null
assert "a killed scene leaves nothing recording" eventually deaf
: >"$scratch/sound.log"
"${listen[@]}" OMARCHY_AMBIENT_SETTING_AUDIO=0 timeout 1.5 "$QML_BIN" "$scratch/listen.qml" >/dev/null 2>&1
"${listen[@]}" "$QML_BIN" --poster "$scratch/listen.png" --size 64x64 "$scratch/listen.qml" >/dev/null 2>&1
assert "audio=0 and posters never ask for sound" test ! -s "$scratch/sound.log"
for conf in "$ROOT"/sources/*/scene.qml; do
  dir=${conf%/scene.qml}
  assert "${dir##*/} moves to music and can be told not to" \
    bash -c 'grep -q "ambient\.audio\." "$1/scene.qml" && grep -qx "audio=1" "$1/source.conf"' _ "$dir"
done

# ------------------------------------------------------------ Fish
# The flock without anything to draw it: a minute of swimming in a few milliseconds.
cat >"$scratch/flock.qml" <<'QML'
import QtQuick
import Omarchy.Ambient.Sim
Item {
    FlockSim {
        id: flock
        low: Qt.vector3d(-20, -8, -10)
        high: Qt.vector3d(20, 8, 10)
        eye: Qt.vector3d(0, 0, 60)
        reach: 5
        obstacles: [Qt.vector4d(0, 0, 0, 4)]
        groups: [{ count: 120, size: 1, speed: 3.5, schools: 2, bold: 0.4 }, { count: 6, size: 1.4, speed: 2, bold: 0.9, low: -7, high: -3 }]
    }
    // x y z phase, heading and turn, speed effort fright size of every fish.
    function read() {
        const v = new Float32Array(flock.poses), w = flock.columns, all = [];
        for (let i = 0; i < flock.count; ++i)
            all.push({ p: Qt.vector3d(v[i * 4], v[i * 4 + 1], v[i * 4 + 2]), h: Qt.vector3d(v[(w + i) * 4], v[(w + i) * 4 + 1], v[(w + i) * 4 + 2]),
                       v: v[(2 * w + i) * 4], fright: v[(2 * w + i) * 4 + 2], food: i < 48 ? v[(3 * w + i) * 4 + 3] : 0 });
        return all;
    }
    // How far a fish is from the line the hand is seen along.
    function off(p, finger) {
        const way = finger.minus(flock.eye).normalized(), d = p.minus(flock.eye);
        return d.minus(way.times(d.dotProduct(way))).length();
    }
    function mean(list) { return list.reduce((a, b) => a + b, 0) / Math.max(1, list.length); }
    Component.onCompleted: {
        let inside = true, clear = true, forward = true, smooth = true, moved = 0, was = null;
        for (let n = 0; n < 3600; ++n) {
            flock.step(1 / 60);
            if (n < 300 || n % 7) { was = n % 7 === 6 ? read() : null; continue; }
            const now = read();
            now.forEach((f, i) => {
                if (Math.abs(f.p.x) > 22 || Math.abs(f.p.y) > 8.01 || Math.abs(f.p.z) > 12 || (i >= 120 && f.p.y > -2.99)) inside = false;
                if (f.p.length() < 3.6) clear = false;
                if (!was) return;
                const d = f.p.minus(was[i].p);
                moved += d.length();
                if (d.length() > 0.5) smooth = false;
                // It goes where its nose points.
                if (d.length() > 0.02 && f.p.length() > 5 && d.normalized().dotProduct(f.h) < 0.8 && Math.abs(f.p.y) < 7.9 && i < 120) forward = false;
            });
        }
        console.log("flock inside", inside); console.log("flock clear", clear); console.log("flock forward", forward);
        console.log("flock smooth", smooth && moved > 100);

        // A hand that rests is looked at.
        const spot = Qt.vector3d(9, 1, 4);
        flock.finger = spot;
        flock.presence = 1;
        const before = read().filter(f => off(f.p, spot) < 5).length;
        let most = 0, afraid = 0;
        for (let n = 0; n < 1500; ++n) { flock.step(1 / 60); if (n > 300 && n % 30 === 0) { const now = read(); most = Math.max(most, now.filter(f => off(f.p, spot) < 5).length); afraid = Math.max(afraid, ...now.map(f => f.fright)); } }
        console.log("flock curious", most > before + 5 && afraid < 0.3);

        // One that sweeps through them is fled from, by those near it.
        const start = read(), at = i => Qt.vector3d(9 - 18 * i / 20, 1, 4);
        for (let n = 0; n <= 20; ++n) { flock.finger = at(n); flock.step(1 / 60); }
        for (let n = 0; n < 6; ++n) flock.step(1 / 60);
        const fled = read(), scared = fled.filter(f => f.fright > 0.4);
        console.log("flock flees", scared.length > 8 && mean(scared.map(f => f.v)) > 1.8);
        // Theirs to swim, nobody jumps: at most what a dart covers in that time.
        console.log("flock swims", fled.every((f, i) => f.p.minus(start[i].p).length() < 27 / 60 * 3.5 * 5.5));
        flock.presence = 0;
        for (let n = 0; n < 600; ++n) flock.step(1 / 60);
        console.log("flock calms", Math.max(...read().map(f => f.fright)) < 0.1);

        flock.feed(Qt.vector3d(-8, 7, 5), 10);
        flock.step(1 / 60);
        const served = read().filter(f => f.food > 0).length;
        for (let n = 0; n < 900; ++n) flock.step(1 / 60);
        console.log("flock eats", served === 10 && read().filter(f => f.food > 0).length === 0);

        const kept = flock.at(5);
        flock.groups = [{ count: 60, size: 1, speed: 3.5, schools: 2, bold: 0.4 }, { count: 6, size: 1.4, speed: 2, bold: 0.9, low: -7, high: -3 }];
        console.log("flock thins out", flock.count === 66 && flock.at(5).minus(kept).length() < 1e-4 && flock.columns === 66);
        flock.groups = [];
        flock.step(1 / 60);
        console.log("flock empty", flock.count === 0 && flock.at(3).length() === 0);
    }
}
QML
env OMARCHY_AMBIENT_THEME_FILE="$theme_file" QT_QPA_PLATFORM=offscreen QT_FORCE_STDERR_LOGGING=1 \
  "$QML_BIN" --poster "$scratch/flock.png" --size 64x64 "$scratch/flock.qml" >"$scratch/flock.log" 2>&1
[[ -n ${KEEP_LOGS:-} ]] && cp "$scratch/flock.log" "$KEEP_LOGS"
for line in inside clear forward smooth curious flees swims calms eats "thins out" empty; do
  assert "fish in a flock: $line" grep -qF "flock $line true" "$scratch/flock.log"
done

# ------------------------------------------------------------ ambient.kept
mkdir -p "$scratch/keeps"
cat >"$scratch/keeps/scene.qml" <<'QML'
import QtQuick
Item {
    readonly property var thing: ambient.kept("thing", () => {
        console.log("kept made");
        return { positions: [Qt.vector3d(1.5, -2, 3), Qt.vector3d(0, 0.25, 1e6)], uv0s: [Qt.vector2d(0, 1)], indexes: [7, 0, 4000000000],
            normals: [], name: "ñandú", at: Qt.vector2d(3, 4), mixed: [1, "two", true, null, [0.1]] };
    })
    Component.onCompleted: {
        const t = thing, p = t.positions;
        console.log("kept read", p.length, p[0].x, p[0].y, p[1].y, p[1].z, t.uv0s[0].y, t.indexes[0], t.indexes[1], t.indexes[2],
            t.normals.length, t.name, t.at.y, JSON.stringify(t.mixed));
    }
}
QML
keeps() { # what the scene says when it runs
  QT_FORCE_STDERR_LOGGING=1 QT_QPA_PLATFORM=offscreen timeout 60 "$QML_BIN" "$@" "$scratch/keeps/scene.qml" 2>&1 | grep -o 'kept .*'
}
kept_read='kept read 2 1.5 -2 0.25 1000000 1 7 0 4000000000 0 ñandú 4 [1,"two",true,null,[0.1]]'
models=$XDG_CACHE_HOME/omarchy-ambient-qml/models/keeps
model() { compgen -G "$models/thing.*.model"; }
assert_eq "a model is made by another process and read whole" "$(keeps --poster "$scratch/keeps.png")" "kept made
$kept_read
$kept_read"
assert_eq "and only read from then on" "$(keeps --poster "$scratch/keeps.png")" "$kept_read"
first=$(model)
truncate -s 60 "$first"
assert_eq "a damaged model is made again" "$(keeps --poster "$scratch/keeps.png" | tail -1)" "$kept_read"
assert_eq "and is whole again" "$(keeps --poster "$scratch/keeps.png")" "$kept_read"
echo "// changed" >>"$scratch/keeps/scene.qml"
keeps --models >/dev/null
assert "a change to the scene makes its models again, and drops the old ones" \
  bash -c '[[ $(wc -l <<<"$1") == 1 && $1 != "$2" ]]' _ "$(model)" "$first"
# A file where the folder goes: not even root could write there.
rm -f "$(model)" && rmdir "$models" && : >"$models"
assert_eq "with nowhere to keep it, the scene makes it itself" "$(keeps --poster "$scratch/keeps.png")" "kept made
$kept_read"
rm -f "$models"
# On its own, without the bundled scenes.
mkdir -p "$scratch/solo/bin" "$scratch/solo/config/omarchy/ambient/sources"
cp "$AMBIENT" "$scratch/solo/bin/"
cp -r "$scratch/keeps" "$scratch/solo/config/omarchy/ambient/sources/keeps"
ahead() { XDG_CONFIG_HOME=$scratch/solo/config OMARCHY_AMBIENT_QML_BIN=$1 "$scratch/solo/bin/omarchy-ambient" models; }
ahead /bin/false
assert "a scene whose models fail is tried again" test ! -e "$XDG_CACHE_HOME/omarchy-ambient-qml/models.made"
ahead "$QML_BIN"
assert "omarchy-ambient models makes them ahead of time" test -s "$(model)"
assert_eq "so the scene never has to" "$(keeps --poster "$scratch/keeps.png")" "$kept_read"

# ------------------------------------------------------------ The bundled Quick 3D scenes
for conf in "$ROOT"/sources/*/scene.qml; do
  dir=${conf%/scene.qml}
  assert "${dir##*/} ships its poster and names its packages" \
    bash -c 'test -s "$1/poster.jpg" && grep -q "^packages=.*qt6-quick3d" "$1/source.conf"' _ "$dir"
  assert "${dir##*/} imports only modules that exist" \
    bash -c '[[ -z $(QML_IMPORT_PATH="$2" "$3" --check "$1" 2>&1) ]]' _ "$conf" "$fake_with3d" "$QML_BIN"
done
make -s -C "$ROOT" install-core DESTDIR="$scratch/pkg" PREFIX=/usr >/dev/null 2>&1
assert "the shared QML module is installed beside the runner" \
  test -f "$scratch/pkg/usr/lib/omarchy-ambient/qml-modules/Omarchy/Ambient/qmldir"
assert "a scene is installed with its shaders" \
  test -f "$scratch/pkg/usr/share/omarchy-ambient/sources/omarchy-monolith/sea.frag"
for dir in "$ROOT"/sources/*/; do
  [[ -f $dir/scene.qml ]] || continue
  id=$(basename "$dir")
  assert "$id is installed whole" diff -r -x src "$dir" "$scratch/pkg/usr/share/omarchy-ambient/sources/$id"
done
# In Vulkan the vertical axis of the screen points down (docs/creating-sources.md).
assert_eq "every Quick 3D scene can be drawn with Vulkan" \
  "$(for qml in "$ROOT"/sources/*/scene.qml; do grep -q GovernedView "$qml" && ! grep -qx 'graphics=auto' "${qml%/*}/source.conf" && echo "$qml"; done)" ""
assert_eq "no shader writes its own position upside down in Vulkan" \
  "$(grep -rnE 'POSITION *= *vec4\((VERTEX|spot)' --include=*.vert "$ROOT/sources" "$ROOT/qml" | grep -v NDC_Y_UP)" ""
assert "an installed scene finds the installed module" \
  bash -c '[[ -z $(QML_IMPORT_PATH="$2" "$1/lib/omarchy-ambient/omarchy-ambient-qml" --check "$1/share/omarchy-ambient/sources/omarchy-swarm/scene.qml" 2>&1) ]]' _ "$scratch/pkg/usr" "$fake_with3d"

# A scene with a broken shader or script still draws something: what it says
# while it draws is what tells. It takes a display with a GPU and Qt Quick 3D.
if [[ -S $display && -z ${CI:-} ]] && "$QML_BIN" --check "$ROOT/sources/omarchy-swarm/scene.qml" >/dev/null 2>&1; then
  mkdir -p "$scratch/drawn"
  draw() {
    local id
    id=$(basename "$1")
    # Each with its own shader cache: Qt makes them wait in line for a shared one.
    WAYLAND_DISPLAY=$5 XDG_CACHE_HOME=$4/cache-$id OMARCHY_AMBIENT_THEME_FILE=$2 QT_FORCE_STDERR_LOGGING=1 timeout 60 "$3" \
      --poster "$4/$id.png" --poster-ms 500 --size 160x90 "$1/scene.qml" >"$4/$id.log" 2>&1 || echo "exit $?: failed" >>"$4/$id.log"
  }
  # What a GovernedView does at each speed, told the frames instead of drawing them.
  mkdir -p "$scratch/governed"
  cat >"$scratch/governed/scene.qml" <<'QML'
import QtQuick
import Omarchy.Ambient
Item {
    id: all
    Component { id: one; GovernedView {} }
    function after(gaps) {
        const view = one.createObject(all);
        for (let i = 0; i < 181; ++i) ambient.drawn(1 / 60); // while its shaders compile
        const first = view.quality * view.pixels;
        gaps.forEach(dt => ambient.drawn(dt));
        const now = view.quality + "x" + view.pixels;
        view.destroy();
        return first + ">" + now;
    }
    Component.onCompleted: {
        const at = (fps, seconds) => new Array(Math.ceil(fps * seconds)).fill(1 / fps);
const still = [0.9, 0.9, 0.9, 0.9], few = at(52, 2.1), good = at(60, 23);
        console.log("governed", after(at(60, 2.1)), after(few), after(at(35, 2.1)), after(at(12, 2.1)), after(at(12, 2.1).concat(at(40, 4))),
            after(at(12, 2.1).concat(at(45, 6.5))), after(at(12, 2.1).concat(at(40, 4.5))), after(at(12, 9)), after([0.9].concat(at(60, 2.1), [0.9])), after(still), after(still.concat(still, [0.9])));
console.log("governed again", after(few.concat(good)), after(few.concat(good, few, good)), after(few.concat(good, few, good, good)));
        // Fewer pixels buy nothing: all of them again, and it stays, until it goes much slower.
        const idle = one.createObject(all), slowed = at(45, 13);
        at(60, 3.1).concat(slowed).forEach(dt => ambient.drawn(dt));
        const vain = idle.quality + "x" + idle.sharp;
        at(42, 60).forEach(dt => ambient.drawn(dt));
        const later = idle.quality + "x" + idle.sharp;
        idle.destroy();
        console.log("governed vain", vain, later, after(slowed.concat(at(30, 3))));
        // What is too much forever is tried less and less: at 23, 43, 83, 163 seconds and then every 320.
        const view = one.createObject(all);
        let tries = 0;
        view.sharpChanged.connect(() => { if (view.sharp === 1) ++tries; });
        for (let s = 0; s < 1500 * 60; ++s) ambient.drawn(1 / (view.sharp === 1 ? 50 : 60));
        // One good window after two bad ones is not a good while.
        const other = one.createObject(all);
        at(60, 3.1).concat(at(12, 2.1), at(60, 18), at(45, 4.1), at(60, 4)).forEach(dt => ambient.drawn(dt));
        const early = other.sharp;
        at(60, 26).forEach(dt => ambient.drawn(dt));
        const before = other.sharp;
        ambient.resumed(5);
        console.log("governed long", tries, early, before, other.sharp);
    }
}
QML
  governed=$(WAYLAND_DISPLAY=$display XDG_CACHE_HOME=$scratch/governed/cache OMARCHY_AMBIENT_THEME_FILE=$theme_file QT_FORCE_STDERR_LOGGING=1 \
    timeout 60 "$QML_BIN" --on-battery full --poster "$scratch/governed.png" --size 160x90 "$scratch/governed/scene.qml" 2>&1 | grep -o 'governed .*' | tr '\n' ' ')
  assert_eq "a view gives up pixels, then quality, as its speed asks for, none for a pause, and tries again" "$governed" "governed 2>2x1 2>2x0.85 2>2x0.72 2>2x0.6 2>2x0.6 2>1x0.6 2>0x0.5 2>0x0.5 2>2x1 2>2x0.6 2>0x0.5 governed again 2>2x1 2>2x0.85 2>2x1 governed vain 2x1 2x1 2>2x0.6 governed long 7 0.6 0.72 0.72 "
  export -f draw
  find "$ROOT"/sources/*/scene.qml -printf '%h\0' | xargs -0 -P 4 -I{} bash -c 'draw "$@"' _ {} "$theme_file" "$QML_BIN" "$scratch/drawn" "$display"
  for qml in "$ROOT"/sources/*/scene.qml; do
    id=$(basename "${qml%/*}")
    assert "$id draws without errors" bash -c \
      '[[ -s $1.png ]] && ! grep -iE "failed|Error|Unable to assign|is not defined|undefined" "$1.log"' _ "$scratch/drawn/$id"
  done
else
  echo "skip: the bundled scenes are not drawn (no display, or no Qt Quick 3D)"
fi

finish_tests
