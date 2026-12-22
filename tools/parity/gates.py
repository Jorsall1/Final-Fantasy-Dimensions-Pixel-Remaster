#!/usr/bin/env python3
"""gates.py SUITE LOG -- check every path gate ("emu_<x>: <key> N" -ge T) that tools/run_tests.sh's suite_<SUITE>()
asserts, against one harness log, all at once (CLAUDE.md "Rare-path test cases"). Exit 1 if any gate is low."""
import re
import sys


def main():
    suite, logf = sys.argv[1:3]
    src = open("tools/run_tests.sh").read()
    i = src.index("suite_%s() {" % suite)
    j = src.index("\n    }\n", i)
    blk = src[i:j].replace("\\\n", " ")
    log = open(logf).read()
    bad = n = 0
    keys = None
    for line in blk.split("\n"):
        m = re.search(r"for k in (.+?); do", line)
        if m:
            keys = m.group(1).split()
            continue
        t = re.search(r'grep -oP "(emu_\w+): (\$k|\w+) \\K\[0-9\]\+".*?-ge (\d+) \]\]', line)
        if not t:
            continue
        tag, key, th = t.group(1), t.group(2), int(t.group(3))
        for k in (keys if key == "$k" else [key]):
            n += 1
            mm = re.search(r"%s: %s (\d+)" % (re.escape(tag), re.escape(k)), log)
            v = int(mm.group(1)) if mm else -1
            if v < th:
                print("LOW %s %s %d < %d" % (tag, k, v, th))
                bad += 1
        if key == "$k":
            keys = None
    print("gates: %d checked, %d low" % (n, bad))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
