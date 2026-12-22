#!/usr/bin/env python3
"""check_party8.py -- PHASE2.md T120 (Milestone 186): a party of 8 by the pad, from the logs of run_tests.sh block party8.

  check_party8.py top <log>    (run party8_top: new game, --party of 8, FFD_MENU_PLACE=1)
    the member pick walks all 8 (Down 0 -> 7, wrap 7 -> 0, Up 0 -> 7) and the party window's first shown row follows THE SCROLL RULE
    (PHASE2.md C3 (a): Down without a margin, Up keeps the row above the hand in view, the ends wrap to the other end's view) -- every
    "party window top T of N hand H up U down D" line against the rule's own top, the arrows shown exactly while members are hidden;
    Status opened on the eighth member; the Row with 8 members = the two-column page (its pictures: two windows of five rows), a bench
    member swapped in, A twice on a bench member changes its row (T127), a fighting member's row changed.
  check_party8.py item <log>   (run party8_item) the Potion used on the eighth member (Up from the first target).
  check_party8.py deck <log>   (run party8_deck: the airship deck 11:500, event 31 = Glaive's) the page's hand on the hero talked to, a swap.
  check_party8.py stand <log> [<lead>] [--swap]   (Milestone 187, T120 (3) / (9) / (10): the deck runs party8_deck_*) the members
    standing on a party-change map ("field: members standing [..] lead L", FieldScene::DeckLog) settle on every hero 0..7 except
    the control member -- the original's rule (CALL 32 hides the control member only; traced: emu_fieldtick 0 mismatches) -- with
    6, 7 or 8 in the table; <lead>: the control member at the end; --swap: a swap was made ("menu: change") and the deck followed it.
  check_party8.py load <log>   (run party8_load) the loaded party table = the swap and the row saved (Glaive first, back row) and the
    battle after it fights with them ("battle: party Glaive ... back row" first).
Exit 1 on any failure. Canaries (FFD_T120_CANARY): cap (the five-member cap back), noarrow, row6 (Row with 8 on the top page),
hand (the deck's hand on place 0), deck (the lead listed as standing) -> this check fails."""
import re
import sys


def lines(path):
    return [l.rstrip("\n") for l in open(path, errors="replace")]


def frames(ls, page):
    out, cur = [], None
    for l in ls:
        m = re.match(r"^place: (\S+) (.*)$", l)
        if not m:
            continue
        tag, rest = m.groups()
        if tag.split(".")[0] != page:
            continue
        if rest.startswith("frame "):
            cur = []
            out.append(cur)
        elif cur is not None:
            cur.append(rest)
    return out


def scroll_rule(ls, n, bad):
    """Every party window line with a hand: its top = the rule's, from the hand's moves; the arrows = members hidden."""
    top, was, seen = 0, -1, 0
    for l in ls:
        m = re.match(r"^menu: party window top (-?\d+) of (\d+) hand (-?\d+) up (\d) down (\d)$", l)
        if not m:
            continue
        t, total, hand, up, down = map(int, m.groups())
        if total != n:
            continue
        if hand >= 0 and hand != was:
            if was >= 0 and hand < was:
                top = min(top, hand - 1)
            else:
                top = max(top, hand - 4)
            top = min(top, hand)
            was = hand
        top = max(0, min(top, n - 5))
        seen += 1
        if t != top:
            bad.append("the window's top %d for the hand on %d (the scroll rule: %d)" % (t, hand, top))
            return
        if (up, down) != (int(top > 0), int(top + 5 < n)):
            bad.append("the arrows up %d down %d with top %d of %d (want %d %d)" % (up, down, top, n, top > 0, top + 5 < n))
            return
    if seen < 10:
        bad.append("only %d views of the party window" % seen)


