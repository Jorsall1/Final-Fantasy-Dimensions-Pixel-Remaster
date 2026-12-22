// charact_cases.cpp -- the C++ side of tools/parity/emu_charact.py: runs the port's chara command / action core
// (game/field_charact.cpp, Milestone 73) on the operation sequences the emulator also runs.
//
//   charact_cases [--canary] <cases.bin> <out.bin>
//   The case layout is emu_charact.py write_cases(); the output is one snapshot per operation: s32 n, n state ints
//   (emu_charact.py snap()), s32 return value, then the call log (s32 n; per call s32 kind, s32 nargs, args,
//   s32 nstrings, strings).
//   --canary: MoveCharaActionOfWalk skips the loop-layer wrap on x (the harness must report mismatches).
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

#include "game/field_player.h"

namespace fc = ffd::game::fieldchr;
namespace ft = ffd::game::fieldtrig;

namespace {

constexpr int kDataSz = 0x30, kWords = 0xc8 / 4, kNArgs = 9, kFcSz = 0x200, kTblSz = 0x100, kNX = 28;
constexpr int kNAdata = 260;  // charanim_m78.py N_ADATA
constexpr int kNY = 24;       // player_m79.py NY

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
    void Bytes(void *out, size_t n) {
        auto *o = static_cast<uint8_t *>(out);
        for (size_t i = 0; i < n; ++i) o[i] = p + i < b.size() ? b[p + i] : 0;
        p += n;
    }
};

using Str = std::optional<std::string>;

void Put(std::vector<uint8_t> &o, int32_t v) {
    const auto *c = reinterpret_cast<const uint8_t *>(&v);
    o.insert(o.end(), c, c + 4);
}
void PutStr(std::vector<uint8_t> &o, const Str &s) {
    if (!s) {
        Put(o, -1);
        return;
    }
    Put(o, static_cast<int32_t>(s->size()));
    o.insert(o.end(), s->begin(), s->end());
}

struct Call {
    int32_t kind;
    std::vector<int32_t> args;
    std::vector<Str> strs;
};

struct Op {
    int32_t op = 0;
    int32_t a[kNArgs] = {};
    int32_t rs[16] = {};
    int32_t x[kNX] = {};  // the M74 scripted inputs (emu_charact.py NX)
    int32_t y[kNY] = {};  // the M79 inputs (player_m79.py)
};

struct Case {
    std::vector<std::vector<uint16_t>> chips;
    std::vector<std::vector<uint8_t>> attr;
    std::vector<fc::Layer> layers;
    std::array<fc::Attr, 32> recs{};
    std::vector<std::array<uint8_t, kDataSz>> data;
    fc::State s;
    std::array<uint8_t, kFcSz> fcb{};
    std::array<uint8_t, kTblSz> tbl{};
    ft::State trig;
    std::vector<Op> ops;
    std::array<int32_t, 10> params{};  // FieldClass+0xf46c (Milestone 76)
    // Milestone 78 (charanim_m78.py gen_state): the anime data words, the members' looks, the result block's
    // +0x2c..+0x40 (FieldClass+0xf454..0xf468).
    std::array<int32_t, kNAdata> adata{};
    std::array<fc::MemberLook, 24> members{};
    std::array<int32_t, 6> result{};
    // Milestone 79 (player_m79.py gen_state): the members' HP / condition / max HP, the map events' info stacks
    // (FieldClass+0xf418 / +0xf420; no common events), the variables FieldClass+0xe7ac.. (256 words), the keys.
    std::array<std::array<int32_t, 3>, 24> mstat{};
    ffd::game::fieldev::State ev;
    std::array<int32_t, 256> gvars{};
    uint8_t flash = 0;  // GameClass+0x169c8
};

