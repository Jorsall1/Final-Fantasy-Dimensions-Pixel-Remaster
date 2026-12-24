#!/usr/bin/env python3
"""T50 (Milestone 161, PHASE2.md section 2): THE CHEAT TAB -- each row set and what the game then does, from the runs' logs (block t50).

  check_cheats.py write <dir>                  the runs: <dir>/runs.txt (name, config.ini lines, arguments, replay), the replays, the
                                               save folders with their config.ini
  check_cheats.py check <dir> <logdir>         every check (exit 1 on a failed one); --expect-fail <mult|encounters>: a canary run set
                                               (<logdir>/canary_<what>_*.log), passes only when its checks fail

The runs (all with FFD_ORIGINAL empty: the Cheat rows are read; the rest of the port's behaviour features stay as in the player's game):
  b_ref              the growth battle (battle 10, party 1,6, Diana's row back) at 1x -- the battle suite_ticks replays on the original under
                     Unicorn (emu_ticks: every step equal), so its totals are the original's: 114 EXP (57 each), 62 gil (its AP total
                     goes to nobody: no member there can still gain a job level)
  b_0 .. b_3         the same battle with EXP / Gil at 0x / 0.5x / 2x / 4x, rotated (each value once per row); b_4 / b_5 at 8x / 16x
                     (T90, M179) and b_cap: gil 16x from 99,999,990 gil (the original's cap holds: 99,999,999)
  a_ref, a_0 .. a_5  battle 1, party 0,6, --job 0:2:5:1 (Sol in a job that still gains AP: 2 AP handed out) at AP 1x and 0x / 0.5x / 2x / 4x
  j_ref, j_half, j_4, j_16 chapter 0 map 2902's auto event (MEMBER_JOB_POINT_CONTROL 5 to members 0..3) at JP 1x / 0.5x / 4x
  w_on, w_off        the encount walk (world map, Prologue start, eight legs): On meets a random battle, Off none (no SE 8, no ENCOUNT)
  ev_off             with Random Encounters Off, chapter 0 map 2620's event 3 (a story battle through CALL 257): it still starts
  cfg_set            the in-game Config with the pad: the menu -> Config, L (the last tab: Cheat), each row's value changed -> config.ini
  cfg_load           the next run with that config.ini: its rows read back (the "cheat: rows" line), the tab drawn (screenshots)
What is checked:
  b_*   the "cheat: battle totals" line: from = b_ref's totals, to = from x the multiplier (0.5x down, caps 9999999 / 999); the victory
        line = the scaled totals (EXP share = max(1, total / 2) when total >= 1, else 0); Diana's "LV n EXP e" line holds e = the share
        (the level-ups follow from it); a 2x / 4x run's Diana level >= b_ref's, a 0x run's = 1
  j_*   each member's JP line: +5 x the multiplier and the total = j_ref's total - 5 + that
  w_*   On: >= 1 "battle: formation" after SE 8; Off: none, no SE 8, the hero walked (>= 20 cells)
  ev_off  "battle: formation 136" starts
  cfg   config.ini holds random_encounters = off and the four multipliers as set; cfg_load prints them back; the defaults (no rows) = On / 1x
"""
import os
import re
import sys

MULT = ['0x', '0.5x', '1x', '2x', '4x', '8x', '16x']  # (T90, Milestone 179: 8x and 16x)
ROT = ['0x', '0.5x', '2x', '4x']


