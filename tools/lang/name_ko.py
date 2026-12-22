"""name_ko.py -- the replay of block lang_name_ko (Milestone 223): New Game to the first name entry in Korean, then the letters given picked on the
pad's page (field_menu_name.cpp kKorean, read from the source) behind the name that stands there, and OK.

usage: name_ko.py <letters> [--shot <png>]     (the shortest way from letter to letter: the page's own rules for the arrows)
"""
import collections
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import lang_run  # noqa: E402

src = open(os.path.join(HERE, "../../src/game/field_menu_name.cpp"), encoding="utf-8").read()
ROWS = re.findall(r'"([^"]+)"', src[src.index("kKorean[] ="):].split("}}")[0])[1:6]


def step(at, key):
    r, c = at
    if key in ("up", "down"):
        while True:
            r = (r + (5 if key == "up" else 1)) % 6
            if r == 5 or ROWS[r][c] != "\u3000":
                return r, min(c, 4) if r == 5 else c
    n = 5 if r == 5 else 13
    while True:
        c = (c + (n - 1 if key == "left" else 1)) % n
        if r == 5 or ROWS[r][c] != "\u3000":
            return r, c


def way(a, b):
    seen, todo = {a: []}, collections.deque([a])
    while b not in seen:
        x = todo.popleft()
        for k in ("up", "down", "left", "right"):
            y = step(x, k)
            if y not in seen:
                seen[y] = seen[x] + [k]
                todo.append(y)
    return seen[b]


base = next(r for r in lang_run.rows_of([]) if r["name"] == "name_entry")["replay"]
# (in run_tests.sh's runs two more message pages than the crawler's wait for the key before the page opens)
out, at, f = [x for x in base if int(x.split()[0]) < 6100] + ["6120 press confirm", "6240 press confirm"], (5, 4), 6360
for ch in list(sys.argv[1]) + ["OK"]:
    to = (5, 4) if ch == "OK" else next((r, row.index(ch)) for r, row in enumerate(ROWS) if ch in row)
    if ch == "OK" and "--shot" in sys.argv:
        out.append("%d screenshot %s" % (f, sys.argv[sys.argv.index("--shot") + 1]))
    for k in way(at, to) + ["confirm"]:
        out.append("%d press %s" % (f, k))
        f += 8
    at = to
print("\n".join(out + ["%d quit" % (f + 40)]))
