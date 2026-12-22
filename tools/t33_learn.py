#!/usr/bin/env python3
"""t33_learn.py -- Milestone 164, PHASE2.md T33 (e) / (f) (2) / (g) (2): OBTAINING JOBS, SPELLS AND ABILITIES BY THE STORY.

The cases come from the event dump (ffd --dump-events): every event with a JOB_CONTROL, MAGIC_CONTROL, ABILITY_CONTROL or
PARTY_MERGE line (MargeLearnAbility) of all scenarios.

  trace   each such event as one item of tools/parity/event_sweep.py (its directed item 100000 + 10 * line: the state the IFs on the
          path to the event's last such line ask for), run on the port and on the original's SceneMain under the emulator, compared
          every tick: the state, the per-tick calls and GameClass's records -- the learned jobs (+0x21524), the party's spells
          (+0x21494), abilities (+0x214f4) and the member records. Every control line must have run (the items' .cov) with 0 differences.
  jobpage after each event with a JOB_CONTROL line, the same item's plan, then the pad (the plan's "manual" keys: Menu, Up, Up,
          Confirm = the top page's Job): the Job page's list ("menu: Job page: <name> (<n> jobs) [ <ids> ] member <m>") must equal the
          list the original's MenuClass::CreateJobList makes after the same LearnJob / ForgetJob calls (tools/parity/job_list_expect.py,
          the new game's records as the item's "zero"). The first crystal (0:2011:6, Warrior) also before the event (no "start"):
          screenshots t33l_job_before.png / t33l_job_after.png.

usage: t33_learn.py --cases <events.txt> <out>             (writes <out>/t33l_cases.json)
       t33_learn.py --trace <out> --ffd <binary> [--jobs N] [--shard i/n] [--canary]   (--canary: FFD_LEARN_CANARY=1 on two job
                                                            events, round 1; exit 0 only when a record differs)
       t33_learn.py --jobpage <out> --ffd <binary> [--canary]           (--canary: FFD_LEARN_CANARY=1, exit 0 only when a list differs)
       t33_learn.py --jobchange <out> --ffd <binary> [--canary]         (Milestone 166: (e)'s job change from the first crystal's state;
                                                            --canary: FFD_KEY_CANARY=right, exit 0 only when it fails)
       t33_learn.py --table <out>                           the FUNCTION_MAP table
"""
import glob
import json
import os
import re
import subprocess
import sys
import types

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path[:0] = [os.path.join(HERE, "parity")]
OPS = ("JOB_CONTROL", "MAGIC_CONTROL", "ABILITY_CONTROL", "PARTY_MERGE")
SO = os.path.join(ROOT, "orig/android/lib/arm64-v8a/libjniproxy.so")
OBB = os.path.join(ROOT, "orig/android/assets/main.obb")
# Menu, Up, Up, Confirm (the top page's Job), Confirm (the first member: its list); then RB (the next member's: light / dark, T30), out (platform::Key numbers)
KEYS = [(6, 2, 30), (0, 2, 10), (0, 2, 10), (4, 2, 20), (4, 2, 30)]
NEXT_KEYS = [(10, 2, 30)]
OUT_KEYS = [(5, 2, 20)] * 3
SHOT = (0, 2011, 6)
# The control lines no item of the trace reaches (Milestone 164, run as run_tests.sh's two shards; an open gap, STATE.md: the state their
# IFs ask for was not found): chapter 10 map 809 event 10 line 110 and chapter 11 map 100 event 9 (Milestone 119's sweep did not reach them
# either). Any other line not run fails.
# Milestone 173 (T57 (d)): 10:809:10 line 110 is DEAD by the script's own code -- line 109 is EXIT and no line of the event jumps to 110
# (its jumps: IF 69 -> 73, GOTO 72 -> 104, IF 102 -> 104; CALLs go to other events). 11:100:9 lines 105-109 (behind IF 104 -> 117) stay open.
# Milestone 200: 11:100:9 never STARTS in any round (none of its lines runs; IF 104 asks system flag 10 == 0, the zero state's):
# the event is a select event at (8,16), and map 100's boot auto event 0 calls event 1 (flag 1:150 == 0) or event 14 (== 1),
# both ending with common event 260 to map 203 (both ways run to 203 on both sides). Common 260 / 261's IFs read work words 261
# writes itself, so no proof yet that no state keeps the party on map 100: open (STATE.md T57 (d)).
# Milestone 202: PROVED DEAD (KNOWN_NOT_CHECKED's line): event 9 is a select event that no event of the scenario calls (the only CALLs
# on map 100: event 0 -> 1 / 14, 1 / 14 / 9 -> common 260); event 0 (boot auto, no IF before its CALLs) runs on every entry and calls 1
# or 14 (flag 1:150 either way), neither has an IF / GOTO / EXIT before its VARIABLE_SET_LIST (map 203) + CALL 260, and common 260 has
# only forward IFs (to lines <= 29), no GOTO / EXIT before its MAP_CHANGE on line 35 (its CALLs into 261 / 263 return or hold the
# player for good): the player never gets control on map 100.
# Milestone 202: the job events whose Job page is not checked (15 before M202; 12 now checked: the items 4-9 and every JOB line's directed
# items tried, FFD_EVT_COVER set so the story runs on, a page with a member required):
KNOWN_NOT_CHECKED = {
    "t33l_4_1015_21": "its JOB lines run (as 4:1015:12's, whose page is checked) but the menu never opens after them on map 1015 in any "
                      "item, also with the story played on (walk 900 + run 6000 twice): common event 271 starts every tick there",
    "t33l_8_1500_24": "its lines run, then the event leaves for map 1 (line 125-126), whose event 25 swaps in party group 1 "
                      "(PARTY_INFO_SWAP) and its member leaves: in every item the menu opens with no member, no list to compare",
    "t33l_11_100_9": "DEAD by the script (Milestone 202's proof, FUNCTION_MAP 'Milestone 202'): a select event no event calls; map 100's "
                     "boot auto event 0 always calls event 1 or 14, both reach common 260's unconditional MAP_CHANGE (line 35) to map 203 "
                     "before the player has control",
}
KNOWN_UNRUN = {(10, 809, 10, 110), (11, 100, 9, 105), (11, 100, 9, 106), (11, 100, 9, 107), (11, 100, 9, 108), (11, 100, 9, 109)}


