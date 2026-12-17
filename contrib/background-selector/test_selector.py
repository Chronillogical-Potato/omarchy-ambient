import importlib.util, json, tempfile, unittest
from unittest.mock import patch
from pathlib import Path
p=Path(__file__).with_name('background_selector.py');s=importlib.util.spec_from_file_location('ambient_background_selector',p);m=importlib.util.module_from_spec(s);s.loader.exec_module(m)
# Scene files come only from what a test sets up, never from this machine.
m.SOURCE_DIRS=[]
m.CONFIG=Path('/nonexistent/omarchy-ambient-selector-test')
m.WEB_DIR=Path('/nonexistent/omarchy-ambient-selector-test-web')
m.PARALLAX_DIR=Path('/nonexistent/omarchy-ambient-selector-test-parallax')
m.IMAGES_DIR=Path('/nonexistent/omarchy-ambient-selector-test-images')
m.VIDEOS_DIR=Path('/nonexistent/omarchy-ambient-selector-test-videos')
m.STATE_DIR=Path('/nonexistent/omarchy-ambient-selector-test-state')
m.USER_THEMES_DIR=Path('/nonexistent/omarchy-ambient-selector-test-user-themes')
m.SYSTEM_THEMES_DIR=Path('/nonexistent/omarchy-ambient-selector-test-system-themes')
m.THEME_SELECTOR_CACHE=Path('/nonexistent/omarchy-ambient-selector-test-theme-cache')
class Routing(unittest.TestCase):
 def test_active_mode_routing_uses_actual_background_not_saved_screensaver(self):
  for status,category in [('none','theme'),('amiga 14651-Faster_Than_Hell','amiga'),('screensaver fx:matrix','background'),('ttfx fixed','background'),('matrix-reactive ','background'),('eye-reactive ','background'),('tunnel-reactive ','background'),('neon-city ','background'),('vector-highway ','background'),('circuit-run ','background'),('sunset-drive ','background'),('','theme')]:
   with self.subTest(status=status),patch.object(m,'capture',return_value=status):self.assertEqual(m.active_category(),category)
 def test_current_opens_selected_mode_without_applying_a_background(self):
  for category in ('theme','background','amiga'):
   with patch.object(m,'active_category',return_value=category),patch.object(m,'capture',return_value=''),patch.object(m,'run') as run,patch.object(m,'succeeds',return_value=True) as ok:
    m.main(['current'])
    if category=='amiga':run.assert_called_once_with(m.AMBIENT,'start','amiga')
    elif category=='background':ok.assert_called_once_with('omarchy-shell','-q','avillagran.ambient-selector','toggle');run.assert_not_called()
    else:run.assert_not_called()
 def test_resolution_steps_keep_other_settings_and_leave_no_empty_file(self):
  with tempfile.TemporaryDirectory() as d,patch.object(m,'CONFIG',Path(d)):
   conf=Path(d)/'neon-city.conf';conf.write_text('audio=1\nresolution=auto+1\n')
   self.assertEqual(m.resolution_steps('neon-city'),1)
   m.set_resolution_steps('neon-city',-2);self.assertEqual(conf.read_text(),'audio=1\nresolution=auto-2\n')
   conf.write_text('resolution=3\n');self.assertEqual(m.resolution_steps('neon-city'),0)
   m.set_resolution_steps('neon-city',0);self.assertFalse(conf.exists())
 def test_a_setting_is_matched_by_its_whole_key_not_by_how_it_starts(self):
  with tempfile.TemporaryDirectory() as d,patch.object(m,'CONFIG',Path(d)):
   conf=Path(d)/'neon-city.conf';conf.write_text('fps_note=keep\nresolution_hint=auto+3\nfps = 40\nresolutions=old\n')
   self.assertEqual(m.conf_value('neon-city','fps'),'40','fps_note is another setting')
   self.assertEqual(m.resolution_steps('neon-city'),0,'resolution_hint and resolutions are not resolution')
   m.set_conf_value('neon-city','fps','60')
   self.assertEqual(conf.read_text(),'fps_note=keep\nresolution_hint=auto+3\nresolutions=old\nfps=60\n')
   m.set_resolution_steps('neon-city',2);m.set_resolution_steps('neon-city',0)
   m.set_conf_value('neon-city','fps','')
   self.assertEqual(conf.read_text(),'fps_note=keep\nresolution_hint=auto+3\nresolutions=old\n','only the key itself is removed')
 def test_arrows_apply_at_once_and_escape_restores_the_previous_background(self):
  item={'id':'neon-city','source':'neon-city'}
  with tempfile.TemporaryDirectory() as d,patch.object(m,'CONFIG',Path(d)/'c'),patch.object(m,'CACHE',Path(d)),patch.object(m,'RESOLUTION_UNDO',Path(d)/'undo'),patch.object(m,'TARGET',Path(d)/'target'),patch.object(m,'capture',return_value='screensaver fx:matrix'),patch.object(m,'run') as run:
   m.tune(item,1,20);m.tune(item,2,40)
   self.assertEqual(run.call_args.args,(m.AMBIENT,'start','neon-city',''));self.assertEqual(m.resolution_steps('neon-city'),2);self.assertEqual(m.fps_limit('neon-city'),40)
   m.revert_tuning()
   self.assertEqual(m.resolution_steps('neon-city'),0);self.assertEqual(m.fps_limit('neon-city'),20);run.assert_called_with(m.AMBIENT,'start','screensaver','fx:matrix');self.assertFalse((Path(d)/'undo').exists())
 def test_arrows_in_screensaver_mode_never_touch_the_background(self):
  item={'id':'neon-city','source':'neon-city'}
  with tempfile.TemporaryDirectory() as d,patch.object(m,'CONFIG',Path(d)/'c'),patch.object(m,'CACHE',Path(d)),patch.object(m,'RESOLUTION_UNDO',Path(d)/'undo'),patch.object(m,'TARGET',Path(d)/'target'),patch.object(m,'capture',return_value='none'),patch.object(m,'run') as run:
   (Path(d)/'target').write_text('screensaver')
   m.tune(item,1,30);m.revert_tuning();run.assert_not_called();self.assertEqual(m.resolution_steps('neon-city'),0)
 def test_fps_limit_only_takes_offered_values_and_the_source_default_needs_no_line(self):
  with tempfile.TemporaryDirectory() as d,patch.object(m,'CONFIG',Path(d)):
   conf=Path(d)/'neon-city.conf'
   self.assertEqual(m.fps_limit('neon-city'),20,'without a source.conf the old default holds')
   (Path(d)/'sources'/'neon-city').mkdir(parents=True)
   (Path(d)/'sources'/'neon-city'/'source.conf').write_text('name=Neon City\nfps=auto\n')
   self.assertEqual(m.fps_limit('neon-city'),m.AUTO_FPS)
   m.set_fps_limit('neon-city',140);self.assertEqual(conf.read_text(),'fps=140\n');self.assertEqual(m.fps_limit('neon-city'),140)
   conf.write_text('fps=900\n');self.assertEqual(m.fps_limit('neon-city'),m.AUTO_FPS)
   m.set_fps_limit('neon-city',20);self.assertEqual(conf.read_text(),'fps=20\n','20 is a choice when auto is the default')
   m.set_fps_limit('neon-city',m.AUTO_FPS);self.assertFalse(conf.exists())
   (Path(d)/'sources'/'neon-city'/'source.conf').write_text('fps=20\n')
   m.set_fps_limit('neon-city',m.AUTO_FPS);self.assertEqual(conf.read_text(),'fps=auto\n','auto is a choice when 20 is the default')
 def test_the_carousel_shows_what_the_renderer_learned(self):
  with tempfile.TemporaryDirectory() as d,patch.object(m,'CONFIG',Path(d)),patch.object(m,'LAYER_CACHE',Path(d)/'layer'):
   for source,run in [('neon-city','exec x --neon-scene neon-city --fps auto'),('eye-reactive','exec x --interactive-eye --fps auto'),('plain','exec x')]:
    (Path(d)/'sources'/source).mkdir(parents=True);(Path(d)/'sources'/source/'run').write_text(run+'\n')
   (Path(d)/'layer').mkdir()
   (Path(d)/'layer'/'fps-neon-city').write_text('120\n');(Path(d)/'layer'/'density-neon-city').write_text('2\n')
   (Path(d)/'layer'/'fps-interactive-eye').write_text('60\n')
   self.assertEqual(m.learned('neon-city'),[120,2])
   self.assertEqual(m.learned('eye-reactive'),[60,0])
   self.assertEqual(m.learned('plain'),[0,0])
   self.assertEqual(m.learned('missing'),[0,0])
   # A grid learned under the old limit of four shows as the renderer runs it.
   (Path(d)/'layer'/'density-neon-city').write_text('4\n')
   self.assertEqual(m.learned('neon-city'),[120,2])
 def test_the_carousel_can_ask_what_it_is_choosing_for(self):
  with tempfile.TemporaryDirectory() as d,patch.object(m,'TARGET',Path(d)/'target'),patch('builtins.print') as say:
   m.main(['--picking-for']);say.assert_called_with('background')
   (Path(d)/'target').write_text('screensaver')
   m.main(['--picking-for']);say.assert_called_with('screensaver')
 def test_fps_counter_toggles_a_flag_the_scenes_watch(self):
  with tempfile.TemporaryDirectory() as d,patch.object(m,'FPS_COUNTER',Path(d)/'layer'/'show-fps') as flag:
   m.toggle_fps_counter();self.assertTrue(flag.exists())
   m.toggle_fps_counter();self.assertFalse(flag.exists())
 def test_cancel_theme_keeps_background(self):
  with patch.object(m,'capture',return_value=''),patch.object(m,'run') as run:m.main(['theme']);run.assert_not_called()
 def test_every_ascii_choice_has_preview_and_uses_ambient(self):
  items=m.choices('screensaver');self.assertEqual(len({i['id'] for i in items}),len(items))
  for item in items:
   self.assertTrue(item.get('poster',item['id']+'.jpg').endswith('.jpg'))
   with patch.object(m,'run') as run:
    m.main(['--apply-ascii',item['id']]);run.assert_called_once_with(m.AMBIENT,'start',item['source'],item['choice'])
 def test_the_same_carousel_picks_the_screensaver(self):
  with tempfile.TemporaryDirectory() as d,patch.object(m,'TARGET',Path(d)/'target'),patch.object(m,'CACHE',Path(d)),patch.object(m,'run') as run,patch.object(m,'succeeds',return_value=True) as ok:
   m.main(['screensaver']);ok.assert_called_once_with('omarchy-shell','-q','avillagran.ambient-selector','toggle');run.assert_not_called()
   m.main(['--apply-ascii','bars']);run.assert_called_once_with(m.AMBIENT,'screensaver','--set','ttfx','fx:bars');run.reset_mock()
   m.main(['--apply-ascii','neon-city']);run.assert_called_once_with(m.AMBIENT,'start','neon-city','')
   Path(d,'target').write_text('screensaver');run.reset_mock()
   m.main(['background']);m.main(['--apply-ascii','neon-city']);self.assertEqual(run.call_args.args[:3],(m.AMBIENT,'start','neon-city'))
 def test_saver_stays_as_an_alias(self):
  with tempfile.TemporaryDirectory() as d,patch.object(m,'TARGET',Path(d)/'target'),patch.object(m,'CACHE',Path(d)),patch.object(m,'run'),patch.object(m,'succeeds',return_value=True):
   m.main(['saver']);self.assertTrue(m.for_screensaver())
 def test_unknown_picker_result_does_not_start(self):
  with patch.object(m,'run') as run:
   with self.assertRaises(ValueError):m.main(['--apply-ascii','untrusted'])
   run.assert_not_called()
 def test_random_all_categories_and_no_picker(self):
  for category in ('theme','screensaver','amiga'):
   item={'id':'one','label':'One'}
   with patch.object(m,'choices',return_value=[item]),patch.object(m.random.SystemRandom,'choice',side_effect=[category,item]),patch.object(m,'capture') as capture,patch.object(m,'apply') as apply,patch.object(m.subprocess,'run'):
    m.main(['random']);apply.assert_called_once_with(category,item);capture.assert_not_called()
