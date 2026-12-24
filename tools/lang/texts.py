"""texts.py -- every text of main.obb per language (PHASE3.md: the font's characters, the fit sweep).

system_message.dat's 13 tables (src/fs/rom_loaders.cpp kSystemTable) and msg0..15.dat ({text, speaker}); each table: s16 BE count, then
count x 6 languages x fields records {u16 BE length, UTF-8, 0}. Languages: 0 Japanese, 1 English, 2 French, 3 / 4 Chinese, 5 Korean.
usage: texts.py <language> [--dump]     (the counts / every text as "<table> <id> <field> <repr>")
"""
import os
import re
import struct
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools/parity"))
import obb  # noqa: E402

FIELDS = {0: 1, 2: 1, 3: 1, 4: 1, 5: 2, 6: 2, 7: 2, 8: 2, 9: 2, 10: 1, 11: 3, 12: 1, 14: 1}
LANGS = 6


def table(d, pos, end, fields):
    """[(message, language, field, text)] of one table; stops at its end."""
    n = struct.unpack_from(">h", d, pos)[0]
    pos += 2
    out = []
    for m in range(n):
        for lang in range(LANGS):
            for f in range(fields):
                size = struct.unpack_from(">H", d, pos)[0]
                out.append((m, lang, f, d[pos + 2:pos + 2 + size].split(b"\0")[0].decode("utf-8")))
                pos += 3 + size
    if pos > end:
        raise ValueError("a table runs past its end: %d > %d" % (pos, end))
    return out


SPANISH = 6  # (PHASE4.md: the port's own; src/game/lang_es_texts.inc over the English column)


def spanish():
    """{(table, message, field): text}"""
    src = open(os.path.join(ROOT, "src/game/lang_es_texts.inc"), encoding="utf-8").read()
    un = lambda s: re.sub(r"\\(.)", lambda m: {"n": "\n", "t": "\t"}.get(m[1], m[1]), s)
    return {(int(t), int(m), int(f)): un(s) for t, m, f, s in re.findall(r'(?m)^\{(\d+), (\d+), (\d+), \w+, "(.*)"\},$', src)}


def texts(lang=None):
    """(table, message, language, field, text); table 100 + n = msg<n>.dat."""
    if lang == SPANISH:
        es = spanish()
        for t, m, _, f, s in texts(1):
            yield t, m, lang, f, es.get((t, m, f), s)
        return
    o = obb.Obb(os.path.join(ROOT, "orig/android/assets/main.obb"))
    d = o.read("system_message.dat")
    n = struct.unpack_from("<I", d, 0)[0]
    offs = list(struct.unpack_from("<%dI" % n, d, 4)) + [len(d)]
    for t, fields in FIELDS.items():
        if t < n and offs[t + 1] > offs[t]:
            for m, l, f, s in table(d, offs[t], offs[t + 1], fields):
                if lang is None or l == lang:
                    yield t, m, l, f, s
    for k in range(16):
        name = "msg%d.dat" % k
        if name in o.files:
            d = o.read(name)
            for m, l, f, s in table(d, 0, len(d), 2):
                if lang is None or l == lang:
                    yield 100 + k, m, l, f, s


if __name__ == "__main__":
    want = int(sys.argv[1])
    rows = list(texts(want))
    if "--dump" in sys.argv:
        for t, m, _, f, s in rows:
            print(t, m, f, repr(s))
    else:
        print("language %d: %d texts, %d characters, %d different" %
              (want, len(rows), sum(len(r[4]) for r in rows), len(set("".join(r[4] for r in rows)))))
