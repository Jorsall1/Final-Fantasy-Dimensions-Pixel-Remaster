#!/usr/bin/env python3
"""t33_shops.py -- Milestone 163, PHASE2.md T33 (f) (1): EVERY MAGIC SHOP OF ALL SCENARIOS THROUGH THE PAD.

The shops come from the event dump (ffd --dump-events: every SHOP line whose kind byte is 1 = spells; one case per distinct
(chapter, spell list), the first event that holds it). Each case is a pad-only replay started on the shop's event: the list opens
(ShopInitInternal), Confirm on row 0 opens the buy box, Confirm buys (MenuClass::ShopFuncItemBuyMagic: AddMoney(-price),
LearnMagicGlobal), Confirm on the same row again is refused ("Already learned.", the original's dialog 198), then Down to the
last row and its buy, Cancel closes the shop. The expected values come from the original, not from the port: the spell ids and
their order from the event data, the prices from the magic records the original's boot builds under the emulator (+0x14, the
price ShopFuncItemBuySelect reads), the gil after each buy = the start's minus the prices. The view log (FFD_MENU_VIEW=all) must show
a bought spell's row grey (808080ff, IsLearnMagicGlobal) and the list's length. A shop reached through a choice (DIVERGE) picks
its row first.

usage: t33_shops.py --cases <events.txt> <out>          the case list (writes <out>/t33m_cases.json; needs the emulator: build/pylib)
       t33_shops.py --write <out> [--shard i/n | --only a,b]         the replays; one line per case "<name>|<args>"
       t33_shops.py --check <out> [--shard i/n | --only a,b] [--canary <name>]   (--canary: exit 0 only when a shop fails)
       t33_shops.py --table <out>                       the FUNCTION_MAP table
"""
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
GIL = 99999
# Messages before a choice with more than one page (one more Confirm each extra page): chapter 5 map 610 event 4's message 215 (the
# Moogle's "Oh dear. Scary ghosts ..." fills two pages of the window).
PAGES = {(5, 610, 4): 1}
T0 = 40


def s16(l, i):
    v = l[i] << 8 | l[i + 1]
    return v - 0x10000 if v & 0x8000 else v


def s32(l, i):
    v = int.from_bytes(bytes(l[i:i + 4]), "big")
    return v - (1 << 32) if v >> 31 else v


def shops(events_path):
    """[(chapter, map, event, choice, pre, [spell ids])]: the magic SHOP lines; choice = the DIVERGE option whose line leads to it (the
    first SHOP at or after the option's line; -1: no choice), pre = the messages before the choice that wait for a key (one Confirm each)."""
    out, ev, lines = [], None, []

    def flush():
        if ev is None:
            return
        div = next(((i, b) for i, o, b in lines if o == "DIVERGE"), None)
        targets = []
        if div:
            n = div[1][1]
            targets = [div[1][4 + 4 * k] << 8 | div[1][5 + 4 * k] for k in range(n)]
        shop_at = sorted(i for i, o, _ in lines if o == "SHOP")
        # (a MESSAGE whose flags byte has bit 0x40 waits for a key before the choice shows: one Confirm each)
        pre = sum(1 for i, o, b in lines if o == "MESSAGE" and div and i < div[0] and b[5] & 0x40)
        pre += PAGES.get(ev, 0)
        for i, o, b in lines:
            if o != "SHOP" or b[0] != 1:
                continue
            # the flags an IF before the shop asks for (ScriptIf: a flag reference (kind 1) == / != a bool (kind 2); the line
            # with the opcode at 0 as event_sweep.py reads it), set with --flag so the shop opens
            flags = []
            for j, o2, b2 in lines:
                l = bytes([0]) + b2
                if o2 != "IF" or j >= i or len(l) < 0x1a or l[1] & 0x7f:
                    continue
                if l[3] == 1 and l[0xd] == 2 and s16(l, 0x16) in (0, 1) and s16(l, 0x18) > i:
                    want = (s32(l, 0x12) != 0) == (s16(l, 0x16) == 0)
                    flags.append((s16(l, 6), s32(l, 8), 1 if want else 0))
            n = b[8]
            ids = [b[9 + 2 * k] << 8 | b[10 + 2 * k] for k in range(n)]
            ch = -1
            if div:
                ch = next((k for k, t in enumerate(targets) if next((x for x in shop_at if x >= t), None) == i), None)
                if ch is None:
                    continue  # (a SHOP no option leads to)
            out.append((ev[0], ev[1], ev[2], ch, pre, ids, flags))

    for l in open(events_path, encoding="utf-8", errors="replace"):
        m = re.match(r"event (\d+) (\d+) (\d+) at", l)
        if m:
            flush()
            ev, lines = tuple(map(int, m.groups())), []
            continue
        m = re.match(r"\s+(\d+) (\S+?):((?: [0-9a-f]{2})*)\s*$", l)
        if m and ev is not None:
            lines.append((int(m.group(1)), m.group(2), bytes(int(x, 16) for x in m.group(3).split())))
    flush()
    seen, uniq = set(), []
    for c, mp, e, ch, pre, ids, flags in out:
        if (c, tuple(ids)) in seen:
            continue
        seen.add((c, tuple(ids)))
        uniq.append((c, mp, e, ch, pre, ids, flags))
    return uniq


