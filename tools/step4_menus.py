#!/usr/bin/env python3
"""step4_menus.py -- Milestone 167, PHASE2.md STEP 4: the menu functions with the pad only, each visit's result = the original's.

Every case is a field run with the pad's keys only (Confirm / Cancel / arrows / X / Start / Select / L / R), FFD_MENU_OPS=1 (the port logs
each action a menu visit did as one "menuop:" line: game/field_menu_pages.cpp TakeBack and its host, game/field_menu.cpp the visit's
random() state) and FFD_FIELD_TRACE (the hand-over groups: GameClass's party, bags, gil, fixed stats and member records at the start
and after every visit). The check, per visit: the ops are replayed on the original under unicorn from the state the visit opened on
(tools/parity/ability_expect.py: MenuClass::ItemEffect / UseMagic / Equip / UnEquip / EquipTakeOffAll / SetEquipStrong,
GameClass::AddItem / SortItem, FieldClass::SwapPartyMember, the row word, the bag's swap) and the state the port left must equal
the original's byte for byte (records without their name words, counts, order, gil, party, fixed stats); an op the original refuses
fails. Each case also names the ops it must reach (the pad must DO the function, not only open the page), and the whole trace
runs under emu_fieldtick (0 mismatches).

  s4_item    the Item page: a Potion on Sol (20 HP), a Megalixir on the party (the "all" target), an item moved (X), the Discard tab
             (Start): Megalixir discarded (the dialog's yes), Small Memory refused (its record +0x26 bit 3), the Use tab, Sort (Select)
  s4_equip   the Equipment page: Broadsword worn, R.Hand emptied (Remove), Iron Sword worn, Optimum (Start), Remove all (X), R to Diana, Optimum
  s4_form    the Row page: Sol <-> Diana swapped, Sol to the back row, Glaive to the back row
  s4_magic   the Magic page: Diana casts Cure on Sol (5 HP) and on herself (full HP: no effect, refused as in the original)
  s4_small   the small cases: one member (L / R stay on Sol), 99 Potions (a full stack used to 98), Potion on full HP (refused), formation
             with one member (no swap), Equipment Optimum with an empty bag (nothing changes), the empty Ability list's Confirm
  canaries   s4_canary_key (FFD_KEY_CANARY=confirm on s4_item: Confirm never reaches the game -> the item ops are missing) and
             s4_canary_fn (FFD_MENU_FN_CANARY=sort: the Sort function taken out -> the bag's order differs from the original's),
             s4_canary_ev (Milestone 168: FFD_MENU_FN_CANARY=event, the item's event taken out -> no event, no rest)
  Milestone 168 (THE LIST's OPEN rows): s4_event (Tent: its event under emu_fieldtick, the trace's H line), s4_teleport (Teleport from
             map 600 with FFD_DUNGEON_RETURN: the cast, its MP, the map change), s4_dialogs (the discard dialog's No; the full bag's Remove
             all and Remove: FullDialog), s4_all (Cure on the party), s4_empty (the empty bag), s4_sorts (the Ability list's sort Y x3, the
             top page's Change twice, the Equipment list's sort Y x3: each list = the original's), s4_shop (3 Potions bought, a
             Broadsword sold: the original's prices), s4_memory (the memory edit: UpdateMemoryParam); the keyboard pass s4_kb_item /
             s4_kb_equip / s4_kb_form (the same keys as keyboard keys through SDL's key events, the same checks)

usage: step4_menus.py --write <out>     the replays + one line per case "<name>|<env>|<ffd args>"
       step4_menus.py --check <out> [--only a,b] [--canary]
"""
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
SO = os.path.join(ROOT, "orig/android/lib/arm64-v8a/libjniproxy.so")
OBB = os.path.join(ROOT, "orig/android/assets/main.obb")
PARTY = "--party 0,6,1,7"


