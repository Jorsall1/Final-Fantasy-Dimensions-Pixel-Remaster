#!/usr/bin/env python3
"""pad.py -- a virtual pad in the emulator through Android's own `uinput` shell command (Android 15 image).

  with Pad("emulator-5572") as p: p.press("a"); p.dpad("down")
The default is an Xbox 360 pad (045e:028e): keys as buttons, the D-pad as a hat, triggers as axes."""
import json, os, subprocess, time

ADB = os.path.join(os.environ.get("ANDROID_HOME", os.path.expanduser("~/Android/sdk")), "platform-tools/adb")
KEYS = dict(a=0x130, b=0x131, x=0x133, y=0x134, l=0x136, r=0x137, select=0x13a, start=0x13b, guide=0x13c, ls=0x13d, rs=0x13e)
STICK, TRIGGER, HAT = (-32768, 32767), (0, 255), (-1, 1)
AXES = {0: STICK, 1: STICK, 2: TRIGGER, 3: STICK, 4: STICK, 5: TRIGGER, 16: HAT, 17: HAT}
DIRS = dict(left=(16, -1), right=(16, 1), up=(17, -1), down=(17, 1))


class Pad:
    def __init__(self, serial, name="Microsoft X-Box 360 pad", vid=0x045e, pid=0x028e, keys=KEYS, axes=AXES, rest={}):
        self.keys = keys
        self.p = subprocess.Popen([ADB, "-s", serial, "shell", "uinput", "-"], stdin=subprocess.PIPE, text=True)
        self.send(command="register", name=name, vid=vid, pid=pid, bus="usb",
                  configuration=[dict(type=100, data=[1, 3] if axes else [1]), dict(type=101, data=list(keys.values()))] + ([dict(type=103, data=list(axes))] if axes else []),
                  abs_info=[dict(code=c, info=dict(value=rest.get(c, 0), minimum=lo, maximum=hi, fuzz=0, flat=0, resolution=0)) for c, (lo, hi) in axes.items()])
        time.sleep(0.5)

    def send(self, **c):
        self.p.stdin.write(json.dumps(dict(id=1, **c)) + "\n")
        self.p.stdin.flush()

    def event(self, kind, code, value):
        self.send(command="inject", events=[kind, code, value, 0, 0, 0])

    def press(self, key, hold=0.1, after=0.4):
        self.event(1, self.keys[key], 1), time.sleep(hold), self.event(1, self.keys[key], 0), time.sleep(after)

    def dpad(self, way, hold=0.1, after=0.4):
        axis, v = DIRS[way]
        self.event(3, axis, v), time.sleep(hold), self.event(3, axis, 0), time.sleep(after)

    def close(self):
        if self.p.stdin.closed: return
        self.p.stdin.close()
        self.p.wait(10)

    __enter__ = lambda self: self
    __exit__ = lambda self, *a: self.close()
