#!/usr/bin/env python3
"""Battles that show every weapon picture an item has (each sheet and palette once, in the first or the second hand) in the hands of every
job, for `FFD_BTL_SWEEP=<plan> FFD_SWEEP_DRAW=1 FFD_ART_LOG=<log> ffd` (tests: block battle_art).
  weapon_battles.py <plan file> [steps]"""
import struct, sys

import imode_anime as A


def items():
    """[(item, kind, sheet, palette)] of boot_data.dat's weapons (LoadItemData @ 0x3ddbf4: two names, then 0x36 bytes: the kind first,
    the sheet at 43, the palette at 44)"""
    b = A.android_obb().read("boot_data.dat")
    at = struct.unpack_from("<I", b, 0x14)[0]
    n, at, out = b[at] << 8 | b[at + 1], at + 2, []
    for i in range(n):
        for _ in range(2): at += 1 + b[at]
        out.append((i, b[at], b[at + 43], b[at + 44]))
        at += 0x36
    return [r for r in out if 1 <= r[1] <= 15]


def main(path, steps):
    looks = {}
    for i, _, sheet, pal in items(): looks.setdefault((sheet, pal), i)
    arms = [looks[k] for k in sorted(looks)]
    arms += [looks[k] for k in sorted(looks) if k[1] == min(p for s, p in looks if s == k[0])]  # (again, in the other hand)
    second = len(looks)
    out, party = [], (0, 1, 2, 3, 4)
    for n, at in enumerate(range(0, len(arms), 5)):
        out += ["battle 0 1 %d %d /dev/null" % (n + 1, steps), "party %d %d %d %d %d" % party]
        out += ["member %d 30 %d 5 %d" % (m, (5 * n + m) % 19 + 1, m & 1) for m in party]
        for m in party:
            w = arms[(at + m) % len(arms)]
            hands = (0, w) if at + m >= second else (w, 0)
            out.append("equip %d %d %d -1 -1 -1" % ((m,) + hands))
        out += ["php 9000", "floor 0 99999 900"] + ["job %d 1 0 1 -1 4 -1 0 0" % m for m in party for _ in range(3)] + ["end"]
    open(path, "w").write("\n".join(out) + "\n")
    print("weapon_battles: %d weapon pictures, %d battles" % (len(looks), out.count("end")))


if __name__ == "__main__":
    main(sys.argv[1], int(sys.argv[2]) if len(sys.argv) > 2 else 400)
