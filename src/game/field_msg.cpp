// field_msg.cpp -- FieldClass's message window state machine (Milestone 68). See field_msg.h.
//
// This software may be modified and distributed under the terms of the MIT license.
// PARITY-FILE: VERIFIED emu_fieldmsg (tools/parity/emu_fieldmsg.py: unicorn, 2000 cases / 40805 operations, 0 mismatches)
#include "game/field_msg.h"

#include <cstring>

namespace ffd::game::fieldmsg {

namespace {

// 32-bit wrapping arithmetic (the original's w-register mul / madd / msub / add).
// PARITY: GLUE-ADAPTER 32-bit wrap helpers
int32_t Mul(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) * static_cast<uint32_t>(b)); }
int32_t Add(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) + static_cast<uint32_t>(b)); }
int32_t Sub(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) - static_cast<uint32_t>(b)); }
// PARITY: VERIFIED MATH_MIN @ 0x380650 / MATH_MAX @ 0x380670; emu_fieldmsg
int32_t Min(int32_t a, int32_t b) { return a < b ? a : b; }
int32_t Max(int32_t a, int32_t b) { return a > b ? a : b; }  // MATH_MAX @ 0x380670

// PARITY: GLUE-ADAPTER strlen of a lines slot
// strlen of a lines slot (the original reads the pointer; a slot it never wrote is undefined there).
int32_t Len(const State &s, int64_t i) {
    if (i < 0 || static_cast<size_t>(i) >= s.lines.size() || !s.lines[static_cast<size_t>(i)]) return 0;
    return static_cast<int32_t>(s.lines[static_cast<size_t>(i)]->size());
}

// The zeroing InitMessageInfo / ReleaseMessage share: +0x340..+0x36f = 0, then +0x34c = 6.
void ClearInfo(State &s) {
    s.state = s.next = s.speed = 0;
    s.align = s.page = s.shown = s.chars = s.timer = s.auto_ticks = s.pos = s.count = 0;
    s.flags = 6;
}

}  // namespace

// FieldClass::InitMessage @ 0x3af710..0x3af71c: +0x370 / +0x378 = NULL (no _FREE).
void InitMessage(State &s) {
    s.array = false;
    s.lines.clear();
    s.name.reset();
}

// FieldClass::InitMessageInfo @ 0x3af71c..0x3af760: _FREE the name, clear the info.
void InitMessageInfo(State &s) {
    s.name.reset();
    ClearInfo(s);
}

// FieldClass::ReleaseMessage @ 0x3b0a5c..0x3b0af0: _FREE every line, the array and the name.
void ReleaseMessage(State &s) {
    s.lines.clear();
    s.array = false;
    s.name.reset();
    ClearInfo(s);
}

// FieldClass::SetMessageFlags @ 0x3bdd74..0x3bdd98 / SetMessageNextMode @ 0x3bdd98 / IsMessageFlags
// @ 0x3bdda0..0x3bddb0.
void SetMessageFlags(State &s, int32_t f, bool on) {
    s.flags = on ? (s.flags | f) : (s.flags & ~f);
}
void SetMessageNextMode(State &s, int32_t mode) { s.next = mode; }
bool IsMessageFlags(const State &s, int32_t f) { return (s.flags & f) != 0; }

// FieldClass::InitSelectInfo @ 0x3c44f8..0x3c450c: +0x390..+0x3d7 = 0.
void InitSelectInfo(State &s) {
    s.sel_type = s.sel_return = s.sel_result = s.sel_count = s.sel_item_a = s.sel_item_b = 0;
    for (size_t i = 0; i < 6; ++i) s.diverge[i] = {0, 0};
}

// FieldClass::SetDivergeInfo @ 0x3c450c..0x3c4520.
void SetDivergeInfo(State &s, int32_t type, int32_t result, int32_t count, int32_t ret) {
    s.sel_type = type;
    s.sel_result = result;
    s.sel_count = count;
    s.sel_return = ret;
}

// FieldClass::SetDivergeParam @ 0x3c4520..0x3c4530 (no bounds check; see State::diverge).
void SetDivergeParam(State &s, int32_t i, int32_t message, int32_t line) {
    if (i >= 0 && static_cast<size_t>(i) < s.diverge.size()) s.diverge[static_cast<size_t>(i)] = {message, line};
}

