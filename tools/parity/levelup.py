#!/usr/bin/env python3
"""levelup.py -- Milestone 128 (PHASE2.md P8): "<name> leveled up!" and "<name>'s job level up!" in drawn battles, for every member
of the roster that can fight (0..20) in each of the five places, with default and typed names, five level-ups one after the other.

usage: levelup.py plan <battles> >PLAN            FFD_BTL_SWEEP's plan (game/battle_sweep.cpp); run ffd with FFD_SWEEP_DRAW=1 FFD_TEXT_LOG=1
                                                  and the --name arguments `levelup.py names` prints
       levelup.py check <main.obb> <log> <battles>

The battle j has member (j + 4k) % 21 in place k: 21 battles put each member in each place. The expected lines are the stored texts
0x103 / 0x105 of system_message.dat with the member's name in the tag's place (what the original's parser makes of them: emu_texts.py).
"""
import re
import sys

import obb as obbmod

MEMBERS = 21
TYPED = {4: "Typed", 11: "Wwwwww", 16: "Mo"}  # (six letters: the longest the name page takes)
# The boss's HP is 1 and it waits for ever; one seed per battle in which the party soon hits it. (Argy heals 12/150 with his ice.)
SEEDS = [1, 1, 2, 4, 2, 1, 6, 2, 2, 1, 2, 1, 1, 1, 4, 1, 4, 5, 2, 4, 2]
OTHER = {2: 150, 19: 150}


def party(j):
    return [(j + 4 * k) % MEMBERS for k in range(5)]


def order(n):
    """Few battles: first the ones that show every member once."""
    js = [0, 1, 2, 3, 20]
    return (js + [j for j in range(MEMBERS) if j not in js])[:n]


def plan(n):
    for j in order(n):
        print("battle 12 %d %d 4000 /dev/null\nparty %d %d %d %d %d" % ((OTHER.get(j, 151), SEEDS[j]) + tuple(party(j))))
        for k, m in enumerate(party(j)):
            print("member %d 1 %d 1 0\njobcap %d 5" % (m, k + 2, m))
        print("php 9000\npoke 5 5 0x40c ffffff0f\n" + "\n".join("ehp %d 1" % x for x in range(5, 4000, 50)) + "\nconfirm 8\nend")


def texts(path):
    d = obbmod.Obb(path).read("system_message.dat")

    def entry(table, i):  # English: the second of six languages
        p = int.from_bytes(d[4 + 4 * table:8 + 4 * table], "little") + 2
        for _ in range(6 * i + 1):
            p += 3 + int.from_bytes(d[p:p + 2], "big")
        return d[p + 2:p + 2 + int.from_bytes(d[p:p + 2], "big")].decode()
    return entry


def check(path, log, n):
    entry = texts(path)
    name = lambda m: TYPED.get(m) or entry(4, m)
    blocks = re.split(r"^sweep: battle \d+/\d+$", open(log, errors="replace").read(), flags=re.M)[1:]
    if len(blocks) != n:
        sys.exit("FAIL levelup: %d battles ran, want %d" % (len(blocks), n))
    drawn = set(re.findall(r"^drawn: (.*)$", "".join(blocks), re.M))
    bad, lines, seen = 0, 0, set()
    for j, b in zip(order(n), blocks):
        want = []
        for m in party(j):
            for t in (0x103, 0x105):
                want.append(entry(0, t).replace("<cha<blv0>>", name(m)))
        got = [x for x in re.findall(r"^battle: top: (.*)$", b, re.M) if "level" in x]
        if got != want or [x for x in want if x not in drawn]:
            bad += 1
            print("DIFF levelup: battle %d: %s\n  want %s" % (j, got, want))
        lines += len(got)
        seen.update(party(j))
    print("levelup: %d battles, %d lines, %d of %d members, %d battles differ" % (n, lines, len(seen), MEMBERS, bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    if sys.argv[1] == "plan":
        plan(int(sys.argv[2]))
    elif sys.argv[1] == "names":
        print(" ".join("--name %d:%s" % x for x in TYPED.items()))
    else:
        check(sys.argv[2], sys.argv[3], int(sys.argv[4]))
