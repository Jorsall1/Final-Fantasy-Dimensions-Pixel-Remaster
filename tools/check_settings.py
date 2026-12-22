#!/usr/bin/env python3
"""T10 (Milestone 150): EVERY SETTING VERIFIED TO WORK -- each Config row's value set with the pad (in the game, on the title's Settings,
again after a restart) and what the game then DOES, measured from the run's own logs and traces (block settings_work).

  check_settings.py write <dir>          the replays (<dir>/*.txt) and the runs' list (<dir>/runs.txt: name, route, values)
  check_settings.py check <dir> <logdir> checks every run (<logdir>/<name>.log, <dir>/<name>.aud, <dir>/<name>.enc, <dir>/<name>.ft);
                                         prints the table (setting, value, route, measured, result); exit 1 on a failed row
  check_settings.py check ... --expect-fail <group> [--only <run>]   (a canary: that group's rows must fail, the run passes when they do)

What is measured (FFD_SETTING_LOG=1 lines of battle_system.cpp / field_map_live.cpp; FFD_AUDIO_TRACE; FFD_ENCOUNT_LOG; FFD_FIELD_TRACE):
  Battle mode   the gauges' steps while a list / the target choice is open: Wait 0, Active > 0 (BattleScaduleMain's hold)
  Speed 1..6    the steps one gauge takes to fill = the original's table 60 / 76 / 90 / 100 / 112 / 124 (InitBtl's 0x318780)
  Messages 1..6 a top message's steps + 1 = the word 16 / 24 / 32 / 40 / 48 / 56 (0x318798) x 30 / 16 (StartTopMessage)
  Cursor        the command window's row when it opens after a Defend: Return 0, Remember 2 (Defend's)
  Transition    the encounter drawn: New = Android's ring / lightning, Classic = the i-mode zoom (FFD_ENCOUNT_LOG's first word)
  BGM / SE      each sound's loudness per unit gain (max mixed peak / 10^(mb / 2000)) equal to the reference run's, mb the row's
                millibels; 0 = no sample while the tune / sound is ordered; the other channel unchanged
  Menu sounds   (T102 (c)) the SE 1 of the Cancels closing the Config / menu: the SE row's millibels, the reference's loudness per unit gain,
                SE 0 = no sample (group "menu")
  BGM Mode      the tune's file: Original = sndc*, Arrange = snd* (title, field, battle)
  Minimap       the mini map drawn (parts > 0) / gone after the row changed
  Always Dash   the ticks of each walked cell: On 4, Off 6 (FFD_FIELD_TRACE's player record, as check_dash.py)
  Message Text  the dialogue's letters per tick (FFD_TYPE_LOG): Fast (T44's word, was Typed) n < total on the first ticks, Instant the whole page at once
  (Control       removed with its row in Milestone 170, T35: the touch d-pad's mode has no row on the PC; its four cases went with it)
"""
import os
import re
import sys

MENU_SE = (255, 290)  # T102 (c): the ticks of the two Cancels (frames 520 / 540) that close the Config and the menu
BATTLE_TICK = 300  # FFD_BATTLE_AT: the Config is closed by then (frame 540 = tick 270)
SPEED = {1: 60, 2: 76, 3: 90, 4: 100, 5: 112, 6: 124}  # BattleClass::InitBtl's table 0x318780 (the steps of one fill)
MSGW = {1: 16, 2: 24, 3: 32, 4: 40, 5: 48, 6: 56}      # 0x318798

# The in-game combinations: every value of every battle row at least once (speed k, messages 7 - k, the two-valued rows alternate);
# BGM / SE each at 50 and 0 with the other at 100 (the other unchanged); BGM Mode Original in k = 5; Minimap Off in k = 2 / 4 / 6.
GAME = []
for k in range(1, 7):
    GAME.append(dict(name=f'sw_game{k}', route='game', speed=k, messages=7 - k, mode='active' if k % 2 else 'wait',
                     cursor='remember' if k % 2 == 0 else 'return', transition='classic' if k % 2 else 'new', party='original' if k in (2, 3) else 'new',
                     bgm=[50, 100, 0, 100, 100, 100][k - 1], se=[100, 50, 100, 0, 100, 100][k - 1],
                     bgm_mode='original' if k == 5 else 'arrange', minimap='off' if k % 2 == 0 else 'on'))
