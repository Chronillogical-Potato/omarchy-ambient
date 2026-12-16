#!/usr/bin/env python3
"""Local Ambient selector: use the stock image picker and owned source choices."""
import html, json, os, random, re, subprocess, sys
from pathlib import Path
H=Path.home()
DATA=Path(os.environ.get('XDG_DATA_HOME') or H/'.local/share')/'omarchy-ambient'
CACHE=H/'.cache/omarchy/ambient-selector'
CATALOG=Path(__file__).resolve().with_name('catalog.json')
# The wrapper that runs this names the program and where the packaged files
# are; without it, the layout install.sh leaves in the home directory.
AMBIENT=os.environ.get('OMARCHY_AMBIENT_BIN') or 'omarchy-ambient'
POSTERS=Path(os.environ.get('OMARCHY_AMBIENT_POSTERS') or CACHE)
SOURCE_DIRS=[Path(d) for d in (os.environ.get('OMARCHY_AMBIENT_SOURCES') or f"{DATA}/sources:/usr/share/omarchy-ambient/sources").split(':') if d]
# Where users keep their own HTML scenes, beside ~/Wallpapers/Videos and the rest.
WEB_DIR=Path(os.environ.get('OMARCHY_AMBIENT_WEB_DIR') or H/'Wallpapers/Web')
PLUGIN='avillagran.ambient-selector'
# The carousel picks for the background or for the screensaver: same scenes, same engine.
TARGET=CACHE/'target'
# What the arrows changed while the carousel is open, so Escape can put it back.
RESOLUTION_UNDO=CACHE/'resolution-undo.json'
CONFIG=Path(os.environ.get('XDG_CONFIG_HOME') or H/'.config')/'omarchy/ambient'
MAX_RESOLUTION_STEPS=4
MIN_FPS,MAX_FPS=20,240
# 0 stands for auto: the renderer picks the limit from what the machine affords.
AUTO_FPS=0
LAYER_CACHE=Path(os.environ.get('XDG_CACHE_HOME') or H/'.cache')/'omarchy-ttfx-layer'
# Running scenes watch this file and draw their frame rate while it exists.
FPS_COUNTER=LAYER_CACHE/'show-fps'
# What HTML scenes learned, per source.
WEB_CACHE=Path(os.environ.get('XDG_CACHE_HOME') or H/'.cache')/'omarchy-ambient/web'
# Posters the live previews leave for HTML scenes that bring none.
WEB_POSTERS=WEB_CACHE/'posters'
SOURCE_ID=re.compile(r'[A-Za-z0-9][A-Za-z0-9._-]*$')

def run(*args):
    subprocess.run([str(x) for x in args],check=True)

def succeeds(*args):
    return subprocess.run([str(x) for x in args],stderr=subprocess.DEVNULL).returncode==0

def open_carousel():
    # A shell that has not loaded the selector yet gets it enabled first.
    if not succeeds('omarchy-shell','-q',PLUGIN,'toggle'):
        run(AMBIENT,'selector','enable')
        run('omarchy-shell','-q',PLUGIN,'toggle')

def capture(*args):
    p=subprocess.run([str(x) for x in args],text=True,stdout=subprocess.PIPE)
    return p.stdout.strip() if p.returncode==0 else ''

def conf_lines(path):
    """The key=value lines of a source.conf, the last of a key winning."""
    values={}
    try:lines=path.read_text().splitlines()
    except OSError:return values
    for line in lines:
        line=line.strip()
        if '=' in line and not line.startswith('#'):
            key,value=line.split('=',1);values[key.strip()]=value.strip()
    return values

def source_roots():
    return [CONFIG/'sources',WEB_DIR,*SOURCE_DIRS]

# As omarchy-ambient finds sources: a directory with a source.conf, or an HTML
# or SVG scene without one, a directory with an index.html/scene.svg or a loose
# <id>.html/<id>.svg.
def plain_scene(directory):
    return (not (directory/'source.conf').is_file() and not (directory/'run').exists()
            and ((directory/'index.html').is_file() or (directory/'scene.svg').is_file()))

