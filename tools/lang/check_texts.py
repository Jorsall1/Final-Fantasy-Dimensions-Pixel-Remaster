"""check_texts.py -- the port's own texts of a language against the source (PHASE3.md TEXTS AND FIT, block lang_texts).

usage: check_texts.py <name> [--list] [--canary]     (--list: every English / translated pair, for the summary; --canary: one row dropped)
Fails when: a text given to lang::Tr has no row, a row is used nowhere, the "{}" of a pair differ in number, a character of the data, of the
rows or of the name page has no glyph in src/render/lang_font_<name>.inc.
"""
import glob
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import make_font  # noqa: E402

# The room of a line in layout pixels, by message table (100 = the story's messages, 101 its speakers): the dialogue window's text starts at
# 122 and may end 6 i-mode px before its frame (a last full-width character has 2 blank px); the screen's 640 for a sentence (the crawl, the
# staff roll). Japanese (and Korean) messages are not wrapped by the original (SetMessage's width -1): their own line ends have to fit.
# The names stand in columns that clip and scroll (T105); a dialog wraps (menu::WrapText). 10: a place's name in its banner.
# The other languages' messages are wrapped at spaces (0x18c = 396 px, SetMessage @ 0x3c45bc): there only a single word can be too wide.
# Chinese ones after any character (CalcWordEnd: a character is a word), so none is too wide.
WRAPPED = {"fr": 396, "es": 396, "zhs": 396, "zht": 396}
ANYWHERE = {"zhs", "zht"}
# Korean: the window grows for a line longer than its 420 px (field_scene.cpp WinGfx::Window, Milestone 223), up to 12 px before the screen's edge.
WIDER = {"ko": 484}
ROOM = {100: 422, 101: 300, 200: 620, 10: 560, 4: 130}


def fit(name):
    """every story message, speaker, sentence and place name in the language's font: [(too wide by, table, message, line)], the number checked"""
    lang = make_font.LANGS[name][0]
    inc = open(SRC + "/render/lang_font_%s.inc" % name, encoding="utf-8").read()
    adv = {chr(int(a, 16)): int(b) for a, b in re.findall(r"(?m)^\{(0x[0-9a-f]+),(\d+),", inc)}
    wide = {t: max((s for tt, m, l, f, s in make_font.texts.texts(lang) if tt == t and f == 0), key=lambda s: sum(adv.get(c, 6) for c in s)) for t in (4, 5, 6, 7, 8, 9)}
    sentences = {tuple(map(int, x.split())) for x in open(os.path.join(HERE, "sentences.txt")) if x[0] != "#"}
    tag = {"cha": wide[4], "par": wide[4], "ite": wide[6], "job": wide[7], "abc": wide[5], "abp": wide[9], "mag": wide[8]}
    out, n = [], 0
    for t, m, _, f, s in make_font.texts.texts(lang):
        k = 100 + f if t >= 100 else t
        ends = 2 if name == "es" and t == 4 else 0  # (a Latin letter's last column is blank: "Enmascarado" fills the names' column to the pixel)
        if k == 100 and (t - 100, m) in sentences:
            k = 200
        if t == 3 and s.count("\n") > 3 and name == "es":  # (a battle's message: the name and three lines, as the longest English one)
            out.append((0, t, m, "more than four lines: " + s.split("\n")[0]))
        if k not in ROOM or (t < 100 and f):
            continue
        s = re.sub(r"<(\w{3})<?[^<>]*>?>", lambda x: tag.get(x.group(1), "999"), s)  # (a value: three digits)
        # (a speaker's name: DrawMessageName's box grows with it, up to the message window's 0x1e0 less its own 0x30)
        room = 0x1e0 - 0x30 if k == 101 and name in WRAPPED else min(ROOM[k], WRAPPED[name]) if k == 100 and name in WRAPPED else max(ROOM[k], WIDER.get(name, 0)) if k == 100 and ROOM[k] > 400 else ROOM[k]
        for line in s.replace("\r", "").split("\n"):
            n += 1
            w = 2 * max(sum(adv.get(c, 6) for c in part) for part in (list(line) or [""] if k == 100 and name in ANYWHERE else line.split(" ") if k == 100 and name in WRAPPED else [line.rstrip(" ")]))
            if w - ends > room:
                out.append((w - room, t, m, line))
    return out, n


SRC = os.path.join(make_font.ROOT, "src")
STR = r'"((?:[^"\\\n]|\\.)*)"'


def code(path):
    return re.sub(r"(?m)^\s*//.*$|\s//(?=\s).*$", "", open(path, encoding="utf-8").read())