# (Milestone 168, STEP 4's keyboard pass: the default keyboard keys through SDL's own key events -- platform_sdl.cpp DefaultKeycode /
# MapKeycode; replays ignore config.ini's key_* rows)
KEYBOARD = {"confirm": "Z", "cancel": "X", "menu": "C", "x": "S", "start": "Space", "select": "V", "l": "Q", "r": "E",
            "up": "Up", "down": "Down", "left": "Left", "right": "Right"}


def keys(spec, kb=False):
    """'f key' pairs from a compact list: [(frame, key)] -> replay lines; 'shot NAME' -> a screenshot; kb: keyboard keys (down, up 3 later)."""
    out = []
    for f, k in spec:
        if k.startswith("shot "):
            out.append("%d screenshot build/test/%s%s.png" % (f, k[5:], "_kb" if kb else ""))
        elif kb:
            out += ["%d key %s down" % (f, KEYBOARD[k]), "%d key %s up" % (f + 3, KEYBOARD[k])]
        else:
            out.append("%d press %s" % (f, k))
    return sorted(out, key=lambda l: int(l.split()[0])) if kb else out


def t103(keys, use_at, exits=()):
    """T103 (Milestone 181): the Item page opens on its commands -- a Confirm at `use_at` picks Use (the keys from there 20 frames later),
    and each Cancel that left the list for the top page (frames in `exits`, before the shift) now reaches the commands: one more Cancel
    10 frames after it (the keys after it 10 later)."""
    out = []
    for f, k in keys:
        out.append((f + 20 if f >= use_at else f, k))
    out.append((use_at, "confirm"))
    for e in sorted(exits, reverse=True):
        e2 = e + 20 if e >= use_at else e
        out = [(f + 10 if f > e2 else f, k) for f, k in out] + [(e2 + 10, "cancel")]
    return sorted(out, key=lambda x: x[0])


ITEM_KEYS = [(40, "menu"), (74, "confirm"),                                # the top page's Item
             (100, "confirm"), (120, "confirm"), (140, "cancel"),          # Potion -> Sol
             (160, "right"), (170, "confirm"), (190, "confirm"), (210, "cancel"),  # Megalixir -> the party
             (230, "x"), (240, "right"), (250, "down"), (260, "confirm"),  # move place 1 -> 4
             (280, "start"), (300, "shot s4_item_discard"), (310, "confirm"), (340, "confirm"),  # Discard tab: Megalixir, yes
             (380, "left"), (390, "down"), (400, "confirm"), (430, "confirm"),  # Small Memory: refused
             (450, "start"), (470, "select"), (490, "shot s4_item_sorted"),     # Use tab, Sort
             (500, "cancel"), (520, "cancel"), (540, "cancel")]
# (Milestone 188, C3 rule (a): the lists wrap -- the keys that leaned on a stop at a list's end (a second Down on the last row, a third Up
#  on the first) are taken out: the same rows, the same ops)
EQUIP_KEYS = [(40, "menu"), (74, "down"), (84, "down"), (94, "confirm"), (120, "confirm"),  # Equipment, Sol
              (150, "confirm"), (165, "down"), (185, "confirm"), (200, "shot s4_equip_worn"),  # Broadsword
              (210, "confirm"), (220, "up"), (240, "confirm"),  # Remove
              (260, "down"), (270, "confirm"), (280, "confirm"), (290, "cancel"), (300, "up"),  # Iron Sword
              (310, "start"), (325, "shot s4_equip_optimum"), (330, "x"), (345, "shot s4_equip_off"),  # Optimum, Remove all
              (350, "r"), (370, "start"), (385, "shot s4_equip_diana"),  # Diana, Optimum
              (400, "cancel"), (420, "cancel"), (440, "cancel")]
FORM_KEYS = [(40, "menu"), (74, "down"), (80, "down"), (86, "down"), (92, "down"), (120, "confirm"),  # Row
             (150, "confirm"), (175, "down"), (185, "confirm"),           # Sol <-> Diana
             (200, "confirm"), (215, "confirm"), (230, "shot s4_form"),   # the same place twice: Sol's row
             (240, "down"), (250, "down"), (260, "confirm"), (270, "confirm"),  # Glaive's row
             (290, "cancel"), (310, "cancel"), (330, "cancel")]
