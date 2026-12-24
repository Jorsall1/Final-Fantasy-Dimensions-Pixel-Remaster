"""make_font.py -- the fonts of the other languages (PHASE3.md THE FONT): src/render/lang_font_<name>.inc from Fusion Pixel Font 10px
(OFL 1.1, github.com/TakWolf/fusion-pixel-font), what it lacks from GNU Unifont (OFL 1.1 / GPL 2+ with the font exception).

Only used characters go in: every text of main.obb in the language, the port's own texts (src/game/lang_<name>.inc), ASCII, the letters the
name page offers, the language's own name. One glyph: its advance and 10 rows (bit 0 = the left column): row 0 is the 10px cell's first row
(8 above the baseline), so a full-height character covers rows 0..8 = the English font's capitals + descenders, and lines 10 rows apart
never touch. A Unifont glyph (16px) is only taken when its ink fits the 10-row cell; else the script stops (0 without a glyph).

usage: make_font.py <name> [--check]     (--check: the file on disk is what the fonts and texts give; a character without a glyph fails)
The downloads: build/scratch/fonts/{fusion/10, unifont} (README.md here).
"""
import gzip
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import latin  # noqa: E402
import texts  # noqa: E402

ROOT = texts.ROOT
FONTS = os.path.join(ROOT, "build/scratch/fonts")
# name -> (language index, Fusion's variant, its own name for the Settings row)
LANGS = {"fr": (2, None, "Français"), "es": (6, None, "Español"), "ja": (0, "ja", "日本語"), "zhs": (3, "zh_hans", "简体中文"), "zht": (4, "zh_hant", "繁體中文"), "ko": (5, "ko", "한국어")}
# (variant None: a Latin language, the English font's letters and latin.py's in the English cell, no download needed)
TOP, ROWS = 8, 10
# The three characters of the texts that Fusion's 10px size lacks (Milestone 223; Unifont's 16px ones do not fit the cell), put together from the font's
# own halves: (a character, its first column, one past its last, the column it goes to), or the rows of a half no other character has.
PARTS = {0x6006: [("怀", 0, 3, 0), ("枪", 4, 9, 4)],  # 怆
         0x80eb: [("肌", 0, 3, 0), ("经", 4, 9, 4)],  # 胫
         0x68a3: [("枪", 0, 4, 0), ("#.#.# ##### ..#.. .#.#. #...# .###. ...#. ...#. .##..", 4)]}  # 梣


def english(shift=1):
    """The English font's own glyphs (src/render/bitmap_font.cpp, read only) for ASCII and its three signs: Latin letters, digits and signs look
    the same in every language (PHASE3.md THE FONT). One row lower: its baseline (row 7) on the other glyphs' (8 rows above it: row 8); shift 0:
    as the English font has them (French). With latin.py's letters, so another language's "Français" and "Español" are those languages' own."""
    src = open(os.path.join(ROOT, "src/render/bitmap_font.cpp"), encoding="utf-8").read()
    body = src[src.index("kGlyphRows["):]
    rows = re.findall(r'"([.#]{5}(?: [.#]{5}){6})"', body[:body.index("};")])
    codes = list(range(32, 127)) + [0xA9, 0x3A9, 0x266A]
    if len(rows) != len(codes):
        raise SystemExit("the English glyph table: %d glyphs, %d expected" % (len(rows), len(codes)))
    out = dict(zip(codes, rows))
    tail = src[src.index("kDescenders["):]
    for ch, r in re.findall(r"\{'(\\?.)',\s*\"([.#]{5}(?: [.#]{5}){8})\"", tail[:tail.index("};")]):
        out[ord(ch[-1])] = r
    out = {c: (6, [latin.bits(r) for r in v.split()] + [0] * (ROWS - len(v.split()))) for c, v in out.items()}
    out.update({c: g for c, g in latin.rows(out).items() if not shift or chr(c) in "Ççñ"})
    return {c: (adv, [0] * shift + rows[:ROWS - shift]) for c, (adv, rows) in out.items()}


def fusion(variant):
    out, code, adv, box, rows, on = {}, None, 0, None, [], False
    for line in open(os.path.join(FONTS, "fusion/10/fusion-pixel-10px-proportional-%s.bdf" % variant), encoding="utf-8"):
        p = line.split()
        if p[0] == "ENCODING":
            code = int(p[1])
        elif p[0] == "DWIDTH":
            adv = int(p[1])
        elif p[0] == "BBX":
            box = tuple(int(x) for x in p[1:5])
        elif p[0] == "BITMAP":
            rows, on = [], True
        elif p[0] == "ENDCHAR":
            on = False
            out[code] = (adv, box, rows)
        elif on:
            rows.append(p[0])
    return out


def cell(code, adv, box, rows):
    """the 10 rows as bit masks"""
    w, h, x0, y0 = box
    out = [0] * ROWS
    for r, hexrow in enumerate(rows):
        bits = int(hexrow, 16)
        n = 4 * len(hexrow)
        y = TOP - (y0 + h) + r
        for c in range(w):
            if bits >> (n - 1 - c) & 1:
                if not (0 <= y < ROWS and 0 <= x0 + c < 16):
                    raise SystemExit("U+%04X: ink outside the cell (row %d, column %d)" % (code, y, x0 + c))
                out[y] |= 1 << (x0 + c)
    return adv, out


