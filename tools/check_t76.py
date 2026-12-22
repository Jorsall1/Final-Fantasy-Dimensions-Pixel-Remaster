#!/usr/bin/env python3
"""check_t76.py LOG... -- PHASE2.md T76 / T101 (Milestone 181): the hand never leaves an open list or picker.

Input: game logs with FFD_MENU_PLACE=1 (game/menu_place_log.h: one picture of a field menu page per change, "place: P.S frame ...",
its "win" / "text" / "hand" lines). Every picture of a state where a list or a picker takes the keys must draw a hand, and the hand of
the list in its own window:
  0.0 the top page's commands, 0.1 its member pick (T101: a hand in the party window 0,0,192,167), 1.0 / 1.1 Job, 2.0 Ability,
  3.0 / 3.1 / 3.5 / 3.6 Item, 4.1 / 4.2 / 4.3 Magic, 5.1 Equipment's parts, 5.2 its item list (T76: a hand in the list window
  172,58,148,110), 7.0 the formation.
Places in the log are layout px (2 per i-mode px). --need P.S[,P.S]: those states must be in the logs (the replay reached them).
Exit 1 on any picture without its hand, or a needed state missing. Canaries (run_tests.sh block t76): FFD_T76_CANARY=1 (the Equipment
list's 9-row view) and FFD_T101_CANARY=1 (the verified Up / Down on the member pick) -> this check fails."""
import re
import sys

LIST = {"0.0", "0.1", "1.0", "1.1", "2.0", "3.0", "3.1", "3.5", "3.6", "4.1", "4.2", "4.3", "5.1", "5.2", "7.0"}
# i-mode px: the window the hand must point into (3.5 / 4.2: Item's / Magic's target in the party window, T101)
INSIDE = {"0.1": (0, 0, 192, 167), "3.5": (0, 0, 192, 167), "4.2": (0, 0, 192, 167), "5.2": (172, 58, 148, 110)}


def frames(path):
    out, cur = [], None
    for line in open(path, errors="replace"):
        m = re.match(r"^(?:\S+ )?place: (\S+) (.*)$", line.rstrip("\n"))
        if not m:
            continue
        tag, rest = m.groups()
        if rest.startswith("frame "):
            cur = (tag, [])
            out.append(cur)
        elif cur is not None and cur[0] == tag:
            cur[1].append(rest)
    return out


def main(argv):
    need = set()
    if "--need" in argv:
        i = argv.index("--need")
        need = set(argv[i + 1].split(","))
        del argv[i:i + 2]
    logs = argv[1:]
    if not logs:
        print(__doc__)
        return 2
    bad, seen, pics = [], set(), 0
    for path in logs:
        for tag, lines in frames(path):
            if tag not in LIST:
                continue
            pics += 1
            seen.add(tag)
            hands = [tuple(float(v) / 2 for v in l.split()[1:3]) for l in l_hands(lines)]
            if not hands:
                bad.append("%s %s picture %d: no hand" % (path.split("/")[-1], tag, pics))
                continue
            if tag in INSIDE:
                x, y, w, h = INSIDE[tag]
                # (the hand's top left stands 17 left of its row's text, 5 above: its tip inside the window)
                if not any(x <= hx + 17 < x + w and y <= hy + 5 < y + h for hx, hy in hands):
                    bad.append("%s %s picture %d: no hand in the window %s (hands %s)" % (path.split("/")[-1], tag, pics, INSIDE[tag], hands))
    for t in sorted(need - seen):
        bad.append("state %s not reached" % t)
    for b in bad[:12]:
        print("FAIL t76:", b)
    print("check_t76: %d pictures of open lists / pickers, %d states, %s" % (pics, len(seen), "FAILED (%d)" % len(bad) if bad else "ok"))
    return 1 if bad else 0


def l_hands(lines):
    return [l for l in lines if l.startswith("hand ")]


if __name__ == "__main__":
    sys.exit(main(sys.argv))
