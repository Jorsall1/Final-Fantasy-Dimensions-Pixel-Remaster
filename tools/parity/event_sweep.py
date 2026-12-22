#!/usr/bin/env python3
"""event_sweep.py -- every event of every map of all scenarios against the original (CLAUDE.md item (11), Milestone 117).

The port plays a plan (game/event_sweep.cpp): one item = a map of a scenario loaded with some script state, one of its events
started, run until it ends (keys pressed, choices picked at random, battles answered with a result word). emu_fieldtick.py runs the
same items on the original's SceneMain and compares every tick: state, records, per-tick calls.

  find    the port alone (fast): every event once with empty flags, then again with the flags / variables its IF lines ask for set
          at random, as long as that runs script lines nothing ran before. Writes <out>/items.txt, the items worth comparing.
  trace   the items of items.txt on both sides, in chunks over --jobs processes; <out>/report.txt has every difference.
  report  the coverage and the differences again.
  unrun   the script lines nothing ran, per scenario and by the reason; <out>/unrun.txt has the ones whose state was not found.
  scenario  scenario_replays.txt: the opening, a key event, a boss, the save and the load of every scenario.
  one     --key <scenario:map:event[:n]>: only these items, with their trace kept.

usage: event_sweep.py <find|trace|report|one|scenario> --ffd <binary> --out <dir> [--jobs N] [--scenario c] [--rounds N] [--every N] [--key K]
                      [--replays <file>]   (the kept items: tools/parity/event_replays.txt)
"""
import argparse
import collections
import concurrent.futures
import heapq
import os
import random
import re
import shutil
import subprocess
import childproc
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SO = ROOT + "/orig/android/lib/arm64-v8a/libjniproxy.so"
OBB = ROOT + "/orig/android/assets/main.obb"
COMMON = 10000
os.environ["FFD_SCRIPT_HELP"] = "1"  # (T15: the port leaves a script's "How to play" page out; the original has it)
NO_LEAKS = "detect_leaks=0:strict_string_checks=1"  # (the GL driver's; run_tests.sh's own replays check for leaks)


def s16(l, i):
    v = l[i] << 8 | l[i + 1]
    return v - 0x10000 if v & 0x8000 else v


def s32(l, i):
    v = int.from_bytes(bytes(l[i:i + 4]), "big")
    return v - (1 << 32) if v >> 31 else v


class Event:
    def __init__(self, c, m, e, x, y, boot, layer=0):
        self.c, self.m, self.e, self.x, self.y, self.boot, self.layer = c, m, e, x, y, boot, layer
        self.lines = []  # [(name, bytes with the opcode at 0)]
        self.sysflags = set()
        self.flags, self.vars, self.items, self.calls = set(), collections.defaultdict(set), set(), set()
        self.enter = []  # the CALLs: (line, event, its first line)

    def scan(self):
        for name, l in self.lines:
            if name == "IF" and len(l) > 0x15:
                for k, t, i, b in ((3, 6, 8, 1), (0xD, 0x10, 0x12, 4)):
                    if l[1] >> b & 1 or l[1] >> (b + 1) & 1:
                        continue
                    if l[k] == 1 and s16(l, t) == 5:
                        self.sysflags.add(s32(l, i))
                    elif l[k] == 1 and 0 <= s16(l, t) <= 4:
                        self.flags.add((s16(l, t), s32(l, i)))
                    elif l[k] == 3 and s16(l, t) in (0, 1, 3, 4):
                        other = s32(l, 0x12 if k == 3 else 8)
                        self.vars[(s16(l, t), s32(l, i))].add(other)
                    elif l[k] == 7:
                        self.items.add(s32(l, 4) if False else s16(l, 4))
            elif name == "CALL" and len(l) > 3:
                self.calls.add(l[2] << 8 | l[3])  # (one byte too early, M119: kept, the items' numbers depend on it; enter is right)

    def succ(self, k):
        """The lines that can follow line k (field_script.cpp)."""
        n, l = self.lines[k]
        to = {"EXIT": lambda: [], "GOTO": lambda: [s16(l, 1)], "GOTO_RANDOM": lambda: [s16(l, 2 * i + 2) for i in range(l[1])],
              "YES_NO": lambda: [k + 1, s16(l, 4)], "DIVERGE": lambda: [s16(l, 5 + 4 * i) for i in range(l[2])] + [k + 1],
              "IF": lambda: [k + 1, s16(l, 0x18)]}.get(n, lambda: [k + 1])()
        return [x for x in to if 0 <= x < len(self.lines)]

    def path(self, starts, goal, r=None):
        """A shortest way from one of the lines to `goal` (r: with random lengths) -> [line, ...] or None."""
        cost = {x: 0 for x in starts if 0 <= x < len(self.lines)}
        prev, heap = {}, [(0, x) for x in cost]
        while heap:
            d, k = heapq.heappop(heap)
            if k == goal:
                out = [k]
                while out[-1] in prev:
                    out.append(prev[out[-1]])
                return out[::-1]
            if d > cost[k]:
                continue
            for j in self.succ(k):
                nd = d + (1 if r is None else r.choice((1, 1, 2, 8)))
                if j not in cost or nd < cost[j]:
                    cost[j], prev[j] = nd, k
                    heapq.heappush(heap, (nd, j))
        return None


def load_events(ffd, out):
    path = out + "/events.txt"
    if not os.path.exists(path):
        env = dict(os.environ, SDL_VIDEODRIVER="offscreen", ASAN_OPTIONS=NO_LEAKS)
        childproc.run([ffd, "--dump-events", path], cwd=ROOT, env=env, check=True, stdout=subprocess.DEVNULL)
    evs = []
    for l in open(path, encoding="utf-8", errors="replace"):
        m = re.match(r"event (\d+) (\d+) (\d+) at \((-?\d+),(-?\d+)\) \S+ boot (\S+) type \S+ layer (\d+)", l)
        if m:
            evs.append(Event(*map(int, m.groups()[:5]), m.group(6), int(m.group(7))))
            continue
        m = re.match(r"\s+\d+ (\S+?):((?: [0-9a-f]{2})*)\s*$", l)
        if m and evs:
            evs[-1].lines.append((m.group(1), [0] + [int(x, 16) for x in m.group(2).split()]))
    for e in evs:
        e.scan()
        for k, (name, l) in enumerate(e.lines):
            if name == "CALL" and len(l) > 6 and not l[2] & 1:
                e.enter.append((k, s16(l, 3), 0 if l[2] & 2 else s16(l, 5)))
    return evs


