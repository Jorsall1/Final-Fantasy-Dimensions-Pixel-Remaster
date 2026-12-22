#!/usr/bin/env python3
"""check_pages.py LOG... -- the field menu's pages in THE T26 STYLE (PHASE2.md section 3; Milestone 152, B2: Job, Ability, Item, Magic/Skills,
Equipment, Status, the formation; game/field_menu_t26.cpp) from FFD_MENU_PLACE=1 runs (game/menu_place_log.h). Places in i-mode pixels (x 2 =
the log's layout pixels, from the page's origin). Every picture of pages 1..7 in the logs:
  windows   exactly the page's windows (WINDOWS below: one window per kind of content), on whole i-mode pixels, inside 320 x 192, none over
            another (never a box inside a box)
  chosen    a chosen row's yellow F8F800 text has its black copy 1 i-mode px right / down and the hand 5 above it, 17 left of the row's start
            (the text, or the icons before it: up to 3 x 9 px); a picture has at most one chosen row, but for the party as the target of
            "all" (every member's name)
  portraits every portrait at 1:1 (scale 1), its centre 18 (23 in the back row) from its window's left
Exit 1 on any failure or no picture. Canaries (run_tests.sh block imode_look): FFD_T26_CANARY=yellow (no yellow) / pagemove (the Magic page's
spells window 1 i-mode px right) -> this check fails."""
import re
import sys

# (Milestone 156, TEXT ROOM AND ONE FONT: the places of game/field_menu_t26.cpp's head comment)
PARTY = [(0, 0, 192, 167), (194, 0, 126, 192)]
TOP = [(0, 0, 192, 167), (194, 0, 126, 131), (194, 133, 126, 59), (0, 169, 95, 23), (97, 169, 95, 23)]  # the top page (T26, T48, T88)  # an item's / a spell's target: the top page's party window + what is used
WINDOWS = {  # page -> sub -> the windows (a list of the sets allowed)
    # (Job: the info window as tall as its lines, the preview under it to the bottom)
    "1": lambda sub: [[(0, 0, 320, 44), (0, 46, 140, 146), (142, 46, 178, 35), (142, 83, 178, 109)]] if sub == 0 else
                     [[(0, 0, 320, 44), (0, 46, 140, 146), (142, 46, 178, h), (142, 48 + h, 178, 144 - h)] for h in range(20, 125)] +
                     # (T97 (a) / C2, M190: a job change's preview -- sub 2, no job rows in the verified view -- draws no list window)
                     ([[(0, 0, 320, 44), (142, 46, 178, h), (142, 48 + h, 178, 144 - h)] for h in range(20, 125)] if sub == 2 else []),
    "2": lambda sub: [[(0, 0, 320, 33), (0, 35, 158, 108), (160, 35, 160, 108), (0, 145, 320, 47)]],
    # (T103, M181: Use / Discard / Organize 90 wide, the bag down to the bottom margin, no Back button)
    "3": lambda sub: [PARTY] if sub in (5, 10) else [[(0, 0, 90, h), (92, 0, 228, h), (0, h + 2, 320, 190 - h)]
                                                    for h in ((55,) if sub == 6 else (47,))],
    "4": lambda sub: [PARTY] if sub >= 2 else [[(0, 0, 320, 33), (0, 35, 320, 108), (0, 145, 187, 47), (189, 145, 131, 47)],
                                                [(0, 0, 320, 33), (0, 35, 320, 108), (0, 145, 320, 47)]],
    "5": lambda sub: [[(0, 0, 320, 56), (0, 58, 170, 110), (172, 58, 148, 110), (0, 170, 320, 22)]],
    # (T106, M181: no key-hint box -- the first page's Equip OK box 23 tall, the second page's windows to the bottom margin)
    # (T97 (a), M190: the Equip OK box only for more than 8 icons -- else the first page = the second page's windows, no empty box)
    "6": lambda sub: [[(0, 0, 320, 33), (0, 35, 158, 132), (160, 35, 160, 132), (0, 169, 320, 23)],
                      [(0, 0, 320, 33), (0, 35, 158, 157), (160, 35, 160, 157)]],
    # (T98, M183: the top page's Row is drawn ON the top page; T116 / T75's ALSO, M183: an event's PARTY_EDIT = two windows of five rows
    #  down to the bottom, no help box)
    "7": lambda sub: [TOP, [(0, 0, 159, 192), (161, 0, 159, 192)]],
}


