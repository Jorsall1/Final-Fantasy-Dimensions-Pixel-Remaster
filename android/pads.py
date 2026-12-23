#!/usr/bin/env python3
"""pads.py SERIAL [CASE...] -- virtual pads, one per kind of handheld / controller, in the running game: every button and direction must reach
the game as exactly one press of the right key. One game run; each pad is plugged in, played and pulled out.
  --canary   the pad's A and B swapped: must fail."""
import sys, time
from pad import Pad, KEYS, AXES, STICK, TRIGGER, HAT
from live import Live

FACE = dict(a=0x130, b=0x131, x=0x133, y=0x134, l=0x136, r=0x137, select=0x13a, start=0x13b, guide=0x13c, ls=0x13d, rs=0x13e)
NAMES = dict(a="confirm", b="cancel", x="x", y="menu", l="l", r="r", select="select", start="start", lt="lt", rt="rt")
BYTE = (0, 255)
HID = {0: BYTE, 1: BYTE, 2: BYTE, 5: BYTE, 16: HAT, 17: HAT}  # a HID pad: right stick Z / RZ
DP = dict(up=103, down=108, left=105, right=106)  # (KEY_UP ...: what Android's own layouts turn into the D-pad's keys)
NUM = {n: 0x120 + i for i, n in enumerate(("a", "b", "x", "y", "l", "r", "lt", "rt", "select", "start", "ls", "rs"))}
# name: (what, vid, pid, keys, axes, d-pad "hat" / "keys" / "stick", triggers {lt, rt}: an axis, "key" or (axis, "key"))
CASES = {
    "xbox": ("an Xbox pad: D-pad a hat, triggers axes", 0x045e, 0x028e, FACE, AXES, "hat", {"lt": 2, "rt": 5}),
    "backbone": ("the Backbone's kind: HID, triggers gas / brake", 0x358a, 0x0002, FACE, {**HID, 9: BYTE, 10: BYTE}, "hat", {"lt": 10, "rt": 9}),
    "dpad_keys": ("D-pad as keys", 0x1209, 0x0001, {**FACE, **DP}, {k: v for k, v in AXES.items() if k < 16}, "keys", {"lt": 2, "rt": 5}),
    "dpad_axes": ("D-pad on the stick's axes, no stick", 0x1209, 0x0002, {**FACE, "lt": 0x138, "rt": 0x139}, {0: BYTE, 1: BYTE}, "stick", {"lt": "key", "rt": "key"}),
    "trigger_keys": ("triggers as buttons", 0x1209, 0x0003, {**FACE, "lt": 0x138, "rt": 0x139}, HID, "hat", {"lt": "key", "rt": "key"}),
    "trigger_both": ("triggers as axes and buttons at once", 0x1209, 0x0004, {**FACE, "lt": 0x138, "rt": 0x139}, {**HID, 9: BYTE, 10: BYTE}, "hat",
                     {"lt": (10, "key"), "rt": (9, "key")}),
    "one_stick": ("one stick, triggers in the right stick's place", 0x1209, 0x0005, FACE, {0: BYTE, 1: BYTE, 9: BYTE, 10: BYTE, 16: HAT, 17: HAT}, "hat", {"lt": 10, "rt": 9}),
    "nintendo": ("a Switch Pro pad (hid-nintendo's codes: by place)", 0x057e, 0x2009, {**FACE, "x": 0x134, "y": 0x133, "lt": 0x138, "rt": 0x139},
                 {0: STICK, 1: STICK, 3: STICK, 4: STICK, 16: HAT, 17: HAT}, "hat", {"lt": "key", "rt": "key"}),
    "numbered": ("a pad SDL has no mapping for: buttons 1..12", 0x1209, 0x0007, NUM, HID, "hat", {"lt": "key", "rt": "key"}),
    "numbered16": ("... with 16 buttons", 0x1209, 0x0008, {**NUM, "m13": 0x12c, "m14": 0x12d, "m15": 0x12e, "m16": 0x12f}, HID, "hat", {"lt": "key", "rt": "key"}),
}
T = 0.07