def cases(events_path):
    out, ev = [], None
    for l in open(events_path, encoding="utf-8", errors="replace"):
        m = re.match(r"event (\d+) (\d+) (\d+) at", l)
        if m:
            ev = tuple(map(int, m.groups()))
            continue
        m = re.match(r"\s+(\d+) (\w+):((?: [0-9a-f]{2})*)\s*$", l)
        if m and ev is not None and m.group(2) in OPS:
            b = [int(x, 16) for x in m.group(3).split()]
            if not out or tuple(out[-1]["ev"]) != ev:
                out.append({"ev": list(ev), "lines": []})
            out[-1]["lines"].append([int(m.group(1)), m.group(2), b])
    for c in out:
        c["key"] = "%d:%d:%d:%d" % (tuple(c["ev"]) + (100000 + 10 * max(x[0] for x in c["lines"]),))
        c["name"] = "t33l_%d_%d_%d" % tuple(c["ev"])
    return out


def load(out):
    return json.load(open(os.path.join(out, "t33l_cases.json")))


def py():
    return dict(os.environ, PYTHONPATH=os.pathsep.join([os.path.join(ROOT, "build/pylib"), os.path.join(HERE, "parity")]))


def trace(out, ffd, jobs, canary, shard):
    cs = load(out)
    if canary:  # (the canary: two job events, the first crystal and chapter 3's first)
        cs = [c for c in cs if tuple(c["ev"]) in (SHOT, (3, 201, 7))]
    elif shard:
        i, n = (int(x) for x in shard.split("/"))
        cs = [c for k, c in enumerate(cs) if k % n == i]
    tag = ("canary" if canary else "") + (shard or "").replace("/", "of")
    d = os.path.join(out, "sweep" + tag)
    env = py()
    env.pop("LD_PRELOAD", None)
    if canary:
        env["FFD_LEARN_CANARY"] = "1"
    rep, ran, rc = [], set(), 0
    # Round 1: one item per event (the directed item of its last control line). Round 2 / 3: a directed item for each line round 1
    # did not run (100000 + 10 * line, then 200000 + 10 * line: the map's own auto events with random words too), rounds 4-13 the sweep's items 1, 0, 2, 3 .. 9 (random states). (The canary: round 1.)
    keys = [c["key"] for c in cs]
    # (round 4: the sweep's random item 1 reaches e.g. chapter 1's map 0 event 1, the debug start that learns every job and spell)
    nth = [None, lambda ln: 100000 + 10 * ln, lambda ln: 200000 + 10 * ln, lambda ln: 1, lambda ln: 0, lambda ln: 2, lambda ln: 3] + [lambda ln, k=k: k for k in range(4, 10)]
    for rnd in range(1 if canary else len(nth)):
        if not keys:
            break
        dr = d + ("" if rnd == 0 else "_%d" % rnd)
        cmd = [sys.executable, os.path.join(HERE, "parity/event_sweep.py"), "one", "--ffd", ffd, "--out", dr, "--jobs", str(jobs), "--chunk", "1"]
        for k in keys:
            cmd += ["--key", k]
        r = subprocess.run(cmd, env=env, stdout=open(os.path.join(out, "sweep%s_%d.log" % (tag, rnd)), "w"), stderr=subprocess.STDOUT).returncode
        rc = max(rc, r)
        got = [l.split(" ", 4) for l in open(os.path.join(dr, "report.txt"))]
        if len(got) != len(keys):
            print("FAIL t33l: round %d: %d items reported of %d" % (rnd, len(got), len(keys)))
            rc = 9
        rep += got
        for f in glob.glob(os.path.join(dr, "*.cov")):
            for l in open(f):
                w = l.split()
                if w and w[0] == "c":
                    ran.add(tuple(map(int, w[1:5])))
        logged(cs, dr, ran)
        if rnd + 1 >= len(nth):
            break
        keys = []
        for c in cs:
            for ln, _, _ in c["lines"]:
                if tuple(c["ev"]) + (ln,) not in ran:
                    keys.append("%d:%d:%d:%d" % (tuple(c["ev"]) + (nth[rnd + 1](ln),)))
                    c.setdefault("more", []).append(keys[-1])
                    break  # (one item per event and round: it may run the others too)
    diff = [w for w in rep if int(w[2])]
    if canary:
        hit = [w for w in diff if "RECORDS" in w[4]]
        print("t33l canary: %d of %d items differ in the records%s" % (len(hit), len(rep), "" if hit else " -- NOT CAUGHT"))
        return 0 if hit else 1
    bad, n_lines, unrun = 0, 0, []
    for c in cs:
        for ln, op, _ in c["lines"]:
            n_lines += 1
            if tuple(c["ev"]) + (ln,) not in ran:
                unrun.append("%d:%d:%d line %d %s" % (tuple(c["ev"]) + (ln, op)))
                if tuple(c["ev"]) + (ln,) not in KNOWN_UNRUN:
                    print("FAIL t33l: %s not run (not one of the known 6)" % unrun[-1])
                    bad += 1
        c["ran"] = [ln for ln, _, _ in c["lines"] if tuple(c["ev"]) + (ln,) in ran]
    json.dump({c["name"]: c["ran"] for c in cs}, open(os.path.join(out, "t33l_ran%s.json" % tag), "w"))
    for w in diff:
        print("FAIL t33l: %s differs: %s" % (w[0], w[4][:200].rstrip()))
        bad += 1
    if rc not in (0, 1):
        print("FAIL t33l: event_sweep exit %s" % rc)
        bad += 1
    for u in unrun:
        print("t33l: not run: %s" % u)
    ticks = sum(int(w[1]) for w in rep)
    print("t33l: %d events, %d items, %d control lines, %d run, %d ticks compared with the original, %d items with a difference" % (
        len(cs), len(rep), n_lines, n_lines - len(unrun), ticks, len(diff)))
    return 1 if bad else 0


