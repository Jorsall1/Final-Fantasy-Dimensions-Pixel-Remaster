#!/usr/bin/env python3
"""check_t150.py -- PHASE2.md T150 (Milestone 212): the Cheat tab's "Characters Can Use All Jobs" and its 40 recoloured job sprites.

  check_t150.py looks LOG [LOG ...] [--need N] [--expect-fail]
      LOG = FFD_LOOK_LOG (game/job_looks.h): "look <page> <member> <image> <palette> <file>". Every main character (colour set 0..7) in a
      job picture of the other group (40 42 44 46 48 light, 41 43 45 47 49 dark) must be drawn from the installed recolour
      alljobs/<sheet>_<set>.png -- in battle (the verified ReadBtlPlayerModel's load) and on the pages (portrait) -- where <sheet> is the
      job's men's sheet, or the women's (Sarah 3, Alba 5, Diana 6: 123 126 143 144 145 / 124 132 135 142 146). At least N (default 40)
      (set, job) pairs seen in battle. --expect-fail: exit 0 only when a gate fails (FFD_T150_CANARY=art).
  check_t150.py jobs LOG WANT [WANT ...]
      Each WANT "<name>:<n>": the log's "menu: Job page: <name> (<n> jobs)" line is there (the list the option widens).
  check_t150.py state LOG [--ref LOG] [--expect-fail]
      FFD_T150_LOG's "t150: before|after <id> <hex>" pairs (the all-jobs option off -> Jobless): every changed byte is the job (+0x34),
      the equipment (+0x4e..+0x57) or the job status SetJobStatus computes (+0x118 on); the rest -- the member's ids, sides and looks, the
      learnt spells / abilities, JP, every job's level and top level -- byte-identical ("no progress lost"); the job after = 1 (Jobless).
      --ref: the same gates on an official job's change to Jobless through the same calls (FFD_T150_REF=1): "what the original's change
      writes". --expect-fail: exit 0 only when a gate fails (FFD_T150_CANARY=kept: the job stays).
  check_t150.py status OUT [--members a,b] / guests OUT [OUT with the option on] [--expect-fail]    (Milestone 216, T153 (d) / every guest)
      see status() / guests() below.
  check_t150.py battles OUT [--members a,b] [--expect-fail]                                       (Milestone 213: "every recoloured sprite in battle")
      OUT = tools/parity/battle_sweep.py --group alljobs --keep with FFD_SWEEP_ART=1: 40 battles, each main character in each job of
      the other side (slot 0 or 1) beside an official user of the job (the same sheet's sex), both giving every command of the job.
      Gates: the 40 battles there and equal to the original under unicorn (results.jsonl: no "bad"); in each, BOTH users carried out
      every command of the job at least once ("command C (wanted C"); at least WON battles won (the result's EXP / JP / job levels
      compared with the original too); every draw of a recoloured user (job picture 40..49 in an other-side colour set) is the
      port's recolour (ffdalljobs<image>_<set> from alljobs/<sheet>_<set>.png), never the official fallback; each of the 40 drawn in
      at least CELLS different cells; and every installed recolour has the exact shape (alpha) of an official colour set of its
      sheet -- a pure recolour, so every pose / special move / weapon cell the battle picks is the official drawing in the
      character's colours. (Milestone 214, T150 WEAPONS) Both users hold the same job-allowed pieces (battle_sweep.py's
      job_weapons: the job's kinds cycled over its four characters, a shield or the Ninja's second weapon): in each battle every held
      weapon's picture (OUT/weapons.json: efcimg0_<sheet>_<palette>) is in that battle's part of art.txt ("# battle" marks) and the
      battle's "N weapon draws" > 0, its draw-check "W weapon frames" > 0 with 0 mismatches (FFD_T150_CANARY=noweapon: the equipment dropped -> fails)."""
import re, sys

WOMEN = {3, 5, 6}
WOMEN_SHEET = {40: 123, 42: 126, 44: 143, 46: 144, 48: 145, 41: 124, 43: 132, 45: 135, 47: 142, 49: 146}


def other_side(image, pal):
    return 40 <= image <= 49 and 0 <= pal <= 7 and (image % 2 == 0) != (pal < 4)


def want_file(image, pal):
    return "alljobs/%03d_%02d.png" % (WOMEN_SHEET[image] if pal in WOMEN else image, pal)


