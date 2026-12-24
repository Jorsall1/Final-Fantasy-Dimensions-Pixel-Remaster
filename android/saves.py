#!/usr/bin/env python3
"""saves.py SERIAL APK PART... -- the saves in the emulator with the debug APK (android/test/saves_test.sh has the rules themselves).
  page    the first start with a virtual pad: page, Android's switch, the game goes on; save; uninstall, install: the same save (Android 15)
  refuse  played without access, warned at each start, the folder untouched; access later
  pc      a PC save copied in is taken, given back byte for byte, goes on in the Linux build; a bad file changes nothing; which files are opened
  kill, kill2   the app killed at 4 moments of a save each
  update  OLD.apk (env OLD, a release) with a save, then APK (env NEW, a release) over it
  newkey  after "update": an APK with another key (env OTHER, the builder's) is refused and changes nothing; the README's way for a lost key: the app
          deleted, that APK installed: the save is there
  old     Android 10: its question, saved, uninstalled, installed; refused for good (keys instead of a pad)
  looks   the page in seven languages and on small screens -> build/android/saves/page_*.png
Everything in the folder and the app is deleted first: emulators only."""
import hashlib, os, random, re, subprocess, sys, time
from pad import ADB, Pad

PKG, FOLDER, LOG = "com.ffd.pixelremaster", "/sdcard/Documents/FFD Pixel Remaster", "files/t_saves.txt"
R = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
OUT, PC = R + "/build/android/saves", R + "/tools/fixtures/t66_playtest_save.bin"
s, apk = sys.argv[1:3]
bad = 0
SAVE = "\n".join(l for l in open(R + "/build/test/save.txt").read().splitlines() if "screenshot" not in l) + "\n"


def adb(*a, data=None): return subprocess.run([ADB, "-s", s, *a], capture_output=True, timeout=90, input=data).stdout
def sh(c): return adb("shell", c).decode(errors="replace").strip()
def own(name="save.bin"): return adb("exec-out", f"run-as {PKG} cat files/save/{name}")
def shared(name="save.bin"): return adb("exec-out", f"cat '{FOLDER}/{name}' 2>/dev/null")
def log(): return adb("exec-out", f"run-as {PKG} cat {LOG} 2>/dev/null").decode(errors="replace")
def shot(name): open(f"{OUT}/{name}.png", "wb").write(adb("exec-out", "screencap", "-p"))
def front(what): return what in sh("dumpsys activity activities | grep -E 'topResumedActivity|mResumedActivity'")
def md(b): return hashlib.md5(b).hexdigest()[:8] if len(b) == 260000 else f"{len(b)} bytes"
def names(): return sh(f"ls '{FOLDER}' '{FOLDER}/backups' 2>/dev/null").split("\n")
def key(*k): [(sh(f"input keyevent {x}"), time.sleep(0.4)) for x in k]


class Stop(Exception): pass


def check(what, ok, more=""):
    """a failed check ends its part: what follows builds on it, and would only wait for its time limits"""
    global bad
    bad += not ok
    print(("ok    " if ok else "FAIL  ") + what + (f": {more}" if more else ""), flush=True)
    if not ok:
        shot("failed_" + s[-4:])
        print("\n".join(log().splitlines()[-12:]))
        raise Stop
    return ok


def until(f, limit=12):
    t = time.time()
    while time.time() - t < limit:
        if f(): return True
        time.sleep(0.2)
    return False


def install(fresh=True, a=None):
    if fresh: adb("uninstall", PKG)
    r = adb("install", "-r", "-t", a or apk).decode()
    if "Success" not in r: sys.exit("not installed: " + r)


def clean(): sh(f"rm -rf '{FOLDER}'")
def allow(on=True): sh(f"appops set --uid {PKG} MANAGE_EXTERNAL_STORAGE {'allow' if on else 'default'}")