def logline(op, b):
    """The port's log line of a control line (EventSystem::LogScript)."""
    if op == "PARTY_MERGE":
        return None
    i = (b[1] << 8 | b[2]) if op == "MAGIC_CONTROL" else b[1]
    i = i - 0x10000 if op == "MAGIC_CONTROL" and i & 0x8000 else i
    f = b[3] if op == "MAGIC_CONTROL" else b[2]
    return "event: %s %s %d%s" % (op, "learn" if f & 1 else "forget", i, "" if op == "JOB_CONTROL" else (" (party-wide)" if f & 2 else ""))


def logged(cs, d, ran):
    """A control line counts as run too when the log of an item that started its event shows the event's control lines in their order
    from it on: the sweep's coverage names the map loaded when a line runs, so an event that changes the map and runs on (chapter 1's
    map 0 event 1, the debug start) has its later lines filed under the new map."""
    for plan in glob.glob(os.path.join(d, "*.plan")):
        items, cur = [], None
        for l in open(plan):
            w = l.split()
            if w and w[0] == "map":
                cur = [int(w[1]), int(w[2])]
            elif w and w[0] == "start" and cur:
                items.append(tuple(cur + [int(w[1])]))
        log = [l.rstrip("\n") for l in open(plan[:-5] + ".log", errors="replace") if re.match(r"event: (JOB|MAGIC|ABILITY)_CONTROL ", l)]
        for c in cs:
            if tuple(c["ev"]) not in items or len(items) != 1:
                continue
            want = [(ln, logline(op, b)) for ln, op, b in c["lines"] if logline(op, b)]
            k = 0
            for ln, s in want:  # (in order; the first line that is not there ends the run)
                while k < len(log) and log[k] != s:
                    k += 1
                if k == len(log):
                    break
                ran.add(tuple(c["ev"]) + (ln,))
                k += 1


