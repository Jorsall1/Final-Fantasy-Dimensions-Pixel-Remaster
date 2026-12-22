#!/usr/bin/env python3
"""The map chips that show another installed i-mode tile than their own atlas's (tools/imode_art/chip_table.txt -> src/game/imode_chip_table.inc;
the loader: game/asset_override.cpp BuildChipAtlas). No picture is changed: a row names the sheet's chip and the file and tile that is shown.

usage: chip_table.py --write | --files                the .inc; the tileset files the table reads (for build_windows.sh)
       chip_table.py --check [FOLDER LIVE MAPS]       rows and .inc; with FOLDER (Android sheets, ffd --dump-texture), LIVE (ffd --dump-chip-atlases)
                                                      and MAPS (ffd --dump-maps): every row is what the live atlas shows, and the colour steps between
                                                      neighbouring tiles of every map against the Android map's (LIMITS)"""
import collections, os, re, sys
import numpy as np
from PIL import Image

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..')
TXT, INC = os.path.join(ROOT, 'tools/imode_art/chip_table.txt'), os.path.join(ROOT, 'src/game/imode_chip_table.inc')
# The colour step between two neighbouring tiles less the step of the same two on Android, by chip: how many chips lie above 20 / 30 / 45
# (Milestones 127, 128, 131, 133: i-mode's own step is the second reference. What is left: PHASE2.md P7)
LIMITS = {20: 169, 30: 29, 45: 1}  # (Milestone 134: 159 -> 164, the ground fixes chip_meet.py measures; Milestone 135: -> 167, the forests of one drawing and one table: Android shades their edge crowns darker; Milestone 137: -> 169, the fern beds' foot is the full fern tile i-mode's own pictures show there (it meets the ground in a straight edge); summaries "Weakened tests")


def base(s): return s.split('@')[0]  # mc27_0@3_500+3_505 (Milestone 133): the sheet's rows on these maps only (scenario_map), on top of its others


def key(s): n, p = base(s)[2:].split('_'); return int(n), int(p), s


def variants():
    """(sheet, scenario, map) -> the sheet's name on that map"""
    return {(base(s), *map(int, m.split('_'))): s for s in {p[0] for p in lines()} if '@' in s for m in s.split('@')[1].split('+')}


CUT = 256  # added to the tile: shown through the Android chip's outline (`cut` in the file)


REDONE = os.path.join(ROOT, 'tools/imode_art/chip_redone.txt')


def lines(): return [p for p in (l.split() for l in open(TXT)) if p and p[0][0] != '#' and p[0] != 'cell']


def cells():
    """(Milestone 134) single cells of a map that show another chip of the same sheet: i-mode's own picture has two tiles there where Android's map has one chip twice.
    (scenario, map, x, y, the sheet's number) -> (chip, shown chip)"""
    return {(int(p[2]), int(p[3]), int(p[4]), int(p[5]), key(p[1])[0]): (int(p[6]), int(p[7])) for p in (l.split() for l in open(TXT)) if p and p[0] == 'cell'}


def rows():
    """(sheet, chip, file, tile) of every chip; a line `sheet * file` (Milestone 128): every chip the file draws, at its own place"""
    out = []; one = {(p[0], int(p[1])) for p in lines() if p[1] != '*'}  # (Milestone 137: a chip's own row wins over its sheet's `*` line, also one into the same file)
    for p in lines():
        if p[1] != '*': out.append((p[0], int(p[1]), p[2], int(p[3]) + CUT * (p[4:] == ['cut']))); continue
        t = os.path.join(ROOT, 'assets', p[2][:-3] + 'txt'); out += [(p[0], c, p[2], c) for c, x in enumerate(''.join(open(t).read().split()) if os.path.exists(t) else '') if x != '0' and (p[0], c) not in one]
    return out


def redone():
    """sheet -> (sha1, {chip: (the sheet it was drawn from, its chip there)}): chip_redone.txt. Of a sheet drawn from twins (@) the main one's chips only:
    the steps between two donors' chips are no i-mode drawing's"""
    out = {}
    for p in (l.split() for l in open(REDONE)) if os.path.exists(REDONE) else ():
        if p[0][0] == '#': continue
        if p[2][:2] == 'g:': out[p[0]] = p[1], {}  # (Milestone 133: only chips of chip_search/ground.py, no donor's drawing)
        elif p[2] == '@': q, cs = p[3].split(':'); out[p[0]] = p[1], {int(c.split('=')[0]): ('mc' + q, int(c.split('=')[-1])) for c in cs.split(',')}
        else: out[p[0]] = p[1], {c: (f"{p[0].split('_')[0]}_{q}", c) for c, q in enumerate(p[2]) if q.isdigit()}
    return out


