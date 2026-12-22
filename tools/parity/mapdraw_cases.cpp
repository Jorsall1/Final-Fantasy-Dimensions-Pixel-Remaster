// mapdraw_cases.cpp -- the port side of tools/parity/emu_mapdraw.py (Milestone 106): game/field_minimap.cpp and
// game/field_mapdraw.cpp.
//
// usage: mapdraw_cases [--canary] <cases.bin> <out.bin>   (every value a LE int32; the layout is emu_mapdraw.py's)
//
// This software may be modified and distributed under the terms of the MIT license.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "game/field_mapdraw.h"
#include "game/field_minimap.h"

namespace fc = ffd::game::fieldchr;
namespace fm = ffd::game::fieldmini;
namespace fd = ffd::game::fielddraw;

namespace {

bool g_canary = false;
std::vector<int32_t> in, lg;
size_t ip = 0;
int32_t I() {
    if (ip >= in.size()) {
        std::fprintf(stderr, "mapdraw_cases: input ends early\n");
        std::exit(3);
    }
    return in[ip++];
}
float Fl() {
    const int32_t i = I();
    float f;
    std::memcpy(&f, &i, 4);
    return f;
}
int32_t B(float f) {
    int32_t i;
    std::memcpy(&i, &f, 4);
    return i;
}
void L(std::initializer_list<int32_t> v) { lg.insert(lg.end(), v); }
void LF(std::initializer_list<float> v) {
    for (float f : v) lg.push_back(B(f));
}
uint32_t Crc(const void *d, size_t n) {
    uint32_t crc = ~0u;
    const uint8_t *p = static_cast<const uint8_t *>(d);
    for (size_t i = 0; i < n; ++i) {
        crc ^= p[i];
        for (int k = 0; k < 8; ++k) crc = crc & 1 ? 0xedb88320u ^ (crc >> 1) : crc >> 1;
    }
    return ~crc;
}

std::vector<std::vector<fd::ChipRec>> g_recs;        // pool -> 3 * 256 records
std::vector<std::array<uint8_t, 0x200>> g_fconst;    // pool

struct World {
    fc::State s;
    std::vector<fc::Layer> layers;
    std::vector<std::vector<uint16_t>> chips;
    size_t recs = 0;
    void Read() {
        s.map.width = I();
        s.map.height = I();
        s.map.layer_count = I();
        layers.resize(4);
        chips.resize(4);
        for (size_t j = 0; j < 4; ++j) {
            layers[j].has_chips = static_cast<uint8_t>(I());
            layers[j].loop_x = static_cast<uint8_t>(I());
            layers[j].loop_y = static_cast<uint8_t>(I());
            chips[j].resize(static_cast<size_t>(s.map.width * s.map.height));
            for (auto &c : chips[j]) c = static_cast<uint16_t>(I());
            layers[j].chips = chips[j].data();
        }
        s.map.layers = layers.data();
        recs = static_cast<size_t>(I());
        s.fconst = g_fconst[static_cast<size_t>(I())].data();
        s.player = I();
        s.look = I();
        for (size_t k = 0; k < 64; ++k) {
            s.c[k].at(fc::kCx) = I();
            s.c[k].at(fc::kCy) = I();
            s.c[k].at(fc::kFlags) = I();
        }
    }
};

struct MiniH final : fm::Host {
    std::vector<std::array<uint8_t, 0x30>> ev;
    std::vector<int32_t> appear;
    int32_t ids[16][2] = {}, after[64] = {};
    int32_t var = 0, flags = 0, blink = 0, shown = 0, tex = 0;
    int32_t GetEventCount() override { return static_cast<int32_t>(ev.size()); }
    const uint8_t *GetEventData(int32_t i) override { return ev[static_cast<size_t>(i)].data(); }
    bool CheckEventAppear(int32_t i) override { return appear[static_cast<size_t>(i)] != 0; }
    int32_t GetCharaOfEventID(int32_t id) override {
        for (auto &e : ids)
            if (e[0] == id) return e[1];
        return -1;
    }
    int32_t GetAfterPosition(int32_t k) override { return k < 0 ? -1 : after[k]; }
    int32_t Variable(int32_t i) override { return L({20, i}), var; }
    bool Flag(int32_t i) override { return (flags >> (i & 31)) & 1; }
    int32_t Blink() override { return blink; }
    bool Shown() override { return shown != 0; }
    void SetColor(int32_t c) override { L({1, c}); }
    void FillRect(int32_t x, int32_t y, int32_t w, int32_t h) override { L({2, x, y, w, h}); }
    bool Texture(int32_t id) override { return L({3, id}), tex != 0; }
    void DrawImage(float x, float y, float w, float h, float u, float v, float uw, float vh, int32_t a) override {
        L({4});
        LF({x, y, w, h, u, v, uw, vh});
        L({a});
    }
};

void CaseMini() {
    World w;
    w.Read();
    MiniH h;
    const int32_t corner = I();
    fm::MiniMap m;
    m.level = I();
    m.x0 = I(), m.y0 = I(), m.x1 = I(), m.y1 = I();
    m.texture = 0x6e;
    const int32_t n = I();
    for (int32_t i = 0; i < n; ++i) {
        h.appear.push_back(I());
        std::array<uint8_t, 0x30> e{};
        for (size_t k : {0, 1, 2, 3, 4, 5, 7, 0x2e, 0x2f}) e[k] = static_cast<uint8_t>(I());
        h.ev.push_back(e);
    }
    for (auto &e : h.ids) e[0] = I(), e[1] = I();
    for (auto &a : h.after) a = I();
    h.var = I(), h.flags = I(), h.blink = I(), h.shown = I(), h.tex = I();
    const fm::View v{w.s, corner};
    const int32_t ops = I();
    for (int32_t q = 0; q < ops; ++q) {
        const int32_t op = I(), a = I(), b = I(), c = I(), d = I();
        L({100 + op});
        fm::Piece p{1, 2, 3, 4, 5, 6};
        switch (op) {
            case 0: L({fm::GetMiniMapStartX(v), fm::GetMiniMapStartY(v), fm::GetMiniMapRangeX(v), fm::GetMiniMapRangeY(v)}); break;
            case 1: fm::MoveMiniMap(w.s, m); break;
            case 2: L({fm::IsValidMiniMapRange(v, m, a, b, c, d)}); break;
            case 3: L({fm::GetMiniMapDistanceX(v, m, a), fm::GetMiniMapDistanceY(v, m, b)}); break;
            case 4: fm::GetMiniMapFloorPositions(v, m); break;
            case 5:
                for (int32_t k = 0; k < 12; ++k) L({fm::GetMiniMapFloor(v, m, k)});
                for (int32_t k : {2, 3, 6, 7, 8, 9}) L({fm::GetMiniMapFloor(v, m, k)});
                break;
            case 6: fm::SetMiniMapFloorPositionOutRangeFaceLT(v, m, p); L({p.w, p.h, p.u}); break;
            case 7: fm::SetMiniMapFloorPositionOutRangeFaceRT(v, m, p); L({p.w, p.h, p.u}); break;
            case 8: fm::SetMiniMapFloorPositionOutRangeFaceLB(v, m, p); L({p.w, p.h, p.u}); break;
            case 9: fm::SetMiniMapFloorPositionOutRangeFaceRB(v, m, p); L({p.w, p.h, p.u}); break;
            case 10: fm::SetMiniMapFloorPositionOutRange(p); L({p.w, p.h, p.u}); break;
            case 11: fm::DrawMiniMap(h, v, m); break;
            case 12: fm::DrawMiniMapOfPlayer(h, v, m); break;
            case 13: fm::DrawMiniMapOfPoint(h, v, m, a & 3, b, c, d, 2); break;
            case 14: fm::InitMiniMap(m); m.texture = 0x6e; break;
            case 15: fm::ReleaseMiniMap(m); break;
            case 16:
                if (n > 0) L({fm::GetEventPosition(h, h.ev[static_cast<size_t>(a) % h.ev.size()].data())});
                break;
            default: std::exit(3);
        }
        if (g_canary && op == 1) ++m.x0;  // canary: the window one cell off
        L({m.level, m.x0, m.y0, m.x1, m.y1});
        for (const fm::Piece &k : m.piece) L({k.x, k.y, k.w, k.h, k.u, k.v});
    }
}

void CaseImage() {
    World w;
    w.Read();
    struct H final : fm::ImageHost {
        World *w = nullptr;
        int32_t tw = 0, th = 0;
        int32_t Terrain(uint32_t hi, uint32_t lo) override { return g_recs[w->recs][hi * 256 + lo][9]; }
        void Create(int32_t a, int32_t b, bool rx, bool ry, int32_t *ow, int32_t *oh) override {
            L({10, a, b, rx ? 0x2901 : 0x812f, ry ? 0x2901 : 0x812f});
            *ow = tw, *oh = th;
        }
        void SetImage(const std::vector<uint8_t> &px, int32_t a, int32_t b) override {
            L({11, a, b, static_cast<int32_t>(Crc(px.data(), px.size()))});
        }
    } h;
    h.w = &w;
    h.tw = I(), h.th = I();
    fm::MiniMap m;
    fm::LoadMiniMap(h, w.s, m);
    L({m.texture});
}

struct ChipsH final : fd::Chips {
    size_t pool = 0;
    const fd::ChipRec &Rec(int32_t hi, int32_t lo) override { return g_recs[pool][static_cast<size_t>(hi * 256 + lo)]; }
};

void CaseChips() {
    World w;
    w.Read();
    ChipsH ch;
    ch.pool = w.recs;
    fd::ChipView v{w.s, ch, 0, 0};
    v.ticks = I();
    v.clear = I();
    struct G final : fd::ChipGfx {
        Tex t[2];
        float a = 0, b = 0, l0 = 0, l1 = 0, r0 = 0, r1 = 0;
        int32_t dh = 0;
        Tex Texture(int32_t s) override { return t[s]; }
        void BeginPrimitive(int32_t s) override { L({30, s}); }
        void BindTexture(int32_t s) override { L({31, s}); }
        void SetFilter(int32_t s, int32_t f) override { L({32, s, f}); }
        float UnProjectY(float y) override { return LF({y}), y * a + b; }
        int32_t DestinationHeight() override { return dh; }
        void UnProjectRatio(float y, float o[4]) override {
            o[0] = y, o[1] = 1.f, o[2] = 2.f, o[3] = 3.f;
        }
        float ProjectX(float vx, float vy, const float r[4]) override {
            LF({vx, vy, r[0], r[1], r[2], r[3]});
            return vx == 0.f ? r[0] * l1 + l0 : r[0] * r1 + r0;
        }
        void Vertex(int32_t s, float x, float y, float z) override {
            L({33, s});
            LF({x, y, z});
        }
        void TexCoord(int32_t s, float x, float y) override {
            L({34, s});
            LF({x, y});
        }
        void DrawPrimitive(int32_t s) override { L({35, s}); }
    } g;
    fd::ChipCamera cam;
    cam.w = Fl(), cam.h = Fl(), cam.fine_x = Fl(), cam.fine_y = Fl(), cam.mode3d = I();
    for (auto &t : g.t) t.name = I(), t.w = I(), t.h = I(), t.smooth = static_cast<uint8_t>(I());
    g.a = Fl(), g.b = Fl(), g.l0 = Fl(), g.l1 = Fl(), g.r0 = Fl(), g.r1 = Fl(), g.dh = I();
    const int32_t ops = I();
    for (int32_t q = 0; q < ops; ++q) {
        const int32_t op = I(), a = I(), b = I(), c = I(), d = I(), e = I();
        L({200 + op});
        switch (op) {
            case 0: fd::DrawMapChips(g, v, cam, a, b, c); L({0, 16, 1, 16}); break;
            case 1: L({fd::GetUpdateChipID(v, a, b, c, d, e)}); break;
            case 2: L({fd::GetUpdateChipIDOfPosition(v, a, b, c)}); break;
            case 3: L({fd::GetClearChipID(v)}); break;
            case 4: L({fd::IsCurrentChipAnimeOfPosition(v, a, b, c), fd::IsCurrentChipPaletteAnimeOfPosition(v, a, b, c)}); break;
            case 5: L({fd::GetCurrentChipAnimeOfPosition(v, a, b, c)}); break;
            case 6: {
                const int32_t id = d & 0x2ff;
                const fd::ChipRec &r = ch.Rec(id >> 8, id & 0xff);
                L({fd::IsCurrentChipAnimeOfChipID(v, id), fd::GetCurrentChipAnimeOfChipID(v, id), fd::IsCurrentChipAnime(r),
                   fd::GetCurrentChipAnime(v, r), fd::IsCurrentChipPaletteAnimeOfChipID(v, id), fd::IsCurrentChipPaletteAnime(r)});
                break;
            }
            case 7: L({fd::ScrollToOffsetCell(d), fd::ScrollToOffsetCell(e)}); break;
            case 8: L({fd::GetScrollCellX(w.s, a, d, b), fd::GetScrollCellY(w.s, a, e, c)}); break;
            default: std::exit(3);
        }
    }
}

struct CamG final : fd::CameraGfx, fd::FillGfx, fd::NameGfx, fd::MainGfx {
    float tr[16] = {}, vp[16] = {}, mx[2][16] = {}, r1[4] = {};
    void PushMatrix() override { L({40}); }
    void PopMatrix() override { L({41}); }
    void SetMatrixMode(int32_t m) override { L({42, m}); }
    void LoadIdentity() override { L({43}); }
    void Ortho(float a, float b, float c, float d, float e, float f) override { L({44}); LF({a, b, c, d, e, f}); }
    void Perspective(float a, float b, float c, float d) override { L({45}); LF({a, b, c, d}); }
    void BuildUpVector(float c[9], float a) override {
        L({46});
        for (int i = 0; i < 9; ++i) LF({c[i]});
        LF({a});
        c[6] = r1[0], c[7] = r1[1];
    }
    void LookAt(const float c[9]) override {
        L({47});
        for (int i = 0; i < 9; ++i) LF({c[i]});
    }
    void UnProjectRatio1(const float p[3], float o[4]) override {
        L({48});
        LF({p[0], p[1], p[2]});
        for (int i = 0; i < 4; ++i) o[i] = r1[i] + p[1];
    }
    void CalcTransposeMatrix(float o[16]) override { L({49}); std::memcpy(o, tr, 64); }
    void MulFlip(float m[16], int32_t f) override {
        L({50, f, 51});
        for (int i = 0; i < 16; ++i) m[i] *= 2.f;
    }
    void SetDepthTest(bool on) override { L({52, on}); }
    void SetFogEnable(bool on) override { L({53, on}); }
    void Scale(float a, float b, float c, float d) override { L({54}); LF({a, b, c, d}); }
    void ViewPort(float w, float h, float o[16]) override { L({55}); LF({0.f, 0.f, w, h}); std::memcpy(o, vp, 64); }
    void GetMatrix(int32_t i, float o[16]) override { L({56, i}); std::memcpy(o, mx[i], 64); }
    void Invert(float m[16]) override {
        L({57});
        for (int i = 0; i < 16; ++i) m[i] = -m[i];
    }
    void DrawFar() override { L({60}); }
    void Set3DFog() override { L({61, 0}); }
    void DrawBGLayerAnime() override { L({62}); }
    void DrawMapAll() override { L({63}); }
    void DrawEffect() override { L({64}); }
    void DrawScreenFilter() override { L({65}); }
    int32_t color = 0;
    void SetColorWord(int32_t c) override { color = c; }
    void FillRect(int32_t x, int32_t y, int32_t w, int32_t h) override { L({70, color, x, y, w, h}); }
    // the banner
    bool font = false;
    std::vector<std::string> names;
    bool HasFont() override { return font; }
    void SetFontSize(int32_t s) override { L({71, s, 0}); }
    void DrawWindow(int32_t x, int32_t y, int32_t w, int32_t h, int32_t a) override { L({72, x, y, w, h, a}); }
    int32_t MapNameCount() override { return static_cast<int32_t>(names.size()); }
    std::string MapName(int32_t i) override { return names[static_cast<size_t>(i)]; }
    void DrawString(const std::string &s, int32_t x, int32_t y, int32_t a) override {
        L({73, color, static_cast<int32_t>(s.size()), static_cast<int32_t>(Crc(s.data(), s.size())), x, y, a});
    }
    // the frame
    int32_t ans[5] = {};
    bool map_real = false;
    void DrawMapField(float z) override { L({80}); LF({z}); }
    void DrawTimer() override { L({81}); }
    void DrawMiniMap() override { L({82}); }
    void DrawMapName() override { L({83}); }
    void DrawSentence() override { L({84}); }
    void DrawMoneyWindow() override { L({85}); }
    bool IsMovePlayerActiveOfTrigger() override { return ans[0] != 0; }
    bool IsDiseaseDamageEnabled() override { return ans[1] != 0; }
    bool IsDamagedPoison() override { return ans[2] != 0; }
    bool IsDamagedFloor() override { return ans[3] != 0; }
    void FillScreen(int32_t c) override { color = c; FillRect(0, 0, 640, 384); }
    bool CheckSyncEventActive() override { return ans[4] != 0; }
    void DrawMenuButtons() override { L({86}); }
    void DrawFade() override { L({87, 0x1c}); }
    void DrawMessage() override { L({88}); }
    void DrawMessageSelect() override { L({89}); }
    void KeepFade() override { L({90}); }
};

void CaseCamera() {
    CamG g;
    fd::Camera c;
    c.w = Fl(), c.h = Fl(), c.scale2d = Fl(), c.scale3d = Fl();
    c.mode3d = I(), c.oblique = I(), c.zoom = I(), c.look_z = I(), c.loaded = I() != 0;
    for (auto *a : {g.tr, g.vp, g.mx[0], g.mx[1]})
        for (int i = 0; i < 16; ++i) a[i] = Fl();
    for (float &f : g.r1) f = Fl();
    const float zoom = Fl();
    const int32_t op = I();
    c.distance = 0.f;  // (the original's words start cleared)
    for (auto *a : {c.scale, c.save, c.fine}) a[0] = a[1] = a[2] = 0.f;
    if (op == 0) fd::Set2DMode(g, c);
    else if (op == 1) fd::Set3DMode(g, c);
    else if (op == 2) fd::SetFieldInvertMatrix(g, c);
    else fd::DrawMapField(g, c, zoom);
    LF({c.distance});
    for (auto *a : {c.scale, c.save, c.fine}) LF({a[0], a[1], a[2]});
    for (float f : c.far_point) LF({f});
    for (auto *a : {c.billboard, c.viewport, c.proj, c.model})
        for (int i = 0; i < 16; ++i) LF({a[i]});
}

void CaseFrame() {
    CamG g;
    g.font = I() != 0;
    const int32_t shown = I(), id = I(), nn = I();
    for (int32_t i = 0; i < nn; ++i) {
        std::string s(static_cast<size_t>(I()), ' ');
        for (char &c : s) c = static_cast<char>(I());
        g.names.push_back(s);
    }
    for (auto &a : g.ans) a = I();
    fd::MainWords w;
    w.loaded = I() != 0, w.mode = I(), w.next = I(), w.e46c = I();
    fd::DrawMapName(g, shown != 0, id);
    fd::DrawMoveTriggerDamage(g);
    fd::DrawMapChipBgColor(g, id, nn, w.mode);
    fd::DrawMainProcess(g, w);
}

}  // namespace

