#!/usr/bin/env python3
"""An HTML scene as a live background or screensaver.

`omarchy-ambient web` runs this through the layer library, which turns its
window into a layer surface on OMARCHY_AMBIENT_OUTPUT. The page loads from the
source's directory as ambient://scene/, so ES modules, fetch() and textures
work without a server, and the Three.js this ships with is at
ambient://scene/_ambient/three/. runtime.js runs before the page and keeps it
within the frame rate limit and the resolution; this side tells it the
limit, the battery and the fps counter, and remembers what it learned.

With --preview SKEW it is the selector's live preview instead: a box over the
carousel's selected slice (OMARCHY_AMBIENT_RECT), cut to the slice's slanted
shape, at no more than 30 fps. It learns nothing, says "click" when clicked so
the carousel can apply the scene, ends when the carousel closes its stdin,
and leaves a poster for a scene that has none of its own.

WebKitGTK and PyGObject come with every Omarchy (Aether uses them).
"""
import ctypes
import gc
import json
import mimetypes
import os
import signal
import socket
import sys
import threading
import time
import tomllib
import urllib.parse
from pathlib import Path

# The layer library is loaded in this process already. The processes WebKit
# starts have no window to turn into a layer, so they don't get it.
_layer = os.environ.get('OMARCHY_AMBIENT_LAYER_LIB')
if _layer and 'LD_PRELOAD' in os.environ:
    kept = [p for p in os.environ['LD_PRELOAD'].split(':') if p and p != _layer]
    if kept:
        os.environ['LD_PRELOAD'] = ':'.join(kept)
    else:
        del os.environ['LD_PRELOAD']

env = os.environ.get
ROOT = Path(env('OMARCHY_AMBIENT_SOURCE_DIR') or '.').resolve()
SETTINGS = {k[len('OMARCHY_AMBIENT_SETTING_'):].lower(): v
            for k, v in os.environ.items() if k.startswith('OMARCHY_AMBIENT_SETTING_')}


LOCAL_NETWORK_LIMIT_MB = 10
OCCLUDED_HIDE_DELAY_MS = 1000
PIXEL_BUDGET_HIGH = 1920 * 1080
PIXEL_BUDGET_MID = 1600 * 900
PIXEL_BUDGET_LOW = 1280 * 720

try:
    _LIBC = ctypes.CDLL('libc.so.6')
except OSError:
    _LIBC = None


def _trim_process_memory():
    gc.collect()
    if _LIBC is not None and hasattr(_LIBC, 'malloc_trim'):
        try:
            _LIBC.malloc_trim(0)
        except Exception:
            pass


def _total_ram_mb(meminfo='/proc/meminfo'):
    override = env('OMARCHY_AMBIENT_TEST_MEM_MB')
    if override:
        override = override.strip()
        if override.isdigit() and int(override) > 0:
            return int(override)
    try:
        with open(meminfo, 'r', encoding='ascii', errors='ignore') as f:
            for line in f:
                if line.startswith('MemTotal:'):
                    parts = line.split()
                    if len(parts) >= 2 and parts[1].isdigit():
                        return int(parts[1]) // 1024
    except OSError:
        pass
    return 0


def _ram_profile(ram_mb, has_url=None):
    if has_url is None:
        has_url = bool((SETTINGS.get('url') or '').strip())
    low_ram = 0 < ram_mb <= 4096
    very_low_ram = 0 < ram_mb <= 2560
    mid_ram = 4096 < ram_mb <= 8192
    if low_ram:
        return {
            'low_ram': True,
            'mid_ram': False,
            'jsc_ram_size': '33554432',
            'malloc_trim_threshold': '65536',
            'auto_ac_fps': 20 if very_low_ram else 24,
            'pixel_budget_ac': PIXEL_BUDGET_LOW,
            'web_limit_mb': 96 if very_low_ram else 112,
            'network_limit_mb': 24 if has_url else LOCAL_NETWORK_LIMIT_MB,
            'conservative_threshold': 0.35,
            'strict_threshold': 0.60,
            'poll_interval': 5.0,
        }
    if mid_ram:
        return {
            'low_ram': False,
            'mid_ram': True,
            'jsc_ram_size': '67108864',
            'malloc_trim_threshold': None,
            'auto_ac_fps': 60,
            'pixel_budget_ac': PIXEL_BUDGET_MID,
            'web_limit_mb': 128,
            'network_limit_mb': 32 if has_url else LOCAL_NETWORK_LIMIT_MB,
            'conservative_threshold': 0.45,
            'strict_threshold': 0.70,
            'poll_interval': 10.0,
        }
    return {
        'low_ram': False,
        'mid_ram': False,
        'jsc_ram_size': '67108864',
        'malloc_trim_threshold': None,
        'auto_ac_fps': 60,
        'pixel_budget_ac': PIXEL_BUDGET_HIGH,
        'web_limit_mb': 192,
        'network_limit_mb': 48 if has_url else LOCAL_NETWORK_LIMIT_MB,
        'conservative_threshold': 0.5,
        'strict_threshold': 0.75,
        'poll_interval': 15.0,
    }


def _has_wasm(root):
    try:
        for _dirpath, _dirnames, filenames in os.walk(root):
            if any(name.endswith('.wasm') for name in filenames):
                return True
    except OSError:
        return True
    return False


# The Baseline JIT's executable memory: JSC reserves far more than a scene's
# loops ever fill. WebAssembly compiles into the same pool, so a scene that
# names it gets twice the room.
JIT_RESERVATION_BYTES = 8 * 1024 * 1024
JIT_RESERVATION_WASM_BYTES = 16 * 1024 * 1024
WASM_SCAN_SUFFIXES = ('.html', '.htm', '.js', '.mjs', '.svg')
WASM_SCAN_MAX_FILES = 256
WASM_SCAN_MAX_BYTES = 16 * 1024 * 1024


def _references_wasm(root):
    """A page or script under root names WebAssembly or a .wasm file. A
    directory too big to read through counts as naming it."""
    files = budget = 0
    try:
        for dirpath, _dirnames, filenames in os.walk(root):
            for name in filenames:
                lower = name.lower()
                if lower.endswith('.wasm'):
                    return True
                if not lower.endswith(WASM_SCAN_SUFFIXES):
                    continue
                path = os.path.join(dirpath, name)
                if not os.path.isfile(path):
                    continue
                files += 1
                if files > WASM_SCAN_MAX_FILES or budget >= WASM_SCAN_MAX_BYTES:
                    return True
                with open(path, 'rb') as f:
                    text = f.read(WASM_SCAN_MAX_BYTES - budget).lower()
                budget += len(text)
                if b'wasm' in text or b'webassembly' in text:
                    return True
    except OSError:
        return True
    return False


def jit_reservation_size(root, has_url=False):
    """JSC_jitMemoryReservationSize for a scene left with the Baseline JIT alone."""
    if has_url or _references_wasm(root):
        return str(JIT_RESERVATION_WASM_BYTES)
    return str(JIT_RESERVATION_BYTES)


# ------------------------------------------------------------ cgroup reclaim
# `omarchy-ambient web` runs a background's host in a transient scope of its
# own (omarchy-ambient-web-<output>-<pid>.scope), which holds this process and
# the ones WebKit starts and nothing else. Writing to that scope's
# memory.reclaim has the kernel push its cold pages into zram: nothing is
# killed and the page keeps its state. Any other cgroup (the session's, an
# app.slice shared with other programs) is never written to.
RECLAIM_SCOPE_PREFIX = 'omarchy-ambient-web-'
COLD_RECLAIM_BYTES = 64 * 1024 * 1024
COLD_RECLAIM_DELAY_MS = 3000
OCCLUDED_RECLAIM_BYTES = 256 * 1024 * 1024
OCCLUDED_RECLAIM_DELAY_MS = 3000
# A timer this late was held up by SIGSTOP or suspend, not by the main loop.
OCCLUDED_RECLAIM_LATE_SECONDS = 1.0


def own_cgroup(proc_cgroup='/proc/self/cgroup'):
    """This process's cgroup v2 path, as /user.slice/...; None without one."""
    try:
        with open(proc_cgroup, 'r', encoding='utf-8', errors='replace') as f:
            for line in f:
                if line.startswith('0::'):
                    path = line[3:].rstrip('\n')
                    if (not path.startswith('/') or path.endswith(' (deleted)')
                            or '..' in path.split('/')):
                        return None
                    return path
    except OSError:
        pass
    return None


def swap_active(proc_swaps='/proc/swaps'):
    """A swap device (zram, a partition, a file) is on."""
    try:
        with open(proc_swaps, 'r', encoding='utf-8', errors='replace') as f:
            for line in f.readlines()[1:]:
                parts = line.split()
                if len(parts) >= 3 and parts[2].isdigit() and int(parts[2]) > 0:
                    return True
    except OSError:
        pass
    return False


def reclaim_file(proc_cgroup='/proc/self/cgroup', cgroup_fs='/sys/fs/cgroup', proc_swaps='/proc/swaps'):
    """memory.reclaim of this process's cgroup, when that is a background's own
    scope, the file can be written and there is swap to reclaim into; else None."""
    path = own_cgroup(proc_cgroup)
    if path is None:
        return None
    name = path.rsplit('/', 1)[-1]
    if not name.startswith(RECLAIM_SCOPE_PREFIX) or not name.endswith('.scope'):
        return None
    target = os.path.join(cgroup_fs, path.lstrip('/'), 'memory.reclaim')
    if not os.path.isfile(target) or not os.access(target, os.W_OK):
        return None
    if not swap_active(proc_swaps):
        return None
    return target


def reclaim_wanted(preview, placement, argv):
    """Only a background reclaims: not the selector's preview, a poster or the
    screensaver, which are short-lived or in nobody's scope."""
    return not preview and placement == 'background' and '--poster' not in argv[1:]


