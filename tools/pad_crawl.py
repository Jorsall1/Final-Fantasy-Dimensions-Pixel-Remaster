#!/usr/bin/env python3
"""pad_crawl.py -- Milestone 184, PHASE2.md C3 THE PAD CRAWLER: every key on every page, like a player with a pad.

Each route reaches a page with the pad's keys only (a replay), then THE PROBE runs there: Down x13, Up x13, Right x3, Left x3 (taps),
Down held 3 s, Up held 3 s, and Cancel x6 to leave. The game runs with FFD_CRAWL_LOG=1 (game/pad_crawl.h: each key acting on a tick,
each sound reserved, each drawn frame's page / windows / hands / texts). The rules, per key that acts on a tick T:

  silent      a direction moved the hand (or a hand appeared / went to another place) on the same page: no cursor sound (SE 1) on T
  double      two or more SE 1 on one tick
  noise       a direction moved nothing (hand, texts, page the same) but SE 1 played
  gone        the page had a hand before the key and none is drawn in the 8 ticks after it (the page stays)
  quiet_page  Confirm / Cancel changed the page and no sound played on T..T+2 (the original's touch UI plays SE 1 on every pick / close)
  quiet_pick  Confirm on the same page (a battle list, a sub list) moved the hand elsewhere and no sound played on T..T+2
  stuck       the route's last Cancel left the page open (every page can be left with Cancel)
  textroom    a text over its window's room in any frame (FFD_TEXTROOM_LOG, game/text_room: T105's clipped and scrolled rows too)
 Milestone 188, the user's three new rules (PHASE2.md C3 (a)-(c)); the probe starts with Up x2, Down x2 (past both ends of a list):
  nowrap      Up / Down did nothing (hand, texts, page the same, no sound) on a page where that key had moved the hand along the column
              before: the list stops at its end instead of going round (rule (a) "wrap")
  margin_up   an Up that scrolled the list (the hand kept its place, the texts changed) left the hand on the list's top row: the row
              above it is out of view (THE SCROLL RULE: the list scrolls one row early on the way up)
  margin_down a Down that scrolled the list left the hand above the list's bottom row (no margin on the way down)
  wrong_se    a key act's sound is not the one the original plays there: a hand move = SE 1 (SE 3 only for a refused move that moved
              nothing), a Confirm / Cancel that changed the page never SE 3 (rule (b), T102's table)
  gone        (everywhere) a frame of a choosing page without its hand between two frames with it (rule (c)), besides after a direction

The original's touch UI decides every sound (MenuClass / BattleClass: SE 1 for a pick, a list step and a close, SE 3 for a refusal);
the pad layer's moves take SE 1 (PHASE2.md T74 / T102 (b)). A route can list findings that are the original's (its "allow").

  pad_crawl.py list <dir> [--fast]          write <dir>/<route>.txt, print "<route>|<env>|<args>" lines (--fast: every 10th route + the directed)
  pad_crawl.py check <dir> [route...]       check the logs (<dir>/<route>.log); print the findings and the table; exit 1 on a finding
  pad_crawl.py run <dir> [--fast] [--jobs N] [--ffd PATH] [--only a,b] [--shard i/n]   list + run + check
  pad_crawl.py run <dir> --canaries [--jobs N] [--shard i/n]  every canary of CANARIES on its routes: each must fire its rule
"""
import os
import re
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, os.path.join(HERE, 'parity'))

FIELD = '--scene field --mute --no-encounters --party 0,6,1,7'
GAP = 30       # frames between the route's keys
TAP = 10       # frames between the probe's taps (5 ticks: no repeat)
DIRS = ('up', 'down', 'left', 'right')

# The routes: (name, env, args, route keys, wait frames before the first key, allowed findings, directed)
ROUTES = []


def route(name, args, keys, wait=40, env='', allow=(), directed=False):
    ROUTES.append(dict(name=name, args=args, keys=list(keys), wait=wait, env=env, allow=set(allow), directed=directed))


# The field menu, generically: the top page's place i (Down x i from Item, the first), then Confirm x depth -- every page and its
# sub pages the pad reaches by picking the first entry; Left = the button row (Change / Back).
for i in range(9):
    for depth in range(4):
        keys = ['menu'] + ['down'] * i + ['confirm'] * depth
        route('menu_%d_%d' % (i, depth), FIELD, keys, directed=(depth == 1))
route('menu_buttons', FIELD, ['menu', 'left'], directed=True)
route('menu_up', FIELD, ['menu', 'up'], directed=True)                   # (the place above Item: the member list)
route('menu_up_pick', FIELD, ['menu', 'up', 'confirm'])
# deeper lists: the second entry's page (the member picker's next member)
for i in range(1, 6):
    route('menu_%d_member2' % i, FIELD, ['menu'] + ['down'] * i + ['confirm', 'down', 'confirm'])
