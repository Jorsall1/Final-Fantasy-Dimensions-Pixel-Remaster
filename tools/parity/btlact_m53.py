"""btlact_m53.py -- Milestone 53 case generators for emu_btlact.py (ops 105..107).

The target window:
  105 BattleClass::SelectTargetExec        @ 0x393434 (CreateTargetIDList / QuickSort / SetSelectTarget /
                                                       ChangeTargetOne_or_All real; widgets / touch panel hooks)
  106 BattleClass::SetSelectTarget(int)     @ 0x397a70
  107 BattleClass::ChangeTargetOne_or_All   @ 0x397af4

The scene is the Milestone 49 menu scene (main_state + menu_state + the windows) built by
emu_btlact; `scene` then sets the target window k + 3 (k = the menu actor's +0x478), its
widget (the windows region +0xa00, [+0x6e70]), the input bytes +0x6e78..+0x6e7a, the
choice's kind / flags (+0x7c54 / +0x7c50) and the effect list the input hooks read.
Drawn from a fifth seeded stream (rng53).
"""
import struct

from unicorn.arm64_const import UC_ARM64_REG_S0, UC_ARM64_REG_S1, UC_ARM64_REG_S2, UC_ARM64_REG_S3

OPS53 = [105] * 70 + [106] * 10 + [107] * 20
NAMES53 = {105: "SelectTargetExec", 106: "SetSelectTarget", 107: "ChangeTargetOne_or_All"}
SYM53 = {105: "_ZN11BattleClass16SelectTargetExecEv", 106: "_ZN11BattleClass15SetSelectTargetEi",
         107: "_ZN11BattleClass22ChangeTargetOne_or_AllEv"}
RANGES53 = {"SelectTargetExec": (0x393434, 0x393DEC), "SetSelectTarget": (0x397A70, 0x397AF4),
            "ChangeTargetOne_or_All": (0x397AF4, 0x397C48)}
WIDGETS = 0xA00  # the target widgets inside the windows region (6 x 0x50)
WLIST = {3: 0x880, 4: 0x900, 5: 0x980}


class Ctx:
    """What the generators need from emu_btlact (set by emu_btlact.run)."""
    rng = None
    B = 0
    ACT = 0x840
    win_base = 0


def act_off(k):
    return 0x1A8 + k * 0x840


def alive(bimg, k):
    """CreateTargetIDList's living test (0x38c088)."""
    o = act_off(k)
    sd = struct.unpack_from("<i", bimg, o + 0x14)[0]
    if sd == 1:
        return not bimg[o + 0xB4] & 0xC0
    if sd != 0:
        return True
    return not struct.unpack_from("<I", bimg, o + 0xB8)[0] & 0x20400


def ct_count(bimg, kind, flags, party_slots):
    """CreateTargetIDList(null, kind, flags, null)'s count (objects all present)."""
    kind &= 0xFFFFFFFF
    n = 0
    if kind in (0, 1):
        if flags & 1:
            n += sum(1 for k in range(min(party_slots, 13)) if bimg[act_off(k)] and alive(bimg, k))
        if flags & 2:
            n += 1
    elif kind in (4, 5):
        if flags & 4:
            n += sum(1 for k in range(5, 13) if bimg[act_off(k)] and alive(bimg, k))
        if flags & 8:
            n += 1
    elif kind in (8, 11):
        n = 1
    elif kind == 9:
        n = 1 if struct.unpack_from("<Q", bimg, 0x6E20)[0] else 0
    return min(n, 16)