# The title's Settings (set there, the battle in the next run: "after a restart") -- the two ends of every row.
TITLE = [dict(name='sw_title1', route='title', speed=1, messages=6, mode='active', cursor='remember', transition='classic', party='original',
              bgm=50, se=0, bgm_mode='original', minimap='off'),
         dict(name='sw_title2', route='title', speed=6, messages=1, mode='wait', cursor='return', transition='new', party='new',
              bgm=0, se=50, bgm_mode='arrange', minimap='on')]
REF = dict(name='sw_ref', route='game', speed=3, messages=3, mode='wait', cursor='return', transition='new', party='new', bgm=100, se=100,
           bgm_mode='arrange', minimap='on')
DEFAULT = dict(speed=3, messages=3, mode='wait', cursor='return', transition='new', party='new', bgm=100, se=100, bgm_mode='arrange', minimap='on')


def battle_keys(start):
    """From `start`: Defend whenever the command window is open (right, confirm), then Attack with the target choice held 44 frames."""
    k = []
    # (two rights: Defend whatever the frame the window opened at, Defend is the right edge. A turn starts at a confirm, so with one
    # period every window would meet the keys at the same phase; the gaps vary (29, 37, 23, 31): a window that opens between the
    # keys takes Attack, a later one Defend)
    f, i = start, 0
    while f < start + 900:
        k += [f'{f} press right', f'{f + 8} press right', f'{f + 16} press confirm']
        f += (29, 37, 23, 31, 41, 27, 33)[i % 7]
        i += 1
    for f in range(start + 920, start + 2300, 70):
        k += [f'{f} press left', f'{f + 6} press confirm', f'{f + 50} press confirm']
    return k


