#!/usr/bin/env python3
"""pool_mem.py -- the memory of run_tests.sh's pool, block by block (T134 (b), Milestone 196).

  pool_mem.py <groups-file> <out-file> <parent-pid> [interval]

Every second: the pids the pool runs (its <groups-file>, one line of pids, the blocks' / suites' subshells), every process under each of
them (by parent pid: `timeout` puts each ffd into a process group of its own, so the group is not the block), and each tree's private
memory (statm resident - shared = anonymous pages: what MemAvailable loses; ASan's shadow and llvmpipe's buffers are anonymous). Writes
<out-file> ("pid now_mb peak_mb" per block seen, the peak over the block's whole run) by rename; ends when <parent-pid> ends.
Memory is not a test result: this only feeds the pool's start rule and build/test_times' third column."""
import os
import sys
import time

PAGE_MB = os.sysconf("SC_PAGE_SIZE") / 1048576.0


def tree():
    """pid -> (ppid, private MB) for every process."""
    out = {}
    for d in os.listdir("/proc"):
        if not d.isdigit():
            continue
        try:
            with open("/proc/%s/stat" % d) as f:
                s = f.read()
            ppid = int(s[s.rindex(")") + 2:].split()[1])
            with open("/proc/%s/statm" % d) as f:
                m = f.read().split()
            out[int(d)] = (ppid, max(0, int(m[1]) - int(m[2])) * PAGE_MB)
        except (OSError, ValueError, IndexError):
            pass  # (ended while read)
    return out


def main(a):
    groups, outf, parent = a[0], a[1], int(a[2])
    step = float(a[3]) if len(a) > 3 else 1.0
    peak = {}
    while True:
        try:
            os.kill(parent, 0)
        except OSError:
            return 0
        try:
            with open(groups) as f:
                roots = [int(x) for x in f.read().split()]
        except (OSError, ValueError):
            roots = []
        procs = tree()
        kids = {}
        for p, (pp, _) in procs.items():
            kids.setdefault(pp, []).append(p)
        for r in list(peak):  # (a block the pool no longer runs: dropped, so a reused pid starts at 0)
            if r not in roots:
                del peak[r]
        now = {}
        for r in roots:
            tot, todo, seen = 0.0, [r], set()
            while todo:
                p = todo.pop()
                if p in seen or p not in procs:
                    continue
                seen.add(p)
                tot += procs[p][1]
                todo.extend(kids.get(p, ()))
            if seen:
                now[r] = tot
                peak[r] = max(peak.get(r, 0.0), tot)
        tmp = outf + ".tmp"
        with open(tmp, "w") as f:
            for r in sorted(peak):
                f.write("%d %d %d\n" % (r, now.get(r, 0), peak[r]))
        os.replace(tmp, outf)
        time.sleep(step)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
