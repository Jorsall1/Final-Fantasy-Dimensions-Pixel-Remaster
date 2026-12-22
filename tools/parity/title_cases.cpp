// title_cases.cpp -- the port side of tools/parity/emu_title.py (Milestone 113): game/game_main.cpp and game/save_images.cpp.
//
// usage: title_cases <in.bin> <out.bin> [--canary]
// In: per case s32 op, 2 x s32 args, the state's words (Each), the pointer bits, the answers. Out: s32 n, the log, the words.
//
// This software may be modified and distributed under the terms of the MIT license.
#include <cstdio>
#include <cstring>
#include <vector>

#include "game/game_main.h"
#include "game/save_images.h"

namespace gm = ffd::game::gmain;
namespace si = ffd::game::saveimg;

namespace {

template <typename Fn>
void Each(gm::State &s, Fn &&f) {  // emu_title.py's WORDS
    const auto w = [&](auto &v) { f(&v, sizeof v); };
    w(s.half_rate), w(s.language), w(s.ready), w(s.step), w(s.soft0), w(s.soft1), w(s.redraw), w(s.title_ticks);
    f(s.logo.data(), 12);
    w(s.slide), w(s.menu_ticks), w(s.selected), w(s.ticks), w(s.held), w(s.trig), w(s.steps), w(s.sys_size), w(s.sys_dirty), w(s.blank);
    w(s.mode), w(s.prev_mode), w(s.next_mode), w(s.force), w(s.wipe), w(s.wipe_half), w(s.wipe_done);
    f(s.wipe_kind.data(), 8);
    w(s.wipe_tick), w(s.wipe_next), w(s.state), w(s.timer), w(s.item_index), w(s.fade), w(s.picked), w(s.picked_tick), w(s.items);
    f(s.item.data(), 16);
    w(s.chapter_max), w(s.start_map), w(s.menu_on), w(s.menu_done), w(s.story), w(s.purchase), w(s.dlg), w(s.dlg_remain);
    w(s.dlg_result), w(s.save_exec), w(s.party_max), w(s.no_suspend);
    w(s.has_widget), w(s.has_effect), w(s.has_web), w(s.has_sys), w(s.error_text);
}

struct Answers {
    int32_t touched, tapped, move, px, py;        // the touch (float bits)
    int32_t e34, e50, e18;                        // the effect: position (bits), length, +0x18
    int32_t yes;                                  // bits: 0 purchase, 1 saveData, 2 boot data, 3 cloud, 4 save enabled, 5 EffectPlay, 6 sprites, 7 slot 0 texture
    int32_t slots;                                // used slots
    int32_t w40[2], w44[2], item, ix, iy;         // the widgets; GetItem
    int32_t tw, gw, font, cell, iw, ih;           // sizes
    int32_t version, anime, images[4], image[16];
    int32_t ends;                                 // the save scene ends in this step
};

float F(int32_t v) {
    float x;
    std::memcpy(&x, &v, 4);
    return x;
}

struct CaseHost final : gm::Host {
    Answers &k;
    gm::State &s;
    std::vector<int32_t> &log;
    int32_t pos[3] = {0, 0, 0};
    CaseHost(Answers &a, gm::State &st, std::vector<int32_t> &l) : k(a), s(st), log(l) {}
    int32_t Call(gm::Fn fn, std::initializer_list<int32_t> a) override {
        const int32_t *v = a.begin();
        switch (fn) {  // what the original reads without a call
            case gm::kTouched: return k.touched;
            case gm::kTapped: return k.tapped;
            case gm::kCloudTapped:
                return F(k.move) <= 6.f && F(k.px) > 572.f && F(k.px) < 640.f && F(k.py) > 0.f && F(k.py) < 68.f;
            case gm::kEffectPlaying: return F(k.e34) < static_cast<float>(k.e50);
            case gm::kEffectSkip:
                if (F(k.e34) < static_cast<float>(k.e50)) {
                    const float x = static_cast<float>(k.e50);
                    std::memcpy(&k.e34, &x, 4);
                }
                k.e18 = (k.e18 & 0xff00) | 1;
                return 0;
            case gm::kEffectPos: std::memcpy(pos, v, 12); return 0;
            case gm::kSlotUsed: return k.slots >> v[0] & 1;
            case gm::kWidgetResult: return (v[1] ? k.w44 : k.w40)[v[0]];
            case gm::kTextW: return k.tw;
            case gm::kTextGfxW: return k.gw;
            case gm::kFontSize: return k.font;
            case gm::kCellW: return k.cell;
            case gm::kWidgetItem: return v[1] == 0 ? k.item : v[1] == 1 ? k.ix : k.iy;
            case gm::kImageW: return k.iw;
            case gm::kImageH: return k.ih;
            case gm::kAnimeImage: return k.image[(v[0] * 4 + v[1]) & 15];
            default: break;
        }
        log.push_back(fn);
        log.insert(log.end(), a);
        switch (fn) {
            case gm::kPurchaseExec: return k.yes & 1;
            case gm::kSaveSystem: return k.yes >> 1 & 1;
            case gm::kLoadBootData: return k.yes >> 2 & 1;
            case gm::kCloudActive: return k.yes >> 3 & 1;
            case gm::kSaveEnabled: return k.yes >> 4 & 1;
            case gm::kEffectPlay:
                if (k.yes >> 5 & 1) k.e18 = 0;
                return k.yes >> 5 & 1;
            case gm::kSprites: return (k.yes >> 6 & 1) ? 3 : -1;
            case gm::kVersion: return k.version;
            case gm::kLoadAnime: return k.anime;
            case gm::kSetAnime: return k.images[v[0] & 3];
            case gm::kSaveSceneExec:
                if (k.ends) s.save_exec = 0;
                return 0;
            case gm::kEffectDraw: log.insert(log.end(), pos, pos + 3); return 0;
            default: return 0;
        }
    }
};

struct ImageHost final : si::Host {
    std::vector<int32_t> &log;
    int32_t made;
    int calls = 0;
    ImageHost(std::vector<int32_t> &l, int32_t m) : log(l), made(m) {}
    int32_t Call(si::Fn fn, std::initializer_list<int32_t> a) override {
        log.push_back(100 + fn);
        log.insert(log.end(), a);
        return fn == si::kLoad ? made >> (calls++ & 31) & 1 : 0;
    }
};

}  // namespace