class SystemInstall(unittest.TestCase):
 def test_a_shell_without_the_plugin_enables_it_before_opening(self):
  with tempfile.TemporaryDirectory() as d,patch.object(m,'TARGET',Path(d)/'target'),patch.object(m,'CACHE',Path(d)),patch.object(m,'run') as run,patch.object(m,'succeeds',return_value=False):
   m.main(['background'])
   self.assertEqual([c.args for c in run.call_args_list],[(m.AMBIENT,'selector','enable'),('omarchy-shell','-q','avillagran.ambient-selector','toggle')])
 def test_scene_files_come_from_the_packaged_sources_when_the_user_has_no_copy(self):
  with tempfile.TemporaryDirectory() as d:
   system=Path(d,'share');(system/'neon-city').mkdir(parents=True);(system/'neon-city/source.conf').write_text('fps=auto\n')
   (system/'neon-city/run').write_text('exec "$renderer" --neon-scene neon-city --fps auto\n')
   with patch.object(m,'CONFIG',Path(d,'config')),patch.object(m,'SOURCE_DIRS',[system]):
    self.assertEqual(m.scene_name('neon-city'),'neon-city');self.assertEqual(m.default_fps('neon-city'),m.AUTO_FPS)
    (Path(d,'config/sources/neon-city')).mkdir(parents=True);Path(d,'config/sources/neon-city/source.conf').write_text('fps=40\n')
    self.assertEqual(m.default_fps('neon-city'),40)
 def test_every_catalog_source_ships_with_the_engine(self):
  shipped=Path(__file__).resolve().parents[2]/'sources'
  for item in m.choices('screensaver'):
   with self.subTest(item=item['id']):self.assertTrue((shipped/item['source']/'source.conf').is_file())
class WebScenes(unittest.TestCase):
 def scene(self,root,name,conf,page=True,run=False,poster=False):
  d=Path(root)/name;d.mkdir(parents=True);(d/'source.conf').write_text(conf)
  if page:(d/'index.html').write_text('<!doctype html>')
  if run:(d/'run').write_text('#!/bin/bash\n')
  if poster:(d/'poster.jpg').write_bytes(b'jpg')
  return d
 def test_the_carousel_lists_html_scenes_after_the_ascii_ones(self):
  with tempfile.TemporaryDirectory() as d,patch.object(m,'CONFIG',Path(d)/'c'),patch.object(m,'SOURCE_DIRS',[Path(d)/'b']),patch.object(m,'TARGET',Path(d)/'target'):
   self.scene(Path(d)/'b','glow','name=Glow\norder=41\n',poster=True)
   self.scene(Path(d)/'b','drift','name=Drift\norder=40\n')
   self.scene(Path(d)/'b','program','name=Program\n',run=True)
   self.scene(Path(d)/'b','empty','name=Empty\n',page=False)
   self.scene(Path(d)/'b','neon-city','name=Neon City\n')
   items=m.choices('screensaver');catalog=json.loads(m.CATALOG.read_text())
   self.assertEqual(items[:len(catalog)],catalog,'the ASCII scenes stay first, as they were')
   web=items[len(catalog):]
   self.assertEqual([i['id'] for i in web],['drift','glow'],'by order; programs, sources without a page and catalog scenes are not HTML scenes')
   self.assertEqual(web[1]['poster'],str(Path(d)/'b'/'glow'/'poster.jpg'))
   self.assertEqual(m.catalog_item('glow')['source'],'glow','Enter applies an HTML scene like any other')
 def test_a_users_scene_replaces_a_bundled_one_and_placements_count(self):
  with tempfile.TemporaryDirectory() as d,patch.object(m,'CONFIG',Path(d)/'c'),patch.object(m,'SOURCE_DIRS',[Path(d)/'b']),patch.object(m,'TARGET',Path(d)/'target'):
   self.scene(Path(d)/'b','glow','name=Glow\n')
   self.scene(Path(d)/'c'/'sources','glow','name=My Glow\n',run=True)
   self.scene(Path(d)/'b','still','name=Still\nplacements=background\n')
   self.assertEqual([i['id'] for i in m.web_scenes([])],['still'],'the user\'s glow is a program now')
   (Path(d)/'target').write_text('screensaver')
   self.assertEqual(m.web_scenes([]),[],'a scene only for the background is not offered as the screensaver')
 def test_the_preview_list_marks_html_scenes(self):
  with tempfile.TemporaryDirectory() as d,patch.object(m,'CONFIG',Path(d)/'c'),patch.object(m,'SOURCE_DIRS',[Path(d)/'b']),patch.object(m,'TARGET',Path(d)/'target'),patch('builtins.print') as out:
   self.scene(Path(d)/'b','glow','name=Glow\n',poster=True)
   m.main(['--preview-list'])
   self.assertEqual(out.call_args.args[0],'\t'.join(['web','glow','Glow',str(Path(d)/'b'/'glow'/'poster.jpg'),'','glow']))
 def test_the_preview_list_tuning_appends_cached_tuning_fields(self):
  with tempfile.TemporaryDirectory() as d,patch.object(m,'CONFIG',Path(d)/'c'),patch.object(m,'SOURCE_DIRS',[Path(d)/'b']),patch.object(m,'TARGET',Path(d)/'target'),patch.object(m,'WEB_CACHE',Path(d)/'web'),patch('builtins.print') as out:
   self.scene(Path(d)/'b','glow','name=Glow\nfps=30\n',poster=True)
   (Path(d)/'c').mkdir();(Path(d)/'c'/'glow.conf').write_text('resolution=auto+2\nfps=45\n')
   (Path(d)/'web').mkdir();(Path(d)/'web'/'glow.json').write_text('{"resolution":"auto","fps":55,"level":0}')
   m.main(['--preview-list','--tuning'])
   self.assertEqual(out.call_args.args[0],'\t'.join(['web','glow','Glow',str(Path(d)/'b'/'glow'/'poster.jpg'),'','glow','2','45','55','0']))
 def test_an_html_scene_shows_the_rate_it_learned(self):
  with tempfile.TemporaryDirectory() as d,patch.object(m,'CONFIG',Path(d)/'c'),patch.object(m,'SOURCE_DIRS',[Path(d)/'b']),patch.object(m,'WEB_CACHE',Path(d)/'web'):
   self.scene(Path(d)/'b','glow','name=Glow\nfps=30\n')
   self.assertEqual(m.learned('glow'),[0,0])
   (Path(d)/'web').mkdir();(Path(d)/'web'/'glow.json').write_text('{"resolution":"auto","fps":58,"level":-1}')
   self.assertEqual(m.learned('glow'),[58,0])
   self.assertEqual(m.fps_limit('glow'),30,'its own default limit holds')
