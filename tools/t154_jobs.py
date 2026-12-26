#!/usr/bin/env python3
"""t154_jobs.py -- Milestone 217, PHASE2.md T154: EVERY MENU ABILITY OF THE 40 RECOLOURED JOBS ("Characters Can Use All Jobs" on).

One party per job of the other side: its four recoloured users and one official user of the job (five members, one job, the same party's
learnt list), everything by the pad, FFD_ALL_JOBS=1. Per job <j> (9..18):

  t154m_<j>  each member changes from Jobless to the job on the Job page (the optimal equipment's yes); the Magic/Skills page with every
             skill of the job's commands learnt by the party: each member's lists, and each spell the field allows cast once by every
             member ((a), (b)); the Equipment page's slots (what the job may hold), the Status page and the Job page of each member ((d));
             then battle 1: each member opens every command of the job in its turn ((a)'s battle lists).
  t154n_<j>  the same Job page change, the Magic page and the battle's lists with NO skill learnt.
  t154a_<j>  the job from level 0 to 20 in battle 1 (its abilities, skills and slots learnt), then the Ability page: every learnt ability
             set into a slot by every member, all removed again, two set and kept; then battle 1 again with them ((c)).

  t154x/y/z_9, _10   (e): two parties with a learnt list of their own (GameClass+0x21494 per bag), then merged: what each recolour sees.

The gates (--check): every menu visit's actions replayed on the original (tools/parity/ability_expect.py: ChangeJob, SetEquipStrong, UseMagic,
the slots): the party, the bags, the records and random() equal after each, its Ability lists the port's; the battles equal to the
original step for step, their lists included (emu_ticks); the four recoloured members' lists, pages and commands = the official user's
(names and the numbers of the member's own body masked: HP, MP, the stats); every skill of the job in the learnt lists, none in the
others; every castable spell cast by every member; every ability of the job set. Canary FFD_T154_CANARY=droprow (the port's spell list
loses its last row for a main member in an other-side job): fails by the lists.

usage: t154_jobs.py --write <out>          the replays; one line per case "<name>|<env>|<ffd args>"
       t154_jobs.py --check <out> [--only a,b] [--expect-fail]
       t154_jobs.py --table <out>          the summary's table
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import step4_menus as s4  # noqa: E402
import t33_abil as t33  # noqa: E402

NAMES = ["Sol", "Aigis", "Dusk", "Sarah", "Nacht", "Alba", "Diana", "Glaive"]
JOBS = list(range(9, 19))
# the job's list commands and their skills (InitMemberAbilitySlot's job passives; LoadCommandAbilityData's kind mask), read from main.obb by
# battle_sweep.py's Data (job_commands / the command's +0x20 mask): the check compares them with what the lists show
SKILLS = {9: range(101, 109), 10: range(147, 154), 11: range(117, 127), 12: range(95, 101), 13: (), 14: range(127, 137), 15: range(220, 226),
          16: list(range(67, 73)) + list(range(226, 233)), 17: range(1, 25), 18: range(25, 49)}  # (job 18's 272..274: past the party's 256 learnt bits, no way to learn them)
CAST = {18: (30,), 16: (70, 230), 17: (1, 3, 6, 7, 9, 13, 19, 20, 24)}  # (castable in the field: the list's own bit; the check reads it from the log)
ITEMS = [1, 20, 40, 48, 60, 70, 85, 100, 115, 135, 155, 175, 190, 205, 212, 215, 235, 255, 275, 295, 315, 335]  # (the first piece of each kind)
MEMO = (62, 70, 78, 84)  # (Memorandom draws from the member's learnt command abilities: Jump, Benediction, Draw Attacks, Clarity)
NCMD = {9: 2, 10: 1, 11: 1, 12: 2, 13: 1, 14: 1, 15: 1, 16: 1, 17: 2, 18: 2}  # (the job's own commands in battle: rows 1..n)
CAST_HP = {18: 1500, 16: 1500, 17: 100}  # (the casters' own wounds, and poison: the cures have something to do)
LISTCMD = {9: 14, 10: 19, 11: 16, 12: 13, 14: 17, 15: 12, 16: 10, 17: 6, 18: 7}


def party(j):
    return [4, 5, 6, 7, 0] if j % 2 else [0, 1, 2, 3, 7]  # (Glaive, not Nacht: he holds his weapon in the left hand)


def level_words(m, j, cap, now):
    """--member-word args: the job's level cap (+0xd8 + j) and level (+0xc4 + j)."""
    out = []
    for base, v in ((0xD8, cap), (0xC4, now)):
        off = (base + j) & ~3
        out.append("--member-word %d:%#x:%d" % (m, off, v << (8 * (base + j - off))))
    return out


