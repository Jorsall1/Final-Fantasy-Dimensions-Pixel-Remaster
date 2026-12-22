// field_mapload.cpp -- see field_mapload.h.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: VERIFIED emu_mapload (tools/parity/emu_mapload.py: unicorn, random and directed cases)

#include "game/field_mapload.h"

#include <algorithm>

namespace ffd::game::fieldmap {

bool g_canary = false;

namespace {

int32_t Be16(const uint8_t *p, size_t at) { return static_cast<int16_t>(p[at] << 8 | p[at + 1]); }  // GetBuffToWord

bool Has(const Words &w, Block b, size_t i = 0) {
    const auto &v = w.block[static_cast<size_t>(b)];
    return i < v.size() && v[i] != 0;
}

void SetBlock(Words &w, Block b, size_t n) { w.block[static_cast<size_t>(b)].assign(n, 1); }

// _FREE and the pointer cleared, when it is not NULL.
void Free(Ctx &c, Block b, int32_t i = 0) {
    if (!Has(c.w, b, static_cast<size_t>(i))) return;
    c.h.Call(kFree, {b, i});
    c.w.block[static_cast<size_t>(b)][static_cast<size_t>(i)] = 0;
}

int32_t &View(Words &w, int32_t off) { return w.f8ac[static_cast<size_t>(off - 0xf8ac) / 4]; }

void ResetMessage(Words &w) {
    w.msg.fill(0);
    w.msg[3] = 6;  // +0x34c
}

// The chara record with the event's id, -1 for none (the first of the 64).
int32_t CharaOf(Ctx &c, int32_t event) {
    const int32_t id = static_cast<int16_t>(c.h.EventByte(event, 0) << 8 | c.h.EventByte(event, 1));
    for (int32_t k = 0; k < 64; ++k)
        if (c.h.CharaId(k) == id) return k;
    return -1;
}

}  // namespace

// PARITY: VERIFIED FieldClass::ReloadEventData(char*) @ 0x3bc144..0x3bc1d0; emu_mapload: a chara event's chara loads the
// event's picture (bytes 0x2b..0x2d) again
void ReloadEventData(Ctx &c, int32_t event) {
    if (c.h.EventByte(event, 7) != 0) return;
    const int32_t k = CharaOf(c, event);
    c.h.Call(kLoadCharaImage, {k, static_cast<int16_t>(c.h.EventByte(event, 0x2b) << 8 | c.h.EventByte(event, 0x2c)),
                               c.h.EventByte(event, 0x2d)});
}

// PARITY: VERIFIED FieldClass::InitEventData(int, bool) @ 0x3bbc84..0x3bbd38; emu_mapload: a chara event's chara is set
// up, or on a kept load only its picture loaded
void InitEventData(Ctx &c, int32_t event, bool keep) {
    if (keep) return ReloadEventData(c, event);  // (the same body, inlined)
    if (c.h.EventByte(event, 7) == 0) c.h.Call(kInitEventDataOfChara, {event});
}

// PARITY: VERIFIED FieldClass::LoadMap @ 0x3b1bd4..0x3b2408; emu_mapload. A kept load (continue, reload) leaves the
// charas, the tune, the battles' tune and the encounter ratio as they are.
bool LoadMap(Ctx &c, int32_t map, int32_t layer, int32_t x, int32_t y, int32_t dir, bool keep) {
    Host &h = c.h;
    Words &w = c.w;
    h.Sprintf("mapID=%d", {map});
    h.Sprintf(" layer=%d x=%d y=%d dir=%d", {layer, x, y, dir});
    h.Sprintf(" isReload=%s\n", {keep ? 1 : 0});
    if (Be16(c.fconst, 0x89) > map || Be16(c.fconst, 0x8b) < map) return false;
    if (w.e464 != w.g19fe8) {
        h.Sprintf("//==================== MoveScenario=%d ======================//", {w.e464});
        w.g19fe0 = w.e464;
        h.Call(kLoadStory, {});
    }
    w.dc10[0] = map;
    w.g19fe4 = std::max(w.g19fe4, std::max(w.g19fe0, w.g19fe8));
    if (h.Call(kReadMap, {map}) == 0) return false;
    const int32_t size = h.Call(kMapInfoSize, {});
    h.Call(kLoadMapInfo, {});
    if (!keep) {
        w.b5b1 = w.b5b2;
        w.dc58 = w.dc5c;
        w.ad0[6] = w.ad0[7];
        w.ad0[0] = w.ad0[1];
        h.Call(kInitChara, {});
        if (layer == -1) layer = w.dc48[0], x = w.dc48[1], y = w.dc48[2], dir = w.dc48[3];
        h.Call(kInitPlayer, {layer, x, y, dir});
        w.d9d78 = h.Call(kPlayerAnimator, {});
    } else if (g_canary) {
        w.ad0[0] = w.ad0[1];
    }
    h.Call(kInitScroll, {});
    const size_t chips = (w.dab0[0] != -1 ? 1u : 0u) + (w.dab0[4] != -1 ? 1u : 0u);
    SetBlock(w, kChipTables, 1);
    SetBlock(w, kChipTable, chips);
    if (chips > 0) h.Call(kLoadChipAttribute, {0, w.dab0[0]});
    if (chips > 1) h.Call(kLoadChipAttribute, {1, w.dab0[4]});
    h.Sprintf("map-width=%d map-height=%d", {w.dc10[2], w.dc10[3]});
    h.Sprintf("clear-chipID=%d", {w.dc10[4]});
    h.Sprintf("bgm=%d battle-bgm=%d", {w.dc58, w.ad0[6]});
    h.Sprintf("battle-bg=%d battle-bg-water=%d encount-ratio=%d", {w.ad0[2], w.ad0[4], w.ad0[0]});
    h.Sprintf("map-flags=%d", {w.dc10[6]});
    // The event tables: the map's events, then the common ones' entries.
    w.event_count = h.Call(kEventCount, {});
    const int32_t total = w.event_count + w.common_count;
    w.event.assign(static_cast<size_t>(std::max(total, 0)), Event{});
    for (int32_t i = 0; i < total; ++i) {
        Event &e = w.event[static_cast<size_t>(i)];
        e.wait.fill(0);
        e.count = 0;
        if (i >= w.event_count) e.common = i - w.event_count;
    }
    for (Block b : {kEventHeaders, kEventLineLists, kEventLineCounts, kEventWaits, kEventStacks, kEventCounts})
        SetBlock(w, b, 1);
    SetBlock(w, kEventStack, w.event.size());
    SetBlock(w, kEventLines, w.event.size());
    h.Call(kLoadEventData, {size + 5, w.event_count});
    for (int32_t i = 0; i < w.event_count; ++i) h.Call(kInitEventData, {i, keep ? 1 : 0});
    h.Call(kSetControlMember, {h.Call(kGetControlMemberPos, {})});
    h.Call(kCharaAnime, {});
    h.Call(kSetPaletteChange, {-1, 0xff, 0, 1, 0, 7, 0});
    for (int32_t i = 0; i < total; ++i) w.event[static_cast<size_t>(i)].wait = {i, 0, 0};
    w.trigger.fill(0);
    h.Call(kInitEventInfo, {});
    h.Call(kInitEventObserveTarget, {});
    w.fbd0 = 0;
    w.fc23 = 0;
    w.e468 = w.e46c = 0;
    return true;
}

// PARITY: VERIFIED FieldClass::InitMapInfo @ 0x3af3e8..0x3af458; emu_mapload
void InitMapInfo(Ctx &c) {
    Words &w = c.w;
    w.b5b0 = w.b5b1 = 0;
    w.b5b4 = 0;
    w.ac0 = 0;
    w.block[kMapHeader].clear();
    w.ad0.fill(0);
    w.dab0.fill(0);
    w.dab0[0] = w.dab0[4] = -1;
    w.block[kChipTables].clear();
    w.dc10 = {0, -1, 0, 0, 0, 0, 0};
    w.layers = 0;
    w.block[kLayers].clear();
    w.dc58 = w.dc5c = 0;
}

// PARITY: VERIFIED FieldClass::Init3DData @ 0x3af458..0x3af514; emu_mapload: the eye distance 386 (twice), the fog colour
// field_constant +0xa5..a7, the tilt +0x9c, the zoom +0xa3
void Init3DData(Ctx &c) {
    Words &w = c.w;
    View(w, 0xf8c4) = View(w, 0xf8c8) = 0;
    View(w, 0xf8c0) = View(w, 0xf8ac) = 0x43c10000;
    View(w, 0xf9d0) = c.h.Call(kGetColor, {c.fconst[0xa5], c.fconst[0xa6], c.fconst[0xa7], 0xff});
    for (int32_t o = 0xf9d4; o < 0xfa28; o += 4) View(w, o) = 0;
    View(w, 0xfa00) = c.fconst[0x9c];
    View(w, 0xfa14) = Be16(c.fconst, 0xa3);
    c.h.Call(kInitMiniMap, {});
}

// PARITY: VERIFIED FieldClass::InitShadow @ 0x3aef54..0x3aefbc; emu_mapload
void InitShadow(Ctx &c) {
    c.h.Call(kSetMemoryListType, {1});
    for (int32_t i = 0; i <= 64; ++i) c.h.Call(kShadowInit, {i});
    c.h.Call(kResetMemoryListType, {});
}

// PARITY: VERIFIED FieldClass::InitCharaAnime @ 0x3af514..0x3af570; emu_mapload
void InitCharaAnime(Ctx &c) {
    c.h.Call(kSetMemoryListType, {1});
    for (int32_t i = 0; i < 64; ++i) c.h.Call(kAnmRelease, {i});
    c.h.Call(kResetMemoryListType, {});
}

// PARITY: VERIFIED FieldClass::Initialize @ 0x3aeae4..0x3aee74; emu_mapload (the Init* bodies the compiler inlined are
// the functions above)
void Initialize(Ctx &c) {
    Host &h = c.h;
    Words &w = c.w;
    w.mode.fill(0);
    w.fbb0.fill(0);
    h.Call(kInitFlags, {});
    h.Call(kInitVariables, {});
    h.Call(kInitEffectInfos, {});
    w.faa0.fill(0);
    w.fb8c = {0, 0, 15, 0, 8, 0};
    h.Call(kInitTimerInfo, {});
    h.Call(kInitFadeInfo, {});
    h.Call(kInitShakeInfo, {});
    InitShadow(c);
    h.Call(kInitResourceInfo, {});
    h.Call(kLoadResource, {});
    h.Call(kInitEvent, {});
    w.trigger.fill(0);
    h.Call(kLoadCommonEvent, {});
    InitMapInfo(c);
    Init3DData(c);
    h.Call(kInitFar, {});
    h.Call(kInitBGLayerAnime, {});
    h.Call(kInitScrollInfo, {});
    h.Call(kInitScreenFilter, {});
    InitCharaAnime(c);
    h.Call(kInitChara, {});
    h.Call(kInitPlayer, {0, 0, 0, 0});
    ResetMessage(w);
    w.block[kMessageLines].clear();
    w.block[kMessageName].clear();
    h.Call(kInitSelectInfo, {});
    h.Call(kInitSentence, {});
    h.Call(kInitSentenceInfo, {});
    h.Call(kInitScriptButton, {});
    w.fc23 = 0;
    w.c40 = 0;
    w.c44.fill(0);
    w.size = {0x44200000, 0x43c00000};  // 640, 384
}

// PARITY: VERIFIED FieldClass::ReleaseMap @ 0x3b08d0..0x3b0a24; emu_mapload: the flat view again, the map's blocks freed
void ReleaseMap(Ctx &c) {
    Words &w = c.w;
    w.ad0[8] = w.ad0[9] = 0;
    for (int32_t i = 0; i < w.layers; ++i)
        for (int32_t k = 0; k < 3; ++k) Free(c, kLayerCells, i * 3 + k);
    Free(c, kLayers);
    w.layers = 0;
    w.b5b4 = 0;
    const int32_t chips = (w.dab0[0] != -1 ? 1 : 0) + (w.dab0[4] != -1 ? 1 : 0);
    for (int32_t i = 0; i < chips; ++i) Free(c, kChipTable, i);
    Free(c, kChipTables);
    Free(c, kMapHeader);
}

// PARITY: VERIFIED FieldClass::ReleaseEvent @ 0x3d1640..0x3d1768; emu_mapload: without an event of the map's own the
// common events' stacks are not freed
void ReleaseEvent(Ctx &c) {
    Words &w = c.w;
    if (w.event_count > 0)
        for (int32_t i = 0; i < w.event_count + w.common_count; ++i) Free(c, kEventStack, i);
    Free(c, kEventCounts);
    Free(c, kEventStacks);
    Free(c, kEventWaits);
    for (int32_t i = 0; i < w.event_count; ++i) Free(c, kEventLines, i);
    Free(c, kEventLineLists);
    Free(c, kEventLineCounts);
    Free(c, kEventHeaders);
    w.event_count = 0;
}

// PARITY: VERIFIED FieldClass::ReleaseCommonEvent @ 0x3b0824..0x3b08d0; emu_mapload
void ReleaseCommonEvent(Ctx &c) {
    Words &w = c.w;
    for (int32_t i = 0; i < w.common_count; ++i) {
        Free(c, kCommonLines, i);
        Free(c, kCommonHeader, i);
    }
    Free(c, kCommonLineCounts);
    Free(c, kCommonLineLists);
    Free(c, kCommonHeaders);
    w.common_count = 0;
}

// PARITY: VERIFIED FieldClass::ReleaseProcess @ 0x3b0608..0x3b0708; emu_mapload (ReleaseMessage inlined)
void ReleaseProcess(Ctx &c) {
    Host &h = c.h;
    Words &w = c.w;
    h.Call(kReleaseScriptButton, {});
    h.Call(kReleaseMap, {});
    h.Call(kReleaseEvent, {});
    for (int32_t i = 0; i < 64; ++i) h.Call(kAnmRelease, {i});
    h.Call(kReleaseFar, {});
    h.Call(kReleaseBGLayerAnime, {});
    h.Call(kReleaseScreenFilter, {});
    for (int32_t i = 0; i < w.msg[11]; ++i) Free(c, kMessageLine, i);
    Free(c, kMessageLines);
    Free(c, kMessageName);
    ResetMessage(w);
    h.Call(kReleaseSentence, {});
    h.Call(kReleaseMemoryList, {4});
}

// PARITY: VERIFIED FieldClass::ReleaseOfInit @ 0x3b0af0..0x3b0bac; emu_mapload (InitInit has the same loops inlined)
void ReleaseOfInit(Ctx &c) {
    Host &h = c.h;
    h.Call(kReleaseProcess, {});
    for (int32_t k = 0; k < 64; ++k) {
        h.Call(kDisposeImage, {k + 0x2c});
        h.Call(kReleaseImageInfo, {k});
    }
    for (int32_t i = 0; i < 16; ++i) {
        if (h.Call(kResourceImage, {i}) < 1) continue;
        h.Call(kDisposeImage, {i + 0x6f});
        h.Call(kClearResourceImage, {i});
    }
}

// PARITY: VERIFIED FieldClass::ReleaseOfEnd @ 0x3afc68..0x3afd10; emu_mapload
void ReleaseOfEnd(Ctx &c) {
    if (Has(c.w, kPrimitives)) {
        for (int32_t i = 0; i < 8; ++i) c.h.Call(kReleasePrimitive, {i});
        Free(c, kPrimitives);
    }
    c.h.Call(kReleaseProcess, {});
    c.h.Call(kReleaseEffect, {});
    c.h.Call(kFieldImageDispose, {});
}

// PARITY: VERIFIED FieldClass::FieldSceneEnd @ 0x3afbc8..0x3afc68; emu_mapload
void FieldSceneEnd(Ctx &c) {
    Host &h = c.h;
    Words &w = c.w;
    h.Call(kReleaseScriptButton, {});
    if (Has(w, kListControl)) {
        h.Call(kListRelease, {});
        w.block[kListControl].clear();
    }
    if (Has(w, kButtons)) {
        h.Call(kWidgetClear, {kButtons});
        h.Call(kWidgetDelete, {kButtons});
        w.block[kButtons].clear();
    }
    if (Has(w, kSystemMenu)) {
        h.Call(kWidgetDelete, {kSystemMenu});
        w.block[kSystemMenu].clear();
    }
    h.Call(kReleaseOfEnd, {});
}

}  // namespace ffd::game::fieldmap