def unifont(code):
    """a Unifont glyph cut to its ink, when it is at most 10 rows and 10 columns"""
    for f in ("unifont_jp-18.0.02.hex.gz", "unifont-18.0.02.hex.gz"):
        for line in gzip.open(os.path.join(FONTS, "unifont", f), "rt"):
            k, v = line.strip().split(":")
            if int(k, 16) != code:
                continue
            n = len(v) // 16
            rows = [int(v[i * n:(i + 1) * n], 16) for i in range(16)]
            ink = [i for i, r in enumerate(rows) if r]
            cols = [c for c in range(4 * n) if any(r >> (4 * n - 1 - c) & 1 for r in rows)]
            if not ink:
                return 5, [0] * ROWS
            if ink[-1] - ink[0] >= ROWS - 1 or cols[-1] - cols[0] >= 10:
                return None
            out = [0] * ROWS
            for i in ink:
                for c in cols:
                    if rows[i] >> (4 * n - 1 - c) & 1:
                        out[i - ink[0]] |= 1 << (c - cols[0])
            return cols[-1] - cols[0] + 2, out
    return None


def parts(code, font):
    """a character of PARTS"""
    out = [0] * ROWS
    for p in PARTS[code]:
        if len(p) == 2:
            rows = [latin.bits(r) << p[1] for r in p[0].split()]
        else:
            rows = [((r >> p[1]) & ((1 << (p[2] - p[1])) - 1)) << p[3] for r in cell(ord(p[0]), *font[ord(p[0])])[1]]
        for i, r in enumerate(rows):
            out[i] |= r
    return 10, out


def common_hangul():
    """the 2,350 syllables of KS X 1001 (every one a Korean keyboard's standard set can write): a name can be any of them (Milestone 223)"""
    return {bytes((a, b)).decode("euc_kr") for a in range(0xb0, 0xc9) for b in range(0xa1, 0xff)}


def characters(name):
    lang, _, own = LANGS[name]
    chars = {c for row in texts.texts(lang) for c in row[4]} | {chr(c) for c in range(32, 127)} | set(own) | set("" if LANGS[name][1] else "\u00a0")
    for f in ("lang_%s.inc" % name, "lang_%s_help.inc" % name, "field_menu_name.cpp", "lang.cpp"):
        src = re.sub(r"//.*", "", open(os.path.join(ROOT, "src/game", f), encoding="utf-8").read())
        if f == "lang.cpp":  # (the languages' names; the Japanese line-break marks are lang::Wrap's)
            src = src[src.index("kList = {"):].split(";")[0]
        if f == "field_menu_name.cpp":  # (this language's pages of letters)
            k = {"fr": "kFrench", "es": "kSpanish", "ja": "kJapanese", "zhs": "kChineseS", "zht": "kChineseT", "ko": "kKorean"}.get(name, "kEnglish")
            src = src[src.index(k + "[] ="):].split("};")[0]
        for s in re.findall(r'"((?:[^"\\\n]|\\.)*)"', src):
            chars |= set(s)
    if name == "ko":
        chars |= common_hangul()
    return sorted(ord(c) for c in chars if c not in "\n\r\t")


def generate(name):
    _, variant, _ = LANGS[name]
    font, own = (fusion(variant), english()) if variant else ({}, english(0))
    out, taken, missing = [], [], []
    for code in characters(name):
        if code in own:
            g = own[code]
            # (Korean writes the English "," and ";" between its nine-row syllables: a row higher, so that the tail stays off the next line)
            if name == "ko" and chr(code) in ",;":
                g = (g[0], g[1][1:] + [0])
        elif code in font:
            g = cell(code, *font[code])
        elif code in PARTS:
            g = parts(code, font)
        elif variant is None:  # (the other languages' names in Settings: their own fonts have them)
            missing += [code] if chr(code) not in "".join(o for _, _, o in LANGS.values()) else []
            continue
        else:
            g = unifont(code)
            taken.append(code)
        if g is None:
            missing.append(code)
            continue
        out.append((code, g))
    if missing:
        raise SystemExit("no glyph for: " + " ".join("U+%04X %s" % (c, chr(c)) for c in missing))
    digits = {g[0] for c, g in out if 48 <= c <= 57}
    if len(digits) != 1:
        raise SystemExit("the digits are not of one width: %s" % digits)
    t = ["// lang_font_%s.inc -- made by tools/lang/make_font.py: do not edit." % name,
         "// Fusion Pixel Font 10px proportional %s, Copyright (c) 2022 TakWolf, SIL Open Font License 1.1 (tools/lang/licenses)." % variant
         if variant else "// The accented letters, ligatures and quotes: the port's own (tools/lang/latin.py).",
         "// ASCII, (c), Omega and the note: the English font's own glyphs (bitmap_font.cpp).",
         "// {character, advance, 10 rows (bit 0 = the left column)}"]
    for code, (adv, rows) in out:
        t.append("{0x%x,%d,{%s}}," % (code, adv, ",".join("0x%x" % r if r else "0" for r in rows)))
    return "\n".join(t) + "\n", len(out), taken


if __name__ == "__main__":
    which = sys.argv[1]
    body, n, uni = generate(which)
    path = os.path.join(ROOT, "src/render/lang_font_%s.inc" % which)
    if "--check" in sys.argv:
        if open(path, encoding="utf-8").read() != body:
            raise SystemExit("FAIL %s is not what the fonts and the texts give: run make_font.py %s" % (path, which))
    else:
        open(path, "w", encoding="utf-8").write(body)
    print("font %s: %d characters, every one with a glyph; %d from Unifont%s" % (which, n, len(uni), ": " + "".join(map(chr, uni)) if uni else ""))