int main(int argc, char **argv) {
    int a = 1;
    if (argc > 1 && std::string(argv[1]) == "--canary") g_canary = true, ++a;
    if (argc - a != 2) return 2;
    std::FILE *f = std::fopen(argv[a], "rb");
    if (!f) return 2;
    std::fseek(f, 0, SEEK_END);
    in.resize(static_cast<size_t>(std::ftell(f)) / 4);
    std::fseek(f, 0, SEEK_SET);
    if (std::fread(in.data(), 4, in.size(), f) != in.size()) return 2;
    std::fclose(f);
    const int32_t pools = I();
    for (int32_t i = 0; i < pools; ++i) {
        std::vector<fd::ChipRec> r(768);
        for (auto &x : r)
            for (auto &w : x) w = I();
        g_recs.push_back(r);
        std::array<uint8_t, 0x200> fcb{};
        for (auto &b : fcb) b = static_cast<uint8_t>(I());
        g_fconst.push_back(fcb);
    }
    std::FILE *o = std::fopen(argv[a + 1], "wb");
    if (!o) return 2;
    const int32_t n = I();
    for (int32_t k = 0; k < n; ++k) {
        lg.clear();
        switch (I()) {
            case 1: CaseMini(); break;
            case 2: CaseImage(); break;
            case 3: CaseChips(); break;
            case 4: CaseCamera(); break;
            case 5: CaseFrame(); break;
            default: return 3;
        }
        const int32_t len = static_cast<int32_t>(lg.size());
        std::fwrite(&len, 4, 1, o);
        std::fwrite(lg.data(), 4, lg.size(), o);
    }
    std::fclose(o);
    return 0;
}
