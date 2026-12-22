#!/usr/bin/env python3
"""The map sheets in colours only Android has (PHASE2.md P7, step 2; Milestone 128): i-mode's own drawing in Android's colours, one colour table per sheet.

For a sheet mcN_P that no i-mode picture proves, the sister palette mcN_Q whose tiles i-mode's own maps prove (chip_proof.txt) gives the drawing. For every colour of
a tile the place's change of colours from Android's mcN_Q to Android's mcN_P gives an answer; answers that lie together are one colour for every tile of the sheet
(so ground and paths run on), moved until the mean colour of the tiles is Android's; the grain of plain ground gets Android's contrast. Per sheet the settings that
leave the fewest flagged colour steps (chip_table.py's measure); a sheet goes in only where that is better than before.

No installed picture is changed: the results are pictures of their own, assets/imode_chips/redone/mcN_P.png (label "ffd-recreation") with a .txt beside them
(one character per chip: 5 recoloured, 1 the sister's tile as it is, 0 none), shown through a line `mcN_P * <file>` of chip_table.txt. chip_redone.txt notes for
each sheet its sha1 and which sister palette each chip was drawn from.

usage (from the repository's root):
  recolour.py --make LIVE       LIVE = ffd --dump-chip-atlases of the game before, chip_table.txt the one before (git); needs block art's build/test/art. Writes build/scratch/ch2/round7/redone,
                                chip_redone.txt, and the lines of chip_table.txt
  recolour.py --more LIVE       (Milestone 131) the sheets without such a sister, from the proven sheets whose Android pictures are the same (Twins); adds them to the ones there.
                                LIVE = the atlases of the game as it is
  ground.py (Milestone 133) draws the ground in these and other chips to match on top of --more; then --install.
  recolour.py --install [DIR]   copies them into assets/ (DIR/assets) and notes them in RECREATIONS.txt; the folder before is kept in build/scratch/ch2/backup_round7
  recolour.py --undo            takes them out again (chip_table.txt and chip_redone.txt: git)
  recolour.py --check [DIR]     the installed files are the noted ones"""
import collections, hashlib, itertools, os, shutil, sys
os.environ.setdefault("OPENBLAS_NUM_THREADS", "1")  # (--more runs one process per core)
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import numpy as np, chip_table as ct, chip_proof as cp
from PIL import Image, PngImagePlugin
AND, MAPS, OUT, BACK = 'build/test/art', 'build/test/art/maps.txt', 'build/scratch/ch2/round7/redone', 'build/scratch/ch2/backup_round7'
REL, LABEL = 'imode_chips/redone/', "ffd-recreation: i-mode's drawing of mc%d_%s in the colours of Android's mc%d_%d (tools/imode_art/chip_search/recolour.py)"
LUM = np.array([.3, .59, .11])
LEARN = 24  # how near (mean of the three channels) two colours of Android's are the same one to an i-mode colour that stands for it
name = lambda s: 'mc%d_%s' % s  # (s[1] is text for a sheet with rows of its own on some maps)
sheet = lambda t: tuple(map(int, t[2:].split('_')))
# Turned down by eye, though the measure is better (what was seen: FUNCTION_MAP "Milestone 128")
# Milestone 131: 42_0 shows its own i-mode tileset (the new shadows are flat); 50_1 / 50_2: a few chips at the tent only, no better
NOT = {(42, 0), (50, 1), (50, 2)}
# Taken by eye although one chip goes over a limit: 51_2 (the yellow squares at the balustrades are gone; a chip of 4 cells comes to 21)
YES = {(51, 2)}
# Chips that stay as they were, by eye: 78_1's bench is whole only in one drawing
KEEP = {(78, 1): {6, 63, 79, 228, 229, 243, 244, 245}}
# Chips that take the new tile, by eye: 74_0's crate had an olive lid from another palette
TAKE = {(74, 0): {194}}


