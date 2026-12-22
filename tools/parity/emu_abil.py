#!/usr/bin/env python3
"""emu_abil.py -- the Ability page's helpers (game/ability_slots.cpp, Milestone 88).

Boots the original game data under unicorn (emu_core.Emu.boot: the real passive / job tables), then runs random cases
through the original functions and the port (tools/parity/abil_cases), comparing the return value, the member's
MEMBER_STATUS image, the select list (GameClass+0x21528), the set-check words (+0x1856c, 0x50 bytes), the sort keys
(+0x185c0, 0x80 s64), the KeyRepeat masks asked and the dialog item's +0xac:
  1 SortMemberSelectAbilityList @ 0x3e4ec8 (GameClass::QuickSort runs for real)  2 MakeList_AbilitySetCheck @ 0x3e2294
  3 IsAbilitySetCheck @ 0x3e2478  4 IsSetMemberSlotAbility @ 0x3e5950  5 IsSetMemberSlotAbilityToUpper @ 0x3e5980
  6 ReleaseMemberSlotAbility @ 0x3e5d24  7 IsEquipChangeAbility @ 0x3e5d70  8 CheckRemoveAbilityEquipChange @ 0x3e5da8
  9 MenuClass::MenuKeySelect @ 0x403720 (GameClass::KeyRepeat hooked: scripted answers, masks logged)
  10 GameClass::SetDialogSelectSE @ 0x3f2a80 (MenuWidget::GetItem hooked: a fake item or NULL).
Each case may patch up to three bytes of the passive table (+0x10 the slot size: 17..24 for the vectorised marker
fill; +0x14 / +0x15 the group / rank; +0x22 the equip-change bits) on both sides.

Generator constraints (both sides): ability ids in the member's slots / job commands, the select list and the
arguments stay inside the 113-record passive table (the original reads whatever follows it); slots and the markers
behind them stay inside the MEMBER_STATUS image. Proven dead: SortMemberSelectAbilityList's __stack_chk_fail call
0x3e50c0 (the guard word at [x29 - 8] is written at 0x3e4ef0 and only re-read: QuickSort's frame is below it).

usage: emu_abil.py <libjniproxy.so> <main.obb> <abil_cases> [cases] [seed] [--canary]
"""
import os
import random
import struct
import subprocess
import sys
import tempfile

from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ

import emu_core
import obb as obbmod

G = emu_core.GAME
MEMBER = 0x4C4
ROSTER = G + 0x1A180
NAMES = {1: "SortMemberSelectAbilityList", 2: "MakeList_AbilitySetCheck", 3: "IsAbilitySetCheck",
         4: "IsSetMemberSlotAbility", 5: "IsSetMemberSlotAbilityToUpper", 6: "ReleaseMemberSlotAbility",
         7: "IsEquipChangeAbility", 8: "CheckRemoveAbilityEquipChange", 9: "MenuKeySelect", 10: "SetDialogSelectSE"}
MS = "ER13MEMBER_STATUS"
SYMS = {1: "_ZN9GameClass27SortMemberSelectAbilityList" + MS + "i", 2: "_ZN9GameClass24MakeList_AbilitySetCheck" + MS,
        3: "_ZN9GameClass17IsAbilitySetCheckEi", 4: "_ZN9GameClass22IsSetMemberSlotAbility" + MS + "ii",
        5: "_ZN9GameClass29IsSetMemberSlotAbilityToUpper" + MS + "ii",
        6: "_ZN9GameClass24ReleaseMemberSlotAbility" + MS + "i", 7: "_ZN9GameClass20IsEquipChangeAbilityEi",
        8: "_ZN9GameClass29CheckRemoveAbilityEquipChange" + MS + "ii", 9: "_ZN9MenuClass13MenuKeySelectEiiib",
        10: "_ZN9GameClass17SetDialogSelectSEEi"}