class CgroupReclaimer:
    """Writes to memory.reclaim from a thread of its own: the write blocks
    while the kernel compresses pages (50 to 900 ms), which the main loop and
    the Wayland connection must never wait for."""

    def __init__(self, resolve=reclaim_file):
        self._resolve = resolve
        self._lock = threading.Lock()
        self._busy = False
        self.enabled = resolve() is not None

    def request(self, amount):
        """Asks for `amount` bytes back; False when off or one write is still going."""
        if not self.enabled:
            return False
        with self._lock:
            if self._busy:
                return False
            self._busy = True
        threading.Thread(target=self._write, args=(int(amount),), name='ambient-reclaim', daemon=True).start()
        return True

    def _write(self, amount):
        try:
            # Looked up again each time: never a cgroup this process moved to since.
            target = self._resolve()
            if target is None:
                return
            fd = os.open(target, os.O_WRONLY | os.O_CLOEXEC)
            try:
                os.write(fd, str(amount).encode('ascii'))
            finally:
                os.close(fd)
        except OSError:
            # EAGAIN: the kernel found less to reclaim than was asked.
            pass
        finally:
            with self._lock:
                self._busy = False


TOTAL_RAM_MB = _total_ram_mb()
RAM_PROFILE = _ram_profile(TOTAL_RAM_MB)
LOW_RAM = RAM_PROFILE['low_ram']
MID_RAM = RAM_PROFILE['mid_ram']

# GTK 3 paints the window with GL every frame: mixing GL frames with its
# shared-memory ones makes Mesa's explicit sync a protocol error on the layer.
os.environ.setdefault('GDK_GL', 'always')
# One Skia GPU painting thread avoids a second Mesa EGL/Skia context (~25-45 MB PSS);
# one CPU painting thread avoids extra idle worker threads.
os.environ.setdefault('WEBKIT_SKIA_GPU_PAINTING_THREADS', '1')
os.environ.setdefault('WEBKIT_SKIA_CPU_PAINTING_THREADS', '1')
# One garbage collector thread instead of one per core: a scene allocates
# little, and waking every core for each collection costs more than it saves.
# Halves the web process's CPU time on a 24-thread machine.
os.environ.setdefault('JSC_numberOfGCMarkers', '1')
# Keep NVIDIA GPUs out of P2 performance state under GL/WebKit contexts.
os.environ.setdefault('CUDA_DISABLE_PERF_BOOST', '1')
# Ambient scenes run small loops: disabling upper JIT tiers and capping JSC RAM
# trims JIT memory and startup CPU with negligible frame cost.
os.environ.setdefault('JSC_useFTLJIT', '0')
os.environ.setdefault('JSC_useDFGJIT', '0')
os.environ.setdefault('JSC_useConcurrentJIT', '0')
os.environ.setdefault('JSC_useDOMJIT', '0')
os.environ.setdefault('JSC_useRegExpJIT', '0')
os.environ.setdefault('JSC_forceRAMSize', RAM_PROFILE['jsc_ram_size'])
# Local scenes without WebAssembly don't need Wasm; remote URLs keep Wasm
# and Gigacage/IsoHeap defaults. Keep bmalloc/libpas enabled (do not set
# Malloc=1): WebKit2GTK skips installing WebProcess MemoryPressureHandler
# whenever bmalloc is disabled, leaving MemoryPressureSettings inert.
LOCAL_NON_WASM = not (SETTINGS.get('url') or '').strip() and not _has_wasm(ROOT)
VERY_LOW_RAM = 0 < TOTAL_RAM_MB <= 2560
FORCE_NO_JIT = env('OMARCHY_AMBIENT_FORCE_NO_JIT') == '1'
if LOCAL_NON_WASM:
    os.environ.setdefault('JSC_useWasm', '0')
    os.environ.setdefault('MALLOC_ARENA_MAX', '2')
    if RAM_PROFILE['malloc_trim_threshold']:
        os.environ.setdefault('MALLOC_TRIM_THRESHOLD_', RAM_PROFILE['malloc_trim_threshold'])
if SETTINGS.get('jit') == '0':
    if LOCAL_NON_WASM and not VERY_LOW_RAM and not FORCE_NO_JIT:
        os.environ.setdefault('JSC_jitMemoryReservationSize', '4194304')
    else:
        os.environ.setdefault('JSC_useJIT', '0')
elif FORCE_NO_JIT:
    os.environ.setdefault('JSC_useJIT', '0')
elif os.environ.get('JSC_useFTLJIT') == '0' and os.environ.get('JSC_useDFGJIT') == '0':
    # Only the Baseline JIT is left: it runs as fast in a pool this size.
    # JSC_jitMemoryReservationSize in the environment wins.
    os.environ.setdefault('JSC_jitMemoryReservationSize',
                          jit_reservation_size(ROOT, bool((SETTINGS.get('url') or '').strip())))

try:
    import gi
    gi.require_version('Gtk', '3.0')
    gi.require_version('Gdk', '3.0')
    gi.require_version('WebKit2', '4.1')
    from gi.repository import Gdk, Gio, GLib, Gtk, WebKit2
    try:
        from gi.repository import GLibUnix
    except ImportError:
        GLibUnix = GLib
        GLibUnix.signal_add = GLib.unix_signal_add
except (ImportError, ValueError) as error:
    print(f'HTML scenes need WebKitGTK 4.1 and PyGObject ({error}): omarchy-pkg-add webkit2gtk-4.1 python-gobject',
          file=sys.stderr)
    sys.exit(2)

HOME = Path.home()
HERE = Path(__file__).resolve().parent
LIB = HERE / 'lib'
SOURCE = env('OMARCHY_AMBIENT_SOURCE') or 'web'
CACHE = Path(env('XDG_CACHE_HOME') or HOME / '.cache')
LEARNED = CACHE / 'omarchy-ambient' / 'web' / f'{SOURCE}.json'
# The carousel's F: running scenes show their frame rate while it exists.
COUNTER = CACHE / 'omarchy-ttfx-layer' / 'show-fps'
THEME = HOME / '.local/state/omarchy/current/theme/colors.toml'
POWER_SUPPLIES = Path(env('OMARCHY_AMBIENT_POWER_SUPPLIES') or '/sys/class/power_supply')


def _resolve_platform_profile_path():
    override = env('OMARCHY_AMBIENT_PLATFORM_PROFILE')
    if override is not None:
        return Path(override) if override else None
    if env('OMARCHY_AMBIENT_POWER_SUPPLIES'):
        return POWER_SUPPLIES / 'platform_profile'
    return Path('/sys/firmware/acpi/platform_profile')


PLATFORM_PROFILE = _resolve_platform_profile_path()


def _read_platform_profile(path=None):
    target = Path(path) if path is not None else PLATFORM_PROFILE
    if target is None:
        return None
    try:
        value = target.read_text(encoding='ascii', errors='ignore').strip().lower()
    except OSError:
        return None
    return value if value else None
BATTERY_MODE = env('OMARCHY_AMBIENT_ON_BATTERY') or '20fps'
# The source's pause= as the supervisor read it: none keeps running unseen.
PAUSE_MODE = (env('OMARCHY_AMBIENT_PAUSE') or 'stop').strip().lower()
ALWAYS_ANIMATE = Path(env('XDG_RUNTIME_DIR') or f'/run/user/{os.getuid()}') / 'omarchy-ambient' / 'always-animate'
ENERGY_SAVER = (env('OMARCHY_AMBIENT_ENERGY_SAVER') or '').lower() not in ('0', 'off', 'false')
AUTO_AC_FPS = RAM_PROFILE['auto_ac_fps']
BATTERY_FPS = 20
POWER_SAVER_FPS = 15
POWER_SAVER_BATTERY_FPS = 10
REST_AC_FPS = 10
REST_BATTERY_FPS = 6
PIXEL_BUDGET_AC = RAM_PROFILE['pixel_budget_ac']
PIXEL_BUDGET_DOWN_HYSTERESIS_MS = 500
PREVIEW_FPS = 30
LEARNED_DEBOUNCE_SECONDS = 10
LEARNED_FPS_DELTA = 5
GOVERNOR_LEVELS = (15, 20, 24, 30, 40, 60)
GOVERNOR_INTERVAL_SECONDS = 5
GOVERNOR_GPU_BUDGET = 30.0
GOVERNOR_CPU_BUDGET = 35.0
GOVERNOR_MAX_GPU_BASELINE = 8.0
GOVERNOR_LOW_BUDGET_FPS = 24
IDLE_RESIDENCY_DIRS = ('gt/gt0', 'power', 'device/tile0/gt0/gtidle')
IDLE_RESIDENCY_FILES = ('rc6_residency_ms', 'rc6p_residency_ms', 'rc6pp_residency_ms')
DRM_SYSFS = Path(env('OMARCHY_AMBIENT_DRM_SYSFS') or '/sys/class/drm')
PROC_FS = Path(env('OMARCHY_AMBIENT_PROC_FS') or '/proc')
try:
    CLK_TCK = os.sysconf('SC_CLK_TCK') or 100
except (AttributeError, ValueError, OSError):
    CLK_TCK = 100
# Posters the previews leave, for the scenes that bring none.
POSTERS = CACHE / 'omarchy-ambient' / 'web' / 'posters'
POSTER_AFTER = 3
WINDOW_SHOW_FALLBACK_MS = 1500
MAX_ERRORS = 20

for kind, extensions in {'text/javascript': ('.js', '.mjs'), 'application/wasm': ('.wasm',),
                         'image/svg+xml': ('.svg',),
                         'model/gltf-binary': ('.glb',), 'model/gltf+json': ('.gltf',),
                         'image/ktx2': ('.ktx2',), 'text/plain': ('.glsl', '.vert', '.frag', '.wgsl')}.items():
    for extension in extensions:
        mimetypes.add_type(kind, extension)


