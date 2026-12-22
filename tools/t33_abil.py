#!/usr/bin/env python3
"""t33_abil.py -- Milestone 166, PHASE2.md T33 (g) (1) (3) and (e): ABILITIES BY JOB LEVEL, THE ABILITY PAGE WITH THE PAD, A JOB CHANGE.

  jl_<k>   (g) (1): every job with job levels (2..18: the light and the dark group's; 0 / 1 / 19 have no level table, IsMemberAddApEnable
           +0x91 bit 0) from job level 0 to its highest in one battle: four members (--party 0,12,13,14; jl_4: Sol alone has a case job,
           the other three help) each with one job, its level
           cap 20 (--job m:j:20:0) and 9999 JP of that job (--member-word m:0xec+2j: GameClass::AddAp's loop raises the level while the
           JP covers the next level's cost), battle 1 won with the pad. The battle is the original's step for step (FFD_BTL_TRACE,
           emu_ticks 0 mismatches: the job level up lines 0:261 and every "learned!" line 0:262 of BattleScaduleWin, the records after
           it -- job levels, JP, learned abilities / spells, slots -- compared with the original's after BattleSceneEnd). The check: each
           member's "job level up!" line, the job at level 20 in the records the battle left (all its table's levels reached: every
           ability / spell / slot of it), and one "learned!" line per table entry the member did not know yet. Then the Ability page
           with the pad (L / R through the four members): each member's list = the original's (tools/parity/ability_expect.py on the
           records the battle left: MenuClass::CreateSelectAbilityList) and every ability the battle taught is in it.
  set      (g) (3) + (e)'s change from a set-up state: Sol a Warrior at job level 20 (4 slots) who learned abilities 4 5 6 7 11 19 20 (Battle
           Arts and Martial Arts take two slots, Pickpocket one, White Magic Lv. 1 / 2 two and share a group). Visit 1, the Ability page
           with the pad: Martial Arts into slot 0 (two slots), White Magic Lv. 2 into slot 2, Battle Arts refused (set by the job:
           IsAbilitySetCheck), slot 0 and slot 2 emptied (the list's first row), Martial Arts asked at the last slot (moved up to slot 2:
           IsSetMemberSlotAbilityToUpper), Pickpocket into slot 1. Visit 2, the Job page: White Mage (EquipTakeOffAll + ChangeJob, "Set
           character abilities.", the Ability page, Back, the optimal equipment's yes). Visit 3: the Ability page again (2 slots; the
           learned abilities kept in the list), Pickpocket into slot 0. Then battle 1 (FFD_BATTLE_AT): Pickpocket in column 1
           (SetMemberCommandAbility), the battle under emu_ticks. Every visit's lists and the records / bags / gil it left = the
           original's (ability_expect.py from the state the visit opened on: the field trace's hand-over groups); the field ticks before
           the battle under emu_fieldtick (--cut: up to the tick FFD_BATTLE_AT's encounter starts, which the original's field never sees).
  canary   FFD_KEY_CANARY=confirm on the set case (Confirm never reaches the game): the lists the check wants are never reached -> fails.

usage: t33_abil.py --write <out>     the replays + one line per case "<name>|<env>|<ffd args>"
       t33_abil.py --check <out> [--only a,b] [--canary]
       t33_abil.py --cut <field trace> <out trace>   the trace up to FFD_BATTLE_AT's encounter (prints the ticks kept)
"""
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
SO = os.path.join(ROOT, "orig/android/lib/arm64-v8a/libjniproxy.so")
OBB = os.path.join(ROOT, "orig/android/assets/main.obb")
PARTY = [0, 12, 13, 14]
JOBS = list(range(2, 19))
GROUPS = [JOBS[i:i + 4] for i in range(0, len(JOBS), 4)]  # [2..5] [6..9] [10..13] [14..17] [18]
SET_LEARNT = (4, 5, 6, 7, 11, 19, 20)


def jp_word(m, job, jp):
    off = 0xEC + 2 * job
    return "--member-word %d:%#x:%d" % (m, off & ~3, jp << (16 * ((off >> 1) & 1)))


def jl_args(group):
    a = ["--battle 1 --party %s" % ",".join(map(str, PARTY))]  # (all four fight: a lone member of a weak job loses battle 1)
    for m, j in zip(PARTY, group):
        a.append("--job %d:%d:20:0 %s" % (m, j, jp_word(m, j, 9999)))
    return " ".join(a)


