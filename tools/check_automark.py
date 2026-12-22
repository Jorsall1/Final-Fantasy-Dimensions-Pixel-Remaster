#!/usr/bin/env python3
"""check_automark.py LOG [TRACE] [--kept] (Milestone 142, PHASE2.md T23): the AUTO mark is drawn on exactly the frames whose last battle step left the
original's auto button (the command item list's button 1, +0x12) on.
LOG    a run with FFD_AUTO_LOG=1: "autostate <battle> <step> <0|1>" after each step (the tick's own reading), "automark <battle> <step> <0|1>" per drawn
       frame (step = the last step done; -1 before the first). Needs drawn frames of both states.
TRACE  its FFD_BTL_TRACE (the last battle's: each battle writes the file anew): the K lines ("K <step> <run> <auto>", before each step while a button is on or just went off) agree with
       the autostate lines.
--kept the auto button was on at the end of the first battle and is on at the second battle's first step (+0x6e35 keeps it).
Canary: FFD_AUTO_CANARY=1 (the mark drawn from a port copy one tick late) must fail."""
import sys

a = [x for x in sys.argv[1:] if x != '--kept']; kept = '--kept' in sys.argv
if not 1 <= len(a) <= 2: sys.exit(__doc__)
state, bad, seen = {}, [], set()
for l in open(a[0], errors='replace'):
    p = l.split()
    if len(p) == 4 and p[0] == 'autostate': state[int(p[1]), int(p[2])] = p[3] == '1'
for l in open(a[0], errors='replace'):
    p = l.split()
    if len(p) != 4 or p[0] != 'automark': continue
    b, n, drawn = int(p[1]), int(p[2]), p[3] == '1'
    want = state.get((b, n), False) if n >= 0 else False
    seen.add(drawn)
    if (b, n) not in state and n >= 0: bad.append(f'battle {b} step {n}: no autostate line')
    elif drawn != want: bad.append(f'battle {b} step {n}: drawn {int(drawn)}, the auto button {int(want)}')
if seen != {True, False}: bad.append(f'frames of one state only ({sorted(seen)})')
if len(a) == 2:
    k = {}
    for l in open(a[1]):
        p = l.split()
        if p and p[0] == 'K': k[int(p[1])] = p[3] == '1'
    b0 = max(b for b, _ in state)  # (the trace file is the last battle's)
    for n in sorted(n for b, n in state if b == b0 and (b, n + 1) in state):  # (the K line before step n + 1 = the state after step n)
        if k.get(n + 1, False) != state[b0, n]: bad.append(f'trace: K before step {n + 1} {int(k.get(n + 1, False))}, autostate after step {n} {int(state[b0, n])}')
battles = sorted({b for b, _ in state})
if kept:
    if len(battles) < 2: bad.append('--kept: one battle only')
    else:
        b1, b2 = battles[0], battles[1]
        if not state[b1, max(n for b, n in state if b == b1)] or not state.get((b2, 0)): bad.append('--kept: the auto button not kept into the next battle')
for x in bad[:6]: print('automark:', x)
print('automark:', 'FAILED,' if bad else 'ok,', len(bad), 'wrong;', len(battles), 'battles,', sum(state.values()), 'of', len(state), 'steps on')
sys.exit(1 if bad else 0)
