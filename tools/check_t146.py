#!/usr/bin/env python3
"""check_t146.py -- Milestone 209, PHASE2.md T146: FLOAT IS SHOWN IN BATTLE (the user's pick, panel B: raised + i-mode's strip).

Reads FFD_FLOAT_LOG's lines "float <actor> <tick> <+0xb4 word> <raised> <unraised box x0 y0 x1 y1> <drawn box x0 y0 x1 y1> <strip x y>"
(BattleSystem::DrawActorAnime: one per drawn party member and frame; the unraised box = the member's first picture measured without the
raise, nothing drawn; strip -1 -1 = none) and checks every frame against the verified state's word:
  - a member that floats (+0xb4 bit 0x2000, not 0xc0: KO / stone -- i-mode's class c b(Graphics) draws nothing for those) is raised:
    its drawn box = the unraised box 8 Android px (4 i-mode px) higher, same x and size;
  - its strip (i-mode's btl_system 16,51) lies at the unraised box's left, its bottom - 6 (3 i-mode px), as i-mode's code places it;
  - a member that does not float: not raised, no strip;
  - --need A[,A..]: those actors are seen floating AND (with --need-change) both floating and not in one run (gained / lost mid-battle);
  - --off: the setting is off (FFD_ORIGINAL): no member raised, no strip, whatever the word.
  - --mirrored 0|1 (T161, with FFD_T160_LOG=1's "t160 actor" lines, printed just before the float line): the battle is drawn mirrored (a
    back attack) or not, the member's box holds its drawn anchor, the anchor is on the member's side of the screen's middle (right; left
    when mirrored) and so is the whole strip, inside the member's box.
usage: check_t146.py <log> [--need 0,2] [--change 1] [--mirrored 0|1] [--off] [--expect-fail]
"""
import sys

MIDDLE = 384 * 16 / 9 / 2  # (the screen's middle at 1280 x 720, in Android px)


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 2
    args = argv[2:]
    expect_fail, off = "--expect-fail" in args, "--off" in args
    need = change = set()
    if "--need" in args:
        need = {int(x) for x in args[args.index("--need") + 1].split(",") if x}
    if "--change" in args:
        change = {int(x) for x in args[args.index("--change") + 1].split(",") if x}
    mirrored = int(args[args.index("--mirrored") + 1]) if "--mirrored" in args else None
    bad, n, seen_on, seen_off, actor, sides = [], 0, set(), set(), None, 0
    for line in open(argv[1], errors="replace"):
        w = line.split()
        if len(w) == 17 and w[:2] == ["t160", "actor"]:
            actor = w
        if len(w) != 15 or w[0] != "float":
            continue
        n += 1
        k, t, word, raised = int(w[1]), int(w[2]), int(w[3], 0), int(w[4])
        u, d, s = [float(x) for x in w[5:9]], [float(x) for x in w[9:13]], [float(x) for x in w[13:15]]
        want = not off and bool(word & 0x2000) and not (word & 0xc0)
        (seen_on if want else seen_off).add(k)
        where = "actor %d tick %d" % (k, t)
        if raised != want:
            bad.append("%s: raised %d, the state says %d (word 0x%x)" % (where, raised, want, word))
            continue
        if want:
            if abs(d[0] - u[0]) > .01 or abs(d[2] - u[2]) > .01 or abs(d[1] - (u[1] - 8)) > .01 or abs(d[3] - (u[3] - 8)) > .01:
                bad.append("%s: drawn %s, want the unraised %s 8 px higher" % (where, d, u))
            if abs(s[0] - u[0]) > .5 or abs(s[1] - (u[3] - 6)) > .5:
                bad.append("%s: strip at %s, want (%.1f, %.1f) (the box's left, bottom - 3 i-mode px)" % (where, s, u[0], u[3] - 6))
            if mirrored is not None:
                if not actor or actor[2:4] != [w[2], w[1]]:
                    bad.append("%s: no t160 actor line (FFD_T160_LOG?)" % where)
                    continue
                sides += 1
                px, mir, mid = float(actor[8]), int(actor[14]), MIDDLE
                if mir != mirrored:
                    bad.append("%s: mirrored %d, want %d" % (where, mir, mirrored))
                if (px < mid) != bool(mirrored):
                    bad.append("%s: the member's anchor %.1f on the wrong side of %.1f" % (where, px, mid))
                if s[0] < u[0] - .5 or s[0] + 32 > max(u[2], u[0] + 32) + .5 or not (s[0] + 32 < mid if mirrored else s[0] > mid):
                    bad.append("%s: the strip at %.1f, the member's box %.1f..%.1f (mirrored %d)" % (where, s[0], u[0], u[2], mirrored))
        else:
            if d != u:
                bad.append("%s: drawn %s, unraised %s: moved without Float" % (where, d, u))
            if s != [-1.0, -1.0]:
                bad.append("%s: a strip at %s without Float" % (where, s))
    if n == 0:
        bad.append("no float line (FFD_FLOAT_LOG?)")
    if mirrored is not None and not sides:
        bad.append("no floating member's side checked")
    for k in sorted(need - seen_on):
        bad.append("actor %d never floats in this run" % k)
    for k in sorted(change - (seen_on & seen_off)):
        bad.append("actor %d does not both float and not float in this run (Float gained / lost)" % k)
    for b in bad[:12]:
        print("  " + b)
    print("check_t146: %d member frames, floating %s; %d wrong" % (n, sorted(seen_on), len(bad)))
    if expect_fail:
        return 0 if bad else 1
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