def prices():
    """The magic records' +0x14 (s32) from the original's boot under the emulator."""
    sys.path[:0] = [os.path.join(HERE, "parity")]
    import battle_sweep
    d = battle_sweep.Data(os.path.join(ROOT, "orig/android/lib/arm64-v8a/libjniproxy.so"), os.path.join(ROOT, "orig/android/assets/main.obb"))
    return [int.from_bytes(r[0x14:0x18], "little", signed=True) for r in d.magic]


def make_cases(events_path, out):
    p = prices()
    cases = []
    for c, mp, e, ch, pre, ids, flags in shops(events_path):
        cases.append({"name": "t33m_%d_%d_%d" % (c, mp, e) + ("" if ch < 0 else "_%d" % ch), "chapter": c, "map": mp, "event": e,
                      "choice": ch, "pre": pre, "ids": ids, "prices": [p[i] for i in ids], "flags": flags})
    json.dump(cases, open(os.path.join(out, "t33m_cases.json"), "w"), indent=0)
    print("t33m: %d magic shops (distinct lists) from %s" % (len(cases), events_path))
    return 0


def load(out):
    return json.load(open(os.path.join(out, "t33m_cases.json")))


def shard(cases, spec):
    if spec and spec.startswith("only:"):
        return [c for c in cases if c["name"] in spec[5:].split(",")]
    if not spec:
        return cases
    i, n = (int(x) for x in spec.split("/"))
    return [c for k, c in enumerate(cases) if k % n == i]


def keys(c):
    k, t = [], T0
    if c["choice"] >= 0:  # the choice first (the message's rows; a message before it: Confirm)
        for _ in range(c["pre"]):
            t += 180  # (the text typed in full first: an earlier key only completes the text)
            k.append("%d press confirm" % t)
        t += 100  # (the message's text in full first: a Down before the choice is lost)
        k += ["%d press down" % (t + 10 * i) for i in range(c["choice"])]
        t += 10 * c["choice"] + 10
        k.append("%d press confirm" % t)
        t += 40
    n = len(c["ids"])
    k += ["%d press confirm" % t, "%d press confirm" % (t + 20),        # row 0: the box, the buy
          "%d press confirm" % (t + 40), "%d press confirm" % (t + 60)]  # row 0 again: "Already learned.", closed
    t += 120  # (the dialog closes first)
    if n > 1:
        k += ["%d press down" % (t + 8 * i) for i in range(n - 1)]
        t += 8 * (n - 1) + 10
        k += ["%d press confirm" % t, "%d press confirm" % (t + 20)]
        t += 40
    k += ["%d press cancel" % t, "%d press cancel" % (t + 20), "%d quit" % (t + 60)]
    return k


# T162: the shop's list shows 10 rows; the verified view (the "menu: view" line) holds the first 6. A list with more: its last spell is bought in a second run
# that ends on the list, and the picture shows the row grey (tools/run_tests.sh, t33m_shard).
VIEW_ROWS, W, H = 6, 640, 400


def shot_keys(c):
    k = [x for x in keys(c) if x.endswith("press confirm") or x.endswith("press down")]
    return k + ["%d quit" % (int(k[-1].split()[0]) + 16)]


def picture_fails(c, png):
    """each row's price in the picture (rows of 24 pixels from y 136 on at 640 x 400): the first and the last grey (bought), the others white"""
    if not os.path.exists(png):
        return ["no picture %s" % png]
    from PIL import Image
    i = Image.open(png).convert("L")
    if i.size != (W, H):
        return ["the picture is %dx%d" % i.size]
    n, rows = len(c["ids"]), min(len(c["ids"]), 10)  # (a longer list has scrolled to its end)
    got = [i.crop((570, 136 + 24 * r, 622, 160 + 24 * r)).getextrema()[1] for r in range(rows)]
    want = ["grey" if n - rows + r in (0, n - 1) else "white" for r in range(rows)]
    have = ["grey" if 110 <= v <= 150 else "white" if v >= 230 else str(v) for v in got]
    return [] if have == want else ["the prices in the picture are %s, wanted %s" % (have, want)]


