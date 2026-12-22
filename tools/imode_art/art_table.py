"""PHASE2.md STEP 1's proof: every picture of main.obb in one group, and what the live game takes for it now.

usage: art_table.py ART.txt [--maps MAPS.txt] [--android FOLDER] [--md OUT.md] [--sheets FOLDER] [--check | --write]
  ART.txt   ffd --dump-art-sources ART.txt      (the live loader's answer for every picture)
  MAPS.txt  ffd --dump-maps MAPS.txt            (which chips the maps place)
  FOLDER    the Android pictures (ffd --dump-texture; with --maps the chip sheets)
  --check   fails when a picture has no group, when the Android group holds anything that is not allowed, when an installed file is
            missing, or when the pictures the live loader still takes from Android are not exactly those of not_wired.txt (STEP 2
            takes lines out of that list; nothing may come into it).
  --write   writes not_wired.txt

Groups: real = i-mode's own picture; recoloured = i-mode's drawing in Android's colours or put together from i-mode pieces; own = drawn by us
or made from Android's picture, approved; android = stays Android, allowed (why: KEEP); exempt = Android by the user's rule (logos, title, story
pictures, credits, world map); menu = menu and window pieces (STEP 3); unused = never drawn by the port."""
import collections, glob, os, re, sys
from PIL import Image
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from obb_names import entries
X = 'assets/imode_extract/sprites/'
NOT_WIRED = 'tools/imode_art/not_wired.txt'
# i-mode pictures found under another number (README.md, fourth round): Android effect -> i-mode files
import chip_table  # noqa: E402
import effect_table  # noqa: E402  (which effect pictures the game's effects can show at all)
SHOWN = {f'efcimg2_{n}_0' for n in effect_table.used()}
TWIN = {94: ['z11_180'], 102: ['z11_077'], 147: ['z11_077'], 103: ['g2_035'], 104: ['g2_035'], 113: ['g2_062'], 117: ['g2_079'], 118: ['g2_078'],
        128: ['g2_090'], 129: ['g2_060'], 137: ['g2_002'], 152: ['g0_012']}
RECOLOURED = {'011_03', '011_04', '011_05', '011_06', '057_05', '059_05', '059_06', '059_07', '107_01', '113_02', '119_00', '125_01', '173_00', '185_00'}
KEEP = {  # name pattern: why Android's stays
    r'btlbg19_\d': "whirlpool: the user keeps Android's", r'fldchr174_0': "slot machine: the user keeps Android's",
    r'efcimg2_(96|101)_\d+': "already pixel art in i-mode's format (user)", r'mon129_\d': 'an empty picture',
    r'efcimg2_84_\d': 'soft round glows and light rays: i-mode draws none (its sheet 84 is a flat magenta ellipse; effect_table.py)',
    r'feimg[56]_0': 'deep-water haze: no i-mode picture in any dump (two searches)'}
RUIN = 'the ruined village: i-mode has none'
CHIP_KEEP = {'mc0_0:59': RUIN, 'mc0_0:60': RUIN,  # map chips whose only i-mode candidate is another thing (looked at in their maps, Milestone 126)
             # every tileset in every palette and all installed chips searched (chip_search/; summary/m126-map-chips/stay-android.png)
             'mc30_0:6': "a terrace's edge in the tower's shadow: found in clashing colours only", 'mc30_0:7': 'the same', 'mc30_0:39': 'a low corner wall: the same',
             'mc6_0:119': 'a dark doorway over stairs', 'mc17_0:241': 'a broken wall over a doorway'}  # (17_1:8, 9, 150 show i-mode's since Milestone 128)
EXEMPT = r'efcimg3_(?!37_)\d+_\d+|sys_etc_img0_0|SQUAREENIX|MATRIX|TitleLogo'
MENU = r'sysimg[01]_0|efcimg3_37_0'
UNUSED = {r'sysimg2_0': 'crystal and orb, no draw found', r'sysimg3_0': "the title's cloud-save button", r'top|bottom|left|right': 'screen border art', r'cloud|repair': 'phone dialogs',
          r'moogle|r_chocobo': 'loading mascots (only --scene bringup)', r'treasure_box_a': 'no caller',
          r'feimg[012]_0': "a chara's shadow: DrawCharaShadow has no caller in 1.2.0", r'fldchr179_0_1': 'battle pose of a ball: nobody has this look'}
BIGGER = {'fldchr109_2'}  # ours stays: i-mode has the double door (its 109) for a doorway two cells wide only, this one stands in three


