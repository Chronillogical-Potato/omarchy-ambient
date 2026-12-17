#!/usr/bin/env python3
"""Local Ambient selector: 5-category discovery, theme indexer, poster cache, and controls."""
import os, re, sys
from pathlib import Path

_LAZY_MODS = ('hashlib', 'html', 'json', 'random', 'subprocess')


def _mod(name):
    mod = globals().get(name)
    if mod is None:
        mod = __import__(name)
        globals()[name] = mod
    return mod


def __getattr__(name):
    if name in _LAZY_MODS:
        return _mod(name)
    raise AttributeError(f'module {__name__!r} has no attribute {name!r}')

H = Path.home()
_INIT_H = H
DATA = Path(os.environ.get('XDG_DATA_HOME') or H / '.local/share') / 'omarchy-ambient'
CACHE = Path(os.environ.get('XDG_CACHE_HOME') or H / '.cache') / 'omarchy/ambient-selector'
CATALOG = Path(__file__).resolve().with_name('catalog.json')
# The wrapper that runs this names the program and where the packaged files
# are; without it, the layout install.sh leaves in the home directory.
AMBIENT = os.environ.get('OMARCHY_AMBIENT_BIN') or 'omarchy-ambient'
POSTERS = Path(os.environ.get('OMARCHY_AMBIENT_POSTERS') or CACHE)
SOURCE_DIRS = [
    Path(d)
    for d in (os.environ.get('OMARCHY_AMBIENT_SOURCES') or f"{DATA}/sources:/usr/share/omarchy-ambient/sources").split(':')
    if d
]
# Where users keep their own scenes and wallpapers.
PARALLAX_DIR = Path(os.environ.get('OMARCHY_AMBIENT_PARALLAX_DIR') or H / 'Wallpapers/Parallax')
IMAGES_DIR = Path(os.environ.get('OMARCHY_AMBIENT_IMAGES_DIR') or H / 'Wallpapers/Images')
VIDEOS_DIR = Path(os.environ.get('OMARCHY_AMBIENT_VIDEOS_DIR') or H / 'Wallpapers/Videos')
WEB_DIR = Path(os.environ.get('OMARCHY_AMBIENT_WEB_DIR') or H / 'Wallpapers/Web')

STATE_DIR = H / '.local/state/omarchy'
_INIT_STATE_DIR = STATE_DIR
OMARCHY_CONFIG = Path(os.environ.get('XDG_CONFIG_HOME') or H / '.config') / 'omarchy'
_INIT_OMARCHY_CONFIG = OMARCHY_CONFIG
USER_THEMES_DIR = OMARCHY_CONFIG / 'themes'
_INIT_USER_THEMES_DIR = USER_THEMES_DIR
os.environ.setdefault('OMARCHY_PATH', '/usr/share/omarchy')
SYSTEM_THEMES_DIR = Path(os.environ.get('OMARCHY_PATH') or '/usr/share/omarchy') / 'themes'
_INIT_SYSTEM_THEMES_DIR = SYSTEM_THEMES_DIR
IMAGE_SELECTOR_CACHE = Path(os.environ.get('XDG_CACHE_HOME') or H / '.cache') / 'omarchy/image-selector'
_INIT_IMAGE_SELECTOR_CACHE = IMAGE_SELECTOR_CACHE
THEME_SELECTOR_CACHE = Path(os.environ.get('XDG_CACHE_HOME') or H / '.cache') / 'omarchy/theme-selector'
_INIT_THEME_SELECTOR_CACHE = THEME_SELECTOR_CACHE
VIDEO_POSTERS = None  # Defaults dynamically to CACHE / 'video-posters' unless overridden.
THEME_THUMBS = None  # Defaults dynamically to CACHE / 'themes' unless overridden.
MEMINFO_PATH = Path('/proc/meminfo')

PLUGIN = 'avillagran.ambient-selector'
# The carousel picks for the background or for the screensaver: same scenes, same engine.
TARGET = CACHE / 'target'
# What the arrows changed while the carousel is open, so Escape can put it back.
RESOLUTION_UNDO = CACHE / 'resolution-undo.json'
CONFIG = Path(os.environ.get('XDG_CONFIG_HOME') or H / '.config') / 'omarchy/ambient'
MAX_RESOLUTION_STEPS = 4
MIN_FPS, MAX_FPS = 20, 240
# 0 stands for auto: the renderer picks the limit from what the machine affords.
AUTO_FPS = 0
LAYER_CACHE = Path(os.environ.get('XDG_CACHE_HOME') or H / '.cache') / 'omarchy-ttfx-layer'
# Running scenes watch this file and draw their frame rate while it exists.
FPS_COUNTER = LAYER_CACHE / 'show-fps'
# What HTML scenes learned, per source.
WEB_CACHE = Path(os.environ.get('XDG_CACHE_HOME') or H / '.cache') / 'omarchy-ambient/web'
# Posters the live previews leave for HTML scenes that bring none.
WEB_POSTERS = WEB_CACHE / 'posters'

SOURCE_ID = re.compile(r'[A-Za-z0-9][A-Za-z0-9._-]*$')
GL_SCENES = ('crystal-drift', 'signal-field')
BG_CATEGORIES = ('images', 'parallax', 'videos', 'animated', 'web', 'amiga')
FIVE_CATEGORIES = BG_CATEGORIES
# Matches bin/omarchy-ambient scene_engine(): SVGs using scripting, SMIL, CSS keyframes,
# foreignObject, xml-stylesheet, or inline event handlers require WebKitGTK ('web').
SVG_WEB_RE = re.compile(
    r'<script|<animate|<set[\s/>]|@keyframes|animation(?:-name)?\s*:|<foreignObject|<\?xml-stylesheet|\son(?:load|click|begin|end|repeat|mouse[a-z]+)=',
    re.I,
)

IMAGE_EXTS = ('.png', '.jpg', '.jpeg', '.webp', '.avif', '.bmp')
VIDEO_EXTS = (
    '.mp4', '.m4v', '.mov', '.webm', '.mkv', '.avi', '.mpeg', '.mpg',
    '.ts', '.m2ts', '.mts', '.wmv', '.asf', '.flv', '.f4v', '.ogv',
    '.3gp', '.3g2', '.apng', '.gif',
)
THEME_EXTS = IMAGE_EXTS + VIDEO_EXTS
PREVIEW_IMAGE_EXTS = ('.png', '.jpg', '.jpeg', '.webp', '.gif', '.bmp', '.avif')
PREVIEW_VIDEO_EXTS = ('.mp4', '.m4v', '.mov', '.webm', '.mkv', '.avi')


def _state_dir():
    if STATE_DIR != _INIT_STATE_DIR:
        return STATE_DIR
    return H / '.local/state/omarchy' if H != _INIT_H else STATE_DIR


def _omarchy_config():
    if OMARCHY_CONFIG != _INIT_OMARCHY_CONFIG:
        return OMARCHY_CONFIG
    return H / '.config/omarchy' if H != _INIT_H else OMARCHY_CONFIG


def _user_themes_dir():
    if USER_THEMES_DIR != _INIT_USER_THEMES_DIR:
        return USER_THEMES_DIR
    if OMARCHY_CONFIG != _INIT_OMARCHY_CONFIG:
        return OMARCHY_CONFIG / 'themes'
    return H / '.config/omarchy/themes' if H != _INIT_H else USER_THEMES_DIR


def _system_themes_dir():
    if SYSTEM_THEMES_DIR != _INIT_SYSTEM_THEMES_DIR:
        return SYSTEM_THEMES_DIR
    if 'OMARCHY_PATH' in os.environ and os.environ['OMARCHY_PATH']:
        return Path(os.environ['OMARCHY_PATH']) / 'themes'
    return SYSTEM_THEMES_DIR


def _image_selector_cache():
    if IMAGE_SELECTOR_CACHE != _INIT_IMAGE_SELECTOR_CACHE:
        return IMAGE_SELECTOR_CACHE
    return H / '.cache/omarchy/image-selector' if H != _INIT_H else IMAGE_SELECTOR_CACHE


def _theme_selector_cache():
    if THEME_SELECTOR_CACHE != _INIT_THEME_SELECTOR_CACHE:
        return THEME_SELECTOR_CACHE
    return H / '.cache/omarchy/theme-selector' if H != _INIT_H else THEME_SELECTOR_CACHE


def video_posters_dir():
    return VIDEO_POSTERS if VIDEO_POSTERS is not None else (CACHE / 'video-posters')


def theme_thumbs_dir():
    return THEME_THUMBS if THEME_THUMBS is not None else (CACHE / 'themes')


def theme_thumb_cache_path(tid):
    return theme_thumbs_dir() / f'{tid}.jpg'


_SCAN_CTX = None


class _ScanScope:
    """Per-call filesystem and config memoizer so batch listings never retain stale state."""

    __slots__ = ('owns',)

    def __enter__(self):
        global _SCAN_CTX
        if _SCAN_CTX is None:
            _SCAN_CTX = {
                'dirs': {},
                'locate': {},
                'base_settings': {},
                'user_conf': {},
                'raw_conf_lines': {},
                'scene_name': {},
            }
            self.owns = True
        else:
            self.owns = False
        return _SCAN_CTX

    def __exit__(self, exc_type, exc, tb):
        global _SCAN_CTX
        if self.owns:
            _SCAN_CTX = None
        return False


def _dir_listing(dir_path):
    """Return (files_set, dirs_set, exists_set) for dir_path using a single scandir pass."""
    key = str(dir_path)
    if _SCAN_CTX is not None:
        hit = _SCAN_CTX['dirs'].get(key)
        if hit is not None:
            return hit
    files = set()
    dirs = set()
    exists = set()
    try:
        with os.scandir(key) as it:
            for e in it:
                try:
                    is_f = e.is_file()
                    if is_f:
                        files.add(e.name)
                        exists.add(e.name)
                    elif e.is_dir():
                        dirs.add(e.name)
                        exists.add(e.name)
                    elif os.path.exists(e.path):
                        exists.add(e.name)
                except OSError:
                    continue
    except OSError:
        pass
    res = (files, dirs, exists)
    if _SCAN_CTX is not None:
        _SCAN_CTX['dirs'][key] = res
    return res


def run(*args, env=None):
    kw = {'check': True}
    if env is not None:
        kw['env'] = env
    _mod('subprocess').run([str(x) for x in args], **kw)


def succeeds(*args):
    sp = _mod('subprocess')
    return sp.run([str(x) for x in args], stderr=sp.DEVNULL).returncode == 0


