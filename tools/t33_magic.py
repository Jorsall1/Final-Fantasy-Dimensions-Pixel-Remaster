#!/usr/bin/env python3
"""t33_magic.py -- Milestone 165, PHASE2.md T33 (f) (3) (4): THE SPELLS A NEW GAME STARTS WITH AND WHO CAN CAST WHAT IN EACH JOB.

Each case is a port run with the pad only (--scene field, the new game's records as ReadStartData leaves them) that opens the Magic/Skills
page and shows every spell command of every member it visits; the port logs each list the page shows ("menu: Magic list: member <m>
commands [ ... ] command <c> cols <n> (<rows> rows) mode <mode> tp <0|1> [ <id>:<castable> ... ]", game/field_menu_pages.cpp). The
expectation is the original's: tools/parity/magic_list_expect.py runs InitGameData + ReadStartData, the case's start (--magic / --jobs) and
the pad's job changes (MenuClass::EquipTakeOffAll + GameClass::ChangeJob, the "optimal equipment" yes: MenuClass::SetEquipStrong) under
unicorn, then GameClass::CreateMemberMenuCommand and MakeList_Mgc for each command -- the same lines.

  start_<k>  (f) (3): the new game's starting spells -- four parties that hold every one of the 21 members (5 + 5 + 5 + 6 ... the last
             party: 19, 20, 0, 3, 4; 7 has no command either way): Menu, Magic, the first member, then for each member Up three times and Down
             three times (each of its commands: the cursor stays where the last member left it) and R (the next member). Every member with a spell command must show all its lists, equal to the
             original's (ids, columns, the castable bit); the members without one show none.
  jobs       (f) (4) + (e)'s job change through the pad: Sol with jobs 5 / 6 / 8 learned (White / Black / Red Mage) and spells 1..48:
             the Job page's change to White Mage, Red Mage, Black Mage in turn (Right 2 / 1 / 3 on [ 1 8 5 6 ]), each followed by the
             Magic page: the lists follow the job (White Magic only, both, Black Magic only) and a spell learnt but not castable in the job
             shows grey as the original's (e.g. spell 20: castable as White Mage, not as Red Mage). Each visit's set of lists = the original's
             after the same calls. Screenshots build/test/t33mg_wm.png / t33mg_rm.png (the Magic page in two jobs).
  canary     FFD_MAGIC_CANARY=1 (every spell grey) on the jobs case: must fail.
  btl_<job>  (f) (4)'s battle lists (Milestone 166): Sol as White / Red / Black Mage (--job 0:<job>:10) with spells 1..48 in battle 1, the
             job's spell command opened through the bar with the pad and scrolled to its last row. The battle's list (+0x6fc4..+0x7a4c:
             ids and usable bytes) is compared with the original's after every step it is open (the trace's U lines, FFD_BTL_LIST=1;
             tools/parity/emu_ticks.py: 0 mismatches), and every row the bar draws (FFD_ROW_LOG "rowcell <p> on|grey <name>") is the
             list's entry with its usable state; every entry is drawn once at least. Screenshots build/test/t33mg_btl_<job>.png.
             --btl-selftest <log>: one drawn row's state flipped -> the drawn-row check must fail; FFD_BTL_LIST_CANARY=1 (the trace's
             first usable byte flipped) -> emu_ticks must report the list (block t33mg_btl).

usage: t33_magic.py --write <out>           the replays + one line per case "<name>|<env>|<ffd args>"
       t33_magic.py --check <out> [--canary] [--only a,b] [--so <libjniproxy.so> --obb <main.obb>]
"""
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
SO = os.path.join(ROOT, "orig/android/lib/arm64-v8a/libjniproxy.so")
OBB = os.path.join(ROOT, "orig/android/assets/main.obb")
SPELLS = list(range(1, 49))
PARTIES = [[1, 2, 5, 6, 8], [9, 10, 11, 12, 13], [14, 15, 16, 17, 18], [19, 20, 0, 3, 4]]
JOBS = [(2, 5, "wm"), (1, 8, "rm"), (3, 6, "bm")]  # (Rights on the Job page's [ 1 8 5 6 ], the job, the shot's name)


