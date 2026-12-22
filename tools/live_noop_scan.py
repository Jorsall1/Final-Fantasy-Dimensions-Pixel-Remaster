#!/usr/bin/env python3
"""live_noop_scan.py -- the "Live no-op hooks" list (CLAUDE.md): (1) btl::Hooks virtuals whose default is a no-op /
neutral answer and that the live battle (PortBtlHooks / LiveBtlHooks, game/battle_system.cpp) does not override;
(2) explicit empty live overrides (`override {}`) in src/game. Prints one line per entry and a count."""
import re
import sys

src = open("src/game/battle_core.h").read()
i = src.index("struct Hooks {")
j = src.index("\n};", i)
hooks = src[i:j]
virt = re.findall(r"virtual [^;{]*?\b(\w+)\(([^)]*)\)[^;{]*\{([^}]*)\}", hooks)
live = open("src/game/battle_system.cpp").read()
a = live.index("struct PortBtlHooks")
b = live.index("// PARITY: GLUE-ADAPTER the frame: the VERIFIED btl::BattleSceneDraw")
over = set(re.findall(r"\b(\w+)\([^)]*\)\s*(?:const\s*)?override", live[a:b]))
out = []
for name, _args, body in virt:
    if name in over:
        continue
    out.append(("btl::Hooks", name, body.strip() or "(empty)"))
for path in ("src/game/battle_system.cpp", "src/game/field_scene.cpp", "src/game/field_menu.cpp",
             "src/game/field_menu_pages.cpp", "src/game/field_menu_items.cpp", "src/game/field_event.cpp",
             "src/game/text_host.cpp", "src/game/field_mode.cpp", "src/game/main_live.cpp"):
    try:
        t = open(path).read()
    except OSError:
        continue
    for m in re.finditer(r"\b(\w+)\([^)]*\)\s*(?:const\s*)?override\s*\{\s*\}", t):
        out.append((path.split("/")[-1], m.group(1), "(empty override)"))
# (3) Milestone 94: the effect player's host (mtx::BtlEfcHost / EfcHost defaults, game/mtx_efc.h) the live
# LiveBtlHooks::EfcMem does not override.
eh = open("src/game/mtx_efc.h").read()
ei = eh.index("struct EfcHost : Host {")
ej = eh.index("\n};", eh.index("struct BtlEfcHost : EfcDrawHost {"))
evirt = re.findall(r"virtual [^;{]*?\b(\w+)\(([^)]*)\)[^;{]*\{([^}]*)\}", eh[ei:ej])
ea = live.index("struct EfcMem final : mtx::BtlEfcHost")
eb = live.index("EfcMem efc_mem", ea)
eover = set(re.findall(r"\b(\w+)\([^)]*\)\s*(?:const\s*)?override", live[ea:eb]))
for name, _args, body in evirt:
    if name not in eover:
        out.append(("mtx::BtlEfcHost", name, body.strip() or "(empty)"))
