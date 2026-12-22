#!/usr/bin/env python3
"""PHASE2.md T81 (Milestone 177): the gil window over the dialogue -- TEXT ROOM and its place.

Reads a run's stdout with FFD_T81_LOG=1: "t81: gil box pos <p> at <x> <y> <w> <h> widest <px>" (the drawn box in the original's 640 x 384
units and the pixel-font width of "99999999 Gil", SetMoney's cap) and "t81: gil text <x0> <x1> <y> '<text>'" (the amount as drawn).
Rules, every frame:
  - the box holds the widest amount: w >= widest + 36;
  - the amount drawn 18 px from the left frame's outside and ending 18 px from the right one (the frame's 3 i-mode px + 6 free; the last
    glyph has 2 blank i-mode px; text_room.cpp's "room" checks the ink itself);
  - pos 1 (message window at the bottom, grown 6 px up by M155 to y 286): the box ends 4 px (2 i-mode px) above it, its left edge on the
    message window's (x 80); pos 0 (message at the top, to y 92): the box starts 4 px below it; inside the 640 px screen.
usage: check_t81.py <log>... [--expect-fail] [--min N]  (exit 1 on a broken rule or fewer than N frames, 1 by default)
"""
import re
import sys

BOX = re.compile(r"^t81: gil box pos (\d+) at (-?\d+) (-?\d+) (\d+) (\d+) widest (\d+)")
TEXT = re.compile(r"^t81: gil text (-?\d+) (-?\d+) (-?\d+) '(.*)'")


def main(argv):
    expect_fail = '--expect-fail' in argv
    need = int(argv[argv.index('--min') + 1]) if '--min' in argv else 1
    logs = [a for i, a in enumerate(argv[1:], 1) if not a.startswith('--') and argv[i - 1] != '--min']
    n, bad, amounts, box = 0, [], set(), None
    for path in logs:
        for line in open(path, errors='replace'):
            m = BOX.match(line)
            if m:
                box = tuple(int(v) for v in m.groups())
                continue
            m = TEXT.match(line)
            if not m or box is None:
                continue
            pos, x, y, w, h, widest = box
            x0, x1, _ty, text = int(m.group(1)), int(m.group(2)), int(m.group(3)), m.group(4)
            n += 1
            amounts.add(text)
            why = []
            if w < widest + 36:
                why.append(f'box {w} px < the widest amount {widest} + 36')
            if x0 < x + 18 or x1 > x + w - 18:
                why.append(f'text {x0}..{x1} not 18 px inside the box {x}..{x + w}')
            if pos == 1 and (y + h > 286 - 4 or x != 80):
                why.append(f'box {x},{y} {w}x{h} not 4 px above the message window (top 286, left 80)')
            if pos == 0 and (y < 92 + 4 or x != 80):
                why.append(f'box {x},{y} not 4 px below the message window (bottom 92, left 80)')
            if x < 0 or x + w > 640:
                why.append(f'box {x}..{x + w} outside the screen')
            if why and len(bad) < 6:
                bad.append(f"'{text}' pos {pos}: " + '; '.join(why))
            elif why:
                bad.append('')
    ok = n >= need and not bad
    print(f"t81: {n} gil window frames ({', '.join(sorted(amounts)) or 'none'}), {len(bad)} with a broken rule: {'ok' if ok else 'FAIL'}")
    for b in bad[:6]:
        if b:
            print('  ' + b)
    if expect_fail:
        print('t81 canary: caught' if not ok else 'FAIL t81 canary: not caught')
        return 0 if not ok else 1
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main(sys.argv))
