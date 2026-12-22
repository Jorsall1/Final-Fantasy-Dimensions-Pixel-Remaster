#!/usr/bin/env python3
"""optional.py -- PHASE2.md STEP 6 (c), B12b (Milestone 220): THE OPTIONAL AREAS AND SIDE QUESTS. What the continuous playthrough (tools/playthrough.py)
never entered or did, from the data, played from that run's own saves by the same auto-player (the pad's keys only; nothing set but its listed exceptions).

An entry: a map with events that the run never entered, or an event with a reward line (REWARD below: an item, a chest = CALL 259, a battle = CALL 257, a
shop, magic, job points, a rest) that never got to one of them (which of several enemies or prizes a script draws is the event sweep's). Common events (map 10000) are STEP 6 (a)'s; scenario 1 cannot be entered (Milestone 219).

  list   the entries, those done by --cov's parts and those still open: <out>/open.txt ("<scenario> <map> <event | -1>"), <out>/list.txt with the ways in
  play   scouts: saves of the run (--per a scenario, spread over its parts) go on side by side, each in a folder of its own, for --parts parts of
         --ticks ticks, aiming at the open entries first (FFD_AUTO_WANT); every part is checked as in playthrough.py (its save, the state after the
         load, no soft lock, no error); what they ran counts for the list from then on
usage: optional.py <list|play> --run <dir of the playthrough> --out <dir> [--scenario s,s] [--from-parts k,k] [--direct] [--turn N] [--also dir,dir] [--per N] [--parts N] [--ticks N] [--jobs N] [--ffd <binary>]
"""
import argparse
import collections
import glob
import os
import re
import shutil
import sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, "parity")]
import event_sweep as ev  # noqa: E402
import playthrough as pt  # noqa: E402

REWARD = {"ITEM_ADD", "SHOP", "MAGIC_CONTROL", "RECOVER", "MEMBER_JOB_POINT_CONTROL"}
PICK = {1, 2, 3, 6, 7, 8}  # the boots one walks to or speaks to
BAD = r"(?:ERROR: \w+Sanitizer|runtime error:|unhandled |field: STUCK|no picture)[^\n]*"


def coverage(dirs):
    seen = set()
    for d in dirs:
        for f in glob.glob(d + "/part*.cov"):
            for l in open(f):
                w = l.split()
                if len(w) == 5 and w[0] == "c":
                    seen.add(tuple(map(int, w[1:])))
    return seen


GROUP = (0, 0, 1, 2, 1, 2, 1, 2, 1, 2, 3, 4, 4, 0, 4, 4)  # (the scenario's group of story words: GameClass's story data, autoplan::GroupOf)


def written(evs, own=True):
    """{(group, story variable 1:n): the numbers a script stores there} -- a map to go back to is kept in one.
    own=False: without what a map stores of itself (to come back to it one must have been there: no first way in)."""
    got = collections.defaultdict(set)
    for e in evs:
        for name, l in e.lines:
            if name == "VARIABLE_SET_LIST" and len(l) > 8 and l[1] == 1:
                for i in range(l[2]):
                    if 6 * i + 9 <= len(l):
                        got[GROUP[e.c], ev.s16(l, 3 + 6 * i)].add(ev.s32(l, 5 + 6 * i))
            elif name == "VARIABLE" and len(l) > 16 and ev.s16(l, 3) == 1 and ev.s16(l, 7) == 0:
                got[GROUP[e.c], ev.s16(l, 5)].add(ev.s32(l, len(l) - 4) if 9 <= l[1] <= 10 else e.m if l[1] == 5 and own else -1)
    return got