def write(out, spec):
    for c in shard(load(out), spec):
        with open(os.path.join(out, c["name"] + ".txt"), "w") as f:
            f.write("\n".join(keys(c)) + "\n")
        fl = "".join(" --flag %d:%d=%d" % tuple(x) for x in c.get("flags", []) if x[2])
        print("%s|--scene field --chapter %d --map %d --start-event %d --gil %d --no-encounters%s" % (c["name"], c["chapter"], c["map"],
                                                                                                    c["event"], GIL, fl))
        if len(c["ids"]) > VIEW_ROWS:
            with open(os.path.join(out, c["name"] + "_end.txt"), "w") as f:
                f.write("\n".join(shot_keys(c)) + "\n")
            print("%s_end|--scene field --chapter %d --map %d --start-event %d --gil %d --no-encounters%s --screenshot %s" % (
                c["name"], c["chapter"], c["map"], c["event"], GIL, fl, os.path.join(out, c["name"] + "_end.png")))


def fails_of(c, log):
    f = []
    n, ids, pr = len(c["ids"]), c["ids"], c["prices"]
    if not any(s == "shop: open (magic, %d entries)" % n for s in log):
        f.append("no 'shop: open (magic, %d entries)'" % n)
        return f
    bought = [s for s in log if s.startswith("shop: learned spell ")]
    want = ["shop: learned spell %d for %d gil (gil %d)" % (ids[0], pr[0], GIL - pr[0])]
    if n > 1:
        want.append("shop: learned spell %d for %d gil (gil %d)" % (ids[-1], pr[-1], GIL - pr[0] - pr[-1]))
    if bought != want:
        f.append("bought %s, wanted %s" % (bought, want))
    if not any(s == "menu: dialog 198: Already learned." for s in log):
        f.append("row 0 bought twice (no 'Already learned.')")
    if not any(s == "shop: close" for s in log):
        f.append("the shop not closed")
    # the view: after each buy, the list's next view has the cursor's row (the bought one) grey (IsLearnMagicGlobal) at its price
    for b in bought if n <= VIEW_ROWS else bought[:1]:  # (the last row of a longer list: picture_fails)
        at = log.index(b)
        v = next((x for x in log[at:] if x.startswith("menu: view 13.0:")), "")
        cur = re.search(r"\[R0\.\d+\* ([^]|]+) \| (\d+) #\d+( 808080ff)?\]", v)
        price = int(re.search(r"for (\d+) gil", b).group(1))
        if not cur or not cur.group(3) or int(cur.group(2)) != price:
            f.append("after '%s' the cursor's row is %s, wanted grey at %d" % (b, cur.group(0) if cur else "none", price))
    if any("runtime error" in s or "ERROR: AddressSanitizer" in s for s in log):
        f.append("a sanitizer error")
    return f


def check(out, spec, canary):
    bad, ok = [], 0
    for c in shard(load(out), spec):
        try:
            log = open(os.path.join(out, c["name"] + ".log"), errors="replace").read().splitlines()
        except OSError as e:
            bad.append("%s: %s" % (c["name"], e))
            continue
        f = fails_of(c, log)
        if len(c["ids"]) > VIEW_ROWS and not canary:
            f += picture_fails(c, os.path.join(out, c["name"] + "_end.png"))
        if f:
            bad.append("%s: %s" % (c["name"], "; ".join(f)))
        else:
            ok += 1
    if canary:
        print("t33m canary %s: %d of %d shops fail%s" % (canary, len(bad), len(bad) + ok, (": " + bad[0][:160]) if bad else ""))
        return 0 if bad else 1
    for b in bad:
        print("FAIL t33m " + b[:300])
    print("t33m: %d magic shops, %d pass (pad only; ids / prices / gil from the original's data; bought rows grey; refused twice)" % (ok + len(bad), ok))
    return 1 if bad else 0


def table(out):
    print("| shop (chapter map event [choice]) | spells | replay | result |")
    print("|---|---|---|---|")
    for c in load(out):
        print("| %d %d %d%s | %s | %s | first + last bought, refused twice, grey |" % (
            c["chapter"], c["map"], c["event"], "" if c["choice"] < 0 else " [%d]" % c["choice"], ",".join(map(str, c["ids"])), c["name"]))


def main():
    a = sys.argv[1:]
    opt = lambda k, d=None: a[a.index(k) + 1] if k in a else d
    if "--only" in a:
        a += ["--shard", "only:" + opt("--only")]
    if "--cases" in a:
        i = a.index("--cases")
        return make_cases(a[i + 1], a[i + 2])
    if "--write" in a:
        write(opt("--write"), opt("--shard"))
        return 0
    if "--check" in a:
        return check(opt("--check"), opt("--shard"), opt("--canary"))
    if "--table" in a:
        table(opt("--table"))
        return 0
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main())
