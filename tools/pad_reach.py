#!/usr/bin/env python3
"""pad_reach.py -- Milestone 189, PHASE2.md T121 THE SYSTEMATIC CHECK: every input the original's pages accept is reachable by the pad,
in every state size (the class of T120's find: an action the original's touch reached and the pad does not, hidden until a state is big
enough).

(1) THE TABLE (below): every input the verified pages read, per state --
    LISTS: each list whose entries the verified page picks by row (a touch on the row, +0xba8 / +0xbac = 0x4e20 + row, the widget's row,
           or the verified cursor the keys step): its name in the game's log (game/pad_reach.h "reach: list <name> <n> <index>") and its
           size in that state where the state fixes it (members 0..7, the bag's filled slots, the spells, the save rows: 15 files + the
           Autosave entry, the top page's ten commands + Change + Back, the long DIVERGE's 26 rows); None = the size the game logs (it
           comes from the verified state: the list count +0x2c8 / ListCount / +0xbe8 / the battle's Entries).
    VIEWS: every row of the verified view (MenuView, ViewRow kinds: items, spells, commands, abilities, slots, equipment, jobs, members,
           places, files) the page draws -- each must get the hand once ("reach: view <page.sub> <kind> <index> <hand>").
    IDS:   the verified page functions' touch-only picks and their key alternatives (MenuClass::*Func: `KeyTrigger(mask) || +0xba8 == id`),
           each produced by the pad on its page ("reach: id" / "reach: key").
(2) THE CRAWL: the routes below reach each page with the pad only, then hold Down / Up through the whole list in every column (the probe:
    Down held, Right, Up held, Right, Down held, Left x2, Cancel x6) over THE BIG STATES of T120 (6) -- the new game's four, "everything
    at its limit" (tools/fixtures/max_state.txt), both playtest saves (eight members at LV 99) -- and the story's long choice.
(3) THE GATE: every index 0..n-1 of every list, every drawn view row and every id of the table produced at least once per state; a list
    of the table never logged fails; a size other than the table's fails (T120's 5-cap: "member" 5 of 8). What the original's touch
    could not produce either is listed in EXEMPT with its proof.
Canary: FFD_T120_CANARY=cap (the member pickers capped at five again) -> the gate must fail ("member" 5 of 8, rows 5..7 unreached).

  pad_reach.py run <dir> [--jobs N] [--ffd PATH] [--only a,b] [--shard i/n]   write the routes, run them, check (a shard: no check)
  pad_reach.py check <dir>                                      check the logs in <dir>
  pad_reach.py canary <dir> [--jobs N] [--ffd PATH]             the cap canary on the member routes: the gate must fail
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import pad_crawl as pc  # noqa: E402  (the crawler's runner, its states and the saves)

TICK = 2          # frames per logic tick (the replay's 60 frames a second)
STEP = 3 * TICK   # a held key's repeat (PadInput kRepeatInterval 3 ticks) in frames

# The states (T120 (6)): name -> (args, env, wait frames before the first key, members)
STATES = {
    'new': (pc.FIELD, '', 40, 4),
    'max': (pc.MAX, '', 40, 8),
    'save': (pc.SAVE, 'SAVE', 1020, 8),
    'save2': (pc.SAVE, 'SAVE2', 1020, 8),
}
# T120 (6)'s rest (M189): PARTY_INFO_SWAP's three groups of eight (--party-group G:...; the last one given is in use), guests among them
# (party ids 8 / 9 / 18: Baugauven, Drake, Ceres -- ~/ffd-notes/CTRLUI-B41.md); each group in use in turn
GROUPS = ['0:0,1,2,3,4,5,6,7', '1:8,9,10,11,12,13,14,15', '2:16,17,18,19,20,5,6,7']
for g in range(3):
    order = [x for x in GROUPS if not x.startswith('%d:' % g)] + [GROUPS[g]]
    STATES['group%d' % g] = ('--scene field --mute --no-encounters ' + ' '.join('--party-group ' + x for x in order), '', 40, 8)
BATTLE_MAX = pc.BATTLE.replace('--party 0,6,1,7', '') + ' ' + pc.MAX.split('--no-encounters', 1)[1]

ROUTES = []


def route(state, name, keys, rows=12, args=None, env=None, wait=None, cols=2):
    """a route of `state` to a page, then the probe sized for a list of `rows` rows (a column) in `cols` columns (1: no Right)"""
    a, e, w, _ = STATES.get(state, ('', '', 40, 0))
    ROUTES.append(dict(name='%s_%s' % (state, name), state=state, args=args or a, env=e if env is None else env,
                       wait=w if wait is None else wait, keys=list(keys), rows=rows, cols=cols, allow=set(), directed=True))


# The field menu's pages, per state: the top page (opens on Item; Down x i = Item, Magic, Equipment, Status, Row, Config, Quick Save, Save,
# Job, Ability), each command's page and its lists one and two picks deeper.
for st in ('new', 'max', 'save', 'save2'):
    route(st, 'top', ['menu'])
    route(st, 'members', ['menu'] + ['down'] * 3 + ['confirm'])  # (Status's member pick: every member; Up on the top page wraps, T100)
    for i in (0, 1, 2, 3, 4, 8, 9):
        for d in (1, 2, 3):
            if st in ('new', 'save2') and d == 3 and i not in (0, 1, 9):
                continue
            # (the third pick: the Equipment list and the Ability list are one column, long on the LV 99 saves)
            route(st, 'menu_%d_%d' % (i, d), ['menu'] + ['down'] * i + ['confirm'] * d, rows=60 if d == 3 else 12,
                  cols=1 if (i, d) in ((2, 3), (9, 3)) else 2)
    route(st, 'save_list', ['menu'] + ['down'] * 7 + ['confirm'], rows=18, cols=1)
# the pages' buttons (IDS): Change (Select on the top page), the Item page's Discard and Sort, Equipment's Optimum (Start) and remove all
# (X), the shop's Buy tab after Sell (R, L)
for st in ('new', 'max'):
    route(st, 'change', ['menu', 'select'])
    route(st, 'discard', ['menu', 'confirm', 'down', 'confirm'])
    route(st, 'sort', ['menu', 'confirm', 'down', 'down', 'confirm'])
    route(st, 'optimum', ['menu', 'down', 'down', 'confirm', 'confirm', 'start', 'x'])
route('shop', 'tabs', ['r', 'l'], args='--scene field --mute --no-encounters --map 507 --start-event 2 --gil 500 --item 21', wait=60)
for st in ('group0', 'group1', 'group2'):  # (the top page, Status's member pick, the Row page, Equipment's / Magic's member picks)
    route(st, 'top', ['menu'])
    route(st, 'members', ['menu'] + ['down'] * 3 + ['confirm'])
    route(st, 'row', ['menu'] + ['down'] * 4 + ['confirm'])
    route(st, 'equip', ['menu'] + ['down'] * 2 + ['confirm'])
    route(st, 'magic', ['menu', 'down', 'confirm'])
# the long lists at their full length (a column of rows / the repeat: every row once each way)
route('max', 'items', ['menu', 'confirm', 'confirm'], rows=240)                 # 463 items at 99, two columns
route('save', 'items', ['menu', 'confirm', 'confirm'], rows=120)
route('save2', 'items', ['menu', 'confirm', 'confirm'], rows=120)
route('max', 'magic', ['menu', 'down', 'confirm', 'confirm', 'confirm'], rows=120)  # the first member's spells (three columns)
route('max', 'sell', ['r'], rows=240, args=pc.MAX.replace('--no-encounters', '--no-encounters --map 507 --start-event 2'), wait=60)
route('max', 'abilities', ['menu'] + ['down'] * 9 + ['confirm'] * 3, rows=80, cols=1)
route('max', 'equip', ['menu', 'down', 'down', 'confirm', 'confirm', 'confirm'], rows=240, cols=1)  # every weapon the first member can hold
route('save', 'equip', ['menu', 'down', 'down', 'confirm', 'confirm', 'confirm'], rows=60, cols=1)
route('max', 'buy', [], args=pc.MAX.replace('--no-encounters', '--no-encounters --map 507 --start-event 2'), wait=60, cols=1)
# the Item page's target in the big state: Use, the list's last row (Up from the first wraps), 39 rows up = the Hi-Potion (bag place 382)
route('max', 'target', ['menu', 'confirm', 'confirm', 'up'] + ['up'] * 39 + ['confirm'])
# the shops (each kind), the world map's two lists, the long DIVERGE choice, the save point, PARTY_EDIT with a bench
route('shop', 'items', [], args='--scene field --mute --no-encounters --map 507 --start-event 2 --gil 500 --item 21', wait=60)
route('shop', 'weapons', [], args='--scene field --mute --no-encounters --map 503 --start-event 2 --gil 5000', wait=60)
route('shop', 'armour', [], args='--scene field --mute --no-encounters --map 503 --start-event 3 --gil 5000', wait=60)
route('shop', 'magic', [], args='--scene field --mute --no-encounters --map 2304 --start-event 1 --gil 50000', wait=60)
route('world', 'towns', ['select'], args=pc.WMAP, wait=90, rows=70, cols=1)
route('world', 'dungeons', ['select', 'r'], args=pc.WMAP, wait=90, rows=70, cols=1)
route('story', 'diverge26', [], args='--scene field --mute --no-encounters --chapter 11 --map 510 --start-event 5', wait=60, rows=30,
      cols=1)
route('story', 'deck_bench', ['confirm', 'confirm', 'confirm'], wait=60,
      args='--scene field --mute --chapter 11 --map 500 --party 0,1,2,3,4,5,6,7 --flag 1:55=1 --start-event 31')
route('story', 'final_row', ['menu'] + ['down'] * 4 + ['confirm'],
      args='--scene field --mute --no-encounters --chapter 12 --map 1 --party 0,1,2,3,4,5,6,7')
# the battle: the command columns, the Item / Magic lists in the bar, the targets -- the new game's and the big state's
# (every command of both columns, its list or targets, and one pick deeper: the Item list's targets = the party)
for st, args in (('battle', pc.BATTLE), ('battlemax', BATTLE_MAX)):
    route(st, 'cmd', [], args=args, wait=260, cols=1)
    route(st, 'cmd_r', ['right'], args=args, wait=260, cols=1)
    for k in range(4):
        for col, pre in (('', []), ('r', ['right'])):
            if col and k == 3:
                continue
            # (M195, T133: the bar lists stand in ONE column -- the probe walks every row, the big state's up to 480)
            route(st, 'c%s%d' % (col, k), pre + ['down'] * k + ['confirm'], args=args, wait=260, rows=480 if st == 'battlemax' else 40, cols=1)
            route(st, 'c%s%d_pick' % (col, k), pre + ['down'] * k + ['confirm', 'confirm'], args=args, wait=260)

# THE TABLE -- the lists each state must log, with the size the state fixes (None: the size the game logs from the verified state).
# (name in "reach: list", the verified page that reads it)
# (the save list = the 15 files: the menu's Save writes no quick save and has no Autosave entry -- the title's Load has them)
EXPECT = {
    # (the new game's bag is empty: no Item target; the target pickers with 4 / 8 members: block t101 and the states below)
    'new': {'top': 12, 'member': 4, 'itemcmd': 3, 'item': None, 'save': 15, 'form': 4, 'slots': None, 'abilities': None},
    'max': {'top': 12, 'member': 8, 'itemcmd': 3, 'item': None, 'magiccmd': None, 'magic': None, 'target': 8, 'save': 15,
            'form2': 8, 'equip': None, 'slots': None, 'abilities': None, 'sell': None, 'shop': None},
    'save': {'top': 12, 'member': 8, 'itemcmd': 3, 'item': None, 'magiccmd': None, 'magic': None, 'target': 8, 'save': 15,
             'form2': 8, 'equip': None, 'slots': None, 'abilities': None},
    'save2': {'top': 12, 'member': 8, 'itemcmd': 3, 'item': None, 'magiccmd': None, 'magic': None, 'target': 8, 'save': 15,
              'form2': 8, 'slots': None, 'abilities': None},
    'group0': {'top': 12, 'member': 8, 'form2': 8},
    'group1': {'top': 12, 'member': 8, 'form2': 8},
    'group2': {'top': 12, 'member': 8, 'form2': 8},
    'shop': {'shop': None},
    'world': {'world0': None, 'world1': None},
    'story': {'choice': 26, 'form2': 8},
    # (the battle's list window and target window alternate per actor -- BattleClass k = actor +0x478 + 1 (0x3939xx), TargetWinIndex
    #  0x393558: windows 1 / 2 hold the same spell / item list, 3 / 4 the same targets; read() takes them as one list each)
    'battle': {'battlec0': None, 'battlec1': None, 'battle1bar': None, 'battle3': None},
    'battlemax': {'battlec0': None, 'battlec1': None, 'battle1bar': None, 'battle3': None},
}
# The view rows the hand picks (MenuView ViewRow kinds): items, spells, commands, abilities, slots, equipment, jobs, members, places, files
HAND_KINDS = {0, 1, 2, 3, 4, 8, 9, 12, 14, 16}
# The verified pages' touch-only picks and their key alternatives: (page, +0xba8 id, key mask or 0, the verified source). Produced = the
# pad wrote the id on that page, or the page's KeyTrigger(mask) answered yes.
IDS = [
    (0, 0x186, 0x400000, 'MenuSelectFunc: Back'),
    (0, 0x187, 0x200000, 'MenuSelectFunc: Change'),
    (1, 0x186, 0x400000, 'JobFunc 0x3fc1xx: back'),
    (1, 0x45, 0, 'JobFunc state 0: Change jobs (P4)'),
    (1, 0x46, 0, 'JobFunc state 0: Max JLV up (P4)'),
    (2, 0x186, 0x400000, 'AbilityFunc: back'),
    (3, 0x93, 0, 'ItemFunc: the Use tab'),
    (3, 0x95, 0, 'ItemFunc: the Discard tab'),
    (3, 0x94, 0, 'ItemFunc: Sort'),
    (3, 0x186, 0x400000, 'ItemFunc: back'),
    (4, 0x186, 0x400000, 'MagicFunc: back'),
    (5, 0xa8, 0, 'EquipFunc: Optimum'),
    (5, 0xa9, 0, 'EquipFunc: remove all'),
    (5, 0x186, 0x400000, 'EquipFunc: back'),
    (7, 0x186, 0x400000, 'FormationFunc: back'),
    (13, 0x2710, 0, 'ShopFunc: the Buy tab'),
    (13, 0x2711, 0, 'ShopFunc: the Sell tab'),
    (13, 0x186, 0x400000, 'ShopFunc: back'),
]
# Inputs the original's touch could not produce in that state either (proofs), or the user's choice:
EXEMPT = {
    # (the top page passed on the way to the Row page: gated in the states new / max / save / save2)
    ('story', 'top'): 'passed on the way',
    # the Magic page's commands (sub 0): the spell list behind them shows the verified cursor's row; its rows are picked on sub 1 (4.1)
    ('*', '4.0', 1): 'MagicFunc sub 0',
    # ItemFunc sub 4 (an item that cannot be used here: its message): the list stands; its rows are picked on sub 0 (3.0)
    ('*', '3.4', 0): 'ItemFunc sub 4',
    # (T78, user 2026-12-18 "Keep the first 5": the save pages show the first five members -- no member list there, no gate)
}
ALIAS = {'battle2bar': 'battle1bar', 'battle4': 'battle3'}  # (the per-actor double buffer: EXPECT's note)
LINE = re.compile(r'^reach: (\w+) (.*)$')


def probe(r):
    """the replay: the route's keys, then every row of every column both ways, Left x2 (the top page's buttons), Cancel x6"""
    lines = []
    if r['env'] in ('SAVE', 'SAVE2'):
        lines += ['%d press %s' % (fr, k) for k, fr in pc.LOAD]
    f = r['wait']
    for k in r['keys']:
        lines.append('%d press %s' % (f, k))
        f += pc.GAP + (40 if k in ('menu', 'select') else 0)
    f += 20
    hold = 10 * TICK + r['rows'] * STEP + 4
    for k in (('down', 'right', 'up', 'right', 'down') if r['cols'] > 1 else ('down', 'up')):
        if k == 'right':
            lines.append('%d press right' % f)
            f += pc.TAP
        else:
            lines.append('%d press %s %d' % (f, k, hold))
            f += hold + 20
    for k in ('left', 'left'):
        lines.append('%d press %s' % (f, k))
        f += pc.TAP
    for _ in range(6):
        lines.append('%d press cancel' % f)
        f += 24
    lines.append('%d quit' % (f + 30))
    return lines


def write(out, rows):
    os.makedirs(out, exist_ok=True)
    for r in rows:
        with open(os.path.join(out, r['name'] + '.txt'), 'w') as fh:
            fh.write('\n'.join(probe(r)) + '\n')


def read(out, rows):
    """per state: lists {name: {n: set(index)}}, views {(page, kind): (drawn, hands)}, ids {(page, id)}, keys {(page, mask)}"""
    data = {}
    for r in rows:
        d = data.setdefault(r['state'], dict(lists={}, views={}, ids=set(), keys=set(), routes=0, missing=[]))
        path = os.path.join(out, r['name'] + '.log')
        if not os.path.exists(path):
            d['missing'].append(r['name'])
            continue
        d['routes'] += 1
        with open(path, errors='replace') as fh:
            for line in fh:
                m = LINE.match(line.rstrip('\n'))
                if not m:
                    continue
                kind, rest = m.group(1), m.group(2).split()
                if kind == 'list':
                    rest[0] = ALIAS.get(rest[0], rest[0])
                    d['lists'].setdefault(rest[0], {}).setdefault(int(rest[1]), set()).add(int(rest[2]))
                elif kind == 'view':
                    v = d['views'].setdefault((rest[0], int(rest[1])), (set(), set()))
                    v[0].add(int(rest[2]))
                    if rest[3] == '1':
                        v[1].add(int(rest[2]))
                elif kind == 'id':
                    d['ids'].add((int(rest[0]), int(rest[2], 16)))
                elif kind == 'key':
                    d['keys'].add((int(rest[0]), int(rest[1], 16)))
                elif kind == 'skip':  # (an entry the verified page has no row for: AbilityFunc 0x3fddfc skips and refuses a covered slot)
                    d.setdefault('skips', {}).setdefault(rest[0], set()).add(int(rest[1]))
    return data


def gate(data, show=False):
    bad = []
    all_ids, all_keys = set(), set()
    for st in sorted(data):
        d = data[st]
        all_ids |= d['ids']
        all_keys |= d['keys']
        for name in d['missing']:
            bad.append('%s: route %s has no log' % (st, name))
        for name, want in sorted(EXPECT.get(st, {}).items()):
            if name not in d['lists']:
                bad.append('%s: list %s never reached (the table lists it)' % (st, name))
                continue
            sizes = d['lists'][name]
            n = max(sizes)
            reached = set().union(*sizes.values())
            if want is not None and n != want and (st, name) not in EXEMPT:
                bad.append('%s: list %s has %d entries, the state has %d' % (st, name, n, want))
            n = max(n, want or 0)
            miss = sorted(set(range(n)) - reached - d.get('skips', {}).get(name, set()))
            if miss and (st, name) not in EXEMPT:
                bad.append('%s: list %s: %d of %d entries never under the hand: %s' % (st, name, len(miss), n, miss[:12]))
            if show:
                print('reach: %-9s list %-12s n %4d reached %4d' % (st, name, n, len(reached & set(range(n)))))
        for name in sorted(set(d['lists']) - set(EXPECT.get(st, {}))):
            sizes = d['lists'][name]
            n = max(sizes)
            reached = set().union(*sizes.values())
            miss = sorted(set(range(n)) - reached - d.get('skips', {}).get(name, set()))
            if miss and (st, name) not in EXEMPT:
                bad.append('%s: list %s (not in the table): %d of %d entries never under the hand: %s' % (st, name, len(miss), n, miss[:12]))
            if show:
                print('reach: %-9s list %-12s n %4d reached %4d (extra)' % (st, name, n, len(reached & set(range(n)))))
        for (page, kind), (drawn, hands) in sorted(d['views'].items()):
            if kind not in HAND_KINDS or not hands:  # (a view without a hand on that kind: not a picked list there)
                continue
            miss = sorted(drawn - hands)
            if miss and (st, page, kind) not in EXEMPT and ('*', page, kind) not in EXEMPT:
                bad.append('%s: view %s kind %d: rows %s drawn, never under the hand' % (st, page, kind, miss[:12]))
            if show:
                print('reach: %-9s view %-6s kind %2d rows %4d hand %4d' % (st, page, kind, len(drawn), len(hands)))
    for page, ident, mask, src in IDS:
        if (page, ident) in all_ids or (mask and (page, mask) in all_keys) or ('id', page, ident) in EXEMPT:
            continue
        bad.append('id %#x on page %d (%s) never produced by the pad' % (ident, page, src))
    n_lists = sum(len(d['lists']) for d in data.values())
    print('reach: %d states, %d routes, %d lists, %d views, %d ids of the table: %d findings' % (
        len(data), sum(d['routes'] for d in data.values()), n_lists, sum(len(d['views']) for d in data.values()), len(IDS), len(bad)))
    for b in bad[:40]:
        print('reach: FINDING ' + b)
    print('reach: %s' % ('FAILED' if bad else 'passed'))
    return bad


def main():
    a = sys.argv[1:]
    if len(a) < 2 or a[0] not in ('run', 'check', 'canary'):
        print(__doc__)
        return 2
    out = a[1]
    jobs = int(a[a.index('--jobs') + 1]) if '--jobs' in a else 8
    ffd = a[a.index('--ffd') + 1] if '--ffd' in a else os.path.join(pc.ROOT, 'build/debug/ffd')
    only = a[a.index('--only') + 1].split(',') if '--only' in a else None
    rows = [r for r in ROUTES if not only or r['name'] in only or r['state'] in only]
    if a[0] == 'check':
        return 1 if gate(read(out, rows), '--show' in a) else 0
    if a[0] == 'canary':  # T120's 5-cap back: the member pickers walk five of eight -> the gate must fail
        rows = [r for r in ROUTES if r['name'] in ('max_members', 'save_members', 'max_target', 'group1_members')]
        write(out, rows)
        pc.run(out, rows, ffd, jobs, 'FFD_T120_CANARY=cap')
        hits = [b for b in gate(read(out, rows)) if re.search(r'list (member|target)(: | has 5 entries, the state has 8)', b)]
        print('reach: canary FFD_T120_CANARY=cap: %d member findings: %s' % (len(hits), 'fired' if hits else 'DID NOT FIRE'))
        return 0 if hits else 1
    shard = '--shard' in a
    if shard:  # (i/n: every n-th route from the i-th, logs only -- `check` gates them all: run_tests.sh's blocks reach_0..3)
        i, k = (int(x) for x in a[a.index('--shard') + 1].split('/'))
        rows = rows[i::k]
    write(out, rows)
    exits = [n for n, rc in pc.run(out, rows, ffd, jobs) if rc]
    for n in exits:
        print('reach: FINDING %s exit code (see its log)' % n)
    if shard:
        print('reach: %d routes run, %d exit codes' % (len(rows), len(exits)))
        return 1 if exits else 0
    return 1 if gate(read(out, rows), '--show' in a) or exits else 0


if __name__ == '__main__':
    sys.exit(main())
