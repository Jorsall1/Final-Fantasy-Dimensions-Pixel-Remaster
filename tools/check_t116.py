#!/usr/bin/env python3
"""T98 / T100 / T116 + T75's ALSO (Milestone 183, PHASE2.md): the top page's pad and the formation, from a run's log (FFD_MENU_PLACE=1).

  check_t116.py top <log>    the top page (tools/run_tests.sh block t116's run t116_top):
    T100  the hand's moves ("menu: top hand A -> B"): Left from a command -> Back (11), Left -> Change (10), Right -> Back, Right -> the command
          it left; Down on Save (9) -> Job (0), Up on Job -> Save; the Change confirmed on its button ("top pick 10").
    T98   the Row command draws NO page of its own: every picture of page 7 opened from the top page is the top page (its command window
          194,0,126,131); after "menu: <name> -> back row" that member's portrait stands 5 i-mode px right of where it stood (the original's
          back-row picture, DrawMainMenu's); the swap through the hand ("menu: change A <-> B").
  check_t116.py event <log>  an event's PARTY_EDIT (run t116_event): "formation page (event)"; Right from place 0 -> the reserve's place 5;
          a swap with an empty right place; Down / Right / Left moves; a second member to the right is moved too (T120, Milestone 186:
          the bench limit deleted -- no "refused", two swaps); its pictures: two windows of 5 rows down to the bottom, no third (help) window.
Exit 1 on any failure (the canaries: FFD_T100_CANARY=left / wrap, FFD_T98_CANARY=page / row, FFD_T116_CANARY=skip)."""
import re
import sys


def lines(path):
    return [l.rstrip("\n") for l in open(path, errors="replace")]


def frames(ls, page):
    """(index in the log, the frame's lines) of every place-log picture of `page` (e.g. "7")."""
    out, cur = [], None
    for i, l in enumerate(ls):
        m = re.match(r"^place: (\S+) (.*)$", l)
        if not m:
            continue
        tag, rest = m.groups()
        if tag.split(".")[0] != page:
            continue
        if rest.startswith("frame "):
            cur = (i, [])
            out.append(cur)
        elif cur is not None:
            cur[1].append(rest)
    return out


def top(path):
    ls, bad = lines(path), []
    moves = [tuple(map(int, m.groups())) for m in (re.match(r"^menu: top hand (\d+) -> (\d+)$", l) for l in ls) if m]
    want = [(6, 11), (11, 10), (10, 11), (11, 6), (9, 0), (0, 9)]
    k = 0
    for mv in moves:
        if k < len(want) and mv == want[k]:
            k += 1
    if k < len(want):
        bad.append("T100: the hand's moves %s lack %s (in order)" % (moves, want[k]))
    if "menu: top pick 10" not in ls:
        bad.append("T100: Change not confirmed on its button")
    if "menu: formation page (top page Row)" not in ls:
        bad.append("T98: the Row command did not reach the formation from the top page")
    fs = frames(ls, "7")
    if not fs:
        bad.append("T98: no picture of the Row")
    for i, fl in fs:
        if "win 388 0 252 262" not in fl:
            bad.append("T98: a picture of the Row (log line %d) is not the top page (no command window)" % (i + 1))
            break
    row = [(i, m.group(1)) for i, m in ((i, re.match(r"^menu: (\S+) -> back row$", l)) for i, l in enumerate(ls)) if m]
    if not row:
        bad.append("T98: no row change")
    else:
        at, name = row[0]
        # the member's picture: the "pic" line before its name's text in a frame
        def pic_x(fl):
            last = None
            for l in fl:
                p = l.split(" ")
                if p[0] == "pic":
                    last = float(p[2]) / 2
                elif p[0] == "text" and l.split(" ", 5)[5].rsplit(" @ ", 1)[0] == name and last is not None:
                    return last
            return None
        before = [pic_x(fl) for i, fl in fs if i < at and pic_x(fl) is not None]
        after = [pic_x(fl) for i, fl in fs if i > at and pic_x(fl) is not None]
        if not before or not after or after[0] - before[-1] != 5:
            bad.append("T98: %s's picture not 5 i-mode px right after the change to the back row (before %s, after %s)"
                       % (name, before[-1:] or None, after[:1] or None))
    if not any(re.match(r"^menu: change \S+ <-> \S+$", l) for l in ls):
        bad.append("T98: no swap through the hand")
    return bad


def event(path):
    ls, bad = lines(path), []
    if "menu: formation page (event)" not in ls:
        bad.append("T116: the event's formation page not opened")
    moves = [tuple(map(int, m.groups())) for m in (re.match(r"^menu: formation hand (\d+) -> (\d+)$", l) for l in ls) if m]
    for mv in [(0, 5), (5, 0), (0, 1), (1, 2), (2, 7)]:
        if mv not in moves:
            bad.append("T116: no hand move %d -> %d (moves %s)" % (mv + (moves,)))
    if not any(re.match(r"^menu: change Sol <-> -$", l) for l in ls):
        bad.append("T116: Sol not moved to the empty reserve place")
    if any(re.match(r"^menu: formation move \d+ <-> \d+ refused", l) for l in ls):
        bad.append("T120: a move refused (the bench limit is deleted)")
    if sum(1 for l in ls if re.match(r"^menu: change ", l)) != 2:
        bad.append("T120: the second member to the right not moved (%d swaps, want 2)" % sum(1 for l in ls if re.match(r"^menu: change ", l)))
    fs = frames(ls, "7")
    if not fs:
        bad.append("T116: no picture of the page")
    for i, fl in fs:
        wins = sorted(l for l in fl if l.startswith("win "))
        if wins != ["win 0 0 318 384", "win 322 0 318 384"]:
            bad.append("T116: the page's windows %s (want two of 5 rows to the bottom, no help box)" % wins)
            break
        if sum(1 for l in fl if l.startswith("line ")) != 8:
            bad.append("T116: %d row lines (want 4 per column: 5 rows each)" % sum(1 for l in fl if l.startswith("line ")))
            break
    return bad


def main(argv):
    if len(argv) != 3 or argv[1] not in ("top", "event"):
        print(__doc__)
        return 2
    bad = (top if argv[1] == "top" else event)(argv[2])
    for b in bad[:10]:
        print("FAIL", b)
    print("check_t116 %s: %s" % (argv[1], "FAILED (%d)" % len(bad) if bad else "ok"))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
