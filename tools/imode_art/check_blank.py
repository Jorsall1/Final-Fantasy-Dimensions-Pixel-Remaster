#!/usr/bin/env python3
"""check_blank.py SRC.tsv LOG... -- T174 (user 2026-12-23: "Anything else like this? Can you search?"): draws that show nothing where the original shows something, as Cid
beside Argy did. LOG: FFD_ART_LOG files (each i-mode picture drawn in a battle / effect: the Android region asked for and the i-mode quads drawn for it); SRC.tsv:
ffd --dump-art-sources. A draw is blank when its Android region has at least MIN solid pixels and its i-mode quads together fewer than 3. Exit 1: some are."""
import collections, functools, os, re, sys
import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import imode_anime as A
from check_battle_art import decode

MIN = 24
ROOT = A.ROOT
source = {l.split("\t")[0][:-4]: l.split("\t")[2] for l in open(sys.argv[1]) if l.split("\t")[1] == "imode"}


@functools.lru_cache(None)
def android(name):
    return np.asarray(decode(A.android_obb().read(name + ".dat")))[..., 3] > 40


@functools.lru_cache(None)
def imode(name, file):
    f = source.get(name, "")
    if os.path.basename(f) != file: return None
    return np.array(Image.open(f if f.startswith("/") else os.path.join(ROOT, f)).convert("RGBA"))[..., 3] > 40


def solid(a, x0, y0, x1, y1):
    return int(a[max(0, int(round(y0))):max(0, int(round(y1))), max(0, int(round(x0))):max(0, int(round(x1)))].sum())


seen, blank, skipped, unread = set(), {}, collections.Counter(), collections.Counter()
for log in sys.argv[2:]:
    for l in open(log, errors="replace"):
        m = re.match(r"(\S+) (\S+) (.*?) :(.*)$", l)
        if not m: continue
        name, file, call, quads = m.groups()
        if "@" in quads: skipped["effect pieces (check_effect_art.py)"] += 1; continue
        c = list(map(float, call.split()))
        u, v, uw, vh = c[4:8]
        key = (name, file, u, v, uw, vh, quads)
        if key in seen: continue
        seen.add(key)
        i = imode(name, file)
        if i is None: unread[name + " " + file] += 1; continue
        want = solid(android(name), u, v, u + uw, v + vh)
        got = 0
        for q in quads.split(";"):
            p = [tuple(map(float, x.split(",")))[:2] for x in q.split()]
            if p: got += solid(i, min(a for a, _ in p), min(b for _, b in p), max(a for a, _ in p), max(b for _, b in p))
        if want >= MIN and got < 3: blank.setdefault((name, file, u, v, uw, vh), (want, got, os.path.basename(log)))
for k, w in sorted(blank.items()): print("BLANK %s (%s) region %g %g %g %g: the original has %d solid pixels, ours %d (%s)" % (*k, *w))
print("check_blank: %d different draws of %d pictures, %d blank; not judged: %s; no file: %s" %
      (len(seen), len({k[0] for k in seen}), len(blank), dict(skipped), dict(unread.most_common(5))))
sys.exit(1 if blank or not seen else 0)