class State:
    """The state an item starts with, so that the IFs along a path go the path's way. An atom is a word an IF reads that the plan can
    set: a flag, a variable, a party place, the number of members, the gil, an item's count, the battle's result, where the player stands."""

    def __init__(self):
        self.v, self.done, self.open, self.player = {}, [], 0, False

    def side(self, l, k, bit, ev=None):
        """-> ("const", value), (atom...) or None (nothing the plan can set). ev(id) -> the event, on this map."""
        kind, a, b, c = l[k], s16(l, k + 1), s16(l, k + 3), s32(l, k + 5)
        m = l[1] >> bit & 7
        if m & 4 and kind in (9, 10):
            return "var", 2, c
        a, b, c = (self.get(("var", 2, x)) if m >> i & 1 else x for i, x in enumerate((a, b, c)))
        if kind in (9, 10):
            return "const", c
        if kind == 2:
            return "const", int(c != 0)
        if kind == 16:
            return "const", b | a << 20 | c << 8
        if kind == 1 and 0 <= b <= 5:
            return "flag", b, c
        if kind == 3 and 0 <= b <= 4:
            return "var", b, c
        if kind == 5 and b == 1 and 0 <= c <= 4:
            return "at", c
        if kind == 5 and b == 2 and 0 <= c <= 6:
            return "party", 0 if c == 5 else c
        if kind == 5 and b == 3:
            return ("gil",)
        if kind in (4, 5, 6, 7) and b == 0 and c == 0:
            return "const", a  # (the member / event / item itself)
        if kind == 7 and b == 3 and 0 < a < 0x280:
            return "item", a
        if kind == 8 and b == 3:
            return ("result",)
        if self.player and a == 125 and kind == 6 and b == 1 and 0 <= c <= 4:
            return "at", c
        e = ev(a) if ev and kind == 6 and b == 1 and 0 <= c <= 20 else None
        if e:  # (where the event stands at the map's start: GetReferenceEvent @ 0x3ce7dc)
            near = ((-1, 0), (0, -1), (1, 0), (0, 1), (0, -1), (0, 1), (-1, 0), (1, 0))
            if c == 4:
                return None
            if c in (1, 2, 3):
                return "const", (e.x, e.y, e.layer)[c - 1]
            dx, dy = (0, 0) if c == 0 else near[c - 5] if c < 13 else near[4 + (c - 13) % 4]
            return "const", e.x + dx if 13 <= c <= 16 else e.y + dy if c >= 17 else e.x + dx | e.layer << 20 | (e.y + dy) << 8
        return None

    def get(self, x):
        if x[0] == "const":
            return x[1]
        if x == ("party", 6):
            return sum(self.get(("party", i)) >= 0 for i in range(5))
        if x == ("at", 0):
            return self.get(("at", 1)) | self.get(("at", 2)) << 8 | self.get(("at", 3)) << 20
        start = -1 if x[0] == "party" and x[1] else 1 if x[0] == "result" else 0  # (Nacht alone; a battle won)
        return self.v.get(x, start)

    OPS = {0: lambda a, b: a == b, 1: lambda a, b: a != b, 8: lambda a, b: a != b, 2: lambda a, b: a > b, 3: lambda a, b: a < b,
           4: lambda a, b: a >= b, 5: lambda a, b: a <= b, 6: lambda a, b: a & b != 0, 7: lambda a, b: a | b != 0}

    def ask(self, l, want, ev=None):
        a, b, op = self.side(l, 3, 0, ev), self.side(l, 0xD, 3, ev), s16(l, 0x16)
        if a is None or b is None or op not in self.OPS or l[1] & 0x40:
            self.open += 1
            return
        ok = lambda c: self.OPS[c[1]](self.get(c[0]), self.get(c[2])) == c[3]
        me = (a, op, b, want)
        if not ok(me):
            for x, y in ((a, b), (b, a)):
                if x[0] == "const":
                    continue
                before = dict(self.v)
                t = self.get(y)
                for n in (t, t + 1, t - 1, 0, 1, -1, 2):
                    self.v = dict(before)
                    if x[0] == "flag" and n not in (0, 1) or x[0] in ("item", "gil") and n < 0 or x[0] == "at" and n < 0:
                        continue
                    if x == ("party", 6):
                        if not 1 <= n <= 5:
                            continue
                        have = [self.get(("party", i)) for i in range(5)]
                        more = iter(m for m in range(20) if m not in have)
                        for i in range(5):
                            self.v[("party", i)] = -1 if i >= n else have[i] if have[i] >= 0 else next(more)
                    elif x == ("at", 0):
                        self.v.update({("at", 1): n & 0xff, ("at", 2): n >> 8 & 0xff, ("at", 3): n >> 20 & 0xff})
                    else:
                        self.v[x] = n
                    if ok(me) and all(map(ok, self.done)):
                        break
                else:
                    self.v = before
                    continue
                break
            else:
                self.open += 1  # (a word the script itself writes on the way, or a path nothing can take)
                return
        self.done.append(me)