class WallpapersWeb(unittest.TestCase):
 """~/Wallpapers/Web: a folder with an index.html, or a loose page, is a scene with no source.conf."""
 def setUp(self):
  self.tmp=tempfile.TemporaryDirectory();d=Path(self.tmp.name);self.web=d/'web'
  self.patches=[patch.object(m,'CONFIG',d/'c'),patch.object(m,'SOURCE_DIRS',[d/'b']),patch.object(m,'TARGET',d/'target'),
                patch.object(m,'WEB_DIR',self.web),patch.object(m,'WEB_POSTERS',d/'posters')]
  for p in self.patches:p.start()
  (self.web/'aurora').mkdir(parents=True)
  (self.web/'aurora'/'index.html').write_text('<html><title> Aurora &amp; Sky </title>')
  (self.web/'aurora'/'aurora.html').write_text('a file of the folder, not a loose page')
  (self.web/'wave.html').write_text('<canvas></canvas>');(self.web/'wave.jpg').write_bytes(b'jpg')
  (self.web/'my wave.html').write_text('a name omarchy-ambient cannot run')
 def tearDown(self):
  for p in self.patches:p.stop()
  self.tmp.cleanup()
 def test_folders_and_loose_pages_are_listed_with_their_titles(self):
  web={i['id']:i for i in m.web_scenes([])}
  self.assertEqual(sorted(web),['aurora','wave'],'a name with a space is left out; a folder\'s own <id>.html is not a scene')
  self.assertEqual(web['aurora']['label'],'Aurora & Sky')
  self.assertEqual(web['wave']['label'],'wave','a page without a <title> goes by its file name')
  self.assertEqual(web['wave']['poster'],str(self.web/'wave.jpg'),'a loose page\'s poster sits beside it')
  self.assertEqual(web['aurora']['poster'],'')
 def test_a_preview_leaves_the_poster_a_scene_lacks(self):
  (Path(self.tmp.name)/'posters').mkdir();(Path(self.tmp.name)/'posters'/'aurora.png').write_bytes(b'png')
  self.assertEqual(m.poster_of('aurora'),Path(self.tmp.name)/'posters'/'aurora.png')
 def test_they_default_to_30_fps_in_both_places(self):
  self.assertEqual(m.fps_limit('aurora'),30)
  (Path(self.tmp.name)/'target').write_text('screensaver')
  self.assertEqual(sorted(i['id'] for i in m.web_scenes([])),['aurora','wave'])
 def test_a_users_conf_still_tunes_them(self):
  (Path(self.tmp.name)/'c').mkdir();(Path(self.tmp.name)/'c'/'wave.conf').write_text('fps=60\n')
  self.assertEqual(m.fps_limit('wave'),60)
  self.assertEqual(m.default_fps('wave'),30)
 def test_a_bundled_scene_of_the_same_name_gives_way(self):
  d=Path(self.tmp.name)/'b'/'wave';d.mkdir(parents=True);(d/'source.conf').write_text('name=Bundled\n');(d/'index.html').write_text('')
  self.assertEqual(m.locate('wave'),(self.web,True))
 def test_the_carousel_asks_omarchy_ambient_for_the_live_preview(self):
  with patch('os.execvp') as execvp:
   m.main(['--preview-web','aurora','DP-1','10,20,768,475','28'])
  execvp.assert_called_once_with(m.AMBIENT,[m.AMBIENT,'preview','aurora','DP-1','10,20,768,475','28'])
class SvgScenes(unittest.TestCase):
 """SVG scenes: folder scene.svg, loose <id>.svg, tie-breaking, posters, and kind='web'."""
 def setUp(self):
  self.tmp=tempfile.TemporaryDirectory();d=Path(self.tmp.name);self.web=d/'web';self.builtin=d/'b'
  self.patches=[patch.object(m,'CONFIG',d/'c'),patch.object(m,'SOURCE_DIRS',[self.builtin]),patch.object(m,'TARGET',d/'target'),
                patch.object(m,'WEB_DIR',self.web),patch.object(m,'WEB_POSTERS',d/'posters'),patch.object(m,'WEB_CACHE',d/'webcache')]
  for p in self.patches:p.start()
  (self.builtin/'kyoto').mkdir(parents=True)
  (self.builtin/'kyoto'/'source.conf').write_text('name=Kyoto Nocturne\npage=scene.svg\nfps=auto\norder=42\nplacements=background screensaver\n')
  (self.builtin/'kyoto'/'scene.svg').write_text('<svg><title>Kyoto Nocturne</title></svg>')
  (self.builtin/'kyoto'/'poster.jpg').write_bytes(b'jpg')
  (self.web/'lantern').mkdir(parents=True)
  (self.web/'lantern'/'scene.svg').write_text('<svg><title> Paper &amp; Lantern </title></svg>')
  (self.web/'both').mkdir(parents=True)
  (self.web/'both'/'index.html').write_text('<title>HTML Dir</title>')
  (self.web/'both'/'scene.svg').write_text('<svg><title>SVG Dir</title></svg>')
  (self.web/'crane.svg').write_text('<svg><title>Loose Crane</title></svg>')
  (self.web/'crane.jpg').write_bytes(b'jpg')
  (self.web/'tie.html').write_text('<title>HTML Loose</title>')
  (self.web/'tie.svg').write_text('<svg><title>SVG Loose</title></svg>')
  (self.web/'_helper.svg').write_text('<svg><title>Ignored</title></svg>')
 def tearDown(self):
  for p in self.patches:p.stop()
  self.tmp.cleanup()
 def test_svg_scenes_discover_with_web_kind_posters_and_html_tiebreak(self):
  web={i['id']:i for i in m.web_scenes([])}
  self.assertEqual(sorted(web),['both','crane','kyoto','lantern','tie'])
  self.assertEqual(web['kyoto']['kind'],'web')
  self.assertEqual(web['kyoto']['poster'],str(self.builtin/'kyoto'/'poster.jpg'))
  self.assertEqual(web['lantern']['label'],'Paper & Lantern')
  self.assertEqual(m.scene_settings('lantern')['page'],'scene.svg')
  self.assertEqual(web['both']['label'],'HTML Dir')
  self.assertEqual(m.scene_settings('both')['page'],'index.html')
  self.assertEqual(web['crane']['label'],'Loose Crane')
  self.assertEqual(web['crane']['poster'],str(self.web/'crane.jpg'))
  self.assertEqual(web['tie']['label'],'HTML Loose')
  self.assertEqual(m.scene_settings('tie')['page'],'tie.html')
  self.assertEqual(m.learned('kyoto'),[0,0])
  self.assertEqual(m.fps_limit('kyoto'),m.AUTO_FPS)
  self.assertEqual(m.fps_limit('lantern'),30)

