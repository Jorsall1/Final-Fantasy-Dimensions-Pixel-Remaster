#!/usr/bin/env python3
"""battle_sweep.py -- Milestone 115: whole battles of the port against the original, over all the data (CLAUDE.md (16)).

Every battle runs twice: in the port (ffd with FFD_BTL_SWEEP=<plan>, game/battle_sweep.cpp: no drawing, every BattleScene
step traced) and in the original under unicorn (emu_ticks.Original, the same steps, random state and written words). Every
step's state, presentation state, Rand call and target draw must be equal. The groups:

  form     every formation of form.bin (1,887): the monsters' HP is held, then cut to 60 / 30 / 10 / 2 %, so that their
           scripts reach their phases; the party defends, attacks and casts; it wins at the end
  script   every distinct monster script three times more: the members its conditions ask for, a party that may lose
  magic    every spell record (1..511), cast by a party member at its own kind of target, and at the other ones it allows
  item     every item a command can use (Item, Throw, the two-item and the item spell commands)
  command  every command of the members, on two formations
  passive  every passive ability, in sets of six per member, three sets each
  replay   tools/parity/sweep_replays.txt: the battles kept for the bugs the sweep found
  weapon   every weapon in the right and in the left hand; every armour worn
  guests   (Milestone 216) every character who joins for a while, with their own record: every command and spell of theirs, statuses, KO
  jobstatus (Milestone 216, PHASE2.md T153 (d)) the same 40 pairs under every status that changes the battle picture (tools/check_t150.py status)
  jobskills (Milestone 217, PHASE2.md T154) every skill of each other-side job's commands carried out by its four recoloured users and an
           official one, the job's abilities in their slots (tools/check_t150.py skills)
  alljobs  (Milestone 213, PHASE2.md T150) each main character in each job of the other side (the 40 recoloured sprites) beside an
           official user of the job (the same sheet's sex), both giving every command of the job in the same order; with
           FFD_SWEEP_ART=1 the battles are drawn with the i-mode art and FFD_ART_LOG is kept per batch (tools/check_t150.py battles)

usage: battle_sweep.py <libjniproxy.so> <main.obb> <ffd> <out dir> [--jobs 28] [--group a,b] [--only KEY,...] [--every N] [--keep] [--fresh]
       battle_sweep.py --check <libjniproxy.so> <main.obb> <trace>...      (one JSON line per trace)
       battle_sweep.py --report <libjniproxy.so> <main.obb> <out dir>                   (the coverage)
Results: <out dir>/results.jsonl (one line per battle; the last one of a key counts). Exit 1 on any difference.
"""
import concurrent.futures as cf
import json
import os
import random
import re
import shutil
import struct
import subprocess
import childproc
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE]
PARTIES = ((0, 6, 1, 7, 2), (3, 4, 5, 8, 9), (10, 11, 12, 13, 14), (15, 16, 17, 18, 19), (0, 1, 2, 3, 4))
DISPATCH = 0x38C5E4  # BattleScriptExec: ldrb w8, [x0, x26]: x26 = the place in bsc.dat


def formations(form):
    out = []
    for c in range(struct.unpack_from("<I", form, 0)[0]):
        s = struct.unpack_from("<I", form, 4 + 4 * c)[0]
        for i in range(1024):
            o = struct.unpack_from(">H", form, s + 2 * i)[0]
            if o:
                q = s + o + 4
                out.append((c, i, struct.unpack_from(">h", form, s + o + 1)[0], [struct.unpack_from(">h", form, q + 7 * k)[0] for k in range(form[s + o + 3])]))
    return out


class Data:
    """The boot tables of the original (emu_core.Emu.boot)."""

    def __init__(self, so, obb_path):
        import emu_core
        import obb
        e = emu_core.Emu(so)
        e.boot(obb_path)
        G = emu_core.GAME
        rec = lambda p, st, n: [bytes(e.uc.mem_read(p + st * i, st)) for i in range(n)]
        self.magic = rec(e.r64(G + 0x343C0), 0x58, 512)
        self.cmd = rec(e.r64(G + 0x343E8), 0x30, 50)  # (LoadCommandAbilityData's 50 records)
        self.item = rec(G + 0x25380, 0x60, 0x280)
        self.npassive = e.r32(G + 0x34408)
        self.jobs = rec(e.r64(G + 0x4DDD0), 0x98, e.r32(G + 0x4DDC8))  # (Milestone 213, alljobs: LoadJobData's records)
        self.pas = rec(e.r64(G + 0x34410), 0x30, self.npassive)  # (LoadPassiveAbility's records: +0x16 the command group)
        for f in ("InitGameData", "ReadStartData"):  # (Milestone 216, guests: the members' own records as the game makes them)
            e.call("_ZN9GameClass%d%sEv" % (len(f), f), G)
        self.member = rec(G + 0x1A180, 0x4C4, 21)
        pack = obb.Obb(obb_path)
        self.form, self.bsc = formations(pack.read("form.bin")), pack.read("bsc.dat")


def u16(r, o):
    return struct.unpack_from("<H", r, o)[0]


def kind_of(f):
    """StartSelectTarget @ 0x395ad8: the target cursor's kind of a target byte."""
    if f & 0x20:
        return 9
    if f & 0x40:
        return 8
    if f & 0x80:
        return 4 if f & 4 else 5 if f & 8 else 0
    return 0 if f & 1 else 1 if f & 2 else 4 if f & 4 else 5 if f & 8 else 11 if f & 0x10 else 0


def kinds_of(f):
    ks = [kind_of(f)]
    for bit, k in ((1, 0), (2, 1), (4, 4), (8, 5), (0x10, 11)):
        if f & bit and k not in ks:
            ks.append(k)
    return ks


def job(slot, cmd, typ=0, one=()):
    one = list(one) or [(-1, 4, -1, 0, 0)]
    return "job %d %d %d %d %s" % (slot, cmd, typ, len(one), " ".join("%d %d %d %d %d" % o for o in one))


