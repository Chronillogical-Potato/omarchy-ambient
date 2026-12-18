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

# Both typelibs found: web_ready only looks for the gi package, without
# importing gi (and the asyncio it pulls in).
eval "$(sed -n '/^web_ready() {/,/^}/p' "$AMBIENT")"
mkdir -p "$scratch/typelibs"
touch "$scratch/typelibs/Gtk-3.0.typelib" "$scratch/typelibs/WebKit2-4.1.typelib"
ready_probe() {
  python3() { printf '%s\n' "$2"; return "${WEB_READY:-0}"; }
  GI_TYPELIB_PATH=$scratch/typelibs web_ready
  echo "rc=$?"
}
assert_eq "with both typelibs, web_ready asks only whether gi is installed" "$(ready_probe)" \
  "import importlib.util, sys; sys.exit(importlib.util.find_spec('gi') is None)
rc=0"
assert_eq "and says no when gi is not" "$(WEB_READY=1 ready_probe)" \
  "import importlib.util, sys; sys.exit(importlib.util.find_spec('gi') is None)
rc=1"
unset -f python3 ready_probe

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
say('nor the host it runs', scene.resolve('_ambient/../scene_host.py') is None)
say('host.py runs the cached code of scene_host.py', host._HOST == str(host.HERE / 'scene_host.py') and
    host.main.__code__.co_filename == host._HOST and any((host.HERE / '__pycache__').glob('scene_host.*.pyc')))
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
[[ $(grep -c '^ok' "$scratch/host.out") == 18 ]] || failures=$((failures + 1))

# ------------------------------------------------------------ low-RAM & GTK overdraw
printf 'MemTotal:        3145728 kB\nMemFree:          512000 kB\n' >"$scratch/meminfo_3g"
PYTHONPATH=$scratch/gi OMARCHY_AMBIENT_SOURCE=glow OMARCHY_AMBIENT_SOURCE_DIR=$scratch/scene XDG_CACHE_HOME=$scratch/cache \
  OMARCHY_AMBIENT_POWER_SUPPLIES=$scratch/power "$real_python" - "$ROOT/web/host.py" "$scratch/meminfo_3g" >"$scratch/host-ram.out" 2>&1 <<'EOF'
import importlib.util, os, sys
from types import SimpleNamespace
import gi.repository as repo

host_path, meminfo_3g = sys.argv[1], sys.argv[2]
failures = 0
def say(name, ok, detail=''):
    global failures
    print(('ok   ' if ok else 'FAIL ') + name + (f' ({detail})' if not ok and detail else ''))
    if not ok:
        failures += 1

class MockPressure:
    def __init__(self):
        self.limit = None
        self.conservative = 0.33
        self.strict = 0.50
        self.kill = None
        self.poll = None
    def set_memory_limit(self, mb):
        self.limit = mb
    def set_strict_threshold(self, v):
        assert self.conservative < v < 1.0, f'strict {v} must exceed conservative {self.conservative}'
        self.strict = v
    def set_conservative_threshold(self, v):
        assert 0.0 < v < self.strict, f'conservative {v} must stay below strict {self.strict}'
        self.conservative = v
    def set_kill_threshold(self, v):
        self.kill = v
    def set_poll_interval(self, v):
        self.poll = v

recorded = {}

class MockContext:
    def __init__(self, **kw):
        recorded['web_pressure'] = kw.get('memory_pressure_settings')
    def set_cache_model(self, *_): pass
    def register_uri_scheme(self, *_): pass
    def get_security_manager(self):
        return SimpleNamespace(register_uri_scheme_as_secure=lambda *_: None,
                               register_uri_scheme_as_cors_enabled=lambda *_: None)

class MockContent:
    def add_script(self, *_): pass
    def add_style_sheet(self, *_): pass
    def register_script_message_handler(self, *_): pass
    def connect(self, *_): pass

class MockRGBA:
    def __init__(self): self.color = None
    def parse(self, c): self.color = c; return True

class MockView:
    def __init__(self, **_):
        self.bg = None
        self.hidden = 0
        self.shown = 0
    def set_is_muted(self, *_): pass
    def set_background_color(self, rgba): self.bg = rgba.color
    def connect(self, *_): pass
    def load_uri(self, *_): pass
    def evaluate_javascript(self, *_): pass
    def hide(self): self.hidden += 1
    def show(self): self.shown += 1

class MockWindow:
    def __init__(self, **_):
        self.app_paintable = False
        self.visual = None
        self.shown = 0
    def set_decorated(self, *_): pass
    def set_app_paintable(self, v): self.app_paintable = v
    def get_screen(self): return SimpleNamespace(get_rgba_visual=lambda: 'RGBA_VISUAL')
    def set_visual(self, v): self.visual = v
    def set_default_size(self, *_): pass
    def add(self, *_): pass
    def connect(self, *_): pass
    def show_all(self): self.shown += 1

show_timers = {}
next_show_tid = 0
def mock_timeout_add(ms, cb):
    global next_show_tid
    next_show_tid += 1
    show_timers[next_show_tid] = (ms, cb)
    return next_show_tid

def mock_source_remove(tid):
    show_timers.pop(tid, None)
    return True

