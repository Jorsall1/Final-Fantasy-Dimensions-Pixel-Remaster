#!/usr/bin/env python3
"""emu_event.py -- FieldClass's event VM tick and event boot checks (game/field_eventvm.cpp, M71).

Each case is a FieldClass event state: M map + C common events (event data, line tables), the per-event info
stacks (+0xf418 / +0xf420), the wait blocks (+0xf3d0), the MoveScript result block (+0xf428..+0xf46c), the
cleared words +0xf400..+0xf418 / +0xf46c..+0xf498 (the appear-observe bits at +0xf494), the trigger queue
(+0xf2cc), 64 charas at +0xc68 and the player pointer +0x9a68. The original runs a sequence of operations under
unicorn and the port (tools/parity/event_cases) runs the same sequence; after every operation the whole state, the
return value and the ordered log of every outside call (with arguments) must be identical.

Hooked (and logged): FieldClass::MoveScript (applies the result fields the synthetic line encodes), MoveWait (the
op's scripted outcomes), CheckEventAppear(char *) (bit `op index & 7` of data +0x10), IsUpdateNextMainMode /
IsUpdateNextSceneChange (scripted; the scene change also answers 1 from its 64th call in an op, which ends the
GOTO / "stay" loops the original would spin in forever), SetNextMode, GameClass::_sprintf, GetCharaOfEventID,
IsCharaFlags / SetCharaAppear / SetCharaHide (a per-chara flag word the harness keeps), GameClass::KeyTrigger.
CheckTrigger, GetBuffToWord, GetEventData / GetEventID / GetEventBootCondition / EventIDToIndex and every
function under test run for real.

usage: emu_event.py <libjniproxy.so> <event_cases> [cases] [seed]
EMU_CANARY=1 runs the port's canary (must mismatch); EMU_MISSING=1 lists unrun instructions.
"""
import os
import random
import struct
import subprocess
import sys
import tempfile

import emu_core
from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ, UcError
from unicorn.arm64_const import UC_ARM64_REG_LR, UC_ARM64_REG_PC, UC_ARM64_REG_SP

G = emu_core.GAME
F = G + 0x350D0
CH = F + 0xC68
LIMIT = 5_000_000
LINE_SZ = 20
DATA_SZ = 0x30
SCENE_CAP = 64

