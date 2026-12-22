// field_charanim.h -- FieldClass's chara anime / image helpers (Milestone 78): the anime type math
// (CharaAnimeTypeToTop / Dir, GetCharaAnimeTypeTop / Offset, CharaActionToAnimeAction, SetCharaAnime), the anime
// control setup (SetCharaAnimeControl), the image info table FieldClass+0x9a78 (LoadCharaImage(int*, int, int),
// GetCharaImageInfo / ID, GetEmptyCharaImageInfoID, AddCharaImageInfo, RemoveCharaImageInfo, ReleaseCharaImage,
// ReloadEventDataOfChara) and UpdateCharaAnimeChanged (flag 0x8000: the chara wears another look than its own).
//
// Verified 1:1 against libjniproxy.so under unicorn (tools/parity/emu_charact.py, ops 82..99 and op 81's
// EVENT_ANIME_CHANGE lines; tools/parity/charanim_m78.py):
//   FieldClass::ReleaseCharaImage()                  @ 0x3b0118..0x3b018c
//   FieldClass::CharaAnimeTypeToDir(int)             @ 0x3b6464..0x3b6494
//   FieldClass::CharaAnimeTypeToTop(int)             @ 0x3b6494..0x3b64d4
//   FieldClass::GetCharaImageInfo(int)               @ 0x3b64d4..0x3b64e8
//   FieldClass::GetCharaAnimeTypeTop(int*)           @ 0x3ba1f4..0x3ba290
//   FieldClass::GetCharaAnimeTypeOffset(int*)        @ 0x3ba290..0x3ba2e8
//   FieldClass::SetCharaAnime(int*, int, int)        @ 0x3ba2e8..0x3ba3a8 (MtxAnmCtrl::SetAnimeID: id, frame 0)
//   FieldClass::CharaActionToAnimeAction(int)        @ 0x3ba3a8..0x3ba3b8
//   FieldClass::GetCharaAnimeTypeTop(int, int)       @ 0x3ba3b8..0x3ba3d4
//   FieldClass::GetCharaAnimeTypeOffset(int, int)    @ 0x3ba3d4..0x3ba3f0
//   FieldClass::SetCharaAnimeControl(int*)           @ 0x3bae84..0x3baf70
//   FieldClass::LoadCharaImage(int*, int, int)       @ 0x3bc3dc..0x3bc644
//   FieldClass::ReloadEventDataOfChara(char*)        @ 0x3bc64c..0x3bc6c0
//   FieldClass::GetCharaImageInfoID(int, int)        @ 0x3bc6c0..0x3bc708
//   FieldClass::GetEmptyCharaImageInfoID()           @ 0x3bc708..0x3bc73c
//   FieldClass::AddCharaImageInfo(int, int)          @ 0x3bc73c..0x3bc848
//   FieldClass::RemoveCharaImageInfo(int*)           @ 0x3bc848..0x3bc8e4
//   FieldClass::UpdateCharaAnimeChanged(int*)        @ 0x3bdc98..0x3bdd74
//
// Outside calls (the host): MtxAnmCtrl::SetAnimeData / SetImageList, GetTexture, PaletteCtrlClass::DisposeImage
// (GameClass+0x180), FieldClass::LoadCharaImage(int, int, int) (the texture load into slot index + 0x2c),
// GameClass::_sprintf, GameClass::GetPartyMemberData / GetControlMemberPos, the anime data [GameClass+0x4de70]
// (field_anm.dat's block table: word 0 the count, word 1 + i block i's offset; a chara's +0xac picks the block, 1
// when out of range).
// An anime type t (1-based) is a direction group: top = t - (t - 1) % 4, dir = (t - 1) % 4 (t <= 0: top t, dir 0).
// Chara words: +0x04 image info index (-1 none), +0x1c anime id, +0x2c anime speed index (field_constant +0x4a),
// +0x50 the anime control slot, +0x60 / +0x64 anime dir, +0x78 action (0x318d18 -> anime type), +0x80 pose,
// +0x9c anime set (the anime type table [FieldClass+0xfbc8] row * 9), +0xa0 anime base, +0xac anime data block,
// +0xb0 / +0xb4 anime ids, flags +0x48 (0x10 keep the frame, 0x200 anime locked, 0x8000 look changed).
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <cstdint>

