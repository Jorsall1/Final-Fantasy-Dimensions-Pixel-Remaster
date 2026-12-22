#!/usr/bin/env python3
"""check_t89b.py -- T89 (b) (Milestone 180): every field screen effect drawn on the original's ticks, measured on the frames.

  check_t89b.py fill COVER HZ [--flash RRGGBB N] [--fade RRGGBB]
      COVER: a run's FFD_COVER_LOG with FFD_FLASH_LOG=1 (each frame: tick, fraction, the frame's mean, spread, the main mode, the field's
      CoverState: c18 c20 loads map, the fade block's state type mode colour counter length flash-counter, the flags, then this frame's
      full-screen fills "kind:rrggbbaa,alpha*255,mean before,mean after" -- render::FrameCover around each fill).
      Checks, every frame: each fill changes the frame as the blend says (after = before * (1 - a) + the colour's mean * a, within 1 + 1 %);
      a frame without a window / menu ends as its last fill left it (nothing drawn over the fill); every tick with a fill has it on all of
      its HZ / 30 frames (none dropped, 240 Hz too).
      --flash: at least N ticks whose frames are filled with the colour at full alpha and show it (the frame's mean = the colour's).
      --fade: a fill of the colour that rises to full alpha and falls back (out and in), each frame's alpha moving one way per phase.
  check_t89b.py palette COVER TRACE
      TRACE: the same run's FFD_FIELD_TRACE (its palette part "slot:records.colours"; emu_fieldtick compares it with the original).
      The original's PALETTE change shows at once after its length (PaletteSync; palette_ctrl.h): on each tick where the slots'
      colours change, the frame's mean jumps (>= 10), and from the first tick the records changed until then it stays (within 1).
The fills / colours themselves come from the fade block and the palette records, which emu_fieldtick compares with the original tick
by tick (the trace's "fade:" and palette parts). Canaries: FFD_T89B_CANARY=fill (no fill drawn), =palette (the old colours kept)."""
import collections
import re
import sys


def frames(path):
    for line in open(path, errors="replace"):
        w = line.split()
        if len(w) < 17 or not line.endswith("\n") or w[2] == "-1":
            continue
        fills = []
        for tok in w[17:]:
            k, _, v = tok.partition(":")
            p = v.split(",")
            if len(p) == 4:
                fills.append((k, p[0], float(p[1]), float(p[2]), float(p[3])))
        yield {"tick": int(w[0]), "frac": float(w[1]), "mean": float(w[2]), "flags": w[16], "fills": fills}


def lum(colour):
    c = int(colour, 16)
    return ((c >> 24) + ((c >> 16) & 0xff) + ((c >> 8) & 0xff)) / 3.0