struct H : fc::PlayerHost {
    Case &c;
    const Op *op = nullptr;
    int32_t oi = 0, nrand = 0;
    std::vector<Call> calls;
    explicit H(Case &cs) : c(cs) {}
    void Log(int32_t kind, std::vector<int32_t> args, std::vector<Str> strs = {}) {
        calls.push_back({kind, std::move(args), std::move(strs)});
    }
    int32_t DataIndex(const uint8_t *d) const {
        for (size_t i = 0; i < c.data.size(); ++i)
            if (d == c.data[i].data()) return static_cast<int32_t>(i);
        return -1;
    }
    fc::Attr ChipAttr(uint16_t chip) override { return c.recs[static_cast<size_t>(16 * (chip >> 8) + (chip & 15))]; }
    int32_t MapEventCount() override { return static_cast<int32_t>(c.data.size()); }
    const uint8_t *MapEventData(int32_t i) override { return c.data[static_cast<size_t>(i)].data(); }
    bool CheckEventAppear(const uint8_t *d) override {
        const int32_t v = (d[0x10] >> (oi & 7)) & 1;
        Log(3, {DataIndex(d), v});
        return v != 0;
    }
    ft::State &Triggers() override { return c.trig; }
    void Sprintf(const char *fmt, int32_t param, const char *name) override {
        Log(1, {param}, {Str(fmt), name ? Str(name) : Str()});
    }
    int32_t Rand(int32_t n) override {
        const int32_t v = n > 0 ? op->rs[nrand % 16] % n : 0;
        ++nrand;
        Log(7, {n, v});
        return v;
    }
    void AnimeExec(int32_t slot) override { Log(8, {slot}); }
    bool CheckEventActive(int32_t id) override {
        const int32_t v = op->x[13] & 1;
        Log(9, {id, v});
        return v != 0;
    }
    bool CheckSyncEventActive() override {
        const int32_t v = op->x[14] & 1;
        Log(10, {v});
        return v != 0;
    }
    int32_t PadCalcDir(float *len) override {
        const uint32_t bits = static_cast<uint32_t>(op->x[11]);
        std::memcpy(len, &bits, 4);
        Log(11, {op->x[10]});
        return op->x[10];
    }
    int32_t PadCalcSubDir() override {
        Log(12, {op->x[12]});
        return op->x[12];
    }
    int32_t GetResultCommonEvent(int32_t id) override {
        if (op->op >= 100 && op->op <= 120) {  // M79: the body IsSaveEnabled / IsDiseaseDamageEnabled inline (player_m79.py hooks)
            Log(22, {id});
            int32_t i = -1;
            for (size_t k = 0; k < c.data.size(); ++k)
                if (fc::GetBuffToWord(c.data[k].data(), 0) == id) {
                    i = static_cast<int32_t>(k);
                    break;
                }
            Log(23, {i, 1});
            c.gvars[128] = op->y[7];  // FieldClass+0xe9ac
            return c.gvars[128];
        }
        Log(13, {id, op->x[15]});
        return op->x[15];
    }
    fc::State &St() override { return c.s; }
    int32_t EventIDToIndex(int32_t id) override {  // run for real in the emulator (no common events)
        for (size_t i = 0; i < c.data.size(); ++i)
            if (fc::GetBuffToWord(c.data[i].data(), 0) == id) return static_cast<int32_t>(i);
        return -1;
    }
    void LoadCharaImage(int32_t k, int32_t image, int32_t palette) override { Log(14, {k, image, palette}); }
    void SprintfId(const char *fmt, int32_t id) override { Log(1, {id}, {Str(fmt)}); }
    int32_t WorkVariable(int32_t i) override { return op->x[i % 16]; }  // emu_charact.py m76_vars
    // Milestone 78 (charanim_m78.py hooks).
    int32_t AnimeDataWord(int32_t i) override { return i >= 0 && i < kNAdata ? c.adata[static_cast<size_t>(i)] : 0; }
    void SetAnimeData(int32_t slot, int32_t offset) override { Log(15, {slot, offset}); }
    int32_t GetTexture(int32_t slot) override {
        Log(16, {slot});
        return slot & 0xff;
    }
    void SetImageList(int32_t slot, int32_t index, int32_t tex) override { Log(17, {slot, index, tex}); }
    void DisposeImage(int32_t slot) override { Log(18, {slot}); }
    void LoadCharaTexture(int32_t index, int32_t image, int32_t palette) override { Log(19, {index, image, palette}); }
    void SprintfN(const char *fmt, const int32_t *v, int32_t n) override {
        Log(1, std::vector<int32_t>(v, v + n), {Str(fmt)});
    }
    fc::MemberLook PartyMemberLook(int32_t slot) override {
        Log(20, {slot});
        return c.members[static_cast<size_t>(((slot % 24) + 24) % 24)];
    }
    fc::MemberLook MemberLookAt(int32_t m) override {
        return m >= 0 && m < 24 ? c.members[static_cast<size_t>(m)] : fc::MemberLook{};
    }
    int32_t ControlMemberPos() override {
        Log(21, {op->x[26]});
        return op->x[26];
    }
    // Milestone 79 (player_m79.py hooks).
    int32_t PartyMember(int32_t slot) override {
        Log(20, {slot});
        if (slot >= 0 && slot <= 7 && ((op->y[0] >> slot) & 1)) return -1;
        return ((slot % 24) + 24) % 24;
    }
    int32_t &MW(int32_t m, int32_t off) {
        return c.mstat[static_cast<size_t>(m)][off == fc::kMemberHp ? 0 : off == fc::kMemberCond ? 1 : 2];
    }
    int32_t MemberWord(int32_t m, int32_t off) override { return MW(m, off); }
    void SetMemberWord(int32_t m, int32_t off, int32_t v) override { MW(m, off) = v; }
    bool HasAnimeData() override { return !(op->y[0] & 0x200); }
    void ReserveSE(int32_t id) override { Log(24, {id}); }
    void ReserveSE2(int32_t id) override { Log(25, {id}); }
    void SetDamageFlash() override { c.flash = 1; }
    int32_t GlobalVariable(int32_t i) override { return c.gvars[static_cast<size_t>(i)]; }
    int32_t MenuChangeWord() override { return op->y[2]; }
    const ffd::game::fieldev::State &Events() override { return c.ev; }
    void SprintfStr(const char *fmt, const char *s1, const char *s2) override {
        std::vector<Str> v{Str(fmt), Str(s1)};
        if (s2) v.push_back(Str(s2));
        Log(1, {}, v);
    }
};