MAGIC_KEYS = [(40, "menu"),  # (M183, T100: from Item one Down to Magic; was Up x3 -> Back, Left -> Change, Down x4)
              (149, "down"), (164, "confirm"), (174, "down"), (184, "confirm"), (204, "confirm"), (214, "confirm"),
              (229, "confirm"), (240, "shot s4_magic"), (254, "down"), (264, "confirm"), (284, "cancel"), (294, "cancel"),
              (310, "cancel"), (330, "cancel"), (350, "cancel")]
SMALL_KEYS = [(40, "menu"), (74, "confirm"), (100, "confirm"), (120, "confirm"),   # one member, 99 Potions: Sol at 20 HP healed (98 left)
              (140, "confirm"), (155, "shot s4_small_item"), (160, "cancel"),        # again at full HP: refused
              (180, "l"), (190, "r"), (200, "cancel"),                               # L / R with one member: no change
              (220, "down"), (230, "down"), (240, "confirm"), (260, "confirm"), (280, "start"),  # Equipment: Optimum, nothing better
              (295, "shot s4_small_equip"), (300, "cancel"),
              (320, "down"), (330, "down"), (340, "confirm"), (360, "confirm"), (375, "confirm"),  # Row: one member -> back row
              (390, "shot s4_small_row"), (400, "cancel"), (420, "cancel"), (440, "cancel")]
MP_KEYS = MAGIC_KEYS
# Milestone 168 (STEP 4's second part: THE LIST's OPEN rows)
EVENT_KEYS = [(40, "menu"), (74, "confirm"), (100, "confirm"), (400, "shot s4_event_tent")]  # Tent (item 435: event 0) on the world map
TP_KEYS = [(40, "menu"), (149, "down"),  # (M183, T100: one Down from Item)
           (164, "confirm"), (184, "confirm"), (194, "confirm"),                     # Magic, Sol, White Magic
           (210, "down"), (220, "down"), (230, "down"), (240, "right"), (250, "right"), (260, "shot s4_teleport_list"),  # row 12: Teleport
           (270, "confirm"), (400, "shot s4_teleport_out")]                          # cast: the menu closes, the party is outside
TP_NOMP_KEYS = TP_KEYS[:-3] + [(260, "shot s4_tp_nomp_list"), (270, "confirm"), (300, "shot s4_tp_nomp_refused"), (320, "cancel"),
                               (340, "cancel"), (360, "cancel"), (380, "cancel")]
DIALOG_KEYS = [(40, "menu"), (74, "confirm"), (100, "start"), (120, "confirm"), (150, "down"), (160, "shot s4_dialog_no"),  # Discard: Potion
               (170, "confirm"), (190, "start"), (200, "cancel"),                                        # the dialog's No
               (220, "down"), (230, "down"), (240, "confirm"), (260, "confirm"),                         # Equipment, Sol
               (280, "x"), (290, "shot s4_dialog_full"), (300, "confirm"),                               # Remove all: the bag is full
               (320, "confirm"), (340, "up"), (350, "confirm"), (370, "confirm"),                        # R.Hand -> Remove: full
               (390, "cancel"), (410, "cancel"), (430, "cancel"), (450, "cancel")]
ALL_KEYS = MAGIC_KEYS[:7] + [(224, "shot s4_all_one"), (229, "left"), (239, "shot s4_all_all"), (249, "confirm"),  # Cure: one -> all
                              (280, "cancel"), (300, "cancel"), (320, "cancel"), (340, "cancel")]
EMPTY_KEYS = [(40, "menu"), (74, "confirm"), (100, "confirm"), (110, "shot s4_empty"), (120, "confirm"),  # the empty bag: Confirm
              (140, "start"), (150, "confirm"), (160, "start"), (170, "select"), (180, "cancel"), (200, "cancel"), (220, "cancel")]
