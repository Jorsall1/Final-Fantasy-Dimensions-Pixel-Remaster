#!/usr/bin/env python3
"""check_lang.py -- every character of the Android version's own texts (src/game/lang_android.cpp) is in its language's font."""
import os, re, sys
R = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "src")
body = open(R + "/game/lang_android.cpp", encoding="utf-8").read().split("kText[]", 1)[1].split("return kText", 1)[0]
text = re.findall(r'"([^"]*)"', body)
langs, bad = ["en", "ja", "fr", "zhs", "zht", "ko", "es"], 0
if len(text) != 21 * len(langs): sys.exit(f"{len(text)} texts, not {21 * len(langs)}")
for i, l in enumerate(langs):
    have = set(range(0x20, 0x7f))
    if l != "en": have |= {int(x, 16) for x in re.findall(r"(?m)^\{(0x[0-9a-f]+),", open(f"{R}/render/lang_font_{l}.inc", encoding="utf-8").read())}
    miss = sorted({c for t in text[21 * i:21 * i + 21] for c in t if ord(c) not in have})
    bad += len(miss)
    print(l, "ok" if not miss else "NO GLYPH: " + " ".join(miss))
page = re.split(r"\n        \{\{", open(R + "/game/lang_android.cpp", encoding="utf-8").read().split("kPage[]", 1)[1].split("const Page &p", 1)[0])[1:]
if len(page) != len(langs): sys.exit(f"{len(page)} help pages")
for i, l in enumerate(langs):
    have = set(range(0x20, 0x7f))
    if l != "en": have |= {int(x, 16) for x in re.findall(r"(?m)^\{(0x[0-9a-f]+),", open(f"{R}/render/lang_font_{l}.inc", encoding="utf-8").read())}
    miss = sorted({c for t in re.findall(r'"((?:[^"\\]|\\.)*)"', page[i]) for c in t if ord(c) not in have})
    bad += len(miss)
    print(l, "help", "ok" if not miss else "NO GLYPH: " + " ".join(miss))
sys.exit(bool(bad))
