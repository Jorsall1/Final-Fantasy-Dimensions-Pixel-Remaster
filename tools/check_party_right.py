#!/usr/bin/env python3
"""PHASE2.md T36 (Milestone 157): the twice-run proof of the party drawn on the right (game/party_right.h).

Each case is one battle run twice with the same seed and inputs: <dir>/t36_<case>_0.* with FFD_T36=0 (the original places) and
<dir>/t36_<case>_1.* with the shift on. Files per run: .log (stdout), .btl (FFD_BTL_TRACE), .t36 (FFD_T36_LOG). Checked:
  1. the logic is identical: the battle traces equal byte for byte, and the logs' "battle:" lines (outcome, HP, rewards, the
     draw checks) equal apart from the t36 line;
  2. the draws are the same draws at the same anchors in both runs; run 0 shifts nothing; in run 1 every member's draw (sprite,
     effects whose objects are members, marks, digits, hand, marker; anchored at the member's place) at the homes (anchor >= x1) has
     the frame's whole offset, every enemy draw at its place (anchor <= x0) none, every draw 0 .. offset (the band between: a
     projectile, a member a script walks up to an enemy); a back-attack frame has offset 0;
  2b. (T63, Milestone 174) the DRAWN quads: each effect piece's first corner ("q <held> <x>", after the shift) moved between the runs by
     exactly the shift its draw was given (the "d" line before it); a held weapon's piece by its holder's (its "d" line: the attacker's
     place) -- M173's check read only the computed shift and let the held weapon drawn at the unshifted place through;
  3. nothing of the party is clipped: each member sprite at or left of the homes (anchor <= HOME_MAX) stays 16 units inside the view's
     right edge after the shift (the walk-in from the right and the run-off of an escape start / end off screen, as at the original place).
--expect-fail: a canary run pair (must fail). Prints one line per case; exit 1 on any failure.
"""
import sys
from pathlib import Path

HOME_MAX = 480  # the furthest home (back row 0x1ccu + 4 * 8 / 0x19c + 4 * 12 and the sprite's half): sprites further right walk in or run off


def frames(path):
    out, cur = [], None
    with open(path) as f:
        for line in f:
            p = line.split()
            if not p:
                continue
            if p[0] == 'f':
                cur = {'off': float(p[2]), 'vw': float(p[3]), 'ox': float(p[4]), 'back': p[5] == '1', 'x0': float(p[6]), 'x1': float(p[7]), 'd': [], 'q': []}
                out.append(cur)
            elif p[0] == 'd' and cur is not None:
                cur['d'].append((int(p[1]), int(p[2]), float(p[3]), float(p[4])))
            elif p[0] == 'q' and cur is not None:  # (the drawn piece and the draw line it belongs to: the last "d")
                last = cur['d'][-1] if cur['d'] else (0, 0, 0.0, 0.0)
                cur['q'].append((int(p[1]), float(p[2]), last, int(p[3]) if len(p) > 3 else -1))
    return out


def battle_lines(path):
    return [l for l in Path(path).read_text(errors='replace').splitlines() if l.startswith('battle: ') and 't36' not in l]