class FiveCategoryClassification(unittest.TestCase):
 def setUp(self):
  self.tmp=tempfile.TemporaryDirectory();d=Path(self.tmp.name);self.d=d
  self.state=d/'state';self.omarchy_cfg=d/'omarchy_cfg';self.ambient_cfg=d/'ambient_cfg'
  self.bundled=d/'bundled';self.parallax=d/'parallax';self.images=d/'images';self.videos=d/'videos';self.web=d/'web'
  self.data=d/'data';self.cache=d/'cache'
  for folder in (self.state/'current/theme/backgrounds',self.omarchy_cfg/'backgrounds/tokyo-night',
                 self.ambient_cfg/'sources',self.bundled,self.parallax,self.images,self.videos,self.web,
                 self.data,self.cache):
   folder.mkdir(parents=True,exist_ok=True)
  (self.state/'current/theme.name').write_text('tokyo-night\n')
  self.patches=[
   patch.object(m,'STATE_DIR',self.state),
   patch.object(m,'OMARCHY_CONFIG',self.omarchy_cfg),
   patch.object(m,'CONFIG',self.ambient_cfg),
   patch.object(m,'SOURCE_DIRS',[self.bundled]),
   patch.object(m,'PARALLAX_DIR',self.parallax),
   patch.object(m,'IMAGES_DIR',self.images),
   patch.object(m,'VIDEOS_DIR',self.videos),
   patch.object(m,'WEB_DIR',self.web),
   patch.object(m,'DATA',self.data),
   patch.object(m,'CACHE',self.cache),
   patch.object(m,'TARGET',self.cache/'target'),
   patch.object(m,'RESOLUTION_UNDO',self.cache/'undo.json'),
   patch.object(m,'WEB_POSTERS',d/'web_posters'),
   patch.object(m,'WEB_CACHE',d/'web_cache'),
   patch.object(m,'IMAGE_SELECTOR_CACHE',d/'img_sel_cache'),
   patch.object(m,'gl_bin',return_value=Path('/bin/true')),
  ]
  for pt in self.patches:pt.start()
 def tearDown(self):
  for pt in self.patches:pt.stop()
  self.tmp.cleanup()
 def test_source_roots_places_parallax_before_web(self):
  roots=m.source_roots()
  self.assertLess(roots.index(self.parallax),roots.index(self.web))
  self.assertEqual(roots[0],self.ambient_cfg/'sources')
 def test_svg_web_re_matches_webkit_features_and_spares_static_layer_svg(self):
  webkit_svgs=[
   '<svg><script>alert(1)</script></svg>',
   '<svg><circle><animate attributeName="r" values="1;5" dur="2s"/></circle></svg>',
   '<svg><rect><set attributeName="opacity" to="0" begin="1s"/></rect></svg>',
   '<svg><style>@keyframes spin { to { transform: rotate(360deg); } }</style></svg>',
   '<svg><style>.ring { animation: pulse 3s infinite; }</style></svg>',
   '<svg><style>.ring { animation-name: pulse; }</style></svg>',
   '<svg><foreignObject width="100" height="100"></foreignObject></svg>',
   '<?xml-stylesheet type="text/css" href="x.css"?><svg></svg>',
   '<svg onload="init()"></svg>',
   '<svg><g onclick="tap()"></g></svg>',
   '<svg><g onmouseover="hover()"></g></svg>',
  ]
  for sample in webkit_svgs:
   with self.subTest(sample=sample):self.assertIsNotNone(m.SVG_WEB_RE.search(sample))
  static_svg='<svg viewBox="0 0 1920 1080"><style>.set-fill{fill:#1a1b26}</style><g id="layer-1"><path d="M0 0"/></g></svg>'
  self.assertIsNone(m.SVG_WEB_RE.search(static_svg))
 def test_disjoint_five_category_classification_and_gl_install_sh_copy(self):
  # 1. Images: theme stills + ~/.config/omarchy/backgrounds/<theme> + ~/Wallpapers/Images, deduped by realpath
  s1=self.state/'current/theme/backgrounds/1-tokyo.png';s1.write_bytes(b'png')
  s2=self.omarchy_cfg/'backgrounds/tokyo-night/2-harbor.webp';s2.write_bytes(b'webp')
  s3=self.images/'3-alley.avif';s3.write_bytes(b'avif')
  (self.images/'1-tokyo-dup.png').symlink_to(s1)

  # 2. Parallax: folder SVG with poster + loose SVG without poster (falls back to .svg path)
  kyoto=self.bundled/'kyoto-nocturne';kyoto.mkdir()
  (kyoto/'source.conf').write_text('name=Kyoto Nocturne\npage=scene.svg\norder=42\nplacements=background screensaver\n')
  (kyoto/'scene.svg').write_text('<svg><g id="ridge"/></svg>')
  (kyoto/'poster.jpg').write_bytes(b'jpg')
  loose_svg=self.parallax/'fuji-mist.svg'
  loose_svg.write_text('<svg><title>Fuji Mist</title><rect width="10" height="10"/></svg>')

  # 3. Animated SVGs / engine=web SVGs -> must classify as 'web', NOT 'parallax'
  anim_svg=self.parallax/'pulse-orb.svg'
  anim_svg.write_text('<svg><title>Pulse Orb</title><circle><animate attributeName="r"/></circle></svg>')
  forced_web_svg=self.bundled/'forced-svg';forced_web_svg.mkdir()
  (forced_web_svg/'source.conf').write_text('name=Forced Web SVG\npage=scene.svg\nengine=web\nplacements=background\n')
  (forced_web_svg/'scene.svg').write_text('<svg><rect/></svg>')

  # 4. Native GL scenes: crystal-drift copied into ~/.config/omarchy/ambient/sources (install.sh layout)
  # with byte-identical scene.js, and signal-field directly in bundled SOURCE_DIRS.
  for gid,title in [('crystal-drift','Crystal Drift'),('signal-field','Signal Field')]:
   bdir=self.bundled/gid;bdir.mkdir()
   (bdir/'source.conf').write_text(f'name={title}\norder=35\nplacements=background screensaver\n')
   (bdir/'index.html').write_text('<!doctype html>')
   (bdir/'scene.js').write_text(f'// official {gid} shader\n')
   (bdir/'poster.jpg').write_bytes(b'jpg')
  installed_cd=self.ambient_cfg/'sources/crystal-drift';installed_cd.mkdir(parents=True)
  for fname in ('source.conf','index.html','scene.js','poster.jpg'):
   (installed_cd/fname).write_bytes((self.bundled/'crystal-drift'/fname).read_bytes())

  # 5. Unpacked Amiga demo
  amiga_demo=self.data/'amiga/demos/14651-Faster_Than_Hell';amiga_demo.mkdir(parents=True)
  (amiga_demo/'config.json').write_text('{"title":"Faster Than Hell"}')
  (amiga_demo/'preview.png').write_bytes(b'png')

  # 6. Plain HTML web scene + video
  (self.web/'nebula.html').write_text('<title>Nebula Canvas</title>')
  vid=self.videos/'rain.mp4';vid.write_bytes(b'mp4')

  imgs=m.choices('images')
  par=m.choices('parallax')
  vids=m.choices('videos')
  anim=m.choices('animated')
  webs=m.choices('web')
  amigas=m.choices('amiga')

  self.assertEqual([i['id'] for i in imgs],[str(s1.resolve()),str(s2.resolve()),str(s3.resolve())])
  self.assertTrue(all(i['kind']=='image' for i in imgs))

  self.assertEqual([i['id'] for i in par],['kyoto-nocturne','fuji-mist'])
  self.assertEqual(par[0]['poster'],str(kyoto/'poster.jpg'))
  self.assertEqual(par[1]['poster'],str(loose_svg),'loose SVG without poster falls back to its own .svg path')

  self.assertEqual([i['id'] for i in vids],[str(vid.resolve())])

  gl_ids=[i['id'] for i in anim if i['kind']=='gl']
  audio_ids=[i['id'] for i in anim if i['kind']=='audio']
  self.assertEqual(gl_ids,['crystal-drift','signal-field'])
  self.assertEqual(len(audio_ids),len(json.loads(m.CATALOG.read_text())))
  self.assertEqual([i['id'] for i in anim if i['kind']=='amiga'],[])
  self.assertEqual([i['id'] for i in amigas],['14651-Faster_Than_Hell'])
  self.assertEqual(amigas[0]['category'],'amiga')
  self.assertEqual(amigas[0]['poster'],str(amiga_demo/'preview.png'))

  self.assertEqual([i['id'] for i in webs],['forced-svg','nebula','pulse-orb'])

  # Disjointness across all 6 categories
  sets=[{(i['kind'],i['id']) for i in bucket} for bucket in (imgs,par,vids,anim,webs,amigas)]
  total=sum(len(s) for s in sets)
  self.assertEqual(len(set().union(*sets)),total)

  # Modifying user's crystal-drift/scene.js demotes it from native gl -> web
  (installed_cd/'scene.js').write_text('// user edited three.js scene\n')
  self.assertNotIn('crystal-drift',[i['id'] for i in m.choices('animated')])
  self.assertIn('crystal-drift',[i['id'] for i in m.choices('web')])

  # Screensaver target filters out background-only web scenes
  (self.cache/'target').write_text('screensaver')
  self.assertNotIn('forced-svg',[i['id'] for i in m.choices('web')])