# the playtester's save (six members at LV 99, long names, a full bag)
SAVE = '--scene game --mute'
LOAD = [('start', 420), ('confirm', 480), ('left', 530), ('confirm', 560), ('confirm', 820)]
for i in range(9):
    route('save_menu_%d' % i, SAVE, ['menu'] + ['down'] * i + ['confirm', 'confirm'], wait=1020, env='SAVE', directed=(i in (0, 3)))
# T105's longest names (the item table's longest real names with a two-digit count): the Item page's list and the Equipment list
LONG = FIELD + ' --item 385:99 --item 143:99 --item 339:99 --item 484:99 --item 476:99 --item 396:99'
route('long_items', LONG, ['menu', 'confirm'], directed=True)
route('long_equip', LONG, ['menu', 'down', 'down', 'confirm', 'confirm', 'confirm'], directed=True)
# the battle: the command list, each command's list, the targets
BATTLE = '--scene field --mute --battle 1 --party 0,6,1,7'
route('battle_cmd', BATTLE, [], wait=260, directed=True)
for j in range(6):
    route('battle_cmd_%d' % j, BATTLE, ['down'] * j + ['confirm'], wait=260)
    route('battle_cmd_%d_r' % j, BATTLE, ['right'] + ['down'] * j + ['confirm'], wait=260)
route('battle_target', BATTLE, ['confirm'], wait=260, directed=True)
route('battle_magic_target', BATTLE, ['down', 'confirm', 'confirm'], wait=260)
# the shop, the world map page, the title
route('shop', '--scene field --mute --no-encounters --map 507 --start-event 2 --gil 500 --item 21', [], wait=60, directed=True)
route('shop_qty', '--scene field --mute --no-encounters --map 507 --start-event 2 --gil 500 --item 21', ['confirm'], wait=60)
# (T105, M185: the weapon shop of map 503 -- its descriptions need more than the help box's lines: they scroll)
route('shop_weapons', '--scene field --mute --no-encounters --map 503 --start-event 2 --gil 5000', [], wait=60, directed=True)
route('shop_armour', '--scene field --mute --no-encounters --map 503 --start-event 3 --gil 5000', [], wait=60)
route('shop_sell', '--scene field --mute --no-encounters --map 507 --start-event 2 --gil 500 --item 21', ['r'], wait=60)
WMAP = '--scene field --mute --chapter 11 --map 1 --flag 0:50=1 --item 418 --no-encounters'
route('worldmap', WMAP, ['select'], wait=90, directed=True)
route('worldmap_town', WMAP, ['select', 'r'], wait=90)
route('worldmap_dungeon', WMAP, ['select', 'r', 'r'], wait=90)
route('title', '--scene game --mute', ['start'], wait=420, directed=True)
route('title_help', '--scene game --mute', ['start', 'up', 'confirm'], wait=420, directed=True)
route('title_settings', '--scene game --mute', ['start', 'up', 'up', 'confirm'], wait=420)

# G2's rest (Milestone 185): the event-opened pages and the second playtest save.
# the name entry (the opening's own keys up to its NAME_INPUT: block opening's replay), the inn's Yes / No, a script's save (the slots),
# the help pages (the title's Help topic, the field's help event), the title's Load list, the second playtester's save (T70's)
route('name_entry', '--scene game --mute', [], wait=6100, env='OPENING', directed=True)
route('inn_choice', '--scene field --mute --no-encounters --map 505 --start-event 9', [], wait=60, directed=True)
route('save_slots', '--scene field --mute --no-encounters --chapter 2 --map 1201 --start-event 0', ['confirm'] * 6, wait=60, directed=True)
route('help_event', '--scene field --mute --no-encounters --map 301 --start-event 1', ['confirm'], wait=150, directed=True)
route('title_help_topic', '--scene game --mute', ['start', 'up', 'confirm', 'confirm'], wait=420, directed=True)
route('title_load', '--scene game --mute', ['start', 'confirm'], wait=420, env='SAVEFILE', directed=True)  # (the save, no load)
for i in range(9):
    route('save2_menu_%d' % i, SAVE, ['menu'] + ['down'] * i + ['confirm', 'confirm'], wait=1020, env='SAVE2', directed=(i in (1, 5)))
route('save2_formation', SAVE, ['menu', 'up', 'confirm', 'down', 'confirm'], wait=1020, env='SAVE2', directed=True)

# Milestone 188 -- T120 (6) THE BIG STATE: "everything at its limit" (tools/fixtures/max_state.txt: 8 members, every item at 99, every
# spell and job, the gil cap) on every top-page command and its first list, the member list's ends, Change, the bench page, the sell list,
# the battle's Item / Magic lists; both playtest saves (8 members, LV 99) on the member list and the bench page.
MAX = FIELD.replace('--party 0,6,1,7', '') + ' ' + ' '.join(
    l.strip() for l in open(os.path.join(ROOT, 'tools/fixtures/max_state.txt')) if not l.startswith('#'))
for i in range(9):
    for depth in (1, 2):
        route('max_menu_%d_%d' % (i, depth), MAX, ['menu'] + ['down'] * i + ['confirm'] * depth, directed=(depth == 1 and i in (0, 1, 3, 7)))
