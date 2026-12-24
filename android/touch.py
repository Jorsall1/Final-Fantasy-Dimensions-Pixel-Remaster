#!/usr/bin/env python3
"""touch.py SERIAL OUT [--canary] -- the on-screen controller (TouchPad.java) with real fingers on the emulator's touch screen (root): every button one
press of the right key, L + R at once, a thumb sliding over the D-pad, a held button let go by a lost focus, a real pad connected hides it,
a fight run from, a name typed. Pictures in OUT.   --canary: A and B swapped, must fail."""
import re, subprocess, sys, time
import numpy as np
from PIL import Image
from live import Live
from pad import ADB, Pad

S, OUT = sys.argv[1], sys.argv[2]
CANARY = "--canary" in sys.argv
WANT = {"A": "confirm", "B": "cancel", "X": "x", "Y": "menu", "LT": "lt", "LB": "l", "RT": "rt", "RB": "r", "Back": "select", "Start": "start"}
WAYS = {"up": (0, -1), "right": (1, 0), "down": (0, 1), "left": (-1, 0)}


class Hand:
    """fingers through the kernel's touch device (protocol B)"""
    def __init__(self, g):
        self.g, self.ids = g, 1
        t = g.sh("getevent -lp")
        dev = [d for d in t.split("add device")[1:] if "ABS_MT_POSITION_X" in d and "ABS_MT_SLOT" in d]
        d = dev[0]
        self.dev = re.search(r"(/dev/input/event\d+)", d).group(1)
        self.mx, self.my = (int(re.search(rf"ABS_MT_POSITION_{a}.*?max (\d+)", d).group(1)) for a in "XY")
        w, h = map(int, re.findall(r"surface ([1-9]\d*)x([1-9]\d*)", g.log())[-1])
        self.w, self.h = w, h
        self.rot = int(re.search(r"mCurrentRotation=ROTATION_(\d+)", g.sh("dumpsys window displays")).group(1))

    def raw(self, x, y):
        u, v = x / self.w, y / self.h
        u, v = {0: (u, v), 90: (1 - v, u), 180: (1 - u, 1 - v), 270: (v, 1 - u)}[self.rot]
        return int(u * self.mx), int(v * self.my)

    def send(self, *ev):
        self.g.sh("; ".join(f"sendevent {self.dev} {t} {c} {v}" for t, c, v in (*ev, (0, 0, 0))))

    def down(self, slot, x, y):
        X, Y = self.raw(x, y)
        self.ids += 1
        self.send((3, 47, slot), (3, 57, self.ids), (3, 53, X), (3, 54, Y), (3, 58, 50), (1, 330, 1))

    def move(self, slot, x, y):
        X, Y = self.raw(x, y)
        self.send((3, 47, slot), (3, 53, X), (3, 54, Y))

    def up(self, slot, last=True):
        self.send((3, 47, slot), (3, 57, -1), *(((1, 330, 0),) if last else ()))

    def tap(self, x, y, hold=0.08, after=0.2):
        self.down(0, x, y), time.sleep(hold), self.up(0), time.sleep(after)


def start(args, **k):
    g = Live(S, args, **k)
    g.wait("touch places", 10)
    time.sleep(1)
    m = re.findall(r"touch places: cross (\d+) (\d+) (\d+), (.*)", g.log())[-1]
    at = {n: (int(x), int(y)) for n, x, y in re.findall(r"(\w+) (\d+) (\d+)", m[3])}
    if CANARY: at["A"], at["B"] = at["B"], at["A"]
    return g, Hand(g), at, tuple(map(int, m[:3]))


subprocess.run([ADB, "-s", S, "shell", "run-as com.ffd.pixelremaster rm -f files/save/config.ini"])  # (the buttons as made)
g, h, at, (cx, cy, cr) = start("--scene field --map 400 --pos 16,30 --no-encounters --mute")
g.shot(f"{OUT}/field.png")
for n, key in WANT.items():
    a = g.mark()
    h.tap(*at[n]), time.sleep(0.4)
    g.check(f"{n}", g.keys(a) == [key + " down", key + " up"], str(g.keys(a)))
    if n in ("Start", "Back"): h.tap(*at[n], after=0.6)  # (the pause and the map: the same button again)
    if n in ("Y", "X", "A"): h.tap(*at["B"], after=0.6)  # (out of what it opened)
