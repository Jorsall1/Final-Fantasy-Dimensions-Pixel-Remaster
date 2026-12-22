#!/usr/bin/env python3
"""emu_ref.py -- FieldClass script reference parity (Milestone 102, the "After B6" story-path block).

Runs the original GetReferenceChara / Party / Event / Item / Battle / Etc / MapPosition / Position / Map, the event
info readers (GetCurrentEventInfoLine, GetPrev / RootEventInfoID / Line), the map position readers (ToMoveCellX / Y,
GetChipIDOfPosition, GetChipAttributeInfoOfPosition, GetFloorAttributeOfPosition), the event appear conditions
(CheckEventAppear(char*), CheckEventAppearFlag / Variable / Item / Member / Timer) and GameClass::GetMemory /
KeyRepeat / GetSaveSceneResultCode / MATH_MAX under unicorn on a generated world (MEMBER_STATUS records, charas, map
layers and chip attribute records, flags / variables, events with their info stacks, field_constant, items, the bag,
the GameClass / FieldClass words they read), and compares each op's return value and its ordered log of outside
calls (GameClass::_sprintf text; the verified callees of other modules -- GetPartyMemberID, GetPassFlags,
GetVariable, GetEventActiveState, GetItemData, ... -- are hooked and answer the same hash of their arguments on both
sides) with the port (tools/parity/ref_cases, game/field_ref.cpp).

Cases: a seeded random stream plus directed cases -- every event header's appear block of the shipped scenarios
(CheckEventAppear on the real bytes) and every GetReference operand set (kinds 4..8, 11, 14, 17) the shipped IF /
VARIABLE lines use. Coverage: every instruction of the ranges below must run. Reads below 0x1000 fail the run unless
the port reports the same unchecked read (a NULL chara the original dereferences): those ops count as "null" on both.

usage: emu_ref.py <libjniproxy.so> <ref_cases> [cases] [seed] [--canary]
Exit 1 on any mismatch (with --canary: exit 0 only when the canary port mismatches).
"""
import os
import random
import struct
import subprocess
import sys
import tempfile

from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ

import emu_core
from emu_mapchg import obb_files

G = emu_core.GAME
F = G + 0x350D0
M32 = 0xFFFFFFFF
NCHIP = 0x300
NITEM = 16
BAGB = 0x100
NBAG = 0x600
EVB = 0x40
ROSTER = 0x18 * 0x4C4

FN = {
    0: 0x380670, 1: 0x3E3B5C, 2: 0x3EC800, 3: 0x3ED944, 4: 0x3B6210, 5: 0x3B625C, 6: 0x3BBECC, 7: 0x3BAF70,
    8: 0x3B8800, 9: 0x3CF810, 10: 0x3CF878, 11: 0x3CF904, 12: 0x3CF978, 13: 0x3CFA04, 14: 0x3CDB28, 15: 0x3CE5C8,
    16: 0x3CE7DC, 17: 0x3CED34, 18: 0x3CEEC4, 19: 0x3CF0D8, 20: 0x3CF424, 21: 0x3CF57C, 22: 0x3CF588, 23: 0x3D07E8,
    24: 0x3D0BFC, 25: 0x3D0D04, 26: 0x3D0DFC, 27: 0x3D0E70, 28: 0x3D0F50,
}
NAMES = {
    0: "MATH_MAX", 1: "GetMemory", 2: "KeyRepeat", 3: "GetSaveSceneResultCode", 4: "ToMoveCellX", 5: "ToMoveCellY",
    6: "GetChipIDOfPosition", 7: "GetChipAttributeInfoOfPosition", 8: "GetFloorAttributeOfPosition",
    9: "GetCurrentEventInfoLine", 10: "GetPrevEventInfoID", 11: "GetPrevEventInfoLine", 12: "GetRootEventInfoID",
    13: "GetRootEventInfoLine", 14: "GetReferenceChara", 15: "GetReferenceParty", 16: "GetReferenceEvent",
    17: "GetReferenceItem", 18: "GetReferenceBattle", 19: "GetReferenceEtc", 20: "GetReferenceMapPosition",
    21: "GetReferencePosition", 22: "GetReferenceMap", 23: "CheckEventAppear", 24: "CheckEventAppearFlag",
    25: "CheckEventAppearVariable", 26: "CheckEventAppearItem", 27: "CheckEventAppearMember",
    28: "CheckEventAppearTimer",
}
NOTHIS = (0,)             # free functions
GAMETHIS = (1, 2, 3)      # GameClass methods
BOOLRET = (2, 23, 24, 25, 26, 27, 28)
RANGES = {
    "MATH_MAX": (0x380670, 0x38067C),
    "ToMoveCellX/Y": (0x3B6210, 0x3B62A8),
    "GetFloorAttributeOfPosition": (0x3B8800, 0x3B8914),
    "GetChipAttributeInfoOfPosition": (0x3BAF70, 0x3BAFFC),
    "GetChipIDOfPosition": (0x3BBECC, 0x3BBF48),
    "GetReferenceChara": (0x3CDB28, 0x3CE5C8),
    "GetReferenceParty": (0x3CE5C8, 0x3CE7DC),
    "GetReferenceEvent": (0x3CE7DC, 0x3CED34),
    "GetReferenceItem": (0x3CED34, 0x3CEEC4),
    "GetReferenceBattle": (0x3CEEC4, 0x3CF0C8),
    "GetReferenceEtc": (0x3CF0D8, 0x3CF424),
    "GetReferenceMapPosition": (0x3CF424, 0x3CF524),
    "GetReferencePosition": (0x3CF57C, 0x3CF588),
    "GetReferenceMap": (0x3CF588, 0x3CF764),
    "Get*EventInfo*": (0x3CF810, 0x3CFA78),
    "CheckEventAppear": (0x3D07E8, 0x3D0BFC),
    "CheckEventAppearFlag..Timer": (0x3D0BFC, 0x3D0FE4),
    "GetMemory": (0x3E3B5C, 0x3E3B70),
    "KeyRepeat": (0x3EC800, 0x3EC818),
    "GetSaveSceneResultCode": (0x3ED944, 0x3ED954),
}
# Proven dead (not "not reached"): GetFloorAttributeOfPosition's second y < 0 tests at 0x3b8880 / 0x3b890c only run on
# paths that already passed `tbnz w3, #31` at 0x3b8828 (y >= 0), so their fall-through branches never run.
DEAD = {0x3B8884, 0x3B8910}
# Hooked callees (id: symbol, argument registers from x1, kind).
CALLEES = [
    (1, "_ZN9GameClass11GetMemberNoEi", 1), (2, "_ZN9GameClass14IsAbilityLearnEii", 2),
    (3, "_ZN9GameClass16GetPartyMemberIDEi", 1), (4, "_ZN9GameClass19GetControlMemberPosEv", 0),
    (5, "_ZN9GameClass12GetMemberNumEv", 0), (6, "_ZN9GameClass8GetMoneyEv", 0),
    (7, "_ZN9GameClass10IsLearnJobEi", 1), (8, "_ZN9GameClass18IsLearnMagicGlobalEi", 1),
    (9, "_ZN9GameClass8KeyStateEi", 1), (10, "_ZN9GameClass10KeyTriggerEi", 1),
    (11, "_ZN10FieldClass11GetVariableEii", 2), (12, "_ZN10FieldClass19GetEventActiveStateEi", 1),
    (13, "_ZN10FieldClass12GetPassFlagsEPiiiii", 5), (14, "_ZN10FieldClass28GetAppearEventDataOfPositionEiii", 3),
    (15, "_ZN10FieldClass20GetSceneEffectActiveEv", 0), (16, "_ZN9GameClass11GetItemDataEi", 1),
]