def sweep_obj(out, ffd):
    import event_sweep
    a = types.SimpleNamespace(out=os.path.join(out, "plans"), ffd=os.path.abspath(ffd), mode="one", jobs=1)
    return event_sweep.Sweep(a)


def jobpage_run(ffd, d, c, ev, item, tag, start, canary):
    """One port run: the item's plan (without its "start" for "before"), then the pad. -> (log lines, [(member, ids)])."""
    plan = ["item 0"] + [x for x in item if start or not x.startswith("start ")]
    plan += ["manual 1"] + ["press %d %d %d" % k for k in KEYS]
    if ev == SHOT and not canary:
        plan += ["shot %s/build/test/t33l_job_%s.png" % (ROOT, tag)]
    plan += ["press %d %d %d" % k for k in NEXT_KEYS + OUT_KEYS]
    base = os.path.join(d, "%s_%s" % (c["name"], tag))
    open(base + ".plan", "w").write("\n".join(plan) + "\n")
    os.makedirs(base + ".save", exist_ok=True)
    # (Milestone 202: FFD_EVT_COVER too -- without it the sweep records no script line run, so its "run" step ended after 1000 ticks
    # in every story scene ("no new line for 1000 ticks") and the trace's own items could not reach the lines here)
    env = dict(os.environ, SDL_VIDEODRIVER="offscreen", FFD_EVT_SWEEP=base + ".plan", FFD_EVT_COVER=base + ".cov", FFD_SAVE_DIR=base + ".save",
               FFD_DEFAULT_SETTINGS="1", FFD_ORIGINAL="1", FFD_STUCK_TICKS="100000", LP_NUM_THREADS="0")
    if ev == SHOT:
        env["FFD_EVT_SHOTS"] = base + ":0"  # (the frames drawn, for the plan's "shot")
    if canary:
        env["FFD_LEARN_CANARY"] = "1"
    env.pop("FFD_FIELD_TRACE", None)
    with open(base + ".log", "w") as log:
        subprocess.run([ffd, "--scene", "field", "--mute", "--size", "640x400", "--chapter", str(ev[0]), "--map", str(ev[1]),
                        "--auto-quit", "1000000000"], cwd=ROOT, env=env, stdout=log, stderr=subprocess.STDOUT, timeout=600)
    lines = open(base + ".log", errors="replace").read().splitlines()
    pages = []
    for l in lines:
        m = re.match(r"menu: Job page: (.*) \(\d+ jobs\) \[([ \d]*)\] member (-?\d+)", l)
        if m and (not pages or pages[-1][0] != int(m.group(3))):
            pages.append((int(m.group(3)), m.group(2).split(), m.group(1)))
    return lines, pages