def start(args="--scene game --mute", replay=None):
    sh(f"am force-stop {PKG}; run-as {PKG} rm -f {LOG}")
    if replay:
        adb("exec-in", f"run-as {PKG} sh -c 'mkdir -p files; cat >files/t_replay.txt'", data=replay.encode())
        args += f" --replay /data/data/{PKG}/files/t_replay.txt"
    sh(f"am start -W -n {PKG}/.GameActivity --es args '{args} --log /data/data/{PKG}/{LOG}' --es env FFD_KEY_LOG=1")


def save(wait=True):
    """a game saved in File 1 by the menu, the app ended"""
    start("--scene field --no-encounters --mute", SAVE)
    if wait: check("a game is saved in the menu", until(lambda: "\nframes: " in log(), 40), ", ".join(re.findall(r"written.*|folder's copy after.*", log())[-4:]))


def title(): return until(lambda: "save: save.bin:" in log(), 15)


def give(p, what):
    """the page, its button, Android's switch, all with the pad"""
    until(lambda: front(PKG)); time.sleep(1.2)
    shot(f"{what}_1"); p.press("a", after=1.5)
    there = until(lambda: front("com.android.settings"), 6); time.sleep(0.8)
    shot(f"{what}_2")
    x = adb("exec-out", "uiautomator dump /dev/tty").decode(errors="replace")  # (tapped: Android 15's page does not let a D-pad reach its switch)
    m = re.search(r'checkable="true"[^>]*bounds="\[(\d+),(\d+)\]\[(\d+),(\d+)\]"', x)
    if m: l, t, r, b = map(int, m.groups()); sh(f"input tap {(l + r) // 2} {(t + b) // 2}")
    ok = until(lambda: front(PKG), 5) and until(lambda: "access: given" in log(), 8)
    check(f"{what}: the page with the pad, Android's switch tapped, the game goes on by itself", there and ok)
    time.sleep(1); shot(f"{what}_3")


def page():
    clean(); install()
    with Pad(s, name="t saves") as p:
        time.sleep(1); start(); give(p, "first")
        check("the title found the folder", title())
        save(); a = own()
        check("the same save in both places", len(a) == 260000 and shared() == a, md(a))
        install(); start(); give(p, "again")
        check("uninstalled, installed: the same save, byte for byte", title() and own() == a and shared() == a and "1 files" in log(), md(own()))
        start(); check("the next start: no page", title() and "access: page" not in log())


def refuse():
    clean(); install(); sh(f"mkdir -p '{FOLDER}'"); adb("push", PC, FOLDER + "/save.bin"); pc = open(PC, "rb").read()
    start(); time.sleep(1); key("DPAD_RIGHT", "BUTTON_A")
    check("Play without it: the game runs", title() and "access: not given" in log() and "only the app's own copy" in log())
    start(); time.sleep(1.5); shot("refused_again"); key("BUTTON_A")
    check("the next start says it again, one press goes on", title() and "access: page again" in log())
    check("the folder is untouched", shared() == pc and len(names()) <= 3, " ".join(names()))
    allow(); start(); check("access later: its save is there", title() and own() == pc and shared() == pc)


