#!/usr/bin/env python3
"""check_row.py LOG... -- the battle's bottom row (PHASE2.md T22, Milestone 143) from FFD_ROW_LOG=1 runs.

Lines (game/battle_system.cpp, BattleGfx):
  rowframe <tick> <menu flag +0x6e0d> <ready: the acting member's gauge full> <open: BattleMenuDraw's command list> party_w=.. enemy_w=.. over=.. tgt=<0|1>
  (Milestone 145, T20) tgt = the original's target choice (+0x7c4c, no bottom message); rowwin W T <x> <w> <view w>: a target list window
  rowwin W <P|E|C> <x> <w> <view w> [open=..]     a window of the row (view pixels; P / E: the verified windows through the column map)
  rowtext <kind> <x> <y> <w> <text>               a text or picture inside P (P, gauge, mark), E, C (y: from the 640 x 384 frame's top)
  tri <clock +0x7dbc> <black> <column> <x> <y> <w> <cell> <cw|ccw>   (T27, M151) i-mode's triangle at the command window's bottom right:
                                                  icon_all 80 (black) / 64 (white), turned clockwise on column 1, counter-clockwise on column 2
  rowroom <room> <number gap> <fallback>          (T28, M151) this frame's room between texts and frames (inside the 3-line border)
  rowspan E 0 <w> <view w>                        (T28) the enemy window reaching over the command window's place while no list is open
  topbar <view w> <h> <lines> / toptext <x> <y> <w> <h> <text> / topicon <x> <y> <w> <h>   (T28) the top bar and what is centred in it
  (Milestone 144, the sub-menus in the bar: game/battle_system.cpp DrawBarList)
  rowwin W S <x> <w> <view w>                      the list window in the bar; rowtext S .. its texts
  bar <k> <page> <n> <sel> <first> <last> <cols> <hand list> <bottom> <clock +0x7dbc>   the shown entries first..last of n, the chosen one
  arrow <0 up|1 down> <lit> <x> <y>                i-mode's arrow where rows are hidden
  rowplan <bar top> <pad> <step> <bottom> <field end> <command need>   (T29, M152) the bar's top, the first row's place under the 3-line border, the one
                                                  step of every window's rows, the view's bottom, the battlefield's end (from the 640 x 384 frame's top)

  rowplan .. <enemy pad> <enemy step> <digit ink top>   (T117, M191) the other windows' plan (the party's: its own rows), the digits' ink row
  atbrow <row> <x> <y> <len> <text y> <right limit> <name room>   (T117, M191) the ATB gauge's i-mode frame (J3): its place, its length, the
                                                  row's text line, the party window's inside right edge - room, the names' room from the left
  atbfill <row> <edge|core> <x> <y> <w> <h> <rgba> <verified w> <bar w> <inside>   a verified fill drawn inside the frame

Checks:
  windows   the party / enemy / command windows keep one place in a run per view width (T110, M191: no turn, list or menu moves
            them -- the command window's width no longer follows the acting member's list); M193: the enemy window two (with / without
            the command list: then it runs over the command window's place), the party window one
  enemy     (M193, T110 (5)) rowenemy <name x> <name room> <a name too long 0|1> <merged 0|1> <count right>: merged exactly while the
            list is closed; the counts' right edge one place per run and view width (FFD_ROW_CANARY=bounce fails), two (merged / not)
            only in a fight with a too-long name; a name never runs to its count
  cut       (M193, THE BAR'S LISTS) rowcut <E|S> <x> <y> <room> <off px> <hovered> <full>|<shown>: whole letters only (off a multiple of
            12, the shown text = the letters from off / 12 that fit; =halfglyph fails), never wider than the room; a list row scrolls only
            with the hand on it (=allscroll fails); rowhelp <prev> <next> ..: a help page starts and ends at a space / line end / the text's
            ends (=midword fails); no command clipped
  cmdfit    (M195, T132) rowcmdfit <turn> <member> <x> <w> <widest> <room>: the command window and the enemy window beside it one place per
            turn (=cmdbounce fails), the room after the turn's widest command TEXT ROOM exactly (=cmdwide fails), no drawn command wider
            (=cmdtight fails); in the merged window the counts stay at the turn's column (=bounce fails)
  onecol    (M195, T133) rowcol <column> <hand x> <number right> <room>: one column in every bar list (=twocol fails)
  helpw     (M195, T131) rowhelp's right limit = the number edge (=helpshort fails)
  atb       (T117, M191) every gauge: its last column `room` inside the party window's right frame and as far as the names are from its left
            one; its 7 rows on the row's digits (gauge top = text line + the digits' ink top); its length whole i-mode px, >= 32 (caps + 10),
            the same in every frame; the rows one pitch apart (every gap equal); each fill from column 3 inside, edge rows 2..4 / core row 3,
            never longer than the verified length scaled to the inside (floored to i-mode px) nor the inside; each (edge, core) colour pair one
            of the verified code's (ready / Haste / normal / Slow / charging)
  shown     the command window only in frames whose original state has the list open (rowframe open = 1, menu flag and a full gauge)
  room      in each window, texts on one line at least `room` apart (rowroom: 12..4 view px, 2 only in fallback 2) and border + room from
            the window's left / right edge (the acting name's yellow copy 1 px up-left is one text; the seven status marks are one column;
            in fallback >= 1 the marks lie over the number / gauge columns, not checked)
  blink     (T27) the triangle black (cell 80) exactly while bit 3 of the battle's clock is clear, else white (cell 64), turned cw on column 1
            and ccw on column 2, inside the command window's border + room, over no command text; every (column, colour) pair seen
  gap       (T28) the bar covered from 0 to the view's width by the windows (no black gap): E (or its span) | C | P, neighbours sharing a border
  top       (T28) the top bar's text (with its icon) centred: the room above the letters equals the room below (+-2 view px = 1 i-mode px)
            inside the 3-line border, and left equals right (+-2)
  bar       every text / arrow of the list window inside the bar (y >= 0x113, its 20 px cell above the view's bottom); the chosen entry shown;
            an up arrow exactly when entries are hidden above, a down arrow exactly when below, lit while bit 3 of the clock is clear
            (both seen); every long list (more entries than shown) had its last entry chosen in the run (every entry reachable)
  plan      (T29) no black band: the bar's top at the field's end (at most 1 px above it, the i-mode pixel grid; never below); the first
            row's yellow copy (one i-mode px above its text: M156) at least 4 (2 i-mode px, the user's guide) under the 3-line border; every text of
            P / E / C / S on a row line bar + 6 + pad + floor(k * step / 2) * 2 (row k level in every window; step 21 = the original's 0x15,
            the guide's, or one even step); the last row's descenders inside the box
  target    (T20) during a target choice no target list window (rowwin W T) and the bottom row as it is: the party and the enemy window
            both drawn (in their one place: "windows"); with --need-target at least one target frame in the run
Exit 1 on any failure (the first ones printed).
"""
import re
import sys