def open_carousel(method='toggle'):
    # A shell that has not loaded the selector yet gets it enabled first.
    if not succeeds('omarchy-shell', '-q', PLUGIN, method):
        run(AMBIENT, 'selector', 'enable')
        run('omarchy-shell', '-q', PLUGIN, method)


def capture(*args):
    sp = _mod('subprocess')
    p = sp.run([str(x) for x in args], text=True, stdout=sp.PIPE)
    return p.stdout.strip() if p.returncode == 0 else ''


def clean_tsv(text):
    return str(text).replace('\t', ' ').replace('\n', ' ').replace('\r', ' ').strip()


def human_label(stem):
    spaced = re.sub(r'[-_]+', ' ', stem).strip()
    if not spaced:
        return stem
    return re.sub(r'\b[a-z]', lambda m: m.group(0).upper(), spaced)


def conf_lines(path):
    """The key=value lines of a source.conf, the last of a key winning."""
    values = {}
    try:
        lines = path.read_text().splitlines()
    except OSError:
        return values
    for line in lines:
        line = line.strip()
        if '=' in line and not line.startswith('#'):
            key, value = line.split('=', 1)
            values[key.strip()] = value.strip()
    return values


def _user_conf_lines(source):
    if _SCAN_CTX is not None:
        hit = _SCAN_CTX['user_conf'].get(source)
        if hit is not None:
            return hit
        cfiles = _dir_listing(CONFIG)[0]
        res = conf_lines(CONFIG / f'{source}.conf') if f'{source}.conf' in cfiles else {}
        _SCAN_CTX['user_conf'][source] = res
        return res
    return conf_lines(CONFIG / f'{source}.conf')


def source_roots():
    return [CONFIG / 'sources', PARALLAX_DIR, WEB_DIR, *SOURCE_DIRS]


SHADER_EXTS = ('.frag', '.glsl')
LOOSE_EXTS = ('.html', '.svg') + SHADER_EXTS


def dir_shader(sfiles):
    """The fragment shader a scene's directory is drawn from, by its file names:
    shader.frag or shader.glsl, or the only *.frag or *.glsl of a directory
    without a page (beside a page, any other shader is the page's own)."""
    for name in ('shader.frag', 'shader.glsl'):
        if name in sfiles:
            return name
    if any(n.endswith(('.html', '.svg')) and not n.startswith('.') for n in sfiles):
        return None
    found = [n for n in sfiles if n.endswith(SHADER_EXTS) and not n.startswith('.')]
    return found[0] if len(found) == 1 else None


def _scene_files(sfiles):
    return 'index.html' in sfiles or 'scene.svg' in sfiles or dir_shader(sfiles) is not None


def _loose_files(source, rfiles):
    return any(f'{source}{ext}' in rfiles for ext in LOOSE_EXTS)


# As omarchy-ambient finds sources: a directory with a source.conf, or a scene
# without one: a directory with an index.html, a scene.svg or a fragment
# shader, or a loose <id>.html, <id>.svg, <id>.frag or <id>.glsl.
def plain_scene(directory):
    sfiles, _, sexists = _dir_listing(directory)
    return (
        'source.conf' not in sfiles
        and 'run' not in sexists
        and _scene_files(sfiles)
    )


def loose_scene(source, root):
    rfiles, _, rexists = _dir_listing(root)
    return (
        root.name != source
        and source not in rexists
        and _loose_files(source, rfiles)
    )


def locate(source):
    """The directory omarchy-ambient runs the source from, and whether it is a loose page; None when there is none."""
    if _SCAN_CTX is not None and source in _SCAN_CTX['locate']:
        return _SCAN_CTX['locate'][source]
    if not SOURCE_ID.match(source):
        return None
    found = None
    for root in source_roots():
        rfiles, rdirs, rexists = _dir_listing(root)
        if source in rdirs:
            sub = root / source
            sfiles, _, sexists = _dir_listing(sub)
            if 'source.conf' in sfiles or (
                'run' not in sexists and _scene_files(sfiles)
            ):
                found = (sub, False)
                break
        if (
            root.name != source
            and source not in rexists
            and _loose_files(source, rfiles)
        ):
            found = (root, True)
            break
    if _SCAN_CTX is not None:
        _SCAN_CTX['locate'][source] = found
    return found


def page_title(path):
    try:
        text = path.read_text(errors='replace')[:65536]
    except OSError:
        return ''
    found = re.search(r'<title>\s*([^<]*?)\s*</title>', text, re.I)
    if not found:
        return ''
    raw = found.group(1)
    return _mod('html').unescape(raw) if '&' in raw else raw


def scene_settings(source, user=True):
    """The source's settings as omarchy-ambient reads them: an HTML or SVG scene's
    defaults when it has no source.conf, its source.conf, then the user's conf."""
    base = None
    if _SCAN_CTX is not None:
        base = _SCAN_CTX['base_settings'].get(source)
    if base is None:
        where = locate(source)
        if where is None:
            return {}
        directory, loose = where
        dfiles, _, dexists = _dir_listing(directory)
        base = {}
        plain = False
        if loose:
            page = next((f'{source}{ext}' for ext in ('.html', '.svg') if f'{source}{ext}' in dfiles), None)
            plain = True
        elif 'source.conf' not in dfiles and 'run' not in dexists and _scene_files(dfiles):
            page = next((n for n in ('index.html', 'scene.svg') if n in dfiles), None)
            plain = True
        else:
            page = None
        if plain:
            # A shader alone has no page: it is named for its id.
            base = {
                'name': (page_title(directory / page) if page else '') or source,
                'fps': '30',
                'placements': 'background screensaver',
            }
            if page:
                base['page'] = page
        if not loose and 'source.conf' in dfiles:
            base.update(conf_lines(directory / 'source.conf'))
        if _SCAN_CTX is not None:
            _SCAN_CTX['base_settings'][source] = base
    values = dict(base)
    if user:
        values.update(_user_conf_lines(source))
    return values


def resolved_scene_page(source, directory, loose, conf=None):
    dfiles = _dir_listing(directory)[0]
    if loose:
        # A loose shader has no page: <id>.html, which is not there, stands for none.
        return f'{source}.svg' if f'{source}.html' not in dfiles and f'{source}.svg' in dfiles else f'{source}.html'
    if conf is None:
        conf = scene_settings(source)
    page = conf.get('page')
    if page:
        return page
    if 'index.html' in dfiles:
        return 'index.html'
    if 'scene.svg' in dfiles:
        return 'scene.svg'
    return 'index.html'


def has_page(source):
    """A scene with a page of its own: index.html, scene.svg, a loose <id>.html
    or <id>.svg, another named by page=, or a url=."""
    where = locate(source)
    if where is None:
        return False
    directory, loose = where
    dfiles, _, dexists = _dir_listing(directory)
    if loose:
        return f'{source}.html' in dfiles or f'{source}.svg' in dfiles
    if 'run' in dexists:
        return False
    conf = scene_settings(source)
    if conf.get('url'):
        return True
    page = conf.get('page')
    if page:
        return page in dfiles if '/' not in page else (directory / page).is_file()
    return 'index.html' in dfiles or 'scene.svg' in dfiles


def scene_shader(source):
    """The scene's fragment shader, as omarchy-ambient finds it: a loose
    <id>.frag or <id>.glsl, or its directory's (dir_shader); None without one."""
    where = locate(source)
    if where is None:
        return None
    directory, loose = where
    dfiles, _, dexists = _dir_listing(directory)
    if loose:
        name = next((f'{source}{ext}' for ext in SHADER_EXTS if f'{source}{ext}' in dfiles), None)
    elif 'run' in dexists:
        name = None
    else:
        name = dir_shader(dfiles)
    return directory / name if name else None


def is_web(source):
    """An HTML, SVG or shader scene, as omarchy-ambient tells one: a page or a
    fragment shader, and no run."""
    return has_page(source) or scene_shader(source) is not None


def _have_gl_bin():
    if _SCAN_CTX is not None:
        if 'gl_bin' not in _SCAN_CTX:
            _SCAN_CTX['gl_bin'] = gl_bin()
        return _SCAN_CTX['gl_bin'] is not None
    return gl_bin() is not None


def is_shader_scene(source):
    """True when omarchy-ambient-gl --shader draws the scene, as far as can be
    told without running it: it has a fragment shader, the renderer is here,
    and its page (if any) was not asked for with engine=web. `omarchy-ambient
    preview` runs the renderer's own --check, and falls back to the page."""
    if scene_shader(source) is None:
        return False
    if has_page(source):
        conf = scene_settings(source)
        if conf.get('url') or conf.get('engine', '').lower() in ('web', 'webkitgtk'):
            return False
        if os.environ.get('OMARCHY_AMBIENT_FORCE_WEB', '0') == '1':
            return False
    return _have_gl_bin()


def gl_bin():
    """Locate omarchy-ambient-gl without touching Wayland/EGL."""
    if 'OMARCHY_AMBIENT_GL_BIN' in os.environ:
        val = os.environ['OMARCHY_AMBIENT_GL_BIN']
        return Path(val) if val and os.access(val, os.X_OK) else None
    repo_root = Path(__file__).resolve().parents[2]
    candidates = []
    if os.environ.get('OMARCHY_AMBIENT_LIB'):
        candidates.append(Path(os.environ['OMARCHY_AMBIENT_LIB']) / 'gl/omarchy-ambient-gl')
    candidates.extend([
        repo_root / 'build/omarchy-ambient-gl',
        repo_root / 'lib/omarchy-ambient/gl/omarchy-ambient-gl',
        H / '.local/lib/omarchy-ambient/gl/omarchy-ambient-gl',
        Path('/usr/lib/omarchy-ambient/gl/omarchy-ambient-gl'),
        Path('/usr/local/lib/omarchy-ambient/gl/omarchy-ambient-gl'),
    ])
    for c in candidates:
        if os.access(c, os.X_OK):
            return c
    return None


def _matches_bundled_gl_source(source, directory):
    """True when directory is the bundled source dir OR its scene.js matches a bundled copy byte-for-byte."""
    local_js = directory / 'scene.js'
    local_bytes = None
    for broot in SOURCE_DIRS:
        bdir = broot / source
        if not bdir.is_dir():
            continue
        try:
            if os.path.samefile(directory, bdir):
                return True
        except OSError:
            pass
        bundled_js = bdir / 'scene.js'
        if local_js.is_file() and bundled_js.is_file():
            try:
                if local_bytes is None:
                    local_bytes = local_js.read_bytes()
                if local_bytes == bundled_js.read_bytes():
                    return True
            except OSError:
                continue
    return False


