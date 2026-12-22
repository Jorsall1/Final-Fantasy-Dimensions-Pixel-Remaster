#!/usr/bin/env python3
"""check_frames.py -- THE LEFTOVER SWEEP's end check (PHASE2.md B3, Milestone 153): no window, box, banner or backdrop in the old look.

  check_frames.py code                         the code: the old frame drawers are gone (menu::Panel / Pill / Backdrop, FieldMenu::DrawPanel,
                                               the field's gradient MsgWindow, ...), and a gradient fill (render::FillGradient / FillGradientH)
                                               stands only in the files of the screens allowed one (ALLOWED: wipes, the screen filter, fog,
                                               the i-mode sky, the Android screens, the bring-up scene, the old-frame canary), each with its
                                               render::GradientTag
  check_frames.py logs LOG... [--need a,b,..]  the runs (FFD_FRAME_LOG=1): no "frame: gradient:untagged" (a gradient window outside the
                                               allowed scopes = an old frame); every screen of --need drew at least one i-mode box
                                               ("frame: imode <screen> ..."); prints the boxes per screen
  check_frames.py banner LOG... [--views 640x384,640x400,768x432]
                                               every place-name banner ("field: banner box ix iy iw ih ink l t r b view w h"): its letters
                                               centred in the box's inside (3-line frame) both ways: left / right and above / below rooms
                                               equal within 1 i-mode pixel; the views listed were all seen
Canaries (run_tests.sh block leftover): FFD_OLD_FRAME_CANARY=1 (one old gradient window over a menu page) -> `logs` fails;
FFD_BANNER_CANARY=1 (the name 2 i-mode px low) -> `banner` fails."""
import collections, os, re, sys

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
# The old frame code (M153: deleted); none may come back.
GONE = [r"\bmenu::Panel\(", r"\bmenu::Pill\(", r"\bmenu::Backdrop\(", r"\bvoid Panel\(", r"\bvoid Pill\(", r"\bvoid Backdrop\(",
        r"\bDrawPanel\(", r"MsgWindow\(const render::Viewport"]
# The files that may hold a gradient fill: the scope's tag beside it.
ALLOWED = {
    "src/game/field_scene.cpp": "wipe / filter / fog (the verified screen effects)",
    "src/game/main_live.cpp": "wipe / android (the boot, title and error screens: Android's, PHASE2.md section 3)",
    "src/game/imode_field.cpp": "sky (the i-mode field's sky gradient)",
    "src/game/bringup_scene.cpp": "bringup (the pipeline test scene, not the game)",
    "src/game/field_menu.cpp": "the old-frame canary (FFD_OLD_FRAME_CANARY only)",
}
GRAD = re.compile(r"render::FillGradientH?\(")


def code():
    bad = []
    for base, _, files in os.walk(os.path.join(ROOT, "src")):
        for f in files:
            if not f.endswith((".cpp", ".h", ".inc")):
                continue
            path = os.path.join(base, f)
            rel = os.path.relpath(path, ROOT)
            if rel.startswith("src/render/"):
                continue  # (the renderer itself: FillRect is a one-colour FillGradient)
            text = open(path, errors="replace").read()
            for pat in GONE:
                for m in re.finditer(pat, text):
                    bad.append(f"{rel}:{text.count(chr(10), 0, m.start()) + 1}: old frame code '{m.group(0)}'")
            n = len(GRAD.findall(text))
            if n and rel not in ALLOWED:
                bad.append(f"{rel}: {n} gradient fill(s) outside the allowed files (an old window look?)")
            if n and rel in ALLOWED and rel != "src/game/field_menu.cpp" and "GradientTag" not in text:
                bad.append(f"{rel}: gradient fills without a render::GradientTag")
    for b in bad:
        print("FAIL", b)
    print(f"frames code: {len(GONE)} old drawers absent, gradient fills only in {len(ALLOWED)} allowed files: " + ("FAILED" if bad else "passed"))
    return not bad


def logs(paths, need):
    boxes = collections.Counter()
    untagged = []
    tags = collections.Counter()
    for p in paths:
        for line in open(p, errors="replace"):
            if not line.startswith("frame: "):
                continue
            parts = line.split()
            if parts[1] == "imode":
                boxes[parts[2]] += 1
            elif parts[1].startswith("gradient:"):
                tag = parts[1].split(":", 1)[1]
                tags[tag] += 1
                if tag == "untagged":
                    untagged.append(f"{os.path.basename(p)}: {line.strip()}")
    bad = [f"an old frame (a gradient outside the allowed scopes): {u}" for u in untagged[:8]]
    bad += [f"no i-mode box seen on the screen '{s}' (no replay reaches it?)" for s in need if not boxes[s]]
    for b in bad:
        print("FAIL", b)
    print("frames per screen: " + ", ".join(f"{k} {v}" for k, v in sorted(boxes.items())))
    print("allowed gradients: " + ", ".join(f"{k} {v}" for k, v in sorted(tags.items()) if k != "untagged"))
    print(f"frames: {len(paths)} logs, {sum(boxes.values())} i-mode boxes on {len(boxes)} screens, {len(untagged)} old frames: " +
          ("FAILED" if bad else "passed"))
    return not bad


BANNER = re.compile(r'field: banner box (-?\d+) (-?\d+) (\d+) (\d+) ink (-?\d+) (-?\d+) (-?\d+) (-?\d+) view (\d+) (\d+) "(.*)"')


def banner(paths, views):
    seen, bad, n = set(), [], 0
    for p in paths:
        for line in open(p, errors="replace"):
            m = BANNER.search(line)
            if not m:
                continue
            x, y, w, h, l, t, r, b, vw, vh = map(int, m.groups()[:10])
            n += 1
            seen.add(f"{vw}x{vh}")
            left, right = l - (x + 3), (x + w - 4) - r
            above, below = t - (y + 3), (y + h - 4) - b
            ok = abs(left - right) <= 1 and abs(above - below) <= 1 and min(left, right, above, below) >= 0
            # (the box stays centred across the view: its middle within 1 i-mode px of the view's)
            ok = ok and abs((2 * x + w) - vw // 2) <= 2
            if not ok:
                bad.append(f"{os.path.basename(p)}: '{m.group(11)}' at {vw}x{vh}: left {left} right {right} above {above} below {below} (i-mode px)")
    bad += [f"no banner at the view {v}" for v in views if v not in seen]
    if not n:
        bad.append("no banner in the logs")
    for b in bad[:12]:
        print("FAIL", b)
    print(f"banners: {n} drawn, views {' '.join(sorted(seen))}: " + ("FAILED" if bad else "passed"))
    return not bad


def main(argv):
    if not argv or argv[0] not in ("code", "logs", "banner"):
        print(__doc__)
        return 2
    opt = {}
    rest = []
    it = iter(argv[1:])
    for a in it:
        if a in ("--need", "--views"):
            opt[a] = [s for s in next(it).split(",") if s]
        else:
            rest.append(a)
    if argv[0] == "code":
        return 0 if code() else 1
    if argv[0] == "logs":
        return 0 if logs(rest, opt.get("--need", [])) else 1
    return 0 if banner(rest, opt.get("--views", [])) else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
