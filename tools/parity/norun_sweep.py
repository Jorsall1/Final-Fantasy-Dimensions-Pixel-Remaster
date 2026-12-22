#!/usr/bin/env python3
"""T4 (b) (Milestone 146): every scripted battle the original forbids running from (tools/parity/norun_list.txt, list_norun.py), once,
outside run_tests.sh (CLAUDE.md: big sweeps run alone, in the background).

Each (scenario, formation, flags): the port fights it in its own scenario (--chapter c --battle F, FFD_BATTLE_FLAGS = ENCOUNT's 7th
value, FFD_ORIGINAL=1) with L + R pressed once and held to the end of the run (~90 s: the fight's end or the party's); its battle trace
runs through emu_ticks.py on the original. Pass: "Cannot run!" at most once for the one press (none where the party falls before the
press is taken: the original's own course, compared step by step), the party never runs ("battle: escaped" never logged), every step
equal to the original's (emu_ticks: state, draw state, Rand calls).

usage: norun_sweep.py --ffd <binary> --out <dir> [--jobs N] [--limit N]
"""
import argparse
import concurrent.futures
import os
import re
import subprocess
import sys

import childproc

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SO = ROOT + '/orig/android/lib/arm64-v8a/libjniproxy.so'
OBB = ROOT + '/orig/android/assets/main.obb'
REPLAY = ['300 key l down', '300 key r down', '3000 quit']


def pairs():
    out = []
    for line in open(ROOT + '/tools/parity/norun_list.txt'):
        m = re.search(r'^(\d+) .*formation (\d+) flags (\d+) -> CANNOT RUN', line)
        if m and tuple(map(int, m.groups())) not in out:
            out.append(tuple(map(int, m.groups())))
    return out


def one(ffd, out, c, fm, flags):
    n = f'{out}/nr_{c}_{fm}_{flags}'
    env = dict(os.environ, SDL_VIDEODRIVER='offscreen', FFD_ORIGINAL='1', FFD_BATTLE_FLAGS=str(flags), FFD_BTL_TRACE=n + '.btl',
               FFD_SAVE_DIR=n + '_save', ASAN_OPTIONS='detect_leaks=0')
    os.makedirs(n + '_save', exist_ok=True)
    with open(n + '.log', 'w') as log:
        rc = childproc.run([ffd, '--mute', '--scene', 'field', '--chapter', str(c), '--battle', str(fm), '--size', '640x384', '--replay', out + '/replay.txt'],
                           cwd=ROOT, env=env, stdout=log, stderr=subprocess.STDOUT, timeout=900).returncode
    text = open(n + '.log', errors='replace').read()
    if 'no formation' in text and not os.path.exists(n + '.btl'):  # (LoadFormation finds no record: listed, the fight cannot start)
        return None, f'scenario {c} formation {fm} flags {flags}: no such formation in the scenario\'s form.bin (skipped)'
    msgs = text.count('battle: top: Cannot run!')
    ran = text.count('battle: escaped')
    end = re.findall(r'^battle: end \((\w+)\)', text, re.M)
    emu = childproc.run([sys.executable, ROOT + '/tools/parity/emu_ticks.py', SO, OBB, n + '.btl'], cwd=ROOT, capture_output=True, text=True,
                        env=dict(os.environ, PYTHONPATH=ROOT + '/build/pylib:' + ROOT + '/tools/parity'), timeout=1800)
    last = (emu.stdout.strip().splitlines() or [''])[-1]
    if not os.path.exists(n + '.btl'):
        return False, f'scenario {c} formation {fm} flags {flags}: rc {rc}, no battle trace'
    pressed = any(l.startswith('K ') and l.split()[2] == '1' for l in open(n + '.btl'))
    ok = rc == 0 and msgs <= (1 if pressed else 0) and ran == 0 and emu.returncode == 0 and ' 0 mismatches' in last and 'no formation' not in text
    return ok, f'scenario {c} formation {fm} flags {flags}: press taken {int(pressed)}, rc {rc}, "Cannot run!" x{msgs}, ran {ran}, end {",".join(end) or "-"}; {last}'


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--ffd', default=ROOT + '/build/release/ffd')
    ap.add_argument('--out', default=ROOT + '/build/norun')
    ap.add_argument('--jobs', type=int, default=28)
    ap.add_argument('--limit', type=int)
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    open(a.out + '/replay.txt', 'w').write('\n'.join(REPLAY) + '\n')
    todo = pairs()[:a.limit]
    bad = skip = 0
    with concurrent.futures.ThreadPoolExecutor(a.jobs) as ex, open(a.out + '/report.txt', 'w') as rep:
        for ok, line in ex.map(lambda p: one(a.ffd, a.out, *p), todo):
            skip += ok is None
            bad += ok is False
            rep.write(('ok   ' if ok else 'SKIP ' if ok is None else 'FAIL ') + line + '\n')
            rep.flush()
    shown = sum(1 for l in open(a.out + '/report.txt') if '"Cannot run!" x1' in l)
    print(f'norun_sweep: {len(todo)} battles, {len(todo) - bad - skip} pass, {bad} fail, {skip} skipped; "Cannot run!" shown in {shown} (report {a.out}/report.txt)')
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
