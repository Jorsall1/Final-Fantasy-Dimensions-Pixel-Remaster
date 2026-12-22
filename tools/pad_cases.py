#!/usr/bin/env python3
"""The pad block's cases (Milestone 147, PHASE2.md T5 / T7 / T9): every controller input through the real controller path.

Each case is a virtual pad plan (FFD_VPAD: SDL's virtual game controller, so SDL's events, MapButton and StickAxis run) and a
replay that only quits; the game runs with FFD_KEY_LOG=1 (every press / release as the ticks see it). A case names the log lines
that must appear, in order ("want"), and the ones that must not ("never"); "keys" checks the key log's exact press / release
sequence of one key (chatter, a lost release).

  pad_cases.py list <dir>          write <dir>/<case>.plan / .txt, print "<case> <env> -- <args>" lines
  pad_cases.py check <dir> <case> [log]  check the case's log (default <dir>/<case>.log); exit 1 on a failure
  pad_cases.py table               the table of inputs and places (FUNCTION_MAP, the summary)
"""
import os
import re
import sys

FIELD = '--scene field --mute --no-encounters'
TOWN = FIELD + ' --map 600'  # (a town: the dash, the save shortcut)
BATTLE = '--scene field --mute --battle 1 --party 0,6 --row 6:1'
FEAT = 'FFD_ORIGINAL='       # (the port's features on: T3 / T5's looks / T18)


def tap(f, b, n=4):
    return [f'{f} button {b} down', f'{f + n} button {b} up']


def hold(f, b, n):
    return [f'{f} button {b} down', f'{f + n} button {b} up']


def axis(f, a, v):
    return [f'{f} axis {a} {v}']


def menu_open(f):  # the field menu, then Config (M151, T26's one column: five down from Item); Milestone 149: on its Battle tab
    return tap(f, 'y') + tap(f + 40, 'down') + tap(f + 47, 'down') + tap(f + 54, 'down') + tap(f + 61, 'down') + tap(f + 68, 'down') + tap(f + 85, 'a')


CASES = []


def case(name, plan, quit_at, args, want=(), never=(), env='', keys=None, kind='xbox', shots=()):
    CASES.append(dict(name=name, plan=[f'0 plug {kind}'] + plan, quit=quit_at, args=args, want=list(want), never=list(never),
                      env=env, keys=keys, shots=list(shots)))


# --- Field (the overworld at boot: map 1; a town: map 600) ---
for kind, nm in (('xbox', ''), ('ps', '_ps'), ('switch', '_switch')):
    case('f_menu' + nm, tap(60, 'y') + tap(120, 'b'), 200, FIELD, ['keys: tick .* \\+menu', 'menu: open', 'menu: close'], kind=kind)
case('f_dpad', hold(60, 'up', 40), 200, FIELD, ['\\+up', 'field: hero at', '-up'])
case('f_stick', axis(60, 'ly', -32768) + axis(100, 'ly', 0), 200, FIELD, ['\\+up', 'field: hero at', '-up'], keys=('up', '+-'))
case('f_stick_half', axis(60, 'ly', -17000) + axis(100, 'ly', 0), 200, FIELD, ['\\+up', 'field: hero at', '-up'], keys=('up', '+-'))
case('f_stick_dead', axis(60, 'ly', -8000) + axis(100, 'ly', 0) + axis(110, 'lx', 8000) + axis(150, 'lx', 0), 200, FIELD,
     never=['keys: ', 'field: hero at'])
# a slow push and back: one press, one release (no chatter at the threshold)
case('f_stick_slow', [f'{60 + i} axis ly {-1000 * i}' for i in range(33)] + [f'{100 + i} axis ly {-32000 + 1000 * i}' for i in range(33)],
     220, FIELD, ['\\+up', '-up'], keys=('up', '+-'))
