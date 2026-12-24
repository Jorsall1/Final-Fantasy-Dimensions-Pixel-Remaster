#!/usr/bin/env python3
"""lang_run.py -- PHASE3.md's page checks: the pad crawler's routes (tools/pad_crawl.py: every page the pad reaches, both playtest saves, the
state with everything at its limit) and the runs below (title, story, credits, Settings).

  lang_run.py lock <out> [--jobs N] [--fast] [--only a,b] [--shard i/n] [--canary]
      ENGLISH IS LOCKED: every run on this build and on the read-only export of the locked commit (BASE, built on first use), every frame's
      pixels hashed outside the game (frame_hash.c); one frame that differs fails. Only the frames the run marks (the Settings tab that got
      the Language row) may differ. --canary: this build with FFD_ENGLISH_CANARY=1 (one pixel of one English glyph) must fail.
  lang_run.py fit <language 0..5> <out> [--jobs N] [--fast] [--only a,b] [--shard i/n] [--canary glyph|wide]
      the same runs in a language: TEXT ROOM (no text outside its window, on a frame, a number or another text), every character with a
      glyph, every text of the port translated. --canary glyph: one glyph taken out; wide: one text widened -- each must fail.
"""
import collections
import hashlib
import os
import re
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import pad_crawl  # noqa: E402

BASE_COMMIT = "b954a43"
BASE = os.path.join(ROOT, "build/scratch/english_base")
SHIM = os.path.join(ROOT, "build/scratch/lang/frame_hash.so")
FIELD = "--scene field --mute --no-encounters --party 0,6,1,7 --row 6:1 --magic 1,2,3"


def later(lines, by):
    """every frame number `by` later (Japanese: the title comes 90 ticks later, after the minors' notice)"""
    return ["%d %s" % (int(x.split(" ", 1)[0]) + by, x.split(" ", 1)[1]) for x in lines]


def every(a, b, step, key="confirm"):
    return ["%d press %s" % (f, key) for f in range(a, b, step)]


def settings(tab, keys=()):
    """the game's Settings, `tab` turns to the right"""
    out, f = ["40 press menu", "110 press down", "120 press down", "130 press down", "140 press down", "150 press down", "165 press confirm"], 200
    for k in ["r"] * tab + list(keys):
        out.append("%d press %s" % (f, k))
        f += 20
    return out + ["%d quit" % (f + 40)]


# name -> (arguments, replay, the frames that may differ from the locked commit)
RUNS = {
    "l_boot": ("--mute", ["700 quit"], None),
    "l_title": ("--mute", ["340 press start", "420 press up", "440 press up", "460 press confirm", "600 press cancel", "620 press down", "640 press confirm",
                           "700 press confirm", "760 press right", "800 press cancel", "840 press cancel", "900 quit"], None),
    "l_story": ("--mute", ["340 press start", "408 press confirm"] + every(1480, 7000, 40) + ["7000 quit"], None),
    "l_credits": ("--scene field --mute --chapter 14 --map 1426 --start-event 0", ["4000 quit"], None),
    "l_talk": ("--scene field --mute --map 400 --pos 16,30 --no-encounters", ["30 key up down", "160 key up up"] + every(400, 2200, 30) + ["2300 quit"], None),
    # (user 2026-12-22: Quick Save's question stood in English in every language; the field's PAUSE beside it)
    "l_quicksave": ("--scene field --mute --map 600 --no-encounters", ["60 press start", "90 press start", "110 press menu", "149 press up", "154 press up", "159 press up",
                    "164 press up", "174 press confirm", "194 press confirm", "224 press confirm", "260 quit"], None),
    "l_battle": ("--scene field --mute --battle 1 --party 0,6,1,7 --row 6:1 --magic 1,2,3", every(60, 2400, 20) + ["2500 quit"], None),
    "l_battle_wide": ("--scene field --mute --battle 10 --party 0,1,6,7 --size 1920x1080", every(60, 900, 20) + ["1000 quit"], None),
    "l_set_battle": (FIELD, settings(0), None),
    "l_set_field": (FIELD, settings(1), None),
    "l_set_sound": (FIELD, settings(2), None),
    "l_set_display": (FIELD, settings(3, ["up"] * 4), (236, 10 ** 9)),
    "l_set_controls": (FIELD, settings(4, ["confirm", "down", "down", "cancel", "down", "confirm"]), (236, 300)),
    "l_set_cheat": (FIELD, settings(5), (236, 300)),
    "l_set_help": (FIELD, settings(0, ["up", "up", "up", "confirm", "r", "r", "r", "down", "select", "confirm"]), None),
    "l_set_quit": (FIELD, settings(0, ["up", "confirm", "cancel", "up", "confirm"]), None),
}


