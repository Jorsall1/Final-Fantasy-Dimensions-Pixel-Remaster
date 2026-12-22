#!/usr/bin/env python3
"""fmap_status.py -- FUNCTION_MAP.md's function table: every row's status from the source (Milestone 111).

The status of the original function at an address, strongest first:
  VERIFIED           a VERIFIED function's tag or a verified header list in src/ cites the address, or a parity harness holds
                     its whole range (RANGES: every instruction must run there, 0 mismatches)
  PORTED-UNVERIFIED / GUESS / GLUE / GLUE-ADAPTER / PLATFORM / ENHANCEMENT   the tag that cites it
  out of scope (why) the scope decisions of CLAUDE.md (SCOPE below)
  VERIFIED (inside its callers, harness)   no port function of its own: tools/parity/leaf_runs.txt
  REPLACED / NOT NEEDED (why)   the functions nobody has to port: tools/fmap_labels.txt, tools/parity/callers.txt (Milestone 114)
  not started        nothing in the source cites it
What a row says after " -- " is a hand-written note and stays.

usage: fmap_status.py            rewrite the table
       fmap_status.py --check    exit 1 when a row differs (parity_inventory.py --check runs it)
       fmap_status.py --classes  instructions per original class: verified, other port, remaining, out of scope
       fmap_status.py --labels   the functions and instructions per label and class
       fmap_status.py --left CLASS  that class's remaining functions, largest first
"""
import glob
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import parity_inventory as pi  # noqa: E402

ROOT = pi.ROOT
MAP = os.path.join(ROOT, "FUNCTION_MAP.md")
ROW = re.compile(r"^\| `0x([0-9a-f]{6})` \| (\d+) \| (.*?) \| ([^|]*) \| (.*) \|$")
ORDER = ["VERIFIED", "PORTED-UNVERIFIED", "GUESS", "GLUE", "GLUE-ADAPTER", "PLATFORM", "ENHANCEMENT"]
# A function's own address: "@ 0x..", "/ 0x..", ", 0x.." -- never the end of a range ("..0x").
ADDR = re.compile(r"(?<![.\w])0x([0-9a-f]{6})\b")
HARNESS = re.compile(r"\b(emu_[a-z0-9]+|check_[a-z0-9_]+)\b")
MILE = re.compile(r"\b(?:Milestones? (\d+)|M(\d+))\b")
# CLAUDE.md "Scope decisions", "UI", "MENUS = I-MODE": (pattern of the demangled name, reason)
SCOPE = [
    (r"^(ogg|vorbis|ov_|oggpack|floor|res|mapping|_vorbis|_vp|_ve|_book|_float|_ilog|mdct|drft|lpc|lsp)", "third-party"),
    (r"^Purchase|PurchaseScene", "PurchaseScene"), (r"^Password|PasswordScene", "PasswordScene"),
    (r"ResourceDownload|^Download", "ResourceDownloadExec"), (r"^App::|^MainScene::|^AppMain", "the App / MainScene shell"),
    (r"^Java_|JNI|^_JNI|^Jni", "JNI"),
    (r"^JobsMenu|^Menu(Item|Panel|Button|Widget|ListControl|Scroll)|^MtxTouchPanel|^TouchRect", "the touch widget layer"),
    (r"^MenuClass::DrawFlatButton", "Android window / background drawing"),
    (r"::(ResetWidget|InitMenuItemCtrl|DrawMenuItemCtrl|MoveWidget|AddWidget|DrawWidget)\(", "the touch widget layer"),
    (r"::(DrawWindowFrame|DrawWindow|DrawBorderWindow|DrawWindowTitle|DrawShopBg|DrawMenuBG)\(", "Android window / background drawing"),
    (r"^MtxFont::|^MtxGraphics3D::|^MtxTexture|^MtxShader|^GL", "the renderer and the font (the port's own)"),
]


def table_rows(lines):
    for i, ln in enumerate(lines):
        m = ROW.match(ln)
        if m:
            yield i, int(m[1], 16), int(m[2]), m[3], m[4], m[5]


def header(path):
    """The comment at the top of a file (one string a paragraph line)."""
    out = []
    for ln in open(path, encoding="utf-8"):
        if not ln.startswith("//"):
            if out and ln.strip():
                break
            continue
        out.append(ln[2:].strip())
    return out


