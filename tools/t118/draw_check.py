#!/usr/bin/env python3
"""PHASE2.md T118 (3) / (5) (Milestone 203): every chara is drawn where, when and as the original's state puts it.

Inputs: a field trace (FFD_FIELD_TRACE, compared with the original by emu_fieldtick.py: 0 mismatches = every chara's place, offsets,
flags, anime and each layer's camera "camN" are the original's) and the same run's FFD_SPRITE_LOG ("F <frame> <tick> <alpha>", per
drawn quad "S ..." + "Q <frame> <rec> <x0> <y0> <x1> <y1>" in the view's 640 x 384 pixels, per walking-sheet cell "T ...").
A frame drawn at (tick k, alpha a) shows the ticks k-2 .. k-1 mixed by a (the port's prev / cur pair; measured, M203).
Rules (each a finding with map, rec, tick):
  place   -- every drawn quad's bottom centre = the traced feet (+0x54 + +0x34 - scroll x, +0x58 + 16 + +0x38 - +0x14 - scroll y
             of its layer's record +0x00 / +0x04, as DrawChara's Axis), mixed between the two ticks by the frame's alpha, plus one of the traced anime's part offsets in Android's
             field_anm.dat (the event's block; heroes block 1; mirrored when drawn mirrored), within 0.6 px; the flat view only (the
             3D / oblique views are counted, their anchor is the projection's: "3d");
  twice   -- one cell of one picture drawn twice at two places for one rec in one frame (the mode-1 scissor's two passes share
             one place; a multi-part anime's parts are other cells);
  hidden  -- a rec drawn whose traced flags lack a draw bit (0xc00), or that the trace does not hold;
  look    -- two recs with the same picture drawn at the same place in one frame (T84);
  pose    -- a standing chara (action 3, anime 1..4) drawn in a step column; a stepper (action 6) never drawn in all of columns 0 1 2
             over the run (T80's rules, every chara);
  missing -- (listed, not failed: the chip's 0x40 / the picture's own empty cell) a rec with both draw bits whose anchor lies inside
             the screen and that was not drawn for a whole tick.
usage: draw_check.py <trace.ft> <sprite.log> [--name CH:MAP:STATE] [--events EVENTS --map CH:MAP] [--expect-fail RULE]  (exit 1 on a failing rule)
"""
import functools
import math
import os
import re
import sys
from collections import Counter, defaultdict

sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "imode_art"))
import field_table as FT  # noqa: E402

NAMES = "id layer cx cy z dir anime speed ox oy w44 flags px py look adir w68 alpha state action".split()
IMODE_BLOCK = {ab: ib for _, (_, _, _, m) in FT.SHEETS.items() for ab, ib in m.items() if ab != ib}  # Android -> i-mode block
IMAGE_BLOCKS = {}  # picture -> the blocks the game's events give it (draw_check --events)
FAILING = ("place", "twice", "hidden", "look", "pose")


def read_trace(path):
    st = {}
    for line in open(path, errors="replace"):
        if not line.startswith("T "):
            continue
        parts = line.split("|")
        if len(parts) < 3:
            continue
        try:
            t = int(parts[0].split()[1])
            recs = {}
            for c in parts[2].split():
                k, v = c.split(":")
                recs[int(k)] = dict(zip(NAMES, map(int, v.split(","))))
            cams = {}
            for tok in line.split():
                if tok.startswith("cam") and ":" in tok:
                    k, v = tok[3:].split(":")
                    cams[int(k)] = tuple(map(int, v.split(",")))
                elif tok.startswith("shake:"):
                    cams["shake"] = tuple(map(int, tok[6:].split(",")))
        except ValueError:
            continue
        st[t] = (recs, cams)
    return st


