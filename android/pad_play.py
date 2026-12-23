#!/usr/bin/env python3
"""pad_play.py SERIAL [CASE...] [--parts tfbn] [--canary] -- every kind of virtual pad (pads.py) plays the game: title, field, menu, a fight met on the world map and
run from with L+R, a fight won, a name typed. The pad is there before the app starts, as on a handheld. What counts is the game's own log.
  --canary   the pad's A and B swapped: must fail."""
import sys, time
from live import Live
from pad import Pad
from pads import CASES, rest


PARTS = dict(t="title", f="menu, walk, L+R run", b="fight won", n="name")


class Player:
    def __init__(self, g, p, case, canary):
        self.g, self.p, self.axes, self.way, self.swap = g, p, case[4], case[5], canary

    def press(self, b, after=0.12):
        self.p.press({"a": "b", "b": "a"}.get(b, b) if self.swap else b, 0.08, after)

    def lean(self, d, on):
        """a direction held or let go, the way this pad tells it"""
        if self.way == "keys": return self.p.event(1, self.p.keys[d], int(on))
        a, sign = {"left": (0, -1), "right": (0, 1), "up": (1, -1), "down": (1, 1)}[d]
        if self.way == "hat": return self.p.event(3, 16 + a, sign if on else 0)
        lo, hi = self.axes[a]
        self.p.event(3, a, (hi if sign > 0 else lo) if on else rest(self.axes)[a])

    def until(self, text, *keys, limit=30, after=0):
        """the keys pressed in turn until the log has the text"""
        t, i = time.time(), 0
        while time.time() - t < limit:
            if text in self.g.log()[after:]: return True
            k = keys[i % len(keys)]
            if k in ("up", "down", "left", "right"):
                self.lean(k, True), time.sleep(0.1 if len(keys) == 1 else 0.6), self.lean(k, False), time.sleep(0.15)
            else: self.press(k)
            i += 1
        return False


def play(serial, name, canary, parts="tfbn"):
    case = CASES[name]
    bad, t0 = [], time.time()
    with Pad(serial, name="t " + name, vid=case[1], pid=case[2], keys=case[3], axes=case[4], rest=rest(case[4])) as p:
        def scene(args):
            g = Live(serial, args)
            if not g.wait('pad: "', 6): bad.append("pad not found at the start")
            return g, Player(g, p, case, canary)

        def want(ok, what):
            if not ok: bad.append(what)
            return ok
        g = None
        if "t" in parts:
            g, me = scene("--scene game --mute")
            want(me.until("title: menu open", "start"), "title: Start") and want(me.until("title: cursor", "down"), "title: down")
        if "f" in parts:
            g, me = scene("--scene field --mute")
            time.sleep(1.5)
        if "f" in parts and want(me.until("menu: open", "y", limit=12), "menu"):
            time.sleep(0.8), me.press("b", 0.8)
            if want(me.until("battle: formation", "left", "right", limit=45), "field: walking meets a fight"):
                p.event(1, p.keys["l"], 1), p.event(1, p.keys["r"], 1)
                want(g.wait("battle: end (escaped)", 25), "L+R run")
                p.event(1, p.keys["l"], 0), p.event(1, p.keys["r"], 0)
        if canary: return g.check("canary", not bad, "; ".join(bad)), g
        if "b" in parts:
            g, me = scene("--scene field --battle 1 --mute")
            want(me.until("battle: end (victory)", "a", limit=60), "fight won")
        said = ""
        if "n" in parts: g, me = scene("--scene field --map 300 --start-event 5 --no-encounters --mute")
        if "n" in parts and want(me.until("name: input for member 0", "a", limit=50), "naming opens"):
            time.sleep(1)
            for b in ("b", "b", "b"): me.press(b, 0.25)  # (the hand starts at OK: up to the letters)
            for d in ("up", "left"):
                me.lean(d, True), time.sleep(0.1), me.lean(d, False), time.sleep(0.25), me.press("a", 0.25)
            want(me.until("name: member 0 is", "start", limit=8), "naming: Start") and want('name: member 0 is "Sol"' not in g.log(), "naming: another name")
            said = next((l for l in g.log().splitlines() if l.startswith("name: member 0 is")), "")
    g.check(name + ": " + ", ".join(v for k, v in PARTS.items() if k in parts), not bad, "; ".join(bad) or f"{said}; {time.time() - t0:.0f} s")
    if bad: print("\n".join("      " + l for l in g.log().splitlines() if not l.startswith("hitch"))[-900:])
    return None, g


if __name__ == "__main__":
    a = [x for x in sys.argv[1:] if x != "--canary"]
    parts = "tfbn"
    if "--parts" in a: parts = a.pop(a.index("--parts") + 1); a.remove("--parts")
    for c in a[1:] or (["xbox"] if "--canary" in sys.argv else CASES):
        _, g = play(a[0], c, "--canary" in sys.argv, parts)
    sys.exit(g.end())