class Data:
    def __init__(self, live):
        self.folder, self.a, self.l = live, {}, {}
        self.sheets, self.left, _ = cp.read(); self.maps = cp.load_maps(MAPS)
        self.rows = {(sheet(s), c): (f, t) for s, c, f, t in ct.rows() if '@' not in s}; self.use = collections.Counter()
        for m in self.maps.values():
            for L in m['L']:
                for q, n in zip(*(x.tolist() for x in np.unique(L[(L > 0) & (L < 512)], return_counts=True))): self.use[m['s'][q >> 8], q & 255] += n

    def android(self, s):
        if s not in self.a: self.a[s] = ct.tiles(f'{AND}/{ct.base(name(s))}.dat.png', 32)
        return self.a[s]

    def live(self, s):
        if s not in self.l:
            f = f'{self.folder}/{name(s)}.dat.png'; self.l[s] = cp.solid((ct.tiles(f, 32) if os.path.exists(f) else self.android(s))[:, ::2, ::2])
        return self.l[s]

    def genuine(self, s, c):
        """the chip of a proven sheet is a tile of i-mode's own"""
        if (s, c) in self.rows: return self.rows[s, c][0].startswith('imode_extract')
        t = f'assets/imode_chips/{name(s)}.txt'
        return c in self.sheets[s][1] and (s, c) not in self.left or os.path.exists(t) and ''.join(open(t).read().split())[c] in '12'

    def source(self, n, p):
        """chip -> (the proven sister palette whose Android chip is the same picture, how far its colours are); the nearest one"""
        out, A1 = {}, self.android((n, p))
        for s in self.sheets:
            if s[0] != n: continue
            A0 = self.android(s)
            for c in range(min(len(A0), len(A1), 256)):
                a, b = A0[c, ..., 3] > 127, A1[c, ..., 3] > 127
                if not b.any() or (a == b).mean() < .97 or not (a & b).any() or not self.genuine(s, c): continue
                x, y = (q[c][a & b][:, :3].astype(float) for q in (A0, A1)); d = np.abs(x - y).mean(); lx, ly = x @ LUM, y @ LUM
                if lx.std() > 2 and ly.std() > 2 and np.corrcoef(lx, ly)[0, 1] < .75: continue
                if c not in out or d < out[c][2]: out[c] = s, c, d
        return out


def half(t): return np.concatenate([t[..., :3].astype(np.float32).reshape(-1, 16, 2, 16, 2, 3).mean((2, 4)), t[:, ::2, ::2, 3:].astype(np.float32)], -1)


def feature(t):
    """16 px tiles -> their brightness without its mean (length 1), the outline, the contrast"""
    a = (t[..., 3] > 127).astype(np.float32); n = np.maximum(a.sum((1, 2)), 1); l = t[..., :3].astype(np.float32) @ LUM.astype(np.float32)
    l = (l - (l * a).sum((1, 2))[:, None, None] / n[:, None, None]) * a; s = np.sqrt((l * l).sum((1, 2)))
    return (l / np.maximum(s, 1e-3)[:, None, None]).reshape(len(t), -1), a.reshape(len(t), -1), s / np.sqrt(n)


