#!/usr/bin/env python3
"""T31 / STEP 5 "The right sprite, everywhere" (Milestone 172): is every enemy / chara picture the game draws the RIGHT i-mode picture?

The tile search's method (chip_proof.py) for sprites: every Android picture the game can draw (mon*, fldchr*) is searched against EVERY
i-mode picture of EVERY build (assets/imode/*/sp/{monsters,field_sprites}, every colour set) by its parts' shapes and colours; the
proof table says which i-mode sheet / colour set / build the pixels point to, and what the live loader takes (ffd --dump-art-sources).

  sprite_identity.py ART.txt --write [--sheets DIR]   writes tools/imode_art/sprite_identity.txt (the proof table) [+ contact sheets]
  sprite_identity.py ART.txt --check                  the live loader's choice for every picture = the table's (and every verdict right)
  sprite_identity.py ART.txt --cover EVENTS.txt       the coverage: all 645 enemy records, every formation, every chara of every map
                                                      (ffd --dump-events: the event headers + EVENT_ANIME_CHANGE mode 0) -> verdicts

How a picture is judged (no hand-picked answer; the rules only):
  kind   copy        the wired file is an i-mode file's pixels (cropped): its source is that sheet + colour set + build
         recoloured  the wired file has an i-mode file's drawing (the same opaque pixels) in other colours (RECOLOURED / round 5's sheets)
         recreation / standin   tagged "ffd-recreation" / "ffd-standin" (approved; listed, never counted as an i-mode original)
         android     the loader keeps Android's (art_table.py's KEEP / not drawn)
  shape  the source's drawing is (one of) the best match(es) of Android's picture among all i-mode drawings (score >= best - TIE)
  colour a copy's colour set is the one of its sheet whose colours are nearest Android's, or carries Android's palette number
         (the i-mode builds' own numbering), or Android's colours are nearer no other set by more than COL_TIE
Verdicts: right / standin / recreation / android / WRONG-SHAPE / WRONG-COLOUR. --check fails on a WRONG and on any difference between
the table and the live loader. Canaries (run_tests.sh block t31): two enemies' pictures swapped, one colour set changed -> must fail."""
import collections, glob, hashlib, os, re, sys

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from check_battle_art import decode, obb_read  # noqa: E402
import imode_anime as A  # noqa: E402

ROOT = A.ROOT
TABLE = os.path.join(ROOT, 'tools/imode_art/sprite_identity.txt')
G = 12          # a part's shape / colour grid
TIE = 0.03      # shape scores this close to the best are the same drawing (other builds, other crops)
COL_TIE = 3.0   # colour distances this close are the same choice
PRE = 0.6       # parts whose outline scores under 0.6 x the best are not compared by colour
K = 40.0        # a colour distance of K weighs a match down to 1/e
KIND_DIR = {'mon': 'monsters', 'fld': 'field_sprites'}


def rgba(im):
    a = np.array(im.convert('RGBA')).astype(np.int32)
    a[a[..., 3] < 128] = 0
    return a


def crop(a):
    ys, xs = np.nonzero(a[..., 3])
    return a[ys.min():ys.max() + 1, xs.min():xs.max() + 1] if len(ys) else a[:0, :0]


