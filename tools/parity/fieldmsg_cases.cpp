// fieldmsg_cases.cpp -- the C++ side of tools/parity/emu_fieldmsg.py: runs the port's field message window
// (game/field_msg.cpp, Milestone 68) on the operation sequences the emulator also runs.
//
//   fieldmsg_cases [--canary] <cases.bin> <out.bin>
//   The case layout is emu_fieldmsg.py write_cases(); the output is one snapshot per operation (PutSnap):
//   s32 x 12 (FieldClass+0x340..0x36c), s32 lines (-1: +0x370 NULL) + that many strings, the name string,
//   s32 x 22 (+0x390..0x3a4, then +0x3a8..0x3e4), s32 touch +0x14, App+0x30, return value, then the call log
//   (s32 n; per call s32 kind, s32 nargs, args, s32 nstrings, strings). A string is s32 length (-1 = NULL)
//   + bytes.
//   --canary: the port's key delay is one tick longer (the harness must report mismatches).
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "game/field_msg.h"

namespace fm = ffd::game::fieldmsg;
namespace fw = ffd::game::font;

namespace {

bool ReadFile(const char *path, std::vector<uint8_t> *out) {
    std::FILE *f = std::fopen(path, "rb");
    if (!f) return false;
    out->clear();
    uint8_t buf[65536];
    for (size_t n; (n = std::fread(buf, 1, sizeof buf, f)) > 0;) out->insert(out->end(), buf, buf + n);
    std::fclose(f);
    return true;
}

struct Reader {
    const std::vector<uint8_t> &b;
    size_t p = 0;
    int32_t I32() {
        int32_t v = 0;
        if (p + 4 <= b.size()) std::memcpy(&v, &b[p], 4);
        p += 4;
        return v;
    }
    uint8_t U8() { return p < b.size() ? b[p++] : 0; }
    float F32() {
        const int32_t v = I32();
        float f;
        std::memcpy(&f, &v, 4);
        return f;
    }
    fm::Line Str() {
        const int32_t n = I32();
        if (n < 0) return fm::Line();
        std::string s;
        if (p + static_cast<size_t>(n) <= b.size()) s.assign(reinterpret_cast<const char *>(&b[p]), static_cast<size_t>(n));
        p += static_cast<size_t>(n);
        return s;
    }
};

void Put(std::vector<uint8_t> &o, int32_t v) {
    const auto *c = reinterpret_cast<const uint8_t *>(&v);
    o.insert(o.end(), c, c + 4);
}
void PutStr(std::vector<uint8_t> &o, const fm::Line &s) {
    if (!s) {
        Put(o, -1);
        return;
    }
    Put(o, static_cast<int32_t>(s->size()));
    o.insert(o.end(), s->begin(), s->end());
}
int32_t Bits(float f) {
    int32_t v;
    std::memcpy(&v, &f, 4);
    return v;
}

// emu_fieldmsg.py str_width().
int32_t StrWidth(const fm::Line &s) {
    if (!s) return 0;
    uint32_t w = 0;
    for (unsigned char c : *s) w += (c * 7u + 3u) % 11u + 4u;
    return static_cast<int32_t>(w);
}

struct CaseFont : fw::Font {
    bool all = false;
    int32_t width = 0;
    const int32_t *Glyph(int32_t c) override {  // emu_font.py glyph_width()
        if (c == -1) return nullptr;
        const uint32_t h = static_cast<uint32_t>(c) * 0x9E3779B1u;
        if (!all && (h >> 27) == 31u) return nullptr;
        width = static_cast<int32_t>(4 + (h >> 8) % 29u);
        return &width;
    }
};

struct Call {
    int32_t kind;
    std::vector<int32_t> args;
    std::vector<fm::Line> strs;
};

struct Host : fm::Host {
    CaseFont font;
    int32_t lang = 0;
    std::vector<fm::Line> labels, sys;
    fm::Line text, name;
    int32_t key = 0;
    fm::Touch touch;
    uint32_t app = 0;
    bool exists = false;
    Update upd;
    std::vector<Call> calls;

