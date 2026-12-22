#!/usr/bin/env python3
"""PHASE2.md T64 (Milestone 174): the see-through half of a chara in forests / water (FieldClass::DrawChara's mode 1).

The original (VERIFIED DrawCharaAt, game/field_drawchara.cpp) draws the chara twice: at half alpha inside SetScissor(0, line, 640, 384 - line)
and at full alpha inside SetScissor(0, 0, 640, line + 1), line = the screen row 16 units above the feet (MtxGraphics3D::UnProject @ 0x374480
returns GL's bottom-origin window y; 384 - it = the top-origin row). MtxGraphics3D::SetScissor @ 0x370fa8 takes TOP-origin rows (it turns
them into glScissor's itself): so the half-alpha part is the part BELOW the line -- the legs in the grass / water --, the rest is whole.

Input: FFD_T64_LOG lines "C <frame> <rec> <alpha> <top> <bottom> <scissor top> <scissor bottom> <scale>" (port rows, one per drawn quad).
Checked per chara and frame with both passes: the half-alpha quads lie below the full ones (top and bottom), inside their scissor's rows
(whole picture rows: one i-mode row = 2 units of slack), the full ones inside theirs, and the line sits 16 units (+- one row) above the
sprite's bottom (its feet). --expect-fail: a canary run (FFD_T64_CANARY=swap: the adapter's old double turn) must fail.
Prints one line; exit 1 on failure.
"""
import sys
from collections import defaultdict


def main():
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    expect_fail = '--expect-fail' in sys.argv
    min_frames = 1
    for a in sys.argv[1:]:
        if a.startswith('--min-frames='):
            min_frames = int(a.split('=', 1)[1])
    groups = defaultdict(list)
    for path in args:
        with open(path) as f:
            for line in f:
                p = line.split()
                if len(p) == 9 and p[0] == 'C':
                    groups[(path, int(p[1]), int(p[2]))].append(tuple(float(v) for v in p[3:]))
    both = single = bad = 0
    errs = []
    frames = set()
    for key, qs in sorted(groups.items()):
        alphas = sorted({round(q[0], 3) for q in qs})
        frames.add(key[:2])
        if len(alphas) < 2:
            single += 1
            continue
        both += 1
        lo = alphas[0]
        half = [q for q in qs if round(q[0], 3) == lo]
        full = [q for q in qs if round(q[0], 3) != lo]
        k = half[0][5]
        row = 2.0 * k + 0.05
        ht, hb = min(q[1] for q in half), max(q[2] for q in half)
        ft, fb = min(q[1] for q in full), max(q[2] for q in full)
        line = half[0][3]  # (the half pass's scissor top: the line)
        bottom = max(hb, fb)
        why = None
        if not (ht > ft and hb >= fb):
            why = f'the see-through part is not the lower one: half {ht:.1f}..{hb:.1f}, whole {ft:.1f}..{fb:.1f}'
        elif any(q[1] < q[3] - row or q[2] > q[4] + row for q in half):
            why = f'a half-alpha quad outside its scissor rows {half[0][3]:.1f}..{half[0][4]:.1f}'
        elif any(q[1] < q[3] - row or q[2] > q[4] + row for q in full):
            why = f'a whole quad outside its scissor rows {full[0][3]:.1f}..{full[0][4]:.1f}'
        elif abs((bottom - line) - 16.0 * k) > row:
            why = f'the line {line:.1f} is {bottom - line:.1f} rows above the feet {bottom:.1f}, not 16 units ({16.0 * k:.1f})'
        if why:
            bad += 1
            if len(errs) < 5:
                errs.append(f'frame {key[1]} chara {key[2]}: {why}')
    ok = not errs and both >= min_frames
    print(f't64: {both} chara draws cut in two (forest / water), {single} with one pass, {len(frames)} frames: '
          f'{bad} wrong{"" if both >= min_frames else f", fewer than {min_frames}"}: {"ok" if ok else "FAIL"}')
    for e in errs:
        print(f'  {e}')
    if expect_fail:
        if not ok:
            print('t64 canary: caught')
            return 0
        print('FAIL t64 canary: not caught')
        return 1
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main())