SORT_KEYS = [(40, "menu"), (74, "up"), (94, "confirm"), (120, "confirm"), (140, "confirm"),             # Ability, Sol, slot 1's list
             (170, "menu"), (180, "shot s4_sort_ability"), (190, "menu"), (200, "menu"),              # Y: three orders, back to the first
             (210, "cancel"), (230, "cancel"),
             (250, "up"), (260, "confirm"), (275, "select"), (285, "shot s4_change"), (290, "select"), (300, "cancel"),  # Job: Change twice
             (320, "down"), (330, "down"), (340, "down"), (350, "down"), (360, "confirm"), (370, "down"), (380, "confirm"),  # Equipment, Diana
             (400, "confirm"), (420, "menu"), (425, "shot s4_sort_equip"), (430, "menu"), (440, "menu"),  # R.Hand's list: Y three times
             (450, "cancel"), (470, "cancel"), (490, "cancel"), (510, "cancel")]
SHOP_KEYS = [(40, "confirm"), (60, "right"), (70, "right"), (80, "shot s4_shop_qty"), (90, "confirm"),  # 3 Potions bought
             (120, "r"), (140, "shot s4_shop_sell"), (150, "confirm"), (170, "confirm"), (210, "l"), (230, "cancel")]  # Broadsword sold
MEMORY_KEYS = [(40, "menu"), (74, "confirm"), (94, "confirm"), (109, "right"), (119, "right"), (159, "up"), (179, "shot s4_memory"),
               (184, "confirm"), (204, "confirm"), (244, "cancel"), (264, "cancel")]  # Small Memory x2 into the first stat, the dialog's yes
# T120 (5) (c) / (7) (Milestone 187): A PARTY OF 8 -- every command on members 6-8 by the pad, each visit = the original's. The member
# pickers wrap (Up from the first member = the eighth, the list scrolled); L / R walk all 8 both ways.
P8 = "--party 0,1,2,3,4,5,6,7"
P8_ITEM_KEYS = [(40, "menu"), (74, "confirm"),                               # the top page's Item
                (100, "confirm"), (110, "up"), (120, "confirm"), (140, "cancel"),  # Potion -> Glaive (Up from Sol: the eighth)
                (150, "confirm"), (160, "up"), (166, "up"), (172, "up"), (180, "confirm"), (195, "shot s4p8_item_alba"), (200, "cancel"),  # Potion -> Alba
                (220, "right"), (230, "confirm"), (250, "confirm"), (270, "cancel"),  # Megalixir -> the party (all 8)
                (290, "cancel"), (310, "cancel"), (330, "cancel")]
P8_MAGIC_KEYS = [(40, "menu"), (149, "down"), (164, "confirm"),           # Magic
                 (174, "up"), (180, "up"), (190, "confirm"),               # Diana (place 6: Up twice from Sol)
                 (204, "confirm"), (214, "confirm"),                       # White Magic, Cure
                 (224, "up"), (229, "confirm"), (240, "shot s4p8_magic"),  # on Glaive (Up from the first target)
                 (254, "up"), (264, "confirm"),                            # on Diana herself (full HP: refused, as the original)
                 (284, "cancel"), (294, "cancel"), (310, "cancel"), (330, "cancel"), (350, "cancel")]
P8_EQUIP_KEYS = [(40, "menu"), (74, "down"), (84, "down"), (94, "confirm"), (104, "up"), (120, "confirm"),  # Equipment, Glaive
                 (150, "confirm"), (165, "down"), (185, "confirm"), (200, "shot s4p8_equip_glaive"),  # Broadsword
                 (220, "l"), (240, "start"), (255, "shot s4p8_equip_diana"),   # L -> Diana (backwards), Optimum
                 (270, "r"), (285, "r"), (300, "start"),                       # R -> Glaive -> Sol (the wrap), Optimum
                 (320, "l"), (335, "shot s4p8_equip_back"),                    # L -> Glaive again
                 (350, "cancel"), (370, "cancel"), (390, "cancel")]
