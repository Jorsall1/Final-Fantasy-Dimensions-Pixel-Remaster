#!/usr/bin/env python3
"""check_flash.py -- no flash between maps (PHASE2.md P9, Milestone 129).

Reads the frame logs of FFD_COVER_LOG: "<tick> <fraction> <brightness> <spread> <main mode> [<field: mode, next mode, map loads, map, the fade
block's state type mode colour counter length, the flash counter, m w b e>]". A frame is covered when it is one colour all over (spread <= 6).
A flash = a picture for at most LIMIT ticks between two covers, in a field frame without the script's own FLASH, a battle, a message or the menu.

T140 (Milestone 201), the DIP rule, over every frame (battles and white covers too): a run of frames shorter than LIMIT ticks that
are not near a cover (one colour within NEAR, at white >= 235 or black <= 20), between two near-cover frames of the same colour, whose
first and last frames jump more than JUMP from the covers beside them -- a picture for a moment inside a white or black hand-over (the encounter's last tick).
The script's own FLASH is left out as above.

usage: check_flash.py [--expect-flash] [--list] <log> ...     exit 1 when a log has a flash (--expect-flash, the canary: when none has)
"""
import sys

LIMIT, EVEN = 4, 6
NEAR, JUMP = 20, 64


def colour(mean, spread):
    if spread > NEAR or 20 < mean < 235:
        return None
    return "white" if mean >= 235 else "black"


def dips(path):
    """T140: -> [(first tick, ticks, the cover's colour, the farthest brightness)]"""
    out, last, run = [], None, []
    for _, tick, mean, spread, f in frames(path):
        if mean < 0:
            continue
        c = colour(mean, spread)
        if c is None:
            run.append((tick, mean, len(f) >= 12 and int(f[10]) > 0))
            continue
        if last and run and last[0] == c and run[-1][0] - run[0][0] < LIMIT and not any(o for _, _, o in run):
            far = max(run, key=lambda r: abs(r[1] - last[1]))[1]
            # (cut out of the cover and cut back into it: a fade's own steps out of or into a cover are smaller than JUMP)
            if abs(run[0][1] - last[1]) > JUMP and abs(run[-1][1] - mean) > JUMP:
                out.append((run[0][0], run[-1][0] - run[0][0] + 1, c, far))
        last, run = (c, mean), []
    return out


def frames(path):
    for line in open(path, errors="replace"):
        w = line.split()
        if len(w) < 5 or not line.endswith("\n"):
            continue
        yield int(w[0]) + float(w[1]), int(w[0]), float(w[2]), int(w[3]), w[5:]


def flashes(path):
    """-> (frames, covers, map loads, [(first tick, ticks, brightest, maps)])"""
    out, n, covers, loads = [], 0, 0, set()
    bare, after_cover, own = [], False, False
    for _, tick, mean, spread, f in frames(path):
        n += 1
        if len(f) >= 12:
            loads.add(f[2])
        if spread <= EVEN:
            covers += 1
            if bare and after_cover and not own and bare[-1][0] - bare[0][0] < LIMIT:
                out.append((bare[0][0], bare[-1][0] - bare[0][0] + 1, max(b[1] for b in bare), sorted({b[2] for b in bare})))
            # (the white of the script's FLASH is no cover)
            bare, after_cover, own = [], len(f) < 12 or int(f[10]) == 0, False
            continue
        if len(f) < 12 or int(f[10]) > 0 or any(c in f[11] for c in "mwb"):
            own = True
        bare.append((tick, mean, f[3] if len(f) >= 12 else "-"))
    return n, covers, len(loads), out


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    expect, total, seen = "--expect-flash" in sys.argv, 0, [0, 0, 0]
    for path in args:
        n, covers, loads, out = flashes(path)
        seen = [seen[0] + n, seen[1] + covers, seen[2] + max(loads - 1, 0)]
        total += len(out)
        d = dips(path)
        total += len(d)
        for t, k, c, m in d[:6] if not expect or "--list" in sys.argv else []:
            print("flash: %s tick %d, %d ticks, a picture (brightness %.1f) inside a %s cover (T140)" % (path.rsplit("/", 1)[-1], t, k, m, c))
        for t, k, m, maps in out[:6] if not expect or "--list" in sys.argv else []:
            print("flash: %s tick %d, %d ticks, brightness %.1f, map %s" % (path.rsplit("/", 1)[-1], t, k, m, "/".join(maps)))
    print("check_flash: %d logs, %d frames, %d covered, %d map changes, %d flashes" % (len(args), *seen, total))
    return (total == 0) if expect else (total > 0)


if __name__ == "__main__":
    sys.exit(int(main()))
