// field_sentence.cpp -- FieldClass's SENTENCE text blocks (Milestone 69). See field_sentence.h.
//
// This software may be modified and distributed under the terms of the MIT license.
// PARITY-FILE: VERIFIED emu_fieldsent (tools/parity/emu_fieldsent.py: unicorn op-sequence cases, 0 mismatches)
#include "game/field_sentence.h"

#include <climits>

namespace ffd::game::fieldsent {

namespace {

// 32-bit wrapping arithmetic and sdiv (x / 0 = 0, INT_MIN / -1 = INT_MIN).
// PARITY: GLUE-ADAPTER 32-bit wrap helpers
int32_t Mul(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) * static_cast<uint32_t>(b)); }
int32_t Add(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) + static_cast<uint32_t>(b)); }
int32_t Sub(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) - static_cast<uint32_t>(b)); }
int32_t Div(int32_t a, int32_t b) {
    if (b == 0) return 0;
    if (a == INT_MIN && b == -1) return INT_MIN;
    return a / b;
}
// PARITY: VERIFIED MATH_MIN @ 0x380650 / MATH_MAX @ 0x380670; emu_fieldsent
int32_t Min(int32_t a, int32_t b) { return a < b ? a : b; }
int32_t Max(int32_t a, int32_t b) { return a > b ? a : b; }

// GetBuffToWord @ 0x3e1cb4: a big-endian s16.
// PARITY: GLUE-ADAPTER GetBuffToWord @ 0x3e1cb4 byte reader
int32_t Word(const uint8_t *p, int o) {
    return static_cast<int16_t>(static_cast<uint16_t>((p[o] << 8) | p[o + 1]));
}

// The DrawSentence / ScriptSentence font tweak condition (0x3c67c4..0x3c6808, 0x3c6f84..0x3c6fcc).
bool AltFont(Host &h) {
    if (static_cast<uint32_t>(h.Language() - 1) > 1u) return false;
    if (h.Scenario() != 0xe) return false;
    if (h.MapNo() != 0x57d) return false;
    return h.HasAltFont();
}

// The scroll's total height: MATH_MAX(h, (spacing + 0x14) * count - spacing).
int32_t ScrollHeight(const Slot &t) {
    return Max(t.h, Add(Mul(Add(t.spacing, 0x14), t.count), -t.spacing));
}

void FreeLines(State &s, const Slot &t) {
    // _FREE lines[id][0 .. count-1] (each set NULL), then the array (NULL).
    const int32_t id = t.id;
    if (id < 0 || id >= 16 || !s.lines[static_cast<size_t>(id)]) return;
    s.lines[static_cast<size_t>(id)].reset();
}

}  // namespace

// FieldClass::InitSentence @ 0x3c65fc..0x3c6624: the 16 array pointers = NULL (no _FREE).
void InitSentence(State &s) {
    for (auto &l : s.lines) l.reset();
}

// FieldClass::InitSentenceInfo @ 0x3c63f0..0x3c65fc: +0x5b8 = 0, every slot zeroed with +0 = its index.
void InitSentenceInfo(State &s) {
    s.started = false;
    for (size_t i = 0; i < s.slots.size(); ++i) {
        s.slots[i] = Slot();
        s.slots[i].id = static_cast<int32_t>(i);
    }
}

// FieldClass::ReleaseSentence() @ 0x3c608c..0x3c635c: every slot's lines and array, then InitSentenceInfo
// (inlined).
void ReleaseSentence(State &s) {
    for (const Slot &t : s.slots) FreeLines(s, t);
    InitSentenceInfo(s);
}

// FieldClass::ReleaseSentence(int *slot) @ 0x3c635c..0x3c63f0.
void ReleaseSentence(State &s, int32_t slot) {
    FreeLines(s, s.slots[static_cast<size_t>(slot & 15)]);
}

// FieldClass::SetSentenceNextMode(int *slot, int) @ 0x3c6624..0x3c662c.
void SetSentenceNextMode(State &s, int32_t slot, int32_t mode) { s.slots[static_cast<size_t>(slot & 15)].next = mode; }