#include "game/field_charinit.h"

namespace ffd::game::fieldchr {

// A party member's field look: MEMBER_STATUS +0xb6 (s16 image), +0xb8 (u8 palette), +0xb9 (u8 anime data block).
struct MemberLook {
    int32_t image = 0;
    int32_t palette = 0;
    int32_t set = 0;
};

// The host of the anime / image helpers: the setup host plus the engine calls above.
class AnimHost : public InitHost {
public:
    virtual int32_t AnimeDataWord(int32_t i) = 0;                              // [GameClass+0x4de70] word i
    virtual void SetAnimeData(int32_t slot, int32_t offset) = 0;               // MtxAnmCtrl::SetAnimeData
    virtual int32_t GetTexture(int32_t slot) = 0;                              // GetTexture(slot): a handle
    virtual void SetImageList(int32_t slot, int32_t index, int32_t texture) = 0;  // MtxAnmCtrl::SetImageList
    virtual void DisposeImage(int32_t slot) = 0;                               // PaletteCtrlClass::DisposeImage
    virtual void LoadCharaTexture(int32_t index, int32_t image, int32_t palette) = 0;  // LoadCharaImage(int,int,int)
    virtual void SprintfN(const char *fmt, const int32_t *v, int32_t n) = 0;   // GameClass::_sprintf(fmt, %d...)
    virtual MemberLook PartyMemberLook(int32_t slot) = 0;   // GameClass::GetPartyMemberData(slot) +0xb6..
    virtual MemberLook MemberLookAt(int32_t member) = 0;    // GameClass + member * 0x4c4 + 0x1a236.. (unchecked)
    virtual int32_t ControlMemberPos() = 0;                 // GameClass::GetControlMemberPos
};

int32_t CharaAnimeTypeToDir(int32_t type);
int32_t CharaAnimeTypeToTop(int32_t type);
// The byte offset of image info i from FieldClass+0x9a78 (the original returns the pointer).
int32_t GetCharaImageInfo(int32_t i);
// Image info i (0..63; any other index is the word pair the original reads past the table -- the player pointers
// at +0x9a68.. or the words after it -- which no caller reaches: the port answers a scratch entry).
ImageInfo &CharaImageInfo(State &s, int32_t i);
int32_t GetCharaAnimeTypeTop(const State &s, int32_t k);
int32_t GetCharaAnimeTypeOffset(const State &s, int32_t k);
int32_t GetCharaAnimeTypeTop(const State &s, int32_t set, int32_t i);
int32_t GetCharaAnimeTypeOffset(const State &s, int32_t set, int32_t i);
int32_t CharaActionToAnimeAction(int32_t action);
void SetCharaAnime(State &s, int32_t k, int32_t base, int32_t offset);
void SetCharaAnimeControl(AnimHost &h, State &s, int32_t k);
// FieldClass::LoadMap's chara animator loop @ 0x3b2244..0x3b2328 (Milestone 92, emu_fdraw op 6).
void LoadMapCharaAnime(AnimHost &h, State &s);
void UpdateCharaAnimeChanged(AnimHost &h, State &s, int32_t k);

void LoadCharaImage(AnimHost &h, State &s, int32_t k, int32_t image, int32_t palette);
int32_t GetCharaImageInfoID(const State &s, int32_t image, int32_t palette);
int32_t GetEmptyCharaImageInfoID(const State &s);
int32_t AddCharaImageInfo(AnimHost &h, State &s, int32_t image, int32_t palette);
void RemoveCharaImageInfo(AnimHost &h, State &s, int32_t k);
void ReleaseCharaImage(AnimHost &h, State &s);
// The chara with the event's ID (none: the original reads through NULL; the port does nothing) reloads its image
// (event bytes 0x2b..0x2c image, 0x2d palette).
void ReloadEventDataOfChara(AnimHost &h, State &s, const uint8_t *data);

// The canary (tools/parity): LoadCharaImage's recycle path skips the reference count.
extern bool g_anim_canary;

}  // namespace ffd::game::fieldchr