def is_gl_scene(source):
    """True when source is a native GL scene (crystal-drift, signal-field) eligible for omarchy-ambient-gl."""
    if source not in GL_SCENES:
        return False
    if os.environ.get('OMARCHY_AMBIENT_FORCE_WEB', '0') == '1':
        return False
    where = locate(source)
    if where is None or where[1]:
        return False
    directory = where[0]
    dfiles, _, dexists = _dir_listing(directory)
    if 'run' in dexists:
        return False
    conf = scene_settings(source)
    if conf.get('engine', '').lower() in ('web', 'webkitgtk') or conf.get('url'):
        return False
    page = resolved_scene_page(source, directory, False, conf)
    has_page = (page in dfiles) if '/' not in page else (directory / page).is_file()
    if not page.lower().endswith('.html') or not has_page:
        return False
    if not _matches_bundled_gl_source(source, directory):
        return False
    return _have_gl_bin()


def svg_is_web(svg_path):
    """True when an SVG contains scripting, SMIL, CSS keyframes, or handlers requiring WebKitGTK."""
    try:
        text = svg_path.read_text(errors='replace')
    except OSError:
        return False
    return bool(SVG_WEB_RE.search(text))


def is_parallax_scene(source):
    """True when source is a static/layer-animated native SVG scene (no SVG_WEB_RE and engine != 'web')."""
    where = locate(source)
    if where is None:
        return False
    directory, loose = where
    dfiles, _, dexists = _dir_listing(directory)
    if not loose and 'run' in dexists:
        return False
    conf = scene_settings(source)
    if conf.get('url'):
        return False
    engine = conf.get('engine', '').lower()
    if engine in ('web', 'webkitgtk'):
        return False
    page = resolved_scene_page(source, directory, loose, conf)
    if not page.lower().endswith('.svg'):
        return False
    svg_file = directory / page
    has_svg = (page in dfiles) if '/' not in page else svg_file.is_file()
    if not has_svg:
        return False
    if engine == 'native':
        return True
    return not svg_is_web(svg_file)


def source_ids():
    seen = []
    seen_set = set()
    for root in source_roots():
        rfiles, rdirs, rexists = _dir_listing(root)
        if not rfiles and not rdirs:
            continue
        for name in sorted(rdirs | rfiles):
            if name in rdirs:
                sub = root / name
                sfiles, _, sexists = _dir_listing(sub)
                if 'source.conf' in sfiles or (
                    'run' not in sexists and _scene_files(sfiles)
                ):
                    source = name
                else:
                    continue
            else:
                dot = name.rfind('.')
                if dot <= 0 or name[dot:] not in LOOSE_EXTS:
                    continue
                stem = name[:dot]
                if root.name != stem and stem not in rexists:
                    source = stem
                else:
                    continue
            if source not in seen_set and SOURCE_ID.match(source):
                seen_set.add(source)
                seen.append(source)
    return seen


def poster_of(source):
    """The scene's own poster, or the one its live preview left."""
    directory, loose = locate(source)
    stem = source if loose else 'poster'
    dfiles = _dir_listing(directory)[0]
    for ext in ('.jpg', '.png', '.webp'):
        fname = f'{stem}{ext}'
        if fname in dfiles:
            return directory / fname
    wp_name = f'{source}.png'
    if wp_name in _dir_listing(WEB_POSTERS)[0]:
        return WEB_POSTERS / wp_name
    return ''


def _scene_item(source, kind, conf=None):
    if conf is None:
        conf = scene_settings(source)
    directory, loose = locate(source)
    dfiles = _dir_listing(directory)[0]
    media = next(
        (directory / n for n in ('preview.webm', 'preview.mp4') if not loose and n in dfiles),
        '',
    )
    try:
        order = int(conf.get('order', '50'))
    except ValueError:
        order = 50
    poster = poster_of(source)
    if not poster and kind == 'parallax':
        page = resolved_scene_page(source, directory, loose, conf)
        svg_file = directory / page
        if (page in dfiles) if '/' not in page else svg_file.is_file():
            poster = svg_file
    return {
        'id': source,
        'label': conf.get('name') or source,
        'source': source,
        'choice': '',
        'kind': kind,
        'poster': str(poster),
        'media': str(media),
        'applied': source,
        'order': order,
    }


def web_scenes(catalog):
    """The HTML scenes: the user's first, then the bundled ones, as omarchy-ambient finds them."""
    with _ScanScope():
        out = []
        listed = {i['source'] for i in catalog}
        wanted = 'screensaver' if for_screensaver() else 'background'
        for source in source_ids():
            if source in listed or not is_web(source):
                continue
            conf = scene_settings(source)
            if wanted not in conf.get('placements', 'background').split():
                continue
            directory, loose = locate(source)
            dfiles = _dir_listing(directory)[0]
            media = next((directory / n for n in ('preview.webm', 'preview.mp4') if not loose and n in dfiles), '')
            try:
                order = int(conf.get('order', '50'))
            except ValueError:
                order = 50
            out.append({
                'id': source,
                'label': conf.get('name') or source,
                'source': source,
                'choice': '',
                'kind': 'web',
                'poster': str(poster_of(source)),
                'media': str(media),
                'order': order,
            })
        return sorted(out, key=lambda i: (i['order'], i['label']))


def current_theme_name():
    sdir = _state_dir()
    theme_file = sdir / 'current/theme.name'
    if theme_file.is_file():
        try:
            name = theme_file.read_text().strip()
            if name:
                return name
        except OSError:
            pass
    theme_link = sdir / 'current/theme'
    if theme_link.exists():
        try:
            return theme_link.resolve().name
        except OSError:
            pass
    return ''


def video_poster_cache_path(video_path, st=None):
    """Tier 2 Ambient SHA1 poster cache path for a video file."""
    real = str(Path(video_path).resolve())
    if st is None:
        st = os.stat(real)
    key = _mod('hashlib').sha1(
        f"{real}\t{st.st_size}:{int(st.st_mtime)}".encode('utf-8', 'surrogateescape')
    ).hexdigest()
    return video_posters_dir() / f'{key}.jpg'


def _load_image_selector_cache():
    """Read stock Omarchy image-selector index.tsv and cached .jpg filenames in one pass."""
    cdir = _image_selector_cache()
    cached_jpgs = set()
    indexed = {}
    try:
        with os.scandir(cdir) as it:
            for entry in it:
                if entry.name.endswith('.jpg') and entry.is_file():
                    cached_jpgs.add(entry.name)
    except OSError:
        return cdir, cached_jpgs, indexed
    idx_path = cdir / 'index.tsv'
    try:
        with open(idx_path, 'r', encoding='utf-8', errors='surrogateescape') as f:
            for line in f:
                parts = line.rstrip('\n').split('\t')
                if len(parts) >= 3 and parts[2]:
                    indexed.setdefault((parts[0], parts[1]), parts[2])
    except OSError:
        pass
    return cdir, cached_jpgs, indexed


def _load_ambient_video_posters():
    pdir = video_posters_dir()
    cached = set()
    try:
        with os.scandir(pdir) as it:
            for entry in it:
                if entry.name.endswith('.jpg') and entry.is_file():
                    try:
                        if entry.stat().st_size > 0:
                            cached.add(entry.name)
                    except OSError:
                        pass
    except OSError:
        pass
    return pdir, cached


def resolve_video_poster(video_path, real_path=None, img_cache=None, ambient_cache=None):
    """Resolve video poster synchronously without EVER running ffmpeg:
    Tier 0: companion still in same dir or parent theme backgrounds/ dir.
    Tier 1: stock ~/.cache/omarchy/image-selector MD5 cache + Ambient video-posters SHA1 cache.
    Miss: returns '' (queued later by --cache-posters).
    """
    p = Path(video_path)
    real = real_path or str(p.resolve())
    rp = Path(real)

    # Tier 0: companion still lookup (check both symlink dir and resolved dir, plus parent when under loops/intros).
    search_dirs = []
    for base in (p.parent, rp.parent):
        if base not in search_dirs:
            search_dirs.append(base)
        if base.name in ('loops', 'intros') and base.parent not in search_dirs:
            search_dirs.append(base.parent)
    for stem in dict.fromkeys((p.stem, rp.stem)):
        for d in search_dirs:
            for ext in IMAGE_EXTS:
                candidate = d / f'{stem}{ext}'
                if candidate.is_file():
                    return str(candidate.resolve())

    try:
        st = os.stat(real)
    except OSError:
        return ''
    sig = f'{st.st_size}:{int(st.st_mtime)}'

    # Tier 1a: stock Omarchy image-selector MD5 cache.
    if img_cache is None:
        img_cache = _load_image_selector_cache()
    cdir, cached_jpgs, indexed = img_cache
    if cached_jpgs:
        hl = _mod('hashlib')
        for path_variant in dict.fromkeys((str(p), real)):
            h = indexed.get((path_variant, sig))
            if not h:
                h = hl.md5(f'{path_variant}\t{sig}'.encode('utf-8', 'surrogateescape')).hexdigest()
            if f'{h}.jpg' in cached_jpgs:
                return str(cdir / f'{h}.jpg')
            h_plain = hl.md5(path_variant.encode('utf-8', 'surrogateescape')).hexdigest()
            if f'{h_plain}.jpg' in cached_jpgs:
                return str(cdir / f'{h_plain}.jpg')

    # Tier 1b: Ambient video-posters SHA1 cache.
    dest = video_poster_cache_path(real, st=st)
    if ambient_cache is not None:
        pdir, ambient_jpgs = ambient_cache
        if dest.name in ambient_jpgs:
            return str(pdir / dest.name)
    else:
        try:
            if dest.is_file() and dest.stat().st_size > 0:
                return str(dest)
        except OSError:
            pass

    return ''


def _theme_background_roots():
    if _SCAN_CTX is not None:
        if 'theme_name' not in _SCAN_CTX:
            _SCAN_CTX['theme_name'] = current_theme_name()
        theme = _SCAN_CTX['theme_name']
    else:
        theme = current_theme_name()
    roots = [_state_dir() / 'current/theme/backgrounds']
    if theme:
        roots.append(_omarchy_config() / 'backgrounds' / theme)
    return roots


