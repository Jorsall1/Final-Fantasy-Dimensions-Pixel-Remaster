#!/usr/bin/env python3
"""empty_chips.py <out folder> [--jobs N] [--canary] -- T167 (user 2026-12-22: "check for other black squares in the game like this"): loads EVERY map of every
scenario (build/lang/ffd, FFD_HOLES_LOG=1) and lists the cells where the map asks for chips that have nothing drawn, and single gaps without a chip. Any line that
is not in tools/empty_chips_known.txt (each looked at: sea, void, sky, doorways) is a black square: exit 1. --canary (FFD_HOLE_CANARY=1: the filled chips empty
again) must find some: exit 0 then."""
import os, re, subprocess, sys
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
out, canary = sys.argv[1], "--canary" in sys.argv
jobs = int(sys.argv[sys.argv.index("--jobs") + 1]) if "--jobs" in sys.argv else 8
os.makedirs(out, exist_ok=True)
env = dict({k: v for k, v in os.environ.items() if k != "LD_PRELOAD"}, SDL_VIDEODRIVER="offscreen", FFD_ORIGINAL="", FFD_HOLES_LOG="1", LP_NUM_THREADS="1", FFD_SAVE_DIR=os.path.abspath(out) + "/")
if canary:
    env["FFD_HOLE_CANARY"] = "1"
exe = ROOT + "/build/lang/ffd"
subprocess.run([exe, "--dump-events", out + "/events.txt"], cwd=ROOT, env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=True, timeout=300)
maps = sorted({tuple(map(int, m)) for m in re.findall(r"(?m)^event (\d+) (\d+) ", open(out + "/events.txt", errors="replace").read())})
if canary:
    maps = [m for m in maps if m in ((3, 1600), (4, 2011), (7, 1102), (0, 3001))]


def one(m):
    p = subprocess.run([exe, "--size", "640x384", "--scene", "field", "--chapter", str(m[0]), "--map", str(m[1]), "--mute", "--no-encounters", "--auto-quit", "3"], cwd=ROOT, env=env,
                       stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, timeout=120)
    t = p.stdout.decode(errors="replace")
    return p.returncode, "map %d (" % m[1] in t, [l[7:] for l in t.splitlines() if l.startswith("holes: map %d:%d " % m)]


known = {l.rstrip("\n") for l in open(ROOT + "/tools/empty_chips_known.txt") if l[0] != "#"}
with ThreadPoolExecutor(jobs) as ex:
    got = list(ex.map(one, maps))
broken = [m for m, g in zip(maps, got) if (g[0] or not g[1]) and m[1] != 10000]  # (10000: a list of events without a map)
new = [l for g in got for l in g[2] if l not in known]
for l in new[:20]:
    print("FAIL black square: " + l)
for m in broken[:5]:
    print("FAIL map %d:%d did not load" % m)
print("empty chips: %d maps, %d known places, %d new%s" % (len(maps), sum(len(g[2]) for g in got) - len(new), len(new), " (canary)" if canary else ""))
sys.exit((0 if new else 1) if canary else (1 if new or broken or len(maps) < 1600 else 0))