def jobpage_case(ffd, d, s, c, canary):
    """-> (result lines, bad, pages checked, [ids after])."""
    ev = tuple(c["ev"])
    jl = [(ln, logline(op, b)) for ln, op, b in c["lines"] if op == "JOB_CONTROL"]
    # (Milestone 202: the trace's rounds 4-13 try the sweep's random items 1, 0, 2 .. 9; before, this list stopped at 3, so 15 events whose
    # lines ran only with items 4-9 were "not checked")
    # (Milestone 202: every JOB line's directed items, then the sweep's random items 1, 0, 2 .. 9 as the trace's rounds 4-13 -- before,
    # only the first line's and items 1, 0, 2, 3; an event counts as run when ANY of its JOB_CONTROL lines ran (the trace may run an event's
    # lines in different items: 4:1015:12's line 302 sits behind the IF on line 301, 382-384 later). The expected list
    # is made from every JOB_CONTROL line the run logged, so lines of other events are counted too. When the lines ran but the menu
    # did not open (the scene goes on: a parallel event, a map change), the same item again with the story played on: "walk 900" (the
    # sweep's own Confirm now and then) and "run 6000" twice, then the pad.)
    if c["name"] in KNOWN_NOT_CHECKED and not os.environ.get("T33L_ALL"):  # (their whole search: T33L_ALL=1, ~26 runs each)
        return [], 0, 0, None
    cand = [int(c["key"].split(":")[3])]
    for ln, _ in jl:
        cand += [100000 + 10 * ln, 200000 + 10 * ln]
    cand += [1, 0, 2, 3, 4, 5, 6, 7, 8, 9]
    cand = list(dict.fromkeys(cand))
    wants = set(w for _, w in jl)
    MORE = ["walk 900", "run 6000", "walk 900", "run 6000"]
    out, why = [], []
    found = None
    for nn in cand:
        base_item = s.item(s.by[ev], nn)
        for more in ([], MORE):
            item = base_item + more
            lines, pages = jobpage_run(ffd, d, c, ev, item, "after", True, canary)
            if os.environ.get("T33L_KEEP"):
                import shutil
                shutil.copy(os.path.join(d, "%s_after.log" % c["name"]), os.path.join(d, "%s_after_%d%s.log" % (c["name"], nn, "m" if more else "")))
            if not any(l in wants for l in lines if l.startswith("event: JOB_CONTROL ")):
                why.append("%d%s: the event's JOB_CONTROL lines did not run" % (nn, "+more" if more else ""))
                break
            if any(m >= 0 for m, _, _ in pages):  # (a page with a member: 8:1500:24's own lines can leave the party empty)
                found = item
                break
            why.append("%d%s: %s" % (nn, "+more" if more else "", "the page had no member" if pages else "the menu did not open"))
        if found:
            break
    else:
        return ["t33l jobpage %s: not checked -- no item both runs its JOB_CONTROL lines and opens the menu (%s)" % (c["name"], "; ".join(why))], 0, 0, None
    item = found
    ops = [("L" if w[0] == "learn" else "F") + w[1] for w in (l.split()[2:4] for l in lines if l.startswith("event: JOB_CONTROL "))]
    runs = [("after", ops, pages)]
    # (light / dark, T30: the same item with Sol and member 4 (the dark group's first) in the party; RB shows the second's list)
    glines, gpages = jobpage_run(ffd, d, c, ev, [("party 0 4 -1 -1 -1" if x.startswith("party ") else x) for x in item], "group", True, canary)
    runs.append(("group", [("L" if w[0] == "learn" else "F") + w[1] for w in (l.split()[2:4] for l in glines if l.startswith("event: JOB_CONTROL "))],
                 gpages))
    if ev == SHOT:
        _, before = jobpage_run(ffd, d, c, ev, item, "before", False, canary)
        runs.append(("before", [], before))
    bad = n = 0
    after = None
    for tag, o, pg in runs:
        if not pg:
            out.append("FAIL t33l jobpage %s %s: the Job page never opened" % (c["name"], tag))
            bad += 1
            continue
        env = py()
        env.pop("LD_PRELOAD", None)
        exp = subprocess.run([sys.executable, os.path.join(HERE, "parity/job_list_expect.py"), SO, OBB, ",".join(o) or "-",
                              ",".join(str(m) for m, _, _ in pg)], env=env, capture_output=True, text=True).stdout
        want = {int(m.group(1)): m.group(2).split() for m in re.finditer(r"job_list: member (\d+) \[([ \d]*)\]", exp)}
        for m, ids, name in pg:
            if m < 0:  # (a member the menu's list does not name: no record to ask the original for)
                out.append("t33l jobpage %s %s: %s (member -1) not checked" % (c["name"], tag, name))
                continue
            n += 1
            if want.get(m) != ids:
                bad += 1
                out.append("%s t33l jobpage %s %s: %s port [%s] original [%s]" % ("found" if canary else "FAIL", c["name"], tag, name,
                                                                              " ".join(ids), " ".join(want.get(m, ["?"]))))
            elif not canary:
                out.append("ok   t33l jobpage %s %s: %s [%s] = the original's (%s)" % (c["name"], tag, name, " ".join(ids), ",".join(o) or "-"))
        if tag == "after":
            after = {name: ids for _, ids, name in pg}
    return out, bad, n, after