class Keys:
    def __init__(self, f=40):
        self.k, self.f = [], f

    def p(self, *names, step=12):
        for n in names:
            b, _, c = n.partition("*")
            for _ in range(int(c) if c else 1):
                self.k.append((self.f, b))
                self.f += step

    def wait(self, n):
        self.f += n

    def shot(self, name):
        self.k.append((self.f, "shot " + name))
        self.f += 6

    def lines(self):
        return s4.keys(self.k)


def m_keys(j, name, learnt):
    k = Keys()
    for i in range(5):  # the Job page: Jobless -> the job, the optimal equipment's yes (t33_magic.py jobs_keys: the flow closes the menu)
        k.p("menu", step=34)
        k.p("up*2", step=5), k.p("confirm")
        k.p("down*%d" % i), k.p("confirm")
        k.wait(10)
        k.p("confirm", "right")
        if i == 0:
            k.shot(name + "_job")
        for b, w in (("confirm", 20), ("confirm", 30), ("confirm", 30), ("cancel", 20), ("confirm", 20), ("cancel", 10), ("cancel", 10)):
            k.p(b, step=w)
        k.wait(100)
    if LISTCMD.get(j):  # the Magic/Skills page: each member's list, the castable spells cast on the caster's own place
        k.p("menu", step=34)
        k.p("down", "confirm", "confirm"), k.wait(20)
        for i in range(5):
            cast = CAST.get(j, ()) if learnt else ()
            if cast:
                k.p("confirm")
                at, cols = 0, 3 if j > 16 else 2
                for n in cast:
                    x = list(SKILLS[j]).index(n)
                    k.p("down*%d" % (x // cols - at // cols))
                    k.p("%s*%d" % ("right" if x % cols > at % cols else "left", abs(x % cols - at % cols)))
                    at = x
                    k.p("confirm", step=16)
                    k.p("down*%d" % i, "confirm", step=16), k.p("cancel")
                k.p("cancel")
            elif i == 0:
                k.shot(name + "_magic")
            k.p("r", step=30)
        k.p("cancel*3"), k.wait(60)
    if learnt and name[4] == "m":
        k.p("menu", step=34)  # the Equipment page: every part's list, each member
        k.p("down*2", "confirm", "confirm"), k.wait(20)
        for i in range(5):
            k.p("down*5")  # (the hand on a part shows its list)
            if i == 0:
                k.shot(name + "_equip")
            k.p("r", step=30)
        k.p("cancel*3"), k.wait(60)
        k.p("menu", step=34)  # the Status page
        k.p("down*3", "confirm", "confirm"), k.wait(20)
        for i in range(5):
            if i == 0:
                k.shot(name + "_status")
            k.p("r", step=30)
        k.p("cancel*3"), k.wait(60)
    k.battle = k.f + 60  # the 0/0 test monsters: each turn opens every command of the job (its list or its target choice) and closes it, then Attack
    k.f += 700
    for i in range(5):
        if j == 13:  # (Memorandom: its pick swaps the list for four random command abilities the member learnt, no way back: the first one used; none: Attack)
            k.p("down" if learnt else "wait*0", "confirm", "confirm", "confirm" if learnt else "wait*0", step=20)
            if i == 0 and learnt:
                k.shot(name + "_list0")
            k.wait(230)
            continue
        for c in range(NCMD[j]):
            k.p("down", "confirm", step=14), k.wait(10)
            if i == 0:
                k.shot(name + "_list%d" % c)
            k.p("cancel", step=16)
        k.p("up*%d" % NCMD[j]), k.p("confirm", "confirm", step=16)
        k.wait(150)
    return k


def start_args(j, learnt, battle=0):
    """The start: five members Jobless, the job learnt with its level and cap 20, no spell, ability or equipment of
    their own (+0x5c.., +0x9c.., +0x4e..), empty slots."""
    ps = party(j)
    a = ["--party", ",".join(map(str, ps)), "--jobs", str(j), "--battle", str(battle)]
    for m in ps:
        a += level_words(m, j, 20, 20 if learnt else 0) + clear(m, MEMO if j == 13 and learnt else ())
        if learnt and j in CAST:
            a.append("--hp %d:%d --member-word %d:0x120:1" % (m, CAST_HP[j], m))
    if learnt:
        a += ["--item %d:20" % i for i in ITEMS]
        if SKILLS[j]:
            a.append("--magic " + ",".join(map(str, SKILLS[j])))
    return " ".join(a)


def clear(m, abil=()):
    known = lambda o: sum(1 << (a - 8 * (o - 0x9C)) for a in abil if 0 <= a - 8 * (o - 0x9C) < 32)
    return ["--member-word %d:%#x:%d" % (m, o, known(o)) for o in list(range(0x5C, 0x9C, 4)) + list(range(0x9C, 0xAC, 4)) + [0x4E, 0x50, 0x54]] + ["--ability %d:%d:0" % (m, s) for s in range(4)]


# the job's abilities (its level table's kind 1) in the Ability list's order, those the job sets itself (+0x25..: IsAbilitySetCheck refuses them)
ABIL = {9: (61, 62), 10: (72, 73, 74, 75), 11: (63,), 12: (76, 77, 78, 79), 13: (64, 65), 14: (80,), 15: (66, 67, 68, 69), 16: (81, 82, 83),
        17: (26, 71, 70), 18: (36, 85, 84)}
OWN = {9: (61, 62), 10: (72, 73), 11: (63,), 12: (76, 78), 13: (64, 65), 14: (80,), 15: (66, 67), 16: (81, 83), 17: (26, 70), 18: (36, 84)}


SIZE = {61: 2, 72: 2, 63: 2, 76: 2, 64: 3, 65: 3, 80: 2, 66: 2, 69: 2, 81: 2, 83: 2, 26: 2, 71: 2, 36: 2, 85: 2}  # (the slots an ability takes)


def a_keys(j, name):
    """Battle 1 won with Attack (levels 0 -> 20), the Ability page in the job, the change back to Jobless, the Ability page again."""
    k = Keys(450)
    k.p("confirm*200", step=20)
    k.wait(60)

    def page(own, shot):
        k.p("menu", step=34)
        k.p("up", "confirm", "confirm"), k.wait(20)
        for i in range(5):
            at = 0
            for r, ab in enumerate(ABIL[j] if not own or j != 13 else (), 1):  # (a Memorist has no slot: the list only)
                k.p("confirm"), k.p("%s*%d" % ("down" if r > at else "up", abs(r - at)))
                k.p("confirm")
                at = r
                if ab in own:  # (refused: the list stays open)
                    k.p("cancel")
                else:
                    if i == 0:
                        k.shot(shot)
                    k.p("confirm"), k.p("up*%d" % r), k.p("confirm")
                    at = 0
            k.p("r", step=30)
        if not own:  # every slot filled: the abilities one after the other while they fit (Jobless has 4 slots), left set
            for i in range(5):
                left, at = 4, 0
                for r, ab in enumerate(ABIL[j], 1):
                    if SIZE.get(ab, 1) > left:
                        continue
                    left -= SIZE.get(ab, 1)
                    k.p("confirm"), k.p("%s*%d" % ("down" if r > at else "up", abs(r - at))), k.p("confirm")
                    at = r
                    if left:
                        k.p("down")
                if i == 0:
                    k.shot(shot + "_full")
                k.p("r", step=30)
        k.p("cancel*3"), k.wait(60)
    page(OWN[j], name + "_abil")
    for i in range(5):
        k.p("menu", step=34)
        k.p("up*2", step=5), k.p("confirm"), k.p("down*%d" % i), k.p("confirm"), k.wait(10)
        k.p("confirm", "left")
        for b, w in (("confirm", 20), ("confirm", 30), ("confirm", 30), ("cancel", 20), ("confirm", 20), ("cancel", 10), ("cancel", 10)):
            k.p(b, step=w)
        k.wait(100)
    page((), name + "_abil2")
    return k


# (e) each party its own bag (its learnt list): x = the party in use knows the job's first half, the other one the rest; y = the other way
# round; z = after PARTY_MERGE both. Job 9: the dark party's four in a light job; job 10: the light party's in a dark one.
BAGS = {"x": "b1 {b} b0 {a}", "y": "b1 {b} b0 {a} b1", "z": "b1 {b} b0 {a} g"}


STORY = {9: 101, 10: 147}  # (T185: once one party has it, the recoloured of the other get it: all_jobs.h MissingStarters -- left out of x / y, block t157 tests it)


def want_skills(j, kind):
    s = [x for x in SKILLS[j] if kind not in "xy" or x != STORY.get(j)]
    return {"m": s, "z": s, "x": s[:len(s) // 2], "y": s[len(s) // 2:]}.get(kind, [])


SEED = {}  # (a battle's directed seed)


def cases():
    out = []
    for j in JOBS:
        for kind in "mna" + ("xyz" if j in (9, 10) else ""):
            name = "t154%s_%d" % (kind, j)
            if kind == "a":
                k = a_keys(j, name)
                a = "--party %s --battle 1 " % ",".join(map(str, party(j))) + " ".join(
                    " ".join(["--job %d:%d:20:0" % (m, j), t33.jp_word(m, j, 9999)] + clear(m)) for m in party(j))
                env = "FFD_START_LEVEL=30"
            else:
                k = m_keys(j, name, kind == "m")
                a, env = start_args(j, kind == "m"), "FFD_START_LEVEL=70 FFD_BATTLE_AT=%d" % (k.battle // 2)
            if kind in BAGS:
                sk = want_skills(j, kind) if kind == "z" else [x for x in SKILLS[j] if x != STORY[j]]
                half = len(sk) // 2
                env += " 'FFD_START_BAGS=%s'" % BAGS[kind].format(a=" ".join("m%d" % x for x in sk[:half]), b=" ".join("m%d" % x for x in sk[half:]))
            out.append((name, env + " FFD_BTL_SEED=%d FFD_MENU_OPS=1 FFD_MENU_VIEW=each FFD_BTL_LIST=1" % SEED.get(name, 5), a, k))
    return out


def write(out):
    for name, env, a, k in cases():
        with open(os.path.join(out, name + ".txt"), "w") as f:
            f.write("\n".join(k.lines() + ["%d quit" % (k.f + 60)]) + "\n")
        print("%s|%s|%s" % (name, env, a))


MAGIC = re.compile(r"^menu: Magic list: member (\d+) commands \[([ \d]*) \] command (\d+) cols (\d+) \((\d+) rows\) mode \d+ tp \d \[(.*) \]$")
EQUIP = re.compile(r"^menu: Equip list: member (\d+) part (\d+) \[([ \d]*) \]$")
PAGE = re.compile(r"^menu: (Job|Ability|Equipment|Magic/Skills|Status) page: (\S+)")
COMMANDS = re.compile(r"^battle: commands of (\S+): (.*)$")
SPELLS = re.compile(r"^battle: spell list slot (\d+) command (\d+) \[(.*) \]$")
MEMBER = re.compile("|".join(r"\b%s\b" % n for n in NAMES))


def ops_of(lines, a, b, ps, j):
    """One visit's actions as tools/parity/ability_expect.py ops: the port's menuop lines, the Ability page's, the Job page's change."""
    ops = []
    for i in range(a, b + 1):
        l = lines[i]
        nxt = lines[i + 1] if i + 1 < len(lines) else ""
        if l.startswith("menuop: "):
            ops.append(l[8:].strip())
        elif m := t33.LIST.match(l):
            if nxt.startswith(("menu: Ability page:", "menu: page 2 member ->")):
                ops.append("A" + m[1])
        elif m := t33.CONF.match(l):
            ops.append("T%s:%s:%s" % (m[1], m[2], m[3]))
        elif m := t33.JOBL.match(l):
            who = NAMES.index(m[1])
            ops.append("C%d:%d:%d" % (ps.index(who), who, 1 if m[3] == "Jobless" else j))
        elif m := re.match(r"^menu: SetEquipStrong\S* \((\d+)\)", l):
            ops.append("S" + m[1])
    shown = [o[1:].split(":")[0] for o in ops if o[0] in "AT"]
    if shown and not any(o[0] == "C" for o in ops):  # (the page left by Back on its last member)
        ops.append("L" + shown[-1])
    return ops


def per_member(lines, ps):
    """What each member was shown: {member: {what: set}}; a page's view belongs to the member its page is on."""
    got = {m: {k: set() for k in ("magic", "castable", "cast", "equip", "commands", "spells", "ability", "slots")} for m in ps}
    view = {m: {} for m in ps}
    who = None
    turn = None
    for l in lines:
        if m := MAGIC.match(l):
            d, ids = int(m[1]), [x.split(":") for x in m[6].split()]
            ids = [x for x in ids if x[0] != "0"]
            got[d]["magic"].add((m[2].strip(), int(m[3]), int(m[4]), int(m[5]), " ".join(x[0] for x in ids)))
            got[d]["castable"] |= {int(x[0]) for x in ids if x[1] == "1"}
        elif m := re.match(r"^menuop: ([Gg])(\d+):(\d+):(\d+):(\d+)$", l):
            got[ps[int(m[5])]]["cast"].add((int(m[2]), m[1] == "G"))
        elif m := EQUIP.match(l):
            got[int(m[1])]["equip"].add(("hand" if int(m[2]) < 2 else int(m[2]), m[3].strip()))  # (Nacht holds his weapon in the left hand)
        elif m := t33.LIST.match(l):
            got[int(m[1])]["ability"].add(m[2].strip())
            got[int(m[1])]["slots"].add(m[3].strip())
        elif m := COMMANDS.match(l):
            turn = NAMES.index(m[1])
            got[turn]["commands"].add(m[2])
        elif m := SPELLS.match(l):
            got[turn]["spells"].add((int(m[2]), m[3].strip()))
        elif l.startswith("menu: close"):
            who = None
        if m := re.match(r"^menu: view ([1256])\.(\d+):(.*)$", l):
            names = MEMBER.findall(m[3])
            if names:
                who = NAMES.index(names[0])
            if who in view and names:  # (a view names its member; the numbers of the member's own body and the bag's counts masked)
                t = MEMBER.sub("@", m[3])
                t = re.sub(r"(?<= )[-+]?\d+(?=[ \]])", "#", t)
                p = int(m[1])
                if p in (2, 5):  # (the Ability and Equipment pages: the job, what is worn, the lists' rows -- the hands differ, see above)
                    view[who].setdefault(p, set()).update(x.replace("*", "") for x in re.findall(r"\[((?:L176|L190|L24|R4\.\d+\*?|R5\.\d+\*?|R0\.\d+\*?) [^]]*)\]", t))
                else:
                    view[who].setdefault(p, set()).add(m[2] + t)
    for m in ps:
        for p, v in view[m].items():
            got[m]["page%d" % p] = v
    return got


def check_case(out, name):
    kind, j = name[4], int(name.split("_")[1])
    ps, fails = party(j), []
    lines = open(os.path.join(out, name + ".log"), errors="replace").read().splitlines()
    if any("runtime error" in l or "ERROR: AddressSanitizer" in l or "unhandled" in l for l in lines):
        fails.append("a sanitizer error / an unhandled call")
    vs = s4.visits(lines)
    first = 1 if kind == "a" else 0  # (the battle before the visits leaves a hand-over group of its own)
    nops = 0
    for k, (a, b) in enumerate(vs):
        ops = ops_of(lines, a, b, ps, j)
        nops += sum(1 for o in ops if o[0] != "Q")
        # (the first visit of t154a: the abilities the job sets itself are refused)
        tees = [o[1:] for o in ops if o[0] == "T" and int(o.split(":")[2]) in [r for r, x in enumerate(ABIL[j], 1) if x in OWN[j]]] if kind == "a" and k == 0 else []
        bad = s4.expect(os.path.join(out, name + ".ft"), k + first, ops, set(lines[a:b + 1]), tees)
        if bad:
            fails.append("visit %d: %s" % (k + 1, bad[:200]))
    want_visits = {"m": 5 + 2 + (j in LISTCMD), "a": 7}.get(kind, 5 + (j in LISTCMD))
    if len(vs) != want_visits:
        fails.append("%d menu visits, wanted %d" % (len(vs), want_visits))
    p = os.path.join(out, "emu_ticks_%s.log" % name)
    emu = open(p).read() if os.path.exists(p) else ""
    if not re.search(r"emu_ticks: [1-9]\d* steps compared, \d+ widget results applied, 0 mismatches", emu):
        fails.append("the battle: %s" % (emu.strip().splitlines() or ["no emu_ticks log"])[-1][:160])
    if kind != "a" and j in LISTCMD and not re.search(r"list pages: [1-9]\d* steps compared", emu):
        fails.append("no battle list compared with the original's")
    got = per_member(lines, ps)
    ref = got[ps[-1]]
    for m in ps[:-1]:
        for what in sorted((set(ref) | set(got[m])) - ({'equip', 'page5'} if kind != 'm' else set())):  # (t154a / n: a bag with the start's few pieces)
            x, y = got[m].get(what, set()), ref.get(what, set())
            if m == 4 and what == "page5":  # (Nacht's hands: what is worn is SetEquipStrong's, equal to the original's in his visit)
                x, y = ({e for e in v if e[:4] != "L190"} for v in (x, y))
            if x != y:
                fails.append("%s's %s is not %s's: only here %s / only there %s" % (NAMES[m], what, NAMES[ps[-1]], str(sorted(x - y))[:160], str(sorted(y - x))[:160]))
    cmds = {m: got[m]["commands"] for m in ps}
    if kind != "a":
        for m in ps:
            if len(cmds[m]) != 1:
                fails.append("%s: %d command lists in battle" % (NAMES[m], len(cmds[m])))
            if j in LISTCMD:
                want = " ".join(map(str, want_skills(j, kind)))
                mine = {x[4] for x in got[m]["magic"] if x[1] == LISTCMD[j]}
                if mine != {want}:
                    fails.append("%s's Magic page shows %s, wanted [%s]" % (NAMES[m], sorted(mine), want))
                b = {" ".join(e.split(":")[0].strip() for e in x[1].split("|") if e.strip()) for x in got[m]["spells"] if x[0] == LISTCMD[j]}
                if b != {want}:
                    fails.append("%s's battle list is %s, wanted [%s]" % (NAMES[m], sorted(b), want))
    if kind == "m":
        for m in ps:
            if got[m]["castable"] != set(CAST.get(j, ())) or {x[0] for x in got[m]["cast"]} != set(CAST.get(j, ())):
                fails.append("%s: castable in the field %s, cast %s" % (NAMES[m], sorted(got[m]["castable"]), sorted(got[m]["cast"])))
            if j in CAST and not any(x[1] for x in got[m]["cast"]):
                fails.append("%s: no field cast had an effect" % NAMES[m])
            if len({x[0] for x in got[m]["equip"]}) != 4 or not any(len(x[1].split()) > 1 for x in got[m]["equip"]):
                fails.append("%s: Equipment parts shown %s" % (NAMES[m], sorted(got[m]["equip"])[:6]))
        for n in (1, 5, 6):
            if not ref.get("page%d" % n):
                fails.append("page %d never shown" % n)
    if kind == "a":
        for m in ps:
            seen = {int(x) for s in got[m]["slots"] for x in s.split() if int(x) > 0}
            listed = {int(x.split(":")[0]) for s in got[m]["ability"] for x in s.split()}
            if seen != set(ABIL[j]) or listed != set(ABIL[j]):
                fails.append("%s: abilities listed %s, set %s, the job teaches %s" % (NAMES[m], sorted(listed), sorted(seen), ABIL[j]))
    return fails, "%s: %d visits, %d actions = the original's, the battle too; %s's four recolours = %s: %s" % (
        name, len(vs), nops, "the job", NAMES[ps[-1]], ", ".join("%s %d" % (w, len(v)) for w, v in sorted(ref.items()) if v))


def check(out, only, expect_fail):
    bad = 0
    for name in [n for n, *_ in cases() if not only or n in only]:
        fails, text = check_case(out, name)
        if expect_fail:  # (caught by the lists, not by a missing log)
            fails = [f for f in fails if re.search(r"magic is not|Magic page shows", f)]
        for f in fails[:6]:
            print("%s %s: %s" % ("caught" if expect_fail else "FAIL", name, f))
        if not fails and not expect_fail:
            print("ok   " + text)
        bad += bool(fails)
    if expect_fail:
        print("ok   t154 canary caught" if bad else "FAIL t154: the canary passed")
        return 0 if bad else 1
    return 1 if bad else 0


if __name__ == "__main__":
    A = sys.argv
    if A[1] == "--write":
        write(A[2])
    else:
        sys.exit(check(A[2], A[A.index("--only") + 1].split(",") if "--only" in A else None, "--expect-fail" in A))