def check_fill(argv):
    cover, hz = argv[0], int(argv[1])
    flash = fade = None
    if "--flash" in argv:
        i = argv.index("--flash")
        flash = (argv[i + 1].lower(), int(argv[i + 2]))
    if "--fade" in argv:
        fade = argv[argv.index("--fade") + 1].lower()
    per = hz // 30
    fs = list(frames(cover))
    bad, nfill = [], 0
    by_tick = collections.defaultdict(list)
    for f in fs:
        by_tick[f["tick"]].append(f)
        for k, c, a, before, after in f["fills"]:
            if k == "wipe":
                continue
            nfill += 1
            want = before * (1 - a / 255.0) + lum(c) * a / 255.0
            if abs(after - want) > 1.0 + 0.01 * before:
                bad.append("tick %d %.3f: %s %s alpha %.1f: mean %.2f -> %.2f, want %.2f" % (f["tick"], f["frac"], k, c, a, before, after, want))
        last = [x for x in f["fills"] if x[0] != "wipe"]
        if last and not any(ch in f["flags"] for ch in "wm") and abs(f["mean"] - last[-1][4]) > 1.5:
            bad.append("tick %d %.3f: the frame ends at %.2f, its fill left %.2f (drawn over)" % (f["tick"], f["frac"], f["mean"], last[-1][4]))
    ticks = sorted(by_tick)
    for t in ticks[1:-1]:
        n = sum(1 for f in by_tick[t] if any(x[0] != "wipe" for x in f["fills"]))
        if n and (n != len(by_tick[t]) or len(by_tick[t]) != per):
            bad.append("tick %d: a fill on %d of %d frames, want all %d" % (t, n, len(by_tick[t]), per))
    note = ""
    if flash:
        col, need = flash
        got = [t for t in ticks if by_tick[t] and all(any(x[1].startswith(col) and x[2] >= 254.5 for x in f["fills"]) and
                                                      abs(f["mean"] - lum(col + "ff")) <= 1.5 for f in by_tick[t])]
        note += ", flash %s on ticks %s" % (col, " ".join(map(str, got)))
        if len(got) < need:
            bad.append("flash %s shown on %d ticks, want >= %d" % (col, len(got), need))
    if fade:
        al = [max((x[2] for x in f["fills"] if x[1].startswith(fade)), default=None) for f in fs]
        seq = [a for a in al if a is not None]
        top = max(seq, default=0)
        if top < 254.5:
            bad.append("fade %s: never reaches full alpha (top %.1f)" % (fade, top))
        else:
            # each span at full alpha with the frames before (rising) and after (falling) it: one way each, frame by frame
            spans, run, i = [], al, 0
            while i < len(run):
                if run[i] is not None and run[i] >= 254.5:
                    j = i
                    while j + 1 < len(run) and run[j + 1] is not None and run[j + 1] >= 254.5:
                        j += 1
                    k0, k1 = i, j
                    while k0 > 0 and run[k0 - 1] is not None:
                        k0 -= 1
                    while k1 + 1 < len(run) and run[k1 + 1] is not None:
                        k1 += 1
                    spans.append((run[k0:i + 1], j - i + 1, run[j:k1 + 1]))
                    i = k1 + 1
                else:
                    i += 1
            whole = [(u, n, d) for u, n, d in spans if len(u) >= 3 and len(d) >= 3]
            for u, n, d in spans:
                if any(b < a - 0.01 for a, b in zip(u, u[1:])) or any(b > a + 0.01 for a, b in zip(d, d[1:])):
                    bad.append("fade %s: the alpha turns back inside a phase" % fade)
            if not whole:
                bad.append("fade %s: no fade out and in (%s)" % (fade, " ".join("%d/%d/%d" % (len(u), n, len(d)) for u, n, d in spans)))
            note += ", fade %s: %s frames out / at full / in" % (fade, " ".join("%d/%d/%d" % (len(u), n, len(d)) for u, n, d in whole))
    for b in bad[:12]:
        print("FAIL t89b: " + b)
    print("t89b fill %s: %d frames, %d fills at %d Hz%s: %s" % (cover.split("/")[-1], len(fs), nfill, hz, note,
                                                                 "%d FAILED" % len(bad) if bad else "passed"))
    return 1 if bad else 0


def check_palette(argv):
    cover, trace = argv[0], argv[1]
    rec, col = {}, {}
    pat = re.compile(r"^(\d+):([0-9a-f]{8})\.([0-9a-f]{8})$")
    for line in open(trace, errors="replace"):
        if not line.startswith("T "):
            continue
        t = int(line.split()[1])
        toks = [m.groups() for m in map(pat.match, line.split()) if m]
        rec[t] = tuple((s, r) for s, r, _ in toks)
        col[t] = frozenset(c for _, _, c in toks)  # (the colours shown; a slot joining with the same colours changes nothing)
    means, quiet = collections.defaultdict(list), set()
    for f in frames(cover):
        means[f["tick"]].append(f["mean"])
        if any(ch in f["flags"] for ch in "wm"):
            quiet.add(f["tick"])  # (a window or the menu changes the frame too: such ticks are not measured)
    ticks = sorted(t for t in col if t - 1 in col and t in means and t - 1 in means)
    changes = [t for t in ticks if col[t] != col[t - 1] and t not in quiet and t - 1 not in quiet]
    bad = []
    for t in changes:
        start = t
        while start - 1 in rec and start - 2 in rec and rec[start - 1] != rec[start - 2] and col[start - 1] == col[t - 1]:
            start -= 1
        jump = abs(sum(means[t]) / len(means[t]) - sum(means[t - 1]) / len(means[t - 1]))
        held = [m for u in range(start, t) if u not in quiet for m in means.get(u, [])]
        spread = max(held) - min(held) if held else 0
        print("t89b palette: colours change on tick %d (records from tick %d): the frame's mean jumps %.2f, %.2f before" % (t, start, jump, spread))
        if jump < 10:
            bad.append("tick %d: the colours changed and the frame did not (%.2f)" % (t, jump))
        if spread > 1.0:
            bad.append("ticks %d..%d: the frame changed before the colours did (%.2f)" % (start, t - 1, spread))
    if not changes:
        bad.append("no palette colour change in the trace")
    for b in bad:
        print("FAIL t89b: " + b)
    print("t89b palette %s: %d colour changes: %s" % (cover.split("/")[-1], len(changes), "FAILED" if bad else "passed"))
    return 1 if bad else 0


def main(argv):
    if len(argv) < 3 or argv[1] not in ("fill", "palette"):
        print(__doc__)
        return 2
    return check_fill(argv[2:]) if argv[1] == "fill" else check_palette(argv[2:])


if __name__ == "__main__":
    sys.exit(main(sys.argv))
