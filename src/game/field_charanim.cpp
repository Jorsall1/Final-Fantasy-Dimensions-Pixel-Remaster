// field_charanim.cpp -- FieldClass's chara anime / image helpers (Milestone 78); see field_charanim.h for the
// address list.
// PARITY-FILE: VERIFIED emu_charact (tools/parity/emu_charact.py ops 82..99 + op 81: unicorn op-sequence cases)
//
// This software may be modified and distributed under the terms of the MIT license.
#include "game/field_charanim.h"

#include <cstring>

namespace ffd::game::fieldchr {

bool g_anim_canary = false;

namespace {

// 0x318d18: action -> anime type (the index is the chara's +0x78, unchecked; actions are 0..9).
constexpr int32_t kActionAnime[10] = {0, 1, 2, 1, 1, 4, 3, 2, 2, 5};

int32_t Add(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) + static_cast<uint32_t>(b)); }
int32_t Sub(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) - static_cast<uint32_t>(b)); }
int32_t Mul(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) * static_cast<uint32_t>(b)); }
int32_t Max(int32_t a, int32_t b) { return a > b ? a : b; }  // MATH_MAX

// `add w8, w0, #3; cmp w0, #0; csel lt; and #~3`: w0 rounded toward zero to a multiple of 4.
int32_t Trunc4(int32_t v) { return static_cast<int32_t>(static_cast<uint32_t>(v < 0 ? Add(v, 3) : v) & ~3u); }

Chara &C(State &s, int32_t k) { return s.c[static_cast<size_t>(k)]; }
AnimCtrl &Anim(State &s, const Chara &c) { return s.anim[static_cast<size_t>(c.at(0x50))]; }

// The anime speed: field_constant byte +0x4a + the chara's +0x2c, * 1/16 (ucvtf, fmul 0x3d800000).
uint32_t AnimeSpeedBits(const State &s, const Chara &c) {
    const float sp = static_cast<float>(s.fconst[static_cast<int64_t>(c.at(0x2c)) + 0x4a]) * 0.0625f;
    uint32_t b = 0;
    std::memcpy(&b, &sp, 4);
    return b;
}

// RemoveCharaImageInfo's body (also inlined twice in LoadCharaImage): one reference less on the chara's info; the
// last one frees it (image -1, palette 0) and disposes texture slot index + 0x2c.
void DropImageInfo(AnimHost &h, State &s, const Chara &c) {
    ImageInfo &in = CharaImageInfo(s, c.at(0x04));
    in.refs = Sub(in.refs, 1);
    const int32_t v[4] = {c.at(0x04), in.image, in.palette, in.refs};
    h.SprintfN("RemoveCharaImageInfo() index=%d imageID=%d paletteID=%d ref-count=%d", v, 4);
    if (in.refs != 0) return;
    in.image = -1;
    in.palette = 0;
    h.DisposeImage(Add(c.at(0x04), 0x2c));
}

ImageInfo g_oob;  // CharaImageInfo's scratch entry for an index outside the table

}  // namespace

// PARITY: VERIFIED FieldClass::GetCharaImageInfo @ 0x3b64d4 as a reference (emu_charact: 12-byte records from
// FieldClass+0x9a78)
ImageInfo &CharaImageInfo(State &s, int32_t i) {
    if (i < 0 || i >= kCharaMax) {
        g_oob = ImageInfo{};
        return g_oob;
    }
    return s.img[static_cast<size_t>(i)];
}

// PARITY: VERIFIED FieldClass::CharaAnimeTypeToDir @ 0x3b6464..0x3b6494 (emu_charact op 82)
int32_t CharaAnimeTypeToDir(int32_t type) {
    const int32_t v = Max(Sub(type, 1), 0);
    return Sub(v, Trunc4(v));
}

// PARITY: VERIFIED FieldClass::CharaAnimeTypeToTop @ 0x3b6494..0x3b64d4 (emu_charact op 83)
int32_t CharaAnimeTypeToTop(int32_t type) {
    const int32_t v = Max(Sub(type, 1), 0);
    return Add(type, Sub(Trunc4(v), v));
}

// PARITY: VERIFIED FieldClass::GetCharaImageInfo @ 0x3b64d4..0x3b64e8 (emu_charact op 84; smaddl i * 12)
int32_t GetCharaImageInfo(int32_t i) { return static_cast<int32_t>(static_cast<int64_t>(i) * 12); }