def s32(v):
    return ((v + 2**31) % 2**32) - 2**31


def hv(seed, cid, args):
    h = (seed ^ (cid * 0x9E3779B1)) & M32
    for a in args:
        h = ((h * 1000003) & M32) ^ (a & M32)
    h ^= h >> 13
    h = (h * 0x5BD1E995) & M32
    h ^= h >> 15
    return h


def callee_value(seed, cid, args, nev):
    v = hv(seed, cid, args)
    if cid == 1:
        return v % 10 - 1
    if cid in (2, 7, 8, 9, 10):
        return v & 1
    if cid == 3:
        return v % 26 - 2
    if cid == 4:
        return v % 6
    if cid == 5:
        return v % 9
    if cid == 6:
        return v % 100000
    if cid == 11:
        return s32(v) if v & 0x100 else v % 21 - 10
    if cid == 12:
        return v % 5
    if cid == 13:
        return s32(v)
    if cid == 14:
        return v % (nev + 1)  # 0 = NULL, else event data k - 1
    if cid == 15:
        return v & 0x7F
    raise ValueError(cid)


# ---------------------------------------------------------------------------------------------------------------
# Shipped data

def shipped(obb):
    """(event headers, GetReference operand sets) of every map of every scenario."""
    heads, refs = set(), set()
    if not os.path.exists(obb):
        return [], []
    files = obb_files(obb)
    for s in range(16):
        h = files.get("mpkh%d.dat" % s)
        if h is None:
            continue
        sz1, sz2, sz3, ng = h[4], h[5], h[6], h[7]
        p = 8
        for g in range(ng):
            n = int.from_bytes(h[p:p + sz1], "big")
            p += sz1
            off = 0
            data = files.get("mpk%d_%d.dat" % (s, g), b"")
            for _ in range(n):
                p += sz2
                size = int.from_bytes(h[p:p + sz3], "big")
                p += sz3
                blob = data[off:off + size]
                off += size
                if len(blob) < 8:
                    continue
                q = int.from_bytes(blob[0:4], "big") + 4
                cnt = blob[q]
                q += 1
                for _e in range(cnt):
                    heads.add(bytes(blob[q:q + 0x3F]))
                    nl = int.from_bytes(blob[q + 0x3F:q + 0x41], "big")
                    q += 0x41
                    for _l in range(nl):
                        ln = blob[q]
                        line = bytes(blob[q + 1:q + 1 + ln])
                        q += 1 + ln
                        for r in line_refs(line):
                            refs.add(r)
    return sorted(heads), sorted(refs)


def w16(l, o):
    return s32(int.from_bytes(l[o:o + 2], "big", signed=True))


def w32(l, o):
    return s32(int.from_bytes(l[o:o + 4], "big"))