class Plans:
    def __init__(self, d):
        self.d = d
        self.out = []  # (key, lines)
        self.held = {}  # (Milestone 214, alljobs: key -> [[item, sheet, palette], ...] the weapons both users hold)

    def battle(self, key, scen, form, steps, party, members, body, seed, enc=()):
        lines = ["battle %d %d %d %d @TRACE@" % (scen, form, seed, steps), "party %d %d %d %d %d" % party]
        lines += ["enc %d %d" % x for x in enc]
        lines += ["member %d %d %d %d %d" % ((m,) + x) for m, x in zip(party, members) if x[0] >= 0]  # (a level < 0: the member's own record)
        self.out.append((key, [x for x in lines if not x.startswith("member -1")] + body + ["end"]))

    def members(self, r, level):
        return [(level + r.randrange(-3, 4), r.randrange(1, 19), r.randrange(1, 20), k & 1) for k in range(5)]

    def spell(self, slot, i, kind=None):
        f = self.d.magic[i][0x44]
        return job(slot, 5, 1, [(i, kind_of(f) if kind is None else kind, -1, 0, 0)])

    def form(self):
        """The party holds the members the scripts name (op 11 kind 1: the original reads through NULL without them); a slot
        stays free for a guest a script brings (op 61)."""
        usable = [i for i in range(1, 256) if self.d.magic[i][0x10] and self.d.magic[i][0x44] & 0x0C]
        for n, (c, f, turn, mons) in enumerate(self.d.form):
            r = random.Random(c * 4096 + f)
            party = PARTIES[n % len(PARTIES)]
            body = ["php 9000"]
            for a, b, pm in ((0, 1000, 700), (1000, 1600, 400), (1600, 2200, 200), (2200, 2800, 50)):
                body.append("floor %d %d %d" % (a, b, pm))
            for at, pm in ((1000, 590), (1600, 290), (2200, 90), (2800, 20)):
                body.append("ehp %d %d" % (at, pm))
            for s in range(5):
                body.append("cmds %d 1 3 5" % s)
                for _ in range(40):
                    body.append(r.choice((job(s, 3, 0, [(-1, 9, -1, 0, 0)]), job(s, 1), self.spell(s, r.choice(usable)))))
            if n % 4 == 3:  # empty party slots (the members keep their places)
                party = tuple(-1 if k in ((1,), (0, 3), (2, 4), (3,))[n // 4 % 4] else m for k, m in enumerate(party))
            bsc, named, guests = self.d.bsc, [], set()
            starts = [p for i in set(mons) | {turn} if i >= 0 for p in entries(bsc, 0, i)]
            for p, op in sorted(walk(bsc, starts)[0].items()):
                if op == 11 and bsc[p + 1] == 1 and bsc[p + 2] == 0:
                    v = struct.unpack_from(">h", bsc, p + 3)[0]
                    if 0 <= v < 21 and v not in named:
                        named.append(v)
                elif op == 61:
                    guests.add(bsc[p + 1])
            if named or guests:
                want = [m for m in named if m not in guests][:5]
                want += [m for m in party + PARTIES[0] if m not in want and m not in guests and m >= 0]
                party = tuple(want[:4 if guests else 5]) + ((-1,) if guests else ())
            enc = [(1, 1 + n % 12), (9, (0, 0, 0, 0, 0, 1, 2, 4)[n % 8])]
            self.battle("form:%d/%d" % (c, f), c, f, 4200, party, self.members(r, 20), body, n + 1, enc)

    def script(self):
        """Every distinct monster and formation script again, three times: the members its conditions ask for (op 9 form 4 and
        op 11: the first five, the last five, a random five), and the party attacks, casts, or is not kept alive."""
        bsc, done = self.d.bsc, set()
        usable = [i for i in range(1, 256) if self.d.magic[i][0x10]]
        for n, (c, f, turn, mons) in enumerate(self.d.form):
            ids = {i for i in set(mons) | {turn} if i >= 0}
            if ids <= done:
                continue
            done |= ids
            asks, named, guests = [], [], set()
            for p, op in sorted(walk(bsc, [q for i in ids for q in entries(bsc, 0, i)])[0].items()):
                if op == 61:
                    guests.add(bsc[p + 1])
                for at, where in ((p + 2, op == 9 and bsc[p + 1] == 4), (p + 1, op == 11)):
                    if where and bsc[at] == 1 and bsc[at + 1] == 0:
                        v = struct.unpack_from(">h", bsc, at + 2)[0]
                        for l in (asks, named)[:2 if op == 11 else 1]:
                            if 0 <= v < 21 and v not in l:
                                l.append(v)
            for t in range(3):
                r = random.Random(c * 4096 + f + 7777 * t)
                pool = [m for m in (asks, asks[::-1], r.sample(range(15), 15))[t] if m not in guests]
                party = [m for m in named if m not in guests]
                party += [m for m in pool + r.sample(range(15), 15) if m not in party and m not in guests]
                party = tuple(dict.fromkeys(party[:4 if guests else 5])) + ((-1,) if guests else ())
                body = ["php 9000"] if t < 2 else []
                for a, b, pm in ((0, 900, 600), (900, 1800, 300), (1800, 2600, 100)):
                    body.append("floor %d %d %d" % (a, b, pm))
                for at, pm in ((900, 450), (1800, 200), (2600, 30)):
                    body.append("ehp %d %d" % (at, pm))
                for s in range(5):
                    body.append("cmds %d 1 3 5" % s)
                    for _ in range(40):
                        body.append(job(s, 1) if r.random() < (0.7, 0.2, 0.5)[t] else self.spell(s, r.choice(usable)))
                self.battle("script:%d/%d.%d" % (c, f, t), c, f, 4200, party, self.members(r, (25, 40, 60)[t]), body,
                            5000 * t + n, [(1, 1 + n % 12)])

    # Twelve formations with several monsters of the first scenarios: what a spell or an item is tried on.
    def grounds(self):
        many = [(c, f) for c, f, _, m in self.d.form if len(m) >= 4 and c < 13]
        return many[::max(1, len(many) // 12)][:12]

    def tries(self, group, uses, cmds, level=30):
        """One battle per spell or item (nothing an earlier one did stops it): the members use it one after the other."""
        g, n = self.grounds(), 0
        groups = {}
        for i, mk in uses:
            groups.setdefault(i, []).append(mk)
        for at, (i, mks) in enumerate(groups.items()):
            part = [(i, mks[k % len(mks)]) for k in range(max(5, len(mks)))]
            r = random.Random(at)
            c, f = g[n % len(g)]
            body = ["php 9000", "floor 0 99999 400"]
            body += ["cmds %d %s" % (s, " ".join(str(x) for x in cmds)) for s in range(5)]
            body += [mk(i % 5) for i, (_, mk) in enumerate(part)]
            self.battle("%s:%d" % (group, i), c, f, 1800, PARTIES[n % 5],
                        self.members(r, level), body, 77 + at)
            n += 1

    def magic(self):
        uses = []
        for i in range(1, 512):
            m = self.d.magic[i]
            if m[0x10]:
                for k in kinds_of(m[0x44]):
                    uses.append((i, lambda s, i=i, k=k: self.spell(s, i, k)))
        self.tries("magic", uses, (1, 5))

    def item(self):
        for c in (2, 26, 37):
            cmd, uses = self.d.cmd[c], []
            f1e, f24 = u16(cmd, 0x1E), u16(cmd, 0x24)
            for i in range(1, 0x280):
                it = self.d.item[i]
                f = u16(it, 0x20)
                if not ((f1e & 0x100 and f & 4) or (f1e & 0x400 and f & 0x40) or (f1e & 0x800 and f & 0x80) or
                        (f1e & 0x1000 and f & 0x100)):
                    continue
                typ, b = 2, it[0x1F]
                if f24 & 0x300:
                    typ = 3 if f24 & 0x100 else 4
                    b = self.d.magic[u16(it, 0x22 if typ == 3 else 0x24) & 511][0x44]
                if f24 & 8:
                    b = cmd[0x1C]
                for k in kinds_of(b or 5):
                    n = 2 if f24 & 0x30 else 1
                    uses.append((i, lambda s, i=i, k=k, n=n, typ=typ: job(s, c, typ, [(i, k, -1, 0, 0)] * n)))
            self.tries("item%d" % c, uses, (1, c))
        # The commands that cast an item's own spell (f24 bits 8 / 9).
        for c in range(1, 50):
            cmd = self.d.cmd[c]
            if c in (2, 26, 37) or not u16(cmd, 0x1E) & 0x1D00:
                continue
            uses = [(i, lambda s, i=i: job(s, c, 4 if u16(cmd, 0x24) & 0x200 else 3 if u16(cmd, 0x24) & 0x100 else 2,
                                           [(i, 4, -1, 0, 0)]))
                    for i in range(1, 0x280) if u16(self.d.item[i], 0x20) & 0x1C4][::7]
            self.tries("item%d" % c, uses, (1, c))

    def replay(self):
        key = None
        block = []
        for line in open(os.path.join(HERE, "sweep_replays.txt")):
            line = line.rstrip("\n")
            if line.startswith("# ") and ":" in line and " " not in line[2:line.index(":")]:
                key, block = line[2:line.index(":")], []
            elif line and line[0] != "#":
                block.append(line)
                if line == "end":
                    self.out.append(("replay:" + key, block))

    def command(self):
        g = self.grounds()
        for c in range(1, 50):
            cmd = self.d.cmd[c]
            if u16(cmd, 0x1E) & 1:
                if cmd[0x20] & 1:
                    continue
                r = random.Random(c)
                ids = [i for i in range(1, 256) if self.d.magic[i][0x10]]
                two = 2 if u16(cmd, 0x24) & 0x30 else 1
                mk = lambda s: job(s, c, 1, [(i, kind_of(self.d.magic[i][0x44]), -1, 0, 0) for i in r.sample(ids, two)])
            else:
                mk = lambda s: job(s, c, 0, [(-1, kind_of(cmd[0x1C]), -1, 0, 0)])
            for t in range(2):
                cc, f = g[(c + 5 * t) % len(g)]
                r2 = random.Random(c * 2 + t)
                body = ["php 9000", "floor 0 99999 400"]
                for s in range(5):
                    body.append("cmds %d 1 %d" % (s, c))
                    body += [mk(s) if k % 3 else job(s, 1) for k in range(1, 12)]
                self.battle("command:%d.%d" % (c, t), cc, f, 3000, PARTIES[(c + t) % 5], self.members(r2, 30), body, c * 2 + t)

    def passive(self):
        g = self.grounds()
        ids = list(range(1, self.d.npassive))
        for t in range(3):
            random.Random(t).shuffle(ids)
            for n, at in enumerate(range(0, len(ids), 30)):
                part = (ids[at:at + 30] + ids[:30])[:30]
                c, f = g[(n + 4 * t) % len(g)]
                party = PARTIES[(n + t) % 5]
                r = random.Random(at + t)
                body = ["php 9000", "floor 0 99999 300"]
                for s in range(5):
                    body.append("slots %d %s" % (party[s], " ".join(str(x) for x in part[6 * s:6 * s + 6])))
                    for k in range(14):
                        body.append(job(s, 1) if k % 2 else self.spell(s, r.randrange(1, 100) if self.d.magic[1][0x10] else 1))
                self.battle("passive:%d.%d" % (t, n), c, f, 3500, party, self.members(r, 40), body, at + t + 1)

    # (Milestone 213, T150) the 8 main characters' colour sets, their side, and the official user of each other-side job beside them (the
    # same sex = the same i-mode sheet: Sarah 3, Alba 5, Diana 6 wear the women's)
    OFFICIAL = {0: 4, 1: 7, 2: 4, 3: 5, 4: 0, 5: 3, 6: 3, 7: 1}
    # (Milestone 214, T150 WEAPONS) a directed case: 7.13's ground (formation 6/191) keeps both Memorists from every turn (Roar / Cursed
    # Gaze; M213's bare battle drew 0 weapon frames too), so its weapon is never swung -- the next ground
    # (Milestone 216, T153 (a)) the 10 battles that were never won or in which a user missed a turn of its command (the party's or the monsters'
    # healing, 500,000 HP test monsters on 0/0): the next ground on which both users give every command and the battle is won
    GROUND_NEXT = {(0, 12): 8, (2, 12): 11, (2, 10): 2, (2, 14): 1, (3, 12): 1, (4, 17): 1, (5, 13): 8, (5, 17): 1, (6, 13): 7, (6, 15): 2, (7, 13): 7, (7, 17): 2}
    # ... and the spells drawn with another seed: 1.16's Ninjas fled the fight (their Ninjutsu's escape), 4.9's Dragoon fell to their own spell
    SPELLS_NEXT = {(1, 16): 1, (4, 9): 6}

    def job_commands(self, j):
        """InitMemberAbilitySlot @ 0x3e3bc8: the job's commands (+0x25..+0x2a: passives, their command group +0x16)"""
        return [self.d.pas[p][0x16] for p in self.d.jobs[j][0x25:0x2b] if p and p < len(self.d.pas) and self.d.pas[p][0x16]]

    def job_weapons(self, j, k):
        """(Milestone 214, PHASE2.md T150 WEAPONS) the k-th weapon kind job j may hold (the kinds the fewest jobs share first: the job's
        own -- the bow of the Ranger, the dark sword of the Dark Knight), its first piece, and the second hand: a second weapon when a
        passive of the job gives two (+0x22 bit 4, the Ninja), else a shield when the job's mask allows one. MenuClass::IsEquip
        @ 0x4111bc's rules: the job's mask (+0x18 -> MEMBER_STATUS +0x128, bit kind - 1) or the item's job mask (+0x5c, bit job id + 1)."""
        u32 = lambda r, o: struct.unpack_from("<I", r, o)[0]
        jr = self.d.jobs[j]
        mask, jid = u32(jr, 0x18), jr[0x1C] & 31

        def ok(i):
            it = self.d.item[i]
            jm = u32(it, 0x5C)
            return (mask >> (it[0x10] - 1)) & 1 and (not jm or (jm >> jid) & 2)  # (the job's own kinds only: no all-jobs piece)

        pieces = [i for i in range(1, 0x280) if 1 <= self.d.item[i][0x10] <= 14 and ok(i)]
        share = lambda t: sum(1 for r in self.d.jobs[1:] if (u32(r, 0x18) >> (t - 1)) & 1)
        kinds = sorted({self.d.item[i][0x10] for i in pieces}, key=lambda t: (share(t), t))
        t = kinds[k % len(kinds)]
        right = next(i for i in pieces if self.d.item[i][0x10] == t)
        two = any(struct.unpack_from("<h", self.d.pas[p], 0x22)[0] & 4 for p in jr[0x25:0x2B] if p and p < len(self.d.pas))
        if u16(self.d.item[right], 0x26) & 1:  # (two-handed: the other hand stays empty)
            return right, 0
        if two:
            return right, next((i for i in pieces if i != right and not u16(self.d.item[i], 0x26) & 1), 0)
        return right, next((i for i in range(1, 0x280) if self.d.item[i][0x10] == 16 and ok(i)), 0)

    def use(self, s, c, r):
        cmd = self.d.cmd[c]
        if u16(cmd, 0x1E) & 1:
            mask = struct.unpack_from("<I", cmd, 0x20)[0]
            ids = [i for i in range(1, 256) if self.d.magic[i][0x10] and mask >> (self.d.magic[i][0x10] & 31) & 1] or \
                [i for i in range(1, 256) if self.d.magic[i][0x10]]
            two = 2 if u16(cmd, 0x24) & 0x30 else 1
            return job(s, c, 1, [(i, kind_of(self.d.magic[i][0x44]), -1, 0, 0) for i in r.sample(ids, min(two, len(ids)))])
        return job(s, c, 0, [(-1, kind_of(cmd[0x1C]), -1, 0, 0)])

    def alljobs(self):
        g = self.grounds()
        for m in range(8):
            for j in ((10, 12, 14, 16, 18) if m < 4 else (9, 11, 13, 15, 17)):
                c, f = g[(m + j + self.GROUND_NEXT.get((m, j), 0)) % len(g)]
                o, cs = self.OFFICIAL[m], self.job_commands(j)
                # (then won: the result's EXP / JP / job levels. Milestone 216, T153 (a): the cut again every 100 steps -- a healer among the
                # monsters undid the one cut and 9 of the 40 battles ran out of steps --, the job's cap three levels up and its JP full,
                # so that every battle ends in job level ups too)
                body = ["php 9000", "floor 0 3000 900"] + ["ehp %d 1" % t for t in range(3000, 9000, 100)] + ["confirm 8"]
                body += ["jobcap %d 8" % x for x in (m, o)] + ["mword %d %d 9999" % (x, 0xEC + 2 * j) for x in (m, o)]
                right, left = self.job_weapons(j, m % 4)  # (Milestone 214, T150 WEAPONS: both users hold the same pieces)
                if os.environ.get("FFD_T150_CANARY") != "noweapon":  # (canary: bare hands, as M213's battles -> check_t150.py fails)
                    body += ["equip %d %d %d -1 -1 -1" % (x, right, left) for x in (m, o)]
                # (the pieces' battle pictures, item +0x4e / +0x50 = efcimg0_<sheet>_<palette>: tools/check_t150.py battles' weapon gate)
                self.held["alljobs:%d.%d" % (m, j)] = [[i] + list(struct.unpack_from("<hh", self.d.item[i], 0x4E)) for i in (right, left)
                                                        if i and 1 <= self.d.item[i][0x10] <= 14]
                for s in range(2):  # (the job's list as SetMemberCommandAbility @ 0x3e664c makes it: Attack, the job's, Item, Defend, Change)
                    r = random.Random(100 * m + j + 1000 * self.SPELLS_NEXT.get((m, j), 0))
                    body += ["cmds %d %s" % (s, " ".join(str(x) for x in [1] + cs + [2, 3, 4])), job(s, 1)] + [self.use(s, x, r) for _ in range(4) for x in cs] + [job(s, 1)] * 12
                self.battle("alljobs:%d.%d" % (m, j), c, f, 9000, (m, o, -1, -1, -1), [(30, j, 5, 0), (30, j, 5, 0)], body, 100 * m + j)

    # (Milestone 216, PHASE2.md T153 (d)) BTLACT +0xb4's statuses: poison, zombie (icon 181), blind, silence, mini, toad, slow petrify, berserk,
    # confuse, sleep, paralyze, Float, curse; then stone and KO, one user at a time (both at once lose the battle).
    # (mini and toad last: the picture changes at the user's next hit, SetPlayerTransform in the damage's end -- longer windows)
    STATUSES = (0x1, 0x2, 0x4, 0x8, 0x100, 0x200, 0x400, 0x800, 0x1000, 0x2000, 0x4000, 0x10, 0x20)

    STATUS_NEXT = {(2, 14), (3, 12)}  # (the other ground: on 1/75 the monsters left both users alone for whole windows)

    def jobstatus(self):
        """The 40 recoloured users beside an official user of the job, both under each status in turn (held for 260 steps, 40 free between),
        the monsters kept alive (their hits set each status's pose), at last stone and KO one after the other: tools/check_t150.py status."""
        many = [(4, 182), (1, 75)]  # (monsters that hit both users often)
        for m in range(8):
            for j in ((10, 12, 14, 16, 18) if m < 4 else (9, 11, 13, 15, 17)):
                c, f = many[(m + j // 2 + ((m, j) in self.STATUS_NEXT)) % len(many)]
                body, at = ["php 9000", "floor 0 99999 900"], 200
                right, left = self.job_weapons(j, m % 4)
                body += ["equip %d %d %d -1 -1 -1" % (x, right, left) for x in (m, self.OFFICIAL[m])]  # (the same pieces = the same swings)
                for st in self.STATUSES:
                    hold = 1000 if st & 0x30 else 260
                    body += ["status %d %d %d %x" % (at, at + hold, s, st) for s in (0, 1)]
                    at += hold + 40
                at += 300
                for s in (0, 1):
                    body.append("status %d %d %d 40" % (at, at + 700, s))
                    at += 740
                body += ["down %d 0" % at, "down %d 1" % (at + 900)]
                body += [job(s, 1) for s in (0, 1)]
                self.battle("jobstatus:%d.%d" % (m, j), c, f, at + 3400, (m, self.OFFICIAL[m], -1, -1, -1), [(30, j, 5, 0), (30, j, 5, 0)], body, 100 * m + j)

    def job_uses(self, j):
        """(Milestone 217, T154 (a)) every use of job j's commands: each skill of the command's kinds (+0x20) the party can learn (its 256
        bits), a command without a list once -- (command, type, skill, target kind), as guest_uses. FFD_T154_CANARY=nouse: the last left out."""
        out = []
        for c in self.job_commands(j):
            cmd = self.d.cmd[c]
            if u16(cmd, 0x1E) & 1:
                mask = struct.unpack_from("<I", cmd, 0x20)[0]
                out += [(c, 1, i, kind_of(self.d.magic[i][0x44])) for i in range(1, 256) if self.d.magic[i][0x10] and mask >> (self.d.magic[i][0x10] & 31) & 1]
            else:
                out.append((c, 0, -1, kind_of(cmd[0x1C])))
        return out

    def job_abilities(self, j):
        """The abilities the job's level table teaches (kind 1: +0x54 / +0x68)."""
        return [struct.unpack_from("<h", self.d.jobs[j], 0x68 + 2 * n)[0] for n in range(20) if self.d.jobs[j][0x54 + n] == 1]

    USES = 5  # (skills in one battle: five users)

    def jobskills(self):
        """(Milestone 217, PHASE2.md T154 (a) / (c)) Per other-side job its four recoloured users and an official one together: every skill of the
        job's commands carried out by each of the five (tools/check_t150.py skills), the job's learnable abilities set in their slots
        (four slots, two abilities at a time, another pair per battle), the 500,000 HP test monsters of 0/0 cut and the party kept alive."""
        for j in range(9, 19):
            ps = (4, 5, 6, 7, 0) if j % 2 else (0, 1, 2, 3, 7)
            uses, cs, ab = self.job_uses(j), self.job_commands(j), self.job_abilities(j)
            self.held["jobskills:%d" % j] = {"party": ps, "uses": uses, "abilities": ab}
            if os.environ.get("FFD_T154_CANARY") == "nouse":
                uses = uses[:-1]
            leave = [u for u in uses if u[1] == 1 and u[2] in self.LEAVE]
            uses = [u for u in uses if u not in leave]
            parts = [(uses[at:at + self.USES], 0) for at in range(0, len(uses), self.USES)]
            parts += [([u], 1 + s) for u in leave for s in range(5)]  # (it ends the fight or takes the user out: one user a battle)
            for n, (part, alone) in enumerate(parts):
                body = ["php 9000", "floor 0 99999 900"]
                for s, m in enumerate(ps):
                    body.append("cmds %d %s" % (s, " ".join(str(x) for x in [1] + cs + [2, 3, 4])))
                    body.append("slots %d %s" % (m, " ".join(str(ab[(2 * n + k) % len(ab)]) for k in range(min(2, len(ab))))))
                    # (once each; a command without a list -- Jump, Benediction -- first and again: a turn can be lost to a status)
                    todo = part * 3 if alone else [u for u in part if u[2] == -1] + part
                    if alone and s != alone - 1:
                        body += [job(s, 3, 0, [(-1, 9, -1, 0, 0)])]
                    else:
                        body += [job(s, cc, typ, [(i, k, -1, 0, 0)]) for cc, typ, i, k in todo] + [job(s, 1)]
                self.battle("jobskills:%d.%d" % (j, n), 0, 0, 600 if alone else 5000, ps, [(60, j, 19, 0)] * 5, body, 100 * j + n)

    # (Milestone 216) the 13 characters who join for a while (members 8..20: the masked one, Barbara, Freyr, Eduardo x2, D. Knight, Argy, Matoya,
    # Gawain, Jinnai x2, Sophia, The Mask) with their own level, job, equipment, commands and spells: no "member" line, nothing of theirs changed
    GUESTS = tuple(range(8, 21))
    PART = 9  # (uses in one battle)

    def guest_uses(self, m):
        """(FFD_T153_CANARY=nouse: the last one left out -> check_t150.py guests fails) Every command of the record's list (+0x412), a magic command once per spell the record knows (+0x5c) of its kinds."""
        rec, out = self.d.member[m], []
        for c in [u16(rec, 0x414 + 2 * k) for k in range(u16(rec, 0x412))]:
            cmd = self.d.cmd[c]
            if c in (2, 3, 4):
                continue
            if c == 37:  # (Throw: the first two pieces that can be thrown, +0x20 bit 6)
                items = [i for i in range(1, 0x280) if u16(self.d.item[i], 0x20) & 0x40][:2]
                out += [(c, 2, i, kind_of(self.d.item[i][0x1F] or 5)) for i in items]
            elif u16(cmd, 0x1E) & 1:
                mask = struct.unpack_from("<I", cmd, 0x20)[0]
                out += [(c, 1, i, kind_of(self.d.magic[i][0x44])) for i in range(1, 256)
                        if rec[0x5C + i // 8] >> (i % 8) & 1 and mask >> (self.d.magic[i][0x10] & 31) & 1]
            else:
                out.append((c, 0, -1, kind_of(cmd[0x1C])))
        return out

    LEAVE = (12, 16, 228)  # (Teleport, Smoke Bomb end the fight; after 16 on herself the auto mode only attacks: each the last use of its battle)

    def guests(self):
        """Every guest beside Sol: each use of guest_uses (twice: a turn can be lost to a status) against the 500,000 HP test monsters of 0/0
        (nothing ends the fight early), cut; a battle won with Attack (key guests:<m>.v: the victory, what it leaves); one battle under
        poison, sleep, Float, mini, toad, then KO (guests:<m>.s)."""
        for m in self.GUESTS:
            uses = self.guest_uses(m)
            cmds = [u16(self.d.member[m], 0x414 + 2 * k) for k in range(u16(self.d.member[m], 0x412))]
            if os.environ.get("FFD_T153_CANARY") == "nouse":
                uses = uses[:-1]
            leave = [u for u in uses if u[1] == 1 and u[2] in self.LEAVE]
            uses = [u for u in uses if u not in leave]
            parts = [uses[at:at + self.PART] for at in range(0, len(uses), self.PART)]
            while len(parts) < len(leave):
                parts.append([])
            for n, part in enumerate(parts):
                body = ["php 9000", "floor 0 99999 900", "cmds 0 %s" % " ".join(str(x) for x in cmds), "cmds 1 1 3"]
                body += [job(0, cc, typ, [(i, k, -1, 0, 0)]) for cc, typ, i, k in part * 2 + leave[n:n + 1] * 3] + [job(0, 1)]
                body += [job(1, 3, 0, [(-1, 9, -1, 0, 0)])]
                self.battle("guests:%d.%d" % (m, n), 0, 0, 7600, (m, 0, -1, -1, -1), [(-1, 0, 0, 0), (30, 2, 5, 0)], body, 300 * m + n)
            c, f = [(2, 27), (1, 75), (3, 56)][m % 3]
            body = ["php 9000", "floor 0 400 900"] + ["ehp %d 1" % t for t in range(400, 5000, 100)] + ["confirm 8", job(0, 1), job(1, 1)]
            body[2:2] = ["cmds 0 %s" % " ".join(str(x) for x in cmds), "cmds 1 1 3"]
            self.battle("guests:%d.v" % m, c, f, 5000, (m, 0, -1, -1, -1), [(-1, 0, 0, 0), (30, 2, 5, 0)], body, 300 * m + 98)
            body, at = ["php 9000", "floor 0 99999 900", "cmds 0 %s" % " ".join(str(x) for x in cmds), "cmds 1 1 3", job(0, 1), job(0, 3, 0, [(-1, 9, -1, 0, 0)]),
                         job(1, 3, 0, [(-1, 9, -1, 0, 0)])], 100  # (then both defend: a strong guest won the fight in the middle of the statuses)
            for st in (0x1, 0x800, 0x2000, 0x10, 0x20):
                hold = 1000 if st & 0x30 else 300
                body.append("status %d %d 0 %x" % (at, at + hold, st))
                at += hold + 40
            body.append("down %d 0" % (at + 300))
            self.battle("guests:%d.s" % m, 1, 75, at + 2300, (m, 0, -1, -1, -1), [(-1, 0, 0, 0), (30, 2, 5, 0)], body, 300 * m + 99)

    def weapon(self):
        g = self.grounds()
        weapons = [i for i in range(1, 0x280) if 1 <= self.d.item[i][0x10] <= 0x17]
        armour = [i for i in range(1, 0x280) if 0x18 <= self.d.item[i][0x10] < 0x40]
        for hand in range(2):
            for n, at in enumerate(range(0, len(weapons), 5)):
                part = (weapons[at:at + 5] + weapons[:5])[:5]
                c, f = g[(n + 3 * hand) % len(g)]
                party = PARTIES[(n + hand) % 5]
                r = random.Random(at + hand)
                body = ["php 9000", "floor 0 99999 300"]
                for s in range(5):
                    arm = [armour[(5 * n + s + 50 * k) % len(armour)] for k in range(3)] if armour else [-1] * 3
                    other = weapons[(at + 7 * s) % len(weapons)] if n % 2 else 0
                    w = (part[s], other) if hand == 0 else (other, part[s])
                    body.append("equip %d %d %d %d %d %d" % ((party[s],) + w + tuple(arm)))
                    body += [job(s, 1)] * 6
                self.battle("weapon:%d.%d" % (hand, n), c, f, 2200, party, self.members(r, 30), body, at + hand + 1)


# ---------------------------------------------------------------------------------------------------------------------
# The original's side (a process of its own: --check).

def check(so, obb_path, path):
    import emu_ticks as t
    from unicorn import UC_HOOK_CODE
    from unicorn.arm64_const import UC_ARM64_REG_X0, UC_ARM64_REG_X26
    setup, inputs, widgets, steps, draws = t.parse_trace(path)
    res = {"steps": 0, "bad": [], "pcs": [], "acts": [], "rands": 0}
    if not setup or not steps:
        res["bad"].append("no trace")
        return res
    o = t.Original(so, obb_path, 1)
    e = o.e
    placed = o.setup(setup)
    if [tuple(p) for p in placed] != setup["placed"]:
        res["bad"].append("formation %s" % placed)
    o.rand_want = setup.get("rand", [])
    pcs, acts = set(), set()
    e.uc.hook_add(UC_HOOK_CODE, lambda uc, a, n, _: pcs.add(uc.reg_read(UC_ARM64_REG_X26) & 0xFFFFFFFF), begin=DISPATCH,
                  end=DISPATCH)

    def act(name):
        def fn(uc, a, n, _):
            p = e.arg(1)
            acts.add((name, e.r32(p + 0x14), e.r32(p + 0x10), e.r32(p + 0x418), e.r32(p + 0x468), e.r32(p + 0x46C)))
        return fn
    for name in ("ChrActionMagicER6BTLACT", "ChrActionMagicUseER6BTLACT", "SetActionMagicAttackER6BTLACT",
                 "ChrActionStartER6BTLACT", "ChrActionAttackER6BTLACT"):
        at = [a for s, a in e.syms.items() if s.endswith(name) and "11BattleClass" in s]
        if at:
            e.uc.hook_add(UC_HOOK_CODE, act(name[:-9]), begin=at[0], end=at[0])
    o.begin(setup)
    bad = res["bad"]
    nd = ns = 0
    n = 0
    for want in steps:
        n = int(want.split()[1])
        try:
            o.poke(draws.get(("X", n)), draws.get(("K", n)))
            o.run_step(n, inputs.get(n), widgets.get(n, []))
        except Exception as ex:
            bad.append("step %d: the original stopped: %s pc %#x" % (n, ex, e.uc.reg_read(t.UC_ARM64_REG_PC)))
            break
        drawn = o.drawn(draws, n)
        got = o.state(n)
        if o.low:  # a script on a state the game does not reach (the HP cut without a hit: no attacker): the phone crashes
            res["fault"] = "step %d: the original reads through NULL: %s" % (n, ["%#x@%#x" % x[:2] for x in o.low[:3]])
            break
        if o.rand_bad:
            bad.append(o.rand_bad)
            break
        if got != want:
            g, w = got.split(), want.split()
            bad.append("step %d state: %s" % (n, "; ".join("%s | port %s" % p for p in zip(g, w) if p[0] != p[1])[:300]))
            break
        sd = o.sounds_diff(draws, n)
        if sd:
            ns += 1
            if ns == 1:
                bad.append("step %d sounds: %s" % (n, sd))
        wd = o.words_diff(draws[("A", n)]) if ("A", n) in draws else []
        if wd:
            bad.append("step %d words: %s" % (n, "; ".join(wd)[:400]))
            break
        if n in draws:
            d = o.draw_state(n)
            if d != draws[n]:
                nd += 1
                if nd == 1:
                    bad.append("step %d draw: %s" % (n, t.draw_diff(d, draws[n])[:400]))
        cg, cw = o.step_draw(n) if drawn else None, draws.get(("C", n))
        if cg != cw:
            bad.append("step %d target draw: %s | port %s" % (n, cg, cw))
            break
    # (Milestone 216, T153 (a)) the real BattleSceneEnd, then what the battle left: the records (EXP, JP, job levels), the party, the gil, the bag
    left = setup.get("left", [])
    if left and not bad and "fault" not in res:
        e.call("_ZN11BattleClass14BattleSceneEndEv", t.B)
        for tag, off, data in left:
            if os.environ.get("FFD_T153_CANARY") == "exp" and off == 0x1A180 + 0x4C4 * setup["party"][0] + 0x30:
                data = data[:8] + bytes([data[8] ^ 1]) + data[9:]  # (canary: a port that leaves the first member another EXP)
            if off == 0x21428:  # (the field's own party table: the plan's party never went through it)
                continue
            got = bytes(e.uc.mem_read(t.G + off if tag == "G" else e.r64(t.G + off), len(data)))
            d = [i for i in range(len(data)) if got[i] != data[i]]
            if d:
                bad.append("after the battle: %s+%#x: %d bytes (port/original) %s" % (tag, off, len(d), " ".join(
                    "%#x %02x/%02x" % (i, data[i], got[i]) for i in d[:8])))
        res["left"] = len(left) - 1
        start = {off: data for tag, off, data in setup.get("mem", []) if tag == "G"}
        res["gain"] = {}
        for tag, off, data in left:  # {member: [EXP, job JP, job level before / after]} of the fighters
            m, r = divmod(off - 0x1A180, 0x4C4)
            if tag == "G" and r == 0x30 and m in setup["party"] and off - 0x30 in start:
                a, j = start[off - 0x30], data[4]
                jp = lambda b, base: struct.unpack_from("<H", b, 0xEC + 2 * j - base)[0]
                res["gain"][m] = [struct.unpack_from("<I", a, 0x38)[0], struct.unpack_from("<I", data, 8)[0], jp(a, 0), jp(data, 0x30),
                                  a[0xC4 + j], data[0xC4 + j - 0x30]]
    res.update(steps=n, pcs=sorted(pcs), acts=sorted(acts), rands=o.rand_i, missing=sorted(set(o.missing)))
    if nd > 1:
        bad.append("%d draw states differ" % nd)
    return res


def run_batch(args):
    so, obb_path, ffd, out, idx, batch, keep = args
    d = os.path.join(out, "b%d" % idx)
    shutil.rmtree(d, ignore_errors=True)
    os.makedirs(os.path.join(d, "sv"))
    plan, rep = os.path.join(d, "plan.txt"), os.path.join(d, "quit.txt")
    with open(plan, "w") as f:
        for k, (_key, lines) in enumerate(batch):
            f.write("\n".join(lines).replace("@TRACE@", os.path.join(d, "%d.btl" % k)) + "\n")
    with open(rep, "w") as f:
        f.write("3 quit\n")
    env = dict(os.environ, FFD_BTL_SWEEP=plan, FFD_SAVE_DIR=os.path.abspath(os.path.join(d, "sv")), LP_NUM_THREADS="0",
               SDL_VIDEODRIVER="offscreen", ASAN_OPTIONS="detect_leaks=0")
    art = ["--imode-art"] if os.environ.get("FFD_SWEEP_ART") else []  # (Milestone 213, alljobs: drawn, each batch its own art log)
    if art:
        env.update(FFD_SWEEP_DRAW="1", FFD_ART_LOG=os.path.abspath(os.path.join(d, "art.txt")))
    log = os.path.join(d, "ffd.log")
    with open(log, "w") as f:
        rc = childproc.run([ffd, "--size", "640x384", "--windowed", "--scene", "field", "--battle", "1", "--mute",
                             "--replay", rep] + art, env=env, stdout=f, stderr=subprocess.STDOUT).returncode
    text = open(log, errors="replace").read()
    parts = re.split(r"(?m)^sweep: battle \d+/\d+$", text)[1:]
    traces = [os.path.join(d, "%d.btl" % k) for k in range(len(batch))]
    if os.environ.get("FFD_SWEEP_NOEMU"):  # (the same plan as a run checked against the original: compared with that run's files instead)
        p = subprocess.CompletedProcess([], 0, "\n".join('{"steps": 0, "bad": []}' for _ in batch), "")
    else:
        p = childproc.run([sys.executable, os.path.abspath(__file__), "--check", so, obb_path] + traces, capture_output=True, text=True)
    rows = [json.loads(x) for x in p.stdout.splitlines() if x.startswith("{")]
    res = []
    for k, (key, _lines) in enumerate(batch):
        r = rows[k] if k < len(rows) else {"steps": 0, "bad": ["the check stopped: " + p.stderr[-300:]]}
        part = parts[k] if k < len(parts) else ""
        for pat in (r"runtime error[^\n]*", r"ERROR: [^\n]*Sanitizer[^\n]*", r"unhandled[^\n]*", r"does not start[^\n]*"):
            m = re.search(pat, part)
            if m:
                r["bad"].append("port: " + m.group(0)[:200])
        if k >= len(parts):
            r["bad"].append("the port stopped (exit %d)" % rc)
        r["key"], r["refused"] = key, len(re.findall(r"REFUSED", part))
        r["ended"] = bool(re.search(r"sweep: battle .* ended", part))
        r["won"] = "battle: end (victory)" in part  # (Milestone 216: "ended" is a defeat or an escape too)
        res.append(r)
    if not keep and art:  # (alljobs: the logs and the art log stay for tools/check_t150.py; the traces of equal battles go)
        for k, r in enumerate(res):
            if not r["bad"] and os.path.exists(traces[k]):
                os.remove(traces[k])
    elif not keep and not any(r["bad"] for r in res):
        shutil.rmtree(d, ignore_errors=True)
    elif not keep:
        for k, r in enumerate(res):
            if not r["bad"]:
                os.path.exists(traces[k]) and os.remove(traces[k])
    return res


# ---------------------------------------------------------------------------------------------------------------------
# The coverage: the battle scripts' instructions (a walk of bsc.dat) and the monsters' actions against what ran.

LEN = {230: 2, 113: 5, 50: 4, 51: 1, 102: 5, 72: 2, 71: 2, 243: 1, 16: 1, 220: 2, 221: 2, 13: 1, 103: 1, 104: 2, 7: 5, 8: 12,
       10: 2, 11: 5, 112: 1, 111: 4, 29: 5, 55: 7, 100: 4, 30: 6, 81: 4, 105: 1, 114: 1, 247: 1, 2: 2, 3: 2, 4: 1, 5: 2, 6: 1,
       12: 4, 14: 1, 15: 3, 17: 1, 28: 1, 82: 1, 26: 2, 21: 3, 22: 4, 23: 2, 24: 7, 25: 2, 27: 8, 52: 3, 53: 5, 54: 7, 56: 5,
       60: 1, 61: 2, 80: 7, 83: 6, 210: 6, 240: 1, 241: 1, 242: 1, 245: 1, 246: 1, 250: 2, 251: 2, 252: 2, 253: 1, 254: 1}
LEN9 = {0: 7, 1: 13, 2: 9, 3: 5, 4: 6, 5: 5}
LEN110 = {0: 11, 1: 14, 2: 14, 3: 9, 4: 15, 5: 9}


def entries(bsc, kind, i):
    """The places the script (kind, id) starts at: types 0..3 (a word each, negative: none) and 4 / 100 (+8)."""
    base = struct.unpack_from("<I", bsc, 4 + 4 * kind)[0]
    if not 0 <= i < struct.unpack_from(">I", bsc, base)[0] // 4:
        return []
    p = base + struct.unpack_from(">I", bsc, base + 4 * i)[0]
    if p + 8 > len(bsc):
        return []
    out = [p + 8]
    for t in range(4):
        w = struct.unpack_from(">h", bsc, p + 2 * t)[0]
        if w >= 0:
            out.append(p + 2 * t + w)
    return out


def walk(bsc, starts):
    """Every instruction reachable from the places: {place: op}; the actions {(kind, id)} and the spells of op 110."""
    seen, acts, todo = {}, set(), list(starts)
    be = lambda at: struct.unpack_from(">h", bsc, at)[0]
    while todo:
        p = todo.pop()
        while 0 < p < len(bsc) - 2 and p not in seen:
            op = seen[p] = bsc[p]
            if op == 255 or op not in LEN and op not in (1, 9, 101, 110):
                break
            if op == 1:
                p = p + 1 + be(p + 1)
            elif op == 9:
                at = p + LEN9.get(bsc[p + 1], 2)
                todo.append(at + be(at))
                p = at + 2
            elif op == 101:
                n = bsc[p + 1]
                acts |= {(bsc[p + 3 + 4 * i], be(p + 4 + 4 * i)) for i in range(n)}
                p += 2 + 4 * n
            elif op == 110:
                if bsc[p + 1] == 3:
                    acts.add((1, be(p + 7)))
                p += LEN110.get(bsc[p + 1], 7)
            else:
                if op == 100:
                    acts.add((bsc[p + 1], be(p + 2)))
                p += LEN[op]
                if op in (240, 241, 242, 254):
                    break
    return seen, acts


def report(so, obb_path, out):
    import obb
    d = Data(so, obb_path)
    pack = obb.Obb(obb_path)
    bsc = pack.read("bsc.dat")
    rows = {}
    for line in open(os.path.join(out, "results.jsonl")):
        r = json.loads(line)
        rows[r["key"]] = r
    ok = [r for r in rows.values() if not r["bad"]]
    groups = {}
    for k in rows:
        groups.setdefault(re.split("[:.]", k)[0], []).append(k)
    print("battles: %d, equal %d; steps %d; Rand calls %d; %s" % (
        len(rows), len(ok), sum(r["steps"] for r in rows.values()), sum(r.get("rands", 0) for r in rows.values()),
        ", ".join("%s %d" % (g, len(v)) for g, v in sorted(groups.items()))))
    pcs = set().union(*(r.get("pcs", []) for r in rows.values()))
    acts = set(tuple(a) for r in rows.values() for a in r.get("acts", []))
    forms = {(c, f) for c, f, _, _ in d.form}
    print("formations: %d of %d" % (len([1 for c, f in forms if "form:%d/%d" % (c, f) in rows]), len(forms)))
    # The scripts: the monsters' (kind 0) of every formation, the formations' own (type 100), the commands' (kind 1).
    mons = {m for _, _, _, ms in d.form for m in ms if m >= 0}
    turn = {t for _, _, t, _ in d.form if t > 0}
    cmds = {u16(d.cmd[c], 0x28) for c in range(50)} - {0}
    total, done, left, have = 0, 0, {}, {}
    for name, kind, ids in (("monsters", 0, mons | turn), ("commands", 1, cmds)):
        code = {}
        for i in sorted(ids):
            seen, a = walk(bsc, entries(bsc, kind, i))
            code.update(seen)
            if kind == 0:
                for x in a:
                    have.setdefault(x, set()).add(i)
            miss = [p for p in seen if p not in pcs]
            if miss:
                left[(name, i)] = [(p, bsc[p]) for p in sorted(miss)]
        n = len([p for p in code if p in pcs])
        print("scripts of the %s: %d scripts, %d instructions, %d run (%.1f%%)" % (name, len(ids), len(code), n,
                                                                                100.0 * n / max(1, len(code))))
    run1 = {a[5] for a in acts if a[1] == 1 and a[0] in ("ChrActionMagic", "ChrActionMagicUse", "SetActionMagicAttack")}
    runp = {a[5] for a in acts if a[1] == 0 and a[0] == "ChrActionMagic" and a[4] == 1}
    item = {a[5] for a in acts if a[1] == 0 and a[4] == 2}
    cmd = {a[3] for a in acts if a[1] == 0 and a[0] == "ChrActionStart"}
    spells = {i for i in range(1, 512) if d.magic[i][0x10]}
    mspell = {i for k, i in have if k == 1 and 0 < i < 512}
    print("spells cast by the party: %d of %d, never: %s" % (len(runp & spells), len(spells), sorted(spells - runp)))
    print("spells the monsters' scripts name: %d, cast by a monster: %d, never: %s" % (
        len(mspell), len(mspell & run1), sorted(mspell - run1)))
    mc = {i for k, i in have if k == 0}
    run0 = {a[3] for a in acts if a[1] == 1}
    print("commands the monsters' scripts name: %d, done by a monster %d, never: %s" % (len(mc), len(mc & run0), sorted(mc - run0)))
    print("commands done by the party: %s; items used: %d" % (sorted(cmd), len(item)))
    with open(os.path.join(out, "unrun.txt"), "w") as f:
        for (name, i), v in sorted(left.items()):
            f.write("%s %d: %s\n" % (name, i, " ".join("%d:%d" % x for x in v)))
    return 0


def opt(name, default=None):
    if name in sys.argv:
        i = sys.argv.index(name)
        v = sys.argv[i + 1]
        del sys.argv[i:i + 2]
        return v
    return default


def main():
    if sys.argv[1] == "--check":
        for path in sys.argv[4:]:
            print(json.dumps(check(sys.argv[2], sys.argv[3], path)), flush=True)
        return 0
    if sys.argv[1] == "--report":
        return report(*sys.argv[2:5])
    jobs, group, only = int(opt("--jobs", "28")), opt("--group"), opt("--only")
    opt_every = opt("--every", "1")
    keep = "--keep" in sys.argv
    if keep:
        sys.argv.remove("--keep")
    fresh = "--fresh" in sys.argv  # (Milestone 216: without an earlier run's results; only a folder that is a sweep's own)
    if fresh:
        sys.argv.remove("--fresh")
    so, obb_path, ffd, out = sys.argv[1:5]
    if fresh and os.path.isfile(os.path.join(out, "results.jsonl")):
        shutil.rmtree(out)
    os.makedirs(out, exist_ok=True)
    pl = Plans(Data(so, obb_path))
    for g in ("form", "script", "magic", "item", "command", "passive", "weapon", "replay", "alljobs", "jobstatus", "guests", "jobskills"):
        if not group and g in ("alljobs", "jobstatus", "guests", "jobskills"):  # (their own runs: tools/check_t150.py battles / status / guests, blocks t150b / t153s / t153g)
            continue
        if not group or g in group.split(","):
            getattr(pl, g)()
    if any(k.startswith("guests:") for k, _ in pl.out):  # (tools/check_t150.py guests: name-free facts of the records)
        pl.held = {str(m): {"look": [u16(pl.d.member[m], 0xB6), pl.d.member[m][0xB8], pl.d.member[m][0xBB]], "uses": pl.guest_uses(m),
                            "weapons": [[i] + list(struct.unpack_from("<hh", pl.d.item[i], 0x4E)) for i in struct.unpack_from("<hh", pl.d.member[m], 0x4E)
                                        if i > 0 and 1 <= pl.d.item[i][0x10] <= 14]} for m in pl.GUESTS}
    if pl.held:
        with open(os.path.join(out, "weapons.json"), "w") as f:
            json.dump(pl.held, f)
    todo = pl.out
    every = int(opt_every)
    if every > 1:
        todo = [x for k, x in enumerate(todo) if k % every == 0 or only and x[0] in only.split(",")]
    elif only:
        todo = [x for x in todo if x[0] in only.split(",")]
    per = 6
    batches = [todo[i:i + per] for i in range(0, len(todo), per)]
    bad = n = steps = 0
    with cf.ThreadPoolExecutor(jobs) as ex, open(os.path.join(out, "results.jsonl"), "a") as f:
        args = [(so, obb_path, ffd, out, i, b, keep) for i, b in enumerate(batches)]
        for res in ex.map(run_batch, args):
            for r in res:
                n, steps = n + 1, steps + r["steps"]
                f.write(json.dumps(r) + "\n")
                if r["bad"]:
                    bad += 1
                    print("DIFF %s: %s" % (r["key"], " / ".join(r["bad"])[:420]), flush=True)
            f.flush()
    faults = [json.loads(x) for x in open(os.path.join(out, "results.jsonl")) if '"fault"' in x]
    for r in faults:
        print("FAULT %s: %s" % (r["key"], r["fault"]))
    print("battle_sweep: %d battles, %d steps, %d battles with a difference" % (n, steps, bad))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