// FieldClass::ScriptSentence(char *) @ 0x3c662c..0x3c6a44.
int32_t ScriptSentence(Host &h, State &s, const uint8_t *p) {
    const int32_t id = Word(p, 1);
    s.started = true;
    int32_t i = 0;
    while (i < 16 && s.slots[static_cast<size_t>(i)].state != 0) ++i;
    if (i == 16) return -1;
    Slot &t = s.slots[static_cast<size_t>(i)];
    if (AltFont(h)) h.SetAltFontSize(0xe);
    t.fade_in = Word(p, 3);
    t.hold = Word(p, 5);
    t.mode = p[7];
    t.align = p[8];
    t.spacing = p[9];
    t.x = Word(p, 10);
    t.y = Word(p, 12);
    t.w = Word(p, 14);
    t.h = Word(p, 16);
    t.color = (p[19] << 16) | (p[20] << 8) | p[21];
    t.fade_color = (p[22] << 16) | (p[23] << 8) | p[24];
    const int32_t wait = p[18];
    std::string text = h.MessageData(id);
    text.append(16, '\0');  // a truncated UTF-8 sequence reads past the NUL (as the original's pointer does)
    const int32_t n = font::CalcStrLineCount(h.Font(), text.c_str(), t.w);
    t.count = n;
    const int32_t fade_out = t.mode == 2 ? Div(t.fade_in, n) : t.fade_in;
    t.fade_out = fade_out;
    const int32_t st = t.fade_in < 1 ? 2 : 1;
    t.timer = 0;
    t.next = st;
    t.flags = (wait != 0 ? 1 : 0) | (t.hold == 0 ? 2 : 0) | (fade_out > 0 ? 4 : 0);
    t.state = st;
    // _MALLOC(count * 8), then CreateStrParseMessage writes its lines from slot 0 (the old array leaks).
    std::vector<std::string> parsed;
    font::CreateStrParseMessage(h.Font(), text.c_str(), t.w, &parsed);
    std::vector<Line> arr(n > 0 ? static_cast<size_t>(n) : 0, Line());
    for (size_t k = 0; k < parsed.size() && k < arr.size(); ++k) arr[k] = parsed[k];
    s.lines[static_cast<size_t>(i)] = std::move(arr);
    if (AltFont(h)) h.SetAltFontSize(0x10);
    return i;
}

// FieldClass::IsSentenceActive @ 0x3c6a44..0x3c6b44: true only when every one of the 16 slots is busy.
bool IsSentenceActive(const State &s) {
    for (const Slot &t : s.slots)
        if (t.state == 0) return false;
    return true;
}

// FieldClass::MoveSentence @ 0x3c6b44..0x3c6f58.
void MoveSentence(Host &h, State &s) {
    if (!s.started) return;
    bool idle = true;
    for (Slot &t : s.slots) {
        int32_t st = t.state;
        if (st == 0) continue;
        int32_t timer;
        if (st == t.next) {
            timer = t.timer;
        } else {
            if (t.next == 0) FreeLines(s, t);  // ReleaseSentence(slot), inlined
            st = t.next;
            t.state = st;
            timer = 0;
        }
        timer = Add(timer, 1);
        t.timer = timer;
        idle = false;
        switch (st) {
            case 3:
                if (timer == t.fade_out) t.next = 0;
                break;
            case 2:
                if (t.flags & 2) {
                    if (h.KeyTrigger(0x1f03fe) || h.TouchPress()) t.next = (t.flags & 4) ? 3 : 0;
                } else if (timer == t.hold) {
                    t.next = (t.flags & 4) ? 3 : 0;
                }
                break;
            case 1:
                if (timer == t.fade_in) t.next = 2;
                break;
            default: break;
        }
    }
    if (!idle) return;
    InitSentenceInfo(s);  // inlined at 0x3c6d0c
    h.AddTrigger(0xa, 0);
}