def label(path):
    i = Image.open(path).info
    if 'ffd-standin' in i: return 'real' if 'REAL i-mode sheet exists' in i['ffd-standin'] else 'own'
    if 'ffd-recreation' in i: return 'own' if re.match(r'drawn|pickaxe|BAR|side view', i['ffd-recreation']) else 'recoloured'
    return 'real'


def files(stem):
    """(group, files) of one picture; files = the installed i-mode art."""
    m = [int(v) for v in re.findall(r'\d+', stem)]
    if re.fullmatch(r'mon\d+_\d+|btlbg\d+_\d+', stem):
        f = f'assets/imode_battle/{stem}.png'
        if not os.path.exists(f): return None, []
        g = label(f)
        if stem in ('btlbg8_3', 'btlbg10_1', 'btlbg11_2') or (g == 'real' and stem in MON_RECOL): g = 'recoloured'
        return g, [f]
    if stem.startswith('fldchr'):
        k, p = m[:2]
        own = sorted(glob.glob(X + 'characters/*/%03d_%02d.png' % (k, p)))
        real = sorted(glob.glob('assets/imode/*/sp/field_sprites/z11_%03d%s.png' % (k, '' if p == 0 else f'_pal{p}')))
        if '%d_%d' % (k, p) == '133_1': return 'recoloured', sorted(glob.glob('assets/imode/*/sp/field_sprites/z11_133.png'))  # (in memory: field_table.py RECOLOUR)
        if stem in BIGGER: return 'own', own
        if real: return 'real', real
        if not own: return None, []
        return 'recoloured' if '%03d_%02d' % (k, p) in RECOLOURED else label(own[0]), own
    if stem.startswith('feimg'):
        f = sorted(glob.glob(X + 'field_effects/*/%03d_%02d.png' % tuple(m)))
        return ('real', f) if f else (None, [])
    if stem.startswith('efcimg') and m[0] < 3:
        t, k, p = m
        f = sorted(glob.glob(X + f'battle_effects/*/g{t}_{k:03d}_{p:02d}.png')) or sorted(glob.glob(X + f'battle_effects/*/g{t}_{k:03d}_*.png'))
        if f: return 'real', f
        f = sorted(glob.glob(f'assets/imode_effects/efcimg{t}_{k}_{p}.png') + glob.glob(f'assets/imode_effects/efcimg{t}_{k}_{p}__*.png'))
        f = f or sorted(glob.glob(f'assets/imode_effects/efcimg{t}_{k}_*.png'))
        if f: return label(f[0]), f
        f = [q for n in TWIN.get(k, []) if t == 2 for q in glob.glob(f'assets/imode/*/sp/field_sprites/{n}.png') + glob.glob(X + f'battle_effects/*/{n}_*.png')]
        return ('real', sorted(f)) if f else (None, [])
    return None, []


def chips(maps):
    use, cur = collections.defaultdict(set), None
    for l in open(maps):
        p = l.split()
        if p[0] == 'map': cur = [(p[5], p[6]), (p[7], p[8])]
        elif p[0] == 'L' and p[2] != '-':
            for i in range(0, len(p[2]), 4):
                c = int(p[2][i:i + 4], 16)
                if c and c >> 8 < 2: use['mc%s_%s' % cur[c >> 8]].add(c & 255)
    return use


MON_RECOL = set(re.findall(r'^(mon\d+_\d+) .*recoloured', open('assets/imode_battle/report.txt').read(), re.M))
CHIP = {'0': 'real', '1': 'real', '2': 'real', '3': 'real', '4': 'recoloured', '5': 'recoloured', '6': 'recoloured', '7': 'recoloured', '8': 'own'}