ROOM = 12
BORDER = 6
# T117: the verified DrawPlayerParamWindow's (edge, core) colours (game/battle_windows.cpp)
ATB_COLOURS = {("283090ff", "f8e000ff"): "ready", ("b41818ff", "f83030ff"): "haste", ("d0d0d0ff", "f8f8f0ff"): "normal",
               ("10a0a0ff", "28f8f8ff"): "slow", ("00f878ff", "f8f8f8ff"): "charging"}


def check(paths, need_target=False):
    bad = []
    frames = 0
    tframes = 0
    places = {}
    tri_seen = set()
    tri_pairs = set()
    arrow_seen = set()
    atb_len, atb_seen = {}, set()
    lists = {}  # (path, k, page, n, hand list) -> [longer than shown, last entry chosen]
    for path in paths:
        cur = None
        items = []
        wins = {}
        tris = []
        bars = []
        arrows = []
        room = [ROOM, 14, 0]
        span = None
        tops = []
        plan = None
        atbs, atbf = [], []
        enemy, cuts, helps, rcols = None, [], [], []
        cmdfit = None

        def finish():
            nonlocal tframes
            if cur is None:
                return
            if "T" in wins:
                bad.append("%s tick %s: a target list window drawn" % (path, cur[0]))
            if cur[4]:
                tframes += 1
                for k in ("P", "E"):
                    if k not in wins:
                        bad.append("%s tick %s: target choice without the %s window" % (path, cur[0], "party" if k == "P" else "enemy"))
            seq = cmdfit[0] if cmdfit else 0
            for k, w in wins.items():
                if k in ("P", "E", "C"):
                    # (T110, M191: one place per view width; M193: E has two -- merged / not; M195, T132: the command window and the enemy
                    #  window beside it one place per TURN -- rowcmdfit's turn -- the merged window and the party window one per run)
                    turn = seq if k == "C" or (k == "E" and "C" in wins) else None
                    key = (path, k, w[2], k == "E" and "C" in wins, turn)
                    if places.setdefault(key, (w[0], w[1])) != (w[0], w[1]):
                        bad.append("%s tick %s: window %s at %s, before at %s (moved%s)" % (path, cur[0], k, (w[0], w[1]), places[key],
                                   " inside one member's turn" if turn is not None else ""))
            # (M195, T132 "cmdfit": the command window as wide as its member's widest command + TEXT ROOM (6 i-mode px) exactly, every
            #  drawn command within that widest room, one member per turn)
            if cmdfit and "C" in wins:
                _, actor, cx, cw, widest, croom = cmdfit
                cwin = wins["C"]
                if (cwin[0], cwin[1]) != (cx, cw):
                    bad.append("%s tick %s: rowcmdfit's window %s, drawn at %s" % (path, cur[0], (cx, cw), cwin[:2]))
                tx = cwin[0] + BORDER + croom + 34
                after = cwin[0] + cwin[1] - BORDER - (tx + widest)
                if after != ROOM:
                    bad.append("%s tick %s: the command window's room after its widest command %g, TEXT ROOM is %d (cmdfit)" % (path, cur[0], after, ROOM))
                for it in items:
                    if it[0] == "C" and it[3] + 2 > widest:
                        bad.append("%s tick %s: a command %g wide past the turn's widest %g (cmdfit)" % (path, cur[0], it[3] + 2, widest))
                ak = (path, "turn", seq)
                if places.setdefault(ak, actor) != actor:
                    bad.append("%s tick %s: turn %d decided by member %d, now %d" % (path, cur[0], seq, places[ak], actor))
            # (M195, T133 "onecol": one name column in every bar list; T131 "helpw": the help line wraps exactly at the number edge)
            if rcols:
                if any(r[0] != 0 for r in rcols) or len({r[1] for r in rcols}) > 1:
                    bad.append("%s tick %s: the bar list not one name column %s (onecol)" % (path, cur[0], sorted({(r[0], r[1]) for r in rcols})))
                for h in helps:
                    if h[3] is not None and h[3] != rcols[0][2]:
                        bad.append("%s tick %s: the help line ends at %g, the number edge at %g (helpw)" % (path, cur[0], h[3], rcols[0][2]))
            if "C" in wins and not (cur[3] and cur[1] and cur[2]):
                bad.append("%s tick %s: the command window drawn while the original's list is not open (flag %d ready %d open %d)" % (path, cur[0], cur[1], cur[2], cur[3]))
            if cur[3] and "C" not in wins:
                bad.append("%s tick %s: the list is open but no command window" % (path, cur[0]))
            R = room[0]
            if R < (2 if room[2] >= 2 else 4):
                bad.append("%s tick %s: room %d" % (path, cur[0], R))
            if "P" in wins and ("E" in wins or span):
                vw = wins["P"][2]
                segs = sorted([(0, span[0] if span and "C" not in wins else wins["E"][1] if "E" in wins else 0), (wins["P"][0], wins["P"][0] + wins["P"][1])]
                              + ([(wins["C"][0], wins["C"][0] + wins["C"][1])] if "C" in wins else []))
                reach = 0
                for a, b in segs:
                    if a > reach:
                        bad.append("%s tick %s: a black gap in the bar at x %d..%d" % (path, cur[0], reach, a))
                    reach = max(reach, b)
                if reach < vw:
                    bad.append("%s tick %s: the bar ends at %d of %d" % (path, cur[0], reach, vw))
            for tb in tops:
                vw, h, lines, its = tb
                if not its:
                    continue
                x0 = min(i[0] for i in its); x1 = max(i[0] + i[2] for i in its)
                ts = [i for i in its if i[4] == "t"]
                y0 = min(i[1] for i in ts) if ts else min(i[1] for i in its)
                y1 = max(i[1] + i[3] for i in ts) if ts else max(i[1] + i[3] for i in its)
                above, below = y0 - BORDER, h - BORDER - y1
                if abs(above - below) > 2 or above < 2:
                    bad.append("%s tick %s: the top bar's text %d above, %d below" % (path, cur[0], above, below))
                if abs(x0 - (vw - x1)) > 2:
                    bad.append("%s tick %s: the top bar's text %d from the left, %d from the right" % (path, cur[0], x0, vw - x1))
            for k in ("P", "E", "C", "S"):
                if k not in wins:
                    continue
                left, right = wins[k][0] + BORDER, wins[k][0] + wins[k][1] - BORDER
                mine = [i for i in items if i[0] == k and not (room[2] >= 1 and i[4] == "<mark>")]  # (fallback >= 1: the marks lie over the columns)
                # (M156: a chosen row's yellow copy -- the same text one i-mode px up-left -- has the room of its text)
                mine = [i for i in mine if not any(o is not i and o[4] == i[4] and 0 < o[1] - i[1] <= 2 and 0 < o[2] - i[2] <= 2 for o in mine)]
                if k == "C":
                    for t in tris:
                        if t[3] + t[5] > right - R + 0.5:
                            bad.append("%s tick %s: the triangle's right edge %d past the command window's room (%d)" % (path, cur[0], t[3] + t[5], right - R))
                        for it in mine:
                            if it[2] < t[4] + 16 and t[4] < it[2] + 18 and it[1] < t[3] + t[5] and t[3] < it[1] + it[3]:
                                bad.append("%s tick %s: the triangle covers '%s'" % (path, cur[0], it[4]))
                rows = {}
                for it in mine:
                    rows.setdefault(round(it[2] / 4), []).append(it)
                for row in rows.values():
                    row.sort(key=lambda i: i[1])
                    merged = []
                    for it in row:
                        if merged and it[4] == merged[-1][4] and abs(it[1] - merged[-1][1]) <= 2:
                            merged[-1] = it  # the yellow copy (M156: one i-mode px up-left, the user's guide): the room is the text's
                            continue
                        if merged and it[4] == "<mark>" and merged[-1][4] == "<mark>":
                            merged[-1] = (k, merged[-1][1], merged[-1][2], it[1] + it[3] - merged[-1][1], "<mark>")
                            continue
                        merged.append(it)
                    for a, b in zip(merged, merged[1:]):
                        # (T110, M191: in the enemy box the name's 1-px shadow counts -- the box is sized to the longest name with its shadow)
                        if b[1] - (a[1] + a[3] + (2 if k == "E" else 0)) < R:
                            bad.append("%s tick %s: %s '%s' and '%s' %d apart" % (path, cur[0], k, a[4], b[4], b[1] - (a[1] + a[3])))
                    if merged and merged[0][1] - left < R and merged[0][4] != "<hand>":
                        bad.append("%s tick %s: %s '%s' %d from the left frame" % (path, cur[0], k, merged[0][4], merged[0][1] - left))
                    if merged and right - (merged[-1][1] + merged[-1][3]) < R:
                        bad.append("%s tick %s: %s '%s' %d from the right frame" % (path, cur[0], k, merged[-1][4], right - merged[-1][1] - merged[-1][3]))
            if atbs:
                ink = plan[8] if plan is not None and len(plan) > 8 else 0
                ys = {}
                for a in atbs:
                    r, x, y, ln, ty, lim, nroom = a
                    if x + ln != lim:
                        bad.append("%s tick %s: gauge %d ends at %g, the party window's room ends at %g" % (path, cur[0], r, x + ln, lim))
                    if "P" in wins and abs((wins["P"][0] + wins["P"][1] - BORDER - (x + ln)) - nroom) > 0.01:
                        bad.append("%s tick %s: gauge %d is %g from the right frame, the names %g from the left" % (path, cur[0], r, wins["P"][0] + wins["P"][1] - BORDER - x - ln, nroom))
                    if y != ty + ink:
                        bad.append("%s tick %s: gauge %d top %g, its row's digits' ink at %g" % (path, cur[0], r, y, ty + ink))
                    nums = [i for i in items if i[0] == "P" and i[4].isdigit() and abs(i[2] - ty) < 6]
                    if any(i[2] != ty for i in nums):
                        bad.append("%s tick %s: gauge %d level with %g, its numbers at %s" % (path, cur[0], r, ty, sorted({i[2] for i in nums})))
                    if ln % 2 or ln < 32:
                        bad.append("%s tick %s: gauge %d length %g" % (path, cur[0], r, ln))
                    gkey = (path, "gauge", wins["P"][2] if "P" in wins else 0)
                    if atb_len.setdefault(gkey, ln) != ln:
                        bad.append("%s tick %s: gauge length %g, before %g" % (path, cur[0], ln, atb_len[gkey]))
                    ys[r] = y
                rs = sorted(ys)
                gaps = {(ys[b] - ys[a]) / (b - a) for a, b in zip(rs, rs[1:])}
                if len(gaps) > 1:
                    bad.append("%s tick %s: the gauges' rows not evenly spaced %s" % (path, cur[0], [ys[r] for r in rs]))
                for f in atbf:
                    r, kind, x, y, w, h, c, wv, bw, inner = f
                    a = [g for g in atbs if g[0] == r]
                    if not a:
                        bad.append("%s tick %s: a fill on row %d without its frame" % (path, cur[0], r))
                        continue
                    gx, gy = a[-1][1], a[-1][2]
                    want_y, want_h = (gy + 4, 6) if kind == "edge" else (gy + 6, 2)
                    if x != gx + 6 or y != want_y or h != want_h:
                        bad.append("%s tick %s: gauge %d's %s fill at %g,%g h %g (want %g,%g h %g)" % (path, cur[0], r, kind, x, y, h, gx + 6, want_y, want_h))
                    if w > min(inner, (wv * inner // bw) // 2 * 2) + 0.01 or w % 2:
                        bad.append("%s tick %s: gauge %d's fill %g long, the verified %d of %d is %g of %g" % (path, cur[0], r, w, wv, bw, (wv * inner // bw) // 2 * 2, inner))
                for e, co in zip([f for f in atbf if f[1] == "edge"], [f for f in atbf if f[1] == "core"]):
                    if (e[6], co[6]) not in ATB_COLOURS:
                        bad.append("%s tick %s: gauge %d's colours %s / %s are none of the verified pairs" % (path, cur[0], e[0], e[6], co[6]))
                    atb_seen.add(ATB_COLOURS.get((e[6], co[6]), "?"))
            if plan is not None:
                top, pad, step, bottom, field = plan[:5]
                if not (0 <= field - top < 2):
                    bad.append("%s tick %s: the bar's top %g, the field ends at %g (a band between them)" % (path, cur[0], top, field))
                # (M156, the user's guide: the original's step 21 allowed -- row k at k * 21 floored to the i-mode grid -- and the yellow copy
                #  2 i-mode px under the border, as the guide's "Augustin")
                if step % 2 or pad % 2 or step < 16 or (len(plan) > 7 and (plan[7] % 2 or plan[6] % 2)):  # (T117: one even pitch, never 21)
                    bad.append("%s tick %s: the rows' step %g / pad %g not whole i-mode px" % (path, cur[0], step, pad))
                first = top + BORDER + pad
                if first - 2 - (top + BORDER) < 4:
                    bad.append("%s tick %s: the first row %g under the border (the yellow copy's top under 2 i-mode px)" % (path, cur[0], first - top - BORDER))
                efirst, estep = (top + BORDER + plan[6], plan[7]) if len(plan) > 7 else (first, step)
                for it in items:
                    if it[0] not in ("P", "E", "C", "S") or it[4] in ("<mark>", "<gauge>"):
                        continue
                    if any(o is not it and o[0] == it[0] and o[4] == it[4] and abs(o[1] - it[1] - 1) < 1.5 and abs(o[2] - it[2] - 1) < 1.5 for o in items):
                        continue  # (the chosen row's yellow copy, 1 px up-left of its text)
                    first, step = (top + BORDER + pad, plan[2]) if it[0] == "P" else (efirst, estep)  # (T117: the party's rows over its slots)
                    k = (it[2] - first) / step
                    on_line = any(abs(it[2] - first - (k2 * step // 2) * 2) < 0.01 for k2 in range(0, 8))
                    if not on_line or k < -0.5:
                        bad.append("%s tick %s: %s '%s' at y %g, off the row lines %g + k * %g" % (path, cur[0], it[0], it[4], it[2], first, step))
                    elif it[2] + 18 > bottom - BORDER:
                        bad.append("%s tick %s: %s '%s' at y %g: its descenders under the box's border (%g)" % (path, cur[0], it[0], it[4], it[2], bottom - BORDER))
            for b in bars:
                k, page, n, sel, first, last, cols, hl, bottom, clock = b
                key = (path, k, page, n, hl)
                lists.setdefault(key, [False, False])
                if last - first + 1 < n:
                    lists[key][0] = True
                if sel == n - 1:
                    lists[key][1] = True
                if not first <= sel <= last:
                    bad.append("%s tick %s: list %d: the chosen entry %d not shown (%d..%d)" % (path, cur[0], k, sel, first, last))
                for it in [i for i in items if i[0] == "S"] + [("S", a[2], a[3], 16, "arrow") for a in arrows]:
                    if it[2] < 0x110 or it[2] + 20 > bottom:
                        bad.append("%s tick %s: list %d: '%s' at y %d, outside the bar (0x110 .. %d)" % (path, cur[0], k, it[4], it[2], bottom))
                ups, downs = [a for a in arrows if a[0] == 0], [a for a in arrows if a[0] == 1]
                if bool(ups) != (first > 0) or bool(downs) != (last < n - 1):
                    bad.append("%s tick %s: list %d: arrows up %d down %d for entries %d..%d of %d" % (path, cur[0], k, len(ups), len(downs), first, last, n))
                for a in arrows:
                    if bool(a[1]) != (((clock >> 3) & 1) == 0):
                        bad.append("%s tick %s: arrow lit %d at clock %d" % (path, cur[0], a[1], clock))
                    arrow_seen.add(a[1])
            # (M193, T110 (5): the enemy names' column and the counts -- one place per fight unless a name is too long, then exactly two
            #  following the command list; the names cut at whole letters)
            if enemy is not None:
                ex, eroom, elong, merged, cnow = enemy
                vw = wins["E"][2] if "E" in wins else 0
                if merged != (0 if cur[3] else 1):
                    bad.append("%s tick %s: rowenemy merged %d with the list open %d" % (path, cur[0], merged, cur[3]))
                for it in items:
                    if it[0] != "E" or not it[4].strip().isdigit():
                        continue
                    ck = (path, "count", vw, merged if elong else 0, cmdfit[0] if cmdfit else 0)  # (M195: one per turn, T132)
                    if not elong and merged and cmdfit and it[1] + it[3] != cmdfit[2] - room[0]:  # (the turn's window's count column)
                        bad.append("%s tick %s: an enemy count's right edge at %g in the merged window, its column ends at %g (it bounces)" % (
                            path, cur[0], it[1] + it[3], cmdfit[2] - room[0]))
                    if places.setdefault(ck, it[1] + it[3]) != it[1] + it[3]:
                        bad.append("%s tick %s: an enemy count's right edge at %g, before %g (%s)" % (path, cur[0], it[1] + it[3], places[ck],
                                   "it bounces with the command list" if not elong else "moved"))
                    if not elong or not merged:
                        for nm in items:
                            if nm[0] == "E" and not nm[4].strip().isdigit() and abs(nm[2] - it[2]) < 2 and nm[1] + nm[3] + 2 + ROOM // 2 > it[1]:
                                bad.append("%s tick %s: the enemy name '%s' runs to its count" % (path, cur[0], nm[4]))
            for c in cuts:
                win, x, y, room_, off, hov, full, shown = c
                n = int((room_ + 2) // 12)
                if off % 12:
                    bad.append("%s tick %s: %s '%s' scrolled %d px: part of a letter at the edge" % (path, cur[0], win, full, off))
                elif full[off // 12: off // 12 + n] != shown:
                    bad.append("%s tick %s: %s '%s' shown as '%s' (%d whole letters from %d)" % (path, cur[0], win, full, shown, n, off // 12))
                if len(shown) * 12 - 2 > room_:
                    bad.append("%s tick %s: %s '%s' wider than its room %g" % (path, cur[0], win, shown, room_))
                if win == "S" and off and not hov:
                    bad.append("%s tick %s: the list row '%s' scrolls without the hand on it" % (path, cur[0], full))
            for prev, nxt, page, _ in helps:
                if nxt not in (-1, 32, 10) or prev not in (-1, 32, 10):
                    bad.append("%s tick %s: the help page '%s' cut inside a word" % (path, cur[0], page))
            for t in tris:
                want = ((t[0] >> 3) & 1) == 0
                if bool(t[1]) != want:
                    bad.append("%s tick %s: the triangle %s at clock %d" % (path, cur[0], "black" if t[1] else "white", t[0]))
                if t[6] != (80 if t[1] else 64) or t[7] != ("cw" if t[2] == 0 else "ccw"):
                    bad.append("%s tick %s: the triangle cell %d turned %s on column %d" % (path, cur[0], t[6], t[7], t[2] + 1))
                tri_seen.add(t[1])
                tri_pairs.add((t[2], t[1]))

        for line in open(path, errors="replace"):
            if line.startswith("rowframe "):
                finish()
                f = line.split()
                tg = [x for x in f if x.startswith("tgt=")]
                cur = (f[1], int(f[2]), int(f[3]), int(f[4]), int(tg[0][4:]) if tg else 0)
                items, wins, tris, bars, arrows = [], {}, [], [], []
                room, span, tops, plan = [ROOM, 14, 0], None, [], None
                atbs, atbf = [], []
                enemy, cuts, helps, rcols = None, [], [], []
                cmdfit = None
                frames += 1
            elif cur is None:
                continue
            elif line.startswith("rowwin W "):
                f = line.split()
                wins[f[2]] = (float(f[3]), float(f[4]), float(f[5]))
            elif line.startswith("rowtext "):
                m = re.match(r"rowtext (\S+) (-?\d+) (-?\d+) (\d+) ?(.*)", line.rstrip("\n"))
                if not m:
                    continue
                kind, x, y, w, t = m.group(1), float(m.group(2)), float(m.group(3)), float(m.group(4)), m.group(5)
                win = "P" if kind in ("P", "gauge", "mark") else kind
                if kind == "mark":
                    t = "<mark>"
                elif kind == "gauge":
                    t = "<gauge>"
                elif kind == "C":
                    if "(clipped)" in t:  # (M193, T110 (2): the command window holds every command whole)
                        bad.append("%s tick %s: the command '%s' clipped" % (path, cur[0], t))
                    t = "cmd%d" % len([i for i in items if i[0] == "C"])
                items.append((win, x, y, w, t))
            elif line.startswith("bar "):
                bars.append(tuple(int(float(x)) for x in line.split()[1:11]))
            elif line.startswith("arrow "):
                f = line.split()
                arrows.append((int(f[1]), int(f[2]), float(f[3]), float(f[4])))
            elif line.startswith("tri "):
                f = line.split()
                tris.append((int(f[1]), int(f[2]), int(f[3]), float(f[4]), float(f[5]), float(f[6]), int(f[7]), f[8]))
            elif line.startswith("rowroom "):
                f = line.split()
                room = [float(f[1]), float(f[2]), int(f[3])]
            elif line.startswith("rowplan "):
                plan = tuple(float(x) for x in line.split()[1:10])
            elif line.startswith("atbrow "):
                atbs.append(tuple(float(x) for x in line.split()[1:8]))
                atbs[-1] = (int(atbs[-1][0]),) + atbs[-1][1:]
            elif line.startswith("atbfill "):
                f = line.split()
                atbf.append((int(f[1]), f[2], float(f[3]), float(f[4]), float(f[5]), float(f[6]), f[7], int(f[8]), int(f[9]), float(f[10])))
            elif line.startswith("rowenemy "):
                f = line.split()
                enemy = (float(f[1]), float(f[2]), int(f[3]), int(f[4]), float(f[5]))
            elif line.startswith("rowcut "):
                m = re.match(r"rowcut (\S) (-?\d+) (-?\d+) (\d+) (-?\d+) (\d) (.*)\|(.*)$", line.rstrip("\n"))
                if m:
                    cuts.append((m.group(1), float(m.group(2)), float(m.group(3)), float(m.group(4)), int(m.group(5)), int(m.group(6)), m.group(7), m.group(8)))
            elif line.startswith("rowhelp "):
                f = line.rstrip("\n").split(" ", 5)
                helps.append((int(f[1]), int(f[2]), f[5] if len(f) > 5 else "", float(f[4]) if len(f) > 4 else None))
            elif line.startswith("rowcol "):
                f = line.split()
                rcols.append((int(f[1]), float(f[2]), float(f[3]), float(f[4])))
            elif line.startswith("rowcmdfit "):
                f = line.split()
                cmdfit = (int(f[1]), int(f[2]), float(f[3]), float(f[4]), float(f[5]), float(f[6]))
            elif line.startswith("rowspan E "):
                f = line.split()
                span = (float(f[3]), float(f[4]))
            elif line.startswith("topbar "):
                f = line.split()
                tops.append((float(f[1]), float(f[2]), int(f[3]), []))
            elif line.startswith("toptext ") and tops:
                f = line.split()
                tops[-1][3].append((float(f[1]), float(f[2]), float(f[3]), float(f[4]), "t"))
            elif line.startswith("topicon ") and tops:
                f = line.split()
                tops[-1][3].append((float(f[1]), float(f[2]), float(f[3]), float(f[4]), "i"))
        finish()
    if need_target and tframes == 0:
        bad.append("no target choice frame (tgt=1) in the run")
    if frames == 0:
        bad.append("no rowframe lines (FFD_ROW_LOG unset?)")
    for key, (long_, reached) in sorted(lists.items()):
        if long_ and not reached:
            bad.append("%s: list %d (page %d, %d entries) never reached its last entry" % (key[0], key[1], key[2], key[3]))
    if arrow_seen and arrow_seen != {0, 1}:
        bad.append("the arrows never %s" % ("black" if 1 in arrow_seen else "white"))
    if tri_seen and tri_seen != {0, 1}:
        bad.append("the triangle never %s" % ("white" if 1 in tri_seen else "black"))
    cols = {c for c, _ in tri_pairs}
    for c in cols:
        for b in (0, 1):
            if (c, b) not in tri_pairs:
                bad.append("the triangle never %s on column %d" % ("black" if b else "white", c + 1))
    for b in bad[:12]:
        print("FAIL", b)
    print("check_row: %d frames (%d target), %d windows' places, triangle %s, %d bar lists (%d long), arrows %s, gauges %s: %s" % (
        frames, tframes, len(places), sorted(tri_seen), len(lists), sum(1 for v in lists.values() if v[0]), sorted(arrow_seen), sorted(atb_seen),
        "FAILED (%d)" % len(bad) if bad else "ok"))
    return 1 if bad else 0


if __name__ == "__main__":
    args = sys.argv[1:]
    sys.exit(check([a for a in args if a != "--need-target"], "--need-target" in args))
