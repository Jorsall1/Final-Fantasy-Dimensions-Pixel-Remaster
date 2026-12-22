#!/usr/bin/env python3
"""PHASE2.md T118 (Milestone 203): every chara on every map, in each start state appear.py found, against the original.

Per plan row (appear.py): ffd --scene field --chapter CH --map MAP <the state's options> with FFD_ORIGINAL=1, no encounters, the
map's own start place, TICKS logic ticks (default 300: the 22-tick idle cycle x 13, the random walkers' and steppers' cycles), the
field trace + sprite log; then (2) emu_fieldtick.py: 0 state / count / record mismatches against the original, and (3) / (5)
draw_check.py's rules. Rows whose index % HZ_EVERY == 0 also run at --render-hz 240 (the interpolated frames). One result line per
run in OUT/results.txt; the summary at the end. Child processes die with the sweep (childproc).

usage: sweep.py <plan.txt> <out dir> [--jobs N] [--ticks N] [--hz-every N] [--rows A:B] [--canary off|stand|hidden] [--bin PATH] [--events EVENTS] [--resume]
  [--sample FILE: only the "ch map state" rows listed]  (exit 1 when any run has a mismatch or a failing drawing rule)
"""
import os
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools", "parity"))
import childproc  # noqa: E402

EVENTS = [""]  # (ffd --dump-events: the charas' anime blocks for draw_check.py's place rule)
EXPECT = {"off": "place", "stand": "pose", "hidden": "hidden"}


def arg(argv, k, d):
    return argv[argv.index(k) + 1] if k in argv else d


def one(row, out, ticks, hz, canary, binary):
    ch, mp, i, evs, opts = row
    name = "%d_%d_%d%s%s" % (ch, mp, i, "_240" if hz == 240 else "", "_" + canary if canary else "")
    base = os.path.join(out, name)
    env = dict(os.environ, SDL_VIDEODRIVER="offscreen", FFD_ORIGINAL="1", ASAN_OPTIONS="detect_leaks=0",
               FFD_FIELD_TRACE=base + ".ft", FFD_SPRITE_LOG=base + ".spr", FFD_SAVE_DIR=base + "_save")
    env.pop("FFD_T118_CANARY", None)
    if canary:
        env["FFD_T118_CANARY"] = canary
    frames = ticks * hz // 30
    cmd = [binary, "--scene", "field", "--chapter", str(ch), "--map", str(mp), "--no-encounters", "--mute", "--size", "1280x768",
           "--render-hz", str(hz), "--auto-quit", str(frames)] + opts.split()
    t0 = time.time()
    with open(base + ".log", "w") as lg:
        rc = childproc.run(cmd, env=env, stdout=lg, stderr=subprocess.STDOUT, cwd=ROOT, timeout=600).returncode
    res = ["%d:%d:%d%s" % (ch, mp, i, "@240" if hz == 240 else ""), "rc=%d" % rc]
    if not os.path.exists(base + ".ft"):
        return " ".join(res + ["NO-TRACE"]), True
    pyenv = dict(os.environ, PYTHONPATH=os.path.join(ROOT, "build", "pylib") + ":" + os.path.join(ROOT, "tools", "parity"))
    pyenv.pop("LD_PRELOAD", None)
    emu = childproc.run([sys.executable, os.path.join(ROOT, "tools/parity/emu_fieldtick.py"), os.path.join(ROOT, "orig/android/lib/arm64-v8a/libjniproxy.so"),
                         os.path.join(ROOT, "orig/android/assets/main.obb"), base + ".ft"], env=pyenv, capture_output=True, text=True, cwd=ROOT,
                        timeout=900)
    last = [l for l in emu.stdout.splitlines() if " ticks, " in l]
    emu_ok = bool(last) and " 0 state mismatches, 0 count mismatches, 0 record mismatches" in last[-1] and \
        "emu_fieldtick: 0 camera mismatches" in emu.stdout  # (the layers' scroll records too: every fresh map start agrees)
    res.append("emu=" + ("ok" if emu_ok else "MISMATCH"))
    if not emu_ok:
        with open(base + ".emu", "w") as f:
            f.write(emu.stdout[-4000:] + emu.stderr[-2000:])
    dc = [sys.executable, os.path.join(ROOT, "tools/t118/draw_check.py"), base + ".ft", base + ".spr", "--name", res[0]]
    if EVENTS[0]:
        dc += ["--events", EVENTS[0], "--map", "%d:%d" % (ch, mp)]
    if canary:
        dc += ["--expect-fail", EXPECT[canary]]
    d = childproc.run(dc, capture_output=True, text=True, cwd=ROOT, timeout=600)
    with open(base + ".check", "w") as f:
        f.write(d.stdout)
    res.append("draw=" + ("ok" if d.returncode == 0 else "FAIL"))
    tail = d.stdout.strip().splitlines()[-1] if d.stdout.strip() else ""
    res.append("| " + tail.split(": ", 2)[-1])
    res.append("| %.1fs" % (time.time() - t0))
    failed = not emu_ok or d.returncode != 0
    if not failed and not canary:  # (keep the disk small: the passing runs' big files go)
        for ext in (".ft", ".spr"):
            os.remove(base + ext)
    return " ".join(res), failed


