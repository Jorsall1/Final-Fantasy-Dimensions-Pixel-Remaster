#!/usr/bin/env python3
"""emu_btlmodel.py -- the battle models' parity (game/battle_core.cpp, Milestone 65).

Boots the original game data under unicorn (emu_core.Emu.boot: the real job table and btlanm_sp.dat at
[GameClass+0x4dea0]), then runs random cases through the original functions and the port
(tools/parity/btlmodel_cases) and compares the return value, the presentation callees in order, the whole
BTLACT (0x840 bytes, its two animators +0x650 / +0x740 included), the actor's sprite object (0x200 bytes)
and the member copy:

  1 BattleClass::SetBtlEnemyModel(BTLACT &, int, int, bool)   @ 0x39a89c
  2 BattleClass::SetBtlPlayerModel(BTLACT &)                  @ 0x39a580 (ReadBtlPlayerModel real)
  3 BattleClass::ReadBtlPlayerModel(MEMBER_STATUS, MtxAnmCtrl &, int, int, bool, bool, int) @ 0x39a6e8

Recorded callees (codes as btlmodel_cases.cpp): 1 slot image pal flag GameClass::LoadCharaImage,
2 hash slot PaletteCtrlClass::ReadResourceImageForICP (the name from the 0x388eb8 snprintf wrapper),
3 / 4 slot ResetPaletteEvent / DisposeImage, 5 anim MtxAnmCtrl::Initialize, 6 anim table word
SetAnimeData, 7 anim i tex SetImageList, 8 slot GetTexture. anim: the BTLACT offset (+0x650 / +0x740),
or 0x10000 + the object offset; table: the offset from btlanm_sp.dat; tex: 1 + the texture offset, 0 null.

Not run: 0x39a898 (GetJobData returned null: jobs + id * 0x98 with id a u8 and the job table loaded at
boot is never null), 0x39a6e4 / 0x39ab2c (__stack_chk_fail).
usage: emu_btlmodel.py <libjniproxy.so> <main.obb> <btlmodel_cases> [cases] [seed]
EMU_OPS=a,b runs only those ops; EMU_CANARY=1 runs the port's canary (must mismatch); EMU_MISSING=1.
"""
import os
import random
import struct
import subprocess
import sys
import tempfile

import emu_core
import obb as obbmod
from unicorn.arm64_const import UC_ARM64_REG_X6, UC_ARM64_REG_X7

G = emu_core.GAME
B = G + 0x44D90
MEMBER = 0x4C4
ROSTER = G + 0x1A180
ACT = 0x840
ACT0 = 0x1A8
OSIZE = 0x200
TSIZE = 0x40
NCALLS = 48
NAMES = {1: "SetBtlEnemyModel", 2: "SetBtlPlayerModel", 3: "ReadBtlPlayerModel"}
SYM = {1: "_ZN11BattleClass16SetBtlEnemyModelER6BTLACTiib", 2: "_ZN11BattleClass17SetBtlPlayerModelER6BTLACT",
       3: "_ZN11BattleClass18ReadBtlPlayerModelE13MEMBER_STATUSR10MtxAnmCtrliibbi"}
RANGES = {"SetBtlEnemyModel": (0x39A89C, 0x39AB30), "SetBtlPlayerModel": (0x39A580, 0x39A6E8),
          "ReadBtlPlayerModel": (0x39A6E8, 0x39A89C)}
WEIGHT = {1: 3, 2: 3, 3: 2}
NJOBS = 21  # job ids drawn from 0..20 (inside the boot job table)


def shash(b):
    v = 0x811C9DC5
    for ch in b:
        v = ((v ^ ch) * 0x01000193) & 0xFFFFFFFF
    return v & 0x7FFFFFFF


def s32(v):
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v >> 31 else v


def main():
    so, obb_path, cases_bin = sys.argv[1:4]
    n_cases = int(sys.argv[4]) if len(sys.argv) > 4 else 3000
    seed = int(sys.argv[5]) if len(sys.argv) > 5 else 65
    e = emu_core.Emu(so)
    if e.boot(obb_path) != 1:
        print("emu_btlmodel: LoadBootData failed")
        return 1
    ob = obbmod.Obb(obb_path)
    with tempfile.TemporaryDirectory() as td:
        boot_path, anm_path = os.path.join(td, "boot_data.dat"), os.path.join(td, "btlanm_sp.dat")
        open(boot_path, "wb").write(ob.read("boot_data.dat"))
        anm = ob.read("btlanm_sp.dat")
        open(anm_path, "wb").write(anm)
        return run(e, cases_bin, boot_path, anm_path, anm, td, n_cases, seed)


