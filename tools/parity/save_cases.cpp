// save_cases.cpp -- the port side of tools/parity/emu_save.py (Milestone 108): game/save_bin.cpp on GameClass / FieldClass
// images and save.bin files, game/save_flow.cpp on the save scene's words.
//
// usage: save_cases [--canary] <boot_data.dat> <requests.bin> <out.bin>
// Request: s32 size, s32 op, 4 x s32 args, the images (op < 30: the game image, the buffer / the file, the slots; else the
// scene state and the host's answers). Answer: s32 size, s32 result, s32 log size, the log, the images.
//
// This software may be modified and distributed under the terms of the MIT license.
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "game/save_bin.h"
#include "game/save_flow.h"

namespace sb = ffd::game::savebin;
namespace sf = ffd::game::saveflow;
namespace ab = ffd::game::ability;
namespace fv = ffd::game::fieldvar;

namespace {

using Bytes = std::vector<uint8_t>;

template <typename Fn>
void EachGame(sb::Game &s, Fn &f) {  // the order of emu_save.py's GAME list
    const auto w = [&](int32_t &v) { f(&v, 4); };
    w(s.w19fdc), w(s.w19fe0), w(s.w19fe4), w(s.w19fe8);
    f(&s.play_ms, 8);
    w(s.bgm_volume), w(s.se_volume), w(s.w1a140), w(s.w1a144), w(s.fix_screen);
    f(s.config.data(), 20);
    w(s.w1a170), w(s.w1a174), w(s.w1a178);
    f(s.count.data(), 0x1e00);
    f(s.order.data(), 0x1e00);
    f(s.entry.data(), 3);
    f(s.degeon.data(), 16);
    f(&s.timer_flags, 1);
    w(s.timer), w(s.map_name), w(s.ad0), w(s.ae8), w(s.map), w(s.bgm);
    f(s.chara.data(), 0x3200);
    f(s.commands.data(), 0x2000);
    w(s.look);
    ab::GameState &g = s.g;
    f(g.roster.data(), 24 * 0x4c4);
    w(g.bag);
    f(g.party_magic.data(), 0x60);
    f(g.party_ability.data(), 0x30);
    f(g.money.data(), 12);
    w(g.party);
    f(g.party_slots.data(), 0x60);
    f(g.stat_base.data(), 0x20);
    f(g.job_open.data(), 3);
    f(g.fixed_stats.data(), 20);
    f(s.v.m.data(), s.v.m.size());
}

template <typename Fn>
void EachSlots(sb::Slots &t, Fn &f) {
    for (auto &i : t.info) f(&i, 0x28);
    for (auto &i : t.info) f(i.member.data(), 0x20);
    for (auto &i : t.info) f(i.status.data(), 0x2620);
    f(t.sys.b.data(), 0x40);
    f(&t.sys.dirty, 1);
}

template <typename Fn>
void EachScene(sf::State &s, Fn &f) {  // emu_save.py's SCENE list
    const auto w = [&](int32_t &v) { f(&v, 4); };
    f(&s.exec, 1);
    w(s.menu_mode), w(s.mode), w(s.arg), w(s.w0dc), w(s.fade), w(s.fade_tick), w(s.next), w(s.state), w(s.slot), w(s.drag), w(s.no);
    f(&s.ok, 1);
    w(s.result);
    f(&s.dlg, 1), f(&s.dlg_remain, 1);
    w(s.dlg_type), w(s.dlg_tick), w(s.dlg_result);
    f(&s.dlg_b, 1);
    w(s.soft0), w(s.soft1);
    f(&s.w17604, 1), f(&s.wipe, 1);
    f(s.wipe_w.data(), 16), f(s.wipe_f.data(), 8), f(s.key.data(), 16);
    w(s.menu_mode_now), w(s.scenario);
    f(&s.menu_on, 1);
    w(s.w_down), w(s.w_hit), w(s.w_long), w(s.w_over);
    f(&s.w_touch, 1);
    w(s.scroll), w(s.rows), w(s.scroll_keep);
}

struct In {
    const uint8_t *p;
    void operator()(void *d, size_t n) { std::memcpy(d, p, n), p += n; }
};
struct Out {
    Bytes b;
    void operator()(const void *d, size_t n) {
        const uint8_t *q = static_cast<const uint8_t *>(d);
        b.insert(b.end(), q, q + n);
    }
    void I(int32_t v) { (*this)(&v, 4); }
};

struct FileHost final : sb::Host {
    Bytes file;
    Out log;
    bool ok = true;
    Bytes LoadFile() override { return file; }
    bool WriteFile(int32_t off, const uint8_t *d, int32_t n) override {
        log.I('W'), log.I(off), log.I(n), log(d, static_cast<size_t>(n));
        if (ok) std::memcpy(file.data() + off, d, static_cast<size_t>(n));
        return ok;
    }
    void Time(int32_t t[6]) override {
        static constexpr int32_t k[6] = {126, 11, 15, 22, 41, 59};
        std::memcpy(t, k, sizeof k);
    }
    void LoadStoryGameData(sb::Game &s) override {
        log.I('L'), log.I(s.w19fe0);
        s.w19fe8 = s.w19fe0;
    }
    void SetVolumes(int32_t a, int32_t b, bool c) override { log.I('V'), log.I(a), log.I(b), log.I(c ? 1 : 0); }
};

struct SceneHost final : sf::Host {
    int32_t used[16]{}, ok = 0, panel = 0, last = 0;
    Out log;
    int32_t Call(sf::Fn fn, std::initializer_list<int32_t> a) override {
        if (fn == sf::kInfoWidgetUpdate && panel < 0) return 0;  // (no panel: the original asks nothing)
        if ((fn == sf::kDialogWidget || fn == sf::kDialogWidgetFree) && panel < 0) return -1;
        if (fn == sf::kTouched) return last & 1;
        log.I(fn), log.I(static_cast<int32_t>(a.size()));
        for (const int32_t v : a) log.I(v);
        switch (fn) {
            case sf::kInfoWidgetUpdate:
            case sf::kDialogWidget: return panel;
            case sf::kSlotUsed: return used[*a.begin() & 15];
            case sf::kSaveGameData:
            case sf::kLoadGameData:
            case sf::kLoadSuspendData: return ok;
            case sf::kInitSystemSave: return last;
            default: return 0;
        }
    }
};

Bytes ReadAll(const char *path) {
    Bytes b;
    if (FILE *f = std::fopen(path, "rb")) {
        std::fseek(f, 0, SEEK_END);
        b.resize(static_cast<size_t>(std::ftell(f)));
        std::fseek(f, 0, SEEK_SET);
        if (std::fread(b.data(), 1, b.size(), f) != b.size()) b.clear();
        std::fclose(f);
    }
    return b;
}

int32_t Scene(int32_t op, const int32_t a[4], const uint8_t *p, Out &log, Out &img) {
    sf::State s;
    SceneHost h;
    In in{p};
    EachScene(s, in);
    in(h.used, 64), in(&h.ok, 4), in(&h.panel, 4), in(&h.last, 4);
    static uint8_t rect[0x1000];
    in(rect, 2), in(rect + 0xf8d, 4);
    sf::g_rect = rect;
    int32_t r = 0;
    switch (op) {
        case 30: sf::SaveSceneExec(h, s); break;
        case 31: r = sf::StartSaveScene(h, s, a[0]) ? 1 : 0; break;
        case 32: r = sf::StartSaveScene(h, s, a[0], a[1]) ? 1 : 0; break;
        case 33: sf::SetSaveSceneStartClearSave(h, s); break;
        case 34: sf::ReleaseSaveSceneImage(h); break;
        case 35: sf::StartEndSaveScene(h, s); break;
        case 36: r = sf::IsSaveSceneExec(s) ? 1 : 0; break;
        case 37: r = sf::GetSaveSceneSelectSlot(s); break;
        case 38: sf::StartDialog(h, s, a[0], (a[1] & 1) ? 7 : -1, (a[1] & 2) ? 9 : -1, false, (a[1] & 4) != 0); break;
        case 39: sf::DialogExec(h, s); break;
        case 40: sf::EndDialog(h, s); break;
        default: return -99;
    }
    log = std::move(h.log);
    EachScene(s, img);
    return r;
}

}  // namespace

