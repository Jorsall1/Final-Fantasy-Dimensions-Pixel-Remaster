// var_cases.cpp -- the C++ side of tools/parity/emu_var.py: runs the port's script flags / variables, references,
// conditions and resets (game/field_var.cpp, Milestone 80) on the operation sequences the emulator also runs.
//
//   var_cases [--canary] <cases.bin> <out.bin>
//   The case layout is emu_var.py write_cases(); the output is one snapshot per operation (emu_var.py read_snap):
//   s32 x NINTS (dc36, chapter, language, flag word 5, menu flags, oob, +0xf46c x 10, result block x 17, out x 16,
//   member looks 32 x {b9, b6}), the region bytes (s32 length + bytes), s32 return value, a string (s32 length,
//   -1 = none), then the call log (s32 n; per call s32 kind, s32 nargs, args, s32 nstrings, strings).
//   --canary: CalculateVariable's "-=" computes right - left (the harness must report mismatches).
#include <array>
#include <cstdio>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

#include "game/field_var.h"

namespace fv = ffd::game::fieldvar;

namespace {

constexpr int kNReg = 17, kNEnc = 256, kNOut = 16, kLine = 64, kNRv = 16;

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
    void Bytes(uint8_t *out, size_t n) {
        if (p + n <= b.size()) std::memcpy(out, &b[p], n);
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
    std::array<int32_t, 8> a{};
    std::array<uint8_t, kLine + 16> line{};
    std::array<int32_t, kNRv> rv{};
};

struct Host : fv::Host {
    std::vector<Call> calls;
    const Op *op = nullptr;
    int k = 0;
    std::array<int32_t, kNEnc> enc{};
    std::array<uint8_t, 32> b9{};
    std::array<int16_t, 32> b6{};
    int32_t oob = 0;

    int32_t Next() { return op->rv[static_cast<size_t>(k++ % kNRv)]; }
    void Log(int32_t kind, std::vector<int32_t> args, std::vector<Str> strs = {}) {
        calls.push_back({kind, std::move(args), std::move(strs)});
    }
    void Sprintf(const char *fmt, const std::vector<int32_t> &ints, const char *str) override {
        Log(1, ints, {Str(fmt), str ? Str(str) : Str()});
    }
    int32_t Rand(int32_t n) override {
        Log(2, {n});
        return Next();
    }
    int32_t Ref(int32_t kind, int32_t a, int32_t b, int32_t c) {
        Log(kind, {a, b, c});
        return Next();
    }
    int32_t GetReferenceChara(int32_t a, int32_t b, int32_t c) override { return Ref(3, a, b, c); }
    int32_t GetReferenceParty(int32_t a, int32_t b, int32_t c) override { return Ref(4, a, b, c); }
    int32_t GetReferenceEvent(int32_t a, int32_t b, int32_t c) override { return Ref(5, a, b, c); }
    int32_t GetReferenceItem(int32_t a, int32_t b, int32_t c) override { return Ref(6, a, b, c); }
    int32_t GetReferenceBattle(int32_t a, int32_t b, int32_t c) override { return Ref(7, a, b, c); }
    int32_t GetReferenceEtc(int32_t a, int32_t b, int32_t c) override { return Ref(8, a, b, c); }
    int32_t GetReferenceMapPosition(int32_t a, int32_t b, int32_t c) override { return Ref(9, a, b, c); }
    int32_t GetReferenceMap(int32_t a, int32_t b, int32_t c) override { return Ref(10, a, b, c); }
    int32_t EncountWord(int32_t i) override {
        if (i < 0 || i >= kNEnc) {
            ++oob;
            return 0;
        }
        return enc[static_cast<size_t>(i)];
    }
    void SetMemberLook(int32_t member, uint8_t v9, int16_t v6) override {
        if (member < 0 || member >= 32) {
            ++oob;
            return;
        }
        b9[static_cast<size_t>(member)] = v9;
        b6[static_cast<size_t>(member)] = v6;
    }
    int32_t GetMemberNo(int32_t member) override {
        Log(11, {member});
        return Next();
    }
    int32_t GetControlMemberPos() override {
        Log(12, {});
        return Next();
    }
    int32_t GetPartyMemberID(int32_t pos) override {
        Log(13, {pos});
        return Next();
    }
    void InitControlMember() override {
        Log(14, {});
        Next();
    }
};

}  // namespace