def read_sprites(path):
    """-> [(frame, tick, alpha, {rec: [boxes]}, {rec: [(col, row)]}, {rec: picture}, {rec: 3d?})]"""
    frames, cur, last_s = [], None, [None, False]
    for line in open(path, errors="replace"):
        f = line.split()
        if not f:
            continue
        try:
            if f[0] == "F" and len(f) == 4:
                cur = (int(f[1]), int(f[2]), float(f[3]), defaultdict(list), defaultdict(list), {}, {})
                frames.append(cur)
            elif cur is None:
                continue
            elif f[0] == "W" and len(f) >= 4:  # (M206: the map's size in cells and each layer's loop flags x,y)
                cur[6]["wrap"] = (int(f[2]) * 32, int(f[3]) * 32, [tuple(map(int, v.split(","))) for v in f[4:]])
            elif f[0] == "V" and len(f) == 2:  # (M204: the frame is drawn in the 3D / tilted view: every chara of it is "3d")
                cur[6]["view"] = True
            elif f[0] == "Q" and len(f) == 14:
                cur[3][int(f[2])].append(tuple(map(float, f[3:7])) + (int(f[11]), last_s[0], last_s[1]))
            elif f[0] == "T" and len(f) == 9:
                cur[4][int(f[2])].append((int(f[4]), int(f[5])))
            elif f[0] == "S" and len(f) == 19:
                cur[5][int(f[2])] = f[3]
                last_s[0] = (f[3],) + tuple(f[10:14])
                last_s[1] = f[16] == "1"
                cur[6][int(f[2])] = any(abs(float(f[k]) - 1.0) > 1e-3 for k in (7, 8, 9))
        except ValueError:
            continue
    return frames


def anchor(state, r):
    recs, cams = state
    c = recs[r]
    cam = cams.get(c["layer"], cams.get(0))
    if cam is None:
        return None
    # (the layer's scroll +0x00 / +0x04: the verified DrawChara's Axis reads LayerScroll = [[FL+0x130] + layer * 0x30 + 4 axis];
    # a MAP_SCROLL drift moves the layer's drawn +0x28 / +0x2c, not its charas)
    # (+ the shake record's +0x18 / +0x1c when the whole map shakes (its flags +0x08 bit 1) or the chara is a shake target (the masks
    # +0x34 / +0x38): Axis's IsShakeTargetOfChara)
    sh = cams.get("shake", (0,) * 15)
    on = (sh[2] & 2) or ((sh[13] if r < 32 else sh[14]) >> (r & 31)) & 1
    sx, sy = (sh[6], sh[7]) if on else (0, 0)
    return (c["px"] + c["ox"] + sx - cam[0], c["py"] + 16 + c["oy"] + sy - c["z"] - cam[1])


@functools.lru_cache(None)
def parts_of(block, anime):
    """The anime's possible bottom centres from its feet, from Android's field_anm.dat (field_table.android_block): every frame's
    every part (x + w / 2, y + h) and every frame's union -- i-mode's own frame stands for all of Android's parts (the "framed" path)."""
    out = set()
    # Android's block (zoom 1) and i-mode's own block of the same number (zoom 2: one i-mode pixel = 2 x 2; the sheets drawn from
    # i-mode's own animes, src/game/imode_field_table.inc -- field_table.py's SHEETS / OTHER map the animes, any of the block's animes
    # may stand for it there, so every anime of i-mode's block counts)
    for zoom, get in ((1, FT.android_block), (2, FT.imode_block)):
        # (field_table.SHEETS: this Android block's sheet draws another i-mode block -- looked up FIRST: M206 found i-mode files that
        # hold no block of the Android number (58 -> 18: the rock of 5:801 / 5:905 / 5:906), whose own block was never tried)
        try:
            cells, animes = get(IMODE_BLOCK.get(block, block) if zoom == 2 else block)
        except Exception:  # noqa: BLE001 (a block the file does not hold: no candidates from it)
            continue
        pick = [anime] if zoom == 1 else range(len(animes))
        for k in pick:
            if not 0 <= k < len(animes):
                continue
            for _, parts in animes[k][0]:
                boxes = []
                for p in parts:
                    w, h = cells[p[0]][2:4]
                    flip = p[5] if len(p) > 6 else p[3]
                    if flip & 4:
                        w, h = h, w
                    boxes.append((p[1] * zoom, p[2] * zoom, (p[1] + w) * zoom, (p[2] + h) * zoom))
                if boxes:
                    boxes.append((min(q[0] for q in boxes), min(q[1] for q in boxes), max(q[2] for q in boxes), max(q[3] for q in boxes)))
                for b in boxes:
                    out.add(("bc", (b[0] + b[2]) / 2, b[3]))
                    if zoom == 1:  # (i-mode objects in Android's layout at half size: the box's top-left, the sheet may be cut)
                        out.add(("tl", b[0], b[1]))
    return tuple(sorted(out))


IMAGES = {}  # (M206) event id -> its header's (image, palette) on the checked map (draw_check --events --map)


