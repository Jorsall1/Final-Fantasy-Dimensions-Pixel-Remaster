#!/usr/bin/env python3
"""check_t89.py -- T89 (Milestone 179): the poison step's green flash is drawn, on the original's ticks, on every rendered frame of them.

  check_t89.py LOG HZ [PNG ...]
      LOG: a run with FFD_FLASH_LOG=1 ("field: step flash <argb> tick T" for each drawn frame of the verified DrawMoveTriggerDamage's
      FillScreen(0x00800040); "audio: se 12" = the verified StepDamage's poison damage on that tick). Checks: at least two flashes;
      one flash tick per poison damage; each flash tick drawn on HZ / 30 frames (every rendered frame of that tick).
      PNG: screenshots of consecutive frames around one flash: the tinted ones (mean red more than 10 below the median) are exactly
      HZ / 30 frames, and their mean colour is the untinted mean blended with 0x008000 at 0x40 / 255 (within 2 per channel).
Canary: FFD_T89_CANARY=off (the trigger host's old false) -> no flash -> fails."""
import collections, re, sys

from PIL import Image


def mean(path):
    im = Image.open(path).convert("RGB").resize((64, 36))
    px = list(im.getdata())
    n = len(px)
    return tuple(sum(p[c] for p in px) / n for c in range(3))


def main(argv):
    if len(argv) < 3:
        print(__doc__)
        return 2
    log, hz, pngs = argv[1], int(argv[2]), argv[3:]
    per = hz // 30
    ticks = collections.Counter()
    se = 0
    for line in open(log, errors="replace"):
        m = re.match(r"field: step flash ([0-9a-f]{8}) tick (\d+)$", line.strip())
        if m:
            if m.group(1) != "00800040":
                print("FAIL t89: flash colour %s" % m.group(1))
                return 1
            ticks[int(m.group(2))] += 1
        elif line.startswith("audio: se 12"):
            se += 1
    bad = 0
    if len(ticks) < 2 or len(ticks) != se:
        print("FAIL t89: %d flash ticks for %d poison steps (SE 12)" % (len(ticks), se))
        bad += 1
    for t, n in sorted(ticks.items()):
        if n != per:
            print("FAIL t89: tick %d flashed on %d frames, want %d" % (t, n, per))
            bad += 1
    if pngs:
        cols = [mean(p) for p in pngs]
        reds = sorted(c[0] for c in cols)
        med = reds[len(reds) // 2]
        tinted = [i for i, c in enumerate(cols) if c[0] < med - 10]
        plain = [c for i, c in enumerate(cols) if i not in tinted]
        if len(tinted) != per:
            print("FAIL t89: %d tinted frames among %d screenshots, want %d" % (len(tinted), len(pngs), per))
            bad += 1
        elif plain:
            base = tuple(sum(c[k] for c in plain) / len(plain) for k in range(3))
            a = 0x40 / 255.0
            want = tuple(base[k] * (1 - a) + (0, 128, 0)[k] * a for k in range(3))
            for i in tinted:
                if any(abs(cols[i][k] - want[k]) > 2 for k in range(3)):
                    print("FAIL t89: %s mean %s, want %s" % (pngs[i], tuple(round(v, 1) for v in cols[i]), tuple(round(v, 1) for v in want)))
                    bad += 1
    print("t89: %d flash ticks (%s), %d frames each at %d Hz, %d poison steps; %d screenshots%s" %
          (len(ticks), " ".join(map(str, sorted(ticks))), per, hz, se, len(pngs), ": FAILED" if bad else ": passed"))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
