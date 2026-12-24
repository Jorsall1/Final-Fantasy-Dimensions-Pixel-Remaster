#!/usr/bin/env python3
"""sys_table.py -- every picture of the system sheets (sysimg0_0 / sysimg1_0: menu icons, status marks, digits, MISS / STUN) and what the
game draws for it (game/imode_sys.h). User 2026-12-16: "checks that all menu icons and status use i-mode".

Every cell of sysanm.dat (4 blocks) and every region the effects draw (PlayDamageEfc's digits, PlayMissEfc / PlayStanEfc's word rows) gets
one state:
  imode   <sheet> x y w h   i-mode's own drawing (icon_all / btl_system, the newest build's; one i-mode pixel = 2 x 2)
  ours    <sheet> x y w h   an i-mode style stand-in, labelled "ffd-standin" (sys_standin.png; make_sys_standin.py)
  recr    a labelled "ffd-recreation" of an i-mode picture drawn by its own code (M191, T117: 0:136 the ATB frame, sys_atb_frame.png)
  code    reason            a window / gauge piece: i-mode draws it by code (PHASE2.md STEP 3's recipe replaces it)
  none    reason            i-mode has no such picture (said why)
  lang    reason            another language's word: Android's own picture, drawn in that language only (blocks fr_art, lang_battle_fr)
The i-mode rectangle is tightened to the drawing in it, and its drawing is centred on the Android drawing (the Android cell's opaque box).

  sys_table.py           write src/game/imode_sys_table.inc and tools/imode_art/sys_cells.txt (and build/scratch/syscells/review.png)
  sys_table.py --check   the table against the sheets and the .inc (block `syscells`); with a game log (FFD_SYSCELL_LOG=1): every cell
                         drawn has a state, every imode / ours cell was drawn from its i-mode picture, none from Android's.
"""
import io, os, re, struct, sys

sys.path[:0] = [os.path.dirname(os.path.abspath(__file__))]
import numpy as np
from PIL import Image, ImageDraw

import check_battle_art as C

ROOT = C.ROOT
BUILD = os.path.join(ROOT, "assets/imode/gladiators_hall_v1.7.0")
STANDIN = os.path.join(ROOT, "assets/imode_effects/sys_standin.png")
INC = os.path.join(ROOT, "src/game/imode_sys_table.inc")
TXT = os.path.join(ROOT, "tools/imode_art/sys_cells.txt")
SHEETS = {"icon_all": 0, "btl_system": 1, "standin": 2}

I, B, S = "icon_all", "btl_system", "standin"
CODE_WIN = ("code", "a window / list frame piece: i-mode draws its windows by code (STEP 3)")
TOUCH = ("none", "a touch-screen button: no i-mode picture (the pad / keyboard UI replaces the touch layer)")


# (T171) Drawings that lie on a figure's own pixels stand at i-mode's place, not centred on Android's drawing: {(sheet, region): (dx, dy)}. The glasses: i-mode
# (-8, -3) from the figure's middle (z07 anime (6, 0) 0) = (-16, -6) Android pixels, Android's piece at (-17, -7) (sysanm.dat block 3 anime 0); 2 i-mode
# pixels higher (the user, 2026-12-23, from a preview): on the eyes, as Android's.
PLACED = {(1, (192, 32, 32, 16)): (1, -3), (1, (224, 32, 32, 16)): (1, -3)}