def dests(e, stored=None):
    """(scenario, map) the event leads to: CALL 260 (variable 2:0 = the map: a number, the own map +- n, or a story variable's: `stored`) and
    TELEPORT; variable 5:3 set before it = another scenario."""
    out, r0, sc = set(), set(), e.c
    for name, l in e.lines:
        if name == "VARIABLE_SET_LIST" and len(l) > 8 and l[1] == 2:
            for i in range(l[2]):
                if 6 * i + 9 <= len(l) and ev.s16(l, 3 + 6 * i) == 0:
                    r0 = {ev.s32(l, 5 + 6 * i)}
        elif name == "VARIABLE" and len(l) > 16 and ev.s16(l, 3) == 5 and ev.s16(l, 5) == 3 and 9 <= l[1] <= 10:
            sc = ev.s32(l, len(l) - 4)
        elif name == "VARIABLE" and len(l) > 16 and ev.s16(l, 3) == 2 and ev.s16(l, 5) == 0:
            op, n = ev.s16(l, 7), ev.s32(l, len(l) - 4)
            if 9 <= l[1] <= 10:
                r0 = {n} if op == 0 else {x + n for x in r0} if op == 1 else {x - n for x in r0} if op == 2 else set()
            elif l[1] == 5 and op == 0:  # (party(0, 1, 5): the map he is on)
                r0 = {e.m}
            else:
                r0 = set(stored.get((GROUP[e.c], n), ())) - {-1} if stored and l[1] == 3 and ev.s16(l, 11) == 1 else set()
        elif name == "TELEPORT" and len(l) > 3:
            out |= {(sc, x) for x in (r0 if l[1] & 1 else {ev.s16(l, 2)})}
        elif name == "CALL" and len(l) > 6 and not l[2] & 1 and ev.s16(l, 3) == 260:
            out |= {(sc, x) for x in r0}
    return out


def dead(evs):
    """What no play can reach, by the scripts alone -> {(scenario, map, event or -1): the reason}. A map: no way leads there from a map that can be reached
    (the scenarios' first maps are reached by the scenario's start; the common event 265's debug jump is no way). An event: called only and nothing on
    its map calls it, or its map is dead."""
    stored = written(evs)
    calls, byreg, ways = collections.defaultdict(set), set(), collections.defaultdict(set)
    for e in evs:
        for k, (name, l) in enumerate(e.lines):
            if name == "CALL" and len(l) > 6:
                if l[2] & 1:
                    byreg.add((e.c, e.m))
                elif ev.s16(l, 3) < 256:
                    calls[e.c, e.m, ev.s16(l, 3)].add(e.e)
    out = {}
    for e in evs:
        if e.m != ev.COMMON and e.boot == "call_only" and not calls[e.c, e.m, e.e] - {e.e} and (e.c, e.m) not in byreg:
            out[e.c, e.m, e.e] = "no script calls it"
    first_ways, others = collections.defaultdict(set), written(evs, own=False)
    for e in evs:
        if e.m != ev.COMMON and (e.c, e.m, e.e) not in out:
            for d in dests(e, stored):
                ways[d].add((e.c, e.m, e.e))
            for d in dests(e, others):
                first_ways[d].add((e.c, e.m, e.e))
    maps = {(e.c, e.m) for e in evs if e.m != ev.COMMON}
    first = {(c, min(m for x, m in maps if x == c)) for c in {x for x, _ in maps}} | {(14, 1101), (15, 0)}
    live, todo = set(first), list(first)
    leads = collections.defaultdict(set)
    for d, w in first_ways.items():
        for x in w:
            leads[x[:2]].add(d)
    while todo:
        for d in leads[todo.pop()] & maps - live:
            live.add(d)
            todo.append(d)
    a = {m: "no way in: no script of a map that can be reached leads there" for m in maps - live}
    for e in evs:
        if (e.c, e.m) in a:
            out[e.c, e.m, e.e] = a[e.c, e.m]
    out.update({(c, m, -1): why for (c, m), why in a.items()})
    return out, ways


def chest(e):
    """The chest flag (type 3) of a treasure event: variable 2:12 before its CALL 259; the same number in one scenario = the same
    treasure on another copy of the map, gone once one of them was opened (the words are kept per group of scenarios: FieldClass, +64 a group)."""
    for name, l in e.lines:
        if name == "VARIABLE_SET_LIST" and len(l) > 8 and l[1] == 2:
            for i in range(l[2]):
                if 6 * i + 9 <= len(l) and ev.s16(l, 3 + 6 * i) == 12:
                    return ev.s32(l, 5 + 6 * i)
    return None


