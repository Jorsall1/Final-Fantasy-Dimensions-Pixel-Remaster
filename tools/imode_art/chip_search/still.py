"""After proven.py (Milestone 127; still.py LIVE, from the repository's root): animated chips of the recoloured sheets whose frames were recoloured each by itself flicker
between two colours. Until their sheet is rebuilt (PHASE2.md P7) they stand still on the frame nearest to Android's colour: rows for chip_table.txt."""
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import numpy as np, chip_table as ct, chip_proof as cp
AND, LIVE = 'build/test/art', sys.argv[1]
R = {(s, c): (f, t) for s, c, f, t in ct.rows()}; an = ct.animated(); out = []
mean = lambda x: (x[..., :3].astype(float) * (x[..., 3:] > 0)).sum((0, 1)) / max((x[..., 3] > 0).sum(), 1)
for s in sorted(f[:-8] for f in os.listdir(LIVE) if f.endswith('.dat.png')):
    A, L = ct.tiles(f'{AND}/{s}.dat.png', 32), ct.tiles(f'{LIVE}/{s}.dat.png', 32); own = f'imode_chips/{s}.png'
    I = ct.tiles('assets/' + own, 16) if os.path.exists('assets/' + own) else None
    for (b, c), n in sorted(an.items()):
        fr = range(c, c + n)
        if f'mc{b}' != s.split('_')[0] or n < 2 or c + n > len(A) or not (A[fr][..., 3] > 0).any() or ct.flicker(L[fr]) <= ct.flicker(A[fr]) + ct.FLICKER: continue
        src = []
        for x in fr:  # the installed tile this frame shows, if it is one
            f, t = R.get((s, x), (own, x)); T = ct.tiles('assets/' + f, 16) if f != own else I
            if T is not None and t % ct.CUT < len(T):
                a, q = ct.doubled(T[t % ct.CUT], A[x], t >= ct.CUT), L[x]; m = (a[..., 3] > 0) & (q[..., 3] > 0)
                if m.any() and np.array_equal(a[m], q[m]): src.append((np.abs(mean(q) - mean(A[x])).sum(), f, t))
        if not src: print(s, c, 'no installed frame'); continue
        _, f, t = min(src); out.append((s, c, n, round(min(src)[0])))
        R.update({(s, x): (f, t) for x in fr})
print(len(out), 'animated chips stand still:', ' '.join(f'{s}:{c}({d})' for s, c, n, d in out))
ct.save(R)
sheets, left, pairs = cp.read()
for s, c, n, _ in out:
    k = tuple(map(int, s[2:].split('_')))
    left |= {(k, x) for x in range(c, c + n) if x in sheets.get(k, ('', {}))[1]}
cp.write(sheets, left, pairs, cp.load_maps(f'{AND}/maps.txt'), cp.Live(LIVE, AND))
