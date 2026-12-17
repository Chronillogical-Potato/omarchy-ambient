#!/bin/bash

# Finding sources, reading their settings, listing them, and checking them.

source "$(dirname "$0")/lib.sh"

builtin=$scratch/builtin
user=$XDG_CONFIG_HOME/omarchy/ambient/sources
export OMARCHY_AMBIENT_PATH=$user:$builtin
stub systemctl 'exit 1'

make_source "$builtin" waves $'name=Waves\norder=20\nicon=W\ndescription=Calm waves\nspeed = 3 ' 'exit 0'
make_source "$builtin" fire $'name=Fire\norder=10' 'exit 0'
make_source "$builtin" stars $'name=Stars' 'exit 0'

assert_eq "sources are listed by order, then name, with their icon" "$("$AMBIENT" list)" \
  $'Fire\tfire\t\t\t\nWaves\twaves\t\tCalm waves\tW\nStars\tstars\t\t\t'

make_source "$user" stars $'name=My Stars' 'exit 0'
assert_eq "a user's source replaces a bundled one of the same name" "$("$AMBIENT" list | grep stars | cut -f1)" "My Stars"

eval "$(sed -n '/^plain_scene() {/,/^}/p; /^loose_scene() {/,/^}/p; /^scene_defaults() {/,/^}/p; /^settings_lines() {/,/^}/p; /^setting() {/,/^}/p; /^scene_page() {/,/^}/p; /^page_source() {/,/^}/p; /^dir_shader() {/,/^}/p; /^scene_shader() {/,/^}/p; /^shader_ready() {/,/^}/p; /^web_source() {/,/^}/p; /^svg_bin() {/,/^}/p; /^scene_engine() {/,/^}/p; /^web_ready() {/,/^}/p; /^missing_needs() {/,/^}/p; /^source_dir() {/,/^}/p' "$AMBIENT")"
CONFIG_DIR=$XDG_CONFIG_HOME/omarchy/ambient
SOURCE_PATH=$OMARCHY_AMBIENT_PATH

assert_eq "a setting is read without surrounding spaces" "$(setting waves "$builtin/waves" speed)" "3"
assert_eq "a missing setting falls back to its default" "$(setting waves "$builtin/waves" outputs each)" "each"
echo "speed=7" >"$CONFIG_DIR/waves.conf"
assert_eq "the user's settings override the source's" "$(setting waves "$builtin/waves" speed)" "7"

echo "needs=bash definitely-not-a-command|sh nor-this-one" >>"$builtin/waves/source.conf"
assert_eq "a need is met by any of its alternatives" "$(missing_needs waves "$builtin/waves")" "nor-this-one"

assert_eq "a source passes its check" "$("$AMBIENT" check "$builtin/fire" 2>&1)" "fire: ok"

make_source "$scratch/bad" Bad_One $'outputs=sometimes\npause=maybe' 'exit 0'
chmod -x "$scratch/bad/Bad_One/run"
touch "$scratch/bad/Bad_One/pick"
assert_eq "the check names every problem" "$("$AMBIENT" check "$scratch/bad/Bad_One" 2>&1)" \
  "Bad_One: the directory name, Bad_One, should be lowercase letters, digits and dashes
Bad_One: source.conf has no name
Bad_One: outputs is sometimes, not each, focused or all
Bad_One: pause is maybe, not stop or none
Bad_One: run is missing or not executable
Bad_One: pick is not executable"

