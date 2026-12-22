#!/usr/bin/env python3
"""playthrough_samples.py -- PHASE2.md STEP 6 (b) (Milestone 219): stretches of the continuous playthrough (tools/playthrough.py) looked at
closely. Each chosen part goes on once more from its own save (save_before<k> / state_before<k>.txt of the run's folder), by itself:
  trace   the first ticks with the field and the battle trace, run on the original (emu_fieldtick.py, emu_ticks.py): 0 mismatches;
  hz      the same stretch drawn at 240 Hz (--render-hz 240 --interp-check): the field trace byte for byte the one at 60 Hz, no picture
          past its tick's value, no picture missing;
  c1      the same stretch with the Android pictures at 640 x 384, a shot every --step ticks: the frame against the original's own draw
          calls (tools/c1/field_frame.py; its known, approved differences count as known).
usage: playthrough_samples.py --run <dir> --out <dir> [--parts k,k,...] [--per-scenario N] [--ticks N] [--step N] [--jobs N] [--only trace,hz,c1]
Without --parts: --per-scenario parts of every scenario the run was in at a part's start (the first, the last, those between evenly).
"""
import argparse
import os
import re
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, "parity")]
import childproc  # noqa: E402
import playthrough as pt  # noqa: E402

ROOT = pt.ROOT


def at_start(run, k):
    """(scenario, map) where part k begins: the state saved by part k - 1."""
    p = "%s/part%d.log" % (run, k - 1)
    m = [x for x in pt.STATE.finditer(open(p, errors="replace").read()) if x[1] == "saved"] if os.path.exists(p) else []
    return tuple(int(x) for x in m[-1][2].split(":")) if m else None


