#!/usr/bin/env python3
"""THE ODD FRAME (Milestone 213, PHASE2.md T151, the user's request "fix all these kinds of tiles"): in an animated chip (capk.dat) the part that
stands still in all of Android's frames must stand still in ours. Most odd chips are one i-mode / stand-in / recoloured frame among Android's own
frames (i-mode drew one still tile where Android animates: the shore's grass jumped every water cycle), or two drawings of the thing mixed.

ODD      per animated chip, over the pixels still in all of Android's frames (STILL): each frame against the closest other differs in > LIM of them and in
         > 1.5x the others' own difference + 5% (the chat scan's rule, widened: mc1_0:19's other two frames differ a little too).
FIX      the REFERENCE = of the frames that are i-mode / stand-in drawings (not Android's own pixels), the one whose still part is closest to Android's
         (the luminance's correlation): every frame whose still part differs from it in > LIM is drawn with the reference's tile (a chip_table row: its
         own row, the renders' chip or the i-mode tileset's tile). Nothing is painted: every frame becomes a picture the game already shows.
OWN      chips whose frames are one i-mode file's consecutive tiles (a tileset's, or chips read off i-mode's map pictures): mostly i-mode's frames 1 / 2 are
         one picture and frame 0 another (the shore jumps the same way): fixed too, as the user asked (tried in M213: the repeated frames as the reference
         instead of the one closest to Android: more chips off their ground in chip_meet, so the closest to Android stays). KEPT (`moves`, chip_odd.txt): where the other
         frames differ from each other too (FLOW: a real motion of three frames) and the fire / waterfall / river of MOVES (looked at).

usage (repository's root):  odd_frames.py --scan AND LIVE        the odd chips, their kinds and reference
                            odd_frames.py --fix AND LIVE         their rows into chip_table.txt and the .inc (then rebuild, dump the atlases, --check)
                            odd_frames.py --check AND LIVE       0 odd chips beyond chip_odd.txt (chip_table.py --check runs it too)
AND = ffd --dump-texture of the sheets (Android), LIVE = ffd --dump-chip-atlases."""
import collections, functools, glob, os, sys
sys.path[:0] = [os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')]
import numpy as np, chip_table as t

ROOT = t.ROOT
LIST = os.path.join(ROOT, 'tools/imode_art/chip_odd.txt')
LIM = .12
FLOW = .1  # i-mode's own frames: the other frames differ from each other in more of the still part = a real motion of three frames (sand, river), kept
MOVES = {'mc69_0:112': 'the blue fire in its brazier', 'mc69_0:131': 'the blue fire in its brazier (its side)', 'mc52_1:12': 'the waterfall under the wall',
         'mc38_1:35': "i-mode's river rows flowing"}  # (looked at: i-mode's own frames of a thing that moves, its "still" pixels are Android's flame / foam)


@functools.lru_cache(None)
def index():
    """16 px tile bytes -> (file under assets/, tile) of every i-mode tileset and redone sheet"""
    out = {}
    for p in sorted(glob.glob(f'{ROOT}/assets/imode_extract/tilesets/mobile/*/*.png')) + sorted(glob.glob(f'{ROOT}/assets/imode/*/sp/tilesets/*.png')) + \
            sorted(glob.glob(f'{ROOT}/assets/imode_chips/redone/*.png')):
        for k, x in enumerate(t.tiles(p, 16)):
            if x[..., 3].any(): out.setdefault(x.tobytes(), (os.path.relpath(p, f'{ROOT}/assets'), k))
    return out


@functools.lru_cache(None)
def mask(s):
    p = f'{ROOT}/assets/imode_chips/{t.base(s)}.txt'
    return ''.join(open(p).read().split()) if os.path.exists(p) else '0' * 256


def kind(x, s, c, rows):
    """A = Android's own pixels, I = an i-mode tileset's tile, M = a chip read off i-mode's map pictures, R = recoloured, S = stand-in"""
    h = x[::2, ::2]
    if not np.array_equal(h.repeat(2, 0).repeat(2, 1), x): return 'A' if (s, c) not in rows and (t.base(s), c) not in rows else 'I'
    m = mask(s)[c]
    if (s, c) in rows or (t.base(s), c) in rows:
        f = rows.get((s, c), rows.get((t.base(s), c)))[0]
        if f.startswith('imode_chips/') and '/redone/' not in f: m = mask(f.split('/')[-1][:-4])[rows.get((s, c), rows.get((t.base(s), c)))[1] % t.CUT]
        else: return 'I'
    if m in '123': return 'M'
    if m in '4567': return 'R'
    if m == '8': return 'S'
    return 'I' if h.tobytes() in index() else '?'


def source(x, s, c, rows):
    """(file, tile) that draws the live chip"""
    if (s, c) in rows: return rows[s, c]
    if (t.base(s), c) in rows: return rows[t.base(s), c]
    if mask(s)[c] != '0': return f'imode_chips/{t.base(s)}.png', c
    return index().get(x[::2, ::2].tobytes())


def lum(x): return (x[..., :3].astype(float) * (.3, .59, .11)).sum(-1)


def scan(AND, LIVE, only=None):
    """[(sheet, first chip, frames, kinds, reference, [frames to redraw], score)] of the odd chips"""
    an = t.animated(); rows = {(r[0], r[1]): (r[2], r[3]) for r in t.rows()}; out = []
    for f in sorted(os.listdir(LIVE)):
        if not f.endswith('.dat.png') or (only and f[:-8] not in only): continue
        s = f[:-8]; b = int(t.base(s)[2:].split('_')[0])
        A, L = t.tiles(f'{AND}/{t.base(s)}.dat.png', 32).astype(int), t.tiles(f'{LIVE}/{f}', 32)
        for (bb, c), n in sorted(an.items()):
            if bb != b or n < 2 or c + n > len(A): continue
            a, l = A[c:c + n], L[c:c + n].astype(int)
            still = (np.abs(a - a[0]).sum(-1) == 0).all(0) & (a[0][..., 3] > 0)
            if still.sum() < 64: continue
            D = np.array([[((np.abs(l[i] - l[j]).sum(-1) > 24) & still).sum() / still.sum() for j in range(n)] for i in range(n)])
            odd, flow = False, 0.
            for i in range(n):
                o = [j for j in range(n) if j != i]; m = min(D[i, j] for j in o); rest = max([D[x, y] for x in o for y in o if x != y] or [0])
                if m > LIM and m > 1.5 * rest + .05: odd = True; flow = max(flow, rest)
            if not odd: continue
            k = ''.join(kind(L[c + j], s, c + j, rows) for j in range(n))
            cand = [j for j in range(n) if k[j] != 'A' and source(L[c + j], s, c + j, rows)]
            sc = {j: np.corrcoef(lum(l[j])[still], lum(a[0])[still])[0, 1] if lum(l[j])[still].std() > 0 else 0 for j in cand}
            r = max(cand, key=lambda j: (round(sc[j], 2), -j)) if cand else None
            src = [source(L[c + j], s, c + j, rows) if k[j] != 'A' else None for j in range(n)]
            if set(k) <= {'I', 'M'} and all(src) and len({x[0] for x in src}) == 1 and all(src[j][1] % t.CUT == src[0][1] % t.CUT + j for j in range(n)):
                k = 'own:' + k  # i-mode's own frames: fixed too (the user: "if i-mode's own frames already differ there, still fix"), unless they move
                if flow > FLOW or t.base(s) + ':' + str(c) in MOVES: k = 'moves:' + k[4:]
            out.append((s, c, n, k, r, [j for j in range(n) if r is not None and D[r, j] > LIM], round(float(D.max()), 3)))
    return out


def listed():
    return {(p[0], int(p[1])): ' '.join(p[2:]) for p in (l.split() for l in open(LIST)) if p and p[0][0] != '#'} if os.path.exists(LIST) else {}


def own(k): return k.startswith('moves:')  # i-mode's own frames that all differ, or a fire / waterfall / river: i-mode's own motion, kept


def check(AND, LIVE):
    """FAIL lines: odd chips not in chip_odd.txt, and listed ones that are no longer odd (the list only shrinks)"""
    bad, ls, seen = [], listed(), set()
    for s, c, n, k, r, fix, sc in scan(AND, LIVE):
        seen.add((s, c))
        if (s, c) not in ls: bad.append(f'{s}:{c}: an odd frame among its {n} animation frames ({k}, {sc:.0%} of the still part differs)')
    bad += [f'{s}:{c}: listed in chip_odd.txt but no longer odd (take it out)' for s, c in ls if (s, c) not in seen]
    return bad


def main():
    a = sys.argv[1:]; mode, AND, LIVE = a[0], a[1], a[2]
    if mode == '--check':
        bad = check(AND, LIVE)
        for b in bad[:12]: print('FAIL', b)
        print(f'odd frames: {len(bad)} wrong ({len(listed())} listed in chip_odd.txt)'); return 1 if bad else 0
    res = scan(AND, LIVE); rows = {(r[0], r[1]): (r[2], r[3]) for r in t.rows() if True}
    own_rows = {(p[0], int(p[1])): (p[2], int(p[3]) + t.CUT * (p[4:] == ['cut'])) for p in t.lines() if p[1] != '*'}
    L = {}; new = dict(own_rows); keep = []
    for s, c, n, k, r, fix, sc in res:
        if own(k) or r is None or not fix:
            keep.append(f'{s} {c} {"moves" if own(k) else "no-reference" if r is None else "kept"} {k} {sc} {MOVES.get(t.base(s) + ":" + str(c), "")}'.rstrip()); print('KEEP', s, c, k, sc); continue
        if s not in L: L[s] = t.tiles(f'{LIVE}/{s}.dat.png', 32)
        src = source(L[s][c + r], s, c + r, rows)
        print('FIX ', s, c, k, 'ref', r, '->', ' '.join(str(c + j) for j in fix), src, sc)
        if mode == '--fix':
            for j in fix: new[s, c + j] = src
    if mode == '--fix':
        t.save(new)
        head = [l for l in open(LIST)] if os.path.exists(LIST) else []
        head = [l for l in head if l[0] == '#'] or ['# chip_odd.txt (odd_frames.py --fix writes it, T151): the animated chips whose odd frame stays: sheet, chip, why (moves = i-mode\'s own motion), kinds, share\n']
        open(LIST, 'w').write(''.join(head) + ''.join(x + '\n' for x in keep))
    return 0


if __name__ == '__main__': sys.exit(main())
