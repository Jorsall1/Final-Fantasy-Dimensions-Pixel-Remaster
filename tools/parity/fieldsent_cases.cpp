// fieldsent_cases.cpp -- the C++ side of tools/parity/emu_fieldsent.py: runs the port's SENTENCE blocks
// (game/field_sentence.cpp, Milestone 69) on the operation sequences the emulator also runs.
//
//   fieldsent_cases [--canary] <cases.bin> <out.bin>
//   The case layout is emu_fieldsent.py write_cases(); the output is one snapshot per operation (PutSnap):
//   s32 started, 16 x 18 s32 slots, 16 arrays (s32 n, -1 = NULL, then n strings), s32 return value, then the
//   call log (s32 n; per call s32 kind, s32 nargs, args, s32 nstrings, strings). A string is s32 length
//   (-1 = NULL) + bytes.
//   --canary: the port's mode 2 lines start one tick later (the harness must report mismatches).
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "game/field_name_input.h"
#include "game/field_sentence.h"

namespace fs = ffd::game::fieldsent;
namespace fw = ffd::game::font;
namespace ni = ffd::game::nameinput;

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
    float F32() {
        const int32_t v = I32();
        float f;
        std::memcpy(&f, &v, 4);
        return f;
    }
    fs::Line Str() {
        const int32_t n = I32();
        if (n < 0) return fs::Line();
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
void PutStr(std::vector<uint8_t> &o, const fs::Line &s) {
    if (!s) {
        Put(o, -1);
        return;
    }
    Put(o, static_cast<int32_t>(s->size()));
    o.insert(o.end(), s->begin(), s->end());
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
    std::vector<fs::Line> strs;
};

// emu_fieldsent.py color_hash().
int32_t ColorHash(int32_t r, int32_t g, int32_t b, int32_t a) {
    const uint32_t v = static_cast<uint32_t>(r) * 0x1000193u ^ static_cast<uint32_t>(g) * 0x3b9u ^
                       static_cast<uint32_t>(b) * 0x10001u ^ static_cast<uint32_t>(a);
    return static_cast<int32_t>(v);
}

// emu_fieldsent.py h_parse(): GameClass::StrParseMessageOneLine's stand-in.
struct NameHost : ni::Host {
    std::vector<fs::Line> msgs, defaults, names;
    int32_t member = 0;
    std::vector<struct Call> *calls = nullptr;
    ni::Line Message(int32_t n) override { return n >= 0 && static_cast<size_t>(n) < msgs.size() ? msgs[static_cast<size_t>(n)] : ni::Line(); }
    std::string ParseOneLine(const ni::Line &s) override;
    void ResetMemberName(int32_t m) override { names[static_cast<size_t>(m & 15)] = defaults[static_cast<size_t>(m & 15)]; }
};

struct Host : fs::Host {
    CaseFont font;
    int32_t lang = 0, scen = 0, map = 0;
    bool alt = false;
    fs::Line text;
    int32_t key = 0, press = 0;
    std::vector<Call> calls;

    void Log(int32_t kind, std::vector<int32_t> a = {}, std::vector<fs::Line> s = {}) {
        calls.push_back({kind, std::move(a), std::move(s)});
    }
    std::string MessageData(int32_t id) override {
        Log(1, {id});
        return text.value_or("");
    }
    fw::Font &Font() override { return font; }
    int32_t Language() override { return lang; }
    int32_t Scenario() override { return scen; }
    int32_t MapNo() override { return map; }
    bool HasAltFont() override { return alt; }
    void SetAltFontSize(int32_t size) override { Log(2, {size, 0}); }
    bool KeyTrigger(int32_t mask) override {
        Log(3, {mask});
        return key != 0;
    }
    bool TouchPress() override { return press != 0; }
    void AddTrigger(int32_t kind, int32_t value) override { Log(4, {kind, value}); }
    void DrawWindow(int32_t x, int32_t y, int32_t w, int32_t h, int32_t a) override { Log(5, {x, y, w, h, a}); }
    void SetScissor(int32_t x, int32_t y, int32_t w, int32_t h) override { Log(6, {x, y, w, h}); }
    void ResetScissor() override { Log(7); }
    int32_t GetColor(int32_t r, int32_t g, int32_t b, int32_t a) override {
        Log(8, {r, g, b, a});
        return ColorHash(r, g, b, a);
    }
    void SetColor(int32_t c) override { Log(9, {c}); }
    void DrawString(const fs::Line &s, int32_t x, int32_t y, int32_t align) override { Log(10, {x, y, align}, {s}); }
};

std::string NameHost::ParseOneLine(const ni::Line &s) {
    calls->push_back({12, {}, {s}});
    return "<" + s.value_or("") + "|" + names[static_cast<size_t>(member & 15)].value_or("") + ">";
}

void PutSnap(std::vector<uint8_t> &o, const fs::State &s, const Host &h, int32_t ret) {
    Put(o, s.started ? 1 : 0);
    for (const fs::Slot &t : s.slots)
        for (int32_t v : {t.id, t.state, t.next, t.timer, t.count, t.fade_in, t.hold, t.fade_out, t.mode, t.align,
                          t.spacing, t.x, t.y, t.w, t.h, t.color, t.fade_color, t.flags})
            Put(o, v);
    for (const auto &a : s.lines) {
        if (!a) {
            Put(o, -1);
            continue;
        }
        Put(o, static_cast<int32_t>(a->size()));
        for (const fs::Line &x : *a) PutStr(o, x);
    }
    Put(o, ret);
    Put(o, static_cast<int32_t>(h.calls.size()));
    for (const Call &c : h.calls) {
        Put(o, c.kind);
        Put(o, static_cast<int32_t>(c.args.size()));
        for (int32_t v : c.args) Put(o, v);
        Put(o, static_cast<int32_t>(c.strs.size()));
        for (const fs::Line &x : c.strs) PutStr(o, x);
    }
}

// emu_fieldsent.py draw_reads_null(): DrawSentence would load a line through a NULL array.
bool DrawReadsNull(const fs::State &s) {
    for (size_t i = 0; i < 16; ++i)
        if (s.slots[i].state != 0 && s.slots[i].count >= 1 && !s.lines[i]) return true;
    return false;
}

// emu_fieldsent.py free_overruns(): a _FREE loop would write past lines[id]'s allocation.
bool FreeOverruns(const fs::State &s, int32_t op, int32_t a) {
    auto over = [&](size_t k) {
        const int32_t i = s.slots[k].id;
        if (i < 0 || i >= 16 || !s.lines[static_cast<size_t>(i)]) return false;
        return s.slots[k].count > static_cast<int32_t>(s.lines[static_cast<size_t>(i)]->size());
    };
    if (op == 2) {
        if (!s.started) return false;
        for (size_t k = 0; k < 16; ++k)
            if (s.slots[k].state != 0 && s.slots[k].next == 0 && over(k)) return true;
        return false;
    }
    if (op == 5) {
        for (size_t k = 0; k < 16; ++k)
            if (over(k)) return true;
        return false;
    }
    if (op == 6) return over(static_cast<size_t>(a & 15));
    return false;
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
        std::fprintf(stderr, "usage: fieldsent_cases [--canary] <cases.bin> <out.bin>\n");
        return 2;
    }
    std::vector<uint8_t> in;
    if (!ReadFile(argv[ai], &in)) return 3;
    Reader r{in};
    std::vector<uint8_t> out;
    const int32_t n_cases = r.I32();
    for (int32_t ci = 0; ci < n_cases; ++ci) {
        Host h;
        h.lang = r.I32();
        h.scen = r.I32();
        h.map = r.I32();
        h.alt = r.I32() != 0;
        h.font.language = r.I32();
        h.font.all = r.I32() != 0;
        h.font.line_height = r.F32();
        h.font.scale = r.F32();
        fs::State s;
        s.started = r.I32() != 0;
        for (fs::Slot &t : s.slots) {
            int32_t *f[18] = {&t.id, &t.state, &t.next, &t.timer, &t.count, &t.fade_in, &t.hold, &t.fade_out,
                              &t.mode, &t.align, &t.spacing, &t.x, &t.y, &t.w, &t.h, &t.color, &t.fade_color, &t.flags};
            for (int32_t *v : f) *v = r.I32();
        }
        for (auto &a : s.lines) {
            const int32_t n = r.I32();
            if (n < 0) continue;
            a.emplace();
            for (int32_t i = 0; i < n; ++i) a->push_back(r.Str());
        }
        NameHost nh;
        nh.calls = &h.calls;
        const int32_t n_msgs = r.I32();
        for (int32_t i = 0; i < n_msgs; ++i) nh.msgs.push_back(r.Str());
        for (int i = 0; i < 16; ++i) nh.defaults.push_back(r.Str());
        for (int i = 0; i < 16; ++i) nh.names.push_back(r.Str());
        ni::Data menu;
        const int32_t n_ops = r.I32();
        for (int32_t oi = 0; oi < n_ops; ++oi) {
            int32_t a[5];
            for (int32_t &v : a) v = r.I32();
            h.key = r.I32();
            h.press = r.I32();
            uint8_t line[32] = {};
            for (uint8_t &c : line) c = static_cast<uint8_t>(r.I32());
            h.text = r.Str();
            h.calls.clear();
            if (a[0] == 3 && DrawReadsNull(s)) a[0] = 0;
            if (a[0] && FreeOverruns(s, a[0], a[1])) a[0] = 0;
            int32_t ret = 0;
            if (canary && a[0] == 3) {
                for (fs::Slot &t : s.slots) t.timer -= (t.mode == 2 && t.state == 1) ? 1 : 0;
                fs::DrawSentence(h, s);
                for (fs::Slot &t : s.slots) t.timer += (t.mode == 2 && t.state == 1) ? 1 : 0;
                PutSnap(out, s, h, ret);
                continue;
            }
            switch (a[0]) {
                case 1: ret = fs::ScriptSentence(h, s, line); break;
                case 2: fs::MoveSentence(h, s); break;
                case 3: fs::DrawSentence(h, s); break;
                case 4: ret = fs::IsSentenceActive(s) ? 1 : 0; break;
                case 5: fs::ReleaseSentence(s); break;
                case 6: fs::ReleaseSentence(s, a[1]); break;
                case 7: fs::InitSentenceInfo(s); break;
                case 8: fs::InitSentence(s); break;
                case 9: fs::SetSentenceNextMode(s, a[1], a[2]); break;
                case 10:
                    nh.member = a[3];
                    ni::SetMenuNameInput(nh, menu, a[1], a[2], a[3], a[4]);
                    h.Log(11, {menu.member, menu.flag},
                          {menu.text, menu.dflt, menu.prompt, nh.names[static_cast<size_t>(a[3] & 15)]});
                    break;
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