# T162 (user 2026-12-22) changed two pages on purpose, after the locked commit. The shop's lists have more rows: these runs are compared with the former
# row counts (FFD_T152_CANARY=old, every frame equal; the new ones: block t152). The party page's hand stands on the hero who asked from the
# page's first picture: its 12 frames of fade-in may differ (block party8_deck has the hand).
# T165 / T166 (user 2026-12-22): the staff roll's tint and dark panel reach the view's sides: compared with both switched off (every frame equal; block wide_ground,
# screen_effect).
WIDE = {"l_credits": {"FFD_WEDGE_CANARY": "1", "FFD_SCREEN_EFC_CANARY": "1"}}
T162_ROWS = ("max_sell", "shop_weapons")
# T168 (user 2026-12-23): the arrows in the lists that scroll: these runs, the only ones with such a list, are compared with them off (every frame
# equal; the arrows: block t168).
T168 = ("max_menu_0_1", "max_menu_0_2", "save_menu_0", "save2_menu_0", "max_sell", "shop_weapons")
T162_HAND = {"party_edit_bench": (143, 154), "deck503_bench": (143, 154)}


def rows_of(a):
    rows = [dict(name=n, args=v[0], replay=v[1], allow=v[2], env="") for n, v in RUNS.items()]
    for n, r in enumerate(pad_crawl.ROUTES):
        if "--fast" in a and (n % 6 or r["env"] == "OPENING"):
            continue
        rows.append(dict(name=r["name"], args=r["args"], replay=pad_crawl.replay(r)[0], allow=T162_HAND.get(r["name"]), env=r["env"]))
    if "--only" in a:
        only = a[a.index("--only") + 1].split(",")
        rows = [r for r in rows if r["name"] in only]
    if "--shard" in a:
        i, k = (int(x) for x in a[a.index("--shard") + 1].split("/"))
        rows = rows[i::k]
    # (854x480: the 1280x720 window's own 854 x 480 view at a whole scale, less than half its pixels to fill)
    rows = [r if "--size" in r["args"] else dict(r, args=r["args"] + " --size 854x480") for r in rows]
    return sorted(rows, key=lambda r: -int(r["replay"][-1].split()[0]))  # (the longest first)


def one(r, out, cwd, env, preload):
    """one run in the checkout `cwd`; its log and hashes under `out`"""
    os.makedirs(os.path.join(out, "sv", r["name"]), exist_ok=True)
    sv = os.path.join(out, "sv", r["name"], "")
    for f in os.listdir(sv):
        os.remove(sv + f)
    if r["env"] in ("SAVE", "SAVE2", "SAVEFILE"):
        src = "tools/fixtures/%s" % ("t70_playtest2_save.bin" if r["env"] == "SAVE2" else "t66_playtest_save.bin")
        with open(os.path.join(ROOT, src), "rb") as a, open(sv + "save.bin", "wb") as b:
            b.write(a.read())
    script = os.path.join(out, r["name"] + ".txt")
    with open(script, "w") as f:
        f.write("\n".join(r["replay"]) + "\n")
    e = dict(os.environ, SDL_VIDEODRIVER="offscreen", FFD_ORIGINAL="", FFD_LOG_FULL="1", FFD_SAVE_DIR=sv, LP_NUM_THREADS="1",
             ASAN_OPTIONS="detect_leaks=0:strict_string_checks=1", LD_PRELOAD=preload, **env)
    with open(os.path.join(out, r["name"] + ".log"), "w") as log:
        return subprocess.run([os.path.join(cwd, "build/lang/ffd")] + r["args"].split() + ["--replay", script], cwd=cwd, env=e, stdout=log,
                              stderr=subprocess.STDOUT, timeout=900).returncode


def build(root):
    """an optimised build of its own (build/lang): the same flags on both sides, several times faster than the sanitizers' Debug build, whose
    checks the other blocks run"""
    clean = {k: v for k, v in os.environ.items() if k != "LD_PRELOAD"}
    subprocess.run("cmake -S . -B build/lang -G Ninja -DCMAKE_BUILD_TYPE=Release >/dev/null && cmake --build build/lang >build/lang/build.log 2>&1 || "
                   "{ tail -5 build/lang/build.log; exit 1; }", shell=True, check=True, cwd=root, env=clean)


def prepare_lock():
    if not os.path.exists(BASE + "/build/lang/ffd"):
        os.makedirs(BASE + "/build", exist_ok=True)
        subprocess.run("git archive %s | tar -x -C %s" % (BASE_COMMIT, BASE), shell=True, check=True, cwd=ROOT)
        for d in ("assets", "orig"):
            if not os.path.exists(os.path.join(BASE, d)):
                os.symlink(os.path.join(ROOT, d), os.path.join(BASE, d))
        build(BASE)
    clean = {k: v for k, v in os.environ.items() if k != "LD_PRELOAD"}
    os.makedirs(os.path.dirname(SHIM), exist_ok=True)
    tmp = SHIM + ".%d" % os.getpid()
    subprocess.run(["gcc", "-O2", "-shared", "-fPIC", "-o", tmp, os.path.join(ROOT, "tools/lang/frame_hash.c"), "-ldl"], check=True, env=clean)
    os.replace(tmp, SHIM)


