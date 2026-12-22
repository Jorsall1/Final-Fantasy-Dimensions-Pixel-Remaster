#!/usr/bin/env python3
"""common_events.py -- PHASE2.md STEP 6 (a): the COMMON EVENTS (256..281, the ones every map of a scenario shares: the player's step,
encounters, chests, the inn, the tents, the vehicles, the party's lists) played live in every scenario from hand-built starts, each against
the original tick by tick (event_sweep.py's items and tools; the same 26 scripts in all 15 scenarios, only scenario 1's 265 differs).

An item is <scenario>:10000:<event>:<300000 + number>; its start is made here (plan()):
  vehicles   0..5 beside the player on the world map or already ridden there, boarded, flown / sailed / walked, left again
  steps      long walks with encounters on (every reward of a step's list: areas, repel and lure items, jobs learnt)
  asked      the event started with the values its own IF lines ask for (its flags, variables, items, equipment, party), one combination a number

usage: common_events.py find  --ffd <binary> --out <dir> [--seen <file>] [--jobs N] [--rounds N]   writes <out>/common_items.txt, common_seen.txt
       common_events.py trace --ffd <binary> --out <dir> [--items <file>] [--every N] [--jobs N]     both sides, every tick
       common_events.py left  --out <dir> [--seen <file>]                                           the lines nothing ran, by event
"""
import argparse
import collections
import os
import random
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import event_sweep as es  # noqa: E402

BASE = 300000
WORLD = 1
# where the player stands on each scenario's world map (its own start cell and layer; 15 ships none)
START = {0: (67, 67, 0), 1: (78, 27, 0), 2: (78, 27, 0), 3: (42, 62, 0), 4: (73, 46, 0), 5: (53, 91, 0), 6: (50, 90, 0), 7: (86, 42, 0), 8: (139, 170, 0),
         9: (69, 154, 0), 10: (65, 15, 0), 11: (223, 64, 0), 12: (15, 40, 1), 14: (0, 6, 0)}
UP, DOWN, LEFT, RIGHT, CONFIRM, SELECT = 0, 1, 2, 3, 4, 8
SIDES = ((0, 1, DOWN), (0, -1, UP), (1, 0, RIGHT), (-1, 0, LEFT))
NV, NS, NR = 240, 100, 40  # numbers of the vehicles / steps / ride groups; the asked group goes on from there


FAR = 100000 - 4000  # numbers of the far group
# the world maps (the map's kind 1, --dump-maps)
WORLDS = {(0, 1), (0, 2), (0, 101), (0, 1708), (0, 2610), (0, 3100), (1, 1), (1, 1203), (2, 1), (2, 1203), (3, 1), (3, 2), (3, 3), (3, 10), (3, 301), (4, 1), (4, 2),
          (4, 101), (4, 103), (4, 1100), (5, 1), (5, 15), (6, 1), (6, 10), (6, 101), (7, 1), (7, 800), (8, 1), (8, 200), (9, 1), (10, 1), (10, 2), (10, 3), (10, 10),
          (10, 11), (10, 101), (10, 110), (11, 1), (11, 2), (11, 3), (12, 1), (12, 12), (12, 13), (12, 14), (14, 1), (14, 2)}


