#!/usr/bin/env python3
"""t85_check.py -- T85 (Milestone 178): the walk on foot after getting off a vehicle is as fast as before boarding.

Reads a run's log with FFD_SPEED_LOG=1 ("speed: tick T map M cell X,Y s30 . sb8 . len L at A act C ...") and the script button
lines ("field: script button 0 pressed": the first = boarding, the last = getting off). The walk cells (act 2, their first tick
at == 1) before the boarding and after the getting off must all take the same ticks a cell (len), and both must exist.

usage: t85_check.py <log> [--expect-fail] [--before-log <log0>]

T137 (Milestone 197): --before-log <log0>: the ride was boarded in an EARLIER run (log0: walk before its first press, then a Quick
Save / Save while riding); <log> is the run that Resumed / Loaded on the ride: its walk after its last press (the get-off, one press
is enough) must take the same ticks a cell as log0's walk before the boarding.
"""
import re
import sys


RX = re.compile(r"^speed: tick (\d+) map (\d+) cell (\d+),(\d+) s30 (-?\d+) sb8 (-?\d+) len (\d+) at (\d+) act (\d+)")


def walks(path):
    """(T137) the walk cells' lens before the first script-button press of a run, and the presses"""
    out, presses = [], 0
    for ln in open(path, errors="replace").read().splitlines():
        if ln.startswith("field: script button 0 pressed"):
            presses += 1
            continue
        m = RX.match(ln)
        if m and not presses and int(m.group(9)) == 2 and int(m.group(8)) == 1:
            out.append(int(m.group(7)))
    return out, presses


def walks_after(lines, rx):
    """(T137) the walk cells' lens after the last script-button press"""
    last = max((i for i, x in enumerate(lines) if x.startswith("field: script button 0 pressed")), default=None)
    if last is None:
        return []
    out = []
    for ln in lines[last + 1:]:
        m = rx.match(ln)
        if m and int(m.group(9)) == 2 and int(m.group(8)) == 1:
            out.append(int(m.group(7)))
    return out


def main():
    path = sys.argv[1]
    expect_fail = "--expect-fail" in sys.argv[2:]
    before_log = sys.argv[sys.argv.index("--before-log") + 1] if "--before-log" in sys.argv else None
    presses = 0
    before, after = [], []
    rx = re.compile(r"^speed: tick (\d+) map (\d+) cell (\d+),(\d+) s30 (-?\d+) sb8 (-?\d+) len (\d+) at (\d+) act (\d+)")
    last_press_line = None
    lines = open(path, errors="replace").read().splitlines()
    for i, ln in enumerate(lines):
        if ln.startswith("field: script button 0 pressed"):
            presses += 1
            last_press_line = i
    first_press = next((j for j, x in enumerate(lines) if x.startswith("field: script button 0 pressed")), None)
    for i, ln in enumerate(lines):
        if ln.startswith("field: script button 0 pressed"):
            continue
        m = rx.match(ln)
        if not m:
            continue
        ln68, at, act = int(m.group(7)), int(m.group(8)), int(m.group(9))
        if act != 2 or at != 1:
            continue
        if first_press is not None and i < first_press:
            before.append(ln68)
        elif last_press_line is not None and i > last_press_line and presses >= 2:
            after.append(ln68)
    if before_log:  # (T137) the walk before the boarding is in the earlier run; here every walk after the get-off counts
        b2, _ = walks(before_log)
        before, after = b2, walks_after(lines, rx)
        ok = presses >= 1 and before and after and len(set(before + after)) == 1
    else:
        ok = presses >= 2 and before and after and len(set(before + after)) == 1
    print("t85: %d presses, walk before %s, after %s: %s" % (
        presses, sorted(set(before)), sorted(set(after)), "same speed" if ok else "DIFFERENT"))
    if expect_fail:
        if ok:
            print("t85: the canary passed")
            return 1
        print("t85: canary failed as it must")
        return 0
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