def start_keys(n):
    k, f = ["40 press menu"], 74
    k += ["%d press down" % f, "%d press confirm" % (f + 10), "%d press confirm" % (f + 20)]
    f += 50
    for _ in range(n):
        for b in ("up",) * 3 + ("down",) * 3:  # (the command cursor stays where the last member left it, and stops at the ends)
            k.append("%d press %s" % (f, b))
            f += 12
        k.append("%d press r" % f)
        f += 30
    k.append("%d quit" % (f + 40))
    return k


def jobs_keys():
    k, f = [], 40
    for rights, _, shot in JOBS:
        k.append("%d press menu" % f)
        f += 34
        k += ["%d press up" % f, "%d press up" % (f + 5), "%d press confirm" % (f + 10), "%d press confirm" % (f + 20),
              "%d press confirm" % (f + 30)]
        f += 50
        for _ in range(rights):
            k.append("%d press right" % f)
            f += 10
        # the preview, the change, the "Set character abilities." notice, Back on the Ability page, the optimal equipment's yes, then
        # Back twice: the flow's Equipment page closes the menu
        k += ["%d press %s" % (f + d, b) for d, b in ((10, "confirm"), (30, "confirm"), (60, "confirm"), (90, "cancel"), (110, "confirm"),
                                                     (130, "cancel"), (140, "cancel"))]
        f += 240
        k.append("%d press menu" % f)
        f += 34
        k += ["%d press down" % f, "%d press confirm" % (f + 10), "%d press confirm" % (f + 20)]
        if shot != "bm":
            k.append("%d screenshot build/test/t33mg_%s.png" % (f + 36, shot))
        k += ["%d press down" % (f + 40), "%d press down" % (f + 50), "%d press cancel" % (f + 70), "%d press cancel" % (f + 90),
              "%d press cancel" % (f + 110)]
        f += 200
    k.append("%d quit" % (f + 40))
    return k


def cases():
    out = []
    for i, p in enumerate(PARTIES):
        out.append(("t33mg_start_%d" % i, "", "--party %s" % ",".join(map(str, p)), start_keys(len(p)), ["P%d" % m for m in p]))
    jobs = "--jobs 5,6,8 --magic " + ",".join(map(str, SPELLS))
    ops = ["M%d" % s for s in SPELLS] + ["L5", "L6", "L8"]
    for _, job, _ in JOBS:
        ops += ["C0:0:%d" % job, "S0", "P0"]
    out.append(("t33mg_jobs", "", jobs, jobs_keys(), ops))
    out.append(("t33mg_canary", "FFD_MAGIC_CANARY=1", jobs, jobs_keys(), ops))
    return out


BTL = [("wm", 5, 6), ("rm", 8, 8), ("bm", 6, 7)]  # (the shot's name, the job, its spell command in battle)


def btl_cases():
    out = []
    for tag, job, cmd in BTL:
        k = ["450 press down", "460 press confirm"] + ["%d press down" % (490 + 8 * i) for i in range(30)]
        k += ["740 screenshot build/test/t33mg_btl_%s.png" % tag, "760 press cancel", "800 quit"]
        out.append(("t33mg_btl_%s" % tag, "", "--battle 1 --party 0 --jobs %d --job 0:%d:10 --magic %s" % (
            job, job, ",".join(map(str, SPELLS))), k, cmd))
    return out


def write(out):
    for name, env, args, keys, _ in cases():
        with open(os.path.join(out, name + ".txt"), "w") as f:
            f.write("\n".join(keys) + "\n")
        print("%s|%s|%s" % (name, env, args))
    for name, env, args, keys, _ in btl_cases():
        with open(os.path.join(out, name + ".txt"), "w") as f:
            f.write("\n".join(keys) + "\n")
        print("%s|%s|%s" % (name, env, args))


SPL = re.compile(r"^battle: spell list slot (\d+) command (\d+) \[(.*) \]$")
CELL = re.compile(r"^rowcell (\d+) (on|grey) (.*)$")


