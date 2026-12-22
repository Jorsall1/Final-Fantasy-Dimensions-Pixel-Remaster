#!/usr/bin/env python3
"""t96_jobs.py -- Milestone 217, PHASE2.md T96: EVERY HERO x EVERY JOB, EVERYWHERE, FROM THE EXPORTED PC FOLDER.

The Linux build in a folder that holds only the exported files (tools/win/folder_clean.py --tree, or --folder: the PC folder itself).
One run per job (1 Jobless .. 18 Magus) and group of heroes (Sol Aigis Dusk Sarah Nacht / Alba Diana Glaive), all in that job; the jobs of
the other side with "Characters Can Use All Jobs" on (T150's recolours):
  t96_<j><g>    a weapon shop; Status, Job, Ability, Equipment, Magic, Row, Save to File 1; the field walk; battle 1/75:
                idle, Attack, hits, the weak pose and KO (two members with 1 HP);
  t96_<j><g>l   the title's Load list and page over that save, then loaded.
Gates: every member picture drawn (FFD_LOOK_LOG: battle, menu, status, shop, save_row, save_file) = the job's picture in the hero's own
colours, from i-mode's sheet of job_sheets.py's table (the women's 31 / 33 / 35 / 5 and 123 .. 146), or the recolour for an other-side
job, a file the folder holds; Jobless = the hero's own walking sheet; every page kind shown for every hero; the field's leader in the
hero's own look (the original's: MEMBER_STATUS +0xb6, which ChangeJob leaves alone, T66); no Android picture, no missing one, the
draw-checks 0; the battle's cells: >= CELLS of each hero, the weak pose or KO in each group.
Canaries: a women's sheet missing from the folder; FFD_ART_CANARY=jobsheet (a woman's Red Mage from the man's sheet 039).

usage: t96_jobs.py --write <out> [--jobs a,b]    the replays; "<name>|<env>|<ffd args>" per run
       t96_jobs.py --check <out> --folder <dir> [--jobs a,b] [--expect-fail]
       t96_jobs.py --sheet <out> <png>           the contact sheet (each run's battle picture)
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, "imode_art")]
import job_sheets as js  # noqa: E402
import t154_jobs as t154  # noqa: E402

GROUPS = {"a": [0, 1, 2, 3, 4], "b": [5, 6, 7]}
PAGES = {"battle", "menu", "status", "shop", "save_row", "save_file"}
CELLS = 3
BATTLE_AT = 1150  # (tick)


def picture(j, m):
    """(Android's picture number, the i-mode file) of hero m in job j."""
    hero, pal, grp, sex = js.HEROES[m]
    own = lambda n: "z11_%03d%s.png" % (n, "_pal%d" % pal if pal else "")
    if j == 1:
        return 13 + m, "z11_%03d.png" % (13 + m)
    if j <= 8:
        return js.ANDROID[ORDER[j]], own(js.BASE[sex][ORDER[j]])
    k, side = (j - 9) // 2, "L" if j % 2 else "D"
    image = js.LATE_ANDROID[side][k]
    if side == grp:
        return image, own(js.LATE[(grp, sex)][k])
    return image, "alljobs/%03d_%02d.png" % (js.LATE[(side, sex)][k], pal)


# job number -> place in job_sheets.py's tables (Warrior Monk Thief Red White Black Summoner)
ORDER = {2: 0, 3: 1, 4: 2, 8: 3, 5: 4, 6: 5, 7: 6}


def run_keys(name):
    k = t154.Keys(150)
    k.shot(name + "_shop")
    k.p("cancel*3"), k.wait(60)
    k.p("menu", step=34)
    k.shot(name + "_top")
    # Status, Equipment, Magic (from Item: Down 3 / 2 / 1), Ability, Job (Up 1 / 2); the members by R; the hand starts on Item again
    for keys in ("down*3", "down*2", "down", "up", "up*2"):
        k.p(keys), k.p("confirm*2"), k.wait(16)
        if keys == "down*3":
            k.shot(name + "_status")
        k.p("r*4", step=16), k.p("cancel*4"), k.wait(40)
        k.p("menu", step=34)
    k.p("down*4"), k.p("confirm"), k.wait(20), k.p("cancel*3"), k.wait(40)  # Row
    k.p("menu", step=34), k.wait(10)
    k.p("up*3", step=10), k.p("confirm"), k.wait(20)  # Save: File 1
    k.p("confirm"), k.wait(30), k.p("confirm"), k.wait(30)
    k.shot(name + "_save")
    k.p("cancel*4"), k.wait(40)
    for d in ("down", "left", "right", "up"):
        k.k.append((k.f, d + " 40"))
        k.f += 50
    return k


def battle_keys(k, name):
    assert k.f < 2 * BATTLE_AT, k.f
    k.f = 2 * BATTLE_AT + 420
    k.shot(name + "_battle")
    k.p("confirm*110", step=16)
    k.shot(name + "_battle2")


def weak_of(j, ms):
    if j == 15:  # (directed: Paladins shield a weak friend -- all of them weak, nobody covers)
        return list(ms)
    return (ms[j % len(ms):] + ms[:j % len(ms)])[1:3]


SEED = {}  # (a battle's directed seed)


def cases(jobs):
    out = []
    for j in jobs:
        for g, ms in GROUPS.items():
            name = "t96_%d%s" % (j, g)
            k = run_keys(name)
            battle_keys(k, name)
            lead = ms[j % len(ms):] + ms[:j % len(ms)]  # (another leader in the field for each job)
            a = "--chapter 1 --map 305 --start-event 2 --battle 75 --party %s " % ",".join(map(str, lead))
            a += " ".join("--job %d:%d:5:5" % (m, j) for m in ms) + " " + " ".join("--hp %d:1" % m for m in weak_of(j, ms))
            out.append((name, "FFD_START_LEVEL=40 FFD_BTL_SEED=%d FFD_BATTLE_AT=%d" % (SEED.get(name, 7), BATTLE_AT), "--scene field " + a, k.lines() + ["%d quit" % (k.f + 30)]))
            l = ["340 press start", "400 press down", "420 press confirm", "450 press down", "470 press up", "490 screenshot build/test/%s_load.png" % name,
                 "500 press confirm", "540 press confirm", "580 press confirm", "760 quit"]
            out.append((name + "l", "", "", l))
    return out


def looks(path):
    return [l.split() for l in open(path, errors="replace") if l.startswith("look ")] if os.path.exists(path) else []


def check(out, folder, jobs, expect_fail):
    fails, pics, cells_seen = [], set(), 0
    have = None
    root = os.path.join(folder, "assets")
    for j in jobs:
        for g, ms in GROUPS.items():
            name = "t96_%d%s" % (j, g)
            logs = [os.path.join(out, name + x + ".log") for x in ("", "l")]
            text = [open(p, errors="replace").read() if os.path.exists(p) else "" for p in logs]
            seen, files = {}, {}
            for x in ("", "l"):
                for _, page, member, image, pal, f in looks(os.path.join(out, name + x + ".looks")):
                    if page == "portrait":
                        files[(int(image), int(pal))] = f
                        continue
                    seen.setdefault(int(member), {}).setdefault(page, set()).add((int(image), int(pal)))
                    if page == "battle":
                        files.setdefault((int(image), int(pal)), f)
                        if files[(int(image), int(pal))] != f:
                            fails.append("%s: battle draws %s, the pages %s" % (name, f, files[(int(image), int(pal))]))
            for m in ms:
                image, want = picture(j, m)
                pal = 0 if j == 1 else m
                got = seen.get(m, {})
                if PAGES - set(got):
                    fails.append("%s: %s never on %s" % (name, js.HEROES[m][0], sorted(PAGES - set(got))))
                for page, v in got.items():
                    if page == "battle" and m in weak_of(j, ms):  # (a KO'd member lies in the own walking sheet's picture, as the original's)
                        v = v - {(13 + m, 0)} if j != 1 else v
                    if v != {(image, pal)}:
                        fails.append("%s: %s on %s is %s, wanted %d/%d" % (name, js.HEROES[m][0], page, sorted(v), image, pal))
                f = files.get((image, pal))
                if f != want:
                    fails.append("%s: %s drawn from %s, wanted %s" % (name, js.HEROES[m][0], f, want))
                pics.add((m, j))
            lead = ms[j % len(ms)]
            if not re.search(r"chara sheet fldchr%d_0\.dat = \S*z11_%03d\.png" % (13 + lead, 13 + lead), text[0]):
                fails.append("%s: the field's leader is not %s in the own look" % (name, js.HEROES[lead][0]))
            for t, log in zip(text, logs):
                for pat in (r"([0-9]+) android-art", r"([0-9]+) i-mode frames missing", r"([0-9]+) without a picture", r"([0-9]+) without a cell table entry",
                            r"actor frames .*?([0-9]+) mismatches", r"chara frames .*?([0-9]+) mismatches", r"([0-9]+) draw-check mismatches"):
                    for l in t.splitlines():
                        if (l.startswith(("battle: ", "field: "))) and (q := re.search(pat, l)) and int(q[1]):
                            fails.append("%s: %s" % (os.path.basename(log), l[:200]))
                if "runtime error" in t or "AddressSanitizer" in t or "unhandled" in t or not t:
                    fails.append("%s: a sanitizer error / an unhandled call / no log" % os.path.basename(log))
            if not re.search(r"^menu: saved", text[0], re.M) or "field: loaded save" not in text[1]:
                fails.append("%s: not saved / not loaded" % name)
            # the battle's cells
            cells = {}
            p = os.path.join(out, name + ".art")
            for l in open(p, errors="replace") if os.path.exists(p) else ():
                f = l.split()
                q = re.match(r"(?:fldchr|ffdalljobs)(\d+)_(\d+)$", f[0]) if len(f) > 8 else None
                if q:
                    key = (int(q[1]), int(q[2]))
                    cells.setdefault(key, set()).add((f[6], f[7]))
            for m in ms:
                image, _ = picture(j, m)
                n = len(cells.get((image, 0 if j == 1 else m), ()))
                cells_seen += n
                if n < CELLS:
                    fails.append("%s: %s shows %d cells in battle" % (name, js.HEROES[m][0], n))
            shown = {m: cells.get((picture(j, m)[0], 0 if j == 1 else m), set()) for m in ms}
            for m in weak_of(j, ms):  # (the 1-HP members: a pose no healthy one shows, then down)
                if (13 + m, 0) not in seen.get(m, {}).get("battle", ()) and not shown[m] - set().union(*(shown[x] for x in ms if x not in weak_of(j, ms))):
                    fails.append("%s: no weak / KO pose of %s" % (name, js.HEROES[m][0]))
            down = [m for m in weak_of(j, ms) if re.search(r"^battle: %s is down" % js.HEROES[m][0], text[0], re.M)]
            if len(down) < 2:
                fails.append("%s: down in battle only %s" % (name, down))
    for j in jobs:  # (the folder holds every sheet)
        for m in range(8):
            want = picture(j, m)[1]
            have = have or {f for _, _, fs in os.walk(root, followlinks=True) for f in fs}
            if os.path.basename(want) not in have:
                fails.append("%s in job %d: %s is not in the folder" % (js.HEROES[m][0], j, want))
    for f in fails[:14]:
        print(("caught " if expect_fail else "FAIL ") + f)
    print("t96: %d hero x job pairs on %d pages each, %d battle cells, %d faults" % (len(pics), len(PAGES), cells_seen, len(fails)))
    return (0 if fails else 1) if expect_fail else (1 if fails else 0)


def contact(out, png):
    from PIL import Image
    names = ["t96_%d%s" % (j, g) for j in range(1, 19) for g in GROUPS]
    ims = [Image.open(os.path.join(out, n + "_battle.png")).convert("RGB") for n in names if os.path.exists(os.path.join(out, n + "_battle.png"))]
    w, h = 150, 210
    s = Image.new("RGB", (12 * w, -(-len(ims) // 12) * h))
    for i, m in enumerate(ims):
        s.paste(m.crop((m.width - 170, 60, m.width - 20, 60 + h)), (i % 12 * w, i // 12 * h))
    s.save(png)


if __name__ == "__main__":
    A = sys.argv
    JOBS = [int(x) for x in A[A.index("--jobs") + 1].split(",")] if "--jobs" in A else list(range(1, 19))
    if A[1] == "--write":
        for name, env, a, k in cases(JOBS):
            with open(os.path.join(A[2], name + ".txt"), "w") as f:
                f.write("\n".join(k).replace(" build/test/", " %s/" % os.path.abspath(A[2])) + "\n")
            print("%s|%s|%s" % (name, env, a))
    elif A[1] == "--sheet":
        contact(A[2], A[3])
    else:
        sys.exit(check(A[2], A[A.index("--folder") + 1], JOBS, "--expect-fail" in A))
