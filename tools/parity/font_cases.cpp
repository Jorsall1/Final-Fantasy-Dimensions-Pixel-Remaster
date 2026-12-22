// font_cases.cpp -- the C++ side of tools/parity/emu_font.py: runs the port's string measure / wrap
// (game/font_wrap.cpp, Milestone 67) on cases the emulator also runs.
//
//   font_cases [--canary] <cases.bin> <out.bin>
//   cases.bin (little endian), per case: s32 op, a, b, c, d, e (max width), lang, flags; f32 line_height,
//     scale; s32 length + the string bytes (length -1 = NULL). The string is copied into a buffer with
//     16 zero bytes after it (the original reads a truncated UTF-8 sequence past its NUL).
//     flags bit 0: every glyph exists; bit 1: out list (ops 10 / 11 / 13).
//   Glyph(c): width 4 + (h >> 8) % 29 with h = c * 0x9E3779B1; null for c = -1 and, unless flags bit 0,
//     for h >> 27 == 31 (as emu_font.py's h_glyph).
//   Output per case: s32 ret, s32 w, s32 h, s32 lines, s32 ok (0: the original never returns / aborts);
//     s32 n_traces + n x (s32 x, y, color, draw, string); s32 n_strings + strings (s32 len + bytes).
//   ops: 1 GetUTF8Size(s + a)  2 GetUTF8Char(s + a)  3 Length_MLS(s)  4 PointerOfIndex_MLS(s, a)
//        5 CharAt_MLS(s, a)  6 CalcWordEnd(s, lang)  7 DrawString(s, a, b, c, d)  8 GetStringWidth(s)
//        9 GetUniCharWidth(a)  10 DrawStringR(s, a, b, c, d, e)  11 GetStringSizeR(s, e)
//        12 CalcStrLineCount(s, e)  13 CreateStrParseMessage(s, e)
//   Pointer results (ops 4 / 6) are returned as the offset from s, or -1 for NULL.
//   --canary: CalcWordEnd treats '-' as a plain letter (the harness must report mismatches).
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "game/font_wrap.h"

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

struct CaseFont : fw::Font {
    bool all = false;
    int32_t width = 0;
    struct Tr {
        int32_t x, y, color, draw;
        std::string s;
    };
    std::vector<Tr> traces;
    const int32_t *Glyph(int32_t c) override {
        if (c == -1) return nullptr;
        const uint32_t h = static_cast<uint32_t>(c) * 0x9E3779B1u;
        if (!all && (h >> 27) == 31u) return nullptr;
        width = static_cast<int32_t>(4 + (h >> 8) % 29u);
        return &width;
    }
    void Trace(const char *s, int32_t x, int32_t y, int32_t color, bool draw) override {
        traces.push_back({x, y, color, draw ? 1 : 0, s});
    }
};

void Put(std::vector<uint8_t> &o, int32_t v) {
    uint8_t b[4];
    std::memcpy(b, &v, 4);
    o.insert(o.end(), b, b + 4);
}
void PutS(std::vector<uint8_t> &o, const std::string &s) {
    Put(o, static_cast<int32_t>(s.size()));
    o.insert(o.end(), s.begin(), s.end());
}

}  // namespace

int main(int argc, char **argv) {
    int ai = 1;
    const bool canary = argc > 1 && !std::strcmp(argv[1], "--canary");
    if (canary) ++ai;
    if (argc - ai < 2) {
        std::fprintf(stderr, "usage: font_cases [--canary] <cases.bin> <out.bin>\n");
        return 2;
    }
    std::vector<uint8_t> in;
    if (!ReadFile(argv[ai], &in)) return 1;
    std::vector<uint8_t> o;
    size_t p = 0;
    const auto i32 = [&]() {
        int32_t v = 0;
        if (p + 4 <= in.size()) std::memcpy(&v, &in[p], 4);
        p += 4;
        return v;
    };
    const auto f32 = [&]() {
        float v = 0;
        if (p + 4 <= in.size()) std::memcpy(&v, &in[p], 4);
        p += 4;
        return v;
    };
    while (p + 4 <= in.size()) {
        const int32_t op = i32(), a = i32(), b = i32(), c = i32(), d = i32(), e = i32(), lang = i32(), flags = i32();
        CaseFont f;
        f.line_height = f32();
        f.scale = f32();
        f.language = lang;
        f.all = (flags & 1) != 0;
        const int32_t n = i32();
        std::vector<char> buf;
        const char *s = nullptr;
        if (n >= 0) {
            buf.assign(in.begin() + static_cast<long>(p), in.begin() + static_cast<long>(p) + n);
            buf.resize(buf.size() + 16, 0);
            s = buf.data();
            p += static_cast<size_t>(n);
        }
        int32_t ret = 0, w = 0, h = 0, lines = 0, ok = 1;
        std::vector<std::string> out;
        std::vector<std::string> *outp = (flags & 2) ? &out : nullptr;
        const auto off = [&](const char *q) { return q ? static_cast<int32_t>(q - s) : -1; };
        switch (op) {
            case 1: ret = fw::GetUTF8Size(s ? s + a : nullptr); break;
            case 2: ret = fw::GetUTF8Char(s ? s + a : nullptr); break;
            case 3: ret = fw::Length_MLS(s); break;
            case 4: ret = off(fw::PointerOfIndex_MLS(s, a)); break;
            case 5: ret = fw::CharAt_MLS(s, a); break;
            case 6:
                if (canary && s) {
                    std::string t(s);
                    for (char &ch : t)
                        if (ch == '-') ch = 'x';
                    t.resize(t.size() + 16, 0);
                    ret = off(fw::CalcWordEnd(t.data(), lang) ? s + (fw::CalcWordEnd(t.data(), lang) - t.data()) : nullptr);
                } else {
                    ret = off(fw::CalcWordEnd(s, lang));
                }
                break;
            case 7: ret = fw::DrawString(f, s, a, b, c, d != 0); break;
            case 8: ret = fw::GetStringWidth(f, s); break;
            case 9: ret = fw::GetUniCharWidth(f, a); break;
            case 10: ok = fw::DrawStringR(f, s, a, b, c, d != 0, w, h, e, &lines, outp) ? 1 : 0; break;
            case 11: ok = fw::GetStringSizeR(f, s, w, h, e, &lines, outp) ? 1 : 0; break;
            case 12: ret = fw::CalcStrLineCount(f, s, e); break;
            case 13: fw::CreateStrParseMessage(f, s, e, outp); break;
            default: break;
        }
        if (op == 12 || op == 13) {  // ok is DrawStringR's (run once more for the flag: no state)
            CaseFont g;
            g.line_height = f.line_height;
            g.scale = f.scale;
            g.language = lang;
            g.all = f.all;
            int32_t w2 = 0, h2 = 0, l2 = 0;
            ok = fw::GetStringSizeR(g, s, w2, h2, e, &l2, nullptr) ? 1 : 0;
        }
        Put(o, ret);
        Put(o, w);
        Put(o, h);
        Put(o, lines);
        Put(o, ok);
        Put(o, static_cast<int32_t>(f.traces.size()));
        for (const auto &t : f.traces) {
            Put(o, t.x);
            Put(o, t.y);
            Put(o, t.color);
            Put(o, t.draw);
            PutS(o, t.s);
        }
        Put(o, static_cast<int32_t>(out.size()));
        for (const auto &t : out) PutS(o, t);
    }
    std::FILE *fo = std::fopen(argv[ai + 1], "wb");
    if (!fo) return 1;
    std::fwrite(o.data(), 1, o.size(), fo);
    std::fclose(fo);
    return 0;
}
