// scroll_cases.cpp -- the port side of tools/parity/emu_scroll.py (Milestone 100): FieldClass's scroll records, the
// oblique / zoom / view mode state, the MoveScript MAP_SCROLL / VIEW_MODE_CHANGE / OBLIQUE / MAP_ZOOM lines and the
// map flag readers, run as op sequences through game/field_scroll.cpp.
//
// usage: scroll_cases [--canary] <cases.bin> <out.bin>
// Case (LE int32): see emu_scroll.py pack_case. Output per op: kNOut int32 (ret, minimap loads, releases, overflow
// count, overflow kind, view, next view, oblique 5, zoom 5, trigger count, 32 trigger pairs, the 6 result words),
// then the records (layer count x 12 words).
//
// This software may be modified and distributed under the terms of the MIT license.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

#include "game/field_scroll.h"

namespace fc = ffd::game::fieldchr;
namespace fs = ffd::game::fieldscr;
namespace ft = ffd::game::fieldtrig;

namespace {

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
    float F() {
        float v = 0;
        std::memcpy(&v, &b[p], 4);
        p += 4;
        return v;
    }
    void Bytes(void *d, size_t n) {
        std::memcpy(d, &b[p], n);
        p += n;
    }
};

struct THost final : ft::Host {
    int32_t ovf = 0, ovf_kind = 0;
    void Overflow(const char *name, int32_t) override {
        ++ovf;
        ovf_kind = std::strcmp(name, "oblique") == 0 ? 24 : std::strcmp(name, "map_zoom_end") == 0 ? 33 : -1;
    }
    bool KeyTrigger(int32_t) override { return false; }
    bool KeyState(int32_t) override { return false; }
    bool TouchPress() override { return false; }
    int32_t Scenario() override { return 0; }
    bool IsPaletteChange(int32_t) override { return false; }
    bool IsPlayBGM() override { return false; }
    bool CharaActionRunning(int32_t) override { return false; }
    int32_t SelectValue(int32_t) override { return 0; }
    void SetVariable(int32_t, int32_t, int32_t) override {}
};

struct Host final : fs::Host {
    THost th;
    ft::State trig;
    int32_t loads = 0, releases = 0, dungeon = 0, config = 0;
    fs::MapDataList maps;
    ft::Host &TrigHost() override { return th; }
    ft::State &Triggers() override { return trig; }
    void LoadMiniMap() override { ++loads; }
    void ReleaseMiniMap() override { ++releases; }
    int32_t DungeonMap() override { return dungeon; }
    int32_t MiniMapConfig() override { return config; }
    const fs::MapDataList &MapData() override { return maps; }
};

}  // namespace

