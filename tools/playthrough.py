#!/usr/bin/env python3
"""playthrough.py -- PHASE2.md STEP 6 (b): ONE CONTINUOUS PLAYTHROUGH (Milestone 218). A new game from the title, played on by the auto-player
(src/game/auto_play.cpp: the pad's keys only, the story found from the scripts) in parts: at the end of a part it saves by the menu's Quick
Save, the game goes to the title, and the next process goes on by Resume from the real save file. No flag, variable, place or item is set
from outside; the one exception is a joining member's level (--level, logged as "auto: EXCEPTION").

Per part: the run ended by its save (or at the scenario's end); no soft lock (nothing new for --patience ticks, "field: STUCK", a menu that
no key leaves), no "unhandled" call, no sanitizer error, no picture missing; the state after the load equals the state saved (flags,
variables, gil, bags, party, members, place); the memory at the end does not keep growing. --trace n: the first n ticks after each part's
load once more with the field trace, against the original (emu_fieldtick.py), and the first battle met there (emu_ticks.py).

After a defeat the part is played again from its save in --ways copies at once; the run goes on from the one that got furthest (printed). What to
look for first in the open world (scenarios 11, 12): tools/playthrough_guide.txt. --verify checks the whole chain of parts in --out afterwards.

usage: playthrough.py --ffd <binary> --out <dir> [--parts N] [--ticks N] [--level N] [--patience N] [--trace N] [--from K]
       (--from K goes on after part K-1 of <dir>)
Canaries: FFD_PLAY_CANARY=flag (a story flag dropped in the save handed over) / item (an item lost) -> the state check fails.
"""
import argparse
import contextlib
import fcntl
import os
import re
import resource
import shutil
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path[:0] = [HERE, os.path.join(HERE, "parity")]
import childproc  # noqa: E402

SO, OBB = ROOT + "/orig/android/lib/arm64-v8a/libjniproxy.so", ROOT + "/orig/android/assets/main.obb"
NEW = "340 press start\n400 press confirm\n460 press confirm\n"
RESUME = "340 press start\n400 press confirm\n460 press up\n470 press confirm\n500 press confirm\n"
STATE = re.compile(r"^auto: state (saved|begun): map (\S+) \((\S+)\) gil (\d+) flags (\w+) vars (\w+) bag (\w+) party (\w+) members (\w+)$", re.M)
NAMES = ("map", "place", "gil", "flags", "variables", "bag", "party", "members")


@contextlib.contextmanager
def slot(most=int(os.environ.get("FFD_PLAY_JOBS", "28"))):
    """One of the machine's places for a game: the run, its several ways and all the scouts together never play more than `most` at once."""
    d = ROOT + "/build/scratch/slots"
    os.makedirs(d, exist_ok=True)
    while True:
        for n in range(most):
            f = open("%s/%d" % (d, n), "w")
            try:
                fcntl.flock(f, fcntl.LOCK_EX | fcntl.LOCK_NB)
            except OSError:
                f.close()
                continue
            try:
                yield
            finally:
                f.close()
            return
        time.sleep(0.5)


def play(a, k, save, state, plan, env, log, limit, out=None):
    base = os.path.join(out or a.out, "part%d" % k)
    with open(log + ".plan", "w") as f:
        f.write(plan)
    with open(log + ".keys", "w") as f:
        f.write(RESUME if k else NEW)
    e = dict(os.environ, SDL_VIDEODRIVER="offscreen", ASAN_OPTIONS="detect_leaks=0", LP_NUM_THREADS="0", FFD_EVT_SWEEP=log + ".plan", FFD_EVT_COVER=base + ".cov",
             FFD_AUTO_STATE=state, FFD_SAVE_DIR=save, FFD_DEFAULT_SETTINGS="1", FFD_ORIGINAL="1", FFD_AUDIO_NO_LOOPS="1", FFD_STUCK_TICKS="20000", FFD_AUTO_GUIDE=HERE + "/playthrough_guide.txt", **env)
    with slot(), open(log, "w") as f:
        try:
            return childproc.run([a.ffd, "--mute", "--replay", log + ".keys", "--auto-quit", "1000000000"], cwd=ROOT, env=e, stdout=f, stderr=subprocess.STDOUT,
                                 timeout=limit).returncode
        except subprocess.TimeoutExpired:
            return "timeout"


def got(text):
    """The story flags a part's save holds, each with its scenario."""
    f = re.findall(r"^auto: flags saved: (.*)$", text, re.M)
    m = [x[2].split(":")[0] for x in STATE.finditer(text) if x[1] == "saved"]
    return {(m[-1], x) for x in f[-1].split()} if f and m else set()


def walked(text):
    return {(m, "map") for m in re.findall(r"^auto: tick \d+ map (\d+:\d+) \(\d+,\d+\)", text, re.M)}


