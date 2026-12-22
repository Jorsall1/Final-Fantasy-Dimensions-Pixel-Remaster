#!/usr/bin/env python3
"""relock.py -- Guard G1 (Milestone 99): update tools/parity/verified.lock after a passing full-size harness run.

usage: tools/relock.py <function>...      relock these VERIFIED functions (name or file::name#k)
       tools/relock.py --harness emu_efc  relock every VERIFIED function its lock / tag assigns to emu_efc
       tools/relock.py --prune            drop lock entries that are no longer VERIFIED definitions
       tools/relock.py --all --force      (bootstrap only) lock every VERIFIED function as it is

       tools/relock.py --snapshot <file>   (run_tests.sh) write every VERIFIED function's normalized-body hash

A function is relocked only if its harness's last run_tests.sh suite run (build/test/suites/suite_<name>.*) ran at
full size (.mode = 0), did not fail, and ran on exactly the function's current body: the suite's .bodies snapshot
(the normalized-body hashes when the run started: // comments dropped, whitespace collapsed) holds the same hash
(S1, Milestone 101: by content, not by the file's mtime, so comment-only edits need no full-size rerun). --force skips
that evidence check (state the reason in the milestone summary). check_rand is checked by run_tests.sh section 6b
(build/test/check_rand.ok is not tracked): it needs --force.
"""
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import parity_inventory as pi  # noqa: E402

SUITES = os.path.join(pi.ROOT, "build", "test", "suites")


def evidence(harness, rel, key, digest):
    """None if the harness ran at full size and passed after `rel` changed, else the reason it cannot relock."""
    if not harness.startswith("emu_"):
        return "%s has no run_tests.sh suite (use --force)" % harness
    suite = "suite_" + harness[4:]
    out, mode = os.path.join(SUITES, suite + ".out"), os.path.join(SUITES, suite + ".mode")
    if not os.path.exists(out) or not os.path.exists(mode):
        return "%s has not run (tools/run_tests.sh with FAST_FULL=%s)" % (suite, suite)
    if open(mode).read().strip() != "0":
        return "%s last ran at FAST size (rerun with FAST_FULL=%s)" % (suite, suite)
    if os.path.exists(os.path.join(SUITES, suite + ".fail")):
        return "%s failed in its last run" % suite
    bodies = os.path.join(SUITES, suite + ".bodies")
    if not os.path.exists(bodies):
        return "%s has no .bodies snapshot (rerun with FAST_FULL=%s)" % (suite, suite)
    with open(bodies) as f:
        snap = json.load(f)
    if snap.get(key) != digest:
        return "%s ran on another body of this function (rerun with FAST_FULL=%s)" % (suite, suite)
    return None


def main(argv):
    force = "--force" in argv
    args = [a for a in argv if a != "--force"]
    rows, _ = pi.scan()
    verified = {r[6]: r for r in rows if r[4] == "VERIFIED"}
    lock = pi.read_lock()
    if len(args) == 2 and args[0] == "--snapshot":
        with open(args[1], "w") as f:
            json.dump({k: r[7] for k, r in verified.items()}, f)
        print("relock: snapshot of %d VERIFIED bodies" % len(verified))
        return 0
    if args == ["--prune"]:
        gone = sorted(set(lock) - set(verified))
        for k in gone:
            del lock[k]
        pi.write_lock(lock)
        print("relock: pruned %d entries" % len(gone))
        return 0
    if args == ["--all"]:
        if not force:
            print("relock: --all needs --force (bootstrap only)")
            return 2
        pick = list(verified.values())
    elif len(args) == 2 and args[0] == "--harness":
        pick = [r for k, r in verified.items() if lock.get(k, (None, r[8]))[1] == args[1] or r[8] == args[1]]
    elif args:
        pick = [r for k, r in verified.items() if r[2] in args or k in args or r[2].split("::")[-1] in args]
    else:
        print(__doc__)
        return 2
    if not pick:
        print("relock: no VERIFIED function matches %s" % " ".join(args))
        return 1
    bad = 0
    for r in pick:
        harness = lock[r[6]][1] if r[6] in lock and r[8] == "unknown" else r[8]
        why = None if force else evidence(harness, r[0], r[6], r[7])
        if why:
            print("relock: %s:%d %s not relocked: %s" % (r[0], r[1], r[2], why))
            bad += 1
            continue
        lock[r[6]] = (r[7], harness)
    pi.write_lock(lock)
    print("relock: %d relocked, %d refused" % (len(pick) - bad, bad))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