def rest(axes):
    return {a: (lo + hi + 1) // 2 if (lo, hi) == BYTE and a not in (9, 10) else 0 for a, (lo, hi) in axes.items()}


def play(g, name, canary=False):
    what, vid, pid, keys, axes, dpad, trig = CASES[name]
    at = g.mark()
    with Pad(g.s, name="t " + name, vid=vid, pid=pid, keys=keys, axes=axes, rest=rest(axes)) as p:
        if not g.wait("pad: \"", 5, at):
            return g.check(name, False, "not found")
        time.sleep(0.4)
        at, want = g.mark(), []

        def tell(key):
            want.extend((key + " down", key + " up"))
        for b in ("a", "b", "x", "y", "l", "r", "select", "start"):
            p.press({"a": "b", "b": "a"}.get(b, b) if canary else b, T, T), tell(NAMES[b])
        for b, how in trig.items():
            axis = how[0] if isinstance(how, tuple) else how if isinstance(how, int) else None
            key = how == "key" or isinstance(how, tuple)
            hi = axes[axis][1] if axis is not None else 0
            for v in (hi // 3, hi) if axis is not None else ():
                p.event(3, axis, v), time.sleep(0.02)
            if key: p.event(1, keys[b], 1)
            time.sleep(T)
            if key: p.event(1, keys[b], 0)
            for v in (hi // 3, 0) if axis is not None else ():
                p.event(3, axis, v), time.sleep(0.02)
            time.sleep(T), tell(b)
        for d in ("up", "down", "left", "right"):
            a, sign = {"left": (0, -1), "right": (0, 1), "up": (1, -1), "down": (1, 1)}[d]
            lo, hi = axes[a]
            for way in ({"hat": ("hat", "stick"), "keys": ("keys", "stick"), "stick": ("stick",)}[dpad]):
                if way == "hat": p.dpad(d, T, T)
                elif way == "keys": p.press(d, T, T)
                else: p.event(3, a, hi if sign > 0 else lo), time.sleep(T), p.event(3, a, rest(axes)[a]), time.sleep(T)
                tell(d)
        time.sleep(0.3)
        got = g.keys(at)
        diff = next((f"at {i}: wanted {w}, got {o}" for i, (w, o) in enumerate(zip(want, got + ["nothing"] * len(want))) if w != o), "")
        g.check(f"{name} ({what})", got == want, f"{len(want) // 2} presses" if got == want else f"{diff}; {len(got)} of {len(want)} events")
    g.wait("pad: gone", 5, at)


def together(g):
    """A drifting built-in pad beside a Bluetooth one; devices that are no pads."""
    at = g.mark()
    fake = Pad(g.s, name="t volume keys", vid=0x1209, pid=0x20, keys=dict(up=115, down=114, mute=113), axes={})
    finger = Pad(g.s, name="t fingerprint", vid=0x1209, pid=0x21, keys=dict(up=103, down=108, left=105, right=106, ok=0x160), axes={16: HAT, 17: HAT})
    time.sleep(1.2)
    log = g.log()[at:]
    g.check("volume keys and a fingerprint reader are no pads", "pad: \"t" not in log.replace("is none", "").replace("pad: \"t volume keys\"", "").replace("pad: \"t fingerprint\"", ""),
            " | ".join(l for l in log.splitlines() if l.startswith("pad:")))
    with Pad(g.s, name="t built-in", vid=0x1209, pid=0x30, keys=FACE, axes=AXES) as a, Pad(g.s, name="t bluetooth", vid=0x045e, pid=0x028e) as b:
        time.sleep(0.6)
        at = g.mark()
        b.event(3, 0, 32767)
        for v in (3000, 5200, 2500, 6000, -2000, 4000):  # (the built-in stick rests badly)
            a.event(3, 0, v), a.event(3, 1, -v), time.sleep(0.05)
        a.press("a", T, T)
        b.event(3, 0, 0), time.sleep(0.2)
        got = g.keys(at)
        g.check("a drifting built-in stick lets another pad's direction be", got == ["right down", "confirm down", "confirm up", "right up"], str(got))
        a.event(3, 0, 0), a.event(3, 1, 0)
        a.press("b", T, T)
        at = g.mark()
        b.close()  # (the pad not in use goes: no pause)
        time.sleep(1)
        g.check("the other pad gone: the game goes on", "video: held" not in g.log()[at:])
    with Pad(g.s, name="t second", vid=0x1209, pid=0x31, keys=FACE, axes=AXES) as b:
        a = Pad(g.s, name="t first", vid=0x045e, pid=0x028e)
        time.sleep(0.6)
        a.press("l")
        at = g.mark()
        a.close()
        stands = g.wait("video: held", 5, at)
        b.press("b", T, 0.5)
        g.check("the pad in use gone, a button of the other: the game stood and goes on, the button does nothing else", stands and "video: goes on" in g.log()[at:] and not g.keys(at), f"stood: {stands}, keys: {g.keys(at)}")
    fake.close(), finger.close()


if __name__ == "__main__":
    a = [x for x in sys.argv[1:] if x != "--canary"]
    canary = "--canary" in sys.argv
    g = Live(a[0])
    for c in a[1:] or ["xbox"] if canary else a[1:] or [*CASES, "together"]:
        together(g) if c == "together" else play(g, c, canary)
    sys.exit(g.end())