def ways(a, k, save, state, plan, canary, log, known=frozenset(), stuck=0):
    """Part k once more from its own save in a.ways copies at once, each waiting a little longer before its first step (FFD_AUTO_SHIFT: no fight
    falls twice alike) and healing earlier or later (FFD_AUTO_LOW, percent); the run goes on from the copy that got furthest (what is new to the whole run, then its story flags, then its maps): its save, state and logs become part k's. stuck = n: not a defeat but a part that
    brought nothing new: n copies, each with another order of the ways that cost about the same (FFD_AUTO_MIX), some with the player's notes of vain tries gone; none got further: the part stays as it was."""
    base = "%s/ways%d" % (a.out, k)
    shutil.rmtree(base, ignore_errors=True)

    def one(n):
        d = "%s/%d" % (base, n)
        shutil.copytree("%s/save_before%d" % (a.out, k), d + "/save")
        # (stuck: three of four copies forget what the player hoped for in vain, where ways led, whom he asked -- his own notes, nothing of the game)
        forget = ((), ("hoped", "again"), ("hoped", "again", "hop", "edge"), ("hoped", "again", "hop", "done"))[n % 4] if stuck else ()
        with open("%s/state_before%d.txt" % (a.out, k)) as f, open(d + "/state.txt", "w") as g:
            g.writelines(x for x in f if x.split(" ")[0] not in forget)
        rc = play(a, k, d + "/save", d + "/state.txt", plan, {"FFD_AUTO_CANARY": canary, "FFD_AUTO_SHIFT": str(13 * n), "FFD_AUTO_LOW": str((85, 62, 70)[n % 3]), **({"FFD_AUTO_MIX": str(n)} if stuck else {})}, d + "/part%d.log" % k, a.timeout, d)
        text = open(d + "/part%d.log" % k, errors="replace").read()
        flags = re.findall(r"^auto: flags saved: (.*)$", text, re.M)
        good = rc == 0 and "field: game over" not in text and (bool(flags) or "event: GAME_CLEAR" in text)
        return good, len((got(text) | walked(text)) - known), len(flags[-1].split()) if flags else 9999 if good else 0, len(set(re.findall(r"map (\d+:\d+) ", text))), -n, rc

    many = stuck or a.ways
    with ThreadPoolExecutor(min(many, 26)) as ex:
        ends = sorted(ex.map(one, range(1, many + 1)), reverse=True)
    good, new, flags, maps, n, rc = ends[0]
    if stuck and not (good and new):
        print("     part %d brought nothing new, nor did %d other ways" % (k, many), flush=True)
        shutil.rmtree(base)
        return 0, open(log, errors="replace").read()
    n = -n
    d = "%s/%d" % (base, n)
    print("     part %d: %d of %d ways ended by their save; gone on from the one with FFD_AUTO_SHIFT=%d (%d story flags, %d maps)" % (
        k, sum(g[0] for g in ends), many, 13 * n, flags, maps) + (", FFD_AUTO_MIX=%d; new: %d" % (n, new) if stuck else ""), flush=True)
    shutil.rmtree(save)
    shutil.copytree(d + "/save", save)
    shutil.copy(d + "/state.txt", state)
    for f in os.listdir(d):
        if f.startswith("part%d." % k):
            shutil.copy(d + "/" + f, a.out + "/" + f)
    text = open(log, errors="replace").read()
    shutil.rmtree(base)
    return rc, text


def emu(tool, trace, log):
    e = dict(os.environ, PYTHONPATH=ROOT + "/build/pylib:" + ROOT + "/tools/parity")
    e.pop("LD_PRELOAD", None)
    with open(log, "w") as f:
        rc = childproc.run([sys.executable, ROOT + "/tools/parity/" + tool, SO, OBB, trace], cwd=ROOT, env=e, stdout=f, stderr=subprocess.STDOUT).returncode
    return rc, (open(log).read().strip().split("\n") or ["?"])[-1]