repo.GLib.Error = Exception
repo.GLib.PRIORITY_DEFAULT = 0
repo.GLib.IOCondition = SimpleNamespace(IN=1, HUP=2, ERR=4)
repo.GLib.IOChannel = SimpleNamespace(unix_new=lambda fd: fd)
repo.GLib.io_add_watch = lambda *_: 1
repo.GLib.timeout_add_seconds = lambda *_: 1
repo.GLib.timeout_add = mock_timeout_add
repo.GLib.source_remove = mock_source_remove
repo.Gio.FileMonitorFlags = SimpleNamespace(NONE=0)
repo.Gio.File = SimpleNamespace(new_for_path=lambda _: SimpleNamespace(
    monitor_file=lambda *_: SimpleNamespace(connect=lambda *_: None)))
repo.Gdk.RGBA = MockRGBA
repo.Gtk.Window = MockWindow
repo.WebKit2.MemoryPressureSettings = SimpleNamespace(new=MockPressure)
repo.WebKit2.WebsiteDataManager = SimpleNamespace(
    set_memory_pressure_settings=lambda p: recorded.__setitem__('net_pressure', p),
    new_ephemeral=lambda: 'EPHEMERAL_DM')
repo.WebKit2.WebContext = MockContext
repo.WebKit2.CacheModel = SimpleNamespace(DOCUMENT_VIEWER=0)
repo.WebKit2.UserContentManager = MockContent
repo.WebKit2.UserScript = lambda *a: a
repo.WebKit2.UserStyleSheet = lambda *a: a
repo.WebKit2.UserContentInjectedFrames = SimpleNamespace(TOP_FRAME=0)
repo.WebKit2.UserScriptInjectionTime = SimpleNamespace(START=0, END=1)
repo.WebKit2.UserStyleLevel = SimpleNamespace(USER=0)
repo.WebKit2.HardwareAccelerationPolicy = SimpleNamespace(ALWAYS=0)
repo.WebKit2.Settings = lambda **kw: kw
repo.WebKit2.WebView = MockView

