// battle_system.cpp -- see battle_system.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: GLUE the battle's host and presentation layer (the flow is the VERIFIED btl::BattleScene / BattleSceneDraw)

#include "game/battle_system.h"
#include "game/lang.h"
#include "render/lang_font.h"
#include "game/job_looks.h"
#include "game/cheats.h"
#include "game/pad_layout.h"
#include "game/hand_cursor.h"
#include "game/imode_battle.h"
#include "game/imode_sys.h"
#include "game/imode_window.h"
#include "game/imode_field.h"
#include "game/battle_palette.h"
#include "game/battle_transform.h"
#include "game/battle_windows.h"
#include "game/menu_page.h"
#include "game/menu_view_live.h"
#include "game/effect_view.h"
#include "game/palette_live.h"
#include "game/mtx_anm.h"
#include "game/mtx_efc.h"
#include "game/mtx_particle.h"
#include "game/pad_crawl.h"
#include "game/pad_list.h"
#include "game/pad_reach.h"
#include "game/interp_probe.h"
#include "game/text_host.h"
#include "game/unhandled.h"
#include "game/battle_formula.h"
#include "game/battle_script.h"
#include "game/font_wrap.h"
#include "game/game_rand.h"
#include "game/menu_class.h"
#include "game/start_data.h"

#include <algorithm>
#include <array>
#include <functional>
#include <map>
#include <set>
#include <memory>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <optional>
#include <cstdlib>
#include <utility>

#include "audio/sound_system.h"
#include "game/field_event.h"
#include "game/pad_input.h"
#include "game/sprite_list.h"
#include "game/text_room.h"
#include "render/bitmap_font.h"
#include "render/gles1_renderer.h"
#include "render/icp_image.h"

namespace ffd::game {

using platform::Key;

namespace {

// T122 (Milestone 194): FFD_T122_LOG prints each bottom-window line as drawn ("t122: line '...'", once per change of the page) for
// tools/check_t122.py; FFD_T122_CANARY=cut drops each drawn line's last word, =skip draws no line of the second script message.
int g_t122_messages = 0;  // (the script messages started so far)
// PARITY: ENHANCEMENT test switch
const char *T122Canary() {
    static const char *c = [] { const char *e = std::getenv("FFD_T122_CANARY"); return e ? e : ""; }();
    return c;
}

constexpr int kGaugeFull = 1000;
// ATB (BattleClass):
//   InitBaseTimer @ 0x39b758..0x39b880: base (+0x7e8c) = max(1, sum of AGI
//     (BTLACT +0x68) over every actor in the battle, party and enemies,
//     / their count).
//   CalcMyTimer @ 0x38a830..0x38a904: timer = max(1, max(1, speed (+0x7de0)
//     * base / max(1, AGI')) << 4)  (AGI' = AGI with haste / slow: neutral).
//   InitATBWait @ 0x39b884..0x39b9e8: counter (+0x408) = 0, wait (+0x40c) =
//     max(1, timer * pct (+0x13c) / 100), pct back to 100.
//   BattleScaduleMain @ 0x3902ec..0x390348: every tick counter += max(0,
//     step (+0x138, 16; 24 hasted) + step * field revision / 100); ready
//     when counter >= wait.
//   So a gauge fills in speed * base / AGI ticks.
// The speed (+0x7de0) is InitBtl's table lookup: AtbSpeed in battle_formula.h
// (90 at the default Battle Speed 3).
// System message table 0.
constexpr int kMsgPreemptive = 265, kMsgSneak = 266, kMsgBackAttack = 267, kMsgCounter = 314;
// Battle opening (i-mode reference capture): the enemies stand alone for
// kEnterDelay ticks, then the party walks in from off the right edge, one
// member kEnterStagger ticks after the other, each over kEnterTicks.
constexpr int kEnterDelay = 8, kEnterStagger = 2, kEnterTicks = 14;
constexpr int kIntroTicks = kEnterDelay + 3 * kEnterStagger + kEnterTicks;
constexpr int kScale = 2;          // UI font scale
constexpr float kFieldH = 272.f;   // battle field above the windows
constexpr int kPoseW = 50, kPoseH = 48;
constexpr int kImodeCellW = 16, kImodeCellH = 24;  // i-mode walking-sheet cell
constexpr float kBackRowDx = 28.f;                 // back-row party x offset (640 layout)

const render::Color kWhite{1.f, 1.f, 1.f, 1.f};
const render::Color kGrey{0.55f, 0.55f, 0.6f, 1.f};
const render::Color kGold{1.f, 0.92f, 0.55f, 1.f};
const render::Color kShadow{0.f, 0.f, 0.f, 0.7f};
// Command window: Attack, Item, Defend, Run (action kinds 0, 3, 1, 2).

}  // namespace

// PARITY: GLUE-ADAPTER destructor}  // namespace

// PARITY: PLATFORM the pictures' GL textures
BattleSystem::~BattleSystem() {
    for (auto &kv : textures_) render::DestroyTexture(&kv.second.tex);
}

// PARITY: PLATFORM texture cache
const LoadedTexture *BattleSystem::Texture(GameCore &game, const std::string &name) {
    auto it = textures_.find(name);
    if (it != textures_.end()) return it->second.tex.id ? &it->second : nullptr;
    LoadedTexture &t = textures_[name];
    std::string why;
    if ((!game.assets().obb->Find(name) && !IsAllJobsName(name)) || !LoadTextureWithOverride(game.assets(), name, &t, &why)) {
        std::printf("battle: %s: %s\n", name.c_str(), why.empty() ? "not in main.obb" : why.c_str());
        return nullptr;
    }
    return &t;
}

// MtxTexture::LoadTextureFromICPBuffer @ 0x37e900's size words for a main.obb image (ICP: the header's s16 +4 / +6;
// INP: LoadImageBuffer's PNG width / height). The game logic sizes the monster models from these, never from the
// i-mode replacement art (found by tools/parity/emu_ticks.py: the i-mode sizes moved CheckEnemyPosition's rows).
// PARITY: GLUE-ADAPTER image header reader
bool BattleSystem::AndroidImageSize(GameCore &game, const std::string &name, int *w, int *h) {
    std::vector<uint8_t> d;
    if (!game.assets().obb->Read(name, &d)) return false;
    switch (render::ClassifyTexture(d.data(), d.size())) {
        case render::TexContainer::Icp:
            if (d.size() < 8) return false;
            *w = static_cast<int16_t>(d[4] | d[5] << 8);
            *h = static_cast<int16_t>(d[6] | d[7] << 8);
            return true;
        case render::TexContainer::Inp:  // "IN" + 2 bytes, then the PNG: IHDR width / height (big endian)
            if (d.size() < 4 + 24) return false;
            *w = static_cast<int>(static_cast<uint32_t>(d[20]) << 24 | d[21] << 16 | d[22] << 8 | d[23]);
            *h = static_cast<int>(static_cast<uint32_t>(d[24]) << 24 | d[25] << 16 | d[26] << 8 | d[27]);
            return true;
        default:
            return false;
    }
}

// PARITY: ENHANCEMENT i-mode or Android battle sheet
void BattleSystem::SetCharaLook(GameCore &game, Actor &actor, int image, int palette) {
    const std::string field = "fldchr" + std::to_string(image) + "_0.dat";
    if (game.assets().imode_art && !ImodeOverridePath(game.assets(), field).empty()) {
        const LoadedTexture *t = Texture(game, field);
        if (t && t->kind == OverrideKind::Imode && t->tex.width == 5 * kImodeCellW && t->tex.height == 6 * kImodeCellH) {
            actor.tex = t;
            actor.imode_sheet = true;
            actor.chara_sheet = false;
            return;
        }
    }
    // (a member in a job: the job's picture in the member's colours, the palette of MEMBER_STATUS +0xb4; without that file the first one)
    std::string poses = "fldchr" + std::to_string(image) + "_" + std::to_string(palette) + "_1.dat";
    if (!game.assets().obb->Find(poses)) poses = "fldchr" + std::to_string(image) + "_0_1.dat";
    if (std::string aj = AllJobsName(game.assets(), image, palette, true); !aj.empty()) poses = aj;  // (T150: the all-jobs recolour)
    actor.tex = Texture(game, poses);
    actor.chara_sheet = true;
    actor.imode_sheet = false;
}

// PARITY: ENHANCEMENT a member's picture on the port's pages (who is shown comes from the VERIFIED view model, DrawPlayerIconList; the
// i-mode layout replaces it, CLAUDE.md MENUS = I-MODE)
void BattleSystem::DrawPortrait(GameCore &game, int image, float cx, float cy, float scale, int palette) {
    Actor a;
    SetCharaLook(game, a, image < 0 ? 13 : image, palette);
    if (!a.tex || !a.tex->tex.id) return;
    // (T66, FFD_LOOK_LOG: the file a page's picture (image, palette) is drawn from; "member" = image * 1000 + palette)
    if (looks::LogOn()) looks::Log("portrait", (image < 0 ? 13 : image) * 1000 + palette, {image < 0 ? 13 : image, palette}, a.tex->source);
    // (T77, FFD_TEXTROOM_LOG: the drawn box, its scale and whether it is an i-mode sheet -- game/text_room's picture rules; with
    //  --android-art the Android pictures are the chosen art. FFD_T77_CANARY=big: every picture 1.5 x -> "picscale" / "picover" / "picframe")
    static const bool big = [] {
        const char *c = std::getenv("FFD_T77_CANARY");
        return c && std::string(c) == "big";
    }();
    if (big) scale *= 1.5f;
    const auto drawn = [&](const render::Rect &src, float s) {
        const float x = std::floor(cx - static_cast<float>(src.w) * s * 0.5f), y = std::floor(cy - static_cast<float>(src.h) * s * 0.5f);
        render::DrawSpriteRegion(a.tex->tex, src, x, y, s);
        if (textroom::On())
            textroom::Picture(x, y, static_cast<float>(src.w) * s, static_cast<float>(src.h) * s, s,
                              a.tex->kind == OverrideKind::Imode || !game.assets().imode_art, a.tex->source);
    };
    if (a.imode_sheet) {
        drawn({0, 2 * kImodeCellH, kImodeCellW, kImodeCellH}, 2.f * scale);
    } else if (int c[4]; a.tex->layout == ArtLayout::Pose && iart::PoseOf(*a.tex, 0, c)) {
        drawn({c[0], c[1], c[2], c[3]}, 2.f * scale);
    } else {
        drawn({0, 0, kPoseW, kPoseH}, 1.5f * scale);
    }
}

// The records decoded (MEMBER_STATUS fields, member_ability.h / start_data.h).
// PARITY: GLUE-ADAPTER a member record decoded for the logs and pages (read only)
PartyMemberState BattleSystem::View(int member) const {
    const ability::MemberImage &m = Record(member);
    const auto u16 = [&m](size_t o) { return static_cast<int>(m[o] | m[o + 1] << 8); };
    PartyMemberState s;
    s.member = Clamp(member);
    s.level = static_cast<int8_t>(m[0x114]) + 1;
    s.exp = ability::S32(&m[0x38]);
    s.hp = ability::S32(&m[0x118]);
    s.mp = ability::S32(&m[0x11c]);
    s.condition = static_cast<uint32_t>(ability::S32(&m[0x120]));
    s.max_hp = ability::S32(&m[0x1f0]);
    s.max_mp = ability::S32(&m[0x1f4]);
    int *const stat[5] = {&s.strength, &s.agility_stat, &s.vitality, &s.intellect, &s.spirit};
    for (size_t k = 0; k < 5; ++k) *stat[k] = ability::S32(&m[0x1f8 + 4 * k]);
    s.attack = ability::S32(&m[0x20c]);
    s.accuracy = ability::S32(&m[0x210]);
    s.defence = ability::S32(&m[0x214]);
    s.evasion = ability::S32(&m[0x218]);
    s.view_attack = ability::CalcViewAtc(m);
    s.agility = s.agility_stat;  // the ATB speed reads AGI (InitATBWait)
    s.back_row = ability::S32(&m[0x134]) != 0;
    s.counter_rate = ability::S32(&m[0x13c]);
    s.slots_set = true;
    s.slot_count = ability::S16(&m[0x302]);
    for (size_t k = 0; k < 6; ++k) s.slots[k] = ability::S16(&m[0x304 + 2 * k]);
    for (size_t k = 0; k < 5; ++k) s.equip[k] = ability::S16(&m[0x4e + 2 * k]);
    for (size_t k = 0; k < 32; ++k) s.magic_bits[k] = m[0x5c + k];
    for (size_t k = 0; k < 16; ++k) s.ability_bits[k] = m[0x9c + k];
    s.jp = ability::S32(&m[0xc0]);
    s.job = m[0x34];
    for (size_t k = 0; k < 0x14; ++k) {
        s.job_level[k] = static_cast<int8_t>(m[0xc4 + k]);
        s.job_point[k] = u16(0xec + 2 * k);
    }
    return s;
}

// PARITY: GLUE-ADAPTER runs the VERIFIED GameClass::InitGameData member part + GameClass::ReadStartData (game/start_data.cpp)
bool BattleSystem::NewGameRecords(GameCore &game, const start::StartWords &w, const std::vector<std::string> &names) {
    std::string why;
    if (!LoadData(game, &why) || !abil_ok_ || abil_.levels.empty()) return false;
    ability::GameState &g = Live();
    // GameClass::init @ 0x3d68a8: +0x30 = the member's own index (all 24), before LoadBootData.
    InitMembers(g);
    // InitGameData runs with the count the boot's ReadStartData left (LoadBootData @ 0x3dd4ac reads the start data
    // first): chara_set.dat's.
    if (chara_set_raw_.size() >= 14) {
        const uint8_t *c = chara_set_raw_.data() + ability::S32(chara_set_raw_.data() + 4);
        g.member_count = static_cast<int16_t>(static_cast<uint16_t>(c[0] << 8)) | c[1];
    }
    start::RosterMembers mem(g);
    start::InitGameData(g, w, mem);
    const bool ok = start::ReadStartData(g, w, chara_set_raw_.empty() ? nullptr : chara_set_raw_.data(),
                                         chara_set_raw_.size(), names);
    std::printf("battle: new game records: %d members (chara_set.dat %s), job levels up to %d\n", g.member_count,
                ok ? "read" : "missing", w.job_level_cap);
    return ok;
}

// PARITY: ENHANCEMENT (Milestone 221) a member's default name after a change of the language, as ReadStartData writes it (0x2f bytes)
void BattleSystem::SetRecordName(int member, const std::string &name) {
    if (!live_g_ || member < 0 || member >= ability::kRosterSize) return;
    uint8_t *m = live_g_->roster[static_cast<size_t>(member)].data();
    std::memset(m, 0, 0x30);
    std::memcpy(m, name.data(), std::min<size_t>(name.size(), 0x2f));
}

// PARITY: GLUE-ADAPTER forwarder to the VERIFIED start::AddJp (GameClass::AddJp @ 0x3e7024, emu_start)
void BattleSystem::AddJp(int member, int jp) { start::AddJp(*live_g_, member, jp); }

// Saves before format 9 kept the port's member fields: the records are rebuilt from them (the new game's records,
// then the saved level / EXP / HP / MP / condition / row / job / equipment / learned bits / slots / job levels, then
// SetJobStatus(m, false)).
// PARITY: ENHANCEMENT the port's own oldest save files
void BattleSystem::MigrateMembers(const std::deque<PartyMemberState> &states) {
    for (const PartyMemberState &s : states) {
        if (s.member < 0 || s.member >= ability::kRosterSize) continue;
        ability::MemberImage &m = Record(s.member);
        const auto put16 = [&m](size_t o, int v) {
            m[o] = static_cast<uint8_t>(v);
            m[o + 1] = static_cast<uint8_t>(static_cast<unsigned>(v) >> 8);
        };
        if (s.job >= 0) m[0x34] = static_cast<uint8_t>(s.job);
        ability::W32Le(&m[0x38], static_cast<uint32_t>(s.exp));
        for (size_t k = 0; k < 5; ++k) put16(0x4e + 2 * k, s.equip[k]);
        bool any = false;
        for (uint8_t b : s.magic_bits) any = any || b;
        for (uint8_t b : s.ability_bits) any = any || b;
        if (any) {  // (saves before format 6 kept no learned bits: the start data's stay)
            for (size_t k = 0; k < 32; ++k) m[0x5c + k] = s.magic_bits[k];
            for (size_t k = 0; k < 16; ++k) m[0x9c + k] = s.ability_bits[k];
        }
        ability::W32Le(&m[0xc0], static_cast<uint32_t>(s.jp));
        for (size_t k = 0; k < 0x14; ++k) m[0xc4 + k] = static_cast<uint8_t>(s.job_level[k]);
        for (size_t k = 0; k < 0x14; ++k) put16(0xec + 2 * k, s.job_point[k]);
        m[0x114] = static_cast<uint8_t>(std::max(s.level - 1, 0));
        ability::W32Le(&m[0x134], s.back_row ? 1u : 0u);
        if (s.slots_set) {
            put16(0x302, s.slot_count);
            for (size_t k = 0; k < 6; ++k) put16(0x304 + 2 * k, s.slots[k]);
        }
        RecalcStats(s.member);
        ability::W32Le(&m[0x118], static_cast<uint32_t>(std::min(s.hp, ability::S32(&m[0x1f0]))));
        ability::W32Le(&m[0x11c], static_cast<uint32_t>(std::min(s.mp, ability::S32(&m[0x1f4]))));
        ability::W32Le(&m[0x120], s.condition);
    }
}

// MoveScript opcode 0x13 RECOVER on the live records, party 0 = `party` (its 8 places).
// PARITY: GLUE-ADAPTER runs the VERIFIED ability::EventRecover (MoveScript opcode 0x13 @ 0x3d3088 / 0x3d51c0; emu_btlact)
void BattleSystem::EventRecover(int member, const std::array<int, 8> &party) {
    ability::GameState &g = Live();
    g.party = 0;
    g.party_slots.fill(-1);
    for (size_t c = 0; c < party.size(); ++c) g.party_slots[c] = party[c];
    static const bool canary = std::getenv("FFD_RECOVER_CANARY") != nullptr;  // (run_tests: the trace's records must show it)
    if (!canary) ability::EventRecover(g, member);
    std::printf("event: RECOVER %d\n", member);
}


namespace {
// battle_core.cpp's callees in the port: GameClass::Rand, the party's
// MEMBER_STATUS images (BTLACT +0x8 = kRosterBase + member * 0x4c4),
// SetStartAction recorded for the caller, system messages.
constexpr uint64_t kRosterBase = 0x1a180;
// The addresses the sprite objects and the menu widgets stand for in the image's
// stored pointers (past the BattleClass image and the roster pointers).
constexpr uint64_t kObjBase = 0x100000, kMenuBase = 0x200000;
// The address the battle-script buffer (bsc.dat) stands for in the image's stored pointer (+0x81b8).
constexpr uint64_t kBscBase = 0x400000;
constexpr size_t kObjSize = 0x200;
// Milestone 65: the addresses btlanm_sp.dat and the battle models' textures (GetTexture: MtxTexture +0x38 /
// +0x3c width / height, one 0x40 record per image slot) stand for.
constexpr uint64_t kAnmBase = 0x500000, kTexBase = 0x600000;
// Milestone 97: the records are whole MtxTexture images (0x78 bytes: +4 the GL name, +0x38 / +0x3c the size, +0x58
// the index, +0x5c / +0x60 the reference id / count, +0x70 the manager), GameClass+0x173f8's MtxTextureManager
// (GameClass::init: Create(0x200)) with its header after them (kTexMgr: +0 the array, +8 the count, +0xc / +0x10 the
// reference range InitEffectWork sets to 0x23..0x1ff).
constexpr size_t kTexRec = 0x78;
constexpr int kTexSlots = 0x200;
constexpr uint64_t kTexMgr = kTexBase + static_cast<uint64_t>(kTexSlots) * kTexRec;
// Milestone 97: the battle's MtxSpriteManager (GetSpriteManager: its node pool; kSprNodes nodes of 0x60 bytes).
constexpr uint64_t kSprBase = 0xc00000;
constexpr int kSprNodes = 64;
// Milestone 91: the _MALLOC heap of the animators' image lists (MtxAnmCtrl::SetAnimeData / SetImageList / CopyAnimeData).
constexpr uint64_t kAnmHeapBase = 0x700000;
constexpr size_t kAnmHeapSize = 0x40000;  // (freed lists are used again, the oldest first, once it is full)
// Milestone 93: the effect player's addresses: the MtxEfcCtrl pool (GameClass::init's 0x100), the effect animators'
// pool (MtxAnmCtrl, from GetAnmManager), both managers and the event record (kEfcBase); the effects' _MALLOC heap
// (kEfcHeapBase); btlefc_sp.dat ([GameClass+0x4dea8], kEfcPackBase); the item records GetItemData returns
// (GameClass+0x25380, kEfcItemBase).
constexpr uint64_t kEfcBase = 0x800000;
constexpr int kEfcPool = 0x100, kEfcAnmPool = 0x200;
constexpr uint64_t kEfcAnmBase = kEfcBase + kEfcPool * 0x168, kEfcMgr = kEfcAnmBase + kEfcAnmPool * 0xf0,
                   kEfcAnmMgr = kEfcMgr + 0x30, kEfcEv = kEfcMgr + 0x60;
// Milestone 94: GetObjManager / GetParticleManager for InitEffectWork / ReleaseEffectWork (count 0: the port's battle
// sprite objects are its own MtxObjCtrl images, Initialize'd at the battle's set-up, and the battle has no particle
// pool), and the magic records GetMgcData returns (GameClass+0x343c0, kEfcMgcBase).
constexpr uint64_t kEfcObjMgr = kEfcEv + 0x40, kEfcParMgr = kEfcObjMgr + 0x30;
constexpr size_t kEfcStoreSize = kEfcParMgr + 0x30 - kEfcBase;
constexpr uint64_t kEfcHeapBase = 0x1000000;
constexpr size_t kEfcHeapSize = 0x400000;
constexpr uint64_t kEfcPackBase = 0x2000000, kEfcItemBase = 0x1800000;
constexpr uint64_t kEfcMgcBase = 0x1900000;
// [App]+0x188 / +0x18c (App::initScreenRatio: MATH_MAX(w / 640, h / 384) / (w / 640), / (h / 384)) on the original's
// 640 x 384 logic screen: {1.0f, 1.0f}. ReadBtlPlayerModel stores the pair in the animator's +0x78 (its second scale).
constexpr uint64_t kAppScreenRatio = 0x3f8000003f800000ull;
}  // namespace

// (Outside the anonymous namespace: LiveBtlHooks, declared in battle_system.h, derives from it.)
// PARITY: GLUE-ADAPTER battle_core.cpp's outside calls: the random numbers, the records, the message tables
struct PortBtlHooks : btl::Hooks {
    const ability::GameState *g = nullptr;
    const GameCore *game = nullptr;
    std::vector<std::pair<int, int>> actions;  // (BTLACT slot, action)
    int Rand(int n) override {
        const int v = GameRand(n);
        if (trace_rand && trace_rand_n) std::fprintf(trace_rand, "R %d %d %d\n", *trace_rand_n, n, v);
        return v;
    }
    std::FILE *trace_rand = nullptr;  // FFD_BTL_TRACE + FFD_BTL_TRACE_RAND=1: every GameClass::Rand (step, bound, roll)
    const int *trace_rand_n = nullptr;
    const ability::MemberImage *Member(uint64_t ptr) override {
        if (!g || ptr < kRosterBase || (ptr - kRosterBase) % ability::kMemberSize) return nullptr;
        const uint64_t k = (ptr - kRosterBase) / ability::kMemberSize;
        return k < static_cast<uint64_t>(ability::kRosterSize) ? &g->roster[static_cast<size_t>(k)] : nullptr;
    }
    void SetStartAction(int actor, int action, bool) override { actions.emplace_back(actor, action); }
    // GetObjManager's free-list pop: the 13 sprite objects of Battle::mem in order.
    uint64_t next_obj = kObjBase, obj_end = kObjBase;
    uint64_t NewObject() override {
        if (next_obj >= obj_end) return 0;
        const uint64_t o = next_obj;
        next_obj += kObjSize;
        return o;
    }
    // MenuText: [GameClass+0x4de00] is system_message.dat's section 0 as stored, the table GetSystemMessage parses
    // (LiveBtlHooks::SystemMessage).
    std::string SystemMessage(int id) override { return MenuText(id); }
    std::string MenuText(int32_t id) override {
        std::string m = game ? std::string(game->assets().messages.Get(0, id, game->assets().language)) : std::string();
        // FFD_BTL_TRACE (Milestone 96): the stored text served, once per id, so emu_ticks serves the original the same
        // strings, tags and all: its own GetSystemMessage parses them (StartTopMessage runs only for a non-empty one).
        if (trace_msg && trace_msg_ids.insert(id).second) {
            std::fprintf(trace_msg, "Y %d ", id);
            for (unsigned char c : m) std::fprintf(trace_msg, "%02x", c);
            std::fprintf(trace_msg, "\n");
        }
        return m;
    }
    std::FILE *trace_msg = nullptr;
    int trace_buttons = 0;  // (the trace's last K line)
    std::set<int> trace_msg_ids;
    // BattleScaduleWin's names: system_message.dat tables 7 (jobs, 33 = the job records),
    // 8 (spells) and 9 (abilities), the tables the field menu reads.
    std::string Pair(size_t table, int32_t id) {
        std::string m = game && id >= 0
                            ? game->assets().PairName(table, id)
                            : std::string();
        // FFD_BTL_TRACE (Milestone 96): the command (5) / item (6) / spell (8) names served: the original reads them
        // through the records' +0 name pointers (GetCommandAbilityData / GetItemData / GetMgcData), and some steps
        // run only for a non-empty name (the spell's top line); emu_ticks points the records at the same text.
        if (trace_msg && (table == 5 || table == 6 || table == 8) && trace_name_ids.insert({table, id}).second) {
            std::fprintf(trace_msg, "N %zu %d ", table, id);
            for (unsigned char c : m) std::fprintf(trace_msg, "%02x", c);
            std::fprintf(trace_msg, "\n");
        }
        return m;
    }
    std::set<std::pair<size_t, int32_t>> trace_name_ids;
    std::string JobName(int32_t job) override { return Pair(7, job); }
    std::string MagicName(int32_t id) override { return Pair(8, id); }
    std::string PassiveName(int32_t id) override { return Pair(9, id); }
};

namespace {
// The port-owned menu store (Battle::mem at kStoreBase): the six JobsMenuListControl windows
// ([+0x6e50] + k * 0x120), the six target MenuWidgets ([+0x6e70] + k * 0x50), each window's item
// list (kListCap x 0x18 at +0xc8) and operator new's menu objects (a ring of kObjRing x 0x100).
// BattleSceneInit's objects (the widget, the command item list and buttons, the window and widget
// arrays) are bump-allocated at kStorePerm; later ones (the menu pages' buttons) use the ring.
constexpr uint64_t kStoreBase = 0x300000;
constexpr size_t kStorePerm = 0, kStoreItems = 0x2000, kStoreObjs = 0x4000, kStoreSize = 0x8000;
constexpr int kListCap = 64, kObjRing = 64;
constexpr uint64_t kMsgBase = 0x340000;
constexpr size_t kMsgList = 0x100, kMsgSize = 0x1000;
// PARITY: GLUE-ADAPTER little-endian store
void Put64(uint8_t *p, uint64_t v) {
    for (int i = 0; i < 8; ++i) p[i] = static_cast<uint8_t>(v >> (8 * i));
}
// PARITY: GLUE-ADAPTER little-endian load
uint64_t Get64(const uint8_t *p) {
    uint64_t v = 0;
    for (int i = 7; i >= 0; --i) v = v << 8 | p[i];
    return v;
}
}  // namespace

// PARITY: GLUE-ADAPTER the live battle's callee layer: the menu widgets on the port-owned store (PARITY-TODO(BattleClass::BattleSceneInit @ 0x382470: the widget construction; MenuWidget::Update / JobsMenuListControl: their touch logic, here the PC keys)), the key / touch queries from PadInput, sounds and names
struct LiveBtlHooks : PortBtlHooks {
    // The cursors of the last step's draw pass (StepDrawGfx): DrawCursor's (x, y, flip, alpha) and DrawBtlIconAnime's.
    struct Marker {
        int32_t time, flip;
        float x, y;
        int32_t alpha;
    };
    std::vector<std::array<int32_t, 4>> step_cursors;
    std::vector<Marker> step_markers;
    BattleSystem *sys = nullptr;
    GameCore *gc = nullptr;
    btl::Battle *bt = nullptr;
    std::map<uint64_t, std::string> text;  // SetListMessage, by item address
    // This tick's input.
    bool up = false, down = false, left = false, right = false, confirm = false, cancel = false, start = false,
         pass = false, confirm_repeat = false, all_key = false;
    bool consumed = false;  // a menu took this tick's confirm / cursor
    bool perm = false;      // BattleSceneInit is allocating
    uint64_t perm_next = kStoreBase + kStorePerm;
    bool touch14 = false;   // the one / all toggle (ChangeTargetOne_or_All reads GetTouchInfo +0x14)
    // FFD_BTL_TRACE=<file> (Milestone 95, test hook): the BattleScene step count and the trace file the widget
    // results are recorded in (tools/parity/emu_ticks.py replays them on the original).
    std::FILE *trace = nullptr;
    int trace_n = 0;
    int auto_battle = 0, auto_step = 0;  // (Milestone 142, T23's check: the battle's number and its step, with or without a trace)
    LiveBtlHooks() = default;
    LiveBtlHooks(const LiveBtlHooks &) = delete;
    LiveBtlHooks &operator=(const LiveBtlHooks &) = delete;
    ~LiveBtlHooks() override {
        if (trace) std::fclose(trace);  // (the next battle opens the file anew)
    }
    // The bottom message's line list (StartBottomMessage's _MALLOC + CreateStrParseMessage): the list at
    // kMsgBase, the lines' text after it (Battle::mem; BattleSceneEnd / op 16's _FREE calls are no-ops).
    std::vector<uint8_t> msg_store = std::vector<uint8_t>(kMsgSize, 0);
    // Milestone 65: the battle models' textures (GetTexture(slot) at kTexBase + slot * kTexRec), sized from
    // the image actors' decoded sprites (model_wh: actor k's width / height). Party slots are 0xe + k
    // (SetBtlPlayerModel), monster slots 9 + 2k + animator (SetBtlEnemyModel).
    std::vector<uint8_t> tex_store = [] {
        std::vector<uint8_t> v(static_cast<size_t>(kTexSlots) * kTexRec + 0x20, 0);
        for (int i = 0; i < kTexSlots; ++i) ability::W32Le(&v[static_cast<size_t>(i) * kTexRec + 0x58], static_cast<uint32_t>(i));
        uint8_t *m = &v[static_cast<size_t>(kTexSlots) * kTexRec];
        for (int b = 0; b < 8; ++b) m[b] = static_cast<uint8_t>(kTexBase >> (8 * b));
        ability::W32Le(m + 8, static_cast<uint32_t>(kTexSlots));
        ability::W32Le(m + 0x10, 0xffffffffu);  // (no reference range before InitEffectWork)
        return v;
    }();
    std::array<int32_t, 2 * btl::kActors> model_wh{};
    // PARITY: GLUE-ADAPTER GetTexture(slot) @ 0x3d6674: MtxTextureManager::Get (VERIFIED mtx::TexMgrGet) on the battle's
    // manager, the record's size words from the live image (a model slot: the actor's decoded sprite; another: the
    // loaded image's Android size) and +4 (the GL name: nonzero once loaded; MtxAnmCtrl::Draw's one-image form skips 0)
    uint64_t GetTexture(int32_t slot) override {
        const uint64_t a = mtx::TexMgrGet(anm_mem, kTexMgr, slot);
        if (!a) return 0;
        uint8_t *t = &tex_store[static_cast<size_t>(slot) * kTexRec];
        int k = slot >= 19 && slot < 9 + 2 * btl::kActors ? (slot - 9) / 2 : slot >= 14 && slot < 19 ? slot - 14 : -1;
        if (k >= 5 && tex_logic[static_cast<size_t>(slot)].first > 0) k = -1;  // (a monster picture: its own size; a frog's, ...)
        if (k >= 0 && k < btl::kActors) {
            ability::W32Le(t + 0x38, static_cast<uint32_t>(model_wh[2 * static_cast<size_t>(k)]));
            ability::W32Le(t + 0x3c, static_cast<uint32_t>(model_wh[2 * static_cast<size_t>(k) + 1]));
        } else {
            ability::W32Le(t + 0x38, static_cast<uint32_t>(tex_logic[static_cast<size_t>(slot)].first));
            ability::W32Le(t + 0x3c, static_cast<uint32_t>(tex_logic[static_cast<size_t>(slot)].second));
        }
        ability::W32Le(t + 4, chara_tex[static_cast<size_t>(slot)] ? 1u : 0u);
        return a;
    }
    // Milestone 91: the animation player live (game/mtx_anm.cpp, VERIFIED in emu_anm) on the sprite objects
    // (BTLACT [+0x648], MtxObjCtrl: MtxObjManager::Exec / IsObjMoving) and the animators the model loaders fill
    // (ReadBtlPlayerModel / SetBtlEnemyModel: MtxAnmCtrl::Initialize / SetAnimeData / SetImageList / Release).
    std::vector<uint8_t> anm_heap = std::vector<uint8_t>(kAnmHeapSize, 0);
    uint64_t anm_heap_next = kAnmHeapBase;
    std::map<uint64_t, uint64_t> anm_sizes;                   // the lists in use: their sizes
    std::vector<std::pair<uint64_t, uint64_t>> anm_freed;  // the freed ones, in order
    // GameClass::LoadCharaImage(slot, image, pal): the slot's battle sheet (fldchr<image>_<pal>.dat, else
    // fldchr<image>_0.dat) for the renderer.
    std::array<const LoadedTexture *, kTexSlots> chara_tex{};
    // Milestone 106: PaletteCtrlClass on the battle's texture slots (12 the background, the models', the effects') and
    // BattleClass's users of it (game/battle_palette.h, VERIFIED): the status colours, the flashes, the deaths' fades.
    PaletteLive pal;
    template <typename Fn>
    void Pal(Fn &&fn) {
        static const bool off = std::getenv("FFD_PALETTE_CANARY") != nullptr;  // (run_tests: no palette work)
        if (!bt || off) return;
        btl::PalCtx p{*bt, pal.c, pal};
        fn(p);
    }
    // PARITY: GLUE-ADAPTER the hooks -> the verified palette functions
    void PaletteExec() override {
        Pal([](btl::PalCtx &p) { pal::PaletteExec(p.c, p.h); });
    }
    void BgStatusFlash() override { Pal(btl::BgStatusFlash); }
    void SetStatusPal(uint8_t *a) override {
        Pal([&](btl::PalCtx &p) { btl::SetStatusPal(p, a); });
    }
    void AttackPalette(uint8_t *a) override { StartFlushPalette(a); }  // (ChrActionAttack @ 0x3a5a74: the same calls)
    void StartFlushPalette(uint8_t *a) override {
        Pal([&](btl::PalCtx &p) { btl::StartFlushPalette(p, a); });
    }
    void PartPalette(uint8_t *a, int form, int32_t id) override {
        Pal([&](btl::PalCtx &p) { btl::PartPalette(p, a, form, id); });
    }
    void ResetPalette(int32_t id) override {
        PaletteResetEvent(id);
        PaletteDisposeImage(id);
    }
    void PaletteResetEvent(int32_t id) override {
        if (PaletteLive::In(id)) pal::ResetPaletteEvent(pal.c, id);
    }
    void PaletteDisposeImage(int32_t id) override { pal.Dispose(id); }
    void PaletteRelease() override {
        for (int32_t id = 12; id < pal::kSlots; ++id) ResetPalette(id);
    }
    uint64_t ScriptFx(int which, uint8_t *act, uint64_t ptr, std::initializer_list<int32_t> v) override {
        const std::vector<int32_t> a(v);
        bool done = true;
        Pal([&](btl::PalCtx &p) {
            constexpr int32_t kParty = 5;  // g_ActivePartyCount @ 0x4649fc
            switch (static_cast<btl::ScriptFxId>(which)) {
                case btl::ScriptFxId::kPaletteNormal: btl::BscSetPaletteNormal(p, a[0], kParty); break;
                case btl::ScriptFxId::kPaletteFade: btl::SetPaletteFade(p, act, a[0]); break;
                case btl::ScriptFxId::kPalRotate: btl::SetPalRotate(p, act, a[0], a[1]); break;
                case btl::ScriptFxId::kTargetPalFade: btl::SetTargetPalFade(p, a[0]); break;
                case btl::ScriptFxId::kTargetPalRotate: mtx::BtlSetTargetPalRotate(efc_mem, a[0]); break;
                case btl::ScriptFxId::kBgFadeEvent: btl::SetBtlBgFadeEvent(p, a[0], a[1], a[2], a[3] != 0); break;
                case btl::ScriptFxId::kBscPaletteFade:
                    btl::BscSetPaletteFade(p, a[0], a[1], a[2], a[3], a[4] != 0, kParty);
                    break;
                default: done = false;
            }
        });
        if (done || !bt) return 0;
        // Milestone 110: the scripts' effects (they did not play before: their waits ended at once).
        const auto obj = [this](uint64_t t) { return t ? U64At(EfcAt(t + 0x648, 8)) : 0; };
        switch (static_cast<btl::ScriptFxId>(which)) {
            case btl::ScriptFxId::kEffectPlay:
                std::printf("battle: script effect %d/%d\n", a[0], a[1]);
                return mtx::BtlEffectPlay(efc_mem, a[0], a[1], act ? Get64(act + 0x648) : 0, obj(ptr), a[2], a[3], a[4]);
            case btl::ScriptFxId::kThrowItem: {
                EfcStart h(*this);
                btl::PlayThrowItemEffect(*bt, h, act);
                return 0;
            }
            case btl::ScriptFxId::kBgEffect: {
                std::printf("battle: script background effect %d: %d/%d\n", a[0], a[1], a[2]);
                EfcStart h(*this);
                return btl::SetBtlBgEffect(*bt, h, a[0], a[1], a[2], a[3]);
            }
            case btl::ScriptFxId::kEfcFinalize: mtx::EfcFinalize(efc_mem, ptr); return 0;
            case btl::ScriptFxId::kEfcInitialize:
                if (uint8_t *e = EfcAt(ptr, 0x168)) mtx::EfcInitialize(e);
                return 0;
            default:
                std::printf("battle: unhandled script effect call %d\n", which);  // (run_tests.sh fails on it)
                return btl::Hooks::ScriptFx(which, act, ptr, v);
        }
    }
    static uint64_t U64At(const uint8_t *p) { return p ? Get64(p) : 0; }
    // PARITY: GLUE-ADAPTER btl::EffectHost over the live effect player
    struct EfcStart final : btl::EffectHost {
        LiveBtlHooks &l;
        explicit EfcStart(LiveBtlHooks &x) : l(x) {}
        uint8_t *At(uint64_t a, size_t n) override { return l.EfcAt(a, n); }
        uint64_t Manager() override { return kEfcMgr; }
        uint64_t EffectPlay(int32_t type, int32_t id, uint64_t base, uint64_t target, int32_t variant, int32_t layer,
                            int32_t item) override {
            return mtx::BtlEffectPlay(l.efc_mem, type, id, base, target, variant, layer, item);
        }
        void Finalize(uint64_t e) override { mtx::EfcFinalize(l.efc_mem, e); }
        void Initialize(uint64_t e) override {
            if (uint8_t *p = l.EfcAt(e, 0x168)) mtx::EfcInitialize(p);
        }
    };
    uint64_t EfcManagerAddr() override { return kEfcMgr; }
    // Milestone 110 (game/battle_transform.h, VERIFIED in emu_btltrans): the looks the statuses change, the battlefield's
    // element, the monsters' picture change (EneActionTransform: MtxAnmCtrl::CopyAnimeData), the bars of BattleScaduelTelepo.
    // PARITY: GLUE-ADAPTER the hooks -> the verified functions
    void SetPlayerTransform(uint8_t *a) override {
        if (bt) btl::SetPlayerTransform(*bt, a);
    }
    void SetEnemyTransformStatus(uint8_t *a, bool now) override {
        if (!bt) return;
        const bool change = a[0xbd] & 0x40;
        btl::SetEnemyTransformStatus(*bt, a, now);
        if (change)
            std::printf("battle: actor %d changes its looks (statuses %08x)\n", ability::S32(a + 4),
                        static_cast<unsigned>(ability::S32(a + 0xb4)));
    }
    void CalcActivateParam(bool wait) override {
        if (!bt) return;
        struct H final : btl::ActivateHost {
            LiveBtlHooks &l;
            explicit H(LiveBtlHooks &x) : l(x) {}
            bool BackgroundLoaded() override { return l.sys && l.sys->bg_; }
            void SetPaletteEvent(int32_t id, int32_t mode, int32_t colour, int32_t level, int32_t len, bool back,
                                 int32_t delay) override {
                l.Pal([&](btl::PalCtx &p) { pal::SetPaletteEvent(p.c, id, mode, colour, level, len, back, delay); });
            }
        } h(*this);
        const int32_t magic = ability::S32(&bt->b[0x7db8]);
        btl::CalcActivateParam(*bt, h, wait);
        if (magic > 0)
            std::printf("battle: the field takes elements %02x (rate %d, time %d)\n", static_cast<unsigned>(bt->b[0x154]),
                        ability::S32(&bt->b[0x158]), ability::S32(&bt->b[0x15c]));
    }
    void CopyAnime(uint8_t *a, int32_t k) override {
        uint8_t *o = P(Get64(a + 0x648), mtx::kObjSize);
        if (o && (k == 0 || k == 1)) mtx::AnmCopyAnimeData(anm_mem, o + 0x70, a + 0x650 + static_cast<size_t>(k) * mtx::kAnmSize);
    }
    sprites::List bars;  // this tick's SpriteClass::BoxFSet calls
    void BoxFSet(int x, int y, int w, int h, int layer) override { bars.BoxFSet(x, y, w, h, layer, 0xff); }
    // PARITY: GLUE-ADAPTER the battle script's background change ("btlbg%d_%d.dat" into slot 12)
    void ReadBtlBgImage(int32_t bg, int32_t variant) override {
        if (!sys || !gc) return;
        if (const LoadedTexture *t = sys->Texture(*gc, "btlbg" + std::to_string(bg) + "_" + std::to_string(variant) + ".dat"))
            sys->bg_ = t;
        pal.Loaded(12);
    }
    // The colours a texture record of the battle (kTexBase + slot * kTexRec) is drawn with.
    render::TexColors TexColorsOf(uint64_t t, float alpha) const {
        return t < kTexBase || t >= kTexMgr ? render::TexColors{} : pal.At(static_cast<int32_t>((t - kTexBase) / kTexRec), alpha);
    }
    // PARITY: GLUE-ADAPTER the animators' addresses: the BattleClass image (BTLACT +0x650 / +0x740), btlanm_sp.dat,
    // the image-list heap, then Battle::mem (the sprite objects)
    uint8_t *AnmAt(uint64_t a, size_t n) {
        if (!bt) return nullptr;
        if (a >= bt->base && a - bt->base + n <= bt->b.size()) return bt->b.data() + (a - bt->base);
        if (bt->btlanm && a >= bt->btlanm_addr && a - bt->btlanm_addr + n <= bt->btlanm_size)
            return const_cast<uint8_t *>(bt->btlanm) + (a - bt->btlanm_addr);
        if (a >= kAnmHeapBase && a - kAnmHeapBase + n <= kAnmHeapSize) return anm_heap.data() + (a - kAnmHeapBase);
        return bt->Mem(a, n);
    }
    // PARITY: GLUE-ADAPTER mtx::Host over AnmAt; _MALLOC / _FREE in the heap (Milestone 115: _FREE did nothing, so the
    // monsters of a long battle lost their pictures after 512 model changes)
    struct AnmMem final : mtx::Host {
        LiveBtlHooks *h = nullptr;
        const uint8_t *Read(uint64_t a, size_t n) override { return h->AnmAt(a, n); }
        uint8_t *Write(uint64_t a, size_t n) override { return h->AnmAt(a, n); }
        uint64_t Malloc(int32_t n) override {
            const uint64_t size = (static_cast<uint64_t>(n < 1 ? 1 : n) + 15) & ~uint64_t{15};
            if (n < 0) return 0;
            uint64_t a = h->anm_heap_next;
            if (a + size > kAnmHeapBase + kAnmHeapSize) {
                const auto it = std::find_if(h->anm_freed.begin(), h->anm_freed.end(),
                                             [size](const auto &f) { return f.second == size; });
                if (it == h->anm_freed.end()) {
                    std::printf("battle: unhandled: the image lists' heap is full\n");
                    return 0;
                }
                a = it->first;
                h->anm_freed.erase(it);
            } else {
                h->anm_heap_next += size;
            }
            h->anm_sizes[a] = size;
            std::memset(h->anm_heap.data() + (a - kAnmHeapBase), 0, size);
            return a;
        }
        void Free(uint64_t a) override {
            const auto it = h->anm_sizes.find(a);
            if (it == h->anm_sizes.end()) return;
            h->anm_freed.emplace_back(a, it->second);
            h->anm_sizes.erase(it);
        }
    };
    AnmMem anm_mem = [this] {
        AnmMem m;
        m.h = this;
        return m;
    }();
    // PARITY: GLUE-ADAPTER MtxObjManager's list: the objects popped this battle (GetObjManager's free list, in pop
    // order; the pop sets +0x19)
    std::vector<uint8_t *> Objects() {
        std::vector<uint8_t *> out;
        for (uint64_t o = kObjBase; o < next_obj; o += kObjSize)
            if (uint8_t *p = P(o, mtx::kObjSize)) out.push_back(p);
        return out;
    }
    // PARITY: GLUE-ADAPTER MtxObjManager::Exec (VERIFIED mtx::ObjManagerExec) on the battle's objects
    void ObjManagerExec() override { mtx::ObjManagerExec(Objects()); }
    // Milestone 107: GetParticleManager() (GameClass::init: 0x200 records), the bursts of the dying monsters.
    mtx::ParticleManager particles = [] {
        mtx::ParticleManager m;
        m.rec.resize(0x200);
        mtx::InitParticleCtrlWork(m);
        return m;
    }();
    long particles_spawned = 0;
    std::vector<std::array<float, 2>> particle_prev = std::vector<std::array<float, 2>>(0x200);
    void ParticleManagerExec() override {
        for (size_t i = 0; i < particles.rec.size(); ++i)  // (the last tick's positions: the draw interpolates)
            particle_prev[i] = {particles.rec[i].F(0x24), particles.rec[i].F(0x3c)};
        mtx::ParticleManagerExec(particles);
    }
    // PARITY: GLUE-ADAPTER the verified spawns (game/mtx_particle.cpp) on the monster's object and its first picture
    bool SpawnParticles(int kind, uint8_t *a, int32_t step) override {
        const uint8_t *o = P(Get64(a + 0x648), mtx::kObjSize);
        const uint8_t *list = o ? P(Get64(o + 0x98), 8) : nullptr;
        const uint64_t tex = list ? Get64(list) : 0;
        const uint8_t *t = tex ? P(tex, kTexRec) : nullptr;
        if (!t) return false;
        const auto f = [o](size_t at) {
            float v;
            std::memcpy(&v, o + at, 4);
            return v;
        };
        const int32_t w = ability::S32(t + 0x38), h = ability::S32(t + 0x3c);
        if (kind == 2) {
            mtx::BossRow r;
            r.tex = tex, r.step = step;
            r.x = f(0x28), r.y = f(0x2c), r.w = f(0xb0), r.h = f(0xb4), r.v = f(0xac), r.shake = f(0xc4);
            mtx::SpawnBossParticles(particles, r, [this](int32_t n) { return Rand(n); });
        } else if (kind == 1) {
            mtx::SpawnSlashParticles(particles, tex, w, h, f(0x28), f(0x2c));
        } else {
            mtx::SpawnDeadParticles(particles, tex, w, h, f(0x28), f(0x2c));
        }
        ++particles_spawned;
        std::printf("battle: particles: burst %d (%dx%d) at (%.0f,%.0f)\n", kind, w, h, static_cast<double>(f(0x28)),
                    static_cast<double>(f(0x2c)));
        return true;
    }
    // PARITY: GLUE-ADAPTER MtxObjManager::IsObjMoving (VERIFIED mtx::ObjManagerIsMoving) on the battle's objects
    bool ObjMoving() override {
        std::vector<const uint8_t *> l;
        for (uint8_t *o : Objects()) l.push_back(o);
        return mtx::ObjManagerIsMoving(l);
    }
    // PARITY: GLUE-ADAPTER MtxAnmCtrl::Initialize (VERIFIED mtx::AnmInitialize) on the animator at `anim`
    void AnmInitialize(uint64_t anim) override {
        if (uint8_t *a = AnmAt(anim, mtx::kAnmSize)) mtx::AnmInitialize(a);
    }
    // PARITY: GLUE-ADAPTER MtxAnmCtrl::SetAnimeData(char *, int) (VERIFIED mtx::AnmSetAnimeData)
    void AnmSetAnimeData(uint64_t anim, uint64_t table, int32_t word) override {
        if (uint8_t *a = AnmAt(anim, mtx::kAnmSize)) mtx::AnmSetAnimeData(anm_mem, a, table, word);
    }
    // PARITY: GLUE-ADAPTER MtxAnmCtrl::SetImageList (VERIFIED mtx::AnmSetImageList)
    void AnmSetImageList(uint64_t anim, int32_t i, uint64_t tex) override {
        if (uint8_t *a = AnmAt(anim, mtx::kAnmSize)) mtx::AnmSetImageList(anm_mem, a, i, tex);
    }
    // PARITY: GLUE-ADAPTER MtxAnmCtrl::Release (VERIFIED mtx::AnmRelease) on BTLACT +0x650 / +0x740
    // PARITY: GLUE-ADAPTER MtxAnmCtrl::CopyAnimeData (VERIFIED mtx::AnmCopyAnimeData) between two mapped animators
    void AnmCopyAnimeData(uint64_t dst, uint64_t src) override {
        if (std::getenv("FFD_COPYANM_CANARY")) return;  // the emu_ticks draw-state canary (Milestone 96)
        uint8_t *d = AnmAt(dst, mtx::kAnmSize);
        const uint8_t *s = AnmAt(src, mtx::kAnmSize);
        if (d) mtx::AnmCopyAnimeData(anm_mem, d, s);
    }
    void AnmRelease(uint8_t *act, int which) override { mtx::AnmRelease(anm_mem, act + (which ? 0x740 : 0x650)); }
    // Milestone 96: the monster images by texture slot (SetBtlEnemyModel's ReadResourceImageForICP) and their Android
    // sizes (the logic box the replacement art is fitted into).
    std::array<std::pair<int, int>, kTexSlots> tex_logic{};
    // PARITY: GLUE-ADAPTER PaletteCtrlClass::ReadResourceImageForICP(name, slot): the monster image the renderer
    // draws for the slot (mon<image>_<pal>.dat, else mon<image>_0.dat: PARITY-TODO(the palette variants
    // PaletteCtrlClass builds; the port has no palette animation)) and its Android size (the header the original's
    // LoadTextureFromICPBuffer reads)
    void ReadResourceImageForICP(const std::string &name, int32_t slot) override {
        if (!sys || !gc || slot < 0 || slot >= kTexSlots) return;
        std::string n = name;
        if (!gc->assets().obb->Find(n)) {
            const size_t u = n.rfind('_');
            if (u != std::string::npos) n = n.substr(0, u) + "_0.dat";
        }
        chara_tex[static_cast<size_t>(slot)] = sys->Texture(*gc, n);
        pal.Loaded(slot);
        int w = 0, hh = 0;
        BattleSystem::AndroidImageSize(*gc, n, &w, &hh);
        tex_logic[static_cast<size_t>(slot)] = {w, hh};
    }
    // PARITY: GLUE-ADAPTER GameClass::LoadCharaImage(slot, image, pal, false): the file's name is the VERIFIED CharaImageFile's
    // (the i-mode walking sheet when that art is on); true when the texture loaded
    bool LoadCharaImage(int32_t slot, int32_t image, int32_t pal) override {
        if (!sys || !gc || slot < 0 || slot >= kTexSlots) return false;
        // (T150: a main character in the other group's job: the all-jobs recolour under the port's own name, with the i-mode art)
        const std::string aj = AllJobsName(gc->assets(), image, pal, false);
        const LoadedTexture *t = sys->Texture(*gc, aj.empty() ? CharaFile(gc->assets(), image, pal) : aj);
        if (looks::LogOn() && bt)  // (T66, FFD_LOOK_LOG: the member whose model this is -- SetBtlPlayerModel's actor: +4 + 0xe = slot, +0x10 the member)
            for (int k = 0; k < btl::kActors; ++k) {
                const uint8_t *a = bt->Act(k);
                const auto i32 = [a](size_t o) { int32_t v; std::memcpy(&v, a + o, 4); return v; };
                if (i32(0x14) == 0 && i32(4) + 0xe == slot) looks::Log("battle", i32(0x10), {image, pal}, t ? t->source : std::string());
            }
        chara_tex[static_cast<size_t>(slot)] = t;
        tex_logic[static_cast<size_t>(slot)] = {0, 0};
        this->pal.Loaded(slot);
        return t != nullptr;
    }

    // ---- Milestone 93: the effect player live (game/mtx_efc.cpp, VERIFIED in emu_efc). Effects now last their
    // data's frame count: MtxEfcManager::Exec runs once per BattleMain tick, IsBtlWait's flag 8 waits on IsPlaying
    // and DamageActionExec's frame wait takes the damage / miss / stun effects' lengths, as in the original.
    std::vector<uint8_t> efc_store = std::vector<uint8_t>(kEfcStoreSize, 0);
    std::vector<uint8_t> efc_heap = std::vector<uint8_t>(kEfcHeapSize, 0);
    std::map<uint64_t, uint64_t> efc_free{{kEfcHeapBase, kEfcHeapSize}}, efc_used;  // address -> size
    const std::vector<uint8_t> *efc_pack = nullptr;
    // PARITY: GLUE-ADAPTER BattleClass image address of a BTLACT the hooks receive as a pointer
    uint64_t ActAddr(const uint8_t *a) const {
        return bt ? bt->base + static_cast<uint64_t>(a - bt->b.data()) : 0;
    }
    // PARITY: GLUE-ADAPTER the effects' addresses: the pools / managers, their heap, btlefc_sp.dat, the item records,
    // then the animators' (the BattleClass image, btlanm_sp.dat, the sprite objects)
    uint8_t *EfcAt(uint64_t a, size_t n) {
        if (a >= kEfcBase && a - kEfcBase + n <= kEfcStoreSize) return efc_store.data() + (a - kEfcBase);
        if (a >= kEfcHeapBase && a - kEfcHeapBase + n <= kEfcHeapSize) return efc_heap.data() + (a - kEfcHeapBase);
        if (efc_pack && a >= kEfcPackBase && a - kEfcPackBase + n <= efc_pack->size())
            return const_cast<uint8_t *>(efc_pack->data()) + (a - kEfcPackBase);
        if (g && g->t && a >= kEfcItemBase && a - kEfcItemBase + n <= g->t->items.size())
            return const_cast<uint8_t *>(g->t->items.data()) + (a - kEfcItemBase);
        if (g && g->t && a >= kEfcMgcBase && a - kEfcMgcBase + n <= g->t->magic.size())
            return const_cast<uint8_t *>(g->t->magic.data()) + (a - kEfcMgcBase);
        return AnmAt(a, n);
    }
    // PARITY: GLUE-ADAPTER mtx::BtlEfcHost over EfcAt; _MALLOC a zeroing first-fit heap (_FREE returns the block);
    // the outside calls that load effect images answer "none" (PARITY-TODO(ReadPackBufferImage @ 0x3888c4,
    // ReadWeaponImage, the texture references: the effects' pictures, drawn in a later milestone))
    struct EfcMem final : mtx::BtlEfcHost {
        LiveBtlHooks *h = nullptr;
        const uint8_t *Read(uint64_t a, size_t n) override { return h->EfcAt(a, n); }
        uint8_t *Write(uint64_t a, size_t n) override { return h->EfcAt(a, n); }
        uint64_t Malloc(int32_t n) override {
            const uint64_t size = (static_cast<uint64_t>(n < 1 ? 1 : n) + 15) & ~uint64_t{15};
            if (n < 0) return 0;
            for (auto it = h->efc_free.begin(); it != h->efc_free.end(); ++it) {
                if (it->second < size) continue;
                const uint64_t a = it->first, rest = it->second - size;
                h->efc_free.erase(it);
                if (rest) h->efc_free[a + size] = rest;
                h->efc_used[a] = size;
                std::memset(h->efc_heap.data() + (a - kEfcHeapBase), 0, size);
                return a;
            }
            return 0;
        }
        void Free(uint64_t p) override {
            auto u = h->efc_used.find(p);
            if (u == h->efc_used.end()) return;
            uint64_t a = p, n = u->second;
            h->efc_used.erase(u);
            auto nx = h->efc_free.find(a + n);
            if (nx != h->efc_free.end()) {
                n += nx->second;
                h->efc_free.erase(nx);
            }
            auto pv = h->efc_free.lower_bound(a);
            if (pv != h->efc_free.begin()) {
                --pv;
                if (pv->first + pv->second == a) {
                    pv->second += n;
                    return;
                }
            }
            h->efc_free[a] = n;
        }
        uint64_t EfcManager() override { return kEfcMgr; }
        uint64_t AnmManager() override { return kEfcAnmMgr; }
        uint64_t EfcPack() override { return kEfcPackBase; }
        uint64_t AnmPack() override { return h->bt ? h->bt->btlanm_addr : 0; }
        uint64_t GetTexture(int32_t slot) override { return h->GetTexture(slot); }
        uint64_t ItemData(int32_t id) override {
            return id >= 0 && h->g && h->g->t && (static_cast<size_t>(id) + 1) * 0x60 <= h->g->t->items.size()
                       ? kEfcItemBase + static_cast<uint64_t>(id) * 0x60
                       : 0;
        }
        int32_t Language() override { return h->bt ? h->bt->language : 1; }
        int32_t ActivePartyCount() override { return 5; }  // g_ActivePartyCount @ 0x4649fc (data: 5)
        uint8_t B8(uint32_t off) override { return h->bt ? h->bt->b[off] : 0; }
        int32_t B32(uint32_t off) override {
            int32_t v = 0;
            if (h->bt) std::memcpy(&v, h->bt->b.data() + off, 4);
            return v;
        }
        uint64_t B64(uint32_t off) override {
            uint64_t v = 0;
            if (h->bt) std::memcpy(&v, h->bt->b.data() + off, 8);
            return v;
        }
        // PARITY: GLUE-ADAPTER PaletteCtrlClass::ReadResourceImageForICP("mon%d_%d.dat" (m, 0), slot) from the effect
        // code: the same monster-image load as SetBtlEnemyModel's (Milestone 96)
        void ReadResourceImageForICP(int32_t monster, int32_t slot) override {
            h->ReadResourceImageForICP("mon" + std::to_string(monster) + "_0.dat", slot);
        }
        uint64_t ObjManager() override { return kEfcObjMgr; }
        uint64_t ParticleManager() override { return kEfcParMgr; }
        // GameClass::GetMgcData @ 0x3e27c8: [GameClass+0x343c0] + id * 0x58 (no bounds check; outside the table the
        // record reads as 0 here)
        uint64_t MgcData(int32_t id) override {
            return kEfcMgcBase + static_cast<uint64_t>(static_cast<int64_t>(id) * 0x58);
        }
        // Milestone 97: the effect images. The texture manager's reference work and BattleClass::ReadPackBufferImage
        // / ReadWeaponImage run the VERIFIED ports on the battle's MtxTexture records (kTexBase / kTexMgr).
        // PARITY: GLUE-ADAPTER GetTextureManager()
        uint64_t TextureManager() override { return kTexMgr; }
        // PARITY: GLUE-ADAPTER MtxTexture::Release: the slot's loaded image dropped (the renderer's texture cache keeps it)
        void TexRelease(uint64_t t) override {
            if (t < kTexBase || t >= kTexMgr) return;
            const size_t slot = static_cast<size_t>((t - kTexBase) / kTexRec);
            h->chara_tex[slot] = nullptr;
            h->pal.TexRelease(static_cast<int32_t>(slot));
            h->tex_logic[slot] = {0, 0};
        }
        // PARITY: GLUE-ADAPTER PaletteCtrlClass::ReadResourceImageForICP(name, slot): the effect image for the renderer
        void ReadResourceImage(const char *name, int32_t slot) override { h->ReadResourceImageForICP(name, slot); }
        // PARITY: GLUE-ADAPTER BattleClass::ReadPackBufferImage (VERIFIED mtx::BtlReadPackBufferImage)
        int32_t ReadPackBufferImage(int32_t a, int32_t b, int32_t c) override {
            return mtx::BtlReadPackBufferImage(*this, a, b, c);
        }
        // PARITY: GLUE-ADAPTER BattleClass::ReadWeaponImage (VERIFIED mtx::BtlReadWeaponImage)
        int32_t ReadWeaponImage(int32_t a, int32_t b) override { return mtx::BtlReadWeaponImage(*this, a, b); }
        // PARITY: GLUE-ADAPTER GameClass::LoadCharaImage(slot, image, 0, false) from the effect code (a person's picture)
        void LoadCharaImage(int32_t slot, int32_t image) override { h->LoadCharaImage(slot, image, 0); }
        // PARITY: GLUE-ADAPTER BattleClass::IsWeaponAnimeSetOK (VERIFIED btl::IsWeaponAnimeSetOK) on boot_data's table
        bool IsWeaponAnimeSetOK(int32_t a, int32_t b) override {
            return h->sys && btl::IsWeaponAnimeSetOK(h->sys->weapon_fx_.data(), h->sys->weapon_fx_.size(), a, b);
        }
        // PARITY: GLUE-ADAPTER MtxTextureManager::GetReferenceWork / AllocReferenceWork (VERIFIED) on the battle's manager
        uint64_t TexRefGet(int32_t id) override { return mtx::TexMgrGetRef(*this, kTexMgr, id); }
        uint64_t TexRefAlloc(int32_t id) override { return mtx::TexMgrAllocRef(*this, kTexMgr, id); }
        // PARITY: GLUE-ADAPTER MtxTextureManager::FreeReferenceWork (VERIFIED) from MtxEfcCtrl::Finalize
        void FreeReferenceWork(uint64_t mgr, uint64_t tex) override { mtx::TexMgrFreeRef(*this, mgr, tex); }
        // PARITY: GLUE-ADAPTER MtxTextureManager::InitReferenceWork(n, m) (VERIFIED) from InitEffectWork
        void InitReferenceWork(int32_t n, int32_t m) override { mtx::TexMgrInitRef(*this, kTexMgr, n, m); }
        // Milestone 106: the hit targets' fade (PlayTargetMagicEffect / SetTargetPalRotate).
        void CreatePaletteFade(int32_t id, int32_t a, int32_t colour, int32_t level) override {
            h->Pal([&](btl::PalCtx &p) { pal::CreatePaletteFade(p.h, id, a, colour, level); });
        }
        void SetPaletteEvent(int32_t id, int32_t mode, int32_t colour, int32_t level, int32_t len, bool back,
                             int32_t delay) override {
            h->Pal([&](btl::PalCtx &p) { pal::SetPaletteEvent(p.c, id, mode, colour, level, len, back, delay); });
        }
    };
    EfcMem efc_mem = [this] {
        EfcMem m;
        m.h = this;
        return m;
    }();
    // ---- Milestone 97: the sprite manager (MtxSpriteManager, VERIFIED in emu_efc) on its own node pool.
    std::vector<uint8_t> spr_store = std::vector<uint8_t>(0x20 + static_cast<size_t>(kSprNodes) * mtx::kSprNodeSize, 0);
    // PARITY: GLUE-ADAPTER GetObjManager()'s list as MtxObjectAllocater<MtxObjCtrl>::Pop leaves it: the battle's
    // objects in pop order (none is released before the battle ends), +8 next / +0x10 prev, the manager's head / tail
    void RelinkObjects() {
        uint8_t *mg = EfcAt(kEfcObjMgr, 0x18);
        if (!mg) return;
        uint64_t prev = 0;
        for (uint64_t o = kObjBase; o < next_obj; o += kObjSize) {
            uint8_t *p = P(o, mtx::kObjSize);
            if (!p) continue;
            if (prev) Put64(P(prev, mtx::kObjSize) + 8, o);
            else Put64(mg, o);
            Put64(p + 8, 0);
            Put64(p + 0x10, prev);
            prev = o;
        }
        if (!prev) Put64(mg, 0);
        Put64(mg + 8, prev);
    }
    // PARITY: GLUE-ADAPTER the sprite manager's image (kSprBase: +0x18 the node count, +0x20 the node array)
    uint8_t *SprAt(uint64_t a, size_t n) {
        if (a >= kSprBase && a - kSprBase + n <= spr_store.size()) return spr_store.data() + (a - kSprBase);
        return EfcAt(a, n);
    }
    // PARITY: GLUE-ADAPTER mtx::Host over SprAt (the sprite pass: the nodes, then the effects' / objects' memory)
    struct SprMem final : mtx::EfcHost {
        LiveBtlHooks *h = nullptr;
        const uint8_t *Read(uint64_t a, size_t n) override { return h->SprAt(a, n); }
        uint8_t *Write(uint64_t a, size_t n) override { return h->SprAt(a, n); }
        uint64_t Malloc(int32_t n) override { return h->efc_mem.Malloc(n); }
        void Free(uint64_t p) override { h->efc_mem.Free(p); }
    };
    SprMem spr_mem = [this] {
        SprMem m;
        m.h = this;
        ability::W32Le(spr_store.data() + 0x18, static_cast<uint32_t>(kSprNodes));
        Put64(spr_store.data() + 0x20, kSprBase + 0x20);
        return m;
    }();
    // The pixel frames re-run the draw on the state of the last tick: MtxEfcData::Draw writes state (a sub-effect's
    // time and view parameters, an anime layer's animator), which the original applies once per logic step (the
    // per-tick pass, StepDraw). A pixel frame saves and restores what the draw can write.
    // PARITY: ENHANCEMENT render-frame snapshot (the per-tick pass applies the original's writes)
    struct EfcSnap {
        std::vector<uint8_t> store;
        std::vector<std::pair<uint64_t, std::vector<uint8_t>>> blocks;
    };
    EfcSnap Snap() const {
        EfcSnap s;
        s.store = efc_store;
        for (const auto &u : efc_used) {
            const uint8_t *p = efc_heap.data() + (u.first - kEfcHeapBase);
            s.blocks.emplace_back(u.first, std::vector<uint8_t>(p, p + u.second));
        }
        return s;
    }
    void Restore(const EfcSnap &s) {
        efc_store = s.store;
        for (const auto &b : s.blocks) std::memcpy(efc_heap.data() + (b.first - kEfcHeapBase), b.second.data(), b.second.size());
    }
    // PARITY: GLUE-ADAPTER BattleDraw's sprite-manager calls (VERIFIED mtx::Spr*) on the battle's sprite manager
    void SprReset() { mtx::SprReset(spr_mem, kSprBase); }
    void SprAnimeManager() { mtx::SprSetManager(spr_mem, kSprBase, 2, kEfcAnmMgr); }
    void SprObjctManager() {
        RelinkObjects();
        mtx::SprSetManager(spr_mem, kSprBase, 3, kEfcObjMgr);
    }
    void SprEffect(uint64_t e, int32_t layer) { mtx::SprSetNode(spr_mem, kSprBase, 4, e, layer); }
    void SprSortList() { mtx::SprSort(spr_mem, kSprBase); }
    uint64_t EfcListHead() {
        const uint8_t *p = EfcAt(kEfcMgr, 8);
        return p ? Get64(p) : 0;
    }
    // B6 (Milestone 99): the effects drawn between two ticks (effect_view.h).
    EfcLerp efc_lerp{[this](uint64_t a, size_t n) { return EfcAt(a, n); }, kEfcMgr};
    void CaptureEfcPrev() { efc_lerp.Capture(); }
    void LerpEffects(float alpha) { efc_lerp.Apply(alpha); }
    // PARITY: GLUE-ADAPTER GameClass::init's MtxObjectAllocater<MtxEfcCtrl / MtxAnmCtrl>::Create for this battle's
    // store (each element +0 = 0, +0x18 / +0x19 = 1, Initialize, pushed on the free list; the managers' +0x18 count
    // and +0x20 array) and a fresh heap; BattleSceneInit's InitEffectWork (VERIFIED) then resets the pools.
    void ResetEffects() {
        std::fill(efc_store.begin(), efc_store.end(), uint8_t{0});
        efc_free = {{kEfcHeapBase, kEfcHeapSize}};
        efc_used.clear();
        const auto pool = [&](uint64_t mgr, uint64_t base, int n, uint64_t stride, bool efc) {
            for (int i = 0; i < n; ++i) {
                uint8_t *p = EfcAt(base + stride * static_cast<uint64_t>(i), stride);
                p[0] = 0;
                p[0x18] = 1;
                p[0x19] = 1;
                if (efc)
                    mtx::EfcInitialize(p);
                else
                    mtx::AnmInitialize(p);
            }
            for (int i = 0; i < n; ++i) {
                const uint64_t x = base + stride * static_cast<uint64_t>(i);
                uint8_t *p = EfcAt(x, stride);
                std::memcpy(p + 8, EfcAt(mgr + 0x10, 8), 8);
                std::memset(p + 0x10, 0, 8);
                std::memcpy(EfcAt(mgr + 0x10, 8), &x, 8);
            }
        };
        pool(kEfcMgr, kEfcBase, kEfcPool, 0x168, true);
        pool(kEfcAnmMgr, kEfcAnmBase, kEfcAnmPool, 0xf0, false);
        const auto counts = [&](uint64_t mgr, int32_t n, uint64_t arr) {
            std::memcpy(EfcAt(mgr + 0x18, 4), &n, 4);
            std::memcpy(EfcAt(mgr + 0x20, 8), &arr, 8);
        };
        counts(kEfcMgr, kEfcPool, kEfcBase);
        counts(kEfcAnmMgr, kEfcAnmPool, kEfcAnmBase);
        counts(kEfcObjMgr, 0, 0);
        counts(kEfcParMgr, 0, 0);
    }
    // PARITY: GLUE-ADAPTER BattleClass::InitEffectWork (VERIFIED mtx::BtlInitEffectWork) from BattleSceneInit
    void InitEffectWork(int n) override { mtx::BtlInitEffectWork(efc_mem, n); }
    // PARITY: GLUE-ADAPTER BattleClass::ReleaseEffectWork (VERIFIED mtx::BtlReleaseEffectWork) from BattleSceneEnd
    void ReleaseEffectWork() override { mtx::BtlReleaseEffectWork(efc_mem); }
    // PARITY: GLUE-ADAPTER GameClass+0x1c (the MainFunc count GameClass::run takes next tick: BattleMain's 2)
    int32_t word_1c = 1;
    void SetGameWord1c(int32_t v) override { word_1c = v; }
    // PARITY: GLUE-ADAPTER MtxEfcManager::IsPlaying (VERIFIED) on the battle's effects
    bool EfcPlaying() override { return mtx::EfcManagerIsPlaying(efc_mem, kEfcMgr); }
    // PARITY: GLUE-ADAPTER MtxEfcManager::IsNotCheckPlaying (VERIFIED)
    bool EfcNotCheckPlaying() override { return mtx::EfcManagerIsNotCheckPlaying(efc_mem, kEfcMgr); }
    // PARITY: GLUE-ADAPTER MtxEfcManager::Exec (VERIFIED) with BattleMain's event record (copied through kEfcEv)
    void EfcManagerExec(uint8_t *ev) override {
        uint8_t *e = EfcAt(kEfcEv, mtx::kEfcEventSize);
        std::memcpy(e, ev, mtx::kEfcEventSize);
        mtx::EfcManagerExec(efc_mem, kEfcMgr, kEfcEv);
        // PARITY: ENHANCEMENT test canary (Milestone 95): FFD_EFC_STEP_CANARY=1 steps the effects twice a tick; the
        // emulator tick replay (tools/parity/emu_ticks.py) must reject it.
        static const bool canary = std::getenv("FFD_EFC_STEP_CANARY") != nullptr;
        if (canary) mtx::EfcManagerExec(efc_mem, kEfcMgr, kEfcEv);
        std::memcpy(ev, e, mtx::kEfcEventSize);
    }
    // PARITY: GLUE-ADAPTER GameClass::LearnMagic (VERIFIED btl::LearnMagicIdx) from ChrActionStart's fusion: on the battle's
    // roster images and the live MEMBER_STATUS records (the learned bit outlives the battle)
    void LearnMagic(int32_t member, int32_t magic) override {
        if (!sys) return;
        if (sys->btl_g_) btl::LearnMagicIdx(*sys->btl_g_, member, magic);
        if (sys->live_g_) btl::LearnMagicIdx(*sys->live_g_, member, magic);
    }
    // PARITY: GLUE-ADAPTER GameClass::SetMemberEquipStatus (VERIFIED ability::SetMemberEquipStatus) on the battle's roster image
    void SetMemberEquipStatus(uint64_t ptr) override {
        if (!sys || !sys->btl_g_ || ptr < kRosterBase || (ptr - kRosterBase) % ability::kMemberSize) return;
        const uint64_t k = (ptr - kRosterBase) / ability::kMemberSize;
        if (k < static_cast<uint64_t>(ability::kRosterSize))
            ability::SetMemberEquipStatus(*sys->btl_g_, sys->btl_g_->roster[static_cast<size_t>(k)]);
    }
    // PARITY: GLUE-ADAPTER BattleClass::CheckInvokeFusion (VERIFIED btl::CheckInvokeFusion, Milestone 95) from ChrActionStart
    int32_t CheckInvokeFusion(uint8_t *a, int kind, int32_t id) override {
        return bt ? btl::CheckInvokeFusion(*bt, a, kind, id) : -1;
    }
    // PARITY: GLUE-ADAPTER MtxEfcCtrl::Exec (VERIFIED) on BattleClass +0x28 / +0x30
    void EfcCtrlExec(int which) override {
        if (!bt) return;
        uint64_t e = 0;
        std::memcpy(&e, bt->b.data() + (which ? 0x30 : 0x28), 8);
        if (e && EfcAt(e, mtx::kEfcSize)) mtx::EfcExec(efc_mem, e);
    }
    // PARITY: GLUE-ADAPTER MtxAnmManager::Exec (VERIFIED mtx::AnmManagerExec) on the effects' animator list
    void AnmManagerExec() override {
        std::vector<uint8_t *> l;
        uint64_t a = 0;
        std::memcpy(&a, EfcAt(kEfcAnmMgr, 8), 8);
        for (int n = 0; a && n < kEfcAnmPool; ++n) {
            uint8_t *p = EfcAt(a, mtx::kAnmSize);
            if (!p) break;
            l.push_back(p);
            std::memcpy(&a, p + 8, 8);
        }
        mtx::AnmManagerExec(l);
    }
    // PARITY: GLUE-ADAPTER DamageActionExec's stores on the returned effect (+0x3c |= 1, not checked by IsPlaying)
    // and its +0x50 length read (-1 for none)
    int EfcLength(uint64_t e) {
        uint8_t *p = e ? EfcAt(e, mtx::kEfcSize) : nullptr;
        if (!p) return -1;
        p[0x3c] |= 1;
        int32_t n;
        std::memcpy(&n, p + 0x50, 4);
        return n;
    }
    // PARITY: GLUE-ADAPTER BattleClass::PlayDamageEfc / PlayMissEfc / PlayStanEfc (VERIFIED) for DamageActionExec
    int PlayDamageEfc(int k, bool first, int32_t delay) override {
        if (!bt) return -1;
        const uint64_t e = mtx::BtlPlayDamageEfc(efc_mem, bt->ActPtr(k), first);
        if (!first) EfcWaits(e, delay);  // (0x38f4d0: the MP number waits behind the HP number)
        return EfcLength(e);
    }
    // The effect starts `delay` frames later: +0x34 = -delay.
    void EfcWaits(uint64_t e, int32_t delay) {
        const float t = static_cast<float>(-static_cast<int64_t>(delay));
        if (uint8_t *p = e ? EfcAt(e, mtx::kEfcSize) : nullptr) std::memcpy(p + 0x34, &t, 4);
    }
    int PlayMissEfc(int k) override { return bt ? EfcLength(mtx::BtlPlayMissEfc(efc_mem, bt->ActPtr(k))) : -1; }
    int PlayStanEfc(int k, int32_t delay) override {
        if (!bt) return -1;
        const uint64_t e = mtx::BtlPlayStanEfc(efc_mem, bt->ActPtr(k));
        EfcWaits(e, delay);  // (0x38f3b0: the stun waits behind the damage numbers)
        return EfcLength(e);
    }
    // PARITY: GLUE-ADAPTER BattleClass::PlayAttackMotion (VERIFIED)
    void PlayAttackMotion(uint8_t *a) override { mtx::BtlPlayAttackMotion(efc_mem, ActAddr(a)); }
    // PARITY: GLUE-ADAPTER SetChrWaitAnim's EffectPlay(+0x190, +0x194, obj, null, +0x198, 7, +0x17c) (VERIFIED) and its stores
    // on the effect (+0x2c = 1 with +0x83c, +0x18 = 0 kept, +0x1c = 1 held) @ 0x38a1a0..0x38a1d8
    uint64_t PlayWaitEfc(uint8_t *a, int32_t t, int32_t id, int32_t v, int32_t item) override {
        uint64_t obj = 0;
        std::memcpy(&obj, a + 0x648, 8);
        const uint64_t e = mtx::BtlEffectPlay(efc_mem, t, id, obj, 0, v, 7, item);
        if (uint8_t *p = e ? EfcAt(e, mtx::kEfcSize) : nullptr) {
            if (a[0x83c]) {
                const int32_t one = 1;
                std::memcpy(p + 0x2c, &one, 4);
            }
            p[0x18] = 0;
            p[0x1c] = 1;
        }
        return e;
    }
    // PARITY: GLUE-ADAPTER SetChrWaitAnim's inlined release @ 0x38a0e8..0x38a12c (the manager's unlink, MtxEfcCtrl::
    // Finalize / Initialize (VERIFIED), the free-list push; no +0x18 test)
    void EfcRelease(uint64_t e) override {
        static const bool canary = std::getenv("FFD_EFC_RELEASE_CANARY") != nullptr;  // (the sweep's canary: wait effects stay)
        if (canary) return;
        uint8_t *p = EfcAt(e, mtx::kEfcSize);
        if (!p) return;
        p[0x18] = 1;  // (BtlFreeEfcCtrl's body without its +0x18 test)
        mtx::BtlFreeEfcCtrl(efc_mem, e);
    }
    // PARITY: GLUE-ADAPTER EneActionBossDead's EffectPlay(6, 0x30, obj, obj, -1, 7, +0x17c) (VERIFIED) and +0x2c with +0x83c
    uint64_t PlayBossDeadEfc(uint8_t *a) override {
        uint64_t obj = 0;
        std::memcpy(&obj, a + 0x648, 8);
        int32_t item;
        std::memcpy(&item, a + 0x17c, 4);
        const uint64_t e = mtx::BtlEffectPlay(efc_mem, 6, 0x30, obj, obj, -1, 7, item);
        if (uint8_t *p = e && a[0x83c] ? EfcAt(e, mtx::kEfcSize) : nullptr) {
            const int32_t one = 1;
            std::memcpy(p + 0x2c, &one, 4);
        }
        return e;
    }
    // ---- Milestone 94: the spell / item / ability effect starters live (VERIFIED in emu_efc), so those actions wait
    // out their effects' real lengths as the original does.
    // PARITY: GLUE-ADAPTER BattleClass::PlayMagicStartEffect (VERIFIED) for ChrActionMagic
    void PlayMagicStartEffect(uint8_t *a, int32_t k) override { mtx::BtlPlayMagicStartEffect(efc_mem, ActAddr(a), k); }
    // PARITY: GLUE-ADAPTER BattleClass::PlayTargetMagicEffect (VERIFIED) on GetMgcData(magic) for ChrActionPlayMagicEffect /
    // ActionMyExprosion
    void PlayTargetMagicEffect(int32_t magic, uint8_t *a, bool flag) override {
        mtx::BtlPlayTargetMagicEffect(efc_mem, efc_mem.MgcData(magic), ActAddr(a), flag);
    }
    // PARITY: GLUE-ADAPTER BattleClass::PlayActionEffect (VERIFIED)
    void PlayActionEffect(int id, uint8_t *a, uint8_t *o, int layer) override {
        mtx::BtlPlayActionEffect(efc_mem, id, a ? ActAddr(a) : 0, o ? ActAddr(o) : 0, layer);
    }
    // PARITY: GLUE-ADAPTER DamageActionExec's hurt effect @ 0x38f294..0x38f36c = PlayActionEffect(side != 0, act, 0, 7)
    // (VERIFIED: the same instructions as PlayActionEffect's no-other path)
    void PlayHurtEfc(int k) override {
        if (!bt) return;
        mtx::BtlPlayActionEffect(efc_mem, ability::S32(bt->Act(k) + 0x14) != 0 ? 1 : 0, bt->ActPtr(k), 0, 7);
    }
    // PARITY: GLUE-ADAPTER ChrActionStart's fusion flash @ 0x3a5124..0x3a5218 = PlayActionEffect(6, act, 0, 7) (VERIFIED)
    void PlayFusionEfc(uint8_t *a) override { mtx::BtlPlayActionEffect(efc_mem, 6, ActAddr(a), 0, 7); }
    // PARITY: GLUE-ADAPTER SetMagicTarget's reflect-all mark @ 0x3a428c..0x3a42d4 = PlayActionEffect(0x19, act, 0, 7) (VERIFIED)
    void PlayTargetEfc(uint8_t *a) override { mtx::BtlPlayActionEffect(efc_mem, 0x19, ActAddr(a), 0, 7); }
    // PARITY: GLUE-ADAPTER the effect's +0x34 frame (EneActionBossDead step 1)
    float EfcFrame(uint64_t e) override {
        float f = 0;
        if (const uint8_t *p = EfcAt(e, mtx::kEfcSize)) std::memcpy(&f, p + 0x34, 4);
        return f;
    }
    int next_ring = 0;

    uint8_t *P(uint64_t a, size_t n) const { return bt ? bt->Mem(a, n) : nullptr; }
    uint64_t Ptr(size_t off) const { return bt ? Get64(bt->b.data() + off) : 0; }
    uint64_t StoreWin(int k) const { return Ptr(0x6e50) + static_cast<uint64_t>(k) * 0x120; }
    uint64_t StoreWidget(int k) const { return Ptr(0x6e70) + static_cast<uint64_t>(k) * 0x50; }
    // [[+0x6e40] +0xb0][i]: the command item list's button i (0 page, 1 auto, 2 pause, 3 run).
    uint8_t *CommandItem(int i) const {
        const uint8_t *M = P(Ptr(0x6e40), 0xb8);
        const uint8_t *arr = M ? P(Get64(M + 0xb0) + 8 * static_cast<uint64_t>(i), 8) : nullptr;
        return arr ? P(Get64(arr), 0xc0) : nullptr;
    }
    // GameClass::KeyTrigger: 1 the pause key (Start), 0x400000 a page's cancel (Cancel), 0x82 the
    // pass-turn key (R).
    bool KeyTrigger(int key) override {
        if (key == 1) return start;
        if (key == 0x400000) return cancel;
        if (key == 0x82) return pass;
        return false;
    }
    // GetTouchInfo: +0x10 a tap (Confirm; Start too while paused, +0x6de8 = 5), +0x14 the one / all
    // toggle; no touch positions or drags. KeyRepeat(0x100000): Confirm held (IsBtlWait's messages).
    uint8_t TouchByte(int off) override {
        if (off == 0x10) return confirm || (bt && ability::S32(bt->b.data() + 0x6de8) == 5 && start) ? 1 : 0;
        if (off == 0x14) return touch14 ? 1 : 0;
        return 0;
    }
    bool KeyRepeat(int key) override { return key == 0x100000 && confirm_repeat; }
    void ClearTouchByte(int off) override {
        if (off == 0x14) touch14 = false;
    }
    // The trace's Z lines (Milestone 115): every sound the battle orders (0 BGM, 1 SE, 2 SE2, 3 Stop), compared with the original's.
    void Snd(int what, int id) {
        if (trace) std::fprintf(trace, "Z %d %d,%d\n", trace_n, what, id);
    }
    void ReserveSE(int se) override {
        Snd(1, se);
        if (gc) gc->PlaySe(se);
    }
    // [BattleClass+8]: system_message.dat section 3 (GameClass::LoadMessageData stores that table's
    // char *[] at GameClass+0x44d88 = BattleClass+8), the line as stored.
    std::string BattleText(int32_t idx) override {
        return gc ? std::string(gc->assets().messages.Get(3, idx, gc->assets().language)) : std::string();
    }
    // BattleScriptExec ops 12 / 15: GameClass::StrParseMessageOneLine (VERIFIED, game/text_parse.cpp) on
    // [BattleClass+8][idx]; the tags read the field's variables / names and BSC_GetValue on this battle.
    std::string ScriptMessage(int32_t idx) override {
        LiveTextHost th = sys ? sys->TextHost(gc, bt) : LiveTextHost{};
        std::string s = text::StrParseMessageOneLine(th, BattleText(idx));
        // (Milestone 163, T33 (c): the scripted dialogue in the log, one line; a log line only)
        std::string one = s;
        for (char &c : one)
            if (c == '\n') c = '|';
        std::printf("battle: script message %d: %s\n", idx, one.c_str());
        ++g_t122_messages;
        return s;
    }
    // PARITY: GLUE-ADAPTER GameClass::GetSystemMessage (VERIFIED text::GetSystemMessage: the tags filled in) on the same sources
    std::string SystemMessage(int id) override {
        static const bool raw = std::getenv("FFD_TEXT_CANARY") != nullptr;  // canary: the stored text, as before Milestone 128
        LiveTextHost th = sys ? sys->TextHost(gc, bt) : LiveTextHost{};
        return raw ? MenuText(id) : text::GetSystemMessage(th, MenuText(id));
    }
    // GameClass::CalcStrLineCount / CreateStrParseMessage (VERIFIED, font_wrap.cpp) with StartBottomMessage's
    // max width -1: the words split at '\n' only, by the font language's CalcWordEnd rules.
    // PARITY: GLUE-ADAPTER the MtxFont the bottom messages are measured with
    struct MsgFont : font::Font {
        int32_t width = 8;  // the glyph widths reach only DrawStringR's width output, unused here
        const int32_t *Glyph(int32_t) override { return &width; }
    };
    // GameClass::SetLanguageType @ 0x3d6758: GameClass+0xc (the text language) 0 / 1 / 2 / 3 / 4 / 5 comes
    // from the locale 0 / 1 / 2 / 6 / 7 / 8, the value MtxFont::SetLanguageType stores at +0xa0.
    int32_t FontLanguage() const {
        static constexpr int32_t kFont[6] = {0, 1, 2, 6, 7, 8};
        const int lang = gc ? static_cast<int>(gc->assets().language) : 1;
        return lang >= 0 && lang < 6 ? kFont[lang] : 1;
    }
    std::vector<std::string> Lines(const std::string &t) const {
        MsgFont f;
        f.language = FontLanguage();
        std::string padded = t;
        padded.append(16, '\0');  // a truncated UTF-8 sequence reads past the NUL (as the original)
        std::vector<std::string> out;
        font::CreateStrParseMessage(f, padded.c_str(), -1, &out);
        return out;
    }
    int32_t StrLineCount(const std::string &line) override {
        MsgFont f;
        f.language = FontLanguage();
        std::string padded = line;
        padded.append(16, '\0');
        return font::CalcStrLineCount(f, padded.c_str(), -1);
    }
    uint64_t Malloc(int32_t n) override { return n >= 0 && static_cast<size_t>(n) <= kMsgList ? kMsgBase : 0; }
    void CreateStrParseMessage(const std::string &line, uint64_t list) override {
        if (list != kMsgBase) return;
        size_t at = kMsgList;
        const std::vector<std::string> ls = Lines(line);
        for (size_t j = 0; j < ls.size() && 8 * j + 8 <= kMsgList; ++j) {
            const size_t n = std::min(ls[j].size(), kMsgSize - at - 1);
            std::memcpy(&msg_store[at], ls[j].data(), n);
            msg_store[at + n] = 0;
            Put64(&msg_store[8 * j], kMsgBase + at);
            at += n + 1;
            if (at >= kMsgSize) break;
        }
    }
    void ReserveSE2(int se) override {
        Snd(2, se);
        if (gc) gc->PlaySe2(se);
    }
    void SoundStop(int ch) override {  // SoundCtrlClass::Stop(ch, false)
        Snd(3, ch);
        if (gc) gc->StopSound(ch, false);
    }
    // PlayAttackEffect @ 0x3a3de8: the weapon's hit effect (btlefc type 4); its sounds are the
    // effect's own sound keys (MtxEfcManager::Exec -> BattleMain's ReserveSE2).
    void PlayAttackEffect(uint8_t *a, bool all) override {
        if (!gc || !sys || !bt) return;
        mtx::BtlPlayAttackEffect(efc_mem, ActAddr(a), all);
    }
    void ReserveBGM(int id) override {  // the battle's tune, the fanfare (0x25), a battle script's, EndBattle's 0
        Snd(0, id);
        if (gc) gc->PlayBgm(id);
    }
    void ModeChange(int32_t mode) override {
        if (sys) sys->ended_ = true, sys->end_mode_ = mode;
    }
    // FieldClass::SetPartyMember(slot, member) @ 0x3bd284 (VERIFIED, game/field_party.cpp): a guest
    // joins GameClass's party -- the battle's GameState image and the field's party table.
    struct RosterMembers final : party::Members {
        ability::GameState *g;
        explicit RosterMembers(ability::GameState *s) : g(s) {}
        uint8_t *M(int32_t id) const {
            return id >= 0 && id < ability::kRosterSize ? g->roster[static_cast<size_t>(id)].data() : nullptr;
        }
        int32_t Row(int32_t id) const override { return M(id) ? ability::S32(M(id) + 0x134) : 0; }
        void SetRow(int32_t id, int32_t v) override {
            if (M(id)) ability::W32Le(M(id) + 0x134, static_cast<uint32_t>(v));
        }
        uint32_t Cond(int32_t id) const override { return M(id) ? static_cast<uint32_t>(ability::S32(M(id) + 0x120)) : 0; }
        void SetCond(int32_t id, uint32_t v) override {
            if (M(id)) ability::W32Le(M(id) + 0x120, v);
        }
        int32_t Hp(int32_t id) const override { return M(id) ? ability::S32(M(id) + 0x118) : 0; }
        void SetHp(int32_t id, int32_t v) override {
            if (M(id)) ability::W32Le(M(id) + 0x118, static_cast<uint32_t>(v));
        }
    };
    void SetPartyMember(int32_t slot, int32_t member) override {
        if (!sys) return;
        if (sys->btl_g_) {
            ability::GameState &bg = *sys->btl_g_;
            std::array<uint8_t, 3> entry{};
            RosterMembers rm(&bg);
            party::SetPartyMember(party::Table{&bg.party, bg.party_slots.data(), entry.data()}, rm, slot, member);
        }
        if (sys->field_members_) party::SetPartyMember(sys->field_party_, *sys->field_members_, slot, member);
        if (gc && sys->ActorOfSlot(slot) < 0) {  // a guest joins during the battle: its display record
            sys->actors_.push_back(sys->PartyActor(*gc, member, slot, sys->field_member_name_ ? sys->field_member_name_(member) : std::string()));
            std::printf("battle: %s joins in slot %d\n", sys->actors_.back().name.c_str(), slot);
            // PARITY: ENHANCEMENT (Milestone 194, T122's find; T110's fixed bar): the party window's width was decided from the names of the
            // fight's start; a member a script brings in (scenario 5 formation 40: "D. Knight") decides it again with its name, once.
            // FFD_ROW_CANARY=join: kept (the names lose their room -> TEXT ROOM fails).
            if (std::strcmp(LiveBtlHooks::RowCanary(), "join") != 0) sys->bar_wide_ = -1;
        }
    }
    // BufferControl::Load on the battle-script buffer (bsc.dat): it is always there in the game.
    bool ScriptBufferLoad() override { return true; }
    // Milestone 63: the battle-script VM runs live. Every call site's original is a VERIFIED port
    // (game/battle_script.cpp): StartBattleScript(0, act, type, id) @ 0x38b578 (CheckCounter @
    // 0x38eee8 type 1, BattleScaduleMain / CheckPlayerAutoCommand / InitBtl types 0 / 3 / 4 / 100),
    // StartBattleScript(1, act, 4, id) (a command's or a spell's own script) and BattleScriptExec @
    // 0x38c4ec. The script-word reads (BufferControl::Get, GetBuffToLong / GetBuffToWord on table 0:
    // InitBtl @ 0x384048 +0, CheckEnemyAutoAction @ 0x38c370 +4, DeadBtlCharacter @ 0x389d94 +6,
    // BattleSceneInit @ 0x382884 +8) are the entry words IsBattleScriptEnable(0, type 0 / 2 / 3 / 4)
    // tests (the same wrapped sum; every caller tests only the sign, and never with id -1).
    bool StartBattleScript(int i) override {
        if (!bt || i < 0 || i >= btl::kActors) return false;
        uint8_t *a = bt->Act(i);
        return btl::StartBattleScript(*bt, 0, a, 1, ability::S32(a + 0x18));
    }
    bool BattleScriptExec() override { return bt && btl::BattleScriptExec(*bt); }
    bool StartScript(uint8_t *a, int kind, int arg) override { return bt && btl::StartBattleScript(*bt, 0, a, kind, arg); }
    void StartCommandScript(uint8_t *a, int arg) override {
        if (bt) (void)btl::StartBattleScript(*bt, 1, a, 4, arg);
    }
    int32_t Word(int type, int32_t id) const { return bt && btl::IsBattleScriptEnable(*bt, 0, type, id) ? 0 : -1; }
    int32_t InitScriptWord(int32_t id) override { return Word(0, id); }
    int32_t AutoActionScriptWord(int32_t id) override { return Word(2, id); }
    int32_t DeathScriptWord(int32_t id) override { return Word(3, id); }
    int32_t SceneScriptWord(int32_t id) override { return Word(4, id); }
    // FieldClass::IsFlagEnabled @ 0x3cc634 / SetFlag @ 0x3cc284 (BSC_GetFlag / SetFlag kinds 3 / 4) on the
    // field's flags (EventSystem::GetFlag / SetFlagBit: the VERIFIED fieldvar functions).
    bool FieldFlag(int kind, int32_t idx) override { return sys && sys->field_flag_get_ ? sys->field_flag_get_(kind, idx) : false; }
    void SetFieldFlag(int kind, int32_t idx, bool v) override {
        if (sys && sys->field_flag_set_) sys->field_flag_set_(kind, idx, v);
    }
    std::string CommandName(int32_t id) override { return Pair(5, id); }
    std::string ItemName(int32_t id) override { return Pair(6, id); }
    std::string EnemyName(int32_t id) override {
        return gc && id >= 0 ? gc->assets().RecordName(gmain::kOfMonster, id) : std::string();
    }
    // The windows and widgets.
    void OpenMenuWindow(int k) override {
        if (uint8_t *w = P(StoreWin(k), 0x120)) {  // (JobsMenuListControl::Initialize @ 0x3f3aec: no remembered single entry)
            ability::W32Le(w + 0xf8, 0);
            ability::W32Le(w + 0xe8, 0xffffffffu);
        }
    }
    void WidgetInitialize(int k) override { ResetSelectState(k); }
    void ResetSelectState(int k) override {
        if (uint8_t *w = P(StoreWidget(k), 0x50)) std::memset(w + 0x40, 0, 0xc);
    }
    void SetFirstSelectID(int i) override {
        if (uint8_t *w = P(StoreWin(0), 0x120)) ability::W32Le(w + 0xf8, static_cast<uint32_t>(i));
    }
    uint64_t WidgetGetItem(int k, int32_t idx) override { return idx == 8 || k < 0 || k > 5 ? 0 : StoreWin(k); }
    void MenuListRelease(int k) override {
        if (uint8_t *w = P(StoreWin(k), 0x120)) {
            ability::W32Le(w + 0xc0, 0);
            Put64(w + 0xc8, 0);
        }
    }
    void ListCreate(uint64_t win, int32_t n) override {
        uint8_t *w = P(win, 0x120);
        if (!w || win < StoreWin(0)) return;
        const uint64_t k = (win - StoreWin(0)) / 0x120;
        if (k > 5) return;
        n = std::clamp(n, 0, kListCap);
        const uint64_t lst = kStoreBase + kStoreItems + k * kListCap * 0x18;  // 6 x 64 x 0x18 = 0x2400
        ability::W32Le(w + 0xc0, static_cast<uint32_t>(n));
        Put64(w + 0xc8, lst);
        for (int i = 0; i < kListCap; ++i) {
            const uint64_t ia = lst + static_cast<uint64_t>(i) * 0x18;
            if (uint8_t *q = P(ia, 0x18)) {
                std::memset(q, 0, 0x18);
                std::memset(q + 4, 0xff, 4);
                std::memset(q + 0x10, 0xff, 8);
            }
            text.erase(ia);
        }
        if (ability::S32(w + 0xf8) < 0 || ability::S32(w + 0xf8) >= n) ability::W32Le(w + 0xf8, 0);
    }
    void SetListMessage(uint64_t item, const std::string &str) override { text[item] = str; }
    void FreeListMessage(uint64_t item) override { text.erase(item); }
    uint64_t NewMenuObject(uint64_t size) override {
        uint64_t a;
        if (perm || size > 0x100) {
            a = perm_next;
            perm_next += (size + 15) & ~uint64_t{15};
            if (perm_next > kStoreBase + kStoreItems) return 0;
        } else {
            a = kStoreBase + kStoreObjs + static_cast<uint64_t>(next_ring++ % kObjRing) * 0x100;
        }
        if (uint8_t *q = P(a, std::max<uint64_t>(size, 1))) std::memset(q, 0, size);
        return a;
    }
    // JobsMenuItemListControl::Create(n): its n item pointers (+0xb0).
    void ItemListCreate(uint64_t p, int32_t n) override {
        const uint64_t arr = perm_next;
        perm_next += (8 * static_cast<uint64_t>(std::max(n, 0)) + 15) & ~uint64_t{15};
        if (uint8_t *q = P(p + 0xb0, 8)) Put64(q, arr);
    }
    // MenuWidget::Update for widget k (window k's list): the d-pad moves the selection (+0xf8, rows of +0xa8 columns: game/pad_list.h),
    // Confirm reports the selected row (+0x40 = 1, +0x44 the list's button: 3 the command list, 4 a spell / item list, 5 a target list,
    // 6 the hand list; +0x48 the row). On a target list Left / Right go towards the side they point at and, past it, to all of it: the
    // window's own buttons (-5 to the enemies, -3 to the party, -2 one / all: the touch +0x14 flag); LT / RT one / all.
    std::optional<std::array<int32_t, 2>> probe_touch;  // ProbeTargets: a touch button and its row instead of the pad
    void TargetWidgetUpdate(int k) override {
        if (consumed || k < 0 || k > 5) return;
        uint8_t *W = P(StoreWidget(k), 0x50), *w = P(StoreWin(k), 0x120);
        if (!W || !w) return;
        if (probe_touch) {
            ability::W32Le(W + 0x40, 1);
            ability::W32Le(W + 0x44, static_cast<uint32_t>((*probe_touch)[0]));
            ability::W32Le(W + 0x48, static_cast<uint32_t>((*probe_touch)[1]));
            return;
        }
        const int32_t cnt = ability::S32(w + 0xc0), cols = std::max(1, ability::S32(w + 0xa8));
        int32_t sel = ability::S32(w + 0xf8);
        const padlist::Dir dir = padlist::DirOf(up, down, left, right);
        if ((k == 3 || k == 4) && cnt > 0) reach::List(k == 3 ? "battle3" : "battle4", sel, Entries(k, cnt));  // (T121, M189: every tick)
        if ((k == 3 || k == 4) && (left || right || all_key)) {
            const int32_t button = padlist::TargetButton(TargetWindow(w), dir, all_key);
            reach::Id(100, k, button < 0 ? 0x100 - button : 0);  // (T121, M189: the target window's side / one-all buttons)
            if (button == padlist::kRefused && gc) gc->PlaySe(3);
            if (button >= 0) return;
            ability::W32Le(W + 0x40, 1);
            ability::W32Le(W + 0x44, static_cast<uint32_t>(button));
            ability::W32Le(W + 0x48, static_cast<uint32_t>(sel));
            touch14 = button == padlist::kToggle;
            consumed = true;
            if (!touch14 && gc) gc->PlaySe(1);  // (the button's own sound: the widget layer's)
            if (trace) std::fprintf(trace, "W %d %d %d %d %d\n", trace_n, k, button, sel, touch14 ? 1 : 0);
            return;
        }
        if (k == 0 && cnt > 0) {  // PARITY: ENHANCEMENT (T22) the two columns
            CommandFollow(cnt, sel);
            const auto c = CommandColumns(cnt);
            bool moved = false;
            if (left || right) {  // (Left: column 1, Right: column 2; no wrap)
                const int other = right ? 1 : 0;
                if (other != cmd_col && !c[static_cast<size_t>(other)].empty()) {
                    cmd_col = other;
                    cmd_row = std::min(cmd_row, static_cast<int>(c[static_cast<size_t>(other)].size()) - 1);
                    moved = true;
                }
            } else if (up || down) {
                const int n = static_cast<int>(c[static_cast<size_t>(cmd_col)].size());
                // (C3 rule (a), Milestone 188: the column wraps -- Down on its last command to its first, Up on the first to the last)
                const int to = padlist::NoWrapCanary() ? std::clamp(cmd_row + (down ? 1 : -1), 0, n - 1) : n > 0 ? (cmd_row + (down ? 1 : -1) + n) % n : 0;
                if (n > 1 && (cmd_row + (down ? 1 : -1) + n) % n != cmd_row + (down ? 1 : -1)) crawl::Wrapped();
                padlist::Log("battle0c" + std::to_string(cmd_col), dir, n, 1, cmd_row, to);
                moved = to != cmd_row;
                cmd_row = to;
            }
            if (c[static_cast<size_t>(cmd_col)].empty()) cmd_col = 1, cmd_row = 0;  // (never an empty column: T33)
            cmd_row = std::clamp(cmd_row, 0, static_cast<int>(c[static_cast<size_t>(cmd_col)].size()) - 1);
            reach::List(cmd_col == 0 ? "battlec0" : "battlec1", cmd_row, static_cast<int32_t>(c[static_cast<size_t>(cmd_col)].size()));  // (T121)
            const int32_t at = c[static_cast<size_t>(cmd_col)][static_cast<size_t>(cmd_row)];
            cmd_escape = at < 0;
            if (moved) {
                if (gc) gc->PlaySe(1);
                if (at >= 0 && at != sel) {
                    ability::W32Le(w + 0xf8, static_cast<uint32_t>(at));
                    sel = at;
                    if (trace && !confirm) std::fprintf(trace, "W %d %d 0 %d 0\n", trace_n, k, sel);
                }
            }
            if (cmd_escape) {  // (Confirm holds the Run button: the tick)
                if (confirm && bt && !btl::IsEscapeOK(*bt) && gc && !T41Canary()) gc->PlaySe(3);  // T41: greyed Escape
                return;
            }
        } else if (k == 5 && BarOpen()) {  // PARITY: ENHANCEMENT (Milestone 144, T21) the hands' window
            Hands(W, w, dir);
            return;
        } else if ((k == 1 || k == 2) && BarOpen()) {  // PARITY: ENHANCEMENT (Milestone 144, T22) a list in the bar
            if (cnt > 0) BarMove(k, w, &sel, dir);
        } else if (cnt > 0 && dir != padlist::Dir::None) {
            int32_t nv = padlist::Step(sel, Entries(k, cnt), cols, dir, !(k == 3 || k == 4));
            // PARITY: ENHANCEMENT (Milestone 180, PHASE2.md T95) a target list (3 the enemies, 4 the party: each side its own loop): Down on
            // the last row goes to the first and Up on the first to the last, in the column it is in -- only the row handed to the verified
            // SelectTargetExec changes, which targets the list holds (the dead, all-target) stays its. FFD_T95_CANARY=1: no wrap.
            if ((k == 3 || k == 4) && nv == sel && (dir == padlist::Dir::Up || dir == padlist::Dir::Down) && !T95Canary()) {
                const int32_t n = Entries(k, cnt), col = sel % cols;
                if (n > cols) nv = dir == padlist::Dir::Down ? col : col + (n - 1 - col) / cols * cols;
            }
            padlist::Log("battle" + std::to_string(k), dir, Entries(k, cnt), cols, sel, nv);
            reach::List(("battle" + std::to_string(k)).c_str(), sel, Entries(k, cnt));  // (T121, M189)
            reach::List(("battle" + std::to_string(k)).c_str(), nv, Entries(k, cnt));
            if (nv != sel) {
                ability::W32Le(w + 0xf8, static_cast<uint32_t>(nv));
                sel = nv;
                if (gc) gc->PlaySe(1);  // (the pad UI's own tick: no call of the battle's)
                if (trace && !confirm) std::fprintf(trace, "W %d %d 0 %d 0\n", trace_n, k, sel);
            }
        }
        if (confirm && cnt > 0 && sel >= 0 && sel < cnt) {
            // PARITY: ENHANCEMENT (T41) a greyed row: the denied sound. The pick is still handed over: the verified
            // BattleMenuMain / Skill / Item ignore it there as the original ignores a tap on a greyed row (state unchanged).
            if (!RowOn(k, sel) && gc && !T41Canary()) {
                gc->PlaySe(3);
                std::printf("battle: T41 greyed row %d of list %d: denied\n", sel, k);
            } else if (PickSounds(k, sel) && gc && !T114Canary()) {
                gc->PlaySe(1);  // (T114: the list tap's own sound)
            }
            // (T33's canary FFD_ROW_CANARY=wrongrow: a command's pick handed to the next row -> tools/t33_cases.py must fail)
            if (k == 0 && sel + 1 < cnt && !std::strcmp(RowCanary(), "wrongrow")) ++sel;
            ability::W32Le(W + 0x40, 1);
            ability::W32Le(W + 0x44, static_cast<uint32_t>(k == 0 ? 3 : k <= 2 ? 4 : k == 5 ? 6 : 5));
            ability::W32Le(W + 0x48, static_cast<uint32_t>(sel));
            consumed = true;
            if (trace) {
                const auto rows = Rows(k);
                std::fprintf(trace, "W %d %d %d %d 0", trace_n, k, k == 0 ? 3 : k <= 2 ? 4 : k == 5 ? 6 : 5, sel);
                for (const auto &row : rows) std::fprintf(trace, " %d", row.second);  // (the rows' ids: diagnostics)
                std::fprintf(trace, "\n");
            }
        }
    }
    // T41: the row's usable byte as the verified list code reads it (0x6f84 commands; 0x79cc spells (page 2) / items (page 3, after
    // the header cells); the Equipment row and empty cells count as on: nothing to deny).
    bool RowOn(int k, int32_t sel) const {
        if (!bt) return true;
        const uint8_t *B = bt->b.data();
        if (k == 0) {
            const int32_t id = ability::S32(B + 0x6e84 + 4 * static_cast<size_t>(std::clamp(sel, 0, 63)));
            return id >= 0 && id < 0x100 && B[0x6f84 + static_cast<size_t>(id)];
        }
        const int32_t page = ability::S32(B + 0x6e18);  // (2: BattleMenuSkill's spells, 3: BattleMenuItem's items)
        if ((k != 1 && k != 2) || (page != 2 && page != 3)) return true;
        const uint8_t *w = P(StoreWin(k), 0x120);
        if (!w || RowId(w, sel) == -2) return true;
        const int32_t x = sel - (page == 3 && w[0xb8] ? ability::S32(w + 0xa8) : 0);
        if (x < 0 || x >= 0x280) return true;
        if (ability::S32(B + 0x6fcc + 4 * static_cast<size_t>(x)) < 1) return true;  // (an empty cell)
        return B[0x79cc + static_cast<size_t>(x)] != 0;
    }
    // T114 (Milestone 184): the pad's Confirm on a row is handed to the verified BattleMenu* as the widget result (+0x40 = 1), a path
    // that plays nothing; the original's TAP on a list row goes through the list path, which plays SE 1 when the pick is taken:
    // BattleMenuMain 0x394648 (the command's usable byte 0x6f84), BattleMenuSkill 0x394bd8 (a spell id >= 1 and its usable byte 0x79cc),
    // BattleMenuItem 0x395100 (not the hands' header row, the usable byte, an item id >= 1: SelectItem's own refusals ride on that byte)
    // and SelectTargetExec 0x393a04 (any target row). So the pad plays that SE 1 on the same condition. FFD_T114_CANARY=1: silent.
    bool PickSounds(int k, int32_t sel) const {
        if (!bt) return false;
        const uint8_t *B = bt->b.data();
        if (k == 3 || k == 4) return true;
        if (k == 0) {
            const int32_t id = ability::S32(B + 0x6e84 + 4 * static_cast<size_t>(std::clamp(sel, 0, 63)));
            return id >= 0 && id < 0x100 && B[0x6f84 + static_cast<size_t>(id)];
        }
        if (k != 1 && k != 2) return false;
        const int32_t page = ability::S32(B + 0x6e18);
        const uint8_t *w = P(StoreWin(k), 0x120);
        if (!w || (page != 2 && page != 3)) return false;
        if (page == 3 && RowId(w, sel) == -2) return false;
        const int32_t x = sel - (page == 3 && w[0xb8] ? ability::S32(w + 0xa8) : 0);
        if (x < 0 || x >= 0x280) return false;
        return ability::S32(B + 0x6fcc + 4 * static_cast<size_t>(x)) >= 1 && B[0x79cc + static_cast<size_t>(x)] != 0;
    }
    static bool T114Canary() {
        static const bool c = std::getenv("FFD_T114_CANARY") != nullptr;
        return c;
    }
    static bool T95Canary() {
        static const bool c = std::getenv("FFD_T95_CANARY") != nullptr;
        return c;
    }
    static bool T41Canary() {
        static const bool c = std::getenv("FFD_T41_CANARY") != nullptr;
        return c;
    }
    int32_t RowId(const uint8_t *w, int32_t i) const {
        const uint8_t *q = P(Get64(w + 0xc8) + static_cast<uint64_t>(i) * 0x18, 0x18);
        return q ? ability::S32(q + 0x10) : -1;
    }
    // The list's entries without the empty cells that fill its last row (the spells' and items' lists).
    int32_t Entries(int k, int32_t cnt) const {
        const uint8_t *w = P(StoreWin(k), 0x120);
        int32_t n = std::min(cnt, kListCap);
        if (k != 1 && k != 2) return n;
        while (n > 1 && RowId(w, n - 1) < 0) --n;
        return n;
    }
    padlist::Targets TargetWindow(const uint8_t *w) const {
        const uint8_t *B = bt->b.data();
        padlist::Targets t;
        t.kind = ability::S32(B + 0x7c54), t.flags = ability::S32(B + 0x7c50);
        t.mirrored = (B[0x7de8] & 4) != 0;
        const int32_t n = std::min(ability::S32(w + 0xc0), kListCap), sel = ability::S32(w + 0xf8);
        for (int32_t i = 0; i < n; ++i) {
            const int32_t id = RowId(w, i);
            const bool all = id == -2 || id == -4;
            (all ? t.all : t.one) = true;
            if (i == sel) t.on_all = all;
        }
        return t;
    }
    // Window k's rows for the drawing (text, id at +0x10).
    std::vector<std::pair<std::string, int32_t>> Rows(int k) const {
        std::vector<std::pair<std::string, int32_t>> out;
        const uint8_t *w = P(StoreWin(k), 0x120);
        if (!w) return out;
        const int32_t n = std::clamp(ability::S32(w + 0xc0), 0, kListCap);
        const uint64_t lst = Get64(w + 0xc8);
        for (int32_t i = 0; i < n; ++i) {
            const uint64_t ia = lst + static_cast<uint64_t>(i) * 0x18;
            const uint8_t *q = P(ia, 0x18);
            const auto it = text.find(ia);
            out.emplace_back(it != text.end() ? it->second : std::string(), q ? ability::S32(q + 0x10) : -1);
        }
        return out;
    }
    int32_t Selection(int k) const {
        const uint8_t *w = P(StoreWin(k), 0x120);
        return w ? ability::S32(w + 0xf8) : -1;
    }
    // PARITY: ENHANCEMENT (Milestone 142, PHASE2.md T22) the command list in two columns, pad UI only: column 1 = the list's rows in its own
    // order but Defend (3) and Change (4) (Attack, the job commands, Item: SetMemberCommandAbility's order), column 2 = Defend, Change (where
    // the list holds them) and Escape (-1: the on-screen Run button, held while Confirm is held). A pick hands the verified window THAT row
    // (+0xf8 / the confirm of window 0), as a touch on it would; the command ids are the list's own (BattleClass +0x6e84).
    int cmd_col = 0, cmd_row = 0;
    uint64_t cmd_owner = 0;
    bool cmd_escape = false;  // the hand is on Escape (its button is held while Confirm is: the tick's run button)
    std::array<std::vector<int32_t>, 2> CommandColumns(int32_t cnt) const {
        std::array<std::vector<int32_t>, 2> c;
        const uint8_t *B = bt ? bt->b.data() : nullptr;
        if (!B) return c;
        for (int32_t i = 0; i < std::min(cnt, 64); ++i) {
            const int32_t id = ability::S32(B + 0x6e84 + 4 * static_cast<size_t>(i));
            if (id != 3 && id != 4 && !(id == 5 && !std::strcmp(RowCanary(), "nofab"))) c[0].push_back(i);  // (T32's canary: F-Ability dropped)
        }
        static const bool canary = std::getenv("FFD_CMD_CANARY") != nullptr;  // (T22's canary: Change gives Defend's row)
        for (const int32_t want : {3, canary ? 3 : 4})
            for (int32_t i = 0; i < std::min(cnt, 64); ++i)
                if (ability::S32(B + 0x6e84 + 4 * static_cast<size_t>(i)) == want) {
                    c[1].push_back(i);
                    break;
                }
        c[1].push_back(-1);
        return c;
    }
    // The hand's column / row: the pad's, or from the window's selection when a member's list has just opened (the original's cursor row).
    std::pair<int, int> CommandPlace(int32_t cnt, int32_t sel, bool fresh = false) const {
        if (!fresh && Ptr(0x6e20) == cmd_owner && CommandIds(cnt) == cmd_ids) return {cmd_col, cmd_row};
        const auto c = CommandColumns(cnt);
        for (int col = 0; col < 2; ++col)
            for (size_t r = 0; r < c[static_cast<size_t>(col)].size(); ++r)
                if (c[static_cast<size_t>(col)][r] == sel) return {col, static_cast<int>(r)};
        return {c[0].empty() ? 1 : 0, 0};  // (column 2 always holds Escape)
    }
    // (Milestone 159, T33: the same member's list can change under the hand -- Memorandom's turn swaps it for four random learnt
    // abilities + Defend + Change (SetBtlPlayerAbility's +0xc0 bit 30), possibly only Defend / Change: an empty column 1 -- so the hand
    // follows again when the list's ids change, not only when the member does.)
    std::vector<int32_t> cmd_ids;
    std::vector<int32_t> CommandIds(int32_t cnt) const {
        std::vector<int32_t> v;
        const uint8_t *B = bt ? bt->b.data() : nullptr;
        for (int32_t i = 0; B && i < std::min(cnt, 64); ++i) v.push_back(ability::S32(B + 0x6e84 + 4 * static_cast<size_t>(i)));
        return v;
    }
    void CommandFollow(int32_t cnt, int32_t sel) {
        std::vector<int32_t> ids = CommandIds(cnt);
        if (Ptr(0x6e20) == cmd_owner && ids == cmd_ids) return;
        const auto at = CommandPlace(cnt, sel, true);
        cmd_owner = Ptr(0x6e20), cmd_ids = std::move(ids), cmd_col = at.first, cmd_row = at.second, cmd_escape = false;
    }
    // PARITY: GLUE-ADAPTER JobsMenuEquipList::JobsMenuEquipList(BTLACT *, int) @ 0x3adcf8..0x3add5c: the widget item's own stores (+0xa8 the
    // acting member's BTLACT, +0xb0 the hand) that the VERIFIED BattleMenuEquipChange / DrawSkillInfoWindow read back (+0xb0: the hand)
    void MenuEquipList(uint64_t p, uint64_t act, int32_t hand) override {
        if (uint8_t *q = P(p, 0xb8)) {
            Put64(q + 0xa8, act);
            ability::W32Le(q + 0xb0, static_cast<uint32_t>(hand));
        }
    }
    // PARITY: ENHANCEMENT (Milestone 144, PHASE2.md T22 / T21) THE SUB-MENUS IN THE BAR, pad UI only: a list page (2 spells / abilities,
    // 3 items, 4 / 5 the hands) is shown inside the bottom bar (BattleSystem::DrawBarList); the d-pad moves in what is shown (its columns,
    // the rows that fit: bar_cols / bar_shown, as last drawn), L / R alone page it, and a move writes the verified window's selection
    // (+0xf8) as before; Confirm reports the row as before. The hands' window (pages 4 / 5): rows Right / Left hand (Up / Down = a tap on
    // that hand: JobsMenuEquipList::TouchUp @ 0x3ade1c's stores and result, refused where IsPartEquip is false), Confirm opens the hand's
    // list (the pad's own step: held item + the verified window 5's entries), there Confirm = a tap on the held item (6, 1) or the
    // entry (4, row), B back to the two hands (the original's page stays). FFD_ROW_CANARY=reach: the list's last entry not reachable;
    // =hands: the Equipment row not reachable.
    int bar_cols = 1, bar_shown = 3;  // as last drawn
    int bar_top = 0;                  // the first grid row shown (scrolls as the hand moves)
    int64_t bar_key = -1;             // the list it belongs to
    int64_t hover_key = -1;           // (M193, THE BAR'S LISTS: the hovered entry and the tick the hand came to it -- its scroll's clock)
    uint64_t hover_t0 = 0;
    int hands = 0, hands_p = 0;       // the hands' window: 0 the two hands, 1 the hand's list (hands_p: 0 the held item, 1.. the entries)
    bool page_up = false, page_down = false;
    static const char *RowCanary() {
        static const char *c = std::getenv("FFD_ROW_CANARY");
        return c ? c : "";
    }
    int32_t Page() const { return bt ? ability::S32(bt->b.data() + 0x6e18) : 0; }
    bool BarOpen() const {
        if (!bt) return false;
        const uint8_t *B = bt->b.data();
        const int32_t pg = ability::S32(B + 0x6e18);
        return B[0x6e0c] && B[0x6e0d] && ability::S32(B + 0x6dfc) == 2 && !B[0x7d78] && !B[0x7c4c] && pg >= 2 && pg <= 5;
    }
    // Window k's entries as the bar shows them: the list's own indexes without its empty cells (no text: FreeItemText; the hands' Remove
    // row has id -1 and its text, CheckBattleMenuSkill's system message 0x71), the header row (Equipment, id -2, one cell per column) once.
    std::vector<int32_t> BarView(int k) const {
        std::vector<int32_t> v;
        const uint8_t *w = P(StoreWin(k), 0x120);
        if (!w) return v;
        const int32_t n = std::clamp(ability::S32(w + 0xc0), 0, kListCap);
        bool head = false;
        for (int32_t i = 0; i < n; ++i) {
            const int32_t id = RowId(w, i);
            const auto t = text.find(Get64(w + 0xc8) + static_cast<uint64_t>(i) * 0x18);
            if (id == -2) {
                if (head || !std::strcmp(RowCanary(), "hands")) continue;
                head = true;
            } else if (id < 0 && (t == text.end() || t->second.empty())) {
                continue;
            }
            v.push_back(i);
        }
        return v;
    }
    int BarPos(int k, const std::vector<int32_t> &v, int32_t sel) const {
        const uint8_t *w = P(StoreWin(k), 0x120);
        const bool head = w && sel >= 0 && RowId(w, sel) == -2;
        for (size_t p = 0; p < v.size(); ++p)
            if (v[p] == sel || (head && w && RowId(w, v[p]) == -2)) return static_cast<int>(p);
        return 0;
    }
    // The pad's step in a shown list of n entries: `head` rows of one entry on top (the Equipment row, a hand's held item), then the
    // rest in dc columns (pad_list's rules, logged under `name`); Up from the first grid row / Left from its first entry go to the top
    // row, Down / Right from it to the first entry; L / R a page (the rows shown).
    int BarStep(const std::string &name, int p, int n, int head, int dc, padlist::Dir dir) const {
        if (!std::strcmp(RowCanary(), "reach") && n > head + 1) --n;
        if (n < 1) return p;
        const int body = n - head;
        reach::List(name.c_str(), p, n);  // (T121, M189)
        if (page_up || page_down) return std::clamp(p + (page_down ? 1 : -1) * dc * std::max(1, bar_shown), 0, n - 1);
        if (dir == padlist::Dir::None) return p;
        // (C3 rule (a), Milestone 188: Up on the top row goes to the list's last row, Down on the last row back to the top row)
        if (p < head) {
            if (dir == padlist::Dir::Up && body > 0 && !padlist::NoWrapCanary()) return head + padlist::Step(0, body, dc, dir);
            return (dir == padlist::Dir::Down || dir == padlist::Dir::Right) && body > 0 ? head : p;
        }
        const int q = p - head;
        if (head && ((dir == padlist::Dir::Up && q < dc) || (dir == padlist::Dir::Left && q == 0))) return 0;
        const int to = padlist::Step(q, body, dc, dir);
        padlist::Log(name, dir, body, dc, q, to);
        if (head && dir == padlist::Dir::Down && to < q) return 0;
        return to + head;
    }
    int BarHead(int k, const std::vector<int32_t> &v) const {
        const uint8_t *w = P(StoreWin(k), 0x120);
        return !v.empty() && w && RowId(w, v[0]) == -2 ? 1 : 0;
    }
    void BarMove(int k, uint8_t *w, int32_t *sel, padlist::Dir dir) {
        const auto v = BarView(k);
        if (v.empty()) return;
        const int p = BarPos(k, v, *sel);
        const int to = BarStep("battle" + std::to_string(k) + "bar", p, static_cast<int>(v.size()), BarHead(k, v), bar_cols, dir);
        if (to == p && v[static_cast<size_t>(p)] == *sel) return;
        *sel = v[static_cast<size_t>(to)];
        ability::W32Le(w + 0xf8, static_cast<uint32_t>(*sel));
        if (to != p && gc) gc->PlaySe(1);
        if (trace && !confirm) std::fprintf(trace, "W %d %d 0 %d 0\n", trace_n, k, *sel);
    }
    // The acting member's BTLACT and its member index (MEMBER_STATUS +0x30, as TouchUp / StartBattleMenuEquipChange read it).
    const uint8_t *MenuAct() const {
        const int a = bt ? bt->ActorOf(Ptr(0x6e20)) : -1;
        return a >= 0 ? bt->b.data() + btl::kActBase + static_cast<size_t>(a) * btl::kActSize : nullptr;
    }
    int32_t MenuMember() const {
        const uint8_t *a = MenuAct();
        const ability::MemberImage *m = a ? const_cast<LiveBtlHooks *>(this)->Member(Get64(a + 8)) : nullptr;
        return m ? static_cast<int8_t>((*m)[0x30]) : 0;
    }
    void Hands(uint8_t *W, uint8_t *w, padlist::Dir dir) {
        uint8_t *el = P(Ptr(0x6e68), 0xb8);
        const uint8_t *act = MenuAct();
        if (!el || !act || !bt->g) return;
        const int32_t hand = ability::S32(el + 0xb0);
        const auto report = [&](int32_t button, int32_t item, int32_t to_hand) {
            ability::W32Le(W + 0x40, 1);
            ability::W32Le(W + 0x44, static_cast<uint32_t>(button));
            ability::W32Le(W + 0x48, static_cast<uint32_t>(item));
            consumed = true;
            if (trace) {
                std::fprintf(trace, "W %d 5 %d %d 0", trace_n, button, item);
                if (to_hand >= 0) std::fprintf(trace, " h%d", to_hand);
                std::fprintf(trace, "\n");
            }
        };
        if (hands == 0) {
            if (up || down) {  // a tap on that hand (TouchUp: SE 1; a hand IsPartEquip refuses stays)
                const int32_t to = up ? 0 : 1;
                if (to == hand) return;
                if (!btl::MenuIsPartEquip(*bt->g, to, MenuMember())) {
                    std::printf("battle: hands: hand %d refused (IsPartEquip)\n", to);
                    if (gc) gc->PlaySe(3);
                    return;
                }
                if (gc) gc->PlaySe(1);
                ability::W32Le(W + 0x4c, static_cast<uint32_t>(to));
                ability::W32Le(el + 0xb0, static_cast<uint32_t>(to));
                report(6, 0, to);
            } else if (confirm) {
                const auto v = BarView(5);
                hands = 1, hands_p = v.empty() ? 0 : 1;
                if (hands_p) ability::W32Le(w + 0xf8, static_cast<uint32_t>(v[0]));
                if (gc) gc->PlaySe(1);
            }
            return;
        }
        const auto v = BarView(5);
        const int n = 1 + static_cast<int>(v.size());
        const int to = BarStep("battle5hand", hands_p, n, 1, bar_cols, dir);
        if (to != hands_p) {
            hands_p = to;
            if (gc) gc->PlaySe(1);
            if (to >= 1) {
                ability::W32Le(w + 0xf8, static_cast<uint32_t>(v[static_cast<size_t>(to - 1)]));
                if (trace && !confirm) std::fprintf(trace, "W %d 5 0 %d 0\n", trace_n, v[static_cast<size_t>(to - 1)]);
            }
        }
        if (!confirm) return;
        if (hands_p == 0) {  // the held item: TouchUp on the current hand reports (6, 1) when it holds one
            if (ability::S32(act + 0x164 + 4 * static_cast<size_t>(hand & 1)) >= 1) report(6, 1, -1);
            else if (gc) gc->PlaySe(3);
        } else {
            const int32_t i = v[static_cast<size_t>(hands_p - 1)];
            ability::W32Le(w + 0xf8, static_cast<uint32_t>(i));
            report(4, i, -1);
            hands = 0;
        }
    }
};

// PARITY: GLUE-ADAPTER the live hooks' deleter
void BattleSystem::LiveDel::operator()(LiveBtlHooks *p) const { delete p; }

// The picture at the size the port shows it (i-mode: a whole-number scale; both fill a wider view), moved, zoomed and dimmed
// as the VERIFIED btl::DrawBtlBg asks (the shake, the fade in).
// PARITY: ENHANCEMENT the backdrop's scaling
void BattleSystem::DrawBackground(GameCore &game, float dx, float dy, float zoom, float a) const {
    const render::Viewport &v = game.view();
    const float vw = static_cast<float>(v.vw);
    const float oy = std::floor(v.safe_y) + dy;
    const render::Color tint{1.f, 1.f, 1.f, a};
    if (zoom != 1.f) render::PushScaleAbout(vw * 0.5f, std::floor(v.safe_y) + 192.f, zoom);
    const TexColorScope colours(live_ ? live_->pal.At(12, draw_alpha_) : render::TexColors{});
    if (bg_ && bg_->tex.id && bg_->kind == OverrideKind::Imode) {
        // i-mode backdrop (240 x 184): a whole-number scale that covers the field height, bottom on the
        // window line, centred; mirrored copies fill wider views.
        const float bw = static_cast<float>(bg_->tex.width), bh = static_cast<float>(bg_->tex.height);
        // (at half window scales its pixels are the next whole number of window pixels, and every copy starts on one: no line between them)
        const float cover = std::max(1.f, std::ceil((oy + kFieldH) / bh)), k2w = v.scale > 0.f ? v.scale : 1.f;
        const float s = render::SnapCanary() ? cover : std::ceil(cover * k2w - 0.001f) / k2w;
        const float y = render::SnapCanary() ? std::floor(oy + kFieldH - bh * s) : render::RoundPx(oy + kFieldH) - bh * s;
        const float x0 = render::SnapCanary() ? std::floor((vw - bw * s) * 0.5f) + dx : render::RoundPx((vw - bw * s) * 0.5f + dx);
        const render::Rect src{0, 0, bg_->tex.width, bg_->tex.height};
        const int side = x0 > 0.f ? static_cast<int>(std::ceil(x0 / (bw * s))) : 0;
        for (int k = -side; k <= side; ++k)
            render::DrawSpriteRegion(bg_->tex, src, x0 + static_cast<float>(k) * bw * s, y, s, k % 2 != 0, tint);
    } else if (bg_ && bg_->tex.id) {
        const float s = std::max(vw / static_cast<float>(bg_->tex.width), (oy + kFieldH) / static_cast<float>(bg_->tex.height));
        render::DrawSprite(bg_->tex, std::floor((vw - bg_->tex.width * s) * 0.5f) + dx,
                           std::floor(oy + kFieldH - bg_->tex.height * s), s, tint);
    }
    if (zoom != 1.f) render::PopTransform();
}

namespace {
// MtxGraphics3D's calls from the VERIFIED mtx::ObjDraw / AnmDraw / AnmDataDraw, drawn: a 2D affine matrix stack
// (x' = a x + b y + c, y' = d x + e y + f), each DrawImageEx's image region into its transformed rectangle; an i-mode
// picture through its table (game/imode_battle.h), one i-mode pixel = 2 x 2.
// PARITY: ENHANCEMENT the renderer of the verified draw decisions
struct ActorGfx final : mtx::AnmGfx {
    struct M {
        float a = 1, b = 0, c = 0, d = 0, e = 1, f = 0;
        int turns = 0;  // PushRotateAbout on the renderer
    };
    M m;
    std::vector<M> st;
    std::function<const LoadedTexture *(uint64_t)> texture;
    std::function<std::pair<int, int>(uint64_t)> logic;  // a texture's Android size (0: the texture's own)
    std::function<render::TexColors(uint64_t)> colours;  // Milestone 106: the slot's palette colours
    bool drop_flip = false;  // FFD_DRAW_CANARY
    float alpha = 1.f;
    // What was drawn (the first image): its region and mirror.
    int drawn = 0, u = -1, v = -1;
    bool mirror = false;
    float px0 = 0.f, py0 = 0.f;         // B7 probe: the first image's drawn (snapped) top-left
    bool measure = false;               // (T146) the box only, nothing drawn
    float box[4] = {0.f, 0.f, 0.f, 0.f};  // (T146) the first image's drawn box: left, top, right, bottom
    void PushMatrix() override { st.push_back(m); }
    void PopMatrix() override {
        if (!st.empty()) {
            for (int n = m.turns - st.back().turns; n > 0; --n) render::PopTransform();
            m = st.back();
            st.pop_back();
        }
    }
    void Translate(float x, float y, float) override {
        m.c += m.a * x + m.b * y;
        m.f += m.d * x + m.e * y;
    }
    void Flip(int32_t f) override {
        if (drop_flip) return;
        if (f & 1) m.a = -m.a, m.d = -m.d;
        if (f & 2) m.b = -m.b, m.e = -m.e;
    }
    // A turned part (btlanm_sp.dat's file 4 has three such blocks): about the place reached so far; mirrored, the other way round.
    void RotateRad(float r) override {
        if (r == 0.f) return;
        render::PushRotateAbout(m.c, m.f, m.a * m.e - m.b * m.d < 0.f ? -r : r);
        ++m.turns;
    }
    void Scale(float x, float y, float, float) override {
        m.a *= x, m.d *= x;
        m.b *= y, m.e *= y;
    }
    void DrawImageEx(uint64_t tex, float x, float y, float w, float h, float uu, float vv, float uw, float vh,
                     int32_t flip, uint32_t color, int32_t) override {
        const LoadedTexture *t = texture ? texture(tex) : nullptr;
        if (!t || !t->tex.id || uw <= 0.f || vh <= 0.f) return;
        if (flip & 4) {  // (a quarter turn to the left inside the box h x w, after the mirrors: the original's DrawImageEx @ 0x373aa4)
            const M was = m;
            m.a = -was.b, m.b = was.a, m.c = was.a * x + was.b * (y + w) + was.c;
            m.d = -was.e, m.e = was.d, m.f = was.d * x + was.e * (y + w) + was.f;
            DrawImageEx(tex, 0.f, 0.f, w, h, uu, vv, uw, vh, flip & 3, color, 0);
            m = was;
            return;
        }
        const TexColorScope scope(colours ? colours(tex) : render::TexColors{});
        const float x0 = m.a * x + m.b * y + m.c, y0 = m.d * x + m.e * y + m.f;
        const float x1 = m.a * (x + w) + m.b * (y + h) + m.c, y1 = m.d * (x + w) + m.e * (y + h) + m.f;
        const bool mir = (x1 < x0) != ((flip & 1) != 0);
        const float left = std::min(x0, x1), top = std::min(y0, y1), dw = std::fabs(x1 - x0);
        render::Color tint{static_cast<float>(color >> 24 & 0xff) / 255.f, static_cast<float>(color >> 16 & 0xff) / 255.f,
                           static_cast<float>(color >> 8 & 0xff) / 255.f, alpha * static_cast<float>(color & 0xff) / 255.f};
        const int iu = static_cast<int>(uu), iv = static_cast<int>(vv);
        if (iart::Knows(*t)) {  // an i-mode picture with a cell table: at its own size (game/imode_battle.h)
            std::vector<iart::Quad> qs;
            iart::Place(*t, {x, y, w, h, uu, vv, uw, vh, flip, 0}, {m.a, m.b, m.c, m.d, m.e, m.f}, {}, true, &qs);
            for (const iart::Quad &q : qs) {
                render::Color tq = tint;
                tq.a *= q.alpha;
                if (!measure) render::DrawTexturedQuadXY(t->tex, q.xy, q.uv, tq);
                if (!drawn && &q == &qs.front()) {
                    px0 = std::min(q.xy[0], q.xy[6]), py0 = std::min(q.xy[1], q.xy[7]);
                    box[0] = std::min({q.xy[0], q.xy[2], q.xy[4], q.xy[6]}), box[1] = std::min({q.xy[1], q.xy[3], q.xy[5], q.xy[7]});
                    box[2] = std::max({q.xy[0], q.xy[2], q.xy[4], q.xy[6]}), box[3] = std::max({q.xy[1], q.xy[3], q.xy[5], q.xy[7]});
                }
            }
        } else {
            // Android's picture, or a user's of another size: the region scaled into the same box.
            const std::pair<int, int> lg = logic ? logic(tex) : std::pair<int, int>{0, 0};
            const float rx = lg.first > 0 ? static_cast<float>(t->tex.width) / static_cast<float>(lg.first) : 1.f;
            const float ry = lg.second > 0 ? static_cast<float>(t->tex.height) / static_cast<float>(lg.second) : 1.f;
            const float px[4] = {uu * rx, vv * ry, uw * rx, vh * ry};
            iart::NoteRegion(*t, {x, y, w, h, uu, vv, uw, vh, flip, 0}, px);
            if (!measure)
                render::DrawSpriteRegion(t->tex,
                                         {static_cast<int>(uu * rx), static_cast<int>(vv * ry), std::max(1, static_cast<int>(uw * rx)),
                                          std::max(1, static_cast<int>(vh * ry))},
                                         render::SnapPx(left), render::SnapPx(top), dw / (uw * rx), mir, tint);
            if (!drawn) {
                px0 = render::SnapPx(left), py0 = render::SnapPx(top);
                box[0] = px0, box[1] = py0, box[2] = px0 + dw, box[3] = py0 + std::fabs(y1 - y0);
            }
        }
        if (!drawn++) u = iu, v = iv, mirror = mir;
    }
};
}  // namespace

// T146 (Milestone 209, PHASE2.md T146, the user's pick 2026-12-20: panel B of summary/t146_float_mockup_compare.png): FLOAT IS SHOWN IN BATTLE.
// Float = BTLACT +0xb4 bit 0x2000 (SetMagicStatus @ 0x3a3338, SetBtlEnemyParam @ 0x39b3b8); no Android draw reads it. i-mode's class c
// b(Graphics) (bytecode 163..584) draws, for an actor it shows (not +0xb4 & 0xc0: KO / stone), btl_system (16, 51) 16 x 2 at (the picture
// box's left, its bottom - 3 i-mode px) for a floating party member. The port: that strip, behind the member at its unraised place, the
// member drawn 4 i-mode px (8 Android px) higher (the raise is the user's choice, not i-mode's), and i-mode's wing (icon_all 48,0, 8 x 8:
// class c's table pairs 0x2000 with icon cell 6) a mark in T141's buff cycle. Read only: no state is written; the target cursor, damage
// numbers and effects keep the verified places. settings.float_shown (default on; FFD_ORIGINAL=1 clears it). FFD_FLOAT_LOG=1: a line
// "float <actor> <tick> <+0xb4 word> <raised> <box x0 y0 x1 y1 unraised> <drawn box> <strip x y | -1 -1>" per drawn party member and frame
// (tools/check_t146.py). Canaries FFD_T146_CANARY=noraise / nostrip / nowing / nomirror.
// PARITY: ENHANCEMENT (Milestone 209, T146) read only: the actor floats and the setting shows it
static bool FloatShown(const GameCore &game, const uint8_t *act) {
    if (!act || !game.assets().settings.float_shown) return false;
    const int32_t s = ability::S32(act + 0xb4);
    return (s & 0x2000) && !(s & 0xc0);
}
// PARITY: ENHANCEMENT test switch (T146's canaries)
static bool T146Canary(const char *part) {
    static const char *const c = std::getenv("FFD_T146_CANARY");
    return c && !std::strcmp(c, part);
}
constexpr int32_t kWingMark = 0x1000;  // (T146) the wing's id among T141's buff marks (no Android icon has it)

// PARITY: GLUE-ADAPTER the battle actor from the verified state: its sprite object (BTLACT [+0x648]) drawn by the VERIFIED
// MtxObjCtrl::Draw (mtx::ObjDraw on a copy: it restores what it changes) through ActorGfx, under BattleDraw's
// back-attack mirror (the weapon is the verified effect's). The draw-state check compares the drawn
// image region and mirror with the frame MtxAnmData::Draw's walk picks and the animator's flip (+0x60).
bool BattleSystem::DrawActorAnime(GameCore &game, size_t i, float alpha) const {
    if (!live_ || !btl_) return false;
    const int k = BtlSlot(i);
    if (k < 0) return false;
    LiveBtlHooks &h = *live_;
    const uint8_t *act = btl_->Act(k);
    const uint64_t oa = Get64(act + 0x648);
    uint8_t *o = h.P(oa, mtx::kObjSize);
    if (!o || !o[0x19]) return false;
    const uint8_t *an = o + 0x70;
    // An anime (type 0) needs its data; a one-image animator (type 1: the monsters, Milestone 96's CopyAnimeData)
    // draws its image list's first texture.
    if (an[0x20] == 0 ? !Get64(an + 0xa0) : an[0x20] != 1) return false;
    const render::Viewport &v = game.view();
    const float ox = std::floor(v.safe_x), oy = std::floor(v.safe_y);
    const size_t oi = static_cast<size_t>((oa - kObjBase) / kObjSize);
    float ix = 0.f, iy = 0.f;  // the render interpolation between the last two ticks' positions
    if (2 * oi + 1 < obj_prev_.size()) {
        float cx, cy;
        std::memcpy(&cx, o + 0xb8, 4);
        std::memcpy(&cy, o + 0xbc, 4);
        ix = (obj_prev_[2 * oi] - cx) * (1.f - alpha);
        iy = (obj_prev_[2 * oi + 1] - cy) * (1.f - alpha);
        if (interp::Enabled() && !paused_) {
            const std::string ch = "actor#" + std::to_string(oi);
            interp::Sample(ch + ".x", cx + ix, obj_prev_[2 * oi], cx);
            interp::Sample(ch + ".y", cy + iy, obj_prev_[2 * oi + 1], cy);
        }
    }
    ActorGfx g;
    const float sx = draw_mirror_ ? -1.f : 1.f;
    g.m.a = sx;
    g.m.c = ox + draw_tx_ + sx * ix;
    {  // T36: the actor's shift by its drawn place (a member: the whole offset; an enemy: none)
        float cx;
        std::memcpy(&cx, o + 0xb8, 4);
        g.m.c += t36_.Dx(draw_tx_ + sx * (cx + ix), k < 5 ? t36::kParty : t36::kEnemy);
    }
    g.m.f = oy + iy;
    g.drop_flip = std::getenv("FFD_DRAW_CANARY") != nullptr;
    g.alpha = 1.f;  // (a dying monster: the palettes, its animator's visible byte and the particles do it all)
    g.texture = [&h](uint64_t t) -> const LoadedTexture * {
        if (t < kTexBase) return nullptr;
        const uint64_t slot = (t - kTexBase) / kTexRec;
        return slot < static_cast<uint64_t>(kTexSlots) ? h.chara_tex[slot] : nullptr;
    };
    g.logic = [&h](uint64_t t) -> std::pair<int, int> {
        if (t < kTexBase) return {0, 0};
        const uint64_t slot = (t - kTexBase) / kTexRec;
        return slot < static_cast<uint64_t>(kTexSlots) ? h.tex_logic[slot] : std::pair<int, int>{0, 0};
    };
    g.colours = [&h, alpha](uint64_t t) { return h.TexColorsOf(t, alpha); };
    // (T146: a floating member -- its unraised box measured first (nothing drawn), i-mode's strip there, then the member 8 px higher)
    static const bool float_log = std::getenv("FFD_FLOAT_LOG") != nullptr;
    const bool floating = k < 5 && FloatShown(game, act);
    float ubox[4] = {0.f, 0.f, 0.f, 0.f}, strip[2] = {-1.f, -1.f};
    bool measured = false;
    if (floating) {
        const ActorGfx::M keep = g.m;
        g.measure = true;
        std::vector<uint8_t> mc(o, o + mtx::kObjSize);
        mtx::ObjDraw(h.anm_mem, g, mc.data());
        measured = g.drawn > 0;
        std::copy(g.box, g.box + 4, ubox);
        g.measure = false, g.drawn = 0, g.u = g.v = -1, g.mirror = false, g.px0 = g.py0 = 0.f, g.m = keep, g.st.clear();
        const render::Texture *bs = syspic::SheetArt(game.assets(), 1);
        if (measured && bs && !T146Canary("nostrip")) {
            strip[0] = render::SnapPx(ubox[0]), strip[1] = render::SnapPx(ubox[3] - 6.f);  // (the box's left, its bottom - 3 i-mode px)
            if (draw_mirror_ && T146Canary("nomirror")) strip[0] = render::SnapPx(2.f * ox + draw_tx_ - ubox[2]);  // (T161: as if there were no back attack)
            render::DrawSpriteRegion(*bs, render::Rect{16, 51, 16, 2}, strip[0], strip[1], 2.f, false, {1.f, 1.f, 1.f, 1.f});
        }
        if (!T146Canary("noraise")) g.m.f -= 8.f;  // (4 i-mode px higher)
    }
    const ActorGfx::M anchor = g.m;
    std::vector<uint8_t> copy(o, o + mtx::kObjSize);
    mtx::ObjDraw(h.anm_mem, g, copy.data());
    static const bool t160_log = std::getenv("FFD_T160_LOG") != nullptr;
    if (t160_log && g.drawn) {  // (tools/check_t160.py: the actor's drawn anchor and box, its verified place and the marks' offsets)
        float c[4];
        std::memcpy(c, o + 0xb8, 4), std::memcpy(c + 1, o + 0xbc, 4), std::memcpy(c + 2, o + 0xc4, 4), std::memcpy(c + 3, o + 0xc8, 4);
        // (the place at the tick itself: the marks are not moved between two ticks)
        const float at = draw_tx_ + sx * c[0], px = ox + at + t36_.Raw(at), py = oy + c[1] + (anchor.f - oy - iy);
        std::printf("t160 actor %d %d %.1f %.1f %.1f %.1f %.1f %.1f %.1f %.1f %.1f %.1f %d %d %d\n", age_, k, c[0], c[1], c[2], c[3], px, py, g.box[0], g.box[1], g.box[2],
                    g.box[3], draw_mirror_ ? 1 : 0, ability::S32(o + 0x40) & 1, ix != 0.f || iy != 0.f ? 1 : 0);
    }
    if (float_log && k < 5 && g.drawn) {
        if (!floating) std::copy(g.box, g.box + 4, ubox);
        std::printf("float %d %d 0x%x %d %.1f %.1f %.1f %.1f %.1f %.1f %.1f %.1f %.1f %.1f\n", k, age_, static_cast<unsigned>(ability::S32(act + 0xb4)),
                    floating ? 1 : 0, ubox[0], ubox[1], ubox[2], ubox[3], g.box[0], g.box[1], g.box[2], g.box[3], strip[0], strip[1]);
    }
    if (interp::Enabled() && !paused_ && g.drawn && 2 * oi + 1 < obj_prev_.size()) {
        // B7: the drawn (snapped) position steps evenly inside a tick (window px; no camera in battle).
        float cx, cy;
        std::memcpy(&cx, o + 0xb8, 4);
        std::memcpy(&cy, o + 0xbc, 4);
        const float k = v.scale > 0.f ? v.scale : 1.f;
        interp::ScreenPos("actor#" + std::to_string(oi), g.px0 * k, g.py0 * k, 0.f, 0.f,
                          sx * (cx - obj_prev_[2 * oi]) * k, (cy - obj_prev_[2 * oi + 1]) * k, 0.f, 0.f, false, true);
    }
    // The draw-state check (every drawn frame): the expected region / mirror from the verified state. (Milestone 159, T33: MtxAnmCtrl::Draw
    // scales by +0x78 and +0x68 after the flip -- a negative x there mirrors again: Flee's turn, t33_c29 -- so the scales' signs count too.)
    float sx78, sx68;
    std::memcpy(&sx78, an + 0x78, 4);
    std::memcpy(&sx68, an + 0x68, 4);
    const bool scale_mirror = (sx78 < 0.f) != (sx68 < 0.f);
    if (an[0x20] == 1 && an[0x1e] && h.AnmAt(Get64(an + 0x28), 8) &&
        g.texture(Get64(h.AnmAt(Get64(an + 0x28), 8)))) {
        // The one-image draw-state check (Milestone 96: the monsters): the region (+0x38 / +0x3c) and the mirror
        // (the animator's flip +0x60 under BattleDraw's back-attack mirror).
        const bool want_mirror = (((ability::S32(an + 0x60) & 1) != 0) != scale_mirror) != draw_mirror_;
        ++draw_checks_;
        ++draw_monsters_;
        if (want_mirror) ++draw_flipped_;
        float fu, fv;
        std::memcpy(&fu, an + 0x38, 4);
        std::memcpy(&fv, an + 0x3c, 4);
        if (g.drawn < 1 || g.u != static_cast<int>(fu) || g.v != static_cast<int>(fv) || g.mirror != want_mirror) {
            if (draw_bad_++ < 8)
                std::printf("battle: draw-check MISMATCH monster %d: drew %d image(s) (%d,%d)%s, state (%d,%d)%s\n", k,
                            g.drawn, g.u, g.v, g.mirror ? " mirrored" : "", static_cast<int>(fu), static_cast<int>(fv),
                            want_mirror ? " mirrored" : "");
        }
    }
    const mtx::AnmShown shown = mtx::AnmShownState(h.anm_mem, an);
    if (shown.visible && shown.frame >= 0) {
        const uint8_t *d = an + 0xa0;
        const uint8_t *fr = h.AnmAt(Get64(d + 0x38) + 8 * static_cast<uint64_t>(shown.frame), 8);
        const int parts = fr ? ability::S16(fr + 2) : 0;
        if (parts >= 1) {
            const uint8_t *pt = h.AnmAt(Get64(d + 0x40) + 20 * static_cast<uint64_t>(ability::S32(fr + 4)), 20);
            const int cell = pt ? ability::S16(pt) : -1;
            const uint8_t *cl = cell >= 0 && cell < ability::S32(d + 0xc) ? h.AnmAt(Get64(d + 0x20) + 10 * static_cast<uint64_t>(cell), 10) : nullptr;
            const bool img_ok = cl && ability::S16(cl) >= 0 && ability::S16(cl) <= ability::S32(d + 0x10);
            if (img_ok && g.texture(Get64(Get64(an + 0x28) ? h.AnmAt(Get64(an + 0x28) + 8 * static_cast<uint64_t>(ability::S16(cl)), 8) : nullptr))) {
                const bool want_mirror =
                    ((((ability::S32(an + 0x60) & 1) != 0) != ((ability::S16(pt + 0xa) & 1) != 0)) != scale_mirror) != draw_mirror_;
                ++draw_checks_;
                if (want_mirror) ++draw_flipped_;
                if (g.drawn < 1 || g.u != ability::S16(cl + 2) || g.v != ability::S16(cl + 4) || g.mirror != want_mirror) {
                    if (draw_bad_++ < 8)
                        std::printf("battle: draw-check MISMATCH actor %d anime %d frame %d: drew %d image(s) (%d,%d)%s, state (%d,%d)%s\n",
                                    k, shown.anime, shown.frame, g.drawn, g.u, g.v, g.mirror ? " mirrored" : "",
                                    ability::S16(cl + 2), ability::S16(cl + 4), want_mirror ? " mirrored" : "");
                }
            }
        }
    }
    return true;
}

// PARITY: ENHANCEMENT the pad UI's drawing of window k's rows: text, selection and usable flags read from the VERIFIED menu store (the touch
// widgets' own drawing, MenuWidget::Draw, is out of scope)
void BattleSystem::DrawMenuList(GameCore &game, int k, float x, float y, float w, float hgt) const {
    if (!live_ || !btl_) return;
    const LiveBtlHooks &h = *live_;
    const render::BitmapFont &font = game.assets().font;
    const auto rows = h.Rows(k);
    if (rows.empty()) return;
    const uint8_t *win = h.P(h.StoreWin(k), 0x120);
    const int cols = std::clamp(win ? ability::S32(win + 0xa8) : 1, 1, 3);
    const int sel = h.Selection(k);
    const int n = static_cast<int>(rows.size());
    const int vis_rows = std::max(1, static_cast<int>((hgt - 16.f) / 26.f));
    const int top_row = std::clamp(sel / cols - vis_rows + 1, 0, std::max(0, (n + cols - 1) / cols - vis_rows));
    const float cw = (w - 16.f) / static_cast<float>(cols);
    for (int r = 0; r < vis_rows; ++r)
        for (int c = 0; c < cols; ++c) {
            const int i = (top_row + r) * cols + c;
            if (i >= n) break;
            const bool on = true;  // (a target row; the lists 0..2 / 5 are drawn by DrawCommandColumn / DrawBarList)
            const float rx = x + 10.f + cw * static_cast<float>(c), ry = y + 8.f + 26.f * static_cast<float>(r);
            // JobsMenuButton::Draw's hand: at the button's left edge, its middle, bobbing.
            if (i == sel) cursor::DrawListHand(game, rx - 12.f, ry + 8.f - 16.f, age_);
            std::string t = rows[static_cast<size_t>(i)].first;
            if (t.empty()) t = "-";
            t = t.substr(0, cols > 1 ? 16 : 12);
            while (cols > 2 && static_cast<float>(render::BitmapFont::TextWidth(t, kScale)) > cw - 24.f) t.pop_back();
            font.Draw(t, rx + 22.f, ry, kScale, !on ? kGrey : i == sel ? kGold : kWhite,
                      kShadow);
        }
}

// The original's own state for the command list being shown: BattleSceneDraw calls BattleMenuDraw (+0x6e0c, +0x6e0d, +0x6dfc == 2, no
// bottom message +0x7d78), not the target choice (+0x7c4c), page 1 with +0x6e30 <= 0 (BattleMenuDraw's case 1: the widget drawn).
// PARITY: ENHANCEMENT (Milestone 143, T22) a read of the VERIFIED draw's own conditions (BattleSceneDraw / BattleMenuDraw @ 0x388740)
bool BattleSystem::CommandOpen() const {
    if (!live_ || !btl_) return false;
    const uint8_t *B = btl_->b.data();
    return B[0x6e0c] && B[0x6e0d] && ability::S32(B + 0x6dfc) == 2 && !B[0x7d78] && !B[0x7c4c] && ability::S32(B + 0x6e18) == 1 &&
           ability::S32(B + 0x6e30) <= 0;
}

namespace {
constexpr float kRoom = 12.f;      // ROOM BETWEEN THE TEXTS: 6 i-mode pixels (one i-mode pixel = 2 x 2)
constexpr float kRowStep = 21.f;   // the bottom windows' own line step (DrawEnemyParamWindow's 0x15; the party's 0x69 / 5)
// (a letter of a cut name: the English font's cell; Milestone 221: the other fonts' full-width one)
// PARITY: ENHANCEMENT font helper
float LetterW() { return render::langfont::Tall() ? 20.f : 12.f; }
constexpr float kHandRoom = 34.f;  // the list hand's place left of its text (17 i-mode px: THE T26 STYLE's x - 17)
constexpr float kTriW = 16.f;      // icon_all's 8 x 8 arrows at 2 x 2 (the bar lists' up / down arrows' column)
constexpr float kTriTurnedW = 12.f, kTriTurnedH = 16.f;  // T27: icon_all's 8 x 6 triangle turned a quarter, at 2 x 2
constexpr float kTriBottom = 4.f;  // T27: its bottom above the window's 3-line bottom border (M156: the user's guide, 3 i-mode px lower)
constexpr float kGuideRoom = 6.f;  // Milestone 156: THE USER'S PICTURE (battle_bar_guide.gif): 3 i-mode px between texts and frames
constexpr float kShadowW = 2.f;    // the font's 1-px shadow (one i-mode px) right of a right-aligned text's ink
constexpr float kNumGap = 14.f;    // T28: the HP / MP / gauge columns' gap (7 i-mode px)
constexpr float kGaugeLen = 52.f;  // T117 (J3): the ATB gauge's length, 26 i-mode px (the guide's: MP column + 7 .. the text room)
constexpr float kGaugeMin = 32.f;  // ... never shorter than its two 3-px caps + 10 middle columns
constexpr float kGaugeCap = 6.f;   // ... its end caps (3 i-mode px each): the fill starts after the left one
// (Milestone 159, T33: the seven status marks at x + 14 k; the widest mark picture is 15 px (Barfire's): the last slot's ink needs 14 * 6 + 16,
// else it stood 5 px from the party window's right frame, TEXT ROOM wants 6 -- Res. Element's replay t33_c20 found it)
constexpr float kGuidePartyW = 268.f;  // T110 (M193): THE GUIDE's party window at 640 wide (battle_bar_guide.gif: x 372..640)
constexpr float kOptionA = 20.f;       // ... OPTION A: 10 i-mode px wider (the user's choice for names / numbers the guide cannot hold)
constexpr float kGuideCmdW = 202.f;    // ... the command window: the guide's 188 + 7 i-mode px to the left (every command whole)
constexpr float kShared = 6.f;     // T28: two neighbouring windows share their 3-line border (3 i-mode px)
constexpr float kBorder = 6.f;     // T28: i-mode's box's 3-line border; the room is counted inside it
constexpr float kBarTop = kFieldH;  // T29 (Milestone 152): the bar's top edge = the battlefield's end (0x110; was the window's 0x113)
// T29: the bar's top in the view, on the i-mode pixel grid at or above the field's end (never a black row between them). FFD_ROW_CANARY=band:
// the old top (check_row.py must fail).
// PARITY: ENHANCEMENT (Milestone 152, T29)
static float BarTopAt(float oy) {
    static const bool band = !std::strcmp(LiveBtlHooks::RowCanary(), "band");  // (T29's canary: M151's 0x113, the black band back)
    return std::floor((oy + (band ? 0x114 : kBarTop)) * 0.5f) * 2.f;
}
const render::Color kChosen{248.f / 255.f, 248.f / 255.f, 0.f, 1.f};  // the chosen row's yellow (MemberRow's 0xf8f800)
const render::Color kImodeGrey{128.f / 255.f, 128.f / 255.f, 128.f / 255.f, 1.f};  // i-mode's grey 808080
}  // namespace

// A command row's text: the list's own, Escape = system message 0:470 (the Run button's word); on = usable (Escape: IsEscapeOK, the
// original's own refusal state: CheckEscape answers "Cannot run!" where it is 0).
// PARITY: ENHANCEMENT (Milestone 143, T22) the pad UI's command texts
static std::string CommandText(GameCore &game, const std::vector<std::pair<std::string, int32_t>> &rows, const uint8_t *B,
                               const btl::Battle &bt, int32_t i, bool *on) {
    std::string t;
    *on = true;
    if (i < 0) {
        t = game.assets().Msg(470);  // "ESCAPE"
        for (size_t c = 1; c < t.size(); ++c) t[c] = static_cast<char>(std::tolower(static_cast<unsigned char>(t[c])));
        *on = btl::IsEscapeOK(bt) != 0;
    } else {
        t = rows[static_cast<size_t>(i)].first;
        const int id = ability::S32(B + 0x6e84 + 4 * static_cast<size_t>(std::clamp(i, 0, 63)));
        *on = id >= 0 && id < 0x100 && B[0x6f84 + static_cast<size_t>(id)];
    }
    return t.empty() ? std::string("-") : t;
}

// T29 (Milestone 152): ONE plan for every bottom window (enemy, commands, party, the lists in the bar), row k of every window on the same
// line. T117 (Milestone 191, the user's pick J3, "everything even"): ONE pitch for the rows of a window, a whole number of i-mode px, the
// same between every two rows (never the 11 / 11 / 10 / 11 that rounding the original's 21 gave): the largest pitch that keeps TEXT ROOM --
// the first row's digits (their ink) 3 i-mode px under the window's inside top, the last row's 3 above its inside bottom -- at most the
// verified step (0x69 / rows, floored to whole i-mode px) or 11 i-mode px; what is left split above / below (the block centred, the odd
// i-mode px below). n: the window's rows (5 for the enemy / command windows and the bar lists; the party window: the verified slots).
// *pad: the first text's offset under the 3-line border. FFD_ROW_CANARY=pitch: the third row 1 i-mode px down (MapY; check_row.py fails).
// PARITY: ENHANCEMENT (Milestone 152, T29; Milestone 191, T117 J3) the bottom windows' rows
// PARITY: ENHANCEMENT (Milestone 191, T117) the digits' first ink row under the text's top (Android px)
static float DigitInkTop() {
    int l = 0, t = 0, r = 0, b = 0;
    return render::BitmapFont::InkBox("0123456789", &l, &t, &r, &b) ? static_cast<float>(t) * kScale : 0.f;
}
// PARITY: ENHANCEMENT (Milestone 152, T29; Milestone 191, T117 J3) the plan above
static void RowPlan(float bar_h, int n, float *pad, float *out_step) {
    constexpr float kInk = 7.f * kScale;  // the digits' 7 rows
    const float avail = bar_h - 2.f * kBorder, free = avail - 2.f * kGuideRoom - kInk;
    n = std::max(1, n);
    const float cap = std::max(22.f, std::floor(static_cast<float>(0x69 / n) * 0.5f) * 2.f);
    float step = n > 1 ? std::floor(free / static_cast<float>(n - 1) * 0.5f) * 2.f : 0.f;
    step = std::clamp(step, 2.f, cap);
    const float extra = std::max(0.f, free - static_cast<float>(n - 1) * step);
    *pad = kGuideRoom + std::floor(extra * 0.25f) * 2.f - DigitInkTop();
    *out_step = n > 1 ? step : 20.f;
}
// Row k's offset from the first row: k steps, on the i-mode grid (floored to whole i-mode px).
// PARITY: ENHANCEMENT (Milestone 156)
static float RowOff(int k, float step) { return std::floor(static_cast<float>(k) * step * 0.5f) * 2.f; }
// The command window's rows that fit (the party / enemy rows' places) and their first row's offset from the bar's top.
// PARITY: ENHANCEMENT (Milestone 151, T28) the command window's rows
// (Milestone 159, T33: the last row shown keeps TEXT ROOM's 3 i-mode px above the bottom border, descenders included -- at 640 x 400 a
//  fifth row of column 1 ("Riposte", the biggest list t33_big) had none; the column scrolls instead.)
static int CommandRowsShown(float bar_h, float room, float *first, float *step) {
    (void)room;
    float pad = 0.f;
    RowPlan(bar_h, 5, &pad, step);
    *first = kBorder + pad;
    return std::max(1, static_cast<int>((bar_h - kBorder - kGuideRoom - 18.f - *first) / *step) + 1);
}

// PARITY: ENHANCEMENT (Milestone 195, PHASE2.md T132) THE COMMAND WINDOW ONLY AS WIDE AS ITS COMMANDS NEED: when a member's command
// list opens (a new turn: another member, or its list opened again), the window's width is decided from THAT member's own list -- every
// command of both columns (every page: paging never moves it), each as DrawCommandColumn draws it (its text and the shadow; on a row that
// can meet the triangle, the triangle and its room too) -- left frame + room + the hand + the widest + TEXT ROOM (6 i-mode px) + right
// frame; it stays for the whole turn (sub-lists, target choice) and while no list is open, and changes only when the next turn's list
// opens (T110's no-bounce rule, per turn). Before the fight's first list: the narrowest ("Attack"). The enemy window takes the rest
// (Layout). FFD_ROW_CANARY=cmdwide: M193's fixed width (the game's longest command); =cmdtight: one letter too narrow (a command
// clipped); =cmdbounce: 2 i-mode px wider while the hand is on an odd row (the width moving inside a turn) -> check_row.py "cmdfit" fails.
float BattleSystem::CommandFit(GameCore &game, float bar_h, float room) const {
    const auto width = [](const std::string &t) { return static_cast<float>(render::BitmapFont::TextWidth(t, kScale)); };
    const auto frame = [&](float widest) { return std::ceil((2.f * kBorder + room + kHandRoom + widest + kRoom) * 0.5f) * 2.f; };
    const bool open = CommandOpen();
    if (open && live_ && btl_) {
        uint64_t ap = 0;
        std::memcpy(&ap, btl_->b.data() + 0x6e20, 8);
        const int actor = ap ? btl_->ActorOf(ap) : -1;
        if (!cmd_fit_open_ || actor != cmd_fit_actor_) {
            const auto rows = live_->Rows(0);
            const auto cols = live_->CommandColumns(static_cast<int32_t>(rows.size()));
            float first = 0.f, step = 0.f;
            const int shown = CommandRowsShown(bar_h, room, &first, &step);
            const float tri_top = bar_h - kBorder - kTriBottom - kTriTurnedH;
            float widest = width("Attack") + kShadowW;
            for (const auto &c : cols) {
                const int n = static_cast<int>(c.size());
                for (int j = 0; j < n; ++j) {
                    bool on = false;
                    const float tw = width(CommandText(game, rows, btl_->b.data(), *btl_, c[static_cast<size_t>(j)], &on)) + kShadowW;
                    const int low = std::min(j, shown - 1);  // (the lowest row it can be drawn on: THE SCROLL RULE keeps it in 0..shown-1)
                    const bool tri = first + RowOff(low, step) + 18.f > tri_top;
                    widest = std::max(widest, tw + (tri ? kTriTurnedW + room : 0.f));
                }
            }
            if (!std::strcmp(LiveBtlHooks::RowCanary(), "cmdtight")) widest -= 12.f;
            const float w = frame(widest);
            if (actor != cmd_fit_actor_ || w != cmd_fit_w_) ++cmd_fit_seq_;
            cmd_fit_actor_ = actor, cmd_fit_w_ = w, cmd_fit_widest_ = widest;
        }
    }
    cmd_fit_open_ = open;
    float w = cmd_fit_w_ > 0.f ? cmd_fit_w_ : frame(width("Attack") + kShadowW);
    if (!std::strcmp(LiveBtlHooks::RowCanary(), "cmdbounce") && open && live_ && (live_->Selection(0) & 1)) w += 4.f;
    return w;
}

// T27: i-mode's triangle, icon_all (80,0,8,6) black with the white outline / (64,0,8,6) white with the black outline (sysimg0 0:7 / 0:6's
// i-mode drawing), turned a quarter at draw time: right = clockwise, left = counter-clockwise; (x, y) the turned picture's top left.
// PARITY: ENHANCEMENT (Milestone 151, T27) the turned triangle
static void DrawTurnedTriangle(GameCore &game, bool black, bool right, float x, float y) {
    const render::Texture *icons = syspic::SheetArt(game.assets(), 0);
    const render::Rect cell{black ? 80 : 64, 0, 8, 6};
    const float drawn[4] = {static_cast<float>(cell.x), 0.f, 8.f, 6.f};  // (its drawing in icon_all: sys_cells.txt's 0:7 / 0:6)
    syspic::Note(0, black ? render::Rect{192, 2, 32, 11} : render::Rect{160, 2, 32, 11}, icons != nullptr, drawn);
    if (!icons) return;
    const float cx = x + kTriTurnedW * 0.5f, cy = y + kTriTurnedH * 0.5f;
    render::PushRotateAbout(cx, cy, (right ? 1.f : -1.f) * 1.5707963267948966f);
    render::DrawSpriteRegion(*icons, cell, cx - 8.f, cy - 6.f, 2.f, false, {1.f, 1.f, 1.f, 1.f});
    render::PopTransform();
}

// PARITY: ENHANCEMENT (Milestone 142 / 143, PHASE2.md T22; Milestone 151, T27 / T28) the command window's rows: one column at a time
// (Left / Right switch), the bottom windows' own line step (0x15) from `room` under the top edge, as many as fit above the view's bottom,
// the hand's row kept in sight; the list's own texts and greying; the chosen row black with its yellow copy 1 up-left (as MemberRow's
// acting name) and the hand 34 left. T27: the triangle at the window's BOTTOM RIGHT inside the frame (right edge = the text room's right
// edge, bottom 2 i-mode px above the bottom border), the same place in both columns, pointing right on column 1 and left on column 2,
// alternating black (icon_all 80) / white (64) every 8 ticks on the battle's page-mark clock (BottomMsgDraw's 0x95 period, +0x7dbc).
// FFD_ROW_LOG lines "rowtext" / "tri <clock> <black> <column> x y w cell turn" (tools/check_row.py).
void BattleSystem::DrawCommandColumn(GameCore &game, float x, float y0, float w, float bottom) const {
    if (!live_ || !btl_) return;
    const LiveBtlHooks &h = *live_;
    const uint8_t *B = btl_->b.data();
    const render::BitmapFont &font = game.assets().font;
    const auto rows = h.Rows(0);
    const int32_t cnt = static_cast<int32_t>(rows.size());
    if (cnt < 1) return;
    const auto cols = h.CommandColumns(cnt);
    const auto at = h.CommandPlace(cnt, h.Selection(0));
    const auto &col = cols[static_cast<size_t>(at.first)];
    const float room = row_room_, bar_top = BarTopAt(y0);
    float rel = 0.f, step = kRowStep;
    const int shown = CommandRowsShown(bottom - bar_top, room, &rel, &step);
    const float first = bar_top + rel;  // (T29: the first text `pad` under the top edge: its hand, 8 higher, inside the frame)
    const int n = static_cast<int>(col.size());
    int &top_now = cmd_top_[at.first & 1];  // (Milestone 188: the scroll rule -- the margin on the way up only)
    top_now = std::clamp(padlist::ViewTop(top_now, at.second, shown, n), 0, std::max(0, n - shown));
    const int top = top_now;
    static const bool log = std::getenv("FFD_ROW_LOG") != nullptr;
    static const char *canary = std::getenv("FFD_ROW_CANARY");
    const float tx = x + kBorder + room + kHandRoom;
    for (int r = 0; r < shown && top + r < n; ++r) {
        const int32_t i = col[static_cast<size_t>(top + r)];
        bool on = true;
        const std::string t = CommandText(game, rows, B, *btl_, i, &on);
        const bool sel = top + r == at.second;
        const float ry = first + RowOff(r, step);
        // (T110, Milestone 191: the command window's width is fixed (Layout); a text longer than its room -- `room` inside the right frame,
        //  left of the triangle on the rows beside it -- is clipped there, the chosen one scrolled: T105's one rule)
        const float tri_top = bottom - kBorder - kTriBottom - kTriTurnedH;
        const float right = x + w - kBorder - room - (ry + 18.f > tri_top ? kTriTurnedW + room : 0.f);
        const float tw = static_cast<float>(render::BitmapFont::TextWidth(t, kScale)) + kShadowW;
        const bool clip = tw > right - tx;
        const float off = clip && sel ? std::floor(textroom::Marquee(tw, right - tx, textroom::Since(t, tx, ry, (static_cast<double>(age_) + game.clock().fraction()) / 30.0)) * 0.5f) * 2.f : 0.f;  // (T138)
        if (sel) cursor::DrawListHand(game, tx - kHandRoom, ry - 8.f, age_);
        if (clip) textroom::ClipBegin(game.window_height(), game.view(), tx - 2.f, ry, right - tx + 2.f);  // (the yellow copy's column)
        if (sel) {
            font.Draw(t, tx - off, ry, kScale, render::Color{0.f, 0.f, 0.f, 1.f}, kShadow);
            // (M156: one i-mode px up-left, as the guide's "Attack"; M193: in a bar shorter than the guide's -- rows 9 i-mode px apart --
            //  left only, T57 (a)'s rule of the bar lists: one px up it lay on the row above's descender, "F-Ability" / "Item")
            font.Draw(t, tx - off - 2.f, ry - (row_step_ < 19.5f && !textroom::Canary("short") ? 0.f : 2.f), kScale, kChosen, kShadow);
        } else {
            font.Draw(t, tx, ry, kScale, on ? kWhite : kImodeGrey, kShadow);
        }
        if (clip) textroom::ClipEnd();
        if (log) std::printf("rowtext C %.0f %.0f %d %s %s%s\n", tx, ry - y0, clip ? static_cast<int>(right - tx - kShadowW) : render::BitmapFont::TextWidth(t, kScale),
                             on ? "on" : "grey", t.c_str(), clip ? " (clipped)" : "");  // (T110: a clipped text's drawn width)
    }
    {  // the triangle (column 2, Defend / Change / Escape, always exists: CommandColumns)
        const int32_t clock = ability::S32(B + 0x7dbc);
        bool black = ((clock >> 3) & 1) == 0;
        if (canary && !std::strcmp(canary, "tri")) black = true;
        const float ax = x + w - kBorder - room - kTriTurnedW, ay = bottom - kBorder - kTriBottom - kTriTurnedH;
        const bool right = at.first == 0;
        DrawTurnedTriangle(game, black, right, ax, ay);
        if (log) std::printf("tri %d %d %d %.0f %.0f %.0f %d %s\n", clock, black ? 1 : 0, at.first, ax, ay - y0, kTriTurnedW, black ? 80 : 64, right ? "cw" : "ccw");
    }
}

// The auto-player's next key to use `item` on the party from the acting member's menu (STEP 6 (b), Milestone 219): down to Item, down the
// list to it, Confirm for the target the item offers, or on member `who` of the target window. -1: no menu open.
// PARITY: ENHANCEMENT test accessor
int BattleSystem::AutoItemKey(int item, int who) const {
    if (!live_ || !btl_) return -1;
    const uint8_t *B = btl_->b.data();
    if (!B[0x6e0d]) return -1;
    if (B[0x7c4c]) {
        uint64_t ap;
        std::memcpy(&ap, B + 0x6e20, 8);
        const int of = btl_->ActorOf(ap);
        const uint8_t *a = of >= 0 ? btl_->Act(of) : nullptr;
        const int k = a ? std::clamp(ability::S32(a + 0x478), 0, 2) + 3 : 3;
        const auto rows = live_->Rows(k);
        const auto want = std::find_if(rows.begin(), rows.end(), [&](const auto &r) { return who >= 0 && r.second == who; });
        if (std::getenv("FFD_AUTO_DEBUG") && who >= 0) {
            std::printf("auto: target of %d for %d: kind %d", item, who, ability::S32(B + 0x7c54));
            for (int q = 3; q < 8; ++q) {
                std::printf(" | %d sel %d:", q, live_->Selection(q));
                for (const auto &r : live_->Rows(q)) std::printf(" %s=%d", r.first.c_str(), r.second);
            }
            std::printf(" (k %d)\n", k);
        }
        return static_cast<int>(want == rows.end() || want - rows.begin() == live_->Selection(k) ? Key::Confirm : Key::Down);
    }
    const int32_t page = ability::S32(B + 0x6e18);
    if (page == 1) {
        const int32_t sel = live_->Selection(0);
        const int32_t id = sel >= 0 && sel < 64 ? ability::S32(B + 0x6e84 + 4 * static_cast<size_t>(sel)) : -1;
        return static_cast<int>(id == 2 ? Key::Confirm : Key::Down);
    }
    if (page != 3) return static_cast<int>(Key::Cancel);
    for (const int k : {1, 2}) {
        const uint8_t *w = live_->P(live_->StoreWin(k), 0x120);
        if (!w || live_->Rows(k).empty()) continue;
        const int32_t x = live_->Selection(k) - (w[0xb8] ? ability::S32(w + 0xa8) : 0);
        int32_t n = 0, at = -1;
        for (; n < 0x280 && ability::S32(B + 0x6fcc + 4 * static_cast<size_t>(n)) >= 1; ++n)
            if (ability::S32(B + 0x6fcc + 4 * static_cast<size_t>(n)) == item) at = n;
        if (at >= 0) return static_cast<int>(x == at ? Key::Confirm : (at - x + n) % n <= n / 2 ? Key::Down : Key::Up);  // (the list goes round)
    }
    return static_cast<int>(Key::Cancel);
}

// PARITY: ENHANCEMENT (Milestone 144, PHASE2.md T22 / T21) THE SUB-MENUS IN THE BAR: window k's list (2 spells / abilities, 3 items, 4 / 5
// the hands) drawn inside the bottom bar, left of the party window (x .. x + w, the bar's top 0x113 .. the view's bottom), never above it.
// Line 1: the help line, the VERIFIED DrawSkillInfoWindow's text of the chosen entry (bar_help_), wrapped to the window and shown a line
// at a time (64 ticks each, the battle's clock +0x7dbc). Below: the entries the original lists (its own texts, greying +0x79cc, order),
// one column, two where every name and its number fit at full length; the number: a spell's cost (its record's +0x19, the value the
// skill info shows) or the bag's count of an item. As many rows as fit (the bottom windows' line step 0x15); the hand's row kept in
// sight, i-mode's up / down arrows (icon_all 64 / 72 white, 80 / 88 black, blinking with the triangle's period) where rows are hidden.
// The hands' window (pages 4 / 5): rows R-Hand / L-Hand (system messages 0:74 / 0:75) with what each holds (MEMBER_STATUS +0x4e / +0x50),
// the hand on the original's hand (+0xb0); a hand's list: the held item, then the verified window 5's entries.
// FFD_ROW_LOG lines "rowwin W S", "rowtext S", "bar", "arrow" (tools/check_row.py); FFD_ROW_CANARY=above draws the help line one row
// above the bar's top edge.
void BattleSystem::DrawBarList(GameCore &game, int k, float x, float top, float w, float bottom, float oy) const {
    if (!live_ || !btl_ || !btl_->g) return;
    LiveBtlHooks &h = *live_;
    const uint8_t *B = btl_->b.data();
    const ability::GameState &g = *btl_->g;
    const render::BitmapFont &font = game.assets().font;
    static const bool log = std::getenv("FFD_ROW_LOG") != nullptr;
    const bool above = !std::strcmp(LiveBtlHooks::RowCanary(), "above");
    const auto tw = [](const std::string &t) { return static_cast<float>(render::BitmapFont::TextWidth(t, kScale)); };
    if (!std::strcmp(LiveBtlHooks::RowCanary(), "field")) top -= 150.f, bottom -= 150.f;  // (T33's canary: the list opened over the field)
    DrawWindow(x, top, w, bottom - top);
    if (log) std::printf("rowwin W S %.0f %.0f %.0f\n", x, w, static_cast<float>(game.view().vw));
    const auto text = [&](const std::string &t, float tx, float ty, bool on, bool chosen) {
        if (chosen) {
            // (T57 (a), Milestone 173: a bar shorter than the guide's -- the 640 x 384 view, rows 9 i-mode px apart -- has no row for the
            //  yellow copy's i-mode px up: it would lie on the help line above; there the copy moves left only. The guide's sizes keep it.)
            const float up = row_step_ < 19.5f && !textroom::Canary("short") ? 0.f : 2.f;  // (canary: the old copy)
            font.Draw(t, tx, ty, kScale, render::Color{0.f, 0.f, 0.f, 1.f}, kShadow);
            font.Draw(t, tx - 2.f, ty - up, kScale, kChosen, kShadow);
        } else {
            font.Draw(t, tx, ty, kScale, on ? kWhite : kImodeGrey, kShadow);
        }
        if (log) std::printf("rowtext S %.0f %.0f %.0f %s\n", tx, ty - oy, tw(t), t.c_str());
    };
    const float left = x + kBorder + row_room_, right = x + w - kBorder - row_room_;
    // (T29: the help line on the bottom row's first line, the entries on its next lines: level with the party's rows)
    const float help_y = (above ? top - kRowStep : top + kBorder + row_pad_), y0 = top + kBorder + row_pad_ + RowOff(1, row_step_);
    // (row r of the list = the party's row r + 1, on the i-mode grid: Milestone 156)
    const auto RY = [&](int r) { return top + kBorder + row_pad_ + RowOff(r + 1, row_step_); };
    const int32_t clock = ability::S32(B + 0x7dbc);
    // (C2 "handover", Milestone 190: the help line starts at the entries' text column, right of the hand's -- the hand of the first
    //  entry, 5 i-mode px above its text, touched the help line's letters; FFD_C2_CANARY=bathelp: at the frame's room again)
    static const bool help_canary = [] { const char *c = std::getenv("FFD_C2_CANARY"); return c && std::string(c) == "bathelp"; }();
    const float help_x = help_canary ? left : left + kHandRoom;
    // (C2, M190: in a list of two columns the help line wraps at the first column's end -- the second column's hand on the first row
    //  touched its letters; its lines take turns as before)
    const auto draw_help = [&](float help_right) {  // the help line
        std::vector<std::string> lines;
        std::string line;
        const bool anywhere = lang::BreakAnywhere();
        if (anywhere) lines = lang::Wrap(bar_help_, help_right - help_x);
        const std::string help = lang::Glue(bar_help_);
        for (size_t at = 0; at < help.size() && !anywhere;) {
            const size_t end = std::min(help.find_first_of(" \n", at), help.size());
            const std::string word = help.substr(at, end - at);
            if (!line.empty() && tw(line + " " + word) > help_right - help_x) lines.push_back(line), line.clear();
            if (!word.empty()) line += (line.empty() ? "" : " ") + word;
            if (end < help.size() && help[end] == '\n' && !line.empty()) lines.push_back(line), line.clear();
            at = end + 1;
        }
        if (!line.empty()) lines.push_back(line);
        if (!std::strcmp(LiveBtlHooks::RowCanary(), "midword")) {  // (M193's canary: the pages cut by letters, "single/al" -> check_row.py fails)
            lines.clear();
            for (size_t at = 0; at < bar_help_.size();) {
                size_t len = 1;
                // (M195: at M193's page width, the first column's -- at T131's full width the letter cut met spaces by chance)
                while (at + len < bar_help_.size() && tw(bar_help_.substr(at, len + 1)) <= (help_right - help_x) * 0.5f) ++len;
                lines.push_back(bar_help_.substr(at, len)), at += len;
            }
        }
        if (lines.empty()) return;
        // (T138, Milestone 197: the pages from the first when the help text comes -- the battle's clock counted from that tick)
        const int32_t since = lines.size() > 1 ? static_cast<int32_t>(textroom::Since(bar_help_, help_x, help_y, static_cast<double>(clock))) : 0;
        const std::string &page = lines[static_cast<size_t>((since / 64) % static_cast<int32_t>(lines.size()))];
        text(page, help_x, help_y, true, false);
        if (log) {  // (M193: each page ends at a whole word -- the character after it in the help text: a space, a line end or none)
            const size_t at = bar_help_.find(page);
            const int next = at == std::string::npos || at + page.size() >= bar_help_.size() ? -1 : static_cast<unsigned char>(bar_help_[at + page.size()]);
            const int prev = at == std::string::npos || at == 0 ? -1 : static_cast<unsigned char>(bar_help_[at - 1]);
            std::printf("rowhelp %d %d %.0f %.0f %s\n", prev, next, help_x, help_right, page.c_str());
        }
    };
    // (Milestone 166, TEXT ROOM: the rows whose whole ink -- the descenders and the 1-px shadow: "Ag"'s cell rows + 1 -- keeps the guide's
    // 3 i-mode px above the bottom frame; the letter height of before (18) let a descender ("Sleep", "Firaga") touch it on the 4th row)
    int ink_l = 0, ink_t = 0, ink_r = 0, ink_b = 11;
    render::BitmapFont::InkBox("Ag", &ink_l, &ink_t, &ink_r, &ink_b);
    const float ink = static_cast<float>(ink_b + 2) * kScale;
    int fit = 0;
    while (fit < 64 && RY(fit) + ink + kGuideRoom <= bottom - kBorder) ++fit;
    fit = std::max(1, fit);
    const int32_t page = ability::S32(B + 0x6e18);
    const uint8_t *act = h.MenuAct();
    const uint8_t *el = h.P(h.Ptr(0x6e68), 0xb8);
    const int32_t hand = el ? ability::S32(el + 0xb0) & 1 : 0;
    const int32_t who = act ? ability::S32(act + 0x10) : -1;
    const uint8_t *mem = who >= 0 && who < ability::kRosterSize ? g.roster[static_cast<size_t>(who)].data() : nullptr;
    const auto held = [&](int32_t hh) { return mem ? static_cast<int32_t>(ability::S16(mem + 0x4e + 2 * static_cast<size_t>(hh))) : 0; };
    const auto hand_text = [&](int32_t hh, std::string *label, std::string *item) {
        *label = std::string(game.assets().Msg(74 + hh));
        const int32_t id = held(hh);
        *item = id >= 1 ? game.assets().PairName(6, id) : std::string("-");
    };
    const float lw = std::max(tw(std::string(game.assets().Msg(74))), tw(std::string(game.assets().Msg(75))));
    if (k == 5 && h.hands == 0) {  // the hands' window: the two hands
        draw_help(right);
        for (int32_t hh = 0; hh < 2; ++hh) {
            std::string label, item;
            hand_text(hh, &label, &item);
            const float ry = RY(hh), tx = left + kHandRoom;
            const bool on = btl::MenuIsPartEquip(g, hh, h.MenuMember()), sel = hh == hand;
            if (sel) cursor::DrawListHand(game, left, ry - 8.f, age_);
            text(label, tx, ry, on, sel);
            text(item, tx + lw + kRoom, ry, on, sel);
        }
        if (log) std::printf("bar 5 %d 2 %d 0 1 1 0 %.0f %d\n", page, hand, bottom - oy, clock);
        h.bar_cols = 1, h.bar_shown = 2;
        return;
    }
    // The entries: the window's shown indexes (-100: the held item's row of a hand's list).
    const bool hand_list = k == 5;
    const auto v = h.BarView(k);
    std::vector<int32_t> ent;
    if (hand_list) ent.push_back(-100);
    ent.insert(ent.end(), v.begin(), v.end());
    const int n = static_cast<int>(ent.size());
    if (n < 1) return draw_help(right);
    const auto rows = h.Rows(k);
    const uint8_t *win = h.P(h.StoreWin(k), 0x120);
    const int32_t skip = win && win[0xb8] ? ability::S32(win + 0xa8) : 0;  // (the header row's cells before the list's entries)
    const int sel_p = hand_list ? h.hands_p : h.BarPos(k, v, h.Selection(k));
    const int head = hand_list ? 1 : h.BarHead(k, v);  // (a row of its own on top: the Equipment row, a hand's held item)
    struct Cell {
        std::string name, num;
        bool on = true;
    };
    std::vector<Cell> cells(static_cast<size_t>(n));
    for (int p = 0; p < n; ++p) {
        Cell &c = cells[static_cast<size_t>(p)];
        const int32_t i = ent[static_cast<size_t>(p)];
        if (i == -100) {
            std::string label, item;
            hand_text(hand, &label, &item);
            c.name = label + " " + item;
            c.on = act && ability::S32(act + 0x164 + 4 * static_cast<size_t>(hand)) >= 1;
        } else {
            const int32_t id = i < static_cast<int32_t>(rows.size()) ? rows[static_cast<size_t>(i)].second : -1;
            c.name = i < static_cast<int32_t>(rows.size()) ? rows[static_cast<size_t>(i)].first : std::string();
            if (c.name.empty()) c.name = "-";
            const int32_t xi = i - skip;
            c.on = id == -2 || (xi >= 0 && xi < 0x280 && B[0x79cc + static_cast<size_t>(xi)]);
            if (page == 2 && id >= 1 && static_cast<size_t>(id) * 0x58 + 0x58 <= g.t->magic.size()) {
                const uint8_t *mg = &g.t->magic[static_cast<size_t>(id) * 0x58];
                if (static_cast<uint32_t>(mg[0x18]) - 1u < 2u) c.num = std::to_string(mg[0x19]);
            } else if (page != 2 && id >= 1 && id < ability::kMaxItems) {
                c.num = std::to_string(g.item_count[static_cast<size_t>(id)]);
            }
        }
    }
    // (M193: the arrows' column as wide as their cell -- sysanm's 32 px, i-mode's 15-px arrow centred in it; kTriW's 16 put the down
    //  arrow over the window's right frame: check_bar_outline.py)
    int32_t arrow_cell[4];
    MenuIconRect(game, 4, arrow_cell);
    const float rm = row_room_;  // (M193: the bar's room between texts -- the guide's 3 i-mode px, as between an enemy name and its count)
    const float ax = right - std::max(kTriW, static_cast<float>(arrow_cell[2])), cr = ax - rm;  // the arrows' column, the entries' right edge
    // (M195, PHASE2.md T133 -- REPLACES M193's two columns: ONE name per row in every bar list -- the hand at the left, the name at the
    //  name column, its number right-aligned at the number edge (the old right column's, `room` before the arrows' column); a name longer
    //  than its room is cut between two whole letters before its number, and ONLY the hovered one scrolls, a whole letter a step from when
    //  the hand came to it (M193's rule; at 640 wide no name of the game's lists needs it: FFD_ROW_NEEDS "rowlistlong"). The pad moves in
    //  one column (bar_cols = 1; the entries and what A picks are the verified window's as before). FFD_ROW_CANARY=twocol: M193's two
    //  columns; =allscroll: every cut row scrolls; =uncut: every name whole -> check_row.py / C2 fail.)
    const int dc = !std::strcmp(LiveBtlHooks::RowCanary(), "twocol") ? 2 : 1;
    float numw[2] = {0.f, 0.f};  // each column's widest number (its names' room ends there)
    for (int p = head; p < n; ++p)
        if (!cells[static_cast<size_t>(p)].num.empty()) numw[(p - head) % 2] = std::max(numw[(p - head) % 2], tw(cells[static_cast<size_t>(p)].num));
    const float col_w = (cr - left + rm) / static_cast<float>(dc);
    // (M195: FFD_BAR_TIGHT=1, a test switch -- every name's room 10 letters narrower: at 640 wide no name of the game is cut any more
    //  (rowlistnames), so block t193's directed runs cut them this way to keep the cut / hover scroll and its canaries checked)
    static const float tight = std::getenv("FFD_BAR_TIGHT") ? 120.f : 0.f;
    const auto name_room = [&](int c) { return col_w - rm - kHandRoom - (numw[c] > 0.f ? numw[c] + rm : 0.f) - kShadowW - tight; };
    const float head_room = cr - left - kHandRoom - kShadowW - tight;
    static bool listed = false;  // (M195, T133: FFD_ROW_NEEDS -- every item / spell / ability name of the game too long for this view's
    if (std::getenv("FFD_ROW_NEEDS") && !listed && dc == 1) {  //  one name column beside a three-digit number: the names that scroll)
        listed = true;
        const float room99 = col_w - rm - kHandRoom - tw("999") - rm - kShadowW;  // (a spell's cost up to three digits: "Full Cure 150")
        int all = 0, longn = 0;
        for (const gmain::NameOf of : {gmain::kOfItem, gmain::kOfMagic})
            for (const auto &nm : game.assets().names[static_cast<size_t>(of)]) {
                if (nm.empty() || nm[0].empty()) continue;
                ++all;
                if (tw(nm[0]) > room99) ++longn, std::printf("rowlistlong vw %.0f room %.0f '%s' %.0f\n", static_cast<float>(game.view().vw), room99, nm[0].c_str(), tw(nm[0]));
            }
        std::printf("rowlistnames vw %.0f room %.0f names %d long %d\n", static_cast<float>(game.view().vw), room99, all, longn);
    }
    const int total = head + (n - head + dc - 1) / dc;
    const auto row_of = [&](int p) { return p < head ? p : head + (p - head) / dc; };
    const auto first_of = [&](int r) { return r < head ? r : head + (r - head) * dc; };  // a grid row's first entry
    const int64_t key = static_cast<int64_t>(k) << 40 | static_cast<int64_t>(page) << 32 | static_cast<int64_t>(n) << 8 | (hand_list ? 1 : 0);
    if (key != h.bar_key) h.bar_key = key, h.bar_top = 0;
    const int sel_row = row_of(std::clamp(sel_p, 0, n - 1));
    // (Milestone 188: THE SCROLL RULE -- the row above the hand in view on the way up, no margin down: padlist::ViewTop)
    h.bar_top = padlist::ViewTop(h.bar_top, sel_row, fit, total);
    h.bar_top = std::clamp(h.bar_top, 0, std::max(0, total - fit));
    h.bar_cols = dc, h.bar_shown = fit;
    const int64_t hover = key * 1024 + sel_p;
    if (hover != h.hover_key) h.hover_key = hover, h.hover_t0 = game.ticks();
    const double hover_s = (static_cast<double>(game.ticks() - h.hover_t0) + game.clock().fraction()) / 30.0;
    const char *rc = LiveBtlHooks::RowCanary();
    const bool allscroll = !std::strcmp(rc, "allscroll"), uncut = !std::strcmp(rc, "uncut");
    // (M195, T131: the help line from the name column to the number edge -- the line wraps there, its pages at whole words; the hands
    //  stand left of the name column, so none touches it. FFD_ROW_CANARY=helpshort: M193's first column's end -> check_row "helpw")
    draw_help(!std::strcmp(rc, "helpshort") ? left + (cr - left + rm) / 2.f - rm : left + col_w - rm);
    for (int r = 0; r < fit && h.bar_top + r < total; ++r)
        for (int c = 0; c < (h.bar_top + r < head ? 1 : dc); ++c) {
            const int p = first_of(h.bar_top + r) + c;
            if (p >= n) break;
            const Cell &cell = cells[static_cast<size_t>(p)];
            const float cx = left + col_w * static_cast<float>(c), ry = RY(r);
            const bool chosen = p == sel_p;
            const float room = p < head ? head_room : name_room(c);
            std::string shown = cell.name;
            int off = 0;
            if (tw(cell.name) > room && !uncut) {
                const int all = textroom::Glyphs(cell.name), fitn = std::max(1, static_cast<int>((room + 2.f) / LetterW()));
                off = chosen || allscroll ? textroom::LetterShift(all - fitn, textroom::Since(cell.name, cx, ry, allscroll ? static_cast<double>(game.ticks()) / 30.0 : hover_s)) * 12 : 0;  // (T138)
                shown = textroom::Letters(cell.name, off / 12, fitn);
                if (log) std::printf("rowcut S %.0f %.0f %.0f %d %d %s|%s\n", cx + kHandRoom, ry - oy, room, off, chosen ? 1 : 0, cell.name.c_str(), shown.c_str());
            }
            if (chosen) cursor::DrawListHand(game, cx, ry - 8.f, age_);
            text(shown, cx + kHandRoom, ry, cell.on, chosen);
            if (log) std::printf("rowcell %d %s %s\n", p, cell.on ? "on" : "grey", cell.name.c_str());  // (T33 (f) (4): the drawn state)
            if (!cell.num.empty()) text(cell.num, left + col_w * static_cast<float>(c) + col_w - rm - tw(cell.num), ry, cell.on, chosen);
            if (log && p >= head) std::printf("rowcol %d %.0f %.0f %.0f\n", c, cx, left + col_w * static_cast<float>(c) + col_w - rm, rm);  // (the hand's x, the number's right, the room)
        }
    const bool lit = ((clock >> 3) & 1) == 0;
    const int last_row = std::min(total, h.bar_top + fit) - 1;
    if (h.bar_top > 0) {  // rows hidden above / below: i-mode's arrows (sysimg0 0:6 / 0:7 up, 0:4 / 0:5 down: white / black)
        DrawMenuIcon(game, lit ? 6 : 7, ax, y0 + 4.f);
        if (log) std::printf("arrow 0 %d %.0f %.0f\n", lit ? 1 : 0, ax, y0 + 4.f - oy);
    }
    if (last_row < total - 1) {
        const float ay = RY(last_row - h.bar_top) + 4.f;
        DrawMenuIcon(game, lit ? 4 : 5, ax, ay);
        if (log) std::printf("arrow 1 %d %.0f %.0f\n", lit ? 1 : 0, ax, ay - oy);
    }
    if (log)
        std::printf("bar %d %d %d %d %d %d %d %d %.0f %d\n", k, page, n, sel_p, first_of(h.bar_top), std::min(n, first_of(last_row + 1)) - 1, dc,
                    hand_list ? 1 : 0, bottom - oy, clock);
}

// The draw callees of the VERIFIED btl::BattleSceneDraw / BattleDraw / BattleResultDraw / BattleMenuDraw
// (battle_draw.cpp): GameClass's primitives in the original's 640 x 384 layout (offset into the view;
// full-screen fills cover the whole view), the leaf draws through the presentation above.
// PARITY: GLUE-ADAPTER btl::Gfx -> the renderer and the presentation pieces
struct BattleGfx : btl::Gfx {
    const BattleSystem *sys = nullptr;
    GameCore *game = nullptr;
    float alpha = 0.f;
    float ox = 0.f, oy = 0.f, vw = 0.f, vh = 0.f;
    float left = 0.f, right = 0.f, top_y = 0.f;  // where the windows end: the view's sides (Android: clear of a cutout, Viewport::edge_x)
    uint32_t text_color = 0xffffffffu;   // GameClass::SetColor
    float wx = 0.f, wy = 0.f, ww = 0.f, wh = 0.f;  // the last DrawWindow (the lists draw into it)
    int sprite_pass = 0;
    // PARITY: ENHANCEMENT (Milestone 143, PHASE2.md T22; Milestone 151, T28) THE BOTTOM ROW: enemy names (left) | the command window
    // (middle) | the party window (right), all from the bar's top (0x113) to the view's bottom, ALWAYS side by side (T28: the 640 rule of
    // T22 is gone), each in i-mode's box, neighbours sharing their 3-line grey border (one window starts 3 i-mode px = 6 before the other
    // ends). The VERIFIED DrawPlayerParamWindow / DrawEnemyParamWindow run as they are; their x places go through a column map (drawing
    // only): the party window (name, current HP, MP, gauge, status marks; the HP's "/" and maximum not drawn) at the view's right edge, the
    // enemy names from the left frame with their count right-aligned, the command window between them. The fit (T28, in this order): the
    // HP / MP columns as wide as the fight's own largest MAXIMUM (BTLACT +0x2c / +0x34, unchanged in a battle), the numbers 7 i-mode px
    // apart (kNumGap), the room between texts and frames the largest of 6..2 i-mode px that fits (room); the triangle (T27) sits at the
    // command window's bottom and needs width only where a row reaches it. Should even room 2 not fit: FitFallback. While nobody's list
    // is open the enemy window reaches over the command window's place (span_w: one box to the party window's border; no black gap).
    struct Row {
        float enemy_w = 0.f, cmd_x = 0.f, cmd_w = 0.f, party_x = 0.f, party_w = 0.f, span_w = 0.f;
        float room = kRoom, gap = kNumGap;
        int fallback = 0;
        float pstep0 = 21.f, pstep = 21.f, ppad = 0.f, estep = 21.f, epad = 0.f;  // the rows' places (MapY)
        float name = 0.f, hp = 0.f, mp = 0.f, gauge = 0.f, marks = 0.f;  // the party's columns (view x; hp / mp: right edges)
        float glen = 52.f;  // T117: the ATB gauge's length (Android px, whole i-mode px)
        float ename_x = 12.f, ename_room = 0.f, count_r = 0.f, count_now = 0.f;  // T110 (M193): the enemy names' column, the counts' right edge
        bool elong = false, merged = false;  // ... a name of this fight too long for its column; no command list this frame
    } row;
    int map = 0;          // 1: the party window's draw, 2: the enemy window's
    bool top = false;     // T28: the top bar's window and texts (TopMessageDraw, BattleResultDraw's title)
    static float Even(float v) { return std::ceil(v * 0.5f) * 2.f; }  // whole i-mode pixels
    static std::string Digits(int32_t v) { return std::string(std::to_string(std::max(1, v)).size(), '9'); }
    // T28's top bar: 3-line frame, 3 i-mode px of room, the text lines (10 rows each: the letters, their descenders and the 1-px shadow --
    // TEXT ROOM, Milestone 154: the whole ink has the room), the same room, the frame.
    static constexpr float kTopLine = 20.f;
    int top_lines = 1;
    float TopBarH() const { return 2.f * (3.f + 3.f) * 2.f + kTopLine * static_cast<float>(top_lines); }
    static int Lines(const std::string &t) { return 1 + static_cast<int>(std::count(t.begin(), t.end(), '\n')); }
    // PARITY: ENHANCEMENT (Milestone 191, PHASE2.md T110 / T117) THE FIXED BAR (M195: the command / enemy windows per turn, T132): the party window never moves with whose turn it is or which
    // commands are listed. The party window stands against the view's right edge at ONE width per fight: room + the fight's longest member
    // name + room, the HP / MP numbers as wide as the fight's largest maximum (right-aligned, 7 i-mode px apart), the ATB gauge (J3: i-mode's
    // frame, its length what is left -- 26 i-mode px at the guide's sizes) ending `room` inside the right frame (as far as the names from the
    // left one); the status marks lie over the numbers / gauge, right-aligned with it (M152's fallback 1, now always: the gauge stays at the
    // right). M195 (T132): the command window as wide as the acting member's own commands need (BattleSystem::CommandFit, decided when a
    // turn's list opens, kept for the turn), its right edge at the party window; the enemy window takes everything left of it. What does not fit at room 6: the gauge shorter first (never under
    // its caps + 10 columns), then the room 4 / 2, then the numbers 4 i-mode px apart. FFD_ROW_NEEDS prints the widths.
    void Layout() {
        const auto tw = [](const std::string &t) { return static_cast<float>(render::BitmapFont::TextWidth(t, kScale)); };
        float wn = tw("Sol");
        for (const auto &a : sys->actors_)
            if (!a.enemy) wn = std::max(wn, tw(a.name));
        int32_t max_hp = 1, max_mp = 1;
        for (int i = 0; i < 5; ++i) {
            const uint8_t *a = sys->btl_->Act(i);
            if (!a[0]) continue;
            max_hp = std::max(max_hp, ability::S32(a + 0x2c)), max_mp = std::max(max_mp, ability::S32(a + 0x34));
        }
        const float hpw = tw(Digits(max_hp)), mpw = tw(Digits(max_mp));
        const float bar_h = vh - BarTopAt(oy);
        Row &r = row;
        static const char *canary = std::getenv("FFD_ROW_CANARY");
        const auto need = [&](float room, float gap, float glen) { return Even(2.f * kBorder + room + wn + room + hpw + gap + mpw + gap + glen + room); };
        // (M193, T110 (3): the party window's width DECIDED ONCE at the fight's first frame from what it can show -- every member's name
        //  and the largest maximum HP / MP, which the current values never pass: the guide's when it fits by TEXT ROOM, else OPTION A)
        if (sys->bar_wide_ < 0) {
            sys->bar_wide_ = need(kGuideRoom, kNumGap, kGaugeLen) > kGuidePartyW ? 1 : 0;
            float e = 0.f;
            for (const auto &a : sys->actors_)
                if (a.enemy) e = std::max(e, tw(a.name));
            sys->bar_elong_ = e;
        }
        bool wide = sys->bar_wide_ == 1;
        if (canary && !std::strcmp(canary, "widen") && sys->CommandOpen()) wide = !wide;  // (T110's canary: re-decided by the frame -> fails)
        // THE GUIDE's rectangles (battle_bar_guide.gif at 640 wide: enemy 0..196 | command 190..378 | party 372..640), the command window
        // 7 i-mode px wider to the left (every command whole), the party window OPTION A's 10 i-mode px wider when chosen; a wider view
        // keeps the party and command windows at these sizes (the guide's look: the party's columns as tight as in the guide) and gives
        // the rest to the enemy window (more of each name whole).
        // (M193: the 7 i-mode px were measured for the 12-letter commands; the game's longest is "Boost Element" (13): the window is at
        //  least as wide as that command whole on a row clear of the triangle -- the user's rule "every command fits whole, never scrolls")
        static const float cmd_game = [&] {
            const auto tw0 = [](const std::string &t) { return static_cast<float>(render::BitmapFont::TextWidth(t, kScale)); };
            std::string esc(game->assets().Msg(470));
            for (size_t c = 1; c < esc.size(); ++c) esc[c] = static_cast<char>(std::tolower(static_cast<unsigned char>(esc[c])));
            float w = tw0(esc);
            for (const auto &n : game->assets().names[static_cast<size_t>(gmain::kOfCommand)]) w = std::max(w, tw0(n[0]));
            return w;
        }();
        const float party_w = kGuidePartyW + (wide ? kOptionA : 0.f);
        float party_need = 0.f, glen = kGaugeLen;
        bool fits = false;
        struct Try { float room, gap; };
        for (const Try t : {Try{kGuideRoom, kNumGap}, Try{4.f, kNumGap}, Try{2.f, kNumGap}, Try{2.f, 8.f}}) {
            for (glen = kGaugeLen; glen >= kGaugeMin; glen -= 2.f) {
                r.room = t.room, r.gap = t.gap;
                party_need = need(t.room, t.gap, glen);
                if ((fits = party_need <= party_w)) break;
            }
            if (fits) break;
        }
        if (!fits) glen = kGaugeMin;  // (the narrowest arrangement; what still does not fit is logged, rowneed)
        r.fallback = r.gap < kNumGap ? 3 : r.room < kGuideRoom ? 2 : 1;
        // (M195, T132: the command window as wide as the acting member's commands need, decided when its turn's list opens
        //  (BattleSystem::CommandFit); FFD_ROW_CANARY=cmdwide: M193's width -- the game's longest command -- back)
        const float cmd_w = canary && !std::strcmp(canary, "cmdwide")
                                ? std::max(kGuideCmdW, Even(2.f * kBorder + kGuideRoom + kHandRoom + cmd_game + kShadowW + kGuideRoom))
                                : sys->CommandFit(*game, bar_h, r.room);
        if (std::getenv("FFD_ROW_NEEDS") && sys->CommandOpen())
            std::printf("rowneed fallback %d vw %.0f room %.0f party %.0f (need %.0f, option A %d) cmd %.0f wn %.0f hp %.0f mp %.0f gauge %.0f\n",
                        r.fallback, vw, r.room, party_w, party_need, wide ? 1 : 0, cmd_w, wn, hpw, mpw, glen);
        r.party_x = Even(right - party_w);  // (on the i-mode grid: an odd view width loses its odd px at the right edge)
        r.party_w = right - r.party_x;
        r.cmd_x = Even(r.party_x + kShared - cmd_w);
        r.cmd_w = r.party_x + kShared - r.cmd_x;
        r.enemy_w = r.cmd_x + kShared;
        r.span_w = r.party_x + kShared;
        r.glen = glen;
        // (M193, T110 (5): the enemy names' column -- from `room` inside the left frame to `room` + the shadow before the count column (one
        //  digit, right-aligned `room` inside the right frame); a longer name scrolls in it on a command turn, a whole letter a step. With
        //  no command list the window runs over the command window's place: in a fight whose longest name is too long for the column
        //  every name shows whole and the counts stand one column just after the longest name, at the same gap; else nothing moves.)
        r.ename_x = left + kBorder + r.room;
        r.count_r = r.enemy_w - kBorder - r.room;
        r.ename_room = r.count_r - tw("9") - r.room - kShadowW - r.ename_x;
        r.elong = sys->bar_elong_ > r.ename_room;
        r.merged = !sys->CommandOpen();
        r.count_now = r.count_r;
        if (r.merged && r.elong) r.count_now = std::min(r.ename_x + sys->bar_elong_ + kShadowW + r.room + tw("9"), r.span_w - kBorder - r.room);
        if (canary && !std::strcmp(canary, "bounce") && r.merged) r.count_now = r.span_w - kBorder - r.room;  // (the count follows the frame)
        static int listed = -1;  // (FFD_ROW_NEEDS: every enemy name of the game that scrolls in this layout's column -- M195: per turn)
        if (std::getenv("FFD_ROW_NEEDS") && listed != sys->cmd_fit_seq_) {
            listed = sys->cmd_fit_seq_;
            for (const auto &n : game->assets().names[static_cast<size_t>(gmain::kOfMonster)])
                if (tw(n[0]) > r.ename_room) std::printf("rowscroll vw %.0f optionA %d room %.0f '%s' %.0f\n", vw, wide ? 1 : 0, r.ename_room, n[0].c_str(), tw(n[0]));
        }
        // (the names `room` inside the frame; the columns from the RIGHT: the gauge's last column `room` inside the right frame, the MP / HP
        //  right edges `gap` + their width left of it)
        r.name = r.party_x + kBorder + r.room;
        r.gauge = right - kBorder - r.room - glen;
        if (canary && !std::strcmp(canary, "gauge")) r.gauge -= 8.f;  // (T110's canary: the gauges 8 px further left -> check_row.py fails)
        r.marks = r.gauge + glen - 14.f * 7.f;
        r.mp = r.gauge - r.gap;
        r.hp = r.mp - mpw - r.gap;
        if (canary && !std::strcmp(canary, "move") && sys->CommandOpen()) r.party_x += kRoom, r.name += kRoom, r.hp += kRoom, r.mp += kRoom,
                                                                            r.gauge += kRoom, r.marks += kRoom;  // (the window moved by the list)
        sys->row_room_ = r.room;
        // the rows' places (T117 J3: one even pitch per window): the party's over its verified slots, the other windows' over five rows
        const int32_t slots = std::clamp(sys->btl_->party_slots, 1, 5);
        r.pstep0 = static_cast<float>(0x69 / slots);
        RowPlan(bar_h, slots, &r.ppad, &r.pstep);
        RowPlan(bar_h, 5, &r.epad, &r.estep);
        sys->row_pad_ = r.epad, sys->row_step_ = r.estep;
    }
    // A verified y (the 640 x 384 frame's) in the bottom windows -> the view's: row i's offsets kept, the rows' starts at their places.
    float MapY(float y) const {
        if (map != 1 && map != 2) return oy + y;
        const float step0 = map == 1 ? row.pstep0 : kRowStep, step = map == 1 ? row.pstep : row.estep, pad = map == 1 ? row.ppad : row.epad;
        const int i = std::max(0, static_cast<int>(std::floor((y - 0x115) / step0)));
        static const bool pitch = !std::strcmp(LiveBtlHooks::RowCanary(), "pitch");  // (T117's canary: the third party row 1 i-mode px down)
        return BarTopAt(oy) + kBorder + pad + RowOff(i, step) + (y - 0x118 - static_cast<float>(i) * step0) + (pitch && map == 1 && i == 2 ? 2.f : 0.f);
    }
    // A verified x (the 640 x 384 frame's) -> the view's x under the column map; NaN: not drawn (the HP's "/" and maximum).
    float MapX(float x) const {
        if (map == 2) return x < 0x54 ? x - 6.f + row.ename_x : row.count_now - (0xa2 - x);  // names at 6, the count right-aligned at 0xa2 (M193: its column)
        if (map != 1) return ox + x;
        static const bool old_hp = [] { const char *c = std::getenv("FFD_ROW_CANARY"); return c && !std::strcmp(c, "oldhp"); }();
        struct A { float from, to; };
        const A a[] = {{0xaa, row.party_x + 2.f}, {0xb4, row.name}, {0x140, row.hp}, {0x144, old_hp ? row.hp + 4.f : NAN}, {0x178, old_hp ? row.hp + 56.f : NAN},
                       {0x1a2, row.mp}, {0x1a6, row.gauge}, {0x1de, row.marks}};
        const A *best = &a[0];
        for (const A &k : a)
            if (std::fabs(x - k.from) < std::fabs(x - best->from)) best = &k;
        return best->to + (x - best->from);
    }
    static render::Color Rgba(uint32_t c) {
        return {static_cast<float>(c >> 24 & 0xff) / 255.f, static_cast<float>(c >> 16 & 0xff) / 255.f,
                static_cast<float>(c >> 8 & 0xff) / 255.f, static_cast<float>(c & 0xff) / 255.f};
    }
    void Fill(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t c) const {
        if (x <= 0 && y <= 0 && x + w >= 0x280 && y + h >= 0x180) {
            // PARITY: ENHANCEMENT B6: a fade's opacity drawn between the last tick's fill and this tick's (the n-th
            // full-screen fill of the frame, the same colour)
            const size_t n = sys->fills_n_++;
            if (n >= sys->fills_cur_.size()) sys->fills_cur_.resize(n + 1, 0);
            sys->fills_cur_[n] = c;
            render::Color rc = Rgba(c);
            if (n < sys->fills_prev_.size() && (sys->fills_prev_[n] | 0xffu) == (c | 0xffu) && sys->fills_prev_[n] != c) {
                const float a0 = static_cast<float>(sys->fills_prev_[n] & 0xff) / 255.f;
                rc.a = a0 + (rc.a - a0) * alpha;
                interp::Sample("fade#" + std::to_string(n), rc.a, a0, static_cast<float>(c & 0xff) / 255.f);
            }
            render::FillRect(0.f, 0.f, vw, vh, rc);
        } else render::FillRect(ox + static_cast<float>(x), oy + static_cast<float>(y), static_cast<float>(w),
                              static_cast<float>(h), Rgba(c));
    }
    void FillRect(int32_t x, int32_t y, int32_t w, int32_t h) override { Fill(x, y, w, h, color); }
    void GSetColor(uint32_t c, bool) override { text_color = c; }
    void GFillRect(int32_t x, int32_t y, int32_t w, int32_t h) override {
        if (gauges) AtbFill(x, y, w, h);
        else Fill(x, y, w, h, text_color);
    }
    // PARITY: ENHANCEMENT (Milestone 191, PHASE2.md T117, the user's pick J3) THE ATB GAUGE: i-mode's frame (btl_system (0, 64), its caps
    // kept and its middle column repeated to the bar's gauge length: assets/imode_effects/sys_atb_frame.png, tools/imode_art/
    // make_atb_frame.py) at the row's place -- its 7 rows level with the HP / MP digits' 7 ink rows, its last column `room` inside the
    // party window's right frame (Layout) -- its inside transparent. The VERIFIED DrawPlayerParamWindow's two fills (edge bar[3] rows,
    // core bar[3] - 2) go inside it as i-mode's class c draws its gauge: the edge on the frame's rows 2..4, the core (highlight) on row 3,
    // from column 3, the verified length (bar[2] = Android's 44 px) scaled to the inside (the length - the caps), floored to whole i-mode
    // px (full = the whole inside); the colours are the verified code's own. The growth between two ticks: GaugeLength (never past the
    // next tick's value). FFD_ROW_LOG: "atbrow" / "atbfill" lines (tools/check_atb.py). Canaries FFD_ROW_CANARY=atblong (the fill one
    // i-mode px too long) / atbswap (edge and core colours swapped) -> check_atb.py fails.
    float atb_top = 0.f;  // this row's gauge top (view px), set by its frame's draw
    int atb_row = -1;
    void AtbFrame(float y_icon) {
        const float text_y = MapY(y_icon - 4.f);  // (the verified gauge at the row's text line + 4: MemberRow's 0x118 / DrawIcon's 0x11c)
        atb_top = text_y + DigitInkTop();
        atb_row = static_cast<int>(std::floor((y_icon - 4.f - 0x115) / row.pstep0));
        const float x = row.gauge, len = row.glen;
        const render::Texture *t = syspic::SheetArt(game->assets(), 3);
        const float drawn[4] = {0.f, 0.f, 26.f, 7.f};
        syspic::Note(0, render::Rect{106, 115, 52, 10}, t != nullptr, drawn);
        if (RowLogOn()) std::printf("atbrow %d %.0f %.0f %.0f %.0f %.0f %.0f\n", atb_row, x, atb_top - oy, len, text_y - oy, vw - kBorder - row.room,
                                    row.name - row.party_x - kBorder);
        atb_hide = StatusCell(text_y, x, len);  // (T130: a bad status's turn in the gauge's cell)
        if (atb_hide) return;
        RowItem("gauge", x, atb_top, len, "");
        textroom::Icon(x, atb_top, len, 14.f);
        if (!t) return;
        const float w = static_cast<float>(t->width);
        const render::Color c{1.f, 1.f, 1.f, 1.f};
        render::DrawSpriteRegion(*t, render::Rect{0, 0, 3, 7}, render::SnapPx(x), render::SnapPx(atb_top), 2.f, false, c);
        for (float k = kGaugeCap; k < len - kGaugeCap; k += 2.f)
            render::DrawSpriteRegion(*t, render::Rect{3, 0, 1, 7}, render::SnapPx(x + k), render::SnapPx(atb_top), 2.f, false, c);
        render::DrawSpriteRegion(*t, render::Rect{static_cast<int>(w) - 3, 0, 3, 7}, render::SnapPx(x + len - kGaugeCap), render::SnapPx(atb_top), 2.f, false, c);
    }
    // PARITY: ENHANCEMENT (Milestone 192, PHASE2.md T130, the user's pick status_cycle_gauge_turn.gif; settings.status_cycle, off under
    // FFD_ORIGINAL) A MEMBER'S BAD STATUSES TAKE TURNS WITH ITS ATB GAUGE: in the gauge's cell, the gauge (60 ticks = 2 s) and then the
    // member's bad statuses -- DrawPlayerErrorStatusIcon's icons (i-mode's own pictures through DrawMenuIcon), three a turn, then each
    // DrawPlayerErrorStatus2Msg status without an icon as its word in the port's font (KO: the red HP only) -- 36 ticks (1.2 s) each,
    // in the verified code's order; every status gets its turn; one gained / lost mid-cycle joins / leaves at the next turn (a turn's
    // content is fixed when it begins). The clock is the battle's presentation tick counter (age_: one per logic tick, the same at
    // 30 / 60 / 240 Hz); the ATB and every state are only read (the gauge's turn draws that frame's verified fills). FFD_ROW_LOG:
    // "atbcell <row> <tick> gauge | icons <ids> | word <msg>" each frame. Canaries FFD_T130_CANARY=none (never a status turn) / order
    // (the icons in reverse order) -> tools/check_t130.py fails.
    bool atb_hide = false;  // this row's gauge fills not drawn (a status turn)
    // A turn's marks (T130's icons, T141's buffs): the group centred in the cell, 2 i-mode px between two marks; an icon's drawn size =
    // i-mode's whole px of its cell (syspic draws i-mode's 7 x 7 for Android's 15 x 15). A negative id: that mark blinks off this frame
    // (its place kept). FFD_ROW_LOG: "atbcell <row> <tick> <kind> <ids> <x0> <x1> <len>".
    bool MarkGroup(const std::vector<int32_t> &ids_in, float x, float len, const char *kind) {
        const auto drawn = [this](int32_t icon, float *w, float *h) {
            int32_t iw = 0, ih = 0;
            if (icon == kWingMark) iw = ih = 16;  // (T146: i-mode's 8 x 8 wing at twice its size)
            else MenuIconSize(*game, icon, &iw, &ih);
            *w = static_cast<float>(iw & ~1), *h = static_cast<float>(ih & ~1);
        };
        float total = -4.f;
        for (const int32_t id : ids_in) {
            float w = 0.f, h = 0.f;
            drawn(std::abs(id), &w, &h);
            total += w + 4.f;
        }
        const float x0 = x + std::floor((len - total) * 0.25f) * 2.f;
        float ix = x0;
        std::string ids;
        for (const int32_t id : ids_in) {
            const int32_t icon = std::abs(id);
            float w = 0.f, h = 0.f;
            drawn(icon, &w, &h);
            const float iy = atb_top + std::floor((14.f - h) * 0.25f) * 2.f;
            if (id > 0) {
                RowItem("mark", ix, iy, w, "");
                if (icon != kWingMark) DrawMenuIcon(*game, icon, ix, iy, 1.f);
                else if (const render::Texture *ia = syspic::SheetArt(game->assets(), 0)) {  // (T146: icon_all 48,0, unedited)
                    render::DrawSpriteRegion(*ia, render::Rect{48, 0, 8, 8}, render::SnapPx(ix), render::SnapPx(iy), 2.f, false, {1.f, 1.f, 1.f, 1.f});
                    if (textroom::On()) textroom::Icon(render::SnapPx(ix), render::SnapPx(iy), 16.f, 16.f);  // (C2: its drawn box, as DrawMenuIcon's)
                }
            }
            ids += " " + std::to_string(id);
            ix += w + 4.f;  // (2 i-mode px apart)
        }
        if (RowLogOn()) std::printf("atbcell %d %d %s%s %.0f %.0f %.0f\n", atb_row, sys->age_, kind, ids.c_str(), x0 - x, ix - 4.f - x, len);
        return true;
    }
    bool StatusCell(float text_y, float x, float len) {
        static const char *canary = std::getenv("FFD_T130_CANARY");
        const auto is = [](const char *c) { return canary && !std::strcmp(canary, c); };
        const uint8_t *a = atb_row >= 0 ? btl::PartyActAt(*sys->btl_, atb_row) : nullptr;
        if (!a || atb_row >= static_cast<int>(sys->status_turn_.size())) return false;
        BattleSystem::StatusTurn &st = sys->status_turn_[static_cast<size_t>(atb_row)];
        const int member = ability::S32(a + 0x10), now = sys->age_;
        const bool on = game->assets().settings.status_cycle && !is("none");
        std::vector<int32_t> icons = btl::ErrorStatusIcons(a), msgs = btl::ErrorStatusMessages(a), buffs;
        if (is("order")) std::reverse(icons.begin(), icons.end());
        // (T141, Milestone 201: the buffs' turns after the bad statuses', three marks a turn; FFD_T141_CANARY=bars: one element bar only, as
        //  the original's slot 7 -- tools/check_t141.py must fail)
        std::vector<btl::MagicMark> marks = btl::MagicStatusMarks(*sys->btl_, a);
        if (FloatShown(*game, a) && !T146Canary("nowing")) marks.push_back({kWingMark, true});  // (T146: Float's wing, after the verified slots)
        for (const btl::MagicMark &m : marks)
            if (!(T141Canary("bars") && m.icon >= 0x7b && m.icon <= 0x82 && !buffs.empty() && buffs.back() >= 0x7b && buffs.back() <= 0x82))
                buffs.push_back(m.icon);
        const int icon_turns = static_cast<int>((icons.size() + 2) / 3), buff_turns = static_cast<int>((buffs.size() + 2) / 3);
        const int words = static_cast<int>(msgs.size()), n = on ? 1 + icon_turns + words + buff_turns : 1;
        if (st.member != member || now < st.start) st = {0, now, member, {}, -1, {}};
        if (RowLogOn()) {  // (T141: the verified state's lists this frame, for tools/check_t141.py)
            std::string l = " i";
            for (const int32_t v : btl::ErrorStatusIcons(a)) l += ":" + std::to_string(v);
            l += " w";
            for (const int32_t v : msgs) l += ":" + std::to_string(v);
            l += " b";
            for (const btl::MagicMark &m : marks) l += ":" + std::to_string(m.icon);
            static std::array<std::string, 8> last;
            if (last[static_cast<size_t>(atb_row) & 7] != l)
                std::printf("atbstate %d %d%s\n", atb_row, now, l.c_str()), last[static_cast<size_t>(atb_row) & 7] = l;
        }
        // (T141, Milestone 201: a word wider than the cell -- "Slow Petrify" -- scrolls by whole letters, the bar's rule (LetterShift: held
        //  1 s, a letter each 0.3 s, held 1 s); its turn lasts that long (60 + 9 ticks a letter over); T130 left the gauge there)
        const auto word_over = [&](int32_t msg) { return WordOver(SystemMessage(msg), len); };
        const auto length = [&](int turn) {
            if (turn == 0) return 60;
            const int w = turn - icon_turns - 1;
            const int over = on && w >= 0 && w < words ? word_over(msgs[static_cast<size_t>(w)]) : 0;
            return over > 0 && !T141Canary("noscroll") ? 60 + 9 * over : 36;
        };
        for (int guard = 0; now - st.start >= length(st.turn) && guard < 64; ++guard) {
            st.start += length(st.turn);
            st.turn = st.turn + 1 < n ? st.turn + 1 : 0;
            st.icons.clear(), st.msg = -1, st.buffs.clear();  // (the turn's content, fixed as it begins)
            if (st.turn >= 1 && st.turn <= icon_turns)
                for (size_t k = static_cast<size_t>(st.turn - 1) * 3; k < icons.size() && k < static_cast<size_t>(st.turn) * 3; ++k) st.icons.push_back(icons[k]);
            else if (st.turn > icon_turns && st.turn <= icon_turns + words) st.msg = msgs[static_cast<size_t>(st.turn - icon_turns - 1)];
            else if (st.turn > icon_turns + words) {
                const size_t b = static_cast<size_t>(st.turn - icon_turns - words - 1) * 3;
                for (size_t k = b; k < buffs.size() && k < b + 3; ++k) st.buffs.push_back(buffs[k]);
            }
        }
        if (n == 1) st.turn = 0, st.start = std::max(st.start, now - length(0) + 1), st.icons.clear(), st.msg = -1, st.buffs.clear();
        if (!st.buffs.empty()) {  // (T141: the buffs' turn; a mark blinking off this frame is not drawn, its place kept)
            std::vector<int32_t> shown;
            for (const int32_t icon : st.buffs)
                for (const btl::MagicMark &m : marks)
                    if (m.icon == icon) shown.push_back(m.shown ? icon : -icon);
            return MarkGroup(shown, x, len, "buffs");
        }
        if (st.turn == 0 || (st.icons.empty() && st.msg < 0)) {
            if (RowLogOn()) std::printf("atbcell %d %d gauge\n", atb_row, now);
            return false;
        }
        if (!st.icons.empty()) return MarkGroup(st.icons, x, len, "icons");
        std::string word = SystemMessage(st.msg);
        const int over = WordOver(word, len);
        if (over > 0) {
            if (T141Canary("noscroll")) return false;  // (the canary: T130's old rule, the gauge stays)
            const int fit = textroom::Glyphs(word) - over;
            const double secs = (static_cast<double>(now) + game->clock().fraction()) / 30.0;
            word = textroom::Letters(word, textroom::LetterShift(over, textroom::Since(word, x, text_y, secs)), fit);
        }
        const float tw = static_cast<float>(render::BitmapFont::TextWidth(word, kScale));
        if (RowLogOn()) std::printf("atbcell %d %d word %d %.0f %.0f\n", atb_row, now, st.msg, tw, len);
        GSetColor(0xffffffffu, true);
        game->assets().font.Draw(word, std::floor(x + (len - tw) * 0.5f), text_y, kScale, {1.f, 1.f, 1.f, 1.f}, {0.f, 0.f, 0.f, 1.f});
        return true;
    }
    // The letters of `word` past the cell (0: it fits); whole letters, as the bar's lists cut them.
    static int WordOver(const std::string &word, float len) {
        const int n = textroom::Glyphs(word);
        int fit = n;
        while (fit > 0 && static_cast<float>(render::BitmapFont::TextWidth(textroom::Letters(word, 0, fit), kScale)) > len) --fit;
        return n - fit;
    }
    // FFD_T141_CANARY=<part> (tests): over (the marks over the numbers again), bars (one element bar only), noscroll (a long word: the gauge)
    static bool T141Canary(const char *part) {
        static const char *const c = std::getenv("FFD_T141_CANARY");
        return c && std::strcmp(c, part) == 0;
    }
    void AtbFill(int32_t, int32_t, int32_t w, int32_t h) {
        if (atb_hide) return;  // (T130: a status turn in the cell)
        int32_t bar[4];
        MenuIconRect(*game, 0x89, bar);
        const bool edge = h >= bar[3];  // (the verified edge fill: bar[3] rows; the core: bar[3] - 2)
        const float inner = row.glen - 2.f * kGaugeCap, v = GaugeLength(w);
        static const char *canary = std::getenv("FFD_ROW_CANARY");
        float fw = std::floor(v * inner / static_cast<float>(std::max(1, bar[2])) * 0.5f) * 2.f;
        if (canary && !std::strcmp(canary, "atblong")) fw += 2.f;
        fw = std::min(fw, canary && !std::strcmp(canary, "atblong") ? inner + 2.f : inner);
        if (fw <= 0.f) return;
        uint32_t c = text_color;
        if (canary && !std::strcmp(canary, "atbswap") && atb_edge_ != 0) {  // (the core drawn in the edge colour and back)
            if (edge) atb_edge_ = c; else std::swap(c, atb_edge_);
        } else if (edge) atb_edge_ = c;
        const float fx = row.gauge + kGaugeCap, fy = atb_top + (edge ? 4.f : 6.f), fh = edge ? 6.f : 2.f;
        render::FillRect(fx, fy, fw, fh, Rgba(c));
        if (RowLogOn()) std::printf("atbfill %d %s %.0f %.0f %.0f %.0f %08x %d %d %.0f\n", atb_row, edge ? "edge" : "core", fx, fy - oy, fw, fh, c, w, bar[2], inner);
    }
    uint32_t atb_edge_ = 0;
    // The port's window (i-mode's box, T28: BattleSystem::DrawWindow); one that reaches the 640 x 384 frame's edge goes on to the view's.
    void DrawWindow(int32_t x, int32_t y, int32_t w, int32_t h, int32_t) override {
        if (capture) return;
        top = false;
        // (ENHANCEMENT T22, Milestone 144: BattleMenuDraw's list windows over the field are not drawn: the list goes in the bar)
        if (x == 0 && w == 0x280 && ((y == 0x38 && (h == 0xd8 || h == 0x29)) || (y == 0x5f && h == 0xad)) && sys->live_ && sys->live_->BarOpen()) return;
        if (x == 0 && y == 0 && w == 0x280 && h == 0x20) {  // PARITY: ENHANCEMENT (Milestone 151, T28) THE TOP BAR: thin, the whole width, at the view's top
            top = true;
            wx = left, wy = top_y, ww = right - left, wh = TopBarH();
            if (RowLogOn()) std::printf("topbar %.0f %.0f %d\n", vw, wh, top_lines);
            return sys->DrawWindow(wx, wy, ww, wh);
        }
        if (map == 1) x = static_cast<int32_t>(row.party_x - ox), w = 0x280 - x;  // (ENHANCEMENT T22: the row's places)
        if (map == 2) {  // (T28: while nobody's list is open the enemy window reaches to the party window's border)
            const bool gap = !std::strcmp(LiveBtlHooks::RowCanary(), "gap");  // (T28's canary: M143's black slot back -> check_row.py fails)
            x = 0, w = static_cast<int32_t>((sys->CommandOpen() || gap ? row.enemy_w : row.span_w) - ox);
            if (RowLogOn() && !sys->CommandOpen() && !gap) std::printf("rowspan E 0 %.0f %.0f\n", row.span_w, vw);
        }
        if (map) RowLog("W", map == 1 ? row.party_x : 0.f, map == 1 ? row.party_w : static_cast<float>(w) + ox);  // (M193: E = its span when merged)
        wx = ox + static_cast<float>(x), wy = oy + static_cast<float>(y);
        ww = static_cast<float>(w), wh = static_cast<float>(h);
        if (map) wy = BarTopAt(oy), y = 1, h = 0x180;  // (T29: the bar's top at the field's end, no black band; to the view's bottom)
        // PARITY: ENHANCEMENT (T169, user 2026-12-23): the story's message window (0x113) too: its top at the field's end, its bottom where it was
        if (!map && y == 0x113) {
            const float up = wy - BarTopAt(oy);
            wy -= up, wh += up;
        }
        // PARITY: ENHANCEMENT (Milestone 156, TEXT ROOM): the spoils' members window (BattleScaduleWinDraw's 0x80 / 0x84) 4 i-mode px taller
        // upwards and 2 wider on its open side, so its header line (0x8c, centred on y) and right-aligned numbers keep the battle's room
        // (4 i-mode px stay free under the window above it); the Gil / EXP / JP window (0x28 / 0x48) 1 taller upwards (its first line)
        if (!map && y == 0x28 && w == 0x174 && h == 0x48 && (x == 0 || x == 0x10c)) wy -= 2.f, wh += 2.f;  // (its first line's room: 1 i-mode px)
        if (!map && y == 0x80 && w == 0x174 && h == 0x84 && (x == 0 || x == 0x10c)) {
            wy -= 8.f, wh += 8.f;
            if (x == 0) ww += 4.f;
            else wx -= 4.f, ww += 4.f;
            return sys->DrawWindow(x <= 0 ? left : wx, wy, x <= 0 ? wx + ww - left : right - wx, std::min(wh, vh - wy));
        }
        const float l = x <= 0 ? left : wx, t = y <= 0 ? top_y : wy;
        sys->DrawWindow(l, t, (x + w >= 0x280 ? right : wx + ww) - l, (y + h >= 0x180 ? vh : wy + wh) - t);
        // (M193's canary FFD_ROW_CANARY=lineleft: the command window's left frame left behind in the merged window -> check_bar_outline.py)
        if (map == 2 && !sys->CommandOpen() && !std::strcmp(LiveBtlHooks::RowCanary(), "lineleft")) sys->DrawWindow(row.cmd_x, t, kShared, vh - t);
    }
    void DrawBorderWindow(int32_t x, int32_t y, int32_t w, int32_t h, int32_t, int32_t lit) override {
        float fy = oy + static_cast<float>(y), fh = static_cast<float>(h);
        if (map == 1) {  // (T22 / T28: the row's places, inside the box's border)
            x = static_cast<int32_t>(row.party_x + kBorder - ox), w = static_cast<int32_t>(row.party_w - 2.f * kBorder);
            fy = MapY(static_cast<float>(y)), fh = std::min(row.pstep, vh - kBorder - fy);
        }
        // (Milestone 156, the user's guide (a): no lighter band behind the acting member -- its yellow name only. FFD_ROW_CANARY=lit: the band
        //  back -> tools/check_bar_guide.py must fail)
        if (lit && !std::strcmp(LiveBtlHooks::RowCanary(), "lit")) render::FillRect(ox + static_cast<float>(x), fy, static_cast<float>(w), fh, {0.45f, 0.55f, 1.f, 0.35f});
    }
    void DrawIcon(int32_t icon, float x, float y, int32_t align, int32_t, int32_t a, int32_t) override {
        int32_t w = 0, h = 0;
        MenuIconSize(*game, icon, &w, &h);
        x -= static_cast<float>(align & 2 ? w / 2 : align & 4 ? w : 0);
        y -= static_cast<float>(align & 0x10 ? h / 2 : align & 0x20 ? h : 0);
        const float px = MapX(x);
        if (top) {  // (T28: the icon in front of the top bar's text, centred up / down with it)
            const float py = top_y + std::floor((TopBarH() - static_cast<float>(h)) * 0.5f);
            if (RowLogOn()) std::printf("topicon %.0f %.0f %d %d\n", px, py, w, h);
            return DrawMenuIcon(*game, icon, px, py, static_cast<float>(a) / 255.f);
        }
        if (map == 1 && icon == 0x88) return AtbFrame(y);  // (T117: i-mode's frame, J3)
        // (T141, Milestone 201: with the cycle on, DrawPlayerParamWindow's magic marks are not drawn over the HP / MP numbers -- they take
        //  their turns in the gauge's cell; FFD_T141_CANARY=over: drawn there again -> tools/check_t141.py must fail)
        if (map == 1 && gauges && game->assets().settings.status_cycle && !T141Canary("over")) return;
        const float py = MapY(y);
        if (map) RowItem(icon == 0x88 ? "gauge" : "mark", px, py, static_cast<float>(w), "");
        DrawMenuIcon(*game, icon, px, py, static_cast<float>(a) / 255.f);
    }
    void IconRect(int32_t icon, int32_t *r) override { MenuIconRect(*game, icon, r); }
    int32_t IconWidth(int32_t icon) override {
        int32_t r[4];
        MenuIconRect(*game, icon, r);
        return r[2];
    }
    int32_t StringWidth(const std::string &t) override { return render::BitmapFont::TextWidth(t, kScale); }
    void DrawStringMultiLine(const std::string &t, int32_t x, int32_t y, int32_t align, int32_t) override {
        if (capture) {
            cap_text = t;
            return;
        }
        std::string line;  // (the port's font: the words go on to the next line at the window's right edge)
        const auto out = [&] {
            DrawString(line, x, y, align, true);
            line.clear();
            y += 18;
        };
        for (size_t at = 0; at < t.size();) {
            const size_t end = std::min(t.find_first_of(" \n", at), t.size());
            const std::string word = t.substr(at, end - at);
            if (!line.empty() && StringWidth(line + " " + word) > 0x270 - x) out();
            line += (line.empty() ? "" : " ") + word;
            if (end < t.size() && t[end] == '\n') out();
            at = end + 1;
        }
        if (!line.empty()) out();
    }
    void DrawBtlStatusAnime(int32_t kind, int32_t time, float x, float y, int32_t flip, int32_t a) override {
        // T160 (Milestone 219): BattleDraw calls StatusDispDraw inside its back-attack matrix (Flip(1), Translate(-490)): the mark stands and looks
        // mirrored with its actor, as the sprites do.
        const float px = Across(x);
        float at = px;  // (T36: with its actor)
        const t36::Owner who = sys->NearOwner(px, y, &at);
        const float dx = sys->t36_.Dx(at, who);
        if (Mirrored()) flip ^= 1;
        if (T160Log()) std::printf("t160 mark %d %d %.1f %.1f %.1f %.1f %d %d\n", sys->age_, kind, x, y, ox + px + dx, oy + y, flip, Mirrored() ? 1 : 0);
        cursor::DrawStatusAnime(*game, kind, time, flip, ox + px + dx, oy + y, a);
    }
    // PARITY: ENHANCEMENT (T160) BattleDraw's matrix for the draws that are no sprites (x' = s x + t); FFD_T160_CANARY=1: left out, as before M219
    static bool T160Canary() {
        static const bool on = std::getenv("FFD_T160_CANARY") != nullptr;
        return on;
    }
    static bool T160Log() {
        static const bool on = std::getenv("FFD_T160_LOG") != nullptr;
        return on;
    }
    bool Mirrored() const { return mat_s < 0.f && !T160Canary(); }
    float Across(float x) const { return Mirrored() ? mat_t - x : x; }
    // GetTexture(12) the background (its size as the Android picture's), GetTexture(2) sysimg1_0.dat (the digits).
    bool Texture(int32_t slot, bool *loaded, int32_t *size) override {
        size[0] = size[1] = 0;
        if (slot == 12) {
            *loaded = sys->bg_ != nullptr;
            if (!L()) return false;
            size[0] = L()->tex_logic[12].first, size[1] = L()->tex_logic[12].second;
            return true;
        }
        const LoadedTexture *t = L() ? L()->chara_tex[static_cast<size_t>(slot)] : nullptr;
        *loaded = t != nullptr;
        return t != nullptr;
    }
    void DrawImageEx(int32_t slot, const float *f, int32_t flip, uint32_t c, int32_t) override {
        if (slot == 12) {
            const float zoom = f[2] / static_cast<float>(L()->tex_logic[12].first + 4);
            const TexColorScope colours(L() ? L()->pal.At(12, alpha) : render::TexColors{});
            return sys->DrawBackground(*game, f[0] - std::trunc((640.f - f[2]) * 0.5f), f[1] - std::trunc((384.f - f[3]) * 0.5f), zoom, Rgba(c).a);
        }
        const LoadedTexture *t = L()->chara_tex[static_cast<size_t>(slot)];
        // T36: the doom count's digits move with their member (anchored at the pair's middle, StatusDispDraw's x + 16)
        // T160: the box [x, x + w] mirrored whole under the back-attack matrix, its picture's flip undone by it (the verified code asks for flip 1
        // and changes the digits' places for this): the number reads as always.
        const float fx = Mirrored() ? Across(f[0]) - f[2] : f[0];
        if (Mirrored()) flip ^= 1;
        float at = fx + 16.f;
        const t36::Owner who = sys->NearOwner(fx + 16.f, f[1] + 8.f, &at);
        const float t36x = sys->t36_.Dx(at, who);
        if (T160Log()) std::printf("t160 digit %d %d %.1f %.1f %.1f %.1f %d %d\n", sys->age_, static_cast<int>(f[4]) / 16, f[0], f[1], ox + fx + t36x, oy + f[1], flip, mat_s < 0.f ? 1 : 0);
        // PARITY: ENHANCEMENT the doom count's digits in i-mode's drawing (game/imode_sys.h), else Android's region scaled into the box as before
        syspic::Hit hit;
        if (syspic::Find(game->assets(), syspic::SheetOf(*t), f[4], f[5], f[6], f[7], &hit)) {
            const bool mirror = (flip & 1) != 0;
            const float bx = mirror ? f[2] - hit.box[0] - hit.box[2] : hit.box[0];
            return render::DrawSpriteRegion(*hit.tex, {static_cast<int>(hit.src[0]), static_cast<int>(hit.src[1]), static_cast<int>(hit.src[2]), static_cast<int>(hit.src[3])},
                                            render::SnapPx(ox + fx + bx) + t36x, render::SnapPx(oy + f[1] + hit.box[1]), 2.f, mirror, Rgba(c));
        }
        render::DrawSpriteRegion(t->tex, {static_cast<int>(f[4]), static_cast<int>(f[5]), static_cast<int>(f[6]), static_cast<int>(f[7])},
                                 ox + fx + t36x, oy + f[1], f[2] / f[6], (flip & 1) != 0, Rgba(c));
    }
    void EfcDraw(uint64_t e) override {  // (the script's background effects)
        if (!L()) return;
        PixelSink sink(*this, *L());
        sink.eg.m.a = vw / 640.f, sink.eg.m.c = 0.f;  // PARITY: ENHANCEMENT widescreen: the 640 wide picture over the whole view
        sink.eg.shift = nullptr;  // (T36: the backdrop does not move)
        sink.Effect(e);
        sys->efc_images_ += sink.eg.drawn;
        sys->efc_miss_ += sink.eg.miss;
        sys->efc_bad_ += sink.eg.bad;
        if (sink.eg.drawn > 0 && sys->bg_effects_++ == 0) std::printf("battle: background effect on the screen\n");
    }
    std::string MemberName(int32_t id) override {
        for (const auto &a : sys->actors_)
            if (!a.enemy && a.id == id) return a.name;
        return std::string(game->assets().messages.Get(4, id, game->assets().language));
    }
    int32_t MemberOf(uint64_t p) const { return static_cast<int32_t>((p - sys->btl_->roster_base) / ability::kMemberSize); }
    std::string MemberNameAt(uint64_t p) override { return MemberName(MemberOf(p)); }
    std::string UserMemberString(uint64_t p, int32_t k) override {
        struct Names final : menucls::MemberNames {  // (its level / next level texts need no name)
            std::string Name() override { return {}; }
            std::string JobName(int32_t) override { return {}; }
            std::string System(int32_t) override { return {}; }
        } names;
        const int32_t id = MemberOf(p);
        if (id < 0 || id >= ability::kRosterSize || !sys->btl_g_) return {};
        return menucls::GetUserMemberString(*sys->btl_g_, sys->btl_g_->roster[static_cast<size_t>(id)].data(), 0, k, names);
    }
    std::string EnemyName(int32_t id) override { return game->assets().RecordName(gmain::kOfMonster, id); }
    std::string ItemText(int32_t id, int32_t which) override { return Pair(6, id, which); }
    std::string MagicText(int32_t id, int32_t which) override { return Pair(8, id, which); }
    std::string Pair(size_t table, int32_t id, int32_t which) const {
        return game->assets().PairName(table, id, which);
    }
    // The gauges grow between two ticks (the port's render rate); a shorter one shows at once.
    bool gauges = false;
    size_t gauge_n = 0;
    float GaugeLength(int32_t w) {
        auto &now = sys->gauge_cur_;
        const auto &was = sys->gauge_prev_;
        const size_t n = gauge_n++;
        if (n >= now.size()) now.resize(n + 1, 0);
        now[n] = w;
        const int32_t from = n < was.size() && was[n] < w ? was[n] : w;
        return static_cast<float>(from) + static_cast<float>(w - from) * alpha;
    }
    // PARITY-TODO(GameClass::DrawString: its alignment flags) -- low bits 1 left / 2 centre / 4 right,
    // 0x10 centred on y.
    void DrawString(const std::string &s0, int32_t x, int32_t y, int32_t align, bool) override {
        if (s0.empty() || capture) return;
        std::string cut;
        if (bottom) {  // (T122: the log and its canaries)
            if (!std::strcmp(T122Canary(), "skip") && g_t122_messages == 2) return;
            if (!std::strcmp(T122Canary(), "cut") && s0.rfind(' ') != std::string::npos) cut = s0.substr(0, s0.rfind(' '));
            page += "t122: line '" + (cut.empty() ? s0 : cut) + "'\n";
        }
        if (top && !top_wrap.empty() && cut.empty()) cut = top_wrap;  // (T122: the top line as broken for the bar)
        const std::string &s = cut.empty() ? s0 : cut;
        const float tw = static_cast<float>(render::BitmapFont::TextWidth(s, kScale));
        float px = MapX(static_cast<float>(x)) + (bottom ? bottom_dx : 0.f), py = MapY(static_cast<float>(y));
        if (std::isnan(px)) return;
        if (align & 2) px -= std::floor(tw * 0.5f);
        else if (align & 4) px -= tw;
        if (align & 0x10) py -= 4.f * kScale;
        if (top) {  // (T28: centred up / down in the top bar, the lines as one block; across: the verified centre, the view's middle)
            float block = kTopLine * static_cast<float>(Lines(s));
            py = std::floor((TopBarH() - block) * 0.5f);
            // T109 (M182): one line sits LEVEL by its ink (the letters and the 1-px shadow; text_room "level"): capitals-only texts sat 1 i-mode
            // px high in the cell's middle (T28's rule, kept for 2+ lines). FFD_TEXTROOM_CANARY=level: the cell's place.
            float ink_y = py;
            int il = 0, it = 0, ir = 0, ib = 0;
            if (Lines(s) == 1 && !textroom::Canary("level") && render::BitmapFont::InkBox(s, &il, &it, &ir, &ib)) {
                const float ink_h = static_cast<float>(ib - it + 2) * static_cast<float>(kScale);
                ink_y = Even(std::floor((TopBarH() - ink_h) * 0.5f) - 1.f);
                py = ink_y - static_cast<float>(it * kScale), block = ink_h;
            }
            py += top_y, ink_y += top_y;
            if (!std::strcmp(LiveBtlHooks::RowCanary(), "top")) py += 6.f, ink_y += 6.f;  // (T28's canary: the text 3 i-mode px low -> check_row.py fails)
            if (RowLogOn()) std::printf("toptext %.0f %.0f %.0f %.0f %s\n", px, ink_y, tw, block, s.c_str());
        }
        // PARITY: ENHANCEMENT (Milestone 156, the user's guide): the acting member's yellow copy (MemberRow's 0xf8f800 at x - 1, y - 1) one
        // whole i-mode px up-left, as the guide's "Augustin" and THE T26 STYLE's chosen row. FFD_ROW_CANARY=rowdown: the second party row
        // one i-mode px down (tools/check_bar_guide.py must fail).
        // (T57 (a), Milestone 173: in a bar shorter than the guide's -- the 640 x 384 view, rows 9 i-mode px apart -- the copy moves left only:
        //  one i-mode px up it lies on the row above; MemberRow's own 1 up is taken back there. FFD_TEXTROOM_CANARY=short: the old copy.)
        const bool short_bar = row.pstep < 19.5f && !textroom::Canary("short");  // (T117: 10 i-mode px is the guide's room)
        if (map == 1 && (text_color >> 8) == 0xf8f800u) px -= 1.f, py += short_bar ? 1.f : -1.f;
        if (map == 1 && !std::strcmp(LiveBtlHooks::RowCanary(), "rowdown") && py > BarTopAt(oy) + kBorder + row.ppad + 30.f &&
            py < BarTopAt(oy) + kBorder + row.ppad + 50.f) py += 2.f;
        if (map == 2 && x < 0x54) return EnemyName(s, px, py);
        if (map) RowItem(map == 1 ? "P" : "E", px, py, tw, s);
        game->assets().font.Draw(s, px, py, kScale, Rgba(text_color), kShadow);
    }
    // PARITY: ENHANCEMENT (Milestone 193, PHASE2.md T110 (5) / T117's whole letters) an enemy name in its column: whole when it fits (and in
    // the merged window of a fight with a too-long name), else cut between two whole letters at the column's end and, on a command turn,
    // scrolled a whole letter a step (every long name together: TextRoom's clock). FFD_ROW_LOG "rowcut E x y room off hover full|shown".
    // Canary FFD_ROW_CANARY=halfglyph: the old pixel clip and pixel scroll (part of a letter at the edge -> check_row.py fails).
    void EnemyName(const std::string &s, float px, float py) const {
        const float tw = static_cast<float>(render::BitmapFont::TextWidth(s, kScale));
        if (tw <= row.ename_room || (row.merged && row.elong)) {
            if (RowLogOn()) std::printf("rowtext E %.0f %.0f %.0f %s\n", px, py - oy, tw, s.c_str());
            return game->assets().font.Draw(s, px, py, kScale, Rgba(text_color), kShadow);
        }
        const int n = textroom::Glyphs(s), fit = std::max(1, static_cast<int>((row.ename_room + 2.f) / LetterW()));
        const double secs = (static_cast<double>(game->ticks()) + game->clock().fraction()) / 30.0;
        int off = row.merged ? 0 : textroom::LetterShift(n - fit, textroom::Since(s, px, py, secs)) * 12;  // (T138)
        std::string shown = textroom::Letters(s, off / 12, fit);
        if (!std::strcmp(LiveBtlHooks::RowCanary(), "halfglyph")) {  // (the canary: a pixel clip, a pixel scroll)
            off = row.merged ? 0 : static_cast<int>(textroom::Marquee(tw, row.ename_room, secs)) | 2;
            textroom::ClipBegin(game->window_height(), game->view(), px, py, row.ename_room);
            game->assets().font.Draw(s, px - static_cast<float>(off), py, kScale, Rgba(text_color), kShadow);
            textroom::ClipEnd();
            shown = s;
        } else {
            game->assets().font.Draw(shown, px, py, kScale, Rgba(text_color), kShadow);
        }
        if (RowLogOn()) {
            std::printf("rowtext E %.0f %.0f %.0f %s\n", px, py - oy, std::min(row.ename_room, static_cast<float>(render::BitmapFont::TextWidth(shown, kScale))), shown.c_str());
            std::printf("rowcut E %.0f %.0f %.0f %d 1 %s|%s\n", px, py - oy, row.ename_room, off, s.c_str(), shown.c_str());
        }
    }
    void DrawValueString(int32_t v, int32_t x, int32_t y, int32_t align) override {
        DrawString(std::to_string(v), x, y, align, true);
    }
    // The acting member's marker: sysanm.dat's anime 1 of the battle icons at the place the VERIFIED DrawMenuActCursor
    // passes, its frames by the verified player, in the i-mode art (game/hand_cursor.h).
    void DrawBtlIconAnime(int32_t, int32_t time, int32_t flip, float x, float y, int32_t a) override {
        float at = x;  // (T36: with its member)
        const t36::Owner who = sys->NearOwner(x, y, &at);
        cursor::DrawMarker(*game, time, flip, ox + x + sys->t36_.Dx(at, who, t36::kCursor), oy + y, a);
    }
    // Milestone 112: the windows, marks, background and tints by the VERIFIED draws of game/battle_windows.h.
    void DrawBtlBg() override { btl::DrawBtlBg(*sys->btl_, *this); }
    void ScreenEffectDraw(int32_t off, int32_t x, int32_t y, int32_t w, int32_t h) override {
        btl::ScreenEffectDraw(*this, sys->btl_->b.data() + off, x, y, w, h);
    }
    // BattleDraw's matrix around the sprites (x' = s x + t): Flip(1) then Translate(-490) on a back attack.
    float mat_s = 1.f, mat_t = 0.f;
    std::vector<std::pair<float, float>> mat_stack;
    void PushMatrix() override { mat_stack.emplace_back(mat_s, mat_t); }
    void PopMatrix() override {
        if (mat_stack.empty()) return;
        mat_s = mat_stack.back().first, mat_t = mat_stack.back().second;
        mat_stack.pop_back();
    }
    void Flip(int f) override {
        if (f & 1) mat_s = -mat_s;
    }
    void Translate(float x, float, float) override { mat_t += mat_s * x; }
    // Milestone 97: BattleDraw's two sprite passes run the VERIFIED MtxSpriteManager on the battle's objects and
    // effects (priority order); each node is drawn from the verified state: an object as its actor (DrawActorAnime,
    // the i-mode bridge), an effect by the VERIFIED MtxEfcCtrl::Draw through EffectGfx. After the objects' pass the
    // actors without a verified animator get the port's fallback art (DrawActors).
    LiveBtlHooks *L() const { return sys->live_.get(); }
    uint64_t EfcHead() override { return L() ? L()->EfcListHead() : 0; }
    void SpriteReset() override {
        ++sprite_pass;
        if (L()) L()->SprReset();
    }
    void SpriteSetAnimeManager() override {
        if (L()) L()->SprAnimeManager();
    }
    void SpriteSetObjctManager() override {
        if (L()) L()->SprObjctManager();
    }
    void SpriteSetEffect(uint64_t e, int32_t layer) override {
        if (L()) L()->SprEffect(e, layer);
    }
    void SpriteSort() override {
        if (L()) L()->SprSortList();
    }
    // PARITY: GLUE-ADAPTER the sprite nodes drawn (the order and the decisions are the verified sprite manager's)
    struct PixelSink final : mtx::SprSink {
        const BattleGfx &bg;
        LiveBtlHooks &h;
        EffectGfx eg;
        PixelSink(const BattleGfx &b, LiveBtlHooks &hh) : bg(b), h(hh) {
            eg.m.a = b.mat_s;
            eg.m.c = b.ox + b.mat_t;
            eg.m.f = b.oy;
            eg.drop_flip = std::getenv("FFD_EFCDRAW_CANARY") != nullptr;
            // T180: a flash over the original's whole screen covers the whole view
            eg.screen = {b.ox + 320.f, b.oy + 192.f, b.vw, b.vh};
            eg.soft_images = eg.fill_view = true;
            static const bool log = std::getenv("FFD_SCREEN_EFC_LOG") != nullptr;
            if (log)
                eg.screen_log = [w = b.vw, h = b.vh](float l, float t, float r, float bo) {
                    std::printf("battle flash: %.0f,%.0f .. %.0f,%.0f in %.0fx%.0f: %s\n", static_cast<double>(l), static_cast<double>(t), static_cast<double>(r), static_cast<double>(bo),
                                static_cast<double>(w), static_cast<double>(h), l <= 0.5f && t <= 0.5f && r >= w - 0.5f && bo >= h - 0.5f ? "whole" : "BOX");
                };
            eg.sys_assets = &b.game->assets();
            eg.texture = [&hh](uint64_t t) -> const LoadedTexture * {
                if (t < kTexBase || t >= kTexMgr) return nullptr;
                return hh.chara_tex[static_cast<size_t>((t - kTexBase) / kTexRec)];
            };
            eg.tint = [&hh, &b](uint64_t t) { return hh.TexColorsOf(t, b.sys->draw_alpha_); };
            eg.logic = [&hh](uint64_t t) -> std::pair<int, int> {
                if (t < kTexBase || t >= kTexMgr) return {0, 0};
                return hh.tex_logic[static_cast<size_t>((t - kTexBase) / kTexRec)];
            };
            // T36: each shape's shift by its place, checked against the owner of what is drawn (an effect's objects; none else)
            eg.shift = [this](float sx) {  // (an owned effect: at its owner's place; one member's and one enemy's: T63's rule; else its own)
                if (efc && mixed) return bg.sys->t36_.Mixed(sx - bg.ox, member_x, enemy_x, enemy_half);
                return bg.sys->t36_.Dx(owner != t36::kNone && efc ? owner_x : sx - bg.ox, owner, efc ? t36::kEffect : t36::kSprite);
            };
            // T184: a beam's two ends, each moved with what stands there; an end off the original's screen goes on past the view's edge
            static const bool beam_canary = std::getenv("FFD_BEAM_CANARY") != nullptr, beam_log = std::getenv("FFD_BEAM_LOG") != nullptr;
            eg.beam = [this](float a, float c) -> std::array<float, 2> {
                if (beam_canary) return {eg.shift((a + c) * 0.5f), eg.shift((a + c) * 0.5f)};
                const float ox = bg.ox, right = std::max(0.f, bg.vw - bg.ox - 640.f);
                const bool owned = efc && owner != t36::kNone;
                const bool a_near = std::fabs(a - ox - owner_x) <= std::fabs(c - ox - owner_x);
                const auto one = [&](float wx, bool near) {
                    const float x = wx - ox;
                    float d = efc && mixed ? bg.sys->t36_.Mixed(x, member_x, enemy_x, enemy_half)
                              : owned && near ? bg.sys->t36_.Dx(owner_x, owner, t36::kEffect) : bg.sys->t36_.Dx(x, t36::kNone, t36::kEffect);
                    if (x < 0.f) d += (std::min(d, -ox) - d) * std::min(1.f, -x / 60.f);  // (60: every beam's far end lies further out)
                    if (x > 640.f) d += (std::max(d, right) - d) * std::min(1.f, (x - 640.f) / 60.f);
                    return d;
                };
                const float dc = one(c, !a_near);  // (the first corner's end last: party_right.h Quad's order)
                return {one(a, a_near), dc};
            };
            if (beam_log)
                eg.beam_log = [this](bool star, float a, float da, float c, float dc) {
                    if (star) std::printf("beam star %.1f\n", static_cast<double>(da));
                    else std::printf("beam ends %.1f %.1f was %.1f %.1f view %.1f\n", static_cast<double>(da), static_cast<double>(dc), static_cast<double>(a - bg.ox), static_cast<double>(c - bg.ox), static_cast<double>(bg.vw));
                };
            // T63 (M174): the held weapon's piece moves with its holder (the effect's base object: the attacker), checked as its draw
            // (a piece drawn held logs and checks its holder's draw line before its drawn place: party_right.h Quad)
            eg.hold_shift = [this](float sdx) {
                if (!efc || holder == t36::kNone) return sdx;
                return t36::Shift::Canary() == 3 ? 0.f : bg.sys->t36_.Raw(holder_x);  // (FFD_T36_CANARY=hold: the M173 bug, unshifted)
            };
            eg.quad_log = [this](bool held, float x, int effect) {
                if (held && efc && holder != t36::kNone) bg.sys->t36_.Dx(holder_x, holder, t36::kEffect);
                t36::Shift::Quad(held, x - bg.ox, effect);
            };
        }
        t36::Owner owner = t36::kNone, holder = t36::kNone;
        float owner_x = 0.f, holder_x = 0.f, member_x = 0.f, enemy_x = 0.f, enemy_half = 0.f;
        bool efc = false, mixed = false;
        void Image(uint64_t tex, const float *f, int32_t flip, uint32_t c, int32_t mode) override {
            eg.DrawImageEx(tex, f[0], f[1], f[2], f[3], f[4], f[5], f[6], f[7], flip, c, mode);
        }
        void Anime(uint64_t a) override {
            if (const uint8_t *p = h.SprAt(a, mtx::kAnmSize)) mtx::AnmDraw(h.spr_mem, eg, p);
        }
        void Obj(uint64_t o) override {
            const BattleSystem &sys = *bg.sys;
            for (size_t i = 0; i < sys.actors_.size(); ++i) {
                const int k = sys.BtlSlot(i);
                if (k < 0 || Get64(sys.btl_->Act(k) + 0x648) != o) continue;
                sys.DrawActorAnime(*bg.game, i, bg.alpha);
                return;
            }
        }
        void Effect(uint64_t e) override {
            {  // T36: the effect's owner -- members' when its base / target objects are members (none an enemy), enemies' the other way
                const uint8_t *p = h.spr_mem.Read(e + 0xd0, 16);
                uint64_t ob = 0, ot = 0;
                if (p) std::memcpy(&ob, p, 8), std::memcpy(&ot, p + 8, 8);
                float xa = 0.f, xb = 0.f, ha = 0.f, hb = 0.f;
                const t36::Owner a = bg.sys->ObjOwner(ob, &xa, &ha), b = bg.sys->ObjOwner(ot, &xb, &hb);
                owner = a == t36::kNone ? b : b == t36::kNone || b == a ? a : t36::kNone;
                owner_x = a != t36::kNone ? xa : xb;
                holder = a != t36::kNone ? a : b, holder_x = owner_x;
                mixed = a != t36::kNone && b != t36::kNone && a != b;
                member_x = a == t36::kParty ? xa : xb, enemy_x = a == t36::kParty ? xb : xa, enemy_half = a == t36::kParty ? hb : ha;
                efc = true;
            }
            MirrorTrack want;  // (the draw writes the same state on a second run: each value is set before its use)
            want.neg = eg.m.a * eg.m.e - eg.m.b * eg.m.d < 0.f;
            mtx::EfcDraw(h.spr_mem, want, e, 0);
            const size_t from = eg.mirrors.size();
            eg.Enter(h.spr_mem, e, h.efc_mem.EfcPack());
            mtx::EfcDraw(h.spr_mem, eg, e, 0);
            eg.Leave();
            owner = holder = t36::kNone, efc = mixed = false;
            render::SetBlendMode(1);
            for (size_t i = 0; i < want.mirrors.size(); ++i)
                if (from + i >= eg.mirrors.size() || (want.mirrors[i] != eg.mirrors[from + i] && eg.mirrors[from + i] != 2))
                    ++eg.bad;
        }
    };
    // PARITY: GLUE-ADAPTER the quads MtxParticleManager::Draw (VERIFIED) asks for, under the battle's matrix
    void ParticleDraw() override {
        if (!L()) return;
        PixelSink sink(*this, *L());
        sink.owner = t36::kEnemy;  // (a dying monster's strips)
        const mtx::ParticleManager &m = L()->particles;
        const float back = 1.f - alpha;  // (drawn between the last two ticks' positions)
        for (uint64_t p = m.head; p; p = m.At(p).Q(8)) {
            mtx::ParticleQuad q;
            if (!mtx::ParticleDraw(m.At(p), &q)) continue;
            const std::array<float, 2> &was = L()->particle_prev[static_cast<size_t>(p - 1)];
            const float dx = (was[0] - m.At(p).F(0x24)) * back, dy = (was[1] - m.At(p).F(0x3c)) * back;
            sink.eg.DrawStrip(q, dx, dy);
        }
        sys->particle_quads_ += sink.eg.drawn;
        sys->particle_miss_ += sink.eg.miss;
    }
    void SpriteDraw() override {
        sys->draw_mirror_ = mat_s < 0.f;
        sys->draw_tx_ = mat_t;
        if (L()) {
            PixelSink sink(*this, *L());
            mtx::SprDraw(L()->spr_mem, sink, kSprBase);
            sys->efc_images_ += sink.eg.drawn;
            sys->efc_miss_ += sink.eg.miss;
            sys->efc_bad_ += sink.eg.bad;
            sys->efc_variants_ += static_cast<uint64_t>(sink.eg.variants);
        }
    }
    void StatusDispDraw() override { btl::StatusDispDraw(*sys->btl_, *this); }
    void TopMessageDraw() override {  // (T28: the bar as tall as the message's lines; the box and its texts: top)
        const char *t = reinterpret_cast<const char *>(sys->btl_->b.data() + 0x7c6d);
        const std::string line(t, strnlen(t, 0x7d74 - 0x7c6d));
        // PARITY: ENHANCEMENT (Milestone 194, T122 / TEXT ROOM): a script's line longer than the bar's text room (3 frame + 6 free i-mode px
        // each side; the pixel font is wider than Android's) breaks at its last space that fits, the bar two lines tall as for a two-line
        // message. FFD_T122_CANARY=topwide: one line (it reaches the frames).
        top_wrap = std::strcmp(T122Canary(), "topwide") != 0 ? WrapWords(line, right - left - 36.f) : std::string();
        if (top_wrap == line) top_wrap.clear();
        top_lines = Lines(top_wrap.empty() ? line : top_wrap);
        btl::TopMessageDraw(*sys->btl_, *this);
        top = false, top_lines = 1, top_wrap.clear();
    }
    std::string top_wrap;  // (T122: the top line as broken for the bar, empty: as it is)
    // Each line of `t` broken at its last space that keeps it within `room` px (a word longer than the room stays whole).
    static std::string WrapWords(const std::string &t, float room) {
        std::string out, line;
        size_t at = 0;
        while (at <= t.size()) {
            const size_t nl = std::min(t.find('\n', at), t.size());
            std::string rest = t.substr(at, nl - at);
            while (static_cast<float>(render::BitmapFont::TextWidth(rest, kScale)) > room) {
                size_t cut = rest.rfind(' ');
                while (cut != std::string::npos && cut > 0 && static_cast<float>(render::BitmapFont::TextWidth(rest.substr(0, cut), kScale)) > room)
                    cut = rest.rfind(' ', cut - 1);
                if (cut == std::string::npos || cut == 0) break;
                out += rest.substr(0, cut) + "\n";
                rest = rest.substr(cut + 1);
            }
            out += rest;
            if (nl >= t.size()) break;
            out += "\n";
            at = nl + 1;
        }
        return out;
    }
    void BottomMsgDraw() override {
        // PARITY: ENHANCEMENT (Milestone 194, T122 / TEXT ROOM): the pixel font is wider than Android's, so a page whose longest line would
        // run past the window's right room (3 frame + 6 free i-mode px from the view's edge) moves left as one block -- never nearer the left
        // frame than the same room. The verified lines, breaks and page stay. FFD_T122_CANARY=wide: the verified x (the line runs out).
        bottom_dx = 0.f;
        if (std::strcmp(T122Canary(), "wide") != 0) {
            const btl::Battle &bt = *sys->btl_;
            const uint8_t *B = bt.b.data();
            const auto u64 = [](const uint8_t *q) { uint64_t v = 0; std::memcpy(&v, q, 8); return v; };  // (little-endian, as the image)
            float most = 0.f;
            for (int64_t j = 0; j < 4; ++j) {
                const int64_t i = static_cast<int64_t>(ability::S32(B + 0x7d8c)) + j;
                if (!(static_cast<int32_t>(i) < ability::S32(B + 0x7d88))) break;
                const uint8_t *slot = bt.Mem(u64(B + 0x7d80) + static_cast<uint64_t>(i) * 8u, 8);
                if (!slot) continue;
                std::string line;
                for (uint64_t p = u64(slot); p; ++p) {
                    const uint8_t *c = bt.Mem(p, 1);
                    if (!c || !*c || line.size() > 512) break;
                    line.push_back(static_cast<char>(*c));
                }
                most = std::max(most, static_cast<float>(render::BitmapFont::TextWidth(line, kScale)));
            }
            const float at = ox + 0x78, room = 18.f;
            if (at + most > right - room) bottom_dx = std::max(left + room - at, right - room - (at + most));
        }
        bottom = true;
        btl::BottomMsgDraw(*sys->btl_, *this);
        bottom = false;
        static const bool log = std::getenv("FFD_T122_LOG") != nullptr;
        if (log && page != last_page) std::fputs(page.c_str(), stdout), last_page = page;
        page.clear();
    }
    bool bottom = false;                   // (T122: drawing the bottom message's lines)
    float bottom_dx = 0.f;                 // (T122: the page's shift left when its longest line would run out)
    std::string page, last_page;           // (T122's log: this frame's lines, the last logged)
    // PARITY: ENHANCEMENT (Milestone 145, PHASE2.md T20) during a target choice (+0x7c4c) the bottom row stays as it is: the VERIFIED
    // DrawPlayerParamWindow and DrawEnemyParamWindow in their places instead of the full-width target-mode window, so the names the user
    // picks from are the enemy window's (bottom left) and the party window's. The enemy window's CalcEnemyGroup / CheckEnemyPosition writes
    // are undone (the original draws no enemy window here, so the live state stays the original's). FFD_ROW_CANARY=tmode draws the
    // original's full-width window again (tools/check_row.py: the party window moved -> must fail).
    void DrawPlayerParamWindowTargetMode() override {
        static const bool canary = [] { const char *c = std::getenv("FFD_ROW_CANARY"); return c && !std::strcmp(c, "tmode"); }();
        if (canary) {
            map = 1;
            btl::DrawPlayerParamWindowTargetMode(*sys->btl_, *this);
            map = 0;
            AutoMark();
            return;
        }
        DrawPlayerParamWindow();
        const std::vector<uint8_t> keep = sys->btl_->b;
        DrawEnemyParamWindow();
        sys->btl_->b = keep;
    }
    // PARITY: ENHANCEMENT (Milestone 142, PHASE2.md T23) the AUTO mark: shown exactly while the original's auto button (the command
    // item list's button 1, +0x12; BattleMain's toggle, kept between battles by +0x6e35) is on: sys_standin.png's AUTO (17 x 7 i-mode
    // pixels, 2 x 2 each), its middle row on the party window's top frame line (DrawWindow 0x113), its right edge 2 i-mode pixels left of
    // the window's outer right edge (the view's). FFD_AUTO_LOG=1: "automark <battle> <step> <0|1>" per frame (tools/check_automark.py against
    // the tick's "autostate" lines and the battle trace's K lines); FFD_AUTO_CANARY=1 draws a port copy of the state one tick late (must fail).
    void AutoMark() {
        if (!sys->live_) return;
        const LiveBtlHooks &h = *sys->live_;
        const uint8_t *aut = h.CommandItem(1);
        bool on = aut && aut[0x12];
        static const bool canary = std::getenv("FFD_AUTO_CANARY") != nullptr, log = std::getenv("FFD_AUTO_LOG") != nullptr;
        if (canary) {
            static int tick = -1;
            static bool was = false, shown = false;
            if (h.auto_step != tick) tick = h.auto_step, shown = was, was = on;
            on = shown;
        }
        if (log) std::printf("automark %d %d %d\n", h.auto_battle, h.auto_step - 1, on ? 1 : 0);
        if (!on) return;
        const render::Texture *tex = syspic::SheetArt(game->assets(), 2);
        if (!tex) return;
        const float x = std::floor((right - 4.f - 34.f) * 0.5f) * 2.f, y = BarTopAt(oy) - 6.f;
        render::DrawSpriteRegion(*tex, render::Rect{0, 16, 17, 7}, render::SnapPx(x), render::SnapPx(y), 2.f, false,
                                 render::Color{1.f, 1.f, 1.f, 1.f});
    }
    // PARITY: ENHANCEMENT (Milestone 144, PHASE2.md T22) while a list page is open the party window stays at its place (the VERIFIED
    // DrawPlayerParamWindow, as on the command page); the VERIFIED DrawSkillInfoWindow runs as it is, its text (the chosen entry's) becomes
    // the bar list's help line (BattleSystem::DrawBarList: its other texts, the member's name and MP, are the party window's)
    bool capture = false;
    std::string cap_text;
    void DrawSkillInfoWindow() override {
        DrawPlayerParamWindow();
        capture = true;
        cap_text.clear();
        btl::DrawSkillInfoWindow(*sys->btl_, *this);
        capture = false;
        sys->bar_help_ = cap_text;
    }
    void DrawPlayerParamWindow() override {
        gauges = true;
        map = 1;
        btl::DrawPlayerParamWindow(*sys->btl_, *this);
        map = 0;
        gauges = false;
        AutoMark();
        static const bool canary = [] { const char *c = std::getenv("FFD_ROW_CANARY"); return c && !std::strcmp(c, "cmd"); }();
        if (canary && !sys->CommandOpen()) {  // (T22's canary: the command window drawn while nobody's list is open -> check_row.py fails)
            sys->DrawWindow(row.cmd_x, BarTopAt(oy), row.cmd_w, vh - BarTopAt(oy));
            if (RowLogOn()) std::printf("rowwin W C %.0f %.0f %.0f open=0\n", row.cmd_x, row.cmd_w, vw);
        }
    }
    void DrawEnemyParamWindow() override {
        map = 2;
        btl::DrawEnemyParamWindow(*sys->btl_, *this);  // (CalcEnemyGroup's state writes run)
        // PARITY: ENHANCEMENT (Milestone 156, the user's guide (b): the count column shows a group of one too -- "Lesser Lopros 1"): the
        // group's count from the verified CalcEnemyGroup's records (+0x816c), at the verified count's place (0xa2, right-aligned 0xc)
        for (int32_t k = 0; k < 5; ++k) {
            const uint8_t *e = sys->btl_->b.data() + 0x816c + 8 * static_cast<size_t>(k);
            if (ability::S32(e) != -1 && ability::S32(e + 4) == 1) DrawValueString(1, 0xa2, 0x118 + 0x15 * k, 0xc);
        }
        map = 0;
    }
    // FFD_ROW_LOG=1 (tools/check_row.py): each frame's row windows and the texts / pictures in them, in view pixels.
    static bool RowLogOn() {
        static const bool on = std::getenv("FFD_ROW_LOG") != nullptr;
        return on;
    }
    void RowLog(const char *what, float x, float w) const {
        if (RowLogOn()) std::printf("rowwin %s %c %.0f %.0f %.0f\n", what, map == 1 ? 'P' : map == 2 ? 'E' : 'C', x, w, vw);
    }
    void RowItem(const char *kind, float x, float y, float w, const std::string &t) const {
        if (RowLogOn()) std::printf("rowtext %s %.0f %.0f %.0f %s\n", kind, x, y - oy, w, t.c_str());
    }
    void BattleScaduleWinDraw() override { btl::BattleScaduleWinDraw(*sys->btl_, *this); }
    // GameClass::DrawCursor (the hand cursor) at the position the VERIFIED DrawTargetCursor chose, in the 640 x 384
    // logic frame, with its flip and alpha.
    void DrawCursor(int32_t x, int32_t y, int32_t flip, int32_t a) override {
        // T36: the hand moves with its target (anchored at the target's middle: DrawTargetCursor's x + 0xe + 24, y + 0xc; mirrored: x + 0xe - 24)
        const float tx = static_cast<float>(x) + (flip & 1 ? -10.f : 38.f), ty = static_cast<float>(y) + 12.f;
        float at = tx;
        const t36::Owner who = sys->NearOwner(tx, ty, &at);
        cursor::DrawHand(*game, ox + static_cast<float>(x) + sys->t36_.Dx(at, who, t36::kCursor), oy + static_cast<float>(y), flip, a);
        ++sys->draw_cursors_;
    }
    void MenuWidgetDraw(uint64_t widget) override {
        if (!sys->live_) return;
        const LiveBtlHooks &h = *sys->live_;
        for (int k = 0; k < 6; ++k) {
            if (widget != h.StoreWidget(k)) continue;
            if (k == 0) {  // PARITY: ENHANCEMENT (T22) the command list, one column at a time, in the bottom row (drawn only while it is open)
                const float top = BarTopAt(oy);
                sys->DrawWindow(row.cmd_x, top, row.cmd_w, vh - top);
                if (RowLogOn()) std::printf("rowwin W C %.0f %.0f %.0f open=%d\n", row.cmd_x, row.cmd_w, vw, sys->CommandOpen() ? 1 : 0);
                sys->DrawCommandColumn(*game, row.cmd_x, oy, row.cmd_w, vh);
            } else if (k == 1 || k == 2 || k == 5) {  // PARITY: ENHANCEMENT (Milestone 144, T22 / T21) in the bar (BattleMenuDraw's pages 2..5)
                if (k == 5) sys->bar_help_ = HandHelp();
                sys->DrawBarList(*game, k, left, BarTopAt(oy), row.party_x + kShared - left, vh, oy);
            } else if (k >= 3) {  // a target window (SelectTargetDraw's widget k + 3)
                // PARITY: ENHANCEMENT (Milestone 145, PHASE2.md T20) the target list window is not drawn: the verified code still builds
                // and runs it (its rows, buttons, +0x7c54 / +0x7c5c, the pad's Left / Right / LT / RT); the battlefield hands and the
                // bottom row's names show the choice. FFD_ROW_CANARY=tlist draws it again (check_row.py: "rowwin W T" -> must fail).
                static const bool canary = [] { const char *c = std::getenv("FFD_ROW_CANARY"); return c && !std::strcmp(c, "tlist"); }();
                if (!canary) return;
                float tw = 0.f;
                const auto rows = h.Rows(k);
                for (const auto &r : rows) tw = std::max(tw, static_cast<float>(render::BitmapFont::TextWidth(r.first, kScale)));
                const float bw = tw + 56.f, bh = 26.f * static_cast<float>(std::max<size_t>(1, std::min<size_t>(rows.size(), 4))) + 16.f;
                const float bx = std::floor(ox + 320.f - bw * 0.5f), by = oy + 8.f;
                if (RowLogOn()) std::printf("rowwin W T %.0f %.0f %.0f\n", bx, bw, vw);
                sys->DrawWindow(bx, by, bw, bh);
                sys->DrawMenuList(*game, k, bx, by, bw, bh);
            }
            return;
        }
    }
    // The hands' window's help line: the item text of the entry the hand is on, or of the held item (on the two hands' rows and the held
    // item's row: what the VERIFIED DrawSkillInfoWindow's id 6 path shows, MEMBER_STATUS +0x4e + 2 * hand's text).
    std::string HandHelp() {
        const LiveBtlHooks &h = *sys->live_;
        const auto v = h.BarView(5);
        if (h.hands == 0 || h.hands_p < 1 || h.hands_p > static_cast<int>(v.size())) {
            const uint8_t *el = h.P(h.Ptr(0x6e68), 0xb8), *act = h.MenuAct();
            const int32_t who = act ? ability::S32(act + 0x10) : -1;
            if (!el || !sys->btl_g_ || who < 0 || who >= ability::kRosterSize) return {};
            const int32_t id = ability::S16(sys->btl_g_->roster[static_cast<size_t>(who)].data() + 0x4e + 2 * static_cast<size_t>(ability::S32(el + 0xb0) & 1));
            return id >= 1 ? ItemText(id, 1) : std::string();
        }
        const auto rows = h.Rows(5);
        const int32_t i = v[static_cast<size_t>(h.hands_p - 1)];
        const int32_t id = i >= 0 && i < static_cast<int32_t>(rows.size()) ? rows[static_cast<size_t>(i)].second : 0;
        return id >= 1 ? ItemText(id, 1) : std::string();
    }
    std::string SystemMessage(int32_t id) override {
        LiveTextHost th = sys->TextHost(game, sys->btl_.get());
        return text::GetSystemMessage(th, MenuText(id));
    }
    // [GameClass+0x4de00]: system_message.dat's section 0 as stored (emu_view's table).
    std::string MenuText(int32_t idx) override { return std::string(game->assets().Msg(idx)); }
    std::string ItemName(int32_t id) override {
        return game->assets().PairName(6, id);
    }
};

// PARITY: GLUE-ADAPTER the frame: the VERIFIED btl::BattleSceneDraw on the live image through BattleGfx
void BattleSystem::Draw(GameCore &game, float alpha) const {
    draw_alpha_ = alpha;
    game_for_box_ = &game;
    if (!active_ || !btl_) return;
    if (paused_) alpha = 0.f;  // frozen: no sub-tick interpolation
    const render::Viewport &v = game.view();
    BattleGfx g;
    g.sys = this;
    g.game = &game;
    g.alpha = alpha;
    g.ox = std::floor(v.safe_x);
    g.oy = std::floor(v.safe_y);
    g.vw = static_cast<float>(v.vw);
    g.vh = static_cast<float>(v.vh);
    g.left = v.edge_x, g.right = g.vw - v.edge_x, g.top_y = v.edge_y;
    {  // T36: the frame's shift; the band starts right of the furthest enemy home (the object's +0x1c: the sprite's middle)
        float far = 0.f;
        for (int k = 5; k < btl::kActors; ++k) {
            const uint8_t *a = btl_->Act(k);
            const uint8_t *o = a[0] ? btl_->Mem(Get64(a + 0x648), 0xcc) : nullptr;
            float hx;
            if (o && (std::memcpy(&hx, o + 0x1c, 4), hx > far)) far = hx;
        }
        // T49 (Milestone 160): Party Position "Original" = no shift (FFD_T49_CANARY=shift: the shift kept under Original; block t49 must fail).
        static const bool t49_canary = [] { const char *e = std::getenv("FFD_T49_CANARY"); return e && std::strcmp(e, "shift") == 0; }();
        const bool on = !game.assets().settings.party_original || t49_canary;
        t36_.Frame(g.vw, g.ox, v.scale, (btl_->b[0x7de8] & 4) != 0, far, on, v.edge_x);
        static int told = -1;  // (once per value; check_settings.py and block t49 read it: the row's word and the frame's shift)
        if (told != (on ? 1 : 0))
            told = on ? 1 : 0, std::printf("t49: party position %s, shift %.2f\n", game.assets().settings.party_original ? "original" : "new", t36_.off);
    }
    render::FillRect(0.f, 0.f, g.vw, g.vh, {0.f, 0.f, 0.f, 1.f});
    btl_->game_17568 = age_;  // GameClass+0x17568 (the frame counter): the battle's ticks
    efc_images_ = 0;
    // (the effect draw's writes were applied by this tick's StepDraw; a pixel frame leaves the state as it was)
    std::optional<LiveBtlHooks::EfcSnap> snap;
    std::vector<uint8_t> objs;
    if (live_) {
        snap = live_->Snap();
        objs = btl_objs_;
        if (!paused_) live_->LerpEffects(alpha);  // B6 (restored with the snapshot below)
    }
    if (game.ticks() != fills_tick_) {  // B6: a new tick's first frame: its fills become the previous tick's
        if (fills_tick_ + 1 == game.ticks()) fills_prev_ = fills_cur_;
        else fills_prev_.clear();
        fills_tick_ = game.ticks();
        gauge_prev_ = gauge_cur_;
    }
    fills_cur_.clear();
    fills_n_ = 0;
    g.Layout();
    if (BattleGfx::RowLogOn()) {  // (T22's checks: the frame, the original's menu state, the acting member's gauge)
        const uint8_t *B = btl_->b.data();
        uint64_t ap = 0;
        std::memcpy(&ap, B + 0x6e20, 8);
        const int ak = B[0x6e0d] && ap ? btl_->ActorOf(ap) : -1;
        const uint8_t *act = ak >= 0 ? btl_->Act(ak) : nullptr;
        const bool ready = act && ability::S32(act + 0x408) >= ability::S32(act + 0x40c);
        std::printf("rowframe %llu %d %d %d party_w=%.0f enemy_w=%.0f fallback=%d tgt=%d\n", static_cast<unsigned long long>(game.ticks()), B[0x6e0d] ? 1 : 0, ready ? 1 : 0, CommandOpen() ? 1 : 0,
                    g.row.party_w, g.row.enemy_w, g.row.fallback, !B[0x7d78] && B[0x7c4c] ? 1 : 0);
        std::printf("rowroom %.0f %.0f %d\n", g.row.room, g.row.gap, g.row.fallback);
        std::printf("rowenemy %.0f %.0f %d %d %.0f\n", g.row.ename_x, g.row.ename_room, g.row.elong ? 1 : 0, g.row.merged ? 1 : 0, g.row.count_now);
        // (M195, T132: the turn whose list decided the command window, its place and the widest command's room it holds; check_row "cmdfit")
        std::printf("rowcmdfit %d %d %.0f %.0f %.0f %.0f\n", cmd_fit_seq_, cmd_fit_actor_, g.row.cmd_x, g.row.cmd_w, cmd_fit_widest_, g.row.room);
        std::printf("rowplan %.0f %.0f %.0f %.0f %.0f %.0f %.0f %.0f %.0f\n", BarTopAt(g.oy) - g.oy, g.row.ppad, g.row.pstep, g.vh - g.oy, kFieldH,
                    g.row.cmd_w, g.row.epad, g.row.estep, DigitInkTop());  // (T117: the other windows' plan, the digits' ink top)  // (T29: the command width and the bar lists' floor that place the windows)
    }
    btl::BattleSceneDraw(*btl_, g);
    if (live_ && cursor::Checking()) {  // what the step's own pass asked for (StepDrawGfx: the trace's C line)
        // (T36: the hand and the marker at a member's place moved by the party's shift, game/party_right.h; its own check names the owner)
        for (const auto &c : live_->step_cursors)
        {
            float at = static_cast<float>(c[0]) + (c[2] & 1 ? -10.f : 38.f);
            NearOwner(at, static_cast<float>(c[1]) + 12.f, &at);
            cursor::Expect(cursor::kHand, g.ox + static_cast<float>(c[0]) + t36_.Raw(at), g.oy + static_cast<float>(c[1]), c[2], c[3]);
        }
        for (const auto &m : live_->step_markers) {
            float mx = m.x;
            NearOwner(m.x, m.y, &mx);
            if (const auto at = cursor::MarkerPlace(game, m.time, m.flip, g.ox + m.x + t36_.Raw(mx), g.oy + m.y))
                cursor::Expect(cursor::kMarker, at->first, at->second, m.flip & 1, m.alpha);
        }
    }
    if (live_) {  // GameClass::MainDraw: the list over the scene
        struct Boxes final : sprites::Gfx {
            BattleGfx &g;
            uint32_t color = 0;
            explicit Boxes(BattleGfx &x) : g(x) {}
            bool TextureSize(int32_t, int32_t *, int32_t *) override { return false; }  // (the battle puts boxes there only)
            // (the battle orders boxes only, SpriteClass::BoxFSet: anything else is reported)
            void Image(int32_t, float, float, float, float, float, float, float, float, int32_t, int32_t) override { Unhandled("battle boxes", 1); }
            void Color(int32_t c) override { color = static_cast<uint32_t>(c); }
            void Rect(int32_t, int32_t, int32_t, int32_t) override { Unhandled("battle boxes", 2); }
            void FillRect(int32_t x, int32_t y, int32_t w, int32_t h) override { g.Fill(x, y, w, h, color); }
            void Text(const std::string &, int32_t, int32_t, int32_t) override { Unhandled("battle boxes", 3); }
            void TextBreak(const std::string &, int32_t, int32_t, int32_t) override { Unhandled("battle boxes", 4); }
        } boxes(g);
        sprites::List shown = live_->bars;
        shown.Draw(boxes);
    }
    if (efc_images_ > 0) ++efc_frames_, efc_img_total_ += efc_images_;
    // PARITY: ENHANCEMENT test hook: FFD_EFC_FRAMES=1 prints each frame's effect image count (screenshot timing)
    if (efc_images_ > 0 && std::getenv("FFD_EFC_FRAMES")) std::printf("battle: frame effect images %d\n", efc_images_);
    if (live_) {
        live_->Restore(*snap);
        std::memcpy(const_cast<uint8_t *>(btl_objs_.data()), objs.data(), objs.size());
    }
}


namespace {

}  // namespace


// PARITY: GLUE-ADAPTER table loading
bool BattleSystem::LoadData(GameCore &game, std::string *error) {
    if (data_loaded_) return true;
    GameAssets &a = game.assets();
    std::vector<uint8_t> boot;
    if (!a.obb->Read("boot_data.dat", &boot)) {
        if (error && error->empty()) *error = "main.obb: missing boot_data.dat";
        return false;
    }
    std::string why;
    if (!magic_.Parse(boot, &why)) std::printf("battle: no magic table: %s\n", why.c_str());
    if (!a.obb->Read("chara_set.dat", &chara_set_raw_)) std::printf("battle: no chara_set.dat\n");
    abil_ok_ = a.tables && a.tables->magic_count > 0;
    if (abil_ok_) abil_ = *a.tables;
    if (!abil_ok_) std::printf("battle: no ability tables\n");
    else
        std::printf("battle: ability tables: %d spells, %d jobs, %d commands, %d passives\n", abil_.magic_count,
                    abil_.job_count, abil_.command_count, abil_.passive_count);
    levels_.Load(abil_.levels);
    weapon_fx_ = a.weapon_fx;
    monsters_.Load(abil_.monsters);
    items_.Load(abil_.items, abil_.magic);
    if (!abil_ok_ || monsters_.size() == 0 || levels_.empty()) {
        if (error && error->empty()) *error = "boot_data.dat: bad tables";
        return false;
    }
    data_loaded_ = true;
    std::printf("battle: data: form.bin, boot_data.dat %zu monsters, %d levels\n", monsters_.size(),
                levels_.max_level());
    if (!a.obb->Read("bsc.dat", &bsc_)) std::printf("battle: no bsc.dat (battle scripts)\n");
    if (!a.obb->Read("btlefc_sp.dat", &btlefc_)) std::printf("battle: no btlefc_sp.dat (battle effects)\n");
    if (!a.obb->Read("btlanm_sp.dat", &btlanm_)) std::printf("battle: no btlanm_sp.dat (battle model animations)\n");
    return true;
}

// EQUIP / JOB_CHANGE's calls (the verified btl::MenuEquip, menucls::UnEquip, menucls::ChangeJob) on a copy of the live
// GameClass image with the event system's bag; the member's record and the bag go back.
// PARITY: GLUE-ADAPTER
bool BattleSystem::MenuMemberCall(fieldscript::Fn f, int a, int b, int c, const std::array<int, 8> &party,
                                  fieldscript::Inventory &inv, bool strong) {
    auto g = MenuState(party);
    if (!g) return false;
    auto &count = inv.count[static_cast<size_t>(inv.bag)];
    auto &order = inv.order[static_cast<size_t>(inv.bag)];
    g->item_count = count;
    g->item_order = order;
    struct CallHost final : menucls::Host {
        ability::GameState *g = nullptr;
        bool equip_status = false;  // (T150's SetEquipStrong only: the script's own calls keep their answers)
        int32_t Call(menucls::Fn fn, std::initializer_list<int32_t> args) override {
            if (fn == menucls::kSetJobStatus && args.size() == 2)
                ability::SetJobStatus(*g, g->roster[static_cast<size_t>(*args.begin())], *(args.begin() + 1) != 0);
            if (equip_status && fn == menucls::kSetMemberEquipStatus && args.size() == 1)
                ability::SetMemberEquipStatus(*g, g->roster[static_cast<size_t>(*args.begin())]);
            return 0;
        }
        void Sprintf(const char *fmt, std::initializer_list<int32_t> ints) override {
            std::printf("menu: %s (%d)\n", fmt, ints.size() ? *ints.begin() : 0);
        }
    } host;
    host.g = g.get();
    menucls::Menu menu;
    menucls::Ctx ctx{menu, *g, host};
    bool ok = false;
    int member = a;
    if (f == fieldscript::kEquip) {
        member = c;
        ok = btl::MenuEquip(*g, a, b, c);
    } else if (f == fieldscript::kUnEquip) {
        member = b;
        ok = menucls::UnEquip(ctx, a, b);
    } else {
        ok = menucls::ChangeJob(ctx, a, b);
        if (strong) host.equip_status = true, menucls::SetEquipStrong(ctx, a);
    }
    TakeMenuRecord(*g, member);
    count = g->item_count;
    order = g->item_order;
    return ok;
}

// PARITY: GLUE-ADAPTER the verified InitMemberAbilitySlot(m, false) on the record
void BattleSystem::InitAbilitySlot(int member) {
    if (abil_ok_) ability::InitMemberAbilitySlot(Live(), Record(member), false);
}

// PARITY: GLUE-ADAPTER the verified SetMemberEquipStatus on the record
void BattleSystem::RefreshEquipStatus(int member) {
    if (abil_ok_) ability::SetMemberEquipStatus(Live(), Record(member));
}

// PARITY: GLUE-ADAPTER GameClass view for party growth
void BattleSystem::FillGrowth(ability::GameState &g) const {
    g.t = &abil_;
    g.bag = 0;
    g.party = 0;
    g.party_slots.fill(-1);
    if (bag_) {
        g.party_magic[0] = bag_->global_magic();
        g.party_ability[0] = bag_->global_ability();
        for (size_t k = 0; k < 3; ++k) g.job_open[k] = bag_->jobs()[k];
        for (size_t k = 0; k < 5; ++k) g.fixed_stats[k] = bag_->memory()[k];
    } else {
        g.job_open[0] = 2;  // ReadStartData @ 0x3e0688
        g.fixed_stats.fill(10);  // InitGameData @ 0x3dfd2c
    }
}

// PARITY: GLUE-ADAPTER the live GameClass image with FillGrowth's words from the field state
// PARITY: GLUE-ADAPTER forwarder to the verified GameClass::IsAbilityLearn @ 0x3e4e40 (battle_script.cpp)
bool BattleSystem::IsAbilityLearn(int32_t member, int32_t ability) { return btl::IsAbilityLearnIdx(Live(), member, ability); }

// PARITY: GLUE-ADAPTER the live GameClass image with the field's party-wide words
ability::GameState &BattleSystem::Live() {
    live_g_->t = &abil_;
    FillGrowth(*live_g_);
    return *live_g_;
}

// HP / MP, STR..MND, ATK / accuracy / DEF / EVA: GameClass::SetJobStatus(m, false) @ 0x3e0f90 -> SetMemberEquipStatus
// @ 0x3e4040, both VERIFIED under unicorn (member_ability.cpp, emu_growth), on the member's record.
// PARITY: GLUE-ADAPTER SetJobStatus(m, false) (VERIFIED, member_ability.cpp) on the record
void BattleSystem::RecalcStats(int member) {
    if (!abil_ok_ || abil_.levels.empty()) return;
    ability::SetJobStatus(Live(), Record(member), false);
}

// PARITY: GLUE-ADAPTER a party member's display record (names, pictures, the log's numbers); the battle runs on BTLACT `slot`
BattleSystem::Actor BattleSystem::PartyActor(GameCore &game, int member, int slot, const std::string &name) {
    const GameAssets &a = game.assets();
   const PartyMemberState s = View(member);
    Actor p;
    p.id = member;
    p.slot = slot;
    p.name = !name.empty() ? name : std::string(a.messages.Get(4, member, a.language));
    if (p.name.empty()) p.name = lang::Tr("Member ") + std::to_string(member);
    p.hp = s.hp;
    p.max_hp = s.max_hp;
    p.attack = s.attack;
    p.defence = s.defence;
    p.agility = s.agility;
    p.accuracy = s.accuracy;
    p.level = s.level;
    p.back_row = s.back_row;
    // Back row: further from the enemies (to the right).
    p.x = 520.f + static_cast<float>(slot) * 10.f + (p.back_row ? kBackRowDx : 0.f);
    p.y = 70.f + static_cast<float>(slot) * 50.f;
    const int image = ability::S16(&Record(member)[0xb6]);  // (MEMBER_STATUS: the walking look)
    SetCharaLook(game, p, image);
    return p;
}

// PARITY: GLUE-ADAPTER the actors' display records (names, pictures, log); the battle state itself is the VERIFIED btl::InitBtl (InitBattleImage; Milestone 65: SetBtlEnemyModel VERIFIED inside it). PARITY-TODO(BattleClass::SetBtlEnemyParam @ 0x39b498: MtxAnmCtrl::CopyAnimeData, the sprites' frame size)
bool BattleSystem::Start(GameCore &game, const BattleSetup &setup, std::string *error) {
    GameAssets &a = game.assets();
    if (!LoadData(game, error)) return false;
    cmd_fit_w_ = 0.f, cmd_fit_widest_ = 0.f, cmd_fit_actor_ = -1, cmd_fit_open_ = false;  // (T132: a new fight, no member's list yet)
    bar_wide_ = -1, bar_elong_ = -1.f;                  // (T110, M193: decided at this fight's first frame)
    const fieldload::Encount &enc = setup.enc;  // the VERIFIED ScriptEncount + LoadFormation's result
    if (enc.count <= 0) {
        if (error) *error = "form.bin: no formation " + std::to_string(enc.w[0]);
        return false;
    }
    std::vector<fs::FormationEnemy> enemies;
    for (int32_t i = 0; i < enc.count; ++i) {
        const auto &r = enc.enemy[static_cast<size_t>(i)];
        enemies.push_back({r[0], r[1], r[2], static_cast<uint8_t>(r[3])});
    }
    actors_.clear();
    // BattleClass::InitDropData @ 0x39c920 (called from ChrActionExec /
    // ScriptEncount): no EXP / gil / AP / items won yet.
    if (!btl_) {
        btl_ = std::make_unique<btl::Battle>();
        btl_g_ = std::make_unique<ability::GameState>();
    }
    // The BattleClass object outlives a battle in the original: +0x6e35 (the auto button's state,
    // BattleSceneEnd writes it, BattleSceneInit reads it back) carries over.
    const uint8_t auto_flag = btl_->b[0x6e35];
    std::fill(btl_->b.begin(), btl_->b.end(), 0);
    btl_->b[0x6e35] = enc.auto_off ? uint8_t{0} : auto_flag;  // LoadFormation @ 0x3abb24
    btl::InitDropData(*btl_);
    PrepareBattleImage();
    paused_ = false;
    scripted_ = enc.script != 0;
    lose_goes_on_ = (enc.w[4] & 2) != 0;
    result_ = BattleResult::None;
    end_mode_ = 0;
    exp_won_ = gil_won_ = exp_share_ = 0;
    // Enemies: formation positions are the sprite centres in the i-mode
    // style 256 x 200 battle field; the port maps it onto the left 60 % of
    // the 640 x 272 field.
    std::vector<fs::FormationEnemy> placed;  // the formation records InitBtlEnemyParam reads
    for (const fs::FormationEnemy &fe : enemies) {
        if (placed.size() >= static_cast<size_t>(btl::kActors - btl::kPartySlots)) break;
        const fs::MonsterData *m = monsters_.Get(fe.monster);
        if (!m) continue;
        Actor e;
        e.enemy = true;
        e.slot = btl::kPartySlots + static_cast<int>(placed.size());
        e.id = fe.monster;
        e.name = a.RecordName(gmain::kOfMonster, fe.monster);
        if (e.name.empty()) e.name = "Monster " + std::to_string(fe.monster);
        e.hp = e.max_hp = std::max(1, m->hp);
        e.attack = m->attack;
        e.defence = m->defence;
        // The AGI roll (SetBtlEnemyParam @ 0x39b31c) runs in InitBtl; the image's +0x68 comes back
        // in InitBattleImage.
        e.agility = m->agility;
        placed.push_back(fe);
        e.accuracy = m->accuracy;
        e.level = m->level;
        e.exp = m->exp;
        e.gil = m->gil;
        e.x = 40.f + static_cast<float>(fe.x) * 1.4f;
        e.y = 36.f + static_cast<float>(fe.y) * 1.0f;
        if (m->image >= 0x200) {
            SetCharaLook(game, e, m->image - 0x200);
        } else {
            std::string name = "mon" + std::to_string(m->image) + "_" + std::to_string(m->palette) + ".dat";
            if (!a.obb->Find(name)) name = "mon" + std::to_string(m->image) + "_0.dat";
            e.tex = Texture(game, name);
            AndroidImageSize(game, name, &e.android_w, &e.android_h);
        }
        actors_.push_back(e);
    }
    // The party by its slots: an empty slot stays empty (GetPartyMemberID(k) -1: BTLACT k is not present; Milestone 115: the members
    // moved up before).
    for (size_t si = 0; si < setup.party.size(); ++si)
        if (setup.party[si] >= 0) actors_.push_back(PartyActor(game, setup.party[si], static_cast<int>(si), setup.names[si]));
    counter_text_ = std::string(a.Msg(kMsgCounter));
    if (counter_text_.empty()) counter_text_ = "Counter";
    from_white_ = setup.from_white;
    {
        const GameSettings &st = game.assets().settings;
        message_scale_ = GameSettings::SpeedFactor(st.message_speed);
        remember_cursor_ = st.cursor_remember;
        if (btl_) {  // GameClass+0x1a14c / +0x1a158 (the config block BattleMain / BattleMenuExec read)
            btl_->wait_mode = st.battle_wait ? 0 : 1;
            btl_->cursor_memory = st.cursor_remember ? 1 : 0;
        }
        std::printf("battle: config speed %d, messages %d, cursor %s, mode %s\n", st.battle_speed, st.message_speed,
                    st.cursor_remember ? "remember" : "return", st.battle_wait ? "wait" : "active");
    }
    StartLive(game);
    if (!live_) {  // the live battle needs the ability tables (boot_data.dat)
        if (error) *error = "battle: boot_data.dat ability tables missing";
        return false;
    }
    InitBattleImage(game, setup, placed);
    if (std::getenv("FFD_BTL_MAXSTAT")) MaxStatForTest();  // (test hook, M193: T110's max case)
    if (const char *w = std::getenv("FFD_BTL_ACTWORD")) ActWordsForTest(w);  // (test hook, M201: T141's statuses)
    PullActors();
    for (int k = 0; k < btl::kActors && live_; ++k) prev_hp_[static_cast<size_t>(k)] = ability::S32(btl_->Act(k) + 0x30);
    std::string bg = "btlbg" + std::to_string(enc.w[1]) + "_" + std::to_string(enc.w[2]) + ".dat";  // LoadBtlBg @ 0x397e60
    bg_ = Texture(game, bg);
    live_->ReadResourceImageForICP("sysimg1_0.dat", 2);  // (BootSceneInit's slot 2: the damage digits, the status marks)
    AndroidImageSize(game, bg, &live_->tex_logic[12].first, &live_->tex_logic[12].second);
    if (bg_) live_->pal.Loaded(12);  // (LoadBtlBg's ReadResourceImageForICP(name, 12))
    if (bg_)
        std::printf("battle: background %s = %s\n", bg.c_str(),
                    bg_->kind == OverrideKind::Imode ? (bg_->source + " (i-mode backdrop)").c_str() : "main.obb");
    active_ = true;
    phase_ = Phase::Intro;
    age_ = 0;
    auto_boss_ = enc.auto_off;
    std::printf("battle: formation %d (%zu enemies%s%s%s, script %d):", enc.w[0], enemies.size(),
                enc.auto_off ? ", auto off" : "", lose_goes_on_ ? ", losing goes on" : "", scripted_ ? ", scripted" : "",
                enc.script);
    for (const Actor &e : actors_)
        if (e.enemy) std::printf(" %s #%d HP %d atk %d def %d agi %d", e.name.c_str(), e.id, e.hp, e.attack, e.defence,
                                 e.agility);
    std::printf("\n");
    for (const Actor &p : actors_)
        if (!p.enemy) {
            const PartyMemberState ms = View(p.id);
            std::printf("battle: party %s LV %d HP %d/%d atk %d def %d agi %d acc %d%s, MP %d/%d STR %d AGI %d VIT %d INT %d "
                        "MND %d, counter %d%%, slots %d [%d %d %d %d %d %d], job %d\n",
                        p.name.c_str(), ms.level, p.hp, p.max_hp, p.attack, p.defence, p.agility, p.accuracy,
                        p.back_row ? ", back row" : "", ms.mp, ms.max_mp, ms.strength, ms.agility_stat, ms.vitality,
                        ms.intellect, ms.spirit, ms.counter_rate, ms.slot_count, ms.slots[0], ms.slots[1], ms.slots[2],
                        ms.slots[3], ms.slots[4], ms.slots[5], JobOf(ms));
        }
    for (const Actor &e : actors_) {
        if (!e.tex) continue;
        std::printf("battle: sprite %s = %s%s\n", e.name.c_str(), e.tex->source.c_str(),
                    e.imode_sheet                               ? " (i-mode walking sheet, battle poses)"
                    : e.tex->kind == OverrideKind::Imode        ? " (i-mode, 2x)"
                                                                : "");
    }
    return true;
}

// PARITY: GLUE-ADAPTER actor filter (the sweep's plan)
std::vector<size_t> BattleSystem::Living(bool enemies) const {
    std::vector<size_t> out;
    for (size_t i = 0; i < actors_.size(); ++i)
        if (actors_[i].enemy == enemies && actors_[i].alive()) out.push_back(i);
    return out;
}

// PARITY: ENHANCEMENT the log's banner text
void BattleSystem::ShowMessage(const std::string &text, int ticks) {
    message_ = text;
    message_ticks_ = std::max(1, static_cast<int>(std::lround(static_cast<float>(ticks) * message_scale_)));
}

// PARITY: GLUE-ADAPTER display record -> BTLACT slot
int BattleSystem::BtlSlot(size_t actor) const { return actor < actors_.size() ? actors_[actor].slot : -1; }

// PARITY: ENHANCEMENT (Milestone 157, PHASE2.md T36) the owners the party shift's draw-state check names (game/party_right.h)
t36::Owner BattleSystem::ObjOwner(uint64_t obj, float *at, float *half) const {
    if (!btl_ || !obj) return t36::kNone;
    for (int k = 0; k < btl::kActors; ++k) {
        const uint8_t *a = btl_->Act(k);
        if (!a[0] || Get64(a + 0x648) != obj) continue;
        if (at) {
            const uint8_t *o = btl_->Mem(obj, 0xcc);
            float x = 0.f;
            if (o) std::memcpy(&x, o + 0xb8, 4);
            *at = draw_mirror_ ? draw_tx_ - x : x;  // (the place on the screen)
        }
        if (half) {  // (T63: an enemy's picture half width, its Android logical size; a member's: 0)
            *half = 0.f;
            for (const Actor &ac : actors_)
                if (ac.slot == k && ac.enemy) *half = 0.5f * static_cast<float>(ac.android_w);
        }
        return k < 5 ? t36::kParty : t36::kEnemy;
    }
    return t36::kNone;
}
// PARITY: ENHANCEMENT (Milestone 157, T36) a mark's / the hand's owner: the actor whose drawn place is nearest
t36::Owner BattleSystem::NearOwner(float x, float y, float *at) const {
    if (!btl_) return t36::kNone;
    float best = 1e18f;
    t36::Owner who = t36::kNone;
    for (int k = 0; k < btl::kActors; ++k) {
        const uint8_t *a = btl_->Act(k);
        const uint8_t *o = a[0] ? btl_->Mem(Get64(a + 0x648), 0xcc) : nullptr;
        if (!o) continue;
        float ox, oy;
        std::memcpy(&ox, o + 0xb8, 4);
        std::memcpy(&oy, o + 0xbc, 4);
        if (draw_mirror_) ox = draw_tx_ - ox;  // (the mirrored pass: the place on the screen)
        const float d = (ox - x) * (ox - x) + (oy - y) * (oy - y);
        if (d < best) best = d, who = k < 5 ? t36::kParty : t36::kEnemy, *at = ox;
    }
    return who;
}

// The live battle state (BattleClass + BTLACT[13] in btl_): BattleClass::InitBtlAct @
// 0x3835c0 (BTLACT::Init on the 13 slots, +0x4 = the slot), the sprite objects and the menu
// widgets; InitBattleImage then runs btl::InitBtl on it. It lives for the whole battle; the
// FFD_DUMP_PHYS=<file>: every CalcPhysicAttackDmg call appends one record -- u32 src / dst offsets
// in the BattleClass image, s32 power, u32 0, u64 roster_base, the image (kBattleSize bytes) and the
// 24 roster images -- for tools/parity/emu_spar.py, which runs the original on them.
// PARITY: ENHANCEMENT test dump (observer)
static void DumpPhysCall(const btl::Battle &bt, const uint8_t *src, const uint8_t *dst, int32_t power) {
    const char *path = std::getenv("FFD_DUMP_PHYS");
    if (!path || !bt.g) return;
    std::FILE *f = std::fopen(path, "ab");
    if (!f) return;
    const uint32_t head[4] = {static_cast<uint32_t>(src - bt.b.data()), static_cast<uint32_t>(dst - bt.b.data()),
                              static_cast<uint32_t>(power), 0};
    std::fwrite(head, sizeof head, 1, f);
    std::fwrite(&bt.roster_base, sizeof bt.roster_base, 1, f);
    std::fwrite(bt.b.data(), 1, bt.b.size(), f);
    for (const auto &m : bt.g->roster) std::fwrite(m.data(), 1, m.size(), f);
    std::fclose(f);
}

// actors read their HP / status back (PullActors).
// PARITY: GLUE-ADAPTER BattleClass::InitBtlAct @ 0x3835c0 over the VERIFIED InitAct; the roster images for the MEMBER_STATUS reads
void BattleSystem::PrepareBattleImage() {
    ability::GameState &g = *btl_g_;
    for (auto &m : g.roster) m.fill(0);
    if (abil_ok_) FillGrowth(g);
    btl_->g = &g;
    btl_->base = 0;
    btl_->roster_base = kRosterBase;
    if (std::getenv("FFD_DUMP_PHYS")) btl_->phys_probe = DumpPhysCall;
    btl_->party_slots = btl::kPartySlots;
    btl_->bsc = bsc_.empty() ? nullptr : bsc_.data();
    btl_->bsc_size = bsc_.size();
    btl_->bsc_addr = bsc_.empty() ? 0 : kBscBase;
    btl_->btlanm = btlanm_.empty() ? nullptr : btlanm_.data();
    btl_->btlanm_size = btlanm_.size();
    btl_->btlanm_addr = btlanm_.empty() ? 0 : kAnmBase;
    btl_->app_188 = kAppScreenRatio;  // [App]+0x188 (the animators' +0x78, ReadBtlPlayerModel)
    for (int k = 0; k < btl::kActors; ++k) {
        btl::InitAct(btl_->Act(k));
        ability::W32Le(btl_->Act(k) + 0x4, static_cast<uint32_t>(k));
    }
    // Milestone 48: the sprite objects (BTLACT +0x648, MtxObjCtrl) and the battle
    // menu's widgets as byte images the ported code reads and writes through
    // Battle::mem (MovePos / SetMove / SetAnimeID, the shake / wobble / tint,
    // CheckEscape's buttons). Layout of the widget block: MenuWidget +0, the command
    // MenuItem list +0x60 (its +0xb0 item array at +0x120: items 0 / 1 / 3 at
    // +0x140 / +0x200 / +0x2c0, the attack, auto and escape buttons), the panel +0x380.
    // PARITY-TODO(BattleClass::InitBtl's widget construction: the port fills only the
    // fields the ported code reads).
    btl_objs_.assign(static_cast<size_t>(btl::kActors) * kObjSize, 0);
    btl_menu_.assign(0x400, 0);
    btl_->mem = {{kObjBase, btl_objs_.data(), btl_objs_.size()}, {kMenuBase, btl_menu_.data(), btl_menu_.size()}};
    auto w64 = [](uint8_t *p, uint64_t v) {
        for (int i = 0; i < 8; ++i) p[i] = static_cast<uint8_t>(v >> (8 * i));
    };
    for (int k = 0; k < btl::kActors; ++k) w64(btl_->Act(k) + 0x648, kObjBase + static_cast<uint64_t>(k) * kObjSize);
    uint8_t *B = btl_->b.data();
    w64(B + 0x6e38, kMenuBase);
    w64(B + 0x6e40, kMenuBase + 0x60);
    w64(B + 0x6e48, kMenuBase + 0x380);
    w64(btl_menu_.data() + 0x60 + 0xb0, kMenuBase + 0x120);
    w64(btl_menu_.data() + 0x120, kMenuBase + 0x140);
    w64(btl_menu_.data() + 0x128, kMenuBase + 0x200);
    w64(btl_menu_.data() + 0x138, kMenuBase + 0x2c0);
}

// FFD_BTL_TRACE=<file> (Milestone 95): one line per BattleScene step -- the scene words, the scheduler's frame count,
// the action queue and each present actor's HP / ATB / action words -- for tools/parity/emu_ticks.py, which runs the
// original BattleScene under unicorn on the same seed and the recorded inputs and compares every line.
// PARITY: ENHANCEMENT test trace (observer; no game state)
static void TraceStep(std::FILE *f, int n, const btl::Battle &bt) {
    const uint8_t *B = bt.b.data();
    std::fprintf(f, "T %d %d %d %d %d %d %d", n, ability::S32(B + 0x6de8), ability::S32(B + 0x6dec), ability::S32(B + 0x7dc0),
                 ability::S32(B + 0x8134), ability::S32(B + 0x8058), ability::S32(B + 0x805c));
    for (int k = 0; k < btl::kActors; ++k) {
        const uint8_t *a = bt.b.data() + 0x1a8 + static_cast<size_t>(k) * btl::kActSize;
        if (!a[0]) continue;
        std::fprintf(f, " %d:%d,%d,%d,%d,%d,%d,%d,%d,%x", k, ability::S32(a + 0x30), ability::S32(a + 0x408),
                     ability::S32(a + 0x40c), ability::S32(a + 0x410), ability::S32(a + 0x414), a[0x504],
                     ability::S32(a + 0x508), ability::S32(a + 0x474), static_cast<uint32_t>(ability::S32(a + 0xb4)));
    }
    std::fprintf(f, "\n");
}

// Milestone 96: the draw pass the original makes once per logic step (MainScene::Run draws after each accepted update),
// for its state-coupled part: SelectTargetDraw stores the single target's BTLACT into +0x7c60. The VERIFIED
// btl::BattleSceneDraw runs on the live image with a Gfx that draws nothing; inside SelectTargetDraw it applies the
// store and records the calls (the target widget, each DrawCursor) for the trace's C line.
// PARITY: GLUE-ADAPTER the per-tick BattleSceneDraw pass (no pixels; the store and the call log)
struct StepDrawGfx final : btl::Gfx {
    btl::Battle *bt = nullptr;
    LiveBtlHooks *lh = nullptr;
    // Milestone 97: BattleDraw's sprite passes for their state writes (MtxEfcData::Draw: the sub-effects' time /
    // view parameters, the anime layers' animators); nothing is drawn.
    // PARITY: GLUE-ADAPTER the per-tick sprite pass (VERIFIED mtx::Spr* / EfcDraw, no pixels)
    struct StateSink final : mtx::SprSink {
        LiveBtlHooks *lh;
        explicit StateSink(LiveBtlHooks *l) : lh(l) {}
        void Image(uint64_t, const float *, int32_t, uint32_t, int32_t) override {}
        void Anime(uint64_t) override {}  // (MtxAnmCtrl::Draw writes nothing)
        void Obj(uint64_t) override {}    // (MtxObjCtrl::Draw restores what it changes)
        void Effect(uint64_t e) override {
            mtx::EfcGfx none;
            mtx::EfcDraw(lh->spr_mem, none, e, 0);
        }
    };
    uint64_t EfcHead() override { return lh ? lh->EfcListHead() : 0; }
    void SpriteReset() override {
        if (lh) lh->SprReset();
    }
    void SpriteSetAnimeManager() override {
        if (lh) lh->SprAnimeManager();
    }
    void SpriteSetObjctManager() override {
        if (lh) lh->SprObjctManager();
    }
    void SpriteSetEffect(uint64_t e, int32_t layer) override {
        if (lh) lh->SprEffect(e, layer);
    }
    void SpriteSort() override {
        if (lh) lh->SprSortList();
    }
    void SpriteDraw() override {
        if (!lh || std::getenv("FFD_EFCDRAW_OFF")) return;
        StateSink sink(lh);
        mtx::SprDraw(lh->spr_mem, sink, kSprBase);
    }
    bool in_std = false, ran = false;
    std::string log;
    bool SelectTargetDrawOverride() override {
        in_std = ran = true;
        btl::SelectTargetDraw(*bt, *this);
        in_std = false;
        return true;
    }
    void MenuWidgetDraw(uint64_t w) override {
        if (!in_std) return;
        const uint64_t base = Get64(bt->b.data() + 0x6e70);
        log += " w" + std::to_string(static_cast<int64_t>(w - base));
    }
    void DrawBtlIconAnime(int32_t, int32_t time, int32_t flip, float x, float y, int32_t a) override {
        if (lh) lh->step_markers.push_back({time, flip, x, y, a});
    }
    void DrawCursor(int32_t x, int32_t y, int32_t f, int32_t a) override {
        if (!in_std) return;
        if (lh) lh->step_cursors.push_back({x, y, f, a});
        log += " c" + std::to_string(x) + "," + std::to_string(y) + "," + std::to_string(f) + "," + std::to_string(a);
    }
    void SetTargetAct(uint64_t act) override {
        if (in_std) Put64(bt->b.data() + 0x7c60, act);
    }
    bool groups = false;
    void DrawEnemyParamWindow() override { btl::CalcEnemyGroup(*bt), groups = true; }  // (its state writes)
    void DrawBtlBg() override {  // (the background effects' draw state, as StateSink's)
        for (const size_t o : {size_t{0x28}, size_t{0x30}})
            if (const uint64_t e = Get64(bt->b.data() + o); e && lh) StateSink(lh).Effect(e);
    }
};
// PARITY: ENHANCEMENT test trace (Milestone 115): the A line, a checksum of every 0x40 bytes of each present actor's BTLACT and
// of BattleClass's own words, the pointers left out (emu_ticks.py holds the same table). FFD_BTL_HEX=1 writes the bytes.
static constexpr std::array<std::array<size_t, 2>, 8> kActWords{{{0x10, 0x180}, {0x190, 0x448}, {0x468, 0x4a0}, {0x4c0, 0x4e0},
                                                                {0x500, 0x610}, {0x628, 0x648}, {0x830, 0x834}, {0x838, 0x840}}};
static constexpr std::array<std::array<size_t, 2>, 9> kBattleWords{{{0x7c, 0x1a0}, {0x6df8, 0x6e10}, {0x7c50, 0x7c60}, {0x7c6c, 0x7c6d},
                                                                   {0x7d84, 0x7e88}, {0x7e9c, 0x7ea0}, {0x7fe8, 0x7ff0},
                                                                   {0x8130, 0x816c}, {0x81c0, 0x81d0}}};
// PARITY: ENHANCEMENT test trace (observer)
static void TraceWords(std::FILE *f, const uint8_t *p, size_t lo, size_t hi) {
    static const bool hex = std::getenv("FFD_BTL_HEX") != nullptr;
    for (size_t at = lo; at < hi; at += 0x40) {
        const size_t n = std::min<size_t>(0x40, hi - at);
        std::fputc(' ', f);
        uint32_t c = ~0u;
        for (size_t i = 0; i < n; ++i) {
            if (hex) std::fprintf(f, "%02x", p[at + i]);
            c ^= p[at + i];
            for (int b = 0; b < 8; ++b) c = c >> 1 ^ (c & 1 ? 0xedb88320u : 0);
        }
        if (!hex) std::fprintf(f, "%x", ~c);
    }
}
// PARITY: ENHANCEMENT test trace (the A line; observer, no game state)
static void TraceState(std::FILE *f, int n, const btl::Battle &bt) {
    std::fprintf(f, "A %d", n);
    for (const auto &r : kBattleWords) TraceWords(f, bt.b.data(), r[0], r[1]);
    for (int k = 0; k < btl::kActors; ++k) {
        const uint8_t *a = bt.b.data() + 0x1a8 + static_cast<size_t>(k) * btl::kActSize;
        if (a[0])
            for (const auto &r : kActWords) TraceWords(f, a, r[0], r[1]);
    }
    std::fputc('\n', f);
}
// PARITY: ENHANCEMENT test trace (the U line, Milestone 166, PHASE2.md T33 (f) (4); observer, no game state): with FFD_BTL_LIST=1, while
// the menu shows a list page (+0x6e18 2..5), BattleClass +0x6fc4..+0x7a4c (StartBattleMenuSkill / CheckBattleMenuSkill: the entries per
// row, the count, the ids, the usable bytes) as CRC blocks; emu_ticks.py compares them with the original's after the same step.
// FFD_BTL_LIST_CANARY=1 writes the first usable byte flipped (tests only: emu_ticks must report it).
static void TraceList(std::FILE *f, int n, const btl::Battle &bt) {
    static const bool on = std::getenv("FFD_BTL_LIST") != nullptr, canary = std::getenv("FFD_BTL_LIST_CANARY") != nullptr;
    const int32_t page = ability::S32(bt.b.data() + 0x6e18);
    if (!on || !bt.b[0x6e0d] || page < 2 || page > 5) return;
    std::fprintf(f, "U %d", n);
    if (canary) {
        std::vector<uint8_t> c(bt.b.begin() + 0x6fc4, bt.b.begin() + 0x7a4c);
        c[0x79cc - 0x6fc4] ^= 1;
        TraceWords(f, c.data(), 0, c.size());
    } else {
        TraceWords(f, bt.b.data(), 0x6fc4, 0x7a4c);
    }
    std::fputc('\n', f);
}

// PARITY: GLUE-ADAPTER MainScene::Run's draw once a tick: the VERIFIED BattleSceneDraw (its writes), the trace
static void StepDraw(btl::Battle &bt, LiveBtlHooks *lh, std::FILE *trace, int n) {
    StepDrawGfx g;
    g.bt = &bt;
    g.lh = lh;
    if (lh) lh->step_cursors.clear(), lh->step_markers.clear();
    btl::BattleSceneDraw(bt, g);
    if (trace) std::fprintf(trace, "V %d %d\n", n, g.groups ? 1 : 0);  // (a drawn step; the monsters' rows counted again)
    if (trace && g.ran) std::fprintf(trace, "C %d%s t%d\n", n, g.log.c_str(), bt.ActorOf(Get64(bt.b.data() + 0x7c60)));
}

// FFD_BTL_TRACE (Milestone 96): the step's presentation state after the T line, for emu_ticks.py's draw-state
// comparison (the emulator ground truth of what the original draws): per present actor its sprite object
// (BTLACT [+0x648] MtxObjCtrl: active / playing, position / offset / facing / colour / rotation / scale, the move and
// after-image words) with the object's animator (+0x70: visible / type, position .. flip / colour / scale / anime id /
// frame time / forced id / speed) and the actor's two model animators (+0x650 / +0x740, same words); the battle's
// effects in the manager's list order (active / playing, flags, time, speed, layer, variant, frame count); the top /
// bottom message, target and menu words. Pointers are left out (the two sides' addresses differ).
// PARITY: ENHANCEMENT test trace (observer; no game state)
static void HexOut(std::FILE *f, const uint8_t *p, size_t a, size_t b) {
    for (size_t i = a; i < b; ++i) std::fprintf(f, "%02x", p ? p[i] : 0);
}
// PARITY: ENHANCEMENT test trace (an animator's words for the D line)
static void AnmOut(std::FILE *f, const uint8_t *an) {
    HexOut(f, an, 0x19, 0x21);
    std::fputc('.', f);
    HexOut(f, an, 0x38, 0xa0);
}
// PARITY: ENHANCEMENT test trace (the D line; observer, no game state)
template <class H>
static void TraceDraw(std::FILE *f, int n, const btl::Battle &bt, H &h) {
    const uint8_t *B = bt.b.data();
    std::fprintf(f, "D %d", n);
    for (int k = 0; k < btl::kActors; ++k) {
        const uint8_t *a = B + 0x1a8 + static_cast<size_t>(k) * btl::kActSize;
        if (!a[0]) continue;
        std::fprintf(f, " %d:", k);
        const uint8_t *o = h.P(Get64(a + 0x648), mtx::kObjSize);
        if (o) {
            HexOut(f, o, 0x19, 0x1b);
            std::fputc('.', f);
            HexOut(f, o, 0x28, 0x70);
            std::fputc('.', f);
            HexOut(f, o, 0x174, 0x1b4);
            std::fputc('/', f);
            AnmOut(f, o + 0x70);
        } else {
            std::fputc('-', f);
        }
        std::fputc('/', f);
        AnmOut(f, a + 0x650);
        std::fputc('/', f);
        AnmOut(f, a + 0x740);
    }
    std::fprintf(f, " E");
    uint64_t e = 0;
    std::memcpy(&e, h.EfcAt(kEfcMgr, 8), 8);
    for (int guard = 0; e && guard < 0x100; ++guard) {
        const uint8_t *c = h.EfcAt(e, mtx::kEfcSize);
        if (!c) break;
        std::fprintf(f, " ");
        HexOut(f, c, 0x18, 0x20);
        std::fputc('.', f);
        HexOut(f, c, 0x2c, 0x40);
        std::fputc('.', f);
        HexOut(f, c, 0x50, 0x58);
        std::fputc('.', f);
        HexOut(f, c, 0x110, 0x120);
        e = Get64(c + 8);
    }
    std::fprintf(f, " P%s", h.pal.TraceText(12).c_str());
    std::fprintf(f, " M %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d\n", B[0x7c6c], ability::S32(B + 0x7d70),
                 ability::S32(B + 0x7d74), ability::S16(B + 0x7d78), ability::S32(B + 0x7d88), ability::S32(B + 0x7d8c),
                 ability::S32(B + 0x7d90), ability::S32(B + 0x7d98), ability::S32(B + 0x7da4), ability::S32(B + 0x7dac),
                 ability::S32(B + 0x7c54), ability::S32(B + 0x7c58), ability::S32(B + 0x7c5c), ability::S32(B + 0x6dfc),
                 ability::S32(B + 0x6e00), ability::S32(B + 0x6e18), ability::S32(B + 0x6e30), B[0x6e0d]);
}

// PARITY: GLUE-ADAPTER the inputs of the VERIFIED btl::InitBtl (formation records +0x6cec / +0x6cf0, ENCOUNT +0x7dc8.. / +0x7de8, the party slots, the config), then the actors' ATB fields read back
void BattleSystem::InitBattleImage(GameCore &game, const BattleSetup &setup,
                                   const std::vector<fs::FormationEnemy> &placed) {
    if (!abil_ok_ || !live_) return;
    ability::GameState &g = *btl_g_;
    uint8_t *B = btl_->b.data();
    // The party (GameClass::GetPartyMemberID: party 0, the members in actor order).
    g.party = 0;
    g.party_slots.fill(-1);
    int np = 0;
    g.roster = live_g_->roster;  // (every member's record: a guest joins with their own; Milestone 115: they were empty)
    for (const Actor &x : actors_) {
        if (x.enemy || x.id < 0 || x.id >= ability::kRosterSize || x.slot < 0 || x.slot >= btl::kPartySlots) continue;
        g.party_slots[static_cast<size_t>(x.slot)] = x.id;
        ++np;
    }
    // FieldClass::ScriptEncount @ 0x3bcd6c / LoadFormation @ 0x3aba3c's fields.
    ability::W32Le(B + 0x6cec, static_cast<uint32_t>(placed.size()));
    for (size_t j = 0; j < placed.size(); ++j) {
        uint8_t *r = B + 0x6cf0 + 16 * j;
        ability::W32Le(r, static_cast<uint32_t>(placed[j].monster));
        ability::W32Le(r + 4, static_cast<uint32_t>(placed[j].x));
        ability::W32Le(r + 8, static_cast<uint32_t>(placed[j].y));
        ability::W32Le(r + 12, static_cast<uint32_t>(placed[j].flags));
    }
    for (size_t i = 0; i < setup.enc.w.size(); ++i)  // +0x7dc4..+0x7de8 (Milestone 104: all of them)
        ability::W32Le(B + 0x7dc4 + 4 * i, static_cast<uint32_t>(setup.enc.w[i]));
    ability::W32Le(B + 0x8bc0, static_cast<uint32_t>(setup.enc.script));
    ability::W32Le(B + 0x8bc4, static_cast<uint32_t>(setup.enc.formation));
    for (int i = 0; i < 8; ++i) B[0x8bb8 + static_cast<size_t>(i)] = 0;  // no guest list: no shipped formation has one (emu_fieldefc)
    const GameSettings &st = game.assets().settings;
    // GameClass+0x1a150 / +0x1a154 hold the config scales 0..5 (the settings' 1..6 - 1, as AtbSpeed).
    btl_->speed_idx = SettingCanary("battle") ? 2 : std::clamp(st.battle_speed, 1, 6) - 1;  // (the canary: the default 3)
    btl_->config_154 = std::clamp(st.message_speed, 1, 6) - 1;
    btl_->game_mode = 0;                   // GameClass+0x8
    // The sprite objects pop in InitBtl's order: the present party slots, then the enemies.
    // SetBtlEnemyModel (VERIFIED, Milestone 65) sizes the model animator's frame (+0x40 / +0x44) and the object
    // (+0x64 / +0x68) from GetTexture; SetBtlEnemyParam's CopyAnimeData gives the object's animator that frame.
    std::fill(btl_objs_.begin(), btl_objs_.end(), 0);
    // GetObjManager's free list holds MtxObjCtrl::Initialize-state objects (GameClass::init's
    // MtxObjectAllocater::Create, BattleClass::FreeObjCtrl's Finalize + Initialize): VERIFIED mtx::ObjInitialize.
    // MtxObjectAllocater<MtxObjCtrl>::Create @ 0x3d6cd8..0x3d6d2c constructs each element first: +0 = 0, +0x18 /
    // +0x19 = 1, the animator +0x70's +0 = 0, +0x18 / +0x19 = 1, +0x38..+0x48 = 0 and MtxAnmCtrl::Initialize, then
    // MtxObjCtrl::Initialize (Milestone 96: emu_ticks compares the animator's +0x19).
    for (size_t k = 0; k < static_cast<size_t>(btl::kActors); ++k) {
        uint8_t *o = &btl_objs_[k * kObjSize];
        o[0] = 0;
        o[0x18] = o[0x19] = 1;
        o[0x70] = 0;
        o[0x70 + 0x18] = o[0x70 + 0x19] = 1;
        std::memset(o + 0x70 + 0x38, 0, 0x10);
        mtx::AnmInitialize(o + 0x70);
        mtx::ObjInitialize(o);
    }
    {
        size_t n = static_cast<size_t>(np);
        for (size_t i = 0; i < actors_.size(); ++i) {
            const Actor &x = actors_[i];
            if (!x.enemy) continue;
            if (n >= static_cast<size_t>(btl::kActors)) break;
            // (Milestone 96: the object's +0xb0 / +0xb4 frame size is no longer seeded here: SetBtlEnemyParam's
            // CopyAnimeData copies it from the model animator SetBtlEnemyModel sized, as in the original.)
            float w = static_cast<float>(x.android_w), h = static_cast<float>(x.android_h);
            if (x.chara_sheet) w = 50.0f, h = 48.0f;  // a human enemy's battle pose
            // The texture SetBtlEnemyModel sizes the model from: GetTexture(9 + 2 * BTLACT +4 + animator), by the
            // monster's BTLACT slot (5..12; Milestone 95: it was the object index, so most monsters read 0 x 0).
            const int k = BtlSlot(i);
            if (live_ && k >= 0 && k < btl::kActors) {
                live_->model_wh[2 * static_cast<size_t>(k)] = static_cast<int32_t>(w);
                live_->model_wh[2 * static_cast<size_t>(k) + 1] = static_cast<int32_t>(h);
            }
            ++n;
        }
    }
    // GameClass::ModeChange(battle): BattleClass::BattleSceneInit (VERIFIED) on the image, then
    // BattleScene's state 0, InitBtl (VERIFIED).
    LiveBtlHooks &h = *live_;
    h.next_obj = kObjBase;
    h.obj_end = kObjBase + static_cast<uint64_t>(btl::kActors) * kObjSize;
    btl_->game_17608 = 0;  // GameClass+0x17608 (the mode EndBattle returns to; FinishLive ends the battle)
    btl_->roster_count = live_g_->member_count;  // +0x1a17c (ReadStartData)
    btl_->h = &h;
    // PARITY: ENHANCEMENT test hooks (Milestone 95): FFD_BTL_SEED=<n> reseeds GameClass::Rand's random() here (the
    // emulator seeds the same generator at the same point); FFD_BTL_TRACE=<file> traces every BattleScene step.
    if (const char *sd = std::getenv("FFD_BTL_SEED")) SeedGameRand(static_cast<uint32_t>(std::strtoul(sd, nullptr, 0)));
    if (h.trace) std::fclose(h.trace);
    h.trace = nullptr;
    h.trace_n = 0;
    static int battles = 0;
    h.auto_battle = ++battles, h.auto_step = 0;
    if (const char *tp = sweep_trace_.empty() ? std::getenv("FFD_BTL_TRACE") : sweep_trace_.c_str()) {
        std::string name = tp;  // ("@": the battle's number, one file each)
        if (const size_t at = name.find('@'); at != std::string::npos) name.replace(at, 1, std::to_string(trace_battles_++));
        h.trace = std::fopen(name.c_str(), "w");
        h.trace_msg = h.trace;
        h.trace_msg_ids.clear();
        h.trace_name_ids.clear();
        if (h.trace && (!sweep_trace_.empty() || std::getenv("FFD_BTL_TRACE_RAND"))) {
            h.trace_rand = h.trace;
            h.trace_rand_n = &h.trace_n;
        }
        if (h.trace) {
            std::fprintf(h.trace, "S %d %d %d %d %d %d", ability::S32(B + 0x6cec), btl_->speed_idx, btl_->wait_mode,
                         btl_->config_154, ability::S32(B + 0x7de8), setup.enc.w[0]);
            for (int j = 0; j < ability::S32(B + 0x6cec) && j < 8; ++j)
                std::fprintf(h.trace, " %d,%d,%d,%d", ability::S32(B + 0x6cf0 + 16 * j), ability::S32(B + 0x6cf4 + 16 * j),
                             ability::S32(B + 0x6cf8 + 16 * j), ability::S32(B + 0x6cfc + 16 * j));
            std::fprintf(h.trace, " c%d p", btl_->cursor_memory);  // (Milestone 150: Cursor location, GameClass+0x1a158, for emu_ticks)
            for (int j = 0; j < btl::kPartySlots; ++j) std::fprintf(h.trace, " %d", g.party_slots[static_cast<size_t>(j)]);
            std::fprintf(h.trace, "\n");
            {  // GameClass::Rand's random() state at BattleSceneInit
                int32_t w[31];
                int fr = 0, rr = 0;
                if (GameRandState(w, &fr, &rr)) {
                    std::fprintf(h.trace, "Q %d %d", fr, rr);
                    for (int32_t v : w) std::fprintf(h.trace, " %d", v);
                    std::fprintf(h.trace, "\n");
                }
            }
            // The GameClass state the battle starts from (as a save would hold it): "G <offset> <hex>" at
            // GameClass+offset, "P <offset> <hex>" through the pointer at GameClass+offset.
            const auto hex = [&](const char *tag, uint32_t off, const void *p, size_t n) {
                std::fprintf(h.trace, "%s %#x ", tag, off);
                for (size_t i = 0; i < n; ++i) std::fprintf(h.trace, "%02x", static_cast<const uint8_t *>(p)[i]);
                std::fprintf(h.trace, "\n");
            };
            for (size_t m = 0; m < g.roster.size(); ++m)
                hex("G", 0x1a180u + static_cast<uint32_t>(m * ability::kMemberSize), g.roster[m].data(), g.roster[m].size());
            hex("E", 0x7dc4, B + 0x7dc4, 0x28);     // (ENCOUNT's words: BattleClass, after LoadFormation)
            hex("G", 0x19fe0, &setup.scenario, 4);  // (LoadFormation's part of form.bin)
            hex("G", 0x21424, &g.party, 4);
            hex("G", 0x21428, g.party_slots.data(), sizeof g.party_slots);
            hex("G", 0x21488, g.money.data(), sizeof g.money);
            hex("G", 0x21494, g.party_magic.data(), sizeof g.party_magic);
            hex("G", 0x214f4, g.party_ability.data(), sizeof g.party_ability);
            hex("G", 0x21730, &g.bag, 4);
            hex("G", 0x169d4, g.drop_rate.data(), sizeof g.drop_rate);
            hex("G", 0x21400, g.stat_base.data(), sizeof g.stat_base);
            hex("G", 0x21524, g.job_open.data(), sizeof g.job_open);
            hex("G", 0x4deb4, g.fixed_stats.data(), sizeof g.fixed_stats);
            hex("P", 0x25338, g.item_count.data(), sizeof g.item_count);
            hex("P", 0x25340, g.item_order.data(), sizeof g.item_order);
        }
    }
    h.perm = true;
    btl::BattleSceneInit(*btl_);
    h.perm = false;
    btl::BattleScene(*btl_);  // +0x6de8 = 0: InitBtl
    if (h.trace) {
        TraceStep(h.trace, h.trace_n, *btl_);
        TraceDraw(h.trace, h.trace_n++, *btl_, h);
    }
    btl_->h = nullptr;
    surprise_ = B[0x7de8] & 7;
    atb_base_ = ability::S32(B + 0x7e8c);
    atb_speed_ = ability::S32(B + 0x7de0);
    for (size_t i = 0; i < actors_.size(); ++i) {
        Actor &x = actors_[i];
        const int k = BtlSlot(i);
        if (k < 0) continue;
        uint8_t *a = btl_->Act(k);
        x.agility = ability::S32(a + 0x68);
        x.atb_counter = ability::S32(a + 0x408);
        x.atb_wait = std::max(1, ability::S32(a + 0x40c));
        x.atb_pct = ability::S32(a + 0x13c);
        x.gauge = x.prev_gauge = GaugeOf(x);
    }
    for (int k = 5; k < btl::kActors; ++k) {  // the monster models' logic boxes (SetBtlEnemyModel / CheckEnemyPosition)
        const uint8_t *a = btl_->Act(k);
        if (!a[0]) continue;
        const uint8_t *o = btl_->Mem(Get64(a + 0x648), 0x6c);
        float w = 0, hh = 0;
        if (o) {
            std::memcpy(&w, o + 0x64, 4);
            std::memcpy(&hh, o + 0x68, 4);
        }
        std::printf("battle: model %d at (%d, %d) box %gx%g\n", k, ability::S32(a + 0x63c), ability::S32(a + 0x640), w, hh);
    }
    std::printf("battle: InitBtl: surprise bits 0x%x, base timer %d, speed %d, enemy level ratio %d\n",
                static_cast<unsigned>(B[0x7de8]), atb_base_, atb_speed_, ability::S32(B + 0x7e88));
    if (surprise_) {
        // Top message (0x385dc8): bit 1 -> 265, bit 2 -> 266, bit 4 -> 267.
        const int id = surprise_ & 1 ? kMsgPreemptive : surprise_ & 2 ? kMsgSneak : kMsgBackAttack;
        std::string text(game.assets().Msg(id));
        if (text.empty()) text = surprise_ & 1 ? "Preemptive strike!" : surprise_ & 2 ? "Sneak attack!" : "Back attack!";
        ShowMessage(text, kIntroTicks + 45);
        std::printf("battle: %s\n", text.c_str());
    }
}

// PARITY: GLUE-ADAPTER BTLACT -> the actors' display fields (HP +0x30, max HP +0x2c, status +0xb4; party MP +0x38 / condition)
void BattleSystem::PullActors() {
    if (!btl_ || !abil_ok_) return;
    for (size_t i = 0; i < actors_.size(); ++i) {
        const int k = BtlSlot(i);
        if (k < 0) continue;
        const uint8_t *a = btl_->Act(k);
        if (!a[0]) continue;
        Actor &x = actors_[i];
        x.hp = ability::S32(a + 0x30);
        x.max_hp = ability::S32(a + 0x2c);
        x.status = static_cast<uint32_t>(ability::S32(a + 0xb4));
        if (!x.enemy) {
            SetMemberWord(x.id, 0x118, x.hp);
            SetMemberWord(x.id, 0x11c, ability::S32(a + 0x38));
            SetMemberWord(x.id, 0x120, static_cast<int32_t>(x.status));  // (SetBtlPlayerParam copies +0x120 into +0xb4)
        }
    }
}

// PARITY: GLUE-ADAPTER message lookup
std::string BattleSystem::SpellName(const GameCore &game, int spell) const {
    std::string name(game.assets().PairName(8, spell));
    return name.empty() ? "Spell " + std::to_string(spell) : name;
}

// PARITY: ENHANCEMENT log line
void BattleSystem::EnemyDown(const Actor &e) {
    if (!e.enemy || !btl_ || !btl_g_ || !abil_ok_) return;
    const int k = BtlSlot(static_cast<size_t>(&e - actors_.data()));
    if (k < 0) return;
    // The drops were added by the VERIFIED DeadBtlCharacter (AddEnemyDropData)
    // inside ReflectionDamage when the enemy's HP reached 0: report them.
    std::printf("battle: %s down: EXP %d, gil %d, AP %d, %d item kind(s)\n", e.name.c_str(),
                ability::S32(&btl_->b[btl::kDropExp]), ability::S32(&btl_->b[btl::kDropGil]),
                ability::S32(&btl_->b[btl::kDropAp]), ability::S32(&btl_->b[btl::kDropItemCount]));
}

// PARITY: ENHANCEMENT the gauge the port draws, from +0x408 / +0x40c
int BattleSystem::GaugeOf(const Actor &a) {
    return a.atb_wait > 0 ? static_cast<int>(std::min<int64_t>(kGaugeFull, static_cast<int64_t>(a.atb_counter) * kGaugeFull / a.atb_wait)) : 0;
}

// PARITY: GLUE-ADAPTER actor filter
std::vector<size_t> BattleSystem::Party() const {
    std::vector<size_t> out;
    for (size_t i = 0; i < actors_.size(); ++i)
        if (!actors_[i].enemy) out.push_back(i);
    return out;
}

// PARITY: GLUE-ADAPTER one 30 Hz tick: the live BattleClass::BattleScene (VERIFIED) on the image (TickLive)
bool BattleSystem::Tick(GameCore &game) {
    if (!active_ || !live_) return false;
    return TickLive(game);
}

// PARITY: ENHANCEMENT (Milestone 151, T28) every battle window in i-mode's box (game/imode_window: the jar's j.a, checked by
// tools/imode_menu/check_box.py); DrawWindow @ 0x3e1998's layout is out of scope (MENUS = I-MODE). Retired: the port's gradient frame.
void BattleSystem::DrawWindow(float x, float y, float w, float h) const {
    const imode::FrameScreen screen("battle");
    if (game_for_box_) imode::DrawBox(*game_for_box_, x, y, w, h);
}

// ---------------------------------------------------------------------------
// Milestone 57: the live battle. BattleClass::BattleScene (VERIFIED, emu_btlend) runs once per tick
// on the image InitBtl built; this is its callee layer.


// PARITY: ENHANCEMENT test hook (Milestone 193, PHASE2.md T110's max case: block t193) FFD_BTL_MAXSTAT=1 -- every party member's HP / MP
// and their maximums at 9999 / 999 in the battle image after InitBtl (the BTLACT words DrawPlayerParamWindow reads: +0x2c / +0x30 HP,
// +0x34 / +0x38 MP), so the bar is drawn with the largest numbers the game can show; never set outside that block.
void BattleSystem::MaxStatForTest() {
    for (int i = 0; i < 5 && btl_; ++i) {
        uint8_t *a = btl_->Act(i);
        if (!a[0]) continue;
        const int32_t hp = 9999, mp = 999;
        std::memcpy(a + 0x2c, &hp, 4), std::memcpy(a + 0x30, &hp, 4), std::memcpy(a + 0x34, &mp, 4), std::memcpy(a + 0x38, &mp, 4);
    }
}

// PARITY: ENHANCEMENT test hook (Milestone 201, PHASE2.md T141: block t141) FFD_BTL_ACTWORD=<actor>:<offset>:<value>[,...] -- 32-bit words
// of the actors (BTLACT 0..4 the party, 5.. the enemies) after InitBtl: the buffs / statuses no battle of the replays casts (the stat levels +0x140 / +0x144 /
// +0x14c with their turn counts, +0xb8's flags, the element bars +0x220 / +0x224, +0xb4's statuses); never set outside that block.
void BattleSystem::ActWordsForTest(const char *spec) {
    for (const char *p = spec; p && *p && btl_;) {
        char *end = nullptr;
        const long k = std::strtol(p, &end, 0);
        if (!end || *end != ':') break;
        const long off = std::strtol(end + 1, &end, 0);
        if (!end || *end != ':') break;
        const long v = std::strtol(end + 1, &end, 0);
        if (k >= 0 && k < btl::kActors && off >= 0 && off + 4 <= static_cast<long>(btl::kActSize)) {
            const int32_t w = static_cast<int32_t>(v);
            std::memcpy(btl_->Act(static_cast<int>(k)) + off, &w, 4);
            std::printf("battle: test word actor %ld +0x%lx = %d\n", k, off, w);
        }
        p = end && *end == ',' ? end + 1 : nullptr;
    }
}

// PARITY: ENHANCEMENT test hook (Milestone 209, PHASE2.md T146: block t146) FFD_BTL_ACTWORD_AT=<tick>@<actor>:<offset>:<value>[;...] --
// FFD_BTL_ACTWORD's words written at the battle's presentation tick <tick> (age_): Float (+0xb4 bit 0x2000) gained and lost mid-battle
// (no battle of the replays casts it); never set outside that block.
void BattleSystem::ActWordsAtForTest(const char *spec) {
    for (const char *p = spec; p && *p;) {
        char *end = nullptr;
        const long t = std::strtol(p, &end, 0);
        const char *next = std::strchr(p, ';');
        if (end && *end == '@' && t == age_) {
            const char *b = end + 1;
            ActWordsForTest(std::string(b, next ? static_cast<size_t>(next - b) : std::strlen(b)).c_str());
        }
        p = next ? next + 1 : nullptr;
    }
}

// PARITY: ENHANCEMENT test hook (T180, block battle_flash) FFD_BTL_EFFECT_AT=<tick>@<kind>:<id>[:p | :m | :e][;...]: the effect played by and on the first
// enemy, as a boss's death plays 6:48 (:p a member on the enemy, :m a member on itself, :e the enemy on a member); never set outside that block.
void BattleSystem::EffectAtForTest(const char *spec) {
    for (const char *p = spec; p && *p;) {
        long t = 0;
        int kind = 0, id = 0;
        char who = 0;
        if (std::sscanf(p, "%ld@%d:%d:%c", &t, &kind, &id, &who) >= 3 && t == age_)
            for (int k = 5; k < btl::kActors; ++k) {
                const uint8_t *a = btl_->Act(k);
                if (!a[0]) continue;
                const uint64_t o = Get64(a + 0x648), mine = Get64(btl_->Act(0) + 0x648);
                std::printf("battle: test effect %d:%d %s\n", kind, id, mtx::BtlEffectPlay(live_->efc_mem, kind, id, who == 'p' || who == 'm' ? mine : o, who == 'e' || who == 'm' ? mine : o, -1, 7, 0) ? "played" : "MISSING");
                break;
            }
        p = std::strchr(p, ';');
        if (p) ++p;
    }
}

// PARITY: ENHANCEMENT test hook (event_sweep.cpp)
void BattleSystem::SetEndWord(uint32_t w) {
    if (!btl_) {
        btl_ = std::make_unique<btl::Battle>();
        btl_g_ = std::make_unique<ability::GameState>();
    }
    std::memcpy(btl_->b.data() + 0x7dec, &w, 4);
}

// PARITY: GLUE-ADAPTER BTLACT slot -> display record
int BattleSystem::ActorOfSlot(int slot) const {
    for (size_t i = 0; i < actors_.size(); ++i)
        if (BtlSlot(i) == slot) return static_cast<int>(i);
    return -1;
}

// PARITY: GLUE-ADAPTER the sources of the message tags in a battle (game/text_parse.h): the field's variables, names and party
// table, BSC_GetValue on this battle's image
LiveTextHost BattleSystem::TextHost(const GameCore *game, btl::Battle *bt) const {
    LiveTextHost th;
    th.game = game;
    th.variable = field_variable_;
    th.member_name = field_member_name_;
    th.party_slot = [this](int32_t slot) {  // s32 GameClass+0x21428 + party * 32 + slot * 4
        const party::Table &t = field_party_;
        const int64_t i = t.party && t.slots ? static_cast<int64_t>(*t.party) * party::kSlots + slot : -1;
        return i >= 0 && i < party::kParties * party::kSlots ? t.slots[i] : -1;
    };
    if (bt) th.bsc = [bt](int32_t type, int32_t index) { return btl::BscGetValue(*bt, type, index); };
    return th;
}

// PARITY: ENHANCEMENT tests (game/text_probe.cpp): a text as the running battle serves it: table 0 (system) / 3 (battle)
std::string BattleSystem::ProbeText(int table, int id) {
    if (!live_) return std::string();
    return table == 3 ? live_->ScriptMessage(id) : live_->SystemMessage(id);
}

// PARITY: GLUE-ADAPTER the live hooks and the port-owned menu store (BattleSceneInit allocates into it); the bag and money GameState mirrors
void BattleSystem::StartLive(GameCore &game) {
    if (!btl_ || !btl_g_ || !abil_ok_) return;
    btl_store_.assign(kStoreSize, 0);
    // (btl_ outlives a battle: drop the last battle's live regions before mapping this one's.)
    btl_->mem.erase(std::remove_if(btl_->mem.begin(), btl_->mem.end(),
                                   [](const auto &m) {
                                       return m.addr == kStoreBase || m.addr == kMsgBase || m.addr == kTexBase ||
                                              m.addr == kEfcBase;
                                   }),
                    btl_->mem.end());
    btl_->mem.push_back({kStoreBase, btl_store_.data(), btl_store_.size()});
    live_.reset(new LiveBtlHooks);
    LiveBtlHooks &h = *live_;
    btl_->mem.push_back({kMsgBase, h.msg_store.data(), h.msg_store.size()});
    btl_->mem.push_back({kTexBase, h.tex_store.data(), h.tex_store.size()});
    btl_->mem.push_back({kAnmHeapBase, h.anm_heap.data(), h.anm_heap.size()});  // (the image lists: PartPal)
    // Milestone 97: BattleDraw's effect-list walks (EfcPass) read GetEfcManager()'s list through Battle::mem.
    btl_->mem.push_back({kEfcBase, h.efc_store.data(), h.efc_store.size()});
    h.sys = this;
    h.gc = &game;
    h.game = &game;
    h.bt = btl_.get();
    h.efc_pack = &btlefc_;
    efc_live_.clear();
    efc_ended_ = efc_exact_ = efc_short_ = 0;
    h.ResetEffects();
    h.g = btl_g_.get();
    btl_->language = static_cast<int32_t>(game.assets().language);
    // GameClass's bag (+0x25338 counts / +0x25340 slots) and money for AddItem / AddMoney.
    ability::GameState &g = *btl_g_;
    g.item_count.fill(0);
    g.item_order.fill(0);
    g.money = {};
    g.bag = 0;
    if (bag_) {
        g.money[0] = bag_->money();
        for (int id = 1; id < ability::kMaxItems; ++id) g.item_count[static_cast<size_t>(id)] = bag_->ItemCount(id);
        g.item_order = bag_->inventory().order[static_cast<size_t>(bag_->bag_no())];
    }
    bag_start_ = g.item_count;
    prev_hp_.assign(btl::kActors, 0);
    ended_ = false;
    end_state_ = 0;
    win_exp_total_ = -1;
    menu_prev_ = false;
    last_src_ = -1;
}

// FFD_TARGET_PROBE=<file> (tests, tools/parity/check_pad.py): at the battle's first command window, every target rule of the spells, items and
// commands (+0x7c50) with 1..5 members, 1..8 enemies, some of them down, both sides: what the d-pad reaches against what the window's touch
// buttons reach, both through the VERIFIED StartSelectTarget / SelectTargetExec. The battle goes on as it was.
// PARITY: ENHANCEMENT test
void BattleSystem::ProbeTargets(const char *path) {
    LiveBtlHooks &h = *live_;
    btl::Battle &bt = *btl_;
    std::FILE *f = std::fopen(path, "w");
    uint8_t *store = h.P(kStoreBase, kStoreSize), *B = bt.b.data();
    if (!f || !store) return;
    using Image = std::pair<std::vector<uint8_t>, std::vector<uint8_t>>;
    constexpr size_t kFrom = 0x6df8, kTo = 0x7d80;  // (BattleClass's menu and target words)
    const auto save = [&] { return Image{{B + kFrom, B + kTo}, {store, store + kStoreSize}}; };
    const auto load = [&](const Image &m) {
        std::copy(m.first.begin(), m.first.end(), B + kFrom);
        std::copy(m.second.begin(), m.second.end(), store);
    };
    const std::vector<uint8_t> whole(bt.b.begin(), bt.b.end()), store0(store, store + kStoreSize);
    const auto text0 = h.text;
    const bool held[] = {h.up, h.down, h.left, h.right, h.confirm, h.cancel, h.all_key, h.consumed, h.touch14};
    const int ring = h.next_ring;
    std::FILE *const trace = std::exchange(h.trace, nullptr);
    h.cancel = false;
    std::map<int32_t, std::string> rules;
    const ability::GameState &g = *bt.g;
    const auto rule = [&](int32_t v, const char *what, int id) {
        if (v) rules[v] += (rules[v].empty() ? "" : ",") + std::string(what) + std::to_string(id);
    };
    for (int i = 1; i < g.t->command_count; ++i) rule(ability::CommandAbilityRecord(*g.t, i)[0x1c], "c", i);
    for (int i = 1; i < g.t->magic_count; ++i) rule(g.t->magic[static_cast<size_t>(i) * 0x58 + 0x44], "m", i);
    for (int i = 1; i < ability::kMaxItems; ++i) rule(g.t->items[static_cast<size_t>(i) * 0x60 + 0x1f], "i", i);
    const uint64_t actor = h.Ptr(0x6e20);
    if (actor < bt.ActPtr(0) || actor > bt.ActPtr(btl::kActors - 1)) return;
    const int menu = ability::S32(bt.Act(static_cast<int>((actor - bt.ActPtr(0)) / btl::kActSize)) + 0x478);
    const auto word = [&](size_t o) { return ability::S32(B + o); };
    const auto win = [&](size_t o) { return ability::S32(h.P(h.StoreWin(menu + 3), 0x120) + o); };
    const auto press = [&](int key) {  // 0..3 U D L R, 4 LT, 5 Confirm
        h.up = key == 0, h.down = key == 1, h.left = key == 2, h.right = key == 3, h.all_key = key == 4, h.confirm = key == 5;
        h.consumed = h.touch14 = false;
        const bool r = btl::SelectTargetExec(bt);
        h.up = h.down = h.left = h.right = h.all_key = h.confirm = h.touch14 = false;
        return r;
    };
    const auto target = [&] { return std::pair{word(0x7c54), word(0x7c5c)}; };
    for (const auto &[flags, who] : rules) {
        std::fprintf(f, "rule %d %s\n", flags, who.c_str());
        for (int party = 1; party <= 5; ++party)
            for (int foes = 1; foes <= 8; ++foes)
                for (int down = 0; down < 3; ++down)
                    for (int back = 0; back < 2; ++back) {
                        std::copy(whole.begin(), whole.end(), bt.b.begin());
                        for (int k = 0; k < btl::kActors; ++k) {
                            const bool foe = k >= 5;
                            uint8_t *a = bt.Act(k);
                            std::copy_n(whole.data() + (bt.Act(foe ? 5 : 0) - bt.b.data()), btl::kActSize, a);
                            a[0] = (foe ? k - 5 < foes : k < party) ? 1 : 0;
                            ability::W32Le(a + 4, static_cast<uint32_t>(k));
                            ability::W32Le(a + 0x63c, static_cast<uint32_t>(foe ? 90 + 60 * (k % 3) : 480 + 6 * k));
                            ability::W32Le(a + 0x640, static_cast<uint32_t>(80 + 24 * (k % 5)));
                            if (down == 1 && foe && k == 5 && foes > 1) a[0xb4] |= 0x80;
                            if (down == 2 && !foe && k == 1) a[0xb4] |= 0x80;
                        }
                        B[0x7de8] = static_cast<uint8_t>((B[0x7de8] & ~4) | (back ? 4 : 0));
                        B[0x6e2d] = 0;  // (no remembered target)
                        btl::StartSelectTarget(bt, flags);
                        const Image start = save();
                        const int32_t first = word(0x7c54);
                        // The touch buttons: every row of the window, and the other side's where InitTargetCursor makes its button.
                        std::set<std::pair<int32_t, int32_t>> touch, pad;
                        std::vector<int32_t> sides{first};
                        h.consumed = false;
                        for (size_t s = 0; s < sides.size(); ++s) {
                            load(start);
                            if (s) h.probe_touch = {{sides[s] == 4 ? -5 : -3, 0}}, btl::SelectTargetExec(bt);
                            const Image side = save();
                            const int32_t n = win(0xc0), kind = word(0x7c54);
                            for (int32_t i = 0; i < n; ++i) {
                                load(side);
                                h.probe_touch = {{5, i}};
                                if (btl::SelectTargetExec(bt)) touch.insert(target());
                            }
                            const int32_t other = kind < 2 && (flags & 4) ? 4 : (kind == 4 || kind == 5) && (flags & 1) ? 0 : -1;
                            if (other >= 0 && sides.size() < 2) sides.push_back(other);
                        }
                        h.probe_touch.reset();
                        // The d-pad alone, from the window as it opens.
                        std::set<std::array<int32_t, 3>> seen;
                        std::vector<Image> todo{start};
                        const auto state = [&] { return std::array<int32_t, 3>{word(0x7c54) / 4, win(0xf8), win(0xe8)}; };
                        load(start);
                        seen.insert(state());
                        for (size_t t = 0; t < todo.size(); ++t) {
                            load(todo[t]);
                            if (press(5)) pad.insert(target());
                            for (int key = 0; key < 4; ++key) {
                                load(todo[t]);
                                press(key);
                                if (seen.insert(state()).second) todo.push_back(save());
                            }
                        }
                        const auto after = [&](int key) {
                            load(start);
                            press(key);
                            return press(5) ? target() : std::pair{-9, -9};
                        };
                        std::fprintf(f, "case %d %d %d %d %d first %d left %d:%d right %d:%d lt %d:%d pad", flags, party, foes, down, back, first, after(2).first,
                                     after(2).second, after(3).first, after(3).second, after(4).first, after(4).second);
                        for (const auto &p : pad) std::fprintf(f, " %d:%d", p.first, p.second);
                        std::fprintf(f, " touch");
                        for (const auto &p : touch) std::fprintf(f, " %d:%d", p.first, p.second);
                        std::fprintf(f, "\n");
                    }
    }
    std::fclose(f);
    std::copy(whole.begin(), whole.end(), bt.b.begin());
    std::copy(store0.begin(), store0.end(), store);
    h.text = text0, h.next_ring = ring, h.trace = trace;
    h.up = held[0], h.down = held[1], h.left = held[2], h.right = held[3], h.confirm = held[4], h.cancel = held[5], h.all_key = held[6];
    h.consumed = held[7], h.touch14 = held[8];
    std::printf("battle: target probe: %zu rules\n", rules.size());
}

// PARITY: GLUE-ADAPTER one tick: PadInput -> LiveBtlHooks, the run / auto buttons (items 3 / 1 +0x12), then the VERIFIED btl::BattleScene and the display sync
bool BattleSystem::TickLive(GameCore &game) {
    PadInput &in = game.input();
    LiveBtlHooks &h = *live_;
    h.up = in.Repeat(Key::Up);
    h.down = in.Repeat(Key::Down);
    h.left = in.Repeat(Key::Left);
    h.right = in.Repeat(Key::Right);
    h.all_key = in.Pressed(Key::LT) || in.Pressed(Key::RT);
    h.confirm = in.Pressed(Key::Confirm) || sweep_confirm_;
    h.confirm_repeat = in.Repeat(Key::Confirm) || sweep_confirm_;
    h.cancel = in.Pressed(Key::Cancel);
    h.start = in.Pressed(Key::Start);
    // PARITY: ENHANCEMENT (Milestone 147, T5 (b)) the pass key 0x82 (the next ready character) on Y / Triangle, the top button
    h.pass = in.Pressed(pad::KeyOf(pad::Act::NextChara));
    h.consumed = false;
    // PARITY: ENHANCEMENT (Milestone 144, T22 / T21) while a list is open in the bar, L / R alone page it (R is not the pass key
    // there); B in a hand's list goes back to the two hands (the pad's own step: the original's page stays, no cancel key)
    h.page_up = h.page_down = false;
    if (h.Page() != 4 && h.Page() != 5) h.hands = 0;
    if (h.BarOpen()) {
        h.page_up = in.Pressed(Key::L) && !in.Held(Key::R);
        h.page_down = in.Pressed(Key::R) && !in.Held(Key::L);
        if (h.hands == 1 && h.cancel && (h.Page() == 4 || h.Page() == 5)) {
            h.cancel = false, h.hands = 0;
            game.PlaySe(1);
        }
    }
    h.touch14 = false;
    // The bottom message (BattleMain's +0x7d78 tap counter reads GetTouchInfo +0x10 and +0x14, a tap's
    // press and release): Confirm is the tap.
    if (btl_->b[0x7d78] && h.confirm) h.touch14 = true;
    // (RunSweep: a message waiting for a tap gets one every eighth tick)
    if (sweep_step_ && btl_->b[0x7d78] && h.trace_n % 16 < 2) h.confirm = h.confirm_repeat = h.touch14 = true;
    // The command list's buttons (CheckEscape: item 3 held runs; BattleMain: item 1 the auto toggle).
    // PARITY: ENHANCEMENT L + R held together is the on-screen Run button (held while both are held); the escape
    // itself is the VERIFIED CheckEscape.
    // PARITY: ENHANCEMENT (T22) the command list's Escape: the same button, held while Confirm is held with the hand on it (the list open)
    if (!h.Ptr(0x6e20)) h.cmd_owner = 0, h.cmd_escape = false;  // (no member's list open: the next one starts in column 1)
    const bool escape = h.cmd_escape && h.Ptr(0x6e20) == h.cmd_owner && in.Held(Key::Confirm);
    // PARITY: ENHANCEMENT test canary (Milestone 146, T4): FFD_RUN_CANARY=1 never holds the button (block run_away must fail)
    static const bool run_canary = std::getenv("FFD_RUN_CANARY") != nullptr;
    const pad::Row &run_keys = pad::Of(pad::Act::RunAway);
    if (uint8_t *run = h.CommandItem(3))
        run[0x12] = ((in.Held(run_keys.key) && in.Held(run_keys.key2)) || escape) && !run_canary ? 1 : 0;
    // PARITY: ENHANCEMENT (Milestone 147, T5 (b)) auto battle on X / Square, the left button
    if (uint8_t *aut = h.CommandItem(1); aut && in.Pressed(pad::KeyOf(pad::Act::AutoBattle))) {
        aut[0x12] ^= 1;
        std::printf("battle: auto %s (pad)\n", aut[0x12] ? "on" : "off");
    }
    if (h.pass) std::printf("battle: pass key (pad)\n");
    if (live_) live_->CaptureEfcPrev();  // B6: the effects' words before this tick (render interpolation)
    h.pal.StepPrev();
    obj_prev_.assign(2 * static_cast<size_t>(btl::kActors), 0.f);  // (the drawn positions before this tick)
    for (size_t k = 0; k < static_cast<size_t>(btl::kActors); ++k) {
        std::memcpy(&obj_prev_[2 * k], &btl_objs_[k * kObjSize + 0xb8], 4);
        std::memcpy(&obj_prev_[2 * k + 1], &btl_objs_[k * kObjSize + 0xbc], 4);
    }
    btl_->h = &h;
    {  // GameClass::run @ 0x3d7a24..0x3d7ac0: MainFunc runs GameClass+0x1c times this tick (BattleMain's auto toggle
       // stores 2 for the next tick), then +0x1c = 1; the second step sees no new key triggers (consumed).
        const int runs = h.word_1c > 1 ? h.word_1c : 1;
        h.word_1c = 1;
        for (int r = 0; r < runs; ++r) {
            if (r) h.up = h.down = h.left = h.right = h.confirm = h.cancel = h.start = h.pass = h.all_key = h.page_up = h.page_down = false;
            if (h.trace && (h.confirm || h.confirm_repeat || h.touch14 || h.start || h.cancel || h.pass))
                std::fprintf(h.trace, "I %d %d %d %d %d %d %d\n", h.trace_n, h.confirm ? 1 : 0, h.touch14 ? 1 : 0,
                             h.confirm_repeat ? 1 : 0, h.start ? 1 : 0, h.cancel ? 1 : 0, h.pass ? 1 : 0);
            if (sweep_step_) {
                const int on = sweep_step_(h.trace, h.trace_n);
                if (uint8_t *aut = h.CommandItem(1)) aut[0x12] = static_cast<uint8_t>(on);
            }
            if (h.trace) {  // the Run / auto buttons' states, when one is on or goes off
                const uint8_t *run = h.CommandItem(3), *aut = h.CommandItem(1);
                const int now = (run && run[0x12] ? 1 : 0) | (aut && aut[0x12] ? 2 : 0);
                if (now || h.trace_buttons) std::fprintf(h.trace, "K %d %d %d\n", h.trace_n, now & 1, now >> 1);
                h.trace_buttons = now;
            }
            h.bars.Reset();
            // Test hook: FFD_BTL_LOOKS=<actor>:<status bits, hex>:<step> gives an actor a looks-changing status (mini 10, frog
            // 20, at BTLACT +0xb4) and runs the live change (run_tests' battle_looks).
            static const char *const looks = std::getenv("FFD_BTL_LOOKS");
            if (int who = 0, step = 0; looks) {
                unsigned bits = 0;
                if (std::sscanf(looks, "%d:%x:%d", &who, &bits, &step) == 3 && ++looks_step_ == step && who >= 0 && who < btl::kActors) {
                    uint8_t *a = btl_->Act(who);
                    ability::W32Le(a + 0xb4, static_cast<uint32_t>(ability::S32(a + 0xb4)) | bits);
                    ability::W32Le(a + 0xbc, static_cast<uint32_t>(ability::S32(a + 0xbc)) | 0x4000u);
                    if (who < 5) h.SetPlayerTransform(a);
                    else h.SetEnemyTransformStatus(a, true);
                }
            }
            btl::BattleScene(*btl_);
            static const char *const probe = std::getenv("FFD_TARGET_PROBE");
            static bool probed = false;
            if (probe && !probed && h.Ptr(0x6e20) && ability::S32(btl_->b.data() + 0x6e18) == 1 && h.Selection(0) >= 0) probed = true, ProbeTargets(probe);
            // (MainScene::Run draws once per tick: two steps of the auto battle share one draw pass, Milestone 115)
            const bool last = r == runs - 1 || ended_;
            if (last) StepDraw(*btl_, &h, h.trace, h.trace_n);
            if (h.trace) {
                TraceStep(h.trace, h.trace_n, *btl_);
                TraceState(h.trace, h.trace_n, *btl_);
                TraceList(h.trace, h.trace_n, *btl_);
                TraceDraw(h.trace, h.trace_n++, *btl_, h);
                if (!sweep_step_) std::fflush(h.trace);
            }
            pal::PaletteSync(h.pal.c, h.pal);  // (GameClass::run @ 0x3d7b60: after every MainFunc, then ChangeMainFunc)
            {  // PARITY: ENHANCEMENT (T23's check) FFD_AUTO_LOG: the auto button's state after each step (tools/check_automark.py)
                static const bool log = std::getenv("FFD_AUTO_LOG") != nullptr;
                const uint8_t *aut = h.CommandItem(1);
                if (log) std::printf("autostate %d %d %d\n", h.auto_battle, h.auto_step, aut && aut[0x12] ? 1 : 0);
                ++h.auto_step;
            }
            if (last) break;  // (the battle is over: the next MainFunc is the field's; Milestone 115: it began anew)
        }
    }
    btl_->h = nullptr;
    {  // Milestone 93's effect-length check: each auto-release effect lives exactly its data's frame count in ticks
        std::map<uint64_t, std::pair<int, int>> now;  // effect -> (ticks seen, length)
        uint64_t e = 0;
        std::memcpy(&e, h.EfcAt(kEfcMgr, 8), 8);
        for (int n = 0; e && n < kEfcPool; ++n) {
            const uint8_t *p = h.EfcAt(e, mtx::kEfcSize);
            if (!p) break;
            if (p[0x19] && p[0x18] && !p[0x1c]) {
                int32_t len;
                float t;
                std::memcpy(&len, p + 0x50, 4);
                std::memcpy(&t, p + 0x34, 4);
                auto it = efc_live_.find(e);
                // (BattleMain starts an effect and steps it in the same tick; it goes back to the pool in the tick
                // its time reaches the length: seen after len - 1 ticks, lived len)
                (void)t;
                now[e] = it != efc_live_.end() ? std::make_pair(it->second.first + 1, len) : std::make_pair(2, len);
            }
            std::memcpy(&e, p + 8, 8);
        }
        for (const auto &[addr, v] : efc_live_) {
            if (now.count(addr)) continue;
            ++efc_ended_;
            if (v.first != v.second) {  // (a stun effect starts behind the damage numbers: its delay adds ticks)
                if (v.first < v.second) ++efc_short_;
            } else {
                ++efc_exact_;
            }
        }
        efc_live_ = std::move(now);
    }
    if (std::getenv("FFD_ANM_TRACE")) {  // FFD_ANM_TRACE=1: the sprite objects every tick
        std::printf("anm: t%d", age_);
        for (uint8_t *o : h.Objects()) {
            float x, y;
            std::memcpy(&x, o + 0x28, 4);
            std::memcpy(&y, o + 0x2c, 4);
            std::printf(" [%.0f,%.0f a%d f%.0f face%d mv%d->%d]", x, y, ability::S32(o + 0xf4), [&] {
                float f;
                std::memcpy(&f, o + 0xf8, 4);
                return f;
            }(), ability::S32(o + 0x40), o[0x178], ability::S32(o + 0x19c));
        }
        std::printf("\n");
    }
    SyncLive(game);
    if (std::getenv("FFD_LIVE_TRACE") && age_ % 10 == 0) {  // FFD_LIVE_TRACE=1: the scheduler state every 10 ticks
        const uint8_t *B = btl_->b.data();
        std::printf("live: t%d scene %d/%d sched %d menu %d/%d page %d target %d q %d/%d 7df4 %x acts:", age_,
                    ability::S32(B + 0x6de8), ability::S32(B + 0x6dec), ability::S32(B + 0x6dfc), B[0x6e0c], B[0x6e0d],
                    ability::S32(B + 0x6e18), B[0x7c4c], ability::S32(B + 0x7fe8), ability::S32(B + 0x7fec),
                    ability::S32(B + 0x7df4));
        for (int k = 0; k < btl::kActors; ++k) {
            const uint8_t *a = btl_->Act(k);
            if (a[0]) std::printf(" [%d hp%d atb%d/%d b4 %x]", k, ability::S32(a + 0x30), ability::S32(a + 0x408),
                                  ability::S32(a + 0x40c), ability::S32(a + 0xb4));
        }
        for (int k = 0; k < 6; ++k)
            if (const uint8_t *w = h.P(h.StoreWin(k), 0x120))
                std::printf(" w%d n%d c%d sel%d", k, ability::S32(w + 0xc0), ability::S32(w + 0xa8), ability::S32(w + 0xf8));
        std::printf("\n");
    }
    if (!ended_) return true;
    FinishLive();
    return false;
}

// PARITY: GLUE-ADAPTER the live image -> the display records (HP / status / gauges, damage popups and logs, the menu phase, the result lines)
void BattleSystem::SyncLive(GameCore &game) {
    const uint8_t *B = btl_->b.data();
    ++age_;
    for (Actor &a : actors_) {
        a.prev_gauge = a.gauge;
    }
    if (const char *w = std::getenv("FFD_BTL_EFFECT_AT")) EffectAtForTest(w);  // (test hook, T180: a chosen effect in a real battle)
    if (const char *w = std::getenv("FFD_BTL_ACTWORD_AT")) ActWordsAtForTest(w);  // (test hook, M209: T146's Float gained / lost mid-battle)
    if (message_ticks_ > 0) --message_ticks_;
    const int32_t scene = ability::S32(B + 0x6de8), sched = ability::S32(B + 0x6dfc);
    const bool now_paused = scene == 5;
    if (now_paused != paused_) {
        paused_ = now_paused;
        std::printf("battle: %s\n", paused_ ? "paused" : "resumed");
    }
    // The first scheduled actor (+0x8138 queue, BattleScadule's) names the source of this tick's
    // HP changes; between actions the last one is kept (the damage shows after the action ends).
    for (int q = 0; q < btl::kActors; ++q) {
        const int32_t k = ability::S32(B + 0x8138 + 4 * static_cast<size_t>(q));
        if (k >= 0 && k < btl::kActors) {
            last_src_ = k;
            break;
        }
    }
    const int src = last_src_;
    {
        const int sa = src >= 0 ? ActorOfSlot(src) : -1;
        const bool enemy_turn = sa >= 0 && actors_[static_cast<size_t>(sa)].enemy && ability::S32(B + 0x8138) >= 0;
        if (enemy_turn && B[0x6e0d] && !active_noted_)
            std::printf("battle: active mode: %s acts during the command window\n", actors_[static_cast<size_t>(sa)].name.c_str());
        active_noted_ = enemy_turn && B[0x6e0d];
    }
    for (size_t i = 0; i < actors_.size(); ++i) {
        Actor &x = actors_[i];
        const int k = BtlSlot(i);
        if (k < 0) continue;
        const uint8_t *a = btl_->Act(k);
        if (!a[0]) continue;
        const bool was_alive = x.alive();
        const int hp = ability::S32(a + 0x30);
        const int before = prev_hp_[static_cast<size_t>(k)];
        x.hp = hp;
        x.max_hp = ability::S32(a + 0x2c);
        x.status = static_cast<uint32_t>(ability::S32(a + 0xb4));
        x.atb_counter = ability::S32(a + 0x408);
        x.atb_wait = std::max(1, ability::S32(a + 0x40c));
        x.gauge = GaugeOf(x);
        if (!x.enemy) {
            SetMemberWord(x.id, 0x118, hp);
            const int mp = ability::S32(a + 0x38), was = MemberWord(x.id, 0x11c);
            if (mp < was) {  // CalcMagicUseLostValue paid a spell (+0x46c the action's magic)
                const int spell = ability::S32(a + 0x46c);
                std::printf("battle: %s casts %s (%d MP)\n", x.name.c_str(), SpellName(game, spell).c_str(), was - mp);
            }
            SetMemberWord(x.id, 0x11c, mp);
        }
        if (hp != before) {
            const int sa = src >= 0 ? ActorOfSlot(src) : -1;
            const std::string who = sa >= 0 ? actors_[static_cast<size_t>(sa)].name : std::string("?");
            std::printf("battle: %s -> %s: %d%s\n", who.c_str(), x.name.c_str(), std::abs(before - hp),
                        hp > before ? " healed" : "");
            prev_hp_[static_cast<size_t>(k)] = hp;
        }
        if (was_alive && !x.alive()) {
            if (x.enemy) EnemyDown(x);
            else std::printf("battle: %s is down\n", x.name.c_str());
        }
    }
    if (SettingLogOn()) SettingLog();
    // The menu (+0x6e0d open, +0x6e20 the actor, +0x6e18 the page, +0x7c4c the target choice).
    const bool menu = B[0x6e0d] != 0;
    if (menu) {
        uint64_t ap = 0;
        for (int b = 7; b >= 0; --b) ap = ap << 8 | B[0x6e20 + static_cast<size_t>(b)];
        const int slot = btl_->ActorOf(ap);
        const int ai = slot >= 0 ? ActorOfSlot(slot) : -1;
        if (ai >= 0) cmd_actor_ = static_cast<size_t>(ai);
        const int32_t page = ability::S32(B + 0x6e18);
        if (page == 2 && page_prev_ != 2) {  // CheckBattleMenuSkill's list (+0x6fcc ids, +0x79cc usable)
            std::string ids;
            for (int i = 0; i < 0x280; ++i) {
                const int32_t id = ability::S32(B + 0x6fcc + 4 * static_cast<size_t>(i));
                if (id < 1) break;
                ids += " " + std::to_string(id);
            }
            int usable = 0, n = 0;
            for (int i = 0; i < 0x280 && ability::S32(B + 0x6fcc + 4 * static_cast<size_t>(i)) >= 1; ++i, ++n) usable += B[0x79cc + static_cast<size_t>(i)] != 0;
            std::printf("battle: magic list%s (%d of %d usable)\n", ids.empty() ? " (empty)" : ids.c_str(), usable, n);
            // (Milestone 166, T33 (f) (4): each entry's id, usable byte and name -- the bar's rows are checked against it)
            std::string each;
            for (int i = 0; i < n; ++i) {
                const int32_t id = ability::S32(B + 0x6fcc + 4 * static_cast<size_t>(i));
                each += " " + std::to_string(id) + ":" + (B[0x79cc + static_cast<size_t>(i)] ? "1" : "0") + ":" + SpellName(game, id) + "|";
            }
            std::printf("battle: spell list slot %d command %d [%s ]\n", slot, ability::S32(B + 0x6e28), each.c_str());
        }
        page_prev_ = page;
        phase_ = B[0x7c4c] ? Phase::Target : page == 2 ? Phase::MagicList : page == 3 ? Phase::ItemList : Phase::Command;
        if (!menu_prev_ && ai >= 0 && page >= 1) {
            std::string list;
            const int n = std::clamp(ability::S32(B + 0x6e80), 0, 64);
            for (int i = 0; i < n; ++i) {
                const int id = ability::S32(B + 0x6e84 + 4 * static_cast<size_t>(i));
                std::string label(game.assets().PairName(5, id));
                const bool on = id >= 0 && id < 0x100 && B[0x6f84 + static_cast<size_t>(id)];
                list += " [" + std::to_string(id) + " " + label + (on ? "" : " sealed") + "]";
            }
            std::printf("battle: commands of %s:%s\n", actors_[cmd_actor_].name.c_str(), list.c_str());
            menu_prev_ = true;
        }
    } else {
        menu_prev_ = false;
        page_prev_ = 0;
        phase_ = scene <= 1 ? Phase::Intro : Phase::Active;
    }
    // The top message (+0x7c6c shown, +0x7c6d the text).
    if (B[0x7c6c]) {
        const std::string line(reinterpret_cast<const char *>(B + 0x7c6d));
        if (line != message_ && !line.empty()) {
            std::printf("battle: top: %s\n", line.c_str());
            if (line == std::string(game.assets().Msg(kMsgCounter)))  // CheckCounter's banner (0x13a)
                for (int q = 0; q < btl::kActors; ++q) {
                    const int32_t k = ability::S32(B + 0x8138 + 4 * static_cast<size_t>(q));
                    const int ai = k >= 0 && k < btl::kPartySlots ? ActorOfSlot(k) : -1;
                    if (ai >= 0) {
                        std::printf("battle: %s counters\n", actors_[static_cast<size_t>(ai)].name.c_str());
                        break;
                    }
                }
            message_ = line;
        }
        message_ticks_ = 2;
    } else if (message_ticks_ <= 0) {
        message_.clear();
    }
    // The end (BattleScadule +0x6dfc: 3 win, 4 lose, 5 escape, 6 BattleScaduleEnd, 7 telepo).
    if (sched >= 3 && end_state_ == 0) {
        end_state_ = sched;
        if (sched == 3) {
            result_ = BattleResult::Victory;
            CheatRewards(game);  // (T50: before the verified WinRewardStep)
            win_exp_total_ = ability::S32(B + btl::kDropExp);
        } else if (sched == 4) {
            result_ = BattleResult::Defeat;
            std::printf("battle: defeat%s\n", scripted_ ? " (scripted battle: the story continues)" : " -> game over");
        } else {
            result_ = BattleResult::Escaped;
            // (6: BattleScaduleEnd, the battle script's end -- op 240, e.g. the opening's sparring match)
            std::printf(sched == 6 ? "battle: scripted end (BattleScaduleEnd)\n" : "battle: escaped\n");
        }
    }
    if (end_state_ == 3 && win_exp_total_ >= 0 && ability::S32(B + btl::kWinState) >= 2) {  // WinRewardStep ran
        exp_won_ = win_exp_total_;
        exp_share_ = ability::S32(B + btl::kDropExp);
        gil_won_ = ability::S32(B + btl::kDropGil);
        std::printf("battle: victory, %d EXP (%d each), %d gil, %d JP\n", exp_won_, exp_share_, gil_won_,
                    ability::S32(B + btl::kDropAp));
        win_exp_total_ = -1;
    }
    if (end_state_ != 0 && phase_ == Phase::Active) phase_ = Phase::Result;
}

// T50 (Milestone 161) the Cheat tab's EXP / AP / Gil Multiplier: the drop totals the verified AddEnemyDropData summed, scaled once
// when the win is first seen (BattleScadule +0x6dfc = 3), while BattleScaduleWin has not reached its reward step (+0x6e00 < 2); the
// verified WinRewardStep then adds the passive bonuses, hands the gil out and shares the EXP, so the result lines and the level-ups
// follow. The original's caps of the totals (AddDropExp / AddDropGil 9999999, AddDropAP 999). At 1x nothing is written.
// PARITY: ENHANCEMENT (Milestone 161, T50) beside the verified battle (game/cheats.h)
void BattleSystem::CheatRewards(GameCore &game) {
    const GameSettings &st = game.assets().settings;
    if (cheats::Canary("mult")) return;
    if (st.exp_mult == cheats::kMultOne && st.ap_mult == cheats::kMultOne && st.gil_mult == cheats::kMultOne) return;
    uint8_t *B = btl_->b.data();
    if (ability::S32(B + btl::kWinState) >= 2) {
        std::printf("cheat: the reward step already ran: totals not scaled\n");
        return;
    }
    const int32_t exp = ability::S32(B + btl::kDropExp), gil = ability::S32(B + btl::kDropGil), ap = ability::S32(B + btl::kDropAp);
    const int32_t exp2 = cheats::Scale(exp, st.exp_mult, 9999999), gil2 = cheats::Scale(gil, st.gil_mult, 9999999),
                  ap2 = cheats::Scale(ap, st.ap_mult, 999);
    ability::W32Le(B + btl::kDropExp, static_cast<uint32_t>(exp2));
    ability::W32Le(B + btl::kDropGil, static_cast<uint32_t>(gil2));
    ability::W32Le(B + btl::kDropAp, static_cast<uint32_t>(ap2));
    std::printf("cheat: battle totals EXP %d -> %d (%s), gil %d -> %d (%s), AP %d -> %d (%s)\n", exp, exp2, cheats::kMultName[st.exp_mult],
                gil, gil2, cheats::kMultName[st.gil_mult], ap, ap2, cheats::kMultName[st.ap_mult]);
}

// PARITY: ENHANCEMENT test log (Milestone 150, T10's "every setting verified to work"): reads the live image only
bool BattleSystem::SettingLogOn() {
    static const bool on = std::getenv("FFD_SETTING_LOG") != nullptr;
    return on;
}

// Per tick: (1) Battle speed: the step at which each party member's gauge (+0x408 counter / +0x40c wait) is first full;
// (2) Battle mode: while a list (+0x6e18 page > 1) or the target choice (+0x7c4c) is open, the steps all gauges moved
// (BattleScaduleMain's hold: Wait = 0); (3) Messages: each run of the message timer +0x7d70 (its length in ticks, +0x7de4's word).
// PARITY: ENHANCEMENT test log (Milestone 150, T10) beside the live battle, reads only
void BattleSystem::SettingLog() {
    const uint8_t *B = btl_->b.data();
    set_counter_.resize(static_cast<size_t>(btl::kActors), 0);
    int moved = 0;
    for (int k = 0; k < btl::kActors; ++k) {
        const uint8_t *a = btl_->Act(k);
        const int32_t c = a[0] ? ability::S32(a + 0x408) : 0;
        const size_t i = static_cast<size_t>(k);
        if (a[0] && c > set_counter_[i]) ++moved;
        // (a fill: from the step the counter was set back to 0 (InitATBWait) to the step it reaches the wait)
        if (k < 5 && a[0] && c == 0 && set_counter_[i] != 0) set_from_[i] = age_, set_full_[i] = false;
        set_counter_[i] = c;
        if (k < 5 && a[0] && !set_full_[i] && c >= std::max(1, ability::S32(a + 0x40c))) {
            set_full_[i] = true;
            if (set_from_[i] >= 0)
                std::printf("setting: gauge %d filled in %d steps (speed word %d, wait %d)\n", k, age_ - set_from_[i], ability::S32(B + 0x7de0),
                            ability::S32(a + 0x40c));
        }
    }
    // (a hold counts the steps with the list open before and after: the step that opened it may still move the gauges)
    const bool hold = B[0x6e0d] && (B[0x7c4c] || ability::S32(B + 0x6e18) > 1);
    if (hold && set_hold_prev_) ++set_hold_ticks_, set_hold_moves_ += moved;
    set_hold_prev_ = hold;
    if (!hold && set_hold_ticks_) {
        std::printf("setting: list open %d steps, gauges moved %d times (mode word %d)\n", set_hold_ticks_, set_hold_moves_, btl_->wait_mode);
        set_hold_ticks_ = set_hold_moves_ = 0;
    }
    // (Cursor location: the command window's first row when it opens, JobsMenuListControl's +0xf8 of store window 0)
    const int32_t page = B[0x6e0d] ? ability::S32(B + 0x6e18) : 0;
    if (page == 1 && set_page_ != 1 && live_)
        if (const uint8_t *w = live_->P(live_->StoreWin(0), 0x120))
            std::printf("setting: command window opens on row %d (cursor word %d)\n", ability::S32(w + 0xf8), btl_->cursor_memory);
    if (page == 1 && live_)
        if (const uint8_t *w = live_->P(live_->StoreWin(0), 0x120)) set_row_ = ability::S32(w + 0xf8);
    if (page == 0 && set_page_ != 0) std::printf("setting: command window closed on row %d\n", set_row_);
    set_page_ = page;
    const int32_t t = ability::S32(B + 0x7d70);
    if (t > 0) {
        if (!set_msg_ticks_) set_msg_word_ = t;
        ++set_msg_ticks_;
    } else if (set_msg_ticks_) {
        std::printf("setting: message %d steps (timer %d, message word %d)\n", set_msg_ticks_, set_msg_word_, ability::S32(B + 0x7de4));
        set_msg_ticks_ = 0;
    }
}

// PARITY: GLUE-ADAPTER EndBattle's GameClass::ModeChange: the members' MEMBER_STATUS images back into the live records, the bag delta and the gil, the field BGM
void BattleSystem::FinishLive() {
    active_ = false;
    std::printf("battle: effects: %d ended, %d lived exactly their length in ticks, %d ended early\n", efc_ended_,
                efc_exact_, efc_short_);
    std::printf("battle: draw-check %ld monster frames\n", draw_monsters_);
    if (efc_variants_ > 0) std::printf("battle: %llu effect layers in a colour variant\n", static_cast<unsigned long long>(std::exchange(efc_variants_, 0)));
    bg_effects_ = 0;
    std::printf("battle: effect pictures: %ld images in %ld frames, %ld without a picture, %ld draw-check mismatches\n",
                efc_img_total_, efc_frames_, efc_miss_, efc_bad_);
    std::printf("battle: particles: %ld quads drawn, %ld without a picture\n", particle_quads_, particle_miss_);
    particle_quads_ = particle_miss_ = 0;
    const iart::Count art = iart::TakeCount();
    std::printf("battle: draw-check %ld actor frames (%ld mirrored), %ld weapon frames, %ld mismatches\n", draw_checks_,
                draw_flipped_, art.weapons, draw_bad_);
    std::printf("battle: art-check %ld i-mode pictures (%ld small effects), %ld without a cell table entry\n", art.drawn, art.small, art.missing);
    std::printf("battle: t36 party shift %.0f: %ld member draws, %ld enemy draws, %ld mismatches (anchors: members from %.0f, enemies to %.0f; %ld owned draws between)\n",
                t36_.off, t36_.party, t36_.enemy, t36_.bad, t36_.party_min, t36_.enemy_max, t36_.between);
    t36_ = {};
    draw_checks_ = draw_flipped_ = draw_bad_ = draw_monsters_ = 0;
    ability::GameState &g = *btl_g_;
    std::vector<int> ids;
    for (const Actor &p : actors_)
        if (!p.enemy && p.id >= 0 && p.id < ability::kRosterSize) ids.push_back(p.id);
    // AddAp's rewards land in roster[+0x30], the member's own image.
    for (int id : ids) {
        const int old_level = View(id).level;
        // The battle ran on GameClass's own records in the original: the member's record as the battle left it.
        Record(id) = g.roster[static_cast<size_t>(id)];
        const PartyMemberState s = View(id);
        for (const Actor &a : actors_)
            if (!a.enemy && a.id == id) {
                if (s.level != old_level) std::printf("battle: %s reaches level %d (from %d)\n", a.name.c_str(), s.level, old_level);
                std::printf("battle: %s LV %d EXP %d HP %d/%d MP %d/%d\n", a.name.c_str(), s.level, s.exp, s.hp, s.max_hp,
                            s.mp, s.max_mp);
            }
    }
    // The bag in use as the battle left it (the counts, the slots' order, the gil): the battle's changes are GameClass's own.
    if (bag_) {
        for (int id = 1; id < ability::kMaxItems; ++id) {
            const int d = g.item_count[static_cast<size_t>(id)] - bag_start_[static_cast<size_t>(id)];
            if (d) std::printf("battle: bag item %d %+d\n", id, d);
        }
        fieldscript::Inventory &inv = bag_->inventory();
        const size_t k = static_cast<size_t>(inv.bag);
        inv.count[k] = g.item_count;
        inv.order[k] = g.item_order;
        if (g.money[0] != inv.money[k]) std::printf("battle: gil %d -> %d\n", inv.money[k], g.money[0]);
        inv.money[k] = g.money[0];
    }
    std::printf("battle: end (%s)\n", result_ == BattleResult::Victory   ? "victory"
                                      : result_ == BattleResult::Escaped ? "escaped"
                                                                         : "defeat");
    // GameClass::ModeChange leaves the battle scene: BattleClass::BattleSceneEnd (VERIFIED) frees the
    // lists and tears the menu objects down (the port-owned store: the hooks' defaults).
    btl_->h = live_.get();
    btl::BattleSceneEnd(*btl_);
    btl_->h = nullptr;
    if (std::FILE *f = live_->trace) {  // L: what the battle leaves the field (the records, the gil, the bag in use): emu_ticks.py's end check
        const auto put = [f](const char *tag, size_t off, const void *v, size_t n) {
            std::fprintf(f, "L %s %#zx ", tag, off);
            for (size_t i = 0; i < n; ++i) std::fprintf(f, "%02x", static_cast<const uint8_t *>(v)[i]);
            std::fprintf(f, "\n");
        };
        for (int k = 0; k < ability::kRosterSize; ++k)
            put("G", 0x1a180 + static_cast<size_t>(k) * ability::kMemberSize + 0x30, Record(k).data() + 0x30, ability::kMemberSize - 0x30);
        if (bag_) {
            const fieldscript::Inventory &inv = bag_->inventory();
            const party::Table t = bag_->PartyTable();
            // (a battle's trace has the party and the bag in use as number 0: the G lines above)
            put("G", 0x21428, t.slots + 8 * static_cast<size_t>(std::clamp(*t.party, 0, 2)), 0x14);  // (places 0..4: the fighters)
            put("G", 0x21488, &inv.money[static_cast<size_t>(inv.bag)], 4);
            put("P", 0x25338, inv.count[static_cast<size_t>(inv.bag)].data(), 0xa00);
            put("P", 0x25340, inv.order[static_cast<size_t>(inv.bag)].data(), 0xa00);
        }
    }
    live_.reset();
    btl_->mem.pop_back();
}

// PARITY: GLUE-ADAPTER a copy of the live GameClass image (party 0 = `party`) for the menu's verified code
std::unique_ptr<ability::GameState> BattleSystem::MenuState(const std::array<int, 8> &party) {
    if (!abil_ok_) return nullptr;
    auto g = std::make_unique<ability::GameState>(Live());  // the records as they are (SetJobStatus's terms in them)
    g->party = 0;
    for (size_t i = 0; i < 8; ++i) {
        const int id = party[i];
        g->party_slots[i] = id >= 0 && id < ability::kRosterSize ? id : -1;
    }
    return g;
}

}  // namespace ffd::game