def _sorted_dir_files(dir_path, allowed_exts):
    files = []
    try:
        with os.scandir(dir_path) as it:
            for e in it:
                dot = e.name.rfind('.')
                if dot <= 0 or e.name[dot:].lower() not in allowed_exts:
                    continue
                try:
                    if e.is_file():
                        files.append((e.name, e.name[:dot], Path(e.path)))
                except OSError:
                    continue
    except OSError:
        return files
    files.sort(key=lambda t: t[0])
    return files


def _discover_images():
    roots = [*_theme_background_roots(), IMAGES_DIR]
    out = []
    seen = set()
    for root in roots:
        for _, stem, p in _sorted_dir_files(root, IMAGE_EXTS):
            try:
                real = os.path.realpath(p)
            except OSError:
                continue
            if real not in seen:
                seen.add(real)
                out.append({
                    'id': real,
                    'label': human_label(stem),
                    'path': real,
                    'kind': 'image',
                    'poster': real,
                    'media': '',
                    'applied': real,
                    'category': 'images',
                })
    return out


def _discover_videos():
    img_cache = _load_image_selector_cache()
    ambient_cache = _load_ambient_video_posters()
    out = []
    seen_real = set()
    seen_theme_stem = set()

    def add_video(p, stem, theme_root_key=None):
        try:
            real = os.path.realpath(p)
        except OSError:
            return
        if real in seen_real:
            return
        if theme_root_key is not None and (theme_root_key, stem) in seen_theme_stem:
            return
        seen_real.add(real)
        if theme_root_key is not None:
            seen_theme_stem.add((theme_root_key, stem))
        poster = resolve_video_poster(p, real_path=real, img_cache=img_cache, ambient_cache=ambient_cache)
        out.append({
            'id': real,
            'label': human_label(stem),
            'path': real,
            'source': 'video',
            'choice': real,
            'kind': 'video',
            'poster': poster,
            'media': real,
            'applied': real,
            'category': 'videos',
        })

    for troot in _theme_background_roots():
        if not troot.is_dir():
            continue
        try:
            rroot = os.path.realpath(troot)
        except OSError:
            continue
        top_media = _sorted_dir_files(troot, THEME_EXTS)
        still_stems = {
            stem for fname, stem, _ in top_media if fname[fname.rfind('.'):].lower() in IMAGE_EXTS
        }
        for _, stem, p in _sorted_dir_files(troot / 'loops', VIDEO_EXTS):
            add_video(p, stem, rroot)
        for fname, stem, p in top_media:
            if fname[fname.rfind('.'):].lower() in VIDEO_EXTS:
                add_video(p, stem, rroot)
        for _, stem, p in _sorted_dir_files(troot / 'intros', VIDEO_EXTS):
            # Exclude intros/* unless orphaned (no matching still and no loop/top-level video).
            if stem in still_stems or (rroot, stem) in seen_theme_stem:
                continue
            add_video(p, stem, rroot)

    for _, stem, p in _sorted_dir_files(VIDEOS_DIR, VIDEO_EXTS):
        add_video(p, stem)

    return out


def _partition_custom_scenes(catalog):
    """Partition non-catalog web/SVG/GL scenes disjointly into (parallax, gl_items, web_items)."""
    listed = {i['source'] for i in catalog}
    wanted = 'screensaver' if for_screensaver() else 'background'
    parallax = []
    gl_items = []
    web_items = []
    for source in source_ids():
        if source in listed or not is_web(source):
            continue
        conf = scene_settings(source)
        if wanted not in conf.get('placements', 'background').split():
            continue
        if is_gl_scene(source):
            item = _scene_item(source, 'gl', conf)
            item['category'] = 'animated'
            gl_items.append(item)
        elif is_parallax_scene(source):
            item = _scene_item(source, 'parallax', conf)
            item['category'] = 'parallax'
            parallax.append(item)
        elif is_shader_scene(source):
            # A fragment shader, drawn by omarchy-ambient-gl --shader: filed
            # with the web scenes, previewed as fast as the other native ones.
            item = _scene_item(source, 'gl', conf)
            item['category'] = 'web'
            web_items.append(item)
        else:
            item = _scene_item(source, 'web', conf)
            item['category'] = 'web'
            web_items.append(item)
    key = lambda i: (i['order'], i['label'])
    return sorted(parallax, key=key), sorted(gl_items, key=key), sorted(web_items, key=key)


def _discover_animated(catalog, gl_items):
    out = list(gl_items)
    for i in catalog:
        poster_name = i.get('poster', i['id'] + '.jpg')
        out.append({
            'id': i['id'],
            'label': i['label'],
            'source': i['source'],
            'choice': i.get('choice', ''),
            'kind': 'audio',
            'poster': str(POSTERS / poster_name),
            'media': '',
            'applied': i['id'],
            'category': 'animated',
        })
    return out


def _discover_amiga():
    out = []
    demos_root = DATA / 'amiga/demos'
    if demos_root.is_dir():
        js = _mod('json')
        for p in sorted(demos_root.glob('*/config.json')):
            try:
                title = js.loads(p.read_text()).get('title', p.parent.name)
            except (ValueError, OSError):
                continue
            demo_dir = p.parent
            dfiles = _dir_listing(demo_dir)[0]
            demo_poster = next(
                (
                    demo_dir / n
                    for n in ('preview.png', 'preview.jpg', 'poster.png', 'poster.jpg', 'preview.webp')
                    if n in dfiles
                ),
                '',
            )
            out.append({
                'id': demo_dir.name,
                'label': title,
                'source': 'amiga',
                'choice': demo_dir.name,
                'kind': 'amiga',
                'poster': str(demo_poster),
                'media': '',
                'applied': demo_dir.name,
                'category': 'amiga',
            })
    return out


def choices(category):
    with _ScanScope():
        if category == 'screensaver':
            catalog = _mod('json').loads(CATALOG.read_text())
            return catalog + web_scenes(catalog)
        if category == 'amiga':
            return _discover_amiga()
        if category == 'theme':
            theme_file = H / '.local/state/omarchy/current/theme.name'
            theme = theme_file.read_text().strip() if theme_file.exists() else ''
            roots = [
                H / '.local/state/omarchy/current/theme/backgrounds',
                H / '.config/omarchy/backgrounds' / theme,
                H / 'Wallpapers/Videos',
            ]
            out = []
            seen = set()
            for root in roots:
                for _, stem, p in _sorted_dir_files(root, THEME_EXTS):
                    key = os.path.realpath(p)
                    if key not in seen:
                        out.append({'id': key, 'label': stem, 'path': key})
                        seen.add(key)
            return out
        if category == 'images':
            return _discover_images()
        if category == 'videos':
            return _discover_videos()
        if category in ('parallax', 'animated', 'web'):
            catalog = _mod('json').loads(CATALOG.read_text())
            parallax, gl_items, web_items = _partition_custom_scenes(catalog)
            if category == 'parallax':
                return parallax
            if category == 'web':
                return web_items
            return _discover_animated(catalog, gl_items)
        if category == 'all':
            catalog = _mod('json').loads(CATALOG.read_text())
            parallax, gl_items, web_items = _partition_custom_scenes(catalog)
            return (
                _discover_images()
                + parallax
                + _discover_videos()
                + _discover_animated(catalog, gl_items)
                + web_items
                + _discover_amiga()
            )
        raise ValueError('unknown category')


def apply(category, item):
    if category == 'theme':
        path = Path(item['path'])
        if not path.is_file():
            raise ValueError('background no longer available')
        run(AMBIENT, 'set-background', path)
    elif category == 'images':
        path = Path(item['path'])
        if not path.is_file():
            raise ValueError('background no longer available')
        run(AMBIENT, 'set-background', path, env={**os.environ, 'OMARCHY_AMBIENT_NO_LOOP': '1'})
    elif category == 'videos':
        path = Path(item['path'])
        if not path.is_file():
            raise ValueError('background no longer available')
        run(AMBIENT, 'set-background', path)
    else:
        run(AMBIENT, 'start', item['source'], item.get('choice', ''))


# --------------------------------------------------------- Theme Indexer (<5 ms)

_HEX_COLOR_RE = re.compile(
    r'^(?:["\']\s*(?:0[xX]|#)?([0-9a-fA-F]{6}|[0-9a-fA-F]{3})\s*["\']|(?:0[xX]|#)([0-9a-fA-F]{6}|[0-9a-fA-F]{3}))(?:\s*#.*)?$'
)
_QUOTED_STR_RE = re.compile(r'^["\']([^"\']*)["\'](?:\s*#.*)?$')


_HEX_DIGITS = frozenset('0123456789abcdefABCDEF')


def _normalize_hex(raw):
    # Fast path for standard Omarchy `"#rrggbb"` / `'#rrggbb'` tokens.
    if (
        len(raw) == 9
        and raw[0] in ('"', "'")
        and raw[8] == raw[0]
        and raw[1] == '#'
        and _HEX_DIGITS.issuperset(raw[2:8])
    ):
        return '#' + raw[2:8].lower()
    m = _HEX_COLOR_RE.match(raw)
    if not m:
        return None
    h = (m.group(1) or m.group(2)).lower()
    if len(h) == 3:
        h = ''.join(ch * 2 for ch in h)
    return '#' + h


def _hex_luminance(hex_color):
    try:
        r = int(hex_color[1:3], 16)
        g = int(hex_color[3:5], 16)
        b = int(hex_color[5:7], 16)
        return (0.2126 * r + 0.7152 * g + 0.0722 * b) / 255.0
    except (ValueError, IndexError):
        return 0.0


def _parse_toml_flat(path):
    """Fast pure-Python parser for Omarchy colors.toml and alacritty.toml files."""
    data = {}
    section = ''
    try:
        text = path.read_text(encoding='utf-8', errors='replace')
    except OSError:
        return data
    for raw_line in text.splitlines():
        line = raw_line.strip()
        if not line or line.startswith('#'):
            continue
        if line.startswith('['):
            end = line.find(']')
            section = line[1:end].strip() if end != -1 else ''
            continue
        eq = line.find('=')
        if eq == -1:
            continue
        key = line[:eq].strip()
        if not key or key.startswith('#'):
            continue
        val = line[eq + 1 :].strip()
        full_key = f'{section}.{key}' if section else key
        hex_val = _normalize_hex(val)
        if hex_val is not None:
            data.setdefault(full_key, hex_val)
            if not section:
                data[key] = hex_val
        else:
            sm = _QUOTED_STR_RE.match(val)
            if sm:
                data[full_key] = sm.group(1).strip()
    return data