P8_FORM_KEYS = [(40, "menu"), (74, "down"), (80, "down"), (86, "down"), (92, "down"), (120, "confirm"),  # Row: the two-column page
                (150, "confirm"), (165, "right"), (175, "down"), (185, "down"), (195, "confirm"),  # Sol <-> Glaive (place 7)
                (215, "left"), (225, "up"), (235, "up"), (245, "confirm"), (255, "confirm"),  # Glaive (place 0) to the back row
                (270, "down"), (280, "confirm"), (290, "right"), (300, "confirm"),           # Aigis (1) <-> Diana (6)
                (315, "shot s4p8_form"), (330, "cancel"), (350, "cancel"), (370, "cancel")]
# (T103, Milestone 181: the Item page's commands first)
ITEM_KEYS = t103(ITEM_KEYS, 100, (500,))
P8_ITEM_KEYS = t103(P8_ITEM_KEYS, 100, (290,))
SMALL_KEYS = t103(SMALL_KEYS, 100, (200,))
EVENT_KEYS = t103(EVENT_KEYS, 100)
DIALOG_KEYS = t103(DIALOG_KEYS, 100, (200,))
EMPTY_KEYS = t103(EMPTY_KEYS, 100, (180,))
MEMORY_KEYS = t103(MEMORY_KEYS, 94, (244,))
SORT_ARGS = "%s --jobs 5,6,8 --job 0:5:20:20 --job 0:8:20:20 --job 0:6:20:20 --item 21 --item 22 --item 20:3 --item 23 --item 1" % PARTY