def table():
    """{(block, cell): state}; the regions of the effects: {('fx', name): (region, state)}."""
    t = {}
    t[(0, 0)] = ("imode", I, 8, 40, 16, 16)  # the hand (game/hand_cursor: its own table)
    for k in (1, 2, 3): t[(0, k)] = ("none", "a dialog button of the touch screen (back / OK / close): i-mode has none")
    t[(0, 4)], t[(0, 5)], t[(0, 6)], t[(0, 7)] = ("imode", I, 72, 0, 8, 8), ("imode", I, 88, 0, 8, 8), ("imode", I, 64, 0, 8, 8), ("imode", I, 80, 0, 8, 8)
    HOLLOW = ("none", "a hollow arrow: i-mode has the filled ones only")
    t[(0, 8)], t[(0, 9)], t[(0, 10)], t[(0, 11)] = ("imode", I, 112, 0, 8, 8), HOLLOW, ("imode", I, 120, 0, 8, 8), HOLLOW
    for k in range(12, 16): t[(0, k)] = TOUCH
    for k in range(16, 52): t[(0, k)] = CODE_WIN
    for k, x in enumerate((0, 8, 16, 24, 32, 40)): t[(0, 52 + k)] = ("imode", I, x, 0, 8, 8)  # poison, blind, silence, mini, toad, stone
    t[(0, 58)] = t[(0, 59)] = ("none", "the item bag (item lists, the result's drops): i-mode draws no picture beside a plain item (j.c(): kind 0 -> b[] 0 -> no icon; M148)")
    for k in range(26):  # the equipment kinds: the usable one (row 8), the one that cannot be used (row 16)
        t[(0, 60 + 2 * k)], t[(0, 61 + 2 * k)] = ("imode", I, 8 * k, 8, 8, 8), ("imode", I, 8 * k, 16, 8, 8)
    for k in range(14): t[(0, 112 + k)] = ("imode", I, 8 * k, 24, 8, 8)  # attack / defence / magic up / down, haste, ..., the elements
    for k in range(5): t[(0, 126 + k)] = ("imode", I, 104 + 8 * k, 32, 8, 8)
    t[(0, 131)], t[(0, 132)], t[(0, 133)] = ("none", "the equip compare's grey 'no change' arrow: i-mode's code draws icon_all (128,0) only in j.a(G,I,I,I)'s symbol table, none for no change (M148)"), ("imode", I, 128, 0, 8, 8), ("imode", I, 136, 0, 8, 8)
    t[(0, 134)], t[(0, 135)] = ("imode", I, 88, 40, 8, 16), ("imode", I, 56, 32, 16, 8)
    # (Milestone 160: the user's guide battle_bar_guide.gif -- "pixel exact, its ATB gauges" -- draws this frame at its own 52 x 10 (26 x 5
    # i-mode px); i-mode's btl_system (0,64) is 48 x 7 i-mode px and i-mode art is never scaled: the guide wins, the fill's colours are
    # i-mode's (c.b(Graphics) = DrawPlayerParamWindow's own))
    # (Milestone 191, T117: the user's pick J3 and art exception -- i-mode's frame lengthened to the bar's gauge, a labelled recreation
    #  assets/imode_effects/sys_atb_frame.png made by tools/imode_art/make_atb_frame.py from btl_system (0, 64); drawn by game/battle_system's
    #  AtbFrame, its length the bar's)
    t[(0, 136)] = ("recr", "the ATB gauge's frame: btl_system (0, 64) lengthened (T117 J3), sys_atb_frame.png (make_atb_frame.py), drawn by battle_system's AtbFrame")
    for k in range(137, 146): t[(0, k)] = CODE_WIN
    t[(0, 146)], t[(0, 147)], t[(0, 148)], t[(0, 149)] = ("imode", I, 176, 24, 8, 8), ("imode", I, 96, 0, 8, 8), ("imode", I, 104, 0, 8, 8), ("imode", I, 24, 48, 16, 8)
    for k in range(3): t[(0, 150 + k)] = ("imode", I, 8 * k, 32, 8, 8)
    for k in range(153, 161): t[(0, k)] = CODE_WIN
    for k in range(161, 165): t[(0, k)] = TOUCH
    for k in (165, 166, 167): t[(0, k)] = ("none", "the world map's player / ship / airship marker: DrawWorldMap's map part stays exact to Android (CLAUDE.md; M148)")
    t[(0, 168)] = ("imode", I, 184, 24, 8, 8)
    t[(0, 169)], t[(0, 170)] = ("none", "i-mode has no such mark"), ("imode", I, 144, 0, 8, 8)
    for k in range(171, 180): t[(0, k)] = ("code", "a page dot: drawn by code in i-mode (STEP 3)")
    t[(0, 180)] = ("lang", "French HP+")
    t[(0, 181)] = ("imode", I, 56, 0, 8, 8)
    t[(0, 182)] = ("none", "a large logo button of the touch screen: i-mode has none")
    # block 1: the battle's icons (the digits' first column, the marker, the words, the status marks)
    for r in range(4): t[(1, r)] = ("imode", B, 0, 16 + 8 * r, 8, 8)
    for k in (4, 5, 6): t[(1, k)] = ("imode", I, 24, 48, 16, 8)  # the acting member's marker (game/hand_cursor: its own table)
    t[(1, 7)], t[(1, 8)] = ("imode", B, 0, 48, 16, 8), ("imode", B, 48, 64, 32, 8)  # (Milestone 221: the Japanese words, drawn in Japanese; block ja_art)
    for k in (9, 10, 11): t[(1, k)] = ("imode", B, 64, 56, 16, 8)
    # (T171, user 2026-12-23) Blind: i-mode's two frames of ONE pair of glasses (z07 anime (6, 0) 0: plain, then a glint), both on the eyes; Android's
    # second picture is a dark smudge over its glasses. Their place: PLACED.
    t[(1, 12)], t[(1, 13)] = ("imode", B, 0, 0, 16, 8), ("imode", B, 0, 8, 16, 8)
    t[(1, 14)], t[(1, 15)], t[(1, 16)] = ("imode", B, 48, 56, 8, 8), ("imode", B, 56, 56, 8, 8), ("imode", B, 72, 64, 8, 8)
    t[(1, 17)], t[(1, 18)], t[(1, 19)] = ("imode", B, 32, 48, 8, 8), ("imode", B, 40, 48, 8, 8), ("imode", B, 48, 48, 8, 8)
    t[(1, 20)], t[(1, 21)], t[(1, 22)] = ("imode", B, 16, 0, 16, 9), ("imode", B, 16, 10, 8, 6), ("imode", B, 24, 10, 8, 6)
    t[(1, 23)], t[(1, 24)], t[(1, 25)] = ("imode", B, 32, 0, 5, 16), ("imode", B, 37, 0, 5, 16), ("imode", B, 42, 0, 6, 16)
    t[(1, 26)], t[(1, 27)], t[(1, 28)] = ("imode", B, 48, 0, 16, 16), ("imode", B, 64, 0, 16, 8), ("imode", B, 64, 8, 16, 8)
    for k in range(29, 33): t[(1, k)] = TOUCH
    t[(1, 33)], t[(1, 37)] = ("ours", S, 0, 0, 28, 8), ("ours", S, 0, 8, 36, 8)
    for k in (34, 35, 36, 38, 39, 40): t[(1, k)] = ("lang", "French / Chinese MISS / STUN")
    for k in range(4): t[(2, k)] = ("none", "a whole part of the sheet: no caller draws it")
    # block 3: the status marks' animes (most share block 1's regions)
    for k in (11, 19): t[(3, k)] = ("none", "an empty frame")
    t[(3, 10)], t[(3, 18)] = ("imode", B, 64, 0, 16, 8), ("imode", B, 64, 8, 16, 8)  # (confusion's two frames, a pixel inside 1:27 / 1:28)
    return t