def scale(v, m, cap):
    if v < 1:
        return v
    x = {'0x': 0, '0.5x': v // 2, '1x': v, '2x': v * 2, '4x': v * 4, '8x': v * 8, '16x': v * 16}[m]
    return min(x, cap)


def battle_keys():
    return [f'{f} press confirm' for f in range(70, 3000, 20)] + ['3000 quit']


def runs():
    r = []
    bargs = '--scene field --battle 10 --party 1,6 --row 6:1'
    r.append(dict(name='b_ref', cfg=[], args=bargs, keys=battle_keys()))
    for i in range(4):
        e, g = ROT[i], ROT[(i + 1) % 4]
        r.append(dict(name=f'b_{i}', cfg=[f'exp_multiplier = {e}', f'gil_multiplier = {g}'], args=bargs, keys=battle_keys(), exp=e, gil=g,
                      ap='1x'))
    # T90 (Milestone 179): 8x and 16x -- EXP 8x / gil 16x and EXP 16x / gil 8x; b_cap: gil 16x with the party's gil 10 under the
    # original's 99,999,999 cap (the verified gil add clamps: the menu then shows 99999999)
    for i, (e, g) in enumerate((('8x', '16x'), ('16x', '8x'))):
        r.append(dict(name=f'b_{4 + i}', cfg=[f'exp_multiplier = {e}', f'gil_multiplier = {g}'], args=bargs, keys=battle_keys(), exp=e,
                      gil=g, ap='1x'))
    r.append(dict(name='b_cap', cfg=['gil_multiplier = 16x'], args=bargs + ' --gil 99999990',
                  keys=battle_keys()[:-1] + ['3020 press menu', '3080 quit'], exp='1x', gil='16x', ap='1x'))
    aargs = '--scene field --battle 1 --party 0,6 --job 0:2:5:1'
    akeys = [f'{f} press confirm' for f in range(60, 1500, 15)] + ['1600 quit']
    r.append(dict(name='a_ref', cfg=[], args=aargs, keys=akeys))
    for i, a in enumerate(ROT + ['8x', '16x']):  # (a_4 / a_5: T90's 8x / 16x)
        r.append(dict(name=f'a_{i}', cfg=[f'ap_multiplier = {a}'], args=aargs, keys=akeys, exp='1x', gil='1x', ap=a))
    jkeys = [f'{f} press confirm' for f in range(100, 620, 20)] + ['700 quit']
    for n, m in (('j_ref', '1x'), ('j_half', '0.5x'), ('j_4', '4x'), ('j_16', '16x')):
        r.append(dict(name=n, cfg=[] if m == '1x' else [f'jp_multiplier = {m}'], args='--scene field --chapter 0 --map 2902',
                      keys=jkeys, jp=m))
    walk = ['30 press right 400', '440 press down 400', '850 press left 400', '1260 press up 400', '1700 press right 400',
            '2110 press down 400', '2520 press left 400', '2930 press up 400', '3400 quit']
    r.append(dict(name='w_on', cfg=[], args='--scene field', keys=walk))
    r.append(dict(name='w_off', cfg=['random_encounters = off'], args='--scene field', keys=walk))
    r.append(dict(name='w_half', cfg=['random_encounters = half'], args='--scene field', keys=walk))  # (T183)
    r.append(dict(name='ev_off', cfg=['random_encounters = off'], args='--scene field --chapter 0 --map 2620 --start-event 3',
                  keys=['600 quit']))
    # The Config: the menu (T26's one column: five down, confirm), L = the last tab (Cheat), Random Encounters right (Off), EXP right x2
    # (4x), AP left x2 (0x), JP left (0.5x), Gil right (2x); a screenshot; Cancel x 2 (config.ini written when the page closes).
    k = ['30 press menu', '64 press down', '69 press down', '74 press down', '79 press down', '84 press down', '94 press confirm',
         '130 press l', '136 press right', '143 press right', '150 press down', '160 press right', '170 press right', '180 press down', '190 press left',
         '200 press left', '210 press down', '220 press left', '230 press down', '240 press right',
         '260 screenshot build/test/t50_cheat_tab.png', '280 press cancel', '300 press cancel', '340 quit']
    r.append(dict(name='cfg_set', cfg=[], args='--scene field --size 1280x800', keys=k))
    r.append(dict(name='cfg_load', cfg='from:cfg_set', args='--scene field --size 1280x800',
                  keys=['30 press menu', '64 press down', '69 press down', '74 press down', '79 press down', '84 press down',
                        '94 press confirm', '130 press l', '150 screenshot build/test/t50_cheat_tab_loaded.png', '170 quit']))
    r.append(dict(name='cfg_small', cfg='from:cfg_set', args='--scene field --size 640x384',
                  keys=['30 press menu', '64 press down', '69 press down', '74 press down', '79 press down', '84 press down',
                        '94 press confirm', '130 press l', '150 press down', '160 screenshot build/test/t50_cheat_tab_640x384.png',
                        '170 quit']))
    return r


def write(d):
    os.makedirs(d, exist_ok=True)
    lines = []
    for v in runs():
        open(f'{d}/{v["name"]}.txt', 'w').write('\n'.join(v['keys']) + '\n')
        sd = f'{d}/save_{v["name"]}'
        os.makedirs(sd, exist_ok=True)
        cfg = v['cfg']
        if isinstance(cfg, str):  # (from:<run>: that run's config.ini, copied by the block before this run)
            lines.append(f'{v["name"]}\t{cfg}\t{v["args"]}')
            continue
        open(f'{sd}/config.ini', 'w').write(''.join(c + '\n' for c in cfg))
        lines.append(f'{v["name"]}\t-\t{v["args"]}')
    open(f'{d}/runs.txt', 'w').write('\n'.join(lines) + '\n')


def read(path):
    try:
        return open(path, encoding='utf-8', errors='replace').read()
    except OSError:
        return ''


def check(d, logdir, prefix=''):
    fails, oks = [], []

    def ok(cond, what):
        (oks if cond else fails).append(what)

    # (the 1x references are always the normal runs': a canary set has only its own runs)
    L = {v['name']: read(f'{logdir}/{"" if v["name"].endswith("_ref") else prefix}{v["name"]}.log') for v in runs()}
    vic = re.compile(r'battle: victory, (\d+) EXP \((\d+) each\), (\d+) gil, (\d+) JP')
    tot = re.compile(r'cheat: battle totals EXP (\d+) -> (\d+) \((\S+)\), gil (\d+) -> (\d+) \((\S+)\), AP (\d+) -> (\d+) \((\S+)\)')
    lv = re.compile(r'battle: Diana LV (\d+) EXP (\d+) ')
    m = vic.search(L['b_ref'])
    ok(m is not None, 'b_ref: victory line')
    if m:
        rexp, rshare, rgil, rap = map(int, m.groups())
        ok((rexp, rshare, rgil) == (114, 57, 62), f'b_ref: 114 EXP (57 each), 62 gil (the original\'s, growth) -- got {rexp} ({rshare}) {rgil}')
        ok('cheat: battle totals' not in L['b_ref'], 'b_ref: 1x writes nothing')
        rl = lv.search(L['b_ref'])
        rlevel = int(rl.group(1)) if rl else 0
        am_ = vic.search(L['a_ref'])
        ok(am_ is not None and int(am_.group(4)) >= 1, f'a_ref: AP handed out ({am_.group(4) if am_ else None})')
        aexp, _, agil, aap = map(int, am_.groups()) if am_ else (0, 0, 0, 0)
        for v in [x for x in runs() if x['name'][:2] in ('b_', 'a_') and x['name'][2:] != 'ref']:
            ref_t = (rexp, rgil, rap) if v['name'][0] == 'b' else (aexp, agil, aap)
            t, lg = tot.search(L[v['name']]), L[v['name']]
            ok(t is not None, f'{v["name"]}: the totals line')
            if not t:
                continue
            e0, e1, em, g0, g1, gm, a0, a1, am = t.groups()
            e0, e1, g0, g1, a0, a1 = map(int, (e0, e1, g0, g1, a0, a1))
            ok((em, gm, am) == (v['exp'], v['gil'], v['ap']), f'{v["name"]}: multipliers {em} {gm} {am}')
            # (the growth battle: its AP total is handed out to nobody -- no member can still gain a job level -- so only EXP / gil)
            n_ = 3 if v['name'][0] == 'a' else 2
            ok((e0, g0, a0)[:n_] == ref_t[:n_], f'{v["name"]}: from = the 1x run\'s totals ({e0} {g0} {a0} = {ref_t[:n_]})')
            a1v = a1 if v['name'][0] == 'a' else rap
            ok((e1, g1, a1) == (scale(e0, em, 9999999), scale(g0, gm, 9999999), scale(a0, am, 999)),
               f'{v["name"]}: EXP {e0}->{e1} {em}, gil {g0}->{g1} {gm}, AP {a0}->{a1} {am}')
            w = vic.search(lg)
            share = max(1, e1 // 2) if e1 >= 1 else 0
            ok(w is not None and tuple(map(int, w.groups())) == (e1, share, g1, a1v),
               f'{v["name"]}: victory {w.groups() if w else None} = ({e1}, {share}, {g1}, {a1v})')
            if v['name'][0] == 'a':
                continue
            dl = lv.search(lg)
            ok(dl is not None and int(dl.group(2)) == share, f'{v["name"]}: Diana holds the share ({dl.group(2) if dl else None} = {share})')
            if dl and em in ('2x', '4x', '8x', '16x'):
                ok(int(dl.group(1)) >= rlevel, f'{v["name"]}: Diana LV {dl.group(1)} >= {rlevel} (b_ref)')
            if dl and em == '0x':
                ok(int(dl.group(1)) == 1 and 'Diana reaches level' not in lg, f'{v["name"]}: no level-up at 0x')
    jp = re.compile(r'cheat: JP member (\d+) \+(-?\d+) -> (\d+)')
    ref = {int(a): (int(b), int(c)) for a, b, c in jp.findall(L['j_ref'])}
    ok(len(ref) == 4 and all(b == 5 for b, _ in ref.values()), f'j_ref: four members +5 ({ref})')
    for n, mm in (('j_half', '0.5x'), ('j_4', '4x'), ('j_16', '16x')):
        got = {int(a): (int(b), int(c)) for a, b, c in jp.findall(L[n])}
        want = {k: (scale(5, mm, 1 << 30), min(255, t - 5 + scale(5, mm, 1 << 30))) for k, (_, t) in ref.items()}
        ok(got == want and len(got) == 4, f'{n}: {got} = {want}')
    on, off = L['w_on'], L['w_off']
    ok('battle: formation' in on and 'audio: se 8' in on, 'w_on: a random battle (SE 8, ENCOUNT)')
    ok('battle: formation' not in off and 'audio: se 8' not in off, 'w_off: no random battle')
    ok('battle: formation' in L['w_half'] and 'cheat: rows encounters half' in L['w_half'], 'w_half: a random battle, the row read back')  # (T183; how often: block t183)
    cells = len(set(re.findall(r'hero at \((\d+,\d+)\)', off)))
    ok(cells >= 20, f'w_off: the hero walked ({cells} cells)')
    ok('battle: formation 136' in L['ev_off'], 'ev_off: the story battle (formation 136) starts with encounters Off')
    cfg = read(f'{d}/save_cfg_set/config.ini')
    want = {'random_encounters': 'off', 'exp_multiplier': '4x', 'ap_multiplier': '0x', 'jp_multiplier': '0.5x', 'gil_multiplier': '2x'}
    got = dict(re.findall(r'^(random_encounters|\w+_multiplier) = (\S+)', cfg, re.M))
    ok(got == want, f'cfg_set: config.ini {got}')
    ok('cheat: rows encounters off, exp 4x, ap 0x, jp 0.5x, gil 2x' in L['cfg_load'], 'cfg_load: the rows read back')
    ok('cheat: rows' not in L['b_ref'], 'defaults: no rows line (On / 1x)')
    mg = re.findall(r'^menu: open \(\d+ members, (\d+) gil\)', L['b_cap'], re.M)
    ok(mg[-1:] == ['99999999'], f'b_cap: the party\'s gil at the original\'s cap after a 16x win ({mg[-1:]})')
    return oks, fails


def main():
    a = sys.argv[1:]
    if not a or a[0] not in ('write', 'check'):
        print(__doc__)
        return 2
    if a[0] == 'write':
        write(a[1])
        return 0
    d, logdir = a[1], a[2]
    if '--expect-fail' in a:
        # (a canary set: these runs, each with its log, must each fail one of its own checks)
        what = a[a.index('--expect-fail') + 1]
        need = {'mult': ['b_0', 'a_3', 'j_4', 'b_4'], 'encounters': ['w_off']}[what]
        missing = [n for n in need if not os.path.getsize(f'{logdir}/canary_{what}_{n}.log') if os.path.exists(f'{logdir}/canary_{what}_{n}.log')]
        missing += [n for n in need if not os.path.exists(f'{logdir}/canary_{what}_{n}.log')]
        if missing:
            print(f'canary {what}: no log for {missing}')
            return 1
        _, fails = check(d, logdir, prefix=f'canary_{what}_')
        caught = [n for n in need if any(f.startswith(n + ':') for f in fails)]
        print(f'canary {what}: {len(caught)} of {len(need)} runs caught ({caught})')
        return 0 if len(caught) == len(need) else 1
    oks, fails = check(d, logdir)
    for o in oks:
        print('ok  ', o)
    for f in fails:
        print('FAIL', f)
    print(f't50: {len(oks)} ok, {len(fails)} failed')
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main())
