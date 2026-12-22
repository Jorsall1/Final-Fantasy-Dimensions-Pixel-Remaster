// item_data.cpp -- see item_data.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: GLUE views of the verified tables

#include "fs/item_data.h"

namespace ffd::fs {

namespace {

constexpr size_t kMagicFixed = 54;

// PARITY: GLUE-ADAPTER byte reader
uint32_t U32Le(const std::vector<uint8_t> &b, size_t o) {
    return o + 4 <= b.size() ? static_cast<uint32_t>(b[o] | (b[o + 1] << 8) | (b[o + 2] << 16) | (b[o + 3] << 24)) : 0;
}

// Walk a {pascal string, pascal string, fixed bytes} record list; returns the
// fixed part of each record (empty vector on a malformed section).
// PARITY: GLUE-ADAPTER section splitter
std::vector<const uint8_t *> Records(const std::vector<uint8_t> &b, size_t begin, size_t end, size_t fixed) {
    std::vector<const uint8_t *> out;
    if (begin + 2 > end || end > b.size()) return out;
    const int count = (b[begin] << 8) | b[begin + 1];
    size_t p = begin + 2;
    for (int i = 0; i < count; ++i) {
        if (p >= end) return {};
        p += 1 + b[p];
        if (p >= end) return {};
        p += 1 + b[p];
        if (p + fixed > end) return {};
        out.push_back(&b[p]);
        p += fixed;
    }
    return out;
}

}  // namespace

// The port's view of the verified ITEM_DATA / MAGIC_DATA records (ability::Tables: GameClass+0x25380, 0x60 bytes each /
// [GameClass+0x343c0], 0x58 bytes each).
// PARITY: GLUE-ADAPTER record fields of the VERIFIED LoadItemData table (emu_load)
void ItemTable::Load(const std::vector<uint8_t> &items, const std::vector<uint8_t> &magic) {
    items_.clear();
    const auto u16 = [](const uint8_t *p) { return p[0] | (p[1] << 8); };
    for (size_t i = 0; (i + 1) * 0x60 <= items.size(); ++i) {
        const uint8_t *r = &items[i * 0x60];
        ItemData it;
        it.id = static_cast<int>(i);
        it.kind = r[0x10];
        it.price = static_cast<int>(static_cast<uint32_t>(u16(r + 0x14)) | static_cast<uint32_t>(u16(r + 0x16)) << 16);
        it.power = r[0x38];
        it.accuracy = r[0x3a];
        it.magic_def = r[0x3c];
        it.magic_eva = r[0x3e];
        for (size_t k = 0; k < 5; ++k) it.stat_bonus[k] = static_cast<int16_t>(u16(r + 0x40 + 2 * k));
        if (it.kind == 0) {
            it.magic = 256 + r[0x1c];
            if ((static_cast<size_t>(it.magic) + 1) * 0x58 <= magic.size()) {
                const uint8_t *m = &magic[static_cast<size_t>(it.magic) * 0x58];
                const int amount = u16(m + 0x28) == 6 ? u16(m + 0x2a) * u16(m + 0x2c) : 0;
                if (u16(m + 0x22) == 1) it.effect.hp = amount;
                if (u16(m + 0x22) == 2) it.effect.mp = amount;
                it.effect.full = u16(m + 0x34) == 3;
                it.effect.revive = (m[0x40] & 0x80) != 0;
            }
        }
        items_.push_back(it);
    }
}

// PARITY: VERIFIED GameClass::LoadMagicData @ 0x3de088; emu_magic --magic-table
bool MagicTable::Parse(const std::vector<uint8_t> &b, std::string *error) {
    magic_.clear();
    links_.clear();
    {
        const size_t lb = U32Le(b, 0x28), le = U32Le(b, 0x2c);
        if (lb + 2 <= le && le <= b.size()) {
            const int n = static_cast<int16_t>((b[lb] << 8) | b[lb + 1]);
            for (int i = 0; i < n && lb + 2 + 4 * static_cast<size_t>(i) + 4 <= le; ++i) {
                const size_t o = lb + 2 + 4 * static_cast<size_t>(i);
                links_.emplace_back(static_cast<int16_t>((b[o] << 8) | b[o + 1]),
                                    static_cast<int16_t>((b[o + 2] << 8) | b[o + 3]));
            }
        }
    }
    const auto recs = Records(b, U32Le(b, 0x08), U32Le(b, 0x0c), kMagicFixed);
    if (recs.empty()) {
        if (error) *error = "boot_data.dat: bad magic section";
        return false;
    }
    for (size_t i = 0; i < recs.size(); ++i) {
        const uint8_t *m = recs[i];
        MagicData d;
        d.id = static_cast<int>(i);
        d.school = m[0];
        d.level = m[1];
        d.mp = m[7];
        d.effect = m[15];
        d.restore = m[16] == 2;
        d.formula = m[18];
        d.power = m[19];
        d.power2 = m[20];
        d.element = m[31];
        d.kind = m[16];
        d.source = m[17];
        d.flags = (m[35] << 8) | m[36];
        magic_.push_back(d);
    }
    return true;
}

// PARITY: GLUE-ADAPTER record lookup
const ItemData *ItemTable::Get(int id) const {
    if (id < 0 || static_cast<size_t>(id) >= items_.size() || items_[static_cast<size_t>(id)].kind < 0) return nullptr;
    return &items_[static_cast<size_t>(id)];
}

}  // namespace ffd::fs