def config_keys(f, v, title=False):
    """The Config page's rows from its first row of the Battle tab (each key 6 frames apart); returns (keys, next frame)."""
    k = []

    def p(key):
        nonlocal f
        k.append(f'{f} press {key}')
        f += 6
    # Battle: Battle mode (left Active / right Wait), Speed, Messages (from 3), Cursor (left Return / right Remember), Transition.
    p('left' if v['mode'] == 'active' else 'right')
    p('down')
    for _ in range(abs(v['speed'] - 3)):
        p('right' if v['speed'] > 3 else 'left')
    p('down')
    for _ in range(abs(v['messages'] - 3)):
        p('right' if v['messages'] > 3 else 'left')
    p('down')
    p('right' if v['cursor'] == 'remember' else 'left')
    p('down')
    p('right' if v['transition'] == 'classic' else 'left')
    # Party Position (T107, Milestone 181: the Battle tab's sixth row, from Display's fifth; left New / right Original).
    p('down')
    p('right' if v['party'] == 'original' else 'left')
    # Field: Always Dash, Message Text, Minimap (left On / right Off).
    p('r')
    p('down')
    p('down')
    p('right' if v['minimap'] == 'off' else 'left')
    # Sound: BGM, SE (5 a step from 100), BGM Mode (left Original / right Arrange).
    p('r')
    for _ in range((100 - v['bgm']) // 5):
        p('left')
    p('down')
    for _ in range((100 - v['se']) // 5):
        p('left')
    p('down')
    p('left' if v['bgm_mode'] == 'original' else 'right')
    return k, f


def write(d):
    os.makedirs(d, exist_ok=True)
    runs = []
    for v in GAME + [REF]:
        # the field (world map, BGM playing): the menu -> Config (the top page, T26's one column: five down, confirm), the rows, Cancel x 2;
        # FFD_BATTLE_AT starts --battle at tick 300 (frame 600); the battle's keys from there.
        # (the menu opens 14 frames after its key: block config's `late`)
        k = ['30 press menu', '64 press down', '69 press down', '74 press down', '79 press down', '84 press down', '94 press confirm']
        if v['name'] != 'sw_ref':
            k += config_keys(120, v)[0]
        k += ['520 press cancel', '540 press cancel', '580 screenshot build/test/sw_field_%s.png' % v['name'][3:]]
        k += battle_keys(700) + ['3100 quit']
        open(f'{d}/{v["name"]}.txt', 'w').write('\n'.join(k) + '\n')
        runs.append(v)
    for v in TITLE:
        # the title: Start, the hand up to Settings (under Help), Confirm; the rows; Cancel (back to the title); quit
        k = ['420 press start', '470 press up', '480 press confirm']
        ck, f = config_keys(500, v, title=True)
        k += ck + [f'{f + 10} screenshot build/test/sw_title_{v["name"][-1]}.png', f'{f + 20} press cancel', f'{f + 80} quit']
        open(f'{d}/{v["name"]}.txt', 'w').write('\n'.join(k) + '\n')
        runs.append(v)
        # after the restart: the battle with config.ini as the title left it (FFD_BATTLE_AT 300 as above)
        r = dict(v, name=v['name'].replace('title', 'restart'), route='restart')
        open(f'{d}/{r["name"]}.txt', 'w').write('\n'.join(['580 screenshot build/test/sw_field_%s.png' % r['name'][3:]] +
                                                       battle_keys(700) + ['3100 quit']) + '\n')
        runs.append(r)
    # The field rows: (name, config.ini to start from ('' none, 'from:<run>' that run's: the restart), the run's arguments, the
    # Config's keys from its first row of the Battle tab (R turns the tab), the action after the menu closed)
    walk_up = ['300 press up 70', '420 quit']
    talk = ['300 key up down', '430 key up up', '670 press confirm', '970 press confirm', '1100 quit']
    # (one touch path, 640 x 384 window = the layout's own pixels: down at (70, 360), moved to (70, 320). Default: from the hero's spot
    # (320, 192) = left; Slide: from where it went down = up; Fix: from the pad's centre (70, 310) = down. Map 1001's start: right is a wall)
    touch = ['300 touch down 70 360', '304 touch move 70 320', '380 touch up 70 320', '420 quit']
    menu_save = ['400 press menu', '454 press up', '464 press up', '474 press up', '484 press confirm',
                 '514 press confirm', '554 press confirm', '574 press cancel', '614 quit']
    menu_quick = ['400 press menu', '444 press down', '450 press down', '456 press down', '462 press down', '468 press down', '474 press down',
                  '484 press confirm', '514 press confirm', '544 press confirm', '584 press cancel', '624 quit']
    town = '--map 600 --no-encounters'
    dash, text, ctl = '--map 1001 --no-encounters', '--map 400 --pos 16,30 --no-encounters', '--map 1001 --no-encounters --size 640x384'
    with open(f'{d}/fieldruns.txt', 'w') as o:
        for name, seed, args, keys, act in (
                ('sw_dash_on', '', dash, ['r', 'left'], walk_up),
                ('sw_dash_on_r', 'from:sw_dash_on', dash, None, walk_up),
                ('sw_dash_off', 'always_dash = 1', dash, ['r', 'right'], walk_up),
                ('sw_text_instant', '', text, ['r', 'down', 'right'], talk),
                ('sw_text_instant_r', 'from:sw_text_instant', text, None, talk),
                ('sw_text_typed', 'message_typing = instant', text, ['r', 'down', 'left'], talk),
                # T92 (Milestone 179): no Save Anywhere / Quick Save rows, both always on for the player: an old config.ini saying
                # save_anywhere = 0 / quick_save_keep = 0 has no effect -- the menu's Save saves in a town (map 600; block save_anywhere's
                # keys, the menu at 400), its Quick Save keeps playing (block t38's keys). (FFD_ORIGINAL: blocks save_anywhere / t38.)
                ('sw_save_always', 'save_anywhere = 0', town, None, menu_save),
                ('sw_qs_always', 'quick_save_keep = 0', town, None, menu_quick)):
            k = []
            if keys is not None:
                k = ['30 press menu', '64 press down', '69 press down', '74 press down', '79 press down', '84 press down', '94 press confirm']
                k += [f'{120 + 6 * i} press {x}' for i, x in enumerate(keys)] + ['220 press cancel', '240 press cancel']
            open(f'{d}/{name}.txt', 'w').write('\n'.join(k + act) + '\n')
            o.write(f'{name}|{seed}|{args}\n')
    # Autosave in Load (T45, Milestone 158: always on, no row): a quick save first (block autosave's as_quick.txt, the shell's), an old
    # config.ini saying autosave_in_load = 0, then the next run opens Load (block autosave's keys): the list with the Autosave entry.
    open(f'{d}/sw_auto_load.txt', 'w').write('340 press start\n400 press down\n420 press confirm\n460 screenshot build/test/sw_auto_list.png\n500 quit\n')
    with open(f'{d}/runs.txt', 'w') as o:
        for v in runs:
            o.write(v['name'] + ' ' + ' '.join(f'{a}={b}' for a, b in v.items() if a != 'name') + '\n')


def read_runs(d):
    runs = []
    for line in open(f'{d}/runs.txt'):
        f = line.split()
        v = dict(x.split('=', 1) for x in f[1:])
        for a in ('speed', 'messages', 'bgm', 'se'):
            v[a] = int(v[a])
        v['name'] = f[0]
        runs.append(v)
    return runs


def aud_units(path, after=0, until=None):
    """Per (channel, tune / sound) each instance's (max mixed peak, millibels, ticks): one instance = the ticks it is ordered and
    the millibels stay the same."""
    out = {}
    cur = [None] * 3
    if not os.path.exists(path):
        return out

    def close(ch):
        c = cur[ch]
        if c:
            out.setdefault((ch, c[0]), []).append((c[1], c[2], c[3]))
        cur[ch] = None
    skip = [None] * 3  # (an instance already playing when the window starts: another place in the tune, left out)
    for line in open(path):
        parts = line.rstrip('\n').split(' | ')
        if len(parts) < 4:
            continue
        t = int(parts[0])
        if t < after or (until is not None and t >= until):
            for ch in range(3):
                close(ch)
                f = parts[1 + ch].split()
                skip[ch] = (f[2], int(f[1])) if f[0] == '1' else None
            continue
        for ch in range(3):
            f = parts[1 + ch].split()
            want, mb, name, peak = f[0], int(f[1]), f[2], f[-1]
            if peak == '-':
                continue
            if skip[ch] is not None:
                if want == '1' and skip[ch] == (name, mb):
                    continue
                skip[ch] = None
            if want == '1':
                if cur[ch] is None or cur[ch][0] != name or cur[ch][2] != mb:
                    close(ch)
                    cur[ch] = [name, 0, mb, 0]
                if cur[ch][3] < 60:  # (a tune: its first 60 ticks of the instance)
                    cur[ch][1] = max(cur[ch][1], int(peak))
                cur[ch][3] += 1
            else:
                close(ch)
    for ch in range(3):
        close(ch)
    return out


def unit(peak, mb):
    return peak / 10 ** (mb / 2000.0) if mb > -30000 else None


def mb_of(vol):
    """The millibels for a config volume: VolumeLevel @ MtxSoundSource::SetVolume (sound_ctrl.cpp), -1000 ln 2 / ln(1 / (1 - v))."""
    import math
    import struct
    n = min(1.0, max(0.01, vol / 100.0))
    if n >= 1.0:
        return 0
    f32 = lambda x: struct.unpack('<f', struct.pack('<f', x))[0]
    ln2 = struct.unpack('<f', (0x3f317218).to_bytes(4, 'little'))[0]
    l = f32(math.log(f32(1.0 / f32(1.0 - n))))
    return min(max(-0x7fff, int(f32(ln2 / l * -1000.0))), 0x7ffe)


def mb_mode(path, ch, after):
    """The millibels the trace orders on channel `ch` for most of the ticks a sound plays there (from tick `after`)."""
    count = {}
    if os.path.exists(path):
        for line in open(path):
            parts = line.split(' | ')
            if len(parts) < 4 or int(parts[0]) < after:
                continue
            f = parts[1 + ch].split()
            if f[0] == '1':
                count[int(f[1])] = count.get(int(f[1]), 0) + 1
    return max(count, key=count.get) if count else None


def check(d, logdir, expect_fail=None, only=None):
    runs = [v for v in read_runs(d) if only is None or v['name'] in (only, 'sw_ref')]
    rows = []  # (group, setting, value, route, measured, ok)

    cur = ['']

    def row(group, setting, value, route, measured, ok):
        rows.append((group, setting, str(value), route, cur[0] + ': ' + measured if cur[0] else measured, bool(ok)))

    # The reference loudness per unit gain: every run's tunes / sounds at volume 100 from the battle on (the first one seen; the
    # others at 100 are then checked against it like any other value).
    # (Milestone 184: a sound effect stopped early by the next one on its channel -- the pad's SE 1 now plays on every battle pick and
    # move, T114 / T102 (b) -- is a shorter instance with a lower peak; only the instances that played as long as the sound's longest
    # one are compared: the reference is the first of those)
    ref_units, full_n = {}, {}
    for v in runs:
        if v['route'] == 'title':
            continue
        for (ch, snd), inst in aud_units(f'{d}/{v["name"]}.aud', after=BATTLE_TICK).items():
            for peak, mb, n in inst:
                if n >= 3 and peak > 500:
                    full_n[(ch, snd)] = max(full_n.get((ch, snd), 0), n)
    for v in runs:
        if v['route'] == 'title':
            continue
        for (ch, snd), inst in aud_units(f'{d}/{v["name"]}.aud', after=BATTLE_TICK).items():
            if (v['bgm'] if ch == 0 else v['se']) != 100:
                continue
            for peak, mb, n in inst:
                u = unit(peak, mb)
                if u and n >= 3 and peak > 500 and (ch == 0 or n >= full_n.get((ch, snd), 0)):
                    ref_units.setdefault((ch, snd), u)
    menu_ref = {}  # T102 (c): the reference run's menu sounds, loudness per unit gain
    for (ch, snd), inst in aud_units(f'{d}/sw_ref.aud', after=MENU_SE[0], until=MENU_SE[1]).items():
        for peak, mb, n in inst:
            if ch and n >= 3 and unit(peak, mb):
                menu_ref.setdefault(snd, unit(peak, mb))
    for v in runs:
        name, route = v['name'], v['route']
        cur[0] = name[3:]
        if name == 'sw_ref':
            continue
        log = f'{logdir}/{name}.log'
        text = open(log, errors='replace').read() if os.path.exists(log) else ''
        if route == 'title':
            # the title run: the rows written; BGM Mode / BGM on the title's own tune (its trace)
            ini = open(f'{d}/{name}/config.ini').read() if os.path.exists(f'{d}/{name}/config.ini') else ''
            ok = all(re.search(rf'^{a} = {b}$', ini, re.M) for a, b in (('battle_speed', v['speed']), ('message_speed', v['messages']),
                                                                         ('bgm_volume', v['bgm']), ('se_volume', v['se'])))
            row('title', 'Settings on the title', 'rows', route, 'config.ini ' + ('has every row' if ok else 'lacks a row'), ok)
            units = aud_units(f'{d}/{name}.aud')
            tunes = sorted({k[1] for k in units if k[0] == 0})
            want = 'sndc' if v['bgm_mode'] == 'original' else 'snd0'
            last = [t for t in tunes if t.startswith(want)]
            row('sound', 'BGM Mode', v['bgm_mode'], 'title', 'title tunes ' + ','.join(tunes), bool(last))
            if v['bgm'] == 0:
                peaks = [p for (ch, t), inst in units.items() if ch == 0 for p, mb, n in inst if mb < -30000]
                row('sound', 'BGM', 0, 'title', f'title tune while 0: max peak {max(peaks) if peaks else "-"}', peaks and max(peaks) == 0)
            continue
        # --- battle rows
        cfg = re.search(r'battle: config speed (\d+), messages (\d+), cursor (\w+), mode (\w+)', text)
        fills = [int(x) for x in re.findall(r'setting: gauge 0 filled in (\d+) steps', text)]
        want = SPEED[v['speed']]
        got = min(fills) if fills else None
        row('battle', 'Battle speed', v['speed'], route, f'gauge fill {got} steps (original {want})', got == want)
        msgs = [(int(a), int(b)) for a, b in re.findall(r'setting: message (\d+) steps \(timer \d+, message word (\d+)\)', text)]
        mw = MSGW[v['messages']]
        ok = bool(msgs) and all(w == mw and n + 1 == max(1, mw * 30 >> 4) for n, w in msgs)
        row('battle', 'Battle messages', v['messages'], route,
            f'top message {msgs[0][0] + 1 if msgs else "-"} steps (original {max(1, mw * 30 >> 4)})', ok)
        holds = [(int(a), int(b)) for a, b in re.findall(r'setting: list open (\d+) steps, gauges moved (\d+) times', text)]
        held = sum(a for a, b in holds)
        moved = sum(b for a, b in holds)
        ok = held >= 20 and ((moved == 0) if v['mode'] == 'wait' else moved > 0)
        row('battle', 'Battle mode', v['mode'], route, f'{held} steps with a list open: gauges moved {moved} times', ok)
        # (each window's last row before it closed, then the row the next one opens on: Remember = that row, Return = 0)
        ev = re.findall(r'setting: command window (opens|closed) on row (-?\d+)', text)
        pairs = [(int(a[1]), int(b[1])) for a, b in zip(ev, ev[1:]) if a[0] == 'closed' and b[0] == 'opens']
        # (Remember: after a Defend (row 2) the next window opens on it -- what else the original remembers is its verified code's;
        # Return: every window opens on row 0, also after a Defend)
        if v['cursor'] == 'remember':
            ok = (2, 2) in pairs
        else:
            ok = any(c == 2 for c, o in pairs) and all(o == 0 for c, o in pairs)
        why = '' if any(c == 2 for c, o in pairs) else ' (no Defend was chosen: the keys of the replay met every window at a bad phase)'
        row('battle', 'Cursor location', v['cursor'], route,
            'closed on -> opens on: ' + ' '.join(f'{c}->{o}' for c, o in pairs[:5]) + why, ok)
        enc = f'{d}/{name}.enc'
        kinds = sorted({ln.split()[0] for ln in open(enc) if ln.strip()}) if os.path.exists(enc) else []
        row('battle', 'Battle transition', v['transition'], route, 'drawn: ' + (','.join(kinds) or '-'), kinds == [v['transition']])
        # T49: the row's word and the drawn shift (New: the T36 offset, > 0; Original: 0, the verified places)
        pos = re.findall(r'^t49: party position (\w+), shift ([\d.]+)', text, re.M)
        ok = bool(pos) and all(w == v['party'] for w, _ in pos) and all((float(x) > 0) == (v['party'] == 'new') for _, x in pos)
        row('battle', 'Party Position', v['party'], route, 'drawn: ' + (', '.join(f'{w} shift {x}' for w, x in pos) or '-'), ok)
        # --- sound rows: the battle's tune and sounds against the reference run's loudness per unit gain
        units = aud_units(f'{d}/{name}.aud', after=BATTLE_TICK)
        bgm_ok, se_ok, bgm_m, se_m = True, True, [], []
        for (ch, snd), inst in units.items():
            for peak, mb, n in inst:
                if n < 3:
                    continue
                vol = v['bgm'] if ch == 0 else v['se']
                if vol == 0:
                    ok = peak == 0
                    (bgm_m if ch == 0 else se_m).append(f'{snd} peak {peak}')
                else:
                    u = unit(peak, mb)
                    r = ref_units.get((ch, snd))
                    if r is None or u is None or (ch != 0 and n < full_n.get((ch, snd), 0)):
                        continue
                    ok = abs(u / r - 1) < 0.03
                    (bgm_m if ch == 0 else se_m).append(f'{snd} {u / r:.3f}')
                if ch == 0:
                    bgm_ok &= ok
                else:
                    se_ok &= ok
        # (the row's millibels ordered for most of the ticks; then the mixed loudness per unit gain the same as at 100)
        bmb, smb = mb_mode(f'{d}/{name}.aud', 0, BATTLE_TICK), mb_mode(f'{d}/{name}.aud', 1, BATTLE_TICK)
        row('sound', 'BGM volume', v['bgm'], route, f'ordered {bmb} mB (row {mb_of(v["bgm"])}); unit loudness vs 100: ' +
            (' '.join(bgm_m[:3]) or '-'), bgm_ok and bgm_m and bmb == mb_of(v['bgm']))
        row('sound', 'SE volume', v['se'], route, f'ordered {smb} mB (row {mb_of(v["se"])}); unit loudness vs 100: ' +
            (' '.join(se_m[:3]) or '-'), se_ok and se_m and smb == mb_of(v['se']))
        tunes = sorted({k[1] for k in units if k[0] == 0})
        want = 'sndc' if v['bgm_mode'] == 'original' else 'snd0'
        ok = bool(tunes) and all(t.startswith(want) for t in tunes)
        row('sound', 'BGM Mode', v['bgm_mode'], route, 'tunes ' + ','.join(tunes), ok)
        # T102 (c) (Milestone 185): the menu's own sounds follow the SE row (and only it): the two Cancels that close the Config and the
        # menu (ticks 260 / 270, after the rows were set) play SE 1 (T102 (b)); its loudness per unit gain = the reference run's (SE 100,
        # no row changed), its millibels the SE row's; SE 0 = no sample. Group "menu" (canary FFD_T102_CANARY=menuvol: the menu sound
        # puts the SE volume back to 100).
        if route == 'game':
            mu = {k: i for k, i in aud_units(f'{d}/{name}.aud', after=MENU_SE[0], until=MENU_SE[1]).items() if k[0] != 0}
            got, ok = [], True
            for (ch, snd), inst in mu.items():
                for peak, mb, n in inst:
                    if n < 3:
                        continue
                    if v['se'] == 0:
                        got.append(f'{snd} peak {peak}')
                        ok &= peak == 0 and mb < -30000
                    else:
                        u, r = unit(peak, mb), menu_ref.get(snd)
                        got.append(f'{snd} {mb} mB ' + (f'{u / r:.3f}' if u and r else '-'))
                        ok &= bool(u and r) and abs(u / r - 1) < 0.03 and mb == mb_of(v['se'])
            row('menu', 'Menu sounds (SE row)', v['se'], route, 'the Config / menu closes: ' + (' '.join(got[:3]) or 'no sound'),
                ok and len(got) >= 2)
        # --- field: the mini map (the in-game route: shown before the Config, then as the row says)
        # (the state on the field just before the battle, after the Config closed; the menu hides the field while open)
        mm = [(a, int(t)) for a, t in re.findall(r'setting: minimap (shown|gone) \(\d+ parts, tick (\d+)\)', text) if int(t) < BATTLE_TICK]
        last = mm[-1][0] if mm else 'never drawn'
        ok = last == ('shown' if v['minimap'] == 'on' else 'gone') or (v['minimap'] == 'off' and not mm)
        row('field', 'Minimap', v['minimap'], route, 'mini map ' + (' -> '.join(f'{a}@{t}' for a, t in mm) or 'never drawn'), ok)
    # the field runs (Always Dash, Message Text, Control): their own logs
    for name, setting, value, route, fn in FIELD_RUNS:
        if only is not None and name != only:
            continue
        cur[0] = name[3:]
        row('field', setting, value, route, *fn(d, logdir, name))
    bad = [r for r in rows if not r[5]]
    width = max(len(r[1]) for r in rows)
    print(f'{"setting":<{width}}  value      route    result  measured')
    for g, s, val, route, meas, ok in rows:
        print(f'{s:<{width}}  {val:<9}  {route:<7}  {"ok" if ok else "FAIL":<6}  {meas}')
    groups_bad = sorted({r[0] for r in bad})
    if expect_fail:
        if expect_fail in groups_bad:
            print(f'canary {expect_fail}: found (rows failed: {sum(1 for r in bad if r[0] == expect_fail)})')
            return 0
        print(f'FAIL canary {expect_fail}: every row of the group passed')
        return 1
    print(f'settings: {len(rows)} rows measured, {len(bad)} failed' + (f' ({", ".join(groups_bad)})' if bad else ''))
    return 1 if bad else 0


def ft_cells(path, pid=125):
    """The player's walked cells from a field tick trace: [(dx, dy, ticks)] (check_dash.py's record fields)."""
    rows = {}
    if not os.path.exists(path):
        return []
    for line in open(path):
        if not line.startswith('T '):
            continue
        parts = line.split('|')
        head = parts[0].split()
        if len(parts) < 3:
            continue
        for rec in parts[2].split():
            k, _, val = rec.partition(':')
            f = val.split(',')
            if len(f) > 16 and int(f[0]) == pid:
                rows[int(head[1])] = (int(f[12]), int(f[13]))
    cells, last, since = [], None, None
    for t in sorted(rows):
        x, y = rows[t]
        if last is not None and (x, y) != last:
            if since is None:
                since = t - 1
        last_xy = last
        last = (x, y)
        if last_xy is not None and (x, y) != last_xy and x % 16 == 0 and y % 16 == 0:
            pass
    # cells: positions on the 16-pixel grid in order, with the ticks between them
    grid = [(t, xy) for t, xy in sorted(rows.items()) if xy[0] % 16 == 0 and xy[1] % 16 == 0]
    for (t0, a), (t1, b) in zip(grid, grid[1:]):
        if a != b:
            cells.append((b[0] - a[0], b[1] - a[1], t1 - t0))
    return cells


def dash_check(value):
    """tools/check_dash.py's walked cells (the ticks of each, the grid, the walk animation's step)."""
    def fn(d, logdir, name):
        import subprocess
        out = subprocess.run([sys.executable, os.path.join(os.path.dirname(os.path.abspath(__file__)), 'check_dash.py'), f'{d}/{name}.ft'],
                             capture_output=True, text=True).stdout
        m = re.search(r'^cells ([\d,]*)', out, re.M)
        ticks = [int(x) for x in m.group(1).split(',') if x] if m else []
        want = 4 if value == 'on' else 6
        ok = len(ticks) >= 3 and all(t == want for t in ticks[1:])
        return f'ticks a cell {",".join(map(str, ticks[:8])) or "-"} (want {want})', ok
    return fn


def typed_check(value):
    """FFD_TYPE_LOG: a typed page prints 'message: typing page' and one 'message: typed n/total' a tick; an instant one neither."""
    def fn(d, logdir, name):
        log = f'{logdir}/{name}.log'
        text = open(log, errors='replace').read() if os.path.exists(log) else ''
        shown = len(re.findall(r'^message: #\d+', text, re.M))
        typed = [(int(a), int(b)) for a, b in re.findall(r'^message: typed (\d+)/(\d+)', text, re.M)]
        if value == 'fast':
            ok = shown > 0 and len(typed) >= 3 and typed[0][0] == 1 and typed[1][0] == 2
        else:
            ok = shown > 0 and not typed and 'message: typing page' not in text
        return f'{shown} pages shown, letters ' + (' '.join(f'{a}/{b}' for a, b in typed[:3]) + ' ...' if typed else 'all at once'), ok
    return fn


def control_check(value):
    want = {'default': (-1, 0), 'slide': (0, -1), 'fix': (0, 1)}[value]

    def fn(d, logdir, name):
        cells = [c for c in ft_cells(f'{d}/{name}.ft') if abs(c[0]) + abs(c[1]) == 16]
        first = ((cells[0][0] > 0) - (cells[0][0] < 0), (cells[0][1] > 0) - (cells[0][1] < 0)) if cells else None
        names = {(-1, 0): 'left', (1, 0): 'right', (0, -1): 'up', (0, 1): 'down'}
        return f'first step {names.get(first, "-")} (want {names[want]})', first == want
    return fn


def save_check(value):
    def fn(d, logdir, name):
        log = f'{logdir}/{name}.log'
        text = open(log, errors='replace').read() if os.path.exists(log) else ''
        saved, off = 'menu: saved' in text, 'menu: command 9 is off' in text
        ok = saved and not off if value == 'on' else off and not saved
        return 'the menu\'s Save: ' + ('saved' if saved else 'off' if off else '-'), ok
    return fn


def quick_check(value):  # T38: Keep Playing -> back on the menu after "Save complete."; To Title -> the title (the original's)
    def fn(d, logdir, name):
        log = f'{logdir}/{name}.log'
        text = open(log, errors='replace').read() if os.path.exists(log) else ''
        saved, keep, title = 'menu: quick saved' in text, 'menu: quick save, keep playing' in text, 'field: quick save -> title' in text
        ok = saved and (keep and not title if value == 'keep playing' else title and not keep)
        return 'the menu\'s Quick Save: ' + ('-' if not saved else 'kept playing' if keep else 'to the title' if title else 'saved'), ok
    return fn


def auto_check(value):
    def fn(d, logdir, name):
        log = f'{logdir}/{name}.log'
        text = open(log, errors='replace').read() if os.path.exists(log) else ''
        # (with only a quick save on disk, Off leaves the title without "Load Game": T6's rule; On offers it with the entry first)
        m = re.search(r'^save screen: open \(load\)( with the Autosave entry)?$', text, re.M)
        t = re.search(r'^title: menu open at tick \d+: (.*)$', text, re.M)
        has_load = bool(t) and 'Load Game' in t.group(1)
        if value == 'on':
            ok = has_load and bool(m) and bool(m.group(1))
        else:
            ok = bool(t) and not has_load and not (m and m.group(1))
        return ('title: ' + (t.group(1) if t else '-') + '; Load list ' +
                ('-' if not m else 'with the Autosave entry' if m.group(1) else 'without the Autosave entry')), ok
    return fn


# (name, setting, value, route, check): the field runs of the block (written by write_field below)
FIELD_RUNS = [('sw_dash_on', 'Always Dash', 'on', 'game', dash_check('on')),
              ('sw_dash_on_r', 'Always Dash', 'on', 'restart', dash_check('on')),
              ('sw_dash_off', 'Always Dash', 'off', 'game', dash_check('off')),
              ('sw_text_instant', 'Message Text', 'instant', 'game', typed_check('instant')),
              ('sw_text_instant_r', 'Message Text', 'instant', 'restart', typed_check('instant')),
              ('sw_text_typed', 'Message Text', 'fast', 'game', typed_check('fast')),
              ('sw_save_always', 'Save Anywhere', 'always on (config.ini 0)', 'game', save_check('on')),
              ('sw_qs_always', 'Quick Save', 'always keep playing (config.ini 0)', 'game', quick_check('keep playing')),
              ('sw_auto_always_load', 'Autosave in Load', 'always on (config.ini 0)', 'title', auto_check('on'))]


if __name__ == '__main__':
    a = sys.argv[1:]
    if a[:1] == ['write']:
        write(a[1])
    elif a[:1] == ['check']:
        ef = a[a.index('--expect-fail') + 1] if '--expect-fail' in a else None
        only = a[a.index('--only') + 1] if '--only' in a else None
        sys.exit(check(a[1], a[2], ef, only))
    else:
        print(__doc__)
        sys.exit(2)