# (the top page opens on Item: Down x i = Item, Magic, Equipment, Status, Row, Config, Quick Save, Save, Job, Ability -- the lists one
#  Confirm deeper: the Magic list, the Job list, the Ability list on the LV 99 saves; the Ability page on the new game)
for i in (9,):
    for depth in (1, 2, 3):
        route('menu_%d_%d' % (i, depth), FIELD, ['menu'] + ['down'] * i + ['confirm'] * depth, directed=(depth == 2))
        route('max_menu_%d_%d' % (i, depth), MAX, ['menu'] + ['down'] * i + ['confirm'] * depth)
for i in (1, 8, 9):
    route('save_deep_%d' % i, SAVE, ['menu'] + ['down'] * i + ['confirm'] * 3, wait=1020, env='SAVE', directed=True)
    route('save2_deep_%d' % i, SAVE, ['menu'] + ['down'] * i + ['confirm'] * 3, wait=1020, env='SAVE2')
    route('save_deep_%d_down' % i, SAVE, ['menu'] + ['down'] * i + ['confirm', 'confirm', 'down', 'confirm'], wait=1020, env='SAVE')
route('max_members', MAX, ['menu', 'up'], directed=True)                    # the member list of 8 (scrolls, wraps)
route('max_member8', MAX, ['menu', 'up', 'up', 'confirm'], directed=True)   # the last member's page (Up from the first wraps to 8)
route('max_change8', MAX, ['menu', 'up', 'up', 'select'], directed=True)    # Change on member 8 (Select, the top page's pick 10)
route('max_row', MAX, ['menu'] + ['down'] * 4 + ['confirm'], directed=True)  # Row with 8 members: the two-column page (T120; M189: was Down x7 = Save)
route('max_sell', MAX.replace('--no-encounters', '--no-encounters --map 507 --start-event 2'), ['r'], wait=60, directed=True)
route('max_battle_item', BATTLE.replace('--party 0,6,1,7', '') + ' ' + MAX.split('--no-encounters', 1)[1], ['down', 'down', 'confirm'],
      wait=260, directed=True)
route('max_battle_magic', BATTLE.replace('--party 0,6,1,7', '') + ' ' + MAX.split('--no-encounters', 1)[1], ['down', 'confirm'], wait=260)
route('save_members', SAVE, ['menu', 'up'], wait=1020, env='SAVE', directed=True)
route('save2_members', SAVE, ['menu', 'up', 'up'], wait=1020, env='SAVE2', directed=True)
route('save_change8', SAVE, ['menu', 'up', 'up', 'select'], wait=1020, env='SAVE')
# T119's ALSO / G3: every screen an EVENT opens, by the pad: each shop kind (items 507:2, weapons 503:2, armour 503:3 above; the magic
# shop 2304:1 -- SHOP's kind byte 1), PARTY_EDIT with a bench (11:500 event 31, the deck's hero), the end-of-scenario save (GAME_CLEAR,
# 3:1402 event 0), a long multi-choice question (DIVERGE, 11:510 event 5: 26 rows) and YES_NO (inn_choice above)
route('shop_magic', '--scene field --mute --no-encounters --map 2304 --start-event 1 --gil 50000', [], wait=60, directed=True)
route('party_edit_bench', '--scene field --mute --chapter 11 --map 500 --party 0,1,2,3,4,5,6,7 --flag 1:55=1 --start-event 31',
      ['confirm', 'confirm', 'confirm'], wait=60, directed=True)
route('game_clear_save', '--scene field --mute --no-encounters --chapter 3 --map 1402 --start-event 0', ['confirm'] * 8, wait=60,
      directed=True)
route('diverge_long', '--scene field --mute --no-encounters --chapter 11 --map 510 --start-event 5', [], wait=60, directed=True)
# T119 (5) EVERY WAY INTO THE PARTY PAGE (the search, M188: common event 265's PARTY_EDIT is the debug event -- it needs flag0[3] and one of
# flag0[20..25], which no script sets: ~/ffd-notes/TRIGGERS.md; so the ways in are the menu's Row in every chapter and the airship deck's
# heroes, 11:500 / 503 (events 23-31, 33) and 11:402 event 13): the final chapter's Row with 8 (12:1 The Void), the deck 503 and 402
F12 = '--scene field --mute --no-encounters --chapter 12 --map 1 --party 0,1,2,3,4,5,6,7'
route('final_row', F12, ['menu'] + ['down'] * 6 + ['confirm'], directed=True)
route('final_members', F12, ['menu', 'up'], directed=True)
route('deck503_bench', '--scene field --mute --chapter 11 --map 503 --party 0,1,2,3,4,5,6,7 --flag 1:55=1 --start-event 30',
      ['confirm', 'confirm', 'confirm'], wait=60, directed=True)
route('deck402_bench', '--scene field --mute --chapter 11 --map 402 --party 0,1,2,3,4,5,6,7 --flag 1:55=1 --start-event 13',
      ['confirm', 'confirm', 'confirm'], wait=60)