    void Log(int32_t kind, std::vector<int32_t> a = {}, std::vector<fm::Line> s = {}) {
        calls.push_back({kind, std::move(a), std::move(s)});
    }
    std::string MessageData(int32_t src, int32_t id) override {
        Log(1, {src, id});
        return text.value_or("");
    }
    std::string MessageNameData(int32_t src, int32_t id) override {
        Log(2, {src, id});
        return name.value_or("");
    }
    std::string MessageData(int32_t id) override {
        Log(3, {id});
        const int32_t n = static_cast<int32_t>(labels.size());
        const int32_t i = ((id % n) + n) % n;
        return labels[static_cast<size_t>(i)].value_or("");
    }
    std::string SystemMessage(int32_t id) override {
        Log(4, {id});
        return id >= 0 && id < 3 ? sys[static_cast<size_t>(id)].value_or("") : "";
    }
    fw::Font &Font() override { return font; }
    void SetFontSize(int32_t size) override { Log(5, {size, 0}); }
    int32_t Language() override { return lang; }
    bool KeyTrigger(int32_t mask) override {
        Log(6, {mask});
        return key != 0;
    }
    fm::Touch &TouchInfo() override { return touch; }
    void OrAppFlags(uint32_t bits) override { app |= bits; }
    void AddTrigger(int32_t kind, int32_t value) override { Log(7, {kind, value}); }
    int32_t StringWidth(const fm::Line &s) override {
        Log(8);
        return StrWidth(s);
    }
    bool SelectExists() override { return exists; }
    void SelectRelease() override { Log(9); }
    void ResetSystemMenuButtonState(int32_t a, bool b) override { Log(10, {a, b ? 1 : 0}); }
    void SelectClear() override { Log(11); }
    void SelectBuild(const fm::SelectList &l) override {
        std::vector<int32_t> a = {l.mode, Bits(l.x), Bits(l.y), Bits(l.w), Bits(l.h), l.enabled, l.rows, l.columns,
                                  l.b1, l.f5, Bits(l.list_w), Bits(l.cell_a), Bits(l.cell_b), Bits(l.cell_h), l.font, l.f8};
        for (size_t i = 0; i < l.labels.size(); ++i) a.push_back(1);
        Log(12, a, l.labels);
        exists = true;
    }
    Update SelectUpdate() override {
        Log(13);
        return upd;
    }
    void SetTriggerSelectEnd(int32_t v) override { Log(14, {v}); }
    void ResetSystemMenuState() override { Log(15); }
    void DrawMessageName(int32_t x, int32_t y) override { Log(16, {x, y}); }
    void DrawMessageText(int32_t x, int32_t y) override { Log(17, {x, y}); }
    void GetIconSize(int32_t id) override { Log(18, {id}); }
    void DrawIcon(int32_t id, float x, float y, int32_t a, int32_t b, int32_t c, int32_t d) override {
        Log(19, {id, Bits(x), Bits(y), a, b, c, d});
    }
};

void PutSnap(std::vector<uint8_t> &o, const fm::State &s, const Host &h, int32_t ret) {
    for (int32_t v : {s.state, s.next, s.speed, s.flags, s.align, s.page, s.shown, s.chars, s.timer, s.auto_ticks,
                      s.pos, s.count})
        Put(o, v);
    if (!s.array) {
        Put(o, -1);
    } else {
        const int32_t n = s.count < 0 ? 0 : (s.count > 512 ? 512 : s.count);
        Put(o, n);
        for (int32_t i = 0; i < n; ++i)
            PutStr(o, static_cast<size_t>(i) < s.lines.size() ? s.lines[static_cast<size_t>(i)] : fm::Line());
    }
    PutStr(o, s.name);
    for (int32_t v : {s.sel_type, s.sel_return, s.sel_result, s.sel_count, s.sel_item_a, s.sel_item_b}) Put(o, v);
    for (size_t i = 0; i < 8; ++i) {
        Put(o, s.diverge[i][0]);
        Put(o, s.diverge[i][1]);
    }
    Put(o, h.touch.release);
    Put(o, static_cast<int32_t>(h.app));
    Put(o, ret);
    Put(o, static_cast<int32_t>(h.calls.size()));
    for (const Call &c : h.calls) {
        Put(o, c.kind);
        Put(o, static_cast<int32_t>(c.args.size()));
        for (int32_t v : c.args) Put(o, v);
        Put(o, static_cast<int32_t>(c.strs.size()));
        for (const fm::Line &x : c.strs) PutStr(o, x);
    }
}

// MoveMessage's state 1 reads lines[line]: with no array or a slot past the allocated ones the original
// reads garbage or loads through NULL; emu_fieldmsg.py skips those operations on both sides.
bool TypingReadsOutside(const fm::Const &k, const fm::State &s) {
    auto mul = [](int32_t a, int32_t b) {
        return static_cast<int32_t>(static_cast<uint32_t>(a) * static_cast<uint32_t>(b));
    };
    auto sub = [](int32_t a, int32_t b) {
        return static_cast<int32_t>(static_cast<uint32_t>(a) - static_cast<uint32_t>(b));
    };
    const int32_t pl = k.page_lines;
    const int32_t m = s.next != s.state ? s.next : s.state;
    if (m != 1) return false;
    int32_t page = s.page;
    if (s.state == 2 && s.next != s.state) page = static_cast<int32_t>(static_cast<uint32_t>(page) + 1u);
    const int32_t shown = std::min(pl, sub(s.count, mul(page, pl)));
    const int32_t top = static_cast<int32_t>(static_cast<uint32_t>(mul(page, pl)) + static_cast<uint32_t>(shown));
    const int32_t line = std::max(sub(std::min(top, s.count), 1), 0);
    return !s.array || static_cast<size_t>(line) >= s.lines.size();
}

}  // namespace

