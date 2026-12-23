#!/usr/bin/env python3
"""emu.py -- runs the Android version's debug APK in the emulator like the PC build on a command line (tests).

  emu.py run SERIAL OUT [--env FFD_X=1]... -- ARGS...   starts the game with the PC's ARGS (a --replay file is copied over; its
                                                        "screenshot NAME.png" pictures come back to OUT/), waits until it ends,
                                                        fetches the log to OUT/log.txt; exit status 1 when it did not end by itself
  emu.py compare A.png B.png [--allow N]                counts the pixels that differ by more than N (8) in a channel
Only for debug builds (android/build.sh debug): the release APK ignores these switches."""
import os, re, subprocess, sys, time

ADB = os.path.join(os.environ.get("ANDROID_HOME", os.path.expanduser("~/Android/sdk")), "platform-tools/adb")
PKG = "com.ffd.pixelremaster"
HOME = f"/data/data/{PKG}/files"


def adb(serial, *a, **k):
    try:
        r = subprocess.run([ADB, "-s", serial, *a], capture_output=True, timeout=30, **k)
    except subprocess.TimeoutExpired:
        sys.exit(f"{serial} does not answer (adb {a[0]}): the emulator hangs or died")
    if b"device '" in r.stderr and b"not found" in r.stderr or b"device offline" in r.stderr:
        sys.exit(f"{serial} is gone: the emulator died")
    return r


def inside(serial, cmd, data=None):
    """a shell command as the app's own user"""
    return adb(serial, "exec-out" if data is None else "exec-in", f"run-as {PKG} sh -c '{cmd}'", input=data).stdout


def alive(serial):
    return adb(serial, "shell", "pidof", PKG).stdout.strip() != b""


def run(serial, out, args, env, limit=int(os.environ.get("EMU_LIMIT", "900"))):
    os.makedirs(out, exist_ok=True)
    adb(serial, "shell", "am", "force-stop", PKG)
    inside(serial, "rm -rf files/t; mkdir -p files/t/save")
    shots = []
    if "--replay" in args:
        k = args.index("--replay") + 1
        text = open(args[k]).read()

        def shot(m):
            shots.append(os.path.basename(m.group(2)))
            return f"{m.group(1)}{HOME}/t/{shots[-1]}"
        text = re.sub(r"(\bscreenshot\s+)(\S+)", shot, text)
        adb(serial, "exec-in", f"run-as {PKG} sh -c 'cat >files/t/replay.txt'", input=text.encode())
        args[k] = f"{HOME}/t/replay.txt"
    args += ["--log", f"{HOME}/t/log.txt"]
    env = [f"FFD_SAVE_DIR={HOME}/t/save/"] + env
    adb(serial, "logcat", "-c")
    cmd = f"am start -W -n {PKG}/.GameActivity --es args '{' '.join(args)}' --es env '{' '.join(env)}'"
    print(adb(serial, "shell", cmd).stdout.decode().strip().splitlines()[-1:])
    t0 = time.time()
    while not alive(serial) and time.time() - t0 < 20:
        time.sleep(0.5)
    while alive(serial) and time.time() - t0 < limit:
        time.sleep(1)
    ended = not alive(serial)
    log = inside(serial, "cat files/t/log.txt")
    open(os.path.join(out, "log.txt"), "wb").write(log)
    for s in shots:
        data = inside(serial, f"cat files/t/{s}")
        if data[:4] == b"\x89PNG":
            open(os.path.join(out, s), "wb").write(data)
        else:
            print("no picture:", s)
    if not ended:
        adb(serial, "shell", "am", "force-stop", PKG)
    done = b"\nframes: " in log or log.startswith(b"frames: ")
    if not done:
        crash = adb(serial, "logcat", "-d", "-b", "main,crash", "-v", "brief").stdout.decode(errors="replace")
        open(os.path.join(out, "logcat.txt"), "w").write(crash)
    print(f"{'ended' if ended and done else 'NOT FINISHED'} after {time.time() - t0:.0f} s; {len(shots)} pictures; {out}/log.txt")
    return 0 if ended and done else 1


def compare(a, b, allow):
    import numpy as np
    from PIL import Image
    if not (os.path.isfile(a) and os.path.isfile(b)):
        print(f"{os.path.basename(a)}: MISSING")
        return 1
    x, y = (np.asarray(Image.open(p).convert("RGB")).astype(int) for p in (a, b))
    if x.shape != y.shape:
        print(f"{a}: {x.shape[1]}x{x.shape[0]} against {y.shape[1]}x{y.shape[0]}")
        return 1
    d = abs(x - y).max(axis=2)
    print(f"{os.path.basename(a)}: {int((d > allow).sum())} of {d.size} pixels differ by more than {allow}, the largest {int(d.max())}")
    return int((d > allow).any())


if __name__ == "__main__":
    a = sys.argv[1:]
    if a[:1] == ["compare"]:
        sys.exit(compare(a[1], a[2], int(a[4]) if len(a) > 4 else 8))
    if a[:1] != ["run"] or "--" not in a:
        sys.exit(__doc__)
    cut = a.index("--")
    sys.exit(run(a[1], a[2], a[cut + 1:], [a[i + 1] for i in range(3, cut) if a[i] == "--env"]))