def loose_scene(source,root):
    return (root.name!=source and not (root/source).exists()
            and ((root/f'{source}.html').is_file() or (root/f'{source}.svg').is_file()))

def locate(source):
    """The directory omarchy-ambient runs the source from, and whether it is a loose page; None when there is none."""
    if not SOURCE_ID.match(source):return None
    for root in source_roots():
        if (root/source/'source.conf').is_file() or plain_scene(root/source):return root/source,False
        if loose_scene(source,root):return root,True
    return None

def page_title(path):
    try:text=path.read_text(errors='replace')[:65536]
    except OSError:return ''
    found=re.search(r'<title>\s*([^<]*?)\s*</title>',text,re.I)
    return html.unescape(found.group(1)) if found else ''

def scene_settings(source,user=True):
    """The source's settings as omarchy-ambient reads them: an HTML or SVG scene's
    defaults when it has no source.conf, its source.conf, then the user's conf."""
    where=locate(source)
    if where is None:return {}
    directory,loose=where
    values={}
    if loose:
        page=f'{source}.html' if (directory/f'{source}.html').is_file() else f'{source}.svg'
    elif plain_scene(directory):
        page='index.html' if (directory/'index.html').is_file() else 'scene.svg'
    else:
        page=None
    if page:values={'page':page,'name':page_title(directory/page) or source,'fps':'30','placements':'background screensaver'}
    if not loose:values.update(conf_lines(directory/'source.conf'))
    if user:values.update(conf_lines(CONFIG/f'{source}.conf'))
    return values

def is_web(source):
    """An HTML or SVG scene, as omarchy-ambient tells one: a page and no run."""
    where=locate(source)
    if where is None:return False
    directory,loose=where
    if loose:return True
    conf=scene_settings(source)
    if (directory/'run').exists():return False
    if conf.get('url'):return True
    page=conf.get('page')
    if page:return (directory/page).is_file()
    return (directory/'index.html').is_file() or (directory/'scene.svg').is_file()

def source_ids():
    seen=[]
    for root in source_roots():
        try:entries=sorted(root.iterdir())
        except OSError:continue
        for entry in entries:
            if entry.is_dir() and ((entry/'source.conf').is_file() or plain_scene(entry)):source=entry.name
            elif entry.suffix in ('.html','.svg') and loose_scene(entry.stem,root):source=entry.stem
            else:continue
            if SOURCE_ID.match(source) and source not in seen:seen.append(source)
    return seen

def poster_of(source):
    """The scene's own poster, or the one its live preview left."""
    directory,loose=locate(source)
    stem=source if loose else 'poster'
    own=[directory/f'{stem}{ext}' for ext in ('.jpg','.png','.webp')]+[WEB_POSTERS/f'{source}.png']
    return next((p for p in own if p.is_file()),'')

def web_scenes(catalog):
    """The HTML scenes: the user's first, then the bundled ones, as omarchy-ambient finds them."""
    out=[];listed={i['source'] for i in catalog}
    for source in source_ids():
        if source in listed or not is_web(source):continue
        conf=scene_settings(source)
        if ('screensaver' if for_screensaver() else 'background') not in conf.get('placements','background').split():continue
        directory,loose=locate(source)
        media=next((directory/n for n in ('preview.webm','preview.mp4') if not loose and (directory/n).is_file()),'')
        try:order=int(conf.get('order','50'))
        except ValueError:order=50
        out.append({'id':source,'label':conf.get('name') or source,'source':source,'choice':'','kind':'web',
                    'poster':str(poster_of(source)),'media':str(media),'order':order})
    return sorted(out,key=lambda i:(i['order'],i['label']))