def line_refs(l):
    """(kind, a, b, c, mask bits a / b / c) of the IF (0x3d) / VARIABLE (0x03) operands with an outside kind."""
    out = []
    if not l:
        return out
    if l[0] == 0x3D and len(l) >= 0x1A:
        m = l[1]
        out.append((l[3], w16(l, 4), w16(l, 6), w32(l, 8), m & 7))
        out.append((l[0xD], w16(l, 0xE), w16(l, 0x10), w32(l, 0x12), (m >> 3) & 7))
    elif l[0] == 0x03 and len(l) >= 0x11:
        m = l[2]
        out.append((l[1], w16(l, 9), w16(l, 0xB), w32(l, 0xD), (m >> 3) & 7))
    return [r for r in out if r[0] in (4, 5, 6, 7, 8, 11, 14, 17)]


KIND_OP = {4: 14, 5: 15, 6: 16, 7: 17, 8: 18, 11: 19, 14: 20, 17: 22}

# ---------------------------------------------------------------------------------------------------------------
# Generation


def flag_off_ok(t, idx, grp):
    w = (idx + 31 if idx < 0 else idx) >> 5
    base = {0: 0xE478, 1: 0xE494 + 64 * grp, 2: 0xE488, 3: 0xE614 + 64 * grp, 4: 0xE794 + 4 * grp}.get(t)
    if base is None:
        return True
    off = base + 4 * w
    return 0xE464 <= off and off + 4 <= 0xF2CC


def gen_appear(rng, grp, ids):
    b = bytearray(32)
    p = 0
    for k, size in enumerate((4, 4, 8, 2, 2, 5)):
        on = rng.random() < 0.55
        b[p] = rng.choice((1, 1, 2, 255)) if on else 0
        body = bytearray(size)
        if k < 2:
            while True:
                t = rng.choice((0, 1, 2, 3, 4, 5, 5, 6, 9)) if rng.random() < 0.97 else rng.randrange(256)
                idx = rng.randrange(-40, 520)
                if flag_off_ok(t, idx, grp):
                    break
            body[0] = t
            body[1:3] = struct.pack(">h", idx)
            body[3] = rng.choice((0, 1, 2))
        elif k == 2:
            body[0] = rng.randrange(0, 6)
            body[1:3] = struct.pack(">h", rng.randrange(-5, 200))
            body[3:7] = struct.pack(">i", rng.choice((0, 1, -1, 5, rng.randrange(-12, 12), s32(rng.getrandbits(32)))))
            body[7] = rng.choice((0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 12)) if rng.random() < 0.95 else rng.randrange(256)
        elif k == 3:
            body[0:2] = struct.pack(">h", rng.choice((rng.randrange(0, 40), rng.randrange(-BAGB, NBAG - BAGB))))
        elif k == 4:
            body[0:2] = struct.pack(">h", rng.choice((rng.randrange(-2, 25), 0)))
        else:
            body[0:4] = struct.pack(">i", rng.choice((rng.randrange(-40, 200), s32(rng.getrandbits(32)))))
            body[4] = rng.choice((0, 1, 2, 3, 4, 5, 6, 7))
        b[p + 1:p + 1 + size] = body
        p += 1 + size
    return bytes(b[:31])


def gen_event(rng, eid, grp, ids):
    d = bytearray(rng.getrandbits(8) for _ in range(EVB))
    d[0:2] = struct.pack(">h", eid)
    d[7] = rng.choice((0, 0, 1, 2))
    d[8] = rng.randrange(0, 8)
    d[9:9 + 31] = gen_appear(rng, grp, ids)
    return bytes(d)