class VideosAndPosterTiers(unittest.TestCase):
 def setUp(self):
  self.tmp=tempfile.TemporaryDirectory();d=Path(self.tmp.name);self.d=d
  self.state=d/'state';self.omarchy_cfg=d/'omarchy_cfg';self.videos=d/'videos'
  self.cache=d/'cache';self.img_cache=d/'img_selector_cache'
  for folder in (self.state/'current/theme/backgrounds/loops',self.state/'current/theme/backgrounds/intros',
                 self.omarchy_cfg/'backgrounds/catppuccin/loops',self.videos,self.cache,self.img_cache):
   folder.mkdir(parents=True,exist_ok=True)
  (self.state/'current/theme.name').write_text('catppuccin\n')
  self.patches=[
   patch.object(m,'STATE_DIR',self.state),
   patch.object(m,'OMARCHY_CONFIG',self.omarchy_cfg),
   patch.object(m,'VIDEOS_DIR',self.videos),
   patch.object(m,'CACHE',self.cache),
   patch.object(m,'IMAGE_SELECTOR_CACHE',self.img_cache),
  ]
  for pt in self.patches:pt.start()
 def tearDown(self):
  for pt in self.patches:pt.stop()
  self.tmp.cleanup()
 def test_loops_vs_intros_orphan_rule_and_stem_realpath_dedupe(self):
  tbg=self.state/'current/theme/backgrounds'
  ubg=self.omarchy_cfg/'backgrounds/catppuccin'
  # 1-totoro: still + loop + same-stem top-level video + intro -> only loops/1-totoro.mp4 wins
  still1=tbg/'1-totoro.webp';still1.write_bytes(b'webp')
  loop1=tbg/'loops/1-totoro.mp4';loop1.write_bytes(b'loop')
  (tbg/'1-totoro.webm').write_bytes(b'dup-stem')
  (tbg/'intros/1-totoro.mp4').write_bytes(b'intro1')
  # 2-waves: still + paired intro (no loop) -> intro MUST be excluded
  (tbg/'2-waves.webp').write_bytes(b'webp')
  (tbg/'intros/2-waves.mp4').write_bytes(b'intro2')
  # 3-orphan-intro: intro with NO companion still and NO loop -> included
  orphan=tbg/'intros/3-orphan-intro.mp4';orphan.write_bytes(b'orphan')
  # User theme loop + direct clip + symlink in ~/Wallpapers/Videos (realpath deduped)
  uloop=ubg/'loops/custom-loop.mp4';uloop.write_bytes(b'uloop')
  uclip=ubg/'night-rain.mp4';uclip.write_bytes(b'uclip')
  (self.videos/'night-rain-link.mp4').symlink_to(uclip)
  vwall=self.videos/'ocean-drift.mp4';vwall.write_bytes(b'vwall')

  with patch.object(m.subprocess,'run') as sub_run:
   items=m.choices('videos')
   sub_run.assert_not_called()
  self.assertEqual(
   [i['id'] for i in items],
   [str(loop1.resolve()),str(orphan.resolve()),str(uloop.resolve()),str(uclip.resolve()),str(vwall.resolve())],
  )
  by_id={i['id']:i for i in items}
  # Tier 0 companion still found in parent backgrounds/ directory
  self.assertEqual(by_id[str(loop1.resolve())]['poster'],str(still1.resolve()))
  self.assertEqual(by_id[str(vwall.resolve())]['poster'],'')
  self.assertEqual(by_id[str(vwall.resolve())]['media'],str(vwall.resolve()))
 def test_tier0_tier1_md5_and_ambient_sha1_poster_resolution(self):
  # Tier 0 sibling image
  v0=self.videos/'0-forest.mp4';v0.write_bytes(b'v0')
  s0=self.videos/'0-forest.jpg';s0.write_bytes(b'jpg0')
  # Tier 1a stock image-selector MD5 cache
  v1=self.videos/'1-city.mp4';v1.write_bytes(b'v1data')
  r1=str(v1.resolve());st1=v1.stat()
  import hashlib as _hl
  md5_key=_hl.md5(f'{r1}\t{st1.st_size}:{int(st1.st_mtime)}'.encode()).hexdigest()
  md5_poster=self.img_cache/f'{md5_key}.jpg';md5_poster.write_bytes(b'md5jpg')
  # Tier 1b Ambient video-posters SHA1 cache
  v2=self.videos/'2-space.mp4';v2.write_bytes(b'v2data')
  sha_poster=m.video_poster_cache_path(v2)
  sha_poster.parent.mkdir(parents=True,exist_ok=True);sha_poster.write_bytes(b'shajpg')
  # Uncached miss
  v3=self.videos/'3-uncached.mp4';v3.write_bytes(b'v3data')

  by_id={i['id']:i for i in m.choices('videos')}
  self.assertEqual(by_id[str(v0.resolve())]['poster'],str(s0.resolve()))
  self.assertEqual(by_id[str(v1.resolve())]['poster'],str(md5_poster))
  self.assertEqual(by_id[str(v2.resolve())]['poster'],str(sha_poster))
  self.assertEqual(by_id[str(v3.resolve())]['poster'],'')
 def test_cache_posters_concurrency_gate_and_streaming(self):
  mem_lo=self.d/'mem_lo';mem_lo.write_text('MemTotal:        2048000 kB\n')
  mem_edge=self.d/'mem_edge';mem_edge.write_text('MemTotal:        2621440 kB\n')
  mem_hi=self.d/'mem_hi';mem_hi.write_text('MemTotal:        8192000 kB\n')
  with patch.object(m,'MEMINFO_PATH',mem_lo):self.assertEqual(m.poster_worker_concurrency(),1)
  with patch.object(m,'MEMINFO_PATH',mem_edge):self.assertEqual(m.poster_worker_concurrency(),1)
  with patch.object(m,'MEMINFO_PATH',mem_hi):self.assertEqual(m.poster_worker_concurrency(),2)

  v=self.videos/'uncached.mp4';v.write_bytes(b'video-bytes')
  def fake_run(cmd,**kw):
   out_idx=cmd.index('-o')+1
   Path(cmd[out_idx]).write_bytes(b'jpeg-768')
   return unittest.mock.MagicMock(returncode=0)
  with patch.object(m,'MEMINFO_PATH',mem_lo),patch('shutil.which',side_effect=lambda b:'/usr/bin/ffmpegthumbnailer' if b=='ffmpegthumbnailer' else None),patch.object(m.subprocess,'run',side_effect=fake_run),patch('builtins.print') as say:
   m.main(['--cache-posters'])
  expected=m.video_poster_cache_path(v)
  self.assertTrue(expected.is_file())
  say.assert_called_once_with(f'{v.resolve()}\t{expected}',flush=True)