if CANARY: sys.exit(g.end())
for d, (x, y) in WAYS.items():
    a = g.mark()
    h.tap(cx + x * cr * .7, cy + y * cr * .7)
    time.sleep(0.2)
    g.check(d, g.keys(a) == [d + " down", d + " up"], str(g.keys(a)))
a = g.mark()
h.down(0, *at["LB"]), h.down(1, *at["RB"]), time.sleep(0.2), h.up(0, False), h.up(1), time.sleep(0.4)
g.check("L + R held together", g.keys(a)[:2] == ["l down", "r down"] and sorted(g.keys(a)[2:]) == ["l up", "r up"], str(g.keys(a)))
a = g.mark()
h.down(0, cx, cy - cr * .7)
for x, y in ((.4, -.4), (.7, 0), (.4, .4), (0, .7), (-.7, 0), (-2, 0)): h.move(0, cx + x * cr, cy + y * cr), time.sleep(0.05)
h.up(0), time.sleep(0.4)
k = g.keys(a)
g.check("a thumb around the D-pad: always one direction, no gap", k == ["up down", "up up", "right down", "right up", "down down", "down up", "left down", "left up"], str(k))
a = g.mark()
h.down(0, cx + cr * .7, cy), h.down(1, *at["B"]), time.sleep(0.6), h.up(1, False), h.up(0), time.sleep(0.4)
g.check("walk with B held (dash)", g.keys(a) == ["right down", "cancel down", "cancel up", "right up"], str(g.keys(a)))
a = g.mark()
h.down(0, cx + cr * .7, cy), time.sleep(0.2), g.sh("input keyevent HOME"), time.sleep(1.5), h.up(0)
g.sh("am start -n com.ffd.pixelremaster/.GameActivity"), time.sleep(2)
g.check("Home with a direction held: let go", g.keys(a) == ["right down", "right up"], str(g.keys(a)))
a = g.mark()
with Pad(S) as p:
    time.sleep(1.5)
    g.check("a real pad connected: hidden at once", "touch pad: hidden" in g.log()[a:])
    p.press("b"), time.sleep(0.4), g.shot(f"{OUT}/pad_hidden.png")
    a = g.mark()
    for n in ("A", "B", "LB"): h.tap(*at[n])
    g.check("... and taps do nothing", not g.keys(a) and "touch pad: shown" not in g.log()[a:], str(g.keys(a)))
    p.press("b"), time.sleep(0.3)
time.sleep(0.5)
a = g.mark()
time.sleep(1.5)
g.check("the pad gone: it is back", "touch pad: shown" in g.log())
h.tap(*at["B"]), h.tap(*at["Y"], after=1.2)
g.check("... and wakes the waiting game", "menu: open" in g.log()[a:], str(g.keys(a)))
g.shot(f"{OUT}/menu.png")

g, h, at, _ = start("--scene field --battle 1 --mute")
time.sleep(4), g.shot(f"{OUT}/battle.png")
g, h, at, (cx, cy, cr) = start("--scene field --mute")
t = time.time()
while time.time() - t < 60 and "battle: formation" not in g.log():
    for x in (-1, 1): h.tap(cx + x * cr * .7, cy, hold=0.6, after=0.1)
g.check("walking meets a fight", "battle: formation" in g.log())
h.down(0, *at["LB"]), h.down(1, *at["RB"])
g.check("a fight run from with LB + RB", g.wait("battle: end (escaped)", 40))
h.up(0, False), h.up(1)
g, h, at, _ = start("--scene field --battle 1 --mute")
t = time.time()
while time.time() - t < 90 and "battle: end (victory)" not in g.log(): h.tap(*at["A"], after=0.15)
g.check("a fight won with A alone", "battle: end (victory)" in g.log())
g, h, at, (cx, cy, cr) = start("--scene field --map 300 --start-event 5 --no-encounters --mute")
t = time.time()
while time.time() - t < 60 and "name: input for member 0" not in g.log(): h.tap(*at["A"], after=0.15)
time.sleep(1)
for _ in range(3): h.tap(*at["B"])
for x, y in (WAYS["up"], WAYS["left"]): h.tap(cx + x * cr * .7, cy + y * cr * .7), h.tap(*at["A"])
g.shot(f"{OUT}/name.png")
g.check("naming: still open after picking letters with A", "name: member 0 is" not in g.log())
h.tap(*at["Start"], after=1)
said = next((l for l in g.log().splitlines() if l.startswith("name: member 0 is")), "")
g.check("naming: another name, finished with Start", bool(said) and '"Sol"' not in said, said)
# Settings, Controls: the buttons remapped by touch alone, kept after a restart, back to their places
def dpad(w):  # (one short press in one shell call: a longer one repeats)
    X, Y = h.raw(cx + WAYS[w][0] * cr * .7, cy + WAYS[w][1] * cr * .7)
    ev = ["3 47 0", "3 57 77", f"3 53 {X}", f"3 54 {Y}", "3 58 50", "1 330 1", "0 0 0"], ["3 47 0", "3 57 -1", "1 330 0", "0 0 0"]
    g.sh("; ".join(f"sendevent {h.dev} {e}" for e in ev[0]) + "; sleep 0.07; " + "; ".join(f"sendevent {h.dev} {e}" for e in ev[1])), time.sleep(0.25)