def save(rs, whole=None):
    """chip_table.txt and the .inc anew from {(sheet, chip): (file, tile)}; whole: its `sheet * file` lines (None: they stay)"""
    if whole is None: whole = [' '.join(p) + '\n' for p in lines() if p[1] == '*']
    files = {l.split()[2] for l in whole}; rs = {k: v for k, v in rs.items() if v[0] not in files or v[1] % CUT != k[1]}  # (a row into a `*` file that shows another of its tiles stays)
    head = ''.join(l for l in open(TXT) if l[0] == '#'); single = ''.join(l for l in open(TXT) if l[:5] == 'cell '); rs = sorted(rs.items(), key=lambda r: (key(r[0][0]), r[0][1]))
    text = head + ''.join(f'{s} {c} {f} {t % CUT}{" cut" if t >= CUT else ""}\n' for (s, c), (f, t) in rs) + ''.join(whole) + single
    open(TXT, 'w').write(text); open(INC, 'w').write(inc())


def doubled(tile, android, cut):
    """a row's 16 px tile as the atlas holds it; cut: to the Android chip's outline (asset_override.cpp OverlayTableChips)"""
    t = tile.copy()
    if cut: t[(android[..., 3] > 0).reshape(16, 2, 16, 2).sum((1, 3)) < 2] = 0
    return t.repeat(2, 0).repeat(2, 1)


def inc():
    rs = [(p[0], -1, p[2], 0) if p[1] == '*' else (p[0], int(p[1]), p[2], int(p[3]) + CUT * (p[4:] == ['cut'])) for p in lines()]
    files = sorted({r[2] for r in rs}); no = {f: i for i, f in enumerate(files)}
    o = ['// Written by tools/imode_art/chip_table.py --write from chip_table.txt: do not edit.', 'constexpr const char *kChipFiles[] = {']
    sets = sorted({r[0].split('@')[1] for r in rs if '@' in r[0]})
    o += [f'    "{f}",' for f in files] + ['};', 'constexpr const char *kChipMapNames[] = {  // map sets: scenario_map+scenario_map'] + [f'    "{x}",' for x in sets]
    o += ['};', 'constexpr ChipMap kChipMaps[] = {  // map set, scenario, map'] + ['    {%d, %s},' % (i + 1, m.replace('_', ', ')) for i, x in enumerate(sets) for m in x.split('+')]
    an = animated(); o += ['};', 'constexpr ChipCell kChipCells[] = {  // scenario, map, x, y, sheet, chip, its frames, shown chip, its frames']
    o += ['    {%s},' % ', '.join(map(str, (*k, a, an.get((k[4], a), 1), b, an.get((k[4], b), 1)))) for k, (a, b) in cells().items()]
    o += ['};', 'constexpr ChipRow kChipRows[] = {  // sheet, palette, chip (-1: every chip the file draws), file, tile, map set (0: every map)']
    line = '   '
    for s, c, f, t in rs:
        n, p, _ = key(s); e = f' {{{n}, {p}, {c}, {no[f]}, {t}, {sets.index(s.split("@")[1]) + 1 if "@" in s else 0}}},'
        if len(line) + len(e) > 150: o.append(line); line = '   '
        line += e
    return '\n'.join(o + [line, '};']) + '\n'