def _extract_theme_palette(theme_dirs):
    """Extract (mode, bg, fg, accent, sw1, sw2, sw3, sw4) from colors.toml or alacritty.toml."""
    tokens = {}
    visited = []
    for d in theme_dirs:
        if d is None:
            continue
        visited.append(d)
        tokens = _parse_toml_flat(d / 'colors.toml')
        if tokens:
            break
        tokens = _parse_toml_flat(d / 'alacritty.toml')
        if tokens:
            break

    def pick(*keys, default):
        for k in keys:
            v = tokens.get(k)
            if v and v.startswith('#') and len(v) == 7:
                return v
        return default

    bg = pick('background', 'colors.primary.background', 'color0', 'colors.normal.black', default='#1a1b26')
    fg = pick('foreground', 'colors.primary.foreground', 'color7', 'colors.normal.white', default='#c0caf5')
    accent = pick('accent', 'blue', 'color4', 'colors.normal.blue', 'cyan', 'color6', default=fg)
    sw1 = pick('red', 'color1', 'colors.normal.red', 'bright_red', 'color9', 'colors.bright.red', default=accent)
    sw2 = pick('green', 'color2', 'colors.normal.green', 'bright_green', 'color10', 'colors.bright.green', default=accent)
    sw3 = pick(
        'yellow', 'color3', 'colors.normal.yellow', 'orange',
        'bright_yellow', 'color11', 'colors.bright.yellow', default=accent,
    )
    sw4 = pick(
        'magenta', 'color5', 'colors.normal.magenta',
        'cyan', 'color6', 'colors.normal.cyan',
        'blue', 'color4', 'colors.normal.blue',
        'icon_mark', default=fg,
    )

    raw_mode = str(tokens.get('mode', '')).lower()
    if raw_mode in ('light', 'dark'):
        mode = raw_mode
    elif any((d / 'light.mode').exists() for d in visited):
        mode = 'light'
    else:
        mode = 'light' if _hex_luminance(bg) > 0.5 else 'dark'

    return mode, bg, fg, accent, sw1, sw2, sw3, sw4


def _device_tree_compatibles():
    sources = []
    if os.geteuid() != 0 and any(
        os.environ.get(k) for k in ('OMARCHY_PROC_ROOT', 'OMARCHY_SYS_ROOT', 'OMARCHY_IMAGE_ROOT')
    ):
        if os.environ.get('OMARCHY_PROC_ROOT'):
            sources.append(Path(os.environ['OMARCHY_PROC_ROOT']) / 'device-tree/compatible')
        if os.environ.get('OMARCHY_SYS_ROOT'):
            sources.append(Path(os.environ['OMARCHY_SYS_ROOT']) / 'firmware/devicetree/base/compatible')
    else:
        sources = [Path('/proc/device-tree/compatible'), Path('/sys/firmware/devicetree/base/compatible')]
    for src in sources:
        try:
            raw = src.read_bytes()
            return {s.decode('latin1').lower() for s in raw.split(b'\0') if s}
        except OSError:
            continue
    return set()


def _stock_theme_available(theme_dir, dt_compat):
    hw = theme_dir / 'hardware'
    if not hw.is_file():
        return True
    try:
        wanted = [line.strip().lower() for line in hw.read_text(errors='replace').splitlines() if line.strip()]
    except OSError:
        return False
    return any(w in dt_compat for w in wanted)


def _load_cached_theme_previews():
    pdir = _theme_selector_cache() / 'previews'
    previews = {}
    ext_rank = {ext: idx for idx, ext in enumerate(PREVIEW_IMAGE_EXTS + PREVIEW_VIDEO_EXTS)}
    try:
        with os.scandir(pdir) as it:
            for entry in it:
                dot = entry.name.rfind('.')
                if dot <= 0:
                    continue
                stem = entry.name[:dot]
                ext = entry.name[dot:].lower()
                rank = ext_rank.get(ext)
                if rank is None:
                    continue
                # Ignore dangling symlinks left behind by removed themes.
                if not os.path.exists(entry.path):
                    continue
                prev = previews.get(stem)
                if prev is None or rank < prev[0]:
                    previews[stem] = (rank, entry.path)
    except OSError:
        pass
    return {k: v[1] for k, v in previews.items()}


def _load_cached_theme_thumbs():
    """Scan ~/.cache/omarchy/ambient-selector/themes/*.jpg once -> {tid: (path, mtime_ns)}."""
    tdir = theme_thumbs_dir()
    thumbs = {}
    try:
        with os.scandir(tdir) as it:
            for entry in it:
                name = entry.name
                if name.startswith('.') or not name.endswith('.jpg'):
                    continue
                try:
                    if not entry.is_file():
                        continue
                    st = entry.stat()
                    if st.st_size > 0:
                        thumbs[name[:-4]] = (entry.path, st.st_mtime_ns)
                except OSError:
                    continue
    except OSError:
        pass
    return thumbs


def _find_theme_preview(theme_dir):
    if not theme_dir:
        return ''
    try:
        by_lower = {}
        has_bg_dir = False
        with os.scandir(theme_dir) as it:
            for e in it:
                try:
                    if e.is_file():
                        by_lower[e.name.lower()] = e.path
                    elif e.name == 'backgrounds' and e.is_dir():
                        has_bg_dir = True
                except OSError:
                    continue
    except OSError:
        return ''
    for ext in PREVIEW_IMAGE_EXTS + PREVIEW_VIDEO_EXTS:
        hit = by_lower.get('preview' + ext)
        if hit:
            return hit
    if has_bg_dir:
        try:
            bg_files = sorted(e.path for e in os.scandir(theme_dir / 'backgrounds') if e.is_file())
        except OSError:
            bg_files = []
        for ext in ('.jpg', '.jpeg', '.png', '.gif', '.bmp', '.webp', '.avif') + PREVIEW_VIDEO_EXTS:
            for fpath in bg_files:
                if fpath.lower().endswith(ext):
                    return fpath
    return ''


def list_themes(use_thumbs=True):
    """Pure-Python <5 ms Theme indexer across user and stock Omarchy themes."""
    udir = _user_themes_dir()
    sdir = _system_themes_dir()
    dt_compat = None

    user_all = set()
    user_real_dirs = set()
    try:
        with os.scandir(udir) as it:
            for entry in it:
                if entry.name.startswith('.'):
                    continue
                try:
                    if entry.is_dir(follow_symlinks=True):
                        user_all.add(entry.name)
                        if not entry.is_symlink():
                            user_real_dirs.add(entry.name)
                except OSError:
                    continue
    except OSError:
        pass

    stock_all = set()
    stock_offered = set()
    try:
        with os.scandir(sdir) as it:
            for entry in it:
                if entry.name.startswith('.'):
                    continue
                try:
                    if not entry.is_dir(follow_symlinks=True):
                        continue
                except OSError:
                    continue
                stock_all.add(entry.name)
                tpath = Path(entry.path)
                if (tpath / 'hardware').is_file():
                    if dt_compat is None:
                        dt_compat = _device_tree_compatibles()
                    if not _stock_theme_available(tpath, dt_compat):
                        continue
                stock_offered.add(entry.name)
    except OSError:
        pass

    all_ids = sorted(user_all | stock_offered)
    active_name = current_theme_name()
    cached_previews = _load_cached_theme_previews()
    cached_thumbs = _load_cached_theme_thumbs() if use_thumbs else {}
    out = []

    for tid in all_ids:
        u_tdir = (udir / tid) if tid in user_all else None
        s_tdir = (sdir / tid) if tid in stock_all else None
        preview = cached_previews.get(tid, '')
        if not preview:
            preview = _find_theme_preview(u_tdir) or _find_theme_preview(s_tdir)
        if preview and preview.lower().endswith(PREVIEW_VIDEO_EXTS):
            poster = resolve_video_poster(preview)
            if poster:
                preview = poster
        if use_thumbs and preview:
            thumb = cached_thumbs.get(tid)
            if thumb is not None:
                try:
                    if thumb[1] >= os.stat(preview).st_mtime_ns:
                        preview = thumb[0]
                except OSError:
                    pass
        mode, bg, fg, accent, sw1, sw2, sw3, sw4 = _extract_theme_palette([u_tdir, s_tdir])
        deletable = (tid in user_real_dirs) and (tid not in stock_all)
        out.append({
            'id': tid,
            'label': human_label(tid),
            'preview': preview,
            'active': tid == active_name,
            'deletable': deletable,
            'mode': mode,
            'bg': bg,
            'fg': fg,
            'accent': accent,
            'sw1': sw1,
            'sw2': sw2,
            'sw3': sw3,
            'sw4': sw4,
        })
    return out


def format_themes_tsv(themes=None):
    if themes is None:
        themes = list_themes()
    lines = []
    for t in themes:
        lines.append('\t'.join([
            clean_tsv(t['id']),
            clean_tsv(t['label']),
            clean_tsv(t['preview']),
            '1' if t['active'] else '0',
            '1' if t['deletable'] else '0',
            clean_tsv(t['mode']),
            clean_tsv(t['bg']),
            clean_tsv(t['fg']),
            clean_tsv(t['accent']),
            clean_tsv(t['sw1']),
            clean_tsv(t['sw2']),
            clean_tsv(t['sw3']),
            clean_tsv(t['sw4']),
        ]))
    return '\n'.join(lines)


def apply_theme(name):
    themes = list_themes()
    hit = next((t for t in themes if t['id'] == name), None)
    if hit is None:
        lowered = name.strip().lower()
        hit = next((t for t in themes if t['label'].lower() == lowered), None)
    if hit is None:
        raise ValueError(f'unknown theme: {name}')
    # A theme switch must always apply the new theme's background: stop any
    # live Ambient scene/video before omarchy-theme-set swaps the theme.
    if (_state_dir() / 'ambient').exists():
        try:
            _mod('subprocess').run([AMBIENT, 'stop'], stdout=_mod('subprocess').DEVNULL, stderr=_mod('subprocess').DEVNULL, check=False)
        except OSError:
            pass
    run('omarchy-theme-set', hit['id'])