def buttons():
    h.tap(*at["Y"], after=1)
    for _ in range(12):  # (the menu's hand to Config, by the game's log)
        if re.findall(r"menu: top hand \d+ -> (\d+)", g.log())[-1:] == ["7"]: break
        k = g.mark()
        dpad("down"), g.wait("menu: top hand", 3, k)
    h.tap(*at["A"], after=0.8)
    for _ in range(4): h.tap(*at["RB"], after=0.4)
    g.shot(f"{OUT}/controls.png")
    h.tap(*at["A"], after=0.6)
    return g.wait("config: pad page", 3)
FIELD = "--scene field --map 400 --pos 16,30 --no-encounters --mute"
SETS = "FFD_KEY_LOG=1 FFD_PORT_ROWS=1"
g, h, at, (cx, cy, cr) = start(FIELD, env=SETS)
g.check("remap: the page opens by touch", buttons())
h.tap(*at["A"], after=0.4), h.tap(*at["B"], after=0.5)
g.shot(f"{OUT}/remap.png")
g.check("remap: Confirm on B (A and B swapped)", "config: pad confirm = b (swapped with cancel)" in g.log())
for _ in range(9): dpad("down")
h.tap(*at["B"], after=0.4), h.tap(*at["LB"], after=0.5)
g.check("remap: RT's job on LB", "config: pad rt = leftshoulder" in g.log())
h.tap(*at["A"], after=0.5), h.tap(*at["A"], after=0.8), h.tap(*at["A"], after=0.8)
g, h, at, (cx, cy, cr) = start(FIELD, env=SETS)
a = g.mark()
h.tap(*at["B"]), h.tap(*at["LB"], after=0.4)
g.shot(f"{OUT}/remapped.png")
g.check("remap: kept after a restart", [k for k in g.keys(a) if k.endswith("down")] == ["confirm down", "rt down"], str(g.keys(a)))
at["A"], at["B"] = at["B"], at["A"]
buttons()
dpad("up"), h.tap(*at["A"], after=0.5)
at["A"], at["B"] = at["B"], at["A"]
g.check("remap: back to defaults", "config: pad buttons back to defaults" in g.log())
for _ in range(3): h.tap(*at["B"], after=0.8)
a = g.mark()
h.tap(*at["LB"]), h.tap(*at["RT"], after=0.4)
g.check("remap: ... and the first places again", [k for k in g.keys(a) if k.endswith("down")] == ["l down", "rt down"], str(g.keys(a)))
# Settings, Controls: opacity, vibration, the editor, Off and its way back
def controls():  # the menu's Config, its Controls tab
    h.tap(*at["Y"], after=1)
    for _ in range(12):
        if re.findall(r"menu: top hand \d+ -> (\d+)", g.log())[-1:] == ["7"]: break
        k = g.mark()
        dpad("down"), g.wait("menu: top hand", 3, k)
    h.tap(*at["A"], after=0.8)
    for _ in range(4): h.tap(*at["RB"], after=0.4)
def middle():  # the picture round the player, free of buttons
    g.shot(f"{OUT}/stand.png")
    return np.asarray(Image.open(f"{OUT}/stand.png").convert("RGB")).astype(int)[300:800, 800:1600]
def places():
    m = re.findall(r"touch places: cross (\d+) (\d+) (\d+), (.*)", g.log())[-1]
    return {**{n: (int(x), int(y)) for n, x, y in re.findall(r"(\w+) (\d+) (\d+)", m[3])}, "cross": tuple(map(int, m[:2]))}
def layout(x, y):  # the page's pixels -> the screen's
    k = h.h / 432  # (1080: the menus' view is 432 high, the page 384 in its middle)
    return h.w / 2 + (x - 320) * k, (y + 24) * k