int32_t PyMod(int32_t v, int32_t n) { return ((v % n) + n) % n; }

// charanim_m78.py fix_pokes: the generator constraints applied before a Milestone 78 op (the line's chara byte and
// the player sentinel a[8] are patched into `o`).
void FixM78(Case &c, Op &o) {
    fc::State &s = c.s;
    const auto rd = [&](int32_t k, int32_t off) -> int32_t & { return s.c[static_cast<size_t>(k)].at(off); };
    const auto find = [&](int32_t t) {
        for (int32_t j = 0; j < 64; ++j)
            if (rd(j, 0) == t) return j;
        return -1;
    };
    const auto sane = [&](int32_t k, bool allow_none) {
        static constexpr int32_t kSane[6][3] = {{0x78, 0, 9},   {0x9c, 0, 7},  {0x60, 0, 3},
                                                {0x2c, 0, 255}, {0x50, 0, 63}, {0xac, 0, 255}};
        for (const auto &q : kSane) {
            int32_t &v = rd(k, q[0]);
            if (v < q[1] || v > q[2]) v = q[0] == 0x78 ? PyMod(v, q[2] + 1) : (v & q[2]);
        }
        int32_t &v = rd(k, 0x04);
        if (v < (allow_none ? -1 : 0) || v > 63) v &= 63;
    };
    std::vector<int32_t> ev;
    for (const auto &d : c.data) ev.push_back(static_cast<int16_t>(d[0] << 8 | d[1]));
    const auto is_ev = [&](int32_t t) { return std::find(ev.begin(), ev.end(), t) != ev.end(); };
    const int32_t player = s.player, fc_b = c.fcb[0xb];
    if (o.op == 81 && (o.x[16] & 0xff) == fc::kOpEventAnime) {
        std::array<uint8_t, 48> l{};
        std::memcpy(l.data(), &o.x[16], 48);
        int32_t t = (l[3] & 1) ? o.x[l[4] % 16] : l[4];
        int32_t k = -1;
        if ((o.a[8] & 1) || !is_ev(t)) {
            t = rd(player, 0);
            if (t < 0 || t > 255) {
                t = fc_b;
                rd(player, 0) = t;
            }
            for (int32_t j = 0; j < player; ++j)
                if (rd(j, 0) == t) rd(j, 0) = -1;
            l[4] = static_cast<uint8_t>(t);
            l[3] &= 0xfe;
            k = player;
        } else {
            k = find(t);
            if (k < 0) {
                k = t & 63;
                rd(k, 0) = t;
            }
        }
        sane(k, false);
        if (l[1] == 3) {
            const int32_t src = (l[3] & 2) ? o.x[l[5] % 16] : l[5];
            int32_t k2 = find(src);
            if (k2 < 0) {
                k2 = (src & 63) ^ ((src & 63) == k ? 1 : 0);
                rd(k2, 0) = src;
            }
            sane(k2, false);
        }
        std::memcpy(&o.x[16], l.data(), 48);
        return;
    }
    switch (o.op) {
        case 85: case 86: case 87: case 91: case 92: case 93: case 97: {
            const int32_t k = (o.a[8] & 1) ? player : o.a[0];
            sane(k, o.op == 93);
            if (o.op == 92 && k != player && !is_ev(rd(k, 0)))
                rd(k, 0) = ev.empty() ? fc_b : ev[static_cast<size_t>(k) % ev.size()];
            o.a[0] = k;
            return;
        }
        case 121:  // charanim_m78.py fix_pokes: every chara in use
            for (int32_t k = 0; k < 64; ++k)
                if (rd(k, 0) != -1) sane(k, false);
            return;
        case 99: {
            int32_t k = find(o.a[2]);
            if (k < 0) {
                k = o.a[2] & 63;
                rd(k, 0) = o.a[2];
            }
            sane(k, true);
            return;
        }
        default: return;
    }
}

// player_m79.py fix_pokes: MovePlayer's chara events have charas; the player's +0x5c in 0..7; for the control member
// loads +0x2c / +0x50 / +0x04.
void FixM79(Case &c, int32_t op) {
    if (op == 116)  // chara events without a chara (GetAfterPosition(NULL)): chara ID & 63 (^ 1 for the player)
        for (const auto &d : c.data) {
            if (d[7]) continue;
            const int32_t ev = static_cast<int16_t>(d[0] << 8 | d[1]);
            if (fc::GetCharaOfEventID(c.s, ev) >= 0) continue;
            const int32_t k = (ev & 63) ^ ((ev & 63) == c.s.player ? 1 : 0);
            c.s.c[static_cast<size_t>(k)].at(fc::kId) = ev;
        }
    fc::Chara &p = c.s.c[static_cast<size_t>(c.s.player)];
    int32_t &look = p.at(0x5c);
    if (look < 0 || look > 7) look &= 7;
    if (op < 117 || op > 119) return;
    int32_t &sp = p.at(0x2c);
    if (sp < 0 || sp > 255) sp &= 255;
    int32_t &an = p.at(0x50);
    if (an < 0 || an > 63) an &= 63;
    int32_t &im = p.at(0x04);
    if (im < -1 || im > 63) im &= 63;
}