def delete_theme(name):
    if not name or name.startswith('.') or '/' in name or '\\' in name:
        raise ValueError(f'invalid theme: {name}')
    themes = list_themes()
    hit = next((t for t in themes if t['id'] == name), None)
    if hit is None:
        lowered = name.strip().lower()
        hit = next((t for t in themes if t['label'].lower() == lowered), None)
    if hit is None:
        raise ValueError(f'unknown theme: {name}')
    if not hit['deletable']:
        raise ValueError(f"theme '{hit['id']}' comes with Omarchy or is linked and cannot be removed")
    tid = hit['id']
    pdir = _theme_selector_cache() / 'previews'
    if pdir.is_dir():
        try:
            with os.scandir(pdir) as it:
                for entry in it:
                    dot = entry.name.rfind('.')
                    if dot > 0 and entry.name[:dot] == tid:
                        Path(entry.path).unlink(missing_ok=True)
        except OSError:
            pass
    theme_thumb_cache_path(tid).unlink(missing_ok=True)
    (CACHE / 'snapshot-themes.tsv').unlink(missing_ok=True)
    run('omarchy-theme-remove', tid)


# ----------------------------------------------------- Tuning & Active State

def resolution_conf(source):
    return CONFIG / (source + '.conf')


def conf_key(line):
    """The key of a key=value line, None for any other line."""
    return line.split('=', 1)[0].strip() if '=' in line else None


def conf_value(source, key):
    if _SCAN_CTX is not None:
        cfiles = _dir_listing(CONFIG)[0]
        if f'{source}.conf' not in cfiles:
            return ''
        lines = _SCAN_CTX['raw_conf_lines'].get(source)
        if lines is None:
            path = resolution_conf(source)
            try:
                lines = path.read_text().splitlines()
            except OSError:
                lines = []
            _SCAN_CTX['raw_conf_lines'][source] = lines
    else:
        path = resolution_conf(source)
        lines = path.read_text().splitlines() if path.exists() else []
    values = [l.split('=', 1)[1].strip() for l in lines if conf_key(l) == key]
    return values[-1] if values else ''


def set_conf_value(source, key, value):
    # The key itself, never one that only starts with it: fps is not fps_max.
    path = resolution_conf(source)
    lines = path.read_text().splitlines() if path.exists() else []
    lines = [l for l in lines if conf_key(l) != key]
    if value:
        lines.append(f'{key}={value}')
    if lines:
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text('\n'.join(lines) + '\n')
    else:
        path.unlink(missing_ok=True)


def resolution_steps(source):
    value = conf_value(source, 'resolution')
    try:
        return int(value.removeprefix('auto')) if value.startswith('auto') else 0
    except ValueError:
        return 0


def set_resolution_steps(source, steps):
    set_conf_value(source, 'resolution', f'auto{steps:+d}' if steps else '')


def parse_fps(value):
    if value == 'auto':
        return AUTO_FPS
    return int(value) if value.isdigit() and MIN_FPS <= int(value) <= MAX_FPS else None


def source_file(source, name):
    """A file of the source omarchy-ambient runs: the user's copy first, as it does."""
    where = locate(source)
    if where and not where[1]:
        return where[0] / name
    return CONFIG / 'sources' / source / name


def default_fps(source):
    value = scene_settings(source, user=False).get('fps')
    fps = parse_fps(value) if value is not None else None
    return MIN_FPS if fps is None else fps


def fps_limit(source):
    fps = parse_fps(conf_value(source, 'fps'))
    return default_fps(source) if fps is None else fps


def set_fps_limit(source, fps):
    value = '' if fps == default_fps(source) else ('auto' if fps == AUTO_FPS else str(fps))
    set_conf_value(source, 'fps', value)


def scene_name(source):
    """The name the renderer keeps what it learned under, from the source's run script."""
    if _SCAN_CTX is not None and source in _SCAN_CTX['scene_name']:
        return _SCAN_CTX['scene_name'][source]
    where = locate(source)
    if where and not where[1]:
        dfiles = _dir_listing(where[0])[0]
        path = (where[0] / 'run') if 'run' in dfiles else None
    else:
        cdir = CONFIG / 'sources' / source
        path = (cdir / 'run') if 'run' in _dir_listing(cdir)[0] else None
    try:
        words = path.read_text().split() if path is not None else []
    except OSError:
        words = []
    res = None
    if '--neon-scene' in words[:-1]:
        res = words[words.index('--neon-scene') + 1]
    else:
        for kind in ('eye', 'matrix', 'tunnel'):
            if f'--interactive-{kind}' in words:
                res = f'interactive-{kind}'
                break
    if _SCAN_CTX is not None:
        _SCAN_CTX['scene_name'][source] = res
    return res


# The renderer uses at most two learned density steps, even from older files.
MAX_LEARNED_DENSITY = 2


def learned(source):
    """The limit and grid density the renderer settled on for this scene here, 0 when unknown."""
    if is_web(source):
        # An HTML scene learns its frame rate under auto; its scale it keeps to itself.
        wname = f'{source}.json'
        if _SCAN_CTX is not None and wname not in _dir_listing(WEB_CACHE)[0]:
            return [0, 0]
        try:
            fps = int(_mod('json').loads((WEB_CACHE / wname).read_text()).get('fps', 0))
        except (OSError, ValueError, TypeError, AttributeError):
            fps = 0
        return [max(0, fps), 0]
    lfiles = _dir_listing(LAYER_CACHE)[0] if _SCAN_CTX is not None else None
    if lfiles is not None:
        has_lrn = _SCAN_CTX.get('has_layer_learned')
        if has_lrn is None:
            has_lrn = any(n.startswith(('fps-', 'density-')) for n in lfiles)
            _SCAN_CTX['has_layer_learned'] = has_lrn
        if not has_lrn:
            return [0, 0]
    scene = scene_name(source)
    if not scene:
        return [0, 0]
    values = []
    for kind in ('fps', 'density'):
        fname = f'{kind}-{scene}'
        if lfiles is not None and fname not in lfiles:
            values.append(0)
            continue
        try:
            values.append(int(float((LAYER_CACHE / fname).read_text().strip())))
        except (OSError, ValueError):
            values.append(0)
    values[1] = max(0, min(values[1], MAX_LEARNED_DENSITY))
    return values


def catalog_item(item_id):
    item = next((i for i in choices('screensaver') if i['id'] == item_id), None)
    if item is None:
        raise ValueError('unknown ASCII effect')
    return item


def remember_for_undo(source):
    js = _mod('json')
    undo = (
        js.loads(RESOLUTION_UNDO.read_text())
        if RESOLUTION_UNDO.exists()
        else {'status': capture(AMBIENT, 'status'), 'confs': {}}
    )
    if source not in undo['confs']:
        path = resolution_conf(source)
        undo['confs'][source] = path.read_text() if path.exists() else None
    CACHE.mkdir(parents=True, exist_ok=True)
    RESOLUTION_UNDO.write_text(js.dumps(undo))


def store_tuning(item, steps, fps):
    set_resolution_steps(item['source'], max(-MAX_RESOLUTION_STEPS, min(MAX_RESOLUTION_STEPS, steps)))
    set_fps_limit(item['source'], AUTO_FPS if fps == AUTO_FPS else max(MIN_FPS, min(MAX_FPS, fps)))


def tune(item, steps, fps):
    remember_for_undo(item['source'])
    store_tuning(item, steps, fps)
    if not for_screensaver():
        apply('screensaver', item)


def revert_tuning():
    if not RESOLUTION_UNDO.exists():
        return
    undo = _mod('json').loads(RESOLUTION_UNDO.read_text())
    RESOLUTION_UNDO.unlink()
    for source, text in undo['confs'].items():
        path = resolution_conf(source)
        if text is None:
            path.unlink(missing_ok=True)
        else:
            path.write_text(text)
    if for_screensaver():
        return
    state = undo['status'].split(maxsplit=1)
    if not state or state[0] == 'none':
        run(AMBIENT, 'stop')
    else:
        run(AMBIENT, 'start', state[0], state[1] if len(state) > 1 else '')


def toggle_fps_counter():
    if FPS_COUNTER.exists():
        FPS_COUNTER.unlink()
    else:
        FPS_COUNTER.parent.mkdir(parents=True, exist_ok=True)
        FPS_COUNTER.touch()


def energy_saver_enabled():
    path = CONFIG / 'energy-saver'
    try:
        return path.read_text().strip().lower() not in ('off', '0', 'false', 'no')
    except OSError:
        return True


def set_energy_saver(mode='toggle'):
    run(AMBIENT, 'energy-saver', mode)


def active_category():
    source = capture(AMBIENT, 'status').split(maxsplit=1)
    source = source[0] if source else 'none'
    if source == 'amiga':
        return 'amiga'
    if source in {'screensaver', 'ttfx', *(i['source'] for i in choices('screensaver'))}:
        return 'background'
    return 'theme'


def current_tab():
    """Return active category tab name: images|parallax|videos|animated|web|amiga."""
    with _ScanScope():
        if for_screensaver():
            source = capture(AMBIENT, 'screensaver', '--get').strip()
            if not source or source in ('text', 'ttfx', 'screensaver', 'amiga'):
                return 'animated'
            if is_gl_scene(source):
                return 'animated'
            if is_parallax_scene(source):
                return 'parallax'
            if is_web(source):
                return 'web'
            return 'animated'

        state = capture(AMBIENT, 'status').split(maxsplit=1)
        source = state[0] if state else 'none'
        if source == 'video':
            return 'videos'
        if source == 'amiga':
            return 'amiga'
        if source in ('screensaver', 'ttfx'):
            return 'animated'
        if source and source != 'none':
            catalog_sources = {i['source'] for i in _mod('json').loads(CATALOG.read_text())}
            if source in catalog_sources or is_gl_scene(source):
                return 'animated'
            if is_parallax_scene(source):
                return 'parallax'
            if is_web(source):
                return 'web'
            return 'animated'

        cur_bg = _state_dir() / 'current/background'
        if cur_bg.exists():
            try:
                if cur_bg.resolve().suffix.lower() in VIDEO_EXTS:
                    return 'videos'
            except OSError:
                pass
        return 'images'


def current_choice_value():
    if for_screensaver():
        sc = capture(AMBIENT, 'screensaver', '--get')
        if sc in ('ttfx', 'screensaver'):
            ch = conf_lines(CONFIG / 'screensaver.conf').get('choice', '')
            if ch.startswith('fx:'):
                return ch[3:]
        return sc
    state = capture(AMBIENT, 'status').split(maxsplit=1)
    source = state[0] if state else 'none'
    choice = state[1].strip() if len(state) > 1 else ''
    if choice.startswith('fx:'):
        return choice[3:]
    if source == 'video' and choice:
        try:
            return str(Path(choice).resolve()) if Path(choice).exists() else choice
        except OSError:
            return choice
    if source == 'amiga' and choice:
        return choice
    if source in ('', 'none'):
        cur_bg = _state_dir() / 'current/background'
        if cur_bg.exists():
            try:
                return str(cur_bg.resolve())
            except OSError:
                pass
        return 'none'
    return source


