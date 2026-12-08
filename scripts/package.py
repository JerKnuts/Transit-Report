from pathlib import Path
import shutil,zipfile,json
r=Path(__file__).resolve().parents[1];v=(r/'VERSION').read_text(encoding="utf-8").strip();out=r/'dist';out.mkdir(exist_ok=True)
# Temporary staging lives only inside this repository's ignored build folder.
p=r/'build/package'
assert p.resolve().parent==(r/'build').resolve()
if p.exists():shutil.rmtree(p)
p.mkdir(parents=True,exist_ok=True)
def copy(a,b):
 b=p/b;b.parent.mkdir(parents=True,exist_ok=True);shutil.copy2(r/a,b)
for art in (r/'assets/extra-artwork/runtime').glob('*.swf'):
 if art.name in {'background-survey-sweep.swf','badge-jump-gate.swf','badge-signal-star.swf'}:copy(art.relative_to(r),Path('Core/Interface/TransitReport/Defaults')/art.name)
for art in (r/'assets/themes').rglob('*.swf'):copy(art.relative_to(r),Path('Core/Interface/TransitReport/Defaults')/art.name)
shutil.copytree(r/'installer/fomod',p/'fomod',dirs_exist_ok=True)
copy('assets/audio/Far Horizon.wav','Core/Interface/TransitReport/Audio/Far Horizon.wav')
for theme in sorted((r/'assets/themes').iterdir()):
 if theme.is_dir():
  track=theme.name+'.wav'
  copy(Path('assets/audio/factions')/track,Path('Core/Interface/TransitReport/Audio/Factions')/track)
for f in (r/'build/ui/loading').glob('*.swf'):copy(f.relative_to(r),Path('Core/Interface')/f.name)
assert (p/'Core/Interface/loadingmenu.swf').is_file(),'Run build-ui.ps1 first'
# xmake only rewrites the version resource at configure time, so a stale plugin is possible.
assert (v+'.0').encode('utf-16-le') in (r/'native/staged/SFSE/Plugins/LSCNativeBridge.dll').read_bytes(),f'Plugin is not version {v}: reconfigure with xmake f -c and rebuild'
copy('native/staged/SFSE/Plugins/LSCNativeBridge.dll','Core/SFSE/Plugins/LSCNativeBridge.dll')
for name in ['mainmenu_settingspanel.swf','settingspanel.swf','settingspanel_lrg.swf']:
 copy(Path('build/ui/gameplay')/name,Path('Options/Gameplay/Interface')/name)
assert len(list((p/'Options/Gameplay/Interface').glob('*.swf')))==3
copy('src/osf/loading-screen-configurator.json','Options/OSF/SFSE/Plugins/OSF/Settings/schemas/loading-screen-configurator.json')
for name,value in [('OSF','osf'),('Gameplay','gameplay')]:
 f=p/'Options'/name/'SFSE/Plugins/TransitReportBackend.ini';f.parent.mkdir(parents=True,exist_ok=True);f.write_text('[Settings]\nBackend='+value+'\n', encoding="utf-8")
shutil.copytree(r/'src/custom-artwork',p/'Core/Docs/Transit Report/Artwork',dirs_exist_ok=True)
for f in ['README.md','CHANGELOG.md','LICENSE','EXCEPTIONS','THIRD_PARTY_NOTICES.md']:copy(f,Path('Core/Docs/Transit Report')/f)
copy('RELEASE_VALIDATION.md','Core/Docs/Transit Report/RELEASE_VALIDATION.md')
for f in ['INSTALL.md','BUILD.md','PANEL_BRIDGE_TEST.md']:copy(Path('docs')/f,Path('Core/Docs/Transit Report/docs')/f)
shutil.copytree(r/'docs/licenses',p/'Core/Docs/Transit Report/Licenses',dirs_exist_ok=True)
from configure_installer import configure
configure(p,r/'src/settings-catalog.json')
(p/'Core/build-info.json').write_text(json.dumps({'product':'Transit Report','version':v,'settings_backends':['osf','gameplay','installer'],'custom_artwork':True,'themes':['individual','constellation','crimson-fleet','freestar-collective','house-varuun','ryujin-industries','trackers-alliance','united-colonies'],'source_folder':'Documents/My Games/Starfield/Transit Report/Artwork','final_merged_build_in_game_tested':False},indent=2),encoding='utf-8')
with zipfile.ZipFile(out/f'Transit Report {v}.zip','w',zipfile.ZIP_DEFLATED) as z:
 for f in p.rglob('*'):
  if f.is_file():z.write(f,f.relative_to(p))
print(out/f'Transit Report {v}.zip')