def parse_fps(value):
    """0 is auto: the display's own rate."""
    value = (value or '').strip()
    return int(value) if value.isdigit() and 1 <= int(value) <= 240 else 0


def parse_rest_fps(value, default=REST_AC_FPS):
    if value is None:
        return default
    value = value.strip()
    if value == '0':
        return 0
    return int(value) if value.isdigit() and 1 <= int(value) <= 240 else default


def _make_memory_pressure(limit_mb, profile=None):
    if profile is None:
        profile = RAM_PROFILE
    pressure = WebKit2.MemoryPressureSettings.new()
    pressure.set_memory_limit(limit_mb)
    # WebKit requires strict > conservative on each call (defaults: 0.33 / 0.50),
    # so strict must be updated before conservative.
    pressure.set_strict_threshold(profile['strict_threshold'])
    pressure.set_conservative_threshold(profile['conservative_threshold'])
    pressure.set_kill_threshold(0.0)
    pressure.set_poll_interval(profile['poll_interval'])
    return pressure


def parse_refresh(value):
    try:
        refresh = float(value or 0)
    except ValueError:
        return 0
    return refresh if 1 <= refresh <= 1000 else 0


def parse_resolution(value):
    """auto, auto+N or auto-N adapt below level N; a bare number fixes it."""
    value = (value or 'auto').strip()
    auto = value.startswith('auto')
    try:
        steps = int(value[4:] if auto else value) if value not in ('auto', '') else 0
    except ValueError:
        auto, steps = True, 0
    return {'auto': auto, 'steps': max(-8, min(8, steps))}


def theme_colors():
    try:
        with THEME.open('rb') as f:
            return {k: v for k, v in tomllib.load(f).items() if isinstance(v, str)}
    except (OSError, tomllib.TOMLDecodeError):
        return {}


def has_charger():
    try:
        return any((s / 'type').read_text().strip() == 'Mains' for s in POWER_SUPPLIES.iterdir())
    except OSError:
        return False


def on_battery():
    """As the supervisor decides it: a charger, and none of them online."""
    mains = False
    try:
        for supply in POWER_SUPPLIES.iterdir():
            try:
                if (supply / 'type').read_text().strip() != 'Mains':
                    continue
                mains = True
                if (supply / 'online').read_text().strip() == '1':
                    return False
            except OSError:
                continue
    except OSError:
        return False
    return mains


def read_learned(resolution):
    """What the meter settled on, while the resolution it settled under stands."""
    try:
        learned = json.loads(LEARNED.read_text())
    except (OSError, ValueError):
        return {}
    return learned if learned.get('resolution') == resolution else {}


def preview_skew(argv):
    """The slice's slant in pixels after --preview, or None when this is no preview."""
    if '--preview' not in argv:
        return None
    try:
        return max(-200, min(200, int(argv[argv.index('--preview') + 1])))
    except (IndexError, ValueError):
        return 0


def slice_clip(skew):
    """The slice's shape as a clip-path, inset so the carousel's border shows around it."""
    k, inset = abs(skew), 2
    top_left, top_right = (f'{k + inset}px', f'calc(100% - {inset}px)') if skew >= 0 else (f'{inset}px', f'calc(100% - {k + inset}px)')
    bottom_right, bottom_left = (f'calc(100% - {k + inset}px)', f'{inset}px') if skew >= 0 else (f'calc(100% - {inset}px)', f'{k + inset}px')
    return (f'polygon({top_left} {inset}px, {top_right} {inset}px, '
            f'{bottom_right} calc(100% - {inset}px), {bottom_left} calc(100% - {inset}px))')


def own_posters():
    """Where a scene keeps its poster: poster.jpg in its directory, or <id>.jpg
    beside a loose <id>.html or <id>.svg."""
    is_loose = ROOT.name != SOURCE and ((ROOT / f'{SOURCE}.html').is_file() or (ROOT / f'{SOURCE}.svg').is_file())
    stem = SOURCE if is_loose else 'poster'
    return [ROOT / f'{stem}{ext}' for ext in ('.jpg', '.png', '.webp')]


def poster_wanted(page):
    """A scene without a poster of its own gets one from its preview, again when its page changes."""
    if page is None or any(p.is_file() for p in own_posters()):
        return False
    try:
        return (POSTERS / f'{SOURCE}.png').stat().st_mtime < page.stat().st_mtime
    except OSError:
        return True


def replace_file(target, write):
    # Through a new file and a rename, so a link the user put there is
    # replaced, never written through.
    target.parent.mkdir(parents=True, exist_ok=True)
    temp = target.with_name(f'.{target.name}.{os.getpid()}')
    write(temp)
    os.replace(temp, target)


def write_learned(values):
    replace_file(LEARNED, lambda temp: temp.write_text(json.dumps(values)))


def _read_uint(path):
    try:
        text = path.read_text(encoding='ascii', errors='ignore').strip()
        return int(text) if text.isdigit() else None
    except OSError:
        return None


def _parse_agx_busy_ns(text):
    for line in text.splitlines():
        line = line.strip()
        if line.startswith('busy_ns'):
            tail = line[len('busy_ns'):]
            if not tail or tail[0] not in ':= \t':
                continue
            rest = tail.lstrip(':= \t')
            token = rest.split(None, 1)[0] if rest else ''
            if token.isdigit():
                return int(token)
    return None


def _read_agx_busy_ns(path):
    try:
        return _parse_agx_busy_ns(path.read_text(encoding='ascii', errors='ignore'))
    except OSError:
        return None


class GpuMeter:
    """Zero-fork sysfs GPU busy percentage meter (Intel RC6, AMD busy%, Apple AGX busy_ns)."""

    def __init__(self, drm_root=None):
        self.drm_root = Path(drm_root) if drm_root is not None else DRM_SYSFS
        self.kind = None
        self.paths = ()
        self.ever_advanced = False
        self.baseline = 0.0
        self._prev_val = None
        self._prev_t = None
        self._discover()

    def _discover(self):
        try:
            cards = sorted(p for p in self.drm_root.iterdir()
                           if p.name.startswith('card') and p.name[4:].isdigit())
        except OSError:
            return
        for card in cards:
            for rel in IDLE_RESIDENCY_DIRS:
                d = card / rel
                rc6_files = tuple(d / name for name in IDLE_RESIDENCY_FILES
                                  if _read_uint(d / name) is not None)
                if rc6_files:
                    self.kind = 'rc6'
                    self.paths = rc6_files
                    return
                if _read_uint(d / 'idle_residency_ms') is not None:
                    self.kind = 'rc6'
                    self.paths = (d / 'idle_residency_ms',)
                    return
            busy_pct = card / 'device/gpu_busy_percent'
            if _read_uint(busy_pct) is not None:
                self.kind = 'busy_percent'
                self.paths = (busy_pct,)
                return
            agx = card / 'device/agx_stats'
            if _read_agx_busy_ns(agx) is not None:
                self.kind = 'agx_busy_ns'
                self.paths = (agx,)
                return

    def _read_rc6_sum(self):
        total = 0
        for path in self.paths:
            value = _read_uint(path)
            if value is None:
                return None
            total += value
        return total

    def set_baseline(self, raw_pct):
        if raw_pct is not None:
            self.baseline = max(0.0, min(GOVERNOR_MAX_GPU_BASELINE, float(raw_pct)))
        return self.baseline

    def prime(self, now=None):
        t = time.monotonic() if now is None else float(now)
        if self.kind == 'rc6':
            self._prev_val = self._read_rc6_sum()
        elif self.kind == 'agx_busy_ns':
            self._prev_val = _read_agx_busy_ns(self.paths[0])
        else:
            self._prev_val = None
        self._prev_t = t

    def raw_sample(self, now=None):
        if self.kind is None:
            return None
        t = time.monotonic() if now is None else float(now)
        if self.kind == 'busy_percent':
            value = _read_uint(self.paths[0])
            self._prev_t = t
            return None if value is None else max(0.0, min(100.0, float(value)))
        if self.kind == 'rc6':
            value = self._read_rc6_sum()
            if value is None:
                return None
            if self._prev_val is None or self._prev_t is None:
                self._prev_val, self._prev_t = value, t
                return None
            dt_ms = (t - self._prev_t) * 1000.0
            delta = value - self._prev_val
            self._prev_val, self._prev_t = value, t
            if dt_ms <= 0.0 or delta < 0:
                return None
            if delta > 0:
                self.ever_advanced = True
            if not self.ever_advanced:
                return None
            return max(0.0, min(100.0, (1.0 - delta / dt_ms) * 100.0))
        if self.kind == 'agx_busy_ns':
            value = _read_agx_busy_ns(self.paths[0])
            if value is None:
                return None
            if self._prev_val is None or self._prev_t is None:
                self._prev_val, self._prev_t = value, t
                return None
            dt_ns = (t - self._prev_t) * 1e9
            delta = value - self._prev_val
            self._prev_val, self._prev_t = value, t
            if dt_ns <= 0.0 or delta < 0:
                return None
            return max(0.0, min(100.0, (delta / dt_ns) * 100.0))
        return None

    def calibrate_from_rest(self, now=None):
        t = time.monotonic() if now is None else float(now)
        if self._prev_t is not None and (t - self._prev_t) >= 0.25:
            raw = self.raw_sample(t)
            if raw is not None:
                self.set_baseline(raw)
        else:
            self.prime(t)
        return self.baseline

    def sample(self, now=None):
        raw = self.raw_sample(now)
        if raw is None:
            return None
        return max(0.0, min(100.0, max(raw * 0.2, raw - self.baseline)))