// PARITY: VERIFIED FieldClass::GetCharaAnimeTypeTop(int*) @ 0x3ba1f4..0x3ba290 (emu_charact op 85)
int32_t GetCharaAnimeTypeTop(const State &s, int32_t k) {
    const Chara &c = s.c[static_cast<size_t>(k)];
    const int32_t t = kActionAnime[c.at(0x78)];
    if (static_cast<uint32_t>(Sub(t, 2)) < 3) return s.anime_tbl[Add(Add(t, Mul(c.at(0x9c), 9)), 2)];
    if (t == 5) return c.at(0xb4);
    if (t != 1) return 0;
    const int32_t b = c.at(0xb0);
    const int32_t v = Max(Sub(b, 1), 0);
    return Add(b, Sub(Trunc4(v), v));
}

// PARITY: VERIFIED FieldClass::GetCharaAnimeTypeOffset(int*) @ 0x3ba290..0x3ba2e8 (emu_charact op 86)
int32_t GetCharaAnimeTypeOffset(const State &s, int32_t k) {
    const Chara &c = s.c[static_cast<size_t>(k)];
    const int32_t t = kActionAnime[c.at(0x78)];
    if (static_cast<uint32_t>(Sub(t, 1)) < 3)
        return s.anime_tbl[static_cast<int64_t>(c.at(0x9c)) * 9 + static_cast<int64_t>(c.at(0x60)) + 7];
    if (t == 4) return c.at(0x80);
    return 0;
}

// PARITY: VERIFIED FieldClass::GetCharaAnimeTypeTop(int, int) @ 0x3ba3b8..0x3ba3d4 (emu_charact op 89)
int32_t GetCharaAnimeTypeTop(const State &s, int32_t set, int32_t i) {
    return s.anime_tbl[Add(Add(Mul(set, 9), i), 2)];
}

// PARITY: VERIFIED FieldClass::GetCharaAnimeTypeOffset(int, int) @ 0x3ba3d4..0x3ba3f0 (emu_charact op 90)
int32_t GetCharaAnimeTypeOffset(const State &s, int32_t set, int32_t i) {
    return s.anime_tbl[Add(Add(Mul(set, 9), i), 7)];
}

// PARITY: VERIFIED FieldClass::CharaActionToAnimeAction @ 0x3ba3a8..0x3ba3b8 (emu_charact op 88)
int32_t CharaActionToAnimeAction(int32_t action) { return kActionAnime[action]; }

// PARITY: VERIFIED FieldClass::SetCharaAnime @ 0x3ba2e8..0x3ba3a8 (emu_charact op 87): not while anime-locked
// (0x200); a new id restarts the anime control (frame 0, kept with flag 0x10) at the chara's speed.
void SetCharaAnime(State &s, int32_t k, int32_t base, int32_t offset) {
    Chara &c = C(s, k);
    if (c.at(kFlags) & 0x200) return;
    const int32_t id = Add(offset, base);
    if (c.at(0x1c) != id) {
        AnimCtrl &a = Anim(s, c);
        const uint32_t frame = a.f88();
        a.set_id(id);
        a.set_f88(0);
        a.set_f94(AnimeSpeedBits(s, c));
        if (c.at(kFlags) & 0x10) a.set_f88(frame);
    }
    c.at(0xa0) = base;
    c.at(0x1c) = id;
}

// PARITY: VERIFIED FieldClass::SetCharaAnimeControl @ 0x3bae84..0x3baf70 (emu_charact op 91): the anime data
// block +0xac (1 when it is not below the block count), the texture slot +4 + 0x2c, the anime id +0x1c (frame 0) and
// the speed. App::setMemoryListType(1) / resetMemoryListType bracket it (an allocator tag: no state here).
void SetCharaAnimeControl(AnimHost &h, State &s, int32_t k) {
    const Chara &c = C(s, k);
    const int32_t n = h.AnimeDataWord(0);
    const int32_t block = c.at(0xac) < n ? c.at(0xac) : 1;
    const int32_t offset = h.AnimeDataWord(Add(block, 1));
    const int32_t slot = c.at(0x50);
    h.SetAnimeData(slot, offset);
    h.SetImageList(slot, 0, h.GetTexture(Add(c.at(0x04), 0x2c)));
    AnimCtrl &a = Anim(s, c);
    a.set_id(c.at(0x1c));
    a.set_f88(0);
    a.set_f94(AnimeSpeedBits(s, c));
}