// emu_charact.py m76_line: op 81's line = x[16..27] little-endian.
std::array<uint8_t, 48> M76Line(const Op &o) {
    std::array<uint8_t, 48> b{};
    std::memcpy(b.data(), &o.x[16], 48);
    return b;
}

// emu_charact.py event_buf: op 73's 0x40-byte event data.
std::array<uint8_t, 0x40> EventBuf(int32_t seed, int32_t id) {
    std::array<uint8_t, 0x40> b{};
    uint32_t v = static_cast<uint32_t>(seed);
    for (uint8_t &x : b) {
        v = v * 1103515245u + 12345u;
        x = static_cast<uint8_t>(v >> 24);
    }
    b[0] = static_cast<uint8_t>(static_cast<uint32_t>(id) >> 8);
    b[1] = static_cast<uint8_t>(id);
    b[0x36] &= 7;
    for (int i = 0x28; i <= 0x2a; ++i) b[static_cast<size_t>(i)] %= 41;
    b[0x3c] &= 7;
    return b;
}

void Snap(std::vector<uint8_t> &o, const Case &c, int32_t op, int32_t ret, const std::vector<Call> &calls) {
    const bool init = op >= 71 && op <= 73;  // emu_charact.py INIT_OPS: + player / anime slot / +0xfc28 / the lists
    const bool m76 = op >= 74 && op <= 121;  // emu_charact.py M76_OPS + M78_OPS + M79_OPS: + look / lists / params
    const bool m79 = op >= 100 && op <= 120;  // player_m79.py M79_OPS (op 121: Milestone 92, M78 words)
    Put(o, 64 * kWords + 64 * 5 + 1 + 64 + 6 + (init ? 3 : 0) + (op == 71 ? 64 * 32 : 0) +
               (m76 ? 1 + 64 * 32 + 1 + 10 + 192 + 1 + 6 : 0) + (m79 ? 5 + 24 * 3 : 0));
    for (const fc::Chara &ch : c.s.c)
        for (int32_t v : ch.w) Put(o, v);
    for (const fc::AnimCtrl &a : c.s.anim) {
        Put(o, static_cast<int32_t>(static_cast<uint32_t>(a.d60())));
        Put(o, static_cast<int32_t>(static_cast<uint32_t>(a.d60() >> 32)));
        Put(o, a.id());
        Put(o, static_cast<int32_t>(a.f88()));
        Put(o, static_cast<int32_t>(a.f94()));
    }
    Put(o, c.trig.count);
    for (const ft::Entry &e : c.trig.e) {
        Put(o, e.kind);
        Put(o, e.param);
    }
    const fc::State::Ctl &t = c.s.ctl;
    Put(o, t.pad_a2);
    Put(o, t.pad_a4);
    Put(o, static_cast<int32_t>(t.pad_b8));
    Put(o, t.fc20);
    Put(o, t.fc21);
    Put(o, t.fc24);
    if (init) {
        Put(o, c.s.player);
        Put(o, c.s.player_anim);
        Put(o, t.fc28);
    }
    if (op == 71)
        for (const auto &lst : c.s.cmds)
            for (int32_t v : lst) Put(o, v);
    if (m76) {
        Put(o, c.s.look);
        for (const auto &lst : c.s.cmds)
            for (int32_t v : lst) Put(o, v);
        Put(o, c.s.g169cc);
        for (int32_t v : c.params) Put(o, v);
        for (const fc::ImageInfo &in : c.s.img) {  // M78: the image infos, +0xdc10, the result block's +0x2c..
            Put(o, in.image);
            Put(o, in.palette);
            Put(o, in.refs);
        }
        Put(o, c.s.dc10);
        for (int32_t v : c.result) Put(o, v);
    }
    if (m79) {  // M79: the mode words, the damage flash byte, the members' HP / condition / max HP
        Put(o, t.c18);
        Put(o, t.c20);
        Put(o, t.c28);
        Put(o, t.c2c);
        Put(o, c.flash);
        for (const auto &m : c.mstat)
            for (int32_t v : m) Put(o, v);
    }
    Put(o, ret);
    Put(o, static_cast<int32_t>(calls.size()));
    for (const Call &cl : calls) {
        Put(o, cl.kind);
        Put(o, static_cast<int32_t>(cl.args.size()));
        for (int32_t a : cl.args) Put(o, a);
        Put(o, static_cast<int32_t>(cl.strs.size()));
        for (const Str &s : cl.strs) PutStr(o, s);
    }
}