int main(int argc, char **argv) {
    bool canary = false;
    int ai = 1;
    if (argc > ai && std::strcmp(argv[ai], "--canary") == 0) {
        canary = true;
        ++ai;
    }
    if (argc - ai != 2) {
        std::fprintf(stderr, "usage: fieldmsg_cases [--canary] <cases.bin> <out.bin>\n");
        return 2;
    }
    std::vector<uint8_t> in;
    if (!ReadFile(argv[ai], &in)) return 3;
    Reader r{in};
    std::vector<uint8_t> out;
    const int32_t n_cases = r.I32();
    for (int32_t ci = 0; ci < n_cases; ++ci) {
        fm::Const k;
        k.blink_mask = r.U8();
        k.key_delay = r.U8();
        k.scroll_ticks = r.U8();
        k.instant = r.U8();
        k.page_lines = r.U8();
        if (canary) k.key_delay = static_cast<uint8_t>(k.key_delay + 1);
        Host h;
        h.lang = r.I32();
        h.font.language = r.I32();
        h.font.all = r.I32() != 0;
        h.font.line_height = r.F32();
        h.font.scale = r.F32();
        fm::State s;
        s.state = r.I32();
        s.next = r.I32();
        s.speed = r.I32();
        s.flags = r.I32();
        s.align = r.I32();
        s.page = r.I32();
        s.shown = r.I32();
        s.chars = r.I32();
        s.timer = r.I32();
        s.auto_ticks = r.I32();
        s.pos = r.I32();
        s.count = r.I32();
        const int32_t nl = r.I32();
        s.array = nl >= 0;
        for (int32_t i = 0; i < nl; ++i) s.lines.push_back(r.Str());
        s.name = r.Str();
        s.sel_type = r.I32();
        s.sel_return = r.I32();
        s.sel_result = r.I32();
        s.sel_count = r.I32();
        s.sel_item_a = r.I32();
        s.sel_item_b = r.I32();
        for (size_t i = 0; i < 6; ++i) {
            s.diverge[i][0] = r.I32();
            s.diverge[i][1] = r.I32();
        }
        h.exists = r.I32() != 0;
        const bool hide = r.I32() != 0;
        const int32_t nlab = r.I32();
        for (int32_t i = 0; i < nlab; ++i) h.labels.push_back(r.Str());
        for (int i = 0; i < 3; ++i) h.sys.push_back(r.Str());
        const int32_t n_ops = r.I32();
        for (int32_t oi = 0; oi < n_ops; ++oi) {
            int32_t a[10];
            for (int32_t &v : a) v = r.I32();
            h.key = r.I32();
            h.touch.down = static_cast<uint8_t>(r.I32());
            h.touch.press = static_cast<uint8_t>(r.I32());
            h.touch.release = static_cast<uint8_t>(r.I32());
            h.upd.r40 = r.I32();
            h.upd.r44 = r.I32();
            h.upd.r48 = r.I32();
            h.text = r.Str();
            h.name = r.Str();
            h.calls.clear();
            int32_t ret = 0;
            // emu_fieldmsg.py skips SetMessage / SetMessageYesNo on a NULL lines array with old lines counted
            // (the original loads through NULL).
            if ((a[0] == 1 || a[0] == 3) && !s.array &&
                static_cast<int32_t>(static_cast<uint32_t>(s.count) - static_cast<uint32_t>(s.page) * k.page_lines) > 0)
                a[0] = 0;
            if (a[0] == 2 && TypingReadsOutside(k, s)) a[0] = 0;  // emu_fieldmsg.py typing_reads_outside()
            switch (a[0]) {
                case 1:
                    fm::SetMessage(h, k, s, a[1], a[2], a[3], a[4], a[5], a[6], a[7], a[8] != 0, a[9] != 0);
                    break;
                case 2: fm::MoveMessage(h, k, s); break;
                case 3: fm::SetMessageYesNo(h, k, s, a[1], a[2], a[3]); break;
                case 4: fm::StartMessageSelect(h, s, nullptr); break;
                case 5: ret = fm::MoveMessageSelect(h, s) ? 1 : 0; break;
                case 6: fm::DrawMessage(h, k, s, hide); break;
                case 7: fm::InitMessage(s); break;
                case 8: fm::InitMessageInfo(s); break;
                case 9: fm::ReleaseMessage(s); break;
                case 10: fm::SetMessageFlags(s, a[1], (a[2] & 1) != 0); break;
                case 11: fm::SetMessageNextMode(s, a[1]); break;
                case 12: ret = fm::IsMessageFlags(s, a[1]) ? 1 : 0; break;
                case 13: fm::InitSelectInfo(s); break;
                case 14: fm::SetDivergeInfo(s, a[1], a[2], a[3], a[4]); break;
                case 15: fm::SetDivergeParam(s, a[1], a[2], a[3]); break;
                case 16: fm::SetDivergeInfoItem(s, a[1], a[2]); break;
                case 17: fm::SetMessageDiverge(s, a[1]); break;
                case 18: ret = fm::IsMessageActive(s) ? 1 : 0; break;
                case 19: ret = fm::GetMessageWindowStartY(s); break;
                case 20: ret = fm::IsSelectReturnEnabled(s) ? 1 : 0; break;
                default: break;
            }
            PutSnap(out, s, h, ret);
        }
    }
    std::FILE *f = std::fopen(argv[ai + 1], "wb");
    if (!f) return 4;
    std::fwrite(out.data(), 1, out.size(), f);
    std::fclose(f);
    return 0;
}
