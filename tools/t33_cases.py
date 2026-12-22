#!/usr/bin/env python3
"""t33_cases.py -- Milestone 159, PHASE2.md T33: EVERY BATTLE COMMAND THROUGH THE NEW BAR.

Each command id the game can give a member is used with the pad only (Down to its row in column 1, Confirm, the list's entry in the bar,
the target, then Confirm every 20 frames to the battle's end) in a battle whose trace (FFD_BTL_TRACE) tools/parity/emu_ticks.py replays on the
original step for step (0 mismatches, the draw state too). The member gets the command the game's own way: a passive ability in a slot (--ability:
SetMemberCommandAbility lists the passives' command byte +0x16), the spells party-wide (--magic: IsUseMagic), the items (--item).

usage: t33_cases.py --write <out> [--shard i/n | --only a,b] [--size WxH]      the replay files and one line per case: "<name> <ffd args>"
       t33_cases.py --check <out> [--shard i/n] [--canary wrongrow]   the logs / traces / emu_ticks results of the cases (exit 1 on a failure;
                                                                     with --canary: exit 0 only when a case's expectation fails)
       t33_cases.py --table                                         the FUNCTION_MAP table: command -> replay -> screenshot -> result
The expectations name what the command does in the log (its top line, the cast) -- the reach check; that the result equals the original's is
emu_ticks' (the whole battle, every step). Picks / Downs come from the command's place in the original's list (SetMemberCommandAbility's order).
"""
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)