int main(int argc, char **argv) {
    int ai = 1;
    if (argc > 1 && std::strcmp(argv[1], "--canary") == 0) {
        fs::g_scroll_canary = true;
        ai = 2;
    }
    if (argc - ai < 2) return 2;
    Reader r;
    {
        FILE *f = std::fopen(argv[ai], "rb");
        if (!f) return 2;
        uint8_t buf[65536];
        size_t n;
        while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) r.b.insert(r.b.end(), buf, buf + n);
        std::fclose(f);
    }
    FILE *out = std::fopen(argv[ai + 1], "wb");
    if (!out) return 2;
    static std::vector<uint8_t> fconst(0x200);
    while (r.ok()) {
        auto c = std::make_unique<fc::State>();
        fs::State s;
        Host h;
        // The map, the layers, the flags.
        c->map.width = r.I();
        c->map.height = r.I();
        const int32_t nl = r.I();
        std::vector<fc::Layer> layers(static_cast<size_t>(nl));
        for (fc::Layer &L : layers) {
            L.rate_x = r.I();
            L.rate_y = r.I();
        }
        c->map.layer_count = nl;
        c->map.layers = layers.data();
        c->dc30 = static_cast<uint8_t>(r.I());
        c->dc32 = static_cast<uint8_t>(r.I());
        c->dc33 = static_cast<uint8_t>(r.I());
        c->dc34 = static_cast<uint8_t>(r.I());
        r.Bytes(fconst.data(), fconst.size());
        c->fconst = fconst.data();
        s.screen_w = r.F();
        s.screen_h = r.F();
        s.fl0 = static_cast<uint8_t>(r.I());
        s.shake_x = r.I();
        s.shake_y = r.I();
        // The records (nl, allocated by the harness).
        s.allocated = true;
        s.rec.resize(static_cast<size_t>(nl));
        for (fs::Rec &x : s.rec) r.Bytes(&x, sizeof x);
        *s.view = r.I();
        *s.next_view = r.I();
        r.Bytes(s.obl, 20);
        r.Bytes(s.zoom, 20);
        h.trig.count = r.I();
        for (ft::Entry &e : h.trig.e) {
            e.kind = r.I();
            e.param = r.I();
        }
        int32_t result[6];
        for (int32_t &x : result) x = r.I();
        h.dungeon = r.I();
        h.config = r.I();
        const int32_t ng = r.I();
        for (int32_t g = 0; g < ng; ++g) {
            std::vector<int32_t> ids(static_cast<size_t>(r.I()));
            for (int32_t &id : ids) id = r.I();
            h.maps.groups.push_back(ids);
        }
        // The look chara.
        c->look = r.I();
        fc::Chara &lk = c->c[static_cast<size_t>(c->look) & 63];
        for (int32_t off : {0x14, 0x34, 0x38, 0x54, 0x58}) lk.at(off) = r.I();
        const int32_t nops = r.I();
        for (int32_t oi = 0; oi < nops; ++oi) {
            const int32_t op = r.I();
            int32_t a[6];
            for (int32_t &x : a) x = r.I();
            uint8_t line[16];
            r.Bytes(line, sizeof line);
            int32_t ret = 0;
            h.loads = h.releases = h.th.ovf = h.th.ovf_kind = 0;
            switch (op) {
                case 0: fs::MoveScroll(*c, s); break;
                case 1: fs::InitScroll(*c, s); break;
                case 2: fs::InitScrollInfo(*c, s); break;
                case 3: ret = fs::GetScrollPosX(*c, s, a[0]); break;
                case 4: ret = fs::GetScrollPosY(*c, s, a[0]); break;
                case 5: ret = fs::GetScrollPosZ(*c); break;
                case 6: ret = fs::GetCurrentScrollX(*c, s, a[0]); break;
                case 7: ret = fs::GetCurrentScrollY(*c, s, a[0]); break;
                case 8: ret = fs::IsAddScroll(s, a[0]); break;
                case 9: ret = fs::GetScrollDistanceX(*c, s, a[0]); break;
                case 10: ret = fs::GetScrollDistanceY(*c, s, a[0]); break;
                case 11: ret = fs::GetScrollPosition(*c, a[0], a[1], a[2], a[3], a[4]); break;
                case 12: fs::MoveScriptScroll(c->fconst, s, line, result); break;
                case 13: fs::MoveOblique(h, s); break;
                case 14: fs::MoveMapZoom(h, s); break;
                case 15: fs::SetOblique(c->fconst, s, a[0], a[1]); break;
                case 16: fs::SetMapZoom(c->fconst, s, a[0], a[1]); break;
                case 17: ret = fs::IsObliqueActive(s); break;
                case 18: ret = fs::IsMapZoomActive(s); break;
                case 19: fs::ChangeViewMode(s); break;
                case 20: ret = fs::IsUpdateViewMode(s); break;
                case 21: fs::UpdateViewMode(h, s); break;
                case 22: fs::InitViewMode(s); break;
                case 23: fs::SetNextViewMode(s, a[0]); break;
                case 24: ret = fs::IsViewMode3D(s); break;
                case 25: fs::InitObliqueInfo(c->fconst, s); break;
                case 26: fs::InitMapZoomInfo(c->fconst, s); break;
                case 27: ret = fs::GetFogAlpha(c->fconst, s); break;
                case 28: ret = fs::IsMiniMapVisible(h, *c); break;
                case 29: ret = fs::IsTeleportEnabled(h, *c); break;
                case 30:  // poke: the look chara and its words, the shake, the flags
                    c->look = a[0];
                    c->c[static_cast<size_t>(a[0]) & 63].at(0x54) = a[1];
                    c->c[static_cast<size_t>(a[0]) & 63].at(0x58) = a[2];
                    c->c[static_cast<size_t>(a[0]) & 63].at(0x34) = a[3];
                    c->c[static_cast<size_t>(a[0]) & 63].at(0x38) = a[4];
                    s.fl0 = static_cast<uint8_t>(a[5] & 0xff);
                    s.shake_x = static_cast<int8_t>(line[0]);
                    s.shake_y = static_cast<int8_t>(line[1]);
                    c->dc32 = line[2];
                    c->dc34 = line[3];
                    break;
                default: std::fprintf(stderr, "scroll_cases: bad op %d\n", op); return 3;
            }
            int32_t o[5 + 2 + 10 + 1 + 64 + 6];
            int k = 0;
            o[k++] = ret;
            o[k++] = h.loads;
            o[k++] = h.releases;
            o[k++] = h.th.ovf;
            o[k++] = h.th.ovf_kind;
            o[k++] = *s.view;
            o[k++] = *s.next_view;
            std::memcpy(&o[k], s.obl, 20);
            k += 5;
            std::memcpy(&o[k], s.zoom, 20);
            k += 5;
            o[k++] = h.trig.count;
            for (const ft::Entry &e : h.trig.e) {
                o[k++] = e.kind;
                o[k++] = e.param;
            }
            for (int32_t x : result) o[k++] = x;
            std::fwrite(o, sizeof(int32_t), static_cast<size_t>(k), out);
            for (int32_t i = 0; i < nl; ++i) {
                fs::Rec x = static_cast<size_t>(i) < s.rec.size() ? s.rec[static_cast<size_t>(i)] : fs::Rec{};
                std::fwrite(&x, sizeof x, 1, out);
            }
        }
    }
    std::fclose(out);
    return 0;
}
