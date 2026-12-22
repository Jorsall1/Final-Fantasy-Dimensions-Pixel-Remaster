#!/usr/bin/env python3
"""ONE OBJECT, ONE DRAWING (Milestone 135, PHASE2.md P13 part 2): the tiles that make up one kind of tree / forest / plant bed are chosen as a SET, all from one i-mode
tileset through one colour table, never tile by tile by the best colour.

SETS     (sheet, the i-mode tileset file, the chips): Android drew these sheets as a recolouring of i-mode's own layout (the same chip numbers hold the same part of
         the object: chip_meet.py --shade finds the lines where two drawings met).
TABLE    one colour table for the whole set: the i-mode tiles' colours in the order of their brightness take Android's pixels (at i-mode's size) of the set's whole
         tiles (no ground, nothing see-through) in the same order, each as many as it has pixels, and become their mean: Android's light and shade in i-mode's
         drawing. A colour those tiles do not have is ground (i-mode's forest shares its greens with its grass).
GROUND   where Android's chip shows the plain ground beside it (the plain chip its cells stand beside most on the maps), our plain chip's own pixels at that place
         (P7's rule: the neighbour's own ground pixels). SHADE: where Android's colour has the ground's hue but not its light (the object's shadow on the ground),
         a second table from those pixels: each colour Android's median at its places (the shadow is a soft area where Android's is) (i-mode draws the crowns' shade and their shadow on the grass with the same dark greens).
OWN      a tree the sheet's own i-mode tileset has whole: its tiles as they are.
Nothing is painted: every pixel is an i-mode drawing's pixel through the table or our plain ground's pixel. i-mode's own tiles and chips its map pictures prove
are never changed (none of these are).

usage (repository's root): sets.py LIVE [--only mcN_P,..]   LIVE = ffd --dump-chip-atlases of the game as it is. Writes the sheets into round7/redone (recolour.py's OUT),
                                                       chip_redone.txt, chip_table.txt and the .inc; then recolour.py --install
                                                       --only: these sheets' sets only (Milestone 140: mc38_1, the barrels; mc28_1, the bush; 141: mc27_0, PLAIN)"""
import collections, os, sys
sys.path[:0] = [os.path.dirname(os.path.abspath(__file__))]
import numpy as np, recolour as R, chip_table as ct, chip_meet as M
from PIL import Image, PngImagePlugin

I24 = 'assets/imode_extract/tilesets/mobile/Chapter_3/entry024_pal1.png'  # i-mode tileset 24 (the forest of 13 / 24: the same drawing in every palette)
FOREST = (156, 157, 158, 159, 168, 169, 173, 174, 189, 190, 206, 207, 222, 223, 238, 239, 254, 255)  # crowns: top, inside, edges, foot; the trunks below them
FERNS = (48, 49, 50, 51, 52, 64, 65, 66, 67, 68, 80, 81, 82, 83, 84)  # the bed of ferns
I63 = 'assets/imode_extract/tilesets/mobile/Postgame/entry063_pal1.png'  # i-mode tileset 63 in sheet 63_1's palette: its own green and white trees
TREES = (46, 47, 62, 63, 78, 79, 94, 95)  # the green tree: crown top, middle, foot, trunk (the white tree beside it stays: its foot stands on our ground)
PATH = (16, 17, 18, 21)  # the grass above a path's edge (13_0's drawing had its light grass specks drawn white)
OWN = [('mc63_1', I63, TREES)]  # i-mode's own tiles of the sheet's own tileset, shown as they are (one tree was its own tile at 79 and recoloured ones round it)
I38 = 'assets/imode_extract/tilesets/mobile/Chapter_4/entry038_pal1.png'  # (Milestone 140) i-mode tileset 38 in palette 1: whole barrels on dark grass, as Android's 38_1
BARREL = (92, 93, 94, 95, 108, 109, 110, 111)  # the barrel group: three barrels on top, two below (the lower bodies were faded into the grass in both earlier drawings)
V7 = 'mc38_1@7_500+7_501+7_502+7_503+7_504+7_509+7_510+7_511'  # (38_1's rows on the maps of 7:5xx)
SETS = [('mc75_2', I24, FOREST), ('mc75_2', I24, FERNS), ('mc75_2', I24, PATH), ('mc75_1', I24, FOREST), ('mc75_0', I24, FOREST)]
ON = [('mc38_1', I38, BARREL), (V7, I38, BARREL)]  # (Milestone 140) ON GROUND: below
# (Milestone 140) ON TOP: a chip Android draws as a thing standing on the ground whose i-mode tile at its number is another picture, while the sheet's own i-mode
# drawing of the same thing stands see-through at another number: that drawing over our plain ground chip (both as the game shows them; sheet, chip, thing, ground).
# 28_1:197: Android's round dry bush on the dirt (5:310); i-mode's tile 197 is a square patch, its 195 the round bush (see-through), 20 the plain dirt beside it
COMPOSE = [('mc28_1', 197, 195, 20),
           # (Milestone 209, T147: the user's pick for Harmonia 0:1700 (7,22)) i-mode's tile 197 is the snowy shrub on an opaque grey-brown square, its 195 the same
           # shrub see-through; Android's 197 stands on the snow (36). The same pair in the sepia twin (11:2100) and 199 / 198 (11:3001).
           ('mc15_0', 197, 195, 36), ('mc15_1', 197, 195, 36), ('mc15_1', 199, 198, 36),
           # (Milestone 210, T149: the user's pick, 2b V6) 13_0:197, the green bush of 14:1434 on its square of another grass: its see-through twin 195 over the
           # grass 36, over i-mode's own map picture (chip_proof.txt lists it under left: the user's request wins for this box)
           ('mc13_0', 197, 195, 36),
           # the wall's left edge on the grass of 10:550 / 9:103 (a lighter band of grass along the wall): its 151 (the same edge, see-through) over 27_0:15, the grass the
           # maps lay beside it; 63_1:30, the white flowers in the grass of 12:16xx (grey corners): its 31 over its grass 119
           ('mc54_0', 212, 151, ('mc27_0', 15)), ('mc35_0', 212, 151, ('mc27_0', 15)), ('mc63_1', 30, 31, 119)]
