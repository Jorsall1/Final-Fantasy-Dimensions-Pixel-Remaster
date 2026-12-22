#!/usr/bin/env python3
"""T122 (Milestone 194): every battle line a script shows is drawn whole.

Reads run logs with FFD_T122_LOG=1: "battle: script message W: a|b|c" (the line the script started: ScriptMessage, '|' = its breaks),
"t122: line '...'" (each bottom-window line as drawn, once per change of the page), "battle: top: ..." (the top bar's line) and the
sweep's "sweep: battle C/F" markers. Rules, per started message:
  - shown: drawn in the top bar (op 12: "battle: top:" with the same words) or in the bottom window (op 15): the lines drawn after it,
    before the next message / battle, in their first-seen order, hold exactly its words in its order -- no word cut, none skipped;
  - every drawn line is whole words of the message (a line ending in the middle of a word fails: "cut").
usage: check_t122.py <log>... [--expect-fail] [--min N]   (N: at least N messages checked, 1 by default)
"""
import re
import sys

MSG = re.compile(r'^battle: script message (\d+): (.*)$')
LINE = re.compile(r"^t122: line '(.*)'$")
TOP = re.compile(r'^battle: top: (.*)$')
BATTLE = re.compile(r'^sweep: battle (\d+)/(\d+)$')


def words(s):
    return s.replace('|', ' ').split()


def check(path, bad, seen):
    where, events = '?', []
    for raw in open(path, errors='replace'):
        raw = raw.rstrip('\n')
        if m := BATTLE.match(raw):
            events.append(('battle', '%s/%s' % m.groups()))
        elif m := MSG.match(raw):
            events.append(('msg', (int(m.group(1)), m.group(2))))
        elif m := LINE.match(raw):
            events.append(('line', m.group(1)))
        elif m := TOP.match(raw):
            events.append(('top', m.group(1)))
    battle_start = 0
    for i, (kind, val) in enumerate(events):
        if kind == 'battle':
            where, battle_start = val, i
            continue
        if kind != 'msg':
            continue
        idx, text = val
        want = words(text)
        if not want:
            continue
        # the battle's span: to the next battle marker
        end = next((j for j in range(i + 1, len(events)) if events[j][0] == 'battle'), len(events))
        tops = [v for k, v in events[battle_start:end] if k == 'top']
        if any(words(t) == want for t in tops):
            seen.append((path, where, idx, 'top'))
            continue
        nxt = next((j for j in range(i + 1, end) if events[j][0] == 'msg' and words(events[j][1][1])), end)
        drawn = []
        for k, v in events[i + 1:nxt]:
            if k == 'line' and v not in drawn:
                drawn.append(v)
        got = [w for d in drawn for w in d.split()]
        name = '%s %s msg %d %r' % (path.split('/')[-1], where, idx, text[:40])
        cut = [d for d in drawn if not ' '.join(want).count(' '.join(d.split()))]
        if cut:
            bad.append('%s: a drawn line is not whole words of the message: %r' % (name, cut[0]))
        elif got != want:
            missing = [w for w in want if w not in got][:4]
            bad.append('%s: not drawn whole (drawn %d of %d words; missing %s)' % (name, len(got), len(want), missing))
        else:
            seen.append((path, where, idx, 'bottom'))


def main(argv):
    expect_fail = '--expect-fail' in argv
    least = int(argv[argv.index('--min') + 1]) if '--min' in argv else 1
    logs = [a for k, a in enumerate(argv[1:], 1) if not a.startswith('--') and argv[k - 1] != '--min']
    bad, seen = [], []
    for p in logs:
        check(p, bad, seen)
    for b in bad[:10]:
        print('t122:', b)
    ok = not bad and len(seen) >= least
    tops = len([s for s in seen if s[3] == 'top'])
    print('t122: %d messages drawn whole (%d top, %d bottom) over %d battles, %d not: %s' % (
        len(seen), tops, len(seen) - tops, len({(s[0], s[1]) for s in seen}), len(bad), 'passed' if ok else 'FAILED'))
    if expect_fail:
        print('t122 canary: caught' if not ok else 'FAIL t122 canary: not caught')
        return 0 if not ok else 1
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main(sys.argv))
