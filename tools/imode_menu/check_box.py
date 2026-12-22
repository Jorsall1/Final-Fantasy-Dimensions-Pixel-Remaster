#!/usr/bin/env python3
"""check_box.py -- the port's i-mode window box (game/imode_window.cpp) against the i-mode game's own routine (jar class j, method
a(Graphics, x, y, w, h), build 1.7.0) run under the Java harness (harness/BoxLog.java with stub DoJa classes: harness/README.md).

  check_box.py LOG...     every box the game logged (FFD_IMODE_BOX_LOG=1: "imodebox: box x y w h" and its calls) is run through the jar's
                          routine; the calls (fill rectangles, lines, colours, corner pieces) must be the same: 0 mismatches
  --min N                 fail with fewer than N different boxes (default 1)
Canary: a log of FFD_IMODE_BOX_CANARY=1 (band 3's blue one higher) must fail.
Needs java / javac (the harness is compiled into build/imode_harness)."""
import glob, os, subprocess, sys

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
HARNESS = os.path.join(ROOT, "tools/imode_menu/harness")
OUT = os.path.join(ROOT, "build/imode_harness")
JAR = glob.glob(os.path.join(ROOT, "orig/imode/Gladiator*/bin/*.jar"))[0]


def build():
    srcs = sorted(glob.glob(os.path.join(HARNESS, "**/*.java"), recursive=True))
    stamp = os.path.join(OUT, "BoxLog.class")
    if os.path.exists(stamp) and all(os.path.getmtime(s) <= os.path.getmtime(stamp) for s in srcs):
        return
    os.makedirs(OUT, exist_ok=True)
    subprocess.run(["javac", "-nowarn", "-d", OUT, "-cp", JAR] + srcs, check=True)


def blocks(lines):
    """{(x, y, w, h): [calls]} from lines 'box x y w h' / calls."""
    out, cur = {}, None
    for l in lines:
        l = l.strip()
        if l.startswith("box "):
            cur = tuple(int(v) for v in l.split()[1:5])
            out[cur] = []
        elif cur is not None and l:
            out[cur].append(l)
    return out


def main(a):
    need = 1
    if "--min" in a:
        i = a.index("--min"); need = int(a[i + 1]); del a[i:i + 2]
    if not a:
        sys.exit(__doc__)
    port = {}
    for path in a:
        port.update(blocks(l.split("imodebox: ", 1)[1] for l in open(path, errors="replace") if l.startswith("imodebox: ")))
    build()
    rects = "".join(f"{x} {y} {w} {h}\n" for x, y, w, h in sorted(port))
    r = subprocess.run(["java", "-cp", OUT + os.pathsep + JAR, "BoxLog"], input=rects, capture_output=True, text=True, timeout=120)
    if r.returncode:
        print("FAIL check_box: the harness:", r.stderr.strip()[-400:])
        return 1
    jar = blocks(r.stdout.splitlines())
    bad = 0
    calls = 0
    for rect in sorted(port):
        want, got = jar.get(rect), port[rect]
        calls += len(got)
        if want != got:
            bad += 1
            if bad <= 5:
                diff = next((i for i, (p, q) in enumerate(zip(want or [], got)) if p != q), min(len(want or []), len(got)))
                print(f"FAIL check_box: box {rect}: call {diff}: jar {(want or ['-'])[diff] if want and diff < len(want) else '-'}"
                      f" / port {got[diff] if diff < len(got) else '-'}")
    print(f"check_box: {len(port)} boxes, {calls} calls against the jar's routine: {bad} mismatches")
    if len(port) < need:
        print(f"FAIL check_box: {len(port)} boxes logged, at least {need} expected")
        return 1
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