int32_t RunOp(H &h, Case &c, const Op &o) {
    fc::State &s = c.s;
    const int32_t *a = o.a;
    switch (o.op) {
        case 1: fc::SetCharaState(h, s, a[0], a[1]); return 0;
        case 2: fc::SetCharaAppear(h, s, a[0]); return 0;
        case 3: fc::SetCharaHide(h, s, a[0]); return 0;
        case 4: fc::EndCharaStateEvent(s, a[0]); return 0;
        case 5: fc::InitCharaStateWait(h, s, a[0]); return 0;
        case 6: fc::InitCharaStateAuto(h, s, a[0]); return 0;
        case 7: fc::InitCharaStateControl(h, s, a[0]); return 0;
        case 8: fc::InitCharaStateEvent(h, s, a[0]); return 0;
        case 9: fc::InitCharaStateHide(h, s, a[0]); return 0;
        case 10: fc::SetCharaEventActionStart(h, s, a[0], a[1], a[2], a[3], a[4]); return 0;
        case 11: fc::SetCharaCommand(h, s, a[0], a[1], (a[2] & 1) != 0); return 0;
        case 12: return fc::PatternToWaitCommandOfAuto(a[0]);
        case 13: fc::SetNextCharaCommand(h, s, a[0]); return 0;
        case 14: return fc::IsCharaActionActive(s, a[0]);
        case 15: return fc::MoveCharaAction(h, s, a[0]);
        case 16: fc::MoveCharaActionBefore(s, a[0]); return 0;
        case 17: fc::MoveCharaActionOfWalk(s, a[0]); return 0;
        case 18: fc::MoveCharaActionOfJump(s, a[0]); return 0;
        case 19: fc::MoveCharaActionOfFly(s, a[0]); return 0;
        case 20: fc::MoveCharaActionAfter(h, s, a[0]); return 0;
        case 21: return fc::GetLayerOfPosition(h, s, a[0], a[1], a[2]);
        case 22: fc::UpdateCharaAnimeDir(s, a[0]); return 0;
        case 23: return fc::IsCharaFrequencyMax(s, a[0]);
        case 24: return fc::IsCharaCommandSync(a[1]);
        case 25: return fc::IsValidCharaCommand(h, s, a[0], a[1]);
        case 26: return fc::CommandToAction(s, a[0], a[1]);
        case 27: return fc::WalkCommandToDirCommand(h, s, a[0], a[1]);
        case 28: return fc::CommandToMoveDir(h, s, a[0], a[1]);
        case 29: return fc::GetAfterPosition(h, s, a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7]);
        case 30: return fc::CommandToMoveDirOfLook(h, s, a[0], a[1]);
        case 31: return fc::CommandToPose(s, a[0], a[1]);
        case 32: return fc::CommandToFrequency(s, a[0], a[1]);
        case 33: return fc::CommandToAlpha(s, s.c[static_cast<size_t>(a[0])], a[1]);
        case 34: return fc::CommandToFlags(s, a[0], a[1]);
        case 35: return fc::CommandToSpeed(s, a[0], a[1], a[2]);
        case 36: fc::SetCharaAction(h, s, a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], a[8]); return 0;
        case 37: return fc::GetAfterPosition(h, s, a[0]);
        case 38: return fc::CalcCharaAnimeSpeed(s, a[0]);
        case 39: return fc::GetCommandFlags(a[0]);
        case 40: return fc::CommandToAction(a[1]);
        case 41: return fc::CommandToMoveDir(h, s, a[0], a[1], a[2], a[3]);
        case 42: return fc::GetDirOfRelative(a[0], a[1], a[2], a[3]);
        case 43: return fc::GetDirOfRandom(h, a[0]);
        case 44: return fc::CommandToPose(a[1]);
        case 45: return fc::CommandToFrequency(s, a[0], a[1], a[2]);
        case 46: return fc::CommandToSpeed(s, a[0], a[1]);
        case 47: return fc::CommandToAlpha(s, a[0], a[1]);
        case 48: return fc::CommandToFlags(a[0], a[1]);
        case 49: return fc::GetAfterPositionOfWalk(h, s, a[0], a[1], a[2], a[3]);
        case 50: return fc::GetAfterPositionOfJump(h, s, a[0], a[2], a[3], a[4], a[5], a[6], a[7]);
        case 51: return fc::GetCommandTurnCount(a[0]);
        case 52: return fc::CompressPosition(a[0], a[1], a[2]);
        case 53: return fc::CompressPosition(a[0], a[1], a[2], a[3], a[4]);
        case 54: return fc::CompressPosition(a[0], a[1], a[2], a[3]);
        case 55: return fc::GetParabolaY(a[0], a[1], a[2]);
        case 56: fc::MoveCharaWait(h, s, a[0]); return 0;
        case 57: fc::MoveCharaAuto(h, s, a[0]); return 0;
        case 58: fc::MoveCharaHide(h, s, a[0]); return 0;
        case 59: fc::MoveCharaControl(h, s, a[0]); return 0;
        case 60: return fc::GetPassFlagsOfAuto(h, s, a[0]);
        case 61: return fc::PassFlagsToCharaCommand(h, a[0], (a[1] & 1) != 0);
        case 62: return fc::SetMoveCharaControlParam(h, s, a[0], a[1]);
        case 63: return fc::GetPassFlagsOfControl(h, s, a[0], a[1]);
        case 64: return fc::GetPassFlags(h, s, a[0], a[1]);
        case 65: return fc::KeyStateToMoveFlag(s, a[0]);
        case 66: return fc::GetPassFlags(h, s, a[0], a[1], a[2], a[3], a[4]);
        case 67:
        case 68: return fc::GetBuffToWord(s.fconst, a[1]);
        case 69: return fc::KeyState(s, a[0]);
        case 70: fc::MoveChara(h, s); return 0;
        case 71: fc::InitChara(s); return 0;
        case 72: fc::InitPlayer(h, s, a[0], a[1], a[2], a[3]); return 0;
        case 73: {
            const std::array<uint8_t, 0x40> b = EventBuf(a[1], a[2]);
            fc::InitEventDataOfChara(h, s, b.data());
            return 0;
        }
        case 74: fc::SetCharaPosition(s, a[0], a[1], a[2], a[3], a[4]); return 0;
        case 75: fc::SetCharaPosition(s, a[0], a[1], a[2], a[3], a[4], a[5]); return 0;
        case 76: fc::SetCharaLookDir(s.c[static_cast<size_t>(a[0])], a[1]); return 0;
        case 77: fc::SetCharaLookDir(s.c[static_cast<size_t>(a[0])], a[1], (a[2] & 1) != 0); return 0;
        case 78: fc::SetLookChara(s, a[0]); return 0;
        case 79: fc::InitCharaCommands(s, a[0]); return 0;
        case 80: return fc::IsEventActorActionActive(s, a[0]);
        case 81: {
            const std::array<uint8_t, 48> l = M76Line(o);
            fc::MoveScriptChara(h, s, l.data(), a[0], c.params.data(), c.result.data());
            return 0;
        }
        // Milestone 78 (charanim_m78.py).
        case 82: return fc::CharaAnimeTypeToDir(a[0]);
        case 83: return fc::CharaAnimeTypeToTop(a[0]);
        case 84: return fc::GetCharaImageInfo(a[0]);
        case 85: return fc::GetCharaAnimeTypeTop(s, a[0]);
        case 86: return fc::GetCharaAnimeTypeOffset(s, a[0]);
        case 87: fc::SetCharaAnime(s, a[0], a[1], a[2]); return 0;
        case 88: return fc::CharaActionToAnimeAction(a[0]);
        case 89: return fc::GetCharaAnimeTypeTop(s, a[0], a[1]);
        case 90: return fc::GetCharaAnimeTypeOffset(s, a[0], a[1]);
        case 91: fc::SetCharaAnimeControl(h, s, a[0]); return 0;
        case 92: fc::UpdateCharaAnimeChanged(h, s, a[0]); return 0;
        case 93: fc::LoadCharaImage(h, s, a[0], a[1], a[2]); return 0;
        case 94: return fc::GetCharaImageInfoID(s, a[0], a[1]);
        case 95: return fc::GetEmptyCharaImageInfoID(s);
        case 96: return fc::AddCharaImageInfo(h, s, a[0], a[1]);
        case 97: fc::RemoveCharaImageInfo(h, s, a[0]); return 0;
        case 98: fc::ReleaseCharaImage(h, s); return 0;
        case 121: fc::LoadMapCharaAnime(h, s); return 0;
        case 99: {
            const std::array<uint8_t, 0x40> b = EventBuf(a[1], a[2]);
            fc::ReloadEventDataOfChara(h, s, b.data());
            return 0;
        }
        // Milestone 79 (player_m79.py).
        case 100: h.Log(26, {}, {Str(fc::GetModeName(a[0]))}); return 0;
        case 101: fc::SetNextMode(h, s, a[0]); return 0;
        case 102: fc::SetNextMode(h, s, a[0], a[1]); return 0;
        case 103: return fc::IsUpdateMode(s);
        case 104: return fc::KeyTrigger(s, a[0]);
        case 105: return fc::IsMenuChangeEnabled(h);
        case 106: return fc::IsSaveEnabled(h, s);
        case 107: return fc::IsSaveMenuEnabled(h, s);
        case 108: return fc::IsDiseaseDamageEnabled(h, s);
        case 109: return fc::IsAttributeEffect(a[0], a[1]);
        case 110: return fc::GetFloorAttributeOfChara(h, s, a[0]);
        case 111: return fc::IsDamagedFloor(h, s);
        case 112: fc::DamagedFloor(h, s); return 0;
        case 113: return fc::IsDamagedPoison(h, s);
        case 114: fc::DamagedPoison(h, s); return 0;
        case 115: return fc::IsMovePlayerActive(h, s);
        case 116: fc::MovePlayer(h, s); return 0;
        case 117: fc::SetControlMember(h, s, a[0]); return 0;
        case 118: fc::InitControlMember(h, s); return 0;
        case 119: fc::InitControlMemberOfData(h, s); return 0;
        case 120: return fc::IsControlMemberChanged(h, s, a[0]);
        default: return 0;
    }
}

}  // namespace