# Entries with no visible or timing effect, and why (the rest must be bridged).
JUSTIFIED = {
    # harness switches: the default runs the verified port
    **{n: "harness switch: the default runs the verified port" for n, _a, _b in virt if n.endswith("Override")},
    # the sprite-object fallbacks: used only when BTLACT +0x648 maps no object (the live battle always maps one)
    "SetAnimeID": "object fallback (live objects are mapped)", "MovePos": "object fallback (live objects are mapped)",
    "SetObjectHome": "object fallback", "SetObjectFlip": "object fallback", "SetObjectLayer": "object fallback",
    "ObjectAnimating": "object fallback", "ObjectStop": "object fallback", "SpriteBox": "object fallback",
    # memory / object lifetime: the port's images are owned by vectors
    "FreeMem": "memory: vector-owned", "OperatorDelete": "memory", "OperatorDeleteArray": "memory",
    "ReleaseMemoryList": "memory", "ScriptBufferRelease": "memory", "MenuWidgetDtor": "memory", "MenuItemDtor": "memory",
    "WidgetFinalize": "memory", "MenuWidgetFinalize": "memory", "ListControlRelease": "memory", "Free": "memory",
    "VTable": "object identity only", "MenuCtor": "widget construction (UI layer: replaced by the pad UI)",
    "AnmManagerExec": "no MtxAnmManager animators exist live (the effect animators: EffectPlay not ported)",
    "Sprintf": "debug log text", "SprintfN": "debug log text",
    # Milestone 97: the per-tick sprite pass (StepDrawGfx::StateSink) applies only the effect draw's state writes;
    # MtxObjCtrl::Draw restores what it changes, MtxAnmCtrl::Draw and DrawImageEx write nothing (the pixels are drawn
    # by the frame's own pass, BattleGfx::PixelSink).
    "Image": "per-tick state pass: DrawImageEx writes no state", "Anime": "per-tick state pass: MtxAnmCtrl::Draw writes no state",
    "Obj": "per-tick state pass: MtxObjCtrl::Draw restores what it changes",
    # Milestone 110: the touch widgets (MenuWidget, MenuItem, JobsMenu*; the taps on them). CLAUDE.md "UI": the pad / keyboard UI
    # replaces that layer; its picks reach the verified menu code through the widgets' result words (the trace's I / W lines).
    **{n: "touch widget layer: replaced by the pad UI (CLAUDE.md UI)" for n in (
        "MenuWidgetUpdate", "CalcMoveLength", "CalcTouchMove", "SetViewEnableItemID", "StartTouchRectCheck", "SetTouchRect",
        "HitStartTouchRectID", "CalcMovePosition", "TouchWord", "MenuButton", "MenuScrollBar", "MenuEquipList", "WidgetAddItem",
        "ListSetScroll", "MenuItemUpdate", "TouchStartPosition", "MenuMoveButton", "MenuItemInit", "ItemListSetSize",
        "MainWidgetAddItem", "NewButton", "AddItem", "RemoveItem", "ResetSelectState", "SelectWidget")},
    "ReserveSoft": "the touch screen's two soft buttons (App's key labels): the pad has its own keys",
    "NewParticle": "the bursts come from SpawnParticles (game/mtx_particle.cpp, live); this only counts for a host without it",
    # The field scene's main mode: GameClass already runs the field when these are asked (ModeCheck(3) true).
    "ModeChange": "GameClass's scene change: the port's field scene is the one running",
    "SetWipe": "GameClass's wipe of a scene change: the port's field scene is the one running",
    # Text: the pixel font has one size (CLAUDE.md: the pixel font is kept).
    "SetFontSize": "the pixel font has one size", "SetAltFontSize": "the pixel font has one size", "FontSize": "the pixel font has one size",
    "OrAppFlags": "App's trigger-in bit 0x800000: no KeyTrigger / KeyRepeat of 1.2.0 asks for it",
    "SprintfStr": "debug log text",
    "Icon": "DrawMessageWindow's page arrow: MsgHost::DrawIcon draws the same icon at the same place",
    # The encounter transition's matrix calls: the port draws its result with its own camera (DrawEncountEffectAndroid).
    **{n: "matrix / depth state of the encounter transition: the port's renderer has its own" for n in (
        "SetDepthTest", "PushMatrix", "PopMatrix", "Set3DMode", "SetMatrixMode", "LoadIdentity", "Ortho", "Scale")},
    # Milestone 115: FieldMenu::Looks runs the verified ReadPlayerJobModel only to learn which picture it picks.
    **{n: "a query (which picture): nothing is loaded or drawn there" for n in ("ResetPalette", "DisposeImage", "SetSize", "SetImage")},
    "DrawFade": "DrawFadeVerified draws the same fade block",
}
bad = 0
for host, name, body in out:
    why = JUSTIFIED.get(name, "")
    bad += not why
    print("%-22s %-34s %s" % (host, name, why or "UNJUSTIFIED " + body[:40]))
print("live no-op hooks: %d (%d justified, %d unjustified)" % (len(out), len(out) - bad, bad))
