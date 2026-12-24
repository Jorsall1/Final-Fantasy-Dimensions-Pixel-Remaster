#!/usr/bin/env python3
"""Do the map tiles meet their neighbours (PHASE2.md P13, Milestone 134)? Every cell of every map with its layers laid over each other as the game draws them, in every animation
frame, against Android's same cell. A finding belongs to the chip whose pixels are seen; one chip = one finding.

GROUND  A cell that holds plain ground (grass, water, sand ..) beside a plain cell of it: where Android's two pictures are the same there, ours have to be. The difference is
        taken in pieces of 4 x 4 pixels at the same place of the cell (the ground is one drawing at one place in every chip), so the grain does not count and a square round
        a trunk does. Less Android's own difference, and less i-mode's own (the same two tiles of the sheets they were drawn from): a step one of them has is right.
SHAPE   Where the kinds of ground round the cell lie in it: a pixel that is clearly one kind on Android and clearly another here (land / water, grass / sand, floor / void).
        Single pixels and lines of one pixel do not count (the two arts are drawn freely); the pixels that are left are the finding.
SHADE   (Milestone 135, PHASE2.md P13: shading runs on inside one object) a straight line of light / dark on a tile border: across the border of two cells (not both
        plain ground) the mean of the 3 pixel columns on each side (3 rows smoothed) steps by more than STEP and by STEP2 more than the same step 3 pixels inside either
        cell, in one direction, for more than LINE i-mode pixels in a row, where Android's step there is not half as big and the i-mode drawing both chips were drawn from
        (the same sheet's) does not have it either. One finding = the chips on both sides and the direction; chip_shade.txt = the lines that stay.
PICTURE (Milestone 137, PHASE2.md P13: the right picture in every tile) every chip the maps show against Android's same chip, made as small, by outline and by light / dark
        with the colours taken out (picture_scores), the best of the shifts by one i-mode pixel; the chips i-mode's own map pictures prove are right. Over PIC = a finding,
        each in chip_picture.txt with its verdict (first frame only). --pictures lists them worst first. Canary plant: the fern bed's foot shows the bed of flowers.
TWIN    (Milestone 209, PHASE2.md T147: Harmonia's boxed shrub) a whole chip whose sheet holds the same drawing see-through at another number (TWIN_SAME of the
        see-through tile's pixels within 8): where that twin has nothing, the chip shows its own ground; where Android shows the plain ground beside the cell there, ours
        has to be that ground too (mean off over the borders it meets, weighted by how often: over TWIN_OFF = a finding; first frame only). chip_twin.txt = the chips
        over TWIN_OFF that stay, each with its verdict (WALL: no thing on a ground, the twin is a piece of the same wall / edge; IMODE: i-mode's own map picture shows
        it so; INSIDE: the twin's own pixels hold the other ground, no i-mode tile fixes it). Fixes: chip_search/sets.py COMPOSE. Canary box: Harmonia's 15_0:197 as M208 had it; bush (M210, T149): 14:1434's 13_0:197 as M209 had it.

usage (repository's root; ANDROID, MAPS: run_tests.sh's build/test/art):
  chip_meet.py --list ANDROID LIVE MAPS [n]     the findings, worst first
  chip_meet.py --check ANDROID LIVE MAPS [N]    against LIMITS and chip_meet.txt (the shapes that stay, each with its reason); N: only the first N animation frames
  chip_meet.py --twins ANDROID LIVE MAPS       (Milestone 209) the TWIN findings, worst first
  chip_meet.py --canary trunk|notch|shade|plant|bay|box LIVE OUT    OUT = LIVE with one change that --check must find: the ground round 63_1's trunks as Milestone 133 had it (BEFORE);
                                                one shore chip of 3:500's sheet put in another's place (the notch); the white forest's inner crowns as Milestone 134 had them (shade);
                                                (141) the bank's corner 27_0:12 as Milestone 140 had it: muddy water, dark grass (bay); (209) Harmonia's shrub on its grey
                                                square, 15_0:197 as Milestone 208 showed it (box)
  chip_meet.py --shades ANDROID LIVE MAPS      the SHADE findings as chip_shade.txt lines (to look at; a new line is written by hand with its reason)"""
import collections, glob, os, sys
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import chip_table as ct

TXT = os.path.join(ct.ROOT, 'tools/imode_art/chip_meet.txt')
TWINS = os.path.join(ct.ROOT, 'tools/imode_art/chip_twin.txt')
TWIN_SAME, TWIN_OFF, TWIN_PX = .85, 15, 6  # (Milestone 209) how much of the see-through twin the whole chip repeats; how far off its own ground may be; fewest pixels
SHADES = os.path.join(ct.ROOT, 'tools/imode_art/chip_shade.txt')
SAME, EVEN, PIECE = 4, 5, 12  # Android's pixels are the same ground; how even a plain chip is; how many of a piece's 16 pixels have to be ground


def half(t): return t[..., :3].astype(np.float32).reshape(-1, 16, 2, 16, 2, 3).mean((2, 4))


def smooth(x, r):
    """the mean over (2r+1)^2 pixels, the edge repeated"""
    for ax in (1, 2):
        p = [(0, 0)] * x.ndim; p[ax] = (r + 1, r); c = np.cumsum(np.pad(x, p, mode='edge'), ax, dtype=np.float64); n = x.shape[ax]
        x = ((np.take(c, range(2 * r + 1, n + 2 * r + 1), ax) - np.take(c, range(n), ax)) / (2 * r + 1)).astype(np.float32)
    return x