VIDEO_EXTS=('.mp4','.m4v','.mov','.webm','.mkv','.avi','.mpeg','.mpg','.ts','.m2ts','.mts','.wmv','.asf','.flv','.f4v','.ogv','.3gp','.3g2','.apng','.gif')
THEME_EXTS=('.png','.jpg','.jpeg','.webp','.avif','.bmp')+VIDEO_EXTS

def choices(category):
    if category=='screensaver':
        catalog=json.loads(CATALOG.read_text())
        return catalog+web_scenes(catalog)
    if category=='amiga':
        out=[]
        for p in sorted((DATA/'amiga/demos').glob('*/config.json')):
            try:title=json.loads(p.read_text()).get('title',p.parent.name)
            except (ValueError,OSError):continue
            out.append({'id':p.parent.name,'label':title,'source':'amiga','choice':p.parent.name})
        return out
    if category=='theme':
        theme_file=H/'.local/state/omarchy/current/theme.name'
        theme=theme_file.read_text().strip() if theme_file.exists() else ''
        roots=[H/'.local/state/omarchy/current/theme/backgrounds',H/'.config/omarchy/backgrounds'/theme,H/'Wallpapers/Videos']
        out=[];seen=set()
        for root in roots:
            if not root.is_dir():continue
            for p in sorted(root.iterdir()):
                if p.is_file() and p.suffix.lower() in THEME_EXTS:
                    key=str(p.resolve())
                    if key not in seen:out.append({'id':key,'label':p.stem,'path':key});seen.add(key)
        return out
    raise ValueError('unknown category')

def apply(category,item):
    if category=='theme':
        path=Path(item['path'])
        if not path.is_file():raise ValueError('background no longer available')
        run(AMBIENT,'set-background',path)
    else:run(AMBIENT,'start',item['source'],item.get('choice',''))

def resolution_conf(source):
    return CONFIG/(source+'.conf')

def conf_key(line):
    """The key of a key=value line, None for any other line."""
    return line.split('=',1)[0].strip() if '=' in line else None

def conf_value(source,key):
    path=resolution_conf(source)
    lines=path.read_text().splitlines() if path.exists() else []
    values=[l.split('=',1)[1].strip() for l in lines if conf_key(l)==key]
    return values[-1] if values else ''

def set_conf_value(source,key,value):
    # The key itself, never one that only starts with it: fps is not fps_max.
    path=resolution_conf(source)
    lines=path.read_text().splitlines() if path.exists() else []
    lines=[l for l in lines if conf_key(l)!=key]
    if value:lines.append(f'{key}={value}')
    if lines:
        path.parent.mkdir(parents=True,exist_ok=True)
        path.write_text('\n'.join(lines)+'\n')
    else:path.unlink(missing_ok=True)

def resolution_steps(source):
    value=conf_value(source,'resolution')
    try:return int(value.removeprefix('auto')) if value.startswith('auto') else 0
    except ValueError:return 0

def set_resolution_steps(source,steps):
    set_conf_value(source,'resolution',f'auto{steps:+d}' if steps else '')

def parse_fps(value):
    if value=='auto':return AUTO_FPS
    return int(value) if value.isdigit() and MIN_FPS<=int(value)<=MAX_FPS else None

def source_file(source,name):
    """A file of the source omarchy-ambient runs: the user's copy first, as it does."""
    where=locate(source)
    if where and not where[1]:return where[0]/name
    return CONFIG/'sources'/source/name

def default_fps(source):
    value=scene_settings(source,user=False).get('fps')
    fps=parse_fps(value) if value is not None else None
    return MIN_FPS if fps is None else fps

def fps_limit(source):
    fps=parse_fps(conf_value(source,'fps'))
    return default_fps(source) if fps is None else fps

def set_fps_limit(source,fps):
    value='' if fps==default_fps(source) else ('auto' if fps==AUTO_FPS else str(fps))
    set_conf_value(source,'fps',value)