def chain(a):
    """--verify: the whole chain on disk, part after part: each began with the very state the part before it saved, none held an error, a soft lock or
    a lost fight; the scenarios in the order played; what was lent from outside."""
    ks = sorted(int(x[4:-4]) for x in os.listdir(a.out) if re.fullmatch(r"part\d+\.log", x))
    last, ended = None, False
    bad, before, order, ticks, won, maps, fights, lent = [], None, [], 0, 0, set(), set(), {}
    for k in ks:
        text = open("%s/part%d.log" % (a.out, k), errors="replace").read()
        marks = {m[1]: m.groups()[1:] for m in STATE.finditer(text)}
        if last is not None and k != last + 1:
            bad.append("part %d follows part %d" % (k, last))
        if last is not None and before is None:
            bad.append("part %d ended without a save, part %d went on" % (last, k))
        if before is not None and marks.get("begun") != before:
            bad.append("part %d did not begin with part %d's state: %s / %s" % (k, k - 1, marks.get("begun"), before))
        for x in sorted(set(re.findall(r"(?:ERROR: \w+Sanitizer|runtime error:|unhandled |field: STUCK|no picture|field: game over)[^\n]*", text))):
            bad.append("part %d: %s" % (k, x))
        for s in re.findall(r"^auto: scenario (\d+) begins", text, re.M):
            order.append(int(s))
        ticks += max([int(x) for x in re.findall(r"^auto: tick (\d+)", text, re.M)] or [0])
        won += len(re.findall(r"^battle: end \(victory\)", text, re.M))
        maps |= set(re.findall(r"^auto: tick \d+ map (\d+:\d+) ", text, re.M))
        fights |= set(re.findall(r"^battle: formation (\d+) \(", text, re.M))
        for x in re.findall(r"^auto: EXCEPTION (level|equipment|item)", text, re.M):
            lent[x] = lent.get(x, 0) + 1
        before, last = marks.get("saved"), k
        ended = "event: QUIT_TITLE" in text
    print("playthrough --verify: %d parts, %d ticks (%.0f hours of play), %d battles won, %d formations met, %d maps walked; scenarios begun: %s; lent: %s; %s" % (
        len(ks), ticks, ticks / 108000.0, won, len(fights), len(maps), " ".join(map(str, dict.fromkeys(order))), lent, "the end -> title" if ended else "not at the end"))
    for x in bad[:40]:
        print("  FAIL " + x[:260])
    print("playthrough --verify: %s" % ("%d faults" % len(bad) if bad else "every part began with the state the one before it saved"))
    return 1 if bad else 0


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--ffd", default=ROOT + "/build/release/ffd")
    p.add_argument("--out", required=True)
    p.add_argument("--parts", type=int, default=4)
    p.add_argument("--from", dest="first", type=int, default=0)
    p.add_argument("--ticks", type=int, default=60000)
    p.add_argument("--level", type=int, default=50)
    p.add_argument("--patience", type=int, default=60000)
    p.add_argument("--idle", type=int, default=4, help="that many parts without a new map: it stops")
    p.add_argument("--ways", type=int, default=6, help="after a defeat: so many copies of the save at once")
    p.add_argument("--stuck", type=int, default=0, help="after a part that brought no new story flag and no new map: so many copies of its save at once")
    p.add_argument("--trace", type=int, default=0)
    p.add_argument("--timeout", type=int, default=1500)
    p.add_argument("--verify", action="store_true", help="nothing is played: the chain of parts in --out is checked")
    a = p.parse_args()
    a.out, a.ffd = os.path.abspath(a.out), os.path.abspath(a.ffd)
    if a.verify:
        return chain(a)
    os.makedirs(a.out, exist_ok=True)
    save, state = a.out + "/save", a.out + "/auto_state.txt"
    if a.first == 0 and os.path.isdir(save):
        sys.exit("playthrough: %s holds a save already: another --out, or --from" % a.out)
    bad, before, total, maps, defeats, idle = 0, None, 0, [], 0, 0
    if a.first:
        m = [x for x in STATE.finditer(open("%s/part%d.log" % (a.out, a.first - 1), errors="replace").read()) if x[1] == "saved"]
        before = m[-1].groups()[1:] if m else None
    known = set()  # (every story flag and map the run has had)
    for k in range(a.first):
        if not os.path.exists("%s/part%d.log" % (a.out, k)):  # (a scout: it began in the middle)
            continue
        text = open("%s/part%d.log" % (a.out, k), errors="replace").read()
        known |= got(text) | walked(text)
    maps = sorted(m for m, x in known if x == "map")
    canary = os.environ.get("FFD_PLAY_CANARY", "")
    for k in range(a.first, a.parts):
        os.makedirs(save, exist_ok=True)
        if k:
            shutil.copytree(save, "%s/save_before%d" % (a.out, k), dirs_exist_ok=True)
        log = "%s/part%d.log" % (a.out, k)
        if os.path.exists(state):
            shutil.copy(state, "%s/state_before%d.txt" % (a.out, k))
        plan = "item 0\nfight 1\nauto %d %d %d\n" % (a.ticks, a.level, a.patience)
        rc = play(a, k, save, state, plan, {"FFD_AUTO_CANARY": canary if k else ""}, log, a.timeout)
        text = open(log, errors="replace").read()
        if k and "field: game over" in text:  # (a defeat: back to the last save, as a player would -- several ways at once, on from the best)
            defeats += 1
            print("     part %d: lost to %s; %d more ways from the save" % (k, (re.findall(r"^battle: formation (\d+ \([^\n]*)", text, re.M) or ["?"])[-1][:90], a.ways), flush=True)
            rc, text = ways(a, k, save, state, plan, canary, log, known)
            if "field: game over" in text:  # (every way lost: something else first, as a player would -- the event is left for now)
                where = (re.findall(r"^auto: tick \d+ map (\d+):(\d+) \S+ (?:a way is shut )?-> event (\d+)", text, re.M) or [None])[-1]
                shutil.rmtree(save)
                shutil.copytree("%s/save_before%d" % (a.out, k), save)
                if where:
                    with open("%s/state_before%d.txt" % (a.out, k), "a") as f:
                        f.write("leave %s %s %s\n" % where)
                shutil.copy("%s/state_before%d.txt" % (a.out, k), state)
                print("     part %d: every way lost; event %s is left for now" % (k, ":".join(where or ("?",))), flush=True)
                rc, text = ways(a, k, save, state, plan, canary, log, known)
        elif k and a.stuck and rc == 0 and "event: " + "GAME_CLEAR" not in text and "event: QUIT_TITLE" not in text and not (got(text) | walked(text)) - known:
            rc, text = ways(a, k, save, state, plan, canary, log, known, a.stuck)
        known |= got(text) | walked(text)
        fails = []
        marks = {m[1]: m.groups()[1:] for m in STATE.finditer(text)}
        end = (re.findall(r"^event sweep: (?!item).*", text, re.M) or ["the process ended (%s)" % rc])[-1]
        cleared = "event: GAME_CLEAR" in text or "event: QUIT_TITLE" in text
        if rc != 0 or not ("left the field" in end and ("saved" in marks or cleared)):
            fails.append("ended without its save: " + end[:120])
        if k and before and "begun" not in marks:
            fails.append("the save was not loaded")
        elif k and before:
            fails += ["the %s after the load is not the saved one: %s / %s" % (n, x, y) for n, x, y in zip(NAMES, marks["begun"], before) if x != y]
        fails += sorted(set(re.findall(r"(?:ERROR: \w+Sanitizer|runtime error:|unhandled |field: STUCK|no picture|field: game over)[^\n]*", text)))[:3]
        ticks = max([int(x) for x in re.findall(r"^auto: tick (\d+)", text, re.M)] or [0])
        total += ticks
        seen = list(dict.fromkeys(re.findall(r"^auto: tick \d+ map (\d+:\d+) \(\d+,\d+\)$", text, re.M)))
        new = [m for m in seen if m not in maps]
        maps += new
        rss = resource.getrusage(resource.RUSAGE_CHILDREN).ru_maxrss // 1024
        print("%s part %d: %d ticks, %d new maps (%s), %d battles won, %d run from, peak %d MB%s" % (
            "FAIL" if fails else "ok  ", k, ticks, len(new), " ".join(new[-6:]), len(re.findall(r"^battle: end \(victory\)", text, re.M)),
            len(re.findall(r"^battle: end \(escaped\)", text, re.M)), rss, "; THE SCENARIO'S END" if cleared else ""), flush=True)
        for x in fails:
            print("     " + x[:300])
        if a.trace and k and not fails:  # (the same load once more, with the trace)
            t = "%s/trace%d" % (a.out, k)
            shutil.copytree("%s/save_before%d" % (a.out, k), t + "_save", dirs_exist_ok=True)
            shutil.copy("%s/state_before%d.txt" % (a.out, k), t + "_state.txt")
            play(a, k, t + "_save", t + "_state.txt", "item 0\nfight 1\nauto %d %d %d\n" % (a.trace, a.level, a.patience),
                 {"FFD_FIELD_TRACE": t + ".ft", "FFD_BTL_TRACE": t + ".btl"}, t + ".log", a.timeout)
            runs = [("emu_fieldtick.py", t + ".ft")] + ([("emu_ticks.py", t + ".btl")] if os.path.exists(t + ".btl") and os.path.getsize(t + ".btl") else [])
            for tool, tr in runs:
                rc2, last = emu(tool, tr, tr + ".emu")
                print("%s part %d %s" % ("ok  " if rc2 == 0 else "FAIL", k, last[:200]), flush=True)
                fails += [last] if rc2 else []
        bad += bool(fails)
        before = marks.get("saved")
        idle = 0 if new else idle + 1
        if fails or cleared or idle >= a.idle:
            break
    print("playthrough: %d ticks, %d maps, exceptions: %s: %s" % (total, len(maps), ", ".join(sorted(set(
        x for k in range(a.first, a.parts) if os.path.exists("%s/part%d.log" % (a.out, k)) for x in re.findall(r"^auto: EXCEPTION (level \d+ for member \d+)", open("%s/part%d.log" % (a.out, k), errors="replace").read(), re.M)))) or "none",
        "FAIL" if bad else "every part ended by its save, every load brought it back"))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