# name, command id, the command's name (system_message table 5), ffd args, Downs to the row, expectations [(where, regex, at least)], extra env,
# own keys (None: the common flow). where: "log" the run's log, "btl" its battle trace.
S = "--party 0"
CASES = [
    ("t33_c06", 6, "White Magic", S + " --ability 0:1:19 --magic 1", 1, [("log", r"^battle: Sol casts Cure \(4 MP\)$", 1)]),
    ("t33_c07", 7, "Black Magic", S + " --ability 0:1:29 --magic 25", 1, [("log", r"^battle: Sol casts Fire \(5 MP\)$", 1)]),
    ("t33_c08", 8, "Red Magic", S + " --ability 0:1:49 --magic 1,25", 1, [("log", r"^battle: Sol casts Cure \(4 MP\)$", 1)]),
    ("t33_c09", 9, "Summon", S + " --ability 0:1:39 --magic 49", 1, [("log", r"^battle: Sol casts Sylph \(12 MP\)$", 1)]),
    ("t33_c10", 10, "Ninjutsu", S + " --ability 0:1:81 --magic 67", 1, [("log", r"^battle: Sol casts Flame \(18 MP\)$", 1)]),
    ("t33_c11", 11, "Battle Arts", S + " --ability 0:1:4 --magic 83", 1, [("log", r"^battle: Sol casts Strike \(4 MP\)$", 1)]),
    ("t33_c12", 12, "Holy Blade", S + " --ability 0:1:66 --magic 221", 1, [("log", r"^battle: Sol casts Pommel \(15 MP\)$", 1)]),
    ("t33_c13", 13, "Dark Blade", S + " --ability 0:1:76 --magic 95", 1, [("log", r"^battle: Sol casts Darkness \(1 MP\)$", 1)]),
    ("t33_c14", 14, "Dragon Arts", S + " --ability 0:1:61 --magic 101", 1, [("log", r"^battle: Sol casts Fire Breath \(10 MP\)$", 1)]),
    ("t33_c15", 15, "Martial Arts", S + " --ability 0:1:7 --magic 109", 1, [("log", r"^battle: Sol casts Kick \(1 MP\)$", 1)]),
    ("t33_c16", 16, "Bardsong", S + " --ability 0:1:63 --magic 117", 1, [("log", r"^battle: Sol casts Lovely Lullaby \(16 MP\)$", 1)]),
    ("t33_c17", 17, "Dance", S + " --ability 0:1:80 --magic 128", 1, [("log", r"^battle: Sol casts Drain Samba \(20 MP\)$", 1)]),
    ("t33_c18", 18, "Magic Blade", S + " --ability 0:1:59 --magic 137", 1, [("log", r"^battle: Sol casts Burning Slash \(8 MP\)$", 1)]),
    ("t33_c19", 19, "Aim", S + " --ability 0:1:72 --magic 147", 1, [("log", r"^battle: Sol casts Precise Shot \(3 MP\)$", 1)]),
    # Res. Element's spells cost 24 MP: Aigis (49 MP); her Red Magic (job 1's fixed command) stands above it.
    ("t33_c20", 20, "Res. Element", "--party 1 --ability 1:1:71 --magic 234", 2, [("log", r"^battle: Aigis casts Barfire \(\d+ MP\)$", 1)]),
    ("t33_c21", 21, "Boost Element", S + " --ability 0:1:85 --magic 243", 1, [("log", r"^battle: Sol casts Enfire \(18 MP\)$", 1)]),
    ("t33_c22", 22, "Jump", S + " --ability 0:1:62", 1, [("log", r"^battle: top: Jump$", 2)]),
    # Doublecast: the two spells picked from its list (White Magic's), cast one after the other.
    ("t33_c25", 25, "Doublecast", S + " --ability 0:0:60 --ability 0:2:19 --magic 1", 1, [("log", r"^battle: Sol casts Cure \(4 MP\)$", 2)]),
    # Alchemy: the bar's item list (its "Equipment" row first): Down to Potion, Potion, then the second item, the target.
    ("t33_c26", 26, "Alchemy", S + " --ability 0:1:75 --item 420:5 --item 423:5", 1, [("log", r"^battle: top: Potion$", 1)], {},
     ["470 press down", "480 press confirm", "500 press down", "510 press confirm", "530 press confirm", "550 press confirm", "570 press confirm"]),
    ("t33_c27", 27, "Call", S + " --ability 0:1:48", 1, [("log", r"^battle: top: Failed\.$", 1)]),
    ("t33_c28", 28, "Pickpocket", S + " --ability 0:1:11", 1, [("log", r"^battle: top: Pickpocket$", 1)]),
    ("t33_c29", 29, "Flee", S + " --ability 0:1:12", 1, [("log", r"^battle: top: Fled\.$", 1)], {"FFD_BATTLE_FLAGS": "1"}),
    ("t33_c30", 30, "Steal", S + " --ability 0:1:14", 1, [("log", r"^battle: top: Steal$", 1)]),
    ("t33_c31", 31, "Mug", S + " --ability 0:1:17", 1, [("log", r"^battle: top: Mug$", 1)]),
    ("t33_c32", 32, "Focus", S + " --ability 0:1:8", 1, [("log", r"^battle: top: Focus$", 1)]),
    ("t33_c33", 33, "Riposte", S + " --ability 0:1:10", 1, [("log", r"^battle: top: Preparing to deflect incoming attacks!$", 1)]),
    # Memorandom: the member's next list is four random learnt abilities + Defend + Change (SetBtlPlayerAbility, +0xc0 bit 30); Sol has
    # learnt none -> a two-row list (Defend, Change), column 1 empty: the hand goes to column 2 (the M159 fix) and Defend is picked.
    ("t33_c34", 34, "Memorandom", S + " --ability 0:1:64 --magic 1,25", 1, [("btl", r"^W \d+ 0 3 0 0 -1 -1$", 1)]),
    ("t33_c35", 35, "Benediction", S + " --ability 0:1:70", 1, [("log", r"^battle: top: Benediction$", 1)]),
    ("t33_c36", 36, "Backup", S + " --ability 0:1:74", 1, [("log", r"^battle: top: Followed up on an ally's attack!$", 1)]),
    ("t33_c37", 37, "Throw", S + " --ability 0:1:82 --item 20:3", 1, [("log", r"^battle: top: Throw$", 1)]),
    ("t33_c38", 38, "Clarity", S + " --ability 0:1:84", 1, [("log", r"^battle: top: Failed\.$", 1)]),
    ("t33_c39", 39, "Attune Blade", S + " --ability 0:1:58", 1, [("log", r"^battle: top: Attune Blade$", 1)]),
    ("t33_c44", 44, "Draw Attacks", S + " --ability 0:1:78", 1, [("log", r"^battle: top: Draw Attacks$", 1)]),
    ("t33_c48", 48, "Third Eye", S + " --ability 0:1:107", 1, [("log", r"^battle: top: Sense Weakness$", 1)]),
    # Command 49 (the Auto-Crossbow / Harp's "Attack", passive 110) takes Attack's place: the list's first row.
    ("t33_c49", 49, "Attack", S + " --ability 0:1:110", 0, [("log", r"^battle: commands of Sol: \[49 Attack\] \[2 Item\]", 1),
                                                           ("log", r"^battle: Sol -> Goblin: \d+$", 1)]),
    # (d) the biggest list: Freelancer at job level 20 (6 slots), six cost-1 command passives and F-Ability (Magic Bomb learnt): 11 rows,
    # column 1 = 9 of them, scrolled; F-Ability (row 8) opened with the pad, Magic Bomb cast.
    ("t33_big", 5, "F-Ability", S + " --job 0:1:20:20 --ability 0:0:11 --ability 0:1:12 --ability 0:2:8 --ability 0:3:10 --ability 0:4:70"
     " --ability 0:5:74 --magic 1,25,156", 7,
     [("log", r"^battle: commands of Sol: \[1 Attack\] \[28 Pickpocket\] \[29 Flee\] \[32 Focus\] \[33 Riposte\] \[35 Benediction\] "
              r"\[36 Backup\] \[5 F-Ability\] \[2 Item\] \[3 Defend\] \[4 Change\]$", 1),
      ("log", r"^battle: Sol casts Magic Bomb \(10 MP\)$", 1)]),
]
# The commands covered by other blocks, and the ones no member can get (the proof: tools/t33_cases.py --table's notes).
ELSEWHERE = [(1, "Attack", "battle, battle_columns", "the first replays (M56..)"), (2, "Item", "battle_item", "Potion on Sol"),
             (3, "Defend", "battle_col_defend", "column 2"), (4, "Change", "battle_col_change / bar_hands_*", "the hands' window (T21)"),
             (5, "F-Ability", "fability (+ t33_big)", "Magic Bomb (T32)")]