def stacked(recs, r1, r2, pic):
    """M206: two events of the map's own data on one cell with the same image and palette in their headers, both shown by the
    original's state (the traced feet, anime-free): the original draws the same picture twice there (6:1001's 7 / 8, 7:360's 1 / 28 ...);
    the picture drawn is that image (a picture another event gave stays a finding)."""
    c1, c2 = recs.get(r1), recs.get(r2)
    if c1 is None or c2 is None:
        return False
    i1, i2 = IMAGES.get(c1["id"]), IMAGES.get(c2["id"])
    return i1 is not None and i1 == i2 and pic == "fldchr%d_%d" % i1 and \
        all(c1[k] == c2[k] for k in ("layer", "px", "py", "ox", "oy", "z"))


@functools.lru_cache(None)
def table_rows():
    """M206: the port's own i-mode anime table (field_table.build(), the rows src/game/imode_field_table.inc holds), by (image, block,
    anime): the parts' places in i-mode pixels from the chara's point WITH the table's "move" (field_table.MOVED: the whirl and the
    lying lightning put middle on Android's middle, 11:2642's whirls)"""
    out = defaultdict(list)
    for image, ab, n, _ib, _m, _st, _lp, _move, steps in FT.build():
        out[(image, ab, n)].extend(parts for _, parts in steps)
    return out


@functools.lru_cache(None)
def table_parts(image, block, anime):
    out = set()
    for parts in table_rows().get((image, block, anime), ()):
        boxes = []
        for _sx, _sy, w, h, x, y, flip, _a in parts:
            if flip & 4:
                w, h = h, w
            boxes.append((x * 2, y * 2, (x + w) * 2, (y + h) * 2))
        if boxes:
            boxes.append((min(q[0] for q in boxes), min(q[1] for q in boxes), max(q[2] for q in boxes), max(q[3] for q in boxes)))
        for b in boxes:
            out.add(("bc", (b[0] + b[2]) / 2, b[3]))
    return tuple(sorted(out))


@functools.lru_cache(None)
def turned_parts(block, anime):
    """M206: Android's turned parts (a part's angle != 0, field_anm.dat; 14:1101's spinning picture, block 55): MtxAnmData turns the
    part round its top-left point, so its drawn box's CENTRE is that point + the turned half size -- ("cc", x, y) from the feet"""
    out = set()
    try:
        cells, animes = FT.android_block(block)
    except Exception:  # noqa: BLE001
        return ()
    if not 0 <= anime < len(animes):
        return ()
    for _, parts in animes[anime][0]:
        for p in parts:
            if len(p) < 8 or p[7] == 0.0:
                continue
            w, h = cells[p[0]][2:4]
            if p[5] & 4:
                w, h = h, w
            for sg in (1, -1):  # (either way round: the box's centre is the same distance from the point)
                a = math.radians(p[7]) * sg
                out.add(("cc", p[1] + w / 2 * math.cos(a) - h / 2 * math.sin(a), p[2] + w / 2 * math.sin(a) + h / 2 * math.cos(a)))
    return tuple(sorted(out))


def world(state, r):
    """(M206) the anchor's parts: the feet (+0x54 / +0x58), the offsets (+0x34 / +0x38, the hop +0x14) and the layer's scroll -- the
    port's interpolation cuts them apart (field_scene.cpp SyncCharas: a feet axis that moved a whole cell (32 px) or more, an offset
    that moved more than a cell, a chara that was not drawn the tick before ("coming"): no in-between)"""
    recs, cams = state
    c = recs[r]
    cam = cams.get(c["layer"], cams.get(0))
    if cam is None:
        return None
    sh = cams.get("shake", (0,) * 15)
    on = (sh[2] & 2) or ((sh[13] if r < 32 else sh[14]) >> (r & 31)) & 1
    sx, sy = (sh[6], sh[7]) if on else (0, 0)
    return (c["px"], c["py"], c["ox"] + sx, 16 + c["oy"] + sy - c["z"], cam[0], cam[1], c["z"], (c["flags"] & 0xC00) == 0xC00)


