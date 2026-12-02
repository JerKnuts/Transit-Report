from pathlib import Path
import json,re,struct,sys
sys.path.insert(0,'scripts');from artwork_swf import read_swf
catalog=json.loads(Path('src/settings-catalog.json').read_text(encoding='utf-8'));d=next(d for d in catalog if d['key']=='theme');assert d['values']==[0,1,2,3,4,5,6,7,8];assert d['labels']==['Individual selections','Constellation','Crimson Fleet','Freestar Collective',"House Va'ruun",'Ryujin Industries','Trackers Alliance','United Colonies','Random Each Load'];assert d['default']==8
schema=json.loads(Path('src/osf/loading-screen-configurator.json').read_text(encoding='utf-8'));s=next(d for d in [item for group in schema['groups'].values() for item in group] if d['key']=='theme');assert list(s['options'])==['individual','constellation','crimson-fleet','freestar-collective','house-varuun','ryujin-industries','trackers-alliance','united-colonies','random'];assert list(s['options'].values())==d['labels']
native=Path('native/src/LSCSettings.inl').read_text(encoding='utf-8');assert 'if(value=="crimson-fleet")next["theme"]=2;' in native
themes = ('constellation','crimson-fleet','freestar-collective','house-varuun','ryujin-industries','trackers-alliance','united-colonies')
for theme in themes:
 for suffix,frames in [('coin',180),('wallpaper',1)]:
  _,_,tags=read_swf(Path('assets/themes')/theme/(theme+'-'+suffix+'.swf'));assert sum(c==1 for c,d in tags)==frames;assert not any(c in (12,59,82) for c,d in tags)
for theme in themes:
    folder = Path('assets/themes') / theme
    _, header, records = read_swf(folder / f'{theme}-wallpaper-cycle.swf')
    assert struct.unpack('<HH', header[-4:]) == (30 * 256, 1035), theme
    images = [data for code, data in records if code == 36]
    assert len(images) == len({image[7:] for image in images}) == 3, theme
    assert all(struct.unpack_from('<HH', image, 3) == (1938, 811) for image in images)
    assert all((folder / f'{stem}.png').is_file() for stem in ('wallpaper','wallpaper-2','wallpaper-3'))

    frames = []
    placements = {}
    for code, data in records:
        if code == 28:
            del placements[struct.unpack('<H', data)[0]]
        if code == 26:
            flags, depth = struct.unpack_from('<BH', data)
            if flags & 2:
                character = struct.unpack_from('<H', data, 3)[0]
                placements[depth] = (character, 0 if depth == 2 else 256)
            if flags == 9:
                alpha = (int.from_bytes(data[3:], 'big') >> 2) & 1023
                placements[depth] = (placements[depth][0], alpha)
        if code == 1:
            frames.append((placements[1], placements[2]))

    for slot in range(3):
        start = slot * 345
        current = 4 + slot
        upcoming = 4 + (slot + 1) % 3
        window = frames[start:start + 345]
        assert all(base == (current, 256) and top[0] == upcoming for base, top in window)
        fades = [top[1] for _, top in window]
        assert fades[:300] == [0] * 300
        assert 0 < fades[322] < 256 and fades[-1] == 256
        assert fades == sorted(fades)
print('Passed: all seven faction cycles hold three distinct wallpapers for ten seconds each before a 1.5-second crossfade.')
