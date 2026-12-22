#!/usr/bin/env python3
"""art_check.py -- each language's own pictures (PHASE3.md JAPANESE'S OWN PICTURES, THE OTHER LANGUAGES' OWN PICTURES).

usage: art_check.py <language 0..5> <out> [--jobs N] [--canary]
Plays (the port alone, every frame drawn): the 43 events that ask for the language (lang_events.txt: the title logo and the cards of every
chapter), the title, a battle with a miss and one with a stun, the Ability and Status pages. FFD_CARD_LOG names each language-bound
picture as it is drawn (efcimg3 sheets, the MISS / STUN words' row, icon_all's headings). Every picture of OWN[language] must be seen, none of
another language's. --canary: FFD_JA_ART_CANARY=1 (a picture's language swapped) must fail.
"""
import os
import subprocess
import sys
import types
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, "../parity")]
import event_sweep  # noqa: E402
import lang_run  # noqa: E402

# The two staff rolls (7,501 ticks each): block lang_events compares them; no card of their own but THE END / FIN (the French check needs one).
LONG = {"14:1405:1", "14:7777:1"}
CARDS = "efcimg3_%d_0"
HEADS = {"icon_all job", "icon_all ability"}
# (PlayMissEfc / PlayStanEfc: the word's row (176 + 16 * language; Korean 160) = the row from 160)
WORDS = {l: {"%s row %d %s" % (w, r, how) for w in ("miss", "stun")} for l, r, how in
         ((0, 1, "imode"), (1, 2, "imode"), (2, 3, "android"), (3, 4, "android"), (4, 5, "android"), (5, 0, "android"))}
# (efcimg3 27..30, the cards 終章 / 前編 / 決戦！アヴァロン帝国 / 後編: no effect of btlefc_sp.dat names them -- `ffd --effect-play` over every effect of every
# kind, Milestone 221 --, so 1.2.0 never shows them, in no language. 35, the illustration's copyright, is in every language's ending.)
OWN = {
    0: {CARDS % n for n in (0, 1, 36, 2, 7, 12, 17, 22, 44, 49, 54, 59, 64, 69, 74, 79)} | HEADS | WORDS[0],
    1: {CARDS % n for n in (38, 39, 5, 10, 15, 20, 25, 42, 43, 47, 52, 57, 62, 67, 72, 77, 82)} | WORDS[1],
}


# French (Milestone 222): the title is English's (0x4b), its cards, FIN in the staff roll's place of THE END (33: never in
# French; the English run leaves the staff rolls out). 42 / 43 ("A Dragon's Love", "Light") are English words, shown in English only.
OWN[2] = {CARDS % n for n in (38, 39, 6, 11, 16, 21, 26, 48, 53, 58, 63, 68, 73, 78, 83, 34)} | WORDS[2]

# Simplified / Traditional Chinese and Korean (Milestone 223): the title is English's, THE END is 33 (no word of their own: never FIN), 13 cards each.
OWN[3] = {CARDS % n for n in (38, 39, 3, 8, 13, 18, 23, 45, 50, 55, 60, 65, 70, 75, 80)} | WORDS[3]
OWN[4] = {CARDS % n for n in (38, 39, 4, 9, 14, 19, 24, 46, 51, 56, 61, 66, 71, 76, 81)} | WORDS[4]
# (Korean: the scripts' variable 5:4 is English's 1 there -- field_var.cpp, VERIFIED --, so the original shows its English 42 / 43 too)
OWN[5] = {CARDS % n for n in (38, 39, 42, 43, *range(108, 121))} | WORDS[5]


def main():
    lang, out = int(sys.argv[1]), os.path.abspath(sys.argv[2])
    jobs = int(sys.argv[sys.argv.index("--jobs") + 1]) if "--jobs" in sys.argv else 16
    ffd = lang_run.ROOT + "/build/lang/ffd"
    os.makedirs(out, exist_ok=True)
    cards = out + "/cards.txt"
    open(cards, "w").close()
    env = dict(FFD_LANGUAGE=str(lang), FFD_CARD_LOG=cards, FFD_EVT_DRAW="1")
    if "--canary" in sys.argv:
        env["FFD_JA_ART_CANARY"] = "1"
    os.environ.update(env)
    fight = ["%d press confirm" % f for f in range(60, 2990, 20)] + ["3000 quit"]
    pages = [r for r in lang_run.rows_of([]) if r["name"] in ("menu_9_2", "save_deep_9", "l_title")]
    status = dict(name="status", args=lang_run.FIELD + " --size 854x480", env="", allow=None,
                  replay=["40 press menu", "110 press down", "120 press down", "130 press down", "150 press confirm", "180 press confirm", "220 press right", "280 quit"])
    battles = [dict(name="fight_%d" % n, args="--scene field --mute --battle %d --party 0,1,2,3,4 --size 640x384" % n, env="", allow=None, replay=fight) for n in (1, 153, 159, 237)]
    if lang == 0:
        pages = [dict(r, replay=r["replay"] if "--scene field" in r["args"] else lang_run.later(r["replay"], 180)) for r in pages]
    bad = []
    with ThreadPoolExecutor(jobs) as ex:
        runs = ex.map(lambda r: (r["name"], lang_run.one(r, out, lang_run.ROOT, env, "")), pages + [status] + battles)
        a = types.SimpleNamespace(mode="trace", ffd=ffd, out=out + "/events", jobs=jobs, no_field=False, port_timeout=600, timeout=600, shots=0, seen=[], ffd_args=["--size", "640x384"])
        os.makedirs(a.out, exist_ok=True)
        s = event_sweep.Sweep(a)
        items = [(s.by[tuple(map(int, l.split(":")))], 0) for l in open(HERE + "/lang_events.txt") if l.strip() and l[0] != "#" and (l.strip() not in LONG or lang == 2) and "--canary" not in sys.argv]
        plays = [ex.submit(s.play, "e%d" % k, p, False) for k, p in enumerate(event_sweep.chunks(items, 1))]
        n = sum(len(p.result()[0]) for p in plays)
        bad += ["%s: exit %d" % x for x in runs if x[1]]
    seen = {l.strip() for l in open(cards)}
    others = set().union(*(v for k, v in OWN.items() if k != lang)) | set().union(*(v for k, v in WORDS.items() if k != lang))
    others |= {CARDS % 33} if lang == 2 else {CARDS % 34}
    bad += ["never drawn: " + x for x in sorted(OWN[lang] - seen)] + ["another language's picture drawn: " + x for x in sorted(seen & (others - OWN[lang]))]
    if n < len(items):
        bad.append("%d of %d events played" % (n, len(items)))
    for b in bad:
        print("FAIL art of language %d: %s" % (lang, b))
    print("art of language %d: %d events, %d of its %d pictures seen, also %s: %s" %
          (lang, n, len(OWN[lang] & seen), len(OWN[lang]), sorted(seen - OWN[lang]), "FAILED" if bad else "passed"))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