# The canaries (each must produce findings): env, the routes it runs on, the rule that must fire
CANARIES = [
    ('FFD_T102_CANARY=ui', ['menu_5_1', 'title'], 'silent'),           # the old res/raw sounds: no SE on the pad's moves
    ('FFD_T102_CANARY=double', ['menu_0_0'], 'double'),               # every pad sound played twice
    ('FFD_T74_CANARY=1', ['menu_1_1'], 'silent'),                     # the member pick silent again
    ('FFD_T114_CANARY=1', ['battle_cmd_0'], 'quiet_pick'),            # the battle's pick silent again
    ('FFD_C3_CANARY=magiccmd', ['save_menu_1'], 'gone'),              # the Magic page's commands: the first three only
    ('FFD_T105_CANARY=rows', ['long_items', 'long_equip'], 'textroom'),  # T105: a long name in a list row drawn whole
    # Milestone 188, the three new rules
    ('FFD_C3_CANARY=nowrap', ['max_menu_0_2', 'save_deep_1'], 'nowrap'),          # (a) the lists stop at their ends again
    ('FFD_C3_CANARY=upmargin', ['shop_weapons', 'save_deep_9'], 'margin_up'),     # (a) the scroll rule: no margin going up
    ('FFD_C3_CANARY=downmargin', ['max_members', 'max_battle_item', 'save_deep_8'], 'margin_down'),  # (a) a margin going down too
    ('FFD_C3_CANARY=wrongse', ['menu_0_1'], 'wrong_se'),                          # (b) the cursor's sound swapped (SE 2)
    ('FFD_C3_CANARY=hidewrap', ['max_menu_0_2', 'save_deep_1'], 'gone'),          # (c) the hand hidden for a frame after a wrap
    ('FFD_C3_CANARY=descender', ['diverge_long'], 'textroom'),                    # the long choice's descender row on its frame again
    # Milestone 190, C2 THE LAYOUT RULES (game/text_room's rectangle log: hands, icons, windows, rows) -- their finds as "textroom"
    ('FFD_C2_CANARY=handover', ['menu_0_1'], 'textroom'),       # every hand 4 i-mode px right: over its row's text
    ('FFD_C2_CANARY=empty', ['menu_0_1'], 'textroom'),          # an empty window on every menu frame
    ('FFD_C2_CANARY=winover', ['menu_0_1'], 'textroom'),        # a page's second window over its first
    ('FFD_C2_CANARY=rows', ['menu_0_1'], 'textroom'),           # a list's last row 1 px down
    ('FFD_C2_CANARY=title', ['menu_9_2'], 'textroom'),          # the Ability page's title on its row again: the hand touches it
    ('FFD_C2_CANARY=worldmap', ['worldmap'], 'textroom'),       # the world map's list window into the Back button again
    ('FFD_C2_CANARY=bathelp', ['battle_cmd_2'], 'textroom'),    # the battle bar's help line at the hand's column again
    ('FFD_T129_CANARY=empty', ['menu_1_1'], 'textroom'),        # T129 (M192; was T97 (a)'s =box): the place box without its texts
    ('FFD_T97_CANARY=status', ['save_menu_3'], 'textroom'),     # T97 (a): the Status page's empty Equip OK box
]

# Findings that are the original's, by (rule, page):
ALLOW = {
    # Quick Save's "saved" message (SuspendFunc, page 9 sub 2): an OK-only dialog; GameClass::DialogExec 0x3d9ba8 closes it on the
    # confirm key or a touch only (the Back key is read for Yes / No dialogs alone), then the game goes to the title.
    ('stuck', '9.2 dialog menu'),
    # The name entry (NameInputFunc, VERIFIED): left by OK (0x163) / Default (0x162) only; Cancel deletes a letter -- Android's
    # keyboard Back; MtxTextInputControl ends on its Done key.
    ('stuck', '15.1 name'),
    # its first key opens the letters (the original's tap on the name: NameInputFunc sub 0 -> MtxTextInputControl::StartInput, no SE
    # call on that branch): the hand appears at OK without a sound
    ('silent', '15.0 name'),
    # the Row page on the top page (T98): Left / Right are the verified FormationFunc's row keys -- front / back of the member under the
    # hand, SE 1 when the row changes; the change moves the member's picture 5 px (no hand, no text moves: the crawler sees "noise")
    ('noise', '7.0 menu'),
}
SPLIT = re.compile(r'^crawl: (\w+) (\d+) ?(.*)$')


def replay(r, canary=None):
    lines, f = [], 0
    if r['env'] in ('SAVE', 'SAVE2'):
        lines += ['%d press %s' % (fr, k) for k, fr in LOAD]
    if r['env'] == 'OPENING':  # (block opening's keys up to the name entry: New Game, the opening's confirms)
        lines += ['340 press start', '408 press confirm'] + ['%d press confirm' % (f + 80) for f in range(1400, 5670, 40)]
    f = r['wait']
    for k in r['keys']:
        lines.append('%d press %s' % (f, k))
        f += GAP + (40 if k in ('menu', 'select') else 0)  # (the menu's opening)
    f += 20
    probe_at = f
    for k, n in (('up', 2), ('down', 2), ('down', 13), ('up', 13), ('right', 3), ('left', 3)):
        for _ in range(n):
            lines.append('%d press %s' % (f, k))
            f += TAP
    for k in ('down', 'up'):
        lines.append('%d press %s 90' % (f, k))
        f += 110
    for _ in range(6):
        lines.append('%d press cancel' % f)
        f += 24
    lines.append('%d quit' % (f + 30))
    return lines, probe_at