int main(int argc, char **argv) {
    int ai = 1;
    if (ai < argc && !std::strcmp(argv[ai], "--canary")) {
        fc::g_act_canary = true;
        ++ai;
    } else if (ai < argc && !std::strcmp(argv[ai], "--canary2")) {
        fc::g_act_canary2 = true;
        fc::g_tick_canary = true;
        fc::g_script_canary = true;
        ++ai;
    } else if (ai < argc && !std::strcmp(argv[ai], "--canary3")) {
        fc::g_anim_canary = true;  // M78: LoadCharaImage's recycle path skips the reference count
        ++ai;
    } else if (ai < argc && !std::strcmp(argv[ai], "--canary4")) {
        fc::g_player_canary = true;  // M79: DamagedFloor divides by field_constant +0x83 instead of +0x84
        ++ai;
    }
    if (argc - ai != 2) {
        std::fprintf(stderr, "usage: charact_cases [--canary] <cases.bin> <out.bin>\n");
        return 2;
    }
    std::vector<uint8_t> in;
    if (!ReadFile(argv[ai], &in)) {
        std::fprintf(stderr, "charact_cases: cannot read %s\n", argv[ai]);
        return 1;
    }
    Reader r{in};
    std::vector<uint8_t> out;
    const int32_t n = r.I32();
    for (int32_t ci = 0; ci < n; ++ci) {
        Case c;
        fc::Map &m = c.s.map;
        m.width = r.I32();
        m.height = r.I32();
        m.layer_count = r.I32();
        const size_t cells = static_cast<size_t>(m.width) * static_cast<size_t>(m.height);
        c.chips.resize(static_cast<size_t>(m.layer_count));
        c.attr.resize(static_cast<size_t>(m.layer_count));
        c.layers.resize(static_cast<size_t>(m.layer_count));
        for (size_t l = 0; l < c.layers.size(); ++l) {
            fc::Layer &ly = c.layers[l];
            ly.has_chips = static_cast<uint8_t>(r.I32());
            ly.has_attr = static_cast<uint8_t>(r.I32());
            ly.loop_x = static_cast<uint8_t>(r.I32());
            ly.loop_y = static_cast<uint8_t>(r.I32());
            c.chips[l].resize(cells);
            r.Bytes(c.chips[l].data(), cells * 2);
            c.attr[l].resize(cells);
            r.Bytes(c.attr[l].data(), cells);
            ly.chips = c.chips[l].data();
            ly.attr = c.attr[l].data();
        }
        m.layers = c.layers.data();
        for (fc::Attr &rec : c.recs) {
            rec.pass = r.I32();
            rec.flags = r.I32();
        }
        c.data.resize(static_cast<size_t>(r.I32()));
        for (auto &d : c.data) r.Bytes(d.data(), kDataSz);
        for (fc::Chara &ch : c.s.c)
            for (int32_t &v : ch.w) v = r.I32();
        c.s.player = r.I32();
        c.s.player_anim = c.s.player;  // emu_charact.py: [+0x9a70] starts at the player's slot
        for (auto &lst : c.s.cmds)
            for (int32_t &v : lst) v = r.I32();
        for (fc::AnimCtrl &an : c.s.anim) {
            const uint32_t lo = static_cast<uint32_t>(r.I32()), hi = static_cast<uint32_t>(r.I32());
            an.set_d60(static_cast<uint64_t>(hi) << 32 | lo);
            an.set_id(r.I32());
            an.set_f88(static_cast<uint32_t>(r.I32()));
            an.set_f94(static_cast<uint32_t>(r.I32()));
        }
        r.Bytes(c.fcb.data(), kFcSz);
        r.Bytes(c.tbl.data(), kTblSz);
        c.s.fconst = c.fcb.data();
        c.s.anime_tbl = c.tbl.data();
        c.s.g169cc = r.I32();
        c.trig.count = r.I32();
        for (int32_t k = 0; k < c.trig.count; ++k) {
            c.trig.e[static_cast<size_t>(k)].kind = r.I32();
            c.trig.e[static_cast<size_t>(k)].param = r.I32();
        }
        for (fc::ImageInfo &in : c.s.img) {  // charanim_m78.py gen_state
            in.image = r.I32();
            in.palette = r.I32();
            in.refs = r.I32();
        }
        for (int32_t &v : c.adata) v = r.I32();
        for (fc::MemberLook &m : c.members) {
            m.image = static_cast<int16_t>(r.I32());
            m.palette = r.I32() & 0xff;
            m.set = r.I32() & 0xff;
        }
        for (auto &m : c.mstat)  // player_m79.py gen_state
            for (int32_t &v : m) v = r.I32();
        c.ev.map_count = static_cast<int32_t>(c.data.size());
        c.ev.common_count = 0;
        c.ev.counts.assign(c.data.size(), 0);
        c.ev.stacks.assign(c.data.size(), {});
        for (size_t i = 0; i < c.data.size(); ++i) {
            c.ev.counts[i] = r.I32();
            c.ev.stacks[i][0].active = r.I32();
            c.ev.stacks[i][0].parallel = r.I32();
        }
        c.ops.resize(static_cast<size_t>(r.I32()));
        for (Op &o : c.ops) {
            o.op = r.I32();
            for (int32_t &v : o.a) v = r.I32();
            for (int32_t &v : o.rs) v = r.I32();
            for (int32_t &v : o.x) v = r.I32();
            for (int32_t &v : o.y) v = r.I32();
        }
        H h(c);
        for (size_t oi = 0; oi < c.ops.size(); ++oi) {
            h.op = &c.ops[oi];
            h.oi = static_cast<int32_t>(oi);
            h.nrand = 0;
            h.calls.clear();
            Op o = c.ops[oi];
            // The per-op inputs (emu_charact.py run()): chara pokes for chara-first ops, then the control words.
            if ((o.op >= 56 && o.op <= 66 && o.op != 61 && o.op != 65) || o.op == 70)
                for (int pi = 0; pi < 4; ++pi)
                    if (o.x[16 + 2 * pi] >= 0) c.s.c[static_cast<size_t>(o.a[0])].at(o.x[16 + 2 * pi]) = o.x[17 + 2 * pi];
            if (o.op == 70) {  // emu_charact.py: a pattern-2 chara's map event index is valid (else pattern 3)
                const int32_t nd = static_cast<int32_t>(c.data.size());
                for (fc::Chara &ch : c.s.c)
                    if (ch.at(0x3c) == 2) {
                        if (nd) ch.at(0x4c) = ((ch.at(0x4c) % nd) + nd) % nd;
                        else ch.at(0x3c) = 3;
                    }
            }
            if (o.op == 81) {  // emu_charact.py m76_fix: CHARA_POSITION_CHANGE's chara ID is loaded
                const std::array<uint8_t, 48> l = M76Line(o);
                if (l[0] == fc::kOpCharaPosition) {
                    const int32_t id = (l[2] & 1) ? o.x[l[3] % 16] : l[3];
                    if (fc::GetCharaOfEventID(c.s, id) < 0) c.s.c[static_cast<size_t>(id & 63)].at(fc::kId) = id;
                }
            }
            if ((o.op >= 82 && o.op <= 99) || o.op == 121 || (o.op == 81 && (o.x[16] & 0xff) == fc::kOpEventAnime)) FixM78(c, o);
            int32_t saved_player = -2;
            if (o.op >= 100 && o.op <= 120) {  // player_m79.py: the M79 inputs
                const int32_t player = c.s.player;
                if ((o.y[0] & 0x400) && c.trig.count < 32) {
                    c.trig.e[static_cast<size_t>(c.trig.count)] = {0x13, 0};
                    ++c.trig.count;
                }
                for (int pi = 0; pi < 8; ++pi)
                    if (o.y[8 + 2 * pi] >= 0) c.s.c[static_cast<size_t>(player)].at(o.y[8 + 2 * pi]) = o.y[9 + 2 * pi];
                FixM79(c, o.op);
                if (o.op == 110 && (o.a[8] & 1)) o.a[0] = player;
                c.s.ctl.trig = o.y[1];
                c.s.dc31 = static_cast<uint8_t>(o.y[3]);
                c.s.dc36 = static_cast<uint8_t>(o.y[3] >> 8);
                c.s.ctl.c28 = o.y[4];
                c.s.ctl.c2c = o.y[5];
                c.gvars.fill(0);
                c.gvars[c.fcb[0x2f]] = o.y[6];
                c.flash = 0;
                if (o.y[0] & 0x100) {
                    saved_player = c.s.player;
                    c.s.player = -1;
                }
            }
            fc::State::Ctl &t = c.s.ctl;
            t.keys = o.x[0];
            t.config = o.x[1];
            t.touch6 = static_cast<uint8_t>(o.x[2]);
            t.touch7 = static_cast<uint8_t>(o.x[3]);
            t.e468 = o.x[4];
            t.e46c = o.x[5];
            t.c18 = o.x[6];
            t.c20 = o.x[7];
            t.fbd0 = o.x[8];
            t.g184 = static_cast<uint32_t>(o.x[9]);
            const int32_t ret = RunOp(h, c, o);
            if (saved_player != -2) c.s.player = saved_player;
            Snap(out, c, o.op, ret, h.calls);
        }
    }
    std::FILE *f = std::fopen(argv[ai + 1], "wb");
    if (!f) return 1;
    std::fwrite(out.data(), 1, out.size(), f);
    std::fclose(f);
    return 0;
}