def fx():
    """The regions the effects draw without a sysanm cell: (name, region, state)."""
    out = [("digit %d row %d" % (d, r), (16 * d, 16 * r, 15, 15), ("imode", B, 8 * d, 16 + 8 * r, 8, 8)) for r in range(4) for d in range(10)]
    words = ["Japanese", "English", "French", "ChineseS", "ChineseT"]
    for row, lang in enumerate(words):
        if lang == "English":
            out += [("MISS English", (8, 176 + 16 * row, 56, 16), ("ours", S, 0, 0, 28, 8)), ("STUN English", (80, 176 + 16 * row, 72, 16), ("ours", S, 0, 8, 36, 8))]
        elif lang == "Japanese":
            out += [("MISS Japanese", (8, 176, 56, 16), ("imode", B, 0, 48, 16, 8)), ("STUN Japanese", (80, 176, 72, 16), ("imode", B, 48, 64, 32, 8))]
        else:
            out += [("MISS " + lang, (8, 176 + 16 * row, 56, 16), ("lang", lang + " MISS")), ("STUN " + lang, (80, 176 + 16 * row, 72, 16), ("lang", lang + " STUN"))]
    out.append(("MISS Korean", (8, 160, 56, 16), ("lang", "Korean MISS")))
    out.append(("STUN Korean", (80, 160, 72, 16), ("lang", "Korean STUN")))
    return out


def android(name):
    b = C.obb_read(name)
    if b[:2] == b"IN": b = b[4:]
    return np.array(Image.open(io.BytesIO(b)).convert("RGBA")) if b[:4] == b"\x89PNG" else np.array(C.decode(b))