def entries(a):
    """-> {(scenario, map, event or -1): done?}, the ways in {(scenario, map): [(scenario, map, event)]}"""
    os.makedirs(a.out, exist_ok=True)
    evs = ev.load_events(a.ffd, a.out)
    seen = coverage([a.run] + a.also + glob.glob(a.out + "/s*_*"))
    entered = {x[:2] for x in seen}
    a.dead, into = dead(evs)
    wrong = [k for k in a.dead if ((k[:2] in entered) if k[2] < 0 else (k + (0,)) in seen)]
    if wrong:  # (the proof's own check: nothing it calls out of reach was ever played)
        sys.exit("optional: called out of reach, but played: %s" % wrong[:8])
    main = {x[:2] for x in coverage([a.run])} if a.mode == "list" else entered
    got = {}
    for c, m in sorted({(e.c, e.m) for e in evs if e.c != 1 and e.m != ev.COMMON}):
        if (c, m) not in main or (c, m) not in entered:
            got[c, m, -1] = (c, m) in entered
    first = coverage([a.run]) if a.mode == "list" else seen
    for e in evs:
        if e.c == 1 or e.m == ev.COMMON:
            continue
        calls = {k for k, to, _ in e.enter if to in (257, 259)}
        lines = [k for k, (name, _) in enumerate(e.lines) if name in REWARD or k in calls]
        if lines and not any((e.c, e.m, e.e, k) in first for k in lines):
            got[e.c, e.m, e.e] = any((e.c, e.m, e.e, k) in seen for k in lines)
    opened = {}
    for e in evs:
        if e.m != ev.COMMON and any(to == 259 and (e.c, e.m, e.e, k) in seen for k, to, _ in e.enter) and chest(e):
            opened[e.c, chest(e)] = (e.c, e.m, e.e)
    a.same = {}
    for e in evs:
        if not got.get((e.c, e.m, e.e), True) and any(to == 259 for _, to, _ in e.enter) and (e.c, chest(e)) in opened:
            got[e.c, e.m, e.e] = True
            a.same[e.c, e.m, e.e] = opened[e.c, chest(e)]
    got.update({k: False for k in a.dead if k in got})  # (each entry has one verdict: a chest out of reach stays so, its twin opened or not)
    return got, into, evs


def report(a):
    got, into, evs = entries(a)
    by = {(e.c, e.m, e.e): e for e in evs}
    table = collections.defaultdict(collections.Counter)
    with open(a.out + "/open.txt", "w") as f, open(a.out + "/list.txt", "w") as g:
        for k, done in sorted(got.items()):
            kind = "maps" if k[2] < 0 else "events"
            table[k[0]][kind] += 1
            table[k[0]][kind + " done"] += done
            ways = sorted(set(into[k[:2]]) - {x for x in into[k[:2]] if x[:2] == k[:2]})
            how = "from " + " ".join("%d:%d:%d" % x for x in ways[:6]) if k[2] < 0 and ways else "" if k[2] < 0 else "boot " + by[k].boot
            table[k[0]][kind + " dead"] += k in a.dead
            if not done and k not in a.dead:
                f.write("%d %d %d\n" % k)
            g.write("%d:%d%s %s %s\n" % (k[0], k[1], "" if k[2] < 0 else ":%d" % k[2], "done" if done else "cannot be reached: " + a.dead[k] if k in a.dead else "open", how + (" (the treasure of %d:%d:%d)" % a.same[k] if k in a.same else "")))
    for c in sorted(table):
        t = table[c]
        print("scenario %2d: maps %3d of %3d (%d cannot be reached), events %3d of %3d (%d cannot)" % (
            c, t["maps done"], t["maps"], t["maps dead"], t["events done"], t["events"], t["events dead"]))
    n = sum(k in a.dead for k in got)
    print("optional: %d entries, %d done, %d cannot be reached, %d open" % (len(got), sum(got.values()), n, len(got) - n - sum(got.values())), flush=True)


