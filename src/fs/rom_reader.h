// rom_reader.h -- GameClass's big-endian reader over a buffer (GameClass+0x34448 the buffer, +0x34450 the place), as LoadMapInfo
// and LoadFormation read their files (Milestone 114).
//
// Verified 1:1 against libjniproxy.so under unicorn (tools/parity/emu_lib.py):
//   GameClass: SetRomRead 0x3dd954, CloseRomRead 0x3dd99c, RomReadByte 0x3e7298, RomReadUByte 0x3e0f48, RomReadBoolean 0x3eb05c,
//     RomReadShortBig 0x3dd968, RomReadIntBig 0x3e78f0, RomRead 0x3f2a34, RomReadSkip 0x3e72c4, GetRomPoint 0x3eb1f0
//
// The port's bound: a read past the end gives 0 and clears ok() (the original has no check).
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace ffd::fs {

class RomReader {
public:
    RomReader(const uint8_t *p, size_t n) : p_(p), n_(n) {}
    bool ok() const { return ok_; }
    // PARITY: VERIFIED GameClass::GetRomPoint @ 0x3eb1f0 (emu_lib)
    size_t pos() const { return pos_; }
    // PARITY: VERIFIED RomReadIntBig @ 0x3e78f0 / RomReadShortBig @ 0x3dd968 (emu_lib)
    uint32_t Be(int width) {
        if (width < 0 || width > 4 || !Need(static_cast<size_t>(width))) return 0;
        uint32_t v = 0;
        for (int i = 0; i < width; ++i) v = (v << 8) | p_[pos_++];
        return v;
    }
    // PARITY: VERIFIED RomReadUByte @ 0x3e0f48 / RomReadByte @ 0x3e7298 (emu_lib)
    uint8_t U8() { return static_cast<uint8_t>(Be(1)); }
    int8_t S8() { return static_cast<int8_t>(U8()); }
    // PARITY: VERIFIED RomReadBoolean @ 0x3eb05c (emu_lib)
    bool Bool() { return U8() != 0; }
    int16_t S16() { return static_cast<int16_t>(Be(2)); }
    uint32_t U32() { return Be(4); }
    // PARITY: VERIFIED RomReadSkip @ 0x3e72c4 (emu_lib)
    void Skip(size_t n) {
        if (Need(n)) pos_ += n;
    }
    // PARITY: VERIFIED RomRead(void *, int, int) @ 0x3f2a34 (emu_lib)
    bool Bytes(void *dst, size_t n) {
        if (n == 0) return ok_;  // empty vectors have a null data(): no memcpy
        if (!Need(n)) return false;
        std::memcpy(dst, p_ + pos_, n);
        pos_ += n;
        return true;
    }

private:
    bool Need(size_t n) {
        if (!ok_ || n > n_ - pos_) {
            ok_ = false;
            return false;
        }
        return true;
    }
    const uint8_t *p_;
    size_t n_, pos_ = 0;
    bool ok_ = true;
};

}  // namespace ffd::fs