// FieldClass::SetDivergeInfoItem @ 0x3c4530..0x3c453c.
void SetDivergeInfoItem(State &s, int32_t a, int32_t b) {
    s.sel_item_a = a;
    s.sel_item_b = b;
}

// FieldClass::SetMessageDiverge @ 0x3c453c..0x3c4550: the list's position, then flag 8.
void SetMessageDiverge(State &s, int32_t pos) {
    s.pos = pos;
    SetMessageFlags(s, 8, true);
}

// FieldClass::SetMessage(src, id, pos, auto_ticks, speed, align, flags, speed_const, keep)
// @ 0x3c45bc..0x3c490c.
void SetMessage(Host &h, const Const &k, State &s, int32_t src, int32_t id, int32_t pos, int32_t auto_ticks,
                int32_t speed, int32_t align, int32_t flags, bool speed_const, bool keep) {
    // Read before InitMessageInfo clears them: the old array, its line count, the first line on screen.
    std::vector<Line> old = std::move(s.lines);
    const bool old_array = s.array;
    const int32_t old_count = s.count;
    const int32_t skip = Mul(s.page, k.page_lines);  // [x29-4]
    s.lines.clear();
    InitMessageInfo(s);
    std::string text = h.MessageData(src, id);
    text.append(16, '\0');  // a truncated UTF-8 sequence reads past the NUL (as the original's pointer does)
    h.SetFontSize(0x14);
    const int32_t lang = h.Language();
    const int32_t width = (lang == 5 || lang == 0) ? -1 : 0x18c;
    const int32_t n = font::CalcStrLineCount(h.Font(), text.c_str(), width);
    const int32_t total = Add(keep ? k.page_lines : 0, n);
    const int32_t rem = Sub(old_count, skip);
    s.name = h.MessageNameData(src, id);
    // _MALLOC(total * 8), then CreateStrParseMessage writes its lines from slot 0.
    std::vector<std::string> parsed;
    font::CreateStrParseMessage(h.Font(), text.c_str(), width, &parsed);
    s.lines.assign(total > 0 ? static_cast<size_t>(total) : 0, Line());
    for (size_t i = 0; i < parsed.size() && i < s.lines.size(); ++i) s.lines[i] = parsed[i];
    s.array = true;
    if (keep) {
        // Shift the new lines up a page, slot by slot from the front (the copy overlaps itself when the
        // message has more lines than a page: slot i + lines then repeats slot i).
        for (int32_t i = 0; i < n; ++i) {
            const size_t to = static_cast<size_t>(static_cast<int64_t>(i) + k.page_lines);
            if (to < s.lines.size()) s.lines[to] = s.lines[static_cast<size_t>(i)];
        }
        // The first page keeps the old page on screen ("" past the old message's end), then scrolls.
        for (int32_t i = 0; i < k.page_lines; ++i) {
            Line v;
            if (static_cast<int64_t>(i) >= static_cast<int64_t>(rem)) {
                v = std::string();  // _STRDUP("")
            } else {
                const int64_t from = static_cast<int64_t>(skip) + i;
                if (old_array && from >= 0 && static_cast<size_t>(from) < old.size()) v = old[static_cast<size_t>(from)];
            }
            if (static_cast<size_t>(i) < s.lines.size()) s.lines[static_cast<size_t>(i)] = v;
        }
        s.state = 2;
        s.shown = k.page_lines;
    } else {
        // (_FREE of the old lines 0..rem-1 and the array.)
        s.shown = 0;
        s.chars = 0;
        s.state = 1;
        if (s.speed == k.instant) {  // +0x348 was just cleared: 0 against +0x6e
            s.state = 3;
            s.shown = Min(k.page_lines, total);
        }
    }
    s.next = s.state;
    s.speed = speed_const ? k.instant : speed;
    s.align = align;
    s.page = 0;
    s.timer = 0;
    s.auto_ticks = auto_ticks;
    s.count = total;
    s.flags = flags;
    s.pos = pos;
    h.SetFontSize(0x10);
}

