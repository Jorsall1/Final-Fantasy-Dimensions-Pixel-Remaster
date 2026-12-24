#!/usr/bin/env python3
"""langs.py pc | emu SERIAL -- the seven languages: title, a talk, the menu's pages, Settings, a battle in each, the emulator's pictures against the PC build's at the
same tick (1280x720; the PC build with the phone's rows, FFD_PHONE=1). One sheet per side to look at: build/android/langs/<side>.png."""
import os, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
from PIL import Image
import emu
R = os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."); O = R + "/build/android/langs"
LANGS = ["ja", "en", "fr", "zhs", "zht", "ko", "es"]  # (FFD_LANGUAGE counts in this order: fs::Language)
F = "--scene field --map 400 --pos 16,30 --no-encounters --party 0,6,1,7 --magic 1,2,3 --item 1:5 --item 2:3 --item 30:1"
PLAYS = {
    "title": ("--scene game", ["640 screenshot title.png", "650 quit"]),
    "talk": (F, ["30 key up down", "160 key up up", *[f"{f} press confirm" for f in range(400, 521, 30)], "540 screenshot talk.png", "550 quit"]),
    "menu": (F, ["40 press menu", "120 screenshot menu.png", "130 press confirm", "200 screenshot item.png", "210 press cancel", "270 press down", "290 press confirm", "340 press confirm",
                 "420 screenshot magic.png", "430 quit"]),
    "settings": (F, ["40 press menu", "110 press down", "120 press down", "130 press down", "140 press down", "150 press down", "165 press confirm", "200 press r", "220 press r", "240 press r",
                     "300 screenshot display.png", "310 quit"]),
    "battle": ("--scene field --battle 1 --party 0,6,1,7 --magic 1,2,3", ["110 screenshot battle.png", "120 press down", "150 press confirm", "200 screenshot battle2.png", "210 quit"]),
}
SHOTS = ["title", "talk", "menu", "item", "magic", "display", "battle", "battle2"]


def pc(job):
    l, p = job; d = f"{O}/pc/{l}"; os.makedirs(d + "/save", exist_ok=True)
    args, keys = PLAYS[p]
    open(f"{d}/{p}.txt", "w").write("\n".join(k.replace("screenshot ", f"screenshot {d}/") for k in keys) + "\n")
    return subprocess.run([R + "/build/release/ffd", *args.split(), "--mute", "--size", "1280x720", "--replay", f"{d}/{p}.txt"], cwd=R, stdout=open(f"{d}/{p}.log", "w"), stderr=subprocess.STDOUT,
                          env=dict(os.environ, SDL_VIDEODRIVER="offscreen", FFD_PHONE="1", FFD_LANGUAGE=str(LANGS.index(l)), FFD_SAVE_DIR=f"{d}/save/{p}/", LP_NUM_THREADS="1")).returncode


def sheet(side):
    s = Image.new("RGB", (8 * 480, len(LANGS) * 270))
    for y, l in enumerate(LANGS):
        for x, n in enumerate(SHOTS):
            f = f"{O}/{side}/{l}/{n}.png"
            if os.path.exists(f): s.paste(Image.open(f).convert("RGB").resize((480, 270)), (x * 480, y * 270))
    s.save(f"{O}/{side}.png")


if sys.argv[1] == "pc":
    with ThreadPoolExecutor(10) as ex: bad = sum(map(bool, ex.map(pc, [(l, p) for l in LANGS for p in PLAYS])))
    sheet("pc"); print("pc:", bad, "runs failed"); sys.exit(bool(bad))
s, bad = sys.argv[2], 0
for l in LANGS:
    for p, (args, keys) in PLAYS.items():
        d = f"{O}/{s}/{l}"; os.makedirs(d, exist_ok=True); open(d + "/r.txt", "w").write("\n".join(keys) + "\n")
        bad += emu.run(s, d, [*args.split(), "--mute", "--replay", d + "/r.txt"], ["FFD_LANGUAGE=%d" % LANGS.index(l)])
    for n in SHOTS: bad += emu.compare(f"{O}/pc/{l}/{n}.png", f"{O}/{s}/{l}/{n}.png", 8)
sheet(s); print("languages:", f"{bad} pictures or runs differ" if bad else "all passed"); sys.exit(bool(bad))
