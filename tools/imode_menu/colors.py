#!/usr/bin/env python3
"""colors.py -- the colours the i-mode game's code passes to its drawing (build 1.7.0): every opaque int constant (ldc, sipush, iconst_m1)
that is the last argument of a call (j.j(int) setColor, j.a(Graphics, argb), o.a(q, x, y, argb), ...), and every opaque int that an ldc
loads anywhere (a colour picked by a branch first, e.g. F26522, then passed on). Used by check_place.py: a menu
text's colour must be one of them. Read-only; no Java needed.
  colors.py           prints the set (AARRGGBB) and where each is used (class.method count)"""
import collections, os, sys

sys.path[:0] = [os.path.dirname(os.path.abspath(__file__))]
import read_jar as R


def colors(build="Gladiator"):
    """{argb: Counter(class.method)}"""
    z = R.open_jar(build)
    out = collections.defaultdict(collections.Counter)
    for f in z.namelist():
        if not f.endswith(".class"):
            continue
        for nm, code in R.methods(f):
            for (s, n, a), (_, n2, _) in zip(code, code[1:]):
                if n in ("ldc", "ldc_w") and isinstance(a, str) and a.startswith("0x") and (int(a, 16) & 0xff000000) == 0xff000000:
                    out[int(a, 16)][f[:-6] + "." + nm.split("(")[0]] += 1
                    continue
                if not n2.startswith("invoke"):
                    continue
                v = None
                if n == "iconst_m1":
                    v = -1
                elif n == "sipush" and a < 0:
                    v = a
                if v is not None and (v & 0xff000000) == 0xff000000:
                    out[v & 0xffffffff][f[:-6] + "." + nm.split("(")[0]] += 1
    return out


if __name__ == "__main__":
    for c, where in sorted(colors().items()):
        print(f"{c:08X} {sum(where.values()):4d}  " + " ".join(f"{k}:{v}" for k, v in where.most_common(5)))
