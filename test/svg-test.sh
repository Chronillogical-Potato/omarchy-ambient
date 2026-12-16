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
  assert "real omarchy-ambient-svg --check validates kyoto-nocturne" "$real_svg_bin" --check "$kyoto/scene.svg"
  assert "real omarchy-ambient-svg --check succeeds with OMARCHY_AMBIENT_SETTING_REST_FPS=0" \
    env OMARCHY_AMBIENT_SETTING_REST_FPS=0 "$real_svg_bin" --check "$kyoto/scene.svg"
  assert "real omarchy-ambient-svg --check succeeds with OMARCHY_AMBIENT_SETTING_REST_FPS=15" \
    env OMARCHY_AMBIENT_SETTING_REST_FPS=15 "$real_svg_bin" --check "$kyoto/scene.svg"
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
        unlink(ppm_path);
    }
    int bad_sfd = memfd_create("svg-still-bad", MFD_CLOEXEC);
    bool bad_rejected = !om_decode_still_to_memfd(bad_sfd, "/nonexistent/still.ppm", 10, 10);
    if (bad_sfd >= 0) close(bad_sfd);
    check("om_decode_still_to_memfd cover-crops still image to opaque RGBA8888 and rejects missing files",
          still_crop_ok && bad_rejected);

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
  "$scratch/svg-cycle3-unit" "$kyoto/scene.svg" >"$scratch/svg-unit.out" 2>&1
  unit_rc=$?
  cat "$scratch/svg-unit.out"
  assert "Cycle 3 C unit assertions pass 100%" test $unit_rc -eq 0
fi

finish_tests