RANGES = {1: (0x3E4EC8, 0x3E50C4), 2: (0x3E2294, 0x3E245C), 3: (0x3E2478, 0x3E24A8), 4: (0x3E5950, 0x3E5980),
          5: (0x3E5980, 0x3E5D24), 6: (0x3E5D24, 0x3E5D70), 7: (0x3E5D70, 0x3E5DA8), 8: (0x3E5DA8, 0x3E5E34),
          9: (0x403720, 0x4037E8), 10: (0x3F2A80, 0x3F2ABC)}
DEAD = {0x3E50C0}
WIDGET, ITEM = 0x20000100, 0x20000200
RET_KIND = {1: "v", 2: "v", 3: "b", 4: "b", 5: "i", 6: "b", 7: "b", 8: "b", 9: "i", 10: "v"}


def s32(v):
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v >> 31 else v


def main():
    args = [a for a in sys.argv[1:] if a != "--canary"]
    canary = "--canary" in sys.argv
    so, obb_path, cases_bin = args[:3]
    n_cases = int(args[3]) if len(args) > 3 else 2000
    rng = random.Random(int(args[4]) if len(args) > 4 else 88)
    e = emu_core.Emu(so)
    if e.boot(obb_path) != 1:
        print("emu_abil: LoadBootData failed")
        return 1
    boot = obbmod.Obb(obb_path).read("boot_data.dat")
    npas = e.r32(G + 0x34408)
    PAS = e.r64(G + 0x34410)
    pas = bytes(e.uc.mem_read(PAS, npas * 0x30))
    size = [pas[i * 0x30 + 0x10] for i in range(npas)]
    roster0 = [bytes(e.uc.mem_read(ROSTER + i * MEMBER, MEMBER)) for i in range(24)]

    def small(lo, hi):
        return rng.randrange(lo, hi + 1)

    def pid():
        return small(1, npas - 1)

    def member(patch_size):
        m = bytearray(rng.choice(roster0))
        ncmd = rng.choice((0, 1, 2, 4, 6, small(0, 6)))
        m[0x2F4:0x2F6] = struct.pack("<h", ncmd)
        for k in range(6):
            m[0x2F6 + 2 * k:0x2F8 + 2 * k] = struct.pack("<h", rng.choice((pid(), pid(), 0, -1)) if k < ncmd else 0)
        cnt = rng.choice((0, 1, 2, 3, 4, 5, 6, 6, small(0, 12), small(16, 40)))
        m[0x302:0x304] = struct.pack("<h", cnt)
        sl = [0] * 48
        i = 0
        while i < cnt:
            r = rng.random()
            if r < 0.3:
                i += 1
                continue
            a = pid()
            n = patch_size.get(a, size[a])
            if n == 0 or i + n > cnt:
                if rng.random() < 0.2 and i + max(n, 1) <= 48:  # (a span past +0x302)
                    pass
                else:
                    i += 1
                    continue
            sl[i] = a
            for k in range(1, max(n, 1)):
                if i + k < 48:
                    sl[i + k] = -k
            i += max(n, 1)
        if rng.random() < 0.1:  # (a stray marker / id)
            sl[small(0, max(cnt, 1))] = rng.choice((-1, -2, pid()))
        for k in range(48):
            m[0x304 + 2 * k:0x306 + 2 * k] = struct.pack("<h", sl[k])
        return bytes(m), cnt, sl

    cases = []
    blob = bytearray()
    weights = [1] * 4 + [2] * 4 + [3] * 2 + [4] * 2 + [5] * 6 + [6] * 3 + [7] * 2 + [8] * 3 + [9] * 2 + [10]
    for _ in range(n_cases):
        op = rng.choice(weights)
        patches = []
        for _p in range(rng.choice((0, 0, 1, 2, 3))):
            r = rng.random()
            if r < 0.4:
                patches.append((pid(), 0x10, rng.choice((0, 1, 2, 3, small(17, 24)))))
            elif r < 0.7:
                patches.append((pid(), 0x14, rng.choice((0, 1, 2, small(0, 5)))))
            elif r < 0.85:
                patches.append((pid(), 0x15, small(0, 9)))
            else:
                patches.append((pid(), 0x22, small(0, 15)))
        psize = {p[0]: p[2] for p in patches if p[1] == 0x10}
        m, cnt, sl = member(psize)
        n = rng.choice((0, 1, 2, 5, 10, 30, small(0, 0x80), small(0, 40)))
        ids = [rng.choice((pid(), pid(), pid(), 0, -1)) if op == 2 else pid() for _ in range(n)]
        if op == 2 and n and rng.random() < 0.5:  # (the member's own job commands / set abilities in the list)
            own = [struct.unpack_from("<h", m, 0x2F6 + 2 * k)[0] for k in range(6)] + [x for x in sl if x > 0]
            own = [x for x in own if x > 0]
            for _k in range(min(n, 4)):
                if own:
                    ids[small(0, n - 1)] = rng.choice(own)
        sel = struct.pack("<i", n) + b"".join(struct.pack("<i", x) for x in ids) + bytes(4 * (0x80 - n))
        bits = bytes(rng.getrandbits(8) for _ in range(0x50))
        keys = b"".join(struct.pack("<q", rng.getrandbits(63) - (1 << 62)) for _ in range(0x80))
        a = [0, 0, 0, 0]
        slot = rng.choice((small(0, max(cnt - 1, 0)), small(0, max(cnt - 1, 0)), 0, -1, small(0, cnt)))
        if op == 1:
            a[0] = rng.choice((0, 1, 2, 3, 4, -1))
        elif op == 3:
            a[0] = rng.choice((small(-31, 640), small(1, npas), 0, 1, 32, 33, 640))
        elif op in (4, 5, 8):
            a[0], a[1] = slot, rng.choice((pid(), pid(), 0 if op != 4 else pid(), -1 if op == 8 else pid()))
            if op == 5 and rng.random() < 0.3:  # (an ability on a wide slot row)
                big = [p[0] for p in patches if p[1] == 0x10 and p[2] >= 17]
                if big:
                    a[1] = big[0]
        elif op == 6:
            heads = [i for i in range(cnt) if sl[i] != 0]
            a[0] = rng.choice(heads) if heads and rng.random() < 0.8 else slot
        elif op == 7:
            a[0] = rng.choice((pid(), pid(), 0, -1, small(-5, 0)))
        elif op == 9:
            a = [small(-2, 12), rng.choice((0, 1, 2)), rng.choice((1, 3, 5, 8, small(1, 12), 0)), rng.choice((0, 1, 2, 3))]
        elif op == 10:
            a[0] = rng.choice((0, 1, 2, small(-5, 9)))
        heads = [x for x in sl[:max(cnt, 0)] if x > 0]
        if op == 8 and heads and len(patches) < 3 and rng.random() < 0.5:  # (an equip-change ability in the span)
            patches.append((rng.choice(heads), 0x22, small(1, 7)))
        if op == 5 and len(patches) < 3 and rng.random() < 0.5 and 0 <= a[0] < 48 and sl[a[0]] > 0:
            # (the slot's own ability is wider than its markers: its put-back releases the next ones; or wide)
            old = sl[a[0]]
            patches.append((old, 0x10, rng.choice((size[old] + small(1, 3), small(17, 24), small(2, 4), 0))))
        if op == 5 and len(patches) < 2 and rng.random() < 0.3:
            # (a wide ability on a long row: its put-back fills 16+ markers, the vectorised loop; markers to the end)
            old, w, s0 = pid(), small(17, 24), small(0, 3)
            cnt2 = rng.choice((40, s0 + w, s0 + w + small(0, 3)))
            mb = bytearray(m)
            mb[0x302:0x304] = struct.pack("<h", cnt2)
            sl = [0] * 48
            sl[s0] = old
            for k in range(1, w):
                sl[s0 + k] = -k
            if rng.random() < 0.5:  # (and markers up to the row's end)
                for k in range(s0 + w, cnt2):
                    sl[k] = -(k - s0)
            for k in range(48):
                mb[0x304 + 2 * k:0x306 + 2 * k] = struct.pack("<h", sl[k])
            m = bytes(mb)
            a[0] = s0
            patches.append((old, 0x10, w))
            if rng.random() < 0.35:
                # (the slot's ability patched wider than its markers over a second one whose markers run to the
                # row's end; a one-slot id: found at the slot, the put-back releases the second one to the end)
                w0, b = small(1, 3), pid()
                sl = [0] * 48
                sl[s0] = old
                for k in range(1, w0):
                    sl[s0 + k] = -k
                sl[s0 + w0] = b
                for k in range(s0 + w0 + 1, cnt2):
                    sl[k] = -(k - s0 - w0)
                for k in range(48):
                    mb[0x304 + 2 * k:0x306 + 2 * k] = struct.pack("<h", sl[k])
                m = bytes(mb)
                idn = pid()
                while idn in (old, b):
                    idn = pid()
                patches[-1] = (old, 0x10, w0 + small(1, 4))
                patches.append((idn, 0x10, rng.choice((1, 1, small(41, 60)))))
                a[1] = idn
            elif rng.random() < 0.5:  # (an id too wide for the row: the not-found path's put-back)
                idn = pid()
                while idn == old:
                    idn = pid()
                patches.append((idn, 0x10, small(41, 60)))
                a[1] = idn
        kr = [rng.choice((0, 1, 2, 3)), rng.choice((0, 1, 3))]
        widget = [rng.choice((0, 1, 1)), rng.choice((0, 1, 1)), small(-9, 9)]
        pp = list(patches) + [(-1, 0, 0)] * (3 - len(patches))
        cases.append((op, a, kr, widget, patches, m, sel, bits, keys))
        blob += struct.pack("<5i", op, *a) + struct.pack("<2i", *kr) + struct.pack("<3i", *widget)
        for p in pp:
            blob += struct.pack("<3i", *p)
        blob += m + sel + bits + keys
    with tempfile.TemporaryDirectory() as td:
        bpath, cin, cout = os.path.join(td, "boot.dat"), os.path.join(td, "c.bin"), os.path.join(td, "o.bin")
        open(bpath, "wb").write(boot)
        open(cin, "wb").write(blob)
        r = subprocess.run([cases_bin] + (["--canary"] if canary else []) + [bpath, cin, cout], capture_output=True,
                           text=True)
        if r.returncode:
            print("emu_abil: abil_cases failed (%d): %s" % (r.returncode, r.stderr.strip()[-300:]))
            return 1
        port = open(cout, "rb").read()

    cov = set()
    lo_all = min(x[0] for x in RANGES.values())
    for lo, hi in RANGES.values():
        e.uc.hook_add(UC_HOOK_CODE, lambda uc, ad, s, _: cov.add(ad), begin=lo, end=hi - 4)
        e.uc.ctl_remove_cache(lo, hi)
    low = []
    e.uc.hook_add(UC_HOOK_MEM_READ, lambda uc, acc, ad, s, v, _: low.append(ad), begin=0, end=0xFFF)
    st = {"kr": [0, 0], "nk": 0, "masks": [0, 0], "item": 0, "items": 0}

    def h_key(m):
        k = st["nk"]
        if k < 2:
            st["masks"][k] = m.arg(1) & 0xFFFFFFFF
        st["nk"] += 1
        return st["kr"][k] if k < 2 else 0

    def h_item(m):
        st["items"] += 1
        return st["item"]
    e.hook(e.syms["_ZN9GameClass9KeyRepeatEi"], h_key)
    e.hook(e.syms["_ZN10MenuWidget7GetItemEi"], h_item)
    rec = 4 + MEMBER + 0x204 + 0x50 + 0x400 + 16
    mism = 0
    per = {}
    paths = {"to_upper_found": 0, "to_upper_none": 0, "to_upper_restore": 0, "wide_fill": 0,
             "setcheck_bits": 0, "remove_eq": 0}
    for i, (op, a, kr, widget, patches, m, sel, bits, keys) in enumerate(cases):
        saved = []
        for pid_, off, val in patches:
            ad = PAS + pid_ * 0x30 + off
            saved.append((ad, e.r8(ad)))
            e.uc.mem_write(ad, bytes([val]))
        e.uc.mem_write(ROSTER, m)
        e.uc.mem_write(G + 0x21528, sel)
        e.uc.mem_write(G + 0x1856C, bits)
        e.uc.mem_write(G + 0x185C0, keys)
        e.w64(G + 0x4DEE8, WIDGET if widget[0] else 0)
        e.w32(ITEM + 0xAC, widget[2])
        st.update(kr=list(kr), nk=0, masks=[0, 0], item=ITEM if widget[1] else 0, items=0)
        if op in (1, 2):
            e.call(SYMS[op], G, ROSTER, a[0])
            ret = 0
        elif op in (3, 7, 10):
            ret = e.call(SYMS[op], G, a[0] & 0xFFFFFFFF)
        elif op == 9:
            ret = e.call(SYMS[op], G + 0x34460, a[0] & 0xFFFFFFFF, a[1] & 0xFFFFFFFF, a[2] & 0xFFFFFFFF, a[3])
        else:
            ret = e.call(SYMS[op], G, ROSTER, a[0] & 0xFFFFFFFF, a[1] & 0xFFFFFFFF)
        k = RET_KIND[op]
        ret = 0 if k == "v" else (ret & 1 if k == "b" else s32(ret))
        for ad, b in reversed(saved):
            e.uc.mem_write(ad, bytes([b]))
        emu = struct.pack("<i", ret) + bytes(e.uc.mem_read(ROSTER, MEMBER)) + bytes(e.uc.mem_read(G + 0x21528, 0x204)) + \
            bytes(e.uc.mem_read(G + 0x1856C, 0x50)) + bytes(e.uc.mem_read(G + 0x185C0, 0x400)) + \
            struct.pack("<2i", *[s32(x) for x in st["masks"]]) + struct.pack("<ii", e.r32(ITEM + 0xAC) if widget[1] else widget[2], st["items"])
        q = port[i * rec:(i + 1) * rec]
        t = per.setdefault(op, [0, 0])
        t[0] += 1
        if op == 5:
            paths["to_upper_found" if ret >= 0 else "to_upper_none"] += 1
            paths["to_upper_restore"] += emu[4:4 + MEMBER] != m and ret is not None
        if op in (5, 6) and any(p[1] == 0x10 and p[2] >= 17 for p in patches):
            paths["wide_fill"] += 1
        if op == 2:
            paths["setcheck_bits"] += any(emu[4 + MEMBER + 0x204:4 + MEMBER + 0x254])
        if op == 8:
            paths["remove_eq"] += ret
        if q != emu:
            t[1] += 1
            mism += 1
            if mism <= 6 and not canary:
                diff = [j for j in range(rec) if q[j] != emu[j]][:10]
                print("emu_abil: MISMATCH case %d %s(%s): ret port %d emu %d; bytes %s" %
                      (i, NAMES[op], a, struct.unpack_from("<i", q)[0], ret, diff))
    if canary:
        print("emu_abil: canary: %d mismatches / %d cases" % (mism, len(cases)))
        return 0 if mism else 1
    bad = 0
    for op in sorted(per):
        lo, hi = RANGES[op]
        allins = set(range(lo, hi, 4))
        miss = sorted(allins - cov - DEAD)
        print("emu_abil: %-30s %5d cases, %d mismatches, coverage %d / %d%s" %
              (NAMES[op], per[op][0], per[op][1], len(allins & cov), len(allins),
               (", missing " + str([hex(x) for x in miss[:40]])) if miss else ""))
        bad += bool(miss)
    print("emu_abil: paths %s" % paths)
    if low:
        print("emu_abil: reads below 0x1000: %s" % [hex(x) for x in low[:4]])
    print("emu_abil: %d cases, %d mismatches" % (len(cases), mism))
    _ = lo_all
    return 1 if mism or bad or low or len(per) < len(NAMES) else 0


if __name__ == "__main__":
    sys.exit(main())
