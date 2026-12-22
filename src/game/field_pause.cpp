// field_pause.cpp -- the field's other pause modes (Milestone 107, see field_mode.h): the connect pause (DOWNLOAD's
// 0x50000), the scene pause (SOUND_WAIT's 0x60000 and 0x60001, a message over the still scene) and the end (0x100000).
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: VERIFIED the helpers; emu_scene
#include "game/field_mode.h"
#include "game/field_player.h"

namespace ffd::game::fieldmode {

namespace {

constexpr const char *kFmtMode = "SetNextMode() mode=%s";                      // 0x7233a
constexpr const char *kFmtNext = " next-mode=%s->%s";                          // 0x71581
constexpr const char *kFmtParam = " param=%d next-param=%d->%d\n";             // 0x716ac
constexpr const char *kFmtOverflow = "AddTrigger() overflow type=%s param=%d"; // 0x704d4
constexpr const char *kFmtConnect = "UpdateConnectMode() mode=%s->%s";         // 0x72944

int32_t Add(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) + static_cast<uint32_t>(b)); }
const char *Name(int32_t mode) { return fieldchr::GetModeName(mode); }

void SetNext(Host &h, Field &f, int32_t mode, const char *name) {
    fieldchr::State::Ctl &t = f.s.ctl;
    h.Sprintf(kFmtMode, {}, {Name(t.c18)});
    h.Sprintf(kFmtNext, {}, {Name(t.c20), name});
    h.Sprintf(kFmtParam, {t.c28, t.c2c, 0}, {});
    t.c20 = mode;
    t.c2c = 0;
}

void AddTrigger(Host &h, Field &f, int32_t kind, const char *name) {
    fieldtrig::State &q = f.trig;
    if (q.count >= 0x20) return h.Sprintf(kFmtOverflow, {0}, {name});
    q.e[static_cast<size_t>(q.count)] = {kind, 0};
    ++q.count;
}

const char *ConnectName(int32_t v) {  // 0x459140
    static constexpr const char *kNames[12] = {"none",  "start", "check",    "connect", "web_to_confirm", "complete",
                                               "empty", "empty", "to_title", "to_web",  "to_return",      "success"};
    return static_cast<uint32_t>(v) <= 0xb ? kNames[v] : "empty";
}

}  // namespace

// PARITY: VERIFIED FieldClass::ModeConnectPause @ 0x3b3adc..0x3b3d50 (emu_scene): connect_pause_init -> main runs the
// connect dialog -> end: trigger 11 "connect_end", back to the field (the dialog's step 11, success) or to the title
void ModeConnectPause(Host &h, Field &f) {
    switch (f.s.ctl.c18) {
        case 0x50000: SetNext(h, f, 0x50001, "connect_pause_main"); return;
        case 0x50001:
            if (!MoveConnect(h, f)) SetNext(h, f, 0x51000, "connect_pause_end");
            return;
        case 0x51000: {
            AddTrigger(h, f, 11, "connect_end");
            const int32_t to = ConnectResultToMode(f);
            SetNext(h, f, to, Name(to));
            return;
        }
        default: return;
    }
}

// PARITY: VERIFIED FieldClass::ModeScenePause @ 0x3b3d50..0x3b3fec (emu_scene): scene_pause_init (0x60000 sound wait, 0x60001
// message) -> 0x60100 until MoveScenePause is done -> 0x61000: trigger 34 "empty", back to main_main
void ModeScenePause(Host &h, Field &f) {
    switch (f.s.ctl.c18) {
        case 0x60000:
        case 0x60001: SetNext(h, f, 0x60100, "scene_pause_main"); return;
        case 0x60100:
            if (!MoveScenePause(h, f)) SetNext(h, f, 0x61000, "scene_pause_end");
            return;
        case 0x61000:
            AddTrigger(h, f, 34, "empty");
            SetNext(h, f, 0x20000, "main_main");
            return;
        default: return;
    }
}

// PARITY: VERIFIED FieldClass::ModeEnd @ 0x3b3fec..0x3b40f0 (emu_scene): end_init / 0x100002 / 0x100003 -> end_end (0x101000),
// which asks GameClass for the next scene through a wipe: the wipe of +0xc1c's low half (0x6f3c8: title, ending, ...)
void ModeEnd(Host &h, Field &f) {
    const int32_t mode = f.s.ctl.c18;
    if (mode == 0x100000 || mode == 0x100002 || mode == 0x100003) return SetNext(h, f, 0x101000, "end_end");
    if (mode != 0x101000) return;
    static constexpr int32_t kScenes[4] = {1, 1, 1, 2};  // 0x6f3c8 (the end modes 0x100000..0x100003)
    const uint32_t i = static_cast<uint32_t>(f.m.c1c) & 0xffffu;
    h.Call(kSetWipe, {kScenes[i & 3], 0, 0});
}

// PARITY: VERIFIED FieldClass::MoveConnect @ 0x3b5d24..0x3b5db8 (emu_scene)
bool MoveConnect(Host &h, Field &f) {
    State &m = f.m;
    if (m.connect != m.connect_next) {
        h.Sprintf(kFmtConnect, {}, {ConnectName(m.connect), ConnectName(m.connect_next)});
        m.connect = m.connect_next;
    }
    return (h.Call(kMoveConnectCertify, {}) & 1) != 0;
}

// PARITY: VERIFIED FieldClass::ConnectResultToMode @ 0x3b5db8..0x3b5dd4 (emu_scene)
int32_t ConnectResultToMode(const Field &f) { return f.m.connect == 0xb ? 0x20000 : 0x100000; }

// PARITY: VERIFIED FieldClass::MoveScenePause @ 0x3b5ef0..0x3b5f7c (emu_scene): a sound wait lasts while channel 0 sounds, at
// most 150 ticks; a message while it is open
bool MoveScenePause(Host &h, Field &f) {
    if (f.m.c1c == 0x60001) {
        h.Call(kMoveMessage, {});
        return (h.Call(kIsMessageActive, {}) & 1) != 0;
    }
    if (f.m.c1c != 0x60000) return false;
    const int32_t n = f.m.fca8;
    f.m.fca8 = Add(n, 1);
    return n < 0x95 && IsSoundPlay(h);
}

// PARITY: VERIFIED FieldClass::IsSoundPlay @ 0x3b5f7c..0x3b5f94 (emu_scene)
bool IsSoundPlay(Host &h) { return (h.Call(kIsPlayBGM, {}) & 1) != 0; }

}  // namespace ffd::game::fieldmode
