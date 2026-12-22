#!/usr/bin/env python3
"""Which tile of i-mode's own tilesets a map chip is, proven by the i-mode game's own map pictures (assets/imode_extract/maps/mobile; PHASE2.md P7, Milestone 127).

A picture is laid over our map of the same number where most of its cells hold the tileset tile of the same index. A cell counts when the tileset's tiles of the same
index, laid over each other as our map lays its chips, are the picture's cell pixel for pixel. Only sheets whose Android
palette is the picture's own (most proven chips were shown before already) are used: the others are recoloured and compare with nothing.

chip_proof.txt (written by chip_search/proven.py, read by the checks):
  sheet  <mcN_P> <tileset file> <chip> <chip>=<tile> ...    the tile the pictures show most often where our maps lay the chip (mostly the same index;
                                another tile where Android split one chip into several), and the chips accepted by eye that no picture shows
  left   <mcN_P>:<chip> ...     proven, but not shown: Android's outline or thing is another one
  map    <picture> <scenario>:<map> <dx> <dy> <cells> <cells our map shows exactly as i-mode's>

usage: chip_proof.py --check LIVE MAPS      every proven chip is live (LIVE = ffd --dump-chip-atlases, MAPS = --dump-maps); no map shows fewer of i-mode's cells than noted
       chip_proof.py --note LIVE MAPS       notes the cells of these atlases anew (after chip_search/proven.py, which writes the file)"""
import collections, glob, os, re, sys
import numpy as np
from PIL import Image
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import chip_table as ct

ROOT = ct.ROOT
TXT = os.path.join(ROOT, 'tools/imode_art/chip_proof.txt')
PICS, SETS = 'assets/imode_extract/maps/mobile/', 'imode_extract/tilesets/mobile/'
number = lambda f: int(re.search(r'entry(\d+)_', f).group(1))


def solid(c):
    c = c.copy(); c[c[..., 3] == 0] = 0; c[..., 3][c[..., 3] > 0] = 255
    return c


def tileset(f): return solid(ct.tiles(os.path.join(ROOT, 'assets', f), 16))


def load_maps(path):
    out, var = {}, ct.variants()  # (a sheet with rows of its own on this map: (27, '0@3_500+3_505'))
    def sheet(ch, i, n, p): v = var.get((f'mc{n}_{p}', int(ch), int(i))); return int(n), v.split('_', 1)[1] if v else int(p)
    for l in open(path):
        p = l.split()
        if p[0] == 'map': m = dict(w=int(p[3]), h=int(p[4]), s=(sheet(p[1], p[2], p[5], p[6]), sheet(p[1], p[2], p[7], p[8])), L=[]); out[int(p[1]), int(p[2])] = m
        elif p[0] == 'L' and p[2] != '-': m['L'].append(np.frombuffer(bytes.fromhex(p[2]), '>u2').reshape(m['h'], m['w']).astype(int))
    for (c, i, x, y, n), (a, b) in ct.cells().items():  # (single cells that show another chip of the sheet)
        m = out[c, i]; hit = [(L, j) for L in m['L'] for j in (0, 1) if m['s'][j][0] == n and L[y, x] == j * 256 + a]; assert hit, f'chip_table.txt: cell {c}:{i} {x},{y} has no chip {a}'
        for L, j in hit: L.flags.writeable or L.setflags(write=True); L[y, x] = j * 256 + b
    return out


def picture(f):
    r = np.array(Image.open(f).convert('RGB')); h, w = r.shape[0] // 16, r.shape[1] // 16
    return r[:h * 16, :w * 16].reshape(h, 16, w, 16, 3).transpose(0, 2, 1, 3, 4)


def pictures(): return {re.match(r'\w+?__map\d+', os.path.basename(f)).group(): f for f in sorted(glob.glob(os.path.join(ROOT, PICS, '*.png')))}


class Live:
    def __init__(self, folder, android=None): self.f, self.a, self.c = folder, android, {}

    def __getitem__(self, s):
        if s not in self.c:
            p = [q for q in (f'{self.f}/mc{s[0]}_{s[1]}.dat.png', f'{self.a}/mc{s[0]}_{s[1]}.dat.png') if os.path.exists(q)]
            self.c[s] = solid(ct.tiles(p[0], 32)[:, ::2, ::2]) if p else None
        return self.c[s]


def cells(m, P, dx, dy):
    """(y, x) of the picture -> the chips our map lays there, lowest first"""
    for y in range(P.shape[0]):
        for x in range(P.shape[1]):
            Y, X = y + dy, x + dx
            if 0 <= Y < m['h'] and 0 <= X < m['w']:
                s = tuple((int(L[Y, X]) >> 8, int(L[Y, X]) & 255) for L in m['L'] if 0 < L[Y, X] < 512)
                if s: yield y, x, s


def compose(stack, src, cache):
    """the cell's picture, and the chips of which at least 12 pixels are seen"""
    if stack not in cache:
        o, vis = np.zeros((16, 16, 3), np.uint8), []
        for j, c in stack:
            if src[j] is None or c >= len(src[j]): o = None; break
            t = src[j][c]; m = t[..., 3] > 0; o[m] = t[m][:, :3]; vis = [(a, b, v & ~m) for a, b, v in vis] + [(j, c, m)]
        cache[stack] = o, [(a, b) for a, b, v in vis if v.sum() >= 12]
    return cache[stack]