ITEM_ARGS = "%s --hp 0:20 --hp 6:10 --item 420:3 --item 504:2 --item 437:1 --item 21 --item 22" % PARTY
# name, env, args, keys, the ops it must reach (regular expressions over "menuop:" lines, without the Q op), last frame
CASES = [
    ("s4_item", "", ITEM_ARGS, ITEM_KEYS,
     [r"U420:0:0:\d+", r"U504:\d+:1:\d+", r"M1:4", r"D504", r"O\d"], 620),
    ("s4_equip", "", "%s --item 21 --item 22" % PARTY, EQUIP_KEYS, [r"E21:0:0", r"R0:0", r"E22:0:0", r"S0", r"K0", r"S6"], 480),
    ("s4_form", "", PARTY, FORM_KEYS, [r"X1:0", r"W0:1", r"W7:1"], 380),
    ("s4_magic", "", "%s --row 6:1 --magic 1,2,3 --hp 0:5" % PARTY, MAGIC_KEYS, [r"G1:0:0:1"], 400),
    ("s4_small", "", "--party 0 --item 420:99 --hp 0:20", SMALL_KEYS, [r"U420:0:0:\d+", r"u420:0:0:\d+", r"W0:1"], 530),
    ("s4_mp", "", "%s --row 6:1 --magic 1,2,3 --hp 0:5 --member-word 6:0x11c:1" % PARTY, MP_KEYS,
     [r"log:menu: Magic list: member 6 commands \[ 6 \] .* \[ 1:0 2:0 3:0 \]", r"log:menu: close"], 400),
    ("s4_event", "", "%s --hp 0:20 --item 435 --item 436" % PARTY, EVENT_KEYS, [r"V435", r"log:event: item event 0",
     r"log:event: MEMBER_HP_CONTROL member 0: HP 71 .*"], 1000),
    ("s4_teleport", "FFD_DUNGEON_RETURN=1:67:68:0", "--map 600 --party 0 --jobs 5 --job 0:5:10 --magic 12", TP_KEYS,
     [r"F12:0", r"log:field: map 1 \(155x142.*start \(67,68\).*"], 800),
    # (T119 (4), Milestone 196: Teleport without MP -- Sol's MP 0: the cast refused, no map change; the records = the original's)
    ("s4_tp_nomp", "FFD_DUNGEON_RETURN=1:67:68:0", "--map 600 --party 0 --jobs 5 --job 0:5:10 --magic 12 --member-word 0:0x11c:0", TP_NOMP_KEYS,
     [r"log:menu: Magic list: member 0 .*\[ (0:0 ){11}12:0 \]", r"!F12:.*", r"!log:field: map 1 .*"], 500),
    ("s4_dialogs", "", "%s --item 420:3 --item 20:99" % PARTY, DIALOG_KEYS,
     [r"log:menu: dialog -> no", r"!D\d+", r"K0", r"r0:0", r"log:menu: dialog 50: .*"], 550),
    ("s4_all", "", "%s --row 6:1 --magic 1,2,3 --hp 0:5 --hp 1:30" % PARTY, ALL_KEYS, [r"G1:0:1:1"], 420),
    ("s4_empty", "", "--party 0", EMPTY_KEYS, [r"O0", r"!U.*", r"!D.*"], 330),
    ("s4_sorts", "", SORT_ARGS, SORT_KEYS, [r"Y0:1:0", r"Y1:2:0", r"Y2:0:0", r"Z0:6:1", r"Z0:6:2", r"Z0:6:0",
     r"log:menu: page 0 Change: the models' look 0 -> 1", r"log:menu: page 0 Change: the models' look 1 -> 0"], 600),
    ("s4_shop", "", "--map 507 --start-event 2 --gil 500 --item 21", SHOP_KEYS, [r"B\d+:3", r"N21:1"], 260),
    ("s4_memory", "", "--item 437:3", MEMORY_KEYS, [r"J\d+:2:\d+:\d+:\d+:\d+:\d+",
     r"log:menu: the party's stats are now 16 10 10 10 10"], 330),
    ("s4_kb_item", "", ITEM_ARGS, ITEM_KEYS, [r"U420:0:0:\d+", r"U504:\d+:1:\d+", r"M1:4", r"D504", r"O\d"], 620),
    ("s4_kb_equip", "", "%s --item 21 --item 22" % PARTY, EQUIP_KEYS, [r"E21:0:0", r"R0:0", r"E22:0:0", r"S0", r"K0", r"S6"], 480),
    ("s4_kb_form", "", PARTY, FORM_KEYS, [r"X1:0", r"W0:1", r"W7:1"], 380),
    ("s4p8_item", "", "%s --hp 5:10 --hp 7:5 --item 420:3 --item 504:2" % P8, P8_ITEM_KEYS,
     [r"U420:7:0:\d+", r"U420:5:0:\d+", r"U504:\d+:1:\d+"], 420),
    ("s4p8_magic", "", "%s --row 6:1 --magic 1,2,3 --hp 7:5" % P8, P8_MAGIC_KEYS, [r"G1:7:0:6", r"g1:6:0:6"], 400),
    ("s4p8_equip", "", "%s --item 21 --item 22" % P8, P8_EQUIP_KEYS, [r"E21:0:7", r"S6", r"S0"], 430),
    ("s4p8_form", "", P8, P8_FORM_KEYS, [r"X(0:7|7:0)", r"W7:1", r"X(1:6|6:1)"], 420),
    ("s4_canary_key", "FFD_KEY_CANARY=confirm", ITEM_ARGS, ITEM_KEYS, [r"U420:0:0:\d+", r"U504:\d+:1:\d+", r"M1:4", r"D504", r"O\d"], 620),
    ("s4_canary_fn", "FFD_MENU_FN_CANARY=sort", ITEM_ARGS, ITEM_KEYS, [r"U420:0:0:\d+", r"U504:\d+:1:\d+", r"M1:4", r"D504", r"O\d"], 620),
    ("s4_canary_ev", "FFD_MENU_FN_CANARY=event", "%s --hp 0:20 --item 435 --item 436" % PARTY, EVENT_KEYS, [r"V435", r"log:event: item event 0",
     r"log:event: MEMBER_HP_CONTROL member 0: HP 71 .*"], 1000),
]
CANARIES = ("s4_canary_key", "s4_canary_fn", "s4_canary_ev")