def scene(c, op, bimg, wins, objs, party_slots):
    """The target window's fields on the menu scene. Returns (a3, a4, a5, efc_list)."""
    rng, B = c.rng, c.B
    mk = rng.randrange(13)
    mo = act_off(mk)
    struct.pack_into("<Q", bimg, 0x6E20, B + mo)
    k = rng.choice((0, 0, 1, 2))
    struct.pack_into("<i", bimg, mo + 0x478, k)
    kw = k + 3
    struct.pack_into("<Q", bimg, 0x6E70, c.win_base + WIDGETS)
    # the actors: presence / side / life bits the target lists read
    for j in range(13):
        o = act_off(j)
        bimg[o] = 0 if rng.random() < 0.1 else 1
        struct.pack_into("<i", bimg, o + 0x14, 0 if j < 5 else 1 if rng.random() < 0.95 else rng.choice((0, 2)))
        bimg[o + 0xB4] = rng.choice((0, 0, 0, 0x40, 0x80, 0x20))
        struct.pack_into("<I", bimg, o + 0xB8, rng.choice((0, 0, 0, 0x400, 0x20000, 4)))
        struct.pack_into("<i", bimg, o + 0x4, rng.choice((j, j, j, rng.randrange(-2, 14))))
        ob = j * 0x200
        struct.pack_into("<ffff", objs, ob + 0x28, float(rng.randrange(-20, 520)) + rng.choice((0.0, 0.5, 0.25)),
                         float(rng.randrange(0, 380)) + rng.choice((0.0, 0.75)), 0.0, 0.0)
        struct.pack_into("<ff", objs, ob + 0x64, float(rng.choice((16, 24, 32, 48, 64, 96, 7))) + rng.choice((0.0, 0.5)),
                         float(rng.choice((16, 24, 32, 48, 64, 80, 9))) + rng.choice((0.0, 0.5, -0.0)))
        if rng.random() < 0.05:
            struct.pack_into("<f", objs, ob + 0x68, -0.0)
    bimg[0x7DE8] = (bimg[0x7DE8] & ~4) | rng.choice((0, 0, 4))
    kind = rng.choice((0, 0, 1, 4, 4, 5, 8, 9, 11, 2, -1))
    flags = rng.choice((1, 3, 4, 12, 5, 15, 0, 2, 8)) | (rng.choice((0, 0, 0x10, 0x20)))
    struct.pack_into("<ii", bimg, 0x7C50, flags, kind)
    struct.pack_into("<i", bimg, 0x7C58, rng.choice((0, 1, 11, 11, 9, -1)))
    bimg[0x6E78] = rng.choice((0, 0, 1))
    bimg[0x6E79] = rng.choice((0, 1, 1))
    bimg[0x6E7A] = rng.choice((0, 1, 1))
    # the window: its count (mostly the list's), items, selection
    n = ct_count(bimg, kind, flags, party_slots)
    cnt = n if rng.random() < 0.85 else rng.choice((0, 1, 2, 5))
    cnt = min(cnt, 7)  # (lists 0x80 apart: 6 / 7 entries run into the next window's list)
    if op == 107:
        cnt = rng.choice((1, 2, 3, 4, 5))
    wb = 0x120 * kw
    lo = WLIST[kw]
    struct.pack_into("<i", wins, wb + 0xC0, cnt)
    struct.pack_into("<Q", wins, wb + 0xC8, c.win_base + lo)
    pool = list(range(13)) + [-6, -4, -2, -2, -4, -1]
    for j in range(7):
        v = rng.choice(pool) if rng.random() < 0.95 else rng.getrandbits(31)
        if op == 107 and rng.random() < 0.3:
            v = rng.choice((-2, -4))
        struct.pack_into("<i", wins, lo + 0x18 * j + 0x10, v)
    struct.pack_into("<i", wins, wb + 0xF8, rng.choice((-1, 0, 0, 1, 1, 2, 3, 4, cnt, cnt)))
    struct.pack_into("<i", wins, wb + 0xE8, rng.choice((-1, -3, 0, 1, 2, 4)))
    # the widget
    wd = WIDGETS + 0x50 * kw
    wins[wd + 0x18] = rng.choice((0, 0, 0, 1))
    struct.pack_into("<iii", wins, wd + 0x40, rng.choice((0, 0, 0, 1, 1, 2)),
                     rng.choice((-6, -5, -4, -3, -2, -1, 0, 1, 2, 3, 4, 5, 5, 6)),
                     rng.choice((0, 1, 2, 3, 4, rng.randrange(0, max(1, cnt)))))
    a3 = rng.choice((-6, -4, -2, -1, -3, -7, 0, 1, 4, 5, 12, 13, 100, rng.randrange(13)))
    a4 = rng.randrange(16)
    t8 = rng.choice((0, 10, 11, 12, 14, 16, 21, 26, 100, 13, -4))
    a5 = (t8 << 1) | rng.randrange(2)
    # the effect list: KeyTrigger, then the hit id (touch) or the drag length / vector
    key = rng.choice((0, 0, 0, 0, -1, 1))
    r = rng.random()
    if op == 105 and r < 0.25:  # a vertical drag between the entries
        bimg[0x6E78] = bimg[0x6E7A] = 0
        bimg[0x6E79] = 1
        wins[wd + 0x18] = 0
        struct.pack_into("<i", wins, wd + 0x40, 0)
        a4 |= rng.choice((8, 8, 0))
        struct.pack_into("<i", wins, wb + 0xF8, rng.choice((-1, 0, 1, 2, 4, cnt - 1, cnt)))
        key = 0
    elif op == 105 and r < 0.5:  # the touch path, past the widget
        bimg[0x6E78 + 2 * rng.randrange(2)] = 1
        wins[wd + 0x18] = 0
        struct.pack_into("<i", wins, wd + 0x40, 0)
        key = 0
    if bimg[0x6E78] | bimg[0x6E7A]:
        alive_ids = [j for j in range(13) if bimg[act_off(j)]]
        hit = rng.choice([-1, -1, 10000, 10000] + alive_ids * 2 + [rng.randrange(13)])
        if rng.random() < 0.03:  # (not a rect id the game sets: the list's id > 12 tail)
            hit = rng.choice((13, 14))
        if cnt and hit != 10000 and hit >= 0 and rng.random() < 0.5:  # the hit actor's own entry
            j = rng.randrange(cnt)
            struct.pack_into("<i", wins, lo + 0x18 * j + 0x10, hit)
            if rng.random() < 0.6:
                struct.pack_into("<i", wins, wb + 0xF8, j)
        efc = [key, hit]
    else:
        efc = [key, rng.choice((0, 40, 48, 49, 50, 100, 200, 30)),
               rng.choice((0, 30, -30, 41, -41, 50, -50, 80, -80, 200, -200, 39, 40)),
               rng.choice((0, 30, -30, 41, -41, 50, -50, 80, -80, 200, -200, 39, 40))]
    efc += [rng.choice((-1, 0, 1)) for _ in range(8)]
    return a3, a4, a5, efc