def sysanm_cells():
    d, out = C.obb_read("sysanm.dat"), []
    for b in range(struct.unpack_from("<i", d, 0)[0]):
        o = struct.unpack_from("<i", d, 4 + 4 * b)[0]
        head, at = o + struct.unpack_from("<i", d, o)[0], o + struct.unpack_from("<i", d, o + 4)[0]
        for i in range(struct.unpack_from("<ihh", d, head)[1]):
            c = struct.unpack_from("<5h", d, at + 10 * i)
            out.append((b, i, 0 if b == 0 and c[0] == 0 else 1, c[1:]))
    return out


def opaque_box(a):
    ys, xs = np.nonzero(a[..., 3] > 0)
    return None if not len(xs) else (xs.min(), ys.min(), xs.max() - xs.min() + 1, ys.max() - ys.min() + 1)


def build():
    """[(sheet, region, state, name, placed)]: placed = (i-mode sheet, x, y, w, h, dx, dy): the drawing (x, y, w, h) at (dx, dy) of the box."""
    A = [android("sysimg0_0.dat"), android("sysimg1_0.dat")]
    M = {I: np.array(Image.open(os.path.join(BUILD, I + ".png")).convert("RGBA")), B: np.array(Image.open(os.path.join(BUILD, B + ".png")).convert("RGBA"))}
    if os.path.exists(STANDIN): M[S] = np.array(Image.open(STANDIN).convert("RGBA"))
    t, rows, seen = table(), [], {}
    entries = [(s, tuple(r), "%d:%d" % (b, i), t.get((b, i))) for b, i, s, r in sysanm_cells()]
    entries += [(1, r, n, st) for n, r, st in fx()]
    for s, r, name, st in entries:
        if st is None and (s, r) in seen: st = seen[(s, r)][2]  # (block 3's marks: block 1's regions)
        placed = None
        if st and st[0] in ("imode", "ours"):
            sheet, x, y, w, h = st[1:]
            if sheet not in M: sys.exit("sys_table: no " + sheet + " (make_sys_standin.py)")
            box = opaque_box(M[sheet][y:y + h, x:x + w])
            if box is None: sys.exit("sys_table: %s: i-mode %s %d %d %d %d is empty" % (name, sheet, x, y, w, h))
            x, y, w, h = x + box[0], y + box[1], box[2], box[3]
            ab = opaque_box(A[s][r[1]:r[1] + r[3], r[0]:r[0] + r[2]]) or (0, 0, r[2], r[3])
            dx = int(round(ab[0] + ab[2] / 2 - w)); dy = int(round(ab[1] + ab[3] / 2 - h))
            dx, dy = PLACED.get((s, tuple(r)), (dx, dy))
            placed = (sheet, int(x), int(y), int(w), int(h), dx, dy)
        if (s, r) in seen:
            if st is not None and (seen[(s, r)][2][0] != st[0] or (st[0] in ("imode", "ours") and seen[(s, r)][2][1:] != st[1:])): sys.exit("sys_table: %s and %s share a region with two states" % (seen[(s, r)][1], name))
            continue
        seen[(s, r)] = (s, name, st)
        rows.append((s, r, st, name, placed))
    return rows, A, M


def write():
    rows, A, M = build()
    missing = [n for s, r, st, n, p in rows if st is None]
    if missing: sys.exit("sys_table: no state for " + " ".join(missing))
    inc = ["// Written by tools/imode_art/sys_table.py: Android sheet, region (x y w h); i-mode sheet (0 icon_all, 1 btl_system, 2 the stand-in),",
           "// its drawing (x y w h), where it goes in the Android box (dx dy, Android pixels: one i-mode pixel = 2 x 2). Not in it: drawn from Android's sheet."]
    txt = ["# sys_cells.txt -- written by tools/imode_art/sys_table.py: every picture of sysimg0_0 / sysimg1_0 and what the game draws for it.",
           "# <sheet> <x y w h> <name> <state> ...    (states: imode / ours = drawn from that picture; recr = from a labelled recreation of an i-mode picture; guide = Android's at the user's guide; code / none / lang = not drawn, why)"]
    for s, r, st, n, p in rows:
        line = "sysimg%d %3d %3d %3d %3d  %-14s " % (s, *r, n)
        if p:
            inc.append("{%d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d}," % (s, *r, SHEETS[p[0]], *p[1:]))
            txt.append(line + "%s %s %d %d %d %d" % (st[0], p[0], *p[1:5]))
        else:
            txt.append(line + "%s  %s" % st)
    open(INC, "w").write("\n".join(inc) + "\n")
    open(TXT, "w").write("\n".join(txt) + "\n")
    review(rows, A, M)
    n = {}
    for s, r, st, _, _ in rows: n[st[0]] = n.get(st[0], 0) + 1
    print("sys_table: %d pictures: %s" % (len(rows), ", ".join("%d %s" % (v, k) for k, v in sorted(n.items()))))