case('f_stick_down_right', axis(60, 'ly', 32767) + axis(100, 'ly', 0) + axis(120, 'lx', 32767) + axis(160, 'lx', 0), 220, FIELD,
     ['\\+down', '-down', '\\+right', '-right'])
case('f_stick_left', axis(60, 'lx', -32768) + axis(100, 'lx', 0), 200, FIELD, ['\\+left', 'field: hero at', '-left'])
case('f_diagonal', axis(60, 'lx', -32768) + axis(60, 'ly', -32768) + axis(100, 'lx', 0) + axis(100, 'ly', 0), 200, FIELD,
     ['\\+(up|left)', 'field: hero at', '-(up|left)'])
case('f_dpad_vs_stick', ['60 button up down'] + axis(70, 'ly', -32768) + ['80 button up up'] + axis(100, 'ly', 0), 200, FIELD,
     ['\\+up', '-up'], keys=('up', '++-'))  # (the stick's push is a second press; one release, after both)
case('f_pause', tap(60, 'start') + tap(120, 'start'), 200, FIELD, ['\\+start', 'field: paused'])
case('f_minimap', axis(60, 'lt', 32767) + axis(70, 'lt', 0) + axis(100, 'rt', 20000) + axis(110, 'rt', 0) +
     axis(140, 'lt', 10000) + axis(150, 'lt', 0), 200, FIELD, ['mini map size 1', 'mini map size 2'], never=['mini map size 0'], env=FEAT,
     shots=[(50, 'minimap_normal'), (90, 'minimap_large'), (130, 'minimap_off')])
case('f_minimap_orig', axis(60, 'lt', 32767) + axis(70, 'lt', 0), 200, FIELD, never=['mini map size'])
# T126 (Milestone 192): the LB / RB lead look is removed -- LB / RB do nothing in the field (the walker = the original's control member)
case('f_lead_gone', tap(60, 'rb') + tap(100, 'rb') + tap(140, 'lb'), 200, FIELD + ' --party 0,1,6,7', ['\\+r', '\\+l'],
     never=['field: lead'], env=FEAT)
# the original's Save button (MovePlayer's 0x200000): where IsSaveMenuEnabled allows it (at boot data: scenario 4's map 1014), else nothing
case('f_save', tap(160, 'x'), 260, '--scene field --mute --chapter 4 --map 1014 --no-encounters', ['\\+x', 'save screen: open'])
case('f_save_refused', tap(160, 'x'), 260, FIELD, ['\\+x'], never=['save screen: open'])
# T94 (Milestone 180): with the player's settings (Save Anywhere, always on since T92) X opens the save screen wherever the menu's Save is
# offered: the World of Dusk (scenario 11's map 1, where the original's IsSaveMenuEnabled says no) and a town
case('f_save_anywhere', tap(160, 'x'), 300, '--scene field --mute --chapter 11 --map 1 --pos 128,140 --no-encounters',
     ['\\+x', 'field: save key -> the save screen', 'save screen: open'], env=FEAT)
case('f_save_anywhere_town', tap(160, 'x'), 300, '--scene field --mute --map 600 --no-encounters', ['\\+x', 'save screen: open'], env=FEAT)
case('f_world_map', tap(70, 'back'), 200, '--scene field --mute --chapter 11 --map 1 --flag 0:50=1 --item 418 --no-encounters',
     ['\\+select', 'field: script button 1 pressed', 'menu: world map page'], shots=[(60, 'world_map_button')])
case('f_world_map_r', tap(70, 'rb'), 160, '--scene field --mute --chapter 11 --map 1 --flag 0:50=1 --item 418 --no-encounters',
     never=['field: script button 1 pressed'])
case('f_nothing', tap(60, 'rs') + tap(70, 'ls') + tap(80, 'guide') + axis(90, 'rx', 32767) + axis(100, 'rx', 0) +
     axis(110, 'ry', -32768) + axis(120, 'ry', 0), 200, FIELD, never=['keys: ', 'menu: open', 'field: hero at'])
