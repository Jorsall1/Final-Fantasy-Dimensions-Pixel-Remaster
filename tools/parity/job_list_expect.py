"""job_list_expect.py -- the Job page's list from the original (Milestone 164, PHASE2.md T33 (e)).

Runs libjniproxy.so under unicorn: LoadBootData (emu_core.boot), the new game's GameClass::InitGameData and ReadStartData on
main.obb's chara_set.dat (the records the event sweep's "zero" item starts from), then GameClass::LearnJob / ForgetJob in the
order the script's JOB_CONTROL lines ran, then for each member MenuClass::CreateJobList(MEMBER_STATUS *) (0x3f907c, what the Job
page's InitMenuMode(1) calls) and prints the list it leaves at MenuClass +0x370 (+0x3c0 entries). The job models it reads
(GameClass::ReadPlayerJobModel) and releases (PaletteCtrlClass::DisposeImage) are pictures: answered 0.

usage: job_list_expect.py <libjniproxy.so> <main.obb> <ops: L<id> / F<id>, comma-separated or "-"> <members, comma-separated>
prints: "job_list: member <m> [ <ids> ]" (the port's "menu: Job page: <name> (<n> jobs) [ <ids> ]")
"""
import sys

import emu_core
import obb as obbmod

G = emu_core.GAME
MENU = G + 0x34460
ROSTER = G + 0x1A180
MEMBER = 0x4C4


def main():
    so, obb_path = sys.argv[1], sys.argv[2]
    ops = [] if sys.argv[3] == "-" else sys.argv[3].split(",")
    members = [int(x) for x in sys.argv[4].split(",")]
    e = emu_core.Emu(so)
    if e.boot(obb_path) != 1:
        print("job_list_expect: LoadBootData failed")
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
    e.stub("_Z12SetFixScreenb", 0)
    name_tbl = e.r64(G + 0x213E0)
    for k in range(24):
        e.w64(name_tbl + 8 * k, e.alloc(0x30))
    e.call("_ZN9GameClass12InitGameDataEv", G)
    e.call("_ZN9GameClass13ReadStartDataEv", G)
    for o in ops:
        e.call("_ZN9GameClass8LearnJobEi" if o[0] == "L" else "_ZN9GameClass9ForgetJobEi", G, int(o[1:]))
    for m in members:
        e.call("_ZN9MenuClass13CreateJobListEP13MEMBER_STATUS", MENU, ROSTER + MEMBER * m)
        n = e.r32(MENU + 0x3C0)
        ids = [e.r32(MENU + 0x370 + 4 * k) for k in range(min(n, 20))]
        print("job_list: member %d [%s ]" % (m, "".join(" %d" % i for i in ids)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
