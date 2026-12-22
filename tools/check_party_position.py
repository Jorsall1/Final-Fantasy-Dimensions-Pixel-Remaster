#!/usr/bin/env python3
"""PHASE2.md T49 (Milestone 160): the Party Position setting (config.ini party_position = new / original; presentation only).

Block t49's runs in <dir> (t36_a's attack battle, its replay, seed and config): t49_original / t49_new / t49_default (no row) /
t49_canary (Original with FFD_T49_CANARY=shift), each with .log, .btl (FFD_BTL_TRACE) and .t36 (FFD_T36_LOG); t36_attack_0.* is
t36_a's run with the shift off (FFD_T36=0, the verified places). Checked:
  1. Original: the log says "party position original, shift 0.00"; every frame's offset 0; the draws (owner, kind, anchor, shift) equal
     t36_attack_0's one for one; the battle trace equals t36_attack_0's byte for byte (the logic unchanged).
  2. New and the default (no row): "party position new, shift > 0"; the frames' offsets > 0 (a back attack excepted, none here); the
     battle trace equal to Original's (the setting never touches the logic).
--canary: check t49_canary as Original (must fail). Exit 1 on any failure.
"""
import re
import sys
from pathlib import Path


def t36(path):
    frames, draws = [], []
    for line in Path(path).read_text().splitlines():
        p = line.split()
        if p and p[0] == 'f':
            frames.append(float(p[2]))
        elif p and p[0] == 'd':
            draws.append(tuple(p[1:]))
    return frames, draws


def main(argv):
    canary = '--canary' in argv
    d = Path([a for a in argv if not a.startswith('--')][0])
    bad = []
    orig = 't49_canary' if canary else 't49_original'
    base_btl = (d / 't36_attack_0.btl').read_bytes()
    base_f, base_d = t36(d / 't36_attack_0.t36')
    for name, want in ((orig, 'original'), ('t49_new', 'new'), ('t49_default', 'new')):
        if canary and name != orig:
            continue
        log = (d / f'{name}.log').read_text(errors='replace')
        pos = re.findall(r'^t49: party position (\w+), shift ([\d.]+)', log, re.M)
        frames, draws = t36(d / f'{name}.t36')
        btl = (d / f'{name}.btl').read_bytes()
        if not pos or any(w != want for w, _ in pos):
            bad.append(f'{name}: the log says {pos or "nothing"}, want {want}')
        if not frames:
            bad.append(f'{name}: no frames drawn')
        if btl != base_btl:
            bad.append(f'{name}: the battle trace differs from the run with the shift off')
        if want == 'original':
            if any(float(x) != 0 for _, x in pos) or any(o != 0 for o in frames):
                bad.append(f'{name}: Original shifted (offsets {sorted(set(frames))[-3:]})')
            if draws != base_d:
                bad.append(f'{name}: {sum(a != b for a, b in zip(draws, base_d)) + abs(len(draws) - len(base_d))} draws differ from the verified places')
            print(f'{"ok  " if not bad else "FAIL"} t49 {name}: {len(frames)} frames, {len(draws)} draws, offset 0, trace equal')
        else:
            if not all(o > 0 for o in frames) or not all(float(x) > 0 for _, x in pos):
                bad.append(f'{name}: New not shifted (offsets {sorted(set(frames))[:3]})')
            print(f'{"ok  " if not bad else "FAIL"} t49 {name}: {len(frames)} frames, offset {sorted(set(frames))[-1] if frames else "-"}, trace equal')
    for b in bad:
        print('FAIL', b)
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
