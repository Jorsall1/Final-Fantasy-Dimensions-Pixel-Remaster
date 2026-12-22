#!/usr/bin/env python3
"""C1's corpus (PHASE2.md C1, Milestone 208): the frame against the original over the T118 plan's start states.

Per plan row (tools/t118/appear.py: "<ch> <map> <state> <charas> <args...>"): ffd --scene field --chapter CH --map MAP <the state's
options> with FFD_ORIGINAL=1, no encounters, --android-art --size 640x384 --render-hz 30, the field trace and FFD_C1_SHOTS at SHOTS;
then tools/c1/field_frame.py (emu_fieldtick 0 mismatches + the original's SceneDraw after each shot tick, per pixel, ALLOW 0, the
known table's rows for the map and the port's own known regions). One result line per run in OUT/results.txt; the passing runs'
traces and pictures go (the failing keep theirs: OUT/<name>/diff_<t>.png). Child processes die with the sweep (childproc).

usage: sweep.py <plan.txt> <out dir> [--jobs N] [--shots 10,45,90,150] [--rows A:B] [--sample FILE] [--bin PATH] [--resume]
  [--canary move|drop|tint: every run's frames must fail]   (exit 1 when any run fails; with --canary, when any run's frames all pass)
"""
import os
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools", "parity"))
import childproc  # noqa: E402


def arg(argv, k, d):
    return argv[argv.index(k) + 1] if k in argv else d


def one(row, out, shots, canary, binary):
    ch, mp, i, _evs, opts = row
    name = "%d_%d_%d" % (ch, mp, i)
    base = os.path.join(out, name)
    os.makedirs(base + "/port", exist_ok=True)
    env = dict(os.environ, SDL_VIDEODRIVER="offscreen", FFD_ORIGINAL="1", ASAN_OPTIONS="detect_leaks=0",
               FFD_FIELD_TRACE=base + "/p.ft", FFD_SAVE_DIR=base + "/save",
               FFD_C1_SHOTS=base + "/port:" + ",".join(map(str, shots)))
    cmd = [binary, "--scene", "field", "--chapter", str(ch), "--map", str(mp), "--no-encounters", "--mute", "--android-art",
           "--size", "640x384", "--render-hz", "30", "--auto-quit", str(max(shots) + 5)] + opts.split()
    t0 = time.time()
    with open(base + "/ffd.log", "w") as lg:
        rc = childproc.run(cmd, env=env, stdout=lg, stderr=subprocess.STDOUT, cwd=ROOT, timeout=600).returncode
    key = "%d:%d:%d" % (ch, mp, i)
    if not os.path.exists(base + "/p.ft"):
        return "%s rc=%d NO-TRACE" % (key, rc), True
    pyenv = dict(os.environ, PYTHONPATH=os.path.join(ROOT, "build", "pylib") + ":" + os.path.join(ROOT, "tools", "parity"))
    pyenv.pop("LD_PRELOAD", None)
    cmd = [sys.executable, os.path.join(ROOT, "tools/c1/field_frame.py"), base + "/p.ft", base + "/out", "--ticks",
           ",".join(map(str, shots)), "--port", base + "/port", "--allow", "0", "--key", "%d:%d" % (ch, mp)]
    if canary:
        cmd += ["--canary", canary]
    r = childproc.run(cmd, env=pyenv, capture_output=True, text=True, cwd=ROOT, timeout=1800)
    with open(base + "/c1.log", "w") as f:
        f.write(r.stdout[-20000:] + r.stderr[-4000:])
    emu = [l for l in r.stdout.splitlines() if l.startswith("emu_fieldtick:") and " ticks, " in l]
    emu_ok = bool(emu) and " 0 state mismatches, 0 count mismatches, 0 record mismatches" in emu[-1]
    frames = [l for l in r.stdout.splitlines() if l.startswith("c1: tick")]
    known = sum(" (known: " in l for l in frames)
    # (a frame after the field part of the run -- a battle or another map ended the trace -- is "not reached": noted, not failing,
    # as long as one frame was compared)
    unreached = [l for l in frames if l.endswith(": not reached")]
    real = [l for l in frames if "FAIL" in l or "no port" in l]
    ok = r.returncode == 0 or (not canary and not real and len(unreached) < len(frames) and "c1 field:" in r.stdout)
    res = "%s rc=%d emu=%s c1=%s frames=%d known=%d unreached=%d | %.1fs" % (key, rc, "ok" if emu_ok else "MISMATCH", "ok" if ok else "FAIL",
                                                                         len(frames), known, len(unreached), time.time() - t0)
    if not ok:
        res += " | " + " ; ".join(l.split(": ", 1)[1] for l in frames if "FAIL" in l or "not reached" in l or "no port" in l)[:400]
    failed = not ok or not emu_ok
    if not failed and not canary:  # (keep the disk small)
        import shutil
        shutil.rmtree(base, ignore_errors=True)
    return res, failed


def main(argv):
    if len(argv) < 3:
        print(__doc__)
        return 2
    plan, out = argv[1], argv[2]
    os.makedirs(out, exist_ok=True)
    jobs = int(arg(argv, "--jobs", "28"))
    shots = [int(x) for x in arg(argv, "--shots", "10,45,90,150").split(",")]
    canary, binary = arg(argv, "--canary", ""), arg(argv, "--bin", os.path.join(ROOT, "build/debug/ffd"))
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
    done = set()
    if "--resume" in argv and os.path.exists(os.path.join(out, "results.txt")):
        done = {l.split()[0] for l in open(os.path.join(out, "results.txt")) if l.strip()}
    work = [r for r in rows if "%d:%d:%d" % r[:3] not in done]
    failed, lines = 0, []
    with ThreadPoolExecutor(jobs) as ex, open(os.path.join(out, "results.txt"), "a") as res:
        for line, bad in ex.map(lambda r: one(r, out, shots, canary, binary), work):
            res.write(line + "\n")
            res.flush()
            lines.append(line)
            failed += bad
    print("c1 sweep: %d runs x %d frames, %d failing%s" % (len(work), len(shots), failed, " (canary %s)" % canary if canary else ""))
    for l in [l for l in lines if "MISMATCH" in l or "FAIL" in l or "NO-TRACE" in l][:30]:
        print("c1 sweep:   " + l)
    return 1 if failed or not work else 0  # (with --canary, field_frame.py exits 0 only when a frame fails: "c1=ok")


if __name__ == "__main__":
    sys.exit(main(sys.argv))