// FieldClass::DrawSentence @ 0x3c6f58..0x3c75e8.
void DrawSentence(Host &h, const State &s) {
    if (AltFont(h)) h.SetAltFontSize(0xe);
    for (size_t i = 0; i < s.slots.size(); ++i) {
        const Slot &t = s.slots[i];
        const int32_t r1 = (t.color >> 16) & 0xff, g1 = (t.color >> 8) & 0xff, b1 = t.color & 0xff;
        const int32_t r2 = (t.fade_color >> 16) & 0xff, g2 = (t.fade_color >> 8) & 0xff, b2 = t.fade_color & 0xff;
        int32_t y = t.y;
        int32_t r = r1, g = g1, b = b1;  // the default (0x3c71a4): the text colour where it stands
        switch (t.state) {
            case 0: continue;
            case 1:  // 0x3c7070
                if (t.mode == 1) {
                    y = Sub(Add(t.h, y), Div(Mul(t.timer, ScrollHeight(t)), t.fade_in));
                } else if (t.mode == 0) {
                    r = Add(Div(Mul(t.timer, Sub(r1, r2)), t.fade_in), r2);
                    g = Add(Div(Mul(t.timer, Sub(g1, g2)), t.fade_in), g2);
                    b = Add(Div(Mul(t.timer, Sub(b1, b2)), t.fade_in), b2);
                }
                break;
            case 2:  // 0x3c70a4
                if (h.Scenario() == 0xf && h.MapNo() == 0xc8) h.DrawWindow(0, Sub(y, 8), 0x80, 0x38, 0xa0);
                if (t.mode == 1) y = Add(Sub(y, ScrollHeight(t)), t.h);
                break;
            case 3:  // 0x3c713c
                if (t.mode == 1) {
                    const int32_t m = ScrollHeight(t);
                    y = Sub(Add(y, t.h), Add(m, Div(Mul(t.timer, t.h), t.fade_out)));
                } else if (t.mode == 0) {
                    r = Add(Div(Mul(t.timer, Sub(r2, r1)), t.fade_out), r1);
                    g = Add(Div(Mul(t.timer, Sub(g2, g1)), t.fade_out), g1);
                    b = Add(Div(Mul(t.timer, Sub(b2, b1)), t.fade_out), b1);
                }
                break;
            default: break;
        }
        h.SetScissor(t.x, t.y, t.w, t.h);
        const std::vector<Line> *arr = s.lines[i] ? &*s.lines[i] : nullptr;
        for (int32_t j = 0; j < t.count; ++j) {
            int32_t next = Add(y, 0x14);
            bool draw = true;
            if (t.mode == 2) {
                if (t.state == 3) {
                    r = Add(Div(Mul(t.timer, Sub(r2, r1)), t.fade_out), r1);
                    g = Add(Div(Mul(t.timer, Sub(g2, g1)), t.fade_out), g1);
                    b = Add(Div(Mul(t.timer, Sub(b2, b1)), t.fade_out), b1);
                } else if (t.state == 1) {
                    // Line j starts j * fade_in / count ticks in and takes fade_in / count ticks.
                    const int32_t v = Min(Sub(t.timer, Div(Mul(t.fade_in, j), t.count)), Div(t.fade_in, t.count));
                    if (v < 0) {
                        draw = false;
                    } else {
                        const int32_t m = Mul(t.count, v);
                        r = Add(Div(Mul(m, Sub(r1, r2)), t.fade_in), r2);
                        g = Add(Div(Mul(m, Sub(g1, g2)), t.fade_in), g2);
                        b = Add(Div(Mul(m, Sub(b1, b2)), t.fade_in), b2);
                    }
                }
            }
            if (draw && next >= t.y) {
                if (y >= Add(t.h, t.y)) break;  // below the box: the slot is done
                h.SetColor(h.GetColor(r, g, b, 0xff));
                const Line line = arr && static_cast<size_t>(j) < arr->size() ? (*arr)[static_cast<size_t>(j)] : Line();
                switch (t.align) {
                    case 0: h.DrawString(line, Add(t.x, t.w / 2), y, 0xa); break;
                    case 1: h.DrawString(line, t.x, y, 9); break;
                    case 2: h.DrawString(line, Add(t.w, t.x), y, 0xc); break;
                    default: break;
                }
            }
            y = Add(next, t.spacing);
        }
        h.ResetScissor();
    }
    if (AltFont(h)) h.SetAltFontSize(0x10);
}

}  // namespace ffd::game::fieldsent