def pc():
    clean(); install(); allow(); save(); a = own(); pcs = open(PC, "rb").read()
    adb("push", PC, FOLDER + "/save.bin"); start()
    check("a PC save copied in is taken", title() and own() == pcs and shared() == pcs, " ".join(re.findall(r"save: .*", log())[-3:]))
    check("the replaced one is kept", any(shared("backups/" + n) == a for n in names() if n.startswith("save 2")))
    for what, data in (("cut short", pcs[:90000]), ("a broken sum", pcs[:0x80 + 77] + bytes([pcs[0x80 + 77] ^ 1]) + pcs[0x80 + 78:])):
        adb("exec-in", f"cat >'{FOLDER}/save.bin'", data=data); start()
        check(f"a bad file ({what}) changes nothing", title() and own() == pcs and shared() == pcs)
    sh(f"am force-stop {PKG}"); allow(False); start("--scene field --no-encounters --mute", SAVE); time.sleep(1)  # (the page waits: every file of the game itself comes after it)
    pid = sh(f"pidof {PKG}")
    adb("root"); time.sleep(1.5); adb("wait-for-device")
    st = subprocess.Popen([ADB, "-s", s, "shell", f"strace -f -s 300 -e trace=file -p {pid} 2>&1 | grep -E '\"/(sdcard|storage|mnt)'"], stdout=subprocess.PIPE)
    time.sleep(1.5); allow(); until(lambda: "\nframes: " in log(), 40); sh(f"am force-stop {PKG}")
    paths = sorted(set(re.findall(r'"(/(?:sdcard|storage|mnt)[^"]*)"', st.communicate(timeout=20)[0].decode(errors="replace"))))
    mine = [q for q in paths if "/Documents/FFD Pixel Remaster" in q]
    up = [q for q in paths if q not in mine and "/storage/emulated/0/Documents".startswith(q.rstrip("/"))]
    check("in shared storage nothing but its own folder is opened", any(q.endswith("save.bin.new") for q in mine) and len(mine) + len(up) == len(paths), f"{[q.split('/')[-1] for q in mine]};  others: {[q for q in paths if q not in mine]}")
    save(); b = shared(); d = OUT + "/pcdir"; os.makedirs(d, exist_ok=True); open(d + "/save.bin", "wb").write(b)
    open(d + "/r.txt", "w").write("300 quit\n")
    t = subprocess.run([R + "/build/release/ffd", "--scene", "game", "--mute", "--replay", d + "/r.txt"], cwd=R, capture_output=True, timeout=60, text=True,
                       env=dict(os.environ, FFD_SAVE_DIR=d, SDL_VIDEODRIVER="offscreen")).stdout
    n = re.findall(r"save: save.bin: .*", t)
    check("saved on Android, read by the PC build, unchanged", b == own() and b != pcs and bool(n) and open(d + "/save.bin", "rb").read() == b, " ".join(n))


def kill2(): kill(4)


def kill(seed=3):
    clean(); install(); allow(); save()
    adb("push", PC, FOLDER + "/save.bin"); start(); title()
    t0, at = time.time(), []
    start("--scene field --no-encounters --mute", SAVE); pid = sh(f"pidof {PKG}")
    until(lambda: "save: written" in log(), 30); mid = time.time() - t0
    rnd = random.Random(seed)
    for _ in range(4):
        adb("push", PC, FOLDER + "/save.bin"); start(); title(); was = own()
        t0 = time.time(); start("--scene field --no-encounters --mute", SAVE); wait = mid + rnd.uniform(-0.5, 0.15) - (time.time() - t0)
        time.sleep(max(0, wait)); sh(f"run-as {PKG} kill -9 $(pidof {PKG})")
        o, d = own(), shared(); start(); ok = title()
        at.append("old" if o == was else "new")
        if not (len(o) == len(d) == 260000 and ok and own() == shared() == o): check(f"killed: {at}", False, f"{md(was)} {md(o)} {md(d)} {md(own())}")
    check("killed at 4 moments: always a whole save, the same in both places after", len(at) == 4, " ".join(at))


def update():
    clean(); install(a=os.environ["OLD"]); sh(f"monkey -p {PKG} -c android.intent.category.LAUNCHER 1"); time.sleep(6)
    sh(f"am force-stop {PKG}"); adb("root"); time.sleep(1.5); adb("wait-for-device")
    d = f"/data/data/{PKG}/files/save"
    adb("push", PC, "/data/local/tmp/s.bin"); u = sh(f"stat -c %u /data/data/{PKG}")
    sh(f"mkdir -p {d}; cp /data/local/tmp/s.bin {d}/save.bin; chown -R {u}:{u} {d}; restorecon -R {d}")
    v = lambda: re.findall(r"versionCode=(\d+)", sh(f"dumpsys package {PKG}"))[0]
    was = v(); install(False, os.environ["NEW"]); now = v(); allow()
    sh(f"monkey -p {PKG} -c android.intent.category.LAUNCHER 1"); pcs = open(PC, "rb").read()
    check(f"version {was} -> {now} over it: the save is there, and in the folder", until(lambda: shared() == pcs, 15) and adb("exec-out", f"cat {d}/save.bin") == pcs)
    time.sleep(3); shot("update")


