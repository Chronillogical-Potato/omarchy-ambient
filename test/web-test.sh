#!/bin/bash

# HTML scenes: a source with a page and no run, drawn by omarchy-ambient web.
# The check knows them, the supervisor runs the host for them, the host
# serves nothing outside the scene and never writes through a link, and the
# runtime keeps them to the frame rate and the scale (in Node, when there is
# one).

source "$(dirname "$0")/lib.sh"

real_python=$(command -v python3)
builtin=$scratch/builtin
export OMARCHY_AMBIENT_PATH=$builtin

# python3 answers whether WebKitGTK is there as WEB_READY says, and records
# how the host was run.
stub python3 "
[[ \$1 == -c ]] && exit \${WEB_READY:-0}
if [[ \$1 == */web/host.py ]]; then
  echo \$\$ >'$scratch/host.pid'
  printf '%s\n' \"\$*\" \"\$OMARCHY_AMBIENT_SOURCE_DIR\" \"\$OMARCHY_AMBIENT_REFRESH\" \"\$LD_PRELOAD\" >>'$scratch/host.runs'
  printf '%s\n' \"\$OMARCHY_AMBIENT_RECT\" \"\$OMARCHY_AMBIENT_LAYER\" \"\$OMARCHY_AMBIENT_KEYBOARD\" \"\$OMARCHY_AMBIENT_NAMESPACE\" \
    \"\$OMARCHY_AMBIENT_SETTING_PAGE\" \"\$OMARCHY_AMBIENT_ON_BATTERY\" \"\$OMARCHY_AMBIENT_SETTING_FPS\" \"\$OMARCHY_AMBIENT_OUTPUT\" >>'$scratch/host.runs'
  exec sleep infinity
fi
exec '$real_python' \"\$@\""

mkdir -p "$builtin/glow"
printf 'name=Glow\nfps=30\n' >"$builtin/glow/source.conf"
echo '<!doctype html>' >"$builtin/glow/index.html"

assert_eq "an HTML scene needs no run" "$("$AMBIENT" check "$builtin/glow" 2>&1)" "glow: ok"
assert_eq "a source is checked from inside it, as the guide does" "$(cd "$builtin/glow" && "$AMBIENT" check . 2>&1)" "glow: ok"
assert_eq "without WebKitGTK the check names it" "$(WEB_READY=1 "$AMBIENT" check "$builtin/glow" 2>&1)" \
  "glow: this computer lacks webkit2gtk-4.1"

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
    assert_eq "as a preview, slanted like the slices" "${run[0]}" "$ROOT/web/host.py --preview 28"
    assert_eq "from the loose page's folder" "${run[1]}" "$web"
    assert_eq "at the output's refresh rate" "${run[2]}" 144.0
    assert_eq "in the slice's box" "${run[4]}" 100,200,768,475
    assert_eq "over the carousel, without the keyboard" "${run[5]} ${run[6]}" "overlay none"
    assert_eq "under its own namespace" "${run[7]}" omarchy-ambient-selector-web
    assert_eq "showing the loose page" "${run[8]}" wave.html
    assert_eq "at 20 fps on battery, whatever the scene does on battery" "${run[9]}" 20fps
    assert_eq "on the carousel's output" "${run[11]}" DP-1
    assert_eq "a box that is not four numbers is refused" "$("$AMBIENT" preview wave DP-1 1,2,3 2>&1; echo $?)" \
      $'Usage: omarchy-ambient preview <source> <output> <x,y,width,height> [skew]\n1'
    assert_eq "a scene that is a program is refused" "$("$AMBIENT" preview neon-city DP-1 1,2,3,4 2>&1; echo $?)" \
      $'neon-city is not an HTML scene\n1'
  )
else
  echo "skip the preview: build the layer library first"
fi

