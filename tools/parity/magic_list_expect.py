"""magic_list_expect.py -- the Magic page's spell lists from the original (Milestone 165, PHASE2.md T33 (f) (3) (4)).

Runs libjniproxy.so under unicorn: LoadBootData (emu_core.boot), the new game's GameClass::InitGameData and ReadStartData on
main.obb's chara_set.dat (what the port's --scene field start begins from), then the port's test start in the port's order
(game/field_scene.cpp): GameClass::LearnMagicGlobal for each --magic id, LearnJob / ForgetJob for each --jobs id, then for each --job
MEMBER:JOB:LEVEL[:CURRENT] the job's level bytes (+0xd8 + job, +0xc4 + job) and GameClass::ChangeJob(MEMBER_STATUS &, job). Then for each
member: GameClass::CreateMemberMenuCommand(MEMBER_STATUS &) (what the Magic page's InitMenuMode calls: the member's spell commands,
GameClass+0x34430 count, [GameClass+0x34440] ids) and for each of those commands GameClass::MakeList_Mgc(member, command, 0) with
GameClass+0x175f8 (the menu mode) and FieldClass::IsTeleportEnabled as the port's log line names them. Prints each list as the port's
"menu: Magic list:" line does. The job models ChangeJob reads (ReadPlayerJobModel) and releases (DisposeImage) are pictures: answered 0.

usage: magic_list_expect.py <libjniproxy.so> <main.obb> <spec> <members, comma-separated> [mode] [teleport]
  spec: comma-separated, run in order: M<id> (LearnMagicGlobal), L<id> / F<id> (LearnJob / ForgetJob), J<member>:<job>:<level>[:<current>]
        (--job), C<slot>:<member>:<job> (the Job page's change: EquipTakeOffAll + ChangeJob), S<member> (SetEquipStrong), P<member> (print
        its lists now), or "-"; then the lists of <members> ("-": none)
prints: "magic_list: member <m> commands [ <ids> ]" and per command "magic_list: member <m> command <c> cols <n> (<rows> rows) [ id:bit ... ]"
"""
import sys

import emu_core
import obb as obbmod

G = emu_core.GAME
ROSTER = G + 0x1A180
MEMBER = 0x4C4
LIST = G + 0x17650


def main():
    so, obb_path, spec = sys.argv[1], sys.argv[2], sys.argv[3]
    members = [] if sys.argv[4] == "-" else [int(x) for x in sys.argv[4].split(",")]
    mode = int(sys.argv[5]) if len(sys.argv) > 5 else 3
    tele = int(sys.argv[6]) if len(sys.argv) > 6 else 0
    ops = [] if spec == "-" else spec.split(",")
    e = emu_core.Emu(so)
    if e.boot(obb_path) != 1:
        print("magic_list_expect: LoadBootData failed")
        return 1
    real = obbmod.Obb(obb_path).read("chara_set.dat")

    def load_file(emu):
        from unicorn.arm64_const import UC_ARM64_REG_X1
        ptr = e.alloc(len(real) + 16, real + bytes(16))
        e.uc.reg_write(UC_ARM64_REG_X1, len(real))
        return ptr
    e.hook(e.syms["_ZN14MtxFileManager8LoadFileEPKc"], load_file)
    e.hook(e.syms["_ZN10FieldClass16SetControlMemberEi"], lambda emu: 0)
    e.hook(e.syms["_ZN9GameClass18ReadPlayerJobModelER13MEMBER_STATUSR10MtxAnmCtrliibbib"], lambda emu: 0)
    e.hook(e.syms["_ZN16PaletteCtrlClass12DisposeImageEi"], lambda emu: 0)
    e.hook(e.syms["_ZN10FieldClass17IsTeleportEnabledEv"], lambda emu: tele)
    e.stub("_Z12SetFixScreenb", 0)
    name_tbl = e.r64(G + 0x213E0)
    for k in range(24):
        e.w64(name_tbl + 8 * k, e.alloc(0x30))
    e.call("_ZN9GameClass12InitGameDataEv", G)
    e.call("_ZN9GameClass13ReadStartDataEv", G)
    e.w32(G + 0x175F8, mode)

    def show(m):
        rec = ROSTER + MEMBER * m
        e.call("_ZN9GameClass23CreateMemberMenuCommandER13MEMBER_STATUS", G, rec)
        n = e.r32(G + 0x34430)
        base = e.r64(G + 0x34440)
        cmds = [e.r32(base + 4 * k) for k in range(min(n, 64))]
        print("magic_list: member %d commands [%s ]" % (m, "".join(" %d" % c for c in cmds)))
        for c in cmds:
            e.call("_ZN9GameClass12MakeList_MgcER13MEMBER_STATUSib", G, rec, c, 0)
            cols, rows = e.r32(LIST), e.r32(LIST + 4)
            ids = []
            for k in range(min(rows, 64)):
                w = e.r32(LIST + (0x1856C - 0x17650) + 4 * (k >> 5)) & 0xFFFFFFFF
                ids.append(" %d:%d" % (e.r32(LIST + (0x1766C - 0x17650) + 4 * k), (w >> (k & 31)) & 1))
            print("magic_list: member %d command %d cols %d (%d rows) [%s ]" % (m, c, cols, rows, "".join(ids)))

    # (the ops in the order given: the port's test start is --magic, --jobs, then each --job; then the pad's job changes and the pages shown)
    for o in ops:
        if o[0] == "M":
            e.call("_ZN9GameClass16LearnMagicGlobalEi", G, int(o[1:]))
        elif o[0] in "LF":
            e.call("_ZN9GameClass8LearnJobEi" if o[0] == "L" else "_ZN9GameClass9ForgetJobEi", G, int(o[1:]))
        elif o[0] == "J":
            x = [int(v) for v in o[1:].split(":")]
            rec = ROSTER + MEMBER * x[0]
            e.uc.mem_write(rec + 0xD8 + x[1], bytes([x[2] & 0xFF]))
            if len(x) > 3 and x[3] >= 0:
                e.uc.mem_write(rec + 0xC4 + x[1], bytes([x[3] & 0xFF]))
            e.call("_ZN9GameClass9ChangeJobER13MEMBER_STATUSi", G, rec, x[1])
        elif o[0] == "C":  # the Job page's change (JobFunc's confirm: MenuClass::EquipTakeOffAll(slot), InitMenuMode(2): ChangeJob)
            slot, m, job = (int(v) for v in o[1:].split(":"))
            e.call("_ZN9MenuClass15EquipTakeOffAllEi", G + 0x34460, slot)
            e.call("_ZN9GameClass9ChangeJobER13MEMBER_STATUSi", G, ROSTER + MEMBER * m, job)
        elif o[0] == "S":  # the "optimal equipment" dialog's yes (MenuClass::SetEquipStrong)
            e.call("_ZN9MenuClass14SetEquipStrongEP13MEMBER_STATUS", G + 0x34460, ROSTER + MEMBER * int(o[1:]))
        elif o[0] == "P":  # the Magic page on a member
            show(int(o[1:]))
    for m in members:
        show(m)
    return 0


if __name__ == "__main__":
    sys.exit(main())
