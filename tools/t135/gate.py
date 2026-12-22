#!/usr/bin/env python3
"""PHASE2.md T135 (Milestone 203): the past fixes' table (tools/t135/fixes.txt) -- every caller of every changed shared function has a
check that covers it, or a proof that the game cannot reach it, or the milestone that covers it next ("open:").

Checks per row: every "block:NAME" is a `block NAME` line of tools/run_tests.sh; every "step:TEXT" occurs in run_tests.sh; "sweep:t118"
needs block t118 and a non-empty tools/t118/sample.txt; "unreachable:WHY" needs a reason; a row with none of these is UNCOVERED.
Canary: FFD_T135_CANARY=drop drops the first row's coverage -> the gate must report it uncovered.
usage: gate.py [--expect-fail]   (prints the table's counts; exit 1 on an uncovered row or a name that does not exist)
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def main(argv):
    tests = open(os.path.join(ROOT, "tools/run_tests.sh")).read()
    blocks = set(re.findall(r"^block ([a-z0-9_]+)", tests, re.M))
    sample = os.path.join(ROOT, "tools/t118/sample.txt")
    have_sample = os.path.exists(sample) and any(l.strip() and not l.startswith("#") for l in open(sample))
    rows = [l.rstrip("\n") for l in open(os.path.join(ROOT, "tools/t135/fixes.txt")) if l.strip() and not l.startswith("#")]
    canary = os.environ.get("FFD_T135_CANARY") == "drop"
    bad, counts, opens = [], {"rows": 0, "covered": 0, "unreachable": 0, "open": 0}, []
    for i, row in enumerate(rows):
        p = [x.strip() for x in row.split(" | ")]
        if len(p) != 4:
            bad.append("row %d: %d columns, not 4: %s" % (i + 1, len(p), row[:80]))
            continue
        counts["rows"] += 1
        cov = [] if canary and i == 0 else p[3].split()
        ok = False
        for c in cov:
            kind, _, name = c.partition(":")
            if kind == "block":
                if name not in blocks:
                    bad.append("row %d (%s): block %s is not in run_tests.sh" % (i + 1, p[0], name))
                else:
                    ok = True
            elif kind == "step":
                if name.replace("_", " ") not in tests and name not in tests:
                    bad.append("row %d (%s): step %s is not in run_tests.sh" % (i + 1, p[0], name))
                else:
                    ok = True
            elif kind == "sweep":
                if name != "t118" or "t118" not in blocks or not have_sample:
                    bad.append("row %d (%s): sweep %s has no block / sample" % (i + 1, p[0], name))
                else:
                    ok = True
            elif kind == "unreachable":
                if len(name) < 10:
                    bad.append("row %d (%s): unreachable without a reason" % (i + 1, p[0]))
                else:
                    counts["unreachable"] += 1
            elif kind == "open":
                counts["open"] += 1
                opens.append("%s / %s: %s" % (p[0], p[2][:60], name))
            else:
                bad.append("row %d (%s): unknown coverage kind %s" % (i + 1, p[0], c))
        if ok:
            counts["covered"] += 1
        elif not any(c.startswith(("unreachable:", "open:")) for c in cov):
            bad.append("row %d (%s, %s): UNCOVERED caller %s" % (i + 1, p[0], p[1][:50], p[2][:60]))
    print("t135: %(rows)d callers of the fixed functions, %(covered)d covered by a check, %(unreachable)d with an unreachable part proved, "
          "%(open)d with an open part" % counts)
    for o in opens:
        print("t135: open " + o)
    for b in bad:
        print("t135: FAIL " + b)
    if "--expect-fail" in argv:
        if not bad:
            print("t135: CANARY did not fail")
            return 1
        print("t135: canary fails as it must (%d)" % len(bad))
        return 0
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
