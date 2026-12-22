#!/usr/bin/env python3
"""check_t156.py -- T156 (Milestone 217): no pop when a sound is cut (config.ini declick).

Reads the exact mix the device gets (FFD_AUDIO_RAW: raw S16 stereo) and every stop of a sounding voice (FFD_AUDIO_STOPS: "<output frame>
<slot> cut|end <last L> <last R>") and fails when the one-sample step at a stop is larger than the music's own steps around it (1.5 x the
largest step of the 5 ms before and after) + 200. Slots: 0 tune / jingle, 1 / 2 the SE channels, 3 / 4 UI, 5 i-mode's sound.

--against <off.raw>: the same run with declick = off must be the same mix but for the 5 ms after each stop, where every stop of a wave
above 200 differs (so each stop has its ramp, and nothing else changed).

usage: check_t156.py <mix.raw> <stops> [--against <off.raw>] [--need N[:SLOT]]... [--list]
  --need N:SLOT  at least N stops of that slot (N alone: in all) whose last sample was above the limit's 200, else the run shows nothing
"""
import array
import sys

WIN = 220


def main():
    a = sys.argv[1:]
    needs = [a[i + 1] for i in range(len(a) - 1) if a[i] == '--need']
    pcm = array.array('h')
    pcm.frombytes(open(a[0], 'rb').read())
    n = len(pcm) // 2
    stops = [l.split() for l in open(a[1])]
    bad, loud = 0, {}
    for f, slot, kind, l, r in stops:
        f, last = int(f), (int(l), int(r))
        if max(map(abs, last)) > 200:
            loud[slot] = loud.get(slot, 0) + 1
        if not WIN < f < n - WIN:
            continue
        step = worst = -1
        for c in (0, 1):
            d = lambda i: abs(pcm[2 * i + c] - pcm[2 * i - 2 + c])
            around = max(d(i) for i in range(f - WIN + 1, f + WIN) if i != f)
            if step < 0 or d(f) - 1.5 * around > step - worst:
                step, worst = d(f), 1.5 * around
        over = step > worst + 200
        bad += over
        if over or '--list' in a:
            print('%s %.3f s slot %s %s: last sample %d %d, step %d, limit %d' % ('FAIL' if over else 'ok  ', f / 44100, slot, kind, *last,
                                                                             step, worst + 200))
    if '--against' in a:
        off = array.array('h')
        off.frombytes(open(a[a.index('--against') + 1], 'rb').read())
        if len(off) != len(pcm):
            bad += 1
            print('FAIL t156: %d frames with the ramp, %d without' % (n, len(off) // 2))
        diff = sorted({i // 2 for i in range(min(len(off), len(pcm))) if off[i] != pcm[i]}) if off != pcm else []
        tails = [(int(f), int(f) + WIN, max(abs(int(l)), abs(int(r)))) for f, _, _, l, r in stops]
        out = [i for i in diff if not any(b <= i < e for b, e, _ in tails)]
        flat = [b for b, e, v in tails if v > 200 and b < n and not any(b <= i < e for i in diff)]
        bad += bool(out) + len(flat)
        if out: print('FAIL t156: the mix differs outside the stops, first at frame %d' % out[0])
        for b in flat: print('FAIL t156: no ramp at frame %d' % b)
        print('t156: against declick off: %d frames differ, all inside %d ramps' % (len(diff), len(tails)) if not out else 't156: against declick off: differs')
    for w in needs:
        k, _, slot = w.partition(':')
        have = loud.get(slot, 0) if slot else sum(loud.values())
        if have < int(k):
            bad += 1
            print('FAIL t156: %d stops of a sounding wave on slot %s, %s needed' % (have, slot or 'any', k))
    print('t156: %d stops (%s from a sounding wave), %d with a step above the limit' % (len(stops), ' '.join('slot %s x%d' % kv for kv in sorted(loud.items())), bad))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
