#!/usr/bin/env python3
"""PHASE2.md T118 (1) (Milestone 203): the start states that show every chara event of every map at least once.

Reads `ffd --dump-events` (each event line followed by "  hdr <the 0x3f header bytes>") and decodes each CHARA event's six appear
slots exactly as the verified FieldClass::CheckEventAppear (game/field_ref.cpp) reads them from header +9: an enable byte, then
s_AppearIndexMaxs {4, 4, 8, 2, 2, 5} bytes -- two flags (type, word index, wanted bit), a variable (type, index, value, operator), an
item held, a member in the party, the field timer window. Each distinct set of conditions on a map becomes one start state
(--flag / --var / --item / --party); the empty set is the map's plain state. A condition the start options cannot make (the timer
window, a variable compare no value satisfies) is listed with its chara, never guessed.

usage: appear.py <events.txt> [--plan out.txt] [--only CH:MAP,...]
  plan lines: "<ch> <map> <state> <charas> <args...>"; stderr: the counts and the unmakeable conditions
"""
import re
import sys

MAXS = (4, 4, 8, 2, 2, 5)


def s16(b, o):
    v = b[o] << 8 | b[o + 1]
    return v - 0x10000 if v & 0x8000 else v


def s32(b, o):
    v = b[o] << 24 | b[o + 1] << 16 | b[o + 2] << 8 | b[o + 3]
    return v - (1 << 32) if v & 0x80000000 else v


def value_for(value, op):
    """A variable value that passes CheckEventAppear's compare (game/field_ref.cpp Compare), or None."""
    return {0: value, 1: value + 1, 8: value + 1, 2: value + 1, 3: value - 1, 4: value, 5: value,
            6: value if value != 0 else None, 7: value if value != 0 else 1}.get(op)


def conditions(h):
    """-> (args tuple, unmakeable list) for one header."""
    args, bad, off = [], [], 9
    for k in range(6):
        body = off + 1
        if h[off]:
            if k in (0, 1):
                args.append("--flag %d:%d=%d" % (h[body], s16(h, off + 2), 1 if h[off + 4] else 0))
            elif k == 2:
                v = value_for(s32(h, off + 4), h[off + 8])
                if v is None:
                    bad.append("variable %d:%d op %d %d" % (h[body], s16(h, off + 2), h[off + 8], s32(h, off + 4)))
                else:
                    args.append("--var %d:%d=%d" % (h[body], s16(h, off + 2), v))
            elif k == 3:
                args.append("--item %d:1" % s16(h, body))
            elif k == 4:
                args.append("--member %d" % s16(h, body))
            else:
                bad.append("timer %d mode %d" % (s32(h, body), h[off + 5]))
        off = body + MAXS[k]
    return tuple(args), bad


def read(path):
    """-> {(ch, map): [(event id, image, x, y, pattern, header bytes)]} for the chara events."""
    out, last = {}, None
    for line in open(path):
        m = re.match(r"event (\d+) (\d+) (-?\d+) at \((-?\d+),(-?\d+)\) \S+ boot \S+ type (\d+) layer \S+ image (-?\d+)", line)
        if m:
            last = tuple(map(int, m.groups()))
            continue
        if line.startswith("  hdr ") and last is not None:
            h = bytes.fromhex(line.split()[1])
            if last[5] == 0:  # (type 0 = a chara event: EventData::is_chara)
                out.setdefault((last[0], last[1]), []).append((last[2], last[6], last[3], last[4], h[0x35], h))
            last = None
    return out


def plan(events, only=None):
    rows, unmakeable, n = [], [], 0
    for (ch, mp), evs in sorted(events.items()):
        if only and (ch, mp) not in only:
            continue
        states = {}
        for ev, img, x, y, pat, h in evs:
            n += 1
            args, bad = conditions(h)
            if bad:
                unmakeable.append("%d:%d event %d: %s" % (ch, mp, ev, "; ".join(bad)))
            if any(a.startswith("--member") for a in args):
                mem = [int(a.split()[1]) for a in args if a.startswith("--member")]
                args = tuple(a for a in args if not a.startswith("--member")) + ("--party %s" % ",".join(map(str, dict.fromkeys([0] + mem))),)
            states.setdefault(tuple(sorted(set(args))), []).append(ev)
        for i, (args, evs_) in enumerate(sorted(states.items(), key=lambda kv: (len(kv[0]), kv[0]))):
            rows.append((ch, mp, i, evs_, args))
    return rows, unmakeable, n


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 2
    only = None
    if "--only" in argv:
        only = {tuple(map(int, p.split(":"))) for p in argv[argv.index("--only") + 1].split(",")}
    rows, unmakeable, n = plan(read(argv[1]), only)
    out = open(argv[argv.index("--plan") + 1], "w") if "--plan" in argv else sys.stdout
    for ch, mp, i, evs, args in rows:
        out.write("%d %d %d %s %s\n" % (ch, mp, i, ",".join(map(str, evs)), " ".join(args)))
    maps = len({(r[0], r[1]) for r in rows})
    sys.stderr.write("appear: %d chara events on %d maps -> %d start states; %d conditions the options cannot make\n"
                     % (n, maps, len(rows), len(unmakeable)))
    for u in unmakeable[:20]:
        sys.stderr.write("appear:   %s\n" % u)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
