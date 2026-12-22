#!/usr/bin/env python3
"""t55_key_input.py -- T55 (Milestone 170): every "press a button" wait of the scripts ends with the pad.

The event command KEY_INPUT (op 0x67, field_script.cpp: Wait(r, 2, word, ...)) waits until SetTriggerKeyPush @ 0x3c26d0 pushes one of
the bits word & 0xff asks for: bit k is set when GameClass's key word holds any of kKeys[k] (field_trigger.cpp: 0x20004 up, 0x80100
down, 0x10010 left, 0x40040 right, 0x100020 confirm, 0 (never, in the original too), 0x200000, 0x400000). The pad / keyboard feed the
key word through PadWord (game/main_live.cpp). This tool reads both tables from the source, every KEY_INPUT line from the port's
--dump-events file (all chapters, maps and common events), and prints each place with the pad buttons that end it. It fails when a
mask has no bit the pad can send (a wait only a touch could end = a freeze on PC).
  --canary: PadWord without Confirm and the four directions -> must fail.
usage: t55_key_input.py <events dump> [--canary] [--list FILE]
"""
import collections
import re
import sys


def pad_word(canary=False):
    """{button: the key-word bits PadWord sets for it held}"""
    src = open('src/game/main_live.cpp').read()
    body = src[src.index('int32_t PadWord('):]
    body = body[:body.index('\n}\n')]
    out = {}
    for m in re.finditer(r'if \((.*?)\) w \|= (0x[0-9a-f]+);', body):
        cond, bits = m.group(1), int(m.group(2), 16)
        for k in re.findall(r'on\(Key::(\w+)\)', cond):
            out[k] = out.get(k, 0) | bits
    if canary:
        for k in ('Confirm', 'Start', 'Up', 'Down', 'Left', 'Right'):
            out.pop(k, None)
    return out


def key_table():
    src = open('src/game/field_trigger.cpp').read()
    m = re.search(r'constexpr int32_t kKeys\[8\] = \{([^}]*)\}', src)
    return [int(x, 0) for x in m.group(1).split(',')]


def main():
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    canary = '--canary' in sys.argv
    lst = sys.argv[sys.argv.index('--list') + 1] if '--list' in sys.argv else None
    if lst:
        args = [a for a in args if a != lst]
    pad, keys = pad_word(canary), key_table()
    bit_by = {}  # push bit -> the buttons that set it
    for b, word in pad.items():
        for k, kw in enumerate(keys):
            if kw & word:
                bit_by.setdefault(1 << k, []).append(b)
    ev, rows = None, []
    for line in open(args[0], errors='replace'):
        if line.startswith('event '):
            ev = line.split(' at ')[0][6:]
        m = re.match(r'\s+(\d+) KEY_INPUT: (.*)', line)
        if m:
            b = [int(x, 16) for x in m.group(2).split()]
            word = b[0] << 24 | b[1] << 16 | b[2] << 8 | b[3]
            rows.append((ev, int(m.group(1)), word))
    bad, lines = 0, []
    for ev, li, word in rows:
        mask = word & 0xff
        ends = sorted({b for bit, bs in bit_by.items() if bit & mask for b in bs})
        if not ends:
            bad += 1
        lines.append('chapter / map / event %s line %d word 0x%08x mask 0x%02x: %s' % (ev, li, word, mask, ' '.join(ends) or 'NO PAD BUTTON'))
    if lst:
        open(lst, 'w').write('\n'.join(lines) + '\n')
    masks = collections.Counter(w & 0xff for _, _, w in rows)
    print('t55: %d KEY_INPUT places, masks %s; pad bits %s; %d a pad cannot end%s' % (
        len(rows), ' '.join('0x%02x x%d' % kv for kv in sorted(masks.items())),
        ' '.join('0x%02x=%s' % (bit, '/'.join(sorted(bs))) for bit, bs in sorted(bit_by.items())), bad, ' (canary)' if canary else ''))
    for l in lines:
        if 'NO PAD' in l:
            print('FAIL ' + l)
            break
    return 1 if bad or len(rows) != 84 else 0


if __name__ == '__main__':
    sys.exit(main())