# A sentence of the port written straight into the code (user 2026-12-22: Quick Save's question stood in English in every language). Allowed:
# the words used when the data has no text (menu::Msg's and battle_system.cpp's: every language has them), the age notice (its table goes
# through Tr), the English help pages (pad_layout.cpp HelpPadLine; the others: lang::HelpLine), log lines.
LOOSE_OK = {"battle_system.cpp": ("Preemptive strike!", "Sneak attack!", "Back attack!")}
LOG = re.compile(r"printf$|puts$|getenv|strcmp$|static_assert$|Tr$|Sprintf|fail$|Unhandled$|Msg$")


def loose(text, canary):
    out = []
    for f, s in text.items():
        name = os.path.basename(f)
        if name in ("pad_layout.cpp", "main_live.cpp") or name.startswith(("event_sweep", "battle_sweep", "auto_")):
            continue
        if canary and name == "field_menu_pages.cpp":
            s = s.replace('lang::Tr("This will', '("This will')
        for m in re.finditer(STR, s):
            if not re.match(r"[A-Z][a-z]*[ ,'].*[a-z][.?!]$", m.group(1)) or m.group(1) in LOOSE_OK.get(name, ()):
                continue
            pre, depth, call = s[max(0, m.start() - 500):m.start()], 0, ""
            for k in range(len(pre) - 1, -1, -1):
                if pre[k] in ";{}":
                    break
                if pre[k] == ")":
                    depth += 1
                elif pre[k] == "(":
                    if depth == 0:
                        call = re.search(r"([\w:]*)\s*$", pre[:k]).group(1)
                        break
                    depth -= 1
            if not LOG.search(call):
                out.append((name, m.group(1)))
    return out


def main():
    name = sys.argv[1]
    body = code(SRC + "/game/lang_%s.inc" % name)
    rows = {}
    for en, x in re.findall(r"\{%s,\s*((?:%s\s*)+)\}" % (STR, STR.replace("(", "(?:", 1)), body):
        rows[en] = "".join(re.findall(STR, x))
    if "--list" in sys.argv:
        for en, x in rows.items():
            print("%s\t%s" % (en, x))
        return 0
    if "--canary" in sys.argv:
        rows.pop("Language")
    bad = []
    used = set()
    text = {f: code(f) for f in glob.glob(SRC + "/game/*.cpp")}
    for f, s in text.items():
        for m in re.finditer(r"(?:lang::)?\bTr\(([^;]*?)[,)]", s):
            for en in re.findall(STR, m.group(1)):
                used.add(en)
                if en not in rows and "lang.cpp" not in f:
                    bad.append("%s: no row for '%s'" % (os.path.basename(f), en))
    # (the tables whose entries go through Tr by a variable: the controls page's rows, the button pages' names, the tabs, the notice)
    s = text[SRC + "/game/pad_layout.cpp"]
    table = [x for r in re.findall(r"\{Act::[^\n]*", s) for x in re.findall(STR, r)] + re.findall(r'Group::\w+ \? "(\w+)"', s) + ["Menus"]
    s = text[SRC + "/game/config_screen.cpp"]
    table += re.findall(r'case Key::\w+: return "([^"]+)"', s) + re.findall(STR, re.search(r"kNames\[kTabs\] = \{(.*?)\}", s).group(1)) + ["Controller"]
    table += ["".join(re.findall(STR, re.search(r"kNotice =(.*?);", text[SRC + "/game/main_live.cpp"], re.S).group(1)))]
    bad += ["no row for '%s' (a table's)" % en for en in table if en not in rows]
    bad += ["%s: '%s' is shown without lang::Tr" % x for x in loose(text, "--canary-loose" in sys.argv)]
    everything = "\n".join(text.values())
    for en, x in rows.items():
        if en not in used and en not in table and '"%s"' % en not in everything:
            bad.append("a row nothing uses: '%s'" % en)
        if en.count("{}") != x.count("{}"):
            bad.append("'%s': another number of {}" % en)
    glyphs = {int(x, 16) for x in re.findall(r"(?m)^\{(0x[0-9a-f]+),", open(SRC + "/render/lang_font_%s.inc" % name, encoding="utf-8").read())}
    names = "".join(own for n, (_, _, own) in make_font.LANGS.items() if n != name)  # (the other languages' names in Settings: their own fonts')
    need = [c for c in make_font.characters(name) if chr(c) not in names or c in glyphs]
    bad += ["no glyph for U+%04X %s" % (c, chr(c)) for c in need if c not in glyphs]
    over, lines = fit(name)
    if "--canary" in sys.argv:
        ROOM[10 if name in WRAPPED else 100] = 200 if name in WRAPPED else 380
        over = fit(name)[0]
        print("canary: %d lines over a narrower window" % len(over))
    bad += ["%d px too wide: %d:%d '%s'" % x for x in over[:20]]
    for b in bad:
        print("FAIL lang %s: %s" % (name, b))
    print("lang %s: %d texts of the port, %d characters: %s" % (name, len(rows), len(need), "FAILED" if bad else "every one translated and with a glyph; %d lines of the data inside their windows" % lines))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
