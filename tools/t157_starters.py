#!/usr/bin/env python3
"""t157_starters.py -- Milestone 218, PHASE2.md T157: the skills the story gives by name to one side's four heroes, for the recoloured jobs
("Characters Can Use All Jobs" on; game/all_jobs.h MissingStarters).

  t157g_<j>  the story has given them (the official user has them learnt): his four recoloured users change from Jobless to the job on the
             Job page and get them; in battle every one opens the job's list (the same rows) and USES each skill, as the official one does.
  t157b_<j>  before the story point (nobody has them): the same Job page change gives nothing, the lists are empty.
  t157s_<j>  a save made without them (canary nostarter);  t157l_<j> it loaded with the option on: they are there;
  t157o_<j>  it loaded with the option off: nothing is learnt, the members are Jobless.
  t157p_<j>  (T185) the skills of PARTY, which the story gives to the party in play, not by name: they stand in the OTHER party's learnt list
             only (its bag, FFD_START_BAGS; t157s_ / t157l_ too), so the official user here has none of them; the recoloured four, changed on
             the Job page, get them and have them in the battle's list.
  events     the story's own events (the lines read from the event dump, so an unlisted skill is noticed): the recoloured users already in
             the job get the skill when the event gives it to the official four, not before.

usage: t157_starters.py --write <out>                      one line per case "<name>|<env>|<ffd args>"
       t157_starters.py --check <out> [--expect-fail]      the logs of these runs (and emu_ticks_<name>.log)
       t157_starters.py --events <ffd> <event dump> <out> [--expect-fail]
"""
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, "parity")]
import childproc  # noqa: E402
import t154_jobs as t154  # noqa: E402

NAMED = {9: [101], 10: [147], 11: [117], 12: [95], 14: [127, 135, 136], 15: [220], 16: [67, 68, 69], 17: [23, 240], 18: [47, 250]}
PARTY = {95, 101, 117, 135}  # (given to the party in play, MAGIC_CONTROL flags 3)
MERGED = {126}  # (Hero's Song, 12:1000:24: after PARTY_MERGE, one list for all)
FUSIONS = {155}  # (Magic Missile: given the same way, but in no job's command list)
SET = {17: (71, 20), 18: (85, 21)}  # (T185: Barlight 240 / Endark 250 stand in the list of an ability the job learns at level 2 and the player sets: command 20 / 21)
BAREN = {240, 250}
DEAD = {(11, 100, 9)}  # (no path reaches its lines: FUNCTION_MAP "Milestone 202")
LEARN = re.compile(r"^all jobs: member (\d+) learns (\d+) \((\w+)\)$")
USED = re.compile(r"^battle: (\w+) casts ([\w ]+) \(\d+ MP\)")
SKILL = {"Precise Shot": 147, "Cure Waltz": 127, "Saber Dance": 136, "Charge": 220, "Flame": 67, "Flood": 68, "Blitz": 69, "Holy": 23, "Meteor": 47,
         "Darkness": 95, "Fire Breath": 101, "Lovely Lullaby": 117, "Dance of Veils": 135}


def known(m, ids):
    return ["--member-word %d:%#x:%d" % (m, o, v) for o in range(0x5C, 0x7C, 4)
            if (v := sum(1 << (i - 8 * (o - 0x5C)) for i in ids if 0 <= i - 8 * (o - 0x5C) < 32))]


def byname(j):
    return [x for x in NAMED[j] if x not in PARTY]


def bags(j):
    """The other party's learnt list (its bag: Light 0, Darkness 1) holds the skills the story gives to a party."""
    p, light = [x for x in NAMED[j] if x in PARTY], j % 2
    return " 'FFD_START_BAGS=b%d %s b%d'" % (1 - light, " ".join("m%d" % x for x in p), light) if p else ""


