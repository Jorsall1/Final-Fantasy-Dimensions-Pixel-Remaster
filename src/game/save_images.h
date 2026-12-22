// save_images.h -- the members' pictures of the save list (Milestone 113): 120 shared texture slots with their use counts.
//
// Verified 1:1 against libjniproxy.so under unicorn (tools/parity/emu_title.py ops 100 / 101):
//   GameClass::ReadSaveSceneSlotImage(int, bool, bool, bool)  @ 0x3ecfbc..0x3ed558
//   GameClass::LoadSaveSceneSlotImage(int, int, int)          @ 0x3efef0..0x3f0058
//   GameClass::UpdateSaveInfoWidget(int)                      @ 0x3ed558..0x3ed7c4 (op 102)
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <array>
#include <cstdint>
#include <initializer_list>

namespace ffd::game::saveimg {

constexpr int32_t kImages = 120;       // 15 rows of 8 members
constexpr int32_t kFirstSlot = 0x188;  // MtxTextureManager's slots of them

struct State {
    std::array<int32_t, kImages> id{};    // GameClass+0x74784: the picture a texture holds (image | palette << 16 | 0x9000000)
    std::array<int32_t, kImages> uses{};  // +0x74964
    std::array<int32_t, kImages> key{};   // +0x74b44: the picture a place (row * 8 + member) shows, 0 none
    std::array<int32_t, kImages> at{};    // +0x74d24: its texture, -1 none
};

// A MEMBER_STATUS's look: +0x31, +0xb0 (its own costume is on), +0xb2 / +0xb4 that costume, +0xb6 / +0xb8 the usual one, +0xbb.
struct Look {
    int32_t b31 = 0, b0 = 0, b2 = 0, b4 = 0, b6 = 0, b8 = 0, bb = 0;
};

struct Slot {
    std::array<int32_t, 8> member{};  // the file's members (-1: none)
    std::array<Look, 8> look{};       // the file's records
    std::array<Look, 8> now{};        // the running game's record of the same member (+0x31, +0xb6, +0xb8 and +0xbb are taken over)
    int32_t anime = 1;                // [GameClass+0x4dea0] holds animation 9 of group 0
};

enum Fn : int32_t {
    kDispose = 1,   // (texture slot) PaletteCtrlClass::DisposeImage
    kRelease,       // (place) MtxAnmCtrl::Release
    kLoad,          // (image, palette, texture slot) "fldchr%d_%d_1.dat": is there a texture now?
    kAnimeData,     // (place) MtxAnmCtrl::SetAnimeData(group 0, animation 9)
    kImageList,     // (place, texture slot)
    kStart,         // (place) scale, SetAnimeID(0), Exec
};

class Host {
public:
    virtual ~Host() = default;
    virtual int32_t Call(Fn fn, std::initializer_list<int32_t> args) = 0;
};

// `one`: stop after a picture that was not loaded before (the list loads one a frame); `load`: may load. True: stopped.
bool ReadSaveSceneSlotImage(Host &h, State &s, Slot &f, int32_t slot, bool one, bool load);
int32_t LoadSaveSceneSlotImage(Host &h, State &s, int32_t id, int32_t image, int32_t palette);
// The picture a look shows (image, palette).
void LookPicture(const Look &l, int32_t *image, int32_t *palette);

// The file page's member list (MenuWidget [GameClass+0x7bf90]): eight rows in the box of layout record 0x2a, `count` of them used
// (the party's places, or up to the last member there is).
struct Panel {
    int32_t x = 0, y = 0, w = 0, h = 0;  // the list
    int32_t row_h = 0, count = 0;
    struct Row {
        int32_t member = 0;  // the file's place
        bool picture = false, on = false;
    };
    std::array<Row, 8> row{};
};
Panel UpdateSaveInfoWidget(const std::array<uint8_t, 8> &member, const int32_t box[4], int32_t party_max);

}  // namespace ffd::game::saveimg
