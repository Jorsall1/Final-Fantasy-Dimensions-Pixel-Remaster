#!/usr/bin/env python3
"""make_es.py -- the game's Spanish texts (PHASE4.md): src/game/lang_es_texts.inc from the fan translation of joseas (ferrervicente14-creator), as
packed for FFDimensions-Recomp by ogdanimal (src/runtime/lang_es.c, "# ffd-langpack 1 es"). Only the data is read, none of the project's code.

Each line of the pack: <crc32 of the English text> <entry> <slot> <text>. A line goes to every English text of main.obb with that crc at that entry
and slot. Lines of tools/lang/es_fixes.txt (<table> <entry> <slot> <text>) win: mechanical faults only, each listed for the user.
usage: make_es.py [--check] [pack]     (default: build/scratch/es/src/recomp/src/runtime/lang_es.c; --check: the file on disk is what it gives)
"""
import collections
import os
import re
import sys
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import texts  # noqa: E402

OUT = os.path.join(texts.ROOT, "src/game/lang_es_texts.inc")
FIXES = os.path.join(HERE, "es_fixes.txt")
HEAD = """// lang_es_texts.inc -- the game's texts in Spanish (PHASE4.md): {table, message, field, crc32 of the English text, Spanish}; table 100 + n = msg<n>.dat.
// TRANSLATION BY JOSEAS (GitHub: ferrervicente14-creator), a fan translation; from the language pack of FFDimensions-Recomp by ogdanimal
// (https://github.com/ogdanimal/FFDimensions-Recomp, src/runtime/lang_es.c). Not covered by this project's own licence. Made by tools/lang/make_es.py.
"""


def unescape(t):
    return re.sub(r"\\(.)", lambda m: {"n": "\n", "t": "\t", "r": "\r"}.get(m[1], m[1]), t)


def pack(path):
    """{(crc, entry, slot): [text, ...]}: the pack goes msg0..15, then system_message's tables; one English text at the same place of several tables has a
    line for each, in that order"""
    src = open(path, encoding="utf-8").read()
    body = "".join(re.findall(r'^"(.*)"$', src, re.M)).encode()
    raw = re.sub(rb"\\([0-7]{1,3}|.)", lambda m: bytes([int(m[1], 8)]) if m[1][:1].isdigit() else {b"n": b"\n", b"t": b"\t"}.get(m[1], m[1]), body)
    out = {}
    for line in raw.decode("utf-8").split("\n"):
        if line and line[0] not in "#=":  # (=: the 1.1.3 game's own lines)
            crc, entry, slot, text = line.split(" ", 3)
            out.setdefault((int(crc, 16), int(entry), int(slot)), []).append(unescape(text))
    return out


def tags(t):
    return collections.Counter(re.findall(r"<[^<>]*>", t))


def rows(path):
    p, at, out = pack(path), collections.Counter(), []
    p = {k: v for k, v in p.items() if k[0] != 0xf7d18982}  # ("Hola", 299 times: system_message's table 1, a test word the game never reads)
    fixes = {}
    if os.path.exists(FIXES):
        for line in open(FIXES, encoding="utf-8"):
            if line.strip() and line[0] != "#":
                t, m, f, text = line.rstrip("\n").split(" ", 3)
                fixes[int(t), int(m), int(f)] = unescape(text)
    order = sorted(texts.texts(1), key=lambda r: (r[0] < 100, r[0], r[1], r[3]))  # (the pack's own order)
    for t, m, _, f, en in order:
        k = (zlib.crc32(en.encode()), m, f)
        es = fixes.pop((t, m, f), None)
        if k in p:
            es = es or p[k][min(at[k], len(p[k]) - 1)]
            at[k] += 1
        if not en or es is None or es == en:
            continue
        if tags(es) != tags(en):
            raise SystemExit("tags differ: %s" % ((t, m, f, en, es),))
        out.append((t, m, f, k[0], es))
    wrong = [k for k in p if at[k] != len(p[k])]
    if fixes or wrong:
        raise SystemExit("unused: %d fixes; %d places whose lines and texts differ in number: %s" % (len(fixes), len(wrong), wrong[:5]))
    return sorted(out)


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    r = rows(args[0] if args else os.path.join(texts.ROOT, "build/scratch/es/src/recomp/src/runtime/lang_es.c"))
    q = lambda s: s.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n").replace("\t", "\\t").replace("??", "?\\?")
    text = HEAD + "".join('{%d, %d, %d, 0x%08xu, "%s"},\n' % (t, m, f, c, q(s)) for t, m, f, c, s in r)
    if "--check" in sys.argv:
        if open(OUT, encoding="utf-8").read() != text:
            raise SystemExit("FAIL %s is not what the pack gives" % OUT)
    else:
        open(OUT, "w", encoding="utf-8").write(text)
    print("Spanish: %d texts" % len(r))


if __name__ == "__main__":
    main()