// PARITY: VERIFIED FieldClass::LoadMap @ 0x3b2244..0x3b2328 (emu_fdraw op 6): after SetControlMember, every chara
// in use (+0 != -1) gets its animator again -- SetAnimeData with the block +0xac (1 when not below the block count),
// SetImageList(0, GetTexture(+4 + 0x2c)), SetAnimeID(+0x1c) (frame 0) and the speed field_constant[+0x2c + 0x4a] / 16.
// App::setMemoryListType(1) / resetMemoryListType bracket each (an allocator tag: no state here).
void LoadMapCharaAnime(AnimHost &h, State &s) {
    for (Chara &c : s.c) {
        if (c.at(0) == -1) continue;
        const int32_t n = h.AnimeDataWord(0);
        const int32_t block = c.at(0xac) < n ? c.at(0xac) : 1;
        const int32_t offset = h.AnimeDataWord(Add(block, 1));
        const int32_t slot = c.at(0x50);
        h.SetAnimeData(slot, offset);
        h.SetImageList(slot, 0, h.GetTexture(Add(c.at(0x04), 0x2c)));
        AnimCtrl &a = Anim(s, c);
        a.set_id(c.at(0x1c));
        a.set_f88(0);
        a.set_f94(AnimeSpeedBits(s, c));
    }
}

// PARITY: VERIFIED FieldClass::UpdateCharaAnimeChanged @ 0x3bdc98..0x3bdd74 (emu_charact op 92): flag 0x8000 when the
// chara's image info differs from its own look -- the map event's bytes 0x2b / 0x2d, or for the player the control
// member's +0xb6 / +0xb8.
void UpdateCharaAnimeChanged(AnimHost &h, State &s, int32_t k) {
    Chara &c = C(s, k);
    int32_t image = 0, palette = 0;
    if (s.player != k) {
        const uint8_t *d = h.MapEventData(h.EventIDToIndex(c.at(kId)));  // GetEventData: [+0xf3e0][i]
        image = d[0x2b];
        palette = d[0x2d];
    } else {
        const MemberLook m = h.PartyMemberLook(h.ControlMemberPos());
        image = m.image;
        palette = m.palette;
    }
    const ImageInfo &in = CharaImageInfo(s, c.at(0x04));
    if (in.image == image && in.palette == palette)
        c.at(kFlags) = static_cast<int32_t>(static_cast<uint32_t>(c.at(kFlags)) & 0xffff7fffu);
    else
        c.at(kFlags) = c.at(kFlags) | 0x8000;
}

// PARITY: VERIFIED FieldClass::LoadCharaImage(int*, int, int) @ 0x3bc3dc..0x3bc644 (emu_charact op 93): a loaded
// (image, palette) pair is shared (one more reference; the chara's old info loses one), else the first free info
// takes it (one reference) and the texture loads into slot index + 0x2c.
void LoadCharaImage(AnimHost &h, State &s, int32_t k, int32_t image, int32_t palette) {
    Chara &c = C(s, k);
    const int32_t found = GetCharaImageInfoID(s, image, palette);
    if (found >= 0) {
        if (c.at(0x04) == found) {
            const int32_t v[3] = {found, image, palette};
            h.SprintfN("LoadCharaImage() recycle. index=%d imageID=%d paletteID=%d", v, 3);
            return;
        }
        ImageInfo &in = s.img[static_cast<size_t>(found)];
        if (!g_anim_canary) in.refs = Add(in.refs, 1);
        if (c.at(0x04) != -1) DropImageInfo(h, s, c);
        c.at(0x04) = found;
        const int32_t v[4] = {found, in.image, in.palette, in.refs};
        h.SprintfN("LoadCharaImage() recycle. index=%d imageID=%d paletteID=%d ref-count=%d", v, 4);
        return;
    }
    if (c.at(0x04) != -1) {
        DropImageInfo(h, s, c);
        c.at(0x04) = -1;
    }
    const int32_t e = GetEmptyCharaImageInfoID(s);
    c.at(0x04) = e;
    ImageInfo &in = CharaImageInfo(s, e);
    in.image = image;
    in.palette = palette;
    in.refs = 1;
    const int32_t v[4] = {e, image, palette, 1};
    h.SprintfN("LoadCharaImage() load. index=%d imageID=%d paletteID=%d ref-count=%d", v, 4);
    h.LoadCharaTexture(e, image, palette);
}

