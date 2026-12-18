#!/bin/bash

# Native SVG scenes & WebKitGTK animated SVG fallback: discovery, 1 ms engine
# classification, launch/preview routing, host.py svg-stage routing, and
# Kyoto Nocturne structural invariants.

source "$(dirname "$0")/lib.sh"

real_python=$(command -v python3)
builtin=$scratch/builtin
export OMARCHY_AMBIENT_PATH=$builtin

# Fake native SVG renderer: logs calls, succeeds on --check unless SVG_CHECK_FAIL=1.
fake_svg=$scratch/omarchy-ambient-svg
cat >"$fake_svg" <<EOF
#!/bin/bash
if [[ \$1 == --check ]]; then
  printf 'check %s\n' "\$2" >>'$scratch/svg.checks'
  exit \${SVG_CHECK_FAIL:-0}
fi
echo \$\$ >'$scratch/svg.pid'
printf '%s\n' "\$*" "\$OMARCHY_AMBIENT_OUTPUT" "\$OMARCHY_AMBIENT_PLACEMENT" \
  "\$OMARCHY_AMBIENT_FPS" "\$OMARCHY_AMBIENT_ON_BATTERY" "\$OMARCHY_AMBIENT_SOURCE" \
  "\$OMARCHY_AMBIENT_RECT" "\$LD_PRELOAD" "\$OMARCHY_AMBIENT_SETTING_REST_FPS" >>'$scratch/svg.runs'
exec sleep infinity
EOF
chmod +x "$fake_svg"
export OMARCHY_AMBIENT_SVG_BIN=$fake_svg

# python3 stub for WebKitGTK availability & host.py launch recording.
stub python3 "
[[ \$1 == -c ]] && exit \${WEB_READY:-0}
if [[ \$1 == */web/host.py ]]; then
  echo \$\$ >'$scratch/host.pid'
  printf '%s\n' \"\$*\" \"\$OMARCHY_AMBIENT_SOURCE_DIR\" \"\$OMARCHY_AMBIENT_SETTING_PAGE\" \
    \"\$OMARCHY_AMBIENT_SOURCE\" \"\$OMARCHY_AMBIENT_RECT\" \"\$OMARCHY_AMBIENT_OUTPUT\" >>'$scratch/host.runs'
  exec sleep infinity
fi
exec '$real_python' \"\$@\""

# ------------------------------------------------------------ Kyoto Nocturne SVG invariants
kyoto=$ROOT/sources/kyoto-nocturne
assert "kyoto-nocturne scene.svg exists and is under 35 KB" test -f "$kyoto/scene.svg" -a "$(wc -c <"$kyoto/scene.svg")" -lt 35000
assert "kyoto-nocturne has source.conf and poster.jpg" test -f "$kyoto/source.conf" -a -f "$kyoto/poster.jpg"
assert "kyoto-nocturne has zero feGaussianBlur or filter tags" bash -c "! grep -qiE '<feGaussianBlur|<filter' '$kyoto/scene.svg'"
assert "kyoto-nocturne L5-lantern-glow has no ,bass audio trigger" bash -c "grep -q 'id=\"L5-lantern-glow\"' '$kyoto/scene.svg' && ! grep -q ',bass' '$kyoto/scene.svg'"

"$real_python" - "$kyoto/scene.svg" <<'EOF'
import sys, xml.etree.ElementTree as ET
tree = ET.parse(sys.argv[1])
root = tree.getroot()
ns = {'svg': 'http://www.w3.org/2000/svg'}
layers = [el.attrib.get('id') for el in root if el.tag.endswith('}g') or el.tag == 'g']
expected = [
    'L1-sky-celestial',
    'L2-mountain-ridges',
    'L3-wrapping-mist',
    'L4-torii-observatory-ridge',
    'L5-lantern-glow',
    'L6-mirror-lake',
    'L7-foreground-pines',
]
assert layers == expected, f'layers mismatch: {layers}'
title = root.find('svg:title', ns)
assert title is not None and title.text == 'Kyoto Nocturne', f'title mismatch: {title}'
defs = root.find('svg:defs', ns)
grad_ids = {el.attrib.get('id') for el in defs}
for g in ('grad-sky', 'grad-horizon-dome', 'grad-valley-haze', 'grad-mist-band', 'grad-lantern-halo', 'grad-moon-halo', 'grad-lake-base'):
    assert g in grad_ids, f'missing gradient {g}'
EOF
assert "kyoto-nocturne parses as valid XML with exact 7 layers and 7 gradients" test $? -eq 0

# Native check succeeds even without WebKitGTK when omarchy-ambient-svg --check passes.
assert_eq "kyoto-nocturne checks ok natively even without WebKitGTK" "$(WEB_READY=1 "$AMBIENT" check "$kyoto" 2>&1)" "kyoto-nocturne: ok"

# ------------------------------------------------------------ 1 ms classification
eval "$(sed -n '/^ensure_dir() {/,/^}/p; /^GL_SCENES=/p; /^gl_bin() {/,/^}/p; /^gl_scene() {/,/^}/p; /^plain_scene() {/,/^}/p; /^loose_scene() {/,/^}/p; /^scene_defaults() {/,/^}/p; /^settings_lines() {/,/^}/p; /^load_settings() {/,/^}/p; /^setting_reply() {/,/^}/p; /^page_title_reply() {/,/^}/p; /^setting() {/,/^}/p; /^scene_page_reply() {/,/^}/p; /^scene_page() {/,/^}/p; /^page_source() {/,/^}/p; /^dir_shader() {/,/^}/p; /^scene_shader() {/,/^}/p; /^shader_ready() {/,/^}/p; /^web_source() {/,/^}/p; /^svg_bin() {/,/^}/p; /^remove_present() {/,/^}/p; /^svg_takes() {/,/^}/p; /^scene_engine() {/,/^}/p' "$AMBIENT")"
CONFIG_DIR=$XDG_CONFIG_HOME/omarchy/ambient

make_svg_scene() {
  local id=$1 conf=$2 body=$3
  mkdir -p "$builtin/$id"
  [[ -n $conf ]] && printf '%s\n' "$conf" >"$builtin/$id/source.conf"
  printf '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 100 100"><title>%s</title>%s</svg>\n' "$id" "$body" >"$builtin/$id/scene.svg"
}

make_svg_scene static-ok 'name=Static
page=scene.svg' '<rect width="100" height="100"/>'
assert_eq "static SVG routes to native svg engine" "$(scene_engine static-ok "$builtin/static-ok")" "svg"
assert_eq "kyoto-nocturne routes to native svg engine" "$(scene_engine kyoto-nocturne "$kyoto")" "svg"

# Negative control: <settings> must NOT trigger <set[[:space:]/>]
make_svg_scene neg-settings 'name=Settings
page=scene.svg' '<metadata><settings><mode>calm</mode></settings></metadata><rect width="10" height="10"/>'
assert_eq "<settings> tag does not trigger <set rule" "$(scene_engine neg-settings "$builtin/neg-settings")" "svg"

