#!/usr/bin/env python3
"""check_place.py -- the menu pages with their i-mode look (PHASE2.md STEP 3; section 3 "LAYOUT STAYS, LOOK CHANGES" and "ROOM BETWEEN THE TEXTS").
Input: game logs with FFD_MENU_PLACE=1 (game/menu_place_log.h).

  check_place.py compare BEFORE AFTER... [--pages 0,6]  the places (windows, texts, hands) of the pages are the same before and after their new
                                                     look, but for the moves listed in place_moved.txt (a text that would run over a frame);
                                                     BEFORE: the same replay's places from the old look (place_before_<replay>.txt, M138)
  check_place.py look LOG... [--pages 0,6]           the i-mode look: every text plain (no shadow), its colour one the i-mode code draws with
                                                     (colors.py), inside a window's inside (not over its 3-line frame), and at least one
                                                     i-mode letter (6 i-mode pixels = 12) from the next text on its line
  --canary-move: one window moved by 2 in AFTER (compare must fail); --canary-room: the texts 20 pixels closer (look must fail; M151: was 4, M169: was 10 -- T60 spread the rows, the nearest texts on menu_view's pages are now 30 apart)
Pages: MenuClass +0x10 (0 / 9 / 10 the top page, 6 Status). A log line's file can be prefixed ("<name> place: ...")."""
import os, re, sys

sys.path[:0] = [os.path.dirname(os.path.abspath(__file__))]
HERE = os.path.dirname(os.path.abspath(__file__))
TOP = {"0", "9", "10"}
T26 = TOP | {"1", "2", "3", "4", "5", "6", "7"}  # (M152: the pages redrawn in THE T26 STYLE: the port font's shadow, the chosen row's yellow)
ROOM = 12          # 6 i-mode pixels: one letter (ROOM BETWEEN THE TEXTS)
DESCENDERS = "gjpqy,;"  # the pixel font's glyphs with 2 rows below the 7 (render/bitmap_font.cpp kDescenders; cell 6 x 10)


def frames(paths, pages):
    """[(name, page tag, origin, [lines])]: each picture of a page as drawn together."""
    out = []
    for path in paths:
        name = os.path.basename(path)
        cur = {}
        for line in open(path, errors="replace"):
            m = re.match(r"^(?:(\S+) )?place: (\S+) (.*)$", line.rstrip("\n"))
            if not m:
                continue
            run, tag, rest = m.groups()
            run = run or name
            tag_key = run + " " + tag
            if tag.split(".")[0] not in pages:
                continue
            if rest.startswith("frame "):
                p = rest.split()
                cur[tag_key] = (run, tag, (float(p[2]), float(p[3])), [])
                out.append(cur[tag_key])
            elif tag_key in cur:
                cur[tag_key][3].append(rest)
            else:  # (a log of the old format: no frames)
                cur[tag_key] = (run, tag, (0.0, 0.0), [rest])
                out.append(cur[tag_key])
    return out


def key(rest):
    """The place of a line without its look: 'text x y <text>' / 'win x y w h' / 'hand x y'."""
    p = rest.split(" ")
    if p[0] == "text":
        body = " ".join(p[5:])
        body = body.rsplit(" @ ", 1)[0]
        return f"text {p[1]} {p[2]} {body}"
    return rest


def rules():
    """place_moved.txt as [(pages, kind, match, to, step, count, line)]."""
    out = []
    path = os.path.join(HERE, "place_moved.txt")
    for line in open(path) if os.path.exists(path) else []:
        line = line.split("#", 1)[0].strip()
        if "=>" not in line:
            continue
        a, b = (x.split() for x in line.split("=>"))
        step, count = 0, 1
        if "every" in b:
            i = b.index("every"); step, count = int(b[i + 1]), int(b[i + 2]); b = b[:i]
        out.append((set(a[0].split(",")), a[1], [float(x) for x in a[2:]], [float(x) for x in b], step, count, line))
    return out


def apply_rules(page, k, rs, used):
    """The place k (a key) after the listed moves."""
    p = k.split(" ")
    for pages, kind, m, to, step, count, line in rs:
        if page not in pages or p[0] != kind:
            continue
        for n in range(count):
            off = step * n
            if kind == "text":
                x, y = float(p[1]), float(p[2])
                if m[0] <= x <= m[1] and m[2] + off <= y <= m[3] + off:
                    used.add(line)
                    return f"text {x + to[0]:g} {y + to[1]:g} " + " ".join(p[3:])
            elif kind == "win":
                v = [float(x) for x in p[1:5]]
                if v == [m[0], m[1] + off, m[2], m[3]]:
                    used.add(line)
                    return f"win {to[0]:g} {to[1] + off:g} {to[2]:g} {to[3]:g}"
    return k


def compare(pairs, pages, canary):
    """pairs: [(BEFORE, AFTER)], each the logs of one replay; every listed move must be used by one of them."""
    rs = rules()
    used = set()
    ok = True
    for before, after in pairs:
        ok &= compare_one([before], [after], pages, canary, rs, used)
    unused = [r[6] for r in rs if r[6] not in used]
    for x in unused:
        print("FAIL place: place_moved.txt line matches nothing:", x)
    return ok and not unused


