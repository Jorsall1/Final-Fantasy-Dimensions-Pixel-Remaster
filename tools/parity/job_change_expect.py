"""job_change_expect.py -- the job_change replay's expectations from the original (Milestone 90).

Runs libjniproxy.so under unicorn: LoadBootData (emu_core.boot), the new game's GameClass::InitGameData and
GameClass::ReadStartData on main.obb's chara_set.dat, then what the Job page does when member 0 (Sol, party slot 0)
changes to job JOB: GameClass::LearnJob for the --jobs ids (GameClass+0x21524 bits), MenuClass::EquipTakeOffAll(0)
(JobFunc @ 0x3fcd7c's confirm) and GameClass::ChangeJob(MEMBER_STATUS &, JOB) (InitMenuMode(2) @ 0x3f718c). Prints the
record the port's "menu: Sol job ..." line must show (HP / max HP, MP / max MP, the job stats +0x1dc..+0x1ec, the set
slot count +0x302) and the equipment MenuClass::SetEquipStrong then puts on (the Equip page's optimum).

usage: job_change_expect.py <libjniproxy.so> <main.obb> <job> <learned jobs, comma-separated>
"""
import struct
import sys

import emu_core
import obb as obbmod

G = emu_core.GAME
MEMBER = 0x4C4
ROSTER = G + 0x1A180


def main():
    so, obb_path, job = sys.argv[1], sys.argv[2], int(sys.argv[3])
    learned = [int(x) for x in sys.argv[4].split(",")] if len(sys.argv) > 4 else []
    e = emu_core.Emu(so)
    if e.boot(obb_path) != 1:
        print("job_change_expect: LoadBootData failed")
        return 1
    real = obbmod.Obb(obb_path).read("chara_set.dat")

    def load_file(emu):
        from unicorn.arm64_const import UC_ARM64_REG_X1
        ptr = e.alloc(len(real) + 16, real + bytes(16))
        e.uc.reg_write(UC_ARM64_REG_X1, len(real))
        return ptr
    e.hook(e.syms["_ZN14MtxFileManager8LoadFileEPKc"], load_file)
    e.hook(e.syms["_ZN10FieldClass16SetControlMemberEi"], lambda emu: 0)
    e.stub("_Z12SetFixScreenb", 0)
    name_tbl = e.r64(G + 0x213E0)
    for k in range(24):
        e.w64(name_tbl + 8 * k, e.alloc(0x30))
    e.call("_ZN9GameClass12InitGameDataEv", G)
    e.call("_ZN9GameClass13ReadStartDataEv", G)
    for j in learned:
        e.call("_ZN9GameClass8LearnJobEi", G, j)
    m = ROSTER  # member 0 (Sol), party 0 slot 0 after InitGameData
    equip = [struct.unpack("<h", bytes(e.uc.mem_read(m + 0x4E + 2 * k, 2)))[0] for k in range(5)]
    busy = e.call("_ZN9MenuClass15EquipTakeOffAllEi", G + 0x34460, 0) & 0xFF
    ok = e.call("_ZN9GameClass9ChangeJobER13MEMBER_STATUSi", G, m, job) & 0xFF
    r32 = lambda off: e.r32(m + off)
    stats = "/".join(str(r32(0x1DC + 4 * k)) for k in range(5))
    print("job_change: job %d (ChangeJob %d, take-off busy %d) HP %d/%d MP %d/%d stats %s slots %d" % (
        e.uc.mem_read(m + 0x34, 1)[0], ok, busy, r32(0x118), r32(0x1F0), r32(0x11C), r32(0x1F4), stats,
        struct.unpack("<h", bytes(e.uc.mem_read(m + 0x302, 2)))[0]))
    print("job_change: equipment before %s after %s" % (
        equip, [struct.unpack("<h", bytes(e.uc.mem_read(m + 0x4E + 2 * k, 2)))[0] for k in range(5)]))
    # AbilityFunc's back (+0x3d0 != +0x12c & 7: the equippable kinds changed) -> InitMenuMode(5) with +0x44 == 3:
    # MenuClass::SetEquipStrong(MEMBER_STATUS *) (0x3f73fc).
    strong = e.call("_ZN9MenuClass14SetEquipStrongEP13MEMBER_STATUS", G + 0x34460, m) & 0xFF
    print("job_change: optimum %d equipment %s HP %d/%d" % (
        strong, [struct.unpack("<h", bytes(e.uc.mem_read(m + 0x4E + 2 * k, 2)))[0] for k in range(5)], r32(0x118),
        r32(0x1F0)))
    # The Ability page reopened on the member (InitMenuMode(2) -> MenuClass::CreateSelectAbilityList).
    e.call("_ZN9MenuClass23CreateSelectAbilityListEP13MEMBER_STATUS", G + 0x34460, m)
    print("job_change: ability page %d abilities, %d slots" % (
        e.r32(G + 0x21528), struct.unpack("<h", bytes(e.uc.mem_read(m + 0x302, 2)))[0]))
    return 0


if __name__ == "__main__":
    sys.exit(main())