def write(out):
    for name, env, args, ks, _, last in CASES:
        kb = name.startswith("s4_kb_")  # (the keyboard's keys: FFD_VPAD's "key" lines -- SDL's key events --, the replay only shoots and quits)
        lines = keys(ks, kb)
        with open(os.path.join(out, name + ".txt"), "w") as f:
            f.write("\n".join([l for l in lines if " key " not in l]) + "\n%d quit\n" % last)
        if kb:
            with open(os.path.join(out, name + ".keys"), "w") as f:
                f.write("\n".join(l for l in lines if " key " in l) + "\n")
            env = ("FFD_VPAD=%s %s" % (os.path.abspath(os.path.join(out, name + ".keys")), env)).strip()
        print("%s|FFD_MENU_OPS=1%s|%s" % (name, " " + env if env else "", args))


MOVE = re.compile(r"^menu: item moved from place (\d+) to (\d+)$")


def visits(lines):
    out, at = [], None
    for i, l in enumerate(lines):
        if l.startswith("menu: open"):
            at = i
        elif (l.startswith("menu: close") or l.startswith("shop: close")) and at is not None:
            out.append((at, i))
            at = None
    return out


def ops_of(lines, a, b):
    ops = []
    for i in range(a, b + 1):
        l = lines[i]
        if l.startswith("menuop: "):
            ops.append(l[len("menuop: "):].strip())
            continue
        m = MOVE.match(l)
        if m:
            ops.append("M%s:%s" % (m[1], m[2]))
    return ops


def rand_after(trace, k):
    """The port's random() state after visit k: the R line just before hand-over group k + 1 (game/field_scene.cpp, FFD_MENU_OPS)."""
    lines = open(trace, errors="replace").read().splitlines()
    starts = [i for i, l in enumerate(lines) if l.startswith("D 0x21424")]
    if k + 1 >= len(starts) or not lines[starts[k + 1] - 1].startswith("R "):
        return None
    return "P" + ":".join(lines[starts[k + 1] - 1].split()[1:])


def expect(trace, k, ops, seen=(), tees=()):
    """tees (Milestone 217, tools/t154_jobs.py): the Ability page's confirms the original must refuse (IsAbilitySetCheck), and no other."""
    env = dict(os.environ, PYTHONPATH=os.pathsep.join([os.path.join(ROOT, "build/pylib"), os.path.join(HERE, "parity")]))
    env.pop("LD_PRELOAD", None)
    p = rand_after(trace, k)
    if p is None:
        return "no random() state after the visit in the trace"
    if not any(o.startswith("Q") for o in ops):
        return "no random() state at the visit's start (no Q op)"
    ops = ops + [p]
    r = subprocess.run([sys.executable, os.path.join(HERE, "parity/ability_expect.py"), SO, OBB, trace, str(k), ",".join(ops) or "-",
                        str(k + 1)], capture_output=True, text=True, env=env, timeout=600)
    lines = [l[len("ability_expect: "):] for l in r.stdout.splitlines() if l.startswith("ability_expect: ")]
    if r.returncode or not lines:
        return "ability_expect: %s" % ((r.stdout.strip().splitlines() or r.stderr.strip().splitlines() or ["?"])[-1])
    refused = [l for l in lines if l.startswith("refused ")]
    tail = next((l for l in lines if l.startswith("after: ")), "after: none")
    want_refused = sorted([o for o in ops if o[:1].islower()] + list(tees))
    if sorted(l[8:] for l in refused) != want_refused:
        return "refused: original %s / port %s" % (", ".join(l[8:] for l in refused) or "none", ", ".join(want_refused) or "none")
    # (Milestone 168: a sort's list -- Y / Z ops -- as the original made it must be a list the port's page logged in the visit)
    for l in lines:
        if l.startswith("menu: ") and l not in seen:
            return "the original's list is not the port's: %s" % l
    rs = next((l for l in lines if l.startswith("rng: ")), "rng: none")
    if rs != "rng: equal":
        return "random() after the visit: " + rs[5:]
    return None if tail.startswith("after: equal") else tail


