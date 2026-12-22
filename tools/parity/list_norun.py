#!/usr/bin/env python3
"""T4 (Milestone 146): every scripted battle of all scenarios and whether the party may run from it.

ENCOUNT (opcode 0x50, FieldClass::ScriptEncount @ 0x3bcd6c) takes its seven values from the work variables (type 2) 0..6 in every
scenario: the line sits in the common event 257, which the story events CALL after setting the values (VARIABLE_SET_LIST type 2, or
VARIABLE lines). work[0] = the formation, work[6] = the flags: bit 0 clear -> BattleClass +0x7de8 |= 0x10 -> CanRun / IsEscapeOK false
("Cannot run!"); bit 1: losing is no game over.

The values are read from the event dump (ffd --dump-events; event_sweep.py's events.txt): for each CALL of an event holding ENCOUNT,
the last line before it in the same event that sets each work variable. A value no line before the CALL sets is "?" (kept from
earlier: the variable as it stands).

usage: list_norun.py <events.txt> [--out list.txt]   (prints the counts; the list: one line per CALL)
"""
import argparse
import collections
import re
import sys


def s16(l, i):
    v = l[i] << 8 | l[i + 1]
    return v - 0x10000 if v & 0x8000 else v


def s32(l, i):
    v = l[i] << 24 | l[i + 1] << 16 | l[i + 2] << 8 | l[i + 3]
    return v - (1 << 32) if v & 0x80000000 else v


def load(path):
    evs = []
    for line in open(path, encoding='utf-8', errors='replace'):
        m = re.match(r'event (\d+) (\d+) (\d+) at', line)
        if m:
            evs.append((tuple(map(int, m.groups())), []))
            continue
        m = re.match(r'\s+\d+ (\S+?):((?: [0-9a-f]{2})*)\s*$', line)
        if m and evs:
            evs[-1][1].append((m.group(1), [0] + [int(x, 16) for x in m.group(2).split()]))
    return evs


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('events')
    ap.add_argument('--out')
    a = ap.parse_args()
    evs = load(a.events)
    holders = {(c, e) for (c, m, e), lines in evs for n, _ in lines if n == 'ENCOUNT'}
    rows, counts = [], collections.Counter()
    for (c, m, e), lines in evs:
        for k, (n, l) in enumerate(lines):
            if n != 'CALL' or len(l) < 5 or (c, s16(l, 3)) not in holders:
                continue
            work = [None] * 7
            for j in range(k - 1, -1, -1):
                n2, l2 = lines[j]
                if n2 == 'VARIABLE_SET_LIST' and l2[1] == 2:
                    for i in range(l2[2]):
                        idx, val = s16(l2, 3 + 6 * i), s32(l2, 5 + 6 * i)
                        if 0 <= idx < 7 and work[idx] is None:
                            work[idx] = val
                elif n2 == 'VARIABLE' and len(l2) > 0x10 and s16(l2, 3) == 2 and 0 <= s16(l2, 5) < 7 and work[s16(l2, 5)] is None:
                    # {kind, mask, s16 type, index, s16 calc, a, b, s32 c} (SetReferenceVariable): only reference kind 2 with no
                    # variable bits and calc 0 (=) is a constant (c != 0); kind 3 copies another variable: '?'
                    work[s16(l2, 5)] = int(s32(l2, 0xd) != 0) if l2[1] == 2 and l2[2] == 0 and s16(l2, 7) == 0 else '?'
                if all(w is not None for w in work):
                    break
            f6 = work[6]
            run = '?' if not isinstance(f6, int) else ('can run' if f6 & 1 else 'CANNOT RUN')
            counts[run] += 1
            fm = work[0] if work[0] is not None else '?'
            rows.append(f'{c} {m} {e} line {k}: formation {fm} flags {f6 if f6 is not None else "?"} -> {run}'
                        + (' (losing: no game over)' if isinstance(f6, int) and f6 & 2 else ''))
    text = '\n'.join(rows) + '\n'
    if a.out:
        open(a.out, 'w').write(text)
    else:
        sys.stdout.write(text)
    per = collections.Counter(r.split()[0] for r in rows if 'CANNOT' in r)
    print(f'list_norun: {len(rows)} scripted battles: ' + ', '.join(f'{v} {k}' for k, v in sorted(counts.items()))
          + '; cannot run per scenario: ' + ' '.join(f'{k}:{v}' for k, v in sorted(per.items(), key=lambda x: int(x[0]))), file=sys.stderr)


if __name__ == '__main__':
    main()