def battle_keys(j, kind):
    k, given = t154.Keys(), kind == "g"
    for i in range(5):  # the Job page: Jobless -> the job (t154_jobs.py m_keys)
        k.p("menu", step=34), k.p("up*2", step=5), k.p("confirm"), k.p("down*%d" % i), k.p("confirm"), k.wait(10), k.p("confirm", "right")
        for b, w in (("confirm", 20), ("confirm", 30), ("confirm", 30), ("cancel", 20), ("confirm", 20), ("cancel", 10), ("cancel", 10)):
            k.p(b, step=w)
        k.wait(100)
    k.battle = k.f + 60
    k.f += 700
    for r in range(len(set(NAMED[j]) - BAREN) if given else 1):
        for i in range(5):
            k.p("down", "confirm", step=14), k.wait(10)
            if i == 0 and r == 0:
                k.shot("t157%s_%d_list" % (kind, j))
            if given:
                k.p("down*%d" % r, "confirm", "confirm", step=16)  # (the bar's list: one column)
            else:
                k.p("cancel", step=16), k.p("up"), k.p("confirm", "confirm", step=16)
            k.wait(450)
    return k


def cases():
    out = []
    for j in NAMED:
        ps = t154.party(j)
        for kind in "gb" + ("p" if bags(j) else ""):
            k = battle_keys(j, kind)
            a = t154.start_args(j, False) + (" " + " ".join(known(ps[-1], NAMED[j] if kind == "g" else byname(j))) if kind != "b" else "")
            env = "FFD_ALL_JOBS=1 FFD_START_LEVEL=70 FFD_BATTLE_AT=%d FFD_BTL_SEED=5 FFD_BTL_LIST=1" % (k.battle // 2) + (bags(j) if kind == "p" else "")
            out.append(("t157%s_%d" % (kind, j), env, a, k))
        a = ["--party", ",".join(map(str, ps)), "--jobs", str(j)] + ["--job %d:%d:20:0" % (m, j) for m in ps]
        a += sum([t154.clear(m) for m in ps], []) + known(ps[-1], byname(j))
        qs, rs = t154.Keys(40), t154.Keys(340)  # (run_tests.sh block t150's Quick Save / Resume)
        for b, w in [("menu", 75)] + [("up", 15)] * 3 + [("up", 20)] + [("confirm", 40)] * 3 + [("wait*0", 60)]:
            qs.p(b, step=w)
        for b, w in (("start", 60), ("confirm", 60), ("up", 10), ("confirm", 30), ("confirm", 220), ("confirm", 100)):
            rs.p(b, step=w)
        out.append(("t157s_%d" % j, "FFD_ALL_JOBS=1 FFD_T157_CANARY=nostarter" + bags(j), " ".join(a), qs))
        out.append(("t157l_%d" % j, "FFD_ALL_JOBS=1", "", rs))
        out.append(("t157o_%d" % j, "FFD_ALL_JOBS=0", "", rs))
    return out


def write(out):
    for name, env, a, k in cases():
        with open(os.path.join(out, name + ".txt"), "w") as f:
            f.write("\n".join(k.lines() + ["%d quit" % (k.f + 60)]) + "\n")
        print("%s|%s|%s" % (name, env, a))


def check_job(out, j, skills):
    ps, fails = t154.party(j), []
    want = {(m, s) for m in ps[:-1] for s in skills}
    for kind in "gblo" + ("p" if bags(j) else ""):
        name = "t157%s_%d" % (kind, j)
        lines = open(os.path.join(out, name + ".log"), errors="replace").read().splitlines()
        got = [(int(m[1]), int(m[2]), m[3]) for m in map(LEARN.match, lines) if m]
        if any("runtime error" in x or "ERROR: AddressSanitizer" in x or "unhandled" in x for x in lines):
            fails.append(name + ": a sanitizer error / an unhandled call")
        w = want if kind in "glp" else set()
        when = {"g": {"job"}, "p": {"job"}, "l": {"load"}}.get(kind, set())
        if {(m, s) for m, s, _ in got} != w or len(got) != len(w) or {x for *_, x in got} != when:
            fails.append("%s: learnt %s, wanted %d" % (name, got, len(w)))
        if kind == "o" and sum("all jobs off:" in x and x.endswith("Jobless") for x in lines) != 4:
            fails.append(name + ": the four are not Jobless with the option off")
        if kind in "lo" and not any(x.startswith("field: loaded ") and "map" in x for x in lines):
            fails.append(name + ": nothing loaded")
        if kind not in "gbp":
            continue
        p = os.path.join(out, "emu_ticks_%s.log" % name)
        emu = open(p).read() if os.path.exists(p) else ""
        if not re.search(r"emu_ticks: [1-9]\d* steps compared, \d+ widget results applied, 0 mismatches", emu):
            fails.append("%s: the battle: %s" % (name, (emu.strip().splitlines() or ["no emu_ticks log"])[-1][:160]))
        turn, lists, used = None, {m: set() for m in ps}, {m: set() for m in ps}
        for x in lines:
            if m := t154.COMMANDS.match(x):
                turn = t154.NAMES.index(m[1])
            elif (m := t154.SPELLS.match(x)) and int(m[2]) == t154.LISTCMD[j]:
                lists[turn].add(" ".join(e.split(":")[0].strip() for e in m[3].split("|") if e.strip()))
            elif m := USED.match(x):
                used[t154.NAMES.index(m[1])].add(SKILL.get(m[2], m[2]))
        for m in ps:
            mine = {"g": skills, "p": skills if m != ps[-1] else byname(j)}.get(kind, [])
            text = " ".join(map(str, mine))
            if lists[m] != {text} and not (j > 16 and kind == "g"):  # (White / Black Magic: a grid with gaps, the log stops at the first; the cast shows it)
                fails.append("%s: %s's list is %s, wanted [%s]" % (name, t154.NAMES[m], sorted(lists[m]), text))
            if used[m] != (set(skills) - BAREN if kind == "g" else set()):
                fails.append("%s: %s used %s, wanted %s" % (name, t154.NAMES[m], sorted(used[m]), sorted(set(skills) - BAREN) if kind == "g" else []))
    return fails


def check(out, expect_fail):
    bad = 0
    for j, skills in NAMED.items():
        fails = check_job(out, j, skills)
        if expect_fail:  # (caught by what is learnt or listed, not by a missing log)
            fails = [x for x in fails if re.search(r": learnt|list is", x)]
        for x in fails[:6]:
            print("%s job %d: %s" % ("caught" if expect_fail else "FAIL", j, x))
        if not fails:
            print("%s t157 job %d: %s learnt on the Job page and by a load; none before the story, none with the option off; each used by "
                  "all five, the battles = the original's" % ("FAIL (canary)" if expect_fail else "ok  ", j, skills))
        bad += bool(fails)
    if expect_fail:
        return 0 if bad == len(NAMED) else 1
    return 1 if bad else 0


def given_lines(dump):
    """The events that teach a skill to a main member by name, or one of an other-side job's to the party in play (member -1), map 0's test events left out: {(c, m, e): {(member, skill)}}"""
    out, ev = {}, None
    for l in open(dump, errors="replace"):
        if l.startswith("event "):
            ev = tuple(map(int, l.split()[1:4]))
        elif m := re.match(r"\s+\d+ MAGIC_CONTROL: (\w\w) (\w\w) (\w\w) (\w\w)$", l):
            b = [int(x, 16) for x in m.groups()]
            if ev[1] and b[3] & 3 == 1 and b[0] < 8 and ev not in DEAD:
                out.setdefault(ev, set()).add((b[0], b[1] << 8 | b[2]))
            elif ev[1] and b[3] & 3 == 3 and any((b[1] << 8 | b[2]) in t154.SKILLS[j] for j in range(9, 17)) and b[2] not in MERGED:
                out.setdefault(ev, set()).add((-1, b[1] << 8 | b[2]))
    return out


def event_run(ffd, out, s, ev, j, mine, others):
    """The event started with the recoloured four in the job -> the log's lines (the sweep's items until one runs the line)."""
    at = next(n for n, (name, l) in enumerate(s.by[ev].lines) if name == "MAGIC_CONTROL" and (l[2] << 8 | l[3]) in mine)
    base = os.path.join(out, "ev_%d_%d_%d" % ev)
    lines = []
    for nn in [200000 + 10 * at, 100000 + 10 * at] + [1, 0] + list(range(2, 10)):
        with open(base + ".plan", "w") as f:
            f.write("\n".join(["item 0"] + s.item(s.by[ev], nn)) + "\n")
        os.makedirs(base + ".save", exist_ok=True)
        env = dict(os.environ, SDL_VIDEODRIVER="offscreen", FFD_EVT_SWEEP=base + ".plan", FFD_EVT_COVER=base + ".cov",
                   FFD_SAVE_DIR=os.path.abspath(base + ".save"), FFD_ORIGINAL="", FFD_ALL_JOBS="1", FFD_STUCK_TICKS="100000", LP_NUM_THREADS="0")
        args = [ffd, "--scene", "field", "--mute", "--size", "640x400", "--chapter", str(ev[0]), "--map", str(ev[1]), "--auto-quit", "1000000000"]
        for m in others:
            args += ("--job %d:%d:20:0 " % (m, j) + " ".join(t154.clear(m))).split()
        with open(base + ".log", "w") as f:
            childproc.run(args, stdout=f, stderr=subprocess.STDOUT, env=env, timeout=600)
        lines = open(base + ".log", errors="replace").read().splitlines()
        if any(re.match(r"event: MAGIC_CONTROL learn .*\b%d\b" % mine[0], x) for x in lines):
            break
    return lines


def events(ffd, dump, out, expect_fail):
    import t33_learn
    os.makedirs(out, exist_ok=True)
    evs, bad, seen = given_lines(dump), 0, set()
    s = t33_learn.sweep_obj(out, ffd)
    skill_job = {x: j for j, v in NAMED.items() for x in v}
    for ev, gives in evs.items():
        skills = {x for _, x in gives} - FUSIONS
        for x in sorted(skills - set(skill_job)):
            print("FAIL t157 event %d:%d:%d gives %d: not in all_jobs.cpp's table" % (*ev, x))
            bad += 1
        for j in sorted({skill_job[x] for x in skills if x in skill_job}):
            mine = sorted(x for x in skills if skill_job.get(x) == j)
            seen |= set(mine)
            others = t154.party(j)[:-1] if j != 10 else [0, 1, 2, 3]
            lines = event_run(ffd, out, s, ev, j, mine, others)
            got = [(int(m[1]), int(m[2]), m[3]) for m in map(LEARN.match, lines) if m]
            ran = all(any(re.match(r"event: MAGIC_CONTROL learn .*\b%d\b" % x, l) for l in lines) for x in mine)
            ok = ran and set(got) == {(m, x, "story") for m in others for x in mine} and len(got) == 4 * len(mine)
            bad += (ran and not ok) if expect_fail else not ok
            print("%s t157 event %d:%d:%d job %d gives %s%s; the recoloured four learn %s" % (
                "ok  " if ok else "caught" if expect_fail else "FAIL", *ev, j, mine, "" if ran else " (NOT RUN)", got))
    if seen != set(skill_job):
        print("FAIL t157: no event gives %s" % sorted(set(skill_job) - seen))
        bad += 1
    return (0 if bad else 1) if expect_fail else 1 if bad else 0


if __name__ == "__main__":
    A = sys.argv
    if A[1] == "--write":
        write(A[2])
    elif A[1] == "--events":
        sys.exit(events(*A[2:5], "--expect-fail" in A))
    else:
        sys.exit(check(A[2], "--expect-fail" in A))
