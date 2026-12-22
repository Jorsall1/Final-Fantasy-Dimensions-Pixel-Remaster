#!/usr/bin/env python3
"""check_pad.py -- the d-pad in the lists and on the battle's targets (PHASE2.md P10, P11 = T5 (a); Milestone 129).

  steps <file>     `ffd --pad-probe`: every key from every entry of every list of 1..30 entries in 1..4 columns
  log <file> ...   FFD_PAD_LOG of replays: the same rule on the lists the game really shows; --want name:columns:entries,... lists in which every
                   key was pressed on every entry
  tour <entries> <columns> <first frame>   replay lines that do that
  targets <file>   FFD_TARGET_PROBE: the d-pad reaches each target the window's touch buttons reach, and nothing else; the other side, all
                   of a side and back with one press

The rule (the user's): Up / Down never change the column, except on to a shorter last row: its last entry; no row there: the hand stays
Past the first / last row to the other end of the column (T95's rule, every list since Milestone 188: C3 rule (a) "wrap").
Left / Right move by one entry, the list goes on in the next row. Exit 1 with the differences (the canaries: FFD_PAD_CANARY=1 / 2).
"""
import sys


def rule(key, n, cols, at, wrap=True):
    row, col, last = at // cols, at % cols, (n - 1) // cols
    # (T95, Milestone 180: the battle's target lists -- battle3 the enemies, battle4 the party -- wrap Up / Down in their column)
    if key == "U":
        return (col + (n - 1 - col) // cols * cols if wrap and n > cols else at) if row == 0 else (row - 1) * cols + col
    if key == "D":
        return (col if wrap and n > cols else at) if row == last else min((row + 1) * cols + col, n - 1)
    if cols == 1:
        return at
    return max(at - 1, 0) if key == "L" else min(at + 1, n - 1)


def tour(n, cols, frame):
    """Every key from every entry, from entry 0 on: the nearest key not pressed yet, by the rule."""
    left, at, out = {(i, k) for i in range(n) for k in "UDLR"}, 0, []
    while left:
        ways, seen = [(at, "")], {at}
        for here, way in ways:
            key = next((k for k in "UDLR" if (here, k) in left), None)
            if key:
                break
            for k in "UDLR":
                to = rule(k, n, cols, here)
                if to not in seen:
                    seen.add(to)
                    ways.append((to, way + k))
        for k in way + key:
            left.discard((at, k))
            at = rule(k, n, cols, at)
            out.append("%d press %s" % (frame, {"U": "up", "D": "down", "L": "left", "R": "right"}[k]))
            frame += 6
    return out


def lists(paths, want):
    n, bad, seen = 0, [], {}
    for path in paths:
        for line in open(path):
            w = line.split()
            if len(w) != 6:
                continue
            key, (count, cols, at, to) = w[1], map(int, w[2:])
            n += 1
            seen.setdefault((w[0], cols, count), set()).add((key, at))
            if not 0 <= at < count:  # (the hand stood on an empty cell)
                continue
            wrap = True  # (C3 rule (a), Milestone 188: every list wraps -- T95's rule made general)
            if rule(key, count, cols, at, wrap) != to:
                bad.append(line.strip() + " (wanted %d)" % rule(key, count, cols, at, wrap))
    for name in want:
        lst, cols, count = name.split(":")
        got = len(seen.get((lst, int(cols), int(count)), ()))
        if got < 4 * int(count):
            bad.append("list %s, %s columns, %s entries: %d of %d keys pressed" % (lst, cols, count, got, 4 * int(count)))
    print("check_pad: %d keys in %d lists, %d wrong" % (n, len(seen), len(bad)))
    return bad


def targets(path):
    bad, n, both, rules = [], 0, 0, {}
    for line in open(path):
        w = line.split()
        if w[0] == "rule":
            rules[int(w[1])] = w[2] if len(w) > 2 else ""
            continue
        flags, party, foes, down, back = map(int, w[1:6])
        first = int(w[7])
        one = {w[k]: tuple(map(int, w[k + 1].split(":"))) for k in (8, 10, 12)}
        p = w.index("pad"), w.index("touch")
        pad, touch = set(w[p[0] + 1:p[1]]), set(w[p[1] + 1:])
        n += 1
        if pad != touch or not touch:
            bad.append("rule %d, %d members, %d enemies, down %d, back %d: the d-pad reaches %s, the touch buttons %s" %
                       (flags, party, foes, down, back, sorted(pad), sorted(touch)))
        if first > 5:
            continue
        foe = first >= 4
        single = bool(flags & (4 if foe else 1))
        out, across = ("left", "right") if foe != bool(back) else ("right", "left")  # (outwards; the enemies stand left)
        if flags & (1 if foe else 4):
            both += 1
            if one[across][0] != (0 if foe else 4):
                bad.append("rule %d, back %d: one press %s does not reach the other side: %s" % (flags, back, across, one[across]))
        if single and flags & (8 if foe else 2):
            for key in (out, "lt"):
                if one[key] != ((5, -4) if foe else (1, -2)):
                    bad.append("rule %d, back %d: %s is not all of the side: %s" % (flags, back, key, one[key]))
    print("check_pad: %d target rules, %d windows (%d with both sides), %d wrong" % (len(rules), n, both, len(bad)))
    return bad


def main():
    args = sys.argv[2:]
    if sys.argv[1] == "tour":
        print("\n".join(tour(*map(int, args))))
        return 0
    want = args.pop(args.index("--want") + 1).split(",") if "--want" in args else []
    args = [a for a in args if a != "--want"]
    bad = targets(args[0]) if sys.argv[1] == "targets" else lists(args, want)
    for b in bad[:8]:
        print("  " + b)
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