def for_screensaver():
    return TARGET.exists()


def format_preview_list_11(category):
    with _ScanScope():
        tuning_cache = {}

        def tuning_fields(source):
            if not source:
                return ['0', '0', '0', '0']
            if source not in tuning_cache:
                lrn = learned(source)
                tuning_cache[source] = [
                    str(resolution_steps(source)),
                    str(fps_limit(source)),
                    str(lrn[0]),
                    str(lrn[1]),
                ]
            return tuning_cache[source]

        tunable_kinds = {'parallax', 'gl', 'audio', 'web'}
        lines = []
        for item in choices(category):
            kind = item['kind']
            tfields = tuning_fields(item.get('source')) if kind in tunable_kinds else ['0', '0', '0', '0']
            raw_applied = clean_tsv(item.get('applied', item['id']))
            applied_col = '' if raw_applied.lower() in ('1', 'true', 'yes', 'on') else raw_applied
            cols = [
                clean_tsv(kind),
                clean_tsv(item['id']),
                clean_tsv(item['label']),
                clean_tsv(item.get('poster', '')),
                clean_tsv(item.get('media', '')),
                applied_col,
                *tfields,
                clean_tsv(item.get('category', category)),
            ]
            lines.append('\t'.join(cols))
        return '\n'.join(lines)


def apply_category_item(category, item_id, tuning=None):
    RESOLUTION_UNDO.unlink(missing_ok=True)
    if category in ('images', 'image'):
        apply('images', {'path': item_id})
        return
    if category in ('videos', 'video'):
        apply('videos', {'path': item_id})
        return
    if category not in ('parallax', 'animated', 'web', 'amiga', 'all'):
        raise ValueError(f'unknown category: {category}')
    item = next((i for i in choices(category) if i['id'] == item_id), None)
    if item is None:
        raise ValueError(f'unknown {category} item: {item_id}')
    kind = item['kind']
    if kind == 'image':
        apply('images', {'path': item['id']})
        return
    if kind == 'video':
        apply('videos', {'path': item['id']})
        return
    if tuning is not None and kind in ('gl', 'audio', 'parallax', 'web'):
        store_tuning(item, tuning[0], tuning[1])
    if for_screensaver():
        TARGET.unlink(missing_ok=True)
        run(AMBIENT, 'screensaver', '--set', item['source'], item.get('choice', ''))
    else:
        apply('screensaver', item)


# ----------------------------------------- Tier 2 Async Poster Cache & Snapshots

def mem_total_kb():
    try:
        for line in MEMINFO_PATH.read_text().splitlines():
            parts = line.split()
            if len(parts) >= 2 and parts[0] == 'MemTotal:' and parts[1].isdigit():
                return int(parts[1])
    except OSError:
        pass
    return 0


def poster_worker_concurrency():
    return 1 if mem_total_kb() <= 2621440 else 2


def _extract_single_video_poster(video_id):
    import shutil, threading

    try:
        dest = video_poster_cache_path(video_id)
    except OSError:
        return video_id, ''
    if dest.is_file() and dest.stat().st_size > 0:
        return video_id, str(dest)
    failed = dest.with_name(dest.name + '.failed')
    if failed.exists():
        return video_id, ''
    dest.parent.mkdir(parents=True, exist_ok=True)
    tmp = dest.with_name(f'.{dest.stem}.{os.getpid()}.{threading.get_ident()}.jpg')

    thumb_bin = shutil.which('ffmpegthumbnailer')
    ffmpeg_bin = shutil.which('ffmpeg') if not thumb_bin else None
    if not thumb_bin and not ffmpeg_bin:
        return video_id, ''

    sp = _mod('subprocess')
    timed_out = False
    try:
        if thumb_bin:
            sp.run(
                [thumb_bin, '-i', video_id, '-o', str(tmp), '-s', '768', '-q', '8'],
                stdout=sp.DEVNULL,
                stderr=sp.DEVNULL,
                timeout=15,
                check=False,
            )
        else:
            for seek in ('0.5', '0'):
                sp.run(
                    [
                        ffmpeg_bin, '-hide_banner', '-loglevel', 'error', '-y', '-threads', '1',
                        '-ss', seek, '-i', video_id, '-frames:v', '1',
                        '-vf', "scale='min(768,iw)':-2", '-q:v', '5', str(tmp),
                    ],
                    stdout=sp.DEVNULL,
                    stderr=sp.DEVNULL,
                    timeout=15,
                    check=False,
                )
                if tmp.is_file() and tmp.stat().st_size > 0:
                    break
        if tmp.is_file() and tmp.stat().st_size > 0:
            os.replace(tmp, dest)
            return video_id, str(dest)
    except sp.TimeoutExpired:
        timed_out = True
    except OSError:
        pass
    tmp.unlink(missing_ok=True)
    if not timed_out:
        try:
            failed.touch()
        except OSError:
            pass
    return video_id, ''


THEME_THUMB_W = 768
THEME_THUMB_H = 432
THEME_THUMB_HIDPI_W = 1536
THEME_THUMB_HIDPI_H = 864
THEME_THUMB_QUALITY = 84
THEME_THUMB_HIDPI_QUALITY = 88


def _theme_thumb_spec():
    """Return (w, h, pil_quality, ffmpeg_q) for cached theme JPEG thumbnails:
    1536x864 on >2.5 GiB machines (crisp 2x Retina hero/tiles on M2 Pro),
    768x432 on <=2.5 GiB machines (fast decode on 1.8 GiB mini)."""
    kb = mem_total_kb()
    if kb > 0 and kb <= 2621440:
        return THEME_THUMB_W, THEME_THUMB_H, THEME_THUMB_QUALITY, '5'
    return THEME_THUMB_HIDPI_W, THEME_THUMB_HIDPI_H, THEME_THUMB_HIDPI_QUALITY, '3'


def _load_pil_image():
    try:
        from PIL import Image
        return Image
    except ImportError:
        return None


def _generate_single_theme_thumb(item, pil_image=None, ffmpeg_bin=None):
    import shutil, threading

    tid, src, src_mtime_ns, dest = item
    try:
        dest_st = dest.stat()
        if dest_st.st_size > 0 and dest_st.st_mtime_ns >= src_mtime_ns:
            return tid, ''
    except OSError:
        pass

    tw, th, tq, ffq = _theme_thumb_spec()
    dest.parent.mkdir(parents=True, exist_ok=True)
    tmp = dest.with_name(f'.{dest.name}.{os.getpid()}.{threading.get_ident()}.tmp')

    wrote_pil = False
    if pil_image is not None and not str(src).lower().endswith(PREVIEW_VIDEO_EXTS):
        try:
            with pil_image.open(src) as im:
                im.load()
                if im.mode in ('RGBA', 'LA') or (im.mode == 'P' and 'transparency' in im.info):
                    rgba = im.convert('RGBA')
                    bg = pil_image.new('RGB', rgba.size, (26, 27, 38))
                    bg.paste(rgba, mask=rgba.split()[3])
                    im = bg
                elif im.mode != 'RGB':
                    im = im.convert('RGB')
                w, h = im.size
                if w > 0 and h > 0:
                    target_ratio = tw / th
                    cur_ratio = w / h
                    if abs(cur_ratio - target_ratio) > 0.01:
                        if cur_ratio > target_ratio:
                            new_w = max(1, int(round(h * target_ratio)))
                            left = (w - new_w) // 2
                            im = im.crop((left, 0, left + new_w, h))
                        else:
                            new_h = max(1, int(round(w / target_ratio)))
                            top = (h - new_h) // 2
                            im = im.crop((0, top, w, top + new_h))
                    resample = getattr(getattr(pil_image, 'Resampling', pil_image), 'LANCZOS', 1)
                    try:
                        im = im.resize((tw, th), resample=resample, reducing_gap=2.0)
                    except TypeError:
                        im = im.resize((tw, th), resample=resample)
                    im.save(str(tmp), format='JPEG', quality=tq, optimize=True)
                    wrote_pil = True
        except Exception:
            tmp.unlink(missing_ok=True)

    if not wrote_pil:
        if ffmpeg_bin is None:
            ffmpeg_bin = shutil.which('ffmpeg')
        if ffmpeg_bin:
            sp = _mod('subprocess')
            vf = (
                f'scale={tw}:{th}:force_original_aspect_ratio=increase,'
                f'crop={tw}:{th}:exact=1,format=yuvj420p'
            )
            try:
                sp.run(
                    [
                        ffmpeg_bin, '-hide_banner', '-loglevel', 'error', '-y', '-threads', '1',
                        '-i', str(src), '-frames:v', '1', '-vf', vf,
                        '-f', 'image2', '-c:v', 'mjpeg', '-q:v', ffq, str(tmp),
                    ],
                    stdout=sp.DEVNULL,
                    stderr=sp.DEVNULL,
                    timeout=15,
                    check=False,
                )
            except (sp.TimeoutExpired, OSError):
                pass

    try:
        if tmp.is_file():
            st = tmp.stat()
            if st.st_size > 0:
                if st.st_mtime_ns < src_mtime_ns:
                    os.utime(tmp, ns=(src_mtime_ns, src_mtime_ns))
                os.replace(tmp, dest)
                return tid, str(dest)
    except OSError:
        pass
    tmp.unlink(missing_ok=True)
    return tid, ''


