#!/usr/bin/env python3
"""check_t141.py -- Milestone 201, PHASE2.md T141: BUFFS TAKE TURNS WITH THE ATB GAUGE TOO, LIKE THE BAD STATUSES (T130).

Reads FFD_ROW_LOG's "atbcell <row> <tick> gauge | icons <ids> <x0> <x1> <len> | word <msg> <w> <len> | buffs <ids> <x0> <x1> <len>"
lines (BattleGfx::StatusCell / MarkGroup; a negative buff id = that mark blinks off this frame), the "atbrow" lines (the gauge cell's
x and length) and the "rowtext mark" lines (every mark drawn in the bar), and checks per party row against what the run gave it
(the "atbstate" lines: the verified state's lists on each change -- each turn is judged by the state at its start; --row R:TOKENS
= what the run must show at least once, in the verified order: iN = a bad status icon (DrawPlayerErrorStatusIcon), wN = a word (DrawPlayerErrorStatus2Msg's
chain), bN = a buff mark (DrawPlayerMagicStatusIcon's slots, every element bar); empty = none):
  - the cycle: the gauge, the icons three a turn, each word, the buffs three a turn, the gauge again -- every turn in that order, each
    one seen at least once (a status missing from the cycle, or one shown that the state does not hold, fails);
  - the timing (the battle's ticks: the same at 30 / 60 / 240 Hz): the gauge 60 ticks, an icon / buff turn 36, a word turn >= 36
    (60 + 9 a letter for a word wider than the cell: it scrolls by whole letters) and the same for every turn of that word;
  - every frame of one tick shows one thing; every turn's marks inside the gauge's cell;
  - NO MARK OVER THE NUMBERS: every mark drawn in the party window lies inside a row's gauge cell;
  - --blink R:ID: that buff blinks (frames with it off and on: IsMagicStatusIconDraw).
usage: check_t141.py <log> --row 0:b113 --row 1:b112,b114 ... [--blink 0:113] [--expect-fail]
"""
import re
import sys


