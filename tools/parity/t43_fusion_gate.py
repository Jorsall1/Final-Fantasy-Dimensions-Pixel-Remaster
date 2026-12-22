"""t43_fusion_gate.py -- T43 (Milestone 170): the original's +0xbc of each roster member after InitGameData + ReadStartData (the new game)
CheckInvokeFusion @ 0x3a2028 refuses a member whose +0xbc has 0x02; nothing but ReadStartData writes it (no event command).
usage: t43_fusion_gate.py <libjniproxy.so> <main.obb>"""
import sys

import emu_core, obb as obbmod
G = emu_core.GAME; ROSTER = G + 0x1A180; MEMBER = 0x4C4
so, obb_path = sys.argv[1], sys.argv[2]
e = emu_core.Emu(so)
assert e.boot(obb_path) == 1
real = obbmod.Obb(obb_path).read("chara_set.dat")
def load_file(emu):
    from unicorn.arm64_const import UC_ARM64_REG_X1
    ptr = e.alloc(len(real) + 16, real + bytes(16)); e.uc.reg_write(UC_ARM64_REG_X1, len(real)); return ptr
e.hook(e.syms["_ZN14MtxFileManager8LoadFileEPKc"], load_file)
e.hook(e.syms["_ZN10FieldClass16SetControlMemberEi"], lambda emu: 0)
e.hook(e.syms["_ZN9GameClass18ReadPlayerJobModelER13MEMBER_STATUSR10MtxAnmCtrliibbib"], lambda emu: 0)
e.hook(e.syms["_ZN16PaletteCtrlClass12DisposeImageEi"], lambda emu: 0)
e.stub("_Z12SetFixScreenb", 0)
name_tbl = e.r64(G + 0x213E0)
for k in range(24): e.w64(name_tbl + 8 * k, e.alloc(0x30))
e.call("_ZN9GameClass12InitGameDataEv", G)
e.call("_ZN9GameClass13ReadStartDataEv", G)
for m in range(24):
    rec = ROSTER + MEMBER * m
    print("orig member %d +0xbc %08x: F-abilities %s" % (m, e.r32(rec + 0xbc) & 0xffffffff, "never" if e.r32(rec + 0xbc) & 2 else "allowed"))
