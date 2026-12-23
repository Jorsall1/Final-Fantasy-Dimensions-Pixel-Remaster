"""live.py -- the debug APK run live (not a replay) in the emulator, for the tests of pads and of the life cycle."""
import re, subprocess, sys, time
from pad import ADB
PKG = "com.ffd.pixelremaster"
LOG = f"/data/data/{PKG}/files/t_live.txt"


class Live:
    bad = 0  # (over all runs of a test)
    def __init__(self, serial, args="--scene field --map 400 --pos 16,30 --no-encounters", env="FFD_KEY_LOG=1", extra=""):
        self.s = serial
        self.sh(f"am force-stop {PKG}; run-as {PKG} rm -f {LOG}")
        self.sh(f"am start -W -n {PKG}/.GameActivity --es args '{args} --log {LOG}' --es env '{env}' {extra}")
        self.wait("screen: surface", 20)

    def adb(self, *a):
        return subprocess.run([ADB, "-s", self.s, *a], capture_output=True, timeout=40).stdout

    def sh(self, cmd):
        return self.adb("shell", cmd).decode(errors="replace").strip()

    def log(self):
        return self.adb("exec-out", f"run-as {PKG} cat {LOG}").decode(errors="replace")

    def mark(self):
        return len(self.log())

    def wait(self, text, limit=8, after=0):
        t = time.time()
        while time.time() - t < limit:
            if text in self.log()[after:]:
                return True
            time.sleep(0.2)
        return False

    def keys(self, after):
        return re.findall(r"^key: (\S+ \S+)$", self.log()[after:], re.M)

    def check(self, what, ok, more=""):
        Live.bad += not ok
        print(("ok    " if ok else "FAIL  ") + what + (f": {more}" if more else ""), flush=True)

    def shot(self, path):
        open(path, "wb").write(self.adb("exec-out", "screencap", "-p"))

    def end(self):
        self.sh(f"am force-stop {PKG}")
        print("live:", "all passed" if not Live.bad else f"{self.bad} FAILED")
        return bool(Live.bad)