def wanted(a, b, r, alpha):
    """M206: the places a frame between the ticks a and b may show rec r's anchor at, by the port's cut rules (world()); a cut of the
    scene (the chara cut AND its layer's scroll moved a whole cell: the verified InitScrollInfo's old = current scroll) may show the
    scroll at b's place too"""
    wa, wb = world(a, r), world(b, r)
    if wa is None or wb is None:
        return ()
    coming = not wa[7]
    lerp = lambda i, cut: wb[i] if cut else wa[i] + (wb[i] - wa[i]) * alpha  # noqa: E731
    fx, fy = lerp(0, coming or abs(wb[0] - wa[0]) >= 32), lerp(1, coming or abs(wb[1] - wa[1]) >= 32)
    ox, oy = lerp(2, coming or abs(wb[2] - wa[2]) > 32), lerp(3, coming or abs(wb[3] - wa[3]) > 32)
    cut = coming or abs(wb[0] - wa[0]) >= 32 or abs(wb[1] - wa[1]) >= 32
    out = [(fx + ox - lerp(4, False), fy + oy - lerp(5, False))]
    if abs(wb[4] - wa[4]) >= 32 or abs(wb[5] - wa[5]) >= 32:
        # (the scroll moved a whole cell in one tick: the verified InitScrollInfo's cut (old = current; FieldScene kRaw) -- the frame
        # shows the scene at b, the charas too (field_chara_draw.cpp: "probe_.cut -> alpha 1"); 7:100's scene change)
        out += [(fx + ox - wb[4], fy + oy - wb[5]), (wb[0] + wb[2] - wb[4], wb[1] + wb[3] - wb[5])]
    del cut
    return tuple(out)


def wrapped(wants, wrap, layer):
    """M206: the verified Axis (field_drawchara.cpp, DrawChara @ 0x3bff2c..0x3c0064) puts a looping layer's chara at
    (p - scroll + span) rem span, span = the map's size x 32: the anchors wrapped the same way (9:450's looping sea)"""
    if not wrap or not 0 <= layer < len(wrap[2]):
        return wants
    lx, ly = wrap[2][layer]
    out = []
    for w in wants:
        x, y = w
        # (Srem of (v + span): C's remainder keeps the sign of v + span; the drawn quad's bottom centre carries the anime's part
        # offset, so the wrap is done on the anchor, before the offsets -- as Axis does)
        if lx and wrap[0]:
            v = x + wrap[0]
            x = math.fmod(v, wrap[0])
        if ly and wrap[1]:
            v = y + wrap[1]
            y = math.fmod(v, wrap[1])
        out.append((x, y))
    return tuple(dict.fromkeys(tuple(wants) + tuple(out)))