def evidence():
    """address -> {status: (milestone, harness)}"""
    ev = {}

    def add(addr, status, text, mile=None, harness=None):
        h = HARNESS.search(text)
        ms = [int(a or b) for a, b in MILE.findall(text)]
        new = (mile or (ms[0] if ms else None), harness or (h.group(1) if h else None))
        old = ev.setdefault(addr, {}).get(status)
        if not old or (not old[0] and new[0]) or (not old[1] and new[1]):
            ev[addr][status] = new
    # 1. The tags above the functions.
    files = {}
    for rel in pi.source_files():
        lines = open(os.path.join(ROOT, rel), encoding="utf-8").read().split("\n")
        default = next((m for m in map(pi.FILE_RE.match, lines[:40]) if m), None)
        files[rel] = default.group(1) if default else None
        dh = HARNESS.search(default.group(2)) if default else None
        for i, name, n in pi.functions(lines):
            block = pi.comment_block(lines, i)
            tag = next((m for m in map(pi.TAG_RE.match, block) if m), None)
            status = tag.group(1) if tag else files[rel]
            if status not in ORDER:
                continue
            text = " ".join(x.lstrip("/ ") for x in block)
            for a in ADDR.findall(text):
                add(int(a, 16), status, text, harness=dh.group(1) if dh and not HARNESS.search(text) else None)
    # 2. The verified lists at the top of the files ("Verified 1:1 ... :" then "Class::Function @ 0x.." lines).
    for path in sorted(glob.glob(os.path.join(ROOT, "src", "*", "*.h")) + glob.glob(os.path.join(ROOT, "src", "*", "*.cpp"))):
        rel = os.path.relpath(path, ROOT)
        head = header(path)
        for a in re.findall(r"PARITY-TODO\([^)]*@ 0x([0-9a-f]{6})", " ".join(head)):
            add(int(a, 16), "GUESS", "")
        if path.endswith(".cpp") and files.get(rel) != "VERIFIED":
            continue
        if not any(re.search(r"[Vv]erified|VERIFIED", x) for x in head):
            continue
        mile = harness = None
        on = False
        for x in head:
            if re.search(r"\b[Vv]erified\b|VERIFIED", x):
                on = "PORTED-UNVERIFIED" not in x
            ms, hs = MILE.search(x), HARNESS.search(x)
            mile = int(ms.group(1) or ms.group(2)) if ms else mile
            harness = hs.group(1) if hs else harness
            if on and re.search(r"@ ?0x|@ the|/ 0x|^\W*@", x):
                for a in ADDR.findall(x):
                    add(int(a, 16), "VERIFIED", "", mile, harness)
    # 3. The harnesses' ranges: (start, end) of a whole function.
    for path in sorted(glob.glob(os.path.join(ROOT, "tools", "parity", "emu_*.py"))):
        name = os.path.basename(path)[:-3]
        for a, b in re.findall(r"0x([0-9a-fA-F]{6}), 0x([0-9a-fA-F]{6})\)", open(path, encoding="utf-8").read()):
            if 0 < int(b, 16) - int(a, 16) < 0x4000:
                ev.setdefault("ranges", []).append((int(a, 16), int(b, 16), name))
    return ev


def scope(name):
    plain = name.strip("`")
    for pat, why in SCOPE:
        if re.search(pat, plain):
            return why
    return None


LEAF = re.compile(r"^([0-9a-f]{6}) \d+ .*: (emu_\w+)")


def leaf_runs():
    """address -> harness: small functions verified inside their callers (tools/parity/leaf_runs.py)"""
    path = os.path.join(ROOT, "tools", "parity", "leaf_runs.txt")
    return {int(m[1], 16): m[2] for m in map(LEAF.match, open(path, encoding="utf-8"))
            if m} if os.path.exists(path) else {}


def labels():
    out = []
    for ln in open(os.path.join(ROOT, "tools", "fmap_labels.txt"), encoding="utf-8"):
        if ln.strip() and not ln.startswith("#"):
            label, pat, why = (x.strip() for x in ln.split(" | "))
            out.append((label, re.compile(pat), why))
    return out


def callers():
    """address -> (pointer + data uses, [callers: None = code outside any symbol]) (tools/fmap_callers.py)"""
    out = {}
    for ln in open(os.path.join(ROOT, "tools", "parity", "callers.txt")):
        if not ln.startswith("#"):
            w = ln.split()
            out[int(w[0], 16)] = (int(w[1]) + int(w[2]), [None if c == "?" else int(c, 16) for c in w[3:]])
    return out


DRAWING = ("the renderer", "Android window")


def unneeded(rows, text):
    """What nobody needs of the functions that are still "not started": by the list, without a use, or with no use but by such."""
    use, rule = callers(), labels()
    name = {a: n.strip("`") for _, a, _, n, _, _ in rows}
    left = {a for a, t in text.items() if t == "not started"}
    for a in sorted(left):
        n, who = use.get(a, (1, []))
        hit = next(((lb, why) for lb, pat, why in rule if pat.search(name[a])), None)
        if hit:
            text[a] = "%s (%s)" % hit
        elif not n and not who:
            text[a] = "NOT NEEDED (no caller in 1.2.0)"
    inside = None
    while True:
        new = {}
        for a in left:
            n, who = use.get(a, (1, []))
            if text[a] != "not started" or n or not who or None in who:
                continue
            t = [text.get(c, "not started") for c in who]
            if any(x.startswith("out of scope") and any(d in x for d in DRAWING) for x in t) and \
                    all(x.startswith(("out of scope", "REPLACED", "NOT NEEDED")) for x in t):
                new[a] = "REPLACED (only the drawing backend calls it)"
            elif all(x.startswith(("out of scope", "NOT NEEDED", "REPLACED")) for x in t):
                new[a] = "NOT NEEDED (only for %s)" % re.sub(r"\(.*", "", name[who[0]])
        if not new and inside is None:  # what is left and runs whole inside a caller's harness (tools/parity/leaf_runs.py)
            inside = leaf_runs()
            new = {a: "VERIFIED (inside its callers, %s)" % inside[a] for a in left if text[a] == "not started" and a in inside}
        if not new:
            return
        text.update(new)