def equal(m, P, dx, dy, src):
    cache, n, e, seen = {}, 0, 0, collections.Counter()
    for y, x, s in cells(m, P, dx, dy):
        o, v = compose(s, src, cache); n += 1
        if o is not None and np.array_equal(o, P[y, x]): e += 1; seen.update(v)
    return n, e, seen


def index(sets):
    idx = collections.defaultdict(set)
    for g, t in sets.items():
        for i in range(len(t)):
            if t[i][..., 3].all() and len(np.unique(t[i].reshape(-1, 4), axis=0)) > 2: idx[t[i][..., :3].tobytes()].add((number(g), i))
    return idx


def align(idx, maps, f, P):
    """the offsets (dy, dx) at which the picture P lies on our maps of its number"""
    mid = int(re.search(r'__map(\d+)', f).group(1)); flat = []; known = 0
    for y in range(P.shape[0]):
        for x in range(P.shape[1]):
            q = idx.get(P[y, x].tobytes(), ()); known += bool(q); flat += [(y, x, n, i) for n, i in q]
    for k, m in maps.items():
        if k[1] != mid: continue
        votes = collections.Counter()
        for L in m['L']:
            pos = collections.defaultdict(list)
            for y, x in np.argwhere((L > 0) & (L < 512)): v = int(L[y, x]); pos[m['s'][v >> 8][0], v & 255].append((int(y), int(x)))
            for y, x, n, i in flat:
                l = pos.get((n, i), ())
                if len(l) <= 400: votes.update((yy - y, xx - x) for yy, xx in l)
        top = votes.most_common(2)
        if top and top[0][1] >= 12 and top[0][1] > known * .15 and (len(top) < 2 or top[0][1] > top[1][1] * 1.3): yield k, top[0][0]


def find(live, android, maps_path, moved):
    """sheets: sheet -> (its tileset file, {chip: tile}) as the pictures show them; where: sheet, chip -> [places, the live tile right, the same index right, the
    tile seen most often right, that tile]; moved: chips whose most frequent tile is only the neighbour of a thing that stands one cell further on Android; pairs: the pictures and their maps"""
    names = [p[len(os.path.join(ROOT, 'assets/')):] for p in sorted(glob.glob(os.path.join(ROOT, 'assets', SETS, '*/*.png')))]
    sets = {f: tileset(f) for f in names if Image.open(os.path.join(ROOT, 'assets', f)).size == (256, 256)}
    maps, live, pairs, pics = load_maps(maps_path), Live(live, android), [], {}
    proof, idx, by = collections.defaultdict(collections.Counter), index(sets), collections.defaultdict(list)
    for f in sets: by[number(f)].append(f)
    for name, f in pictures().items():
        pics[name] = P = picture(f)
        for k, (dy, dx) in align(idx, maps, f, P):
            m = maps[k]; tops = [(y, x, s[-1]) for y, x, s in cells(m, P, dx, dy)]; src = [None, None]; own = [None, None]
            for j in (0, 1):  # the tileset (chapter, palette) of each of the map's two sheets: the one with the most cells
                n = {g: sum(1 for y, x, (a, c) in tops if a == j and sets[g][c][..., 3].all() and np.array_equal(sets[g][c][..., :3], P[y, x])) for g in by[m['s'][j][0]]}
                if n: own[j] = max(n, key=n.get); src[j] = sets[own[j]]
            n, e, seen = equal(m, P, dx, dy, src)
            for (j, c), v in seen.items(): proof[m['s'][j], c][own[j]] += v
            pairs.append((name, k, dx, dy, n, e))
    sheets = {}
    for s in sorted({s for s, _ in proof}):
        files, n, same = collections.Counter(), 0, 0
        for (q, c), v in proof.items():
            if q != s: continue
            n += 1; a, b = sets[v.most_common(1)[0][0]][c], live[s][c]; m = (a[..., 3] > 0) & (b[..., 3] > 0); same += m.any() and np.array_equal(a[m], b[m]); files.update({f: k for f, k in v.items() if f.endswith(f'pal{s[1]}.png')})
        if files and same >= .4 * n: sheets[s] = files.most_common(1)[0][0], {}
    best, where, shows = {}, collections.defaultdict(lambda: [0, 0, 0, 0, -1]), collections.defaultdict(collections.Counter)
    for p in pairs:
        if p[5] > .4 * p[4] and (p[1] not in best or p[5] / p[4] > best[p[1]][5] / best[p[1]][4]): best[p[1]] = p
    for name, k, dx, dy, *_ in best.values():  # each map once, with its best picture
        m, P = maps[k], pics[name]; old = [live[s] if s[0] >= 0 else None for s in m['s']]; new = [sets[sheets[s][0]] if s in sheets else o for s, o in zip(m['s'], old)]; co, cn = {}, {}
        for y, x, st in cells(m, P, dx, dy):
            j, c = st[-1]; q = m['s'][j], c
            if q[0] not in sheets: continue
            z = where[q]; z[0] += 1
            for i, (src, ca) in enumerate(((old, co), (new, cn))): o = compose(st, src, ca)[0]; z[1 + i] += o is not None and np.array_equal(o, P[y, x])
            if live[q[0]][c][..., 3].mean() > 247: shows[q][P[y, x].tobytes()] += 1
    for s, (f, tiles_) in sheets.items():
        t = sets[f]; own = {}
        for c in range(256):
            if t[c][..., 3].all() and t[c].any(): own.setdefault(t[c][..., :3].tobytes(), c)
        for (q, c), z in where.items():
            if q != s: continue
            for b, n in shows[q, c].most_common():
                if b in own: z[3], z[4] = n, own[b]; break
        for c in range(len(t)):
            n, o, i, w, tile = where[s, c] if (s, c) in where else (0, 0, 0, 0, -1)
            if w > max(o, i) and w >= 3 and w >= .6 * n and (s, c) not in moved: tiles_[c] = tile
            elif i and i >= o: tiles_[c] = c
            elif o:
                b = live[s][c][..., :3].tobytes()
                if live[s][c][..., 3].all() and b in own: tiles_[c] = own[b]
            elif not n and any(np.array_equal(sets[g][c], t[c]) for g in proof.get((s, c), ())): tiles_[c] = c  # (seen under another chip only)
    return sheets, dict(where), [p[:4] for p in pairs], maps, live