def listing(out, fast=False):
    os.makedirs(out, exist_ok=True)
    rows = []
    for n, r in enumerate(ROUTES):
        if fast and not r['directed'] and n % 10:
            continue
        lines, _ = replay(r)
        with open(os.path.join(out, r['name'] + '.txt'), 'w') as fh:
            fh.write('\n'.join(lines) + '\n')
        rows.append(r)
    return rows


class Log:
    def __init__(self, path):
        self.states = []   # (tick, page, screens, hands, hash)
        self.acts = []     # (tick, key, kind)
        self.se = {}       # tick -> [ids]
        self.drawn = set()  # ticks with a frame drawn (the "f" and "d" lines, M188)
        with open(path, errors='replace') as fh:
            for line in fh:
                m = SPLIT.match(line.rstrip('\n'))
                if not m:
                    continue
                kind, tick, rest = m.group(1), int(m.group(2)), m.group(3)
                if kind == 'act':
                    k, how = rest.split()
                    self.acts.append((tick, k.lower(), how))
                elif kind == 'd':
                    self.drawn.add(tick)
                elif kind == 'se':
                    self.se.setdefault(tick, []).append(int(rest))
                elif kind == 'f':
                    page, scr, hands, h = [x.strip() for x in rest.split('|')]
                    hs = [] if hands == 'none' else sorted(tuple(int(v) for v in p.split(',')) for p in hands.split())
                    self.states.append((tick, page + ' ' + scr, hs, h))
                    self.drawn.add(tick)

    def seen(self, t0, t1):
        """a frame was drawn in ticks [t0, t1] (old logs without "d" lines: assume yes)"""
        return not self.drawn or any(t in self.drawn for t in range(t0, t1 + 1))

    def at(self, t):
        """the last state drawn at or before tick t"""
        s = None
        for st in self.states:
            if st[0] > t:
                break
            s = st
        return s

    def hands_in(self, t0, t1):
        """every hand drawn in ticks [t0, t1] (the state in effect at t0, then every later one): blinks and the "all" targets'
        alternating hands count once"""
        out, first = set(), self.at(t0)
        for st in ([first] if first else []) + [st for st in self.states if t0 < st[0] <= t1]:
            out.update(st[2])
        return sorted(out)

    def hand_near(self, t0, t1):
        """the first hand set in effect in ticks [t0, t1] (the state drawn at t0, then every later one)"""
        first = self.at(t0)
        if first is not None and first[2]:
            return first
        for st in self.states:
            if t0 < st[0] <= t1 and st[2]:
                return st
        return None


def far(a, b):
    """two hand sets differ: a hand of one has no hand of the other within 5 px (the bob is 3)"""
    def near(p, q):
        return abs(p[0] - q[0]) <= 5 and abs(p[1] - q[1]) <= 5
    return any(not any(near(p, q) for q in b) for p in a) or any(not any(near(p, q) for q in a) for p in b)


