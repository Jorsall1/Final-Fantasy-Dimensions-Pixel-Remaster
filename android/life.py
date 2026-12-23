#!/usr/bin/env python3
"""life.py SERIAL [CASE...] -- Home, screen off, a call, the notification shade, the task switcher, Back, a pad pulled out, the phone turned over, dark mode and
a larger font while the game runs: it holds at one tick, is silent, goes on at that tick; one process, one start, no GL error, the same picture."""
import io, re, sys, time
from PIL import Image, ImageChops
from live import Live, PKG
from pad import Pad

STILL = "--scene field --map 400 --pos 16,30 --no-encounters"


def held(g, at):
    """the first hold and the last going on since `at`: ((tick, sound frames), (tick, sound frames))"""
    a = b = None
    for l in g.log()[at:].splitlines():
        m = re.match(r"video: (held|goes on) at tick (\d+), (\d+) sound frames", l)
        if m and m[1] == "held" and not a: a = int(m[2]), int(m[3])
        if m and m[1] == "goes on": b = int(m[2]), int(m[3])
    return a, b


def shot(g):
    return Image.open(io.BytesIO(g.adb("exec-out", "screencap", "-p"))).convert("RGB")


def differ(a, b):
    if a.size != b.size: return 1.0
    d = ImageChops.difference(a, b).convert("L").point(lambda v: 255 if v > 8 else 0)
    return d.histogram()[255] / (a.size[0] * a.size[1])


def away(g, what, go, back, seconds=2.0):
    pid, at, was = g.sh(f"pidof {PKG}"), g.mark(), shot(g)
    go()
    g.wait("video: held", 2, at)
    time.sleep(seconds)
    still = "video: goes on" not in g.log()[at:]  # (nothing went on by itself)
    back()
    g.wait("video: goes on", 10, at)
    time.sleep(1.2)
    a, b = held(g, at)
    d = differ(was, shot(g))
    same = g.sh(f"pidof {PKG}") == pid
    more = g.log().count("video: a new GL context")
    # (sound: the mixer gave nothing while the game stood, at most one buffer that was under way)
    g.check(what, bool(a and b) and still and b[0] - a[0] == 0 and b[1] - a[1] <= 2048 and same and d < 0.03,
            f"held at tick {a and a[0]}, on at {b and b[0]}; {b[1] - a[1] if a and b else '?'} sound frames meanwhile; {'same' if same else 'ANOTHER'} process; "
            f"{d:.1%} of the picture moved; GL contexts made anew so far: {more}")


def nothing(g, what, do, seconds=1.0):
    pid, at = g.sh(f"pidof {PKG}"), g.mark()
    do()
    time.sleep(seconds)
    front = PKG in g.sh("dumpsys activity activities | grep -E 'topResumedActivity'")
    g.check(what, front and g.sh(f"pidof {PKG}") == pid and "video: held" not in g.log()[at:], "the game goes on")


def key(g, k): return lambda: g.sh(f"input keyevent {k}")
def start(g): return lambda: g.sh(f"am start -n {PKG}/.GameActivity")


if __name__ == "__main__":
    s, only = sys.argv[1], sys.argv[2:]
    g = Live(s, STILL)
    g.sh("svc power stayon false; locksettings set-disabled true")
    time.sleep(4)
    pad = Pad(s, name="t life")
    time.sleep(1)
    pad.press("l")  # (in use: one that never pressed anything does not count)

    def wake():
        g.sh("input keyevent WAKEUP; wm dismiss-keyguard")

    def recents():
        g.sh("input keyevent APP_SWITCH")

    def pull():
        global pad
        pad.close()

    def plug():
        global pad
        pad = Pad(s, name="t life")

    def call_end(): g.adb("emu", "gsm", "cancel", "5550100")
    cases = {
        "home": lambda: away(g, "Home and back", key(g, "HOME"), start(g)),
        "off": lambda: away(g, "screen off and on", key(g, "SLEEP"), wake),
        "call": lambda: away(g, "a call comes in and ends", lambda: g.adb("emu", "gsm", "call", "5550100"), call_end, 3),
        "shade": lambda: away(g, "notification shade", lambda: g.sh("cmd statusbar expand-notifications"), lambda: g.sh("cmd statusbar collapse")),
        "tasks": lambda: away(g, "task switcher", recents, start(g)),
        "pad": lambda: away(g, "the pad pulled out and back", pull, plug),
        "back": lambda: nothing(g, "Back, three times", lambda: g.sh("input keyevent BACK; input keyevent BACK; input keyevent BACK")),
        "tap": lambda: nothing(g, "taps", lambda: g.sh("input tap 500 300; input tap 900 500; input swipe 300 300 700 300 200")),
        "turn": lambda: nothing(g, "turned over and back", lambda: (g.sh("settings put system user_rotation 3"), time.sleep(1.5), g.sh("settings put system user_rotation 1")), 2),
        "looks": lambda: nothing(g, "dark mode, larger font, density", lambda: (g.sh("cmd uimode night yes; settings put system font_scale 1.3; wm density 360"), time.sleep(1.5),
                                                                                  g.sh("cmd uimode night no; settings put system font_scale 1.0; wm density reset")), 2),
    }
    for c in only or cases: cases[c]()
    log = g.log()
    g.check("one start, no GL error", log.count("video: GL state warm-up") == 1 and "GL error" not in log)
    pad.close()
    sys.exit(g.end())