for dir in "$ROOT"/sources/* "$ROOT"/examples/*; do
  output=$("$AMBIENT" check "$dir" 2>&1)
  assert "bundled $(basename "$dir") is well formed" bash -c "[[ \$1 == *': ok' || \$1 == *'this computer lacks'* ]] && [[ \$1 != *'not '* ]]" _ "$output"
done

# ------------------------------------------------------------ the native GL scenes
# crystal-drift and signal-field are drawn by omarchy-ambient-gl when it can
# run, and by WebKit (web/host.py) otherwise or when told to. Both engines
# are stubs here: nothing opens Wayland, EGL or a browser.
export OMARCHY_AMBIENT_PATH=$ROOT/sources
gl_calls=$scratch/gl.calls
web_calls=$scratch/web.calls
stub fake-gl '
[[ " $* " != *" --check "* ]] || exit "${FAKE_GL_CHECK:-0}"
{ printf "%s" "$*"; printf " [%s]" "resolution=$OMARCHY_AMBIENT_SETTING_RESOLUTION" "battery=$OMARCHY_AMBIENT_ON_BATTERY" "source=$OMARCHY_AMBIENT_SOURCE"; echo; } >>"'"$gl_calls"'"
[[ " $* " == *" --preview "* ]] || exec sleep infinity'
stub python3 '
[[ $1 != -c ]] || exit 0
echo "$* [arena=$MALLOC_ARENA_MAX trim=$MALLOC_TRIM_THRESHOLD_ mmap=$MALLOC_MMAP_THRESHOLD_ source=$OMARCHY_AMBIENT_SOURCE]" >>"'"$web_calls"'"
[[ " $* " == *" --preview "* ]] || exec sleep infinity'
export OMARCHY_AMBIENT_GL_BIN=$scratch/stubs/fake-gl
reset_engines() { : >"$gl_calls"; : >"$web_calls"; }
web_line() { echo "$ROOT/web/host.py$1 [arena=2 trim=65536 mmap=131072 source=$2]"; }

eval "$(sed -n '/^gl_bin() {/,/^}/p; /^gl_scene() {/,/^}/p; /^GL_SCENES=/p' "$AMBIENT")"
builtin_sources=$ROOT/sources
SOURCE_PATH=$OMARCHY_AMBIENT_PATH
for scene in crystal-drift signal-field; do
  assert_eq "$scene is drawn by the native GL renderer" "$(scene_engine "$scene" "$ROOT/sources/$scene")" "gl"
  assert_eq "$scene goes back to WebKit with OMARCHY_AMBIENT_FORCE_WEB=1" "$(OMARCHY_AMBIENT_FORCE_WEB=1 scene_engine "$scene" "$ROOT/sources/$scene")" "web"
  assert_eq "and when the renderer fails its own check" "$(FAKE_GL_CHECK=1 scene_engine "$scene" "$ROOT/sources/$scene")" "web"
  assert_eq "and when there is no renderer" "$(OMARCHY_AMBIENT_GL_BIN=$scratch/none scene_engine "$scene" "$ROOT/sources/$scene")" "web"
  assert "its page and scene.js stay, for WebKit and browsers" test -f "$ROOT/sources/$scene/index.html" -a -f "$ROOT/sources/$scene/scene.js"
done
mkdir -p "$scratch/pages/plain-page"
echo '<title>Plain</title>' >"$scratch/pages/plain-page/index.html"
assert_eq "another HTML scene stays with WebKit" "$(scene_engine plain-page "$scratch/pages/plain-page")" "web"
echo "engine=web" >"$CONFIG_DIR/signal-field.conf"
assert_eq "engine=web in the user's settings keeps WebKit" "$(scene_engine signal-field "$ROOT/sources/signal-field")" "web"
rm -f "$CONFIG_DIR/signal-field.conf"
mkdir -p "$scratch/own/crystal-drift"
echo '<title>Mine</title>' >"$scratch/own/crystal-drift/index.html"
assert_eq "a source of the user's own with that name is theirs: WebKit draws their page" \
  "$(SOURCE_PATH=$scratch/own:$SOURCE_PATH scene_engine crystal-drift "$scratch/own/crystal-drift")" "web"

# The renderer is looked for where the SVG one is, in this order.
unset OMARCHY_AMBIENT_GL_BIN
root=$scratch/prefix gl_host=$scratch/prefix/lib/omarchy-ambient/gl/omarchy-ambient-gl
assert "without a renderer anywhere there is none" bash -c "! $(declare -f gl_bin); root=$root gl_host=$gl_host HOME=$HOME; [[ -x /usr/lib/omarchy-ambient/gl/omarchy-ambient-gl || -x /usr/local/lib/omarchy-ambient/gl/omarchy-ambient-gl ]] || ! gl_bin"
for place in "$root/build" "$HOME/.local/lib/omarchy-ambient/gl" "${gl_host%/*}" "$scratch/lib/gl"; do
  mkdir -p "$place" && cp "$scratch/stubs/fake-gl" "$place/omarchy-ambient-gl"
done
assert_eq "OMARCHY_AMBIENT_LIB comes first" "$(OMARCHY_AMBIENT_LIB=$scratch/lib gl_bin)" "$scratch/lib/gl/omarchy-ambient-gl"
assert_eq "then the renderer this omarchy-ambient was installed with" "$(gl_bin)" "$gl_host"
rm "$gl_host"
assert_eq "then the user's own install" "$(gl_bin)" "$HOME/.local/lib/omarchy-ambient/gl/omarchy-ambient-gl"
rm "$HOME/.local/lib/omarchy-ambient/gl/omarchy-ambient-gl"
if [[ ! -x /usr/lib/omarchy-ambient/gl/omarchy-ambient-gl && ! -x /usr/local/lib/omarchy-ambient/gl/omarchy-ambient-gl ]]; then
  assert_eq "and a checkout's build last" "$(gl_bin)" "$root/build/omarchy-ambient-gl"
fi
export OMARCHY_AMBIENT_GL_BIN=$scratch/stubs/fake-gl

# The selector's preview.
stub systemctl 'exit 0'
reset_engines
"$AMBIENT" preview crystal-drift eDP-1 10,20,300,200 14 </dev/null
assert_eq "a preview of crystal-drift runs the GL renderer in the carousel's box" "$(cat "$gl_calls")" \
  "--scene crystal-drift --output eDP-1 --layer overlay --namespace omarchy-ambient-selector-web --fps auto --preview 14 --preview-rect 10,20,300,200 [resolution=auto] [battery=20fps] [source=crystal-drift]"
assert "and no browser" test ! -s "$web_calls"
reset_engines
OMARCHY_AMBIENT_FORCE_WEB=1 "$AMBIENT" preview crystal-drift eDP-1 10,20,300,200 14 </dev/null
assert_eq "forced to WebKit, the preview runs web/host.py with glibc's arenas capped before Python starts" "$(cat "$web_calls")" "$(web_line " --preview 14" crystal-drift)"
assert "and no GL renderer" test ! -s "$gl_calls"
reset_engines
MALLOC_ARENA_MAX=4 OMARCHY_AMBIENT_PATH=$scratch/pages "$AMBIENT" preview plain-page eDP-1 10,20,300,200 </dev/null
assert_eq "any HTML scene gets the caps, and a cap the user set is kept" "$(cat "$web_calls")" \
  "$ROOT/web/host.py --preview 0 [arena=4 trim=65536 mmap=131072 source=plain-page]"

# As the background: one program per output, started by the supervisor.
events=$scratch/events
mkfifo "$events"
exec 9<>"$events"
stub socat "exec cat '$events'"
stub inotifywait 'exec sleep infinity'
stub owe 'exit 1'
monitors '[{"name":"eDP-1","width":2560,"height":1600,"scale":2,"focused":true,"dpmsStatus":true,"activeWorkspace":{"id":1}}]'
workspaces '[{"id":1,"hasfullscreen":false}]'
run_background() {
  reset_engines
  "$AMBIENT" run "$1" >"$scratch/log" 2>&1 </dev/null &
  local supervisor=$!
  eventually test -s "$gl_calls" -o -s "$web_calls"
  kill "$supervisor" 2>/dev/null
  eventually bash -c "! kill -0 $supervisor 2>/dev/null"
}
run_background signal-field
assert_eq "signal-field as the background runs the GL renderer on the output" "$(cat "$gl_calls")" \
  "--scene signal-field --output eDP-1 --layer bottom --namespace omarchy-ambient-signal-field --fps auto --fade-in 300 [resolution=auto] [battery=20fps] [source=signal-field]"
assert "and no browser" test ! -s "$web_calls"
OMARCHY_AMBIENT_FORCE_WEB=1 run_background signal-field
assert_eq "forced to WebKit, it runs web/host.py with the arenas capped" "$(cat "$web_calls")" "$(web_line "" signal-field)"
assert "and no GL renderer" test ! -s "$gl_calls"
FAKE_GL_CHECK=1 run_background crystal-drift
assert_eq "a renderer that cannot run here leaves the scene to WebKit" "$(cat "$web_calls")" "$(web_line "" crystal-drift)"
exec 9>&-

finish_tests