def check_log(r, path):
    """the findings of one route's log and its table row (page -> distinct hand places)"""
    lg = Log(path)
    found, places = [], {}
    for st in lg.states:
        if st[2]:
            places.setdefault(st[1], set()).update(st[2])
    prev_t = -1
    ticks = [a[0] for a in lg.acts]
    for n_act, (t, key, how) in enumerate(lg.acts):
        nxt = ticks[n_act + 1] if n_act + 1 < len(ticks) else t + 99
        before = lg.at(t - 1)
        if before is None:
            continue
        after = lg.at(t + 1)
        ses = lg.se.get(t, [])
        n1 = ses.count(1)
        if n1 >= 2:
            found.append(('double', t, key, before[1], 'SE %s' % ses))
        same_page = after is not None and after[1] == before[1]
        if key in DIRS and same_page and (before[1].split()[0] != '-' or before[2]):
            hb = lg.hands_in(max(prev_t + 1, t - 4), t - 1)
            ha_st = lg.hand_near(t, t + 8)
            if hb and ha_st is None:
                if (lg.at(t + 8) or after)[1] == before[1]:
                    found.append(('gone', t, key, before[1], 'hand %s, none after' % hb))
                continue
            ha = lg.hands_in(t + 1, max(t + 1, min(nxt - 1, t + 4))) or (ha_st[2] if ha_st else [])
            moved = far(hb, ha) if hb else bool(ha)
            if moved and n1 == 0 and ses.count(3) == 0:
                found.append(('silent', t, key, before[1], '%s -> %s' % (hb, ha)))
            elif not moved and n1 and after[3] == before[3] and lg.at(t + 3)[3] == before[3] and \
                    lg.seen(t + 1, max(t + 1, min(nxt - 1, t + 4))):
                found.append(('noise', t, key, before[1], 'hand %s stays, SE 1' % hb))
        elif key == 'confirm' and same_page and 'dialog' not in before[1].split() and before[2] and \
                not any(lg.se.get(t + d) for d in range(3)) and far(lg.hands_in(max(prev_t + 1, t - 4), t - 1),
                                                                    lg.hands_in(t + 2, max(t + 2, min(nxt - 1, t + 6)))):
            found.append(('quiet_pick', t, key, before[1], 'the pick moved the hand, no sound'))
        elif key in ('confirm', 'cancel') and after is not None and not same_page and not any(lg.se.get(t + d) for d in range(3)):
            later = lg.at(t + 2)
            # (a Yes / No dialog's buttons and the Back key: GameClass::DialogExec 0x3d9ba8 plays nothing on them -- only the OK-only
            # dialog's confirm plays SE 1; the button widgets have no sound call. The original's.)
            # (the field's message window opening / turning / closing on Confirm: FieldClass's only SoundCtrlClass calls are MoveScript's
            # script sounds, DamagedFloor / DamagedPoison and ModeBattlePause -- MoveMessage plays nothing. The original's; M185)
            # (M188: the place-name banner likewise -- FieldClass's DrawMapName, its end decided by the verified field: no sound call)
            fieldwin = any(w in before[1].split() or (later is not None and w in later[1].split()) for w in ('fieldwin', 'banner'))
            if later is not None and later[1] != before[1] and 'dialog' not in before[1].split() and not fieldwin:
                found.append(('quiet_page', t, key, before[1], '-> %s' % later[1]))
        prev_t = t
    found += new_rules(lg)
    for line in open(path, errors='replace'):  # (TEXT ROOM over every frame the crawl drew: game/text_room, T105's clipped rows)
        m = re.match(r'^textroom: (\d+) texts in windows, (\d+) violations', line)
        if m and int(m.group(2)):
            found.append(('textroom', 0, '-', '-', '%s violations (the log\'s "textroom:" lines)' % m.group(2)))
    last = lg.states[-1] if lg.states else None
    if last is None or 'menu' in last[1].split() or last[1].split()[0] != '-' and r['name'] != 'title':
        found.append(('stuck', last[0] if last else 0, 'cancel', last[1] if last else '?', 'still open after Cancel x6'))
    found = [f for f in found if f[0] not in r['allow'] and (f[0], f[3]) not in ALLOW]
    return found, places, len(lg.acts), len(lg.states)