def check(d, case):
    errs = []
    base = Path(d) / f't36_{case}'
    b0, b1 = Path(f'{base}_0.btl'), Path(f'{base}_1.btl')
    if not b0.exists() or b0.stat().st_size == 0:
        return [f'no battle trace {b0}'], {}
    if b0.read_bytes() != b1.read_bytes():
        errs.append('battle traces differ')
    l0, l1 = battle_lines(f'{base}_0.log'), battle_lines(f'{base}_1.log')
    if l0 != l1:
        diff = next((i for i, (a, b) in enumerate(zip(l0, l1)) if a != b), min(len(l0), len(l1)))
        errs.append(f'battle lines differ at {diff}: {l0[diff:diff + 1]} / {l1[diff:diff + 1]}')
    mm = [l for l in Path(f'{base}_1.log').read_text(errors='replace').splitlines() if 't36 MISMATCH' in l]
    if mm:  # (the in-game check: T63's pieces of a member-and-enemy effect on the enemy / the member, owned draws)
        errs.append(f'{len(mm)} in-game mismatches, first: {mm[0]}')
    f0, f1 = frames(f'{base}_0.t36'), frames(f'{base}_1.t36')
    st = {'frames': len(f1), 'member': 0, 'member_efc': 0, 'enemy': 0, 'other': 0, 'back': 0, 'between': 0, 'off': set(), 'quads': 0, 'held': 0,
          'held_member': 0}
    if len(f0) != len(f1) or not f1:
        errs.append(f'frame counts {len(f0)} / {len(f1)}')
    bad = 0
    for i, (a, b) in enumerate(zip(f0, f1)):
        if len(a['d']) != len(b['d']):
            bad += 1
            if bad <= 3:
                errs.append(f'frame {i + 1}: {len(a["d"])} / {len(b["d"])} draws')
            continue
        off = b['off']
        if len(a['q']) != len(b['q']):
            bad += 1
            if bad <= 3:
                errs.append(f'frame {i + 1}: {len(a["q"])} / {len(b["q"])} drawn pieces')
        else:
            for (h0, q0, l0, _), (h1, q1, l1, e1) in zip(a['q'], b['q']):
                st['quads'] += 1
                st['held'] += h1
                if h1:
                    st.setdefault('held_effects', set()).add(e1)
                st['held_member'] += h1 and l1[0] == 1
                want = l1[3] - l0[3]
                if h0 != h1 or abs((q1 - q0) - want) > 0.01:
                    bad += 1
                    if bad <= 5:
                        errs.append(f'frame {i + 1}: {"held weapon" if h1 else "effect"} piece drawn {q1 - q0:+.2f} from the original place, '
                                    f'its draw\'s shift {want:+.2f} (owner {l1[0]} at {l1[2]})')
        if b['back']:
            st['back'] += 1
            if off != 0:
                errs.append(f'frame {i + 1}: back attack with offset {off}')
        else:
            st['off'].add(off)
            if off <= 0:
                errs.append(f'frame {i + 1}: no offset')
        for (w0, e0, x0, s0), (w1, e1, x1, s1) in zip(a['d'], b['d']):
            why = None
            if (w0, e0, x0) != (w1, e1, x1):
                why = f'draw differs: {(w0, e0, x0)} / {(w1, e1, x1)}'
            elif s0 != 0:
                why = f'run 0 shifted {s0}'
            elif w1 == 1 and x1 >= b['x1'] and s1 != off:
                why = f'member{" effect" if e1 else ""} draw at {x1} (the homes): shift {s1}, want {off}'
            elif w1 == 2 and x1 <= b['x0'] and s1 != 0:
                why = f'enemy{" effect" if e1 else ""} draw at {x1} (its place): shift {s1}, want 0'
            elif not (0 <= s1 <= off):
                why = f'draw at {x1}: shift {s1} outside 0 .. {off}'
            elif w1 and off and b['x0'] < x1 < b['x1']:
                st['between'] += 1
            elif w1 == 1 and not e1 and x1 <= HOME_MAX and b['ox'] + x1 + s1 + 16 > b['vw']:  # (the walk-in / run-off past the homes: free)
                why = f'member at {x1} + {s1} clipped by the view ({b["vw"]})'
            if why:
                bad += 1
                if bad <= 5:
                    errs.append(f'frame {i + 1}: {why}')
            if w1 == 1:
                st['member_efc' if e1 else 'member'] += 1
            elif w1 == 2:
                st['enemy'] += 1
            else:
                st['other'] += 1
    if bad > 5:
        errs.append(f'... {bad} bad draws in all')
    return errs, st


def main():
    args = sys.argv[1:]
    expect_fail = '--expect-fail' in args
    args = [a for a in args if a != '--expect-fail']
    d, cases = args[0], args[1:]
    failed = 0
    for c in cases:
        errs, st = check(d, c)
        offs = ','.join(f'{o:g}' for o in sorted(st.get('off', ())))
        print(f't36 {c}: {st.get("frames", 0)} frames (offset {offs or "-"}, {st.get("back", 0)} back-attack frames), '
              f'{st.get("member", 0)} member draws + {st.get("member_efc", 0)} member effect draws shifted, '
              f'{st.get("enemy", 0)} enemy draws and {st.get("other", 0)} screen draws checked ({st.get("between", 0)} owned draws in the band), '
              f'{st.get("quads", 0)} drawn effect pieces ({st.get("held", 0)} held weapons, {st.get("held_member", 0)} members\'; effects {sorted(st.get("held_effects", ())) or "-"}): '
              f'{"FAIL" if errs else "ok"}')
        for e in errs[:8]:
            print(f'  {e}')
        failed += bool(errs)
    if expect_fail:
        if failed == len(cases):
            print('t36 canary: caught')
            return 0
        print('FAIL t36 canary: not caught')
        return 1
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