def btl_fails(lines, cmd):
    """The bar's drawn rows against the battle's list (the log's "battle: spell list" line): [failures]."""
    lists = [SPL.match(l) for l in lines]
    lists = [m for m in lists if m]
    if not lists:
        return ["no spell list opened"]
    m = lists[0]
    out = []
    if int(m[2]) != cmd:
        out.append("command %s opened, wanted %d" % (m[2], cmd))
    ent = []
    for e in m[3].split("|"):
        e = e.strip()
        if e:
            i, u, nm = e.split(":", 2)
            ent.append((int(i), u == "1", nm))
    drawn = {}
    for l in lines:
        c = CELL.match(l)
        if c:
            drawn.setdefault(int(c[1]), set()).add((c[3], c[2] == "on"))
    for p, (i, u, nm) in enumerate(ent):
        got = drawn.get(p)
        if not got:
            out.append("entry %d (%s) never drawn" % (p, nm))
        elif got != {(nm, u)}:
            out.append("entry %d drawn %s, the list has %s %s" % (p, sorted(got), nm, "on" if u else "grey"))
    extra = sorted(set(drawn) - set(range(len(ent))))
    if extra:
        out.append("rows drawn past the list's end: %s" % extra[:4])
    return out


def btl_check(out, only=None):
    fails = 0
    for name, _, _, _, cmd in btl_cases():
        if only and name not in only:
            continue
        try:
            lines = open(os.path.join(out, name + ".log"), errors="replace").read().splitlines()
            emu = open(os.path.join(out, "emu_ticks_" + name + ".log")).read()
        except OSError as e:
            print("FAIL %s: %s" % (name, e))
            fails += 1
            continue
        f = btl_fails(lines, cmd)
        if not re.search(r"list pages: [1-9]\d* steps compared", emu) or \
           not re.search(r"emu_ticks: [1-9]\d* steps compared, \d+ widget results applied, 0 mismatches", emu):
            f.append("emu_ticks: %s" % (emu.strip().splitlines() or ["no log"])[-1])
        m = next((SPL.match(l) for l in lines if SPL.match(l)), None)
        if f:
            fails += 1
            print("FAIL %s: %s" % (name, "; ".join(f)[:400]))
        else:
            n = m[3].count("|")
            print("ok   %s: command %d, %d spells (%d usable) drawn as the list; the list = the original's every step (%s)" % (
                name, cmd, n, m[3].count(":1:"), re.search(r"list pages: (\d+)", emu)[1] + " steps"))
    return 1 if fails else 0


def btl_selftest(log):
    lines = open(log, errors="replace").read().splitlines()
    if btl_fails(lines, BTL[0][2]):
        print("t33mg btl selftest: the real log fails already")
        return 1
    k = next(i for i, l in enumerate(lines) if CELL.match(l))
    c = CELL.match(lines[k])
    lines[k] = "rowcell %s %s %s" % (c[1], "grey" if c[2] == "on" else "on", c[3])
    got = btl_fails(lines, BTL[0][2])
    print("t33mg btl selftest: %s" % (got[0] if got else "NOT caught"))
    return 0 if got else 1


LINE = re.compile(r"^menu: Magic list: member (\d+) commands \[([ \d]*) \] command (\d+) cols (\d+) \((\d+) rows\) mode (\d+) tp (\d) \[(.*) \]$")
EXP = re.compile(r"^magic_list: member (\d+) command (\d+) cols (\d+) \((\d+) rows\) \[(.*) \]$")
EXPC = re.compile(r"^magic_list: member (\d+) commands \[([ \d]*) \]$")


def port_visits(log):
    """The lists the port showed, one set per Magic/Skills page visit: {(member, commands, command, cols, rows, ids)}."""
    visits, mode = [], set()
    for l in open(log, errors="replace"):
        if l.startswith("menu: Magic/Skills page:"):
            visits.append(set())
        m = LINE.match(l.rstrip("\n"))
        if m:
            if not visits:
                visits.append(set())
            visits[-1].add((int(m[1]), m[2].split(), int(m[3]), int(m[4]), int(m[5]), m[8].split()).__repr__())
            mode.add((int(m[6]), int(m[7])))
    return visits, mode