def newkey():
    pcs, other = open(PC, "rb").read(), os.environ["OTHER"]
    d = f"/data/data/{PKG}/files/save"
    r = subprocess.run([ADB, "-s", s, "install", "-r", other], capture_output=True, timeout=90); t = (r.stdout + r.stderr).decode()
    check("an APK with another key is refused, the app and its save stay", "UPDATE_INCOMPATIBLE" in t and adb("exec-out", f"cat {d}/save.bin") == pcs, "".join(re.findall(r"INSTALL_\w+", t)[:1]))
    install(True, other); check("deleted: the folder's save stays", shared() == pcs)
    allow(); sh(f"monkey -p {PKG} -c android.intent.category.LAUNCHER 1")
    check("the other APK installed: the save is there", until(lambda: adb("exec-out", f"cat {d}/save.bin") == pcs, 15) and shared() == pcs)
    time.sleep(3); shot("newkey")


def old():
    clean(); install()
    ask = lambda: front("permissioncontroller") or front("packageinstaller")
    def yes(ok):
        until(lambda: front(PKG)); time.sleep(1.5); key("BUTTON_A"); time.sleep(1.5)
        x = adb("exec-out", "uiautomator dump /dev/tty").decode(errors="replace")
        b = re.search(r'resource-id="[^"]*permission_%s[^"]*button"[^>]*bounds="\[(\d+),(\d+)\]\[(\d+),(\d+)\]"' % ("allow" if ok else "deny"), x)
        if b: l, t, r, m = map(int, b.groups()); sh(f"input tap {(l + r) // 2} {(t + m) // 2}")
        return bool(b)
    start(); q = yes(True); check("Android 10: its question answered, the game goes on by itself", q and title() and "access: given" in log())
    save(); a = own(); check("the same save in both places", len(a) == 260000 and shared() == a, md(a))
    install(); start(); yes(True); check("uninstalled, installed: the same save", title() and own() == a and shared() == a)
    install(); start(); yes(False); time.sleep(1); shot("old_refused"); check("refused: the page stays", front(PKG) and "access: given" not in log())
    key("DPAD_RIGHT", "BUTTON_A"); check("... and the game runs without", title() and shared() == a)


def looks():
    clean(); install()
    size = sh("wm size").split()[-1]
    for n, (l, wh) in enumerate((("en-US", ""), ("ja-JP", ""), ("fr-FR", ""), ("zh-CN", ""), ("zh-TW", ""), ("ko-KR", ""), ("es-ES", ""), ("fr-FR", "480x640"), ("ja-JP", "720x720"), ("fr-FR", "1080x2520"))):
        sh(f"am force-stop {PKG}; wm size {wh or 'reset'}; wm density {160 if wh == '480x640' else 'reset'}; cmd locale set-app-locales {PKG} --locales {l}")
        time.sleep(0.5); start(); time.sleep(2); shot(f"page_{n}")
    sh(f"wm size reset; wm density reset; cmd locale set-app-locales {PKG} --locales ''")
    from PIL import Image
    sheet = Image.new("RGB", (2400, 2160), (90, 0, 90))
    for n in range(10):
        im = Image.open(f"{OUT}/page_{n}.png").convert("RGB"); im.thumbnail((790, 530)); sheet.paste(im, (n % 3 * 800, n // 3 * 540))
    sheet.save(OUT + "/pages.png"); print("look at", OUT + "/pages.png")


if __name__ == "__main__":
    os.makedirs(OUT, exist_ok=True)
    sh("settings put secure immersive_mode_confirmations confirmed")  # (Android's own one-time tip)
    for part in sys.argv[3:]:
        t = time.time()
        try: globals()[part]()
        except Stop: pass
        print(f"--- {part}: {time.time() - t:.0f} s", flush=True)
    print("saves:", "all passed" if not bad else f"{bad} FAILED")
    sys.exit(bool(bad))