int main(int argc, char **argv) {
    int ai = 1;
    if (ai < argc && std::strcmp(argv[ai], "--canary") == 0) {
        fv::g_canary = true;
        ++ai;
    }
    if (argc - ai != 2) {
        std::fprintf(stderr, "usage: var_cases [--canary] <cases.bin> <out.bin>\n");
        return 2;
    }
    std::vector<uint8_t> in;
    if (!ReadFile(argv[ai], &in)) {
        std::fprintf(stderr, "cannot read %s\n", argv[ai]);
        return 1;
    }
    Reader r{in};
    std::vector<uint8_t> out;
    const int32_t n_cases = r.I32();
    for (int32_t ci = 0; ci < n_cases; ++ci) {
        fv::State s;
        Host h;
        r.Bytes(s.m.data(), s.m.size());
        s.dc36 = static_cast<uint8_t>(r.I32());
        s.chapter = r.I32();
        s.language = r.I32();
        s.sys_flags = static_cast<uint32_t>(r.I32());
        s.menu_flags = static_cast<uint32_t>(r.I32());
        std::array<int32_t, 10> params{};
        for (auto &v : params) v = r.I32();
        std::array<int32_t, kNReg> reg{};
        for (auto &v : reg) v = r.I32();
        for (auto &v : h.enc) v = r.I32();
        const int32_t n_ops = r.I32();
        for (int32_t oi = 0; oi < n_ops; ++oi) {
            Op o;
            o.op = r.I32();
            for (auto &v : o.a) v = r.I32();
            r.Bytes(o.line.data(), kLine);
            for (auto &v : o.rv) v = r.I32();
            h.op = &o;
            h.k = 0;
            h.calls.clear();
            std::array<int32_t, kNOut> outw{};
            const auto &a = o.a;
            const uint8_t *l = o.line.data();
            int32_t ret = 0;
            Str rs;
            switch (o.op) {
                case 1: ret = fv::GetFlagSize(a[0]); break;
                case 2: ret = fv::GetVariableSize(a[0]); break;
                case 3: ret = fv::GetFlagValue(h, s, a[0], a[1]); break;
                case 4: fv::SetFlagValue(s, a[0], a[1], a[2]); break;
                case 5: fv::SetFlag(s, a[0], a[1], (a[2] & 1) != 0); break;
                case 6: ret = fv::IndexToBit(a[0]); break;
                case 7: ret = fv::IndexToOffset(a[0]); break;
                case 8: ret = fv::GetVariable(h, s, a[0], a[1]); break;
                case 9: fv::SetVariable(s, a[0], a[1], a[2]); break;
                case 10: ret = fv::IsFlagEnabled(h, s, a[0], a[1]) ? 1 : 0; break;
                case 11: fv::ScriptIf(h, s, l, reg.data(), params.data()); break;
                case 12: ret = fv::GetReferenceIndex(s, (a[0] & 1) != 0, a[1]); break;
                case 13: ret = fv::GetReference(h, s, a[0], a[1], a[2], a[3]); break;
                case 14: ret = fv::CheckCondition(h, a[0], a[1], a[2]) ? 1 : 0; break;
                case 15: fv::SetRegistryNegative(reg.data(), a[0]); break;
                case 16: fv::SetReferenceFlag(h, s, a[0], a[1], a[2]); break;
                case 17: ret = fv::GetReferenceFlag(h, s, a[0], a[1], a[2]); break;
                case 18: fv::SetReferenceVariable(h, s, a[0], a[1], a[2], a[3], a[4], a[5], a[6]); break;
                case 19: ret = fv::GetReferenceVariable(h, s, a[0], a[1], a[2]); break;
                case 20: ret = fv::CalculateVariable(h, a[0], a[1], a[2]); break;
                case 21: rs = fv::GetReferenceName(a[0]); break;
                case 22: ret = fv::GetReferenceOperator(a[0], a[1], a[2]); break;
                case 23: ret = fv::GetReferenceFlagState(a[0], a[1], a[2]); break;
                case 24: ret = fv::GetReferenceConstant(a[0], a[1], a[2]); break;
                case 25: ret = fv::GetReferenceInput(a[0], a[1], a[2]); break;
                case 26: ret = fv::GetReferenceRandom(h, a[0], a[1], a[2]); break;
                case 27: ret = fv::GetReferenceEncount(h, a[0], a[1], a[2]); break;
                case 28: rs = fv::GetFlagName(a[0]); break;
                case 29: rs = fv::GetVariableName(a[0]); break;
                case 30: rs = fv::GetOperatorName(a[0]); break;
                case 31: rs = fv::GetCalcOperatorName(a[0]); break;
                case 32: fv::InitFlags(s); break;
                case 33: fv::InitFlags(s, a[0]); break;
                case 34: fv::InitVariables(s); break;
                case 35: fv::InitVariables(s, a[0]); break;
                case 36: fv::InitFlagAndVariableOfStart(s); break;
                case 37: fv::InitFlagAndVariableOfSelect(s); break;
                case 38: fv::InitFlagAndVariableOfLoad(s); break;
                case 39: fv::InitFlagAndVariableOfContinue(s); break;
                case 40: fv::InitFlagAndVariableOfReload(s); break;
                case 41: ret = fv::KeyWaitParamToKeyFlags(a[0]); break;
                case 42: ret = fv::KeyWaitParamToVariableType(a[0]); break;
                case 43: ret = fv::KeyWaitParamToVariableIndex(a[0]); break;
                case 44: ret = fv::GetInputKeys(a[0], a[1]); break;
                case 45: ret = fv::GetBuffToLong(l, a[0]); break;
                case 46: fv::ReadScriptVariableParamsOfShort(s, l, a[0], a[1], outw.data()); break;
                case 47: fv::ReadScriptVariableParamsOfByte(s, l, a[0], a[1], outw.data()); break;
                case 48: fv::ReadScriptVariableParams(s, l, a[0], a[1], outw.data(), a[2]); break;
                case 49: fv::MoveScriptVar(h, s, l, reg.data(), params.data()); break;
                default: break;
            }
            // Snapshot.
            Put(out, s.dc36);
            Put(out, s.chapter);
            Put(out, s.language);
            Put(out, static_cast<int32_t>(s.sys_flags));
            Put(out, static_cast<int32_t>(s.menu_flags));
            Put(out, s.oob + h.oob);
            for (int32_t v : params) Put(out, v);
            for (int32_t v : reg) Put(out, v);
            for (int32_t v : outw) Put(out, v);
            for (size_t m = 0; m < 32; ++m) {
                Put(out, h.b9[m]);
                Put(out, h.b6[m]);
            }
            Put(out, static_cast<int32_t>(s.m.size()));
            out.insert(out.end(), s.m.begin(), s.m.end());
            Put(out, ret);
            PutStr(out, rs);
            Put(out, static_cast<int32_t>(h.calls.size()));
            for (const Call &c : h.calls) {
                Put(out, c.kind);
                Put(out, static_cast<int32_t>(c.args.size()));
                for (int32_t v : c.args) Put(out, v);
                Put(out, static_cast<int32_t>(c.strs.size()));
                for (const Str &x : c.strs) PutStr(out, x);
            }
        }
    }
    std::FILE *f = std::fopen(argv[ai + 1], "wb");
    if (!f) return 1;
    std::fwrite(out.data(), 1, out.size(), f);
    std::fclose(f);
    return 0;
}
