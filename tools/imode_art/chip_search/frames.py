"""The rows of chip_table.txt whose chip is animated (capk.dat): all its frames must change together. Per chip, the first that works:
the row's own tile and the ones after it; the sheet as it was (row taken out); the row's tile for every frame (STILL: the old picture is plainly wrong).
Run after dump.py from the repository's root; needs the atlases of run.sh (live: without the table)."""
import collections, os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import numpy as np, chip_table as t
AND, OLD = 'build/test/art', 'build/scratch/m126/live'
STILL = {('mc0_2', 224), ('mc0_2', 230), ('mc12_0', 217), ('mc45_0', 12)}  # the red sea squares; two whose other frames the likeness check refuses
R = {(r[0], r[1]): (r[2], r[3]) for r in t.rows()}; AN = t.animated(); by = collections.defaultdict(list)
for s, c in R: by[s].append(c)
src = {}
def tile(f, k):
    if f not in src: src[f] = t.tiles('assets/' + f, 16)
    return src[f][k].repeat(2, 0).repeat(2, 1) if k < len(src[f]) else None
for s in sorted(by):
    A, O = t.tiles(f'{AND}/{s}.dat.png', 32), t.tiles(f'{OLD}/{s}.dat.png', 32)
    for (b, c), n in sorted(AN.items()):
        fr = [c + j for j in range(n)]
        if f'mc{b}' != s.split('_')[0] or n < 2 or not any((s, x) in R for x in fr): continue
        now = [tile(*R[s, x]) if (s, x) in R else O[x] for x in fr]; lim = t.flicker(A[fr]) + t.FLICKER
        if t.flicker(now) <= lim: continue
        f, k = R.get((s, c), (None, 0)); run = [tile(f, k + j) for j in range(n)] if f else [None]
        if all(x is not None and x[..., 3].any() for x in run) and t.flicker(run) <= lim: how = 'moved'; new = {x: (f, k + j) for j, x in enumerate(fr)}
        elif (s, c) in STILL or (t.flicker(O[fr]) > lim and f): how = 'still'; new = {x: (f, k) for x in fr}
        else: how = 'taken out'; new = {}
        print(s, c, n, how, round(t.flicker(now)), '->', round(t.flicker([tile(*new[x]) if x in new else O[x] for x in fr])))
        for x in fr: R.pop((s, x), None)
        R.update({(s, x): v for x, v in new.items()})
h = [l for l in open(t.TXT) if l[0] == '#']
open(t.TXT, 'w').write(''.join(h) + ''.join(f'{s} {c} {f} {k}\n' for (s, c), (f, k) in sorted(R.items(), key=lambda r: (*map(int, r[0][0][2:].split('_')), r[0][1]))))
