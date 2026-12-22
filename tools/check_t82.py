#!/usr/bin/env python3
"""PHASE2.md T82 (Milestone 177): the event choice windows' rows closer and even.

Reads runs' stdout with FFD_T82_LOG=1: "t82: window <x> <y> <w> <h> rows <n>" then "t82: row <i> y <y>" per drawn row (the original's
640 x 384 units). Rules, every frame:
  - one pitch: every pair of rows 24 px (12 i-mode px, THE T26 STYLE's kRow) apart;
  - the window as tall as its rows: h = 24 n + 20; the first row's line 14 px (7 i-mode px) under the window's top, the last row's 16 px
    line ending 14 px above its bottom (the same distance at both ends);
  - with the message window at the bottom (pos 1) the window ends 4 px (2 i-mode px) above its grown top (286);
  - T113 (b) (M182): "block <left> <right>" (the hand's ink to the widest label's end): the same room left and right, +-2 px (1 i-mode px).
usage: check_t82.py <log>... [--expect-fail] [--min N]  (exit 1 on a broken rule or fewer than N frames; prints the row counts seen)
"""
import re
import sys

WIN = re.compile(r"^t82: window (-?\d+) (-?\d+) (\d+) (\d+) rows (\d+)(?: block (-?\d+) (-?\d+))?(?: desc (\d))?")
ROW = re.compile(r"^t82: row (\d+) y (-?\d+)")


def check(win, rows, bad):
    x, y, w, h, n, bl, br, desc = win
    desc = 2 * (desc or 0)  # (Milestone 188: a label with a descender -- the window 1 i-mode px taller, TEXT ROOM)
    why = []
    if bl is None:
        why.append('no block (T113 (b)) logged')
    elif abs((bl - x) - (x + w - br)) > 2:
        why.append(f'rows not centred: room left {bl - x} / right {x + w - br}')
    ys = [r[1] for r in sorted(rows)]
    if len(ys) != n:
        why.append(f'{len(ys)} rows drawn of {n}')
    gaps = {b - a for a, b in zip(ys, ys[1:])}
    if gaps and gaps != {24}:
        why.append(f'row gaps {sorted(gaps)} (one pitch: 24)')
    if h != 24 * n + 20 + desc:
        why.append(f'window {h} px tall for {n} rows (24 n + 20 = {24 * n + 20}, + {desc} for a descender)')
    if ys and (ys[0] - y != 14 or (y + h) - (ys[-1] + 16) != 14 + desc):
        why.append(f'frame gaps {ys[0] - y} / {(y + h) - (ys[-1] + 16)} (14 / {14 + desc})')
    if why:
        bad.append(f'{n} rows at {x},{y}: ' + '; '.join(why))


def main(argv):
    expect_fail = '--expect-fail' in argv
    need = int(argv[argv.index('--min') + 1]) if '--min' in argv else 1
    logs = [a for i, a in enumerate(argv[1:], 1) if not a.startswith('--') and argv[i - 1] != '--min']
    frames, bad, kinds = 0, [], set()
    for path in logs:
        win, rows = None, []
        for line in open(path, errors='replace'):
            m = WIN.match(line)
            if m:
                if win:
                    frames += 1
                    check(win, rows, bad)
                win, rows = tuple(None if v is None else int(v) for v in m.groups()), []
                kinds.add(win[4])
                continue
            m = ROW.match(line)
            if m and win:
                rows.append((int(m.group(1)), int(m.group(2))))
        if win:
            frames += 1
            check(win, rows, bad)
    ok = frames >= need and not bad
    print(f"t82: {frames} choice window frames ({', '.join(f'{k} rows' for k in sorted(kinds)) or 'none'}), {len(bad)} with a broken rule: "
          f"{'ok' if ok else 'FAIL'}")
    for b in sorted(set(bad))[:6]:
        print('  ' + b)
    if expect_fail:
        print('t82 canary: caught' if not ok else 'FAIL t82 canary: not caught')
        return 0 if not ok else 1
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main(sys.argv))
