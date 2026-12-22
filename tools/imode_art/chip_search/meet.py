#!/usr/bin/env python3
"""The last tiles that did not meet their neighbours (Milestone 134, PHASE2.md P13), on top of ground.py's sheets: what chip_meet.py finds.

PLAIN    A recoloured plain ground (or a stand-in) takes the colours i-mode's own tiles beside it show for the same drawing: one colour for one colour (75_0's and 63_1's grass: 63_0's).
DRAWN    A chip that does not fit and is no i-mode drawing although i-mode has the very thing (63_1's white desert: noise instead of 63_0's ground): i-mode's tile in the colours the
         sheet's other chips have for it.
MIXED    The ground in a recoloured chip with something on it: each colour becomes the one the plain chip beside it has at the same place, in the ground and the pixels that touch it. Where the
         drawing is another one, the plain chip's own pixels go in where Android shows plain ground.
Every animation frame gets its own. i-mode's own tiles, and chips i-mode's map pictures show as they are, never change; a chip stays as it was where the measure does not get better.

usage (repository's root): meet.py LIVE      LIVE = ffd --dump-chip-atlases of the game of Milestone 133 (its tables and pictures: round7/redone_m133). Writes round7/redone, chip_redone.txt,
                                             chip_table.txt and the .inc; then recolour.py --install"""
import collections, os, shutil, sys
sys.path[:0] = [os.path.dirname(os.path.abspath(__file__))]
import recolour as R, numpy as np, chip_table as ct, chip_meet as M
from PIL import Image, PngImagePlugin
BEFORE = 'build/scratch/ch2/round7/redone_m133'
ALSO = {'63_1:119'}              # takes i-mode's grass from another map's sheet: its own i-mode chips (63_1:94, 95) have it
SHADES = {'63_1:119', '75_0:36'}  # grass whose tufts, path edges and shadows are in the sheet's other chips
FAR = 120     # (sum of the three channels) farther than this a colour is not the ground in another shade
TAKE = {('mc63_1', c) for c in (18, 19, 22, 57, 107)} | {('mc64_0', 203), ('mc64_0', 244)}  # (by eye: (sheet, chip) that go in although the steps grow)
STAY = set()   # (by eye: (sheet, chip) that looked better before)


# The dark inside a gate (one colour) is the one i-mode's arch above it has: plain chip -> the arch
GATE = {f'{s}:43': 27 for s in ('5_0', '5_1', '5_2', '68_0')}
# A sheet on two families of maps whose grounds differ: its own rows on the maps it shares with the other sheet (38_1's lake: 24_0's dark grass at 7:500 .., the garden's at 7:200)
SPLIT = {'mc38_1': 'mc24_0'}


def split():
    out = {}
    for s, p in SPLIT.items():
        k = [(int(q[1]), int(q[2])) for q in (l.split() for l in open(R.MAPS)) if q[0] == 'map' and {f'mc{q[5]}_{q[6]}', f'mc{q[7]}_{q[8]}'} == {s, p}]
        for c, i in k: out[s, c, i] = s + '@' + '+'.join(f'{a}_{b}' for a, b in sorted(k))
    return out


off = lambda a, b: sum(abs(x - y) for x, y in zip(a, b))


def touching(m, n):
    for _ in range(n): m = R.grow(m)
    return m