def top(path):
    ls, bad = lines(path), []
    picks = {tuple(map(int, m.groups())) for m in (re.match(r"^menu: member pick (\d+) -> (\d+) \(slot \d+\)$", l) for l in ls) if m}
    for mv in [(4, 5), (5, 6), (6, 7), (7, 0), (0, 7)]:
        if mv not in picks:
            bad.append("no member pick %d -> %d (the hand walks all 8)" % mv)
    scroll_rule(ls, 8, bad)
    if not any(re.match(r"^menu: party window top 3 of 8 hand 7 up 1 down 0$", l) for l in ls):
        bad.append("the eighth member never shown at the window's bottom with the up arrow")
    if "menu: Status page: Glaive" not in ls:
        bad.append("Status not opened on the eighth member (Glaive)")
    if "menu: formation page (top page Row, two columns)" not in ls:
        bad.append("the Row with 8 members did not open the two-column page")
    fs = frames(ls, "7")
    if not fs:
        bad.append("no picture of the Row page")
    for fl in fs:
        wins = sorted(l for l in fl if l.startswith("win "))
        if wins != ["win 0 0 318 384", "win 322 0 318 384"]:
            bad.append("the Row page's windows %s (want the two columns)" % wins)
            break
    if not any(re.match(r"^menu: change \S+ <-> Alba$", l) or re.match(r"^menu: change Alba <-> \S+$", l) for l in ls):
        bad.append("the bench member (Alba, place 5) not swapped in")
    # (T127, Milestone 192: the bench's row changes as the original's -- T120 (8)'s lock deleted)
    if any("row of the bench place" in l for l in ls):
        bad.append("A twice on a bench member refused (T120 (8)'s lock is deleted: T127)")
    if not any(re.match(r"^menu: Sol -> (?:back|front) row$", l) for l in ls):
        bad.append("the bench member's (Sol at place 5) row did not change")
    rows = [m.group(1) for m in (re.match(r"^menu: (\S+) -> (?:back|front) row$", l) for l in ls) if m]
    if not rows:
        bad.append("no fighting member's row changed")
    return bad


def item(path):
    ls, bad = lines(path), []
    if "menu: target pick 0 -> 7 (slot 7)" not in ls:
        bad.append("Up on the first target did not go to the eighth member")
    if not any(re.match(r"^menu: used Potion on Glaive \(HP", l) for l in ls):
        bad.append("the Potion not used on the eighth member (Glaive)")
    return bad


def deck(path):
    ls, bad = lines(path), []
    if "menu: formation page (event)" not in ls:
        bad.append("the deck's party page not opened")
    if "menu: formation hand on Glaive (place 7)" not in ls:
        bad.append("the page's hand not on the hero talked to (Glaive, place 7)")
    if "menu: formation first drawn with the hand on place 7" not in ls:  # (user 2026-12-22: never on the first member, then a jump)
        bad.append("the page's first picture without the hand on the hero talked to (place 7)")
    if not any(re.match(r"^menu: change \S+ <-> Glaive$", l) or re.match(r"^menu: change Glaive <-> \S+$", l) for l in ls):
        bad.append("the hero talked to not swapped in")
    return bad


def stand(path, lead=None, swap=False):
    ls, bad = lines(path), []
    got = [re.match(r"^field: members standing \[([\d ]*)\] lead (-?\d+)$", l) for l in ls]
    got = [(sorted(int(x) for x in m[1].split()), int(m[2])) for m in got if m]
    if not got:
        return ["no \"field: members standing\" line (not on a party-change map?)"]
    ids, at = got[-1]
    if at < 0 or at > 7:
        bad.append("the control member %d is not a hero" % at)
    if ids != [k for k in range(8) if k != at]:
        bad.append("standing %s with lead %d; the original's rule wants every hero but the lead %s" % (ids, at, [k for k in range(8) if k != at]))
    if lead is not None and at != lead:
        bad.append("the lead at the end is %d, wanted %d" % (at, lead))
    if swap:
        if not any(l.startswith("menu: change ") for l in ls):
            bad.append("no swap made")
        if len({a for _, a in got}) < 2:
            bad.append("the deck never followed the swap (one lead in every line)")
    return bad


def load(path):
    ls, bad = lines(path), []
    if "field: loaded party 7b 1 2 3 4 5 6 0" not in ls:
        bad.append("the loaded party is not the one saved (Glaive first in the back row, Sol at place 7): %s" %
                   next((l for l in ls if l.startswith("field: loaded party")), "none"))
    party = [l for l in ls if l.startswith("battle: party ")]
    if not party or not party[0].startswith("battle: party Glaive ") or ", back row," not in party[0]:
        bad.append("the battle's first fighter is not Glaive in the back row: %s" % (party[0][:60] if party else "no battle"))
    if any(l.startswith("battle: party Sol ") for l in party[:5]):
        bad.append("Sol (benched) fights")
    return bad


def main(argv):
    if len(argv) < 3 or argv[1] not in ("top", "item", "deck", "stand", "load"):
        print(__doc__)
        return 2
    if argv[1] == "stand":
        rest = [a for a in argv[3:] if a != "--swap"]
        bad = stand(argv[2], int(rest[0]) if rest else None, "--swap" in argv)
    else:
        bad = {"top": top, "item": item, "deck": deck, "load": load}[argv[1]](argv[2])
    for b in bad[:10]:
        print("FAIL", b)
    print("check_party8 %s: %s" % (argv[1], "FAILED (%d)" % len(bad) if bad else "ok"))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