def check(st, frames, blocks=None):
    bad, counts, missing = [], Counter(), Counter()
    stepcols, stepticks = defaultdict(set), defaultdict(set)
    # (M206: only a stepper whose animator runs -- MoveCharaActionAfter @ 0x3b9198..0x3b922c calls MtxAnmCtrl::Exec only with the
    # chara's flags bit 1 (field_charact.cpp: "c.at(kFlags) & 2"; emu_fieldtick counts the Exec calls) -- shows its step frames;
    # 11:2113's rec 9 (flags 0x4e60) stands on its first frame in the original too)
    steppers = {r for _, (recs, _) in st.items() for r, c in recs.items() if c["action"] == 6 and c["flags"] & 2}
    gone = defaultdict(int)
    for frame, tick, alpha, boxes, cells, pics, is3d in frames:
        a, b = st.get(tick - 2), st.get(tick - 1)
        if a is None or b is None:
            continue
        counts["frames"] += 1
        load = tick - 2 < 2  # (the frames of the load's first two ticks: under the load's fade-in, the map's first script still
        places = {}         # setting offsets / animes; the place rule starts with the state of tick 2)
        for r, bl in boxes.items():
            counts["drawn"] += 1
            if r not in b[0] or (b[0][r]["flags"] & 0xC00) != 0xC00:
                bad.append(("hidden", tick, r, "drawn, traced flags %s" % (hex(b[0][r]["flags"]) if r in b[0] else "none")))
                continue
            tops = {(round((q[0] + q[2]) / 2, 1), round(q[3], 1)) for q in bl}
            box = (min(q[0] for q in bl), min(q[1] for q in bl), max(q[2] for q in bl), max(q[3] for q in bl))
            got = ((box[0] + box[2]) / 2, box[3])
            places[r] = got
            same = defaultdict(set)  # (one cell of one picture at two places in one frame; the mode-1 scissor's two passes share a place)
            for q in bl:
                same[q[5]].add((round(q[0]), round(q[3])))
            for cell, at in same.items():  # (the walking sheets' charas: i-mode's own multi-part animes reuse a cell on purpose)
                if cell is not None and len(at) > 1 and r in cells:
                    bad.append(("twice", tick, r, "the cell %s drawn at %d places: %s" % (cell, len(at), sorted(at)[:3])))
                    break
            if is3d.get(r) or is3d.get("view"):
                counts["3d"] += 1
                continue
            if r not in a[0] or load:
                counts["load"] += load
                continue
            pa, pb = anchor(a, r), anchor(b, r)
            if pa is None or pb is None:
                continue
            # (a jump of more than two cells in one tick -- the map's load, a teleport, a camera set -- is drawn without the
            # in-between: the frame may show either tick's place, never one between; M206: and the port's own cut rules, wanted())
            jump = abs(pb[0] - pa[0]) > 64 or abs(pb[1] - pa[1]) > 64
            wants = wanted(a, b, r, alpha) + ((pa, pb) if jump else ())
            if any(abs(a[1][k][0] - b[1][k][0]) > 64 or abs(a[1][k][1] - b[1][k][1]) > 64 for k in b[1] if k in a[1]):
                counts["load"] += 1  # (the camera set at a map's load: the frame lies under the load's fade, the offsets the map's
                continue             # first script sets slide in from the load's own; not ruled)
            counts["placed"] += 1
            if blocks is None:  # (no event data: the feet themselves)
                cands = (("bc", 0.0, 0.0),)
            else:
                # (the event's block, and every block an event of the game gives the picture drawn -- EVENT_ANIME_CHANGE gives a
                # chara another picture and block mid-map)
                pic = re.match(r"fldchr(\d+)_", pics.get(r, "") or "")
                blks = [blocks.get(b[0][r]["id"], 1)] + sorted(IMAGE_BLOCKS.get(int(pic.group(1)), ()) if pic else [])
                ans = (a[0][r]["anime"], b[0][r]["anime"])
                cands = tuple(dict.fromkeys([c for blk in dict.fromkeys(blks) for an in ans for c in parts_of(blk, an) + turned_parts(blk, an)] +
                                            ([c for blk in dict.fromkeys(blks) for an in ans for c in table_parts(int(pic.group(1)), blk, an)]
                                             if pic else [])))
                if not cands:
                    counts["no parts"] += 1
                    continue
            for q in bl:
                if q[0] > 640 or q[2] < 0 or q[1] > 384 or q[3] < 0:
                    counts["off screen"] += 1  # (not seen: a looping layer's far copy, a chara past the edge)
                    continue
                got = ((q[0] + q[2]) / 2, q[3])
                ok = False
                for want in wrapped(wants, is3d.get("wrap"), b[0][r]["layer"]):
                    for kind, cx, cy in cands:
                        if kind == "cc":  # (a turned part: the box's centre, M206)
                            ok = ok or (abs((q[0] + q[2]) / 2 - want[0] - cx) <= 0.6 and abs((q[1] + q[3]) / 2 - want[1] - cy) <= 0.6)
                            continue
                        g = got if kind == "bc" else (q[2] - (q[2] - q[0]) if not q[4] else q[2], q[1])
                        d = (g[0] - want[0], g[1] - want[1])
                        if kind == "tl" and q[4]:  # (mirrored: the box's right edge is the part's left one, mirrored)
                            d = (want[0] - q[2], g[1] - want[1])
                        # (a quad the mode-1 scissor cut -- forest / water, T64 -- keeps its x; its rows end at the cut)
                        dy_ok = abs(d[1] - cy) <= 0.6 or (q[6] and kind == "bc" and d[1] <= cy + 0.6)
                        ok = ok or (abs(d[0] - cx) <= 0.6 and dy_ok) or (kind == "bc" and q[4] and abs(d[0] + cx) <= 0.6 and dy_ok)
                d = (got[0] - wants[-1][0], got[1] - wants[-1][1])
                if not ok:
                    bad.append(("place", tick, r, "a quad's bottom centre %.1f,%.1f is %+.1f,%+.1f from the state's feet %.1f,%.1f (alpha %.2f); "
                                "the anime's parts: %s" % (got + d + wants[-1] + (alpha, [c[1:] for c in cands if c[0] == "bc"][:4]))))
                    break
        seen = {}
        for r, p in places.items():
            key = (pics.get(r), round(p[0]), round(p[1]))
            # (M206: two charas whose traced places differ that cross one pixel between two ticks -- 9:450's two jumpers at 240 Hz -- are
            # each held to the place rule; the look rule is for two charas the state puts on one place)
            if key[0] is not None and key in seen and r != seen[key] and not stacked(b[0], r, seen[key], key[0]) and \
                    (r not in b[0] or seen[key] not in b[0] or anchor(b, r) == anchor(b, seen[key])):
                bad.append(("look", tick, r, "the same picture %s as rec %d at %s" % (key[0], seen[key], key[1:])))
            seen[key] = r
        for r, cl in cells.items():
            c = b[0].get(r)
            if c is None:
                continue
            for col, row in cl:
                if row > 2 or col > 2:
                    continue
                if c["action"] == 3 and 1 <= c["anime"] <= 4 and a[0].get(r, c)["action"] == 3 and col != 0:
                    bad.append(("pose", tick, r, "standing (action 3, anime %d) drawn in step column %d" % (c["anime"], col)))
                if c["action"] == 6 and c["flags"] & 2:
                    stepcols[r].add(col)
                    stepticks[r].add(tick)
        if alpha == 0.0:
            for r, c in b[0].items():
                if (c["flags"] & 0xC00) != 0xC00 or r in boxes or c["look"] <= 0:
                    continue
                p = anchor(b, r)
                if p and 16 <= p[0] <= 624 and 48 <= p[1] <= 384:
                    gone[r] += 1
    for r in sorted(steppers):
        if len(stepticks[r]) >= 80 and not stepcols[r] >= {0, 1, 2}:  # (drawn stepping 80 ticks: more than two of the step's cycles)
            bad.append(("pose", -1, r, "steps in place (action 6) but drawn only in columns %s" % sorted(stepcols[r])))
    for r, n in gone.items():
        if n >= 2:
            missing[r] = n
    return bad, counts, missing


