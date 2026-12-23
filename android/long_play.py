#!/usr/bin/env python3
"""long_play.py pc PARTS TICKS | emu SERIAL -- a long play: the auto-player (tools/playthrough.py: the pad's keys only, a new game played on in parts, each ended by
a save and gone on with Resume) on the PC, then the same in the emulator (debug APK) from the emulator's own saves. Every line the auto-player and the fights
log and the save after each part must be the PC's; the app's memory (PSS, MB) is read every 2 s."""
import os, re, shutil, subprocess, sys, time
from emu import ADB, HOME, PKG, adb, alive, inside
R = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
PCD = R + "/build/android/final/" + os.environ.get("PLAY", "pc")  # (PLAY=one: another play beside it)
# the quick save's date and time (year .. second) and the checksum bytes it changes: two runs on the PC differ there too
CLOCK = set(range(0x3b5c3, 0x3b5ca)) | {0x3b63f, 0x3d580}
LINES = re.compile(r"^(?:auto|battle|event sweep): .*$", re.M)


def pc(parts, ticks):
    shutil.rmtree(PCD, ignore_errors=True)
    return subprocess.run([sys.executable, R + "/tools/playthrough.py", "--ffd", R + "/build/release/ffd", "--out", PCD, "--parts", parts, "--ticks", ticks]).returncode


def emu(s):
    out, bad, T = f"{R}/build/android/final/{s}", 0, HOME + "/play"
    shutil.rmtree(out, ignore_errors=True); os.makedirs(out)
    adb(s, "shell", "am", "force-stop", PKG)
    inside(s, "rm -rf files/play; mkdir -p files/play/save")
    inside(s, "cat >files/play/guide.txt", open(R + "/tools/playthrough_guide.txt", "rb").read())
    parts = sorted(int(m[1]) for f in os.listdir(PCD) if (m := re.fullmatch(r"part(\d+)\.log", f)))
    for k in parts:
        for e in ("plan", "keys"): inside(s, f"cat >files/play/{e}", open(f"{PCD}/part{k}.log.{e}", "rb").read())
        env = (f"FFD_EVT_SWEEP={T}/plan FFD_EVT_COVER={T}/cov FFD_AUTO_STATE={T}/state.txt FFD_SAVE_DIR={T}/save/ FFD_DEFAULT_SETTINGS=1 FFD_ORIGINAL=1 FFD_AUDIO_NO_LOOPS=1 "
               f"FFD_STUCK_TICKS=20000 FFD_AUTO_GUIDE={T}/guide.txt")
        t0, mem = time.time(), []
        adb(s, "shell", f"am start -W -n {PKG}/.GameActivity --es args '--mute --replay {T}/keys --auto-quit 1000000000 --log {T}/log.txt' --es env '{env}'")
        while alive(s) and time.time() - t0 < 600:
            m = re.search(rb"TOTAL PSS:\s+(\d+)", adb(s, "shell", "dumpsys", "meminfo", PKG).stdout)
            if m: mem.append(int(m[1]) // 1024)
            time.sleep(2)
        log = inside(s, "cat files/play/log.txt").decode(errors="replace"); open(f"{out}/part{k}.log", "w").write(log)
        a, b = LINES.findall(open(f"{PCD}/part{k}.log", errors="replace").read()), LINES.findall(log)
        n = next((i for i, (x, y) in enumerate(zip(a, b)) if x != y), min(len(a), len(b)))
        ok = a == b and len(a) > 20; bad += not ok
        print(f"{'ok   ' if ok else 'FAIL '} part {k}: {len(b)} log lines = the PC's {len(a)}, {time.time() - t0:.0f} s, memory " +
              (f"{mem[0]} at first, {max(mem)} at most, {mem[-1]} at the end (MB)" if mem else "not read"), flush=True)
        if not ok: print("  PC :", *a[n:n + 2], "\n  emu:", *b[n:n + 2]); break
        last = f"{PCD}/save_before{k + 1}" if k + 1 in parts else PCD + "/save"
        a, b = open(last + "/save.bin", "rb").read(), inside(s, "cat files/play/save/save.bin"); open(f"{out}/save{k}.bin", "wb").write(b)
        diff = [i for i in range(min(len(a), len(b))) if a[i] != b[i]]
        same = len(a) == len(b) == 260000 and not set(diff) - CLOCK; bad += not same
        print(("ok   " if same else "FAIL ") + f" part {k}: save.bin = the PC's but for the time of saving ({len(diff)} bytes: {' '.join(map(hex, diff[:12]))})", flush=True)
    print("long play:", "all passed" if not bad else f"{bad} FAILED")
    return bool(bad)


if __name__ == "__main__": sys.exit(pc(*sys.argv[2:4]) if sys.argv[1] == "pc" else emu(sys.argv[2]))