def jobpage(out, ffd, canary):
    import concurrent.futures
    cs = [c for c in load(out) if any(op == "JOB_CONTROL" for _, op, _ in c["lines"]) and (not canary or tuple(c["ev"]) == SHOT)]
    if os.environ.get("T33L_ONLY"):  # (a debugging filter: names, comma-separated)
        cs = [c for c in cs if c["name"] in os.environ["T33L_ONLY"].split(",")]
    s = sweep_obj(out, ffd)
    d = os.path.join(out, "jobpage" + ("_canary" if canary else ""))
    os.makedirs(d, exist_ok=True)
    bad = n = skipped = 0
    res = {}
    with concurrent.futures.ThreadPoolExecutor(8) as ex:
        for c, (lines, b, k, after) in zip(cs, ex.map(lambda c: jobpage_case(ffd, d, s, c, canary), cs)):
            for l in lines:
                print(l)
            bad, n, skipped = bad + b, n + k, skipped + (after is None and not b)
            if after is not None:
                res[c["name"]] = after
    if not canary:
        json.dump(res, open(os.path.join(out, "t33l_jobpage.json"), "w"))
    print("t33l jobpage: %d job events, %d pages checked, %d differ, %d events not checked%s" % (len(cs), n, bad, skipped,
                                                                                            " (the canary)" if canary else ""))
    if canary:
        return 0 if bad else 1
    # (Milestone 202: the events still not checked must be the known ones; any other fails)
    unknown = [c["name"] for c in cs if c["name"] not in res and c["name"] not in KNOWN_NOT_CHECKED]
    for name, why in sorted(KNOWN_NOT_CHECKED.items()):
        if any(c["name"] == name for c in cs) and name not in res:
            print("t33l jobpage %s: known, not checked -- %s" % (name, why))
    for name in unknown:
        print("FAIL t33l jobpage %s: not checked (not one of the known %d)" % (name, len(KNOWN_NOT_CHECKED)))
    return 1 if bad or not n or unknown else 0