# (Milestone 141) PLAIN: a chip of water and ground whose both kinds were another drawing's colours (27_0:12, the bank's corner in 9:404: a muddy grey water and a darker
# grass, a square in the corner of every bay): its own outline kept, each pixel the plain chip's own pixel at that place (P7's rule: the neighbour's own ground pixels),
# its water (blue: b - r > 25) the plain water's in the same animation frame, the rest the plain grass the maps lay beside it (9:404: 26_0:36). (sheet, chips = frames, water, grass)
PLAIN = [('mc27_0', (12, 13, 14), ('mc27_0', 76), ('mc26_0', 36))]


def grounds(W, s, chips):
    """chip -> the plain cell its cells stand beside most often"""
    out = {}; tops = W.U.max(1)
    for c in chips:
        g = W.chip(s, c); us = np.nonzero((W.U == g).any(1))[0]; n = collections.Counter()
        for u in us.tolist():
            for v, k in W.near[u].items(): n[v] += k
        if n: out[c] = n.most_common(1)[0][0]
    return out


def is_ground(a, p):
    """Android's chip (16 x 16 at i-mode's size) shows the plain ground p there"""
    d = a - p; e = np.abs(d).mean(-1)
    return (e < 12) | (np.abs(M.smooth(d[None], 1)[0]).mean(-1) < 6) & (e < 30)


def match(mine, theirs):
    """one colour table: the i-mode colours in the order of their brightness take Android's pixels in the same order, as many as they have pixels; each the mean of its share"""
    lum = lambda x: x.astype(np.float32) @ R.LUM
    keys, n = np.unique(mine, axis=0, return_counts=True); o = np.argsort(lum(keys), kind='stable'); keys, n = keys[o], n[o]
    t = theirs[np.argsort(lum(theirs), kind='stable')]; edge = np.round(np.concatenate([[0], np.cumsum(n)]) * len(t) / n.sum()).astype(int)
    return {tuple(k.tolist()): np.clip(np.round(t[a:max(b, a + 1)].mean(0)), 0, 255).astype(np.uint8) for k, a, b in zip(keys, edge[:-1], edge[1:])}


def chroma(x): x = x.astype(np.float32); return x / (x.sum(-1, keepdims=True) + 30)


