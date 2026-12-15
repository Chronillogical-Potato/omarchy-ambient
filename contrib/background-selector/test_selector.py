import importlib.util, json, tempfile, unittest
from unittest.mock import patch
from pathlib import Path
p=Path(__file__).with_name('background_selector.py');s=importlib.util.spec_from_file_location('ambient_background_selector',p);m=importlib.util.module_from_spec(s);s.loader.exec_module(m)
# Scene files come only from what a test sets up, never from this machine.
m.SOURCE_DIRS=[]
m.CONFIG=Path('/nonexistent/omarchy-ambient-selector-test')
m.WEB_DIR=Path('/nonexistent/omarchy-ambient-selector-test-web')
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
if __name__=='__main__':unittest.main()