// FieldClass::SetMessageYesNo @ 0x3c4550..0x3c45bc.
void SetMessageYesNo(Host &h, const Const &k, State &s, int32_t src, int32_t id, int32_t pos) {
    SetMessage(h, k, s, src, id, pos, 0, k.instant, 0x11, 6, true, false);
    SetMessageFlags(s, 8, true);
}

// FieldClass::StartMessageSelect @ 0x3c490c..0x3c4c2c.
bool StartMessageSelect(Host &h, State &s, SelectList *out) {
    if (!(s.flags & 8)) return false;  // ldrb +0x34c, bit 3
    if (h.SelectExists()) h.SelectRelease();
    h.ResetSystemMenuButtonState(0, true);
    h.SelectClear();
    const int32_t n = s.sel_count;
    SelectList l;
    // _MALLOC(n * 8): Yes / No always writes two slots.
    l.labels.assign(n > 0 ? static_cast<size_t>(n) : 0, Line());
    if (s.sel_type != 0) {
        for (int32_t i = 0; i < n; ++i)
            l.labels[static_cast<size_t>(i)] =
                h.MessageData(static_cast<size_t>(i) < s.diverge.size() ? s.diverge[static_cast<size_t>(i)][0] : 0);
    } else {
        if (l.labels.size() < 2) l.labels.resize(2);
        l.labels[0] = h.SystemMessage(1);
        l.labels[1] = h.SystemMessage(2);
        l.labels.resize(n > 0 ? static_cast<size_t>(n) : 0);
    }
    // (MATH_MIN(n / 7 + 1, 2): the result is unused.)
    const int32_t rows_h = static_cast<int32_t>((static_cast<uint32_t>(Mul(n, 3)) << 4) | 4u);  // bfi
    int32_t w = 0x50;
    for (int32_t i = 0; i < n; ++i) w = Max(w, Add(h.StringWidth(l.labels[static_cast<size_t>(i)]), 0x3c));
    const int32_t x = Max(8, Sub(0x258, w));
    const int32_t hh = Min(rows_h, 0x120);
    float y = 0.f;
    if (s.pos == 0) y = 92.f;
    else if (s.pos == 1) y = static_cast<float>(Sub(0x124, hh));
    l.rows = n;
    l.x = static_cast<float>(x);
    l.y = y;
    l.w = static_cast<float>(Add(w, 4));
    l.h = static_cast<float>(hh);
    l.list_w = static_cast<float>(w);
    h.SelectBuild(l);
    if (out) *out = l;
    return true;
}

// FieldClass::IsMessageActive @ 0x3c4c2c..0x3c4c3c.
bool IsMessageActive(const State &s) { return (s.state & ~4) != 0; }