class Common(es.Sweep):
    def item(self, e, n):
        return self.plan(e, n - BASE) if n >= BASE else super().item(e, n)

    def plan(self, e, n):
        r = random.Random("%d:%d:%d" % (e.c, e.e, n))
        world = WORLD if e.c in START else self.maps[e.c][0]
        if n >= FAR:  # (the same groups from other places of the world maps, longer walks)
            n -= FAR
            return self.vehicle(e.c, 2 * NV + n, r) if n % 4 < 2 and e.c in START else self.ride(e.c, 2 * NV + n, r, world) if n % 4 == 2 else self.steps(e.c, 2 * NV + n, r, world)
        if n < NV and e.c in START:
            return self.vehicle(e.c, n, r)
        if n < NV + NS:
            return self.steps(e.c, n, r, world)
        if n < NV + NS + NR:
            return self.ride(e.c, n, r, world)
        return self.asked(e, n - NV - NS - NR, r, world)

    def place(self, c, n, r):
        """(map, (x, y, layer)): the scenario's own start on the world map; in the far group beside a random event of one of its
        world maps (a town's door, a harbour, a cave)."""
        if n < 2 * NV:
            return WORLD, START[c]
        m = r.choice([k for k in self.maps[c] if (c, k) in WORLDS])
        e = r.choice([x for x in self.evs if x.c == c and x.m == m and x.x > 1 and x.y > 1] or [self.by[c, m, 0]])
        return m, (max(0, e.x + r.randrange(-1, 2)), e.y + r.randrange(0, 3), e.layer)

    def vehicle(self, c, n, r):
        k, side, way, var = n % 6, n // 6 % 4, n // 24 % 5, n // 120
        world, (x, y, layer) = self.place(c, n, r)
        dx, dy, key = SIDES[side]
        ridden = way >= 3  # (the item starts on the vehicle: a load / a map change while riding)
        out = ["zero", "party 0 1 2 3 -1", "add 418 1", "result 0", "flag 0 50 1"]
        vx, vy = (x, y) if ridden else (x + dx, y + dy)
        for i, v in enumerate((world, vx, vy)):
            out.append("var 1 %d %d" % (3 * k + 2 + i, v))
        out.append("var 1 1 %d" % (n // 6 % 5))  # (the speed a map gives back)
        if ridden:
            out += ["flag 0 14 1", "var 0 4 %d" % k, "flag 0 %d 1" % (15 + min(k, 3))]
        if var:
            out.append("var 0 45 1")
        if way in (1, 4):
            out.append("flag 0 26 1")
        out += ["map %d %d %d %d %d %d %d" % (c, world, layer, x, y, side, n + 1), "run 1500", "manual 1"]
        press = lambda b, t, w: out.append("press %d %d %d" % (b, t, w))
        press(key, 3, 10)
        if not ridden:
            press(key, 10, 40)
        press(CONFIRM, 3, 120)
        for _ in range(3):
            for b in r.sample((UP, DOWN, LEFT, RIGHT), 4):
                press(b, r.choice((9, 30, 60)), 4)
            press(CONFIRM, 3, 100)
        out += ["press %d 3 60" % CONFIRM, "manual 0", "walk 200", "run 600"]
        return out

    def ride(self, c, n, r, world):
        """Long ways on a vehicle with the encounters on (the areas a vehicle has of its own), and the World Map button."""
        k = n % 6
        out = ["zero", "party 0 1 2 3 -1", "add 418 1", "result 0", "flag 0 50 1", "flag 0 2 0"]
        if c in START and n % 8 != 7:
            world, (x, y, layer) = self.place(c, n, r)
            out += ["var 1 %d %d" % (3 * k + 2 + i, v) for i, v in enumerate((world, x, y))]
            out += ["flag 0 14 1", "var 0 4 %d" % k, "map %d %d %d %d %d %d %d" % (c, world, layer, x, y, n % 4, n + 1)]
        else:
            out.append("map %d %d -1 0 0 %d %d" % (c, world, n % 4, n + 1))
        out += ["run 1500", "flag 0 2 0", "manual 1"] + ["press %d 3 60" % b for b in (SELECT, SELECT, 5, 5)]
        return out + ["manual 0", "flag 0 2 0", "var 2 31 %d" % (n % 2), "walk 2500", "run 600"]

    def steps(self, c, n, r, world):
        near = [m for m in self.maps[c] if m >= 100]
        m = world if n % 3 == 0 else r.choice(near)
        out = ["zero", "party 0 1 2 3 -1", "result %d" % r.choice((0, 0, 0x400)), "var 1 1 %d" % r.randrange(5)]
        for i in (2, 9, 27, 28, 29):
            out.append("flag 0 %d %d" % (i, r.random() < 0.3))
        for i in (15, 16, 80, 82, 83, 84, 85):
            out.append("var 0 %d %d" % (i, r.choice((0, 1, 2, 6, 20))))
        if n % 3 != 2:
            out += ["learn 2", "learn 7"]
        if n % 2:
            out.append("equip %d 47 232 250 393 393" % (n // 2 % 4))
        return out + ["map %d %d -1 0 0 %d %d" % (c, m, n % 4, n + 1), "run 1500", "walk 2500", "run 600"]

    def asked(self, e, n, r, world):
        cl = [e] + [x for x in self.closure(e) if x is not e and x.m == es.COMMON]
        out, late = ["zero"], []
        party = r.sample(range(0, 16), r.choice((1, 2, 4, 5)))
        if n % 3 == 0:  # (a party of eight, as the late scenarios')
            party = r.sample(range(0, 8), 8)
        out.append("party " + " ".join(map(str, party + [-1] * ((8 if len(party) > 5 else 5) - len(party)))))
        q = r.choice((0.2, 0.5, 0.8))
        for t, i in sorted({x for c in cl for x in c.flags}):
            (late if t in (2, 3) else out).append("flag %d %d %d" % (t, i, r.random() < q))
        for i in range(8):
            if n % 4 == 1:
                late.append("flag 3 %d %d" % (i, r.random() < 0.5))
        vs = collections.defaultdict(set)
        for c in cl:
            for k, v in c.vars.items():
                vs[k] |= v
        for i in range(18):  # (the words a caller hands over: lines 0.. copy them before the IFs read them)
            vs[(2, i)] |= {0, 1, 2}
        for i in range(8) if e.e == 273 else ():
            vs[(3, i)] |= {0, 1, 2, 3}
        for i in range(2, 20) if e.e in (261, 267, 268, 269) else ():
            vs[(1, i)] |= {WORLD, 5, 40}
        for (t, i), v in sorted(vs.items()):
            (late if t in (2, 3) else out).append("var %d %d %d" % (t, i, r.choice(sorted(v | {0, 1}))))
        out.append("gil %d" % r.choice((5, 50, 900000)))
        out += ["add %d 1" % i for i in (393, 417, 418) if r.random() < 0.5]
        if r.random() < 0.5:
            out.append("equip %d 47 232 250 393 393" % party[0])
        out += ["flag 5 %d %d" % (i, r.random() < 0.5) for i in sorted({x for c in cl for x in c.sysflags}) if 0 <= i < 32]
        out.append("result %d" % r.choice((0, 0x400)))
        m = world if n % 2 == 0 else r.choice(self.maps[e.c])
        out.append("map %d %d -1 0 0 %d %d" % (e.c, m, n % 4, r.randrange(1, 1 << 30)))
        if n % 5 < 3:
            out.append("run 1500")
        return out + late + ["start %d" % e.e, "run 3000"] + (["walk 60"] if n % 4 == 1 else [])


def load_seen(paths):
    seen = set()
    for p in paths:
        for l in open(p):
            w = l.split()
            if len(w) == 4 and int(w[1]) == es.COMMON:
                seen.add(tuple(map(int, w)))
    return seen


def ranges(v):
    r = []
    for k in sorted(v):
        if r and r[-1][1] == k - 1:
            r[-1][1] = k
        else:
            r.append([k, k])
    return ",".join(str(a) if a == b else "%d-%d" % (a, b) for a, b in r)


# The common events the engine starts itself (boot conditions auto / parallel / range, the step, the bump, the buttons, a used item); the others run
# only where a script of the scenario calls them (265: a used item, the item records' event word 1..6 -- Tent, Cottage, World Map ...).
ENGINE = {256, 257, 258, 260, 261, 262, 263, 265, 267, 270, 271, 272, 275, 280, 281}


def verdict(s, e, k):
    """Why line k of common event e cannot run in a real game of its scenario (the proof in short), or None: open."""
    c, i = e.c, e.e
    if i == 265 and k in range(34, 43) or i == 265 and k == 51:
        return "item 417's count is always 0: AddItem @ 0x3e3188 refuses its kind 0x19"
    if (i, k) in ((262, 65), (265, 18), (265, 111)):
        return "behind a call that leaves the map (257 a battle, 260 / 265:4 another map): the caller's script never goes on"
    if (c, k) in ((15, 12),) and i == 260 or c == 15 and (i in (268, 269, 270, 274) or i == 267 and k > 0 or i == 261 and k in {1, *range(10, 34), *range(42, 57)} or
                                                      i == 260 and 12 <= k <= 20 or i == 271 and k in (6, 7) or i == 280 and k in (11, 12)):
        return "scenario 15 ships no world map (map kind 1), no vehicle and no World Map button"
    if c in (14, 15) and i == 262:
        return "no encounters: ratio 0 on all of scenario 15's maps and on the five of 14 that give the player control (1401, 1441, 1450, 1451, 1452)"
    if i not in ENGINE and not started(s, c, i):
        return "no script of the scenario calls the event"
    if i == 262 and k in (69, 72) and c != 4:
        return "vehicle 4 (variable 0:4 == 4): only scenario 4's scripts place it (CALL 269)"
    return None


def started(s, c, i, seen=()):
    """A map's script calls the common event, or a common one that is itself started does."""
    s.callers(s.evs[0])
    return any(x.m != es.COMMON or x.e in ENGINE or x.e != i and x.e not in seen and started(s, c, x.e, (*seen, i)) for x, _, _ in s.called.get((c, es.COMMON, i), ()))


def left(s, seen):
    """The lines not run, each with its verdict: "cannot happen" with the proof, or "open"."""
    count, runs = collections.Counter(), collections.defaultdict(list)
    by = collections.defaultdict(list)
    for e in (x for x in s.evs if x.m == es.COMMON):
        for k in range(len(e.lines)):
            if (e.c, e.m, e.e, k) in seen:
                count["run"] += 1
                continue
            why = verdict(s, e, k)
            count["cannot happen" if why else "open"] += 1
            by[why or "open", e.e, k].append(e.c)
    for (why, i, k), cs in by.items():
        runs[why, i, tuple(cs)].append(k)
    for (why, i, cs), ks in sorted(runs.items(), key=lambda x: (x[0][0] == "open", x[0][0], x[0][1], -len(x[0][2]))):
        print("%s | %d lines %s | %s" % (why, i, ranges(ks), "every scenario" if len(cs) == 15 else "scenarios " + ",".join(map(str, cs))))
    print("common events: " + ", ".join("%s %d" % x for x in count.most_common()) + ", all %d" % sum(count.values()))


def find(s, a, seen):
    evs = [e for e in s.evs if e.m == es.COMMON and e.lines and (a.scenario < 0 or e.c == a.scenario)]
    keep, per = [], 40
    import concurrent.futures
    for rnd in range(a.first, a.first + a.rounds):
        want = [e for e in evs if any((e.c, es.COMMON, e.e, k) not in seen for k in range(len(e.lines)))]
        todo = [(e, BASE + NV + NS + NR + rnd * per + k) for e in want for k in range(per)]
        first = {e.c: e for e in want if e.e in (262, 265, 267, 268, 261, 269)}
        if rnd % 2 and not a.plain:  # (M119's directed items: the state the IFs on a path to each next line ask for)
            todo = [(e, b + 10 * k + v) for e in want for k in es.edge(s, e, seen) for b in (100000, 200000) for v in range(rnd // 2 % 2 * 5, rnd // 2 % 2 * 5 + 5)]
        if a.far:
            todo = [(s.by[c, es.COMMON, 261], BASE + FAR + n) for c in sorted({e.c for e in want}) for n in range(rnd * 150, rnd * 150 + 150)]
        elif rnd < 4:
            todo += [(s.by[c, es.COMMON, 261], BASE + n) for c in first for n in range(rnd * (NV + NS + NR) // 4, (rnd + 1) * (NV + NS + NR) // 4)]
        with concurrent.futures.ThreadPoolExecutor(a.jobs) as ex:
            for res, _ in ex.map(lambda p: s.play("cf%d_%d" % (rnd, p[0]), p[1], False), enumerate(es.chunks(todo, 30))):
                for it, t, how, lines in res:
                    if es.odd_end(how):
                        print("odd: %s %s" % (es.key(it), how), flush=True)
                    new = [x for x in lines if x[1] == es.COMMON and x not in seen]
                    seen.update(new)
                    if new:
                        keep.append((it, len(new)))
        print("round %d: %d items, %d common lines run, %d items kept" % (rnd, len(todo), len(seen), len(keep)), flush=True)
    with open(a.out + "/common_items.txt", "a" if a.more else "w") as f:
        f.writelines("%s %d\n" % (es.key(it), n) for it, n in keep)
    with open(a.out + "/common_seen.txt", "w") as f:
        f.writelines("%d %d %d %d\n" % x for x in sorted(seen))


def main():
    p = argparse.ArgumentParser()
    p.add_argument("mode", choices=("find", "trace", "left"))
    p.add_argument("--ffd", default=es.ROOT + "/build/release/ffd")
    p.add_argument("--out", required=True)
    p.add_argument("--seen", action="append", default=[])
    p.add_argument("--items", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), "common_items.txt"))
    p.add_argument("--jobs", type=int, default=28)
    p.add_argument("--rounds", type=int, default=6)
    p.add_argument("--first", type=int, default=0, help="find: the first round's number")
    p.add_argument("--plain", action="store_true", help="find: only this tool's own items")
    p.add_argument("--far", action="store_true", help="find: the vehicles and walks from other places of the world maps")
    p.add_argument("--every", type=int, default=1)
    p.add_argument("--scenario", type=int, default=-1)
    p.add_argument("--chunk", type=int, default=12)
    p.add_argument("--timeout", type=int, default=5400)
    p.add_argument("--port-timeout", type=int, default=900)
    p.add_argument("--more", action="store_true", help="find: add to <out>/common_items.txt")
    a = p.parse_args()
    a.ffd, a.out = os.path.abspath(a.ffd), os.path.abspath(a.out)
    s = Common(argparse.Namespace(**{**vars(a), "mode": "unrun" if a.mode == "left" else a.mode}))
    seen = load_seen(a.seen)
    if a.mode == "find":
        find(s, a, seen)
        return 0
    if a.mode == "left":
        left(s, seen)
        return 0
    items = []
    for k in [l.split()[0] for l in open(a.items) if l.strip() and l[0] != "#"][::a.every]:
        c, m, e, n = map(int, k.split(":"))
        if a.scenario < 0 or c == a.scenario:
            items.append((s.by[c, m, e], n))
    return 1 if es.trace(s, a, items) else 0


if __name__ == "__main__":
    sys.exit(main())
