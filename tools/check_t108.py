#!/usr/bin/env python3
"""check_t108.py -- no black frame between menu pages (PHASE2.md T108 / T113 (a), Milestone 182).

Reads FFD_COVER_LOG frame logs ("<tick> <fraction> <brightness> <spread> ... menu:<what>:<fade>" while the field's menu is open: what =
page<N> / config / save / none, fade = DrawMenu's fade level 0..5, game/field_menu.cpp CoverText). A frame of the open menu that is ONE
colour all over (spread <= 6) and dark (brightness < 2) while the menu's own fade is not full (level < 5) is a black flash: neither page
was drawn. A frame of page 8 / 10 (Config / Save, the port's own screens) drawn as a page = the hand-over frame of neither page (the
top page without its place window, M182). Also lists the pages seen (every hand-over of the route must be reached: --need page3,page1,...).

usage: check_t108.py [--expect-fail] [--need a,b,...] <cover log> ...   exit 1 on a flash (--expect-fail, the canary: exit 1 when none)
"""
import sys


def scan(path):
    seen, bad, frames = [], [], 0
    for line in open(path, errors="replace"):
        w = line.split()
        if len(w) < 5 or not line.endswith("\n"):
            continue
        menu = next((x for x in w if x.startswith("menu:")), None)
        if menu is None:
            continue
        frames += 1
        _, what, fade = menu.split(":")
        if not seen or seen[-1] != what:
            seen.append(what)
        if int(w[3]) <= 6 and float(w[2]) < 2.0 and int(fade) < 5:
            bad.append("%s.%s %s" % (w[0], w[1][2:], what))
        elif what in ("page8", "page10"):  # (Config's / Save's own screens: the page word drawn without them = a half page)
            bad.append("%s.%s %s (half)" % (w[0], w[1][2:], what))
    return frames, seen, bad


def main():
    argv = sys.argv[1:]
    expect = "--expect-fail" in argv
    need = set()
    if "--need" in argv:
        need = set(argv[argv.index("--need") + 1].split(","))
    paths = [a for k, a in enumerate(argv) if not a.startswith("--") and (k == 0 or argv[k - 1] != "--need")]
    total, frames, pages = 0, 0, set()
    for p in paths:
        n, seen, bad = scan(p)
        frames += n
        pages |= set(seen)
        total += len(bad)
        if bad and not expect:
            print("t108: %s: %d black menu frames, first %s (pages %s)" % (p.rsplit("/", 1)[-1], len(bad), ", ".join(bad[:4]), " ".join(seen)[:300]))
    missing = need - pages
    print("check_t108: %d logs, %d menu frames, pages %s, %d black frames%s" % (
        len(paths), frames, ",".join(sorted(pages)), total, (", MISSING " + ",".join(sorted(missing))) if missing else ""))
    if missing or frames == 0:
        return 1
    return (total == 0) if expect else (total > 0)


if __name__ == "__main__":
    sys.exit(int(main()))