def main(argv):
    if len(argv) < 3:
        print(__doc__)
        return 2
    plan, out = argv[1], argv[2]
    os.makedirs(out, exist_ok=True)
    jobs, ticks, every = int(arg(argv, "--jobs", "28")), int(arg(argv, "--ticks", "300")), int(arg(argv, "--hz-every", "10"))
    canary, binary = arg(argv, "--canary", ""), arg(argv, "--bin", os.path.join(ROOT, "build/debug/ffd"))
    EVENTS[0] = os.path.abspath(arg(argv, "--events", ""))if "--events" in argv else ""
    rows = []
    for line in open(plan):
        p = line.rstrip("\n").split(" ", 4)
        rows.append((int(p[0]), int(p[1]), int(p[2]), p[3], p[4] if len(p) > 4 else ""))
    if "--rows" in argv:
        a, b = map(int, arg(argv, "--rows", "0:0").split(":"))
        rows = rows[a:b]
    if "--sample" in argv:
        want = {tuple(map(int, l.split()[:3])) for l in open(arg(argv, "--sample", "")) if l.strip() and not l.startswith("#")}
        rows = [r for r in rows if r[:3] in want]
    if "--resume" in argv and os.path.exists(os.path.join(out, "results.txt")):  # (the runs a stopped sweep already did)
        done = {l.split()[0] for l in open(os.path.join(out, "results.txt")) if l.strip()}
    else:
        done = set()
    key = lambda r, hz: "%d:%d:%d%s" % (r[0], r[1], r[2], "@240" if hz == 240 else "")  # noqa: E731
    work = [(r, 30) for r in rows] + [(r, 240) for k, r in enumerate(rows) if every and k % every == 0]
    work = [w for w in work if key(w[0], w[1]) not in done]
    failed, lines = 0, []
    with ThreadPoolExecutor(jobs) as ex, open(os.path.join(out, "results.txt"), "a") as res:
        for line, bad in ex.map(lambda w: one(w[0], out, ticks, w[1] if w[1] == 240 else 60, canary, binary), work):
            res.write(line + "\n")
            res.flush()
            lines.append(line)
            failed += bad
    print("t118 sweep: %d runs (%d states, %d at 240 Hz), %d failing%s" % (len(work), len(rows), len(work) - len(rows), failed,
                                                                          " (canary %s)" % canary if canary else ""))
    for l in [l for l in lines if "MISMATCH" in l or "FAIL" in l or "NO-TRACE" in l][:30]:
        print("t118 sweep:   " + l)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