def cache_theme_thumbs(emit=True):
    """Generate missing/stale 400x225 JPEG theme thumbnails in ~/.cache/omarchy/ambient-selector/themes/."""
    tdir = theme_thumbs_dir()
    existing = _load_cached_theme_thumbs()
    pending = []
    for t in list_themes(use_thumbs=False):
        tid = t['id']
        src = t['preview']
        if not src:
            continue
        try:
            src_st = os.stat(src)
        except OSError:
            continue
        cur = existing.get(tid)
        if cur is not None and cur[1] >= src_st.st_mtime_ns:
            continue
        pending.append((tid, src, src_st.st_mtime_ns, tdir / f'{tid}.jpg'))
    if not pending:
        return 0

    try:
        os.nice(19)
    except OSError:
        pass

    pil_image = _load_pil_image()
    generated = 0
    if pil_image is not None:
        for item in pending:
            tid, thumb = _generate_single_theme_thumb(item, pil_image=pil_image)
            if thumb:
                generated += 1
                if emit:
                    print(f'{tid}\t{thumb}', flush=True)
    else:
        import shutil

        ffmpeg_bin = shutil.which('ffmpeg')
        if not ffmpeg_bin:
            return 0
        workers = poster_worker_concurrency()
        if workers <= 1 or len(pending) == 1:
            for item in pending:
                tid, thumb = _generate_single_theme_thumb(item, ffmpeg_bin=ffmpeg_bin)
                if thumb:
                    generated += 1
                    if emit:
                        print(f'{tid}\t{thumb}', flush=True)
        else:
            from concurrent.futures import ThreadPoolExecutor, as_completed

            with ThreadPoolExecutor(max_workers=workers) as pool:
                futures = [pool.submit(_generate_single_theme_thumb, item, None, ffmpeg_bin) for item in pending]
                for fut in as_completed(futures):
                    tid, thumb = fut.result()
                    if thumb:
                        generated += 1
                        if emit:
                            print(f'{tid}\t{thumb}', flush=True)

    if generated > 0 and emit and (CACHE / 'snapshot-themes.tsv').is_file():
        th_tsv = format_themes_tsv()
        _atomic_write_text(CACHE / 'snapshot-themes.tsv', (th_tsv + '\n') if th_tsv else '')
    return generated


def cache_video_posters():
    try:
        os.nice(19)
    except OSError:
        pass
    pending = [i['id'] for i in choices('videos') if not i.get('poster')]
    if not pending:
        return
    workers = poster_worker_concurrency()
    if workers <= 1 or len(pending) == 1:
        for vid in pending:
            _, poster = _extract_single_video_poster(vid)
            if poster:
                print(f'{vid}\t{poster}', flush=True)
        return
    from concurrent.futures import ThreadPoolExecutor, as_completed

    with ThreadPoolExecutor(max_workers=workers) as pool:
        futures = [pool.submit(_extract_single_video_poster, vid) for vid in pending]
        for fut in as_completed(futures):
            vid, poster = fut.result()
            if poster:
                print(f'{vid}\t{poster}', flush=True)


def cache_posters():
    cache_theme_thumbs(emit=True)
    cache_video_posters()


_ATOMIC_SEQ = 0


def _atomic_write_text(dest, content):
    global _ATOMIC_SEQ
    _ATOMIC_SEQ += 1
    dest.parent.mkdir(parents=True, exist_ok=True)
    tmp = dest.with_name(f'.{dest.name}.{os.getpid()}.{_ATOMIC_SEQ}.tmp')
    fd = os.open(str(tmp), os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    try:
        with os.fdopen(fd, 'w', encoding='utf-8') as f:
            f.write(content)
        os.replace(tmp, dest)
    except BaseException:
        try:
            os.unlink(tmp)
        except OSError:
            pass
        raise


def warm_cache():
    cache_theme_thumbs(emit=False)
    bg_tsv = format_preview_list_11('all')
    th_tsv = format_themes_tsv()
    _atomic_write_text(CACHE / 'snapshot-backgrounds.tsv', (bg_tsv + '\n') if bg_tsv else '')
    _atomic_write_text(CACHE / 'snapshot-themes.tsv', (th_tsv + '\n') if th_tsv else '')


# ------------------------------------------------------------------ CLI Main

def main(args):
    if args in (['--preview-list'], ['--preview-list', '--tuning']):
        with _ScanScope():
            with_tuning = '--tuning' in args
            tuning_cache = {}

            def tuning_fields(source):
                if source not in tuning_cache:
                    lrn = learned(source)
                    tuning_cache[source] = [
                        str(resolution_steps(source)),
                        str(fps_limit(source)),
                        str(lrn[0]),
                        str(lrn[1]),
                    ]
                return tuning_cache[source]

            for i in choices('screensaver'):
                cols = (
                    ['web', i['id'], i['label'], i['poster'], i['media'], i['id']]
                    if i.get('kind') == 'web'
                    else ['audio', i['id'], i['label'], str(POSTERS / i.get('poster', i['id'] + '.jpg')), '', i['id']]
                )
                if with_tuning:
                    cols.extend(tuning_fields(i['source']))
                print('\t'.join(cols))
        return

    if args and args[0] == '--preview-list':
        rest = [a for a in args[1:] if a != '--tuning']
        if len(rest) != 1 or rest[0] not in ('all', *BG_CATEGORIES):
            raise ValueError('usage: omarchy-ambient-select --preview-list [all|images|parallax|videos|animated|web|amiga] [--tuning]')
        tsv = format_preview_list_11(rest[0])
        if tsv:
            print(tsv)
        return

    if args in (['--list-themes'], ['--list-themes', '--tsv']):
        if '--tsv' in args:
            tsv = format_themes_tsv()
            if tsv:
                print(tsv)
        else:
            print(_mod('json').dumps(list_themes(), ensure_ascii=False, indent=2))
        return

    if len(args) in (3, 5) and args[0] == '--apply':
        tuning = (int(args[3]), int(args[4])) if len(args) == 5 else None
        apply_category_item(args[1], args[2], tuning=tuning)
        return

    if len(args) == 2 and args[0] == '--apply-theme':
        apply_theme(args[1])
        return

    if len(args) == 2 and args[0] == '--delete-theme':
        delete_theme(args[1])
        return

    if len(args) in (4, 5) and args[0] == '--preview-web':
        # The carousel's live preview of an HTML, SVG or shader scene:
        # <id> <output> <x,y,w,h> [skew]. omarchy-ambient picks what draws it:
        # for a fragment shader, omarchy-ambient-gl --shader <file> --preview.
        os.execvp(AMBIENT, [AMBIENT, 'preview', *args[1:]])
        return

    if len(args) in (4, 5) and args[0] == '--preview-video':
        # The carousel's live preview of a video clip: <media_path> <output> <x,y,w,h> [skew].
        media_path, output, rect = args[1], args[2], args[3]
        skew = args[4] if len(args) == 5 else '0'
        os.execvp(AMBIENT, [AMBIENT, 'preview', 'video', output, rect, skew, media_path])
        return

    if args == ['--restore']:
        os.execvp(AMBIENT, [AMBIENT, 'restore'])
        return
    if args == ['--preview-daemon']:
        daemon = Path(__file__).resolve().with_name('run-preview.py')
        os.execv(sys.executable, [sys.executable, str(daemon)])
    if args == ['--current-choice']:
        print(current_choice_value())
        return
    if args == ['--current-tab']:
        print(current_tab())
        return
    if args == ['--cache-posters']:
        cache_posters()
        return
    if args == ['--cache-posters', 'videos']:
        cache_video_posters()
        return
    if args in (['--cache-theme-thumbs'], ['--cache-posters', 'themes']):
        cache_theme_thumbs(emit=True)
        return
    if args == ['--warm-cache']:
        warm_cache()
        return
    if len(args) == 2 and args[0] == '--tune-get':
        source = catalog_item(args[1])['source']
        print(resolution_steps(source), fps_limit(source), *learned(source))
        return
    if len(args) == 4 and args[0] == '--tune':
        tune(catalog_item(args[1]), int(args[2]), int(args[3]))
        return
    if args == ['--fps-counter']:
        toggle_fps_counter()
        return
    if args == ['--fps-counter-get']:
        print('1' if FPS_COUNTER.exists() else '0')
        return
    if len(args) in (1, 2) and args[0] == '--energy-saver':
        set_energy_saver(args[1] if len(args) == 2 else 'toggle')
        return
    if args == ['--energy-saver-get']:
        print('1' if energy_saver_enabled() else '0')
        return
    if args == ['--tune-revert']:
        revert_tuning()
        return
    if len(args) in (2, 4) and args[0] == '--apply-ascii':
        item = catalog_item(args[1])
        RESOLUTION_UNDO.unlink(missing_ok=True)
        if len(args) == 4:
            store_tuning(item, int(args[2]), int(args[3]))
        if for_screensaver():
            TARGET.unlink(missing_ok=True)
            run(AMBIENT, 'screensaver', '--set', item['source'], item.get('choice', ''))
        else:
            apply('screensaver', item)
        return
    if args == ['--picking-for']:
        print('screensaver' if for_screensaver() else 'background')
        return
    if args == ['--current-category']:
        print(active_category())
        return
    if args == ['current']:
        args = [active_category()]
    if len(args) == 2 and args[0] == '--list':
        print(_mod('json').dumps(choices(args[1]), ensure_ascii=False, indent=2))
        return
    if len(args) != 1 or args[0] not in ('background', 'backgrounds', 'screensaver', 'saver', 'theme', 'themes', 'amiga', 'random'):
        raise ValueError('usage: omarchy-ambient-select background|screensaver|theme|themes|amiga|random|current')
    category = {'saver': 'screensaver'}.get(args[0], args[0])
    if category == 'themes':
        open_carousel('toggleThemes')
        return
    if category == 'backgrounds':
        CACHE.mkdir(parents=True, exist_ok=True)
        RESOLUTION_UNDO.unlink(missing_ok=True)
        TARGET.unlink(missing_ok=True)
        open_carousel('toggleBackgrounds')
        return
    if category == 'random':
        available = {k: choices(k) for k in ('theme', 'screensaver', 'amiga')}
        available = {k: v for k, v in available.items() if v}
        if not available:
            raise ValueError('no backgrounds available')
        rng = _mod('random').SystemRandom()
        category = rng.choice(list(available))
        item = rng.choice(available[category])
        apply(category, item)
        _mod('subprocess').run(
            ['notify-send', '-a', 'omarchy-ambient', 'Random background', category.title() + ': ' + item['label']],
            check=False,
        )
    elif category == 'theme':
        picked = capture('omarchy-theme-bg-switcher')
        if picked:
            apply(category, {'path': picked})
    elif category == 'amiga':
        run(AMBIENT, 'start', 'amiga')
    else:
        CACHE.mkdir(parents=True, exist_ok=True)
        RESOLUTION_UNDO.unlink(missing_ok=True)
        if category == 'screensaver':
            TARGET.write_text('screensaver')
        else:
            TARGET.unlink(missing_ok=True)
        open_carousel()


if __name__ == '__main__':
    try:
        main(sys.argv[1:])
    except Exception as e:
        sp = globals().get('subprocess')
        if isinstance(e, (ValueError, OSError)) or (sp is not None and isinstance(e, sp.CalledProcessError)):
            print('Background selector: ' + str(e), file=sys.stderr)
            sys.exit(1)
        raise