def run(e, cases_bin, boot_path, anm_path, anm, td, n_cases, seed):
    anm_addr = e.r64(G + 0x4DEA0)
    if bytes(e.uc.mem_read(anm_addr, 64)) != anm[:64]:
        print("emu_btlmodel: [GameClass+0x4dea0] is not btlanm_sp.dat")
        return 1
    slots_p = e.r64(0x45CA60)
    roster0 = [bytes(e.uc.mem_read(ROSTER + i * MEMBER, MEMBER)) for i in range(24)]
    obj_p, tex_p, mem_p = e.alloc(OSIZE), e.alloc(TSIZE), e.alloc(MEMBER + 0x40)
    print("emu_btlmodel: btlanm_sp.dat %d bytes at %#x, object %#x, texture %#x" % (len(anm), anm_addr, obj_p, tex_p))
    state = {"calls": [], "load": 0, "tex": 0, "act": 0}

    def call(*v):
        state["calls"].extend(v)

    def anim_code(p):
        d = p - state["act"]
        if 0 <= d < ACT:
            return d
        d = p - obj_p
        if 0 <= d < OSIZE:
            return 0x10000 + d
        return -2

    def h_load(emu):
        call(1, s32(emu.arg(1)), s32(emu.arg(2)), s32(emu.arg(3)), emu.arg(4) & 1)
        return state["load"]

    def h_fmt(emu):  # the 0x388eb8 snprintf wrapper (buf, size, fmt, ...)
        s = e.format_c(e.cstr(emu.arg(2)), [emu.arg(3), emu.arg(4), emu.arg(5)]).encode("latin-1")
        s = s[:emu.arg(1) - 1]
        e.uc.mem_write(emu.arg(0), s + b"\0")
        return len(s)

    def h_icp(emu):
        call(2, shash(e.cstr(emu.arg(1)).encode("latin-1")), s32(emu.arg(2)))
        return 0

    def h_tex(emu):
        call(8, s32(emu.arg(0)))
        return state["tex"]
    sy = e.syms
    e.hook(sy["_ZN9GameClass14LoadCharaImageEiiib"], h_load)
    e.hook(0x388EB8, h_fmt)
    e.hook(sy["_ZN16PaletteCtrlClass23ReadResourceImageForICPEPKci"], h_icp)
    e.hook(sy["_ZN16PaletteCtrlClass17ResetPaletteEventEi"], lambda m: (call(3, s32(m.arg(1))), 0)[1])
    e.hook(sy["_ZN16PaletteCtrlClass12DisposeImageEi"], lambda m: (call(4, s32(m.arg(1))), 0)[1])
    e.hook(sy["_ZN10MtxAnmCtrl10InitializeEv"], lambda m: (call(5, anim_code(m.arg(0))), 0)[1])
    e.hook(sy["_ZN10MtxAnmCtrl12SetAnimeDataEPci"],
           lambda m: (call(6, anim_code(m.arg(0)), s32(m.arg(1) - anm_addr), s32(m.arg(2))), 0)[1])
    e.hook(sy["_ZN10MtxAnmCtrl12SetImageListEiP10MtxTexture"],
           lambda m: (call(7, anim_code(m.arg(0)), s32(m.arg(1)), (m.arg(2) - tex_p + 1) if m.arg(2) else 0), 0)[1])
    e.hook(sy["_Z10GetTexturei"], h_tex)
    seen = set()

    def h_cov(uc, addr, size, _):
        seen.add(addr)
    for lo, hi in RANGES.values():
        e.uc.hook_add(emu_core.UC_HOOK_CODE, h_cov, begin=lo, end=hi - 1)
        e.uc.ctl_remove_cache(lo, hi)

    def w32(b, off, v):
        struct.pack_into("<I", b, off, v & 0xFFFFFFFF)

    jobs_p = e.r64(G + 0x4DDD0)

    def model_of(m, flags, b5, b6):
        """The word ReadBtlPlayerModel computes (to draw `cur` equal to it sometimes)."""
        w22 = m[0xBB]
        if flags & 0x20:
            w27, w23 = 3, 2
        elif flags & 0x10:
            w27, w23 = 0, 4
        elif m[0xB0]:
            w27, w23, w22 = m[0xB5], struct.unpack_from("<h", m, 0xB2)[0], m[0xB4]
        else:
            dflt = True
            if b6:
                lv = m[0x31]
                w23 = e.r8(jobs_p + m[0x34] * 0x98 + 0x11 + lv)
                if w23:
                    w27 = e.r8(jobs_p + m[0x34] * 0x98 + 0x14 + lv)
                    dflt = bool(flags & 0x80) and b5
            if dflt:
                w27, w23, w22 = m[0xBA], struct.unpack_from("<h", m, 0xB6)[0], m[0xB8]
        return ((w22 << 16) & 0xFFFFFF | (w27 & 0xFF) << 24 | (w23 & 0xFFFFFFFF)) & 0xFFFFFFFF

    def gen_member(rng, m):
        m = bytearray(m)
        m[0x34] = rng.randrange(NJOBS) if rng.random() < 0.9 else rng.choice((0, 1, 2))
        m[0x31] = rng.choice((0, 0, 1, 2, rng.randrange(6)))
        m[0xB0] = rng.choice((0, 0, 0, 1, rng.getrandbits(8)))
        struct.pack_into("<h", m, 0xB2, rng.choice((0, 5, 0x30, -1, rng.randrange(-0x8000, 0x8000))))
        m[0xB4] = rng.getrandbits(8)
        m[0xB5] = rng.getrandbits(8)
        struct.pack_into("<h", m, 0xB6, rng.choice((0, 1, 13, 0x40, -3, rng.randrange(-0x8000, 0x8000))))
        m[0xB8] = rng.choice((0, 1, rng.getrandbits(8)))
        m[0xBA] = rng.choice((0, 1, 2, rng.getrandbits(8)))
        m[0xBB] = rng.choice((0, 1, rng.getrandbits(8)))
        return m

    def gen(op, rng):
        act = bytearray(rng.getrandbits(8) if rng.random() < 0.3 else 0 for _ in range(ACT))
        k = rng.randrange(13)
        w32(act, 4, k if rng.random() < 0.9 else rng.choice((-1, 13, 0x7FFFFFFF, -0x80000000)))
        w32(act, 0x14, (0 if k < 5 else 1) if rng.random() < 0.85 else rng.choice((0, 1, 2, -1)))
        struct.pack_into("<Q", act, 0x648, obj_p)
        obj = bytearray(rng.getrandbits(8) if rng.random() < 0.3 else 0 for _ in range(OSIZE))
        tex = bytearray(TSIZE)
        struct.pack_into("<ii", tex, 0x38, rng.choice((0, 16, 32, 64, 100, 255, -7, rng.getrandbits(31))),
                         rng.choice((0, 24, 48, 80, 128, -1, rng.getrandbits(31))))
        slots = rng.choice((5, 5, 5, 4, 3, 1, 0, 13))
        load = rng.choice((0, 1, 1))
        texp = tex_p if rng.random() < 0.8 else 0
        g188 = rng.choice((0, rng.getrandbits(64)))
        member = None
        extra = (0, 0, 0, 0, 0, 0)
        if op == 1:
            w32(act, 0x830, rng.choice((0, 1)))
            act[0x628] = rng.choice((0, 0, 1))
            w32(act, 0x1C, rng.choice((0, 1, 2, 5, 9, rng.randrange(16), rng.randrange(1000))))
            image = rng.choice((rng.randrange(0x200), rng.randrange(0x200), 0x1FF, 0x200, 0x200 + rng.randrange(0x100),
                                rng.randrange(-5, 0), 0x7FFFFFFF, -0x80000000))
            pal = rng.choice((0, 1, 2, rng.randrange(-3, 300)))
            extra = (image, pal, rng.choice((0, 1)), 0, 0, 0)
        else:
            idx = rng.randrange(24)
            w32(act, 0x10, idx)
            w32(act, 0xB4, rng.choice((0, 0, 0x10, 0x20, 0x30, 0x80, 0x90, 0xA0, rng.getrandbits(32))))
            member = gen_member(rng, roster0[idx])
            b5, b6 = (1, 1) if op == 2 else (rng.choice((0, 1)), rng.choice((0, 1, 1)))
            flags = struct.unpack_from("<i", act, 0xB4)[0] if op == 2 or rng.random() < 0.5 else \
                rng.choice((0, 0x10, 0x20, 0x80, 0xB0, rng.getrandbits(32)))
            want = model_of(member, flags, b5, b6)
            if op == 2:
                if rng.random() < 0.3:  # the stored model already the member's
                    w32(act, 0x1C, want >> 24)
                    w32(act, 0x24, (want >> 16) & 0xFF)
                    w32(act, 0x20, want & 0xFFFF)
                    if (struct.unpack_from("<I", act, 0x24)[0] << 16 | (want >> 24) << 24 |
                            struct.unpack_from("<I", act, 0x20)[0]) & 0xFFFFFFFF != want:
                        w32(act, 0x20, want)  # (a negative s16 image: the low word carries the sign bits)
                        w32(act, 0x24, 0)
                        w32(act, 0x1C, 0)
                else:
                    for o in (0x1C, 0x20, 0x24):
                        w32(act, o, rng.choice((0, 1, rng.getrandbits(8), rng.getrandbits(32))))
            else:
                cur = want if rng.random() < 0.3 else rng.choice((0, rng.getrandbits(32)))
                anim = obj_p + 0x70 if rng.random() < 0.7 else 0  # (0: the act's +0x650, below)
                slot = rng.choice((k + 0xE, rng.randrange(-3, 40)))
                extra = (slot, s32(cur), b5, b6, s32(flags), 1 if anim else 0)
        return act, obj, tex, slots, load, texp, g188, member, extra

    keep = {int(x) for x in os.environ["EMU_OPS"].split(",")} if os.environ.get("EMU_OPS") else None
    total = sum(WEIGHT.values())
    cases = []
    cin, cout = os.path.join(td, "cases.bin"), os.path.join(td, "out.bin")
    with open(cin, "wb") as f:
        for op in sorted(WEIGHT):
            if keep and op not in keep:
                continue
            rng = random.Random(seed * 1000 + op)
            for _ in range(n_cases * WEIGHT[op] // total):
                act, obj, tex, slots, load, texp, g188, member, extra = gen(op, rng)
                k = rng.randrange(13)  # the actor's place in the BattleClass image
                act_addr = B + ACT0 + k * ACT
                mem = bytes(member) if member is not None else bytes(MEMBER)
                f.write(struct.pack("<4i", op, slots, load, k) + struct.pack("<5Q", B, act_addr, obj_p, texp, g188) +
                        struct.pack("<Q", anm_addr) + struct.pack("<6i", *extra) + bytes(act) + bytes(obj) +
                        bytes(tex) + mem)
                cases.append((op, slots, load, k, texp, g188, extra, act, obj, tex, member))
    canary = ["--canary"] if os.environ.get("EMU_CANARY") else []
    r = subprocess.run([cases_bin] + canary + [boot_path, anm_path, cin, cout], capture_output=True, text=True)
    if r.returncode:
        print("emu_btlmodel: btlmodel_cases failed (%d): %s" % (r.returncode, r.stderr.strip()[-400:]))
        return 1
    port = open(cout, "rb").read()
    rec_size = 4 * (2 + NCALLS) + ACT + OSIZE + MEMBER
    per, mism, cover = {}, 0, {}
    for i, (op, slots, load, k, texp, g188, extra, act, obj, tex, member) in enumerate(cases):
        act_addr = B + ACT0 + k * ACT
        e.uc.mem_write(act_addr, bytes(act))
        e.uc.mem_write(obj_p, bytes(obj))
        e.uc.mem_write(tex_p, bytes(tex))
        e.w32(slots_p, slots)
        e.w64(e.r64(e.r64(0x45CA58)) + 0x188, g188)  # [App]+0x188
        state.update(calls=[], load=load, tex=texp, act=act_addr)
        ret = 0
        if op == 1:
            e.call(SYM[1], B, act_addr, extra[0], extra[1], extra[2])
        elif op == 2:
            e.uc.mem_write(ROSTER + struct.unpack_from("<i", act, 0x10)[0] * MEMBER, bytes(member))
            e.call(SYM[2], B, act_addr)
        else:
            e.uc.mem_write(mem_p, bytes(member))
            slot, cur, b5, b6, flags, on_obj = extra
            anim = obj_p + 0x70 if on_obj else act_addr + 0x650
            e.uc.reg_write(UC_ARM64_REG_X6, b6)  # (emu_core.call sets x0..x5)
            e.uc.reg_write(UC_ARM64_REG_X7, flags & 0xFFFFFFFF)
            ret = s32(e.call(SYM[3], B, mem_p, anim, slot, cur, b5))
        e_act = bytes(e.uc.mem_read(act_addr, ACT))
        e_obj = bytes(e.uc.mem_read(obj_p, OSIZE))
        e_mem = bytes(e.uc.mem_read(mem_p if op == 3 else ROSTER + struct.unpack_from("<i", act, 0x10)[0] * MEMBER,
                                    MEMBER)) if op != 1 else bytes(MEMBER)
        if op == 2:
            e.uc.mem_write(ROSTER + struct.unpack_from("<i", act, 0x10)[0] * MEMBER,
                           roster0[struct.unpack_from("<i", act, 0x10)[0]])
        p = port[i * rec_size:(i + 1) * rec_size]
        p_ret, p_nc = struct.unpack_from("<ii", p, 0)
        p_calls = list(struct.unpack_from("<%di" % NCALLS, p, 8))[:min(p_nc, NCALLS)]
        o = 8 + 4 * NCALLS
        p_act, p_obj, p_mem = p[o:o + ACT], p[o + ACT:o + ACT + OSIZE], p[o + ACT + OSIZE:o + ACT + OSIZE + MEMBER]
        diffs = []
        if p_ret != ret:
            diffs.append("ret port %#x emu %#x" % (p_ret & 0xFFFFFFFF, ret & 0xFFFFFFFF))
        if p_nc != len(state["calls"]) or p_calls != state["calls"][:NCALLS]:
            diffs.append("calls port %s emu %s" % (p_calls[:24], state["calls"][:24]))
        for name, a, b in (("act", p_act, e_act), ("obj", p_obj, e_obj), ("member", p_mem, e_mem)):
            if a != b:
                diffs.append("%s bytes %s" % (name, [hex(j) for j in range(len(b)) if a[j] != b[j]][:30]))
        c = cover.setdefault(op, {})

        def cnt(key, cond=True):
            c[key] = c.get(key, 0) + (1 if cond else 0)
        calls = state["calls"]
        if op == 1:
            cnt("chara", 1 in calls[:1])
            cnt("parted", act[0x628] != 0)
            cnt("swap", extra[2])
        else:
            cnt("changed", 3 in calls)
            cnt("loaded", 6 in calls)
        t = per.setdefault(op, [0, 0])
        t[0] += 1
        if diffs:
            t[1] += 1
            mism += 1
            if mism <= 10:
                print("emu_btlmodel: MISMATCH case %d %s: %s" % (i, NAMES[op], "; ".join(diffs)))
    for op in sorted(per):
        cov = ", ".join("%s %d" % kv for kv in sorted(cover.get(op, {}).items()))
        print("emu_btlmodel: %-18s %5d cases, %d mismatches (%s)" % (NAMES[op], per[op][0], per[op][1], cov))
    for name, (lo, hi) in RANGES.items():
        n = (hi - lo) // 4
        missing = [hex(a) for a in range(lo, hi, 4) if a not in seen]
        if os.environ.get("EMU_MISSING"):
            print("emu_btlmodel: missing", name, " ".join(missing))
        print("emu_btlmodel: coverage %-18s %d / %d instructions%s" % (name, n - len(missing), n,
              (" (not run: %s)" % " ".join(missing[:12])) if missing else ""))
    print("emu_btlmodel: %d cases, %d mismatches" % (len(cases), mism))
    return 1 if mism else 0


if __name__ == "__main__":
    sys.exit(main())