// PARITY: VERIFIED FieldClass::GetCharaImageInfoID @ 0x3bc6c0..0x3bc708 (emu_charact op 94)
int32_t GetCharaImageInfoID(const State &s, int32_t image, int32_t palette) {
    for (int32_t i = 0; i < kCharaMax; ++i)
        if (s.img[static_cast<size_t>(i)].image == image && s.img[static_cast<size_t>(i)].palette == palette) return i;
    return -1;
}

// PARITY: VERIFIED FieldClass::GetEmptyCharaImageInfoID @ 0x3bc708..0x3bc73c (emu_charact op 95)
int32_t GetEmptyCharaImageInfoID(const State &s) {
    for (int32_t i = 0; i < kCharaMax; ++i)
        if (s.img[static_cast<size_t>(i)].image == -1) return i;
    return -1;
}

// PARITY: VERIFIED FieldClass::AddCharaImageInfo @ 0x3bc73c..0x3bc848 (emu_charact op 96): one more reference on a
// loaded pair, else the first free info (one reference); -1 when the table is full.
int32_t AddCharaImageInfo(AnimHost &h, State &s, int32_t image, int32_t palette) {
    const char *fmt = "AddCharaImageInfo() index=%d imageID=%d paletteID=%d ref-count=%d";
    const int32_t found = GetCharaImageInfoID(s, image, palette);
    if (found >= 0) {
        ImageInfo &in = s.img[static_cast<size_t>(found)];
        in.refs = Add(in.refs, 1);
        const int32_t v[4] = {found, in.image, in.palette, in.refs};
        h.SprintfN(fmt, v, 4);
        return found;
    }
    const int32_t e = GetEmptyCharaImageInfoID(s);
    if (e < 0) return -1;
    ImageInfo &in = s.img[static_cast<size_t>(e)];
    in.image = image;
    in.palette = palette;
    in.refs = 1;
    const int32_t v[4] = {e, image, palette, 1};
    h.SprintfN(fmt, v, 4);
    return e;
}

// PARITY: VERIFIED FieldClass::RemoveCharaImageInfo @ 0x3bc848..0x3bc8e4 (emu_charact op 97; +4 is kept)
void RemoveCharaImageInfo(AnimHost &h, State &s, int32_t k) { DropImageInfo(h, s, C(s, k)); }

// PARITY: VERIFIED FieldClass::ReleaseCharaImage @ 0x3b0118..0x3b018c (emu_charact op 98): every texture slot
// 0x2c..0x6b disposed, every info freed (image -1), every chara's +4 = -1 and flag 0x8000 off.
void ReleaseCharaImage(AnimHost &h, State &s) {
    for (int32_t i = 0; i < kCharaMax; ++i) {
        h.DisposeImage(Add(i, 0x2c));
        s.img[static_cast<size_t>(i)].image = -1;
        Chara &c = s.c[static_cast<size_t>(i)];
        c.at(0x04) = -1;
        c.at(kFlags) = static_cast<int32_t>(static_cast<uint32_t>(c.at(kFlags)) & 0xffff7fffu);
    }
}

// PARITY: VERIFIED FieldClass::ReloadEventDataOfChara @ 0x3bc64c..0x3bc6c0 (emu_charact op 99)
void ReloadEventDataOfChara(AnimHost &h, State &s, const uint8_t *data) {
    const int32_t id = GetBuffToWord(data, 0);
    int32_t k = -1;
    for (int32_t i = 0; i < kCharaMax && k < 0; ++i)
        if (s.c[static_cast<size_t>(i)].at(kId) == id) k = i;
    const int32_t image = GetBuffToWord(data, 0x2b);
    if (k < 0) return;  // the original passes NULL on (generator: the ID is loaded)
    LoadCharaImage(h, s, k, image, data[0x2d]);
}

}  // namespace ffd::game::fieldchr
