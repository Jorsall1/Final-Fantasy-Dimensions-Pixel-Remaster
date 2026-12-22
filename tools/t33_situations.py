#!/usr/bin/env python3
"""t33_situations.py -- Milestone 160, PHASE2.md T33 (c): THE BATTLE'S SITUATIONS THROUGH THE NEW BAR.

Each situation is a controller-only battle (the pad's keys only; the member's state set the game's own way or by a test option), its trace
(FFD_BTL_TRACE) replayed on the original by tools/parity/emu_ticks.py step for step (0 mismatches, the draw state too), the bar checked by
tools/check_row.py, screenshots at 640 x 400 (and 1920 x 1080 for the windows: the --size run stops after its shots).

usage: t33_situations.py --write <out> [--shard i/n | --only a,b] [--size WxH]   the replays + config folders; one line per case "<name>|<env>|<args>"
       t33_situations.py --check <out> [--shard i/n] [--canary <name>]          the logs / traces / emu_ticks results (exit 1 on a failure;
                                                                               --canary: exit 0 only when an expectation fails)
       t33_situations.py --table                                               the FUNCTION_MAP table: situation -> replay -> result

The situations (Diana's window opens first in formation 1 with --party 0,6: her keys come first):
  pre / sneak / back  the encounter's surprise bits 1 / 2 / 4 (FFD_SURPRISE: InitBtl's roll forced; the original's messages 265..267);
                      the back attack mirrored (the party on the left: T36 leaves it at the original's place)
  auto                X: auto battle on (the pad's key; BattleMain's auto toggle -> GameClass+0x1c = 2 a step), the battle to its end
  speed1 / speed6     Battle speed 1 / 6 from config.ini (the gauge fills in 60 / 124 steps: check_settings.py measures it; here the battle
                      under emu_ticks with that setting), Active mode
  all                 Cure with the pad's RT: one -> all targets (Diana: both members healed)
  libra               Libra on a Goblin: its info lines (HP, weaknesses) at the top
  berserk / confuse   Diana casts Berserk / Confuse on Sol: Sol's next turns are the original's own (no command list for Berserk; Confuse's
                      random target)
  levelup             EXP set high (--member-word 0:0x38): the victory window, "reaches level"
  joblevel            Sol a Warrior (job 2) with JP 9999 (--member-word 0:0xf0): the job level up lines and the abilities learnt
  gameover            Sol alone at 1 HP: "Party vanquished." and the game over
  guest               scenario 1's formation 50 (the Drake): its script's dialogue (bottom messages, op 15) and Barbara joining
                      (op 61) on its fifth turn, never the player's, then the scripted end (Milestone 163).
Not in the original: a pincer attack (InitBtl's surprise bits are 1 / 2 / 4 only, messages 265..267).
"""
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))

P2 = "--party 0,6"


def attack(start=450, end=1800):
    return ["%d press confirm" % f for f in range(start, end, 20)] + ["%d quit" % end]


