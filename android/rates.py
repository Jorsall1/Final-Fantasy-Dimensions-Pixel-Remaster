#!/usr/bin/env python3
"""rates.py SERIAL [HZ] -- measured frames / s for each FPS Cap and both VSync states on a field (the machine otherwise idle), 5 s each after 2 s of start:
a cap's rate, never more than asked for. Prints also the frame's own work (update + draw)."""
import re, subprocess, sys, time
from live import Live, PKG, LOG
from pad import ADB
s, hz = sys.argv[1], float(sys.argv[2]) if len(sys.argv) > 2 else 60.0


def rate(cap, vsync):
    subprocess.run([ADB, "-s", s, "shell", f"run-as {PKG} sh -c 'mkdir -p files/save; printf \"debug_log = 1\\nfps_cap = {cap}\\nvsync = {vsync}\\n\" > files/save/config.ini'"])
    g = Live(s, "--scene field --map 400 --pos 16,30 --no-encounters --pacing-test --run-seconds 7", env="FFD_X=1")
    g.wait("frames: ", 14)
    time.sleep(0.3)
    return g, g.log()


if __name__ == "__main__":
    for cap in sys.argv[3:] or ("60", "120", "uncapped"):
        for vsync in ("on", "off"):
            g, log = rate(cap, vsync)
            m = re.search(r"pacing: rendered ([\d.]+) fps, 1% low ([\d.]+)", log)
            w = re.search(r"^work: a frame costs (.*)", log, re.M)
            asked = re.findall(r"^screen: fps cap .*", log, re.M)
            sd = re.search(r"stdev ([\d.]+) ms", log)
            ticks = re.search(r"pacing: ([\d.]+) logic ticks per real second", log)
            fps = float(m[1]) if m else 0.0
            most = hz if vsync == "on" or cap != "uncapped" else 1e9
            most = min(most, float(cap)) if cap != "uncapped" else most
            print(f"cap {cap:8} vsync {vsync:3}: {fps:6.1f} frames / s (1% low {m and m[2]}, stdev {sd and sd[1]} ms), {ticks and ticks[1]} logic ticks / s; {w and w[1]}; {asked[-1:] and asked[-1][8:]}", flush=True)
            g.check("  the rate", (0.9 * min(most, hz) if vsync == "on" else 1) <= fps <= most * 1.02 and ticks and abs(float(ticks[1]) - 30) < 0.3)
    sys.exit(g.end())
