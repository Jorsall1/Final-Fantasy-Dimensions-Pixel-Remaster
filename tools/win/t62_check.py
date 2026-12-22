#!/usr/bin/env python3
"""t62_check.py -- T62 (Milestone 173): one long run on the PC (tools/win/t62_measure.sh), the game's frame log against what reached the screen.

Reads a run folder: frames.csv (--frame-log: present_ms = the frame's start from the loop's start, measured_ms = since the frame before),
game.log (the refresh rate, the frame log's origin on the performance counter, the scene changes "pacing: scene <key> from <ms>", the logic's
ticks per second "pacing: clock"), probe.dxgi.times (capture_probe.exe: per picture Windows put on the screen its present counter, the presents
it stands for, changed or not).

  calibration  of the game's frames (outside loading moments) the share the probe saw as its own present (one counter value each), the share
               Windows reported (the presents' sum: AccumulatedFrames) -- the probe's reach, the gates below use the pictures it saw singly;
  gates        outside loading moments (100 ms before a map load / battle in / out .. 1.5 s after; a battle's in from the encounter's
               transition on: ModeBattlePause's ~35 ticks before it):
               (1) no frame over the rule's interval + 1 refresh (the rule's interval: one refresh uncapped, n refreshes for a cap);
               (2) >= 99 % of frames within 1 ms of the rule's interval;
               (3) the screen in step with the game: no gap between two pictures the probe saw singly over the interval + 1 refresh without a
                   game frame over the interval + half a refresh at that time (the counter places both on one clock);
               (4) each loading moment's longest frame printed, under 250 ms; (5) the logic at 30.00 +- 0.05 ticks a second.
usage: t62_check.py FOLDER --cap uncapped|60|120     exit 1 when a gate fails"""
import argparse
import csv
import os
import re
import sys

ap = argparse.ArgumentParser()
ap.add_argument("folder")
ap.add_argument("--cap", required=True)
o = ap.parse_args()
F = o.folder
log = open(os.path.join(F, "game.log"), errors="replace").read().replace("\r", "")
m = re.search(r"display ([\d.]+)", log)
hz = float(m.group(1)) if m else 0.0
m = re.search(r"pacing: frame log origin counter (\d+) freq (\d+) at ([\d.]+) s", log)
if not hz or not m:
    print("t62 %s: no refresh rate or no counter origin in the log: FAIL" % F)
    sys.exit(1)
origin, freq, t0 = int(m.group(1)), int(m.group(2)), float(m.group(3))
one = 1000.0 / hz
interval = one if o.cap == "uncapped" else one * max(1, round(hz / float(o.cap)))
scenes = [(float(t), k) for k, t in re.findall(r"pacing: scene (.+?) from ([\d.]+) ms", log)]
loads, last_map = [], None
for t, k in scenes:  # (a map load or the battle's in / out; the menu is no loading moment)
    mp = re.search(r"map (\S+)", k)
    key = (mp.group(1) if mp else None, "battle" in k)
    if last_map is not None and key != last_map:
        loads.append((t, k))
        if key[1] and not last_map[1]: loads.append((t - 1400.0, k + " (the encounter's transition before it)"))
    last_map = key
rows = [r for r in csv.DictReader(open(os.path.join(F, "frames.csv"), newline=""))]
fr = [(float(r["present_ms"]), float(r["measured_ms"])) for r in rows]
fr = [f for f in fr if f[0] >= 1500.0]  # (the window's first 1.5 s: it opens, the first pictures)
in_load = lambda t: any(a - 100.0 <= t <= a + 1500.0 for a, _ in loads)
calm = [f for f in fr if not in_load(f[0])]
bad = []
# (1) / (2)
late = [f for f in calm if f[1] > interval + one + 0.5]
near = 100.0 * sum(abs(f[1] - interval) <= 1.0 for f in calm) / max(1, len(calm))
if late: bad.append("%d frames over the interval + 1 refresh (worst %.2f ms at %.0f ms)" % (len(late), max(f[1] for f in late), max(late, key=lambda f: f[1])[0]))
if near < 99.0: bad.append("only %.2f %% within 1 ms of %.3f ms" % (near, interval))
# the probe's pictures on the game's clock (ms from the loop's start)
pics = []
for line in open(os.path.join(F, "probe.dxgi.times")):
    p = line.split()
    if p[0] == "freq":
        pfreq = int(p[1])
        continue
    pics.append((((int(p[1]) - origin) / pfreq - t0) * 1000.0, int(p[2]), int(p[3])))
pics = [q for q in pics if fr and fr[0][0] <= q[0] <= fr[-1][0]]
calm_pics = [q for q in pics if not in_load(q[0])]
seen_single = sum(1 for q in calm_pics if q[1] == 1)
presents = sum(q[1] for q in calm_pics)
span_frames = len(calm)
cal = (100.0 * seen_single / max(1, span_frames), 100.0 * presents / max(1, span_frames))
# (3) screen gaps the game does not have
gaps, unmatched = 0, []
starts = [f[0] for f in fr]
for a, b in zip(pics, pics[1:]):
    if b[1] != 1 or in_load(b[0]): continue
    if b[0] - a[0] > interval + one + 0.5:
        gaps += 1
        lo, hi = a[0] - 2 * interval - 2.0, b[0] + 2.0
        if not any(lo <= t <= hi and d > interval + one * 0.5 for t, d in fr): unmatched.append((a[0], b[0] - a[0]))
if unmatched: bad.append("%d screen gaps the game's frames do not have (first at %.0f ms: %.2f ms)" % (len(unmatched), unmatched[0][0], unmatched[0][1]))
# (4) loading moments
moments = []
for a, k in loads:
    w = [f[1] for f in fr if a - 100.0 <= f[0] <= a + 1500.0]
    worst = max(w) if w else 0.0
    moments.append("%s @%.0f ms: longest %.1f ms" % (k, a, worst))
    if worst > 250.0: bad.append("loading moment %s: %.1f ms" % (k, worst))
# (5) the logic's rate
m = re.search(r"pacing: clock ([\d.]+)", log)
clock = float(m.group(1)) if m else 0.0
if abs(clock - 30.0) > 0.05: bad.append("the logic at %.3f ticks a second" % clock)
print("t62 %s: %.0f Hz, interval %.3f ms; %d frames (%d calm), %.2f %% within 1 ms, %d over interval + 1 refresh; probe: %d pictures, "
      "calibration %.1f %% of the game's frames seen singly, %.1f %% reported; %d screen gaps, %d not in the game's log; logic %.3f ticks/s" % (
          os.path.basename(F.rstrip("/")), hz, interval, len(fr), len(calm), near, len(late), len(pics), cal[0], cal[1], gaps, len(unmatched), clock))
for x in moments: print("  loading: " + x)
srt = sorted((f[1] for f in calm), reverse=True)[:5]
print("  worst calm frames: " + ", ".join("%.2f" % x for x in srt))
for b in bad: print("  FAIL " + b)
print("t62 %s: %s" % (os.path.basename(F.rstrip("/")), "FAILED" if bad else "passed"))
sys.exit(1 if bad else 0)