def read():
    sheets, left, maps = {}, set(), []
    for l in open(TXT):
        p = l.split()
        if not p or p[0][0] == '#': continue
        s = lambda q: tuple(map(int, q[2:].split('_')))
        if p[0] == 'sheet': sheets[s(p[1])] = p[2], {int(q.split('=')[0]): int(q.split('=')[-1]) for q in p[3:]}
        elif p[0] == 'left': left |= {(s(q.split(':')[0]), int(q.split(':')[1])) for q in p[1:]}
        else: maps.append((p[1], tuple(map(int, p[2].split(':'))), *map(int, p[3:])))
    return sheets, left, maps


def measure(pairs, maps, live):
    pics = pictures(); last = None
    for name, k, dx, dy, *_ in pairs:
        if last != name: P, last = picture(pics[name]), name
        yield name, k, dx, dy, *equal(maps[k], P, dx, dy, [live[s] if s[0] >= 0 else None for s in maps[k]['s']])[:2]


def write(sheets, left, pairs, maps, live):
    w = open(TXT, 'w'); w.write('# The map chips proven by the i-mode game\'s own map pictures. Written by tools/imode_art/chip_search/proven.py (its head explains the lines: chip_proof.py).\n')
    for s, (f, cs) in sorted(sheets.items()): w.write(f'sheet mc{s[0]}_{s[1]} {f} ' + ' '.join(f'{c}' if c == t else f'{c}={t}' for c, t in sorted(cs.items())) + '\n')
    w.write('left ' + ' '.join(f'mc{s[0]}_{s[1]}:{c}' for s, c in sorted(left)) + '\n')
    for name, k, dx, dy, n, e in measure(pairs, maps, live): w.write(f'map {name} {k[0]}:{k[1]} {dx} {dy} {n} {e}\n')


def note(folder, maps_path):
    sheets, left, pairs = read(); write(sheets, left, pairs, load_maps(maps_path), Live(folder)); return 0


def check(folder, maps_path):
    sheets, left, pairs = read(); live, maps, bad, n = Live(folder), load_maps(maps_path), [], 0
    for s, (f, cs) in sheets.items():
        t = tileset(f)
        for c, k in sorted(cs.items()):
            if (s, c) in left: continue
            n += 1; x, y = live[s][c], t[k]; m = (x[..., 3] > 0) & (y[..., 3] > 0)
            if not m.any() or not np.array_equal(x[m], y[m]): bad.append(f'mc{s[0]}_{s[1]}:{c}: not i-mode\'s own tile ({f} {k})')
    had = e0 = e1 = 0
    for old, (name, k, dx, dy, c, e) in zip(pairs, measure(pairs, maps, live)):
        had += c; e0 += old[5]; e1 += e
        if e < old[5]: bad.append(f'map {k[0]}:{k[1]}: {e} of {c} cells are i-mode\'s own picture ({name}), noted {old[5]}')
    for kind in ('own tile', 'own picture'):
        for b in [b for b in bad if kind in b][:5]: print('FAIL', b)
    print(f'chip proof: {n} chips are i-mode\'s own tile, {len(left)} listed as left; {e1} of {had} cells of {len(pairs)} maps equal i-mode\'s own pictures ({100 * e1 / had:.1f}%), {len(bad)} wrong')
    return 1 if bad else 0


if __name__ == '__main__':
    a = sys.argv[1:]
    if a[:1] in (['--check'], ['--note']) and len(a) == 3: sys.exit((check if a[0] == '--check' else note)(*a[1:]))
    sys.exit(__doc__)
