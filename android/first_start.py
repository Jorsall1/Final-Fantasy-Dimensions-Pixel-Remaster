#!/usr/bin/env python3
"""first_start.py SERIAL APK OUT -- the APK as a player starts it: installed, opened from the launcher, title without a pad, a tap and Back
do nothing, then a pad connected later: New Game. Pictures to OUT/, for looking; prints whether the game still runs and is in front."""
import os, subprocess, sys, time
from pad import ADB, Pad

serial, apk, out = sys.argv[1:4]
PKG = "com.ffd.pixelremaster"
os.makedirs(out, exist_ok=True)


def sh(*a):
    return subprocess.run([ADB, "-s", serial, *a], capture_output=True, timeout=60).stdout


def shot(name):
    open(f"{out}/{name}.png", "wb").write(sh("exec-out", "screencap", "-p"))


def state(what):
    front = PKG in sh("shell", "dumpsys activity activities | grep -E 'topResumedActivity|mResumedActivity'").decode()
    print(f"{what}: pid {sh('shell', 'pidof', PKG).decode().strip() or 'NONE'}, {'in front' if front else 'NOT IN FRONT'}")


print(sh("install", "-r", "-t", apk).decode().split("\n")[-2])
sh("shell", "settings", "put", "secure", "immersive_mode_confirmations", "confirmed")  # (Android's own one-time "Viewing full screen" tip; A closes it)
sh("logcat", "-c")
sh("shell", "am", "force-stop", PKG)
sh("shell", "monkey", "-p", PKG, "-c", "android.intent.category.LAUNCHER", "1")
time.sleep(9); state("start"); shot("1_title")
sh("shell", "input", "tap", "900", "550"); sh("shell", "input", "keyevent", "BACK")
time.sleep(1); state("tap and Back"); shot("2_after_tap_back")
print("sound:", [l.strip()[:150] for l in sh("shell", "dumpsys audio | grep -A40 'players:' | grep -i 'state:started'").decode().splitlines()][:3])
with Pad(serial) as p:
    time.sleep(4)  # (SDL looks for new pads every 3 s)
    p.press("start", after=1.5); shot("3_menu")
    p.dpad("down", after=0.6); shot("4_down")
    p.dpad("up"); p.press("a", after=9); shot("5_new_game")
    p.press("select"); p.press("b")
    state("pad")
time.sleep(1); state("pad gone"); shot("6_pad_gone")
open(f"{out}/logcat.txt", "wb").write(sh("logcat", "-d", "-v", "brief"))
from PIL import Image  # (one sheet, for looking)
sheet = Image.new("RGB", (1920, 720))
for i, n in enumerate(("1_title", "2_after_tap_back", "3_menu", "4_down", "5_new_game", "6_pad_gone")):
    im = Image.open(f"{out}/{n}.png").convert("RGB")
    im.thumbnail((640, 360))
    sheet.paste(im, (i % 3 * 640, i // 3 * 360))
sheet.save(f"{out}/sheet.png")