def main():
    a = sys.argv[1:]
    opt = {k: a[a.index(k) + 1] for k in ('--maps', '--md', '--sheets') if k in a}
    live = {}
    for l in open(a[0]):
        n, kind, src, w, h, ds, ch = l.rstrip('\n').split('\t')
        live[re.sub(r'\.(dat|png)$', '', n)] = (kind, src, int(w), int(h), int(ds), ch)
    bad, rows, wired = [], {}, {}
    names = [re.sub(r'\.(dat|png)$', '', n) for n in entries()[1] if re.sub(r'\.(dat|png)$', '', n) in live]
    if len(names) != len(live): bad.append('the dump and main.obb name different pictures')
    use = chips(opt['--maps']) if '--maps' in opt else {}
    chip_rows = collections.Counter()
    chip_android, refused = [], []
    moved = {(r[0], r[1]): r[2:] for r in chip_table.rows() if "@" not in r[0]}
    for s in names:
        kind = live[s][0]
        if s.startswith('mc'):
            t = f'assets/imode_chips/{s}.txt'
            mask = open(t).read() if os.path.exists(t) else '0' * 256
            im = Image.open(opt_and(s)).convert('RGBA').getchannel('A') if use.get(s) else None
            for c in sorted(use.get(s, ())):
                if im.crop((c % 16 * 32, c // 16 * 32, c % 16 * 32 + 32, c // 16 * 32 + 32)).getbbox() is None: continue
                on = live[s][5][c:c + 1] == 'I'
                if on and (s, c) in moved:
                    f, i = moved[s, c]; chip_rows[CHIP[open(f'assets/{f[:-3]}txt').read()[i]] if f.startswith('imode_chips') else 'real'] += 1
                elif on: chip_rows[CHIP[mask[c]]] += 1
                elif mask[c] == '0' or f'{s}:{c}' in CHIP_KEEP: chip_rows['android'] += 1; chip_android.append(f'{s}:{c}')
                else: chip_rows['refused'] += 1; refused.append(f'{s}:{c}')
            rows[s] = ('chips', [f'assets/imode_chips/{s}.png'] if os.path.exists(t) else [], 'no map uses the sheet' if s not in use else '')
            continue
        g, f = files(s)
        why = ''
        if g is None or any(re.fullmatch(k, s) for k in KEEP):
            hit = [(x, y) for x, y in list(KEEP.items()) if re.fullmatch(x, s)]
            un = [(x, y) for x, y in UNUSED.items() if re.fullmatch(x, s)]
            if hit: g, why = 'android', hit[0][1]
            elif re.fullmatch(EXEMPT, s): g = 'exempt'
            elif re.fullmatch(MENU, s): g = 'menu'
            elif un: g, why = 'unused', un[0][1]
            else: bad.append(f'{s}: no i-mode art and not on the list of what may stay Android'); g = '?'
        if any(re.fullmatch(k, s) for k in UNUSED) and g in ('real', 'own'): g, why = 'unused', next(w for k, w in UNUSED.items() if re.fullmatch(k, s))
        if s.startswith('efcimg2_') and s not in SHOWN and g != 'android':
            g, why = 'unused', 'no effect loads it'
        rows[s] = (g, f, why)
        if g in ('real', 'recoloured', 'own') and kind != 'imode': wired[s] = 1
        elif kind == 'imode' and s.startswith('fldchr') and s not in BIGGER and 'REAL i-mode sheet exists' in Image.open(live[s][1]).info.get('ffd-standin', ''):
            wired[s] = 1  # our stand-in is shown while i-mode's own sheet waits for its cell table
    if use and sorted(chip_android) != sorted(CHIP_KEEP): bad.append(f'map chips without i-mode art: {sorted(set(chip_android) ^ set(CHIP_KEEP))} (CHIP_KEEP)')
    now = sorted(wired) + ['chip ' + c for c in sorted(refused)]
    if '--write' in a: open(NOT_WIRED, 'w').write('# i-mode art installed that the live loader does not draw yet (Android\'s or a stand-in shows; PHASE2.md STEP 2 empties this list). Written by art_table.py --write.\n' + '\n'.join(now) + '\n')
    if '--check' in a and use:
        want = [l for l in open(NOT_WIRED).read().split('\n') if l and l[0] != '#']
        bad += [f'{n}: drawn from Android, not on not_wired.txt' for n in sorted(set(now) - set(want))]
        bad += [f'{n}: wired now, take it out of not_wired.txt' for n in sorted(set(want) - set(now))]
    cat = lambda s: next((v for k, v in (('mon', 'enemies'), ('btlbg', 'battle backgrounds'), ('efcimg0', 'weapons'), ('efcimg1', 'small effects'), ('efcimg2', 'spell / hit effects'),
                                         ('efcimg3', 'story pictures, cards'), ('feimg', 'sky, clouds, shadows'), ('mc', 'map chip sheets')) if s.startswith(k)),
                         ('field sheets, extra poses' if s.count('_') == 2 else 'characters, field objects') if s.startswith('fldchr') else 'system, logos')
    G = ['real', 'recoloured', 'own', 'android', 'exempt', 'menu', 'unused']
    tab, lv = collections.defaultdict(collections.Counter), collections.Counter()
    for s, (g, f, why) in rows.items(): tab[cat(s)][g] += 1; lv[cat(s)] += s in wired
    o = ['| Category | Pictures | Real i-mode | Recoloured i-mode | Ours | Stays Android | Exempt | Menu (STEP 3) | Not drawn | Installed, still to wire (STEP 2) |', '|' + '---|' * 10]
    for c, t in tab.items():
        if c != 'map chip sheets': o.append(f'| {c} | {sum(t.values())} | ' + ' | '.join(str(t[g] or '') for g in G) + f' | {lv[c] or ""} |')
    if use:
        n = sum(chip_rows.values())
        o.append(f"| map chips the maps place | {n} | {chip_rows['real']} | {chip_rows['recoloured']} | {chip_rows['own']} | {chip_rows['android']} | | | | {chip_rows['refused']} |")
    o += ['', 'Stays Android: ' + '; '.join(f'{k}: {w}' for k, w in sorted({(re.sub(r"_\d+$", "", s), w) for s, (g, f, w) in rows.items() if g == 'android'})) + '; map chips ' + ', '.join(f'{c} ({CHIP_KEEP.get(c, "?")})' for c in chip_android) + '.',
          '', 'Not drawn by the port: ' + '; '.join(f'{s} ({w})' for s, (g, f, w) in rows.items() if g == 'unused' and not s.startswith('efcimg2_')) + f'; {sum(s.startswith("efcimg2_") and g == "unused" for s, (g, f, w) in rows.items())} efcimg2 pictures no effect loads (effect_table.py, used()).']
    print('\n'.join(o))
    if '--md' in opt: open(opt['--md'], 'w').write('\n'.join(o) + '\n')
    if '--sheets' in opt: sheets(rows, live, wired, refused, opt['--sheets'])
    if bad: print('ART TABLE: FAILED\n' + '\n'.join(bad[:40])); sys.exit(1)
    print(f'art table ok: {len(rows)} pictures, every one with its group; {len(now)} to wire in STEP 2')


ANDROID = (sys.argv[sys.argv.index('--android') + 1].rstrip('/') + '/') if '--android' in sys.argv else 'build/scratch/ch2/and/'
def opt_and(s): return f'{ANDROID}{s}.dat.png'


def sheets(rows, live, wired, refused, out):
    """Contact sheets: Android left, the installed picture right (a red bar: not wired yet)."""
    from PIL import ImageDraw
    os.makedirs(out, exist_ok=True)
    groups = collections.defaultdict(list)
    for s, (g, f, why) in rows.items():
        if g in ('real', 'recoloured', 'own', 'android') and os.path.exists(opt_and(s)):
            c = 'enemies' if s[0] == 'm' else 'backgrounds' if s[0] == 'b' else 'field' if s.startswith('fldchr') and s.count('_') == 1 else 'extra-poses' if s.startswith('fldchr') else 'effects'
            groups[f'{g}-{c}' if g != 'android' else 'stays-android'].append((s, Image.open(opt_and(s)), f[-1] if f else None, s in wired))
    for c in refused:
        s, i = c.split(':'); i = int(i)
        box = lambda z: (i % 16 * z, i // 16 * z, i % 16 * z + z, i // 16 * z + z)
        groups['map-chips-the-loader-refuses'].append((c, Image.open(opt_and(s)).convert('RGBA').crop(box(32)), Image.open(f'assets/imode_chips/{s}.png').convert('RGBA').crop(box(16)), True))
    for g, L in sorted(groups.items()):
        cw, ch, C = 220, 124, 8
        per = 120
        for page in range(0, len(L), per):
            P = L[page:page + per]
            im = Image.new('RGB', (cw * C, ch * -(-len(P) // C)), (72, 92, 72)); d = ImageDraw.Draw(im)
            for n, (s, A, B, w) in enumerate(P):
                x, y = n % C * cw, n // C * ch
                d.rectangle((x + 2, y + 2, x + cw - 3, y + ch - 3), fill=(96, 116, 96)); d.text((x + 5, y + 3), s, fill='white')
                if w: d.rectangle((x + cw - 12, y + 4, x + cw - 5, y + 11), fill=(230, 40, 40))
                for j, q in enumerate((A, B)):
                    if q is None: continue
                    q = (Image.open(q) if isinstance(q, str) else q).convert('RGBA')
                    k = min((cw / 2 - 8) / q.width, (ch - 22) / q.height)
                    k = int(k) if k >= 1 else k
                    q = q.resize((max(1, int(q.width * k)), max(1, int(q.height * k))), Image.NEAREST)
                    im.paste(q, (x + 5 + j * cw // 2, y + 17), q)
            im.save(f'{out}/{g}' + (f'-{page // per + 1}' if len(L) > per else '') + '.png')


main()
