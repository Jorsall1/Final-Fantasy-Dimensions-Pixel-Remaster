// mapchg_cases.cpp -- the port side of tools/parity/emu_mapchg.py (Milestone 98): MoveScript MAP_WRITE (0x2f) and
// MAP_FLAGS_CHANGE (0x64) through the verified fieldchr::MoveScriptChara on a generated map / flag state.
//
// usage: mapchg_cases [--canary] <cases.bin> <out.bin>
// Case (LE int32 unless noted): w, h, layer count n, then per layer has_chips, has_attr, rate_x, rate_y,
// chips u16[w*h], attr u8[w*h]; dc28, dc2c, dc30..dc35 (8 words); 256 work variables; the line (64 bytes).
// Output per case: per layer rate_x, rate_y, chips, attr; the 8 flag words; the 10 parameter words.
//
// This software may be modified and distributed under the terms of the MIT license.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "game/field_charscript.h"

namespace fc = ffd::game::fieldchr;

namespace {

[[noreturn]] void Bad(const char *what) {
    std::fprintf(stderr, "mapchg_cases: unexpected host call %s\n", what);
    std::exit(3);
}

// Only WorkVariable is reachable from the two handlers; every other host call is a harness error.
class Host : public fc::ScriptHost {
public:
    fc::State *s = nullptr;
    const int32_t *vars = nullptr;
    int32_t WorkVariable(int32_t i) override { return i >= 0 && i < 256 ? vars[i] : (Bad("WorkVariable range"), 0); }
    fc::Attr ChipAttr(uint16_t) override { Bad("ChipAttr"); }
    int32_t GetAfterPosition(int32_t) override { Bad("GetAfterPosition"); }
    int32_t MapEventCount() override { Bad("MapEventCount"); }
    const uint8_t *MapEventData(int32_t) override { Bad("MapEventData"); }
    bool CheckEventAppear(const uint8_t *) override { Bad("CheckEventAppear"); }
    ffd::game::fieldtrig::State &Triggers() override { Bad("Triggers"); }
    void Sprintf(const char *, int32_t, const char *) override { Bad("Sprintf"); }
    void SetNextCharaCommand(int32_t) override { Bad("SetNextCharaCommand"); }
    void SetCharaState(int32_t, int32_t) override { Bad("SetCharaState"); }
    void MoveCharaAction(int32_t) override { Bad("MoveCharaAction"); }
    bool CheckEventActive(int32_t) override { Bad("CheckEventActive"); }
    bool CheckSyncEventActive() override { Bad("CheckSyncEventActive"); }
    int32_t PadCalcDir(float *) override { Bad("PadCalcDir"); }
    int32_t PadCalcSubDir() override { Bad("PadCalcSubDir"); }
    int32_t GetResultCommonEvent(int32_t) override { Bad("GetResultCommonEvent"); }
    int32_t Rand(int32_t) override { Bad("Rand"); }
    void AnimeExec(int32_t) override { Bad("AnimeExec"); }
    fc::State &St() override { return *s; }
    int32_t EventIDToIndex(int32_t) override { Bad("EventIDToIndex"); }
    void LoadCharaImage(int32_t, int32_t, int32_t) override { Bad("LoadCharaImage"); }
    void SprintfId(const char *, int32_t) override { Bad("SprintfId"); }
    int32_t AnimeDataWord(int32_t) override { Bad("AnimeDataWord"); }
    void SetAnimeData(int32_t, int32_t) override { Bad("SetAnimeData"); }
    int32_t GetTexture(int32_t) override { Bad("GetTexture"); }
    void SetImageList(int32_t, int32_t, int32_t) override { Bad("SetImageList"); }
    void DisposeImage(int32_t) override { Bad("DisposeImage"); }
    void LoadCharaTexture(int32_t, int32_t, int32_t) override { Bad("LoadCharaTexture"); }
    void SprintfN(const char *, const int32_t *, int32_t) override { Bad("SprintfN"); }
    fc::MemberLook PartyMemberLook(int32_t) override { Bad("PartyMemberLook"); }
    fc::MemberLook MemberLookAt(int32_t) override { Bad("MemberLookAt"); }
    int32_t ControlMemberPos() override { Bad("ControlMemberPos"); }
};

struct Reader {
    std::vector<uint8_t> b;
    size_t p = 0;
    bool ok() const { return p < b.size(); }
    int32_t I() {
        int32_t v = 0;
        std::memcpy(&v, &b[p], 4);
        p += 4;
        return v;
    }
    void Bytes(void *d, size_t n) {
        std::memcpy(d, &b[p], n);
        p += n;
    }
};

}  // namespace

