#!/usr/bin/env python3
"""check_textroom.py -- PHASE2.md section 3, TEXT ROOM AND ONE FONT (Milestone 154): every text inside an i-mode window keeps its room.

  check_textroom.py LOG [LOG ...]
      LOG holds a run's "textroom: <screen> room|touch|scale '<text>' ink l t r b win x y w h" lines (FFD_TEXTROOM_LOG=1, game/text_room:
      the text's ink at least 6 i-mode px from the side frames and 3 from the top / bottom ones, no two lines touching, every text at the one
      font size; the battle's windows: the rooms of the user's guide, M156). A violation in a one-line bar at the top (window top <= 36, height <= 24 i-mode px: the place-name banner, the battle's top
      bar, the menus' title and tab bars) counts for the screen "<screen>:topbar".
      DONE screens (fixed; must have 0 violations): every top bar, and the screens of DONE below. Every other screen's violations are printed
      as "OPEN <screen>: N" (the screens still to fix, PHASE2.md B4: they are listed in the summary, not passed silently).
T39 (Milestone 158): "vcentre" -- a message box's text block (dialog, fieldwin's full pages, sentence, choice, banner, pause) not centred
up and down: the room above its first line's cell and below its last differ by more than 1 i-mode px (game/text_room.cpp VCentred).
T109 (Milestone 182): "level" -- a one-line banner-like window (pause, banner, the battle's one-line windows <= 24 i-mode px tall) whose
text's INK (with its shadow) has more than 1 i-mode px more room above than below inside the 3-px frame (or less); those windows leave the
cell rule "vcentre" (capitals sat 1 i-mode px high under it: the user's PAUSE photo). Canary FFD_TEXTROOM_CANARY=level (the field's PAUSE 1 px up).
T60 (Milestone 169): "gap" -- two texts of one line on a menu page less than 6 free i-mode px apart; "slash" -- a "/" not straight
between its two values (more than 2 free px to the nearest text on either side).
T67 (Milestone 175): "gap" / "slash" on the Load / Save / Resume pages too (screen "save"; FFD_T67_CANARY=slash: layout.dat's places, the
"/" over the digits -> fails). T66 (Milestone 175): "outside" -- on the Load / Save / Resume pages a text in no window (FFD_T66_CANARY=rows: the file page's every member
row, the sixth one below the window -> fails).
T106 (Milestone 181): "keyhint" -- a key / button hint line ("B / X: back", "L / R: member", "Confirm: move") drawn on any screen but the
game's own help pages (the keys live on the Controls page's table; FFD_T106_CANARY=status / formation -> fails).
T88 (Milestone 179): "buttons" -- a row of buttons under a window (game/text_room.cpp Buttons): the boxes equally wide, 2 i-mode px apart,
the row's outer edges the window's, each label centred left / right (FFD_TEXTROOM_CANARY=buttons: one box 1 px narrower -> fails).
C2 (Milestone 190, THE LAYOUT RULES; game/text_room.cpp Layout): "handover" -- a hand's pixels over a text's letter or an icon;
"empty" -- a window with nothing in it for 8 logic ticks (textroom::MayBeEmptyNext marks the windows the game's own state may leave empty);
"winover" -- two windows of one screen overlapping with neither holding the other (the battle bar's shared 3-px borders allowed);
"rows" -- a run of four or more back-to-back rows of one list column not one step apart (canaries FFD_C2_CANARY in pad_crawl.py).
Canaries: FFD_TEXTROOM_CANARY=t60 (the party rows' old places: the maximum right-aligned away from the "/"),
FFD_TEXTROOM_CANARY=vcentre (the dialogue's lines 2 i-mode px lower), =small (the shop's help line at the small size), =frame (the shop's title 1 i-mode px into the frame) and
=namebox (M155: the field's name box and message window at their old sizes) -> fail."""
import collections, re, sys

