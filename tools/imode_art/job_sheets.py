#!/usr/bin/env python3
"""job_sheets.py -- PHASE2.md T30 (Milestone 154): every hero x job drawn from i-mode's RIGHT sheet.

  job_sheets.py ART.txt [--picture OUT.png]
      ART.txt = ffd --dump-art-sources (the live loader's answer for every picture of main.obb: name, kind, source, ...).
      For each hero (colour set 0..7) and each job picture Android has for them (fldchr<job>_<set>.dat, the field / battle sheet, and
      fldchr<job>_<set>_1.dat, the battle poses), the live source must be:
        - the sheet of PHASE2.md T30's table ("THE ANSWER": the men's 030 032 034 039 036 037 038 + 040.. / 041..; the women Sarah (3),
          Alba (5), Diana (6): 031 033 035 005 036 037 038 + 123 126 143 144 145 (light) / 124 132 135 142 146 (dark)), in the hero's set;
        - a file with the pixels most builds have for that sheet and set (chapter 3's z11_142_pal5 is another hero's colours).
      --picture: every hero's jobs side by side (the first pose cell of each live sheet), for the summary.
Canary: run the dump with FFD_ART_CANARY=jobsheet (a woman's Red Mage = 039) -> must fail."""
import collections, glob, os, re, sys

from PIL import Image

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
HEROES = [("Sol", 0, "L", "m"), ("Aigis", 1, "L", "m"), ("Dusk", 2, "L", "m"), ("Sarah", 3, "L", "f"),
          ("Nacht", 4, "D", "m"), ("Alba", 5, "D", "f"), ("Diana", 6, "D", "f"), ("Glaive", 7, "D", "m")]
ANDROID = [30, 32, 34, 39, 36, 37, 38]
LATE_ANDROID = {"L": [40, 42, 44, 46, 48], "D": [41, 43, 45, 47, 49]}
BASE = {"m": [30, 32, 34, 39, 36, 37, 38], "f": [31, 33, 35, 5, 36, 37, 38]}
LATE = {("L", "m"): [40, 42, 44, 46, 48], ("L", "f"): [123, 126, 143, 144, 145],
        ("D", "m"): [41, 43, 45, 47, 49], ("D", "f"): [124, 132, 135, 142, 146]}
JOBS = {"L": ["Warrior", "Monk", "Thief", "Red Mage", "White Mage", "Black Mage", "Summoner", "Dragoon", "Bard", "Memorist", "Paladin", "Seer"],
        "D": ["Warrior", "Monk", "Thief", "Red Mage", "White Mage", "Black Mage", "Summoner", "Ranger", "D. Knight", "Dancer", "Ninja", "Magus"]}


def pixels(path):
    return Image.open(path).convert("RGBA").tobytes()


def majority(sheet, pal):
    """The pixels most i-mode builds have for z11_<sheet>[_pal<pal>] at 112 x 48 (None: no build has it)."""
    name = "z11_%03d%s.png" % (sheet, "_pal%d" % pal if pal else "")
    vs = [pixels(p) for p in sorted(glob.glob(os.path.join(ROOT, "assets/imode/*/sp/field_sprites", name))) if Image.open(p).size == (112, 48)]
    return collections.Counter(vs).most_common(1)[0][0] if vs else None


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 2
    live = {}
    for line in open(argv[1]):
        c = line.rstrip("\n").split("\t")
        if len(c) >= 3:
            live[re.sub(r"\.(dat|png)$", "", c[0])] = (c[1], c[2])
    bad, checked, cells = [], 0, {}
    for hero, pal, grp, sex in HEROES:
        for j, (android, want) in enumerate(zip(ANDROID + LATE_ANDROID[grp], BASE[sex] + LATE[(grp, sex)])):
            maj = majority(want, pal)
            for stem in ("fldchr%d_%d" % (android, pal), "fldchr%d_%d_1" % (android, pal)):
                if stem not in live:
                    continue  # (Android has no such picture: that hero never takes the job)
                checked += 1
                kind, src = live[stem]
                base = os.path.basename(src)
                exp = "z11_%03d%s.png" % (want, "_pal%d" % pal if pal else "")
                if kind != "imode" or base != exp:
                    bad.append("%s %s (%s): live %s %s, want %s" % (hero, JOBS[grp][j], stem, kind, base, exp))
                elif maj is None or pixels(src if os.path.isabs(src) else os.path.join(ROOT, src)) != maj:
                    bad.append("%s %s (%s): %s is not the pixels most builds have" % (hero, JOBS[grp][j], stem, src))
                elif stem.endswith("_1"):
                    cells[(hero, j)] = src if os.path.isabs(src) else os.path.join(ROOT, src)
    if "--picture" in argv:
        out = argv[argv.index("--picture") + 1]
        pic = Image.new("RGBA", (12 * 20 + 70, len(HEROES) * 28), (0, 0, 64, 255))
        for r, (hero, pal, grp, sex) in enumerate(HEROES):
            for j in range(12):
                if (hero, j) in cells:
                    pic.alpha_composite(Image.open(cells[(hero, j)]).convert("RGBA").crop((0, 0, 16, 24)), (70 + 20 * j, 28 * r + 2))
        pic.resize((pic.width * 3, pic.height * 3), Image.NEAREST).save(out)
    for b in bad:
        print("FAIL " + b)
    print("job sheets: %d hero x job pictures checked, %s" % (checked, "%d wrong" % len(bad) if bad else "all the table's sheet in the majority's pixels"))
    return 1 if bad or checked < 8 * 7 * 2 else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
