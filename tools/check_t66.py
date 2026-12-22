#!/usr/bin/env python3
"""check_t66.py -- PHASE2.md T66 (a) (Milestone 175): every page's member picture = the current job's look battle draws.

  check_t66.py LOG [LOG ...] [--min N] [--expect-fail]
      LOG = FFD_LOOK_LOG (game/job_looks.h): "look <page> <member> <image> <palette> <file>".
        battle            the verified ReadBtlPlayerModel's load (SetBtlPlayerModel passes job on): the reference, per member
        menu / status / shop / save_file / save_row      a page's picture (config.ini menu_looks = job, the default)
        <page>_change     the same page with the top page's Change on: the walking look (not compared with battle)
        portrait          the file a picture (image, palette) is drawn from on the pages ("member" = image * 1000 + palette)
      Gates, per log: every page line of a member battle drew has battle's (image, palette); every (image, palette) both battle and a page
      drew comes from the same i-mode file; at least N (default 1) page lines compared. Exit 1 on any failure.
      --expect-fail: exit 0 only when some gate fails (the canaries: FFD_T66_CANARY=walk draws the walking look on the pages)."""
import os, sys


def check(path, need):
    battle, pages, files, bad = {}, [], {}, []
    for line in open(path, errors="replace"):
        p = line.split()
        if len(p) != 6 or p[0] != "look":
            continue
        page, member, image, pal, f = p[1], int(p[2]), int(p[3]), int(p[4]), p[5]
        if page == "battle":
            battle[member] = (image, pal)
            files.setdefault(("battle", image, pal), f)
        elif page == "portrait":
            files.setdefault(("page", image, pal), f)
        elif not page.endswith("_change"):
            pages.append((page, member, image, pal))
    n = 0
    for page, member, image, pal in pages:
        if member not in battle:
            continue
        n += 1
        if (image, pal) != battle[member]:
            bad.append("%s: %s member %d drew %d/%d, battle %d/%d" % (path, page, member, image, pal, *battle[member]))
    for (kind, image, pal), f in files.items():
        if kind == "battle" and ("page", image, pal) in files and files[("page", image, pal)] != f:
            bad.append("%s: picture %d/%d: battle %s, pages %s" % (path, image, pal, f, files[("page", image, pal)]))
    if n < need:
        bad.append("%s: %d page pictures compared (need %d)" % (path, n, need))
    return n, len(battle), bad


def main(argv):
    logs = [a for a in argv[1:] if not a.startswith("--")]
    need = 1
    if "--min" in argv:
        need = int(argv[argv.index("--min") + 1])
        logs = [a for a in logs if a != str(need)]
    if not logs:
        print(__doc__)
        return 2
    total, failed = 0, []
    for path in logs:
        if not os.path.exists(path):
            failed.append("%s: missing" % path)
            continue
        n, members, bad = check(path, need)
        total += n
        failed += bad
        print("t66: %s: %d members in battle, %d page pictures compared, %d failures" % (os.path.basename(path), members, n, len(bad)))
    for b in failed[:40]:
        print("FAIL t66: " + b)
    ok = not failed
    print("t66: %d logs, %d page pictures compared: %s" % (len(logs), total, "passed" if ok else "FAILED"))
    if "--expect-fail" in argv:
        return 0 if not ok else 1
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
