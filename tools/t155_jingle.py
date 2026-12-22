#!/usr/bin/env python3
"""t155_jingle.py -- T155 (Milestone 217): a message's letters go on while a jingle holds the scene (SOUND_WAIT 1, MoveScenePause).

Lists every event of the scripts (--dump-events) that waits for a sound with the main scene stopped (SOUND_WAIT 01) after a MESSAGE,
starts each one in the live game (--start-event, Message Text Fast, Confirm pressed every 14 frames) and reads its log (FFD_TYPE_LOG):
  - a page open in the pause types one letter a tick, without a gap, to its last letter or to the pause's end;
  - no key acts in the pause: no page completed by a key between two of its ticks;
  - --expect frozen (FFD_T155_CANARY=frozen): fails unless no run typed in the pause.
usage: t155_jingle.py <ffd> <events dump> <out dir> [--shard i/n] [--every k] [--only c:m:e,...] [--jobs n] [--frames n] [--first f]
  --first: the first Confirm's frame (another place against the page's opening); --only: these events (the misses again, longer)
"""
import concurrent.futures
import os
import re
import sys

sys.path.insert(0, os.path.join(os.path.dirname(__file__), 'parity'))
import childproc  # noqa: E402


def events(dump):
    out, ev, msg = [], None, False
    for line in open(dump, errors='replace'):
        if line.startswith('event '):
            ev, msg = tuple(map(int, line.split()[1:4])), False
        m = re.match(r'\s+(\d+) (\w+): ?(.*)', line)
        if not m:
            continue
        if m[2] == 'MESSAGE':
            msg = True
        if m[2] == 'SOUND_WAIT' and msg and m[3].split()[0] == '01' and ev not in out:
            out.append(ev)
    return out


def read(log):
    """-> (pause ticks typed, pages typed whole in a pause, faults)"""
    n = whole = 0
    bad, last, page = [], None, ''
    for l in open(log, errors='replace'):
        if l.startswith('message: typing page'):
            last, page = None, l.strip()
        elif m := re.match(r'message: typed (\d+)/(\d+) tick (\d+)( pause)?$', l):
            k, total, tick, pause = int(m[1]), int(m[2]), int(m[3]), bool(m[4])
            if last and pause and (k != last[0] + 1 or tick != last[1] + 1):
                bad.append('%s: letter %d at tick %d after %d at %d' % (page, k, tick, *last[:2]))
            if last and last[2] and not pause and tick != last[1] + 1:
                bad.append('%s: %d ticks held after the pause' % (page, tick - last[1] - 1))
            n += pause
            whole += pause and k == total
            last = (k, tick, pause)
        elif l.startswith('message: page completed by a key'):
            last = None
    return n, whole, bad


def main():
    a = sys.argv[1:]
    opt = lambda k, d: a[a.index(k) + 1] if k in a else d
    ffd, dump, out = a[:3]
    evs = events(dump)
    total = len(evs)
    i, n = map(int, opt('--shard', '0/1').split('/'))
    evs = evs[i::n][::int(opt('--every', '1'))]
    if '--only' in a:
        evs = [e for e in events(dump) if '%d:%d:%d' % e in opt('--only', '').split(',')]
    first = int(opt('--first', '21'))
    frames = int(opt('--frames', '2400'))
    os.makedirs(out, exist_ok=True)
    script = os.path.join(out, 'keys_%d.txt' % i)
    with open(script, 'w') as f:
        f.write(''.join('%d press confirm\n' % k for k in range(first, frames, 14)) + '%d quit\n' % frames)

    def one(ev):
        log = os.path.join(out, 'ev_%d_%d_%d.log' % ev)
        env = dict(os.environ, FFD_ORIGINAL='', FFD_TYPE_LOG='1', FFD_SAVE_DIR=os.path.abspath(os.path.join(out, 'save')), SDL_VIDEODRIVER='offscreen')
        with open(log, 'w') as f:
            rc = childproc.run([ffd, '--scene', 'field', '--chapter', str(ev[0]), '--map', str(ev[1]), '--start-event', str(ev[2]),
                                '--no-encounters', '--mute', '--replay', script], stdout=f, stderr=f, env=env).returncode
        return ev, rc, read(log)

    bad = typed = whole = 0
    none = []
    with concurrent.futures.ThreadPoolExecutor(int(opt('--jobs', '4'))) as ex:
        for ev, rc, (p, w, faults) in ex.map(one, evs):
            typed += p > 0
            whole += w > 0
            if not p:
                none.append('%d:%d:%d' % ev)
            if rc or faults:
                bad += 1
                print('FAIL t155 %d:%d:%d: exit %d %s' % (*ev, rc, faults[:2]))
    if opt('--expect', '') == 'frozen':
        print('t155 canary: %d of %d events typed in the pause' % (typed, len(evs)))
        return 1 if typed == 0 else 0
    print('t155: %d of the scripts\' %d jingle waits with a message; %d run: %d typed in the pause, %d to the last letter there, %d faults; '
          'no page open in its pause: %s' % (len(evs), total, len(evs), typed, whole, bad, ' '.join(none) or 'none'))
    need = int(opt('--need', '1'))
    if typed < need:
        print('FAIL t155: %d typed, %d needed' % (typed, need))
    return 1 if bad or typed < need else 0


if __name__ == '__main__':
    sys.exit(main())