def tiles(path, t):
    a = np.array(Image.open(path).convert('RGBA')); a = a[:a.shape[0] // t * t, :16 * t]
    c = a.reshape(a.shape[0] // t, t, 16, t, 4).transpose(0, 2, 1, 3, 4).reshape(-1, t, t, 4).copy()
    c[(c[..., 0] > 240) & (c[..., 1] < 20) & (c[..., 2] > 240)] = 0
    c[c[..., 3] < 128] = 0
    return c


def edges(c):
    """left, right, top, bottom: the mean colour of the outer quarter in 4 pieces, and whether the piece is drawn (3 of 4 pixels)"""
    t = c.shape[1]; q = t // 4; c = c.astype(float); m = (c[..., 3:] > 127) * 1.; r = c[..., :3] * m; o = []
    for s in (np.s_[:, :, :q], np.s_[:, :, t - q:], np.s_[:, :q], np.s_[:, t - q:]):
        x, w = r[s], m[s]
        if len(o) > 1: x, w = x.swapaxes(1, 2), w.swapaxes(1, 2)
        x = x.reshape(len(c), 4, q, q, 3).sum((2, 3)); w = w.reshape(len(c), 4, q, q, 1).sum((2, 3))
        o.append(np.concatenate([x / np.maximum(w, 1), (w >= q * q * .75) * 1.], -1))
    return np.stack(o, 1)


FLICKER = 8  # how much more than Android's the mean colour of an animated chip may change from frame to frame


def animated():
    """(chip image, chip) -> frames, from capk.dat (FieldClass::LoadChipAttribute @ 0x3bb8e8: bit 8, bits 11..14)"""
    import struct, obb_names
    d, r = obb_names.entries(os.path.join(ROOT, 'orig/android/assets/main.obb')); o, n = r['capk.dat']; b = d[o:o + n]; out = {}
    for i in range(struct.unpack_from('<I', b)[0]):
        p = struct.unpack_from('<I', b, 4 + 4 * i)[0]
        for c in range(struct.unpack_from('>H', b, p)[0]):
            v = struct.unpack_from('>I', b, p + 2 + 7 * c)[0]
            if v >> 8 & 1: out[i, c] = v >> 11 & 15
    return out


def flicker(frames):
    m = [(x[..., :3].astype(float) * (x[..., 3:] > 127)).sum((0, 1)) / max((x[..., 3] > 127).sum(), 1) for x in frames]
    return max(np.abs(x - m[0]).mean() for x in m)


class Steps:
    """chip -> mean over its neighbours in all maps of |step on our map - step on the Android map|. Where both tiles are i-mode's drawing, i-mode's own step counts as
    well: the smaller difference (PHASE2.md P7: larger than both -> flagged): the tiles its own maps prove (chip_proof.txt), and the sister palette's tiles of a sheet
    redone from them (chip_redone.txt; Milestone 128)"""

    def __init__(self, android, live, maps):
        import chip_proof
        self.proof, self.android, self.live, self.E, self.owns, self.by = chip_proof.read()[0], android, live, {}, {}, collections.defaultdict(list)
        pairs = collections.Counter(); var = variants()
        for l in open(maps):
            p = l.split()
            if p[0] == 'map': w, h, s = int(p[3]), int(p[4]), [var.get((x, int(p[1]), int(p[2])), x) for x in (f'mc{p[5]}_{p[6]}', f'mc{p[7]}_{p[8]}')]
            elif p[0] == 'L' and p[2] != '-':
                a = np.frombuffer(bytes.fromhex(p[2]), '>u2').reshape(h, w).astype(int)
                for x, y, d in ((a[:, :-1], a[:, 1:], 0), (a[:-1], a[1:], 1)):
                    k = (x > 0) & (y > 0) & (x < 512) & (y < 512); v, n = np.unique(x[k] * 512 + y[k], return_counts=True)
                    for q, c in zip(v.tolist(), n.tolist()): pairs[s[q >> 17], q >> 9 & 255, s[q >> 8 & 1], q & 255, d] += c
        self.pairs = pairs
        for k in pairs:
            for s in {k[0], k[2]}: self.by[s].append(k)
        for s, (_, src) in redone().items():
            T = {q: self.atlas(q)[:, ::2, ::2] for q in {q for q, _ in src.values()}}; self.owns[s] = {c: T[q][k] for c, (q, k) in src.items()}

    def atlas(self, s):
        f = f'{self.live}/{s}.dat.png'
        return tiles(f if os.path.exists(f) else f'{self.android}/{base(s)}.dat.png', 32)

    def own(self, s, t): self.owns[s] = t; self.E.pop(s, None)  # i-mode's drawing of the sheet's chips: chip -> 16 px tile

    def keep(self, s, new):  # the sheet is drawn with these 16 px tiles from now on
        a, b, o = self.get(s); t = np.zeros((len(a), 16, 16, 4), np.uint8)
        for c, x in new.items(): t[c] = x
        t = edges(t); b = b.copy()
        for c in new: b[c] = t[c]
        self.E[s] = a, b, o

    def get(self, s):
        if s not in self.E:
            a = edges(tiles(f'{self.android}/{base(s)}.dat.png', 32)); b = edges(self.atlas(s)); o = np.zeros_like(a); k = s if '@' in s else key(s)[:2]; t = {}
            if k in self.proof: f, cs = self.proof[k]; q = tiles(os.path.join(ROOT, 'assets', f), 16); t = {c: q[i] for c, i in cs.items()}
            elif s in self.owns: t = self.owns[s]
            elif '@' in s: t = {c: tiles(os.path.join(ROOT, 'assets', f), 16)[i % CUT] for q, c, f, i in rows() if q == s and f.startswith('imode_extract')}  # (i-mode's map pictures show these)
            t = {c: x for c, x in t.items() if c < len(o)}
            if t: o[list(t)] = edges(np.stack(list(t.values())))
            self.E[s] = a, b, o
        return self.E[s]

    def measure(self, keys, only=None):
        tot, wei = collections.Counter(), collections.Counter()
        for k in keys:
            s, c, t, e, d = k; (a, b, g), (p, q, h), (i, j) = self.get(s), self.get(t), ((1, 0), (3, 2))[d]
            if c >= len(a) or e >= len(p): continue
            a, b, g, p, q, h = a[c, i], b[c, i], g[c, i], p[e, j], q[e, j], h[e, j]; ok = a[:, 3] * b[:, 3] * p[:, 3] * q[:, 3]
            if not ok.any(): continue
            v = (np.abs((b - q) - (a - p))[:, :3].mean(1) * ok).sum() / ok.sum()
            own = ok * g[:, 3] * h[:, 3]
            if own.any(): v = min(v, (np.abs((b - q) - (g - h))[:, :3].mean(1) * own).sum() / own.sum())
            for x in {(s, c), (t, e)}: tot[x] += v * self.pairs[k] ** .5; wei[x] += self.pairs[k] ** .5
        return {x: tot[x] / wei[x] for x in tot if only in (None, x[0])}

    def all(self): return self.measure(self.pairs)

    def sheet(self, s, atlas):
        """the same for one sheet's chips, drawn with this atlas (32 px tiles)"""
        was = self.get(s); self.E[s] = was[0], edges(atlas), was[2]; v = self.measure(self.by[s], s); self.E[s] = was; return {c: x for (_, c), x in v.items()}


def seams(android, live, maps): return Steps(android, live, maps).all()


def main():
    a = sys.argv[1:]; rs = rows(); bad = []
    if '--write' in a: open(INC, 'w').write(inc())
    if '--files' in a: print('\n'.join(sorted({r[2] for r in rs} | {p[2][:-3] + 'txt' for p in lines() if p[1] == '*'})))
    if '--check' not in a: return 0
    if open(INC).read() != inc(): bad.append('imode_chip_table.inc is not chip_table.txt (chip_table.py --write)')
    if len({r[:2] for r in rs}) != len(rs): bad.append('a chip has two rows')
    cache = {}
    src = lambda f: cache[f] if f in cache else cache.setdefault(f, tiles(os.path.join(ROOT, 'assets', f), 16))
    for s, c, f, t in rs:
        if not os.path.exists(os.path.join(ROOT, 'assets', f)): bad.append(f'{s}:{c}: {f} is missing')
        elif not src(f)[t % CUT][..., 3].any(): bad.append(f'{s}:{c}: {f} has nothing at tile {t % CUT}')
    a = [x for x in a if x[:2] != '--']
    if a and not bad:
        live, andr = {}, {}
        for s, c, f, t in rs:
            if s not in live: live[s], andr[s] = tiles(f'{a[1]}/{s}.dat.png', 32), tiles(f'{a[0]}/{base(s)}.dat.png', 32)
            if not np.array_equal(live[s][c], doubled(src(f)[t % CUT], andr[s][c], t >= CUT)): bad.append(f'{s}:{c}: the live atlas does not show {f} tile {t % CUT}')
        n = 0
        an = animated()
        for s in sorted(f[:-8] for f in os.listdir(a[1]) if f.endswith('.dat.png')):
            if s not in live: live[s] = tiles(f'{a[1]}/{s}.dat.png', 32)
            A = tiles(f'{a[0]}/{base(s)}.dat.png', 32)
            for (i, c), k in an.items():
                fr = range(c, c + k)
                if f'mc{i}' != s.split('_')[0] or k < 2 or c + k > len(A) or not (A[fr][..., 3] > 0).any(): continue
                n += 1; v, w = flicker(live[s][fr]), flicker(A[fr])
                if v > w + FLICKER: bad.append(f'{s}:{c}: its {k} animation frames change colour by {v:.0f} (Android {w:.0f})')
        print(f'{n} animated chips')
        sm = seams(*a)
        for x, n in LIMITS.items():
            k = sum(v > x for v in sm.values()); print(f'colour steps above {x}: {k} of {len(sm)} chips (limit {n})')
            if k > n: bad.append(f'{k} chips with a colour step above {x} (limit {n}): ' + ' '.join(f'{s}:{c}={v:.0f}' for (s, c), v in sorted(sm.items(), key=lambda q: -q[1])[:8]))
    for kind in ('colour step above', 'animation frames', 'does not show', ''):  # (the first five of each kind)
        for b in [b for b in bad if (kind in b if kind else not re.search('colour step above|animation frames|does not show', b))][:5]: print('FAIL', b)
    print(f'chip table: {len(rs)} rows from {len({r[2] for r in rs})} files, {len(bad)} wrong')
    return 1 if bad else 0


if __name__ == '__main__': sys.exit(main())
