#!/usr/bin/env python3
"""leaf_runs.py -- which small functions of the original run for real inside the parity harnesses (Milestone 114).

Many small functions (a getter, a vector operator, the string tables' unpacking) have no port function of their own: the port writes
them inside their callers, and the callers' harness compares the results. This tool proves it: with FFD_LEAF_LOG set, emu_core
records which instructions of the listed functions ran in a harness (a function the harness replaces runs none of them). One that ran
every instruction in a harness that passed is verified inside its callers: tools/parity/leaf_runs.txt, read by fmap_status.py.

usage: leaf_runs.py --list <file>       the functions to watch (not yet verified, at most 130 instructions)
       leaf_runs.py --collect <folder>  the logs of the runs -> tools/parity/leaf_runs.txt
"""
import collections
import glob
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
import fmap_status as fm  # noqa: E402

OUT = os.path.join(HERE, "leaf_runs.txt")


def wanted():
    _, rows = fm.load()
    st = fm.statuses(rows, leaves=False)
    return {a: (size, name.strip("`")) for _, a, size, name, _, _ in rows
            if 8 <= size <= 520 and st[a].startswith(("not started", "GLUE", "GUESS", "PORTED"))}


def main(argv):
    want = wanted()
    if "--list" in argv:
        with open(argv[argv.index("--list") + 1], "w") as f:
            for a, (size, _) in sorted(want.items()):
                f.write("%x %x\n" % (a, a + size))
        print("leaf_runs: %d functions to watch" % len(want))
        return 0
    folder = argv[argv.index("--collect") + 1]
    seen = collections.defaultdict(lambda: collections.defaultdict(set))
    for path in glob.glob(os.path.join(folder, "*.*")):
        name = os.path.basename(path).rsplit(".", 1)[0]
        for ln in open(path):
            w = ln.split()
            seen[int(w[0], 16)][name].update(int(x, 16) for x in w[1:])
    n = 0
    with open(OUT, "w") as f:
        f.write("# tools/parity/leaf_runs.py --collect: <address> <instructions> <function>: the harnesses whose runs take every instruction\n")
        for a, (size, name) in sorted(want.items()):
            full = sorted(h for h, got in seen.get(a, {}).items() if len(got) == size // 4)
            if full:
                f.write("%x %d %s: %s\n" % (a, size // 4, name, " ".join(full[:4])))
                n += 1
    print("leaf_runs: %d of %d functions run whole inside a harness" % (n, len(want)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