def lock(a, out, jobs):
    prepare_lock()
    canary = {"FFD_ENGLISH_CANARY": "1"} if "--canary" in a else {}
    rows, pre = rows_of(a), SHIM

    # (the locked commit's frames never change: kept by the run's script, arguments and save, and the shim)
    kept = os.path.join(BASE, "build/hashes")
    os.makedirs(kept, exist_ok=True)

    def side(job):
        r, base = job
        d = os.path.join(out, "base" if base else "now")
        os.makedirs(d, exist_ok=True)
        h = os.path.join(d, r["name"] + ".hash")
        key = hashlib.sha256(repr((r["args"], r["replay"], r["env"], open(os.path.join(ROOT, "tools/lang/frame_hash.c")).read())).encode()).hexdigest()
        if base and os.path.exists(os.path.join(kept, key)):
            return 0, open(os.path.join(kept, key)).read().split()
        rc = one(r, d, BASE if base else ROOT, dict({} if base else dict(canary, **({"FFD_T152_CANARY": "old"} if r["name"] in T162_ROWS else WIDE.get(r["name"], {})), **({"FFD_T168_CANARY": "off"} if r["name"] in T168 else {})), FRAME_HASH=h), pre)
        got = [x.split()[1] for x in open(h)]
        if base and rc == 0:
            with open(os.path.join(kept, key + ".new"), "w") as f:
                f.write("\n".join(got))
            os.replace(os.path.join(kept, key + ".new"), os.path.join(kept, key))
        return rc, got

    frames = bad = allowed = 0
    with ThreadPoolExecutor(jobs) as ex:
        base, now = [ex.submit(side, (r, True)) for r in rows], [ex.submit(side, (r, False)) for r in rows]
        for r, f0, f1 in zip(rows, base, now):
            (rc0, h0), (rc1, h1) = f0.result(), f1.result()
            lo, hi = r["allow"] or (1, 0)
            diff = [i for i in range(max(len(h0), len(h1))) if i >= len(h0) or i >= len(h1) or h0[i] != h1[i]]
            wrong = [i for i in diff if not lo <= i <= hi]
            frames += len(h1)
            allowed += len(diff) - len(wrong)
            if rc0 or rc1 or wrong or len(h1) < 100:
                bad += 1
                print("english lock: FAIL %s: exit %d / %d, %d of %d frames differ, the first %s" % (r["name"], rc0, rc1, len(wrong), len(h1), wrong[:1]))
    print("english lock: %d runs, %d frames against %s, %d differ in the Settings tab with the Language row or T162's hand, %d runs wrong: %s" %
          (len(rows), frames, BASE_COMMIT, allowed, bad, "FAILED" if bad else "passed"))
    return bad


ROOM = re.compile(r"^textroom: (\S+) (\w+) '(.*)' ink ")


def fit(a, out, jobs):
    lang = a[1]
    env = dict(FFD_LANGUAGE=lang, FFD_TEXTROOM_LOG="1", FFD_CRAWL_LOG="1")
    if "--canary" in a:
        env["FFD_LANG_CANARY"] = a[a.index("--canary") + 1]
    rows, pre = rows_of(a), ""
    if lang == "0":
        rows = [dict(r, replay=r["replay"] if "--scene field" in r["args"] else later(r["replay"], 180)) for r in rows]
    os.makedirs(out, exist_ok=True)
    kinds, checks, bad, texts = collections.defaultdict(dict), {}, 0, 0
    with ThreadPoolExecutor(jobs) as ex:
        for r, rc in zip(rows, ex.map(lambda r: one(r, out, ROOT, env, pre), rows)):
            if rc:
                bad += 1
                print("fit %s: FAIL %s: exit %d" % (lang, r["name"], rc))
            for line in open(os.path.join(out, r["name"] + ".log"), errors="replace"):
                m = ROOM.match(line)
                if m:
                    kinds[m.group(1), m.group(2)].setdefault(line.strip(), r["name"])
                elif line.startswith("text check:"):
                    checks.setdefault(line.strip(), r["name"])
                elif re.match(r"textroom: \d+ texts in", line):
                    texts += int(line.split()[1])
    for (screen, kind), lines in sorted(kinds.items()):
        print("fit %s: FAIL %s %s: %d" % (lang, screen, kind, len(lines)))
        for line, name in list(lines.items())[:int(os.environ.get("FIT_SHOW", "4"))]:
            print("    %s: %s" % (name, line[10:]))
    for line, name in checks.items():
        print("fit %s: FAIL %s: %s" % (lang, name, line))
    bad += sum(len(v) for v in kinds.values()) + len(checks)
    print("fit %s: %d runs, %d texts in windows, %d wrong: %s" % (lang, len(rows), texts, bad, "FAILED" if bad else "passed"))
    return bad


def main():
    a = sys.argv[1:]
    if a[:1] == ["build"]:  # (run_tests.sh, before its pool)
        build(ROOT)
        prepare_lock()
        return 0
    if len(a) < 2 or a[0] not in ("lock", "fit"):
        print(__doc__)
        return 2
    if "--built" not in a:
        build(ROOT)
    jobs = int(a[a.index("--jobs") + 1]) if "--jobs" in a else 26
    out = os.path.abspath(a[1] if a[0] == "lock" else a[2])
    return 1 if (lock if a[0] == "lock" else fit)(a, out, jobs) else 0


if __name__ == "__main__":
    sys.exit(main())