def starts(a):
    """{the scenario: [the parts of the run that begin in it]}"""
    got = collections.defaultdict(list)
    for p in glob.glob(a.run + "/part*.log"):
        k = int(re.search(r"part(\d+)\.log$", p)[1]) + 1
        m = [x for x in pt.STATE.finditer(open(p, errors="replace").read()) if x[1] == "saved"]
        if m and os.path.exists("%s/state_before%d.txt" % (a.run, k)):
            got[int(m[-1][2].split(":")[0])].append(k)
    return {c: sorted(v) for c, v in got.items()}


def direct(a):
    """[(the group's name, a part of the run)] and a list of its own per group: the open entries of one neighbourhood (scenario, map / 100), played from the
    part after a map that leads there was first entered, the last part of the scenario, and two of the open world (from scenario 11 on everything lies open)."""
    got, into, _ = entries(a)
    left = [k for k in got if not got[k] and k not in a.dead]
    first, last = {}, {}
    logs = sorted((int(re.search(r"part(\d+)\.log$", p)[1]), p) for p in glob.glob(a.run + "/part*.log"))
    for n, p in logs:
        for m in re.findall(r"^auto: tick \d+ map (\d+:\d+) \(\d+,\d+\)", open(p, errors="replace").read(), re.M):
            k = tuple(map(int, m.split(":")))
            first.setdefault(k, n)
            last[k] = n
    late = [n for n, _ in logs if first.get((11, 1), 1 << 30) < n <= last.get((11, 1), 0)]
    has = {n for n, _ in logs if n and os.path.exists("%s/state_before%d.txt" % (a.run, n)) and os.path.exists("%s/save_before%d" % (a.run, n))}
    groups = collections.defaultdict(list)
    for k in left:
        groups[k[0], k[1] // 100].append(k)
    todo = []
    os.makedirs(a.out + "/want", exist_ok=True)
    for (c, h), ks in sorted(groups.items()):
        name = "g%d.%d" % (c, h)
        with open("%s/want/%s.txt" % (a.out, name), "w") as f:
            f.writelines("%d %d %d\n" % k for k in sorted(ks))
        near = {x[:2] for k in ks for x in into[k[:2]]} | {k[:2] for k in ks}
        at = {n + d for m in near if m in first and m[0] == c for n in (first[m], last[m]) for d in (0, 1)} if c < 11 else set()
        at = sorted(at & has)
        at = at if len(at) <= a.per - 2 else [at[len(at) * i // (a.per - 2)] for i in range(a.per - 2)]
        world = [n for n in late if n in has] if c != 12 else [n for m, n in first.items() if m[0] == 12 and n in has]
        world = sorted(set(world))
        n = a.per - len(at)
        at += [world[len(world) * (2 * i + 1 + a.turn % 2) // (2 * n + 1)] for i in range(n)] if world else []
        todo += [(name, k) for k in sorted(set(at))]
    return todo


def scout(a, c, k):
    """The run's save before its part k goes on for a.parts parts of its own (c: the scenario, or a directed scout's group)."""
    d = "%s/s%s_%d" % (a.out, c, k)
    want = "%s/want/%s.txt" % (a.out, c) if isinstance(c, str) else a.out + "/open.txt"
    os.makedirs(d, exist_ok=True)
    done = sorted(int(x[4:-4]) for x in os.listdir(d) if re.fullmatch(r"part\d+\.log", x))
    n0 = done[-1] + 1 if done else 1
    save, state = d + "/save", d + "/auto_state.txt"
    if not done:
        shutil.rmtree(save, ignore_errors=True)
        shutil.copytree("%s/save_before%d" % (a.run, k), save)
        shutil.copy("%s/state_before%d.txt" % (a.run, k), state)
    msg, maps = [], set()
    for n in range(n0, n0 + a.parts):
        log = "%s/part%d.log" % (d, n)
        before = None
        if n > 1:
            m = [x for x in pt.STATE.finditer(open("%s/part%d.log" % (d, n - 1), errors="replace").read()) if x[1] == "saved"]
            before = m[-1].groups()[1:] if m else None
        shutil.copytree(save, "%s/save_before%d" % (d, n), dirs_exist_ok=True)
        shutil.copy(state, "%s/state_before%d.txt" % (d, n))
        a2 = argparse.Namespace(**dict(vars(a), out=d))
        rc = pt.play(a2, n, save, state, "item 0\nfight 1\nauto %d %d 60000\n" % (a.ticks, a.level), {"FFD_AUTO_WANT": want, "FFD_AUTO_SHIFT": str(7 * a.turn)}, log, a.timeout)
        text = open(log, errors="replace").read()
        maps |= set(re.findall(r"^auto: tick \d+ map (\d+:\d+) ", text, re.M))
        marks = {m[1]: m.groups()[1:] for m in pt.STATE.finditer(text)}
        bad = sorted(set(re.findall(BAD, text)))
        if before and marks.get("begun") != before:
            bad.append("the state after the load is not the saved one")
        lost = "field: game over" in text
        if lost or rc != 0 or "saved" not in marks:
            bad += [] if lost else ["ended without its save (%s)" % rc]
            if lost:
                msg.append("part %d lost to %s" % (n, (re.findall(r"^battle: formation (\d+ \([^\n]*)", text, re.M) or ["?"])[-1][:60]))
        msg += ["part %d: %s" % (n, x[:160]) for x in bad]
        if lost or bad:
            break
    return c, k, maps, msg


def play(a):
    report(a)
    want = {tuple(map(int, l.split()))[:1] for l in open(a.out + "/open.txt")}
    at = starts(a)
    todo = []
    for c in sorted(at):
        if (a.scenario and c not in a.scenario) or (c < 11 and (c,) not in want):
            continue
        ks = at[c]
        n = min(a.per, len(ks))
        todo += [(c, ks[(len(ks) - 1) * i // max(1, n - 1)] if n > 1 else ks[-1]) for i in range(n)]
    if a.from_parts:
        todo = [(c, k) for c in at for k in at[c] if k in a.from_parts]
    if a.direct:
        todo = [(c, k) for c, k in direct(a) if not os.path.exists("%s/s%s_%d/part%d.log" % (a.out, c, k, a.parts))]  # (a round goes on where it was stopped)
    todo = sorted(set(todo), key=str)
    print("optional: %d scouts" % len(todo), flush=True)
    before = {x for x, y in entries(a)[0].items() if not y}
    with ThreadPoolExecutor(a.jobs) as ex:
        for c, k, maps, msg in ex.map(lambda x: scout(a, *x), todo):
            print("scout %s:%d: %d maps%s" % (c, k, len(maps), "; " + "; ".join(msg) if msg else ""), flush=True)
    after = {x for x, y in entries(a)[0].items() if not y}
    print("optional: %d entries closed by these scouts" % len(before - after))
    a.mode = "list"
    report(a)


def main():
    p = argparse.ArgumentParser()
    p.add_argument("mode", choices=("list", "play"))
    p.add_argument("--run", required=True)
    p.add_argument("--out", required=True)
    p.add_argument("--ffd", default=pt.ROOT + "/build/release/ffd")
    p.add_argument("--scenario", type=lambda s: [int(x) for x in s.split(",")], default=[])
    p.add_argument("--from-parts", type=lambda s: [int(x) for x in s.split(",")], default=[])
    p.add_argument("--direct", action="store_true", help="play: scouts with one neighbourhood's open entries each")
    p.add_argument("--turn", type=int, default=0, help="another round: other parts, other waits")
    p.add_argument("--per", type=int, default=4)
    p.add_argument("--also", type=lambda s: s.split(","), default=[], help="other playthroughs' folders: what they played counts too")
    p.add_argument("--parts", type=int, default=2)
    p.add_argument("--ticks", type=int, default=60000)
    p.add_argument("--level", type=int, default=99)
    p.add_argument("--jobs", type=int, default=24)
    p.add_argument("--timeout", type=int, default=900)
    a = p.parse_args()
    a.run, a.out, a.ffd = os.path.abspath(a.run), os.path.abspath(a.out), os.path.abspath(a.ffd)
    if a.mode == "list":
        report(a)
    else:
        play(a)
    return 0


if __name__ == "__main__":
    sys.exit(main())
