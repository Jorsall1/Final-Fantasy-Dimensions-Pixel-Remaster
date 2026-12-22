// text_cases.cpp -- the C++ side of tools/parity/emu_text.py: runs the port's message text parser
// (game/text_parse.cpp, Milestone 66) on cases the emulator also runs.
//
//   text_cases [--canary] <cases.bin> <out.bin>
//   cases.bin (little endian): the world, then the cases.
//     World: s32 party (GameClass+0x21424); s32 party_words[64] (GameClass+0x21428..);
//       s32 usv[16] (GameClass+0x4df80); then 7 string tables, each s32 count + count strings:
//       members (the +0 names of GameClass+0x1a180 + i * 0x4c4), items (GameClass+0x25380 + i * 0x60),
//       jobs, commands, passives, magic, usm (GameClass+0x4dfc0).
//       A string is s32 length (-1 = NULL) + bytes.
//     Case: s32 op, a, b, c; string s, t.
//   GetVariable(type, n) / BSC_GetValue(type, n) return Formula(kind, type, n) (as emu_text.py).
//   Output per case: s32 ret; s32 n_calls; s32 calls[3 * n_calls] (kind 1 GetVariable / 2 BSC_GetValue,
//     type, n); s32 n_strings; strings.
//   ops: 1 StrParseMessageOneLine(s)  2 StrParseMessage(s, a)  3 StrParseMessage(s)  4 StrParseLine(s, a)
//        5 StrParseWords(s, a)  6 StrGetTagEnd(s, a)  7 StrParseRegular(s)  8 StrRegularToType(s)
//        9 StrRegularToIndex(s, a)  10 StrGetRegularName(a, b)  11 StrGetLineCount(s)
//        12 StrGetLineCount(s, a)  13 StrGetLineBreak(s, a, t)  14 ATOI(s, a = 1: NULL)
//        15 GetSystemMessage (s = the raw entry)  16 GetMessageData(n) (s)  17 GetMessageData(a, n)
//        (s = field raw, t = system raw)  18 GetMessageNameData(a, n) (s)
//   --canary: MemberName appends "x" (the harness must report mismatches).
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "game/text_parse.h"

namespace tx = ffd::game::text;

namespace {

bool g_canary = false;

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
    bool ok(size_t n) const { return p + n <= b.size(); }
    int32_t I32() {
        int32_t v = 0;
        if (ok(4)) std::memcpy(&v, &b[p], 4);
        p += 4;
        return v;
    }
    tx::CStr Str() {
        const int32_t n = I32();
        if (n < 0) return tx::CStr();
        std::string s;
        if (ok(static_cast<size_t>(n))) s.assign(reinterpret_cast<const char *>(&b[p]), static_cast<size_t>(n));
        p += static_cast<size_t>(n);
        return s;
    }
    std::vector<tx::CStr> Table() {
        const int32_t n = I32();
        std::vector<tx::CStr> t;
        for (int32_t i = 0; i < n && ok(4); ++i) t.push_back(Str());
        return t;
    }
};

// The emulator hooks' return values (emu_text.py formula()).
int32_t Formula(int32_t kind, int32_t type, int32_t n) {
    const uint32_t u = static_cast<uint32_t>(n);
    if (u % 5u == 4u) return static_cast<int32_t>(u * 0x9E3779B1u + static_cast<uint32_t>(type) * 0x85EBCA6Bu + static_cast<uint32_t>(kind));
    return static_cast<int32_t>((u * 7u + static_cast<uint32_t>(type) * 3u + static_cast<uint32_t>(kind)) % 16u);
}

struct Host : tx::TextHost {
    int32_t party = 0;
    std::vector<int32_t> party_words, usv;
    std::vector<tx::CStr> members, items, jobs, commands, passives, magic, usm;
    std::vector<int32_t> calls;
    static tx::CStr At(const std::vector<tx::CStr> &t, int64_t i) {
        return i >= 0 && static_cast<size_t>(i) < t.size() ? t[static_cast<size_t>(i)] : tx::CStr();
    }
    int32_t GetVariable(int32_t type, int32_t n) override {
        calls.insert(calls.end(), {1, type, n});
        return Formula(1, type, n);
    }
    int32_t BscGetValue(int32_t type, int32_t n) override {
        calls.insert(calls.end(), {2, type, n});
        return Formula(2, type, n);
    }
    tx::CStr MemberName(int64_t n) override {
        tx::CStr s = At(members, n);
        if (g_canary && s) *s += "x";
        return s;
    }
    int32_t PartySlotWord(int32_t n) override {
        const int64_t i = static_cast<int64_t>(party) * 8 + n;
        return i >= 0 && static_cast<size_t>(i) < party_words.size() ? party_words[static_cast<size_t>(i)] : 0;
    }
    tx::CStr ItemName(uint32_t n) override { return At(items, n); }
    tx::CStr JobName(int32_t n) override { return At(jobs, n); }
    tx::CStr CommandName(int32_t n) override { return At(commands, n); }
    tx::CStr PassiveName(int32_t n) override { return At(passives, n); }
    tx::CStr MagicName(int32_t n) override { return At(magic, n); }
    int32_t UserValue(int32_t n) override {
        return n >= 0 && static_cast<size_t>(n) < usv.size() ? usv[static_cast<size_t>(n)] : 0;
    }
    tx::CStr UserMessage(int32_t n) override { return At(usm, n); }
};