// FieldClass::MoveMessage @ 0x3c4c3c..0x3c5168.
void MoveMessage(Host &h, const Const &k, State &s) {
    const int32_t pl = k.page_lines;
    int32_t m = s.next;
    if (m != s.state) {
        if (s.state == 2) {  // leaving the scroll: the next page
            s.shown = 0;
            s.page = Add(s.page, 1);
            if (s.speed == k.instant) {
                s.shown = Min(pl, Sub(s.count, Mul(s.page, pl)));
                m = s.next;
                s.chars = 0;
            }
        }
        s.state = m;
        s.timer = 0;
        if (m == 4) {
            h.AddTrigger(9, 0);
            m = s.state;
        } else if (m == 0) {
            h.AddTrigger(9, 0);
            SetMessageFlags(s, 8, false);
            m = s.state;
        }
    }
    if (m == 0) return;
    s.timer = Add(s.timer, 1);
    int32_t line = 0;  // w20
    bool advance = false;
    switch (m) {
        case 1: {  // 0x3c4d40: typing
            s.shown = Min(pl, Sub(s.count, Mul(s.page, pl)));
            line = Max(Sub(Min(Add(Mul(s.page, pl), s.shown), s.count), 1), 0);
            switch (s.speed) {
                case 0: s.shown = Min(pl, Sub(s.count, Mul(s.page, pl))); break;
                case 1: s.chars = Len(s, line); break;
                case 2: s.chars = Min(Add(s.chars, 2), Len(s, line)); break;
                case 3: s.chars = Add(s.chars, 1); break;
                case 4:
                    if (s.timer >= 1 && !(s.timer & 1)) s.chars = Add(s.chars, 1);
                    break;
                default: break;
            }
            // 0x3c4f94: a key / tap (or the instant speed) completes the line.
            int32_t c;
            if (h.KeyTrigger(0x1f03fe) || h.TouchInfo().press != 0 || s.speed == k.instant) {
                c = Len(s, line);
                s.chars = c;
            } else {
                c = s.chars;
            }
            if (c != Len(s, line)) return;
            s.shown = Add(s.shown, 1);
            if (s.shown == pl || Add(Mul(s.page, pl), s.shown) >= s.count) SetMessageNextMode(s, 3);
            s.chars = 0;
            return;
        }
        case 2:  // 0x3c4df8: the scroll
            if (s.timer != k.scroll_ticks) return;
            SetMessageNextMode(s, s.speed == k.instant ? 3 : 1);
            return;
        case 3: {  // 0x3c4e3c: waiting for a key
            if (IsMessageFlags(s, 8) && Add(Mul(pl, s.page), pl) >= s.count) {
                SetMessageNextMode(s, 4);  // the choice list takes over
                return;
            }
            if (s.timer < k.key_delay) {
                if (!IsMessageFlags(s, 1)) return;
                advance = false;
                if (Add(Mul(pl, s.page), pl) >= s.count) return;
                break;  // -> 0x3c50e8
            }
            const Touch &t = h.TouchInfo();
            if (h.KeyTrigger(0x1f03fe) || (t.down != 0 && h.TouchInfo().release != 0))
                advance = true;
            else
                advance = !IsMessageFlags(s, 4);
            if (IsMessageFlags(s, 1)) {
                if (!advance && Add(Mul(pl, s.page), pl) >= s.count) return;
            } else if (!advance) {
                return;
            }
            break;  // -> 0x3c50e8
        }
        case 5:  // 0x3c4e84: auto-close countdown
            s.auto_ticks = Sub(s.auto_ticks, 1);
            if (s.auto_ticks != 0) return;
            SetMessageNextMode(s, IsMessageFlags(s, 2) ? 0 : 4);
            return;
        default:  // 4: nothing
            return;
    }
    // 0x3c50e8: the next page, the auto-close countdown, or the end.
    int32_t mode;
    if (Add(Mul(pl, s.page), pl) < s.count) mode = 2;
    else if (s.auto_ticks != 0) mode = 5;
    else mode = IsMessageFlags(s, 2) ? 0 : 4;
    SetMessageNextMode(s, mode);
    h.TouchInfo().release = 0;
    h.OrAppFlags(0x800000);
}

// FieldClass::GetMessageWindowStartY @ 0x3c5168..0x3c5184.
int32_t GetMessageWindowStartY(const State &s) { return s.pos == 1 ? 0x124 : 0; }

// FieldClass::DrawMessage @ 0x3c5184..0x3c52ac.
void DrawMessage(Host &h, const Const &k, const State &s, bool hide_name) {
    if (s.state == 0) return;
    const int32_t y = GetMessageWindowStartY(s);
    if (!hide_name) h.DrawMessageName(0, y);
    h.DrawMessageText(0, y);
    if (s.state != 3) return;
    h.GetIconSize(0x95);  // (the size is unused)
    const int32_t bob = (s.timer & k.blink_mask) == 0 ? 2 : 0;
    h.DrawIcon(0x95, 544.f, static_cast<float>(Add(Add(y, bob), 0x56)), 0x24, 0, 0xc8, -0x100);
}

// FieldClass::IsSelectReturnEnabled @ 0x3c5828..0x3c5834.
bool IsSelectReturnEnabled(const State &s) { return (s.sel_return & 1) != 0; }

// FieldClass::MoveMessageSelect @ 0x3c5834..0x3c58b0.
bool MoveMessageSelect(Host &h, State &s) {
    const Host::Update u = h.SelectUpdate();
    if (u.r40 != 1 || u.r44 != 1 || s.sel_count < 2) return true;
    s.sel_result = u.r48;
    h.SetTriggerSelectEnd(u.r48);
    SetMessageNextMode(s, 0);
    h.ResetSystemMenuState();
    return false;
}

}  // namespace ffd::game::fieldmsg
