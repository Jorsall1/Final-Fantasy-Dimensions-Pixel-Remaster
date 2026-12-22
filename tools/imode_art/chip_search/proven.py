"""chip_proof.txt and the proven rows of chip_table.txt (Milestone 127; from the repository's root: proven.py OLD_LIVE OLD_TABLE, about a minute).
OLD_LIVE = the atlases without these rows, OLD_TABLE = the table before them. Every chip gets the tile i-mode's pictures show most often in its places;
animated chips change with all their frames (or stand still where i-mode has no frames). ACCEPTED: not on any picture, but the same index of a proven tileset and the same thing by eye."""
import os, pickle, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import numpy as np, chip_table as ct, chip_proof as cp
AND, MAPS = 'build/test/art', 'build/test/art/maps.txt'
ACCEPTED = '''0_0:73,74,75 0_1:90 0_3:63 2_0:56,89,91,123 3_0:30,89,90,91,140 4_0:1 5_0:18,39,129,132,133,149,155,156,165 7_0:102,138,152 9_0:8,24,161 9_1:19,42,53,67,69 10_0:54,76,154
13_1:197,216 14_1:54 15_0:49,51,156,206,216 16_0:86 17_0:45,56,57,191 19_1:28,91,208,210,224,225 21_0:95,203 23_0:13,15,47 24_0:9,38,61,196,208
24_1:66,81,83,199,210 28_0:1,2,51,57,73,83 29_0:47 30_0:85,101,117 31_0:71,72,110,156,159,166 32_0:48,102,120 32_1:70,84,86,102,120 33_0:38,41 38_0:76,86 38_2:31
40_0:67,167 41_0:28 45_0:61 46_0:7,39,84,86,118,119,120,139,154,155,209 48_0:23,29,32,38,191,202 49_2:6,51 55_1:84,138,139,219
63_0:7,23,26,29,33,46,52,70,73,75,86,89,140,141,142,151,153,167,169,174,175,183,184,185'''
# Another tile is seen there most often, but only because the thing (sky, roof, branch, pillar, plate) stands a cell further on Android (by eye)
MOVED = '''6_0:152 9_0:16 9_1:181,182,183,224,225,230,231,232,241,242,243,245,246,247,248,253 10_0:228,244 24_0:32 35_0:228,229,241,244'''
# Shown by the pictures, but Android's thing is another one (by eye)
NOT = '''5_0:43,59,61 30_0:43,45,59,61 9_0:163,164,178,179,180,181,182,224,225,226,240,241,242 63_0:44,46,60,61,76,77,79,174,175,190,191 13_0:197'''
# (Milestone 210, T149: 13_0:197, 14:1434's bush, is i-mode's tile 195 over the grass 36 by the user's request (sets.py COMPOSE), no longer i-mode's boxed 197)
# (a pillar Android's doorways use for their whole width; a sky whose rows stand elsewhere; trees of which i-mode's tileset has only a part)
# One thing that stands a cell further in Android's sheet, taken whole (by eye): i-mode's tent of 4:801
WHOLE = {(38, 2): {202: 199, 203: 200, 204: 201, 218: 202, 219: 203, 220: 204, 234: 218, 235: 219, 236: 220}}


def chips(t): return {(tuple(map(int, a.split(':')[0].split('_'))), int(c)) for a in t.split() for c in a.split(':')[1].split(',')}


def main():
    old_live, old_table = sys.argv[1:3]
    rows = {}
    for l in open(old_table):
        p = l.split()
        if p and p[0][0] != '#': rows[tuple(map(int, p[0][2:].split('_'))), int(p[1])] = p[2], int(p[3])
    sheets, where, pairs, maps, live = cp.find(old_live, AND, MAPS, chips(MOVED)); left, new, an, no, yes = set(), {}, ct.animated(), chips(NOT), chips(ACCEPTED)
    small = lambda a: (a[..., 3].reshape(16, 2, 16, 2).mean((1, 3)) > 127)
    for s, (f, cs) in sheets.items():
        A, T = ct.tiles(f'{AND}/mc{s[0]}_{s[1]}.dat.png', 32), cp.tileset(f)
        for q, c in yes:
            if q == s and c not in cs and (s, c) not in where: cs[c] = c
        cs.update(WHOLE.get(s, {}))
        for c, k in sorted(cs.items()):
            x, y, b = live[s][c], T[k], small(A[c]); t = y[..., 3] > 0; m = (x[..., 3] > 0) & t
            if m.any() and np.array_equal(x[m], y[m]): continue
            if (s, c) not in no and t.all() and 12 <= b.sum() < (256 if s[0] == 1 else 205): new[s, c] = f, k + ct.CUT  # (i-mode paints the void, Android shows its sky there: the world map)
            elif (s, c) in no or (b == t).mean() < .8 or (b & t).sum() < .6 * max((b | t).sum(), 1): left.add((s, c))
            else: new[s, c] = f, k
        for (b, c), n in an.items():  # every animated chip whose first frame the pictures prove: i-mode's own frames, or standing still where it has none
            fr, k = range(c, c + n), cs.get(c)
            if b != s[0] or n < 2 or k is None or (s, c) in left: continue
            lim = ct.flicker(A[fr]) + ct.FLICKER
            moves = k + n <= 256 and all((T[k + j][..., 3] > 0).sum() >= .9 * (T[k][..., 3] > 0).sum() for j in range(n)) and ct.flicker(T[k:k + n]) <= lim
            for j, x in enumerate(fr):
                q = k + j if moves else k; cs[x] = q; left.discard((s, x)); m = (live[s][x][..., 3] > 0) & (T[q][..., 3] > 0)
                if (s, x) in new or not m.any() or not np.array_equal(live[s][x][m], T[q][m]): new[s, x] = f, q + ct.CUT * int((T[q][..., 3] > 0).all() and small(A[x]).sum() < (256 if s[0] == 1 else 205))
            if not moves: print(f'mc{s[0]}_{s[1]}:{c}', n, 'stands still')
    n0 = len(rows); rep = sum(k in rows for k in new); rows.update(new)
    ct.save({(f'mc{s[0]}_{s[1]}', c): v for (s, c), v in rows.items()})
    print(n0, 'rows ->', len(rows), '| proven rows', len(new), 'of them instead of an older row', rep, '| left', len(left), '| sheets', len(sheets), '| maps with a picture', len(pairs))
    pickle.dump((sheets, left, pairs, where, new), open('build/scratch/m127/found.pkl', 'wb')); cp.write(sheets, left, pairs, maps, cp.Live(old_live, AND))


if __name__ == '__main__': main()
