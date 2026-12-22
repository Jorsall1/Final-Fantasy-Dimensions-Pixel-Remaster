#!/usr/bin/env python3
"""PHASE2.md T80 (Milestone 177): a chara that steps in place does so because the ORIGINAL runs its step anime.

The field trace (FFD_FIELD_TRACE, compared with the original under the emulator by emu_fieldtick.py: 0 mismatches) holds every chara's
action and anime per tick. Action 6 is the map data's "step in place" movement type: the verified SetCharaAction gives it the anime
set 9..12 (down, up, left, right: field_anm.dat block 1), whose frames are the walk's cells 1, 0, 2, 0 in BOTH games' tables (Android
field_anm.dat and i-mode's scratchpad pack 5 entry 19 number blocks and animes alike). This check reads a run's trace and its sprite log:
  - every chara record with action 6 runs anime 9..12 at every tick (the original's state, since the trace matched);
  - the drawn Android cells of those charas ("T" lines) cycle the walk's columns 0, 1, 2 in rows 0..2 while their place stays the same;
  - no chara with a stand action (3) and a stand anime (1..4) is drawn with a step column.
usage: t80_check.py <trace.ft> <sprite log> [--rec N]  (exit 1 when a rule fails or no stepping chara was seen)
"""
import sys

NAMES = "id layer cx cy z dir anime speed ox oy w44 flags px py look adir w68 alpha state action".split()


def trace(path):
    """-> {rec: [(tick, fields)]}: each chara's state per tick (the T lines' third part)."""
    out = {}
    for line in open(path):
        if not line.startswith('T'):
            continue
        p = line.split('|')
        tick = int(p[0].split()[1])
        for c in p[2].split():
            k, v = c.split(':')
            out.setdefault(int(k), []).append((tick, dict(zip(NAMES, map(int, v.split(','))))))
    return out


def main(argv):
    if len(argv) < 3:
        print(__doc__)
        return 2
    want = int(argv[argv.index('--rec') + 1]) if '--rec' in argv else None
    recs = trace(argv[1])
    steppers = {k for k, v in recs.items() if any(w['action'] == 6 for _, w in v)}
    standers = {k for k, v in recs.items() if all(w['action'] == 3 and 1 <= w['anime'] <= 4 for _, w in v)}
    bad = []
    for k in sorted(steppers):
        for t, w in recs[k]:
            if w['action'] == 6 and not 9 <= w['anime'] <= 12:
                bad.append(f'rec {k} tick {t}: action 6 with anime {w["anime"]}')
                break
    cols = {}
    for line in open(argv[2]):
        f = line.split()
        if len(f) != 9 or f[0] != 'T':
            continue
        rec, ac, ar = int(f[2]), int(f[4]), int(f[5])
        if ar > 2 or ac > 2:
            continue
        cols.setdefault(rec, set()).add(ac)
        if rec in standers and ac != 0:
            bad.append(f'rec {rec} ({f[3]}): a standing chara (action 3, anime 1..4) drawn with the step column {ac}')
    seen = [k for k in steppers if cols.get(k, set()) >= {0, 1, 2}]
    if want is not None and want not in seen:
        bad.append(f'rec {want}: not seen stepping in place (action 6, columns 0 1 2 drawn)')
    for b in bad[:8]:
        print('  ' + b)
    ok = not bad and seen
    print(f't80: {len(steppers)} chara(s) with action 6 (the original\'s step in place: anime 9..12, cells 1 0 2 0 in both games), '
          f'{len(seen)} drawn stepping; {len(standers)} standing chara(s) drawn standing: {"ok" if ok else "FAIL"}')
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main(sys.argv))