# during the opening event (a new game's first scene): none of X, LB, RB, LT, RT, Back does anything
case('f_event', tap(40, 'x') + tap(50, 'lb') + tap(60, 'rb') + axis(70, 'lt', 32767) + axis(76, 'lt', 0) + axis(80, 'rt', 32767) +
     axis(86, 'rt', 0) + tap(90, 'back'), 160, '--scene field --mute --map 0 --no-encounters --party 0,1',
     ['\\+x', '\\+l', '\\+r', '\\+lt', '\\+rt', '\\+select'],
     never=['mini map size', 'field: lead', 'save screen: open', 'field: script button'], env=FEAT)
# unplugged while Up is held: released (nobody keeps walking); plugged in again: it works without a restart
case('f_unplug', ['60 button up down', '80 unplug', '120 plug xbox'] + tap(160, 'y'), 240, FIELD,
     ['\\+up', 'vpad: frame .* unplug', '-up', 'vpad: frame .* plug', 'menu: open'], keys=('up', '+-'))
case('f_unplug_stick', axis(60, 'ly', -32768) + ['80 unplug', '120 plug ps'] + tap(160, 'y'), 240, FIELD,
     ['\\+up', '-up', 'menu: open'], keys=('up', '+-'))
case('f_focus', ['60 button up down', '80 focus', '120 button up up'], 200, FIELD, ['\\+up', '-up'], keys=('up', '+-'))
# release dropped by the canary: Up stays held (the block wants this case to FAIL with FFD_PAD_CANARY=release)
case('f_release', hold(60, 'up', 20), 160, FIELD, ['\\+up', '-up'], keys=('up', '+-'))

# --- Battle (formation 1, Sol + Diana) ---
case('b_auto', tap(500, 'x') + tap(600, 'x'), 700, BATTLE, ['\\+x', 'battle: auto on', 'battle: auto off'], never=['battle: pass key'])
case('b_pass', tap(500, 'y'), 600, BATTLE, ['\\+menu', 'battle: pass key'], never=['battle: auto on'])
case('b_r_alone', tap(500, 'rb'), 600, BATTLE, ['\\+r'], never=['battle: pass key', 'battle: escaped', 'Cannot run'])
case('b_run', ['480 button lb down', '484 button rb down', '1400 button lb up', '1400 button rb up'], 1500, BATTLE,
     ['\\+l', '\\+r', 'battle: top: Cannot run!'])
case('b_pause', tap(500, 'start') + tap(560, 'start'), 640, BATTLE, ['\\+start', 'battle: paused', 'battle: resumed'])
case('b_one_all', tap(420, 'a') + tap(440, 'a') + axis(470, 'rt', 32767) + axis(476, 'rt', 0) + tap(500, 'a') + tap(530, 'a'), 900,
     BATTLE + ' --magic 1,2,3', ['\\+rt'])

# --- Menus: Config -> Help (Milestone 181: the 7th row of the Battle tab -- T107's Party Position the 6th --, 6 downs) : the controls page first, LB / RB its groups, Back the game's help pages, B closes ---
case('m_help', menu_open(60) + tap(260, 'down') + tap(275, 'down') + tap(290, 'down') +
     tap(305, 'down') + tap(320, 'down') + tap(328, 'down') + tap(335, 'a') + tap(380, 'rb') + tap(410, 'lb') + tap(440, 'back') + tap(480, 'back') +
     tap(520, 'b') + tap(560, 'b'), 640, FIELD, ['config: open', 'config: help controls', 'config: controls Battle',
                                                  'config: controls Field', 'config: help pages', 'config: help controls', 'config: close'],
     never=['^help: .*\\b([Tt]ap|[Tt]apping|[Tt]apped|[Tt]ouch|[Ss]wipe|[Ff]lick|[Ss]lide|[Ss]liding|[Dd]rag|[Dd]ragging|finger|[Pp]ushing|Control setting)\\b'], env='FFD_HELP_DUMP=1',
     shots=[(370, 'controls_field'), (400, 'controls_battle'), (432, 'controls_menus'), (470, 'help_pages')])