class Twins:
    """Milestone 131: sheets without a proven sister palette. Android drew most of them as another sheet in other colours (74_0 = 24_1, 70_0 = 13_1, 58_0 = 24_1 ..): the
    donor of a chip is the chip of any proven sheet whose Android picture is the same one (outline, brightness r > ALIKE). As few donor sheets as possible, so that one
    ground comes from one drawing; the first is the main one"""
    ALIKE = .93

    def __init__(self, D):
        self.D, self.K, X = D, [], []
        for s in sorted(D.sheets):
            A = half(D.android(s))
            for c in range(min(256, len(A))):
                if (A[c][..., 3] > 127).any() and D.genuine(s, c): self.K.append((s, c)); X.append(A[c])
        self.F, self.O, self.S = feature(np.stack(X))

    def source(self, s, own=True):
        """chip -> (donor sheet, its chip, how far), the main donor; own: the donor's tile stays as it is where Android's two pictures have the same colours"""
        D, A = self.D, self.D.android(s); H = half(A); f, o, sd = feature(H); r = f @ self.F.T; r[(o @ self.O.T + (1 - o) @ (1 - self.O).T) / 256 < .97] = -1
        r[:, self.S < 1] = -1; r[sd < 1] = -1; best = r.max(1); cand = {}
        for c in range(min(256, len(A))):
            if not o[c].any() or best[c] < self.ALIKE: continue
            for j in np.nonzero(r[c] > max(self.ALIKE, best[c] - .02))[0]:
                q, k = self.K[j]; v = r[c, j] + .02 * (k == c)
                if v > cand.setdefault(q, {}).get(c, (0, 0))[0]: cand[q][c] = v, k

        def dist(c, q, k):  # how far Android's two pictures are from each other; under 1.5: the same colours (dark ones have to be nearer)
            a, b = A[c], D.android(q)[k]; m = (a[..., 3] > 127) & (b[..., 3] > 127); a, b = a[m][:, :3].astype(float), b[m][:, :3]; d = np.abs(a - b).mean()
            return d if own and d < min(1.5, .4 + .03 * a.mean()) else max(d, 1.5)
        cand = {q: {c: (k, dist(c, q, k)) for c, (_, k) in l.items()} for q, l in cand.items()}; out, main, cells = {}, None, collections.Counter()
        for exact in (True, False):  # first the chips Android did not recolour at all: i-mode's own tile as it is
            ok = {q: {c for c, (_, d) in l.items() if not exact or d < 1.5} for q, l in cand.items()}; todo = set().union(*ok.values()) - set(out) if ok else set()
            while todo:
                q = max(sorted(ok), key=lambda q: (sum((D.use[s, c] + .01) ** .5 for c in ok[q] & todo) * (1.2 if q in cells else 1)) if ok[q] & todo else -1)
                for c in ok[q] & todo: out[c] = q, *cand[q][c]; cells[q] += (D.use[s, c] + .01) ** .5
                todo -= ok[q]
        main = cells.most_common(1)[0][0] if cells else None
        return out, main


def grow(m):
    q = np.pad(m, 1); return q[1:-1, 1:-1] | q[:-2, 1:-1] | q[2:, 1:-1] | q[1:-1, :-2] | q[1:-1, 2:]