def jl_keys(n):
    k = ["%d press confirm" % f for f in range(450, 4400, 20)]
    f = 4500
    k += ["%d press menu" % f, "%d press up" % (f + 34), "%d press confirm" % (f + 44), "%d press confirm" % (f + 54)]
    f += 90
    for i in range(n - 1):
        k.append("%d press r" % f)
        f += 30
    k += ["%d screenshot build/test/t33ab_jl_ability.png" % f] if n == 4 else []
    k += ["%d press cancel" % (f + 10), "%d press cancel" % (f + 30), "%d quit" % (f + 80)]
    return k


def set_keys(eight=False):
    """eight (T120 (5) (c), Milestone 187): the same visits on Glaive, member 8 of a party of 8 -- each member pick goes Up from the
    first member (the list wraps to the last, scrolled) -- and no battle (Glaive sits on the bench)."""
    up = ["%d press up"] if eight else []
    k, f = ["40 press menu", "74 press up", "84 press confirm"] + ([s % 94 for s in up]) + ["%d press confirm" % (104 if eight else 94)], 140 if eight else 130

    def p(b, n=1):
        nonlocal f
        for _ in range(n):
            k.append("%d press %s" % (f, b))
            f += 12
    def row(r):  # the list's row r (the cursor keeps its row between openings and stops at the ends: Up 8 times first)
        p("up", 8)
        p("down", r)
    # visit 1 (the list [ 4 5 6 7 11 20 ]: row 0 = remove, row r = the list's id r - 1; the slot cursor walks the slots' heads)
    p("confirm"); row(4); p("confirm")                       # Martial Arts (7, two slots) into slot 0
    p("down"); p("confirm"); row(6); p("confirm")            # White Magic Lv. 2 (20, two slots) into slot 2
    p("confirm"); row(1); p("confirm"); p("cancel")          # Battle Arts (set by the job: IsAbilitySetCheck) refused, Back
    p("up"); p("confirm"); row(0); p("confirm")              # slot 0 emptied
    p("down", 2); p("confirm"); row(0); p("confirm")         # slot 2 emptied
    p("down"); p("confirm"); row(4); p("confirm")            # Martial Arts at the last slot: moved up (IsSetMemberSlotAbilityToUpper)
    p("up"); p("confirm"); row(5); p("confirm")              # Pickpocket (11, one slot) above it
    k.append("%d screenshot build/test/t33ab_set%s_page.png" % (f, "8" if eight else ""))
    f += 10
    p("cancel"); p("cancel"); p("cancel")
    f += 40
    # visit 2: the Job page ([ 1 2 5 ]: Right 2 = White Mage), its flow (as tools/t33_magic.py's)
    k += ["%d press menu" % f, "%d press up" % (f + 34), "%d press up" % (f + 39), "%d press confirm" % (f + 44)]
    if eight:
        k.append("%d press up" % (f + 50))
        f += 10
    k += ["%d press confirm" % (f + 54), "%d press confirm" % (f + 64)]
    f += 84
    k += ["%d press right" % f, "%d press right" % (f + 10)]
    f += 20
    k += ["%d press %s" % (f + d, b) for d, b in ((10, "confirm"), (30, "confirm"), (60, "confirm"), (90, "cancel"), (110, "confirm"),
                                                  (130, "cancel"), (140, "cancel"))]
    f += 240
    # visit 3: the Ability page again
    k += ["%d press menu" % f, "%d press up" % (f + 34), "%d press confirm" % (f + 44)]
    if eight:
        k.append("%d press up" % (f + 50))
        f += 10
    k.append("%d press confirm" % (f + 54))
    f += 90
    p("confirm"); row(5); p("confirm")                       # Pickpocket into the White Mage's slot 0 (2 slots now)
    k.append("%d screenshot build/test/t33ab_set%s_after.png" % (f, "8" if eight else ""))
    f += 10
    p("cancel"); p("cancel"); p("cancel")
    f += 60
    if eight:
        return k + ["%d quit" % (f + 60)], 0
    # the battle (FFD_BATTLE_AT = this tick): the command list, then Attack until the end
    k += ["%d press confirm" % x for x in range(f + 400, f + 2400, 20)] + ["%d quit" % (f + 2400)]
    return k, f // 2 + 10


def set_args(m=0):
    w = sum(1 << i for i in SET_LEARNT)
    party = "0,1,2,3,4,5,6,7" if m else "0"
    return "--party %s --jobs 2,5 --job %d:2:20:20 --member-word %d:0x9c:%d" % (party, m, m, w & 0xFFFFFFFF)