def load_host(mem_mb=None, extra_env=None):
    for key in ('JSC_forceRAMSize', 'JSC_useJIT', 'JSC_jitMemoryReservationSize',
                'JSC_useFTLJIT', 'JSC_useDFGJIT', 'JSC_useConcurrentJIT', 'JSC_useDOMJIT', 'JSC_useRegExpJIT',
                'MALLOC_TRIM_THRESHOLD_', 'OMARCHY_AMBIENT_TEST_MEM_MB',
                'OMARCHY_AMBIENT_SETTING_FPS', 'OMARCHY_AMBIENT_SETTING_REST_FPS',
                'OMARCHY_AMBIENT_SETTING_URL', 'OMARCHY_AMBIENT_SETTING_JIT',
                'OMARCHY_AMBIENT_FORCE_NO_JIT', 'OMARCHY_AMBIENT_PLATFORM_PROFILE'):
        os.environ.pop(key, None)
    if mem_mb is not None:
        os.environ['OMARCHY_AMBIENT_TEST_MEM_MB'] = str(mem_mb)
    for k, v in (extra_env or {}).items():
        os.environ[k] = v
    recorded.clear()
    show_timers.clear()
    spec = importlib.util.spec_from_file_location('host_under_test', host_path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod

h0 = load_host()
say('_total_ram_mb parses MemTotal kB from meminfo file with zero forks', h0._total_ram_mb(meminfo_3g) == 3072)

h_2g = load_host(2048)
s_2g = h_2g.Scene(None)
say('<= 2560 MiB sets JSC_forceRAMSize=32MB and MALLOC_TRIM_THRESHOLD_=64KB',
    os.environ.get('JSC_forceRAMSize') == '33554432' and os.environ.get('MALLOC_TRIM_THRESHOLD_') == '65536')
say('<= 2560 MiB selects AUTO_AC_FPS=20 and PIXEL_BUDGET_LOW (720p)',
    h_2g.AUTO_AC_FPS == 20 and s_2g.effective_fps() == 20 and s_2g.pixel_budget() == 1280 * 720)
say('<= 2560 MiB sets WebProcess=96MB, local NetworkProcess=10MB, conservative=0.35, strict=0.60, poll=5s',
    recorded['web_pressure'].limit == 96 and recorded['net_pressure'].limit == 10
    and recorded['web_pressure'].conservative == 0.35 and recorded['web_pressure'].strict == 0.60
    and recorded['web_pressure'].poll == 5.0)

h_2g_override = load_host(2560, {'OMARCHY_AMBIENT_SETTING_FPS': '45'})
s_2g_override = h_2g_override.Scene(None)
say('explicit user fps= overrides low-RAM AUTO_AC_FPS ceiling', s_2g_override.effective_fps() == 45)

h_4g = load_host(4096)
s_4g = h_4g.Scene(None)
say('<= 4096 MiB selects AUTO_AC_FPS=24, PIXEL_BUDGET_LOW (720p), WebProcess=112MB, local NetworkProcess=10MB',
    h_4g.AUTO_AC_FPS == 24 and s_4g.effective_fps() == 24 and s_4g.pixel_budget() == 1280 * 720
    and recorded['web_pressure'].limit == 112 and recorded['net_pressure'].limit == 10
    and recorded['web_pressure'].conservative == 0.35 and recorded['web_pressure'].strict == 0.60
    and recorded['web_pressure'].poll == 5.0)

h_4g_url = load_host(4096, {'OMARCHY_AMBIENT_SETTING_URL': 'https://example.com'})
s_4g_url = h_4g_url.Scene(None)
say('remote URL scene skips MALLOC_TRIM_THRESHOLD_ and keeps 24MB NetworkProcess limit',
    os.environ.get('JSC_forceRAMSize') == '33554432' and 'MALLOC_TRIM_THRESHOLD_' not in os.environ
    and recorded['net_pressure'].limit == 24)

h_8g = load_host(8192)
s_8g = h_8g.Scene(None)
say('<= 8192 MiB (mid_ram) caps pixel budget to 900p, WebProcess=128MB, and local NetworkProcess=10MB',
    h_8g.MID_RAM is True and h_8g.LOW_RAM is False
    and h_8g.AUTO_AC_FPS == 60 and s_8g.effective_fps() == 60 and s_8g.pixel_budget() == 1600 * 900
    and recorded['web_pressure'].limit == 128 and recorded['net_pressure'].limit == 10)

h_16g = load_host(16384)
s_16g = h_16g.Scene(None)
say('> 8192 MiB keeps JSC=64MB, no MALLOC_TRIM_THRESHOLD_, AUTO_AC_FPS=60, PIXEL_BUDGET_HIGH (1080p)',
    os.environ.get('JSC_forceRAMSize') == '67108864' and 'MALLOC_TRIM_THRESHOLD_' not in os.environ
    and h_16g.AUTO_AC_FPS == 60 and s_16g.effective_fps() == 60 and s_16g.pixel_budget() == 1920 * 1080)
say('> 8192 MiB keeps WebProcess=192MB, local NetworkProcess=10MB, conservative=0.5, strict=0.75, poll=15s',
    recorded['web_pressure'].limit == 192 and recorded['net_pressure'].limit == 10
    and recorded['web_pressure'].conservative == 0.5 and recorded['web_pressure'].strict == 0.75
    and recorded['web_pressure'].poll == 15.0)
h_16g_url = load_host(16384, {'OMARCHY_AMBIENT_SETTING_URL': 'https://example.com'})
_ = h_16g_url.Scene(None)
say('remote URL scene on > 8192 MiB keeps 48MB NetworkProcess limit',
    recorded['net_pressure'].limit == 48)
say('normal background sets app_paintable(True) with opaque visual and theme background',
    s_16g.window.app_paintable is True and s_16g.window.visual is None and s_16g.view.bg == '#000000')

# Deferred window.show_all() until {ready: true} with 1500 ms safety fallback timer
h_show = load_host(16384)
s_ready = h_show.Scene(None)
hidden_before_ready = (s_ready.window.shown == 0 and s_ready._show_timer in show_timers
                       and show_timers[s_ready._show_timer][0] == 1500)
s_ready.message(None, SimpleNamespace(get_js_value=lambda: SimpleNamespace(to_string=lambda: '{"ready":true}')))
shown_on_ready = (s_ready.window.shown == 1 and s_ready._show_timer == 0 and len(show_timers) == 0)
s_ready.message(None, SimpleNamespace(get_js_value=lambda: SimpleNamespace(to_string=lambda: '{"ready":true}')))
no_double_show = (s_ready.window.shown == 1)

s_fallback = h_show.Scene(None)
fb_tid = s_fallback._show_timer
fb_ms, fb_cb = show_timers[fb_tid]
fb_ret = fb_cb()
shown_on_fallback = (fb_ms == 1500 and fb_ret is False and s_fallback.window.shown == 1 and s_fallback._show_timer == 0)
say('window.show_all() defers until {ready:true} and falls back cleanly at 1500 ms',
    hidden_before_ready and shown_on_ready and no_double_show and shown_on_fallback)

s_preview = h_16g.Scene(28)
say('preview mode sets app_paintable(True) with RGBA visual and transparent background',
    s_preview.window.app_paintable is True and s_preview.window.visual == 'RGBA_VISUAL' and s_preview.view.bg == 'rgba(0,0,0,0)')

h_norest = load_host(16384, {'OMARCHY_AMBIENT_SETTING_REST_FPS': '0'})
s_norest = h_norest.Scene(None)
say('rest_fps=0 disables idle rest cleanly in config', s_norest.config()['restFps'] == 0)

# Bounded Baseline-JIT (4 MiB) on > 2560 MiB local non-Wasm jit=0 vs strict JSC_useJIT=0 on <= 2560 MiB / FORCE_NO_JIT / URL
_ = load_host(2560, {'OMARCHY_AMBIENT_SETTING_JIT': '0'})
say('jit=0 on <= 2560 MiB keeps strict JSC_useJIT=0 without JIT reservation',
    os.environ.get('JSC_useJIT') == '0' and 'JSC_jitMemoryReservationSize' not in os.environ)

_ = load_host(4096, {'OMARCHY_AMBIENT_SETTING_JIT': '0'})
say('jit=0 on > 2560 MiB local non-Wasm uses bounded 4 MiB Baseline-JIT with upper JITs disabled',
    'JSC_useJIT' not in os.environ
    and os.environ.get('JSC_jitMemoryReservationSize') == '4194304'
    and os.environ.get('JSC_useFTLJIT') == '0'
    and os.environ.get('JSC_useDFGJIT') == '0'
    and os.environ.get('JSC_useConcurrentJIT') == '0'
    and os.environ.get('JSC_useDOMJIT') == '0'
    and os.environ.get('JSC_useRegExpJIT') == '0')

_ = load_host(16384, {'OMARCHY_AMBIENT_SETTING_JIT': '0', 'OMARCHY_AMBIENT_FORCE_NO_JIT': '1'})
say('OMARCHY_AMBIENT_FORCE_NO_JIT=1 forces strict JSC_useJIT=0 even on > 2560 MiB',
    os.environ.get('JSC_useJIT') == '0' and 'JSC_jitMemoryReservationSize' not in os.environ)

_ = load_host(16384, {'OMARCHY_AMBIENT_SETTING_JIT': '0', 'OMARCHY_AMBIENT_SETTING_URL': 'https://example.com'})
say('jit=0 on remote URL scene keeps strict JSC_useJIT=0',
    os.environ.get('JSC_useJIT') == '0' and 'JSC_jitMemoryReservationSize' not in os.environ)

# gc.collect() + malloc_trim(0) on ready & occluded + 1.0s debounced view.hide() / immediate view.show()
h_diet = load_host(16384)
trim_calls = {'gc': 0, 'trim': 0}
orig_gc_collect = h_diet.gc.collect
h_diet.gc.collect = lambda *a: (trim_calls.__setitem__('gc', trim_calls['gc'] + 1), orig_gc_collect(*a))[1]
h_diet._LIBC = SimpleNamespace(malloc_trim=lambda _: trim_calls.__setitem__('trim', trim_calls['trim'] + 1))

s_diet = h_diet.Scene(None)
s_diet.message(None, SimpleNamespace(get_js_value=lambda: SimpleNamespace(to_string=lambda: '{"ready":true}')))
trimmed_on_ready = (trim_calls['gc'] == 1 and trim_calls['trim'] == 1)

# Brief occlusion (< 1.0s) trims immediately, schedules 1000ms hide timer, and cancels cleanly if visible returns early
s_diet._apply_ambient_state({'cursor_over_window': False, 'occluded': True, 'visible': 0.0})
trimmed_on_occlude = (trim_calls['gc'] == 2 and trim_calls['trim'] == 2)
hide_tid = s_diet._occluded_hide_timer
debounced_pending = (hide_tid in show_timers and show_timers[hide_tid][0] == 1000
                     and s_diet.view.hidden == 0 and s_diet.window.app_paintable is True)
s_diet._apply_ambient_state({'cursor_over_window': False, 'occluded': False, 'visible': 100.0})
cancelled_before_1s = (s_diet._occluded_hide_timer == 0 and hide_tid not in show_timers and s_diet.view.hidden == 0)

# Sustained occlusion (>= 1.0s) hides view while keeping window themed, and visible immediately re-shows view
s_diet._apply_ambient_state({'cursor_over_window': False, 'occluded': True, 'visible': 0.0})
hide_tid2 = s_diet._occluded_hide_timer
_, hide_cb = show_timers.pop(hide_tid2)
hide_ret = hide_cb()
hidden_after_1s = (hide_ret is False and s_diet.view.hidden == 1 and s_diet._view_hidden is True
                   and s_diet.window.app_paintable is False and trim_calls['trim'] == 4)
s_diet._apply_ambient_state({'cursor_over_window': False, 'occluded': False, 'visible': 100.0})
shown_immediately = (s_diet.view.shown == 1 and s_diet._view_hidden is False and s_diet.window.app_paintable is True)
say('gc.collect()+malloc_trim(0) run on ready/occluded and 1.0s debounced view.hide()/immediate view.show() work',
    trimmed_on_ready and trimmed_on_occlude and debounced_pending and cancelled_before_1s
    and hidden_after_1s and shown_immediately)

# Direct /sys/firmware/acpi/platform_profile read preferred over Gio.DBusProxy
prof_file = os.path.join(os.path.dirname(meminfo_3g), 'platform_profile')
with open(prof_file, 'w') as f:
    f.write('low-power\n')
dbus_calls = 0
def forbidden_bus_get(*_):
    global dbus_calls
    dbus_calls += 1
    raise RuntimeError('DBus should not be queried when platform_profile sysfs exists')
repo.Gio.bus_get_sync = forbidden_bus_get
h_prof = load_host(16384, {'OMARCHY_AMBIENT_PLATFORM_PROFILE': prof_file})
s_prof = h_prof.Scene(None)
sysfs_low_power_ok = (dbus_calls == 0 and s_prof._sysfs_platform_profile is True
                      and s_prof.power_profiles is None and s_prof.power_saver is True
                      and s_prof.effective_fps() == 15 and s_prof.pixel_budget() == 1600 * 900)
with open(prof_file, 'w') as f:
    f.write('balanced\n')
s_prof._refresh_sysfs_platform_profile()
sysfs_balanced_ok = (dbus_calls == 0 and s_prof.power_saver is False
                     and s_prof.effective_fps() == 60 and s_prof.pixel_budget() == 1920 * 1080)
del repo.Gio.bus_get_sync
say('sysfs platform_profile is read directly without spawning Gio.DBusProxy and updates live',
    sysfs_low_power_ok and sysfs_balanced_ok)

sys.exit(1 if failures else 0)
EOF
cat "$scratch/host-ram.out"
[[ $(grep -c '^ok' "$scratch/host-ram.out") == 21 ]] || failures=$((failures + 1))

# ------------------------------------------------------------ adaptive CPU/GPU governor & bmalloc pressure
PYTHONPATH=$scratch/gi OMARCHY_AMBIENT_SOURCE=governor-test OMARCHY_AMBIENT_SOURCE_DIR=$scratch/scene XDG_CACHE_HOME=$scratch/cache \
  OMARCHY_AMBIENT_POWER_SUPPLIES=$scratch/power "$real_python" - "$ROOT/web/host.py" "$scratch" >"$scratch/host-gov.out" 2>&1 <<'EOF'
import importlib.util, os, sys
from pathlib import Path
from types import SimpleNamespace
import gi.repository as repo

host_path, scratch_dir = sys.argv[1], Path(sys.argv[2])
failures = 0
def say(name, ok, detail=''):
    global failures
    print(('ok   ' if ok else 'FAIL ') + name + (f' ({detail})' if not ok and detail else ''))
    if not ok:
        failures += 1

class MockPressure:
    def set_memory_limit(self, *_): pass
    def set_strict_threshold(self, *_): pass
    def set_conservative_threshold(self, *_): pass
    def set_kill_threshold(self, *_): pass
    def set_poll_interval(self, *_): pass

class MockContext:
    def __init__(self, **_): pass
    def set_cache_model(self, *_): pass
    def register_uri_scheme(self, *_): pass
    def get_security_manager(self):
        return SimpleNamespace(register_uri_scheme_as_secure=lambda *_: None,
                               register_uri_scheme_as_cors_enabled=lambda *_: None)

class MockContent:
    def add_script(self, *_): pass
    def add_style_sheet(self, *_): pass
    def register_script_message_handler(self, *_): pass
    def connect(self, *_): pass

class MockRGBA:
    def parse(self, *_): return True

told = []

class MockView:
    def __init__(self, **_): pass
    def set_is_muted(self, *_): pass
    def set_background_color(self, *_): pass
    def connect(self, *_): pass
    def load_uri(self, *_): pass
    def evaluate_javascript(self, script, *_): told.append(script)

class MockWindow:
    def __init__(self, **_): pass
    def set_decorated(self, *_): pass
    def set_app_paintable(self, *_): pass
    def get_screen(self): return SimpleNamespace(get_rgba_visual=lambda: 'RGBA_VISUAL')
    def set_visual(self, *_): pass
    def set_default_size(self, *_): pass
    def add(self, *_): pass
    def connect(self, *_): pass
    def show_all(self): pass

active_timers = {}
next_timer_id = 0
def mock_timeout_add_seconds(interval, cb):
    global next_timer_id
    next_timer_id += 1
    active_timers[next_timer_id] = (interval, cb)
    return next_timer_id

def mock_source_remove(tid):
    active_timers.pop(tid, None)
    return True

repo.GLib.Error = Exception
repo.GLib.PRIORITY_DEFAULT = 0
repo.GLib.IOCondition = SimpleNamespace(IN=1, HUP=2, ERR=4)
repo.GLib.IOChannel = SimpleNamespace(unix_new=lambda fd: fd)
repo.GLib.io_add_watch = lambda *_: 1
repo.GLib.timeout_add_seconds = mock_timeout_add_seconds
repo.GLib.timeout_add = lambda interval, cb: mock_timeout_add_seconds(interval, cb)
repo.GLib.source_remove = mock_source_remove
repo.Gio.FileMonitorFlags = SimpleNamespace(NONE=0)
repo.Gio.File = SimpleNamespace(new_for_path=lambda _: SimpleNamespace(
    monitor_file=lambda *_: SimpleNamespace(connect=lambda *_: None)))
repo.Gdk.RGBA = MockRGBA
repo.Gtk.Window = MockWindow
repo.Gtk.main_quit = lambda: None
repo.WebKit2.MemoryPressureSettings = SimpleNamespace(new=MockPressure)
repo.WebKit2.WebsiteDataManager = SimpleNamespace(
    set_memory_pressure_settings=lambda *_: None,
    new_ephemeral=lambda: 'EPHEMERAL_DM')
repo.WebKit2.WebContext = MockContext
repo.WebKit2.CacheModel = SimpleNamespace(DOCUMENT_VIEWER=0)
repo.WebKit2.UserContentManager = MockContent
repo.WebKit2.UserScript = lambda *a: a
repo.WebKit2.UserStyleSheet = lambda *a: a
repo.WebKit2.UserContentInjectedFrames = SimpleNamespace(TOP_FRAME=0)
repo.WebKit2.UserScriptInjectionTime = SimpleNamespace(START=0, END=1)
repo.WebKit2.UserStyleLevel = SimpleNamespace(USER=0)
repo.WebKit2.HardwareAccelerationPolicy = SimpleNamespace(ALWAYS=0)
repo.WebKit2.Settings = lambda **kw: kw
repo.WebKit2.WebView = MockView

def write(path, text):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(str(text))

def load_gov_host(mem_mb=16384, extra_env=None):
    for key in ('Malloc', 'JSC_forceRAMSize', 'MALLOC_TRIM_THRESHOLD_', 'OMARCHY_AMBIENT_TEST_MEM_MB',
                'OMARCHY_AMBIENT_SETTING_FPS', 'OMARCHY_AMBIENT_REFRESH', 'OMARCHY_AMBIENT_DRM_SYSFS',
                'OMARCHY_AMBIENT_PROC_FS', 'OMARCHY_AMBIENT_OUTPUT'):
        os.environ.pop(key, None)
    os.environ['OMARCHY_AMBIENT_TEST_MEM_MB'] = str(mem_mb)
    for k, v in (extra_env or {}).items():
        os.environ[k] = str(v)
    active_timers.clear()
    told.clear()
    spec = importlib.util.spec_from_file_location('host_gov_test', host_path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod

h = load_gov_host(2048)
say('local scene leaves Malloc unset so WebProcess MemoryPressureHandler installs',
    'Malloc' not in os.environ and os.environ.get('JSC_useWasm') == '0')

# 1. Ivy Bridge (mini): rc6_residency_ms=0 + rc6p_residency_ms + rc6pp_residency_ms in power/
drm_ivb = scratch_dir / 'drm_ivb'
write(drm_ivb / 'card0/power/rc6_residency_ms', '0\n')
write(drm_ivb / 'card0/power/rc6p_residency_ms', '1000\n')
write(drm_ivb / 'card0/power/rc6pp_residency_ms', '200\n')
m_ivb = h.GpuMeter(drm_ivb)
m_ivb.prime(0.0)
write(drm_ivb / 'card0/power/rc6p_residency_ms', '4500\n')   # +3500 ms
write(drm_ivb / 'card0/power/rc6pp_residency_ms', '300\n')   # +100 ms -> total +3600 ms / 5000 ms = 28% busy
ivb_busy = m_ivb.sample(5.0)
say('Ivy Bridge sums sibling rc6 + rc6p + rc6pp residency counters cleanly',
    m_ivb.kind == 'rc6' and len(m_ivb.paths) == 3 and ivb_busy is not None and abs(ivb_busy - 28.0) < 1e-6, f'{ivb_busy}')

# 2. Broadwell (mbp-intel): gt/gt0/rc6_residency_ms takes precedence without double-counting power/
drm_bdw = scratch_dir / 'drm_bdw'
write(drm_bdw / 'card0/gt/gt0/rc6_residency_ms', '1000\n')
write(drm_bdw / 'card0/power/rc6_residency_ms', '9999\n')
m_bdw = h.GpuMeter(drm_bdw)
m_bdw.prime(0.0)
write(drm_bdw / 'card0/gt/gt0/rc6_residency_ms', '3000\n')   # +2000 ms / 5000 ms = 60% busy
bdw_busy = m_bdw.sample(5.0)
say('Broadwell reads gt/gt0 rc6_residency_ms without double-counting power/',
    m_bdw.kind == 'rc6' and len(m_bdw.paths) == 1 and bdw_busy is not None and abs(bdw_busy - 60.0) < 1e-6, f'{bdw_busy}')

# 3. Intel Xe gtidle + 8% max baseline cap
drm_xe = scratch_dir / 'drm_xe'
write(drm_xe / 'card0/device/tile0/gt0/gtidle/idle_residency_ms', '0\n')
m_xe = h.GpuMeter(drm_xe)
m_xe.prime(0.0)
write(drm_xe / 'card0/device/tile0/gt0/gtidle/idle_residency_ms', '2750\n')  # 45% raw busy during noisy rest
m_xe.calibrate_from_rest(5.0)
write(drm_xe / 'card0/device/tile0/gt0/gtidle/idle_residency_ms', '5650\n')  # +2900 ms / 5000 ms = 42% raw -> 42 - 8 = 34%
xe_busy = m_xe.sample(10.0)
say('Xe gtidle works and baseline cap never subtracts more than 8%',
    abs(m_xe.baseline - 8.0) < 1e-6 and xe_busy is not None and abs(xe_busy - 34.0) < 1e-6, f'base={m_xe.baseline}, busy={xe_busy}')

# 4. Frozen RC6 counter guard (ever_advanced)
drm_frozen = scratch_dir / 'drm_frozen'
write(drm_frozen / 'card0/gt/gt0/rc6_residency_ms', '0\n')
m_frz = h.GpuMeter(drm_frozen)
m_frz.prime(0.0)
r1 = m_frz.sample(5.0)
r2 = m_frz.sample(10.0)
write(drm_frozen / 'card0/gt/gt0/rc6_residency_ms', '2500\n')  # advances +2500 ms / 5000 ms = 50%
r3 = m_frz.sample(15.0)
r4 = m_frz.sample(20.0)  # now genuinely 100% saturated after having advanced once
say('frozen RC6 counter returns None until ever_advanced latches True',
    r1 is None and r2 is None and m_frz.ever_advanced is True and abs(r3 - 50.0) < 1e-6 and abs(r4 - 100.0) < 1e-6,
    f'{(r1, r2, r3, r4)}')

# 5. Apple Silicon Asahi agx_stats busy_ns & AMD gpu_busy_percent
drm_agx = scratch_dir / 'drm_agx'
write(drm_agx / 'card1-HDMI-A-1/device/agx_stats', 'busy_ns 99999999999\n')
write(drm_agx / 'card1/device/agx_stats', 'util1 10.0\nbusy_ns 1000000000\ntemperature_raw 2800\n')
m_agx = h.GpuMeter(drm_agx)
m_agx.prime(0.0)
write(drm_agx / 'card1/device/agx_stats', 'util1 36.0\nbusy_ns 2800000000\ntemperature_raw 2900\n')
agx_busy = m_agx.sample(5.0)  # +1.8e9 ns / 5e9 ns = 36%
drm_amd = scratch_dir / 'drm_amd'
write(drm_amd / 'card0/device/gpu_busy_percent', '37\n')
m_amd = h.GpuMeter(drm_amd)
say('Asahi agx_stats busy_ns and AMD gpu_busy_percent report exact busy %',
    m_agx.kind == 'agx_busy_ns' and abs(agx_busy - 36.0) < 1e-6 and m_amd.sample(5.0) == 37.0, f'agx={agx_busy}')

# 6. Mock /proc Process CPU meter (host.py + child WebKitWebProcess, ignoring NetworkProcess)
proc_mock = scratch_dir / 'proc_mock'
def make_stat(pid, comm, ppid, utime, stime):
    zeros = ' '.join(['0'] * 30)
    write(proc_mock / f'{pid}/stat', f'{pid} ({comm}) S {ppid} 1 1 0 -1 0 0 0 0 0 {utime} {stime} {zeros}\n')

make_stat(500, 'python3', 1, 10, 5)
make_stat(501, 'WebKitWebProces', 500, 100, 20)
make_stat(502, 'WebKitNetworkPr', 500, 900, 900)
cpu_m = h.ProcCpuMeter(root_pid=500, proc_root=proc_mock, clk_tck=100)
cpu_m.prime(0.0)
make_stat(500, 'python3', 1, 25, 10)          # +20 ticks
make_stat(501, 'WebKitWebProces', 500, 260, 40) # +180 ticks -> total +200 ticks = 2.0s / 5.0s = 40%
make_stat(502, 'WebKitNetworkPr', 500, 1900, 1900)
cpu_pct = cpu_m.sample(5.0)
say('ProcCpuMeter sums host.py + child WebKitWebProcess ticks with zero forks',
    cpu_pct is not None and abs(cpu_pct - 40.0) < 1e-6, f'{cpu_pct}')

# 7. Full Scene adaptive governor: arming/disarming, step-down, <=24fps 720p coupling, and learned['fps']
drm_gov = scratch_dir / 'drm_gov'
proc_gov = scratch_dir / 'proc_gov'
write(drm_gov / 'card0/gt/gt0/rc6_residency_ms', '1000\n')
make_stat_gov = lambda pid, comm, ppid, u, s: write(
    proc_gov / f'{pid}/stat', f'{pid} ({comm}) S {ppid} 1 1 0 -1 0 0 0 0 0 {u} {s} ' + ' '.join(['0'] * 30) + '\n')
my_pid = os.getpid()
make_stat_gov(my_pid, 'python3', 1, 10, 0)
make_stat_gov(my_pid + 100000, 'WebKitWebProces', my_pid, 20, 0)

h_fixed = load_gov_host(16384, {'OMARCHY_AMBIENT_SETTING_FPS': '45', 'OMARCHY_AMBIENT_DRM_SYSFS': drm_gov, 'OMARCHY_AMBIENT_PROC_FS': proc_gov})
s_fixed = h_fixed.Scene(None)
s_prev = h_fixed.Scene(28)
say('governor stays disarmed when explicit fps= is set or in preview mode',
    s_fixed._governor_timer == 0 and s_prev._governor_timer == 0)

h_48hz = load_gov_host(16384, {'OMARCHY_AMBIENT_REFRESH': '48', 'OMARCHY_AMBIENT_DRM_SYSFS': drm_gov, 'OMARCHY_AMBIENT_PROC_FS': proc_gov})
s_48hz = h_48hz.Scene(None)
say('governor caps initial auto level by display refresh rate (48 Hz -> 40 fps)',
    s_48hz.effective_fps() == 40)

h_auto = load_gov_host(16384, {'OMARCHY_AMBIENT_REFRESH': '60', 'OMARCHY_AMBIENT_DRM_SYSFS': drm_gov, 'OMARCHY_AMBIENT_PROC_FS': proc_gov})
if h_auto.LEARNED.exists():
    h_auto.LEARNED.unlink()
s_auto = h_auto.Scene(None)
s_auto._gpu_meter.prime(0.0)
s_auto._cpu_meter.prime(0.0)
armed_at_boot = s_auto._governor_timer != 0 and s_auto.effective_fps() == 60 and s_auto.pixel_budget() == 1920 * 1080

# Disarms on resting (cursor_over_window) and paused (occluded), re-arms when active
s_auto._apply_ambient_state({'cursor_over_window': True, 'occluded': False, 'visible': 100.0})
disarmed_on_rest = s_auto._governor_timer == 0
s_auto._apply_ambient_state({'cursor_over_window': False, 'occluded': True, 'visible': 0.0})
disarmed_on_pause = s_auto._governor_timer == 0
s_auto._apply_ambient_state({'cursor_over_window': False, 'occluded': False, 'visible': 100.0})
rearmed_on_wake = s_auto._governor_timer != 0
say('governor arms on active fps=auto and disarms when resting or paused',
    armed_at_boot and disarmed_on_rest and disarmed_on_pause and rearmed_on_wake)

# Prime at t=10.0, then step down 60 -> 40 -> 30 on >30% GPU, and 30 -> 24 on >35% CPU
write(drm_gov / 'card0/gt/gt0/rc6_residency_ms', '1000\n')
make_stat_gov(my_pid, 'python3', 1, 10, 0)
make_stat_gov(my_pid + 100000, 'WebKitWebProces', my_pid, 20, 0)
s_auto._gpu_meter.prime(10.0)
s_auto._cpu_meter.prime(10.0)

write(drm_gov / 'card0/gt/gt0/rc6_residency_ms', '4000\n')  # +3000/5000 => 40% GPU (>30%), cpu ~0%
s_auto._on_governor_tick(15.0)
fps_after_1 = s_auto.effective_fps()
budget_after_1 = s_auto.pixel_budget()
persisted_after_single_gpu_spike = h_auto.read_learned('auto').get('fps')

write(drm_gov / 'card0/gt/gt0/rc6_residency_ms', '7200\n')  # +3200/5000 => 36% GPU (>30%), 2nd consecutive tick
s_auto._on_governor_tick(20.0)
fps_after_2 = s_auto.effective_fps()
budget_after_2 = s_auto.pixel_budget()

write(drm_gov / 'card0/gt/gt0/rc6_residency_ms', '11700\n') # +4500/5000 => 10% GPU (<=30%)
make_stat_gov(my_pid + 100000, 'WebKitWebProces', my_pid, 220, 0) # +200 ticks / 100 Hz / 5s => 40% CPU (>35%)
s_auto._on_governor_tick(25.0)
fps_after_3 = s_auto.effective_fps()
budget_after_3 = s_auto.pixel_budget()
persisted = h_auto.read_learned('auto').get('fps')

s_recalled = h_auto.Scene(None)
say('over 30% GPU / 35% CPU steps 60->40->30->24, couples <=24fps to 720p, and persists learned fps',
    (fps_after_1, budget_after_1) == (40, 1920 * 1080)
    and persisted_after_single_gpu_spike is None
    and (fps_after_2, budget_after_2) == (30, 1920 * 1080)
    and (fps_after_3, budget_after_3) == (24, 1280 * 720)
    and persisted == 24
    and s_recalled.effective_fps() == 24 and s_recalled.pixel_budget() == 1280 * 720,
    f'steps={(fps_after_1, fps_after_2, fps_after_3)}, budgets={(budget_after_1, budget_after_2, budget_after_3)}, p1={persisted_after_single_gpu_spike}, persisted={persisted}')

# 8. Battery mode does not corrupt AC _auto_fps ceiling, and 3 clean AC ticks step back up
s_auto.battery = True
write(drm_gov / 'card0/gt/gt0/rc6_residency_ms', '13700\n') # 60% GPU while on battery
s_auto._on_governor_tick(30.0)
ac_preserved_on_battery = (s_auto._auto_fps == 24)
s_auto.battery = False
# 3 clean ticks (<= 16.5% GPU and <= 19.25% CPU) step 24 -> 30 and lift learned['fps']
write(drm_gov / 'card0/gt/gt0/rc6_residency_ms', '18500\n') # 4% GPU
s_auto._on_governor_tick(35.0)
write(drm_gov / 'card0/gt/gt0/rc6_residency_ms', '23300\n') # 4% GPU
s_auto._on_governor_tick(40.0)
fps_before_3rd_clean = s_auto.effective_fps()
write(drm_gov / 'card0/gt/gt0/rc6_residency_ms', '28100\n') # 4% GPU
s_auto._on_governor_tick(45.0)
fps_after_step_up = s_auto.effective_fps()
persisted_after_step_up = h_auto.read_learned('auto').get('fps')
say('battery leaves AC ceiling intact and 3 clean ticks step governor back up (24->30)',
    ac_preserved_on_battery and fps_before_3rd_clean == 24
    and fps_after_step_up == 30 and persisted_after_step_up == 30,
    f'batt={ac_preserved_on_battery}, before3={fps_before_3rd_clean}, up={fps_after_step_up}, persisted={persisted_after_step_up}')

# 9. Socket2 ambient>>{output},covered|locked|off|visible instant occlusion & state JSON lock preservation
h_occ = load_gov_host(16384, {'OMARCHY_AMBIENT_OUTPUT': 'eDP-1', 'OMARCHY_AMBIENT_DRM_SYSFS': drm_gov, 'OMARCHY_AMBIENT_PROC_FS': proc_gov})
s_occ = h_occ.Scene(None)
told.clear()
r_fd, w_fd = os.pipe()
os.set_blocking(r_fd, False)
chan = SimpleNamespace(unix_get_fd=lambda: r_fd)

os.write(w_fd, b'ambient>>DP-2,covered\n')
s_occ._on_hypr_event(chan, repo.GLib.IOCondition.IN)
ignored_other_out = (s_occ.occluded is False and len(told) == 0)

os.write(w_fd, b'ambient>>eDP-1,covered\n')
s_occ._on_hypr_event(chan, repo.GLib.IOCondition.IN)
paused_on_covered = (s_occ.occluded is True and any('"paused": true' in m for m in told))

told.clear()
os.write(w_fd, b'ambient>>eDP-1,visible\n')
s_occ._on_hypr_event(chan, repo.GLib.IOCondition.IN)
resumed_on_visible = (s_occ.occluded is False and any('"paused": false' in m for m in told))

told.clear()
os.write(w_fd, b'ambient>>eDP-1,locked\r\n')
s_occ._on_hypr_event(chan, repo.GLib.IOCondition.IN)
paused_on_locked = (s_occ.occluded is True and any('"paused": true' in m for m in told))

# Even if opaque_visible_rects is non-empty while locked/off, _parse_ambient_state keeps occluded=True
locked_json = s_occ._parse_ambient_state('[{"name":"eDP-1","state":"locked","visible":100.0,"opaque_visible_rects":[[0,0,1920,1080]]}]')
off_json = s_occ._parse_ambient_state('[{"name":"eDP-1","state":"off","visible":100.0,"opaque_visible_rects":[[0,0,1920,1080]]}]')
os.close(r_fd)
os.close(w_fd)
say('ambient>> socket2 covered/locked/off/visible pauses and resumes instantaneously',
    ignored_other_out and paused_on_covered and resumed_on_visible and paused_on_locked
    and locked_json['occluded'] is True and off_json['occluded'] is True)

sys.exit(1 if failures else 0)
EOF
cat "$scratch/host-gov.out"
[[ $(grep -c '^ok' "$scratch/host-gov.out") == 13 ]] || failures=$((failures + 1))

# ------------------------------------------------------------ the runtime & crystal-drift
if command -v node >/dev/null; then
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
  assert "bundled $(basename "$dir") is an HTML or SVG scene with a poster" test \( -f "$dir/index.html" -o -f "$dir/scene.svg" \) -a -f "$dir/poster.jpg"
done

finish_tests