def expected(ops, mode, tele, so, obb):
    env = dict(os.environ, PYTHONPATH=os.pathsep.join([os.path.join(ROOT, "build/pylib"), os.path.join(HERE, "parity")]))
    env.pop("LD_PRELOAD", None)
    r = subprocess.run([sys.executable, os.path.join(HERE, "parity/magic_list_expect.py"), so, obb, ",".join(ops), "-", str(mode), str(tele)],
                       capture_output=True, text=True, env=env, timeout=600)
    shows, cmds = [], {}
    for l in r.stdout.splitlines():
        m = EXPC.match(l)
        if m:
            shows.append(set())
            cmds[len(shows) - 1] = m[2].split()
            continue
        m = EXP.match(l)
        if m:
            shows[-1].add((int(m[1]), cmds[len(shows) - 1], int(m[2]), int(m[3]), int(m[4]), m[5].split()).__repr__())
    if r.returncode or not shows:
        raise RuntimeError("magic_list_expect failed: %s" % (r.stderr.strip().splitlines() or ["no output"])[-1])
    return shows


def check(out, canary, so, obb, only=None):
    fails, lines = 0, []
    for name, _, _, _, ops in cases():
        if (name == "t33mg_canary") != canary or (only and name not in only):
            continue
        log = os.path.join(out, name + ".log")
        if not os.path.exists(log):
            lines.append("FAIL %s: no log" % name)
            fails += 1
            continue
        visits, modes = port_visits(log)
        if len(modes) > 1:
            lines.append("FAIL %s: the lists were made in more than one mode / teleport state %s" % (name, sorted(modes)))
            fails += 1
            continue
        mode, tele = next(iter(modes)) if modes else (3, 0)
        shows = expected(ops, mode, tele, so, obb)
        if name.startswith("t33mg_start"):
            want = set().union(*shows)
            got = set().union(*visits) if visits else set()
            members = sorted({eval(x)[0] for x in want})
            if got != want:
                fails += 1
                lines.append("FAIL %s: %d lists differ from the original's (port only: %s; original only: %s)" % (
                    name, len(got ^ want), sorted(got - want)[:2], sorted(want - got)[:2]))
            else:
                lines.append("ok   %s: %d lists of members %s = the original's (ids, columns, castable bits)" % (name, len(want), members))
        else:
            if len(visits) != len(shows):
                fails += 1
                lines.append("FAIL %s: %d Magic page visits, the original's calls show %d" % (name, len(visits), len(shows)))
                continue
            bad = [k for k, (g, w) in enumerate(zip(visits, shows)) if g != w]
            if bad:
                fails += 1
                k = bad[0]
                lines.append("FAIL %s: visit %d (after the change to job %d) differs: port only %s; original only %s" % (
                    name, k, JOBS[k][1], sorted(visits[k] - shows[k])[:1], sorted(shows[k] - visits[k])[:1]))
            else:
                lines.append("ok   %s: %d visits after the pad's job changes (%s) = the original's lists (%d lists)" % (
                    name, len(shows), ", ".join("job %d" % j for _, j, _ in JOBS), sum(len(s) for s in shows)))
    for l in lines:
        print(l.replace("FAIL ", "canary differs (wanted): ", 1) if canary else l)
    if canary:
        if fails:
            print("ok   t33mg canary (every spell grey) found")
            return 0
        print("FAIL t33mg canary (every spell grey) not caught")
        return 1
    return 1 if fails else 0


def main():
    a = sys.argv[1:]

    def opt(k, d=None):
        return a[a.index(k) + 1] if k in a else d
    if "--write" in a:
        write(opt("--write"))
        return 0
    if "--btl-check" in a:
        return btl_check(opt("--btl-check"), opt("--only", "").split(",") if opt("--only") else None)
    if "--btl-selftest" in a:
        return btl_selftest(opt("--btl-selftest"))
    if "--check" in a:
        return check(opt("--check"), "--canary" in a, opt("--so", SO), opt("--obb", OBB), opt("--only", "").split(",") if opt("--only") else None)
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main())