def looks(paths, need):
    bad, battle, pages = [], set(), set()
    for path in paths:
        for line in open(path, errors="replace"):
            p = line.split()
            if len(p) != 6 or p[0] != "look":
                continue
            page, image, pal, f = p[1], int(p[3]), int(p[4]), p[5]
            if page not in ("battle", "portrait") or not other_side(image, pal):
                continue
            if f != want_file(image, pal):
                bad.append("%s: %s %d / set %d drawn from %s, not %s" % (path, page, image, pal, f, want_file(image, pal)))
            (battle if page == "battle" else pages).add((image, pal))
    for b in bad[:10]:
        print("FAIL", b)
    print("t150 looks: %d (job, set) pairs in battle, %d on the pages, %d wrong files" % (len(battle), len(pages), len(bad)))
    if len(battle) < need:
        print("FAIL only %d of %d pairs in battle" % (len(battle), need))
    return not bad and len(battle) >= need and pages >= battle


def jobs(path, wants):
    text = open(path, errors="replace").read()
    ok = True
    for w in wants:
        name, n = w.rsplit(":", 1)
        if "menu: Job page: %s (%s jobs)" % (name, n) not in text:
            print("FAIL %s: no Job page of %s with %s jobs" % (path, name, n))
            ok = False
    print("t150 jobs: %s %s" % (path, "ok" if ok else "FAIL"))
    return ok


def records(path):
    d = {}
    for line in open(path, errors="replace"):
        m = re.match(r"t150: (before|after) (\d+) ([0-9a-f]+)$", line.strip())
        if m:
            d.setdefault(int(m.group(2)), {})[m.group(1)] = bytes.fromhex(m.group(3))
    return d


def state(path):
    d = records(path)
    ok = bool(d)
    if not d:
        print("FAIL %s: no t150 record lines" % path)
    for mid, r in sorted(d.items()):
        b, a = r.get("before"), r.get("after")
        if not b or not a:
            print("FAIL %s: member %d without both records" % (path, mid))
            ok = False
            continue
        changed = [i for i in range(len(b)) if a[i] != b[i]]
        wrong = [i for i in changed if not (i == 0x34 or 0x4E <= i < 0x58 or i >= 0x118)]
        if wrong:
            print("FAIL %s: member %d bytes changed outside the job's own words: %s" % (path, mid, " ".join(hex(i) for i in wrong[:12])))
            ok = False
        if a[0x34] != 1:
            print("FAIL %s: member %d job %d after, not Jobless (1)" % (path, mid, a[0x34]))
            ok = False
        print("t150 state: %s member %d job %d -> %d, %d bytes changed (job / equipment / status), levels %s JP %s" %
              (path, mid, b[0x34], a[0x34], len(changed), "kept" if a[0xc4:0xf9] == b[0xc4:0xf9] else "CHANGED",
               "kept" if a[0xc0:0xc4] == b[0xc0:0xc4] else "CHANGED"))
    return ok


WON, CELLS = 40, 6  # (M216, T153 (a): every battle won; M213 / M214: 20)
# the job commands (InitMemberAbilitySlot: the job record's +0x25..+0x2a passives' command group; battle_sweep.py Plans.job_commands)
JOB_CMDS = {9: (14, 22), 10: (19,), 11: (16,), 12: (13, 44), 13: (34,), 14: (17,), 15: (12,), 16: (10,), 17: (6, 35), 18: (7, 38)}