def cases():
    out = []
    for i, g in enumerate(GROUPS):
        out.append(("t33ab_jl_%d" % i, "", jl_args(g), jl_keys(len(g)), g))
    k, at = set_keys()
    out.append(("t33ab_set", "FFD_BATTLE_AT=%d" % at, set_args() + " --battle 1", k, None))
    out.append(("t33ab_canary", "FFD_BATTLE_AT=%d FFD_KEY_CANARY=confirm" % at, set_args() + " --battle 1", k, None))
    out.append(("t33ab_set8", "", set_args(7), set_keys(True)[0], None))  # (T120 (5) (c): Glaive, member 8)
    return out


def write(out):
    for name, env, args, keys, _ in cases():
        with open(os.path.join(out, name + ".txt"), "w") as f:
            f.write("\n".join(sorted(keys, key=lambda s: int(s.split()[0]))) + "\n")
        print("%s|%s|%s" % (name, env, args))


LIST = re.compile(r"^menu: Ability list: member (\d+) \[([ \d:-]*) \] slots \[([ \d-]*) \]$")
CONF = re.compile(r"^menu: Ability confirm member (\d+) slot (-?\d+) row (\d+)$")
JOBL = re.compile(r"^menu: (.+) job (.+) -> (.+) \(HP ")


def visits(lines):
    """The menu visits: [(first line, last line)] from "menu: open" to "menu: close"."""
    out, at = [], None
    for i, l in enumerate(lines):
        if l.startswith("menu: open"):
            at = i
        elif l.startswith("menu: close") and at is not None:
            out.append((at, i))
            at = None
    return out


HEROES = {"Sol": 0, "Aigis": 1, "Dusk": 2, "Sarah": 3, "Nacht": 4, "Alba": 5, "Diana": 6, "Glaive": 7}


def ops_of(lines, a, b, job_of):
    """The pad's actions of one visit as ability_expect.py ops, and the port's list lines (consecutive repeats dropped)."""
    ops, got, last, who = [], [], None, 0
    for i in range(a, b + 1):
        l = lines[i]
        m = LIST.match(l)
        if m:
            if l != last:
                got.append(l)
            last = l
            nxt = lines[i + 1] if i + 1 < len(lines) else ""
            if nxt.startswith("menu: Ability page:") or nxt.startswith("menu: page 2 member ->"):
                ops.append("A%s" % m[1])
            continue
        c = CONF.match(l)
        if c:
            ops.append("T%s:%s:%s" % (c[1], c[2], c[3]))
            continue
        j = JOBL.match(l)
        if j:  # (the member and its party place: the cases' parties are 0..n in order -- T120 (5) (c)'s Glaive = 7:7)
            who = HEROES.get(j[1], 0)
            ops.append("C%d:%d:%d" % (who, who, job_of(j[3])))
        if l.startswith("menu: SetEquipStrong"):
            ops.append("S%d" % who)
    return ops, got


def expect(trace, k, ops, after):
    env = dict(os.environ, PYTHONPATH=os.pathsep.join([os.path.join(ROOT, "build/pylib"), os.path.join(HERE, "parity")]))
    env.pop("LD_PRELOAD", None)
    r = subprocess.run([sys.executable, os.path.join(HERE, "parity/ability_expect.py"), SO, OBB, trace, str(k), ",".join(ops) or "-",
                        str(after)], capture_output=True, text=True, env=env, timeout=600)
    lines = [l[len("ability_expect: "):] for l in r.stdout.splitlines() if l.startswith("ability_expect: ")]
    if r.returncode:
        raise RuntimeError("ability_expect: %s" % (r.stdout.strip().splitlines() or r.stderr.strip().splitlines() or ["?"])[-1])
    want, last = [], None
    for l in lines:
        if l.startswith("menu: Ability list") and l != last:
            want.append(l)
        last = l if l.startswith("menu: Ability list") else last
    tail = next((l for l in lines if l.startswith("after: ")), "after: none")
    return want, tail, sum(1 for l in lines if l.startswith("refused "))


def cut(ft, to):
    """The field trace up to the tick FFD_BATTLE_AT's encounter starts (its first T line in mode 0x40000: the test hook's ENCOUNT,
    which the original's field never sees); the battle is emu_ticks'. Returns the ticks kept."""
    lines = open(ft, errors="replace").read().splitlines()
    end = len(lines)
    for i, l in enumerate(lines):
        f = l.split()
        if len(f) > 2 and f[0] == "T" and f[2] == "40000":
            n = f[1]
            end = next((j for j in range(i, -1, -1) if lines[j].split()[:2] == ["I", n]), i)
            break
    with open(to, "w") as o:
        o.write("\n".join(lines[:end]) + "\n")
    return sum(1 for l in lines[:end] if l.startswith("T "))


