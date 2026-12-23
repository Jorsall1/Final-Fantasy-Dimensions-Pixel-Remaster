#!/usr/bin/env python3
"""pack_apk.py BASE.apk OUT.apk ROOT_WITH_LIB_AND_DEX -- BASE (aapt2's manifest and resources) + classes.dex + lib/ + the game's data.

The data files are exactly the PC folder's (tools/win/pc_files.txt, through folder_clean.py's mapping), under the same names, stored
without compression: the game reads them inside the APK (src/platform/assets_android.cpp). zipalign and the signature come after."""
import os, sys, zipfile

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
sys.path.insert(0, os.path.join(ROOT, "tools/win"))
import folder_clean

base, out, extra = sys.argv[1:4]
STAMP = (2020, 1, 1, 0, 0, 0)  # (one fixed time: the same input gives the same APK)


def put(z, name, data, how):
    i = zipfile.ZipInfo(name, STAMP)
    i.compress_type, i.external_attr = how, 0o644 << 16
    z.writestr(i, data)


names = [l.strip() for l in open(folder_clean.LIST) if l.strip() and not l.startswith("#")]
with zipfile.ZipFile(base) as b, zipfile.ZipFile(out, "w") as z:
    for i in b.infolist():
        put(z, i.filename, b.read(i), i.compress_type)
    for d, _, fs in sorted(os.walk(extra)):
        for f in sorted(fs):
            p = os.path.join(d, f)
            put(z, os.path.relpath(p, extra), open(p, "rb").read(), zipfile.ZIP_STORED if f.endswith(".so") else zipfile.ZIP_DEFLATED)
    for n in names:
        if n.startswith("assets/override/"):
            continue  # (the PC's folder for the player's own pictures: not on Android)
        put(z, n, open(folder_clean.source(n), "rb").read(), zipfile.ZIP_STORED)
print(f"{out}: {len(names)} data files, {os.path.getsize(out) / 1e6:.1f} MB")