OPS = [  # (op id, name, symbol)
    (1, "InitEvent", "_ZN10FieldClass9InitEventEv"),
    (2, "InitEventInfo", "_ZN10FieldClass13InitEventInfoEv"),
    (3, "PushEventInfo(5)", "_ZN10FieldClass13PushEventInfoEiiiii"),
    (4, "PushEventInfo(int*)", "_ZN10FieldClass13PushEventInfoEPi"),
    (5, "PushEventInfo(3)", "_ZN10FieldClass13PushEventInfoEiii"),
    (6, "PushEventInfo(4)", "_ZN10FieldClass13PushEventInfoEiiii"),
    (7, "PopEventInfo", "_ZN10FieldClass12PopEventInfoEi"),
    (8, "IsRootEventActive", "_ZN10FieldClass17IsRootEventActiveEi"),
    (9, "CheckEventActive", "_ZN10FieldClass16CheckEventActiveEi"),
    (10, "CheckSyncEventActive", "_ZN10FieldClass20CheckSyncEventActiveEv"),
    (11, "SetEventState", "_ZN10FieldClass13SetEventStateEPii"),
    (12, "InitWaitInfo", "_ZN10FieldClass12InitWaitInfoEv"),
    (13, "GetWaitInfo", "_ZN10FieldClass11GetWaitInfoEi"),
    (14, "CheckEventWait", "_ZN10FieldClass14CheckEventWaitEv"),
    (15, "IsWaitActive", "_ZN10FieldClass12IsWaitActiveEPi"),
    (16, "SetWait", "_ZN10FieldClass7SetWaitEPiii"),
    (17, "EndWait", "_ZN10FieldClass7EndWaitEPi"),
    (18, "SetEventWait", "_ZN10FieldClass12SetEventWaitEPiii"),
    (19, "CheckEventAppear(int)", "_ZN10FieldClass16CheckEventAppearEi"),
    (20, "IsUpdateEventAppear", "_ZN10FieldClass19IsUpdateEventAppearEi"),
    (21, "IsEventAppearObserved", "_ZN10FieldClass21IsEventAppearObservedEi"),
    (22, "UpdateEventAppear()", "_ZN10FieldClass17UpdateEventAppearEv"),
    (23, "UpdateEventAppear(i,b)", "_ZN10FieldClass17UpdateEventAppearEib"),
    (24, "IsAppearEvent", "_ZN10FieldClass13IsAppearEventEi"),
    (25, "IsAppearEventCallOnly", "_ZN10FieldClass21IsAppearEventCallOnlyEPc"),
    (26, "IsAppearEventSelect", "_ZN10FieldClass19IsAppearEventSelectEPc"),
    (27, "IsAppearEventActiveHit", "_ZN10FieldClass22IsAppearEventActiveHitEPc"),
    (28, "IsAppearEventPassiveHit", "_ZN10FieldClass23IsAppearEventPassiveHitEPc"),
    (29, "IsAppearEventAuto", "_ZN10FieldClass17IsAppearEventAutoEPc"),
    (30, "IsAppearEventParallel", "_ZN10FieldClass21IsAppearEventParallelEPc"),
    (31, "IsAppearEventRangeInAlways", "_ZN10FieldClass26IsAppearEventRangeInAlwaysEPc"),
    (32, "IsAppearEventRangeInSelect", "_ZN10FieldClass26IsAppearEventRangeInSelectEPc"),
    (33, "CheckStartEvent", "_ZN10FieldClass15CheckStartEventEi"),
    (34, "IsPlayerMoveEnd", "_ZN10FieldClass15IsPlayerMoveEndEv"),
    (35, "GetEventActiveState", "_ZN10FieldClass19GetEventActiveStateEi"),
    (36, "CheckRangeEvent", "_ZN10FieldClass15CheckRangeEventEv"),
    (37, "StartEvent", "_ZN10FieldClass10StartEventEi"),
    (38, "MoveEventScript", "_ZN10FieldClass15MoveEventScriptEPi"),
    (39, "MoveEventWait", "_ZN10FieldClass13MoveEventWaitEPi"),
    (40, "MoveEvent(i,b)", "_ZN10FieldClass9MoveEventEib"),
    (41, "MoveEventSingle", "_ZN10FieldClass15MoveEventSingleEi"),
    (42, "MoveEvent()", "_ZN10FieldClass9MoveEventEv"),
    (43, "GetEventCount", "_ZN10FieldClass13GetEventCountEv"),
    (44, "GetCommonEventCount", "_ZN10FieldClass19GetCommonEventCountEv"),
    (45, "GetTotalEventCount", "_ZN10FieldClass18GetTotalEventCountEv"),
    (46, "GetEventInfoStackCount", "_ZN10FieldClass22GetEventInfoStackCountEi"),
    (47, "GetEventData", "_ZN10FieldClass12GetEventDataEi"),
    (48, "GetEventID(int)", "_ZN10FieldClass10GetEventIDEi"),
    (49, "GetEventID(char*)", "_ZN10FieldClass10GetEventIDEPc"),
    (50, "GetEventBootCondition", "_ZN10FieldClass21GetEventBootConditionEi"),
    (51, "EventIDToIndex", "_ZN10FieldClass14EventIDToIndexEi"),
    (52, "CallCommonEvent", "_ZN10FieldClass15CallCommonEventEi"),
    (53, "GetResultCommonEvent", "_ZN10FieldClass20GetResultCommonEventEi"),
]
NAMES = {o: n for o, n, _ in OPS}
SYM = {o: s for o, _, s in OPS}
RANGES = {
    "CheckRangeEvent": (0x3B528C, 0x3B54D4), "GetCommonEventCount": (0x3BBA6C, 0x3BBA78),
    "InitWaitInfo": (0x3BBD58, 0x3BBDC4), "GetWaitInfo": (0x3C206C, 0x3C207C), "CheckEventWait": (0x3C207C, 0x3C20EC),
    "IsWaitActive": (0x3C20EC, 0x3C20FC), "SetWait": (0x3C20FC, 0x3C2104), "EndWait": (0x3C2104, 0x3C210C),
    "GetEventActiveState": (0x3C2F74, 0x3C314C), "GetEventID(int)": (0x3C2F5C, 0x3C2F74),
    "GetEventID(char*)": (0x3B8920, 0x3B892C), "GetEventBootCondition": (0x3C10D4, 0x3C10EC),
    "EventIDToIndex": (0x3CF778, 0x3CF800), "GetEventData": (0x3CF800, 0x3CF810),
    "IsPlayerMoveEnd": (0x3D0438, 0x3D0444), "CheckSyncEventActive": (0x3D051C, 0x3D05BC),
    "CheckEventAppear(int)": (0x3D07D8, 0x3D07E8), "IsUpdateEventAppear": (0x3D0FE4, 0x3D1094),
    "IsEventAppearObserved": (0x3D1094, 0x3D10A8), "UpdateEventAppear()": (0x3D10A8, 0x3D1190),
    "GetTotalEventCount": (0x3D1190, 0x3D11B8), "UpdateEventAppear(i,b)": (0x3D11B8, 0x3D1254),
    "IsAppearEvent": (0x3D1254, 0x3D12F8), "IsAppearEventCallOnly": (0x3D12F8, 0x3D1300),
    "IsAppearEventSelect": (0x3D1300, 0x3D132C), "IsAppearEventActiveHit": (0x3D132C, 0x3D1358),
    "IsAppearEventPassiveHit": (0x3D1358, 0x3D1384), "IsAppearEventAuto": (0x3D1384, 0x3D1430),
    "IsAppearEventParallel": (0x3D1430, 0x3D14DC), "IsAppearEventRangeInAlways": (0x3D1508, 0x3D1534),
    "IsAppearEventRangeInSelect": (0x3D1534, 0x3D1560), "GetEventCount": (0x3D1580, 0x3D158C),
    "GetEventInfoStackCount": (0x3D1630, 0x3D1640), "InitEvent": (0x3D1768, 0x3D17D0),
    "InitEventInfo": (0x3D17F0, 0x3D18FC), "PushEventInfo(int*)": (0x3D1968, 0x3D197C),
    "PushEventInfo(5)": (0x3D197C, 0x3D1AA4), "PushEventInfo(3)": (0x3D1AA4, 0x3D1ABC),
    "PushEventInfo(4)": (0x3D1ABC, 0x3D1AD4), "PopEventInfo": (0x3D1AD4, 0x3D1B14),
    "CheckStartEvent": (0x3D1B14, 0x3D1D34), "IsRootEventActive": (0x3D1D34, 0x3D1D54),
    "StartEvent": (0x3D1D54, 0x3D1D94), "MoveEventSingle": (0x3D2034, 0x3D203C),
    "CheckEventActive": (0x3D20E0, 0x3D21B8), "SetEventState": (0x3D2274, 0x3D227C),
    "SetEventWait": (0x3D227C, 0x3D2290), "MoveEvent()": (0x3D2344, 0x3D23D8),
    "MoveEvent(i,b)": (0x3D23D8, 0x3D2608), "MoveEventScript": (0x3D2608, 0x3D28A4),
    "MoveEventWait": (0x3D28A4, 0x3D292C),
    "CallCommonEvent": (0x3D1F88, 0x3D2034), "GetResultCommonEvent": (0x3D203C, 0x3D20E0),
}
SCRIPT_OPS = (3, 4, 6, 8, 0x17, 0x18, 0x6B, 0x6F, 0x71, 0, 1, 5, 0x32, 0x3F, 0x57, 0x66, 0x6A, 0x70, 0x99, 0xAB)
TRIG_KINDS = (0x13, 0x14, 0x14, 0x14, 0x19, 0x1A, 0x1B, 0x1C, 0x1D, 0x1E, 1, 9)
N_MW = 8