JOB_NAMES = {"Warrior": 2, "White Mage": 5}


def emu_ok(out, name, what):
    p = os.path.join(out, "emu_%s_%s.log" % (what, name))
    t = open(p).read() if os.path.exists(p) else ""
    if what == "ticks":
        return bool(re.search(r"emu_ticks: [1-9]\d* steps compared, \d+ widget results applied, 0 mismatches", t)), (t.strip().splitlines() or ["no log"])[-1]
    return bool(re.search(r"^emu_fieldtick: \d+ ticks, \d+ map loads, 0 state mismatches, 0 count mismatches, 0 record mismatches$", t, re.M)), \
        (t.strip().splitlines() or ["no log"])[-1]


def records_left(btl):
    """The member records the battle left (the trace's L G lines at GameClass+0x1a180 + 0x4c4 m + 0x30): {member: bytes from +0x30}."""
    out = {}
    for l in open(btl, errors="replace"):
        f = l.split()
        if len(f) == 4 and f[0] == "L" and f[1] == "G":
            off = int(f[2], 16) - 0x1A180 - 0x30
            if 0 <= off and off % 0x4C4 == 0 and off // 0x4C4 < 24:
                out[off // 0x4C4] = bytes.fromhex(f[3])
    return out


def job_tables():
    """Each job's levels (kind, value) from the original's GameClass::GetJobData (+0x2c costs, +0x54 kinds, +0x68 values)."""
    env = dict(os.environ, PYTHONPATH=os.pathsep.join([os.path.join(ROOT, "build/pylib"), os.path.join(HERE, "parity")]))
    env.pop("LD_PRELOAD", None)
    code = ("import sys, struct, emu_core\ne = emu_core.Emu(sys.argv[1]); e.boot(sys.argv[2]); G = emu_core.GAME\n"
            "for j in range(20):\n p = e.call('_ZN9GameClass10GetJobDataEi', G, j); d = bytes(e.uc.mem_read(p, 0x98))\n"
            " c = struct.unpack_from('<20h', d, 0x2c); v = struct.unpack_from('<20h', d, 0x68)\n"
            " print(j, ' '.join('%d:%d:%d' % (c[i], d[0x54 + i], v[i]) for i in range(20)))\n")
    r = subprocess.run([sys.executable, "-c", code, SO, OBB], capture_output=True, text=True, env=env, timeout=300)
    out = {}
    for l in r.stdout.splitlines():
        j, *rest = l.split()
        out[int(j)] = [tuple(int(x) for x in t.split(":")) for t in rest]
    return out


def check_jl(out, name, group, lines, tables):
    fails = []
    ok, last = emu_ok(out, name, "ticks")
    if not ok:
        fails.append("emu_ticks: " + last)
    recs = records_left(os.path.join(out, name + ".btl"))
    names = [re.match(r"^battle: party (\S+) LV", l) for l in lines]
    names = [m[1] for m in names if m]
    learned = sum(1 for l in lines if re.match(r"^battle: top: (.* learned!|Ability .* acquired!|One ability slot gained!)$", l))
    want_learn = 0
    for m, j in zip(PARTY, group):
        r = recs.get(m)
        if r is None:
            fails.append("member %d: no record after the battle" % m)
            continue
        lv = r[0xC4 + j - 0x30]
        levels = sum(1 for c, _, _ in tables[j] if c > 0)
        if lv != levels:
            fails.append("member %d job %d: job level %d after the battle, the table has %d" % (m, j, lv, levels))
        want_learn += sum(1 for c, kind, _ in tables[j] if c > 0 and kind in (1, 2, 3))
    ups = sum(1 for l in lines if re.match(r"^battle: top: .*'s job level up!$", l))
    if ups < len(group):  # (a helper without a case job may reach a level too: its line is the original's as well, emu_ticks)
        fails.append("%d job level up lines, wanted %d" % (ups, len(group)))
    if learned < 1 or learned > want_learn:
        fails.append("%d learned lines (the tables have %d entries)" % (learned, want_learn))
    # the Ability page after the battle: each member's list = the original's on the records the battle left
    vs = visits(lines)
    if not vs:
        fails.append("no menu visit after the battle")
    else:
        a, b = vs[-1]
        ops, got = ops_of(lines, a, b, lambda s: 0)
        want, tail, _ = expect(os.path.join(out, name + ".ft"), 1, ops, 2)  # (the trace's groups: the start, the battle's, the visit's)
        if got != want:
            fails.append("Ability lists differ: port %s / original %s" % (got[:1], want[:1]))
        if not tail.startswith("after: equal"):
            fails.append("records after the visit: " + tail)
        shown = {int(LIST.match(l)[1]) for l in got}
        if shown != set(PARTY[:len(group)]):
            fails.append("the Ability page showed members %s" % sorted(shown))
    return fails, "%d members, jobs %s to level 20 (%d learned lines), the Ability page = the original's" % (len(group), group, learned)


def check_set(out, name, lines):
    eight = name == "t33ab_set8"  # (T120 (5) (c): Glaive in a party of 8, no battle)
    hero = "Glaive" if eight else "Sol"
    fails = []
    vs = visits(lines)
    if len(vs) != 3:
        return ["%d menu visits, wanted 3" % len(vs)], ""
    total_ops, lists, refused = 0, 0, 0
    for k, (a, b) in enumerate(vs):
        ops, got = ops_of(lines, a, b, lambda s: JOB_NAMES.get(s, -1))
        want, tail, r = expect(os.path.join(out, name + ".ft"), k, ops, k + 1)  # (group 0 the start, group k after visit k)
        refused += r
        total_ops += len(ops)
        lists += len(got)
        if got != want:
            fails.append("visit %d: the Ability lists differ: port %s / original %s" % (k + 1, (got or ["none"])[0] if not want else
                         next((g for g, w in zip(got, want) if g != w), got[len(want):] or "fewer"), next((w for g, w in zip(got, want) if g != w), want[len(got):] or "fewer")))
        if not tail.startswith("after: equal"):
            fails.append("visit %d: records after it: %s" % (k + 1, tail))
    conf = [CONF.match(l) for l in lines]
    rows = {(int(c[2]), int(c[3])) for c in conf if c}
    if not any(r == 0 for _, r in rows):
        fails.append("no removal (row 0)")
    if refused < 1:
        fails.append("no refused confirm")
    if not any(l.startswith("menu: %s job Warrior -> White Mage" % hero) for l in lines):
        fails.append("no job change to White Mage")
    if eight:
        shown = {int(LIST.match(l)[1]) for l in lines if LIST.match(l)}
        if shown != {7}:
            fails.append("the Ability lists were of members %s, wanted Glaive's (7) only" % sorted(shown))
    cmd = None if eight else next((l for l in lines if l.startswith("battle: commands of Sol:")), None)
    if not cmd and not eight:
        fails.append("no battle command list")
    ok, last = emu_ok(out, name, "ticks") if not eight else (True, "")
    if not ok:
        fails.append("emu_ticks: " + last)
    ok, last = emu_ok(out, name, "fieldtick")
    if not ok:
        fails.append("emu_fieldtick: " + last)
    return fails, ("3 visits, %d pad actions (%d refused), %d lists = the original's, records / bags / gil after each = the original's; "
                   "battle: %s" % (total_ops, refused, lists, cmd[len("battle: "):] if cmd else "- (member 8, on the bench)" if eight else "-"))


def check(out, only=None, canary=False):
    tables = None
    fails = 0
    for name, _, _, _, group in cases():
        if (name == "t33ab_canary") != canary or (only and name not in only):
            continue
        try:
            lines = open(os.path.join(out, name + ".log"), errors="replace").read().splitlines()
        except OSError as e:
            print("FAIL %s: %s" % (name, e))
            fails += 1
            continue
        if group:
            tables = tables or job_tables()
            f, what = check_jl(out, name, group, lines, tables)
        else:
            f, what = check_set(out, name, lines)
        if any("runtime error" in l or "ERROR: AddressSanitizer" in l for l in lines):
            f.append("a sanitizer error")
        if f:
            fails += 1
            print("%s %s: %s" % ("canary differs (wanted):" if canary else "FAIL", name, "; ".join(f)[:600]))
        else:
            print("ok   %s: %s" % (name, what))
    if canary:
        print("ok   t33ab canary (Confirm out) caught" if fails else "FAIL t33ab canary (Confirm out) not caught")
        return 0 if fails else 1
    return 1 if fails else 0


def main():
    a = sys.argv[1:]

    def opt(k, d=None):
        return a[a.index(k) + 1] if k in a else d
    if "--write" in a:
        write(opt("--write"))
        return 0
    if "--cut" in a:
        print(cut(opt("--cut"), a[a.index("--cut") + 2]))
        return 0
    if "--check" in a:
        return check(opt("--check"), opt("--only", "").split(",") if opt("--only") else None, "--canary" in a)
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main())