def play(a, k, name, opts, env, ticks, hz=60):
    """(every frame is drawn, FFD_EVT_DRAW; the replay's keys count drawn frames: scaled to the display rate)"""
    d = "%s/%d_%s" % (a.out, k, name)
    shutil.rmtree(d, ignore_errors=True)
    os.makedirs(d)
    shutil.copytree("%s/save_before%d" % (a.run, k), d + "/save")
    shutil.copy("%s/state_before%d.txt" % (a.run, k), d + "/state.txt")
    with open(d + "/plan", "w") as f:
        f.write("item 0\nfight 1\nauto %d %d 60000\n" % (ticks, a.level))
    with open(d + "/keys", "w") as f:
        f.write(re.sub(r"^\d+", lambda m: str(int(m[0]) * hz // 60), pt.RESUME, flags=re.M))
    e = dict(os.environ, SDL_VIDEODRIVER="offscreen", ASAN_OPTIONS="detect_leaks=0", LP_NUM_THREADS="0", FFD_EVT_SWEEP=d + "/plan", FFD_EVT_COVER=d + "/cov",
             FFD_AUTO_STATE=d + "/state.txt", FFD_SAVE_DIR=d + "/save", FFD_DEFAULT_SETTINGS="1", FFD_ORIGINAL="1", FFD_STUCK_TICKS="20000",
             FFD_FIELD_TRACE=d + "/p.ft", FFD_EVT_DRAW="1", FFD_MENU_OPS="1", FFD_AUTO_GUIDE=HERE + "/playthrough_guide.txt", **{x: y.replace("@", d) for x, y in env.items()})
    with open(d + "/log", "w") as f:
        try:
            rc = childproc.run([a.ffd, "--mute", "--replay", d + "/keys", "--auto-quit", "1000000000"] + (opts if "--render-hz" in opts else opts + ["--render-hz", str(hz)]), cwd=ROOT, env=e, stdout=f, stderr=subprocess.STDOUT,
                               timeout=a.timeout).returncode
        except subprocess.TimeoutExpired:
            rc = "timeout"
    text = open(d + "/log", errors="replace").read()
    bad = sorted(set(re.findall(r"(?:ERROR: \w+Sanitizer|runtime error:|unhandled |field: STUCK|no picture)[^\n]*", text)))[:2]
    return d, text, bad + ([] if rc == 0 else ["rc=%s" % rc])


def tool(cmd, log):
    e = dict(os.environ, PYTHONPATH=ROOT + "/build/pylib:" + ROOT + "/tools/parity")
    e.pop("LD_PRELOAD", None)
    with open(log, "w") as f:
        rc = childproc.run([sys.executable] + cmd, cwd=ROOT, env=e, stdout=f, stderr=subprocess.STDOUT, timeout=3600).returncode
    return rc, open(log, errors="replace").read()


def sample(a, k, only):
    ch, mp = at_start(a.run, k) or (-1, -1)
    out, bad = [], []
    d60 = None
    if only & {"trace", "hz"}:
        d60, text, b = play(a, k, "60", [], {"FFD_BTL_TRACE": "@/p.btl"}, a.ticks)
        bad += b
    if "trace" in only:
        for t, f in (("emu_fieldtick.py", "/p.ft"), ("emu_ticks.py", "/p.btl")):
            if not os.path.exists(d60 + f) or not os.path.getsize(d60 + f):
                continue
            rc, log = tool([ROOT + "/tools/parity/" + t, pt.SO, pt.OBB, d60 + f], d60 + f + ".emu")
            last = ([x for x in log.strip().split("\n") if x] or ["?"])[-1]
            out.append(last[:170])
            bad += [last[:200]] if rc else []
    if "hz" in only:
        d240, text, b = play(a, k, "240", ["--interp-check"], {}, a.ticks, 240)
        same = open(d60 + "/p.ft", "rb").read() == open(d240 + "/p.ft", "rb").read()
        verdict = (re.findall(r"^interp: (\d+ rendered frames, check \w+)$", text, re.M) or ["no verdict"])[-1]
        over = [] if verdict.endswith("passed") else re.findall(r"^interp: (?!screen step|map step)[^\n]*(?:[1-9]\d* over 1|[1-9]\d* (?:repeats|outside|breaks))[^\n]*", text, re.M)[:1] or [verdict]
        out.append("240 Hz: trace %s, %s" % ("identical" if same else "DIFFERS", verdict))
        bad += b + ([] if same else ["the 240 Hz run's trace differs"]) + over[:1]
    if "c1" in only:
        shots = list(range(a.step, a.ticks, a.step))
        d, text, b = play(a, k, "c1", ["--android-art", "--size", "640x384"],
                          {"FFD_C1_SHOTS": "@/port:" + ",".join(map(str, shots))}, a.ticks, 30)
        os.makedirs(d + "/port", exist_ok=True)
        rc, log = tool([ROOT + "/tools/c1/field_frame.py", d + "/p.ft", d + "/out", "--ticks", ",".join(map(str, shots)), "--port", d + "/port", "--allow", "0",
                        "--key", "%d:%d" % (ch, mp)], d + "/c1.log")
        fr = [x for x in log.splitlines() if x.startswith("c1: tick")]
        fail = [x for x in fr if "FAIL" in x or "no port" in x]
        gone = sum(x.endswith(": not reached") for x in fr)
        out.append("c1: %d frames, %d equal, %d with known differences, %d differ, %d not in the field" % (
            len(fr), len(fr) - gone - len(fail) - sum(" (known: " in x for x in fr), sum(" (known: " in x for x in fr), len(fail), gone))
        out += ["   " + x[:170] for x in fail[:6]]
        bad += b + (["%d frames differ" % len(fail)] if fail else [])
    return k, ch, mp, out, bad


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--run", required=True)
    p.add_argument("--out", required=True)
    p.add_argument("--ffd", default=ROOT + "/build/release/ffd")
    p.add_argument("--parts", default="")
    p.add_argument("--per-scenario", type=int, default=2)
    p.add_argument("--ticks", type=int, default=1500)
    p.add_argument("--step", type=int, default=100)
    p.add_argument("--level", type=int, default=99)
    p.add_argument("--jobs", type=int, default=12)
    p.add_argument("--timeout", type=int, default=900)
    p.add_argument("--only", default="trace,hz,c1")
    a = p.parse_args()
    a.run, a.out, a.ffd = os.path.abspath(a.run), os.path.abspath(a.out), os.path.abspath(a.ffd)
    os.makedirs(a.out, exist_ok=True)
    if a.parts:
        ks = [int(x) for x in a.parts.split(",")]
    else:
        by = {}
        for k in sorted(int(x[11:]) for x in os.listdir(a.run) if re.fullmatch(r"save_before\d+", x)):
            if (w := at_start(a.run, k)) and os.path.exists("%s/state_before%d.txt" % (a.run, k)):
                by.setdefault(w[0], []).append(k)
        ks = sorted({v[round(i * (len(v) - 1) / max(1, a.per_scenario - 1))] for v in by.values() for i in range(a.per_scenario)})
    only, n = set(a.only.split(",")), 0
    with ThreadPoolExecutor(a.jobs) as ex:
        for k, ch, mp, out, bad in ex.map(lambda k: sample(a, k, only), ks):
            n += bool(bad)
            print("%s part %d (scenario %d, map %d)" % ("FAIL" if bad else "ok  ", k, ch, mp))
            for x in out + ["  !! " + b[:220] for b in bad]:
                print("     " + x, flush=True)
    print("playthrough samples: %d stretches, %d with a finding" % (len(ks), n))
    return 1 if n else 0


if __name__ == "__main__":
    sys.exit(main())