g, h, at, (cx, cy, cr) = start(FIELD, env=SETS)
time.sleep(4)  # (the map's name goes)
before = middle()
controls()
g.check("touch rows on the Controls tab", "Controller buttons | Touch buttons | Touch layout | Touch opacity | Vibration" in g.log())
dpad("down"), dpad("down"), g.shot(f"{OUT}/rows.png")
h.tap(*at["A"], after=0.8)
g.check("the editor opens", "config: touch layout" in g.log())
was, a = places(), g.mark()
h.down(0, *at["A"])
for i in range(1, 7): h.move(0, at["A"][0] - 40 * i, at["A"][1] + 20 * i), time.sleep(0.05)
h.up(0), time.sleep(0.4)
now = places()
g.check("A dragged by (-240, 120)", abs(now["A"][0] - was["A"][0] + 240) < 8 and abs(now["A"][1] - was["A"][1] - 120) < 8 and all(now[n] == was[n] for n in was if n != "A"), str((was["A"], now["A"])))
g.check("... and presses nothing", not g.keys(a), str(g.keys(a)))
for _ in range(3): h.tap(*layout(454, 130), after=0.3)
for _ in range(2): h.tap(*layout(332, 170), after=0.3)
g.check("opacity 40", "config: touch opacity 40" in g.log())
g.shot(f"{OUT}/editor.png")
h.tap(*layout(410, 218), hold=0.5, after=0.8)  # (a thumb, longer than the editor stays open)
saved = re.findall(r'touch layout done "(.*)"', g.log())
g.check("Done", saved and re.match(r"0:-\d+,\d+,7;$", saved[-1]) is not None, str(saved))
at = places()
for _ in range(3): h.tap(*at["B"], after=0.8)
time.sleep(1.5)
moved = float((abs(middle() - before).max(-1) > 24).mean())
g.check("after Done nobody walks by himself", moved < 0.01, f"{moved:.1%} of the picture changed")
g, h, at, (cx, cy, cr) = start(FIELD, env=SETS)
g.check("kept after a restart", abs(at["A"][0] - now["A"][0]) < 8 and 'opacity 40' in g.log(), str(at["A"]))
a = g.mark()
h.tap(*at["A"], after=0.4)
g.check("A works at its new place", g.keys(a) == ["confirm down", "confirm up"], str(g.keys(a)))
g.shot(f"{OUT}/edited.png")
controls()
dpad("down"), dpad("down"), h.tap(*at["A"], after=0.8), h.tap(*layout(240, 218), after=0.5), h.tap(*layout(410, 218), after=0.8)
g.check("Reset", places()["A"] == was["A"], str(places()["A"]))
at = places()
dpad("up")
k = g.mark()
dpad("right"), time.sleep(0.6)
g.check("Off: hidden", "touch buttons off" in g.log()[k:] and "touch pad: hidden" in g.log()[k:])
k = g.mark()
h.tap(*at["B"], after=0.6), g.shot(f"{OUT}/off.png")
g.check("... presses nothing", not g.keys(k), str(g.keys(k)))
h.down(0, h.w / 2, h.h / 2), time.sleep(2.6), h.up(0), time.sleep(0.6)
g.check("... held two seconds: back", "touch pad: shown" in g.log()[k:])
# many fingers at random, down, sliding, up in any order: at the end every key pressed is let go
import random
rnd = random.Random(5)
g, h, at, (cx, cy, cr) = start(FIELD, env=SETS)
a, held = g.mark(), {}
spots = [*at.values(), *((cx + x * cr * .7, cy + y * cr * .7) for x, y in WAYS.values()), (cx, cy), (h.w / 2, h.h / 2)]
for _ in range(220):
    s, (x, y) = rnd.randrange(4), rnd.choice(spots)
    if s not in held: h.down(s, x, y), held.update({s: 1})
    elif rnd.random() < .5: h.move(s, x, y)
    else: held.pop(s), h.up(s, not held)
for s in list(held): held.pop(s), h.up(s, not held)
time.sleep(1)
k = g.keys(a)
stuck = {n for n in {x.split()[0] for x in k} if sum(x == n + " down" for x in k) != sum(x == n + " up" for x in k)}
g.check("220 random touches of four fingers: no button stays pressed", len(k) > 60 and not stuck, f"{len(k)} key events, stuck {stuck or 'none'}")
sys.exit(g.end())