def emu_ok(out, name):
    p = os.path.join(out, "emu_fieldtick_%s.log" % name)
    t = open(p).read() if os.path.exists(p) else ""
    ok = bool(re.search(r"^emu_fieldtick: [1-9]\d* ticks, \d+ map loads, 0 state mismatches, 0 count mismatches, 0 record mismatches$", t, re.M))
    return ok, (t.strip().splitlines() or ["no log"])[-1]


def check_case(out, name, want, lines):
    fails = []
    vs = visits(lines)
    if not vs:
        return ["no menu visit"], ""
    allops, done = [], 0
    for k, (a, b) in enumerate(vs):
        ops = ops_of(lines, a, b)
        allops += [o for o in ops if not o.startswith("Q")]
        bad = expect(os.path.join(out, name + ".ft"), k, ops, set(lines[a:b + 1]))
        if bad:
            fails.append("visit %d (%s): %s" % (k + 1, ",".join(o for o in ops if not o.startswith("Q")) or "no ops", bad))
        else:
            done += 1
    for w in want:
        if w.startswith("!log:"):  # (a log line the case must NOT show: Teleport's map change without MP, T119 (4))
            if any(re.fullmatch(w[5:], l) for l in lines):
                fails.append("log line %s shown" % w[5:])
        elif w.startswith("log:"):  # (a log line the case must show: a refusal the page makes before any action)
            if not any(re.fullmatch(w[4:], l) for l in lines):
                fails.append("no log line %s" % w[4:])
        elif w.startswith("!"):  # (an op the pad must NOT have done: the dialog's No, the empty bag's Confirm; Milestone 168)
            if any(re.fullmatch(w[1:], o) for o in allops):
                fails.append("the pad did %s" % w[1:])
        elif not any(re.fullmatch(w, o) for o in allops):
            fails.append("the pad never reached %s" % w)
    ok, last = emu_ok(out, name)
    if not ok:
        fails.append("emu_fieldtick: " + last)
    if any("runtime error" in l or "ERROR: AddressSanitizer" in l for l in lines):
        fails.append("a sanitizer error")
    return fails, "%d visit(s), %d ops [%s] = the original's after every visit; emu_fieldtick %s" % (
        len(vs), len(allops), " ".join(allops), last.split(": ", 1)[-1])


def check(out, only=None, canary=False, log_of=None):
    """log_of (T119 (4)'s canary, Milestone 196): the named cases' rules over another case's log -- they must fail (s4_tp_nomp's over
    s4_teleport's: the cast with MP)."""
    fails = 0
    for name, _, _, _, want, _ in CASES:
        if (name in CANARIES) != (canary and not log_of) or (only and name not in only):
            continue
        try:
            lines = open(os.path.join(out, (log_of or name) + ".log"), errors="replace").read().splitlines()
        except OSError as e:
            print("FAIL %s: %s" % (name, e))
            fails += 1
            continue
        f, what = check_case(out, name, want, lines)
        if canary:
            print("ok   %s caught: %s" % (name, "; ".join(f)[:300]) if f else "FAIL %s not caught" % name)
            fails += 0 if f else 1
        elif f:
            fails += 1
            print("FAIL %s: %s" % (name, "; ".join(f)[:600]))
        else:
            print("ok   %s: %s" % (name, what))
    return 1 if fails else 0


def main():
    a = sys.argv[1:]

    def opt(k, d=None):
        return a[a.index(k) + 1] if k in a else d
    if "--write" in a:
        write(opt("--write"))
        return 0
    if "--check" in a:
        return check(opt("--check"), opt("--only", "").split(",") if opt("--only") else None, "--canary" in a or "--log-of" in a, opt("--log-of"))
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main())