def review(rows, A, M):
    W, cw, ch = 6, 150, 64
    sel = [x for x in rows if x[4]]
    H = (len(sel) + W - 1) // W * ch
    cv = Image.new("RGBA", (W * cw, H), (60, 60, 90, 255))
    dr = ImageDraw.Draw(cv)
    for k, (s, r, st, n, p) in enumerate(sel):
        px, py = (k % W) * cw, (k // W) * ch
        cv.alpha_composite(Image.fromarray(A[s][r[1]:r[1] + r[3], r[0]:r[0] + r[2]]).crop((0, 0, min(r[2], 72), min(r[3], 46))), (px + 2, py + 14))
        m = Image.fromarray(M[p[0]][p[2]:p[2] + p[4], p[1]:p[1] + p[3]])
        m = m.resize((p[3] * 2, p[4] * 2), Image.NEAREST).crop((0, 0, min(p[3] * 2, 72), min(p[4] * 2, 46)))
        cv.alpha_composite(m, (px + 76, py + 14))
        dr.text((px + 2, py + 1), n[:22], fill="white")
    os.makedirs(os.path.join(ROOT, "build/scratch/syscells"), exist_ok=True)
    cv.save(os.path.join(ROOT, "build/scratch/syscells/review.png"))


def check(log):
    rows, _, _ = build()
    bad = []
    want = ["{%d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d}," % (s, *r, SHEETS[p[0]], *p[1:]) for s, r, st, n, p in rows if p]
    have = [l for l in open(INC).read().splitlines() if l.startswith("{")]
    if want != have: bad.append("imode_sys_table.inc differs from sys_table.py's table: run tools/imode_art/sys_table.py")
    if any(st is None for *_, st, _, _ in [(0, 0, x[2], 0, 0) for x in rows]): bad.append("a picture without a state")
    state = {(s, r): (st, n) for s, r, st, n, p in rows}
    if log:
        drawn = re.findall(r"^syscell: sysimg(\d) (\d+) (\d+) (\d+) (\d+) (imode|android)((?: -?\d+){4})?$", open(log, errors="replace").read(), re.M)
        if not drawn: bad.append("no syscell line in " + log)
        placed = {(s, r): p for s, r, st, n, p in rows if p}
        for s, x, y, w, h, how, at in drawn:
            k = (int(s), (int(x), int(y), int(w), int(h)))
            st = state.get(k)
            if st is None: bad.append("sysimg%s %s %s %s %s drawn, not in the table" % (s, x, y, w, h)); continue
            if at and k in placed and tuple(map(int, at.split())) != placed[k][1:5]:
                bad.append("%s drawn from i-mode (%s), its table's drawing is %s" % (st[1], at.strip(), " ".join(map(str, placed[k][1:5]))))
            if st[0][0] in ("imode", "ours") and how != "imode": bad.append("%s (%s) drawn from Android's sheet" % (st[1], st[0][0]))
            if st[0][0] == "lang": bad.append("%s drawn: %s" % (st[1], st[0][1]))
            # (STEP 3 is done, Milestone 160: no window / list / gauge piece of Android's sheet is drawn -- i-mode draws them by code)
            if st[0][0] == "code": bad.append("%s drawn from Android's sheet: %s" % (st[1], st[0][1]))
            if st[0][0] not in ("imode", "ours", "recr") and how == "imode": bad.append("%s drawn from i-mode but its state is %s" % (st[1], st[0][0]))
            if st[0][0] == "recr" and how != "imode": bad.append("%s (%s) drawn from Android's sheet" % (st[1], st[0][0]))
        print("sys_table: %d pictures drawn in the log (%d from i-mode)" % (len({d[:5] for d in drawn}), len({d[:5] for d in drawn if d[5] == "imode"})))
    for b in bad[:20]: print("sys_table: FAIL: " + b)
    print("sys_table: %d pictures in the table, %d problems" % (len(rows), len(bad)))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    if sys.argv[1:2] == ["--check"]: check(sys.argv[2] if len(sys.argv) > 2 else None)
    else: write()