def answers(D, n, p, src, same=0):
    """(donor sheet, colour) -> [(chip, weight, the colour Android's change of palette gives it there, whether it is i-mode's own)];
    same: where Android's two pictures differ by less, i-mode's own colour stays (Milestone 131: it lies beside i-mode's own tiles)"""
    A1, est = D.android((n, p)), collections.defaultdict(list)
    used = lambda l: sum((D.use[(n, p), c] + 1) ** .5 for c in l); real = {}; learn = same and used([c for c, z in src.items() if z[2] < 1.5]) > .1 * used(src)
    for c, (p0, c0, d) in sorted(src.items(), key=lambda z: z[1][2] >= 1.5):  # (i-mode's own tiles first: what they teach)
        if d < 1.5 and not same: continue
        x = D.live(p0)[c0]; op = x[..., 3] > 0; a0, a1 = D.android(p0)[c0].astype(float), A1[c].astype(float); m = (a0[..., 3] > 127) & (a1[..., 3] > 127)
        sl, tl = a0[m][:, :3] @ LUM, a1[m][:, :3] @ LUM; g = np.clip(((sl - sl.mean()) * (tl - tl.mean())).sum() / max(((sl - sl.mean()) ** 2).sum(), 1), .3, 1.3)
        for q, k in zip(*np.unique(x[op][:, :3], axis=0, return_counts=True)):
            w = grow((x[..., :3] == q).all(-1) & op).repeat(2, 0).repeat(2, 1) & m  # (the place of the colour and a pixel around it)
            if w.sum() < 24: w = m
            S, T = a0[w][:, :3], a1[w][:, :3]; i = np.argsort(((S - q) ** 2).sum(1) + 3 * ((S - q) @ LUM) ** 2)[:max(12, len(S) // 10)]
            t = T[i].mean(0); v = t * max(.4, min(1.8, 1 + (q @ LUM - S[i].mean(0) @ LUM) * g / max(t @ LUM, 12)))
            own = d < 1.5 or np.abs(t - S[i].mean(0)).mean() < min(same, .5 + .04 * t.mean())
            if learn and d < 1.5: z = real.setdefault(tuple(q.tolist()), [0, 0]); f = k * (D.use[(n, p), c] + 1) ** .5; z[0] = z[0] + f * t; z[1] += f
            elif learn:  # i-mode's own colour where its tiles of this sheet have this colour of Android's
                z = min(((np.abs(a / f - t).mean(), e) for e, (a, f) in real.items()), key=lambda z: z[0] + .5 * abs(np.array(z[1]) @ LUM - v @ LUM))
                if z[0] < LEARN: q0, q, own = q, np.array(z[1]), True; est[p0, tuple(q0.tolist())].append((c, k * (D.use[(n, p), c] + 1) ** .5, q.astype(float), False)); continue
            est[p0, tuple(q.tolist())].append((c, k * (D.use[(n, p), c] + 1) ** .5, q.astype(float) if own else v, own))
    return est


def redo(D, n, p, src, est, near, contrast, far, plain=5):
    """chip -> its new tile. near: how far apart two answers are one colour; contrast: of plain ground, times Android's; far: how far a colour may move for the means"""
    A1, of = D.android((n, p)), {}; new = {c: D.live(p0)[c0].copy() for c, (p0, c0, _) in src.items()}; todo = [c for c, (_, _, d) in src.items() if d >= 1.5]
    for q, l in est.items():
        cl = []
        fix = sum(w for _, w, _, own in l if own)
        if fix: cl.append([np.array(q[1], float), fix, [c for c, _, _, own in l if own], True])
        for c, w, v, own in sorted(l, key=lambda z: -z[1]):
            if own: continue
            r = min(cl, key=lambda r: np.abs(r[0] - v).sum(), default=None)
            if r is None or np.abs(r[0] - v).sum() > near: cl.append([v.copy(), w, [c], False])
            elif r[3]: r[2].append(c)
            else: r[0] = (r[0] * r[1] + v * w) / (r[1] + w); r[1] += w; r[2].append(c)
        for r in cl:
            for c in r[2]: of[c, q[1]] = r
    want, info = collections.defaultdict(list), []
    for c in todo:
        x, op = new[c], new[c][..., 3] > 0; qs, k = np.unique(x[op][:, :3], axis=0, return_counts=True); k = k / k.sum(); rs = [of[c, tuple(q)] for q in qs.tolist()]
        big = op.repeat(2, 0).repeat(2, 1) & (A1[c][..., 3] > 127); u = D.use[(n, p), c]
        if big.any(): info.append((rs, k, A1[c][big][:, :3].astype(float).mean(0), (u + 1) ** .5))
        al = A1[c][..., :3].astype(float) @ LUM
        if u and op.all() and al.reshape(4, 8, 4, 8).mean((1, 3)).std() <= plain:  # plain ground (plain: how even Android's picture is)
            V = np.array([r[0] for r in rs]); mean = (V * k[:, None]).sum(0); r_ = min(1, contrast * al.std() / max((((V - mean) @ LUM) ** 2 * k).sum() ** .5, .1))
            for r, v in zip(rs, V):
                if not r[3]: want[id(r)].append((u, A1[c][..., :3].reshape(-1, 3).mean(0) + (v - mean) * r_, r))
    for l in want.values(): l[0][2][0] = sum(w * v for w, v, _ in l) / sum(w for w, _, _ in l)
    at = {id(r): r[0].copy() for rs, *_ in info for r in rs}
    for _ in range(25):
        add = {}
        for rs, k, m, w in info:
            e = m - sum(r[0] * f for r, f in zip(rs, k))
            for r, f in zip(rs, k): z = add.setdefault(id(r), [0, 0, r]); z[0] = z[0] + e * w * f; z[1] += w * f
        for i, (e, w, r) in add.items():
            if not r[3]: r[0] = np.clip(at[i] + np.clip((r[0] + .5 * e / w - at[i]) * .88, -far, far), 0, 255)
    for c in todo:
        x = new[c]; y = x.copy()
        for q in np.unique(x[x[..., 3] > 0][:, :3], axis=0): y[(x[..., :3] == q).all(-1) & (x[..., 3] > 0), :3] = np.clip(np.round(of[c, tuple(q.tolist())][0]), 0, 255)
        new[c] = y
    return new


def whole(D, s, new):
    """animated chips change with all their frames, and no more than Android's; else they stay as they were"""
    A, t = D.android(s), D.live(s).copy()
    for c, x in new.items(): t[c] = x
    for (b, c), n in ct.animated().items():
        fr = range(c, c + n)
        if b == s[0] and n > 1 and c + n <= len(A) and (A[fr][..., 3] > 0).any() and (any(x not in new for x in fr) or ct.flicker(t[fr]) > ct.flicker(A[fr]) + ct.FLICKER):
            for x in fr: new.pop(x, None)
    return new


def fit(D, E, s, src, same=0, plain=5):
    """the settings that leave the fewest flagged steps, and whether that is better than the chips there are: (score before, best, better)"""
    est = answers(D, *s, src, same); k = name(s)
    def score(new):
        a = D.live(s).copy()
        for c, x in new.items(): a[c] = x
        v = E.sheet(k, a.repeat(2, 1).repeat(2, 2)); w = [D.use[s, c] ** .5 for c in v]
        return (sum(x > 20 for x in v.values()), sum(x > 12 for x in v.values()), sum(x * y for x, y in zip(v.values(), w)) / max(sum(w), 1)) if v else (0, 0, 0.)
    old, best, good = score({}), None, False
    for grid in (itertools.product((30, 45, 70), (1.1,) if same else (1.1, 1.5), (12, 30)), itertools.product((20, 30, 45, 70, 100), (.8, 1.1, 1.4) if same else (.8, 1.1, 1.5, 2), (0, 6, 20))):  # (the finer one only where the first does not help)
        if good: break
        best = min([b for b in (best,) if b] + [(*score(t), o, t) for o in grid for t in [whole(D, s, redo(D, *s, src, est, *o, plain))]], key=lambda z: z[:4])
        good = bool(best[4]) and best[0] <= old[0] and best[:2] <= old[:2] and best[:3] < old
    return old, best, good


def refine(D, E, s, src, best):
    """Milestone 131: a chip stays as it was where that fits its neighbours better (animated ones with all their frames; i-mode's own tiles leave only for a step above 20)"""
    k, new, atlas = name(s), dict(best[4]), D.live(s).copy(); was = D.live(s)
    for c, x in new.items(): atlas[c] = x
    cost = lambda v: sum(x * D.use[s, c] ** .5 + 40 * (x > 20) + 80 * (x > 30) + 10 * (x > 12) for c, x in v.items())
    look = lambda: E.sheet(k, atlas.repeat(2, 1).repeat(2, 2)); v = look(); now = cost(v); group = {x: [y for y in range(c, c + n)] for (b, c), n in ct.animated().items() if b == s[0] for x in range(c, c + n)}
    for _ in range(3):
        n = 0
        for c in sorted(v, key=lambda c: -v[c]):
            if c not in new or c in TAKE.get(s, ()) or src[c][2] < 1.5 and v[c] <= 20: continue
            g = [x for x in group.get(c, [c]) if x in new]; keep = atlas[g].copy(); atlas[g] = was[g]; w = look(); z = cost(w)
            if z < now - 2: now, v = z, w; n += 1; [new.pop(x) for x in g]
            else: atlas[g] = keep
        if not n: break
    w = [D.use[s, c] ** .5 for c in v]
    return (sum(x > 20 for x in v.values()), sum(x > 12 for x in v.values()), sum(x * y for x, y in zip(v.values(), w)) / max(sum(w), 1), best[3], whole(D, s, new)), now


def tell(D, s, old, best, good, more=''):
    print(f'{name(s):7} {sum(D.use[s, c] for c in best[4]):6} of {sum(D.use[s, c] for c in range(256)):6} cells, {len(best[4]):3} chips, settings {best[3]}: above 20 / 12 / mean {old[0]} {old[1]} {old[2]:.1f} -> {best[0]} {best[1]} {best[2]:.1f}', more, '' if good else 'STAYS AS IT IS', flush=True)


def picture(s, new, src):
    """writes the sheet's picture, its .txt and label; its sha1"""
    k = name(s); a = np.zeros((256, 256, 4), np.uint8); mask = ['0'] * 256
    for c, x in new.items(): y, x_ = divmod(c, 16); a[y * 16:y * 16 + 16, x_ * 16:x_ * 16 + 16] = x; mask[c] = '1' if src[c][2] < 1.5 else '5'
    info = PngImagePlugin.PngInfo(); who = sorted({src[c][0] for c in new})
    text = LABEL % (s[0], '/'.join(str(q[1]) for q in who), *s) if {q[0] for q in who} == {s[0]} else LABEL.replace('mc%d_%s', '%s', 1) % (' / '.join(map(name, who)), *s)
    info.add_text('ffd-recreation', text[16:]); Image.fromarray(a).save(f'{OUT}/{k}.png', pnginfo=info); open(f'{OUT}/{k}.txt', 'w').write(''.join(mask))
    return sha(f'{OUT}/{k}.png')


def finish(D, note, took, whole_lines):
    open(ct.REDONE, 'w').write('# The sheets redone in Android\'s colours (tools/imode_art/chip_search/recolour.py): sheet, sha1 of the picture, the sister palette each chip was drawn from (s: its own tile);\n'
                               '# or @ donor sheet:its chips (chip=donor\'s chip where the number is another), the main donor first (Milestone 131).\n' + ''.join(v for _, v in sorted(note.items())))
    rows = {r: v for r, v in D.rows.items() if r[1] not in took.get(r[0], ())}
    ct.save({(name(s), c): v for (s, c), v in rows.items()}, [f'{name(s)} * {REL}{name(s)}.png\n' for s in sorted(whole_lines)])
    print(len(took), 'sheets,', sum(D.use[s, c] for s in took for c in took[s]), 'cells; chip_table.txt', len(D.rows), '->', len(rows), 'rows and', len(whole_lines), 'sheet lines')


def make(live):
    D = Data(live); E = ct.Steps(AND, live, MAPS); E.owns.clear(); shutil.rmtree(OUT, ignore_errors=True); os.makedirs(OUT); note, took = {}, {}
    seen = {s for m in D.maps.values() for s in m['s'] if s[0] >= 0}
    for s in sorted(seen - set(D.sheets)):
        if not any(q[0] == s[0] for q in D.sheets) or not os.path.exists(f'{live}/{name(s)}.dat.png') or s in NOT: continue
        src = D.source(*s); k = name(s)
        if not src: continue
        E.own(k, {c: D.live(p0)[c0] for c, (p0, c0, _) in src.items()}); old, best, good = fit(D, E, s, src); tell(D, s, old, best, good)
        if not good: continue
        note[s] = f'{k} {picture(s, best[4], src)} ' + ''.join(str(src[c][0][1]) if c in best[4] else '.' for c in range(256)) + '\n'; took[s] = best[4]
        E.keep(k, best[4])
    finish(D, note, took, took)


# Chips of a redone sheet whose own i-mode tile is the right drawing in another palette (63_1's blue squares in the dark rock), and a chip that shows its
# neighbour's tile (63_1:35, a white one with a cross: the plain ground)
RANK, SAME = {(63, 1): (145, 149, 160, 162, 163)}, {(63, 1): {35: 139}}


def ranked(D, s, chips):
    """the chips' own tiles, one colour table for all of them: the shades matched by rank of brightness with Android's pixels, cut to Android's outline"""
    X, H = D.live(s)[list(chips)].copy(), half(D.android(s)[list(chips)]); X[H[..., 3] < 128] = 0; op = X[..., 3] > 0
    H = half(D.android(s)[list(chips)])[op][:, :3]; H = H[np.argsort(H @ LUM, kind='stable')]; q, n = np.unique(X[op][:, :3], axis=0, return_counts=True); at = 0
    Y = X.copy()
    for i in np.argsort(q @ LUM, kind='stable'): Y[(X[..., :3] == q[i]).all(-1) & op, :3] = np.round(H[at:at + n[i]].mean(0)); at += n[i]
    return dict(zip(chips, Y))


def patch(D, s, line):
    """adds RANK's and SAME's chips to a redone sheet's picture; its line of chip_redone.txt (s: drawn from its own tile)"""
    k, new = name(s), ranked(D, s, RANK[s]); a = np.array(Image.open(f'{OUT}/{k}.png').convert('RGBA')); mask = list(open(f'{OUT}/{k}.txt').read()); src = list(line.split()[2]); info = PngImagePlugin.PngInfo()
    for c, g in SAME.get(s, {}).items(): new[c] = D.live(s)[g]
    for c, x in new.items(): y, x_ = divmod(c, 16); a[y * 16:y * 16 + 16, x_ * 16:x_ * 16 + 16] = x; mask[c] = '5'; src[c] = 's'
    info.add_text('ffd-recreation', Image.open(f'{OUT}/{k}.png').info['ffd-recreation']); Image.fromarray(a).save(f'{OUT}/{k}.png', pnginfo=info); open(f'{OUT}/{k}.txt', 'w').write(''.join(mask))
    return new, f'{k} {sha(f"{OUT}/{k}.png")} {"".join(src)}\n'


def shown(D):
    """sheet -> {chip: cells}: chips of the other sheets that i-mode's own map pictures show exactly as the game does now: they stay"""
    out = collections.defaultdict(collections.Counter); pics = cp.pictures()
    for f, k, dx, dy, *_ in cp.read()[2]:
        m = D.maps[k]
        if all(s in D.sheets for s in m['s'] if s[0] >= 0): continue
        for (j, c), n in cp.equal(m, cp.picture(pics[f]), dx, dy, [D.live(s) if s[0] >= 0 else None for s in m['s']])[2].items():
            if m['s'][j] not in D.sheets: out[m['s'][j]][c] += n
    return {s: {c: n for c, n in v.items() if n > 1} for s, v in out.items()}


def one(s):
    """both ways: i-mode's own tiles where Android has the donor's colours, the rest fitted to them; or the whole sheet recoloured. The one with the lower cost"""
    D, E, T, S = G; out = []; fixed = S.get(s, ())
    for own in (False,) if fixed else (True, False):  # (chips i-mode's own pictures show are fixed, and the others learn their colours)
        src, main = T.source(s, own)
        if not src: return s, None
        src = {c: v for c, v in src.items() if c not in KEEP.get(s, ()) and c not in fixed}; E.own(name(s), {c: D.live(p0)[c0] for c, (p0, c0, _) in src.items() if p0 == main}); src.update({c: (s, c, 0) for c in fixed})
        old, best, _ = fit(D, E, s, src, 4 if own or fixed else 0, 8); best, cost = refine(D, E, s, src, best); [best[4].pop(c, None) for c in fixed]
        # no more steps above 20; and no more above 12 either, or the tiles clearly nearer on the whole
        good = bool(best[4]) and best[0] <= old[0] and (best[:2] <= old[:2] and best[:3] < old or best[2] < .9 * old[2])
        good |= s in YES; out.append((not good, cost, (old, best, good, src, main)))
        if all(d >= 1.5 for c, (*_, d) in src.items() if c not in fixed): break
    return s, min(out, key=lambda r: r[:2])[2]


def more(live):
    """Milestone 131: the sheets without a proven sister, from their twins (Twins). Two rounds: sheets lie beside each other on the maps"""
    import multiprocessing
    global G
    D = Data(live); E = ct.Steps(AND, live, MAPS); T = Twins(D); G = D, E, T, shown(D); have = {sheet(k) for k in ct.redone()}; res = {}
    seen = {s for m in D.maps.values() for s in m['s'] if s[0] >= 0}; todo = sorted(s for s in seen - set(D.sheets) - have - NOT if os.path.exists(f'{live}/{name(s)}.dat.png'))
    for n in (1, 2):
        if n == 2:
            for s, r in res.items():
                if r and r[2]: E.own(name(s), {c: D.live(p)[k] for c, (p, k, _) in r[3].items() if p == r[4]}); E.keep(name(s), r[1][4])
        with multiprocessing.get_context('fork').Pool(24) as pool: res = dict(pool.imap_unordered(one, todo, 1))
    if os.environ.get('FFD_REDO_KEEP'): import pickle; pickle.dump(res, open(os.environ['FFD_REDO_KEEP'], 'wb'))  # (every result, the ones that stay out too: to look at them)
    note = {sheet(l.split()[0]): l for l in open(ct.REDONE) if l[0] != '#'}; took = {}; os.makedirs(OUT, exist_ok=True)
    for s, r in sorted(res.items()):
        if not r: print(f'{name(s):7} {sum(D.use[s, c] for c in range(256)):6} cells: no twin'); continue
        old, best, good, src, main = r; who = collections.Counter(); [who.update({src[c][0]: D.use[s, c]}) for c in best[4]]; tell(D, s, old, best, good, '| ' + ' '.join(f'{name(q)[2:]}:{n}' for q, n in who.most_common(5)))
        if not good: continue
        took[s] = best[4]; h = picture(s, best[4], src)
        note[s] = f'{name(s)} {h} @ ' + ' '.join(f'{name(q)[2:]}:' + ','.join(f'{c}' if c == src[c][1] else f'{c}={src[c][1]}' for c in sorted(best[4]) if src[c][0] == q) for q in sorted(who, key=lambda q: (q != main, q))) + '\n'
    for s in RANK: took[s], note[s] = patch(D, s, note[s])
    finish(D, note, took, set(took) | have)


sha = lambda f: hashlib.sha1(open(f, 'rb').read()).hexdigest()


def check(root='.'):
    bad = []
    for k, (h, _) in ct.redone().items():
        for e in ('png', 'txt'):
            f, g = f'{root}/assets/{REL}{k}.{e}', f'{OUT}/{k}.{e}'
            if not os.path.exists(f): bad.append(f + ' is missing (recolour.py --install)')
            elif e == 'png' and sha(f) != h or os.path.exists(g) and sha(f) != sha(g): bad.append(f + ' is another file')
    extra = set(os.listdir(f'{root}/assets/{REL}')) - {f'{k}.{e}' for k in ct.redone() for e in ('png', 'txt')} if os.path.isdir(f'{root}/assets/{REL}') else ()
    bad += [f'{x}: nobody asked for it' for x in extra]
    print('\n'.join(bad) or f'{len(ct.redone())} redone sheets in place'); return 1 if bad else 0


def install(root='.'):
    d = f'{root}/assets/{REL}'; lab = f'{root}/assets/imode_chips/RECREATIONS.txt'
    if root == '.' and not os.path.exists(BACK): shutil.copytree('assets/imode_chips', BACK)
    shutil.rmtree(d, ignore_errors=True); os.makedirs(d)
    for k in ct.redone():
        for e in ('png', 'txt'): shutil.copyfile(f'{OUT}/{k}.{e}', f'{d}{k}.{e}')
    keep = [l for l in open(lab) if not l.startswith('redone/')] if os.path.exists(lab) else ['RECREATIONS: made from real i-mode drawings. Not original i-mode sheets.\n', '\n']
    open(lab, 'w').write(''.join(keep) + ''.join(f"redone/{k}.png: {next(v for x, v in Image.open(f'{d}{k}.png').info.items() if x[:4] == 'ffd-')}\n" for k in ct.redone()))
    return check(root)


def undo():
    if not os.path.exists(BACK): sys.exit('not installed (no backup)')
    shutil.rmtree('assets/' + REL, ignore_errors=True); f = 'RECREATIONS.txt'
    if os.path.exists(f'{BACK}/{f}'): shutil.copyfile(f'{BACK}/{f}', f'assets/imode_chips/{f}')
    elif os.path.exists(f'assets/imode_chips/{f}'): os.remove(f'assets/imode_chips/{f}')
    shutil.rmtree(BACK); print('taken out; chip_table.txt, chip_redone.txt and src/game/imode_chip_table.inc: git checkout')


if __name__ == '__main__':
    a = sys.argv[1:]
    if a[:1] == ['--make'] and len(a) == 2: make(a[1])
    elif a[:1] == ['--more'] and len(a) == 2: more(a[1])
    elif a[:1] == ['--install']: sys.exit(install(*a[1:]))
    elif a == ['--undo']: undo()
    elif a[:1] == ['--check']: sys.exit(check(*a[1:]))
    else: sys.exit(__doc__)