def install(e, state, B, next_v, s32a):
    """The hooks the ported functions' callees get (codes as in btlact_cases.cpp)."""
    def h_reset(emu):
        state["calls"].append(9400 + (emu.arg(0) - e.r64(B + 0x6E70)) // 0x50)
        return 0
    e.hook(e.syms["_ZN10MenuWidget16ResetSelectStateEv"], h_reset)

    def h_view(emu):
        state["calls"] += [9410 + (emu.arg(0) - e.r64(B + 0x6E50)) // 0x120, s32a(emu.arg(1))]
        return 0
    e.hook(e.syms["_ZN19JobsMenuListControl19SetViewEnableItemIDEi"], h_view)
    e.hook(e.syms["_ZN13MtxTouchPanel19StartTouchRectCheckEv"], lambda emu: (state["calls"].append(9420), 0)[1])

    def rotl(v, n):
        return ((v << n) | (v >> (32 - n))) & 0xFFFFFFFF

    def h_rect(emu):
        x, y, w, h = (e.uc.reg_read(r) & 0xFFFFFFFF for r in (UC_ARM64_REG_S0, UC_ARM64_REG_S1, UC_ARM64_REG_S2,
                                                             UC_ARM64_REG_S3))
        i = emu.arg(1) & 0xFFFFFFFF
        v = x ^ rotl(y, 7) ^ rotl(w, 13) ^ rotl(h, 19) ^ ((i * 0x9E3779B1) & 0xFFFFFFFF)
        state["calls"] += [9421, v & 0x7FFFFFFF]
        return 0
    e.hook(e.syms["_ZN13MtxTouchPanel12SetTouchRectEffffi"], h_rect)

    def h_hit(emu):
        state["calls"].append(9422)
        return next_v() & 0xFFFFFFFF
    e.hook(e.syms["_ZN13MtxTouchPanel22GetHitStartTouchRectIDEi"], h_hit)

    def h_movepos(emu):
        state["calls"].append(9423)
        dx, dy = next_v() / 2.0, next_v() / 2.0
        e.uc.reg_write(UC_ARM64_REG_S0, struct.unpack("<I", struct.pack("<f", dx))[0])
        e.uc.reg_write(UC_ARM64_REG_S1, struct.unpack("<I", struct.pack("<f", dy))[0])
        return 0
    e.hook(e.syms["_ZN13MtxTouchPanel16CalcMovePositionEi"], h_movepos)
