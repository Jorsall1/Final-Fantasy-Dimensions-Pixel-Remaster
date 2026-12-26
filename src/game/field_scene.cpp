// field_scene.cpp -- see field_scene.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: GLUE the live field (every function has its own tag)

#include "game/unhandled.h"
#include "game/field_scene.h"
#include "game/lang.h"
#include "render/lang_font.h"
#include "game/event_sweep.h"
#include "game/original_fixes.h"
#include "game/cheats.h"

#include "game/pad_layout.h"
#include "game/imode_field.h"

#include "game/main_live.h"
#include "game/hand_cursor.h"
#include "game/imode_window.h"
#include "game/menu_draw.h"
#include "game/pad_list.h"
#include "game/pad_reach.h"
#include "game/field_window.h"
#include "game/interp_probe.h"
#include "game/field_player.h"
#include "game/field_ref.h"
#include "game/text_host.h"
#include "game/game_rand.h"

#include "game/save_live.h"
#include "game/text_room.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <utility>
#include <vector>

namespace ffd::game {

namespace {

using platform::Key;

// Native 250 x 300 fldchr sheet: 5 x 6 grid of 50 px cells.
constexpr int kCharaGridCols = 5;
constexpr int kCharaGridRows = 6;
constexpr int kCharaGridPx = 50;

constexpr int kMsgScale = 2;            // bitmap font scale in the window
// Message window: 608 wide, text from +14, the page cursor at w - 22. A full
// line must end before the cursor: 47 cells of 6 x kMsgScale = 564 px
// (50 cells ran 600 px, past the window's right edge).
constexpr float kMsgWindowW = 608.f;
constexpr float kMsgTextX = 14.f;
constexpr int kMsgMaxCols =
    static_cast<int>((kMsgWindowW - kMsgTextX - 24.f) / (render::BitmapFont::kCellW * kMsgScale));  // 47
static_assert(kMsgMaxCols * render::BitmapFont::kCellW * kMsgScale + kMsgTextX <= kMsgWindowW - 22.f,
              "a full message line fits inside the window");

const render::Color kWhite{1.f, 1.f, 1.f, 1.f};
const render::Color kShadow{0.f, 0.f, 0.f, 0.7f};


// PARITY: ENHANCEMENT log text
const char *DirName(Dir d) {
    switch (d) {
        case Dir::Up: return "up";
        case Dir::Down: return "down";
        case Dir::Left: return "left";
        case Dir::Right: return "right";
    }
    return "?";
}

// UTF-8 script text -> the ASCII bitmap font: typographic punctuation and
// full-width forms fold to ASCII, anything else becomes '?'.
// PARITY: PLATFORM text folding for the PC font
std::string ToFontText(std::string_view in) {
    std::string out;
    out.reserve(in.size());
    if (!lang::English()) {  // (Milestone 221: the other languages' fonts have the text's own characters)
        for (const char c : in)
            if (c != '\r') out += c;
        return out;
    }
    for (size_t i = 0; i < in.size();) {
        const auto c = static_cast<unsigned char>(in[i]);
        uint32_t cp = c;
        size_t n = 1;
        if (c >= 0xf0 && i + 3 < in.size()) {
            cp = ((c & 7u) << 18) | ((in[i + 1] & 0x3fu) << 12) | ((in[i + 2] & 0x3fu) << 6) | (in[i + 3] & 0x3fu);
            n = 4;
        } else if (c >= 0xe0 && i + 2 < in.size()) {
            cp = ((c & 15u) << 12) | ((in[i + 1] & 0x3fu) << 6) | (in[i + 2] & 0x3fu);
            n = 3;
        } else if (c >= 0xc0 && i + 1 < in.size()) {
            cp = ((c & 31u) << 6) | (in[i + 1] & 0x3fu);
            n = 2;
        }
        i += n;
        if (cp == '\n' || (cp >= 32 && cp < 127)) out += static_cast<char>(cp);
        else if (cp == 0x2018 || cp == 0x2019) out += '\'';
        else if (cp == 0x201c || cp == 0x201d) out += '"';
        else if (cp == 0x2026) out += "...";
        else if (cp == 0x2014 || cp == 0x2015) out += "--";
        else if (cp == 0x2013 || cp == 0x30fc) out += '-';
        else if (cp == 0x3000 || cp == 0xa0) out += ' ';
        else if (cp >= 0xff01 && cp <= 0xff5e) out += static_cast<char>(cp - 0xfee0);
        else if (cp >= 0xe0 && cp <= 0xe5) out += 'a';
        else if (cp >= 0xe8 && cp <= 0xeb) out += 'e';
        else if (cp == 0xe7) out += 'c';
        else if (cp == 0xf4) out += 'o';
        else if (cp == 0xa9 || cp == 0x3a9 || cp == 0x266a) out.append(in.substr(i - n, n));  // (the font has them)
        else if (cp != '\r') out += '?';
    }
    return out;
}

// PARITY: GLUE-ADAPTER colour helper
render::Color Rgba(uint32_t c) {
    return {static_cast<float>((c >> 24) & 255) / 255.f, static_cast<float>((c >> 16) & 255) / 255.f,
            static_cast<float>((c >> 8) & 255) / 255.f, 1.f};
}

}  // namespace

// The message tags (<chaN>, <tmpN>, ...): GameClass::StrParseMessageOneLine (VERIFIED, game/text_parse.cpp),
// the call FieldClass::GetMessageData / GetMessageNameData @ 0x3bddbc..0x3bde30 make on the stored text.
// PARITY: GLUE-ADAPTER adapter: the field's sources for the tags (event variables, member names, party table)
std::string FieldScene::ExpandTokens(std::string_view text) const {
    LiveTextHost h;
    h.game = game_;
    h.variable = [this](int32_t type, int32_t index) { return events_vm_.GetVariable(type, index); };
    h.member_name = [this](int32_t member) { return MemberDisplayName(member); };
    h.party_slot = [this](int32_t slot) { return events_vm_.PartySlot(slot); };
    return text::StrParseMessageOneLine(h, std::string(text));
}

// PARITY: GLUE-ADAPTER message lookup
std::string FieldScene::DefaultName(int member) const {
    if (!game_) return "Sol";
    const std::string_view name = game_->assets().messages.Get(4, member, game_->assets().language);
    return name.empty() ? std::string("Sol") : std::string(name);
}

// A save keeps the member's name as text: one made in another language has that language's default name, which is no typed one.
// PARITY: ENHANCEMENT (Milestone 221) the languages
bool FieldScene::IsDefaultName(int member, const std::string &name) const {
    return name == DefaultName(member) || (game_ && game_->assets().IsDefaultName(member, name));
}

// PARITY: GLUE-ADAPTER accessor
std::string FieldScene::MemberDisplayName(int member) const {
    const std::string &custom = events_vm_.MemberName(member);
    return custom.empty() ? DefaultName(member) : custom;
}

// PARITY: PLATFORM the pictures' GL textures; log line
FieldScene::~FieldScene() {
    if (sweep_) sweep_->Finish("left the field");
    LogDrawCheck();
    if (efx_)
        std::printf("field: effect pictures: %d images, %d shapes, %d without a picture; background %ld, far %ld; "
                    "draw-check %ld anchors, %ld mismatches\n", efx_->draws, efx_->shapes, efx_->miss, bg_images_,
                    far_images_, efc_checks_, efc_bad_);
    if (billboard_checks_ > 0)
        std::printf("field: billboards on chara anchors: %ld drawn, %ld off their anchor\n", billboard_checks_, billboard_bad_);
    if (efc_shaken_ > 0) std::printf("field: %ld of the anchors on a shaking chara\n", efc_shaken_);
    for (auto &kv : chip_cache_) render::DestroyTexture(&kv.second.tex);
    for (auto &kv : chara_tex_) render::DestroyTexture(&kv.second.tex);
    for (auto &kv : android_tex_) render::DestroyTexture(&kv.second.tex);
    render::DestroyTexture(&minimap_tex_);
    render::DestroyTexture(&encount_capture_);
    render::DestroyTexture(&view_kept_);
}

// ---------------------------------------------------------------------------
// Loading

// PARITY: GLUE-ADAPTER the chapter's files through the VERIFIED loaders (fs/rom_loaders.cpp, emu_load)
bool FieldScene::LoadChapter(GameCore &game, int chapter, std::string *error) {
    events_vm_.BindHost(*this);  // GetReference kinds 4..17 / CheckEventAppear (game/field_ref.cpp)
    GameAssets &a = game.assets();
    if (chapter == chapter_) return true;
    if (!index_.Load(*a.obb, chapter, error)) return false;
    // LoadCommonEvent: map 10000 of the chapter.
    std::vector<uint8_t> bytes;
    if (!index_.ReadMap(*a.obb, fs::kCommonEventMapId, &bytes, error) || !fs::ParseMapEvents(bytes, &common_, error))
        return false;
    // Script messages: msg<chapter>.dat.
    const std::string msg = "msg" + std::to_string(chapter) + ".dat";
    if (!a.ReadTexts(msg, &bytes) || !messages_.Parse(bytes, error)) {
        if (error && error->empty()) *error = "main.obb: missing " + msg;
        return false;
    }
    if (!attrs_.Load(*a.obb, error)) return false;
    chapter_ = chapter;
    events_vm_.set_chapter(chapter);
    std::printf("field: chapter %d: %zu maps, %zu common events, %s %zu messages\n", chapter, index_.entries().size(),
                common_.size(), msg.c_str(), messages_.size());
    return true;
}

// GameClass::LoadStoryGameData (VERIFIED, game/field_tick.cpp) on the port: "mpkh%d.dat" + ReadStoryMessageData =
// LoadChapter (the map index, the common events, msg%d.dat), InitFlagAndVariableOfSelect / OfLoad and SetFlag(1, 0,
// false) in groups 0..5 on the event VM; the group registers +0xe470 / +0xe474 = the scenario's group
// (LoadScenarioData's table, GameClass+0x1a050); +0x19fe8 = +0x19fe0. InitMapDataInfo / the bytearray free /
// BufferControl::Init are the port's own (LoadChapter keeps the parsed data).
// PARITY: GLUE-ADAPTER the verified LoadStoryGameData's outside calls on the port's chapter data and event VM
bool FieldScene::LoadStoryLive(GameCore &game, std::string *error) {
    namespace fm = game::fieldmode;
    struct H final : fm::Host {
        FieldScene &f;
        GameCore &game;
        std::string *error;
        H(FieldScene &s, GameCore &g, std::string *e) : f(s), game(g), error(e) {}
        int32_t Call(fm::Fn fn, std::initializer_list<int32_t> args) override {
            const int32_t *a = args.begin();
            switch (fn) {
                case fm::kLoadFile: return f.LoadChapter(game, a[0], error) ? 1 : 0;
                case fm::kReadStoryMessageData: return 1;  // (LoadChapter parsed msg%d.dat)
                case fm::kOfSelect: f.events_vm_.ResetMapLocals(); return 0;
                case fm::kOfLoad: f.events_vm_.ResetLoadLocals(); return 0;
                case fm::kSetFlagGroup:
                    f.events_vm_.SetVarWord(game::fieldvar::kGroup, a[3]);
                    f.events_vm_.SetFlagBit(a[0], a[1], a[2] != 0);
                    return 0;
                case fm::kInitMapDataInfo: case fm::kBytearrayFree: case fm::kBufferInit: return 0;  // (the port's containers)
                default: return Unhandled("H", fn);
            }
        }
        void Sprintf(const char *, std::initializer_list<int32_t>, std::initializer_list<const char *>) override {}
    } h(*this, game, error);
    fm::Story st;
    st.chapter = events_vm_.chapter();
    st.g19fe8 = story_.g19fe8;
    st.groups = scen_.t[scen::kGroupTable].data();
    st.e470 = events_vm_.VarWord(game::fieldvar::kGroupDefault);
    st.e474 = events_vm_.VarWord(game::fieldvar::kGroup);
    // (the original reads the group table unchecked: a scenario outside it is a data error here)
    if (st.chapter < 0 || st.chapter >= static_cast<int>(scen_.t[scen::kGroupTable].size())) {
        if (error) *error = "scenario " + std::to_string(st.chapter) + " outside the scenario table";
        return false;
    }
    const bool ok = fm::LoadStoryGameData(h, st);
    events_vm_.SetVarWord(game::fieldvar::kGroupDefault, st.e470);
    events_vm_.SetVarWord(game::fieldvar::kGroup, st.e474);
    story_.g19fe8 = st.g19fe8;
    if (ok)
        std::printf("field: story data of scenario %d (group %d)\n", st.chapter,
                    events_vm_.VarWord(game::fieldvar::kGroup));
    return ok;
}

// PARITY: GLUE-ADAPTER MtxTexture::LoadTextureFromICPFile into a chip slot (a cache of the sheets; GL_NEAREST, the
// i-mode overrides)
bool FieldScene::LoadChipTexture(size_t i, const std::string &name, std::string *error) {
    const int maps = game_->assets().imode_art ? ChipMapSet(name, chapter_, map_id_) : 0;  // (a map with chips of its own)
    const std::string key = maps ? name + "@" + std::to_string(maps) : name;
    const auto cached = chip_cache_.find(key);
    if (cached != chip_cache_.end()) {
        chips_[i] = &cached->second;
        pal_.LoadedPlain(0x6c + static_cast<int32_t>(i));
        chip_tile_px_[i] = cached->second.tex.width / kChipGrid - 2;
        return true;
    }
    LoadedTexture &t = chip_cache_[key];
    std::vector<uint8_t> sheet;
    render::KeepUpload(&sheet);
    const bool loaded = LoadTextureWithOverride(game_->assets(), name, &t, error, maps);
    render::KeepUpload(nullptr);
    if (!loaded) {
        chip_cache_.erase(key);
        return false;
    }
    chips_[i] = &t;
    pal_.LoadedPlain(0x6c + static_cast<int32_t>(i));
    chip_tile_px_[i] = t.tex.width / kChipGrid;
    std::printf("field: chip image %zu = %s (%dx%d, %d px chips%s", i, t.source.c_str(), t.tex.width, t.tex.height,
                t.tex.width / kChipGrid,
                t.kind == OverrideKind::Imode ? ", i-mode override, GL_NEAREST"
                                              : t.kind == OverrideKind::User ? ", override" : "");
    if (maps) std::printf("; %s as on the maps %s", name.c_str(), ChipMapSetName(maps));
    // The layers draw whole cells of a sheet with gutters (SHARP, B2).
    render::Texture plain = t.tex;
    if (render::UploadWithGutters(sheet, plain.width, plain.height, chip_tile_px_[i], &t.tex)) render::DestroyTexture(&plain);
    else chip_tile_px_[i] = 0;
    if (t.kind == OverrideKind::Imode) {
        std::printf(", %d/256 chips from %s", t.fallback_chips, name.c_str());
        if (t.render_chips > 0) std::printf(", %d from the i-mode extract", t.render_chips);
        if (t.rejected_chips > 0) std::printf(", %d rejected", t.rejected_chips);
    }
    std::printf(")\n");
    return true;
}

namespace {
// PARITY: GLUE-ADAPTER GameClass's main mode while the port's field runs (ModeCheck(3) true: no change, no wipe)
struct MapChangeLive final : game::fieldload::MapChangeHost {
    bool ModeCheck(int32_t) override { return true; }
    void ModeChange(int32_t) override {}
    void SetWipe(int32_t, int32_t, int32_t) override {}
};
}  // namespace

// PARITY: GLUE-ADAPTER LoadMapInfo's LoadFar / LoadBGLayerAnime (VERIFIED, Milestone 104) with the map's words +0xdaf8 / +0xdb48..
void FieldScene::LoadMapLayers() {
    if (!OpenEffects()) return;
    namespace fe = game::fieldefc;
    constexpr uint64_t F = FieldEffects::kField;
    efx_->language = game_ ? static_cast<int32_t>(game_->assets().language) : 1;
    SyncEffects();
    efx_->Set<uint8_t>(F + 0xdaf8, map_.far ? 1 : 0);
    if (map_.far) fe::LoadFar(*efx_, map_.far_anime, map_.far_palette);
    efx_->Set<uint8_t>(F + 0xdb48, map_.bg_anime ? 1 : 0);
    efx_->Set<int32_t>(F + 0xdb4c, map_.bg_anime_id);
    efx_->Set<int32_t>(F + 0xdb50, map_.bg_palette);
    efx_->Set<int32_t>(F + 0xdb54, map_.bg_dx);
    efx_->Set<int32_t>(F + 0xdb58, map_.bg_dy);
    bg_frame_ = -1, bg_frames_logged_ = 0;
    if (map_.bg_anime) {
        fe::LoadBGLayerAnime(*efx_, map_.bg_anime_id, map_.bg_palette);
        std::printf("field: background anime %d palette %d (%dx%d)\n", map_.bg_anime_id, map_.bg_palette,
                    efx_->S32(F + 0xdb78), efx_->S32(F + 0xdb7c));
    }
}

// PARITY: GLUE-ADAPTER GameClass::InitGameData and the VERIFIED Initialize / FieldSceneInit / LoadScenarioData; the --options of the tests
void FieldScene::Enter(GameCore &game) {
    events_vm_.BindHost(*this);  // GetReference kinds 4..17 / CheckEventAppear (game/field_ref.cpp)
    game_ = &game;
    const int map = game.field_start_map();
    if (!LoadFieldFiles(game, &error_)) {
        std::printf("field: load failed: %s\n", error_.c_str());
        game.PlayBgm(0);
        return;
    }
    InitializeLive(game);
    FieldSceneInitLive(game);
    // GameClass::LoadBootData @ 0x3dd2d0: LoadScenarioData (boot_data.dat; the scenario becomes 0), then InitGameData +
    // ReadStartData on its start words (Milestone 116: the port took a job-level cap of 0 instead of 3).
    if (!scen_loaded_) {
        if (boot_data_.size() < 8) {
            std::printf("field: load failed: main.obb: no boot_data.dat\n");
            return;
        }
        scen::LoadScenarioData(scen_, boot_data_.data());
    }
    const start::StartWords words = start::WordsOf(scen_);
    events_vm_.NewGame(words);
    game.run().play_ms = 0;  // (InitGameData)
    events_vm_.set_language(static_cast<int>(game.assets().language));
    events_vm_.set_no_encounters(game.no_encounters());
    {
        std::string why;
        battle_.SetBag(&events_vm_);
        if (!battle_.LoadData(game, &why)) std::printf("battle: data: %s\n", why.c_str());
        // InitGameData's member part + ReadStartData (VERIFIED): the 24 MEMBER_STATUS records of a new game; the
        // names are the Java side's default member names (message table 4).
        std::vector<std::string> names;
        for (int k = 0; k < 24; ++k)
            names.emplace_back(game.assets().messages.Get(4, k, game.assets().language).substr(0, 0x2f));
        battle_.NewGameRecords(game, words, names);
    }
    const int load_slot = game.load_slot();
    if (load_slot < 0) game.saves().Refresh(game);  // (--scene field: the title has not read the file yet)
    game.set_load_slot(-1);
    if (!scen_loaded_) {  // GameClass::LoadBootData @ 0x3dd4ac: LoadStoryGameData (scenario 0's data, the group registers)
        scen_loaded_ = true;
        story_.g19fe0 = scen_.Word(0x19fe0);
        story_.g19fe8 = scen_.Word(0x19fe8);
        events_vm_.set_chapter(story_.g19fe0);
        if (!LoadStoryLive(game, &error_)) {
            std::printf("field: load failed: %s\n", error_.c_str());
            return;
        }
    }
    // Variable 5:3 (FieldClass+0xe464) names the scenario the first LoadMap loads: InitGameData leaves 0; --chapter (tests)
    // another (as a script's var5[3] = n before a map change).
    if (load_slot < 0) events_vm_.SetVarWord(game::fieldvar::kE464, game.field_start_chapter());
    if (const char *path = std::getenv("FFD_FIELD_TRACE")) {  // PARITY: ENHANCEMENT test trace
        field_trace_ = std::fopen(path, "w");
        SeedGameRand(105);
        if (field_trace_)
            std::fprintf(field_trace_, "S %d %d %d %d %d %d %d 105\n", game.field_start_chapter(), map,
                         game.field_x() >= 0 ? 0 : -1, std::max(0, game.field_x()), std::max(0, game.field_y()),
                         game.field_x() >= 0 ? 1 : 0, game.no_encounters() ? 1 : 0);
        if (load_slot >= 0) TraceSaveImage(load_slot);
        for (int k = 0; field_trace_ && k < 24; ++k) {  // the members' names (Java side text in the original)
            std::fprintf(field_trace_, "Y %d ", k);
            for (char c : MemberDisplayName(k)) std::fprintf(field_trace_, "%02x", static_cast<unsigned char>(c));
            std::fprintf(field_trace_, "\n");
        }
    }
    loaded_ = (load_slot >= 0 && LoadFrom(game, load_slot)) ||
              (game.field_x() >= 0 ? RunModeInit(game, 0x10000, map, 0, game.field_x(), game.field_y(), 1, false)
                                   : RunModeInit(game, 0x10000, map, -1, 0, 0, 0, false));
    if (!loaded_) {
        std::printf("field: load failed: %s\n", error_.c_str());
        game.PlayBgm(0);
        return;
    }
    TraceHandOver('C');
    auto_queue_.clear();
    PassReport();
    if (game.field_start_event() >= 0) auto_queue_.push_back(game.field_start_event());
    if (game.start_gil() > 0 && load_slot < 0) events_vm_.AddMoney(game.start_gil());
    if (load_slot < 0)
        for (const auto &f : game.start_flags()) {  // --flag (tests)
            events_vm_.SetFlagBit(f[0], f[1], f[2] != 0);
            if (field_trace_) std::fprintf(field_trace_, "F %d %d %d\n", f[0], f[1], f[2] != 0 ? 1 : 0);
        }
    if (load_slot < 0)
        for (const auto &v : game.start_vars()) {  // --var (tests; emu_fieldtick's Q line)
            events_vm_.SetVariable(v[0], v[1], v[2]);
            if (field_trace_) std::fprintf(field_trace_, "Q %d %d %d\n", v[0], v[1], v[2]);
        }
    if (load_slot < 0)
        for (const auto &it : game.start_items()) {
            events_vm_.AddItem(it.first, it.second);
            if (field_trace_) std::fprintf(field_trace_, "J %d %d\n", it.first, it.second);
        }
    if (load_slot < 0)
        for (int id : game.start_magic()) events_vm_.LearnMagicGlobal(id);
    // PARITY: ENHANCEMENT test switch (T154 (e)): the parties' own learnt lists
    if (const char *b = std::getenv("FFD_START_BAGS"); b && load_slot < 0) events_vm_.StartBags(b);
    if (load_slot < 0)
        for (int id : game.start_jobs()) id < 0 ? events_vm_.ForgetJob(-id) : events_vm_.LearnJob(id);
    if (load_slot < 0 && !game.start_party().empty())
        for (int slot = 0; slot < std::max<int>(EventSystem::kPartySlots, static_cast<int>(game.start_party().size())); ++slot)
            events_vm_.SetPartySlot(slot, static_cast<size_t>(slot) < game.start_party().size()
                                              ? game.start_party()[static_cast<size_t>(slot)]
                                              : -1);
    if (load_slot < 0 && !game.start_groups().empty()) {  // --party-group (tests, M189): each group's places, the last in use
        for (const std::vector<int> &row : game.start_groups()) {
            events_vm_.SetUseParty(row[0]);
            for (int slot = 0; slot < 8; ++slot) events_vm_.SetPartySlot(slot, static_cast<size_t>(slot + 1) < row.size() ? row[static_cast<size_t>(slot + 1)] : -1);
        }
        std::printf("field: party group %d in use (--party-group)\n", events_vm_.party_no());
    }
    if (load_slot < 0)
        for (const auto &hp : game.start_hp()) battle_.SetMemberWord(hp.first, 0x118, hp.second);  // --hp (tests)
    if (load_slot < 0)
        for (const auto &w : game.start_word()) battle_.SetMemberWord(w[0], w[1], w[2]);  // --member-word (tests)
    // PARITY: ENHANCEMENT test switch (Milestone 194, T122's boss fights): FFD_START_LEVEL=<1..99> -- every member of the party table at that
    // level, as the event sweep's "level" (GameClass::SetLV's byte and EXP, the stats recalculated, HP / MP full). Never set outside tests.
    if (const char *lv = std::getenv("FFD_START_LEVEL"); lv && load_slot < 0) {
        const int level = std::clamp(std::atoi(lv), 1, 99);
        for (int slot = 0; slot < 8; ++slot) {
            const int m = events_vm_.PartySlot(slot);
            if (m < 0) continue;
            battle_.Record(m)[0x114] = static_cast<uint8_t>(level - 1);
            const uint8_t *e = battle_.LevelRecords() + (level - 1) * 9 + 7;
            battle_.SetMemberWord(m, 0x38, e[0] << 24 | e[1] << 16 | e[2] << 8 | e[3]);
            battle_.RecalcStats(m);
            battle_.SetMemberWord(m, 0x118, battle_.MemberWord(m, 0x1f0));
            battle_.SetMemberWord(m, 0x11c, battle_.MemberWord(m, 0x1f4));
            std::printf("field: member %d at level %d (FFD_START_LEVEL)\n", m, level);
        }
        for (const auto &hp : game.start_hp()) battle_.SetMemberWord(hp.first, 0x118, hp.second);  // (--hp again: the level filled it)
    }
    if (load_slot < 0)
        for (const auto &r : game.start_row()) battle_.SetMemberWord(r.first, 0x134, r.second);  // --row (tests)
    if (load_slot < 0)
        for (const auto &n : game.start_name()) events_vm_.SetMemberName(n.first, n.second);  // --name (tests)
    if (load_slot < 0) {
        for (const auto &j : game.start_job()) {  // --job (tests): the job's level +0xd8 + n, then GameClass::ChangeJob
            MemberRecord(j[0])[0xd8 + static_cast<size_t>(j[1])] = static_cast<uint8_t>(j[2]);
            if (j[3] >= 0) MemberRecord(j[0])[0xc4 + static_cast<size_t>(j[1])] = static_cast<uint8_t>(j[3]);  // (the level reached)
            ScriptGameCall(fieldscript::kChangeJob, {j[0], j[1]});
        }
        for (const auto &w : game.start_word())  // (Milestone 216: --member-word's equipment +0x4e..+0x57 again -- ChangeJob above took it off)
            if (!game.start_job().empty() && w[1] >= 0x4e && w[1] < 0x58) battle_.SetMemberWord(w[0], w[1], w[2]), battle_.RecalcStats(w[0]);
        for (const auto &s : game.start_ability()) {  // --ability (tests): slot n (+0x304), then SetJobStatus
            const size_t at = 0x304 + 2 * static_cast<size_t>(s[1]);
            MemberRecord(s[0])[at] = static_cast<uint8_t>(s[2]), MemberRecord(s[0])[at + 1] = static_cast<uint8_t>(s[2] >> 8);
            battle_.RecalcStats(s[0]);
        }
    }
    if (load_slot < 0) TraceHandOver();
    // (STEP 4, Milestone 168, tests) FFD_DUNGEON_RETURN=map:x:y:dir -- GameClass+0x25348, what TELEPORT's DegeonReset stores when a dungeon
    // is entered from the world map (IsTeleportEnabled needs it; the field spell Teleport goes there); the trace hands it over as the sweep does.
    if (const char *dr = std::getenv("FFD_DUNGEON_RETURN"); dr && load_slot < 0) {
        std::array<int, 4> r{};
        if (std::sscanf(dr, "%d:%d:%d:%d", &r[0], &r[1], &r[2], &r[3]) == 4) {
            events_vm_.SetDungeonReturnForTest(r);
            if (field_trace_)
                std::fprintf(field_trace_, "D 0x25348 %08x%08x%08x%08x\n", __builtin_bswap32(static_cast<uint32_t>(r[0])),
                             __builtin_bswap32(static_cast<uint32_t>(r[1])), __builtin_bswap32(static_cast<uint32_t>(r[2])),
                             __builtin_bswap32(static_cast<uint32_t>(r[3])));
        }
    }
    if (const char *plan = std::getenv("FFD_EVT_SWEEP"); plan && !sweep_) {  // PARITY: ENHANCEMENT the event sweep (tests)
        sweep_ = std::make_unique<EventSweep>();
        if (!sweep_->Load(plan)) std::printf("event sweep: no plan in %s\n", plan);
        events_vm_.set_line_observer([this](int32_t index, int32_t id, int32_t line) {
            sweep_->Line(chapter_, index < events_vm_.VmState().map_count ? map_id_ : 10000, id, line);
        });
    }
    battle_.BindFieldParty(events_vm_.PartyTable(), &party_members_);
    battle_.BindFieldFlags([this](int t, int i) { return events_vm_.GetFlag(t, i); },
                           [this](int t, int i, bool v) { events_vm_.SetFlagBit(t, i, v); });
    battle_.BindFieldText([this](int32_t t, int32_t i) { return events_vm_.GetVariable(t, i); },
                          [this](int32_t m) { return MemberDisplayName(m); });
    if (game.field_start_battle() >= 0) {
        if (const char *plan = std::getenv("FFD_BTL_SWEEP")) {  // PARITY: ENHANCEMENT the battle sweep (tests)
            for (int id = 1; id < 0x280; ++id) events_vm_.AddItem(id, 50);
            if (form_.empty()) game.assets().obb->Read("form.bin", &form_);
            for (const auto &n : game.start_name()) events_vm_.SetMemberName(n.first, n.second);
            if (const char *probe = std::getenv("FFD_TEXT_PROBE")) battle_.sweep_probe_ = [this, &game, probe] { TextProbe(game, probe); };
            battle_.RunSweep(game, plan, form_);
            battle_.sweep_probe_ = nullptr;
            return;
        }
        // (T10, Milestone 150: FFD_BATTLE_AT=<tick> starts it at that tick instead, after the replay's own keys, e.g. the Config)
        if (const char *at = std::getenv("FFD_BATTLE_AT")) {
            test_battle_at_ = std::atoi(at);
            if (const char *c = std::strchr(at, ',')) test_battle_next_ = std::atoi(c + 1);  // (Milestone 216, T153 (b): "<tick>,<tick>": a second one)
            return;
        }
        StartTestBattle(game);
    }
}

// PARITY: ENHANCEMENT test hook (--battle): ENCOUNT with the map's background and battle BGM; FFD_BATTLE_FLAGS = its 7th value
// (work[6]: bit 0 set = the party may run, bit 1 = losing is no game over; T4's list, tools/parity/list_norun.py), default 0.
void FieldScene::StartTestBattle(GameCore &game) {
    {
        std::array<uint8_t, 22> line{};
        line[0] = static_cast<uint8_t>(kOpEncount);
        const char *bf = std::getenv("FFD_BATTLE_FLAGS");
        const int v[7] = {game.field_start_battle(), map_.battle_bg, map_.battle_bg_type, 0, map_.battle_bgm, map_.bgm,
                          bf ? std::atoi(bf) & 0xffff : 0};
        for (size_t i = 0; i < 7; ++i) {
            line[2 + 3 * i] = static_cast<uint8_t>(v[i] >> 8 & 0xff);
            line[3 + 3 * i] = static_cast<uint8_t>(v[i] & 0xff);
        }
        ScriptEncount(line.data());
        ScriptSetNextMode(0x40000, 0);
    }
}

// ---------------------------------------------------------------------------
// Collision (CheckMovePass @ 0x3b6a14) and positions

// PARITY: GLUE-ADAPTER chip attribute lookup
const fs::ChipAttribute *FieldScene::Attr(uint16_t chip) const {
    const int slot = fs::ChipImageId(chip);
    if (slot < 0 || slot > 1) return nullptr;
    return attrs_.Get(map_.chip_image[slot], fs::ChipInnerId(chip));
}

// PARITY: ENHANCEMENT FFD_PASS_REPORT route tooling
void FieldScene::PassReport() const {
    // FFD_PASS_REPORT=1 (event / route tests): flood-fill from the hero's
    // cell with CheckMovePass (4 directions, layer changes through
    // LayerOfPosition) and list every trigger event (range_in_*, select)
    // whose area the hero can reach or stand next to, and every one it
    // cannot: a story route cut off by collision shows up here.
    static const bool on = [] {
        const char *e = std::getenv("FFD_PASS_REPORT");
        return e && *e && *e != '0';
    }();
    if (!on || charas_.empty()) return;
    const Chara &h = const_cast<FieldScene *>(this)->hero();
    const int w = map_.width, ht = map_.height;
    const int layers = static_cast<int>(std::max<size_t>(1, map_.layers.size()));
    std::vector<uint8_t> seen(static_cast<size_t>(w * ht * layers), 0);
    std::vector<std::array<int, 3>> q;
    const auto idx = [&](int l, int x, int y) { return (static_cast<size_t>(l) * static_cast<size_t>(ht) + static_cast<size_t>(y)) * static_cast<size_t>(w) + static_cast<size_t>(x); };
    if (h.cx < 0 || h.cy < 0 || h.cx >= w || h.cy >= ht || h.layer < 0 || h.layer >= layers) return;
    seen[idx(h.layer, h.cx, h.cy)] = 1;
    q.push_back({h.layer, h.cx, h.cy});
    static constexpr int kD[4][2] = {{0, -1}, {0, 1}, {-1, 0}, {1, 0}};
    for (size_t i = 0; i < q.size(); ++i) {
        const auto [l, x, y] = q[i];
        for (const auto &d : kD) {
            if (CheckMovePass(l, x, y, d[0], d[1]) != kMovePass) continue;
            int nx = x + d[0], ny = y + d[1];
            if (nx < 0) nx += w;
            if (ny < 0) ny += ht;
            nx %= w;
            ny %= ht;
            const int nl = std::clamp(LayerOfPosition(l, nx, ny), 0, layers - 1);
            if (seen[idx(nl, nx, ny)]) continue;
            seen[idx(nl, nx, ny)] = 1;
            q.push_back({nl, nx, ny});
        }
    }
    const auto reach = [&](int x, int y) {
        for (int l = 0; l < layers; ++l)
            if (x >= 0 && y >= 0 && x < w && y < ht && seen[idx(l, x, y)]) return true;
        return false;
    };
    std::printf("pass: map %d from (%d,%d) layer %d: %zu cells reachable\n", map_id_, h.cx, h.cy, h.layer, q.size());
    for (const fs::EventData &e : events_) {
        const int b = e.boot();
        if (b == 0 || b == 4 || b == 5) continue;  // call_only, auto, parallel: no place to reach
        if (!events_vm_.CheckAppear(e)) continue;
        bool ok = false;
        for (int yy = e.y() - 1; yy <= e.y() + std::max(1, e.h()) && !ok; ++yy)
            for (int xx = e.x() - 1; xx <= e.x() + std::max(1, e.w()) && !ok; ++xx) ok = reach(xx, yy);
        std::printf("pass:   event %d at (%d,%d) %dx%d %s: %s\n", e.id(), e.x(), e.y(), e.w(), e.h(),
                    fs::BootConditionName(b), ok ? "reachable" : "UNREACHABLE");
    }
}

// PARITY: GLUE-ADAPTER lookup
Chara *FieldScene::FindChara(int id) {
    for (Chara &c : charas_)
        if (c.id == id) return &c;
    return nullptr;
}

// PARITY: GLUE-ADAPTER lookup
const Chara *FieldScene::FindChara(int id) const {
    for (const Chara &c : charas_)
        if (c.id == id) return &c;
    return nullptr;
}

// PARITY: GLUE-ADAPTER the port's chara presentation list in the order of the verified setup (InitCharaRecords: InitChara
// @ 0x3af570 / InitPlayer @ 0x3b65c0 / InitEventDataOfChara @ 0x3bc1d0, game/field_charinit.cpp): the hero, then one
// entry per chara event with its image; SyncCharas fills the rest from the records.
void FieldScene::BuildCharas() {
    Chara h = charas_.empty() ? Chara{} : charas_.front();
    h.id = kPlayerCharaId;
    h.player = true;
    charas_.assign(1, h);
    for (const fs::EventData &e : events_) {
        if (!e.is_chara()) continue;
        Chara c;
        c.id = e.id();
        c.image = e.chara_image();
        c.palette = e.chara_palette();
        charas_.push_back(c);
    }
}

// PARITY: GLUE-ADAPTER FieldClass::DrawChara's record words as the port's presentation list: position +0x54 / +0x58 (the
// cell centre, so - 16 for the top-left), height +0x14, offsets +0x34 / +0x38, anime dir +0x60, anime id +0x1c,
// flags 0xc00 shown / 0x40 hit, the walk / jump / fly actions as moving. `snap` drops the tick interpolation
// (map load). The logs the replays watch are rebuilt from the record transitions: "chara: N done" when state 4
// (event) ends, "field: hero at" when the player's walk ends, "action pose" when an action-pose action starts.
void FieldScene::SyncCharas() {
    namespace fc = game::fieldchr;
    const bool have = chr_.fconst != nullptr;
    // FFD_INTERP_CANARY=2: the old per-sync prev update (the check must find the broken tick chain)
    static const bool sync_canary = [] { const char *e = std::getenv("FFD_INTERP_CANARY"); return e && *e == '2'; }();
    const bool first = sync_canary || sync_tick_ != anim_time_;
    sync_tick_ = anim_time_;
    for (Chara &c : charas_) {
        c.rec = !have ? -1 : c.player ? chr_.player : fc::GetCharaOfEventID(chr_, c.id);
        if (c.rec < 0) {
            c.visible = c.drawn = false;
            continue;
        }
        const fc::Chara &r = chr_.c[static_cast<size_t>(c.rec)];
        const int px = r.at(0x54) - kCellPx / 2, py = r.at(0x58) - kCellPx / 2;
        // B6 (Milestone 99): the render interpolation runs from the last tick's drawn state, so only the tick's
        // first sync moves it to prev (SceneMain syncs after MoveMainProcess's MoveChara and again after
        // MovePlayer: a second update would collapse the walk step into one jump per tick).
        if (first) {
            c.prev_px = c.px, c.prev_py = c.py;
            c.prev_hop = c.hop, c.prev_ox = c.ox, c.prev_oy = c.oy;
        }
        c.px = px;
        c.py = py;
        // A wrap / warp does not slide. (T118, Milestone 203: a whole cell in one tick is a warp too -- no walk or ride moves 32 px in
        // one tick --, and a chara that was not drawn comes in where it stands: shown after a SET_POS one cell away, it slid from its
        // hidden place for a tick.)
        const int f0 = r.at(fc::kFlags);
        const bool coming = (f0 & 0xc00) == 0xc00 && !c.drawn;
        if (coming || std::abs(c.px - c.prev_px) >= kCellPx) c.prev_px = c.px;
        if (coming || std::abs(c.py - c.prev_py) >= kCellPx) c.prev_py = c.py;
        c.layer = r.at(fc::kLayer);
        c.cx = r.at(fc::kCx);
        c.cy = r.at(fc::kCy);
        const int f = r.at(fc::kFlags);
        c.visible = c.drawn = (f & 0xc00) == 0xc00;
        c.hit = (f & 0x40) != 0;
        const Dir d = static_cast<Dir>(r.at(fc::kAnimDir) & 3);
        const int action = r.at(fc::kAction);
        const bool moving = action == 2 || action == 4 || action == 8;
        c.dir = d;
        c.moving = moving;
        // (a jump or offset change over one cell is a cut, not a slide: B6's interpolation keeps it)
        c.hop = r.at(0x14);
        c.ox = r.at(0x34);
        c.oy = r.at(0x38);
        if (coming || std::abs(c.hop - c.prev_hop) > kCellPx) c.prev_hop = c.hop;
        if (coming || std::abs(c.ox - c.prev_ox) > kCellPx) c.prev_ox = c.ox;
        if (coming || std::abs(c.oy - c.prev_oy) > kCellPx) c.prev_oy = c.oy;
        c.anim_id = r.at(0x1c);
        // The image info the record's +0x04 names (LoadCharaImage: the event's image, or EVENT_ANIME_CHANGE's).
        // The player's comes from SetControlMember (the controlled member's look); HeroImage when it has none.
        const int32_t ii = r.at(0x04);
        if (ii >= 0 && ii < fc::kCharaMax && chr_.img[static_cast<size_t>(ii)].image != -1) {
            c.image = chr_.img[static_cast<size_t>(ii)].image;
            c.palette = chr_.img[static_cast<size_t>(ii)].palette;
        } else if (c.player) {
            c.image = HeroImage();
            c.palette = 0;
        }
    }
}

// PARITY: GLUE-ADAPTER a test of the hero's record (logs)
bool FieldScene::HeroMoving() const {
    namespace fc = game::fieldchr;
    if (!chr_.fconst) return false;
    const fc::Chara &r = chr_.c[static_cast<size_t>(chr_.player)];
    return r.at(fc::kAction) == 2 && r.at(fc::kW44) < r.at(fc::kW68);
}

// PARITY: GLUE-ADAPTER a test of the hero's record (logs)
bool FieldScene::HeroBusy() const {
    namespace fc = game::fieldchr;
    return chr_.fconst && chr_.c[static_cast<size_t>(chr_.player)].at(fc::kState) == 4;
}

// PARITY: GLUE-ADAPTER the live host of the verified trigger queue (game/field_trigger.cpp): the pad as GameClass::KeyTrigger
// / KeyState (no touch input), GameClass+0x19fe0 = the chapter, the port's chara command lists as the
// CHARA_ACTION_WAIT scan. Only AddTrigger / MoveWait (kinds 1, 8, 9) reach it live; the palette / BGM / select /
// key-input waits are not routed through MoveWait yet.
struct FieldScene::TrigHost : game::fieldtrig::Host {
    FieldScene &f;
    explicit TrigHost(FieldScene &scene) : f(scene) {}
    void Overflow(const char *name, int32_t param) override {
        std::printf("AddTrigger() overflow type=%s param=%d\n", name, param);
    }
    bool KeyTrigger(int32_t mask) override { return (f.KeyWord(1) & mask) != 0; }
    bool KeyState(int32_t mask) override { return (f.KeyWord(0) & mask) != 0; }
    bool TouchPress() override { return false; }
    int32_t Scenario() override { return f.events_vm_.chapter(); }
    bool IsPaletteChange(int32_t id) override { return (f.ScriptGameCall(fieldscript::kPalIsChange, {id}) & 1) != 0; }
    bool IsPlayBGM() override { return f.AskPlayBgm(); }
    bool CharaActionRunning(int32_t owner) override { return f.CharaActionBusy(owner); }
    // SetDivergeParam's lines (FieldClass+0x3ac + 8 i): where a choice's row goes on
    int32_t SelectValue(int32_t i) override {
        return i >= 0 && static_cast<size_t>(i) < f.msg_.diverge.size() ? f.msg_.diverge[static_cast<size_t>(i)][1] : 0;
    }
    void SetVariable(int32_t type, int32_t index, int32_t v) override { f.events_vm_.SetVariable(type, index, v); }
    // T89 (Milestone 179): IsMovePlayerActiveOfTrigger's first test, the VERIFIED IsMovePlayerActive @ 0x3d0444 on the live records (the
    // host's default answered false, so DrawMoveTriggerDamage never drew the poison / damage floor's green flash). FFD_T89_CANARY=off: the old false.
    bool IsMovePlayerActive() override;
};

// PARITY: GLUE-ADAPTER adapter to the verified fieldtrig::AddTrigger @ 0x3b4234
void FieldScene::AddTrigger(int32_t kind, int32_t param) {
    TrigHost h(*this);
    game::fieldtrig::AddTrigger(h, trig_, kind, param);
}

// PARITY: GLUE-ADAPTER the verified shake / fade code's outside calls (game/field_fx.cpp, Milestone 103): the
// verified AddTrigger, GameClass::Rand, GetCharaOfEventID's slot word.
struct FieldScene::FxHost final : game::fieldfx::Host {
    FieldScene &f;
    explicit FxHost(FieldScene &s) : f(s) {}
    void AddTrigger(int32_t kind, int32_t param) override { f.AddTrigger(kind, param); }
    int32_t Rand(int32_t n) override { return game::GameRand(n); }
    bool CharaSlotOfEventID(int32_t id, int32_t *slot) override {
        const int32_t k = f.CharaRecordOfEventID(id);
        if (k < 0) return false;
        *slot = f.chr_.c[static_cast<size_t>(k)].at(0x50);
        return true;
    }
};

// The host of the verified scroll / view code (game/field_scroll.cpp, Milestone 100).
// PARITY: GLUE-ADAPTER the VERIFIED scroll / view code's outside calls on the live words
struct FieldScene::ScrollHost : game::fieldscr::Host {
    FieldScene &f;
    FieldScene::TrigHost th;
    game::fieldscr::MapDataList maps;
    explicit ScrollHost(FieldScene &scene) : f(scene), th(scene) {}
    game::fieldtrig::Host &TrigHost() override { return th; }
    game::fieldtrig::State &Triggers() override { return f.trig_; }
    // PARITY: GLUE-ADAPTER GameClass+0x25348: the TELEPORT opcode's DegeonReset map (the event VM keeps it)
    int32_t DungeonMap() override { return f.events_vm_.dungeon_return()[0]; }
    // PARITY: GLUE-ADAPTER GameClass+0x1a15c: config "Display minimap" (the port's settings)
    int32_t MiniMapConfig() override { return f.game_ && f.game_->assets().settings.minimap ? 1 : 0; }
    // PARITY: GLUE-ADAPTER GameClass+0x7bff4: the scenario's map headers (LoadMapHeader, VERIFIED) as the map index's
    // maps, one group per pack
    const game::fieldscr::MapDataList &MapData() override {
        maps.groups.clear();
        for (const fs::MapPackEntry &e : f.index_.entries()) {
            if (static_cast<size_t>(e.pack) >= maps.groups.size()) maps.groups.resize(static_cast<size_t>(e.pack) + 1);
            maps.groups[static_cast<size_t>(e.pack)].push_back(e.map_id);
        }
        return maps;
    }
    // LoadMiniMap / ReleaseMiniMap: PARITY: GLUE-ADAPTER justified no-op -- fieldscr::UpdateViewMode is not called live: SceneMain
    // (field_mode.cpp) inlines it and loads the mini map through ModeHost.
};

// PARITY: GLUE-ADAPTER the scroll state's view words are the field mode state's (+0xaf0 / +0xaf4, +0xfa00 / +0xfa14)
void FieldScene::BindScroll() {
    scr_.view = &mode_.af0;
    scr_.next_view = &mode_.af4;
    scr_.obl = &mode_.f8ac[(0xfa00 - 0xf8ac) / 4];
    scr_.zoom = &mode_.f8ac[(0xfa14 - 0xf8ac) / 4];
    scr_draw_.view = scr_.view, scr_draw_.next_view = scr_.next_view, scr_draw_.obl = scr_.obl, scr_draw_.zoom = scr_.zoom;
}

namespace {
// PARITY: ENHANCEMENT test switch (M204, THE CAMERA's canaries)
bool CameraCanary(const char *kind) {
    const char *c = std::getenv("FFD_CAMERA_CANARY");
    return c && std::strcmp(c, kind) == 0;
}
}  // namespace

// PARITY: GLUE-ADAPTER FieldClass+0xc / +0x10 for the verified scroll steps: Initialize's constant 640 x 384 (FFD_CAMERA_CANARY=logic: the
// virtual view, as before M204)
void FieldScene::LogicView() {
    static const bool canary = CameraCanary("logic");
    scr_.screen_w = canary && game_ ? static_cast<float>(game_->view().vw) : 640.f;
    scr_.screen_h = canary && game_ ? static_cast<float>(game_->view().vh) : 384.f;
}

// PARITY: GLUE-ADAPTER LoadMap @ 0x3b1e10's InitScroll (after InitPlayer) on the port's load: the field view FieldClass+0xc / +0x10
// is the original's constant 640 x 384 (M204, THE CAMERA; the renderer's widened copy: SyncDrawScroll)
void FieldScene::InitScrollLive() {
    LogicView();  // (THE CAMERA, M204: the original's constant field view)
    game::fieldscr::InitScroll(chr_, scr_);
    SyncDrawScroll(DrawScroll::kInit);
}

// PARITY: ENHANCEMENT (Milestone 204, THE CAMERA; widescreen, presentation only) the renderer's copy of the verified scroll records,
// widened to the port's virtual view: kMove after MoveScroll (the previous drawn scroll becomes +0x08 / +0x20 as MoveScroll does), kInit
// after InitScroll (+0x20 = +0x28), kRaw after InitScrollInfo (the zeroed records as they are), kKeep after a script's MAP_SCROLL (only
// the speed words change: the camera words stay). At a 640 x 384 view the copy equals the logic's word for word.
// FFD_CAMERA_CANARY=draw: the copy left at 640 x 384 (block t204cam: the player drawn off the wide view's centre); =logic: the
// logic's records widened as before M204 (block t204cam: emu_fieldtick's camera mismatches).
void FieldScene::SyncDrawScroll(DrawScroll step) {
    namespace fs = game::fieldscr;
    static const bool canary = CameraCanary("draw");
    fs::State &d = scr_draw_;
    d.view = scr_.view, d.next_view = scr_.next_view, d.obl = scr_.obl, d.zoom = scr_.zoom;
    d.fl0 = scr_.fl0, d.shake_x = scr_.shake_x, d.shake_y = scr_.shake_y, d.allocated = scr_.allocated;
    d.screen_w = game_ && !canary ? static_cast<float>(game_->view().vw) : 640.f;
    d.screen_h = game_ && !canary ? static_cast<float>(game_->view().vh) : 384.f;
    std::vector<fs::Rec> prev = std::move(d.rec);
    d.rec = scr_.rec;
    if (step == DrawScroll::kRaw) return;
    for (size_t i = 0; i < d.rec.size(); ++i) {
        fs::Rec &r = d.rec[i];
        const bool have = i < prev.size();
        if (step == DrawScroll::kKeep) {
            if (have) {
                const fs::Rec &p = prev[i];
                r.pos_x = p.pos_x, r.pos_y = p.pos_y, r.old_pos_x = p.old_pos_x, r.old_pos_y = p.old_pos_y;
                r.old_x = p.old_x, r.old_y = p.old_y, r.cur_x = p.cur_x, r.cur_y = p.cur_y;
            }
            continue;
        }
        const int32_t l = static_cast<int32_t>(i);
        if (step == DrawScroll::kMove && have) {
            r.old_pos_x = prev[i].pos_x, r.old_pos_y = prev[i].pos_y;
            r.old_x = prev[i].cur_x, r.old_y = prev[i].cur_y;
        }
        r.pos_x = fs::GetScrollPosX(chr_, d, l), r.pos_y = fs::GetScrollPosY(chr_, d, l);
        r.cur_x = fs::GetCurrentScrollX(chr_, d, l), r.cur_y = fs::GetCurrentScrollY(chr_, d, l);
        if (step == DrawScroll::kInit || !have) r.old_x = r.cur_x, r.old_y = r.cur_y;
    }
}

// PARITY: GLUE-ADAPTER adapter to the verified MoveScript MAP_SCROLL / VIEW_MODE_CHANGE / OBLIQUE / MAP_ZOOM
// (fieldscr::MoveScriptScroll @ 0x3d38dc / 0x3d3dd4 / 0x3d3dfc / 0x3d4694)
void FieldScene::ScriptScroll(const uint8_t *line, int32_t *result) {
    game::fieldscr::MoveScriptScroll(field_const_.raw.data(), scr_, line, result);
    SyncDrawScroll(DrawScroll::kKeep);
}

// PARITY: GLUE-ADAPTER adapter to the verified fieldtrig::MoveWait @ 0x3c210c
bool FieldScene::MoveWait(game::fieldtrig::Wait &w, game::fieldtrig::Registry &reg) {
    TrigHost h(*this);
    return game::fieldtrig::MoveWait(h, trig_, w, reg);
}

// PARITY: GLUE-ADAPTER the words of chara record k the event VM reads (CheckRangeEvent, GetEventActiveState: +0x44 / +0x68
// the walk's counter and length, Milestone 109)
game::fieldev::Chara FieldScene::RangeChara(int k) const {
    namespace fc = game::fieldchr;
    game::fieldev::Chara p;
    if (!chr_.fconst || k < 0 || k >= fc::kCharaMax) return p;
    const fc::Chara &r = chr_.c[static_cast<size_t>(k)];
    p.id = r.at(fc::kId);
    p.layer = r.at(fc::kLayer);
    p.cx = r.at(fc::kCx);
    p.cy = r.at(fc::kCy);
    p.w44 = r.at(fc::kW44);
    p.w50 = r.at(0x50);
    p.w68 = r.at(0x68);
    return p;
}
// PARITY: GLUE-ADAPTER the player's record
game::fieldev::Chara FieldScene::RangePlayer() const {
    game::fieldev::Chara p = RangeChara(chr_.player);
    p.id = kPlayerCharaId;
    return p;
}

// PARITY: GLUE-ADAPTER GameClass::KeyTrigger(0x100020) from the pad
bool FieldScene::ConfirmTrigger() const { return game_ && game_->input().Pressed(Key::Confirm); }

// PARITY: GLUE-ADAPTER the live host of the verified chara lookups / producers (game/field_chara.cpp) and the chara action
// core (game/field_charact.cpp): the port's chip attribute records, the map events, the trigger queue, GameRand;
// GetAfterPosition and the command hooks run the verified functions on `view` (chr_). MtxAnmCtrl::Exec is
// presentation (no-op); there is no slide pad on PC (CalcDir 0: the d-pad bits drive MoveCharaControl).
struct FieldScene::CharaHost : game::fieldchr::PlayerHost {
    FieldScene &f;
    game::fieldchr::State *view = nullptr;
    CharaHost(FieldScene &scene, game::fieldchr::State &v) : f(scene), view(&v) {}
    game::fieldchr::Attr ChipAttr(uint16_t chip) override {
        const fs::ChipAttribute *at = f.Attr(chip);
        return at ? game::fieldchr::Attr{at->pass, static_cast<int32_t>(at->flags)} : game::fieldchr::Attr{};
    }
    int32_t MapEventCount() override { return static_cast<int32_t>(f.events_.size()); }
    const uint8_t *MapEventData(int32_t i) override { return f.events_[static_cast<size_t>(i)].hdr.data(); }
    bool CheckEventAppear(const uint8_t *data) override {
        for (const fs::EventData &e : f.events_)
            if (e.hdr.data() == data) return f.events_vm_.CheckAppear(e);
        return false;
    }
    game::fieldtrig::State &Triggers() override { return f.trig_; }
    void Sprintf(const char *fmt, int32_t param, const char *name) override {
        std::printf(fmt, name, param);
        std::printf("\n");
    }
    int32_t Rand(int32_t n) override { return game::GameRand(n); }
    // PARITY: GLUE-ADAPTER MtxAnmCtrl::Exec (VERIFIED mtx::AnmExec) on the chara's animator image
    void AnimeExec(int32_t slot) override {
        if (slot < 0 || slot >= game::fieldchr::kCharaMax) return;
        uint8_t *a = view->anim[static_cast<size_t>(slot)].b.data();
        mtx::AnmExec(a);
        // PARITY: ENHANCEMENT T3 (Milestone 146): a cell walked at the dash's speed steps the player's walk animation by the same factor
        // (walk ticks / dash ticks a cell), so the feet keep step; the original's step is the line above, unchanged.
        if (const float k = f.DashAnimeScale(slot); k != 1.f && a[0x1a]) {
            float fr = 0.f, sp = 0.f;
            std::memcpy(&fr, a + 0x88, 4);
            std::memcpy(&sp, a + 0x94, 4);
            fr += sp * (k - 1.f);
            std::memcpy(a + 0x88, &fr, 4);
        }
        ++f.anime_execs_;
        // PARITY: ENHANCEMENT test canary (Milestone 95): FFD_ANM_STEP_CANARY=1 steps the chara animators twice a tick;
        // emu_ticks.py --field must reject it.
        static const bool canary = std::getenv("FFD_ANM_STEP_CANARY") != nullptr;
        if (canary) mtx::AnmExec(a);
        if (f.anm_trace_) {  // PARITY: ENHANCEMENT test trace (observer)
            uint32_t id = 0, t = 0, sp = 0;
            std::memcpy(&id, a + 0x84, 4);
            std::memcpy(&t, a + 0x88, 4);
            std::memcpy(&sp, a + 0x94, 4);
            std::fprintf(f.anm_trace_, "A %llu %d %d %d %08x %08x %d\n",
                         static_cast<unsigned long long>(f.game_ ? f.game_->ticks() : 0), slot,
                         f.anm_off_[static_cast<size_t>(slot)], static_cast<int32_t>(id), t, sp, a[0x1a]);
        }
    }
    game::fieldchr::State &St() override { return *view; }
    // The M74 tick calls (MoveChara runs live from Milestone 77).
    bool CheckEventActive(int32_t id) override { return f.events_vm_.EventActive(f, id); }
    bool CheckSyncEventActive() override { return f.events_vm_.Running(); }
    int32_t PadCalcDir(float *len) override {  // no slide pad on PC (touch input is not a pad)
        *len = 0.f;
        return 0;
    }
    int32_t PadCalcSubDir() override { return 0; }
    // The verified GetResultCommonEvent @ 0x3d203c (game/field_eventvm.cpp) on the port's event VM.
    bool peek = false;  // (the answer only: the VM and variables put back; FieldScene::OpenMenu's Save)
    int32_t GetResultCommonEvent(int32_t id) override {
        return peek ? f.events_vm_.PeekCommonEvent(f, id) : f.events_vm_.ResultCommonEvent(f, id);
    }
    // EventIDToIndex @ 0x3cf778 over [FieldClass+0xf3e0] (map events, then the chapter's common events).
    int32_t EventIDToIndex(int32_t id) override {
        for (size_t i = 0; i < f.events_.size(); ++i)
            if (f.events_[i].id() == id) return static_cast<int32_t>(i);
        for (size_t i = 0; i < f.common_.size(); ++i)
            if (f.common_[i].id() == id) return static_cast<int32_t>(f.events_.size() + i);
        return -1;
    }
    // The verified LoadCharaImage(int*, int, int) @ 0x3bc3dc (game/field_charanim.cpp) on the image infos.
    void LoadCharaImage(int32_t k, int32_t image, int32_t palette) override {
        game::fieldchr::LoadCharaImage(*this, *view, k, image, palette);
    }
    void SprintfId(const char *fmt, int32_t id) override {
        std::printf(fmt, id);
        std::printf("\n");
    }
    // FieldClass+0xe9ac + 4 * i: the event VM's work variables (type 2).
    int32_t WorkVariable(int32_t i) override { return f.events_vm_.GetVariable(2, i); }
    // Milestone 78: the anime / image helpers' engine calls. field_anm.dat's block table is [GameClass+0x4de70].
    // Milestone 92: the animators are the whole MtxAnmCtrl images (chr_.anim) run by the verified mtx ports in
    // FieldScene::AnmMem's address space; the textures are records there (+4 loaded) naming the fldchr sheet the
    // renderer draws.
    int32_t AnimeDataWord(int32_t i) override {
        uint32_t v = 0;
        if (i >= 0 && static_cast<size_t>(i) * 4 + 4 <= f.anm_file_.size())
            std::memcpy(&v, f.anm_file_.data() + static_cast<size_t>(i) * 4, 4);
        return static_cast<int32_t>(v);
    }
    // PARITY: GLUE-ADAPTER MtxAnmCtrl::SetAnimeData(char *, int) (VERIFIED mtx::AnmSetAnimeData) on field_anm.dat
    void SetAnimeData(int32_t slot, int32_t offset) override {
        if (slot < 0 || slot >= game::fieldchr::kCharaMax) return;
        mtx::AnmSetAnimeData(f.anm_mem_, view->anim[static_cast<size_t>(slot)].b.data(), AnmMem::kFile, offset);
        f.anm_off_[static_cast<size_t>(slot)] = offset;
    }
    int32_t GetTexture(int32_t slot) override { return slot; }  // the texture record's handle (AnmMem::kTex + slot)
    // PARITY: GLUE-ADAPTER MtxAnmCtrl::SetImageList (VERIFIED mtx::AnmSetImageList) with GetTexture(slot)'s record
    void SetImageList(int32_t slot, int32_t i, int32_t tex) override {
        if (slot < 0 || slot >= game::fieldchr::kCharaMax || tex < 0 || tex >= AnmMem::kTexSlots) return;
        mtx::AnmSetImageList(f.anm_mem_, view->anim[static_cast<size_t>(slot)].b.data(), i,
                             AnmMem::kTex + AnmMem::kTexRec * static_cast<uint64_t>(tex));
    }
    // PARITY: GLUE-ADAPTER PaletteCtrlClass::DisposeImage(slot): the texture record unloaded
    void DisposeImage(int32_t slot) override {
        if (slot < 0 || slot >= AnmMem::kTexSlots) return;
        std::memset(f.anm_mem_.tex.data() + AnmMem::kTexRec * static_cast<size_t>(slot), 0, AnmMem::kTexRec);
        f.anm_mem_.tex_image[static_cast<size_t>(slot)] = {-1, 0};
        f.pal_.Dispose(slot);
    }
    // PARITY: GLUE-ADAPTER LoadCharaImage(int, int, int): texture slot 0x2c + index loaded with fldchr<image>_<pal>
    void LoadCharaTexture(int32_t index, int32_t image, int32_t palette) override {
        const int32_t slot = index + 0x2c;
        if (slot < 0 || slot >= AnmMem::kTexSlots) return;
        const int32_t one = 1;
        std::memcpy(f.anm_mem_.tex.data() + AnmMem::kTexRec * static_cast<size_t>(slot) + 4, &one, 4);
        f.anm_mem_.tex_image[static_cast<size_t>(slot)] = {image, palette};
        // (image 0 has no sheet: the slot stays without a texture)
        if (f.game_->assets().obb->Find(CharaFile(f.game_->assets(), image, palette))) f.pal_.Loaded(slot);
        else f.pal_.Dispose(slot);
    }
    void SprintfN(const char *, const int32_t *, int32_t) override {}  // the image info debug logs (quiet)
    // MEMBER_STATUS +0xb6 / +0xb8 / +0xb9 (Milestone 116: the record's own bytes; the palette was always 0 and the block 1)
    game::fieldchr::MemberLook MemberLookAt(int32_t member) override { return f.MemberLook(member); }
    game::fieldchr::MemberLook PartyMemberLook(int32_t slot) override {
        return MemberLookAt(game::party::GetPartyMemberData(f.events_vm_.PartyTable(), slot));
    }
    int32_t ControlMemberPos() override { return f.ControlMemberPos(); }
    // Milestone 79: the player tick's GameClass / FieldClass words (game/field_player.cpp).
    int32_t PartyMember(int32_t slot) override {
        return game::party::GetPartyMemberData(f.events_vm_.PartyTable(), slot);
    }
    // MEMBER_STATUS +0x118 HP / +0x120 condition / +0x1f0 max HP: the records.
    int32_t MemberWord(int32_t m, int32_t off) override { return f.battle_.MemberWord(m, static_cast<size_t>(off)); }
    void SetMemberWord(int32_t m, int32_t off, int32_t v) override {
        f.battle_.SetMemberWord(m, static_cast<size_t>(off), v);
    }
    bool HasAnimeData() override { return !f.anm_file_.empty(); }
    void ReserveSE(int32_t id) override {
        if (f.game_) f.game_->PlaySe(id);
    }
    void ReserveSE2(int32_t id) override {
        if (f.game_) f.game_->PlaySe2(id);
    }
    // PARITY-TODO(FieldClass::FieldSceneDraw @ 0x3b0324: the damage flash GameClass+0x169c8 draws)
    void SetDamageFlash() override { std::printf("field: damage flash\n"); }
    // FieldClass+0xe7ac + 4 i (unchecked): the flag / variable region (game/field_var.h).
    int32_t GlobalVariable(int32_t i) override {
        return f.events_vm_.vars().Word(game::fieldvar::kVar0 + 4 * static_cast<int64_t>(i));
    }
    // GameClass+0x3447c: -1 after boot (tools/parity/emu_core.py boot()), MENU_FLAGS_CONTROL's bits.
    int32_t MenuChangeWord() override { return static_cast<int32_t>(f.events_vm_.MenuFlags()); }
    const game::fieldev::State &Events() override { return f.events_vm_.VmState(); }
    void SprintfStr(const char *fmt, const char *s1, const char *s2) override {
        std::printf(fmt, s1, s2);
        std::printf("\n");
    }
};

// PARITY: GLUE-ADAPTER the verified IsMovePlayerActive for the trigger queue's IsMovePlayerActiveOfTrigger (T89)
bool FieldScene::TrigHost::IsMovePlayerActive() {
    static const bool canary = [] { const char *e = std::getenv("FFD_T89_CANARY"); return e && !std::strcmp(e, "off"); }();
    if (canary || !f.chr_.fconst) return false;
    CharaHost h(f, f.chr_);
    return game::fieldchr::IsMovePlayerActive(h, f.chr_);
}

// PARITY: GLUE-ADAPTER adapter to the verified fieldchr::MoveScriptChara (MoveScript's chara opcode handlers, game/
// field_charscript.cpp) on the chara records chr_. CHARA_ACTION logs the list it starts (the replays watch it).
void FieldScene::ScriptCharaRecords(const uint8_t *line, int32_t event_id, int32_t *params, int32_t *result) {
    namespace fc = game::fieldchr;
    if (!chr_.fconst) return;
    SetCharaMap();
    CharaHost h(*this, chr_);
    if (line[0] == fc::kOpCharaAction) {
        const int32_t id = (line[3] & 4) ? h.WorkVariable(line[1]) : line[1];
        const int32_t k = fc::GetCharaOfEventID(chr_, id);
        if (k >= 0)
            std::printf("chara: %d starts %d commands at (%d,%d) (event %d) tick %llu\n", id, line[4],
                        chr_.c[static_cast<size_t>(k)].at(fc::kCx), chr_.c[static_cast<size_t>(k)].at(fc::kCy),
                        event_id, static_cast<unsigned long long>(game_ ? game_->ticks() : 0));
    }
    // PARITY: ENHANCEMENT (Milestone 178, T85) the walk speed after a vehicle (game/original_fixes.h; config.ini ride_speed_fix)
    const bool keep = game_ && game_->assets().settings.ride_speed_fix;
    if (keep) walk_keep_.Before(chr_, line);
    fc::MoveScriptChara(h, chr_, line, event_id, params, result);
    if (keep) walk_keep_.After(chr_, line);
    for (size_t i = 0; i < chr_layers_.size() && i < map_.layers.size(); ++i) {
        map_.layers[i].param8 = chr_layers_[i].rate_x;
        map_.layers[i].param12 = chr_layers_[i].rate_y;
    }
    if (line[0] == fc::kOpMapWrite || line[0] == fc::kOpMapFlags)
    {
        if (line[0] == fc::kOpMapWrite)
            std::printf("event: MAP_WRITE %dx%d layer %d at (%d,%d) = %d (event %d) tick %llu\n", line[1], line[2],
                        params[0], params[1], params[2], params[3], event_id,
                        static_cast<unsigned long long>(game_ ? game_->ticks() : 0));
        else
            std::printf("event: MAP_FLAGS_CHANGE -> flags 0x%x dc2c %d dc30..35 %d %d %d %d %d %d (event %d)\n",
                        chr_.dc28, chr_.dc2c, chr_.dc30, chr_.dc31, chr_.dc32, chr_.dc33, chr_.dc34, chr_.dc35,
                        event_id);
    }
}

// PARITY: GLUE-ADAPTER adapter to the verified fieldchr::GetCharaOfEventID @ 0x3b6880 (UpdateEventAppear's lookup)
int32_t FieldScene::CharaRecordOfEventID(int32_t id) const {
    return chr_.fconst ? game::fieldchr::GetCharaOfEventID(chr_, id) : -1;
}

// PARITY: GLUE-ADAPTER adapter to the verified fieldchr::IsCharaFlags @ 0x3b6870. A NULL chara (no record: the original
// reads the ELF header at address 0 + 0x48) answers false.
bool FieldScene::CharaRecordFlags(int32_t k, int32_t mask) const {
    if (k < 0 || k >= game::fieldchr::kCharaMax) return false;
    return game::fieldchr::IsCharaFlags(chr_.c[static_cast<size_t>(k)], mask);
}

// PARITY: GLUE-ADAPTER adapter to the verified fieldchr::SetCharaAppear @ 0x3b7034 / SetCharaHide @ 0x3b70c4
void FieldScene::CharaRecordAppear(int32_t k, bool appear) {
    if (k < 0 || k >= game::fieldchr::kCharaMax || !chr_.fconst) return;
    CharaHost h(*this, chr_);
    if (appear) game::fieldchr::SetCharaAppear(h, chr_, k);
    else game::fieldchr::SetCharaHide(h, chr_, k);
}

// PARITY: GLUE-ADAPTER adapter to the verified fieldchr::IsEventActorActionActive @ 0x3c1ff4 (CHARA_ACTION_WAIT)
bool FieldScene::CharaActionBusy(int owner) const {
    return chr_.fconst && game::fieldchr::IsEventActorActionActive(chr_, owner);
}

// PARITY: GLUE-ADAPTER FieldClass's map block words (+0xdc18 width, +0xdc1c height, +0xdc38 layer count, +0xdc40 the layer
// records) from the port's map
void FieldScene::SetCharaMap() {
    namespace fc = game::fieldchr;
    chr_layers_.assign(map_.layers.size(), {});
    for (size_t i = 0; i < map_.layers.size(); ++i) {
        fs::MapLayer &l = map_.layers[i];
        fc::Layer &o = chr_layers_[i];
        o.rate_x = l.param8;  // +0x08 / +0x0c (MAP_FLAGS_CHANGE writes them back: ScriptCharaRecords)
        o.rate_y = l.param12;
        o.has_chips = l.has_chips && !l.chips.empty();
        o.has_attr = l.has_attr_b && !l.attr_b.empty();
        o.loop_x = l.loop_x;
        o.loop_y = l.loop_y;
        o.chips = l.chips.data();
        o.attr = l.attr_b.data();
    }
    chr_.map.width = map_.width;
    chr_.map.height = map_.height;
    chr_.map.layer_count = static_cast<int32_t>(chr_layers_.size());
    chr_.map.layers = chr_layers_.data();
}

// The files and settings the field reads once ([GameClass+0x4de70] field_anm.dat: the chara animators' anime data;
// chara_set.dat; boot_data.dat: the chara anime type table; field_constant.dat).
// PARITY: GLUE-ADAPTER LoadBootData's / FieldSceneBoot's field files
bool FieldScene::LoadFieldFiles(GameCore &game, std::string *error) {
    if (!anm_file_.empty()) return true;
    GameAssets &a = game.assets();
    if (!a.obb) {
        *error = "no main.obb";
        return false;
    }
    std::vector<uint8_t> anm, fc;
    if (!a.obb->Read("field_anm.dat", &anm) || anm.size() < 8) {
        if (error->empty()) *error = "main.obb: missing field_anm.dat";
        return false;
    }
    if (!a.obb->Read("boot_data.dat", &boot_data_)) boot_data_.clear();
    if (!a.obb->Read("field_constant.dat", &fc) || !field_const_.Parse(fc, error) || field_const_.raw.size() < 0x120) {
        if (error->empty()) *error = "main.obb: missing field_constant.dat";
        return false;
    }
    uint32_t sec = 0;
    if (boot_data_.size() >= 4 + 14 * 4) std::memcpy(&sec, boot_data_.data() + 4 + 13 * 4, 4);
    if (sec == 0 || sec >= boot_data_.size()) {
        *error = "boot_data.dat: no chara anime type table";
        return false;
    }
    anm_file_ = anm;
    if (const char *tp = std::getenv("FFD_FIELD_ANM_TRACE"); tp && !anm_trace_) anm_trace_ = std::fopen(tp, "w");
    uint32_t nblocks = 0;
    std::memcpy(&nblocks, anm_file_.data(), 4);
    std::printf("field: field_anm.dat %u blocks\n", nblocks);
    chr_.fconst = field_const_.raw.data();
    chr_.anime_tbl = boot_data_.data() + sec;
    chr_.g169cc = 5;  // GameClass+0x169cc after LoadBootData / InitGameData (tools/parity/emu_core.py boot())
    BindScroll();
    view3d_.Init(field_const_, &scr_, &mode_.f8ac[(0xf9d0 - 0xf8ac) / 4]);
    std::printf("field: field_constant.dat oblique %d (%d..%d), zoom %d (%d..%d), fog angle %d colour %d,%d,%d\n",
                field_const_.oblique_default, field_const_.oblique_min, field_const_.oblique_max,
                field_const_.zoom_default, field_const_.zoom_min, field_const_.zoom_max, field_const_.fog_angle,
                field_const_.fog_r, field_const_.fog_g, field_const_.fog_b);
    return true;
}

// The outside calls of the verified fieldmap functions (game/field_mapload.h) on the live parts. The memory blocks are
// the port's containers: a Release only empties what the original's frees make unreachable.
// PARITY: GLUE-ADAPTER
struct FieldScene::MapHost final : game::fieldmap::Host {
    FieldScene &f;
    GameCore &game;
    std::string *error;
    game::fieldmap::Words &w;
    std::vector<uint8_t> pack;
    MapHost(FieldScene &s, GameCore &g, std::string *e, game::fieldmap::Words &x) : f(s), game(g), error(e), w(x) {}
    uint8_t EventByte(int32_t event, int32_t off) override {
        return f.events_[static_cast<size_t>(event)].hdr[static_cast<size_t>(off)];
    }
    int32_t CharaId(int32_t k) override { return f.chr_.c[static_cast<size_t>(k)].at(0); }
    void Sprintf(const char *, std::initializer_list<int32_t>) override {}  // (the original's debug text; the port logs below)
    int32_t Call(game::fieldmap::Fn fn, std::initializer_list<int32_t> args) override {
        namespace fl = game::fieldmap;
        namespace fc = game::fieldchr;
        const int32_t *a = args.begin();
        switch (fn) {
            // LoadMap.
            case fl::kLoadStory: {
                f.events_vm_.set_chapter(w.g19fe0);
                f.story_.g19fe0 = w.g19fe0;
                const bool ok = f.LoadStoryLive(game, error);
                w.g19fe8 = f.story_.g19fe8;
                return story_ok = ok;
            }
            case fl::kReadMap:
                return story_ok && f.index_.ReadMap(*game.assets().obb, a[0], &pack, error) ? 1 : 0;
            case fl::kMapInfoSize: return 0;  // (ParseMapEvents finds the events itself)
            case fl::kLoadMapInfo: return f.LoadMapInfoLive(pack, w, error) ? 1 : 0;
            case fl::kEventCount: return static_cast<int32_t>(f.events_.size());
            case fl::kInitChara:
                fc::InitChara(f.chr_);
                return 0;
            case fl::kInitPlayer: {
                CharaHost h(f, f.chr_);
                fc::InitPlayer(h, f.chr_, a[0], a[1], a[2], a[3] & 7);
                f.walk_keep_.Armed(f.chr_.c[static_cast<size_t>(f.chr_.player)].at(0xb8));  // (T85 / T137: the map's own speed)
                return 0;
            }
            case fl::kPlayerAnimator: return f.chr_.c[static_cast<size_t>(f.chr_.player)].at(0x50);
            case fl::kInitScroll: f.InitScrollLive(); return 0;
            case fl::kLoadChipAttribute: f.BuildChipRecords(); return 0;  // (the slots' ids are map_'s)
            case fl::kLoadEventData:
                f.map_party_edit_ = false;  // (T84: a party-change place, the lead look off)
                for (const fs::EventData &ev : f.events_)
                    for (const std::vector<uint8_t> &l : ev.lines) f.map_party_edit_ = f.map_party_edit_ || (!l.empty() && l[0] == game::kOpPartyEdit);
                f.events_vm_.SetEvents(&f.events_, &f.common_);
                f.events_vm_.SetMapInfo(&f.map_);
                return 0;
            case fl::kInitEventData: fl::InitEventData(*ctx, a[0], a[1] != 0); return 0;
            case fl::kInitEventDataOfChara: {
                CharaHost h(f, f.chr_);
                fc::InitEventDataOfChara(h, f.chr_, f.events_[static_cast<size_t>(a[0])].hdr.data());
                return 0;
            }
            case fl::kLoadCharaImage: {
                if (a[0] < 0) return 0;  // (the original goes through NULL; a saved game has every chara)
                CharaHost h(f, f.chr_);
                fc::LoadCharaImage(h, f.chr_, a[0], a[1], a[2]);
                return 0;
            }
            case fl::kGetControlMemberPos: return f.ControlMemberPos();
            case fl::kSetControlMember: {
                CharaHost h(f, f.chr_);
                fc::SetControlMember(h, f.chr_, a[0]);
                return 0;
            }
            case fl::kCharaAnime: {
                CharaHost h(f, f.chr_);
                fc::LoadMapCharaAnime(h, f.chr_);
                return 0;
            }
            case fl::kSetPaletteChange: f.events_vm_.InitPaletteChange(); return 0;
            case fl::kInitEventInfo: f.events_vm_.InitEventInfo(); return 0;
            case fl::kInitEventObserveTarget: f.events_vm_.InitEventObserveTarget(); return 0;
            // ReleaseProcess.
            case fl::kReleaseScriptButton: f.ReleaseButtons(); return 0;
            case fl::kReleaseMap:
                if (f.view3d_.is_3d() && f.chr_.ctl.c18 == 0x10003) std::printf("field: view mode flat (battle reload)\n");
                else if (f.view3d_.is_3d()) std::printf("field: view mode flat (map %d loads)\n", f.mode_.c50[0]);
                w.ad0[8] = f.mode_.af0, w.ad0[9] = f.mode_.af4;
                fl::ReleaseMap(*ctx);
                f.mode_.af0 = w.ad0[8], f.mode_.af4 = w.ad0[9];
                return 0;
            case fl::kReleaseEvent: fl::ReleaseEvent(*ctx); return 0;
            case fl::kAnmRelease:  // (the port's animators share one address space)
                if (a[0] == 0) {
                    f.anm_mem_.f = &f;
                    f.anm_mem_.Reset();
                }
                mtx::AnmInitialize(f.chr_.anim[static_cast<size_t>(a[0])].b.data());
                return 0;
            case fl::kReleaseFar:
                if (f.efx_) game::fieldefc::ReleaseFar(*f.efx_);
                return 0;
            case fl::kReleaseBGLayerAnime:
                if (f.efx_) game::fieldefc::ReleaseBGLayerAnime(*f.efx_);
                return 0;
            case fl::kReleaseSentence: game::fieldsent::ReleaseSentence(f.sent_); return 0;
            // Initialize.
            case fl::kInitFlags: f.events_vm_.InitFlags(); return 0;
            case fl::kInitVariables: f.events_vm_.InitVariables(); return 0;
            case fl::kInitFadeInfo: game::fieldfx::InitFadeInfo(f.fx_fade_); return 0;
            case fl::kInitShakeInfo:
                game::fieldfx::InitShakeInfo(f.fx_shake_);
                f.SyncShake();
                f.StepShake(true);
                return 0;
            case fl::kInitEffectInfos:  // (OpenEffects runs InitEffectInfos / InitResourceInfo / LoadResource)
            case fl::kLoadResource: f.OpenEffects(); return 0;
            case fl::kInitEvent: f.events_vm_.InitEvent(); return 0;
            case fl::kGetColor: return game::fieldfx::GetColor(a[0], a[1], a[2], a[3]);
            case fl::kInitMiniMap: game::fieldmini::InitMiniMap(f.mini_); return 0;
            case fl::kInitFar:
                if (f.efx_) game::fieldefc::InitFar(*f.efx_);
                return 0;
            case fl::kInitBGLayerAnime:
                if (f.efx_) game::fieldefc::InitBGLayerAnime(*f.efx_);
                return 0;
            case fl::kInitScrollInfo: game::fieldscr::InitScrollInfo(f.chr_, f.scr_), f.SyncDrawScroll(DrawScroll::kRaw); return 0;
            case fl::kInitScreenFilter:
            case fl::kReleaseScreenFilter: f.events_vm_.words().filter_mode = 0; return 0;  // (+0xdb88 = 0)
            case fl::kInitSentence: game::fieldsent::InitSentence(f.sent_); return 0;
            case fl::kInitSentenceInfo: game::fieldsent::InitSentenceInfo(f.sent_); return 0;
            case fl::kLoadCommonEvent:  // (read with the scenario: LoadChapter)
            case fl::kInitTimerInfo: case fl::kInitSelectInfo: case fl::kInitScriptButton: case fl::kInitResourceInfo:  // (a new FieldScene's)
            case fl::kShadowInit:       // (the shadows' animators: no shadow is drawn in 1.2.0, DrawCharaShadow has no caller)
            case fl::kSetMemoryListType: case fl::kResetMemoryListType: case fl::kReleaseMemoryList:  // (the original's allocator)
            case fl::kFree: case fl::kWidgetClear: case fl::kWidgetDelete: case fl::kListRelease: case fl::kReleasePrimitive:
            case fl::kReleaseProcess: case fl::kReleaseOfEnd:  // (the port's containers and widgets)
                return 0;
            default: return Unhandled("MapHost", fn);
        }
    }
    game::fieldmap::Ctx *ctx = nullptr;
    bool story_ok = true;
};

// FieldClass::Initialize (VERIFIED) on the live parts, once per field scene.
// PARITY: GLUE-ADAPTER
void FieldScene::InitializeLive(GameCore &game) {
    namespace fl = game::fieldmap;
    fl::Words w;
    MapHost h(*this, game, &error_, w);
    fl::Ctx c{h, w, chr_.fconst};
    h.ctx = &c;
    fl::Initialize(c);
    mode_.f8ac = w.f8ac;
    mode_.af0 = w.ad0[8], mode_.af4 = w.ad0[9];
    mode_.c40 = w.c40, mode_.fc23 = w.fc23, mode_.b5b0 = w.b5b0, mode_.b5b1 = w.b5b1;
    mode_.c44 = mode_.c48 = mode_.c4c = mode_.c64 = mode_.c38 = mode_.c3c = 0;
    mode_.c50.fill(0);
    chr_.ctl.c18 = chr_.ctl.c20 = chr_.ctl.c28 = chr_.ctl.c2c = 0;
    chr_.dc10 = w.dc10[0];
    trig_ = {};
}

// FieldClass::ReleaseProcess (VERIFIED) on the live parts (InitInit's first call).
// PARITY: GLUE-ADAPTER
void FieldScene::ReleaseProcessLive(GameCore &game) {
    namespace fl = game::fieldmap;
    fl::Words w;
    MapHost h(*this, game, &error_, w);
    fl::Ctx c{h, w, chr_.fconst};
    h.ctx = &c;
    fl::ReleaseProcess(c);
}

// LoadMapInfo (VERIFIED: fs::ParseMapInfo): the map's words, its chip images, far backdrop and background anime.
// PARITY: GLUE-ADAPTER
bool FieldScene::LoadMapInfoLive(const std::vector<uint8_t> &pack, game::fieldmap::Words &w, std::string *error) {
    if (!fs::ParseMapInfo(pack, &map_, error) || !fs::ParseMapEvents(pack, &events_, error)) return map_info_ok_ = false;
    map_id_ = w.dc10[0];
    // LoadChipImage(0 / 1) (VERIFIED, Milestone 104) loads each slot's sheet through LoadChipTexture.
    for (int32_t i = 0; i < 2; ++i) {
        struct Host final : game::fieldload::ChipHost {
            FieldScene &f;
            std::string *error;
            bool ok = true;
            Host(FieldScene &s, std::string *e) : f(s), error(e) {}
            static std::string Name(int32_t image, int32_t palette) {
                return "mc" + std::to_string(image) + "_" + std::to_string(palette) + ".dat";
            }
            bool FileExists(int32_t image, int32_t palette) override {
                return f.game_->assets().obb->Find(Name(image, palette));
            }
            void LoadTexture(int32_t slot, int32_t image, int32_t palette, bool plain) override {
                ok = f.LoadChipTexture(static_cast<size_t>(slot), Name(image, plain ? 0 : palette), error);
            }
        } h(*this, error);
        const size_t k = static_cast<size_t>(i);
        game::fieldload::ChipImage &c = chip_slot_[k];
        game::fieldload::LoadChipImage(h, c, i, map_.chip_image[i], map_.chip_palette[i]);
        if (!h.ok) return map_info_ok_ = false;
        if (c.image < 0) chips_[k] = nullptr, chip_tile_px_[k] = 0;
    }
    w.dab0[0] = map_.chip_image[0], w.dab0[4] = map_.chip_image[1];
    w.b5b2 = map_.show_name ? 1 : 0;
    w.b5b4 = map_.name_id;
    w.ad0[1] = map_.encounter_ratio;
    w.ad0[7] = map_.battle_bgm;
    w.dc5c = map_.bgm;
    w.dc48 = {map_.start_layer, map_.start_x, map_.start_y, map_.start_dir};
    events_vm_.words().map_name_id = map_.name_id;
    ResetMapFlags();
    SetCharaMap();
    LoadMapLayers();
    BuildCharas();
    ++maps_loaded_;
    return map_info_ok_ = true;
}

// FieldClass::LoadMap (VERIFIED, game/field_mapload.cpp) on the live parts; `keep`: the charas, the tune and the encounter
// words stay (a battle's way back, a quick save).
// PARITY: GLUE-ADAPTER
bool FieldScene::LoadMap(GameCore &game, int map_id, int layer, int x, int y, int dir, bool keep, std::string *error) {
    namespace fl = game::fieldmap;
    LogDrawCheck();  // Milestone 92: the draw-state check of the map being left
    game_ = &game;
    auto &ew = events_vm_.words();
    fl::Words w;
    w.ad0[0] = ew.encount_ratio, w.ad0[6] = ew.encount_bgm;
    w.dc58 = ew.bgm;
    w.b5b1 = mode_.b5b1;
    w.dab0[0] = w.dab0[4] = -1;
    w.d9d78 = chr_.look;
    w.common_count = static_cast<int32_t>(common_.size());
    w.e464 = events_vm_.VarWord(game::fieldvar::kE464);
    w.g19fe0 = events_vm_.chapter(), w.g19fe4 = story_.g19fe4, w.g19fe8 = story_.g19fe8;
    MapHost h(*this, game, error, w);
    fl::Ctx c{h, w, chr_.fconst};
    h.ctx = &c;
    map_info_ok_ = false;
    const bool found = fl::LoadMap(c, map_id, layer, x, y, dir, keep);
    story_.g19fe0 = w.g19fe0, story_.g19fe4 = w.g19fe4, story_.g19fe8 = w.g19fe8;
    if (!found || !map_info_ok_) {
        if (error->empty()) *error = "map " + std::to_string(map_id) + " is not in the scenario's packs";
        return false;
    }
    chr_.dc10 = w.dc10[0];
    chr_.look = w.d9d78;
    ew.encount_ratio = w.ad0[0], ew.encount_bgm = w.ad0[6];  // (SetMapInfo gave them the map's)
    events_vm_.SetCurrentBgm(w.dc58);
    mode_.b5b1 = w.b5b1;
    ew.map_name = w.b5b1;
    mode_.fc23 = w.fc23;
    chr_.ctl.fbd0 = w.fbd0;        // (the 16 ticks before the player takes control)
    chr_.ctl.e468 = w.e468, chr_.ctl.e46c = w.e46c;
    events_vm_.SetControlLock(w.e468);
    events_vm_.SetUiSuspend(w.e46c);
    trig_ = {};                    // (F+0xf2cc = 0)
    for (size_t k = 0; k < rec_log_.size(); ++k) {
        const game::fieldchr::Chara &r = chr_.c[k];
        namespace fc = game::fieldchr;
        rec_log_[k] = {r.at(fc::kState), r.at(fc::kAction), r.at(fc::kW44), r.at(0x70), r.at(fc::kCmdI)};
    }
    SyncCharas();
    for (Chara &v : charas_) {
        v.prev_px = v.px, v.prev_py = v.py;
        v.prev_hop = v.hop, v.prev_ox = v.ox, v.prev_oy = v.oy;
    }
    if (w.b5b1 && map_.name_id > 0)
        std::printf("field: map name banner \"%s\"\n",
                    std::string(game.assets().messages.Get(10, map_.name_id, game.assets().language)).c_str());
    const Chara &hr = hero();
    std::printf("field: map %d%s (%dx%d, %zu layers, info %zu bytes, %zu events), bgm %d, start (%d,%d) layer %d, encounter ratio %d\n",
                map_id, keep ? " again" : "", map_.width, map_.height, map_.layers.size(), map_.info_size, events_.size(),
                map_.bgm, hr.cx, hr.cy, hr.layer, map_.encounter_ratio);
    if (std::getenv("FFD_FLASH_LOG")) {  // (T89 (b), Milestone 180: where IsDamagedFloor's attribute effect 0x10 lies -- test log)
        int32_t cells = 0, fx = -1, fy = -1, fl = -1;
        for (int32_t l = 0; l < chr_.map.layer_count; ++l) {
            const game::fieldchr::Layer &ly = chr_.map.layers[l];
            for (int32_t y = 0; y < map_.height; ++y)
                for (int32_t x = 0; x < map_.width; ++x) {
                    const int32_t i = y * map_.width + x;
                    static constexpr int32_t kFx[19] = {0, 1, 2, 8, 4, 64, 128, 16, 32, 1280, 256, 512, 0, 0, 1024, 0, 2048, 4096, 8192};
                    int32_t f = ly.has_attr && ly.attr[i] < 19 ? kFx[ly.attr[i]] : 0;
                    if (f == 0) {
                        const fs::ChipAttribute *at = Attr(ly.has_chips ? ly.chips[i] : 0);
                        f = at ? static_cast<int32_t>(at->flags) : 0;
                    }
                    if (f & 0x10) {
                        if (cells++ == 0) fx = x, fy = y, fl = l;
                        if (std::getenv("FFD_FLOOR_ALL")) std::printf("field: damage cell (%d,%d) layer %d\n", x, y, l);
                    }
                }
        }
        if (cells) std::printf("field: map %d damage floor %d cells, first (%d,%d) layer %d\n", map_id, cells, fx, fy, fl);
    }
    if (std::getenv("FFD_TRACE_EVENTS")) {
        for (const fs::EventData &e : events_) {
            std::printf("trace: map %d event %d at (%d,%d) layer %d %dx%d type %d boot %s image %d lines %zu appear %d hdr",
                        map_id, e.id(), e.x(), e.y(), e.layer(), e.w(), e.h(), e.type(), fs::BootConditionName(e.boot()),
                        e.chara_image(), e.lines.size(), events_vm_.CheckAppear(e) ? 1 : 0);
            for (size_t i = 9; i < e.hdr.size(); ++i) std::printf(" %02x", e.hdr[i]);
            std::printf("\n");
        }
    }
    {
        int shown = 0;
        std::string hidden;
        for (const Chara &c : charas_) {  // the appear conditions UpdateEventAppear applies on the first MoveEvent
            if (c.player) continue;
            const fs::EventData *e = events_vm_.FindEvent(c.id);
            if (e && events_vm_.CheckAppear(*e)) ++shown;
            else hidden += " " + std::to_string(c.id);
        }
        std::printf("field: %zu charas, %d appear%s%s\n", charas_.size() - 1, shown, hidden.empty() ? "" : ", hidden:",
                    hidden.c_str());
    }
    // (LoadMap plays nothing itself: the common event 261 reserves +0xdc58, the map's tune, on the first ticks.)
    return true;
}

// PARITY: GLUE-ADAPTER the verified mode machine's outside calls (game/field_mode.cpp, Milestone 81) on the port's field:
// SetVariable / SetFlag / InitFlagAndVariableOf* on the event VM's flag / variable region, LoadMap = the port's
// LoadMap (keep = 1: the port keeps the loaded map), MovePlayer = the verified MovePlayer (while the port's own
// windows and walks are idle), MenuInit / StartSaveScene open the port's menu / save window (MenuClass runs while
// FieldScene::Tick returns early, as GameClass runs the menu in place of the field), GetControlMemberPos /
// SetControlMember / SetNextMode / IsSaveEnabled / IsMovePlayerActive the verified ones. UpdateMode's InitInit, the
// MoveMainProcess call and the presentation calls (soft keys, script buttons, touch widgets, memory lists, the mini
// map toggle, fades) are the port's own (no-ops here): PARITY-TODO(FieldClass::InitInit @ 0x3b29fc live: the port's
// LoadMap / ReloadAfterBattle release their parts). MoveMainProcess (VERIFIED, game/field_tick.cpp) runs the
// verified CheckRangeEvent / MoveEvent (the event VM) / MoveChara; its presentation calls (MoveMessage /
// MoveSentence / MoveShake .. MoveMiniMap, the matrices, the touch widgets) are the port's own steps in
// FieldScene::Tick (no-ops here): PARITY-TODO(FieldClass::MoveMessage @ 0x3c4c3c / MoveSentence @ 0x3c6b44 run
// before the events in the port's TickMessage).
struct FieldScene::ModeHost : game::fieldmode::Host {
    FieldScene &f;
    GameCore &game;
    std::string line;
    ModeHost(FieldScene &scene, GameCore &g) : f(scene), game(g) {}
    int32_t Call(game::fieldmode::Fn fn, std::initializer_list<int32_t> args) override {
        namespace fm = game::fieldmode;
        namespace fc = game::fieldchr;
        const int32_t *a = args.begin();
        if (f.field_trace_ && static_cast<size_t>(fn) < f.call_count_.size()) ++f.call_count_[static_cast<size_t>(fn)];
        switch (fn) {
            // MoveMainProcess's map name banner (+0x5b1): it goes when a key is pressed or the hero took a step.
            case fm::kKeyTrigger: return (f.chr_.ctl.trig & a[0]) != 0 ? 1 : 0;
            case fm::kIsPlayerMoveEnd:
                return game::fieldtrig::CheckTrigger(f.trig_, game::fieldtrig::kPlayerMoveEnd, 0) ? 1 : 0;
            case fm::kGetReferenceVariable: return f.events_vm_.GetVariable(a[1], a[2]);
            case fm::kSetVariable: f.events_vm_.SetVariable(a[0], a[1], a[2]); return 0;
            case fm::kSetFlag: f.events_vm_.SetFlagBit(a[0], a[1], a[2] != 0); return 0;
            case fm::kOfSelect: f.events_vm_.ResetMapLocals(); return 0;
            case fm::kOfLoad: f.events_vm_.ResetLoadLocals(); return 0;
            case fm::kOfContinue: f.events_vm_.ResetContinueLocals(); return 0;
            case fm::kOfReload: f.events_vm_.ResetReloadLocals(); return 0;
            case fm::kSaveSuspendData: f.SaveTo(game, savebin::kSuspendSlot, nullptr); return 0;  // the autosave after a map load
            case fm::kLoadMap:
                f.mode_load_ok_ = f.LoadMap(game, a[0], a[1], a[2], a[3], a[4], a[5] != 0, &f.error_);
                return 0;
            case fm::kMoveMainProcess: f.MoveMainProcessLive(game, *this); return 0;
            case fm::kCheckRangeEvent: f.events_vm_.CheckRangeEvent(f); return 0;
            case fm::kMoveEvent: {
                // MoveEvent: the script may set variables 5:5 / 5:7 (FieldClass+0xe468 / +0xe46c, kept by the VM).
                f.events_vm_.words().map_name = f.mode_.b5b1;
                f.events_vm_.Tick(f);
                f.mode_.b5b1 = f.events_vm_.words().map_name;
                f.chr_.dc36 = f.events_vm_.SaveDisabled();  // (variable 5:6: a script's change counts in the same tick)
                f.chr_.ctl.e468 = f.events_vm_.ControlLock();
                f.chr_.ctl.e46c = f.events_vm_.UiSuspend();
                return 0;
            }
            case fm::kMoveChara: {
                CharaHost h(f, f.chr_);
                fc::MoveChara(h, f.chr_);
                // PARITY: ENHANCEMENT test canary: FFD_FIELD_TICK_CANARY=1 steps the charas twice from tick 60 on (the M99
                // kind of seam bug); emu_fieldtick.py must reject it.
                static const bool canary = std::getenv("FFD_FIELD_TICK_CANARY") != nullptr;
                if (canary && f.field_trace_tick_ >= 60) {
                    ++f.call_count_[static_cast<size_t>(fm::kMoveChara)];
                    fc::MoveChara(h, f.chr_);
                }
                return 0;
            }
            // Milestone 100: the verified scroll / tween steps (game/field_scroll.cpp).
            case fm::kMoveTimer: f.MoveTimerLive(); return 0;
            case fm::kMoveScroll:
                f.LogicView();  // (THE CAMERA, M204: FieldClass+0xc / +0x10, the original's constant)
                game::fieldscr::MoveScroll(f.chr_, f.scr_);
                f.SyncDrawScroll(DrawScroll::kMove);
                f.StepShake(false);
                return 0;
            case fm::kMoveOblique: {
                ScrollHost h(f);
                game::fieldscr::MoveOblique(h, f.scr_);
                return 0;
            }
            case fm::kMoveMapZoom: {
                ScrollHost h(f);
                game::fieldscr::MoveMapZoom(h, f.scr_);
                return 0;
            }
            case fm::kInitScrollInfo: game::fieldscr::InitScrollInfo(f.chr_, f.scr_), f.SyncDrawScroll(DrawScroll::kRaw); return 0;
            // Milestone 103: the verified shake / fade steps (game/field_fx.cpp).
            case fm::kInitShakeInfo:
                game::fieldfx::InitShakeInfo(f.fx_shake_);
                f.SyncShake();
                f.StepShake(true);
                return 0;
            case fm::kMoveShake: {
                FxHost h(f);
                game::fieldfx::MoveShake(h, f.fx_shake_);
                f.SyncShake();
                return 0;
            }
            // Milestone 104: the verified far backdrop, background layer anime and effects (game/field_effect.cpp).
            case fm::kReleaseProcess:
                f.ReleaseProcessLive(game);
                if (f.OpenEffects())  // InitInit's loop reads the 16 field image slots' words (+0xb24 + 16 i)
                    for (size_t i = 0; i < 16; ++i)
                        f.mode_.wb24[i] = f.efx_->S32(FieldEffects::kField + 0xb24 + 0x10 * i);
                return 0;
            case fm::kDisposeImage:
                if (a[0] >= 0x6f && f.efx_) f.efx_->DisposeFieldImage(a[0] - 0x6f);
                else f.pal_.Dispose(a[0]);
                return 0;
            case fm::kGetColor: {
                // PARITY: ENHANCEMENT test canary: FFD_FOG_CANARY=1, the host of Milestone 124 and before (P5): whoever asks for a
                // colour gets the default fog's, and the map's own fog is lost.
                static const bool canary = std::getenv("FFD_FOG_CANARY") != nullptr;
                if (canary) {
                    const uint8_t *const k = f.chr_.fconst;
                    return f.mode_.f8ac[(0xf9d0 - 0xf8ac) / 4] = game::fieldfx::GetColor(k[0xa5], k[0xa6], k[0xa7], 0xff);
                }
                return game::fieldfx::GetColor(a[0], a[1], a[2], a[3]);
            }
            case fm::kInitMiniMap: game::fieldmini::InitMiniMap(f.mini_); return 0;
            case fm::kInitScreenFilter:
                f.events_vm_.words().filter_mode = 0;
                f.events_vm_.words().money_window = 0;  // (InitInit's next store: +0x5b0)
                return 0;
            case fm::kInitSentence: game::fieldsent::InitSentence(f.sent_); return 0;
            case fm::kInitSentenceInfo: game::fieldsent::InitSentenceInfo(f.sent_); return 0;
            case fm::kLoadShadow:
                if (f.efx_ && f.chr_.fconst) f.efx_->LoadShadow(f.chr_.fconst);
                return 0;
            case fm::kInitFar:
                if (f.efx_) game::fieldefc::InitFar(*f.efx_);
                return 0;
            case fm::kInitBGLayerAnime:
                if (f.efx_) game::fieldefc::InitBGLayerAnime(*f.efx_);
                return 0;
            case fm::kInitEffect:
                if (f.efx_) game::fieldefc::InitEffect(*f.efx_);
                return 0;
            case fm::kMoveFar:
                if (f.OpenEffects()) {
                    f.SyncEffects();
                    game::fieldefc::MoveFar(*f.efx_);
                }
                return 0;
            case fm::kMoveBGLayerAnime:
                if (f.efx_) {
                    static const bool canary = std::getenv("FFD_BGANM_CANARY") != nullptr;  // (run_tests: two steps)
                    for (int i = 0; i < (canary ? 2 : 1); ++i) game::fieldefc::MoveBGLayerAnime(*f.efx_);
                    f.LogBackgroundFrame();
                }
                return 0;
            case fm::kMoveEffect:
                if (f.efx_) {
                    f.SyncEffects();
                    f.efx_->Tick();
                    f.CheckEffects();
                }
                return 0;
            case fm::kWidgetUpdate: f.PickButton(game); return 0;
            case fm::kResetSystemMenuButtonState: {  // (Milestone 125: ModeInit's, both buttons hidden at every map load)
                fm::Field fl{f.mode_, f.chr_, f.trig_, f.events_vm_.VmState(), f.events_vm_.MenuFlags()};
                fm::ResetSystemMenuButtonState(*this, fl, a[0], a[1]);
                return 0;
            }
            case fm::kResetSelectState: f.mode_.widget40 = f.mode_.widget44 = 0; return 0;
            case fm::kReleaseScriptButton: f.ReleaseButtons(); return 0;
            case fm::kLoadMiniMap: f.BuildMiniMap(); return 0;
            case fm::kReleaseMiniMap: game::fieldmini::ReleaseMiniMap(f.mini_); return 0;
            case fm::kMoveMiniMap: game::fieldmini::MoveMiniMap(f.chr_, f.mini_); return 0;
            case fm::kPaletteExec: pal::PaletteExec(f.pal_.c, f.pal_); return 0;
            case fm::kInitFadeInfo: game::fieldfx::InitFadeInfo(f.fx_fade_); return 0;
            case fm::kMoveFade: {
                FxHost h(f);
                game::fieldfx::MoveFade(h, f.fx_fade_);
                return 0;
            }
            case fm::kCheckSyncEventActive: return game::fieldev::CheckSyncEventActive(f.events_vm_.VmState()) ? 1 : 0;
            case fm::kIsMenuChangeEnabled: {
                CharaHost h(f, f.chr_);
                return fc::IsMenuChangeEnabled(h) ? 1 : 0;
            }
            case fm::kIsSaveMenuEnabled: {
                CharaHost h(f, f.chr_);
                if (f.chr_.dc36 != 0 && f.chr_.dc31 != 0) return 0;  // (T18: the original's first test stays; IsSaveEnabled's answer below)
                return fc::IsSaveMenuEnabled(h, f.chr_) || f.SaveAnywhere(game) ? 1 : 0;
            }
            case fm::kMovePlayer: {
                CharaHost h(f, f.chr_);
                const bool x_anywhere = f.SaveKeyRefused(game);  // (T94, ENHANCEMENT: decided before, applied after the verified MovePlayer)
                fc::MovePlayer(h, f.chr_);
                if (x_anywhere) f.SaveKeyAnywhere();
                return 0;
            }
            case fm::kMoveMessage: f.TickMessage(game); return 0;
            case fm::kMoveSentence: f.TickSentence(game); return 0;
            case fm::kMoveMessageSelect:  // main_select (the port's list input: TickChoice)
                f.TickChoice(game);
                return f.choice_active_ ? 1 : 0;
            case fm::kMenuInit: f.OpenMenu(game, a[0]); return 0;
            case fm::kStartSaveScene:
                f.OpenMenu(game, -1);
                f.menu_.OpenSaveWindow(game, a[0]);
                return 0;
            case fm::kMenuFunc: return f.menu_.active() ? 0 : 1;
            case fm::kGetControlMemberPos: return f.ControlMemberPos();
            case fm::kSetControlMember: f.ApplyControlMember(a[0]); return 0;
            case fm::kSetNextMode: {
                CharaHost h(f, f.chr_);
                fc::SetNextMode(h, f.chr_, a[0]);
                return 0;
            }
            case fm::kIsSaveEnabled: {
                CharaHost h(f, f.chr_);
                return fc::IsSaveEnabled(h, f.chr_) || f.SaveAnywhere(game) ? 1 : 0;
            }
            case fm::kIsMovePlayerActive: {
                CharaHost h(f, f.chr_);
                return fc::IsMovePlayerActive(h, f.chr_) ? 1 : 0;
            }
            // Milestone 107: the other pause modes (game/field_tick.cpp ModeBattlePause, game/field_pause.cpp).
            case fm::kInitInit: f.RunMode(*this, fm::InitInit); return 0;
            case fm::kModeBattlePause: {
                fm::State &m = f.mode_;
                int32_t *w = f.encount_blk_.w.data();  // FieldClass+0xfb8c..: the effect's kind, tick, length
                m.fb8c = w[0], m.fb90 = w[1], m.fb94 = w[2];
                if (f.efx_ && f.efx_->encount()) m.eff18 = f.efx_->Get<uint8_t>(f.efx_->encount() + 0x18);
                f.RunMode(*this, fm::ModeBattlePause);
                w[0] = m.fb8c, w[1] = m.fb90, w[2] = m.fb94;
                f.encount_fx_age_ = (f.chr_.ctl.c18 >> 16) == 4 && f.chr_.ctl.c18 < 0x40004 ? m.fb90 : -1;
                return 0;
            }
            case fm::kModeConnectPause: f.RunMode(*this, fm::ModeConnectPause); return 0;
            case fm::kModeScenePause:
                f.mode_.fca8 = f.events_vm_.words().fca8;
                f.RunMode(*this, fm::ModeScenePause);
                f.events_vm_.words().fca8 = f.mode_.fca8;
                return 0;
            case fm::kModeEnd: f.RunMode(*this, fm::ModeEnd); return 0;
            case fm::kModeChange: return 0;  // (3: GameClass's main mode back to the field after a battle; this scene is it)
            case fm::kMoveConnectCertify:  // (the shop's "go on / buy" dialog: every scenario is owned here, its step 11 "success")
                f.mode_.connect = f.mode_.connect_next = 11;
                return 0;
            case fm::kIsMessageActive: return f.MessageBusy() ? 1 : 0;  // (FieldClass::IsMessageActive)
            case fm::kGetVariable: return f.events_vm_.GetVariable(a[0], a[1]);
            // Milestone 116: the transitions 2 / 3 are the battle pack's effects 6 / 0x2c and 6 / 0x2d, as long as their data says.
            case fm::kEffectPlay: {
                const uint64_t e = f.OpenEffects() ? f.efx_->PlayEncount(a[1]) : 0;
                f.mode_.eff50 = e ? f.efx_->S32(e + 0x50) : 0;
                if (e) std::printf("field: encounter effect %d/%d: %d ticks\n", a[0], a[1], f.mode_.eff50);
                return e ? 1 : 0;
            }
            case fm::kEfcExec: f.efx_->ExecEncount(); return 0;
            case fm::kEfcFinalize: f.efx_->FreeEncount(); return 0;  // (the unlink and kEfcInitialize are in it)
            case fm::kSetWipe:
                if (a[0] == 4) {
                    f.battle_wipe_ = true;  // (SceneMainLive starts it: the wipe to GameClass's main mode 4, the battle)
                } else {  // ModeEnd: to the title
                    std::printf("field: the end -> main mode %d\n", a[0]);
                    gmain::SetWipe(game.main(), a[0], a[1], a[2]);
                }
                return 0;
            case fm::kBgmFadeInit:
                game.FadeInit();
                return 0;
            case fm::kReserveSE2: game.PlayEncounterSe2(a[0]); return 0;  // (ModeBattlePause's alone: T143)
            case fm::kIsPlayBGM: return f.AskPlayBgm() ? 1 : 0;
            case fm::kModeCheck:  // 4: GameClass's main mode is the battle; 3: no soft keys on PC (the touch bar)
                return a[0] == 4 && (f.battle_.active() || f.battle_wipe_) ? 1 : 0;
            case fm::kSetMemoryListType: case fm::kResetMemoryListType: case fm::kReleaseMemoryList: case fm::kMalloc:  // (the allocator)
            case fm::kNew: case fm::kWidgetCtor: case fm::kWidgetInitialize: case fm::kSlidePadCtor: case fm::kAddItem:
            case fm::kButtonCtor: case fm::kPrimitiveInit: case fm::kResetActiveItem:
            case fm::kSetActiveItem: case fm::kGetSystemMessage: case fm::kGetStringWidth: case fm::kInitSelectInfo:  // (the touch widgets)
            case fm::kIsIPad: case fm::kCalcDir: case fm::kGetPosition: case fm::kGetPadSize: case fm::kLength:  // (the slide pad: no finger)
            case fm::kPushMatrix: case fm::kPopMatrix: case fm::kSet3DMode: case fm::kSetMatrixMode: case fm::kLoadIdentity:
            case fm::kOrtho: case fm::kCalcTransposeMatrix:  // (the GL matrices: view3d_)
            case fm::kEfcEventInit: case fm::kGetEfcManager: case fm::kEfcInitialize: return 0;  // (in kEfcExec / kEfcFinalize)
            default: return Unhandled("ModeHost", fn);
        }
    }
    void Sprintf(const char *fmt, std::initializer_list<int32_t> ints,
                 std::initializer_list<const char *> strs) override {
        const int32_t *ip = ints.begin();
        const char *const *sp = strs.begin();
        for (const char *p = fmt; *p; ++p) {
            if (p[0] == '%' && p[1] == 'd' && ip != ints.end()) {
                line += std::to_string(*ip++);
                ++p;
            } else if (p[0] == '%' && p[1] == 's' && sp != strs.end()) {
                line += *sp++;
                ++p;
            } else {
                line += *p;
            }
        }
        if (!line.empty() && (line.back() == '\n' || std::strncmp(fmt, "AddTrigger", 10) == 0)) {
            if (line.back() != '\n') line += '\n';
            // (the sub mode of every script wait, Milestone 105: no log line)
            if (line.find("main_wait") == std::string::npos && line.find("main_select") == std::string::npos)
                std::fputs(("field: " + line).c_str(), stdout);
            line.clear();
        }
    }
};

// PARITY: GLUE-ADAPTER a verified mode function on the live state
void FieldScene::RunMode(game::fieldmode::Host &h, void (*fn)(game::fieldmode::Host &, game::fieldmode::Field &)) {
    game::fieldmode::Field f{mode_, chr_, trig_, events_vm_.VmState(), events_vm_.MenuFlags()};
    fn(h, f);
}

// FieldClass::FieldSceneInit (VERIFIED): the touch widgets and primitives it makes have no port object.
// PARITY: GLUE-ADAPTER
void FieldScene::FieldSceneInitLive(GameCore &game) {
    ModeHost h(*this, game);
    RunMode(h, game::fieldmode::FieldSceneInit);
}

// PARITY: GLUE-ADAPTER SoundCtrlClass::IsPlayBGM (VERIFIED, audio/sound_ctrl.h); the trace hands the answers over
bool FieldScene::AskPlayBgm() {
    const bool on = game_ && game_->IsPlayBgm();
    if (field_trace_) std::fprintf(field_trace_, "A %d\n", on ? 1 : 0);
    return on;
}

// The field's main mode is the battle pause, or the next tick's will be.
// PARITY: GLUE-ADAPTER accessor
bool FieldScene::InBattlePause() const { return (chr_.ctl.c18 >> 16) == 4 || (chr_.ctl.c20 >> 16) == 4; }

// PARITY: GLUE-ADAPTER ModeBattlePause's SetWipe(4, 3, 3): GameClass's main mode 4 is the port's battle (it opens from white)
void FieldScene::StartEncounterBattle(GameCore &game) {
    encount_fx_age_ = -1;
    encount_setup_.from_white = true;
    encount_setup_.scenario = chapter_;
    for (auto &c : chip_slot_) c.disposed = 1;  // (FieldImageDispose: the next LoadMapInfo reads the chip images again)
    if (SweepBattle()) return;
    std::string why;
    if (!battle_.Start(game, encount_setup_, &why))
        std::printf("battle: cannot start formation %d: %s (skipped)\n", encount_setup_.enc.w[0], why.c_str());
}

// PARITY: ENHANCEMENT test trace: R <front> <rear> <31 words>, the random() state after a battle
void FieldScene::TraceRand() const {
    if (!field_trace_) return;
    int32_t r[31];
    int front = 0, rear = 0;
    GameRandState(r, &front, &rear);
    std::fprintf(field_trace_, "R %d %d", front, rear);
    for (const int32_t v : r) std::fprintf(field_trace_, " %d", v);
    std::fprintf(field_trace_, "\nO %d\n", battle_.EndWord());  // (BattleClass +0x7dec: the scripts' battle result)
}

// PARITY: GLUE-ADAPTER the live host of fieldmode::FieldScene (VERIFIED, game/field_mode.cpp), once per field tick: GameClass::
// KeyTrigger's word GameClass+0x17548 from the pad (Confirm 0x100020; Menu 0x400000, the on-screen Menu button's
// bit; the Save button's 0x200000: X, T5 (h)), FieldClass+0xdc31 the map's save flag, +0xdc36 the script's save
// lock (variable 5:6). ModeMain runs MovePlayer; its requests (0x30000 menu_pause_select, 0x30005 menu_pause_save)
// run the verified ModeMenuPause (7 fade ticks, MenuInit / StartSaveScene, menu_pause_end, main_main).
void FieldScene::SceneMainLive(GameCore &game) {
    namespace fm = game::fieldmode;
    if (!chr_.fconst) return;
    PadLooks(game);
    DeckLog();
    PadInput &in = game.input();
    TalkWhileWalking(game);
    // PARITY: ENHANCEMENT (Milestone 161, T50) "Random Encounters: Off": the live ratio read as 0 (game/cheats.h)
    // T183 (user 2026-12-24) "Half": every second step reads the ratio 0, so the original's check neither counts nor rolls there: twice the steps between two battles
    const int random = game.assets().settings.random_encounters;
    events_vm_.set_cheat_no_random((random == 0 || (random == 1 && steps_ % 2 != 0)) && !cheats::Canary("encounters"));
    // PARITY: ENHANCEMENT (Milestone 147, T5 (h)) X / Square = the on-screen Save button's 0x200000 (MovePlayer decides)
    chr_.ctl.trig = (in.Pressed(Key::Confirm) ? 0x100020 : 0) | (in.Pressed(Key::Menu) ? 0x400000 : 0) |
                    (in.Pressed(pad::KeyOf(pad::Act::SaveShortcut)) ? 0x200000 : 0) |
                    (in.Pressed(Key::Left) ? 0x10010 : 0) | (in.Pressed(Key::Up) ? 0x20004 : 0) |
                    (in.Pressed(Key::Right) ? 0x40040 : 0) | (in.Pressed(Key::Down) ? 0x80100 : 0);  // (they close the map name)
    if (t47_now_) chr_.ctl.trig = (chr_.ctl.trig & ~0xf0154) | 0x100020;  // (T47: A, no direction, this tick)
    // PARITY: ENHANCEMENT (Milestone 162, T53) A = the Embark / Disembark button (id 0) when it is shown and A has nothing else to do: the
    // player waits (action 1) and the verified select target in front is empty; then the press is the button's tap, not a key
    // (the trigger word and the script keys lose A this tick). FFD_T53_CANARY=noa: A never presses it.
    {
        static const bool canary_noa = [] { const char *e = std::getenv("FFD_T53_CANARY"); return e && (!std::strcmp(e, "noa") || !std::strcmp(e, "first")); }();
        namespace fc = game::fieldchr;
        a_button_ = false;
        // PARITY: ENHANCEMENT (Milestone 179, T87) on a vehicle the keys go by where the player stands (settings.vehicle_keys; FFD_ORIGINAL
        // clears it): A = the button whatever is in front; B, only while standing on it (the button reads Embark), = the original's
        // confirm press (the key word and the script keys: GetReferenceEtc type 4 -- the airship's map event polls it and takes the
        // party inside: scenario 11 map 1 event 11 -> common event 260); where no script polls it (the chocobos) B does nothing.
        // FFD_T87_CANARY=front: A keeps T53's front rule; =noinside: B does nothing.
        static const char *t87_canary = std::getenv("FFD_T87_CANARY");
        const bool waiting = ShownButtonOfId(0) >= 0 && chr_.player >= 0 && chr_.player < fc::kCharaMax &&
                             chr_.c[static_cast<size_t>(chr_.player)].at(fc::kAction) == 1;
        const bool by_place = game.assets().settings.vehicle_keys && !(t87_canary && !std::strcmp(t87_canary, "front"));
        const bool a_now = in.Pressed(Key::Confirm) || t142_a_;  // (T142: T47's kept A on a vehicle cell)
        if (!canary_noa && a_now && !t47_now_ && waiting && (by_place || SelectTargetFree())) {
            a_button_ = true;
            chr_.ctl.trig &= ~0x100020;
        }
        // T125 (Milestone 192, the user's "A enters the airship instead of flying it"; settings.vehicle_keys): reproduced -- right after
        // the walk onto the world map's airship (map 400 -> map 1) and after a landing, the Embark button (id 0) is set by the script but
        // held off by the verified SyncScriptButton (a parallel event moves the player: IsMovePlayerActive false) for ~0.5 s; an A then
        // was the original's confirm press, which the airship's own event (11 -> common event 260) takes as "go inside". Now, while
        // button 0 is set (shown or held off) and the player does not wait, A is never that confirm: it is kept up to 30 ticks and taps
        // the button on the first tick the player waits with it shown (A = Embark / Disembark, T87), or dropped (the button gone, the
        // time out, a direction pressed). B stays the only way inside. FFD_T87_CANARY=moving: A falls through as before (t87_t fails).
        // (T142: a handed or kept A also stays on a shown vehicle chara's cell whose button the script sets a tick later: the chocobo)
        const bool set0 = by_place && (SetButtonOfId(0) >= 0 || OnVehicle() || ((t142_a_ || a_hold_ > 0) && VehicleWithin(0, true))) &&
                          !(t87_canary && !std::strcmp(t87_canary, "moving"));
        if (!set0) {
            if (a_hold_ > 0) std::printf("field: vehicle key A dropped (the button gone)\n");
            a_hold_ = 0;
        } else if (a_now && !a_button_ && !t47_now_) {
            a_hold_ = 30;
            a_drop_ = true;
            chr_.ctl.trig &= ~0x100020;
            std::printf("field: vehicle key A kept (the button %s, action %d)\n", ShownButtonOfId(0) >= 0 ? "shown" : "held off",
                        chr_.player >= 0 && chr_.player < fc::kCharaMax ? chr_.c[static_cast<size_t>(chr_.player)].at(fc::kAction) : -1);
        } else if (a_hold_ > 0) {
            const bool dir = in.Pressed(Key::Up) || in.Pressed(Key::Down) || in.Pressed(Key::Left) || in.Pressed(Key::Right) ||
                             in.Pressed(Key::Cancel);
            if (dir) {
                a_hold_ = 0;
                std::printf("field: vehicle key A dropped (another key)\n");
            } else if (waiting) {
                a_hold_ = 0;
                a_button_ = true;
                std::printf("field: vehicle key A = the button now\n");
            } else if (--a_hold_ == 0) {
                std::printf("field: vehicle key A dropped (time out)\n");
            }
        }
        // (B only standing on it: the button reads Embark, system message 488 -- flying / riding it reads Disembark, 484)
        const int b0 = ShownButtonOfId(0);
        const bool standing_on = b0 >= 0 && (buttons_[static_cast<size_t>(b0)].text & 0xffff) == 488;
        b_inside_ = game.assets().settings.vehicle_keys && !a_button_ && in.Pressed(Key::Cancel) && !in.Pressed(Key::Confirm) && waiting && standing_on &&
                    !(t87_canary && !std::strcmp(t87_canary, "noinside"));
        // T139 (2) (Milestone 200, the user's "sometimes I have to press B twice to go enter the cabin"): reproduced -- the step onto the
        // airship ends, the script sets button 0 (Embark) a tick later and the verified SyncScriptButton shows it a few ticks after
        // that; a B in that gap was dropped. Now B is kept the same way as A (T125): while button 0 is set (shown or held off) or the
        // player stands on a vehicle, and the player does not ride one, a B that is not this tick's confirm waits up to 30 ticks and is
        // the confirm on the first tick the player waits on it with the button reading Embark; dropped by a direction, A, the button
        // gone, a ride or the time out. FFD_T87_CANARY=nobkeep: no keep (block t139b's early B cases fail).
        const bool riding = chr_.fconst && events_vm_.GetFlag(0, chr_.fconst[0x125]);
        const bool keep_b = !(t87_canary && (!std::strcmp(t87_canary, "nobkeep") || !std::strcmp(t87_canary, "noinside")));
        // (a B during the step onto it counts too: the player walks (action 2), or starts the step this tick, beside a vehicle)
        const bool dir_now = in.Pressed(Key::Up) || in.Pressed(Key::Down) || in.Pressed(Key::Left) || in.Pressed(Key::Right);
        const bool stepping = by_place && chr_.player >= 0 && chr_.player < fc::kCharaMax &&
                              (chr_.c[static_cast<size_t>(chr_.player)].at(fc::kAction) == 2 || dir_now) && VehicleWithin(1);
        if ((!set0 && !(stepping && (b_hold_ > 0 || in.Pressed(Key::Cancel)))) || riding) {
            if (b_hold_ > 0) std::printf("field: vehicle key B dropped (%s)\n", riding ? "riding" : "the button gone");
            b_hold_ = 0;
        } else if (b_inside_) {
            b_hold_ = 0;
        } else if (keep_b && in.Pressed(Key::Cancel) && !in.Pressed(Key::Confirm) && !a_button_) {
            b_hold_ = 30;
            std::printf("field: vehicle key B kept (the button %s, action %d)\n", b0 >= 0 ? "shown" : "held off",
                        chr_.player >= 0 && chr_.player < fc::kCharaMax ? chr_.c[static_cast<size_t>(chr_.player)].at(fc::kAction) : -1);
        } else if (b_hold_ > 0) {
            if (dir_now || in.Pressed(Key::Confirm)) {
                b_hold_ = 0;
                std::printf("field: vehicle key B dropped (another key)\n");
            } else if (waiting && standing_on && !a_button_) {
                b_hold_ = 0;
                b_inside_ = true;
                std::printf("field: vehicle key B = the confirm now\n");
            } else if (--b_hold_ == 0) {
                std::printf("field: vehicle key B dropped (time out)\n");
            }
        }
        if (b_inside_) chr_.ctl.trig |= 0x100020;
        if (b_inside_)
            std::printf("field: vehicle key B = the confirm at (%d,%d)\n", chr_.c[static_cast<size_t>(chr_.player)].at(fc::kCx),
                        chr_.c[static_cast<size_t>(chr_.player)].at(fc::kCy));
    }
    chr_.dc36 = events_vm_.SaveDisabled();  // (+0xdc31 is the records' own: ResetMapFlags, MAP_FLAGS_CHANGE 0x800)
    const bool load = chr_.ctl.c18 != chr_.ctl.c20 && (chr_.ctl.c20 >> 16) == 1;
    if (load) fx_kept_ = fx_fade_;  // (what the last frame kept; the load clears the block)
    const bool was_3d = view3d_.is_3d();
    {
        ModeHost h(*this, game);
        fm::Field f{mode_, chr_, trig_, events_vm_.VmState(), events_vm_.MenuFlags()};
        if (field_trace_) game.SetSoundOrders(&trace_snd_);
        msg_ticked_ = false;
        fm::FieldScene(h, f);
        game.SetSoundOrders(nullptr);
        // PARITY: ENHANCEMENT (Milestone 217, T155) the scene pause (SOUND_WAIT's jingle wait, MoveScenePause) runs without MoveMessage: the
        // open page's letters go on, one a tick, no key read (drawing only; the pause and the message state are the verified code's).
        // FFD_T155_CANARY=frozen: the old hold (block t155 must fail)
        static const bool frozen = [] { const char *c = std::getenv("FFD_T155_CANARY"); return c && !std::strcmp(c, "frozen"); }();
        if (!msg_ticked_ && !frozen && (chr_.ctl.c18 >> 16) == 6) RevealTick(game, false);
        events_vm_.words().map_name = mode_.b5b1;  // (one byte, FieldClass+0x5b1: MAP_NAME / WINDOW_CLOSE write it too)
    }
    if (chr_.ctl.c18 >= 0x20000) TraceFieldTick();
    else TraceSounds();  // (a map load's tick: its M line came before)
    if (battle_wipe_) {
        battle_wipe_ = false;
        StartEncounterBattle(game);
    }
    LogChipAnime();
    if (view3d_.is_3d() != was_3d)
        std::printf("field: view mode %s (oblique %d, zoom %d)\n", view3d_.is_3d() ? "3D" : "flat", view3d_.oblique(),
                    view3d_.zoom());
    chr_.ctl.trig = 0;
    a_button_ = b_inside_ = a_drop_ = false;
    StepFadeHold(load);
    SyncCharas();  // SelectedEvent may turn the selected chara (+0x60), the damage floors leave the records as is
}

// PARITY: ENHANCEMENT P9 (drawing only): the kept block is a full cover
bool FieldScene::FadeKept() const {
    const auto &w = fx_kept_.w;
    return w[0] != 0 && w[6] > 0 && w[5] >= w[6] && (w[3] != 0 || (w[4] & 0xff) == 0xff);
}

// Some scripts start their fade one to four ticks after the load (the instant black of a scene set up, then its fade-in), and the original
// shows the bare map meanwhile. The port keeps the cover it came in with until then, kFadeHold ticks at most.
// PARITY: ENHANCEMENT P9 (drawing only; the user's wish)
void FieldScene::StepFadeHold(bool load) {
    const auto &w = fx_fade_.w;
    if (load) fx_hold_ = FadeKept() ? kFadeHold + 1 : 0;
    else if (fx_hold_ > 0 && (--fx_hold_, w[0] != 0 && (w[2] == 1 || w[5] >= w[6]))) fx_hold_ = 0;
}

// PARITY: ENHANCEMENT test log (observer; FFD_COVER_LOG): the mode, the loads so far and the map, the fade block (state, type,
// mode, colour, counter, length, flash), then m / w / b / e / t = menu, message or choice, battle, an event, a load the sweep made
// (w: any message state DrawMessage draws, M182 -- state 4 before its choice opens was left out: a false "gap" of t83_check).
std::string FieldScene::CoverState() const {
    const auto &w = fx_fade_.w;
    char s[160];
    std::snprintf(s, sizeof s, "%x %x %d %d %d %d %d %08x %d %d %d %s%s%s%s%s.", static_cast<unsigned>(chr_.ctl.c18),
                  static_cast<unsigned>(chr_.ctl.c20), maps_loaded_, map_id_, w[0], w[2], w[3], static_cast<unsigned>(w[4]), w[5], w[6], w[8],
                  menu_.active() ? "m" : "", MessageBusy() || MsgShown() || SentenceShown() || choice_active_ || held_now_ ? "w" : "", battle_.active() ? "b" : "",
                  events_vm_.Running() ? "e" : "", test_load_ == maps_loaded_ ? "t" : "");
    std::string out = s + fill_log_;  // (T89 (b): FFD_FLASH_LOG's fills of the frame just drawn)
    if (menu_.active()) out += " menu:" + menu_.CoverText();  // (T108: the menu's page and fade level)
    fill_log_.clear();
    return out;
}

// T102 (a) (Milestone 185): the tick's SoundCtrlClass orders (GameCore::SetSoundOrders) as U lines after the tick's I (or M) line;
// emu_fieldtick.py compares them with the original's calls in the same tick. FFD_T102_CANARY=drop / double breaks one.
// PARITY: ENHANCEMENT test trace
void FieldScene::TraceSounds() {
    if (!field_trace_) return trace_snd_.clear();
    static const char *canary = std::getenv("FFD_T102_CANARY");
    static int seen = 0;
    for (const auto &o : trace_snd_) {
        const bool first_se = ++seen == 1;  // (the run's first order)
        if (first_se && canary && !std::strcmp(canary, "drop")) continue;
        std::fprintf(field_trace_, "U %d,%d,%d\n", o[0], o[1], o[2]);
        if (first_se && canary && !std::strcmp(canary, "double")) std::fprintf(field_trace_, "U %d,%d,%d\n", o[0], o[1], o[2]);
    }
    trace_snd_.clear();
}

// The field tick trace (Milestone 105; tools/parity/emu_fieldtick.py runs the original's SceneMain on it):
//   S <chapter> <map> <layer> <x> <y> <dir> <no encounters> <seed>      the first map load (New Game's records)
//   G <slot> <hex>                                                        instead: save.bin's slot image the game was loaded from
//   F <type> <index> <on>                                                --flag, after the first load
//   E <event id>                                                         --start-event, after the tick's SceneMain
//   J <item> <count>                                                     --item, after the first load
//   B <word>                                                             a script button pressed in the next tick's SceneMain
//   W <row>                                                              a list pick inside the next tick's SceneMain
//   M                                                                    a later map load (SceneMain's ModeInit tick)
//   I <tick> <KeyState> <KeyTrigger> <KeyRepeat>                         the tick's key words
//   T <tick> <+0xc18> <+0xc20> <map> <random f> <random word> <variables crc> | <stacks> | <charas> | <palettes> | <colours:
//     the fog's word +0xf9d0, +0x74 of the buttons [+0xfbe8], [+0xfbf0] and of the script buttons that copy it (Milestone 125)> |
//     <the shake record +0xda70, each layer's MAP_SCROLL velocity and accumulator (Milestone 132)>
//   V <offset in the variable region>:<value> ...                        the words that changed since the last tick
//   N <tick> <calls of the per-tick functions>
//   P <name>:<crc> ...                                                   GameClass's own records (GameRegions) when one changed: the
//                                                                        original's are compared at every tick (Milestone 116)
//   D <GameClass offset> <hex>                                           the same records handed over: after the --options, a battle,
//                                                                        a menu visit (what those change is not the field's)
//   C <GameClass offset> <hex>                                           the records of a new / loaded game, compared byte by byte
//   O <word>                                                             BattleClass +0x7dec after a battle
//   U <what>,<a>,<b>                                                     a sound order of the tick (TraceSounds, T102 (a))
// PARITY: ENHANCEMENT test trace (observer)
void FieldScene::TraceFieldTick() {
    if (!field_trace_) return;
    namespace fc = game::fieldchr;
    namespace fm = game::fieldmode;
    const auto crc = [](const uint8_t *p, size_t n) {
        uint32_t c = ~0u;
        for (size_t i = 0; i < n; ++i) {
            c ^= p[i];
            for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
        }
        return ~c;
    };
    const int t = field_trace_tick_++;
    // PARITY: ENHANCEMENT test tool (C1, Milestone 207): FFD_C1_SHOTS=<folder>:<t>,<t>,... -- the frame drawn after the traced tick t
    // as <folder>/c1_<t>.png (tools/c1/field_frame.py compares it with the original's draw calls of the same tick)
    if (static const char *const c1 = std::getenv("FFD_C1_SHOTS"); c1 && std::strchr(c1, ':')) {
        const std::string folder(c1, static_cast<size_t>(std::strrchr(c1, ':') - c1));
        const char *list = c1 + folder.size() + 1;
        for (const char *q = list; *q;) {
            char *end = nullptr;
            const long v = std::strtol(q, &end, 10);
            if (end == q) break;
            if (v == t) {
                char name[32];
                std::snprintf(name, sizeof name, "/c1_%06d.png", t);
                RequestC1Shot(folder + name);
            }
            q = *end ? end + 1 : end;
        }
    }
    int32_t rnd[31];
    int front = 0, rear = 0;
    GameRandState(rnd, &front, &rear);
    const auto &vars = events_vm_.vars();
    static constexpr unsigned kKeys[8] = {0x20004, 0x80100, 0x10010, 0x40040, 0x100020, 0, 0x200000, 0x400000};
    unsigned held = static_cast<unsigned>(chr_.ctl.keys);
    for (const unsigned k : kKeys)  // (s_ObservedKeyStates)
        if (static_cast<unsigned>(KeyWord(0)) & k) held |= k;
    std::fprintf(field_trace_, "I %d %x %x %x\n", t, held, static_cast<unsigned>(chr_.ctl.trig), static_cast<unsigned>(KeyWord(2)));
    TraceSounds();
    std::fprintf(field_trace_, "T %d %x %x %d %d %d %08x |", t, static_cast<unsigned>(chr_.ctl.c18),
                 static_cast<unsigned>(chr_.ctl.c20), chr_.dc10, front, rnd[front], crc(vars.m.data(), vars.m.size()));
    static std::array<uint8_t, fieldvar::kEnd - fieldvar::kBase> last{};
    std::string delta;
    for (size_t o = 0; o + 4 <= last.size(); o += 4) {
        int32_t now = 0, was = 0;
        std::memcpy(&now, &vars.m[o], 4);
        std::memcpy(&was, &last[o], 4);
        if (now != was) delta += " " + std::to_string(o) + ":" + std::to_string(now);
    }
    last = vars.m;
    const auto &vm = events_vm_.VmState();
    for (size_t i = 0; i < vm.counts.size(); ++i)
        if (vm.counts[i] > 0) {
            const auto &in = vm.stacks[i][static_cast<size_t>(vm.counts[i] - 1)];
            std::fprintf(field_trace_, " %zu:%d,%d,%d,%d", i, vm.counts[i], in.state, in.script, in.line);
        }
    std::fprintf(field_trace_, " |");
    static constexpr size_t kOff[] = {0x00, 0x08, 0x0c, 0x10, 0x14, 0x18, 0x1c, 0x30, 0x34, 0x38, 0x44, 0x48, 0x54, 0x58, 0x5c, 0x60, 0x68, 0x6c, 0x74, 0x78};
    for (size_t k = 0; k < static_cast<size_t>(fc::kCharaMax); ++k) {
        const fc::Chara &c = chr_.c[k];
        if (!(c.at(0x48) & 0x800)) continue;
        std::fprintf(field_trace_, " %zu:", k);
        for (size_t o : kOff) std::fprintf(field_trace_, "%s%d", o ? "," : "", c.at(o));
    }
    std::fprintf(field_trace_, " |%s | fog:%08x menu:%08x save:%08x", pal_.TraceText(0x2c).c_str(), view3d_.fog_word(),
                 static_cast<unsigned>(mode_.src.w74), static_cast<unsigned>(mode_.btn_f0.w74));
    for (size_t i = 0; i < mode_.btn.size(); ++i)
        if (mode_.btn_present[i] && mode_.btn_id[i] >= 0 && mode_.btn_sync[i])
            std::fprintf(field_trace_, " button%zu:%08x", i, static_cast<unsigned>(mode_.btn[i].w74));
    std::fprintf(field_trace_, " | shake:");
    for (size_t i = 0; i < 15; ++i) std::fprintf(field_trace_, "%s%d", i ? "," : "", fx_shake_.w[i]);
    for (size_t i = 0; i < scr_.rec.size(); ++i) {
        const game::fieldscr::Rec &r = scr_.rec[i];
        std::fprintf(field_trace_, " drift%zu:%d,%d,%d,%d", i, r.vel_x, r.vel_y, r.acc_x, r.acc_y);
    }
    // (T118, Milestone 203) each layer's scroll record +0x00 / +0x04 and +0x28 / +0x2c: the camera the drawn charas' screen places
    // come from (tools/t118/draw_check.py), compared with the original like every other part
    for (size_t i = 0; i < scr_.rec.size(); ++i) {
        const game::fieldscr::Rec &r = scr_.rec[i];
        std::fprintf(field_trace_, " cam%zu:%d,%d,%d,%d", i, r.pos_x, r.pos_y, r.cur_x, r.cur_y);
    }
    // (T89 (b), Milestone 180) the fade / flash block FieldClass+0x1c..+0x40: what every FADE / FLASH / map-change cover draws
    std::fprintf(field_trace_, " | fade:");
    for (size_t i = 0; i < 9; ++i) std::fprintf(field_trace_, "%s%d", i ? "," : "", fx_fade_.w[i]);
    static constexpr fm::Fn kPerTick[] = {fm::kCheckRangeEvent, fm::kMoveEvent, fm::kMoveChara, fm::kMoveMessage, fm::kMoveSentence,
                                          fm::kMoveShake, fm::kMoveScroll, fm::kMoveFar, fm::kMoveBGLayerAnime, fm::kMoveFade,
                                          fm::kMoveEffect, fm::kPaletteExec, fm::kMoveOblique, fm::kMoveMapZoom, fm::kMovePlayer};
    std::fprintf(field_trace_, "\nV%s\nN %d", delta.c_str(), t);
    for (fm::Fn f : kPerTick) std::fprintf(field_trace_, " %d", call_count_[static_cast<size_t>(f)]);
    std::fprintf(field_trace_, " %d\n", anime_execs_);
    call_count_.fill(0);
    anime_execs_ = 0;
    std::string now;
    for (const GameRegion &r : GameRegions()) {
        char b[48];
        std::snprintf(b, sizeof b, " %s:%08x", r.name, crc(r.data.data(), r.data.size()));
        now += b;
    }
    if (now != trace_regions_) {
        std::fprintf(field_trace_, "P%s\n", (trace_regions_ = now).c_str());
        static const bool bytes = std::getenv("FFD_FIELD_TRACE_BYTES") != nullptr;  // (which bytes differ, not only that some do)
        if (bytes) TraceHandOver('C');
    }
    std::fflush(field_trace_);
}

// The party, the bags, the gil, what the party knows and the member records at their GameClass offsets (the members' names, the
// Java side's, are left out).
// PARITY: ENHANCEMENT test trace (observer)
std::vector<FieldScene::GameRegion> FieldScene::GameRegions() const {
    std::vector<GameRegion> out;
    const auto add = [&](const char *name, uint32_t off, const void *p, size_t n) {
        const uint8_t *b = static_cast<const uint8_t *>(p);
        out.push_back({name, off, std::vector<uint8_t>(b, b + n)});
    };
    const party::Table t = events_vm_.PartyTable();
    const auto &inv = events_vm_.inventory();
    add("party", 0x21424, t.party, 4);
    add("slots", 0x21428, t.slots, 0x60);
    add("gil", 0x21488, inv.money.data(), 12);
    add("magic", 0x21494, inv.magic.data(), 96);
    add("ability", 0x214f4, inv.ability.data(), 48);
    add("jobs", 0x21524, inv.jobs.data(), 3);
    add("entry", 0x2172c, t.entry, 3);
    add("bag", 0x21730, &inv.bag, 4);
    add("counts", 0x21734, inv.count.data(), sizeof inv.count);
    add("order", 0x23534, inv.order.data(), sizeof inv.order);
    add("memory", 0x4deb4, inv.memory.data(), 20);
    std::vector<uint8_t> m;
    for (const ability::MemberImage &r : battle_.records()) {
        m.insert(m.end(), 0x30, 0);
        m.insert(m.end(), r.begin() + 0x30, r.end());
    }
    out.push_back({"members", 0x1a180, std::move(m)});
    return out;
}

// PARITY: ENHANCEMENT test trace: the D lines
void FieldScene::TraceHandOver(char tag) const {
    if (!field_trace_) return;
    for (const GameRegion &r : GameRegions()) {
        std::fprintf(field_trace_, "%c %#x ", tag, r.off);
        for (uint8_t b : r.data) std::fprintf(field_trace_, "%02x", b);
        std::fprintf(field_trace_, "\n");
    }
}

// PARITY: GLUE-ADAPTER SetMapChange -> SceneMain's UpdateMode (VERIFIED) + ModeInit (VERIFIED, game/field_mode.cpp) for a map
// load: the request `mode` with LoadMap's arguments +0xc50..+0xc64, then the reset / LoadMap / SetVariable(0,
// field_constant +0x27, sub mode) / main_main request. Returns the port's LoadMap result.
bool FieldScene::RunModeInit(GameCore &game, int32_t mode, int map, int layer, int x, int y, int dir, bool keep) {
    namespace fm = game::fieldmode;
    game_ = &game;
    mode_.c50 = {map, layer, x, y, dir};
    mode_.c64 = keep ? 1 : 0;
    chr_.ctl.c20 = mode;
    mode_load_ok_ = false;
    {
        ModeHost h(*this, game);
        fm::Field f{mode_, chr_, trig_, events_vm_.VmState(), events_vm_.MenuFlags()};
        if (chr_.ctl.c18 != chr_.ctl.c20) fm::UpdateMode(h, f);
        if (field_trace_) game.SetSoundOrders(&trace_snd_);  // (T102 (a): the first map's ModeInit is emu_fieldtick's first tick)
        fm::ModeInit(h, f);
        game.SetSoundOrders(nullptr);
        TraceSounds();
    }
    return mode_load_ok_;
}

// PARITY: GLUE-ADAPTER FieldClass::SetControlMember @ 0x3bd944 (VERIFIED, game/field_player.cpp) on the player record:
// LoadMap @ 0x3b2240, ModeMenuPause @ 0x3b3484, SetPartyMember @ 0x3bd3c4 and InitControlMember call it.
void FieldScene::ApplyControlMember(int pos) {
    if (!chr_.fconst) return;
    CharaHost h(*this, chr_);
    game::fieldchr::SetControlMember(h, chr_, pos);
    SyncCharas();
}

// PARITY: GLUE-ADAPTER FieldClass::InitControlMember (VERIFIED; PARTY_INFO_SWAP)
void FieldScene::ScriptInitControlMember() {
    if (!chr_.fconst) return;
    CharaHost h(*this, chr_);
    game::fieldchr::InitControlMember(h, chr_);
    SyncCharas();
}

// PARITY: GLUE-ADAPTER the VERIFIED GetLayerOfPosition (the route report)
int FieldScene::LayerOfPosition(int layer, int x, int y) const {
    if (!chr_.fconst) return layer;
    CharaHost h(const_cast<FieldScene &>(*this), chr_);
    return game::fieldchr::GetLayerOfPosition(h, chr_, layer, x, y);
}

// PARITY: GLUE-ADAPTER the VERIFIED CheckMovePass (logs)
int FieldScene::CheckMovePass(int layer, int x, int y, int dx, int dy) const {
    if (!chr_.fconst) return kMoveBlocked;
    CharaHost h(const_cast<FieldScene &>(*this), chr_);
    return game::fieldchr::CheckMovePass(h, chr_, chr_.player, layer, x, y, dx, dy);
}

// PARITY: GLUE-ADAPTER the verified FieldClass::MoveMainProcess @ 0x3b43c4 (game/field_tick.cpp) on the port's field (ModeMain's
// call; not while the port's battle runs: the original's main mode is then the battle pause). GameClass::KeyState's
// d-pad bits (GameClass+0x17544: 0x10000 left, 0x20000 up, 0x40000 right, 0x80000 down) come from the pad, or the
// touch direction (MoveMainProcess's slide pad path writes the same bits on Android); +0xe468 / +0xe46c are the
// event VM's variables 5:5 / 5:7 (read before, written back after the countdown).
void FieldScene::MoveMainProcessLive(GameCore &game, game::fieldmode::Host &host) {
    namespace fc = game::fieldchr;
    namespace fm = game::fieldmode;
    if (battle_.active() || !chr_.fconst) return;
    fx_fade_prev_ = fx_fade_;  // (the fade block the last tick drew: the draw interpolates its fill)
    SetCharaMap();
    PadInput &in = game.input();
    int32_t keys = 0;
    if (in.Held(Key::Left)) keys |= 0x10000;
    if (in.Held(Key::Up)) keys |= 0x20000;
    if (in.Held(Key::Right)) keys |= 0x40000;
    if (in.Held(Key::Down)) keys |= 0x80000;
    if (t47_now_) keys = 0;  // (T47: the player stands this tick; the facing stays)
    int tdx = 0, tdy = 0;
    if (!keys && !t47_now_ && TouchDirection(game, &tdx, &tdy))
        keys = tdy < 0 ? 0x20000 : tdy > 0 ? 0x80000 : tdx < 0 ? 0x10000 : 0x40000;
    fc::State::Ctl &t = chr_.ctl;
    t.keys = keys;
    t.e468 = events_vm_.ControlLock();
    t.e46c = events_vm_.UiSuspend();
    // PARITY: ENHANCEMENT T3 (Milestone 146) the dash: between two cells the player's speed word (+0x30, or +0xb8 where +0x30 is -1 / -2:
    // the d-pad walk's SetCharaCommand reads it, SetCharaAction turns it into the cell's ticks +0x68) is lent the dash speed for this tick
    // and given back after it, so a cell is walked whole at one speed and a script finds the original's words. Verified code unchanged.
    fc::Chara *pl = chr_.player >= 0 && chr_.player < fc::kCharaMax ? &chr_.c[static_cast<size_t>(chr_.player)] : nullptr;
    const int32_t s30 = pl ? pl->at(0x30) : 0, sb8 = pl ? pl->at(0xb8) : 0;
    dash_now_ = pl && pl->at(fc::kW44) >= pl->at(fc::kW68) ? DashSpeed(game) : -1;
    if (dash_now_ >= 0) {
        dash_walk_ = chr_.fconst[0x37 + (static_cast<uint32_t>(s30) >= 0xfffffffeu ? sb8 : s30)];
        (static_cast<uint32_t>(s30) >= 0xfffffffeu ? pl->at(0xb8) : pl->at(0x30)) = dash_now_;
    }
    {
        fm::Field f{mode_, chr_, trig_, events_vm_.VmState(), events_vm_.MenuFlags()};
        fm::MoveMainProcess(host, f);
    }
    if (dash_now_ >= 0) {
        if (pl->at(0x30) == dash_now_) pl->at(0x30) = s30;
        if (pl->at(0xb8) == dash_now_) pl->at(0xb8) = sb8;
    }
    // ENHANCEMENT check (Milestone 178, PHASE2.md T85): FFD_SPEED_LOG prints the player's cell, speed words and the cell's ticks each tick
    // (tools/check_t85.py compares the walk before boarding a vehicle with the walk after getting off).
    if (static const char *slog = std::getenv("FFD_SPEED_LOG"); slog && pl)
        std::printf("speed: tick %llu map %d cell %d,%d s30 %d sb8 %d len %d at %d act %d dash %d 3d %d\n",
                    static_cast<unsigned long long>(game.ticks()), mode_.c50[0], pl->at(fc::kCx), pl->at(fc::kCy), pl->at(0x30), pl->at(0xb8),
                    pl->at(fc::kW68), pl->at(fc::kW44), pl->at(fc::kAction), dash_now_, view3d_.is_3d() ? 1 : 0);
    dash_now_ = -1;
    events_vm_.SetControlLock(t.e468);
    events_vm_.SetUiSuspend(t.e46c);
    SyncCharas();
    // The logs (GLUE): record transitions. FFD_TRACE_CHARA=1 prints every changed state / action word.
    static const bool trace = std::getenv("FFD_TRACE_CHARA") != nullptr;
    if (trace)
        for (size_t k = 0; k < rec_log_.size(); ++k) {
            const fc::Chara &r = chr_.c[k];
            const RecLog &o = rec_log_[k];
            if (r.at(fc::kState) != o.state || r.at(fc::kAction) != o.action)
                std::printf("trace: tick %llu chara slot %zu id %d state %d -> %d action %d -> %d w44 %d/%d anim %d\n",
                            static_cast<unsigned long long>(game.ticks()), k, r.at(fc::kId), o.state,
                            r.at(fc::kState), o.action, r.at(fc::kAction), r.at(fc::kW44), r.at(fc::kW68),
                            r.at(0x1c));
        }
    for (const Chara &c : charas_) {
        if (c.rec < 0) continue;
        const RecLog &o = rec_log_[static_cast<size_t>(c.rec)];
        const fc::Chara &r = chr_.c[static_cast<size_t>(c.rec)];
        if (o.state == 4 && r.at(fc::kState) != 4)
            std::printf("chara: %d done at (%d,%d) facing %s\n", c.id, c.cx, c.cy, DirName(c.dir));
        // An action-pose command (CommandToAction 5: 0x40..0x44) consumed from the event list since the last tick.
        if (r.at(fc::kState) == 4) {
            const int32_t *cmds = fc::GetCharaCommands(chr_, c.rec);
            for (int32_t i = o.state == 4 ? o.cmd_i : 0; i < r.at(fc::kCmdI) && i < 32; ++i)
                if (fc::CommandToAction(cmds[i]) == 5) std::printf("chara: %d action pose %d\n", c.id, c.anim_id);
        }
        if (c.player && r.at(fc::kAction) == 2 && r.at(fc::kW44) == r.at(fc::kW68) &&
            (o.action != 2 || o.w44 < r.at(fc::kW44))) {
            ++steps_;
            std::printf("field: hero at (%d,%d) step %d tick %llu\n", c.cx, c.cy, steps_,
                        static_cast<unsigned long long>(game.ticks()));
        }
    }
    // "field: blocked": a held direction the player record could not walk (the verified CheckMovePass names
    // the cause), once per push.
    const fc::Chara &p = chr_.c[static_cast<size_t>(chr_.player)];
    if (!keys || p.at(fc::kState) != 3 || events_vm_.Running() || t.e468 > 0 || t.fbd0 < 0x10) {
        block_logged_ = false;
    } else if (!HeroMoving() && !block_logged_) {
        // MoveCharaControl's KeyState order: up, down, left, right.
        const int dy = (keys & 0x20000) ? -1 : (keys & 0x80000) ? 1 : 0;
        const int dx = dy ? 0 : (keys & 0x10000) ? -1 : 1;
        const int pass = CheckMovePass(p.at(fc::kLayer), p.at(fc::kCx), p.at(fc::kCy), dx, dy);
        if (pass != kMovePass) {
            const Dir d = dy < 0 ? Dir::Up : dy > 0 ? Dir::Down : dx < 0 ? Dir::Left : Dir::Right;
            std::printf("field: blocked %s at (%d,%d) layer %d (%s)\n", DirName(d), p.at(fc::kCx), p.at(fc::kCy),
                        p.at(fc::kLayer), pass == kMoveBlockedChara ? "chara" : "terrain");
            block_logged_ = true;
        }
    }
    // The words the next tick's logs compare with (the event VM's CHARA_ACTION starts a list before MoveChara).
    for (size_t k = 0; k < rec_log_.size(); ++k) {
        const fc::Chara &r = chr_.c[k];
        rec_log_[k] = {r.at(fc::kState), r.at(fc::kAction), r.at(fc::kW44), r.at(0x70), r.at(fc::kCmdI)};
    }
}

// ---------------------------------------------------------------------------
// EventHost

// PARITY: GLUE-ADAPTER the live host of the verified message window (game/field_msg.cpp): the port's text tables
// (ExpandTokens / ToFontText), the bitmap font's advances as the MtxFont glyph widths, the pad as
// GameClass::KeyTrigger (no touch input), and the port's drawing of the window parts.
struct FieldScene::MsgHost : game::fieldmsg::Host {
    FieldScene &f;
    GameCore *g;
    game::fieldmsg::Touch touch;
    struct LiveFont : font::Font {
        int32_t w = render::BitmapFont::kCellW * kMsgScale;
        int32_t other = 0;
        const int32_t *Glyph(int32_t c) override {  // (c: the character's UTF-8 bytes, the first one lowest)
            if (!render::langfont::Active()) return &w;
            char s[5] = {static_cast<char>(c), static_cast<char>(c >> 8), static_cast<char>(c >> 16), static_cast<char>(c >> 24), 0};
            other = render::BitmapFont::TextWidth(s, 1) * kMsgScale;
            return other = other > 0 ? other + kMsgScale : 0, &other;
        }
    } fnt;
    MsgHost(FieldScene &scene, GameCore *game) : f(scene), g(game) {
        // GameClass::SetLanguageType @ 0x3d6758: language 0..5 -> MtxFont +0xa0 locale 0 / 1 / 2 / 6 / 7 / 8.
        static constexpr int32_t kFont[6] = {0, 1, 2, 6, 7, 8};
        const int32_t l = Language();
        fnt.language = l >= 0 && l < 6 ? kFont[l] : 1;
    }
    fs::Language Lang() const { return g ? g->assets().language : fs::Language::English; }
    std::string MessageData(int32_t src, int32_t id) override { return src ? SystemMessage(id) : f.MessageText(id); }
    std::string MessageNameData(int32_t src, int32_t id) override {
        return src ? std::string() : ToFontText(f.ExpandTokens(f.messages_.Speaker(id, Lang())));
    }
    std::string MessageData(int32_t id) override { return f.MessageText(id); }
    std::string SystemMessage(int32_t id) override {  // [GameClass+0x4de00]: system_message.dat section 0
        return g ? ToFontText(f.ExpandTokens(g->assets().messages.Get(0, id, Lang()))) : std::string();
    }
    font::Font &Font() override { return fnt; }
    void SetFontSize(int32_t) override {}
    int32_t Language() override { return static_cast<int32_t>(Lang()); }
    // GameClass::KeyTrigger masks (GAMEPAD.md): 0x100000 OK, 0x20000 / 0x80000 / 0x10000 / 0x40000 up / down /
    // left / right, 0x400000 cancel, 1 the pause key; the digit bits have no pad key.
    bool KeyTrigger(int32_t mask) override {
        if (!g || keys_taken) return false;
        PadInput &in = g->input();
        return ((mask & 0x100000) && in.Pressed(Key::Confirm)) || ((mask & 0x20000) && in.Pressed(Key::Up)) ||
               ((mask & 0x80000) && in.Pressed(Key::Down)) || ((mask & 0x10000) && in.Pressed(Key::Left)) ||
               ((mask & 0x40000) && in.Pressed(Key::Right)) || ((mask & 0x400000) && in.Pressed(Key::Cancel)) ||
               ((mask & 1) && in.Pressed(Key::Start));
    }
    game::fieldmsg::Touch &TouchInfo() override { return touch; }
    bool keys_taken = false;  // T17: this tick's key completed the typed page (ENHANCEMENT)
    void OrAppFlags(uint32_t) override {}
    void AddTrigger(int32_t kind, int32_t value) override { f.AddTrigger(kind, value); }
    void SetTriggerSelectEnd(int32_t row) override { f.AddTrigger(game::fieldtrig::kSelectEnd, row); }
    int32_t StringWidth(const game::fieldmsg::Line &s) override {
        return s ? render::BitmapFont::TextWidth(*s, kMsgScale) : 0;
    }
    bool SelectExists() override { return f.choice_active_; }
    void SelectBuild(const game::fieldmsg::SelectList &l) override {
        f.choice_list_ = l;
        f.choice_labels_.clear();
        for (const game::fieldmsg::Line &x : l.labels) f.choice_labels_.push_back(x.value_or(""));
    }
    // MenuWidget::Update stand-in (the list widget is not ported): +0x40 / +0x44 = 1 and +0x48 = the row once
    // a row is picked (Cancel picks the cancel row when IsSelectReturnEnabled; see TickChoice).
    Update upd;
    Update SelectUpdate() override { return upd; }
    // The window parts (FieldClass::DrawMessageName @ 0x3c52ac / DrawMessageText @ 0x3c53d4 / DrawIcon 0x95).
    void DrawMessageName(int32_t x, int32_t y) override;
    void DrawMessageText(int32_t x, int32_t y) override;
    void DrawIcon(int32_t, float x, float y, int32_t, int32_t, int32_t, int32_t) override;
};

// PARITY: GLUE-ADAPTER the live host of the verified SENTENCE blocks (game/field_sentence.cpp): the port's text tables,
// the bitmap font's advances as the MtxFont glyph widths, the pad as GameClass::KeyTrigger (no touch input),
// GameClass+0x19fe0 = the chapter, FieldClass+0xdc10 = the map, and the port's drawing (the box clips whole lines;
// GameClass::DrawString's align 9 / 0xa / 0xc = left / centre / right of x, top at y).
namespace {
void MsgWindow(GameCore &game, float x, float y, float w, float h);
}  // namespace

// PARITY: GLUE-ADAPTER the VERIFIED SENTENCE code's outside calls and the port's font
struct FieldScene::SentHost : game::fieldsent::Host {
    FieldScene &f;
    GameCore *g;
    MsgHost msg;
    int32_t color = 0xffffff;
    int32_t clip_y = 0, clip_h = 0x7fffffff;
    SentHost(FieldScene &scene, GameCore *game) : f(scene), g(game), msg(scene, game) {}
    std::string MessageData(int32_t id) override { return f.MessageText(id); }
    font::Font &Font() override { return msg.Font(); }
    int32_t Language() override { return msg.Language(); }
    int32_t Scenario() override { return f.events_vm_.chapter(); }
    int32_t MapNo() override { return f.map_id_; }
    bool HasAltFont() override { return true; }
    void SetAltFontSize(int32_t) override {}
    bool KeyTrigger(int32_t mask) override { return msg.KeyTrigger(mask); }
    bool TouchPress() override { return false; }
    void AddTrigger(int32_t kind, int32_t value) override { f.AddTrigger(kind, value); }
    void DrawWindow(int32_t x, int32_t y, int32_t w, int32_t h, int32_t) override {
        const imode::FrameScreen screen("sentence");
        if (g) MsgWindow(*g, static_cast<float>(x), static_cast<float>(y), static_cast<float>(w), static_cast<float>(h));
        box = {x, y, w, h}, box_text = true;
    }
    // PARITY: ENHANCEMENT (M153) the window's room for the port's wider font: when the first line after the window would stand closer than
    // 6 i-mode px to its frame (scenario 15's adamantite count: "0 adamantite" in the verified 128-wide window), the box is drawn again over it,
    // grown to hold that line with the room on every side (the verified rectangle stays inside it).
    std::array<int32_t, 4> box{};
    bool box_text = false;
    void RoomFor(float tx, int32_t ty, int tw, int th) {
        if (!std::exchange(box_text, false) || !g) return;
        constexpr int kRoom = 12, kRoomX = 20;  // (the 3-line frame and 3 i-mode px above / below, 6 + the shadow at the sides: M155)
        const int x0 = std::min(box[0], static_cast<int>(std::floor(tx)) - kRoomX);
        int y0 = std::min(box[1], ty - kRoom);
        const int x1 = std::max(box[0] + box[2], static_cast<int>(std::floor(tx)) + tw + kRoomX);
        int y1 = std::max(box[1] + box[3], ty + th + kRoom - 4);
        // T39 (Milestone 158): the line centred up and down -- the same room above its cell ("Ag": cap top .. descender bottom) as below,
        // the box only grows (the verified rectangle stays inside). FFD_TEXTROOM_CANARY=vcentre: as before.
        int cl = 0, ct = 0, cr = 0, cb = 0;
        if (!textroom::Canary("vcentre") && render::BitmapFont::InkBox("Ag", &cl, &ct, &cr, &cb)) {
            const int top = ty + ct * kMsgScale, bottom = ty + (cb + 1) * kMsgScale, above = top - y0, below = y1 - bottom;
            if (above < below) y0 = top - below;
            else y1 = bottom + above;
        }
        if (x0 == box[0] && y0 == box[1] && x1 == box[0] + box[2] && y1 == box[1] + box[3]) return;
        const imode::FrameScreen screen("sentence");
        MsgWindow(*g, static_cast<float>(x0), static_cast<float>(y0), static_cast<float>(x1 - x0), static_cast<float>(y1 - y0));
    }
    void SetScissor(int32_t, int32_t y, int32_t, int32_t h) override {
        clip_y = y;
        clip_h = h;
    }
    void ResetScissor() override {
        clip_y = 0;
        clip_h = 0x7fffffff;
    }
    int32_t GetColor(int32_t r, int32_t gg, int32_t b, int32_t a) override {
        return static_cast<int32_t>((static_cast<uint32_t>(a & 0xff) << 24) | ((r & 0xff) << 16) | ((gg & 0xff) << 8) | (b & 0xff));
    }
    void SetColor(int32_t c) override { color = c; }
    std::vector<std::pair<std::string, int32_t>> *taken = nullptr;  // (T181: the lines and their colours, not drawn)
    std::vector<PanelLine> *panel = nullptr;  // (T176: the lines at the screen's top go into the panel's window)
    void DrawString(const game::fieldsent::Line &s, int32_t x, int32_t y, int32_t align) override {
        if (taken) return taken->emplace_back(s ? *s : std::string(), color), void();
        if (!g || !s || s->empty()) return;
        if (panel && y < 64) {
            for (const PanelLine &l : *panel)  // (the counters' events say their line again every 4 ticks: several at one place, the last one counts)
                if (l.x == x && l.y == y) {
                    panel->erase(panel->begin() + (&l - panel->data()));
                    break;
                }
            panel->push_back({*s, x, y, align, color});
            return;
        }
        const int th = render::BitmapFont::kCellH * kMsgScale;
        if (y + th / 2 < clip_y || y + th / 2 > clip_y + clip_h) return;
        const render::Viewport &v = g->view();
        const int tw = render::BitmapFont::TextWidth(*s, kMsgScale);
        float dx = static_cast<float>(x);
        if (align & 2) dx -= static_cast<float>(tw) * 0.5f;
        else if (align & 4) dx -= static_cast<float>(tw);
        // PARITY: ENHANCEMENT the pixel font is wider than the original's: two columns of the staff roll (two centred texts
        // at the same height) keep 4 pixels clear on both sides of the line between them.
        if (align & 2) {
            const game::fieldsent::Slot *me = nullptr;
            for (const game::fieldsent::Slot &t : f.sent_.slots)
                if (t.state != 0 && t.align == 0 && t.x + t.w / 2 == x && y >= t.y && y < t.y + std::max(t.count, 1) * (0x14 + t.spacing)) me = &t;
            for (const game::fieldsent::Slot &t : f.sent_.slots) {
                const int other = t.x + t.w / 2;
                if (!me || t.state == 0 || t.align != 0 || t.y != me->y || other == x || t.w != me->w) continue;
                const float mid = static_cast<float>(x + other) * 0.5f;
                dx = x < other ? std::min(dx, mid - 4.f - static_cast<float>(tw)) : std::max(dx, mid + 4.f);
            }
        }
        const render::Color c{static_cast<float>((color >> 16) & 0xff) / 255.f, static_cast<float>((color >> 8) & 0xff) / 255.f,
                              static_cast<float>(color & 0xff) / 255.f, 1.f};
        RoomFor(dx, y, tw, th);
        g->assets().font.Draw(*s, std::floor(v.safe_x + dx), std::floor(v.safe_y + static_cast<float>(y)), kMsgScale, c,
                              {0.f, 0.f, 0.f, 0.f});
    }
};

// PARITY: GLUE-ADAPTER field_constant.dat's message window bytes
game::fieldmsg::Const FieldScene::MsgConst() const {
    game::fieldmsg::Const k;
    k.blink_mask = field_const_.msg_blink_mask;
    k.key_delay = field_const_.msg_key_delay;
    k.scroll_ticks = field_const_.msg_scroll_ticks;
    k.instant = field_const_.msg_instant;
    k.page_lines = field_const_.msg_page_lines;
    return k;
}

// FieldClass::SetMessage @ 0x3c45bc (VERIFIED, game/field_msg.cpp).
// PARITY: GLUE-ADAPTER log line
void FieldScene::ScriptMessage(const MessageArgs &a) {
    ++msg_serial_;  // (T17's reveal starts again)
    MsgHost h(*this, game_);
    game::fieldmsg::SetMessage(h, MsgConst(), msg_, a.src, a.id, a.pos, a.auto_ticks, a.speed, a.align, a.flags,
                               a.speed_const, a.keep);
    std::string one;  // the lines rejoined (a wrapped line keeps the space it broke at)
    for (const game::fieldmsg::Line &l : msg_.lines) {
        if (!one.empty() && one.back() != ' ') one += ' ';
        one += l.value_or("");
    }
    const std::string name = msg_.name.value_or("");
    std::printf("message: #%d %s%s\"%s\"\n", a.id, name.c_str(), name.empty() ? "" : ": ", one.c_str());
}

// PARITY: GLUE-ADAPTER forwarder: SetMessageNextMode(0) (the window words are MoveScriptMain's: VERIFIED, emu_script)
void FieldScene::ScriptWindowClose() {
    game::fieldmsg::SetMessageNextMode(msg_, 0);
}

// FieldClass::ScriptSentence @ 0x3c662c (VERIFIED, game/field_sentence.cpp); MoveScript waits when the slot's
// +0x44 bit 0 is set.
// PARITY: GLUE-ADAPTER log line
bool FieldScene::ScriptSentence(const uint8_t *line) {
    SentHost h(*this, game_);
    const int32_t slot = game::fieldsent::ScriptSentence(h, sent_, line);
    const int id = static_cast<int16_t>(static_cast<uint16_t>((line[1] << 8) | line[2]));
    if (slot < 0) {
        std::printf("sentence: #%d: all 16 slots busy\n", id);
        return false;
    }
    const game::fieldsent::Slot &t = sent_.slots[static_cast<size_t>(slot)];
    std::string one;
    if (sent_.lines[static_cast<size_t>(slot)])
        for (const game::fieldsent::Line &l : *sent_.lines[static_cast<size_t>(slot)]) one += (one.empty() ? "" : " ") + l.value_or("");
    std::printf("sentence: #%d slot %d (in %d, hold %d%s, out %d, mode %d, %d lines) \"%s\"\n", id, slot, t.fade_in,
                t.hold, t.hold == 0 ? " = key" : "", t.fade_out, t.mode, t.count, one.c_str());
    return (t.flags & 1) != 0;
}

// PARITY: ENHANCEMENT the pad's Start (M171): an event waits on KEY_INPUT (its wait block's kind 2, MoveScript 0x3d42e4)
bool FieldScene::KeyInputWaiting() const {
    static const bool canary = std::getenv("FFD_T55_CANARY") != nullptr;  // (block t55c: Start pauses there again)
    if (canary) return false;
    for (const auto &w : events_vm_.VmState().waits)
        if (w.kind == 2) return true;
    return false;
}

// PARITY: GLUE-ADAPTER any SENTENCE slot on screen
bool FieldScene::SentenceShown() const {
    for (const game::fieldsent::Slot &t : sent_.slots)
        if (t.state != 0) return true;
    return false;
}

// PARITY: GLUE-ADAPTER the verified MoveScript FADE / FLASH / SHAKE handlers (game/field_fx.cpp) on the scene's
// fade block / shake record; the shake's offsets go to the scroll / trigger / draw words at once.
void FieldScene::ScriptFx(const uint8_t *line, int32_t wait[6]) {
    FxHost h(*this);
    game::fieldfx::MoveScriptFx(h, fx_shake_, fx_fade_, line, wait);
    SyncShake();
    const auto &w = fx_shake_.w;
    if (line[0] == 0x2c)
        std::printf("field: shake mode %d wave %d length %d x %d/%d y %d/%d%s\n", w[0], w[1], w[5], w[8], w[10], w[9],
                    w[11], wait[0] == 1 ? " (waits)" : "");
    else if (line[0] == 0x2b)
        std::printf("field: flash colour %08x count %d (waits)\n", static_cast<unsigned>(fx_fade_.w[7]), fx_fade_.w[8]);
    else
        std::printf("field: fade type %d mode %d colour %08x length %d%s\n", fx_fade_.w[2], fx_fade_.w[3],
                    static_cast<unsigned>(fx_fade_.w[4]), fx_fade_.w[6], wait[0] == 1 ? " (waits)" : "");
}

// The main mode is always the field's 3 here: no GameClass::ModeChange / SetWipe.
// PARITY: GLUE-ADAPTER FieldClass::SetMapChangeSelect (VERIFIED fieldload::SetMapChangeSelect): LoadMap's arguments and the mode
// request, taken by the next tick's RunModeInit
void FieldScene::ScriptMapChange(int map_id, int layer, int x, int y, int dir) {
    MapChangeLive h;
    game::fieldload::SetMapChangeSelect(h, pending_.change, map_id, layer, x, y, dir);
    pending_.active = true;
    mode_.c50 = {pending_.change.w[0], pending_.change.w[1], pending_.change.w[2], pending_.change.w[3], pending_.change.w[4]};
    mode_.c64 = pending_.change.w[5];
    chr_.ctl.c20 = pending_.change.mode;  // the next SceneMain: UpdateMode -> ModeInit
    std::printf("field: SetMapChange map %d layer %d (%d,%d) dir %d (from map %d)\n", map_id, layer, x, y, dir,
                map_id_);
}

// PARITY: GLUE-ADAPTER the verified handlers' SoundCtrlClass calls -> the verified sound control (Milestone 107)
void FieldScene::ScriptSound(int op, int id, int arg) {
    if (!game_) return;
    if (op == kOpBgmFade) {
        game_->FadeBgm(id, arg);
        return;
    }
    if (op == kOpBgmPlay) game_->PlayBgm(id);
    else if (op == kOpSePlay) game_->PlayScriptSe(id, events_vm_.running_id(), id == 8 && static_cast<uint32_t>(events_vm_.GetVariable(5, 1)) <= 1);  // (T145)
    else if (op == kOpSeStop) game_->PlaySe(0);
    else if (op == kOpBgmStop) game_->PlayBgm(0);
    else if (op == kOpJinglePlay) game_->PlayJingle(id);
}

// MoveScript YES_NO @ 0x3d3b64: SetMessageYesNo, SetDivergeInfo(0, init, 2, ret), SetDivergeParam x 3,
// StartMessageSelect (all VERIFIED, game/field_msg.cpp).
// PARITY: GLUE-ADAPTER the verified YES_NO handler's calls (game/field_script.cpp) -> the verified message functions
void FieldScene::ScriptYesNo(int src, int id, int pos, int init, int ret, const std::vector<int> &lines) {
    MsgHost h(*this, game_);
    namespace fm = game::fieldmsg;
    fm::SetMessageYesNo(h, MsgConst(), msg_, src, id, pos);
    fm::SetDivergeInfo(msg_, 0, init, 2, ret);
    for (int i = 0; i < 3 && static_cast<size_t>(i) < lines.size(); ++i) fm::SetDivergeParam(msg_, i, 0, lines[static_cast<size_t>(i)]);
    StartChoice();
}

// MoveScript DIVERGE @ 0x3d3c30: SetMessageDiverge(pos), SetDivergeInfo(1, 0, n, ret), the rows and the cancel
// row (n, -1, next line), StartMessageSelect.
// PARITY: GLUE-ADAPTER the verified DIVERGE handler's calls (game/field_script.cpp) -> the verified message functions
void FieldScene::ScriptDiverge(int pos, int ret, const std::vector<int> &labels, const std::vector<int> &lines) {
    namespace fm = game::fieldmsg;
    const int n = static_cast<int>(labels.size());
    fm::SetMessageDiverge(msg_, pos);
    fm::SetDivergeInfo(msg_, 1, 0, n, ret);
    for (int i = 0; i < n; ++i) fm::SetDivergeParam(msg_, i, labels[static_cast<size_t>(i)], lines[static_cast<size_t>(i)]);
    fm::SetDivergeParam(msg_, n, -1, lines.empty() ? 0 : lines.back());
    StartChoice();
}

// FieldClass::StartMessageSelect @ 0x3c490c (VERIFIED) builds the list; the cursor is the port's stand-in
// for the unported MenuWidget.
// PARITY: GLUE-ADAPTER the VERIFIED StartMessageSelect's list for the pad UI
void FieldScene::StartChoice() {
    MsgHost h(*this, game_);
    if (!game::fieldmsg::StartMessageSelect(h, msg_, &choice_list_)) return;
    choice_cursor_ = 0, choice_top_ = 0;
    choice_cancel_ = msg_.sel_count;
    choice_active_ = true;
    std::string q;
    for (const game::fieldmsg::Line &l : msg_.lines) q += (q.empty() || q.back() == ' ' ? "" : " ") + l.value_or("");
    std::printf("choice: \"%s\" [", q.c_str());
    for (size_t i = 0; i < choice_labels_.size(); ++i) std::printf("%s%s", i ? " | " : "", choice_labels_[i].c_str());
    std::printf("]\n");
}

// PARITY: GLUE-ADAPTER message lookup
std::string FieldScene::MessageText(int id) const {
    const fs::Language lang = game_ ? game_->assets().language : fs::Language::English;
    return ToFontText(ExpandTokens(messages_.Text(id, lang)));
}

// PARITY: GLUE-ADAPTER message lookup
std::string FieldScene::SystemText(int id) const {
    // system_message table 0: 1 "Yes", 2 "No".
    if (!game_ || (id != -1 && id != -2)) return std::string();
    const std::string_view s = game_->assets().messages.Get(0, id == -1 ? 1 : 2, game_->assets().language);
    return s.empty() ? (id == -1 ? "Yes" : "No") : ToFontText(s);
}

// ---------------------------------------------------------------------------
// ENCOUNT -> BattleSystem (game/battle_system.h): real formation, monster
// records, sprites and backgrounds; reconstructed ATB rules.

// ---------------------------------------------------------------------------
// NAME_INPUT

// FieldClass::SetMenuNameInput @ 0x3be0d0 (VERIFIED, game/field_name_input.cpp): the prompt, the text to edit
// (parsed before the member's name goes back to the default) and the "Default" text (parsed after), in the
// MenuClass fields the name screen reads.
// PARITY: GLUE-ADAPTER host (the message table, the verified tag parser, the port's member names) and log line
void FieldScene::ScriptNameInput(int prompt_msg, int msg2, int member, int flag) {
    struct Host : game::nameinput::Host {
        FieldScene &f;
        explicit Host(FieldScene &scene) : f(scene) {}
        game::nameinput::Line Message(int32_t n) override {
            const fs::Language lang = f.game_ ? f.game_->assets().language : fs::Language::English;
            return std::string(f.messages_.Text(n, lang));
        }
        std::string ParseOneLine(const game::nameinput::Line &s) override { return f.ExpandTokens(s.value_or("")); }
        void ResetMemberName(int32_t m) override { f.events_vm_.SetMemberName(m, {}); }
    } h(*this);
    game::nameinput::SetMenuNameInput(h, name_data_, prompt_msg, msg2, member, flag);
    std::printf("name: input for member %d (default \"%s\", prompt #%d, msg %d, flag %d) tick %llu\n", member,
                ToFontText(name_data_.dflt.value_or("")).c_str(), prompt_msg, msg2, flag,
                static_cast<unsigned long long>(game_ ? game_->ticks() : 0));
}

// PARITY: GLUE-ADAPTER the verified fieldfx::DrawFade (game/field_fx.cpp) through the renderer: SetColor / FillRect
// (the 640 x 384 fill covers the port's whole view); the fill's alpha is interpolated between the last two ticks'
// blocks when both draw the same fill; the wipe (FADE mode 1: the verified GameClass::DrawWipe's curtains) in the
// original's 640 x 384 rows scaled to the view.
void FieldScene::DrawFadeVerified(const game::fieldfx::Fade &now, const game::fieldfx::Fade &before, float full_w, float full_h, float alpha) {
    struct Gfx final : game::fieldfx::FadeGfx {
        std::vector<std::pair<int32_t, bool>> fills;  // (colour, unused)
        int32_t color = 0;
        bool flash = false;
        // The verified GameClass::DrawWipe (its fills as (colour, rect, bottom colour) entries).
        void DrawWipe(int32_t mode, int32_t counter, int32_t length, bool in) override {
            struct W final : game::fieldfx::WipeGfx {
                Gfx &o;
                int32_t c = 0;
                explicit W(Gfx &g) : o(g) {}
                void SetColor(int32_t x) override { c = x; }
                void FillRect(int32_t x, int32_t y, int32_t w, int32_t h) override { o.wipes.push_back({c, c, x, y, w, h}); }
                void FillRect4(int32_t x, int32_t y, int32_t w, int32_t h, int32_t tl, int32_t, int32_t bl,
                               int32_t) override {
                    o.wipes.push_back({tl, bl, x, y, w, h});
                }
            } wg(*this);
            game::fieldfx::DrawWipe(wg, mode, counter, length, in);
        }
        struct Wipe {
            int32_t top, bottom, x, y, w, h;
        };
        std::vector<Wipe> wipes;
        void SetColor(int32_t c) override { color = c; }
        void FillRect(int32_t, int32_t, int32_t, int32_t) override { fills.push_back({color, flash}); }
    } cur, prev;
    const uint8_t fc69 = chr_.fconst ? chr_.fconst[0x69] : 0;
    game::fieldfx::DrawFade(cur, now, fc69);
    game::fieldfx::DrawFade(prev, before, fc69);
    const bool lerp = now.w[0] == before.w[0] && now.w[2] == before.w[2] &&
                      now.w[4] == before.w[4] && cur.fills.size() == prev.fills.size();
    const auto rgba = [](int32_t w) {
        const uint32_t c = static_cast<uint32_t>(w);
        return render::Color{static_cast<float>(c >> 24) / 255.f, static_cast<float>((c >> 16) & 0xff) / 255.f,
                             static_cast<float>((c >> 8) & 0xff) / 255.f, static_cast<float>(c & 0xff) / 255.f};
    };
    const float sy = full_h / 384.f, sx = full_w / 640.f;
    const render::GradientTag tag("wipe");
    for (const auto &wp : cur.wipes)
        render::FillGradient(static_cast<float>(wp.x) * sx, static_cast<float>(wp.y) * sy, static_cast<float>(wp.w) * sx,
                             static_cast<float>(wp.h) * sy, rgba(wp.top), rgba(wp.bottom));
    // (T89 (b), Milestone 180) FFD_T89B_CANARY=fill: the fade block's fills not drawn -> block t89b fails
    static const bool fill_canary = [] { const char *e = std::getenv("FFD_T89B_CANARY"); return e && !std::strcmp(e, "fill"); }();
    for (size_t i = 0; i < (fill_canary ? 0 : cur.fills.size()); ++i) {
        const uint32_t c = static_cast<uint32_t>(cur.fills[i].first);
        float a = static_cast<float>(c & 0xff) / 255.f;
        if (lerp && i == 0 && now.w[3] == 0) {
            const float pa = static_cast<float>(static_cast<uint32_t>(prev.fills[0].first) & 0xff) / 255.f;
            a = pa + (a - pa) * alpha;
        }
        const float before = FillMean();
        render::FillRect(0.f, 0.f, full_w, full_h,
                         {static_cast<float>(c >> 24) / 255.f, static_cast<float>((c >> 16) & 0xff) / 255.f,
                          static_cast<float>((c >> 8) & 0xff) / 255.f, a});
        LogFill("fill", c, a, before);
    }
    if (!cur.wipes.empty()) LogFill("wipe", static_cast<uint32_t>(cur.wipes.front().top), 1.f, -1.f);
}

// PARITY: ENHANCEMENT test log (observer; T89 (b), Milestone 180): the frame's mean (render::FrameCover) while FFD_FLASH_LOG is set, else -1.
float FieldScene::FillMean() {
    static const bool on = std::getenv("FFD_FLASH_LOG") != nullptr;
    if (!on || !game_ || game_->window_width() <= 0) return -1.f;
    float mean = 0.f;
    int spread = 0;
    render::FrameCover(game_->window_width(), game_->window_height(), &mean, &spread);
    return mean;
}

// PARITY: ENHANCEMENT test log (observer; T89 (b)): one full-screen fill of this frame -> fill_log_ ("kind:rrggbbaa,alpha*255,before,after").
void FieldScene::LogFill(const char *kind, uint32_t colour, float a, float before) {
    if (before < 0.f && std::strcmp(kind, "wipe") != 0) return;
    const float after = FillMean();
    if (after < 0.f) return;
    char b[96];
    std::snprintf(b, sizeof b, " %s:%08x,%.1f,%.2f,%.2f", kind, colour, static_cast<double>(a * 255.f), static_cast<double>(before),
                  static_cast<double>(after));
    fill_log_ += b;
}

// PARITY: GLUE-ADAPTER the shake record's words where the verified scroll (FL+0x00 / +0x10 / +0x14), the trigger
// position checks and DrawChara read them (one record: FieldClass+0xda70..0xdab0).
void FieldScene::SyncShake() {
    const auto &w = fx_shake_.w;
    scr_.fl0 = static_cast<uint8_t>(w[2]);
    scr_.shake_x = w[6];
    scr_.shake_y = w[7];
}

// PARITY: GLUE-ADAPTER adapter to the verified fieldchr::IsEventStartEnabled @ 0x3d2260 (+0xdc35, MAP_FLAGS_CHANGE 0x2000)
bool FieldScene::EventStartEnabled() { return game::fieldchr::IsEventStartEnabled(chr_); }

// PARITY: GLUE-ADAPTER adapter: FieldClass::LoadMapInfo @ 0x3bb510..0x3bb570's map flag stores on the records: +0xdc2c the
// map's byte, +0xdc30 / +0xdc31 / +0xdc32 its three booleans, +0xdc28 = 0 and +0xdc33..+0xdc35 = 0 (the word
// 0x1000000 at +0xdc33 also sets +0xdc36 = 1: the event VM's variable 5:6, no Save button where the map allows none of
// it -- Milestone 105, found by the tick trace).
void FieldScene::ResetMapFlags() {
    // The stairs replay's canary (tools/run_tests.sh): FFD_MAPCHG_CANARY=1 makes MAP_WRITE write one row lower.
    static const bool canary = std::getenv("FFD_MAPCHG_CANARY") != nullptr;
    game::fieldchr::g_mapchg_canary = canary;
    chr_.dc28 = 0;
    chr_.dc2c = map_.dc2c;
    chr_.dc30 = map_.teleport_enabled ? 1 : 0;
    chr_.dc31 = map_.save_enabled ? 1 : 0;
    chr_.dc32 = map_.dc32 ? 1 : 0;
    chr_.dc33 = chr_.dc34 = chr_.dc35 = 0;
    events_vm_.SetVariable(5, 6, 1);
}

// PARITY: GLUE-ADAPTER MenuClass::SetHelpDialog's arguments; the page opens with the menu pause (mode 0x30004)
void FieldScene::ScriptHelp(int column, int page, bool list) {
    std::printf("event: HELP %s %d page %d\n", list ? "list" : "row", column, page);
    menu_.set_help(column, page, list);
}

// PARITY: ENHANCEMENT (T15) the page counts as opened and closed at once: InitMenuPause's write (@ 0x3b2bc4: the variable
// field_constant +0x28 names = the page's mode, 4) and menu_pause_end's (ModeMenuPause @ 0x3b3170: the flag +0x24 names, the
// controlled member again). Its trigger 32 has no waiter: the HELP line never waits.
void FieldScene::ScriptHelpSkipped() {
    std::printf("event: HELP page 0 skipped (no \"How to play\" page in the story)\n");
    if (chr_.fconst) {
        events_vm_.SetVariable(0, chr_.fconst[0x28], 4);
        events_vm_.SetFlagBit(0, chr_.fconst[0x24], true);
    }
    ApplyControlMember(ControlMemberPos());
}

// PARITY: GLUE-ADAPTER the button functions' widget calls (the port has no widget; a new button's text: its message)
struct FieldScene::ButtonHost final : game::fieldbtn::Host {
    int32_t StringWidth(int32_t) override { return 0; }
    void NewButton(int32_t, int32_t) override {}
    void AddItem(int32_t) override {}
    void RemoveItem(int32_t) override {}
    bool IsActiveItem(int32_t) override { return false; }  // (a finger on it: none on PC)
    void ResetSelectState() override {}
};
// PARITY: GLUE-ADAPTER the slots -> the field mode state the verified SyncScriptButton / MoveMainProcess read
void FieldScene::SyncButtons() {
    for (size_t i = 0; i < buttons_.size(); ++i) {
        const game::fieldbtn::Button &b = buttons_[i];
        mode_.btn_present[i] = b.present;
        mode_.btn_id[i] = b.id;
        mode_.btn_push[i] = b.push, mode_.btn_sync[i] = b.sync;
        if (!b.present) mode_.btn[i] = {};
    }
}
// PARITY: GLUE-ADAPTER
void FieldScene::ScriptButtonSet(int id, int source, int msg, std::array<int32_t, 4> r, bool push, bool sync) {
    ButtonHost h;
    const auto had = buttons_;
    game::fieldbtn::AddScriptButton(h, buttons_, id, source << 16 | msg, r[0], r[1], r[2], r[3], push, sync);
    for (size_t i = 0; i < buttons_.size(); ++i)
        if (buttons_[i].present && !had[i].present)
            std::printf("field: script button %d (message %d) in slot %zu\n", id, msg, i);
    SyncButtons();
}
// PARITY: GLUE-ADAPTER
void FieldScene::ScriptButtonErase(int id) {
    ButtonHost h;
    game::fieldbtn::RemoveScriptButton(h, buttons_, id);
    SyncButtons();
}
// PARITY: GLUE-ADAPTER FieldClass::ReleaseScriptButton (a map load)
void FieldScene::ReleaseButtons() {
    ButtonHost h;
    game::fieldbtn::ReleaseScriptButton(h, buttons_);
    SyncButtons();
}
// PARITY: GLUE-ADAPTER accessor: the script buttons shown (present, +0xc / +0xd set by the verified SyncScriptButton), in slot order
std::vector<int> FieldScene::ShownButtons() const {
    std::vector<int> out;
    for (size_t i = 0; i < buttons_.size(); ++i)
        if (mode_.btn_present[i] && mode_.btn[i].c && mode_.btn[i].d) out.push_back(static_cast<int>(i));
    return out;
}
// PARITY: ENHANCEMENT (T125, Milestone 192) read only: the player rides a vehicle (field_constant +0x125's flag) or stands on the cell of
// one of the five vehicles the original's DrawMiniMapOfEvent lists (+0x126..+0x128: a flag, an event id, a type each) that is shown
bool FieldScene::OnVehicle() const { return VehicleWithin(0); }
// PARITY: ENHANCEMENT (T125 / T139, Milestone 200) read only: OnVehicle's test with the vehicle up to `reach` cells away (|dx| + |dy|)
// (T142, Milestone 202: any_flag -- any of the five vehicle charas shown on the cell, whatever its record flag and whether the minimap
// lists it: scenario 11's chocobo is vehicle event 1, record 0, which +0x128 leaves out of the minimap's list)
bool FieldScene::VehicleWithin(int32_t reach, bool any_flag) const {
    namespace fc = game::fieldchr;
    const uint8_t *k = chr_.fconst;
    if (!k || chr_.player < 0 || chr_.player >= fc::kCharaMax) return false;
    if (events_vm_.GetFlag(0, k[0x125])) return true;
    const fc::Chara &p = chr_.c[static_cast<size_t>(chr_.player)];
    for (int32_t i = 0; i < 5; ++i) {
        if (!any_flag && (!k[0x128 + i] || !events_vm_.GetFlag(0, i + k[0x126]))) continue;
        const int32_t r = fc::GetCharaOfEventID(chr_, static_cast<int16_t>(i + k[0x127]));
        if (r < 0 || r == chr_.player) continue;
        const fc::Chara &c = chr_.c[static_cast<size_t>(r)];
        if ((c.at(fc::kFlags) & 0xc00) == 0xc00 && std::abs(c.at(fc::kCx) - p.at(fc::kCx)) + std::abs(c.at(fc::kCy) - p.at(fc::kCy)) <= reach)
            return true;
    }
    return false;
}
// PARITY: GLUE-ADAPTER accessor (T125: a button the script set, shown or held off by the verified SyncScriptButton)
int FieldScene::SetButtonOfId(int id) const {
    for (size_t i = 0; i < buttons_.size() && i < mode_.btn_present.size(); ++i)
        if (mode_.btn_present[i] && mode_.btn_id[i] >= 0 && buttons_[i].id == id) return static_cast<int>(i);
    return -1;
}
// PARITY: GLUE-ADAPTER accessor
int FieldScene::ShownButtonOfId(int id) const {
    for (const int i : ShownButtons())
        if (buttons_[static_cast<size_t>(i)].id == id) return i;
    return -1;
}
// PARITY: GLUE-ADAPTER the verified SelectedEvent's target (game/field_chara.cpp), read only: A has something to talk to / check
bool FieldScene::SelectTargetFree() const {
    namespace fc = game::fieldchr;
    if (chr_.player < 0 || chr_.player >= fc::kCharaMax) return false;
    FieldScene &self = const_cast<FieldScene &>(*this);
    CharaHost h(self, self.chr_);
    return fc::SelectedEventTarget(h, chr_, chr_.player) == nullptr;
}
// MenuWidget::Update of the system menu's widget: a tap on a button picks it (+0x40 = 1, +0x44 its id). The pad (T53, Milestone 162):
// Select = the World Map button (id 1) when it is shown, else the one shown (T5 (c): R until M146); A = Embark / Disembark (id 0)
// when nothing stands in front (SceneMainLive decided it: a_button_); a click = the button drawn under the mouse.
// FFD_T53_CANARY=first: the old way (only the first shown button, Select only).
// PARITY: ENHANCEMENT the pad / mouse as the script button's tap
void FieldScene::PickButton(GameCore &game) {
    mode_.widget40 = mode_.widget44 = 0;
    const std::vector<int> shown = ShownButtons();
    if (shown.empty()) return;
    static const bool canary_first = [] { const char *e = std::getenv("FFD_T53_CANARY"); return e && !std::strcmp(e, "first"); }();
    PadInput &in = game.input();
    int pick = -1;
    if (canary_first) {
        if (in.Pressed(pad::KeyOf(pad::Act::WorldMap))) pick = shown.front();
    } else if (a_button_) {
        pick = ShownButtonOfId(0);
    } else if (in.Pressed(pad::KeyOf(pad::Act::WorldMap))) {
        const int map = ShownButtonOfId(1);
        pick = map >= 0 ? map : shown.front();
    } else if (in.TouchPressed()) {
        for (const ButtonBox &b : ButtonBoxes(game))
            if (menu::Hit(in, b.x, b.y, b.w, b.h)) pick = b.slot;
    }
    if (pick < 0) return;
    const game::fieldbtn::Button &b = buttons_[static_cast<size_t>(pick)];
    mode_.widget40 = 1;
    mode_.widget44 = game::fieldbtn::kIdBit | b.id;
    std::printf("field: script button %d pressed (%s)\n", b.id, a_button_ ? "A" : in.TouchPressed() ? "click" : "Select");
    if (field_trace_) std::fprintf(field_trace_, "B %d\n", mode_.widget44);
}
// Each shown button in i-mode's box at its own verified place, labelled with its key (T53: World Map = Select, Embark / Disembark
// = A; the World Map's Select also presses a lone Embark, so a lone one shows both keys). TEXT ROOM (Milestone 154): the box around
// the button's centre, as wide as the text at the one font size plus 6 free i-mode px and the frame on each side, 22 i-mode px tall;
// two boxes that would touch are set side by side, 2 i-mode px apart, around the middle of the two centres (the order kept).
// PARITY: ENHANCEMENT the buttons in the port's look, with the key
// T58 (Milestone 163, the user's wish): on the airship and while flying no script button is drawn (they stay in the verified state and
// work: A boards / lands, Select = World Map; the help says it). On the airship = Embark / Disembark (id 0, common event 267's button)
// shown; flying = the world map's 3D view with the player in a look not its control member's own (the airship's sheet: the script
// takes Disembark away while the airship moves, so id 0 alone would let World Map flash back in flight).
// PARITY: ENHANCEMENT the buttons' drawing only
// T68 (Milestone 175, the user's wish: "hide that text box"): no script button is drawn anywhere -- on foot on every world map, beside the
// airship, in towns; they stay in the verified state and keep working (Select / Back / V = World Map, A = Embark / Disembark; the help and
// controls pages name the keys; a click on the field no longer presses one).
bool FieldScene::AirshipButtonsHidden() const {
    static const bool t58_drawn = [] { const char *e = std::getenv("FFD_T58_CANARY"); return e && !std::strcmp(e, "drawn"); }();
    if (t58_drawn) return false;  // (FFD_T58_CANARY=drawn: every button drawn as in M162 -- block t53's check must fail)
    return true;
}
// PARITY: ENHANCEMENT the buttons in the port's look, with the key (none on the airship / flying: T58)
std::vector<FieldScene::ButtonBox> FieldScene::ButtonBoxes(GameCore &game) const {
    std::vector<ButtonBox> out;
    if (AirshipButtonsHidden()) return out;
    const std::vector<int> shown = ShownButtons();
    static const bool canary_first = [] { const char *e = std::getenv("FFD_T53_CANARY"); return e && !std::strcmp(e, "first"); }();
    const bool map_shown = ShownButtonOfId(1) >= 0;
    for (const int i : shown) {
        const game::fieldbtn::Button &b = buttons_[static_cast<size_t>(i)];
        const int msg = b.text & 0xffff;
        std::string key = pad::Label(pad::Act::WorldMap);
        if (b.id == 0 && !canary_first) key = map_shown ? pad::Label(pad::Act::Talk) : pad::Label(pad::Act::Talk) + ", " + key;
        const std::string text = (b.text >> 16 == 1 ? menu::Msg(game, msg, "Map") : MessageText(msg)) + " (" + key + ")";
        const float x = static_cast<float>(b.x), y = static_cast<float>(b.y), w = static_cast<float>(b.w), ht = 24.f;
        const float tw = menu::TextW(text), bw = std::max(w, 2.f * std::ceil((tw + 40.f) * 0.5f)), bh = 44.f;
        const float bx = std::floor((x + (w - bw) * 0.5f) * 0.5f) * 2.f, by = std::floor((y + (ht - bh) * 0.5f) * 0.5f) * 2.f;
        out.push_back({i, bx, by, bw, bh, text});
        if (canary_first) break;
    }
    std::sort(out.begin(), out.end(), [](const ButtonBox &a, const ButtonBox &b) { return a.x + a.w * 0.5f < b.x + b.w * 0.5f; });
    for (size_t k = 1; k < out.size(); ++k) {  // (two at most in the data: World Map left, Embark / Disembark right)
        ButtonBox &l = out[k - 1], &r = out[k];
        if (l.x + l.w + 4.f <= r.x) continue;
        const float mid = std::floor(((l.x + l.w * 0.5f) + (r.x + r.w * 0.5f)) * 0.25f) * 2.f;
        l.x = mid - 2.f - l.w;
        r.x = mid + 2.f;
    }
    if (!out.empty()) {  // (the whole row inside the 640 px screen)
        const float lo = out.front().x, hi = out.back().x + out.back().w;
        const float dx = lo < 0.f ? -lo : hi > 640.f ? 640.f - hi : 0.f;
        for (ButtonBox &b : out) b.x += dx;
    }
    return out;
}
// PARITY: ENHANCEMENT the buttons in the port's look
void FieldScene::DrawButtons(GameCore &game) const {
    const std::vector<ButtonBox> boxes = ButtonBoxes(game);
    {  // (T58: logged when it changes -- block t53 checks that nothing is drawn on the airship / while flying)
        static int was = -1;
        const int hidden = AirshipButtonsHidden() && !ShownButtons().empty() ? 1 : 0;  // (T68: only where the verified state shows one)
        if (hidden != was && (hidden || was == 1)) std::printf("field: script buttons %s\n", hidden ? "hidden" : "back");
        was = hidden;
    }
    if (boxes.empty()) return;
    std::string line;  // (logged when it changes: block t53 checks the boxes' room)
    for (const ButtonBox &b : boxes)
        line += " [" + std::to_string(static_cast<int>(b.x)) + "+" + std::to_string(static_cast<int>(b.w)) + " " + b.text + "]";
    static std::string last;
    if (line != last) std::printf("field: buttons drawn:%s\n", line.c_str());
    last = line;
    const imode::FrameScreen screen("button");
    menu::Origin(game);
    for (const ButtonBox &b : boxes) {
        menu::Box(game, b.x, b.y, b.w, b.h);
        menu::Text(game, b.text, std::floor((b.x + (b.w - menu::TextW(b.text)) * 0.5f) * 0.5f) * 2.f, b.y + 12.f, menu::kWhite);
    }
}

// What the menu's world map page asks the field for (game/menu_worldmap.h).
// PARITY: GLUE-ADAPTER
struct FieldScene::WorldMapHost final : game::menucls::WorldHost, WorldMarks {
    FieldScene &f;
    explicit WorldMapHost(FieldScene &s) : f(s) {}
    bool ImageSize(int32_t *w, int32_t *h) override {
        return f.game_ && BattleSystem::AndroidImageSize(*f.game_, "sys_etc_img0_0.dat", w, h);
    }
    int32_t EventCount() override { return static_cast<int32_t>(f.events_.size()); }
    const uint8_t *EventData(int32_t i) override { return f.events_[static_cast<size_t>(i)].hdr.data(); }
    bool EventAppears(int32_t i) override { return f.events_vm_.CheckAppear(f.events_[static_cast<size_t>(i)]); }
    // FieldClass::GetEventPosition @ 0x3d15a4: an area event's corner, a chara event's chara (GetAfterPosition)
    void EventCell(const uint8_t *d, int32_t *x, int32_t *y) override {
        *x = d[2], *y = d[3];
        if (d[7] != 0) return;
        const int32_t k = game::fieldchr::GetCharaOfEventID(f.chr_, static_cast<int16_t>(d[0] << 8 | d[1]));
        if (k < 0) return;
        const uint32_t p = static_cast<uint32_t>(f.AfterPositionOf(k));
        *x = static_cast<int32_t>(p & 0xff), *y = static_cast<int32_t>(p >> 8 & 0xff);
    }
    void MapSize(int32_t *w, int32_t *h) override { *w = f.map_.width, *h = f.map_.height; }
    Touch GetTouch() override { return {}; }  // (the pad drives the page)
    // WorldMarks: what DrawWorldMap reads of the field.
    const uint8_t *Constants() override { return f.field_const_.raw.size() >= 0x12c ? f.field_const_.raw.data() : nullptr; }
    bool Flag(int32_t i) override { return f.events_vm_.GetFlag(0, i); }
    bool CharaCell(int32_t id, int32_t *x, int32_t *y) override {
        const int32_t k = game::fieldchr::GetCharaOfEventID(f.chr_, id);
        if (k < 0) return false;
        const game::fieldchr::Chara &c = f.chr_.c[static_cast<size_t>(k)];
        *x = c.at(0xc), *y = c.at(0x10);
        return (c.at(game::fieldchr::kFlags) & 0xc00) == 0xc00;  // IsCharaShow @ 0x3bfebc
    }
    void PlayerCell(int32_t *x, int32_t *y) override {
        const game::fieldchr::Chara &c = f.chr_.c[static_cast<size_t>(f.chr_.player)];
        *x = c.at(0xc), *y = c.at(0x10);
    }
};

// PARITY: GLUE-ADAPTER MoveScript 0x74 -> the verified FieldClass::SetEncountEffect(int, int) @ 0x3c12bc (game/field_fx.cpp)
// on FieldClass+0xfb8c.
void FieldScene::ScriptEncountEffect(int type, int param) {
    game::fieldfx::SetEncountEffect(encount_blk_, type);
    std::printf("field: encounter effect set to %d (param %d)\n", type, param);
}

// PARITY: VERIFIED GameClass::GetControlMemberPos @ 0x3f3314 (game/field_party.cpp); emu_party
int FieldScene::ControlMemberPos() const { return party::GetControlMemberPos(events_vm_.PartyTable()); }

// PARITY: GLUE-ADAPTER the verified fieldfx::GetSceneEffectActive @ 0x3c0f64 (game/field_fx.cpp) on the live words:
// the message (+0x340 / +0x34c), the sentence, the fade block, the shake record, the oblique / zoom tweens.
int FieldScene::SceneEffectActive() const {
    game::fieldfx::SceneWords w;
    w.msg_state = msg_.state;
    w.msg_flags = msg_.flags;
    w.fade_state = fx_fade_.w[0];
    w.shake_mode = fx_shake_.w[0];
    w.obl_age = scr_.obl[game::fieldscr::kAge];
    w.obl_frames = scr_.obl[game::fieldscr::kFrames];
    w.zoom_age = scr_.zoom[game::fieldscr::kAge];
    w.zoom_frames = scr_.zoom[game::fieldscr::kFrames];
    w.sentence = game::fieldsent::IsSentenceActive(sent_);
    return game::fieldfx::GetSceneEffectActive(w);
}

// The original's GameClass key word (GameClass+0x17544 held / +0x17548 pressed / +0x1754c repeat) from the port's
// keys, for the script keys GetReferenceEtc type 4 reads (s_ObservedKeyStates masks): up 0x4, down 0x100, left 0x10,
// right 0x40, confirm 0x20 (also Start and a touch), menu 0x200000, back 0x400000.
// PARITY: GLUE-ADAPTER the port's pad as GameClass's key words
int32_t FieldScene::KeyWord(int mode) const {
    if (!game_) return 0;
    const int32_t w = PadWord(game_->input(), mode);
    if (a_button_ || a_drop_) return w & ~0x20;  // (T53: A was the Embark / Disembark button's tap; T125: A kept for it)
    if (b_inside_) return (w & ~0x400000) | 0x20;  // (T87: B on a vehicle = the scripts' confirm)
    return t47_now_ ? (w & ~0x154) | 0x20 : w;  // (T47: A, no direction, this tick)
}

// PARITY: ENHANCEMENT (Milestone 158, T47) talk / check while walking. The verified MovePlayer reads A only while the player waits
// (action 1); with a direction held the control walk (or the blocked push against a wall / NPC / bookcase) takes the tick and the
// press is lost. Here an A pressed while a direction is held is kept until the player stands at a cell's end (+0x44 >= +0x68: at
// once when blocked), at most 10 ticks; that tick the pad feeds "A pressed, no direction" (the facing stays the walk's), so the
// verified talk / check runs as after a stop + A; the held direction counts again from the next tick. Not while an event runs or
// the control is locked. Off under FFD_ORIGINAL (settings.talk_walking); FFD_T47_CANARY=1: the buffer off.
void FieldScene::TalkWhileWalking(GameCore &game) {
    namespace fc = game::fieldchr;
    static const bool canary = [] { const char *e = std::getenv("FFD_T47_CANARY"); return e && *e == '1'; }();
    t47_now_ = t142_a_ = false;
    if (!game.assets().settings.talk_walking || canary) return;
    if (events_vm_.Running() || events_vm_.ControlLock() > 0 || battle_.active() || chr_.player < 0 || chr_.player >= fc::kCharaMax) {
        t47_wait_ = 0;
        return;
    }
    PadInput &in = game.input();
    const bool dir = in.Held(Key::Up) || in.Held(Key::Down) || in.Held(Key::Left) || in.Held(Key::Right);
    if (in.Pressed(Key::Confirm) && dir) t47_wait_ = 10;
    if (t47_wait_ <= 0) return;
    const fc::Chara &p = chr_.c[static_cast<size_t>(chr_.player)];
    if (p.at(fc::kW44) >= p.at(fc::kW68)) {
        // PARITY: ENHANCEMENT (Milestone 202, T142, the user's "walking fast after the airship": A pressed while walking onto the airship
        // took the party onto its deck, map 500) -- where the vehicle keys apply (T87 / T125: settings.vehicle_keys, button 0 set or the
        // player standing on / riding a vehicle) the kept A is never the original's confirm (which the airship's own event takes as "go
        // inside"): it is handed to T125's A keep this tick (A = Embark / Disembark on the first tick the player waits with the button
        // shown; B stays the only way inside). FFD_T142_CANARY=1: the old feed.
        static const bool t142_canary = [] { const char *e = std::getenv("FFD_T142_CANARY"); return e && *e == '1'; }();
        t47_wait_ = 0;
        if (game.assets().settings.vehicle_keys && !t142_canary && (SetButtonOfId(0) >= 0 || VehicleWithin(0, true))) {
            t142_a_ = true;
            std::printf("field: T47 A at the cell's end (%d,%d) on a vehicle cell -> the vehicle key A (T142) tick %llu\n", p.at(fc::kCx),
                        p.at(fc::kCy), static_cast<unsigned long long>(game.ticks()));
            return;
        }
        t47_now_ = true;
        t47_wait_ = 0;
        std::printf("field: T47 A fed at the cell's end (%d,%d) tick %llu\n", p.at(fc::kCx), p.at(fc::kCy),
                    static_cast<unsigned long long>(game.ticks()));
    } else if (--t47_wait_ == 0) {
        std::printf("field: T47 A dropped (the cell did not end)\n");
    }
}

// The live host of the verified reference kinds / appear conditions (game/field_ref.cpp): the field's chara records,
// map, event VM and flag / variable region as FieldClass, the MEMBER_STATUS records / item table / party table as
// GameClass, and the verified callees of other modules on the same state.
// PARITY: GLUE-ADAPTER the live state as the original's memory
struct FieldScene::RefHost final : game::fieldref::Host {
    FieldScene &f;
    explicit RefHost(const FieldScene &scene) : f(const_cast<FieldScene &>(scene)) {}
    void Sprintf(const char *fmt, const std::vector<int32_t> &ints, const char *str) override {
        std::string out;
        size_t k = 0;
        for (const char *p = fmt; *p; ++p) {
            if (p[0] == '%' && (p[1] == 'd' || p[1] == 's')) {
                out += p[1] == 'd' ? std::to_string(k < ints.size() ? ints[k++] : 0) : std::string(str ? str : "");
                ++p;
            } else {
                out += *p;
            }
        }
        if (f.ref_logged_.insert(out).second) std::printf("event: %s\n", out.c_str());
    }
    const game::fieldvar::State &Vars() override { return f.events_vm_.vars(); }
    const game::fieldchr::State &Charas() override { return f.chr_; }
    const game::fieldev::State &Events() override { return f.events_vm_.VmState(); }
    const uint8_t *EventData(int32_t i) override { return f.events_vm_.EventDataAt(i); }
    const uint8_t *FieldConstant() override {
        static const uint8_t zero[0x100] = {};
        return f.chr_.fconst ? f.chr_.fconst : zero;
    }
    const uint8_t *Roster() override { return f.battle_.records()[0].data(); }
    // The record words LoadChipAttribute fills (fs::ChipAttribute): +4 pass, +8 flags, +0x1c / +0x20 the battle
    // background and its variant, +0x24 the kind.
    int32_t ChipWord(uint16_t chip, int32_t off) override {
        const fs::ChipAttribute *at = f.Attr(chip);
        if (!at) return off == 4 ? 15 : 0;
        switch (off) {
            case 4: return at->pass;
            case 8: return static_cast<int32_t>(at->flags);
            case 0x1c: return at->battle_bg;
            case 0x20: return at->battle_bg_type;
            case 0x24: return at->kind;
            default: return Unhandled("RefHost", off);
        }
    }
    int32_t MapWord(int32_t off) override {
        const fs::MapInfo &m = f.map_;
        switch (off) {
            case 0xac0: return m.encounter_count;
            case 0xad0: return f.events_vm_.encounter_ratio();
            case 0xad4: return m.encounter_ratio;
            case 0xad8: return m.battle_bg;
            case 0xadc: return m.battle_bg_type;
            case 0xae0: return m.battle_bg_water;
            case 0xae4: return m.battle_bg_type_water;
            case 0xae8: return f.events_vm_.encounter_bgm();
            case 0xaec: return m.battle_bgm;
            case 0xdc58: return f.events_vm_.current_bgm();
            case 0xdc5c: return m.bgm;
            default: return Unhandled("RefHost", off);
        }
    }
    int32_t EncountWord(int32_t i) override {
        const auto &e = f.map_.encounters;
        if (i < 0 || static_cast<size_t>(i / 6) >= e.size()) return 0;
        return e[static_cast<size_t>(i / 6)].Field(i % 6);
    }
    // FieldClass+4: the field timer (InitTimerInfo / MoveTimer, started only by TIMER 0x06, which no shipped script
    // uses: it stays 0).
    int32_t TimerWord() override { return f.events_vm_.words().timer_len; }
    int32_t ScriptButton(int32_t off) override { return off == 0x40 ? f.mode_.widget40 : f.mode_.widget44; }  // [FieldClass+0xfbd8]
    int32_t DungeonWord(int32_t i) override { return f.events_vm_.dungeon_return()[static_cast<size_t>(i & 3)]; }
    int32_t MemoryWord(int32_t i) override { return f.events_vm_.Memory(i); }
    int32_t BattleResultWord() override { return f.battle_.EndWord(); }  // GameClass+0x4cb6c (BattleClass +0x7dec)
    int64_t PlayTime() override { return f.game_->run().play_ms; }  // GameClass+0x1a130 (ms)
    int32_t RepeatKeys() override { return f.game_->run().repeat; }  // GameClass+0x1754c (VERIFIED RunStep: 4 steps, then every step)
    int32_t SaveResultWord() override { return f.menu_.save_result(); }
    int32_t BagSlot(int32_t id) override { return f.events_vm_.ItemCount(id) != 0 ? 0 : -1; }
    int32_t BagCount(int32_t id) override { return f.events_vm_.ItemCount(id); }
    const uint8_t *GetItemData(int32_t id) override { return f.battle_.ItemRecord(id); }
    int32_t GetMemberNo(int32_t m) override { return party::GetMemberNo(f.events_vm_.PartyTable(), m); }
    bool IsAbilityLearn(int32_t m, int32_t a) override { return f.battle_.IsAbilityLearn(m, a); }
    int32_t GetPartyMemberID(int32_t pos) override { return party::GetPartyMemberID(f.events_vm_.PartyTable(), pos); }
    int32_t GetControlMemberPos() override { return f.ControlMemberPos(); }
    int32_t GetMemberNum() override {  // GameClass::GetMemberNum @ 0x3ea7d0: the party slots that hold a member
        int32_t n = 0;
        for (int32_t i = 0; i < party::kSlots; ++i) n += party::GetPartyMemberID(f.events_vm_.PartyTable(), i) != -1;
        return n;
    }
    int32_t GetMoney() override { return f.events_vm_.money(); }
    bool IsLearnJob(int32_t j) override { return f.events_vm_.JobLearned(j); }
    bool IsLearnMagicGlobal(int32_t m) override { return f.events_vm_.MagicGlobal(m); }
    bool KeyState(int32_t mask) override { return (f.KeyWord(0) & mask) != 0; }
    bool KeyTrigger(int32_t mask) override { return (f.KeyWord(1) & mask) != 0; }
    int32_t GetVariable(int32_t t, int32_t i) override { return f.events_vm_.GetVariable(t, i); }
    int32_t GetEventActiveState(int32_t id) override { return f.events_vm_.EventActiveState(f, id); }
    int32_t GetPassFlags(int32_t k, int32_t l, int32_t x, int32_t y, int32_t mask) override {
        CharaHost hst(f, f.chr_);
        return game::fieldchr::GetPassFlags(hst, f.chr_, k, l, x, y, mask);
    }
    const uint8_t *GetAppearEventDataOfPosition(int32_t l, int32_t x, int32_t y) override {
        CharaHost hst(f, f.chr_);
        return game::fieldchr::GetAppearEventDataOfPosition(hst, f.chr_, l, x, y);
    }
    int32_t GetSceneEffectActive() override { return f.SceneEffectActive(); }
};

// PARITY: GLUE-ADAPTER FieldClass::ScriptEncount (VERIFIED fieldload::ScriptEncount with LoadFormation, Milestone 104): the
// references through the event VM, form.bin of the loaded scenario; then the port's battle set-up
void FieldScene::ScriptEncount(const uint8_t *line) {
    struct Host final : game::fieldload::EncountHost {
        FieldScene &f;
        explicit Host(FieldScene &s) : f(s) {}
        int32_t ReferenceIndex(bool var, int32_t v) override { return game::fieldvar::GetReferenceIndex(f.events_vm_.vars(), var, v); }
        int32_t ReferenceBattle(int32_t a, int32_t b, int32_t c) override {
            RefHost h(f);
            return game::fieldref::GetReferenceBattle(h, a, b, c);
        }
        void LoadFormation(game::fieldload::Encount &e, int32_t id) override {
            if (f.form_.empty() && (!f.game_ || !f.game_->assets().obb->Read("form.bin", &f.form_))) return;
            const int32_t scenario = std::max(f.chapter_, 0);
            uint32_t n = 0;
            if (f.form_.size() >= 4) std::memcpy(&n, f.form_.data(), 4);
            if (id < 0 || static_cast<uint32_t>(scenario) >= n) return;
            game::fieldload::LoadFormation(e, f.form_.data(), scenario, id, 5);  // g_ActivePartyCount
        }
    } h(*this);
    BattleSetup setup;
    game::fieldload::ScriptEncount(h, line, setup.enc, encount_work_);
    const std::array<int32_t, 9> &p = encount_work_;
    // Random battles come from common event 262 (through 257); scripted ones from a map event (the battle return).
    setup.random_encounter = events_vm_.running_id() >= 256;
    // PARITY: ENHANCEMENT test hook: FFD_SURPRISE=1 / 2 / 4 forces a preemptive / sneak / back attack (replays).
    if (const char *sv = std::getenv("FFD_SURPRISE")) setup.enc.w[9] = (setup.enc.w[9] & ~7) | (std::atoi(sv) & 7);
    for (int i = 0; i < EventSystem::kPartySlots; ++i) {
        setup.party[static_cast<size_t>(i)] = events_vm_.PartySlot(i);
        if (setup.party[static_cast<size_t>(i)] >= 0)
            setup.names[static_cast<size_t>(i)] = MemberDisplayName(setup.party[static_cast<size_t>(i)]);
    }
    std::printf("battle: encounter group %d params (%d %d %d %d %d %d), background btlbg%d_%d.dat, bgm %d, tick %llu\n",
                p[0], p[1], p[2], p[3], p[4], p[5], p[6], setup.enc.w[1], setup.enc.w[2], setup.enc.w[3],
                static_cast<unsigned long long>(game_ ? game_->ticks() : 0));
    // PARITY: ENHANCEMENT test hook: FFD_ENCOUNT_KIND=0..3: the transition's kind, as a 0x74 line would set it.
    if (const char *kind = std::getenv("FFD_ENCOUNT_KIND")) game::fieldfx::SetEncountEffect(encount_blk_, std::atoi(kind) & 3);
    // The transition first; Tick starts the battle when it ends.
    // (FieldClass+0xfb8c keeps what the last 0x74 line, or Initialize, set: ModeBattlePause plays it)
    encount_setup_ = setup;
    encount_fx_age_ = 0;
    encount_captured_ = false;
    encount_hero_ = {};
    std::printf("field: encounter effect %d\n", encount_blk_.w[0]);
}

// PARITY: GLUE-ADAPTER forwarder: GetReference's tail-called kinds to the verified game/field_ref.cpp (kind 18 is
// fieldvar's EncountWord: [FieldClass+0xac8] + 4 i)
bool FieldScene::ScriptReference(int kind, int a, int b, int c, int *out) const {
    namespace fr = game::fieldref;
    RefHost h(*this);
    switch (kind) {
        case 4: *out = fr::GetReferenceChara(h, a, b, c); return true;
        case 5: *out = fr::GetReferenceParty(h, a, b, c); return true;
        case 6: *out = fr::GetReferenceEvent(h, a, b, c); return true;
        case 7: *out = fr::GetReferenceItem(h, a, b, c); return true;
        case 8: *out = fr::GetReferenceBattle(h, a, b, c); return true;
        case 11: *out = fr::GetReferenceEtc(h, a, b, c); return true;
        case 14: *out = fr::GetReferenceMapPosition(h, a, b, c); return true;
        case 17: *out = fr::GetReferenceMap(h, a, b, c); return true;
        case 18: *out = h.EncountWord(a * 6 + b); return true;
        default: return false;
    }
}

// PARITY: GLUE-ADAPTER forwarder to the verified FieldClass::CheckEventAppear(char *) @ 0x3d07e8 (game/field_ref.cpp)
bool FieldScene::ScriptCheckEventAppear(const uint8_t *data) const {
    RefHost h(*this);
    return game::fieldref::CheckEventAppear(h, data);
}

// ---------------------------------------------------------------------------
// EFFECT / EFFECT_STOP / KEY_INPUT / PALETTE

// PARITY: GLUE-ADAPTER MoveScript EFFECT / EFFECT_STOP (VERIFIED fieldefc::MoveScriptEffect, Milestone 104) on the live words
void FieldScene::ScriptEffect(const uint8_t *line, int32_t wait[6]) {
    if (!OpenEffects()) return;
    SyncEffects();
    if (line[0] == 0x26) {
        const uint64_t info = game::fieldefc::GetEffectInfoOfObserveID(*efx_, line[1]);
        if (info)
            std::printf("effect: stop observe %d (info %d)\n", line[1], efx_->S32(info + 4));
    }
    efx_->Script(line, wait);
    if (line[0] == 0x25) {
        int32_t frames = 0, layers = 0;
        efx_->Describe(efx_->last_info, &frames, &layers);
        std::printf("effect: start type %d id %d observe %d (%d frames, %d layers)%s\n", line[1], line[2], line[3], frames,
                    layers, wait[0] == 1 ? " (waits)" : "");
    }
}

// PARITY: GLUE-ADAPTER FieldClass::InitInit's InitFar / InitBGLayerAnime / InitEffect need the packs: opened once
bool FieldScene::OpenEffects() {
    if (efx_) return true;
    if (!game_ || !game_->assets().obb || efx_failed_) return false;
    auto e = std::make_unique<FieldEffects>();
    std::string why;
    if (!e->Open(*game_, &why)) {
        std::printf("effect: %s\n", why.c_str());
        efx_failed_ = true;
        return false;
    }
    e->language = static_cast<int32_t>(game_->assets().language);
    e->on_trigger = [this](int32_t i) {
        TrigHost h(*this);
        game::fieldtrig::SetTriggerEffectEnd(h, trig_, i);
    };
    e->chara_record = [this](int32_t id) { return CharaRecordOfEventID(id); };
    e->constants = [this] { return chr_.fconst; };
    e->palette = &pal_;
    efx_ = std::move(e);
    game::fieldefc::InitFar(*efx_);
    game::fieldefc::InitBGLayerAnime(*efx_);
    game::fieldefc::InitEffect(*efx_);
    return true;
}

// PARITY: ENHANCEMENT the replays' log: the background anime's shown frame, the first changes of each map
void FieldScene::LogBackgroundFrame() {
    if (!map_.bg_anime || bg_frames_logged_ >= 9) return;
    const uint64_t a = efx_->Get<uint64_t>(FieldEffects::kField + 0xdb60);
    const uint8_t *p = a ? efx_->Read(a, mtx::kAnmSize) : nullptr;
    const int frame = p ? mtx::AnmShownState(*efx_, p).frame : -1;
    if (frame == bg_frame_) return;
    bg_frame_ = frame;
    ++bg_frames_logged_;
    std::printf("field: background anime frame %d tick %llu\n", frame,
                static_cast<unsigned long long>(game_ ? game_->ticks() : 0));
}

// The draw-state check (layers that do not loop): an anchor that follows a chara lies on the chara's drawn
// cell, from the chara record and the layer's scroll record the charas are drawn with.
// PARITY: ENHANCEMENT draw-state check (observer)
void FieldScene::CheckEffects() {
    const bool tilted = view3d_.is_3d();  // (there the jump is the height: z)
    const uint64_t f = FieldEffects::kField;
    for (uint64_t i = 0; i < game::fieldefc::kInfos; ++i) {
        const uint64_t info = f + 0x64 + 0x30 * i;
        if (efx_->S32(info) != 2) continue;
        for (uint64_t k = 0; k < 2; ++k) {
            const uint32_t fl = static_cast<uint32_t>(efx_->S32(info + 8)) >> k;
            const int32_t slot = efx_->S32(info + 0xc + 4 * k);
            if ((fl & 0x14) != 0x14 || slot < 0 || slot >= game::fieldchr::kCharaMax) continue;
            const game::fieldchr::Chara &c = chr_.c[static_cast<size_t>(slot)];
            const int32_t layer = c.at(8);
            if (layer < 0 || layer >= chr_.map.layer_count || static_cast<size_t>(layer) >= scr_draw_.rec.size()) continue;
            if (chr_.map.layers[layer].loop_x || chr_.map.layers[layer].loop_y) continue;
            const game::fieldscr::Rec &r = scr_draw_.rec[static_cast<size_t>(layer)];
            const uint64_t o = efx_->Get<uint64_t>(FieldEffects::kBattle + game::fieldefc::kActBase +
                                                   game::fieldefc::kActSize * static_cast<uint64_t>(efx_->S32(info + 0x14 + 4 * k)) +
                                                   0x648);
            // (+ the chara's own shake; the scroll +0x00 has none: the anchor shakes with the chara and, when the line shakes both, the ground)
            const ShakeStep &s = shake_steps_[1];
            const int own = OwnShake(s, c);
            const float x = static_cast<float>(c.at(0x54) + c.at(0x34) + own * s.x - r.pos_x) - scr_draw_.screen_w * 0.5f;
            const float y = static_cast<float>(c.at(0x58) + c.at(0x38) + own * s.y - (tilted ? 0 : c.at(0x14)) - r.pos_y) - scr_draw_.screen_h * 0.5f;
            ++efc_checks_;
            if (own && (s.x || s.y)) ++efc_shaken_;
            if (std::fabs(efx_->Get<float>(o + 0x28) - x) > 1.f || std::fabs(efx_->Get<float>(o + 0x2c) - y) > 1.f) ++efc_bad_;
        }
    }
}

// PARITY: ENHANCEMENT draw-check (T70 (a), M182; M207): a billboard (the 3D view's effect) of a chara-anchored effect is drawn from
// the place its layer has in the flat view -- never from the view point. MtxEfcData::Draw @ 0x36c5a4 starts at the effect's position
// (+0x20) + half its canvas (data +0xb8 / +0xbc, unless +0x1b); a top layer adds its anchor key (KeyFrameParam +0x98 when +0xb0: the
// verified SetKeyViewParam / SetViewParam tween toward the anchor object, CalcAnchorPosition; the objects lie on their charas:
// CheckEffects); a child layer (data +0xc, index >= 2) first takes its parent's (the last top layer's) key, flip, offset (+0xa4),
// rotation (+0x5c) and scale (+0x60 / +0x64), then its own key -- and only then SetTransposeMatrix (layers with data word != 0 are
// skipped, so roots[n] = the n-th unskipped layer). Hidden layers draw nothing: not counted. The words are the frame's as drawn
// (FieldEffects::BeginFrame's interpolation).
void FieldScene::CheckBillboard(uint64_t e, const std::vector<std::array<float, 2>> &roots) {
    const uint64_t f = FieldEffects::kField;
    bool on_chara = false;
    for (uint64_t i = 0; i < game::fieldefc::kInfos && !on_chara; ++i) {
        const uint64_t info = f + 0x64 + 0x30 * i;
        if (efx_->S32(info) == 0 || efx_->Get<uint64_t>(f + 0x2d8 + 8 * i) != e) continue;
        const uint32_t fl = static_cast<uint32_t>(efx_->S32(info + 8));
        on_chara = (fl & 0x14) == 0x14 || (fl >> 1 & 0x14) == 0x14;  // (anchor a or b on a chara)
    }
    if (!on_chara || !efx_->Get<uint64_t>(e + 0x48)) return;
    const uint64_t d = e + 0x40, kf = efx_->Get<uint64_t>(e + 0x108), layers = efx_->Get<uint64_t>(d + 0x18);
    const bool flag = efx_->Get<uint8_t>(e + 0x1b) != 0;
    const int32_t flip = efx_->S32(e + 0x2c);
    const float bx = efx_->Get<float>(e + 0x20) + (flag ? 0.f : static_cast<float>(efx_->S32(d + 0xb8) / 2)),
                by = efx_->Get<float>(e + 0x24) + (flag ? 0.f : static_cast<float>(efx_->S32(d + 0xbc) / 2));
    struct Affine {
        float a = 1, b = 0, c = 0, d = 0, e = 1, f = 0;
        void Translate(float x, float y) { c += a * x + b * y, f += d * x + e * y; }
    };
    uint64_t par = 0;  // (the last top layer's key frame; none yet: KeyFrameParam::Initialize's -- no key, no move, scale 1)
    size_t n = 0;
    for (int32_t i = 0; i < efx_->S32(d + 0x14) && n < roots.size(); ++i) {
        const uint64_t L = layers + 16u * static_cast<uint64_t>(i), k = kf + mtx::kKfpSize * static_cast<uint64_t>(i);
        if (efx_->Get<uint16_t>(L)) continue;
        const std::array<float, 2> &root = roots[n++];
        const bool child = efx_->Get<uint16_t>(L + 0xc) != 0;
        Affine m;
        m.c = bx, m.f = by;
        if (child && i >= 2) {
            if (par && !flag && efx_->Get<uint8_t>(par + 0xb0)) m.Translate(efx_->Get<float>(par + 0x98), efx_->Get<float>(par + 0x9c));
            if (flip & 1) m.a = -m.a, m.d = -m.d;
            if (flip & 2) m.b = -m.b, m.e = -m.e;
        }
        if (child && i >= 2 && par) {
            m.Translate(efx_->Get<float>(par + 0xa4), efx_->Get<float>(par + 0xa8));
            const float r = efx_->Get<float>(par + 0x5c) * 0.0174532924f, cs = std::cos(r), sn = std::sin(r);
            const Affine o = m;
            m.a = o.a * cs + o.b * sn, m.b = -o.a * sn + o.b * cs;
            m.d = o.d * cs + o.e * sn, m.e = -o.d * sn + o.e * cs;
            m.a *= efx_->Get<float>(par + 0x60), m.d *= efx_->Get<float>(par + 0x60);
            m.b *= efx_->Get<float>(par + 0x64), m.e *= efx_->Get<float>(par + 0x64);
        }
        if (!flag && efx_->Get<uint8_t>(k + 0xb0)) m.Translate(efx_->Get<float>(k + 0x98), efx_->Get<float>(k + 0x9c));
        if (!child) par = k;
        if (efx_->S32(k) != 1) continue;
        ++billboard_checks_;
        if (std::fabs(m.c - root[0]) > 1.f || std::fabs(m.f - root[1]) > 1.f) {
            if (billboard_bad_++ < 3)
                std::printf("field: billboard off its anchor: layer %d drawn from %.1f,%.1f, its place %.1f,%.1f\n", i,
                            static_cast<double>(root[0]), static_cast<double>(root[1]), static_cast<double>(m.c),
                            static_cast<double>(m.f));
        }
    }
}

// PARITY: GLUE-ADAPTER the live owners' words for the verified effect / layer code
void FieldScene::SyncEffects() {
    if (!efx_) return;
    FieldEffects::Words w;
    w.mode3d = view3d_.is_3d() ? 1 : 0;
    w.fl0 = static_cast<uint8_t>(fx_shake_.w[2]);
    w.shake_x = fx_shake_.w[6], w.shake_y = fx_shake_.w[7];
    for (size_t i = 0; i < 2; ++i) w.shake_bits[i] = static_cast<uint32_t>(fx_shake_.w[13 + i]);
    w.map = &chr_.map;
    w.rec = &scr_draw_.rec;  // (THE CAMERA, M204: the drawn records)
    w.view_w = scr_draw_.screen_w, w.view_h = scr_draw_.screen_h;
    w.charas = &chr_.c;
    efx_->SyncIn(w);
}

// PARITY: ENHANCEMENT the mouse walks the hero (the touch layer, FieldClass::GetInputKeys' slide pad, is out of scope)
bool FieldScene::TouchDirection(GameCore &game, int *dx, int *dy) {
    // Config 1 "Control" (field touch control; mouse = touch 0 on PC), in the
    // 640 x 384 layout the touch coordinates use:
    //   Default  hold a point: walk toward it from the hero;
    //   Slide    drag: walk the way the touch moved from where it went down;
    //   Fix      a fixed pad at the bottom left (FixedPad*): press its arms.
    const PadInput &in = game.input();
    if (!in.TouchDown()) {
        touch_anchor_ = false;
        return false;
    }
    const float tx = static_cast<float>(in.touch_x()), ty = static_cast<float>(in.touch_y());
    if (in.TouchPressed() || !touch_anchor_) {
        touch_anchor_ = true;
        touch_ax_ = tx;
        touch_ay_ = ty;
    }
    const render::Viewport &v = game.view();
    float ox = 320.f, oy = 192.f, dead = 16.f;
    switch (game.assets().settings.control) {
        case 1:  // Slide
            ox = touch_ax_;
            oy = touch_ay_;
            dead = 12.f;
            break;
        case 2:  // Fix
            ox = kFixedPadX;
            oy = kFixedPadY;
            dead = 10.f;
            if (std::hypot(tx - ox, ty - oy) > kFixedPadR * 1.4f) return false;
            break;
        default:  // the hero's spot on screen
            if (hero_screen_x_ >= 0.f) {
                ox = hero_screen_x_ - v.safe_x;
                oy = hero_screen_y_ - v.safe_y;
            }
            break;
    }
    const float vx = tx - ox, vy = ty - oy;
    if (std::fabs(vx) < dead && std::fabs(vy) < dead) return false;
    if (std::fabs(vx) >= std::fabs(vy)) *dx = vx < 0.f ? -1 : 1;
    else *dy = vy < 0.f ? -1 : 1;
    return true;
}

// PARITY: ENHANCEMENT the mouse's walking pad (Control: Fix)
void FieldScene::DrawFixedPad(GameCore &game) const {
    if (game.assets().settings.control != 2) return;
    const render::Viewport &v = game.view();
    const float cx = std::floor(v.safe_x + kFixedPadX), cy = std::floor(v.safe_y + kFixedPadY);
    const float r = kFixedPadR, arm = 22.f;
    const render::Color base{0.f, 0.f, 0.f, 0.30f}, lit{1.f, 1.f, 1.f, 0.45f};
    render::FillRect(cx - arm * 0.5f, cy - r, arm, 2.f * r, base);
    render::FillRect(cx - r, cy - arm * 0.5f, 2.f * r, arm, base);
    const PadInput &in = game.input();
    if (!in.TouchDown()) return;
    const float vx = static_cast<float>(in.touch_x()) - kFixedPadX, vy = static_cast<float>(in.touch_y()) - kFixedPadY;
    if (std::hypot(vx, vy) > r * 1.4f || (std::fabs(vx) < 10.f && std::fabs(vy) < 10.f)) return;
    if (std::fabs(vx) >= std::fabs(vy)) render::FillRect(vx < 0.f ? cx - r : cx + arm * 0.5f, cy - arm * 0.5f, r - arm * 0.5f, arm, lit);
    else render::FillRect(cx - arm * 0.5f, vy < 0.f ? cy - r : cy + arm * 0.5f, arm, r - arm * 0.5f, lit);
}

// PARITY: GLUE-ADAPTER the verified FOG_CONTROL's word (+0xf9d0) -> the 3D view
void FieldScene::ScriptFogColor(uint32_t word) {
    mode_.f8ac[(0xf9d0 - 0xf8ac) / 4] = static_cast<int32_t>(word);
    std::printf("field: fog colour 0x%08x\n", word);
}

// PARITY: GLUE-ADAPTER the chara records' words SetPaletteChangeTarget reads (FieldClass+0xc68 + k * 0xc8 + off)
int32_t FieldScene::PaletteCharaWord(int32_t k, int32_t off) const {
    return k >= 0 && k < game::fieldchr::kCharaMax ? chr_.c[static_cast<size_t>(k)].at(static_cast<size_t>(off)) : -1;
}

// The live GameClass / MenuClass / PaletteCtrlClass calls of the verified MoveScriptMain. The palette's ids are texture
// slots: 0x2c + chara image info, 0x6c / 0x6d the chip images, 0x6f.. the effect images (Milestone 106).
// PARITY: GLUE-ADAPTER the verified member / menu / palette functions on the records
int32_t FieldScene::ScriptGameCall(fieldscript::Fn f, const std::array<int32_t, 9> &a) {
    namespace fs_ = fieldscript;
    switch (f) {
        case fs_::kAddJp: {  // PARITY: ENHANCEMENT (Milestone 161, T50) the JP Multiplier beside the verified AddJp (game/cheats.h)
            const int m = cheats::Canary("mult") || !game_ ? cheats::kMultOne : game_->assets().settings.jp_mult;
            const int32_t jp = cheats::Scale(a[1], m, 0x7fffffff);
            if (jp != a[1]) std::printf("cheat: JP %d -> %d (member %d, %s)\n", a[1], jp, a[0], cheats::kMultName[m]);
            battle_.AddJp(a[0], jp);
            static const bool log = std::getenv("FFD_CHEAT_LOG") != nullptr;
            if (log && a[0] >= 0 && a[0] < 0x18)
                std::printf("cheat: JP member %d +%d -> %d\n", a[0], jp, static_cast<int>(MemberRecord(a[0])[0xc0]));
            return 0;
        }
        case fs_::kLearnMagic:  // GameClass::LearnMagic @ 0x3e6fdc
            if (a[1] >= 0 && a[1] <= 0xff) MemberRecord(a[0])[0x5c + (a[1] >> 3)] |= static_cast<uint8_t>(1u << (a[1] & 7));
            GiveStarterSkills("story");
            return 0;
        case fs_::kLearnMagicGlobal: GiveStarterSkills("story"); return 0;  // (T185; the party's list: EventSystem did it)
        case fs_::kEquip:
        case fs_::kUnEquip:
        case fs_::kChangeJob: {
            std::array<int, 8> party{};
            for (int i = 0; i < 8; ++i) party[static_cast<size_t>(i)] = events_vm_.PartySlot(i);
            const bool ok = battle_.MenuMemberCall(f, a[0], a[1], a[2], party, events_vm_.inventory());
            if (f == fs_::kChangeJob) GiveStarterSkills("job");
            return ok ? 1 : 0;
        }
        case fs_::kSetJobStatus: battle_.RecalcStats(a[0]); return 0;
        case fs_::kInitAbilitySlot: battle_.InitAbilitySlot(a[0]); return 0;
        case fs_::kSetMemberEquipStatus: battle_.RefreshEquipStatus(a[0]); return 0;
        case fs_::kIsImgWorkSet: return efx_ && efx_->ImgWorkSet(a[0]) ? 1 : 0;
        case fs_::kPalChange: pal::SetPaletteChange(pal_.c, pal_, a[0], a[1], a[2], a[3], a[4], a[5] != 0); return 0;
        case fs_::kPalIsChange: return pal::IsPaletteChange(pal_.c, a[0]) ? 1 : 0;
        case fs_::kPalPause: pal::PausePaletteChange(pal_.c, a[0]); return 0;
        case fs_::kPalRestart: pal::RestartPaletteChange(pal_.c, a[0]); return 0;
        case fs_::kPalOriginal: pal::ChangeOriginalPalette(pal_.c, a[0]); return 0;
        case fs_::kPalReset: pal::ResetPaletteChange(pal_.c, a[0]); return 0;
        default: return Unhandled("ScriptGameCall", f);
    }
}

// PARITY: GLUE-ADAPTER the verified SetNextMode(int, int) on the mode words (a script line's wait: main_wait / main_select;
// ModeMain goes back to main_main when the root event's wait is over)
void FieldScene::ScriptSetNextMode(int32_t mode, int32_t param) {
    struct Quiet final : CharaHost {  // (every WAIT asks for main_wait: no log line)
        using CharaHost::CharaHost;
        void SprintfStr(const char *, const char *, const char *) override {}
    } h(*this, chr_);
    game::fieldchr::SetNextMode(h, chr_, mode, param);
}

// PARITY: ENHANCEMENT log line
void FieldScene::LogPalette(const uint8_t *l) const {
    std::string what;
    const int kind = l[8], target = l[9];
    if (kind == 0) {
        if (target & 1) what += " map";
        if (target & 2) what += " charas";
        if (target & 4) what += " effects";
    } else if (kind == 1) {
        const Chara *ch = FindChara(target);
        what = " chara " + std::to_string(target) + " (image " + std::to_string(ch ? ch->image : -1) + ")";
    }
    std::printf("palette: mode %d colour %02x%02x%02x over %d ticks:%s\n", l[1], l[2], l[3], l[4],
                static_cast<int16_t>((l[5] << 8) | l[6]), what.empty() ? " none" : what.c_str());
}

// PARITY: GLUE-ADAPTER DrawMoveTriggerDamage's verified tests: 0 IsMovePlayerActiveOfTrigger, 1 IsDiseaseDamageEnabled,
// 2 IsDamagedPoison, 3 IsDamagedFloor
bool FieldScene::StepDamage(int which) const {
    if (!chr_.fconst) return false;
    FieldScene &f = const_cast<FieldScene &>(*this);
    if (which == 0) {
        TrigHost t(f);
        return game::fieldtrig::IsMovePlayerActiveOfTrigger(t, trig_);
    }
    CharaHost h(f, f.chr_);
    return which == 1   ? game::fieldchr::IsDiseaseDamageEnabled(h, chr_)
           : which == 2 ? game::fieldchr::IsDamagedPoison(h, chr_)
                        : game::fieldchr::IsDamagedFloor(h, chr_);
}

// PARITY: GLUE-ADAPTER the verified GetAfterPosition on the live records
int32_t FieldScene::AfterPositionOf(int32_t k) const {
    if (k < 0 || !chr_.fconst) return -1;
    FieldScene &f = const_cast<FieldScene &>(*this);
    CharaHost h(f, f.chr_);
    return h.GetAfterPosition(k);
}

// PARITY: ENHANCEMENT the view's zoom on the port's window
float FieldScene::ViewScale(int width, int height) const {
    if (width <= 0 || height <= 0) return 0.f;
    // Whole window pixels per i-mode texel (2 virtual px): scale = k / 2. The
    // same zoom is used on every map so it never jumps at a map change.
    const float natural = std::min(static_cast<float>(width) / kScreenW, static_cast<float>(height) / kScreenH);
    return std::max(0.5f, std::floor(natural * 2.f) * 0.5f);
}

// ---------------------------------------------------------------------------
// Tick

// FieldClass::MoveMessage @ 0x3c4c3c, then MoveSentence @ 0x3c6b44 (both VERIFIED: game/field_msg.cpp,
// game/field_sentence.cpp).
// Called by the verified MoveMainProcess at its own place in the tick (after MoveChara).
// PARITY: GLUE-ADAPTER
void FieldScene::TickMessage(GameCore &game) {
    msg_ticked_ = true;
    const bool took = RevealTick(game, true);
    MsgHost h(*this, &game);
    h.keys_taken = took;
    game::fieldmsg::MoveMessage(h, MsgConst(), msg_);
}

namespace {
// PARITY: ENHANCEMENT (Milestone 146, T17) the letters of a UTF-8 line
int Utf8Count(const std::string &s) {
    int n = 0;
    for (const char c : s) n += (static_cast<uint8_t>(c) & 0xc0) != 0x80;
    return n;
}
// PARITY: ENHANCEMENT (Milestone 146, T17) its first n letters
std::string Utf8Prefix(const std::string &s, int n) {
    size_t i = 0;
    for (int k = 0; i < s.size(); ++i)
        if ((static_cast<uint8_t>(s[i]) & 0xc0) != 0x80 && k++ == n) break;
    return s.substr(0, i);
}
}  // namespace

// PARITY: ENHANCEMENT (Milestone 146, PHASE2.md T17) "Message Text: Typed" (config.ini message_typing, default Typed; FFD_ORIGINAL=1 in
// tests and sweeps: Instant). Every script message of 1.2.0 asks for the instant speed (7,577 MESSAGE lines, speed byte 0), and the
// original's own typing mode (MoveMessage mode 1 @ 0x3c4d40) cannot show a page letter by letter (it sets the page's lines shown at once
// and types the line after them, outside the window), so the verified window keeps its page in state 3 and the port reveals that page's
// letters, one a tick; while it does, a key (KeyTrigger 0x1f03fe: Confirm, the d-pad) shows the rest and goes no further. Not for
// messages that time themselves (auto_ticks, flag 1: auto pages) or end in a choice (flag 8): they show at once, as the script wants.
// FFD_TYPE_CANARY=1: the setting on but the page shown at once (block typed must fail).
bool FieldScene::RevealOn(const GameCore &game) const {
    static const bool canary = [] { const char *c = std::getenv("FFD_TYPE_CANARY"); return c && *c; }();
    return game.assets().settings.message_typing && !canary && msg_.state == 3 && msg_.auto_ticks == 0 && !(msg_.flags & 9);
}

// PARITY: ENHANCEMENT (Milestone 146, T17) the letters of the page on screen (the lines DrawMessageText draws in state 3)
int FieldScene::PageLetters() const {
    const int pl = MsgConst().page_lines;
    const int first = msg_.page * pl, end = std::min(first + msg_.shown, msg_.count);
    int n = 0;
    for (int i = std::max(first, 0); i < end && i < static_cast<int>(msg_.lines.size()); ++i)
        n += Utf8Count(msg_.lines[static_cast<size_t>(i)].value_or(""));
    return n;
}

// PARITY: ENHANCEMENT (Milestone 146, T17) one tick of the reveal, before MoveMessage
bool FieldScene::RevealTick(GameCore &game, bool keys) {
    if (!RevealOn(game)) return false;
    if (reveal_serial_ != msg_serial_ || reveal_page_ != msg_.page) {
        reveal_serial_ = msg_serial_, reveal_page_ = msg_.page, reveal_ = 0, reveal_total_ = PageLetters();
        std::printf("message: typing page %d of #%d, %d letters (tick %llu)\n", msg_.page, msg_serial_, reveal_total_,
                    static_cast<unsigned long long>(game.ticks()));
    }
    if (reveal_ >= reveal_total_) return false;
    MsgHost h(*this, &game);
    static const bool log = std::getenv("FFD_TYPE_LOG") != nullptr;
    if (keys && h.KeyTrigger(0x1f03fe)) {
        std::printf("message: page completed by a key at %d of %d letters\n", reveal_, reveal_total_);
        reveal_ = reveal_total_;
        return true;
    }
    ++reveal_;
    if (log) std::printf("message: typed %d/%d tick %llu%s\n", reveal_, reveal_total_, static_cast<unsigned long long>(game.ticks()), keys ? "" : " pause");
    if (reveal_ == reveal_total_) std::printf("message: page typed out\n");
    return false;
}

// PARITY: ENHANCEMENT (Milestone 146, T17) the letters to draw this frame
// T42 (Milestone 158): a page the reveal has not started yet (the tick that leaves the scroll puts the next page in state 3 after this
// tick's RevealTick ran; a new message's first page the same) draws NO letter until the next tick starts it -- it drew the whole page
// for that tick (-1), then the typing began again from its first letter: the flash. FFD_T42_CANARY=1: the old -1.
int FieldScene::RevealBudget() const {
    static const bool canary = [] { const char *c = std::getenv("FFD_T42_CANARY"); return c && *c == '1'; }();
    if (!game_ || !RevealOn(*game_)) return -1;
    if (reveal_serial_ != msg_serial_ || reveal_page_ != msg_.page) return canary ? -1 : 0;
    return reveal_ >= reveal_total_ ? -1 : reveal_;
}

// PARITY: GLUE-ADAPTER
void FieldScene::TickSentence(GameCore &game) {
    SentHost h(*this, &game);
    game::fieldsent::MoveSentence(h, sent_);
}

// FieldClass::MoveMessageSelect @ 0x3c5834 (VERIFIED, game/field_msg.cpp) on the port's stand-in for the
// unported MenuWidget list: Up / Down move the cursor, Confirm / Start pick its row, Cancel picks the cancel
// row when IsSelectReturnEnabled.
// PARITY: ENHANCEMENT the pad UI of the choice list: the row goes to the VERIFIED MoveMessageSelect
void FieldScene::TickChoice(GameCore &game) {
    if (!choice_active_) return;
    PadInput &in = game.input();
    const int n = static_cast<int>(choice_labels_.size());
    MsgHost h(*this, &game);
    if (n > 0 && in.Repeat(Key::Up)) {
        choice_cursor_ = (choice_cursor_ + n - 1) % n;
        game.PlayUi(audio::UiSound::Select);
    } else if (n > 0 && in.Repeat(Key::Down)) {
        choice_cursor_ = (choice_cursor_ + 1) % n;
        game.PlayUi(audio::UiSound::Select);
    } else if (n > 0 && (in.Pressed(Key::Confirm) || in.Pressed(Key::Start))) {
        h.upd = {1, 1, choice_cursor_};
        game.PlayUi(audio::UiSound::Ok);
    } else if (in.Pressed(Key::Cancel) && game::fieldmsg::IsSelectReturnEnabled(msg_)) {
        h.upd = {1, 1, choice_cancel_};
        game.PlayUi(audio::UiSound::Cancel);
    }
    if (field_trace_ && h.upd.r40) std::fprintf(field_trace_, "W %d\n", h.upd.r48);
    if (game::fieldmsg::MoveMessageSelect(h, msg_)) return;
    choice_active_ = false;
    std::printf("choice: picked %d -> line %d tick %llu\n", msg_.sel_result, TrigHost(*this).SelectValue(msg_.sel_result),
                static_cast<unsigned long long>(game.ticks()));
}

// The soft-lock check (Milestone 105): a synchronous event holds the player, nothing on screen waits for a key (a
// message, a choice, the name screen, the menu, the battle) and nothing at all moved on for FFD_STUCK_TICKS ticks (default
// 1800 = 60 s): the running events' lines and waits, the map, the hero. Prints once per lock; run_tests.sh fails on it.
// PARITY: ENHANCEMENT test tooling (observer)
void FieldScene::CheckStuck() {
    static const int limit = [] {
        const char *e = std::getenv("FFD_STUCK_TICKS");
        return e && *e ? std::atoi(e) : 1800;
    }();
    uint64_t h = 1469598103934665603ull;
    const auto mix = [&h](int64_t v) { h = (h ^ static_cast<uint64_t>(v)) * 1099511628211ull; };
    bool held = false;
    const auto &vm = events_vm_.VmState();
    for (size_t i = 0; i < vm.counts.size(); ++i) {
        if (vm.counts[i] < 1 || vm.stacks[i][0].parallel != 0) continue;
        held = true;
        const auto &in = vm.stacks[i][static_cast<size_t>(vm.counts[i] - 1)];
        mix(static_cast<int64_t>(i)), mix(vm.counts[i]), mix(in.script), mix(in.line), mix(in.state);
        mix(vm.waits[i].counter);
    }
    const Chara &c = hero();
    mix(map_id_), mix(maps_loaded_), mix(c.px), mix(c.py), mix(msg_.state), mix(msg_.page), mix(msg_.shown);
    if (MessageBusy() || SentenceShown() || choice_active_ || battle_.active() || menu_.active()) held = false;
    if (!held || h != stuck_hash_) {
        stuck_hash_ = h;
        stuck_age_ = 0;
        return;
    }
    if (++stuck_age_ == limit)
        std::printf("field: STUCK for %d ticks: map %d, event %d holds the player\n", limit, map_id_, events_vm_.running_id());
}

// PARITY: GLUE-ADAPTER one tick: the VERIFIED SceneMain, or the menu / the battle that runs in its place; Start's pause and the test hooks are the port's
SceneId FieldScene::Tick(GameCore &game) {
    game_ = &game;
    if (sweep_) SweepBefore(game);
    if (efx_) efx_->StepPrev();  // (the effects' words the last tick showed: a still field draws them as they are)
    pal_.StepPrev();
    PadInput &in = game.input();
    if (!loaded_) {
        if (in.Pressed(Key::Menu) || in.Pressed(Key::Cancel)) {
            game.PlayUi(audio::UiSound::Cancel);
            return SceneId::Title;
        }
        return SceneId::Field;
    }
    if (!jobs_note_text_.empty() && !menu_.active()) {  // PARITY: ENHANCEMENT (T150) the load's message once the player waits for a key
        namespace fc = game::fieldchr;
        CharaHost h(*this, chr_);
        h.peek = true;
        const bool waiting = fc::IsMovePlayerActive(h, chr_) && chr_.c[static_cast<size_t>(chr_.player)].at(fc::kAction) == 1;
        jobs_note_wait_ = waiting ? jobs_note_wait_ + 1 : 0;
        if (jobs_note_wait_ >= 30) jobs_note_.Start(game, 0, std::exchange(jobs_note_text_, std::string()), true);
    }
    if (jobs_note_.open()) {  // PARITY: ENHANCEMENT (T150) the load's all-jobs message stops the field until OK
        if (!jobs_note_.Tick(game)) std::printf("field: all jobs message closed\n");
        return SceneId::Field;
    }
    // MoveMapName @ 0x3b56c4: a button press dismisses the map-name banner.
    // The menu covers the field and stops it (MenuClass runs instead of the
    // field modes).
    if (menu_.active()) {
        pal::PaletteSync(pal_.c, pal_);
        menu_.set_play_seconds(static_cast<int>(game.run().play_ms / 1000));
        menu_.Tick(game);
        if (!menu_.active()) {
            static const bool menu_ops = std::getenv("FFD_MENU_OPS") != nullptr;  // (STEP 4: a field cast / item drew from random())
            if (menu_ops && field_trace_) {
                int32_t r[31];
                int front = 0, rear = 0;
                GameRandState(r, &front, &rear);
                std::fprintf(field_trace_, "R %d %d", front, rear);
                for (const int32_t v : r) std::fprintf(field_trace_, " %d", v);
                std::fprintf(field_trace_, "\n");
            }
            TraceHandOver();
            if (field_trace_)  // GameClass+0x4e100, GetSaveSceneResultCode's word
                std::fprintf(field_trace_, "D 0x4e100 %02x000000\n", static_cast<unsigned>(menu_.save_result()) & 0xffu);
        }
        if (menu_.quit_to_title()) {
            std::printf("field: quick save -> title\n");
            gmain::SetWipe(game.main(), gmain::kTitle, 0, 0);  // (SuspendFunc / ConfigFunc, VERIFIED: SetWipe(1, 0, 0))
        }
        return SceneId::Field;
    }
    // Start: pause / resume the field outside battles (the battle pauses
    // itself). Windows that Start acknowledges keep it for that, and so does a script's "press a button" wait (KEY_INPUT,
    // wait kind 2: PadWord gives Start the Confirm bit; M171, T55's directed cases found Start pausing there instead).
    if (!battle_.active() && encount_fx_age_ < 0 && in.Pressed(Key::Start) && !MsgShown() && !choice_active_ &&
        !SentenceShown() && !KeyInputWaiting()) {
        paused_ = !paused_;
        game.PlayUi(paused_ ? audio::UiSound::Select : audio::UiSound::Cancel);
        std::printf("field: %s\n", paused_ ? "paused" : "resumed");
    }
    if (paused_) return SceneId::Field;
    struct Sync {  // GameClass::run @ 0x3d7830: PaletteCtrlClass::PaletteSync after every step of the main function
        PaletteLive &p;
        ~Sync() { pal::PaletteSync(p.c, p); }
    } const sync{pal_};
    // PARITY: ENHANCEMENT test hook (Milestone 150): FFD_BATTLE_AT's battle, once its tick has come (no event running)
    if (test_battle_at_ >= 0 && static_cast<long long>(game.ticks()) >= test_battle_at_ && !battle_.active() && !InBattlePause() &&
        !events_vm_.Running()) {
        test_battle_at_ = std::exchange(test_battle_next_, -1);
        std::printf("field: test battle %d at tick %llu\n", game.field_start_battle(), static_cast<unsigned long long>(game.ticks()));
        StartTestBattle(game);
    }
    // PARITY: ENHANCEMENT test hook (T180, block field_flash): FFD_FIELD_EFFECT_AT=<tick>@<an EFFECT line's bytes in hex>: a cutscene's line run alone
    if (static const char *const at = std::getenv("FFD_FIELD_EFFECT_AT"); at && std::strchr(at, '@') && static_cast<long long>(game.ticks()) == std::atoll(at)) {
        std::array<uint8_t, 32> l{0x25};
        const char *h = std::strchr(at, '@') + 1;
        for (size_t i = 1; i < l.size() && h[0] && h[1]; ++i, h += 2) l[i] = static_cast<uint8_t>(std::strtol(std::string(h, 2).c_str(), nullptr, 16));
        int32_t wait[6] = {};
        ScriptEffect(l.data(), wait);
    }
    // The battle pause (the verified ModeBattlePause): the transition over the still field, the battle, the reload.
    if (InBattlePause() && !battle_.active()) {
        const bool reload = (chr_.ctl.c20 >> 16) == 1;
        if (reload && field_trace_) std::fprintf(field_trace_, "M\n");
        SceneMainLive(game);
        if (reload) std::printf("battle: back to map %d\n", map_id_);
        return SceneId::Field;
    }
    ++anim_time_;
    // (MoveOblique / MoveMapZoom / MoveScroll run in the verified MoveMainProcess, the view mode update in the
    // verified SceneMain: Milestone 100.) --oblique (tests): tilt once the 3D view is entered and the script's own
    // OBLIQUE is done.
    static const int tilt = std::getenv("FFD_TILT_TICKS") ? std::atoi(std::getenv("FFD_TILT_TICKS")) : 0;  // (tests: how long it takes)
    if (view3d_.is_3d() && game.field_oblique() >= 0 && !view3d_.Busy() && view3d_.oblique() != game.field_oblique() &&
        !events_vm_.Running())
        game::fieldscr::SetOblique(field_const_.raw.data(), scr_, game.field_oblique(), tilt);
    if (battle_.active()) {
        if (!battle_.Tick(game)) {
            if (battle_.game_over()) {
                std::printf("field: game over -> title\n");
                return SceneId::Title;
            }
            TraceRand();  // (the battle drew from the same random())
            TraceHandOver();
        }
        return SceneId::Field;
    }

    // SetMapChange -> the next SceneMain is the map load's own tick (UpdateMode, ModeInit: LoadMap).
    if (pending_.active) {
        pending_.active = false;
        mode_load_ok_ = false;
        if (field_trace_) std::fprintf(field_trace_, "M\n");
        SceneMainLive(game);
        if (!mode_load_ok_) {
            loaded_ = false;
            std::printf("field: load failed: %s\n", error_.c_str());
            return SceneId::Field;
        }
        auto_queue_.clear();
        PassReport();
        return SceneId::Field;
    }

    Chara &h = hero();

    // The verified SceneMain: UpdateMode, the soft keys, ModeMain -> MoveMainProcess (CheckRangeEvent, MoveEvent,
    // the triggers' end, MoveChara; not during the port's battle: the original swaps the main func to the battle, so
    // field parallel events such as common event 261, which replays the field BGM, don't run over the battle tune)
    // and MovePlayer, the menu pause.
    SceneMainLive(game);
    CheckStuck();
    if (pending_.active) return SceneId::Field;
    // --start-event.
    while (!events_vm_.Running() && !auto_queue_.empty()) {
        const int id = auto_queue_.front();
        auto_queue_.erase(auto_queue_.begin());
        if (id == game.field_start_event() && maps_loaded_ == 1 && events_vm_.Start(id, 0, "--start-event") && field_trace_)
            std::fprintf(field_trace_, "E %d\n", id);
    }
    const bool busy =
        events_vm_.Running() || MessageBusy() || SentenceShown() || choice_active_ || battle_.active() || HeroBusy();

    if (busy) return SceneId::Field;
    if (control_logged_map_ != maps_loaded_) {
        // Regression probe (run_tests.sh post_checkpoint): the state the
        // player gets control in after each map load.
        control_logged_map_ = maps_loaded_;
        std::printf("field: control on map %d at (%d,%d): hero drawn %d, view %s, zoom %d (default %d), oblique %d\n",
                    map_id_, h.cx, h.cy, h.drawn ? 1 : 0, view3d_.is_3d() ? "3D" : "flat", view3d_.zoom(),
                    field_const_.zoom_default, view3d_.oblique());
    }
    return SceneId::Field;
}

// ---------------------------------------------------------------------------
// Drawing

// PARITY: GLUE-ADAPTER the chara the view follows (FieldClass+0x9d78, SetLookChara): its presentation record, else the hero's
const Chara &FieldScene::LookChara() const {
    for (const Chara &c : charas_)
        if (c.rec >= 0 && c.rec == chr_.look) return c;
    return hero();
}

// PARITY: GLUE-ADAPTER the member record's look bytes
game::fieldchr::MemberLook FieldScene::MemberLook(int32_t member) const {
    if (member < 0 || member >= ability::kRosterSize) return {-1, 0, 0};
    const ability::MemberImage &m = battle_.Record(member);
    return {ability::S16(&m[0xb6]), m[0xb8], m[0xb9]};
}

// PARITY: GLUE-ADAPTER accessor
int FieldScene::HeroImage() const {
    const int image = MemberLook(events_vm_.PartySlot(0)).image;
    return image < 0 ? kHeroChara : image;
}


// PARITY: PLATFORM texture cache
const LoadedTexture *FieldScene::CharaTexture(int image, int palette) {
    if (image < 0 || !game_) return nullptr;
    const auto key = std::make_pair(image, palette);
    auto it = chara_tex_.find(key);
    if (it != chara_tex_.end()) return it->second.tex.id ? &it->second : nullptr;
    LoadedTexture &t = chara_tex_[key];
    const GameAssets &a = game_->assets();
    const std::string name = CharaFile(a, image, palette);
    std::string why;
    if (!LoadTextureWithOverride(a, name, &t, &why)) {
        std::printf("field: chara %s: %s\n", name.c_str(), why.c_str());
        return nullptr;
    }
    std::printf("field: chara sheet %s = %s (%dx%d%s)\n", name.c_str(), t.source.c_str(), t.tex.width, t.tex.height,
                t.kind == OverrideKind::Imode ? ", i-mode override, GL_NEAREST" : "");
    return &t;
}

// PARITY: ENHANCEMENT the port's 3D view: a large prop scales with the map
bool FieldScene::IsStructureImage(const LoadedTexture &lt) {
    // Logical (Android-pixel) size: i-mode objects are half size, drawn 2x.
    const bool own = lt.layout == ArtLayout::Field;  // (a sheet of i-mode's own layout: Android's size)
    const int w = own ? lt.logic_w : lt.tex.width * lt.draw_scale, h = own ? lt.logic_h : lt.tex.height * lt.draw_scale;
    const bool walker = (w == kCharaGridCols * kCharaGridPx && h == kCharaGridRows * kCharaGridPx) ||
                        (w == 80 && (h == 144 || h == 72)) || (h == 72 && (w == 48 || w == 64));
    const bool airship = w == 224 && h == 160;
    const bool strip = w == 2 * (h * 2 / 3) && h % 3 == 0;
    return !walker && !airship && !strip && w > kCellPx;
}

// The sprite just drawn, as it lies in the window: steps against the map (B7, P3: --interp-check), its distance from its place in the
// tilted view, and for FFD_GRID_SHOTS what may lie off the map's pixel grid (whatever moves; Android's pictures).
// PARITY: ENHANCEMENT test tool
void FieldScene::ProbeSprite(const Chara &c, const CharaSpot &spot) {
    if (!spr_.any) return;
    const float k = probe_.on ? probe_.scale : game_->view().scale;
    CharaCam(c.rec);
    LogShakeChara(c, spot);
    if (probe_.on && interp::Enabled()) {
        const std::array<float, 2> s0 = CharaShake(c.rec, 0.f), s1 = CharaShake(c.rec, 1.f);
        interp::ScreenPos(c.player ? std::string("hero") : "chara#" + std::to_string(c.id), (spot.sx + spr_.dx + spr_.ax) * k, (spot.sy + spr_.dy + spr_.ay) * k,
                          -probe_.cam_x * k, -probe_.cam_y * k, (static_cast<float>(c.px - c.prev_px + c.ox - c.prev_ox) + s1[0] - s0[0]) * k,
                          (static_cast<float>(c.py - c.prev_py + c.oy - c.prev_oy - c.hop + c.prev_hop) + s1[1] - s0[1]) * k, -probe_.cam_dx * k,
                          -probe_.cam_dy * k, probe_.cut);
    }
    if (!probe_.on) {
        const float off = k * std::max(std::fabs(spot.sx + spr_.dx + spr_.ax - spot.px), std::fabs(spot.sy + spr_.dy + spr_.ay - spot.py));
        ++spr_.tilted, spr_.tilted_bad += off > 1.01f;
        spr_.tilted_max = std::max(spr_.tilted_max, off);
    }
    if (grid_log_ && (spr_.android || c.player || (c.px | c.py) & 1 || c.px != c.prev_px || c.py != c.prev_py || c.hop != c.prev_hop || c.ox != c.prev_ox || c.oy != c.prev_oy))
        grid_skip_.push_back({spr_.box[0], spr_.box[1], spr_.box[2], spr_.box[3]});
}

// PARITY: GLUE-ADAPTER the verified FieldClass::DrawMapAll / SortIndexOfChara / GameClass::IndexSort (game/field_fx.cpp,
// Milestone 103) decide what draws and in which order (the layers below / above the split +0xdc2c, the charas with
// their chip bands and feet rows, the shake); the renderer draws each entry (draw_layer, DrawCharaVerified at the
// port's interpolated spot). Live inputs: GameClass+8 = 0 (FFD), the field effects' list (F+0xdc60 /
// +0xe460: FieldEffects)
// (PARITY-TODO(FieldClass::MoveEffect @ 0x3c7754: the MtxEfcCtrl list F+0xdc60 / +0xe460)), and in the 3D view
// UnProjectRatio's depth = 1 / (1 + the port's billboard scale) (nearer = larger = later, as the original's z / w).
void FieldScene::DrawMapAndCharas(float alpha, const CharaProject &project,
                                  const std::function<void(size_t)> &draw_layer) {
    struct Item {
        const LoadedTexture *tex = nullptr;
        int rec = -1;  // the chara record (DrawCharaVerified)
        CharaSpot spot;
        int image = -1;  // fldchr image (PALETTE target)
    };
    std::array<Item, 64> by_rec{};
    std::array<bool, 64> have{};
    std::array<const Chara *, 64> who{};
    // (T118, Milestone 203: FFD_T118_CANARY=hidden -- the charas without both draw bits 0xc00 drawn too, after the verified list; the
    // sweep's hidden rule must fail)
    static const bool t118_hidden = [] { const char *e = std::getenv("FFD_T118_CANARY"); return e && !std::strcmp(e, "hidden"); }();
    std::array<bool, 64> listed{};
    for (const Chara &c : charas_) {
        if ((!c.drawn && !t118_hidden) || c.rec < 0 || c.rec >= 64) continue;
        static const int hidden = std::getenv("FFD_HIDE_CHARA") ? std::atoi(std::getenv("FFD_HIDE_CHARA")) : -1;  // (tests: the picture without it)
        if (c.id == hidden && !c.player) continue;
        // Image 0 has no sheet (there is no fldchr0): such charas are camera
        // targets / triggers and draw nothing.
        if (!c.player && c.image <= 0) continue;
        const LoadedTexture *t = CharaTexture(c.image, c.palette);
        if (!t || !t->tex.id) continue;
        const float wx = static_cast<float>(c.prev_px) + static_cast<float>(c.px - c.prev_px) * alpha;
        const float wy = static_cast<float>(c.prev_py) + static_cast<float>(c.py - c.prev_py) * alpha;
        if (interp::Enabled()) {
            const std::string ch = c.player ? std::string("hero") : "chara#" + std::to_string(c.id);
            interp::Sample(ch + ".x", wx, static_cast<float>(c.prev_px), static_cast<float>(c.px));
            interp::Sample(ch + ".y", wy, static_cast<float>(c.prev_py), static_cast<float>(c.py));
        }
        // +0x14 (MoveCharaActionOfJump's parabola) and the offsets +0x34 / +0x38, interpolated like the position
        const auto mix = [alpha](int a, int b) { return static_cast<float>(a) + static_cast<float>(b - a) * alpha; };
        const float lift = mix(c.prev_hop, c.hop);
        CharaCam(c.rec);
        const std::array<float, 2> sh = CharaShake(c.rec, alpha);
        const float cox = mix(c.prev_ox, c.ox) + sh[0], coy = mix(c.prev_oy, c.oy) + sh[1];
        CharaSpot spot;
        if (!project(wx + kCellPx * 0.5f + cox, wy + kCellPx + coy, lift,
                     &spot))
            continue;
        if (c.player) {
            hero_screen_x_ = spot.sx;
            hero_screen_y_ = spot.sy - 16.f * spot.scale;  // feet -> body centre
            if (EncountDrawn() && (EncountImodeStyle() || (encount_blk_.w[4] & 2))) {
                // Encounter flag 2 (CreateEncountEffectScreen clears the
                // hero's 0xc00 draw bits): the map is captured without the
                // hero, who DrawEncountEffect draws unscaled on top (the
                // i-mode look; Android's type 0 zooms the hero too).
                encount_hero_ = {c.rec, spot};
                continue;
            }
        }
        who[static_cast<size_t>(c.rec)] = &c;
        by_rec[static_cast<size_t>(c.rec)] = {t, c.rec, spot, chr_.c[static_cast<size_t>(c.rec)].at(0x04)};
        have[static_cast<size_t>(c.rec)] = true;
    }
    // The verified order (SortIndexOfChara on the live records).
    namespace ffx = game::fieldfx;
    struct SortLive final : ffx::SortHost {
        FieldScene &f;
        const std::array<Item, 64> &items;
        const std::array<bool, 64> &have;
        int32_t last = 0;
        SortLive(FieldScene &s, const std::array<Item, 64> &i, const std::array<bool, 64> &h) : f(s), items(i), have(h) {}
        int32_t EffectKey(int32_t i) override { return f.efx_ ? f.efx_->Key(i) : 0; }
        const game::fieldchr::Layer &LayerAt(int32_t j) override { return f.chr_.map.layers[j]; }
        int32_t LayerScroll(int32_t, int32_t) override { return 0; }  // (3D only: the depth below stands in)
        uint32_t ChipFlags(uint32_t hi, uint32_t lo) override {
            const fs::ChipAttribute *at = f.Attr(static_cast<uint16_t>(hi << 8 | lo));
            return at ? at->flags : 0;
        }
        uint32_t AttrEffect(uint8_t a) override {
            return static_cast<uint32_t>(game::fieldchr::AttributeEffectToFlags(a));
        }
        const game::fieldchr::Chara &CharaAt(int32_t k) override {
            last = k;
            return f.chr_.c[static_cast<size_t>(k)];
        }
        int8_t ConstByte(int32_t off) override { return static_cast<int8_t>(f.chr_.fconst[off]); }
        void UnProjectRatio(const float[3], float out[4]) override {
            const float sc = have[static_cast<size_t>(last)] ? items[static_cast<size_t>(last)].spot.scale : 1.f;
            out[0] = out[1] = 0.f;
            out[2] = 1.f / (1.f + std::max(sc, 0.f));
            out[3] = 1.f;
        }
    } sh(*this, by_rec, have);
    ffx::SortView sv;
    sv.mode3d = view3d_.is_3d() ? 1 : 0;
    sv.fl0 = static_cast<uint8_t>(fx_shake_.w[2]);
    sv.shake_x = fx_shake_.w[6];
    sv.shake_y = fx_shake_.w[7];
    sv.shake_bits[0] = static_cast<uint32_t>(fx_shake_.w[13]);
    sv.shake_bits[1] = static_cast<uint32_t>(fx_shake_.w[14]);
    sv.effect_count = efx_ ? efx_->Count() : 0;  // Milestone 104: the field effects (F+0xdc60 / +0xe460)
    sv.map_w = chr_.map.width;
    sv.map_h = chr_.map.height;
    sv.split = chr_.dc2c;
    sv.layer_count = chr_.map.layer_count;
    EffectGfx eg;
    if (game_) {  // (T166: a tint or flash over the original's whole screen covers the whole view)
        const render::Viewport &v = game_->view();
        eg.screen = {static_cast<float>(v.vw) * 0.5f, static_cast<float>(v.vh) * 0.5f, static_cast<float>(v.vw), static_cast<float>(v.vh)};
        eg.fill_view = true;  // (T180)
        static const bool log = std::getenv("FFD_SCREEN_EFC_LOG") != nullptr;
        if (log)
            eg.screen_log = [w = v.vw, h = v.vh](float l, float t, float r, float b) {
                static std::string last;
                char s[160];
                std::snprintf(s, sizeof s, "screen effect: %d,%d .. %d,%d in %dx%d: %s", static_cast<int>(l), static_cast<int>(t), static_cast<int>(r), static_cast<int>(b), w, h,
                              l <= 0.5f && t <= 0.5f && r >= static_cast<float>(w) - 0.5f && b >= static_cast<float>(h) - 0.5f ? "whole" : "BOX");
                if (last != s) std::printf("%s\n", s), last = s;
            };
    }
    panel_seen_ = false;
    if (game_ && game_->assets().imode_art) eg.panel = [this] { return PanelSeen(); };
    if (sv.effect_count > 0) {
        efx_->Bind(eg);
        eg.m.c = static_cast<float>(game_->view().vw) * 0.5f + cam_rest_x_, eg.m.f = static_cast<float>(game_->view().vh) * 0.5f + cam_rest_y_;
        eg.origin_x = eg.m.c, eg.origin_y = eg.m.f;
        static const bool t70_canary = std::getenv("FFD_T70_CANARY") && *std::getenv("FFD_T70_CANARY");
        EffectGfx::g_t70_canary = t70_canary;
        // The 3D view's billboards: the plane point (map pixels from the look point) and the height.
        eg.project = [&](float x, float y, float z, float *sx, float *sy, float *k) {
            CharaSpot sp;
            if (!project(look3d_x_ + x, look3d_y_ + y, -z, &sp)) return false;
            *sx = sp.sx, *sy = sp.sy, *k = sp.scale;
            return true;
        };
        efx_->BeginFrame(alpha);
    }
    // The verified DrawMapAll walks the sorted list: every entry's draw on the port's renderer.
    struct Draws final : ffx::MapAllGfx {
        std::function<void(int32_t)> effect, chara, layer;
        void SetDepthTest(bool) override {}  // (the port draws in order, without a depth buffer)
        void DrawEffect(int32_t i) override { effect(i); }
        void DrawChara(int32_t k) override { chara(k); }
        void DrawMapChips(int32_t j, int32_t, int32_t) override { layer(j); }  // (the interpolated scroll: DrawFlat / Draw3D)
        int32_t ScrollCur(int32_t, int32_t) override { return 0; }
    } draws;
    draws.effect = [&](int32_t i) {
        if (grid_log_) return;  // (the grid shots: scaled glows have no grid)
        eg.roots.clear();
        efx_->DrawListed(i, eg, sv.mode3d == 1);
        if (!eg.roots.empty()) CheckBillboard(efx_->Efc(i), eg.roots);
    };
    draws.layer = [&](int32_t j) { draw_layer(static_cast<size_t>(j)); };
    draws.chara = [&](int32_t k) {
        if (k >= 64 || !have[static_cast<size_t>(k)]) return;
        listed[static_cast<size_t>(k)] = true;
        const Item &it = by_rec[static_cast<size_t>(k)];
        if (it.spot.fog >= 0.999f) return;  // lost in the fog
        // Milestone 92: the verified FieldClass::DrawChara / MtxAnmCtrl::Draw (field_chara_draw.cpp).
        const float scale = IsStructureImage(*it.tex) ? it.spot.map_scale : it.spot.scale;
        {
            const TexColorScope colours(pal_.At(0x2c + it.image, alpha));
            DrawCharaVerified(it.rec, it.spot, scale, true);
        }
        // (C1, M211: the 3D world maps' structures keep the port's size -- V5, DECLINED by the user 2026-12-20: "This picture is
        // fine" -- so C1 counts the box the port draws them in as known, every other pixel still compared)
        if (spr_.any && scale != it.spot.scale && C1ShotPending()) {
            const render::Viewport &v = game_->view();
            AddC1Known("structure", spr_.box[0] / v.scale, spr_.box[1] / v.scale, spr_.box[2] / v.scale, spr_.box[3] / v.scale, v.vw, v.vh);
        }
        ProbeSprite(*who[static_cast<size_t>(k)], it.spot);
        if (it.spot.fog > 0.004f) {
            // Same linear fog as the chips (GL_FOG): a fog-coloured silhouette over the sprite at alpha = fog share.
            render::Color fc = view3d_.FogColor();
            fc.a = it.spot.fog;
            render::SetSilhouette(true, fc);
            DrawCharaVerified(it.rec, it.spot, scale, false);
            render::SetSilhouette(false);
        }
    };
    SpriteLogFrame();
    if (chr_.fconst && chr_.map.layers) ffx::DrawMapAll(sh, draws, sv);
    if (t118_hidden)
        for (int32_t k = 0; k < 64; ++k)
            if (have[static_cast<size_t>(k)] && !listed[static_cast<size_t>(k)]) draws.chara(k);
    if (sv.effect_count > 0) efx_->EndFrame();  // (what this frame's draw and blend wrote is taken back)
}

namespace {

// GameClass::DrawWindow's look: i-mode's window box (game/imode_window.h; M153: replaces the port's gradient window) at the original's
// rectangle in the 640 x 384 layout. The dialogue, the choices, the sentence pages and the field's windows (game/field_window.cpp) use it.
// PARITY: ENHANCEMENT i-mode's box
void MsgWindow(GameCore &game, float x, float y, float w, float h) {
    const render::Viewport &v = game.view();
    imode::DrawBox(game, std::floor(v.safe_x + x), std::floor(v.safe_y + y), w, h);
}

}  // namespace

// (the first row's draw y under the window's top: the pixel font's ink starts 0 px under its line)
constexpr float kChoiceInk = 14.f;

// FieldClass::DrawMessageSelect @ 0x3c58b0 draws the list widget (flag 8): the window at StartMessageSelect's
// rectangle, one 24 px row per label.
// PARITY: ENHANCEMENT the choice list drawn by the port (the rows and the box are StartMessageSelect's)
void FieldScene::DrawChoice(GameCore &game) {
    if (!choice_active_ || !(msg_.flags & 8)) return;
    const render::Viewport &v = game.view();
    const render::BitmapFont &font = game.assets().font;
    const game::fieldmsg::SelectList &l = choice_list_;
    const imode::FrameScreen screen("choice");
    // (M153: the box grown 20 px to the left of StartMessageSelect's rectangle, so the hand of THE T26 STYLE stands inside its frame)
    // T82 (Milestone 177, ENHANCEMENT, THE T26 STYLE + TEXT ROOM): the rows at the menus' one pitch (field_menu_t26's kRow, 12 i-mode px)
    // instead of the original's 48 px, the first ink row 7 i-mode px under the window's top and the last 7 above its bottom (frame 3 + 4
    // free, the same at both ends), the window as tall as its rows: 24 n + 20. Its anchor stays the verified one -- the top (pos 0 / 2) or
    // the bottom on the message window (pos 1: 0x124 = the message window's top, 286 since M155's 6 px growth), 2 i-mode px apart from it
    // as the gil box (T81; pos 0: 2 i-mode px under it). The rows shown are the
    // verified rectangle's (h = 48 n + 4, at most 0x120). FFD_T82_CANARY=row: the second row 1 i-mode px lower (check_t82 must fail);
    // =old: the 48 px rows as before.
    static const std::string t82 = [] { const char *e = std::getenv("FFD_T82_CANARY"); return e ? std::string(e) : std::string(); }();
    const int visible = std::max(1, static_cast<int>((l.h - 4.f) / 48.f));
    const bool old = t82 == "old";
    // (Milestone 188, TEXT ROOM, found by the crawler's long DIVERGE route: a label with a descender -- "05 Shimmering Steel" -- reaches 1
    // i-mode px lower than the room under the last row: the window is 1 i-mode px taller when one of its labels has one. FFD_C3_CANARY=
    // descender: the old height -> the TEXT ROOM check fails on the 11:510 jukebox)
    static const bool desc_canary = [] { const char *e = std::getenv("FFD_C3_CANARY"); return e && !std::strcmp(e, "descender"); }();
    bool desc = false;
    for (const std::string &s : choice_labels_) desc = desc || s.find_first_of("gjpqy,;") != std::string::npos;
    desc = (desc || render::langfont::Active()) && !old && !desc_canary;  // (Milestone 221: a full-width character is as low as a descender)
    const float row = old ? 48.f : 24.f, wh = old ? l.h : row * static_cast<float>(visible) + 20.f + (desc ? 2.f : 0.f);
    const float wy = old ? l.y : msg_.pos == 1 ? 286.f - 4.f - wh : msg_.pos == 0 ? l.y + 4.f : l.y;
    MsgWindow(game, l.x - 20.f, wy, l.w + 20.f, wh);
    // T113 (b) (M182, ENHANCEMENT, THE T26 STYLE): the hand and its rows centred left / right in the window: the block from the hand's ink
    // (17 i-mode px before the label, its ink 1 i-mode px in) to the widest label's end (its 1-px shadow) with the same room on both sides,
    // on the i-mode pixel grid; was the label 50 px from the window's left whatever its width. FFD_T113_CANARY=left: the old place.
    static const bool t113_left = [] { const char *e = std::getenv("FFD_T113_CANARY"); return e && !std::strcmp(e, "left"); }();
    int widest = 0;
    for (const std::string &s : choice_labels_) widest = std::max(widest, render::BitmapFont::TextWidth(s, kMsgScale));
    const float block = 32.f + static_cast<float>(widest), room = std::floor((l.w + 20.f - block) * 0.25f) * 2.f;
    const float label_x = old || t113_left || room < 6.f ? l.x + 30.f : l.x - 20.f + room + 32.f;
    const float top = old ? std::floor(v.safe_y + l.y + 2.f) + 14.f : std::floor(v.safe_y + wy) + kChoiceInk;
    // (Milestone 188: the rows shown by THE SCROLL RULE -- the row above the hand in view on the way up, no margin down: padlist::ViewTop)
    const int n_labels = static_cast<int>(choice_labels_.size());
    reach::List("choice", choice_cursor_, n_labels);  // (T121, M189)
    choice_top_ = padlist::ViewTop(choice_top_, choice_cursor_, visible, n_labels);
    const int first = old ? std::clamp(choice_cursor_ - visible + 1, 0, std::max(0, n_labels - visible)) : choice_top_;
    static const bool t82_log = std::getenv("FFD_T82_LOG") != nullptr;
    if (t82_log) std::printf("t82: window %.0f %.0f %.0f %.0f rows %d block %.0f %.0f desc %d\n", l.x - 20.f, wy, l.w + 20.f, wh,
                             std::min(visible, n_labels), label_x - 32.f, label_x + static_cast<float>(widest), desc ? 1 : 0);
    // T121 (Milestone 188; T120 (5) (b)'s arrows): a choice longer than its window shows blinking arrows at the window's top / bottom edge
    // while rows are hidden above / below (the menus' grey arrow, 15 ticks on / 15 off; i-mode has no up / down arrow picture)
    if (!old && n_labels > visible && (game.ticks() / 15) % 2 == 0) {
        const float ax = std::floor(v.safe_x + l.x - 20.f + (l.w + 20.f) * 0.5f), ay0 = std::floor(v.safe_y + wy);
        for (int i = 0; i < 4; ++i) {  // (whole i-mode pixels: 1, 3, 5, 7 wide)
            const float fi = 2.f * static_cast<float>(i);
            if (first > 0) render::FillRect(ax - fi, ay0 + 2.f + fi, 2.f * fi + 2.f, 2.f, menu::kGrey);
            if (first + visible < n_labels) render::FillRect(ax - fi, ay0 + wh - 4.f - fi, 2.f * fi + 2.f, 2.f, menu::kGrey);
        }
    }
    for (int i = first; i < static_cast<int>(choice_labels_.size()) && i < first + visible; ++i) {
        const bool sel = i == choice_cursor_;
        const float ty = top + static_cast<float>(i - first) * row + (old ? 2.f : 0.f) + (t82 == "row" && i - first == 1 ? 2.f : 0.f);
        if (t82_log) std::printf("t82: row %d y %.0f\n", i - first, ty - std::floor(v.safe_y));
        const float tx = std::floor(v.safe_x + label_x) - 30.f;
        // (THE T26 STYLE, M153: the chosen label black + yellow one i-mode pixel up-left, the hand 17 / 5 i-mode px before it)
        if (sel) menu::ChosenAt(game, choice_labels_[static_cast<size_t>(i)], tx + 30.f, ty, static_cast<int32_t>(game.ticks()), kMsgScale);
        else font.Draw(choice_labels_[static_cast<size_t>(i)], tx + 30.f, ty, kMsgScale, kWhite, kShadow);
    }
}

// The pixels of game/field_window.cpp: the port's window, font and fills at the original's positions.
// PARITY: GLUE-ADAPTER drawing calls of the VERIFIED field windows (Milestone 107) -> the renderer
struct FieldScene::WinGfx final : fieldwin::Gfx {
    const FieldScene &f;
    GameCore &g;
    float scroll = 0.f;          // the page scroll's offset between two ticks
    float clip_top = -1e9f, clip_bottom = 1e9f;
    WinGfx(const FieldScene &scene, GameCore &game) : f(scene), g(game) {}
    static render::Color C(int32_t c) {  // (with its alpha: the file's Rgba drops it)
        render::Color r = Rgba(static_cast<uint32_t>(c));
        r.a = static_cast<float>(c & 0xff) / 255.f;
        return r;
    }
    float X(float x) const { return std::floor(g.view().safe_x + x); }
    float Y(float y) const { return std::floor(g.view().safe_y + y); }
    void FontSize(int32_t) override {}  // (the pixel font has one size)
    int32_t StringWidth(const std::optional<std::string> &s) override {
        return s ? render::BitmapFont::TextWidth(*s, kMsgScale) : 0;
    }
    // PARITY: ENHANCEMENT (M155, TEXT ROOM AND ONE FONT) the message window grows 3 i-mode px up so its first line has its room under the
    // frame; the speaker's name box above it is 22 i-mode px tall (was 18) and stands 5 i-mode px higher with its name (lift), so it still
    // meets the grown window. The verified places and calls are unchanged; only the drawn rectangles and the name's line move.
    float lift = 0.f;
    // PARITY: ENHANCEMENT (T81, Milestone 177, TEXT ROOM + THE T26 STYLE) the gil window: the verified DrawMoneyWindow's 168 px box was sized
    // for Android's font and stood where the grown message window (M155) now reaches. Drawn as wide as the widest amount the game allows
    // (8 digits: 99999999 = SetMoney's cap; 8 x the pixel font's widest digit) + TEXT ROOM's free px (below), the amount right-aligned inside; its left edge on the message window's left edge
    // (x 80: the verified place is left, and the YES_NO window takes the right side above the message window), 2 i-mode px above the
    // grown window (pos 1) or below it (pos 0); with no message window (pos 2) the
    // verified top-left place. money_pos >= 0 turns this on; the verified call's text place moves by the same offset (money_dx / dy).
    // FFD_T81_CANARY=old: the verified rectangle as drawn before (check_t81.py must fail).
    int32_t money_pos = -1;
    float money_dx = 0.f, money_dy = 0.f;
    void Window(int32_t x, int32_t y, int32_t w, int32_t h, int32_t) override {
        const imode::FrameScreen screen("fieldwin");
        // (C2, Milestone 190: the dialogue's page window -- its text scrolls out and in by the verified message state, the window stays)
        if (money_pos < 0 && h >= 80) textroom::MayBeEmptyNext();
        float fy = static_cast<float>(y), fh = static_cast<float>(h);
        static const bool t81_old = [] { const char *e = std::getenv("FFD_T81_CANARY"); return e && !std::strcmp(e, "old"); }();
        if (money_pos >= 0) {
            // (the pixel font is proportional: 8 times the widest digit, not "99999999")
            int most = 0;
            for (char d = '0'; d <= '9'; ++d) most = std::max(most, render::BitmapFont::TextWidth(std::string(8, d) + " " + SystemMessage(0xcb), kMsgScale));
            const float widest = static_cast<float>(most);
            // (TEXT ROOM in the original's units: the 3 i-mode px frame + 6 free at the sides, + 3 free above / below the ink: the text
            //  18 px from the left frame's outside, its right end 18 px from the right one (the last glyph's 2 blank i-mode px make the
            //  ink's 10), the box 22 i-mode px tall with the line centred)
            float nx = static_cast<float>(x), ny = fy, nw = static_cast<float>(w), nh = fh;
            if (!t81_old) {
                nw = widest + 38.f, nh = 44.f;
                nx = money_pos == 2 ? static_cast<float>(x) : 80.f;
                ny = money_pos == 1 ? 0x124 - 6.f - 4.f - nh : money_pos == 0 ? 92.f + 4.f : fy;
            }
            money_dx = t81_old ? 0.f : (nx + nw - 18.f) - static_cast<float>(x + w - 24);
            money_dy = ny - fy + (nh - fh) * 0.5f;
            // T109 (Milestone 194): the amount's ink LEVEL in its one-line box (4 / 4 i-mode px; centring the cell left it 3 / 5); canary fieldlevel: the old place
            if (!t81_old && !textroom::Canary("fieldlevel")) money_dy += 2.f;
            if (std::getenv("FFD_T81_LOG"))
                std::printf("t81: gil box pos %d at %.0f %.0f %.0f %.0f widest %.0f\n", money_pos, nx, ny, nw, nh, widest);
            MsgWindow(g, nx, ny, nw, nh);
            return;
        }
        // FFD_TEXTROOM_CANARY=namebox (tests): the old sizes -> check_textroom.py fails on "fieldwin"
        static const bool canary = textroom::Canary("namebox");
        if (canary) lift = 0.f;
        else if (w == 0x1e0 && h == 0x5c) fy -= 6.f, fh += 6.f;
        else if (h == 0x24 && lift > 0.f) fy -= lift + 4.f, fh += 8.f, name_box_y = fy, name_box_h = fh;
        // PARITY: ENHANCEMENT (Milestone 223, TEXT ROOM; Korean only in effect) the original does not wrap Korean, and 13 of its messages have a line
        // longer than the window's 420 px in the port's font: the window grows to the right by what the message's longest line needs
        float more = 0.f;
        if (w == 0x1e0 && h == 0x5c && render::langfont::Tall())
            for (const fieldmsg::Line &t : f.msg_.lines)
                if (t) more = std::max(more, std::ceil(static_cast<float>(render::BitmapFont::TextWidth(t->substr(0, t->find_last_not_of(' ') + 1), kMsgScale) - 420) * 0.5f) * 2.f);
        MsgWindow(g, static_cast<float>(x), fy, static_cast<float>(w) + more, fh);
    }
    bool name_level = false;                    // T109 (M194): the speaker's name centred by its ink in its box
    float name_box_y = 0.f, name_box_h = 0.f;   // (the name box as drawn)
    int budget = -1;  // T17 (ENHANCEMENT): the letters still to draw on the typed page (-1: all)
    float text_dy = 0.f;  // T39 (ENHANCEMENT): the message window's lines 1 i-mode px up: a full page centred up and down (8 / 7 px)
    void String(const std::optional<std::string> &s, int32_t x, int32_t y, int32_t anchor, int32_t rgba) override {
        if (!s) return;
        const float tw = static_cast<float>(render::BitmapFont::TextWidth(*s, kMsgScale));
        std::string part;
        const std::string *text = &*s;
        if (budget >= 0) {  // (placed by the whole line, as the verified draw does: the letters never move while typing)
            const int n = Utf8Count(*s);
            if (budget == 0) return;
            if (budget < n) part = Utf8Prefix(*s, budget), text = &part;
            budget = std::max(0, budget - n);
        }
        const float th = static_cast<float>(render::BitmapFont::kCellH * kMsgScale);
        const float px = static_cast<float>(x) - (anchor & 2 ? tw * 0.5f : anchor & 4 ? tw : 0.f) + money_dx;
        float py = static_cast<float>(y) + scroll - (anchor & 0x10 ? th * 0.5f : 0.f) - lift + text_dy + money_dy;
        if (int il = 0, it = 0, ir = 0, ib = 0; name_level && name_box_h > 0.f && render::BitmapFont::InkBox(*s, &il, &it, &ir, &ib)) {
            const float ink_h = static_cast<float>((ib - it + 2) * kMsgScale);  // (the ink and its 1-texel shadow)
            py = name_box_y + std::floor((name_box_h - ink_h) * 0.25f) * 2.f - static_cast<float>(it * kMsgScale);
        }
        if (money_pos >= 0 && std::getenv("FFD_T81_LOG"))
            std::printf("t81: gil text %.0f %.0f %.0f '%s'\n", px, px + tw, py, text->c_str());
        // (whole lines: the window's scissor; T39: the lines 2 px higher keep the old top bound -- TEXT ROOM's 3 px under the frame)
        if (py < clip_top - 4.f - std::min(text_dy, 0.f) || py + th > clip_bottom + 4.f) return;
        g.assets().font.Draw(*text, X(px), Y(py), kMsgScale, C(rgba), kShadow);
    }
    void Scissor(int32_t, int32_t y, int32_t, int32_t h) override {
        clip_top = static_cast<float>(y), clip_bottom = static_cast<float>(y + h);
    }
    void ResetScissor() override { clip_top = -1e9f, clip_bottom = 1e9f; }
    void FillRect(int32_t x, int32_t y, int32_t w, int32_t h, int32_t c) override {
        render::FillRect(X(static_cast<float>(x)), Y(static_cast<float>(y)), static_cast<float>(w), static_cast<float>(h), C(c));
    }
    // The screen filter's shapes span the original's whole 640 x 384 screen: here the whole (wider) view.
    float Sx() const { return static_cast<float>(g.view().vw) / 640.f; }
    float Sy() const { return static_cast<float>(g.view().vh) / 384.f; }
    void FillRect4(int32_t x, int32_t y, int32_t w, int32_t h, const int32_t (&c)[4]) override {
        const render::GradientTag tag("filter");
        render::FillGradientH(static_cast<float>(x) * Sx(), static_cast<float>(y) * Sy(), static_cast<float>(w) * Sx(),
                              static_cast<float>(h) * Sy(), C(c[0]), C(c[1]));
    }
    void FillCircle(int32_t x, int32_t y, float r, int32_t in, int32_t out, int32_t n) override {
        render::FillDisc(static_cast<float>(x) * Sx(), static_cast<float>(y) * Sy(), r * Sx(), r * Sy(), C(in), C(out), n);
    }
    void Icon(int32_t, float, float, int32_t, int32_t, int32_t, int32_t) override {}
    std::string SystemMessage(int32_t id) override { return f.ExpandTokens(g.assets().Msg(id)); }
    void SelectWidget() override {}  // (DrawChoice)
};

// PARITY: GLUE-ADAPTER the verified fieldwin::DrawMessageName
void FieldScene::MsgHost::DrawMessageName(int32_t x, int32_t y) {
    if (!g) return;
    WinGfx w(f, *g);
    w.lift = 10.f;  // (M155: the name box above the grown message window)
    // T109 (Milestone 194): the name's ink LEVEL in its one-line box (its ink with the shadow centred: 4 / 4 i-mode px for capitals, 3 / 3
    // with a descender; the cell rule left "Soldier" 3 / 5); FFD_TEXTROOM_CANARY=fieldlevel: the old place
    w.name_level = !textroom::Canary("fieldlevel");
    fieldwin::DrawMessageName(w, f.msg_, x, y);
}

// PARITY: GLUE-ADAPTER the verified fieldwin::DrawMessageText; the page scroll is drawn between two ticks (B6)
void FieldScene::MsgHost::DrawMessageText(int32_t x, int32_t y) {
    if (!g) return;
    WinGfx w(f, *g);
    const game::fieldmsg::Const k = f.MsgConst();
    const game::fieldmsg::State &s = f.msg_;
    if (s.state == 2 && k.scroll_ticks) {
        game::fieldmsg::State n = s;
        n.timer = std::min<int32_t>(s.timer + 1, k.scroll_ticks);
        const float now = static_cast<float>(fieldwin::MessageTextY(k, s, y)), next = static_cast<float>(fieldwin::MessageTextY(k, n, y));
        // (T57 (b), Milestone 173: FFD_INTERP_CANARY=3 draws the page at the tick's place -- the interp check must find the repeats)
        static const bool canary = [] { const char *e = std::getenv("FFD_INTERP_CANARY"); return e && *e == '3'; }();
        w.scroll = canary ? 0.f : (next - now) * f.draw_alpha_;
        interp::Sample("msg.scroll", now + w.scroll, now, next);
    }
    w.budget = f.RevealBudget();
    // T39 (Milestone 158): FFD_TEXTROOM_CANARY=vcentre keeps the old place (1 i-mode px lower: 9 / 6, the check must fail)
    w.text_dy = textroom::Canary("vcentre") ? 0.f : -2.f;
    if (s.state != 3) textroom::NoCentreNext();  // (the scroll between pages and the original's own typing: the lines move)
    static const bool t42 = std::getenv("FFD_T42_LOG") != nullptr;  // (T42: each drawn frame's page, state and letters)
    if (t42) {
        const int32_t first = s.page * k.page_lines;
        std::printf("t42: frame state %d page %d of #%d typed %d budget %d first '%s'\n", s.state, s.page, f.msg_serial_, f.RevealOn(*g) ? 1 : 0, w.budget,
                    first >= 0 && first < static_cast<int32_t>(s.lines.size()) ? s.lines[static_cast<size_t>(first)].value_or("").substr(0, 24).c_str() : "");
    }
    fieldwin::DrawMessageText(w, k, s, x, y);
}

// PARITY: GLUE-ADAPTER the verified fieldwin::DrawMoneyWindow
void FieldScene::DrawMoneyWindow(GameCore &game) const {
    if (menu_.active() || battle_.active()) return;
    WinGfx g(*this, game);
    g.money_pos = std::clamp<int32_t>(msg_.pos, 0, 2);  // (T81: the port's gil box, see WinGfx)
    fieldwin::DrawMoneyWindow(g, events_vm_.words().money_window != 0, msg_.pos, events_vm_.money());
}

// FieldClass+0xdb88 as the script's SCREEN_FILTER left it.
// PARITY: GLUE-ADAPTER the verified fieldwin::DrawScreenFilter
void FieldScene::DrawFilterLive(GameCore &game) const {
    const auto &w = events_vm_.words();
    fieldwin::Filter q;
    q.mode = w.filter_mode, q.rgba = w.filter_color;
    std::memcpy(&q.strength, &w.filter_alpha, 4);
    WinGfx g(*this, game);
    fieldwin::DrawScreenFilter(g, q);
}

// PARITY: GLUE-ADAPTER the verified field timer (no shipped line starts it) on the script's words
void FieldScene::MoveTimerLive() {
    auto &w = events_vm_.words();
    fieldwin::Timer t{w.timer, w.timer_len, w.timer_count};
    fieldwin::MoveTimer(t, TimerConst());
    w.timer = t.flags, w.timer_len = t.ticks, w.timer_count = t.intro;
}

// PARITY: GLUE-ADAPTER
void FieldScene::DrawTimerLive(GameCore &game) const {
    const auto &w = events_vm_.words();
    WinGfx g(*this, game);
    fieldwin::DrawTimer(g, {w.timer, w.timer_len, w.timer_count}, TimerConst(), mode_.c34);
}

// PARITY: GLUE-ADAPTER field_constant.dat's timer bytes
fieldwin::TimerConst FieldScene::TimerConst() const {
    const auto &r = field_const_.raw;
    if (r.size() < 0x68) return {};
    const uint32_t lim = static_cast<uint32_t>(r[0x5f]) << 24 | static_cast<uint32_t>(r[0x60]) << 16 |
                         static_cast<uint32_t>(r[0x61]) << 8 | r[0x62];
    return {r[0x64], r[0x65], r[0x66], r[0x67], static_cast<int32_t>(lim)};
}

// The page arrow (GameClass::DrawIcon 0x95, 28 x 14) at DrawMessage's position: anchor 0x24, its bottom right corner.
// PARITY: GLUE-ADAPTER
void FieldScene::MsgHost::DrawIcon(int32_t icon, float x, float y, int32_t, int32_t, int32_t alpha, int32_t) {
    if (!g) return;
    if (f.RevealBudget() >= 0) return;  // PARITY: ENHANCEMENT T17: the key icon waits until the typed page is out
    const render::Viewport &v = g->view();
    DrawMenuIcon(*g, icon, std::floor(v.safe_x + x - 28.f), std::floor(v.safe_y + y - 14.f), static_cast<float>(alpha) / 255.f);
}

// FieldClass::DrawMessage @ 0x3c5184 (VERIFIED, game/field_msg.cpp): the name plate unless FieldClass+0x5b0
// (the gil window) is set, the text window, the page arrow in state 3.
// PARITY: GLUE-ADAPTER draw driver
void FieldScene::DrawMessage(GameCore &game) {
    MsgHost h(*this, &game);
    // PARITY: ENHANCEMENT (Milestone 178, PHASE2.md T83) no window-less tick between two windows: when a message closes, the event's next
    // lines run on the following tick, so the original draws the bare field for one tick before the next MESSAGE / YES_NO opens (traced,
    // 0 mismatches: the original's state). If the running event's next lines (through GOTO / VARIABLE / FLAG) open a message, the closed
    // window is drawn one tick longer as it last was; the next window then replaces it directly. FFD_T83_CANARY=gap: the old gap.
    static const bool canary = [] { const char *e = std::getenv("FFD_T83_CANARY"); return e && !std::strcmp(e, "gap"); }();
    const uint64_t now = game.ticks();
    held_now_ = false;
    if (ChoiceHeld(now)) {  // (T113 (a): the dialogue and its choice stand until the next window, the menu or the fade's black)
        held_now_ = true;
        std::swap(msg_, choice_msg_);
        const bool was = std::exchange(choice_active_, true);
        game::fieldmsg::DrawMessage(h, MsgConst(), msg_, events_vm_.words().money_window != 0);
        DrawChoice(game);
        choice_active_ = was;
        std::swap(msg_, choice_msg_);
        return;
    }
    if (msg_.state != 0) {
        if (held_tick_ != now) held_msg_ = msg_, held_tick_ = now;
    } else if (!canary && held_tick_ + 1 == now && NextLinesOpenMessage()) {
        if (!held_logged_) std::printf("field: window held over the tick before the next message (T83) tick %llu\n", static_cast<unsigned long long>(now));
        held_logged_ = true;
        held_now_ = true;
        std::swap(msg_, held_msg_);
        game::fieldmsg::DrawMessage(h, MsgConst(), msg_, events_vm_.words().money_window != 0);
        std::swap(msg_, held_msg_);
        return;
    } else {
        held_logged_ = false;
    }
    game::fieldmsg::DrawMessage(h, MsgConst(), msg_, events_vm_.words().money_window != 0);
}

// PARITY: ENHANCEMENT (Milestone 182, PHASE2.md T113 (a)) after A on a choice row the original draws the bare field: the choice closes
// that tick (MoveMessageSelect), the message one tick later, and a shop / an inn / the menu fades the field out only after that (traced:
// the window-less tick 1 and the fade over the bare field = the user's flash). The port draws the dialogue and its choice as they last
// stood: on the pick's next tick, and on through the field's fade into a menu pause (the next mode 3: shop, save, the menu) until the
// menu is drawn -- never over a new window (a message / choice of its own) or the bare play after it. FFD_T113_CANARY=flash: the old gap.
bool FieldScene::ChoiceHeld(uint64_t now) {
    static const bool canary = [] { const char *e = std::getenv("FFD_T113_CANARY"); return e && !std::strcmp(e, "flash"); }();
    if (choice_active_ && (msg_.flags & 8)) {
        if (choice_tick_ != now) choice_msg_ = msg_, choice_tick_ = now;
        return false;
    }
    if (canary || choice_active_ || menu_.active() || choice_tick_ == ~0ull - 1) return false;
    const bool opened = msg_.state != 0 && (msg_.flags & 8) == 0 && now > choice_tick_ + 1;  // (a window of its own)
    const bool into_menu = (chr_.ctl.c18 >> 16) == 3 || (chr_.ctl.c20 >> 16) == 3;
    const bool chain = choice_hold_tick_ == now || choice_hold_tick_ + 1 == now || choice_tick_ + 1 == now;
    if (!opened && chain && (now == choice_tick_ + 1 || into_menu)) {
        if (choice_hold_tick_ != now && choice_hold_tick_ + 1 != now) std::printf("field: dialogue held after the choice (T113) tick %llu\n",
                                                                               static_cast<unsigned long long>(now));
        choice_hold_tick_ = now;
        return true;
    }
    if (now > choice_tick_ + 1) choice_tick_ = ~0ull - 1, choice_hold_tick_ = ~0ull - 1;  // (the hold is over for good)
    return false;
}

// PARITY: ENHANCEMENT (Milestone 178, T83) read only: the running sync event's next lines -- after the MESSAGE that waits there, through
// GOTO / VARIABLE / FLAG (they never wait) -- reach a MESSAGE or YES_NO. Anything else (an IF, a wait, the end): false.
bool FieldScene::NextLinesOpenMessage() const {
    const game::fieldev::State &s = events_vm_.VmState();
    for (size_t i = 0; i < s.counts.size() && i < s.stacks.size(); ++i) {
        const int32_t n = s.counts[i];
        if (n < 1 || n > static_cast<int32_t>(s.stacks[i].size())) continue;
        const game::fieldev::Info &bottom = s.stacks[i][0];
        if (bottom.parallel != 0 || bottom.active != 1) continue;
        const game::fieldev::Info &top = s.stacks[i][static_cast<size_t>(n - 1)];
        const int32_t sc = top.script;
        const fs::EventData *ev = sc >= 0 && sc < s.map_count ? (static_cast<size_t>(sc) < events_.size() ? &events_[static_cast<size_t>(sc)] : nullptr)
                                  : (static_cast<size_t>(sc - s.map_count) < common_.size() ? &common_[static_cast<size_t>(sc - s.map_count)] : nullptr);
        if (!ev) return false;
        int32_t line = top.line;
        auto op = [&](int32_t l) { return l >= 0 && l < static_cast<int32_t>(ev->lines.size()) && !ev->lines[static_cast<size_t>(l)].empty()
                                              ? ev->lines[static_cast<size_t>(l)][0] : -1; };
        if (op(line) == game::kOpMessage) ++line;  // (the MESSAGE that has just closed)
        for (int step = 0; step < 16; ++step) {
            const int o = op(line);
            if (o == game::kOpMessage || o == game::kOpYesNo) return true;
            if (o == game::kOpVariable || o == game::kOpFlag) { ++line; continue; }
            if (o == game::kOpGoto) {
                const std::vector<uint8_t> &l = ev->lines[static_cast<size_t>(line)];
                if (l.size() < 3) return false;
                line = l[1] << 8 | l[2];
                continue;
            }
            return false;
        }
        return false;
    }
    return false;
}

// T181 (user 2026-12-24: "don't let the credits get cut off", "don't let text touch"): the staff roll's names in the page's dark half (14:1411 .. 1441). The port's
// font is wider than the original's: names were broken into two lines that ran into the next ones, or stood over the scene beside them. Here every name is whole,
// the titles stand in the middle of the half, the two columns beside each other with a clear gap, nothing nearer than kEdge to the scene. The verified code gives
// the lines, their heights, colours and times; a page it scrolls, or one without a dark half, is drawn as before. FFD_STAFF_CANARY=1: as before.
// PARITY: ENHANCEMENT presentation of the staff roll
bool FieldScene::DrawStaffNames(GameCore &game) {
    static const bool canary = std::getenv("FFD_STAFF_CANARY") != nullptr;
    if (canary || chapter_ != 14 || staff_map_ != map_id_ || staff_side_ == 0) return false;
    struct Text {
        std::vector<std::pair<std::string, int32_t>> lines;  // (whole ones, with their colours)
        std::vector<std::pair<std::string, int32_t>> broken;
        std::vector<int32_t> drop;  // (of `broken`: more room above a name than between its two lines)
        int32_t x = 0, y = 0, step = 0, col = 0, w = 0, broken_w = 0;  // col: -1 / 1 the left / right one of a pair
    };
    std::vector<Text> all;
    const auto width = [](const std::vector<std::pair<std::string, int32_t>> &l) {
        int w = 0;
        for (const auto &t : l) w = std::max(w, render::BitmapFont::TextWidth(t.first, kMsgScale));
        return w;
    };
    for (size_t i = 0; i < sent_.slots.size(); ++i) {
        const game::fieldsent::Slot &t = sent_.slots[i];
        if (t.state == 0) continue;
        if (t.mode != 0) return false;
        game::fieldsent::State one = sent_;  // (this text alone through the verified draw: its lines and this tick's colours)
        for (size_t k = 0; k < one.slots.size(); ++k)
            if (k != i) one.slots[k].state = 0;
        Text x;
        SentHost h(*this, &game);
        h.taken = &x.broken;
        game::fieldsent::DrawSentence(h, one);
        bool open = false;
        for (const auto &l : x.broken) {  // (a line broken by the width keeps the space it broke at)
            if (open) x.lines.back().first += l.first;
            else x.lines.push_back(l);
            open = !l.first.empty() && l.first.back() == ' ';
        }
        for (auto *v : {&x.lines, &x.broken})
            for (auto &l : *v)
                while (!l.first.empty() && l.first.back() == ' ') l.first.pop_back();
        x.x = t.x + t.w / 2, x.y = t.y, x.step = 0x14 + t.spacing;
        x.w = width(x.lines), x.broken_w = width(x.broken);
        if (x.w > 0) all.push_back(std::move(x));
    }
    if (all.empty()) return true;
    int left = 0, right = 0;
    for (Text &a : all)
        for (const Text &b : all)
            if (&a != &b && a.y == b.y && a.x != b.x) a.col = a.x < b.x ? -1 : 1;
    for (const Text &a : all)
        if (a.col != 0) (a.col < 0 ? left : right) = std::max(a.col < 0 ? left : right, a.w);
    const render::Viewport &v = game.view();
    const float half = staff_side_ > 0 ? static_cast<float>(v.vw) - staff_edge_ : staff_edge_;
    const float mid = staff_edge_ + static_cast<float>(staff_side_) * half * 0.5f;
    // (6 i-mode px clear of the scene and of the view's side, 4 where that keeps the names whole: then the columns stand as far apart as they can, and only the
    // two names of a row must not touch)
    const float edge = static_cast<float>(left + right) + 12.f > half - 24.f ? 8.f : 12.f, room = half - 2.f * edge;
    bool whole = true;
    if (static_cast<float>(left + right) + 10.f > room) {
        const float apart = room - static_cast<float>(left + right) * 0.5f;  // (the columns' middles)
        for (const Text &a : all)
            for (const Text &b : all)
                for (size_t j = 0; a.col < 0 && b.col > 0 && a.y == b.y && j < std::min(a.lines.size(), b.lines.size()); ++j)
                    whole = whole && apart - static_cast<float>(render::BitmapFont::TextWidth(a.lines[j].first, kMsgScale) + render::BitmapFont::TextWidth(b.lines[j].first, kMsgScale)) * 0.5f >= 8.f;
    }
    if (!whole) {  // (a narrow view: a name wider than its half of the room in two lines)
        left = right = 0;
        for (Text &a : all) {
            if (a.col == 0) continue;
            a.broken.clear(), a.drop.clear();
            for (const auto &[text, color] : a.lines) {
                const size_t at = text.rfind(' ');
                if (at == std::string::npos || static_cast<float>(render::BitmapFont::TextWidth(text, kMsgScale)) <= (room - 10.f) * 0.5f) a.broken.emplace_back(text, color), a.drop.push_back(6);
                else a.drop.insert(a.drop.end(), {6, 0}), a.broken.emplace_back(text.substr(0, at), color), a.broken.emplace_back(text.substr(at + 1), color);
            }
            a.broken_w = width(a.broken);
        }
        for (const Text &a : all)
            if (a.col != 0) (a.col < 0 ? left : right) = std::max(a.col < 0 ? left : right, a.broken_w);
    }
    const float gap = whole ? std::min(room - static_cast<float>(left + right), 40.f) : std::clamp(room - static_cast<float>(left + right), 8.f, 40.f), pair = static_cast<float>(left + right) + gap;
    // The blocks from top to bottom: one that would run into the next pushes it down, and the page stays in its middle.
    std::sort(all.begin(), all.end(), [](const Text &a, const Text &b) { return a.y != b.y ? a.y < b.y : a.x < b.x; });
    const auto shown = [&](const Text &a) -> const std::vector<std::pair<std::string, int32_t>> & {
        return (a.col != 0 ? whole : static_cast<float>(a.w) <= room) ? a.lines : a.broken;
    };
    constexpr int kLine = render::BitmapFont::kCellH * kMsgScale;
    const auto down = [&](const Text &a, size_t j) {  // (line j under the text's first)
        int d = static_cast<int>(j) * a.step;
        if (a.col != 0 && !whole)
            for (size_t k = 1; k <= j && k < a.drop.size(); ++k) d += a.drop[k];
        return d;
    };
    int push = 0;
    for (size_t i = 0; i < all.size();) {
        size_t n = i;
        int bottom = 0;
        const int y = all[i].y;
        for (; n < all.size() && all[n].y == y; ++n) bottom = std::max(bottom, y + down(all[n], shown(all[n]).size() - 1) + kLine);
        for (size_t k = i; k < n; ++k) all[k].y += push;
        if (n < all.size()) push = std::max(push, bottom + push + (whole ? 2 : 8) - all[n].y);
        i = n;
    }
    static const bool log = std::getenv("FFD_STAFF_LOG") != nullptr;
    for (const Text &a : all) {
        const auto &lines = shown(a);
        const float at = a.col < 0 ? mid - pair * 0.5f + static_cast<float>(left) * 0.5f : a.col > 0 ? mid + pair * 0.5f - static_cast<float>(right) * 0.5f : mid;
        for (size_t j = 0; j < lines.size(); ++j) {
            const auto &[text, color] = lines[j];
            const int tw = render::BitmapFont::TextWidth(text, kMsgScale);
            const float x = std::floor(at - static_cast<float>(tw) * 0.5f), y = std::floor(v.safe_y + static_cast<float>(a.y - push / 2 + down(a, j)));
            const render::Color c{static_cast<float>((color >> 16) & 0xff) / 255.f, static_cast<float>((color >> 8) & 0xff) / 255.f, static_cast<float>(color & 0xff) / 255.f, 1.f};
            if (log)
                std::printf("staff: page %d view %d %d half %d edge %d: %d %d %d \"%s\"\n", map_id_, v.vw, v.vh, staff_side_, static_cast<int>(staff_edge_), static_cast<int>(x), static_cast<int>(y), tw, text.c_str());
            game.assets().font.Draw(text, x, y, kMsgScale, c, {0.f, 0.f, 0.f, 0.f});
        }
    }
    return true;
}

// FieldClass::DrawSentence @ 0x3c6f58 (VERIFIED, game/field_sentence.cpp): only the text (and one map's
// window); the dark behind the opening crawl is the scene itself, faded by PALETTE / FADE.
// PARITY: GLUE-ADAPTER draw driver
void FieldScene::DrawSentence(GameCore &game) {
    if (DrawStaffNames(game)) return;
    SentHost h(*this, &game);
    std::vector<PanelLine> lines;
    if (panel_seen_) h.panel = &lines;
    game::fieldsent::DrawSentence(h, sent_);
    if (!lines.empty()) DrawCounter(game, lines);
}

namespace {
constexpr float kPanelH = 42.f, kPanelX = 8.f, kPanelY = 8.f, kPanelSide = 20.f, kPanelText = 14.f;  // (TEXT ROOM: the frame + 6 i-mode px, 14 above / below)
// PARITY: ENHANCEMENT test log (T176): each window once per place and text
void PanelLog(const char *what, float x, float w, const std::string &text) {
    static const bool on = std::getenv("FFD_PANEL_LOG") != nullptr;
    static std::string last;
    const std::string one = std::string(what) + " x " + std::to_string(static_cast<int>(x)) + " w " + std::to_string(static_cast<int>(w)) + " \"" + text + "\"";
    if (on && one != last) std::printf("panel: %s\n", one.c_str()), last = one;
}
}  // namespace

// The panel's first piece of a frame, in the effects' order. The race's start lights (7:360 / 7:395) are charas over it: their window now; the others have
// a text, drawn with it (DrawSentence). FFD_PANEL_CANARY=1: Android's panel (block t176 must fail).
// PARITY: ENHANCEMENT (T176)
bool FieldScene::PanelSeen() {
    static const bool canary = std::getenv("FFD_PANEL_CANARY") != nullptr;
    if (canary) return false;
    if (std::exchange(panel_seen_, true)) return true;
    if (events_vm_.chapter() == 7 && (map_id_ == 360 || map_id_ == 395)) {
        const render::Viewport &v = game_->view();
        imode::DrawBox(*game_, std::floor(v.safe_x) + 68.f, std::floor(v.safe_y) + 2.f, 152.f, 44.f);
        PanelLog("lights", 68.f, 152.f, "");
    }
    return true;
}

// The counters: a window in the view's corner with room for the most the events allow (Coins 999999, FP 99999), wider for a longer text, so it never
// changes its size while the number grows. A text over the whole width (11:2117): the place names' banner.
// PARITY: ENHANCEMENT (T176)
void FieldScene::DrawCounter(GameCore &game, const std::vector<PanelLine> &lines) {
    const render::Viewport &v = game.view();
    const imode::FrameScreen screen("panel");
    const render::BitmapFont &font = game.assets().font;
    const auto width = [](const std::string &t) { return static_cast<float>(render::BitmapFont::TextWidth(t, kMsgScale)); };
    const auto digits = [](const std::string &t) { return static_cast<int>(std::count_if(t.begin(), t.end(), [](char c) { return c >= '0' && c <= '9'; })); };
    const auto text = [&](const std::string &t, float x, float y) { font.Draw(t, x, y, kMsgScale, kWhite, kShadow); };
    const float y = std::floor(v.safe_y) + kPanelY;
    if (lines.front().align & 2) {
        const float x = std::floor(v.safe_x), w = std::floor(static_cast<float>(v.vw) - 2.f * v.safe_x);
        imode::DrawBox(game, x, y, w, kPanelH);
        text(lines.front().text, std::floor(x + (w - width(lines.front().text)) * 0.5f), y + kPanelText);
        return PanelLog("banner", x, w, lines.front().text);
    }
    // One line (FP), or a word and its number: beside each other, the number at the right end.
    const std::string label = lines.size() > 1 ? lines.front().text : "", value = lines.back().text;
    const float most = width(value) + static_cast<float>(std::max(0, (label.empty() ? 5 : 6) - digits(value)) * render::BitmapFont::kCellW * kMsgScale);
    const float top = v.edge_y + kPanelY;  // (the view's own corner: over the on-screen Back button too)
    const float x = v.edge_x + kPanelX, w = 2.f * kPanelSide + (label.empty() ? 0.f : width(label) + 16.f) + most;
    imode::DrawBox(game, x, top, w, kPanelH);
    if (!label.empty()) text(label, x + kPanelSide, top + kPanelText);
    text(value, x + w - kPanelSide - width(value), top + kPanelText);
    PanelLog("counter", x, w, label + (label.empty() ? "" : " ") + value);
}

// PARITY: PLATFORM error text
void FieldScene::DrawError(GameCore &game) {
    const render::Viewport &v = game.view();
    render::FillRect(0.f, 0.f, static_cast<float>(v.vw), static_cast<float>(v.vh), {0.02f, 0.03f, 0.10f, 1.f});
    const std::string line = "Field: " + error_ + "\n\nMenu: back to title";
    const int w = render::BitmapFont::TextWidth(line, 2);
    game.assets().font.Draw(line, std::floor((static_cast<float>(v.vw) - w) * 0.5f), 150.f, 2, kWhite, kShadow);
}

// PARITY: ENHANCEMENT the VERIFIED DrawFar fitted to the port's wider view
// (Milestone 104, on MoveFar's state); the port fits the original's 640-wide, 120-row sky to its wider / taller view
// (ENHANCEMENT): the sky's rows as they are, the last one on the far clip's line (FarHorizonY), the first one up to the
// view's top, and the haze into the fog at the line.
void FieldScene::DrawFar3D(GameCore &game) {
    if (!map_.far || !efx_) return;
    const render::Viewport &v = game.view();
    const float vw = static_cast<float>(v.vw), vh = static_cast<float>(v.vh);
    const float hy = view3d_.FarHorizonY(v.vh);
    sky_end_ = -1.f;
    if (map_.far_anime == 2) {
        // The i-mode sky (game/imode_field.h), blended into the haze (PHASE2.md T2): the fog hides the ground's far part whole, so the sky
        // goes on over it, fading into the fog's colour from 6 i-mode rows above the far clip's line to the row where the ground first
        // shows; Draw3D draws the ground from that row on. The line may still be above the view: the fade comes in from the top.
        const LoadedTexture *const sky = efx_->FarImage(0), *const clouds = efx_->FarImage(1);
        if (sky && clouds && sky->layout == ArtLayout::Sky && clouds->layout == ArtLayout::Sky) {
            const render::TexColors tint[2] = {efx_->FarTint(0), efx_->FarTint(1)};
            static const bool canary = std::getenv("FFD_SKY_CANARY") != nullptr;  // (tests: the 12-row gradient of Milestone 124)
            const float line = view3d_.HorizonRow(v.vh), end = canary ? hy + 8.f : render::RoundPx(view3d_.FogClearY(v.vh));
            if (end <= 0.f || (canary && hy <= 0.f)) return;
            render::ClipRows(game.window_height(), v, 0.f, end);
            far_images_ += iart::DrawSky(*sky, *clouds, tint, efx_->FarStep(0), efx_->FarStep(1), efx_->FieldConstant()[0x98], vw, line + 4.f, end);
            iart::DrawSkyHaze(vw, canary ? hy - 4.f : line - 12.f, end, view3d_.FogColor());
            render::ClipOff();
            if (!canary) sky_end_ = end;
            AddC1Known("sky", 0.f, 0.f, vw, end, v.vw, v.vh);  // (C1, M208: T2's sky, user-approved)
            SkyShot(line, end);
            return;
        }
    }
    if (hy <= 0.f) return;
    constexpr float kRows = 120.f;  // feanm.dat anime 2's back layer
    const float top = hy + 8.f - kRows;
    efx_->SetDrawView(640.f, 384.f, 0.f, 0.f, false);
    FieldLayerGfx g(*efx_, vw, vh);
    g.eg.snap = false;
    if (top > 0.f) {  // a taller sky than the original's: its first row fills the rest (one row = `top` pixels)
        g.eg.m = {vw / 640.f, 0.f, 0.f, 0.f, top + 1.f, 0.f};
        game::fieldefc::DrawFar(*efx_, g);
    }
    g.eg.m = {vw / 640.f, 0.f, 0.f, 0.f, 1.f, top};
    game::fieldefc::DrawFar(*efx_, g);
    far_images_ += g.eg.drawn;
    // Haze: the gradient's own last rows are nearly the fog colour; only the rows at the line blend into it.
    render::Color fog = view3d_.FogColor(), clear = fog;
    clear.a = 0.f;
    const render::GradientTag tag("fog");
    render::FillGradient(0.f, hy - 4.f, vw, 12.f, clear, fog);
    AddC1Known("sky", 0.f, 0.f, vw, hy + 8.f, v.vw, v.vh);  // (C1, M208: M104's fitted sky + haze = T2, user-approved)
}

// FFD_SKY_LOG=1 (tests): a line for each drawn i-mode sky: the tilt, the horizon's row, the row the ground begins at, the view's height and
// scale, the window's rows above the view, the fog's word (tools/imode_art/check_sky.py reads the one before each screenshot).
// PARITY: ENHANCEMENT test tool
void FieldScene::SkyShot(float line, float end) const {
    static const bool on = std::getenv("FFD_SKY_LOG") != nullptr;
    if (!on || !game_) return;
    const render::Viewport &v = game_->view();
    std::printf("sky: %d %g %g %d %g %d %08x\n", view3d_.oblique(), static_cast<double>(line), static_cast<double>(end), v.vh,
                static_cast<double>(v.scale), v.y, view3d_.fog_word());
}

// FFD_ENCOUNT_LOG=<file>: what each frame of a battle's transition draws.
// PARITY: ENHANCEMENT test output
static std::FILE *EncountLog() {
    static std::FILE *const f = [] {
        const char *const p = std::getenv("FFD_ENCOUNT_LOG");
        return p && *p ? std::fopen(p, "w") : nullptr;
    }();
    return f;
}

// The player's choice (T1, config.ini battle_transition): Classic = the i-mode look, New = Android's, whatever the art.
// PARITY: ENHANCEMENT port setting; FFD_ENCOUNT_CANARY: New drawn with the Classic zoom (run_tests)
bool FieldScene::EncountImodeStyle() const {
    static const bool canary = std::getenv("FFD_ENCOUNT_CANARY") != nullptr;
    return game_ && (game_->assets().settings.battle_classic || canary);
}

// PARITY: ENHANCEMENT i-mode style encounter zoom
void FieldScene::DrawEncountEffect(GameCore &game, float alpha) {
    // The field drawn this frame becomes the screen texture once
    // (CreateEncountEffectScreen); every later frame shows it zoomed about
    // the hero.
    const render::Viewport &v = game.view();
    if (!encount_captured_) encount_captured_ = render::CaptureView(game.window_height(), v, &encount_capture_);
    if (!encount_captured_) return;
    const float vw = static_cast<float>(v.vw), vh = static_cast<float>(v.vh);
    const float total = static_cast<float>(std::max(1, encount_blk_.w[2]));
    const float k = std::clamp((static_cast<float>(encount_fx_age_) + alpha) / total, 0.f, 1.f);
    if (!EncountImodeStyle()) {
        DrawEncountEffectAndroid(game, alpha);
        return;
    }
    // Android (DrawEncountEffect @ 0x3c13fc) redraws the map at
    // 1 + 0.6 k + 0.8 |sin(360 k deg)|, which pulses twice. The i-mode game
    // (reference gameplay capture) has no pulse: the map, without the hero,
    // zooms steadily to ~1.6x about the hero and smears outward like a zoom
    // blur, while the hero stays put at 1x and everything washes to white.
    // The port follows the i-mode look: the linear 0.6 k term, averaged
    // trailing copies for the blur (the streaks lengthen as k grows), the
    // hero on top (flag 2) and the white fill (flag 8).
    if (std::FILE *const log = EncountLog())
        std::fprintf(log, "\nclassic %d %d %d", encount_blk_.w[0], encount_blk_.w[1], encount_blk_.w[2]);
    const float scale = 1.f + 0.6f * k;
    const float hx = hero_screen_x_ >= 0.f ? hero_screen_x_ : vw * 0.5f;
    const float hy = hero_screen_y_ >= 0.f ? hero_screen_y_ : vh * 0.5f;
    const auto layer = [&](float s, float a) {
        render::DrawCapture(encount_capture_, hx - hx * s, hy - hy * s, vw * s, vh * s, {1.f, 1.f, 1.f, a});
    };
    render::FillRect(0.f, 0.f, vw, vh, {0.f, 0.f, 0.f, 1.f});
    // Copy i at alpha 1 / (i + 1) over the previous ones leaves the mean of
    // all copies: an even radial smear (every copy covers the view, as each
    // is scaled >= 1x about a point inside it).
    constexpr int kTrail = 6;
    const float spread = 0.06f * k;  // per-copy scale step
    for (int i = 0; i < kTrail; ++i)
        layer(scale * (1.f + spread * static_cast<float>(i)), 1.f / static_cast<float>(i + 1));
    if (encount_blk_.w[0] == 2 && (encount_fx_age_ / 3) % 3 == 0)  // Thunder: flashes
        render::FillRect(0.f, 0.f, vw, vh, {1.f, 1.f, 0.85f, 0.5f});
    if (encount_hero_.rec >= 0) DrawCharaVerified(encount_hero_.rec, encount_hero_.spot, encount_hero_.spot.scale, false);
    // Flag 8: fade to white from fade start 0. It saturates a little before
    // the end, so the last few ticks hold pure white before the battle cuts
    // in (as in the i-mode capture).
    render::FillRect(0.f, 0.f, vw, vh, {1.f, 1.f, 1.f, std::min(1.f, k / 0.85f)});
}

// T140 (Milestone 201): FFD_T140_CANARY=<part> (tests) brings one part of the old hand-over back: "fill" = the white fill's
// "none" was fill == -1, which dropped the last tick's full white (GetColor(255, 255, 255, 255) = 0xffffffff): the plain field
// for one tick between the white and the battle.
// PARITY: ENHANCEMENT test switch
static bool T140Canary(const char *part) {
    static const char *const c = std::getenv("FFD_T140_CANARY");
    return c && std::strcmp(c, part) == 0;
}

// T140 (Milestone 201): the encounter's picture is drawn only inside the verified SceneDraw's DrawEncountEffect call (mode 0x40002);
// modes 0x40000 / 0x40001 draw DrawMainProcess alone (the plain field), 0x40004 / 0x40100 nothing of the field (the wipe).
// FFD_T140_CANARY=mode: the old rule (whenever the effect's age is set, in 0x40000 / 0x40001 too).
// PARITY: GLUE-ADAPTER (the draw follows the verified SceneDraw's branch)
bool FieldScene::EncountDrawn() const {
    return encount_fx_age_ >= 0 && (encount_scene_ || T140Canary("mode"));
}

// PARITY: GLUE-ADAPTER the verified fieldfx::DrawEncountEffect (game/field_fx.cpp, emu_fieldfx op 6) decides the
// Android look: the map's zoom 1 + 0.6 t + 0.8 |sin(360 t)| (interpolated between the last two ticks' values), the
// hero hidden from the map and drawn unzoomed on top (flag 2), the white fill's alpha (flag 8, from the fade start);
// the renderer zooms this frame's capture about the hero; the effect is the VERIFIED MtxEfcCtrl::Draw's (Milestone 116).
void FieldScene::DrawEncountEffectAndroid(GameCore &game, float alpha) {
    struct Gfx final : game::fieldfx::EncountGfx {
        float zoom = 1.f;
        bool hero = false, efc = false;
        int32_t color = 0, fill = 0;
        bool filled = false;  // (T140: not `fill != -1` -- the full white GetColor(255, 255, 255, 255) IS 0xffffffff = -1)
        void SetDepthTest(bool) override {}
        void DrawMapField(float z) override { zoom = z; }
        void PushMatrix() override {}
        void PopMatrix() override {}
        void Set3DMode() override {}
        void SetMatrixMode(int32_t) override {}
        void LoadIdentity() override {}
        void Ortho(float, float, float, float, float, float) override {}
        void CalcTransposeMatrix(float out[16]) override { std::fill(out, out + 16, 0.f); }
        void Scale(float, float, float, float) override {}
        void DrawPlayer() override { hero = true; }
        void DrawFade() override {}  // (DrawFadeVerified draws the fade block)
        void DrawEfc() override { efc = true; }
        void SetColorWord(int32_t c) override { color = c; }
        void FillRect(int32_t, int32_t, int32_t, int32_t) override { fill = color, filled = !(T140Canary("fill") && color == -1); }
    };
    const auto run = [&](int32_t counter, Gfx &g) {
        game::fieldfx::EncountView ev;
        ev.mode3d = view3d_.is_3d() ? 1 : 0;
        ev.fb9c = encount_blk_.w[4];
        ev.player_flags = chr_.c[static_cast<size_t>(chr_.player)].at(0x48);
        ev.efc = true;
        game::fieldfx::DrawEncountEffect(g, ev, counter, encount_blk_.w[2], encount_blk_.w[4], encount_blk_.w[3]);
    };
    Gfx cur, prev;
    run(encount_blk_.w[1], cur);
    run(std::max(0, encount_blk_.w[1] - 1), prev);
    const float lerp = std::clamp(alpha, 0.f, 1.f);
    const render::Viewport &v = game.view();
    const float vw = static_cast<float>(v.vw), vh = static_cast<float>(v.vh);
    const float hx = vw * 0.5f, hy = vh * 0.5f;  // (the original scales about the middle of the screen, where the camera looks)
    const float scale = prev.zoom + (cur.zoom - prev.zoom) * lerp;
    render::FillRect(0.f, 0.f, vw, vh, {0.f, 0.f, 0.f, 1.f});
    render::DrawCapture(encount_capture_, hx - hx * scale, hy - hy * scale, vw * scale, vh * scale);
    if (std::FILE *const log = EncountLog()) {  // (tools/parity/check_encount.py; T140: the fill as drawn, "none" when none is)
        char fill_word[12] = "none";
        if (cur.filled) std::snprintf(fill_word, sizeof fill_word, "%08x", static_cast<uint32_t>(cur.fill));
        std::fprintf(log, "\nnew %d %d %d %d %d alpha %.3f view %.0f %.0f map %.4f at %.2f %.2f hero %d fill %s efc %d", encount_blk_.w[0], encount_blk_.w[1], encount_blk_.w[2],
                     encount_blk_.w[3], encount_blk_.w[4], static_cast<double>(lerp), static_cast<double>(vw), static_cast<double>(vh), static_cast<double>(scale),
                     static_cast<double>(hx - hx * scale), static_cast<double>(hy - hy * scale), cur.hero && encount_hero_.rec >= 0 ? 1 : 0, fill_word, cur.efc && efx_ && efx_->encount() ? 1 : 0);
    }
    // The effect ([FieldClass+0xfba8]): centred on the view, the 640 x 384 screen scaled to cover it.
    if (cur.efc && efx_ && efx_->encount()) {
        efx_->BeginFrame(alpha);
        EffectGfx eg;
        efx_->Bind(eg);
        const float cover = std::max(vw / 640.f, vh / 384.f);
        eg.m = {cover, 0.f, (vw - 640.f * cover) * 0.5f, 0.f, cover, (vh - 384.f * cover) * 0.5f};
        eg.snap = false;
        std::FILE *const log = EncountLog();
        if (log) std::fprintf(log, " cover %.5f %.2f %.2f", static_cast<double>(cover), static_cast<double>(eg.m.c), static_cast<double>(eg.m.f));
        if (log) eg.observe = [&](const LoadedTexture &t, const iart::Call &c, uint32_t color, int layer, bool) {
            std::fprintf(log, " | %s %d %.2f %.2f %.2f %.2f %.2f %.2f %.2f %.2f %d %.4f %.4f %.4f %.4f %.2f %.2f %08x", t.source.c_str(), layer, static_cast<double>(c.x), static_cast<double>(c.y),
                         static_cast<double>(c.w), static_cast<double>(c.h), static_cast<double>(c.u), static_cast<double>(c.v), static_cast<double>(c.uw), static_cast<double>(c.vh), c.flip,
                         static_cast<double>(eg.m.a), static_cast<double>(eg.m.b), static_cast<double>(eg.m.d), static_cast<double>(eg.m.e), static_cast<double>(eg.m.c), static_cast<double>(eg.m.f), color);
        };
        efx_->DrawEncount(eg, true);
        efx_->EndFrame();
    }
    if (cur.hero && encount_hero_.rec >= 0)
        DrawCharaVerified(encount_hero_.rec, encount_hero_.spot, encount_hero_.spot.scale, false);
    // Flag 8: the verified white fill (GetColor(255, 255, 255, a)).
    if (cur.filled) {
        const float a1 = static_cast<float>(static_cast<uint32_t>(cur.fill) & 0xff) / 255.f;
        const float a0 = prev.filled ? static_cast<float>(static_cast<uint32_t>(prev.fill) & 0xff) / 255.f : 0.f;
        render::FillRect(0.f, 0.f, vw, vh, {1.f, 1.f, 1.f, a0 + (a1 - a0) * lerp});
    }
}

// The language changed in the game's Settings (Milestone 221): the words the field, its effects, the open menu and the default names hold.
// A name the player typed stays (events_vm_ has it); a message window is never open under the menu.
// PARITY: ENHANCEMENT the languages (PHASE3.md)
void FieldScene::LanguageChanged(GameCore &game) {
    if (std::vector<uint8_t> bytes; chapter_ >= 0) {  // (PHASE4.md: the chapter's texts with or without the Spanish ones)
        std::string why;
        if (!game.assets().ReadTexts("msg" + std::to_string(chapter_) + ".dat", &bytes) || !messages_.Parse(bytes, &why))
            std::printf("text check: %s\n", why.c_str());
    }
    events_vm_.set_language(static_cast<int>(game.assets().language));
    if (efx_) efx_->language = static_cast<int32_t>(game.assets().language);
    for (int k = 0; k < ability::kRosterSize; ++k)
        if (events_vm_.MemberName(k).empty()) battle_.SetRecordName(k, DefaultName(k));
    menu_.set_map_name(map_.name_id < 1 ? std::string() : std::string(game.assets().messages.Get(10, map_.name_id, game.assets().language)));
    menu_.Rename([this](int member) { return MemberDisplayName(member); });
}

// The party for the menu's pages.
// PARITY: GLUE-ADAPTER
// (T93, Milestone 180: all 8 slots of the party, as the verified GetNextMemberPos / GetMemberNum / the formation's 8 places see them;
// with 5 a member in slots 5..7 -- L from the first member lands there -- had no entry and the Status head stayed empty.
// FFD_T93_CANARY=five: the old 5.)
std::vector<FieldMenuMember> FieldScene::MenuMembers() {
    std::vector<FieldMenuMember> members;
    static const int slots = [] { const char *e = std::getenv("FFD_T93_CANARY"); return e && !std::strcmp(e, "five") ? EventSystem::kPartySlots : 8; }();
    for (int slot = 0; slot < slots; ++slot) {
        const int member = events_vm_.PartySlot(slot);
        if (member < 0) continue;
        FieldMenuMember m;
        m.member = member;
        m.slot = slot;
        m.image = MemberLook(member).image;
        m.name = MemberDisplayName(member);
        members.push_back(m);
    }
    return members;
}

// PARITY: ENHANCEMENT (Milestone 145, PHASE2.md T18) "Save Anywhere": with the setting on, the host's answer for IsSaveEnabled (the save
// common event; the menu's Save, the field's save button through IsSaveMenuEnabled, whose own +0xdc36 / +0xdc31 test stays) is 1 on every
// map where the original's menu offers Quick Save (the E3 byte [GOT 0x45cae8] clear: in 1.2.0 always). The verified functions are not
// changed; FFD_ORIGINAL=1 (tests, sweeps) turns it off. FFD_SAVE_CANARY=1: the setting on but the original's answer used (block
// save_anywhere must fail).
bool FieldScene::SaveAnywhere(GameCore &game) const {
    static const bool canary = std::getenv("FFD_SAVE_CANARY") != nullptr;
    return game.assets().settings.save_anywhere && !mode_.no_suspend && !canary;
}

// PARITY: ENHANCEMENT (Milestone 180, PHASE2.md T94) X (the Save key 0x200000) where the menu's Save is offered: the verified MovePlayer
// (unchanged) opens the save screen only when its own IsSaveMenuEnabled (+0xdc36 / +0xdc31, the save common event) answers 1, so with Save
// Anywhere (always on since T92) X did nothing on maps like the World of Dusk where the menu's Save row works. Here, from one place with the
// menu's answer (save_event || SaveAnywhere): when MovePlayer reaches its X test this tick (active, the player waiting, no confirm) and will
// refuse, SaveKeyAnywhere does what its accepted branch does (next mode 0x30005 "menu_pause_save", param 0). Off under FFD_ORIGINAL=1
// (SaveAnywhere false: pad_cases' f_save_refused keeps its meaning). FFD_T94_CANARY=bare: X answered by the bare IsSaveMenuEnabled.
bool FieldScene::SaveKeyRefused(GameCore &game) {
    namespace fc = game::fieldchr;
    static const bool canary = [] { const char *e = std::getenv("FFD_T94_CANARY"); return e && !std::strcmp(e, "bare"); }();
    if (canary || !SaveAnywhere(game) || !fc::KeyTrigger(chr_, 0x200000) || fc::KeyTrigger(chr_, 0x100020)) return false;
    CharaHost h(*this, chr_);
    h.peek = true;  // (the answers only: the save common event's VM and variables put back)
    if (!fc::IsMovePlayerActive(h, chr_) || chr_.c[static_cast<size_t>(chr_.player)].at(fc::kAction) != 1) return false;
    return !fc::IsSaveMenuEnabled(h, chr_);
}

// PARITY: ENHANCEMENT (T94) the verified MovePlayer's accepted X branch (game/field_player.cpp): the next mode the save screen.
void FieldScene::SaveKeyAnywhere() {
    if (chr_.ctl.c20 == 0x30005) return;  // (already on its way)
    chr_.ctl.c2c = 0;
    chr_.ctl.c20 = 0x30005;
    std::printf("field: save key -> the save screen (Save Anywhere; the original's IsSaveMenuEnabled said no on map %d)\n", map_id_);
}

// PARITY: ENHANCEMENT (Milestone 147, PHASE2.md T5 (f)) looks only, while the player has control (no sync event, no control lock):
// LT / RT step the mini map's size (normal, large, off; the original's "Display minimap" Off stays off); kept in config.ini.
// T126 (Milestone 192, user 2026-12-19): T5 (d)'s LB / RB lead look is REMOVED -- the walker is the original's control member (the first
// filled slot, GetControlMemberPos / SetControlMember, verified); LB / RB do nothing in the field. FFD_ORIGINAL=1 clears pad_looks.
void FieldScene::PadLooks(GameCore &game) {
    namespace fc = game::fieldchr;
    GameSettings &st = game.assets().settings;
    if (!st.pad_looks || !chr_.fconst || events_vm_.Running() || events_vm_.ControlLock() > 0) return;
    if (chr_.ctl.c18 != 0x20000 || chr_.player < 0 || chr_.player >= fc::kCharaMax) return;  // (main_main: MovePlayer's mode)
    {  // the verified IsMovePlayerActive (no sync event, the player not in an event's action); a walk of the pad's own goes on
        CharaHost h(*this, chr_);
        if (!fc::IsMovePlayerActive(h, chr_) && chr_.c[static_cast<size_t>(chr_.player)].at(fc::kAction) != 2) return;
    }
    PadInput &in = game.input();
    const pad::Row &mm = pad::Of(pad::Act::MiniMap);
    if (in.Pressed(mm.key) || in.Pressed(mm.key2)) {
        st.minimap_size = (st.minimap_size + 1) % 3;
        SaveSettings(st);
        std::printf("field: mini map size %d\n", st.minimap_size);
    }
}

// T120 (3) / (9) / (10) (Milestone 187; block party8_deck*, tools/check_party8.py deckmembers): at a party-change place (the
// map's own events hold PARTY_EDIT: the airship decks 11:500 / 503, 11:402) the members standing on the map -- the shown charas other
// than the player wearing a member's own look -- and the control member, printed when they change: "field: members standing [ids]
// lead L". The original's rule, traced (emu_fieldtick 0 mismatches): CALL 32 hides the control member only; every other hero stands.
// FFD_T120_CANARY=deck: the lead is listed as standing too (the check must fail).
// PARITY: ENHANCEMENT test tool
void FieldScene::DeckLog() {
    namespace fc = game::fieldchr;
    if (!map_party_edit_ || !chr_.fconst) {
        deck_log_.clear();
        return;
    }
    static const bool canary = [] { const char *e = std::getenv("FFD_T120_CANARY"); return e && !std::strcmp(e, "deck"); }();
    const int lead = events_vm_.PartySlot(ControlMemberPos());
    std::vector<int32_t> ids;
    for (int32_t k = 0; k < fc::kCharaMax; ++k) {
        const fc::Chara &c = chr_.c[static_cast<size_t>(k)];
        if (k == chr_.player || (c.at(fc::kFlags) & 0xc00) != 0xc00) continue;  // (in use and shown)
        const int32_t ii = c.at(0x04);
        if (ii < 0 || ii >= fc::kCharaMax) continue;
        for (int32_t id = 0; id < 24; ++id)
            if (const int32_t im = MemberLook(id).image; im >= 0 && chr_.img[static_cast<size_t>(ii)].image == im) {
                ids.push_back(id);
                break;
            }
    }
    if (canary && lead >= 0) ids.push_back(lead);
    std::sort(ids.begin(), ids.end());
    std::string line = "field: members standing [";
    for (size_t i = 0; i < ids.size(); ++i) line += (i ? " " : "") + std::to_string(ids[i]);
    line += "] lead " + std::to_string(lead);
    if (line == deck_log_) return;
    deck_log_ = line;
    std::printf("%s\n", line.c_str());
}

// PARITY: ENHANCEMENT (Milestone 146, PHASE2.md T3) the dash: B (Cancel) held -- or not held with "Always Dash" (config.ini always_dash) --
// in towns and dungeons while the player has control. Returns the speed a control walk that starts this tick takes: of the original's own
// speed table (field_constant +0x37, the speeds CalcCharaAnimeSpeed allows, +0x32 .. +0x34 - 1) the one with the next fewer ticks a cell
// than the player's (speed 3 = 6 ticks -> speed 4 = 4 ticks), or -1. Never on the maps of the tilted 3D view (the world maps, on foot or in
// a vehicle), in events (a sync event running, the control lock +0xe468 > 0), nor for a speed of the 0x80 kind. FFD_ORIGINAL=1 (tests,
// sweeps) turns it off. FFD_DASH_CANARY=world: the 3D-view test skipped (block dash must fail).
int32_t FieldScene::DashSpeed(GameCore &game) const {
    namespace fc = game::fieldchr;
    const GameSettings &st = game.assets().settings;
    static const char *canary = std::getenv("FFD_DASH_CANARY");
    if (!st.dash || !chr_.fconst || chr_.player < 0 || chr_.player >= fc::kCharaMax) return -1;
    if (game.input().Held(Key::Cancel) == st.always_dash) return -1;
    if (view3d_.is_3d() && !(canary && std::string(canary) == "world")) return -1;
    if (events_vm_.Running() || events_vm_.ControlLock() > 0) return -1;
    const fc::Chara &p = chr_.c[static_cast<size_t>(chr_.player)];
    const int32_t sp = static_cast<uint32_t>(p.at(0x30)) >= 0xfffffffeu ? p.at(0xb8) : p.at(0x30);
    const uint8_t *fcn = chr_.fconst;
    if (sp < fcn[0x32] || sp >= fcn[0x34]) return -1;  // (-1 / -2 again, or the 0x80 kind: left as it is)
    // T46 (REVERTED in Milestone 160 to T3's rule, user 2026-12-17 "revert it back"): the NEXT FASTER speed of the original's table
    // (fconst +0x37.., speeds fconst[0x32] .. fconst[0x34] - 1 = 44,30,14,6,4,22,8,6 ticks a cell): walk 6 -> 4 (1.5 x).
    // FFD_DASH_TABLE=1 prints the pick for every speed of the table once (block dash compares it with T3's rule);
    // FFD_DASH_CANARY=half: M158's "half of the walk" rule (walk 8 -> 4 instead of 6: block dash must fail).
    const bool half = canary && std::string(canary) == "half";
    auto pick = [&](int32_t from) {
        const int32_t walk = fcn[0x37 + from];
        int32_t best = -1;
        for (int32_t i = fcn[0x32]; i < fcn[0x34]; ++i) {
            const int32_t t = fcn[0x37 + i];
            if (t >= walk || t <= 0) continue;
            if (!half) {
                if (best < 0 || t > fcn[0x37 + best]) best = i;
                continue;
            }
            const int32_t e = std::abs(2 * t - walk), eb = best < 0 ? 0 : std::abs(2 * fcn[0x37 + best] - walk);
            if (best < 0 || e < eb || (e == eb && t < fcn[0x37 + best])) best = i;
        }
        return best;
    };
    const int32_t best = pick(sp);
    static bool told = false;
    if (!told && best >= 0) {
        told = true;
        std::string tab, map;
        for (int32_t i = fcn[0x32]; i < fcn[0x34]; ++i) {
            const int32_t q = pick(i);
            tab += (tab.empty() ? "" : ",") + std::to_string(fcn[0x37 + i]);
            map += (map.empty() ? "" : ",") + std::to_string(fcn[0x37 + i]) + ">" + (q < 0 ? std::string("-") : std::to_string(fcn[0x37 + q]));
        }
        std::printf("field: dash speed %d (%d ticks a cell) for the walk's %d (%d ticks); the table %s\n", best, fcn[0x37 + best], sp, fcn[0x37 + sp], tab.c_str());
        if (std::getenv("FFD_DASH_TABLE")) std::printf("field: dash table %s\n", map.c_str());
    }
    return best;
}

// PARITY: ENHANCEMENT (Milestone 146, T3) the animator step factor of the player's walk: a walk cell that started under the dash (its first
// tick: +0x44 = 1, its length the lent value) keeps the factor walk / dash to its end; any other action or cell: 1.
// FFD_DASH_CANARY=anime: the factor left at 1 (block dash must fail).
float FieldScene::DashAnimeScale(int32_t slot) {
    namespace fc = game::fieldchr;
    static const char *canary = std::getenv("FFD_DASH_CANARY");
    if (chr_.player < 0 || chr_.player >= fc::kCharaMax) return 1.f;
    const fc::Chara &p = chr_.c[static_cast<size_t>(chr_.player)];
    if (p.at(0x50) != slot) return 1.f;
    if (p.at(fc::kAction) != 2) {
        dash_len_ = 0;
        return 1.f;
    }
    if (p.at(fc::kW44) == 1) {  // a new cell
        const int32_t len = dash_now_ >= 0 ? chr_.fconst[0x37 + dash_now_] : 0;
        if (len > 0 && p.at(fc::kW68) == len && dash_walk_ > len) {
            dash_len_ = len;
            dash_scale_ = static_cast<float>(dash_walk_) / static_cast<float>(len);
            ++dash_cells_;
            std::printf("field: dash cell %d (speed %d, %d ticks, walk %d) from (%d,%d) tick %llu\n", dash_cells_, dash_now_, len, dash_walk_,
                        p.at(fc::kCx), p.at(fc::kCy), static_cast<unsigned long long>(game_ ? game_->ticks() : 0));
        } else {
            dash_len_ = 0;
        }
    }
    if (!dash_len_ || p.at(fc::kW68) != dash_len_) return 1.f;
    return canary && std::string(canary) == "anime" ? 1.f : dash_scale_;
}

// PARITY: GLUE-ADAPTER FieldClass::ModeMenuPause's MenuInit(page) -> the live menu (below 0: for the save window only)
void FieldScene::OpenMenu(GameCore &game, int32_t page) {
    {
        ScrollHost sh(*this);
        menu_.set_teleport_enabled(game::fieldscr::IsTeleportEnabled(sh, chr_));
    }
    menu_.set_name_input(name_data_, [this](int32_t member, const std::string &name) {
        events_vm_.SetMemberName(member, name == name_data_.dflt.value_or("") ? std::string() : name);
        std::printf("name: member %d is \"%s\"\n", member, MemberDisplayName(member).c_str());
    });
    menu_.Bind(&events_vm_, &battle_);
    menu_.set_item_event([this](int item) {
        if (field_trace_) std::fprintf(field_trace_, "H %d\n", item);  // (STEP 4, Milestone 168: emu_fieldtick calls the original's too)
        events_vm_.CallItemEvent(*this, chr_.fconst, item);
    });
    if (!world_host_) world_host_ = std::make_shared<WorldMapHost>(*this);
    menu_.set_world(world_host_.get(), world_host_.get(), [this](int msg) { return MessageText(msg); });
    // GameClass::GetMapName @ 0x3e7b1c..0x3e7b50: "" below 1.
    // MenuClass::IsSelect's command 10 and the top page's Save button tail-call FieldClass::IsSaveEnabled (0x40274c): the save common event's
    // answer (Milestone 145: it was +0xdc31, which differs from the event on maps 4:1014 and 12:1699; FUNCTION_MAP "Milestone 145")
    bool save_event = false;
    {
        CharaHost h(*this, chr_);
        h.peek = true;
        save_event = game::fieldchr::IsSaveEnabled(h, chr_);
    }
    menu_.set_map_name(map_.name_id < 1 ? std::string()
                                        : std::string(game.assets().messages.Get(10, map_.name_id, game.assets().language)));
    // T120 (2) (Milestone 186, ENHANCEMENT the pad adapter; settings.deck_hand, off under FFD_ORIGINAL): an event's PARTY_EDIT opened by a
    // shown chara wearing a party member's own look (the airship deck's heroes, events 24-31) -> the page's hand starts on that member.
    int32_t talked = -1;
    if (page == 7 && game.assets().settings.deck_hand) {
        namespace fc = game::fieldchr;
        const int32_t ev = events_vm_.running_id();
        for (int32_t k = 0; k < fc::kCharaMax && ev >= 0 && talked < 0; ++k) {
            const fc::Chara &c = chr_.c[static_cast<size_t>(k)];
            const int32_t ii = c.at(0x04);
            if (c.at(fc::kId) != ev || k == chr_.player || ii < 0 || ii >= fc::kCharaMax) continue;
            const int32_t im = chr_.img[static_cast<size_t>(ii)].image;
            for (int i = 0; i < party::kSlots && talked < 0; ++i)
                if (const int id = events_vm_.PartySlot(i); id >= 0 && im >= 0 && MemberLook(id).image == im) talked = id;
        }
        std::printf("field: party page from event %d (the member talked to: %d)\n", ev, talked);
    }
    menu_.set_form_member(talked);
    menu_.Open(
        game, page, MenuMembers(), static_cast<int>(game.run().play_ms / 1000),
        [this, &game](int image, float cx, float cy, float scale, int palette) { battle_.DrawPortrait(game, image, cx, cy, scale, palette); },
        [this](int a, int b) { party::SwapPartyMember(events_vm_.PartyTable(), party_members_, a, b); },  // (FormationFunc keeps the rows)
        [this, &game](int slot, std::string *error) { return SaveTo(game, slot, error); }, save_event || SaveAnywhere(game));
    if (std::getenv("FFD_SAVE_GATES")) {  // (T18's list: what the original allows on this map)
        CharaHost h(*this, chr_);
        h.peek = true;
        std::printf("savegate map %d save_event %d save_menu %d dc31 %d dc36 %d\n", map_id_, save_event ? 1 : 0,
                    game::fieldchr::IsSaveMenuEnabled(h, chr_) ? 1 : 0, chr_.dc31, chr_.dc36);
    }
}

}  // namespace ffd::game
