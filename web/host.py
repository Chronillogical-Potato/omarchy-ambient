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
import json
import mimetypes
import os
import signal
import sys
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

# GTK 3 paints the window with GL every frame: mixing GL frames with its
# shared-memory ones makes Mesa's explicit sync a protocol error on the layer.
os.environ.setdefault('GDK_GL', 'always')
# One garbage collector thread instead of one per core: a scene allocates
# little, and waking every core for each collection costs more than it saves.
# Halves the web process's CPU time on a 24-thread machine.
os.environ.setdefault('JSC_numberOfGCMarkers', '1')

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

env = os.environ.get
HOME = Path.home()
HERE = Path(__file__).resolve().parent
LIB = HERE / 'lib'
SOURCE = env('OMARCHY_AMBIENT_SOURCE') or 'web'
ROOT = Path(env('OMARCHY_AMBIENT_SOURCE_DIR') or '.').resolve()
SETTINGS = {k[len('OMARCHY_AMBIENT_SETTING_'):].lower(): v
            for k, v in os.environ.items() if k.startswith('OMARCHY_AMBIENT_SETTING_')}
CACHE = Path(env('XDG_CACHE_HOME') or HOME / '.cache')
LEARNED = CACHE / 'omarchy-ambient' / 'web' / f'{SOURCE}.json'
# The carousel's F: running scenes show their frame rate while it exists.
COUNTER = CACHE / 'omarchy-ttfx-layer' / 'show-fps'
THEME = HOME / '.local/state/omarchy/current/theme/colors.toml'
POWER_SUPPLIES = Path(env('OMARCHY_AMBIENT_POWER_SUPPLIES') or '/sys/class/power_supply')
BATTERY_MODE = env('OMARCHY_AMBIENT_ON_BATTERY') or '20fps'
BATTERY_FPS = 20
PREVIEW_FPS = 30
# Posters the previews leave, for the scenes that bring none.
POSTERS = CACHE / 'omarchy-ambient' / 'web' / 'posters'
POSTER_AFTER = 3
MAX_ERRORS = 20

for kind, extensions in {'text/javascript': ('.js', '.mjs'), 'application/wasm': ('.wasm',),
                         'model/gltf-binary': ('.glb',), 'model/gltf+json': ('.gltf',),
                         'image/ktx2': ('.ktx2',), 'text/plain': ('.glsl', '.vert', '.frag', '.wgsl')}.items():
    for extension in extensions:
        mimetypes.add_type(kind, extension)


def parse_fps(value):
    """0 is auto: the display's own rate."""
    value = (value or '').strip()
    return int(value) if value.isdigit() and 1 <= int(value) <= 240 else 0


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
    beside a loose <id>.html."""
    stem = SOURCE if ROOT.name != SOURCE and (ROOT / f'{SOURCE}.html').is_file() else 'poster'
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


class Scene:
    def __init__(self, skew=None):
        self.status = 0
        self.errors = 0
        self.preview = skew is not None
        self.fps = parse_fps(SETTINGS.get('fps'))
        if self.preview:
            self.fps = min(self.fps, PREVIEW_FPS) if self.fps else PREVIEW_FPS
        self.resolution_setting = (SETTINGS.get('resolution') or 'auto').strip()
        self.learned = read_learned(self.resolution_setting)
        self.learned['resolution'] = self.resolution_setting
        self.watch_battery = BATTERY_MODE == '20fps' and has_charger()
        self.battery = self.watch_battery and on_battery()
        self.theme = theme_colors()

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
        if self.preview:
            # See-through until the page paints, and outside the slice's shape.
            background.parse('rgba(0,0,0,0)')
        elif not background.parse(self.theme.get('background', '#000000')):
            background.parse('#000000')
        self.view.set_background_color(background)
        self.view.connect('decide-policy', self.decide)
        self.view.connect('context-menu', lambda *_: True)
        self.view.connect('permission-request', lambda _view, request: request.deny() or True)
        self.view.connect('create', lambda *_: None)
        self.view.connect('load-failed', self.load_failed)
        self.view.connect('web-process-terminated', self.terminated)

        self.window = Gtk.Window(title=f'omarchy-ambient {SOURCE}')
        self.window.set_decorated(False)
        if self.preview:
            visual = self.window.get_screen().get_rgba_visual()
            if visual:
                self.window.set_visual(visual)
            self.window.set_app_paintable(True)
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
        self.window.show_all()
        self.start_uri = self.page_uri()
        self.view.load_uri(self.start_uri)

    def config(self):
        return {
            'source': SOURCE,
            'placement': env('OMARCHY_AMBIENT_PLACEMENT') or 'background',
            'output': env('OMARCHY_AMBIENT_OUTPUT') or '',
            'settings': SETTINGS,
            'theme': self.theme,
            'fps': self.effective_fps(),
            'onBattery': self.battery,
            'batteryMode': BATTERY_MODE,
            'resolution': parse_resolution(self.resolution_setting),
            'learnedLevel': int(self.learned.get('level', 0)) if str(self.learned.get('level', 0)).lstrip('-').isdigit() else 0,
            'counter': COUNTER.exists(),
            'refresh': parse_refresh(env('OMARCHY_AMBIENT_REFRESH')),
        }

    def effective_fps(self):
        if self.battery:
            return min(self.fps, BATTERY_FPS) if self.fps else BATTERY_FPS
        return self.fps

    def page_uri(self):
        url = SETTINGS.get('url', '').strip()
        if url:
            if not url.startswith(('https://', 'http://')):
                self.fail(f'url={url} is not an http or https address')
            return url
        page = self.page_name()
        if self.resolve(page) is None:
            self.fail(f'{ROOT / page} is not a page in {ROOT}')
        return 'ambient://scene/' + urllib.parse.quote(page)

    def page_name(self):
        return SETTINGS.get('page', '').strip() or 'index.html'

    # -------------------------------------------------------------- serving
    def resolve(self, relative):
        """A file under the scene's directory, or the shared library; nothing outside them."""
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
        if 'learned' in message and isinstance(message['learned'], dict):
            for key in ('level', 'fps'):
                if isinstance(message['learned'].get(key), (int, float)):
                    self.learned[key] = int(message['learned'][key])
            try:
                if not self.preview:
                    write_learned(self.learned)
            except OSError as error:
                print(f'could not keep what {SOURCE} learned: {error}', file=sys.stderr)
        if 'error' in message and self.errors < MAX_ERRORS:
            self.errors += 1
            print(f'{SOURCE}: {message["error"]}', file=sys.stderr)
            if self.errors == MAX_ERRORS:
                print(f'{SOURCE}: further errors are not shown', file=sys.stderr)

    # -------------------------------------------------------------- watching
    def watch(self):
        COUNTER.parent.mkdir(parents=True, exist_ok=True)
        self.counter_monitor = Gio.File.new_for_path(str(COUNTER)).monitor_file(Gio.FileMonitorFlags.NONE, None)
        self.counter_monitor.connect('changed', lambda *_: self.tell(counter=COUNTER.exists()))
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

    def power_changed(self):
        battery = on_battery()
        if battery == self.battery:
            return
        self.battery = battery
        self.tell(onBattery=battery, fps=self.effective_fps())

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