def main(argv):
    if len(argv) < 3:
        print(__doc__)
        return 2
    name = argv[argv.index("--name") + 1] if "--name" in argv else argv[1]
    expect = argv[argv.index("--expect-fail") + 1] if "--expect-fail" in argv else None
    blocks = None
    if "--events" in argv:  # (the map's chara events' anime blocks: "--events FILE --map CH:MAP")
        ch, mp = argv[argv.index("--map") + 1].split(":")[:2]
        blocks, want = {}, "event %s %s " % (ch, mp)
        for line in open(argv[argv.index("--events") + 1]):
            if line.startswith(want):
                m = re.match(r"event \d+ \d+ (-?\d+) at .* type 0 .* block (\d+) anime", line)
                if m:
                    blocks.setdefault(int(m.group(1)), int(m.group(2)))
                m = re.match(r"event \d+ \d+ (-?\d+) at .* type 0 .* image (\d+) palette (\d+) block", line)
                if m:
                    IMAGES.setdefault(int(m.group(1)), (int(m.group(2)), int(m.group(3))))
        for line in open(argv[argv.index("--events") + 1]):
            m = re.match(r"event \d+ \d+ -?\d+ at .* type 0 .* image (\d+) palette \d+ block (\d+) anime", line)
            if m:
                IMAGE_BLOCKS.setdefault(int(m.group(1)), set()).add(int(m.group(2)))
    bad, counts, missing = check(read_trace(argv[1]), read_sprites(argv[2]), blocks)
    rules = Counter(b[0] for b in bad)
    for rule in FAILING:
        for b in [b for b in bad if b[0] == rule][:3]:
            print("t118: %s %s: tick %d rec %d: %s" % (name, b[0], b[1], b[2], b[3]))
    for r, n in sorted(missing.items()):
        print("t118: %s missing (listed): rec %d not drawn on %d ticks inside the screen" % (name, r, n))
    print("t118: %s: %d frames, %d charas drawn, %d placed, %d in 3D views; %s" % (
        name, counts["frames"], counts["drawn"], counts["placed"], counts["3d"],
        ", ".join("%s %d" % kv for kv in sorted(rules.items())) or "0 findings"))
    if expect:
        if rules.get(expect, 0) == 0:
            print("t118: CANARY %s did not fail the %s rule" % (name, expect))
            return 1
        print("t118: canary %s: the %s rule fails as it must (%d)" % (name, expect, rules[expect]))
        return 0
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