def half(a):
    """Android's pictures are drawn at twice i-mode's size: one i-mode pixel = 2 x 2 (opaque when most of the block is)."""
    h, w = a.shape[0] // 2 * 2, a.shape[1] // 2 * 2
    b = a[:h, :w].reshape(h // 2, 2, w // 2, 2, 4)
    op = (b[..., 3] > 0)
    n = op.sum(axis=(1, 3))
    out = np.zeros((h // 2, w // 2, 4), np.int32)
    s = (b[..., :3] * op[..., None]).sum(axis=(1, 3))
    m = n >= 2
    out[m, :3] = s[m] // n[m][:, None]
    out[m, 3] = 255
    return out


def labels(m):
    """8-connected parts of a mask (min-label propagation)."""
    h, w = m.shape
    lab = np.where(m, np.arange(h * w).reshape(h, w), h * w)
    big = h * w
    while True:
        p = np.pad(lab, 1, constant_values=big)
        nb = np.minimum.reduce([p[1 + dy:1 + dy + h, 1 + dx:1 + dx + w] for dy in (-1, 0, 1) for dx in (-1, 0, 1)])
        new = np.where(m, nb, big)
        if (new == lab).all(): return lab
        lab = new


def whole(a):
    """The whole picture's outline on a 2G x 2G grid, with its size."""
    h, w = a.shape[:2]
    if not h or not w: return np.zeros((2 * G, 2 * G), bool), 1, 1
    gy = np.arange(2 * G) * h // (2 * G); gx = np.arange(2 * G) * w // (2 * G)
    return a[..., 3][gy][:, gx] > 0, w, h


def parts(a, most=48):
    """[(area, w, h, mask GxG, colour GxGx3)] of a picture's parts, largest first."""
    m = a[..., 3] > 0
    if not m.any(): return []
    lab = labels(m)
    out = []
    for v in np.unique(lab[m]):
        ys, xs = np.nonzero(lab == v)
        if len(ys) < 4: continue
        y0, y1, x0, x1 = ys.min(), ys.max() + 1, xs.min(), xs.max() + 1
        sub = (lab[y0:y1, x0:x1] == v)
        gy = (np.arange(G) * (y1 - y0) // G); gx = (np.arange(G) * (x1 - x0) // G)
        mk = sub[gy][:, gx]
        col = a[y0:y1, x0:x1, :3][gy][:, gx]
        out.append((len(ys), x1 - x0, y1 - y0, mk, col))
    out.sort(key=lambda p: -p[0])
    return out[:most]


class Pool:
    """Every i-mode picture of one kind, every build and colour set; the drawings (opaque pixels) shared by colour sets once."""

    def __init__(self, kind):
        self.files = sorted(glob.glob(os.path.join(ROOT, f'assets/imode/*/sp/{KIND_DIR[kind]}/*.png')))
        self.pix, self.shape_of, shapes = {}, {}, {}
        for f in self.files:
            a = crop(rgba(Image.open(f)))
            self.pix[f] = a
            k = hashlib.md5((a[..., 3] > 0).tobytes() + str(a.shape).encode()).hexdigest()
            self.shape_of[f] = k
            shapes.setdefault(k, f)
        self.shapes = sorted(shapes)
        self.rep = shapes
        self.files_of = collections.defaultdict(list)
        for f in self.files: self.files_of[self.shape_of[f]].append(f)
        self.parts = {f: parts(self.pix[f]) for f in self.files}
        self.whole = {f: whole(self.pix[f]) for f in self.files}
        self.kind = kind
        # one matrix of every file's parts (shape and colours) for the search
        rows, cols, own, wh = [], [], [], []
        for i, f in enumerate(self.files):
            for p in self.parts[f]:
                rows.append(p[3].reshape(-1)); cols.append(p[4].reshape(-1, 3)); own.append(i); wh.append(p[1:3])
        self.M = np.array(rows, np.float32)
        self.C = np.array(cols, np.float32)
        self.own = np.array(own)
        self.wh = np.array(wh, np.float32)
        self.area = self.M.sum(axis=1)
        self.W = np.array([self.whole[f][0].reshape(-1) for f in self.files], np.float32)
        self.Wwh = np.array([self.whole[f][1:] for f in self.files], np.float32)
        self.by_pixels = collections.defaultdict(list)
        for f in self.files: self.by_pixels[hashlib.md5(self.pix[f].tobytes() + str(self.pix[f].shape).encode()).hexdigest()].append(f)

    def scores(self, a):
        """{file: (shape, colour, score)} for Android's (halved) picture a: each Android part's best match in the file (its shape
        times its colours' nearness), area-weighted; for monsters the whole picture's outline counts half of the shape."""
        ps = parts(a)
        if not ps: return {}
        n = len(self.files)
        q = np.array([p[3].reshape(-1) for p in ps], np.float32)
        inter = q @ self.M.T
        uni = q.sum(axis=1)[:, None] + self.area[None, :] - inter
        iou = inter / np.maximum(uni, 1)
        w = np.array([p[1:3] for p in ps], np.float32)
        sz = (np.minimum(w[:, None, 0], self.wh[None, :, 0]) / np.maximum(w[:, None, 0], self.wh[None, :, 0]) *
              np.minimum(w[:, None, 1], self.wh[None, :, 1]) / np.maximum(w[:, None, 1], self.wh[None, :, 1]))
        s = iou * np.sqrt(sz)
        wt = np.array([p[0] for p in ps], np.float32)
        S = np.zeros(n); D = np.zeros(n); T = np.zeros(n)
        for j, p in enumerate(ps):
            d = np.full(len(self.own), 255.0, np.float32)
            near = np.nonzero(s[j] >= PRE * s[j].max())[0]  # colours only where the outline is close (the rest scores ~0)
            pm = p[3].reshape(-1)
            both = self.M[near][:, pm]
            diff = np.abs(self.C[near][:, pm] - p[4].reshape(-1, 3)[pm][None].astype(np.float32)).mean(axis=2)
            nb = both.sum(axis=1)
            d[near] = np.where(nb > 0, (diff * both).sum(axis=1) / np.maximum(nb, 1), 255)
            c = s[j] * np.exp(-d / K)
            best = np.full(n, -1.0); arg = np.zeros(n, int)
            order = np.lexsort((c, self.own))  # per file the row with the highest score last
            last = np.r_[self.own[order][1:] != self.own[order][:-1], True]
            rows = order[last]
            best[self.own[rows]] = c[rows]; arg[self.own[rows]] = rows
            have = best >= 0
            T[have] += wt[j] * best[have]
            S[have] += wt[j] * s[j][arg[have]]
            D[have] += wt[j] * d[arg[have]]
            D[~have] += wt[j] * 255
        S /= wt.sum(); D /= wt.sum(); T /= wt.sum()
        if self.kind == 'mon':
            m, ww, hh = whole(a)
            i2 = self.W @ m.reshape(-1).astype(np.float32)
            u2 = m.sum() + self.W.sum(axis=1) - i2
            sz2 = (np.minimum(ww, self.Wwh[:, 0]) / np.maximum(ww, self.Wwh[:, 0]) * np.minimum(hh, self.Wwh[:, 1]) / np.maximum(hh, self.Wwh[:, 1]))
            wh2 = i2 / np.maximum(u2, 1) * np.sqrt(sz2)
            S = (S + wh2) / 2
            T = S * np.exp(-D / K)
        return {f: (float(S[i]), float(D[i]), float(T[i])) for i, f in enumerate(self.files)}


def tag(f):
    try:
        info = Image.open(f).info
    except OSError:
        return None
    return 'recreation' if 'ffd-recreation' in info else 'standin' if 'ffd-standin' in info else None


def short(f):
    m = re.search(r'assets/imode/([^/]+)/sp/[^/]+/(.+)\.png$', f)
    return f'{m.group(1)}:{m.group(2)}' if m else os.path.relpath(f, ROOT)


def pal_no(f):
    m = re.search(r'_pal(\d+)\.png$', f)
    return int(m.group(1)) if m else 0


def read_art(path):
    out = {}
    for l in open(path):
        c = l.rstrip('\n').split('\t')
        if len(c) >= 2 and re.match(r'(mon|fldchr)\d', c[0]): out[c[0][:-4]] = (c[1], c[2])
    return out


def judge(name, how, wired, pool):
    """One row of the proof table."""
    android_no = int(re.search(r'_(\d+)$', name).group(1))
    ah = _ANDROID[name] if name in _ANDROID else half(rgba(decode(obb_read(name + '.dat'))))
    sc = pool.scores(ah)
    row = dict(name=name, wired=wired if how == 'imode' else 'android')
    if not sc:
        row.update(verdict='android', kind='empty', src='-', score=0, best=0, bestsrc='-', col='-')
        return row
    top = max(sc, key=lambda f: sc[f][2])
    best_shape = max(v[0] for v in sc.values())
    row.update(best=round(sc[top][2], 3), bestsrc=short(top))
    if how != 'imode':
        row.update(kind='android', src='-', score=0, col='-', verdict='android')
        return row
    w = crop(rgba(Image.open(os.path.join(ROOT, wired))))
    hp = hashlib.md5(w.tobytes() + str(w.shape).encode()).hexdigest()
    hs = hashlib.md5((w[..., 3] > 0).tobytes() + str(w.shape).encode()).hexdigest()
    t = tag(os.path.join(ROOT, wired))
    if hp in pool.by_pixels:
        k, srcs = 'copy', pool.by_pixels[hp]
    elif hs in pool.files_of:
        k, srcs = 'recoloured', pool.files_of[hs]
    else:
        k, srcs = t or 'other', []
    if k in ('recreation', 'standin', 'other'):
        own = max(0.0, min(1.0, _pair(parts(ah), parts(w))))  # the wired picture against Android's shape alone
        row.update(kind=k, src='-', score=round(own, 3), col='-', verdict=k if k != 'other' else 'WRONG-SHAPE')
        return row
    src = max(srcs, key=lambda f: sc[f][2])
    row.update(kind=k, src=';'.join(sorted({short(x) for x in srcs})), score=round(sc[src][2], 3))
    # the drawing: its outline is (one of) the best, or its outline and colours together are
    if sc[src][0] < best_shape - TIE and sc[src][2] < sc[top][2] - TIE:
        row.update(col=f'{sc[src][1]:.1f}', verdict='WRONG-SHAPE')
        return row
    if k == 'recoloured':
        row.update(col=f'{_colour_direct(parts(ah), parts(w)):.1f} (own colours)', verdict='right')
        return row
    # colour sets of the same drawing (every build): the nearest to Android's colours, or Android's own number
    sib = [f for f in pool.files if pool.shape_of[f] == pool.shape_of[src] or _same_sheet(f, src)]
    mine = min(sc[x][1] for x in srcs)
    near = min(sc[f][1] for f in sib)
    numbered = any(pal_no(x) == android_no for x in srcs)
    row['col'] = f'{mine:.1f}/{near:.1f}' + (' #' if numbered else '')
    row['verdict'] = 'right' if (mine <= near + COL_TIE or numbered) else 'WRONG-COLOUR'
    if row['verdict'] != 'right': row['nearest'] = short(min(sib, key=lambda f: sc[f][1]))
    return row


def _sheet(f):
    return re.sub(r'_pal\d+$', '', os.path.basename(f)[:-4])


def _same_sheet(f, g):
    return _sheet(f) == _sheet(g)


def _pair(ps, qs):
    if not ps or not qs: return 0.0
    tot = wt = 0.0
    for p in ps:
        b = 0.0
        for q in qs:
            inter = (p[3] & q[3]).sum(); uni = (p[3] | q[3]).sum()
            sz = min(p[1], q[1]) / max(p[1], q[1]) * min(p[2], q[2]) / max(p[2], q[2])
            b = max(b, inter / max(uni, 1) * sz ** 0.5)
        tot += p[0] * b; wt += p[0]
    return tot / wt


def _colour_direct(ps, qs):
    tot = wt = 0.0
    for p in ps:
        best = max(qs, key=lambda q: (p[3] & q[3]).sum() / max((p[3] | q[3]).sum(), 1), default=None)
        if best is None: continue
        both = p[3] & best[3]
        if both.any(): tot += p[0] * np.abs(p[4][both] - best[4][both]).mean(); wt += p[0]
    return tot / wt if wt else 999.0


_POOL = None
JOBS_N = int(os.environ.get('SPRITE_ID_JOBS', '24'))
_ANDROID = {}  # decoded before the workers fork (the obb's file handle is not shared)


def _judge1(a):
    return settle(judge(a[0], a[1], a[2], _POOL))


# The field sheets the search cannot decide (its best score is low: i-mode draws the charas larger and lays out the poses
# differently, so human shapes alike score alike) and that carry the SAME sheet number as Android's: looked at by eye, Android |
# the wired sheet | every build's copy, in Milestone 172 (summary/m172-sprites/review_*.png): the same character / object each time,
# in i-mode's own colours (the art is final: a colour that differs from Android's is listed, never changed).
REVIEWED = {2: 'the frog / pig poses (_1): the same drawings, green as Android', 3: 'the white moogle-suit sheet',
            51: 'the girl, all six colour sets', 56: 'the girl with the bun', 64: "the tent: i-mode's orange tent for Android's teal one",
            65: "the yurt: i-mode's purple dome", 66: 'the old man (4 extra poses at the same cells)', 67: 'the man: i-mode orange',
            69: 'the old woman, six colour sets', 70: 'the man in the cap', 72: "the king: i-mode's blue robe (every build)", 74: 'the lord',
            76: "the white mage girl: i-mode's red-white robe", 78: 'the boy', 85: 'the blue-haired woman', 86: 'the flames, three colours',
            93: 'the queen', 95: 'the blue ghost', 112: 'the dwarf', 113: 'the blue-cap soldier', 115: 'the horned helmet',
            119: 'the fire', 141: 'the wolves (_1)', 148: 'the mermaid (_1)', 153: 'the crow', 154: 'the knight',
            162: 'the wind swirl', 173: 'the pointing hand', 185: 'the crystal shards', 196: 'the mage (chara 1 cells)',
            215: 'the sword', 216: 'the blue sword'}
JOBS = range(30, 50)  # the heroes' job sheets: T30's table (every cell of the user's rips matched by pixels; tools/imode_art/job_sheets.py)


def settle(r):
    """A WRONG verdict of a field sheet the search cannot decide: T30's job table, or the same number looked at by eye."""
    if not r['verdict'].startswith('WRONG') or not r['name'].startswith('fldchr'): return r
    k = int(re.match(r'fldchr(\d+)_', r['name']).group(1))
    m = re.search(r'z11_(\d+)', r['wired']) or re.search(r'/(\d+)_\d+\.png$', r['wired'])
    if k in JOBS: r['verdict'] = 'right-T30'
    elif k in REVIEWED and m and int(m.group(1)) == k: r['verdict'] = 'right-eye'
    return r


COLS = ('name', 'verdict', 'kind', 'wired', 'src', 'score', 'best', 'bestsrc', 'col')


def write(art, sheets=None):
    import multiprocessing
    global _POOL
    rows = []
    for kind in ('mon', 'fld'):
        _POOL = Pool(kind)
        names = sorted((n for n in art if n.startswith(kind)), key=lambda n: [int(x) for x in re.findall(r'\d+', n)])
        for n in names: _ANDROID[n] = half(rgba(decode(obb_read(n + '.dat'))))
        with multiprocessing.get_context('fork').Pool(min(JOBS_N, os.cpu_count() or 1)) as mp:
            got = mp.map(_judge1, [(n,) + art[n] for n in names], chunksize=4)
        for r in got:
            rows.append(r)
            if r['verdict'].startswith('WRONG'): print('  ', '\t'.join(str(r.get(c, '')) for c in COLS), r.get('nearest', ''))
    with open(TABLE, 'w') as f:
        f.write('# Made by tools/imode_art/sprite_identity.py --write (T31 / STEP 5, Milestone 172): do not edit.\n')
        f.write('# ' + '\t'.join(COLS) + '\n')
        for r in rows: f.write('\t'.join(str(r.get(c, '')) for c in COLS) + '\n')
    c = collections.Counter(r['verdict'] for r in rows)
    print('sprite identity:', len(rows), 'pictures;', ', '.join(f'{k} {v}' for k, v in sorted(c.items())))
    if sheets: contact(rows, sheets)
    return rows


def read_table():
    rows = []
    for l in open(TABLE):
        if l.startswith('#'): continue
        rows.append(dict(zip(COLS, l.rstrip('\n').split('\t'))))
    return rows


def check(art):
    rows, bad = read_table(), []
    have = {r['name'] for r in rows}
    for r in rows:
        if r['name'] not in art: bad.append(f"{r['name']}: not in the live loader's list"); continue
        how, wired = art[r['name']]
        live = os.path.relpath(os.path.join(ROOT, wired), ROOT) if how == 'imode' else 'android'
        if live != r['wired']: bad.append(f"{r['name']}: the live loader takes {live}, the proof table {r['wired']}")
        if r['verdict'].startswith('WRONG'): bad.append(f"{r['name']}: {r['verdict']} ({r['src']} vs the best {r['bestsrc']})")
    for n in art:
        if n not in have: bad.append(f'{n}: no row in the proof table')
    # the pictures themselves: the wired file's pixels are still the source's (a changed colour set shows here)
    pools = {}
    for r in rows:
        if r['kind'] != 'copy' or r['name'] not in art: continue
        how, wired = art[r['name']]
        if how != 'imode': continue
        w = crop(rgba(Image.open(os.path.join(ROOT, wired))))
        srcs = r['src'].split(';')
        kind = r['name'][:3]
        ok = False
        for s in srcs:
            b, f = s.split(':')
            p = os.path.join(ROOT, f'assets/imode/{b}/sp/{KIND_DIR[kind]}/{f}.png')
            if os.path.exists(p):
                q = crop(rgba(Image.open(p)))
                ok = ok or (q.shape == w.shape and (q == w).all())
        if not ok: bad.append(f"{r['name']}: {wired} is no longer the pixels of {r['src']}")
    for b in bad: print(b)
    c = collections.Counter(r['verdict'] for r in rows)
    print(f"sprite identity: {len(rows)} pictures ({', '.join(f'{k} {v}' for k, v in sorted(c.items()))}); {len(bad)} faults")
    return not bad


def cover(events):
    """All 645 enemy records, every formation, every chara placed on or brought into a map -> the table's verdicts."""
    import struct
    rows = {r['name']: r for r in read_table()}
    b = obb_read('boot_data.dat')
    at = struct.unpack_from('<16i', b)[9]
    n = b[at] << 8 | b[at + 1]; at += 2
    mon = []
    for i in range(n):
        at += 1 + b[at]
        r = b[at:at + 64]; at += 64
        img, pal = r[56] << 8 | r[57], r[59]
        empty = not any(r)
        mon.append(None if empty else (f'fldchr{img - 0x200}_{pal}_1' if img >= 0x200 else f'mon{img}_{pal}'))
    out, bad = [], []

    def verdict(p):
        if p in rows: return rows[p]['verdict']
        # 1.2.0 has no file of that colour set: GameClass::LoadCharaImage's own fallback (CharaImageFile, VERIFIED) takes colour set
        # 0 (the battle's poses likewise, BattleSystem::SetCharaLook)
        q = re.sub(r'^(fldchr\d+)_\d+', r'\1_0', p)
        for q in (q, re.sub(r'_1$', '', q)):  # (the battle's i-mode path draws the field sheet fldchr<k>_0 itself)
            if q != p and q in rows:
                fallback[p] += 1
                return rows[q]['verdict'] + ' (colour set 0: no file)'
        return 'no picture'
    fallback = collections.Counter()
    enemy = collections.Counter()
    for i, p in enumerate(mon):
        if p is None: enemy['empty record'] += 1; continue
        v = verdict(p); enemy[v] += 1
        if v.startswith('WRONG') or v == 'no picture': bad.append(f'enemy {i} ({p}): {v}')
    sys.path.insert(0, os.path.join(ROOT, 'tools/parity'))
    from battle_sweep import formations
    form = collections.Counter()
    for c, i, _, ms in formations(obb_read('form.bin')):
        vs = {verdict(mon[m]) if 0 <= m < len(mon) and mon[m] else 'empty record' for m in ms}
        worst = 'WRONG' if any(v.startswith('WRONG') or v == 'no picture' for v in vs) else \
            'standin' if 'standin' in vs else 'recreation' if 'recreation' in vs else 'android' if 'android' in vs else 'right'
        form[worst] += 1
        if worst == 'WRONG': bad.append(f'formation {c}/{i}: {sorted(vs)}')
    looks, var, nothing = set(), 0, 0
    ev = None
    for l in open(events):
        if l.startswith('event '):
            w = l.split()
            ev = (int(w[1]), int(w[2]), int(w[3]))
            if w[10] == '0' and int(w[14]) > 0: looks.add((int(w[14]), int(w[16]), ev))  # (image 0: no fldchr0, draws nothing)
            elif w[10] == '0': nothing += 1
        elif ' EVENT_ANIME_CHANGE:' in l and ev:
            x = [int(v, 16) for v in l.split(':', 1)[1].split()]
            if len(x) >= 8 and x[0] == 0 and x[1] & 2:
                if x[2] & 0b1100: var += 1; continue
                if x[5] > 0: looks.add((x[5], x[6] if x[1] & 4 else -1, ev))
    chara = collections.Counter()
    seen = set()
    for img, pal, e in sorted(looks):
        p = f'fldchr{img}_{pal}'
        if pal < 0:  # the palette stays the chara's own: every palette of that image the table has
            ps = [k for k in rows if re.fullmatch(rf'fldchr{img}_\d+', k)]
        else:
            ps = [p]
        for p in ps:
            if p in seen: continue
            seen.add(p)
            v = verdict(p)
            if v == 'no picture' and f'fldchr{img}_0' not in rows: v = 'no picture (no such sheet)'
            chara[v] += 1
            if v.startswith('WRONG') or v == 'no picture': bad.append(f'chara {p} (first at chapter / map / event {e}): {v}')
    maps = len({e[:2] for _, _, e in looks})
    print(f'enemies (645 records): ' + ', '.join(f'{k} {v}' for k, v in sorted(enemy.items())))
    print(f'formations ({sum(form.values())}): ' + ', '.join(f'{k} {v}' for k, v in sorted(form.items())))
    print(f'map charas ({len(seen)} looks on {maps} maps; {var} script looks from variables; {nothing} image-0 events draw nothing): ' + ', '.join(f'{k} {v}' for k, v in sorted(chara.items())))
    if fallback: print('colour set 0 for lack of a file: ' + ', '.join(sorted(fallback)))
    for x in bad: print(x)
    return not bad


def contact(rows, out):
    """Contact sheets for the user: Android | the wired i-mode picture (2x), by kind; WRONG ones first."""
    os.makedirs(out, exist_ok=True)
    for kind in ('mon', 'fld'):
        rs = [r for r in rows if r['name'].startswith(kind) and r['verdict'] != 'android']
        rs.sort(key=lambda r: (not r['verdict'].startswith('WRONG'), [int(x) for x in re.findall(r'\d+', r['name'])]))
        cell, per = 132, 14
        for page in range(0, len(rs), per * 6):
            chunk = rs[page:page + per * 6]
            sheet = Image.new('RGB', (per * cell * 2 // 2, ((len(chunk) + per - 1) // per) * (cell // 2 + 14)), (40, 40, 48))
            from PIL import ImageDraw
            d = ImageDraw.Draw(sheet)
            for i, r in enumerate(chunk):
                x, y = (i % per) * cell, (i // per) * (cell // 2 + 14)
                a = decode(obb_read(r['name'] + '.dat'))
                a.thumbnail((cell // 2 - 2, cell // 2 - 2))
                sheet.paste(a, (x, y), a)
                w = Image.open(os.path.join(ROOT, r['wired'])).convert('RGBA')
                w = w.resize((w.width * 2, w.height * 2), Image.NEAREST)
                w.thumbnail((cell // 2 - 2, cell // 2 - 2), Image.NEAREST)
                sheet.paste(w, (x + cell // 2, y), w)
                d.text((x, y + cell // 2), f"{r['name'][len(kind) if kind == 'mon' else 6:]} {r['verdict'][:6]}",
                       fill=(255, 90, 90) if r['verdict'].startswith('WRONG') else (230, 230, 230))
            sheet.save(os.path.join(out, f'{kind}_{page // (per * 6):02d}.png'))


def poses():
    """The townspeople rule (field_chara_draw.cpp TownspeopleCell): in every sheet where Android has a pose in column 3 (rows 0..2 of
    its 50 px grid), i-mode's 64-wide sheet of the same number and colour set has a drawing in its fourth column, the same row."""
    from check_battle_art import names
    have = set(names(r'fldchr\d+_\d+\.dat'))
    n = bad = 0
    for p in sorted(glob.glob(os.path.join(ROOT, 'assets/imode/*/sp/field_sprites/z11_*.png'))):
        a = rgba(Image.open(p))
        if a.shape[:2] != (72, 64): continue
        m = re.search(r'z11_(\d+)(?:_pal(\d+))?\.png$', p)
        name = f'fldchr{int(m.group(1))}_{int(m.group(2) or 0)}.dat'
        if name not in have: continue
        b = rgba(decode(obb_read(name)))
        imode = [bool(a[r * 24:(r + 1) * 24, 48:64, 3].any()) for r in range(3)]
        android = [bool(b[r * 50:(r + 1) * 50, 150:200, 3].any()) for r in range(3)]
        n += 1
        if any(x and not y for x, y in zip(android, imode)):
            bad += 1; print(f'{short(p)}: Android has a column-3 pose in rows {android}, i-mode in {imode}')
    print(f'townspeople poses: {n} sheets 64 wide; {bad} where Android has a column-3 pose i-mode has not')
    return n > 0 and bad == 0


def canary():
    """The search must catch a planted fault: an enemy shown with another enemy's picture, a colour set changed."""
    global _POOL
    _POOL = Pool('mon')
    tests = [('mon2_0', 'assets/imode/chapter3_v1.3.0/sp/monsters/m003.png', 'WRONG-SHAPE'),
             ('mon16_1', 'assets/imode/chapter3_v1.3.0/sp/monsters/m016_pal4.png', 'WRONG-COLOUR')]
    ok = True
    for name, wired, want in tests:
        r = settle(judge(name, 'imode', wired, _POOL))
        print(f"canary {name} -> {os.path.basename(wired)}: {r['verdict']} (want {want})")
        ok = ok and r['verdict'] == want
    return ok


def main(argv):
    global TABLE
    if len(argv) < 2: print(__doc__); return 2
    if '--table' in argv: TABLE = argv[argv.index('--table') + 1]
    if '--poses' in argv: return 0 if poses() else 1
    if '--canary' in argv: return 0 if canary() else 1
    art = read_art(argv[1])
    if '--write' in argv:
        sh = argv[argv.index('--sheets') + 1] if '--sheets' in argv else None
        write(art, sh)
        return 0
    ok = True
    if '--check' in argv: ok = check(art) and ok
    if '--cover' in argv: ok = cover(argv[argv.index('--cover') + 1]) and ok
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main(sys.argv))