UNREACHABLE = [(23, "Jump"), (24, "Blue Magic"), (40, "Dummy 1"), (41, "Dummy 2"), (45, "Boost Jump"), (46, "Fall"), (47, "Jump")]
DEBUG = [(42, "All abilities", "passive 100 (debug item 639)"), (43, "Debug Attack", "passive 99 (debug item 638)")]


def case(c):
    c = list(c) + [{}, None][len(c) - 6:]
    return dict(zip(("name", "cmd", "label", "args", "downs", "expect", "env", "keys"), c))


def shard(cases, spec):
    if spec and spec.startswith("only:"):  # (--only a,b: the canaries' cases)
        return [c for c in cases if c[0] in spec[5:].split(",")]
    if not spec:
        return cases
    i, n = (int(x) for x in spec.split("/"))
    return [c for k, c in enumerate(cases) if k % n == i]


def keys(c, size, out):
    """The pad's inputs (frames: 60 a second, the battle's tick every second frame). Down to the row, Confirm (the command), the list's
    entry, the target; shots of the list / target; Confirm every 20 frames (Attack: the cursor returns to the first row) to the end."""
    tag, where = ("" if size == "640x400" else "_" + size), out
    if c["keys"]:
        out = list(c["keys"])
        opened = 485
    else:
        out = ["%d press down" % (450 + 6 * k) for k in range(c["downs"])]
        opened = 450 + 6 * c["downs"] + 10
        out += ["%d press confirm" % opened, "%d press confirm" % (opened + 20), "%d press confirm" % (opened + 40)]
    k = out
    k += ["%d screenshot %s/%s_list%s.png" % (opened + 10, where, c["name"], tag),
          "%d screenshot %s/%s_target%s.png" % (opened + 30, where, c["name"], tag)]
    if size != "640x400":
        return k + ["%d quit" % (opened + 40)]
    return k + ["%d press confirm" % f for f in range(600, 1800, 20)] + ["1800 quit"]


def write(out, spec, size):
    for c in map(case, shard(CASES, spec)):
        tag = "" if size == "640x400" else "_hd"
        lines = sorted(keys(c, size, out), key=lambda s: int(s.split()[0]))
        with open(os.path.join(out, c["name"] + tag + ".txt"), "w") as f:
            f.write("\n".join(lines) + "\n")
        env = " ".join("%s=%s" % kv for kv in c["env"].items())
        print("%s%s|%s|--battle 1 %s" % (c["name"], tag, env, c["args"]))


# (h) (Milestone 163) the bar while a member is away (Jump): from the jump ("top: Jump") to the landing's hit, every frame of the bar still
# draws the member's row (name and gauge) and the member never gets a command list.
AWAY = {"t33_c22": ("Sol", r"^battle: top: Jump$", r"^battle: Sol -> ")}