def s32(v):
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v >> 31 else v


def gen_cases(n_cases, seed):
    rng = random.Random(seed)

    def small(lo, hi):
        return rng.randrange(lo, hi + 1)

    cases = []
    for _ in range(n_cases):
        m = rng.choice((0, 1, 2, 3, 4, 5, 6, small(0, 6)))
        cm = rng.choice((0, 1, 2, 3, small(0, 5)))
        if m + cm == 0 and rng.random() < 0.85:
            m = 1
        t = m + cm
        idpool = [small(-3, 12) for _ in range(max(1, t))] + [small(0, 400), 0x7FFF, -0x8000]
        data, lines = [], []
        for i in range(t):
            d = bytearray(DATA_SZ)
            ev_id = rng.choice(idpool[:max(1, t)] + [small(-3, 12)])
            d[0:2] = struct.pack(">h", ev_id)
            d[2], d[3] = small(0, 12), small(0, 12)
            d[4], d[5] = rng.choice((0, 1, 1, 2, small(0, 6))), rng.choice((0, 1, 1, 2, small(0, 6)))
            d[7] = rng.choice((0, 0, 1, small(0, 255)))
            d[8] = rng.choice((1, 2, 3, 4, 5, 5, 6, 7, 8, 0, 9, small(0, 12)))
            d[0x10] = small(0, 255)
            d[0x2E] = rng.choice((0, 0, 1, small(0, 3)))
            data.append(bytes(d))
            ls = []
            for _ in range(rng.choice((0, 1, 2, 3, 4, small(0, 8)))):
                b = bytearray(LINE_SZ)
                b[0] = rng.choice(SCRIPT_OPS)
                if rng.random() < 0.25:
                    b[1] = 0xEE  # MoveScript leaves the result block as MoveEventScript set it (mode 3)
                else:
                    b[1] = rng.choice((0, 1, 2, 3, 3, 3, 4, 4, small(0, 255)))
                    b[2:4] = struct.pack("<h", rng.choice((0, 1, 2, small(0, 9))))
                    b[4:6] = struct.pack("<h", rng.choice((0, 1, 2, small(0, 9))))
                    b[6] = rng.choice((0, 0, 0, 0, 1, 1, 2))
                    b[7] = small(0, t - 1) if t else 0
                    b[8:10] = struct.pack("<h", rng.choice((0, 0, 1, small(0, 9))))
                    b[10] = rng.choice((0, 0, 0, 1, 1, 2))
                    b[11] = small(0, 30)
                    b[12:14] = struct.pack("<h", small(-3, 40))
                    b[14] = rng.choice((0, 0, 0, 1, 2))
                    b[15:17] = struct.pack("<h", small(0, 0x7FFF))
                    b[17] = rng.choice((0, 0, 1, 2))
                    b[18] = small(0, 255)
                ls.append(bytes(b))
            lines.append(ls)
        stacks, counts, waits = [], [], []
        for i in range(t):
            n = rng.choice((0, 0, 1, 1, 2, 3, small(0, 10), 9, 10))
            st = []
            for k in range(10):
                # Never 4 at rest: MoveEvent's state 4 pops the next info down, which a CALL always pushed.
                state = rng.choice((0, 1, 1, 3, 3, 2, 5))
                script = small(0, t - 1)
                st.append([1 if k < n else rng.choice((0, 1, 1)), i, rng.choice((0, 1)), state, rng.choice((0, 0, 1)), script,
                           rng.choice((0, 0, 1, 2, small(0, 9)))])
            stacks.append(st)
            counts.append(n)
            waits.append([rng.choice((i, i, small(-1, 9))), rng.choice((0, 0, 1, 8, 9, small(0, 23))),
                          small(-2, 9)])
        ids = [struct.unpack(">h", d[0:2])[0] for d in data]
        charas = []
        for k in range(64):
            cid = rng.choice(ids + [small(-3, 20), 0x7D]) if ids else small(-3, 20)
            w68 = small(0, 8)
            charas.append([cid, rng.choice((0, 0, 1, small(0, 3))), small(0, 14), small(0, 14),
                           rng.choice((w68, w68, small(0, 8))), small(-2, 9), w68])
        for k, cid in zip(rng.sample(range(64), len(ids)), ids):  # every event ID has a chara (one per event)
            charas[k][0] = cid
        player = small(0, 63)
        if m and rng.random() < 0.5:  # the player stands in a map event's range (CheckRangeEvent's add paths)
            for _ in range(small(1, 3)):
                i = small(0, m - 1)
                d = bytearray(data[i])
                d[8] = rng.choice((6, 7, 8))
                d[4], d[5] = max(d[4], 1), max(d[5], 1)
                data[i] = bytes(d)
                pc = charas[player]
                pc[1], pc[2], pc[3] = d[0x2E], d[2] + small(0, d[4] - 1), d[3] + small(0, d[5] - 1)
        if ids and rng.random() < 0.3:
            charas[0][0] = rng.choice(ids)
        c = {"m": m, "c": cm, "data": data, "lines": lines, "stacks": stacks, "counts": counts, "waits": waits,
             "res": [small(-5, 50) for _ in range(17)], "f400": [small(-9, 99) for _ in range(6)],
             "f46c": [small(-9, 99) for _ in range(10)] + [small(0, 255) | rng.choice((0, 0x100, 0x40000))],
             "trig": [[rng.choice(TRIG_KINDS), rng.choice(ids + [0, small(-2, 12)]) if ids else small(-2, 12)]
                      for _ in range(rng.choice((0, 0, 1, 2, 3, small(0, 32), 31, 32)))],
             "charas": charas, "cflags": [rng.choice((0, 0x4000, small(0, 0xFFFF))) for _ in range(64)],
             "player": player, "pid": rng.choice((charas[player][0], 0x7D, small(0, 255))) & 0xFF}
        for tr in c["trig"]:
            if tr[0] == 0x13 and rng.random() < 0.6:
                tr[1] = 0
            elif tr[0] == 0x14 and rng.random() < 0.6:
                tr[1] = rng.choice(charas)[5]
        ops = []
        nops = small(1, 20)
        for oi in range(nops):
            o = {"op": 45, "a": [0] * 6, "key": rng.choice((0, 0, 1)), "lock": 1 if rng.random() < 0.1 else 0,
                 "main": rng.choice((0, 0, 0, 0, 1 << small(0, 6), small(0, 255))),
                 "scene": rng.choice((1000, 1000, 1000, small(0, 4), small(0, 20))),
                 "mw": [[rng.choice((0, 1, 1)), rng.choice((0, 0, 1)), small(0, 9)] for _ in range(N_MW)]}
            r = rng.random()
            iv = small(0, t - 1) if t else 0
            if t == 0:
                o["op"] = rng.choice((10, 14, 22, 34, 36, 42, 43, 44, 45, 2, 12, 20, 21))
                o["a"][0] = rng.choice(SCRIPT_OPS + (small(0, 0xAC),)) if o["op"] == 20 else small(0, 0xFFFF)
            elif oi == nops - 1 and rng.random() < 0.05:
                o["op"] = 1
            elif r < 0.30:
                o["op"] = rng.choice((40, 40, 40, 41, 42, 42))
                o["a"] = [iv, rng.choice((0, 1, 1)), 0, 0, 0, 0]
            elif r < 0.40:
                o["op"] = rng.choice((38, 38, 39))
                o["a"] = [iv, small(0, 9), 0, 0, 0, 0]
            elif r < 0.50:
                o["op"] = rng.choice((3, 4, 5, 6, 7, 7, 37))
                o["a"] = [iv, rng.choice((0, 1, 3, small(0, 3), 5)), rng.choice((0, 1)), small(0, t - 1),
                          rng.choice((0, 1, small(0, 9))), small(0, 9)]
            elif r < 0.62:
                o["op"] = rng.choice((33, 33, 33, 36, 36, 35, 35, 34))
                if o["op"] == 35:
                    o["a"][0] = rng.choice(ids + [c["pid"]])
                else:
                    o["a"][0] = iv
            elif r < 0.75:
                o["op"] = rng.choice((19, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32))
                o["a"] = [iv, rng.choice((0, 1)), 0, 0, 0, 0]
                if o["op"] == 24:
                    o["a"][0] = rng.choice(ids + [small(-3, 20)])
            elif r < 0.85:
                o["op"] = rng.choice((8, 9, 10, 11, 2, 12, 13, 14, 15, 16, 17, 18))
                o["a"] = [iv, small(0, 9), rng.choice((0, 1, 2, 3, 5, 6, 30, small(-3, 40))), small(-3, 40), 0, 0]
                if o["op"] == 11 and o["a"][2] == 4:
                    o["a"][2] = 3
                if o["op"] == 9:
                    o["a"][0] = rng.choice(ids + [small(-3, 20)])
            else:
                o["op"] = rng.choice((20, 21, 43, 44, 45, 46, 47, 48, 49, 50, 51))
                o["a"][0] = iv
                if o["op"] == 20:
                    o["a"][0] = rng.choice(SCRIPT_OPS + (small(0, 0xAC), small(-5, 300)))
                elif o["op"] == 21:
                    o["a"][0] = rng.choice((1, 2, 4, 8, 0x10, 0x20, 0x100, 0x40000, small(0, 0xFFFF)))
                elif o["op"] == 51:
                    o["a"][0] = rng.choice(ids + [small(-3, 20)])
            ops.append(o)
        c["ops"] = ops
        # Milestone 75: CallCommonEvent / GetResultCommonEvent ops appended from their own seeded stream (the M71
        # ops and their snapshots are unchanged). The ID always exists (index -1 reads [+0xf3e0][-1]: the game
        # only calls IDs of loaded events).
        r75 = random.Random(seed * 7919 + len(cases))
        c["e9ac"] = r75.randrange(-50, 51)
        if ids and r75.random() < 0.6 and all(o["op"] != 1 for o in ops):  # InitEvent empties the table
            for _ in range(r75.randrange(1, 4)):
                o = {"op": r75.choice((52, 53, 53)), "a": [r75.choice(ids), 0, 0, 0, 0, 0],
                     "key": r75.choice((0, 0, 1)), "lock": 1 if r75.random() < 0.1 else 0,
                     "main": r75.choice((0, 0, 0, 0, 1 << r75.randrange(0, 7), r75.randrange(0, 256))),
                     "scene": r75.choice((1000, 1000, 1000, r75.randrange(0, 5), r75.randrange(0, 21))),
                     "mw": [[r75.choice((0, 1, 1)), r75.choice((0, 0, 1)), r75.randrange(0, 10)] for _ in range(N_MW)]}
                ops.append(o)
        cases.append(c)
    return cases


