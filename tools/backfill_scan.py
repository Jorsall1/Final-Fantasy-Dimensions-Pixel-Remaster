#!/usr/bin/env python3
"""backfill_scan.py -- the "Verified, not live" list (CLAUDE.md "Live as you go" / "Backfill").

The linker decides what is live: the game is built with every function in its own section and linked with --gc-sections;
a VERIFIED function (tools/parity_inventory.py) whose section the linker removes cannot be reached from main(), not even
through a table or a virtual call. (A reachable function may still never run; those are the live no-op hooks' and the
replays' business.)

usage: backfill_scan.py [--check]     prints file:line function <TAB> note; --check fails on one that FUNCTION_MAP.md's
                                      "Verified, not live" table does not name
"""
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import parity_inventory  # noqa: E402


def removed():
    """{source file: {function name: count}} of the sections the linker removed."""
    b = os.path.join(ROOT, "build", "gcscan")
    subprocess.run(["cmake", "-S", ROOT, "-B", b, "-G", "Ninja", "-DCMAKE_BUILD_TYPE=None",
                    "-DCMAKE_CXX_FLAGS=-O0 -ffunction-sections -fdata-sections",
                    "-DCMAKE_EXE_LINKER_FLAGS=-Wl,--gc-sections,--print-gc-sections"], check=True, capture_output=True)
    if os.path.exists(os.path.join(b, "ffd")):
        os.remove(os.path.join(b, "ffd"))  # link again: the list is the linker's output
    out = subprocess.run(["cmake", "--build", b], check=True, capture_output=True, text=True)
    pairs = re.findall(r"removing unused section '\.text\.(_Z\w+)' in file '\S*?dir/(src/\S+?)\.o'", out.stdout + out.stderr)
    names = subprocess.run(["c++filt"], input="\n".join(p[0] for p in pairs), capture_output=True, text=True).stdout.split("\n")
    res = {}
    for (_, f), n in zip(pairs, names):
        n = n.replace("(anonymous namespace)", "anon")
        n = re.sub(r"\[abi:\w+\]", "", n).split("(")[0].split(" ")[-1]
        c = res.setdefault(f, {})
        c[n.split("::")[-1]] = c.get(n.split("::")[-1], 0) + 1
    return res


def main():
    gone = removed()
    rows = []
    defs, sizes = parity_inventory.scan()[0], {}
    for r in defs:
        sizes[r[0], r[2].split("::")[-1]] = sizes.get((r[0], r[2].split("::")[-1]), 0) + 1
    for f, line, name, _, status, note, *_rest in defs:
        short = name.split("::")[-1]
        n = gone.get(f, {}).get(short, 0)
        if status == "VERIFIED" and n:
            some = n < sizes[f, short]  # (an overload set the linker removed only a part of)
            rows.append((f, line, name, ("(%d of %d overloads) " % (n, sizes[f, short]) if some else "") + note))
    text = open(os.path.join(ROOT, "FUNCTION_MAP.md")).read()
    i = text.find("### Verified, not live")
    table = text[i:text.find("\n## ", i)] if i >= 0 else ""
    bad = 0
    for f, line, name, note in rows:
        known = "`%s`" % name.split("::")[-1] in table
        bad += not known
        print("%s:%d\t%s\t%s\t%s" % (f, line, name, "listed" if known else "NOT LISTED", note[:110]))
    print("verified, not live: %d functions, %d not in FUNCTION_MAP's table" % (len(rows), bad))
    return 1 if "--check" in sys.argv and bad else 0


if __name__ == "__main__":
    sys.exit(main())