def scene_name(source):
    """The name the renderer keeps what it learned under, from the source's run script."""
    path=source_file(source,'run')
    words=path.read_text().split() if path.exists() else []
    if '--neon-scene' in words[:-1]:return words[words.index('--neon-scene')+1]
    for kind in ('eye','matrix','tunnel'):
        if f'--interactive-{kind}' in words:return f'interactive-{kind}'
    return None

# The renderer uses at most two learned density steps, even from older files.
MAX_LEARNED_DENSITY=2

def learned(source):
    """The limit and grid density the renderer settled on for this scene here, 0 when unknown."""
    if is_web(source):
        # An HTML scene learns its frame rate under auto; its scale it keeps to itself.
        try:fps=int(json.loads((WEB_CACHE/f'{source}.json').read_text()).get('fps',0))
        except (OSError,ValueError,TypeError,AttributeError):fps=0
        return [max(0,fps),0]
    scene=scene_name(source)
    values=[]
    for kind in ('fps','density'):
        try:values.append(int(float((LAYER_CACHE/f'{kind}-{scene}').read_text().strip())) if scene else 0)
        except (OSError,ValueError):values.append(0)
    values[1]=max(0,min(values[1],MAX_LEARNED_DENSITY))
    return values

def catalog_item(item_id):
    item=next((i for i in choices('screensaver') if i['id']==item_id),None)
    if item is None:raise ValueError('unknown ASCII effect')
    return item

def remember_for_undo(source):
    undo=json.loads(RESOLUTION_UNDO.read_text()) if RESOLUTION_UNDO.exists() else {'status':capture(AMBIENT,'status'),'confs':{}}
    if source not in undo['confs']:
        path=resolution_conf(source)
        undo['confs'][source]=path.read_text() if path.exists() else None
    CACHE.mkdir(parents=True,exist_ok=True)
    RESOLUTION_UNDO.write_text(json.dumps(undo))

def store_tuning(item,steps,fps):
    set_resolution_steps(item['source'],max(-MAX_RESOLUTION_STEPS,min(MAX_RESOLUTION_STEPS,steps)))
    set_fps_limit(item['source'],AUTO_FPS if fps==AUTO_FPS else max(MIN_FPS,min(MAX_FPS,fps)))

def tune(item,steps,fps):
    remember_for_undo(item['source'])
    store_tuning(item,steps,fps)
    if not for_screensaver():apply('screensaver',item)

def revert_tuning():
    if not RESOLUTION_UNDO.exists():return
    undo=json.loads(RESOLUTION_UNDO.read_text())
    RESOLUTION_UNDO.unlink()
    for source,text in undo['confs'].items():
        path=resolution_conf(source)
        if text is None:path.unlink(missing_ok=True)
        else:path.write_text(text)
    if for_screensaver():return
    state=undo['status'].split(maxsplit=1)
    if not state or state[0]=='none':run(AMBIENT,'stop')
    else:run(AMBIENT,'start',state[0],state[1] if len(state)>1 else '')

def toggle_fps_counter():
    if FPS_COUNTER.exists():FPS_COUNTER.unlink()
    else:
        FPS_COUNTER.parent.mkdir(parents=True,exist_ok=True)
        FPS_COUNTER.touch()

def active_category():
    source=capture(AMBIENT,'status').split(maxsplit=1)
    source=source[0] if source else 'none'
    if source=='amiga':return 'amiga'
    if source in {'screensaver','ttfx',*(i['source'] for i in choices('screensaver'))}:return 'background'
    return 'theme'

def for_screensaver():
    return TARGET.exists()