def frames(path):
    cur, out = None, []
    for line in open(path, errors="replace"):
        m = re.match(r"^(?:\S+ )?place: (\S+) (.*)$", line.rstrip("\n"))
        if not m or m.group(1).split(".")[0] not in WINDOWS:
            continue
        tag, rest = m.groups()
        if rest.startswith("frame "):
            cur = (tag, [])
            out.append(cur)
        elif cur is not None and cur[0] == tag:
            cur[1].append(rest)
    return out


def check(paths):
    bad, pics, seen = [], 0, set()
    for path in paths:
        for tag, lines in frames(path):
            pics += 1
            page, sub = tag.split(".")[0], int(tag.split(".")[1])
            seen.add(tag)
            where = "%s %s picture %d" % (path.split("/")[-1], tag, pics)
            wins, texts, hands, pictures = [], [], [], []
            for l in lines:
                p = l.split(" ")
                if p[0] == "win":
                    v = [float(x) / 2 for x in p[1:5]]
                    if any(x != int(x) for x in v):
                        bad.append("%s: the window %s is not on whole i-mode pixels" % (where, v))
                    wins.append(tuple(int(round(x)) for x in v))
                elif p[0] == "text":
                    body = l.split(" ", 5)[5].rsplit(" @ ", 1)[0]
                    texts.append((float(p[1]) / 2, float(p[2]) / 2, p[3], body))
                elif p[0] == "hand":
                    hands.append((float(p[1]) / 2, float(p[2]) / 2))
                elif p[0] == "pic":
                    pictures.append((float(p[2]) / 2, float(p[3]) / 2, float(p[4])))
            ws = set(wins)
            if len(ws) != len(wins) or not any(ws == set(want) for want in WINDOWS[page](sub)):
                bad.append("%s: windows %s (want one of %s)" % (where, sorted(wins), [sorted(w) for w in WINDOWS[page](sub)]))
            for i, a in enumerate(wins):
                if a[0] < 0 or a[1] < 0 or a[0] + a[2] > 320 or a[1] + a[3] > 192:
                    bad.append("%s: the window %s leaves the screen" % (where, a))
                for b in wins[i + 1:]:
                    if a[0] < b[0] + b[2] and b[0] < a[0] + a[2] and a[1] < b[1] + b[3] and b[1] < a[1] + a[3]:
                        bad.append("%s: the windows %s and %s lie over each other" % (where, a, b))
            yellow = [t for t in texts if t[2] == "F8F800"]
            blacks = [t for t in texts if t[2] == "000000"]
            for y in yellow:
                if not any(b[3] == y[3] and abs(b[0] - y[0] - 1) < 0.6 and abs(b[1] - y[1] - 1) < 0.6 for b in blacks):
                    bad.append("%s: the yellow '%s' without its black copy 1 i-mode px right / down" % (where, y[3]))
                tx, ty = y[0] + 1, y[1] + 1
                if not any(abs(h[1] - (ty - 5)) < 0.6 and tx - 17 - 27.5 <= h[0] <= tx - 16.5 for h in hands):
                    bad.append("%s: no hand 5 above, 17 left of the chosen '%s' (hands %s)" % (where, y[3], hands))
            for b in blacks:
                if not any(y[3] == b[3] and abs(b[0] - y[0] - 1) < 0.6 for y in yellow):
                    bad.append("%s: the chosen row '%s' without its yellow" % (where, b[3]))
            if len(yellow) > 1 and not all(abs(y[0] + 1 - 38) < 0.6 for y in yellow):
                bad.append("%s: %d chosen rows (one, or every member as the target of all)" % (where, len(yellow)))
            for cx, cy, sc in pictures:
                if sc != 1.0 or (cx % 161 if page == "7" else cx) not in (18, 23):
                    bad.append("%s: a portrait at (%g, %g) scale %g (want its centre 18 | 23 from its window, scale 1)" % (where, cx, cy, sc))
    for b in bad[:14]:
        print("FAIL", b)
    print("check_pages: %d pictures of pages %s: %s" % (pics, " ".join(sorted(seen)), "FAILED (%d)" % len(bad) if bad else "ok"))
    return 1 if bad or pics == 0 else 0


if __name__ == "__main__":
    sys.exit(check(sys.argv[1:]))
