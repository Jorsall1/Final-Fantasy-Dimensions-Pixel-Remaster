#!/usr/bin/env python3
"""check_mfi.py -- T145 (Milestone 205): the port's MFi reader (ffd --mfi-check: "mfi: E <tick> <track> <channel> <kind> a b c d"
lines and the totals) against this script's own reading of the same file (snd.dat 2:8 taken straight from the .sp by
tools/imode_snd/extract_snd.py), event by event: kinds, ticks, channels, values; every byte consumed; each track's end = the sum
of its deltas; the notes end inside the song. --canary: one event of the port's list changed -> must be caught (exit 0 when caught).

  check_mfi.py <ffd --mfi-check log> [--canary]
"""
import os, struct, sys

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))) + '/imode_snd')
import extract_snd  # noqa: E402

OCT = [0, 1, -2, -1]
TB = [6, 12, 24, 48, 96, 192, 384, 0, 15, 30, 60, 120, 240, 480, 960, 0]
EXT = {0xe0: 'program', 0xe1: 'bank', 0xe2: 'volume', 0xe3: 'pan', 0xe4: 'bend', 0xe7: 'bend range', 0xe8: 'fine bend',
       0xe9: 'fine bend'}


def read(d):
    assert d[:4] == b'melo' and struct.unpack('>I', d[4:8])[0] + 8 == len(d)
    hl, = struct.unpack('>H', d[8:10])
    ntr, p, note4 = d[12], 13, False
    while p < 10 + hl:
        tag, n = d[p:p + 4], struct.unpack('>H', d[p + 4:p + 6])[0]
        if tag == b'note': note4 = struct.unpack('>H', d[p + 6:p + 8])[0] == 1
        p += 6 + n
    ev, ends, notes_end = [], [], 0
    for t in range(ntr):
        assert d[p:p + 4] == b'trac'
        n, = struct.unpack('>I', d[p + 4:p + 8])
        tr, i, tick = d[p + 8:p + 8 + n], 0, 0
        while i < len(tr):
            tick += tr[i]
            st = tr[i + 1]
            if st & 0x3f != 0x3f:
                key, gate, vel, o = 45 + (st & 0x3f), tr[i + 2], 63, 0
                if note4:
                    vel, o = tr[i + 3] >> 2, OCT[tr[i + 3] & 3]
                ev.append((tick, t, t * 4 + (st >> 6), 'note', key + 12 * o, gate, vel, o))
                notes_end = max(notes_end, tick + gate)
                i += 4 if note4 else 3
                continue
            assert st == 0xff, 'status %02x' % st
            x, v = tr[i + 2], tr[i + 3]
            if x == 0xb0: ev.append((tick, t, 0, 'master volume', v, 0, 0, 0))
            elif x & 0xf0 == 0xc0: ev.append((tick, t, 0, 'tempo', TB[x & 15], v, 0, 0))
            elif x == 0xdf: ev.append((tick, t, 0, 'end of track', v, 0, 0, 0))
            else: ev.append((tick, t, t * 4 + (v >> 6), EXT[x], v & 63, 0, 0, 0))
            i += 4
        ends.append(tick)
        p += 8 + n
    assert p == len(d)
    return ev, ends, notes_end


def main():
    log, canary = sys.argv[1], '--canary' in sys.argv[2:]
    lines = open(log, errors='replace').read().splitlines()
    port = []
    for l in lines:
        if l.startswith('mfi: E '):
            f = l[7:].split(' ')
            nums = f[3:]
            kind = ' '.join(x for x in nums if not x.lstrip('-').isdigit())
            vals = [int(x) for x in nums if x.lstrip('-').isdigit()]
            port.append((int(f[0]), int(f[1]), int(f[2]), kind, *vals))
    if canary and port:
        k = len(port) // 2
        port[k] = port[k][:4] + (port[k][4] + 1,) + port[k][5:]
    _, mld = extract_snd.snd_dat(next(sp for _, sp in extract_snd.builds() if 'Gladiator' in sp))
    ev, ends, notes_end = read(mld)
    bad = [f'event {i}: port {a} / file {b}' for i, (a, b) in enumerate(zip(port, ev)) if a != b]
    if len(port) != len(ev): bad.append(f'{len(port)} events in the port, {len(ev)} in the file')
    tot = next((l for l in lines if l.startswith('mfi: file ')), '')
    want = f'mfi: file {len(mld)} bytes, read {len(mld)}; version 0500; {len(ends)} tracks, ends {" ".join(map(str, ends))}; ' \
           f'length {max(ends)} ticks, the notes end at {notes_end}'
    if tot != want: bad.append(f'totals: "{tot}" want "{want}"')
    if notes_end > max(ends): bad.append('the notes run past the song')
    if not any(l.startswith('mfi: rendered ') and not l.endswith(' peak 0') for l in lines): bad.append('nothing rendered')
    for b in bad[:8]: print('t145 mfi:', b)
    if canary:
        print('t145 mfi canary', 'caught' if bad else 'NOT caught')
        return 0 if bad else 1
    print(f't145 mfi: {len(ev)} events, {len(mld)} bytes, {len(ends)} tracks, length {max(ends)} ticks, notes end {notes_end}: '
          + ('ok' if not bad else 'FAIL'))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
