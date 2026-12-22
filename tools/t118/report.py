#!/usr/bin/env python3
"""PHASE2.md T118 (Milestone 203): the sweep's report -- per run (sweep.py's results.txt and each run's game log):
the emulator's verdict, the drawing rules, and T118 (6)'s effect anchors read from the game's own end-of-field lines:
  "field: effect pictures: ... draw-check N anchors, M mismatches"   (every drawn effect key against its anchor record)
  "field: billboards on chara anchors: N drawn, M off their anchor"  (MtxGraphics3D::SetTransposeMatrix's callers, T70 (a))
plus "art-check MISSING" and "unhandled call" lines. Prints the totals, every finding and the "missing (listed)" charas.

usage: report.py <sweep out dir> [--fail-on-findings]  (exit 1 with --fail-on-findings when any run failed or an anchor is off)
"""
import glob
import os
import re
import sys
from collections import Counter


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 2
    out = argv[1]
    rows = [l.rstrip("\n") for l in open(os.path.join(out, "results.txt"))]
    tot = Counter()
    findings, listed = [], []
    for l in rows:
        tot["runs"] += 1
        tot["240"] += "@240" in l.split()[0]
        if "emu=MISMATCH" in l or "NO-TRACE" in l:
            findings.append("emu: " + l)
        if "draw=FAIL" in l:
            findings.append("draw: " + l)
        m = re.search(r"\| (\d+) frames, (\d+) charas drawn, (\d+) placed, (\d+) in 3D views", l)
        if m:
            for k, v in zip(("frames", "drawn", "placed", "3d"), map(int, m.groups())):
                tot[k] += v
    for path in sorted(glob.glob(os.path.join(out, "*.log"))):
        name = os.path.basename(path)[:-4]
        if name.endswith(("_off", "_stand", "_hidden")):
            continue
        text = open(path, errors="replace").read()
        for a, b in re.findall(r"draw-check (\d+) anchors, (\d+) mismatches", text):
            tot["effect anchors"] += int(a)
            if int(b):
                findings.append("effect anchors: %s: %s of %s off" % (name, b, a))
        for a, b in re.findall(r"billboards on chara anchors: (\d+) drawn, (\d+) off their anchor", text):
            tot["billboards"] += int(a)
            if int(b):
                findings.append("billboards: %s: %s of %s off their anchor" % (name, b, a))
        for m in re.findall(r"art-check MISSING [^\n]*", text):
            findings.append("art: %s: %s" % (name, m))
        if "unhandled call" in text:
            findings.append("unhandled: %s" % name)
    for path in sorted(glob.glob(os.path.join(out, "*.check"))):
        for l in open(path):
            if "missing (listed)" in l:
                listed.append(l.strip().replace("t118: ", ""))
    maps = {tuple(l.split()[0].split("@")[0].split(":")[:2]) for l in rows}
    print("t118 report: %d runs (%d at 240 Hz) on %d maps; %d frames, %d charas drawn, %d placed exactly, %d in 3D views; "
          "%d effect anchors, %d billboards checked; %d findings, %d charas listed as not drawn" % (
              tot["runs"], tot["240"], len(maps), tot["frames"], tot["drawn"], tot["placed"], tot["3d"], tot["effect anchors"],
              tot["billboards"], len(findings), len(listed)))
    for f in findings[:60]:
        print("t118 report: FINDING " + f)
    for f in listed[:40]:
        print("t118 report: listed " + f)
    return 1 if findings and "--fail-on-findings" in argv else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