int main(int argc, char **argv) {
    int k = 1;
    if (argc > k && !std::strcmp(argv[k], "--canary")) sb::g_canary = sf::g_canary = true, ++k;
    if (argc - k != 3) return 2;
    ab::Tables tables;
    std::string why;
    if (!tables.Parse(ReadAll(argv[k]), &why)) return 4;
    FILE *f = std::fopen(argv[k + 1], "rb"), *o = std::fopen(argv[k + 2], "wb");
    if (!f || !o) return 2;
    int32_t size = 0;
    Bytes d;
    while (std::fread(&size, 4, 1, f) == 1) {
        d.resize(static_cast<size_t>(size));
        if (std::fread(d.data(), 1, d.size(), f) != d.size()) return 2;
        int32_t h5[5];
        std::memcpy(h5, d.data(), 20);
        const int32_t op = h5[0], *a = h5 + 1;
        Out log, img;
        int32_t r = 0;
        if (op >= 30) {
            r = Scene(op, a, d.data() + 20, log, img);
        } else {
            auto g = std::make_unique<ab::GameState>();
            auto v = std::make_unique<fv::State>();
            auto t = std::make_unique<sb::Slots>();
            g->t = &tables;
            auto sp = std::make_unique<sb::Game>(sb::Game{*g, *v});
            sb::Game &s = *sp;
            In in{d.data() + 20};
            EachGame(s, in);
            int32_t flags[32], n = 0;
            in(flags, sizeof flags);
            s.scenario_flags = flags;
            FileHost h;
            int32_t ok = 1, loaded = 1;
            in(&ok, 4), in(&loaded, 4), in(&n, 4);
            h.ok = ok != 0;
            if (n < 0 || n > 1 << 20) return std::fprintf(stderr, "op %d: the images end at %td, buffer %d\n", op, in.p - d.data(), n), 6;
            h.file.resize(static_cast<size_t>(n));  // the buffer (ops 1..9) or the whole file
            in(h.file.data(), h.file.size());
            const bool slots = op >= 9;
            if (slots) EachSlots(*t, in);
            t->sys.loaded = loaded != 0;
            uint8_t *b = h.file.data();
            switch (op) {
                case 1: sb::SaveData(s, b, a[0]); break;
                case 2: sb::LoadData(h, s, b, a[0]); break;
                case 3: sb::SaveResumeData(s, b, a[0]); break;
                case 4: sb::LoadResumeData(s, b, a[0]); break;
                case 5: sb::SetMemberData(g->roster[static_cast<size_t>(a[1])], b, a[0]); break;
                case 6:
                    tables.passive[static_cast<size_t>(a[2]) * 0x30 + 0x10] = static_cast<uint8_t>(a[3]);
                    sb::ReadMemberData(*g, g->roster[static_cast<size_t>(a[1])], b, a[0]); break;
                case 7: sb::SetGameData(h, s, b); break;
                case 8: r = sb::GetGameData(h, s, b); break;
                case 9: r = sb::LoadSaveSlotInfo(s, *t, a[0], a[1] ? nullptr : b); break;
                case 10: r = sb::LoadSaveSlotInfo(h, s, *t, a[0]); break;
                case 11: r = sb::LoadSaveInfo(h, s, *t); break;
                case 12: r = (sb::IsSaveEnable(*t) ? 1 : 0) | (sb::IsSusupendSaveEnable(*t) ? 2 : 0); break;
                case 13: r = sb::SaveGameData(h, s, *t, a[0]); break;
                case 14: r = sb::SwapSaveData(h, s, *t, a[0], a[1]); break;
                case 15: r = sb::LoadGameData(h, s, *t, a[0]); break;
                case 16: r = sb::SaveSuspendData(h, s); break;
                case 17: r = sb::LoadSuspendData(h, s); break;
                case 18: r = sb::DeleteSaveData(h, *t, a[0]); break;
                case 19: sb::InitSystemSaveBuffer(h, t->sys), r = t->sys.loaded; break;
                case 20: r = sb::FlushSystemSave(h, t->sys); break;
                case 21: r = (sb::Save(h, t->sys, a[0], a[1]) ? 1 : 0) | sb::GetSystemSave(t->sys, a[2]) << 8; break;
                default: return 3;
            }
            if (v->oob) return 5;
            log = std::move(h.log);
            EachGame(s, img);
            img(h.file.data(), h.file.size());
            if (slots) EachSlots(*t, img);
        }
        Out all;
        all.I(r), all.I(static_cast<int32_t>(log.b.size()));
        all(log.b.data(), log.b.size());
        all(img.b.data(), img.b.size());
        const int32_t n = static_cast<int32_t>(all.b.size());
        std::fwrite(&n, 4, 1, o);
        std::fwrite(all.b.data(), 1, all.b.size(), o);
    }
    std::fclose(f);
    std::fclose(o);
    return 0;
}
