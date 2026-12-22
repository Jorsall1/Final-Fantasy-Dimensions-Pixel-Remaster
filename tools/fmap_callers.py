#!/usr/bin/env python3
"""fmap_callers.py -- who reaches each function of libjniproxy.so (Milestone 114): the evidence for "no caller in 1.2.0".

Walks .text: direct calls and tail jumps (through the PLT too), addresses built by adrp + add or read from the GOT (function pointers),
and the relocations that put a function's address into data (vtables). A function's jumps into itself do not count.
Writes tools/parity/callers.txt: "<address> <pointer uses> <data uses> <callers' addresses, ? = code outside any symbol>".

usage: PYTHONPATH=<capstone, pyelftools> tools/fmap_callers.py [libjniproxy.so]     (needs capstone and pyelftools; run once)
"""
import bisect
import collections
import os
import re
import sys

from capstone import CS_ARCH_ARM64, CS_MODE_ARM, Cs
from elftools.elf.elffile import ELFFile
from elftools.elf.relocation import RelocationSection

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def main(argv):
    so = argv[1] if len(argv) > 1 else os.path.join(ROOT, "orig/android/lib/arm64-v8a/libjniproxy.so")
    elf = ELFFile(open(so, "rb"))
    ds = elf.get_section_by_name(".dynsym")
    size = {}
    for s in ds.iter_symbols():
        if s["st_value"] and s["st_info"]["type"] == "STT_FUNC":
            size.setdefault(s["st_value"], s["st_size"])
    starts = sorted(size)

    def owner(a):
        i = bisect.bisect_right(starts, a) - 1
        return starts[i] if i >= 0 and a < starts[i] + size[starts[i]] else None
    got, data = {}, collections.Counter()
    for sec in elf.iter_sections():
        if not isinstance(sec, RelocationSection):
            continue
        for r in sec.iter_relocations():
            if r["r_info_type"] == 1027:
                v = r["r_addend"]
            else:
                sym = ds.get_symbol(r["r_info_sym"])
                v = sym["st_value"] + r["r_addend"] if sym["st_value"] else 0
            got[r["r_offset"]] = v
            # (JUMP_SLOT 1026: the PLT; GLOB_DAT 1025: the GOT, counted where the code reads it)
            if v in size and r["r_info_type"] not in (1025, 1026):
                data[v] += 1
    md = Cs(CS_ARCH_ARM64, CS_MODE_ARM)
    md.skipdata = True
    plt, page, at = {}, 0, 0
    sec = elf.get_section_by_name(".plt")
    for i in md.disasm(sec.data(), sec["sh_addr"]):
        if i.mnemonic == "adrp":
            page, at = int(i.op_str.split("#")[1], 16), i.address
        elif i.mnemonic == "ldr":
            m = re.match(r"x17, \[x16(?:, #(0x[0-9a-f]+|\d+))?\]", i.op_str)
            if m:
                plt[at] = got.get(page + int(m[1] or "0", 0), 0)
    callers, refs = collections.defaultdict(set), collections.Counter()
    reg, last = {}, None
    sec = elf.get_section_by_name(".text")
    for i in md.disasm(sec.data(), sec["sh_addr"]):
        src = owner(i.address)
        if src != last:
            reg, last = {}, src
        if i.mnemonic in ("bl", "b") and i.op_str.startswith("#"):
            t = int(i.op_str[1:], 16)
            t = plt.get(t, t)
            if t in size and t != src:
                callers[t].add(src)
        elif i.mnemonic == "adrp":
            r, v = i.op_str.split(", #")
            reg[r] = int(v, 16)
        elif i.mnemonic in ("add", "ldr"):
            m = re.match(r"(x\d+), \[?(x\d+)(?:, #(0x[0-9a-f]+|\d+))?\]?$", i.op_str)
            if m and m[2] in reg:
                v = reg[m[2]] + int(m[3] or "0", 0)
                v = got.get(v) if i.mnemonic == "ldr" else v
                if v in size:
                    refs[v] += 1
    out = os.path.join(ROOT, "tools", "parity", "callers.txt")
    with open(out, "w") as f:
        f.write("# tools/fmap_callers.py: <address> <pointer uses> <data uses> <callers>\n")
        for a in starts:
            f.write("%x %d %d %s\n" % (a, refs[a], data[a], " ".join(sorted("%x" % c if c else "?" for c in callers[a]))))
    print("fmap_callers: %d functions, %d without any use" % (len(starts), sum(1 for a in starts if not callers[a] and not refs[a] and not data[a])))


if __name__ == "__main__":
    main(sys.argv)