def away_fails(log, who, up, land):
    at = next((i for i, s in enumerate(log) if re.search(up, s)), None)
    end = next((i for i in range(at + 1, len(log)) if re.search(land, log[i])), None) if at is not None else None
    if at is None or end is None:
        return ["away: no jump / landing in the log"]
    frames, missing, f = 0, 0, None
    for s in log[at:end] + ["rowframe end"]:
        if s.startswith("rowframe"):
            if f is not None and not (f[0] and f[1]):
                missing += 1
            frames, f = frames + 1, [False, False]
        elif f is not None and re.match(r"^rowtext P \S+ \S+ \S+ %s$" % re.escape(who), s):
            f[0] = True
        elif f is not None and f[0] and s.startswith("rowtext gauge"):
            f[1] = True
    out = []
    if frames < 30:
        out.append("away: only %d frames between the jump and the landing" % frames)
    if missing:
        out.append("away: %d of %d frames without %s's row" % (missing, frames, who))
    if any(s.startswith("battle: commands of %s:" % who) for s in log[at:end]):
        out.append("away: a command list of %s while away" % who)
    return out


def away_selftest(path):
    """The away check's canary: the member's row taken out of one frame in the middle of the jump -> the check must fail."""
    log = open(path, errors="replace").read().splitlines()
    who, up, land = AWAY["t33_c22"]
    if away_fails(log, who, up, land):
        print("t33 away selftest: the real log fails already")
        return 1
    at = next(i for i, s in enumerate(log) if re.search(up, s))
    fr = [i for i in range(at, len(log)) if log[i].startswith("rowframe")][10]
    nxt = next(i for i in range(fr + 1, len(log)) if log[i].startswith("rowframe"))
    bad = log[:fr] + [s for s in log[fr:nxt] if not s.endswith(" " + who)] + log[nxt:]
    got = away_fails(bad, who, up, land)
    print("t33 away selftest: %s" % (got[0] if got else "NOT caught"))
    return 0 if got else 1


def check(out, spec, canary):
    bad, n_ok = [], 0
    for c in map(case, shard(CASES, spec)):
        nm = c["name"]
        fails = []
        try:
            log = open(os.path.join(out, nm + ".log"), errors="replace").read().splitlines()
            btl = open(os.path.join(out, nm + ".btl"), errors="replace").read().splitlines()
        except OSError as e:
            if canary:  # (a canary is caught by an expectation only, never by a missing file)
                print("t33 canary %s: %s" % (canary, e))
                return 2
            bad.append("%s: %s" % (nm, e))
            continue
        want = r"^battle: commands of \S+: .*\[%d %s\]" % (c["cmd"], re.escape(c["label"]))
        if not any(re.search(want, s) for s in log):
            fails.append("command %d %s not in the member's list" % (c["cmd"], c["label"]))
        for where, rx, least in c["expect"]:
            got = sum(1 for s in (log if where == "log" else btl) if re.search(rx, s))
            if got < least:
                fails.append("%s: /%s/ %d times, wanted >= %d" % (where, rx, got, least))
        if any("runtime error" in s or "ERROR: AddressSanitizer" in s for s in log):
            fails.append("a sanitizer error")
        if nm in AWAY:
            fails += away_fails(log, *AWAY[nm])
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
            bad.append("%s (%d %s): %s" % (nm, c["cmd"], c["label"], "; ".join(fails)))
        else:
            n_ok += 1
    n = n_ok + len(bad)
    if canary:
        print("t33 canary %s: %d of %d cases fail%s" % (canary, len(bad), n, (": " + bad[0][:160]) if bad else ""))
        return 0 if bad else 1
    for b in bad:
        print("FAIL t33 " + b)
    print("t33: %d cases, %d pass (pad only; emu_ticks 0 mismatches; check_row ok)" % (n, n_ok))
    return 1 if bad else 0


def table():
    print("| cmd | name | replay (block) | screenshot | result |")
    print("|---|---|---|---|---|")
    rows = [(i, nm, blk, "-", res + " (passes)") for i, nm, blk, res in ELSEWHERE]
    for c in map(case, CASES):
        rows.append((c["cmd"], c["label"] + (" (12-row list: 11 rows)" if c["name"] == "t33_big" else ""), c["name"],
                     "build/test/%s_list[_1920x1080].png" % c["name"], "emu_ticks 0 mismatches, check_row ok"))
    for i, nm in UNREACHABLE:
        rows.append((i, nm, "-", "-", "UNREACHABLE: no passive record has +0x16 = %d (SetMemberCommandAbility / SetBtlPlayerAbility list only "
                     "passives' +0x16; the data's 113 passives)" % i))
    for i, nm, why in DEBUG:
        rows.append((i, nm, "-", "-", "UNREACHABLE in play: only %s" % why))
    for r in sorted(rows, key=lambda r: (r[0], r[2])):
        print("| %d | %s | %s | %s | %s |" % r)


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
    if "--away-selftest" in a:
        return away_selftest(opt("--away-selftest"))
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main())