def turns(icons, words, buffs):
    """the cycle's turns for these lists, in order"""
    return ["gauge"] + ["icons " + " ".join(icons[k:k + 3]) for k in range(0, len(icons), 3)] + ["word " + x for x in words] + \
           ["buffs " + " ".join(buffs[k:k + 3]) for k in range(0, len(buffs), 3)]


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 2
    expect_fail = "--expect-fail" in argv
    args = [a for a in argv[2:] if a != "--expect-fail"]
    rows, blinks = {}, []
    for i, a in enumerate(args):
        if a == "--row":
            r, _, toks = args[i + 1].partition(":")
            rows[int(r)] = [t for t in toks.split(",") if t]
        if a == "--blink":
            r, _, ic = args[i + 1].partition(":")
            blinks.append((int(r), int(ic)))
    cells, cell_x, marks, offs, ons, bad = {}, {}, [], set(), set(), []
    states = {}  # row -> [(tick, want)]: "atbstate <row> <tick> i:.. w:.. b:.." (the verified state's lists, on each change)
    for line in open(argv[1], errors="replace"):
        w = line.split()
        if not w:
            continue
        if w[0] == "atbrow" and len(w) >= 5:
            cell_x[int(w[1])] = (float(w[2]), float(w[4]))
        elif w[0] == "rowtext" and len(w) >= 5 and w[1] == "mark":
            marks.append((float(w[2]), float(w[4])))
        if w[0] == "atbstate" and len(w) == 6:
            lists = [p.split(":")[1:] for p in w[3:6]]
            states.setdefault(int(w[1]), []).append((int(w[2]), turns(*lists)))
            continue
        m = re.match(r"^atbcell (\d+) (\d+) (gauge|icons|word|buffs)(.*)$", line.rstrip("\n"))
        if not m:
            continue
        r, t, kind, rest = int(m.group(1)), int(m.group(2)), m.group(3), m.group(4).split()
        if kind == "gauge":
            what = "gauge"
        elif kind == "word":
            what = "word " + rest[0]
        else:
            ids = [int(x) for x in rest[:-3]]
            for x in ids:
                (offs if x < 0 else ons).add((r, abs(x)))
            what = kind + " " + " ".join(str(abs(x)) for x in ids)
            if float(rest[-3]) < 0 or float(rest[-2]) > float(rest[-1]):
                bad.append("row %d tick %d: marks outside the cell (%s)" % (r, t, " ".join(rest[-3:])))
        cells.setdefault(r, {}).setdefault(t, set()).add(what)
    if cell_x:
        x0 = min(x for x, _ in cell_x.values())
        x1 = max(x + n for x, n in cell_x.values())
        over = [m for m in marks if m[0] < x0 or m[0] + m[1] > x1]
        if over:
            bad.append("%d marks drawn outside the gauge cells (over the numbers), first at x %.0f (cells %.0f..%.0f)" % (len(over), over[0][0], x0, x1))
    else:
        bad.append("no atbrow line (FFD_ROW_LOG?)")
    for r, toks in sorted(rows.items()):
        need = turns([t[1:] for t in toks if t[0] == "i"], [t[1:] for t in toks if t[0] == "w"], [t[1:] for t in toks if t[0] == "b"])
        c, st = cells.get(r, {}), states.get(r, [])
        ticks = sorted(c)
        if len(ticks) < 150 or not st:
            bad.append("row %d: %d ticks drawn, %d state lines (too few)" % (r, len(ticks), len(st)))
            continue

        def state(t):
            k = max((i for i, (s_t, _) in enumerate(st) if s_t <= t), default=0)
            return k, st[k][1]
        for t in ticks:
            if len(c[t]) != 1:
                bad.append("row %d tick %d: two things in one tick %s" % (r, t, sorted(c[t])))
        segs = []
        for t in ticks:
            wv = next(iter(c[t]))
            if segs and segs[-1][0] == wv and t == segs[-1][2] + 1:
                segs[-1][2] = t
            else:
                segs.append([wv, t, t])
        seen = {s[0] for s in segs}
        for wv in need:
            if wv not in seen and len(need) > 1:
                bad.append("row %d: %s never shown (the cycle misses it)" % (r, wv))
        lengths = {}
        for k, (wv, a, b) in enumerate(segs):
            ka, want = state(a)
            kb, _ = state(b + 1)  # (a turn cut by a status gained / lost on the next tick is not steady)
            if wv not in want:
                bad.append("row %d tick %d: %s shown, not one of the state's turns %s" % (r, a, wv, want))
                continue
            steady = ka == kb  # (no status gained / lost during the turn)
            if k + 1 < len(segs) and steady and state(segs[k + 1][1])[0] == ka and segs[k + 1][0] != want[(want.index(wv) + 1) % len(want)]:
                bad.append("row %d tick %d: %s after %s, want %s" % (r, segs[k + 1][1], segs[k + 1][0], wv, want[(want.index(wv) + 1) % len(want)]))
            if k == 0 or k == len(segs) - 1 or not steady or len(want) == 1 or state(segs[k - 1][1])[0] != ka:
                continue  # (the run's first and last turns may be cut; a turn the state changed in or before: its length by the old lists)
            n = b - a + 1
            if wv == "gauge" and n != 60 or wv.split()[0] in ("icons", "buffs") and n != 36 or wv.startswith("word") and n < 36:
                bad.append("row %d tick %d: %s lasted %d ticks" % (r, a, wv, n))
            if wv.startswith("word") and lengths.setdefault(wv, n) != n:
                bad.append("row %d tick %d: %s lasted %d ticks, before %d" % (r, a, wv, n, lengths[wv]))
    for r, ic in blinks:
        if (r, ic) not in offs or (r, ic) not in ons:
            bad.append("row %d: mark %d does not blink (off %s, on %s)" % (r, ic, (r, ic) in offs, (r, ic) in ons))
    for b in bad[:12]:
        print("  " + b)
    print("check_t141: %d rows, %d marks drawn; %d wrong" % (len(rows), len(marks), len(bad)))
    if expect_fail:
        return 0 if bad else 1
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
