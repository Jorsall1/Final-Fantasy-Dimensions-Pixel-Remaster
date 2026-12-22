// save_images.cpp -- see save_images.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: VERIFIED emu_title (tools/parity/emu_title.py: unicorn, every call in order and the tables)

#include "game/save_images.h"

#include <cstddef>

namespace ffd::game::saveimg {

namespace {

// The texture that holds `id` (one more use), -1 none.
int32_t Use(State &s, int32_t id) {
    for (size_t k = 0; k < s.id.size(); ++k)
        if (s.uses[k] >= 1 && s.id[k] == id) {
            ++s.uses[k];
            return static_cast<int32_t>(k);
        }
    return -1;
}

// ReleaseSaveSceneSlotImage, inlined by its callers.
void Unuse(Host &h, State &s, int32_t id) {
    for (size_t k = 0; k < s.id.size(); ++k) {
        if (s.uses[k] < 1 || s.id[k] != id || --s.uses[k] > 0) continue;
        h.Call(kDispose, {kFirstSlot + static_cast<int32_t>(k)});
        s.id[k] = -1;
    }
}

void Clear(Host &h, State &s, size_t place) {
    Unuse(h, s, s.id[static_cast<size_t>(s.at[place])]);
    h.Call(kRelease, {static_cast<int32_t>(place)});
    s.at[place] = -1;
    s.key[place] = 0;
}

}  // namespace

void LookPicture(const Look &l, int32_t *image, int32_t *palette) {
    *image = static_cast<int16_t>(l.b0 ? l.b2 : l.b6);
    *palette = l.b0 ? l.b4 : l.b8;
}

int32_t LoadSaveSceneSlotImage(Host &h, State &s, int32_t id, int32_t image, int32_t palette) {
    if (const int32_t k = Use(s, id); k >= 0) return k;
    size_t k = 0;
    while (k < s.uses.size() && s.uses[k] > 0) ++k;
    if (k == s.uses.size()) return -1;
    if (h.Call(kLoad, {image, palette, kFirstSlot + static_cast<int32_t>(k)})) {
        s.id[k] = id;
        s.uses[k] = 1;
    }
    return static_cast<int32_t>(k);
}

bool ReadSaveSceneSlotImage(Host &h, State &s, Slot &f, int32_t slot, bool one, bool load) {
    for (size_t j = 0; j < 8; ++j) {
        const int32_t place = slot % 15 * 8 + static_cast<int32_t>(j);
        const size_t n = static_cast<size_t>(place);
        if (f.member[j] == -1) {
            if (s.at[n] >= 0) Clear(h, s, n);
            continue;
        }
        Look &l = f.look[j];
        l.b6 = f.now[j].b6, l.b8 = f.now[j].b8;
        l.b31 = f.now[j].b31, l.bb = f.now[j].bb;
        int32_t image = 0, palette = 0;
        LookPicture(l, &image, &palette);
        const int32_t id = static_cast<int32_t>(static_cast<uint32_t>(image) | static_cast<uint32_t>(palette) << 16 | 0x9000000u);
        if (s.key[n] != 0 && s.key[n] == id) continue;
        if (s.key[n] != 0) Clear(h, s, n);
        int32_t k = Use(s, id);
        if (k < 0) {
            if (!load) continue;
            k = LoadSaveSceneSlotImage(h, s, id, image, palette);
            if (k >= 0) {  // (the original reads the file a second time)
                if (h.Call(kLoad, {image, palette, kFirstSlot + k}) && f.anime) h.Call(kAnimeData, {place});
                h.Call(kImageList, {place, kFirstSlot + k});
            }
        } else {
            if (f.anime) h.Call(kAnimeData, {place});
            h.Call(kImageList, {place, kFirstSlot + k});
        }
        h.Call(kStart, {place});
        s.key[n] = id;
        s.at[n] = k;
        // (k = -1: the word before the counts, the last texture's id)
        if (one && (k >= 0 ? s.uses[static_cast<size_t>(k)] : s.id.back()) == 1) return true;
    }
    return false;
}

Panel UpdateSaveInfoWidget(const std::array<uint8_t, 8> &member, const int32_t box[4], int32_t party_max) {
    Panel p;
    p.x = box[0] + 3, p.y = box[1] + 3, p.w = box[2] - 6, p.h = box[3] - 6;
    p.row_h = p.h / party_max;
    p.count = party_max;
    for (int32_t i = 0; i < 8; ++i) {
        const bool there = member[static_cast<size_t>(i)] != 0xff;
        p.row[static_cast<size_t>(i)] = {i, there, i < party_max};
        if (there && i + 1 >= p.count) p.count = i + 1;
    }
    return p;
}

}  // namespace ffd::game::saveimg
