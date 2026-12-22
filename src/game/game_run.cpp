// game_run.cpp -- see game_run.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: VERIFIED (emu_run)
#include "game/game_run.h"

#include <algorithm>
#include <cstring>

namespace ffd::game::gmain {

bool g_run_canary = false;

namespace {
// PARITY: VERIFIED GameClass::run @ 0x3d7830, the keys of a step: what came in, then the repeat (a held key counts again after 4 steps, every step from there; emu_run)
void StepKeys(State &s, Run &r) {
    s.held = r.pad_held = r.pad_held | r.new_held;
    s.trig = r.pad_trig | r.new_trig;
    r.pad_trig = 0;
    r.repeat = 0;
    if (s.trig) {
        r.repeat = r.repeat_key = s.trig;
        r.repeat_wait = kRepeatSteps;
    } else if (s.held && s.held == r.repeat_key) {
        r.repeat_wait = std::max(static_cast<int32_t>(static_cast<uint32_t>(r.repeat_wait) - 1u), 0);
        if (r.repeat_wait == 0) {
            r.repeat = s.held;
            r.repeat_wait = 1;
        }
    }
    r.new_held = r.new_trig = 0;
}
// PARITY: VERIFIED GameClass::run @ 0x3d7830, the clocks of a step: the play time (not at the boot, on the title or the error screen; a step of a second or
// more is a pause), the step counter, the steps of the last second (emu_run)
void StepClocks(RunHost &h, State &s, Run &r) {
    const int64_t now = h.Now(), d = static_cast<int64_t>(static_cast<uint64_t>(now) - static_cast<uint64_t>(r.last_ms));
    r.last_ms = now;
    const bool idle = s.mode == kBoot || (s.mode == kTitle && !g_run_canary) || s.mode == kError;
    if (!idle && d >= 1 && d <= 999) {
        r.play_ms = static_cast<int64_t>(static_cast<uint64_t>(r.play_ms) + static_cast<uint64_t>(d));
        if (r.play_ms > kPlayMax + 999) r.play_ms = kPlayMax;
    }
    s.ticks = static_cast<int32_t>(static_cast<uint32_t>(s.ticks) + 1u) % 0x7fffffff;
    r.second_steps = static_cast<int32_t>(static_cast<uint32_t>(r.second_steps) + 1u);
    r.second = static_cast<int32_t>(h.Now() / 1000);
    if (r.second != r.last_second) {
        r.fps = r.second_steps;
        r.second_steps = 0;
        r.last_second = r.second;
    }
}
}  // namespace

// PARITY: VERIFIED GameClass::run @ 0x3d7830..0x3d7cfc (emu_run)
bool RunStep(RunHost &h, State &s, Run &r) {
    const auto remake = [&] {  // the textures the pause lost, as far as one call gets
        h.Call(kRunTouchClear, {});
        r.textures = h.Call(kRunRecreate, {r.textures});
        return r.textures == h.Call(kRunTextureCount, {});
    };
    if (!s.ready) {
        if (s.blank) {
            if (!remake()) return false;
            if (h.Call(kRunHasFont, {})) {
                h.Call(kRunTextureOn, {});
                h.Call(kRunFontResume, {});
            }
            h.Call(kRunInitFont, {});
            h.Call(kRunSoundResume, {});
        }
        s.blank = 0;
        r.textures = 0;
        r.last_ms = h.Now();
        if (!(h.Call(kRunInitialize, {}) & 1)) {
            if (h.Call(kRunHasFont, {})) h.Call(kRunFontSync, {});
            return false;
        }
        s.ready = 1;
    }
    if (s.blank) {
        if (!remake()) return false;
        h.Call(kRunTextureOn, {});
        h.Call(kRunFontResume, {});
        h.Call(kRunInitFont, {});
        h.Call(kRunPurchaseResume, {});
        h.Call(kRunSoundResume, {});
        if (s.mode == kBattle) h.Call(kRunBattleResume, {});
        s.blank = 0;
        r.textures = 0;
    } else {
        h.Call(kRunRecreateCheck, {});
        if (h.Call(kRunFontTexture, {}) == 2) h.Call(kRunFontResume, {});
    }
    h.Call(kRunCheckFont, {});
    const int32_t count = r.count, runs = std::max(count, 0);
    s.redraw = 0;
    r.count = 1;
    if (r.fast) r.due = kStepDue;
    for (int32_t done = 0; r.due >= kStepDue; done += runs) {
        r.due -= kStepDue;
        for (int32_t i = 0; i < count; ++i) {
            if (done + i >= 1) h.Call(kRunTouchUpdate, {});
            StepKeys(s, r);
            h.Call(kRunMainFunc, {});
            h.Call(kRunPaletteSync, {});
            h.Call(kRunChangeMainFunc, {});
            StepClocks(h, s, r);
        }
        if (s.redraw && r.due >= kStepDue) break;
    }
    if (h.Call(kRunHasFont, {})) h.Call(kRunFontSync, {});
    h.Call(kRunSoundSync, {});
    if (s.sys_dirty && s.has_sys && (h.Call(kRunSaveSystem, {s.sys_size}) & 1)) s.sys_dirty = 0;
    r.due = static_cast<int32_t>(static_cast<uint32_t>(r.due) + static_cast<uint32_t>(r.pace));
    return true;
}

// PARITY: VERIFIED GameClass::init @ 0x3d6818..0x3d6b3c (emu_run)
void Init(InitHost &h, InitWords &w) {
    w.width = 640;
    w.b1a160 = w.b1a1b0 = 0;
    for (int32_t i = 0; i < 24; ++i) h.MemberNo(i, i);
    w.dialog = 0;
    w.party.fill(-1);
    h.Create(InitHost::kTextures, 0x200);
    h.Create(InitHost::kAnimes, 0x400);
    h.Create(InitHost::kObjects, 0x20);
    h.Create(InitHost::kEffects, 0x100);
    h.Create(InitHost::kParticles, 0x200);
    h.Create(InitHost::kSprites, 0x80);
    w.count = 1;
    w.b17520 = w.ba0 = w.b175f0 = 0;
    w.i17568 = w.i175f4 = 0;
}

const std::array<const char *, 8> kBootFiles{"boot_data.dat", "layout.dat", "field_constant.dat", "field_anm.dat",
                                             "feanm.dat", "feefc.dat", "btlanm_sp.dat", "btlefc_sp.dat"};
const std::array<const char *, 3> kBootPacks{"bganm.dat", "bsc.dat", "form.bin"};

// PARITY: VERIFIED GameClass::LoadBootData @ 0x3dd110..0x3dd598 (emu_run)
bool LoadBootData(BootHost &h, BootWords &w, bool again) {
    if (!again && w.loaded) return true;
    w.story = w.scenario;
    h.Call(kBootMemoryRelease, {2});
    h.Call(kBootMemoryList, {2});
    const auto fail = [&] {
        h.Call(kBootMemoryList, {-1});
        return false;
    };
    if (!(h.Call(kBootSound, {}) & 1)) return fail();
    h.Call(kBootLoad, {kFileBoot});
    h.Call(kBootLevels, {});
    for (int32_t i = 0; i < 8; ++i) h.Call(kBootTable, {i});
    bool ok = true;
    for (const int32_t sec : {10, 12, 14}) ok = ok && h.Call(kBootSection, {sec});
    if (ok) ok = h.Call(kBootPurchase, {}) & 1;
    h.Call(kBootPurchaseSet, {});
    for (int32_t f = kFileLayout; f <= kFileBattleEffect; ++f)
        if (!h.Call(kBootLoad, {f})) return fail();
    w.rate = {1, 100, 100, 100};
    if (!(h.Call(kBootStory, {}) & 1) || !ok) return fail();
    h.Call(kBootInitGame, {});
    if (!(h.Call(kBootStart, {}) & 1)) {
        h.Call(kBootFieldDispose, {});
        return false;
    }
    const bool field = h.Call(kBootField, {}) & 1;
    h.Call(kBootFieldDispose, {});
    if (!field) return false;
    w.loaded = 1;
    for (int32_t i = 0; i < 3; ++i) h.Call(kBootPack, {i});
    h.Call(kBootMemoryList, {-1});
    return true;
}

// PARITY: VERIFIED GameClass::SettingMessageData @ 0x3dd5bc..0x3dd7d0 (emu_run)
void SettingMessageData(NameHost &h, const NameCounts &n) {
    const auto pairs = [&](NameOf of, int32_t count) {
        for (int32_t i = 0; i < count; ++i) h.Set(of, i, 0, 2 * i), h.Set(of, i, 1, 2 * i + 1);
    };
    pairs(kOfItem, 0x280);
    pairs(kOfMagic, n.magic);
    pairs(kOfJob, n.jobs);
    pairs(kOfCommand, n.commands);
    pairs(kOfPassive, n.passives);
    for (int32_t i = 0; i < n.monsters; ++i) h.Set(kOfMonster, i, 0, i);
    for (int32_t i = 0; i < n.scenarios; ++i)
        for (int32_t f = 0; f < 3; ++f) h.Set(kOfScenario, i, f, 3 * i + f);
    h.LoadHelp();
    for (int32_t i = 0; i < std::max(1, std::min(6, n.purchases)); ++i) h.Set(kOfPurchase, i, 0, i);
}

// PARITY: VERIFIED GameClass::CalcPlayerJobModelPattern @ 0x3f013c..0x3f0218 (emu_run): the frog's and the mini's, the member's own
// look (+0xb0), with `job` the job's if it has one for the member's kind (+0x31), else the walking look, which
// `walk` also asks for in the field
Look CalcPlayerJobModelPattern(const uint8_t *m, const uint8_t *jobs, bool walk, bool job, int32_t flags, bool fallen) {
    const auto s16 = [m](size_t o) { return static_cast<int32_t>(static_cast<int16_t>(m[o] | m[o + 1] << 8)); };
    Look l;
    l.palette = m[0xbb];
    if (flags & kLookFrog) return {3, 2, l.palette};
    if (flags & kLookMini) return {0, 4, l.palette};
    if (m[0xb0]) {
        l.pattern = m[0xb5], l.image = s16(0xb2), l.palette = m[0xb4];
    } else {
        const uint8_t *r = jobs + static_cast<size_t>(m[0x34]) * 0x98 + m[0x31];
        l.pattern = r[0x14], l.image = r[0x11];
        if (!job || l.image < 1 || ((flags & kLookField) && walk)) l.pattern = m[0xba], l.image = s16(0xb6), l.palette = m[0xb8];
    }
    if (fallen) l.pattern = 9;
    return l;
}

// PARITY: VERIFIED GameClass::ReadPlayerJobModel @ 0x3f3724..0x3f3918 (emu_run; CalcPlayerJobModelPattern is inlined in it)
int32_t ReadPlayerJobModel(LookHost &h, const uint8_t *m, const uint8_t *jobs, int32_t slot, int32_t now, bool walk, bool job, int32_t flags,
                           bool fallen) {
    const Look l = CalcPlayerJobModelPattern(m, jobs, walk, job, flags, fallen);
    if (l.Key() == now) return now;
    h.ResetPalette(slot);
    h.DisposeImage(slot);
    if (h.LoadCharaImage(slot, l.image, l.palette, fallen)) {
        h.SetAnime(l.pattern);
        h.SetSize();
    }
    h.SetImage(slot);
    return l.Key();
}

// PARITY: VERIFIED GameClass::LoadCharaImage @ 0x3f3544..0x3f3644 (emu_run; the read itself is the host's)
std::string CharaImageFile(FileHost &h, int32_t image, int32_t palette, bool second) {
    const std::string base = "fldchr" + std::to_string(image) + "_";
    if (second) return base + std::to_string(palette) + "_1.dat";
    const std::string name = base + std::to_string(palette) + ".dat";
    return h.Exists(name) ? name : base + "0.dat";
}

// PARITY: VERIFIED FieldClass::GetCharaData @ 0x3cc78c..0x3ccb04 (emu_run; 0x3cc784 passes index 0)
int32_t GetCharaData(const uint8_t *m, int32_t member, int32_t kind, int32_t index, int32_t member_no, int32_t *bad) {
    *bad = -1;
    if (static_cast<uint32_t>(member) >= 0x18) return *bad = 0, 0;
    if (static_cast<uint32_t>(kind) > 34) return *bad = 1, 0;
    const auto s8 = [m](size_t o) { return static_cast<int32_t>(static_cast<int8_t>(m[o])); };
    const auto s16 = [m](size_t o) { return static_cast<int32_t>(static_cast<int16_t>(m[o] | m[o + 1] << 8)); };
    const auto s32 = [m](size_t o) {
        int32_t v;
        std::memcpy(&v, m + o, 4);
        return v;
    };
    static constexpr std::array<uint16_t, 16> kWord{0x1f0, 0x1f4, 0x118, 0x11c, 0x20c, 0x210, 0x214, 0x218,
                                                    0x21c, 0x220, 0x1f8, 0x200, 0x208, 0x204, 0x1fc, 0x120};
    switch (kind) {
        case 0: return s8(0x30);
        case 1: return 0;
        case 2: return s8(0x114) + 1;
        case 19: return s8(0xc4 + static_cast<size_t>(m[0x34]));
        case 20: return m[0x34];
        case 21: return s16(0xec + 2 * static_cast<size_t>(m[0x34]));
        case 22: case 23: case 24: case 25: case 26: return s16(0x4e + 2 * static_cast<size_t>(kind - 22));
        case 27: return s32(0x134);
        case 28: return member_no;
        case 29: return s16(static_cast<size_t>(0x304 + 2 * static_cast<int64_t>(index)));
        case 30: case 31: case 32: case 33: case 34: return s32(0x58) >> (kind - 30) & 1;
        default: return s32(kWord[static_cast<size_t>(kind - 3)]);
    }
}

// PARITY: VERIFIED FieldClass::LoadShadow @ 0x3b4124..0x3b4234 (emu_run)
void LoadShadow(ShadowHost &h, const uint8_t *k) {
    const int32_t near = h.LoadResourceImage(k[7], 0) + 0x6f;
    for (int32_t i = 0; i < 64; ++i) h.Animator(i, k[9], near, 1);
    h.Animator(64, k[9], h.LoadResourceImage(k[8], 0) + 0x6f, 2);
}

// PARITY: VERIFIED GameClass::LearnJob @ 0x3e0f14..0x3e0f48 (emu_run)
void LearnJob(uint8_t *jobs, int32_t job) {
    if (static_cast<uint32_t>(job) <= 0x13) jobs[job >> 3] = static_cast<uint8_t>(jobs[job >> 3] | 1u << (job & 7));
}
// PARITY: VERIFIED GameClass::ForgetJob @ 0x3ea880..0x3ea8b8 (emu_run: no bound)
void ForgetJob(uint8_t *jobs, int32_t job) { jobs[job / 8] = static_cast<uint8_t>(jobs[job / 8] & ~(1u << (job & 7))); }
// PARITY: VERIFIED GameClass::ForgetMagicGlobal @ 0x3ea974..0x3ea9c4 (emu_run)
void ForgetMagicGlobal(uint8_t *magic, int32_t bag, int32_t id) {
    if (id > 0xff) return;
    uint8_t &b = magic[static_cast<ptrdiff_t>(bag) * 32 + id / 8];
    b = static_cast<uint8_t>(b & ~(1u << (id & 7)));
}
// PARITY: VERIFIED GameClass::ModeCheck @ 0x3e1b68..0x3e1b80 (emu_run)
bool ModeCheck(const State &s, int32_t mode) { return s.mode == mode; }
// PARITY: VERIFIED GameClass::CheckMemory @ 0x3e3af8..0x3e3b14 (emu_run)
bool CheckMemory(const int32_t *memory, int32_t k) { return memory[k] < 0xff; }

}  // namespace ffd::game::gmain