def _read_pid_stat(proc_root, pid):
    try:
        text = (proc_root / str(pid) / 'stat').read_text(encoding='ascii', errors='ignore')
    except OSError:
        return None
    lparen = text.find('(')
    rparen = text.rfind(')')
    if lparen < 0 or rparen <= lparen:
        return None
    comm = text[lparen + 1:rparen]
    fields = text[rparen + 2:].split()
    if len(fields) < 13:
        return None
    try:
        return comm, int(fields[1]), int(fields[11]) + int(fields[12])
    except ValueError:
        return None


class ProcCpuMeter:
    """Zero-fork /proc/<pid>/stat CPU % meter (1-core scale) for host.py + WebKitWebProcess."""

    def __init__(self, root_pid=None, proc_root=None, clk_tck=None):
        self.root_pid = os.getpid() if root_pid is None else int(root_pid)
        self.proc_root = Path(proc_root) if proc_root is not None else PROC_FS
        self.clk_tck = float(clk_tck or CLK_TCK)
        self._web_pids = set()
        self._prev_ticks = {}
        self._prev_t = None

    def _read_children_file(self, pid):
        path = self.proc_root / str(pid) / 'task' / str(pid) / 'children'
        try:
            text = path.read_text(encoding='ascii', errors='ignore')
        except OSError:
            return None
        return [int(tok) for tok in text.split() if tok.isdigit()]

    def _collect_ticks(self):
        root_stat = _read_pid_stat(self.proc_root, self.root_pid)
        if root_stat is None:
            return {}
        ticks = {self.root_pid: root_stat[2]}
        kept_web = set()
        for pid in list(self._web_pids):
            st = _read_pid_stat(self.proc_root, pid)
            if st is not None and st[0].startswith('WebKitWeb'):
                ticks[pid] = st[2]
                kept_web.add(pid)
        if kept_web:
            self._web_pids = kept_web
            return ticks

        direct = self._read_children_file(self.root_pid)
        if direct is not None:
            for cpid in direct:
                st = _read_pid_stat(self.proc_root, cpid)
                if st is None:
                    continue
                if st[0].startswith('WebKitWeb'):
                    ticks[cpid] = st[2]
                    kept_web.add(cpid)
                else:
                    for gpid in self._read_children_file(cpid) or ():
                        gst = _read_pid_stat(self.proc_root, gpid)
                        if gst is not None and gst[0].startswith('WebKitWeb'):
                            ticks[gpid] = gst[2]
                            kept_web.add(gpid)
        else:
            entries = {}
            try:
                for entry in self.proc_root.iterdir():
                    if entry.name.isdigit():
                        pid = int(entry.name)
                        if pid != self.root_pid:
                            st = _read_pid_stat(self.proc_root, pid)
                            if st is not None:
                                entries[pid] = st
            except OSError:
                pass
            children = {pid for pid, st in entries.items() if st[1] == self.root_pid}
            for pid, st in entries.items():
                if (pid in children or st[1] in children) and st[0].startswith('WebKitWeb'):
                    ticks[pid] = st[2]
                    kept_web.add(pid)
        self._web_pids = kept_web
        return ticks

    def prime(self, now=None):
        t = time.monotonic() if now is None else float(now)
        self._prev_ticks = self._collect_ticks()
        self._prev_t = t

    def sample(self, now=None):
        t = time.monotonic() if now is None else float(now)
        curr = self._collect_ticks()
        if self._prev_t is None or not self._prev_ticks:
            self._prev_ticks, self._prev_t = curr, t
            return None
        dt = t - self._prev_t
        prev = self._prev_ticks
        self._prev_ticks, self._prev_t = curr, t
        if dt <= 0.0 or not curr:
            return None
        delta_ticks = 0
        matched = False
        for pid, val in curr.items():
            if pid in prev:
                d = val - prev[pid]
                if d < 0:
                    return None
                delta_ticks += d
                matched = True
        if not matched:
            return None
        return max(0.0, ((delta_ticks / self.clk_tck) / dt) * 100.0)


