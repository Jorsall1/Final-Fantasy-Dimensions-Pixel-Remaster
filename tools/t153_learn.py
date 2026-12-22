#!/usr/bin/env python3
"""t153_learn.py -- Milestone 216, PHASE2.md T153 (b): A RECOLOURED JOB LEARNS AN ABILITY, SETS IT AND USES IT (with "Characters Can Use All Jobs").

One run with the pad: Sol as a Ranger (the Darkness side's job) and Nacht as a Seer (the Light side's), both at job level 0 with 9999 JP of the job
(--member-word m:0xec+2j) and the level cap 20, two helpers (members 12, 13); battle 1 is won (FFD_BATTLE_AT's first tick) and the job levels teach
the job's abilities / spells; the Ability page: Sol sets Backup (74), Nacht Res. Element (71); then battle 1 again (the second tick): Sol
uses Backup, Nacht casts Barfire (234) through Res. Element. The checks:
  - both battles step for step the original's (tools/parity/emu_ticks.py: 0 mismatches; the records after each: EXP, JP, job levels, learnt);
  - both abilities unknown before battle 1, known after it, and named by a "learned!" / "acquired!" line; both jobs at level 20;
  - the Ability page's lists and the records after the visit = the original's (tools/parity/ability_expect.py, CreateSelectAbilityList from
    the records the battle left), both abilities in the lists and in a slot after the visit;
  - the second battle: the commands Backup / Res. Element in the members' lists, both used by the pad.
  - --same A B: the run with the option off (FFD_ALL_JOBS=0) has the same lists, slots and battle traces: the option changes nothing here.

usage: t153_learn.py --write <out> <name>            the replay <out>/<name>.txt; prints the run's "<env>|<ffd args>"
       t153_learn.py --check <out> <name> [--expect-fail]
       t153_learn.py --same <out> <name A> <name B>
"""
import os
import re
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import t33_abil as t33

# member, job, ability, its command, the ability's name in the log, the line its use prints
WANT = [(0, 10, 74, 36, "Backup", r"^battle: top: Backup$|^battle: top: Followed up on an ally's attack!$"),
        (4, 17, 71, 20, "Res. Element", r"^battle: Nacht casts Barfire \(\d+ MP\)$")]
AT = 2600  # the second battle's tick


def args():
    a = ["--battle 1 --party 0,4,12,13 --jobs 10,17"]
    for m, j, *_ in WANT:
        a.append("--job %d:%d:20:0 %s" % (m, j, t33.jp_word(m, j, 9999)))
    return " ".join(a)


def keys():
    k = ["%d press confirm" % f for f in range(450, 4400, 20)]
    f = 4500
    k += ["%d press menu" % f, "%d press up" % (f + 34), "%d press confirm" % (f + 44), "%d press confirm" % (f + 54)]
    f += 90

    def p(b, n=1):
        nonlocal f
        for _ in range(n):
            k.append("%d press %s" % (f, b))
            f += 12
    for n, row in enumerate(ROWS):  # slot 0, the list's row of the ability, then the next member
        p("confirm"), p("down", row), p("confirm")
        k.append("%d screenshot build/test/t153_learn_page_%d.png" % (f, n))
        f += 12
        if n == 0:
            p("r")
            f += 20
    p("cancel", 3)
    return k + BATTLE + ["%d quit" % QUIT]


ROWS = [4, 3]  # ([ 5 72 73 74 75 ] / [ 12 26 71 70 ]: row 0 = remove, row r = the list's id r - 1)
# the second battle, one window after the other (Argy and D. Knight defend; Sol: Down 2 = Backup, on himself; Nacht: Down 3 = Res. Element, its
# first spell, a target), then Confirm to the end
BATTLE = ['5500 press right', '5512 press confirm', '5524 press confirm', '5570 press right', '5582 press confirm', '5594 press confirm',
          '5640 press down', '5650 press down', '5660 press confirm', '5680 press confirm',
          '5790 press down', '5800 press down', '5810 press down', '5820 press confirm', '5832 screenshot build/test/t153_learn_barfire.png',
          '5840 press confirm', '5860 press confirm'] + ["%d press confirm" % f for f in range(5900, 8000, 20)]
QUIT = 8100


