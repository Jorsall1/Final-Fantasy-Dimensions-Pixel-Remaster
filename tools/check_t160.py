#!/usr/bin/env python3
"""check_t160.py -- T160 (Milestone 219): the looping status marks and the doom digits stand with their actor, on a back attack too.
From FFD_T160_LOG=1's lines: "t160 actor <tick> <k> <x y off_x off_y: verified> <drawn anchor x y> <drawn box> <mirrored> <flip> <moving>",
"t160 mark <tick> <kind> <verified x y> <drawn x y> <flip> <mirrored>", "t160 digit <tick> <digit> <verified x y> <drawn left y> <flip> <mirrored>".
Per picture: the mark's owner is the actor whose verified place + offset is the mark's; its drawn place = the owner's drawn anchor + the verified
offset (mirrored on a back attack) and looks as the owner's flip under the mirror says; the anchor lies in the owner's drawn box. The digits' pair stands
over its owner the same way, tens left of units, never flipped.
usage: check_t160.py <log> [--mirrored 0|1] [--actors k,k,...] [--doom] [--min N]"""
import argparse
import collections
import re


def main():
    p = argparse.ArgumentParser()
    p.add_argument("log")
    p.add_argument("--mirrored", type=int, default=0)
    p.add_argument("--actors", default="", help="these actors must have had a mark")
    p.add_argument("--doom", type=int, default=-1, help="the actor who has the doom count")
    p.add_argument("--min", type=int, default=30)
    a = p.parse_args()
    actors, marks, digits, bad, had, kinds = {}, 0, 0, [], collections.Counter(), set()
    pair = []

    def owner(x, y):
        return min((abs(v[0] + v[2] - x) + abs(v[1] + v[3] - y), k) for k, v in actors.items())

    def close_pair():
        if len(pair) == 2 and not pair[0][0] + 12 <= pair[1][0]:
            bad.append("digits: the tens at %.1f, the units at %.1f" % (pair[0][0], pair[1][0]))
        pair.clear()

    for l in open(a.log, errors="replace"):
        m = re.match(r"t160 (actor|mark|digit) (.*)", l)
        if not m:
            continue
        v = [float(x) for x in m[2].split()]
        if m[1] == "actor":
            close_pair()
            actors[int(v[1])] = v[2:]
            if int(v[12]) != a.mirrored:
                bad.append("actor %d drawn with mirror %d" % (v[1], v[12]))
            continue
        side = -1 if a.mirrored else 1
        if m[1] == "mark":
            close_pair()
            marks += 1
            d, k = owner(v[2], v[3])
            if d > 3:
                bad.append("mark %d at (%.0f, %.0f): nobody stands there" % (v[1], v[2], v[3]))
                continue
            w = actors[k]
            had[k] += 1
            kinds.add(int(v[1]))
            wx, wy = w[4] + side * (v[2] - w[0]), w[5] + (v[3] - w[1])
            if abs(v[4] - wx) > 2 or abs(v[5] - wy) > 2:
                bad.append("mark %d of actor %d drawn at (%.1f, %.1f), its actor's place says (%.1f, %.1f)" % (v[1], k, v[4], v[5], wx, wy))
            if int(v[6]) != (int(w[11]) ^ a.mirrored):
                bad.append("mark %d of actor %d looks the wrong way (flip %d)" % (v[1], k, v[6]))
            if not w[12] and not w[6] - 16 <= w[4] <= w[8] + 16:
                bad.append("actor %d: anchor %.1f outside its picture %.1f..%.1f" % (k, w[4], w[6], w[8]))
        else:
            digits += 1
            k = a.doom
            w = actors[k]
            had[k] += 1
            wx = w[4] + side * (v[2] + 8 - w[0]) - 8
            if abs(v[4] - wx) > 2:
                bad.append("digit %d of actor %d drawn at %.1f, its actor's place says %.1f" % (v[1], k, v[4], wx))
            if int(v[6]) != 0:
                bad.append("digit %d is drawn mirrored" % v[1])
            pair.append((v[4], int(v[1])))
    close_pair()
    miss = [k for k in (int(x) for x in a.actors.split(",") if x) if not had[k]]
    if miss:
        bad.append("no mark on actors %s" % miss)
    if marks + digits < a.min or (a.doom >= 0 and not digits):
        bad.append("only %d marks and %d digits drawn" % (marks, digits))
    print("%s t160 %s: %d marks of kinds %s, %d digits, actors %s, mirrored %d; %d faults" % (
        "FAIL" if bad else "ok  ", a.log, marks, sorted(kinds), digits, dict(sorted(had.items())), a.mirrored, len(bad)))
    for x in list(dict.fromkeys(bad))[:5]:
        print("     " + x)
    return 1 if bad else 0


raise SystemExit(main())
