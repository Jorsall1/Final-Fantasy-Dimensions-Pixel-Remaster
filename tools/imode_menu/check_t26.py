#!/usr/bin/env python3
"""check_t26.py LOG... -- the field menu's top page in THE T26 STYLE (PHASE2.md T26, Milestone 151) from FFD_MENU_PLACE=1 runs
(game/menu_place_log.h; game/field_menu.cpp FieldMenu::DrawTop). The places are PHASE2.md T26's, in i-mode pixels (x 2 = the log's layout
pixels, relative to the page's origin); every picture of the top page (MenuClass +0x10 = 0 / 9 / 10) in the logs is checked:
  (Milestone 156: the places of TEXT ROOM AND ONE FONT, PHASE2.md section 3 -- 6 free i-mode px inside the frames, lines 11 apart)
  windows   exactly the five: party 0,0,192,167; commands 194,0,126,131; the place window 194,133,126,59 (T48, Milestone 169; was Time /
            Gil 194,133,126,34); Change 0,169,90,23; Back 92,169,90,23 (T48: was 230,169)
  party     member i's row top y0 = 2 + 31 i: name (38, y0+5), job (104, y0+5), LV (38, y0+16) and the level right-aligned at 78; HP / MP
            labels (104, y0+16 / y0+25), the current right-aligned at 151, "/" at 152, the maximum from 158 (T60, Milestone 169: even
            gaps after the longest name and the label, the "/" straight between the values; were 94 / 149 / 151 / right-aligned at 181);
            a grey line (3, y0+2)-(188, y0+2) between members; the portrait's centre (18 or 23 in the back row, y0 + 16) at scale 1
  commands  ten rows at x 214, y = 7 + 12 k; Change (30,176), Back (133,176) (T88, M179: the row as wide as the party window, two 95-px buttons 2 apart, labels centred)
  place     (T48, the main page: sub mode 0) the place's name in 1..2 lines, Time, Gil at x 203, 11 apart, the first at 139 + (36 - 11 (n-1)) // 2
            (n lines), Time / Gil's values right-aligned at 310; with --want-place at least one name line (a map with a name: run_tests.sh
            runs Lux and the Northern Cave's two-line name; FFD_T26_CANARY=noplace: none -> fails)
  chosen    exactly one chosen row per picture: its text in black at (x, y), the same text in yellow F8F800 at (x-1, y-1), the hand at
            (x-17, y-5); both, always (on the command, on Change / Back, or on the member's name while a member is picked)
Exit 1 on any failure. Canaries (run_tests.sh block imode_look): FFD_T26_CANARY= move / scale / yellow / noplace (T48) -> this check fails."""
import re
import sys

WINS = {(0, 0, 192, 167), (194, 0, 126, 131), (194, 133, 126, 59), (0, 169, 95, 23), (97, 169, 95, 23)}
TOP = {"0", "9", "10"}


def tw(s):  # the pixel font's width in i-mode pixels (cells 6 wide, no trailing column): render/bitmap_font.cpp
    return len(s) * 6 - 1 if s else 0