# ------------------------------------------------------------ the host
# Imported with a stand-in for PyGObject: what it decides needs no display.
mkdir -p "$scratch/gi/gi/repository" "$scratch/scene/assets" "$scratch/power/BAT0"
cat >"$scratch/gi/gi/__init__.py" <<'EOF'
def require_version(*_): pass
EOF
cat >"$scratch/gi/gi/repository/__init__.py" <<'EOF'
from types import SimpleNamespace
Gdk = Gio = Gtk = WebKit2 = SimpleNamespace()
GLib = SimpleNamespace(unix_signal_add=None)
EOF
echo '<!doctype html>' >"$scratch/scene/index.html"
echo 'texture' >"$scratch/scene/assets/sky.png"
echo 'secret' >"$scratch/outside.txt"
ln -s "$scratch/outside.txt" "$scratch/scene/assets/escape.txt"
echo Battery >"$scratch/power/BAT0/type"
echo 'not this' >"$scratch/kept.json"
mkdir -p "$scratch/cache/omarchy-ambient/web"
ln -s "$scratch/kept.json" "$scratch/cache/omarchy-ambient/web/glow.json"

PYTHONPATH=$scratch/gi OMARCHY_AMBIENT_SOURCE=glow OMARCHY_AMBIENT_SOURCE_DIR=$scratch/scene XDG_CACHE_HOME=$scratch/cache \
  OMARCHY_AMBIENT_POWER_SUPPLIES=$scratch/power "$real_python" - "$ROOT/web/host.py" >"$scratch/host.out" 2>&1 <<'EOF'
import importlib.util, json, sys
spec = importlib.util.spec_from_file_location('host', sys.argv[1])
host = importlib.util.module_from_spec(spec)
spec.loader.exec_module(host)
def say(name, ok): print(('ok   ' if ok else 'FAIL ') + name)
say('fps takes auto and 1 to 240', [host.parse_fps(v) for v in ('auto', '30', '900', '', 'x')] == [0, 30, 0, 0, 0])
say('resolution takes auto, auto+N, auto-N and a fixed level',
    [host.parse_resolution(v) for v in ('auto', 'auto-2', 'auto+1', '3', 'junk')] ==
    [{'auto': True, 'steps': 0}, {'auto': True, 'steps': -2}, {'auto': True, 'steps': 1}, {'auto': False, 'steps': 3}, {'auto': True, 'steps': 0}])
say('a battery and no charger is not running on battery', host.on_battery() is False)
scene = host.Scene.__new__(host.Scene)
root = host.ROOT
say('the page is served', scene.resolve('index.html') == root / 'index.html')
say('files under the scene are served', scene.resolve('assets/sky.png') == root / 'assets/sky.png')
say('nothing above the scene is served', scene.resolve('../outside.txt') is None)
say('a link out of the scene is not followed', scene.resolve('assets/escape.txt') is None)
say('Three.js is served from the shared library', scene.resolve('_ambient/three/three.module.js') == (host.LIB / 'three/three.module.js').resolve())
say('nothing beside the shared library is served', scene.resolve('_ambient/../host.py') is None)
host.write_learned({'resolution': 'auto', 'level': -1})
say('what was learned replaces a link instead of writing through it',
    open(host.LEARNED.parent / '../../../kept.json').read() == 'not this\n' and not host.LEARNED.is_symlink())
say('what was learned holds under the resolution it was learned at', host.read_learned('auto') == {'resolution': 'auto', 'level': -1})
say('and not under another', host.read_learned('auto-2') == {})
say('a preview takes its slant after --preview', [host.preview_skew(a) for a in (['h'], ['h', '--preview', '28'], ['h', '--preview', 'x'])] == [None, 28, 0])
say('the clip leans the way the slices do', host.slice_clip(28).startswith('polygon(30px 2px') and host.slice_clip(-28).startswith('polygon(2px 2px, calc(100% - 30px)'))
say('a scene without a poster gets one from its preview', host.poster_wanted(root / 'index.html'))
(root / 'poster.jpg').write_text('jpg')
say('and one with its own does not', not host.poster_wanted(root / 'index.html'))
EOF
cat "$scratch/host.out"
[[ $(grep -c '^ok' "$scratch/host.out") == 16 ]] || failures=$((failures + 1))

# ------------------------------------------------------------ the runtime
if command -v node >/dev/null; then
  node "$ROOT/test/web-runtime.mjs" || failures=$((failures + 1))
else
  echo "skip the runtime: no node"
fi

for dir in "$ROOT"/sources/*; do
  [[ -e $dir/run ]] && continue
  assert "bundled $(basename "$dir") is an HTML or SVG scene with a poster" test \( -f "$dir/index.html" -o -f "$dir/scene.svg" \) -a -f "$dir/poster.jpg"
done

finish_tests