CHANGE_KEYS = [(4, 2, 20), (3, 2, 10), (4, 2, 20), (4, 2, 30), (4, 2, 30), (5, 2, 30), (4, 2, 20), (5, 2, 20), (5, 2, 20), (5, 2, 20)]


def jobchange(out, ffd, canary):
    """(e) Milestone 166: a job change through the pad from a story state -- the first crystal's item (0:2011:6, Warrior learned), then
    the Job page's Change jobs, Right to Warrior, the change, "Set character abilities." and the Ability page, the optimal equipment's
    yes. The records, bags and gil the menu left = the original's after MenuClass::EquipTakeOffAll + GameClass::ChangeJob, the Ability
    page's list (MenuClass::CreateSelectAbilityList) and MenuClass::SetEquipStrong, run on the state the menu opened on
    (tools/parity/ability_expect.py on the field trace's last two hand-over groups, FFD_FIELD_TRACE_BYTES=1)."""
    c = next(c for c in load(out) if tuple(c["ev"]) == SHOT)
    s = sweep_obj(out, ffd)
    d = os.path.join(out, "jobchange" + ("_canary" if canary else ""))
    os.makedirs(d, exist_ok=True)
    jl = [ln for ln, op, _ in c["lines"] if op == "JOB_CONTROL"]
    for nn in [int(c["key"].split(":")[3]), 100000 + 10 * jl[0], 200000 + 10 * jl[0], 1, 0]:
        plan = ["item 0"] + s.item(s.by[SHOT], nn) + ["manual 1"] + ["press %d %d %d" % k for k in KEYS + CHANGE_KEYS[:5]]
        if not canary:  # (on the Ability page the change opened; keys after it: the step takes the next drawn frame)
            plan += ["shot %s/build/test/t33l_change.png" % ROOT]
        plan += ["press %d %d %d" % k for k in CHANGE_KEYS[5:]]
        base = os.path.join(d, "change")
        open(base + ".plan", "w").write("\n".join(plan) + "\n")
        os.makedirs(base + ".save", exist_ok=True)
        env = dict(os.environ, SDL_VIDEODRIVER="offscreen", FFD_EVT_SWEEP=base + ".plan", FFD_SAVE_DIR=base + ".save",
                   FFD_DEFAULT_SETTINGS="1", FFD_ORIGINAL="1", FFD_STUCK_TICKS="100000", LP_NUM_THREADS="0",
                   FFD_FIELD_TRACE=base + ".ft", FFD_FIELD_TRACE_BYTES="1", FFD_EVT_SHOTS=base + ":0")
        if canary:
            env["FFD_KEY_CANARY"] = "right"
        with open(base + ".log", "w") as log:
            subprocess.run([ffd, "--scene", "field", "--mute", "--size", "640x400", "--chapter", str(SHOT[0]), "--map", str(SHOT[1]),
                            "--auto-quit", "1000000000"], cwd=ROOT, env=env, stdout=log, stderr=subprocess.STDOUT, timeout=600)
        lines = open(base + ".log", errors="replace").read().splitlines()
        if any(l.startswith("event: JOB_CONTROL learn") for l in lines) and any(l.startswith("menu: open") for l in lines):
            break
    else:
        print("FAIL t33l jobchange: no item runs the crystal's JOB_CONTROL and opens the menu")
        return 0 if canary else 1
    change = [re.match(r"^menu: (.+) job (.+) -> (.+) \(HP ", l) for l in lines]
    change = [m for m in change if m]
    names = {"Warrior": 2}
    ops = []
    for l in lines:
        m = re.match(r"^menu: .+ job .+ -> (.+) \(HP ", l)
        if m:
            ops.append("C0:0:%d" % names.get(m[1], -1))
        m = re.match(r"^menu: Ability list: member (\d+) ", l)
        if m:
            ops.append("A" + m[1])
        if l.startswith("menu: SetEquipStrong"):
            ops.append("S0")
    env = py()
    env.pop("LD_PRELOAD", None)
    r = subprocess.run([sys.executable, os.path.join(HERE, "parity/ability_expect.py"), SO, OBB, base + ".ft", "-2", ",".join(ops) or "-",
                        "-1"], env=env, capture_output=True, text=True, timeout=600)
    exp = [l[len("ability_expect: "):] for l in r.stdout.splitlines() if l.startswith("ability_expect: ")]
    got = [l for l in lines if l.startswith("menu: Ability list:")]
    want = [l for l in exp if l.startswith("menu: Ability list:")]
    tail = next((l for l in exp if l.startswith("after: ")), "after: none")
    fails = []
    if not change or change[0][3] != "Warrior":
        fails.append("no change to Warrior (%s)" % (change[0][0] if change else "none"))
    if got != want:
        fails.append("the Ability page's list: port %s / original %s" % (got[:1], want[:1]))
    if not tail.startswith("after: equal"):
        fails.append("records after the menu: %s" % tail)
    if canary:
        print("ok   t33l jobchange canary (Right out) caught: %s" % fails[0][:160] if fails else "FAIL t33l jobchange canary (Right out) not caught")
        return 0 if fails else 1
    if fails:
        print("FAIL t33l jobchange: %s" % "; ".join(fails)[:500])
        return 1
    print("ok   t33l jobchange: after the first crystal (item %d), %s; the Ability page and the records / bags / gil the menu left = "
          "the original's (%s)" % (nn, change[0][0][len("menu: "):].split(" (HP")[0], tail[len("after: "):]))
    return 0