def pieces(d, p, c):
    s = d.shape[0], 4, 4, 4, 4, 3
    return (d * p[..., None]).reshape(s).sum((2, 4)) / np.maximum(c, 1)[..., None]


class World:
    """every different cell of the maps (its chips, lowest first; what a whole chip hides is left out) and which lie beside each other"""

    def __init__(self, android, live, maps, frame=0, split=(), cells=True):
        self.folder = {'a': android, 'b': live}; var = ct.variants() | dict(split); self.maps = {}
        for l in open(maps):
            p = l.split()
            if p[0] == 'map': m = self.maps[int(p[1]), int(p[2])] = int(p[3]), int(p[4]), [var.get((x, int(p[1]), int(p[2])), x) for x in (f'mc{p[5]}_{p[6]}', f'mc{p[7]}_{p[8]}')], []
            elif p[0] == 'L' and p[2] != '-': m[3].append(np.frombuffer(bytes.fromhex(p[2]), '>u2').reshape(m[1], m[0]).astype(int))
        self.single = ct.cells()
        self.sheets = sorted({s for m in self.maps.values() for s in m[2] if 'mc-1' not in s}, key=ct.key); self.ix = {s: i for i, s in enumerate(self.sheets)}
        self.extra = {}  # (a single cell that shows another chip: a number of its own, with its frames)
        for (c, i, x, y, N), (a, b) in (self.single if cells else {}).items():
            s = next(s for s in self.maps[c, i][2] if ct.key(s)[0] == N); self.extra[c, i, x, y, self.chip(s, a)] = len(self.sheets) * 256 + 1 + 3 * len(self.extra), self.chip(s, b)
        n = len(self.sheets) * 256 + 1 + 3 * len(self.extra); self.A = np.zeros((n, 32, 32, 4), np.uint8); self.B = np.zeros((n, 16, 16, 4), np.uint8)
        for s, i in self.ix.items():
            for k, t, st in ('a', self.A, 1), ('b', self.B, 2): x = self.sheet(k, s)[:256]; t[i * 256 + 1:i * 256 + 1 + len(x)] = x[:, ::st, ::st]
        self.turn = np.arange(n); an = ct.animated(); fr = lambda g: an.get((ct.key(self.sheets[(g - 1) // 256])[0], (g - 1) % 256), 1)
        for (*_, a), (g, b) in self.extra.items():
            for j in range(3): self.A[g + j], self.B[g + j] = self.A[a + j % fr(a)], self.B[b + j % fr(b)]
            self.turn[g] = g + frame % 3
        if frame:  # the chip an animated one shows `frame` steps later
            for (b, c), f in an.items():
                for s, i in self.ix.items():
                    if f > 1 and ct.key(s)[0] == b and c + f <= 256: self.turn[i * 256 + 1 + c] = i * 256 + 1 + c + frame % f
        self.lay(); self.C = self.donors(); self.paint()

    def sheet(self, k, s):
        f = next(f for f in (f'{self.folder[k]}/{s}.dat.png', f'{self.folder[k]}/{ct.base(s)}.dat.png', f"{self.folder['a']}/{ct.base(s)}.dat.png") if os.path.exists(f)); return ct.tiles(f, 32)

    def chip(self, s, c): return self.ix[s] * 256 + c + 1

    def name(self, g):
        if g > len(self.sheets) * 256: return 'cell' + next(f'@{c}:{i}@{x},{y}' for (c, i, x, y, _), (e, _) in self.extra.items() if e <= g < e + 3)
        return f'{self.sheets[(g - 1) // 256][2:]}:{(g - 1) % 256}' if g else '-'

    def donors(self):
        """the i-mode tile each chip was drawn from and its sheet: itself where it is i-mode's own (real), nothing (-1) where no i-mode drawing is behind it"""
        out, b = self.B.copy(), {}; n = len(out); self.real = np.zeros(n, bool); self.of = np.full(n, -1); rows = {(s, c): f for s, c, f, _ in ct.rows()}; masks = {}; no = {}
        def mask(f): return masks.setdefault(f, ''.join(open(f).read().split()) if os.path.exists(f) else '0' * 256)
        for s, i in self.ix.items():
            for c in range(256):
                f = rows.get((s, c)) or rows.get((ct.base(s), c)); r = f.startswith('imode_extract') if f and 'redone' not in f and f.startswith('imode_extract') else mask(f'{ct.ROOT}/assets/{f[:-3]}txt' if f else f'{ct.ROOT}/assets/imode_chips/{ct.base(s)}.txt')[c] in '123'
                if r: self.real[i * 256 + 1 + c] = True; self.of[i * 256 + 1 + c] = no.setdefault(ct.base(s), len(no))
        for s, i in self.ix.items():  # (the tile of the same number in one of i-mode's tilesets of the same sheet, whatever the installed sheet's note says)
            N = ct.key(s)[0]; T = [t for f in sorted(glob.glob(f'{ct.ROOT}/assets/imode_extract/tilesets/mobile/*/entry{N:03}_pal*.png')) for t in [ct.tiles(f, 16)] if len(t) == 256]
            for t in T:
                x = self.B[i * 256 + 1:i * 256 + 257]; m = t[..., 3] > 0; same = (m == (x[..., 3] > 0)).all((1, 2)) & ((t[..., :3] == x[..., :3]).all(-1) | ~m).all((1, 2)) & m.any((1, 2))
                for c in np.nonzero(same)[0]: self.real[i * 256 + 1 + c] = True; self.of[i * 256 + 1 + c] = no.setdefault(ct.base(s), len(no))
        for s, (_, src) in ct.redone().items():
            for c, (q, k) in src.items():
                if q not in b: b[q] = self.sheet('b', q)[:, ::2, ::2]
                g = self.chip(s, c) if s in self.ix else 0
                if g and not self.real[g] and b[q][k][..., 3].any(): out[g] = b[q][k]; self.of[g] = no.setdefault(q, len(no))
        # (a recoloured chip without a note: the i-mode tile of the same number that it is in other colours, one colour for one colour)
        key = self.B.astype(np.uint32); key = ((key[..., 0] << 16 | key[..., 1] << 8 | key[..., 2]) + (key[..., 3] > 0) * (1 << 24)).reshape(n, -1); used = {int(v) for v in np.unique(self.U)} - {0}
        for c in range(256):
            g = np.arange(len(self.sheets)) * 256 + 1 + c; new = [x for x in g if x in used and self.of[x] < 0]; y = g[self.real[g]]
            if not new or not len(y): continue
            ids = [np.unique(key[k], return_inverse=True) for k in y]
            for x in new:
                q = np.unique(key[x], return_inverse=True)[1].ravel()
                if q.max() < 3: continue
                for k, (v, i) in zip(y, ids):
                    if len(v) > 3 and len(np.unique(i.ravel() * 256 + q)) == len(v): out[x] = self.B[k]; self.of[x] = self.of[k]; break
        for g, b in self.extra.values(): self.real[g:g + 3], self.of[g:g + 3], out[g:g + 3] = self.real[b], self.of[b], self.B[g:g + 3]
        return out

    def lay(self):
        full = (self.A[..., 3] > 127).all((1, 2)); rows = []; self.at = {}
        for k, (w, h, s, Ls) in self.maps.items():
            n = np.zeros((4, h, w), np.int32); base = np.array([self.ix.get(q, -9999) * 256 for q in s])
            for j, L in enumerate(Ls): g = base[np.clip(L >> 8, 0, 1)] + (L & 255) + 1; n[j] = np.where((L > 0) & (L < 512) & (g > 0), g, 0)
            for (c, i, x, y, a), (g, _) in self.extra.items():
                if (c, i) == k: n[:, y, x][n[:, y, x] == a] = g
            for j in range(3, 0, -1): n[:j][:, full[n[j]]] = 0
            rows.append(n.reshape(4, -1).T)
        self.U, inv = np.unique(np.concatenate(rows), axis=0, return_inverse=True); inv = inv.ravel(); self.n = np.bincount(inv, minlength=len(self.U)); i = 0; self.P = collections.Counter()
        for k, (w, h, *_) in self.maps.items():
            g = self.at[k] = inv[i:i + h * w].reshape(h, w); i += h * w
            for x, y in (g[:, :-1], g[:, 1:]), (g[:-1], g[1:]):
                for q, c in zip(*(z.tolist() for z in np.unique(x.astype(np.int64) * len(self.U) + y, return_counts=True))): self.P[divmod(q, len(self.U))] += c

    def paint(self):
        N = len(self.U); a = np.zeros((N, 32, 32, 3), np.uint8); self.b, self.c, self.own, ad = (np.zeros(s, t) for s, t in (((N, 16, 16, 3), np.float32), ((N, 16, 16, 3), np.float32), ((N, 16, 16), np.int32), ((N, 32, 32), bool)))
        for j in range(4):
            u = self.U[:, j]; g = self.turn[u]; t = self.A[g]; m = t[..., 3] > 127; a[m] = t[m][:, :3]; ad |= m
            for T, o in (self.B, self.b), (self.C, self.c): t = T[g]; m = t[..., 3] > 0; o[m] = t[m][:, :3]; self.own[m] = np.broadcast_to(u[:, None, None], m.shape)[m]
        self.a = half(a); self.drawn = ad.all((1, 2)); even = (self.a @ np.array([.3, .59, .11], np.float32)).reshape(-1, 4, 4, 4, 4).mean((2, 4)).std((1, 2))
        self.plain = {u for u in np.nonzero(((self.U > 0).sum(1) == 1) & (even < EVEN) & self.drawn & (self.own > 0).all((1, 2)) & (self.n >= 8))[0].tolist() if self.P[u, u]}
        self.near = collections.defaultdict(collections.Counter)  # cell -> the plain cells beside it
        for (u, v), n in self.P.items():
            if u != v and v in self.plain: self.near[u][v] += n
            if u != v and u in self.plain: self.near[v][u] += n

    def where(self, u):
        for k, g in self.at.items():
            y, x = np.nonzero(g == u)
            if len(x): return f'{k[0]}:{k[1]} @{x[len(x) // 2]},{y[len(x) // 2]}'

    def same(self, x, y):
        """where Android's cells x hold the ground of the plain cells y, and that difference"""
        d = self.a[x] - self.a[y]; e = np.abs(d).mean(-1)
        return ((e < SAME) | (np.abs(smooth(d, 2)).mean(-1) < 3) & (e < 4 * SAME)) & (self.own[x] > 0), d


def ground(W):
    """cell -> [(plain cell beside it, how often, piece by piece: is it this ground, how far ours is off)]; a piece belongs to the ground Android shows there: the plain cell nearest to it"""
    K = [(u, v, n) for u, l in W.near.items() for v, n in l.most_common(8)] + [(u, u, W.P[u, u]) for u in W.plain]; X, Y = (np.array([k[i] for k in K]) for i in (0, 1)); by = collections.defaultdict(list)
    size = lambda v: np.abs(v).mean(-1)
    for i in range(0, len(K), 8000):
        x, y = X[i:i + 8000], Y[i:i + 8000]; p, da = W.same(x, y); c = p.reshape(-1, 4, 4, 4, 4).sum((2, 4)); ok = c >= PIECE
        o, a, m = (pieces(d, p, c) for d in (W.b[x] - W.b[y], da, W.c[x] - W.c[y]))
        g, h = W.own[x], W.own[y]; known = (W.real[g] & W.real[h] | (W.of[g] == W.of[h]) & (W.of[g] >= 0)) | ~p; known = known.reshape(-1, 4, 4, 4, 4).all((2, 4))  # (i-mode's own step)
        e = np.minimum(size(o), size(o - a)); e = np.where(known, np.minimum(e, np.minimum(size(o - m), size(o) - size(m))), e); e = np.maximum(0, np.minimum(e, size(o) - size(a))) * ok
        for j in range(len(x)): by[K[i + j][0]].append((K[i + j][1], K[i + j][2], ok[j], e[j], np.where(ok[j], size(a[j]), 99)))
    out = {}
    for u, l in by.items():
        if not any(q[2].any() for q in l): continue
        a = np.stack([q[4] for q in l]); mine = (a <= a.min(0) + .4) & (a < 99); w = mine * np.array([q[1] for q in l])[:, None, None]
        out[u] = (w * np.stack([q[3] for q in l])).sum(0) / np.maximum(w.sum(0), 1), mine.any(0), [(q[0], q[1], k) for q, k in zip(l, mine) if k.any()]
    return out


def grounds(W, res):
    """chip -> (cells, how far off: the mean over its cells of the mean over their ground, an example)"""
    out = {}
    for u, (e, ok, _) in res.items():
        own = W.own[u].reshape(4, 4, 4, 4).transpose(0, 2, 1, 3).reshape(4, 4, 16)[..., 5]; n = int(W.n[u])
        for g in set(own[ok].tolist()) - {0}:
            k = ok & (own == g)
            if k.sum() < 2: continue
            v = float(e[k].mean()); z = out.setdefault(g, [0, 0, -1, 0]); z[0] += n; z[1] += n * v
            if n * v > z[2]: z[2], z[3] = n * v, u
    return {g: (n, s / n, u) for g, (n, s, _, u) in out.items()}


def opened(m):
    """what is left of a mask without its single pixels and thin lines (3 x 3, the cell's edge counts as going on)"""
    q = np.pad(m, ((0, 0), (1, 1), (1, 1)), mode='edge'); e = np.ones_like(m)
    for i in range(3):
        for j in range(3): e &= q[:, i:i + 16, j:j + 16]
    q = np.pad(e, ((0, 0), (1, 1), (1, 1))); o = np.zeros_like(m)
    for i in range(3):
        for j in range(3): o |= q[:, i:i + 16, j:j + 16]
    return o & m


def around(W, cap=12):
    """cell -> the plain cells within two cells of it, and how often (the first places of it on the maps)"""
    out = collections.defaultdict(collections.Counter); seen = collections.Counter(); pl = np.zeros(len(W.U), bool); pl[list(W.plain)] = True
    for g in W.at.values():
        u, first = np.unique(g, return_index=True)
        for q, f in zip(u.tolist(), first.tolist()):
            if seen[q] >= cap: continue
            seen[q] += 1
            for y, x in np.argwhere(g == q)[:: max(1, int((g == q).sum()) // 4)][:4]: z = g[max(0, y - 2):y + 3, max(0, x - 2):x + 3]; out[q].update(z[pl[z]].tolist())
    return out


def kinds(W, near):
    """the different grounds round a cell: plain cells whose colours are far enough apart in both arts"""
    out = []
    for v, n in near.most_common(12):
        if all(np.abs(W.a[v].mean((0, 1)) - W.a[w].mean((0, 1))).mean() > 18 and np.abs(W.b[v].mean((0, 1)) - W.b[w].mean((0, 1))).mean() > 12 for w in out): out.append(v)
    return out


def lies(k, a, b, A, B):
    """pixels of cell b (its art's grounds B) that are clearly another kind than in Android's cell a (A): a 16 x 16 mask"""
    lab = []
    for t, v in (a, A), (b, B):
        d = np.abs(smooth(t[None], 1)[0][:, :, None] - v).mean(-1); i = d.argmin(-1); s = np.sort(d, -1); lab.append(np.where((s[..., 0] < 20) & (s[..., 0] < .4 * s[..., 1]), i, -1))
    return opened(((lab[0] != lab[1]) & (lab[0] >= 0) & (lab[1] >= 0))[None])[0]


def shape(W):
    """cell -> (pixels of another kind of ground than on Android, the picture of them, the kinds)"""
    out, near = {}, around(W)
    for u in range(len(W.U)):
        k = kinds(W, near[u]) if W.drawn[u] else ()
        if len(k) < 2: continue
        m = lies(k, W.a[u], W.b[u], *(np.stack([t[v].mean((0, 1)) for v in k]) for t in (W.a, W.b)))
        if m.any(): out[u] = int(m.sum()), m, k
    return out


ROUGH = 16  # pixels: i-mode's own tiles that its map pictures prove are up to this far from Android's outline all the time


def shapes(W, res):
    """chip -> (cells, pixels, example): of the shapes over ROUGH those i-mode does not have: a chip none of its map pictures shows like that, and a place where its picture has another tile that fits better"""
    import chip_proof as cp
    res = {u: r for u, r in res.items() if r[0] >= ROUGH}; proven, wrong, pics = set(), collections.defaultdict(list), cp.pictures()
    for name, k, dx, dy, n, e in cp.read()[2]:
        P = cp.picture(pics[name]); g = W.at[k]
        for y, x in np.argwhere(np.isin(g, list(res))):
            Y, X, u = y - dy, x - dx, int(g[y, x])
            if not (0 <= Y < P.shape[0] and 0 <= X < P.shape[1]): continue
            if np.array_equal(P[Y, X], W.b[u].astype(np.uint8)): proven.add(u); continue
            v = res[u][2]; m = lies(v, W.a[u], P[Y, X].astype(np.float32), *(np.stack([t[q].mean((0, 1)) for q in v]) for t in (W.a, W.b)))
            if e > .6 * n and m.sum() * 3 < res[u][0]: wrong[u].append((k, int(x), int(y)))
    out = {}
    for u, (n, m, _) in res.items():
        if u in proven and not wrong[u]: continue
        g = int(np.bincount(W.own[u][m]).argmax()); z = out.setdefault(g, [0, 0, None]); z[0] += len(wrong[u]) or int(W.n[u]); at = f'{wrong[u][0][0][0]}:{wrong[u][0][0][1]} @{wrong[u][0][1]},{wrong[u][0][2]} (i-mode has another tile)' if wrong[u] else W.where(u)
        if n > z[1]: z[1:] = n, at
    return {g: tuple(z) for g, z in out.items() if g}


STEP, STEP2, LINE = 20, 10, 6  # (SHADE) how big a step across a border is, how much bigger than the one inside, how long a line has to be (i-mode pixels)


def shade(W):
    """(chip, chip, H | V) -> [places, the longest line, an example cell]: straight lines of light / dark on tile borders that neither Android nor i-mode's drawing has"""
    Y = np.array([.3, .59, .11], np.float32); L = [t @ Y for t in (W.a, W.b, W.c)]; plain = np.zeros(len(W.U), bool); plain[list(W.plain)] = True; out = {}
    def band(x, i):
        q = np.pad(x[:, :, i:i + 3].mean(-1), ((0, 0), (1, 1)), mode='edge'); return (q[:, :-2] + q[:, 1:-1] + q[:, 2:]) / 3
    for d, cut in ('H', lambda g: (g[:, :-1], g[:, 1:])), ('V', lambda g: (g[:-1], g[1:])):
        n = collections.Counter()
        for g in W.at.values():
            x, y = cut(g); q, c = np.unique(x.astype(np.int64) * len(W.U) + y, return_counts=True)
            for k, m in zip(q.tolist(), c.tolist()): n[divmod(k, len(W.U))] += m
        P = np.array([k for k in n if k[0] != k[1]], np.int64).reshape(-1, 2); u, v = P[:, 0], P[:, 1]
        ok = W.drawn[u] & W.drawn[v] & (W.own[u] > 0).all((1, 2)) & (W.own[v] > 0).all((1, 2)) & ~(plain[u] & plain[v]); P, u, v = P[ok], u[ok], v[ok]
        f = (lambda t: t.transpose(0, 2, 1)) if d == 'V' else (lambda t: t)
        side = lambda a, j: np.array([np.bincount(r).argmax() for r in (f(W.own[a])[:, :, j])])
        gu, gv = side(u, 15), side(v, 0); same = (W.of[gu] == W.of[gv]) & (W.of[gu] >= 0)
        D, inner = [], None
        for k, t in enumerate(L):
            a, b = f(t[u]), f(t[v]); D.append(band(b, 0) - band(a, 13))
            if k == 1: inner = np.maximum(np.abs(band(a, 13) - band(a, 10)), np.abs(band(b, 3) - band(b, 0)))
        for sg in (1, -1):
            m = (sg * D[1] > STEP) & (sg * D[1] > inner + STEP2) & ~(sg * D[0] > .5 * sg * D[1]) & ~(same[:, None] & (sg * D[2] > .5 * sg * D[1]))
            run = np.zeros(len(m), int); best = np.zeros(len(m), int)
            for i in range(16): run = np.where(m[:, i], run + 1, 0); best = np.maximum(best, run)
            for i in np.nonzero(best > LINE)[0].tolist():
                z = out.setdefault((W.name(int(gu[i])), W.name(int(gv[i])), d), [0, 0, None]); z[0] += n[tuple(P[i])]
                if best[i] > z[1] or z[2] is None: z[1], z[2] = int(best[i]), int(u[i])
    return {k: (z[0], z[1], W.where(z[2])) for k, z in out.items()}


def shade_key(k): return f'{k[0]}|{k[1]}|{k[2]}'


PICTURES = os.path.join(ct.ROOT, 'tools/imode_art/chip_picture.txt')
PIC, PIC_USE = .8, 24  # (PICTURE) how far a chip's drawing may be from Android's; how many of a cell's pixels a chip has to show to count as used there


def picture_scores(A, B):
    """how far each i-mode chip B (16 x 16) is from Android's A (32 x 32) in outline and light / dark with the colours taken out: Android's made as small, each picture's
    light as (light - its mean) / its spread (at least 12), both smoothed over 3 x 3 pixels; the mean difference where both are drawn plus a quarter of the outline's (see-through
    or not, smoothed, per 16 pixels); the best of the nine shifts by up to one i-mode pixel (i-mode's coarser drawing)"""
    Y = np.array([.3, .59, .11], np.float32); A, B = A.astype(np.float32), B.astype(np.float32)
    aa = (A[..., 3].reshape(-1, 16, 2, 16, 2).mean((2, 4)) > 127).astype(np.float32); ba = (B[..., 3] > 0).astype(np.float32)
    al = (A[..., :3] @ Y).reshape(-1, 16, 2, 16, 2).mean((2, 4)); bl = B[..., :3] @ Y
    def norm(l, m):
        n = np.maximum(m.sum((1, 2), keepdims=True), 1); mu = (l * m).sum((1, 2), keepdims=True) / n; sd = np.sqrt((((l - mu) * m) ** 2).sum((1, 2), keepdims=True) / n)
        return (l - mu) / np.maximum(sd, 12) * m
    na, nb = norm(al, aa), norm(bl, ba); best = np.full(len(A), 1e9, np.float32)
    for dx in (-1, 0, 1):
        for dy in (-1, 0, 1):
            sh = lambda x: np.pad(x, ((0, 0), (1, 1), (1, 1)), mode='edge')[:, 1 + dy:17 + dy, 1 + dx:17 + dx]
            b_a, b_l = sh(ba), sh(nb); m = (aa > 0) & (b_a > 0); out = np.abs(smooth(aa - b_a, 1)).sum((1, 2)) / 16
            d = np.abs(smooth(np.where(m, na, 0), 1) - smooth(np.where(m, b_l, 0), 1)); best = np.minimum(best, (d * m).sum((1, 2)) / np.maximum(m.sum((1, 2)), 1) + out / 4)
    return best


def pictures(W):
    """(PICTURE, Milestone 137, PHASE2.md P13: the right picture in every tile) chip -> (score, cells): every chip the maps show (at least PIC_USE of a cell's pixels)
    against Android's same chip; i-mode's own map pictures prove some (chip_proof.txt): those are right whatever their score"""
    import chip_proof as cp
    use, at = collections.Counter(), {}
    for u in range(len(W.U)):
        g, c = np.unique(W.own[u], return_counts=True)
        for x in g[(c >= PIC_USE) & (g > 0)].tolist(): use[x] += int(W.n[u]); at.setdefault(x, u)
    g = np.array(sorted(use)); sc = np.concatenate([picture_scores(W.A[g[i:i + 4000]], W.B[g[i:i + 4000]]) for i in range(0, len(g), 4000)])
    proven = {(p[0], int(c.split('=')[0])) for p in (l.split() for l in open(cp.TXT)) if p and p[0] == 'sheet' for c in p[3:]}
    out = {}
    for x, v in zip(g.tolist(), sc.tolist()):
        n = W.name(x)
        if n.startswith('cell') or ('mc' + n.split(':')[0].split('@')[0], int(n.split(':')[1])) in proven: continue
        out[n] = (v, use[x], at[x])
    return out


def android_empty(W, k):
    """Android has nothing in the chip `k` ("24_0:53"); a sheet no map here uses is no evidence against it"""
    a, c = k.split(':'); g = [i * 256 + 1 + int(c) for s, i in W.ix.items() if W.name(i * 256 + 1 + int(c)) == k]
    return not any((W.A[x][..., 3] > 0).any() for x in g)


def picture_check(W):
    """every chip over PIC is in chip_picture.txt with its verdict; every line there is still over PIC"""
    known = {l.split()[0]: l.split()[1] for l in open(PICTURES) if l.strip() and l[0] != '#'}; P = pictures(W); over = {k: z for k, z in P.items() if z[0] > PIC}
    bad = [f'the picture of {k} is not Android\'s thing: {z[0]:.2f} on {z[1]} cells at {W.where(z[2])}' for k, z in sorted(over.items(), key=lambda q: -q[1][0]) if k not in known]
    bad += [f'chip_picture.txt: {k} is no finding any more: take it out' for k in known if k not in over and not (known[k] in ('OPEN', 'LEFT') and k in P) and known[k] != 'FILLED']  # (OPEN / LEFT: also under PIC)
    bad += [f'chip_picture.txt: {k} is FILLED, but Android has a picture there' for k in known if known[k] == 'FILLED' and not android_empty(W, k)]
    print(f'pictures: {len(P)} chips shown and not proven, {len(over)} more than {PIC} from Android, {len(known)} listed ({collections.Counter(known.values())})')
    return bad



# How many chips are more than 2 / 6 / 20 off their ground, i-mode's own and ours, in animation frames 0 / 1 / 2 (Milestone 134; they only go down)
LIMITS = {2: (272, 333, 252), 6: (51, 95, 49), 20: (11, 11, 11)}  # (T182: the sun's tiles, down; Milestone 213, T151 the user's request: 248 animated chips' odd frames fixed = one still drawing in every frame; a still shore beside a water whose frames move is off the water in frames 1 / 2: 257 / 314 -> 273 / 334, 82 -> 95; down: 13 -> 11, 258 -> 253. Milestone 135: 261 / 317 / 261 -> 260 / 316 / 260; 141: frame 0's 260 -> 259, 27_0:12 PLAIN; 209: T147's COMPOSE, each -2)


def twins(W):
    """(TWIN, Milestone 209) chip -> (how far its own ground is off the plain ground beside it, the twin, borders, an example place)"""
    twin = {}
    for i, s in enumerate(W.sheets):
        B = W.B[i * 256 + 1:i * 256 + 257]; op = B[..., 3] > 0; k = op.sum((1, 2)); cand = np.nonzero((k >= 40) & (k <= 240))[0]
        for c in np.nonzero(op.all((1, 2)))[0].tolist():
            f = ((np.abs(B[cand, ..., :3].astype(int) - B[c, ..., :3].astype(int)).max(-1) <= 8) & op[cand]).sum((1, 2)) / k[cand]
            if len(f) and f.max() >= TWIN_SAME: twin[i * 256 + 1 + c] = i * 256 + 1 + int(cand[f.argmax()])
    res = collections.defaultdict(list)
    for u, l in W.near.items():
        if u in W.plain: continue
        for v, n in l.items():
            p = W.same(np.array([u]), np.array([v]))[0][0]
            for g in set(W.own[u][p].tolist()) & set(twin):
                q = p & (W.own[u] == g) & (W.B[twin[g]][..., 3] == 0)
                if q.sum() >= TWIN_PX: res[g].append((float(np.abs(W.b[u] - W.b[v]).mean(-1)[q].mean()), n, u))
    return {g: (sum(e * n for e, n, _ in l) / sum(n for _, n, _ in l), twin[g], sum(n for _, n, _ in l), max(l)[2]) for g, l in res.items()}


def twin_check(W):
    """every TWIN finding over TWIN_OFF is in chip_twin.txt with its verdict; every line there is still one"""
    known = {l.split()[0]: l.split()[1] for l in open(TWINS) if l.strip() and l[0] != '#'}; T = twins(W); over = {W.name(g): z for g, z in T.items() if z[0] > TWIN_OFF}
    print(f'twins: {len(T)} whole chips with a see-through twin beside plain ground, {len(over)} more than {TWIN_OFF} off, {len(known)} listed ({collections.Counter(known.values())})')
    return [f'the ground of {k} is not the ground beside it (its see-through twin {W.name(z[1])}): {z[0]:.0f} off on {z[2]} borders at {W.where(z[3])}' for k, z in sorted(over.items(), key=lambda q: -q[1][0]) if k not in known] + \
        [f'chip_twin.txt: {k} is no finding any more: take it out' for k in known if k not in over]


def check(a, frames=3):
    bad, seen, known = [], set(), {l.split()[0]: ' '.join(l.split()[1:]) for l in open(TXT) if l.strip() and l[0] != '#'}
    lines, met = {l.split()[0]: l for l in open(SHADES) if l.strip() and l[0] != '#'}, set()
    for frame in range(frames):
        W = World(*a, frame=frame); G = grounds(W, ground(W))
        for t, ns in LIMITS.items():
            n = ns[frame]
            q = sorted((g for g in G if G[g][1] > t), key=lambda g: -G[g][1]); print(f'frame {frame}: {len(q)} of {len(G)} chips are more than {t} off the ground beside them (limit {n})')
            if len(q) > n: bad.append(f'frame {frame}: {len(q)} chips more than {t} off (limit {n}); the worst: ' + ' '.join(f'{W.name(g)}={G[g][1]:.0f}' for g in q[:6]))
        S = shapes(W, shape(W)); left = {W.name(g): z for g, z in S.items()}
        bad += [f'frame {frame}: the outline in {k} is not where Android has it: {z[1]} pixels at {z[2]}' for k, z in left.items() if k not in known]
        seen |= set(left)
        print(f'frame {frame}: {len(left)} outlines differ, {len(known)} listed')
        H = {shade_key(k): z for k, z in shade(W).items()}; met |= set(H)
        bad += [f'frame {frame}: a line of light / dark on the border {k}: {z[0]} places, {z[1]} pixels long, at {z[2]}' for k, z in sorted(H.items(), key=lambda q: -q[1][0]) if k not in lines]
        print(f'frame {frame}: {len(H)} shading lines on tile borders, {len(lines)} listed')
        if frame == 0: bad += picture_check(W) + twin_check(W)
    if frames == 3: bad += [f'chip_meet.txt: {k} is no finding in any frame any more: take it out' for k in known if k not in seen]
    if frames == 3: bad += [f'chip_shade.txt: {k} is no finding in any frame any more: take it out' for k in lines if k not in met]
    for b in bad[:12]: print('FAIL', b)
    print(f'chip meet: {len(bad)} wrong'); return 1 if bad else 0


BEFORE = os.path.join(ct.ROOT, 'build/scratch/ch2/round7/redone_m133')  # (the sheets as Milestone 133 had them: chip_search/meet.py's input)
BEFORE135 = os.path.join(ct.ROOT, 'build/scratch/ch2/round7/redone_m134')  # (as Milestone 134 had them: chip_search/sets.py's input)
BEFORE141 = os.path.join(ct.ROOT, 'build/scratch/ch2/round7/redone_m140')  # (Milestone 141: 27_0 as Milestone 140 had it, before sets.py PLAIN)
BEFORE209 = os.path.join(ct.ROOT, 'build/scratch/ch2/round7/atlas_m208')
BEFORE210 = os.path.join(ct.ROOT, 'build/scratch/ch2/round7/atlas_m209')  # (Milestone 210: 13_0's live atlas as Milestone 209 showed it, before T149's COMPOSE)  # (Milestone 209: 15_0's live atlas as Milestone 208 showed it, before sets.py COMPOSE)


def canary(kind, live, out):
    from PIL import Image
    os.makedirs(out, exist_ok=True)
    for f in glob.glob(os.path.join(live, '*')):
        t = os.path.join(out, os.path.basename(f)); os.path.lexists(t) or os.symlink(os.path.abspath(f), t)
    if kind == 'trunk':
        s, old = 'mc63_1.dat.png', np.array(Image.open(os.path.join(BEFORE, 'mc63_1.png')).convert('RGBA')).repeat(2, 0).repeat(2, 1)
        im = np.array(Image.open(os.path.join(live, s)).convert('RGBA')); k = old[..., 3] > 127; im[k] = old[k]
    elif kind == 'shade':  # (the white forest's inner crowns 157 / 158 as Milestone 134 had them: a flat pattern with cracks among round crowns)
        s, old = 'mc75_2.dat.png', np.array(Image.open(os.path.join(BEFORE135, 'mc75_2.png')).convert('RGBA')).repeat(2, 0).repeat(2, 1)
        im = np.array(Image.open(os.path.join(live, s)).convert('RGBA')); im[288:320, 416:480] = old[288:320, 416:480]
    elif kind == 'bay':  # (Milestone 141: the bank's corner 27_0:12 with its muddy water and dark grass again, the squares of 9:404)
        s, old = 'mc27_0.dat.png', np.array(Image.open(os.path.join(BEFORE141, 'mc27_0.png')).convert('RGBA')).repeat(2, 0).repeat(2, 1)
        im = np.array(Image.open(os.path.join(live, s)).convert('RGBA')); im[0:32, 384:416] = old[0:32, 384:416]
    elif kind == 'box':  # (Milestone 209, T147: Harmonia's shrub 15_0:197 on its grey square again)
        s, old = 'mc15_0.dat.png', np.array(Image.open(os.path.join(BEFORE209, 'mc15_0.dat.png')).convert('RGBA'))
        im = np.array(Image.open(os.path.join(live, s)).convert('RGBA')); im[384:416, 160:192] = old[384:416, 160:192]
    elif kind == 'bush':  # (Milestone 210, T149: 14:1434's bush 13_0:197 on its square of another grass again)
        s, old = 'mc13_0.dat.png', np.array(Image.open(os.path.join(BEFORE210, 'mc13_0.dat.png')).convert('RGBA'))
        im = np.array(Image.open(os.path.join(live, s)).convert('RGBA')); im[384:416, 160:192] = old[384:416, 160:192]
    elif kind == 'plant':  # (Milestone 137: the fern bed's foot 13_2:66 shows the sheet's bed of flowers, 198)
        s = 'mc13_2.dat.png'; im = np.array(Image.open(os.path.join(live, s)).convert('RGBA')); im[128:160, 64:96] = im[384:416, 192:224].copy()
    else:
        s = 'mc27_0@3_500+3_505.dat.png'; im = np.array(Image.open(os.path.join(live, s)).convert('RGBA'))
        im[96:128, 0:32] = im[0:32, 0:32].copy()  # (chip 48, the shore's foot, shows chip 0, its head)
    os.remove(os.path.join(out, s)); Image.fromarray(im).save(os.path.join(out, s))


if __name__ == '__main__':
    a = sys.argv[1:]
    if a[:1] == ['--list']:
        W = World(*a[1:4]); n = int(a[4]) if len(a) > 4 else 60; G = grounds(W, ground(W)); print(len(W.U), 'cells,', len(W.plain), 'plain;', [(t, sum(z[1] > t for z in G.values()), sum(z[0] for z in G.values() if z[1] > t)) for t in (1, 2, 3, 4, 6, 10, 20)])
        R = ground(W)
        for g, (c, v, u) in sorted(G.items(), key=lambda z: -z[1][1] * z[1][0] ** .5)[:n]: print(f"ground {W.name(g)}{'' if W.real[g] else '*'} {c} cells, {v:.1f} off {' '.join(W.name(W.U[q[0]].max()) + ('' if W.real[W.U[q[0]].max()] else '*') for q in R[u][2][:3])} at {W.where(u)}")
        S = shapes(W, shape(W)); print(len(S), 'shapes,', sum(z[0] for z in S.values()), 'cells')
        for g, (c, v, at) in sorted(S.items(), key=lambda z: -z[1][1])[:n]: print(f"shape {W.name(g)}{'' if W.real[g] else '*'} {c} cells, {v} pixels at {at}")
    elif a[:1] == ['--check'] and len(a) in (4, 5): sys.exit(check(a[1:4], int(a[4]) if len(a) > 4 else 3))
    elif a[:1] == ['--canary'] and len(a) == 4 and a[1] in ('trunk', 'notch', 'shade', 'plant', 'bay', 'box', 'bush'): canary(*a[1:])
    elif a[:1] == ['--twins'] and len(a) == 4:
        W = World(*a[1:4])
        for g, (e, t, n, u) in sorted(twins(W).items(), key=lambda q: -q[1][0]): print(f'{W.name(g)} {e:.1f} off, twin {W.name(t)}, {n} borders, at {W.where(u)}')
    elif a[:1] == ['--pictures'] and len(a) in (4, 5):
        W = World(*a[1:4]); P = pictures(W)
        for k, (v, n, u) in sorted(P.items(), key=lambda q: -q[1][0])[:int(a[4]) if len(a) > 4 else 60]: print(f"{k} {v:.4f} {n} cells{'' if W.real[W.chip('mc' + k.split(':')[0], int(k.split(':')[1]))] else ' *'} at {W.where(u)}")
    elif a[:1] == ['--shades'] and len(a) == 4:
        for k, z in sorted(shade(World(*a[1:4])).items(), key=lambda q: -q[1][0]): print(f'{shade_key(k)} OPEN {z[0]} places, {z[1]} pixels, at {z[2]}')
    else: sys.exit(__doc__)