DONE = {"shop", "config", "banner",  # (M154)
        "pause", "sentence", "worldmap", "dialog", "name", "fieldwin", "help", "controls", "save",  # (M155)
        "menu",  # (M156: the field menu's pages in THE T26 STYLE)
        "battle"}  # (M156: the battle's windows by the user's guide battle_bar_guide.gif; its rooms: game/text_room.cpp)
LINE = re.compile(r"textroom: (\S+) (room|touch|scale|vcentre|level|gap|slash|outside|nospace|buttons|keyhint|picandroid|picscale|picframe|picover|picoutside|picgap|handover|empty|winover|rows) '(.*)' ink (-?\d+) (-?\d+) (-?\d+) (-?\d+) win (-?\d+) (-?\d+) (-?\d+) (-?\d+)$")


def main(argv):
    logs = [a for a in argv[1:] if not a.startswith("--")]
    if not logs:
        print(__doc__)
        return 2
    seen, by = set(), collections.defaultdict(list)
    texts = pictures = 0
    for path in logs:
        try:
            lines = open(path, errors="replace").read().splitlines()
        except OSError:
            continue
        for line in lines:
            m = re.match(r"textroom: (\d+) texts in windows, \d+ violations(?:, (\d+) pictures)?", line)
            if m:
                texts += int(m.group(1))
                pictures += int(m.group(2) or 0)
                continue
            m = LINE.match(line)
            if not m or line in seen:
                continue
            seen.add(line)
            screen, kind = m.group(1), m.group(2)
            y, h = int(m.group(9)), int(m.group(11))
            if y <= 36 and h <= 24:
                screen += ":topbar"
            # (M156's "battle:short" -- the 640 x 384 view's bar -- is DONE since M173 (T57 (a)): its chosen rows' yellow copies move left
            #  only there; it counts as the screen "battle")
            elif screen == "menu" and kind == "gap" and int(m.group(10)) == 159 and int(m.group(6)) >= int(m.group(8)) + 159 - 11:
                # (T60, Milestone 169: the formation's 159-wide windows -- a job right-aligned at the room's edge after a long name: the
                #  longest name and job, 53 + 59 px, cannot stand on one line there with 6 free px: OPEN, listed in the summary)
                screen += ":formation"
            if kind == "winover" and screen == "battle":
                # (C2, Milestone 190: the battle's result windows -- the level-up window over the spoils windows, the original's stack
                #  through BattleResultDraw's places -- and the bar's neighbours at other sizes: T110's fixed windows decide them, M191)
                screen = "battle:winover"
            # (C2's "battle:rows" -- the original's step 21 = 10 / 11 i-mode px -- is DONE since M191: T117's EVEN SPACING, one whole-i-mode-px
            #  pitch per window; a "rows" find in the battle fails as on every done screen)
            if kind == "keyhint":  # (T106: on every screen, done or open)
                screen = "keyhint"
            by[screen].append((kind, line))
    bad = 0
    for screen in sorted(by):
        done = screen.endswith(":topbar") or screen in DONE or screen == "keyhint"
        if done:
            bad += len(by[screen])
            for _, line in by[screen][:6]:
                print("FAIL " + line)
        else:
            kinds = collections.Counter(k for k, _ in by[screen])
            print("OPEN %s: %d (%s)" % (screen, len(by[screen]), ", ".join("%s %d" % kv for kv in sorted(kinds.items()))))
    opened = sum(len(v) for s, v in by.items() if not (s.endswith(":topbar") or s in DONE or s == "keyhint"))
    print("textroom: %d logs, %d texts and %d member pictures in windows; done screens (%s, every top bar): %s; open: %d violations on %d screens" %
          (len(logs), texts, pictures, " ".join(sorted(DONE)), "%d violations: FAILED" % bad if bad else "0 violations",
           opened, sum(1 for s in by if not (s.endswith(":topbar") or s in DONE or s == "keyhint"))))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