def statuses(rows, leaves=True):
    ev = evidence()
    out, notes = {}, {}
    for _, addr, size, name, area, old in rows:
        got = dict(ev.get(addr, {}))
        for a, b, h in ev["ranges"]:
            if a <= addr and addr + size - 4 <= b and not scope(name):  # (- 4: a trailing __stack_chk_fail call)
                got.setdefault("VERIFIED", (None, h))
        status = next((s for s in ORDER if s in got), None)
        why = "third-party" if area.startswith("third-party") else scope(name)
        if status and not (why and status in ("GUESS", "GLUE", "GLUE-ADAPTER", "PLATFORM", "ENHANCEMENT")):
            mile, h = got[status]
            inner = ", ".join(x for x in ("M%d" % mile if mile else "", h or "") if x)
            text = status + (" (%s)" % inner if inner else "")
        elif why:
            text = "out of scope (%s)" % why
        else:
            text = "not started"
        out[addr], notes[addr] = text, old.split(" -- ", 1)[1] if " -- " in old else ""
    if leaves:
        unneeded(rows, out)
    for addr, note in notes.items():
        if note and not (out[addr].startswith("NOT NEEDED") and note.startswith("not started")):
            out[addr] += " -- " + note
    return out


def group(name):
    c = name.strip("`").split("::")[0]
    return {"BattleClass": "Battle", "FieldClass": "Field", "MenuClass": "Menu", "GameClass": "Game"}.get(c, "other")


def load():
    lines = open(MAP, encoding="utf-8").read().split("\n")
    return lines, list(table_rows(lines))


def problems():
    _, rows = load()
    new = statuses(rows)
    return ["FUNCTION_MAP.md:%d 0x%x %s: the table says '%s', the source '%s' -- run tools/fmap_status.py" % (i + 1, a, n, old, new[a])
            for i, a, _, n, _, old in rows if old != new[a]]


def classes(rows):
    """class -> [verified, other port, remaining in scope, out of scope] instructions (each address once)"""
    out, seen = {}, set()
    for _, addr, size, name, _, st in rows:
        if addr in seen:
            continue
        seen.add(addr)
        k = 0 if st.startswith("VERIFIED") else 3 if st.startswith(("out of scope", "PLATFORM", "REPLACED", "NOT NEEDED")) else \
            2 if st.startswith("not started") else 1
        out.setdefault(group(name), [0, 0, 0, 0])[k] += size // 4
    return out


def main(argv):
    lines, rows = load()
    if "--check" in argv:
        p = problems()
        print("\n".join(p[:20]))
        print("fmap_status: %d rows, %d differ from the source" % (len(rows), len(p)))
        return 1 if p else 0
    if "--classes" in argv:
        c = classes(rows)
        print("%-8s%10s%12s%12s%14s%10s" % ("class", "verified", "other port", "remaining", "out of scope", "in scope"))
        for k in ("Battle", "Field", "Menu", "Game", "other"):
            v, o, r, x = c[k]
            print("%-8s%10d%12d%12d%14d%9.1f%%" % (k, v, o, r, x, 100.0 * v / max(1, v + o + r)))
        return 0
    if "--labels" in argv:
        out, seen = {}, set()
        for _, addr, size, name, _, st in rows:
            if addr not in seen and st.startswith(("REPLACED", "NOT NEEDED", "VERIFIED (inside")):
                k = (group(name), "inside" if st.startswith("V") else st.split(" (")[0])
                n, z = out.get(k, (0, 0))
                out[k] = (n + 1, z + size // 4)
            seen.add(addr)
        for k, (n, z) in sorted(out.items()):
            print("%-8s%-12s%6d functions%8d instructions" % (*k, n, z))
        return 0
    if "--left" in argv:
        want = argv[argv.index("--left") + 1]
        left = [(s // 4, "0x%x" % a, n, st) for _, a, s, n, _, st in rows if group(n) == want and not st.startswith(("VERIFIED", "out", "PLATFORM", "REPLACED", "NOT NEEDED"))]
        for r in sorted(left, reverse=True):
            print("%5d %s %s  %s" % r)
        return 0
    new, changed = statuses(rows), 0
    for i, a, size, name, area, old in rows:
        if new[a] != old:
            lines[i] = "| `0x%x` | %d | %s | %s | %s |" % (a, size, name, area, new[a])
            changed += 1
    open(MAP, "w", encoding="utf-8").write("\n".join(lines))
    print("fmap_status: %d rows, %d rewritten" % (len(rows), changed))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
