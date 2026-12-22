#!/usr/bin/env python3
"""t55_cases.py -- T55's directed cases (Milestone 171): a KEY_INPUT wait of each mask ends with the pad's press on the original's tick.

T55 (M170, t55_key_input.py) showed from the tables that every KEY_INPUT mask holds a bit the pad sends. Here each mask (0x1f, 0x3f,
0x9f, 0xff) gets one real script place, played by the port with the event sweep's manual plan (FFD_EVT_SWEEP: the pad's own key events
through PadInput -> PadWord, the same path as SDL's), and the field tick trace is compared with the original under the emulator
(emu_fieldtick.py: every tick's state, event stacks and per-tick calls). A case passes when
  - the original and the port agree on every tick (0 mismatches),
  - the event stood on its KEY_INPUT line for >= 10 ticks while keys outside the mask (Select, and Menu where the mask lacks it) were
    pressed, and left the line on the tick whose key word holds the pressed button's bit (the pad's press ended it).
Every place is a real scene started the way the game starts it: range_in_always under the player (0:0:1 the opening, 2:1003:3,
0:2500:5, 4:100:11) or the map's auto event on arrival (1:1201:0, the chapter's last scene).
  --canary: every case presses only keys outside its mask -> the waits never end -> must fail.
usage: t55_cases.py <out dir> [--ffd build/release/ffd] [--canary] [--only name] [--jobs N]
"""
import concurrent.futures
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, ROOT + "/tools/parity")
import childproc  # noqa: E402

UP, DOWN, LEFT, RIGHT, CONFIRM, CANCEL, MENU, START, SELECT = range(9)
TRIG_BIT = {CONFIRM: 0x20, START: 0x20, CANCEL: 0x400000, MENU: 0x200000, UP: 0x4, DOWN: 0x100, LEFT: 0x10, RIGHT: 0x40}
# name, chapter, map, (layer, x, y, dir) of the player, event, KEY_INPUT line, mask, the button pressed, ticks of keys outside the mask first
# (PRE: keys a case needs before its wait: the opening's SENTENCE waits for Confirm)
PRE = {"opening_0x1f": [(SELECT, 600), (CONFIRM, 0)]}
CASES = [
    ("opening_0x1f", 0, 0, (0, 1, 1, 0), 1, 10, 0x1f, CONFIRM, 240),
    ("s2_1003_0x1f", 2, 1003, (1, 5, 17, 0), 3, 9, 0x1f, UP, 120),
    ("s0_2500_0x3f", 0, 2500, (0, 26, 52, 0), 5, 8, 0x3f, START, 90),
    ("s4_100_0x9f", 4, 100, (0, 1, 1, 0), 11, 2, 0x9f, CANCEL, 120),
    ("s1_1201_0xff", 1, 1201, None, 0, 13, 0xff, MENU, 260),
]