def table(out):
    ran, jp = {}, {}
    for f in glob.glob(os.path.join(out, "t33l_ran[0-9]*.json")):
        ran.update(json.load(open(f)))
    if os.path.exists(os.path.join(out, "t33l_jobpage.json")):
        jp = json.load(open(os.path.join(out, "t33l_jobpage.json")))
    print("| event (scenario map event) | control lines (line: op id flags) | run | Job page after it (ids) |")
    print("|---|---|---|---|")
    for c in load(out):
        ls = ", ".join("%d: %s %s" % (ln, op.split("_")[0], " ".join("%02x" % x for x in b)) for ln, op, b in c["lines"])
        print("| %d %d %d | %s | %d / %d | %s |" % (tuple(c["ev"]) + (ls, len(ran.get(c["name"], [])), len(c["lines"]),
                                                  "; ".join("%s %s" % (k, " ".join(v)) for k, v in jp.get(c["name"], {}).items()) or "-")))


def main():
    a = sys.argv[1:]

    def opt(k, d=None):
        return a[a.index(k) + 1] if k in a else d
    if "--cases" in a:
        i = a.index("--cases")
        cs = cases(a[i + 1])
        json.dump(cs, open(os.path.join(a[i + 2], "t33l_cases.json"), "w"), indent=0)
        print("t33l: %d events with %d control lines" % (len(cs), sum(len(c["lines"]) for c in cs)))
        return 0
    if "--trace" in a:
        return trace(opt("--trace"), opt("--ffd"), int(opt("--jobs", "8")), "--canary" in a, opt("--shard"))
    if "--jobpage" in a:
        return jobpage(opt("--jobpage"), opt("--ffd"), "--canary" in a)
    if "--jobchange" in a:
        return jobchange(opt("--jobchange"), opt("--ffd"), "--canary" in a)
    if "--table" in a:
        table(opt("--table"))
        return 0
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main())
