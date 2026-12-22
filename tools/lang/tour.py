#!/usr/bin/env python3
"""tour.py <out> [--built] [--canary] -- ENGLISH AFTER THE OTHER LANGUAGES (PHASE3.md M224): the Language row steps through all six languages and back
to English, in an open game and on the title; from then on every frame (menu pages, a talk with its window, the title and its pages) must be byte for
byte that of the same run without the steps. Each language must really have been drawn on the way (its name in the row).
--canary: the way back is one step short (French stays): must fail."""
import os
import sys
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import lang_run  # noqa: E402

NAMES = ["日本語", "Français", "简体中文", "繁體中文", "한국어"]


def steps(at, back):
    """five steps right, `back` steps left, 20 frames apart"""
    return ["%d press %s" % (at + 20 * i, k) for i, k in enumerate(["right"] * 5 + ["left"] * back)]


def field():
    out = lang_run.settings(3, ["down"] * 4)[:-1]  # (the row is reached at frame 320)
    out += ["600 press cancel"]
    f = 660
    for _ in range(9):  # (the top page's entries from Config on, each opened and left)
        out += ["%d press down" % f, "%d press confirm" % (f + 20), "%d press down" % (f + 50), "%d press cancel" % (f + 80), "%d press cancel" % (f + 110),
                "%d press menu" % (f + 140)]
        f += 200
    return out + ["%d quit" % f]


def talk():
    out = lang_run.settings(3, ["down"] * 4)[:-1] + ["600 press cancel", "660 press cancel", "730 key up down", "860 key up up"]
    return out + lang_run.every(1000, 1500, 30) + ["1520 quit"]


# name -> (arguments, replay, the row's frame, the first frame compared)
TOURS = {
    "field": ("--scene field --mute --map 400 --pos 16,30 --no-encounters --party 0,6,1,7 --magic 1,2,3", field(), 340, 590),
    "talk": ("--scene field --mute --map 400 --pos 16,30 --no-encounters", talk(), 340, 590),
    "title": ("--mute", ["340 press start", "420 press up", "450 press confirm", "480 press r", "490 press r", "500 press r", "510 press down", "520 press down",
                         "530 press down", "540 press down", "800 press cancel", "860 press down", "880 press confirm", "940 press cancel", "1000 press down",
                         "1020 press confirm", "1100 press confirm", "1500 quit"], 560, 790),
}


def main():
    a = sys.argv[1:]
    out, canary = os.path.abspath(a[0]), "--canary" in a
    if "--built" not in a:
        lang_run.build(lang_run.ROOT)
        lang_run.prepare_lock()

    def run(job):
        name, tour = job
        args, replay, at, _ = TOURS[name]
        if tour:
            replay = sorted(replay + steps(at, 4 if canary else 5), key=lambda x: int(x.split()[0]))
        d = os.path.join(out, "tour" if tour else "plain")
        os.makedirs(d, exist_ok=True)
        r = dict(name=name, args=args + " --size 854x480", replay=replay, env="")
        rc = lang_run.one(r, d, lang_run.ROOT, dict(FRAME_HASH=os.path.join(d, name + ".hash"), FFD_TEXT_LOG="1"), lang_run.SHIM)
        with open(os.path.join(d, name + ".hash")) as f:
            return rc, [x.split()[1] for x in f], open(os.path.join(d, name + ".log"), errors="replace").read()

    bad = 0
    with ThreadPoolExecutor(6) as ex:
        res = dict(zip([(n, t) for n in TOURS for t in (0, 1)], ex.map(run, [(n, t) for n in TOURS for t in (0, 1)])))
    for n, (_, _, at, first) in TOURS.items():
        (rc0, h0, _), (rc1, h1, log) = res[n, 0], res[n, 1]
        wrong = [i for i in range(first, max(len(h0), len(h1))) if i >= len(h0) or i >= len(h1) or h0[i] != h1[i]]
        missing = [x for x in NAMES if "drawn: %s\n" % x not in log]
        seen = len(set(h0[first:]))
        same = sum(x == y for x, y in zip(h0[at + 5:at + 100], h1[at + 5:at + 100]))
        fail = bool(rc0 or rc1 or wrong or missing or seen < 50 or same)
        bad += fail
        print("%s: tour %s: %d frames after the tour, %d differ (first %s), %d different pictures; languages not seen: %s; exit %d / %d" %
              ("FAIL" if fail else "ok  ", n, len(h0) - first, len(wrong), wrong[:1], seen, " ".join(missing) or "none", rc0, rc1))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