def compare_one(before, after, pages, canary, rs, used):
    def keys(fr, expect):
        s = set()
        moved_one = False
        for name, tag, _, lines in fr:
            page = tag.split(".")[0]
            for l in lines:
                k = key(l)
                if expect:
                    k = apply_rules(page, k, rs, used)
                elif canary and k.startswith("win ") and not moved_one:  # (after: one window 2 to the right)
                    p = k.split()
                    k = f"win {float(p[1]) + 2:g} {p[2]} {p[3]} {p[4]}"
                    moved_one = True
                s.add((tag, k))  # (one run's places: BEFORE and AFTER are logs of the same replay)
        return s

    b, a = keys(frames(before, pages), True), keys(frames(after, pages), False)
    gone, new = sorted(b - a), sorted(a - b)
    for x in gone[:12]:
        print("FAIL place: expected, not drawn:", *x)
    for x in new[:12]:
        print("FAIL place: drawn, not expected:", *x)
    print(f"check_place compare {os.path.basename(after[0])}: {len(b)} places expected (before + the listed moves), {len(a)} drawn; "
          f"{len(gone)} missing, {len(new)} new")
    return not gone and not new


def snap_box(x, y, w, h, ox, oy):
    """The window's i-mode box (game/imode_window.cpp DrawBox: edges to the nearest i-mode pixel), relative to the page's origin."""
    def rnd(v):  # (std::lround: halves away from zero)
        return int(v + 0.5) if v >= 0 else -int(-v + 0.5)
    ix, iy = rnd((x + ox) / 2), rnd((y + oy) / 2)
    iw, ih = rnd((x + ox + w) / 2) - ix, rnd((y + oy + h) / 2) - iy
    return 2 * ix - ox, 2 * iy - oy, 2 * iw, 2 * ih


def look(paths, pages, canary):
    from colors import colors
    ok_colors = {c & 0xffffff for c in colors()}
    bad = []
    texts_seen = 0
    for name, tag, (ox, oy), lines in frames(paths, pages):
        wins, texts = [], []
        for l in lines:
            p = l.split(" ")
            if p[0] == "win":
                wins.append(snap_box(*map(float, p[1:5]), ox, oy))
            elif p[0] == "text" and " @ " in l:
                body, at = l.split(" ", 5)[5].rsplit(" @ ", 1)
                dx, dy, dw, k = map(float, at.split())
                texts.append((body, p[3], p[4], dx, dy, dw, (9 if any(c in DESCENDERS for c in body) else 7) * k))
        for body, col, sh, dx, dy, dw, dh in texts:
            texts_seen += 1
            where = f"{name} {tag} '{body}' at {dx:g},{dy:g}"
            if sh != "p" and tag.split(".")[0] not in T26:  # (T26, M151: the top page's texts have the port font's 1-px black shadow)
                bad.append(f"{where}: drawn with a shadow (i-mode draws none)")
            if int(col, 16) not in ok_colors and not (col == "F8F800" and tag.split(".")[0] in T26):  # (T26: class c's choosing yellow)
                bad.append(f"{where}: colour {col} is none of the i-mode code's")
            inside = False
            for bx, by, bw, bh in wins:
                ix0, iy0, ix1, iy1 = bx + 6, by + 6, bx + bw - 6, by + bh - 6  # the inside: within the 3-line frame
                over_box = dx < bx + bw and dx + dw > bx and dy < by + bh and dy + dh > by
                in_inside = dx >= ix0 and dx + dw <= ix1 and dy >= iy0 and dy + dh <= iy1
                # (a text over a window lies wholly in its inside)
                if over_box and not in_inside:
                    bad.append(f"{where} (w {dw:g}, h {dh:g}): runs over the frame of the window {bx:g},{by:g} {bw:g}x{bh:g}")
                inside |= in_inside
            if not inside:
                bad.append(f"{where}: in no window's inside")
        # ROOM BETWEEN THE TEXTS: neighbours on a line (their ink rows overlap) at least one letter apart. "/" between a value and its
        # maximum is part of the one number ("5 / 71").
        line_texts = sorted((t for t in texts if t[0].strip() != "/"), key=lambda t: t[3])
        for i, a in enumerate(line_texts):
            for b in line_texts[i + 1:]:
                if not (a[4] < b[4] + b[6] and b[4] < a[4] + a[6]):
                    continue
                if a[0] == b[0] and abs(a[3] - b[3]) <= 2 and abs(a[4] - b[4]) <= 2:
                    continue  # (T26: the chosen row's black text and its yellow copy 1 i-mode px up-left are one text)
                gap = b[3] - (a[3] + a[5]) + (-20 if canary else 0)
                if gap < ROOM and b[3] + b[5] > a[3]:
                    sep = any(t[0].strip() == "/" and a[3] + a[5] <= t[3] <= b[3] and abs(t[4] - a[4]) < 4 for t in texts)
                    if not sep:
                        bad.append(f"{name} {tag} '{a[0]}' and '{b[0]}' at y {a[4]:g}: {gap:g} apart (at least {ROOM})")
    seen = set()
    for x in bad:
        if x not in seen:
            seen.add(x)
            if len(seen) <= int(os.environ.get("CHECK_PLACE_SHOW", "25")):
                print("FAIL look:", x)
    print(f"check_place look: {texts_seen} texts in the frames, {len(seen)} problems")
    return not seen


if __name__ == "__main__":
    a = sys.argv[1:]
    pages = T26
    if "--pages" in a:
        i = a.index("--pages"); pages = set(a[i + 1].split(",")); del a[i:i + 2]
    canary_move = "--canary-move" in a
    canary_room = "--canary-room" in a
    a = [x for x in a if not x.startswith("--canary")]
    if len(a) < 2 or a[0] not in ("compare", "look"):
        sys.exit(__doc__)
    if a[0] == "compare":
        if len(a) % 2 == 0:
            sys.exit("compare: BEFORE AFTER pairs")
        ok = compare(list(zip(a[1::2], a[2::2])), pages, canary_move)
    else:
        ok = look(a[1:], pages, canary_room)
    sys.exit(0 if ok else 1)
