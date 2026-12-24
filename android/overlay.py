"""overlay.py SERIAL: the phone switches a system overlay (theme, colours, font, icon shape) while the game runs: the game goes on, the same process.
Without `assetsPaths` in the manifest's configChanges Android starts the activity again, and the game, which lives once per process, closes."""
import re, sys, time
from live import Live

g = Live(sys.argv[1], "--scene field --map 400 --pos 16,30 --no-encounters --mute")
g.wait("touch places", 10), time.sleep(2)
name = next(n for n in re.findall(r"\[[ x]\] (\S+)", g.sh("cmd overlay list")) if "navbar" in n or "theme" in n or "cutout" in n.lower() and "emulation" in n)
pid = g.sh("pidof com.ffd.pixelremaster").strip()
for way in ("enable", "disable"):
    g.sh(f"cmd overlay {way} --user 0 {name}"), time.sleep(4)
    now = g.sh("pidof com.ffd.pixelremaster").strip()
    g.check(f"overlay {name} {way}d: the game goes on", bool(pid) and now == pid, f"{pid} -> {now or 'closed'}")
sys.exit(g.end())
