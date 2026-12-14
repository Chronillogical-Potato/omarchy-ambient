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
  "\$OMARCHY_AMBIENT_RECT" "\$LD_PRELOAD" >>'$scratch/svg.runs'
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
eval "$(sed -n '/^plain_scene() {/,/^}/p; /^loose_scene() {/,/^}/p; /^scene_defaults() {/,/^}/p; /^settings_lines() {/,/^}/p; /^setting() {/,/^}/p; /^scene_page() {/,/^}/p; /^web_source() {/,/^}/p; /^svg_bin() {/,/^}/p; /^scene_engine() {/,/^}/p' "$AMBIENT")"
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
assert_eq "failed --check falls back to web" "$(SVG_CHECK_FAIL=1 scene_engine static-ok "$builtin/static-ok")" "web"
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

if [[ -r $ROOT/build/omarchy-ambient-layer.so ]]; then
  : >"$scratch/host.runs"
  SVG_CHECK_FAIL=1 "$AMBIENT" run static-ok >"$scratch/log2" 2>&1 &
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

finish_tests