class Sweep:
    def __init__(self, a):
        self.a = a
        os.makedirs(a.out, exist_ok=True)
        if a.mode != "unrun" and os.path.dirname(a.ffd) != a.out:  # (a build during the sweep changes nothing)
            a.ffd = shutil.copy(a.ffd, a.out + "/ffd")
        self.evs = load_events(a.ffd, a.out)
        self.by = {(e.c, e.m, e.e): e for e in self.evs}
        self.maps = collections.defaultdict(list)
        self.called = collections.defaultdict(list)
        for e in self.evs:
            if e.m != COMMON and e.m not in self.maps[e.c]:
                self.maps[e.c].append(e.m)

    def closure(self, e):
        """The event and the events it calls (its map's, or the scenario's common ones)."""
        seen, todo = {(e.c, e.m, e.e): e}, [e]
        while todo:
            x = todo.pop()
            for i in x.calls:
                for k in ((e.c, e.m, i), (e.c, COMMON, i)):
                    if k in self.by and k not in seen:
                        seen[k] = self.by[k]
                        todo.append(self.by[k])
        return list(seen.values())

    def item(self, e, n):
        """Item n of an event: 0 the empty state, others a random one; 1000 as 0, but as long as it takes (the ending);
        2000 + n as n, but short (scenario 14's maps play the epilogue on, every one of them)."""
        if n >= 200000:
            return self.directed(e, (n - 200000) // 10, n % 10, True)
        if n >= 100000:
            return self.directed(e, (n - 100000) // 10, n % 10)
        if n >= 3000:  # as n - 3000, with a party of eight, all hurt
            it = self.item(e, n - 3000)
            return it[:1] + ["party 0 1 2 3 5 4 6 7"] + ["hp %d 5" % m for m in range(8)] + it[1:]
        if n >= 2000:
            return [x.replace("run 6000", "run 400").replace("run 1500", "run 200") for x in self.item(e, n - 2000)]
        if n == 1000:
            return [x.replace("run 6000", "run 400000") for x in self.item(e, 0)] + ["walk 400"]
        r = random.Random("%d:%d:%d:%d" % (e.c, e.m, e.e, n))
        cl = self.closure(e)
        out = ["zero"]
        late = []
        m = e.m if e.m != COMMON else self.maps[e.c][(n + 1) % len(self.maps[e.c])]  # (map 0 is the long opening)
        if n:
            size = r.choice((1, 1, 2, 3, 5))
            party = r.sample(range(0, 20), size) if r.random() < 0.4 else [0]
            out.append("party " + " ".join(map(str, (party + [-1] * 5)[:5])))
            q = r.choice((0.2, 0.5, 0.5, 0.8))
            for t, i in sorted({x for c in cl for x in c.flags}):
                (late if t == 2 else out).append("flag %d %d %d" % (t, i, r.random() < q))
            vs = collections.defaultdict(set)
            for c in cl:
                for k, v in c.vars.items():
                    vs[k] |= v
            for (t, i), v in sorted(vs.items()):
                (late if t == 3 else out).append("var %d %d %d" % (t, i, r.choice(sorted(v | {0, 1}))))
            if r.random() < 0.4:
                out.append("gil %d" % r.choice((50, 5000, 900000)))
            for i in sorted({x for c in cl for x in c.items}):
                if 0 < i < 0x280 and r.random() < 0.5:
                    out.append("add %d 1" % i)
            r5 = random.Random("%d:%d:%d:%d:5" % (e.c, e.m, e.e, n))  # (its own stream: the items before it stay what they were)
            out += ["flag 5 %d %d" % (i, r5.random() < 0.5) for i in sorted({x for c in cl for x in c.sysflags}) if 0 <= i < 32]
        out.append("result %d" % (0 if n == 0 else r.choice((0, 0, 0x400, 0x200))))
        at = (-1, 0, 0, 0) if n % 2 == 0 else (0, max(e.x, 0), max(e.y, 0), r.randrange(4))
        if e.m == COMMON:
            at = (-1, 0, 0, 0)
        out.append("map %d %d %d %d %d %d %d" % (e.c, m, *at, r.randrange(1, 1 << 30)))
        out += late
        if n % 3 == 0:
            out.append("run 1500")
        out.append("start %d" % e.e)
        out.append("run 6000")
        if n % 4 == 1:
            out.append("walk 60")
        return out

    def callers(self, e):
        """The events that call this one: [(event, line, the first line run)]."""
        if not self.called:
            for x in self.evs:
                for k, i, at in x.enter:
                    t = self.by.get((x.c, x.m, i)) or self.by.get((x.c, COMMON, i))
                    if t:
                        self.called[(t.c, t.m, t.e)].append((x, k, at))
        return self.called.get((e.c, e.m, e.e), [])

    def directed(self, e, line, v, more=False):
        """Item 100000 + 10 * line + v (Milestone 119): the state the IFs on a path to this line ask for; the path is another one for each
        v, from v = 5 on through an event that calls this one (also where only a call's own first line leads there)."""
        # more (200000 + ...): the words the map's own auto events ask for set at random first (one of them may leave the map at once), the
        # player's own place (event 125) too, and time for a parallel event to go on.
        r = random.Random("%d:%d:%d:%d:%d" % (e.c, e.m, e.e, line, v))
        st, root, way = State(), e, None
        st.player = more
        if v < 5:
            way = e.path([0], line, r if v else None)
        ways = [(e, way)] if way else []
        if not way:
            calls = self.callers(e)
            good = {at for at in {c[2] for c in calls} if e.path([at], line)}  # (the first lines that lead there)
            calls = [c for c in calls if c[2] in good]
            r.shuffle(calls)
            for x, k, at in calls[:200]:
                up = x.path([0], k, r)
                if up:
                    ways, root = [(x, up), (e, e.path([at], line, r))], x
                    break
        for x, w in ways:
            for a, b in zip(w, w[1:]):
                if x.lines[a][0] == "IF" and s16(x.lines[a][1], 0x18) != a + 1:
                    st.ask(x.lines[a][1], b == a + 1, lambda i: self.by.get((root.c, root.m, i)))
        out, late = ["zero"], []
        if more:
            for x in (x for x in self.evs if x.c == e.c and x.m == root.m and x.boot in ("auto", "parallel", "range_in_always") and x is not root):
                for t, i in sorted(x.flags):
                    st.v.setdefault(("flag", t, i), int(r.random() < 0.5))
                for (t, i), vals in sorted(x.vars.items()):
                    st.v.setdefault(("var", t, i), r.choice(sorted(vals | {0, 1})))
        out.append("party " + " ".join(str(st.get(("party", i))) for i in range(5)))
        res = 0
        for k, x in sorted(st.v.items()):
            if k[0] == "flag":
                (late if k[1] == 2 else out).append("flag %d %d %d" % (k[1], k[2], x))
            elif k[0] == "var":
                (late if k[1] in (2, 3) else out).append("var %d %d %d" % (k[1], k[2], x))
            elif k[0] == "gil" and x > 0:
                out.append("gil %d" % x)
            elif k[0] == "item" and x > 0:
                out.append("add %d %d" % (k[1], x))
            elif k[0] == "result":
                res = {0: 0x200, 1: 0, 2: 0x400}.get(x, 0)  # (GetReferenceBattle @ 0x3ceec4)
        out.append("result %d" % res)
        pos = {k[1]: x for k, x in st.v.items() if k[0] == "at"}
        at = (pos.get(3, 0), pos.get(1, max(root.x, 0)), pos.get(2, max(root.y, 0)), pos.get(4, 0)) if pos or v % 2 else (-1, 0, 0, 0)
        m = root.m if root.m != COMMON else self.maps[e.c][(v + 1) % len(self.maps[e.c])]
        out.append("map %d %d %d %d %d %d %d" % (e.c, m, *at, r.randrange(1, 1 << 30)))
        again = [x for x in out if x[:4] in ("flag", "var ")] if v % 2 else []  # (the map's own events may have written them)
        if more and e.boot == "parallel":  # (the player moves about meanwhile: "run" ends when no other event holds them)
            return out + again + late + ["start %d" % root.e, "walk 500"]
        return out + again + late + ["start %d" % root.e, "run 6000"]

    def play(self, name, items, trace):
        """Runs items ([(event, n)]) in as many port processes as it takes -> [(item, ticks, how, lines)], the traces."""
        res, traces, part = [], [], 0
        rest = list(items)
        while rest:
            base = "%s/%s.%d" % (self.a.out, name, part)
            part += 1
            with open(base + ".plan", "w") as f:
                for k, (e, n) in enumerate(rest):
                    f.write("\n".join(["item %d" % k] + self.item(e, n)) + "\n")
            shutil.rmtree(base + ".save", ignore_errors=True)
            os.makedirs(base + ".save")
            env = dict(os.environ, SDL_VIDEODRIVER="offscreen", ASAN_OPTIONS=NO_LEAKS, FFD_EVT_SWEEP=base + ".plan", FFD_EVT_COVER=base + ".cov",
                       FFD_SAVE_DIR=base + ".save", FFD_DEFAULT_SETTINGS="1", FFD_ORIGINAL="1", FFD_STUCK_TICKS="100000", LP_NUM_THREADS="0")
            # (no drawing threads: Mesa's software renderer signals a fence the main thread has freed already, a rare crash, M119)
            env.pop("FFD_FIELD_TRACE", None)
            if trace:
                env["FFD_FIELD_TRACE"] = base + ".ft"
            first = rest[0][0]
            with open(base + ".log", "w") as log:
                try:
                    rc = childproc.run([self.a.ffd, "--scene", "field", "--mute", "--chapter", str(first.c), "--map",
                                         str(self.maps[first.c][0]), "--auto-quit", "1000000000"] + getattr(self.a, "ffd_args", []), cwd=ROOT, env=env,
                                        stdout=log, stderr=subprocess.STDOUT, timeout=self.a.port_timeout).returncode
                except subprocess.TimeoutExpired:
                    rc = "timeout"
            done, lines = 0, []
            for l in open(base + ".cov"):
                w = l.split()
                if w[0] == "c":
                    lines.append(tuple(map(int, w[1:])))
                else:
                    res.append((rest[int(w[1])], int(w[2]), " ".join(w[3:]), lines))
                    lines, done = [], int(w[1]) + 1
            text = open(base + ".log", errors="replace").read()
            gone = re.findall(r"field: load failed: map (-?\d+) ", text)
            if gone and res and res[-1][2] == "load failed":  # (Milestone 119: the cause; a map the scenario does not ship is the script's own)
                it, t, how, ls = res[-1]
                shipped = int(gone[-1]) in self.maps[it[0].c]
                res[-1] = (it, t, "load failed: map %s%s" % (gone[-1], "" if shipped else " is not in scenario %d" % it[0].c), ls)
            for m in re.finditer(r"(?:ERROR: \w+Sanitizer|runtime error:|unhandled |field: STUCK)[^\n]*", text):
                at = re.findall(r"event sweep: item (\d+)", text[:m.start()])
                res.append((rest[int(at[-1]) if at else 0], 0, "LOG " + m.group(0)[:160], []))
            if rc != 0:
                res.append((rest[min(done, len(rest) - 1)], 0, "EXIT %s" % rc, []))
                done += 1
            if rc != 0:  # (a crash's own words are kept)
                shutil.copy(base + ".log", "%s/exit_%s.log" % (self.a.out, os.path.basename(base)))
                shutil.copy(base + ".plan", "%s/exit_%s.plan" % (self.a.out, os.path.basename(base)))
            if trace:
                traces.append((base, list(rest[:done])))
            else:
                for x in (".plan", ".cov", ".log"):
                    os.remove(base + x)
            shutil.rmtree(base + ".save", ignore_errors=True)
            rest = rest[max(done, 1):]
        return res, traces

    def compare(self, base, items):
        with open(base + ".emu", "w") as log:
            env = dict(os.environ, PYTHONPATH=ROOT + "/build/pylib:" + ROOT + "/tools/parity")
            env.pop("LD_PRELOAD", None)
            if os.path.exists(base + ".items"):
                os.remove(base + ".items")
            try:
                childproc.run([sys.executable, ROOT + "/tools/parity/emu_fieldtick.py", SO, OBB, base + ".ft", "--items",
                                base + ".items"], cwd=ROOT, env=env, stdout=log, stderr=subprocess.STDOUT, timeout=self.a.timeout)
            except subprocess.TimeoutExpired:
                pass
        out = []
        got = {}
        if os.path.exists(base + ".items"):
            for l in open(base + ".items"):
                w = l.rstrip("\n").split(" ", 4)
                got[int(w[0])] = (int(w[1]), int(w[2]), w[3], w[4] if len(w) > 4 else "")
        for k, it in enumerate(items):
            out.append((it, *got.get(k, (0, 1, "none", "no answer of the original (%s.emu)" % base))))
        return out


def odd_end(how):
    """An item's end that needs an explanation."""
    return how not in ("ok", "left the field", "endless loop") and not how.startswith("stuck") and " is not in scenario " not in how


def key(it):
    return "%d:%d:%d:%d" % (it[0].c, it[0].m, it[0].e, it[1])


def chunks(v, n):
    return [v[i:i + n] for i in range(0, len(v), n)]


def reach(s, follow):
    """{(scenario, map, event): the lines some path reaches}: from every event's line 0 and from the first line of every call that is
    itself reached. follow(event, line, next line) -> False: this step does not count."""
    got = collections.defaultdict(set)
    todo = [(e, 0) for e in s.evs if e.lines]
    s.callers(s.evs[0])
    into = collections.defaultdict(list)  # the calls of a line
    for k, v in s.called.items():
        for x, at_line, at in v:
            into[(x.c, x.m, x.e, at_line)].append((s.by[k], at))
    for e, k in todo:
        got[(e.c, e.m, e.e)].add(k)
    while todo:
        e, k = todo.pop()
        nxt = [(e, j) for j in e.succ(k) if follow(e, k, j)]
        for x, j in nxt + [(x, at) for x, at in into.get((e.c, e.m, e.e, k), ()) if at < len(x.lines)]:
            if j not in got[(x.c, x.m, x.e)]:
                got[(x.c, x.m, x.e)].add(j)
                todo.append((x, j))
    return got


def edge(s, e, seen):
    """The lines not run that follow a line that ran (or begin the event)."""
    if not e.lines:
        return []
    ran = {k for k in range(len(e.lines)) if (e.c, e.m, e.e, k) in seen}
    first = {0} | {at for _, _, at in s.callers(e) if at < len(e.lines)}
    return sorted((first | {j for k in ran for j in e.succ(k)}) - ran)


KINDS = {3: "variable", 4: "member", 5: "party", 6: "event", 7: "item", 8: "battle", 11: "system", 14: "map cell", 15: "dice", 17: "map", 18: "encounter"}
WORDS = {(5, 1, 0): "the player's cell", (5, 1, 1): "the player's x", (5, 1, 2): "the player's y", (5, 1, 3): "the player's layer", (5, 1, 4): "the player's direction",
         (5, 2, 5): "the member in control", (5, 2, 6): "the number of members", (6, 0, 4): "event %d's state", (8, 3, 0): "the battle's result"}


def words(l, k, bit):
    """One side of an IF."""
    kind, a, b, c = l[k], s16(l, k + 1), s16(l, k + 3), s32(l, k + 5)
    m = l[1] >> bit & 7
    if m & 4:
        c = "[2:%d]" % c
    if kind in (2, 9, 10):
        return str(c)
    if kind == 1:
        return "flag %d:%s" % (b, c)
    if kind == 3:
        return "variable %d:%s" % (b, c)
    if (kind, b, c) in WORDS:
        w = WORDS[(kind, b, c)]
        return w % a if "%" in w else w
    if kind == 5 and b in (2, 3, 5, 6):
        return {2: "party place %s", 3: "the gil%.0s", 5: "job %s learnt", 6: "spell %s learnt"}[b] % c
    if kind == 7:
        return "item %d's %s" % (a, "count" if b == 3 else "word %d" % b) if b else "item %d" % a
    if kind in (4, 6) and b == 0 and c == 0:
        return "%s %d" % (KINDS[kind], a)
    if kind == 6 and b == 1:
        return "event %d's place (%s)" % (a, c)
    if kind == 15:
        return "a dice roll %d..%s" % (b, c)
    return "%s %d.%d.%s" % (KINDS.get(kind, "kind %d" % kind), a, b, c)


def language(l):
    """The way an IF on the language (variable 5:4; the tests run in English, 1) always goes, or None."""
    for i, j, b in ((3, 0xD, 0), (0xD, 3, 3)):
        if l[i] == 3 and s16(l, i + 3) == 5 and s32(l, i + 5) == 4 and l[j] in (9, 10) and not l[1]:
            v = (1, s32(l, j + 5))
            f = State.OPS.get(s16(l, 0x16))
            return None if f is None else f(*(v if i == 3 else v[::-1]))
    return None


def unrun(s, a):
    """(CLAUDE.md (24), Milestone 119) The script lines seen.txt does not have, by the reason: <out>/unrun.txt and a table."""
    seen = set()
    for x in [a.out + "/seen.txt"] + a.seen:
        seen |= {tuple(map(int, l.split())) for l in open(x)}
    table = collections.defaultdict(collections.Counter)
    places = []
    sign = ("==", "!=", ">", "<", ">=", "<=", "has a bit of", "or", "!=")

    def follow(cut):
        def step(e, k, j):
            name, l = e.lines[k]
            if cut > 0 and name == "IF" and s16(l, 0x18) != k + 1:
                lang = language(l)
                if lang is not None and (j == k + 1) != lang:
                    return False
            return not (cut > 1 and name == "CALL" and (e.c, e.m, e.e, k) in seen and (e.c, e.m, e.e, j) not in seen)
        return step
    worlds = [reach(s, follow(i)) for i in range(3)]
    for e in s.evs:
        n = len(e.lines)
        t = table[e.c]
        t["lines"] += n
        ran = {k for k in range(n) if (e.c, e.m, e.e, k) in seen}
        t["run"] += len(ran)
        if len(ran) == n:
            continue

        r0, r1, r2 = (w[(e.c, e.m, e.e)] | ran for w in worlds)
        left = []
        for k in range(n):
            if k in ran:
                continue
            why = "no path" if k not in r0 else "other language" if k not in r1 else "after a call that leaves" if k not in r2 else "state not found"
            t[why] += 1
            if why == "state not found":
                left.append(k)
        if not left:
            continue
        need = []
        for k in left:
            if not ran:
                need = ["the event never starts (%s)" % e.boot]
                break
            for j in sorted(ran):
                if k in e.succ(j):
                    name, l = e.lines[j]
                    if name == "IF":
                        x = "%s %s %s" % (words(l, 3, 0), sign[s16(l, 0x16)] if s16(l, 0x16) < 9 else "?", words(l, 0xD, 3))
                        x = x if k == j + 1 else "not (%s)" % x
                    else:
                        x = {"DIVERGE": "another answer", "YES_NO": "another answer", "GOTO_RANDOM": "another dice roll"}.get(name, "the event ends in line %d (%s)" % (j, name))
                    if x not in need:
                        need.append(x)
        places.append((e.c, e.m, e.e, left, need or ["only a start at another line"]))
    cols = ("lines", "run", "no path", "other language", "after a call that leaves", "state not found")
    print("scenario | " + " | ".join(cols))
    tot = collections.Counter()
    for c in sorted(table):
        tot.update(table[c])
        print("%d | %s" % (c, " | ".join(str(table[c][x]) for x in cols)))
    print("all | " + " | ".join(str(tot[x]) for x in cols))
    with open(a.out + "/unrun.txt", "w") as f:
        for c, m, e, left, need in places:
            runs = []
            for k in left:
                if runs and runs[-1][1] == k - 1:
                    runs[-1][1] = k
                else:
                    runs.append([k, k])
            f.write("%d:%s:%d lines %s: %s\n" % (c, "common" if m == COMMON else m, e, ",".join(str(x) if x == y else "%d-%d" % (x, y) for x, y in runs),
                                               "; ".join(need[:6]) + ("; ... (%d more)" % (len(need) - 6) if len(need) > 6 else "")))
    print("%d events with a line whose state was not found: %s/unrun.txt" % (len(places), a.out))


def find(s, a):
    total = {(e.c, e.m, e.e, k) for e in s.evs for k in range(len(e.lines))}
    evs = [e for e in s.evs if e.lines and s.maps[e.c] and (a.scenario < 0 or e.c == a.scenario)][::a.every]
    seen, keep, odd = set(), [], []
    ticks = 0
    rounds = list(range(a.rounds + 1 + a.directed + a.more))
    if a.resume:  # (only the rounds of the last kind, from what an earlier find left)
        seen = {tuple(map(int, l.split())) for l in open(a.out + "/seen.txt")}
        for l in open(a.out + "/items.txt"):
            k, t, how = l.rstrip("\n").split(" ", 2)
            c, m, e, n = map(int, k.split(":"))
            keep.append(((s.by[c, m, e], n), int(t), how))
        rounds = rounds[a.rounds + 1 + a.directed:]
    for rnd in rounds:
        if rnd == 0:
            todo = [(e, 0) for e in evs]
        elif rnd > a.rounds + a.directed:
            v = 3 * ((rnd - a.rounds - a.directed - 1) % 3)
            todo = [(e, 200000 + 10 * k + w) for e in evs for k in edge(s, e, seen) for w in range(v, v + 3)]
        elif rnd > a.rounds:  # (Milestone 119) the first lines not run yet, by the state their path asks for
            d = rnd - a.rounds - 1
            todo = [(e, 100000 + 10 * k + v) for e in evs for k in edge(s, e, seen) for v in ((0, 1), (2, 3, 4), (5, 6), (7, 8, 9))[d % 4]]
        else:
            want = [e for e in evs if any((x.c, x.m, x.e, k) not in seen for x in s.closure(e) if x.m == e.m
                                        for k in range(len(x.lines)))]
            todo = [(e, 4 * (rnd - 1) + k) for e in want for k in range(1, 5)]
        if not todo:
            break
        with concurrent.futures.ThreadPoolExecutor(a.jobs) as ex:
            for res, _ in ex.map(lambda p: s.play("find%d_%d" % (rnd, p[0]), p[1], False), enumerate(chunks(todo, 60))):
                for it, t, how, lines in res:
                    ticks += t
                    if odd_end(how):
                        odd.append((key(it), how))
                    new = [x for x in lines if x not in seen]
                    seen.update(new)
                    if rnd == 0 or new:
                        keep.append((it, t, how))
        print("round %d: %d items, lines %d of %d (%.1f%%), kept %d, ticks %d, odd %d" % (
            rnd, len(todo), len(seen & total), len(total), 100.0 * len(seen & total) / len(total), len(keep), ticks, len(odd)), flush=True)
    uniq = {}
    for it, t, how in keep:
        uniq.setdefault(key(it), (it, t, how))
    with open(a.out + "/items.txt", "w") as f:
        for k, (it, t, how) in uniq.items():
            f.write("%s %d %s\n" % (k, t, how))
    with open(a.out + "/seen.txt", "w") as f:
        f.writelines("%d %d %d %d\n" % x for x in sorted(seen))
    with open(a.out + "/odd.txt", "w") as f:
        f.writelines("%s %s\n" % x for x in odd)


def trace(s, a, items, keep=False):
    """items: [(event, n)] -> the number of items with a difference."""
    parts = chunks(items, a.chunk)

    def one(p):
        res, traces = s.play("t%d" % p[0], p[1], True)
        out = []
        for base, its in traces:
            out += s.compare(base, its)
            if not keep:
                for x in (".ft", ".plan", ".cov", ".items", ".log") + (() if any(o[2] for o in out) else (".emu",)):
                    if os.path.exists(base + x):
                        os.remove(base + x)
        return out, [(it, how) for it, _, how, _ in res if odd_end(how)]
    n = ticks = diffs = 0
    with open(a.out + "/report.txt", "w") as f, concurrent.futures.ThreadPoolExecutor(a.jobs) as ex:
        for done in concurrent.futures.as_completed([ex.submit(one, p) for p in enumerate(parts)]):
            out, odd = done.result()
            for it, t, b, left, said in out:
                n += 1
                ticks += t
                diffs += b > 0
                f.write("%s %d %d %s %s\n" % (key(it), t, b, left, said))
            for it, how in odd:
                diffs += 1
                f.write("%s 0 1 port %s\n" % (key(it), how))
            f.flush()
    print("event_sweep: %d items, %d ticks, %d items with a difference" % (n, ticks, diffs))
    return diffs


def scenario(s, a):
    """scenario_replays.txt: each scenario's opening, key event, boss (fought), save; then the title's Load Game."""
    def port(args, env, log, limit=900):
        e = dict(os.environ, SDL_VIDEODRIVER="offscreen", ASAN_OPTIONS=NO_LEAKS, FFD_DEFAULT_SETTINGS="1", FFD_ORIGINAL="1", FFD_STUCK_TICKS="100000", **env)
        with open(log, "w") as f:
            try:
                return childproc.run([a.ffd, "--mute", "--no-encounters"] + args, cwd=ROOT, env=e, stdout=f, stderr=subprocess.STDOUT,
                                      timeout=limit).returncode
            except subprocess.TimeoutExpired:
                return "timeout"

    def emu(tool, trace, log):
        env = dict(os.environ, PYTHONPATH=ROOT + "/build/pylib:" + ROOT + "/tools/parity")
        env.pop("LD_PRELOAD", None)
        with open(log, "w") as f:
            rc = childproc.run([sys.executable, ROOT + "/tools/parity/" + tool, SO, OBB, trace], cwd=ROOT, env=env, stdout=f,
                                stderr=subprocess.STDOUT).returncode
        return rc, open(log).read().strip().split("\n")[-1]

    def one(row):
        c, start, key_, boss, save = row
        b = "%s/scenario%s" % (a.out, c)
        shutil.rmtree(b + ".save", ignore_errors=True)
        os.makedirs(b + ".save")
        party = (0, 1, 2, 3)  # (Nacht, 4, flees)
        plan = ["item 0", "zero", "result 0", "map %s %s -1 0 0 0 7" % (c, start), "run 2500"]
        m, e = key_.split(":")
        plan += ["item 1", "map %s %s -1 0 0 0 8" % (c, m), "run 1500", "start " + e, "run 6000"]
        if boss != "-":
            m, e = boss.split(":")
            plan += ["item 2", "zero", "party %d %d %d %d -1" % party]
            plan += [x % k for k in party for x in ("equip %d 47 232 250 311 365", "level %d 99")]
            plan += ["fight 1 3000", "map %s %s -1 0 0 0 9" % (c, m), "run 1500", "start " + e, "run 6000", "fight 0"]
        plan += ["item 3", "map %s %s -1 0 0 0 10" % (c, save), "run 2500", "walk 60", "save 0"]
        open(b + ".plan", "w").write("\n".join(plan) + "\n")
        bad = []
        rc = port(["--scene", "field", "--chapter", c, "--map", start, "--auto-quit", "1000000000"],
                  {"FFD_EVT_SWEEP": b + ".plan", "FFD_EVT_COVER": b + ".cov", "FFD_FIELD_TRACE": b + ".ft", "FFD_BTL_TRACE": b + ".btl",
                   "FFD_SAVE_DIR": b + ".save"}, b + ".log")
        text = open(b + ".log", errors="replace").read()
        saved = re.findall(r"^field: save map (\d+ \(\d+,\d+\))", text, re.M)
        if rc != 0 or not re.search(r"event sweep: (ok|stuck .*) at item 3", text) or not saved:
            bad.append("the run ended: %s, %s" % (rc, (re.findall(r"event sweep: (?!item).*", text) or ["?"])[-1]))
        # (escaped: the boss's own script ends it; scenario 15's lose-and-go-on bosses have 120,000 HP and win)
        if boss != "-" and not re.search(r"battle: end \((victory|escaped)\)|losing goes on.*\n(.*\n)*battle: end \(defeat\)", text):
            bad.append("the boss is not beaten")
        open(b + ".keys", "w").write("".join(x + "\n" for x in (
            "340 press start", *(["400 press down"] if "field: suspend save" in text else []), "420 press confirm", "470 press confirm", "510 press confirm", "540 press confirm",
            "660 press right 60", "800 press down 60", "1000 quit")))
        rc = port(["--replay", b + ".keys"], {"FFD_FIELD_TRACE": b + "l.ft", "FFD_SAVE_DIR": b + ".save"}, b + "l.log")
        load = open(b + "l.log", errors="replace").read()
        if rc != 0 or not saved or "field: loaded save: map %s" % saved[-1] not in load:
            bad.append("the save does not load (%s)" % rc)
        for x in (text, load):
            bad += re.findall(r"(?:ERROR: \w+Sanitizer|runtime error:|unhandled |field: STUCK)[^\n]*", x)[:2]
        said = []
        runs = [("emu_fieldtick.py", b + ".ft"), ("emu_fieldtick.py", b + "l.ft")] + ([("emu_ticks.py", b + ".btl")] if boss != "-" else [])
        for tool, tr in runs:
            rc, last = emu(tool, tr, tr + ".emu")
            said.append(last)
            if rc != 0:
                bad.append("%s: %s" % (os.path.basename(tr), last))
        return c, bad, said

    rows = [l.split() for l in open(ROOT + "/tools/parity/scenario_replays.txt") if l.strip() and not l.startswith("#")]
    rows = [r for r in rows if a.scenario < 0 or int(r[0]) == a.scenario]
    fails = 0
    with concurrent.futures.ThreadPoolExecutor(a.jobs) as ex:
        for c, bad, said in ex.map(one, rows):
            fails += bool(bad)
            print("scenario %s: %s" % (c, "ok" if not bad else "FAIL " + "; ".join(bad)[:600]))
            for x in said:
                print("    " + x)
    print("scenario replays: %d of %d equal to the original" % (len(rows) - fails, len(rows)))
    return 1 if fails else 0


def finale(a):
    """finale.plan: the last three battles, the party changes between them, the ending, the staff roll, the title, as one run."""
    b = a.out + "/finale"
    tools = dict(os.environ, PYTHONPATH=ROOT + "/build/pylib:" + ROOT + "/tools/parity")
    tools.pop("LD_PRELOAD", None)
    plan = open(ROOT + "/tools/parity/finale.plan").read()
    runs = {"": plan}
    # The defeat: a weak party walks into the last battle by the same event.
    runs["_defeat"] = "item 0\nzero\nparty 0 1 -1 -1 -1\nresult 0\nfight 1\nmap 12 1699 -1 0 0 0 78\nrun 300\nstart 21\nrun 400000\n"
    logs = {}
    for k, text in runs.items():
        shutil.rmtree(b + k + ".save", ignore_errors=True)
        os.makedirs(b + k + ".save")
        with open(b + k + ".plan", "w") as f:
            f.writelines(l + "\n" for l in text.split("\n") if l and not l.startswith("#"))
        for i in range(3):
            if os.path.exists(b + k + "%d.btl" % i):
                os.remove(b + k + "%d.btl" % i)
        env = dict(os.environ, SDL_VIDEODRIVER="offscreen", ASAN_OPTIONS=NO_LEAKS, FFD_DEFAULT_SETTINGS="1", FFD_ORIGINAL="1", FFD_STUCK_TICKS="100000", FFD_EVT_SWEEP=b + k + ".plan",
                   FFD_EVT_COVER=b + k + ".cov", FFD_FIELD_TRACE=b + k + ".ft", FFD_BTL_TRACE=b + k + "@.btl", FFD_SAVE_DIR=b + k + ".save")
        if a.shots and not k:
            os.makedirs(a.out + "/shots", exist_ok=True)
            env["FFD_EVT_SHOTS"] = a.out + "/shots:%d" % a.shots
        with open(b + k + ".log", "w") as f:
            rc = childproc.run([a.ffd, "--scene", "field", "--mute", "--chapter", "12", "--map", "0", "--no-encounters", "--auto-quit", "1000000000"],
                                cwd=ROOT, env=env, stdout=f, stderr=subprocess.STDOUT, timeout=3600).returncode
        logs[k] = open(b + k + ".log", errors="replace").read()
        if rc != 0:
            logs[k] += "\nEXIT %s" % rc
    bad = []
    at = 0
    for want in ("battle: formation 11 ", "battle: end (escaped)", "event: PARTY_INFO_SWAP party 2 bag 0", "battle: formation 12 ", "battle: Jinnai joins",
                 "battle: Gawain joins", "battle: end (escaped)", "event: PARTY_INFO_SWAP party 0 bag 0 (party 0 1 2 3 5", "menu: formation page",
                 "menu: change Aigis <-> Sol", "battle: formation 13 ", "battle: end (escaped)", "field: map 1698 ", "field: map 1651 ", "field: map 1602 ",
                 "field: map 1630 ", "field: map 9999 ", "save screen: saved file 1", "field: chapter 14", "field: map 1405 ", "field: map 1401 ",
                 "event: QUIT_TITLE", "scene: Field -> Title"):  # (the scripts' own order)
        i = logs[""].find(want, at)
        if i < 0:
            bad.append("finale: no '%s' (in this order)" % want)
            break
        at = i + len(want)
    at = logs[""].find("battle: formation 13 ")
    swap = re.findall(r"battle: party (\w+)", logs[""][at:])[:2]
    if swap != ["Aigis", "Sol"]:
        bad.append("finale: the formation swap does not reach the last battle: %s" % swap)
    for want in ("battle: formation 13 ", "battle: defeat -> game over", "field: game over -> title", "scene: Field -> Title"):
        if want not in logs["_defeat"]:
            bad.append("defeat: no '%s'" % want)
    for k, text in logs.items():
        bad += re.findall(r"(?:ERROR: \w+Sanitizer|runtime error:|unhandled |field: STUCK|EXIT )[^\n]*", text)[:2]
    jobs = [("emu_fieldtick.py", b + ".ft"), ("emu_fieldtick.py", b + "_defeat.ft")]
    if a.no_field:  # (FAST runs: the 61,000 field ticks take the original ten minutes)
        jobs = jobs[1:]
    jobs += [("emu_ticks.py", b + "%d.btl" % i) for i in range(3)] + [("emu_ticks.py", b + "_defeat0.btl")]

    def emu(j):
        with open(j[1] + ".emu", "w") as f:
            rc = childproc.run([sys.executable, ROOT + "/tools/parity/" + j[0], SO, OBB, j[1]], cwd=ROOT, env=tools, stdout=f,
                                stderr=subprocess.STDOUT).returncode
        return rc, open(j[1] + ".emu").read().strip().split("\n")[-1]
    with concurrent.futures.ThreadPoolExecutor(a.jobs) as ex:
        for j, (rc, last) in zip(jobs, ex.map(emu, jobs)):
            print("%s: %s" % (os.path.basename(j[1]), last))
            if rc != 0:
                bad.append("%s differs" % os.path.basename(j[1]))
    for x in bad:
        print("FAIL " + x[:300])
    print("finale: %s" % ("FAIL" if bad else "the three battles, the party changes, the ending, the staff roll and the title equal the original"))
    return 1 if bad else 0


def main():
    p = argparse.ArgumentParser()
    p.add_argument("mode", choices=("find", "trace", "report", "one", "scenario", "finale", "unrun"))
    p.add_argument("--ffd", default=ROOT + "/build/release/ffd")
    p.add_argument("--out", default=ROOT + "/build/evsweep")
    p.add_argument("--jobs", type=int, default=28)
    p.add_argument("--scenario", type=int, default=-1)
    p.add_argument("--rounds", type=int, default=4)
    p.add_argument("--directed", type=int, default=8, help="find: rounds of directed items after the random ones")
    p.add_argument("--more", type=int, default=4, help="find: rounds of the second kind of directed items")
    p.add_argument("--resume", action="store_true", help="find: only those, from <out>/seen.txt and items.txt")
    p.add_argument("--every", type=int, default=1)
    p.add_argument("--chunk", type=int, default=30)
    p.add_argument("--timeout", type=int, default=5400)
    p.add_argument("--port-timeout", type=int, default=600)
    p.add_argument("--key", action="append", default=[])
    p.add_argument("--sample", type=int, default=0)
    p.add_argument("--shots", type=int, default=0)
    p.add_argument("--no-field", action="store_true")
    p.add_argument("--seen", action="append", default=[], help="unrun: more seen.txt files")
    p.add_argument("--replays")
    a = p.parse_args()
    a.ffd, a.out = os.path.abspath(a.ffd), os.path.abspath(a.out)
    if a.mode == "scenario":
        os.makedirs(a.out, exist_ok=True)
        return scenario(None, a)
    if a.mode == "finale":
        os.makedirs(a.out, exist_ok=True)
        return finale(a)
    s = Sweep(a)
    if a.mode == "find":
        find(s, a)
        return 0
    if a.mode == "unrun":
        unrun(s, a)
        return 0
    keys = list(a.key)
    if a.replays:
        keys += [l.split()[0] for l in open(a.replays) if l.strip() and not l.startswith("#")]
    if a.sample:  # (run_tests.sh: without the find mode's list)
        keys += ["%d:%d:%d:%d" % (x.c, x.m, x.e, k % 3) for k, x in
                 enumerate([x for x in s.evs if x.lines and s.maps[x.c]][::a.sample])]
    if a.mode == "trace" and not keys:
        keys = [l.split()[0] for l in open(a.out + "/items.txt")]
    if a.mode == "report":
        c = collections.Counter()
        for l in open(a.out + "/report.txt"):
            w = l.rstrip("\n").split(" ", 4)
            if int(w[2]):
                c[re.sub(r"\d+", "#", w[4])[:110]] += 1
        for k, v in c.most_common(60):
            print(v, k)
        return 0
    items = []
    for k in keys:
        w = list(map(int, k.split(":")))
        items.append((s.by[tuple(w[:3])], w[3] if len(w) > 3 else 0))
    if a.mode == "trace":
        items = [x for x in items if a.scenario < 0 or x[0].c == a.scenario][::a.every]
    return 1 if trace(s, a, items, a.mode == "one") else 0


if __name__ == "__main__":
    sys.exit(main())