def make(W, s, file, chips):
    """the set's tiles: each pixel by its role on Android's chip: the object (one table), the plain ground (our plain chip's pixel), the ground in the object's
    shadow (Android's colour there is nearer the ground's hue than the object's: a table of its own, as i-mode draws both with the same dark greens)"""
    T = ct.tiles(file, 16); A = M.half(W.A[[W.chip(s, c) for c in chips]]); near = grounds(W, s, chips)
    if near: near = {c: near.get(c, collections.Counter(near.values()).most_common(1)[0][0]) for c in chips}
    aop = (W.A[[W.chip(s, c) for c in chips]][..., 3] > 127).reshape(-1, 16, 2, 16, 2).sum((2, 4)) >= 2  # (cut to Android's outline, as a `cut` row)
    op = {c: (T[c][..., 3] > 0) & aop[i] for i, c in enumerate(chips)}; ground = {c: M.opened((is_ground(A[i], W.a[near[c]]) & op[c])[None])[0] if c in near else np.zeros((16, 16), bool) for i, c in enumerate(chips)}
    shade = {c: np.zeros((16, 16), bool) for c in chips}
    if near:
        cg = np.mean([chroma(W.a[v]).reshape(-1, 3).mean(0) for v in set(near.values())], 0); rest = np.concatenate([chroma(A[i][op[c] & ~ground[c]]) for i, c in enumerate(chips)])
        far = rest[np.abs(rest - cg).sum(-1) > .08]; co = np.median(far, 0) if len(far) else cg
        if np.abs(co - cg).sum() > .05:
            for i, c in enumerate(chips): q = chroma(A[i]); shade[c] = op[c] & ~ground[c] & (np.abs(q - cg).sum(-1) < np.abs(q - co).sum(-1))
    pure = [i for i, c in enumerate(chips) if not ground[c].any() and not shade[c].any() and op[c].all()] or range(len(chips))
    role = lambda idx, m: [(T[chips[i]][m(chips[i])][:, :3], A[i][m(chips[i])]) for i in idx]
    pairs = role(pure, lambda c: op[c] & ~ground[c] & ~shade[c]); table = match(*(np.concatenate(z) for z in zip(*pairs)))
    pairs = role(range(len(chips)), lambda c: op[c] & ~ground[c] & ~shade[c]); m, a = (np.concatenate(z) for z in zip(*pairs)); new = ~np.isin(m.view([('', m.dtype)] * 3).ravel(), np.array(list(table), m.dtype).view([('', m.dtype)] * 3).ravel())
    if new.sum() >= 4: table.update(match(m[new], a[new]))  # (colours the whole tiles do not have: the trunks)
    pairs = role(range(len(chips)), lambda c: shade[c]); m, a = (np.concatenate(z) for z in zip(*pairs)); dark = {}
    for k in np.unique(m, axis=0) if len(m) >= 20 else ():  # (the shadow lies where Android's does: each colour Android's median at its places)
        dark[tuple(k.tolist())] = np.clip(np.round(np.median(a[(m == k).all(-1)], 0)), 0, 255).astype(np.uint8)
    out = {}
    for i, c in enumerate(chips):
        t = T[c]; y = np.zeros((16, 16, 4), np.uint8); y[..., 3] = op[c] * 255; done = ground[c].copy()
        if c in near: y[ground[c], :3] = W.b[near[c]][ground[c]].astype(np.uint8)
        for tab, m in ((dark, shade[c]), (table, op[c] & ~ground[c] & ~shade[c]), (table, shade[c]), (dark, op[c] & ~ground[c])):
            for k, v in tab.items(): h = (t[..., :3] == k).all(-1) & m & ~done; y[h, :3] = v; done |= h
        miss = op[c] & ~done
        if miss.any() and c in near: y[miss, :3] = W.b[near[c]][miss].astype(np.uint8)  # (a colour only the ground has: the plain chip's pixel too)
        out[c] = y
    return out, (table, dark), near


def green(x): x = x[..., :3].astype(int); return x[..., 1] - x[..., 0] > 8


def beneath(W, s, chips):
    """chip -> the chip (cell number of W) the maps lay below it most often (the ground it stands on), the most common one for a chip with none"""
    n = collections.defaultdict(collections.Counter)
    for (w, h, sh, Ls) in W.maps.values():
        if s not in sh: continue
        j = sh.index(s); base = [W.ix.get(q, -1) for q in sh]
        for i, L in enumerate(Ls):
            for c in chips:
                ys, xs = np.nonzero((L >> 8 == j) & (L & 255 == c) & (L > 0) & (L < 512))
                for y, x in zip(ys.tolist(), xs.tolist()):
                    for K in Ls[:i]:
                        v = int(K[y, x])
                        if 0 < v < 512 and base[v >> 8] >= 0: n[c][base[v >> 8] * 256 + (v & 255) + 1] += 1
    every = sum(n.values(), collections.Counter())
    return {c: (n[c] or every).most_common(1)[0][0] for c in chips}