def write_cases(path, cases):
    w = [struct.pack("<i", len(cases))]
    for c in cases:
        t = c["m"] + c["c"]
        w.append(struct.pack("<2i", c["m"], c["c"]))
        for i in range(t):
            w.append(c["data"][i])
            w.append(struct.pack("<i", len(c["lines"][i])))
            for ln in c["lines"][i]:
                w.append(ln)
            w.append(struct.pack("<i", c["counts"][i]))
            for inf in c["stacks"][i]:
                w.append(struct.pack("<7i", *inf))
            w.append(struct.pack("<3i", *c["waits"][i]))
        w.append(struct.pack("<17i", *c["res"]))
        w.append(struct.pack("<6i", *c["f400"]))
        w.append(struct.pack("<11i", *c["f46c"]))
        w.append(struct.pack("<i", len(c["trig"])))
        for tr in c["trig"]:
            w.append(struct.pack("<2i", *tr))
        for ch in c["charas"]:
            w.append(struct.pack("<7i", *ch))
        w.append(struct.pack("<64i", *c["cflags"]))
        w.append(struct.pack("<3i", c["player"], c["pid"], c["e9ac"]))
        w.append(struct.pack("<i", len(c["ops"])))
        for o in c["ops"]:
            w.append(struct.pack("<7i", o["op"], *o["a"]))
            w.append(struct.pack("<4i", o["key"], o["lock"], o["main"], o["scene"]))
            for mw in o["mw"]:
                w.append(struct.pack("<3i", *mw))
    open(path, "wb").write(b"".join(w))