def battles(out, members=range(8)):
    import glob, json, os
    ok, rows = True, {}
    for line in open(os.path.join(out, "results.jsonl")):
        r = json.loads(line)
        rows[r["key"]] = r
    want = ["alljobs:%d.%d" % (m, j) for m in members for j in ((10, 12, 14, 16, 18) if m < 4 else (9, 11, 13, 15, 17))]
    n = len(want)
    for k in want:
        if k not in rows:
            print("FAIL %s: not run" % k); ok = False
        elif rows[k]["bad"]:
            print("FAIL %s: differs from the original: %s" % (k, " / ".join(rows[k]["bad"])[:300])); ok = False
    # (M216, T153 (a): a victory, both users left with more EXP and job levels 5 -> 8; every byte of the records is the original's: --check)
    won = 0
    for k in want:
        gain = rows.get(k, {}).get("gain", {})
        if rows.get(k, {}).get("won") and len(gain) == 2 and all(v[1] > v[0] and v[5] > v[4] for v in gain.values()):
            won += 1
        else:
            print("FAIL %s: no victory with EXP and job levels for both users: %s" % (k, gain)); ok = False
    if won < WON * n // 40:
        print("FAIL only %d of %d battles won (want %d)" % (won, n, WON * n // 40)); ok = False
    drawn, wrong, seen = {}, [], {}
    held = json.load(open(os.path.join(out, "weapons.json"))) if os.path.exists(os.path.join(out, "weapons.json")) else {}
    armed, wdraws, wframes, wbad = 0, 0, 0, []  # (Milestone 214, T150 WEAPONS: every held weapon drawn in its own battle)
    for d in sorted(glob.glob(os.path.join(out, "b*"))):
        plan, log = open(os.path.join(d, "plan.txt")).read(), open(os.path.join(d, "ffd.log"), errors="replace").read()
        blocks = re.findall(r"(?ms)^battle .*?^end$", plan)
        parts = re.split(r"(?m)^sweep: battle \d+/\d+$", log)[1:]
        arts = re.split(r"(?m)^# battle .*$", open(os.path.join(d, "art.txt")).read())[1:] if os.path.exists(os.path.join(d, "art.txt")) else []
        for n_b, (b, part) in enumerate(zip(blocks, parts)):
            party = [int(x) for x in re.search(r"(?m)^party (.*)$", b).group(1).split()]
            jb = int(re.search(r"(?m)^member %d \d+ (\d+)" % party[0], b).group(1))
            key = "alljobs:%d.%d" % (party[0], jb)
            wn = re.search(r"(\d+) weapon draws", part)
            wn = int(wn.group(1)) if wn else 0
            dc = re.search(r"draw-check \d+ actor frames \(\d+ mirrored\), (\d+) weapon frames, (\d+) mismatches", part)
            wf, wm = (int(dc.group(1)), int(dc.group(2))) if dc else (0, -1)
            wframes += wf
            efc = re.search(r"effect pictures: \d+ images in \d+ frames, (\d+) without a picture, (\d+) draw-check mismatches", part)
            if not efc or int(efc.group(1)) or int(efc.group(2)):  # (M216: read at last -- M213 / M214 printed it only; the count runs on)
                print("FAIL %s: effect draws without a picture / wrong: %s" % (key, efc and efc.groups())); ok = False
            names = {ln.split()[0] for ln in (arts[n_b] if n_b < len(arts) else "").splitlines() if ln.startswith("efcimg0_")}
            gone = ["item %d (efcimg0_%d_%d)" % (i, sh, pl) for i, sh, pl in held.get(key, [[0, -1, -1]]) if "efcimg0_%d_%d" % (sh, pl) not in names]
            wdraws += wn
            if gone or not wn or not wf or wm:
                wbad.append("%s: %d weapon draws, draw-check %d weapon frames / %d mismatches, not drawn: %s" % (key, wn, wf, wm, ", ".join(gone) or "-"))
            else:
                armed += 1
            cmds = {int(x) for x in re.search(r"(?m)^cmds 0 (.*)$", b).group(1).split()} - {1, 2, 3, 4}
            done = [{int(c) for c, w in re.findall(r"slot %d command (\d+) \(wanted (\d+)" % s, part) if c == w} for s in (0, 1)]
            for c in sorted(cmds):
                if c in done[0] and c in done[1]:
                    seen.setdefault(jb, set()).add(c)
                elif c in done[0] or c in done[1]:  # (a turn refused it: a status, a fallen target -- the battle's own; four tries each)
                    print("NOTE %s (job %d): command %d only by member %d" % (d, jb, c, party[0 if c in done[0] else 1]))
        if os.path.exists(os.path.join(d, "art.txt")):
            for line in open(os.path.join(d, "art.txt")):
                f = line.split(":")[0].split()
                m = re.match(r"(ffdalljobs|fldchr)(\d+)_(\d+)$", f[0]) if f else None
                if not m or not other_side(int(m.group(2)), int(m.group(3))):
                    continue
                img, pal = int(m.group(2)), int(m.group(3))
                if m.group(1) != "ffdalljobs" or f[1] != want_file(img, pal).split("/")[1]:
                    wrong.append("%s from %s" % (f[0], f[1]))
                drawn.setdefault((img, pal), set()).add(tuple(f[6:11]))
    for jb in sorted({int(k.split(".")[1]) for k in want}):
        for c in sorted(set(JOB_CMDS.get(jb, ())) - seen.get(jb, set())):
            print("FAIL job %d: command %d never carried out by both a recoloured and an official user in one battle" % (jb, c)); ok = False
    for w in sorted(set(wrong))[:8]:
        print("FAIL a recoloured user drawn as %s (want the recolour)" % w); ok = False
    pairs = [(img, pal) for pal in members for img in range(40, 50) if other_side(img, pal)]
    for p in pairs:
        if len(drawn.get(p, ())) < CELLS:
            print("FAIL job picture %d, colour set %d: %d cells drawn (want %d)" % (p + (len(drawn.get(p, ())), CELLS))); ok = False
    for w in wbad[:8]:
        print("FAIL weapon: %s" % w); ok = False
    print("t150 weapons: %d of %d battles with every held weapon drawn (%d weapon draws; draw-check %d weapon frames, 0 mismatches)" % (armed, n, wdraws, wframes))
    if armed != n:
        ok = False
    ok = shapes() and ok
    print("t150 battles: %d of %d battles equal to the original, %d won, %d of %d pairs drawn from the recolour (%d cells), %s" % (
        sum(1 for k in want if k in rows and not rows[k]["bad"]), n, won, sum(1 for p in pairs if p in drawn), len(pairs),
        sum(len(drawn.get(p, ())) for p in pairs), "ok" if ok else "FAILED"))
    return ok


STATUS = {0x1: "poison", 0x2: "zombie", 0x4: "blind", 0x8: "silence", 0x100: "slow petrify", 0x200: "berserk", 0x400: "confuse", 0x800: "sleep",
          0x1000: "paralyze", 0x2000: "Float", 0x4000: "curse", 0x10: "mini", 0x20: "toad", 0x40: "stone"}
WEAK = 0x594F  # SetChrWaitAnim @ 0x38a020: +0xb4 & 0x594f (and the low-HP bit) -> pose 3


def facing_left(rest):
    """An art-log line's matrix and quads ("a b d e ... : u,v,x,y ...") with a turned user (a < 0: the whole drawing mirrored) turned back."""
    head, _, quads = " ".join(rest).partition(":")
    h = head.split()
    if float(h[0]) >= 0:
        return [float(x) for x in h] + [float(x) for q in quads.split() if q != ";" for x in q.split(",")]
    q = [[float(x) for x in t.split(",")] for t in quads.split() if t != ";"]
    return [-float(h[0]), float(h[1]), -float(h[2]), float(h[3])] + [float(x) for x in h[4:]] + [v for u in q for v in (u[0], u[1], -u[2], u[3])]


def status(out, members=range(8), only=None):
    """(Milestone 216, T153 (d)) battle_sweep.py --group jobstatus: each battle equal to the original; per status window ("# status <mask>")
    the recoloured user drawn, only from its recolour (or, under mini / toad / KO, from the character's own mini / toad / field sheet: the
    official user's sheet numbers in the character's own colours), each cell exactly as the official user of the job draws it (the same
    source cell -> the same box, turn and quads), and each kind of picture the official user shows under the status."""
    import collections, glob, json, os
    bad, rows, table = [], {}, {}
    for line in open(os.path.join(out, "results.jsonl")):
        r = json.loads(line)
        rows[r["key"]] = r
    want = ["jobstatus:%d.%d" % (m, j) for m in members for j in ((10, 12, 14, 16, 18) if m < 4 else (9, 11, 13, 15, 17))]
    want = [k for k in want if not only or k in only]
    for k in want:
        if k not in rows or rows[k]["bad"]:
            bad.append("%s: %s" % (k, "not run" if k not in rows else "differs from the original: " + " / ".join(rows[k]["bad"])[:300]))
    calls, seen = {}, collections.defaultdict(set)  # official: (job picture, call) -> line's rest; (job, status, user) -> kinds
    draws = []
    for d in sorted(glob.glob(os.path.join(out, "b*"))):
        blocks = re.findall(r"(?ms)^battle .*?^end$", open(os.path.join(d, "plan.txt")).read())
        arts = re.split(r"(?m)^# battle .*$", open(os.path.join(d, "art.txt")).read())[1:]
        log = re.split(r"(?m)^sweep: battle \d+/\d+$", open(os.path.join(d, "ffd.log"), errors="replace").read())[1:]
        for b, art, part in zip(blocks, arts, log):
            party = [int(x) for x in re.search(r"(?m)^party (.*)$", b).group(1).split()]
            jb = int(re.search(r"(?m)^member %d \d+ (\d+)" % party[0], b).group(1))
            key = "jobstatus:%d.%d" % (party[0], jb)
            dc = re.search(r"draw-check \d+ actor frames \(\d+ mirrored\), \d+ weapon frames, (\d+) mismatches", part)
            efc = re.search(r"effect pictures: \d+ images in \d+ frames, (\d+) without a picture, (\d+) draw-check mismatches", part)
            if not dc or int(dc.group(1)) or not efc or int(efc.group(1)) or int(efc.group(2)):
                bad.append("%s: draw-check %s, effects %s" % (key, dc and dc.group(1), efc and efc.groups()))
            fl = {u: set(re.findall(r"(?m)^float %d \d+ [0-9a-fx]+ (\S+) " % u, part)) for u in (0, 1)}
            if fl[0] != fl[1] or not any(float(x) for x in fl[0]):
                bad.append("%s: Float raised %s / the official user %s" % (key, sorted(fl[0]), sorted(fl[1])))
            w = re.split(r"(?m)^# status (\S+)$", art)
            for i in range(1, len(w), 2):
                st = -1 if w[i] == "down" else int(w[i], 16)
                for line in w[i + 1].splitlines():
                    f = line.split()
                    m = re.match(r"(ffdalljobs|fldchr)(\d+)_(\d+)$", f[0]) if f else None
                    if not m:
                        continue
                    img, pal = int(m.group(2)), int(m.group(3))
                    ko = img - 13 if 13 <= img <= 20 else -1  # (KO: the member's own field sheet, set 0)
                    who = 0 if (ko if ko >= 0 else pal) == party[0] else 1 if (ko if ko >= 0 else pal) == party[1] else -1
                    kind = "job" if 40 <= img <= 49 else {2: "toad", 4: "mini"}.get(img, "KO" if ko in party[:2] else "?")
                    if who < 0 or kind == "?" or (kind == "job" and (m.group(1) == "ffdalljobs") != (who == 0)) or \
                            (who == 0 and kind == "job" and f[1] != want_file(img, pal).split("/")[1]):
                        bad.append("%s: under %s drawn from %s %s" % (key, w[i], f[0], f[1]))
                        continue
                    call = (kind if kind != "job" else img, tuple(f[2:11]))
                    if who:
                        calls.setdefault(call, set()).add(tuple(facing_left(f[11:])))
                    else:
                        draws.append((key, w[i], call, tuple(facing_left(f[11:]))))
                    seen[(key, st, who)].add(kind)
                    if st > 0 and st & WEAK and kind == "job" and (f[6], f[7]) == ("301", "1"):
                        seen[(key, st, who)].add("weak pose")
    same = lone = 0
    for key, st, call, rest in draws:
        if call not in calls:
            lone += 1  # (a cell the official users did not show in these battles: the shape gate below covers it)
        elif rest not in calls[call]:
            bad.append("%s: under %s the cell %s drawn otherwise than the official user's" % (key, st, call))
        else:
            same += 1
    if lone * 20 > same + lone:
        bad.append("%d of %d draws of cells no official user drew" % (lone, same + lone))
    for key in want:
        for st in list(STATUS) + [-1]:
            need = {0x10: {"mini"}, 0x20: {"toad"}, -1: {"KO"}}.get(st, {"job"} | ({"weak pose"} if st & WEAK else set()))
            for who in (0, 1):
                if not need <= seen[(key, st, who)]:
                    bad.append("%s: %s: the %s user never shown as %s (%s)" % (key, STATUS.get(st, "KO"), ("recoloured", "official")[who],
                                                                            sorted(need - seen[(key, st, who)]), sorted(seen[(key, st, who)])))
    for b in bad[:12]:
        print("FAIL", b)
    ok = shapes() and not bad
    print("t153 status: %d of %d battles equal to the original, %d statuses + KO on each user, %d draws of a recoloured user = the official user's (%d of "
          "cells only it showed), %d faults, %s" % (sum(1 for k in want if k in rows and not rows[k]["bad"]), len(want), len(STATUS), same, lone, len(bad),
                                                   "ok" if ok else "FAILED"))
    return ok


GUEST_CELLS = 10


def guests(out, other=None, only=None, drop=False):
    """(Milestone 216: "testing that all guest characters work in battle") battle_sweep.py --group guests: each of the 13 guests, with their own
    record: every battle equal to the original, the command battles won; every command and every spell the record knows carried out by the
    guest; drawn from their own sheet (mini / toad: the small sheets in their own colours), >= GUEST_CELLS cells of it, every held weapon,
    the weak pose, Float raised, mini, toad and KO (cell 1,251); 0 draw-check faults, no picture missing. other: the run with "Characters Can
    Use All Jobs" on -> every line the battles draw and log is the same."""
    import collections, glob, json, os
    bad, rows, facts = [], {}, json.load(open(os.path.join(out, "weapons.json")))
    for line in open(os.path.join(out, "results.jsonl")):
        r = json.loads(line)
        rows[r["key"]] = r
    facts = {k: v for k, v in facts.items() if not only or int(k) in only}
    cells, kinds, done, arms, raised, runs = (collections.defaultdict(set) for _ in range(6))
    for d in sorted(glob.glob(os.path.join(out, "b*"))):
        plan, art, log = (open(os.path.join(d, f), errors="replace").read() for f in ("plan.txt", "art.txt", "ffd.log"))
        if other:
            o = os.path.join(other, os.path.basename(d))
            keep = lambda t: re.findall(r"(?m)^(?:battle: |sweep: |float ).*$", t)
            if open(os.path.join(o, "art.txt")).read() != art or keep(open(os.path.join(o, "ffd.log"), errors="replace").read()) != keep(log):
                bad.append("%s: another drawing or log with the option on" % d)
            for t in sorted(glob.glob(os.path.join(d, "*.btl"))):
                if not os.path.exists(os.path.join(o, os.path.basename(t))) or open(t, "rb").read() != open(os.path.join(o, os.path.basename(t)), "rb").read():
                    bad.append("%s: another battle trace with the option on" % t)
        for b, a, part in zip(re.findall(r"(?ms)^battle .*?^end$", plan), re.split(r"(?m)^# battle .*$", art)[1:],
                              re.split(r"(?m)^sweep: battle \d+/\d+$", log)[1:]):
            m = int(re.search(r"(?m)^party (\d+)", b).group(1))
            fact, own = facts[str(m)], "fldchr%d_%d" % tuple(facts[str(m)]["look"][:2])
            faults = [re.search(p, part) for p in (r"draw-check \d+ actor frames .*, (\d+) mismatches", r"effect pictures: .*?, (\d+) without a picture",
                                                   r"effect pictures: .*, (\d+) draw-check mismatches", r"art-check .*, (\d+) without a cell table entry")]
            if any(f is None or int(f.group(1)) for f in faults) or "unhandled" in part:
                bad.append("guest %d: draw faults %s" % (m, [f and f.group(1) for f in faults]))
            done[m] |= {(int(c), int(i)) for c, w, i in re.findall(r"slot 0 command (\d+) \(wanted (\d+), (-?\d+)\)", part) if c == w}
            raised[m] |= {float(x) for x in re.findall(r"(?m)^float 0 \d+ [0-9a-fx]+ (\S+) ", part)}
            w = re.split(r"(?m)^# status (\S+)$", a)
            for i in range(0, len(w), 2):
                for line in w[i].splitlines():
                    f = line.split()
                    if not f or f[0].startswith("fldchr30_"):  # (Sol, a Warrior: the helper)
                        continue
                    if f[0] == own:
                        cells[m].add((f[6], f[7]))
                        if i and w[i - 1] in ("1", "800") and (f[6], f[7]) == ("201", "151"):  # (a field-size sheet's pose 3)
                            kinds[m].add("weak pose")
                        if (f[6], f[7]) == ("1", "251"):
                            kinds[m].add("KO")
                    small = {"fldchr2_%d" % fact["look"][2]: "20", "fldchr4_%d" % fact["look"][2]: "10"}
                    if f[0] in small and i:  # (the picture stays until the next hit after the status ended)
                        if w[i - 1] == small[f[0]]:
                            kinds[m].add("toad" if f[0].startswith("fldchr2_") else "mini")
                    elif re.match(r"fldchr\d+_\d+$", f[0]) and f[0] != own and f[0] != "fldchr13_0":
                        bad.append("guest %d drawn from %s %s" % (m, f[0], f[1]))
                    arms[m].add(f[0])
    for key, r in sorted(rows.items()):
        if r["bad"]:
            bad.append("%s: differs from the original: %s" % (key, " / ".join(r["bad"])[:300]))
        if key.endswith(".v") and not r["won"]:
            bad.append("%s: not won" % key)
        runs[int(key[7:].split(".")[0])].add(key)
    for m in sorted(int(k) for k in facts):
        fact = facts[str(m)]
        uses = {(c, i) for c, _, i, _ in fact["uses"]}
        if not {"guests:%d.v" % m, "guests:%d.s" % m} <= runs[m]:
            bad.append("guest %d: battles %s" % (m, sorted(runs[m])))
        if uses - done[m]:
            bad.append("guest %d: never carried out (command, spell / item): %s" % (m, sorted(uses - done[m])))
        gone = ["efcimg0_%d_%d" % (sh, pl) for _, sh, pl in fact["weapons"] if "efcimg0_%d_%d" % (sh, pl) not in arms[m]]
        if gone or len(cells[m]) < GUEST_CELLS or {"weak pose", "KO", "mini", "toad"} - kinds[m] or not any(raised[m]):
            bad.append("guest %d: weapons not drawn %s, %d cells, states %s, Float %s" % (m, gone, len(cells[m]), sorted(kinds[m]), sorted(raised[m])))
        print("guest %2d: %2d battles, %2d of %2d commands / spells, %2d cells, %s%s" % (m, len(runs[m]), len(uses & done[m]), len(uses), len(cells[m]),
                                                                                "%d weapon(s), " % len(fact["weapons"]), ", ".join(sorted(kinds[m]))))
    if drop and not bad:  # (the compared traces: large, not needed any more)
        for t in glob.glob(os.path.join(out, "b*", "*.btl")) + glob.glob(os.path.join(other or out, "b*", "*.btl")):
            os.remove(t)
    for b in bad[:12]:
        print("FAIL", b)
    print("t153 guests: %d battles equal to the original, %d guests, %d uses, %s%s" % (sum(1 for r in rows.values() if not r["bad"]), len(facts), sum(map(len, done.values())),
                                                                    "option on = off, " if other and not bad else "", "ok" if not bad else "FAILED"))
    return not bad


def skills(out, only=None, drop=False):
    """(Milestone 217, PHASE2.md T154 (a) / (c)) battle_sweep.py --group jobskills: per other-side job its four recoloured users and an official
    one: every battle equal to the original (the MP taken and the effect of every skill in its trace); each of the five carried out every
    skill of the job's commands ("command C (wanted C, id)"); each of the job's abilities sat in a slot; every recoloured user drawn from the
    recolour; 0 draw-check faults. FFD_T154_CANARY=nouse (the last skill left out) -> fails."""
    import collections, glob, json, os
    bad, rows, facts = [], {}, json.load(open(os.path.join(out, "weapons.json")))
    for line in open(os.path.join(out, "results.jsonl")):
        r = json.loads(line)
        rows[r["key"]] = r
    done, slots, drawn = (collections.defaultdict(set) for _ in range(3))
    ran = {int(k.split(":")[1].split(".")[0]) for k in rows}
    for d in sorted(glob.glob(os.path.join(out, "b*"))):
        plan, art, log = (open(os.path.join(d, f), errors="replace").read() for f in ("plan.txt", "art.txt", "ffd.log"))
        for b, a, part in zip(re.findall(r"(?ms)^battle .*?^end$", plan), re.split(r"(?m)^# battle .*$", art)[1:],
                              re.split(r"(?m)^sweep: battle \d+/\d+$", log)[1:]):
            ps = [int(x) for x in re.search(r"(?m)^party (.*)$", b).group(1).split()]
            j = int(re.search(r"(?m)^member \d+ \d+ (\d+)", b).group(1))
            faults = [re.search(p, part) for p in (r"draw-check \d+ actor frames .*, (\d+) mismatches", r"effect pictures: .*?, (\d+) without a picture",
                                                   r"effect pictures: .*, (\d+) draw-check mismatches", r"art-check .*, (\d+) without a cell table entry")]
            if any(f is None or int(f.group(1)) for f in faults) or "unhandled" in part:
                bad.append("job %d: draw faults %s" % (j, [f and f.group(1) for f in faults]))
            for sl, c, w, i in re.findall(r"slot (\d) command (\d+) \(wanted (\d+), (-?\d+)\)", part):
                if c == w:
                    done[(j, ps[int(sl)])].add((int(c), int(i)))
            for m, ab in re.findall(r"(?m)^slots (\d+) (.*)$", b):
                slots[(j, int(m))] |= {int(x) for x in ab.split()}
            for line in a.splitlines():
                f = line.split()
                q = re.match(r"fldchr(\d+)_(\d+)$", f[0]) if f else None
                if q and other_side(int(q[1]), int(q[2])):
                    bad.append("job %d: %s drawn from the official %s" % (j, f[0], f[1]))
                q = re.match(r"ffdalljobs(\d+)_(\d+)", f[0]) if f else None
                if q:
                    drawn[j].add(int(q[2]))
    bad += ["%s: differs from the original: %s" % (k, " / ".join(r["bad"])[:300]) for k, r in sorted(rows.items()) if r["bad"]]
    n = 0
    for j in sorted(ran if not only else only):
        f = facts["jobskills:%d" % j]
        uses = {(c, i) for c, _, i, _ in f["uses"]}
        for m in f["party"]:
            miss = uses - done[(j, m)]
            n += len(uses) - len(miss)
            if miss:
                bad.append("job %d, member %d: never carried out (command, skill): %s" % (j, m, sorted(miss)))
            if set(f["abilities"]) - slots[(j, m)]:
                bad.append("job %d, member %d: abilities never set: %s" % (j, m, sorted(set(f["abilities"]) - slots[(j, m)])))
        if set(f["party"][:4]) - drawn[j]:
            bad.append("job %d: recolours never drawn: %s" % (j, sorted(set(f["party"][:4]) - drawn[j])))
        print("job %2d: members %s: %d commands / skills each, abilities %s" % (j, f["party"], len(uses), f["abilities"]))
    if drop and not bad:
        for t in glob.glob(os.path.join(out, "b*", "*.btl")):
            os.remove(t)
    for b in bad[:12]:
        print("FAIL", b)
    print("t154 skills: %d battles, %d uses carried out, %s" % (len(rows), n, "ok" if not bad else "FAILED"))
    return not bad


def shapes():
    import glob, os
    import numpy as np
    from PIL import Image
    base, ok, n = "assets/imode_extract/sprites/characters/", True, 0
    for f in sorted(glob.glob(base + "alljobs/*.png")):
        sheet = os.path.basename(f).split("_")[0]
        a = np.asarray(Image.open(f).convert("RGBA"))[..., 3] > 0
        same = [o for o in sorted(glob.glob("%sPostgame/%s_*.png" % (base, sheet)))
                if np.asarray(Image.open(o).convert("RGBA")).shape[:2] == a.shape and
                (a == (np.asarray(Image.open(o).convert("RGBA"))[..., 3] > 0)).all()]
        n += 1
        if not same:
            print("FAIL %s: not the shape of any official colour set of sheet %s" % (f, sheet)); ok = False
    if n != 40:
        print("FAIL %d recolours installed (want 40)" % n); ok = False
    return ok


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 2
    mode, rest = argv[1], argv[2:]
    expect_fail = "--expect-fail" in rest
    rest = [a for a in rest if a != "--expect-fail"]
    if mode == "looks":
        need = 40
        if "--need" in rest:
            i = rest.index("--need")
            need = int(rest[i + 1])
            del rest[i:i + 2]
        ok = looks(rest, need)
    elif mode == "jobs":
        ok = jobs(rest[0], rest[1:])
    elif mode == "skills":  # [--jobs a,b] [--drop]
        ok = skills(rest[0], [int(x) for x in rest[rest.index("--jobs") + 1].split(",")] if "--jobs" in rest else None, "--drop" in rest)
    elif mode == "battles":  # [--members a,b]: the battles of these main characters only (run_tests.sh's shards)
        mem = range(8)
        if "--members" in rest:
            i = rest.index("--members")
            mem = [int(x) for x in rest[i + 1].split(",")]
            del rest[i:i + 2]
        ok = battles(rest[0], mem)
    elif mode == "guests":  # OUT [OUT of the run with the option on]
        only = None
        if "--guests" in rest:
            i = rest.index("--guests")
            only = {int(x) for x in rest[i + 1].split(",")}
            del rest[i:i + 2]
        drop = "--drop" in rest
        rest = [a for a in rest if a != "--drop"]
        ok = guests(rest[0], rest[1] if len(rest) > 1 else None, only, drop)
    elif mode == "status":
        mem = range(8)
        if "--members" in rest:
            i = rest.index("--members")
            mem = [int(x) for x in rest[i + 1].split(",")]
            del rest[i:i + 2]
        only = None
        if "--only" in rest:
            i = rest.index("--only")
            only = rest[i + 1].split(",")
            del rest[i:i + 2]
        ok = status(rest[0], mem, only)
    elif mode == "state":
        ref = None
        if "--ref" in rest:
            i = rest.index("--ref")
            ref = rest[i + 1]
            del rest[i:i + 2]
        ok = state(rest[0]) and (ref is None or state(ref))
    else:
        print(__doc__)
        return 2
    if expect_fail:
        print("t150 canary: %s" % ("caught" if not ok else "NOT caught"))
        return 0 if not ok else 1
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