class Work:
    def __init__(self, live):
        self.W = W = M.World(R.AND, live, R.MAPS, split=split()); self.D = R.Data(live); self.new = {}; self.frames = {}; self.source = {}
        for (b, c), f in ct.animated().items(): self.frames[b, c] = f
        self.fix = W.real.copy(); self.fix[len(W.sheets) * 256 + 1:] = True
        for s, l in R.shown(self.D).items():
            for c in l:
                if R.name(s) in W.ix: self.fix[W.chip(R.name(s), c)] = True
        for s, c in STAY: self.fix[W.chip(s, c)] = True
        self.sure = self.fix.copy()  # chips whose colours others follow

    def length(self, g): return 1 if g > len(self.W.sheets) * 256 else self.frames.get((ct.key(self.W.sheets[(g - 1) // 256])[0], (g - 1) % 256), 1)

    def put(self, g, t):
        if not np.array_equal(self.W.B[g], t): self.W.B[g] = t; self.new[g] = t

    def plain(self):
        """plain grounds of ours whose Android picture is the one of a plain ground of i-mode's own on the same map, in the same drawing: its colours"""
        W, top = self.W, {u: int(self.W.U[u].max()) for u in self.W.plain}; one = {}; changed = {}
        for q, c in GATE.items():
            h = W.chip('mc' + q.split(':')[0], int(q.split(':')[1])); g = h - h % 256 + (c + 1) % 256; a, b = (M.half(W.A[i:i + 1])[0] for i in (h, g)); m = np.abs(a - b).mean(-1) < M.SAME; v, n = np.unique(W.B[g][m][:, :3], axis=0, return_counts=True)
            t = W.B[h].copy(); t[..., :3] = v[n.argmax()]; self.sure[h] = True; print('gate', q, W.B[h][0, 0, :3], '->', v[n.argmax()], 'of', int(m.sum())); self.put(h, t)
        for u, g in top.items(): one.setdefault(g, u)
        on = collections.defaultdict(set)
        for k, at in W.at.items():
            for u in np.unique(at).tolist():
                if u in top: on[top[u]].add(k)
        true = [g for g in one if W.real[g]]; A = np.stack([W.a[one[g]] for g in true])
        for h, u in sorted(one.items()):
            if self.fix[h]: continue
            d = np.abs(A - W.a[u]).mean(-1); cand = [i for i in np.nonzero(((d < M.SAME).mean((1, 2)) >= .95) & (np.abs((A - W.a[u]).mean((1, 2))).mean(-1) < 1))[0]]
            got = []
            for i in cand:
                g = true[i]; n = collections.defaultdict(collections.Counter)
                for a, b in zip(W.B[h][..., :3].reshape(-1, 3).tolist(), W.B[g][..., :3].reshape(-1, 3).tolist()): n[tuple(a)][tuple(b)] += 1
                hit = sum(c.most_common(1)[0][1] for c in n.values()) / 256
                if hit >= .95 and len(n) >= 3 and (on[h] & on[g] or W.name(h) in ALSO): got.append((len(on[h] & on[g]) > 0, len(on[g]), g, {a: c.most_common(1)[0][0] for a, c in n.items()}))
            if not got: continue
            _, _, g, t = max(got, key=lambda q: q[:3]); self.sure[h] = True; off = np.mean([np.abs(np.array(a) - b).mean() for a, b in t.items()])
            if off < .5: continue
            print('plain', W.name(h), f'{off:.1f} off, now as {W.name(g)}')
            if W.name(h) in SHADES: changed[h] = t
            for k in range(self.length(h)): self.put(h + k, recolour(W.B[h + k], t, np.ones((16, 16), bool)))
        for h, t in changed.items():  # the ground's shades in the other chips of its maps' sheets (tufts, edges of paths, shadows)
            keys = np.array(list(t), float); to = np.array(list(t.values()), float); way = lambda q: q / np.maximum(np.linalg.norm(q, axis=-1, keepdims=True), 1); n = 0
            for s in sorted({s for k in on[h] for s in W.maps[k][2] if s in W.ix}):
                for c in range(256):
                    g = W.chip(s, c); x = W.B[g]; op = x[..., 3] > 0
                    if self.fix[g] or g == h or not op.any() or g in changed or W.real[g]: continue
                    q = np.unique(x[op][:, :3], axis=0).astype(float); d = np.abs(q[:, None] - keys).sum(-1); j = d.argmin(1); y = x.copy()
                    if not any((x[op][:, :3] == q[i]).all(-1).sum() >= 1 and d[i].min() <= 12 for i in range(len(q))): continue
                    for i in range(len(q)):
                        if np.abs(way(q[i]) - way(keys[j[i]])).sum() < .25 and q[i].max() - q[i].min() > .5 * q[i].max(): y[(x[..., :3] == q[i]).all(-1) & op, :3] = np.clip(np.round(q[i] * (to[j[i]] + 1) / (keys[j[i]] + 1)), 0, 255)
                    if not np.array_equal(x, y): self.put(g, y); n += 1
            print('  its shades in', n, 'chips of', sorted({s for k in on[h] for s in W.maps[k][2] if s in W.ix}))

    def drawn(self, G):
        """i-mode's own drawing for the chips that do not fit (G) and have another one; the colours from the sheet's chips that show that donor sheet's drawing already"""
        W, T, n = self.W, R.Twins(self.D), 0; out = {}
        for s in W.sheets:
            if '@' in s: continue
            q = R.sheet(s); bad = [g for g in range(W.chip(s, 0), W.chip(s, 256)) if G.get(g, (0, 0))[1] > 1.5 and not self.fix[g]]
            if not bad: continue
            src, tabs = T.source(q, False)[0], {}; H = R.half(self.D.android(q)); f, o, _ = R.feature(H)
            for c in range(min(256, len(H))):  # (a sister palette's chip of the same number before any other sheet's)
                for p in self.D.sheets:
                    if p[0] == q[0] and p != q and R.name(p) in W.ix and c < len(self.D.android(p)) and W.real[W.chip(R.name(p), c)] and o[c].any():
                        f1, o1, _ = R.feature(R.half(self.D.android(p)[c:c + 1]))
                        if (o[c] == o1[0]).mean() > .9 and f[c] @ f1[0] > .8: src[c] = p, c, 2; break
            for c, (p, k, _) in src.items():
                x, y = W.B[W.chip(s, c)], self.D.live(p)[k]; m = (x[..., 3] > 0) & (y[..., 3] > 0)
                if not m.any() or ((x[..., 3] > 0) == (y[..., 3] > 0)).mean() < .95: continue
                t = collections.defaultdict(collections.Counter)
                for a, b in zip(y[m][:, :3].tolist(), x[m][:, :3].tolist()): t[tuple(a)][tuple(b)] += 1
                if sum(v.most_common(1)[0][1] for v in t.values()) < .95 * m.sum() or len(t) < 3: continue
                for a, v in t.items(): tabs.setdefault(p, collections.defaultdict(collections.Counter))[a][v.most_common(1)[0][0]] += sum(v.values()) * (self.D.use[q, c] + 1) ** .5
            for g in bad:
                c = (g - 1) % 256
                if c not in src or src[c][0] not in tabs: continue
                p, k, _ = src[c]; f_ = self.length(g); t = {a: v.most_common(1)[0][0] for a, v in tabs[p].items()}; keys = np.array(list(t)); l = []
                for j in range(f_):
                    x = self.D.live(p)[k + j] if k + j < len(self.D.live(p)) else None
                    if x is None or ((x[..., 3] > 0) == (W.B[g + j][..., 3] > 0)).mean() < .85: break
                    op = x[..., 3] > 0; far = sum(int((x[op][:, :3] == a).all(-1).sum()) for a in np.unique(x[op][:, :3], axis=0) if np.abs(keys - a).sum(1).min() > 45)
                    if far > .06 * op.sum(): break
                    y = x.copy()
                    for a in np.unique(x[op][:, :3], axis=0).tolist():
                        b = min(keys.tolist(), key=lambda z: off(z, a)); y[(x[..., :3] == a).all(-1) & op, :3] = np.clip(np.array(t[tuple(b)]) + a - np.array(b), 0, 255)
                    l.append(y)
                if len(l) == f_ > 1 and ct.flicker(np.stack(l)) > ct.flicker(np.stack([W.A[g + j] for j in range(f_)])) + ct.FLICKER: continue
                if len(l) == f_ and not np.array_equal(l[0], W.B[g]): out[g] = l; self.source[g] = p, k
        return out

    def gate(self, old, B, new):
        """takes back what makes the mean step to all the neighbours grow (chip_table.py's measure; old: the atlases before): a redrawn shore without its shadow"""
        W, S = self.W, ct.Steps(R.AND, old.live, R.MAPS); s_ = lambda g: (W.sheets[(g - 1) // 256] if W.sheets[(g - 1) // 256] in old.by else ct.base(W.sheets[(g - 1) // 256]), (g - 1) % 256)
        keys = {k for g in self.new for s, c in [s_(g)] for k in old.by[s] if (s, c) in (k[:2], k[2:4])}; v0 = old.measure(keys)
        for r in range(6):
            S.E.clear()
            for s in {W.sheets[(g - 1) // 256] for g in self.new}:
                if s not in old.by: continue
                e = S.get(s); i = W.chip(s, 0); S.E[s] = e[0], ct.edges(W.B[i:i + len(e[0])].repeat(2, 1).repeat(2, 2)), e[2]
            v = S.measure(keys); bad = [g for g in self.new for k in [s_(g)] if not np.array_equal(W.B[g], B[g]) and k not in TAKE and v.get(k, 0) > max(v0.get(k, 0), 10) + 3]
            if not bad: break
            for g in {g + k for g in bad for k in range(self.length(g))}:
                if g in self.new: W.B[g] = B[g]; self.new.pop(g); self.new.update({g: new[g]} if g in new else {})
            print('steps grew:', len(bad), ' '.join(W.name(g) for g in sorted(bad)[:60]))

    def mixed(self, res, level):
        W = self.W; want = collections.defaultdict(list)
        for u, (e, ok, l) in res.items():
            if not (e * ok).max() > .6: continue
            px = lambda k: k.repeat(4, 0).repeat(4, 1)
            for v, n, k in l:
                h = int(W.U[v].max()); p = W.same(np.array([u]), np.array([v]))[0][0] & touching(px(k), 2)
                for g in set(W.own[u][p].tolist()) - {0, h}:
                    if self.fix[g] or v == u: continue
                    if u in W.plain and not (self.sure[h] and not self.sure[g]): continue  # (two plain grounds: only after a sure one)
                    want[g].append((int(W.n[u]) * (4 if self.sure[h] else 1), p & (W.own[u] == g), h))
        done = {}
        for g, l in want.items():
            f = self.length(g); out = []; first = None
            for k in range(f):
                T = np.zeros((16, 16), bool); w = np.zeros((16, 16)); to = np.zeros((16, 16, 3), np.uint8)
                for n, p, h in sorted(l, key=lambda q: q[0]): m = p & (n >= w); to[m] = W.B[h + k % self.length(h)][m][:, :3]; w[m] = n; T |= p
                x = W.B[g + k]; T &= x[..., 3] > 0
                if T.sum() < 12: break
                n = collections.defaultdict(collections.Counter)
                for a, b in zip(x[T][:, :3].tolist(), to[T].tolist()): n[tuple(a)][tuple(b)] += 1
                t = {a: c.most_common(1)[0][0] for a, c in n.items() if c.most_common(1)[0][1] >= .5 * sum(c.values())}; t = {a: b for a, b in t.items() if off(a, b) <= FAR}; hit = sum(c.most_common(1)[0][1] for a, c in n.items() if a in t)
                if k == 0 and hit >= .7 * T.sum() and len(set(t.values())) >= 3: first = t  # (one table for all its frames)
                if first: out.append(recolour(x, first, T))
                else:  # (another drawing: the plain chip's pixels, but only over colours that are ground here: cracks, roots and stones stay; a chip drawn by i-mode keeps its drawing)
                    pal = np.unique(to[T], axis=0).astype(int); y = x.copy(); m = np.zeros((16, 16), bool)
                    for q in n:
                        z = (x[..., :3] == q).all(-1) & (x[..., 3] > 0)
                        if (z & T).sum() >= .75 * z.sum() and np.abs(pal - q).sum(1).min() <= FAR / 2: m |= z & T
                    if W.of[g] >= 0 and not all(W.of[h] == W.of[g] for *_, h in l) or m.sum() < .5 * T.sum(): break
                    y[m, :3] = to[m]; out.append(y)
            if len(out) < f: continue
            if f > 1:
                was, now, and_ = (ct.flicker(np.stack(q)) for q in ([W.B[g + k] for k in range(f)], out, [W.A[g + k] for k in range(f)]))
                if now > min(max(was, and_) + 2, and_ + ct.FLICKER): continue
            done[g] = out
        return done


def recolour(x, t, T):
    """the colours through the table, in T and what touches it (3 pixels at most); a shade without an entry takes the change of the nearest one"""
    y = x.copy(); near = touching(T, 3) & (x[..., 3] > 0); keys = np.array(list(t)); reach = T.copy()
    full = {}
    for q in np.unique(x[near][:, :3], axis=0).tolist():
        q = tuple(q)
        if q in t: full[q] = t[q]; continue
        d = np.abs(keys - q).sum(1); j = int(d.argmin())
        if d[j] <= 36: full[q] = tuple(np.clip(np.array(q) + np.array(t[tuple(keys[j].tolist())]) - keys[j], 0, 255).tolist())
    can = np.zeros((16, 16), bool)
    for q in full: can |= (x[..., :3] == q).all(-1)
    can &= near
    for _ in range(3): reach = reach | R.grow(reach) & can
    for q, v in full.items(): y[(x[..., :3] == q).all(-1) & reach & can, :3] = v
    return y


def write(K):
    W, D = K.W, K.D; shutil.rmtree(R.OUT, ignore_errors=True); shutil.copytree(BEFORE, R.OUT)
    lines = open(BEFORE + '/chip_redone.txt').readlines(); note = {l.split()[0]: l.rstrip('\n') for l in lines if l[0] != '#'}; files = collections.defaultdict(dict)
    for g, t in K.new.items(): files[W.sheets[(g - 1) // 256]][(g - 1) % 256] = t
    for k, l in sorted(files.items()):
        p = f'{R.OUT}/{k}'; a = np.zeros((256, 256, 4), np.uint8); mask = list('0' * 256); info = PngImagePlugin.PngInfo(); lab = 'ffd-recreation', f"i-mode's drawing in the colours of Android's {ct.base(k)} (tools/imode_art/chip_search/meet.py)"
        if k in note: im = Image.open(p + '.png'); a = np.array(im.convert('RGBA')); mask = list(open(p + '.txt').read()); lab = next((x, v + '; meet.py') for x, v in im.info.items() if x[:4] == 'ffd-')
        for c, x in l.items(): y, z = divmod(c, 16); x = x.copy(); x[..., 3] = (x[..., 3] > 0) * 255; a[y * 16:y * 16 + 16, z * 16:z * 16 + 16] = x; mask[c] = mask[c] if mask[c] == '8' else '5'
        info.add_text(*lab); Image.fromarray(a).save(p + '.png', pnginfo=info); open(p + '.txt', 'w').write(''.join(mask))
        w = note.get(k, k + ' -').split(); w[1] = R.sha(p + '.png'); old = {int(c) for q in w if q[:2] == 'g:' for c in q[2:].split(',')}; w = [q for q in w if q[:2] != 'g:']
        note[k] = ' '.join(w + ['g:' + ','.join(map(str, sorted(old | set(l))))])
    open(ct.REDONE, 'w').write(''.join(l for l in lines if l[0] == '#').replace('(chip_search/ground.py)', 'and 134 (chip_search/ground.py, meet.py)') + ''.join(note[k] + '\n' for k in sorted(note, key=ct.key)))
    rows = {(p[0], int(p[1])): (p[2], int(p[3]) + ct.CUT * (p[4:] == ['cut'])) for p in ct.lines() if p[1] != '*' and int(p[1]) not in files.get(p[0], ())}; n = len(rows)
    ct.save(rows, [f'{k} * {R.REL}{k}.png\n' for k in sorted(note, key=ct.key)]); print(len(files), 'sheets changed,', n, 'rows,', len(note), 'sheet lines')


def atlases(W, d):
    os.makedirs(d, exist_ok=True)
    for s, i in W.ix.items(): n = len(W.sheet('b', s)[:256]) // 16; t = W.B[i * 256 + 1:i * 256 + 1 + n * 16]; Image.fromarray(t.reshape(n, 16, 16, 16, 4).transpose(0, 2, 1, 3, 4).reshape(n * 16, 256, 4).repeat(2, 0).repeat(2, 1)).save(f'{d}/{s}.dat.png')


def tell(G): return [(t, sum(z[1] > t for z in G.values()), sum(z[0] for z in G.values() if z[1] > t)) for t in (1, 2, 3, 4, 6, 10, 20)]


def main(live):
    for f in (ct.TXT, ct.REDONE): shutil.copy(f'{BEFORE}/{os.path.basename(f)}', f)
    K = Work(live); W = K.W; res = res0 = M.ground(W); G = M.grounds(W, res); print(tell(G)); first = G; K.plain(); W.paint(); plain_B, plain_new = W.B.copy(), dict(K.new)
    old = ct.Steps(R.AND, live, R.MAPS)
    for r in range(4):
        res = M.ground(W); G = M.grounds(W, res); print(r, tell(G)); was = W.B.copy(); had = dict(K.new); done = K.drawn(G) if r == 0 else K.mixed(res, r)
        for g, l in done.items():
            for k, t in enumerate(l): K.put(g + k, t)
        W.paint(); now = M.grounds(W, M.ground(W)); back = 0
        for g, l in done.items():  # (no better: as it was)
            if now.get(g, (0, 0))[1] > G.get(g, (0, 99))[1] - .2:
                back += 1
                for k in range(len(l)):
                    W.B[g + k] = was[g + k]
                    if g + k in had: K.new[g + k] = had[g + k]
                    else: K.new.pop(g + k, None)
        if r == 0: K.gate(old, plain_B, plain_new)
        W.paint(); print(len(done), 'chips tried,', back, 'no better')
    start = {u: float((e * ok).sum() / max(ok.sum(), 1)) for u, (e, ok, _) in res0.items()}
    for r in range(6):  # (a chip of two families of maps: better on one and worse on the other is no better)
        bad = set()
        for u, (e, ok, _) in M.ground(W).items():
            if float((e * ok).sum() / max(ok.sum(), 1)) > start.get(u, 0) + 2: own = W.own[u].reshape(4, 4, 4, 4).transpose(0, 2, 1, 3)[ok & (e > 2)]; bad |= {g for g in set(own.ravel().tolist()) if g in K.new and not np.array_equal(W.B[g], plain_B[g])}
        if not bad: break
        for g in {g + k for g in bad for k in range(K.length(g))}:
            if g in K.new: W.B[g] = plain_B[g]; K.new.pop(g); K.new.update({g: plain_new[g]} if g in plain_new else {})
        W.paint(); print('taken back:', len(bad), ' '.join(W.name(g) for g in sorted(bad)[:40]))
    W.paint(); G = M.grounds(W, M.ground(W)); print(tell(G)); print(len(K.new), 'chips,', sum(K.D.use[R.sheet(ct.base(W.sheets[(g - 1) // 256])), (g - 1) % 256] for g in K.new), 'cells')
    for g, z in sorted(G.items(), key=lambda z: -z[1][1] * z[1][0] ** .5)[:70]: print(f"{W.name(g)}{'' if W.real[g] else '*'}{'' if not K.fix[g] or W.real[g] else 'p'} {z[0]} cells {first.get(g, (0, 0))[1]:.1f} -> {z[1]:.1f} {W.where(z[2])}", end='; ')
    write(K)


if __name__ == '__main__': main(sys.argv[1]) if len(sys.argv) == 2 else sys.exit(__doc__)