def gen_world(rng):
    w = rng.choice((0, 1, 8, 20, rng.randrange(1, 40)))
    h = rng.choice((0, 1, 8, 15, rng.randrange(1, 40)))
    nl = rng.choice((0, 1, 2, 3, 4))
    c = dict(seed=rng.getrandbits(32), w=w, h=h)
    roster = bytearray(rng.getrandbits(8) for _ in range(ROSTER))
    for m in range(0x18):
        roster[m * 0x4C4 + 0x34] = rng.choice((rng.randrange(0, 24), rng.randrange(0, 40)))
    c["roster"] = bytes(roster)
    nev_map = rng.choice((0, 1, 3, 8, 12))
    nev_com = rng.choice((0, 1, 4, 8))
    n = nev_map + nev_com
    ids = rng.sample(range(1, 90), n)
    player_id = rng.choice((0, 1, 2, 5, rng.randrange(0, 256)))
    if ids and rng.random() < 0.15:
        player_id = ids[0]
    c["fconst"] = bytearray(rng.getrandbits(8) for _ in range(0x100))
    c["fconst"][0xB] = player_id & 0xFF
    c["fconst"] = bytes(c["fconst"])
    charas = []
    ids_c = list(ids) + [player_id] * 2
    for k in range(64):
        wds = [s32(rng.getrandbits(32)) if rng.random() < 0.3 else rng.randrange(-5, 50) for _ in range(50)]
        wds[0] = rng.choice(ids_c) if rng.random() < 0.5 else rng.choice((-1, -1, rng.randrange(0, 300)))
        wds[1] = rng.randrange(0, 64)  # +4 image info index (GetCharaImageInfo is unchecked)
        wds[2] = rng.randrange(-1, 5)    # +8 layer
        wds[3] = rng.randrange(-2, max(2, w + 2))
        wds[4] = rng.randrange(-2, max(2, h + 2))
        wds[0x60 // 4] = rng.randrange(-1, 5)
        charas.append(wds)
    if rng.random() < 0.8:  # the player's chara exists
        charas[rng.randrange(64)][0] = player_id
    c["charas"] = charas
    c["player"] = rng.randrange(64)
    c["img"] = [[rng.randrange(-1, 300), rng.randrange(0, 50), rng.randrange(0, 4)] for _ in range(64)]
    c["dc10"] = rng.randrange(0, 2000)
    c["dc30"] = rng.choice((0, 1, 2))
    c["dc31"] = rng.choice((0, 1, 2))
    layers = []
    for _ in range(nl):
        lay = dict(hc=rng.choice((0, 1, 1)), ha=rng.choice((0, 1)), lx=rng.choice((0, 1)), ly=rng.choice((0, 1)))
        lay["chips"] = [rng.choice((0, rng.randrange(0, NCHIP))) for _ in range(w * h)]
        lay["attr"] = [rng.randrange(0, 19) for _ in range(w * h)]
        layers.append(lay)
    c["layers"] = layers
    c["chiprec"] = bytes(rng.getrandbits(8) for _ in range(NCHIP * 0x28))
    vars_ = bytearray(rng.getrandbits(8) for _ in range(0xF2CC - 0xE464))
    grp = rng.randrange(0, 6)
    vars_[0xE474 - 0xE464:0xE474 - 0xE464 + 4] = struct.pack("<i", grp)
    c["vars"] = bytes(vars_)
    c["grp"] = grp
    c["sys"] = s32(rng.getrandbits(32))
    c["chapter"] = rng.randrange(0, 16)
    c["nmap"], c["ncom"] = nev_map, nev_com
    c["events"] = [gen_event(rng, rng.randrange(1, 90), grp, ids)] + [gen_event(rng, ids[i], grp, ids) for i in range(n)]
    counts = [rng.randrange(0, 11) for _ in range(n)]
    owner = rng.randrange(0, n) if n else 0
    script = rng.choice((-1, rng.randrange(0, n))) if n else -1
    if n:
        counts[owner] = rng.randrange(0, 10)
    c["counts"] = counts
    c["stacks"] = [[[rng.randrange(0, 2), rng.randrange(0, max(n, 1)), rng.randrange(0, 2), rng.randrange(0, 6),
                     rng.randrange(0, 2), rng.randrange(0, max(n, 1)), rng.randrange(-1, 60)] for _ in range(10)]
                   for _ in range(n)]
    c["script"], c["owner"] = script, owner
    c["items"] = bytes(rng.getrandbits(8) for _ in range(NITEM * 0x60))
    c["bagslot"] = [rng.choice((-1, -1, rng.randrange(0, 100))) for _ in range(NBAG)]
    c["bagcount"] = [rng.choice((0, 1, 5, 99, -1, rng.randrange(-3, 100))) for _ in range(NBAG)]
    c["dungeon"] = [s32(rng.getrandbits(32)) for _ in range(4)]
    c["memory"] = [rng.randrange(0, 256) for _ in range(16)]
    c["battle"] = rng.choice((0, 0x200, 0x400, 0x600, s32(rng.getrandbits(32))))
    c["play"] = rng.choice((0, 1, 899, 54000 * 3 + 917, rng.randrange(0, 2**40), -rng.randrange(0, 2**40)))
    c["repeat"] = s32(rng.getrandbits(32))
    c["save"] = rng.randrange(-2, 5)
    ne = rng.choice((0, 1, 3, 8, 9, 12, 17, -1))
    c["mapw"] = [s32(rng.getrandbits(32)) if rng.random() < 0.3 else rng.randrange(0, 300) for _ in range(12)]
    c["mapw"][0] = ne
    c["dc58"], c["dc5c"] = rng.randrange(0, 100), rng.randrange(0, 100)
    c["enc"] = [rng.randrange(0, 100) if rng.random() < 0.8 else s32(rng.getrandbits(32)) for _ in range(max(ne, 0) * 6)]
    c["timer"] = rng.choice((0, 15, 899, 900, rng.randrange(-100, 5000), s32(rng.getrandbits(32))))
    c["b40"] = rng.choice((0, 1, 1, 2))
    c["b44"] = rng.choice((0, 0x10000, 0x1ABCD, s32(rng.getrandbits(32))))
    c["ids"] = ids
    c["player_id"] = player_id
    return c


def gen_ops(rng, c, nops):
    ops = []
    n = c["nmap"] + c["ncom"]
    ids = c["ids"] or [rng.randrange(1, 90)]
    w, h = c["w"], c["h"]
    small = lambda: rng.choice((0, 1, 2, -1, rng.randrange(-5, 30)))

    def add(op, a=(), blob=b""):
        a = list(a) + [0] * (6 - len(a))
        ops.append((op, a, bytes(blob).ljust(EVB, b"\0")))

    def pos():
        return (rng.randrange(-1, 5), rng.randrange(-2, max(2, w + 2)), rng.randrange(-2, max(2, h + 2)))

    for _ in range(nops):
        op = rng.randrange(0, 29)
        while n == 0 and 9 <= op <= 13:
            op = rng.randrange(0, 29)
        if op == 0:
            add(op, [s32(rng.getrandbits(32)), rng.choice((0, -1, 1, s32(rng.getrandbits(32))))])
        elif op == 1:
            add(op, [rng.randrange(0, 16)])
        elif op == 2:
            add(op, [rng.choice((1, 0x20004, 0x100020, s32(rng.getrandbits(32))))])
        elif op == 3:
            add(op)
        elif op in (4, 5):
            add(op, [rng.randrange(-1, 5), rng.randrange(-3, 45), rng.choice((0, 1, -1, rng.randrange(-50, 50)))])
        elif op in (6, 7, 8):
            add(op, list(pos()))
        elif 9 <= op <= 13:
            add(op, [rng.choice((c["script"], rng.randrange(0, n))) if n else -1])
        elif op == 14:
            t = rng.randrange(-1, 9)
            idx = rng.randrange(-20, 120) if t == 3 else rng.randrange(-2, 19)
            add(op, [rng.choice((rng.randrange(0, 24), rng.randrange(-2, 30))), t, idx])
        elif op == 15:
            t = rng.randrange(-1, 9)
            add(op, [small(), t, rng.randrange(0, 16) if t == 7 else rng.randrange(-1, 9)])
        elif op == 16:
            tgt = rng.choice((rng.choice(ids), rng.choice(ids), c["player_id"], rng.randrange(0, 100)))
            t, idx = rng.choice((0, 0, 1, 1, 2, 3, 4, rng.randrange(-1, 6))), rng.randrange(-1, 25)
            if t == 0 and idx in (3, 5, 6, 7, 8) and tgt not in c["ids"]:
                tgt = c["player_id"]  # an unknown ID reads [+0xf420][-1] (outside the counts) in the original
            add(op, [tgt, t, idx])
        elif op == 17:
            add(op, [rng.choice((rng.randrange(0, 40), rng.randrange(-BAGB, NBAG - BAGB))), rng.randrange(-1, 8),
                     rng.randrange(-1, 11)])
        elif op == 18:
            add(op, [small(), rng.randrange(-1, 5), rng.randrange(-1, 5)])
        elif op == 19:
            add(op, [small(), rng.randrange(-1, 6), rng.randrange(-1, 12)])
        elif op == 20:
            l, x, y = pos()
            idx = ((l & 15) << 20) | ((y & 0xFF) << 8) | (x & 0xFF)
            if rng.random() < 0.1:
                idx = s32(rng.getrandbits(32))
            add(op, [small(), rng.randrange(-1, 8), idx])
        elif op == 21:
            add(op, [small(), small(), small()])
        elif op == 22:
            add(op, [small(), rng.randrange(-1, 3), rng.randrange(-1, 14)])
        elif op == 23:
            src = rng.choice(c["events"])
            add(op, blob=src if rng.random() < 0.5 else gen_event(rng, 1, c["grp"], ids))
        elif op == 24:
            while True:
                t = rng.choice((0, 1, 2, 3, 4, 5, 6, 200))
                idx = rng.randrange(-40, 520)
                if flag_off_ok(t, idx, c["grp"]):
                    break
            add(op, [t, idx, rng.choice((0, 1, 2))])
        elif op == 25:
            add(op, [rng.randrange(0, 6), rng.randrange(-2, 100), rng.choice((0, 1, -1, rng.randrange(-12, 12))),
                     rng.choice((0, 1, 2, 3, 4, 5, 6, 7, 8, 9, -1, 300))])
        elif op == 26:
            add(op, [rng.choice((rng.randrange(0, 40), rng.randrange(-BAGB, NBAG - BAGB)))])
        elif op == 27:
            add(op, [rng.choice((0, rng.randrange(-2, 25)))])
        else:
            add(op, [c["timer"] + rng.randrange(-20, 20), rng.randrange(-1, 8)])
    return ops


def gen_cases(n, seed, obb):
    rng = random.Random(seed)
    heads, refs = shipped(obb)
    cases = []
    # Directed: every shipped appear block, then every shipped reference operand set (50 per world).
    for i in range(0, len(heads), 40):
        c = gen_world(rng)
        c["ops"] = [(23, [0] * 6, hd.ljust(EVB, b"\0")) for hd in heads[i:i + 40]]
        c["real"] = True
        cases.append(c)
    for i in range(0, len(refs), 40):
        c = gen_world(rng)
        ops = []
        for (kind, a, b, cc, m) in refs[i:i + 40]:
            a = rng.randrange(0, 24) if m & 1 else a
            b = rng.randrange(0, 8) if m & 2 else b
            cc = rng.randrange(0, 12) if m & 4 else cc
            if kind == 6 and c["ids"] and (rng.random() < 0.5 or (b == 0 and cc in (3, 5, 6, 7, 8))):
                a = rng.choice(c["ids"])
            elif kind == 6 and b == 0 and cc in (3, 5, 6, 7, 8) and a not in c["ids"]:
                a = c["player_id"]
            ops.append((KIND_OP[kind], [a, b, cc, 0, 0, 0], b"\0" * EVB))
        c["ops"] = ops
        c["real"] = True
        cases.append(c)
    # Directed sweeps (rare paths, outside the random stream): every GetReferenceChara type / index with a valid and
    # an invalid member; CheckEventAppear's variable slot with every operator and value 0 over many variables (the
    # hashed GetVariable answers 0 for some, so `|` and `&` fail too).
    c = gen_world(rng)
    c["ops"] = [(14, [tg, t, i, 0, 0, 0], b"\0" * EVB) for t in range(-1, 9) for i in range(-1, 18)
                for tg in (0, 7, 0x18, -1)]
    cases.append(c)
    c = gen_world(rng)
    ops = []
    for opv in range(10):
        for vi in range(24):
            d = bytearray(EVB)
            d[9 + 10] = 1  # slot 2 on (slots 0 / 1 off)
            d[9 + 11] = vi % 5
            d[9 + 12:9 + 14] = struct.pack(">h", vi)
            d[9 + 14:9 + 18] = struct.pack(">i", 0)
            d[9 + 18] = opv
            ops.append((23, [0] * 6, bytes(d)))
    c["ops"] = ops
    cases.append(c)
    for _ in range(n):
        c = gen_world(rng)
        c["ops"] = gen_ops(rng, c, rng.randrange(10, 40))
        cases.append(c)
    return cases, len(heads), len(refs)


def pack_case(c):
    b = bytearray(struct.pack("<I", c["seed"]))
    b += c["roster"]
    for wds in c["charas"]:
        b += struct.pack("<50i", *[s32(v) for v in wds])
    b += struct.pack("<i", c["player"])
    for im in c["img"]:
        b += struct.pack("<3i", *im)
    b += struct.pack("<3i", c["dc10"], c["dc30"], c["dc31"])
    b += struct.pack("<3i", c["w"], c["h"], len(c["layers"]))
    for lay in c["layers"]:
        b += struct.pack("<4i", lay["hc"], lay["ha"], lay["lx"], lay["ly"])
        b += struct.pack("<%dH" % len(lay["chips"]), *lay["chips"])
        b += bytes(lay["attr"])
    b += c["chiprec"]
    b += c["vars"]
    b += struct.pack("<2i", c["sys"], c["chapter"])
    b += struct.pack("<2i", c["nmap"], c["ncom"])
    for d in c["events"]:
        b += d
    b += struct.pack("<%di" % len(c["counts"]), *c["counts"])
    for st in c["stacks"]:
        for inf in st:
            b += struct.pack("<7i", *inf)
    b += struct.pack("<2i", c["script"], c["owner"])
    b += c["fconst"] + c["items"]
    b += struct.pack("<%di" % NBAG, *c["bagslot"]) + struct.pack("<%di" % NBAG, *c["bagcount"])
    b += struct.pack("<4i", *c["dungeon"]) + struct.pack("<16i", *c["memory"])
    b += struct.pack("<i", s32(c["battle"])) + struct.pack("<q", c["play"])
    b += struct.pack("<2i", c["repeat"], c["save"])
    b += struct.pack("<12i", *c["mapw"]) + struct.pack("<2i", c["dc58"], c["dc5c"])
    b += struct.pack("<i", len(c["enc"]) // 6) + struct.pack("<%di" % len(c["enc"]), *c["enc"])
    b += struct.pack("<3i", c["timer"], c["b40"], s32(c["b44"]))
    b += struct.pack("<i", len(c["ops"]))
    for op, a, blob in c["ops"]:
        b += struct.pack("<7i", op, *[s32(v) for v in a]) + blob
    return bytes(b)


# ---------------------------------------------------------------------------------------------------------------
# Emulator side

class World:
    """Fixed emulator buffers, rewritten per case."""

    def __init__(self, e):
        self.e = e
        self.layers = e.alloc(4 * 0x28)
        self.chips = [e.alloc(40 * 40 * 2 + 16) for _ in range(4)]
        self.attr = [e.alloc(40 * 40 + 16) for _ in range(4)]
        self.pages = e.alloc(8 * 3)
        self.recs = e.alloc(NCHIP * 0x28)
        self.evptr = e.alloc(8 * 32)
        self.evdata = e.alloc(EVB * 32)
        self.stackptrs = e.alloc(8 * 32)
        self.infoptrs = e.alloc(8 * 10 * 32)
        self.infos = e.alloc(28 * 10 * 32)
        self.counts = e.alloc(4 * 32)
        self.fconst = e.alloc(0x100)
        self.items = e.alloc(NITEM * 0x60)
        self.bagslot = e.alloc(4 * NBAG)
        self.bagcount = e.alloc(4 * NBAG)
        self.enc = e.alloc(4 * 6 * 20)
        self.button = e.alloc(0x50)
        self.blob = e.alloc(0x80)
        for p in range(3):
            pg = e.alloc(8 * 256)
            e.w64(self.pages + 8 * p, pg)
            for i in range(256):
                e.w64(pg + 8 * i, self.recs + 0x28 * (p * 256 + i))
        self.rec_chip = {self.recs + 0x28 * k: k for k in range(NCHIP)}

    def load(self, c):
        e = self.e
        mw = e.uc.mem_write
        mw(G + 0x1A180, c["roster"])
        mw(F + 0xC68, b"".join(struct.pack("<50i", *[s32(v) for v in wds]) for wds in c["charas"]))
        e.w64(F + 0x9A68, F + 0xC68 + 0xC8 * c["player"])
        mw(F + 0x9A78, b"".join(struct.pack("<3i", *im) for im in c["img"]))
        e.w32(F + 0xDC10, c["dc10"])
        mw(F + 0xDC30, bytes([c["dc30"], c["dc31"]]))
        w, h = c["w"], c["h"]
        e.w32(F + 0xDC18, w)
        e.w32(F + 0xDC1C, h)
        e.w32(F + 0xDC38, len(c["layers"]))
        e.w64(F + 0xDC40, self.layers)
        mw(self.layers, bytes(4 * 0x28))
        for i, lay in enumerate(c["layers"]):
            base = self.layers + 0x28 * i
            mw(base, bytes([lay["hc"], 0, lay["ha"], lay["lx"], lay["ly"]]))
            e.w64(base + 0x10, self.chips[i])
            e.w64(base + 0x20, self.attr[i])
            mw(self.chips[i], struct.pack("<%dH" % len(lay["chips"]), *lay["chips"]))
            mw(self.attr[i], bytes(lay["attr"]))
        e.w64(F + 0xDAF0, self.pages)
        mw(self.recs, c["chiprec"])
        mw(F + 0xE464, c["vars"])
        e.w32(G + 0x1A174, c["sys"])
        e.w32(G + 0x19FE0, c["chapter"])
        n = c["nmap"] + c["ncom"]
        e.w32(F + 0xF3D8, c["nmap"])
        e.w32(F + 0xF3F8, c["ncom"])
        for i, d in enumerate(c["events"]):  # [0] = index -1
            mw(self.evdata + EVB * i, d)
            e.w64(self.evptr + 8 * i, self.evdata + EVB * i)
        e.w64(F + 0xF3E0, self.evptr + 8)
        for i in range(n):
            e.w64(self.stackptrs + 8 * i, self.infoptrs + 80 * i)
            for k in range(10):
                ia = self.infos + 28 * (10 * i + k)
                e.w64(self.infoptrs + 80 * i + 8 * k, ia)
                mw(ia, struct.pack("<7i", *c["stacks"][i][k]))
            e.w32(self.counts + 4 * i, c["counts"][i])
        e.w64(F + 0xF418, self.stackptrs)
        e.w64(F + 0xF420, self.counts)
        e.w32(F + 0xF428, c["script"])
        e.w32(F + 0xF42C, c["owner"])
        mw(self.fconst, c["fconst"])
        e.w64(G + 0x44C90, self.fconst)
        mw(self.items, c["items"])
        mw(self.bagslot, struct.pack("<%di" % NBAG, *c["bagslot"]))
        mw(self.bagcount, struct.pack("<%di" % NBAG, *c["bagcount"]))
        e.w64(G + 0x25340, self.bagslot + 4 * BAGB)
        e.w64(G + 0x25338, self.bagcount + 4 * BAGB)
        mw(G + 0x25348, struct.pack("<4i", *c["dungeon"]))
        mw(G + 0x4DEB4, struct.pack("<16i", *c["memory"]))
        e.w32(G + 0x4CB6C, s32(c["battle"]))
        mw(G + 0x1A130, struct.pack("<q", c["play"]))
        e.w32(G + 0x1754C, c["repeat"])
        e.w32(G + 0x4E100, c["save"])
        for k, off in enumerate(range(0xAC0, 0xAF0, 4)):
            if off not in (0xAC8, 0xACC):
                e.w32(F + off, c["mapw"][k])
        e.w64(F + 0xAC8, self.enc)
        mw(self.enc, struct.pack("<%di" % len(c["enc"]), *c["enc"]))
        e.w32(F + 0xDC58, c["dc58"])
        e.w32(F + 0xDC5C, c["dc5c"])
        e.w32(F + 4, c["timer"])
        e.w64(F + 0xFBD8, self.button)
        e.w32(self.button + 0x40, c["b40"])
        e.w32(self.button + 0x44, s32(c["b44"]))


def fmt_text(e, fmt, regs):
    out, k, i = [], 0, 0
    while i < len(fmt):
        if fmt[i] == "%" and i + 1 < len(fmt) and fmt[i + 1] in "ds":
            v = regs[k] if k < len(regs) else 0
            k += 1
            out.append(str(s32(v & M32)) if fmt[i + 1] == "d" else (e.cstr(v) if v else ""))
            i += 2
        else:
            out.append(fmt[i])
            i += 1
    return "".join(out)


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    canary = "--canary" in sys.argv
    so, cases_bin = args[0], args[1]
    n = int(args[2]) if len(args) > 2 else 3000
    seed = int(args[3]) if len(args) > 3 else 102
    here = os.path.dirname(os.path.abspath(__file__))
    obb = os.path.join(here, "..", "..", "orig", "android", "assets", "main.obb")
    e = emu_core.Emu(so)
    cases, n_heads, n_refs = gen_cases(n, seed, obb)
    with tempfile.TemporaryDirectory() as td:
        cin, cout = os.path.join(td, "in.bin"), os.path.join(td, "out.bin")
        with open(cin, "wb") as f:
            for c in cases:
                f.write(pack_case(c))
        r = subprocess.run([cases_bin] + (["--canary"] if canary else []) + [cin, cout], capture_output=True, text=True)
        if r.returncode:
            print("emu_ref: ref_cases failed (%d): %s" % (r.returncode, r.stderr.strip()[-300:]))
            return 1
        port = open(cout, "rb").read()

    st = {"low": False, "log": [], "seed": 0, "nev": 0, "items": 0}

    def h_low(uc, access, addr, size, value, _):
        st["low"] = True
        uc.emu_stop()
    e.uc.hook_add(UC_HOOK_MEM_READ, h_low, begin=0, end=0xFFF)
    seen = set()

    def h_cov(uc, addr, size, _):
        seen.add(addr)
    for lo, hi in RANGES.values():
        e.uc.hook_add(UC_HOOK_CODE, h_cov, begin=lo, end=hi - 1)

    def h_sprintf(m):
        fmt = m.cstr(m.arg(1))
        st["log"].append((0, fmt_text(m, fmt, [m.arg(i) for i in range(2, 6)])))
        return 0
    e.hook(e.syms["_ZN9GameClass8_sprintfEPKcz"], h_sprintf)
    world = World(e)

    def make(cid, nargs):
        def fn(m):
            a = [s32(m.arg(1 + i) & M32) for i in range(nargs)]
            if cid == 13:  # the chara pointer -> its index
                a[0] = (m.arg(1) - (F + 0xC68)) // 0xC8
                a = [a[0]] + [s32(m.arg(2 + i) & M32) for i in range(4)]
            st["log"].append((cid, tuple(a)))
            if cid == 16:
                return world.items + (a[0] % NITEM) * 0x60
            v = callee_value(st["seed"], cid, a, st["nev"])
            if cid == 14:
                return 0 if v == 0 else world.evdata + EVB * v
            return v & 0xFFFFFFFFFFFFFFFF
        return fn
    for cid, sym, nargs in CALLEES:
        e.hook(e.syms[sym], make(cid, nargs))

    pos, bad, nulls, per = 0, 0, 0, {}

    def rd(k=1):
        nonlocal pos
        v = struct.unpack_from("<%di" % k, port, pos)
        pos += 4 * k
        return v if k > 1 else v[0]

    for ci, c in enumerate(cases):
        world.load(c)
        st["seed"] = c["seed"]
        st["nev"] = c["nmap"] + c["ncom"]
        case_bad = False
        for oi, (op, a, blob) in enumerate(c["ops"]):
            st["log"] = []
            st["low"] = False
            if op == 23:
                e.uc.mem_write(world.blob, blob)
                ret = e.call(FN[op], F, world.blob)
            elif op in NOTHIS:
                ret = e.call(FN[op], *[v & M32 for v in a[:3]])
            elif op in GAMETHIS:
                ret = e.call(FN[op], G, *[v & M32 for v in a[:4]])
            else:
                ret = e.call(FN[op], F, *[v & M32 for v in a[:5]])
            ret = ret & 0xFF if op in BOOLRET else (world.rec_chip.get(ret, -999) if op == 7 else s32(ret & M32))
            p_ret, p_oob, p_n = rd(), rd(), rd()
            p_log = []
            for _ in range(p_n):
                cid = rd()
                if cid == 0:
                    ln = rd()
                    p_log.append((0, port[pos:pos + ln].decode("latin-1")))
                    pos += ln
                else:
                    k = rd()
                    p_log.append((cid, tuple(rd(k)) if k > 1 else ((rd(),) if k == 1 else ())))
            if op in BOOLRET:
                p_ret &= 0xFF
            name = NAMES[op] + (" (shipped)" if c.get("real") else "")
            t = per.setdefault(name, [0, 0, 0])
            t[0] += 1
            if st["low"] and p_oob:
                nulls += 1
                t[2] += 1
                continue
            if st["low"] or p_oob or p_ret != ret or p_log != st["log"]:
                t[1] += 1
                if not case_bad:
                    bad += 1
                case_bad = True
                if bad <= 6:
                    print("emu_ref: MISMATCH case %d op %d %s args %s: low %s oob %s ret port %s emu %s\n  port log %s\n  emu  log %s" %
                          (ci, oi, NAMES[op], a[:4], st["low"], p_oob, p_ret, ret, p_log[:6], st["log"][:6]))
    for k in sorted(per):
        print("emu_ref: %-36s %6d ops, %d mismatches, %d null" % (k, per[k][0], per[k][1], per[k][2]))
    miss = 0
    for name, (lo, hi) in RANGES.items():
        nins = (hi - lo) // 4
        got = sum(1 for a in range(lo, hi, 4) if a in seen or a in DEAD)
        if not canary:
            print("emu_ref: coverage %-32s %d/%d" % (name, got, nins))
        if got != nins:
            miss += 1
            if not canary:
                print("emu_ref:   missed %s" % [hex(a) for a in range(lo, hi, 4) if a not in seen and a not in DEAD][:12])
    print("emu_ref: %d cases (%d shipped appear blocks, %d shipped references), %d mismatches, %d null ops, "
          "%d ranges not full" % (len(cases), n_heads, n_refs, bad, nulls, miss))
    if canary:
        print("emu_ref: canary %s" % ("caught" if bad else "NOT caught"))
        return 0 if bad else 1
    return 1 if bad or miss or n_heads == 0 or n_refs == 0 else 0


if __name__ == "__main__":
    sys.exit(main())