def plan(c, canary):
    name, ch, m, at, ev, line, mask, key, idle = c
    p = ["item 0", "zero", "map %d %d %s 1" % (ch, m, "%d %d %d %d" % at if at else "-1 0 0 0")]
    p += ["manual 1"]
    for k, t in PRE.get(name, []):
        p += ["press %d 1 29" % SELECT] * (t // 30) if k == SELECT else ["press %d 2 30" % k]
    out = [SELECT] + ([MENU] if not mask & 0x40 else []) + ([CANCEL] if not mask & 0x80 else [])
    for t in range(0, max(idle, 30), 30):  # keys the wait must not take
        p.append("press %d 1 29" % out[(t // 30) % len(out)])
    if not canary:
        p.append("press %d 2 40" % key)
    p += ["press %d 1 59" % SELECT] * 3
    return "\n".join(p) + "\n"


def run_case(c, out, ffd, canary):
    name, ch, m, at, ev, line, mask, key, idle = c
    b = "%s/%s%s" % (out, name, "_canary" if canary else "")
    open(b + ".plan", "w").write(plan(c, canary))
    env = dict(os.environ, SDL_VIDEODRIVER="offscreen", FFD_EVT_SWEEP=b + ".plan", FFD_EVT_COVER=b + ".cov", FFD_FIELD_TRACE=b + ".ft",
               FFD_DEFAULT_SETTINGS="1", FFD_ORIGINAL="1", LP_NUM_THREADS="0",
               ASAN_OPTIONS=os.environ.get("ASAN_OPTIONS", "") + ":detect_leaks=0", FFD_SAVE_DIR=b + ".save")
    os.makedirs(b + ".save", exist_ok=True)
    with open(b + ".log", "w") as log:
        rc = childproc.run([ffd, "--scene", "field", "--chapter", str(ch), "--map", str(m), "--auto-quit", "1000000000"],
                           env=env, stdout=log, stderr=subprocess.STDOUT, timeout=600).returncode
    bad = []
    if rc != 0:
        bad.append("the port ended with %s" % rc)
    tools = dict(os.environ, PYTHONPATH=ROOT + "/build/pylib:" + ROOT + "/tools/parity")
    with open(b + ".emu", "w") as log:
        childproc.run([sys.executable, ROOT + "/tools/parity/emu_fieldtick.py", ROOT + "/orig/android/lib/arm64-v8a/libjniproxy.so",
                       ROOT + "/orig/android/assets/main.obb", b + ".ft", "--items", b + ".rep"], env=tools, stdout=log,
                      stderr=subprocess.STDOUT, timeout=900)
    rep = open(b + ".rep").read().split() if os.path.exists(b + ".rep") else []
    if len(rep) < 4 or rep[2] != "0" or rep[3] not in ("-", "end", "connect"):
        bad.append("against the original: %s" % " ".join(rep)[:200] if rep else "no emulator report")
    # The event's line, tick by tick, from the port's trace (the original's agrees: the stacks are compared every tick).
    at_line, ended, trig = 0, None, 0
    for l in open(b + ".ft"):
        if l.startswith("I "):
            trig = int(l.split()[2], 16) | int(l.split()[4], 16)  # (the key word held / repeated this tick: PadWord's bits)
        elif l.startswith("T ") and ended is None:
            stacks = l.split("|")[1].split()
            # (the stack's line word is the waiting line + 1)
            on = any(s.split(":")[1].split(",")[2:4] == [str(ev), str(line + 1)] for s in stacks if ":" in s)
            if on:
                at_line += 1
            elif at_line:
                ended = (int(l.split()[1]), trig)
    if at_line < 10:
        bad.append("the event stood %d ticks on its KEY_INPUT line %d" % (at_line, line))
    elif ended is None:
        bad.append("the wait (mask %#x) never ended" % mask)
    elif not ended[1] & TRIG_BIT[key]:
        bad.append("the wait ended at tick %d without the pressed button's bit (key word %#x)" % ended)
    return name, at_line, ended, bad


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    out = args[0]
    ffd = sys.argv[sys.argv.index("--ffd") + 1] if "--ffd" in sys.argv else ROOT + "/build/release/ffd"
    canary = "--canary" in sys.argv
    only = sys.argv[sys.argv.index("--only") + 1] if "--only" in sys.argv else None
    jobs = int(sys.argv[sys.argv.index("--jobs") + 1]) if "--jobs" in sys.argv else len(CASES)
    os.makedirs(out, exist_ok=True)
    cases = [c for c in CASES if not only or c[0] == only]
    fails = 0
    with concurrent.futures.ThreadPoolExecutor(jobs) as ex:
        for name, at_line, ended, bad in ex.map(lambda c: run_case(c, out, ffd, canary), cases):
            if bad:
                fails += 1
                print("FAIL t55 %s: %s" % (name, "; ".join(bad)))
            else:
                print("ok   t55 %s: waited %d ticks on KEY_INPUT, ended at tick %d by the pad (key word %#x), 0 mismatches with the original"
                      % (name, at_line, ended[0], ended[1]))
    print("t55_cases: %d cases, %d failed%s" % (len(cases), fails, " (canary)" if canary else ""))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