int main(int argc, char **argv) {
    if (argc < 3) return 2;
    gm::g_canary = argc > 3;
    std::FILE *in = std::fopen(argv[1], "rb"), *out = std::fopen(argv[2], "wb");
    if (!in || !out) return 2;
    int32_t head[3];
    std::vector<int32_t> log;
    while (std::fread(head, sizeof head, 1, in) == 1) {
        log.clear();
        if (head[0] == 102) {  // the file page's member list
            int32_t v[13];
            if (std::fread(v, sizeof v, 1, in) != 1) return 3;
            std::array<uint8_t, 8> m{};
            for (size_t i = 0; i < 8; ++i) m[i] = static_cast<uint8_t>(v[i]);
            const si::Panel p = si::UpdateSaveInfoWidget(m, v + 8, v[12]);
            log = {p.x, p.y, p.w, p.h};
            for (int32_t i = 0; i < 8; ++i) {
                const auto &q = p.row[static_cast<size_t>(i)];
                log.insert(log.end(), {q.member, q.picture, 0, i * p.row_h, p.w, p.row_h, q.on});
            }
            log.insert(log.end(), {p.w, p.count * p.row_h});
            const int32_t n = static_cast<int32_t>(log.size());
            std::fwrite(&n, 4, 1, out);
            std::fwrite(log.data(), 4, log.size(), out);
            continue;
        }
        if (head[0] >= 100) {  // the save list's pictures
            si::State s;
            si::Slot slot;
            int32_t made = 0;
            if (std::fread(&s, sizeof s, 1, in) != 1 || std::fread(&slot, sizeof slot, 1, in) != 1 || std::fread(&made, 4, 1, in) != 1) return 3;
            ImageHost h(log, made);
            const int32_t a = head[1], b = head[2];
            int32_t r = 0;
            if (head[0] == 100) r = si::ReadSaveSceneSlotImage(h, s, slot, a, b & 1, b >> 1 & 1);
            else if (head[0] == 101) r = si::LoadSaveSceneSlotImage(h, s, a, b & 0xffff, b >> 16);
            log.push_back(r);
            const int32_t n = static_cast<int32_t>(log.size());
            std::fwrite(&n, 4, 1, out);
            std::fwrite(log.data(), 4, log.size(), out);
            std::fwrite(&s, sizeof s, 1, out);
            std::fwrite(&slot, sizeof slot, 1, out);
            continue;
        }
        gm::State s;
        Answers k;
        bool ok = true;
        Each(s, [&](void *p, size_t n) { ok = ok && std::fread(p, n, 1, in) == 1; });
        if (!ok || std::fread(&k, sizeof k, 1, in) != 1) return 3;
        CaseHost h(k, s, log);
        int32_t r = 0;
        const int32_t a = head[1], b = head[2];
        switch (head[0]) {
            case 0: gm::MainFunc(h, s); break;
            case 1: gm::ChangeMainFunc(h, s); break;
            case 2: gm::EndScene(h, s, a); break;
            case 3: gm::MainDraw(h, s); break;
            case 4: r = gm::Draw(h, s, a & 1); break;
            case 5: gm::ErrorScene(h, s); break;
            case 6: gm::SetWipe(s, a, b & 3, b >> 2 & 3); break;
            case 7: gm::ModeChange(s, a, b & 1); break;
            case 8: gm::ModeChange(s, a); break;
            case 9: gm::BootSceneInit(h, s); break;
            case 10: gm::BootScene(h, s); break;
            case 11: gm::BootSceneDraw(h, s); break;
            case 12: gm::TitleSceneInit(h, s); break;
            case 13: gm::TitleSceneEnd(h, s); break;
            case 14: gm::TitleScene(h, s); break;
            case 15: gm::SetTitleSceneSelectMode(h, s); break;
            case 16: gm::TitleSceneDraw(h, s); break;
            default: return 4;
        }
        log.insert(log.end(), {r, k.e34, k.e18, h.pos[0], h.pos[1], h.pos[2]});
        const int32_t n = static_cast<int32_t>(log.size());
        std::fwrite(&n, 4, 1, out);
        std::fwrite(log.data(), 4, log.size(), out);
        Each(s, [&](void *p, size_t z) { std::fwrite(p, z, 1, out); });
    }
    return std::fclose(out) ? 2 : 0;
}
