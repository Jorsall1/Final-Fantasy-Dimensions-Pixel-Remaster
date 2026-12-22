// field_sentence.h -- FieldClass's free-floating story text (the SENTENCE opcode, Milestone 69): up to 16
// text blocks that fade / scroll in, hold (a tick count or until a key) and fade / scroll out.
//
// Verified 1:1 against libjniproxy.so under unicorn (tools/parity/emu_fieldsent.py):
//   FieldClass::ReleaseSentence()                   @ 0x3c608c..0x3c635c
//   FieldClass::ReleaseSentence(int *)              @ 0x3c635c..0x3c63f0
//   FieldClass::InitSentenceInfo()                  @ 0x3c63f0..0x3c65fc
//   FieldClass::InitSentence()                      @ 0x3c65fc..0x3c6624
//   FieldClass::SetSentenceNextMode(int *, int)     @ 0x3c6624..0x3c662c
//   FieldClass::ScriptSentence(char *)              @ 0x3c662c..0x3c6a44
//   FieldClass::IsSentenceActive()                  @ 0x3c6a44..0x3c6b44
//   FieldClass::MoveSentence()                      @ 0x3c6b44..0x3c6f58
//   FieldClass::DrawSentence(MtxGraphics3D *)       @ 0x3c6f58..0x3c75e8 (every colour, position, clip and
//                                                    call; GameClass::DrawString / DrawWindow / SetColor and
//                                                    MtxGraphics3D::SetScissor themselves are the host's)
//
// Layout: FieldClass+0x5b8 (byte) = a sentence was started since the last InitSentenceInfo; the 16 slots
// are 0x48 bytes from FieldClass+0x5bc; slot i's line array (a char *[] of `count` _STRDUPs) is at
// FieldClass+0xa40 + 8 i (ScriptSentence / DrawSentence index it by the slot's position, ReleaseSentence by
// the slot's +0 id: InitSentenceInfo makes them equal).
//
// The SENTENCE line (big-endian words): {op, id @1, fade_in @3, hold @5, mode b7, align b8, spacing b9,
// x @10, y @12, w @14, h @16, wait b18, text colour b19..21, fade colour b22..24}.
// States: 0 free, 1 fading / scrolling in (fade_in ticks), 2 holding (hold ticks, or until a key when hold
// is 0), 3 fading / scrolling out (fade_out ticks; skipped when fade_out < 1).
//
// This software may be modified and distributed under the terms of the MIT license.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "game/font_wrap.h"

namespace ffd::game::fieldsent {

using Line = std::optional<std::string>;  // a char * slot (nullopt: NULL)

// One 0x48-byte slot at FieldClass+0x5bc + 0x48 i.
struct Slot {
    int32_t id = 0;         // +0x00 (InitSentenceInfo: its index; ReleaseSentence frees lines[id])
    int32_t state = 0;      // +0x04
    int32_t next = 0;       // +0x08 SetSentenceNextMode
    int32_t timer = 0;      // +0x0c ticks in this state
    int32_t count = 0;      // +0x10 lines
    int32_t fade_in = 0;    // +0x14 word @3
    int32_t hold = 0;       // +0x18 word @5 (0: until a key)
    int32_t fade_out = 0;   // +0x1c fade_in (mode 2: fade_in / count)
    int32_t mode = 0;       // +0x20 b7: 0 colour fade, 1 vertical scroll, 2 line by line
    int32_t align = 0;      // +0x24 b8: 0 centre, 1 left, 2 right
    int32_t spacing = 0;    // +0x28 b9: extra pixels between 0x14-high lines
    int32_t x = 0, y = 0, w = 0, h = 0;  // +0x2c..+0x38 words @10..@16: the clip box
    int32_t color = 0;      // +0x3c text colour 0xRRGGBB (b19..21)
    int32_t fade_color = 0; // +0x40 the colour it fades from / to (b22..24)
    int32_t flags = 0;      // +0x44: 1 the script waits, 2 hold until a key, 4 fade out
};

struct State {
    bool started = false;                       // FieldClass+0x5b8
    std::array<Slot, 16> slots{};
    std::array<std::optional<std::vector<Line>>, 16> lines{};  // FieldClass+0xa40 (nullopt: NULL)
};

class Host {
public:
    virtual ~Host() = default;
    virtual std::string MessageData(int32_t id) = 0;  // FieldClass::GetMessageData(int)
    virtual font::Font &Font() = 0;                   // [App+8]
    // The one-map font tweak (languages 1 / 2, [GameClass+0x19fe0] 0xe, map FieldClass+0xdc10 0x57d): size
    // 0xe on the font at [[GameClass+0x172f8]+0x4b0] while the text is measured / drawn, then 0x10.
    virtual int32_t Language() = 0;                   // GameClass+0xc
    virtual int32_t Scenario() = 0;                   // GameClass+0x19fe0
    virtual int32_t MapNo() = 0;                      // FieldClass+0xdc10
    virtual bool HasAltFont() = 0;                    // [[GameClass+0x172f8]+0x4b0] != NULL
    virtual void SetAltFontSize(int32_t size) = 0;    // MtxFont::SetSize(size, false) on it
    virtual bool KeyTrigger(int32_t mask) = 0;        // GameClass::KeyTrigger
    virtual bool TouchPress() = 0;                    // GetTouchInfo() +0x10
    virtual void AddTrigger(int32_t kind, int32_t value) = 0;
    // DrawSentence's drawing.
    virtual void DrawWindow(int32_t, int32_t, int32_t, int32_t, int32_t) {}  // GameClass::DrawWindow
    virtual void SetScissor(int32_t, int32_t, int32_t, int32_t) {}          // MtxGraphics3D::SetScissor
    virtual void ResetScissor() {}
    virtual int32_t GetColor(int32_t r, int32_t g, int32_t b, int32_t a) = 0;  // GameClass::GetColor
    virtual void SetColor(int32_t) {}                                       // GameClass::SetColor
    virtual void DrawString(const Line &, int32_t, int32_t, int32_t) {}     // GameClass::DrawString(s, x, y, align)
};

void InitSentence(State &s);
void InitSentenceInfo(State &s);
void ReleaseSentence(State &s);
void ReleaseSentence(State &s, int32_t slot);
void SetSentenceNextMode(State &s, int32_t slot, int32_t mode);
// `p`: the SENTENCE line (25 bytes). Returns the slot started, or -1 (all 16 busy: nothing but +0x5b8).
int32_t ScriptSentence(Host &h, State &s, const uint8_t *p);
bool IsSentenceActive(const State &s);
void MoveSentence(Host &h, State &s);
void DrawSentence(Host &h, const State &s);

}  // namespace ffd::game::fieldsent
