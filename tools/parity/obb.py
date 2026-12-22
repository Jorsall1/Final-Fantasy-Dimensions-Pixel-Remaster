"""obb.py -- read files out of orig/android/assets/main.obb (the "FFDL" pack).

The layout is documented in src/fs/obb_archive.h: everything after the
4-byte magic is XORed with 0x14; block 0 is the directory (24-byte entries,
then a name table of u8 length + chars + NUL). The parity tools use it to
serve MtxFileManager::LoadFile under emulation (emu_core.Emu.boot).
"""
import struct

XOR = 0x14


class Obb:
    def __init__(self, path):
        self.f = open(path, "rb")
        head = self._read(0, 16)
        count = struct.unpack_from("<I", head, 8)[0]
        offs = struct.unpack("<%dI" % (count + 1), self._read(12, 4 * (count + 1)))
        b0 = offs[0]
        d = self._read(b0, 20)
        names_off, n = struct.unpack_from("<I", d, 8)[0], struct.unpack_from("<I", d, 16)[0]
        ents = self._read(b0 + 20, 24 * n)
        names = self._read(b0 + names_off, offs[1] - b0 - names_off)
        self.files = {}
        for i in range(n):
            name_off, size, _, block, off = struct.unpack_from("<IIIIQ", ents, 24 * i)
            ln = names[name_off]
            name = names[name_off + 1:name_off + 1 + ln].decode("latin-1")
            self.files[name] = (offs[block] + off, size)

    def _read(self, off, n):
        self.f.seek(off)
        raw = self.f.read(n)
        if off < 4:  # the magic is plain
            keep = 4 - off
            return raw[:keep] + bytes(b ^ XOR for b in raw[keep:])
        return bytes(b ^ XOR for b in raw)

    def read(self, name):
        off, size = self.files[name]
        return self._read(off, size)