void Put32(std::vector<uint8_t> &o, int32_t v) {
    uint8_t b[4];
    std::memcpy(b, &v, 4);
    o.insert(o.end(), b, b + 4);
}

void PutStr(std::vector<uint8_t> &o, const tx::CStr &s) {
    if (!s) {
        Put32(o, -1);
        return;
    }
    Put32(o, static_cast<int32_t>(s->size()));
    o.insert(o.end(), s->begin(), s->end());
}

}  // namespace

int main(int argc, char **argv) {
    int ai = 1;
    if (ai < argc && std::strcmp(argv[ai], "--canary") == 0) {
        g_canary = true;
        ++ai;
    }
    if (argc - ai != 2) {
        std::fprintf(stderr, "usage: text_cases [--canary] <cases.bin> <out.bin>\n");
        return 2;
    }
    std::vector<uint8_t> in;
    if (!ReadFile(argv[ai], &in)) {
        std::fprintf(stderr, "text_cases: cannot read %s\n", argv[ai]);
        return 1;
    }
    Reader r{in};
    Host h;
    h.party = r.I32();
    for (int i = 0; i < 64; ++i) h.party_words.push_back(r.I32());
    for (int i = 0; i < 16; ++i) h.usv.push_back(r.I32());
    h.members = r.Table();
    h.items = r.Table();
    h.jobs = r.Table();
    h.commands = r.Table();
    h.passives = r.Table();
    h.magic = r.Table();
    h.usm = r.Table();
    std::vector<uint8_t> out;
    while (r.ok(16)) {
        const int32_t op = r.I32(), a = r.I32(), b = r.I32(), c = r.I32();
        (void)c;
        const tx::CStr s0 = r.Str(), t0 = r.Str();
        const std::string s = s0 ? *s0 : std::string(), t = t0 ? *t0 : std::string();
        h.calls.clear();
        int32_t ret = 0;
        std::vector<tx::CStr> strs;
        switch (op) {
        case 1: strs.push_back(tx::StrParseMessageOneLine(h, s)); break;
        case 2:
        case 3: {
            std::vector<std::string> lines;
            if (op == 2) tx::StrParseMessage(h, s, a, &lines);
            else tx::StrParseMessage(h, s, &lines);
            for (const std::string &l : lines) strs.push_back(l);
            break;
        }
        case 4: strs.push_back(tx::StrParseLine(h, s, a)); break;
        case 5: strs.push_back(tx::StrParseWords(h, s, a)); break;
        case 6: ret = tx::StrGetTagEnd(s, a); break;
        case 7: strs.push_back(tx::StrParseRegular(h, s)); break;
        case 8: ret = tx::StrRegularToType(s); break;
        case 9: ret = tx::StrRegularToIndex(s, a); break;
        case 10: strs.push_back(tx::StrGetRegularName(h, a, b)); break;
        case 11: ret = tx::StrGetLineCount(s); break;
        case 12: ret = tx::StrGetLineCount(s, a); break;
        case 13: ret = tx::StrGetLineBreak(s, a, t); break;
        case 14: ret = tx::Atoi(a ? tx::CStr() : s0); break;
        case 15: strs.push_back(tx::GetSystemMessage(h, s)); break;
        case 16: strs.push_back(tx::GetMessageData(h, s)); break;
        case 17: strs.push_back(tx::GetMessageData(h, a, s, t)); break;
        case 18: strs.push_back(tx::GetMessageNameData(h, a, s)); break;
        default: break;
        }
        Put32(out, ret);
        Put32(out, static_cast<int32_t>(h.calls.size() / 3));
        for (int32_t v : h.calls) Put32(out, v);
        Put32(out, static_cast<int32_t>(strs.size()));
        for (const tx::CStr &x : strs) PutStr(out, x);
    }
    std::FILE *f = std::fopen(argv[ai + 1], "wb");
    if (!f) return 1;
    std::fwrite(out.data(), 1, out.size(), f);
    std::fclose(f);
    return 0;
}
