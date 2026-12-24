#!/usr/bin/env python3
"""places.py -- the longest names of places in the menu's page and in the list of files, per language (PHASE4.md; the crawler's two saves have short ones).

usage: places.py maps                     every map's name (table 10's number) -> build/lang/place_maps.txt: "<name> <chapter> <map>", one map a name
       places.py <language 0..6> <out> [--count N]
For the N widest names: a run on its map opens the menu, makes a quick save; a second one opens the title's list of files. TEXT ROOM's log of both
must be empty, the name itself drawn.
"""
import os
import re
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import make_font  # noqa: E402
import texts  # noqa: E402

ROOT = texts.ROOT
MAPS = os.path.join(ROOT, "tools/lang/place_maps.txt")
FFD = os.path.join(ROOT, "build/lang/ffd")


def ffd(args, sv, **env):
    e = dict({k: v for k, v in os.environ.items() if k != "LD_PRELOAD"}, SDL_VIDEODRIVER="offscreen", FFD_SAVE_DIR=os.path.join(sv, ""), LP_NUM_THREADS="1", FFD_LOG_FULL="1", **env)
    return subprocess.run([FFD, "--mute", "--size", "854x480"] + args, cwd=ROOT, env=e, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=300).stdout.decode(errors="replace")


def maps(listing):
    """`listing`: "<chapter> <map>" lines"""
    ids = {}
    for t, m, _, f, s in texts.texts(1):
        if t == 10 and s:
            ids.setdefault(s, m)
    out = {}

    def one(cm):
        m = re.search(r'map name banner "(.*)"', ffd(["--scene", "field", "--no-encounters", "--chapter", cm[0], "--map", cm[1], "--auto-quit", "2"], "/tmp"))
        return cm, m and m.group(1)
    with ThreadPoolExecutor(20) as ex:
        for cm, name in ex.map(one, [x.split() for x in open(listing)]):
            if name in ids:
                out.setdefault(ids[name], cm)
    with open(MAPS, "w") as f:
        f.writelines("%d %s %s\n" % (k, *v) for k, v in sorted(out.items()))
    print("places: %d names with a map" % len(out))


def main():
    a = sys.argv[1:]
    if a[0] == "maps":
        return maps(a[1])
    lang, out, count = a[0], os.path.abspath(a[1]), int(a[a.index("--count") + 1]) if "--count" in a else 6
    os.makedirs(out, exist_ok=True)
    name = {v[0]: k for k, v in make_font.LANGS.items()}[int(lang)] if lang != "1" else "fr"
    adv = {chr(int(c, 16)): int(w) for c, w in re.findall(r"(?m)^\{(0x[0-9a-f]+),(\d+),", open(os.path.join(ROOT, "src/render/lang_font_%s.inc" % name), encoding="utf-8").read())}
    place = {m: s for t, m, _, f, s in texts.texts(int(lang)) if t == 10}
    rows = [tuple(x.split()) for x in open(MAPS)]
    rows.sort(key=lambda r: -sum(adv.get(c, 6) for c in place[int(r[0])]))
    menu = "110 press menu\n140 screenshot {0}/{1}_menu.png\n149 press up\n154 press up\n159 press up\n164 press up\n174 press confirm\n194 press confirm\n224 press confirm\n260 quit\n"
    resume = next(s for t, m, _, f, s in texts.texts(int(lang)) if (t, m) == (0, 377))
    late = 90 if lang == "0" else 0
    load = "%d press start\n%d screenshot {0}/{1}_title.png\n%d press down\n%d press confirm\n%d screenshot {0}/{1}_load.png\n%d quit\n" % tuple(x + late * 2 for x in (340, 425, 430, 460, 620, 640))

    def one(r):
        n, c, m = r
        sv = os.path.join(out, "sv_" + n)
        os.makedirs(sv, exist_ok=True)
        for f in os.listdir(sv):
            os.remove(os.path.join(sv, f))
        logs = []
        for kind, script, args in (("menu", menu, ["--scene", "field", "--no-encounters", "--chapter", c, "--map", m]), ("load", load, [])):
            path = os.path.join(out, "%s_%s.txt" % (n, kind))
            open(path, "w").write(script.format(out, n))
            logs.append(ffd(args + ["--replay", path], sv, FFD_ORIGINAL="", FFD_LANGUAGE=lang, FFD_TEXTROOM_LOG="1", FFD_TEXT_LOG="1"))
            open(path[:-3] + "log", "w").write(logs[-1])
        bad = sorted({x for l in logs for x in re.findall(r"(?m)^textroom: \S+ \w+ '.*$", l) if not re.match(r"textroom: \d", x)})
        if "drawn: " + resume not in logs[1]:
            return n, None, [True]  # (no quick save on this map: its name is seen in the menu only)
        lines = [set(re.findall(r"(?m)^drawn: (.*)$", l)) for l in logs]
        words = re.split(r"[ \u3000]+", place[int(n)].strip())
        if not any(place[int(n)].strip() in x for x in lines[1]):
            bad.append("the list of files does not show it: %s" % sorted(x for x in lines[1] if words[0] in x)[:3])
        return n, bad, [os.path.exists(os.path.join(out, "%s_%s.png" % (n, k))) for k in ("menu", "load")]
    bad = skipped = 0
    with ThreadPoolExecutor(6) as ex:
        for n, wrong, shots in ex.map(one, rows[:count]):
            skipped += wrong is None
            if wrong or not all(shots):
                bad += 1
                print("places %s: FAIL %s '%s' %s" % (lang, n, place[int(n)], "" if all(shots) else "a page was not reached"))
                for w in wrong[:4]:
                    print("    " + w[:200])
    bad += skipped > count // 2
    print("places %s: %d names (%d without a quick save), the widest '%s': %s" % (lang, count, skipped, place[int(rows[0][0])], "FAILED" if bad else "passed"))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