def main(args):
    if args in (['--preview-list'], ['--preview-list', '--tuning']):
        with_tuning = '--tuning' in args
        tuning_cache = {}
        def tuning_fields(source):
            if source not in tuning_cache:
                lrn = learned(source)
                tuning_cache[source] = [str(resolution_steps(source)), str(fps_limit(source)), str(lrn[0]), str(lrn[1])]
            return tuning_cache[source]
        for i in choices('screensaver'):
            cols = (['web',i['id'],i['label'],i['poster'],i['media'],i['id']]
                    if i.get('kind')=='web'
                    else ['audio',i['id'],i['label'],str(POSTERS/i.get('poster',i['id']+'.jpg')),'',i['id']])
            if with_tuning:
                cols.extend(tuning_fields(i['source']))
            print('\t'.join(cols))
        return
    if len(args) in (4,5) and args[0]=='--preview-web':
        # The carousel's live preview of an HTML scene: <id> <output> <x,y,w,h> [skew].
        os.execvp(AMBIENT,[AMBIENT,'preview',*args[1:]])
        return
    if args==['--restore']:
        os.execvp(AMBIENT,[AMBIENT,'restore'])
        return
    if args==['--preview-daemon']:
        daemon=Path(__file__).resolve().with_name('run-preview.py')
        os.execv(sys.executable,[sys.executable,str(daemon)])
    if args==['--current-choice']:
        if for_screensaver():
            print(capture(AMBIENT,'screensaver','--get'));return
        state=capture(AMBIENT,'status').split(maxsplit=1)
        source=state[0] if state else 'none'
        print(state[1][3:] if len(state)>1 and state[1].startswith('fx:') else source)
        return
    if len(args)==2 and args[0]=='--tune-get':
        source=catalog_item(args[1])['source']
        print(resolution_steps(source),fps_limit(source),*learned(source));return
    if len(args)==4 and args[0]=='--tune':
        tune(catalog_item(args[1]),int(args[2]),int(args[3]));return
    if args==['--fps-counter']:
        toggle_fps_counter();return
    if args==['--fps-counter-get']:
        print('1' if FPS_COUNTER.exists() else '0');return
    if args==['--tune-revert']:
        revert_tuning();return
    if len(args) in (2,4) and args[0]=='--apply-ascii':
        item=catalog_item(args[1])
        RESOLUTION_UNDO.unlink(missing_ok=True)
        if len(args)==4:store_tuning(item,int(args[2]),int(args[3]))
        if for_screensaver():
            TARGET.unlink(missing_ok=True)
            run(AMBIENT,'screensaver','--set',item['source'],item.get('choice',''))
        else:apply('screensaver',item)
        return
    if args==['--picking-for']:
        print('screensaver' if for_screensaver() else 'background');return
    if args==['--current-category']:
        print(active_category());return
    if args==['current']:args=[active_category()]
    if len(args)==2 and args[0]=='--list':
        print(json.dumps(choices(args[1]),ensure_ascii=False,indent=2));return
    if len(args)!=1 or args[0] not in ('background','screensaver','saver','theme','amiga','random'):
        raise ValueError('usage: omarchy-ambient-select background|screensaver|theme|amiga|random|current')
    category={'saver':'screensaver'}.get(args[0],args[0])
    if category=='random':
        available={k:choices(k) for k in ('theme','screensaver','amiga')}
        available={k:v for k,v in available.items() if v}
        if not available:raise ValueError('no backgrounds available')
        category=random.SystemRandom().choice(list(available))
        item=random.SystemRandom().choice(available[category]);apply(category,item)
        subprocess.run(['notify-send','-a','omarchy-ambient','Random background',category.title()+': '+item['label']],check=False)
    elif category=='theme':
        picked=capture('omarchy-theme-bg-switcher')
        if picked:apply(category,{'path':picked})
    elif category=='amiga':run(AMBIENT,'start','amiga')
    else:
        CACHE.mkdir(parents=True,exist_ok=True)
        RESOLUTION_UNDO.unlink(missing_ok=True)
        if category=='screensaver':TARGET.write_text('screensaver')
        else:TARGET.unlink(missing_ok=True)
        open_carousel()

if __name__=='__main__':
    try:main(sys.argv[1:])
    except (ValueError,OSError,subprocess.CalledProcessError) as e:
        print('Background selector: '+str(e),file=sys.stderr);sys.exit(1)