def spell(index, target_keys, end=2400, cols=1):
    """Diana: White Magic (row 1), the list's entry `index`, the target keys, then Confirm every 20 frames. (Milestone 195, T133: every
    bar list stands in ONE column -- M191-M194's two columns are gone -- so the entry is reached by Down x index)"""
    moves = ["down"] * (index // cols) + ["right"] * (index % cols)
    k = ["450 press down", "460 press confirm"] + ["%d press %s" % (480 + 6 * i, m) for i, m in enumerate(moves)]
    k += ["510 press confirm"] + ["%d press %s" % (540 + 10 * i, t) for i, t in enumerate(target_keys)]
    k += ["%d press confirm" % (560 + 10 * len(target_keys))]
    return k + attack(640, end)


# name, args, env, config.ini lines, keys, expectations [(regex, at least)] on the log, shots [(frame, tag)]
CASES = [
    ("t33s_pre", P2, {"FFD_SURPRISE": "1"}, [], attack(), [(r"^battle: (top: )?Preemptive strike!$", 1), (r"^battle: end \(victory\)$", 1)],
     [(440, "start")]),
    ("t33s_sneak", P2, {"FFD_SURPRISE": "2"}, [], attack(), [(r"^battle: (top: )?Sneak attack!$", 1)], [(440, "start")]),
    ("t33s_back", P2, {"FFD_SURPRISE": "4"}, [], attack(), [(r"^battle: Back attack!$", 1), (r"^battle: end \(victory\)$", 1)],
     [(440, "start"), (520, "target")]),
    ("t33s_auto", P2, {}, [], ["450 press x"] + attack(1800, 3200), [(r"^battle: auto on \(pad\)$", 1), (r"^battle: end \(victory\)$", 1)],
     [(470, "on"), (700, "acting")]),
    ("t33s_speed1", P2, {}, ["battle_speed = 1", "battle_wait = 0"], attack(), [(r"^battle: config speed 1, .*mode active$", 1),
                                                                                 (r"^battle: end \(victory\)$", 1)], [(440, "start")]),
    ("t33s_speed6", P2, {}, ["battle_speed = 6", "battle_wait = 0"], attack(450, 2400), [(r"^battle: config speed 6, .*mode active$", 1),
                                                                                          (r"^battle: end \(victory\)$", 1)], [(440, "start")]),
    ("t33s_all", P2 + " --hp 0:20 --hp 6:30", {}, [], spell(0, ["rt"]), [(r"^battle: Diana casts Cure \(\d+ MP\)$", 1),
                                                                         (r"^battle: Diana -> Sol: \d+ healed$", 1),
                                                                         (r"^battle: Diana -> Diana: \d+ healed$", 1)], [(545, "all")]),
    ("t33s_libra", P2, {}, [], spell(1, []), [(r"^battle: Diana casts Libra \(\d+ MP\)$", 1), (r"^battle: top: No weaknesses\.$", 1)],
     [(545, "target"), (640, "info")]),
    ("t33s_berserk", P2 + " --ability 6:0:24 --magic 16", {}, [], spell(3, []), [(r"^battle: Diana casts Berserk \(\d+ MP\)$", 1)],
     [(545, "target")]),
    ("t33s_confuse", P2 + " --ability 6:0:22 --magic 11", {}, [], spell(3, ["right"]), [(r"^battle: Diana casts Confuse \(\d+ MP\)$", 1),
                                                                                       (r"^battle: Sol -> Sol: \d+$", 1)], [(545, "target")]),
    ("t33s_levelup", "--party 0 --member-word 0:0x38:99999", {}, [], attack(450, 2400), [(r"^battle: victory, ", 1),
                                                                                          (r"^battle: Sol reaches level \d+ \(from 3\)$", 1)],
     [(1100, "win")]),
    ("t33s_joblevel", "--party 0 --job 0:2:20:1 --member-word 0:0xf0:9999", {}, [], attack(450, 2400),
     [(r"^battle: top: Sol's job level up!$", 1), (r"^battle: top: .* learned!$", 1)], [(1300, "win")]),
    ("t33s_gameover", "--party 0 --hp 0:1", {}, [], attack(450, 1200), [(r"^battle: top: Party vanquished\.$", 1),
                                                                         (r"^battle: defeat -> game over$", 1)], [(700, "down")]),
    # (Milestone 163) the guest and the scripted dialogue: scenario 1's formation 50 (the Drake, HP 10000): on its fifth turn its script
    # (bsc.dat 0x25e3: formation 50, +0x19c == 5, battle flag 0x22 clear) shows the bottom messages (op 15), brings Barbara (member 9, op 61)
    # into the free slot 4 -- the player never gets her commands -- and ends the battle (BattleScaduleEnd). Sol + three strong members.
    ("t33s_guest", "--chapter 1 --battle 50 --party 0,12,13,14", {}, [], attack(450, 4700),
     [(r"^battle: script message \d+: Sol:\|Who are\.\.\.\?$", 1), (r"^battle: script message \d+: \?\?\?:\|", 1),
      (r"^battle: Barbara joins in slot 4$", 1), (r"^battle: scripted end \(BattleScaduleEnd\)$", 1)],
     [(4300, "dialogue"), (4400, "guest")]),
]
# The guest is never the player's: no command list of hers after she joins.
NO_LIST_GUEST = {"t33s_guest": (r"^battle: Barbara joins", r"^battle: commands of Barbara:")}
# Berserk: after the cast, Sol never gets a command list again (the original's own turns).
NO_LIST_AFTER = {"t33s_berserk": (r"^battle: Diana casts Berserk", r"^battle: commands of Sol:")}


def case(c):
    return dict(zip(("name", "args", "env", "config", "keys", "expect", "shots"), c))


def shard(cases, spec):
    if spec and spec.startswith("only:"):
        return [c for c in cases if c[0] in spec[5:].split(",")]
    if not spec:
        return cases
    i, n = (int(x) for x in spec.split("/"))
    return [c for k, c in enumerate(cases) if k % n == i]


def write(out, spec, size):
    hd = size != "640x400"
    for c in map(case, shard(CASES, spec)):
        tag = "_hd" if hd else ""
        shots = ["%d screenshot %s/%s_%s%s.png" % (f, out, c["name"], t, "_" + size if hd else "") for f, t in c["shots"]]
        keys = [k for k in c["keys"] if not k.endswith(" quit")]
        last = max(f for f, _ in c["shots"]) + 10
        k = keys + shots + (["%d quit" % last] if hd else [x for x in c["keys"] if x.endswith(" quit")])
        if hd:
            k = [x for x in k if int(x.split()[0]) < last] + ["%d quit" % last]
        with open(os.path.join(out, c["name"] + tag + ".txt"), "w") as f:
            f.write("\n".join(sorted(k, key=lambda s: int(s.split()[0]))) + "\n")
        env = dict(c["env"])
        d = os.path.abspath(os.path.join(out, c["name"] + tag + "_save"))
        os.makedirs(d, exist_ok=True)
        with open(os.path.join(d, "config.ini"), "w") as f:
            f.write("".join(x + "\n" for x in c["config"]))
        env["FFD_SAVE_DIR"] = d
        args = c["args"] if "--battle " in c["args"] else "--battle 1 " + c["args"]
        print("%s%s|%s|%s" % (c["name"], tag, " ".join("%s=%s" % kv for kv in env.items()), args))


def log_fails(c, log):
    fails, nm = [], c["name"]
    for rx, least in c["expect"]:
        got = sum(1 for s in log if re.search(rx, s))
        if got < least:
            fails.append("/%s/ %d times, wanted >= %d" % (rx, got, least))
    for a, b in [x[nm] for x in (NO_LIST_AFTER, NO_LIST_GUEST) if nm in x]:
        at = next((i for i, s in enumerate(log) if re.search(a, s)), None)
        if at is None or any(re.search(b, s) for s in log[at:]):
            fails.append("a command list after /%s/" % a)
    return fails


def guest_selftest(path):
    """The guest case's canaries on its own log: (1) the dialogue's lines taken out, (2) a command list of the guest put in after she
    joins -> the check must fail each time."""
    c = case(next(x for x in CASES if x[0] == "t33s_guest"))
    log = open(path, errors="replace").read().splitlines()
    if log_fails(c, log):
        print("t33s guest selftest: the real log fails already: %s" % log_fails(c, log)[0])
        return 1
    j = next(i for i, s in enumerate(log) if s.startswith("battle: Barbara joins"))
    muts = {"nodialogue": [s for s in log if not s.startswith("battle: script message")],
            "guestlist": log[:j + 1] + ["battle: commands of Barbara: [1 Attack]"] + log[j + 1:]}
    rc = 0
    for k, m in muts.items():
        got = log_fails(c, m)
        print("t33s guest selftest %s: %s" % (k, got[0] if got else "NOT caught"))
        rc |= 0 if got else 1
    return rc


def check(out, spec, canary):
    bad, n_ok = [], 0
    for c in map(case, shard(CASES, spec)):
        nm, fails = c["name"], []
        try:
            log = open(os.path.join(out, nm + ".log"), errors="replace").read().splitlines()
        except OSError as e:
            if canary:
                print("t33s canary %s: %s" % (canary, e))
                return 2
            bad.append("%s: %s" % (nm, e))
            continue
        fails += log_fails(c, log)
        if any("runtime error" in s or "ERROR: AddressSanitizer" in s for s in log):
            fails.append("a sanitizer error")
        if not canary:
            emu = os.path.join(out, "emu_ticks_" + nm + ".log")
            text = open(emu).read() if os.path.exists(emu) else ""
            if not re.search(r"draw state: [1-9]\d* steps compared, 0 mismatches", text) or \
               not re.search(r"emu_ticks: [1-9]\d* steps compared, \d+ widget results applied, 0 mismatches", text):
                fails.append("emu_ticks: not 0 mismatches (%s)" % (text.strip().splitlines() or ["no log"])[-1])
            r = subprocess.run([sys.executable, os.path.join(HERE, "check_row.py"), os.path.join(out, nm + ".log")],
                               capture_output=True, text=True)
            if r.returncode != 0:
                fails.append("check_row: " + (r.stdout.strip().splitlines() or ["?"])[-1][:200])
        if fails:
            bad.append("%s: %s" % (nm, "; ".join(fails)))
        else:
            n_ok += 1
    n = n_ok + len(bad)
    if canary:
        print("t33s canary %s: %d of %d cases fail%s" % (canary, len(bad), n, (": " + bad[0][:160]) if bad else ""))
        return 0 if bad else 1
    for b in bad:
        print("FAIL t33s " + b)
    print("t33s: %d situations, %d pass (pad only; emu_ticks 0 mismatches; check_row ok)" % (n, n_ok))
    return 1 if bad else 0


def table():
    print("| situation | replay (block t33s_*) | screenshots | result |")
    print("|---|---|---|---|")
    for c in map(case, CASES):
        print("| %s | %s | %s | emu_ticks 0 mismatches, check_row ok |" % (
            c["name"][5:], c["name"], ", ".join("build/test/%s_%s.png" % (c["name"], t) for _, t in c["shots"])))
    print("| pincer | - | - | NOT IN THE ORIGINAL: InitBtl's surprise bits are 1 / 2 / 4 (messages 265..267) only |")


def main():
    a = sys.argv[1:]
    opt = lambda k, d=None: a[a.index(k) + 1] if k in a else d
    if "--only" in a:
        a += ["--shard", "only:" + opt("--only")]
    if "--write" in a:
        write(opt("--write"), opt("--shard"), opt("--size", "640x400"))
        return 0
    if "--check" in a:
        return check(opt("--check"), opt("--shard"), opt("--canary"))
    if "--table" in a:
        table()
        return 0
    if "--guest-selftest" in a:
        return guest_selftest(opt("--guest-selftest"))
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main())
