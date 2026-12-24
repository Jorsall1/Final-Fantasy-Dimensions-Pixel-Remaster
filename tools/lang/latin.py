"""latin.py -- the letters French and Spanish (PHASE4.md) have beside ASCII (PHASE3.md M222), drawn for the port in the English font's style at the English cell.

A small accented letter is the English font's own letter (bitmap_font.cpp, read only) with the accent in the two rows free above it; an accented
capital is five rows high under the same accent, so no line gets taller than an English one. The rest is drawn whole.
rows(english) -> {character: (advance, 10 rows of bits, bit 0 = the left column)}, row 0 = the English cell's first row.
"""
ACCENT = {"acute": "...#. ..#..", "grave": ".#... ..#..", "circ": "..#.. .#.#.", "dots": ".#.#. ....."}
SMALL = {"a": "àâäá", "e": "èêëé", "i": "ìîïí", "o": "òôöó", "u": "ùûüú"}
ORDER = ("grave", "circ", "dots", "acute")
CAPITAL = {  # rows 2..6
    "A": ("ÀÂÄÁ", ".###. #...# ##### #...# #...#"),
    "E": ("ÈÊËÉ", "##### #.... ####. #.... #####"),
    "I": ("ÌÎÏÍ", ".###. ..#.. ..#.. ..#.. .###."),
    "O": ("ÒÔÖÓ", ".###. #...# #...# #...# .###."),
    "U": ("ÙÛÜÚ", "#...# #...# #...# #...# .###."),
}
TILDE = "..#.# .#.#."  # (rows 0, 1 over an n)
N = "#...# ##..# #.#.# #..## #...#"  # (the capital, five rows)
CEDILLA = "..#.. .##.."  # (rows 7, 8: a descender's)
WHOLE = {  # from row 0
    "œ": "....... ....... .##.##. #..#..# #..#### #..#... .##.###",
    "Œ": ".###### #..#... #..#... #..###. #..#... #..#... .######",
    "æ": "....... ....... ##.##.. ..#..#. .#####. #.#.... .#.###.",
    "Æ": ".###### #..#... #..#... ######. #..#... #..#... #..####",
    "«": "..... ..#.# .#.#. #.#.. .#.#. ..#.# .....",
    "»": "..... #.#.. .#.#. ..#.# .#.#. #.#.. .....",
    "º": ".##.. #..#. #..#. .##.. ..... ..... .....",
    "²": "##... ..#.. .#... ###.. ..... ..... .....",
    "³": "###.. ..#.. .##.. ..#.. ###.. ..... .....",
    "⁴": "#.#.. #.#.. ###.. ..#.. ..#.. ..... .....",
    "↑": "..#.. .###. #.#.# ..#.. ..#.. ..#.. ..#..",
    "↓": "..#.. ..#.. ..#.. ..#.. #.#.# .###. ..#..",
    "→": "..... ..#.. ...#. ##### ...#. ..#.. .....",
    "←": "..... ..#.. .#... ##### .#... ..#.. .....",
    "※": "..... #.#.# .#.#. #.#.# .#.#. #.#.# .....",
    "\u3000": "..... ..... ..... ..... ..... ..... .....",
    "\u00a0": "..... ..... ..... ..... ..... ..... .....",
}


def bits(row):
    return sum(1 << k for k, x in enumerate(row) if x == "#")


def rows(english):
    out = {}
    accent = {k: [bits(r) for r in v.split()] for k, v in ACCENT.items()}
    for base, forms in SMALL.items():
        letter = english[ord(base)][1]
        for name, ch in zip(ORDER, forms):
            out[ord(ch)] = (6, accent[name] + letter[2:])
    for forms, body in CAPITAL.values():
        for name, ch in zip(ORDER, forms):
            out[ord(ch)] = (6, accent[name] + [bits(r) for r in body.split()] + [0] * 3)
    for base, ch in (("c", "ç"), ("C", "Ç")):
        out[ord(ch)] = (6, english[ord(base)][1][:7] + [bits(r) for r in CEDILLA.split()] + [0])
    tilde = [bits(r) for r in TILDE.split()]
    out[ord("ñ")] = (6, tilde + english[ord("n")][1][2:])
    out[ord("Ñ")] = (6, tilde + [bits(r) for r in N.split()] + [0] * 3)
    # The opening marks: the English "!" and "?" turned round in their seven rows.
    turn = lambda r: sum(1 << (4 - k) for k in range(5) if r >> k & 1)
    for ch, of in (("¡", "!"), ("¿", "?")):
        out[ord(ch)] = (6, [turn(r) for r in english[ord(of)][1][:7][::-1]] + [0] * 3)
    for ch, body in WHOLE.items():
        r = body.split()
        out[ord(ch)] = (len(r[0]) + 1, [bits(x) for x in r] + [0] * (10 - len(r)))
    return out
