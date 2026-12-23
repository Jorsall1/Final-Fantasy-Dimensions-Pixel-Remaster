#!/usr/bin/env python3
"""screens.py SERIAL [--fold WxH] -- the real screen (screencap, not the game's own screenshot) of a field standing still, against the PC build's picture of the
same size: full screen, Screen Shape 16:9 (black bars), sharp (shape_check.py) with the canary of a surface at 75%; --fold: the screen's size changed in play
and back. The emulator without a cutout (emu_ready.sh)."""
import io, os, re, subprocess, sys, time
import numpy as np
from PIL import Image
from live import Live, PKG

R = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
ARGS = "--scene field --map 400 --pos 16,30 --no-encounters"


def pc(w, h):
    d = f"{R}/build/android/screens/{w}x{h}"
    if not os.path.exists(d + "/pc.png"):
        os.makedirs(d, exist_ok=True)
        open(d + "/r.txt", "w").write(f"400 screenshot {d}/pc.png\n401 quit\n")
        subprocess.run([f"{R}/build/release/ffd", *ARGS.split(), "--mute", "--windowed", "--size", f"{w}x{h}", "--replay", d + "/r.txt"], cwd=R, stdout=open(d + "/log.txt", "w"),
                       stderr=subprocess.STDOUT, env=dict(os.environ, SDL_VIDEODRIVER="offscreen", FFD_SAVE_DIR=d + "/save/"))
    return np.asarray(Image.open(d + "/pc.png").convert("RGB")).astype(int), re.search(r"^view:.*scale ([\d.]+)", open(d + "/log.txt").read(), re.M)[1]


def screen(g, name):
    p = f"{R}/build/android/screens/{g.s}_{name}.png"
    g.shot(p)
    return np.asarray(Image.open(p).convert("RGB")).astype(int), p


def sharp(p, scale): return subprocess.run([sys.executable, f"{R}/android/shape_check.py", scale, p], capture_output=True, text=True)
def far(a, b): return 1.0 if a.shape != b.shape else (np.abs(a - b).max(2) > 8).mean()


def full(g, name):
    time.sleep(1)
    a, p = screen(g, name)
    h, w = a.shape[:2]
    b, scale = pc(w, h)
    s = sharp(p, scale)
    said = [l for l in g.log().splitlines() if l.startswith("screen: surface")][-1]
    g.check(f"{name} {w}x{h}: equal to the PC's picture, sharp, surface = display", far(a, b) < 1e-4 and s.returncode == 0 and f"surface {w}x{h}" in said, f"{far(a, b):.4%} differs; {s.stdout.strip()[-95:]}; {said}")
    return w, h


if __name__ == "__main__":
    s, fold = sys.argv[1], sys.argv[3] if "--fold" in sys.argv else None
    shape = lambda v: subprocess.run([os.path.expanduser("~/Android/sdk/platform-tools/adb"), "-s", s, "shell", f"run-as {PKG} sh -c 'mkdir -p files/save; echo screen_shape = {v} > files/save/config.ini'"])
    shape("full")
    g = Live(s, ARGS); time.sleep(6)
    w, h = full(g, "full")
    if fold:
        pid = g.sh(f"pidof {PKG}")
        a, b = sorted(map(int, fold.split("x")))
        g.sh(f"wm size {a}x{b}"); time.sleep(3)
        x, p = screen(g, "folded")
        said = [l for l in g.log().splitlines() if l.startswith("screen: surface")][-1]
        g.check("the screen's size changed in play: goes on, drawn anew at the new shape", g.sh(f"pidof {PKG}") == pid, f"{x.shape[1]}x{x.shape[0]}; {said}")
        g.sh("wm size reset"); time.sleep(3)
        full(g, "unfolded")
    g = Live(s, ARGS, extra="--ei surface 75"); time.sleep(6)
    a, p = screen(g, "canary75")
    r = sharp(p, pc(w, h)[1])
    g.check("canary: a surface at 75% is found", r.returncode != 0, r.stdout.strip()[-95:])
    shape("16:9")
    g = Live(s, ARGS); time.sleep(6)
    a, p = screen(g, "169")
    pw, ph = (h * 16 // 9, h) if w * 9 > h * 16 else (w, w * 9 // 16)
    x, y = (w - pw) // 2, (h - ph) // 2
    b, _ = pc(pw, ph)
    best = min(far(a[y + dy:y + dy + ph, x:x + pw], b) for dy in (0, 1) if y + dy + ph <= h)
    rest = a.copy(); rest[y:y + ph + 1, x:x + pw] = 0
    g.check(f"16:9 on {w}x{h}: the PC's {pw}x{ph} in the middle, black around it", best < 1e-4 and not rest.any(), f"{best:.4%} differs")
    shape("full")
    sys.exit(g.end())