def known(rec, ability):  # MEMBER_STATUS +0x9c: the learnt abilities' bits (rec from +0x30)
    return rec[0x9C - 0x30 + ability // 8] >> (ability % 8) & 1


def check(out, name):
    fails = []
    lines = open(os.path.join(out, name + ".log"), errors="replace").read().splitlines()
    if any("runtime error" in l or "ERROR: AddressSanitizer" in l or "unhandled" in l for l in lines):
        fails.append("a sanitizer error / an unhandled call")
    for b in (0, 1):
        ok, last = t33.emu_ok(out, "%s_%d" % (name, b), "ticks")
        if not ok:
            fails.append("battle %d: emu_ticks: %s" % (b + 1, last))
    before = {}
    for l in open(os.path.join(out, name + "_0.btl"), errors="replace"):
        f = l.split()
        if len(f) == 3 and f[0] == "G":
            off = int(f[1], 16) - 0x1A180
            if off >= 0 and off % 0x4C4 == 0 and off // 0x4C4 < 24:
                before[off // 0x4C4] = bytes.fromhex(f[2])[0x30:]
        elif f and f[0] == "T":
            break
    after = t33.records_left(os.path.join(out, name + "_0.btl"))
    vs = t33.visits(lines)
    got = []
    if not vs:
        fails.append("no menu visit")
    else:
        a, b = vs[0]
        ops, got = t33.ops_of(lines, a, b, lambda s: 0)
        want, tail, _ = t33.expect(os.path.join(out, name + ".ft"), 1, ops, 2)
        if got != want:
            fails.append("Ability lists differ: port %s / original %s" % (got[:1], want[:1]))
        if not tail.startswith("after: equal"):
            fails.append("records after the visit: " + tail)
    second = max((i for i, l in enumerate(lines) if l.startswith("field: test battle")), default=0)
    for m, j, ab, cmd, label, used in WANT:
        if m not in before or m not in after:
            fails.append("member %d: no records" % m)
            continue
        if known(before[m], ab) or not known(after[m], ab):
            fails.append("member %d: ability %d known before %d / after %d" % (m, ab, known(before[m], ab), known(after[m], ab)))
        if (before[m][0xC4 + j - 0x30], after[m][0xC4 + j - 0x30]) != (0, 20):
            fails.append("member %d: job %d level %d -> %d" % (m, j, before[m][0xC4 + j - 0x30], after[m][0xC4 + j - 0x30]))
        if not any(re.match(r"^battle: top: .*%s.*(learned!|acquired!)$" % re.escape(label), l) for l in lines[:second]):
            fails.append("no learned line of %s" % label)
        mine = [g for g in (t33.LIST.match(l) for l in got) if g and int(g[1]) == m]
        if not any(" %d:" % ab in g[2] for g in mine) or not mine or str(ab) not in mine[-1][3].split():
            fails.append("member %d: %s not listed / not in a slot after the visit" % (m, label))
        if not any(re.match(r"^battle: commands of \S+: .*\[%d %s\]" % (cmd, re.escape(label)), l) for l in lines[second:]):
            fails.append("%s not in a command list of the second battle" % label)
        if not any(re.match(used, l) for l in lines[second:]):
            fails.append("%s not used in the second battle" % label)
    return fails


def same(out, a, b):
    fails = []
    pick = lambda n: [l for l in open(os.path.join(out, n + ".log"), errors="replace").read().splitlines()
                      if l.startswith(("menu: Ability", "battle: commands of", "battle: top:"))]
    if pick(a) != pick(b):
        fails.append("the lists differ")
    for k in (0, 1):
        x, y = (open(os.path.join(out, "%s_%d.btl" % (n, k)), "rb").read() for n in (a, b))
        if x != y or not x:
            fails.append("battle %d's traces differ" % (k + 1))
    return fails


def main(a):
    if a[0] == "--write":
        with open(os.path.join(a[1], a[2] + ".txt"), "w") as f:
            f.write("\n".join(sorted(keys(), key=lambda s: int(s.split()[0]))) + "\n")
        print("FFD_BATTLE_AT=0,%d|%s" % (AT, args()))
        return 0
    fails = check(a[1], a[2]) if a[0] == "--check" else same(a[1], a[2], a[3])
    if "--expect-fail" in a:  # (caught by what the run does not show, never by a missing emulator log)
        fails = [f for f in fails if re.search(r"no menu visit|not listed|not used in|no learned line", f)]
        print("ok   t153 learn canary caught: %s" % fails[0][:160] if fails else "FAIL t153 learn canary not caught")
        return 0 if fails else 1
    print("FAIL %s: %s" % (a[2], "; ".join(fails)[:900]) if fails else "ok   %s: %s" % (a[2], "option on = off" if a[0] == "--same" else
          "Sol / Ranger learned, set and used Backup, Nacht / Seer Res. Element; both battles, the page and the records = the original's"))
    return 1 if fails else 0


if __name__ == "__main__":
    if len(sys.argv) < 4:
        print(__doc__)
        sys.exit(2)
    sys.exit(main(sys.argv[1:]))