def new_rules(lg):
    """Milestone 188: rules (a) wrap + the scroll rule's margins, (b) wrong_se, (c) gone everywhere (the module's docstring)"""
    found = []
    # the visits: runs of frame states with the same page and screens
    visit_of, visits = {}, []
    for i, st in enumerate(lg.states):
        if not visits or visits[-1][0] != st[1]:
            visits.append((st[1], []))
        visits[-1][1].append(i)
        visit_of[i] = len(visits) - 1
    index = {id(st): i for i, st in enumerate(lg.states)}

    def vis(t):
        st = lg.at(t)
        return None if st is None else visit_of[index[id(st)]]

    # (c) gone everywhere: a choosing page's frame without a hand between two frames with one (the visit's first hand on)
    for key, idx in visits:
        with_hand = [i for i in idx if lg.states[i][2]]
        if not with_hand:
            continue
        for i in idx:
            if with_hand[0] < i < with_hand[-1] and not lg.states[i][2]:
                found.append(('gone', lg.states[i][0], '-', key, 'a frame without the hand (ticks %d..%d)' %
                              (lg.states[i][0], lg.states[i + 1][0] if i + 1 < len(lg.states) else -1)))
                break
    # (a)'s columns: per visit, the hand's columns in which an Up / Down moved it along the column (found over the whole visit first)
    # (the hands drawn just before and just after a key, each over two / four ticks: a blinking second hand -- the verified Blink of a
    #  first pick, on every other tick -- counts once; the hand that moved = the one with no near twin on the other side)
    def near(p, q):
        return abs(p[0] - q[0]) <= 5 and abs(p[1] - q[1]) <= 5

    def mover(t):
        hb, ha = lg.hands_in(t - 2, t - 1), lg.hands_in(t + 1, t + 4)
        gone = [p for p in hb if not any(near(p, q) for q in ha)]
        new = [q for q in ha if not any(near(p, q) for p in hb)]
        return hb, ha, (gone[0], new[0]) if len(gone) == 1 and len(new) == 1 else None

    moved_dirs = {}
    for t, key, how in lg.acts:
        if key not in ('up', 'down') or lg.at(t - 1) is None or vis(t - 1) != vis(t + 3):
            continue
        mv = mover(t)[2]
        if mv and abs(mv[1][1] - mv[0][1]) > 5 and abs(mv[1][0] - mv[0][0]) <= 5:
            moved_dirs.setdefault(vis(t - 1), set()).add(mv[0][0] // 8)
    for t, key, how in lg.acts:
        before, after, late = lg.at(t - 1), lg.at(t + 1), lg.at(t + 3)
        if before is None or after is None or late is None:
            continue
        ses = lg.se.get(t, [])
        ses3 = [x for d in range(3) for x in lg.se.get(t + d, [])]
        v0, v3 = vis(t - 1), vis(t + 3)
        same = v0 == v3 and after[1] == before[1]
        if key in DIRS and same:
            hb, ha = before[2], (lg.hand_near(t, t + 8) or after)[2]
            moved = bool(hb) and bool(ha) and far(hb, ha)
            # (b) wrong_se: a move = SE 1; SE 3 only when nothing moved (a refusal); never SE 2 on a direction
            if (moved and (2 in ses or 3 in ses)) or (not moved and 2 in ses):
                found.append(('wrong_se', t, key, before[1], 'SE %s on a %s' % (ses, 'move' if moved else 'refused move')))
            if key in ('up', 'down'):
                ub, ua, _ = mover(t)
                unchanged = ub and not far(ub, ua) and late[3] == before[3] and not any(lg.se.get(t + d) for d in range(3))
                # (a) wrap: Up / Down move the hand along this column of the page (in this visit), here the key does nothing: the list
                # stops at its end (a row of buttons under a list -- its own column -- is no list)
                # (T111, M190: the save page's second hand on its bottom buttons -- Delete / Back, y 388 -- holds the first one still:
                #  Up / Down do nothing while it is up, by the user's design)
                second = 'save' in before[1].split() and len(ub) >= 2 and any(p[1] >= 380 for p in ub)
                if unchanged and not second and how == 'p' and lg.seen(t + 1, t + 4) and any(p[0] // 8 in moved_dirs.get(v0, ()) for p in ub):
                    found.append(('nowrap', t, key, before[1], 'the hand %s stays, nothing changes (the list stops)' % (ub,)))
            if key in ('up', 'down'):
                # (a) the scroll rule: the list scrolled (no hand moved, the texts changed); the hand of that list = one whose column
                # holds 3+ places in this visit (a first pick's dimmed hand stands still: its column holds one)
                ub, ua, mv = mover(t)
                # (the world map page: its map marker moves with the place -- not a list hand; its list's view: check_t72.py, exact)
                if mv is None and ub and not far(ub, ua) and late[3] != before[3] and 'worldmap' not in before[1].split():
                    for ax, ay in ub:
                        # (frames with two hands -- T111's second hand on the save page's buttons, a first pick's dimmed hand -- give
                        #  no list rows: M190)
                        col = sorted({q[1] for i in visits[v0][1] if len(lg.states[i][2]) == 1 for q in lg.states[i][2] if abs(q[0] - ax) <= 5})
                        if len(col) < 3:
                            continue
                        if key == 'up' and ay <= col[0] + 5:
                            found.append(('margin_up', t, key, before[1], 'scrolled up with the hand on the top row y %d' % ay))
                        if key == 'down' and ay < col[-1] - 5:
                            found.append(('margin_down', t, key, before[1], 'scrolled down with the hand at y %d above the bottom row %d' %
                                          (ay, col[-1])))
        elif key in ('confirm', 'cancel') and not same and 3 in ses3:
            found.append(('wrong_se', t, key, before[1], 'SE 3 (a refusal) on a %s that changed the page' % key))
    return found


def preload():
    import glob
    asan = subprocess.run([os.environ.get('CXX', 'g++'), '-print-file-name=libasan.so'], capture_output=True, text=True).stdout.strip()
    return ' '.join([asan] + sorted(glob.glob('/lib/x86_64-linux-gnu/libgallium-*.so')) +
                    [x for x in ['/lib/x86_64-linux-gnu/libEGL_mesa.so.0'] if os.path.exists(x)])


PRELOAD = ''


def run(out, rows, ffd, jobs, canary=None):
    global PRELOAD
    if 'LD_PRELOAD' not in os.environ and not PRELOAD:
        PRELOAD = preload()
    saves = os.path.join(out, 'saves')
    fixture = os.path.join(ROOT, 'tools/fixtures/t66_playtest_save.bin')
    fixture2 = os.path.join(ROOT, 'tools/fixtures/t70_playtest2_save.bin')  # (the second playtester's save, summary/t70)

    def one(r):
        env = dict(os.environ, SDL_VIDEODRIVER='offscreen', FFD_CRAWL_LOG='1', FFD_ORIGINAL='', FFD_TEXTROOM_LOG='1')
        env.setdefault('ASAN_OPTIONS', 'detect_leaks=1:abort_on_error=0:strict_string_checks=1')
        env.setdefault('LSAN_OPTIONS', 'suppressions=%s/tools/lsan.supp:print_suppressions=0' % ROOT)
        env.setdefault('LD_PRELOAD', PRELOAD)  # (run_tests.sh's: Mesa resident through exit, so lsan.supp matches it)
        if canary:
            k, v = canary.split('=', 1)
            env[k] = v
        d = os.path.join(saves, r['name'])
        os.makedirs(d, exist_ok=True)
        if r['env'] in ('SAVE', 'SAVE2', 'SAVEFILE'):  # (SAVEFILE: the first save on disk, the route's own keys only)
            with open(fixture2 if r['env'] == 'SAVE2' else fixture, 'rb') as a, open(os.path.join(d, 'save.bin'), 'wb') as b:
                b.write(a.read())
        env['FFD_SAVE_DIR'] = d + '/'
        args = [ffd] + r['args'].split() + ['--replay', os.path.join(out, r['name'] + '.txt')]
        with open(os.path.join(out, r['name'] + '.log'), 'w') as log:
            p = subprocess.run(args, env=env, stdout=log, stderr=subprocess.STDOUT, timeout=600, cwd=ROOT)
        return r['name'], p.returncode

    with ThreadPoolExecutor(jobs) as ex:
        return list(ex.map(one, rows))


def report(out, rows):
    total, bad, table, kinds = 0, 0, {}, {}
    acts = frames = 0
    for r in rows:
        path = os.path.join(out, r['name'] + '.log')
        if not os.path.exists(path):
            print('c3: %s: no log' % r['name'])
            bad += 1
            continue
        found, places, na, ns = check_log(r, path)
        acts += na
        frames += ns
        for page, ps in places.items():
            table.setdefault(page, set()).update(ps)
        for f in found:
            bad += 1
            k = (f[0], f[3], f[2] if f[2] in ('confirm', 'cancel') else 'move')
            kinds.setdefault(k, set()).add(r['name'])
            if bad <= int(os.environ.get('C3_SHOW', '20')):
                print('c3: FINDING %s %s tick %d key %s on [%s]: %s' % (r['name'], f[0], f[1], f[2], f[3], f[4]))
        total += 1
    for k in sorted(kinds):
        print('c3: kind %-10s on [%s] by %s: %d routes (%s)' % (k[0], k[1], k[2], len(kinds[k]), ' '.join(sorted(kinds[k])[:4])))
    print('c3: table (page [screens] -> hand places reached)')
    for page in sorted(table):
        print('c3:   %-28s %3d places' % (page, len(table[page])))
    print('c3: %d routes, %d key acts, %d frame states, %d pages, %d findings: %s' % (total, acts, frames, len(table), bad,
                                                                                    'FAILED' if bad else 'passed'))
    return bad


def main():
    a = sys.argv[1:]
    if not a or a[0] not in ('list', 'check', 'run'):
        print(__doc__)
        return 2
    out = a[1]
    fast = '--fast' in a
    if a[0] == 'list':
        for r in listing(out, fast):
            print('%s|%s|%s' % (r['name'], r['env'], r['args']))
        return 0
    if a[0] == 'check':
        names = [x for x in a[2:] if not x.startswith('--')]
        rows = [r for r in ROUTES if not names or r['name'] in names]
        rows = [r for r in rows if os.path.exists(os.path.join(out, r['name'] + '.log'))]
        return 1 if report(out, rows) else 0
    jobs = int(a[a.index('--jobs') + 1]) if '--jobs' in a else 16
    ffd = a[a.index('--ffd') + 1] if '--ffd' in a else os.path.join(ROOT, 'build/debug/ffd')
    only = a[a.index('--only') + 1].split(',') if '--only' in a else None
    if '--canaries' in a:  # every canary on its routes, each in its own folder: each must fire its rule
        bad = 0
        cs = CANARIES
        if '--shard' in a:  # (i/n: every n-th canary from the i-th; run_tests.sh's blocks c3_canary_0 / _1, T134 (d))
            i, k = (int(x) for x in a[a.index('--shard') + 1].split('/'))
            cs = cs[i::k]
        for env, names, rule in cs:
            d = os.path.join(out, 'canary_' + re.sub(r'\W', '_', env))
            listing(d)
            rows = [r for r in ROUTES if r['name'] in names]
            run(d, rows, ffd, jobs, env)
            hits = sum(1 for r in rows for f in check_log(r, os.path.join(d, r['name'] + '.log'))[0] if f[0] == rule)
            print('c3: canary %s: %d "%s" findings: %s' % (env, hits, rule, 'fired' if hits else 'DID NOT FIRE'))
            bad += hits == 0
        print('c3: canaries: %s' % ('passed' if not bad else 'FAILED'))
        return 1 if bad else 0
    rows = listing(out, fast)
    if only:
        rows = [r for r in rows if r['name'] in only]
    if '--shard' in a:  # (i/n: every n-th route from the i-th; run_tests.sh's blocks c3_0 / c3_1)
        i, k = (int(x) for x in a[a.index('--shard') + 1].split('/'))
        rows = rows[i::k]
    exits = 0
    for name, rc in run(out, rows, ffd, jobs):
        if rc:
            print('c3: FINDING %s exit %d (see its log)' % (name, rc))
            exits += 1
    return 1 if report(out, rows) + exits else 0


if __name__ == '__main__':
    sys.exit(main())