class Reader:
    def __init__(self, b):
        self.b, self.p = b, 0

    def i(self):
        v = struct.unpack_from("<i", self.b, self.p)[0]
        self.p += 4
        return v

    def s(self):
        n = self.i()
        if n < 0:
            return None
        v = self.b[self.p:self.p + n]
        self.p += n
        return bytes(v)


def read_snap(r):
    ints = tuple(r.i() for _ in range(r.i()))
    ret = r.i()
    calls = []
    for _ in range(r.i()):
        kind = r.i()
        args = tuple(r.i() for _ in range(r.i()))
        strs = tuple(r.s() for _ in range(r.i()))
        calls.append((kind, args, strs))
    return ints, ret, tuple(calls)


def main():
    so, cases_bin = sys.argv[1:3]
    n_cases = int(sys.argv[3]) if len(sys.argv) > 3 else 2000
    seed = int(sys.argv[4]) if len(sys.argv) > 4 else 71
    e = emu_core.Emu(so)
    with tempfile.TemporaryDirectory() as td:
        return run(e, cases_bin, td, n_cases, seed)


def run(e, cases_bin, td, n_cases, seed):
    cases = gen_cases(n_cases, seed)
    cin, cout = os.path.join(td, "cases.bin"), os.path.join(td, "out.bin")
    write_cases(cin, cases)
    canary = ["--canary"] if os.environ.get("EMU_CANARY") else []
    r = subprocess.run([cases_bin] + canary + [cin, cout], capture_output=True, text=True)
    if r.returncode:
        print("emu_event: event_cases failed (%d): %s" % (r.returncode, r.stderr.strip()[-400:]))
        return 1
    port = Reader(open(cout, "rb").read())
    st = {"calls": [], "op": None, "low": False}

    def cstr_b(a):
        if not a:
            return None
        out = bytearray()
        while True:
            ch = e.r8(a + len(out))
            if not ch:
                return bytes(out)
            out.append(ch)

    def log(kind, args=(), strs=()):
        st["calls"].append((kind, tuple(s32(a) for a in args), tuple(strs)))

    def hk(name, fn):
        e.hook(e.syms[name], fn)

    # Memory: event data T x 0x30, line bytes, pointer arrays (allocated once, big enough for 11 events).
    DATA = e.alloc(16 * DATA_SZ)
    LINES = e.alloc(16 * 10 * LINE_SZ)
    LPTRS = e.alloc(16 * 10 * 8)
    DPTR = e.alloc(16 * 8)
    LCNT = e.alloc(16 * 4)
    LARR = e.alloc(16 * 8)
    WBLK = e.alloc(16 * 12)
    WPTR = e.alloc(16 * 8)
    INFO = e.alloc(16 * 10 * 0x1C)
    IPTR = e.alloc(16 * 10 * 8)
    SPTR = e.alloc(16 * 8)
    CNT = e.alloc(16 * 4)
    FCONST = e.alloc(0x40)
    e.w64(G + 0x44C90, FCONST)

    def info_addr(i, k):
        return INFO + (i * 10 + k) * 0x1C

    def h_sprintf(m):
        fmt = cstr_b(m.arg(1))
        regs = [e.uc.reg_read(r) for r in emu_core.ARGS[2:]]
        ints, strs, k = [], [], 0
        i = 0
        while i < len(fmt):
            if fmt[i] == 0x25 and i + 1 < len(fmt):
                sp = fmt[i + 1]
                if sp == 0x64:
                    ints.append(regs[k])
                    k += 1
                elif sp == 0x73:
                    strs.append(cstr_b(regs[k]))
                    k += 1
                i += 2
            else:
                i += 1
        log(1, ints, (fmt,) + tuple(strs))
        return 0
    hk("_ZN9GameClass8_sprintfEPKcz", h_sprintf)

    def h_movescript(m):
        line, res = m.arg(1), m.arg(2)
        b = bytes(e.uc.mem_read(line, LINE_SZ))
        log(2, (e.r32(res), e.r32(res + 4), e.r32(res + 8), e.r32(res + 12), e.r32(res + 16), b[0]))
        if b[1] != 0xEE:
            vals = {0x10: struct.unpack("b", b[1:2])[0], 0x14: struct.unpack("<h", b[2:4])[0],
                    0x18: struct.unpack("<h", b[4:6])[0], 0x1C: b[6], 0x20: b[7], 0x24: struct.unpack("<h", b[8:10])[0],
                    0x28: b[18], 0x2C: b[10], 0x30: b[11], 0x34: struct.unpack("<h", b[12:14])[0], 0x38: b[14],
                    0x3C: struct.unpack("<h", b[15:17])[0], 0x40: b[17]}
            for off, v in vals.items():
                e.w32(res + off, v)
        e.w32(F + 0xE9AC, s32(e.r32(F + 0xE9AC) * 3 + b[0]))  # a work variable the lines change (M75)
        return 0
    hk("_ZN10FieldClass10MoveScriptEPcPi", h_movescript)

    def h_movewait(m):
        w, reg = m.arg(1), m.arg(2)
        log(3, (e.r32(w), e.r32(w + 4), e.r32(w + 8), e.r32(reg + 0x10)))
        k = st["mw_i"]
        st["mw_i"] += 1
        busy, setg, val = st["op"]["mw"][k] if k < N_MW else (0, 0, 0)
        if not busy:
            e.w32(w + 4, 0)
            e.w32(w + 8, 0)
            if setg:
                e.w32(reg + 0x10, 1)
                e.w32(reg + 0x14, val)
                e.w32(reg + 0x18, 0)
        return busy
    hk("_ZN10FieldClass8MoveWaitEPiS0_", h_movewait)

    def h_appear(m):
        d = m.arg(1)
        i = (d - DATA) // DATA_SZ
        v = (e.r8(d + 0x10) >> (st["oi"] & 7)) & 1
        log(4, (i, v))
        return v
    hk("_ZN10FieldClass16CheckEventAppearEPc", h_appear)

    def h_main(m):
        k = st["main_i"]
        st["main_i"] += 1
        v = (st["op"]["main"] >> k) & 1 if k < 31 else 0
        log(5, (v,))
        return v
    hk("_ZN10FieldClass20IsUpdateNextMainModeEv", h_main)

    def h_scene(m):
        k = st["scene_i"]
        st["scene_i"] += 1
        v = 1 if k >= st["op"]["scene"] or k >= SCENE_CAP else 0
        log(6, (v,))
        return v
    hk("_ZN10FieldClass23IsUpdateNextSceneChangeEv", h_scene)
    hk("_ZN10FieldClass11SetNextModeEii", lambda m: log(7, (m.arg(1), m.arg(2))) or 0)

    def chara_of(cid):
        cid = s32(cid)
        return -1 if (cid & 0xFF) % 5 == 4 else (cid & 63)

    def h_coe(m):
        k = chara_of(m.arg(1))
        log(8, (m.arg(1), k))
        return 0 if k < 0 else CH + 0xC8 * k
    hk("_ZN10FieldClass17GetCharaOfEventIDEi", h_coe)

    def handle(p):
        return -1 if p == 0 else (p - CH) // 0xC8

    def h_flags(m):
        k = handle(m.arg(1))
        v = 1 if k >= 0 and (st["cflags"][k] & s32(m.arg(2))) else 0
        log(9, (k, m.arg(2), v))
        return v
    hk("_ZN10FieldClass12IsCharaFlagsEPii", h_flags)

    def h_show(m):
        k = handle(m.arg(1))
        log(10, (k,))
        if k >= 0:
            st["cflags"][k] |= 0x4000
        return 0
    hk("_ZN10FieldClass14SetCharaAppearEPi", h_show)

    def h_hide(m):
        k = handle(m.arg(1))
        log(11, (k,))
        if k >= 0:
            st["cflags"][k] &= ~0x4000
        return 0
    hk("_ZN10FieldClass12SetCharaHideEPi", h_hide)
    hk("_ZN9GameClass10KeyTriggerEi", lambda m: log(12, (m.arg(1),)) or st["op"]["key"])

    def h_low(uc, access, addr, size, value, _):
        st["low"] = True
        uc.emu_stop()
    e.uc.hook_add(UC_HOOK_MEM_READ, h_low, begin=0, end=0xFFF)

    seen = set()

    def h_cov(uc, addr, size, _):
        seen.add(addr)
    for lo, hi in RANGES.values():
        e.uc.hook_add(UC_HOOK_CODE, h_cov, begin=lo, end=hi - 1)
        e.uc.ctl_remove_cache(lo, hi)

    def call(op, args):
        a = e.syms[SYM[op]]
        regs = [F] + list(args)
        for reg, v in zip(emu_core.ARGS, regs[:6]):
            e.uc.reg_write(reg, v & 0xFFFFFFFFFFFFFFFF)
        e.uc.reg_write(UC_ARM64_REG_SP, emu_core.STACK - 0x1000)
        e.uc.reg_write(UC_ARM64_REG_LR, emu_core.RET)
        try:
            e.uc.emu_start(a, emu_core.RET, count=LIMIT)
        except UcError as ex:
            raise RuntimeError("fault in %s: %s (pc %#x)" % (NAMES[op], ex, e.uc.reg_read(UC_ARM64_REG_PC)))
        if st["low"]:
            raise RuntimeError("%s loaded below 0x1000 at pc %#x" % (NAMES[op], e.uc.reg_read(UC_ARM64_REG_PC)))
        if e.uc.reg_read(UC_ARM64_REG_PC) != emu_core.RET:
            raise RuntimeError("%s did not return (pc %#x)" % (NAMES[op], e.uc.reg_read(UC_ARM64_REG_PC)))
        return e.uc.reg_read(emu_core.ARGS[0])

    def snap(ret):
        t = e.r32(F + 0xF3D8) + e.r32(F + 0xF3F8)
        v = [e.r32(F + 0xF3D8), e.r32(F + 0xF3F8)]
        ptrs = [e.r64(F + o) for o in (0xF3D0, 0xF3E0, 0xF3E8, 0xF3F0, 0xF418, 0xF420)]
        v += [1 if p else 0 for p in ptrs]
        if all(ptrs):
            for i in range(t):
                v.append(e.r32(CNT + 4 * i))
                for k in range(10):
                    a = info_addr(i, k)
                    v += [e.r32(a + 4 * j) for j in range(7)]
                v += [e.r32(WBLK + 12 * i + 4 * j) for j in range(3)]
        v += [e.r32(F + 0xF428 + 4 * j) for j in range(17)]
        v += [e.r32(F + 0xF400 + 4 * j) for j in range(6)]
        v += [e.r32(F + 0xF46C + 4 * j) for j in range(11)]
        n = e.r32(F + 0xF2CC)
        v += [n] + [e.r32(F + 0xF2D0 + 4 * j) for j in range(64)]
        v += st["cflags"]
        v.append(e.r32(F + 0xE9AC))
        return tuple(v), ret, tuple(st["calls"])

    mism = 0
    per = {}
    n_snaps = 0
    hits = {"result_call": 0, "call": 0, "wait_set": 0, "wait_done": 0, "overflow": 0, "range_trig": 0, "scene_cap": 0}
    for ci, c in enumerate(cases):
        t = c["m"] + c["c"]
        e.w32(F + 0xF3D8, c["m"])
        e.w32(F + 0xF3F8, c["c"])
        for o, p in ((0xF3D0, WPTR), (0xF3E0, DPTR), (0xF3E8, LCNT), (0xF3F0, LARR), (0xF418, SPTR), (0xF420, CNT)):
            e.w64(F + o, p)
        for i in range(t):
            e.uc.mem_write(DATA + DATA_SZ * i, c["data"][i])
            e.w64(DPTR + 8 * i, DATA + DATA_SZ * i)
            e.w32(LCNT + 4 * i, len(c["lines"][i]))
            e.w64(LARR + 8 * i, LPTRS + 80 * i)
            for k, ln in enumerate(c["lines"][i]):
                a = LINES + (i * 10 + k) * LINE_SZ
                e.uc.mem_write(a, ln)
                e.w64(LPTRS + 80 * i + 8 * k, a)
            e.w32(CNT + 4 * i, c["counts"][i])
            e.w64(SPTR + 8 * i, IPTR + 80 * i)
            for k, inf in enumerate(c["stacks"][i]):
                e.w64(IPTR + 80 * i + 8 * k, info_addr(i, k))
                for j, x in enumerate(inf):
                    e.w32(info_addr(i, k) + 4 * j, x)
            e.w64(WPTR + 8 * i, WBLK + 12 * i)
            for j, x in enumerate(c["waits"][i]):
                e.w32(WBLK + 12 * i + 4 * j, x)
        for j, x in enumerate(c["res"]):
            e.w32(F + 0xF428 + 4 * j, x)
        for j, x in enumerate(c["f400"]):
            e.w32(F + 0xF400 + 4 * j, x)
        for j, x in enumerate(c["f46c"]):
            e.w32(F + 0xF46C + 4 * j, x)
        e.w32(F + 0xF2CC, len(c["trig"]))
        e.uc.mem_write(F + 0xF2D0, bytes(0x100))
        for k, tr in enumerate(c["trig"]):
            e.w32(F + 0xF2D0 + 8 * k, tr[0])
            e.w32(F + 0xF2D4 + 8 * k, tr[1])
        for k, ch in enumerate(c["charas"]):
            b = CH + 0xC8 * k
            for off, x in zip((0, 8, 0xC, 0x10, 0x44, 0x50, 0x68), ch):
                e.w32(b + off, x)
        e.w64(F + 0x9A68, CH + 0xC8 * c["player"])
        e.uc.mem_write(FCONST + 0xB, bytes([c["pid"]]))
        e.w32(F + 0xE9AC, c["e9ac"])
        st["cflags"] = list(c["cflags"])
        oi = -1
        for oi, o in enumerate(c["ops"]):
            st.update(op=o, oi=oi, calls=[], low=False, mw_i=0, main_i=0, scene_i=0)
            e.uc.mem_write(F + 0xDC35, bytes([o["lock"]]))
            op, a = o["op"], o["a"]
            if op in (4, 11, 18, 38, 39):
                k = min(max(a[1], 0), 9)
                ia = info_addr(a[0], k)
                args = {4: [ia], 11: [ia, a[2]], 18: [ia, a[2], a[3]], 38: [ia], 39: [ia]}[op]
            elif op == 3:
                args = [a[0], a[1], a[2], a[3], a[4]]
            elif op == 5:
                args = [a[0], a[2], a[3]]
            elif op == 6:
                args = [a[0], a[2], a[3], a[4]]
            elif op in (15, 16, 17):
                wa = WBLK + 12 * a[0]
                args = {15: [wa], 16: [wa, a[2], a[3]], 17: [wa]}[op]
            elif op == 23 or op == 40:
                args = [a[0], a[1]]
            elif op in (25, 26, 27, 28, 29, 30, 31, 32, 49):
                args = [DATA + DATA_SZ * a[0]]
            else:
                args = [a[0]]
            n0 = e.r32(F + 0xF2CC)
            try:
                raw = call(op, args)
            except RuntimeError:
                print("emu_event: case %d op %d %s %r" % (ci, oi, NAMES[op], a))
                if os.environ.get("EMU_DBG"):
                    t2 = e.r32(F + 0xF3D8) + e.r32(F + 0xF3F8)
                    for i in range(t2):
                        print("  stack %d count %d: %r" % (i, e.r32(CNT + 4 * i), [[e.r32(info_addr(i, k) + 4 * j) for j in range(7)] for k in range(10)]))
                    print("  ops so far:", [(x["op"], x["a"]) for x in c["ops"][:oi + 1]])
                    print("  calls:", st["calls"])
                raise
            if any(cl[0] == 1 for cl in st["calls"]):
                hits["overflow"] += 1
            if op == 36 and e.r32(F + 0xF2CC) > n0:
                hits["range_trig"] += 1
            if st["scene_i"] > SCENE_CAP:
                hits["scene_cap"] += 1
            if op in (13,):
                ret = (raw - WBLK) // 12
            elif op == 47:
                ret = (raw - DATA) // DATA_SZ
            elif op == 7:
                ret = -1 if raw == 0 else (raw - INFO) // 0x1C
            elif op in (8, 9, 10, 14, 15, 19, 20, 21, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 39, 40, 41):
                ret = s32(raw) & 1
            elif op in (35, 38, 43, 44, 45, 46, 48, 49, 50, 51, 53):
                ret = s32(raw)
            else:
                ret = 0
            if op == 38:
                if ret == 4:
                    hits["call"] += 1
                elif ret == 2:
                    hits["wait_set"] += 1
            if op == 53 and any(cl[0] == 2 for cl in st["calls"]):
                hits["result_call"] += 1
            if op == 39 and not ret:
                hits["wait_done"] += 1
            mine = snap(ret)
            theirs = read_snap(port)
            # A scene change right after a CALL leaves the caller's copy in state 4 (MoveEventScript's return
            # lands in the info it just pushed); the field re-inits on a scene change (InitEvent), so the game
            # never resumes it. Both sides normalise such infos back to state 1 after the snapshot.
            if e.r64(F + 0xF418):
                for i in range(e.r32(F + 0xF3D8) + e.r32(F + 0xF3F8)):
                    for k in range(min(e.r32(CNT + 4 * i), 10)):
                        if e.r32(info_addr(i, k) + 12) == 4:
                            e.w32(info_addr(i, k) + 12, 1)
                            hits["state4_fixup"] = hits.get("state4_fixup", 0) + 1
            n_snaps += 1
            tt = per.setdefault(op, [0, 0])
            tt[0] += 1
            if mine != theirs:
                tt[1] += 1
                mism += 1
                if mism <= 6:
                    print("emu_event: MISMATCH case %d op %d %s %r:" % (ci, oi, NAMES[op], a))
                    if mine[0] != theirs[0]:
                        if len(mine[0]) != len(theirs[0]):
                            print("   state length port %d emu %d" % (len(theirs[0]), len(mine[0])))
                        d = [(k, theirs[0][k], mine[0][k]) for k in range(min(len(mine[0]), len(theirs[0])))
                             if theirs[0][k] != mine[0][k]]
                        print("   state (index, port, emu): %r" % d[:12])
                    if mine[1] != theirs[1]:
                        print("   ret port %r emu %r" % (theirs[1], mine[1]))
                    if mine[2] != theirs[2]:
                        print("   calls: port %r\n          emu %r" % (theirs[2][:30], mine[2][:30]))
                break
        else:
            continue
        for _ in range(oi + 1, len(c["ops"])):
            read_snap(port)
    for op in sorted(per):
        print("emu_event: %-28s %6d ops, %d mismatches" % (NAMES[op], per[op][0], per[op][1]))
    for k, v in hits.items():
        print("emu_event: %s %d" % (k, v))
    for nm, (lo, hi) in RANGES.items():
        n = (hi - lo) // 4
        missing = [hex(x) for x in range(lo, hi, 4) if x not in seen]
        if os.environ.get("EMU_MISSING") and missing:
            print("emu_event: missing", nm, " ".join(missing))
        print("emu_event: coverage %-28s %d / %d instructions%s" % (nm, n - len(missing), n,
              (" (not run: %s)" % " ".join(missing[:12])) if missing else ""))
    print("emu_event: %d cases, %d operations, %d mismatches" % (len(cases), n_snaps, mism))
    return 1 if mism else 0


if __name__ == "__main__":
    sys.exit(main())