class Scene:
    def __init__(self, skew=None):
        self.status = 0
        self.errors = 0
        self.preview = skew is not None
        self.placement = env('OMARCHY_AMBIENT_PLACEMENT') or 'background'
        self.output = env('OMARCHY_AMBIENT_OUTPUT') or ''
        self.energy_saver = ENERGY_SAVER
        self.fps = parse_fps(SETTINGS.get('fps'))
        self.rest_fps = 0 if not self.energy_saver else parse_rest_fps(SETTINGS.get('rest_fps'))
        if self.preview:
            self.fps = min(self.fps, PREVIEW_FPS) if self.fps else PREVIEW_FPS
        self.resolution_setting = (SETTINGS.get('resolution') or 'auto').strip()
        self.learned = read_learned(self.resolution_setting)
        self.learned['resolution'] = self.resolution_setting
        self._learned_dirty = False
        self._learned_timer = 0
        self._learned_written = dict(self.learned)
        self._learned_written_at = 0.0
        self.watch_battery = BATTERY_MODE == '20fps' and has_charger()
        self.battery = self.watch_battery and on_battery()
        self.power_saver = False
        self.power_profiles = None
        self.cursor_over_window = False
        self.occluded = False
        self.visible_pct = 100.0
        self._budget_down_timer = 0
        self._hypr_sock = None
        self._hypr_watch = 0
        self._hypr_buf = b''
        self._hypr_debounce = 0
        self._hypr_query_inflight = False
        self._hypr_query_pending = False
        self._governor_timer = 0
        self._governor_clean_ticks = 0
        self._governor_gpu_over_ticks = 0
        self._rest_since = None
        self._window_shown = False
        self._show_timer = 0
        self._occluded_hide_timer = 0
        self._view_hidden = False
        self._cold_reclaim_timer = 0
        self._cold_reclaim_asked = False
        self._occluded_reclaim_timer = 0
        self._occluded_reclaim_due = 0.0
        self._reclaimer = None
        if reclaim_wanted(self.preview, self.placement, sys.argv):
            reclaimer = CgroupReclaimer()
            if reclaimer.enabled:
                self._reclaimer = reclaimer
        self._sysfs_platform_profile = False
        self._gpu_meter = GpuMeter() if not self.fps and not self.preview else None
        self._cpu_meter = ProcCpuMeter() if not self.fps and not self.preview else None
        self._auto_fps = self._initial_auto_fps()
        self._init_power_profiles()
        self._active_pixel_budget = self._target_pixel_budget()
        self.theme = theme_colors()

        try:
            WebKit2.WebsiteDataManager.set_memory_pressure_settings(
                _make_memory_pressure(RAM_PROFILE['network_limit_mb']))
        except (AttributeError, TypeError):
            pass
        try:
            data_manager = WebKit2.WebsiteDataManager.new_ephemeral()
            web_pressure = _make_memory_pressure(RAM_PROFILE['web_limit_mb'])
            context = WebKit2.WebContext(
                website_data_manager=data_manager,
                memory_pressure_settings=web_pressure,
                process_swap_on_cross_site_navigation_enabled=False,
            )
        except (AttributeError, TypeError):
            context = WebKit2.WebContext.new_ephemeral()
        context.set_cache_model(WebKit2.CacheModel.DOCUMENT_VIEWER)
        context.register_uri_scheme('ambient', self.serve)
        security = context.get_security_manager()
        security.register_uri_scheme_as_secure('ambient')
        security.register_uri_scheme_as_cors_enabled('ambient')

        content = WebKit2.UserContentManager()
        content.add_script(WebKit2.UserScript(
            f'const config = {json.dumps(self.config())};\n' + (HERE / 'runtime.js').read_text(),
            WebKit2.UserContentInjectedFrames.TOP_FRAME, WebKit2.UserScriptInjectionTime.START, None, None))
        style = 'html, body { overflow: hidden; cursor: default; -webkit-user-select: none; user-select: none; }'
        if self.preview:
            style += f' html {{ clip-path: {slice_clip(skew)} !important; }}'
        content.add_style_sheet(WebKit2.UserStyleSheet(
            style,
            WebKit2.UserContentInjectedFrames.TOP_FRAME, WebKit2.UserStyleLevel.USER, None, None))
        if self.preview:
            # The root's background paints the whole surface, past its
            # clip-path: give the root a see-through one, so the body paints
            # its own inside the clip, and lay the root's color as a shadow
            # that the clip cuts.
            content.add_script(WebKit2.UserScript(
                '{ const root = document.documentElement, color = getComputedStyle(root).backgroundColor;'
                "root.style.setProperty('background', 'linear-gradient(transparent, transparent)', 'important');"
                "root.style.setProperty('box-shadow', `inset 0 0 0 100vmax ${color}`, 'important'); }",
                WebKit2.UserContentInjectedFrames.TOP_FRAME, WebKit2.UserScriptInjectionTime.END, None, None))
        content.register_script_message_handler('ambient')
        content.connect('script-message-received::ambient', self.message)

        debug = SETTINGS.get('debug') == '1'
        settings = WebKit2.Settings(
            enable_webgl=True,
            hardware_acceleration_policy=WebKit2.HardwareAccelerationPolicy.ALWAYS,
            enable_developer_extras=debug,
            enable_write_console_messages_to_stdout=debug,
            enable_page_cache=False,
            enable_html5_database=False,
            enable_html5_local_storage=False,
            enable_webaudio=False,
            enable_site_specific_quirks=False,
            enable_media_stream=False,
            enable_webrtc=False,
            enable_dns_prefetching=False,
            enable_back_forward_navigation_gestures=False,
            enable_smooth_scrolling=False,
            javascript_can_open_windows_automatically=False,
            media_playback_requires_user_gesture=False,
            allow_file_access_from_file_urls=False,
            allow_universal_access_from_file_urls=False,
        )

        self.view = WebKit2.WebView(web_context=context, user_content_manager=content, settings=settings)
        self.view.set_is_muted(True)
        background = Gdk.RGBA()
        bg_hex = self.theme.get('background', '#000000')
        if self.preview:
            # See-through until the page paints, and outside the slice's shape.
            background.parse('rgba(0,0,0,0)')
        elif not background.parse(bg_hex):
            bg_hex = '#000000'
            background.parse(bg_hex)
        self.view.set_background_color(background)
        self.view.connect('decide-policy', self.decide)
        self.view.connect('context-menu', lambda *_: True)
        self.view.connect('permission-request', lambda _view, request: request.deny() or True)
        self.view.connect('create', lambda *_: None)
        if hasattr(WebKit2, 'LoadEvent'):
            self.view.connect('load-changed', self._on_load_changed)
        self.view.connect('load-failed', self.load_failed)
        self.view.connect('web-process-terminated', self.terminated)

        self.window = Gtk.Window(title=f'omarchy-ambient {SOURCE}')
        self.window.set_decorated(False)
        # Skip GTK 3's redundant full-screen Cairo-GL window background draw behind
        # the WebView; in normal mode the opaque RGB visual + view background color cover it.
        # Keep the theme background CSS attached so window stays themed when view.hide() runs while occluded.
        self.window.set_app_paintable(True)
        if not self.preview and hasattr(Gtk, 'CssProvider') and hasattr(self.window, 'get_style_context'):
            try:
                css = Gtk.CssProvider()
                css.load_from_data(f'window {{ background-color: {bg_hex}; }}'.encode('utf-8'))
                self.window.get_style_context().add_provider(
                    css, getattr(Gtk, 'STYLE_PROVIDER_PRIORITY_APPLICATION', 600))
            except Exception:
                pass
        if self.preview:
            visual = self.window.get_screen().get_rgba_visual()
            if visual:
                self.window.set_visual(visual)
            self.view.connect('button-release-event', self.clicked)
            GLib.io_add_watch(GLib.IOChannel.unix_new(0), GLib.PRIORITY_DEFAULT,
                              GLib.IOCondition.IN | GLib.IOCondition.HUP | GLib.IOCondition.ERR, self.stdin)
            if poster_wanted(self.resolve(self.page_name())) and not SETTINGS.get('url'):
                GLib.timeout_add_seconds(POSTER_AFTER, self.leave_poster)
        try:
            scale = float(env('OMARCHY_AMBIENT_SCALE') or 1) or 1
            self.window.set_default_size(int(int(env('OMARCHY_AMBIENT_WIDTH')) / scale),
                                         int(int(env('OMARCHY_AMBIENT_HEIGHT')) / scale))
        except (TypeError, ValueError):
            self.window.set_default_size(1280, 720)
        self.window.add(self.view)
        self.window.connect('destroy', lambda *_: self.quit(0))

        self.watch()
        self.start_uri = self.page_uri()
        self._show_timer = GLib.timeout_add(WINDOW_SHOW_FALLBACK_MS, self._on_show_timeout)
        self.view.load_uri(self.start_uri)

    def _reveal_window(self):
        if getattr(self, '_show_timer', 0):
            GLib.source_remove(self._show_timer)
            self._show_timer = 0
        if not getattr(self, '_window_shown', False):
            self._window_shown = True
            if getattr(self, 'window', None) is not None:
                if getattr(self, '_view_hidden', False) and hasattr(self.window, 'show'):
                    self.window.show()
                else:
                    self.window.show_all()

    def _on_load_changed(self, _view, event):
        load_event = getattr(WebKit2, 'LoadEvent', None)
        if load_event is not None and event == getattr(load_event, 'FINISHED', None):
            _trim_process_memory()

    def _on_show_timeout(self):
        self._show_timer = 0
        self._reveal_window()
        return False

    def config(self):
        rest_fps = getattr(self, 'rest_fps', REST_AC_FPS)
        idle_rest = not self.preview and self.placement == 'background' and rest_fps > 0
        return {
            'source': SOURCE,
            'placement': self.placement,
            'output': self.output,
            'settings': SETTINGS,
            'theme': self.theme,
            'fps': self.effective_fps(),
            'resting': self.is_resting(),
            'paused': self.is_occluded(),
            'restFps': rest_fps if idle_rest else 0,
            'restBatteryFps': min(rest_fps, REST_BATTERY_FPS) if idle_rest else 0,
            'onBattery': self.battery if getattr(self, 'energy_saver', True) else False,
            'powerSaver': self.power_saver if getattr(self, 'energy_saver', True) else False,
            'pixelBudget': self.pixel_budget(),
            'batteryMode': BATTERY_MODE,
            'resolution': parse_resolution(self.resolution_setting),
            'learnedLevel': int(self.learned.get('level', 0)) if str(self.learned.get('level', 0)).lstrip('-').isdigit() else 0,
            'counter': False if self.preview else COUNTER.exists(),
            'refresh': parse_refresh(env('OMARCHY_AMBIENT_REFRESH')),
        }

    def is_resting(self):
        return self.cursor_over_window if getattr(self, 'energy_saver', True) else False

    def is_occluded(self):
        return self.occluded

    def _target_pixel_budget(self):
        if not getattr(self, 'energy_saver', True):
            return min(PIXEL_BUDGET_HIGH, PIXEL_BUDGET_AC)
        if self.visible_pct > 50.0:
            budget = PIXEL_BUDGET_HIGH
        elif self.visible_pct > 20.0:
            budget = PIXEL_BUDGET_MID
        else:
            budget = PIXEL_BUDGET_LOW
        budget = min(budget, PIXEL_BUDGET_AC)
        if self.battery or self.power_saver:
            budget = min(budget, PIXEL_BUDGET_MID)
        if not self.fps and not self.preview and getattr(self, '_auto_fps', AUTO_AC_FPS) <= GOVERNOR_LOW_BUDGET_FPS:
            budget = min(budget, PIXEL_BUDGET_LOW)
        return budget

    def pixel_budget(self):
        return self._active_pixel_budget

    def _sync_pixel_budget(self, immediate_down=False):
        target = self._target_pixel_budget()
        if target > self._active_pixel_budget or (immediate_down and target < self._active_pixel_budget):
            if self._budget_down_timer:
                GLib.source_remove(self._budget_down_timer)
                self._budget_down_timer = 0
            self._active_pixel_budget = target
            return True
        if target == self._active_pixel_budget:
            if self._budget_down_timer:
                GLib.source_remove(self._budget_down_timer)
                self._budget_down_timer = 0
            return False
        if not self._budget_down_timer:
            self._budget_down_timer = GLib.timeout_add(
                PIXEL_BUDGET_DOWN_HYSTERESIS_MS, self._apply_budget_down)
        return False

    def _apply_budget_down(self):
        self._budget_down_timer = 0
        target = self._target_pixel_budget()
        if target < self._active_pixel_budget:
            self._active_pixel_budget = target
            self.tell(pixelBudget=target)
        return False

    def effective_fps(self):
        cap = self.fps
        if not cap and not self.preview:
            cap = getattr(self, '_auto_fps', AUTO_AC_FPS)

        def limit(rate):
            nonlocal cap
            cap = min(cap, rate) if cap else rate

        if getattr(self, 'energy_saver', True):
            if self.battery:
                limit(BATTERY_FPS)
            if self.power_saver:
                limit(POWER_SAVER_BATTERY_FPS if self.battery else POWER_SAVER_FPS)
            rest_fps = getattr(self, 'rest_fps', REST_AC_FPS)
            if self.cursor_over_window and rest_fps > 0:
                limit(min(rest_fps, REST_BATTERY_FPS) if self.battery else rest_fps)
        return cap

    def _allowed_governor_levels(self):
        top = AUTO_AC_FPS
        refresh = parse_refresh(env('OMARCHY_AMBIENT_REFRESH'))
        if refresh > 0:
            by_refresh = [l for l in GOVERNOR_LEVELS if l <= refresh * 1.02]
            top = min(top, by_refresh[-1] if by_refresh else GOVERNOR_LEVELS[0])
        levels = [l for l in GOVERNOR_LEVELS if l <= top]
        return tuple(levels) if levels else (min(GOVERNOR_LEVELS[0], top),)

    def _initial_auto_fps(self):
        levels = self._allowed_governor_levels()
        learned_fps = self.learned.get('fps')
        if isinstance(learned_fps, (int, float)) and learned_fps > 0:
            below = [l for l in levels if l <= int(learned_fps)]
            return below[-1] if below else levels[0]
        return levels[-1]

    def _governor_wanted(self):
        return not self.fps and not self.preview and not self.is_occluded() and not self.is_resting()

    def _sync_governor(self, now=None):
        t = time.monotonic() if now is None else float(now)
        if not self._governor_wanted():
            if self._governor_timer:
                GLib.source_remove(self._governor_timer)
                self._governor_timer = 0
            if not self.fps and not self.preview and self.is_resting() and not self.is_occluded():
                if self._rest_since is None and self._gpu_meter is not None:
                    self._rest_since = t
                    self._gpu_meter.prime(t)
            else:
                self._rest_since = None
            return
        if self._rest_since is not None:
            if self._gpu_meter is not None:
                self._gpu_meter.calibrate_from_rest(t)
            self._rest_since = None
        if not self._governor_timer:
            if self._gpu_meter is not None:
                self._gpu_meter.prime(t)
            if self._cpu_meter is not None:
                self._cpu_meter.prime(t)
            self._governor_timer = GLib.timeout_add_seconds(GOVERNOR_INTERVAL_SECONDS, self._on_governor_tick)

    def _on_governor_tick(self, now=None):
        if not self._governor_wanted():
            self._governor_timer = 0
            self._governor_clean_ticks = 0
            self._governor_gpu_over_ticks = 0
            return False
        t = time.monotonic() if now is None else float(now)
        gpu_busy = self._gpu_meter.sample(t) if self._gpu_meter is not None else None
        cpu_busy = self._cpu_meter.sample(t) if self._cpu_meter is not None else None
        # Do not mutate the AC auto ceiling while battery or power-saver caps FPS.
        if getattr(self, 'energy_saver', True) and (self.battery or self.power_saver):
            self._governor_clean_ticks = 0
            self._governor_gpu_over_ticks = 0
            return True
        over_gpu = gpu_busy is not None and gpu_busy > GOVERNOR_GPU_BUDGET
        over_cpu = cpu_busy is not None and cpu_busy > GOVERNOR_CPU_BUDGET
        levels = self._allowed_governor_levels()
        if over_gpu or over_cpu:
            self._governor_clean_ticks = 0
            self._governor_gpu_over_ticks = self._governor_gpu_over_ticks + 1 if over_gpu else 0
            lower = [l for l in levels if l < self._auto_fps]
            next_fps = lower[-1] if lower else levels[0]
            if next_fps < self._auto_fps:
                prev_eff = self.effective_fps()
                prev_budget = self.pixel_budget()
                self._auto_fps = next_fps
                self._sync_pixel_budget(immediate_down=True)
                # Persist when our own process CPU is active or GPU stays over budget across >=2 ticks.
                should_persist = over_cpu or (
                    over_gpu and ((cpu_busy is not None and cpu_busy >= 8.0) or self._governor_gpu_over_ticks >= 2)
                )
                if not self.preview and should_persist:
                    if self.learned.get('fps') != next_fps:
                        self.learned['fps'] = next_fps
                        self._learned_dirty = True
                        self.flush_learned()
                updates = {}
                if self.effective_fps() != prev_eff:
                    updates['fps'] = self.effective_fps()
                if self.pixel_budget() != prev_budget:
                    updates['pixelBudget'] = self.pixel_budget()
                if updates:
                    self.tell(**updates)
        else:
            self._governor_gpu_over_ticks = 0
            under_gpu = gpu_busy is None or gpu_busy <= GOVERNOR_GPU_BUDGET * 0.55
            under_cpu = cpu_busy is None or cpu_busy <= GOVERNOR_CPU_BUDGET * 0.55
            if (gpu_busy is not None or cpu_busy is not None) and under_gpu and under_cpu and self._auto_fps < levels[-1]:
                self._governor_clean_ticks += 1
                if self._governor_clean_ticks >= 3:
                    self._governor_clean_ticks = 0
                    higher = [l for l in levels if l > self._auto_fps]
                    if higher:
                        prev_eff = self.effective_fps()
                        prev_budget = self.pixel_budget()
                        self._auto_fps = higher[0]
                        self._sync_pixel_budget(immediate_down=False)
                        if not self.preview and isinstance(self.learned.get('fps'), (int, float)) and self.learned['fps'] < self._auto_fps:
                            self.learned['fps'] = self._auto_fps
                            self._learned_dirty = True
                            self.flush_learned()
                        updates = {}
                        if self.effective_fps() != prev_eff:
                            updates['fps'] = self.effective_fps()
                        if self.pixel_budget() != prev_budget:
                            updates['pixelBudget'] = self.pixel_budget()
                        if updates:
                            self.tell(**updates)
            else:
                self._governor_clean_ticks = 0
        return True

    def page_uri(self):
        url = SETTINGS.get('url', '').strip()
        if url:
            if not url.startswith(('https://', 'http://')):
                self.fail(f'url={url} is not an http or https address')
            return url
        page = self.page_name()
        if self.resolve(page) is None:
            self.fail(f'{ROOT / page} is not a page in {ROOT}')
        quoted = urllib.parse.quote(page)
        if page.lower().endswith('.svg'):
            return 'ambient://scene/_ambient/svg-stage.html#' + quoted
        return 'ambient://scene/' + quoted

    def page_name(self):
        page = SETTINGS.get('page', '').strip()
        if page:
            return page
        if (ROOT / 'index.html').is_file():
            return 'index.html'
        if (ROOT / 'scene.svg').is_file():
            return 'scene.svg'
        return 'index.html'

    # -------------------------------------------------------------- serving
    def resolve(self, relative):
        """A file under the scene's directory, or the shared library; nothing outside them."""
        if relative == '_ambient/svg-stage.html':
            stage = (HERE / 'svg-stage.html').resolve()
            return stage if stage.is_file() else None
        if relative.startswith('_ambient/'):
            root, relative = LIB.resolve(), relative[len('_ambient/'):]
        else:
            root = ROOT
        target = (root / relative).resolve()
        if target != root and root not in target.parents:
            return None
        return target if target.is_file() else None

    def serve(self, request):
        relative = urllib.parse.unquote(request.get_path() or '/').lstrip('/') or 'index.html'
        # A remote page gets nothing from the scene's directory.
        target = self.resolve(relative) if not SETTINGS.get('url') else None
        if target is None:
            request.finish_error(GLib.Error.new_literal(Gio.io_error_quark(), f'{relative}: not found',
                                                        int(Gio.IOErrorEnum.NOT_FOUND)))
            return
        kind = mimetypes.guess_type(target.name)[0] or 'application/octet-stream'
        try:
            stream = Gio.File.new_for_path(str(target)).read(None)
            request.finish(stream, target.stat().st_size, kind)
        except (GLib.Error, OSError) as error:
            request.finish_error(GLib.Error.new_literal(Gio.io_error_quark(), str(error), int(Gio.IOErrorEnum.FAILED)))

    def decide(self, _view, decision, kind):
        # The page itself, its reloads and its frames load; a click on the
        # desktop never takes the background anywhere else.
        if kind == WebKit2.PolicyDecisionType.NAVIGATION_ACTION:
            action = decision.get_navigation_action()
            if action.get_navigation_type() in (WebKit2.NavigationType.LINK_CLICKED,
                                                WebKit2.NavigationType.FORM_SUBMITTED,
                                                WebKit2.NavigationType.FORM_RESUBMITTED):
                decision.ignore()
                return True
        elif kind == WebKit2.PolicyDecisionType.NEW_WINDOW_ACTION:
            decision.ignore()
            return True
        return False

    # -------------------------------------------------------------- talking
    def tell(self, **message):
        self.view.evaluate_javascript(f'window.__ambientHost && __ambientHost({json.dumps(message)})',
                                      -1, None, None, None, None, None)

    def message(self, _content, result):
        try:
            message = json.loads(result.get_js_value().to_string())
        except (ValueError, GLib.Error):
            return
        if message.get('ready'):
            self._reveal_window()
            if self._governor_timer:
                now = time.monotonic()
                if self._gpu_meter is not None:
                    self._gpu_meter.prime(now)
                if self._cpu_meter is not None:
                    self._cpu_meter.prime(now)
            self.tell(
                fps=self.effective_fps(),
                resting=self.is_resting(),
                paused=self.is_occluded(),
                onBattery=self.battery,
                powerSaver=self.power_saver,
                pixelBudget=self.pixel_budget(),
                counter=COUNTER.exists(),
            )
            _trim_process_memory()
            self._schedule_cold_reclaim()
        if 'learned' in message and isinstance(message['learned'], dict):
            prev_level = self.learned.get('level')
            changed = False
            for key in ('level', 'fps'):
                if isinstance(message['learned'].get(key), (int, float)):
                    value = int(message['learned'][key])
                    if self.learned.get(key) != value:
                        self.learned[key] = value
                        changed = True
            if changed and not self.preview and self.learned != self._learned_written:
                self._learned_dirty = True
                level_changed = self.learned.get('level') != prev_level
                written_fps = self._learned_written.get('fps')
                current_fps = self.learned.get('fps')
                fps_jump = (isinstance(current_fps, int) and isinstance(written_fps, int)
                            and abs(current_fps - written_fps) >= LEARNED_FPS_DELTA)
                if level_changed or fps_jump:
                    self.flush_learned()
                elif not self._learned_timer:
                    self._learned_timer = GLib.timeout_add_seconds(
                        LEARNED_DEBOUNCE_SECONDS, self._on_learned_timer)
        if 'error' in message and self.errors < MAX_ERRORS:
            self.errors += 1
            print(f'{SOURCE}: {message["error"]}', file=sys.stderr)
            if self.errors == MAX_ERRORS:
                print(f'{SOURCE}: further errors are not shown', file=sys.stderr)

    def _on_learned_timer(self):
        self._learned_timer = 0
        self.flush_learned()
        return False

    def flush_learned(self):
        if self._learned_timer:
            GLib.source_remove(self._learned_timer)
            self._learned_timer = 0
        if not self._learned_dirty or self.preview or self.learned == self._learned_written:
            self._learned_dirty = False
            return
        try:
            write_learned(self.learned)
            self._learned_written = dict(self.learned)
            self._learned_written_at = time.monotonic()
            self._learned_dirty = False
        except OSError as error:
            print(f'could not keep what {SOURCE} learned: {error}', file=sys.stderr)

    # -------------------------------------------------------------- watching
    def _init_power_profiles(self):
        self._sysfs_platform_profile = False
        profile = _read_platform_profile()
        if profile is not None:
            self._sysfs_platform_profile = True
            self.power_profiles = None
            self.power_saver = profile in ('low-power', 'power-saver')
            return
        try:
            bus = Gio.bus_get_sync(Gio.BusType.SYSTEM, None)
            proxy = Gio.DBusProxy.new_sync(
                bus, Gio.DBusProxyFlags.DO_NOT_AUTO_START, None,
                'org.freedesktop.UPower.PowerProfiles',
                '/org/freedesktop/UPower/PowerProfiles',
                'org.freedesktop.UPower.PowerProfiles', None)
            if proxy.get_name_owner() is None:
                return
            self.power_profiles = proxy
            prop = proxy.get_cached_property('ActiveProfile')
            if prop is not None:
                self.power_saver = prop.unpack() == 'power-saver'
        except (GLib.Error, AttributeError, TypeError):
            self.power_profiles = None

    def _refresh_sysfs_platform_profile(self, *_):
        profile = _read_platform_profile()
        if profile is None:
            return
        saver = profile in ('low-power', 'power-saver')
        if saver == self.power_saver:
            return
        self.power_saver = saver
        self._sync_pixel_budget(immediate_down=True)
        self.tell(powerSaver=saver, fps=self.effective_fps(), pixelBudget=self.pixel_budget())

    def _on_power_profile_changed(self, proxy, changed, _invalidated):
        try:
            prop = changed.lookup_value('ActiveProfile', None) if changed else None
            if prop is None:
                prop = proxy.get_cached_property('ActiveProfile')
            if prop is None:
                return
            saver = prop.unpack() == 'power-saver'
        except (GLib.Error, AttributeError, TypeError):
            return
        if saver == self.power_saver:
            return
        self.power_saver = saver
        self._sync_pixel_budget(immediate_down=True)
        self.tell(powerSaver=saver, fps=self.effective_fps(), pixelBudget=self.pixel_budget())

    def watch(self):
        if not self.preview:
            COUNTER.parent.mkdir(parents=True, exist_ok=True)
            self.counter_monitor = Gio.File.new_for_path(str(COUNTER)).monitor_file(Gio.FileMonitorFlags.NONE, None)
            self.counter_monitor.connect('changed', lambda *_: self.tell(counter=COUNTER.exists()))
        if getattr(self, '_sysfs_platform_profile', False) and PLATFORM_PROFILE is not None:
            try:
                self.profile_monitor = Gio.File.new_for_path(str(PLATFORM_PROFILE)).monitor_file(
                    Gio.FileMonitorFlags.NONE, None)
                self.profile_monitor.connect('changed', self._refresh_sysfs_platform_profile)
            except (GLib.Error, AttributeError, TypeError):
                self.profile_monitor = None
        elif self.power_profiles:
            self.power_profiles.connect('g-properties-changed', self._on_power_profile_changed)
        if not self.preview and self.placement == 'background':
            self._watch_hyprland()
        self._sync_governor()
        if not self.watch_battery:
            return
        # UPower says when the charger comes or goes; without it, look every
        # few seconds, as the supervisor does.
        self.upower = None
        if not env('OMARCHY_AMBIENT_POWER_SUPPLIES'):
            try:
                self.upower = Gio.DBusProxy.new_for_bus_sync(
                    Gio.BusType.SYSTEM, Gio.DBusProxyFlags.DO_NOT_AUTO_START, None,
                    'org.freedesktop.UPower', '/org/freedesktop/UPower', 'org.freedesktop.UPower', None)
                if self.upower.get_name_owner() is None:
                    self.upower = None
            except GLib.Error:
                self.upower = None
        if self.upower:
            self.upower.connect('g-properties-changed', lambda *_: self.power_changed())
        else:
            GLib.timeout_add_seconds(5, lambda: self.power_changed() or True)

    def _hypr_socket_path(self, name):
        sig = env('HYPRLAND_INSTANCE_SIGNATURE')
        if not sig:
            return None
        return Path(env('XDG_RUNTIME_DIR') or f'/run/user/{os.getuid()}') / 'hypr' / sig / name

    def _watch_hyprland(self):
        if not self.output:
            return
        sock_path = self._hypr_socket_path('.socket2.sock')
        if sock_path is None or not sock_path.is_socket():
            return
        # Only subscribe to socket2 if the ambient Hyprland plugin is loaded and responds.
        self._query_ambient_json(connect_on_ok=True)

    def _connect_hypr_socket(self):
        if self._hypr_sock is not None:
            return
        sock_path = self._hypr_socket_path('.socket2.sock')
        if sock_path is None:
            return
        try:
            sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
            sock.connect(str(sock_path))
            sock.setblocking(False)
        except OSError:
            return
        self._hypr_sock = sock
        self._hypr_watch = GLib.io_add_watch(
            GLib.IOChannel.unix_new(sock.fileno()), GLib.PRIORITY_DEFAULT,
            GLib.IOCondition.IN | GLib.IOCondition.HUP | GLib.IOCondition.ERR,
            self._on_hypr_event)

    def _handle_hypr_line(self, raw_line):
        if not self.output:
            return False
        line = raw_line.rstrip(b'\r')
        rects_prefix = f'ambient_rects>>{self.output}'.encode()
        if line == rects_prefix or line.startswith(rects_prefix + b','):
            return True
        amb_prefix = f'ambient>>{self.output}'.encode()
        if line == amb_prefix:
            return True
        if line.startswith(amb_prefix + b','):
            state = line[len(amb_prefix) + 1:].split(b',', 1)[0].strip()
            if state in (b'covered', b'locked', b'off'):
                self._apply_ambient_state({
                    'cursor_over_window': self.cursor_over_window,
                    'occluded': True,
                    'visible': 0.0,
                })
            elif state == b'visible':
                self._apply_ambient_state({
                    'cursor_over_window': self.cursor_over_window,
                    'occluded': False,
                    'visible': self.visible_pct if self.visible_pct > 0.0 else 100.0,
                })
            return True
        return False

    def _on_hypr_event(self, channel, condition):
        if condition & GLib.IOCondition.IN:
            try:
                # The watch hands a channel; _drain_hypr_events the descriptor.
                fd = channel.unix_get_fd() if hasattr(channel, 'unix_get_fd') else channel
                data = os.read(fd, 4096)
            except BlockingIOError:
                return True
            except OSError:
                data = b''
            if data:
                self._hypr_buf += data
                matched = False
                while b'\n' in self._hypr_buf:
                    line, self._hypr_buf = self._hypr_buf.split(b'\n', 1)
                    if self._handle_hypr_line(line):
                        matched = True
                if len(self._hypr_buf) > 65536:
                    self._hypr_buf = self._hypr_buf[-4096:]
                if matched:
                    self._schedule_ambient_query()
                return True
        self._hypr_watch = 0
        if self._hypr_sock is not None:
            try:
                self._hypr_sock.close()
            except OSError:
                pass
            self._hypr_sock = None
        if self.occluded or getattr(self, '_view_hidden', False):
            if self._query_ambient_socket() is None:
                self._apply_ambient_state({'cursor_over_window': False, 'occluded': False, 'visible': 100.0})
            else:
                self._query_ambient_json(connect_on_ok=True)
        return False

    def _schedule_ambient_query(self):
        if self._hypr_debounce:
            return
        self._hypr_debounce = GLib.timeout_add(50, self._run_ambient_query)

    def _run_ambient_query(self):
        self._hypr_debounce = 0
        self._query_ambient_json(connect_on_ok=False)
        return False

    def _query_ambient_socket(self):
        sock_path = self._hypr_socket_path('.socket.sock')
        if sock_path is None or not sock_path.is_socket():
            return None
        try:
            with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as sock:
                sock.settimeout(0.25)
                sock.connect(str(sock_path))
                sock.sendall(b'j/ambient')
                chunks = []
                while True:
                    chunk = sock.recv(65536)
                    if not chunk:
                        break
                    chunks.append(chunk)
            return b''.join(chunks).decode('utf-8', errors='replace')
        except OSError:
            return None

    def _query_ambient_json(self, connect_on_ok=False):
        stdout = self._query_ambient_socket()
        if stdout is not None:
            state = self._parse_ambient_state(stdout)
            if state is not None:
                if connect_on_ok:
                    self._connect_hypr_socket()
                self._apply_ambient_state(state)
            return
        if self._hypr_query_inflight:
            self._hypr_query_pending = True
            return
        try:
            proc = Gio.Subprocess.new(
                ['hyprctl', 'ambient', '-j'],
                Gio.SubprocessFlags.STDOUT_PIPE | Gio.SubprocessFlags.STDERR_SILENCE)
        except (GLib.Error, AttributeError, TypeError):
            return
        self._hypr_query_inflight = True

        def done(subproc, result):
            self._hypr_query_inflight = False
            try:
                ok, text, _ = subproc.communicate_utf8_finish(result)
            except GLib.Error:
                ok, text = False, ''
            if ok and text:
                state = self._parse_ambient_state(text)
                if state is not None:
                    if connect_on_ok:
                        self._connect_hypr_socket()
                    self._apply_ambient_state(state)
            if self._hypr_query_pending:
                self._hypr_query_pending = False
                self._schedule_ambient_query()

        proc.communicate_utf8_async(None, None, done)

    def _parse_ambient_state(self, text):
        try:
            data = json.loads(text)
        except ValueError:
            return None
        entries = data if isinstance(data, list) else [data] if isinstance(data, dict) else []
        for entry in entries:
            if isinstance(entry, dict) and entry.get('name') == self.output:
                if not any(k in entry for k in ('cursor_over_window', 'opaque_visible_rects', 'visible', 'state')):
                    continue
                over = bool(entry['cursor_over_window']) if 'cursor_over_window' in entry else self.cursor_over_window
                st = entry.get('state')
                if st in ('covered', 'locked', 'off', 'hidden'):
                    occluded = True
                elif 'opaque_visible_rects' in entry and isinstance(entry['opaque_visible_rects'], list):
                    occluded = len(entry['opaque_visible_rects']) == 0
                elif st == 'visible':
                    occluded = False
                else:
                    occluded = self.occluded
                visible = float(entry['visible']) if isinstance(entry.get('visible'), (int, float)) else self.visible_pct
                return {'cursor_over_window': over, 'occluded': occluded, 'visible': visible}
        return None

    def _drain_hypr_events(self):
        """Reads what socket2 already holds (an ambient>><out>,visible sent
        before SIGCONT, say), so a timer that fires on waking never acts on
        what was true before the process was frozen."""
        sock = getattr(self, '_hypr_sock', None)
        if sock is None:
            return
        watch = getattr(self, '_hypr_watch', 0)
        try:
            self._on_hypr_event(sock.fileno(), GLib.IOCondition.IN)
        except (OSError, ValueError):
            pass
        # The socket closed or reconnected under the drain: drop the old watch.
        if watch and (getattr(self, '_hypr_sock', None) is None or watch != getattr(self, '_hypr_watch', 0)):
            try:
                GLib.source_remove(watch)
            except Exception:
                pass

    def _on_occluded_hide_timeout(self):
        self._occluded_hide_timer = 0
        # Drain any queued socket2 events (e.g. ambient>><out>,visible buffered
        # before SIGCONT) so view.hide() never misfires on an already-visible desktop.
        self._drain_hypr_events()
        if self.occluded and not self.preview and not getattr(self, '_view_hidden', False):
            self._view_hidden = True
            if getattr(self, 'window', None) is not None and hasattr(self.window, 'set_app_paintable'):
                self.window.set_app_paintable(False)
            if getattr(self, 'view', None) is not None and hasattr(self.view, 'hide'):
                self.view.hide()
            _trim_process_memory()
        return False

    def _sync_occluded_view(self):
        if self.preview:
            return
        if self.occluded:
            _trim_process_memory()
            if not getattr(self, '_view_hidden', False) and not getattr(self, '_occluded_hide_timer', 0):
                self._occluded_hide_timer = GLib.timeout_add(
                    OCCLUDED_HIDE_DELAY_MS, self._on_occluded_hide_timeout)
            self._arm_occluded_reclaim()
        else:
            self._cancel_occluded_reclaim()
            if getattr(self, '_occluded_hide_timer', 0):
                GLib.source_remove(self._occluded_hide_timer)
                self._occluded_hide_timer = 0
            if getattr(self, '_view_hidden', False):
                self._view_hidden = False
                if getattr(self, 'window', None) is not None and hasattr(self.window, 'set_app_paintable'):
                    self.window.set_app_paintable(True)
                if getattr(self, 'view', None) is not None and hasattr(self.view, 'show'):
                    self.view.show()

    # -------------------------------------------------------------- reclaiming
    def _schedule_cold_reclaim(self):
        """Once per run, a while after the page said ready: what parsing and
        shader compiling left behind goes to zram."""
        if getattr(self, '_reclaimer', None) is None or getattr(self, '_cold_reclaim_asked', False):
            return
        self._cold_reclaim_asked = True
        self._cold_reclaim_timer = GLib.timeout_add(COLD_RECLAIM_DELAY_MS, self._on_cold_reclaim)

    def _on_cold_reclaim(self):
        self._cold_reclaim_timer = 0
        reclaimer = getattr(self, '_reclaimer', None)
        if reclaimer is not None:
            reclaimer.request(COLD_RECLAIM_BYTES)
        return False

    def _occluded_reclaim_allowed(self):
        """Not for a scene that keeps running unseen (pause=none, always
        animate) or that can be heard."""
        if getattr(self, '_reclaimer', None) is None or self.preview or not self.occluded:
            return False
        if PAUSE_MODE == 'none':
            return False
        try:
            if ALWAYS_ANIMATE.exists():
                return False
        except OSError:
            return False
        view = getattr(self, 'view', None)
        if view is not None and hasattr(view, 'get_is_muted'):
            try:
                if not view.get_is_muted():
                    return False
            except Exception:
                return False
        return True

    def _arm_occluded_reclaim(self):
        if getattr(self, '_reclaimer', None) is None or getattr(self, '_occluded_reclaim_timer', 0):
            return
        self._occluded_reclaim_due = time.monotonic() + OCCLUDED_RECLAIM_DELAY_MS / 1000.0
        self._occluded_reclaim_timer = GLib.timeout_add(OCCLUDED_RECLAIM_DELAY_MS, self._on_occluded_reclaim)

    def _cancel_occluded_reclaim(self):
        if getattr(self, '_occluded_reclaim_timer', 0):
            GLib.source_remove(self._occluded_reclaim_timer)
            self._occluded_reclaim_timer = 0

    def _on_occluded_reclaim(self, now=None):
        self._occluded_reclaim_timer = 0
        late = (time.monotonic() if now is None else float(now)) - getattr(self, '_occluded_reclaim_due', 0.0)
        # As for view.hide(): what was queued before a SIGCONT is read first.
        self._drain_hypr_events()
        if not self.occluded:
            return False
        if late > OCCLUDED_RECLAIM_LATE_SECONDS:
            # Frozen through the wait: the three seconds are counted again, awake.
            self._arm_occluded_reclaim()
            return False
        if self._occluded_reclaim_allowed():
            self._reclaimer.request(OCCLUDED_RECLAIM_BYTES)
        return False

    def _apply_ambient_state(self, state):
        updates = {}
        state_changed = False
        if state['cursor_over_window'] != self.cursor_over_window:
            self.cursor_over_window = state['cursor_over_window']
            updates['resting'] = self.is_resting()
            updates['fps'] = self.effective_fps()
            state_changed = True
        if state['occluded'] != self.occluded:
            self.occluded = state['occluded']
            updates['paused'] = self.is_occluded()
            state_changed = True
            self._sync_occluded_view()
        if state['visible'] != self.visible_pct:
            self.visible_pct = state['visible']
            if self._sync_pixel_budget(immediate_down=False):
                updates['pixelBudget'] = self.pixel_budget()
        if state_changed:
            self._sync_governor()
        if updates:
            self.tell(**updates)

    def power_changed(self):
        battery = on_battery()
        if battery == self.battery:
            return
        self.battery = battery
        self._sync_pixel_budget(immediate_down=True)
        self.tell(onBattery=battery, fps=self.effective_fps(), pixelBudget=self.pixel_budget())

    # -------------------------------------------------------------- previewing
    def clicked(self, _view, event):
        if event.button == 1:
            print('click', flush=True)
        return False

    def stdin(self, channel, condition):
        # The carousel holds our stdin open while it shows us; when it closes
        # it, or the shell is gone, so is the preview.
        try:
            data = os.read(channel.unix_get_fd(), 4096) if condition & GLib.IOCondition.IN else b''
        except OSError:
            data = b''
        if data:
            return True
        self.quit(0)
        return False

    def leave_poster(self):
        def save(view, result):
            try:
                surface = view.get_snapshot_finish(result)
                replace_file(POSTERS / f'{SOURCE}.png', lambda temp: surface.write_to_png(str(temp)))
            except (GLib.Error, OSError) as error:
                print(f'{SOURCE}: no poster: {error}', file=sys.stderr)
        self.view.get_snapshot(WebKit2.SnapshotRegion.VISIBLE, WebKit2.SnapshotOptions.TRANSPARENT_BACKGROUND, None, save)
        return False

    # -------------------------------------------------------------- ending
    def load_failed(self, _view, _event, uri, error):
        if error.matches(WebKit2.network_error_quark(), WebKit2.NetworkError.CANCELLED):
            return False
        print(f'{SOURCE}: {uri} did not load: {error.message}', file=sys.stderr)
        self.quit(1)
        return True

    def terminated(self, _view, reason):
        print(f'{SOURCE}: the web process ended ({reason.value_nick})', file=sys.stderr)
        self.quit(1)

    def fail(self, text):
        print(f'{SOURCE}: {text}', file=sys.stderr)
        sys.exit(1)

    def quit(self, status):
        self.flush_learned()
        if getattr(self, '_show_timer', 0):
            GLib.source_remove(self._show_timer)
            self._show_timer = 0
        if getattr(self, '_occluded_hide_timer', 0):
            GLib.source_remove(self._occluded_hide_timer)
            self._occluded_hide_timer = 0
        self._cancel_occluded_reclaim()
        if getattr(self, '_cold_reclaim_timer', 0):
            GLib.source_remove(self._cold_reclaim_timer)
            self._cold_reclaim_timer = 0
        if self._budget_down_timer:
            GLib.source_remove(self._budget_down_timer)
            self._budget_down_timer = 0
        if self._governor_timer:
            GLib.source_remove(self._governor_timer)
            self._governor_timer = 0
        if self._hypr_debounce:
            GLib.source_remove(self._hypr_debounce)
            self._hypr_debounce = 0
        if self._hypr_watch:
            GLib.source_remove(self._hypr_watch)
            self._hypr_watch = 0
        if self._hypr_sock is not None:
            try:
                self._hypr_sock.close()
            except OSError:
                pass
            self._hypr_sock = None
        self.status = status
        Gtk.main_quit()


def poster(scene, path, after):
    """Saves what the scene shows `after` seconds into it, and ends."""
    def save(view, result):
        try:
            view.get_snapshot_finish(result).write_to_png(path)
        except GLib.Error as error:
            print(f'{SOURCE}: no snapshot: {error.message}', file=sys.stderr)
            scene.quit(1)
            return
        scene.quit(0)
    GLib.timeout_add(int(after * 1000), lambda: scene.view.get_snapshot(
        WebKit2.SnapshotRegion.VISIBLE,
        WebKit2.SnapshotOptions.TRANSPARENT_BACKGROUND if scene.preview else WebKit2.SnapshotOptions.NONE,
        None, save) and False)


def main():
    scene = Scene(preview_skew(sys.argv))
    if '--poster' in sys.argv[1:-1]:
        at = sys.argv.index('--poster')
        try:
            after = float(sys.argv[at + 2])
        except (IndexError, ValueError):
            after = 3
        poster(scene, sys.argv[at + 1], after)
    for number in (signal.SIGTERM, signal.SIGINT):
        GLibUnix.signal_add(GLib.PRIORITY_DEFAULT, number, lambda: scene.quit(0) or False)
    Gtk.main()
    sys.exit(scene.status)


if __name__ == '__main__':
    main()
