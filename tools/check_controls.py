#!/usr/bin/env python3
"""T119 (6) (Milestone 194): every key the pad code reads on any page is listed on the Controls page.

The Controls page (Config -> Help, game/config_screen.cpp) draws game/pad_layout.cpp's rows and nothing else, so the check reads that
table and every key read in the pad code (src/game/*.cpp: in.Pressed / Repeat / Held / the PadWord / MenuPad / KeyOn lambdas,
pad::KeyOf(pad::Act::...)). Each (file, key) read must be named in SITES below with the rows that list it (each row must exist, in
the site's group, with that key as its key or key2); a read not in SITES fails ("a key the page does not list"), as does a SITES
entry whose row is missing. EXEMPT: reads with nothing to list (proof in the reason).
usage: check_controls.py [--drop ACT]   (--drop: the canary, one row left out -> must fail)
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
ROW = re.compile(r'\{Act::(\w+), Group::(\w+), (Key::\w+|kNone), (Key::\w+|kNone), (true|false), "([^"]*)"\}')
READ = re.compile(r'\b(?:Pressed|Repeat|Held|k|on)\((?:Key::(\w+)|pad::KeyOf\(pad::Act::(\w+)\))\)')
OF = re.compile(r'pad::Of\(pad::Act::(\w+)\)')

# (file, key) -> (group, [rows that list this read])
D = ['Move', 'MenuMove']
SITES = {
    # the field: walking, talking, the menu, save, world map, mini map, pause, the questions' keys
    ('field_scene.cpp', 'Up'): ('Field', ['Move']), ('field_scene.cpp', 'Down'): ('Field', ['Move']),
    ('field_scene.cpp', 'Left'): ('Field', ['Move']), ('field_scene.cpp', 'Right'): ('Field', ['Move']),
    ('field_scene.cpp', 'Confirm'): ('Field', ['Talk']), ('field_scene.cpp', 'Cancel'): ('Field', ['Dash']),
    ('field_scene.cpp', 'Menu'): ('Field', ['FieldMenu', 'FieldChoice']), ('field_scene.cpp', 'Start'): ('Field', ['FieldPause', 'FieldChoice']),
    ('field_scene.cpp', 'X'): ('Field', ['SaveShortcut']), ('field_scene.cpp', 'Select'): ('Field', ['WorldMap']),
    ('field_scene.cpp', 'LT'): ('Field', ['MiniMap']), ('field_scene.cpp', 'RT'): ('Field', ['MiniMap']),
    # the battle
    ('battle_system.cpp', 'Up'): ('Battle', ['MenuMove']), ('battle_system.cpp', 'Down'): ('Battle', ['MenuMove']),
    ('battle_system.cpp', 'Left'): ('Battle', ['TargetSide']), ('battle_system.cpp', 'Right'): ('Battle', ['TargetSide']),
    ('battle_system.cpp', 'Confirm'): ('Battle', ['BtlChoose']), ('battle_system.cpp', 'Cancel'): ('Battle', ['BtlBack']),
    ('battle_system.cpp', 'Menu'): ('Battle', ['NextChara']), ('battle_system.cpp', 'X'): ('Battle', ['AutoBattle']),
    ('battle_system.cpp', 'L'): ('Battle', ['RunAway', 'BtlPage']), ('battle_system.cpp', 'R'): ('Battle', ['RunAway', 'BtlPage']),
    ('battle_system.cpp', 'LT'): ('Battle', ['OneAll']), ('battle_system.cpp', 'RT'): ('Battle', ['OneAll']),
    ('battle_system.cpp', 'Start'): ('Battle', ['BtlPause']),
    # the field menu's pages (MenuPad / KeyOn: 0x200000 = Y on the pages, Select on the top page; L / R the pages)
    ('field_menu_pages.cpp', 'Menu'): ('Menus', ['MenuBackY', 'MenuChange', 'ListSort', 'ShopDetail']),
    ('field_menu_pages.cpp', 'Select'): ('Menus', ['MenuChange']),
    ('field_menu_pages.cpp', 'L'): ('Menus', ['MenuPage']), ('field_menu_pages.cpp', 'R'): ('Menus', ['MenuPage']),
    ('field_menu_more.cpp', 'L'): ('Menus', ['MenuPage']), ('field_menu_more.cpp', 'R'): ('Menus', ['MenuPage']),
    ('field_menu_more.cpp', 'Select'): ('Menus', ['MenuChange', 'ItemSort']),
    ('field_menu_more.cpp', 'Start'): ('Menus', ['ItemTabs', 'Optimum']), ('field_menu_more.cpp', 'X'): ('Menus', ['ItemMove', 'RemoveAll']),
    ('field_menu_name.cpp', 'Menu'): ('Menus', ['NameDefault']), ('field_menu_name.cpp', 'Start'): ('Menus', ['NameOk']),
    ('save_screen.cpp', 'Select'): ('Menus', ['SaveDelete']), ('save_screen.cpp', 'Menu'): ('Menus', ['MenuBackY']),
    ('save_screen.cpp', 'L'): ('Menus', ['MenuPage']), ('save_screen.cpp', 'R'): ('Menus', ['MenuPage']),
    ('live_dialog.cpp', 'Menu'): ('Menus', ['MenuBackY']),
    ('config_screen.cpp', 'Menu'): ('Menus', ['MenuBackY']), ('config_screen.cpp', 'Select'): ('Menus', ['SettingsTab', 'HelpPages']),
    ('config_screen.cpp', 'L'): ('Menus', ['MenuPage']), ('config_screen.cpp', 'R'): ('Menus', ['MenuPage']),
    ('main_live.cpp', 'Start'): ('Menus', ['TitleStart']),
}
for f in ('field_menu_pages.cpp', 'field_menu_more.cpp', 'field_menu_name.cpp', 'save_screen.cpp', 'live_dialog.cpp', 'config_screen.cpp',
          'main_live.cpp'):
    for k, acts in (('Up', ['MenuMove']), ('Down', ['MenuMove']), ('Left', ['MenuSide']), ('Right', ['MenuSide']),
                    ('Confirm', ['MenuChoose']), ('Cancel', ['MenuBack'])):
        SITES.setdefault((f, k), ('Menus', acts))
EXEMPT = {
    # (Milestone 221: the kana / ABC pages of the Japanese name entry -- the Menus row "Pages / tabs" lists LB / RB for every page)
    ('field_menu_name.cpp', 'L'): 'Pages / tabs', ('field_menu_name.cpp', 'R'): 'Pages / tabs',
    ('main_live.cpp', 'Menu'): "the title's key word 0x200000: the verified title (game_main.cpp) reads only 0x20 / 0x400000 -- Y does nothing there",
    ('config_screen.cpp', 'X'): 'the remap list of the Settings page (kRemapKeys): the keys being bound, not a page action',
    ('config_screen.cpp', 'Start'): 'the remap list (kRemapKeys)', ('config_screen.cpp', 'LT'): 'the remap list (kRemapKeys)',
    ('config_screen.cpp', 'RT'): 'the remap list (kRemapKeys)',
}
SKIP = {'pad_layout.cpp', 'pad_input.cpp', 'event_sweep.cpp'}  # (the table itself, the key source, the sweep's test driver)


def rows(drop):
    text = (ROOT / 'src/game/pad_layout.cpp').read_text()
    out = {}
    for m in ROW.finditer(text):
        act, group, k1, k2 = m.group(1), m.group(2), m.group(3), m.group(4)
        if act != drop:
            out[act] = (group, {k.split('::')[1] for k in (k1, k2) if k != 'kNone'}, m.group(6))
    return out


def reads():
    table = (ROOT / 'src/game/pad_layout.cpp').read_text()
    keyof = {m.group(1): m.group(3).split('::')[1] for m in ROW.finditer(table) if m.group(3) != 'kNone'}
    key2 = {m.group(1): m.group(4).split('::')[1] for m in ROW.finditer(table) if m.group(4) != 'kNone'}
    out = {}
    for p in sorted((ROOT / 'src/game').glob('*.cpp')):
        if p.name in SKIP:
            continue
        for n, line in enumerate(p.read_text().splitlines(), 1):
            for m in READ.finditer(line):
                k = m.group(1) or keyof.get(m.group(2))
                if k:
                    out.setdefault((p.name, k), n)
            for m in OF.finditer(line):  # (a row read whole: both its keys)
                for k in (keyof.get(m.group(1)), key2.get(m.group(1))):
                    if k:
                        out.setdefault((p.name, k), n)
    return out


def main(argv):
    drop = argv[argv.index('--drop') + 1] if '--drop' in argv else None
    have, seen, bad = rows(drop), reads(), []
    for (f, k), n in sorted(seen.items()):
        if (f, k) in EXEMPT:
            continue
        if (f, k) not in SITES:
            bad.append(f'{f}:{n} reads Key::{k}: no Controls row names it (a key the page does not list)')
            continue
        group, acts = SITES[(f, k)]
        for a in acts:
            r = have.get(a)
            if r is None:
                bad.append(f'{f}:{n} Key::{k}: the row {a} is missing from the table')
            elif k not in r[1] and not (a in D and k in ('Up', 'Down', 'Left', 'Right')):
                bad.append(f'{f}:{n} Key::{k}: the row {a} ({r[2]!r}) does not name Key::{k}')
            elif r[0] != group and not (a == 'MenuMove' and group == 'Battle'):
                bad.append(f'{f}:{n} Key::{k}: the row {a} is in group {r[0]}, the page is {group}')
    for b in bad[:12]:
        print('controls:', b)
    print(f'controls: {len(seen)} key reads over {len({f for f, _ in seen})} files, {len(have)} rows, '
          f'{len([s for s in seen if s in EXEMPT])} exempt, {len(bad)} unlisted: ' + ('passed' if not bad else 'FAILED'))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