class ThemeIndexerAndLifecycle(unittest.TestCase):
 def setUp(self):
  self.tmp=tempfile.TemporaryDirectory();d=Path(self.tmp.name);self.d=d
  self.state=d/'state';self.user_themes=d/'user_themes';self.stock_themes=d/'stock_themes'
  self.theme_cache=d/'theme_cache';self.cache=d/'cache'
  for folder in (self.state/'current',self.user_themes,self.stock_themes,self.theme_cache/'previews',self.cache):
   folder.mkdir(parents=True,exist_ok=True)
  (self.state/'current/theme.name').write_text('tokyo-night\n')
  self.patches=[
   patch.object(m,'STATE_DIR',self.state),
   patch.object(m,'USER_THEMES_DIR',self.user_themes),
   patch.object(m,'SYSTEM_THEMES_DIR',self.stock_themes),
   patch.object(m,'THEME_SELECTOR_CACHE',self.theme_cache),
   patch.object(m,'CACHE',self.cache),
  ]
  for pt in self.patches:pt.start()
 def tearDown(self):
  for pt in self.patches:pt.stop()
  self.tmp.cleanup()
 def test_theme_indexer_swatches_hardware_filter_deletable_and_13_col_tsv(self):
  # 1. Stock active dark theme (Omarchy 4.x colors.toml + cached preview)
  tn=self.stock_themes/'tokyo-night';tn.mkdir()
  (tn/'colors.toml').write_text(
   'mode = "dark"\naccent = "#7aa2f7"\nbackground = "#1a1b26"\nforeground = "#a9b1d6"\n'
   'red = "#f7768e"\ngreen = "#9ece6a"\nyellow = "#e0af68"\nmagenta = "#ad8ee6"\n'
  )
  (tn/'preview.png').write_bytes(b'png')
  cached_tn=self.theme_cache/'previews/tokyo-night.png';cached_tn.symlink_to(tn/'preview.png')

  # 2. Stock hardware-gated theme (filtered out unless device-tree matches)
  hw=self.stock_themes/'anduril-bluechip';hw.mkdir()
  (hw/'hardware').write_text('anduril,bluechip\n')
  (hw/'colors.toml').write_text('mode = "dark"\nbackground = "#0a0b0c"\nforeground = "#d6d4cd"\naccent = "#3d7bff"\n')

  # 3. User extra light theme with alacritty.toml fallback -> deletable=1
  ut=self.user_themes/'solar-paper';(ut/'backgrounds').mkdir(parents=True)
  (ut/'backgrounds/01-paper.jpg').write_bytes(b'jpg')
  (ut/'alacritty.toml').write_text(
   '[colors.primary]\nbackground = "0xfffcf0"\nforeground = "#100f0f"\n'
   '[colors.normal]\nred = "#d14d41"\ngreen = "#879a39"\nyellow = "#d0a215"\nblue = "#205ea6"\nmagenta = "#ce5d97"\n'
  )

  # 4. User directory shadowing a stock theme -> deletable=0
  st_cat=self.stock_themes/'catppuccin';st_cat.mkdir()
  (st_cat/'colors.toml').write_text('mode = "dark"\nbackground = "#1e1e2e"\nforeground = "#cdd6f4"\naccent = "#89b4fa"\n')
  u_cat=self.user_themes/'catppuccin';u_cat.mkdir()
  (u_cat/'colors.toml').write_text('mode = "dark"\nbackground = "#11111b"\nforeground = "#cdd6f4"\naccent = "#cba6f7"\n')

  # 5. User symlinked working-copy theme -> deletable=0
  ext_dir=self.d/'dev_theme';ext_dir.mkdir()
  (ext_dir/'colors.toml').write_text('color0 = "#101010"\ncolor7 = "#eeeeee"\ncolor1 = "#ff0000"\ncolor2 = "#00ff00"\ncolor3 = "#ffff00"\ncolor4 = "#0000ff"\ncolor5 = "#ff00ff"\n')
  (self.user_themes/'dev-linked').symlink_to(ext_dir)

  with patch.object(m,'_device_tree_compatibles',return_value=set()):
   themes=m.list_themes()
   tsv=m.format_themes_tsv(themes)

  by_id={t['id']:t for t in themes}
  self.assertEqual(sorted(by_id),['catppuccin','dev-linked','solar-paper','tokyo-night'])

  # Verify 7-token swatches, mode, active, preview, deletable
  self.assertTrue(by_id['tokyo-night']['active'])
  self.assertFalse(by_id['tokyo-night']['deletable'])
  self.assertEqual(by_id['tokyo-night']['preview'],str(cached_tn))
  self.assertEqual(
   (by_id['tokyo-night']['mode'],by_id['tokyo-night']['bg'],by_id['tokyo-night']['fg'],by_id['tokyo-night']['accent'],
    by_id['tokyo-night']['sw1'],by_id['tokyo-night']['sw2'],by_id['tokyo-night']['sw3'],by_id['tokyo-night']['sw4']),
   ('dark','#1a1b26','#a9b1d6','#7aa2f7','#f7768e','#9ece6a','#e0af68','#ad8ee6'),
  )

  self.assertTrue(by_id['solar-paper']['deletable'])
  self.assertEqual(by_id['solar-paper']['mode'],'light')
  self.assertEqual(by_id['solar-paper']['bg'],'#fffcf0')
  self.assertEqual(by_id['solar-paper']['accent'],'#205ea6')
  self.assertEqual(by_id['solar-paper']['preview'],str(ut/'backgrounds/01-paper.jpg'))

  self.assertFalse(by_id['catppuccin']['deletable'],'user override shadowing stock theme is not deletable')
  self.assertEqual(by_id['catppuccin']['accent'],'#cba6f7','user override colors win over stock')
  self.assertFalse(by_id['dev-linked']['deletable'],'symlinked dev theme is not deletable')

  # Verify 13-column TSV format via CLI --list-themes --tsv
  rows=tsv.splitlines()
  self.assertEqual(len(rows),4)
  for row in rows:
   cols=row.split('\t')
   self.assertEqual(len(cols),13)
   for swatch in cols[6:13]:
    self.assertRegex(swatch,r'^#[0-9a-f]{6}$')

  # Hardware device-tree match unlocks hardware theme
  with patch.object(m,'_device_tree_compatibles',return_value={'anduril,bluechip'}):
   self.assertIn('anduril-bluechip',[t['id'] for t in m.list_themes()])

  # --apply-theme & --delete-theme guard enforcement
  cached_solar=self.theme_cache/'previews/solar-paper.jpg';cached_solar.symlink_to(ut/'backgrounds/01-paper.jpg')
  (self.cache/'snapshot-themes.tsv').write_text(tsv+'\n')
  with patch.object(m,'run') as run:
   m.main(['--apply-theme','Tokyo Night'])
   run.assert_called_once_with('omarchy-theme-set','tokyo-night')
   run.reset_mock()
   # When a live Ambient scene/video is active, --apply-theme stops it first.
   amb_state=m._state_dir()/'ambient';amb_state.parent.mkdir(parents=True,exist_ok=True);amb_state.write_text('video\n')
   with patch.object(m._mod('subprocess'),'run') as sp_run:
    m.main(['--apply-theme','Tokyo Night'])
    sp_run.assert_called_once()
    self.assertEqual(sp_run.call_args.args[0],[m.AMBIENT,'stop'])
   amb_state.unlink()
   run.assert_called_once_with('omarchy-theme-set','tokyo-night')
   run.reset_mock()
   for protected in ('tokyo-night','catppuccin','dev-linked','../escape'):
    with self.assertRaises(ValueError):m.main(['--delete-theme',protected])
   run.assert_not_called()
   m.main(['--delete-theme','solar-paper'])
   run.assert_called_once_with('omarchy-theme-remove','solar-paper')
   self.assertFalse(cached_solar.exists())
   self.assertFalse((self.cache/'snapshot-themes.tsv').exists())

 def test_theme_jpeg_thumb_cache_hit_stale_pil_ffmpeg_warm_and_delete(self):
  import os
  tn=self.stock_themes/'catppuccin';tn.mkdir()
  (tn/'colors.toml').write_text('mode = "dark"\nbackground = "#1e1e2e"\nforeground = "#cdd6f4"\naccent = "#89b4fa"\n')
  src_png=tn/'preview.png';src_png.write_bytes(b'2560x1440-png')
  cached_link=self.theme_cache/'previews/catppuccin.png';cached_link.symlink_to(src_png)

  ut=self.user_themes/'rose-custom';ut.mkdir()
  (ut/'colors.toml').write_text('mode = "light"\nbackground = "#faf4ed"\nforeground = "#575279"\naccent = "#d7827e"\n')
  ut_png=ut/'preview.png';ut_png.write_bytes(b'user-png')

  # 1. Cold miss: list_themes() returns original preview path and NEVER invokes PIL or subprocess.
  with patch.object(m,'_load_pil_image') as pil_spy,patch.object(m.subprocess,'run') as sub_spy:
   by_id={t['id']:t for t in m.list_themes()}
   pil_spy.assert_not_called()
   sub_spy.assert_not_called()
  self.assertEqual(by_id['catppuccin']['preview'],str(cached_link))
  self.assertEqual(by_id['rose-custom']['preview'],str(ut_png))

  # 2. In-process PIL generation via --cache-theme-thumbs (RGBA -> RGB 400x225 JPEG quality=84, zero forks).
  saved_calls=[]
  class FakeImg:
   def __init__(self,mode='RGBA',size=(2560,1440)):
    self.mode=mode;self.size=size;self.info={}
   def __enter__(self):return self
   def __exit__(self,*a):return False
   def load(self):pass
   def convert(self,mode):return FakeImg(mode,self.size)
   def split(self):return ('r','g','b','a')
   def paste(self,im,mask=None):pass
   def crop(self,box):return FakeImg(self.mode,(box[2]-box[0],box[3]-box[1]))
   def resize(self,size,resample=None,reducing_gap=None):return FakeImg('RGB',size)
   def save(self,dest,format=None,quality=None,optimize=None):
    saved_calls.append((self.size,format,quality))
    Path(dest).write_bytes(b'\xff\xd8\xffpil-400x225')
  class FakePilModule:
   LANCZOS=1
   @staticmethod
   def open(path):return FakeImg('RGBA',(2560,1600))
   @staticmethod
   def new(mode,size,color):return FakeImg(mode,size)

  emitted=[]
  with patch.object(m,'_load_pil_image',return_value=FakePilModule),patch.object(m.subprocess,'run') as sub_spy,patch('builtins.print',side_effect=lambda s,**kw:emitted.append(s)):
   m.main(['--cache-theme-thumbs'])
   sub_spy.assert_not_called()
  cat_jpg=self.cache/'themes/catppuccin.jpg'
  rose_jpg=self.cache/'themes/rose-custom.jpg'
  self.assertTrue(cat_jpg.is_file())
  self.assertTrue(rose_jpg.is_file())
  self.assertEqual(saved_calls,[((1536,864),'JPEG',88),((1536,864),'JPEG',88)])
  self.assertEqual(sorted(emitted),[f'catppuccin\t{cat_jpg}',f'rose-custom\t{rose_jpg}'])
  self.assertEqual([p.name for p in (self.cache/'themes').iterdir() if p.name.endswith('.tmp')],[])

  # Fresh cache hit in list_themes() and no-op on second --cache-theme-thumbs call.
  by_id={t['id']:t for t in m.list_themes()}
  self.assertEqual(by_id['catppuccin']['preview'],str(cat_jpg))
  self.assertEqual(by_id['rose-custom']['preview'],str(rose_jpg))
  with patch.object(m,'_load_pil_image',return_value=FakePilModule),patch('builtins.print') as say:
   m.main(['--cache-theme-thumbs'])
   say.assert_not_called()

  # 3. Stale source mtime and 0-byte thumb both fall back immediately to original preview.
  future_ns=cat_jpg.stat().st_mtime_ns+5_000_000_000
  os.utime(src_png,ns=(future_ns,future_ns))
  rose_jpg.write_bytes(b'')
  by_id={t['id']:t for t in m.list_themes()}
  self.assertEqual(by_id['catppuccin']['preview'],str(cached_link),'stale thumb falls back to source preview')
  self.assertEqual(by_id['rose-custom']['preview'],str(ut_png),'empty 0-byte thumb falls back to source preview')

  # 4. ffmpeg fallback via --cache-posters (low RAM <= 2.5 GiB -> concurrency 1) regenerates stale/empty thumbs.
  mem_lo=self.d/'mem_lo';mem_lo.write_text('MemTotal:        1887436 kB\n')
  (self.cache/'snapshot-themes.tsv').write_text('stale\n')
  ffmpeg_cmds=[]
  def fake_ffmpeg(cmd,**kw):
   ffmpeg_cmds.append(cmd)
   Path(cmd[-1]).write_bytes(b'\xff\xd8\xffffmpeg-400x225')
   return unittest.mock.MagicMock(returncode=0)
  emitted_ff=[]
  with patch.object(m,'MEMINFO_PATH',mem_lo),patch.object(m,'_load_pil_image',return_value=None),patch('shutil.which',side_effect=lambda b:'/usr/bin/ffmpeg' if b=='ffmpeg' else None),patch.object(m.subprocess,'run',side_effect=fake_ffmpeg),patch('builtins.print',side_effect=lambda s,**kw:emitted_ff.append(s)):
   m.main(['--cache-posters'])
  self.assertEqual(len(ffmpeg_cmds),2)
  self.assertIn('scale=768:432:force_original_aspect_ratio=increase,crop=768:432:exact=1,format=yuvj420p',ffmpeg_cmds[0])
  self.assertEqual(sorted(emitted_ff),[f'catppuccin\t{cat_jpg}',f'rose-custom\t{rose_jpg}'])
  by_id={t['id']:t for t in m.list_themes()}
  self.assertEqual(by_id['catppuccin']['preview'],str(cat_jpg))
  self.assertIn(str(cat_jpg),(self.cache/'snapshot-themes.tsv').read_text())

  # Real end-to-end ffmpeg 400x225 JPEG SOF0 dimension check when ffmpeg is installed.
  import shutil as _sh, struct, zlib
  if _sh.which('ffmpeg'):
   def _chunk(tag,data):
    return struct.pack('>I',len(data))+tag+data+struct.pack('>I',zlib.crc32(tag+data)&0xffffffff)
   raw_scan=b''.join(b'\x00'+b'\x1e\x1e\x2e\xff'*64 for _ in range(36))
   src_png.write_bytes(b'\x89PNG\r\n\x1a\n'+_chunk(b'IHDR',struct.pack('>IIBBBBB',64,36,8,6,0,0,0))+_chunk(b'IDAT',zlib.compress(raw_scan))+_chunk(b'IEND',b''))
   cat_jpg.unlink()
   with patch.object(m,'_load_pil_image',return_value=None),patch('builtins.print'):
    m.main(['--cache-theme-thumbs'])
   jpg_bytes=cat_jpg.read_bytes()
   self.assertTrue(jpg_bytes.startswith(b'\xff\xd8\xff'))
   idx,dims=2,None
   while idx<len(jpg_bytes):
    while idx<len(jpg_bytes) and jpg_bytes[idx]==0xff:idx+=1
    marker=jpg_bytes[idx];idx+=1
    if marker in (0xd8,0xd9):continue
    seg_len=struct.unpack('>H',jpg_bytes[idx:idx+2])[0]
    if marker in (0xc0,0xc1,0xc2):
     jh,jw=struct.unpack('>HH',jpg_bytes[idx+3:idx+7]);dims=(jw,jh);break
    idx+=seg_len
   self.assertEqual(dims,(1536,864))
   with patch.object(m,'mem_total_kb',return_value=1887436):
    self.assertEqual(m._theme_thumb_spec(),(768,432,84,'5'))

  # 5. --warm-cache populates missing theme JPEG thumbs BEFORE writing snapshot-themes.tsv.
  cat_jpg.unlink()
  (self.cache/'snapshot-themes.tsv').unlink()
  with patch.object(m,'_load_pil_image',return_value=FakePilModule):
   m.main(['--warm-cache'])
  self.assertTrue(cat_jpg.is_file())
  self.assertIn(str(cat_jpg),(self.cache/'snapshot-themes.tsv').read_text())

  # 6. --delete-theme cleans up ~/.cache/omarchy/ambient-selector/themes/<tid>.jpg.
  with patch.object(m,'run') as run:
   m.main(['--delete-theme','rose-custom'])
   run.assert_called_once_with('omarchy-theme-remove','rose-custom')
  self.assertFalse(rose_jpg.exists())
  self.assertTrue(cat_jpg.is_file())