# the game's own help, its first page (the moving / Embark / talking lines of the pad) and Combat's (next character, fleeing)
case('m_help_text', menu_open(60) + tap(260, 'down') + tap(275, 'down') + tap(290, 'down') +
     tap(305, 'down') + tap(320, 'down') + tap(328, 'down') + tap(335, 'a') + tap(380, 'back') + tap(420, 'a') + tap(500, 'b') + tap(530, 'down') +
     tap(545, 'down') + tap(560, 'a'), 660, FIELD, ['config: help controls', 'config: help pages'], never=['config: close'],
     shots=[(470, 'help_text_moving'), (620, 'help_text_combat')])
case('m_help_ps', menu_open(60) + [f'{260 + 15 * i} button down down' for i in range(0)] +
     tap(260, 'down') + tap(275, 'down') + tap(290, 'down') + tap(305, 'down') + tap(320, 'down') + tap(328, 'down') + tap(335, 'a'), 420, FIELD,
     ['config: help controls'], kind='ps', shots=[(370, 'controls_field_ps')])


def write(out):
    os.makedirs(out, exist_ok=True)
    for c in CASES:
        with open(os.path.join(out, c['name'] + '.plan'), 'w') as f:
            f.write('\n'.join(c['plan']) + '\n')
        with open(os.path.join(out, c['name'] + '.txt'), 'w') as f:
            for fr, nm in c['shots']:
                f.write(f'{fr} screenshot build/test/vpad_{nm}.png\n')
            f.write(f"{c['quit']} quit\n")
        print(f"{c['name']} {c['env'] or '-'} -- {c['args']}")


def check(out, name, log=None):
    c = next(x for x in CASES if x['name'] == name)
    try:
        lines = open(log or os.path.join(out, name + '.log'), errors='replace').read().splitlines()
    except OSError:
        print(f'FAIL pad {name}: no log')
        return 1
    bad = 0
    at = 0
    for w in c['want']:
        rx = re.compile(w)
        while at < len(lines) and not rx.search(lines[at]):
            at += 1
        if at == len(lines):
            print(f"FAIL pad {name}: missing (in order) '{w}'")
            bad += 1
            break
        at += 1
    for n in c['never']:
        rx = re.compile(n)
        hit = next((l for l in lines if rx.search(l)), None)
        if hit:
            print(f"FAIL pad {name}: '{hit}'")
            bad += 1
    if c['keys']:
        key, seq = c['keys']
        got = ''.join(m.group(1) for l in lines for m in [re.match(r'keys: tick \d+ ([+-])' + key + '$', l)] if m)
        if got != seq:
            print(f"FAIL pad {name}: key {key} went '{got}', want '{seq}'")
            bad += 1
    if not bad:
        print(f'ok   pad {name}')
    return 1 if bad else 0


def table():
    print('input                          | place                      | case')
    for c in CASES:
        ins = sorted({' '.join(l.split()[1:3]) for l in c['plan'][1:] if l.split()[1] in ('button', 'axis')} |
                     {l.split()[1] for l in c['plan'][1:] if l.split()[1] in ('unplug', 'focus', 'plug')})
        place = 'battle' if c['args'].startswith(BATTLE) else 'menus' if c['name'].startswith('m_') else 'field'
        print(f"{', '.join(ins)[:30]:30} | {place:26} | {c['name']}")


if __name__ == '__main__':
    if sys.argv[1] == 'list':
        write(sys.argv[2])
    elif sys.argv[1] == 'check':
        sys.exit(check(sys.argv[2], sys.argv[3], sys.argv[4] if len(sys.argv) > 4 else None))
    else:
        table()
