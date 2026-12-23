#!/usr/bin/env python3
"""make_android_pack.py RELEASE.apk GAME.pack OUT.pack: the Android app without the game (manifest, icon, code) for the builder, and the list
of what its APK holds: "app" files lie in this pack (as the APK stores them), "data" files come from the finished PC game folder. No file of the
player's original game goes in (checked against every file of orig/android and of main.obb's own list), no key, no signature."""
import hashlib, os, subprocess, sys, zipfile
apk, game, out = sys.argv[1:4]
R = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
sha = lambda b: hashlib.sha256(b).hexdigest()
rows, app = [], []
have = {l.split(" ", 3)[3]: l.split(" ", 3) for l in zipfile.ZipFile(game).read("files.txt").decode().splitlines()}
with zipfile.ZipFile(apk) as z:
    for i in z.infolist():
        n = i.filename
        if n.startswith("META-INF/"): continue
        b = z.read(i)
        if n.startswith("assets/"):
            h, size, _, _ = have[n]
            assert i.compress_type == zipfile.ZIP_STORED and h == sha(b) and int(size) == len(b), "the PC pack has another " + n
            rows.append(f"{h} {size} data {n}")
        else:
            rows.append(f"{sha(b)} {len(b)} app {n}"); app.append((i, b))
missing = {n for n in have if n.startswith("assets/") and not n.startswith("assets/override/")} - {r.split(" ", 3)[3] for r in rows}
assert not missing, missing
theirs = set()
for d, _, fs in os.walk(os.path.join(R, "orig/android")): theirs |= {sha(open(os.path.join(d, f), "rb").read()) for f in fs}
for p in ("base.apk", "split_asset_pack.apk"):
    with zipfile.ZipFile(os.path.join(R, "orig/android", p)) as z: theirs |= {sha(z.read(i)) for i in z.infolist() if i.file_size > 4}
for i, b in app:
    assert sha(b) not in theirs, "a file of the original game: " + i.filename
    assert i.filename in ("AndroidManifest.xml", "classes.dex", "resources.arsc", "lib/arm64-v8a/libSDL2.so", "lib/arm64-v8a/libmain.so") or i.filename.startswith("res/"), i.filename
with zipfile.ZipFile(out, "w") as z:
    def add(n, b, how):
        i = zipfile.ZipInfo(n, (2026, 1, 1, 0, 0, 0)); i.compress_type = how; z.writestr(i, b)
    add("files.txt", ("\n".join(rows) + "\n").encode(), zipfile.ZIP_DEFLATED)
    for i, b in app: add("apk/" + i.filename, b, i.compress_type)
print(f"android pack: {len(app)} files of the app, {len(rows) - len(app)} from the game folder, {os.path.getsize(out) / 1e6:.1f} MB")