def by_light(mine, theirs):
    """(Milestone 140) a colour table that keeps i-mode's light and shade: each colour's brightness, placed between the darkest and the lightest of its kind
    (mine), takes the same place between Android's 2nd and 98th percentile (theirs) and the mean of Android's pixels nearest that brightness (a twentieth of them).
    match() hands colours shares by pixel count: an outline one i-mode pixel wide is a third of a small object, of Android's a tenth, so it came out mid-grey."""
    lum = lambda x: x.astype(np.float32) @ R.LUM
    keys = np.unique(mine, axis=0); lk, lt = lum(keys), lum(theirs); a, b = np.percentile(lt, (2, 98)); o = np.argsort(lt); n = max(1, len(o) // 20)
    out = {}
    for k, l in zip(keys, lk):
        want = a + (l - lk.min()) / max(lk.max() - lk.min(), 1) * (b - a); i = int(np.clip(np.searchsorted(lt[o], want), n // 2, len(o) - n + n // 2))
        out[tuple(k.tolist())] = np.clip(np.round(theirs[o[i - n // 2:i - n // 2 + n]].mean(0)), 0, 255).astype(np.uint8)
    return out


def warm(x): x = x[..., :3].astype(int); return x[..., 0] - x[..., 2] > 12


def make_on(W, s, file, chips):
    """ON GROUND (Milestone 140; the barrels of 38_1, whose lower bodies the earlier drawings faded into the grass): an object drawn by i-mode standing on its own
    grass, where Android's picture of it lies elsewhere in the chips (so ground and object cannot be told by Android's pixels, as make() does). The roles come from
    i-mode's own pixels: see-through stays; its greens are ground: the grass's (the greens the tiles share with the object's plainest tile) take our ground's own
    pixel at that place (the chip the maps lay below it: P7's rule), the darker ones only beside the object (its shadow) one table to Android's shadow on the grass;
    everything else is the object: one table to Android's object pixels (its pixels not of the grass's hue), the warm colours (wood) to Android's warm ones and the
    grey ones (outline, iron bands) to its grey ones, each by_light()."""
    T = ct.tiles(file, 16); A = M.half(W.A[[W.chip(s, c) for c in chips]]); under = beneath(W, s, chips)
    op = {c: T[c][..., 3] > 0 for c in chips}; gr = {c: op[c] & green(T[c]) for c in chips}
    plain = max(chips, key=lambda c: gr[c].sum()); grass = {tuple(k) for k in T[plain][gr[plain]][:, :3].tolist()}
    lum = lambda x: x.astype(np.float32) @ R.LUM
    shadow = {c: gr[c] & np.array([[tuple(p) not in grass for p in row] for row in T[c][..., :3].tolist()]) for c in chips}
    aop = (W.A[[W.chip(s, c) for c in chips]][..., 3] > 127).reshape(-1, 16, 2, 16, 2).sum((2, 4)) >= 2; ag = aop & green(A)
    mine = np.concatenate([T[c][op[c] & ~gr[c]][:, :3] for c in chips]); theirs = np.concatenate([A[i][aop[i] & ~ag[i]] for i, c in enumerate(chips)])
    obj = by_light(mine[warm(mine)], theirs[warm(theirs)]) | by_light(mine[~warm(mine)], theirs[~warm(theirs)])
    low = min(lum(W.B[under[c]][..., :3].reshape(-1, 3)).min() for c in chips)  # (Android's shadow: green pixels darker than our ground's darkest)
    ash = np.concatenate([A[i][ag[i] & (lum(A[i]) < low)] for i in range(len(chips))])
    sm = np.concatenate([T[c][shadow[c]][:, :3] for c in chips])
    dark = by_light(sm, ash) if len(sm) and len(ash) else {}
    out = {}
    for c in chips:
        t = T[c]; y = np.zeros((16, 16, 4), np.uint8); y[..., 3] = op[c] * 255; g = gr[c] & ~shadow[c] if dark else gr[c]
        y[g, :3] = W.B[under[c]][g][:, :3]
        for tab, m in ((obj, op[c] & ~gr[c]), (dark, shadow[c] if dark else np.zeros_like(g))):
            for k, v in tab.items(): h = (t[..., :3] == k).all(-1) & m; y[h, :3] = v
        out[c] = y
    return out, (obj, dark), under


def write(W, new, own=(), plain=()):
    lines = open(ct.REDONE).readlines(); note = {l.split()[0]: l.rstrip('\n') for l in lines if l[0] != '#'}
    fresh = []
    for s, tiles in new.items():
        p = f'{R.OUT}/{s}'
        if s not in note:  # (Milestone 209, T147: a sheet no tool redid before: a file of its own with only these chips drawn, '0' = the atlas's own chip)
            a = np.zeros((256, 256, 4), np.uint8); mask = list('0' * 256); info = PngImagePlugin.PngInfo()
            info.add_text('ffd-recreation', f"i-mode's own tiles of Android's {ct.base(s)}, a see-through one over the plain ground chip (tools/imode_art/chip_search/sets.py COMPOSE)")
            for c, x in tiles.items(): yy, xx = divmod(c, 16); a[yy * 16:yy * 16 + 16, xx * 16:xx * 16 + 16] = x; mask[c] = '5'
            Image.fromarray(a).save(p + '.png', pnginfo=info); open(p + '.txt', 'w').write(''.join(mask))
            note[s] = f"{s} {R.sha(p + '.png')} g:{','.join(map(str, sorted(tiles)))}"; fresh.append(s); continue
        im = Image.open(p + '.png'); a = np.array(im.convert('RGBA')); mask = list(open(p + '.txt').read())
        lab = next((x, v) for x, v in im.info.items() if x[:4] == 'ffd-'); lab = lab if 'sets.py' in lab[1] else (lab[0], lab[1] + '; sets.py')
        for c, x in tiles.items(): yy, xx = divmod(c, 16); a[yy * 16:yy * 16 + 16, xx * 16:xx * 16 + 16] = x; mask[c] = '1' if (s, c) in own else '5'  # (1: i-mode's tile as it is)
        info = PngImagePlugin.PngInfo(); info.add_text(*lab); Image.fromarray(a).save(p + '.png', pnginfo=info); open(p + '.txt', 'w').write(''.join(mask))
        w = note[s].split(); w[1] = R.sha(p + '.png')
        if w[2][:2] == 'g:':  # (Milestone 140: a sheet noted only by ground.py: its set's chips out of g:, into s: (drawn by sets.py))
            g = [x for x in w[2][2:].split(',') if int(x) not in tiles]; old = next((x[2:].split(',') for x in w[3:] if x[:2] == 's:'), [])
            w = w[:2] + ['g:' + ','.join(g)] + [x for x in w[3:] if x[:2] != 's:'] + ['s:' + ','.join(str(c) for c in sorted({int(x) for x in old} | set(tiles)))]
            note[s] = ' '.join(w); continue
        if w[2] == '@' and all((s, c) in plain for c in tiles):  # (Milestone 141: PLAIN chips are ground.py's kind: out of every donor group, into g:)
            for i in range(3, len(w)):
                if w[i][:2] == 'g:': w[i] = 'g:' + ','.join(map(str, sorted({int(x) for x in w[i][2:].split(',')} | set(tiles))))
                elif ':' in w[i]: q, cs = w[i].split(':'); keep = [x for x in cs.split(',') if int(x.split('=')[0]) not in tiles]; w[i] = q + ':' + ','.join(keep) if keep else ''
            note[s] = ' '.join(x for x in w if x); continue
        if w[2] != '@':  # (a note of one character per chip: the sister palette it was drawn from; these are the sheet's own palette's tiles)
            w[2] = ''.join(str(ct.key(s)[1]) if c in tiles else x for c, x in enumerate(w[2])); note[s] = ' '.join(w); continue
        # (the set's chips: the main donor group's, drawn from i-mode tileset 24 at the same number; out of every other group)
        q, cs = w[3].split(':'); main = {int(x.split('=')[0]): x for x in cs.split(',')}
        for c in tiles: main[c] = f'{c}={c}'
        w[3] = q + ':' + ','.join(main[c] for c in sorted(main))
        for i in range(4, len(w)):
            if w[i][:2] != 'g:' and ':' in w[i]:
                q, cs = w[i].split(':'); keep = [x for x in cs.split(',') if int(x.split('=')[0]) not in tiles]; w[i] = q + ':' + ','.join(keep) if keep else ''
        note[s] = ' '.join(x for x in w if x)
    open(ct.REDONE, 'w').write(''.join(l for l in lines if l[0] == '#') + ''.join(note[k] + '\n' for k in sorted(note, key=ct.key)))
    gone = {(s, c) for s, t in new.items() for c in t}
    rows = {(p[0], int(p[1])): (p[2], int(p[3]) + ct.CUT * (p[4:] == ['cut'])) for p in ct.lines() if p[1] != '*' and (p[0], int(p[1])) not in gone}
    whole = None
    if fresh: whole = sorted({' '.join(q) + '\n' for q in ct.lines() if q[1] == '*'} | {f'{s} * {R.REL}{s}.png\n' for s in fresh}, key=lambda l: ct.key(l.split()[0]))
    ct.save(rows, whole); print(len(new), 'sheets,', len(gone), 'chips; rows taken out:', sorted(k for k in gone if k in {(p[0], int(p[1])) for p in ct.lines() if p[1] != '*'}))


def main(live, only=None):
    W = M.World(R.AND, live, R.MAPS); D = R.Data(live); proven = R.shown(D); new = collections.defaultdict(dict)
    for s, f, chips in SETS:
        if only and ct.base(s) not in only: continue
        keep = proven.get(R.sheet(ct.base(s)), {})
        chips = tuple(c for c in chips if c not in keep and W.chip(s, c) in set(W.U.ravel().tolist()) | {W.chip(s, c)})
        chips = tuple(c for c in chips if (W.A[W.chip(s, c)][..., 3] > 127).any())  # (a chip Android leaves empty stays empty)
        out, table, near = make(W, s, f, chips)
        print(s, len(chips), 'chips,', len(table[0]), '+', len(table[1]), 'colours; ground beside:', sorted({W.name(int(W.U[v].max())) for v in near.values()}))
        for j, tab in enumerate(table):
            for k, v in sorted(tab.items(), key=lambda q: sum(q[0])): print('   ', 'object shade'.split()[j], k, '->', tuple(v.tolist()))
        new[s].update(out)
    for s, f, chips in ON:
        if only and ct.base(s) not in only: continue
        keep = proven.get(R.sheet(ct.base(s)), {}); chips = tuple(c for c in chips if c not in keep)
        out, table, under = make_on(W, s, f, chips)
        print(s, len(chips), 'chips (on ground),', len(table[0]), '+', len(table[1]), 'colours; ground below:', sorted({W.name(g) for g in under.values()}))
        for j, tab in enumerate(table):
            for k, v in sorted(tab.items(), key=lambda q: sum(q[0])): print('   ', 'object shade'.split()[j], k, '->', tuple(v.tolist()))
        new[s].update(out)
    plain = set()  # (chips noted under g: in a donor sheet's line: COMPOSE (Milestone 209) and PLAIN)
    for s, c, top, under in COMPOSE:
        if only and s not in only: continue
        us, uc = under if isinstance(under, tuple) else (s, under)  # (Milestone 209: the plain ground may be a chip of the map's other sheet)
        y = W.B[W.chip(us, uc)].copy(); t = W.B[W.chip(s, top)]; m = t[..., 3] > 0; y[m] = t[m]; new[s][c] = y; plain.add((s, c))
        print(s, c, ': its', top, 'over', f'{us}:{uc}')
    for s, chips, (ws, wc), (gs, gc) in PLAIN:
        if only and s not in only: continue
        for f, c in enumerate(chips):
            t = W.B[W.chip(s, c)]; y = t.copy(); r, b = t[..., 0].astype(int), t[..., 2].astype(int); wet = (t[..., 3] > 0) & (b - r > 25); dry = (t[..., 3] > 0) & ~wet
            y[wet] = W.B[W.chip(ws, wc + f)][wet]; y[dry] = W.B[W.chip(gs, gc)][dry]; new[s][c] = y; plain.add((s, c))
        print(s, chips, ': the plain water', f'{ws}:{wc}', 'and grass', f'{gs}:{gc}', 'in its own outline')
    own = set()
    for s, f, chips in OWN:
        if only and s not in only: continue
        keep = proven.get(R.sheet(s), {}); T = ct.tiles(f, 16); new[s].update({c: T[c] for c in chips if c not in keep}); own |= {(s, c) for c in chips if c not in keep}
        print(s, len(chips), "chips: i-mode's own tiles")
    write(W, new, own, plain)


if __name__ == '__main__':
    a = sys.argv[1:]
    if len(a) == 1: main(a[0])
    elif len(a) == 3 and a[1] == '--only': main(a[0], set(a[2].split(',')))
    else: sys.exit(__doc__)