int main(int argc, char **argv) {
    int a = 1;
    if (argc > a && !std::strcmp(argv[a], "--canary")) {
        fc::g_mapchg_canary = true;
        ++a;
    }
    if (argc - a != 2) {
        std::fprintf(stderr, "usage: mapchg_cases [--canary] <cases.bin> <out.bin>\n");
        return 2;
    }
    Reader r;
    if (FILE *f = std::fopen(argv[a], "rb")) {
        std::fseek(f, 0, SEEK_END);
        r.b.resize(static_cast<size_t>(std::ftell(f)));
        std::fseek(f, 0, SEEK_SET);
        if (std::fread(r.b.data(), 1, r.b.size(), f) != r.b.size()) return 2;
        std::fclose(f);
    } else {
        return 2;
    }
    FILE *out = std::fopen(argv[a + 1], "wb");
    if (!out) return 2;
    auto put = [&](const void *d, size_t n) { std::fwrite(d, 1, n, out); };
    static fc::State s;  // large (the chara records)
    while (r.ok()) {
        const int32_t w = r.I(), h = r.I(), n = r.I();
        const size_t cells = static_cast<size_t>(w) * static_cast<size_t>(h);
        std::vector<fc::Layer> layers(static_cast<size_t>(n));
        std::vector<std::vector<uint16_t>> chips(static_cast<size_t>(n), std::vector<uint16_t>(cells));
        std::vector<std::vector<uint8_t>> attr(static_cast<size_t>(n), std::vector<uint8_t>(cells));
        for (int32_t i = 0; i < n; ++i) {
            fc::Layer &L = layers[static_cast<size_t>(i)];
            L.has_chips = static_cast<uint8_t>(r.I());
            L.has_attr = static_cast<uint8_t>(r.I());
            L.rate_x = r.I();
            L.rate_y = r.I();
            r.Bytes(chips[static_cast<size_t>(i)].data(), cells * 2);
            r.Bytes(attr[static_cast<size_t>(i)].data(), cells);
            L.chips = chips[static_cast<size_t>(i)].data();
            L.attr = attr[static_cast<size_t>(i)].data();
        }
        s.map.width = w;
        s.map.height = h;
        s.map.layer_count = n;
        s.map.layers = layers.data();
        s.dc28 = r.I();
        s.dc2c = r.I();
        s.dc30 = static_cast<uint8_t>(r.I());
        s.dc31 = static_cast<uint8_t>(r.I());
        s.dc32 = static_cast<uint8_t>(r.I());
        s.dc33 = static_cast<uint8_t>(r.I());
        s.dc34 = static_cast<uint8_t>(r.I());
        s.dc35 = static_cast<uint8_t>(r.I());
        int32_t vars[256];
        r.Bytes(vars, sizeof(vars));
        uint8_t line[64];
        r.Bytes(line, sizeof(line));
        int32_t params[10];
        for (int32_t &p : params) p = 0x5a5a5a5a;  // the harness plants the same pattern in FieldClass+0xf46c
        int32_t result[6] = {};
        Host host;
        host.s = &s;
        host.vars = vars;
        fc::MoveScriptChara(host, s, line, 0, params, result);
        for (int32_t i = 0; i < n; ++i) {
            const fc::Layer &L = layers[static_cast<size_t>(i)];
            put(&L.rate_x, 4);
            put(&L.rate_y, 4);
            put(chips[static_cast<size_t>(i)].data(), cells * 2);
            put(attr[static_cast<size_t>(i)].data(), cells);
        }
        const int32_t fl[8] = {s.dc28, s.dc2c, s.dc30, s.dc31, s.dc32, s.dc33, s.dc34, s.dc35};
        put(fl, sizeof(fl));
        put(params, sizeof(params));
    }
    std::fclose(out);
    return 0;
}