def check(paths):
    want_place = "--want-place" in paths
    paths = [p for p in paths if p != "--want-place"]
    bad, pics = [], 0
    for path in paths:
        cur = None
        frames = []
        for line in open(path, errors="replace"):
            m = re.match(r"^(?:\S+ )?place: (\S+) (.*)$", line.rstrip("\n"))
            if not m or m.group(1).split(".")[0] not in TOP:
                continue
            tag, rest = m.groups()
            if rest.startswith("frame "):
                cur = (tag, [])
                frames.append(cur)
            elif cur is not None and cur[0] == tag:
                cur[1].append(rest)
        for tag, lines in frames:
            pics += 1
            where = "%s %s picture %d" % (path.split("/")[-1], tag, pics)
            wins, texts, hands, lns, pictures = set(), [], [], [], []
            for l in lines:
                p = l.split(" ")
                if p[0] == "win":
                    wins.add(tuple(round(float(v) / 2) for v in p[1:5]))
                elif p[0] == "text":
                    body = l.split(" ", 5)[5].rsplit(" @ ", 1)[0]
                    texts.append((float(p[1]) / 2, float(p[2]) / 2, p[3], body))
                elif p[0] == "hand":
                    hands.append((float(p[1]) / 2, float(p[2]) / 2))
                elif p[0] == "line":
                    lns.append(tuple(float(v) / 2 for v in p[1:5]))
                elif p[0] == "pic":
                    pictures.append((int(p[1]), float(p[2]) / 2, float(p[3]) / 2, float(p[4])))
            # (T129, Milestone 192: the member pick keeps the place window with the top page's texts -- M190's T97 (a) hid it)
            want = WINS
            if wins != want:
                bad.append("%s: windows %s (want %s)" % (where, sorted(wins), sorted(want)))
            plain = [t for t in texts if t[2] != "000000" and t[2] != "F8F800"]
            yellow = [t for t in texts if t[2] == "F8F800"]
            blacks = [t for t in texts if t[2] == "000000"]
            at = {(t[0], t[1]): t for t in plain + blacks}

            def has(x, y, body=None, right=False):
                for t in plain + blacks:
                    tx = t[0] + tw(t[3]) if right else t[0]
                    if abs(tx - x) < 0.6 and abs(t[1] - y) < 0.6 and (body is None or t[3] == body):
                        return True
                return False
            # the chosen row
            if len(yellow) != 1:
                bad.append("%s: %d yellow texts (one chosen row, always)" % (where, len(yellow)))
            for y in yellow:
                if not any(b[3] == y[3] and abs(b[0] - y[0] - 1) < 0.6 and abs(b[1] - y[1] - 1) < 0.6 for b in blacks):
                    bad.append("%s: the yellow '%s' without its black copy 1 i-mode px right / down" % (where, y[3]))
                if not any(abs(h[0] - (y[0] + 1 - 17)) < 0.6 and abs(h[1] - (y[1] + 1 - 5)) < 0.6 for h in hands):
                    bad.append("%s: no hand at (x-17, y-5) of the chosen '%s' (hands %s)" % (where, y[3], hands))
            if blacks and not yellow:
                bad.append("%s: the chosen row '%s' without its yellow" % (where, blacks[0][3]))
            # commands, Time / Gil, Change / Back
            for k in range(10):
                if not has(214, 7 + 12 * k):
                    bad.append("%s: no command at (214, %d)" % (where, 7 + 12 * k))
            # (the place / Time / Gil: what the verified view gives; its member pick, sub mode 1, names none)
            for x, y in ((30, 176), (133, 176)):
                if not has(x, y):
                    bad.append("%s: no text at (%d, %d)" % (where, x, y))
            if tag.endswith(".0"):
                col = sorted(t[1] for t in plain if abs(t[0] - 203) < 0.6)
                n = len(col)
                if n < (3 if want_place else 2) or n > 4:
                    bad.append("%s: %d lines in the place window (want the name's 1..2, Time, Gil)" % (where, n))
                else:
                    first = 139 + (36 - 11 * (n - 1)) // 2
                    if col != [first + 11 * k for k in range(n)]:
                        bad.append("%s: the place window's lines at %s (want %s)" % (where, col, [first + 11 * k for k in range(n)]))
                    for y in col[-2:]:
                        if not has(310, y, right=True):
                            bad.append("%s: no value right-aligned at 310, y %d" % (where, y))
            # the party
            rows = len(pictures)
            for i in range(rows):
                y0 = 2 + 31 * i
                for x, y, r in ((38, y0 + 5, False), (104, y0 + 5, False), (38, y0 + 16, False), (78, y0 + 16, True), (104, y0 + 16, False),
                                (151, y0 + 16, True), (152, y0 + 16, False), (158, y0 + 16, False), (104, y0 + 25, False), (151, y0 + 25, True),
                                (152, y0 + 25, False), (158, y0 + 25, False)):
                    if not has(x, y, right=r):
                        bad.append("%s: member %d: no text %s at (%d, %d)" % (where, i, "right-aligned" if r else "", x, y))
                if i and (3, y0 + 2, 188, y0 + 2) not in lns:
                    bad.append("%s: no grey line above member %d" % (where, i))
                img, cx, cy, sc = pictures[i]
                if sc != 1.0 or cy != y0 + 16 or cx not in (18, 23):
                    bad.append("%s: member %d's portrait at (%g, %g) scale %g (want (18 | 23, %d) at 1)" % (where, i, cx, cy, sc, y0 + 16))
            if rows == 0:
                bad.append("%s: no member's portrait" % where)
    for b in bad[:14]:
        print("FAIL", b)
    print("check_t26: %d pictures of the top page: %s" % (pics, "FAILED (%d)" % len(bad) if bad else "ok"))
    return 1 if bad or pics == 0 else 0


if __name__ == "__main__":
    sys.exit(check(sys.argv[1:]))