# Dynamic trigger matrix: every trigger must route to web without calling --check.
triggers=(
  "script|<script>alert(1)</script>"
  "animate|<rect><animate attributeName=\"x\" from=\"0\" to=\"10\" dur=\"2s\"/></rect>"
  "animateTransform|<g><animateTransform attributeName=\"transform\" type=\"rotate\" dur=\"3s\"/></g>"
  "set-space|<rect><set attributeName=\"fill\" to=\"red\" begin=\"1s\"/></rect>"
  "set-close|<set/>"
  "keyframes|<style>@keyframes pulse { from { opacity: 0; } to { opacity: 1; } }</style>"
  "animation-prop|<style>.a { animation: spin 2s linear infinite; }</style>"
  "animation-name|<style>.a { animation-name: fade; }</style>"
  "foreignObject|<foreignObject width=\"50\" height=\"50\"><div>hi</div></foreignObject>"
  "onload|<rect onload=\"init()\" width=\"10\" height=\"10\"/>"
  "onclick|<rect onclick=\"go()\" width=\"10\" height=\"10\"/>"
  "onbegin|<rect onbegin=\"go()\" width=\"10\" height=\"10\"/>"
  "onmouseover|<rect onmouseover=\"go()\" width=\"10\" height=\"10\"/>"
)
for item in "${triggers[@]}"; do
  name=${item%%|*}
  body=${item#*|}
  make_svg_scene "trig-$name" 'name=Trig
page=scene.svg' "$body"
  assert_eq "trigger $name routes to web" "$(scene_engine "trig-$name" "$builtin/trig-$name")" "web"
done

# <?xml-stylesheet processing instruction before <svg>
mkdir -p "$builtin/trig-xmlss"
printf 'name=XMLSS\npage=scene.svg\n' >"$builtin/trig-xmlss/source.conf"
printf '<?xml-stylesheet type="text/css" href="a.css"?>\n<svg xmlns="http://www.w3.org/2000/svg"/>\n' >"$builtin/trig-xmlss/scene.svg"
assert_eq "trigger xml-stylesheet routes to web" "$(scene_engine trig-xmlss "$builtin/trig-xmlss")" "web"

# Explicit engine overrides
make_svg_scene force-web 'name=ForceWeb
page=scene.svg
engine=web' '<rect width="10" height="10"/>'
assert_eq "engine=web overrides static SVG to web" "$(scene_engine force-web "$builtin/force-web")" "web"

make_svg_scene force-native 'name=ForceNative
page=scene.svg
engine=native' '<style>@keyframes spin { from{} to{} }</style>'
assert_eq "engine=native overrides animated SVG to svg" "$(scene_engine force-native "$builtin/force-native")" "svg"

mkdir -p "$CONFIG_DIR"
printf 'engine=web\n' >"$CONFIG_DIR/static-ok.conf"
assert_eq "user conf engine=web overrides source default" "$(scene_engine static-ok "$builtin/static-ok")" "web"
rm -f "$CONFIG_DIR/static-ok.conf"

# --check failure & missing binary fallbacks
# The fake renderer fails on demand; the real one fails only for another page
# or another build, so these start without what earlier checks remembered.
assert_eq "failed --check falls back to web" "$(XDG_CACHE_HOME=$scratch/cache-fail SVG_CHECK_FAIL=1 scene_engine static-ok "$builtin/static-ok")" "web"
# A page the renderer took is not parsed again until the page or the renderer changes.
taken=$scratch/cache-taken
checks() { scene_engine static-ok "$builtin/static-ok" >/dev/null; wc -l <"$scratch/svg.checks"; }
: >"$scratch/svg.checks"
assert_eq "a page the renderer took is checked once" "$(XDG_CACHE_HOME=$taken checks; XDG_CACHE_HOME=$taken checks)" $'1\n1'
assert_eq "and still drawn natively from what was remembered" "$(XDG_CACHE_HOME=$taken scene_engine static-ok "$builtin/static-ok")" "svg"
cp "$builtin/static-ok/scene.svg" "$scratch/static-ok.svg"
printf '<!-- edited -->\n' >>"$builtin/static-ok/scene.svg"
assert_eq "an edited page is checked again" "$(XDG_CACHE_HOME=$taken checks)" 2
cp "$scratch/static-ok.svg" "$builtin/static-ok/scene.svg"
touch -d '+1 second' "$fake_svg"
assert_eq "and so is every page after the renderer changes" "$(XDG_CACHE_HOME=$taken checks)" 3
: >"$scratch/svg.checks"
assert_eq "a page it refused is checked every time" "$(XDG_CACHE_HOME=$taken SVG_CHECK_FAIL=1 checks; XDG_CACHE_HOME=$taken SVG_CHECK_FAIL=1 checks)" $'1\n2'
sum=$(cksum <"$builtin/static-ok/scene.svg") && sum=${sum// /-}
rm -f "$taken/omarchy-ambient/svg-taken/$sum"
ln -s "$scratch/nowhere" "$taken/omarchy-ambient/svg-taken/$sum"
assert_eq "a link where it would remember is not trusted" "$(XDG_CACHE_HOME=$taken scene_engine static-ok "$builtin/static-ok")" "svg"
assert "and never written through" test ! -e "$scratch/nowhere"
assert_eq "missing svg binary falls back to web" "$(OMARCHY_AMBIENT_SVG_BIN=/nonexistent scene_engine static-ok "$builtin/static-ok")" "web"

# Non-page native run source returns empty
make_source "$builtin" native-prog 'name=Prog' 'exit 0'
assert_eq "native run source has empty scene_engine" "$(scene_engine native-prog "$builtin/native-prog" || true)" ""

# ------------------------------------------------------------ Discovery & list hygiene
web=$HOME/Wallpapers/Web
mkdir -p "$web/lantern" "$web/both-dir" "$web/selfname"
printf '<svg xmlns="http://www.w3.org/2000/svg"><title>Paper &amp; Lantern</title></svg>\n' >"$web/lantern/scene.svg"
printf '<html><title>HTML Wins Dir</title></html>\n' >"$web/both-dir/index.html"
printf '<svg xmlns="http://www.w3.org/2000/svg"><title>SVG Loses Dir</title></svg>\n' >"$web/both-dir/scene.svg"
printf '<svg xmlns="http://www.w3.org/2000/svg"><title>Loose Crane</title></svg>\n' >"$web/crane.svg"
printf '<html><title>HTML Wins Loose</title></html>\n' >"$web/tie.html"
printf '<svg xmlns="http://www.w3.org/2000/svg"><title>SVG Loses Loose</title></svg>\n' >"$web/tie.svg"
printf '<svg xmlns="http://www.w3.org/2000/svg"><title>Hidden Helper</title></svg>\n' >"$web/_helper.svg"
printf '<svg xmlns="http://www.w3.org/2000/svg"><title>Inner File</title></svg>\n' >"$web/selfname/selfname.svg"

: >"$scratch/svg.checks"
(
  unset OMARCHY_AMBIENT_PATH
  listed=$("$AMBIENT" list | cut -f1,2)
  assert "kyoto-nocturne is listed" grep -qxF $'Kyoto Nocturne\tkyoto-nocturne' <<<"$listed"
  assert "plain scene.svg folder uses its SVG <title>" grep -qxF $'Paper & Lantern\tlantern' <<<"$listed"
  assert "index.html wins tie over scene.svg in a folder" grep -qxF $'HTML Wins Dir\tboth-dir' <<<"$listed"
  assert "loose <id>.svg is listed with its <title>" grep -qxF $'Loose Crane\tcrane' <<<"$listed"
  assert "<id>.html wins tie over <id>.svg" grep -qxF $'HTML Wins Loose\ttie' <<<"$listed"
  assert "_helper.svg and folder-owned <id>.svg are excluded" test "$(grep -c -e '_helper' -e 'selfname' <<<"$listed")" == 0
  assert "list never calls omarchy-ambient-svg --check" test ! -s "$scratch/svg.checks"
  assert_eq "plain scene.svg folder passes check" "$("$AMBIENT" check "$web/lantern" 2>&1)" "lantern: ok"
)

# ------------------------------------------------------------ Supervisor launch & fallback
events=$scratch/events
mkfifo "$events"
stub systemctl 'exit 0'
stub socat "exec cat '$events'"
stub inotifywait 'exec sleep infinity'
stub owe 'exit 1'
monitors '[{"name":"eDP-1","width":2880,"height":1800,"scale":2,"refreshRate":120.0,"focused":true,"dpmsStatus":true,"activeWorkspace":{"id":1}}]'
workspaces '[{"id":1,"hasfullscreen":false}]'

exec 9<>"$events"
: >"$scratch/svg.runs"
"$AMBIENT" run static-ok >"$scratch/log1" 2>&1 &
sup=$!
assert "supervisor launches omarchy-ambient-svg directly for static SVG" eventually test -s "$scratch/svg.runs"
mapfile -t srun <"$scratch/svg.runs"
assert_eq "svg binary receives scene.svg path" "${srun[0]}" "$builtin/static-ok/scene.svg"
assert_eq "svg binary gets OMARCHY_AMBIENT_OUTPUT" "${srun[1]}" "eDP-1"
assert_eq "svg binary gets OMARCHY_AMBIENT_PLACEMENT" "${srun[2]}" "background"
assert_eq "svg binary gets OMARCHY_AMBIENT_FPS" "${srun[3]}" "auto"
assert_eq "svg binary gets OMARCHY_AMBIENT_ON_BATTERY" "${srun[4]}" "20fps"
assert_eq "svg binary gets OMARCHY_AMBIENT_SOURCE" "${srun[5]}" "static-ok"
assert_eq "svg binary does not get LD_PRELOAD layer shim" "${srun[7]}" ""
kill -TERM "$sup"
wait "$sup" 2>/dev/null
assert "native svg exits with supervisor" eventually bash -c "! kill -0 $(cat "$scratch/svg.pid") 2>/dev/null"

# rest_fps in source/user conf propagates as OMARCHY_AMBIENT_SETTING_REST_FPS to omarchy-ambient-svg
mkdir -p "$CONFIG_DIR"
printf 'rest_fps=15\n' >"$CONFIG_DIR/static-ok.conf"
: >"$scratch/svg.runs"
"$AMBIENT" run static-ok >"$scratch/log1b" 2>&1 &
sup=$!
assert "supervisor launches omarchy-ambient-svg with rest_fps=15" eventually test -s "$scratch/svg.runs"
mapfile -t srun15 <"$scratch/svg.runs"
assert_eq "svg binary receives OMARCHY_AMBIENT_SETTING_REST_FPS=15" "${srun15[8]}" "15"
kill -TERM "$sup"
wait "$sup" 2>/dev/null
rm -f "$CONFIG_DIR/static-ok.conf"

if [[ -r $ROOT/build/omarchy-ambient-layer.so ]]; then
  : >"$scratch/host.runs"
  XDG_CACHE_HOME=$scratch/cache-fail SVG_CHECK_FAIL=1 "$AMBIENT" run static-ok >"$scratch/log2" 2>&1 &
  sup=$!
  assert "supervisor falls back to host.py when --check fails" eventually test -s "$scratch/host.runs"
  mapfile -t hrun <"$scratch/host.runs"
  assert_eq "fallback host.py receives scene.svg page setting" "${hrun[2]}" "scene.svg"
  kill -TERM "$sup"
  wait "$sup" 2>/dev/null
  assert "fallback host exits with supervisor" eventually bash -c "! kill -0 $(cat "$scratch/host.pid") 2>/dev/null"
fi
exec 9>&-

# ------------------------------------------------------------ Preview routing
: >"$scratch/svg.runs"
WEB_READY=1 "$AMBIENT" preview static-ok DP-1 100,200,768,475 28 </dev/null >/dev/null 2>&1 &
prev=$!
assert "native SVG preview runs omarchy-ambient-svg even without WebKitGTK" eventually test -s "$scratch/svg.runs"
kill "$prev" 2>/dev/null
wait "$prev" 2>/dev/null
mapfile -t prun <"$scratch/svg.runs"
assert_eq "native preview passes <page> --preview <skew>" "${prun[0]}" "$builtin/static-ok/scene.svg --preview 28"
assert_eq "native preview passes OMARCHY_AMBIENT_OUTPUT" "${prun[1]}" "DP-1"
assert_eq "native preview passes OMARCHY_AMBIENT_SOURCE" "${prun[5]}" "static-ok"
assert_eq "native preview passes OMARCHY_AMBIENT_RECT" "${prun[6]}" "100,200,768,475"

# The native renderer costs a fraction of a browser: memory never holds it back.
: >"$scratch/svg.runs"
OMARCHY_AMBIENT_TEST_MEM_AVAIL_KB=65536 WEB_READY=1 "$AMBIENT" preview static-ok DP-1 100,200,768,475 28 </dev/null >/dev/null 2>&1 &
prev=$!
assert "native SVG preview runs however little memory is free" eventually test -s "$scratch/svg.runs"
kill "$prev" 2>/dev/null
wait "$prev" 2>/dev/null

if [[ -r $ROOT/build/omarchy-ambient-layer.so ]]; then
  : >"$scratch/host.runs"
  "$AMBIENT" preview trig-keyframes DP-1 100,200,768,475 28 </dev/null >/dev/null 2>&1 &
  prev=$!
  assert "animated SVG preview routes to web/host.py" eventually test -s "$scratch/host.runs"
  kill "$prev" 2>/dev/null
  wait "$prev" 2>/dev/null
  mapfile -t hprun <"$scratch/host.runs"
  assert_eq "animated SVG preview runs host.py --preview 28" "${hprun[0]}" "$ROOT/web/host.py --preview 28"
  assert_eq "animated SVG preview passes scene.svg page" "${hprun[2]}" "scene.svg"
  : >"$scratch/host.runs"
  assert_eq "an SVG scene WebKitGTK draws is refused a preview when memory is short" \
    "$(OMARCHY_AMBIENT_TEST_MEM_AVAIL_KB=65536 "$AMBIENT" preview trig-keyframes DP-1 100,200,768,475 28 </dev/null >/dev/null 2>&1; echo $?)" 3
  assert "and its host never starts" test ! -s "$scratch/host.runs"
fi

# ------------------------------------------------------------ host.py svg-stage routing & own_posters
mkdir -p "$scratch/gi/gi/repository" "$scratch/svgscene" "$scratch/looseweb"
cat >"$scratch/gi/gi/__init__.py" <<'EOF'
def require_version(*_): pass
EOF
cat >"$scratch/gi/gi/repository/__init__.py" <<'EOF'
from types import SimpleNamespace
Gdk = Gio = Gtk = WebKit2 = SimpleNamespace()
GLib = SimpleNamespace(unix_signal_add=None)
EOF
printf '<svg xmlns="http://www.w3.org/2000/svg"/>\n' >"$scratch/svgscene/scene.svg"
printf '<svg xmlns="http://www.w3.org/2000/svg"/>\n' >"$scratch/svgscene/my art.svg"
printf '<!doctype html>\n' >"$scratch/svgscene/index.html"
printf '<svg xmlns="http://www.w3.org/2000/svg"/>\n' >"$scratch/looseweb/crane.svg"
printf 'jpg' >"$scratch/looseweb/crane.jpg"

PYTHONPATH=$scratch/gi OMARCHY_AMBIENT_SOURCE=demo OMARCHY_AMBIENT_SOURCE_DIR=$scratch/svgscene \
  OMARCHY_AMBIENT_SETTING_PAGE=scene.svg "$real_python" - "$ROOT/web/host.py" >"$scratch/host-svg.out" 2>&1 <<'EOF'
import importlib.util, sys
from pathlib import Path
spec = importlib.util.spec_from_file_location('host', sys.argv[1])
host = importlib.util.module_from_spec(spec)
spec.loader.exec_module(host)
scene = host.Scene.__new__(host.Scene)
def say(name, ok): print(('ok   ' if ok else 'FAIL ') + name)
say('svg-stage.html resolves under _ambient/', scene.resolve('_ambient/svg-stage.html') == (host.HERE / 'svg-stage.html').resolve())
say('host.py is still blocked via _ambient/../', scene.resolve('_ambient/../host.py') is None)
say('svg page routes to svg-stage.html fragment', scene.page_uri() == 'ambient://scene/_ambient/svg-stage.html#scene.svg')
host.SETTINGS['page'] = 'my art.svg'
say('svg page fragment is URL-encoded', scene.page_uri() == 'ambient://scene/_ambient/svg-stage.html#my%20art.svg')
host.SETTINGS['page'] = 'index.html'
say('html page stays direct', scene.page_uri() == 'ambient://scene/index.html')
EOF
cat "$scratch/host-svg.out"
[[ $(grep -c '^ok' "$scratch/host-svg.out") == 5 ]] || failures=$((failures + 1))

PYTHONPATH=$scratch/gi OMARCHY_AMBIENT_SOURCE=crane OMARCHY_AMBIENT_SOURCE_DIR=$scratch/looseweb \
  OMARCHY_AMBIENT_SETTING_PAGE=crane.svg "$real_python" - "$ROOT/web/host.py" >"$scratch/host-loose.out" 2>&1 <<'EOF'
import importlib.util, sys
spec = importlib.util.spec_from_file_location('host', sys.argv[1])
host = importlib.util.module_from_spec(spec)
spec.loader.exec_module(host)
def say(name, ok): print(('ok   ' if ok else 'FAIL ') + name)
say('loose svg poster beside crane.svg is found by own_posters', any(p.name == 'crane.jpg' and p.is_file() for p in host.own_posters()))
say('poster_wanted is False when loose crane.jpg exists', not host.poster_wanted(host.ROOT / 'crane.svg'))
EOF
cat "$scratch/host-loose.out"
[[ $(grep -c '^ok' "$scratch/host-loose.out") == 2 ]] || failures=$((failures + 1))

# svg-stage.html contract checks
stage=$ROOT/web/svg-stage.html
assert "svg-stage.html forces preserveAspectRatio xMidYMid slice" grep -q 'xMidYMid slice' "$stage"
assert "svg-stage.html pauses and steps SMIL animations" bash -c "grep -q 'pauseAnimations' '$stage' && grep -q 'setCurrentTime' '$stage'"
assert "svg-stage.html pauses and steps Web Animations" grep -q 'getAnimations' "$stage"
assert "svg-stage.html uses overscanned translate3d parallax" bash -c "grep -q 'translate3d' '$stage' && grep -q '1.06' '$stage'"
assert "svg-stage.html injects --om- theme CSS variables" grep -q -- '--om-' "$stage"

# ------------------------------------------------------------ Real omarchy-ambient-svg binary & Cycle 3 C unit tests
real_svg_bin=$ROOT/build/omarchy-ambient-svg
if [[ -x $real_svg_bin ]]; then
  assert "real omarchy-ambient-svg --check validates kyoto-nocturne" \
    env OMARCHY_AMBIENT_SVG_CHECK_COVERAGE=0 "$real_svg_bin" --check "$kyoto/scene.svg"
  # Tanda 13: --check says what the renderer draws of each layer.
  coverage=$("$real_svg_bin" --check "$kyoto/scene.svg" 2>&1)
  printf '%s\n' "$coverage"
  assert "--check reports one coverage line a layer and a total" \
    test "$(grep -c '^layer ' <<<"$coverage")" -eq 7 -a "$(grep -c '^coverage: 7 layers' <<<"$coverage")" -eq 1
  assert "--check: Kyoto's sky is drawn without blending in 56 of its 64 cells" \
    grep -q '^layer 0 L1-sky-celestial: .* cells 64/64 .* unblended 56/64 draws 2 ' <<<"$coverage"
  assert "--check: Kyoto's torii skips its empty cells" \
    grep -q '^layer 3 L4-torii-observatory-ridge: .* cells 35/64 (45.3% culled)' <<<"$coverage"
  assert "--check: and so do its foreground pines" \
    grep -q '^layer 6 L7-foreground-pines: .* cells 35/64 (45.3% culled)' <<<"$coverage"
  assert "--check: the scrolling mist keeps every cell of the rows it shows in" \
    grep -q '^layer 2 L3-wrapping-mist: .* cells 64/64 ' <<<"$coverage"
  assert "--check prints no coverage with OMARCHY_AMBIENT_SVG_CHECK_COVERAGE=0" \
    test -z "$(OMARCHY_AMBIENT_SVG_CHECK_COVERAGE=0 "$real_svg_bin" --check "$kyoto/scene.svg" 2>&1)"
  assert "real omarchy-ambient-svg --check succeeds with OMARCHY_AMBIENT_SETTING_REST_FPS=0" \
    env OMARCHY_AMBIENT_SVG_CHECK_COVERAGE=0 OMARCHY_AMBIENT_SETTING_REST_FPS=0 "$real_svg_bin" --check "$kyoto/scene.svg"
  assert "real omarchy-ambient-svg --check succeeds with OMARCHY_AMBIENT_SETTING_REST_FPS=15" \
    env OMARCHY_AMBIENT_SVG_CHECK_COVERAGE=0 OMARCHY_AMBIENT_SETTING_REST_FPS=15 "$real_svg_bin" --check "$kyoto/scene.svg"
fi

if command -v cc >/dev/null && [[ -f $ROOT/build/wlr-layer-shell-unstable-v1-client.h ]]; then
  svg_deps=(librsvg-2.0 cairo libxml-2.0 egl glesv2 wayland-client wayland-egl)
  cat >"$scratch/svg-cycle3-unit.c" <<'EOF'
#define OMARCHY_AMBIENT_SVG_UNIT_TEST
#include "omarchy-ambient-svg.c"

static int g_fail = 0;
static void check(const char* name, bool ok) {
    printf("%s %s\n", ok ? "ok  " : "FAIL", name);
    if (!ok) g_fail++;
}

static App make_bg_app(const char* rest_env) {
    App app;
    memset(&app, 0, sizeof(app));
    app.hypr_fd = -1;
    app.timer_fd = -1;
    app.scale_120 = 120;
    app.int_scale = 1;
    app.logical_w = 1280;
    app.logical_h = 800;
    app.visible_pct = 100.0f;
    app.has_anim = true;
    app.has_parallax = true;
    app.battery_mode = BAT_MODE_20FPS;
    app.last_pointer_time = -10.0;
    app.rest_fps = parse_rest_fps_str(rest_env, 10, &app.has_custom_rest_fps);
    return app;
}

// The vertex shader's arithmetic for one grid vertex, in GL buffer pixels.
static void shade_vertex(const App* app, const GpuLayer* L, float aspect, float t,
                         float ax, float ay, float* out_x, float* out_y) {
    float px = L->rect_x + ax * L->rect_w, py = L->rect_y + ay * L->rect_h;
    if (L->sway_amp != 0.0f) {
        float wave = sinf(t * 6.2831853f * L->sway_hz + L->sway_phase) * L->sway_amp;
        if (L->anchor == 0) { float w = 1.0f - ay; px += wave * w * w; }
        else if (L->anchor == 1) { float w = ay; px += wave * w * w; }
        else if (L->anchor == 2) { float w = ax; py += wave * w * w; }
        else if (L->anchor == 3) { float w = 1.0f - ax; py += wave * w * w; }
        else { px += wave * (ay - 0.5f); }
    }
    float angle = L->spin * t;
    if (angle != 0.0f) {
        float cx = L->rect_x + 0.5f * L->rect_w, cy = L->rect_y + 0.5f * L->rect_h;
        float dx = (px - cx) * aspect, dy = py - cy;
        float ca = cosf(angle), sa = sinf(angle);
        px = cx + (dx * ca - dy * sa) / aspect;
        py = cy + dx * sa + dy * ca;
    }
    float sx = (px - 0.5f) * app->overscan + 0.5f + (app->gaze_x + app->ws_x) * L->depth;
    float sy = (py - 0.5f) * app->overscan + 0.5f + app->gaze_y * L->depth;
    *out_x = sx * (float)app->buf_w;
    *out_y = (float)app->buf_h - sy * (float)app->buf_h;
}

static float frand(float lo, float hi) {
    return lo + (hi - lo) * ((float)rand() / (float)RAND_MAX);
}

// The layer cache's helpers: what a rasterization through the cache put in
// a fresh memfd, read back whole; how many cache files a directory holds.
static uint8_t* cached_raster(const char* scene, const char* dir, int w, int h, size_t* len) {
    int fd = memfd_create("svg-cache-test", MFD_CLOEXEC);
    *len = 0;
    if (fd < 0) return NULL;
    uint8_t* out = NULL;
    if (om_rasterize_to_memfd_cached(fd, scene, w, h, false, false, "", dir) == 0) {
        struct stat st;
        if (fstat(fd, &st) == 0 && st.st_size > 0 && (out = malloc((size_t)st.st_size)) != NULL &&
            pread(fd, out, (size_t)st.st_size, 0) == st.st_size) {
            *len = (size_t)st.st_size;
        } else {
            free(out);
            out = NULL;
        }
    }
    close(fd);
    return out;
}

static int cache_files(const char* dir, char* last, size_t last_sz) {
    DIR* d = opendir(dir);
    if (!d) return 0;
    int n = 0;
    struct dirent* e;
    while ((e = readdir(d)) != NULL) {
        size_t l = strlen(e->d_name);
        if (l > 6 && strcmp(e->d_name + l - 6, ".omsvg") == 0) {
            n++;
            if (last) snprintf(last, last_sz, "%s/%s", dir, e->d_name);
        }
    }
    closedir(d);
    return n;
}

int main(int argc, char** argv) {
    // 1. OMARCHY_AMBIENT_SETTING_REST_FPS parsing & compute_target_fps
    App def = make_bg_app(NULL);
    check("unset OMARCHY_AMBIENT_SETTING_REST_FPS defaults to 10 AC / 6 battery",
          def.rest_fps == 10 && !def.has_custom_rest_fps &&
          compute_target_fps(&def, 0.0, true) == 10);
    def.cursor_over_window = true;
    def.visible_pct = 10.0f;
    check("unset rest_fps keeps 6 fps deep-rest when <20% visible",
          compute_target_fps(&def, 0.0, true) == 6);
    def.cursor_over_window = false;
    def.visible_pct = 100.0f;
    def.on_battery = true;
    check("unset rest_fps drops to 6 fps on battery at rest",
          compute_target_fps(&def, 0.0, true) == 6);

    App r0 = make_bg_app("0");
    check("OMARCHY_AMBIENT_SETTING_REST_FPS=0 disables AC rest clamp completely",
          r0.rest_fps == 0 && r0.has_custom_rest_fps &&
          compute_target_fps(&r0, 0.0, true) == 0);
    r0.cursor_over_window = true;
    r0.visible_pct = 5.0f;
    check("OMARCHY_AMBIENT_SETTING_REST_FPS=0 also disables <20% deep-rest clamp",
          compute_target_fps(&r0, 0.0, true) == 0);
    r0.cursor_over_window = false;
    r0.on_battery = true;
    check("OMARCHY_AMBIENT_SETTING_REST_FPS=0 keeps 20 fps battery cap without 6 fps rest drop",
          compute_target_fps(&r0, 0.0, true) == 20);

    App r15 = make_bg_app("15");
    check("OMARCHY_AMBIENT_SETTING_REST_FPS=15 sets 15 fps AC rest",
          r15.rest_fps == 15 && r15.has_custom_rest_fps &&
          compute_target_fps(&r15, 0.0, true) == 15);
    r15.cursor_over_window = true;
    r15.visible_pct = 10.0f;
    check("OMARCHY_AMBIENT_SETTING_REST_FPS=15 honors 15 fps on AC over windows",
          compute_target_fps(&r15, 0.0, true) == 15);
    r15.cursor_over_window = false;
    r15.on_battery = true;
    check("OMARCHY_AMBIENT_SETTING_REST_FPS=15 still caps battery rest at 6 fps",
          compute_target_fps(&r15, 0.0, true) == 6);

    // 2. No wake on wl_pointer.enter, >=2.0px motion filter, and <0.5s gaze-settled tail
    App p = make_bg_app(NULL);
    struct wl_surface* fake_surf = (struct wl_surface*)(uintptr_t)0x1234;
    p.surface = fake_surf;

    pointer_enter(&p, NULL, 1, fake_surf, wl_fixed_from_double(400.0), wl_fixed_from_double(300.0));
    check("wl_pointer.enter records position without setting pointer_active or waking",
          p.pointer_inside && p.pointer_has_pos && !p.pointer_active &&
          !p.need_redraw && compute_target_fps(&p, 0.0, true) == 10);

    pointer_motion(&p, NULL, 10, wl_fixed_from_double(400.0), wl_fixed_from_double(300.0));
    pointer_motion(&p, NULL, 20, wl_fixed_from_double(401.0), wl_fixed_from_double(300.5));
    check("synthetic enter motion and <2.0px jitter do not wake from rest",
          !p.pointer_active && !p.need_redraw && compute_target_fps(&p, 0.02, true) == 10);

    double t0 = now_monotonic();
    p.start_time = t0;
    p.last_frame_time = t0;
    pointer_motion(&p, NULL, 30, wl_fixed_from_double(1200.0), wl_fixed_from_double(700.0));
    double t_move = p.last_pointer_time;
    check("real pointer motion (>=2.0px) activates gaze and 60Hz uncapped cadence",
          p.pointer_active && p.need_redraw && compute_target_fps(&p, t_move, true) == 0);

    p.need_redraw = false;
    double settle_dt = -1.0;
    bool retriggered = false;
    for (int step = 1; step <= 600; step++) {
        double t = t_move + (double)step / 60.0;
        bool moving = step_physics(&p, t);
        int fps = compute_target_fps(&p, t, moving);
        if (settle_dt < 0.0 && fps == 10) {
            settle_dt = t - t_move;
        } else if (settle_dt >= 0.0 && fps != 10) {
            retriggered = true;
        }
    }
    check("active tail drops back to 10 fps rest in ~0.5-1.0s once gaze converges",
          settle_dt >= 0.5 && settle_dt < 1.0);
    check("gaze relaxation back to idle drift never re-triggers 60 fps oscillation",
          !retriggered && !p.pointer_active);

    // 3. memfd hole punching after layer uploads preserves unread boundary headers
    long pg_sys = sysconf(_SC_PAGESIZE);
    size_t pg = (pg_sys > 0) ? (size_t)pg_sys : 4096u;
    int mfd = memfd_create("svg-punch-test", MFD_CLOEXEC);
    size_t total = pg * 5 + 320;
    uint8_t* fill = (uint8_t*)calloc(1, total);
    memset(fill, 0xA5, total);
    size_t next_hdr_off = pg * 2 + 128; // Layer 2 header inside page 2 (shared with layer 1 tail!)
    const char magic_marker[16] = "NEXT_LAYER_HDR!";
    memcpy(fill + next_hdr_off, magic_marker, sizeof(magic_marker));
    bool wrote = om_write_all(mfd, fill, total);
    free(fill);

    struct stat st0, st1, st2;
    fstat(mfd, &st0);
    const uint8_t* map = (const uint8_t*)mmap(NULL, total, PROT_READ, MAP_PRIVATE, mfd, 0);
    size_t prev_punched = 0;
    punch_memfd_pages(mfd, &prev_punched, next_hdr_off, pg);
    fstat(mfd, &st1);
    bool hdr_intact = (map != MAP_FAILED) && (memcmp(map + next_hdr_off, magic_marker, sizeof(magic_marker)) == 0);
    if (map != MAP_FAILED) munmap((void*)map, total);
    size_t tail_end = ((total + pg - 1u) / pg) * pg;
    if (fallocate(mfd, FALLOC_FL_PUNCH_HOLE | FALLOC_FL_KEEP_SIZE,
                  (off_t)prev_punched, (off_t)(tail_end - prev_punched)) != 0) {}
    fstat(mfd, &st2);
    close(mfd);

    check("memfd hole punch immediately frees consumed pages and preserves shared boundary page header",
          wrote && prev_punched == pg * 2 && st0.st_blocks == 48 && st1.st_blocks == 32 &&
          hdr_intact && st2.st_blocks == 0);

    // 4. Visible rects that overlap become rects that cover the same pixels once
    srand(8);
    bool disjoint_ok = true, union_ok = true, fits_ok = true;
    for (int trial = 0; trial < 400; trial++) {
        RectI in[MAX_DAMAGE_RECTS], out[MAX_SCISSOR_RECTS];
        int n_in = 1 + rand() % 8;
        for (int i = 0; i < n_in; i++) {
            in[i] = (RectI){ rand() % 40, rand() % 40, 1 + rand() % 24, 1 + rand() % 24 };
        }
        int n_out = rects_make_disjoint(in, n_in, out, MAX_SCISSOR_RECTS);
        if (n_out < 0) { fits_ok = false; continue; }
        static unsigned char want[64][64], got[64][64];
        memset(want, 0, sizeof(want));
        memset(got, 0, sizeof(got));
        for (int i = 0; i < n_in; i++)
            for (int y = in[i].y; y < in[i].y + in[i].h; y++)
                for (int x = in[i].x; x < in[i].x + in[i].w; x++) want[y][x] = 1;
        for (int i = 0; i < n_out; i++) {
            if (out[i].w <= 0 || out[i].h <= 0) disjoint_ok = false;
            for (int y = out[i].y; y < out[i].y + out[i].h; y++)
                for (int x = out[i].x; x < out[i].x + out[i].w; x++) got[y][x]++;
        }
        for (int y = 0; y < 64; y++)
            for (int x = 0; x < 64; x++) {
                if (got[y][x] > 1) disjoint_ok = false;
                if ((got[y][x] != 0) != (want[y][x] != 0)) union_ok = false;
            }
    }
    check("overlapping visible rects are split so that no pixel is drawn twice", disjoint_ok && fits_ok);
    check("and the split rects cover exactly the pixels the originals did", union_ok);

    // At 1.5x, neighbours 300 px and 11 px wide round out to share a column.
    RectI shared[2] = { { 16, 0, 451, 300 }, { 466, 0, 305, 300 } }, split[MAX_SCISSOR_RECTS];
    int n_split = rects_make_disjoint(shared, 2, split, MAX_SCISSOR_RECTS);
    check("neighbouring rects that share a buffer column lose the shared column once",
          n_split == 2 && split[0].x == 16 && split[0].w == 451 && split[1].x == 467 && split[1].w == 304);

    RectI apart[3] = { { 0, 0, 10, 10 }, { 10, 0, 10, 10 }, { 0, 10, 20, 5 } };
    n_split = rects_make_disjoint(apart, 3, split, MAX_SCISSOR_RECTS);
    check("rects that never overlap are left as they are",
          n_split == 3 && memcmp(apart, split, sizeof(apart)) == 0);

    RectI many[MAX_DAMAGE_RECTS];
    for (int i = 0; i < MAX_DAMAGE_RECTS; i++) {
        // A lattice of long bars crossing each other shatters into more rects than fit.
        many[i] = (i % 2) ? (RectI){ 0, i * 10, 2000, 4 } : (RectI){ i * 10, 0, 4, 2000 };
    }
    check("more split rects than fit are refused, for one full pass instead",
          rects_make_disjoint(many, MAX_DAMAGE_RECTS, split, MAX_SCISSOR_RECTS) == -1);

    // 5. A layer is drawn only into the rects its quad can reach: the reach
    // holds every vertex the shader can place, at any time, sway and spin.
    App geo = make_bg_app(NULL);
    geo.buf_w = 2560;
    geo.buf_h = 1600;
    float geo_aspect = (float)geo.buf_w / (float)geo.buf_h;
    bool reach_ok = true, reach_tight = true;
    for (int trial = 0; trial < 3000 && reach_ok; trial++) {
        GpuLayer L;
        memset(&L, 0, sizeof(L));
        L.rect_w = frand(0.01f, 1.0f);
        L.rect_h = frand(0.01f, 1.0f);
        L.rect_x = frand(0.0f, 1.0f - L.rect_w);
        L.rect_y = frand(0.0f, 1.0f - L.rect_h);
        L.depth = frand(0.0f, 1.0f);
        if (trial % 3 == 1) {
            L.sway_amp = frand(-0.05f, 0.05f);
            L.sway_hz = frand(0.05f, 2.0f);
            L.sway_phase = frand(0.0f, 6.28f);
            L.anchor = rand() % 5;
        }
        if (trial % 4 == 3) L.spin = frand(-1.0f, 1.0f);
        geo.overscan = (trial % 2) ? 1.08f : 1.0f;
        geo.gaze_x = frand(-0.025f, 0.025f);
        geo.gaze_y = frand(-0.014f, 0.014f);
        geo.ws_x = frand(-0.012f, 0.012f);
        RectI reach = layer_bounds_px(&geo, &L, geo_aspect);
        float min_x = 1e9f, max_x = -1e9f, min_y = 1e9f, max_y = -1e9f;
        for (int k = 0; k < 6; k++) {
            float t = frand(0.0f, 600.0f);
            for (int gy = 0; gy <= GRID_N; gy++) {
                for (int gx = 0; gx <= GRID_N; gx++) {
                    float vx, vy;
                    shade_vertex(&geo, &L, geo_aspect, t, (float)gx / GRID_N, (float)gy / GRID_N, &vx, &vy);
                    if (vx < (float)reach.x || vx > (float)(reach.x + reach.w) ||
                        vy < (float)reach.y || vy > (float)(reach.y + reach.h)) reach_ok = false;
                    if (vx < min_x) min_x = vx;
                    if (vx > max_x) max_x = vx;
                    if (vy < min_y) min_y = vy;
                    if (vy > max_y) max_y = vy;
                }
            }
        }
        // A layer that neither sways nor spins reaches its own quad and 2 px more at most.
        if (L.sway_amp == 0.0f && L.spin == 0.0f &&
            ((float)reach.w > (max_x - min_x) + 4.5f || (float)reach.h > (max_y - min_y) + 4.5f)) reach_tight = false;
    }
    check("a layer's reach holds every vertex the shader places, swaying and spinning included", reach_ok);
    check("and is the layer's own quad when it does neither", reach_tight);

    GpuLayer corner;
    memset(&corner, 0, sizeof(corner));
    corner.rect_x = 0.05f; corner.rect_y = 0.05f; corner.rect_w = 0.2f; corner.rect_h = 0.2f;
    geo.overscan = 1.0f; geo.gaze_x = geo.gaze_y = geo.ws_x = 0.0f;
    RectI corner_reach = layer_bounds_px(&geo, &corner, geo_aspect);
    check("a small layer at the top left is not drawn into a rect at the bottom right",
          rects_intersect(corner_reach, (RectI){ 100, 1250, 500, 300 }) &&
          !rects_intersect(corner_reach, (RectI){ 1800, 0, 700, 600 }));

    // 6. Kyoto Nocturne: the sky stops where the lake hides it, and the lake
    // is opaque over everything the sky no longer draws, at the widest gaze.
    if (argc > 1) {
        int kfd = memfd_create("svg-kyoto-test", MFD_CLOEXEC);
        pid_t kpid = fork();
        if (kpid == 0) _exit(om_rasterize_to_memfd_child(kfd, argv[1], 1280, 800, false, false, ""));
        int kst = 0;
        waitpid(kpid, &kst, 0);
        struct stat ks;
        fstat(kfd, &ks);
        const uint8_t* km = (const uint8_t*)mmap(NULL, (size_t)ks.st_size, PROT_READ, MAP_PRIVATE, kfd, 0);
        OmMemfdHeader kh;
        memset(&kh, 0, sizeof(kh));
        float sky_bottom = 1.0f, lake_depth = 0.0f;
        int lake_opaque_from = -1;
        if (km != MAP_FAILED && WIFEXITED(kst) && WEXITSTATUS(kst) == 0) {
            memcpy(&kh, km, sizeof(kh));
            size_t off = sizeof(kh);
            for (uint32_t i = 0; i < kh.num_layers; i++) {
                OmMemfdLayer lh;
                memcpy(&lh, km + off, sizeof(lh));
                off += sizeof(lh);
                if (i == 0) sky_bottom = lh.rect_y + lh.rect_h;
                if (lh.shader == 1) {
                    const uint32_t* px = (const uint32_t*)(km + off);
                    int last_open = -1;
                    for (uint32_t y = 0; y < lh.tex_h; y++) {
                        for (uint32_t x = 0; x < lh.tex_w; x++) {
                            if ((px[(size_t)y * lh.tex_w + x] >> 24) != 0xffu) { last_open = (int)y; break; }
                        }
                    }
                    bool to_the_edges = lh.tex_w == kh.canvas_w &&
                                        (uint32_t)lrintf(lh.rect_y * (float)kh.canvas_h) + lh.tex_h == kh.canvas_h;
                    lake_depth = lh.depth;
                    lake_opaque_from = to_the_edges ? (int)lrintf(lh.rect_y * (float)kh.canvas_h) + last_open + 1 : -1;
                }
                off += lh.data_bytes;
            }
            munmap((void*)km, (size_t)ks.st_size);
        }
        close(kfd);
        check("Kyoto's sky layer ends above the lake: under 75% of the canvas, not all of it",
              kh.num_layers == 7 && sky_bottom > 0.70f && sky_bottom < 0.75f);
        // The pointer moves a layer by 0.014 of the screen times its depth at most.
        float drift_rows = 0.014f * lake_depth / (kh.overscan > 0.0f ? kh.overscan : 1.0f) * (float)kh.canvas_h;
        check("and the lake is opaque over all the sky no longer draws, wherever the pointer is",
              lake_opaque_from >= 0 &&
              (float)lake_opaque_from + drift_rows + 2.0f < sky_bottom * (float)kh.canvas_h - 4.0f);
    }

    // 7. Round 6: EGL_EXT_buffer_age 4-buffer AGX swapchain guard, XRGB8888 selection, and still crossfade decode
    check("has_egl_ext matches exact extension tokens without substring false positives",
          has_egl_ext("EGL_KHR_image EGL_EXT_buffer_age EGL_KHR_swap_buffers_with_damage", "EGL_EXT_buffer_age") &&
          has_egl_ext("EGL_KHR_partial_update", "EGL_KHR_partial_update") &&
          !has_egl_ext("EGL_EXT_buffer_age_fake", "EGL_EXT_buffer_age") &&
          !has_egl_ext("MY_EGL_EXT_buffer_age", "EGL_EXT_buffer_age"));

    check("4-buffer AGX swapchain (age=4) forces full redraw until all 4 buffers saw latest rects",
          !should_scissor_for_buffer_age(true, true, 0, 10, 0) &&
          !should_scissor_for_buffer_age(true, false, 1, 10, 0) &&
          !should_scissor_for_buffer_age(true, true, 4, 0, 0) &&
          !should_scissor_for_buffer_age(true, true, 4, 1, 0) &&
          !should_scissor_for_buffer_age(true, true, 4, 2, 0) &&
          !should_scissor_for_buffer_age(true, true, 4, 3, 0) &&
          should_scissor_for_buffer_age(true, true, 4, 4, 0) &&
          should_scissor_for_buffer_age(true, true, 1, 1, 0) &&
          !should_scissor_for_buffer_age(false, false, 0, 10, 1) &&
          should_scissor_for_buffer_age(false, false, 0, 0, 0));

    const EGLint mixed_alphas[3] = { 8, 0, 8 };
    const EGLint only_rgba[2] = { 8, 8 };
    const EGLint only_xrgb[1] = { 0 };
    check("non-preview picks XRGB8888 (alpha=0) first and falls back to alpha=8; preview requires alpha>=8",
          preferred_egl_alpha_size(false) == 0 &&
          preferred_egl_alpha_size(true) == 8 &&
          select_egl_config_index(mixed_alphas, 3, false) == 1 &&
          select_egl_config_index(only_rgba, 2, false) == 0 &&
          select_egl_config_index(mixed_alphas, 3, true) == 0 &&
          select_egl_config_index(only_xrgb, 1, true) == -1);

    check("OMARCHY_AMBIENT_FROM_STILL defaults fade_in_ms to 300 ms and honors explicit overrides",
          resolve_initial_fade_ms(NULL, NULL) == 0 &&
          resolve_initial_fade_ms(NULL, "/tmp/prev.ppm") == 300 &&
          resolve_initial_fade_ms("", "/tmp/prev.jpg") == 300 &&
          resolve_initial_fade_ms("450", "/tmp/prev.jpg") == 450 &&
          resolve_initial_fade_ms("0", "/tmp/prev.jpg") == 0 &&
          still_crossfade_smoothstep(0.0, 300) == 0.0f &&
          fabsf(still_crossfade_smoothstep(150.0, 300) - 0.5f) < 1e-6f &&
          still_crossfade_smoothstep(300.0, 300) == 1.0f);

    // Cover-crop decode of a wide 40x10 P6 PPM (left=red, center=green, right=blue) into 10x10 still_memfd
    char ppm_path[] = "/tmp/om-svg-still-XXXXXX";
    int pfd = mkstemp(ppm_path);
    bool still_crop_ok = false;
    if (pfd >= 0) {
        const char* phdr = "P6\n40 10\n255\n";
        bool pw = om_write_all(pfd, phdr, strlen(phdr));
        uint8_t row[40 * 3];
        for (int x = 0; x < 40; x++) {
            row[x * 3 + 0] = (x < 10) ? 255 : 0;
            row[x * 3 + 1] = (x >= 10 && x < 30) ? 255 : 0;
            row[x * 3 + 2] = (x >= 30) ? 255 : 0;
        }
        for (int y = 0; y < 10 && pw; y++) pw = om_write_all(pfd, row, sizeof(row));
        close(pfd);

        int sfd = memfd_create("svg-still-unit", MFD_CLOEXEC);
        if (pw && sfd >= 0 && om_decode_still_to_memfd(sfd, ppm_path, 10, 10)) {
            struct stat sst;
            if (fstat(sfd, &sst) == 0 && (size_t)sst.st_size == sizeof(OmStillMemfdHeader) + 400u) {
                const uint8_t* sm = (const uint8_t*)mmap(NULL, (size_t)sst.st_size, PROT_READ, MAP_PRIVATE, sfd, 0);
                if (sm != MAP_FAILED) {
                    OmStillMemfdHeader sh;
                    memcpy(&sh, sm, sizeof(sh));
                    const uint8_t* spx = sm + sizeof(sh);
                    // Center pixel (5, 5) must come from green center band with opaque alpha=255
                    const uint8_t* mid = spx + (5 * 10 + 5) * 4;
                    // Left edge pixel (0, 5) of 10x10 crop maps to x=15 in 40x10 (still inside green center, red cropped out!)
                    const uint8_t* left_cropped = spx + (5 * 10 + 0) * 4;
                    still_crop_ok = (sh.magic == OM_SVG_STILL_MAGIC && sh.width == 10 && sh.height == 10 &&
                                     sh.data_bytes == 400u &&
                                     mid[0] == 0 && mid[1] == 255 && mid[2] == 0 && mid[3] == 255 &&
                                     left_cropped[0] == 0 && left_cropped[1] == 255 && left_cropped[2] == 0 && left_cropped[3] == 255);
                    munmap((void*)sm, (size_t)sst.st_size);
                }
            }
        }
        if (sfd >= 0) close(sfd);

        // The decoded still is kept beside the layers: a miss writes one file
        // with the bytes the decoder wrote, a hit hands the same bytes back,
        // and a rewritten still is another key.
        char sdir[] = "/tmp/om-svg-still-cache-XXXXXX";
        bool still_cache_ok = false;
        if (mkdtemp(sdir)) {
            size_t n_plain = 0, n_miss = 0, n_hit = 0, n_edit = 0;
            uint8_t *plain = NULL, *miss = NULL, *hit = NULL, *edit = NULL;
            OmLayerKey k1, k2;
            bool keyed = om_still_cache_key(&k1, ppm_path, 10, 10);
            for (int pass = 0; pass < 3; pass++) {
                int cfd = memfd_create("svg-still-cache", MFD_CLOEXEC);
                bool ok = cfd >= 0 && (pass == 0 ? om_decode_still_to_memfd(cfd, ppm_path, 10, 10)
                                                 : om_decode_still_to_memfd_cached(cfd, ppm_path, 10, 10, sdir, &k1));
                struct stat cst;
                uint8_t* buf = NULL;
                if (ok && fstat(cfd, &cst) == 0 && (buf = malloc((size_t)cst.st_size)) != NULL &&
                    pread(cfd, buf, (size_t)cst.st_size, 0) == cst.st_size) {
                    if (pass == 0) { plain = buf; n_plain = (size_t)cst.st_size; }
                    else if (pass == 1) { miss = buf; n_miss = (size_t)cst.st_size; }
                    else { hit = buf; n_hit = (size_t)cst.st_size; }
                } else {
                    free(buf);
                }
                if (cfd >= 0) close(cfd);
            }
            int files_one = cache_files(sdir, NULL, 0);
            // Rewrite the still with other pixels: its mtime/ctime/inode data change.
            struct timespec pause = { 0, 20000000 };
            nanosleep(&pause, NULL);
            int rfd = open(ppm_path, O_WRONLY | O_TRUNC);
            if (rfd >= 0) {
                const char* phdr2 = "P6\n40 10\n255\n";
                uint8_t grey[40 * 3];
                memset(grey, 0x80, sizeof(grey));
                bool wok = om_write_all(rfd, phdr2, strlen(phdr2));
                for (int y = 0; y < 10 && wok; y++) wok = om_write_all(rfd, grey, sizeof(grey));
                close(rfd);
            }
            bool keyed2 = om_still_cache_key(&k2, ppm_path, 10, 10);
            int efd = memfd_create("svg-still-edit", MFD_CLOEXEC);
            struct stat est;
            if (efd >= 0 && om_decode_still_to_memfd_cached(efd, ppm_path, 10, 10, sdir, &k2) &&
                fstat(efd, &est) == 0 && (edit = malloc((size_t)est.st_size)) != NULL &&
                pread(efd, edit, (size_t)est.st_size, 0) == est.st_size) {
                n_edit = (size_t)est.st_size;
            }
            if (efd >= 0) close(efd);
            OmLayerKey k3;
            still_cache_ok = keyed && keyed2 && n_plain > 0 &&
                             n_miss == n_plain && memcmp(plain, miss, n_plain) == 0 &&
                             n_hit == n_plain && memcmp(plain, hit, n_plain) == 0 && files_one == 1 &&
                             (k1.a != k2.a || k1.b != k2.b) && n_edit == n_plain && memcmp(plain, edit, n_plain) != 0 &&
                             cache_files(sdir, NULL, 0) == 2 &&
                             !om_still_cache_key(&k3, "/nonexistent/still.ppm", 10, 10);
            free(plain);
            free(miss);
            free(hit);
            free(edit);
            // Only the cache files this test wrote, by name; then the directory.
            DIR* d = opendir(sdir);
            struct dirent* e;
            while (d && (e = readdir(d)) != NULL) {
                if (e->d_name[0] != '.') unlinkat(dirfd(d), e->d_name, 0);
            }
            if (d) closedir(d);
            rmdir(sdir);
        }
        check("still cache: a miss stores the decoder's bytes, a hit returns them, a rewritten still is another key",
              still_cache_ok);
        unlink(ppm_path);
    }
    int bad_sfd = memfd_create("svg-still-bad", MFD_CLOEXEC);
    bool bad_rejected = !om_decode_still_to_memfd(bad_sfd, "/nonexistent/still.ppm", 10, 10);
    if (bad_sfd >= 0) close(bad_sfd);
    check("om_decode_still_to_memfd cover-crops still image to opaque RGBA8888 and rejects missing files",
          still_crop_ok && bad_rejected);

    // 8. Tanda 13: the active-FPS governor. Levels are divisors of the panel's rate.
    int dv[GOV_MAX_LEVELS];
    int n60 = gov_build_levels(60.0, dv);
    bool lv60 = n60 == 3 && dv[0] == 1 && dv[1] == 2 && dv[2] == 3;
    int n5995 = gov_build_levels(59.95, dv);
    bool lv5995 = n5995 == 3 && dv[0] == 1 && dv[2] == 3;
    int n75 = gov_build_levels(75.0, dv);
    bool lv75 = n75 == 3 && dv[0] == 1 && dv[2] == 3;
    check("a panel up to 75 Hz runs at its own rate, then /2 and /3, never under 20 fps (60: 60/30/20)",
          lv60 && lv5995 && lv75);
    int n120 = gov_build_levels(120.0, dv);
    bool lv120 = n120 == 4 && dv[0] == 2 && dv[1] == 3 && dv[2] == 4 && dv[3] == 5;
    int n144 = gov_build_levels(144.0, dv);
    bool lv144 = n144 == 4 && dv[0] == 2 && dv[3] == 5;
    int n165 = gov_build_levels(165.0, dv);
    bool lv165 = n165 == 4 && dv[0] == 3 && dv[3] == 6;
    int n240 = gov_build_levels(240.0, dv);
    bool lv240 = n240 == 4 && dv[0] == 4 && dv[3] == 7;
    int n24 = gov_build_levels(24.0, dv);
    bool lv24 = n24 == 1 && dv[0] == 1;
    int n0 = gov_build_levels(0.0, dv);
    check("a faster panel is capped at a divisor: 120 -> 60/40/30/24, 144 -> 72.., 165 -> 55.., 240 -> 60..",
          lv120 && lv144 && lv165 && lv240 && lv24 && n0 == 3);

    check("the governor is armed for --fps auto, off for --fps N and previews, and the env says otherwise",
          governor_wanted(NULL, 0, false) && governor_wanted("", 0, false) &&
          !governor_wanted(NULL, 60, false) && !governor_wanted(NULL, 0, true) &&
          governor_wanted("1", 60, false) && !governor_wanted("0", 0, false) &&
          !governor_wanted("1", 0, true) && governor_wanted("junk", 0, false) && !governor_wanted("junk", 30, false));
    check("the refresh rate is the output's mode, else OMARCHY_AMBIENT_REFRESH, else 60",
          resolve_refresh_hz(119880, "60") == 119.88 && resolve_refresh_hz(0, "143.97") == 143.97 &&
          resolve_refresh_hz(0, NULL) == 60.0 && resolve_refresh_hz(0, "bogus") == 60.0);

    FpsGovernor g60, g120, goff;
    gov_init(&g60, 60.0, true);
    gov_init(&g120, 120.0, true);
    gov_init(&goff, 120.0, false);
    check("auto on a 60 Hz panel follows the compositor's frames; on 120 Hz it is 60, governor armed or not",
          gov_active_cap(&g60, 0) == 0 && gov_active_cap(&g120, 0) == 60 && gov_active_cap(&goff, 0) == 60);
    g120.level = 1;
    check("an explicit --fps N is kept as it is unarmed, and is the ceiling of an armed governor",
          gov_active_cap(&goff, 120) == 120 && gov_active_cap(&goff, 30) == 30 &&
          gov_active_cap(&g120, 120) == 40 && gov_active_cap(&g120, 30) == 30);
    g120.level = 0;

    App hi = make_bg_app("0");
    gov_init(&hi.gov, 120.0, true);
    check("an active scene on a 120 Hz panel draws 60 frames a second",
          compute_target_fps(&hi, 0.0, true) == 60 && hi.fps_class == FPS_CLASS_ACTIVE);
    hi.rest_fps = 10;
    check("and its rest rate is counted as rest, not as the governor's",
          compute_target_fps(&hi, 0.0, true) == 10 && hi.fps_class == FPS_CLASS_REST);
    hi.is_screensaver = true;
    check("a screensaver follows the governor's level too",
          compute_target_fps(&hi, 0.0, true) == 60 && hi.fps_class == FPS_CLASS_ACTIVE);
    hi.gov.level = 2;
    check("down to the level it was lowered to", compute_target_fps(&hi, 0.0, true) == 30);

    // The model: a frame costs the same at any rate.
    gov_init(&g120, 120.0, true);
    GovAction a1 = gov_feed(&g120, 45.0, 5.0, 60.0);
    GovAction a2 = gov_feed(&g120, 45.0, 5.0, 60.0);
    check("over budget once holds; twice goes straight to the fastest level projected under 35 %",
          a1 == GOV_HOLD && a2 == GOV_DOWN && g120.level == 1 && gov_level_fps(&g120, 1) == 40.0);
    gov_init(&g120, 120.0, true);
    GovAction a3 = gov_feed(&g120, 80.0, 5.0, 60.0);
    check("half again over budget drops at once, as far as the model says (80 % at 60 -> 24 fps)",
          a3 == GOV_DOWN && g120.level == 3);
    gov_init(&g120, 120.0, true);
    gov_feed(&g120, -1.0, 50.0, 60.0);
    GovAction a4 = gov_feed(&g120, -1.0, 50.0, 60.0);
    check("the process's own CPU counts alone when no GPU meter exists (50 % at 60 -> 40 fps)",
          a4 == GOV_DOWN && g120.level == 1);
    gov_init(&g120, 120.0, true);
    check("with nothing measured the level stays", gov_feed(&g120, -1.0, -1.0, 60.0) == GOV_HOLD && g120.level == 0);
    gov_init(&goff, 120.0, false);
    check("an unarmed governor never moves", gov_feed(&goff, 99.0, 99.0, 60.0) == GOV_HOLD &&
          gov_feed(&goff, 99.0, 99.0, 60.0) == GOV_HOLD && goff.level == 0);

    gov_init(&g120, 120.0, true);
    g120.level = 2; // 30 fps
    bool held = true;
    for (int i = 0; i < GOV_STEP_UP_SAMPLES - 1; i++) held = held && gov_feed(&g120, 15.0, 5.0, 30.0) == GOV_HOLD;
    GovAction up = gov_feed(&g120, 15.0, 5.0, 30.0);
    check("ten clean seconds at 0.55 of the budget or less step one level up (30 -> 40)",
          held && up == GOV_UP && g120.level == 1);
    g120.level = 2;
    g120.clean_samples = 0;
    for (int i = 0; i < 6; i++) gov_feed(&g120, 15.0, 5.0, 30.0);
    gov_feed(&g120, 25.0, 5.0, 30.0); // under budget, over 0.55 of it
    bool reset_ok = g120.clean_samples == 0 && g120.level == 2;
    for (int i = 0; i < GOV_STEP_UP_SAMPLES - 1; i++) gov_feed(&g120, 15.0, 5.0, 30.0);
    check("a second over 0.55 of the budget starts the ten over", reset_ok && g120.level == 2 &&
          gov_feed(&g120, 15.0, 5.0, 30.0) == GOV_UP);
    gov_init(&g60, 60.0, true);
    g60.level = 1; // 30 fps, the next is 60
    bool never = true;
    for (int i = 0; i < 40; i++) never = never && gov_feed(&g60, 18.5, 5.0, 30.0) == GOV_HOLD;
    check("no step up to a level the model puts over budget (18.5 % at 30 is 37 % at 60)",
          never && g60.level == 1);

    gov_init(&g60, 60.0, true);
    g60.level = 2;
    GovAction s1 = gov_feed(&g60, 50.0, 5.0, 20.0);
    GovAction s2 = gov_feed(&g60, 50.0, 5.0, 20.0);
    GovAction s3 = gov_feed(&g60, 50.0, 5.0, 20.0);
    check("at the floor and still over budget: the slow class, once",
          s1 == GOV_HOLD && s2 == GOV_DOWN && g60.slow_class && g60.level == 2 && s3 == GOV_HOLD);
    App budget = make_bg_app(NULL);
    bool b_ac = pixel_budget_px(&budget) == 2560.0 * 1440.0;
    budget.gov.slow_class = true;
    bool b_slow = pixel_budget_px(&budget) == 1920.0 * 1080.0;
    budget.gov.slow_class = false;
    budget.on_battery = true;
    check("the pixel budget is 1440p on AC and 1080p on battery or in the slow class",
          b_ac && b_slow && pixel_budget_px(&budget) == 1920.0 * 1080.0);
    for (int i = 0; i < 2 * GOV_STEP_UP_SAMPLES; i++) gov_feed(&g60, 4.0, 2.0, gov_level_fps(&g60, g60.level));
    bool forgiven = g60.level == 0 && !g60.slow_class;
    g60.level = 2;
    gov_feed(&g60, 50.0, 5.0, 20.0);
    gov_feed(&g60, 50.0, 5.0, 20.0);
    for (int i = 0; i < 2 * GOV_STEP_UP_SAMPLES; i++) gov_feed(&g60, 4.0, 2.0, gov_level_fps(&g60, g60.level));
    check("a first slow class is forgiven back at the top rate; a second one stays",
          forgiven && g60.level == 0 && g60.slow_class && g60.slow_strikes == 2);

    // A second of frames: all active, all rest, or nothing to measure.
    FpsGovernor w;
    gov_init(&w, 60.0, true);
    double wdt = 0.0, wfps = 0.0;
    bool w_primed = gov_window_frame(&w, 100.0, FPS_CLASS_ACTIVE, &wdt, &wfps) == GOV_SAMPLE_PRIMED;
    int w_kind = GOV_SAMPLE_NONE, w_early = 0;
    for (int i = 1; i <= 30; i++) {
        w_kind = gov_window_frame(&w, 100.0 + (double)i / 30.0, FPS_CLASS_ACTIVE, &wdt, &wfps);
        if (i < 30 && w_kind != GOV_SAMPLE_NONE) w_early++;
    }
    check("thirty active frames in a second are one active sample at 30 fps",
          w_primed && w_early == 0 && w_kind == GOV_SAMPLE_ACTIVE && fabs(wdt - 1.0) < 1e-9 && fabs(wfps - 30.0) < 1e-6);
    for (int i = 1; i <= 10; i++) w_kind = gov_window_frame(&w, 101.0 + (double)i / 10.0, FPS_CLASS_REST, &wdt, &wfps);
    bool w_rest = w_kind == GOV_SAMPLE_REST && fabs(wfps - 10.0) < 1e-6;
    for (int i = 1; i <= 10; i++)
        w_kind = gov_window_frame(&w, 102.0 + (double)i / 10.0, i < 5 ? FPS_CLASS_REST : FPS_CLASS_ACTIVE, &wdt, &wfps);
    bool w_mixed = w_kind == GOV_SAMPLE_MIXED;
    for (int i = 1; i <= 4; i++) w_kind = gov_window_frame(&w, 103.0 + (double)i / 4.0, FPS_CLASS_ACTIVE, &wdt, &wfps);
    check("a second of rest frames is a rest sample; a mixed one, or one of too few frames, measures nothing",
          w_rest && w_mixed && w_kind == GOV_SAMPLE_MIXED);
    bool w_stale = gov_window_frame(&w, 110.0, FPS_CLASS_ACTIVE, &wdt, &wfps) == GOV_SAMPLE_PRIMED;
    bool w_other = gov_window_frame(&w, 110.1, FPS_CLASS_OTHER, &wdt, &wfps) == GOV_SAMPLE_NONE && !w.primed;
    check("a pause starts the second over, and frames that are neither (battery, a fade) end it",
          w_stale && w_other);

    // 9. GpuMeter, on sysfs trees of this test's own (argv[2]).
    if (argc > 2) {
        char mp[PATH_MAX];
        #define METER_WRITE(rel, text) do { \
            snprintf(mp, sizeof(mp), "%s/%s", argv[2], rel); \
            FILE* mf = fopen(mp, "w"); \
            if (mf) { fputs(text, mf); fclose(mf); } \
        } while (0)
        char root[PATH_MAX];
        GpuMeter gm;

        snprintf(root, sizeof(root), "%s/drm-rc6", argv[2]);
        gpu_meter_open(&gm, root);
        bool rc6_found = gm.kind == GPU_METER_RC6 && gm.n_fds == 2;
        gpu_meter_prime(&gm, 10.0);
        double frozen1 = gpu_meter_raw_sample(&gm, 11.0);
        double frozen2 = gpu_meter_raw_sample(&gm, 12.0);
        METER_WRITE("drm-rc6/card1/gt/gt0/rc6_residency_ms", "5700\n");  // +700 ms idle
        METER_WRITE("drm-rc6/card1/gt/gt0/rc6p_residency_ms", "200\n");  // +100 ms idle
        double busy20 = gpu_meter_raw_sample(&gm, 13.0);
        double busy100 = gpu_meter_raw_sample(&gm, 14.0); // advanced before: a still counter is a busy GPU now
        METER_WRITE("drm-rc6/card1/gt/gt0/rc6_residency_ms", "100\n");   // the counter went back
        double went_back = gpu_meter_raw_sample(&gm, 15.0);
        check("Intel: rc6 + rc6p residencies are found under card*/gt/gt0 and read through open descriptors",
              rc6_found && fabs(busy20 - 20.0) < 1e-6 && busy100 == 100.0);
        check("an RC6 counter that never advanced measures nothing, and neither does one that went back",
              frozen1 < 0.0 && frozen2 < 0.0 && went_back < 0.0);
        gpu_meter_set_baseline(&gm, 3.0);
        bool base_low = gm.baseline == 3.0 && gpu_meter_net(&gm, 50.0) == 47.0 && fabs(gpu_meter_net(&gm, 3.5) - 0.7) < 1e-9;
        gpu_meter_set_baseline(&gm, 60.0);
        check("the rest baseline is taken off, 8 % at most, and a fifth of a reading always counts",
              base_low && gm.baseline == GPU_METER_MAX_BASELINE && gpu_meter_net(&gm, 50.0) == 42.0 &&
              gpu_meter_net(&gm, -1.0) < 0.0);
        gpu_meter_close(&gm);

        snprintf(root, sizeof(root), "%s/drm-amd", argv[2]);
        gpu_meter_open(&gm, root);
        bool amd_ok = gm.kind == GPU_METER_BUSY_PERCENT && gpu_meter_raw_sample(&gm, 1.0) == 37.0;
        METER_WRITE("drm-amd/card0/device/gpu_busy_percent", "91\n");
        amd_ok = amd_ok && gpu_meter_raw_sample(&gm, 2.0) == 91.0;
        gpu_meter_close(&gm);
        snprintf(root, sizeof(root), "%s/drm-agx", argv[2]);
        gpu_meter_open(&gm, root);
        bool agx_ok = gm.kind == GPU_METER_AGX;
        gpu_meter_prime(&gm, 1.0);
        METER_WRITE("drm-agx/card0/device/agx_stats", "frames: 9\nbusy_ns: 1250000000\nidle_ns: 3\n"); // +0.25 s
        agx_ok = agx_ok && fabs(gpu_meter_raw_sample(&gm, 2.0) - 25.0) < 1e-6;
        gpu_meter_close(&gm);
        snprintf(root, sizeof(root), "%s/drm-none", argv[2]);
        gpu_meter_open(&gm, root);
        bool none_ok = gm.kind == GPU_METER_NONE && gpu_meter_raw_sample(&gm, 1.0) < 0.0;
        gpu_meter_close(&gm);
        gpu_meter_open(&gm, "/nonexistent/drm");
        none_ok = none_ok && gm.kind == GPU_METER_NONE;
        check("AMD's gpu_busy_percent and Asahi's agx_stats busy_ns are read; no meter measures nothing",
              amd_ok && agx_ok && none_ok);
        uint64_t pv = 0;
        check("agx_stats and counter files are parsed strictly",
              meter_parse_agx_busy_ns("busy_ns=42\n", &pv) && pv == 42 &&
              meter_parse_agx_busy_ns("x: 1\n  busy_ns:\t7 ns\n", &pv) && pv == 7 &&
              !meter_parse_agx_busy_ns("busy_ns_total: 5\n", &pv) && !meter_parse_agx_busy_ns("busy_ns: none\n", &pv) &&
              meter_parse_uint(" 123\n", &pv) && pv == 123 && !meter_parse_uint("12 ms", &pv) &&
              !meter_parse_uint("-3", &pv) && !meter_parse_uint("", &pv));

        // The whole path: a second of 60 active frames on a GPU 80 % busy.
        App live = make_bg_app("0");
        gov_init(&live.gov, 60.0, true);
        METER_WRITE("drm-rc6/card1/gt/gt0/rc6_residency_ms", "1000\n");
        METER_WRITE("drm-rc6/card1/gt/gt0/rc6p_residency_ms", "0\n");
        snprintf(root, sizeof(root), "%s/drm-rc6", argv[2]);
        gpu_meter_open(&live.gpu_meter, root);
        live.gpu_meter.ever_advanced = true;
        bool top_first = compute_target_fps(&live, 0.0, true) == 0;
        governor_after_frame(&live, 50.0, FPS_CLASS_ACTIVE);
        METER_WRITE("drm-rc6/card1/gt/gt0/rc6_residency_ms", "1200\n");
        for (int i = 1; i <= 60; i++) governor_after_frame(&live, 50.0 + (double)i / 60.0, FPS_CLASS_ACTIVE);
        check("a second of active frames on a GPU 80 % busy lowers a 60 Hz scene to 20 fps, with no timer of its own",
              top_first && live.gov.level == 2 && fabs(live.gov.last_gpu - 80.0) < 1e-6 &&
              compute_target_fps(&live, 0.0, true) == 20 && live.timer_fd == -1);
        // Rest seconds calibrate the baseline and never move the level.
        METER_WRITE("drm-rc6/card1/gt/gt0/rc6_residency_ms", "2150\n"); // 950 ms idle of the next second
        for (int i = 1; i <= 10; i++) governor_after_frame(&live, 51.0 + (double)i / 10.0, FPS_CLASS_REST);
        check("a second at rest sets the GPU baseline and leaves the level alone",
              live.gov.level == 2 && fabs(live.gpu_meter.baseline - 5.0) < 1e-6);
        live.on_battery = true;
        governor_after_frame(&live, 52.1, FPS_CLASS_ACTIVE);
        check("on battery the governor measures nothing", !live.gov.primed);
        gpu_meter_close(&live.gpu_meter);
        #undef METER_WRITE
    }

    // 10. Render scale: the buffer holds the pixel budget at most, in the surface's shape.
    int vw = 0, vh = 0;
    om_budget_buffer_size(2880, 1800, PIXEL_BUDGET_AC, &vw, &vh);
    bool v_retina = vw == 2429 && vh == 1518 && (double)vw * vh <= PIXEL_BUDGET_AC * 1.001 &&
                    fabs((double)vw / vh - 1.6) < 0.002;
    om_budget_buffer_size(1920, 1080, PIXEL_BUDGET_AC, &vw, &vh);
    bool v_small = vw == 1920 && vh == 1080;
    om_budget_buffer_size(5120, 2880, PIXEL_BUDGET_AC, &vw, &vh);
    bool v_5k = vw == 2560 && vh == 1440;
    om_budget_buffer_size(3840, 2160, PIXEL_BUDGET_LOW, &vw, &vh);
    bool v_4k_bat = vw == 1920 && vh == 1080;
    om_budget_buffer_size(3, 1, 1.0, &vw, &vh);
    check("a Retina or 5K surface is drawn at min(1, sqrt(budget / pixels)) of its size; a smaller one as it is",
          v_retina && v_small && v_5k && v_4k_bat && vw >= 1 && vh >= 1);
    App nat = make_bg_app(NULL);
    nat.logical_w = 1440;
    nat.logical_h = 900;
    nat.int_scale = 2;
    native_surface_size(&nat, &vw, &vh);
    bool n_int = vw == 2880 && vh == 1800;
    nat.frac_scale = (struct wp_fractional_scale_v1*)(uintptr_t)0x10;
    nat.scale_120 = 150; // 1.25
    native_surface_size(&nat, &vw, &vh);
    check("the surface in device pixels follows the fractional scale when there is one, the output's otherwise",
          n_int && vw == 1800 && vh == 1125);

    check("a rate that divides the panel's takes a whole number of refreshes, others their own period",
          fps_period_seconds(60.0, 30) == 2.0 / 60.0 && fps_period_seconds(59.95, 10) == 6.0 / 59.95 &&
          fps_period_seconds(144.0, 29) == 5.0 / 144.0 && fps_period_seconds(60.0, 50) == 1.0 / 50.0 &&
          fps_period_seconds(0.0, 30) == 1.0 / 30.0 && fps_period_seconds(240.0, 240) == 1.0 / 240.0 &&
          fps_period_seconds(1000.0, 1000) == 0.004 && fps_period_seconds(60.0, 0) == 0.0);
    double pp = 1.0 / 30.0;
    check("the frame timer keeps the beat of the last deadline and starts over after a late frame",
          pace_next_deadline(0.0, 5.0, pp) == 5.0 + pp && pace_next_deadline(10.0, 10.0002, pp) == 10.0 + pp &&
          pace_next_deadline(10.0, 10.05, pp) == 10.05 + pp && pace_next_deadline(99.0, 10.0, pp) == 10.0 + pp);

    // 11. Opaque texels and the 8x8 occupancy grid.
    check("the layer header carries flags and both cell masks, under a new version",
          OM_MEMFD_VERSION == 2u && sizeof(OmMemfdLayer) == 96 && OM_OCC_GRID == GRID_N);
    static uint32_t blk[64 * 64];
    for (int y = 0; y < 64; y++)
        for (int x = 0; x < 64; x++) blk[y * 64 + x] = x < 32 ? 0xff102030u : 0u;
    uint64_t occ = 0, opq = 0;
    om_pixels_cells((const uint8_t*)blk, 64 * 4, 64, 64, &occ, &opq);
    // Cell 4 reads texel 31 through GL_LINEAR; cell 3 reads the clear texel 32.
    check("a cell is occupied when a texel it can sample shows, opaque when all of them are",
          occ == 0x1f1f1f1f1f1f1f1full && opq == 0x0707070707070707ull &&
          om_pixels_occupancy((const uint8_t*)blk, 64 * 4, 64, 64) == occ &&
          !om_pixels_opaque((const uint8_t*)blk, 64 * 4, 64, 64) && om_pixels_opaque((const uint8_t*)blk, 64 * 4, 32, 64));
    blk[10 * 64 + 5] = 0xfe102030u;
    bool one_soft = !om_pixels_opaque((const uint8_t*)blk, 64 * 4, 32, 64);
    om_pixels_cells((const uint8_t*)blk, 64 * 4, 64, 64, &occ, &opq);
    check("one texel short of opaque makes its cell blended and leaves the others",
          one_soft && occ == 0x1f1f1f1f1f1f1f1full && opq == (0x0707070707070707ull & ~(1ull << 8)));
    memset(blk, 0, sizeof(blk));
    om_pixels_cells((const uint8_t*)blk, 64 * 4, 64, 64, &occ, &opq);
    check("a clear block shows in no cell", occ == 0 && opq == 0);

    uint64_t mid = 1ull << (3 * 8 + 3), occ_corner = 1ull << 7;
    check("water_ripple widens the occupied cells by one, without wrapping around the grid's edge",
          om_occ_finalize(mid, 0.0f, 0.0f, OM_SHADER_WATER_RIPPLE) == 0x0000001c1c1c0000ull &&
          om_occ_finalize(occ_corner, 0.0f, 0.0f, OM_SHADER_WATER_RIPPLE) == 0xc0c0ull &&
          om_occ_finalize(mid, 0.0f, 0.0f, OM_SHADER_NONE) == mid);
    check("a scrolling layer shows in every cell of the rows (or columns) it holds anything in",
          om_occ_finalize(mid, 0.1f, 0.0f, OM_SHADER_NONE) == 0xffull << 24 &&
          om_occ_finalize(mid, 0.0f, -0.1f, OM_SHADER_NONE) == 0x0808080808080808ull &&
          om_occ_finalize(mid, 0.1f, 0.1f, OM_SHADER_NONE) == OM_OCC_FULL &&
          om_occ_finalize(0, 0.1f, 0.1f, OM_SHADER_WATER_RIPPLE) == 0);
    check("opaque cells shrink where the ripple may read a blended neighbour, and by whole rows when scrolling",
          om_opq_finalize(OM_OCC_FULL, 0.0f, 0.0f, OM_SHADER_WATER_RIPPLE) == OM_OCC_FULL &&
          om_opq_finalize(OM_OCC_FULL & ~mid, 0.0f, 0.0f, OM_SHADER_WATER_RIPPLE) == (OM_OCC_FULL & ~0x0000001c1c1c0000ull) &&
          om_opq_finalize(OM_OCC_FULL & ~mid, 0.1f, 0.0f, OM_SHADER_NONE) == (OM_OCC_FULL & ~(0xffull << 24)) &&
          om_opq_finalize(OM_OCC_FULL & ~mid, 0.0f, 0.1f, OM_SHADER_NONE) == (OM_OCC_FULL & ~0x0808080808080808ull) &&
          om_opq_finalize(OM_OCC_FULL, 0.1f, 0.1f, OM_SHADER_NONE) == OM_OCC_FULL);

    uint8_t rs[32], rl[32];
    int nr_full = om_occ_runs(OM_OCC_FULL, rs, rl);
    bool runs_full = nr_full == 1 && rs[0] == 0 && rl[0] == 64;
    int nr_some = om_occ_runs(0xbull | (1ull << 63), rs, rl);
    bool runs_some = nr_some == 3 && rs[0] == 0 && rl[0] == 2 && rs[1] == 3 && rl[1] == 1 && rs[2] == 63 && rl[2] == 1;
    int nr_alt = om_occ_runs(0x5555555555555555ull, rs, rl);
    check("occupied cells are drawn as runs of neighbours: one for a full layer, 32 at most",
          runs_full && runs_some && nr_alt == 32 && om_occ_runs(0, rs, rl) == 0);
    check("opaque cells get a draw of their own from a quarter of the layer's cells up",
          om_opq_drawn(OM_OCC_FULL, 0xffffull) == 0xffffull && om_opq_drawn(OM_OCC_FULL, 0x7fffull) == 0 &&
          om_opq_drawn(0xffull, 0xff03ull) == 0x03ull && om_popcount64(0xf0f0ull) == 8);

    App cov = make_bg_app(NULL);
    cov.overscan = 1.08f;
    cov.gaze_x = 0.025f;
    cov.gaze_y = -0.014f;
    GpuLayer sky;
    memset(&sky, 0, sizeof(sky));
    sky.rect_w = 1.0f;
    sky.rect_h = 1.0f;
    sky.depth = 1.0f;
    sky.flags = OM_LAYER_FLAG_OPAQUE;
    sky.occ_mask = sky.opq_mask = OM_OCC_FULL;
    bool covers = layer_covers_buffer(&cov, &sky) && layer_may_skip_blend(&cov, &sky);
    sky.rect_h = 0.735f;
    bool short_sky = !layer_covers_buffer(&cov, &sky);
    sky.rect_h = 1.0f;
    cov.overscan = 1.0f; // no margin left for the gaze to move the layer in
    bool no_margin = !layer_covers_buffer(&cov, &sky);
    cov.overscan = 1.08f;
    sky.pulse_amp = 0.2f;
    bool pulsing = !layer_covers_buffer(&cov, &sky) && !layer_may_skip_blend(&cov, &sky);
    sky.pulse_amp = 0.0f;
    sky.blend = OM_BLEND_ADD;
    bool additive = !layer_may_skip_blend(&cov, &sky);
    sky.blend = OM_BLEND_NORMAL;
    sky.sway_amp = 0.01f;
    bool swaying = !layer_covers_buffer(&cov, &sky) && layer_may_skip_blend(&cov, &sky);
    sky.sway_amp = 0.0f;
    sky.flags = 0;
    bool not_flagged = !layer_covers_buffer(&cov, &sky);
    sky.flags = OM_LAYER_FLAG_OPAQUE;
    cov.is_preview = true;
    check("the clear is skipped only under an opaque layer that covers the buffer wherever the gaze puts it",
          covers && short_sky && no_margin && pulsing && additive && swaying && not_flagged &&
          !layer_covers_buffer(&cov, &sky) && !layer_may_skip_blend(&cov, &sky));

    // Kyoto, rasterized: every cell left out holds no texel that shows, and
    // every cell drawn without blending holds opaque texels only.
    if (argc > 1) {
        int cfd = memfd_create("svg-kyoto-cells", MFD_CLOEXEC);
        OmLayerStat kstats[OM_MAX_LAYERS];
        int kn = 0;
        pid_t cpid = fork();
        if (cpid == 0) _exit(om_rasterize_to_memfd_child(cfd, argv[1], 1280, 800, false, false, ""));
        int cst = 0;
        waitpid(cpid, &cst, 0);
        struct stat cs;
        fstat(cfd, &cs);
        const uint8_t* cm = (const uint8_t*)mmap(NULL, (size_t)cs.st_size, PROT_READ, MAP_PRIVATE, cfd, 0);
        bool cells_true = false, solid_true = false, sky_solid = false, some_culled = false, mist_rows = false;
        uint32_t layers_seen = 0;
        if (cm != MAP_FAILED && WIFEXITED(cst) && WEXITSTATUS(cst) == 0) {
            OmMemfdHeader ch;
            memcpy(&ch, cm, sizeof(ch));
            size_t off = sizeof(ch);
            cells_true = solid_true = ch.version == OM_MEMFD_VERSION;
            for (uint32_t i = 0; i < ch.num_layers; i++) {
                OmMemfdLayer lh;
                memcpy(&lh, cm + off, sizeof(lh));
                off += sizeof(lh);
                const uint32_t* px = (const uint32_t*)(cm + off);
                for (uint32_t cy = 0; cy < 8; cy++) {
                    for (uint32_t cx = 0; cx < 8; cx++) {
                        uint64_t bit = 1ull << (cy * 8 + cx);
                        uint32_t x0 = cx * lh.tex_w / 8, x1 = (cx + 1) * lh.tex_w / 8;
                        uint32_t y0 = cy * lh.tex_h / 8, y1 = (cy + 1) * lh.tex_h / 8;
                        bool any = false, all = true;
                        for (uint32_t y = y0; y < y1; y++) {
                            for (uint32_t x = x0; x < x1; x++) {
                                uint32_t a = px[(size_t)y * lh.tex_w + x] >> 24;
                                if (a != 0) any = true;
                                if (a != 0xffu) all = false;
                            }
                        }
                        if (!(lh.occ_mask & bit) && any) cells_true = false;
                        if ((lh.opq_mask & bit) && !all) solid_true = false;
                    }
                }
                if (lh.opq_mask & ~lh.occ_mask) solid_true = false;
                // Whether the sky's last row is opaque depends on where its edge falls at this size.
                if (i == 0) sky_solid = lh.occ_mask == OM_OCC_FULL && om_popcount64(lh.opq_mask) >= 48;
                if ((lh.flags & OM_LAYER_FLAG_OPAQUE) && lh.opq_mask != OM_OCC_FULL) solid_true = false;
                if (om_popcount64(lh.occ_mask) <= 40) some_culled = true;
                if (lh.scroll_x != 0.0f) {
                    mist_rows = true;
                    for (int cy = 0; cy < 8; cy++) {
                        uint64_t row = (lh.occ_mask >> (cy * 8)) & 0xffull;
                        if (row != 0 && row != 0xff) mist_rows = false;
                    }
                }
                off += lh.data_bytes;
                layers_seen++;
            }
            munmap((void*)cm, (size_t)cs.st_size);
        }
        close(cfd);
        check("Kyoto: no cell left out holds a texel that shows", layers_seen == 7 && cells_true && some_culled);
        check("Kyoto: every cell drawn without blending holds opaque texels only, most of the sky among them",
              solid_true && sky_solid);
        check("Kyoto: the scrolling mist keeps whole rows of cells", mist_rows);

        int sfd2 = memfd_create("svg-kyoto-stats", MFD_CLOEXEC);
        int src = om_rasterize_to_memfd_stats(sfd2, argv[1], 1280, 800, false, false, "", kstats, OM_MAX_LAYERS, &kn);
        close(sfd2);
        check("the rasterizer names each layer it wrote for --check",
              src == 0 && kn == 7 && strcmp(kstats[0].id, "L1-sky-celestial") == 0 &&
              strcmp(kstats[6].id, "L7-foreground-pines") == 0 && kstats[3].occ_mask != OM_OCC_FULL);
    }

    // The layer cache: a hit hands over the very bytes the rasterizer writes,
    // and anything the pixels depend on makes another key.
    if (argc > 2) {
        char cdir[PATH_MAX], scene2[PATH_MAX], file1[PATH_MAX] = "", file2[PATH_MAX] = "";
        snprintf(cdir, sizeof(cdir), "%s/layer-cache", argv[2]);
        size_t n_ref = 0, n_miss = 0, n_hit = 0;
        int ref_fd = memfd_create("svg-cache-ref", MFD_CLOEXEC);
        uint8_t* ref = NULL;
        if (ref_fd >= 0 && om_rasterize_to_memfd_cached(ref_fd, argv[1], 1280, 800, false, false, "", NULL) == 0) {
            struct stat rs;
            fstat(ref_fd, &rs);
            ref = malloc((size_t)rs.st_size);
            if (ref && pread(ref_fd, ref, (size_t)rs.st_size, 0) == rs.st_size) n_ref = (size_t)rs.st_size;
        }
        if (ref_fd >= 0) close(ref_fd);
        uint8_t* miss = cached_raster(argv[1], cdir, 1280, 800, &n_miss);
        int files_after_miss = cache_files(cdir, file1, sizeof(file1));
        struct stat before_hit;
        memset(&before_hit, 0, sizeof(before_hit));
        stat(file1, &before_hit);
        // Rendering costs librsvg's time; a hit only copies. Mark the file so
        // the test sees the copy came from it: a hit refreshes its mtime.
        struct timespec old_times[2] = { { 1000000000, 0 }, { 1000000000, 0 } };
        utimensat(AT_FDCWD, file1, old_times, 0);
        uint8_t* hit = cached_raster(argv[1], cdir, 1280, 800, &n_hit);
        struct stat after_hit;
        memset(&after_hit, 0, sizeof(after_hit));
        stat(file1, &after_hit);
        check("layer cache: a miss writes one file and the same bytes as the uncached rasterizer",
              n_ref > 0 && n_miss == n_ref && memcmp(ref, miss, n_ref) == 0 && files_after_miss == 1);
        check("layer cache: a hit gives back the same bytes, from that file",
              n_hit == n_ref && memcmp(ref, hit, n_ref) == 0 && cache_files(cdir, NULL, 0) == 1 &&
              after_hit.st_mtim.tv_sec > 1000000000 && after_hit.st_size == before_hit.st_size);
        free(miss);
        free(hit);

        // Layers drawn by several threads at once are written in document
        // order with the same bytes as one thread drawing them in turn.
        {
            size_t n_t[3] = { 0, 0, 0 };
            uint8_t* by_t[3] = { NULL, NULL, NULL };
            const char* counts[3] = { "1", "2", "5" };
            for (int t = 0; t < 3; t++) {
                setenv("OMARCHY_AMBIENT_SVG_THREADS", counts[t], 1);
                by_t[t] = cached_raster(argv[1], NULL, 1280, 800, &n_t[t]);
            }
            unsetenv("OMARCHY_AMBIENT_SVG_THREADS");
            check("parallel layers: 1, 2 and 5 threads write the same bytes as before",
                  n_t[0] == n_ref && memcmp(ref, by_t[0], n_ref) == 0 &&
                  n_t[1] == n_ref && memcmp(ref, by_t[1], n_ref) == 0 &&
                  n_t[2] == n_ref && memcmp(ref, by_t[2], n_ref) == 0);
            for (int t = 0; t < 3; t++) free(by_t[t]);
            check("parallel layers: the thread count is 1-8 when given, 2-3 by default, never above the layers",
                  (setenv("OMARCHY_AMBIENT_SVG_THREADS", "0", 1), om_layer_threads(7)) == 1 &&
                  (setenv("OMARCHY_AMBIENT_SVG_THREADS", "x", 1), om_layer_threads(7)) == 1 &&
                  (setenv("OMARCHY_AMBIENT_SVG_THREADS", "99", 1), om_layer_threads(32)) == 8 &&
                  (setenv("OMARCHY_AMBIENT_SVG_THREADS", "4", 1), om_layer_threads(2)) == 2 &&
                  (unsetenv("OMARCHY_AMBIENT_SVG_THREADS"), om_layer_threads(7)) >= 1 &&
                  om_layer_threads(7) <= 3 && om_layer_threads(1) == 1);
        }

        // Another size is another key.
        size_t n_other = 0;
        uint8_t* other = cached_raster(argv[1], cdir, 1024, 640, &n_other);
        check("layer cache: another canvas size is another file", n_other > 0 && cache_files(cdir, NULL, 0) == 2);
        free(other);

        // A damaged file (trailer gone) is never handed over: the rasterizer
        // runs and writes the same bytes as before.
        int dfd = open(file1, O_WRONLY);
        bool truncated = dfd >= 0 && ftruncate(dfd, (off_t)n_ref + 8) == 0;
        if (dfd >= 0) close(dfd);
        size_t n_again = 0;
        uint8_t* again = cached_raster(argv[1], cdir, 1280, 800, &n_again);
        struct stat repaired;
        memset(&repaired, 0, sizeof(repaired));
        stat(file1, &repaired);
        check("layer cache: a truncated file is ignored and rewritten, the output unchanged",
              truncated && n_again == n_ref && memcmp(ref, again, n_ref) == 0 &&
              repaired.st_size == (off_t)(n_ref + sizeof(OmLayerCacheTrailer)));
        free(again);

        // The same scene with one star moved: another key, other bytes.
        snprintf(scene2, sizeof(scene2), "%s/layer-cache-scene.svg", argv[2]);
        size_t raw_len = 0;
        char* raw = om_read_file_all(argv[1], &raw_len);
        char* star = raw ? strstr(raw, "cx=\"142\"") : NULL;
        bool edited = false;
        if (star) {
            memcpy(star, "cx=\"143\"", 8);
            FILE* f = fopen(scene2, "w");
            edited = f && fwrite(raw, 1, raw_len, f) == raw_len;
            if (f) fclose(f);
        }
        size_t n_edit = 0;
        uint8_t* edit = edited ? cached_raster(scene2, cdir, 1280, 800, &n_edit) : NULL;
        check("layer cache: an edited scene is another key with its own pixels",
              edited && n_edit == n_ref && memcmp(ref, edit, n_ref) != 0 && cache_files(cdir, NULL, 0) == 3);
        free(edit);

        // Text (fonts) and files outside the document are never cached.
        static const char* const uncacheable[] = {
            "<svg xmlns='http://www.w3.org/2000/svg' width='64' height='64'><g id='a'><text x='1' y='9'>x</text></g></svg>",
            "<svg xmlns='http://www.w3.org/2000/svg' xmlns:xlink='http://www.w3.org/1999/xlink' width='64' height='64'>"
            "<g id='a'><image xlink:href='pic.png' width='9' height='9'/></g></svg>",
            "<svg xmlns='http://www.w3.org/2000/svg' width='64' height='64'><g id='a'>"
            "<rect width='9' height='9' style='fill:url( \"tex.svg#p\")'/></g></svg>",
        };
        bool none_cached = true;
        for (int u = 0; u < 3; u++) {
            char upath[PATH_MAX];
            snprintf(upath, sizeof(upath), "%s/layer-cache-u%d.svg", argv[2], u);
            FILE* f = fopen(upath, "w");
            if (f) {
                fputs(uncacheable[u], f);
                fclose(f);
            }
            size_t n_u = 0;
            uint8_t* ub = cached_raster(upath, cdir, 640, 400, &n_u);
            if (n_u == 0 || cache_files(cdir, NULL, 0) != 3) none_cached = false;
            free(ub);
        }
        const char* inside = "<rect fill='url(#g)'/><use href='#a'/><image href='data:image/png;base64,AA'/>";
        check("layer cache: scenes with text or external files are rendered but never cached",
              none_cached && om_layer_svg_self_contained(inside, strlen(inside)));

        // The budget keeps the newest file; temporary files of a killed writer
        // go once stale; a symlink is never followed or removed.
        char tmpf[PATH_MAX + 32], linkp[PATH_MAX + 32], target[PATH_MAX];
        snprintf(tmpf, sizeof(tmpf), "%s/.tmp-1-dead.omsvg", cdir);
        snprintf(target, sizeof(target), "%s/layer-cache-keep.omsvg", argv[2]);
        snprintf(linkp, sizeof(linkp), "%s/zz-link.omsvg", cdir);
        FILE* tf = fopen(tmpf, "w");
        if (tf) fclose(tf);
        utimensat(AT_FDCWD, tmpf, old_times, 0);
        FILE* kf = fopen(target, "w");
        if (kf) fclose(kf);
        bool linked = symlink(target, linkp) == 0;
        setenv("OMARCHY_AMBIENT_SVG_CACHE_MB", "1", 1);
        om_layer_cache_prune(cdir);
        unsetenv("OMARCHY_AMBIENT_SVG_CACHE_MB");
        struct stat ls, ks;
        check("layer cache: pruning keeps the newest file, drops stale temporaries, leaves symlinks alone",
              cache_files(cdir, file2, sizeof(file2)) == 2 && access(tmpf, F_OK) != 0 && linked &&
              lstat(linkp, &ls) == 0 && S_ISLNK(ls.st_mode) && stat(target, &ks) == 0);

        char dirbuf[PATH_MAX];
        setenv("OMARCHY_AMBIENT_SVG_CACHE", "0", 1);
        bool off = !om_layer_cache_dir(dirbuf, sizeof(dirbuf));
        unsetenv("OMARCHY_AMBIENT_SVG_CACHE");
        setenv("OMARCHY_AMBIENT_SVG_CACHE_DIR", "/x/y", 1);
        bool override = om_layer_cache_dir(dirbuf, sizeof(dirbuf)) && strcmp(dirbuf, "/x/y") == 0;
        unsetenv("OMARCHY_AMBIENT_SVG_CACHE_DIR");
        check("layer cache: OMARCHY_AMBIENT_SVG_CACHE=0 turns it off, _DIR moves it", off && override);

        // The still's size from its header, as gdk-pixbuf reports it.
        char poster[PATH_MAX], png[PATH_MAX], junk[PATH_MAX];
        snprintf(poster, sizeof(poster), "%s", argv[1]);
        char* slash = strrchr(poster, '/');
        if (slash) snprintf(slash + 1, sizeof(poster) - (size_t)(slash + 1 - poster), "poster.jpg");
        snprintf(png, sizeof(png), "%s/probe.png", argv[2]);
        snprintf(junk, sizeof(junk), "%s/probe.bin", argv[2]);
        GdkPixbuf* pb = gdk_pixbuf_new(GDK_COLORSPACE_RGB, TRUE, 8, 333, 77);
        bool saved = pb && gdk_pixbuf_save(pb, png, "png", NULL, NULL);
        if (pb) g_object_unref(pb);
        int pw = 0, ph = 0, gw = 0, gh = 0, nw = 0, nh = 0;
        bool jpeg_ok = om_still_probe_dims(poster, &pw, &ph) && gdk_pixbuf_get_file_info(poster, &gw, &gh) &&
                       pw == gw && ph == gh;
        bool png_ok = saved && om_still_probe_dims(png, &nw, &nh) && nw == 333 && nh == 77;
        // WebP headers: lossy 640x360, lossless 642x362, extended 1001x501.
        static const uint8_t vp8[30] = { 'R','I','F','F',0,0,0,0,'W','E','B','P','V','P','8',' ',0,0,0,0,
                                         0,0,0,0x9d,0x01,0x2a,0x80,0x02,0x68,0x01 };
        static const uint8_t vp8l[30] = { 'R','I','F','F',0,0,0,0,'W','E','B','P','V','P','8','L',0,0,0,0,
                                          0x2f,0x81,0x42,0x5a,0x00 };
        static const uint8_t vp8x[30] = { 'R','I','F','F',0,0,0,0,'W','E','B','P','V','P','8','X',10,0,0,0,
                                          0x10,0,0,0,0xe8,0x03,0x00,0xf4,0x01,0x00 };
        const uint8_t* webps[3] = { vp8, vp8l, vp8x };
        const int want[3][2] = { { 640, 360 }, { 642, 362 }, { 1001, 501 } };
        bool webp_ok = true;
        for (int wi = 0; wi < 3; wi++) {
            FILE* f = fopen(junk, "wb");
            if (f) {
                fwrite(webps[wi], 1, 30, f);
                fclose(f);
            }
            int ww = 0, wh = 0;
            if (!om_still_probe_dims(junk, &ww, &wh) || ww != want[wi][0] || wh != want[wi][1]) webp_ok = false;
        }
        FILE* jf = fopen(junk, "wb");
        if (jf) {
            fputs("\xff\xd8\xff\xe0\x00", jf); // a JPEG cut off in its first segment
            fclose(jf);
        }
        int jw = 1, jh = 1;
        bool cut_ok = !om_still_probe_dims(junk, &jw, &jh) && jw == 0 && jh == 0;
        check("a still's size comes from its JPEG, PNG or WebP header, the same gdk-pixbuf reports",
              jpeg_ok && pw > 0 && png_ok && webp_ok && cut_ok);
        free(raw);
        free(ref);
    }

    // 12. The pointer on another output: the scene rests, as the plugin reports it.
    App mm = make_bg_app(NULL);
    mm.hypr_plugin_active = true;
    mm.has_pointer_on_output = true;
    mm.pointer_on_output = false;
    bool away6 = compute_target_fps(&mm, 0.0, true) == 6 && mm.fps_class == FPS_CLASS_REST;
    mm.pointer_on_output = true;
    bool here10 = compute_target_fps(&mm, 0.0, true) == 10;
    mm.has_pointer_on_output = false;
    mm.pointer_on_output = false;
    bool old_plugin = compute_target_fps(&mm, 0.0, true) == 10;
    App mm15 = make_bg_app("15");
    mm15.hypr_plugin_active = true;
    mm15.has_pointer_on_output = true;
    mm15.pointer_on_output = false;
    App mm0 = make_bg_app("0");
    mm0.hypr_plugin_active = true;
    mm0.has_pointer_on_output = true;
    mm0.pointer_on_output = false;
    check("with the pointer on another output a scene rests at 6 fps; a custom rest rate and rest off are kept",
          away6 && here10 && old_plugin && compute_target_fps(&mm15, 0.0, true) == 15 &&
          compute_target_fps(&mm0, 0.0, true) == 0);
    mm.has_pointer_on_output = true;
    mm.ws_target = 0.01f; // a workspace glide is drawn in full wherever the pointer is
    check("a workspace glide on that output still runs at the active rate",
          compute_target_fps(&mm, 0.0, true) == 0 && mm.fps_class == FPS_CLASS_ACTIVE);

    // hyprctl -j ambient as the plugin answers it, over a socket of this test's own.
    if (argc > 2) {
        char sock_path[PATH_MAX];
        snprintf(sock_path, sizeof(sock_path), "%s/hypr.sock", argv[2]);
        struct sockaddr_un sa;
        memset(&sa, 0, sizeof(sa));
        sa.sun_family = AF_UNIX;
        bool ipc_ok = false, ipc_old = false;
        if (strlen(sock_path) < sizeof(sa.sun_path)) {
            snprintf(sa.sun_path, sizeof(sa.sun_path), "%s", sock_path);
            int lfd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
            if (lfd >= 0 && bind(lfd, (struct sockaddr*)&sa, sizeof(sa)) == 0 && listen(lfd, 4) == 0) {
                pid_t spid = fork();
                if (spid == 0) {
                    static const char* const replies[2] = {
                        "[{\"name\":\"DP-1\",\"state\":\"visible\",\"visible\":100.00,\"ambient\":true,"
                        "\"output_box\":[0,0,1280,800],\"visible_rects\":[[0,0,1280,800]],"
                        "\"opaque_visible_rects\":[[0,0,1280,800]],\"cursor_over_window\":false,\"pointer_on_output\":true},"
                        "{\"name\":\"DP-2\",\"state\":\"visible\",\"visible\":100.00,\"ambient\":true,"
                        "\"output_box\":[1280,0,1280,800],\"visible_rects\":[[0,0,1280,800]],"
                        "\"opaque_visible_rects\":[[0,0,1280,800]],\"cursor_over_window\":false,\"pointer_on_output\":false}]",
                        "[{\"name\":\"DP-2\",\"state\":\"visible\",\"visible\":100.00,"
                        "\"opaque_visible_rects\":[[0,0,1280,800]],\"cursor_over_window\":false}]",
                    };
                    for (int k = 0; k < 2; k++) {
                        int cfd2 = accept(lfd, NULL, NULL);
                        if (cfd2 < 0) _exit(1);
                        char req[64];
                        ssize_t rn = read(cfd2, req, sizeof(req));
                        (void)rn;
                        om_write_all(cfd2, replies[k], strlen(replies[k]));
                        close(cfd2);
                    }
                    _exit(0);
                }
                App ipc = make_bg_app(NULL);
                snprintf(ipc.hypr_sock_path, sizeof(ipc.hypr_sock_path), "%s", sock_path);
                snprintf(ipc.output_name, sizeof(ipc.output_name), "DP-2");
                ipc.pointer_on_output = true;
                ipc_ok = hypr_refresh_ambient(&ipc) && ipc.hypr_plugin_active && ipc.has_pointer_on_output &&
                         !ipc.pointer_on_output && !ipc.occluded && compute_target_fps(&ipc, 0.0, true) == 6;
                ipc_old = hypr_refresh_ambient(&ipc) && !ipc.has_pointer_on_output && ipc.pointer_on_output &&
                          compute_target_fps(&ipc, 0.0, true) == 10;
                int sst2 = 0;
                waitpid(spid, &sst2, 0);
            }
            if (lfd >= 0) close(lfd);
        }
        check("pointer_on_output is read from hyprctl -j ambient for this output, and its absence means here",
              ipc_ok && ipc_old);
    }

    return g_fail ? 1 : 0;
}
EOF
  cc -O2 -std=gnu11 -Wall -Wextra -I"$ROOT/svg" -I"$ROOT/video" -I"$ROOT/build" -I"$ROOT/vendor/gtk4-layer-shell/src" \
    $(pkg-config --cflags "${svg_deps[@]}") \
    -o "$scratch/svg-cycle3-unit" "$scratch/svg-cycle3-unit.c" \
    "$ROOT/build/wlr-layer-shell-unstable-v1.c" "$ROOT/build/xdg-shell.c" \
    "$ROOT/build/fractional-scale-v1.c" "$ROOT/build/viewporter.c" \
    $(pkg-config --libs "${svg_deps[@]}") -lm >"$scratch/svg-unit.cc.log" 2>&1
  assert "Cycle 3 C unit test compiles with 0 warnings and 0 errors" test $? -eq 0 -a ! -s "$scratch/svg-unit.cc.log"
  # Sysfs trees of this test's own for the GPU meter: an Intel card behind one
  # that says nothing, an AMD one, an Asahi one, and one with no meter.
  unit_fs=$scratch/svg-unit-fs
  mkdir -p "$unit_fs/drm-rc6/card0/device" "$unit_fs/drm-rc6/card1/gt/gt0" "$unit_fs/drm-rc6/card1-eDP-1" \
    "$unit_fs/drm-amd/card0/device" "$unit_fs/drm-agx/card0/device" "$unit_fs/drm-none/card0/device"
  echo 5000 >"$unit_fs/drm-rc6/card1/gt/gt0/rc6_residency_ms"
  echo 100 >"$unit_fs/drm-rc6/card1/gt/gt0/rc6p_residency_ms"
  echo "not a number" >"$unit_fs/drm-rc6/card1/gt/gt0/rc6pp_residency_ms"
  echo 37 >"$unit_fs/drm-amd/card0/device/gpu_busy_percent"
  printf 'frames: 9\nbusy_ns: 1000000000\nidle_ns: 3\n' >"$unit_fs/drm-agx/card0/device/agx_stats"
  "$scratch/svg-cycle3-unit" "$kyoto/scene.svg" "$unit_fs" >"$scratch/svg-unit.out" 2>&1
  unit_rc=$?
  cat "$scratch/svg-unit.cc.log" "$scratch/svg-unit.out"
  assert "Cycle 3 C unit assertions pass 100%" test $unit_rc -eq 0
fi

# Simple opaque WebP stills go to libwebp itself (svg/still_webp.h): the same
# pixels gdk-pixbuf gives, and every other kind is left to gdk-pixbuf.
if command -v cc >/dev/null && command -v ffmpeg >/dev/null &&
  ffmpeg -hide_banner -encoders 2>/dev/null | grep -q " libwebp "; then
  webp_dir=$scratch/webp
  mkdir -p "$webp_dir"
  ffmpeg -v error -y -f lavfi -i testsrc2=s=640x360 -frames:v 1 -c:v libwebp -lossless 0 -q:v 80 "$webp_dir/lossy.webp"
  ffmpeg -v error -y -f lavfi -i testsrc2=s=641x359 -frames:v 1 -pix_fmt bgra -c:v libwebp -lossless 1 "$webp_dir/lossless.webp"
  ffmpeg -v error -y -f lavfi -i "testsrc2=s=640x360,format=rgba,geq=r='r(X,Y)':g='g(X,Y)':b='b(X,Y)':a='if(lt(X,320),255,90)'" \
    -frames:v 1 -c:v libwebp -lossless 1 "$webp_dir/lossless-alpha.webp"
  ffmpeg -v error -y -f lavfi -i "testsrc2=s=640x360,format=yuva420p,geq=lum='lum(X,Y)':cb='cb(X,Y)':cr='cr(X,Y)':a='if(lt(X,320),255,90)'" \
    -frames:v 1 -c:v libwebp -lossless 0 "$webp_dir/lossy-alpha.webp"
  cat >"$scratch/webp-unit.c" <<'EOF'
#include "still_webp.h"
// webp-unit FILE...: prints, for each, "libwebp same", "libwebp differs", "gdk-pixbuf" (left to it)
// or "skip" (gdk-pixbuf cannot read WebP here).
int main(int argc, char** argv) {
    for (int a = 1; a < argc; a++) {
        GdkPixbuf* ours = om_webp_load_pixbuf(argv[a], 64LL * 1024 * 1024);
        GdkPixbuf* ref = gdk_pixbuf_new_from_file(argv[a], NULL);
        const char* name = strrchr(argv[a], '/') + 1;
        if (!ours) { printf("%s gdk-pixbuf\n", name); if (ref) g_object_unref(ref); continue; }
        if (!ref) { printf("%s skip\n", name); g_object_unref(ours); continue; }
        int w = gdk_pixbuf_get_width(ref), h = gdk_pixbuf_get_height(ref), st = gdk_pixbuf_get_rowstride(ref);
        int ch = gdk_pixbuf_get_n_channels(ref);
        bool same = gdk_pixbuf_get_width(ours) == w && gdk_pixbuf_get_height(ours) == h &&
                    gdk_pixbuf_get_n_channels(ours) == ch && !gdk_pixbuf_get_has_alpha(ours) && !gdk_pixbuf_get_has_alpha(ref);
        for (int y = 0; same && y < h; y++)
            same = !memcmp(gdk_pixbuf_get_pixels(ours) + (size_t)y * gdk_pixbuf_get_rowstride(ours),
                           gdk_pixbuf_get_pixels(ref) + (size_t)y * st, (size_t)w * ch);
        printf("%s libwebp %s\n", name, same ? "same" : "differs");
        g_object_unref(ours);
        g_object_unref(ref);
    }
    return 0;
}
EOF
  cc -O2 -std=gnu11 -Wall -Wextra -I"$ROOT/svg" $(pkg-config --cflags gdk-pixbuf-2.0) -o "$scratch/webp-unit" \
    "$scratch/webp-unit.c" $(pkg-config --libs gdk-pixbuf-2.0) >"$scratch/webp-unit.cc.log" 2>&1
  assert "still_webp.h compiles with 0 warnings" test $? -eq 0 -a ! -s "$scratch/webp-unit.cc.log"
  webp_out=$("$scratch/webp-unit" "$webp_dir/lossy.webp" "$webp_dir/lossless.webp" "$webp_dir/lossless-alpha.webp" \
    "$webp_dir/lossy-alpha.webp" "$kyoto/scene.svg")
  if grep -q " skip$" <<<"$webp_out"; then
    echo "skip the WebP still comparison: gdk-pixbuf reads no WebP here"
  else
    assert_eq "lossy and alpha-free lossless WebP decode through libwebp to gdk-pixbuf's pixels; alpha, VP8X and other files stay with gdk-pixbuf" \
      "$webp_out" "lossy.webp libwebp same
lossless.webp libwebp same
lossless-alpha.webp gdk-pixbuf
lossy-alpha.webp gdk-pixbuf
scene.svg gdk-pixbuf"
  fi
fi

finish_tests
