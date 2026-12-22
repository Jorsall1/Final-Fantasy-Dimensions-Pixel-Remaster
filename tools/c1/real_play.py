#!/usr/bin/env python3
"""C1 over REAL PLAY (Milestone 215, G4b (2)): the replays' field frames against the original.

Each row below is one of run_tests.sh's field-trace replays (tick_run / shake_run and friends): the same start options and the same
replay script (its "screenshot" lines dropped), run by tools/c1/sweep.py's one() with FFD_SCRIPT_HELP=1 (as tick_run) and a C1 shot
every STEP ticks up to the script's quit, plus a SENTINEL shot after it (sweep.py's last shot is never reached: the run quits at it;
the sentinel makes every real shot one the run passes). Frames after the field part (a battle, a load) are "not reached": noted.

usage: real_play.py <test out dir (build/test)> <out dir> [--jobs N] [--step 50] [--only name,..] [--bin PATH] [--canary move|drop|tint]
  results: OUT/results.txt (sweep.py's lines, the key = <row index>), OUT/names.txt (index -> name); exit 1 when a run fails.
"""
import os
import sys
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import sweep  # noqa: E402

# name, chapter, map, the run's options (besides --scene field --chapter --map, which sweep.one gives), the replay script in TEST
ROWS = [
    ("tick_town", 0, 600, "", "tick_walk"),
    ("tick_world", 0, 1, "", "field"),
    ("tick_scene", 0, 400, "--pos 16,30", "tick_scene"),
    ("tick_stairs", 0, 600, "--flag 1:151=1 --start-event 7", "stairs"),
    ("tick_inn", 0, 505, "--start-event 9", "yes"),
    ("tick_encount", 0, 1, "", "encount_long"),
    ("tick_harbour", 0, 1100, "", "tick_confirm"),
    ("tick_fog_sunset", 11, 1, "", "tick_fog"),
    ("tick_fog_night", 3, 1, "", "tick_fog"),
    ("tick_menu", 0, 1, "", "tick_menu"),
    ("tick_wmap", 11, 1, "--flag 0:50=1 --item 418", "tick_wmap"),
    ("tick_t53_fly", 11, 400, "--pos 27,44 --flag 0:50=1 --item 418 --var 1:8=1 --var 1:9=222 --var 1:10=66", "t53_fly"),
    ("tick_help", 0, 301, "--start-event 1", "tick_help"),
    ("tick_party", 11, 500, "--start-event 24", "tick_party"),
    ("tick_shop", 0, 507, "--start-event 2 --gil 500 --item 21", "tick_shop"),
    ("tick_rest", 0, 505, "--start-event 9 --hp 0:5", "yes"),
    ("shake_list", 10, 432, "--start-event 14", "shake_60l"),
    ("shake_charas", 8, 1140, "--start-event 17", "shake_60l"),
    ("shake_three", 1, 1001, "--start-event 3", "shake_60"),
    ("shake_drift", 1, 1100, "--start-event 11", "shake_60"),
    ("shake_tilted", 14, 1, "--start-event 11", "shake_60"),
    ("shake_tilted_charas", 0, 3100, "--start-event 11", "shake_60"),
    ("shake_all", 0, 300, "--start-event 4", "shake_240"),
    ("t89_60", 0, 1, "--member-word 0:0x120:1", "t89_60"),
]


def arg(argv, k, d):
    return argv[argv.index(k) + 1] if k in argv else d


def main(argv):
    if len(argv) < 3:
        print(__doc__)
        return 2
    test, out = argv[1], os.path.abspath(argv[2])
    os.makedirs(out + "/scripts", exist_ok=True)
    jobs, step = int(arg(argv, "--jobs", "12")), int(arg(argv, "--step", "50"))
    only = set(arg(argv, "--only", "").split(",")) - {""}
    binary, canary = arg(argv, "--bin", os.path.join(sweep.ROOT, "build/debug/ffd")), arg(argv, "--canary", "")
    os.environ["FFD_SCRIPT_HELP"] = "1"
    work = []
    with open(out + "/names.txt", "w") as nm:
        for i, (name, ch, mp, opts, script) in enumerate(ROWS):
            nm.write("%d %s\n" % (i, name))
            if only and name not in only:
                continue
            lines = [l for l in open(os.path.join(test, script + ".txt")) if " screenshot " not in l]
            quit_at = min(int(l.split()[0]) for l in lines if l.split()[1:2] == ["quit"])
            path = "%s/scripts/%s.txt" % (out, name)
            with open(path, "w") as f:
                f.writelines(lines)
            shots = list(range(step, quit_at, step)) + [quit_at + 100]
            work.append(((ch, mp, i, "-", (opts + " --replay " + path).strip()), shots, name))
    failed = 0
    with ThreadPoolExecutor(jobs) as ex, open(out + "/results.txt", "a") as res:
        for (line, bad), (_r, _s, name) in zip(ex.map(lambda w: sweep.one(w[0], out, w[1], canary, binary), work), work):
            res.write("%s %s\n" % (name, line))
            res.flush()
            failed += bad
            print("c1 real: %s %s" % (name, line[:300]), flush=True)
    print("c1 real play: %d replays, %d failing%s" % (len(work), failed, " (canary %s)" % canary if canary else ""))
    return 1 if failed or not work else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
