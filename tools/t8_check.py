#!/usr/bin/env python3
"""t8_check.py -- T8 (Milestone 171): the original's crashes, freezes and dead ends, reproduced from places a player reaches.

The one case the search reproduced (FUNCTION_MAP "Milestone 171"): scenario 4, the continent of map 2 (reached by the boat of town
200: event 200:36 takes the party to map 2000 once system flag 4 is set in maps 1201 / 1202; map 2000's exit, event 1, leads to map 2
at (40,41)). Map 2's layer 1 has no chips but its attribute flag set, so LoadMapInfo @ 0x3bb2e8 allocates no attribute array for it;
the chara of event 19 (a 3x3 place without a picture) stands on layer 1, and every tick MoveCharaHide -> MoveCharaActionAfter ->
GetLayerOfPosition @ 0x3b92a0 reads that array through NULL (address 0x400): on a phone a crash on the first tick of map 2.
The port's map adapter (FieldScene::SetCharaMap: a layer's attributes only when it holds them) has always gone on there.

This tool plays the arrival (event sweep plan: map 2000, walk onto its exit, then walk on map 2) and compares the field trace with
the original under the emulator. It passes when the original reads through NULL in GetLayerOfPosition on map 2 (the bug is still
reproduced: the emulator's report), the port reached map 2 and walked on it with no error, and both agree up to the read.
  --canary: the plan stops before the exit (no map 2) -> no NULL read -> must fail.
  --survey <keys file>: re-run M119's NULL items (event_sweep.py one) and print where the original reads (the search itself).
usage: t8_check.py <out dir> [--ffd build/release/ffd] [--canary]
"""
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, ROOT + "/tools/parity")
import childproc  # noqa: E402

PLAN = ["item 0", "zero", "flag 1 20 1", "flag 1 234 1", "map 4 2000 0 5 8 0 1", "run 30", "goal 5 10", "run 200", "walk 120", "run 60"]


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    out = args[0]
    ffd = sys.argv[sys.argv.index("--ffd") + 1] if "--ffd" in sys.argv else ROOT + "/build/release/ffd"
    canary = "--canary" in sys.argv
    os.makedirs(out, exist_ok=True)
    b = out + "/t8_s4_map2" + ("_canary" if canary else "")
    open(b + ".plan", "w").write("\n".join(PLAN[:5] + ["run 200"] if canary else PLAN) + "\n")
    env = dict(os.environ, SDL_VIDEODRIVER="offscreen", FFD_EVT_SWEEP=b + ".plan", FFD_EVT_COVER=b + ".cov", FFD_FIELD_TRACE=b + ".ft",
               FFD_DEFAULT_SETTINGS="1", FFD_ORIGINAL="1", LP_NUM_THREADS="0",
               ASAN_OPTIONS=os.environ.get("ASAN_OPTIONS", "") + ":detect_leaks=0", FFD_SAVE_DIR=b + ".save")
    os.makedirs(b + ".save", exist_ok=True)
    with open(b + ".log", "w") as log:
        rc = childproc.run([ffd, "--scene", "field", "--chapter", "4", "--map", "2000", "--auto-quit", "1000000000"], env=env,
                           stdout=log, stderr=subprocess.STDOUT, timeout=600).returncode
    text = open(b + ".log", errors="replace").read()
    bad = []
    if rc != 0 or re.search(r"ERROR: \w+Sanitizer|runtime error:|unhandled |field: STUCK", text):
        bad.append("the port ended with %s / an error in its log" % rc)
    if not re.search(r"^field: map 2 \(100x100", text, re.M):
        bad.append("the port did not reach map 2")
    if not re.search(r"event sweep: ok at item 0", text):
        bad.append("the plan did not end: %s" % (re.findall(r"event sweep: (?!item).*", text) or ["?"])[-1])
    tools = dict(os.environ, PYTHONPATH=ROOT + "/build/pylib:" + ROOT + "/tools/parity")
    with open(b + ".emu", "w") as log:
        childproc.run([sys.executable, ROOT + "/tools/parity/emu_fieldtick.py", ROOT + "/orig/android/lib/arm64-v8a/libjniproxy.so",
                       ROOT + "/orig/android/assets/main.obb", b + ".ft", "--items", b + ".rep"], env=tools, stdout=log,
                      stderr=subprocess.STDOUT, timeout=900)
    rep = open(b + ".rep").read() if os.path.exists(b + ".rep") else ""
    w = rep.split()
    if len(w) < 4 or w[3] != "null" or "GetLayerOfPosition" not in rep:
        bad.append("the original does not read through NULL on map 2: %s" % rep.strip()[:200])
    elif w[2] != "0":
        bad.append("the port and the original differ before the read: %s" % rep.strip()[:200])
    walked = len(re.findall(r"^T ", open(b + ".ft").read(), re.M)) if os.path.exists(b + ".ft") else 0
    if bad:
        print("FAIL t8 s4_map2: " + "; ".join(bad))
        return 1
    print("ok   t8 s4_map2: the original reads through NULL on map 2's first tick (%s); the port went on (%d ticks of the trace)"
          % (re.search(r"NULL read \S+", rep).group(0)[:90], walked))
    return 0


if __name__ == "__main__":
    sys.exit(main())