class CliVerbsSnapshotsAndListScript(unittest.TestCase):
 def setUp(self):
  self.tmp=tempfile.TemporaryDirectory();d=Path(self.tmp.name);self.d=d
  self.state=d/'state';self.omarchy_cfg=d/'omarchy_cfg';self.ambient_cfg=d/'ambient_cfg'
  self.bundled=d/'bundled';self.parallax=d/'parallax';self.images=d/'images';self.videos=d/'videos';self.web=d/'web'
  self.user_themes=d/'user_themes';self.stock_themes=d/'stock_themes';self.cache=d/'cache';self.data=d/'data'
  for folder in (self.state/'current/theme/backgrounds',self.omarchy_cfg,self.ambient_cfg/'sources',
                 self.bundled,self.parallax,self.images,self.videos,self.web,self.user_themes,
                 self.stock_themes/'tokyo-night',self.cache,self.data):
   folder.mkdir(parents=True,exist_ok=True)
  (self.state/'current/theme.name').write_text('tokyo-night\n')
  (self.stock_themes/'tokyo-night/colors.toml').write_text('mode = "dark"\nbackground = "#1a1b26"\nforeground = "#a9b1d6"\naccent = "#7aa2f7"\n')
  self.img=self.images/'sunrise.png';self.img.write_bytes(b'png')
  self.vid=self.videos/'waves.mp4';self.vid.write_bytes(b'mp4')
  self.svg=self.parallax/'torii.svg';self.svg.write_text('<svg><title>Torii Gate</title></svg>')
  self.page=self.web/'aurora.html';self.page.write_text('<title>Aurora Web</title>')
  cd=self.bundled/'crystal-drift';cd.mkdir()
  (cd/'source.conf').write_text('name=Crystal Drift\nfps=auto\nplacements=background screensaver\n')
  (cd/'index.html').write_text('<!doctype html>');(cd/'scene.js').write_text('// gl\n')
  self.patches=[
   patch.object(m,'STATE_DIR',self.state),
   patch.object(m,'OMARCHY_CONFIG',self.omarchy_cfg),
   patch.object(m,'CONFIG',self.ambient_cfg),
   patch.object(m,'SOURCE_DIRS',[self.bundled]),
   patch.object(m,'PARALLAX_DIR',self.parallax),
   patch.object(m,'IMAGES_DIR',self.images),
   patch.object(m,'VIDEOS_DIR',self.videos),
   patch.object(m,'WEB_DIR',self.web),
   patch.object(m,'USER_THEMES_DIR',self.user_themes),
   patch.object(m,'SYSTEM_THEMES_DIR',self.stock_themes),
   patch.object(m,'THEME_SELECTOR_CACHE',d/'theme_cache'),
   patch.object(m,'IMAGE_SELECTOR_CACHE',d/'img_cache'),
   patch.object(m,'CACHE',self.cache),
   patch.object(m,'DATA',self.data),
   patch.object(m,'TARGET',self.cache/'target'),
   patch.object(m,'RESOLUTION_UNDO',self.cache/'undo.json'),
   patch.object(m,'gl_bin',return_value=Path('/bin/true')),
  ]
  for pt in self.patches:pt.start()
 def tearDown(self):
  for pt in self.patches:pt.stop()
  self.tmp.cleanup()
 def test_preview_list_all_11_col_tsv_and_warm_cache(self):
  captured=[]
  with patch('builtins.print',side_effect=lambda s:captured.append(s)):
   m.main(['--preview-list','all','--tuning'])
  rows=captured[0].splitlines()
  seen_cats=[]
  for r in rows:
   cols=r.split('\t')
   self.assertEqual(len(cols),11)
   if not seen_cats or seen_cats[-1]!=cols[10]:seen_cats.append(cols[10])
  self.assertEqual(seen_cats,['images','parallax','videos','animated','web'])

  m.main(['--warm-cache'])
  bg_snap=self.cache/'snapshot-backgrounds.tsv'
  th_snap=self.cache/'snapshot-themes.tsv'
  self.assertTrue(bg_snap.is_file())
  self.assertTrue(th_snap.is_file())
  self.assertEqual(bg_snap.read_text().strip(),captured[0])
  self.assertEqual(len(th_snap.read_text().strip().split('\t')),13)
  self.assertEqual([p.name for p in self.cache.iterdir() if p.name.endswith('.tmp')],[])
 def test_current_tab_routes_all_five_categories(self):
  cases=[
   ('none','images'),
   (f'video {self.vid}','videos'),
   ('torii','parallax'),
   ('crystal-drift','animated'),
   ('neon-city','animated'),
   ('ttfx fx:bars','animated'),
   ('amiga 14651-Demo','amiga'),
   ('aurora','web'),
  ]
  for status,expected in cases:
   with self.subTest(status=status),patch.object(m,'capture',return_value=status),patch('builtins.print') as say:
    m.main(['--current-tab'])
    say.assert_called_once_with(expected)
  # When status is none but current/background symlink points to a video file -> 'videos'
  (self.state/'current/background').symlink_to(self.vid)
  with patch.object(m,'capture',return_value='none'),patch('builtins.print') as say:
   m.main(['--current-tab']);say.assert_called_once_with('videos')
 def test_apply_across_categories_preview_video_and_themes_open(self):
  with patch.object(m,'run') as run:
   m.main(['--apply','images',str(self.img.resolve())])
   self.assertEqual(run.call_args.args,(m.AMBIENT,'set-background',Path(self.img.resolve())))
   self.assertEqual(run.call_args.kwargs['env']['OMARCHY_AMBIENT_NO_LOOP'],'1')
   run.reset_mock()

   m.main(['--apply','videos',str(self.vid.resolve())])
   run.assert_called_once_with(m.AMBIENT,'set-background',Path(self.vid.resolve()))
   run.reset_mock()

   m.main(['--apply','parallax','torii','1','60'])
   run.assert_called_once_with(m.AMBIENT,'start','torii','')
   self.assertEqual(m.resolution_steps('torii'),1)
   self.assertEqual(m.fps_limit('torii'),60)
   run.reset_mock()

   (self.cache/'target').write_text('screensaver')
   m.main(['--apply','animated','crystal-drift'])
   run.assert_called_once_with(m.AMBIENT,'screensaver','--set','crystal-drift','')
   self.assertFalse((self.cache/'target').exists())
   run.reset_mock()

   demo=self.data/'amiga/demos/14651-Demo';demo.mkdir(parents=True)
   (demo/'config.json').write_text('{"title":"Demo"}')
   amiga_out=[]
   with patch('builtins.print',side_effect=lambda s:amiga_out.append(s)):
    m.main(['--preview-list','amiga','--tuning'])
   self.assertEqual(amiga_out[0].split('\t')[0],'amiga')
   self.assertEqual(amiga_out[0].split('\t')[10],'amiga')
   m.main(['--apply','amiga','14651-Demo'])
   run.assert_called_once_with(m.AMBIENT,'start','amiga','14651-Demo')
   run.reset_mock()

   es_out=[]
   with patch('builtins.print',side_effect=lambda s:es_out.append(s)):
    m.main(['--energy-saver-get'])
   self.assertEqual(es_out,['1'])
   (self.ambient_cfg/'energy-saver').write_text('off\n')
   es_out.clear()
   with patch('builtins.print',side_effect=lambda s:es_out.append(s)):
    m.main(['--energy-saver-get'])
   self.assertEqual(es_out,['0'])
   m.main(['--energy-saver'])
   run.assert_called_once_with(m.AMBIENT,'energy-saver','toggle')

  with patch('os.execvp') as execvp:
   m.main(['--preview-video',str(self.vid),'DP-1','10,20,768,475','28'])
   execvp.assert_called_once_with(m.AMBIENT,[m.AMBIENT,'preview','video','DP-1','10,20,768,475','28',str(self.vid)])

  with patch.object(m,'succeeds',return_value=True) as ok,patch.object(m,'run') as run:
   m.main(['themes'])
   ok.assert_called_once_with('omarchy-shell','-q','avillagran.ambient-selector','toggleThemes')
   run.assert_not_called()
 def test_list_sh_forwards_all_themes_and_specific_categories(self):
  import shutil, subprocess as sp
  bindir=self.d/'bin';bindir.mkdir()
  shutil.copy(Path(__file__).resolve().parent/'live-preview/bin/list.sh',bindir/'list.sh')
  stub=bindir/'select'
  stub.write_text('#!/bin/bash\nprintf "%s\\n" "$*"\n');stub.chmod(0o755)
  (bindir/'list.sh').chmod(0o755)
  self.assertEqual(sp.check_output([str(bindir/'list.sh')],text=True).strip(),'--preview-list all --tuning')
  self.assertEqual(sp.check_output([str(bindir/'list.sh'),'background'],text=True).strip(),'--preview-list all --tuning')
  self.assertEqual(sp.check_output([str(bindir/'list.sh'),'backgrounds'],text=True).strip(),'--preview-list all --tuning')
  self.assertEqual(sp.check_output([str(bindir/'list.sh'),'themes'],text=True).strip(),'--list-themes --tsv')
  self.assertEqual(sp.check_output([str(bindir/'list.sh'),'parallax'],text=True).strip(),'--preview-list parallax --tuning')
if __name__=='__main__':unittest.main()
