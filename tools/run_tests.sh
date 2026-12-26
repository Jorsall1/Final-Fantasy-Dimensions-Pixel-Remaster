#!/usr/bin/env bash
# run_tests.sh -- the CLAUDE.md recursive test loop: build Debug with
# -fsanitize=address,undefined and run headless (SDL offscreen) checks.
# Exit status is non-zero if any build, run, sanitizer or image check fails.
#
# usage: tools/run_tests.sh [--skip-build] [--fast] [--replays-only] [--jobs N]
#   --replays-only: the targeted rerun after a fix (with --skip-build): no unicorn suite, everything else.
#   --fast: every older parity suite at ~10% of its cases (0 mismatches and the canaries still required; the
#           coverage gates only in full runs), the current milestone's suite at full size, all replays.
#   --jobs N: the job pool's slots (default 32: 24 to 28 threads busy). A replay block takes 1 slot; a suite 1 in FAST runs, 3 in full
#           runs (memory), the suites that start many processes of their own 4 to 6. --jobs 1 runs everything one by one.
#   --only t_block,suite_x: just these and the blocks they read (a rerun after a fix).
# How it runs (CLAUDE.md "PARALLEL TESTS"): the script first reads top to bottom: it writes the replay scripts and defines the
# blocks (block <name> [the blocks it needs]; t_<name>() { the runs and their checks }) and the suites (suite_<name>). Then
# run_pool runs blocks and suites together, the longest of the last run first; every one has its own output files and save
# folder. Pacing / timing checks run alone after the pool. $OUT/suites/<name>.time holds each one's seconds, <name>.mem its peak MB
# (T134, M196: tools/pool_mem.py; build/test_times "name seconds peak"; a block starts only with 2 GB left after its peak: run_pool).
# A new replay: put its run and its checks into a block of its own (its last line ":"); a file another block reads is written outside the blocks.
set -euo pipefail
cd "$(dirname "$0")/.."

BUILD=build/debug
OUT=build/test
SKIP_BUILD=0
REPLAYS_ONLY=0  # --replays-only: every replay / draw / interp / pacing check, no unicorn suite (after a targeted fix)
FAST=0       # --fast: the older parity suites at ~10% of their cases, their coverage gates off (tools/parity/emu_fast.sh)
JOBS=32      # the job pool's slots (--jobs)
ONLY=""      # --only t_art,suite_text: just these and the blocks they read, then stop (a rerun after a fix; not a test run)
while [[ $# -gt 0 ]]; do
    case "$1" in
        --skip-build) SKIP_BUILD=1 ;;
        --fast) FAST=1 ;;
        --replays-only) REPLAYS_ONLY=1 ;;
        --jobs) JOBS=${2:?--jobs N}; shift ;;
        --only) ONLY=${2:?--only t_block,suite_x}; shift ;;
        *) echo "usage: tools/run_tests.sh [--skip-build] [--fast] [--replays-only] [--jobs N] [--only t_block,suite_x,...]"; exit 2 ;;
    esac
    shift
done
export FFD_FAST=$FAST
# FAST mode still runs these suites at full size with every gate (CLAUDE.md "Rare-path test cases": the harnesses
# whose ported code, hooks or generators changed this milestone). Milestone 92: emu_fdraw (new) and emu_charact (the
# chara animators became whole MtxAnmCtrl images). Milestone 94: emu_efc only (the new starters; no other harness changed).
# Milestone 95: emu_efc kept, emu_fusion and the emu_ticks whole-battle replays (new).
# Milestone 96: emu_ticks (the draw state / target draw), emu_btldraw (SelectTargetDraw op 12), emu_btlact and
# emu_btlinit (BTLACT::Init's animator Initialize, SetBtlEnemyParam's CopyAnimeData hooks).
# Milestone 97: emu_efc (the effect draw, the texture references, the image loaders, the sprite manager) and emu_ticks
# (the per-tick sprite pass's state writes).
# Milestone 98 (reset per the test economy): emu_mapchg (new) and emu_charact (game/field_charscript.cpp's
# MoveScriptChara gained MAP_WRITE / MAP_FLAGS_CHANGE; fieldchr::Layer gained its +0x08 / +0x0c rates).
# Milestone 99 (reset): no parity harness's ported code or hooks changed (B6 is renderer-only; the A1 audit's
# reruns are listed in the summary).
# Milestone 101 (reset): suite_efc and suite_menu (their harnesses now run sharded, S1: run at full size once to
# check the sharded gates); no ported code changed (B7 is presentation only).
# Milestone 102 (reset): suite_ref (new: the reference kinds / CheckEventAppear, game/field_ref.cpp); no other
# harness's ported code or hooks changed (the EventSystem / FieldScene changes are the live forwarders).
# Milestone 104 (reset): suite_fieldefc (new: the field effects / background anime / far backdrop / ENCOUNT /
# SetMapChange / loaders, game/field_effect.cpp + field_load.cpp), suite_ticks (the battle set-up's live words) and
# suite_tick (fieldmode::SetMapChange runs field_load.cpp's). tools/run_suites.sh reruns single suites.
# Milestone 107 (reset): suite_sound and suite_scene (new), suite_fieldtick (the battle pause and its reload), suite_btlact
# (the death bursts' spawn hook).
# Milestone 108 (reset): suite_save (new: save.bin and the save scene) and suite_fieldtick (loaded and resumed games).
# Milestone 109 (reset): suite_mapload (new: LoadMap, the field's setup / release, the script buttons), suite_page (new: the
# menu's Config / Quick Save / Help / memory / world map pages), suite_fieldtick (InitInit / LoadMap live, menu visits).
# Milestone 110 (reset): suite_view (new: the menu pages' draw functions), suite_btltrans (new: the battle looks, the field's
# element, the script effects) and suite_ticks (the live hooks of both, a battle with script effects).
# Milestone 111 (reset): suite_view (the cursor functions, the Job / Equip / shop / Help / name input / world map pages) and
# suite_ticks (StepDrawGfx keeps the step's cursors).
# Milestone 112 (reset): suite_btlwin, suite_flow (new), suite_view (DrawConfig), suite_ticks (the battle's draw pass: the enemy
# groups, the background effects) and suite_fieldtick (formation, shop, name input and a script's save through the menu pause).
# Milestone 113 (reset): suite_title (new: GameClass's main function, the boot logos, the title, the save list's pictures), suite_view
# (the save scene and the dialog) and suite_fieldtick (GAME_CLEAR's save, QUIT_TITLE, the title's own timing before a loaded game).
# Milestone 114 (reset): suite_lib, suite_run (new), suite_script (MEMBER_ENTRY reads GetCharaData), suite_member (Tables::Parse reads the
# monsters through LoadMonsterData) and suite_fieldtick (GameClass::run live: the keys' repeat, the play time).
# Milestone 115 (reset): suite_sweep (new: whole battles over the data), suite_btlact (the waiting effects' release, the second damage
# number's delay) and suite_btlinit (AppearBtlCharacter), suite_ticks (its trace compares the whole actor records and the sounds).
# Milestone 116 (reset): suite_fieldtick (the transition's real effect, every wait, GameClass's records), suite_ticks and suite_sweep (the
# battle starts with the bag's gil), and the suites of the helpers the GLUE sweep made VERIFIED: suite_btlact, suite_btlinit,
# suite_fusion, suite_btlmodel, suite_btldraw, suite_bsc, suite_btlwin, suite_text.
# Milestone 117 (reset): suite_events and suite_scenarios (new), suite_party (GetPartyMemberID's place -1), suite_fieldtick (the connect
# pause, the direction keys' trigger bits).
# Milestone 118 (reset): suite_leaf (new), suite_mode (FieldScene), suite_member (Tables::Parse reads the levels with ReadLevelData), suite_fdraw
# and suite_palette (they call MATH_MINF / MATH_MAXF now).
# Milestone 124 (reset): none (drawing only: the renderer, the field and battle adapters).
# Milestone 120 (reset): none (no ported code or hook changed: the art loader, the art table).
# Milestone 132 (reset): none (drawing only: the charas' place, the tilted view's shake). suite_fieldtick has seven runs more.
# Milestone 131 (reset): none (tile pictures and their table only).
# Milestone 130 (reset): suite_fieldtick (the event host's MoveScript; the trace keeps the page).
# Milestone 129 (reset): suite_ticks (the target window's side buttons, the d-pad's moves in the trace).
# Milestone 128 (reset): suite_texts (new), suite_text.
# Milestone 127 (reset): none (the presentation clock and the map chip table only).
# Milestone 125: suite_fieldtick (ModeHost's GetColor and ResetSystemMenuButtonState; the trace has the fog's word and the buttons' colours).
# Milestone 142 (reset): suite_ticks (the battle pad hooks: the command list in two columns, its Escape holds the Run button).
# Milestone 144 (reset): suite_ticks (the battle pad hooks: the lists in the bar, the hands' window; JobsMenuEquipList's constructor hook; emu_ticks.py replays the hand tap).
# Milestone 146 (reset): suite_ticks (the Run button's canary hook; T4's escape traces) and suite_fieldtick (the field's live hosts: T3's dash
# around MoveMainProcess and in AnimeExec, T17's key in the message host; all inert under FFD_ORIGINAL=1).
# Milestone 148 (reset): none (the sound backend's trace / self-test, the system pictures' reasons, the file-open log: no ported code or hook).
# Milestone 149 (reset): none (T10 / T11: the Config page, config.ini's rows, the frame cap, the platform's button tables: no ported code or hook).
# Milestone 152 (reset): none (B2: the menu pages in THE T26 STYLE, the pad keys of the live page host only: no ported code or hook).
# Milestone 154 (reset): none (B4's first part: T34's top bars, TEXT ROOM's places and check, T30's job sheets: drawing and art only).
# Milestone 157 (reset): none (T36 the party drawn on the right, T32 the F-Ability replay: drawing, logs and replays only; suite_ticks gets
# the fability trace).
# Milestone 158 (reset): suite_menu (emu_menu's directed job_empty cases, T40: the empty job list's Confirm in the original). Run with
# FAST_FULL=suite_menu.
# Milestone 159 (reset): suite_ticks (the battle pad hook TargetWidgetUpdate: the command list's hand follows a changed list -- Memorandom; T33's
# blocks t33_0..3 replay every command on the original themselves). Run with FAST_FULL=suite_ticks.
# Milestone 160: the FULL run (every 10th milestone); emu_ticks.py got strcat / __strcat_chk hooks (suite_ticks: FAST_FULL=suite_ticks next time).
# Milestone 161 (reset): none (T50 the Cheat tab: an ENHANCEMENT module game/cheats beside the verified code, no ported code or hook changed;
# its blocks t50_* + t50 run at full size anyway).
# Milestone 162 (reset): none (T53 the airship's buttons: the pad adapter and the buttons' drawing; a read-only adapter beside the verified
# SelectedEvent; the new block t53 compares its three runs with the original itself).
# Milestone 164 (reset): suite_events (game/event_sweep.cpp got the plan's "shot" step; the new blocks t33l_0 / t33l_1 / t33l_job run the
# sweep's items on the original themselves). Run with FAST_FULL=suite_events.
# Milestone 166 (reset): none (log lines and the battle trace's optional U line beside the verified code; emu_ticks.py reads U lines only
# when a trace has them: FFD_BTL_LIST=1 in block t33mg_btl; the new blocks t33mg_btl / t33ab_* / t33l_job's jobchange compare with the original themselves).
# Milestone 167 (reset): none (STEP 4: test logs beside the verified code -- FFD_MENU_OPS, FFD_MENU_FN_CANARY; the new blocks step4_a / step4_b
# compare with the original themselves).
# Milestone 168 (reset): suite_fieldtick (emu_fieldtick.py's new H line: a menu visit's CallItemEvent; the new blocks step4_c / step4_d
# compare with the original themselves). Run with FAST_FULL=suite_fieldtick.
# Milestone 171 (reset): suite_fieldtick (emu_fieldtick.py names the function and caller of a NULL read in an item's report; the new
# blocks t8 / t55c compare with the original themselves; field_scene.cpp's Start-pause skips a KEY_INPUT wait). Run with FAST_FULL=suite_fieldtick.
# Milestone 173 (reset): suite_ticks (emu_ticks.py answers the original's NULL read in BSC_SetPaletteFade @ 0x3aaaf4 and names it; the new
# blocks t57c / interp_msg / sprites; FFD_SPRITE_LOG / FFD_SPRITE_CANARY, FFD_INTERP_CANARY=3, FFD_ART_CANARY=feet, FFD_TEXTROOM_CANARY=short
# beside the verified code). Run with FAST_FULL=suite_ticks.
# Milestone 174 (reset): none (T63 the held weapon / the effects' shift, T64 the field scissor adapter, T65 the townspeople cells: drawing
# adapters and logs beside the verified code; --member-word's s16 form; the new blocks t63_* / t64 / t65 run at full size anyway).
# Milestone 177 (reset): none (T80 a log line in the field sprite drawing + t65_poses over every walking-sheet kind, T81 the gil box and T82
# the choice rows in the port's window adapters: no ported code or hook changed; the new blocks t80 / t81 / t82 run at full size anyway).
# Milestone 178 (reset): none (T85 an ENHANCEMENT beside the verified CHARA_SPEED_CHANGE in the port's script adapter -- game/original_fixes,
# off under FFD_ORIGINAL --, T84 the lead look's rule, T83 / T86 presentation; the new blocks t84 / t85 / t83 / t86 run at full size anyway).
# Milestone 179 (reset): suite_fieldtick (T87 the field's key adapter on a vehicle, T89 the trigger host's IsMovePlayerActive for the
# verified DrawMoveTriggerDamage; the new blocks t87_* / t89 compare with the original themselves). Run with FAST_FULL=suite_fieldtick.
# Milestone 180 (reset): suite_fieldtick (T89 (b): the field trace and emu_fieldtick.py both gained the fade block "fade:" F+0x1c..+0x40;
# T93's menu member list, T94's save key beside MovePlayer, T95's target wrap in the pad layer; blocks t89b / t93 / t94 / t95 compare with
# the original themselves). Run with FAST_FULL=suite_fieldtick.
# Milestone 182 (reset): suite_fieldtick (emu_fieldtick.py compares a T line's values part by part, not its spacing; T70 (a)'s effect
# billboards, T108 / T113's holds and T109's PAUSE place are drawing only; block t70 runs emu_fieldtick on the map 1698 walk itself).
# Run with FAST_FULL=suite_fieldtick.
# Milestone 184: the battle pad layer plays SE 1 on a taken pick (T114: battle_system.cpp, outside the verified code; the trace's Z lines are the
# verified hooks' only), GameCore::PlayUi = the SE bank (T102 (b)). Run with FAST_FULL=suite_ticks.
# Milestone 185: emu_fieldtick.py compares the field trace's sound orders (U lines, T102 (a)) with the original's SoundCtrlClass calls.
# Run with FAST_FULL=suite_fieldtick.
# Milestone 187 (reset): none (T120's rest: FieldScene::DeckLog and the loaded-party log line are test logs beside the verified code,
# picgap a TEXT ROOM rule; the new blocks party8_deck / party8_save / party8_shops / step4_p8 compare with the original themselves).
# Milestone 188 (reset): c3 -- the pad crawler's new rules and routes (blocks c3_0..3 at full size: run with FAST_FULL=c3); no ported code.
# Milestone 189 (reset): none -- T121's gate (blocks reach_0..3 / reach / reach_canary: always full size, logs beside the verified code) and
# the --party-group switch; c3 at its FAST size.
# Milestone 190 (reset; the FULL run): none -- C2's layout rules (game/text_room: handover / empty / winover / rows, the crawler's textroom
# rule and step textroom carry them; canaries FFD_C2_CANARY in pad_crawl.py's table, block c3_canary), T97 (a), T99, T111, T112, T109's
# banners: drawing, pad layer and logs beside the verified code (blocks t99, t111, t38's T112 check, t109's banner runs).
# Milestone 195 (reset): none -- T131 / T132 / T133 (the bar's help line, the command window per member, one name per row): drawing and logs
# beside the verified code (blocks t193 / t195 at full size, as every block).
# Milestone 196 (reset): none -- T134 (the memory-aware pool, the long blocks sharded: t33l_0..3 + t33l_canary, reach_0..7,
# c3_canary_0 / _1, t108_60 / _240 / _canary, t66_j0 / _j1 + t73, t77_canary) and T119 (4)'s s4_tp_nomp: tests only, no ported code.
# Milestone 202 (reset): suite_fieldtick (T142: the field's key adapter -- T47's kept A on a vehicle cell goes to T125's vehicle key A;
# the new blocks t142 / t202g / t202c / t202s compare with the original themselves). Run with FAST_FULL=suite_fieldtick.
# Milestone 203 (reset): suite_fieldtick (T118: the field trace's T lines carry each layer's scroll record "camN" on both sides --
# game/field_scene.cpp and emu_fieldtick.py). Run with FAST_FULL=suite_fieldtick.
# Milestone 204 (reset): suite_fieldtick (THE CAMERA: FieldClass+0xc / +0x10 the original's 640 x 384, the renderer's own widened copy;
# emu_fieldtick.py counts a camera mismatch as a state mismatch again). Run with FAST_FULL=suite_fieldtick.
# Milestone 205 (reset): none (T145: an MFi reader + synth in src/audio and the field script's SE adapter -- ENHANCEMENT beside the verified
# sound control, off under FFD_ORIGINAL; no ported code or hook changed; the new block t145 runs at full size anyway).
# Milestone 206 (reset): none (T118's open list closed in the checker tools/t118/draw_check.py; the sprite log's "W" line is a test log
# beside the verified drawing; no ported code or hook changed; block t118 runs its sample at full size as every block).
# Milestone 211 (reset): none (C1's tool: the original's text masked, a resampled draw's sampling pixels, the opening's real-play frames;
# the port names the 3D structures' boxes as known (V5) in its C1 shot only; no ported code or hook changed).
# Milestone 213 (reset): none (T151: chip_table.txt's rows for 248 animated chips' odd frames + the ODD FRAME gate (chip_search/odd_frames.py) in
# block art_chips; T150: battle_sweep.py's group alljobs (a plan; the emu side unchanged) in blocks t150b_0..3, block t150g; T152: the sell list's
# view words (the port's LayoutWords) and its seventh row's right cell drawn (ENHANCEMENT), block t152; no ported code or hook changed).
# Milestone 214 (reset): none (T150 WEAPONS: battle_sweep.py alljobs equips both users (a plan), the sweep's art log marks each battle and
# its "over" line counts weapon draws (test output only), check_t150.py's weapon gate, canary noweapon in block t150b_2; no ported code or hook changed).
# Milestone 215 (reset): none (G4b (2): tools/c1/real_play.py, C1 over the replays' field frames, block c1real; no game code, ported code or hook changed).
# Milestone 216: "t153" (T153: blocks t153s_* / t153g_*, new; battle_sweep.py's --check compares what a battle leaves; no ported code or hook changed).
# Milestone 217: "t155 t154 t96" (new blocks; no ported code or hook changed; suite_* as before).
# Milestone 221 (reset): suite_fieldtick (emu_fieldtick.py: FFD_LANGUAGE, the language's glyph widths; the field's live hosts: the other
# languages' texts; LanguageChanged). Its blocks: english_lock_*, lang_ja_*, lang_texts, lang_switch, lang_events, ja_art. FAST_FULL=suite_fieldtick.
# Milestone 223 (reset): emu_fieldtick.py knows the Chinese and Korean glyph widths (no ported code or hook changed; blocks lang_events_* compare). FAST_FULL empty.
# Milestone 222 (reset): emu_fieldtick.py knows French's glyph widths (no ported code or hook changed; blocks lang_events_fr / lang_events compare). FAST_FULL empty.
# Milestone 218: none (T157: game/all_jobs' starter skills, blocks t157*; T158: the menu host's answer for a refused discard, block t158; no
# ported code changed; the common events and the auto-player are test drivers).
FAST_FULL="${FAST_FULL-}"
# Milestone 105 (reset): suite_script, suite_load and suite_fieldtick (new), suite_member (Tables::Parse: the unused item ids).
# ccache for the parity case binaries too (CMakeLists.txt uses it for the game).
CCACHE_BIN=$(command -v ccache || { [[ -x build/tools/ccache ]] && echo "$PWD/build/tools/ccache"; } || true)
CASE_CXX="${CCACHE_BIN:+$CCACHE_BIN }${CXX:-g++}"
if [[ $SKIP_BUILD -eq 0 ]]; then
    cmake -S . -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=Debug >/dev/null
    cmake --build "$BUILD"
fi
# (Milestone 221: the optimised build of tools/lang/lang_run.py, made here once; its blocks use it as it is)
if [[ $SKIP_BUILD -eq 0 || ! -x build/lang/ffd ]]; then python3 tools/lang/lang_run.py build x; fi
mkdir -p "$OUT"
# Every run starts without the last one's results: a block that reads a file nobody wrote in this run fails.
find "$OUT" -maxdepth 1 -type f \( -name '*.log' -o -name '*.txt' -o -name '*.btl' -o -name '*.ft' -o -name '*.shake' -o -name '*.aud' -o -name '*.anm' \
    -o -name '*.png' -o -name '*.bin' \) -delete

# i-mode chip atlases from the user's i-mode map renders (assets/imode_extract/,
# tools/build_imode_chips.py): regenerate when missing. Runs before the
# global ASan preload below, which shell tools and Python must not inherit.
if [[ -d assets/imode_extract/maps && ! -f assets/imode_chips/report.txt ]]; then
    ASAN_OPTIONS=detect_leaks=0 LD_PRELOAD="$(${CXX:-g++} -print-file-name=libasan.so)" "./$BUILD/ffd" --dump-maps build/maps.txt >/dev/null
    names=$(awk '/^map/{if($6>=0)print "mc"$6"_"$7".dat"; if($8>=0)print "mc"$8"_"$9".dat"}' build/maps.txt | sort -u | paste -sd,)
    ASAN_OPTIONS=detect_leaks=0 LD_PRELOAD="$(${CXX:-g++} -print-file-name=libasan.so)" "./$BUILD/ffd" --dump-texture "$names" build/mc >/dev/null
    python3 tools/build_imode_chips.py >"$OUT/imode_chips.log" 2>&1 &&
        head -1 "$OUT/imode_chips.log" || { echo "FAIL build_imode_chips"; tail -5 "$OUT/imode_chips.log"; exit 1; }
fi

# i-mode monster sprites matched to the Android monster sheets
# (tools/build_imode_battle.py): regenerate when missing.
if [[ -d assets/imode && ! -f assets/imode_battle/report.txt ]]; then
    mkdir -p build/mon
    names=$(for i in $(seq 0 255); do for p in 0 1 2 3 4 5 6 7; do printf 'mon%d_%d.dat,' "$i" "$p"; done; done)
    ASAN_OPTIONS=detect_leaks=0 LD_PRELOAD="$(${CXX:-g++} -print-file-name=libasan.so)" "./$BUILD/ffd" --dump-texture "$names" build/mon >/dev/null 2>&1 || true
    python3 tools/build_imode_battle.py >"$OUT/imode_battle.log" 2>&1 &&
        head -1 "$OUT/imode_battle.log" || { echo "FAIL build_imode_battle"; tail -5 "$OUT/imode_battle.log"; exit 1; }
fi
# i-mode battle backdrops assembled from the scratchpad layouts
# (tools/build_imode_battle_bg.py): regenerate when missing.
if [[ -d orig/imode && ! -f assets/imode_battle/bg_report.txt ]]; then
    python3 -I tools/build_imode_battle_bg.py >"$OUT/imode_battle_bg.log" 2>&1 &&
        head -1 "$OUT/imode_battle_bg.log" || { echo "FAIL build_imode_battle_bg"; tail -5 "$OUT/imode_battle_bg.log"; exit 1; }
fi

export SDL_VIDEODRIVER=offscreen
# Saves go to a scratch folder (game/save_data.h): no save unless a test makes one.
export FFD_SAVE_DIR="$PWD/$OUT/save_none"
# (Milestone 145) the port's behaviour features (T6 the Autosave entry, T18 Save Anywhere, ...: CLAUDE.md ENHANCEMENT) off in every run: the
# original's behaviour; only their own blocks run them (FFD_ORIGINAL= on the run's line).
export FFD_ORIGINAL=1
export FFD_LOG_FULL=1  # (T56: the full log for every run here; block t56 switches it off for its quiet runs)
rm -rf "$OUT/save_none" "$OUT/save_test" "$OUT/learn_save"
export ASAN_OPTIONS=detect_leaks=1:abort_on_error=0:strict_string_checks=1
export UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1
export LSAN_OPTIONS="suppressions=$PWD/tools/lsan.supp:print_suppressions=0"
# Keep Mesa resident through exit so lsan.supp can match it (see lsan.supp).
preload="$(${CXX:-g++} -print-file-name=libasan.so)"
for lib in /lib/x86_64-linux-gnu/libgallium-*.so /lib/x86_64-linux-gnu/libEGL_mesa.so.0; do
    [[ -e "$lib" ]] && preload+=" $lib"
done
export LD_PRELOAD="$preload"

# Audit A1 (Milestone 99): emu_core.call loads x0..x7; every call with more than 6 integer arguments is listed here.
export FFD_A1_LOG="$PWD/$OUT/a1_calls.log"
rm -f "$FFD_A1_LOG"
fail=0
rm -f "$OUT/failed_steps"
# Every check that fails goes through here: the flag plus the step's line (or name) for the list at the end (Milestone
# 105: no failure without a name). A canary's expected failure never calls it.
# (Milestone 113: an error of the script itself -- set -e -- names its line; no failure may be silent.)
trap 'echo "TESTS FAILED -- the script stopped at line $LINENO: $BASH_COMMAND" | cut -c1-200' ERR
set -E
step_failed() { fail=1; echo "$1" >>"$OUT/failed_steps"; }
n() { if [[ $FAST -eq 1 ]]; then echo $(( ($1 + 9) / 10 )); else echo "$1"; fi; }  # a suite's case count (FAST: ~10%, the test economy)
cn() { if [[ $FAST -eq 1 && $1 -gt 100 ]]; then echo 100; else echo "$1"; fi; }  # a canary run's cases (FAST: 100, test economy)
covq() { [[ $FAST -eq 1 ]] || grep -q "$@"; }    # coverage gates: full runs only
covqF() { [[ $FAST -eq 1 ]] || grep -qF "$@"; }
# Every child ends with its run (PARALLEL TESTS (6)): --pdeathsig kills it when the process that started it dies; the suites
# start their harnesses with "env -u LD_PRELOAD ...", so this covers them too. A run of the game also has a time limit.
env() { command setpriv --pdeathsig KILL env "$@"; }
ffd() { env -u LD_PRELOAD timeout -k 5 900 setpriv --pdeathsig KILL env LD_PRELOAD="$LD_PRELOAD" "./$BUILD/ffd" "$@"; }
BLOCKS=()            # the replay blocks in the script's order
declare -A NEEDS     # name -> the blocks whose files it reads
block() { BLOCKS+=("t_$1"); NEEDS[t_$1]="${*:2}"; }
# The blocks whose traces the suites read.
NEEDS[suite_ticks]="battle_columns battle_hands run_away target_both target_friends target_fire target_undead target_back target_attack battle battle_surprise battle_pause battle_ko battle_magic battle_row battle_item growth battle_speed sw_a sw_c battle_cure
    battle_sfx battle_bgefc battle_throw battle_element battle_copyanm_canary battle_palette_canary battle_efc_canary field_anm field_anm_canary fability"
NEEDS[suite_fieldtick]="tick_town tick_world tick_scene tick_stairs tick_inn tick_encount tick_opening tick_harbour load resume castle
    tick_menu tick_wmap tick_help tick_party tick_shop tick_save tick_clear tick_rest tick_canary tick_fog shake shake_kinds"
NEEDS[suite_spar]="opening"
NEEDS[suite_texts]="text_probe"
NEEDS[suite_openings]="openings"
slots_of() {  # the slots a block / suite takes: about the processes it keeps busy
    case "$1" in
        suite_finale | suite_events | suite_scenarios | suite_sweep | suite_efc) slots=6 ;;
        suite_view) slots=4 ;;
        suite_*) slots=$((FAST == 1 ? 1 : 3)) ;;
        t_openings) slots=$((FAST == 1 ? 1 : 4)) ;;
        *) slots=1 ;;
    esac
    ((slots <= JOBS)) || slots=$JOBS
}
cpu_time() { read -r _ u n s idle _ </proc/stat; busy=$((u + n + s)) all=$((u + n + s + idle)); }
mem_free() { local k v; while read -r k v _; do [[ $k == MemAvailable: ]] && free_mb=$((v / 1024)); done </proc/meminfo; return 0; }
declare -A RUNNING=()  # pid -> block / suite
pool_kill() { local p; for p in "$@"; do kill -KILL -- "-$p" 2>/dev/null || true; done; }  # (a process group each; their children die with them)
trap 'pool_kill "${!RUNNING[@]}"' EXIT
pool_guard() {  # (killed with -KILL this script runs no trap: this process then stops what it had running)
    trap - EXIT ERR
    while kill -0 "$1" 2>/dev/null; do sleep 2; done
    pool_kill $(<"$OUT/pool_groups")
}
trap 'exit 130' INT TERM HUP
pool_ready() {  # is every block this one reads done?
    local b
    for b in ${NEEDS[$1]:-}; do [[ " ${pending[*]} ${RUNNING[*]} " != *" t_$b "* ]] || return 1; done
}
pool_item() {  # one block / suite, in a process of its own
    set +m
    # (Milestone 120: not $1 -- the traps also run inside the block's function, which has no arguments: "$1: unbound variable" and no name)
    POOL_FN=$1
    trap 'rc=$?; [[ $rc -eq 0 ]] || : >"$OUT/suites/$POOL_FN.fail"' EXIT
    trap 'echo "FAIL $POOL_FN: stopped at line $LINENO: ${BASH_COMMAND:0:150}"' ERR
    fail=0
    if [[ $1 == suite_* ]]; then
        if [[ " $FAST_FULL " == *" $1 "* ]]; then FAST=0; export FFD_FAST=0; fi
        echo "$FAST" >"$OUT/suites/$1.mode"  # Guard G1: tools/relock.py needs a full-size (0) passing run
        cp "$OUT/suites/bodies.json" "$OUT/suites/$1.bodies"
    fi
    export LD_PRELOAD="$preload" LP_NUM_THREADS=2  # (two software-GL threads a run: as fast as 32, half the CPU time)
    [[ $1 == t_opening || $1 == t_post_checkpoint ]] && export LP_NUM_THREADS=6  # (the longest runs)
    "$1" >"$OUT/suites/$1.out" 2>&1
    exit $fail
}
# T134 (b) (Milestone 196): THE MEMORY-AWARE POOL. tools/pool_mem.py samples each running block's / suite's process tree (private memory,
# every second) and keeps its peak: build/test_times' third column (MB). A block starts only when MemAvailable, minus what the running
# ones may still grow (their recorded peak - their memory now) and minus its own recorded peak (unknown: 1536 MB), stays >= 2048 MB; the
# old floor (nothing new beside a run under 4096 MB) stays. A run whose low falls under 1024 MB prints a WARNING with the blocks then
# running (memory is not a test result). Dry check: POOL_FAKE_FREE=<MB> (MemAvailable read as at most this) + POOL_FAKE_PEAK=<fn>:<MB>.
pool_peaks() {  # pool_peaks: now_mb[pid] / peak_mb[pid] from the sampler's file
    local p c k
    [[ -f "$OUT/pool_mem" ]] || return 0
    while read -r p c k; do now_mb[$p]=$c; peak_mb[$p]=$k; done <"$OUT/pool_mem"
}
run_pool() {  # run_pool <t_block | suite_x>...: JOBS slots; output / time / failure of each in $OUT/suites
    local times="build/test_times" fn pid rc used=0 slots free_mb lowest=999999 t0=$SECONDS line="" limit u n s idle busy all busy0 all0
    local reserve need low_with="" fake=${POOL_FAKE_PEAK-} q
    cpu_time; busy0=$busy all0=$all
    : >"$OUT/pool_groups"
    rm -f "$OUT/pool_mem"
    set -m
    pool_guard $$ </dev/null >/dev/null 2>&1 &
    env -u LD_PRELOAD setpriv --pdeathsig KILL python3 tools/pool_mem.py "$OUT/pool_groups" "$OUT/pool_mem" $$ </dev/null >/dev/null 2>&1 &
    set +m
    local pending=() rest=()
    local -A size=() start=() peak=() now_mb=() peak_mb=()
    while read -r fn _ q; do [[ -n ${q-} ]] && peak[$fn]=$q; done <"$times"
    [[ -z $fake ]] || peak[${fake%%:*}]=${fake#*:}
    export -n LD_PRELOAD
    mkdir -p "$OUT/suites"
    rm -f "$OUT/suites/"*
    # Guard G1 / S1: the VERIFIED bodies these suites run on (tools/relock.py checks a relock against them).
    python3 tools/relock.py --snapshot "$OUT/suites/bodies.json" >/dev/null
    touch "$times"
    # Longest first, by the last runs' seconds (unknown: a suite 60, a block 5).
    mapfile -t pending < <(printf '%s\n' "$@" | awk -v f="$times" 'BEGIN {while ((getline l < f) > 0) {split(l, a, " "); t[a[1]] = a[2]}}
        {print ($1 in t ? t[$1] : /^suite/ ? 60 : 5), NR, $1}' | sort -k1,1nr -k2,2n | cut -d' ' -f3)
    while ((${#pending[@]} + ${#RUNNING[@]})); do
        rest=()
        mem_free
        [[ -z ${POOL_FAKE_FREE-} ]] || ((free_mb <= POOL_FAKE_FREE)) || free_mb=$POOL_FAKE_FREE
        if ((free_mb < lowest)); then
            lowest=$free_mb
            ((lowest >= 1024)) || low_with="${RUNNING[*]}"
        fi
        # (what the running ones may still grow: their recorded peak minus their memory now)
        pool_peaks
        reserve=0
        for pid in "${!RUNNING[@]}"; do
            q=$((${peak[${RUNNING[$pid]}]:-1536} - ${now_mb[$pid]:-0}))
            ((q <= 0)) || reserve=$((reserve + q))
        done
        for fn in "${pending[@]}"; do
            slots_of "$fn"
            need=${peak[$fn]:-1536}
            # (with under 4 GB available nothing starts beside what runs; T134: nor when it would leave under 2 GB)
            if ((used + slots > JOBS || (used > 0 && (free_mb < 4096 || free_mb - reserve - need < 2048)))) || ! pool_ready "$fn"; then
                rest+=("$fn"); continue
            fi
            set -m
            (pool_item "$fn") &
            set +m
            RUNNING[$!]=$fn; size[$!]=$slots; start[$!]=$SECONDS; used=$((used + slots)); reserve=$((reserve + need))
            [[ -z $fake || $fn != "${fake%%:*}" ]] || echo "pool: $fn (fake peak ${fake#*:} MB) started at $((SECONDS - t0))s beside $((${#RUNNING[@]} - 1)) others running, free $free_mb MB, reserve $reserve MB"
        done
        pending=("${rest[@]}")
        echo "${!RUNNING[*]}" >"$OUT/pool_groups.new" && mv "$OUT/pool_groups.new" "$OUT/pool_groups"  # (whole: tools/pool_mem.py reads it)
        ((${#RUNNING[@]})) || { echo "FAIL run_pool: these wait for each other: ${pending[*]}"; step_failed run_pool; break; }
        sleep 0.2
        for pid in "${!RUNNING[@]}"; do
            fn=${RUNNING[$pid]}
            if kill -0 "$pid" 2>/dev/null; then
                # The time limit: a block 30 minutes, a suite 2 hours.
                limit=1800
                [[ $fn == suite_* ]] && limit=7200
                ((SECONDS - start[$pid] > ${POOL_LIMIT:-$limit})) || continue
                pool_kill "$pid"
                echo "FAIL $fn: over its time limit, stopped" >>"$OUT/suites/$fn.out"
            fi
            rc=0
            wait "$pid" 2>/dev/null || rc=$?
            [[ $rc -eq 0 ]] || : >"$OUT/suites/$fn.fail"
            echo $((SECONDS - start[$pid])) >"$OUT/suites/$fn.time"
            pool_peaks
            [[ -z ${peak_mb[$pid]-} ]] || echo "${peak_mb[$pid]}" >"$OUT/suites/$fn.mem"
            unset "now_mb[$pid]" "peak_mb[$pid]"
            used=$((used - size[$pid]))
            unset "RUNNING[$pid]"
        done
    done
    : >"$OUT/pool_groups"
    for fn in "$@"; do
        cat "$OUT/suites/$fn.out" 2>/dev/null || true
        [[ -e "$OUT/suites/$fn.fail" ]] && { echo "FAIL ${fn/#t_/block }"; step_failed "${fn/#t_/block }"; }
        line+=" ${fn/#suite_/}=$(cat "$OUT/suites/$fn.time" 2>/dev/null || echo '?')s"
    done
    # (build/test_times: name, seconds, peak MB -- a block too short for the sampler keeps its old peak)
    for fn in "$@"; do echo "$fn $(cat "$OUT/suites/$fn.time" 2>/dev/null || echo 5) $(cat "$OUT/suites/$fn.mem" 2>/dev/null)"; done |
        awk 'NR == FNR {t[$1] = $2; if ($3 != "") m[$1] = $3; next} !($1 in t) {t[$1] = $2} !($1 in m) && $3 != "" {m[$1] = $3}
            END {for (k in t) print k, t[k], (k in m ? m[k] : "")}' - "$times" | sed 's/ $//' >"$times.new" && mv "$times.new" "$times"
    echo "seconds each:$line"
    cpu_time
    echo "job pool: $# blocks and suites in $((SECONDS - t0))s, $JOBS slots, $(((busy - busy0) * $(nproc) / (all - all0 + 1))) of $(nproc) threads busy, at least $lowest MB of memory available"
    if ((lowest < 1024)); then
        q=""; for pid in $low_with; do q+=" ${pid/#t_/}"; done
        echo "WARNING pool memory: only $lowest MB available at the low (not a test result), running then:$q"
    fi
    export LD_PRELOAD="$preload"
}

if [[ -f assets/imode_chips/report.txt ]]; then
    aligned=$(grep -c "score .* over" assets/imode_chips/report.txt || true)
    [[ $aligned -ge 500 ]] && echo "ok   i-mode map renders aligned to Android maps: $aligned" ||
        { echo "FAIL i-mode map renders: only $aligned aligned"; step_failed $LINENO; }
fi
# late [N]: a replay whose menu opens on the field (Milestone 112: MenuFunc takes keys only after its fade-in, +4 = 1 on the 7th
# tick, as the original): every line after the first "press menu" N (14) frames later.
late() { env -u LD_PRELOAD awk -v d="${1:-14}" '{ f = $1; sub(/^[^ ]+/, ""); print (on ? f + d : f) $0 } / press menu/ { on = 1 }'; }
FLASH_RUNS="stairs stairs_240 stairs_reentry tick_town tick_world tick_scene tick_stairs tick_inn tick_encount tick_harbour tick_opening tick_menu tick_rest tick_wmap
    encount transition menu castle load resume quick harbour help_skip help_skip1
    t108_60 t108_240 t108_canary t113_shop t113_shop_240 t113_leave t113_inn t113_innno t113_moogle t113_canary
    t202c_save t202c_saveno t202c_deck t202c_deckno t202c_nil t202c_nilleave"
FLASH_RUNS=${FLASH_RUNS//$'\n'/ }  # (the last name of a line was never found: run() looks for " name ")
run() {  # run <name> <expected-exit> args...
    local name=$1 want=$2; shift 2
    local log="$OUT/$name.log" rc=0 sd="$FFD_SAVE_DIR"
    # (Milestone 108: every map load writes the suspend image, so each run without a folder of its own gets an empty one)
    [[ "$sd" == "$PWD/$OUT/save_none" ]] && sd="$sd/$name"
    # (Milestone 111: FFD_CURSOR_CHECK -- every frame's cursors against the verified state, no pixel-font cursor)
    # (Milestone 129, P9: these runs change maps, open the menu or fight: no picture for a moment between two black frames)
    local cover=""
    [[ " $FLASH_RUNS " != *" $name "* && -z "${FLASH_ALL-}" ]] || cover="$OUT/$name.cover"
    # (2026-12-16: FFD_SYSCELL_LOG -- each system picture drawn and from which sheet; checked over all logs after the pool, step "syscells")
    # (Milestone 153: FFD_FRAME_LOG -- each window / box / gradient drawn once with its screen; checked over all logs after the pool, step "frames")
    FFD_FRAME_LOG=1 FFD_TEXTROOM_LOG=1 FFD_TOPBAR_LOG=1 FFD_SYSCELL_LOG=1 FFD_COVER_LOG="$cover" FFD_CURSOR_CHECK=1 FFD_SAVE_DIR="$sd" ffd "$@" >"$log" 2>&1 || rc=$?
    if [[ -n "$cover" ]]; then
        env -u LD_PRELOAD python3 tools/parity/check_flash.py "$cover" >"$OUT/$name.flash" || { echo "FAIL $name (a flash)"; head -4 "$OUT/$name.flash"; step_failed "run $name"; }
        env -u LD_PRELOAD tail -1 "$OUT/$name.flash"
        # (Milestone 178, T83: no window-less tick between two dialogue windows)
        env -u LD_PRELOAD python3 tools/t83_check.py --any "$cover" >"$OUT/$name.gaps" || { echo "FAIL $name (a window gap)"; cat "$OUT/$name.gaps"; step_failed "run $name"; }
    fi
    if grep -q "^cursor check: .* FAILED" "$log"; then
        echo "FAIL $name (cursor check)"; grep "^cursor check" "$log" | head -4; step_failed "run $name"
    fi
    if grep -qE "unhandled (call|script effect)" "$log"; then
        echo "FAIL $name (a live host ignores a call)"; grep -E "unhandled (call|script effect)" "$log" | head -4; step_failed "run $name"
    fi
    # (Milestone 128: no drawn text holds a message tag, "<cha<blv0>> leveled up!")
    if grep -q "^text check: " "$log"; then
        echo "FAIL $name (a message tag is drawn)"; grep "^text check: " "$log" | head -4; step_failed "run $name"
    fi
    # (Milestone 121: every i-mode battle picture comes from a cell table entry)
    if grep -qE "^battle: art-check .*, [1-9][0-9]* without" "$log"; then
        echo "FAIL $name (a battle picture without a cell table entry)"; grep -E "^battle: art-check" "$log" | head -4; step_failed "run $name"
    fi
    # (Milestone 123: every field anime of an i-mode sheet with a layout of its own has its table row)
    if grep -qE "^field: draw-check .*, [1-9][0-9]* i-mode frames missing" "$log"; then
        echo "FAIL $name (a field picture without a table row)"; grep "art-check MISSING" "$log" | head -4; step_failed "run $name"
    fi
    if [[ $rc -ne $want ]] || grep -qE "ERROR: (Address|Leak)Sanitizer|runtime error:" "$log"; then
        echo "FAIL $name (exit $rc, want $want) -- see $log"; tail -20 "$log"; step_failed "run $name"
    else
        echo "ok   $name (exit $rc)"
    fi
}

block boot
t_boot() {
# 1. Boot: 60 frames, screenshot, full main.obb decode + validation
#    (every ICP/INP texture is fully decoded: render/icp_image.h).
run boot 0 --auto-quit 60 --screenshot build/boot.png
:
}
block obb_verify
t_obb_verify() {
run obb_verify 0 --verify-obb --auto-quit 60
grep -q "main.obb verify: 2533 entries, .* 0 failures" "$OUT/obb_verify.log" || { echo "FAIL obb verify summary"; step_failed $LINENO; }
# Every map of every chapter parses with LoadMapInfo consuming exactly its
# declared length (fs/map_data.cpp), and capk.dat loads.
grep -E "^maps verify: " "$OUT/obb_verify.log" || true
grep -qE "^maps verify: [0-9]+ chapters, [0-9]+ maps, 80 capk blocks, 0 failures" "$OUT/obb_verify.log" ||
    { echo "FAIL map verify"; grep -E "^maps" "$OUT/obb_verify.log" | tail -5; step_failed $LINENO; }
:
}
block icp
t_icp() {

# 2. ICP: decode res/raw mascots to PNG (checked by hash below) and render
#    them on screen through the JNI raw-resource indices 1 and 2.
rm -rf "$OUT/raw_dump"
run dump_raw 0 --dump-raw "$OUT/raw_dump"
run icp 0 --scene bringup --auto-quit 45 --screenshot build/icp_test.png
grep -q "r_chocobo.png .* from res/raw\[1\] (ICP)" "$OUT/icp.log" &&
    grep -q "moogle.png .* from res/raw\[2\] (ICP)" "$OUT/icp.log" || { echo "FAIL icp raw-resource order"; step_failed $LINENO; }
:
}
block imode
t_imode() {

# 3. i-mode extraction (jar BMPs + scratchpad art): must decode cleanly and
#    find every category in every build that has a scratchpad.
rm -rf "$OUT/imode"
if python3 -I tools/extract_imode.py --out "$OUT/imode" >"$OUT/imode.log" 2>&1; then
    python3 -I - "$OUT/imode" <<'PY' || step_failed $LINENO
import json, sys
m = json.load(open(sys.argv[1] + '/manifest.json'))
cats = ('monsters', 'field_sprites', 'tilesets', 'battle_backgrounds', 'battle_effects')
assert len(m['scratchpads']) == 6, len(m['scratchpads'])
for sp in m['scratchpads']:
    n = {c: sum(1 for i in sp['images'] if i['png'].startswith('sp/%s/' % c)) for c in cats}
    if sp['folder'] == 'online':
        assert not sp['images'], 'online scratchpad is blank'
        continue
    assert all(n.values()), (sp['folder'], n)
    print('ok   imode %-24s %s' % (sp['folder'], ' '.join('%s=%d' % kv for kv in n.items())))
PY
else
    echo "FAIL imode extraction -- see $OUT/imode.log"; tail -5 "$OUT/imode.log"; step_failed $LINENO
fi
:
}

block art
t_art() {
# 3b. The art table (PHASE2.md STEP 1, Milestone 120): the live loader's answer for every picture of main.obb. Every picture has its group,
#     only the allowed ones stay Android, the installed files are INSTALL_LIST.txt's, and what is not wired yet is exactly not_wired.txt.
local art="$OUT/art" sheets
export -n LD_PRELOAD  # (ffd sets it for itself; the tools here run without the sanitizer)
rm -rf "$art"; mkdir -p "$art"
run art_sources 0 --dump-art-sources "$art/art.txt"
ffd --dump-maps "$art/maps.txt" >"$art/maps.log" 2>&1 || { echo "FAIL art: --dump-maps"; step_failed $LINENO; }
sheets=$(cut -f1 "$art/art.txt" | grep '^mc' | paste -sd,)
ffd --dump-texture "$sheets" "$art" >"$art/mc.log" 2>&1 || { echo "FAIL art: --dump-texture"; step_failed $LINENO; }
art_check() { python3 tools/imode_art/art_table.py "$1" --maps "$art/maps.txt" --android "$art" --check >"$2" 2>&1; }
art_check "$art/art.txt" "$art/table.log" && tail -1 "$art/table.log" || { echo "FAIL art table"; tail -8 "$art/table.log"; step_failed $LINENO; }
tools/imode_art/install_all.sh --check >"$art/install.log" 2>&1 || { echo "FAIL art files"; tail -5 "$art/install.log"; step_failed $LINENO; }
# The sheets redone in Android's colours (Milestone 128, chip_search/recolour.py): installed, unchanged. (Their canary: atlas_chips-off below.)
python3 tools/imode_art/chip_search/recolour.py --check >"$art/redone.log" 2>&1 && tail -1 "$art/redone.log" || { echo "FAIL redone sheets"; tail -5 "$art/redone.log"; step_failed $LINENO; }
# Canaries: one enemy, then one map chip that falls back to Android's picture must be named.
sed 's/^mon80_0.dat\timode/mon80_0.dat\tandroid/' "$art/art.txt" >"$art/canary1.txt"
art_check "$art/canary1.txt" "$art/canary1.log" && { echo "FAIL art canary 1 not caught"; step_failed $LINENO; }
grep -q '^mon80_0: drawn from Android' "$art/canary1.log" || { echo "FAIL art canary 1: not named"; step_failed $LINENO; }
python3 -I - "$art/art.txt" "$art/canary2.txt" <<'PY'
import sys
t = open(sys.argv[1]).read().split('\n')
i = next(i for i, l in enumerate(t) if l.startswith('mc0_0.dat\t'))
c = t[i].split('\t'); assert c[6][0x8c] == 'I'; c[6] = c[6][:0x8c] + 'A' + c[6][0x8d:]
t[i] = '\t'.join(c); open(sys.argv[2], 'w').write('\n'.join(t))
PY
art_check "$art/canary2.txt" "$art/canary2.log" && { echo "FAIL art canary 2 not caught"; step_failed $LINENO; }
grep -q '^chip mc0_0:140: drawn from Android' "$art/canary2.log" || { echo "FAIL art canary 2: not named"; step_failed $LINENO; }
# T30 (Milestone 154, tools/imode_art/job_sheets.py): every hero x job from the women's / men's sheet of PHASE2.md T30's table, in the pixels
# most builds have; canary FFD_ART_CANARY=jobsheet (a woman's Red Mage = 039) -> must fail.
python3 tools/imode_art/job_sheets.py "$art/art.txt" --picture "$art/every_hero_every_job.png" >"$art/jobs.log" 2>&1 && tail -1 "$art/jobs.log" ||
    { echo "FAIL job sheets"; head -6 "$art/jobs.log"; step_failed $LINENO; }
FFD_ART_CANARY=jobsheet run art_sources_jobcanary 0 --dump-art-sources "$art/art_jobcanary.txt"
python3 tools/imode_art/job_sheets.py "$art/art_jobcanary.txt" >"$art/jobs_canary.log" 2>&1 && { echo "FAIL job sheets canary not caught"; step_failed $LINENO; }
grep -q "^FAIL Alba Red Mage" "$art/jobs_canary.log" || { echo "FAIL job sheets canary: not named"; step_failed $LINENO; }
# T30 (c) (Milestone 173, tools/imode_art/t30_poses.py): i-mode's anime draws every body pose as one cell at one anchor (composes none at draw
# time); every rip cell of every hero x job = the port's sheet, or explained (flip / the ripper's box / a variant). (The port: block battle_art.)
python3 tools/imode_art/t30_poses.py --table "$art/t30_poses.txt" >"$art/t30.log" 2>&1 && tail -1 "$art/t30.log" || { echo "FAIL t30 poses"; head -8 "$art/t30.log"; step_failed $LINENO; }
# The live chip atlas the blocks below read (T24, Milestone 141: the checks and canaries that ran here one after another are blocks of their own now).
mkdir -p "$art/atlas_live"
run art_atlas_live 0 --imode-art --dump-chip-atlases "$art/atlas_live"
:
}
# (T24, Milestone 141) the art checks over the live atlas, split from t_art (663 s in FAST runs) into blocks of under ~3 minutes: same cases, same gates, same canaries.
art_init() { art="$OUT/art"; export -n LD_PRELOAD; }  # (ffd sets it for itself; the tools here run without the sanitizer)
atlas() { mkdir -p "$art/atlas_$1"; FFD_ART_CANARY=$1 run "art_atlas_$1" 0 --imode-art --dump-chip-atlases "$art/atlas_$1"; }
chips_check() { python3 tools/imode_art/chip_table.py --check "$art" "$1" "$art/maps.txt" >"$1.log" 2>&1; }
proof_check() { python3 tools/imode_art/chip_proof.py --check "$1" "$art/maps.txt" >"$1.proof" 2>&1; }
meet_check() { python3 tools/imode_art/chip_meet.py --check "$art" "$1" "$art/maps.txt" ${2:-} >"$1.meet" 2>&1; }

block art_chips art
t_art_chips() {
# The chips that show another i-mode tile than their atlas's (Milestone 126, chip_table.py): every row live, and no new colour step between
# neighbouring tiles of any map. Canaries: the next tile of every row; the atlases without the table (and that one against the proof, below).
local art c; art_init
atlas chips; atlas chips-off
chips_check "$art/atlas_live" && tail -1 "$art/atlas_live.log" || { echo "FAIL chip table"; tail -8 "$art/atlas_live.log"; step_failed $LINENO; }
for c in chips chips-off; do
    chips_check "$art/atlas_$c" && { echo "FAIL chip table canary $c not caught"; step_failed $LINENO; }
    grep -q 'chips with a colour step above 45' "$art/atlas_$c.log" && grep -q 'does not show' "$art/atlas_$c.log" && grep -q 'animation frames' "$art/atlas_$c.log" || { echo "FAIL chip table canary $c: wrong reason"; step_failed $LINENO; }
done
# (Milestone 213, T151, chip_search/odd_frames.py: THE ODD FRAME) the part of an animated chip that stands still in all of Android's frames stands still in ours
# (0 odd chips beyond chip_odd.txt). Canary: the shore corner of 0:2300, mc12_0:220, with Android's frames 221 / 222 again (as Milestone 212 showed it).
python3 tools/imode_art/chip_search/odd_frames.py --check "$art" "$art/atlas_live" >"$art/atlas_live.odd" 2>&1 && tail -1 "$art/atlas_live.odd" || { echo "FAIL odd frames"; grep FAIL "$art/atlas_live.odd" | head -5; step_failed $LINENO; }
mkdir -p "$art/atlas_odd"
for c in "$art"/atlas_live/*; do ln -sf "$(realpath "$c")" "$art/atlas_odd/"; done
rm -f "$art/atlas_odd/mc12_0.dat.png"
python3 -I - "$art/atlas_live/mc12_0.dat.png" "$art/mc12_0.dat.png" "$art/atlas_odd/mc12_0.dat.png" <<'PY'
import sys
from PIL import Image
a, b = (Image.open(p).convert('RGBA') for p in sys.argv[1:3])
for c in (221, 222): box = (c % 16 * 32, c // 16 * 32, c % 16 * 32 + 32, c // 16 * 32 + 32); a.paste(b.crop(box), box)
a.save(sys.argv[3])
PY
python3 tools/imode_art/chip_search/odd_frames.py --check "$art" "$art/atlas_odd" >"$art/atlas_odd.log" 2>&1 && { echo "FAIL odd frames canary not caught"; step_failed $LINENO; }
grep -q '^FAIL mc12_0:220: an odd frame' "$art/atlas_odd.log" || { echo "FAIL odd frames canary: not named"; tail -3 "$art/atlas_odd.log"; step_failed $LINENO; }
proof_check "$art/atlas_chips-off" && { echo "FAIL chip proof canary chips-off not caught"; step_failed $LINENO; }
grep -q "^FAIL mc.*not i-mode's own tile" "$art/atlas_chips-off.proof" && grep -q "^FAIL map .* own picture" "$art/atlas_chips-off.proof" ||
    { echo "FAIL chip proof canary chips-off: wrong reason"; tail -5 "$art/atlas_chips-off.proof"; step_failed $LINENO; }
:
}

block art_proof art
t_art_proof() {
# The tiles i-mode's own map pictures prove (Milestone 127, chip_proof.py): each is live, and no map shows fewer of i-mode's cells than noted.
# Canary: one stand-in put back (the dwarf town's ground edge, 28_0:19, as Android has it; in a copy of the live atlas). (Milestone 139) canary star:
# a sheet's `*` line overrules a chip's own row from another file again (the half barrel of 4:811).
local art f; art_init
proof_check "$art/atlas_live" && tail -1 "$art/atlas_live.proof" || { echo "FAIL chip proof"; tail -11 "$art/atlas_live.proof"; step_failed $LINENO; }
mkdir -p "$art/atlas_proof28"
for f in "$art"/atlas_live/*; do ln -sf "$(realpath "$f")" "$art/atlas_proof28/"; done
rm -f "$art/atlas_proof28/mc28_0.dat.png"
python3 -I - "$art/atlas_live/mc28_0.dat.png" "$art/mc28_0.dat.png" "$art/atlas_proof28/mc28_0.dat.png" <<'PY'
import sys
from PIL import Image
a, b = (Image.open(p).convert('RGBA') for p in sys.argv[1:3]); box = (96, 32, 128, 64)
a.paste(b.crop(box), box); a.save(sys.argv[3])
PY
proof_check "$art/atlas_proof28" && { echo "FAIL chip proof canary 28_0:19 not caught"; step_failed $LINENO; }
grep -q "^FAIL mc.*not i-mode's own tile" "$art/atlas_proof28.proof" && grep -q "^FAIL map .* own picture" "$art/atlas_proof28.proof" || { echo "FAIL chip proof canary 28_0:19: wrong reason"; step_failed $LINENO; }
grep -q "^FAIL mc28_0:19: not i-mode's own tile" "$art/atlas_proof28.proof" && grep -q '^FAIL map 5:300:' "$art/atlas_proof28.proof" || { echo "FAIL chip proof canary 28_0:19: not named"; tail -5 "$art/atlas_proof28.proof"; step_failed $LINENO; }
atlas star
chips_check "$art/atlas_star" && { echo "FAIL chip table canary star not caught"; step_failed $LINENO; }
grep -q '^FAIL mc38_3:93: the live atlas does not show' "$art/atlas_star.log" || { echo "FAIL chip table canary star: wrong reason"; step_failed $LINENO; }
:
}

# Do the tiles meet their neighbours (Milestone 134, PHASE2.md P13, chip_meet.py): the ground in each chip against the plain ground beside it, and the outlines
# between kinds against Android's, every map, every animation frame; limits only go down, the outlines that stay are chip_meet.txt's. Canaries (first frame only):
# the ground round 63_1's trunks as Milestone 133 had it; one shore chip of 3:500 in another's place (the notch); (Milestone 135, SHADE: straight lines of light / dark on
# tile borders inside one object, chip_shade.txt = the ones that stay) the white forest's inner crowns as Milestone 134 had them (shade); (Milestone 137, PICTURE: the right
# picture in every tile, chip_picture.txt = the chips over PIC with their verdicts) the fern bed's foot showing the bed of flowers (plant); (Milestone 141) the bank's
# corner 27_0:12 with its muddy water as Milestone 140 had it (bay). (Milestone 209, T147, TWIN: a whole chip's own ground where its see-through twin
# has nothing = the ground beside it, chip_twin.txt = the ones that stay) Harmonia's shrub 15_0:197 on its grey square as Milestone 208 showed it (box).
block art_meet art
t_art_meet() {
local art; art_init
meet_check "$art/atlas_live" && tail -1 "$art/atlas_live.meet" || { echo "FAIL chip meet"; grep FAIL "$art/atlas_live.meet" | head -8; step_failed $LINENO; }
:
}
meet_canary() {  # kind, the reason its FAIL line has to name
    python3 tools/imode_art/chip_meet.py --canary $1 "$art/atlas_live" "$art/atlas_meet_$1" || step_failed "art_meet canary $1"
    meet_check "$art/atlas_meet_$1" 1 && { echo "FAIL chip meet canary $1 not caught"; step_failed "art_meet canary $1"; }
    grep -q "$2" "$art/atlas_meet_$1.meet" || { echo "FAIL chip meet canary $1: wrong reason"; grep FAIL "$art/atlas_meet_$1.meet" | head -3; step_failed "art_meet canary $1"; }
}
block art_meet_ground art
t_art_meet_ground() {
local art; art_init
meet_canary trunk "^FAIL frame 0: [0-9]* chips more than 20 off"
meet_canary bay "^FAIL frame 0: [0-9]* chips more than 2 off"
meet_canary box "^FAIL the ground of 15_0:197 is not the ground beside it"  # (Milestone 209, T147: Harmonia's shrub on its grey square, TWIN)
meet_canary bush "^FAIL the ground of 13_0:197 is not the ground beside it"  # (Milestone 210, T149: 14:1434's bush on its square, TWIN)
:
}
block art_meet_lines art
t_art_meet_lines() {
local art; art_init
meet_canary notch "^FAIL frame 0: the outline in 27_0@3_500+3_505:48 "
meet_canary shade "^FAIL frame 0: a line of light / dark on the border 75_2:15[78]|"
meet_canary plant "^FAIL the picture of 13_2:66 is not Android's thing"
:
}

block battle_art
t_battle_art() {
# 3c. The battle's i-mode pictures (Milestone 121: P1, the default size, the weapons' colours): the cell table is what the original data
#     gives; every body cell of every sheet, weapon x cell x turn, tick of every weapon effect, small effect and monster through the
#     game's own mapping, judged from the original data (check_battle_art.py); then battles with every weapon picture, drawn.
local art="$OUT/battle_art" steps=700 c
[[ ${FAST:-0} == 1 ]] && steps=300
export -n LD_PRELOAD
rm -rf "$art"; mkdir -p "$art"
python3 tools/imode_art/battle_table.py --check || step_failed $LINENO
python3 tools/imode_art/check_battle_art.py --requests "$art/req.txt" || step_failed $LINENO
run battle_art_probe 0 --imode-art --art-probe "$art/req.txt" "$art/probe.txt"
python3 tools/imode_art/check_battle_art.py "$art/probe.txt" || { echo "FAIL battle_art: probe"; step_failed $LINENO; }
# Canaries: the strike pose from row 5 column 1 (P1), monsters at Android's width, the weapon at Android's place, two colours swapped, the big ring at its own size,
# the body one i-mode pixel above its feet's row (T30 (c), Milestone 173).
for c in cell width hand palette ring feet; do
    FFD_ART_CANARY=$c run battle_art_canary_$c 0 --imode-art --art-probe "$art/req.txt" "$art/canary_$c.txt"
    python3 tools/imode_art/check_battle_art.py "$art/canary_$c.txt" >"$art/canary_$c.log" && { echo "FAIL battle_art canary $c not caught"; step_failed $LINENO; }
    grep -qE "; [1-9][0-9]* wrong" "$art/canary_$c.log" || { echo "FAIL battle_art canary $c: no wrong picture named"; step_failed $LINENO; }
done
python3 tools/imode_art/weapon_battles.py "$art/plan.txt" $steps || step_failed $LINENO
echo '3 quit' >"$art/quit.txt"
# (Milestone 160: the drawn battles in two runs -- the plan's battles split in half --, each under the 900 s run limit also in a full pool;
#  the same battles, the logs joined)
awk -v d="$art" '/^battle /{n++} {print > (d "/plan_" (n <= 15 ? "a" : "b") ".txt")}' "$art/plan.txt"
for c in a b; do
    FFD_BTL_SWEEP="$art/plan_$c.txt" FFD_SWEEP_DRAW=1 FFD_ART_LOG="$art/live_$c.txt" run battle_art_live_$c 0 --imode-art --size 640x384 --windowed \
        --scene field --battle 1 --mute --replay "$art/quit.txt"
done
cat "$art/live_a.txt" "$art/live_b.txt" >"$art/live.txt"
[[ $(grep -c '^battle ' "$art/plan_a.txt") -eq 15 && $(cat "$art"/plan_[ab].txt | cmp -s - "$art/plan.txt" && echo same) == same ]] ||
    { echo "FAIL battle_art: the plan's halves are not the whole plan"; step_failed $LINENO; }
python3 tools/imode_art/check_battle_art.py --live "$art/live.txt" || { echo "FAIL battle_art: live battles"; step_failed $LINENO; }
c=$(grep -oE '^efcimg0_[0-9]+' "$art/live.txt" | sort -u | wc -l)
[[ $c -ge 13 ]] && echo "ok   battle_art: $c weapon sheets in live battles" || { echo "FAIL battle_art: only $c weapon sheets"; step_failed $LINENO; }
:
}

block field_art
t_field_art() {
# 3c'. The field's i-mode pictures with a layout of their own (Milestone 123): the table is what both games' files give; every anime at every
#      tick of two loops, and the five battle poses, judged from the original data (check_field_art.py); then drawn in the live field: the
#      animated and the still ones, upside-down and turned parts as DrawImageEx turns them, the i-mode sky.
local art="$OUT/field_art" c m
export -n LD_PRELOAD
rm -rf "$art"; mkdir -p "$art"
python3 tools/imode_art/field_table.py --check || step_failed $LINENO
run field_art_probe 0 --imode-art --field-probe "$art/probe.txt"
python3 tools/imode_art/check_field_art.py "$art/probe.txt" || { echo "FAIL field_art: probe"; step_failed $LINENO; }
for c in field-frame field-place; do  # (canaries: always the first drawing, two pixels to the right)
    FFD_ART_CANARY=$c run field_art_canary_$c 0 --imode-art --field-probe "$art/canary_$c.txt"
    python3 tools/imode_art/check_field_art.py "$art/canary_$c.txt" >"$art/canary_$c.log" && { echo "FAIL field_art canary $c not caught"; step_failed $LINENO; }
    grep -qE "; [1-9][0-9]* wrong" "$art/canary_$c.log" || { echo "FAIL field_art canary $c: no wrong picture named"; step_failed $LINENO; }
done
# fire 92, dragon 61, save point 85, blue flame 86, lightning 94, whirl 200, bow 138, eagle 161, rock 163, pickaxe 177, raised sword 160
for c in 0:501:92 0:2700:61 0:904:85 9:781:86 0:2010:94 12:1:200 3:105:138 5:12:161 5:403:163 7:320:177 7:101:160; do
    IFS=: read -r c m n <<<"$c"
    run field_art_$n 0 --imode-art --scene field --chapter $c --map $m --no-encounters --mute --size 640x384 --auto-quit 60
    grep -q "chara sheet fldchr${n}_" "$OUT/field_art_$n.log" || { echo "FAIL field_art: fldchr$n not drawn in map $c:$m"; step_failed $LINENO; }
done
:
}

block sprites
t_sprites() {
# STEP 5 "Sprites" (Milestone 173): every chara quad the live field draws (FFD_SPRITE_LOG), judged by check_sprites.py from the raw numbers:
# the default size (one i-mode pixel = 2 x 2, Android's art 1 x 1, times the verified zoom and the view's scale), whole cells, on whole texels
# inside the picture, nothing drawn twice in a frame, no chara without its picture. A town and the world map walked (the tilted view's scales),
# and maps with many charas / objects of several scenarios. (Wobbling: blocks shake / drift_maps; the battle: block battle_art.)
# Canary: the player's i-mode cells at 3 x 3 -> must fail.
local d="$OUT/sprites" c a b
export -n LD_PRELOAD
rm -rf "$d"; mkdir -p "$d"
printf '40 press right 600\n700 press down 300\n1100 press left 300\n1500 quit\n' >"$d/walk.txt"
FFD_SPRITE_LOG="$d/town.txt" run sprites_town 0 --imode-art --scene field --map 600 --no-encounters --mute --size 640x384 --replay "$d/walk.txt"
FFD_SPRITE_LOG="$d/world.txt" run sprites_world 0 --imode-art --scene field --no-encounters --mute --size 640x384 --replay "$d/walk.txt"
python3 tools/imode_art/check_sprites.py "$d/town.txt" --min-frames 1000 --min-pictures 10 || { echo "FAIL sprites: town 600"; step_failed $LINENO; }
python3 tools/imode_art/check_sprites.py "$d/world.txt" --min-frames 1000 --need-zoom || { echo "FAIL sprites: world map"; step_failed $LINENO; }
for c in 0:2010 2:300 3:105 4:200 5:12 5:403 7:101 7:320 9:781 12:1 14:1; do
    IFS=: read -r a b <<<"$c"
    FFD_SPRITE_LOG="$d/m${a}_$b.txt" run sprites_m${a}_$b 0 --imode-art --scene field --chapter $a --map $b --no-encounters --mute --size 640x384 --auto-quit 90
done
python3 tools/imode_art/check_sprites.py "$d"/m*.txt --min-frames 800 --min-pictures 40 --need-kind I,A --need-zoom || { echo "FAIL sprites: the maps"; step_failed $LINENO; }
FFD_SPRITE_CANARY=scale FFD_SPRITE_LOG="$d/canary.txt" run sprites_canary 0 --imode-art --scene field --chapter 0 --map 501 --no-encounters --mute --size 640x384 --auto-quit 90
python3 tools/imode_art/check_sprites.py "$d/canary.txt" --min-frames 1 >"$d/canary.log" && { echo "FAIL sprites canary scale not caught"; step_failed $LINENO; }
grep -q "wrong \[scale [1-9]" "$d/canary.log" || { echo "FAIL sprites canary: no scale named"; step_failed $LINENO; }
:
}

block effect_art
t_effect_art() {
# 3d. The spell / hit effects' i-mode pictures (Milestone 122): the table is what the rules and the original data give; every piece of every
#     effect picture through the game's own mapping, judged by the pixels of both games' files (check_effect_art.py); then all effects of
#     btlefc_sp.dat played through the verified effect code, a sample of their draws judged the same way.
local art="$OUT/effect_art"
export -n LD_PRELOAD
rm -rf "$art"; mkdir -p "$art"
python3 tools/imode_art/effect_table.py --check || step_failed $LINENO
python3 tools/imode_art/check_effect_art.py --requests "$art/req.txt" || step_failed $LINENO
run effect_art_probe 0 --imode-art --art-probe "$art/req.txt" "$art/probe.txt"
python3 tools/imode_art/check_effect_art.py "$art/probe.txt" || { echo "FAIL effect_art: probe"; step_failed $LINENO; }
# (Its canaries: the blocks effect_art_c_* below; T24, Milestone 141.)
:
}
block effect_art_play
t_effect_art_play() {
# (T24, Milestone 141: split from t_effect_art) all effects of btlefc_sp.dat played through the verified effect code, a sample of their draws judged as above.
local art="$OUT/effect_art_play" every=60
[[ ${FAST:-0} == 1 ]] && every=400
export -n LD_PRELOAD
rm -rf "$art"; mkdir -p "$art"
python3 tools/imode_art/check_effect_art.py --plan "$art/plan.txt" || step_failed $LINENO
FFD_ART_LOG="$art/play.txt" run effect_art_play 0 --imode-art --size 640x384 --windowed --mute --effect-play "$art/plan.txt" "$art/draws.txt"
python3 tools/imode_art/check_effect_art.py --played "$art/draws.txt" || { echo "FAIL effect_art: played"; step_failed $LINENO; }
python3 tools/imode_art/check_effect_art.py --live $every "$art/play.txt" || { echo "FAIL effect_art: played draws"; step_failed $LINENO; }
rm -f "$art/play.txt" "$art/draws.txt"  # (70 MB)
:
}
# Canaries (T24, Milestone 141: split from t_effect_art, 418 s in FAST runs; each with its own requests, the same as the probe's): the next frame of every moving
# drawing, always the first palette, drawings zoomed into Android's width.
effect_canary() {
    local art="$OUT/effect_art_$1"; export -n LD_PRELOAD
    rm -rf "$art"; mkdir -p "$art"
    python3 tools/imode_art/check_effect_art.py --requests "$art/req.txt" || step_failed $LINENO
    FFD_ART_CANARY=$1 run effect_art_canary_$1 0 --imode-art --art-probe "$art/req.txt" "$art/canary_$1.txt"
    python3 tools/imode_art/check_effect_art.py "$art/canary_$1.txt" >"$art/canary_$1.log" && { echo "FAIL effect_art canary $1 not caught"; step_failed $LINENO; }
    grep -qE "; [1-9][0-9]* wrong" "$art/canary_$1.log" || { echo "FAIL effect_art canary $1: no wrong picture named"; step_failed $LINENO; }
}
block effect_art_c_cell
t_effect_art_c_cell() { effect_canary effect-cell; :; }
block effect_art_c_colour
t_effect_art_c_colour() { effect_canary effect-colour; :; }
block effect_art_c_size
t_effect_art_c_size() { effect_canary effect-size; :; }

block sharp
t_sharp() {
# 3f. SHARP, B2, B4 and P3 (Milestone 124; the edge rules: render/gles1_renderer.cpp, FieldScene::DrawLayer). An even scale (640x384), a half one
#     (1280x720: edges can lie on pixel centres) and a little at 1920x1080. FFD_SNAP_CANARY = the rules before: every check must catch it.
local g="$OUT/sharp" c m s n
rm -rf "$g"; mkdir -p "$g"
local walk="$OUT/sharp_walk.txt"
# SHARP: every colour edge of the map and of what stands on it on the pixel grid, standing and walking (the pictures alone).
grid() {  # name, size, chapter, map
    mkdir -p "$g/$1"
    FFD_GRID_SHOTS="$g/$1:23" run "sharp_grid_$1" 0 --imode-art --scene field --chapter "$3" --map "$4" --no-encounters --mute --windowed --size "$2" --replay "$walk"
    (export -n LD_PRELOAD; python3 tools/imode_art/check_grid.py "$g/$1") | tail -3 | tee "$g/$1.txt" || true
}
for c in town:1280x720:0:500 castle:640x384:0:600 hall:1920x1080:0:600 steps:1280x720:3:1302; do
    IFS=: read -r n s c m <<<"$c"
    grid "$n" "$s" "$c" "$m"
    grep -qE "^grid check: [1-9].* 0 pictures with an edge off the grid; 0 with" "$g/$n.txt" || { echo "FAIL sharp: $n is off the grid"; step_failed $LINENO; }
done
FFD_SNAP_CANARY=1 grid canary 1280x720 0 500
grep -qE ", [1-9][0-9]* pictures with an edge off" "$g/canary.txt" || { echo "FAIL sharp canary: the old tiles passed"; step_failed $LINENO; }
# The mirrored copies of a battle backdrop on an ultrawide window meet without a line (a small window of that shape, half scale).
for n in copies copies_canary; do
    [[ $n == copies ]] && s=0 || s=1
    printf '200 screenshot %s\n201 quit\n' "$g/$n.png" >"$g/$n.replay"
    if [[ $s == 1 ]]; then export FFD_SNAP_CANARY=1; fi
    run sharp_$n 0 --imode-art --scene field --battle 1 --mute --windowed --size 1378x576 --replay "$g/$n.replay"
    unset FFD_SNAP_CANARY
    (export -n LD_PRELOAD; python3 - "$g/$n.png" <<'PY'
import sys
import numpy as np
from PIL import Image
a = np.asarray(Image.open(sys.argv[1]).convert('RGB'))[4:60].astype(int)
w = a.shape[1]
at = [c for c in range(60, w - 60) if all((a[:, c - 1 - i] == a[:, c + i]).all() for i in range(60))]
print('backdrop copies:', 'mirrored at', at)
sys.exit(0 if len(at) >= 2 else 1)  # (one on either side)
PY
    ) && m=0 || m=1
    [[ $m == $s ]] || { echo "FAIL sharp: $n: the backdrop's copies"; step_failed $LINENO; }
done
:
}
# (T24, Milestone 141) SHARP's other checks, split from t_sharp (463 s in FAST runs): same runs, same gates, same canaries.
block sharp_floor
t_sharp_floor() {
local walk="$OUT/sharp_walk.txt" c m s n
# B4: a sprite changes the floor under its own pixels only, and shows its sheet's colours.
for c in castle:640x384:0:600 hall:1280x720:0:600 steps:1280x720:3:1302; do
    IFS=: read -r n s c m <<<"$c"
    FFD_FLOOR_CHECK=1 run sharp_floor_$n 0 --imode-art --scene field --chapter $c --map $m --no-encounters --mute --windowed --size $s --replay "$walk"
    grep -qE "^field: floor check [1-9][0-9]+ sprites, [0-9]+ pixels: 0 of the floor changed, 0 of the sprite wrong" "$OUT/sharp_floor_$n.log" || { echo "FAIL sharp: $n: pixels round a sprite"; step_failed $LINENO; }
done
FFD_SNAP_CANARY=1 FFD_FLOOR_CHECK=1 run sharp_floor_canary 0 --imode-art --scene field --map 600 --no-encounters --mute --windowed --size 1280x720 --replay "$walk"
grep -qE "pixels: [1-9][0-9]* of the floor changed" "$OUT/sharp_floor_canary.log" || { echo "FAIL sharp floor canary passed"; step_failed $LINENO; }
:
}
block sharp_bleed
t_sharp_bleed() {
local walk="$OUT/sharp_walk.txt" c m s n
# B2: no pixel takes a texel from outside its cell: field, tilted world map, glows, a battle (4 = some did).
bleed() { FFD_BLEED_CHECK=1 run "sharp_bleed_$1" "$2" --imode-art --scene field --no-encounters --mute --windowed "${@:3}"; grep "^bleed check: .*quads" "$OUT/sharp_bleed_$1.log"; }
bleed castle 0 --size 640x384 --map 600 --replay "$walk"
bleed castle_half 0 --size 1280x720 --map 600 --replay "$walk"
bleed world 0 --size 1280x720 --map 1 --replay "$walk"
bleed world_hd 0 --size 1920x1080 --map 1 --replay "$walk"
bleed glows 0 --size 1280x720 --chapter 12 --map 1600 --replay "$walk"
bleed battle 0 --size 1280x720 --battle 1 --replay "$OUT/sharp_battle.txt"
FFD_SNAP_CANARY=1 bleed canary 4 --size 1280x720 --map 600 --replay "$walk"
FFD_SNAP_CANARY=1 bleed canary_battle 4 --size 1280x720 --battle 1 --replay "$OUT/sharp_battle.txt"
:
}
block sharp_stand
t_sharp_stand() {
local walk="$OUT/sharp_walk.txt" c m s n
# P3: what stands keeps its place on the map while the hero walks: to the pixel in the flat view, within one in the tilted one.
for c in 600 1; do
    run sharp_stand_$c 0 --imode-art --scene field --map $c --no-encounters --mute --windowed --size 1280x720 --render-hz 240 --interp-check --replay "$OUT/interp_walk.txt"
    FFD_SNAP_CANARY=1 run sharp_stand_canary_$c 0 --imode-art --scene field --map $c --no-encounters --mute --windowed --size 1280x720 --render-hz 240 --interp-check --replay "$OUT/interp_walk.txt"
done
grep -qE "screen chara: .* [1-9][0-9]+ still, 0 tile-offset" "$OUT/sharp_stand_600.log" || { echo "FAIL sharp: a standing chara moves against the map"; step_failed $LINENO; }
grep -qE "screen chara: .* [1-9][0-9]* tile-offset" "$OUT/sharp_stand_canary_600.log" || { echo "FAIL sharp: the wobble canary passed"; step_failed $LINENO; }
grep -E "tilted view" "$OUT/sharp_stand_1.log" | grep -vq ", 0 over 1$" && { echo "FAIL sharp: a sprite of the world map off its place"; step_failed $LINENO; }
grep -qE "tilted view: [1-9].*, 0 over 1$" "$OUT/sharp_stand_1.log" || { echo "FAIL sharp: no sprite on the world map"; step_failed $LINENO; }
grep -qE "tilted view: .*, [1-9][0-9]* over 1$" "$OUT/sharp_stand_canary_1.log" || { echo "FAIL sharp: the castle canary passed"; step_failed $LINENO; }
:
}
printf '5 press right 40\n60 press down 40\n110 press left 60\n180 press up 60\n250 quit\n' >"$OUT/sharp_walk.txt"  # (map 600 shows its tilted view first)
{ for f in $(seq 240 40 900); do echo "$f press confirm"; done; echo "900 quit"; } >"$OUT/sharp_battle.txt"
block strips
t_strips() {
# 3e. P2 (Milestone 122): a dying monster's strips are the whole picture at their first tick, pixel for pixel, and no row is ever drawn twice
#     or left out; canary: each strip snapped alone, as before.
local s sizes="640x384 1366x768 1280x720"
[[ ${FAST:-0} == 1 ]] || sizes+=" 1280x768 2560x1600"
for s in $sizes; do
    run strips_$s 0 --imode-art --size $s --windowed --mute --strip-probe $s
    grep -E "^strip probe $s" "$OUT/strips_$s.log" || { echo "FAIL strips $s: no result"; step_failed $LINENO; }
done
run strips_hd 0 --imode-art --size 1920x1080 --windowed --mute --strip-probe 1920x1080:5  # (a half scale: edges on pixel centres)
run strips_android 0 --android-art --size 640x384 --windowed --mute --strip-probe 640x384
FFD_STRIP_CANARY=1 run strips_canary 3 --imode-art --size 640x384 --windowed --mute --strip-probe 640x384
grep -qE "[1-9][0-9]* ticks with a row drawn twice" "$OUT/strips_canary.log" || { echo "FAIL strips canary: no row named"; step_failed $LINENO; }
:
}

# 4. Replay: scripted keys + touch, mid-run and final screenshots.
cat >"$OUT/replay.txt" <<'SCRIPT'
# frame command args
5   press right 30        # hold Right for 0.5 s -> +120 px
40  press confirm         # toggles cursor colour
50  touch down 200 150
51  touch move 220 160
52  touch up 220 160
55  screenshot build/test/replay_55.png
70  press up 15           # -60 px
90  quit
SCRIPT
block replay
t_replay() {
run replay 0 --scene bringup --replay "$OUT/replay.txt" --screenshot "$OUT/replay_final.png"
grep -q "cursor: (220.0, 100.0)" "$OUT/replay.log" || { echo "FAIL replay cursor position"; grep cursor "$OUT/replay.log"; step_failed $LINENO; }
:
}

# 5. Decompiled boot -> title -> field flow (game/boot_scene.cpp,
#    title_scene.cpp, field_scene.cpp) with native input and audio. Boot timing
#    is exact: English skips the minors' notice, so the logos take
#    2 + 15 + 1 + 30 + 15 + 15 + 30 + 15 + 1 = 124 ticks, and the wipe to the
#    title closes over 12 more (Milestone 113: the verified scene machine). It
#    opens over 12, the logo effect fades in, and the prompt blinks 20 on / 10
#    off. A press slides the logo for 20 ticks, then the menu takes keys.
cat >"$OUT/game.txt" <<'SCRIPT'
40  screenshot build/test/game_se.png       # SQUARE ENIX
200 screenshot build/test/game_matrix.png   # MATRIX
400 screenshot build/test/game_title.png    # title prompt, logo shown, blink on
420 press start                             # the logo slides, the menu opens (SE 1)
470 screenshot build/test/game_menu.png     # (no save: New Game and Help only)
480 press down 60                           # hold from New Game (0): 8 moves -> item 0
560 press up                                # -> 1 (Help)
570 press confirm                           # the game's help over the title
620 screenshot build/test/game_help.png
630 press cancel
680 press up                                # -> 0 (New Game)
690 press confirm                           # 16 ticks' wipe -> Field map 0: the opening event
1240 screenshot build/test/game_opening.png # story crawl (SENTENCE #53, lines fade in one by one)
1260 quit
SCRIPT
block game
t_game() {
run game 0 --replay "$OUT/game.txt" --screenshot "$OUT/game_final.png"
# (C2, Milestone 190: the help list's rows one step apart -- canary FFD_C2_CANARY=help, the old 37 layout px = 18 / 19 i-mode px)
grep -v screenshot "$OUT/game.txt" >"$OUT/game_canary_help.txt"  # (its pictures not over the run's)
FFD_C2_CANARY=help run game_canary_help 0 --replay "$OUT/game_canary_help.txt"
grep -q "^textroom: help rows " "$OUT/game_canary_help.log" && echo "ok   game: C2 rows canary (help) caught" ||
    { echo "FAIL game: C2 rows canary (help) not caught"; step_failed $LINENO; }
for want in "scene: Boot -> Title at tick 136" "title: logo effect 75: made (60 frames, 4 layers)" "title: menu open" "title: select \"Help\"" \
            "menu: help page (15 rows)" "menu: close" \
            "title: select \"New Game\"" "scene: Title -> Field" \
            "[ART] Using i-Mode pixel-art overrides" \
            "field: map 0 (5x5, 4 layers, info 125 bytes, 5 events)" \
            "event: start 1 (range at (1,1), range_in_always, 23 lines)" \
            "sentence: #53 slot 0 (in 480, hold 0 = key, out 80, mode 2, 6 lines) \"In an age long past" \
            "audio: bgm 1 (snd0_1.dat, 44100 Hz, loop 283196..5687782)" "audio: se 1" "audio: bgm stop" \
            "view: 1280x720 window -> 854x480 virtual, scale 1.500" "scene: Field, GL errors: 0"; do
    grep -qF "$want" "$OUT/game.log" || { echo "FAIL game flow: missing '$want'"; step_failed $LINENO; }
done
# (Milestone 184, T102 (b): the title's pad sounds are the game's SE 1 -- the res/raw ok / select.ogg route is the original's dead Java
#  playSound: none may play; the title's moves and picks are checked by block c3's routes title / title_help / title_settings)
if grep -q "^audio: ui " "$OUT/game.log"; then echo "FAIL game flow: a res/raw UI sound played"; step_failed $LINENO; fi
:
}

# 5a. The Prologue opening (New Game -> FieldMapStart(0)): the story crawl
#     (SENTENCE fade / key hold), the English title logo and "Prologue" card
#     (EFFECT type 7 ids 72 / 8 via btlefc_sp + btlanm_sp, KEY_INPUT waits),
#     the scripted map changes, chara motion (CHARA_ACTION / POSITION /
#     LOOK), English message windows with name tokens, the first battle
#     (ENCOUNT formation 150: the scripted sparring match against "???",
#     which Sol wins with his real LV3 stats, as on Android: "Looks like
#     you're the one who needs to come back down to earth!"), the post-battle field reload (auto event 3 sees flag
#     2:0 and event 5 continues), Glaive and Diana joining, and control on
#     the world map. Confirm every 20 ticks closes windows and attacks.
# NAME_INPUT for Sol opens at tick 2838 (frame ~5676; Milestone 105: the waits of PALETTE, KEY_INPUT, BGM_FADE and the
# message / sentence steps at the original's place in the tick, a map load is a tick of its own, 41 ticks later with the
# confirm grid -- suite_fieldtick proves the opening equal to the original tick for tick up to here; was tick 2797;
# Milestone 103: the verified fade block -- SetFade's state 1 ->
# 2 -> counting, the wait on trigger 4 -- and the original's FADE / SHAKE / FLASH waits, 20 ticks later with the
# confirm presses' 20-tick grid; was tick 2777; Milestone 77: the actors walk on their records at
# field_constant's speeds, 140 ticks later in all than the port's old 4 px / tick walks; was tick 2637; Milestone 71: the verified MoveEvent / MoveWait run the
# WAIT op's {kind 1, ticks} block through UpdateWait, 18 ticks earlier in all than the old VM's countdown;
# Milestone 68: the verified MoveMessage turns a page 2 ticks after it shows): delete the default
# name, type "Rex" (keyboard text), screenshot, Start = OK. Every later
# <cha0> token, the battle and the speaker plates must then say "Rex".
# (Milestone 113: the title's own pace -- the slide, the wipe -- starts the field 40 ticks later: every time after the title + 80.)
{ printf '340 press start\n328 press confirm\n'
  for f in $(seq 1400 40 20000); do (( f < 5670 || f > 5850 )) && echo "$f press confirm"; done
  printf '5730 press cancel\n5736 press cancel\n5742 press cancel\n5756 type Rex\n'
  printf '5790 screenshot build/test/name_input.png\n5810 press start\n'
  printf '1750 screenshot build/test/opening_logo.png\n2100 screenshot build/test/opening_move.png\n'
  printf '6400 screenshot build/test/battle.png\n20000 screenshot build/test/opening_end.png\n20010 quit\n'; } |
    env -u LD_PRELOAD awk '$2 != "press" || $3 != "start" || $1 != 340 { $1 += 80 } 1' | env -u LD_PRELOAD sort -s -n -k1,1 >"$OUT/opening.txt"
block opening
t_opening() {
rm -f "$OUT/opening_phys.bin"
FFD_ART_LOG="$OUT/opening_art.txt" FFD_DUMP_PHYS="$PWD/$OUT/opening_phys.bin" run opening 0 --replay "$OUT/opening.txt"
# "You take that back!": action command 0x43 = field_anm 16 (Sol's raised
# hand), held by flag 0x200 (command 0x86) through the line.
# (Frame-timing lines -- hitch / spike -- are ignored between the two.)
grep -vE "^(hitch|spike):" "$OUT/opening.log" | grep -A3 "chara: 0 action pose 16" | grep -qF 'take that back' ||
    { echo "FAIL opening: Sol's raised-hand pose (action 0x43) missing"; step_failed $LINENO; }
for want in "field: SetMapChange map 101 layer 0 (1,1) dir 0 (from map 0)" \
            "effect: start type 7 id 72 observe 1 (2 frames, 4 layers) (waits)" "effect: stop observe 1 (info 0)" \
            "effect: start type 7 id 8 observe 2 (40 frames, 2 layers) (waits)" "palette: mode 6 colour ffffff" \
            "chara: 8 starts 14 commands at (12,34) (event 10) tick " "chara: 8 done at (12,20) facing up" \
            "chara: 6 starts 27 commands at (0,21) (event 7) tick " "chara: 6 done at (26,21) facing right" \
            "message: #50 \"This noise--I can almost feel it.\"" \
            "message: #52 \"The time has come. Let us go, Sigurd.\"" \
            "field: SetMapChange map 1 layer 0 (3,1) dir 0 (from map 200)" \
            "message: #63 ???: \"Always with your head in the clouds, Rex!\"" \
            "name: input for member 0 (default \"Sol\", prompt #60, msg 20, flag 0)" "name: member 0 is \"Rex\"" \
            "name: member 7 is \"Glaive\"" "name: member 6 is \"Diana\"" "audio: bgm fade out over 16 ticks" \
            "sentence: #60 slot 0 (in 14, hold 0 = key, out 14, mode 0, 3 lines)" \
            "battle: encounter group 150 params (0 0 2 31 18 2), background btlbg0_0.dat, bgm 31, tick " \
            "battle: formation 150 (1 enemies, auto off, losing goes on, scripted, script 1000): ??? #48 HP 43 atk 11 def 7 agi 11" \
            "audio: bgm 31 (snd0_31.dat" "battle: end (" \
            "battle: back to map 300" \
            "battle: Sneak attack!" "battle: party Rex LV 3 HP 71/71" "battle: scripted end (BattleScaduleEnd)" \
            "message: #70 Rex: \"Looks like you're the one who needs to come back down to earth!\"" \
            "message: #71 Glaive: \"You were lucky today, Rex.\"" \
            "message: #85 Diana: \"Why else, you lunkhead! You know my brother's coming back from his expedition.\"" \
            "event: member 7 joins (party 0 6 -1 7 -1)" \
            "field: SetMapChange map 1 layer 0 (66,84) dir 1 (from map 301)" \
            "field: shake mode 1 wave 0 length 0 x 4/6 y 0/2" \
            "field: chara sheet fldchr13_0.dat = " \
            "view: 1280x720 window -> 854x480 virtual, scale 1.500"; do
    grep -qF "$want" "$OUT/opening.log" || { echo "FAIL opening: missing '$want'"; step_failed $LINENO; }
done
! grep -q "field: game over" "$OUT/opening.log" || { echo "FAIL opening: scripted battle ended the game"; step_failed $LINENO; }
# (Milestone 67: the sparring ranges come from the original under unicorn, not a video: every
# CalcPhysicAttackDmg call of this run is dumped (FFD_DUMP_PHYS) and section 6 re-runs the original on
# each image with Rand pinned to its minimum / maximum (tools/parity/emu_spar.py).)
# Back on the world map, common event 261 (parallel, map allows saving)
# switches to the 3D view at the default tilt: the last view change is it.
[[ "$(grep "field: view mode" "$OUT/opening.log" | tail -1)" == "field: view mode 3D (oblique 40, zoom 3072)" ]] ||
    { echo "FAIL opening: world map not in the 3D view"; grep "view mode" "$OUT/opening.log" | tail -3; step_failed $LINENO; }
# Music: common event 261 replays the field's current BGM (GetReferenceMap
# type 0 index 4, +0xdc58) after each map load; it must not stop it, and no
# field script may run over the battle tune. The airship engine SE 66 loops
# (se_setting.dat) until SE_STOP. The sparring match (btlbg0, ENCOUNT's p1 -- Milestone 104; a
# grass field) uses the i-mode grassland, not i-mode 18 (the arena).
# After it the field resumes without a reload: the hidden hero stays hidden
# and Glaive keeps the cell he walked to, (14,24), next to Sol.
# Each name screen fades the map and every other chara to black (PALETTE
# targets, SetPaletteChangeTarget) and leaves the chara being named lit.
for want in "audio: se 66 (loop)" "audio: se stop" \
            "battle: background btlbg0_0.dat = assets/imode_battle/btlbg0_0.png (i-mode backdrop)" \
            "chara: 2 starts 1 commands at (14,24) (event 6)" \
            "palette: mode 6 colour 000000 over 14 ticks: map effects" \
            "palette: mode 6 colour 000000 over 14 ticks: chara 0 (image 13)" \
            "palette: mode 6 colour 000000 over 14 ticks: chara 2 (image 20)" \
            "palette: mode 0 colour 000000 over 14 ticks: map charas effects"; do
    grep -qF "$want" "$OUT/opening.log" || { echo "FAIL opening: missing '$want'"; step_failed $LINENO; }
done
# (the two sparring members' swords: i-mode's sheet in its own colours, in the hand, every draw judged from the original data)
env -u LD_PRELOAD python3 tools/imode_art/check_battle_art.py --live "$OUT/opening_art.txt" || { echo "FAIL opening: battle pictures"; step_failed $LINENO; }
grep -qE '^efcimg0_2_0 g0_002_00\.png .* 1 :' "$OUT/opening_art.txt" || { echo "FAIL opening: no sword in a hand"; step_failed $LINENO; }
! grep -q "field: battle return, reload" "$OUT/opening.log" || { echo "FAIL opening: map reloaded after the battle"; step_failed $LINENO; }
[[ "$(grep -E "^audio: bgm ([0-9]+ \(|stop)" "$OUT/opening.log" | tail -1)" == "audio: bgm 21 (snd0_21.dat"* ]] ||
    { echo "FAIL opening: world map BGM not playing at the end"; grep "^audio: bgm" "$OUT/opening.log" | tail -3; step_failed $LINENO; }
awk '/^audio: bgm 31 /{b=1} b&&/^audio: bgm/&&!/bgm 31 /{print; exit} /^battle: victory|^battle: defeat|^battle: end/{exit}' \
    "$OUT/opening.log" | grep -q . && { echo "FAIL opening: battle BGM interrupted"; step_failed $LINENO; }
:
}

# 5a''. A normal battle (formation 1: two Goblins, boot_data.dat stats,
#       mon0_0.dat): Attack + target with Confirm until victory, rewards.
{ for f in $(seq 60 20 1800); do echo "$f press confirm"; done
  # (Milestone 157, T36: at frame 24 the walking-in party is still off screen, further right: the picture is taken at 30, Sol in sight.)
  printf '30 screenshot build/test/encounter_fx.png\n110 screenshot build/test/battle_goblin.png\n1800 quit\n'
  # (Milestone 97: Sol's hit effect on a Goblin, then a Goblin's attack effect on Sol.)
  printf '320 screenshot build/test/battle_hit_effect.png\n464 screenshot build/test/battle_goblin_attack.png\n'; } >"$OUT/battle.txt"
block battle
t_battle() {
FFD_DIGIT_LOG=1 FFD_BTL_TRACE="$OUT/battle.btl" run battle 0 --scene field --battle 1 --replay "$OUT/battle.txt"
for want in "battle: formation 1 (2 enemies, script 0): Goblin #1 HP 21 atk 10 def 0 agi 7 Goblin #1 HP 21" \
            "battle: sprite Goblin = assets/imode_battle/mon0_0.png (i-mode, 2x)" \
            "battle: background btlbg0_0.dat = assets/imode_battle/btlbg0_0.png (i-mode backdrop)" \
            "battle: sprite Sol = assets/imode/chapter1_v1.0.0/sp/field_sprites/z11_013.png (i-mode walking sheet, battle poses)" \
            "battle: Goblin down: EXP 10, gil 3, AP 1, 0 item kind(s)" "battle: Goblin down: EXP 20, gil 6, AP 2, 0 item kind(s)" \
            "battle: victory, 20 EXP (20 each), 6 gil, 0 JP" "battle: commands of Sol: [1 Attack] [2 Item] [3 Defend] [4 Change]" \
            "battle: end (victory)" "battle: back to map 1"; do
    grep -qF "$want" "$OUT/battle.log" || { echo "FAIL battle: missing '$want'"; grep ^battle "$OUT/battle.log"; step_failed $LINENO; }
done
# (2026-12-16: the system pictures in i-mode's drawing, game/imode_sys.h: this battle's, checked here; every run's after the pool, "syscells";
#  each damage digit the right drawing: check_digits.py on the log and on all 40 cells)
{ env -u LD_PRELOAD python3 tools/imode_art/sys_table.py --check "$OUT/battle.log" && env -u LD_PRELOAD python3 tools/imode_art/check_digits.py "$OUT/battle.log" &&
    env -u LD_PRELOAD python3 tools/imode_art/check_digits.py; } >"$OUT/battle.syscells" 2>&1 && env -u LD_PRELOAD tail -3 "$OUT/battle.syscells" ||
    { echo "FAIL battle: system pictures"; env -u LD_PRELOAD tail -8 "$OUT/battle.syscells"; step_failed $LINENO; }
:
}
grep -v screenshot "$OUT/battle.txt" >"$OUT/battle_noshot.txt"
# (Milestone 148, T16 (d): the second number's colours. Osmose (Black Magic 37, Aigis as a Black Mage) takes MP from a Leaf Bunny (the
#  second number, flag 0x20: magenta, row v=32) and gives it to Aigis (0x30: cyan, row v=48); both rows drawn from i-mode's digits,
#  check_digits.py on the log, a screenshot of the two numbers; canary: the next digit's drawing -> check_digits fails.)
{ printf '442 press down\n450 press confirm\n458 press down\n462 press down\n466 press down\n470 press confirm\n476 press confirm\n'  # (M195: one column, Fire = Down x 3)
  printf '750 screenshot build/test/battle_mp.png\n800 quit\n'; } >"$OUT/battle_mp.txt"
block battle_mp
t_battle_mp() {
mkdir -p "$OUT/mp_save"
FFD_SAVE_DIR="$PWD/$OUT/mp_save" run battle_mp 0 --scene field --battle 5 --party 1 --jobs 6 --job 1:6:30 --magic 37 --replay "$OUT/battle_mp.txt"
grep -qF "battle: Aigis casts Osmose" "$OUT/battle_mp.log" || { echo "FAIL battle_mp: no Osmose"; step_failed $LINENO; }
for v in 32 48; do
    grep -qE "^syscell: sysimg1 [0-9]+ $v 15 15 imode " "$OUT/battle_mp.log" || { echo "FAIL battle_mp: no i-mode digit of row $v"; step_failed $LINENO; }
done
{ env -u LD_PRELOAD python3 tools/imode_art/check_digits.py "$OUT/battle_mp.log" && env -u LD_PRELOAD python3 tools/imode_art/sys_table.py --check "$OUT/battle_mp.log"; } \
    >"$OUT/battle_mp.check" 2>&1 && env -u LD_PRELOAD tail -2 "$OUT/battle_mp.check" || { echo "FAIL battle_mp: digits"; env -u LD_PRELOAD tail -4 "$OUT/battle_mp.check"; step_failed $LINENO; }
grep -v screenshot "$OUT/battle_mp.txt" >"$OUT/battle_mp_canary.txt"
FFD_DIGIT_CANARY=1 FFD_SAVE_DIR="$PWD/$OUT/mp_save" run battle_mp_canary 0 --scene field --battle 5 --party 1 --jobs 6 --job 1:6:30 --magic 37 --replay "$OUT/battle_mp_canary.txt"
if env -u LD_PRELOAD python3 tools/imode_art/check_digits.py "$OUT/battle_mp_canary.log" >"$OUT/battle_mp_canary.check"; then
    echo "FAIL battle_mp canary (the next digit's drawing): check_digits passed"; step_failed $LINENO
else echo "ok   battle_mp canary: $(env -u LD_PRELOAD tail -1 "$OUT/battle_mp_canary.check")"; fi
:
}
block battle_digit_canary
t_battle_digit_canary() {
FFD_DIGIT_CANARY=1 run battle_digit_canary 0 --scene field --battle 1 --replay "$OUT/battle_noshot.txt"
if env -u LD_PRELOAD python3 tools/imode_art/check_digits.py "$OUT/battle_digit_canary.log" >"$OUT/battle_digit_canary.check"; then
    echo "FAIL battle digit canary (the next digit's drawing): check_digits passed"; step_failed $LINENO
else echo "ok   battle digit canary: $(env -u LD_PRELOAD tail -1 "$OUT/battle_digit_canary.check")"; fi
# (the system pictures' canary: Android's sheet everywhere -> sys_table.py --check must fail)
FFD_SYSCELL_CANARY=1 run battle_syscell_canary 0 --scene field --battle 1 --replay "$OUT/battle_noshot.txt"
if env -u LD_PRELOAD python3 tools/imode_art/sys_table.py --check "$OUT/battle_syscell_canary.log" >"$OUT/battle_syscell_canary.check"; then
    echo "FAIL system pictures canary (Android's sheet): sys_table.py --check passed"; step_failed $LINENO
else echo "ok   system pictures canary: $(env -u LD_PRELOAD tail -1 "$OUT/battle_syscell_canary.check")"; fi
:
}
block battle_surprise
t_battle_surprise() {

# 5a-anm (Milestone 91). The battle actors drawn from the verified animation player (game/mtx_anm.cpp: MtxObjCtrl::Exec
#       / Draw, MtxAnmData::Draw's frame walk): every battle prints a draw-check line (each drawn party actor's image
#       region and mirror against its animator's anime / frame / flip, every drawn frame); all must show 0
#       mismatches (checked over every log at the end). The sneak and back attacks start turned (sneak) / mirrored
#       (back); the attack's step-in, the weapon and the turn; FFD_DRAW_CANARY=1 (the renderer drops the flip)
#       must mismatch.
for sv in 2 4; do
    { for f in $(seq 60 20 2700); do echo "$f press confirm"; done
      printf "60 screenshot build/test/battle_surprise${sv}_start.png\n446 screenshot build/test/battle_surprise${sv}_attack.png\n2690 screenshot build/test/battle_surprise${sv}_victory.png\n2700 quit\n"; } >"$OUT/battle_surprise$sv.txt"
    FFD_BTL_TRACE="$OUT/battle_surprise$sv.btl" FFD_SURPRISE=$sv run battle_surprise$sv 0 --scene field --battle 1 --replay "$OUT/battle_surprise$sv.txt"
    l=$(grep -oP "battle: draw-check \K[0-9]+ actor frames \([0-9]+ mirrored\), [0-9]+ weapon frames, [0-9]+ mismatches" "$OUT/battle_surprise$sv.log" | head -1 || true)
    read -r nf _ _ nm _ nw _ _ nb _ <<<"${l//[(),]/ }"
    [[ -n "$l" && ${nf:-0} -ge 500 && ${nm:-0} -ge 100 && ${nw:-0} -ge 4 && ${nb:-1} -eq 0 ]] &&
        echo "ok   battle_surprise$sv: draw-check $l" || { echo "FAIL battle_surprise$sv: draw-check '$l'"; step_failed $LINENO; }
    grep -qF "battle: victory, 20 EXP" "$OUT/battle_surprise$sv.log" || { echo "FAIL battle_surprise$sv: no victory"; step_failed $LINENO; }
done
grep -qF "battle: InitBtl: surprise bits 0x12" "$OUT/battle_surprise2.log" && grep -qF "battle: InitBtl: surprise bits 0x14" "$OUT/battle_surprise4.log" ||
    { echo "FAIL battle_surprise: the forced sneak / back attack did not start"; step_failed $LINENO; }
:
}
block cursor_art battle_surprise
t_cursor_art() {
# Milestone 111: the hand cursor. Every run above and below compares each frame's cursors with the verified state (run():
# FFD_CURSOR_CHECK); the art table against the data; the canaries: a hand without its bob (a menu), without its flip (the
# back attack mirrors the target hand and the marker).
env -u LD_PRELOAD PYTHONPATH="$PWD/build/pylib:tools/parity" python3 tools/parity/check_cursor_art.py orig/android/assets/main.obb assets/imode \
    src/game/hand_cursor.cpp || { echo "FAIL cursor art table"; step_failed $LINENO; }
grep -qE "^cursor check: [0-9]+ frames, [1-9][0-9]+ cursors, 0 frames differ, 0 pixel-font cursors: passed" "$OUT/battle_surprise4.log" ||
    { echo "FAIL battle_surprise4: no cursors checked"; step_failed $LINENO; }
:
}
printf '%s\n' '40 press menu' '90 quit' | late >"$OUT/cursor_menu.txt"
cursor_canary() {  # <1 the bob | 2 the flip> args...
    local k=$1; shift
    FFD_CURSOR_CHECK=1 FFD_CURSOR_CANARY=$k ffd "$@" >"$OUT/cursor_canary$k.log" 2>&1 || true
    if grep -q "^cursor check: .* FAILED" "$OUT/cursor_canary$k.log"; then echo "ok   cursor canary $k caught"
    else echo "FAIL cursor canary $k not caught"; step_failed $LINENO; fi
}
block cursor_canary1
t_cursor_canary1() {
cursor_canary 1 --scene field --no-encounters --replay "$OUT/cursor_menu.txt"
:
}
block cursor_canary2 battle_surprise
t_cursor_canary2() {
FFD_SURPRISE=4 cursor_canary 2 --scene field --battle 1 --replay "$OUT/battle_surprise4.txt"
:
}
block battle_draw_canary battle_surprise
t_battle_draw_canary() {
FFD_DRAW_CANARY=1 FFD_SURPRISE=2 run battle_draw_canary 0 --scene field --battle 1 --replay "$OUT/battle_surprise2.txt"
grep -qP "battle: draw-check .*, [1-9][0-9]* mismatches" "$OUT/battle_draw_canary.log" &&
    echo "ok   battle draw-check canary (the flip dropped) mismatches" || { echo "FAIL battle draw-check canary: no mismatch"; step_failed $LINENO; }
:
}
# T23 (Milestone 142): the AUTO mark (sys_standin.png's AUTO on the party window's top edge) is drawn on exactly the frames whose last step left the
# original's auto button (+0x12) on: a walk from the Prologue start into a battle, auto on / off / on (X: T5 (b), the menu key until M146), the battle won, a second encounter
# (auto kept by +0x6e35), off there. tools/check_automark.py: the drawn frames against the tick's own state lines and the trace's K lines; canary
# FFD_AUTO_CANARY=1 (a port copy one tick late) must fail. Screenshots: battle_auto_{off,on,kept,offagain}.png.
printf '%s\n' '30 press right 400' '440 press down 400' '850 press left 400' '1000 press x' '1200 press x' '1250 screenshot build/test/battle_auto_off.png' \
    '1260 press up 400' '1300 press x' '1400 screenshot build/test/battle_auto_on.png' '1700 press confirm' '1800 press confirm' '2000 press right 300' \
    '2310 press down 300' '2620 press left 300' '2930 press up 300' '3250 screenshot build/test/battle_auto_kept.png' '3400 press x' \
    '3500 screenshot build/test/battle_auto_offagain.png' '3600 quit' >"$OUT/battle_auto.txt"
grep -v screenshot "$OUT/battle_auto.txt" >"$OUT/battle_auto_canary.txt"
block battle_auto
t_battle_auto() {
FFD_AUTO_LOG=1 FFD_BTL_TRACE="$OUT/battle_auto.btl" run battle_auto 0 --scene field --replay "$OUT/battle_auto.txt"
env -u LD_PRELOAD python3 tools/check_automark.py "$OUT/battle_auto.log" "$OUT/battle_auto.btl" --kept || { echo "FAIL battle_auto (the AUTO mark)"; step_failed $LINENO; }
FFD_AUTO_CANARY=1 FFD_AUTO_LOG=1 run battle_auto_canary 0 --scene field --replay "$OUT/battle_auto_canary.txt"
if env -u LD_PRELOAD python3 tools/check_automark.py "$OUT/battle_auto_canary.log" --kept >/dev/null; then echo "FAIL battle_auto canary: no wrong frame"; step_failed $LINENO
else echo "ok   battle_auto canary (the mark one tick late) found"; fi
:
}
# T22 (Milestone 142, part 1): the command list in two columns (pad UI): column 1 Attack / the job commands / Item, column 2 Defend / Change /
# Escape (Right / Left switch). Diana (back row) picks Defend, Change (the row change) from column 2; Escape (the Run button held while Confirm is
# held) where this formation refuses ("Cannot run!") and in the Prologue's first encounter (escaped). Each traced and compared with the original
# step by step (suite_ticks); canary FFD_CMD_CANARY=1: column 2's Change gives Defend's row -> no Change picked. Screenshots battle_col_*.png.
for x in defend:'420 press right;430 press confirm;426 screenshot build/test/battle_col_defend.png' \
    change:'420 press right;426 press down;432 screenshot build/test/battle_col_change.png;436 press confirm'; do
    { echo "${x#*:}" | env -u LD_PRELOAD tr ';' '\n'; for f in $(seq 500 20 1800); do echo "$f press confirm"; done; echo "1800 quit"; } |
        env -u LD_PRELOAD sort -s -n -k1,1 >"$OUT/battle_col_${x%%:*}.txt"
done
printf '%s\n' '420 press right' '426 press down' '432 press down' '434 screenshot build/test/battle_col_escape.png' '440 key confirm down' \
    '700 key confirm up' '900 quit' >"$OUT/battle_col_refused.txt"
printf '%s\n' '30 press right 400' '440 press down 400' '850 press left 400' '1330 press right' '1340 press down' '1350 press down' \
    '1360 key confirm down' '1900 key confirm up' '2000 quit' >"$OUT/battle_col_escape.txt"
block battle_columns
t_battle_columns() {
local n
for n in defend change refused; do
    FFD_PAD_LOG="$OUT/battle_col_$n.pad" FFD_BTL_TRACE="$OUT/battle_col_$n.btl" run "battle_col_$n" 0 --scene field --battle 1 --party 0,6 --row 6:1 --mute \
        --replay "$OUT/battle_col_$n.txt"
done
FFD_PAD_LOG="$OUT/battle_col_escape.pad" FFD_BTL_TRACE="$OUT/battle_col_escape.btl" run battle_col_escape 0 --scene field --mute --replay "$OUT/battle_col_escape.txt"
saw battle_col_defend "^W [0-9]+ 0 3 3 " "battle: end \(victory\)"
saw battle_col_change "^W [0-9]+ 0 3 4 " "battle: end \(victory\)"
saw battle_col_refused "battle: top: Cannot run!"
saw battle_col_escape "battle: escaped" "battle: end \(escaped\)"
env -u LD_PRELOAD python3 tools/parity/check_pad.py log "$OUT"/battle_col_*.pad || { echo "FAIL battle_columns: the d-pad"; step_failed $LINENO; }
grep -v screenshot "$OUT/battle_col_change.txt" >"$OUT/battle_col_canary.txt"
FFD_CMD_CANARY=1 FFD_BTL_TRACE="$OUT/battle_col_canary.btl" run battle_col_canary 0 --scene field --battle 1 --party 0,6 --row 6:1 --mute \
    --replay "$OUT/battle_col_canary.txt"
if grep -qE "^W [0-9]+ 0 3 4 " "$OUT/battle_col_canary.btl"; then echo "FAIL battle_columns canary: Change still picked"; step_failed $LINENO
else echo "ok   battle_columns canary (column 2's Change gives another row) found"; fi
:
}
# T22 part 2 (Milestone 143): the bottom row -- enemy names | the command window | the party window (packed by ROOM BETWEEN THE TEXTS, the
# current HP only), the command window only while the original's list is open, Escape greyed by IsEscapeOK, the blinking triangle on Item's row.
# 5 members with the longest names (two typed, 8 letters) against 4 monsters (formation 117) and 1 member against 5 of one kind (51), at
# 640 x 384, 640 x 400, 1280 x 720 and 1920 x 1080; tools/check_row.py (windows fixed, shown only when open, the room, the blink).
# Milestone 151 (T27 / T28): i-mode's box on every window (FFD_IMODE_BOX_LOG: check_box.py in block imode_look), the three windows side by
# side at every width sharing their borders, no black gap (the enemy window over the command window's place while no list is open), the
# black / white triangle turned at the command window's bottom right, the thin top bar's text centred both ways. Canaries FFD_ROW_CANARY=
# cmd (drawn while nobody's list is open) / move (the party window moved by the open list) / oldhp (the "/" and maximum drawn again) / tri
# (never white) / top (the top bar's text 3 i-mode px low) / gap (the black slot back) -> each must fail. Screenshots battle_row_*.png.
block bar_guide
t_bar_guide() {
# Milestone 156 (PHASE2.md section 3, "BATTLE: THE USER'S PICTURE WINS"; tools/check_bar_guide.py): the bottom bar at 1280 x 800 in the
# guide's fight and state (formation 117, Augustin the White Mage, the command list open) against summary/design-battle-triangle/
# battle_bar_guide.gif: every frame column, text top and x, number edge and gauge 0 px off, no band (M191, T110 / T117: per window -- the
# windows' edges are the fixed bar's, the rows one pitch, the gauge i-mode's: block t117). Canaries FFD_ROW_CANARY= lit (the band
# back) / rowdown (the second party row 1 i-mode px down) -> must fail. (Skipped with a note where the summary folder is not mounted.)
local G=/mnt/c/Users/you/Desktop/FFD-pixel-remaster-project/summary/design-battle-triangle/battle_bar_guide.gif c
if [[ ! -f "$G" ]]; then echo "note bar_guide: the guide picture is not here ($G)"; return 0; fi
for c in none lit rowdown; do
    printf '%s\n' "418 screenshot build/test/bar_guide_$c.png" '420 quit' >"$OUT/bar_guide_$c.txt"
    FFD_ROW_CANARY=$c run "bar_guide_$c" 0 --size 1280x800 --scene field --battle 117 --party 0,6,1,7,2 --name 0:Augustin --name 7:Gwendoly \
        --job 0:5:1 --mute --replay "$OUT/bar_guide_$c.txt"
done
env -u LD_PRELOAD python3 tools/check_bar_guide.py "$OUT/bar_guide_none.png" --guide "$G" >"$OUT/bar_guide.txt" 2>&1 && env -u LD_PRELOAD tail -1 "$OUT/bar_guide.txt" ||
    { echo "FAIL bar_guide"; env -u LD_PRELOAD head -8 "$OUT/bar_guide.txt"; step_failed $LINENO; }
for c in lit rowdown; do
    if env -u LD_PRELOAD python3 tools/check_bar_guide.py "$OUT/bar_guide_$c.png" --guide "$G" >/dev/null 2>&1; then echo "FAIL bar_guide canary $c passed"; step_failed $LINENO
    else echo "ok   bar_guide canary ($c) found"; fi
done
:
}
block t117
t_t117() {
# Milestone 191 (PHASE2.md T110 / T117; game/battle_system.cpp's Layout / AtbFrame / AtbFill; tools/check_row.py "windows" / "atb",
# tools/check_atb.py, tools/imode_art/make_atb_frame.py): THE FIXED BAR and i-mode's ATB gauge (J3). (a) the guide's fight at 1280 x 800:
# Augustin (White Mage) casts Haste on Diana (Dragoon), then every turn Attack -- ready, normal, Haste, charging (the cast); the same at
# --render-hz 240 (the growth between ticks never past the tick's value); (b) Slow on Aigis -- Slow; (c) the game's longest enemy name
# (chapter 11 formation 114: "Itztlacoliuhqui" x 2, the member KO: an empty gauge) at 640 x 384, 1280 x 720 and 1280 x 800, whole and
# still with its count; (d) two members at 1280 x 720 (the rows over the verified slots). check_row.py over all: the three windows at one
# place per view width, every gauge's place / rows / pitch / fill length / colour pair, the rooms; check_atb.py on the screenshots: every
# frame pixel = sys_atb_frame.png, the fills' three rows in a verified pair; every state seen. Canaries FFD_ROW_CANARY= move (the party
# window moved by the list) / gauge (8 px left) / atblong (the fill 1 i-mode px long) / atbswap (edge and core swapped) / pitch (the
# third row 1 i-mode px down) -> check_row.py (atbswap: check_atb.py too) fails (M193: "ename" retired, the guide's windows: block t193).
local c sz r keys="$OUT/t117_keys.txt" slow="$OUT/t117_slowkeys.txt"
env -u LD_PRELOAD python3 tools/imode_art/make_atb_frame.py --check || { echo "FAIL t117: the ATB frame"; step_failed $LINENO; }
# (M195, T133: the list in one column -- Haste, the second entry, is Down from Slow; M191-M194: Right in the two columns)
{ printf '%s\n' '420 press down' '426 press confirm' '432 press down' '438 press confirm' '446 press down' '452 press confirm'
  for f in $(seq 470 12 1400); do echo "$f press confirm"; done
  printf '%s\n' "418 screenshot build/test/t117_list.png" "700 screenshot build/test/t117_a700.png" "1000 screenshot build/test/t117_a1000.png" '1402 quit'; } >"$keys"
{ printf '%s\n' '420 press down' '426 press confirm' '432 press confirm' '440 press right' '446 press down' '450 press down' '456 press confirm'
  for f in $(seq 470 12 1100); do echo "$f press confirm"; done
  printf '%s\n' "800 screenshot build/test/t117_b800.png" '1102 quit'; } >"$slow"
local P=(--scene field --battle 117 --party 0,6,1,7,2 --name 0:Augustin --job 0:5:1 --job 6:9:1 --magic 4,18 --mute)
FFD_ROW_LOG=1 run t117_a 0 --size 1280x800 "${P[@]}" --replay "$keys"
awk '{ $1 = $1 * 4; print }' "$keys" | sed 's#t117_\(list\|a700\|a1000\)#t117_240_\1#' >"$OUT/t117_keys240.txt"  # (frame numbers count rendered frames)
FFD_ROW_LOG=1 run t117_a240 0 --size 1280x800 --render-hz 240 "${P[@]}" --replay "$OUT/t117_keys240.txt"
FFD_ROW_LOG=1 run t117_b 0 --size 1280x800 "${P[@]}" --replay "$slow"
for sz in 640x384 1280x720 1280x800; do
    printf '%s\n' "418 screenshot build/test/t117_long_$sz.png" '420 quit' >"$OUT/t117_long_$sz.txt"
    FFD_ROW_LOG=1 run "t117_long_$sz" 0 --size "$sz" --scene field --chapter 11 --battle 114 --party 0,6,1,7,2 --mute --replay "$OUT/t117_long_$sz.txt"
done
printf '%s\n' "418 screenshot build/test/t117_two.png" '420 quit' >"$OUT/t117_two.txt"
FFD_ROW_LOG=1 run t117_two 0 --size 1280x720 --scene field --battle 117 --party 0,6 --mute --replay "$OUT/t117_two.txt"
env -u LD_PRELOAD python3 tools/check_row.py "$OUT"/t117_a.log "$OUT"/t117_a240.log "$OUT"/t117_b.log "$OUT"/t117_long_*.log "$OUT"/t117_two.log >"$OUT/t117.check" 2>&1 &&
    env -u LD_PRELOAD tail -1 "$OUT/t117.check" || { env -u LD_PRELOAD tail -6 "$OUT/t117.check"; echo "FAIL t117 (check_row)"; step_failed $LINENO; }
for st in ready normal haste slow charging; do
    grep -q "'$st'" "$OUT/t117.check" || { echo "FAIL t117: no '$st' gauge in the runs"; step_failed $LINENO; }
done
grep -a -q "rowtext E [0-9]* [0-9]* 178 Itztlacoliuhqui" "$OUT/t117_long_640x384.log" || { echo "FAIL t117: the longest enemy name not drawn whole (the merged window)"; step_failed $LINENO; }
for r in "t117_list.png t117_a.log" "t117_b800.png t117_b.log" "t117_long_1280x800.png t117_long_1280x800.log"; do
    set -- $r
    env -u LD_PRELOAD python3 tools/check_atb.py "build/test/$1" "$OUT/$2" || { echo "FAIL t117 (check_atb $1)"; step_failed $LINENO; }
done
env -u LD_PRELOAD python3 tools/check_atb.py build/test/t117_long_640x384.png "$OUT/t117_long_640x384.log" --scale 1 ||
    { echo "FAIL t117 (check_atb 640 x 384)"; step_failed $LINENO; }
for c in move gauge atblong atbswap pitch; do  # (M193: "ename" retired with the longest-name enemy box: T110's guide windows, block t193)
    printf '%s\n' '420 press down' '426 press confirm' "436 screenshot build/test/t117_canary_$c.png" '470 quit' >"$OUT/t117_canary_$c.txt"
    FFD_ROW_CANARY=$c FFD_ROW_LOG=1 run "t117_canary_$c" 0 --size 1280x800 "${P[@]}" --replay "$OUT/t117_canary_$c.txt"
    if env -u LD_PRELOAD python3 tools/check_row.py "$OUT/t117_canary_$c.log" >/dev/null 2>&1 &&
       { [[ $c != atbswap ]] || env -u LD_PRELOAD python3 tools/check_atb.py "build/test/t117_canary_$c.png" "$OUT/t117_canary_$c.log" >/dev/null 2>&1; }; then
        echo "FAIL t117 canary $c passed"; step_failed $LINENO
    else echo "ok   t117 canary ($c) found"; fi
done
:
}
block battle_bottom
t_battle_bottom() {
local sz c n
for sz in 640x384 640x400 1280x720 1920x1080; do  # (M151, T28: 640 x 400 = the user's 16:10 laptop's view; 1920 x 1080 the common monitor)
    printf '%s\n' "300 screenshot build/test/battle_row_wait_$sz.png" "418 screenshot build/test/battle_row_col1_$sz.png" '422 press right' \
        "428 screenshot build/test/battle_row_col2_$sz.png" "436 screenshot build/test/battle_row_col2b_$sz.png" '440 quit' >"$OUT/battle_row5_$sz.txt"
    printf '%s\n' "200 screenshot build/test/battle_row_empty_$sz.png" '440 quit' >"$OUT/battle_row1_$sz.txt"
    FFD_IMODE_BOX_LOG=1 FFD_ROW_LOG=1 run "battle_row5_$sz" 0 --size "$sz" --scene field --battle 117 --party 0,6,1,7,2 --name 0:Augustin --name 7:Gwendoly --mute \
        --replay "$OUT/battle_row5_$sz.txt"
    FFD_ROW_LOG=1 run "battle_row1_$sz" 0 --size "$sz" --scene field --battle 51 --party 0 --mute --replay "$OUT/battle_row1_$sz.txt"
done
env -u LD_PRELOAD python3 tools/check_row.py "$OUT"/battle_row[15]_*.log || { echo "FAIL battle_bottom (the bottom row)"; step_failed $LINENO; }
grep -v screenshot "$OUT/battle_row5_1280x720.txt" >"$OUT/battle_row_canary.txt"
for c in cmd move oldhp tri top gap band; do  # (M151, T28: top = the top bar's text 3 i-mode px low, gap = M143's black slot back; M152, T29: band = the bar at 0x113 again)
    FFD_ROW_CANARY=$c FFD_ROW_LOG=1 run "battle_row_canary_$c" 0 --size 1280x720 --scene field --battle 117 --party 0,6,1,7,2 --name 0:Augustin \
        --name 7:Gwendoly --mute --replay "$OUT/battle_row_canary.txt"
    if env -u LD_PRELOAD python3 tools/check_row.py "$OUT/battle_row_canary_$c.log" >/dev/null; then echo "FAIL battle_bottom canary $c: passed"; step_failed $LINENO
    else echo "ok   battle_bottom canary ($c) found"; fi
done
# (Milestone 145, T20) canaries: the target list window drawn again (tlist) / the original's full-width target-mode window (tmode) -> must fail
mkdir -p "$OUT/battle_tgt_save" && printf 'battle_wait = 1\nbattle_speed = 3\n' >"$OUT/battle_tgt_save/config.ini"
printf '%s\n' '300 press down' '310 press confirm' '320 press confirm' '330 press left' '338 press down' '346 press left' '354 press right' \
    '362 press right' '374 press left' '404 press confirm' '600 quit' >"$OUT/battle_tgt_canary.txt"
for c in tlist tmode; do
    FFD_ROW_CANARY=$c FFD_ROW_LOG=1 FFD_SURPRISE=1 FFD_SAVE_DIR="$PWD/$OUT/battle_tgt_save" run "battle_tgt_canary_$c" 0 --scene field --battle 1 --party 6 \
        --magic 1,2,3 --mute --replay "$OUT/battle_tgt_canary.txt"
    if env -u LD_PRELOAD python3 tools/check_row.py --need-target "$OUT/battle_tgt_canary_$c.log" >/dev/null; then echo "FAIL battle_bottom canary $c: passed"; step_failed $LINENO
    else echo "ok   battle_bottom canary ($c) found"; fi
done
:
}
# T22 part 2's rest + T21 (Milestone 144): the sub-menus inside the bottom bar and the hands' window. A list page (spells, items, the hands)
# is drawn in the bar left of the party window (game/battle_system.cpp DrawBarList), its help line the verified skill info's text, the rows
# that fit, scrolling with i-mode's up / down arrows, L / R a page. Replays at 640 x 384 and 1280 x 720: Aigis's spell page (6 spells) and
# Sol's item page (15 items + the Equipment row) walked to their last entry, paged back, Up to the Equipment row; tools/check_row.py (nothing
# above the bar's top edge, the chosen entry shown, the arrows exactly where rows are hidden and their blink, every long list's last entry
# reached) and check_pad.py (the d-pad's rule). The hands' window (T21, pad only; each under emu_ticks in suite_ticks, fought to the victory
# so the roster's equipment words and the bag are compared after the battle): swap the right hand's weapon (Broadsword), a shield on and off
# (Down = a tap on the left hand: JobsMenuEquipList::TouchUp's "h1"), a refused hand (the Iron Bow takes both: IsPartEquip refuses L-Hand),
# Back at every step without a change. Canaries FFD_ROW_CANARY= above (the help line one row above the bar) / reach (the last entry not
# reachable) -> check_row.py fails; hands (the Equipment row not reachable) -> the swap is never asked for.
BAR_ITEMS="--item 420:2 --item 421:2 --item 422:2 --item 423:2 --item 424:2 --item 425:2 --item 426:2 --item 427:2 --item 428:2 --item 429:2 --item 430:2 --item 431:2 --item 432:2 --item 433:2 --item 434:2"
BAR_HANDS="--item 420:3 --item 21:1 --item 215:1 --item 155:1"
for sz in 640x384 1280x720; do
    { printf '%s\n' '616 press down' '626 press confirm' "632 screenshot build/test/battle_bar_items_$sz.png"; for i in $(seq 0 25); do echo "$((636+i*4)) press down"; done
      printf '%s\n' "744 screenshot build/test/battle_bar_items_end_$sz.png" '748 press l' '758 press r' '764 press l' '770 press l' '776 press l' \
        '782 press l' '788 press up' "794 screenshot build/test/battle_bar_equipment_$sz.png" '800 quit'; } >"$OUT/bar_items_$sz.txt"
    { printf '%s\n' '442 press down' '450 press confirm' "456 screenshot build/test/battle_bar_spells_$sz.png"; for i in $(seq 0 15); do echo "$((460+i*4)) press down"; done
      printf '%s\n' "530 screenshot build/test/battle_bar_spells_end_$sz.png" '534 press l' '540 press l' '600 quit'; } >"$OUT/bar_spells_$sz.txt"
done
hands_open='616 press down\n626 press confirm\n634 press up\n642 press confirm\n'
printf "${hands_open}650 press confirm\n658 press confirm\n666 screenshot build/test/battle_hands_swap.png\n670 press cancel\n678 press cancel\n686 press up\n694 press confirm\n702 press confirm\n" >"$OUT/bar_hands_swap.txt"
printf "${hands_open}650 press down\n658 press confirm\n666 press confirm\n674 screenshot build/test/battle_hands_shield.png\n680 press confirm\n688 press r\n694 screenshot build/test/battle_hands_remove.png\n696 press confirm\n708 press cancel\n716 press cancel\n724 press up\n732 press confirm\n740 press confirm\n" >"$OUT/bar_hands_shield.txt"
printf "${hands_open}650 press confirm\n658 press down\n662 press down\n666 press confirm\n674 press down\n680 screenshot build/test/battle_hands_refused.png\n684 press cancel\n692 press cancel\n700 press up\n708 press confirm\n716 press confirm\n" >"$OUT/bar_hands_refused.txt"
printf "${hands_open}650 press confirm\n658 press cancel\n664 screenshot build/test/battle_hands_back.png\n666 press cancel\n674 press cancel\n682 press up\n690 press confirm\n698 press confirm\n" >"$OUT/bar_hands_back.txt"
for t in swap shield refused back; do
    for f in $(seq 800 40 2400); do printf '%s press confirm\n%s press confirm\n' "$f" "$((f+10))"; done >>"$OUT/bar_hands_$t.txt"
    echo "2700 quit" >>"$OUT/bar_hands_$t.txt"
done
block battle_bar
t_battle_bar() {
local sz c
mkdir -p "$OUT/bar_save" && printf 'battle_wait = 1\nbattle_speed = 6\n' >"$OUT/bar_save/config.ini"
mkdir -p "$OUT/bar_isave" && printf 'battle_speed = 6\n' >"$OUT/bar_isave/config.ini"
for sz in 640x384 1280x720; do
    # shellcheck disable=SC2086
    FFD_ROW_LOG=1 FFD_PAD_LOG="$OUT/bar_items_$sz.pad" FFD_SAVE_DIR="$PWD/$OUT/bar_isave" run "bar_items_$sz" 0 --size "$sz" --scene field --battle 1 $BAR_ITEMS --mute \
        --replay "$OUT/bar_items_$sz.txt"
    FFD_ROW_LOG=1 FFD_PAD_LOG="$OUT/bar_spells_$sz.pad" FFD_SAVE_DIR="$PWD/$OUT/bar_save" run "bar_spells_$sz" 0 --size "$sz" --scene field --battle 5 --party 1 \
        --magic 1,2,3,4,5,6,7,8,9,10,25,26,27,28,29,30 --mute --replay "$OUT/bar_spells_$sz.txt"
done
env -u LD_PRELOAD python3 tools/check_row.py "$OUT"/bar_items_*.log "$OUT"/bar_spells_*.log || { echo "FAIL battle_bar (the lists in the bar)"; step_failed $LINENO; }
grep -qE "^bar 1 3 16 0 " "$OUT/bar_items_1280x720.log" || { echo "FAIL battle_bar: the Equipment row never chosen"; step_failed $LINENO; }
env -u LD_PRELOAD python3 tools/parity/check_pad.py log "$OUT"/bar_items_*.pad "$OUT"/bar_spells_*.pad || { echo "FAIL battle_bar: the d-pad"; step_failed $LINENO; }
for c in above reach; do
    # shellcheck disable=SC2086
    FFD_ROW_CANARY=$c FFD_ROW_LOG=1 FFD_SAVE_DIR="$PWD/$OUT/bar_isave" run "bar_canary_$c" 0 --size 640x384 --scene field --battle 1 $BAR_ITEMS --mute \
        --replay "$OUT/bar_items_640x384.txt"
    if env -u LD_PRELOAD python3 tools/check_row.py "$OUT/bar_canary_$c.log" >/dev/null; then echo "FAIL battle_bar canary $c: passed"; step_failed $LINENO
    else echo "ok   battle_bar canary ($c) found"; fi
done
:
}
# (the hands' replays: a block of their own, T24's ~3 minute rule)
block battle_hands
t_battle_hands() {
local t
mkdir -p "$OUT/hands_save" && printf 'battle_speed = 6\n' >"$OUT/hands_save/config.ini"
for t in swap shield refused back; do
    # shellcheck disable=SC2086
    FFD_PAD_LOG="$OUT/bar_hands_$t.pad" FFD_BTL_TRACE="$OUT/bar_hands_$t.btl" FFD_SAVE_DIR="$PWD/$OUT/hands_save" run "bar_hands_$t" 0 --size 1280x720 --scene field \
        --battle 1 $BAR_HANDS --mute --replay "$OUT/bar_hands_$t.txt"
done
env -u LD_PRELOAD python3 tools/parity/check_pad.py log "$OUT"/bar_hands_*.pad || { echo "FAIL battle_hands: the d-pad"; step_failed $LINENO; }
saw bar_hands_swap "^W [0-9]+ 5 4 0 " "battle: end \(victory\)"
saw bar_hands_shield "^W [0-9]+ 5 6 0 0 h1" "^W [0-9]+ 5 4 0 " "^W [0-9]+ 5 4 1 " "battle: end \(victory\)"
saw bar_hands_refused "^W [0-9]+ 5 4 2 " "battle: hands: hand 1 refused" "battle: end \(victory\)"
saw bar_hands_back "battle: end \(victory\)"
if grep -qE "^W [0-9]+ 5 [46] " "$OUT/bar_hands_back.btl"; then echo "FAIL battle_bar: Back changed the equipment"; step_failed $LINENO; fi
grep -v screenshot "$OUT/bar_hands_swap.txt" >"$OUT/bar_hands_canary.txt"
# shellcheck disable=SC2086
FFD_ROW_CANARY=hands FFD_BTL_TRACE="$OUT/bar_hands_canary.btl" FFD_SAVE_DIR="$PWD/$OUT/hands_save" run bar_hands_canary 0 --size 1280x720 --scene field --battle 1 \
    $BAR_HANDS --mute --replay "$OUT/bar_hands_canary.txt"
if grep -qE "^W [0-9]+ 5 4 " "$OUT/bar_hands_canary.btl"; then echo "FAIL battle_hands canary: the swap still asked for"; step_failed $LINENO
else echo "ok   battle_hands canary (the Equipment row not reachable) found"; fi
:
}
block battle_sounds battle
t_battle_sounds() {

# 5a'''. Battle sounds, pause and Active mode (formation 1 again): hit
#        sounds come from the btlefc_sp.dat type-4 hit effects
#        (PlayAttackEffect: Sol's sword = 4/2 -> SE 19, Goblin bare hands =
#        4/0 -> SE 16 then 17); (Milestone 57: EneActionDead's own SE is 0xb, on its
#        boss branch -- the GUESS flow's SE 13 is gone);
#        Start pauses / resumes. (Active battle mode -- a monster acting
#        while the command window is open -- is checked in battle_ko: LV3
#        Sol one-shots these Goblins.)
for want in "audio: se 19" "audio: se 13" "audio: se 20"; do  # (the original's own: emu_ticks compares each order)
    grep -qF "$want" "$OUT/battle.log" || { echo "FAIL battle sounds/active: missing '$want'"; step_failed $LINENO; }
done
:
}
block battle_pause
t_battle_pause() {
# (The battle opens after the field's 22-tick encounter effect and its 20-tick intro.)
{ printf '110 press start\n120 screenshot build/test/battle_pause.png\n150 press start\n'
  for f in $(seq 170 20 1900); do echo "$f press confirm"; done; printf '1900 quit\n'; } >"$OUT/battle_pause.txt"
FFD_BTL_TRACE="$OUT/battle_pause.btl" run battle_pause 0 --scene field --battle 1 --replay "$OUT/battle_pause.txt"
for want in "battle: paused" "battle: resumed" "battle: end (victory)"; do
    grep -qF "$want" "$OUT/battle_pause.log" || { echo "FAIL battle_pause: missing '$want'"; step_failed $LINENO; }
done
# Nothing happens while paused: no attack between the pause and the resume.
awk '/^battle: paused/{p=1;next} /^battle: resumed/{exit} p&&/^battle: .* -> /{f=1} END{exit f}' "$OUT/battle_pause.log" ||
    { echo "FAIL battle_pause: actions while paused"; step_failed $LINENO; }
:
}

# 5a-ko. Counters repeat: Sol idles against two Leaf Bunnies (formation 5)
#        until defeated; every hit he takes rolls the counter again, so a
#        battle shows several (the KO pose is drawn from row 5's 24 px cell).
# (Milestone 63: the monsters run their real bsc.dat scripts now. Formation 25's Steel Bats
# mix Bloodfeast -- magic, which never rolls a counter -- into their attacks, and their rolls
# with this replay all miss Sol's 50%, so the check moved to formation 5 as described above.)
# In Active mode the Bunnies also act while his command window is open.
printf '%s\n' '1400 screenshot build/test/battle_ko.png' '4500 quit' >"$OUT/battle_ko.txt"
block battle_ko
t_battle_ko() {
FFD_BTL_TRACE="$OUT/battle_ko.btl" run battle_ko 0 --scene field --battle 5 --replay "$OUT/battle_ko.txt"
grep -qF "battle: active mode: Leaf Bunny acts during the command window" "$OUT/battle_ko.log" ||
    { echo "FAIL battle_ko: no monster action during the command window (Active mode)"; step_failed $LINENO; }
grep -qF "battle: defeat -> game over" "$OUT/battle_ko.log" || { echo "FAIL battle_ko: no defeat"; step_failed $LINENO; }
[[ $(grep -c "battle: Sol counters" "$OUT/battle_ko.log") -ge 2 ]] ||
    { echo "FAIL battle_ko: fewer than 2 counters"; grep "counter" "$OUT/battle_ko.log"; step_failed $LINENO; }
:
}

# 5a-over. Game over and its return (Milestone 113): "Party vanquished.", a key, EndBattle's ModeChange(1): the title, at once.
{ for f in $(seq 700 40 1500); do echo "$f press confirm"; done; echo '1800 quit'; } >"$OUT/battle_over.txt"
block battle_over
t_battle_over() {
run battle_over 0 --scene field --battle 5 --hp 0:1 --replay "$OUT/battle_over.txt"
for want in "battle: defeat -> game over" "battle: top: Party vanquished." "field: game over -> title" "scene: Field -> Title" "title: logo effect 75: made"; do
    grep -qF "$want" "$OUT/battle_over.log" || { echo "FAIL battle_over: missing '$want'"; step_failed $LINENO; }
done
:
}

# 5a-android. --android-art keeps Android's encounter look (zoom surging in
#            twice with the hero, the ring of light, white) and its battle
#            opening (the party already in place: no walk-in).
printf '%s\n' '24 screenshot build/test/encounter_android.png' '60 screenshot build/test/battle_android.png' '90 quit' \
    >"$OUT/encounter_android.txt"
block encounter_android
t_encounter_android() {
run encounter_android 0 --android-art --scene field --battle 1 --replay "$OUT/encounter_android.txt"
grep -qF "field: encounter effect 0" "$OUT/encounter_android.log" ||
    { echo "FAIL encounter_android: no encounter effect"; step_failed $LINENO; }
:
}

# 5a-transition. The battle transition (T1, Milestone 123): New = the original's, with the i-mode art on too: every kind, in the tilted view and
#     on a flat map, wide and tall, frame by frame against DrawEncountEffect's formulas and the same run with --android-art; Classic by
#     config.ini; an old config.ini without the line gives New; both choices give the same battle, tick by tick.
echo '110 quit' >"$OUT/transition.txt"
echo '400 quit' >"$OUT/transition_long.txt"
block transition
t_transition() {
local k size at c t="$OUT/transition"
rm -rf "$t"; mkdir -p "$t/old" "$t/classic"
printf 'battle_speed = 3\n' >"$t/old/config.ini"
printf 'battle_transition = classic\n' >"$t/classic/config.ini"
for c in 0:640x384: 1:1720x720: 2:640x480: 3:1280x720: 2:1720x720:701 3:640x384:701 0:640x480:701; do
    IFS=: read -r k size at <<<"$c"
    at=${at:+--map $at --no-encounters}
    local n="$t/${c//:/_}"
    FFD_ENCOUNT_KIND=$k FFD_ENCOUNT_LOG="$n.txt" FFD_SAVE_DIR="$PWD/$t/old" run "transition_${c//:/_}" 0 --mute --size $size --scene field $at --battle 1 --replay "$OUT/transition.txt"
    FFD_ENCOUNT_KIND=$k FFD_ENCOUNT_LOG="${n}a.txt" run "transition_${c//:/_}_android" 0 --android-art --mute --size $size --scene field $at --battle 1 --replay "$OUT/transition.txt"
    env -u LD_PRELOAD python3 tools/parity/check_encount.py "$n.txt" "${n}a.txt" || { echo "FAIL transition $c"; step_failed $LINENO; }
done
FFD_ENCOUNT_CANARY=1 FFD_ENCOUNT_KIND=2 FFD_ENCOUNT_LOG="$t/canary.txt" run transition_canary 0 --mute --size 640x384 --scene field --battle 1 --replay "$OUT/transition.txt"
env -u LD_PRELOAD python3 tools/parity/check_encount.py "$t/canary.txt" >/dev/null && { echo "FAIL transition canary (New drawn with the Classic zoom) not caught"; step_failed $LINENO; }
for c in old classic; do
    # (M201, T140: a kind -- with no 0x74 line the length is 0 and, as in the original, no effect is drawn: nothing to log)
    FFD_ENCOUNT_KIND=1 FFD_ENCOUNT_LOG="$t/$c.txt" FFD_FIELD_TRACE="$t/$c.ft" FFD_BTL_TRACE="$t/$c.btl" FFD_SAVE_DIR="$PWD/$t/$c" run transition_$c 0 --mute --size 640x384 --scene field --battle 1 --replay "$OUT/transition_long.txt"
done
grep -q "^classic" "$t/classic.txt" && ! grep -q "^new" "$t/classic.txt" || { echo "FAIL transition: classic in config.ini not used"; step_failed $LINENO; }
cmp "$t/old.ft" "$t/classic.ft" && cmp "$t/old.btl" "$t/classic.btl" && [[ $(wc -l <"$t/old.btl") -gt 300 ]] &&
    echo "ok   transition: New and Classic give the same battle ($(wc -l <"$t/old.btl") trace lines)" || { echo "FAIL transition: the two choices differ in the game's state"; step_failed $LINENO; }
:
}

# 5a-magic. Spells: Aigis (member 1) starts with Red Magic Lv. 1 and Cure /
#          Libra / Poisona / Fire / Blizzard / Thunder (chara_set.dat
#          section 1). In Wait mode the cycle Red Magic -> Fire -> first
#          enemy casts Fire (5 MP, INT-scaled damage); the win plays the
#          victory fanfare (BGM 37) and shows the Gil / EXP results
#          (two Leaf Bunnies: 8 gil, 16 EXP).
# Milestone 110: a battle whose monsters' scripts play effects (scenario 7's formation 12: op SET_EFFECT; suite_ticks
# compares it with the original step by step), and the looks the statuses change: a monster and Sol turned into frogs by
# the live SetEnemyTransformStatus / SetPlayerTransform (FFD_BTL_LOOKS gives the status).
mkdir -p "$OUT/sfx_save" && printf 'battle_wait = 0\nbattle_speed = 1\n' >"$OUT/sfx_save/config.ini"
block battle_sfx
t_battle_sfx() {
{ for f in $(seq 300 12 1700); do printf '%s press confirm\n' "$f"; done; echo '1800 quit'; } >"$OUT/battle_sfx.txt"
FFD_BTL_TRACE="$OUT/battle_sfx.btl" FFD_SAVE_DIR="$PWD/$OUT/sfx_save" run battle_sfx 0 --scene field --chapter 7 --battle 12 \
    --party 0,6,1,7,2 --mute --replay "$OUT/battle_sfx.txt"
grep -qF "battle: script effect 4/185" "$OUT/battle_sfx.log" || { echo "FAIL battle_sfx: no script effect"; step_failed $LINENO; }
grep -qP "battle: [1-9]\d* effect layers in a colour variant" "$OUT/battle_sfx.log" ||
    { echo "FAIL battle_sfx: no effect in a colour variant"; step_failed $LINENO; }
:
}
# Milestone 128 (PHASE2.md P8): "<name> leveled up!" and "<name>'s job level up!" in drawn battles: every member of the roster in each
# of the five places, five level-ups one after the other, default and typed names (tools/parity/levelup.py; FAST: every member once).
# The canary (the system messages as stored) must show the tags: the order check and the drawn-text check of `run` both see it.
LEVELUPS=21; [[ $FAST -eq 1 ]] && LEVELUPS=5
env -u LD_PRELOAD PYTHONPATH=tools/parity python3 tools/parity/levelup.py plan $LEVELUPS >"$OUT/levelup.plan"
env -u LD_PRELOAD PYTHONPATH=tools/parity python3 tools/parity/levelup.py plan 1 >"$OUT/levelup_canary.plan"
LEVELUP_NAMES=$(env -u LD_PRELOAD PYTHONPATH=tools/parity python3 tools/parity/levelup.py names)
block levelup
t_levelup() {
FFD_SWEEP_DRAW=1 FFD_TEXT_LOG=1 FFD_BTL_SWEEP="$OUT/levelup.plan" run levelup 0 --scene field --battle 1 --mute $LEVELUP_NAMES --auto-quit 2
env -u LD_PRELOAD PYTHONPATH=tools/parity python3 tools/parity/levelup.py check orig/android/assets/main.obb "$OUT/levelup.log" $LEVELUPS ||
    step_failed $LINENO
:
}
block levelup_canary
t_levelup_canary() {
FFD_TEXT_CANARY=1 FFD_SWEEP_DRAW=1 FFD_TEXT_LOG=1 FFD_BTL_SWEEP="$OUT/levelup_canary.plan" ffd --scene field --battle 1 --mute \
    $LEVELUP_NAMES --auto-quit 2 >"$OUT/levelup_canary.log" 2>&1
if env -u LD_PRELOAD PYTHONPATH=tools/parity python3 tools/parity/levelup.py check orig/android/assets/main.obb "$OUT/levelup_canary.log" 1 >/dev/null ||
    ! grep -qF "text check: a tag is drawn: <cha<blv0>> leveled up!" "$OUT/levelup_canary.log"; then
    echo "FAIL levelup: the raw text was not caught"; step_failed $LINENO
else
    echo "canary: $(grep -m 1 "^text check" "$OUT/levelup_canary.log")"
fi
:
}
# The same texts and every other string with a tag, in the six languages, through the live hosts (game/text_probe.cpp; suite_texts).
sed 's/ 4000 / 10 /' "$OUT/levelup_canary.plan" >"$OUT/text_probe.plan"
block text_probe
t_text_probe() {
local l
for l in 0 1 2 3 4 5; do
    FFD_LANGUAGE=$l FFD_TEXT_PROBE="$OUT/text_probe_$l" FFD_BTL_SWEEP="$OUT/text_probe.plan" \
        run text_probe_$l 0 --scene field --battle 1 --mute --auto-quit 2
done
:
}
block battle_bgefc
t_battle_bgefc() {
# Milestone 112 (the silent-default search's replays; suite_ticks compares all three with the original step by step): the last
# boss's script starts a background effect (scenario 12, formation 13), Aigis throws a sword (--ability: Throw, 82), Aigis
# changes the battlefield's element (Boost Element, 85: Enfire).
{ for f in $(seq 300 12 1000); do echo "$f press confirm"; done; echo '700 screenshot build/test/battle_bgefc.png'; echo '1001 quit'; } >"$OUT/battle_bgefc.txt"
FFD_BTL_TRACE="$OUT/battle_bgefc.btl" FFD_SAVE_DIR="$PWD/$OUT/sfx_save" run battle_bgefc 0 --scene field --chapter 12 --battle 13 \
    --party 0,6,1,7,2 --mute --replay "$OUT/battle_bgefc.txt"
grep -qF "battle: script background effect 0: 4/232" "$OUT/battle_bgefc.log" &&
    grep -qF "battle: background effect on the screen" "$OUT/battle_bgefc.log" ||
    { echo "FAIL battle_bgefc: no background effect"; step_failed $LINENO; }
:
}
mkdir -p "$OUT/throw_save" && printf 'battle_wait = 1\nbattle_speed = 1\n' >"$OUT/throw_save/config.ini"
throw_keys() { printf '%s\n' '446 press down' '456 press down' '466 press confirm' '500 press confirm' '540 press confirm' \
    "$1 screenshot build/test/$2.png" '900 quit'; }
block battle_throw
t_battle_throw() {
throw_keys 606 battle_throw >"$OUT/battle_throw.txt"
FFD_BTL_TRACE="$OUT/battle_throw.btl" FFD_SAVE_DIR="$PWD/$OUT/throw_save" run battle_throw 0 --scene field --battle 5 --party 1 \
    --ability 1:1:82 --item 20:3 --mute --replay "$OUT/battle_throw.txt"
grep -qF "battle: top: Throw" "$OUT/battle_throw.log" && grep -qP "battle: Aigis -> Leaf Bunny: \d+" "$OUT/battle_throw.log" ||
    { echo "FAIL battle_throw: nothing thrown"; step_failed $LINENO; }
:
}
block battle_element
t_battle_element() {
throw_keys 620 battle_element >"$OUT/battle_element.txt"
FFD_BTL_TRACE="$OUT/battle_element.btl" FFD_SAVE_DIR="$PWD/$OUT/throw_save" run battle_element 0 --scene field --battle 5 --party 1 \
    --ability 1:1:85 --magic 243 --mute --replay "$OUT/battle_element.txt"
grep -qF "battle: the field takes elements 01 (rate 125, time 4800)" "$OUT/battle_element.log" ||
    { echo "FAIL battle_element: the field keeps its element"; step_failed $LINENO; }
:
}
block battle_looks
t_battle_looks() {
printf '560 screenshot %s\n570 quit\n' build/test/battle_frog.png >"$OUT/battle_looks.txt"
FFD_BTL_LOOKS=5:20:250 run battle_looks 0 --scene field --battle 5 --mute --replay "$OUT/battle_looks.txt"
grep -qF "battle: actor 5 changes its looks (statuses 00000020)" "$OUT/battle_looks.log" || { echo "FAIL battle_looks"; step_failed $LINENO; }
:
}
block battle_magic
t_battle_magic() {
mkdir -p "$OUT/magic_save" && printf 'battle_wait = 1\nbattle_speed = 6\n' >"$OUT/magic_save/config.ini"
# (Milestone 56: the inputs start at 120: InitBtl's opening gauges, in the original's Rand order.)
# (Milestone 57: the live menu. Red Magic -> the spell page -> a confirm on the (gated) spell, then
# Cancel back to the commands, Up to Attack, Attack -> the first enemy.)
# (Milestone 63: the Leaf Bunnies run their real script -- "Carrot" first -- so the cycle starts at 160.)
# (Milestone 65: SetBtlPlayerModel runs for real and sets the party's +0x628 as the original does; the
# attack takes a different time, so the cycle starts at 216 and the menu / win shots move to 380 / 388 / 420 / 800.)
# (Milestone 67: MEMBER_STATUS +0x30 = the member's own index (GameClass::init @ 0x3d68a8), so IsUseMagic
# gates Aigis's spells on her own +0x2b4: all six are usable and the replay casts for real. The command
# window opens at 376: Red Magic -> the spell page (3 x 2 grid) -> Down to Fire -> the first Leaf Bunny;
# then Attack cycles finish the second one.)
# (Milestone 144, T22: the spell page is shown in the bar, 2 columns at this size: Fire = Down, Right; target_fire / target_friends likewise.
#  Milestone 195, T133: ONE column -- Fire = Down x 3, the same entry; target_fire / t95_fire: Up x 3 -- the list wraps to its last entry
#  first, so check_row's "every long list's last entry reached" holds -- the same Fire.)
# (Milestone 91: MtxObjManager::IsObjMoving runs live, so IsBtlWait waits for the walk-in: the window opens 60 frames
# later and every key below moved by 60. Milestone 107: ModeBattlePause's own ticks come first, 3 ticks: 6 frames more.)
{ printf '442 press down\n450 press confirm\n458 press down\n462 press down\n466 press down\n470 press confirm\n476 press confirm\n'  # (M195: one column, Fire = Down x 3)
  for f in $(seq 522 40 2000); do printf '%s press confirm\n%s press confirm\n%s press confirm\n' "$f" "$((f+10))" "$((f+20))"; done
  printf '324 screenshot build/test/battle_magic.png\n950 screenshot build/test/battle_result.png\n2450 quit\n'
  # (Milestone 58: the frames drawn by the verified BattleSceneDraw / BattleDraw / BattleMenuDraw: the
  # command list, the spell page, the target choice, the win window.)
  printf '446 screenshot build/test/battle_cmd.png\n454 screenshot build/test/battle_spell.png\n'
  printf '471 screenshot build/test/battle_target.png\n860 screenshot build/test/battle_win.png\n'
  printf '538 screenshot build/test/battle_fire_cast.png\n614 screenshot build/test/battle_fire_hit.png\n'; } >"$OUT/battle_magic.txt"
FFD_BTL_TRACE="$OUT/battle_magic.btl" FFD_SAVE_DIR="$PWD/$OUT/magic_save" run battle_magic 0 --scene field --battle 5 --party 1 --magic 1,2,3,25,26,27 \
    --replay "$OUT/battle_magic.txt"
grep -qF "battle: magic list 1 2 3 25 26 27" "$OUT/battle_magic.log" || { echo "FAIL battle_magic: the spell page's list"; step_failed $LINENO; }
# CheckBattleMenuSkill gates each spell with GameClass::IsUseMagic @ 0x3eaa0c on roster[+0x30 = 1] +0x2b4:
# Red Magic Lv. 1 covers all six.
grep -qF "battle: magic list 1 2 3 25 26 27 (6 of 6 usable)" "$OUT/battle_magic.log" ||
    { echo "FAIL battle_magic: IsUseMagic gate"; grep "magic list" "$OUT/battle_magic.log" || true; step_failed $LINENO; }
for want in "audio: bgm 37 (snd0_37.dat" "battle: Aigis casts Fire (5 MP)" "battle: top: Fire" \
            "battle: victory, 16 EXP (16 each), 8 gil, 0 JP" "battle: commands of Aigis: [1 Attack] [8 Red Magic] [2 Item] [3 Defend] [4 Change]" \
            "battle: end (victory)"; do
    grep -qF "$want" "$OUT/battle_magic.log" || { echo "FAIL battle_magic: missing '$want'"; step_failed $LINENO; }
done
:
}

# 5a-row. Rows: Diana (member 6) joins in the back row; in battle she stands
#         further right and deals / takes half physical damage.
{ for f in $(seq 60 20 1800); do echo "$f press confirm"; done; printf '70 screenshot build/test/battle_row.png\n1800 quit\n'; } >"$OUT/battle_row.txt"
block battle_row
t_battle_row() {
FFD_BTL_TRACE="$OUT/battle_row.btl" run battle_row 0 --scene field --battle 1 --party 0,6 --row 6:1 --replay "$OUT/battle_row.txt"
:
}
# 5a-cure (Milestone 96, playtest B1): Diana (back row) casts Cure on a hurt Sol. Traced for suite_ticks: every step's
# logic and presentation state (sprite objects, animators, effects, messages) and the target choice's draw calls
# (SelectTargetDraw: the target widget, each cursor's position / mirror / alpha, the +0x7c60 store) equal the
# original's. Screenshots: the target pick and the cast.
{ printf '436 press down\n444 press confirm\n452 press confirm\n458 screenshot build/test/battle_cure_target.png\n466 press confirm\n'
  printf '490 screenshot build/test/battle_cure_cast.png\n'
  # (Milestone 97: the Cure effect on Diana (the cast) and on Sol (the target).)
  printf '740 screenshot build/test/battle_cure_effect.png\n824 screenshot build/test/battle_cure_on_sol.png\n'
  for f in $(seq 520 20 1900); do echo "$f press confirm"; done; echo "1900 quit"; } >"$OUT/battle_cure.txt"
block battle_cure
t_battle_cure() {
FFD_BTL_TRACE="$OUT/battle_cure.btl" run battle_cure 0 --scene field --battle 1 --party 0,6 --row 6:1 --magic 1,2,3 --hp 0:20 \
    --replay "$OUT/battle_cure.txt"
for want in "battle: Diana casts Cure (4 MP)" "battle: Sol LV 3 EXP 107 HP 71/71" "battle: end (victory)"; do
    grep -qF "$want" "$OUT/battle_cure.log" || { echo "FAIL battle_cure: missing '$want'"; step_failed $LINENO; }
done
# The monsters are drawn from their animators (SetBtlEnemyParam's CopyAnimeData, MtxObjCtrl::Draw's one-image form).
grep -qP "battle: draw-check [1-9][0-9]* monster frames" "$OUT/battle_cure.log" ||
    { echo "FAIL battle_cure: no monster drawn from its animator"; step_failed $LINENO; }
:
}

# T36 (Milestone 157, PHASE2.md section 2): THE PARTY STANDS ON THE RIGHT (presentation only, game/party_right.h). The twice-run proof:
# each battle below runs twice at 1280 x 800, FFD_T36=0 (the original places) and the shift on, same seed and inputs; tools/check_party_right.py:
# the battle traces and outcome equal, the draws the same at the same anchors, the members' draws (sprite, effects, numbers, marks, hand,
# marker) shifted by the whole offset, the enemies' and the backdrop's not, a back attack unshifted, nothing clipped. Canaries: a member's
# effect drawn unshifted (the damage numbers among them) and an enemy drawn shifted -> must fail. Screenshots: the guide's formation
# (117, two members in the back row) at 640 x 384, 1280 x 800 and 1920 x 1080.
t36_keys() { { for f in $(seq "$1" 20 "$2"); do echo "$f press confirm"; done; echo "$2 quit"; } }
{ t36_keys 60 1800; } >"$OUT/t36_attack.txt"
{ t36_keys 60 2400; echo '200 screenshot build/test/t36_guide_1280x800.png'; echo '700 screenshot build/test/t36_guide_act.png'; } |
    env -u LD_PRELOAD sort -s -n -k1,1 >"$OUT/t36_guide.txt"
{ printf '436 press down\n444 press confirm\n452 press confirm\n466 press confirm\n740 screenshot build/test/t36_cure_effect.png\n'; t36_keys 520 1900; } |
    env -u LD_PRELOAD sort -s -n -k1,1 >"$OUT/t36_cure.txt"
{ printf '442 press down\n450 press confirm\n458 press down\n462 press down\n466 press down\n470 press confirm\n476 press confirm\n'  # (M195: one column, Fire = Down x 3)
  for f in $(seq 522 40 2000); do printf '%s press confirm\n%s press confirm\n%s press confirm\n' "$f" "$((f+10))" "$((f+20))"; done
  printf '614 screenshot build/test/t36_fire_hit.png\n2450 quit\n'; } | env -u LD_PRELOAD sort -s -n -k1,1 >"$OUT/t36_magic.txt"
{ t36_keys 60 2700; echo '446 screenshot build/test/t36_back_attack.png'; } | env -u LD_PRELOAD sort -s -n -k1,1 >"$OUT/t36_back.txt"
printf '%s\n' '446 press down' '456 press down' '466 press confirm' '500 press confirm' '540 press confirm' '606 screenshot build/test/t36_throw.png' \
    '900 quit' >"$OUT/t36_throw.txt"
printf '%s\n' '1400 screenshot build/test/t36_ko.png' '4500 quit' >"$OUT/t36_ko.txt"
printf '%s\n' '30 press right 400' '440 press down 400' '850 press left 400' '1330 press right' '1340 press down' '1350 press down' \
    '1360 key confirm down' '1400 screenshot build/test/t36_escape.png' '1900 key confirm up' '2000 quit' >"$OUT/t36_escape.txt"
{ printf '420 press right\n426 press down\n436 press confirm\n470 screenshot build/test/t36_row_walk.png\n'; t36_keys 500 1800; } |
    env -u LD_PRELOAD sort -s -n -k1,1 >"$OUT/t36_row.txt"
{ for f in $(seq 616 60 1416); do echo "$f press down"; echo "$((f+10)) press confirm"; echo "$((f+20)) press confirm"
  echo "$((f+30)) press confirm"; done; echo "1466 quit"; } >"$OUT/t36_item.txt"
t36_pair() {  # t36_pair <case> <env...> -- <args...>: the case run with the shift off (_0) and on (_1)
    local c=$1 t e=(); shift
    while [[ $1 != -- ]]; do e+=("$1"); shift; done; shift
    mkdir -p "$OUT/t36_save_$c"
    printf 'battle_wait = 1\nbattle_speed = 6\n' >"$OUT/t36_save_$c/config.ini"
    for t in 0 1; do
        ( [[ ${#e[@]} -eq 0 ]] || export "${e[@]}"
        FFD_T36=$t FFD_T36_CHECK=1 FFD_T36_LOG="$OUT/t36_${c}_$t.t36" FFD_BTL_TRACE="$OUT/t36_${c}_$t.btl" \
            FFD_SAVE_DIR="$PWD/$OUT/t36_save_$c" run "t36_${c}_$t" 0 --size 1280x800 --mute "$@" --replay "$OUT/t36_$c.txt" )
    done
}
block t36_a
t_t36_a() {
t36_pair attack -- --scene field --battle 1 --party 0,6 --row 6:1
t36_pair guide -- --scene field --battle 117 --party 0,6,7,1,2 --row 6:1 --row 7:1
local sz
for sz in 640x384 1920x1080; do
    printf '%s\n' "200 screenshot build/test/t36_guide_$sz.png" '210 quit' >"$OUT/t36_shot_$sz.txt"
    run "t36_shot_$sz" 0 --size "$sz" --mute --scene field --battle 117 --party 0,6,7,1,2 --row 6:1 --row 7:1 --replay "$OUT/t36_shot_$sz.txt"
done
python3 tools/check_party_right.py "$OUT" attack guide >"$OUT/t36_a.check" || { cat "$OUT/t36_a.check"; echo "FAIL t36_a"; step_failed $LINENO; }
cat "$OUT/t36_a.check"
# the canaries: a member's effects unshifted, an enemy shifted (the in-game check counts them too)
local cn
for cn in efc enemy; do
    cp "$OUT/t36_attack_0.btl" "$OUT/t36_canary_${cn}_0.btl"; cp "$OUT/t36_attack_0.log" "$OUT/t36_canary_${cn}_0.log"; cp "$OUT/t36_attack_0.t36" "$OUT/t36_canary_${cn}_0.t36"
    FFD_T36_CANARY=$cn FFD_T36_LOG="$OUT/t36_canary_${cn}_1.t36" FFD_BTL_TRACE="$OUT/t36_canary_${cn}_1.btl" FFD_SAVE_DIR="$PWD/$OUT/t36_save_attack" \
        run "t36_canary_${cn}_1" 0 --size 1280x800 --mute --scene field --battle 1 --party 0,6 --row 6:1 --replay "$OUT/t36_attack.txt"
    python3 tools/check_party_right.py --expect-fail "$OUT" "canary_$cn" >"$OUT/t36_canary_$cn.check" || { cat "$OUT/t36_canary_$cn.check"; step_failed $LINENO; }
    grep -qP "battle: t36 party shift \S+: \d+ member draws, \d+ enemy draws, [1-9]\d* mismatches" "$OUT/t36_canary_${cn}_1.log" ||
        { echo "FAIL t36 canary $cn: the in-game check did not count it"; step_failed $LINENO; }
done
:
}
# (Milestone 165, T59: t36_b / t36_c split into one block per case -- its two runs, shift off and on --; the check blocks t36_b / t36_c
# name them and run check_party_right.py over their cases as before)
block t36_cure
t_t36_cure() { t36_pair cure -- --scene field --battle 1 --party 0,6 --row 6:1 --magic 1,2,3 --hp 0:20; :; }
block t36_magic
t_t36_magic() { t36_pair magic -- --scene field --battle 5 --party 1 --magic 1,2,3,25,26,27; :; }
block t36_back
t_t36_back() { t36_pair back FFD_SURPRISE=4 -- --scene field --battle 1; :; }
block t36_throw
t_t36_throw() { t36_pair throw -- --scene field --battle 5 --party 1 --ability 1:1:82 --item 20:3; :; }
block t36_b t36_cure t36_magic t36_back t36_throw
t_t36_b() {
python3 tools/check_party_right.py "$OUT" cure magic back throw >"$OUT/t36_b.check" || { cat "$OUT/t36_b.check"; echo "FAIL t36_b"; step_failed $LINENO; }
cat "$OUT/t36_b.check"
:
}
{ for f in $(seq 60 40 4000); do echo "$f press confirm"; done; echo "4000 quit"; } >"$OUT/t36_story.txt"  # (Gawain walks up to Shango: a member in the band)
block t36_ko
t_t36_ko() { t36_pair ko -- --scene field --battle 5; :; }
block t36_escape
t_t36_escape() { t36_pair escape -- --scene field; :; }
block t36_row
t_t36_row() { t36_pair row -- --scene field --battle 1 --party 0,6 --row 6:1; :; }
block t36_item
t_t36_item() { t36_pair item -- --scene field --battle 1 --item 420:3; :; }
block t36_story
t_t36_story() { t36_pair story -- --imode-art --scene field --chapter 8 --map 1140 --start-event 17 --no-encounters; :; }
block t36_c t36_ko t36_escape t36_row t36_item t36_story
t_t36_c() {
python3 tools/check_party_right.py "$OUT" ko escape row item story >"$OUT/t36_c.check" || { cat "$OUT/t36_c.check"; echo "FAIL t36_c"; step_failed $LINENO; }
cat "$OUT/t36_c.check"
:
}
# T63 (Milestone 174, PHASE2.md section 2): THE HELD WEAPON AND EVERY EFFECT ON THE RIGHT SIDE. The held weapon's i-mode piece (kHands,
# placed from the attacker's matrix) now moves with its holder; a member-and-enemy effect's pieces sit on the enemy (its place) or on the
# member (the member's) and only what flies between them crosses (party_right.h Mixed). check_party_right.py compares the DRAWN pieces
# ("q" lines: each effect quad's corner) of the two runs with the shift each draw was given -- every t36_* case above gets it too.
# Cases (t36_pair, shift off / on, 1280 x 800 unless named): every held-weapon effect an item reaches (2:2..2:17, 2:20..2:23: two
# weapons a member, right and left hand; 2:18 / 2:19 no item reaches, scanned item by item), Jump (62), the F-Ability Magic Bomb, the
# attack at 640 x 384 and the 5-member battle in a 2560 x 800 view. Canaries (block t63_canary): FFD_T36_CANARY=hold (the M173 bug: the
# held piece unshifted) and =mixed (the old rule: a piece's share by its own x) must fail.
t63_w() {  # t63_w <case> <member>=<right>,<left> ...: the 4-member battle 117 with those weapons (record +0x4e / +0x50)
    local c=$1 a=() p v; shift
    for p in "$@"; do v=${p#*=}; a+=(--member-word "${p%%=*}:0x4e:${v%,*}" --member-word "${p%%=*}:0x50:${v#*,}"); done
    t36_pair "$c" -- --scene field --battle 117 --party 0,6,7,1 "${a[@]}"
}
{ for f in $(seq 60 20 2400); do echo "$f press confirm"; done; echo "2400 quit"; } >"$OUT/t36_t63base.txt"
for c in w1 w2 w3; do cp "$OUT/t36_t63base.txt" "$OUT/t36_$c.txt"; done
cp "$OUT/t36_t63base.txt" "$OUT/t36_wide.txt"
{ printf '%s\n' '446 press down' '456 press down' '466 press confirm' '500 press confirm' '540 press confirm' '560 screenshot build/test/t63_jump.png'
  for f in $(seq 600 20 1800); do echo "$f press confirm"; done; echo "1800 quit"; } >"$OUT/t36_jump.txt"
{ printf '440 press down\n446 press down\n452 press confirm\n466 press confirm\n480 press confirm\n'
  for f in $(seq 600 20 1800); do echo "$f press confirm"; done; echo "1800 quit"; } >"$OUT/t36_fab.txt"
{ for f in $(seq 60 20 1800); do echo "$f press confirm"; done; echo '286 screenshot build/test/t63_small_held.png'; echo "1800 quit"; } |
    env -u LD_PRELOAD sort -s -n -k1,1 >"$OUT/t36_small.txt"
block t63_w1
t_t63_w1() { t63_w w1 0=135,135 6=20,20 7=116,116 1=100,100; :; }
block t63_w2
t_t63_w2() { t63_w w2 0=155,155 6=175,175 7=190,190 1=209,209; :; }
block t63_w3
t_t63_w3() { t63_w w3 0=103,103 6=0,0 7=0,0 1=497,497; :; }
block t63_jump
t_t63_jump() { t36_pair jump -- --scene field --battle 5 --party 1 --ability 1:1:62; :; }
block t63_fab
t_t63_fab() { t36_pair fab -- --scene field --battle 1 --party 0,6 --row 6:1 --magic 1,25,156; :; }
block t63_small
t_t63_small() { t36_pair small -- --scene field --battle 1 --party 0,6 --row 6:1 --size 640x384; :; }
block t63_wide
t_t63_wide() { t36_pair wide -- --scene field --battle 117 --party 0,6,7,1,2 --row 6:1 --row 7:1 --size 2560x800; :; }
block t63 t63_w1 t63_w2 t63_w3 t63_jump t63_fab t63_small t63_wide
t_t63() {
python3 tools/check_party_right.py "$OUT" w1 w2 w3 jump fab small wide >"$OUT/t63.check" || { cat "$OUT/t63.check"; echo "FAIL t63"; step_failed $LINENO; }
cat "$OUT/t63.check"
local c want
for c in "w1:2, 3, 4, 5, 6, 7, 8, 9" "w2:10, 11, 12, 13, 14, 15, 16, 17" "w3:20, 21, 22, 23"; do
    want="effects [${c#*:}])"
    grep "^t36 ${c%%:*}:" "$OUT/t63.check" | grep -qF "$want" || { echo "FAIL t63 ${c%%:*}: held weapons not $want"; step_failed $LINENO; }
done
grep "^t36 jump:" "$OUT/t63.check" | grep -q "([1-9][0-9]* owned draws in the band" || { echo "FAIL t63 jump: no jump"; step_failed $LINENO; }
grep -q "battle: Diana casts Magic Bomb" "$OUT/t36_fab_1.log" || { echo "FAIL t63 fab: no F-Ability"; step_failed $LINENO; }
grep -q "^t36 wide: .*offset 448" "$OUT/t63.check" || { echo "FAIL t63 wide: not the wide view's offset"; step_failed $LINENO; }
:
}
# T64 (Milestone 174, PHASE2.md section 2): THE SEE-THROUGH HALF IN FORESTS / WATER. DrawCharaAt's mode 1 (VERIFIED) cuts the chara at the row 16
# units above its feet: below it half alpha, above it whole. The port's scissor adapter turned MtxGraphics3D::SetScissor's top-origin rows
# over a second time (the top half see-through); fixed. tools/check_t64.py on FFD_T64_LOG (every cut quad, its alpha and its pass's rows):
# the half-alpha part is the lower one, inside its rows, the line 16 units above the feet. Runs: the world-map walk into the forest
# (field test's first part) at the default size, 640 x 384, 1920 x 800, with Android's art, at 240 Hz (the frames between the ticks), and map
# 2900's townsman (an NPC in mode 1). Canary FFD_T64_CANARY=swap (the old double turn) must fail. Screenshot build/test/t64_forest.png.
printf '%s\n' '10 press right 80' '60 screenshot build/test/t64_forest.png' '100 press down 32' '160 press up 32' '220 press left 56' '300 quit' >"$OUT/t64_walk.txt"
printf '%s\n' '80 press right 640' '800 press down 256' '1280 press up 256' '1760 press left 448' '2400 quit' >"$OUT/t64_walk240.txt"
printf '%s\n' '45 quit' >"$OUT/t64_npc.txt"
block t64
t_t64() {
local c
FFD_T64_LOG="$OUT/t64_base.t64" run t64_base 0 --scene field --no-encounters --mute --size 1280x768 --replay "$OUT/t64_walk.txt"
FFD_T64_LOG="$OUT/t64_small.t64" run t64_small 0 --scene field --no-encounters --mute --size 640x384 --replay "$OUT/t64_walk.txt"
FFD_T64_LOG="$OUT/t64_wide.t64" run t64_wide 0 --scene field --no-encounters --mute --size 1920x800 --replay "$OUT/t64_walk.txt"
FFD_T64_LOG="$OUT/t64_android.t64" run t64_android 0 --scene field --no-encounters --mute --android-art --replay "$OUT/t64_walk.txt"
FFD_T64_LOG="$OUT/t64_240.t64" run t64_240 0 --scene field --no-encounters --mute --windowed --size 1280x720 --render-hz 240 --replay "$OUT/t64_walk240.txt"
FFD_T64_LOG="$OUT/t64_npc.t64" run t64_npc 0 --scene field --map 2900 --no-encounters --mute --replay "$OUT/t64_npc.txt"
FFD_T64_CANARY=swap FFD_T64_LOG="$OUT/t64_canary.t64" run t64_canary 0 --scene field --no-encounters --mute --replay "$OUT/t64_walk.txt"
for c in base:150 small:150 wide:150 android:150 240:400 npc:2; do
    python3 tools/check_t64.py --min-frames="${c#*:}" "$OUT/t64_${c%%:*}.t64" >"$OUT/t64_${c%%:*}.check" ||
        { cat "$OUT/t64_${c%%:*}.check"; echo "FAIL t64 ${c%%:*}"; step_failed $LINENO; }
    env -u LD_PRELOAD sed -n "1s/^/${c%%:*}: /p" "$OUT/t64_${c%%:*}.check"
done
python3 tools/check_t64.py --expect-fail "$OUT/t64_canary.t64" >"$OUT/t64_canary.check" || { cat "$OUT/t64_canary.check"; step_failed $LINENO; }
env -u LD_PRELOAD tail -n 1 "$OUT/t64_canary.check"
:
}
# T65 (Milestone 174, PHASE2.md section 2): A STANDING TOWNSMAN SHOWS I-MODE'S STANDING CELL. i-mode's townspeople sheets keep Android's
# column order (column 0 the stand, 1 and 2 the steps: tools/imode_art/t65_poses.py --sheets reads it from both games' pixels, row by row);
# TownspeopleCell took the middle column for the stand before (every standing NPC drew a step, sideways a stride). The field test's route
# through the first town with FFD_SPRITE_LOG: every townspeople cell drawn keeps its role (t65_poses.py --log), all three rows, standing and
# walking. Canary FFD_T65_CANARY=middle (the old mapping) must fail. Screenshot build/test/t65_town.png (the NPC left of the hero).
env -u LD_PRELOAD sed -n '/^cat >"\$OUT\/field.txt"/,/^SCRIPT/p' "$0" | env -u LD_PRELOAD sed '1d;$d' | env -u LD_PRELOAD grep -v ' screenshot ' >"$OUT/t65_walk_noshot.txt"
{ cat "$OUT/t65_walk_noshot.txt"; echo '850 screenshot build/test/t65_town.png'; } | env -u LD_PRELOAD sort -s -n -k1,1 >"$OUT/t65_walk.txt"
block t65
t_t65() {
env -u LD_PRELOAD PYTHONPATH="$PYLIB" python3 tools/imode_art/t65_poses.py --sheets >"$OUT/t65_sheets.check" || { env -u LD_PRELOAD tail -5 "$OUT/t65_sheets.check"; echo "FAIL t65 sheets"; step_failed $LINENO; }
env -u LD_PRELOAD tail -n 1 "$OUT/t65_sheets.check"
FFD_SPRITE_LOG="$OUT/t65.spr" run t65 0 --scene field --no-encounters --mute --size 1280x768 --replay "$OUT/t65_walk.txt"
FFD_T65_CANARY=middle FFD_SPRITE_LOG="$OUT/t65_canary.spr" run t65_canary 0 --scene field --no-encounters --mute --replay "$OUT/t65_walk_noshot.txt"
env -u LD_PRELOAD PYTHONPATH="$PYLIB" python3 tools/imode_art/t65_poses.py --log "$OUT/t65.spr" >"$OUT/t65.check" || { cat "$OUT/t65.check"; echo "FAIL t65"; step_failed $LINENO; }
env -u LD_PRELOAD head -1 "$OUT/t65.check"
env -u LD_PRELOAD PYTHONPATH="$PYLIB" python3 tools/imode_art/t65_poses.py --log "$OUT/t65_canary.spr" --expect-fail >"$OUT/t65_canary.check" ||
    { cat "$OUT/t65_canary.check"; step_failed $LINENO; }
env -u LD_PRELOAD tail -n 1 "$OUT/t65_canary.check"
:
}
# T80 (Milestone 177, PHASE2.md T80): walking in place after talking. The Coliseum guard (scenario 6, map 1615, event 3 at (20,13)) and the
# airship deck's members: the field trace says the ORIGINAL runs their action 6 = the step-in-place anime 9..12, whose frames are the walk's
# cells 1 0 2 0 in both games' anime tables -- kept (the original's). The run: the player at (18,13), one step right, talk to the guard
# (event 270) and read on; emu_fieldtick 0 mismatches over the whole run, tools/t80_check.py (the guard's action 6 / anime 9..12 every
# tick, drawn stepping; every standing chara drawn standing), t65_poses.py --log over every walking-sheet kind drawn (the heroes' 80 x 144
# too, M177). Canary FFD_T80_CANARY=hero (the 80-wide sheets' stand and first step swapped) -> t65_poses fails.
{ echo '40 press right 2'; echo '70 press confirm'; for t in $(seq 110 30 400); do echo "$t press confirm"; done; echo '450 screenshot build/test/t80_guard.png'; echo '520 quit'; } >"$OUT/t80.txt"
block t80
t_t80() {
local c
for c in "" hero; do
    FFD_T80_CANARY=$c FFD_FIELD_TRACE="$OUT/t80$c.ft" FFD_SPRITE_LOG="$OUT/t80$c.spr" FFD_SAVE_DIR="$PWD/$OUT/t80_save$c" \
        run "t80${c:+_canary}" 0 --scene field --chapter 6 --map 1615 --pos 18,13 --no-encounters --mute --size 1280x768 --replay "$OUT/t80.txt"
done
env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_fieldtick.py orig/android/lib/arm64-v8a/libjniproxy.so \
    orig/android/assets/main.obb "$OUT/t80.ft" >"$OUT/emu_fieldtick_t80.log" 2>&1
env -u LD_PRELOAD tail -n 1 "$OUT/emu_fieldtick_t80.log"
env -u LD_PRELOAD grep -q " 0 state mismatches, 0 count mismatches, 0 record mismatches" "$OUT/emu_fieldtick_t80.log" ||
    { echo "FAIL t80: the field trace differs from the original"; step_failed $LINENO; }
env -u LD_PRELOAD grep -q "^event: start 270 " "$OUT/t80.log" || { echo "FAIL t80: the guard's talk (event 270) never ran"; step_failed $LINENO; }
env -u LD_PRELOAD python3 tools/t80_check.py "$OUT/t80.ft" "$OUT/t80.spr" --rec 2 >"$OUT/t80.check" || { cat "$OUT/t80.check"; step_failed $LINENO; }
env -u LD_PRELOAD tail -n 1 "$OUT/t80.check"
env -u LD_PRELOAD PYTHONPATH="$PYLIB" python3 tools/imode_art/t65_poses.py --log "$OUT/t80.spr" >"$OUT/t80_poses.check" || { cat "$OUT/t80_poses.check"; echo "FAIL t80 poses"; step_failed $LINENO; }
env -u LD_PRELOAD head -1 "$OUT/t80_poses.check"
env -u LD_PRELOAD PYTHONPATH="$PYLIB" python3 tools/imode_art/t65_poses.py --log "$OUT/t80hero.spr" --expect-fail >"$OUT/t80_canary.check" ||
    { cat "$OUT/t80_canary.check"; step_failed $LINENO; }
env -u LD_PRELOAD tail -n 1 "$OUT/t80_canary.check"
:
}
# T118 (Milestone 203, PHASE2.md T118 (1)-(3), (5), (6)'s effect anchors): every chara on a sample of maps (tools/t118/sample.txt: one map
# per movement pattern per scenario, the deck 11:500, the orb's map 12:1698, M203's finds) in the start states tools/t118/appear.py
# makes from each chara event's appear slots, 300 ticks with FFD_ORIGINAL: emu_fieldtick 0 mismatches (the "camN" scroll records
# too), tools/t118/draw_check.py (place: every quad on the traced feet + the anime's part offsets, at 60 and 240 Hz; twice; hidden;
# look; pose) and tools/t118/report.py (the effect anchors' and billboards' draw-checks, art misses). Canaries FFD_T118_CANARY=off
# (one cell right) / stand (steppers in the stand column) / hidden (charas without both draw bits drawn): each must fail. The whole
# game (3,343 states) is tools/t118/sweep.py's sweep outside this script (summary 203). T135's gate (tools/t135/gate.py over
# tools/t135/fixes.txt: every caller of a fixed shared function covered) and its canary FFD_T135_CANARY=drop run here too.
block t118
t_t118() {
local d="$OUT/t118" c
mkdir -p "$d"
run "t118_dump" 0 --dump-events "$d/events.txt"
env -u LD_PRELOAD python3 tools/t118/appear.py "$d/events.txt" --plan "$d/plan.txt" 2>"$d/appear.log" || { cat "$d/appear.log"; step_failed $LINENO; }
env -u LD_PRELOAD tail -n 1 "$d/appear.log"
env -u LD_PRELOAD find "$d" -mindepth 1 -maxdepth 1 -type d -name 'out*' -exec rm -rf {} +
env -u LD_PRELOAD PYTHONPATH="$PYLIB" python3 tools/t118/sweep.py "$d/plan.txt" "$d/out" --sample tools/t118/sample.txt --jobs 4 --hz-every 5 \
    --events "$d/events.txt" --bin "$PWD/$BUILD/ffd" >"$d/sweep.log" 2>&1 || { tail -n 12 "$d/sweep.log"; echo "FAIL t118: the sample sweep"; step_failed $LINENO; }
env -u LD_PRELOAD head -n 1 "$d/sweep.log"
env -u LD_PRELOAD python3 tools/t118/report.py "$d/out" --fail-on-findings >"$d/report.txt" || { head -n 20 "$d/report.txt"; echo "FAIL t118: the report"; step_failed $LINENO; }
env -u LD_PRELOAD head -n 1 "$d/report.txt"
env -u LD_PRELOAD grep -q " 0 findings" "$d/report.txt" || { echo "FAIL t118: findings"; step_failed $LINENO; }
# (M206: "off" also on 9:450 (the looping layer's wrap), 7:100 (the scene cut's places) and 11:2642 (the table's MOVED parts): the rules
# M206 added accept no chara a cell off)
for c in "off 7 340 0" "stand 6 1615 0" "hidden 0 2010 0" "off 9 450 0" "off 7 100 0" "off 11 2642 2"; do
    set -- $c
    local n="$1_$2_$3"
    echo "$2 $3 $4" >"$d/canary_$n.txt"
    env -u LD_PRELOAD PYTHONPATH="$PYLIB" python3 tools/t118/sweep.py "$d/plan.txt" "$d/out_$n" --sample "$d/canary_$n.txt" --jobs 1 --hz-every 0 \
        --canary "$1" --events "$d/events.txt" --bin "$PWD/$BUILD/ffd" >"$d/canary_$n.log" 2>&1 ||
        { tail -n 4 "$d/canary_$n.log"; echo "FAIL t118: canary $n did not fail its rule"; step_failed $LINENO; }
    env -u LD_PRELOAD grep -h "canary" "$d/out_$n"/*.check | env -u LD_PRELOAD tail -n 1
done
env -u LD_PRELOAD python3 tools/t135/gate.py >"$d/t135.txt" || { cat "$d/t135.txt"; echo "FAIL t135: the fixes' table"; step_failed $LINENO; }
env -u LD_PRELOAD head -n 1 "$d/t135.txt"
FFD_T135_CANARY=drop env -u LD_PRELOAD python3 tools/t135/gate.py --expect-fail >"$d/t135_canary.txt" ||
    { cat "$d/t135_canary.txt"; echo "FAIL t135: the canary"; step_failed $LINENO; }
env -u LD_PRELOAD tail -n 1 "$d/t135_canary.txt"
:
}
# T81 (Milestone 177, PHASE2.md T81): the gil window over the inn's question (scenario 0, map 506, the keeper at (4,4): common event 264's
# EXTRA_OBJ + YES_NO). The verified DrawMoneyWindow's 168 px box held Android's font, not the pixel font's 8 digits, and the grown message
# window (M155) reached under it: the port's box is as wide as "99999999 Gil" (SetMoney's cap) + 6 i-mode px each side, on the message
# window's left edge, 2 i-mode px above it (game/field_scene.cpp WinGfx money_pos). tools/check_t81.py over 5, 44598684 and 99999999 gil;
# canary FFD_T81_CANARY=old (the verified rectangle as drawn before) -> fails. Screenshot build/test/t81_inn.png (99999999 gil).
printf '%s\n' '80 press up 2' '100 press confirm' '150 screenshot build/test/t81_inn.png' '160 quit' >"$OUT/t81_shot.txt"
env -u LD_PRELOAD grep -v screenshot "$OUT/t81_shot.txt" >"$OUT/t81.txt"
block t81
t_t81() {
local g r
for g in 5 44598684 99999999; do
    r="$OUT/t81.txt"; [[ $g != 99999999 ]] || r="$OUT/t81_shot.txt"
    FFD_T81_LOG=1 FFD_SAVE_DIR="$PWD/$OUT/t81_save_$g" run "t81_$g" 0 --scene field --map 506 --pos 4,6 --gil $g --no-encounters --mute --replay "$r"
done
FFD_T81_LOG=1 FFD_T81_CANARY=old FFD_SAVE_DIR="$PWD/$OUT/t81_save_canary" \
    run t81_canary 0 --scene field --map 506 --pos 4,6 --gil 44598684 --no-encounters --mute --replay "$OUT/t81.txt"
env -u LD_PRELOAD python3 tools/check_t81.py "$OUT/t81_5.log" "$OUT/t81_44598684.log" "$OUT/t81_99999999.log" --min 100 >"$OUT/t81.check" ||
    { cat "$OUT/t81.check"; echo "FAIL t81"; step_failed $LINENO; }
env -u LD_PRELOAD head -1 "$OUT/t81.check"
env -u LD_PRELOAD python3 tools/check_t81.py "$OUT/t81_canary.log" --expect-fail >"$OUT/t81_canary.check" || { cat "$OUT/t81_canary.check"; step_failed $LINENO; }
env -u LD_PRELOAD tail -n 1 "$OUT/t81_canary.check"
:
}
# T82 (Milestone 177, PHASE2.md T82): the event choice windows' rows at THE T26 STYLE's one pitch (12 i-mode px), even frame gaps, the
# window as tall as its rows, 2 i-mode px above the grown message window (game/field_scene.cpp DrawChoice). The script choices of
# scenario 0: the inn's YES_NO (map 506, 2 rows), the moogle's DIVERGE (map 902, 4 rows), the soldier's shop DIVERGE (map 2517, 5 rows).
# tools/check_t82.py (FFD_T82_LOG) + check_textroom on the runs; canary FFD_T82_CANARY=row (the second row 1 i-mode px lower) -> fails.
# Screenshot build/test/t82_five.png.
printf '%s\n' '80 press up 2' '100 press confirm' '130 press confirm' '160 press confirm' '190 press confirm' '230 quit' >"$OUT/t82.txt"
printf '%s\n' '80 press up 2' '100 press confirm' '340 press confirm' '380 screenshot build/test/t82_five.png' '390 quit' >"$OUT/t82_five.txt"
block t82
t_t82() {
local m
for m in 506:4,6:t82 902:26,15:t82 2517:4,6:t82_five; do
    FFD_T82_LOG=1 FFD_SAVE_DIR="$PWD/$OUT/t82_save_${m%%:*}" run "t82_${m%%:*}" 0 --scene field --map "${m%%:*}" --pos "$(cut -d: -f2 <<<"$m")" \
        --no-encounters --mute --size 1280x768 --replay "$OUT/${m##*:}.txt"
done
FFD_T82_LOG=1 FFD_T82_CANARY=row FFD_SAVE_DIR="$PWD/$OUT/t82_save_canary" run t82_canary 0 --scene field --map 902 --pos 26,15 --no-encounters --mute --replay "$OUT/t82.txt"
env -u LD_PRELOAD python3 tools/check_t82.py "$OUT/t82_506.log" "$OUT/t82_902.log" "$OUT/t82_2517.log" --min 30 >"$OUT/t82.check" ||
    { cat "$OUT/t82.check"; echo "FAIL t82"; step_failed $LINENO; }
env -u LD_PRELOAD head -1 "$OUT/t82.check"
env -u LD_PRELOAD grep -q "2 rows, 4 rows, 5 rows" "$OUT/t82.check" || { echo "FAIL t82: not every choice size seen"; step_failed $LINENO; }
env -u LD_PRELOAD python3 tools/imode_menu/check_textroom.py "$OUT/t82_506.log" "$OUT/t82_902.log" "$OUT/t82_2517.log" >"$OUT/t82_textroom.check" ||
    { env -u LD_PRELOAD tail -3 "$OUT/t82_textroom.check"; echo "FAIL t82 textroom"; step_failed $LINENO; }
env -u LD_PRELOAD python3 tools/check_t82.py "$OUT/t82_canary.log" --expect-fail >"$OUT/t82_canary.check" || { cat "$OUT/t82_canary.check"; step_failed $LINENO; }
env -u LD_PRELOAD tail -n 1 "$OUT/t82_canary.check"
:
}
# T66 (Milestone 175, PHASE2.md T66): the member pictures of the menu pages and the Load / Save / Resume pages in the CURRENT job's look
# (config.ini menu_looks = job, the default: game/job_looks.h), the same picture the verified battle draws; the file page's members five rows
# inside the window, LB / RB scroll (T66 (b)). The playtester's save (tools/fixtures/t66_playtest_save.bin: six members at LV 99 + two in
# reserve): Resume (the file page scrolled), the top page, Change, a battle; every hero x job 0..19 of a new game (two party groups, the jobs
# turned round). tools/check_t66.py (FFD_LOOK_LOG) and check_textroom.py ("outside"). Canaries: FFD_T66_CANARY=walk (the pages' walking
# looks) -> check_t66 fails; =rows (every member row, the sixth one below the window) -> check_textroom fails. The runs read config.ini's
# menu_job_looks (FFD_ORIGINAL empty: under it the original's pages). T73: Change kept -- Change, close, open: the walking looks stay and
# config.ini says menu_job_looks = 0; canary FFD_T73_CANARY=reset (on again at the opening) -> fails.
block t66
t_t66() {
local c
printf '%s\n' '420 press start' '470 screenshot build/test/t66_resume_list.png' '480 press confirm' '500 press r' '506 press r' '512 press r' \
    '520 screenshot build/test/t66_resume_page.png' '530 press left' '560 press confirm' '820 press confirm' '1020 press menu' \
    '1080 screenshot build/test/t66_top_page.png' '1100 press select' '1160 screenshot build/test/t66_top_change.png' '1180 press select' \
    '1220 press cancel' '1700 screenshot build/test/t66_battle.png' '1750 quit' >"$OUT/t66_save.txt"
for c in "" walk rows; do
    mkdir -p "$OUT/t66_save${c:+_$c}"; cp tools/fixtures/t66_playtest_save.bin "$OUT/t66_save${c:+_$c}/save.bin"
    if [[ -z $c ]]; then cp "$OUT/t66_save.txt" "$OUT/t66_route.txt"; else env -u LD_PRELOAD grep -v screenshot "$OUT/t66_save.txt" >"$OUT/t66_route_$c.txt"; fi
    FFD_ORIGINAL= FFD_T66_CANARY=$c FFD_TEXTROOM_LOG=1 FFD_LOOK_LOG="$OUT/t66${c:+_canary_$c}.looks" FFD_BATTLE_AT=700 FFD_SAVE_DIR="$PWD/$OUT/t66_save${c:+_$c}/" \
        run "t66${c:+_canary_$c}" 0 --scene game --battle 100 --mute --size 1280x768 --replay "$OUT/t66_route${c:+_$c}.txt"
done
env -u LD_PRELOAD python3 tools/check_t66.py "$OUT/t66.looks" --min 10 >"$OUT/t66.check" || { cat "$OUT/t66.check"; echo "FAIL t66 save"; step_failed $LINENO; }
env -u LD_PRELOAD tail -n 1 "$OUT/t66.check"
env -u LD_PRELOAD python3 tools/check_t66.py "$OUT/t66_canary_walk.looks" --expect-fail >"$OUT/t66_walk.check" || { cat "$OUT/t66_walk.check"; echo "FAIL t66 canary walk passed"; step_failed $LINENO; }
echo "ok   t66 canary walk found: $(env -u LD_PRELOAD grep -c '^FAIL' "$OUT/t66_walk.check") lines"
env -u LD_PRELOAD python3 tools/imode_menu/check_textroom.py "$OUT/t66.log" >"$OUT/t66_textroom.check" || { env -u LD_PRELOAD tail -5 "$OUT/t66_textroom.check"; echo "FAIL t66 textroom"; step_failed $LINENO; }
if env -u LD_PRELOAD python3 tools/imode_menu/check_textroom.py "$OUT/t66_canary_rows.log" >"$OUT/t66_rows.check" 2>&1 ||
   ! env -u LD_PRELOAD grep -q "^FAIL textroom: save outside" "$OUT/t66_rows.check"; then
    echo "FAIL t66 canary rows passed"; step_failed $LINENO
else echo "ok   t66 canary rows found: $(env -u LD_PRELOAD grep -c '^FAIL' "$OUT/t66_rows.check") lines"; fi
:
}
# (T134 (d), Milestone 196: t66's 40 job runs in two blocks of 20, t73 a block of its own; the same runs and checks)
t66_jobs() {  # t66_jobs <first> <last> <shard>: the job looks of rows first..last, checked
local r g i j a
printf '%s\n' '40 press menu' '100 press cancel' '270 quit' >"$OUT/t66_job_$3.txt"
for r in $(seq "$1" "$2"); do
    for g in a b; do
        a=(); if [[ $g == a ]]; then j="0 1 2 3 4"; else j="5 6 7"; fi
        for i in $j; do a+=(--job "$i:$(((r + i) % 20)):1"); done
        FFD_ORIGINAL= FFD_LOOK_LOG="$OUT/t66_job_${r}_$g.looks" FFD_BATTLE_AT=80 FFD_SAVE_DIR="$PWD/$OUT/t66_job_save_$3" \
            run "t66_job_${r}_$g" 0 --scene field --battle 1 --party "${j// /,}" "${a[@]}" --mute --replay "$OUT/t66_job_$3.txt"
    done
done
env -u LD_PRELOAD python3 tools/check_t66.py $(for r in $(seq "$1" "$2"); do echo "$OUT/t66_job_${r}_a.looks" "$OUT/t66_job_${r}_b.looks"; done) >"$OUT/t66_jobs_$3.check" || { env -u LD_PRELOAD tail -8 "$OUT/t66_jobs_$3.check"; echo "FAIL t66 jobs $3"; step_failed $LINENO; }
env -u LD_PRELOAD tail -n 1 "$OUT/t66_jobs_$3.check"
}
block t66_j0
t_t66_j0() { t66_jobs 0 9 0; :; }
block t66_j1
t_t66_j1() { t66_jobs 10 19 1; :; }
block t73
t_t73() {
local c
printf '%s\n' '40 press menu' '100 press select' '130 press cancel' '180 press menu' '240 press cancel' '300 quit' >"$OUT/t73.txt"
for c in "" reset; do
    mkdir -p "$OUT/t73_save$c"; rm -f "$OUT/t73_save$c/config.ini"
    FFD_ORIGINAL= FFD_T73_CANARY=$c FFD_LOOK_LOG="$OUT/t73$c.looks" FFD_SAVE_DIR="$PWD/$OUT/t73_save$c" \
        run "t73${c:+_canary}" 0 --scene field --party 0 --jobs 7 --job 0:7:1 --mute --replay "$OUT/t73.txt"
done
t73_check() {  # (the menu's last picture of Sol: the walking look 13 after Change + reopening; Change on the opening's job look 38 first)
    env -u LD_PRELOAD awk '$1 == "look" && $2 == "menu" && $3 == 0 { n++; first = first ? first : $4; last = $4 }
        END { printf "t73: %d pictures, first %d, last %d\n", n, first, last; exit !(first == 38 && last == 13) }' "$1/t73$2.looks" &&
        env -u LD_PRELOAD grep -qE "^menu_job_looks *= *(0|off)" "$1/t73_save$2/config.ini"
}
t73_check "$OUT" "" || { echo "FAIL t73: Change not kept"; step_failed $LINENO; }
if t73_check "$OUT" reset >/dev/null; then echo "FAIL t73 canary reset not caught"; step_failed $LINENO; else echo "ok   t73 canary reset caught"; fi
:
}
# T67 (Milestone 175, PHASE2.md T67): the Load / Save / Resume pages' rows by TEXT ROOM -- HP / MP as one text around the "/" (T60's rule),
# "Mastered!" after the job, the time after "Time", the faces after the texts; check_textroom's "gap" / "slash" rules on screen "save" too.
# The playtester's save (four-digit HP): the title's Load page and the Resume page. Canary FFD_T67_CANARY=slash (layout.dat's places: the "/"
# over the digits) -> check_textroom fails.
block t67
t_t67() {
local c r
printf '%s\n' '420 press start' '470 press down' '500 press confirm' '560 screenshot build/test/t67_load_page.png' '580 quit' >"$OUT/t67_load.txt"
printf '%s\n' '420 press start' '480 press confirm' '520 screenshot build/test/t67_resume_page.png' '540 quit' >"$OUT/t67_resume.txt"
for c in "" slash; do
    for r in load resume; do
        mkdir -p "$OUT/t67_save_$r$c"; cp tools/fixtures/t66_playtest_save.bin "$OUT/t67_save_$r$c/save.bin"
        if [[ -n $c ]]; then env -u LD_PRELOAD grep -v screenshot "$OUT/t67_$r.txt" >"$OUT/t67_${r}_canary.txt"; fi
        FFD_T67_CANARY=$c FFD_SAVE_DIR="$PWD/$OUT/t67_save_$r$c/" run "t67_$r${c:+_canary}" 0 --scene game --mute --size 1280x768 --replay "$OUT/t67_$r${c:+_canary}.txt"
    done
done
env -u LD_PRELOAD python3 tools/imode_menu/check_textroom.py "$OUT/t67_load.log" "$OUT/t67_resume.log" >"$OUT/t67.check" ||
    { env -u LD_PRELOAD tail -5 "$OUT/t67.check"; echo "FAIL t67"; step_failed $LINENO; }
env -u LD_PRELOAD tail -n 1 "$OUT/t67.check" | cut -c1-80
if env -u LD_PRELOAD python3 tools/imode_menu/check_textroom.py "$OUT/t67_load_canary.log" "$OUT/t67_resume_canary.log" >"$OUT/t67_canary.check" 2>&1 ||
   ! env -u LD_PRELOAD grep -qE "^FAIL textroom: save (gap|touch|slash)" "$OUT/t67_canary.check"; then
    echo "FAIL t67 canary slash passed"; step_failed $LINENO
else echo "ok   t67 canary slash found: $(env -u LD_PRELOAD grep -c '^FAIL' "$OUT/t67_canary.check") lines"; fi
:
}
# T77 / T78 / T79 (Milestone 176, PHASE2.md): every member picture on every page -- the top page, Job, Ability, Item (its target column),
# Magic, Equipment, Status, Row, the Load list / file page, Resume -- from an i-mode sheet, at the i-mode size, inside its window and over no
# other picture (game/text_room's picture rules "picandroid" / "picscale" / "picframe" / "picover" / "picoutside", in every run's log; here the
# playtester's save with 8 members, the job looks on and off = Change). T78: the save pages show the first five members, LB / RB do nothing
# (FFD_LOOK_LOG: five members on the Resume page after three RB). T79: "File 3" (check_textroom's "nospace" on screen "save").
# Canaries: FFD_T77_CANARY=big (every picture 1.5 x), =small (the slot rows' faces at M175's 0.62), the folder without Alba's Warrior sheet
# z11_031_pal5 (the M175 export: Android's picture) -> check_textroom fails; FFD_T78_CANARY=scroll (T66 (b)'s scroll) -> 8 members;
# FFD_T79_CANARY=nospace ("File3") -> fails.
block t77
t_t77() {
local c n k t="$PWD/$OUT/t77"
rm -rf "$t"; mkdir -p "$t"
bash tools/t77_route.sh build/test/t77_page_ >"$OUT/t77_pages.txt"
bash tools/t77_route.sh "" >"$OUT/t77_pages_canary.txt"
printf '%s\n' '420 press start' '470 press down' '490 press confirm' '560 screenshot build/test/t77_load_list.png' '570 press down' '580 press down' \
    '590 press up' '600 press confirm' '660 screenshot build/test/t77_load_page.png' '700 quit' >"$OUT/t77_load.txt"
printf '%s\n' '420 press start' '480 press confirm' '500 press r' '506 press r' '512 press r' '520 screenshot build/test/t78_resume_page.png' '540 quit' >"$OUT/t78.txt"
t77save() { rm -rf "$t/$1"; mkdir -p "$t/$1"; cp tools/fixtures/t66_playtest_save.bin "$t/$1/save.bin"; [[ -z ${2-} ]] || printf '%s\n' "$2" >"$t/$1/config.ini"; }
t77save pages; t77save walk 'menu_job_looks = off'; t77save load; t77save t78
FFD_ORIGINAL= FFD_SAVE_DIR="$t/pages/" run t77_pages 0 --scene game --mute --size 1280x768 --replay "$OUT/t77_pages.txt"
FFD_ORIGINAL= FFD_SAVE_DIR="$t/walk/" run t77_pages_walk 0 --scene game --mute --size 1280x768 --replay "$OUT/t77_pages_canary.txt"
FFD_ORIGINAL= FFD_SAVE_DIR="$t/load/" run t77_load 0 --scene game --mute --size 1280x768 --replay "$OUT/t77_load.txt"
FFD_ORIGINAL= FFD_LOOK_LOG="$OUT/t78.looks" FFD_SAVE_DIR="$t/t78/" run t78 0 --scene game --mute --size 1280x768 --replay "$OUT/t78.txt"
for k in t77_pages t77_pages_walk t77_load; do
    if env -u LD_PRELOAD python3 tools/imode_menu/check_textroom.py "$OUT/$k.log" >"$OUT/$k.check" 2>&1 &&
        n=$(env -u LD_PRELOAD grep -oE '[0-9]+ member pictures' "$OUT/$k.check" | cut -d' ' -f1) && [[ ${n:-0} -ge 500 ]]; then
        echo "ok   $k: $n member pictures, every rule kept ($(env -u LD_PRELOAD grep -oE '[0-9]+ texts' "$OUT/$k.check"))"
    else env -u LD_PRELOAD grep -E '^FAIL|textroom:' "$OUT/$k.check" | head -5; echo "FAIL $k (${n:-0} pictures)"; step_failed $LINENO; fi
done
t78_members() { env -u LD_PRELOAD awk '$1 == "look" && $2 == "save_file" { m[$3] = 1 } END { n = 0; for (k in m) n++; print n }' "$1"; }
n=$(t78_members "$OUT/t78.looks")
[[ $n -eq 5 ]] && echo "ok   t78: the Resume page shows 5 members after three RB" || { echo "FAIL t78: $n members shown"; step_failed $LINENO; }
:
}
# (T134 (d), Milestone 196: t77's canary runs in a block of their own, with their own folders and route files)
block t77_canary
t_t77_canary() {
local c n k t="$PWD/$OUT/t77c"
rm -rf "$t"; mkdir -p "$t"
bash tools/t77_route.sh "" >"$OUT/t77_pages_canary_c.txt"
printf '%s\n' '420 press start' '470 press down' '490 press confirm' '570 press down' '580 press down' \
    '590 press up' '600 press confirm' '700 quit' >"$OUT/t77_load_canary.txt"
printf '%s\n' '420 press start' '480 press confirm' '500 press r' '506 press r' '512 press r' '540 quit' >"$OUT/t78_canary.txt"
t77save() { rm -rf "$t/$1"; mkdir -p "$t/$1"; cp tools/fixtures/t66_playtest_save.bin "$t/$1/save.bin"; [[ -z ${2-} ]] || printf '%s\n' "$2" >"$t/$1/config.ini"; }
t77save big; t77save small; t77save nospace; t77save t78c; t77save android
FFD_ORIGINAL= FFD_T77_CANARY=big FFD_SAVE_DIR="$t/big/" run t77_canary_big 0 --scene game --mute --size 1280x768 --replay "$OUT/t77_pages_canary_c.txt"
FFD_ORIGINAL= FFD_T77_CANARY=small FFD_SAVE_DIR="$t/small/" run t77_canary_small 0 --scene game --mute --size 1280x768 --replay "$OUT/t77_load_canary.txt"
FFD_ORIGINAL= FFD_T79_CANARY=nospace FFD_SAVE_DIR="$t/nospace/" run t79_canary 0 --scene game --mute --size 1280x768 --replay "$OUT/t77_load_canary.txt"
FFD_ORIGINAL= FFD_T78_CANARY=scroll FFD_LOOK_LOG="$OUT/t78_canary.looks" FFD_SAVE_DIR="$t/t78c/" run t78_canary 0 --scene game --mute --size 1280x768 --replay "$OUT/t78_canary.txt"
env -u LD_PRELOAD python3 tools/win/folder_clean.py --tree "$t/tree" --drop assets/imode/chapter1_v1.0.0/sp/field_sprites/z11_031_pal5.png >/dev/null
(cd "$t/tree" && env -u LD_PRELOAD timeout -k 5 600 setpriv --pdeathsig KILL env LD_PRELOAD="$LD_PRELOAD" FFD_ORIGINAL= FFD_TEXTROOM_LOG=1 \
    FFD_SAVE_DIR="$t/android/" "$OLDPWD/$BUILD/ffd" --scene game --mute --size 1280x768 --replay "$OLDPWD/$OUT/t77_pages_canary_c.txt") >"$OUT/t77_canary_android.log" 2>&1
for c in "t77_canary_big pic(scale|over|frame)" "t77_canary_small picscale" "t77_canary_android picandroid" "t79_canary nospace"; do
    k=${c% *}
    if env -u LD_PRELOAD python3 tools/imode_menu/check_textroom.py "$OUT/$k.log" >"$OUT/$k.check" 2>&1 ||
        ! env -u LD_PRELOAD grep -qE "^FAIL textroom: (menu|save) ${c#* } " "$OUT/$k.check"; then
        echo "FAIL $k passed"; step_failed $LINENO
    else echo "ok   $k found: $(env -u LD_PRELOAD grep -c '^FAIL' "$OUT/$k.check") lines"; fi
done
t78_members() { env -u LD_PRELOAD awk '$1 == "look" && $2 == "save_file" { m[$3] = 1 } END { n = 0; for (k in m) n++; print n }' "$1"; }
k=$(t78_members "$OUT/t78_canary.looks")
[[ $k -gt 5 ]] && echo "ok   t78 canary scroll found: $k members" || { echo "FAIL t78 canary scroll passed ($k members)"; step_failed $LINENO; }
:
}
# T83 (Milestone 178, PHASE2.md T83): no flash in the change-party flow. The airship deck (11:500), Aigis' event 25 (flag 1:60: her
# line first), her two pages, the question (Yes), the formation page, back. The original closes the window one tick before the next
# MESSAGE / YES_NO opens (the event's GOTO runs on the next tick; traced, 0 mismatches): the bare field for one tick = the flash. The
# port holds the last window over that tick (FieldScene::DrawMessage, NextLinesOpenMessage). tools/t83_check.py over the cover log
# ("w" = a window drawn): no window-less run between two windows, at 60 and 240 Hz; check_flash.py too (run()). Every other
# flash-checked run gets t83_check --any. Canary FFD_T83_CANARY=gap -> the gap -> fails.
block t83
t_t83() {
local c
{ for t in $(seq 60 30 600); do echo "$t press confirm"; done; echo "620 press cancel"; echo "680 press cancel"; echo "800 quit"; } >"$OUT/t83.txt"
{ for t in $(seq 240 120 2400); do echo "$t press confirm 8"; done; echo "2480 press cancel 8"; echo "2720 press cancel 8"; echo "3200 quit"; } >"$OUT/t83_240.txt"
FLASH_ALL=1 FFD_ORIGINAL= FFD_SAVE_DIR="$PWD/$OUT/t83_save" run t83 0 --scene field --chapter 11 --map 500 --start-event 25 --flag 1:60=1 \
    --party 0,1,2,3,4 --mute --replay "$OUT/t83.txt"
FLASH_ALL=1 FFD_ORIGINAL= FFD_SAVE_DIR="$PWD/$OUT/t83_save_240" run t83_240 0 --scene field --chapter 11 --map 500 --start-event 25 --flag 1:60=1 \
    --party 0,1,2,3,4 --mute --render-hz 240 --replay "$OUT/t83_240.txt"
FFD_ORIGINAL= FFD_T83_CANARY=gap FFD_COVER_LOG="$OUT/t83_canary.cover" FFD_SAVE_DIR="$PWD/$OUT/t83_save_c" ffd --scene field --chapter 11 \
    --map 500 --start-event 25 --flag 1:60=1 --party 0,1,2,3,4 --mute --replay "$OUT/t83.txt" >"$OUT/t83_canary.log" 2>&1 || true
env -u LD_PRELOAD python3 tools/t83_check.py --expect-gap "$OUT/t83_canary.cover" || { echo "FAIL t83 canary gap not caught"; step_failed $LINENO; }
for c in t83 t83_240; do
    env -u LD_PRELOAD python3 tools/t83_check.py "$OUT/$c.cover" || { echo "FAIL $c: a window gap"; step_failed $LINENO; }
    env -u LD_PRELOAD grep -q "window held over the tick before the next message" "$OUT/$c.log" || { echo "FAIL $c: the hold never ran"; step_failed $LINENO; }
    env -u LD_PRELOAD grep -q "menu: formation page" "$OUT/$c.log" || { echo "FAIL $c: the party page was not reached"; step_failed $LINENO; }
done
:
}
# T86 (Milestone 178, PHASE2.md T86): the airship's take-off and landing at 240 Hz (the T85 route, frames x 8 per tick): the "blur" is
# i-mode's own spinning-propeller cell (z11_077's top row), alternated by the original's anime -- original art, shown as it is. Gate
# (tools/t86_check.py over FFD_SPRITE_LOG): one airship picture a frame, no back-step of its place / scale, the tilt's scale changing on
# nearly every frame, both cells used; --interp-check on the same run (camera3d / hero). Canary FFD_INTERP_CANARY=1 -> fails.
block t86
t_t86() {
local c
env -u LD_PRELOAD awk '{ if ($2 == "press") printf "%d press %s %d\n", $1 * 4, $3, ($4 == "" ? 2 : $4) * 4; else if ($2 == "quit") print $1 * 4, "quit" }' \
    "$OUT/t86_route.txt" >"$OUT/t86.txt"
local ic=()
for c in "" 1; do
    mkdir -p "$OUT/t86_save$c"; cp tools/fixtures/t66_playtest_save.bin "$OUT/t86_save$c/save.bin"; rm -f "$OUT/t86_save$c/config.ini"
    ic=(--interp-check); [[ -z $c ]] || ic=()  # (the canary's camera fails the interp check by design: not asked)
    FFD_ORIGINAL= FFD_INTERP_CANARY=$c FFD_SPRITE_LOG="$OUT/t86$c.spr" FFD_SAVE_DIR="$PWD/$OUT/t86_save$c/" \
        run "t86${c:+_canary}" 0 --scene game --mute --render-hz 240 "${ic[@]}" --replay "$OUT/t86.txt"
done
env -u LD_PRELOAD python3 tools/t86_check.py "$OUT/t86.spr" || { echo "FAIL t86: the airship's frames"; step_failed $LINENO; }
env -u LD_PRELOAD python3 tools/t86_check.py "$OUT/t861.spr" --expect-fail || { echo "FAIL t86 canary not caught"; step_failed $LINENO; }
:
}
# T70 (a) (Milestone 182, PHASE2.md T70 (a) REOPENED): on map 1698 (the bridge before the final boss, the playtester's second save) the orb is an
# EFFECT anchored to event 17's chara (just below the start); the port drew every 3D-view billboard at the view point (the player), because its
# SetTransposeMatrix dropped the current matrix (the original's @ 0x371518 multiplies onto it). The field's draw-check now holds every billboard of
# a chara-anchored effect to its anchor record (itself held to the chara: "draw-check N anchors"): "billboards on chara anchors: N drawn, 0 off",
# at 60 and 240 Hz. Canary FFD_T70_CANARY=1 (the anchor dropped) -> every billboard off -> fails.
printf '%s\n' '420 press start' '480 press confirm' '530 press left' '560 press confirm' '820 press confirm' '1000 press up 30' \
    '1200 press up 80' '1215 screenshot '"$OUT"'/t70.png' '1400 quit' >"$OUT/t70.txt"
block t70
t_t70() {
local c hz r
env -u LD_PRELOAD awk '{ if ($2 == "press") printf "%d press %s %d\n", $1 * 4, $3, ($4 == "" ? 2 : $4) * 4; else if ($2 == "quit") print $1 * 4, "quit" }' \
    "$OUT/t70.txt" >"$OUT/t70_240.txt"
for c in "" 1 240; do
    hz=(); r="$OUT/t70.txt"; [[ $c == 240 ]] && hz=(--render-hz 240) && r="$OUT/t70_240.txt"
    mkdir -p "$OUT/t70_save$c"; cp tools/fixtures/t70_playtest2_save.bin "$OUT/t70_save$c/save.bin"; rm -f "$OUT/t70_save$c/config.ini"
    FFD_ORIGINAL= FFD_T70_CANARY=$([[ $c == 1 ]] && echo 1) FFD_SAVE_DIR="$PWD/$OUT/t70_save$c/" run "t70_$c" 0 --scene game --mute "${hz[@]}" --replay "$r"
done
for c in "" 240; do
    grep -qP "field: billboards on chara anchors: [1-9]\d+ drawn, 0 off their anchor" "$OUT/t70_$c.log" && grep -q "map 1698" "$OUT/t70_$c.log" ||
        { echo "FAIL t70 ($c): a billboard off its chara anchor"; grep "billboard" "$OUT/t70_$c.log" | head -3; step_failed $LINENO; }
done
grep -qP "field: billboards on chara anchors: \d+ drawn, [1-9]\d* off" "$OUT/t70_1.log" && echo "ok   t70 canary anchor caught" ||
    { echo "FAIL t70 canary anchor passed"; step_failed $LINENO; }
# (the walk's state against the original, every tick: the same route with the original's settings -- the port's always-on save button ramps
# the "save" colour word otherwise -- under emu_fieldtick; NEVER AGAIN: a later change of the orb's anchor / the player's flags fails here)
mkdir -p "$OUT/t70_saveft"; cp tools/fixtures/t70_playtest2_save.bin "$OUT/t70_saveft/save.bin"; rm -f "$OUT/t70_saveft/config.ini"
FFD_FIELD_TRACE="$OUT/t70.ft" FFD_SAVE_DIR="$PWD/$OUT/t70_saveft/" run t70_ft 0 --scene game --mute --replay "$OUT/t70.txt"
env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_fieldtick.py orig/android/lib/arm64-v8a/libjniproxy.so \
    orig/android/assets/main.obb "$OUT/t70.ft" >"$OUT/emu_fieldtick_t70.log" 2>&1
env -u LD_PRELOAD tail -n 1 "$OUT/emu_fieldtick_t70.log"
env -u LD_PRELOAD grep -qP "emu_fieldtick: [1-9]\d+ ticks, 2 map loads, 0 state mismatches, 0 count mismatches, 0 record mismatches" "$OUT/emu_fieldtick_t70.log" ||
    { echo "FAIL t70: the map 1698 walk against the original"; step_failed $LINENO; }
:
}
# T108 (Milestone 182, PHASE2.md T108): no black / half frame between menu pages. tools/fixtures/t108_route.txt walks the top page into every
# page and back (Item, Job, Ability, Magic, Equipment, Status, Row, Config -- plain, its Cheat tab, the Cheat tab with a row changed (the
# config.ini write), the Help page --, Save), closes the menu and opens it again; at 60 and 240 Hz. FFD_COVER_LOG's "menu:<page>:<fade>"
# (game/field_menu.cpp CoverText); tools/check_t108.py: no all-black frame of the open menu outside its own fade, no frame of page 8 / 10
# drawn as a page (Config / Save closed, the top page not yet: the port now holds the closed screen's picture for that tick). Canary
# FFD_T108_CANARY=1 (the hold dropped) -> fails.
# (T134 (d), Milestone 196: the three runs in blocks of their own, the checks in t108 after them)
block t108_60
t_t108_60() {
FFD_ORIGINAL= FFD_SAVE_DIR="$PWD/$OUT/t108_save60" run t108_60 0 --scene field --no-encounters --mute --party 0,6,1,7 --replay tools/fixtures/t108_route.txt
:
}
block t108_240
t_t108_240() {
env -u LD_PRELOAD awk '{ if ($2 == "press") printf "%d press %s %d\n", $1 * 4, $3, ($4 == "" ? 2 : $4) * 4; else if ($2 == "quit") print $1 * 4, "quit" }' \
    tools/fixtures/t108_route.txt >"$OUT/t108_240.txt"
FFD_ORIGINAL= FFD_SAVE_DIR="$PWD/$OUT/t108_save240" run t108_240 0 --scene field --no-encounters --mute --party 0,6,1,7 --render-hz 240 --replay "$OUT/t108_240.txt"
:
}
block t108_canary
t_t108_canary() {
FFD_ORIGINAL= FFD_T108_CANARY=1 FFD_SAVE_DIR="$PWD/$OUT/t108_savec" run t108_canary 0 --scene field --no-encounters --mute --party 0,6,1,7 --replay tools/fixtures/t108_route.txt
:
}
block t108 t108_60 t108_240 t108_canary
t_t108() {
local c
env -u LD_PRELOAD python3 tools/check_t108.py --need page0,page1,page2,page3,page4,page5,page6,page7,config,save "$OUT/t108_60.cover" "$OUT/t108_240.cover" \
    >"$OUT/t108.check" || { cat "$OUT/t108.check"; echo "FAIL t108: a black / half frame between menu pages"; step_failed $LINENO; }
env -u LD_PRELOAD tail -1 "$OUT/t108.check"
for c in "Cheat" "random encounters" "help controls"; do grep -q "config: .*$c" "$OUT/t108_60.log" || { echo "FAIL t108: the route missed '$c'"; step_failed $LINENO; }; done
env -u LD_PRELOAD python3 tools/check_t108.py --expect-fail "$OUT/t108_canary.cover" >/dev/null && echo "ok   t108 canary caught" ||
    { echo "FAIL t108 canary not caught"; step_failed $LINENO; }
:
}
# T113 (Milestone 182, PHASE2.md T113): (a) after A on a choice row the dialogue and its choice stand (FieldScene::ChoiceHeld) until the
# next window, the menu or the fade's black -- the original draws the bare field there (the user's flash). The soldier's shop on 2517 (5 rows:
# Weapons -> the shop at 60 / 240 Hz; Leave), the inn's YES_NO (505 event 9: yes, no), the moogle's 4 rows on 902 (Weapons -> the shop).
# tools/check_t113.py over the run logs ("choice: picked ... tick T") and the cover logs; canary FFD_T113_CANARY=flash -> fails.
# (b) the hand and its rows centred left / right in every choice window: tools/check_t82.py's "block" rule (block t82's runs and these);
# canary FFD_T113_CANARY=left (the old place) -> check_t82 fails.
block t113
t_t113() {
printf '%s\n' '80 press up 2' '100 press confirm' '340 press confirm' '400 press confirm' '700 quit' >"$OUT/t113_shop.txt"
printf '%s\n' '80 press up 2' '100 press confirm' '340 press confirm' '380 press up' '400 press confirm' '700 quit' >"$OUT/t113_leave.txt"
printf '%s\n' '80 press up 2' '100 press confirm' '130 press confirm' '160 press confirm' '190 press confirm' '500 quit' >"$OUT/t113_moogle.txt"
env -u LD_PRELOAD awk '{ if ($2 == "press") printf "%d press %s %d\n", $1 * 4, $3, ($4 == "" ? 2 : $4) * 4; else if ($2 == "quit") print $1 * 4, "quit" }' \
    "$OUT/t113_shop.txt" >"$OUT/t113_shop_240.txt"
FFD_T82_LOG=1 FFD_SAVE_DIR="$PWD/$OUT/t113_s1" run t113_shop 0 --scene field --map 2517 --pos 4,6 --no-encounters --mute --replay "$OUT/t113_shop.txt"
FFD_SAVE_DIR="$PWD/$OUT/t113_s2" run t113_shop_240 0 --scene field --map 2517 --pos 4,6 --no-encounters --mute --render-hz 240 --replay "$OUT/t113_shop_240.txt"
FFD_SAVE_DIR="$PWD/$OUT/t113_s3" run t113_leave 0 --scene field --map 2517 --pos 4,6 --no-encounters --mute --replay "$OUT/t113_leave.txt"
printf '%s\n' '60 press confirm' '600 quit' >"$OUT/t113_yes.txt"
printf '%s\n' '60 press down' '80 press confirm' '300 quit' >"$OUT/t113_no.txt"
FFD_SAVE_DIR="$PWD/$OUT/t113_s4" run t113_inn 0 --scene field --map 505 --start-event 9 --mute --replay "$OUT/t113_yes.txt"
FFD_SAVE_DIR="$PWD/$OUT/t113_s5" run t113_innno 0 --scene field --map 505 --start-event 9 --mute --replay "$OUT/t113_no.txt"
FFD_T82_LOG=1 FFD_SAVE_DIR="$PWD/$OUT/t113_s6" run t113_moogle 0 --scene field --map 902 --pos 26,15 --no-encounters --mute --replay "$OUT/t113_moogle.txt"
FFD_T113_CANARY=flash FFD_SAVE_DIR="$PWD/$OUT/t113_s7" run t113_canary 0 --scene field --map 2517 --pos 4,6 --no-encounters --mute --replay "$OUT/t113_shop.txt"
local a=()
for c in shop shop_240 leave inn innno moogle; do a+=("$OUT/t113_$c.log" "$OUT/t113_$c.cover"); done
env -u LD_PRELOAD python3 tools/check_t113.py "${a[@]}" >"$OUT/t113.check" || { cat "$OUT/t113.check"; echo "FAIL t113 (a): a bare frame after a choice"; step_failed $LINENO; }
env -u LD_PRELOAD tail -1 "$OUT/t113.check"
grep -qE "\((black 3|black 2, menu 1|black 1, menu 2|menu 3)," "$OUT/t113.check" || { echo "FAIL t113: not every pick into the shop reached it"; step_failed $LINENO; }
env -u LD_PRELOAD python3 tools/check_t113.py --expect-fail "$OUT/t113_canary.log" "$OUT/t113_canary.cover" >/dev/null && echo "ok   t113 canary flash caught" ||
    { echo "FAIL t113 canary flash not caught"; step_failed $LINENO; }
env -u LD_PRELOAD python3 tools/check_t82.py "$OUT/t113_shop.log" "$OUT/t113_moogle.log" --min 20 >"$OUT/t113b.check" ||
    { cat "$OUT/t113b.check"; echo "FAIL t113 (b): choice rows not centred"; step_failed $LINENO; }
FFD_T82_LOG=1 FFD_T113_CANARY=left FFD_SAVE_DIR="$PWD/$OUT/t113_s8" run t113_canary_left 0 --scene field --map 2517 --pos 4,6 --no-encounters --mute --replay "$OUT/t113_shop.txt"
env -u LD_PRELOAD python3 tools/check_t82.py "$OUT/t113_canary_left.log" --expect-fail >/dev/null && echo "ok   t113 canary left caught" ||
    { echo "FAIL t113 canary left not caught"; step_failed $LINENO; }
:
}
# T109 (Milestone 182, PHASE2.md T109, first part): a one-line banner-like window's text sits LEVEL by its ink (text_room "level": pause,
# banner, the battle's one-line windows <= 24 i-mode px); the field's PAUSE box was 3 above / 5 below -> 4 / 4. Every run's text_room log
# carries the rule (check_textroom.py over all logs); here the field pause and its canary FFD_TEXTROOM_CANARY=level (the old place) -> fails.
block t109
t_t109() {
printf '%s\n' '60 press start' '80 screenshot build/test/t109_pause.png' '100 quit' >"$OUT/t109.txt"
FFD_SAVE_DIR="$PWD/$OUT/t109_s" run t109 0 --scene field --no-encounters --mute --size 640x384 --replay "$OUT/t109.txt"
FFD_TEXTROOM_CANARY=level FFD_SAVE_DIR="$PWD/$OUT/t109_sc" run t109_canary 0 --scene field --no-encounters --mute --size 640x384 --replay "$OUT/t109.txt"
env -u LD_PRELOAD python3 tools/imode_menu/check_textroom.py "$OUT/t109.log" >"$OUT/t109.check" || { tail -3 "$OUT/t109.check"; echo "FAIL t109"; step_failed $LINENO; }
grep -q "pause level" "$OUT/t109_canary.log" && ! env -u LD_PRELOAD python3 tools/imode_menu/check_textroom.py "$OUT/t109_canary.log" >/dev/null &&
    echo "ok   t109 canary level caught" || { echo "FAIL t109 canary level not caught"; step_failed $LINENO; }
# (Milestone 190, T109's rest: the battle's result banners -- the growth battle's "Diana leveled up!" in the top bar -- level by their
#  ink: 3 i-mode px above and below inside the frame; the canary FFD_ROW_CANARY=top puts the bar's text 3 px low -> "level" fires)
local c
for c in "" top; do
    FFD_ROW_CANARY=$c FFD_TEXTROOM_LEVEL=1 FFD_SAVE_DIR="$PWD/$OUT/t109_b${c:+_$c}" run "t109_banner${c:+_canary_$c}" 0 --scene field --battle 10 \
        --party 1,6 --row 6:1 --replay "$OUT/growth.txt"
done
if grep -q "^textroom: level battle 'Diana leveled up!' above 3 below 3 " "$OUT/t109_banner.log" &&
   env -u LD_PRELOAD python3 tools/imode_menu/check_textroom.py "$OUT/t109_banner.log" >"$OUT/t109_banner.check"; then echo "ok   t109 result banner level"
else echo "FAIL t109 result banner"; grep "textroom: level" "$OUT/t109_banner.log" | head -3; step_failed $LINENO; fi
grep -q "battle level 'Diana leveled up!" "$OUT/t109_banner_canary_top.log" && echo "ok   t109 banner canary (top) caught" ||
    { echo "FAIL t109 banner canary (top) not caught"; step_failed $LINENO; }
:
}
# T85 (Milestone 178, PHASE2.md T85): the walk after getting off a vehicle is as fast as before boarding. The ORIGINAL keeps the ride's
# speed (MoveCharaControl's SaveSpeed writes the ride's +0x30 into +0xb8 on every step; the get-off script's CHARA_SPEED_CHANGE 0xff
# then restores +0xb8 -- traced, 0 mismatches); game/original_fixes (config.ini ride_speed_fix, off under FFD_ORIGINAL) puts the walk back.
# The playtester's save: Resume, onto the airship, Embark, fly right 4 cells over the desert, Disembark, walk left (FFD_SPEED_LOG;
# tools/t85_check.py: the walk cells' ticks before = after). Canary FFD_T85_CANARY=off -> 3 ticks a cell after landing -> fails.
printf '%s\n' '420 press start' '480 press confirm' '500 press r' '506 press r' '512 press r' '530 press left' '560 press confirm' \
    '820 press confirm' '1000 press right 6' '1030 press down 6' '1070 press confirm' '1200 press right 24' '1300 press confirm' \
    '1640 press left 60' '1800 quit' >"$OUT/t86_route.txt"  # (blocks t85 and t86)
block t85
t_t85() {
local c
cp "$OUT/t86_route.txt" "$OUT/t85.txt"
for c in "" off; do
    mkdir -p "$OUT/t85_save$c"; cp tools/fixtures/t66_playtest_save.bin "$OUT/t85_save$c/save.bin"; rm -f "$OUT/t85_save$c/config.ini"
    FFD_ORIGINAL= FFD_T85_CANARY=$c FFD_SPEED_LOG=1 FFD_SAVE_DIR="$PWD/$OUT/t85_save$c/" \
        run "t85${c:+_canary}" 0 --scene game --mute --replay "$OUT/t85.txt"
done
env -u LD_PRELOAD python3 tools/t85_check.py "$OUT/t85.log" || { echo "FAIL t85: the walk after the airship"; step_failed $LINENO; }
env -u LD_PRELOAD python3 tools/t85_check.py "$OUT/t85_canary.log" --expect-fail || { echo "FAIL t85 canary off passed"; step_failed $LINENO; }
:
}
# T137 (Milestone 197): the walk after getting off a ride that was boarded BEFORE a load. Scenario 11's world map (T87's place), the
# airship (record 2) and the chocobo (record 1): board, move, then Quick Save ("keep playing") + Resume, or the menu's Save (Save
# Anywhere on; config.ini always_dash = 1, the user's row) + the title's Load; get off with A, walk: the walk's ticks a cell = the walk
# before boarding (t85_check.py --before-log). A ride with no load: the chocobo (t85_n1). Canary FFD_T85_CANARY=boarding (M178's
# boarding-only fix) -> the resumed airship and chocobo walk at the ride's speed -> must fail.
T137_ARGS="--chapter 11 --map 400 --pos 27,44 --flag 0:50=1 --item 418 --no-encounters"
printf '%s\n' '40 press down 20' '220 press confirm' '400 press right 30' '500 press menu' '575 press up' '590 press up' '605 press up' \
    '620 press up' '640 press confirm' '680 press confirm' '720 press confirm' '800 quit' >"$OUT/t137_quick.txt"
printf '%s\n' '340 press start' '400 press confirm' '460 press up' '470 press confirm' '500 press confirm' '660 press left 40' \
    '760 press confirm' '1060 screenshot build/test/t137_landed.png' '1100 press right 60' '1400 quit' >"$OUT/t137_resume.txt"
printf '%s\n' '40 press down 20' '220 press confirm' '400 press right 30' '500 press menu' '554 press up' '564 press up' '574 press up' \
    '584 press confirm' '614 press confirm' '654 press confirm' '674 press cancel' '714 press cancel' '800 quit' >"$OUT/t137_save.txt"
printf '%s\n' '340 press start' '400 press down' '420 press confirm' '470 press confirm' '510 press confirm' '540 press confirm' \
    '760 press confirm' '1100 press left 60' '1400 quit' >"$OUT/t137_load.txt"
printf '%s\n' '40 press down 20' '220 press confirm' '400 press right 30' '600 press confirm' '900 press left 40' '1100 quit' >"$OUT/t137_ride.txt"
# M198: the black chocobo (record 3, vars 1:11..13) lands only where common event 267 sub 0x10 (lines 212-213) finds the cell's pass
# mask (map position type 2) 0xf and its chip kind (type 6, capk word >> 28) 2 = forest: 221,65 beside the boarding cell 222,66
# (the map data: build/scratch/m198/kinds.py's way). Quick Save one cell left of the boarding (221,66), Resume, up onto the forest, land.
printf '%s\n' '40 press down 20' '220 press confirm' '450 press left 4' '540 press menu' '615 press up' '630 press up' '645 press up' \
    '660 press up' '680 press confirm' '720 press confirm' '760 press confirm' '840 quit' >"$OUT/t137_quick3.txt"
printf '%s\n' '340 press start' '400 press confirm' '460 press up' '470 press confirm' '500 press confirm' '660 press up 4' \
    '760 press confirm' '1060 screenshot build/test/t137_forest.png' '1100 press left 60' '1400 quit' >"$OUT/t137_resume3.txt"
# no load: A on 221,66 (not forest: refused, the ride goes on), up, A on the forest (lands: the world map's bgm 23 again), walk
printf '%s\n' '40 press down 20' '220 press confirm' '450 press left 4' '530 press confirm' '760 press up 4' '850 press confirm' \
    '1100 press left 40' '1300 quit' >"$OUT/t137_forest.txt"
block t137
t_t137() {
local k c n d v
for c in "" boarding; do
    for k in 1 2 3; do
        n=t137_q$k${c:+_canary}; d="$OUT/${n}_save"; rm -rf "$d"; mkdir -p "$d"
        v=$((3 * k + 2))
        FFD_ORIGINAL= FFD_T85_CANARY=$c FFD_SPEED_LOG=1 FFD_SAVE_DIR="$PWD/$d" run "${n}_a" 0 --scene field --mute $T137_ARGS \
            --var 1:$v=1 --var 1:$((v + 1))=222 --var 1:$((v + 2))=66 --replay "$OUT/t137_quick${k/[12]/}.txt"
        FFD_ORIGINAL= FFD_T85_CANARY=$c FFD_SPEED_LOG=1 FFD_SAVE_DIR="$PWD/$d" run "${n}_b" 0 --mute --no-encounters --replay "$OUT/t137_resume${k/[12]/}.txt"
        grep -q "^field: loaded quick save: map 1 " "$OUT/${n}_b.log" || { echo "FAIL $n: not resumed on the world map"; step_failed $LINENO; }
        if [[ -z $c ]]; then
            env -u LD_PRELOAD python3 tools/t85_check.py "$OUT/${n}_b.log" --before-log "$OUT/${n}_a.log" || { echo "FAIL $n: the walk after the resumed ride"; step_failed $LINENO; }
        else
            env -u LD_PRELOAD python3 tools/t85_check.py "$OUT/${n}_b.log" --before-log "$OUT/${n}_a.log" --expect-fail || { echo "FAIL $n: canary boarding passed"; step_failed $LINENO; }
        fi
    done
done
# the menu's Save + the title's Load on the chocobo, always_dash = 1
# (always_dash = 1 from the Load on: the walk before boarding is the town's -- it would dash there)
d="$OUT/t137_s1_save"; rm -rf "$d"; mkdir -p "$d"
FFD_ORIGINAL= FFD_SPEED_LOG=1 FFD_SAVE_DIR="$PWD/$d" run t137_s1_a 0 --scene field --mute $T137_ARGS --var 1:5=1 --var 1:6=222 --var 1:7=66 --replay "$OUT/t137_save.txt"
if grep -q '^always_dash' "$d/config.ini" 2>/dev/null; then env -u LD_PRELOAD sed -i 's/^always_dash.*/always_dash = 1/' "$d/config.ini"; else printf 'always_dash = 1\n' >>"$d/config.ini"; fi
FFD_ORIGINAL= FFD_SPEED_LOG=1 FFD_SAVE_DIR="$PWD/$d" run t137_s1_b 0 --mute --no-encounters --replay "$OUT/t137_load.txt"
grep -q "^menu: saved" "$OUT/t137_s1_a.log" && grep -q "^field: loaded save: map 1 " "$OUT/t137_s1_b.log" || { echo "FAIL t137_s1: saved / loaded on the chocobo"; step_failed $LINENO; }
env -u LD_PRELOAD python3 tools/t85_check.py "$OUT/t137_s1_b.log" --before-log "$OUT/t137_s1_a.log" || { echo "FAIL t137_s1: the walk after the loaded ride"; step_failed $LINENO; }
# the chocobo without a load (board, ride, get off, walk)
FFD_ORIGINAL= FFD_SPEED_LOG=1 run t137_n1 0 --scene field --mute $T137_ARGS --var 1:5=1 --var 1:6=222 --var 1:7=66 --replay "$OUT/t137_ride.txt"
env -u LD_PRELOAD python3 tools/t85_check.py "$OUT/t137_n1.log" || { echo "FAIL t137_n1: the walk after the chocobo"; step_failed $LINENO; }
# M198: the black chocobo without a load, the original's way (FFD_ORIGINAL=1): a refused landing, then the forest's; the ticks against
# the original (emu_fieldtick 0 mismatches); the landing = bgm 23 after the third A only (none between the take-off and it)
FFD_ORIGINAL=1 FFD_FIELD_TRACE="$OUT/t137_bc.ft" run t137_bc 0 --scene field --mute $T137_ARGS --var 1:11=1 --var 1:12=222 --var 1:13=66 --replay "$OUT/t137_forest.txt"
env -u LD_PRELOAD awk '/^field: script button 0 pressed/ { p++ } /^audio: bgm 23 \(/ && p >= 1 { b[p]++ } END { exit !(p == 3 && !b[1] && !b[2] && b[3] == 1) }' "$OUT/t137_bc.log" ||
    { echo "FAIL t137_bc: want board / refused / landed (bgm 23 after the third A only)"; step_failed $LINENO; }
env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_fieldtick.py \
    orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/t137_bc.ft" >"$OUT/emu_t137_bc.log" 2>&1
grep -qE "^emu_fieldtick: [0-9]+ ticks, [0-9]+ map loads, 0 state mismatches, 0 count mismatches, 0 record mismatches$" "$OUT/emu_t137_bc.log" ||
    { echo "FAIL emu_fieldtick t137_bc"; grep MISMATCH "$OUT/emu_t137_bc.log" | head -3 | cut -c1-300; step_failed $LINENO; }
:
}
# M199 (T137 / T119 (2)'s rest), block t137b: scenario 14's airship (14:1 event 2, image 77, record 2 = vars 1:8..10) boarded at 21,9,
# flown one cell, Quick Saved ("keep playing"); then from copies of that folder: (r) the title's Resume, (ae) the title's Load ->
# the Autosave entry (T6) -> its Resume page, (240) the Resume at --render-hz 240 (the replay's frames x 4), (aec) the Autosave
# entry with FFD_T85_CANARY=boarding (must fail); each lands with A and walks: t85_check.py --before-log. A ride with random
# encounters ON (11:1's plains around 104,140, the chocobo, ~240 cells, FFD_ORIGINAL=1): no battle starts and emu_fieldtick
# agrees tick by tick (0 mismatches) = the original starts none either (common event 262 leaves at lines 12-13 unless the
# player's event state is 3); while riding no "suspend save" line (the image is written only by the Quick Save on a ride). The same
# walk on foot over the same plains meets a battle (the control). Scenario 12's airship: not ridden (12:1 event 0 line 0 hides it
# at every entry; no scenario-12 map event writes its record): summary 199.
printf '%s\n' '40 press left 4' '100 press right 4' '200 press down' '240 press confirm' '450 press left 6' '540 press menu' '615 press up' \
    '630 press up' '645 press up' '660 press up' '680 press confirm' '720 press confirm' '760 press confirm' '840 quit' >"$OUT/t137_quick14.txt"
printf '%s\n' '340 press start' '400 press confirm' '460 press up' '470 press confirm' '500 press confirm' '660 press left 6' \
    '760 press confirm' '1060 screenshot build/test/t137_s14.png' '1100 press right 30' '1400 quit' >"$OUT/t137_resume14.txt"
printf '%s\n' '340 press start' '400 press down' '420 press confirm' '470 press up' '490 press confirm' '530 press up' '540 press confirm' \
    '570 press confirm' '760 press left 6' '860 press confirm' '1200 press right 30' '1500 quit' >"$OUT/t137_autoent14.txt"
env -u LD_PRELOAD awk '{ if ($2 == "press") printf "%d press %s %d\n", $1 * 4, $3, ($4 == "" ? 2 : $4) * 4; else if ($2 == "quit") print $1 * 4, "quit" }' \
    "$OUT/t137_resume14.txt" >"$OUT/t137_resume14_240.txt"
{ echo '40 press down'; echo '80 press confirm'; t=250; for i in $(seq 1 30); do echo "$t press $( ((i % 2)) && echo right || echo left) 60"; t=$((t + 70)); done; echo "$t quit"; } >"$OUT/t137_enc.txt"
{ t=40; for i in $(seq 1 30); do echo "$t press $( ((i % 2)) && echo right || echo left) 60"; t=$((t + 70)); done; echo "$t quit"; } >"$OUT/t137_encf.txt"
block t137b
t_t137b() {
local d="$OUT/t137_14_save" n c r hz
rm -rf "$d" "$OUT"/t137_14_save_*; mkdir -p "$d"
FFD_ORIGINAL= FFD_SPEED_LOG=1 FFD_SAVE_DIR="$PWD/$d" run t137_14_a 0 --scene field --mute --chapter 14 --map 1 --pos 21,8 \
    --var 1:8=1 --var 1:9=21 --var 1:10=9 --no-encounters --replay "$OUT/t137_quick14.txt"
grep -q "^menu: quick saved" "$OUT/t137_14_a.log" && grep -q "^fix: walk speed 3 kept at the player's speed change to 130" "$OUT/t137_14_a.log" ||
    { echo "FAIL t137_14_a: boarded and quick saved on scenario 14's airship"; step_failed $LINENO; }
for n in r ae 240 aec; do cp -r "$d" "${d}_$n"; done
for n in r ae 240 aec; do
    c=; hz=(); r="$OUT/t137_resume14.txt"
    [[ $n == ae* ]] && r="$OUT/t137_autoent14.txt"
    [[ $n == aec ]] && c=boarding
    [[ $n == 240 ]] && hz=(--render-hz 240) && r="$OUT/t137_resume14_240.txt"
    FFD_ORIGINAL= FFD_T85_CANARY=$c FFD_SPEED_LOG=1 FFD_SAVE_DIR="$PWD/${d}_$n" run "t137_14_$n" 0 --mute --no-encounters "${hz[@]}" --replay "$r"
    grep -q "^field: loaded quick save: map 1 (20,9) layer 1" "$OUT/t137_14_$n.log" || { echo "FAIL t137_14_$n: not loaded on the airship"; step_failed $LINENO; }
    if [[ $n == ae* ]] && ! grep -q "^save screen: the Autosave entry -> the resume page" "$OUT/t137_14_$n.log"; then
        echo "FAIL t137_14_$n: not loaded through the Autosave entry"; step_failed $LINENO; fi
    if [[ -z $c ]]; then
        env -u LD_PRELOAD python3 tools/t85_check.py "$OUT/t137_14_$n.log" --before-log "$OUT/t137_14_a.log" || { echo "FAIL t137_14_$n: the walk after the loaded ride"; step_failed $LINENO; }
    else
        env -u LD_PRELOAD python3 tools/t85_check.py "$OUT/t137_14_$n.log" --before-log "$OUT/t137_14_a.log" --expect-fail || { echo "FAIL t137_14_$n: canary boarding passed"; step_failed $LINENO; }
    fi
done
# a ride with encounters on (the original's way) and its control on foot
FFD_ORIGINAL=1 FFD_SPEED_LOG=1 FFD_FIELD_TRACE="$OUT/t137_enc.ft" run t137_enc 0 --scene field --mute --chapter 11 --map 1 --pos 104,139 \
    --flag 0:50=1 --item 418 --var 1:5=1 --var 1:6=104 --var 1:7=140 --replay "$OUT/t137_enc.txt"
FFD_ORIGINAL=1 run t137_encf 0 --scene field --mute --chapter 11 --map 1 --pos 104,139 --flag 0:50=1 --item 418 --replay "$OUT/t137_encf.txt"
n=$(grep "^speed: " "$OUT/t137_enc.log" | env -u LD_PRELOAD awk '$9 == 129 && $7 != l { k++ } { l = $7 } END { print k + 0 }')
if (( n < 200 )) || grep -q "^battle: encounter group" "$OUT/t137_enc.log" || ! grep -q "^field: script button 0 pressed" "$OUT/t137_enc.log"; then
    echo "FAIL t137_enc: want >= 200 cells ridden on the chocobo with no battle (cells $n)"; step_failed $LINENO; fi
[[ $(env -u LD_PRELOAD awk '/^field: script button 0 pressed/ { p = 1 } p && /^field: suspend save/ { s++ } END { print s + 0 }' "$OUT/t137_enc.log") == 0 ]] ||
    { echo "FAIL t137_enc: a suspend image written while riding"; step_failed $LINENO; }
grep -q "^battle: encounter group" "$OUT/t137_encf.log" || { echo "FAIL t137_encf: the walk on foot met no battle (the control)"; step_failed $LINENO; }
env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_fieldtick.py \
    orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/t137_enc.ft" >"$OUT/emu_t137_enc.log" 2>&1
grep -qE "^emu_fieldtick: [0-9]+ ticks, [0-9]+ map loads, 0 state mismatches, 0 count mismatches, 0 record mismatches$" "$OUT/emu_t137_enc.log" ||
    { echo "FAIL emu_fieldtick t137_enc"; grep MISMATCH "$OUT/emu_t137_enc.log" | head -3 | cut -c1-300; step_failed $LINENO; }
echo "ok   t137b: scenario 14's airship x Resume / Autosave entry / 240 Hz, the ride with encounters on ($n cells, no battle)"
:
}
# M200 (T137 / T119 (2)'s cabin, T87), block t200c: scenario 11's airship landed at 222,66 (as block t87_b); B on it (the button reads
# Embark) = the original's confirm -> map 1 event 11 takes the party onto the deck (map 500, (11,17)); left 4, down 4 onto the ladder
# (map 500 event 9 at 7,21: the map change back to map 1 (222,66)); one cell off the airship and back, A = take-off (bgm 29).
# (n) without a load (FFD_ORIGINAL=1, FFD_VEHICLE_KEYS=1): emu_fieldtick 0 mismatches; (q / r) a Quick Save on the deck, the title's
# Resume there (map 500), the same way out and the take-off; every walk cell before, on the deck and after takes the ticks the walk
# took before boarding (map 400's). Canary FFD_T87_CANARY=noinside on (n): B enters nothing -> no deck, no way out.
printf '%s\n' '40 press down 20' '200 press down 2' '230 press up 2' '300 press cancel' '600 press left 60' '700 press down 80' \
    '1000 screenshot build/test/t200_cabin_out.png' '1010 press right 12' '1060 press left 12' '1120 press confirm' '1300 quit' >"$OUT/t200c_n.txt"
printf '%s\n' '40 press down 20' '200 press down 2' '230 press up 2' '300 press cancel' '560 screenshot build/test/t200_cabin.png' \
    '600 press left 8' '700 press menu' '775 press up' '790 press up' '805 press up' '820 press up' '840 press confirm' '880 press confirm' \
    '920 press confirm' '1000 quit' >"$OUT/t200c_q.txt"
printf '%s\n' '340 press start' '400 press confirm' '460 press up' '470 press confirm' '500 press confirm' '660 press left 40' '760 press down 80' \
    '1010 press right 12' '1060 press left 12' '1120 press confirm' '1300 quit' >"$OUT/t200c_r.txt"
t200c_check() {  # name ref-log [canary]: the deck entered (or resumed there), left by the ladder, the take-off after it; the walk lens
    env -u LD_PRELOAD awk -v can="${3:-}" '
        FNR == NR { if ($1 == "speed:" && $15 == 1 && $17 == 2 && ref == "") ref = $13; next }
        /^field: SetMapChange map 500 .*\(from map 1\)/ || /^field: loaded quick save: map 500 / { deck = 1 }
        /^field: SetMapChange map 1 layer 0 \(222,66\) .*\(from map 500\)/ { if (deck) out = 1 }
        out && /^field: script button 0 pressed \(A\)/ { a = 1 } a && /^audio: bgm 29 \(/ { off = 1 }
        $1 == "speed:" && $15 == 1 && $17 == 2 { n[$5]++; if ($13 != ref) bad++ }
        END { ok = deck && out && off && n[500] >= 4 && n[1] >= 2 && !bad
              printf "%s: deck %d, out %d, take-off %d, walk cells on the deck %d / after %d at %s ticks, %d at another speed\n", FILENAME, deck, out, off, n[500], n[1], ref, bad
              exit (can == "" ? !ok : ok) }' "$2" "$1"
}
block t200c
t_t200c() {
local d="$OUT/t200c_save"
rm -rf "$d"; mkdir -p "$d"
FFD_ORIGINAL=1 FFD_VEHICLE_KEYS=1 FFD_SPEED_LOG=1 FFD_SCRIPT_HELP=1 FFD_FIELD_TRACE="$OUT/t200c_n.ft" run t200c_n 0 --scene field --mute $T87_ARGS $T87_SHIP --replay "$OUT/t200c_n.txt"
t200c_check "$OUT/t200c_n.log" "$OUT/t200c_n.log" || { echo "FAIL t200c_n: the deck and back without a load"; step_failed $LINENO; }
t87_emu t200c_n
FFD_ORIGINAL=1 FFD_VEHICLE_KEYS=1 FFD_T87_CANARY=noinside FFD_SPEED_LOG=1 FFD_SCRIPT_HELP=1 run t200c_canary 0 --scene field --mute $T87_ARGS $T87_SHIP --replay "$OUT/t200c_n.txt"
t200c_check "$OUT/t200c_canary.log" "$OUT/t200c_n.log" canary >/dev/null && echo "ok   t200c canary noinside caught" || { echo "FAIL t200c canary noinside not caught"; step_failed $LINENO; }
FFD_ORIGINAL= FFD_SPEED_LOG=1 FFD_SAVE_DIR="$PWD/$d" run t200c_q 0 --scene field --mute $T87_ARGS $T87_SHIP --replay "$OUT/t200c_q.txt"
grep -q "^menu: quick saved" "$OUT/t200c_q.log" || { echo "FAIL t200c_q: not quick saved on the deck"; step_failed $LINENO; }
FFD_ORIGINAL= FFD_SPEED_LOG=1 FFD_SAVE_DIR="$PWD/$d" run t200c_r 0 --mute --no-encounters --replay "$OUT/t200c_r.txt"
t200c_check "$OUT/t200c_r.log" "$OUT/t200c_q.log" || { echo "FAIL t200c_r: the deck after the Resume, out and the take-off"; step_failed $LINENO; }
:
}
# M200 (T139 (1), the user's "still fast occasionally after the airship"): NOT REPRODUCED -- the chat's suspect (a map start while on a
# ride gives WalkSpeedKeep::Armed the ride's speed) does not hold: the verified InitPlayer writes field_constant +0x36 into +0xb8 at every
# map start (field_charinit.cpp), so Armed always takes the walk. The routes tried, kept as checks (FFD_ORIGINAL= : the fixes on):
# (cab) the deck by B, out by the ladder, take-off, one cell, landing, walk; (helm) the deck's helm (map 500 event 1: the party
# flies off from the deck -- a map start ON the ride), landing, walk; each with always_dash 0 / 1, (cab) also at 240 Hz. After the last A
# (the landing) every walk cell takes 6 ticks (the world map's walk). Canary FFD_T85_CANARY=off (the fix does nothing): the cab
# route walks at the airship's speed after it.
printf '%s\n' '40 press down 20' '200 press down 2' '230 press up 2' '300 press cancel' '600 press left 60' '700 press down 80' '1010 press right 12' \
    '1060 press left 12' '1120 press confirm' '1300 press right 4' '1400 press confirm' '1700 press left 60' '1900 quit' >"$OUT/t139_cab.txt"
env -u LD_PRELOAD awk '{ if ($2 == "press") printf "%d press %s %d\n", $1 * 4, $3, ($4 == "" ? 2 : $4) * 4; else if ($2 == "quit") print $1 * 4, "quit" }' \
    "$OUT/t139_cab.txt" >"$OUT/t139_cab_240.txt"
printf '%s\n' '60 press down 2' '100 press confirm' '160 press confirm' '220 press confirm' '280 press confirm' '900 press left 120' '1300 quit' >"$OUT/t139_helm.txt"
t139_walk() {  # log [canary]: the walk cells after the last A take 6 ticks (>= 2 cells: the helm lands between hills)
    env -u LD_PRELOAD awk -v can="${2:-}" '/^field: script button 0 pressed/ { n = 0; bad = 0; a++ }
        $1 == "speed:" && $15 == 1 && $17 == 2 && a { n++; if ($13 != 6) bad++ }
        END { printf "%s: %d presses, %d walk cells after the last, %d not at 6 ticks\n", FILENAME, a, n, bad; ok = a >= 1 && n >= 2 && !bad; exit (can == "" ? !ok : ok) }' "$1"
}
block t139
t_t139() {
local ad r n a
for ad in 0 1; do
    mkdir -p "$OUT/t139_ad$ad"; printf 'always_dash = %s\n' $ad >"$OUT/t139_ad$ad/config.ini"
    for r in cab helm; do
        n=t139_${r}_$ad
        if [[ $r == cab ]]; then a=($T87_ARGS $T87_SHIP); else a=(--chapter 11 --map 500 --pos 14,23 --flag 0:50=1 --flag 1:58=1 --item 418 --no-encounters $T87_SHIP --var 1:31=222 --var 1:32=66); fi
        FFD_ORIGINAL= FFD_SPEED_LOG=1 FFD_SAVE_DIR="$PWD/$OUT/t139_ad$ad" run "$n" 0 --scene field --mute "${a[@]}" --replay "$OUT/t139_$r.txt"
        t139_walk "$OUT/$n.log" || { echo "FAIL $n: the walk after the landing"; step_failed $LINENO; }
    done
done
FFD_ORIGINAL= FFD_SPEED_LOG=1 FFD_SAVE_DIR="$PWD/$OUT/t139_ad1" run t139_cab_240 0 --scene field --mute --render-hz 240 $T87_ARGS $T87_SHIP --replay "$OUT/t139_cab_240.txt"
t139_walk "$OUT/t139_cab_240.log" || { echo "FAIL t139_cab_240: the walk after the landing"; step_failed $LINENO; }
grep -q "^field: SetMapChange map 500 " "$OUT/t139_cab_1.log" && grep -q "^field: SetMapChange map 1 .*(from map 500)" "$OUT/t139_helm_1.log" ||
    { echo "FAIL t139: the deck not entered / the helm did not fly off"; step_failed $LINENO; }
FFD_ORIGINAL= FFD_T85_CANARY=off FFD_SPEED_LOG=1 FFD_SAVE_DIR="$PWD/$OUT/t139_ad0" run t139_canary 0 --scene field --mute $T87_ARGS $T87_SHIP --replay "$OUT/t139_cab.txt"
t139_walk "$OUT/t139_canary.log" canary >/dev/null && echo "ok   t139 canary off caught" || { echo "FAIL t139 canary off not caught"; step_failed $LINENO; }
:
}
# M219 (T159, the user's "fast walk after the airship", found on the user's own save): a DIRECTION HELD through the take-off's end makes one
# control step at the take-off's speed 4 before the script's speed change, so +0xb8 is 4 when WalkSpeedKeep::Before looks; the walk after
# the landing was then 4 ticks a cell. The walk is now the map's own (InitPlayer's). Each route holds a direction from the boarding until the
# ride has begun, lands, walks: scenario 11's airship (a), chocobo (c) and black chocobo (b: a landing refused with the direction held
# again, then the forest's), scenario 14's airship (s); always_dash 0 / 1; (a) at 240 Hz. Every walk cell after the last A takes 6 ticks.
# (o) = (a) the original's way (FFD_ORIGINAL=1): it walks on at the ride's speed, emu_fieldtick 0 mismatches.
# Canary FFD_T85_CANARY=stepfoot (the walk from +0xb8 as before) on (a), (b), (s): 4 ticks a cell -> must fail.
printf '%s\n' '40 press down 20' '220 press confirm' '240 press right 94' '480 press confirm' '700 press left 60' '780 press right 60' '900 quit' >"$OUT/t159_a.txt"
printf '%s\n' '40 press down 20' '220 press confirm' '240 press left 140' '460 press confirm' '720 press left 60' '800 press right 60' '900 quit' >"$OUT/t159_c.txt"
printf '%s\n' '40 press down 20' '220 press confirm' '240 press left 64' '360 press confirm' '380 press left 4' '640 press up 4' '700 press confirm' \
    '900 press left 60' '1000 quit' >"$OUT/t159_b.txt"
printf '%s\n' '40 press left 4' '100 press right 4' '200 press down' '240 press confirm' '260 press left 140' '460 press right 100' '700 press confirm' \
    '1000 press right 40' '1080 press left 60' '1160 press right 40' '1240 quit' >"$OUT/t159_s.txt"
env -u LD_PRELOAD awk '{ if ($2 == "press") printf "%d press %s %d\n", $1 * 4, $3, ($4 == "" ? 2 : $4) * 4; else if ($2 == "quit") print $1 * 4, "quit" }' \
    "$OUT/t159_a.txt" >"$OUT/t159_a_240.txt"
t159_run() {  # name route always_dash canary [args]
    local n=$1 r=$2 ad=$3 c=$4 a; shift 4
    case ${r%%_*} in
        a) a=($T137_ARGS --var 1:8=1 --var 1:9=222 --var 1:10=66) ;;
        c) a=($T137_ARGS --var 1:5=1 --var 1:6=222 --var 1:7=66) ;;
        b) a=($T137_ARGS --var 1:11=1 --var 1:12=222 --var 1:13=66) ;;
        s) a=(--chapter 14 --map 1 --pos 21,8 --var 1:8=1 --var 1:9=21 --var 1:10=9 --no-encounters) ;;
    esac
    mkdir -p "$OUT/${n}_save"; printf 'always_dash = %s\n' "$ad" >"$OUT/${n}_save/config.ini"
    FFD_ORIGINAL= FFD_T85_CANARY=$c FFD_SPEED_LOG=1 FFD_SAVE_DIR="$PWD/$OUT/${n}_save" run "$n" 0 --scene field --mute "${a[@]}" "$@" --replay "$OUT/t159_$r.txt"
}
block t159
t_t159() {
local r ad pids=()
for r in a c b s; do for ad in 0 1; do t159_run "t159_${r}_$ad" $r $ad "" & pids+=($!); done; done
t159_run t159_a_240 a_240 0 "" --render-hz 240 & pids+=($!)
for r in a b s; do t159_run "t159_canary_$r" $r 0 stepfoot & pids+=($!); done
FFD_ORIGINAL=1 FFD_FIELD_TRACE="$OUT/t159_o.ft" run t159_o 0 --scene field --mute $T137_ARGS --var 1:8=1 --var 1:9=222 --var 1:10=66 --replay "$OUT/t159_a.txt" & pids+=($!)
wait "${pids[@]}"
for r in a_0 a_1 c_0 c_1 b_0 b_1 s_0 s_1 a_240; do t139_walk "$OUT/t159_$r.log" || { echo "FAIL t159_$r: the walk after the landing"; step_failed $LINENO; }; done
for r in a b s; do
    grep -q "^fix: walk speed 4 kept at the player's speed change to 13" "$OUT/t159_canary_$r.log" || { echo "FAIL t159 canary $r: no step at the take-off's end"; step_failed $LINENO; }
    t139_walk "$OUT/t159_canary_$r.log" canary && echo "ok   t159 canary stepfoot ($r) caught" || { echo "FAIL t159 canary stepfoot ($r) not caught"; step_failed $LINENO; }
done
env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_fieldtick.py \
    orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/t159_o.ft" >"$OUT/emu_t159_o.log" 2>&1
grep -qE "^emu_fieldtick: [0-9]+ ticks, [0-9]+ map loads, 0 state mismatches, 0 count mismatches, 0 record mismatches$" "$OUT/emu_t159_o.log" ||
    { echo "FAIL emu_fieldtick t159_o"; grep MISMATCH "$OUT/emu_t159_o.log" | head -3 | cut -c1-300; step_failed $LINENO; }
:
}
# M219 (T160, the user's "during back attack, paralysis status is in the wrong location"): BattleDraw calls StatusDispDraw inside the back attack's
# mirror; the host's status marks and doom digits now go through it (BattleGfx::Across). Every mark kind 0..9 on the five members and an enemy + a doom
# count of 42, normal (n) / back attack (b), Party Position new / original (o), 60 / 240 Hz: tools/check_t160.py -- each picture at its owner's drawn place +
# the verified offset, looking its way, the digits readable. Canary FFD_T160_CANARY=1 (the mirror ignored, as before) -> must fail.
T160_W() { local k w=""; for k in 0 1 2 3 4 5; do w+="$k:0x504:0x100,$k:0x834:1,$k:0x838:$(((k + $1) % 10)),"; done; echo "${w}$2:0xb8:0x1,$2:0x1ec:30000,$2:0x1f0:42"; }
printf '%s\n' '330 screenshot build/test/t160_NAME.png' '700 quit' >"$OUT/t160.txt"
echo '2800 quit' >"$OUT/t160_240.txt"
t160_run() {  # name surprise kinds-from doom-actor position [args]
    local n=$1 sv=$2 from=$3 doom=$4 pos=$5 rp="$OUT/t160_240.txt"; shift 5
    mkdir -p "$OUT/${n}_save"; printf 'party_position = %s\n' "$pos" >"$OUT/${n}_save/config.ini"
    [[ $n == *240 ]] || { env -u LD_PRELOAD sed "s/t160_NAME/$n/" "$OUT/t160.txt" >"$OUT/$n.txt"; rp="$OUT/$n.txt"; }
    FFD_ORIGINAL= FFD_SAVE_DIR="$PWD/$OUT/${n}_save" FFD_SURPRISE=$sv FFD_T160_LOG=1 FFD_BTL_ACTWORD="$(T160_W "$from" "$doom")" FFD_BATTLE_AT=30 \
        run "$n" 0 --scene field --no-encounters --mute --size 1280x720 --battle 1 --party 0,1,2,3,4 "$@" --replay "$rp" >/dev/null
}
block t160
t_t160() {
local n pids=()
t160_run t160_n0 0 0 2 new & pids+=($!)
t160_run t160_b0 4 0 2 new & pids+=($!)
t160_run t160_n5 0 4 0 original & pids+=($!)
t160_run t160_b5 4 4 0 original & pids+=($!)
t160_run t160_b0_240 4 0 4 new --render-hz 240 & pids+=($!)
FFD_T160_CANARY=1 t160_run t160_canary 4 0 2 new & pids+=($!)
wait "${pids[@]}"
for n in "n0 0 2" "b0 1 2" "n5 0 0" "b5 1 0" "b0_240 1 4"; do
    # shellcheck disable=SC2086
    set -- $n
    env -u LD_PRELOAD python3 tools/check_t160.py "$OUT/t160_$1.log" --mirrored "$2" --doom "$3" --actors 0,1,2,3,4,5 --min 200 || { echo "FAIL t160_$1"; step_failed $LINENO; }
done
env -u LD_PRELOAD python3 tools/check_t160.py "$OUT/t160_canary.log" --mirrored 1 --doom 2 --actors 0,1,2,3,4,5 >"$OUT/t160_canary.check" && { echo "FAIL t160 canary passed"; step_failed $LINENO; }
env -u LD_PRELOAD grep -q "its actor's place says" "$OUT/t160_canary.check" && echo "ok   t160 canary caught" || { echo "FAIL t160 canary: wrong reason"; step_failed $LINENO; }
:
}
# M200 (T139 (2), the user's "sometimes I have to press B twice to go enter the cabin"): REPRODUCED and fixed -- a B from the step onto the
# landed airship's cell until the Embark button is shown (~12 ticks) was dropped; now kept up to 30 ticks (FieldScene b_hold_, as A's T125
# keep). From 222,67 (the airship at 222,66): Up at frame 200, B at every 2nd frame 200..240 -> the deck exactly once each (a B before the
# step, frame 198, stays a plain B: none); at 240 Hz; with always_dash 1 (the port's own setting, FFD_ORIGINAL= ); the early B's ticks
# against the original (emu_fieldtick 0 mismatches: the kept B is the confirm the original gets on its tick). Canary
# FFD_T87_CANARY=nobkeep: the early B (frames 200-224) enter nothing.
# M201, T140: the encounter's hand-over (the plain field drew for one tick between the white and the battle: the adapter's "no fill" was
# fill == -1, the full white GetColor(255, 255, 255, 255) itself; and the effect drew in modes 0x40000 / 0x40001, where SceneDraw draws
# DrawMainProcess alone). New and Classic, kinds 0-3 on map 1's real encounter at 60 / 240 Hz and on the tilted map 701 (--battle 1):
# every frame through check_flash.py (FLASH_ALL: the T140 dip rule -- no picture for a moment inside a white or black cover) and
# check_encount.py (no effect drawn at tick 0 = outside 0x40002). Canaries: FFD_T140_CANARY=fill / mode -> caught.
t140_look() {  # t140_look new|classic
local look=$1 k hz n t="$OUT/t140_$1" cl=""
rm -rf "$t"; mkdir -p "$t"
[[ $look == classic ]] && printf 'battle_transition = classic\n' >"$t/config.ini" && cl=--classic
printf '%s\n' '30 press right 300' '340 press left 300' '800 quit' >"$t/route_60.txt"
env -u LD_PRELOAD awk '{ if ($2 == "press") print $1 * 4, "press", $3, $4 * 4; else print $1 * 4, $2 }' "$t/route_60.txt" >"$t/route_240.txt"
echo '260 quit' >"$t/route_701.txt"
for k in 0 1 2 3; do
    for hz in 60 240; do
        n=t140_${look}_${k}_$hz
        FLASH_ALL=1 FFD_ENCOUNT_KIND=$k FFD_ENCOUNT_LOG="$OUT/$n.enc" FFD_SAVE_DIR="$PWD/$t" run $n 0 --mute --size 640x384 --scene field --render-hz $hz \
            --replay "$t/route_$hz.txt" >/dev/null
        grep -q "^battle: encounter group" "$OUT/$n.log" || { echo "FAIL $n: no encounter on the route"; step_failed $LINENO; }
        env -u LD_PRELOAD python3 tools/parity/check_encount.py $cl "$OUT/$n.enc" >"$OUT/$n.chk" || { echo "FAIL $n"; cat "$OUT/$n.chk"; step_failed $LINENO; }
    done
    n=t140_${look}_${k}_701
    # (the fight at tick 60, on the shown map: at tick 0 the map has not faded in yet -- a black map and its zoomed name banner)
    FLASH_ALL=1 FFD_BATTLE_AT=60 FFD_ENCOUNT_KIND=$k FFD_ENCOUNT_LOG="$OUT/$n.enc" FFD_SAVE_DIR="$PWD/$t" run $n 0 --mute --size 1280x720 --scene field \
        --map 701 --no-encounters --battle 1 --replay "$t/route_701.txt" >/dev/null
    env -u LD_PRELOAD python3 tools/parity/check_encount.py $cl "$OUT/$n.enc" >"$OUT/$n.chk" || { echo "FAIL $n"; cat "$OUT/$n.chk"; step_failed $LINENO; }
done
echo "ok   t140 $look: kinds 0-3 at 60 / 240 Hz (map 1) and tilted (701): no picture inside the white, the effect in 0x40002 only"
}
block t140n
t_t140n() { t140_look new; :; }
block t140c
t_t140c() { t140_look classic; :; }
block t140k
t_t140k() {
local k t="$OUT/t140_k"
rm -rf "$t"; mkdir -p "$t"
printf '%s\n' '30 press right 300' '340 press left 300' '800 quit' >"$t/route.txt"
for k in fill mode; do
    FFD_T140_CANARY=$k FFD_COVER_LOG="$OUT/t140k_$k.cover" FFD_ENCOUNT_KIND=3 FFD_ENCOUNT_LOG="$OUT/t140k_$k.enc" FFD_SAVE_DIR="$PWD/$t" ffd --mute \
        --size 640x384 --scene field --replay "$t/route.txt" >"$OUT/t140k_$k.log" 2>&1
done
env -u LD_PRELOAD python3 tools/parity/check_flash.py --expect-flash "$OUT/t140k_fill.cover" >/dev/null && echo "ok   t140 canary fill caught (the plain field inside the white)" ||
    { echo "FAIL t140 canary fill: the dropped white not caught"; step_failed $LINENO; }
if env -u LD_PRELOAD python3 tools/parity/check_encount.py "$OUT/t140k_mode.enc" >/dev/null; then
    echo "FAIL t140 canary mode: the effect at tick 0 not caught"; step_failed $LINENO
else
    echo "ok   t140 canary mode caught (the effect drawn outside 0x40002)"
fi
:
}

block t139b
t_t139b() {
local f c n got bad=0 want
for c in "" nobkeep; do
    for f in $(seq 198 2 240); do
        n=t139b_$f${c:+_$c}
        printf '%s\n' '200 press up 2' "$f press cancel" '420 quit' >"$OUT/$n.txt"
        FFD_ORIGINAL=1 FFD_VEHICLE_KEYS=1 FFD_SCRIPT_HELP=1 FFD_T87_CANARY=$c run "$n" 0 --scene field --mute --chapter 11 --map 1 --pos 222,67 \
            --flag 0:50=1 --item 418 --no-encounters $T87_SHIP --replay "$OUT/$n.txt" >/dev/null
        got=$(grep -c "^field: SetMapChange map 500 " "$OUT/$n.log" || true)
        want=1; (( f == 198 )) && want=0; [[ -n $c ]] && (( f <= 224 )) && want=0
        [[ $got == "$want" ]] || { echo "FAIL $n: the deck entered $got times, want $want"; bad=1; }
    done
done
(( bad )) && step_failed $LINENO || echo "ok   t139b: B at frames 200..240 -> the deck once each (198: none); canary nobkeep: 200..224 none"
FFD_ORIGINAL=1 FFD_VEHICLE_KEYS=1 FFD_SCRIPT_HELP=1 FFD_FIELD_TRACE="$OUT/t139b_emu.ft" run t139b_emu 0 --scene field --mute --chapter 11 --map 1 \
    --pos 222,67 --flag 0:50=1 --item 418 --no-encounters $T87_SHIP --replay "$OUT/t139b_204.txt"
t87_emu t139b_emu
env -u LD_PRELOAD awk '{ if ($2 == "press") printf "%d press %s %d\n", $1 * 4, $3, ($4 == "" ? 2 : $4) * 4; else if ($2 == "quit") print $1 * 4, "quit" }' \
    "$OUT/t139b_210.txt" >"$OUT/t139b_240hz.txt"
FFD_ORIGINAL=1 FFD_VEHICLE_KEYS=1 FFD_SCRIPT_HELP=1 run t139b_240hz 0 --scene field --mute --render-hz 240 --chapter 11 --map 1 --pos 222,67 \
    --flag 0:50=1 --item 418 --no-encounters $T87_SHIP --replay "$OUT/t139b_240hz.txt"
mkdir -p "$OUT/t139b_ad1"; printf 'always_dash = 1\n' >"$OUT/t139b_ad1/config.ini"
FFD_ORIGINAL= FFD_SAVE_DIR="$PWD/$OUT/t139b_ad1" run t139b_ad1 0 --scene field --mute --chapter 11 --map 1 --pos 222,67 \
    --flag 0:50=1 --item 418 --no-encounters $T87_SHIP --replay "$OUT/t139b_206.txt"
for n in t139b_240hz t139b_ad1; do
    [[ $(grep -c "^field: SetMapChange map 500 " "$OUT/$n.log") == 1 ]] && grep -q "^field: vehicle key B = the confirm now" "$OUT/$n.log" ||
        { echo "FAIL $n: the early B did not enter the deck once"; step_failed $LINENO; }
done
:
}
# M200 (T119 (4)): EVERY SHOP KIND OPENED BY ITS EVENT -- the SHOP lines' (kind, word) pairs in the event data (kind 0 items / 1 magic;
# words 0x0b-0x0e, 0x1c, 0x1d, 0x26 / 0x0e, 0x0f, 0x27: 10 pairs), each by the first event that has it (--start-event; the Moogle's
# 3:700:26 asks first, Confirm = its first row), Confirm until one buys / learns, then B out: the list holds the SHOP line's own count,
# one buy or learn, the shop closes; emu_fieldtick 0 mismatches each. Canary FFD_KEY_CANARY=confirm (no Confirm key): nothing bought.
T200S="0:503:2:7 0:503:3:5 0:507:2:6 0:2304:1:3 1:302:1:10 1:305:1:10 1:305:2:9 1:508:2:6 3:700:26:9 3:809:3:3"
{ for f in 40 70 100 130 160 190 220 250; do echo "$f press confirm"; done; echo '270 screenshot build/test/t200s_N.png'
  for f in 300 330 360 390 420 450; do echo "$f press cancel"; done; echo '520 quit'; } >"$OUT/t200s.txt"
block t200s
t_t200s() {
local k c m e w n
grep -v screenshot "$OUT/t200s.txt" >"$OUT/t200s_canary.txt"
for k in $T200S; do
    IFS=: read -r c m e w <<<"$k"; n="t200s_${c}_${m}_$e"
    sed "s/_N\.png/_${c}_${m}_$e.png/" "$OUT/t200s.txt" >"$OUT/$n.txt"
    FFD_ORIGINAL=1 FFD_SCRIPT_HELP=1 FFD_FIELD_TRACE="$OUT/$n.ft" run "$n" 0 --scene field --mute --chapter "$c" --map "$m" --start-event "$e" \
        --gil 5000 --no-encounters --replay "$OUT/$n.txt"
    if grep -qE "^shop: open \((items|magic), $w entries\)" "$OUT/$n.log" && grep -qE "^shop: (bought|learned) " "$OUT/$n.log" && grep -q "^shop: close" "$OUT/$n.log"; then
        echo "ok   $n: $(grep -m1 '^shop: open' "$OUT/$n.log"), $(grep -m1 -E '^shop: (bought|learned) ' "$OUT/$n.log")"
    else echo "FAIL $n: want the shop open with $w entries, a buy / learn and the close"; step_failed $LINENO; fi
    t87_emu "$n"
done
FFD_ORIGINAL=1 FFD_KEY_CANARY=confirm FFD_SCRIPT_HELP=1 run t200s_canary 0 --scene field --mute --chapter 1 --map 305 --start-event 2 \
    --gil 5000 --no-encounters --replay "$OUT/t200s_canary.txt"
if grep -qE "^shop: (bought|learned) " "$OUT/t200s_canary.log"; then echo "FAIL t200s canary confirm not caught"; step_failed $LINENO; else echo "ok   t200s canary confirm caught (no buy)"; fi
:
}
# T138 (Milestone 197): a scrolling text starts from its beginning when the hand comes onto it (textroom::Since: every Marquee /
# LetterShift / help-page caller's clock counted from the frame its text began to scroll). FFD_T138_LOG=1: "t138: start '<text>' x,y <s>"
# at each start; every start must be at 0. Runs: the world map page's list walked by the pad (long names, T72's place: scenario 11's
# world) and the battle's Magic list stepped every 40 frames (each spell's help pages -- the user's photos: "Valley (North)", "max HP to
# deal heavy"). Canary FFD_T138_CANARY=global (the callers' own clocks, the old way) -> the starts are mid-scroll -> must fail.
t138_check() {  # log min [canary]
    env -u LD_PRELOAD awk -v min="$2" -v can="${3:-}" '/^t138: start / { n++; if ($NF + 0 > 0.0005) bad++ }
        END { printf "t138: %d starts, %d not at the beginning\n", n, bad; if (n < min) exit 1; if (can != "") exit(bad > 0 ? 0 : 1); exit(bad > 0) }' "$1"
}
block t138
t_t138() {
local c f i
{ echo "100 press select"; for i in $(seq 0 39); do echo "$((200 + i * 50)) press down"; done
  echo "1420 screenshot build/test/t138_world_list.png"; echo "2300 quit"; } >"$OUT/t138_wm.txt"
{ printf '%s\n' '442 press down' '450 press confirm'; for i in $(seq 0 15); do echo "$((500 + i * 40)) press down"; done
  echo "566 screenshot build/test/t138_help_first_page.png"; echo "1200 quit"; } >"$OUT/t138_bt.txt"
mkdir -p "$OUT/t138_save" && printf 'battle_wait = 1\nbattle_speed = 6\n' >"$OUT/t138_save/config.ini"
for f in wm bt; do grep -v screenshot "$OUT/t138_$f.txt" >"$OUT/t138_${f}_canary.txt"; done  # (the pictures are the fixed runs')
for c in "" global; do
    FFD_T138_CANARY=$c FFD_T138_LOG=1 FFD_ORIGINAL= run "t138_wm${c:+_canary}" 0 --scene field --mute --chapter 11 --map 1 --flag 0:50=1 --item 418 \
        --no-encounters --replay "$OUT/t138_wm${c:+_canary}.txt"
    FFD_T138_CANARY=$c FFD_T138_LOG=1 FFD_SAVE_DIR="$PWD/$OUT/t138_save" run "t138_bt${c:+_canary}" 0 --size 640x384 --scene field --battle 5 \
        --party 1 --magic 1,2,3,4,5,6,7,8,9,10,25,26,27,28,29,30 --mute --replay "$OUT/t138_bt${c:+_canary}.txt"
done
for f in wm bt; do
    t138_check "$OUT/t138_$f.log" 3 || { echo "FAIL t138 $f: a scrolling text started mid-way (or too few)"; step_failed $LINENO; }
    t138_check "$OUT/t138_${f}_canary.log" 3 canary && echo "ok   t138 $f canary global caught" || { echo "FAIL t138 $f canary global not caught"; step_failed $LINENO; }
done
:
}
block t63_canary t36_a
t_t63_canary() {
local cn c x a
for cn in hold:attack mixed:guide; do
    c=${cn#*:} cn=${cn%%:*}
    for x in btl log t36; do cp "$OUT/t36_${c}_0.$x" "$OUT/t36_canary63_${cn}_0.$x"; done
    mkdir -p "$OUT/t63_save_$cn"; printf 'battle_wait = 1\nbattle_speed = 6\n' >"$OUT/t63_save_$cn/config.ini"
    a=(--battle 117 --party 0,6,7,1,2 --row 6:1 --row 7:1)
    if [[ $c == attack ]]; then a=(--battle 1 --party 0,6 --row 6:1); fi
    FFD_T36_CANARY=$cn FFD_T36_CHECK=1 FFD_T36_LOG="$OUT/t36_canary63_${cn}_1.t36" FFD_BTL_TRACE="$OUT/t36_canary63_${cn}_1.btl" \
        FFD_SAVE_DIR="$PWD/$OUT/t63_save_$cn" run "t36_canary63_${cn}_1" 0 --size 1280x800 --mute --scene field "${a[@]}" --replay "$OUT/t36_$c.txt"
    python3 tools/check_party_right.py --expect-fail "$OUT" "canary63_$cn" >"$OUT/t63_canary_$cn.check" || { cat "$OUT/t63_canary_$cn.check"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -n 1 "$OUT/t63_canary_$cn.check"
done
:
}
# T49 (Milestone 160, PHASE2.md section 2): the Party Position setting. config.ini party_position = original: t36_a's attack battle (the same
# seed, keys and config) drawn with no shift: every frame's offset 0 and every draw at the same anchor and place as t36_a's run with the
# shift off (FFD_T36=0: the verified places), the battle trace byte-equal; party_position = new (and no row: the default) the shift > 0.
# Canary FFD_T49_CANARY=shift (Original still shifted) must fail. Screenshots build/test/t49_{new,original}_1280x800.png.
block t49 t36_a
t_t49() {
local v c
for v in original new default canary; do
    mkdir -p "$OUT/t49_save_$v"
    printf 'battle_wait = 1\nbattle_speed = 6\n' >"$OUT/t49_save_$v/config.ini"
    [[ $v == default ]] || printf 'party_position = %s\n' "$([[ $v == canary ]] && echo original || echo $v)" >>"$OUT/t49_save_$v/config.ini"
    c=; [[ $v == canary ]] && c=shift
    FFD_T49_CANARY=$c FFD_T36_CHECK=1 FFD_T36_LOG="$OUT/t49_$v.t36" FFD_BTL_TRACE="$OUT/t49_$v.btl" FFD_SAVE_DIR="$PWD/$OUT/t49_save_$v" \
        run "t49_$v" 0 --size 1280x800 --mute --scene field --battle 1 --party 0,6 --row 6:1 --replay "$OUT/t36_attack.txt"
done
python3 tools/check_party_position.py "$OUT" >"$OUT/t49.check" || { cat "$OUT/t49.check"; echo "FAIL t49"; step_failed $LINENO; }
cat "$OUT/t49.check"
python3 tools/check_party_position.py --canary "$OUT" >"$OUT/t49_canary.check" && { cat "$OUT/t49_canary.check"; echo "FAIL t49 canary (Original still shifted) not caught"; step_failed $LINENO; } ||
    echo "ok   t49 canary (Original still shifted) found"
for v in new original; do
    mkdir -p "$OUT/t49_shot_$v"; printf 'party_position = %s\n' "$v" >"$OUT/t49_shot_$v/config.ini"
    printf '%s\n' "200 screenshot build/test/t49_${v}_1280x800.png" '210 quit' >"$OUT/t49_shot_$v.txt"
    FFD_SAVE_DIR="$PWD/$OUT/t49_shot_$v" run "t49_shot_$v" 0 --size 1280x800 --mute --scene field --battle 117 --party 0,6,7,1,2 --row 6:1 --row 7:1 --replay "$OUT/t49_shot_$v.txt"
done
:
}
# T50 (Milestone 161, PHASE2.md section 2): THE CHEAT TAB. tools/check_cheats.py writes the runs (their config.ini, replays): the growth battle
# (suite_ticks replays it on the original: its 1x totals are the original's) at EXP / Gil 0x / 0.5x / 2x / 4x, battle 1 with an AP-gaining job at
# AP 0x .. 4x, chapter 0 map 2902's JP event at 0.5x / 4x, the encount walk with Random Encounters On / Off, a story battle (chapter 0 map 2620
# event 3) with Off, the Config's Cheat tab set with the pad and read back (screenshots build/test/t50_cheat_tab*.png). The runs read the Cheat
# rows: FFD_ORIGINAL empty for them (the other features stay the player's). Canaries FFD_CHEAT_CANARY=mult (the multipliers ignored) and
# =encounters (not gated) must each be caught. Block t50 checks everything once the shards ran.
mkdir -p "$OUT/t50"
env -u LD_PRELOAD python3 tools/check_cheats.py write "$OUT/t50"
t50_runs() {  # t50_runs <regex of names> [canary]: the runs of runs.txt (a "from:<run>" one gets that run's config.ini first)
    local n c a cn=${2-} pre="" sd
    [[ -n $cn ]] && pre="canary_${cn}_"
    while IFS=$'\t' read -r n c a; do
        [[ $n =~ ^($1)$ ]] || continue
        sd="$PWD/$OUT/t50/save_$pre$n"
        mkdir -p "$sd"
        if [[ $c == from:* ]]; then cp "$OUT/t50/save_${c#from:}/config.ini" "$sd/"; elif [[ -n $cn ]]; then cp "$OUT/t50/save_$n/config.ini" "$sd/"; fi
        # shellcheck disable=SC2086
        FFD_ORIGINAL= FFD_CHEAT_LOG=1 FFD_CHEAT_CANARY=$cn FFD_SAVE_DIR="$sd" run "t50/$pre$n" 0 --mute $a --replay "$OUT/t50/$n.txt"
    done <"$OUT/t50/runs.txt"
}
block t50_b
t_t50_b() { t50_runs 'b_ref|b_[0-3]'; :; }
block t50_a
t_t50_a() { t50_runs 'a_ref|a_[0-3]'; :; }
block t50_j
t_t50_j() { t50_runs 'j_ref|j_half|j_4|ev_off'; :; }
block t50_w
t_t50_w() { t50_runs 'w_on|w_off|w_half'; :; }
block t50_cfg
t_t50_cfg() { t50_runs 'cfg_set'; t50_runs 'cfg_load|cfg_small'; :; }
block t90_b
t_t90_b() { t50_runs 'b_[45]|b_cap'; :; }  # (T90, Milestone 179: 8x / 16x and gil at the cap)
block t90_a
t_t90_a() { t50_runs 'a_[45]|j_16'; :; }
block t50_cm
t_t50_cm() { t50_runs 'b_0|a_3|j_4|b_4' mult; :; }
block t50_ce
t_t50_ce() { t50_runs 'w_off' encounters; :; }
block t50 t50_b t50_a t50_j t50_w t50_cfg t50_cm t50_ce t90_b t90_a
t_t50() {
env -u LD_PRELOAD python3 tools/check_cheats.py check "$OUT/t50" "$OUT/t50" >"$OUT/t50.check" || { grep FAIL "$OUT/t50.check" | head; echo "FAIL t50"; step_failed $LINENO; }
env -u LD_PRELOAD tail -1 "$OUT/t50.check"
local c
for c in mult encounters; do
    env -u LD_PRELOAD python3 tools/check_cheats.py check "$OUT/t50" "$OUT/t50" --expect-fail $c >"$OUT/t50_canary_$c.check" &&
        { echo "ok   t50 canary ($c)"; cat "$OUT/t50_canary_$c.check"; } || { cat "$OUT/t50_canary_$c.check"; echo "FAIL t50 canary ($c) not caught"; step_failed $LINENO; }
done
:
}
# T32 (Milestone 157, PHASE2.md section 2): THE F-ABILITY COMMAND IN THE BATTLE MENU. --magic 1,25,156: Cure, Fire and the fusion Magic Bomb (GetFusionData's
# record 2: spell 156 = spell 1 + spell 25) learnt party-wide, so SetMemberPassiveAbility gives every member passive 3 (command 5 "F-Ability") at
# its place in the list: column 1 (T22's rule). Diana opens F-Ability with the pad (Down, Down, Confirm), its list in the bar (help line, the
# cost 10), picks Magic Bomb and a Goblin, casts it; suite_ticks replays the battle on the original step for step (fability). fability_none:
# the same battle without 156 -> no F-Ability anywhere. Canary FFD_ROW_CANARY=nofab (the row dropped from column 1) -> the check must fail.
{ printf '440 press down\n446 press down\n452 press confirm\n460 screenshot build/test/fability_list_640x400.png\n466 press confirm\n'
  printf '474 screenshot build/test/fability_target_640x400.png\n480 press confirm\n520 screenshot build/test/fability_cast_640x400.png\n'
  for f in $(seq 600 20 1800); do echo "$f press confirm"; done; echo "1800 quit"; } >"$OUT/fability.txt"
block fability
t_fability() {
FFD_ROW_LOG=1 FFD_BTL_TRACE="$OUT/fability.btl" run fability 0 --size 640x400 --mute --scene field --battle 1 --party 0,6 --row 6:1 --magic 1,25,156 \
    --replay "$OUT/fability.txt"
saw fability "battle: commands of Diana: \[1 Attack\] \[6 White Magic\] \[5 F-Ability\] \[2 Item\] \[3 Defend\] \[4 Change\]" \
    "battle: Diana casts Magic Bomb \(10 MP\)" "battle: end \(victory\)" "^rowtext C [0-9]+ [0-9]+ [0-9]+ on F-Ability$" "^rowtext S [0-9]+ [0-9]+ [0-9]+ Magic Bomb$"  # (M195: one column, whole)
env -u LD_PRELOAD python3 tools/check_row.py "$OUT/fability.log" || { echo "FAIL fability: the bar"; step_failed $LINENO; }
printf '%s\n' '440 press down' '446 press down' '452 press confirm' '460 screenshot build/test/fability_list_1920x1080.png' '470 quit' >"$OUT/fability_big.txt"
run fability_big 0 --size 1920x1080 --mute --scene field --battle 1 --party 0,6 --row 6:1 --magic 1,25,156 --replay "$OUT/fability_big.txt"
FFD_ROW_LOG=1 run fability_none 0 --size 640x400 --mute --scene field --battle 1 --party 0,6 --row 6:1 --magic 1,25 --replay "$OUT/fability_big.txt"
grep -q "F-Ability" "$OUT/fability_none.log" && { echo "FAIL fability_none: an F-Ability without a fusion learnt"; step_failed $LINENO; }
FFD_ROW_LOG=1 FFD_ROW_CANARY=nofab run fability_canary 0 --size 640x400 --mute --scene field --battle 1 --party 0,6 --row 6:1 --magic 1,25,156 \
    --replay "$OUT/fability_big.txt"
if grep -qE "^rowtext C [0-9]+ [0-9]+ [0-9]+ on F-Ability$" "$OUT/fability_canary.log"; then echo "FAIL fability canary: the dropped row was not missed"; step_failed $LINENO
else echo "ok   fability canary (the F-Ability row dropped) caught"; fi
:
}
# T33 (Milestone 159, PHASE2.md section 2): EVERY BATTLE COMMAND THROUGH THE NEW BAR. tools/t33_cases.py holds one case per command id a member can
# get (6..49 but the unreachable ones, its --table: FUNCTION_MAP "Milestone 159"; 1..5 are the older blocks'): the command given the game's way (a
# passive in a slot, spells / items), used with the pad only (Down to its row in column 1, Confirm, the list's entry in the bar, the target, Confirm
# every 20 frames to the end); the case's expectation in the log, check_row.py (the bar: room, rows, lists inside it), no sanitizer error, and
# emu_ticks on the battle's trace: the original step for step, 0 mismatches, the draw state too. Screenshots of the list / target at 640 x 400 and
# 1920 x 1080 (build/test/t33_*_list*.png). t33_big: (d) the biggest list (11 rows: Freelancer 20, six cost-1 commands, F-Ability), column 1 scrolled.
# Canaries (block t33_canary): FFD_ROW_CANARY=wrongrow (a command's pick handed to the next row) -> the cases' expectations fail; =field (the
# list drawn over the battlefield) -> check_row.py fails.
t33_shard() {
local i=$1 nm envs args
env -u LD_PRELOAD python3 tools/t33_cases.py --write "$OUT" --shard "$i/8" >"$OUT/t33_list_$i.txt"
while IFS='|' read -r nm envs args; do
    # shellcheck disable=SC2086
    (if [[ -n "$envs" ]]; then export $envs; fi
     FFD_ROW_LOG=1 FFD_BTL_TRACE="$OUT/$nm.btl" run "$nm" 0 --size 640x400 --mute --scene field $args --replay "$OUT/$nm.txt")
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_ticks.py orig/android/lib/arm64-v8a/libjniproxy.so \
        orig/android/assets/main.obb "$OUT/$nm.btl" >"$OUT/emu_ticks_$nm.log" 2>&1 || true
done <"$OUT/t33_list_$i.txt"
env -u LD_PRELOAD python3 tools/t33_cases.py --write "$OUT" --shard "$i/8" --size 1920x1080 >"$OUT/t33_hd_$i.txt"
while IFS='|' read -r nm envs args; do
    # shellcheck disable=SC2086
    (if [[ -n "$envs" ]]; then export $envs; fi; run "$nm" 0 --size 1920x1080 --mute --scene field $args --replay "$OUT/$nm.txt")
done <"$OUT/t33_hd_$i.txt"
env -u LD_PRELOAD python3 tools/t33_cases.py --check "$OUT" --shard "$i/8" || { echo "FAIL t33 shard $i"; step_failed $LINENO; }
# (h) (Milestone 163) the away check's canary: Sol's row taken out of one frame of the jump -> t33_cases.py's away check must fail
if grep -q "^t33_c22|" "$OUT/t33_list_$i.txt"; then
    env -u LD_PRELOAD python3 tools/t33_cases.py --away-selftest "$OUT/t33_c22.log" || { echo "FAIL t33 away canary"; step_failed $LINENO; }
fi
}
# (Milestone 165, T59: eight shards, ~150 s each; the same cases and gates)
block t33_0
t_t33_0() { t33_shard 0; :; }
block t33_1
t_t33_1() { t33_shard 1; :; }
block t33_2
t_t33_2() { t33_shard 2; :; }
block t33_3
t_t33_3() { t33_shard 3; :; }
block t33_4
t_t33_4() { t33_shard 4; :; }
block t33_5
t_t33_5() { t33_shard 5; :; }
block t33_6
t_t33_6() { t33_shard 6; :; }
block t33_7
t_t33_7() { t33_shard 7; :; }
# T33 (c) (Milestone 160): the battle's situations through the bar (tools/t33_situations.py: surprise / back attack, auto battle, the speeds,
# one / all with RT, Libra, Berserk / Confuse on a member, level up, job level up, game over), each a pad-only battle replayed on the original by
# emu_ticks (0 mismatches), check_row, screenshots 640 x 400 + 1920 x 1080. Canary in t33_canary: FFD_ROW_CANARY=wrongrow on t33s_all.
t33s_shard() {
local i=$1 nm envs args
env -u LD_PRELOAD python3 tools/t33_situations.py --write "$OUT" --shard "$i/8" >"$OUT/t33s_list_$i.txt"
while IFS='|' read -r nm envs args; do
    # shellcheck disable=SC2086
    (export $envs
     FFD_ROW_LOG=1 FFD_BTL_TRACE="$OUT/$nm.btl" run "$nm" 0 --size 640x400 --mute --scene field $args --replay "$OUT/$nm.txt")
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_ticks.py orig/android/lib/arm64-v8a/libjniproxy.so \
        orig/android/assets/main.obb "$OUT/$nm.btl" >"$OUT/emu_ticks_$nm.log" 2>&1 || true
done <"$OUT/t33s_list_$i.txt"
env -u LD_PRELOAD python3 tools/t33_situations.py --write "$OUT" --shard "$i/8" --size 1920x1080 >"$OUT/t33s_hd_$i.txt"
while IFS='|' read -r nm envs args; do
    # shellcheck disable=SC2086
    (export $envs; run "$nm" 0 --size 1920x1080 --mute --scene field $args --replay "$OUT/$nm.txt")
done <"$OUT/t33s_hd_$i.txt"
env -u LD_PRELOAD python3 tools/t33_situations.py --check "$OUT" --shard "$i/8" || { echo "FAIL t33s shard $i"; step_failed $LINENO; }
# (Milestone 163) the guest case's canaries on its log: the dialogue taken out / a command list of the guest -> the check must fail
if grep -q "^t33s_guest|" "$OUT/t33s_list_$i.txt"; then
    env -u LD_PRELOAD python3 tools/t33_situations.py --guest-selftest "$OUT/t33s_guest.log" || { echo "FAIL t33s guest canary"; step_failed $LINENO; }
fi
}
# (Milestone 165, T59: eight shards)
block t33s_0
t_t33s_0() { t33s_shard 0; :; }
block t33s_1
t_t33s_1() { t33s_shard 1; :; }
block t33s_2
t_t33s_2() { t33s_shard 2; :; }
block t33s_3
t_t33s_3() { t33s_shard 3; :; }
block t33s_4
t_t33s_4() { t33s_shard 4; :; }
block t33s_5
t_t33s_5() { t33s_shard 5; :; }
block t33s_6
t_t33s_6() { t33s_shard 6; :; }
block t33s_7
t_t33s_7() { t33s_shard 7; :; }
# T33 (f) (1) (Milestone 163): every magic shop of all scenarios through the pad (tools/t33_shops.py: the SHOP lines of kind 1 from the event
# dump, 45 distinct lists; a choice's row, an IF's flag set; the first and last spell bought, row 0 refused twice ("Already learned."), the
# bought rows grey, the gil = the original's prices (the magic records under the emulator)). Canary (shard 0): FFD_KEY_CANARY=down (STEP 4's
# "one key mapping out": Down never reaches the game) -> the last spell is never bought.
t33m_shard() {
local i=$1 d nm args
d="$OUT/t33m_$i"
mkdir -p "$d"
run "t33m_$i/dump" 0 --dump-events "$d/events.txt"
env -u LD_PRELOAD PYTHONPATH="$PYLIB" python3 tools/t33_shops.py --cases "$d/events.txt" "$d" || { echo "FAIL t33m cases"; step_failed $LINENO; return; }
env -u LD_PRELOAD python3 tools/t33_shops.py --write "$d" --shard "$i/3" >"$d/list.txt"
while IFS='|' read -r nm args; do
    # shellcheck disable=SC2086
    FFD_MENU_VIEW=all FFD_SAVE_DIR="$PWD/$d/${nm}_save" run "t33m_$i/$nm" 0 --size 640x400 --mute $args --replay "$d/$nm.txt"
done <"$d/list.txt"
env -u LD_PRELOAD python3 tools/t33_shops.py --check "$d" --shard "$i/3" || { echo "FAIL t33m shard $i"; step_failed $LINENO; }
if [[ $i == 0 ]]; then
    mkdir -p "$d/canary" && cp "$d/t33m_cases.json" "$d/canary/"
    env -u LD_PRELOAD python3 tools/t33_shops.py --write "$d/canary" --only t33m_0_2304_1,t33m_1_508_2 >"$d/canary/list.txt"
    while IFS='|' read -r nm args; do
        # shellcheck disable=SC2086
        FFD_KEY_CANARY=down FFD_MENU_VIEW=all FFD_SAVE_DIR="$PWD/$d/canary/${nm}_save" run "t33m_$i/canary/$nm" 0 --size 640x400 --mute $args \
            --replay "$d/canary/$nm.txt"
    done <"$d/canary/list.txt"
    env -u LD_PRELOAD python3 tools/t33_shops.py --check "$d/canary" --only t33m_0_2304_1,t33m_1_508_2 --canary down ||
        { echo "FAIL t33m canary down: the missing key was not noticed"; step_failed $LINENO; }
fi
}
block t33m_0
t_t33m_0() { t33m_shard 0; :; }
block t33m_1
t_t33m_1() { t33m_shard 1; :; }
block t33m_2
t_t33m_2() { t33m_shard 2; :; }
# T33 (f) (3) (4) + (e)'s job change through the pad (Milestone 165): the Magic/Skills page's lists against the original's (tools/t33_magic.py:
# the new game's records -- four parties holding all 21 members: every spell command's list, ids / columns / castable bits =
# CreateMemberMenuCommand + MakeList_Mgc after InitGameData + ReadStartData under unicorn (tools/parity/magic_list_expect.py); Sol changed to
# White / Red / Black Mage on the Job page with the pad, each followed by the Magic page = the original's after EquipTakeOffAll + ChangeJob +
# SetEquipStrong). Canary FFD_MAGIC_CANARY=1 (every spell grey) must fail. Screenshots build/test/t33mg_wm.png / t33mg_rm.png.
env -u LD_PRELOAD python3 tools/t33_magic.py --write "$OUT" >"$OUT/t33mg_list.txt"
t33mg_runs() {  # t33mg_runs <names, comma-separated>: those cases' runs
local nm envs args
while IFS='|' read -r nm envs args; do
    [[ ",$1," == *",$nm,"* ]] || continue
    # shellcheck disable=SC2086
    (if [[ -n "$envs" ]]; then export $envs; fi; run "$nm" 0 --size 640x400 --mute --scene field --no-encounters $args --replay "$OUT/$nm.txt")
done <"$OUT/t33mg_list.txt"
}
block t33mg_start
t_t33mg_start() {
local c=t33mg_start_0,t33mg_start_1,t33mg_start_2,t33mg_start_3
t33mg_runs $c
env -u LD_PRELOAD PYTHONPATH="$PYLIB" python3 tools/t33_magic.py --check "$OUT" --only $c || { echo "FAIL t33mg start"; step_failed $LINENO; }
:
}
block t33mg_jobs
t_t33mg_jobs() {
t33mg_runs t33mg_jobs,t33mg_canary
env -u LD_PRELOAD PYTHONPATH="$PYLIB" python3 tools/t33_magic.py --check "$OUT" --only t33mg_jobs || { echo "FAIL t33mg jobs"; step_failed $LINENO; }
env -u LD_PRELOAD PYTHONPATH="$PYLIB" python3 tools/t33_magic.py --check "$OUT" --canary || { echo "FAIL t33mg canary"; step_failed $LINENO; }
:
}
# T33 (f) (4)'s battle lists (Milestone 166): Sol as White / Red / Black Mage in battle 1, the job's spell command opened through the bar and
# scrolled to its end: the battle's list (ids, usable bytes) = the original's after every step it is open (FFD_BTL_LIST=1: the trace's U
# lines, emu_ticks), every drawn row = its entry and state (FFD_ROW_LOG rowcell). Canaries: FFD_BTL_LIST_CANARY=1 (emu_ticks must report the
# list) and --btl-selftest (one drawn row's state flipped). Screenshots build/test/t33mg_btl_<wm|rm|bm>.png.
t33mg_btl_run() {  # t33mg_btl_run <case> <trace> [env...]
local nm=$1 tr=$2 envs args; shift 2
while IFS='|' read -r n envs args; do
    [[ "$n" == "$nm" ]] || continue
    # shellcheck disable=SC2086
    (export "$@"; FFD_ROW_LOG=1 FFD_BTL_LIST=1 FFD_BTL_TRACE="$tr" run "$(basename "$tr" .btl)" 0 --size 640x400 --mute --scene field $args --replay "$OUT/$nm.txt")
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_ticks.py orig/android/lib/arm64-v8a/libjniproxy.so \
        orig/android/assets/main.obb "$tr" >"$OUT/emu_ticks_$(basename "$tr" .btl).log" 2>&1 || true
done <"$OUT/t33mg_list.txt"
}
block t33mg_btl
t_t33mg_btl() {
local c
for c in t33mg_btl_wm t33mg_btl_rm t33mg_btl_bm; do t33mg_btl_run $c "$OUT/$c.btl" FFD_NONE=1; done
env -u LD_PRELOAD python3 tools/t33_magic.py --btl-check "$OUT" || { echo "FAIL t33mg btl"; step_failed $LINENO; }
env -u LD_PRELOAD python3 tools/t33_magic.py --btl-selftest "$OUT/t33mg_btl_wm.log" || { echo "FAIL t33mg btl selftest"; step_failed $LINENO; }
t33mg_btl_run t33mg_btl_wm "$OUT/t33mg_btl_canary.btl" FFD_BTL_LIST_CANARY=1
if grep -q "^MISMATCH list step" "$OUT/emu_ticks_t33mg_btl_canary.log"; then echo "t33mg btl canary (a usable byte flipped): caught"
else echo "FAIL t33mg btl canary: emu_ticks did not report the flipped list"; step_failed $LINENO; fi
:
}
# T33 (g) (1) (3) + (e)'s change from a set-up state (Milestone 166, tools/t33_abil.py): jl_0..4 every job with job levels (2..18) from
# level 0 to 20 in one battle each (four members, 9999 JP of the job): emu_ticks 0 mismatches (the job level up / acquired / learned lines,
# the records after the battle), each job at level 20 in the records it left, then the Ability page through the four members = the
# original's (tools/parity/ability_expect.py on the records the battle left: CreateSelectAbilityList). set: the Ability page with the pad
# (set, a two-slot ability replaced, refused, removed, moved up at the last slot), the Job page's change to White Mage, the Ability page
# again, then battle 1 (FFD_BATTLE_AT): every visit's lists and the records / bags / gil it left = the original's (ability_expect.py from
# the field trace's hand-over groups), the field ticks before the battle under emu_fieldtick, the battle under emu_ticks (Pickpocket in
# column 1). Canary FFD_KEY_CANARY=confirm on the set case must fail. Screenshots build/test/t33ab_*.png.
env -u LD_PRELOAD python3 tools/t33_abil.py --write "$OUT" >"$OUT/t33ab_list.txt"
t33ab_run() {  # t33ab_run <case>: its run, emu_ticks on its battle, emu_fieldtick on the field ticks before the battle
local nm envs args
while IFS='|' read -r nm envs args; do
    [[ "$nm" == "$1" ]] || continue
    # shellcheck disable=SC2086
    (if [[ -n "$envs" ]]; then export $envs; fi
     FFD_FIELD_TRACE="$OUT/$nm.ft" FFD_BTL_TRACE="$OUT/$nm.btl" run "$nm" 0 --size 640x400 --mute --scene field --no-encounters $args --replay "$OUT/$nm.txt")
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_ticks.py orig/android/lib/arm64-v8a/libjniproxy.so \
        orig/android/assets/main.obb "$OUT/$nm.btl" >"$OUT/emu_ticks_$nm.log" 2>&1 || true
    if [[ "$nm" != t33ab_jl_* ]]; then
        env -u LD_PRELOAD python3 tools/t33_abil.py --cut "$OUT/$nm.ft" "$OUT/$nm.cut.ft" >/dev/null
        env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_fieldtick.py orig/android/lib/arm64-v8a/libjniproxy.so \
            orig/android/assets/main.obb "$OUT/$nm.cut.ft" >"$OUT/emu_fieldtick_$nm.log" 2>&1 || true
    fi
done <"$OUT/t33ab_list.txt"
}
block t33ab_jl_a
t_t33ab_jl_a() {
local c
for c in t33ab_jl_0 t33ab_jl_1 t33ab_jl_4; do t33ab_run $c; done
env -u LD_PRELOAD PYTHONPATH="$PYLIB" python3 tools/t33_abil.py --check "$OUT" --only t33ab_jl_0,t33ab_jl_1,t33ab_jl_4 || { echo "FAIL t33ab jl a"; step_failed $LINENO; }
:
}
block t33ab_jl_b
t_t33ab_jl_b() {
local c
for c in t33ab_jl_2 t33ab_jl_3; do t33ab_run $c; done
env -u LD_PRELOAD PYTHONPATH="$PYLIB" python3 tools/t33_abil.py --check "$OUT" --only t33ab_jl_2,t33ab_jl_3 || { echo "FAIL t33ab jl b"; step_failed $LINENO; }
:
}
block t33ab_set
t_t33ab_set() {
t33ab_run t33ab_set
t33ab_run t33ab_canary
env -u LD_PRELOAD PYTHONPATH="$PYLIB" python3 tools/t33_abil.py --check "$OUT" --only t33ab_set || { echo "FAIL t33ab set"; step_failed $LINENO; }
env -u LD_PRELOAD PYTHONPATH="$PYLIB" python3 tools/t33_abil.py --check "$OUT" --canary || { echo "FAIL t33ab canary"; step_failed $LINENO; }
:
}
# STEP 4 (Milestone 167, tools/step4_menus.py): the menu functions with the pad only, each visit's result = the original's. FFD_MENU_OPS=1: the
# port logs every action a visit did ("menuop:" lines, the visit's random() state; the R line before the hand-over); tools/parity/ability_expect.py
# replays them on the original from the state the visit opened on (ItemEffect / UseMagic / Equip / UnEquip / EquipTakeOffAll / SetEquipStrong /
# AddItem / SortItem / SwapPartyMember) and the records / bags / gil / party / fixed stats / random() after it must be equal; each case names
# the ops its pad must reach; emu_fieldtick over the whole run. Canaries: FFD_KEY_CANARY=confirm and FFD_MENU_FN_CANARY=sort must fail.
env -u LD_PRELOAD python3 tools/step4_menus.py --write "$OUT" >"$OUT/step4_list.txt"
s4_run() {  # s4_run <case>: its run, emu_fieldtick on its trace
local nm envs args
while IFS='|' read -r nm envs args; do
    [[ "$nm" == "$1" ]] || continue
    # shellcheck disable=SC2086
    (export $envs; FFD_FIELD_TRACE="$OUT/$nm.ft" run "$nm" 0 --size 640x400 --mute --scene field --no-encounters $args --replay "$OUT/$nm.txt")
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_fieldtick.py orig/android/lib/arm64-v8a/libjniproxy.so \
        orig/android/assets/main.obb "$OUT/$nm.ft" >"$OUT/emu_fieldtick_$nm.log" 2>&1 || true
done <"$OUT/step4_list.txt"
}
block step4_a
t_step4_a() {
local c
for c in s4_item s4_equip s4_form; do s4_run $c; done
env -u LD_PRELOAD PYTHONPATH="$PYLIB" python3 tools/step4_menus.py --check "$OUT" --only s4_item,s4_equip,s4_form || { echo "FAIL step4 a"; step_failed $LINENO; }
:
}
# T120 (5) (c) (Milestone 187): every command on members 6-8 by the pad, each visit = the original's (tools/step4_menus.py s4p8_*: a Potion
# on Glaive and Alba, a Megalixir on all 8, Diana casts Cure on Glaive and on herself (refused), Equipment on Glaive + L / R both ways with
# Optimum, the Row page's two swaps and a row) and the Job + Ability pages on Glaive (tools/t33_abil.py t33ab_set8: the set case's three
# visits on member 8, ability_expect.py's lists and records after each = the original's).
block step4_p8
t_step4_p8() {
local c
for c in s4p8_item s4p8_magic s4p8_equip s4p8_form; do s4_run $c; done
env -u LD_PRELOAD PYTHONPATH="$PYLIB" python3 tools/step4_menus.py --check "$OUT" --only s4p8_item,s4p8_magic,s4p8_equip,s4p8_form || { echo "FAIL step4 p8"; step_failed $LINENO; }
t33ab_run t33ab_set8
env -u LD_PRELOAD PYTHONPATH="$PYLIB" python3 tools/t33_abil.py --check "$OUT" --only t33ab_set8 || { echo "FAIL t33ab set8"; step_failed $LINENO; }
:
}
block step4_b
t_step4_b() {
local c
for c in s4_magic s4_small s4_mp s4_canary_key s4_canary_fn; do s4_run $c; done
env -u LD_PRELOAD PYTHONPATH="$PYLIB" python3 tools/step4_menus.py --check "$OUT" --only s4_magic,s4_small,s4_mp || { echo "FAIL step4 b"; step_failed $LINENO; }
env -u LD_PRELOAD PYTHONPATH="$PYLIB" python3 tools/step4_menus.py --check "$OUT" --canary --only s4_canary_key,s4_canary_fn || { echo "FAIL step4 canaries"; step_failed $LINENO; }
:
}
# STEP 4's second part (Milestone 168): THE LIST's OPEN rows -- an item with an event (Tent: the trace's H line, emu_fieldtick runs the
# original's CallItemEvent), a field spell (Teleport from map 600, FFD_DUNGEON_RETURN), the discard dialog's No, the full bag (FullDialog),
# Cure on the party, the empty bag, the Ability / Equipment lists' sort and the top page's Change; the shop's buy / sell and the memory
# edit at the original's prices / UpdateMemoryParam; the keyboard pass (SDL key events through FFD_VPAD's key lines). Canary
# FFD_MENU_FN_CANARY=event (the item's event taken out) must fail.
block step4_c
t_step4_c() {
local c
for c in s4_event s4_teleport s4_tp_nomp s4_dialogs s4_all s4_empty s4_sorts; do s4_run $c; done
env -u LD_PRELOAD PYTHONPATH="$PYLIB" python3 tools/step4_menus.py --check "$OUT" --only s4_event,s4_teleport,s4_tp_nomp,s4_dialogs,s4_all,s4_empty,s4_sorts || { echo "FAIL step4 c"; step_failed $LINENO; }
# (T119 (4), Milestone 196: Teleport without MP refused; canary: its rules over s4_teleport's log (the cast with MP) must fail)
env -u LD_PRELOAD PYTHONPATH="$PYLIB" python3 tools/step4_menus.py --check "$OUT" --only s4_tp_nomp --log-of s4_teleport || { echo "FAIL step4 c: the tp_nomp canary"; step_failed $LINENO; }
:
}
block step4_d
t_step4_d() {
local c
for c in s4_shop s4_memory s4_kb_item s4_kb_equip s4_kb_form s4_canary_ev; do s4_run $c; done
env -u LD_PRELOAD PYTHONPATH="$PYLIB" python3 tools/step4_menus.py --check "$OUT" --only s4_shop,s4_memory,s4_kb_item,s4_kb_equip,s4_kb_form || { echo "FAIL step4 d"; step_failed $LINENO; }
env -u LD_PRELOAD PYTHONPATH="$PYLIB" python3 tools/step4_menus.py --check "$OUT" --canary --only s4_canary_ev || { echo "FAIL step4 d canary"; step_failed $LINENO; }
:
}
# T33 (e) / (f) (2) / (g) (2) (Milestone 164): jobs, spells and abilities given by the story (tools/t33_learn.py). The event dump's 85 events
# with a JOB_CONTROL, MAGIC_CONTROL, ABILITY_CONTROL or PARTY_MERGE line (363 lines): each as event_sweep.py items (a directed item, then
# random states for the lines it did not run), every tick against the original under the emulator (the learned jobs / spells / abilities
# and the member records are part of the compared records); 0 differences; a line not run fails unless it is one of the 6 known (t33_learn.py KNOWN_UNRUN).
# Canary (shard 0): FFD_LEARN_CANARY=1 (the script host drops LearnJob) -> the records differ.
t33l_shard() {  # t33l_shard <i|canary>: (T134 (d), Milestone 196: four shards of the same events, --jobs 4 each, and the canary a block of its own)
local i=$1 d
d="$OUT/t33l_$i"
mkdir -p "$d"
run "t33l_$i/dump" 0 --dump-events "$d/events.txt"
env -u LD_PRELOAD python3 tools/t33_learn.py --cases "$d/events.txt" "$d" || { echo "FAIL t33l cases"; step_failed $LINENO; return; }
if [[ $i == canary ]]; then
    env -u LD_PRELOAD python3 tools/t33_learn.py --trace "$d" --ffd "${BUILD:-build/debug}/ffd" --jobs 2 --canary >"$d/canary.log" 2>&1 &&
        echo "ok   t33l canary (LearnJob dropped) caught: $(env -u LD_PRELOAD tail -1 "$d/canary.log")" ||
        { echo "FAIL t33l canary: $(env -u LD_PRELOAD tail -1 "$d/canary.log")"; step_failed $LINENO; }
    return
fi
env -u LD_PRELOAD python3 tools/t33_learn.py --trace "$d" --ffd "${BUILD:-build/debug}/ffd" --jobs 4 --shard "$i/4" >"$d/trace.log" 2>&1 ||
    { echo "FAIL t33l shard $i"; grep -E "FAIL" "$d/trace.log" | head -5; step_failed $LINENO; }
env -u LD_PRELOAD tail -1 "$d/trace.log"
}
for _i in 0 1 2 3 canary; do
    eval "t_t33l_$_i() { t33l_shard $_i; :; }"
    block t33l_$_i
done
# T33 (e) the Job page after each job event (Milestone 164): the same item, then the pad (Menu, Job, the first member; RB the next), the list
# ("menu: Job page: ... [ ids ] member m") = the original's MenuClass::CreateJobList after the same LearnJob / ForgetJob calls
# (tools/parity/job_list_expect.py); a run with Sol + member 4 (light / dark, T30); screenshots t33l_job_before / after / group.png.
# Canary: FFD_LEARN_CANARY=1 on the first crystal -> the lists differ.
block t33l_job
t_t33l_job() {
local d="$OUT/t33l_job"
mkdir -p "$d"
run "t33l_job/dump" 0 --dump-events "$d/events.txt"
env -u LD_PRELOAD python3 tools/t33_learn.py --cases "$d/events.txt" "$d" || { echo "FAIL t33l cases"; step_failed $LINENO; return; }
env -u LD_PRELOAD python3 tools/t33_learn.py --jobpage "$d" --ffd "${BUILD:-build/debug}/ffd" >"$d/jobpage.log" 2>&1 ||
    { echo "FAIL t33l jobpage"; grep FAIL "$d/jobpage.log" | head -5; step_failed $LINENO; }
env -u LD_PRELOAD tail -1 "$d/jobpage.log"
local np
np=$(grep -oP "job events, \K[0-9]+(?= pages checked)" "$d/jobpage.log")
[[ ${np:-0} -ge 100 ]] || { echo "FAIL t33l jobpage: ${np:-0} pages checked (the gate: 100, M202; 62 in M164)"; step_failed $LINENO; }
env -u LD_PRELOAD python3 tools/t33_learn.py --jobpage "$d" --ffd "${BUILD:-build/debug}/ffd" --canary >"$d/canary.log" 2>&1 &&
    echo "ok   t33l jobpage canary (LearnJob dropped) caught: $(env -u LD_PRELOAD tail -1 "$d/canary.log")" ||
    { echo "FAIL t33l jobpage canary: $(env -u LD_PRELOAD tail -1 "$d/canary.log")"; step_failed $LINENO; }
# (e)'s job change from a story state (Milestone 166): after the first crystal, Warrior through the pad; the records / bags / gil and the
# Ability page = the original's (ability_expect.py); canary FFD_KEY_CANARY=right
env -u LD_PRELOAD python3 tools/t33_learn.py --jobchange "$d" --ffd "${BUILD:-build/debug}/ffd" || { echo "FAIL t33l jobchange"; step_failed $LINENO; }
env -u LD_PRELOAD python3 tools/t33_learn.py --jobchange "$d" --ffd "${BUILD:-build/debug}/ffd" --canary || { echo "FAIL t33l jobchange canary"; step_failed $LINENO; }
:
}
block t33_canary
t_t33_canary() {
local d="$OUT/t33_canary" nm envs args c
mkdir -p "$d"
for c in wrongrow field; do
    env -u LD_PRELOAD python3 tools/t33_cases.py --write "$d" --only t33_c30,t33_c07 >"$d/list.txt"
    while IFS='|' read -r nm envs args; do
        FFD_ROW_CANARY=$c FFD_ROW_LOG=1 FFD_BTL_TRACE="$d/$nm.btl" run "t33_canary/$nm" 0 --size 640x400 --mute --scene field $args --replay "$d/$nm.txt"
    done <"$d/list.txt"
    if [[ $c == wrongrow ]]; then
        env -u LD_PRELOAD python3 tools/t33_cases.py --check "$d" --only t33_c30,t33_c07 --canary wrongrow ||
            { echo "FAIL t33 canary wrongrow: the wrong row was not noticed"; step_failed $LINENO; }
    elif env -u LD_PRELOAD python3 tools/check_row.py "$d/t33_c07.log" >/dev/null 2>&1; then
        echo "FAIL t33 canary field: a list over the field passed check_row"; step_failed $LINENO
    else echo "ok   t33 canary field (the list over the battlefield) caught"; fi
done
# (T33 (c), Milestone 160: the situations' canary -- the Cure pick handed to the next row (Libra) -> t33s_all's expectations fail)
env -u LD_PRELOAD python3 tools/t33_situations.py --write "$d" --only t33s_all >"$d/list_s.txt"
while IFS='|' read -r nm envs args; do
    # shellcheck disable=SC2086
    (export $envs; FFD_ROW_CANARY=wrongrow FFD_ROW_LOG=1 run "t33_canary/$nm" 0 --size 640x400 --mute --scene field $args --replay "$d/$nm.txt")
done <"$d/list_s.txt"
env -u LD_PRELOAD python3 tools/t33_situations.py --check "$d" --only t33s_all --canary wrongrow ||
    { echo "FAIL t33s canary wrongrow: the wrong row was not noticed"; step_failed $LINENO; }
:
}
block effect_pictures battle_cure battle_magic battle
t_effect_pictures() {
# Milestone 97: the effects drawn from the verified MtxEfcCtrl layers (the sprite manager's order), every image with
# its picture, inside its image and mirrored as the verified call stream says; the canary (the renderer drops
# MtxGraphics3D::Flip) must fail that check.
for nm in battle_cure battle_magic battle; do
    grep -qP "battle: effect pictures: [1-9]\d* images in [1-9]\d* frames, 0 without a picture, 0 draw-check mismatches" \
        "$OUT/$nm.log" || { echo "FAIL $nm: effect pictures"; grep "effect pictures" "$OUT/$nm.log"; step_failed $LINENO; }
done
:
}
block battle_efcdraw_canary
t_battle_efcdraw_canary() {
FFD_EFCDRAW_CANARY=1 run battle_efcdraw_canary 0 --scene field --battle 1 --party 0,6 --row 6:1 --magic 1,2,3 --hp 0:20 \
    --replay "$OUT/battle_cure.txt"
grep -qP "battle: effect pictures: .* [1-9]\d* draw-check mismatches" "$OUT/battle_efcdraw_canary.log" &&
    echo "ok   effect draw canary rejected: $(grep -oP "[0-9]+ draw-check mismatches" "$OUT/battle_efcdraw_canary.log")" ||
    { echo "FAIL: the effect draw canary was not rejected"; step_failed $LINENO; }
:
}
block battle_copyanm_canary
t_battle_copyanm_canary() {
# The draw-state canary: SetBtlEnemyParam's CopyAnimeData skipped (the enemy objects keep no animator) must be
# rejected by suite_ticks' draw-state comparison.
FFD_COPYANM_CANARY=1 FFD_BTL_TRACE="$OUT/battle_copyanm_canary.btl" run battle_copyanm_canary 0 --scene field --battle 1 \
    --replay "$OUT/battle_noshot.txt"  # (M204: no screenshots -- block battle alone writes encounter_fx.png etc.)
:
}
block t57c
t_t57c() {
# T57 (c) (Milestone 173): scenario 10's formation 176 (Cocytus) tick by tick on the original (emu_ticks.py) to the battle's end: 0
# mismatches. Its battle script fades "the script's character" while there is none: the original reads NULL there (a phone would crash;
# emu_ticks answers 0 as the port does and names it). Canary: the same battle with the port's palette work off (FFD_PALETTE_CANARY) ->
# emu_ticks must reject it.
local c ok
{ for c in $(seq 60 10 3000); do echo "$c press confirm"; done; echo "3100 quit"; } >"$OUT/t57c.txt"
for c in "" canary; do
    if [[ -n "$c" ]]; then export FFD_PALETTE_CANARY=1; else unset FFD_PALETTE_CANARY; fi  # (set even when empty = on)
    FFD_BTL_TRACE="$OUT/t57c$c.btl" FFD_BTL_SEED=1 run t57c$c 0 --scene field --chapter 10 --battle 176 --mute --replay "$OUT/t57c.txt"
    unset FFD_PALETTE_CANARY
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_ticks.py orig/android/lib/arm64-v8a/libjniproxy.so \
        orig/android/assets/main.obb "$OUT/t57c$c.btl" >"$OUT/emu_t57c$c.log" 2>&1 && ok=1 || ok=0
    if [[ -z "$c" ]]; then
        [[ $ok == 1 ]] && grep -qP "^emu_ticks: [1-9]\d{2,} steps compared, .* 0 mismatches" "$OUT/emu_t57c.log" && grep -q "the original read NULL" "$OUT/emu_t57c.log" &&
            echo "ok   t57c: $(tail -1 "$OUT/emu_t57c.log")" || { echo "FAIL t57c: formation 176 on the original"; tail -4 "$OUT/emu_t57c.log"; step_failed $LINENO; }
    else
        [[ $ok == 0 ]] && echo "ok   t57c canary rejected" || { echo "FAIL t57c canary passed"; step_failed $LINENO; }
    fi
done
:
}
block battle_palette_canary
t_battle_palette_canary() {
FFD_PALETTE_CANARY=1 FFD_BTL_TRACE="$OUT/battle_palette_canary.btl" run battle_palette_canary 0 --scene field --battle 1 \
    --replay "$OUT/battle_noshot.txt"  # (M204: no screenshots -- block battle alone writes encounter_fx.png etc.)
:
}
block battle_speed
t_battle_speed() {
# Milestone 95 (CLAUDE.md TOP PRIORITY items 3 / 4): the ATB per battle speed setting 1..6 (config.ini battle_speed,
# GameClass+0x1a150 = setting - 1 as MenuClass::ConfigFunc @ 0x401618 stores button 0x1bd + k), formation 1 traced
# (FFD_BTL_TRACE) for suite_ticks, which runs the same battles on the original under unicorn; the effect-step canary
# (FFD_EFC_STEP_CANARY: effects stepped twice a tick) must be rejected there. The field chara animators of map 505
# (FFD_FIELD_ANM_TRACE; the animator-step canary FFD_ANM_STEP_CANARY) likewise.
for sp in 1 2 3 4 5 6; do
    mkdir -p "$OUT/speed$sp" && printf 'battle_speed = %d\n' "$sp" >"$OUT/speed$sp/config.ini"
    FFD_SAVE_DIR="$PWD/$OUT/speed$sp" FFD_BTL_TRACE="$OUT/battle_speed$sp.btl" run battle_speed$sp 0 --scene field --battle 1 \
        --replay "$OUT/battle_noshot.txt"  # (M204: no screenshots -- block battle alone writes encounter_fx.png etc.)
done
:
}
block battle_efc_canary
t_battle_efc_canary() {
FFD_EFC_STEP_CANARY=1 FFD_BTL_TRACE="$OUT/battle_efc_canary.btl" run battle_efc_canary 0 --scene field --battle 1 \
    --replay "$OUT/battle_noshot.txt"  # (M204: no screenshots -- block battle alone writes encounter_fx.png etc.)
:
}
block field_anm
t_field_anm() {
FFD_FIELD_ANM_TRACE="$OUT/field_anm.anm" run field_anm 0 --scene field --map 505 --no-encounters --mute --auto-quit 600
:
}
block field_anm_canary
t_field_anm_canary() {
FFD_ANM_STEP_CANARY=1 FFD_FIELD_ANM_TRACE="$OUT/field_anm_canary.anm" run field_anm_canary 0 --scene field --map 505 \
    --no-encounters --mute --auto-quit 600
:
}
block battle_row_check battle_row
t_battle_row_check() {
for want in "battle: party Diana LV 1 HP 38/38 atk 8 def 2 agi 10 acc 90, back row, MP 25/25" "battle: end (victory)"; do
    grep -qF "$want" "$OUT/battle_row.log" || { echo "FAIL battle_row: missing '$want'"; step_failed $LINENO; }
done
# Goblin atk 10 vs def 5: at most (10 + 5 - 5) / 2 = 5 on the back row.
awk '/^battle: Goblin -> Diana: [0-9]+/{split($5,a," "); if (a[1]+0 > 5) bad=1} END{exit bad}' "$OUT/battle_row.log" ||
    { echo "FAIL battle_row: back-row damage not halved"; grep -- "-> Diana" "$OUT/battle_row.log"; step_failed $LINENO; }
:
}

# 5k. Party growth (Milestone 31): formation 10 with Aigis + Diana. Victory
#     runs the VERIFIED AddExp / LevelUp (GameClass @ 0x3e6930 / 0x3e6828,
#     emu_growth): Diana LV1 -> LV2 (57 EXP each), SetJobStatus's new HP / MP
#     maximums, current HP kept (no refill).
# (Milestone 57: the HP left comes from the live BattleMain flow; Milestone 63: with the monsters' real
# scripts, 133.)
# (Milestone 56: the confirms start at 70 so Diana survives InitBtl's opening gauges, original Rand order.)
{ for f in $(seq 70 20 3000); do echo "$f press confirm"; done; echo "3000 quit"; } >"$OUT/growth.txt"
block growth
t_growth() {
# (Milestone 95: the HP left are the original's: suite_ticks replays this battle on the original under unicorn and
# every step equals. Before, the fusion rolls were missing (CheckInvokeFusion a stub) and the monsters' logic boxes came
# from the i-mode art / the wrong table index, which moved CheckEnemyPosition's rows: 133 / 29 were the port's own.)
FFD_BTL_TRACE="$OUT/growth.btl" run growth 0 --scene field --battle 10 --party 1,6 --row 6:1 --replay "$OUT/growth.txt"
for want in "battle: victory, 114 EXP (57 each), 62 gil, 0 JP" "battle: Diana reaches level 2 (from 1)" \
            "battle: Diana LV 2 EXP 57 HP 34/45 MP 25/27" "battle: Aigis LV 10 EXP 1612 HP 113/161 MP 49/49" \
            "battle: model 5 at (134, 88) box 96x132" "battle: model 8 at (233, 217) box 96x104"; do
    grep -qF "$want" "$OUT/growth.log" || { echo "FAIL growth: missing '$want'"; step_failed $LINENO; }
done
:
}

# 5a-passive. Passive abilities (SetMemberEquipStatus -> SetMemberPassiveAbility,
#     member_ability.cpp): the set slots ReadStartData fills and the Counter
#     rate they give, as the emulated boot roster has them.
printf '200 quit\n' >"$OUT/passive.txt"
block passive
t_passive() {
run passive 0 --scene field --battle 1 --party 0,1,6,7 --row 6:1 --mute --replay "$OUT/passive.txt"
for want in "battle: party Sol LV 3 .*counter 50%, slots 4 \[5 0 0 0 0 0\]" \
            "battle: party Aigis LV 10 .*counter 0%, slots 4 \[49 -1 67 0 0 0\]" \
            "battle: party Diana LV 1 .*counter 0%, slots 4 \[19 -1 0 0 0 0\]" \
            "battle: party Glaive LV 3 .*counter 0%, slots 4 \[8 0 0 0 0 0\]"; do
    grep -qE "$want" "$OUT/passive.log" || { echo "FAIL passive: missing '$want'"; grep "battle: party" "$OUT/passive.log"; step_failed $LINENO; }
done
:
}
block commands
t_commands() {
# Milestone 30: the command windows are SetBtlPlayerAbility's lists
# (battle_core.cpp, emu_btlcmd) over SetMemberCommandAbility's +0x414.
{ for f in $(seq 60 20 1800); do echo "$f press confirm"; done; printf '1800 quit\n'; } >"$OUT/commands.txt"
# (Milestone 56: formation 10, four monsters, so Glaive's turn comes before the victory.)
run commands 0 --scene field --battle 10 --party 0,1,6,7 --row 6:1 --mute --replay "$OUT/commands.txt"
for want in "battle: commands of Diana: [1 Attack] [6 White Magic] [2 Item] [3 Defend] [4 Change]" \
            "battle: commands of Glaive: [1 Attack] [32 Focus] [2 Item] [3 Defend] [4 Change]"; do
    grep -qF "$want" "$OUT/commands.log" || { echo "FAIL commands: missing '$want'"; grep "battle: commands" "$OUT/commands.log" || true; step_failed $LINENO; }
done
:
}
block menu
t_menu() {
# 5a''''. In-game menu: Menu (gamepad Y) on the field opens the MenuClass top
#         page (party panel, 2 x 5 command grid, Time / Gil, Change / Back)
#         instead of returning to the title; Status and Config (battle mode
#         Active / Wait) open; Cancel closes back to the field.
printf '%s\n' '50 press menu' '70 screenshot build/test/menu.png' '80 press down' '85 press down' '90 press down' \
    '100 press confirm' '110 press confirm' '120 screenshot build/test/menu_status.png' '130 press cancel' \
    '150 press down' '155 press down' '160 press confirm' '170 screenshot build/test/menu_config.png' \
    '180 press confirm' '190 press cancel' '200 press cancel' '220 quit' | late >"$OUT/menu.txt"
# (Milestone 110: Status is the verified MenuClass::StatusFunc: one Cancel leaves it for the commands, as in the original.)
# (Milestone 138: the places / i-mode boxes of the top page and Status: block imode_look)
FFD_MENU_PLACE=1 FFD_IMODE_BOX_LOG=1 run menu 0 --scene field --replay "$OUT/menu.txt"
for want in "menu: open (1 members, 0 gil)" "menu: Status page: Sol" "config: open" "config: close" "menu: close" "frames: 235, ticks: 117, scene: Field"; do
    grep -qF "$want" "$OUT/menu.log" || { echo "FAIL menu: missing '$want'"; step_failed $LINENO; }
done
:
}
block minimap
t_minimap() {

# 5a'''''. World-map HUD and airship sky: the mini map (CreateMiniMapImage:
#          terrain greys from field_constant, green player, yellow towns) top
#          right; with the airship's flat tilt (--oblique 80) DrawFar's sky
#          (feimg3_0 gradient + feimg4_0 clouds) shows above the far clip.
run minimap 0 --scene field --auto-quit 120 --screenshot build/test/minimap.png
:
}
# T2 (Milestone 125): the day, the night and the sunset sky while the view tilts from 40 to 70, without clouds: no line between sky and haze, the picture's
# rows where they must be, the map's own fog colour (check_sky.py).
sky_run() {  # name, chapter, picture, fog word, size, ticks between two pictures
    local f g="$OUT/sky_shots"
    mkdir -p "$g"; rm -f "$g/$1".*
    for f in $(seq 28 "$6" 200); do echo "$f screenshot $g/$1.$f.png"; done >"$g/$1.txt"; echo "202 quit" >>"$g/$1.txt"
    FFD_SKY_LOG=1 FFD_SKY_EMPTY=1 FFD_TILT_TICKS=90 run "sky_$1" 0 --imode-art --scene field --chapter "$2" --map 1 --oblique 70 --no-encounters --mute --windowed \
        --size "$5" --replay "$g/$1.txt"
    (export -n LD_PRELOAD; python3 tools/imode_art/check_sky.py "$OUT/sky_$1.log" "assets/imode_extract/sprites/field_effects/Postgame/003_0$3.png" "$4" 4) >"$g/$1.log"
}
sky_sizes() {  # name, chapter, picture, fog word
    local s n sizes="640x384 1280x720 1120x480 480x900 1920x1080"
    [[ ${FAST:-0} == 1 ]] || sizes+=" 1366x768 1280x800 2560x1440 3440x1440 3840x2160 5120x1440"
    for s in $sizes; do
        n=43; [[ $s == 640x384 || $s == 1280x720 ]] && n=8
        sky_run "$1_$s" "$2" "$3" "$4" "$s" $n || { echo "FAIL sky $1 $s"; step_failed $LINENO; }
        env -u LD_PRELOAD tail -4 "$OUT/sky_shots/$1_$s.log"
    done
}
block sky_day
t_sky_day() { sky_sizes day 1 0 c0d0ffff; : ; }
block sky_night
t_sky_night() { sky_sizes night 3 1 ff588179; : ; }
block sky_sunset
t_sky_sunset() { sky_sizes sunset 11 2 ffffae88; : ; }
block sky
t_sky() {
FFD_SKY_EMPTY=1 run sky 0 --scene field --oblique 80 --auto-quit 120 --screenshot build/test/sky.png
run sky_android 0 --android-art --scene field --oblique 80 --auto-quit 120 --screenshot build/test/sky_android.png
# T2 (Milestone 125), the canaries: the 12-row gradient before; the default haze on the sunset map (P5).
FFD_SKY_CANARY=1 sky_run canary 1 0 c0d0ffff 640x384 43 && { echo "FAIL sky canary: the old gradient passed"; step_failed $LINENO; }
grep -q "a step of" "$OUT/sky_shots/canary.log" || { echo "FAIL sky canary: no step named"; step_failed $LINENO; }
FFD_FOG_CANARY=1 sky_run fog_canary 11 2 ffffae88 640x384 43 && { echo "FAIL sky: the default haze on the sunset map passed (P5)"; step_failed $LINENO; }
grep -q "in the last row over the ground" "$OUT/sky_shots/fog_canary.log" || { echo "FAIL sky fog canary: no haze colour named"; step_failed $LINENO; }
:
}

block opening_ops opening
t_opening_ops() {
# Every opcode the opening runs is reconstructed (no skipped ones).
! grep -q "not reconstructed" "$OUT/opening.log" ||
    { echo "FAIL opening: unimplemented opcodes"; grep "not reconstructed" "$OUT/opening.log"; step_failed $LINENO; }
:
}

# 5a'. YES_NO branching (map 505 inn, event 9 "Would you like to rest?"):
#      Yes runs the rest (hero action, fade, RECOVER, inn jingle); No ends.
#      Line counts are per event run (EventSystem::Context::lines_run).
printf '40 screenshot build/test/yes_no.png\n60 press confirm\n1200 quit\n' >"$OUT/yes.txt"
block yes_no_yes
t_yes_no_yes() {
FFD_AUDIO_TRACE="$OUT/inn.aud" run yes_no_yes 0 --scene field --map 505 --start-event 9 --replay "$OUT/yes.txt"
# B3 (Milestone 107): the inn's jingle takes the tune's channel and the tune comes back; every tick the mixer plays exactly
# what the verified SoundCtrlClass ordered (state, file, volume).
# (M148, B3's follow-up: the mixed samples of each channel too -- silent while stopped, sounding while played.)
env -u LD_PRELOAD python3 tools/parity/check_audio_trace.py "$OUT/inn.aud" --jingle snd1_3.dat --then snd0_18.dat >"$OUT/inn.audcheck" &&
    grep -qE "mixed sound checked on [0-9]+ channel ticks \([1-9][0-9]* with sound\)" "$OUT/inn.audcheck" && env -u LD_PRELOAD tail -1 "$OUT/inn.audcheck" ||
    { echo "FAIL audio trace: inn"; cat "$OUT/inn.audcheck"; step_failed $LINENO; }
:
}
# (M148, T19: the PC folder holds only tools/win/pc_files.txt. The removal test: the same runs -- the title, a town with the menu open, a
#  dungeon, the world map, a battle in i-mode art and in --android-art, the Classic transition, scenario 10's first map -- from a folder
#  of only the listed files (symlinks, folder_clean.py --tree) give the same pictures and the same game log lines as from the repo;
#  canary: the same folder without one needed picture (the Goblin's battle sprite imode_battle/mon0_0.png) -> a picture differs.)
# ---- Milestone 221 (PHASE3.md): THE LANGUAGES ------------------------------------------------------------------------------------------
# ENGLISH IS LOCKED: the pad crawler's routes, title, story, credits, Settings, battles on this build and on the read-only export of commit
# b954a43 (tools/lang/lang_run.py; its frames are kept in build/scratch/english_base/build/hashes): every English frame the same pixels, only
# the Settings tab with the Language row may differ. Canary: one pixel of one glyph.
for _i in 0 1 2 3; do
    block english_lock_$_i
    eval "t_english_lock_$_i() {
    env -u LD_PRELOAD python3 tools/lang/lang_run.py lock \"\$OUT/english_$_i\" --built --shard $_i/4 --jobs 3 >\"\$OUT/english_lock_$_i.check\" 2>&1 ||
        { echo 'FAIL english lock ($_i)'; step_failed english_lock_$_i; }
    cat \"\$OUT/english_lock_$_i.check\"
    }"
done
block english_lock
t_english_lock() {
if env -u LD_PRELOAD python3 tools/lang/lang_run.py lock "$OUT/english_canary" --built --only l_title,menu_0_1,battle_cmd --jobs 3 --canary >"$OUT/english_lock_canary.check" 2>&1; then
    echo "FAIL english lock: the canary (one pixel of one glyph) passed"; step_failed $LINENO
else
    [[ $(grep -c "^english lock: FAIL .*exit 0 / 0, [1-9]" "$OUT/english_lock_canary.check") -eq 3 ]] && echo "ok   english lock canary (one pixel of one glyph) found in 3 of 3 runs" ||
        { echo "FAIL english lock canary"; cat "$OUT/english_lock_canary.check"; step_failed $LINENO; }
fi
}
# A language's pages: TEXT ROOM, a glyph for every character, every text of the port translated, over the same runs (0 = Japanese).
for _i in 0 1 2 3; do
    block lang_ja_$_i
    eval "t_lang_ja_$_i() {
    env -u LD_PRELOAD python3 tools/lang/lang_run.py fit 0 \"\$OUT/lang_ja_$_i\" --built --shard $_i/4 --jobs 3 >\"\$OUT/lang_ja_$_i.check\" 2>&1 ||
        { echo 'FAIL lang_ja ($_i)'; step_failed lang_ja_$_i; }
    cat \"\$OUT/lang_ja_$_i.check\"
    }"
done
# (French, Milestone 222)
for _i in 0 1 2 3; do
    block lang_fr_$_i
    eval "t_lang_fr_$_i() {
    env -u LD_PRELOAD python3 tools/lang/lang_run.py fit 2 \"\$OUT/lang_fr_$_i\" --built --shard $_i/4 --jobs 3 >\"\$OUT/lang_fr_$_i.check\" 2>&1 ||
        { echo 'FAIL lang_fr ($_i)'; step_failed lang_fr_$_i; }
    cat \"\$OUT/lang_fr_$_i.check\"
    }"
done
block lang_texts_fr
t_lang_texts_fr() {
local c n
env -u LD_PRELOAD python3 tools/lang/check_texts.py fr || step_failed "lang_texts fr"
env -u LD_PRELOAD python3 tools/lang/check_texts.py fr --canary >"$OUT/lang_texts_fr_canary.log" && { echo "FAIL lang_texts fr: the canary passed"; step_failed $LINENO; }
env -u LD_PRELOAD python3 tools/lang/make_font.py fr --check || step_failed "lang_texts_fr make_font"
for c in glyph wide; do  # (the e acute taken out; widened)
    env -u LD_PRELOAD python3 tools/lang/lang_run.py fit 2 "$OUT/lang_fr_canary_$c" --built --only menu_0_1,shop,battle_cmd_1,l_set_field,menu_3_0 --jobs 2 --canary $c >"$OUT/lang_fr_canary_$c.check" 2>&1 &&
        { echo "FAIL lang_fr: the canary $c passed"; step_failed $LINENO; continue; }
    [[ $c == glyph ]] && n=$(grep -c "text check: no glyph U+00E9" "$OUT/lang_fr_canary_$c.check") || n=$(grep -cE "FAIL [a-z]+ (room|touch|gap)" "$OUT/lang_fr_canary_$c.check")
    [[ $n -ge 1 ]] && echo "ok   lang_fr canary $c found" || { echo "FAIL lang_fr canary $c"; cat "$OUT/lang_fr_canary_$c.check"; step_failed $LINENO; }
done
:
}
block lang_texts
t_lang_texts() {
local c n
env -u LD_PRELOAD python3 tools/lang/check_texts.py ja || step_failed "lang_texts ja"
env -u LD_PRELOAD python3 tools/lang/check_texts.py ja --canary >"$OUT/lang_texts_canary.log" && { echo "FAIL lang_texts: the canary passed"; step_failed $LINENO; }
env -u LD_PRELOAD python3 tools/lang/check_texts.py ja --canary-loose >"$OUT/lang_texts_loose.log" && { echo "FAIL lang_texts: the canary (a sentence without Tr) passed"; step_failed $LINENO; }
if [[ -d build/scratch/fonts/fusion/10 ]]; then env -u LD_PRELOAD python3 tools/lang/make_font.py ja --check || step_failed "lang_texts make_font"; fi
for c in glyph wide; do  # (a glyph taken out; a character widened)
    env -u LD_PRELOAD python3 tools/lang/lang_run.py fit 0 "$OUT/lang_canary_$c" --built --only menu_0_1,shop,battle_cmd_1,l_talk --jobs 2 --canary $c >"$OUT/lang_canary_$c.check" 2>&1 &&
        { echo "FAIL lang_ja: the canary $c passed"; step_failed $LINENO; continue; }
    [[ $c == glyph ]] && n=$(grep -c "text check: no glyph U+306E" "$OUT/lang_canary_$c.check") || n=$(grep -cE "FAIL [a-z]+ (room|touch|gap)" "$OUT/lang_canary_$c.check")
    [[ $n -ge 1 ]] && echo "ok   lang_ja canary $c found" || { echo "FAIL lang_ja canary $c"; cat "$OUT/lang_canary_$c.check"; step_failed $LINENO; }
done
:
}
# The Language row in the game: English -> Japanese in the middle of a game (every open text at once, a typed name stays), a save, the load from
# the title in Japanese, back to English and a load of the Japanese save (the default names are the language's again); config.ini; the title's
# Settings (the logo's effect 0x47 / 0x4b at once); a broken word in config.ini = English.
LANG_TAB='110 press down
120 press down
130 press down
140 press down
150 press down
165 press confirm
200 press r
210 press r
220 press r
240 press up
250 press up
260 press up
270 press up'
{ printf '40 press menu\n%s\n' "$LANG_TAB"; printf '%s\n' '290 press right' '310 screenshot build/test/lang_settings_ja.png' '330 press cancel' '370 screenshot build/test/lang_menu_ja.png' '380 press down' \
    '390 press down' '400 press confirm' '430 press confirm' '460 press confirm' '490 press confirm' '520 press cancel' '560 press cancel' '620 quit'; } >"$OUT/lang_switch.txt"
printf '%s\n' '520 press start' '580 press down' '610 press confirm' '680 press confirm' '750 press confirm' '800 press confirm' '1040 press menu' '1110 screenshot build/test/lang_load_ja.png' '1150 quit' >"$OUT/lang_load_ja.txt"
printf '%s\n' '340 press start' '400 press down' '430 press confirm' '500 press confirm' '570 press confirm' '620 press confirm' '860 press menu' '930 screenshot build/test/lang_load_en.png' '970 quit' >"$OUT/lang_load_en.txt"
printf '%s\n' '340 press start' '420 press up' '450 press confirm' '480 press r' '490 press r' '500 press r' '510 press up' '520 press up' '530 press up' '540 press up' '560 press right' \
    '600 press left' '620 press right' '640 press cancel' '680 screenshot build/test/lang_title_ja.png' '700 quit' >"$OUT/lang_title.txt"
# (French, Milestone 222: two steps right; the page of accents of the name entry is lang_fr_*'s)
sed -e 's/^290 press right/290 press right\n298 press right/' -e 's/_ja\.png/_fr.png/' "$OUT/lang_switch.txt" >"$OUT/lang_switch_fr.txt"
sed 's/_en\.png/_fr.png/' "$OUT/lang_load_en.txt" >"$OUT/lang_load_fr.txt"
block lang_switch_fr
t_lang_switch_fr() {
local d="$OUT/lang_switch_fr_save" w
drawn() { local l=$1; shift; for w in "$@"; do grep -qxF "drawn: $w" "$l" || { echo "FAIL lang_switch_fr: '$w' not drawn in $(basename "$l")"; step_failed lang_switch_fr; }; done; }
rm -rf "$d"; mkdir -p "$d"
FFD_ORIGINAL= FFD_TEXT_LOG=1 FFD_SAVE_DIR="$PWD/$d" run lang_switch_fr 0 --scene field --no-encounters --mute --party 0,6,1,7 --name 1:Rex --replay "$OUT/lang_switch_fr.txt"
drawn "$OUT/lang_switch_fr.log" Sol Rex Language Langue "Français" "Réglages" "Sauvegarde réussie."
grep -qxF "language = french" "$d/config.ini" || { echo "FAIL lang_switch_fr: config.ini"; step_failed $LINENO; }
FFD_ORIGINAL= FFD_TEXT_LOG=1 FFD_SAVE_DIR="$PWD/$d" run lang_load_fr 0 --no-encounters --mute --replay "$OUT/lang_load_fr.txt"
drawn "$OUT/lang_load_fr.log" "Nouvelle partie" "Charger" "Continuer" Rex Formation "Équipement"
grep -q "logo effect 75: made" "$OUT/lang_load_fr.log" || { echo "FAIL lang_switch_fr: not effect 0x4b"; step_failed $LINENO; }
grep -qxE "drawn: (Load Game|Row|Equipment)" "$OUT/lang_load_fr.log" && { echo "FAIL lang_switch_fr: English texts in French"; step_failed $LINENO; }
:
}
block lang_switch
t_lang_switch() {
local d="$OUT/lang_switch_save" w
drawn() { local l=$1; shift; for w in "$@"; do grep -qxF "drawn: $w" "$l" || { echo "FAIL lang_switch: '$w' not drawn in $(basename "$l")"; step_failed lang_switch; }; done; }
rm -rf "$d" "$d"_*; mkdir -p "$d" "$d"_broken "$d"_title
FFD_ORIGINAL= FFD_TEXT_LOG=1 FFD_SAVE_DIR="$PWD/$d" run lang_switch 0 --scene field --no-encounters --mute --party 0,6,1,7 --name 1:Rex --replay "$OUT/lang_switch.txt"
drawn "$OUT/lang_switch.log" Sol Rex Language "ソール" "ディアナ" "コンフィグ" "言語" "セーブが完了しました"
grep -qxF "language = japanese" "$d/config.ini" || { echo "FAIL lang_switch: config.ini"; step_failed $LINENO; }
FFD_ORIGINAL= FFD_TEXT_LOG=1 FFD_SAVE_DIR="$PWD/$d" run lang_load_ja 0 --no-encounters --mute --replay "$OUT/lang_load_ja.txt"
drawn "$OUT/lang_load_ja.log" "ロードゲーム" "ソール" Rex "グレイブ" "隊列"
grep -q "logo effect 71: made" "$OUT/lang_load_ja.log" || { echo "FAIL lang_switch: not the Japanese title"; step_failed $LINENO; }
grep -qxE "drawn: (Sol|Glaive|Load Game|Row)" "$OUT/lang_load_ja.log" && { echo "FAIL lang_switch: English texts in Japanese"; step_failed $LINENO; }
sed -i 's/^language = .*/language = english/' "$d/config.ini"
FFD_ORIGINAL= FFD_TEXT_LOG=1 FFD_SAVE_DIR="$PWD/$d" run lang_load_en 0 --no-encounters --mute --replay "$OUT/lang_load_en.txt"
drawn "$OUT/lang_load_en.log" "Load Game" Sol Rex Glaive Row
grep -qxE "drawn: (ソール|グレイブ|ディアナ)" "$OUT/lang_load_en.log" && { echo "FAIL lang_switch: Japanese default names in English"; step_failed $LINENO; }
printf 'language = klingon\n' >"$d"_broken/config.ini
FFD_ORIGINAL= FFD_TEXT_LOG=1 FFD_SAVE_DIR="$PWD/${d}_broken" run lang_broken 0 --mute --auto-quit 400
grep -q "system messages, language 1$" "$OUT/lang_broken.log" || { echo "FAIL lang_switch: a broken word is not English"; step_failed $LINENO; }
FFD_ORIGINAL= FFD_TEXT_LOG=1 FFD_SAVE_DIR="$PWD/${d}_title" run lang_title 0 --mute --replay "$OUT/lang_title.txt"
drawn "$OUT/lang_title.log" "New Game" "ニューゲーム" "設定"
[[ "$(grep -oE "logo effect [0-9]+" "$OUT/lang_title.log" | tr '\n' ' ')" == "logo effect 75 logo effect 71 logo effect 75 logo effect 71 " ]] ||
    { echo "FAIL lang_switch: the title's logo"; grep "logo effect" "$OUT/lang_title.log"; step_failed $LINENO; }
:
}
# ENGLISH AFTER THE OTHER LANGUAGES (Milestone 224, tools/lang/tour.py): through all six languages and back, in an open game and on the title: every
# frame after it is that of the run that never left English. Canary: the way back one step short.
block lang_tour
t_lang_tour() {
env -u LD_PRELOAD python3 tools/lang/tour.py "$OUT/lang_tour" --built || step_failed $LINENO
if env -u LD_PRELOAD python3 tools/lang/tour.py "$OUT/lang_tour_canary" --built --canary >"$OUT/lang_tour_canary.log" 2>&1; then echo "FAIL lang_tour: the canary passed"; step_failed $LINENO
else [[ $(grep -cE "^FAIL: tour .* [1-9][0-9]* differ .*exit 0 / 0" "$OUT/lang_tour_canary.log") -eq 3 ]] && echo "ok   lang_tour canary found" ||
    { echo "FAIL lang_tour canary"; cat "$OUT/lang_tour_canary.log"; step_failed $LINENO; }; fi
:
}
# JAPANESE'S OWN PICTURES (tools/lang/art_check.py): the title, the 13 chapter cards, i-mode's miss / stun words and the headings of the ability lists,
# each drawn in a Japanese run and in no English one; English's own in the English run only. Canary: the headings' language swapped.
block ja_art
t_ja_art() {
local py=(env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/lang/art_check.py) l
for l in 0 1; do "${py[@]}" $l "$OUT/ja_art_$l" --jobs 4 2>&1 || step_failed "ja_art $l"; done
if "${py[@]}" 1 "$OUT/ja_art_canary" --jobs 4 --canary >"$OUT/ja_art_canary.log" 2>&1; then echo "FAIL ja_art: the canary passed"; step_failed $LINENO
else grep -q "another language's picture drawn: icon_all" "$OUT/ja_art_canary.log" && echo "ok   ja_art canary found" || { echo "FAIL ja_art canary"; tail -3 "$OUT/ja_art_canary.log"; step_failed $LINENO; }; fi
}
# FRENCH'S HP+ ICON (0xb4 = sysimg0 144 64, Regen's mark instead of 0x7a): t141's directed marks in French. Canary: the same run in English.
block lang_battle_fr
t_lang_battle_fr() {
local l
echo '1000 quit' >"$OUT/lang_battle.txt"
for l in 2 1; do
    FFD_LANGUAGE=$l FFD_ORIGINAL= FFD_BTL_ACTWORD="$T141_A" FFD_SYSCELL_LOG=1 FFD_ROW_LOG=1 FFD_BATTLE_AT=30 run lang_battle_$l 0 $T141_ARGS --replay "$OUT/lang_battle.txt" >/dev/null
done
# shellcheck disable=SC2086
env -u LD_PRELOAD python3 tools/check_t141.py "$OUT/lang_battle_2.log" ${T141_ROWS_A/b122/b180} || { echo "FAIL lang_battle_fr"; step_failed $LINENO; }
grep -q "syscell: sysimg0 144 64 15 15 android" "$OUT/lang_battle_2.log" || { echo "FAIL lang_battle_fr: HP+ not drawn"; step_failed $LINENO; }
# shellcheck disable=SC2086
if grep -q "syscell: sysimg0 144 64" "$OUT/lang_battle_1.log" || env -u LD_PRELOAD python3 tools/check_t141.py "$OUT/lang_battle_1.log" ${T141_ROWS_A/b122/b180} >/dev/null; then
    echo "FAIL lang_battle_fr: the canary (English) passed"; step_failed $LINENO; else echo "ok   lang_battle_fr canary (English) found"; fi
}
# FRENCH'S OWN PICTURES (Milestone 222): its 13 cards, FIN, the MISS / STUN words; the title is English's. The HP+ icon 0xb4: block lang_battle_fr.
block fr_art
t_fr_art() {
local py=(env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/lang/art_check.py)
"${py[@]}" 2 "$OUT/fr_art" --jobs 4 2>&1 || step_failed "fr_art"
if "${py[@]}" 2 "$OUT/fr_art_canary" --jobs 4 --canary >"$OUT/fr_art_canary.log" 2>&1; then echo "FAIL fr_art: the canary passed"; step_failed $LINENO
else grep -q "another language's picture drawn: icon_all" "$OUT/fr_art_canary.log" && echo "ok   fr_art canary found" || { echo "FAIL fr_art canary"; tail -3 "$OUT/fr_art_canary.log"; step_failed $LINENO; }; fi
}
# Simplified Chinese, Traditional Chinese, Korean (Milestone 223): as French's blocks. A language: <name> <index> <the character of the canaries> <its config.ini word>.
lang_texts_block() {  # <name> <index> <U+....>: the texts, the font, the canaries glyph (that character taken out) and wide (widened)
    local l=$1 i=$2 u=$3 c n
    env -u LD_PRELOAD python3 tools/lang/check_texts.py $l || step_failed "lang_texts $l"
    env -u LD_PRELOAD python3 tools/lang/check_texts.py $l --canary >"$OUT/lang_texts_${l}_canary.log" && { echo "FAIL lang_texts $l: the canary passed"; step_failed $LINENO; }
    if [[ -d build/scratch/fonts/fusion/10 ]]; then env -u LD_PRELOAD python3 tools/lang/make_font.py $l --check || step_failed "lang_texts_$l make_font"; fi
    for c in glyph wide; do
        env -u LD_PRELOAD python3 tools/lang/lang_run.py fit $i "$OUT/lang_${l}_canary_$c" --built --only menu_0_1,shop,battle_cmd_1,l_talk,l_set_help --jobs 2 --canary $c >"$OUT/lang_${l}_canary_$c.check" 2>&1 &&
            { echo "FAIL lang_$l: the canary $c passed"; step_failed $LINENO; continue; }
        [[ $c == glyph ]] && n=$(grep -c "text check: no glyph $u" "$OUT/lang_${l}_canary_$c.check") || n=$(grep -cE "FAIL [a-z]+ (room|touch|gap)" "$OUT/lang_${l}_canary_$c.check")
        [[ $n -ge 1 ]] && echo "ok   lang_$l canary $c found" || { echo "FAIL lang_$l canary $c"; cat "$OUT/lang_${l}_canary_$c.check"; step_failed $LINENO; }
    done
}
lang_events_block() {  # <name> <index>
    local l=$1 i=$2 k=() x
    while read -r x; do [[ $x == \#* || -z $x ]] || k+=(--key "$x"); done <tools/lang/lang_events.txt
    local py=(env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" FFD_LANGUAGE=$i python3 tools/parity/event_sweep.py trace --ffd build/lang/ffd --jobs 4 --chunk 4)
    "${py[@]}" --out "$OUT/lang_events_$l" "${k[@]}" >"$OUT/lang_events_$l.log" 2>&1 || { echo "FAIL lang_events_$l"; awk '$3 > 0' "$OUT/lang_events_$l/report.txt" | cut -c1-300 | head -5; tail -3 "$OUT/lang_events_$l.log"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/lang_events_$l.log"
    [[ $(grep -oE "[0-9]+ items," "$OUT/lang_events_$l.log" | tail -1) == "$((${#k[@]} / 2)) items," ]] || { echo "FAIL lang_events_$l: not every event ran"; step_failed $LINENO; }
    if EMU_LANGUAGE=0 "${py[@]}" --out "$OUT/lang_events_${l}_canary" --key 0:1603:2 >"$OUT/lang_events_${l}_canary.log" 2>&1; then echo "FAIL lang_events_$l: the canary passed"; step_failed $LINENO
    else echo "ok   lang_events_$l canary (the original in Japanese) found"; fi
}
lang_art_block() {  # <name> <index>
    local l=$1 py=(env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/lang/art_check.py $2)
    "${py[@]}" "$OUT/${l}_art" --jobs 4 2>&1 || step_failed "${l}_art"
    if "${py[@]}" "$OUT/${l}_art_canary" --jobs 4 --canary >"$OUT/${l}_art_canary.log" 2>&1; then echo "FAIL ${l}_art: the canary passed"; step_failed $LINENO
    else grep -q "another language's picture drawn: icon_all" "$OUT/${l}_art_canary.log" && echo "ok   ${l}_art canary found" || { echo "FAIL ${l}_art canary"; tail -3 "$OUT/${l}_art_canary.log"; step_failed $LINENO; }; fi
}
lang_switch_block() {  # <name> <config.ini's word> <words drawn after the switch> -- <words drawn after the load>: the change in the middle of a game, a save, the load
    local l=$1 word=$2 w; shift 2
    local d="$OUT/lang_switch_${l}_save" log="$OUT/lang_switch_$l.log"
    rm -rf "$d"; mkdir -p "$d"
    FFD_ORIGINAL= FFD_TEXT_LOG=1 FFD_SAVE_DIR="$PWD/$d" run lang_switch_$l 0 --scene field --no-encounters --mute --party 0,6,1,7 --name 1:Rex --replay "$OUT/lang_switch_$l.txt"
    FFD_ORIGINAL= FFD_TEXT_LOG=1 FFD_SAVE_DIR="$PWD/$d" run lang_load_$l 0 --no-encounters --mute --replay "$OUT/lang_load_$l.txt"
    for w in Sol Rex Language "$@"; do
        [[ $w == -- ]] && { log="$OUT/lang_load_$l.log"; continue; }
        grep -qxF "drawn: $w" "$log" || { echo "FAIL lang_switch_$l: '$w' not drawn in $(basename "$log")"; step_failed lang_switch_$l; }
    done
    grep -qxF "language = $word" "$d/config.ini" || { echo "FAIL lang_switch_$l: config.ini"; step_failed $LINENO; }
    grep -q "logo effect 75: made" "$OUT/lang_load_$l.log" || { echo "FAIL lang_switch_$l: not effect 0x4b"; step_failed $LINENO; }
    if grep -qxE "drawn: (Sol|Glaive|Load Game|Row|Equipment)" "$OUT/lang_load_$l.log"; then echo "FAIL lang_switch_$l: English texts"; step_failed $LINENO; fi
}
for _l in "zhs 3 U+7684" "zht 4 U+7684" "ko 5 U+C774"; do
    read -r _n _i _u <<<"$_l"
    for _s in 0 1 2 3; do
        block lang_${_n}_$_s
        eval "t_lang_${_n}_$_s() {
        env -u LD_PRELOAD python3 tools/lang/lang_run.py fit $_i \"\$OUT/lang_${_n}_$_s\" --built --shard $_s/4 --jobs 3 >\"\$OUT/lang_${_n}_$_s.check\" 2>&1 ||
            { echo 'FAIL lang_$_n ($_s)'; step_failed lang_${_n}_$_s; }
        cat \"\$OUT/lang_${_n}_$_s.check\"
        }"
    done
    # (the Language row: English, Japanese, French, Spanish, Simplified, Traditional, Korean: $_i + 1 steps to the right)
    awk -v n=$((_i + 1)) '/^290 press right/ {for (k = 0; k < n; ++k) print 290 + 4 * k " press right"; next} {print}' "$OUT/lang_switch.txt" | sed "s/_ja\.png/_$_n.png/" >"$OUT/lang_switch_$_n.txt"
    sed "s/_en\.png/_$_n.png/" "$OUT/lang_load_en.txt" >"$OUT/lang_load_$_n.txt"
    block lang_texts_$_n
    eval "t_lang_texts_$_n() { lang_texts_block $_n $_i $_u; :; }"
    block lang_events_$_n
    eval "t_lang_events_$_n() { lang_events_block $_n $_i; :; }"
    block ${_n}_art
    eval "t_${_n}_art() { lang_art_block $_n $_i; :; }"
done
# SPANISH (PHASE4.md, 1.0.3; index 6: the port's own, the English column with joseas's texts): its pages, texts, letters and the switch, as the other
# languages'. No lang_events_es: the original has no Spanish to compare with (its logic runs in English, block english_lock's). lang_places: the widest
# names of places in the menu and the list of files, every language (a name longer than its room ran over the play time).
for _s in 0 1 2 3; do
    block lang_es_$_s
    eval "t_lang_es_$_s() {
    env -u LD_PRELOAD python3 tools/lang/lang_run.py fit 6 \"\$OUT/lang_es_$_s\" --built --shard $_s/4 --jobs 3 >\"\$OUT/lang_es_$_s.check\" 2>&1 ||
        { echo 'FAIL lang_es ($_s)'; step_failed lang_es_$_s; }
    cat \"\$OUT/lang_es_$_s.check\"
    }"
done
awk '/^290 press right/ {for (k = 0; k < 3; ++k) print 290 + 4 * k " press right"; next} {print}' "$OUT/lang_switch.txt" | sed "s/_ja\.png/_es.png/" >"$OUT/lang_switch_es.txt"
sed "s/_en\.png/_es.png/" "$OUT/lang_load_en.txt" >"$OUT/lang_load_es.txt"
block lang_texts_es
t_lang_texts_es() {
lang_texts_block es 6 U+00E9
if [[ -f build/scratch/es/src/recomp/src/runtime/lang_es.c ]]; then env -u LD_PRELOAD python3 tools/lang/make_es.py --check || step_failed "lang_texts_es make_es"; fi
:
}
block lang_switch_es
t_lang_switch_es() {
# (the names are the English ones: lang_switch_block's last check is for languages with their own)
local d="$OUT/lang_switch_es_save" w log="$OUT/lang_switch_es.log"
rm -rf "$d"; mkdir -p "$d"
FFD_ORIGINAL= FFD_TEXT_LOG=1 FFD_SAVE_DIR="$PWD/$d" run lang_switch_es 0 --scene field --no-encounters --mute --party 0,6,1,7 --name 1:Rex --replay "$OUT/lang_switch_es.txt"
FFD_ORIGINAL= FFD_TEXT_LOG=1 FFD_SAVE_DIR="$PWD/$d" run lang_load_es 0 --no-encounters --mute --replay "$OUT/lang_load_es.txt"
for w in Sol Rex Language Idioma Español Opciones "Partida guardada." -- "Nueva partida" "Cargar partida" Rex Fila; do
    [[ $w == -- ]] && { log="$OUT/lang_load_es.log"; continue; }
    grep -qxF "drawn: $w" "$log" || { echo "FAIL lang_switch_es: '$w' not drawn in $(basename "$log")"; step_failed lang_switch_es; }
done
grep -qxF "language = spanish" "$d/config.ini" || { echo "FAIL lang_switch_es: config.ini"; step_failed $LINENO; }
grep -q "logo effect 75: made" "$OUT/lang_load_es.log" || { echo "FAIL lang_switch_es: not effect 0x4b"; step_failed $LINENO; }
if grep -qxE "drawn: (New Game|Load Game|Row|Equipment|Settings)" "$OUT/lang_load_es.log"; then echo "FAIL lang_switch_es: English texts"; step_failed $LINENO; fi
:
}
block lang_places
t_lang_places() {
local l
for l in 0 1 2 3 4 5 6; do env -u LD_PRELOAD python3 tools/lang/places.py $l "$OUT/places_$l" --count 6 || step_failed "lang_places $l"; done
:
}
block lang_switch_zhs
t_lang_switch_zhs() { lang_switch_block zhs simplified_chinese 语言 简体中文 设定 索尔 存档完成 -- 新游戏 读取存档 索尔 Rex 队列; :; }
block lang_switch_zht
t_lang_switch_zht() { lang_switch_block zht traditional_chinese 語言 繁體中文 設定 索爾 存檔完成 -- 新遊戲 讀取存檔 索爾 Rex 隊列; :; }
block lang_switch_ko
t_lang_switch_ko() { lang_switch_block ko korean 언어 한국어 설정 솔 "저장을 완료했습니다" -- "새 게임" 불러오기 솔 Rex 대열; :; }
# Korean's letters on the name page (Milestone 223): behind the name 솔: a new syllable, a last consonant, one that stays a letter of its own (읷 is no word's), a vowel
# taking a last consonant along, a double one and its second half taken along. Canary: the last vowel left out.
block lang_name_ko
t_lang_name_ko() {
env -u LD_PRELOAD python3 tools/lang/name_ko.py ㅇㅣㄱㅅㅜㄱㅏㅂㅅㅣ --shot build/test/lang_name_ko.png >"$OUT/lang_name_ko.txt"
env -u LD_PRELOAD python3 tools/lang/name_ko.py ㅇㅣㄱㅅㅜㄱㅏㅂㅅ >"$OUT/lang_name_ko_canary.txt"
FFD_LANGUAGE=5 FFD_ORIGINAL= run lang_name_ko 0 --scene game --mute --replay "$OUT/lang_name_ko.txt" &
FFD_LANGUAGE=5 FFD_ORIGINAL= run lang_name_ko_canary 0 --scene game --mute --replay "$OUT/lang_name_ko_canary.txt"
wait
grep -qxF "name entry: '솔익수갑시'" "$OUT/lang_name_ko.log" || { echo "FAIL lang_name_ko"; grep "name entry" "$OUT/lang_name_ko.log"; step_failed $LINENO; }
grep -qxF "name entry: '솔익수값'" "$OUT/lang_name_ko_canary.log" && echo "ok   lang_name_ko canary (without the last vowel: another name) found" || { echo "FAIL lang_name_ko canary"; step_failed $LINENO; }
:
}
# The script lines behind variable 5:4 (the language) in Japanese: every event with such an IF (tools/lang/lang_events.txt), each tick's state,
# records and calls against the original's with the same language and glyph widths. Canary: the original left in English.
block lang_events
t_lang_events() {
local k=() x
while read -r x; do [[ $x == \#* || -z $x ]] || k+=(--key "$x"); done <tools/lang/lang_events.txt
local py=(env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" FFD_LANGUAGE=0 python3 tools/parity/event_sweep.py trace --ffd build/lang/ffd --jobs 4 --chunk 4)
"${py[@]}" --out "$OUT/lang_events" "${k[@]}" >"$OUT/lang_events.log" 2>&1 || { echo "FAIL lang_events"; awk '$3 > 0' "$OUT/lang_events/report.txt" | cut -c1-300 | head -5; tail -3 "$OUT/lang_events.log"; step_failed $LINENO; }
env -u LD_PRELOAD tail -1 "$OUT/lang_events.log"
[[ $(grep -oE "[0-9]+ items," "$OUT/lang_events.log" | tail -1) == "$((${#k[@]} / 2)) items," ]] || { echo "FAIL lang_events: not every event ran"; step_failed $LINENO; }
if EMU_LANGUAGE=1 "${py[@]}" --out "$OUT/lang_events_canary" --key 0:1603:2 >"$OUT/lang_events_canary.log" 2>&1; then echo "FAIL lang_events: the canary passed"; step_failed $LINENO
else echo "ok   lang_events canary (the original in English) found"; fi
}
# (French, Milestone 222)
block lang_events_fr
t_lang_events_fr() {
local k=() x
while read -r x; do [[ $x == \#* || -z $x ]] || k+=(--key "$x"); done <tools/lang/lang_events.txt
local py=(env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" FFD_LANGUAGE=2 python3 tools/parity/event_sweep.py trace --ffd build/lang/ffd --jobs 4 --chunk 4)
"${py[@]}" --out "$OUT/lang_events_fr" "${k[@]}" >"$OUT/lang_events_fr.log" 2>&1 || { echo "FAIL lang_events_fr"; awk '$3 > 0' "$OUT/lang_events_fr/report.txt" | cut -c1-300 | head -5; tail -3 "$OUT/lang_events_fr.log"; step_failed $LINENO; }
env -u LD_PRELOAD tail -1 "$OUT/lang_events_fr.log"
[[ $(grep -oE "[0-9]+ items," "$OUT/lang_events_fr.log" | tail -1) == "$((${#k[@]} / 2)) items," ]] || { echo "FAIL lang_events_fr: not every event ran"; step_failed $LINENO; }
if EMU_LANGUAGE=1 "${py[@]}" --out "$OUT/lang_events_fr_canary" --key 0:1603:2 >"$OUT/lang_events_fr_canary.log" 2>&1; then echo "FAIL lang_events_fr: the canary passed"; step_failed $LINENO
else echo "ok   lang_events_fr canary (the original in English) found"; fi
}
block pc_folder
t_pc_folder() {
local t="$PWD/$OUT/pc" r
rm -rf "$t"; mkdir -p "$t/cfg_classic"
printf 'battle_transition = classic\n' >"$t/cfg_classic/config.ini"
env -u LD_PRELOAD python3 tools/win/folder_clean.py --tree "$t/trim" >/dev/null &&
    env -u LD_PRELOAD python3 tools/win/folder_clean.py --tree "$t/canary" --drop assets/imode_battle/mon0_0.png >/dev/null ||
    { echo "FAIL pc_folder: the trees"; step_failed $LINENO; return; }
pcrun() {  # pcrun <folder: repo | trim | canary> <name> <frame of the picture> args...
    local where=$1 name=$2 at=$3 dir=$PWD; shift 3
    [[ $where == repo ]] || dir="$t/$where"
    printf '%s screenshot %s\n%s quit\n' "$at" "$t/$where.$name.png" "$((at + 2))" >"$t/$where.$name.txt"
    (cd "$dir" && env -u LD_PRELOAD timeout -k 5 300 setpriv --pdeathsig KILL env LD_PRELOAD="$LD_PRELOAD" FFD_SAVE_DIR="${SAVE:-$t/save_$where.$name}" \
        FFD_FILE_LOG="$t/files.$where" "$OLDPWD/$BUILD/ffd" --mute --size 640x384 --windowed "$@" --replay "$t/$where.$name.txt") >"$t/$where.$name.log" 2>&1
    grep -E "^(battle|scene|field|menu|syscell|map|title|art|\[ART\])" "$t/$where.$name.log" | grep -vE "fps|[0-9]+\.[0-9]+ ?ms" >"$t/$where.$name.lines"
}
for r in repo trim; do
    pcrun $r title 420
    pcrun $r town 90 --scene field --map 505 --no-encounters
    pcrun $r dungeon 90 --scene field --map 600 --no-encounters
    pcrun $r world 90 --scene field --map 1 --no-encounters
    pcrun $r battle 520 --scene field --battle 1
    pcrun $r battle_android 520 --android-art --scene field --battle 1
    SAVE="$t/cfg_classic" pcrun $r classic 40 --scene field --battle 1
    pcrun $r scen10 90 --scene field --map 701 --no-encounters
done
pcrun canary battle 520 --scene field --battle 1
local bad=0 n=0
for f in "$t"/repo.*.png; do
    local k=${f#"$t/repo."}; k=${k%.png}; n=$((n + 1))
    env -u LD_PRELOAD python3 -c "import sys; from PIL import Image, ImageChops; a, b = (Image.open(x).convert('RGB') for x in sys.argv[1:]); sys.exit(a.size != b.size or ImageChops.difference(a, b).getbbox() is not None)" \
        "$f" "$t/trim.$k.png" && env -u LD_PRELOAD cmp -s "$t/repo.$k.lines" "$t/trim.$k.lines" && [[ -s "$t/repo.$k.lines" ]] ||
        { echo "FAIL pc_folder: $k differs with only the listed files"; bad=1; }
done
[[ $n -eq 8 && $bad -eq 0 ]] && echo "ok   pc_folder: $n runs give the same pictures and log lines from the listed files only ($(grep -vc '^#' tools/win/pc_files.txt) files)" ||
    { echo "FAIL pc_folder ($n runs)"; step_failed $LINENO; }
# (M185, T102 (d): the export's sounds. Every file the runs above opened (FFD_FILE_LOG: main.obb with the tunes and sounds, res/raw) is
#  listed, and the sound backend's self-test (start, pause, fade, jingle, stop, SE: the mixed samples) passes from the listed files only.
#  Canary: the same file check against the list without main.obb -> it names the file.)
(cd "$t/trim" && env -u LD_PRELOAD timeout -k 5 300 setpriv --pdeathsig KILL env LD_PRELOAD="$LD_PRELOAD" FFD_SAVE_DIR="$t/save_selftest" \
    FFD_FILE_LOG="$t/files.trim" "$OLDPWD/$BUILD/ffd" --mute --audio-selftest) >"$t/trim.selftest.log" 2>&1
local miss nf; nf=$(env -u LD_PRELOAD python3 tools/win/folder_clean.py --dump-files "$t/files.trim" | grep -c . || true)
miss=$(env -u LD_PRELOAD python3 tools/win/folder_clean.py --dump-files "$t/files.trim" | grep -vxFf <(grep -v '^#' tools/win/pc_files.txt) || true)
if grep -qF "audio selftest: 0 failure(s)" "$t/trim.selftest.log" && [[ $(grep -c "^audio selftest: .* ok " "$t/trim.selftest.log") -eq 8 ]] &&
    [[ -z $miss && $nf -ge 2 ]] && grep -qx "assets/main.obb" <(env -u LD_PRELOAD python3 tools/win/folder_clean.py --dump-files "$t/files.trim"); then
    echo "ok   pc_folder sounds: the audio self-test passes from the listed files only; the $nf files the runs opened are listed"
else
    echo "FAIL pc_folder sounds: self-test from the listed files / a file the runs opened is not listed: ${miss:0:200}"; step_failed $LINENO
fi
if env -u LD_PRELOAD python3 tools/win/folder_clean.py --dump-files "$t/files.trim" | grep -vxFf <(grep -v '^#' tools/win/pc_files.txt | grep -vx assets/main.obb) | grep -qx assets/main.obb; then
    echo "ok   pc_folder sounds canary: a list without main.obb is caught"
else echo "FAIL pc_folder sounds canary (main.obb left out of the list) not caught"; step_failed $LINENO; fi
if env -u LD_PRELOAD python3 -c "import sys; from PIL import Image, ImageChops; a, b = (Image.open(x).convert('RGB') for x in sys.argv[1:]); sys.exit(ImageChops.difference(a, b).getbbox() is not None)" \
    "$t/repo.battle.png" "$t/canary.battle.png"; then
    echo "FAIL pc_folder canary (mon0_0.png left out): the battle looks the same"; step_failed $LINENO
else echo "ok   pc_folder canary: without mon0_0.png the battle's picture differs"; fi
# (M176, T91: every file a loader / table can pick -- `ffd --dump-art-sources` asks every loader for every main.obb picture: each hero x
#  job x colour set's sheet, poses, effects, monsters -- is in the list: the dump from the listed files only = the repo's dump, line for line.
#  Canary: the list without Alba's Warrior sheet z11_031_pal5 (the M175 export's big Alba) -> the dumps differ.)
local jw="assets/imode/chapter1_v1.0.0/sp/field_sprites/z11_031_pal5.png" w
env -u LD_PRELOAD python3 tools/win/folder_clean.py --tree "$t/canary_job" --drop "$jw" >/dev/null || { echo "FAIL pc_folder: the job tree"; step_failed $LINENO; }
for w in repo trim canary_job; do
    local d=$PWD; [[ $w == repo ]] || d="$t/$w"
    (cd "$d" && env -u LD_PRELOAD timeout -k 5 300 setpriv --pdeathsig KILL env LD_PRELOAD="$LD_PRELOAD" FFD_SAVE_DIR="$t/save_dump_$w" \
        "$OLDPWD/$BUILD/ffd" --mute --dump-art-sources "$t/dump_$w.tsv") >"$t/dump_$w.log" 2>&1
done
local nd; nd=$(env -u LD_PRELOAD python3 tools/win/folder_clean.py --dump-files "$t/dump_repo.tsv" | grep -c .)
if [[ -s "$t/dump_repo.tsv" ]] && cmp -s "$t/dump_repo.tsv" "$t/dump_trim.tsv" &&
    ! env -u LD_PRELOAD python3 tools/win/folder_clean.py --dump-files "$t/dump_repo.tsv" | grep -vxFf <(grep -v '^#' tools/win/pc_files.txt) | grep -q .; then
    echo "ok   pc_folder tables: every file the loaders / tables pick for the $(grep -c . "$t/dump_repo.tsv") main.obb pictures ($nd files) is listed; the dump from the listed files = the repo's"
else
    echo "FAIL pc_folder tables: a file the tables pick is not in tools/win/pc_files.txt (folder_clean.py --merge <dump>):"
    env -u LD_PRELOAD python3 tools/win/folder_clean.py --dump-files "$t/dump_repo.tsv" | grep -vxFf <(grep -v '^#' tools/win/pc_files.txt) | head -5
    step_failed $LINENO
fi
if [[ -s "$t/dump_canary_job.tsv" ]] && ! cmp -s "$t/dump_repo.tsv" "$t/dump_canary_job.tsv"; then
    echo "ok   pc_folder tables canary: without z11_031_pal5 the dump differs ($(diff "$t/dump_repo.tsv" "$t/dump_canary_job.tsv" | grep -c '^<' || true) pictures)"
else echo "FAIL pc_folder tables canary (z11_031_pal5 left out): the dump is the same"; step_failed $LINENO; fi
:
}
# (M148, B3's follow-up: the sound backend against every verified command -- start, pause / resume (MtxSoundManager::Suspend /
#  Resume), fade out / in, a jingle to its end, stop, a one-shot SE -- by the mixed samples; canary: a backend deaf to stop / pause.)
block audio_selftest
t_audio_selftest() {
run audio_selftest 0 --mute --audio-selftest
grep -qF "audio selftest: 0 failure(s)" "$OUT/audio_selftest.log" && [[ $(grep -c "^audio selftest: .* ok " "$OUT/audio_selftest.log") -eq 8 ]] ||
    { echo "FAIL audio_selftest"; grep "selftest" "$OUT/audio_selftest.log"; step_failed $LINENO; }
FFD_AUDIO_CANARY=1 run audio_selftest_canary 3 --mute --audio-selftest
grep -qF "pause (MtxSoundManager::Suspend)     FAIL" "$OUT/audio_selftest_canary.log" && grep -qE "^audio selftest: stop +FAIL" "$OUT/audio_selftest_canary.log" &&
    echo "ok   audio selftest canary: $(grep -c FAIL "$OUT/audio_selftest_canary.log") steps fail" ||
    { echo "FAIL audio selftest canary (deaf to stop / pause): the self-test passed"; step_failed $LINENO; }
:
}
block yes_no_no yes_no_yes
t_yes_no_no() {
printf '60 press down\n80 press confirm\n200 quit\n' >"$OUT/no.txt"
run yes_no_no 0 --scene field --map 505 --start-event 9 --replay "$OUT/no.txt"
for want in "choice: \"Would you like to rest?\" [Yes | No]" "choice: picked 0 -> line 1" "audio: jingle 3 (snd1_3.dat)" \
            "event: end 9 (34 lines run)"; do
    grep -qF "$want" "$OUT/yes_no_yes.log" || { echo "FAIL yes_no (yes): missing '$want'"; step_failed $LINENO; }
done
for want in "choice: picked 1 -> line 4" "event: end 9 (1 lines run)"; do
    grep -qF "$want" "$OUT/yes_no_no.log" || { echo "FAIL yes_no (no): missing '$want'"; step_failed $LINENO; }
done
:
}
block field_effect
t_field_effect() {

# 5-fieldefc (Milestone 104). The field effects live: map 701's torches (EFFECT type 6 on event charas 8 / 9, lasting):
# drawn every frame, each anchor on its chara's drawn cell every tick; the canary (16 px low) must fail. The world map's
# background anime (feanm.dat anime 3: four frames of 15 ticks) steps its frames 0 1 2 3 0, 15 ticks apart (the verified
# MoveBGLayerAnime / MtxAnmCtrl::Exec; frame lengths from feanm.dat); the canary (two steps a tick) must fail.
run field_effect 0 --scene field --map 701 --no-encounters --mute --auto-quit 240 --screenshot "$OUT/field_effect.png"
grep -qP "field: effect pictures: \d+ images, [1-9]\d* shapes, 0 without a picture; .*draw-check [1-9]\d* anchors, 0 mismatches" \
    "$OUT/field_effect.log" || { echo "FAIL field_effect: draw-check"; grep "effect pictures" "$OUT/field_effect.log"; step_failed $LINENO; }
FFD_FIELD_EFC_CANARY=1 run field_effect_canary 0 --scene field --map 701 --no-encounters --mute --auto-quit 120
grep -qP "draw-check .* [1-9]\d* mismatches" "$OUT/field_effect_canary.log" && echo "ok   field effect canary rejected" ||
    { echo "FAIL field_effect: the canary passed"; step_failed $LINENO; }
:
}
bg_frames() {  # the frames and the ticks between their changes (from the second change on)
    grep -oP "background anime frame \K\d+ tick \d+" "$OUT/$1.log" | awk 'NR>1{printf "%s%s+%d", (NR>2?" ":""), $1, $3-(NR>2?t:$3)} {t=$3}'
}
block bg_anime
t_bg_anime() {
run bg_anime 0 --scene field --map 2 --no-encounters --mute --auto-quit 260 --screenshot "$OUT/bg_anime.png"
[[ "$(bg_frames bg_anime)" == "1+0 2+15 3+15 0+15 1+15 2+15 3+15 0+15" ]] && echo "ok   background anime frames" ||
    { echo "FAIL bg_anime: frames $(bg_frames bg_anime)"; step_failed $LINENO; }
grep -qP "background [1-9]\d*," "$OUT/bg_anime.log" || { echo "FAIL bg_anime: nothing drawn"; step_failed $LINENO; }
FFD_BGANM_CANARY=1 run bg_anime_canary 0 --scene field --map 2 --no-encounters --mute --auto-quit 260
[[ "$(bg_frames bg_anime_canary)" != "$(bg_frames bg_anime)" ]] && echo "ok   background anime canary rejected" ||
    { echo "FAIL bg_anime: the canary passed"; step_failed $LINENO; }
:
}
block chip_anime
t_chip_anime() {

# Milestone 106: the animated chips (capk.dat: 1136 of them on 41 of 80 sheets) step with the tick; the canary (tick 0
# for ever) must not.
run chip_anime 0 --scene field --map 505 --no-encounters --mute --auto-quit 900
grep -qE "^field: map 505: [1-9][0-9]* animated chips, 8 frames shown$" "$OUT/chip_anime.log" ||
    { echo "FAIL chip_anime: the chips stand still"; step_failed $LINENO; }
:
}
block chip_anime_canary
t_chip_anime_canary() {
FFD_CHIP_ANIME_CANARY=1 run chip_anime_canary 0 --scene field --map 505 --no-encounters --mute --auto-quit 900
grep -q "animated chips, 8 frames shown" "$OUT/chip_anime_canary.log" && { echo "FAIL chip_anime: the canary passed"; step_failed $LINENO; } ||
    echo "ok   chip animation canary rejected"
:
}

# 5a. Playtest bug B5 (Milestone 98): map 600 (Castle Lux), event 7 -- Glaive moves the statue and the
#          staircase appears: seven MAP_WRITE lines (the first takes its chip, 331, from variable 0: mask byte 0x08 at
#          line[4], the four shorts at line[5..12] -- MoveScript @ 0x3d3914, tools/parity/emu_mapchg.py), then the hero
#          steps left onto the stairs (12,42): event 17 changes the map to 700 "Below Castle Lux" at (8,22).
#          Canary: FFD_MAPCHG_CANARY=1 writes the stairs one row lower -> the step left must not reach map 700.
{ for f in $(seq 60 25 1500); do echo "$f press confirm"; done
  echo "1700 screenshot build/test/stairs_shown.png"; echo "1720 press left 12"
  echo "2100 screenshot build/test/stairs_down.png"; echo "2101 quit"; } >"$OUT/stairs.txt"
block stairs
t_stairs() {
run stairs 0 --scene field --map 600 --flag 1:151=1 --start-event 7 --no-encounters --mute --replay "$OUT/stairs.txt"
for want in "event: MAP_WRITE 1x1 layer 0 at (12,42) = 331 (event 7)" "event: MAP_WRITE 1x1 layer 1 at (12,41) = 0 (event 7)" \
            "event: MAP_WRITE 1x1 layer 1 at (12,40) = 0 (event 7)" "event: MAP_WRITE 1x1 layer 0 at (13,42) = 146 (event 7)" \
            "event: MAP_WRITE 1x1 layer 0 at (11,42) = 128 (event 7)" "event: MAP_WRITE 1x1 layer 1 at (11,41) = 156 (event 7)" \
            "event: MAP_WRITE 1x1 layer 1 at (11,40) = 140 (event 7)" "field: SetMapChange map 700 layer 0 (8,22) dir 1 (from map 600)" \
            "field: map 700 (31x25, 4 layers"; do
    grep -qF "$want" "$OUT/stairs.log" || { echo "FAIL stairs: missing '$want'"; step_failed $LINENO; }
done
:
}
block stairs_canary
t_stairs_canary() {
FFD_MAPCHG_CANARY=1 run stairs_canary 0 --scene field --map 600 --flag 1:151=1 --start-event 7 --no-encounters --mute \
    --replay "$OUT/stairs.txt"
! grep -qF "SetMapChange map 700" "$OUT/stairs_canary.log" || { echo "FAIL stairs canary: reached map 700"; step_failed $LINENO; }
:
}
block stairs_240
t_stairs_240() {
# Milestone 129 (P9): the same change of map at 240 frames a second; the canary (the new map on its load's tick, as before) has a flash.
awk '$2 != "screenshot" { $1 *= 4; if (NF > 3) $4 *= 4; print }' "$OUT/stairs.txt" >"$OUT/stairs_240.txt"
run stairs_240 0 --scene field --map 600 --flag 1:151=1 --start-event 7 --no-encounters --mute --windowed --size 640x384 --render-hz 240 --replay "$OUT/stairs_240.txt"
FFD_COVER_LOG="$OUT/flash_canary.cover" FFD_FADE_CANARY=1 ffd --scene field --map 600 --flag 1:151=1 --start-event 7 --no-encounters --mute \
    --windowed --size 640x384 --replay "$OUT/stairs.txt" >"$OUT/flash_canary.log" 2>&1 || true
env -u LD_PRELOAD python3 tools/parity/check_flash.py --expect-flash "$OUT/flash_canary.cover" || { echo "FAIL flash canary: no flash found"; step_failed $LINENO; }
:
}
# Milestone 129 (P10): the d-pad in the lists. The rule itself (1..30 entries, 1..4 columns), and every key on every entry of the Item, sell and
# Magic pages (with and without a scroll), of the battle's spells and hands; canary: Up / Down by two entries. check_pad.py has the rule.
pad_list() {  # pad_list <item | sell | magic> <entries>
    local b="$OUT/pad_$1$2" a=() i f
    case $1 in
        # (Milestone 188: Confirm on Use puts the hand on the list -- T103's commands come first; the tour never reached the list since
        #  then and the check read an old .pad: it is deleted before each run now)
        item) { printf '40 press menu\n60 press confirm\n75 press confirm\n'; env -u LD_PRELOAD python3 tools/parity/check_pad.py tour "$2" 2 90; } | late >"$b.txt"
            a=(--scene field --no-encounters) ;;
        sell) { printf '40 press confirm\n60 press cancel\n80 press r\n'; env -u LD_PRELOAD python3 tools/parity/check_pad.py tour "$2" 2 100; } >"$b.txt"
            a=(--scene field --map 507 --start-event 2 --gil 500 --no-encounters) ;;
        magic) { printf '40 press menu\n60 press down\n90 press confirm\n110 press confirm\n120 press confirm\n'
            env -u LD_PRELOAD python3 tools/parity/check_pad.py tour "$2" 3 160; } | late >"$b.txt"
            a=(--scene field --no-encounters --party 6 --magic "$(env -u LD_PRELOAD seq -s, 1 "$2")") ;;
    esac
    [[ $1 == magic ]] || for ((i = 420; i < 420 + $2; ++i)); do a+=(--item "$i"); done
    f=$(env -u LD_PRELOAD tail -1 "$b.txt" | cut -d' ' -f1)
    printf '%s screenshot %s.png\n%s quit\n' $((f + 10)) "$b" $((f + 12)) >>"$b.txt"
    env -u LD_PRELOAD rm -f "$b.pad"
    FFD_PAD_LOG="$b.pad" run "pad_$1$2" 0 "${a[@]}" --mute --replay "$b.txt"
}
block pad_rule
t_pad_rule() {
ffd --pad-probe >"$OUT/pad_rule.txt" 2>&1 || true
env -u LD_PRELOAD python3 tools/parity/check_pad.py steps "$OUT/pad_rule.txt" || { echo "FAIL pad_rule"; step_failed $LINENO; }
FFD_PAD_CANARY=1 ffd --pad-probe >"$OUT/pad_rule_canary.txt" 2>&1 || true
! env -u LD_PRELOAD python3 tools/parity/check_pad.py steps "$OUT/pad_rule_canary.txt" >"$OUT/pad_rule_canary.log" || { echo "FAIL pad_rule: the canary passed"; step_failed $LINENO; }
:
}
for x in item sell magic; do
    block "pad_$x"
    eval "t_pad_$x() { local n list=''; for n in 1 5 7 24; do pad_list $x \$n; [[ $x\$n == magic1 ]] || list+=\"\${list:+,}$x:$([[ $x == magic ]] && echo 3 || echo 2):\$n\"; done
        env -u LD_PRELOAD python3 tools/parity/check_pad.py log \"\$OUT\"/pad_$x*.pad --want \"\$list\" || { echo 'FAIL pad_$x'; step_failed pad_$x; }; :; }"
done
block pad_canary
t_pad_canary() {
{ printf '40 press menu\n60 press down\n90 press confirm\n110 press confirm\n120 press confirm\n'; env -u LD_PRELOAD python3 tools/parity/check_pad.py tour 7 3 160; echo '500 quit'; } |
    late >"$OUT/pad_canary.txt"
FFD_PAD_CANARY=1 FFD_PAD_LOG="$OUT/pad_canary.log1" run pad_canary 0 --scene field --no-encounters --party 6 --magic 1,2,3,4,5,6,7 --mute --replay "$OUT/pad_canary.txt"
! env -u LD_PRELOAD python3 tools/parity/check_pad.py log "$OUT/pad_canary.log1" >"$OUT/pad_canary.check" || { echo "FAIL pad_canary: the step of two passed"; step_failed $LINENO; }
:
}
# Milestone 129 (P11 = T5 (a)): the battle's targets with the d-pad alone, against the window's touch buttons (VERIFIED StartSelectTarget /
# SelectTargetExec): every target rule of the data, 1..5 members, 1..8 enemies, some down, normal and back attack. Canary: -5 / -3 not sent.
block pad_targets
t_pad_targets() {
local c
for c in 0 2; do
    FFD_PAD_CANARY=$c FFD_TARGET_PROBE="$OUT/pad_targets$c.txt" ffd --scene field --battle 1 --party 0,6 --row 6:1 --magic 1,2,3 --mute --auto-quit 600 >"$OUT/pad_targets$c.log" 2>&1 ||
        { echo "FAIL pad_targets $c"; tail -5 "$OUT/pad_targets$c.log"; step_failed $LINENO; }
done
env -u LD_PRELOAD python3 tools/parity/check_pad.py targets "$OUT/pad_targets0.txt" || { echo "FAIL pad_targets"; step_failed $LINENO; }
! env -u LD_PRELOAD python3 tools/parity/check_pad.py targets "$OUT/pad_targets2.txt" >"$OUT/pad_targets_canary.log" || { echo "FAIL pad_targets: the canary passed"; step_failed $LINENO; }
:
}
# The same live, each battle compared with the original step by step (suite_ticks): Cure over both sides and back, then on an enemy; Blizzard on a
# friend, Thunder on all friends; Fire on oneself and on all enemies (after its Fusion Ability); Cure on an undead enemy; a back attack: Cure and a
# Potion on an enemy (Right goes to the enemies); Attack on a friend.
target_battle() {  # target_battle <name> <surprise> <speed> <frame key> ... -- args   ("@file": a screenshot)
    local nm=$1 sv=$2 sp=$3 d="$OUT/target_save_$1"; shift 3
    mkdir -p "$d" && printf 'battle_wait = 1\nbattle_speed = %s\n' "$sp" >"$d/config.ini"
    while [[ $1 != -- ]]; do
        case $2 in @*) echo "$1 screenshot $OUT/${2#@}.png" ;; quit) echo "$1 quit" ;; *) echo "$1 press $2" ;; esac
        shift 2
    done >"$OUT/$nm.txt"
    shift
    FFD_ROW_LOG=1 FFD_SURPRISE=$sv FFD_PAD_LOG="$OUT/$nm.pad" FFD_BTL_TRACE="$OUT/$nm.btl" FFD_SAVE_DIR="$PWD/$d" run "$nm" 0 --scene field --mute --replay "$OUT/$nm.txt" "$@"
    env -u LD_PRELOAD python3 tools/parity/check_pad.py log "$OUT/$nm.pad" || { echo "FAIL $nm: the lists"; step_failed $LINENO; }
    # (Milestone 145, T20: no target list window while a target is picked, the bottom row's party and enemy windows in their places)
    env -u LD_PRELOAD python3 tools/check_row.py --need-target "$OUT/$nm.log" >"$OUT/$nm.row" || { echo "FAIL $nm: the target choice's windows (T20)"; head -4 "$OUT/$nm.row"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/$nm.row"
}
saw() { local nm=$1 w; shift; for w in "$@"; do grep -qE -- "$w" "$OUT/$nm.log" "$OUT/$nm.btl" || { echo "FAIL $nm: missing '$w'"; step_failed "$nm"; }; done; }
block target_both
t_target_both() {
target_battle target_both 1 3 300 down 310 confirm 320 confirm 330 left 334 @target_cure_enemy 338 down 346 left 350 @target_cure_enemies 354 right 362 right 368 right 374 left 380 lt 388 rt \
    394 left 404 confirm 900 quit -- --battle 1 --party 6 --magic 1,2,3
saw target_both "^W [0-9]+ 3 -5 " "^W [0-9]+ 3 -3 " "battle: Diana casts Cure"
:
}
block target_friends
t_target_friends() {
target_battle target_friends 1 1 300 down 310 confirm 320 down 324 down 328 down 332 down 334 @target_spells 336 confirm 346 right 354 down 358 confirm 1000 down 1010 confirm \
    1020 down 1024 down 1028 down 1032 down 1036 down 1044 confirm 1052 right 1060 right 1066 @target_all_friends 1070 confirm 1700 quit -- --battle 1 --party 1,6 --magic 1,2,3,25,26,27
saw target_friends "battle: Aigis -> Diana: " "battle: Aigis casts Thunder" "battle: Aigis -> Aigis: "
:
}
block target_fire
t_target_fire() {
target_battle target_fire 1 1 300 down 310 confirm 320 up 324 up 328 up 332 confirm 340 right 352 confirm 1000 down 1010 confirm 1020 up 1024 up 1028 up 1032 confirm 1040 right 1048 @target_fire_self 1052 confirm \
    1500 down 1510 confirm 1520 up 1524 up 1528 up 1532 confirm 1540 left 1546 rt 1552 lt 1558 confirm 2100 quit -- --battle 1 --party 1 --magic 1,2,3,25,26,27
saw target_fire "battle: Aigis casts Fire" "battle: Aigis -> Aigis: " "battle: Aigis -> Goblin: "
:
}
block target_undead
t_target_undead() {
target_battle target_undead 1 3 300 down 310 confirm 320 confirm 330 left 336 @target_undead 344 confirm 700 quit -- --battle 183 --party 6 --magic 1,2,3
saw target_undead "battle: Diana -> Skeleton: [0-9]+"
:
}
block target_back
t_target_back() {
target_battle target_back 4 1 600 down 610 confirm 620 confirm 630 right 636 @target_back_cure 640 down 650 confirm 1300 down 1308 down 1316 confirm 1324 down 1332 confirm 1342 right \
    1348 @target_back_potion 1352 confirm 1800 quit -- --battle 1 --party 6 --magic 1,2,3 --item 420:3
saw target_back "battle: Diana casts Cure" "battle: top: Potion" "^W [0-9]+ 3 -5 "
:
}
# Milestone 180 (T95): Up / Down wrap on the target lists (widgets 3 / 4: each side its own loop, the "all" row where the list has it), the
# pad layer only (battle_system.cpp TargetWidgetUpdate; check_pad.py's rule wraps battle3 / battle4 in every target_* / t33 block). Attack on
# three enemies, Cure on the party with a KO member (the verified list keeps it), Fire on four Goblins then on the three left (the dead one
# skipped), a Potion on two members and then the one enemy (1 entry: stays), Steal (an ability) on three: the wrapped moves in the pad log,
# the confirmed row in the trace's W line, the battle against the original (emu_ticks, 0 mismatches). Canary FFD_T95_CANARY=1 (no wrap).
t95_case() {  # t95_case <name> <emu: 1 / 0> <the W / pad lines wanted ...> -- <target_battle args>
    local nm=$1 emu=$2 w=() a
    shift 2
    while [[ $1 != -- ]]; do w+=("$1"); shift; done
    shift
    target_battle "$nm" "$@"
    for a in "${w[@]}"; do grep -qE -- "$a" "$OUT/$nm.pad" "$OUT/$nm.btl" || { echo "FAIL $nm: missing '$a'"; step_failed "$nm"; }; done
    [[ $emu == 1 ]] || return 0
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_ticks.py orig/android/lib/arm64-v8a/libjniproxy.so \
        orig/android/assets/main.obb "$OUT/$nm.btl" >"$OUT/emu_ticks_$nm.log" 2>&1
    grep -qE "draw state: [1-9][0-9]* steps compared, 0 mismatches" "$OUT/emu_ticks_$nm.log" &&
        grep -qE "^emu_ticks: [1-9][0-9]* steps compared, [0-9]+ widget results applied, 0 mismatches" "$OUT/emu_ticks_$nm.log" ||
        { echo "FAIL $nm: emu_ticks"; env -u LD_PRELOAD tail -2 "$OUT/emu_ticks_$nm.log" | cut -c1-300; step_failed "$nm"; }
    echo "$nm: $(env -u LD_PRELOAD tail -1 "$OUT/emu_ticks_$nm.log")"
}
block t95
t_t95() {
t95_case t95_attack 1 "^battle3 U 3 1 0 2$" "^battle3 D 3 1 2 0$" "^W [0-9]+ 3 5 2 0 6 7 5$" -- 1 1 300 confirm 310 up 318 up 326 down 334 down 342 up \
    346 @t95_attack 350 confirm 900 quit -- --battle 8 --party 0,6
t95_case t95_cure 1 "^battle3 U 4 1 0 3$" "^battle3 D 4 1 3 0$" "^W [0-9]+ 3 5 0 0 0 1 2 -2$" -- 1 1 300 down 310 confirm 320 confirm 330 up 338 up 346 up \
    354 down 362 down 370 down 380 confirm 900 quit -- --battle 1 --party 6,1,0 --hp 1:0 --member-word 1:0x120:0x80 --magic 1,2,3
t95_case t95_fire 1 "^W [0-9]+ 3 5 0 0 6 8 5 7 -4$" "^battle3 U 4 1 0 3$" "^battle3 D 4 1 3 0$" "^W [0-9]+ 3 5 3 0 8 5 7 -4$" -- 1 1 300 down 310 confirm \
    320 up 324 up 328 up 332 confirm 345 confirm 1000 down 1010 confirm 1020 up 1024 up 1028 up 1032 confirm 1040 up 1048 up 1056 down 1064 down 1072 up \
    1080 confirm 1700 quit -- --battle 2 --party 1 --magic 1,2,3,25,26,27
# (Milestone 188: the command column wraps -- its second Down, which stopped on Item, is taken out)
t95_case t95_item 1 "^battle3 U 2 1 0 1$" "^battle3 D 2 1 1 0$" "^battle3 U 1 1 0 0$" "^battle3 D 1 1 0 0$" "^W [0-9]+ 3 5 0 0 5$" -- 1 1 300 down \
    316 confirm 330 confirm 344 up 352 up 360 down 368 down 376 left 384 left 392 up 400 down 408 confirm 900 quit -- --battle 6 --party 0,6 --item 420:3
t95_case t95_steal 1 "^battle3 D 3 1 2 0$" "^battle3 U 3 1 0 2$" "^W [0-9]+ 3 5 2 0 6 7 5$" -- 1 1 300 down 310 confirm 324 down 332 down 340 down \
    348 up 356 confirm 900 quit -- --battle 8 --party 0 --ability 0:1:14
# the canary: no wrap -> the moves stay at the ends (check_pad.py's rule and the wanted lines fail)
FFD_T95_CANARY=1 FFD_SURPRISE=1 FFD_SAVE_DIR="$PWD/$OUT/target_save_t95_attack" FFD_PAD_LOG="$OUT/t95_canary.pad" run t95_canary 0 --scene field --mute --battle 8 --party 0,6 --replay "$OUT/t95_attack.txt"
if env -u LD_PRELOAD python3 tools/parity/check_pad.py log "$OUT/t95_canary.pad" >/dev/null || grep -qE "^battle3 U 3 1 0 2$" "$OUT/t95_canary.pad"; then
    echo "FAIL t95 canary (no wrap) not caught"; step_failed $LINENO; else echo "ok   t95 canary no-wrap caught"; fi
:
}
# T76 + T101 (Milestone 181, PHASE2.md): the hand never leaves an open list or picker. T76: the Equipment list's view was 9 rows while
# DrawEquip draws 8 (THE T26 STYLE) -- a held Down reached the ninth row and its hand was not drawn; the view is 8 rows now. T101: the
# top page's member pick steps the DRAWN rows and wraps (Up on the first -> the last, Down on the last -> the first; the verified Up /
# Down walked the 8 slots, rows 5..7 are not drawn: the hand was lost), as the row's touch hover. tools/check_t76.py over FFD_MENU_PLACE
# (every picture of an open list / picker has its hand, 0.1's in the party window, 5.2's in the list window): the playtester's save
# (8 members, a full bag) holding Down through the weapon list at 60 and 240 Hz, the member pick's ends with 8 and with 3 members.
# Canaries: FFD_T76_CANARY=1 (the 9-row view) / FFD_T101_CANARY=1 (the verified keys) -> check_t76 fails.
block t76
t_t76() {
local t="$PWD/$OUT/t76_saves" k c
rm -rf "$t"; mkdir -p "$t"
for k in eq eq240 pick pick_c eq_c; do mkdir -p "$t/$k"; cp tools/fixtures/t66_playtest_save.bin "$t/$k/save.bin"; done
printf '%s\n' '420 press start' '480 press confirm' '530 press left' '560 press confirm' '820 press confirm' '1020 press menu' '1080 press down' \
    '1090 press down' '1100 press confirm' '1140 press confirm' '1200 press confirm' '1260 press down 300' '1500 screenshot build/test/t76_equip_held.png' \
    '1600 quit' >"$OUT/t76_eq.txt"
printf '%s\n' '1680 press start 8' '1920 press confirm 8' '2120 press left 8' '2240 press confirm 8' '3280 press confirm 8' '4080 press menu 8' \
    '4320 press down 8' '4360 press down 8' '4400 press confirm 8' '4560 press confirm 8' '4800 press confirm 8' '5040 press down 1200' '6400 quit' >"$OUT/t76_eq240.txt"
printf '%s\n' '420 press start' '480 press confirm' '530 press left' '560 press confirm' '820 press confirm' '1020 press menu' '1080 press up' \
    '1090 press up' '1100 press confirm' '1150 press up' '1190 screenshot build/test/t101_up_first.png' '1200 press down' '1230 press down' \
    '1260 press up' '1300 quit' >"$OUT/t101_pick.txt"
printf '%s\n' '40 press menu' '70 press up' '76 press up' '90 press confirm' '110 press up' '130 screenshot build/test/t101_up_first3.png' '140 press down' \
    '170 press down' '200 press cancel' '240 quit' >"$OUT/t101_three.txt"
FFD_ORIGINAL= FFD_MENU_PLACE=1 FFD_SAVE_DIR="$t/eq/" run t76_eq 0 --scene game --mute --replay "$OUT/t76_eq.txt"
FFD_ORIGINAL= FFD_MENU_PLACE=1 FFD_SAVE_DIR="$t/eq240/" run t76_eq240 0 --scene game --mute --render-hz 240 --replay "$OUT/t76_eq240.txt"
FFD_ORIGINAL= FFD_MENU_PLACE=1 FFD_SAVE_DIR="$t/pick/" run t101_pick 0 --scene game --mute --replay "$OUT/t101_pick.txt"
FFD_MENU_PLACE=1 run t101_three 0 --scene field --no-encounters --party 0,6,1 --mute --replay "$OUT/t101_three.txt"
# (Item's target with 8 members, T120: Up on the first -> the eighth (slot 7, the window scrolled), Down -> the first)
printf '%s\n' '420 press start' '480 press confirm' '530 press left' '560 press confirm' '820 press confirm' '1020 press menu' '1080 press confirm' \
    '1120 press confirm' '1150 press confirm' '1190 press up' '1210 screenshot build/test/t101_item_target_up.png' '1220 press down' '1250 press cancel' \
    '1300 quit' >"$OUT/t101_item.txt"
mkdir -p "$t/item"; cp tools/fixtures/t66_playtest_save.bin "$t/item/save.bin"
FFD_ORIGINAL= FFD_MENU_PLACE=1 FFD_SAVE_DIR="$t/item/" run t101_item 0 --scene game --mute --replay "$OUT/t101_item.txt"
env -u LD_PRELOAD python3 tools/check_t76.py --need 5.2 "$OUT/t76_eq.log" >"$OUT/t76.check" && env -u LD_PRELOAD python3 tools/check_t76.py --need 5.2 \
    "$OUT/t76_eq240.log" >>"$OUT/t76.check" && env -u LD_PRELOAD python3 tools/check_t76.py --need 0.1,3.5 "$OUT/t101_pick.log" "$OUT/t101_three.log" "$OUT/t101_item.log" \
    >>"$OUT/t76.check" && env -u LD_PRELOAD tail -1 "$OUT/t76.check" || { env -u LD_PRELOAD cat "$OUT/t76.check"; echo "FAIL t76"; step_failed $LINENO; }
# (the held Down went past the eighth row: the list scrolled)
[[ $(grep -c "^menu: Equip list" "$OUT/t76_eq.log") -ge 1 ]] && grep -q "^place: 5.2 hand 360 288" "$OUT/t76_eq.log" ||
    { echo "FAIL t76: the held Down did not reach the list's last row"; step_failed $LINENO; }
# (T120, Milestone 186: the playtest save's 8 members -- Up on the first row goes to the eighth, the window scrolled; was the fifth)
for c in "t101_pick:menu: member pick 0 -> 7 (slot 7)" "t101_pick:menu: member pick 7 -> 0 (slot 0)" "t101_three:menu: member pick 0 -> 2" \
    "t101_three:menu: member pick 2 -> 0" "t101_item:menu: target pick 0 -> 7 (slot 7)" "t101_item:menu: target pick 7 -> 0 (slot 0)"; do
    grep -qF "${c#*:}" "$OUT/${c%%:*}.log" || { echo "FAIL t101: no '${c#*:}' in ${c%%:*}"; step_failed $LINENO; }
done
FFD_ORIGINAL= FFD_T76_CANARY=1 FFD_MENU_PLACE=1 FFD_SAVE_DIR="$t/eq_c/" run t76_canary 0 --scene game --mute --replay "$OUT/t76_eq.txt"
if env -u LD_PRELOAD python3 tools/check_t76.py "$OUT/t76_canary.log" >/dev/null; then echo "FAIL t76 canary (9-row view) not caught"; step_failed $LINENO
else echo "ok   t76 canary (9-row view) caught"; fi
# (T120, Milestone 186: the party window scrolls, so the verified Up / Down over the eight places -- FFD_T101_CANARY's -- no longer lose
#  the hand; the canary is the five-member cap back: Up on the first member stops at the fifth)
FFD_ORIGINAL= FFD_T120_CANARY=cap FFD_MENU_PLACE=1 FFD_SAVE_DIR="$t/pick_c/" run t101_canary 0 --scene game --mute --replay "$OUT/t101_pick.txt"
if grep -qF "menu: member pick 0 -> 7 (slot 7)" "$OUT/t101_canary.log"; then echo "FAIL t101 canary (the cap at five) not caught"; step_failed $LINENO
else echo "ok   t101 canary (the cap at five) caught"; fi
:
}
# T103 (Milestone 181, PHASE2.md): the Item page opens with the hand on its commands -- Use, Discard and the original's third tab
# "Organize" (system message 122; the verified ItemFunc's tabs 0x93 / 0x95 / 0x94 as touch picks) --, no Back button, the bag down to
# the bottom margin (11 rows, the list's view as tall). A Potion used on Sol; Broadsword discarded (the verified question, Yes); the
# World Map (item 418: +0x26 bit 8, a story item) refused by the verified IsItemDelete (no question); Organize = the verified SortItem
# (sub mode 12's "Organized ..." message), B from the commands back to the top page, the menu closed. Canaries FFD_T103_CANARY= list
# (the page opens on the list) / nosort (no Organize row) / back (the Back button drawn) -> fail.
block t103
t_t103() {
local c
printf '%s\n' '40 press menu' '60 press confirm' '75 screenshot build/test/t103_commands.png' '80 press confirm' '100 press confirm' \
    '120 press confirm' '140 press cancel' '160 press cancel' '170 press down' '180 press confirm' '190 press right' '200 press confirm' \
    '210 screenshot build/test/t103_discard_ask.png' '220 press confirm' '240 press left' '250 press down' '260 press confirm' '280 press cancel' \
    '290 press down' '300 press confirm' '320 screenshot build/test/t103_organized.png' '330 press cancel' '360 screenshot build/test/t103_top.png' \
    '380 press cancel' '420 quit' | late >"$OUT/t103.txt"
for c in "" list nosort back; do
    FFD_T103_CANARY=$c FFD_SE_LOG=1 FFD_MENU_PLACE=1 run "t103${c:+_canary_$c}" 0 --scene field --no-encounters --mute --party 0,6 --hp 0:20 \
        --item 420:2 --item 21:3 --item 418 --replay "$OUT/t103.txt"
done
t103_ok() {  # t103_ok <log>: every wanted line, no Back button, the Organize row, the World Map never asked about
    local l=$1 w
    for w in "menu: item commands open" "menu: used Potion on Sol" "menu: dialog 48: Really discard Broadsword?" "menu: 1 x Broadsword left the bag" \
        "menu: item command Sort picked" "menu: close"; do
        grep -qF "$w" "$l" || { echo "t103: missing '$w' in $(basename "$l")"; return 1; }
    done
    ! grep -qF "Really discard World Map" "$l" || { echo "t103: the World Map asked about"; return 1; }
    grep -qE "^place: 3\.[0-9]+ text .* Organize @" "$l" || { echo "t103: no Organize row"; return 1; }
    grep -qE "^place: 3\.[0-9]+ text .* Organized and placed" "$l" || { echo "t103: no sorted message"; return 1; }
    ! grep -qE "^place: 3\.[0-9]+ text .* Back @" "$l" || { echo "t103: the Back button drawn"; return 1; }
    env -u LD_PRELOAD python3 tools/imode_menu/check_pages.py "$l" >/dev/null || { echo "t103: check_pages"; return 1; }
}
t103_ok "$OUT/t103.log" && echo "ok   t103 (commands, Use, Discard, story item refused, Organize, back)" || { echo "FAIL t103"; step_failed $LINENO; }
for c in list nosort back; do
    if t103_ok "$OUT/t103_canary_$c.log" >/dev/null; then echo "FAIL t103 canary $c not caught"; step_failed $LINENO; else echo "ok   t103 canary $c caught"; fi
done
:
}
# THE CAMERA (Milestone 204, G4b (0)): FieldClass+0xc / +0x10 are the original's constant 640 x 384 (Initialize @ 0x3aee54..0x3aee60), so the
# traced scroll records "camN" equal the original's at every window size; the renderer draws from its own copy widened to the virtual view
# (FieldScene::SyncDrawScroll). At 1280 x 720 (854 x 480): map 505 walked (2D) and map 600 (tilted) -> emu_fieldtick 0 state mismatches
# with the cameras inside; the player drawn on the wide view's centre (FFD_SPRITE_LOG, x 427 +- 2 on 505's open middle). Canaries:
# FFD_CAMERA_CANARY=logic (the records widened as before) -> camera mismatches; =draw (the copy at 640) -> the player off the centre.
block t204cam
t_t204cam() {
local c m t="$OUT/t204cam" ok=1
rm -rf "$t"; mkdir -p "$t"
printf '40 press right 200\n300 press down 200\n560 press left 200\n800 quit\n' >"$t/walk.txt"
for c in "" logic draw; do
    for m in 505 600; do
        FFD_CAMERA_CANARY=$c FFD_FIELD_TRACE="$t/${m}_$c.ft" FFD_SPRITE_LOG="$t/${m}_$c.sp" FFD_SAVE_DIR="$PWD/$t/s_$m$c" \
            run "t204cam_$m${c:+_$c}" 0 --scene field --mute --map $m --no-encounters --size 1280x720 --replay "$t/walk.txt"
    done
done
t204cam_emu() {  # t204cam_emu <trace>: 0 mismatches (the cameras inside the state)
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_fieldtick.py orig/android/lib/arm64-v8a/libjniproxy.so \
        orig/android/assets/main.obb "$1" >"$1.emu" 2>&1
    grep -q " 0 state mismatches, 0 count mismatches, 0 record mismatches" "$1.emu" && grep -q "^emu_fieldtick: 0 camera mismatches" "$1.emu"
}
t204cam_mid() {  # t204cam_mid <sprite log>: the player's first quad's centre x in the wide view (frame 60: 505's open middle)
    env -u LD_PRELOAD awk '$1 == "Q" && $2 == 60 && $3 == 0 { printf "%d\n", ($4 + $6) / 2 + 0.5; exit }' "$1"
}
for m in 505 600; do t204cam_emu "$t/${m}_.ft" || { echo "t204cam: map $m: $(tail -n 1 "$t/${m}_.ft.emu")"; ok=0; }; done
x=$(t204cam_mid "$t/505_.sp"); [[ -n "$x" && $x -ge 425 && $x -le 429 ]] || { echo "t204cam: the player at x '$x', want 427"; ok=0; }
[[ $ok == 1 ]] && echo "ok   t204cam (the cameras the original's at 1280 x 720, 2D + tilted; the player on the wide view's centre)" \
    || { echo "FAIL t204cam"; step_failed $LINENO; }
if t204cam_emu "$t/505_logic.ft"; then echo "FAIL t204cam canary logic not caught"; step_failed $LINENO; else echo "ok   t204cam canary logic caught"; fi
x=$(t204cam_mid "$t/505_draw.sp")
if [[ -n "$x" && $x -ge 425 && $x -le 429 ]]; then echo "FAIL t204cam canary draw not caught"; step_failed $LINENO; else echo "ok   t204cam canary draw caught ($x)"; fi
:
}
# T143 (Milestone 204, PHASE2.md): ONE encounter sound. The battle-start script's SE 8 and ModeBattlePause's SE2 8 two ticks later played
# twice (an echo; the original's own: game/original_fixes.h EncounterSoundOnce drops the SE2 one, no setting, FFD_ORIGINAL keeps both).
# Run with FFD_ORIGINAL= : New and Classic, 60 / 240 Hz, map 1's random encounter (the script plays 8: the SE2 one dropped) and --battle 1
# on map 701 (no script sound: the SE2 one kept) -> exactly one "audio: se 8" (the mixer's start) per encounter. Canary FFD_T143_CANARY=1
# (never dropped) -> two caught; FFD_ORIGINAL=1 -> the original's two.
block t143
t_t143() {
local look hz c n t="$OUT/t143" ok=1
rm -rf "$t"; mkdir -p "$t/new" "$t/classic"
printf 'battle_transition = classic\n' >"$t/classic/config.ini"
printf '%s\n' '30 press right 300' '340 press left 300' '800 quit' >"$t/route_60.txt"
env -u LD_PRELOAD awk '{ if ($2 == "press") print $1 * 4, "press", $3, $4 * 4; else print $1 * 4, $2 }' "$t/route_60.txt" >"$t/route_240.txt"
echo '260 quit' >"$t/b_60.txt"; echo '1040 quit' >"$t/b_240.txt"
t143_one() {  # t143_one <log> <wanted starts> (M205: i-mode's sound counts as the encounter's one under Classic: T145)
    local got; got=$(grep -cE "^audio: (imode )?se 8$" "$1")
    [[ $got == "$2" ]] || { echo "t143: $(basename "$1"): $got starts of sound 8, want $2"; return 1; }
}
for look in new classic; do
    for hz in 60 240; do
        n=t143_${look}_$hz
        FFD_ORIGINAL= FFD_SAVE_DIR="$PWD/$t/$look" run $n 0 --mute --scene field --render-hz $hz --replay "$t/route_$hz.txt"
        grep -q "^battle: encounter group" "$OUT/$n.log" && grep -qE "^audio: se2 8 (dropped|-> i-mode)" "$OUT/$n.log" && t143_one "$OUT/$n.log" 1 || ok=0
        n=t143_${look}_b_$hz
        FFD_ORIGINAL= FFD_BATTLE_AT=60 FFD_SAVE_DIR="$PWD/$t/$look" run $n 0 --mute --scene field --map 701 --no-encounters --battle 1 \
            --render-hz $hz --replay "$t/b_$hz.txt"
        grep -q "^battle: formation" "$OUT/$n.log" && t143_one "$OUT/$n.log" 1 || ok=0
    done
done
FFD_ORIGINAL=1 FFD_SAVE_DIR="$PWD/$t/new" run t143_original 0 --mute --scene field --replay "$t/route_60.txt"
t143_one "$OUT/t143_original.log" 2 || ok=0
[[ $ok == 1 ]] && echo "ok   t143 (one sound 8 per encounter: New / Classic, 60 / 240 Hz, random + --battle 1; FFD_ORIGINAL the original's two)" \
    || { echo "FAIL t143"; step_failed $LINENO; }
for look in new classic; do
    # (M205: Classic's canary run keeps Android's sound, FFD_T145_CANARY=1, so T143's drop is what it tests)
    FFD_ORIGINAL= FFD_T143_CANARY=1 FFD_T145_CANARY=$([[ $look == classic ]] && echo 1) FFD_SAVE_DIR="$PWD/$t/$look" run t143_canary_$look 0 --mute --scene field --replay "$t/route_60.txt"
    if t143_one "$OUT/t143_canary_$look.log" 1 >/dev/null; then echo "FAIL t143 canary $look not caught"; step_failed $LINENO; else echo "ok   t143 canary $look caught"; fi
done
:
}
# T144 (Milestone 204, PHASE2.md): the Item page draws the hand on Use from its FIRST frame at every opening (from the top page, after B
# from the commands, after Use / Discard and back), 60 / 240 Hz (tools/t144/check.py over the place log). Canary FFD_T144_CANARY=1 (the
# commands set only once the page has settled, as before) -> the list frame caught.
block t144
t_t144() {
local c hz
printf '%s\n' '40 press menu' '60 press confirm' '80 press cancel' '100 press confirm' '120 press confirm' '140 press cancel' '160 press cancel' \
    '180 press confirm' '200 press down' '210 press confirm' '230 press cancel' '250 press cancel' '270 press confirm' '300 quit' | late >"$OUT/t144.txt"
awk '{ $1 = $1 * 4; print }' "$OUT/t144.txt" >"$OUT/t144_240.txt"  # (frame numbers count rendered frames)
for hz in 60 240; do
    for c in "" 1; do
        FFD_T144_CANARY=$c FFD_MENU_PLACE=1 run "t144_$hz${c:+_canary}" 0 --scene field --no-encounters --mute --render-hz $hz --party 0,6 \
            --item 21:3 --item 420:2 --replay "$OUT/t144$([[ $hz == 240 ]] && echo _240).txt"
    done
done
env -u LD_PRELOAD python3 tools/t144/check.py "$OUT/t144_60.log" "$OUT/t144_240.log" && echo "ok   t144 (the Item page opens on Use, 60 / 240 Hz)" \
    || { echo "FAIL t144"; step_failed $LINENO; }
for hz in 60 240; do
    if env -u LD_PRELOAD python3 tools/t144/check.py "$OUT/t144_${hz}_canary.log" >/dev/null; then echo "FAIL t144 canary $hz not caught"; step_failed $LINENO
    else echo "ok   t144 canary $hz caught"; fi
done
:
}
# C1 (Milestone 207; corpus M208, PHASE2.md C1): the frame against the original. tools/c1/field_frame.py runs emu_fieldtick on a port
# field trace and, after the listed ticks, the ORIGINAL's FieldClass::SceneDraw (state untouched: every writable byte restored), its
# GL calls painted by tools/c1/glrec.py's reference rasteriser (glrec's own self-test: a split quad, no seam); the port's frames of
# the same ticks (FFD_C1_SHOTS: since M208 drawn at alpha 1 = the tick's own state, --android-art 640 x 384) must match pixel for
# pixel (TOL 48 per channel, one pixel of placement; ALLOW 0; the Android windows masked). APPROVED DIFFERENCES (PHASE2.md) are
# counted as known, never compared: the regions the port names beside its frame (c1_<t>.known: T2's fitted sky, i-mode's boxes)
# and tools/c1/known.txt (the lake of 1:1203 / 2:1203); in a frame with a perspective draw a part of <= 3 pixels (or a run one
# pixel thick, <= 8) is the planes' sampling. Frames: 0:2300 ticks 10 / 30 / 60 / 90 (M207's tick-30 "pose" was the tool's tick
# alignment, M208), 1:1203 ticks 20 / 40 (sky + lake known); the sample tools/c1/sample.txt through tools/c1/sweep.py (T118's plan:
# block t118). Canaries --canary move / drop / tint on 0:2300 and on the 3D 1:1203 (the known regions hide no wrong draw), and
# C1_LAG=1 (the original's draw one tick early) on 7:340 (an idle pose a tick off must fail). The whole plan: tools/c1/sweep.py
# outside this script (summary 208); its open findings tools/c1/open_m208.txt.
block c1field t118
t_c1field() {
local d="$OUT/c1field" k
rm -rf "$d"; mkdir -p "$d/port" "$d/port3d" "$d/portlag"
env -u LD_PRELOAD PYTHONPATH="$PYLIB" python3 tools/c1/glrec.py || { echo "FAIL c1field: glrec self-test"; step_failed $LINENO; }
FFD_ORIGINAL=1 FFD_FIELD_TRACE="$PWD/$d/p.ft" FFD_C1_SHOTS="$PWD/$d/port:10,30,60,90" run "c1field_port" 0 --scene field --chapter 0 \
    --map 2300 --no-encounters --mute --android-art --size 640x384 --render-hz 30 --auto-quit 95
env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/c1/field_frame.py "$d/p.ft" "$d/out" --ticks 10,30,60,90 --port "$d/port" \
    --allow 0 --key 0:2300 >"$d/c1.log" 2>&1 || { grep "^c1" "$d/c1.log" | tail -6; echo "FAIL c1field: the frames"; step_failed $LINENO; }
grep -q "emu_fieldtick: .* 0 state mismatches, 0 count mismatches, 0 record mismatches" "$d/c1.log" || { echo "FAIL c1field: the draw pass changed the state"; step_failed $LINENO; }
env -u LD_PRELOAD tail -n 1 "$d/c1.log"
FFD_ORIGINAL=1 FFD_FIELD_TRACE="$PWD/$d/p3d.ft" FFD_C1_SHOTS="$PWD/$d/port3d:20,40" run "c1field_port3d" 0 --scene field --chapter 1 \
    --map 1203 --no-encounters --mute --android-art --size 640x384 --render-hz 30 --auto-quit 45
env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/c1/field_frame.py "$d/p3d.ft" "$d/out3d" --ticks 20,40 --port "$d/port3d" \
    --allow 0 --key 1:1203 >"$d/c1_3d.log" 2>&1 || { grep "^c1" "$d/c1_3d.log" | tail -4; echo "FAIL c1field: the 3D frames"; step_failed $LINENO; }
grep -q "(known: lake sky" "$d/c1_3d.log" || { echo "FAIL c1field: the 3D frames name no known sky / lake"; step_failed $LINENO; }
env -u LD_PRELOAD tail -n 1 "$d/c1_3d.log"
for k in move drop tint; do
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/c1/field_frame.py "$d/p.ft" "$d/can_$k" --ticks 60 --port "$d/port" \
        --allow 0 --canary "$k" >"$d/can_$k.log" 2>&1 || { echo "FAIL c1field: canary $k did not fail"; step_failed $LINENO; }
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/c1/field_frame.py "$d/p3d.ft" "$d/can3d_$k" --ticks 40 --port "$d/port3d" \
        --allow 0 --key 1:1203 --canary "$k" >"$d/can3d_$k.log" 2>&1 || { echo "FAIL c1field: canary $k (3D, known regions) did not fail"; step_failed $LINENO; }
done
# (Milestone 210, T148) 9:450's leaves follow the figure (anchors that follow a chara, scaled by FieldClass+0x14 which only SceneDraw
# writes: field_frame.py now gives the emulated ticks the device's words); canary C1_NO_DRAW_WORDS=1 (the old model: the leaves at the
# view's centre) must fail.
FFD_ORIGINAL=1 FFD_FIELD_TRACE="$PWD/$d/p450.ft" FFD_C1_SHOTS="$PWD/$d/port450:80,90" run "c1field_port450" 0 --scene field --chapter 9 \
    --map 450 --no-encounters --mute --android-art --size 640x384 --render-hz 30 --auto-quit 95
env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/c1/field_frame.py "$d/p450.ft" "$d/out450" --ticks 80,90 --port "$d/port450" \
    --allow 0 --key 9:450 >"$d/c1_450.log" 2>&1 || { grep "^c1" "$d/c1_450.log" | tail -3; echo "FAIL c1field: 9:450's leaves (T148)"; step_failed $LINENO; }
C1_NO_DRAW_WORDS=1 env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/c1/field_frame.py "$d/p450.ft" "$d/can_words" --ticks 80,90 \
    --port "$d/port450" --allow 0 --key 9:450 >"$d/can_words.log" 2>&1 && { echo "FAIL c1field: canary drawwords (no SceneDraw words) did not fail"; step_failed $LINENO; }
env -u LD_PRELOAD tail -n 1 "$d/c1_450.log"
FFD_ORIGINAL=1 FFD_FIELD_TRACE="$PWD/$d/plag.ft" FFD_C1_SHOTS="$PWD/$d/portlag:10,90" run "c1field_portlag" 0 --scene field --chapter 7 \
    --map 340 --no-encounters --mute --android-art --size 640x384 --render-hz 30 --auto-quit 95
C1_LAG=1 env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/c1/field_frame.py "$d/plag.ft" "$d/can_lag" --ticks 10,90 --port "$d/portlag" \
    --allow 0 >"$d/can_lag.log" 2>&1 && { echo "FAIL c1field: canary lag (the original a tick early) did not fail"; step_failed $LINENO; }
env -u LD_PRELOAD PYTHONPATH="$PYLIB" python3 tools/c1/sweep.py "$OUT/t118/plan.txt" "$d/sweep" --sample tools/c1/sample.txt --jobs 4 \
    --bin "$PWD/$BUILD/ffd" >"$d/sweep.log" 2>&1 || { head -n 12 "$d/sweep.log"; echo "FAIL c1field: the sample"; step_failed $LINENO; }
env -u LD_PRELOAD head -n 1 "$d/sweep.log"
# (Milestone 211) the text mask (the original's glyphs come from the Java side: its strings masked from their anchors) and the
# resampled draws' sampling pixels: each canary on its own sample row must fail (14:1426's credits, 4:910's sparkles)
# (Milestone 211) C1 over REAL PLAY: the opening (the new game's map 0 under the confirm grid, as block tick_opening: 2,777 field ticks,
# 9 maps) every 100 ticks; 23 of its 27 field frames match; open (tools/c1/open_m211.txt): 1400 (the airship's shadow: PHASE2.md
# section 2b V8), 1800 / 1900 / 2400 (the tilted world map in flight: the plane a few pixels apart); 2800 = the battle.
printf '0 0 900 - --replay %s\n' "$PWD/$OUT/tick_confirm.txt" >"$d/real_plan.txt"; printf '0 0 900\n' >"$d/real_rows.txt"
env -u LD_PRELOAD PYTHONPATH="$PYLIB" python3 tools/c1/sweep.py "$d/real_plan.txt" "$d/real" --sample "$d/real_rows.txt" --jobs 1 \
    --shots 100,200,300,400,500,600,700,800,900,1000,1100,1200,1300,1500,1600,1700,2000,2100,2200,2300,2500,2600,2700 \
    --bin "$PWD/$BUILD/ffd" >"$d/real.log" 2>&1 || { tail -n 3 "$d/real.log" | cut -c1-400; echo "FAIL c1field: the opening's frames"; step_failed $LINENO; }
env -u LD_PRELOAD tail -n 1 "$d/real.log"
printf '14 1426 0\n' >"$d/can_text.txt"; printf '4 910 0\n' >"$d/can_res.txt"
for k in text:C1_NO_TEXT_MASK res:C1_NO_RESAMPLE; do
    env -u LD_PRELOAD "${k#*:}=1" PYTHONPATH="$PYLIB" python3 tools/c1/sweep.py "$OUT/t118/plan.txt" "$d/can_${k%%:*}" \
        --sample "$d/can_${k%%:*}.txt" --jobs 1 --bin "$PWD/$BUILD/ffd" >"$d/can_${k%%:*}.log" 2>&1 &&
        { echo "FAIL c1field: canary ${k#*:} did not fail"; step_failed $LINENO; }
    grep -q "^c1 sweep: 1 runs x 4 frames, 1 failing" "$d/can_${k%%:*}.log" || { echo "FAIL c1field: canary ${k#*:} did not run"; step_failed $LINENO; }
done
:
}

# (Milestone 215, G4b (2)) C1 over the REPLAYS' field frames (tools/c1/real_play.py: each replay's own start options and script, a shot
# every 50 ticks up to its quit and a sentinel after it): the 14 replays whose every field frame equals the original's must stay so
# (24 replays measured, summary 215; the 10 others carry PHASE2.md 2b V8 / V9 / V10 / V11 or the open list tools/c1/open_m215.txt).
# Canary: --canary move on tick_inn (a primitive moved) must fail.
block c1real tick_fog tick_wmap tick_help tick_party tick_shop
t_c1real() {
local d="$OUT/c1real"
rm -rf "$d"; mkdir -p "$d"
env -u LD_PRELOAD PYTHONPATH="$PYLIB" python3 tools/c1/real_play.py "$OUT" "$d/real" --jobs 4 --bin "$PWD/$BUILD/ffd" \
    --only tick_town,tick_scene,tick_stairs,tick_inn,tick_fog_sunset,tick_wmap,tick_help,tick_party,tick_shop,tick_rest,shake_list,shake_three,shake_drift,t89_60 \
    >"$d/real.log" 2>&1 || { grep "c1=FAIL\|MISMATCH\|NO-TRACE" "$d/real.log" | cut -c1-400 | head -6; echo "FAIL c1real: a replay's field frames"; step_failed $LINENO; }
grep -q "^c1 real play: 14 replays, 0 failing" "$d/real.log" || { echo "FAIL c1real: not 14 replays run"; step_failed $LINENO; }
env -u LD_PRELOAD tail -n 1 "$d/real.log"
env -u LD_PRELOAD PYTHONPATH="$PYLIB" python3 tools/c1/real_play.py "$OUT" "$d/can" --jobs 1 --bin "$PWD/$BUILD/ffd" --only tick_inn \
    --canary move >"$d/can.log" 2>&1 || { echo "FAIL c1real: canary move did not fail"; step_failed $LINENO; }
grep -q "^c1 real play: 1 replays, 0 failing (canary move)" "$d/can.log" || { echo "FAIL c1real: canary move did not run"; step_failed $LINENO; }
:
}

# T145 (Milestone 205, PHASE2.md): Battle Transition "Classic" plays i-mode's own encounter sound (snd.dat 2:8, an MFi file: audio/mfi.h,
# read from assets/imode/gladiators_hall_v1.7.0/snd.dat = the .sp's bytes, tools/imode_snd/extract_snd.py) ONCE, at ModeBattlePause's SE2
# tick, in place of both Android plays (the script's SE 8 dropped at common event 257); New keeps Android's 8 once (T143). (1) The reader:
# ffd --mfi-check prints every event and renders a WAV; tools/t145/check_mfi.py reads the file itself and compares event by event (all
# bytes consumed, track ends, the notes inside the song) + its canary (one value changed -> caught). (2) map 1's random encounter and
# --battle 1 on 701, Classic / New x 60 / 240 Hz: Classic 1 "audio: imode se 8" and no "audio: se 8"; New 1 "audio: se 8", no i-mode;
# FFD_ORIGINAL=1 Classic: the original's two Android starts. Canary FFD_T145_CANARY=1 (Classic plays Android's 8) -> caught.
block t145
t_t145() {
local look hz n t="$OUT/t145" ok=1
rm -rf "$t"; mkdir -p "$t/new" "$t/classic"
printf 'battle_transition = classic\n' >"$t/classic/config.ini"
FFD_LOG_FULL=1 ffd --mfi-check "$t/encounter_imode.wav" >"$OUT/t145_mfi.log" 2>&1 || { echo "FAIL t145: --mfi-check"; tail -3 "$OUT/t145_mfi.log"; ok=0; }
env -u LD_PRELOAD python3 tools/t145/check_mfi.py "$OUT/t145_mfi.log" || ok=0
env -u LD_PRELOAD python3 tools/t145/check_mfi.py "$OUT/t145_mfi.log" --canary >/dev/null && echo "ok   t145 reader canary caught" \
    || { echo "FAIL t145 reader canary not caught"; ok=0; }
env -u LD_PRELOAD python3 tools/imode_snd/extract_snd.py --check >/dev/null || { echo "FAIL t145: snd.dat is not the .sp's"; ok=0; }
printf '%s\n' '30 press right 300' '340 press left 300' '800 quit' >"$t/route_60.txt"
env -u LD_PRELOAD awk '{ if ($2 == "press") print $1 * 4, "press", $3, $4 * 4; else print $1 * 4, $2 }' "$t/route_60.txt" >"$t/route_240.txt"
echo '260 quit' >"$t/b_60.txt"; echo '1040 quit' >"$t/b_240.txt"
t145_one() {  # t145_one <log> <Android starts> <i-mode starts>
    local a i; a=$(grep -cE "^audio: se 8$" "$1"); i=$(grep -cE "^audio: imode se 8$" "$1")
    grep -q "^audio: imode se 2:8 loaded" "$1" || { echo "t145: $(basename "$1"): the i-mode sound not loaded"; return 1; }
    [[ $a == "$2" && $i == "$3" ]] || { echo "t145: $(basename "$1"): $a Android / $i i-mode starts of the encounter sound, want $2 / $3"; return 1; }
}
for look in new classic; do
    for hz in 60 240; do
        n=t145_${look}_$hz
        FFD_ORIGINAL= FFD_SAVE_DIR="$PWD/$t/$look" run $n 0 --mute --scene field --render-hz $hz --replay "$t/route_$hz.txt"
        grep -q "^battle: encounter group" "$OUT/$n.log" || { echo "t145: $n: no encounter"; ok=0; }
        if [[ $look == classic ]]; then
            grep -q "^audio: se 8 dropped (T145" "$OUT/$n.log" && grep -q "^audio: se2 8 -> i-mode" "$OUT/$n.log" && t145_one "$OUT/$n.log" 0 1 || ok=0
        else t145_one "$OUT/$n.log" 1 0 || ok=0; fi
        n=t145_${look}_b_$hz
        FFD_ORIGINAL= FFD_BATTLE_AT=60 FFD_SAVE_DIR="$PWD/$t/$look" run $n 0 --mute --scene field --map 701 --no-encounters --battle 1 \
            --render-hz $hz --replay "$t/b_$hz.txt"
        grep -q "^battle: formation" "$OUT/$n.log" || { echo "t145: $n: no battle"; ok=0; }
        if [[ $look == classic ]]; then t145_one "$OUT/$n.log" 0 1 || ok=0; else t145_one "$OUT/$n.log" 1 0 || ok=0; fi
    done
done
FFD_ORIGINAL=1 FFD_SAVE_DIR="$PWD/$t/classic" run t145_original 0 --mute --scene field --replay "$t/route_60.txt"
t145_one "$OUT/t145_original.log" 2 0 || ok=0
[[ $ok == 1 ]] && echo "ok   t145 (Classic: i-mode's MFi sound once, New: Android's 8 once; 60 / 240 Hz, random + --battle 1; FFD_ORIGINAL the original's two)" \
    || { echo "FAIL t145"; step_failed $LINENO; }
FFD_ORIGINAL= FFD_T145_CANARY=1 FFD_SAVE_DIR="$PWD/$t/classic" run t145_canary 0 --mute --scene field --replay "$t/route_60.txt"
if t145_one "$OUT/t145_canary.log" 0 1 >/dev/null; then echo "FAIL t145 canary not caught"; step_failed $LINENO; else echo "ok   t145 canary caught (Classic played Android's 8)"; fi
:
}
# T98 + T100 + T116 / T75's ALSO (Milestone 183, PHASE2.md; tools/check_t116.py): the top page -- the commands wrap (Save <-> Job), Left ->
# Back -> Change, Right back to the command left (T100); Row opens no page: the hand on the party window, same member = the verified row
# change (the back-row picture 5 i-mode px right), another = the verified swap (T98). The event's PARTY_EDIT (11:500 event 31, the deck's
# "change your party members?"): two columns of five rows, no help box, Right / Left between the columns, a swap with an empty reserve place,
# a second member to the right moved too (T120, Milestone 186: the bench limit deleted).
# Canaries FFD_T100_CANARY=left / wrap, FFD_T98_CANARY=page / row, FFD_T116_CANARY=skip -> check_t116.py fails. Screenshots 640 x 384.
# C3 THE PAD CRAWLER (Milestone 184, PHASE2.md: G2): tools/pad_crawl.py -- every page the pad reaches (the field menu's tree, the
# playtester's save, the battle's lists and targets, the shop, the world map page, the title, the longest names), on each Down x13, Up x13,
# Right x3, Left x3, Down / Up held, Cancel x6: per key the hand's place, the sounds, the page (FFD_CRAWL_LOG, game/pad_crawl.h) and TEXT ROOM.
# Rules: silent / double / noise (T74 / T102 (b): SE 1 per move), gone (the hand lost: T76), quiet_page / quiet_pick (T114), stuck, textroom
# (T105). FAST: the directed routes + every 10th (all with FAST_FULL naming "c3"). Four shards (M188: 159 routes); the canaries (each must fire
# its rule) in block c3_canary. Milestone 188 (PHASE2.md C3's three new rules; T120 (6); T119 (5) / ALSO): nowrap (rule (a): every list
# wraps), margin_up / margin_down (THE SCROLL RULE: Up only), wrong_se (rule (b)), gone everywhere (rule (c)); the probe starts with Up x2,
# Down x2; the BIG STATE (tools/fixtures/max_state.txt: 8 members, every item at 99, every spell and job, the gil cap) and both playtest
# saves on every list; every event screen (each shop kind, PARTY_EDIT with a bench, GAME_CLEAR's save, DIVERGE's 26 rows, the decks).
block c3_0
t_c3_0() {
local f=""; [[ $FAST -eq 1 && " $FAST_FULL " != *" c3 "* ]] && f=--fast
env -u LD_PRELOAD python3 tools/pad_crawl.py run "$OUT/c3_0" $f --shard 0/4 --jobs 3 --ffd "$BUILD/ffd" >"$OUT/c3_0.check" 2>&1 ||
    { tail -25 "$OUT/c3_0.check"; echo "FAIL c3 (the pad crawler, shard 0)"; step_failed $LINENO; }
grep -E "^c3: [0-9]+ routes" "$OUT/c3_0.check"
:
}
block c3_1
t_c3_1() {
local f=""; [[ $FAST -eq 1 && " $FAST_FULL " != *" c3 "* ]] && f=--fast
env -u LD_PRELOAD python3 tools/pad_crawl.py run "$OUT/c3_1" $f --shard 1/4 --jobs 3 --ffd "$BUILD/ffd" >"$OUT/c3_1.check" 2>&1 ||
    { tail -25 "$OUT/c3_1.check"; echo "FAIL c3 (the pad crawler, shard 1)"; step_failed $LINENO; }
grep -E "^c3: [0-9]+ routes" "$OUT/c3_1.check"
:
}
block c3_2
t_c3_2() {
local f=""; [[ $FAST -eq 1 && " $FAST_FULL " != *" c3 "* ]] && f=--fast
env -u LD_PRELOAD python3 tools/pad_crawl.py run "$OUT/c3_2" $f --shard 2/4 --jobs 3 --ffd "$BUILD/ffd" >"$OUT/c3_2.check" 2>&1 ||
    { tail -25 "$OUT/c3_2.check"; echo "FAIL c3 (the pad crawler, shard 2)"; step_failed $LINENO; }
grep -E "^c3: [0-9]+ routes" "$OUT/c3_2.check"
:
}
block c3_3
t_c3_3() {
local f=""; [[ $FAST -eq 1 && " $FAST_FULL " != *" c3 "* ]] && f=--fast
env -u LD_PRELOAD python3 tools/pad_crawl.py run "$OUT/c3_3" $f --shard 3/4 --jobs 3 --ffd "$BUILD/ffd" >"$OUT/c3_3.check" 2>&1 ||
    { tail -25 "$OUT/c3_3.check"; echo "FAIL c3 (the pad crawler, shard 3)"; step_failed $LINENO; }
grep -E "^c3: [0-9]+ routes" "$OUT/c3_3.check"
:
}
for _i in 0 1; do  # (T134 (d), Milestone 196: the canaries in two shards, every other one)
    eval "t_c3_canary_$_i() {
env -u LD_PRELOAD python3 tools/pad_crawl.py run \"\$OUT/c3_canary\" --canaries --shard $_i/2 --jobs 3 --ffd \"\$BUILD/ffd\" >\"\$OUT/c3_canary_$_i.check\" 2>&1 ||
    { grep '^c3: canary' \"\$OUT/c3_canary_$_i.check\"; echo \"FAIL c3 canaries (shard $_i)\"; step_failed \$LINENO; }
grep -E '^c3: canar' \"\$OUT/c3_canary_$_i.check\"
:
}"
    block c3_canary_$_i
done
# T121 THE SYSTEMATIC CHECK (Milestone 189, PHASE2.md): tools/pad_reach.py -- the table of every input the verified pages read (the lists
# each page picks by row, with the size the state fixes: 8 members, the bag's filled places, the spells, the 15 files, the long DIVERGE's
# 26 rows, the top page's 12 places; every row the verified view draws; the pages' touch-only buttons), the routes over the big states
# (the new game, tools/fixtures/max_state.txt, both playtest saves, PARTY_INFO_SWAP's three groups of 8 with guests -- --party-group --,
# the shops, the world map, the story's screens, the battle new and big) holding Down / Up through every list in every column, and the
# gate: every index under the hand once, every view row, every button (game/pad_reach.h "reach:" lines). Four shards (logs only), the
# gate over all of them (block reach), the canary FFD_T120_CANARY=cap (block reach_canary: the gate must fail). Always full size.
for _i in 0 1 2 3 4 5 6 7; do  # (T134 (d), Milestone 196: eight shards, was four)
    eval "t_reach_$_i() {
env -u LD_PRELOAD python3 tools/pad_reach.py run \"\$OUT/reach\" --shard $_i/8 --jobs 3 --ffd \"\$BUILD/ffd\" >\"\$OUT/reach_$_i.check\" 2>&1 ||
    { tail -8 \"\$OUT/reach_$_i.check\"; echo \"FAIL reach (T121's routes, shard $_i)\"; step_failed \$LINENO; }
grep -E '^reach: [0-9]+ routes run' \"\$OUT/reach_$_i.check\"
:
}"
    block reach_$_i
done
block reach reach_0 reach_1 reach_2 reach_3 reach_4 reach_5 reach_6 reach_7
t_reach() {
env -u LD_PRELOAD python3 tools/pad_reach.py check "$OUT/reach" --show >"$OUT/reach.check" 2>&1 ||
    { grep -E '^reach: (FINDING|FAILED)' "$OUT/reach.check" | head -30; echo "FAIL reach (T121: an input the pad does not reach)"; step_failed $LINENO; }
grep -E '^reach: [0-9]+ states' "$OUT/reach.check"
:
}
block reach_canary
t_reach_canary() {
env -u LD_PRELOAD python3 tools/pad_reach.py canary "$OUT/reach_canary" --jobs 3 --ffd "$BUILD/ffd" >"$OUT/reach_canary.check" 2>&1 ||
    { tail -5 "$OUT/reach_canary.check"; echo "FAIL reach canary (FFD_T120_CANARY=cap did not fail the gate)"; step_failed $LINENO; }
grep -E '^reach: canary' "$OUT/reach_canary.check"
:
}
# T72 (Milestone 184): the world map page's list (ENHANCEMENT): the list and Back one loop (Down on the last place -> Back -> the first;
# Up the same backwards), one row of margin while scrolling (the row before / after the hand in view; the scroll bar), long names clipped
# at the text room, the chosen one scrolled. tools/check_t72.py over a walk of both tabs (30 towns, 58 dungeons of scenario 11's world);
# TEXT ROOM over every frame. Canaries FFD_T72_CANARY=skip (the old wrap past Back) / margin (the old view) -> check_t72 fails; room (the
# clip at the frame) -> TEXT ROOM fails.
block t72
t_t72() {
local c
env -u LD_PRELOAD python3 -c '
f, out = 160, ["100 press select"]
for t in range(2):
    for k, n in (("down", 60), ("up", 62)):
        for i in range(n):
            out.append("%d press %s" % (f, k)); f += 10
    out.append("%d press r" % f); f += 40
out.append("1300 screenshot build/test/t72_list.png"); out.append("%d quit" % (f + 20))
print("\n".join(sorted(out, key=lambda l: int(l.split()[0]))))' >"$OUT/t72.txt"
for c in "" skip margin room; do
    FFD_T72_CANARY=$c FFD_ORIGINAL= FFD_TEXTROOM_LOG=1 run "t72${c:+_canary_$c}" 0 --scene field --mute --chapter 11 --map 1 --flag 0:50=1 --item 418 \
        --no-encounters --replay "$OUT/t72.txt"
done
env -u LD_PRELOAD python3 tools/check_t72.py "$OUT/t72.log" >"$OUT/t72.check" || { cat "$OUT/t72.check"; echo "FAIL t72"; step_failed $LINENO; }
grep -qE "^textroom: [0-9]+ texts in windows, 0 violations" "$OUT/t72.log" || { grep '^textroom' "$OUT/t72.log" | head; echo "FAIL t72 text room"; step_failed $LINENO; }
# (Milestone 188: the margin is Up only -- canary FFD_C3_CANARY=downmargin, a Down margin as M184 made it -> check_t72 fails)
FFD_C3_CANARY=downmargin FFD_ORIGINAL= run t72_canary_downmargin 0 --scene field --mute --chapter 11 --map 1 --flag 0:50=1 --item 418 \
    --no-encounters --replay "$OUT/t72.txt"
for c in skip margin downmargin; do
    if env -u LD_PRELOAD python3 tools/check_t72.py "$OUT/t72_canary_$c.log" >/dev/null; then echo "FAIL t72 canary $c not caught"; step_failed $LINENO
    else echo "ok   t72 canary $c caught"; fi
done
# (M185: the canary runs are t72_canary_*: the textroom step over every log leaves canaries out by their name)
if grep -qE "^textroom: [0-9]+ texts in windows, 0 violations" "$OUT/t72_canary_room.log"; then echo "FAIL t72 canary room not caught"; step_failed $LINENO
else echo "ok   t72 canary room caught"; fi
env -u LD_PRELOAD tail -1 "$OUT/t72.check"
:
}
# T120 (Milestone 186, PHASE2.md; URGENT): A PARTY OF 8 BY THE PAD -- tools/check_party8.py. party8_top (new game, --party of 8): the top
# page's member pick walks all 8 (Down / Up, both ends wrap) and the party window scrolls by THE SCROLL RULE (Up keeps the row above in
# view, Down no margin) with blinking arrows while members are hidden; Status on the eighth member; the Row with more than five members
# = THE two-column party page (door A: the deck's page), a bench member swapped in, A twice on a bench member changes its row (T127, M192:
# T120 (8)'s lock deleted), a fighting member's row changed (drawn 5 px right).
# party8_item: a Potion on the eighth member (Up from the first target). party8_deck (11:500, event 31 = Glaive's "change your party
# members?"; door B): the page opens with the hand on the hero talked to, the swap. party8_shop5 / 8 (5 and 8 members): only the fighting
# five in the shop's member column, every picture inside its box (TEXT ROOM picframe / picover: 0 violations). Canaries FFD_T120_CANARY=
# cap / noarrow / row6 / hand -> check_party8.py fails; shopbox (the old help box) -> TEXT ROOM fails. Screenshots 640 x 384.
block party8
t_party8() {
local c k
printf '%s\n' '40 press menu' \
    '74 press down' \
    '86 press down' \
    '98 press down' \
    '110 press confirm' \
    '142 press down' \
    '154 press down' \
    '166 press down' \
    '178 press down' \
    '190 screenshot build/test/party8_list_top.png' \
    '196 press down' \
    '208 press down' \
    '220 press down' \
    '232 screenshot build/test/party8_list_end.png' \
    '238 press down' \
    '250 press up' \
    '262 press up' \
    '274 press up' \
    '286 press up' \
    '298 press up' \
    '310 screenshot build/test/party8_list_up.png' \
    '316 press down' \
    '328 press down' \
    '340 press down' \
    '352 press down' \
    '368 press confirm' \
    '410 screenshot build/test/party8_status_glaive.png' \
    '416 press cancel' \
    '480 press down' \
    '492 press confirm' \
    '534 screenshot build/test/party8_row.png' \
    '540 press right' \
    '552 press confirm' \
    '564 press left' \
    '576 press confirm' \
    '608 screenshot build/test/party8_row_swapped.png' \
    '614 press right' \
    '626 press confirm' \
    '638 press confirm' \
    '660 press cancel' \
    '682 press left' \
    '694 press down' \
    '706 press confirm' \
    '718 press confirm' \
    '750 screenshot build/test/party8_row_back.png' \
    '756 press cancel' \
    '818 quit' >"$OUT/party8_top.txt"
printf '%s\n' '40 press menu' \
    '74 press confirm' \
    '94 press confirm' \
    '114 press confirm' \
    '140 press up' \
    '150 screenshot build/test/party8_item_target.png' \
    '160 press confirm' \
    '210 quit' >"$OUT/party8_item.txt"
printf '%s\n' '60 press confirm' \
    '130 press confirm' \
    '170 press confirm' \
    '230 screenshot build/test/party8_deck_hand.png' \
    '240 press confirm' \
    '260 press left' \
    '280 press confirm' \
    '310 screenshot build/test/party8_deck_swapped.png' \
    '320 press cancel' \
    '380 quit' >"$OUT/party8_deck.txt"
printf '%s\n' '80 press down' '110 press down' '150 screenshot build/test/party8_shop_N.png' '200 quit' >"$OUT/party8_shop.txt"
p8_runs() {  # p8_runs <run suffix> <replay suffix>: the three runs (FFD_T120_CANARY from the caller)
    FFD_ORIGINAL= FFD_MENU_PLACE=1 run "party8_top$1" 0 --scene field --no-encounters --party 0,1,2,3,4,5,6,7 --mute --size 640x384 --replay "$OUT/party8_top$2.txt"
    FFD_ORIGINAL= run "party8_item$1" 0 --scene field --no-encounters --party 0,1,2,3,4,5,6,7 --item 420:3 --hp 7:5 --mute --size 640x384 \
        --replay "$OUT/party8_item$2.txt"
    FFD_ORIGINAL= run "party8_deck$1" 0 --scene field --chapter 11 --map 500 --party 0,1,2,3,4,5,6,7 --flag 1:55=1 --start-event 31 --mute \
        --size 640x384 --replay "$OUT/party8_deck$2.txt"
}
p8_runs "" ""
for k in top item deck; do
    env -u LD_PRELOAD python3 tools/check_party8.py $k "$OUT/party8_$k.log" || { echo "FAIL party8 $k"; step_failed $LINENO; }
done
for k in 5 8; do
    sed "s/_N/_$k/" "$OUT/party8_shop.txt" >"$OUT/party8_shop$k.txt"
    run "party8_shop$k" 0 --scene field --mute --no-encounters --map 507 --start-event 2 --gil 500 --party "$([[ $k == 5 ]] && echo 0,1,2,3,4 || echo 0,1,2,3,4,5,6,7)" \
        --size 640x384 --replay "$OUT/party8_shop$k.txt"
    grep -qE "^textroom: [1-9][0-9]* texts in windows, 0 violations, [1-9][0-9]* pictures" "$OUT/party8_shop$k.log" ||
        { grep '^textroom: ' "$OUT/party8_shop$k.log" | head -4; echo "FAIL party8 shop ($k members): a picture outside its room"; step_failed $LINENO; }
done
for k in top item deck; do env -u LD_PRELOAD grep -v screenshot "$OUT/party8_$k.txt" >"$OUT/party8_${k}_c.txt"; done
for c in cap noarrow row6 hand; do
    (export FFD_T120_CANARY=$c; p8_runs "_canary_$c" "_c")
    if env -u LD_PRELOAD python3 tools/check_party8.py top "$OUT/party8_top_canary_$c.log" >/dev/null &&
        env -u LD_PRELOAD python3 tools/check_party8.py item "$OUT/party8_item_canary_$c.log" >/dev/null &&
        env -u LD_PRELOAD python3 tools/check_party8.py deck "$OUT/party8_deck_canary_$c.log" >/dev/null; then
        echo "FAIL party8 canary $c not caught"; step_failed $LINENO
    else echo "ok   party8 canary $c caught"; fi
done
# T120 (6): no menu / pad file caps the members at a literal five (the drawn rows' min(n, 5) and the canary's own cap aside); canary: a cap
# put back in a copy -> found
p8_caps() { env -u LD_PRELOAD grep -nE "members_\.size\(\)\), 5\)|members_\.size\(\) && r < 5|members_\.size\(\), 5\)" "$@" | env -u LD_PRELOAD grep -v "cap ?"; }
if p8_caps src/game/field_menu*.cpp src/game/pad*.cpp src/game/menu*.cpp; then echo "FAIL party8: a member list capped at five (above)"; step_failed $LINENO
else echo "ok   party8: no member list capped at five"; fi
printf '    const int n = std::min(static_cast<int>(members_.size()), 5);\n' >"$OUT/party8_cap_canary.cpp"
if p8_caps "$OUT/party8_cap_canary.cpp" >/dev/null; then echo "ok   party8 canary (a cap put back) caught"; else echo "FAIL party8 canary (a cap) not caught"; step_failed $LINENO; fi
env -u LD_PRELOAD grep -v screenshot "$OUT/party8_shop8.txt" >"$OUT/party8_shop_c.txt"
FFD_T120_CANARY=shopbox run party8_canary_shopbox 0 --scene field --mute --no-encounters --map 507 --start-event 2 --gil 500 --party 0,1,2,3,4,5,6,7 \
    --size 640x384 --replay "$OUT/party8_shop_c.txt"
if grep -qE "^textroom: [0-9]+ texts in windows, 0 violations" "$OUT/party8_canary_shopbox.log"; then echo "FAIL party8 canary shopbox not caught"; step_failed $LINENO
else echo "ok   party8 canary shopbox caught"; fi
:
}
# T120 (3) / (9) / (10) (Milestone 187): THE AIRSHIP DECK WITH A BENCH, traced against the original (emu_fieldtick 0 mismatches on every run).
# The original's rule, traced: the deck's map event 0 and every hero's event run CALL 32, which hides only the CONTROL member (1:0x1e+k
# = "member k leads"); every other hero stands, in the party table or not (M186's "none stand" came from a run without the story flag
# 1:55). party8_deck_b: door B -- Glaive (event 31) talked to, Yes, the page, Sol <-> Glaive -> Glaive leads, Sol stands on the deck.
# party8_deck_a: door A -- the menu's Row with 8, Sol <-> Glaive -> the deck follows when the menu closes (no talk). party8_deck_6 / _7 /
# _503: 6 and 7 in the table, the second deck map 11:503. tools/check_party8.py stand (FieldScene::DeckLog's "field: members standing"
# lines: every hero but the lead). Canary FFD_T120_CANARY=deck (the lead listed as standing) -> stand fails. Screenshots 640 x 384.
block party8_deck
t_party8_deck() {
local k r
{ printf '%s\n' '60 press confirm' '130 press confirm' '230 screenshot build/test/party8_deck_b_page.png' '240 press confirm' '260 press right' \
    '272 press down' '284 press down' '296 press confirm' '330 screenshot build/test/party8_deck_b_swapped.png' '340 press cancel' '400 press cancel' \
    '480 screenshot build/test/party8_deck_b_after.png' '500 quit'; } >"$OUT/party8_deck_b.txt"
{ printf '%s\n' '40 press menu' '74 press down' '86 press down' '98 press down' '110 press down' '122 press confirm' '170 press confirm' \
    '182 press right' '194 press down' '206 press down' '218 press confirm' '250 screenshot build/test/party8_deck_a_page.png' '260 press cancel' \
    '300 press cancel' '380 screenshot build/test/party8_deck_a_after.png' '400 quit'; } >"$OUT/party8_deck_a.txt"
printf '%s\n' '90 screenshot build/test/party8_deck_N.png' '120 quit' >"$OUT/party8_deck_n.txt"
FFD_FIELD_TRACE="$OUT/party8_deck_b.ft" run party8_deck_b 0 --scene field --mute --chapter 11 --map 500 --start-event 31 --flag 1:55=1 \
    --party 0,1,2,3,4,5,6,7 --no-encounters --size 640x384 --replay "$OUT/party8_deck_b.txt"
FFD_FIELD_TRACE="$OUT/party8_deck_a.ft" run party8_deck_a 0 --scene field --mute --chapter 11 --map 500 --flag 1:55=1 \
    --party 0,1,2,3,4,5,6,7 --no-encounters --size 640x384 --replay "$OUT/party8_deck_a.txt"
for k in 6 7 503; do
    sed "s/_N/_$k/" "$OUT/party8_deck_n.txt" >"$OUT/party8_deck_$k.txt"
    case $k in 6) r="--map 500 --party 0,1,2,3,4,5" ;; 7) r="--map 500 --party 0,1,2,3,4,5,6" ;; *) r="--map 503 --party 0,1,2,3,4,5,6,7" ;; esac
    # shellcheck disable=SC2086
    FFD_FIELD_TRACE="$OUT/party8_deck_$k.ft" run "party8_deck_$k" 0 --scene field --mute --chapter 11 $r --flag 1:55=1 --no-encounters \
        --size 640x384 --replay "$OUT/party8_deck_$k.txt"
done
env -u LD_PRELOAD python3 tools/check_party8.py stand "$OUT/party8_deck_b.log" 7 --swap || { echo "FAIL party8_deck b"; step_failed $LINENO; }
env -u LD_PRELOAD python3 tools/check_party8.py stand "$OUT/party8_deck_a.log" 7 --swap || { echo "FAIL party8_deck a"; step_failed $LINENO; }
for k in 6 7 503; do
    env -u LD_PRELOAD python3 tools/check_party8.py stand "$OUT/party8_deck_$k.log" 0 || { echo "FAIL party8_deck $k"; step_failed $LINENO; }
done
for k in b a 6 7 503; do
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_fieldtick.py orig/android/lib/arm64-v8a/libjniproxy.so \
        orig/android/assets/main.obb "$OUT/party8_deck_$k.ft" >"$OUT/emu_party8_deck_$k.log" 2>&1 || true
    grep -qE "^emu_fieldtick: [1-9][0-9]* ticks, 1 map loads, 0 state mismatches, 0 count mismatches, 0 record mismatches$" "$OUT/emu_party8_deck_$k.log" ||
        { echo "FAIL party8_deck $k: emu_fieldtick"; tail -2 "$OUT/emu_party8_deck_$k.log" | cut -c1-300; step_failed $LINENO; }
    echo "party8_deck_$k: $(env -u LD_PRELOAD tail -1 "$OUT/emu_party8_deck_$k.log")"
done
env -u LD_PRELOAD grep -v screenshot "$OUT/party8_deck_6.txt" >"$OUT/party8_deck_c.txt"
FFD_T120_CANARY=deck run party8_deck_canary 0 --scene field --mute --chapter 11 --map 500 --party 0,1,2,3,4,5 --flag 1:55=1 --no-encounters \
    --size 640x384 --replay "$OUT/party8_deck_c.txt"
if env -u LD_PRELOAD python3 tools/check_party8.py stand "$OUT/party8_deck_canary.log" 0 >/dev/null; then echo "FAIL party8_deck canary deck not caught"; step_failed $LINENO
else echo "ok   party8_deck canary deck caught"; fi
:
}
# T120 (9b)'s rest (Milestone 187): THE SHOP'S MEMBER COLUMN IN EVERY SHOP KIND -- the armour (scenario 0 map 503 event 2), weapon
# (503 event 3) and magic ("who can learn": map 2304 event 1) shops with 8 members at 640 x 384, 1280 x 720 and 1920 x 1080 at 240 Hz:
# TEXT ROOM 0 violations, now with "picgap" (NO TWO TOUCH: two pictures of one window above each other keep one clear i-mode px between
# their cells, so between their ink). Canary FFD_T120_CANARY=shopgap (the rows one px closer) -> violations.
block party8_shops
t_party8_shops() {
local k a sz n
printf '%s\n' '80 press down' '110 press down' '150 screenshot build/test/party8_shops_N.png' '200 quit' >"$OUT/party8_shops.txt"
for k in armour:"--map 503 --start-event 2" weapon:"--map 503 --start-event 3" magic:"--map 2304 --start-event 1"; do
    a=${k#*:}; k=${k%%:*}
    for sz in 640x384 1280x720 "1920x1080 --render-hz 240"; do
        n="party8_shops_${k}_${sz%%x*}"
        sed "s/_N/_${k}_${sz%%x*}/" "$OUT/party8_shops.txt" >"$OUT/$n.txt"
        # shellcheck disable=SC2086
        run "$n" 0 --scene field --mute --no-encounters $a --gil 5000 --party 0,1,2,3,4,5,6,7 --size $sz --replay "$OUT/$n.txt"
        grep -qE "^textroom: [1-9][0-9]* texts in windows, 0 violations, [1-9][0-9]* pictures" "$OUT/$n.log" ||
            { grep '^textroom: ' "$OUT/$n.log" | head -4; echo "FAIL $n: TEXT ROOM"; step_failed $LINENO; }
    done
done
env -u LD_PRELOAD grep -v screenshot "$OUT/party8_shops_weapon_640.txt" >"$OUT/party8_shops_c.txt"
FFD_T120_CANARY=shopgap run party8_shops_canary 0 --scene field --mute --no-encounters --map 503 --start-event 3 --gil 5000 \
    --party 0,1,2,3,4,5,6,7 --size 640x384 --replay "$OUT/party8_shops_c.txt"
if grep -qE "^textroom: [a-z]+ picgap " "$OUT/party8_shops_canary.log"; then echo "ok   party8_shops canary shopgap caught"
else echo "FAIL party8_shops canary shopgap not caught"; step_failed $LINENO; fi
:
}
# T120 (7) (Milestone 187): SAVE + LOAD KEEPS A SWAP, THE BATTLE AFTER A ROW CHANGE. party8_save (world map, --party of 8): the menu's Row
# (the two-column page) Sol <-> Glaive, Glaive to the back row, then Save to File 1; party8_load: the title's Load Game, File 1 ("field:
# loaded party 7b 1 2 3 4 5 6 0"), then battle 1 (FFD_BATTLE_AT): Glaive fights first in the back row, Sol (benched) does not; the battle
# under emu_ticks (0 mismatches). Canary FFD_T120_CANARY=load (places 0 / 7 swapped back after the load) -> check_party8.py load fails.
block party8_save
t_party8_save() {
printf '%s\n' '40 press menu' '74 press down' '86 press down' '98 press down' '110 press down' '122 press confirm' '150 press confirm' \
    '162 press right' '174 press down' '186 press down' '198 press confirm' '215 press left' '225 press up' '235 press up' '245 press confirm' \
    '255 press confirm' '270 screenshot build/test/party8_save_row.png' '280 press cancel' '300 press cancel' '340 press menu' '380 press up' \
    '390 press up' '400 press up' '410 press confirm' '440 press confirm' '470 press confirm' '490 press cancel' '520 quit' >"$OUT/party8_save.txt"
{ printf '%s\n' '340 press start' '400 press down' '420 press confirm' '470 press confirm' '510 press confirm' '540 press confirm' \
    '1000 screenshot build/test/party8_load_battle.png' '2450 quit'; for f in $(seq 900 20 2400); do echo "$f press confirm"; done; } |
    env -u LD_PRELOAD sort -n >"$OUT/party8_load.txt"
rm -rf "$OUT/party8_save_dir"; mkdir -p "$OUT/party8_save_dir"
FFD_SAVE_DIR="$PWD/$OUT/party8_save_dir" run party8_save 0 --scene field --no-encounters --mute --size 640x384 --party 0,1,2,3,4,5,6,7 \
    --replay "$OUT/party8_save.txt"
grep -qF "menu: saved" "$OUT/party8_save.log" || { echo "FAIL party8_save: not saved"; step_failed $LINENO; }
cp -r "$OUT/party8_save_dir" "$OUT/party8_save_dir_c"
FFD_BATTLE_AT=380 FFD_BTL_TRACE="$OUT/party8_load.btl" FFD_SAVE_DIR="$PWD/$OUT/party8_save_dir" run party8_load 0 --no-encounters --mute \
    --size 640x384 --battle 1 --replay "$OUT/party8_load.txt"
env -u LD_PRELOAD python3 tools/check_party8.py load "$OUT/party8_load.log" || { echo "FAIL party8_load"; step_failed $LINENO; }
env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_ticks.py orig/android/lib/arm64-v8a/libjniproxy.so \
    orig/android/assets/main.obb "$OUT/party8_load.btl" >"$OUT/emu_ticks_party8_load.log" 2>&1 || true
grep -qE "^emu_ticks: [1-9][0-9]* steps compared, [0-9]+ widget results applied, 0 mismatches" "$OUT/emu_ticks_party8_load.log" ||
    { echo "FAIL party8_load: emu_ticks"; tail -2 "$OUT/emu_ticks_party8_load.log"; step_failed $LINENO; }
echo "party8_load: $(env -u LD_PRELOAD tail -1 "$OUT/emu_ticks_party8_load.log")"
env -u LD_PRELOAD grep -v screenshot "$OUT/party8_load.txt" >"$OUT/party8_load_c.txt"
FFD_T120_CANARY=load FFD_BATTLE_AT=380 FFD_SAVE_DIR="$PWD/$OUT/party8_save_dir_c" run party8_load_canary 0 --no-encounters --mute \
    --size 640x384 --battle 1 --replay "$OUT/party8_load_c.txt"
if env -u LD_PRELOAD python3 tools/check_party8.py load "$OUT/party8_load_canary.log" >/dev/null; then echo "FAIL party8_load canary load not caught"; step_failed $LINENO
else echo "ok   party8_load canary load caught"; fi
:
}
block t116
t_t116() {
local c k v
{ echo '40 press menu'; printf '%s\n' '140 press down' '146 press down' '152 press down' '158 press down' '190 press confirm' '210 press confirm' \
    '230 press confirm' '250 screenshot build/test/t98_row_back.png' '300 press down' '320 press confirm' '335 screenshot build/test/t98_pick.png' \
    '340 press down' '360 press confirm' '400 press cancel' '440 press left' '450 screenshot build/test/t100_back.png' '460 press left' \
    '470 screenshot build/test/t100_change.png' '480 press confirm' '500 press right' '520 press right' '540 press down' '550 press down' \
    '560 press down' '570 press down' '580 press up' '600 quit'; } >"$OUT/t116_top.txt"
printf '%s\n' '60 press confirm' '130 press confirm' '170 press confirm' '230 screenshot build/test/t116_event.png' '240 press right' \
    '260 press confirm' '280 press left' '300 press confirm' '330 screenshot build/test/t116_swapped.png' '340 press down' '360 press down' \
    '380 press right' '400 press confirm' '420 press right' '440 press down' '460 press confirm' '500 press cancel' '560 quit' >"$OUT/t116_event.txt"
mkdir -p "$OUT/t116_save"
FFD_MENU_PLACE=1 run t116_top 0 --scene field --no-encounters --party 0,6,1,7 --mute --size 640x384 --replay "$OUT/t116_top.txt"
FFD_ORIGINAL= FFD_MENU_PLACE=1 FFD_SAVE_DIR="$PWD/$OUT/t116_save" run t116_event 0 --scene field --chapter 11 --map 500 --party 0,1,2,3,4 \
    --start-event 31 --mute --size 640x384 --replay "$OUT/t116_event.txt"
env -u LD_PRELOAD python3 tools/check_t116.py top "$OUT/t116_top.log" || { echo "FAIL t116 top (T98 / T100)"; step_failed $LINENO; }
env -u LD_PRELOAD python3 tools/check_t116.py event "$OUT/t116_event.log" || { echo "FAIL t116 event (T116)"; step_failed $LINENO; }
env -u LD_PRELOAD python3 tools/imode_menu/check_pages.py "$OUT/t116_top.log" "$OUT/t116_event.log" || { echo "FAIL t116 pages"; step_failed $LINENO; }
env -u LD_PRELOAD grep -v screenshot "$OUT/t116_top.txt" >"$OUT/t116_top_c.txt"
env -u LD_PRELOAD grep -v screenshot "$OUT/t116_event.txt" >"$OUT/t116_event_c.txt"
for c in T100=left T100=wrap T98=page T98=row; do
    k=${c%%=*} v=${c#*=}
    (export "FFD_${k}_CANARY=$v"; FFD_MENU_PLACE=1 run "t116_canary_$v" 0 --scene field --no-encounters --party 0,6,1,7 --mute --replay "$OUT/t116_top_c.txt")
    if env -u LD_PRELOAD python3 tools/check_t116.py top "$OUT/t116_canary_$v.log" >/dev/null; then echo "FAIL t116 canary $c not caught"; step_failed $LINENO
    else echo "ok   t116 canary $c caught"; fi
done
for v in skip; do
    mkdir -p "$OUT/t116_save_$v"
    FFD_ORIGINAL= FFD_T116_CANARY=$v FFD_MENU_PLACE=1 FFD_SAVE_DIR="$PWD/$OUT/t116_save_$v" run "t116_canary_$v" 0 --scene field --chapter 11 \
        --map 500 --party 0,1,2,3,4 --start-event 31 --mute --replay "$OUT/t116_event_c.txt"
    if env -u LD_PRELOAD python3 tools/check_t116.py event "$OUT/t116_canary_$v.log" >/dev/null; then echo "FAIL t116 canary $v not caught"; step_failed $LINENO
    else echo "ok   t116 canary $v caught"; fi
done
:
}
# T106 + T107 (Milestone 181, PHASE2.md): no key / button hint drawn on any menu page (the keys live on the Controls page's table):
# Status's hint box gone (its second page's windows to the bottom margin, the first page's Equip OK box 23 tall), the formation's hint
# line, Config's whole bottom box (each row's description on the Help pages' fourth page "Settings"), the tab bar's and the remap page's
# key labels, the Controls page's two navigation lines (its window to the bottom margin), the name entry's key line; game/text_room's
# "keyhint" rule over every run (tools/imode_menu/check_textroom.py). T107: Party Position is the Battle tab's sixth row ("config: rows").
# Screenshots at 640 x 384 and 1280 x 720. Canaries FFD_T106_CANARY= status / formation / config (the old hints) -> check_textroom fails;
# FFD_T107_CANARY=display (the row on Display) -> the rows check fails.
block t106
t_t106() {
local c sz
printf '%s\n' '40 press menu' '60 press down' '65 press down' '70 press down' '85 press confirm' '100 press confirm' \
    '115 screenshot build/test/t106_status1_SZ.png' '120 press right' '135 screenshot build/test/t106_status2_SZ.png' '140 press cancel' \
    '160 press down' '170 press confirm' '190 screenshot build/test/t106_formation_SZ.png' '200 press cancel' '220 press down' '230 press confirm' \
    '250 screenshot build/test/t106_config_battle_SZ.png' '260 press r' '266 press r' '272 press r' '290 screenshot build/test/t106_config_display_SZ.png' \
    '300 press l' '306 press l' '312 press l' '320 press down' '326 press down' '332 press down' '338 press down' '344 press down' '350 press down' \
    '360 press confirm' '380 screenshot build/test/t106_controls_SZ.png' '390 press r' '396 press r' '402 press r' \
    '420 screenshot build/test/t106_settings_help_SZ.png' '430 press cancel' '450 press cancel' '470 press cancel' '500 quit' | late >"$OUT/t106_in.txt"
for sz in 640x384 1280x720; do
    sed "s/_SZ/_$sz/" "$OUT/t106_in.txt" >"$OUT/t106_$sz.txt"
    FFD_MENU_PLACE=1 run "t106_$sz" 0 --scene field --no-encounters --mute --party 0,6,1,7 --size "$sz" --replay "$OUT/t106_$sz.txt"
done
env -u LD_PRELOAD grep -v screenshot "$OUT/t106_in.txt" >"$OUT/t106_c.txt"
for c in status config; do
    FFD_T106_CANARY=$c run "t106_canary_$c" 0 --scene field --no-encounters --mute --party 0,6,1,7 --replay "$OUT/t106_c.txt"
done
# (M183: the two-column formation page is the event's PARTY_EDIT only -- T98 draws the top page's Row on the top page)
printf '%s\n' '60 press confirm' '130 press confirm' '170 press confirm' '230 press down' '300 quit' >"$OUT/t106_ev.txt"
FFD_T106_CANARY=formation run "t106_canary_formation" 0 --scene field --chapter 11 --map 500 --party 0,1,2,3,4 --start-event 31 --mute \
    --replay "$OUT/t106_ev.txt"
FFD_T107_CANARY=display run t107_canary 0 --scene field --no-encounters --mute --party 0,6,1,7 --replay "$OUT/t106_c.txt"
env -u LD_PRELOAD python3 tools/imode_menu/check_textroom.py "$OUT/t106_640x384.log" "$OUT/t106_1280x720.log" >"$OUT/t106.check" 2>&1 &&
    env -u LD_PRELOAD python3 tools/imode_menu/check_pages.py "$OUT/t106_640x384.log" >>"$OUT/t106.check" 2>&1 && env -u LD_PRELOAD tail -1 "$OUT/t106.check" ||
    { env -u LD_PRELOAD grep -E '^FAIL|OPEN' "$OUT/t106.check" | head -6; echo "FAIL t106"; step_failed $LINENO; }
t106_rows() {  # the Battle tab ends with Party Position, Display has none
    grep -qF "config: rows Battle: Battle mode | Battle speed | Battle messages | Cursor location | Battle Transition | Party Position | Help" "$1" &&
        grep -qE "^config: rows Display: Screen \| Window size \| Screen Shape \| FPS Cap \| VSync \| Language \| Help" "$1"
}
t106_rows "$OUT/t106_640x384.log" && grep -qF "config: controls Settings" "$OUT/t106_640x384.log" ||
    { echo "FAIL t106: Party Position not the Battle tab's last row, or no Settings page"; grep "config: rows\|config: controls" "$OUT/t106_640x384.log" | head; step_failed $LINENO; }
for c in status formation config; do
    env -u LD_PRELOAD python3 tools/imode_menu/check_textroom.py "$OUT/t106_canary_$c.log" >"$OUT/t106_canary_$c.check" 2>&1 || true
    if env -u LD_PRELOAD grep -q "^FAIL.*keyhint" "$OUT/t106_canary_$c.check"; then echo "ok   t106 canary $c caught"
    else echo "FAIL t106 canary $c not caught"; step_failed $LINENO; fi
done
if t106_rows "$OUT/t107_canary.log"; then echo "FAIL t107 canary (the row on Display) not caught"; step_failed $LINENO; else echo "ok   t107 canary caught"; fi
:
}
# T105's first part (Milestone 181, PHASE2.md): THE ONE RULE for a text too long for its window -- one line, clipped at the room, scrolled
# side to side (game/text_room Marquee / FitLine, render::ClipRect; the check sees the clipped ink only) -- in the menu pages' help boxes
# (FieldMenu::T26Help: Equipment, Ability, Magic, the formation): the text that does not fit the box's lines is never drawn below it. The
# playtester's weapon list one row at a time (12 helps, 3 longer than the box): check_textroom 0 violations, every scrolled text moves
# (an offset > 0 logged). Canaries FFD_T105_CANARY= wrap (the old wrap past the box -> "room") / frozen (no scroll) -> fail.
block t105
t_t105() {
local t="$PWD/$OUT/t105_saves" c i f
rm -rf "$t"
{ printf '%s\n' '420 press start' '480 press confirm' '530 press left' '560 press confirm' '820 press confirm' '1020 press menu' '1080 press down' \
    '1090 press down' '1100 press confirm' '1140 press confirm' '1200 press confirm'
  for i in $(seq 0 11); do f=$((1240 + i * 150)); echo "$f press down"; done; echo "2960 screenshot build/test/t105_scroll.png"; echo '3100 quit'; } >"$OUT/t105.txt"
for c in "" wrap frozen; do
    mkdir -p "$t/s$c"; cp tools/fixtures/t66_playtest_save.bin "$t/s$c/save.bin"
    FFD_ORIGINAL= FFD_T105_CANARY=$c FFD_SAVE_DIR="$t/s$c/" run "t105${c:+_canary_$c}" 0 --scene game --mute --replay "$OUT/t105.txt"
done
t105_ok() {  # t105_ok <log>: no text out of its room, at least one scrolled text, each one moving
    env -u LD_PRELOAD python3 tools/imode_menu/check_textroom.py "$1" >/dev/null 2>&1 || return 1
    env -u LD_PRELOAD python3 - "$1" <<'PY'
import re, sys
offs = {}
for l in open(sys.argv[1], errors="replace"):
    m = re.match(r"textroom: scroll '(.*)' room (\d+) offset (\d+)$", l.rstrip("\n"))
    if m:
        offs.setdefault(m.group(1), set()).add(int(m.group(3)))
still = [t for t, o in offs.items() if max(o) == 0]
print("t105: %d scrolled texts, %d without a move" % (len(offs), len(still)))
sys.exit(0 if offs and not still else 1)
PY
}
t105_ok "$OUT/t105.log" && echo "ok   t105 (long help texts scroll inside their boxes)" || { echo "FAIL t105"; step_failed $LINENO; }
for c in wrap frozen; do
    if t105_ok "$OUT/t105_canary_$c.log" >/dev/null; then echo "FAIL t105 canary $c not caught"; step_failed $LINENO; else echo "ok   t105 canary $c caught"; fi
done
:
}
block target_attack
t_target_attack() {
target_battle target_attack 1 1 300 confirm 310 right 314 @target_attack 318 down 324 confirm 900 quit -- --battle 1 --party 0,6
saw target_attack "battle: Sol -> Diana: "
:
}
block stairs_reentry
t_stairs_reentry() {
# Re-entry: with flag 1:153 (set at the end of event 7) the auto event 0 writes the same seven cells on map load.
run stairs_reentry 0 --scene field --map 600 --flag 1:153=1 --pos 13,43 --no-encounters --mute --auto-quit 90
[[ $(grep -c "event: MAP_WRITE 1x1 .*(event 0)" "$OUT/stairs_reentry.log") -eq 7 ]] &&
    grep -qF "event: MAP_WRITE 1x1 layer 0 at (12,42) = 331 (event 0)" "$OUT/stairs_reentry.log" ||
    { echo "FAIL stairs_reentry: event 0's seven MAP_WRITE lines"; step_failed $LINENO; }
:
}

# 5b'. World map: CheckMovePass collision and SetMapChange town entry.
#      Start (67,67): walk east 5 / south 3 (open plains and forest), back,
#      then one step south from the start onto the town (event 17,
#      range_in_trigger -> CALL common 260 -> MAP_CHANGE 500), then push
#      west into the rock wall (blocked at x 30) and east (blocked at 34).
if [[ -f assets/imode_chips/mc13_0.txt ]]; then
    town_chips="field: chip image 0 = assets/imode_chips/mc13_0.png (512x512, 32 px chips, i-mode override, GL_NEAREST, 7/256 chips from mc13_0.dat, 224 from the i-mode extract)"
else
    town_chips="field: chip image 0 = assets/imode/chapter3_v1.3.0/sp/tilesets/z14_2_1_0.png (512x512, 32 px chips, i-mode override, GL_NEAREST, 11/256 chips from mc13_0.dat)"
fi
# (Milestone 77: the hero walks on its record (MoveCharaControl): field_constant +0x37[speed 3] = 6 ticks per cell
# (was the port's 8), and control starts once +0xfbd0 reaches 0x10 (16 ticks after the field starts); the
# presses are timed for that: 5 steps east, 3 south, 3 north, 5 west.)
cat >"$OUT/field.txt" <<'SCRIPT'
10  press right 80
100 press down 32
160 press up 32
220 press left 56
300 screenshot build/field_test.png        # world map, i-mode chips + Sol
310 press down 4
420 press left 80
520 press right 120
660 screenshot build/test/town.png
670 press up 160
850 screenshot build/test/town_npc.png
860 quit
SCRIPT
block field
t_field() {
run field 0 --scene field --no-encounters --replay "$OUT/field.txt"
:
}
block field_draw_canary
t_field_draw_canary() {
# Milestone 92: the field draw-check canary (the renderer drops the part flip) must mismatch.
env -u LD_PRELOAD grep -v screenshot "$OUT/field.txt" >"$OUT/field_canary.txt"
FFD_DRAW_CANARY=1 run field_draw_canary 0 --scene field --no-encounters --replay "$OUT/field_canary.txt"
grep -qP "field: draw-check .*, [1-9][0-9]* mismatches" "$OUT/field_draw_canary.log" &&
    echo "ok   field draw-check canary (the part flip dropped) mismatches" || { echo "FAIL field draw-check canary: no mismatch"; step_failed $LINENO; }
:
}
block field_check field
t_field_check() {
for want in "field: map 1 (155x142, 4 layers, info 44179 bytes, 23 events), bgm 21, start (67,67) layer 0" \
            "field: hero at (72,67) step 5" "field: hero at (72,70) step 8" "field: hero at (67,67) step 16" \
            "event: start 17 (range at (67,68), range_in_trigger, 2 lines)" \
            "field: SetMapChange map 500 layer 0 (33,33) dir 0 (from map 1)" \
            "field: map 500 (58x45, 4 layers, info 13125 bytes, 28 events), bgm 18, start (33,33) layer 0" \
            "field: blocked left at (30,33) layer 0 (terrain)" "field: blocked right at (34,33) layer 0 (terrain)" \
            "audio: bgm 18 (snd0_18.dat" \
            "field: chara sheet fldchr53_0.dat = assets/imode/chapter3_v1.3.0/sp/field_sprites/z11_053.png (64x72, i-mode override, GL_NEAREST)" \
            "field: 21 charas, 20 appear, hidden: 16" \
            "$town_chips" \
            "field: field_constant.dat oblique 40 (0..90), zoom 3072 (2048..4096), fog angle 70 colour 192,208,255" \
            "field: view mode 3D (oblique 40, zoom 3072)" "field: view mode flat (map 500 loads)"; do
    grep -qF "$want" "$OUT/field.log" || { echo "FAIL field: missing '$want'"; step_failed $LINENO; }
done
# The rock wall really stopped the hero: no step ever reached x 29.
! grep -q "hero at (29,33)" "$OUT/field.log" || { echo "FAIL field: walked through the rock wall"; step_failed $LINENO; }
:
}

# 5c'. Esc = window toggle (not Cancel): fullscreen at the desktop size,
# 5c. Random encounters (common event 262 on the world map, reading the
#     map's encounter areas, live ratio and the step-end trigger 0x13
#     through GetReference kinds 5 / 6 / 14 / 17 / 18): walking from the
#     Prologue start meets a battle, which opens with the world maps'
#     encounter effect (opcode 0x74: type 3, Blur), SE 8, then the battle.
printf '%s\n' '30 press right 400' '440 press down 400' '850 press left 400' '1260 press up 400' \
    '1700 quit' >"$OUT/encount.txt"
{ grep -v quit "$OUT/encount.txt"; for f in $(seq 940 20 2680); do echo "$f press confirm"; done; echo "4200 quit"; } >"$OUT/encount_long.txt"
block encount
t_encount() {
run encount 0 --scene field --replay "$OUT/encount.txt"
for want in "field: encounter effect set to 3 (param 24)" "audio: se 8" "field: encounter effect 3" "field: encounter effect 6/45: 32 ticks" \
            "battle: formation " "battle: background btlbg"; do
    grep -qF "$want" "$OUT/encount.log" || { echo "FAIL encount: missing '$want'"; step_failed $LINENO; }
done
! grep -q "GetReference kind \(5\|6\|14\|18\) .*type [0-4] index [0-4]) not modelled" "$OUT/encount.log" ||
    { echo "FAIL encount: unmodelled encounter reference"; grep "not modelled" "$OUT/encount.log"; step_failed $LINENO; }
:
}

# T5 (b)-(h) + T7 + T9 (Milestone 147): every controller input through the REAL controller path. tools/pad_cases.py's cases attach SDL
# virtual game controllers (FFD_VPAD: the platform's test driver; Xbox, PlayStation and Switch by their ids) and set buttons / axes by frame,
# so SDL's events, MapButton, StickAxis, the trigger axes and the release on unplugging / losing the focus all run. FFD_KEY_LOG=1: every
# press / release the ticks see. Each case wants its log lines in order (the menu opened, the pass key, auto on / off, Cannot run, the pause,
# the mini map's size, the lead, the Save button, the world-map button by Back, the controls page's groups, the game's help pages) and none of
# the forbidden ones (R alone passes, the dead zone, the right stick, events). FFD_HELP_DUMP: no touch word left in the help pages (T7).
# Canaries: FFD_PAD_CANARY=map (the pad's X sent as Y) on b_auto and =release (the first release dropped) on f_release must fail.
# Screenshots build/test/vpad_*.png (the controls page, the help text, the mini map's sizes, the lead, the world-map button's label).
mkdir -p "$OUT/pad"
env -u LD_PRELOAD python3 tools/pad_cases.py list "$OUT/pad" >"$OUT/pad/cases.lst"
pad_cases() {  # pad_cases <regex of case names>: run and check them
    local n e dash a
    while read -r n e dash a; do
        case $e in  # (the case's own setting, for this run only)
            FFD_ORIGINAL=) FFD_ORIGINAL= FFD_KEY_LOG=1 FFD_VPAD="$PWD/$OUT/pad/$n.plan" run "vp_$n" 0 $a --replay "$OUT/pad/$n.txt" </dev/null ;;
            FFD_HELP_DUMP=1) FFD_HELP_DUMP=1 FFD_KEY_LOG=1 FFD_VPAD="$PWD/$OUT/pad/$n.plan" run "vp_$n" 0 $a --replay "$OUT/pad/$n.txt" </dev/null ;;
            *) FFD_KEY_LOG=1 FFD_VPAD="$PWD/$OUT/pad/$n.plan" run "vp_$n" 0 $a --replay "$OUT/pad/$n.txt" </dev/null ;;
        esac
        env -u LD_PRELOAD python3 tools/pad_cases.py check "$OUT/pad" "$n" "$OUT/vp_$n.log" || step_failed "pad $n"
    done < <(grep -E "^($1) " "$OUT/pad/cases.lst")
}
block pad_field
t_pad_field() { pad_cases 'f_(menu|dpad|stick|diagonal|pause|minimap|nothing|event)[a-z_]*'; :; }
block pad_field2
t_pad_field2() { pad_cases 'f_(lead|save|world|unplug|focus|release)[a-z_]*'; :; }
block pad_battle
t_pad_battle() { pad_cases 'b_[a-z_]*'; :; }
block pad_menus
t_pad_menus() {
pad_cases 'm_[a-z_]*'
FFD_PAD_CANARY=map FFD_KEY_LOG=1 FFD_VPAD="$PWD/$OUT/pad/b_auto.plan" run vp_canary_map 0 $(grep "^b_auto " "$OUT/pad/cases.lst" | cut -d' ' -f4-) \
    --replay "$OUT/pad/b_auto.txt"
if env -u LD_PRELOAD python3 tools/pad_cases.py check "$OUT/pad" b_auto "$OUT/vp_canary_map.log" >/dev/null; then echo "FAIL pad canary map: passed"; step_failed "pad canary map"
else echo "ok   pad canary map (X sent as Y) found"; fi
FFD_PAD_CANARY=release FFD_KEY_LOG=1 FFD_VPAD="$PWD/$OUT/pad/f_release.plan" run vp_canary_release 0 $(grep "^f_release " "$OUT/pad/cases.lst" | cut -d' ' -f4-) \
    --replay "$OUT/pad/f_release.txt"
if env -u LD_PRELOAD python3 tools/pad_cases.py check "$OUT/pad" f_release "$OUT/vp_canary_release.log" >/dev/null; then echo "FAIL pad canary release: passed"
    step_failed "pad canary release"; else echo "ok   pad canary release (a release dropped) found"; fi
# T35 (Milestone 170): one original touch line back in the help (2:12 "Sliding the screen ...") -> m_help's touch-word scan must fail
FFD_T35_CANARY=1 FFD_HELP_DUMP=1 FFD_KEY_LOG=1 FFD_VPAD="$PWD/$OUT/pad/m_help.plan" run vp_canary_t35 0 $(grep "^m_help " "$OUT/pad/cases.lst" | cut -d' ' -f4-) \
    --replay "$OUT/pad/m_help.txt"
if env -u LD_PRELOAD python3 tools/pad_cases.py check "$OUT/pad" m_help "$OUT/vp_canary_t35.log" >/dev/null; then echo "FAIL pad canary t35: passed"
    step_failed "pad canary t35"; else echo "ok   pad canary t35 (a touch line back) found"; fi
:
}


# 5d. Save / load on the original's save.bin (Milestone 108: game/save_bin.cpp, the verified save scene of
#     game/save_flow.cpp): Save from the world map menu (File 1), the title's Load Game (the list, the file's Yes / No,
#     "Load complete."), Quick Save (the suspend image, back to the title) and Resume (No is preselected). The loaded
#     runs' field ticks go to suite_fieldtick: the original loads the same image. Start pauses the field.
printf '%s\n' '30 press right 36' '100 press menu' '140 press up' '150 press up' \
    '160 press up' '170 press confirm' '190 screenshot build/test/save_ask.png' '200 press confirm' \
    '215 screenshot build/test/save_done.png' '240 press confirm' '260 press cancel' '280 press start' \
    '290 press right 60' '300 screenshot build/test/field_pause.png' '360 press start' '420 quit' | late >"$OUT/save.txt"
block save
t_save() {
FFD_SAVE_DIR="$PWD/$OUT/save_test" run save 0 --scene field --no-encounters --replay "$OUT/save.txt"
for want in "menu: saved" "field: save map 1 (70,67) layer 0" "field: paused" "field: resumed"; do
    grep -qF "$want" "$OUT/save.log" || { echo "FAIL save: missing '$want'"; step_failed $LINENO; }
done
awk '/^field: paused/{p=1;next} /^field: resumed/{exit} p&&/^field: hero at/{f=1} END{exit f}' "$OUT/save.log" ||
    { echo "FAIL save: the hero moved while paused"; step_failed $LINENO; }
:
}
block load save
t_load() {
printf '%s\n' '340 press start' '400 press down' '420 press confirm' '460 screenshot build/test/load_list.png' '470 press confirm' \
    '500 screenshot build/test/load_ask.png' '510 press confirm' '540 press confirm' '660 press right 60' \
    '800 screenshot build/test/loaded.png' '860 quit' >"$OUT/load.txt"
FFD_FIELD_TRACE="$OUT/tick_load.ft" FFD_SAVE_DIR="$PWD/$OUT/save_test" run load 0 --no-encounters --replay "$OUT/load.txt"
for want in 'title: select "Load Game"' "save screen: load file 1" "field: loaded save: map 1 (70,67) layer 0"; do
    grep -qF "$want" "$OUT/load.log" || { echo "FAIL load: missing '$want'"; step_failed $LINENO; }
done
:
}
printf '%s\n' '40 press left 40' '100 press menu' '135 press up' '140 press up' '145 press up' '150 press up' '160 press confirm' \
    '180 press confirm' '200 screenshot build/test/quick_saved.png' '210 press confirm' '260 quit' | late >"$OUT/quick.txt"
block quick load
t_quick() {
FFD_SAVE_DIR="$PWD/$OUT/save_test" run quick 0 --scene field --no-encounters --replay "$OUT/quick.txt"
grep -qF "field: quick save -> title" "$OUT/quick.log" || { echo "FAIL quick save"; step_failed $LINENO; }
:
}
printf '%s\n' '340 press start' '400 press confirm' '450 screenshot build/test/resume_ask.png' '460 press up' '470 press confirm' \
    '500 press confirm' '660 press right 60' '860 quit' >"$OUT/resume.txt"
block resume quick
t_resume() {
FFD_FIELD_TRACE="$OUT/tick_resume.ft" FFD_SAVE_DIR="$PWD/$OUT/save_test" run resume 0 --no-encounters --replay "$OUT/resume.txt"
grep -qF "field: loaded quick save: map 1 (63,67)" "$OUT/resume.log" ||
    { echo "FAIL resume: quick save not loaded"; step_failed $LINENO; }
# T6 (user): the page asks only "Resume game?", in every language (nothing is deleted). Canary: the original's whole text.
resume_asks() { grep -cE "^save screen: asks (\[0\] 再開しますか？|\[1\] Resume game\?|\[2\] Voulez-vous continuer \?|\[3\] 确认要继续吗？|\[4\] 確認要繼續嗎？|\[5\] [^.]*\?)$" "$OUT/$1.log" || true; }
[[ $(resume_asks resume) == 6 ]] || { echo "FAIL resume: the page's question"; grep "asks \[" "$OUT/resume.log"; step_failed $LINENO; }
printf '%s\n' '340 press start' '400 press confirm' '460 quit' >"$OUT/resume_canary.txt"
FFD_RESUME_CANARY=1 FFD_SAVE_DIR="$PWD/$OUT/save_test" run resume_canary 0 --no-encounters --replay "$OUT/resume_canary.txt"
{ grep -q "asks \[1\] Quicksave data will be deleted" "$OUT/resume_canary.log" && [[ $(resume_asks resume_canary) == 0 ]]; } || { echo "FAIL resume canary"; step_failed $LINENO; }
:
}
block castle
t_castle() {
# The same in a castle: the suspend image keeps every chara where it stood.
rm -rf "$OUT/castle_save"
FFD_SAVE_DIR="$PWD/$OUT/castle_save" run castle_quick 0 --scene field --map 600 --no-encounters --replay "$OUT/quick.txt"
FFD_FIELD_TRACE="$OUT/tick_castle.ft" FFD_SAVE_DIR="$PWD/$OUT/castle_save" run castle_resume 0 --no-encounters --replay "$OUT/resume.txt"
grep -qF "field: loaded quick save: map 600" "$OUT/castle_resume.log" || { echo "FAIL castle resume"; step_failed $LINENO; }
:
}
# T6 (Milestone 145): the "Autosave" entry first in the title's Load list (game/save_screen.cpp; always on since T45, M158; off under
# FFD_ORIGINAL, on here: FFD_ORIGINAL=). Only an autosave (a quick save, no file): Load is offered, the entry shown, picked -> the original's Resume page, Back -> the
# list (hand on the entry), picked again -> Yes -> the quick save loaded; three times in a row from the same folder (nothing deleted), and the
# third load's state (the field trace's G line) word for word the Resume's from a copy of the same folder. The autosave after a won and an
# escaped battle (battle_columns' runs): resumed, the party where the last "suspend save" line put it. A damaged image (its checksum byte
# changed): no entry. The field menu's save page: no entry. Canaries FFD_AUTOSAVE_CANARY= save (the entry in the save page) / stale (the
# autosaves after the first dropped: the escaped battle's resume is at the old place) -> each must fail.
printf '%s\n' '340 press start' '400 press down' '420 press confirm' '460 screenshot build/test/autosave_list.png' '470 press up' \
    '480 screenshot build/test/autosave_entry.png' '490 press confirm' '530 screenshot build/test/autosave_ask.png' '540 press cancel' \
    '600 screenshot build/test/autosave_back.png' '610 press confirm' '650 press left' '660 press confirm' '700 press confirm' '800 press right 30' \
    '900 screenshot build/test/autosave_loaded.png' '960 quit' >"$OUT/as_load.txt"
printf '%s\n' '340 press start' '400 press confirm' '460 press up' '470 press confirm' '500 press confirm' '800 press right 30' '960 quit' >"$OUT/as_resume.txt"
printf '%s\n' '340 press start' '400 press down' '420 press confirm' '460 screenshot build/test/autosave_bad.png' '470 press cancel' '520 quit' >"$OUT/as_bad.txt"
grep -v screenshot "$OUT/quick.txt" >"$OUT/as_quick.txt"
grep -v screenshot "$OUT/save.txt" >"$OUT/as_save.txt"
block autosave battle_columns
t_autosave() {
local d="$OUT/as_only" i n want got
rm -rf "$d" "$OUT"/as_copy "$OUT"/as_bt_* "$OUT"/as_file "$OUT"/as_canary_*; mkdir -p "$d" "$OUT/as_file" "$OUT/as_canary_save"
FFD_ORIGINAL= FFD_SAVE_DIR="$PWD/$d" run as_quick 0 --scene field --no-encounters --replay "$OUT/as_quick.txt"
# T45 (Milestone 158): the Autosave entry is always on: an old config.ini's "autosave_in_load = 0" is ignored (the runs below still show it).
printf 'autosave_in_load = 0\n' >>"$d/config.ini"
for i in 1 2 3; do
    [[ $i == 3 ]] && cp -r "$d" "$OUT/as_copy"
    FFD_ORIGINAL= FFD_FIELD_TRACE="$OUT/as_load$i.ft" FFD_SAVE_DIR="$PWD/$d" run "as_load$i" 0 --no-encounters --replay "$OUT/as_load.txt"
    saw "as_load$i" 'title: select "Load Game"' "the Autosave entry -> the resume page" "field: loaded quick save: map 1 "
    [[ $(grep -c "save screen: open (load) with the Autosave entry" "$OUT/as_load$i.log") == 2 ]] || { echo "FAIL autosave: run $i, the list not back after the Resume page"; step_failed $LINENO; }
done
FFD_ORIGINAL= FFD_FIELD_TRACE="$OUT/as_resume.ft" FFD_SAVE_DIR="$PWD/$OUT/as_copy" run as_resume 0 --no-encounters --replay "$OUT/as_resume.txt"
if [[ -n "$(grep -m1 '^G' "$OUT/as_load3.ft")" ]] && cmp -s <(grep -m1 '^G' "$OUT/as_load3.ft") <(grep -m1 '^G' "$OUT/as_resume.ft"); then echo "ok   autosave: the entry's load = Resume's (G line)"
else echo "FAIL autosave: the entry's load differs from Resume's"; step_failed $LINENO; fi
for n in escape defend canary_stale; do  # the autosave after a battle: resumed where the last "suspend save" put the party
    if [[ $n == canary_stale ]]; then
        mkdir -p "$OUT/as_bt_$n"
        FFD_AUTOSAVE_CANARY=stale FFD_SAVE_DIR="$PWD/$OUT/as_bt_$n" run as_bt_stale 0 --scene field --mute --replay "$OUT/battle_col_escape.txt"
        want=$(grep "^field: suspend save" "$OUT/as_bt_stale.log" | env -u LD_PRELOAD tail -1)
    else
        cp -r "$OUT/save_none/battle_col_$n" "$OUT/as_bt_$n"
        want=$(grep "^field: suspend save" "$OUT/battle_col_$n.log" | env -u LD_PRELOAD tail -1)
    fi
    FFD_SAVE_DIR="$PWD/$OUT/as_bt_$n" run "as_bt_${n}_resume" 0 --no-encounters --replay "$OUT/as_resume.txt"
    want=$(echo "$want" | env -u LD_PRELOAD sed -E 's/.*map ([0-9]+ \([0-9]+,[0-9]+\) layer [0-9]+).*/\1/')
    got=$(grep "^field: loaded quick save" "$OUT/as_bt_${n}_resume.log" | env -u LD_PRELOAD sed -E 's/.*map ([0-9]+ \([0-9]+,[0-9]+\) layer [0-9]+).*/\1/')
    if [[ $n == canary_stale ]]; then
        if [[ -n "$want" && "$want" == "$got" ]]; then echo "FAIL autosave canary stale: passed"; step_failed $LINENO; else echo "ok   autosave canary (stale) found"; fi
    elif [[ -z "$want" || "$want" != "$got" ]]; then echo "FAIL autosave after the battle ($n): saved '$want', resumed '$got'"; step_failed $LINENO
    else echo "ok   autosave after the battle ($n): $got"; fi
done
# a file and a damaged autosave: Load lists the 15 files only; the field menu's save page (save.txt) never has the entry
FFD_ORIGINAL= FFD_SAVE_DIR="$PWD/$OUT/as_file" run as_save 0 --scene field --no-encounters --replay "$OUT/as_save.txt"
saw as_save "menu: saved" "save screen: open \(save\)"
! grep -q "open (save) with the Autosave" "$OUT/as_save.log" || { echo "FAIL autosave: the entry in the save page"; step_failed $LINENO; }
env -u LD_PRELOAD python3 -c "import sys; p=sys.argv[1]; b=bytearray(open(p,'rb').read()); o=0x80+15*0x3b5c+0x3b5b; b[o]^=0x5a; open(p,'wb').write(b)" "$OUT/as_file/save.bin"
FFD_ORIGINAL= FFD_SAVE_DIR="$PWD/$OUT/as_file" run as_bad 0 --no-encounters --replay "$OUT/as_bad.txt"
saw as_bad "save screen: open \(load\)"
! grep -q "with the Autosave entry" "$OUT/as_bad.log" || { echo "FAIL autosave: a damaged image offered"; step_failed $LINENO; }
FFD_AUTOSAVE_CANARY=save FFD_ORIGINAL= FFD_SAVE_DIR="$PWD/$OUT/as_canary_save" run as_canary_save 0 --scene field --no-encounters --replay "$OUT/as_save.txt"
if grep -q "open (save) with the Autosave" "$OUT/as_canary_save.log"; then echo "ok   autosave canary (save) found"; else echo "FAIL autosave canary save: passed"; step_failed $LINENO; fi
:
}
# T18 (Milestone 145): Save in towns and dungeons ("Save Anywhere": config.ini save_anywhere, default On; here FFD_ORIGINAL=). In a town
# (map 600, Cornelia's castle) and a dungeon (map 1001, the Crystal Temple): the menu's Save writes File 1, the title's Load puts the party on
# the cell it was saved on; Quick Save there (the original's) and Resume; with the original's behaviour (FFD_ORIGINAL=1) the menu's Save is
# refused ("command 9 is off") as in the original. Canary FFD_SAVE_CANARY=1 (the setting on, the original's answer used) -> must fail.
# The list of what the original allows per map: FUNCTION_MAP "Milestone 145" (savegate lines of FFD_SAVE_GATES=1 over every map).
printf '%s\n' '100 press menu' '140 press up' '150 press up' '160 press up' '170 press confirm' \
    '190 screenshot build/test/save_anywhere_PLACE.png' '200 press confirm' '240 press confirm' '260 press cancel' '300 quit' | late >"$OUT/sa_save.txt"
printf '%s\n' '340 press start' '400 press down' '420 press confirm' '470 press confirm' '510 press confirm' '540 press confirm' '700 quit' >"$OUT/sa_load.txt"
# T38 (Milestone 169, ENHANCEMENT, config.ini quick_save_keep, default on; FFD_ORIGINAL=1 = the original's title): the menu's Quick Save in a
# town (600) and a dungeon (1001, Crystal Temple 1F) with the setting on: "quick saved", the normal Save's "Save complete." (54), back on the
# top page (no title), the menu closed, a walk, the menu open again; then Resume from the title lands on the last suspend save's spot. The
# original's path (the setting off) still goes to the title: block save_anywhere's sa_*_quick runs and check_settings.py's sw_qs_title.
# Canary FFD_T38_CANARY=ignored (the setting ignored) -> the first check must fail.
printf '%s\n' '100 press menu' '149 press up' '154 press up' '159 press up' '164 press up' '174 press confirm' '194 press confirm' \
    '224 press confirm' '260 press cancel' '290 press left 10' '340 press menu' '380 press cancel' '420 quit' >"$OUT/t38_keep.txt"
t38_keep() {  # <log>: the quick save kept the game going; T112 (M190): its question names the auto save it overwrites
    grep -q '^menu: dialog 39: This will save over the current auto save data. Continue anyway?$' "$1" &&
    grep -q "^menu: quick saved" "$1" && grep -q '^menu: dialog 54: Save complete' "$1" && grep -q "^menu: quick save, keep playing" "$1" &&
        ! grep -q "quick save -> title" "$1" && [[ $(grep -c "^menu: open" "$1") == 2 ]]
}
block t38
t_t38() {
local m want got
for m in 600 1001; do
    rm -rf "${OUT:?}/t38_$m"; mkdir -p "$OUT/t38_$m"
    FFD_ORIGINAL= FFD_SAVE_DIR="$PWD/$OUT/t38_$m" run "t38_$m" 0 --scene field --map $m --no-encounters --mute --replay "$OUT/t38_keep.txt"
    if t38_keep "$OUT/t38_$m.log"; then echo "ok   t38 $m: quick saved, Save complete, the top page, the field again"
    else echo "FAIL t38 $m: the quick save did not keep the game going"; step_failed $LINENO; fi
    FFD_ORIGINAL= FFD_SAVE_DIR="$PWD/$OUT/t38_$m" run "t38_${m}_resume" 0 --no-encounters --mute --replay "$OUT/as_resume.txt"
    want=$(grep "^field: suspend save" "$OUT/t38_$m.log" | env -u LD_PRELOAD tail -1 | env -u LD_PRELOAD sed -E 's/.*(map [0-9]+ \([0-9]+,[0-9]+\) layer [0-9]+).*/\1/')
    got=$(grep -m1 "^field: loaded quick save" "$OUT/t38_${m}_resume.log" | env -u LD_PRELOAD sed -E 's/.*(map [0-9]+ \([0-9]+,[0-9]+\) layer [0-9]+).*/\1/')
    if [[ -n "$want" && "$want" == "$got" ]]; then echo "ok   t38 $m: resumed at $got"
    else echo "FAIL t38 $m: saved '$want', resumed '$got'"; step_failed $LINENO; fi
done
rm -rf "${OUT:?}/t38_canary"; mkdir -p "$OUT/t38_canary"
FFD_T38_CANARY=ignored FFD_ORIGINAL= FFD_SAVE_DIR="$PWD/$OUT/t38_canary" run t38_canary 0 --scene field --map 600 --no-encounters --mute --replay "$OUT/t38_keep.txt"
if t38_keep "$OUT/t38_canary.log"; then echo "FAIL t38 canary (the setting ignored) passed"; step_failed $LINENO; else echo "ok   t38 canary (ignored) found"; fi
rm -rf "${OUT:?}/t112_canary"; mkdir -p "$OUT/t112_canary"
FFD_T112_CANARY=shared FFD_ORIGINAL= FFD_SAVE_DIR="$PWD/$OUT/t112_canary" run t112_canary 0 --scene field --map 600 --no-encounters --mute --replay "$OUT/t38_keep.txt"
if t38_keep "$OUT/t112_canary.log"; then echo "FAIL t112 canary (the shared text) passed"; step_failed $LINENO; else echo "ok   t112 canary (shared) found"; fi
:
}
# T99 (Milestone 190): the top page's Change shows the verified DrawMemberInfo kind 1 rows (the job, LV, JLV now / max or "Mastered!",
# AP now / next; "--" / "----" for no job) with the job pictures; kind 0 (HP / MP) again after a second Change. A new game (Aigis a White
# Mage at JLV 0 of 4; the others Jobless) and the playtest save (mastered jobs). Canary FFD_T99_CANARY=rows (pictures only) -> fails.
printf '%s\n' '40 press menu' '100 press left' '115 press left' '130 press confirm' '180 screenshot build/test/t99_change.png' \
    '200 press confirm' '240 screenshot build/test/t99_back.png' '250 quit' >"$OUT/t99_new.txt"
{ printf '%s\n' '420 press start' '480 press confirm' '530 press left' '560 press confirm' '820 press confirm' '1020 press menu' \
    '1080 press left' '1095 press left' '1110 press confirm' '1160 screenshot build/test/t99_save.png' '1200 quit'; } >"$OUT/t99_save.txt"
block t99
t_t99() {
local c
for c in "" rows; do
    rm -rf "${OUT:?}/t99_s${c:+_$c}"; mkdir -p "$OUT/t99_s${c:+_$c}"
    FFD_T99_CANARY=$c FFD_TEXTROOM_LOG=1 FFD_ORIGINAL= FFD_SAVE_DIR="$PWD/$OUT/t99_s${c:+_$c}/" run "t99_new${c:+_canary_$c}" 0 --scene field --mute --no-encounters \
        --party 0,6,1,7 --job 1:5:4 --replay "$OUT/t99_new.txt"
done
if grep -q '^menu: t99 job rows Sol: JLV --/-- AP ----/----$' "$OUT/t99_new.log" && grep -q '^menu: t99 job rows Aigis: JLV 0/4 AP 0/20$' "$OUT/t99_new.log" &&
   [[ $(grep -c '^menu: t99 job rows' "$OUT/t99_new.log") == 4 ]]; then echo "ok   t99 new game: JLV / AP rows after Change (4 members, Jobless and White Mage)"
else echo "FAIL t99 new game: the rows after Change"; grep '^menu: t99' "$OUT/t99_new.log" | head -5; step_failed $LINENO; fi
if grep -q '^menu: t99 job rows' "$OUT/t99_new_canary_rows.log"; then echo "FAIL t99 canary (rows) passed"; step_failed $LINENO; else echo "ok   t99 canary (rows) found"; fi
rm -rf "${OUT:?}/t99_save_s"; mkdir -p "$OUT/t99_save_s"; cp tools/fixtures/t66_playtest_save.bin "$OUT/t99_save_s/save.bin"
FFD_TEXTROOM_LOG=1 FFD_ORIGINAL= FFD_SAVE_DIR="$PWD/$OUT/t99_save_s/" run t99_save 0 --scene game --mute --replay "$OUT/t99_save.txt"
if [[ $(grep -c '^menu: t99 job rows .*: JLV Mastered! AP ----/----$' "$OUT/t99_save.log") == 5 ]]; then echo "ok   t99 playtest save: five mastered jobs"
else echo "FAIL t99 playtest save: the mastered rows"; step_failed $LINENO; fi
:
}
# T111 (Milestone 190): the save page's second hand -- on the file list Right -> Back (Confirm: the hand goes, the page stays), Left ->
# Delete (Confirm: the verified Delete of the file the first hand is on, its "Delete?" and "Delete this data?" Yes, "Data deleted.").
# save.bin: only that file's slot of files 1..15 changed (slot 15 = the map entry's suspend save). Canaries FFD_T111_CANARY=slot (the
# next file deleted), back (Back leaves the page), move (Up / Down move the first hand) -> the checks fail.
{ printf '%s\n' '420 press start' '480 press confirm' '530 press left' '560 press confirm' '820 press confirm' '1020 press menu'
  t=1090; for k in down down down down down down down confirm down right down confirm left confirm confirm left confirm confirm confirm; do
      echo "$t press $k"; t=$((t + 30)); done; echo "$((t + 30)) quit"; } >"$OUT/t111.txt"
t111_ok() {  # <log> <dir>: the second hand's acts, file 4 deleted only
    grep -q '^save screen: second hand on Back (file 4)$' "$1" && grep -q '^save screen: second hand gone (file 4)$' "$1" &&
        grep -q '^save screen: second hand on Delete (file 4)$' "$1" && grep -q '^save screen: deleted file 4$' "$1" &&
        ! grep -q '^save screen: back$' "$1" &&
        env -u LD_PRELOAD python3 - tools/fixtures/t66_playtest_save.bin "$2/save.bin" <<'PY'
import sys
a, b = open(sys.argv[1], 'rb').read(), open(sys.argv[2], 'rb').read()
slot = lambda d, i: d[0x80 + i * 0x3b5c:0x80 + (i + 1) * 0x3b5c]
changed = [i for i in range(15) if slot(a, i) != slot(b, i)]
print('t111: files changed', [i + 1 for i in changed])
sys.exit(0 if changed == [3] else 1)
PY
}
block t111
t_t111() {
local c
for c in "" slot back move; do
    rm -rf "${OUT:?}/t111_s${c:+_$c}"; mkdir -p "$OUT/t111_s${c:+_$c}"; cp tools/fixtures/t66_playtest_save.bin "$OUT/t111_s${c:+_$c}/save.bin"
    FFD_T111_CANARY=$c FFD_TEXTROOM_LOG=1 FFD_ORIGINAL= FFD_SAVE_DIR="$PWD/$OUT/t111_s${c:+_$c}/" run "t111${c:+_canary_$c}" 0 --scene game --mute --replay "$OUT/t111.txt"
    if [[ -z $c ]]; then
        if t111_ok "$OUT/t111.log" "$OUT/t111_s"; then echo "ok   t111: Back's hand gone, Delete -> file 4 deleted, the other files untouched"
        else echo "FAIL t111: the second hand"; step_failed $LINENO; fi
    elif t111_ok "$OUT/t111_canary_$c.log" "$OUT/t111_s_$c"; then echo "FAIL t111 canary ($c) passed"; step_failed $LINENO
    else echo "ok   t111 canary ($c) found"; fi
done
:
}
# T41 (Milestone 170): the denied sound (SE 3) on a "can't". (a) the field's Magic page: the verified MagicFunc plays it itself (Diana with 1 MP,
# every spell greyed: block step4's s4_mp compares the visits with the original; here its SE log has SE 3). (b) the battle bar (ENHANCEMENT): Sol
# (White Mage, 21 MP) confirms Raise (22 MP, greyed): SE 3 once, the list stays open, nothing cast; the pick still reaches the verified
# BattleMenuSkill, which ignores it as the original ignores a tap there (emu_ticks: 0 mismatches). Canary FFD_T41_CANARY=1 (no sound) must fail.
# (Milestone 191, T110: the fixed party window leaves the bar list two columns at 640 x 400 -- Raise, entry 8, is Down x 4;
#  Milestone 195, T133: one column -- Down x 8)
{ echo "450 press down"; echo "460 press confirm"; for i in 0 1 2 3 4 5 6 7; do echo "$((490 + 8 * i)) press down"; done
  echo "560 press confirm"; echo "580 screenshot build/test/t41_battle.png"; echo "620 press cancel"; echo "660 quit"; } >"$OUT/t41_btl.txt"
t41_btl() {  # <log>: one SE 3 after the confirm, no cast
    [[ $(grep -c "^se: 3" "$1") == 1 ]] && grep -q "^battle: T41 greyed row 8 of list 1: denied" "$1" && ! grep -q "^battle: cast\|MP 21 -> " "$1"
}
block t41
t_t41() {
FFD_SE_LOG=1 FFD_BTL_TRACE="$OUT/t41_btl.btl" run t41_btl 0 --size 640x400 --mute --scene field --battle 1 --party 0 --jobs 5 --job 0:5:10 \
    --magic "$(seq -s, 1 48)" --replay "$OUT/t41_btl.txt"
if t41_btl "$OUT/t41_btl.log"; then echo "ok   t41 battle: greyed Raise -> SE 3 once, the list open"
else echo "FAIL t41 battle: no denied sound on the greyed spell"; step_failed $LINENO; fi
env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_ticks.py orig/android/lib/arm64-v8a/libjniproxy.so \
    orig/android/assets/main.obb "$OUT/t41_btl.btl" >"$OUT/emu_ticks_t41_btl.log" 2>&1 || true
grep -qE "emu_ticks: [1-9][0-9]* steps compared, [0-9]+ widget results applied, 0 mismatches" "$OUT/emu_ticks_t41_btl.log" ||
    { echo "FAIL t41 battle: emu_ticks $(env -u LD_PRELOAD tail -1 "$OUT/emu_ticks_t41_btl.log")"; step_failed $LINENO; }
FFD_SE_LOG=1 FFD_T41_CANARY=1 run t41_canary 0 --size 640x400 --mute --scene field --battle 1 --party 0 --jobs 5 --job 0:5:10 \
    --magic "$(seq -s, 1 48)" --replay "$OUT/t41_btl.txt"
if t41_btl "$OUT/t41_canary.log"; then echo "FAIL t41 canary (no sound) passed"; step_failed $LINENO; else echo "ok   t41 canary (no sound) found"; fi
FFD_SE_LOG=1 run t41_field 0 --size 640x400 --mute --scene field --party 0,6,1,7 --row 6:1 --magic 1,2,3 --hp 0:5 --member-word 6:0x11c:1 \
    --replay "$OUT/s4_mp.txt"
if grep -q "^se: 3" "$OUT/t41_field.log"; then echo "ok   t41 field: the Magic page's own SE 3 on a spell without MP"
else echo "FAIL t41 field: no SE 3 on the Magic page"; step_failed $LINENO; fi
:
}
# T56 (Milestone 170, game/log_mode.h): the log is quiet while the user plays. Two minutes in a town with its events (map 600, 7200 frames,
# walking) with FFD_LOG_FULL=0 and no log switch: <= 100 lines in the --log file, the start-up lines there (window, vsync / display, art,
# the run's last line), no event line; the same run with the full log has the events. Canary FFD_QUIET_CANARY=1 (a line every tick into
# the quiet log) must fail the limit.
{ f=60; for i in $(seq 1 40); do for d in left up right down; do echo "$f press $d 40"; f=$((f + 45)); done; done; echo "7200 quit"; } >"$OUT/t56.txt"
t56_quiet() {  # <log>: the quiet log's rules
    local n; n=$(wc -l <"$1")
    [[ $n -le 100 ]] && grep -q "^window: " "$1" && grep -q "^video: vsync" "$1" && grep -q "^frames: 7201, ticks: 3600" "$1" && ! grep -q "^event: " "$1"
}
t56_bare() {  # t56_bare VAR=value... ffd args...: without the run's own log switches (FFD_A1_LOG and the like), as a player's start
    ( for v in $(compgen -e | grep -E '^FFD_.*(_LOG|TRACE)' | grep -v '^FFD_LOG_FULL$'); do unset "$v"; done
      while [[ "$1" == *=* ]]; do export "${1?}"; shift; done
      "$@" )
}
block t56
t_t56() {
local sd="$OUT/t56_save" n
rm -rf "$sd" && mkdir -p "$sd"
t56_bare FFD_LOG_FULL=0 FFD_SAVE_DIR="$sd" ffd --size 640x400 --mute --scene field --map 600 --no-encounters --replay "$OUT/t56.txt" --log "$OUT/t56_quiet.log" >/dev/null 2>&1
if t56_quiet "$OUT/t56_quiet.log"; then echo "ok   t56 quiet: $(wc -l <"$OUT/t56_quiet.log") lines in two minutes of a town"
else echo "FAIL t56 quiet: $(wc -l <"$OUT/t56_quiet.log") lines"; head -5 "$OUT/t56_quiet.log"; step_failed $LINENO; fi
FFD_SAVE_DIR="$sd" ffd --size 640x400 --mute --scene field --map 600 --no-encounters --replay "$OUT/t56.txt" --log "$OUT/t56_full.log" >/dev/null 2>&1
n=$(grep -c "^event: " "$OUT/t56_full.log")
if [[ $n -ge 100 ]]; then echo "ok   t56 full: $n event lines with the full log"; else echo "FAIL t56 full: $n event lines"; step_failed $LINENO; fi
t56_bare FFD_LOG_FULL=0 FFD_QUIET_CANARY=1 FFD_SAVE_DIR="$sd" ffd --size 640x400 --mute --scene field --map 600 --no-encounters --replay "$OUT/t56.txt" \
    --log "$OUT/t56_canary.log" >/dev/null 2>&1
if t56_quiet "$OUT/t56_canary.log"; then echo "FAIL t56 canary (a line a tick) passed"; step_failed $LINENO; else echo "ok   t56 canary (a line a tick) found"; fi
:
}
# T54 (Milestone 170, ENHANCEMENT, config.ini keep_settings_on_load, default on; FFD_ORIGINAL=1 = the original): a Quick Save in town 600 with
# the default rows, then config.ini's nine rows changed (37 41 1 0 0 1 6 1 1) and Resume: the rows after the load = config.ini's (kept);
# with the original's behaviour the save's (100 100 0 1 1 0 3 3 0) come back. Canary FFD_T54_CANARY=1 (the save's words win) must fail.
t54_rows() { grep -m1 "^game: Config rows after the load" "$1" | env -u LD_PRELOAD sed -E 's/.*: //'; }
block t54
t_t54() {
local sd="$OUT/t54" got
rm -rf "${sd:?}"; mkdir -p "$sd"
FFD_ORIGINAL= FFD_SAVE_DIR="$PWD/$sd" run t54_save 0 --scene field --map 600 --no-encounters --mute --replay "$OUT/t38_keep.txt"
printf '%s\n' "bgm_volume = 37" "se_volume = 41" "control = 1" "minimap = 0" "battle_wait = 0" "cursor_remember = 1" "battle_speed = 6" \
    "message_speed = 1" "bgm_original = 1" >"$sd/config.ini"
cp "$sd/config.ini" "$OUT/t54_config.ini"
rm -rf "${OUT:?}/t54_copy"; cp -r "$sd" "$OUT/t54_copy"  # (every map load writes the suspend image: each run starts from this copy)
FFD_ORIGINAL= FFD_SAVE_DIR="$PWD/$sd" run t54_keep 0 --no-encounters --mute --replay "$OUT/as_resume.txt"
got=$(t54_rows "$OUT/t54_keep.log")
if [[ "$got" == "37 41 1 0 0 1 6 1 1" ]]; then echo "ok   t54 kept: $got"; else echo "FAIL t54 kept: '$got'"; step_failed $LINENO; fi
rm -rf "${sd:?}"; cp -r "$OUT/t54_copy" "$sd"
FFD_ORIGINAL=1 FFD_SAVE_DIR="$PWD/$sd" run t54_orig 0 --no-encounters --mute --replay "$OUT/as_resume.txt"
got=$(t54_rows "$OUT/t54_orig.log")
if [[ "$got" == "100 100 0 1 1 0 3 3 0" ]]; then echo "ok   t54 original: the save's $got"; else echo "FAIL t54 original: '$got'"; step_failed $LINENO; fi
rm -rf "${sd:?}"; cp -r "$OUT/t54_copy" "$sd"
FFD_T54_CANARY=1 FFD_ORIGINAL= FFD_SAVE_DIR="$PWD/$sd" run t54_canary 0 --no-encounters --mute --replay "$OUT/as_resume.txt"
got=$(t54_rows "$OUT/t54_canary.log")
if [[ "$got" == "37 41 1 0 0 1 6 1 1" ]]; then echo "FAIL t54 canary (the save's words) passed"; step_failed $LINENO; else echo "ok   t54 canary (the save's words: $got) found"; fi
:
}
# T55 (Milestone 170): every KEY_INPUT wait (op 0x67, 84 places) ends with the pad: tools/t55_key_input.py reads the key table of
# SetTriggerKeyPush (field_trigger.cpp kKeys) and the pad's key word (main_live.cpp PadWord) and every KEY_INPUT of the port's event dump;
# each mask must hold a bit a pad button sets (the list: $OUT/t55_list.txt, FUNCTION_MAP "Milestone 170"). Canary --canary (PadWord
# without Confirm and the directions) must fail. (The opening's mask 0x1f wait runs under emu_fieldtick in every new-game replay.)
block t55
t_t55() {
run t55_dump 0 --dump-events "$OUT/t55_events.txt"
env -u LD_PRELOAD python3 tools/t55_key_input.py "$OUT/t55_events.txt" --list "$OUT/t55_list.txt" || { echo "FAIL t55"; step_failed $LINENO; }
if env -u LD_PRELOAD python3 tools/t55_key_input.py "$OUT/t55_events.txt" --canary >/dev/null; then echo "FAIL t55 canary passed"; step_failed $LINENO
else echo "ok   t55 canary (no Confirm / directions) found"; fi
:
}
block t55c
t_t55c() {
# Milestone 171: T55's directed cases -- one real KEY_INPUT scene per mask (0x1f the opening and 2:1003:3, 0x3f 0:2500:5, 0x9f 4:100:11,
# 0xff 1:1201:0), the pad's press ends each wait on the original's tick under emu_fieldtick; canaries: keys outside the masks only,
# FFD_T55_CANARY (Start pauses during a KEY_INPUT wait again).
local d="$OUT/t55c"; rm -rf "$d"; mkdir -p "$d"
env -u LD_PRELOAD python3 tools/t55_cases.py "$d" --ffd "${BUILD:-build/debug}/ffd" || { echo "FAIL t55c"; step_failed $LINENO; }
if env -u LD_PRELOAD python3 tools/t55_cases.py "$d/canary" --ffd "${BUILD:-build/debug}/ffd" --canary --only s4_100_0x9f >/dev/null; then
    echo "FAIL t55c canary (no key in the mask) passed"; step_failed $LINENO
else echo "ok   t55c canary (keys outside the mask) caught"; fi
if FFD_T55_CANARY=1 env -u LD_PRELOAD python3 tools/t55_cases.py "$d/canary2" --ffd "${BUILD:-build/debug}/ffd" --only s0_2500_0x3f >/dev/null; then
    echo "FAIL t55c canary FFD_T55_CANARY (Start pauses) passed"; step_failed $LINENO
else echo "ok   t55c canary FFD_T55_CANARY (Start pauses during KEY_INPUT) caught"; fi
:
}
block t8
t_t8() {
# Milestone 171: T8's reproduced case -- scenario 4's map 2 reached by the boat (map 2000's exit): the original reads through NULL on its
# first tick (GetLayerOfPosition, layer 1 without attributes), the port goes on; canary: no arrival, no read.
local d="$OUT/t8"; rm -rf "$d"; mkdir -p "$d"
env -u LD_PRELOAD python3 tools/t8_check.py "$d" --ffd "${BUILD:-build/debug}/ffd" || { echo "FAIL t8"; step_failed $LINENO; }
if env -u LD_PRELOAD python3 tools/t8_check.py "$d" --ffd "${BUILD:-build/debug}/ffd" --canary >/dev/null; then
    echo "FAIL t8 canary (no arrival) passed"; step_failed $LINENO
else echo "ok   t8 canary (no arrival on map 2) caught"; fi
:
}
block t31 art
t_t31() {
# Milestone 172: T31 / STEP 5 "The right sprite, everywhere" -- every enemy / chara picture the live loader takes is the i-mode picture the
# search of every i-mode picture of every build points to (tools/imode_art/sprite_identity.py: the proof table rewritten from the data =
# the committed one; the live loader's choice = the table's; all 645 enemy records, every formation, every chara of every map covered);
# the townspeople's column-3 poses (TownspeopleCell); canaries: two enemies' pictures swapped, a colour set changed, and the search's own.
local d="$OUT/t31" a="$OUT/art/art.txt"; rm -rf "$d"; mkdir -p "$d"
export -n LD_PRELOAD
ffd --dump-events "$d/events.txt" >"$d/events.log" 2>&1 || { echo "FAIL t31: --dump-events"; step_failed $LINENO; }
SPRITE_ID_JOBS=8 python3 tools/imode_art/sprite_identity.py "$a" --write --table "$d/table.txt" >"$d/write.log" 2>&1 || { echo "FAIL t31: --write"; step_failed $LINENO; }
if diff -q <(grep -v '^#' tools/imode_art/sprite_identity.txt) <(grep -v '^#' "$d/table.txt") >/dev/null; then echo "ok   t31 proof table = what the data gives"
else echo "FAIL t31: the proof table differs from the data's (sprite_identity.py --write)"; diff <(grep -v '^#' tools/imode_art/sprite_identity.txt) <(grep -v '^#' "$d/table.txt") | head -5; step_failed $LINENO; fi
python3 tools/imode_art/sprite_identity.py "$a" --check --cover "$d/events.txt" >"$d/check.log" 2>&1 && grep -E '^(sprite|enemies|formations|map charas)' "$d/check.log" | sed 's/^/ok   t31 /' \
    || { echo "FAIL t31 check"; tail -6 "$d/check.log"; step_failed $LINENO; }
python3 tools/imode_art/sprite_identity.py x --poses >"$d/poses.log" 2>&1 && sed 's/^/ok   t31 /' "$d/poses.log" | tail -1 || { echo "FAIL t31 poses"; tail -3 "$d/poses.log"; step_failed $LINENO; }
python3 tools/imode_art/sprite_identity.py x --canary >"$d/canary.log" 2>&1 && echo "ok   t31 search canaries caught (another enemy's picture, another colour set)" || { echo "FAIL t31 search canary"; cat "$d/canary.log"; step_failed $LINENO; }
# the live list's canaries: mon2_0 <-> mon3_0 swapped; mon16_1 takes colour set 2
python3 -I - "$a" "$d/swap.txt" "$d/pal.txt" <<'PY'
import sys
t = open(sys.argv[1]).read().split('\n')
f = {l.split('\t')[0]: i for i, l in enumerate(t) if l}
def put(lines, n, path):
    c = lines[f[n]].split('\t'); c[2] = path; lines[f[n]] = '\t'.join(c)
w = {n: t[f[n]].split('\t')[2] for n in ('mon2_0.dat', 'mon3_0.dat', 'mon16_2.dat')}
s = list(t); put(s, 'mon2_0.dat', w['mon3_0.dat']); put(s, 'mon3_0.dat', w['mon2_0.dat']); open(sys.argv[2], 'w').write('\n'.join(s))
p = list(t); put(p, 'mon16_1.dat', w['mon16_2.dat']); open(sys.argv[3], 'w').write('\n'.join(p))
PY
for c in swap pal; do
    if python3 tools/imode_art/sprite_identity.py "$d/$c.txt" --check >"$d/$c.log" 2>&1; then echo "FAIL t31 canary $c passed"; step_failed $LINENO
    else echo "ok   t31 canary $c caught: $(grep -m1 -E '^mon' "$d/$c.log")"; fi
done
:
}
block save_anywhere quick
t_save_anywhere() {
local m n want got
for m in 600 1001; do
    n=sa_$m
    rm -rf "$OUT/$n" "$OUT/${n}_q" "$OUT/${n}_o" "$OUT/${n}_c"; mkdir -p "$OUT/$n" "$OUT/${n}_q" "$OUT/${n}_o" "$OUT/${n}_c"
    sed "s/PLACE/$m/" "$OUT/sa_save.txt" >"$OUT/${n}_save.txt"
    FFD_ORIGINAL= FFD_SAVE_DIR="$PWD/$OUT/$n" run "${n}_save" 0 --scene field --map $m --no-encounters --replay "$OUT/${n}_save.txt"
    saw "${n}_save" "menu: saved" "field: save map $m "
    want=$(grep -m1 "^field: save map" "$OUT/${n}_save.log" | env -u LD_PRELOAD sed -E 's/^field: save (map [0-9]+ \([0-9]+,[0-9]+\) layer [0-9]+).*/\1/')
    FFD_ORIGINAL= FFD_SAVE_DIR="$PWD/$OUT/$n" run "${n}_load" 0 --no-encounters --replay "$OUT/sa_load.txt"
    got=$(grep -m1 "^field: loaded save: " "$OUT/${n}_load.log" | env -u LD_PRELOAD sed -E 's/^field: loaded save: (map [0-9]+ \([0-9]+,[0-9]+\) layer [0-9]+).*/\1/')
    if [[ -n "$want" && "$want" == "$got" ]]; then echo "ok   save_anywhere $m: saved and loaded at $got"
    else echo "FAIL save_anywhere $m: saved '$want', loaded '$got'"; step_failed $LINENO; fi
    FFD_SAVE_DIR="$PWD/$OUT/${n}_q" run "${n}_quick" 0 --scene field --map $m --no-encounters --replay "$OUT/as_quick.txt"
    FFD_SAVE_DIR="$PWD/$OUT/${n}_q" run "${n}_resume" 0 --no-encounters --replay "$OUT/as_resume.txt"
    saw "${n}_quick" "field: quick save -> title"
    saw "${n}_resume" "field: loaded quick save: map $m "
    FFD_SAVE_DIR="$PWD/$OUT/${n}_o" run "${n}_off" 0 --scene field --map $m --no-encounters --replay "$OUT/${n}_save.txt"
    saw "${n}_off" "menu: command 9 is off"
    ! grep -q "^menu: saved" "$OUT/${n}_off.log" || { echo "FAIL save_anywhere $m: saved with the original's behaviour"; step_failed $LINENO; }
done
FFD_SAVE_CANARY=1 FFD_ORIGINAL= FFD_SAVE_DIR="$PWD/$OUT/sa_600_c" run sa_canary 0 --scene field --map 600 --no-encounters --replay "$OUT/sa_600_save.txt"
if grep -q "^menu: saved" "$OUT/sa_canary.log"; then echo "FAIL save_anywhere canary: passed"; step_failed $LINENO; else echo "ok   save_anywhere canary found"; fi
:
}
# T3 (Milestone 146): the dash (B held in towns and dungeons; its runs FFD_ORIGINAL=). tools/check_dash.py on the field tick trace and the
# animator trace: the ticks of each walked cell (4 dashing = speed 4, 6 walking = speed 3), every cell ending on the grid, the walk
# animation's step every tick (walk / dash = 1.5 x while dashing). Map 1001 (a dungeon): B held, not held, released half-way (the cell
# under way ends at 4), FFD_ORIGINAL=1 (no dash); map 1 -> 600 (B held from the world map into the town: 6 on the tilted view, 4 in the
# town); B held into an encounter (the cells before the battle at 4, the battle runs); Always Dash in config.ini (4 without B, 6 with B),
# kept when the Config page saves the file; an old config.ini: off. Canaries FFD_DASH_CANARY=anime (the animation at walking speed) and
# =world (the dash allowed on a world map) must fail.
block dash
t_dash() {
local n c d="$OUT/dash"
rm -rf "$d"; mkdir -p "$d/always" "$d/old" "$d/none"
printf 'always_dash = 1\n' >"$d/always/config.ini"; printf 'battle_speed = 3\n' >"$d/old/config.ini"
printf '%s\n' '5 press up 70' '5 press cancel 70' '90 quit' >"$d/b.txt"
printf '%s\n' '5 press up 70' '90 quit' >"$d/walk.txt"
printf '%s\n' '5 press up 70' '5 press cancel 45' '90 quit' >"$d/rel.txt"
printf '%s\n' '5 press up 240' '5 press cancel 240' '260 quit' >"$d/world.txt"
{ echo "5 press cancel 2400"; for c in 0 1 2 3; do echo "$((5 + c * 600)) press up 280"; echo "$((300 + c * 600)) press down 280"; done
  for c in $(seq 2450 20 3400); do echo "$c press confirm"; done; echo "3500 quit"; } | env -u LD_PRELOAD sort -s -n -k1,1 >"$d/battle.txt"
late >"$d/config.txt" <<'SCRIPT'
30 press menu
50 press down
55 press down
60 press down
65 press down
70 press down
80 press confirm
100 press left
120 press cancel
130 press cancel
200 quit
SCRIPT
dash_run() {  # dash_run <name> <save folder> args...
    local n=$1 sd=$2; shift 2
    FFD_DASH_TABLE=1 FFD_ORIGINAL="${DASH_ORIG-}" FFD_FIELD_TRACE="$d/$n.ft" FFD_FIELD_ANM_TRACE="$d/$n.anm" FFD_SAVE_DIR="$PWD/$d/$sd" run "$n" 0 --scene field --mute "$@"
}
dash_want() {  # dash_want <name> <cells regex> [check_dash args]: the cells and the checks
    local n=$1 want=$2; shift 2
    if env -u LD_PRELOAD python3 tools/check_dash.py "$d/$n.ft" "$d/$n.anm" "$@" >"$d/$n.dash" 2>&1 && grep -qE "^cells $want\$" "$d/$n.dash"; then
        echo "ok   dash $n: $(env -u LD_PRELOAD head -1 "$d/$n.dash") ($(grep '^anime' "$d/$n.dash"))"
    else echo "FAIL dash $n: want '$want'"; env -u LD_PRELOAD head -5 "$d/$n.dash"; step_failed "dash $n"; fi
}
dash_run dash_b none --map 1001 --no-encounters --replay "$d/b.txt"; dash_want dash_b '4(,4){4,}'
# T46 (Milestone 160, reverted to T3's rule): the pick for every speed of the original's table is the next faster one; the canary
# FFD_DASH_CANARY=half (M158's "half of the walk" rule: 8 -> 4) must fail the same test.
dash_table='field: dash table 44>30,30>22,14>8,6>4,4>-,22>14,8>6,6>4'
grep -qxF "$dash_table" "$OUT/dash_b.log" && echo "ok   dash table (T3's rule: the next faster speed)" ||
    { echo "FAIL dash table: want '$dash_table', got '$(grep '^field: dash table' "$OUT/dash_b.log")'"; step_failed $LINENO; }
FFD_DASH_CANARY=half dash_run dash_canary_half none --map 1001 --no-encounters --replay "$d/b.txt"
grep -qxF "$dash_table" "$OUT/dash_canary_half.log" && { echo "FAIL dash canary (half) not caught"; step_failed $LINENO; } || echo "ok   dash canary (half) found"
dash_run dash_walk none --map 1001 --no-encounters --replay "$d/walk.txt"; dash_want dash_walk '6(,6){2,}'
dash_run dash_rel none --map 1001 --no-encounters --replay "$d/rel.txt"; dash_want dash_rel '4,4,4,6(,6)*'
DASH_ORIG=1 dash_run dash_orig none --map 1001 --no-encounters --replay "$d/b.txt"; dash_want dash_orig '6(,6){2,}'
dash_run dash_world none --map 1 --no-encounters --replay "$d/world.txt"; dash_want dash_world '6(,6)*' --map 1
mv "$d/dash_world.dash" "$d/dash_world1.dash"; dash_want dash_world '4(,4){4,}' --map 600
saw dash_world "field: view mode flat \(map 600 loads\)"
FFD_DASH_CANARY=world dash_run dash_canary_world none --map 1 --no-encounters --replay "$d/world.txt"
env -u LD_PRELOAD python3 tools/check_dash.py "$d/dash_canary_world.ft" --map 1 | grep -qE '^cells .*4' && echo "ok   dash canary (world) found" ||
    { echo "FAIL dash canary (the dash on a world map) not caught"; step_failed $LINENO; }
FFD_DASH_CANARY=anime dash_run dash_canary_anime none --map 1001 --no-encounters --replay "$d/b.txt"
env -u LD_PRELOAD python3 tools/check_dash.py "$d/dash_canary_anime.ft" "$d/dash_canary_anime.anm" >/dev/null && { echo "FAIL dash canary (anime) not caught"; step_failed $LINENO; } || echo "ok   dash canary (anime) found"
dash_run dash_battle none --map 1001 --replay "$d/battle.txt"; dash_want dash_battle '4(,4){4,}' --map 1001
saw dash_battle "^battle: end "
dash_run dash_always always --map 1001 --no-encounters --replay "$d/walk.txt"; dash_want dash_always '4(,4){4,}'
dash_run dash_always_b always --map 1001 --no-encounters --replay "$d/b.txt"; dash_want dash_always_b '6(,6){2,}'
dash_run dash_old old --map 1001 --no-encounters --replay "$d/walk.txt"; dash_want dash_old '6(,6){2,}'
dash_run dash_config always --no-encounters --replay "$d/config.txt"
saw dash_config "config: open" "game: config.ini saved"
grep -qxF "always_dash = 1" "$d/always/config.ini" || { echo "FAIL dash: Always Dash not kept when the Config page saved config.ini"; step_failed $LINENO; }
grep -qxF "message_typing = fast" "$d/always/config.ini" || { echo "FAIL dash: config.ini lacks message_typing = fast (T17's default, T44's word)"; step_failed $LINENO; }
dash_run dash_always2 always --map 1001 --no-encounters --replay "$d/walk.txt"; dash_want dash_always2 '4(,4){4,}'
for n in dash_walk dash_orig dash_old dash_always_b; do
    ! grep -q "^field: dash cell" "$OUT/$n.log" || { echo "FAIL dash $n: a dash cell logged"; step_failed $LINENO; }
done
:
}
# T17 (Milestone 146): the dialogue typed out (config.ini message_typing, default Typed; its runs FFD_ORIGINAL=). The Lux checkpoint
# (map 400): the soldier's first page appears one letter a tick (FFD_TYPE_LOG: n / total each tick, n = 1, 2, ... on consecutive
# ticks) and is typed out before the 700 Confirm, which goes on to #121; the 800 Confirm completes #121's page ("completed by a key")
# and goes no further: #122 only starts after the 900 Confirm. The same replay Instant (FFD_ORIGINAL=1, and message_typing = instant in
# config.ini): no page typed, the messages in the same order. Canary FFD_TYPE_CANARY=1 (the setting on, the page shown at once) must fail.
# T47 (Milestone 158): talk / check while walking (FieldScene::TalkWhileWalking, the pad adapter; its runs FFD_ORIGINAL=). The Lux
# checkpoint (map 400, block typed's soldier): Up held from (16,30); (a) A at 400 while still holding Up, blocked against the soldier ->
# his talk (#120, event 3: the same as release + A, block typed); (b) A at 130, mid-cell on the last cell before him -> kept to the
# cell's end, fed there -> the same talk. Canary FFD_T47_CANARY=1 (the buffer off): neither talks.
block t47
t_t47() {
local n c
printf '%s\n' '30 key up down' '400 press confirm' '560 key up up' '700 quit' >"$OUT/t47_held.txt"
printf '%s\n' '30 key up down' '130 press confirm' '560 key up up' '700 quit' >"$OUT/t47_step.txt"
for n in held step; do
    for c in "" 1; do
        FFD_ORIGINAL= FFD_T47_CANARY=$c run "t47_$n${c:+_canary}" 0 --scene field --map 400 --pos 16,30 --no-encounters --mute --replay "$OUT/t47_$n.txt"
    done
    { grep -q "^field: T47 A fed at the cell's end (16,23)" "$OUT/t47_$n.log" && grep -q "^message: #120 Soldier" "$OUT/t47_$n.log"; } &&
        echo "ok   t47 $n: A with Up held -> the soldier's talk" || { echo "FAIL t47 $n: no talk"; step_failed $LINENO; }
    ! grep -q "^message: #120 Soldier" "$OUT/t47_${n}_canary.log" && echo "ok   t47 $n: canary found" ||
        { echo "FAIL t47 $n: the canary talked"; step_failed $LINENO; }
done
:
}
# T42 (Milestone 158): no flash of a whole page when a long message opens its next box (Message Text Fast, T17; FFD_ORIGINAL=). Cause: the
# tick that leaves the scroll puts the next page in state 3 after that tick's RevealTick ran, so the frames until the next tick drew the
# whole page, then the typing began again (FieldScene::RevealBudget now draws no letter there). The Lux checkpoint's talk to its end
# (#6 has two boxes), drawn at 60, 144 and 240 Hz (the replay's frames scaled): tools/check_t42.py on each drawn frame (FFD_T42_LOG).
# Canary FFD_T42_CANARY=1 (the old whole page) must fail.
# (Milestone 165, T59: one block per rate and one for the canary; the replays written here, outside the blocks)
{ echo "30 key up down"; echo "160 key up up"; for f in $(seq 400 30 4000); do echo "$f press confirm"; done; echo "4100 quit"; } >"$OUT/t42.txt"
for hz in 60 144 240; do env -u LD_PRELOAD awk -v k=$hz '{ $1 = int($1 * k / 60); print }' "$OUT/t42.txt" >"$OUT/t42_$hz.txt"; done
t42_rate() {
local hz=$1
FFD_ORIGINAL= FFD_T42_LOG=1 run "t42_$hz" 0 --scene field --map 400 --pos 16,30 --no-encounters --mute --render-hz $hz --replay "$OUT/t42_$hz.txt"
env -u LD_PRELOAD python3 tools/check_t42.py "$OUT/t42_$hz.log" >"$OUT/t42_$hz.check" && echo "ok   t42 $hz Hz: $(head -1 "$OUT/t42_$hz.check")" ||
    { echo "FAIL t42 $hz Hz: $(head -3 "$OUT/t42_$hz.check")"; step_failed $LINENO; }
}
block t42_60
t_t42_60() { t42_rate 60; :; }
block t42_144
t_t42_144() { t42_rate 144; :; }
block t42_240
t_t42_240() { t42_rate 240; :; }
block t42_canary
t_t42_canary() {
FFD_ORIGINAL= FFD_T42_CANARY=1 FFD_T42_LOG=1 run t42_canary 0 --scene field --map 400 --pos 16,30 --no-encounters --mute --replay "$OUT/t42_60.txt"
env -u LD_PRELOAD python3 tools/check_t42.py "$OUT/t42_canary.log" >/dev/null && { echo "FAIL t42: the canary passed"; step_failed $LINENO; } ||
    echo "ok   t42: canary found"
:
}
block typed
t_typed() {
local d="$OUT/typed" n
rm -rf "$d"; mkdir -p "$d/typed" "$d/instant" "$d/orig" "$d/canary"
printf 'message_typing = instant\n' >"$d/instant/config.ini"
printf '%s\n' '30 key up down' '160 key up up' '400 press confirm' '560 screenshot build/test/typed_line.png' '700 press confirm' \
    '800 press confirm' '900 press confirm' '960 press confirm' '1020 press confirm' '1100 quit' >"$d/typed.txt"
for n in typed instant orig canary; do
    FFD_ORIGINAL=$([[ $n == orig ]] && echo 1) FFD_TYPE_CANARY=$([[ $n == canary ]] && echo 1) FFD_TYPE_LOG=1 FFD_SAVE_DIR="$PWD/$d/$n" \
        run "typed_$n" 0 --scene field --map 400 --pos 16,30 --no-encounters --mute --replay "$d/typed.txt"
done
typed_check() {  # the checks of a typed run -> 0 when all hold
    local l="$OUT/$1.log"
    env -u LD_PRELOAD awk '/^message: typing page 0 of #1,/ { on = 1; n = 0; next } on && /^message: typed / { split($3, a, "/"); t = $5
        if (a[1] != n + 1 || (n && t != lt + 1)) bad = 1; n = a[1]; lt = t; if (a[1] == a[2]) { on = 0; full = 1 } }
        END { exit !(full && !bad) }' "$l" || { echo "typed $1: #1 not one letter a tick"; return 1; }
    grep -q "^message: page completed by a key at [0-9]* of 74 letters" "$l" || { echo "typed $1: #121's page not completed by the key"; return 1; }
    local t3; t3=$(env -u LD_PRELOAD sed -nE 's/^message: typing page 0 of #3, .*\(tick ([0-9]+)\)$/\1/p' "$l")
    [[ -n "$t3" && $t3 -ge 448 ]] || { echo "typed $1: #122 started at tick '$t3', before the 900 Confirm"; return 1; }
}
if typed_check typed_typed; then echo "ok   typed: one letter a tick, a key completes the page, the next goes on"; else step_failed "typed"; fi
for n in instant orig canary; do
    ! grep -q "^message: typing page" "$OUT/typed_$n.log" || { echo "FAIL typed $n: a page typed"; step_failed "typed $n"; }
done
cmp -s <(grep -oE '^message: #[0-9]+' "$OUT/typed_instant.log") <(grep -oE '^message: #[0-9]+' "$OUT/typed_orig.log") ||
    { echo "FAIL typed: Instant (config.ini) and the original's messages differ"; step_failed $LINENO; }
grep -q "^message: #122" "$OUT/typed_orig.log" && grep -q "^message: #121" "$OUT/typed_typed.log" || { echo "FAIL typed: the story did not go on"; step_failed $LINENO; }
typed_check typed_canary >/dev/null && { echo "FAIL typed canary (the page shown at once) not caught"; step_failed $LINENO; } || echo "ok   typed canary found"
:
}
# T4 (Milestone 146): running away with L + R (the on-screen Run button; no verified code changed). Each battle's trace goes through
# emu_ticks in suite_ticks (every step, the escape's too, equal to the original's). (a) CAN run, the Prologue's first random encounter
# (scenario 0, map 1): L + R together / R 40 frames after L -> "battle: escaped", "end (escaped)", Sol's EXP as before (97), no gil, no
# victory, back on the same cell; released half-way (step ~56, before the hold is long enough) -> no escape, the fight won; L alone,
# R alone -> no escape. (b) MUST NOT run (ENCOUNT's 7th value, bit 0 clear: tools/parity/norun_list.txt, the full list once by
# tools/parity/norun_sweep.py): a story fight (scenario 0, formation 150, flags 2), a boss (0 / 153), scenario 12's (formation 20), each
# with its own flags (FFD_BATTLE_FLAGS): never "escaped", "Cannot run!" at most once for the one press. (c) Wait mode with the Item list
# open: L + R held ~18 s, no escape (the original's own course). Canary FFD_RUN_CANARY: the Run button never held -> (a) must fail.
rw_walk() { printf '%s\n' '30 press right 400' '440 press down 400' '850 press left 400' "$@"; }
rw_fight() { local f; for f in $(seq 1300 20 2600); do echo "$f press confirm"; done; echo '2800 quit'; }
rw_sort() { env -u LD_PRELOAD sort -s -n -k1,1; }
rw_walk '1000 key l down' '1000 key r down' '2000 quit' | rw_sort >"$OUT/rw_both.txt"
rw_walk '1000 key l down' '1040 key r down' '2000 quit' | rw_sort >"$OUT/rw_seq.txt"
{ rw_walk '1000 key l down' '1000 key r down' '1080 key l up' '1080 key r up'; rw_fight; } | rw_sort >"$OUT/rw_half.txt"
{ rw_walk '1000 key l down'; rw_fight; } | rw_sort >"$OUT/rw_lonly.txt"
{ rw_walk '1000 key r down'; rw_fight; } | rw_sort >"$OUT/rw_ronly.txt"
rw_walk '1240 press down' '1250 press confirm' '1270 screenshot build/test/rw_waitlist.png' '1280 key l down' '1280 key r down' '2400 quit' | rw_sort >"$OUT/rw_waitlist.txt"
printf '%s\n' '300 key l down' '300 key r down' '1100 quit' >"$OUT/rw_norun.txt"
# (Milestone 165, T59: one block per run, rw_<name>; the check block run_away names them; suite_ticks still names run_away)
mkdir -p "$OUT/rw_wait_save" && printf 'battle_wait = 1\n' >"$OUT/rw_wait_save/config.ini"
rw_one() { FFD_BTL_TRACE="$OUT/rw_$1.btl" run "rw_$1" 0 --scene field --mute --replay "$OUT/rw_$1.txt"; }
block rw_both
t_rw_both() { rw_one both; :; }
block rw_seq
t_rw_seq() { rw_one seq; :; }
block rw_half
t_rw_half() { rw_one half; :; }
block rw_lonly
t_rw_lonly() { rw_one lonly; :; }
block rw_ronly
t_rw_ronly() { rw_one ronly; :; }
block rw_canary
t_rw_canary() { FFD_RUN_CANARY=1 FFD_BTL_TRACE="$OUT/rw_canary.btl" run rw_canary 0 --scene field --mute --replay "$OUT/rw_both.txt"; :; }
block rw_waitlist
t_rw_waitlist() { FFD_BTL_TRACE="$OUT/rw_waitlist.btl" FFD_SAVE_DIR="$PWD/$OUT/rw_wait_save" run rw_waitlist 0 --scene field --mute --replay "$OUT/rw_waitlist.txt"; :; }
rw_norun() {  # rw_norun <chapter>:<formation>:<flags>:<name>
local c f fl nm
IFS=: read -r c f fl nm <<<"$1"
FFD_BATTLE_FLAGS=$fl FFD_BTL_TRACE="$OUT/rw_norun_$nm.btl" run "rw_norun_$nm" 0 --scene field --chapter $c --battle $f --mute --replay "$OUT/rw_norun.txt"
grep -q "^battle: formation $f " "$OUT/rw_norun_$nm.log" || { echo "FAIL run_away $nm: formation $f not fought"; step_failed $LINENO; }
[[ $(grep -c "^battle: top: Cannot run!" "$OUT/rw_norun_$nm.log") -le 1 ]] || { echo "FAIL run_away $nm: \"Cannot run!\" more than once for one press"; step_failed $LINENO; }
}
block rw_norun_story
t_rw_norun_story() { rw_norun 0:150:2:story; :; }
block rw_norun_boss
t_rw_norun_boss() { rw_norun 0:153:0:boss; :; }
block rw_norun_late
t_rw_norun_late() { rw_norun 12:20:0:late; :; }
block run_away rw_both rw_seq rw_half rw_lonly rw_ronly rw_canary rw_waitlist rw_norun_story rw_norun_boss rw_norun_late
t_run_away() {
local n want
saw rw_norun_story "battle: top: Cannot run!"
for n in both seq; do
    saw "rw_$n" "^battle: escaped" "^battle: end \(escaped\)" "^battle: Sol LV 3 EXP 97 " "^battle: back to map 1"
    want=$(grep "^field: hero at" "$OUT/rw_$n.log" | env -u LD_PRELOAD tail -1 | env -u LD_PRELOAD sed -E 's/^field: hero at (\([0-9]+,[0-9]+\)).*/\1/')
    grep -q "^field: map 1 again .* start $want layer" "$OUT/rw_$n.log" || { echo "FAIL run_away $n: not back on $want"; step_failed $LINENO; }
    ! grep -qE "^battle: (victory|gil )" "$OUT/rw_$n.log" || { echo "FAIL run_away $n: a reward after the escape"; step_failed $LINENO; }
done
for n in half lonly ronly waitlist norun_story norun_boss norun_late; do
    ! grep -q "^battle: escaped" "$OUT/rw_$n.log" || { echo "FAIL run_away $n: escaped"; step_failed $LINENO; }
done
saw rw_half "^battle: end \(victory\)"
saw rw_waitlist "battle: config speed 3, messages 3, cursor return, mode wait"
grep -q "^battle: escaped" "$OUT/rw_canary.log" && { echo "FAIL run_away canary (the Run button never held) not caught"; step_failed $LINENO; } || echo "ok   run_away canary found"
:
}
block old_save
t_old_save() {

# 5d-old. A save file of the port's earlier builds (the M107 build's file01.dat) goes into save.bin once, and loads.
rm -rf "$OUT/old_save" && mkdir -p "$OUT/old_save" && env -u LD_PRELOAD zcat tools/testdata/old_save_v10.dat.gz >"$OUT/old_save/file03.dat"
printf '%s\n' '340 press start' '400 press confirm' '450 press confirm' '480 press confirm' '510 press confirm' '700 quit' >"$OUT/old.txt"
FFD_SAVE_DIR="$PWD/$OUT/old_save" run old_save 0 --no-encounters --replay "$OUT/old.txt"
grep -qF "is now File 3 of save.bin" "$OUT/old_save.log" && grep -qF "field: loaded save: map 1 (67,67)" "$OUT/old_save.log" &&
    [[ -f "$OUT/old_save/file03.dat.old" && ! -f "$OUT/old_save/file03.dat" ]] || { echo "FAIL old save"; step_failed $LINENO; }
:
}
block over_load resume
t_over_load() {

# 5d-over (Milestone 117, item (9)): a defeat leads to the title at once, and its Load Game goes on from the file (File 1 of 5d).
rm -rf "$OUT/over_save" && cp -r "$OUT/save_test" "$OUT/over_save"
printf '%s\n' '700 press confirm' '740 press confirm' '760 press confirm' '840 press start' '900 press down' '930 press confirm' \
    '980 press confirm' '1020 press confirm' '1060 press confirm' '1200 press right 60' '1400 quit' >"$OUT/over_load.txt"
FFD_SAVE_DIR="$PWD/$OUT/over_save" run over_load 0 --scene field --mute --battle 5 --hp 0:1 --no-encounters --replay "$OUT/over_load.txt"
for want in "battle: defeat -> game over" "field: game over -> title" 'title: select "Load Game"' "save screen: load file 1" \
            "scene: Title -> Field" "field: loaded save: map 1 (70,67) layer 0"; do
    grep -qF "$want" "$OUT/over_load.log" || { echo "FAIL over_load: missing '$want'"; step_failed $LINENO; }
done
:
}

# 5d-learn. MAGIC_CONTROL (map 800 event 6: "You learn the summoning spell
#     Chocobo", LearnMagicGlobal(50)) survives Quick Save -> Resume.
{ for f in $(seq 40 20 400); do echo "$f press confirm"; done
  printf '%s\n' '450 press menu' '475 press up' '480 press up' '485 press up' '490 press up' '500 press confirm' '520 press confirm' '550 press confirm' '600 quit'; } | late >"$OUT/learn.txt"
block learn
t_learn() {
FFD_SAVE_DIR="$PWD/$OUT/learn_save" run learn 0 --scene field --map 800 --start-event 6 --party 1 --no-encounters --replay "$OUT/learn.txt"
grep -qF "event: MAGIC_CONTROL learn 50 (party-wide)" "$OUT/learn.log" && grep -qF "field: quick save -> title" "$OUT/learn.log" ||
    { echo "FAIL learn: no MAGIC_CONTROL / quick save"; grep -E "MAGIC|quick" "$OUT/learn.log"; step_failed $LINENO; }
FFD_SAVE_DIR="$PWD/$OUT/learn_save" run learn_resume 0 --replay "$OUT/resume.txt"
# (Milestone 89: every MEMBER_STATUS record exists from the new game on, as in the original: the member-learned spells
# of all 24 records are ReadStartData's, 206 bits -- the emulated boot roster's count; before, only the members the
# port had created were counted: 6.)
grep -qF "field: loaded learned magic: 1 party-wide, 206 member" "$OUT/learn_resume.log" ||
    { echo "FAIL learn_resume"; grep "learned magic" "$OUT/learn_resume.log"; step_failed $LINENO; }
:
}

# 5d'. File list: a second save goes to File 2, File 1 is overwritten after the Yes / No question (No is preselected),
#      then File 2 is deleted (Select = Delete, two questions); the list opens on the last file used.
printf '%s\n' '30 press menu' '60 press up' '70 press up' '80 press up' '90 press confirm' \
    '110 press down' '120 press confirm' '150 press confirm' '170 press confirm' '190 screenshot build/test/save_list.png' \
    '200 press up' '210 press confirm' '230 press up' '240 press confirm' '270 press confirm' '290 press confirm' \
    '310 press down' '320 press select' '340 press confirm' '350 screenshot build/test/save_delete.png' '360 press left' \
    '370 press confirm' '390 screenshot build/test/save_deleted.png' '400 press confirm' '420 press cancel' '440 press cancel' \
    '460 quit' | late >"$OUT/files.txt"
block files over_load
t_files() {
FFD_SAVE_DIR="$PWD/$OUT/save_test" run files 0 --scene field --no-encounters --replay "$OUT/files.txt"
for want in "field: save map 1" "save screen: saved file 2" "save screen: saved file 1" "save screen: deleted file 2"; do
    grep -qF "$want" "$OUT/files.log" || { echo "FAIL files: missing '$want'"; step_failed $LINENO; }
done
# save.bin itself: the mark, the valid byte, the last file, File 1 used with a right sum, File 2 empty.
env -u LD_PRELOAD python3 -I -c '
import sys
b = open(sys.argv[1], "rb").read()
s = b[0x80:0x80 + 0x3B5C]
ok = len(b) == 260000 and b[:4] == b"FJ00" and b[5] == 3 and b[13] == 0 and s[0] == 3 and s[0x3B5B] == sum(s[:0x3B5B]) & 255
sys.exit(0 if ok and b[0x80 + 0x3B5C] == 0 and b[0x80 + 15 * 0x3B5C] == 3 else 1)' "$OUT/save_test/save.bin" ||
    { echo "FAIL files: save.bin"; step_failed $LINENO; }
:
}
block config
t_config() {

# 5d''. Config (Milestone 149, T10: the tabs Battle / Field / Sound / Display / Controls): every option of the original changes, is
#       written to config.ini and is read back by the next run (battle: speed 1, messages 6, Remember, Wait; BGM Mode Original
#       plays the sndc0_* chiptune); the tabs turn with Select / L / R.
rm -rf "$OUT/config_test"
late >"$OUT/config.txt" <<'SCRIPT'
30 press menu
50 press down
55 press down
60 press down
65 press down
70 press down
80 press confirm
100 press left
104 press right
110 press down
114 press left
118 press left
124 press down
128 press right
132 press right
136 press right
142 press down
146 press right
152 press down
156 press right
170 screenshot build/test/config_battle.png
180 press select
184 press l
188 press r
196 press down
200 press down
204 press right
210 screenshot build/test/config_field.png
220 press r
224 press left
228 press left
232 press left
236 press left
242 press down
246 press left
252 press down
256 press left
270 screenshot build/test/config_sound.png
280 press r
290 screenshot build/test/config_display.png
300 press r
304 press down
320 screenshot build/test/config_controls.png
330 press down
334 press confirm
344 screenshot build/test/config_help.png
350 press cancel
370 press cancel
380 press cancel
400 quit
SCRIPT
FFD_SAVE_DIR="$PWD/$OUT/config_test" run config 0 --scene field --no-encounters --replay "$OUT/config.txt"
for want in "config: open" "audio: bgm mode original (chiptune)" "game: config.ini saved"; do
    grep -qF "$want" "$OUT/config.log" || { echo "FAIL config: missing '$want'"; step_failed $LINENO; }
done
# Tabs: Select Battle -> Field, L back, R on, R, R, R.
[[ "$(grep -o 'config: tab [A-Za-z]*' "$OUT/config.log" | tr '\n' ' ')" == "config: tab Field config: tab Battle config: tab Field config: tab Sound config: tab Display config: tab Controls " ]] ||
    { echo "FAIL config: L/R / Select tabs"; grep 'config: tab' "$OUT/config.log"; step_failed $LINENO; }
grep -qE "audio: bgm [0-9]+ \(sndc0_" "$OUT/config.log" || { echo "FAIL config: Original did not play a sndc0_ track"; step_failed $LINENO; }
for kv in "bgm_volume = 80" "se_volume = 95" "minimap = 0" "battle_wait = 1" "cursor_remember = 1" \
    "battle_speed = 1" "message_speed = 6" "bgm_original = 1" "battle_transition = classic"; do
    grep -qxF "$kv" "$OUT/config_test/config.ini" || { echo "FAIL config: config.ini lacks '$kv'"; step_failed $LINENO; }
done
printf '%s\n' '200 quit' >"$OUT/config_battle.txt"
# (M201, T140: an effect kind -- --battle alone has no 0x74 line, length 0, and as in the original no effect is drawn)
FFD_ENCOUNT_KIND=1 FFD_ENCOUNT_LOG="$OUT/config_encount.txt" FFD_SAVE_DIR="$PWD/$OUT/config_test" run config_battle 0 --scene field --battle 1 --replay "$OUT/config_battle.txt"
grep -qF "battle: config speed 1, messages 6, cursor remember, mode wait" "$OUT/config_battle.log" &&
    grep -qF "game: config.ini loaded" "$OUT/config_battle.log" ||
    { echo "FAIL config: settings not applied in the next run"; step_failed $LINENO; }
grep -q "^classic" "$OUT/config_encount.txt" && ! grep -q "^new" "$OUT/config_encount.txt" ||
    { echo "FAIL config: Battle Transition Classic not used in the next run"; step_failed $LINENO; }
:
}

# T10 + T11 (Milestone 149): one Config in the game and on the title ("Settings" under Help, Return to title greyed), its tabs, the port's
# rows (Always Dash, Message Text, Save Anywhere, Autosave in Load, Battle Transition, the Display rows), kept in config.ini and read
# after a restart (FFD_PORT_ROWS=1: a replay reads the port's rows too), the Display rows applied at once (main.cpp's log lines), a
# broken config.ini (each broken row: its default), the title's rows over a loaded save's (the Load rule), and button remapping
# through SDL's real event path (FFD_VPAD: pad buttons, a trigger, keyboard keys): the new button works, the old one does the other
# action (swap), the controls page names the new ones, kept after a restart. Canaries: FFD_CONFIG_CANARY=title (the title's row not
# answered) / write (the VSync row not written) / cap (the FPS Cap row not applied), FFD_REMAP_CANARY=labels (the help reads the
# default table) must fail. Screenshots build/test/settings_*.png.
block settings
t_settings() {
local d="$OUT/settings" f
rm -rf "$d"; mkdir -p "$d/title" "$d/load" "$d/broken" "$d/remap"
cat >"$d/title.txt" <<'SCRIPT'
420 press start
470 press up
476 screenshot build/test/settings_title.png
480 press confirm
500 screenshot build/test/settings_battle.png
510 press up
516 press confirm
522 press r
530 press left
536 screenshot build/test/settings_field.png
540 press r
546 screenshot build/test/settings_sound.png
550 press r
556 press right
562 press down
565 press right
568 press down
570 press right
573 press down
576 press right
582 press down
586 press right
592 screenshot build/test/settings_display.png
600 press r
606 screenshot build/test/settings_controls.png
610 press confirm
616 screenshot build/test/settings_pad.png
620 press cancel
626 press down
630 press confirm
636 screenshot build/test/settings_keys.png
640 press cancel
644 press down
648 press down
656 press confirm
662 screenshot build/test/settings_defaults_ask.png
666 press cancel
670 press cancel
680 screenshot build/test/settings_back.png
690 press confirm
700 press cancel
720 quit
SCRIPT
FFD_SAVE_DIR="$PWD/$d/title" run st_title 0 --replay "$d/title.txt"
saw st_title 'title: select "Settings"' "config: open \(title\)" "config: always dash on" "config: screen windowed" "config: window size [0-9]+x[0-9]+" "config: screen shape 16:9" \
    "config: fps cap 120" "config: vsync off" "config: pad page" "config: key page" "config: back to defaults\?" "config: defaults kept" \
    "title: settings closed" "config: close"
[[ $(grep -c "config: open (title)" "$OUT/st_title.log") == 2 ]] || { echo "FAIL settings: Settings not open twice (Back returns to the title, the hand on it)"; step_failed $LINENO; }
! grep -q "config: return to title" "$OUT/st_title.log" || { echo "FAIL settings: Return to title worked on the title"; step_failed $LINENO; }
for kv in "always_dash = 1" "screen = windowed" "fps_cap = 120" "vsync = off" "screen_shape = 16:9"; do
    grep -qxF "$kv" "$d/title/config.ini" || { echo "FAIL settings: config.ini lacks '$kv'"; step_failed $LINENO; }
done
# kept after a restart, and the Display rows applied at once (a run that reads them: FFD_PORT_ROWS=1)
printf '%s\n' '420 press start' '470 press up' '480 press confirm' '500 press r' '506 press r' '512 press r' '520 press left' '523 press down' '526 press down' '529 press left' \
    '534 press down' '538 press right' '544 press down' '548 press left' '560 press cancel' '600 quit' >"$d/apply.txt"
FFD_PORT_ROWS=1 FFD_SAVE_DIR="$PWD/$d/title" run st_apply 0 --replay "$d/apply.txt"
saw st_apply "video: config.ini rows: screen windowed, window [0-9]+x[0-9]+, fps cap 120, vsync off" "game: config.ini loaded" \
    "video: screen borderless \(Config\)" "video: screen shape full: [0-9]+x[0-9]+ \(Config\)" "video: fps cap uncapped \(Config\)" "video: vsync on \(Config\)"
grep -qxF "fps_cap = uncapped" "$d/title/config.ini" || { echo "FAIL settings: FPS Cap Uncapped not kept"; step_failed $LINENO; }
# canaries: the title's row not answered, the VSync row not written, the FPS Cap row not applied
cp -r "$d/title" "$d/canary"
grep -v screenshot "$d/title.txt" >"$d/title_canary.txt"
FFD_CONFIG_CANARY=title FFD_SAVE_DIR="$PWD/$d/canary" run st_canary_title 0 --replay "$d/title_canary.txt"
grep -q "config: open (title)" "$OUT/st_canary_title.log" && { echo "FAIL settings canary (title row not answered) passed"; step_failed $LINENO; } ||
    echo "ok   settings canary (the title's row not answered) found"
rm -rf "$d/canary"; mkdir -p "$d/canary"
FFD_CONFIG_CANARY=write FFD_SAVE_DIR="$PWD/$d/canary" run st_canary_write 0 --replay "$d/title_canary.txt"
grep -qxF "vsync = off" "$d/canary/config.ini" && { echo "FAIL settings canary (a row not written) passed"; step_failed $LINENO; } ||
    echo "ok   settings canary (the VSync row not written) found"
FFD_CONFIG_CANARY=cap FFD_PORT_ROWS=1 FFD_SAVE_DIR="$PWD/$d/canary" run st_canary_cap 0 --replay "$d/apply.txt"
grep -q "video: fps cap uncapped (Config)" "$OUT/st_canary_cap.log" && { echo "FAIL settings canary (the cap ignored) passed"; step_failed $LINENO; } ||
    echo "ok   settings canary (the FPS Cap row not applied) found"
# a broken config.ini: every broken row its default, no crash
printf '%s\n' 'screen_shape = round' 'screen = sideways' 'window_size = huge' 'fps_cap = 77' 'vsync = maybe' 'pad_confirm = banana' 'key_menu = Escape' 'key_cancel = Up' \
    'pad_start = dpup' 'battle_speed = 99' >"$d/broken/config.ini"
FFD_PORT_ROWS=1 FFD_SAVE_DIR="$PWD/$d/broken" run st_broken 0 --scene field --no-encounters --auto-quit 40
saw st_broken "video: config.ini rows: screen borderless, window 1280x720, fps cap 60, vsync on" "game: config.ini pad_confirm = banana unknown: the default" \
    "game: config.ini key_menu = Escape unknown: the default" "game: config.ini key_cancel = Up unknown: the default" "game: config.ini pad_start = dpup unknown: the default"
# the Load rule: a row changed on the title's Settings stays over the loaded save's own config words (here Battle mode Active)
FFD_SAVE_DIR="$PWD/$d/load" run st_quick 0 --scene field --no-encounters --replay "$OUT/as_quick.txt"
printf '%s\n' '340 press start' '400 press up' '410 press confirm' '430 press left' '440 press cancel' '460 press down' '470 press confirm' \
    '530 press up' '540 press confirm' '570 press confirm' '800 quit' >"$d/load.txt"
FFD_SAVE_DIR="$PWD/$d/load" run st_load 0 --no-encounters --replay "$d/load.txt"
saw st_load "config: .* mode active" "title: settings closed \(rows changed here: 010\)" "field: loaded quick save" "game: the title's Config rows \(mask 010\) over the save's"
# T11: the buttons through SDL's controller / keyboard events (FFD_VPAD), the controls page (FFD_HELP_DUMP), a restart
env -u LD_PRELOAD python3 - "$d" <<'PY'
import sys
d = sys.argv[1]
def tap(f, b, n=4): return [f'{f} button {b} down', f'{f + n} button {b} up']
def key(f, k, n=4): return [f'{f} key {k} down', f'{f + n} key {k} up']
p = ['0 plug xbox'] + tap(60, 'y') + tap(100, 'down') + tap(107, 'down') + tap(114, 'down') + tap(121, 'down') + tap(128, 'down') + tap(145, 'a')
for f in (180, 200, 220, 240): p += tap(f, 'rb')
p += tap(260, 'a') + tap(280, 'a') + tap(300, 'x')                         # Choose -> X (the X action -> A)
for f in (320, 335, 350, 365): p += tap(f, 'down')
p += tap(385, 'x') + ['405 axis lt 32767', '415 axis lt 0']                 # Pause -> LT (LT's action -> Start)
p += tap(440, 'b') + tap(460, 'down') + tap(480, 'x') + tap(500, 'x') + key(520, 'K')  # keyboard: Choose -> K
p += tap(545, 'b') + tap(565, 'down') + tap(600, 'x')   # Help: the controls page (T35, M170: no Control row between)
p += tap(640, 'b') + tap(670, 'b') + tap(700, 'b')
p += tap(760, 'a') + tap(790, 'x') + ['820 axis lt 32767', '830 axis lt 0', '860 axis lt 32767', '870 axis lt 0'] + tap(900, 'start')
p += key(930, 'K') + key(960, 'Return') + key(990, 'Z')
open(f'{d}/remap.plan', 'w').write('\n'.join(p) + '\n')
open(f'{d}/remap.txt', 'w').write('284 screenshot build/test/settings_capture.png\n620 screenshot build/test/settings_controls_remapped.png\n1050 quit\n')
q = ['0 plug xbox'] + tap(60, 'x') + tap(90, 'a') + key(120, 'K') + ['150 axis lt 32767', '160 axis lt 0']
open(f'{d}/restart.plan', 'w').write('\n'.join(q) + '\n')
open(f'{d}/restart.txt', 'w').write('220 quit\n')
PY
FFD_HELP_DUMP=1 FFD_KEY_LOG=1 FFD_VPAD="$PWD/$d/remap.plan" FFD_SAVE_DIR="$PWD/$d/remap" run st_remap 0 --scene field --mute --no-encounters --replay "$d/remap.txt"
f="$OUT/st_remap.log"
want_in_order() {  # want_in_order <log> <fixed strings...>: each after the one before
    local log=$1 at=0 w n; shift
    for w in "$@"; do
        n=$(tail -n +"$((at + 1))" "$log" | grep -nF -m1 -- "$w" | cut -d: -f1)
        [[ -n "$n" ]] || { echo "FAIL settings: missing (in order) '$w' in $(basename "$log")"; return 1; }
        at=$((at + n))
    done
}
want_in_order "$f" "config: pad confirm = x (swapped with x)" "config: pad start = lefttrigger (swapped with lt)" "config: key confirm = K" \
    "controls: Talk / check / board or land the airship = X / K" "controls: Pause = LT / Space" "config: close" "menu: close" "+x" "+confirm" "+start" "+start" "+lt" "+confirm" "+confirm" ||
    step_failed $LINENO
for k in "pad_confirm = x" "pad_x = a" "pad_start = lefttrigger" "pad_lt = start" "key_confirm = K"; do
    grep -qxF "$k" "$d/remap/config.ini" || { echo "FAIL settings: config.ini lacks '$k'"; step_failed $LINENO; }
done
FFD_PORT_ROWS=1 FFD_KEY_LOG=1 FFD_VPAD="$PWD/$d/restart.plan" FFD_SAVE_DIR="$PWD/$d/remap" run st_restart 0 --scene field --mute --no-encounters --replay "$d/restart.txt"
want_in_order "$OUT/st_restart.log" "game: config.ini loaded" "+confirm" "+x" "+confirm" "+start" || step_failed $LINENO
rm -rf "$d/canary"; mkdir -p "$d/canary"
grep -v screenshot "$d/remap.txt" >"$d/remap_canary.txt"
FFD_REMAP_CANARY=labels FFD_HELP_DUMP=1 FFD_KEY_LOG=1 FFD_VPAD="$PWD/$d/remap.plan" FFD_SAVE_DIR="$PWD/$d/canary" run st_canary_labels 0 --scene field --mute --no-encounters --replay "$d/remap_canary.txt"
grep -qF "controls: Talk / check / board or land the airship = X / K" "$OUT/st_canary_labels.log" && { echo "FAIL settings canary (help with the default table) passed"; step_failed $LINENO; } ||
    echo "ok   settings canary (the controls page reading the default table) found"
:
}

# T10 (Milestone 150): EVERY SETTING VERIFIED TO WORK. Each Config row's value set with the pad in the game (the menu's Config), on the
# title's Settings, and read back after a restart; then what the game DOES, measured by tools/check_settings.py from the runs' own logs
# and traces (FFD_SETTING_LOG=1: battle_system / field_map_live; FFD_AUDIO_TRACE; FFD_ENCOUNT_LOG; FFD_FIELD_TRACE; FFD_TYPE_LOG):
# the gauge fill per Battle speed (60..124 steps, the original's table), the top message per Battle messages, the gauges held under Wait
# and running under Active while a list is open, Cursor location (the window reopens on the last Defend or on Attack), the transition
# drawn, BGM / SE (the row's millibels ordered, the mixed loudness per unit gain the same as at 100, 0 silent, the other unchanged), BGM
# Mode (the sndc / snd tunes on the title, field and in battle), the mini map, Always Dash (ticks a cell), Message Text, Control (the
# mouse: one touch path walks left / up / down by the way), Save Anywhere, Autosave in Load. The battles: --battle 1 at tick 300
# (FFD_BATTLE_AT, after the Config closed), FFD_SURPRISE=1 (a top message), FFD_BATTLE_FLAGS=2 (a loss is no game over); two of them
# traced for suite_ticks (the original under unicorn at speed 1 / messages 6 / Active and speed 6 / messages 1 / Wait). The table:
# $OUT/settings_table.txt. Canaries FFD_SETTING_CANARY=battle (Battle speed saved, not applied) / sound (the volumes) / field (the mini map)
# must fail their group. The Display rows: measured alone after the pool (sw_display), on Windows by tools/win/settings_measure.sh.
rm -rf "$OUT/sw" && env -u LD_PRELOAD python3 tools/check_settings.py write "$OUT/sw"
sw_battle() {  # sw_battle <name> [VAR=value ...]: one battle run of the table (in the game, or after a restart from the title's run)
    local n=$1 a; shift
    rm -rf "${OUT:?}/sw/${n:?}"; mkdir -p "$OUT/sw/$n"
    [[ $n == sw_restart* ]] && env -u LD_PRELOAD cp "$OUT/sw/${n/restart/title}/config.ini" "$OUT/sw/$n/"
    for a in "$@"; do export "${a?}"; done  # (run is a function: the extra variables exported around it)
    FFD_BATTLE_FLAGS=2 FFD_SURPRISE=1 FFD_BATTLE_AT=300 FFD_SETTING_LOG=1 FFD_AUDIO_TRACE="$OUT/sw/$n.aud" FFD_ENCOUNT_LOG="$OUT/sw/$n.enc" \
        FFD_SAVE_DIR="$PWD/$OUT/sw/$n" run "$n" 0 --mute --scene field --battle 1 --replay "$OUT/sw/$n.txt"
    for a in "$@"; do unset "${a%%=*}"; done
}
block sw_a
t_sw_a() { sw_battle sw_ref; sw_battle sw_game1 FFD_BTL_TRACE="$OUT/sw_game1.btl"; sw_battle sw_game2; :; }
block sw_b
t_sw_b() { sw_battle sw_game3; sw_battle sw_game4; :; }
block sw_c
t_sw_c() { sw_battle sw_game5; sw_battle sw_game6 FFD_BTL_TRACE="$OUT/sw_game6.btl"; :; }
block sw_d
t_sw_d() {
local i
for i in 1 2; do
    rm -rf "${OUT:?}/sw/sw_title$i"; mkdir -p "$OUT/sw/sw_title$i"
    FFD_SETTING_LOG=1 FFD_AUDIO_TRACE="$OUT/sw/sw_title$i.aud" FFD_SAVE_DIR="$PWD/$OUT/sw/sw_title$i" run sw_title$i 0 --mute --replay "$OUT/sw/sw_title$i.txt"
    sw_battle sw_restart$i
done
:
}
block sw_e
t_sw_e() {
local n seed args a d
while IFS='|' read -r n seed args; do  # (the field rows; a run "from:" another one reads that one's config.ini: the restart)
    rm -rf "${OUT:?}/sw/${n:?}"; mkdir -p "$OUT/sw/$n"
    if [[ $seed == from:* ]]; then env -u LD_PRELOAD cp "$OUT/sw/${seed#from:}/config.ini" "$OUT/sw/$n/"; elif [[ -n $seed ]]; then printf '%s\n' "$seed" >"$OUT/sw/$n/config.ini"; fi
    # shellcheck disable=SC2086
    FFD_ORIGINAL= FFD_TYPE_LOG=1 FFD_FIELD_TRACE="$OUT/sw/$n.ft" FFD_SETTING_LOG=1 FFD_SAVE_DIR="$PWD/$OUT/sw/$n" run "$n" 0 --mute --scene field $args --replay "$OUT/sw/$n.txt"
done <"$OUT/sw/fieldruns.txt"
# Autosave in Load (T45, Milestone 158: always on, the row is gone): a quick save, an old config.ini saying 0, the next run's Load: the entry.
d="$OUT/sw/sw_auto_always"; rm -rf "$d"; mkdir -p "$d"
printf 'autosave_in_load = 0\n' >"$d/config.ini"
FFD_ORIGINAL= FFD_SAVE_DIR="$PWD/$d" run "sw_auto_always_q" 0 --mute --scene field --no-encounters --replay "$OUT/as_quick.txt"
printf 'autosave_in_load = 0\n' >>"$d/config.ini"
FFD_ORIGINAL= FFD_SAVE_DIR="$PWD/$d" run "sw_auto_always_load" 0 --mute --no-encounters --replay "$OUT/sw/sw_auto_load.txt"
# T92 (Milestone 179)'s canary: FFD_T92_CANARY=read (an old config.ini's save_anywhere = 0 honoured again) -> the menu's Save is off in
# the town -> check_settings.py's sw_save_always must fail
d="$OUT/swc_t92"; rm -rf "$d"; mkdir -p "$d/sw_save_always"; env -u LD_PRELOAD cp "$OUT/sw/runs.txt" "$OUT/sw/fieldruns.txt" "$OUT/sw/sw_save_always.txt" "$d/"
printf 'save_anywhere = 0\n' >"$d/sw_save_always/config.ini"
FFD_T92_CANARY=read FFD_ORIGINAL= FFD_SETTING_LOG=1 FFD_SAVE_DIR="$PWD/$d/sw_save_always" run swc_t92 0 --mute --scene field --map 600 --no-encounters \
    --replay "$d/sw_save_always.txt"
env -u LD_PRELOAD cp "$OUT/swc_t92.log" "$d/sw_save_always.log"
if grep -q "^menu: command 9 is off" "$d/sw_save_always.log" && ! grep -q "^menu: saved" "$d/sw_save_always.log"; then echo "ok   t92 canary read (Save off) caught"
else echo "FAIL t92 canary read passed"; step_failed $LINENO; fi
:
}
block settings_work sw_a sw_b sw_c sw_d sw_e
t_settings_work() {
env -u LD_PRELOAD python3 tools/check_settings.py check "$OUT/sw" "$OUT" >"$OUT/settings_table.txt" ||
    { echo "FAIL settings_work: a setting does not do what it says"; grep -E "FAIL" "$OUT/settings_table.txt" | head; step_failed $LINENO; }
env -u LD_PRELOAD tail -1 "$OUT/settings_table.txt"
:
}
block settings_work_canary sw_a
t_settings_work_canary() {
local c g n d
# (M185, T102 (c): group "menu" -- the menu's own SE 1 under SE 0 -- by FFD_T102_CANARY=menuvol: the menu sound puts the SE volume to 100)
for c in battle:sw_game1 sound:sw_game1 field:sw_game2 menu:sw_game4; do
    g=${c%%:*} n=${c#*:} d="$OUT/swc_$g"
    local cv="FFD_SETTING_CANARY=$g"; [[ $g == menu ]] && cv="FFD_T102_CANARY=menuvol"
    rm -rf "$d"; mkdir -p "$d/$n"; env -u LD_PRELOAD cp "$OUT/sw/runs.txt" "$OUT/sw/sw_ref.aud" "$d/"
    grep -v screenshot "$OUT/sw/$n.txt" >"$d/$n.txt"  # (no pictures: the real runs' own stay)
    export "${cv?}"  # (run is a function: the canary's variable exported around it, as sw_battle does)
    FFD_BATTLE_FLAGS=2 FFD_SURPRISE=1 FFD_BATTLE_AT=300 FFD_SETTING_LOG=1 FFD_AUDIO_TRACE="$d/$n.aud" FFD_ENCOUNT_LOG="$d/$n.enc" \
        FFD_SAVE_DIR="$PWD/$d/$n" run "swc_$g" 0 --mute --scene field --battle 1 --replay "$d/$n.txt"
    unset "${cv%%=*}"
    env -u LD_PRELOAD cp "$OUT/swc_$g.log" "$d/$n.log"
    env -u LD_PRELOAD python3 tools/check_settings.py check "$d" "$d" --only "$n" --expect-fail "$g" >"$d/table.txt" &&
        echo "ok   settings_work canary $g (saved, not applied) found" ||
        { echo "FAIL settings_work canary $g passed"; tail -3 "$d/table.txt"; step_failed $LINENO; }
done
:
}

# 5e. Items (boot_data.dat item table, system_message table 6 names): a
#     Prologue shop (map 507 event 2) sells Potions; the menu's Item page
#     lists the bag; Equipment swaps Sol's Short Sword for a Broadsword
#     (menu Attack 27 -> 30, CalcViewAtc); the battle Item command drinks a Potion. Levels and
#     stats come from the level table and the starting equipment.
#     Milestone 84: the shop runs the verified MenuClass shop pages (game/menu_shop.cpp): it opens on the buy list
#     (ShopInitInternal), Confirm opens the quantity page (ShopFuncItemBuySelect), Right x 2 = 3 (ShopItemNum),
#     Confirm pays (ShopFuncItemBuyItem: 3 x the record's price 30); R (the sell tab, 0x2711) lists the bag
#     (MakeList), Confirm / Confirm sells the Broadsword at half its price 250 (ShopFuncItemSeal*); L returns to the
#     buy list and Cancel closes the shop. The prices are the item records', not port-chosen numbers.
cat >"$OUT/shop.txt" <<'SCRIPT'
40 press confirm
60 press right
70 press right
80 screenshot build/test/shop_qty.png
90 press confirm
120 press r
140 screenshot build/test/shop_sell.png
150 press confirm
170 press confirm
210 press l
230 press cancel
260 quit
SCRIPT
block shop
t_shop() {
FFD_MENU_VIEW=1 run shop 0 --scene field --map 507 --start-event 2 --gil 500 --no-encounters --item 21 --replay "$OUT/shop.txt"
for want in "[R5.0 Sundries]" "[R0.1 Maiden's Kiss | 60 #58]" "[R13.3 Potion | X | 1 | 30 | Gil #58]" "[R7.1* Sell]" "[R13.2 Sell | 125]" \
    "shop: bought 3 x Potion for 90 gil (gil 410)" "shop: sold 1 x Broadsword for 125 gil (gil 535)" \
    "shop: close"; do
    grep -qF "$want" "$OUT/shop.log" || { echo "FAIL shop: missing '$want'"; grep "shop:" "$OUT/shop.log" | tail -4; step_failed $LINENO; }
done
:
}
block items
t_items() {
printf '%s\n' '40 press menu' '60 press confirm' '80 screenshot build/test/menu_items.png' '90 press cancel' \
    '110 press down' '115 press down' '120 press confirm' '130 press confirm' '140 press confirm' '170 press confirm' \
    '185 screenshot build/test/menu_items_equip.png' '200 quit' | late >"$OUT/items.txt"
run items 0 --scene field --no-encounters --item 420:2 --item 21 --replay "$OUT/items.txt"
grep -qF "menu: Sol equips Broadsword in R.Hand (ATK 30 DEF 3)" "$OUT/items.log" ||
    { echo "FAIL equipment"; grep "menu:" "$OUT/items.log" | tail -3; step_failed $LINENO; }
# Milestone 88: the MenuState image carries SetJobStatus(m, false)'s derived terms, so the Equip page's own stats
# (+0x324 / +0x32c) match the record's RecalcStats (before: STR 0 in the image, ATK 18).
grep -qF "menu: Sol equip page shows ATK 30 DEF 3" "$OUT/items.log" ||
    { echo "FAIL equipment: the Equip page's stats"; grep "menu:" "$OUT/items.log" | tail -3; step_failed $LINENO; }
:
}
block scenario_switch
t_scenario_switch() {
# Milestone 88: the scenario switch. Scenario 0's last map (2901) sets variable 5:3 = 2 and changes to map 0; the
# verified FieldClass::LoadMap scenario check (scen::SyncStory) runs the verified GameClass::LoadStoryGameData for
# scenario 2 (Light chapter 1), whose group (LoadScenarioData's table under the emulator: 0,0,1,2,..) is 1.
{ for f in $(seq 20 10 400); do echo "$f press confirm"; done; echo "400 quit"; } >"$OUT/scenario_switch.txt"
run scenario_switch 0 --scene field --map 2901 --no-encounters --replay "$OUT/scenario_switch.txt"
for want in "field: story data of scenario 0 (group 0)" "field: chapter 2: 91 maps" \
    "field: story data of scenario 2 (group 1)" "field: map 0 (5x5, 4 layers"; do
    grep -qF "$want" "$OUT/scenario_switch.log" || { echo "FAIL scenario_switch: missing '$want'"; step_failed $LINENO; }
done
:
}
block equip_strong
t_equip_strong() {
# Milestone 86: the Equip page opens through the verified InitMenuMode(5) and Start is its optimum button (EquipFunc's
# tap 0xa8 -> the verified SetEquipStrong): with a Broadsword and an Iron Sword in the bag it takes the Iron Sword (the
# sort MakeSort / g_EquipStrongSortValList give, verified under unicorn; the ATK / DEF numbers are not asserted).
printf '%s\n' '40 press menu' '60 press confirm' '90 press cancel' '110 press down' '115 press down' '120 press confirm' '130 press confirm' \
    '150 press start' '185 screenshot build/test/menu_equip_strong.png' '200 quit' | late >"$OUT/equip_strong.txt"
run equip_strong 0 --scene field --no-encounters --item 420:2 --item 21 --item 22 --replay "$OUT/equip_strong.txt"
grep -qF "menu: Sol equips Iron Sword in R.Hand" "$OUT/equip_strong.log" ||
    { echo "FAIL equip_strong"; grep "menu:" "$OUT/equip_strong.log" | tail -3; step_failed $LINENO; }
:
}
block menu_potion
t_menu_potion() {
# Milestone 83: the item page's use and the Magic page's field cast run the verified MenuClass::ItemEffect /
# UseMagic (game/menu_class.cpp) on the party's MEMBER_STATUS images. A Potion (magic record 298: formula 6, 2 x 50)
# brings Sol from 20 HP to his maximum; Cure on a member at full HP has no effect (UseMagic skips HP == max HP) and
# on Sol at 5 HP heals him with Diana's MP paying the cost.
# Milestone 85: the target pick is the verified MenuClass::MagicFunc (sub modes 2 / 3): it starts on the first party
# slot (GetNextMemberPos(0, 1), 0x3ffe7c), so Sol is healed first and Down then picks Diana.
printf '%s\n' '40 press menu' '60 press confirm' '80 press confirm' '100 press confirm' '120 press confirm' '160 quit' | late >"$OUT/menu_potion.txt"  # (T103: Use first)
run menu_potion 0 --scene field --no-encounters --item 420:2 --hp 0:20 --replay "$OUT/menu_potion.txt"
grep -qF "menu: used Potion on Sol (HP 71/71" "$OUT/menu_potion.log" ||
    { echo "FAIL menu_potion"; grep "menu:" "$OUT/menu_potion.log" | tail -3; step_failed $LINENO; }
:
}
block item_page
t_item_page() {
# Milestone 109: the Item page is the verified MenuClass::ItemFunc: an item moved (R), used; the memory edit (a Small Memory
# raises a stat of the party by its record's 3: two of them 10 -> 16).
printf '%s\n' '40 press menu' '60 press confirm' '80 press confirm' '100 screenshot build/test/item_page.png' '110 press x' '120 press right' '125 press down' \
    '130 press confirm' '150 press confirm' '170 press confirm' '190 press cancel' '210 press cancel' '220 press cancel' '240 press cancel' '270 quit' \
    | late >"$OUT/item_page.txt"  # (T103, Milestone 181: Use first; one more Cancel out of the list)
FFD_MENU_PLACE=1 run item_page 0 --scene field --no-encounters --item 420:2 --item 21 --item 22 --hp 0:20 --replay "$OUT/item_page.txt"
for want in "menu: item moved from place 0 to 3" "menu: used Potion on Sol (HP 71/71"; do
    grep -qF "$want" "$OUT/item_page.log" || { echo "FAIL item_page: missing '$want'"; grep "menu:" "$OUT/item_page.log" | tail -3; step_failed $LINENO; }
done
:
}
block memory_edit
t_memory_edit() {
printf '%s\n' '40 press menu' '60 press confirm' '80 press confirm' '100 press confirm' '115 press right' '125 press right' '165 press up' \
    '185 screenshot build/test/memory_edit.png' '190 press confirm' '210 press confirm' '250 press cancel' '260 press cancel' '280 press cancel' '310 quit' \
    | late >"$OUT/memory_edit.txt"  # (T103, Milestone 181: Use first; one more Cancel)
FFD_MENU_PLACE=1 run memory_edit 0 --scene field --no-encounters --item 437:3 --replay "$OUT/memory_edit.txt"
grep -qF "menu: the party's stats are now 16 10 10 10 10" "$OUT/memory_edit.log" && grep -qF "menu: 2 x Small Memory left the bag" "$OUT/memory_edit.log" ||
    { echo "FAIL memory_edit"; grep "menu:" "$OUT/memory_edit.log" | tail -3; step_failed $LINENO; }
:
}
block menu_cure
t_menu_cure() {
# Milestone 90: the Magic page is the verified MenuClass::MenuFunc -> MagicFunc from the page's command (sub 0) through
# the spell list (sub 1) to the target pick (sub 2 / 3): Confirm on the command, on Cure, on Sol, then Down to Diana.
printf '%s\n' '40 press menu' \
    '135 press down' '150 press confirm' '160 press down' \
    '170 press confirm' '190 press confirm' '200 press confirm' '215 press confirm' '240 press down' '250 press confirm' \
    '270 press cancel' '280 press cancel' '300 quit' | late >"$OUT/menu_cure.txt"
FFD_MENU_PLACE=1 run menu_cure 0 --scene field --no-encounters --party 0,6,1,7 --row 6:1 --magic 1,2,3 --hp 0:5 --replay "$OUT/menu_cure.txt"
for want in "menu: Diana casts Cure on Diana: no effect" "menu: Diana casts Cure on Sol: +" ; do
    grep -qF "$want" "$OUT/menu_cure.log" || { echo "FAIL menu_cure: missing '$want'"; grep "menu:" "$OUT/menu_cure.log"; step_failed $LINENO; }
done
:
}
block menu_view
t_menu_view() {
# Milestone 110: menu_view. The pages show what the verified draw functions name (game/menu_view.cpp, emu_view): the top page, both Status pages
# (L / R the member, Left / Right the page), an item's equippable jobs, the spells and their help. The colours: 808080ff off,
# f26522ff HP under an eighth.
printf '%s\n' '50 press menu' '70 screenshot build/test/menu_top.png' '80 press down' '85 press down' '90 press down' '100 press confirm' '110 press confirm' \
    '125 screenshot build/test/menu_status1.png' '130 press right' '145 screenshot build/test/menu_status2.png' '150 press r' \
    '160 press cancel' '170 press up' '175 press up' '180 press confirm' '190 press down' '200 press confirm' '215 press confirm' \
    '230 screenshot build/test/menu_spells.png' '240 press cancel' '250 press cancel' '260 press up' '270 press confirm' '285 press confirm' \
    '300 press menu' '315 screenshot build/test/menu_item_detail.png' '335 quit' | late >"$OUT/menu_view.txt"  # (T103: Use first, 285)
FFD_MENU_VIEW=1 FFD_MENU_PLACE=1 FFD_IMODE_BOX_LOG=1 run menu_view 0 --scene field --no-encounters --party 0,6,1,7 --row 6:1 --magic 1,2,3 --hp 0:5 --item 21:3 --item 420:2 \
    --gil 1234 --replay "$OUT/menu_view.txt"
for want in "menu: view 0.0: [L37 Gil] [L38 1234]" "[R7.2* Item]" "[L214 3]" "[L234 5 f26522ff] [L235 /] [L236 71]" "menu: view 6.1:" \
            "[R8.0 R-Hand | Short Sword #62]" "[R1.0* Cure #" "[R1.1 Libra #" "White Mag.Lv.1" "[R6.1 Broadsword | Equippable jobs | Jobless]"; do
    grep -qF "$want" "$OUT/menu_view.log" || { echo "FAIL menu_view: missing '$want'"; grep "menu: view" "$OUT/menu_view.log" | cut -c1-600; step_failed $LINENO; }
done
:
}
block imode_look menu menu_view battle_bottom menu_pages menu_equip item_page memory_edit menu_cure job_change menu_lr job_list
t_imode_look() {
# Milestone 138 (PHASE2.md STEP 3, the first group: the top page and Status in i-mode's look; tools/imode_menu/README.md):
# (1) the places: every window, text and hand of the pages where it stood before the new look (place_before_<replay>.txt), but for the
#     moves place_moved.txt lists (texts kept off the i-mode frames); canary: one window moved by 2 -> must fail;
# (2) the look: texts plain (no shadow), their colours ones the i-mode code draws with (colors.py), inside a window's frame, at least 6
#     i-mode pixels between neighbours on a line; canary: the texts 20 closer -> must fail (M151: was 4; M169: was 10, T60 spread the rows);
# (3) the boxes: each one the game drew, its calls against the jar's own routine (class j, a(Graphics, x, y, w, h)) under the Java
#     harness: 0 mismatches; canary FFD_IMODE_BOX_CANARY=1 (band 3's blue one higher) -> must fail.
local P=tools/imode_menu/check_place.py
# (Milestone 152, B2: the pages Job .. formation in THE T26 STYLE: their places are the new drawing's (the user's rule, PHASE2.md section 3),
#  a before file for each replay that reaches them)
local PAIRS=() r
for r in menu_view menu menu_pages menu_equip item_page memory_edit menu_cure job_change menu_lr job_list; do
    PAIRS+=(tools/imode_menu/place_before_$r.txt "$OUT/$r.log")
done
env -u LD_PRELOAD python3 $P compare "${PAIRS[@]}" >"$OUT/imode_place.txt" 2>&1 && env -u LD_PRELOAD tail -2 "$OUT/imode_place.txt" ||
    { echo "FAIL imode_look: places"; env -u LD_PRELOAD head -14 "$OUT/imode_place.txt"; step_failed $LINENO; }
env -u LD_PRELOAD python3 $P compare tools/imode_menu/place_before_menu_view.txt "$OUT/menu_view.log" --canary-move >"$OUT/imode_place_canary.txt" 2>&1 &&
    { echo "FAIL imode_look: the place canary passed"; step_failed $LINENO; }
env -u LD_PRELOAD python3 $P look $(printf '%s\n' "${PAIRS[@]}" | grep "^$OUT/") >"$OUT/imode_look.txt" 2>&1 && env -u LD_PRELOAD tail -1 "$OUT/imode_look.txt" ||
    { echo "FAIL imode_look: the look"; env -u LD_PRELOAD head -14 "$OUT/imode_look.txt"; step_failed $LINENO; }
env -u LD_PRELOAD python3 $P look "$OUT/menu_view.log" --canary-room >"$OUT/imode_look_canary.txt" 2>&1 &&
    { echo "FAIL imode_look: the room canary passed"; step_failed $LINENO; }
env -u LD_PRELOAD python3 tools/imode_menu/check_box.py --min 20 "$OUT/menu_view.log" "$OUT/menu.log" "$OUT"/battle_row5_*.log >"$OUT/imode_box.txt" 2>&1 &&
    env -u LD_PRELOAD tail -1 "$OUT/imode_box.txt" || { echo "FAIL imode_look: boxes"; env -u LD_PRELOAD head -8 "$OUT/imode_box.txt"; step_failed $LINENO; }
grep -v screenshot "$OUT/menu.txt" >"$OUT/imode_box_canary_replay.txt"  # (the menu replay without its pictures)
FFD_IMODE_BOX_LOG=1 FFD_IMODE_BOX_CANARY=1 run imode_box_canary 0 --scene field --replay "$OUT/imode_box_canary_replay.txt"
env -u LD_PRELOAD python3 tools/imode_menu/check_box.py "$OUT/imode_box_canary.log" >"$OUT/imode_box_canary.txt" 2>&1 &&
    { echo "FAIL imode_look: the box canary passed"; step_failed $LINENO; }
grep -q "mismatches" "$OUT/imode_box_canary.txt" && env -u LD_PRELOAD tail -1 "$OUT/imode_box_canary.txt" | sed 's/^/canary: /'
# (4) Milestone 151, T26: the top page at PHASE2.md T26's places (tools/imode_menu/check_t26.py: the five windows, the party rows, the one
#     command column, Time / Gil, Change / Back, the portraits 1:1, the chosen row's black + yellow + hand); canaries FFD_T26_CANARY=
#     move (the Time window 1 i-mode px right) / scale (the portraits at 0.72) / yellow (the chosen row without yellow) / noplace (T48,
#     Milestone 169: the place's name left out of the place window) -> each must fail.
env -u LD_PRELOAD python3 tools/imode_menu/check_t26.py "$OUT/menu.log" "$OUT/menu_view.log" >"$OUT/t26.txt" 2>&1 && env -u LD_PRELOAD tail -1 "$OUT/t26.txt" ||
    { echo "FAIL imode_look: T26's top page"; env -u LD_PRELOAD head -10 "$OUT/t26.txt"; step_failed $LINENO; }
local c
# (T48, Milestone 169: the place window on maps with a name -- Lux, one line; the Northern Cave Entrance, two -- with --want-place; canary
#  FFD_T26_CANARY=noplace on the cave -> must fail)
printf '%s\n' '40 press menu' '70 press up' '90 quit' >"$OUT/t26_place.txt"
FFD_MENU_PLACE=1 run t26_place_lux 0 --scene field --map 500 --pos 33,40 --no-encounters --party 0,12,13,14 --mute --replay "$OUT/t26_place.txt"
FFD_MENU_PLACE=1 run t26_place_cave 0 --scene field --map 905 --no-encounters --party 0,6,1,7 --mute --replay "$OUT/t26_place.txt"
# (T104, Milestone 181: Time / Gil's values on their labels' lines -- the gil of 1 digit (Lux) and of 8 (the playtester's save in the World
#  of Dusk, block t104's run t104_dusk))
FFD_MENU_PLACE=1 run t26_place_gil1 0 --scene field --map 500 --pos 33,40 --no-encounters --party 0,12,13,14 --gil 1 --mute --replay "$OUT/t26_place.txt"
env -u LD_PRELOAD python3 tools/imode_menu/check_t26.py --want-place "$OUT/t26_place_lux.log" "$OUT/t26_place_cave.log" "$OUT/t26_place_gil1.log" >"$OUT/t26_place.out" 2>&1 &&
    env -u LD_PRELOAD tail -1 "$OUT/t26_place.out" || { echo "FAIL imode_look: T48's place window"; env -u LD_PRELOAD head -6 "$OUT/t26_place.out"; step_failed $LINENO; }
FFD_T26_CANARY=noplace FFD_MENU_PLACE=1 run t26_canary_noplace 0 --scene field --map 905 --no-encounters --party 0,6,1,7 --mute --replay "$OUT/t26_place.txt"
if env -u LD_PRELOAD python3 tools/imode_menu/check_t26.py --want-place "$OUT/t26_canary_noplace.log" >/dev/null 2>&1; then
    echo "FAIL imode_look: the T26 canary noplace passed"; step_failed $LINENO
else echo "ok   imode_look T26 canary (noplace) found"; fi
for c in move scale yellow valuesup; do  # (valuesup: T104, Milestone 181)
    FFD_T26_CANARY=$c FFD_MENU_PLACE=1 run "t26_canary_$c" 0 --scene field --replay "$OUT/imode_box_canary_replay.txt"
    if env -u LD_PRELOAD python3 tools/imode_menu/check_t26.py "$OUT/t26_canary_$c.log" >/dev/null 2>&1; then echo "FAIL imode_look: the T26 canary $c passed"; step_failed $LINENO
    else echo "ok   imode_look T26 canary ($c) found"; fi
done
# (5) Milestone 152 (B2): the pages Job, Ability, Item, Magic/Skills, Equipment, Status and the formation in THE T26 STYLE
#     (tools/imode_menu/check_pages.py: each page's windows, on whole i-mode pixels and none over another; the chosen row's black + yellow +
#     hand; the portraits 1:1); canaries FFD_T26_CANARY= yellow (the chosen rows without yellow) / pagemove (the Magic page's spells window
#     1 i-mode px right) on the menu_cure replay -> each must fail.
env -u LD_PRELOAD python3 tools/imode_menu/check_pages.py $(printf '%s\n' "${PAIRS[@]}" | grep "^$OUT/") >"$OUT/t26_pages.txt" 2>&1 &&
    env -u LD_PRELOAD tail -1 "$OUT/t26_pages.txt" || { echo "FAIL imode_look: the pages in THE T26 STYLE"; env -u LD_PRELOAD head -10 "$OUT/t26_pages.txt"; step_failed $LINENO; }
for c in yellow pagemove; do
    FFD_T26_CANARY=$c FFD_MENU_PLACE=1 run "t26_pages_canary_$c" 0 --scene field --no-encounters --party 0,6,1,7 --row 6:1 --magic 1,2,3 --hp 0:5 \
        --replay "$OUT/menu_cure.txt"
    if env -u LD_PRELOAD python3 tools/imode_menu/check_pages.py "$OUT/t26_pages_canary_$c.log" >/dev/null 2>&1; then
        echo "FAIL imode_look: the pages canary $c passed"; step_failed $LINENO
    else echo "ok   imode_look pages canary ($c) found"; fi
done
:
}
block leftover menu
t_leftover() {
# Milestone 153 (PHASE2.md B3, THE PLACE-NAME BANNER and THE LEFTOVER SWEEP; tools/imode_menu/check_frames.py):
# (1) the code: the old frame drawers are gone (menu::Panel / Pill / Backdrop, FieldMenu::DrawPanel, the gradient MsgWindow), gradient fills only
#     in the allowed files with their render::GradientTag;
# (2) the place-name banner (Lux) at 640 x 384, 1280 x 800 and 1920 x 1080: i-mode's box, the letters centred both ways (+-1 i-mode px; every
#     banner of every run is checked again after the pool, step "frames"); canary FFD_BANNER_CANARY=1 (the name 2 low) -> must fail;
# (3) the field's PAUSE window (Start on the field) in i-mode's box;
# (4) canary FFD_OLD_FRAME_CANARY=1 (one old gradient window over the menu page) -> check_frames.py logs must fail.
env -u LD_PRELOAD python3 tools/imode_menu/check_frames.py code >"$OUT/frames_code.txt" 2>&1 && env -u LD_PRELOAD tail -1 "$OUT/frames_code.txt" ||
    { echo "FAIL leftover: old frame code"; env -u LD_PRELOAD head -8 "$OUT/frames_code.txt"; step_failed $LINENO; }
local sz
for sz in 640x384 1280x800 1920x1080; do
    printf '20 screenshot build/test/banner_%s.png\n30 quit\n' "$sz" >"$OUT/banner_$sz.txt"
    run "banner_$sz" 0 --scene field --map 500 --pos 33,40 --no-encounters --size "$sz" --replay "$OUT/banner_$sz.txt"
done
env -u LD_PRELOAD python3 tools/imode_menu/check_frames.py banner "$OUT"/banner_*x*.log --views 640x384,640x400,768x432 >"$OUT/banner_room.txt" 2>&1 &&
    env -u LD_PRELOAD tail -1 "$OUT/banner_room.txt" || { echo "FAIL leftover: the banner's room"; env -u LD_PRELOAD head -6 "$OUT/banner_room.txt"; step_failed $LINENO; }
FFD_BANNER_CANARY=1 run banner_canary 0 --scene field --map 500 --pos 33,40 --no-encounters --replay "$OUT/banner_640x384.txt"
if env -u LD_PRELOAD python3 tools/imode_menu/check_frames.py banner "$OUT/banner_canary.log" >/dev/null 2>&1; then
    echo "FAIL leftover: the banner canary passed"; step_failed $LINENO
else echo "ok   leftover banner canary found"; fi
printf '%s\n' '40 press start' '50 screenshot build/test/field_pause_box.png' '60 press start' '80 quit' >"$OUT/field_pause.txt"
run field_pause 0 --scene field --map 500 --pos 33,40 --no-encounters --replay "$OUT/field_pause.txt"
grep -q "^frame: imode pause " "$OUT/field_pause.log" || { echo "FAIL leftover: the field's PAUSE window not in i-mode's box"; step_failed $LINENO; }
# (5) the screens of the inventory no other replay reaches: the shop's item detail (Sell, the Save key on the Broadsword: ShopItemDetailFunc)
#     and the only SENTENCE window (scenario 15's map 200, event 14: the adamantite count, its box grown for the port's font)
printf '%s\n' '40 press r' '60 screenshot build/test/shop_sell_t26.png' '70 press menu' '90 screenshot build/test/shop_detail.png' '100 quit' >"$OUT/shop_detail.txt"
run shop_detail 0 --scene field --map 507 --start-event 2 --gil 500 --no-encounters --item 21 --item 1 --party 0,6,1,7 --replay "$OUT/shop_detail.txt"
grep -q "^frame: imode itemdetail " "$OUT/shop_detail.log" || { echo "FAIL leftover: the shop's item detail not drawn"; step_failed $LINENO; }
printf '%s\n' '10 screenshot build/test/sentence_window.png' '40 quit' >"$OUT/sentence_window.txt"
run sentence_window 0 --scene field --chapter 15 --map 200 --start-event 14 --no-encounters --replay "$OUT/sentence_window.txt"
grep -q "^frame: imode sentence 46 109 91 39" "$OUT/sentence_window.log" ||  # (M158, T39: grown 9 up, the line centred 15 / 15; M155: 46 118 91 30)
    { echo "FAIL leftover: the sentence window's box (grown for its text)"; grep "^frame: imode sentence" "$OUT/sentence_window.log"; step_failed $LINENO; }
grep -v screenshot "$OUT/menu.txt" >"$OUT/old_frame_canary_replay.txt"
FFD_OLD_FRAME_CANARY=1 run old_frame_canary 0 --scene field --replay "$OUT/old_frame_canary_replay.txt"
if env -u LD_PRELOAD python3 tools/imode_menu/check_frames.py logs "$OUT/old_frame_canary.log" >"$OUT/old_frame_canary.txt" 2>&1; then
    echo "FAIL leftover: the old frame canary passed"; step_failed $LINENO
else echo "ok   leftover old frame canary: $(env -u LD_PRELOAD tail -1 "$OUT/old_frame_canary.txt")"; fi
:
}
block topbars
t_topbars() {
# Milestone 154 (PHASE2.md T34, tools/imode_menu/check_topbars.py): every thin top bar ONE solid opaque blue (the jar's band 3), its grey border
# and corner pieces opaque: the place-name banner ("Lux", tick 40: after the map's fade-in), the battle's top bar (the spell's name, Cure)
# and a menu title line (the shop's name bar), each at 640 x 384, 1280 x 800 and 1920 x 1080 (FFD_TOPBAR_LOG: "imodebar: ..."); canary
# FFD_TOPBAR_CANARY=1 (band 0 left over the fill's top rows) -> must fail. Screenshots topbar_<screen>_<size>.png.
local sz a=()
mkdir -p "$OUT/topbar_save" && printf 'battle_wait = 1\nbattle_speed = 3\n' >"$OUT/topbar_save/config.ini"
for sz in 640x384 1280x800 1920x1080; do
    printf '%s\n' "40 screenshot build/test/topbar_banner_$sz.png" '50 quit' >"$OUT/topbar_banner_$sz.txt"
    FFD_TOPBAR_LOG=1 run "topbar_banner_$sz" 0 --scene field --map 500 --pos 33,40 --no-encounters --size "$sz" --replay "$OUT/topbar_banner_$sz.txt"
    printf '%s\n' '300 press down' '310 press confirm' '320 press confirm' '330 press left' '338 press down' '346 press left' '354 press right' \
        '362 press right' '374 press left' '404 press confirm' "450 screenshot build/test/topbar_battle_$sz.png" '460 quit' >"$OUT/topbar_battle_$sz.txt"
    FFD_TOPBAR_LOG=1 FFD_SURPRISE=1 FFD_SAVE_DIR="$PWD/$OUT/topbar_save" run "topbar_battle_$sz" 0 --size "$sz" --scene field --battle 1 --party 6 \
        --magic 1,2,3 --mute --replay "$OUT/topbar_battle_$sz.txt"
    printf '%s\n' "40 screenshot build/test/topbar_shop_$sz.png" '50 quit' >"$OUT/topbar_shop_$sz.txt"
    FFD_TOPBAR_LOG=1 run "topbar_shop_$sz" 0 --size "$sz" --scene field --map 507 --start-event 2 --gil 500 --no-encounters --party 0,6,1,7 \
        --replay "$OUT/topbar_shop_$sz.txt"
    a+=(banner "build/test/topbar_banner_$sz.png" "$OUT/topbar_banner_$sz.log" battle "build/test/topbar_battle_$sz.png" "$OUT/topbar_battle_$sz.log"
        shop "build/test/topbar_shop_$sz.png" "$OUT/topbar_shop_$sz.log")
done
env -u LD_PRELOAD python3 tools/imode_menu/check_topbars.py "${a[@]}" >"$OUT/topbars.txt" 2>&1 && env -u LD_PRELOAD tail -1 "$OUT/topbars.txt" ||
    { echo "FAIL topbars"; env -u LD_PRELOAD grep -v ": 0 wrong" "$OUT/topbars.txt" | head -6; step_failed $LINENO; }
printf '%s\n' '40 screenshot build/test/topbar_canary.png' '50 quit' >"$OUT/topbar_canary.txt"
FFD_TOPBAR_CANARY=1 FFD_TOPBAR_LOG=1 run topbar_canary 0 --scene field --map 500 --pos 33,40 --no-encounters --replay "$OUT/topbar_canary.txt"
if env -u LD_PRELOAD python3 tools/imode_menu/check_topbars.py banner build/test/topbar_canary.png "$OUT/topbar_canary.log" >/dev/null 2>&1; then
    echo "FAIL topbars: the canary (one band left) passed"; step_failed $LINENO
else echo "ok   topbars canary (one band left) found"; fi
:
}
block textroom_canary
t_textroom_canary() {
# Milestone 154 (TEXT ROOM AND ONE FONT's canaries): the shop's help line at the small size, the shop's title 1 i-mode px into the frame ->
# tools/imode_menu/check_textroom.py must fail on each.
local c
for c in small frame; do
    printf '%s\n' '40 screenshot build/test/textroom_canary_'"$c"'.png' '50 quit' >"$OUT/textroom_canary_$c.txt"
    FFD_TEXTROOM_CANARY=$c run "textroom_canary_$c" 0 --scene field --map 507 --start-event 2 --gil 500 --no-encounters --party 0,6,1,7 \
        --replay "$OUT/textroom_canary_$c.txt"
    if env -u LD_PRELOAD python3 tools/imode_menu/check_textroom.py "$OUT/textroom_canary_$c.log" >"$OUT/textroom_canary_$c.out" 2>&1; then
        echo "FAIL textroom canary $c passed"; step_failed $LINENO
    else echo "ok   textroom canary $c found: $(env -u LD_PRELOAD grep -c '^FAIL' "$OUT/textroom_canary_$c.out") lines"; fi
done
# Milestone 169 (T60): =t60 -- the party rows at their old places (the maximum right-aligned away from the "/", the labels 1 px before a
# four-digit value) on the formation page with D. Knight / Argy / Matoya (four-digit HP) -> "gap" / "slash" on the screen "menu" must fail.
printf '%s\n' '40 press menu' '74 press down' '80 press down' '86 press down' '92 press down' '120 press confirm' '150 press confirm' '180 quit' \
    >"$OUT/textroom_canary_t60.txt"
FFD_TEXTROOM_CANARY=t60 run textroom_canary_t60 0 --scene field --map 500 --pos 33,40 --no-encounters --party 0,12,13,14 --mute \
    --replay "$OUT/textroom_canary_t60.txt"
if env -u LD_PRELOAD python3 tools/imode_menu/check_textroom.py "$OUT/textroom_canary_t60.log" >"$OUT/textroom_canary_t60.out" 2>&1 ||
   ! grep -qE "^FAIL textroom: menu (gap|slash)" "$OUT/textroom_canary_t60.out"; then
    echo "FAIL textroom canary t60 passed"; step_failed $LINENO
else echo "ok   textroom canary t60 found: $(env -u LD_PRELOAD grep -c '^FAIL' "$OUT/textroom_canary_t60.out") lines"; fi
# Milestone 155: =namebox -- the speaker's name box and the message window at their old size (18 i-mode px, not grown: M155's fieldwin
# fix undone) on tick_scene's first lines -> the screen "fieldwin" (DONE since M155) must fail.
{ printf '%s\n' '30 key up down' '160 key up up' '170 press confirm'; for f in $(seq 200 20 340); do echo "$f press confirm"; done; echo "360 quit"; } \
    >"$OUT/textroom_canary_namebox.txt"
FFD_TEXTROOM_CANARY=namebox FFD_SCRIPT_HELP=1 run textroom_canary_namebox 0 --scene field --mute --map 400 --pos 16,30 --no-encounters \
    --replay "$OUT/textroom_canary_namebox.txt"
if env -u LD_PRELOAD python3 tools/imode_menu/check_textroom.py "$OUT/textroom_canary_namebox.log" >"$OUT/textroom_canary_namebox.out" 2>&1; then
    echo "FAIL textroom canary namebox passed"; step_failed $LINENO
else echo "ok   textroom canary namebox found: $(env -u LD_PRELOAD grep -c '^FAIL' "$OUT/textroom_canary_namebox.out") lines"; fi
# Milestone 173 (T57 (a)): =short -- the bar list's chosen row's yellow copy one i-mode px up in the 640 x 384 view's short bar (onto the help
# line above) -> "touch" on the screen "battle" must fail. (M197, T138: the help pages start at the first when the hand comes, so the hand
# stays on Cure until the second page -- "single/all target(s).", its descenders -- is drawn above it: before, the battle clock showed it by chance.)
printf '%s\n' '442 press down' '450 press confirm' '620 quit' >"$OUT/textroom_canary_short.txt"
mkdir -p "$OUT/textroom_short_save" && printf 'battle_wait = 1\nbattle_speed = 6\n' >"$OUT/textroom_short_save/config.ini"
FFD_TEXTROOM_CANARY=short FFD_SAVE_DIR="$PWD/$OUT/textroom_short_save" run textroom_canary_short 0 --size 640x384 --scene field --battle 5 --party 1 \
    --magic 1,2,3,4,5,6,7,8,9,10,25,26,27,28,29,30 --mute --replay "$OUT/textroom_canary_short.txt"
if env -u LD_PRELOAD python3 tools/imode_menu/check_textroom.py "$OUT/textroom_canary_short.log" >"$OUT/textroom_canary_short.out" 2>&1 ||
   ! grep -q "^FAIL textroom: battle touch" "$OUT/textroom_canary_short.out"; then
    echo "FAIL textroom canary short passed"; step_failed $LINENO
else echo "ok   textroom canary short found: $(env -u LD_PRELOAD grep -c '^FAIL' "$OUT/textroom_canary_short.out") lines"; fi
# Milestone 158 (T39): =vcentre -- the dialogue's lines at their old place (1 i-mode px lower than the centred block: 9 / 6) over the Lux
# checkpoint's talk to its end (full 3-line pages) -> "vcentre" on the screen "fieldwin" must fail.
{ echo "30 key up down"; echo "160 key up up"; for f in $(seq 400 30 2200); do echo "$f press confirm"; done; echo "2300 quit"; } >"$OUT/textroom_canary_vc.txt"
FFD_TEXTROOM_CANARY=vcentre run textroom_canary_vc 0 --scene field --mute --map 400 --pos 16,30 --no-encounters --replay "$OUT/textroom_canary_vc.txt"
if env -u LD_PRELOAD python3 tools/imode_menu/check_textroom.py "$OUT/textroom_canary_vc.log" >"$OUT/textroom_canary_vc.out" 2>&1 ||
   ! grep -q "^FAIL textroom: fieldwin vcentre" "$OUT/textroom_canary_vc.out"; then
    echo "FAIL textroom canary vcentre passed"; step_failed $LINENO
else echo "ok   textroom canary vcentre found: $(env -u LD_PRELOAD grep -c '^FAIL' "$OUT/textroom_canary_vc.out") lines"; fi
# Milestone 179 (T88): =buttons -- the first button of each row 1 i-mode px narrower (the check's own view) on the top page's Change / Back
# -> "buttons" on the screen "menu" must fail; the same run without the canary passes it (block t88 runs every page with a row).
printf '%s\n' '60 press menu' '120 screenshot build/test/t88_top.png' '130 press left' '150 press up' '200 quit' >"$OUT/textroom_canary_buttons.txt"
FFD_TEXTROOM_CANARY=buttons run textroom_canary_buttons 0 --scene field --mute --map 600 --no-encounters --replay "$OUT/textroom_canary_buttons.txt"
if env -u LD_PRELOAD python3 tools/imode_menu/check_textroom.py "$OUT/textroom_canary_buttons.log" >"$OUT/textroom_canary_buttons.out" 2>&1 ||
   ! grep -q "^FAIL textroom: menu buttons" "$OUT/textroom_canary_buttons.out"; then
    echo "FAIL textroom canary buttons passed"; step_failed $LINENO
else echo "ok   textroom canary buttons found: $(env -u LD_PRELOAD grep -c '^FAIL' "$OUT/textroom_canary_buttons.out") lines"; fi
:
}
block menu_off
t_menu_off() {
# Milestone 111: menu_off. Scenario 4's map 2 switches the Save command off (MENU_FLAGS_CONTROL 00 00 04 00): DrawMainMenu greys it
# and MenuSelectFunc refuses it. menu_equip: the Equip page's parts, the list, the comparison (the Iron Sword: ATK 27 -> 34).
printf '%s\n' '200 press menu' '235 press up' '245 press up' '255 press up' '265 press confirm' \
    '320 quit' | late >"$OUT/menu_off.txt"
FFD_MENU_VIEW=1 run menu_off 0 --scene field --chapter 4 --map 2 --no-encounters --replay "$OUT/menu_off.txt"
for want in "[R7.9 Save 808080ff]" "menu: command 9 is off"; do
    grep -qF "$want" "$OUT/menu_off.log" || { echo "FAIL menu_off: missing '$want'"; step_failed $LINENO; }
done
:
}
block menu_equip
t_menu_equip() {
printf '%s\n' '40 press menu' '60 press confirm' '90 press cancel' '110 press down' '115 press down' '120 press confirm' '130 press confirm' \
    '145 screenshot build/test/menu_equip.png' '150 press confirm' '165 press down' '175 screenshot build/test/menu_equip_list.png' \
    '200 quit' | late >"$OUT/menu_equip.txt"
FFD_MENU_PLACE=1 FFD_MENU_VIEW=1 run menu_equip 0 --scene field --no-encounters --item 420:2 --item 21 --item 22 --party 0,6,1,7 --replay "$OUT/menu_equip.txt"
for want in "[R8.0* R-Hand | Short Sword #62]" "[L196 27]" "[R11.5 34 #132 4aff4aff]" "[R0.1* 1 | Iron Sword #62]"; do
    grep -qF "$want" "$OUT/menu_equip.log" || { echo "FAIL menu_equip: missing '$want'"; step_failed $LINENO; }
done
:
}
block menu_pages
t_menu_pages() {
# 5e-menu. Main menu navigation (Prologue party): the hand reaches Back / Change with Left (T100, M183) and comes back with
#     Right, Row works on the top page's members (T98; Left puts Diana in the front
#     row), and the Job / Ability / Magic/Skills pages open on a
#     member (chara_set.dat kits: Aigis Red Magic Lv. 1 + Cover, Diana's
#     Cure / Libra / Poisona).
printf '%s\n' '40 press menu' '70 press left' '80 press left' \
    '100 screenshot build/test/menu_change.png' '110 press right' '120 press right' '135 press down' \
    '150 press confirm' '160 press down' '170 press confirm' '180 screenshot build/test/menu_magic.png' \
    '190 press cancel' '210 press down' '220 press down' '230 press down' '240 press confirm' '255 press down' \
    '265 press left' '280 press cancel' '295 press up' '300 press up' '305 press up' '310 press up' '315 press up' '335 press confirm' \
    '350 press down' '360 press down' '370 press confirm' '390 screenshot build/test/menu_ability.png' '400 press cancel' \
    '420 press up' '430 press confirm' '445 press down' '455 press down' '465 press confirm' '480 quit' | late >"$OUT/menu_pages.txt"
# Spells are party-wide in the scripts (MAGIC_CONTROL flags 3: Cure, Libra,
# Poisona); the Magic/Skills page is MakeList_Mgc (learner roster[+0x30 = own index]).
FFD_MENU_PLACE=1 run menu_pages 0 --scene field --no-encounters --party 0,6,1,7 --row 6:1 --magic 1,2,3 --replay "$OUT/menu_pages.txt"
# Milestone 90: the pages open through UpdateMode -> InitMenuMode (VERIFIED): the counts are CreateMemberMenuCommand +
# MakeList_Mgc's, CreateSelectAbilityList's (+0x302 slots) and CreateJobList's (+0x3c0). One Cancel leaves a page
# (SelectMember: +0x14 = 0, the top menu).
for want in "menu: Magic/Skills page: Diana (1 commands, 3 spells)" "menu: Diana -> front row" \
            "menu: Ability page: Aigis (2 abilities, 4 slots)" "menu: Job page: Aigis (1 jobs)"; do
    grep -qF "$want" "$OUT/menu_pages.log" || { echo "FAIL menu_pages: missing '$want'"; grep "menu:" "$OUT/menu_pages.log"; step_failed $LINENO; }
done
:
}
block menu_lr
t_menu_lr() {
# Milestone 152, T5 (e): LB / RB (L / R) the previous / next member on Job, Ability, Magic/Skills, Equipment and Status (the verified
# MenuClass::SelectMember's keys 0x82 / 0x208, in AbilityFunc / JobFunc / MagicFunc / EquipFunc / StatusFunc); Ability: R, L, L (Diana, Sol,
# Glaive: the ends wrap). The pages' places for block imode_look.
printf '%s\n' '40 press menu' '70 press up' '75 press up' '85 press confirm' '95 press confirm' '110 press r' '130 press cancel' \
    '145 press down' '155 press confirm' '165 press confirm' '180 press r' '190 press l' '200 press l' '220 press cancel' \
    '235 press down' '240 press down' '250 press confirm' '260 press confirm' '275 press r' '295 press cancel' \
    '310 press down' '320 press confirm' '330 press confirm' '345 press r' '365 press cancel' \
    '380 press down' '390 press confirm' '400 press confirm' '415 press r' '435 press cancel' '460 quit' | late >"$OUT/menu_lr.txt"
FFD_MENU_PLACE=1 run menu_lr 0 --scene field --no-encounters --party 0,6,1,7 --row 6:1 --magic 1,2,3 --replay "$OUT/menu_lr.txt"
local got="" l
while read -r l; do got+="${l#menu: page } "; done < <(grep "^menu: page [0-9] member" "$OUT/menu_lr.log")
local want="1 member -> Diana 2 member -> Diana 2 member -> Sol 2 member -> Glaive 4 member -> Diana 5 member -> Diana 6 member -> Diana "
[[ "$got" == "$want" ]] && echo "ok   menu_lr: L / R the member on Job, Ability, Magic/Skills, Equipment, Status" ||
    { echo "FAIL menu_lr: got '$got'"; step_failed $LINENO; }
:
}
block job_list
t_job_list() {
# Milestone 152 (THE T26 STYLE): the Job page's jobs are one list (the verified 4 / 4 / 5 grid read row by row): Down from Jobless is the
# next job, Warrior (the grid's Right; its Down would be job 4), and Confirm shows Warrior's preview (DrawJob's record 0x69).
printf '%s\n' '40 press menu' '70 press up' '75 press up' '85 press confirm' '95 press confirm' '105 press confirm' '115 press down' \
    '125 press confirm' '135 screenshot build/test/job_list.png' '150 quit' | late >"$OUT/job_list.txt"
FFD_MENU_VIEW=1 FFD_MENU_PLACE=1 run job_list 0 --scene field --no-encounters --party 0,6,1,7 --jobs 2,3,4,5 --replay "$OUT/job_list.txt"
grep "menu: view 1.2" "$OUT/job_list.log" | grep -qF "[L105 Warrior]" && echo "ok   job_list: Down = the next job (Warrior)" ||
    { echo "FAIL job_list: Down did not reach Warrior"; grep "menu: view 1.2" "$OUT/job_list.log" | cut -c1-300; step_failed $LINENO; }
# P4 (Milestone 152): "Change jobs" / "Max JLV up" one above the other: Down then Confirm opens "Max JLV up" (+0x24 = 1, the pad's tap on the
# other button: FieldMenu::PadKeys page 1); canary FFD_P4_CANARY=1 (no mapping) -> "Change jobs" opens -> must fail.
printf '%s\n' '40 press menu' '70 press up' '75 press up' '85 press confirm' '95 press confirm' '105 press down' '115 press confirm' '140 quit' \
    | late >"$OUT/job_p4.txt"
local c
for c in "" 1; do
    FFD_P4_CANARY=$c run "job_p4${c:+_canary}" 0 --scene field --no-encounters --party 0,6,1,7 --jobs 2,3,4,5 --replay "$OUT/job_p4.txt"
done
grep -q "^menu: Job page command 1" "$OUT/job_p4.log" && echo "ok   job_list: P4 Down + Confirm opens Max JLV up" ||
    { echo "FAIL job_list: P4: $(grep 'Job page command' "$OUT/job_p4.log")"; step_failed $LINENO; }
grep -q "^menu: Job page command 1" "$OUT/job_p4_canary.log" && { echo "FAIL job_list: the P4 canary passed"; step_failed $LINENO; } ||
    echo "ok   job_list: P4 canary found"
:
}
block t40
t_t40() {
# Milestone 158, T40 (a STATE bug): with no job learned (the prologue: --jobs -1 = GameClass::ForgetJob(1)) Change jobs opens an EMPTY list
# (CreateJobList +0x3c0 = 0); the verified JobFunc picks row 0 on Confirm with no length check -- the original too (emu_menu's directed
# job_empty cases) -- and its touch UI had no row to tap, the pad's Confirm did: the placeholder job 0 "Debugger" was previewed and set.
# The pad never confirms a row that is not in the list (SE 3), the detail window stays empty. Canary FFD_T40_CANARY=1 (the old feed): must set it.
printf '%s\n' '40 press menu' '70 press up' '75 press up' '85 press confirm' '95 press confirm' '110 press confirm' '120 screenshot build/test/t40_empty_jobs.png' \
    '125 press confirm' '140 press confirm' '155 press confirm' '170 press cancel' '185 press cancel' '200 press cancel' '220 quit' | late >"$OUT/t40.txt"
local c
for c in "" 1; do
    FFD_T40_CANARY=$c FFD_TEXT_LOG=1 run "t40${c:+_canary}" 0 --scene field --no-encounters --jobs -1 --replay "$OUT/t40.txt"
done
{ grep -qF "menu: Job page: Sol (0 jobs)" "$OUT/t40.log" && grep -q "^menu: Job list empty: Confirm refused" "$OUT/t40.log" &&
  ! grep -qE "job Jobless -> |^drawn: .*Debugger" "$OUT/t40.log"; } && echo "ok   t40: the empty job list: no pick, no Debugger shown or set" ||
    { echo "FAIL t40: $(grep -E 'Job page|job Jobless|Debugger|refused' "$OUT/t40.log" | head -3)"; step_failed $LINENO; }
{ grep -qF "menu: Sol job Jobless -> Debugger" "$OUT/t40_canary.log" && grep -q "^drawn: .*Debugger" "$OUT/t40_canary.log"; } && echo "ok   t40: canary found" ||
    { echo "FAIL t40: the canary passed"; step_failed $LINENO; }
:
}
block job_change
t_job_change() {
# Milestone 90: job_change. The Job page (MenuClass::JobFunc, VERIFIED) changes Sol (Jobless) to Warrior with jobs 2..5
# learned (--jobs: GameClass::LearnJob): Confirm on Change, Right to Warrior, Confirm (the preview), Confirm (JobFunc
# @ 0x3fcd7c: EquipTakeOffAll, +0x14 = 2 / +0x44 = 2) -> UpdateMode -> InitMenuMode(2): GameClass::ChangeJob and dialog
# 0x2b; Back on the Ability page (the equippable kinds changed) -> InitMenuMode(5): SetEquipStrong (dialog 0x2e); then
# the Ability page again on Sol. Expectations: tools/parity/job_change_expect.py runs the same calls in the original
# under unicorn (InitGameData + ReadStartData on main.obb, LearnJob, EquipTakeOffAll, ChangeJob, SetEquipStrong,
# CreateSelectAbilityList).
printf '%s\n' '40 press menu' '60 press up' '65 press up' '70 press confirm' '80 press confirm' '90 press confirm' '100 press right' \
    '120 press confirm' '140 press confirm' '170 press confirm' '200 press cancel' '220 press confirm' '240 press cancel' \
    '250 press cancel' '280 press right' '290 press confirm' '300 press confirm' '310 press confirm' '320 press down' \
    '330 press confirm' '340 screenshot build/test/job_change.png' '350 press cancel' '360 press cancel' '380 quit' \
    | late >"$OUT/job_change.txt"
FFD_MENU_PLACE=1 FFD_MENU_VIEW=1 run job_change 0 --scene field --no-encounters --party 0,6,1,7 --row 6:1 --jobs 2,3,4,5 --replay "$OUT/job_change.txt"
env -u LD_PRELOAD PYTHONPATH="$PWD/build/pylib:tools/parity" python3 tools/parity/job_change_expect.py \
    orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb 2 2,3,4,5 >"$OUT/job_change_expect.log" 2>&1 ||
    { echo "FAIL job_change_expect"; tail -5 "$OUT/job_change_expect.log"; step_failed $LINENO; }
jc=$(grep -oP "job_change: job 2 \(ChangeJob 1, take-off busy 0\) \K.*" "$OUT/job_change_expect.log")
jo=$(grep -oP "job_change: optimum 1 equipment \K\[[0-9, -]*\]" "$OUT/job_change_expect.log")
ja=$(grep -oP "job_change: ability page \K[0-9]+ abilities, [0-9]+ slots" "$OUT/job_change_expect.log")
[[ -n "$jc" && "$jo" == "[20, 0, 0, 0, 0]" && -n "$ja" ]] || { echo "FAIL job_change_expect: '$jc' '$jo' '$ja'"; step_failed $LINENO; }
for want in "menu: Job page: Sol (5 jobs)" "menu: Sol job Jobless -> Warrior ($jc)" "menu: dialog 43:" "menu: dialog 46:" \
            "menu: Sol equips Short Sword in R.Hand" "menu: Ability page: Sol ($ja)"; do
    grep -qF "$want" "$OUT/job_change.log" || { echo "FAIL job_change: missing '$want'"; grep "menu:" "$OUT/job_change.log"; step_failed $LINENO; }
done
# (the optimum puts back only the Short Sword (item 20): the body armour 315 stays in the bag)
# (Milestone 112: the log names the two pieces EquipTakeOffAll takes off too.)
[[ $(grep "menu: Sol equips" "$OUT/job_change.log" | grep -vc "equips nothing") -eq 1 ]] || { echo "FAIL job_change: optimum"; step_failed $LINENO; }
:
}
block battle_item
t_battle_item() {
{ for f in $(seq 616 60 1416); do echo "$f press down"; echo "$((f+10)) press confirm"; echo "$((f+20)) press confirm"
  echo "$((f+30)) press confirm"; done; echo "1466 quit"; } >"$OUT/battle_item.txt"
mkdir -p "$OUT/item_save" && printf 'battle_speed = 6\n' >"$OUT/item_save/config.ini"
FFD_BTL_TRACE="$OUT/battle_item.btl" FFD_SAVE_DIR="$PWD/$OUT/item_save" run battle_item 0 --scene field --battle 1 --item 420:3 --replay "$OUT/battle_item.txt"
for want in "battle: party Sol LV 3 HP 71/71 atk 12 def 3" "battle: top: Potion" "battle: data: form.bin, boot_data.dat 645 monsters, 99 levels"; do
    grep -qF "$want" "$OUT/battle_item.log" || { echo "FAIL battle_item: missing '$want'"; step_failed $LINENO; }
done
# (Milestone 57: the live item page; the Potion's heal lands on Sol.)
grep -qE "^battle: Sol -> Sol: [0-9]+ healed" "$OUT/battle_item.log" || { echo "FAIL battle_item: no Potion heal"; step_failed $LINENO; }
:
}

#      then back to the 1280x720 window, which the final screenshot proves.
printf '20 escape\n40 escape\n50 escape\n60 quit\n' >"$OUT/esc.txt"
block escape
t_escape() {
run escape 0 --fullscreen --scene field --no-encounters --replay "$OUT/esc.txt" --screenshot "$OUT/escape.png"
grep -qF "window: borderless fullscreen" "$OUT/escape.log" &&
    grep -qF "window: Esc -> windowed 1280x720" "$OUT/escape.log" &&
    grep -qF "window: Esc -> borderless fullscreen" "$OUT/escape.log" ||
    { echo "FAIL escape toggle"; grep window: "$OUT/escape.log"; step_failed $LINENO; }
:
}
block game_checks game
t_game_checks() {

# Holding Down for 60 frames (30 ticks): 1 press + repeats at hold ticks
# 10, 13, ..., 28 (PadInput::kRepeatDelay / kRepeatInterval) = 8 moves; then 2 Ups.
moves=$(grep -c "title: cursor" "$OUT/game.log" || true)
[[ $moves -eq 10 ]] || { echo "FAIL auto-repeat: $moves cursor moves (want 8 down + 2 up)"; step_failed $LINENO; }
# Mixed audio must be non-silent (null device pulls PCM through the mixer).
peak=$(sed -n 's/^audio: bgm [0-9]*, [0-9]* voices started, [0-9]* frames mixed, peak \([0-9]*\)$/\1/p' "$OUT/game.log")
[[ -n "$peak" && $peak -gt 1000 ]] || { echo "FAIL audio peak '$peak' (decoded audio is silent)"; step_failed $LINENO; }
:
}

# Boot skip: Confirm during the SQUARE ENIX hold (state 7) ends the boot.
printf '70 press confirm\n110 quit\n' >"$OUT/skip.txt"
block skip
t_skip() {
run skip 0 --replay "$OUT/skip.txt"
grep -q "scene: Boot -> Title at tick 4[7-9]" "$OUT/skip.log" || { echo "FAIL boot skip"; grep scene: "$OUT/skip.log"; step_failed $LINENO; }
:
}

# 5b. Dynamic widescreen: the view matches every aspect ratio with no bars.
#     16:9, 16:10 (taller than 5:3: width stays 640), 21:9 ultrawide, and the
#     whole-number --pixel-perfect scale.
printf '320 press start\n420 screenshot build/test/title_1610.png\n430 quit\n' >"$OUT/t1610.txt"
block title_1610
t_title_1610() {
run title_1610 0 --size 1280x800 --replay "$OUT/t1610.txt"
grep -qF "view: 1280x800 window -> 640x400 virtual, scale 2.000, safe area at (0,8)" "$OUT/title_1610.log" ||
    { echo "FAIL 16:10 view"; grep view: "$OUT/title_1610.log"; step_failed $LINENO; }
:
}
block title_219
t_title_219() {
printf '320 press start\n420 screenshot build/test/title_219.png\n430 quit\n' >"$OUT/t219.txt"
run title_219 0 --size 2520x1080 --replay "$OUT/t219.txt"
grep -qF "view: 2520x1080 window -> 896x384 virtual, scale 2.812, safe area at (128,0)" "$OUT/title_219.log" ||
    { echo "FAIL 21:9 view"; grep view: "$OUT/title_219.log"; step_failed $LINENO; }
:
}
block field_sizes
t_field_sizes() {
run field_1610 0 --scene field --size 1280x800 --auto-quit 20 --screenshot build/test/field_1610.png
run field_219 0 --scene field --size 2520x1080 --auto-quit 20 --screenshot build/test/field_219.png
run field_pp 0 --scene field --size 1366x768 --pixel-perfect --auto-quit 20 --screenshot build/test/field_pp.png
grep -qF "view: 1366x768 window -> 683x384 virtual, scale 2.000" "$OUT/field_pp.log" ||
    { echo "FAIL pixel-perfect view"; grep view: "$OUT/field_pp.log"; step_failed $LINENO; }
:
}
block field_imode
t_field_imode() {

# 5c. i-mode pixel-art overrides (assets/imode/, --imode-art): chips and hero
#     come from the extracted i-mode sheets and are drawn at 2x.
if [[ -d assets/imode/chapter1_v1.0.0 ]]; then
    run field_imode 0 --scene field --auto-quit 20 --screenshot build/test/field_imode.png
    world_chips="chip image 0 = assets/imode/chapter1_v1.0.0/sp/tilesets/z12_0.png (512x512, 32 px chips, i-mode override, GL_NEAREST, 13/256 chips from mc0_0.dat)"
    [[ -f assets/imode_chips/mc0_0.txt ]] &&
        world_chips="chip image 0 = assets/imode_chips/mc0_0.png (512x512, 32 px chips, i-mode override, GL_NEAREST, 11/256 chips from mc0_0.dat, 244 from the i-mode extract, 1 rejected)"
    for want in "$world_chips" \
                "field: chara sheet fldchr13_0.dat = assets/imode/chapter1_v1.0.0/sp/field_sprites/z11_013.png (80x144, i-mode override, GL_NEAREST)"; do
        grep -qF "$want" "$OUT/field_imode.log" || { echo "FAIL imode override: missing '$want'"; step_failed $LINENO; }
    done
else
    echo "skip field_imode (assets/imode/ not extracted)"
fi
:
}
block harbour
t_harbour() {

# 5d''. Harbour (map 1100): every chara and prop in i-mode art -- Sarah's
#       full sheet from a later build (chapter 1 has only a 3-row strip),
#       the harp by its opaque box, the pots / crates as i-mode chips.
if [[ -d assets/imode/chapter3_v1.3.0 ]]; then
    run harbour 0 --scene field --map 1100 --auto-quit 120 --screenshot build/test/harbour.png
    for want in "field: chara sheet fldchr24_0.dat = assets/imode/chapter3_v1.3.0/sp/field_sprites/z11_024.png (80x144, i-mode override" \
                "field: chara sheet fldchr108_0.dat = assets/imode/chapter1_v1.0.0/sp/field_sprites/z11_108.png (13x9, i-mode override"; do
        grep -qF "$want" "$OUT/harbour.log" || { echo "FAIL harbour: missing '$want'"; step_failed $LINENO; }
    done
    ! grep "chara sheet" "$OUT/harbour.log" | grep -vq "i-mode override" ||
        { echo "FAIL harbour: Android chara art"; grep "chara sheet" "$OUT/harbour.log"; step_failed $LINENO; }
fi
:
}
block audio_verify
t_audio_verify() {

# 5e. Music never just stops: every looping BGM keeps playing through its
#     loop point (decoded around the wrap; stb_vorbis seek fallback).
run audio_verify 0 --mute --verify-audio
grep -qE "^audio verify: [0-9]+ BGM checked, [0-9]+ looping, 0 failures" "$OUT/audio_verify.log" ||
    { echo "FAIL audio loops"; grep "audio verify" "$OUT/audio_verify.log" | tail -5; step_failed $LINENO; }
:
}
block bad_args
t_bad_args() {

# 6. Error paths must fail cleanly (no sanitizer reports).
run bad_scene 2 --scene nosuch
printf '10 key nosuchkey down\n' >"$OUT/bad_replay.txt"
run bad_replay 2 --replay "$OUT/bad_replay.txt"
run bad_data 3 --data /nonexistent --auto-quit 1
run bad_args 2 --auto-quit 0
:
}

# 7. Images, have the window size, and are not blank.
# 5-tick (Milestone 105, "Seam safety"). The field tick trace: eight live runs (the whole Prologue opening up to the name screen among them) write FFD_FIELD_TRACE (the key words, the mode
#      words, every chara record, the event stacks, the flag / variable region, the random state and the per-tick call
#      counts); suite_fieldtick runs the original's FieldClass::SceneMain on the same inputs. tick_canary steps the charas
#      twice a tick from tick 60 (the M99 kind of bug) and must be rejected there.
printf '40 press right 600\n700 press down 300\n1100 press left 300\n1500 quit\n' >"$OUT/tick_walk.txt"
{ echo "30 key up down"; echo "160 key up up"; echo "170 press confirm"
  for f in $(seq 200 20 1300); do echo "$f press confirm"; done; echo "1320 quit"; } >"$OUT/tick_scene.txt"
# (Milestone 130, T15: FFD_SCRIPT_HELP=1 keeps the script's "How to play" page, so the trace tests the original's)
tick_run() { FFD_SCRIPT_HELP=1 FFD_FIELD_TRACE="$OUT/$1.ft" run "$1" 0 --scene field --mute "${@:2}"; }
# T105 (Milestone 185): the shop's help box holds a description that needs more lines than it has on its last line, clipped and
# scrolled (it was cut after the box's third line, silently). FFD_T105_SHOP_LONG=1 gives the description five times (no shop's text needs it
# today); the shop's list stepped with Down: "shop help scrolls", no "cut", TEXT ROOM 0 violations. Canary FFD_T105_CANARY=shopcut.
block t105shop
t_t105shop() {
printf '%s\n' '80 press down' '110 press down' '140 press down' '400 quit' >"$OUT/t105shop.txt"
FFD_T105_SHOP_LONG=1 run t105shop 0 --scene field --mute --no-encounters --map 507 --start-event 2 --gil 500 --replay "$OUT/t105shop.txt"
if grep -q "^menu: shop help scrolls" "$OUT/t105shop.log" && ! grep -q "^menu: shop help cut" "$OUT/t105shop.log" &&
    grep -qE "^textroom: [1-9][0-9]* texts in windows, 0 violations" "$OUT/t105shop.log"; then
    echo "ok   t105shop: the long description scrolls on the box's last line ($(grep -c '^menu: shop help scrolls' "$OUT/t105shop.log") frames)"
else echo "FAIL t105shop: the shop's long description"; grep -E "^(menu: shop help|textroom: [0-9])" "$OUT/t105shop.log" | head -3; step_failed $LINENO; fi
FFD_T105_CANARY=shopcut FFD_T105_SHOP_LONG=1 run t105shop_canary 0 --scene field --mute --no-encounters --map 507 --start-event 2 --gil 500 \
    --replay "$OUT/t105shop.txt"
if grep -q "^menu: shop help cut" "$OUT/t105shop_canary.log" && ! grep -q "^menu: shop help scrolls" "$OUT/t105shop_canary.log"; then
    echo "ok   t105shop canary (the old cut) found"
else echo "FAIL t105shop canary (shopcut) not found"; step_failed $LINENO; fi
:
}
# T102 (a) (Milestone 185): the field's sound orders against the original. The field trace's U lines (every SoundCtrlClass order of a
# tick: ReserveBGM / SE / SE2 / JINGLE, Stop, BGMFadeSet / Init) are compared by emu_fieldtick with the original's calls in the same
# SceneMain (suite_fieldtick: every tick_* / shake_* run, 0 differences). Canaries FFD_T102_CANARY=drop (the run's first order left out)
# and =double (written twice) on the inn's rest (the jingle, the BGM back) must fail with a SOUND line.
block t102a
t_t102a() {
local c
for c in drop double; do
    printf '%s\n' '60 press confirm' '600 quit' >"$OUT/t102a_$c.txt"
    FFD_T102_CANARY=$c FFD_FIELD_TRACE="$OUT/t102a_$c.ft" run "t102a_$c" 0 --scene field --map 505 --start-event 9 --no-encounters --mute \
        --replay "$OUT/t102a_$c.txt"
    if env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_fieldtick.py orig/android/lib/arm64-v8a/libjniproxy.so \
        orig/android/assets/main.obb "$OUT/t102a_$c.ft" --canary >"$OUT/emu_t102a_$c.log" 2>&1 && grep -q "SOUND" "$OUT/emu_t102a_$c.log"; then
        echo "ok   t102a canary $c: $(grep -m1 SOUND "$OUT/emu_t102a_$c.log" | cut -c1-120)"
    else echo "FAIL t102a canary $c (a sound order $c) not caught"; tail -3 "$OUT/emu_t102a_$c.log"; step_failed $LINENO; fi
done
:
}
block tick_town
t_tick_town() {
tick_run tick_town --map 600 --no-encounters --replay "$OUT/tick_walk.txt"
:
}
block tick_world
t_tick_world() {
tick_run tick_world --no-encounters --replay "$OUT/field.txt"
:
}
block tick_scene
t_tick_scene() {
tick_run tick_scene --map 400 --pos 16,30 --no-encounters --replay "$OUT/tick_scene.txt"
:
}
block tick_stairs
t_tick_stairs() {
tick_run tick_stairs --map 600 --flag 1:151=1 --start-event 7 --no-encounters --replay "$OUT/stairs.txt"
:
}
block tick_inn
t_tick_inn() {
tick_run tick_inn --map 505 --start-event 9 --no-encounters --replay "$OUT/yes.txt"
:
}
block tick_encount
t_tick_encount() {
tick_run tick_encount --replay "$OUT/encount_long.txt"  # (Milestone 107: the battle, its reload and 900 ticks after it)
:
}
{ for f in $(seq 20 20 7000); do echo "$f press confirm"; done; echo "7100 quit"; } >"$OUT/tick_confirm.txt"
block tick_opening
t_tick_opening() {
FFD_AUDIO_TRACE="$OUT/opening.aud" tick_run tick_opening --map 0 --no-encounters --replay "$OUT/tick_confirm.txt"
env -u LD_PRELOAD python3 tools/parity/check_audio_trace.py "$OUT/opening.aud" || { echo "FAIL audio trace: opening"; step_failed $LINENO; }
:
}
block audio_canary
t_audio_canary() {
FFD_AUDIO_CANARY=1 FFD_AUDIO_TRACE="$OUT/audio_canary.aud" run audio_canary 0 --scene field --mute --map 0 --no-encounters --replay "$OUT/tick_confirm.txt"
if env -u LD_PRELOAD python3 tools/parity/check_audio_trace.py "$OUT/audio_canary.aud" >"$OUT/audio_canary_check.log"; then
    echo "FAIL audio canary (the mixer ignores stop) not caught"; step_failed $LINENO
else
    echo "ok   audio canary caught: $(env -u LD_PRELOAD tail -1 "$OUT/audio_canary_check.log")"
fi
:
}
block tick_harbour
t_tick_harbour() {
tick_run tick_harbour --map 1100 --no-encounters --replay "$OUT/tick_confirm.txt"
:
}
block tick_fog
t_tick_fog() {
# P5 (Milestone 125): FOG_CONTROL's colour stays the map's: the sunset (11:1) and the night (3:1), the word compared at every tick by suite_fieldtick,
# the drawn haze by block sky; canary: the host before, which gave every map the default colour.
printf '200 press right 200\n500 quit\n' >"$OUT/tick_fog.txt"
tick_run tick_fog_sunset --chapter 11 --map 1 --no-encounters --replay "$OUT/tick_fog.txt"
tick_run tick_fog_night --chapter 3 --map 1 --no-encounters --replay "$OUT/tick_fog.txt"
FFD_FOG_CANARY=1 tick_run tick_fog_canary --chapter 11 --map 1 --no-encounters --replay "$OUT/tick_fog.txt"
:
}
block tick_menu
t_tick_menu() {
# Milestone 109: a menu visit (Status) with a walk after it; the world map button and its page (scenario 11, whose 88 places
# have names); the script's HELP. The menu pause around them is compared with the original's.
printf '%s\n' '50 press menu' '80 press down' '85 press down' '90 press down' '100 press confirm' '110 press confirm' \
    '130 screenshot build/test/status.png' '140 press cancel' '160 press cancel' '190 press right 40' '300 quit' | late >"$OUT/tick_menu.txt"
tick_run tick_menu --no-encounters --replay "$OUT/tick_menu.txt"
:
}
block tick_wmap
t_tick_wmap() {
printf '%s\n' '70 press select' '110 press down' '125 press down' '140 screenshot build/test/world_map.png' '150 press confirm' \
    '200 press select' '215 press down' '230 screenshot build/test/world_map_zoom.png' '250 press cancel' '300 press right 40' '400 quit' >"$OUT/tick_wmap.txt"
tick_run tick_wmap --chapter 11 --map 1 --flag 0:50=1 --item 418 --no-encounters --replay "$OUT/tick_wmap.txt"
for want in "field: script button 1 pressed" "menu: world map page (88 places" "menu: world map place 1: Lux" "menu: close"; do
    grep -qF "$want" "$OUT/tick_wmap.log" || { echo "FAIL tick_wmap: missing '$want'"; step_failed $LINENO; }
done
:
}
# Milestone 162 (T53): the airship's two script buttons. Scenario 11: out of Mysidia (map 400) onto the world map with the airship's
# record set (vehicle 2: variables 1:8 present, 1:9 / 1:10 its cell, read by common event 261 at the map's load) right where the
# party comes out: both buttons (World Map id 1, Embark id 0) shown -> A boards and takes off (bgm 29), the flight over land and
# sea in four directions with encounters on (none while flying, as the original), Select = the World Map page while flying, A over
# the desert = the landing the script refuses, A over the plain = landed (bgm 23), Select on foot; then a Quick Save while flying
# and its Resume (flying again, A lands). Every run's ticks against the original (emu_fieldtick); canaries: only the first
# button (the old way) and A never pressing Embark.
T53_ARGS="--chapter 11 --map 400 --pos 27,44 --flag 0:50=1 --item 418 --var 1:8=1 --var 1:9=222 --var 1:10=66"
printf '%s\n' '40 press down 20' '200 screenshot build/test/t53_both_buttons.png' '220 press confirm' '400 press right 60' \
    '470 press up 60' '540 press left 100' '660 press down 40' '720 screenshot build/test/t53_flying.png' '740 press select' \
    '800 screenshot build/test/t53_world_map_flying.png' '830 press cancel' '900 screenshot build/test/t53_back_flying.png' \
    '920 press left 60' '1000 press confirm' '1040 screenshot build/test/t53_refused.png' '1140 press right 100' '1260 press down 18' \
    '1300 press confirm' '1500 screenshot build/test/t53_landed.png' '1520 press select' '1600 press cancel' '1660 press down 20' \
    '1720 quit' >"$OUT/t53_fly.txt"
printf '%s\n' '40 press down 20' '220 press confirm' '400 press right 30' '500 press menu' '575 press up' '590 press up' \
    '605 press up' '620 press up' '640 press confirm' '680 press confirm' '720 press confirm' '800 quit' >"$OUT/t53_quick.txt"
printf '%s\n' '340 press start' '400 press confirm' '460 press up' '470 press confirm' '500 press confirm' \
    '600 screenshot build/test/t53_resumed_flying.png' '660 press left 40' '760 press confirm' '960 quit' >"$OUT/t53_resume.txt"
printf '%s\n' '40 press down 20' '220 press confirm' '300 press select' '420 quit' >"$OUT/t53_canary.txt"
block t53
t_t53() {
local t c want maps
tick_run tick_t53_fly $T53_ARGS --replay "$OUT/t53_fly.txt"
t="$OUT/tick_t53_fly.log"
[[ $(grep -c "^field: script button 0 pressed (A)" "$t") == 3 && $(grep -c "^field: script button 1 pressed (Select)" "$t") == 2 &&
   $(grep -c "^menu: world map page" "$t") == 2 ]] || { echo "FAIL t53: the presses (A 3, Select 2, world map 2)"; grep "pressed" "$t" | head; step_failed $LINENO; }
for want in "audio: bgm 29 (" "field: hero at (205,63)" "field: hero at (222,67)" "field: script buttons hidden"; do
    grep -qF "$want" "$t" || { echo "FAIL t53: missing '$want'"; step_failed $LINENO; }
done
if grep -q "^battle: start" "$t"; then echo "FAIL t53: a battle while flying"; step_failed $LINENO; fi
# T58 (Milestone 163): on the airship and while flying no script button is drawn (Embark / Disembark shown in the verified state = hidden);
# the presses above still work. TEXT ROOM of any box drawn elsewhere: inside the 640 px screen, 2 i-mode px apart.
# T68 (Milestone 175): no script button drawn anywhere (on foot on the world map too): any "buttons drawn" line fails.
t58_check() {
    env -u LD_PRELOAD awk '/^field: buttons drawn:/ { bad = bad "\n" $0 } END { if (bad != "") { print "drawn:" bad; exit 1 } }' "$1"
}
t58_check "$t" || { echo "FAIL t53 / T58 / T68: a script button drawn"; step_failed $LINENO; }
# ... and in flight (the take-off's bgm 29 to the landing's bgm 23) nothing at all, also while the script takes Disembark away
env -u LD_PRELOAD awk '/^audio: bgm 29 \(/ { f = 1 } /^audio: bgm 23 \(/ { f = 0 } f && /^field: buttons drawn:/ { print; bad = 1 } END { exit bad }' "$t" ||
    { echo "FAIL t53 / T58: a script button drawn while flying"; step_failed $LINENO; }
# (f) Quick Save while flying (the world map's Save is off here, as the original's), Resume, A lands
rm -rf "$OUT/t53_save"
FFD_SAVE_DIR="$PWD/$OUT/t53_save" tick_run tick_t53_quick $T53_ARGS --no-encounters --replay "$OUT/t53_quick.txt"
grep -qF "field: quick save -> title" "$OUT/tick_t53_quick.log" || { echo "FAIL t53: quick save while flying"; step_failed $LINENO; }
FFD_SAVE_DIR="$PWD/$OUT/t53_save" FFD_FIELD_TRACE="$OUT/tick_t53_resume.ft" run tick_t53_resume 0 --mute --no-encounters --replay "$OUT/t53_resume.txt"
grep -qF "field: loaded quick save: map 1 (227,66) layer 1" "$OUT/tick_t53_resume.log" &&
    grep -qF "field: script button 0 pressed (A)" "$OUT/tick_t53_resume.log" || { echo "FAIL t53: resumed flying, A lands"; step_failed $LINENO; }
for t in "tick_t53_fly 784 2" "tick_t53_quick 259 2" "tick_t53_resume 211 1"; do
    read -r t want maps <<<"$t"
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_fieldtick.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/$t.ft" >"$OUT/emu_$t.log" 2>&1 ||
        { echo "FAIL emu_fieldtick $t"; head -6 "$OUT/emu_$t.log" | cut -c1-400; step_failed $LINENO; }
    grep -qE "^emu_fieldtick: $want ticks, $maps map loads, 0 state mismatches, 0 count mismatches, 0 record mismatches$" "$OUT/emu_$t.log" ||
        { echo "FAIL emu_fieldtick $t: want $want ticks, $maps map loads"; step_failed $LINENO; }
    echo "$t: $(env -u LD_PRELOAD tail -1 "$OUT/emu_$t.log")"
done
# T58's canary: the buttons drawn as in M162 -> t58_check must fail
FFD_T58_CANARY=drawn run t53_canary_t58 0 --scene field --mute $T53_ARGS --no-encounters --replay "$OUT/t53_canary.txt"
if t58_check "$OUT/t53_canary_t58.log" >/dev/null; then echo "FAIL t53 canary t58 (buttons drawn) not caught"; step_failed $LINENO
else echo "ok   t53 canary t58 (buttons drawn on the airship) caught"; fi
# canaries: the old first-button-only way (Select presses World Map only) and A never pressing Embark: no take-off
for c in first noa; do
    FFD_T53_CANARY=$c run t53_canary_$c 0 --scene field --mute $T53_ARGS --no-encounters --replay "$OUT/t53_canary.txt"
    if grep -qF "audio: bgm 29 (" "$OUT/t53_canary_$c.log"; then
        echo "FAIL t53 canary $c not caught"; step_failed $LINENO
    else
        echo "ok   t53 canary $c caught"
    fi
done
:
}
# Milestone 179 (T87): on a vehicle the keys go by WHERE the player stands (settings.vehicle_keys; FFD_VEHICLE_KEYS=1 turns it on under
# FFD_ORIGINAL so the traces compare with the original): A = the Embark button (set off) whatever is in front, B (standing on it: the
# button reads Embark) = the original's confirm press -> the airship's map event 11 takes the party inside (map 500); on the chocobos B
# does nothing (no script polls it), in flight B adds nothing. The airship at (222,66) as block t53; the player on it facing each way
# (off it and back); a chocobo in front = the user's case (T53's front rule: A entered the cabin). Every vehicle of scenario 11's records:
# 1 chocobo, 2 airship, 3 black chocobo. Canaries: FFD_T87_CANARY=front (T53's rule) -> the chocobo case enters; =noinside -> B does nothing.
T87_ARGS="--chapter 11 --map 400 --pos 27,44 --flag 0:50=1 --item 418 --no-encounters"
T87_SHIP="--var 1:8=1 --var 1:9=222 --var 1:10=66"
t87_replay() {  # facing key -> the replay on stdout
    local pre=()
    case $1 in left) pre=('200 press right 2' '230 press left 2');; right) pre=('200 press left 2' '230 press right 2');;
               up) pre=('200 press down 2' '230 press up 2');; esac
    printf '%s\n' '40 press down 20' "${pre[@]}" "300 press $2" '460 quit'
}
for f in down left right up; do for k in confirm cancel; do t87_replay $f $k >"$OUT/t87_${f}_$k.txt"; done; done
printf '%s\n' '40 press down 20' '220 press confirm' '400 press right 30' '480 press cancel' '540 quit' >"$OUT/t87_fly.txt"
t87_go() {  # name replay canary args...
    local n=$1 r=$2 c=$3; shift 3
    FFD_T87_CANARY=$c FFD_VEHICLE_KEYS=1 FFD_SCRIPT_HELP=1 FFD_FIELD_TRACE="$OUT/$n.ft" run "$n" 0 --scene field --mute $T87_ARGS "$@" --replay "$OUT/$r.txt"
}
t87_want() {  # name A B bgm29 map500
    local t="$OUT/$1.log" got
    got="$(env -u LD_PRELOAD awk '/^field: script button 0 pressed \(A\)/ { a++ } /^field: vehicle key B/ { b++ } /^audio: bgm 29 \(/ { f++ }
        /^field: SetMapChange map 500 / { i++ } END { print a + 0, b + 0, f + 0, i + 0 }' "$t")"
    [[ "$got" == "$2 $3 $4 $5" ]] || { echo "FAIL $1: A / B / take-off / inside = $got, want $2 $3 $4 $5"; step_failed $LINENO; return 1; }
    echo "ok   $1: A / B / take-off / inside = $got"
}
t87_emu() {  # name: the run's ticks against the original
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_fieldtick.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/$1.ft" >"$OUT/emu_$1.log" 2>&1 ||
        { echo "FAIL emu_fieldtick $1"; head -6 "$OUT/emu_$1.log" | cut -c1-400; step_failed $LINENO; }
    grep -qE "^emu_fieldtick: [0-9]+ ticks, [0-9]+ map loads, 0 state mismatches, 0 count mismatches, 0 record mismatches$" "$OUT/emu_$1.log" ||
        { echo "FAIL emu_fieldtick $1: mismatches"; grep MISMATCH "$OUT/emu_$1.log" | head -3 | cut -c1-300; step_failed $LINENO; }
    echo "$1: $(env -u LD_PRELOAD tail -1 "$OUT/emu_$1.log")"
}
block t87_a
t_t87_a() {
local f
for f in down left right up; do t87_go t87_a_$f t87_${f}_confirm "" $T87_SHIP; t87_want t87_a_$f 1 0 1 0; done
t87_emu t87_a_left
:
}
block t87_b
t_t87_b() {
local f
for f in down left right up; do t87_go t87_b_$f t87_${f}_cancel "" $T87_SHIP; t87_want t87_b_$f 0 1 0 1; done
t87_emu t87_b_up
# canary: B does nothing -> no inside
t87_go t87_b_canary t87_up_cancel noinside $T87_SHIP
if grep -q '^field: SetMapChange map 500 ' "$OUT/t87_b_canary.log"; then echo "FAIL t87 canary noinside not caught"; step_failed $LINENO
else echo "ok   t87 canary noinside caught"; fi
:
}
block t87_v
t_t87_v() {
# the user's case: a chocobo in front of the landed airship -> A takes off (T53's front rule entered the cabin: the canary)
t87_go t87_front t87_down_confirm "" $T87_SHIP --var 1:5=1 --var 1:6=222 --var 1:7=67
t87_want t87_front 1 0 1 0
t87_emu t87_front
t87_go t87_front_canary t87_down_confirm front $T87_SHIP --var 1:5=1 --var 1:6=222 --var 1:7=67
if grep -q '^field: SetMapChange map 500 ' "$OUT/t87_front_canary.log"; then echo "ok   t87 canary front caught (A entered the cabin)"
else echo "FAIL t87 canary front not caught"; step_failed $LINENO; fi
# in flight B adds nothing (the button reads Disembark); A landed nothing here (one A: the take-off)
t87_go t87_fly t87_fly "" $T87_SHIP
t87_want t87_fly 1 0 1 0
# the chocobo (record 1) and the black chocobo (record 3): A sets off (the ride's bgm 30), B = the confirm, nothing happens
local k a
for k in 1 3; do
    a=$((3 * k + 2))
    t87_go t87_c${k}_a t87_down_confirm "" --var 1:$a=1 --var 1:$((a + 1))=222 --var 1:$((a + 2))=66
    t87_go t87_c${k}_b t87_down_cancel "" --var 1:$a=1 --var 1:$((a + 1))=222 --var 1:$((a + 2))=66
    t87_want t87_c${k}_a 1 0 0 0; t87_want t87_c${k}_b 0 1 0 0
    grep -q '^audio: bgm 30 (' "$OUT/t87_c${k}_a.log" || { echo "FAIL t87_c${k}_a: no ride (bgm 30)"; step_failed $LINENO; }
    [[ $(env -u LD_PRELOAD awk '/^field: SetMapChange/ { n++ } END { print n + 0 }' "$OUT/t87_c${k}_b.log") == 1 ]] || { echo "FAIL t87_c${k}_b: B changed the map"; step_failed $LINENO; }
done
t87_emu t87_c1_b
:
}
# T126 (Milestone 192, the user's rule 2026-12-19): THE WALKER = THE ORIGINAL'S CONTROL MEMBER (the first in the lineup); T5 (d)'s LB / RB
# lead look is removed (blocks t84 / t69 and pad case f_lead retired with it). t126_five: the top page's Row, Sol <-> Aigis -> the player
# wears Aigis' fldchr14 (13 + member); t126_eight: the two-column page, Sol <-> Glaive (bench place 7) -> fldchr20; t126_deck: the airship
# deck's PARTY_EDIT (event 31), Sol <-> Glaive -> fldchr20. LB / RB pressed after each: nothing changes (no "field: lead" line, the look
# stays). The FFD_SPRITE_LOG "S" lines of the player record: Sol's own look first, the new lead's at the end; emu_fieldtick 0 mismatches.
# Canary FFD_T126_CANARY=lead (an old-style lead look: slot 1's member drawn on the player) -> fails.
printf '%s\n' '40 press menu' '74 press down' '86 press down' '98 press down' '110 press down' '122 press confirm' '150 press confirm' \
    '162 press down' '186 press confirm' '230 press cancel' '270 press cancel' '320 press r' '340 press l' '360 press r' '480 quit' >"$OUT/t126_five.txt"
printf '%s\n' '40 press menu' '74 press down' '86 press down' '98 press down' '110 press down' '122 press confirm' '150 press confirm' \
    '162 press right' '174 press down' '186 press down' '198 press confirm' '230 press cancel' '270 press cancel' '320 press r' '340 press l' \
    '360 press r' '480 quit' >"$OUT/t126_eight.txt"
printf '%s\n' '60 press confirm' '130 press confirm' '240 press confirm' '260 press right' '272 press down' '284 press down' '296 press confirm' \
    '340 press cancel' '400 press cancel' '440 press r' '460 press l' '480 press r' '560 quit' >"$OUT/t126_deck.txt"
block t126
t_t126() {
local k a c
t126_look() {  # t126_look <spr> <want fldchr> -> the player's first frames Sol's, its last 60 the wanted look
    env -u LD_PRELOAD awk -v w="fldchr$2" '$1 == "S" && $3 == 0 { split($4, p, "_"); n++; s[n] = p[1] }
        END { f = 0; for (i = 1; i <= 20 && i <= n; i++) if (s[i] != "fldchr13") f++
              l = 0; for (i = n - 59; i <= n; i++) if (i < 1 || s[i] != w) l++
              printf "t126: %d player frames, first 20 not Sol %d, last 60 not %s %d\n", n, f, w, l; exit !(n >= 100 && f == 0 && l == 0) }' "$1"; }
for k in five:14:"--party 0,1,2,3,4" eight:20:"--party 0,1,2,3,4,5,6,7" deck:20:"--chapter 11 --map 500 --start-event 31 --flag 1:55=1 --party 0,1,2,3,4,5,6,7"; do
    a=${k#*:}; c=${a%%:*}; a=${a#*:}; k=${k%%:*}
    for t in "" lead; do
        # (five / eight with the port's features on (FFD_ORIGINAL empty): LB / RB still do nothing; the deck as the original's (party8_deck_b's
        #  keys: the hand on place 0, no talk-while-walking), its field ticks compared)
        # shellcheck disable=SC2086
        FFD_T126_CANARY=$t FFD_SPRITE_LOG="$OUT/t126_$k$t.spr" FFD_FIELD_TRACE="$OUT/t126_$k$t.ft" FFD_ORIGINAL=$([[ $k == deck ]] && echo 1) \
            run "t126_$k${t:+_canary}" 0 --scene field --no-encounters --mute --size 640x384 $a --replay "$OUT/t126_$k.txt"
    done
    grep -q '^field: lead' "$OUT/t126_$k.log" && { echo "FAIL t126 $k: a lead line (LB / RB did something)"; step_failed $LINENO; }
    grep -qE '^menu: change (Sol <-> \S+|\S+ <-> Sol)$' "$OUT/t126_$k.log" || { echo "FAIL t126 $k: no swap with Sol"; step_failed $LINENO; }
    t126_look "$OUT/t126_$k.spr" "$c" || { echo "FAIL t126 $k: the walker is not the first in the lineup"; step_failed $LINENO; }
    if t126_look "$OUT/t126_${k}lead.spr" "$c" >/dev/null; then echo "FAIL t126 canary lead ($k) not caught"; step_failed $LINENO
    else echo "ok   t126 canary lead ($k) caught"; fi
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_fieldtick.py orig/android/lib/arm64-v8a/libjniproxy.so \
        orig/android/assets/main.obb "$OUT/t126_$k.ft" >"$OUT/emu_t126_$k.log" 2>&1 || true
    grep -qE "^emu_fieldtick: [1-9][0-9]* ticks, [0-9]+ map loads, 0 state mismatches, 0 count mismatches, 0 record mismatches$" "$OUT/emu_t126_$k.log" ||
        { echo "FAIL t126 $k: emu_fieldtick"; tail -n 2 "$OUT/emu_t126_$k.log" | cut -c1-300; step_failed $LINENO; }
    echo "t126_$k: $(env -u LD_PRELOAD tail -n 1 "$OUT/emu_t126_$k.log")"
done
# (the code: no lead look left)
if env -u LD_PRELOAD grep -rnE "lead_member|LeadSwap|LeadBlocked|LeadLookFree|Act::Lead\b" src/ | env -u LD_PRELOAD grep -v "T126"; then
    echo "FAIL t126: lead look code left (above)"; step_failed $LINENO; else echo "ok   t126: no lead look code left"; fi
:
}
# T127 (Milestone 192, the user's rule 2026-12-19): BENCH ROWS CHANGEABLE, ROWS KEPT THROUGH A SWAP. T120 (8)'s bench row lock is deleted; the
# original's FormationFunc (verified, menu_flow.cpp) already reads both rows before SwapPartyMember and writes each member's own back after
# it, so no enhancement is needed for (b). t127_eight: the two-column page, Glaive (bench place 7) to the back row, then Glaive <-> Sol ->
# the battle after it: Glaive first, in the back row (emu_ticks 0 mismatches); t127_five: Aigis to the back row, Aigis <-> Sol -> Aigis
# first in the back row, Sol front. (Save + Load of a swap with rows: block party8_save.) Canaries FFD_T127_CANARY=reset (the rows reset
# after the swap) / lock (the old bench lock) -> fails.
printf '%s\n' '40 press menu' '74 press down' '86 press down' '98 press down' '110 press down' '122 press confirm' '150 press right' \
    '162 press down' '174 press down' '186 press confirm' '198 press confirm' '210 press confirm' '222 press left' '234 press up' '246 press up' \
    '258 press confirm' '275 screenshot build/test/t127_rows.png' '290 press cancel' '330 press cancel' '900 quit' >"$OUT/t127_eight.txt"
printf '%s\n' '40 press menu' '74 press down' '86 press down' '98 press down' '110 press down' '122 press confirm' '150 press down' \
    '162 press confirm' '174 press confirm' '186 press confirm' '198 press up' '210 press confirm' '240 press cancel' '280 press cancel' \
    '900 quit' >"$OUT/t127_five.txt"
block t127
t_t127() {
local k c
t127_first() {  # t127_first <log> <first fighter> <second fighter>: the battle's first two party lines
    env -u LD_PRELOAD awk -v a="$2" -v b="$3" '/^battle: party / { n++; if (n == 1) x = $3 ($0 ~ /, back row,/ ? " back" : " front"); if (n == 2) y = $3 ($0 ~ /, back row,/ ? " back" : " front") }
        END { printf "t127: %s, %s (want %s, %s)\n", x, y, a, b; exit !(x == a && y == b) }' "$1"; }
env -u LD_PRELOAD grep -v screenshot "$OUT/t127_eight.txt" >"$OUT/t127_eight_c.txt"; cp "$OUT/t127_five.txt" "$OUT/t127_five_c.txt"
for k in eight five; do
    for c in "" reset lock; do
        FFD_T127_CANARY=$c FFD_BATTLE_AT=$([[ $k == eight ]] && echo 200 || echo 180) FFD_BTL_TRACE="$OUT/t127_$k$c.btl" \
            run "t127_$k${c:+_canary_$c}" 0 --scene field --no-encounters --mute --size 640x384 \
            --party "$([[ $k == eight ]] && echo 0,1,2,3,4,5,6,7 || echo 0,1,2,3,4)" --battle 1 --replay "$OUT/t127_$k${c:+_c}.txt"
    done
done
t127_first "$OUT/t127_eight.log" "Glaive back" "Aigis front" || { echo "FAIL t127 eight: the bench member's row"; step_failed $LINENO; }
t127_first "$OUT/t127_five.log" "Aigis back" "Sol front" || { echo "FAIL t127 five: the rows through the swap"; step_failed $LINENO; }
grep -q "row of the bench place" "$OUT/t127_eight.log" && { echo "FAIL t127: the bench row refused"; step_failed $LINENO; }
for c in reset lock; do
    if t127_first "$OUT/t127_eight_canary_$c.log" "Glaive back" "Aigis front" >/dev/null &&
        { [[ $c == lock ]] || t127_first "$OUT/t127_five_canary_$c.log" "Aigis back" "Sol front" >/dev/null; }; then
        echo "FAIL t127 canary $c not caught"; step_failed $LINENO
    else echo "ok   t127 canary $c caught"; fi
done
env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_ticks.py orig/android/lib/arm64-v8a/libjniproxy.so \
    orig/android/assets/main.obb "$OUT/t127_eight.btl" >"$OUT/emu_ticks_t127.log" 2>&1 || true
grep -qE "^emu_ticks: [1-9][0-9]* steps compared, [0-9]+ widget results applied, 0 mismatches" "$OUT/emu_ticks_t127.log" ||
    { echo "FAIL t127: emu_ticks"; tail -n 2 "$OUT/emu_ticks_t127.log"; step_failed $LINENO; }
echo "t127: $(env -u LD_PRELOAD tail -n 1 "$OUT/emu_ticks_t127.log")"
:
}
# T128 (Milestone 192, the user's photo of the Job page): MAX JLV UP PLAYED END TO END BY THE PAD (the verified MenuClass::JobFunc, emu_menu):
# Menu -> Job -> Sol -> Max JLV up -> Warrior (3 / 3, JP 5) -> Yes: "max JLV 3 -> 4 (JP 5 -> 4)" (FieldMenu::TakeBack's test line); No:
# nothing; the refusals (JP 0, Jobless, Warrior at max 20) = SE 3, no question, nothing; Save, then the title's Load Game and Max JLV up
# again: 4 -> 5 (JP 4 -> 3); the battle after a Yes (Warrior JP 9999) levels the job past the old max ("Sol's job level up!"; after a
# No: no level up), emu_ticks 0 mismatches. Canary FFD_T128_CANARY=jp (the JP given back) -> fails.
t128_keys() {  # t128_keys <after the job pick...>: the way in (Menu, Job, Sol, Max JLV up, the list) and the rest
    printf '%s\n' '40 press menu' '74 press up' '79 press up' '84 press confirm' '94 press confirm' '130 press down' '142 press confirm' "$@"
}
t128_keys '160 press right' '180 press confirm' '200 screenshot build/test/t128_ask.png' '210 press confirm' '230 screenshot build/test/t128_after.png' \
    '240 press cancel' '260 press cancel' '280 press cancel' '320 quit' >"$OUT/t128_yes.txt"
t128_keys '160 press right' '180 press confirm' '200 press right' '210 press confirm' '240 press cancel' '260 press cancel' '280 press cancel' \
    '320 quit' >"$OUT/t128_no.txt"
t128_keys '160 press right' '180 press confirm' '210 press confirm' '240 press cancel' '260 press cancel' '280 press cancel' '320 quit' >"$OUT/t128_ref.txt"
t128_keys '180 press confirm' '210 press confirm' '240 press cancel' '260 press cancel' '280 press cancel' '320 quit' >"$OUT/t128_jobless.txt"
t128_keys '160 press right' '180 press confirm' '210 press confirm' '240 press cancel' '260 press cancel' '280 press cancel' '340 press menu' \
    '380 press up' '390 press up' '400 press up' '410 press confirm' '440 press confirm' '470 press confirm' '490 press cancel' '520 quit' >"$OUT/t128_save.txt"
printf '%s\n' '340 press start' '400 press down' '420 press confirm' '470 press confirm' '510 press confirm' '540 press confirm' '600 press menu' \
    '634 press up' '639 press up' '644 press confirm' '654 press confirm' '690 press down' '702 press confirm' '720 press right' '740 press confirm' \
    '770 press confirm' '800 press cancel' '820 press cancel' '840 press cancel' '900 quit' >"$OUT/t128_load.txt"
{ env -u LD_PRELOAD grep -v "quit\|screenshot" "$OUT/t128_yes.txt"; for f in $(seq 700 20 2600); do echo "$f press confirm"; done; echo "2700 quit"; } >"$OUT/t128_battle.txt"
{ env -u LD_PRELOAD grep -v "quit" "$OUT/t128_no.txt"; for f in $(seq 700 20 2600); do echo "$f press confirm"; done; echo "2700 quit"; } >"$OUT/t128_battle_no.txt"
block t128
t_t128() {
local k a
T128_ARGS="--scene field --no-encounters --mute --size 640x384 --jobs 2,5"
# shellcheck disable=SC2086
{
run t128_yes 0 $T128_ARGS --party 0 --job 0:2:3:3 --member-word 0:0xc0:5 --replay "$OUT/t128_yes.txt"
env -u LD_PRELOAD grep -v screenshot "$OUT/t128_yes.txt" >"$OUT/t128_canary.txt"
FFD_T128_CANARY=jp run t128_canary 0 $T128_ARGS --party 0 --job 0:2:3:3 --member-word 0:0xc0:5 --replay "$OUT/t128_canary.txt"
run t128_no 0 $T128_ARGS --party 0 --job 0:2:3:3 --member-word 0:0xc0:5 --replay "$OUT/t128_no.txt"
run t128_jp0 0 $T128_ARGS --party 0 --job 0:2:3:3 --member-word 0:0xc0:0 --replay "$OUT/t128_ref.txt"
run t128_max20 0 $T128_ARGS --party 0 --job 0:2:20:20 --member-word 0:0xc0:5 --replay "$OUT/t128_ref.txt"
run t128_jobless 0 $T128_ARGS --party 0 --job 0:2:3:3 --member-word 0:0xc0:5 --replay "$OUT/t128_jobless.txt"
rm -rf "$OUT/t128_sv"; mkdir -p "$OUT/t128_sv"
FFD_SAVE_DIR="$PWD/$OUT/t128_sv" run t128_save 0 $T128_ARGS --party 0 --job 0:2:3:3 --member-word 0:0xc0:5 --replay "$OUT/t128_save.txt"
FFD_SAVE_DIR="$PWD/$OUT/t128_sv" run t128_load 0 --no-encounters --mute --size 640x384 --replay "$OUT/t128_load.txt"
for k in battle battle_no; do
    FFD_BATTLE_AT=300 FFD_BTL_TRACE="$OUT/t128_$k.btl" run "t128_$k" 0 $T128_ARGS --party 0,1,2,3 --battle 1 --job 0:2:3:3 --member-word 0:0xc0:5 \
        --member-word 0:0xf0:9999 --replay "$OUT/t128_$k.txt"
done
}
t128_has() { env -u LD_PRELOAD grep -qF "$2" "$OUT/$1.log"; }
t128_has t128_yes "menu: Sol job Warrior max JLV 3 -> 4 (JP 5 -> 4)" || { echo "FAIL t128 yes: Max JLV up"; step_failed $LINENO; }
if t128_has t128_canary "menu: Sol job Warrior max JLV 3 -> 4 (JP 5 -> 4)"; then echo "FAIL t128 canary jp not caught"; step_failed $LINENO
else echo "ok   t128 canary jp caught"; fi
{ t128_has t128_no "menu: dialog -> no" && ! t128_has t128_no "max JLV"; } || { echo "FAIL t128 no: something changed"; step_failed $LINENO; }
for k in jp0 max20 jobless; do
    { t128_has t128_$k "menu: Job page command 1" && t128_has t128_$k "audio: se 3" && ! t128_has t128_$k "menu: dialog 110" && ! t128_has t128_$k "max JLV"; } ||
        { echo "FAIL t128 $k: not refused with SE 3"; step_failed $LINENO; }
done
{ t128_has t128_save "menu: saved" && t128_has t128_load "menu: Sol job Warrior max JLV 4 -> 5 (JP 4 -> 3)"; } || { echo "FAIL t128: Save + Load lost the new max"; step_failed $LINENO; }
{ t128_has t128_battle "max JLV 3 -> 4" && t128_has t128_battle "battle: top: Sol's job level up!"; } || { echo "FAIL t128 battle: no level past the old max"; step_failed $LINENO; }
t128_has t128_battle_no "Sol's job level up!" && { echo "FAIL t128 battle_no: a level past the max"; step_failed $LINENO; }
env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_ticks.py orig/android/lib/arm64-v8a/libjniproxy.so \
    orig/android/assets/main.obb "$OUT/t128_battle.btl" >"$OUT/emu_ticks_t128.log" 2>&1 || true
grep -qE "^emu_ticks: [1-9][0-9]* steps compared, [0-9]+ widget results applied, 0 mismatches" "$OUT/emu_ticks_t128.log" ||
    { echo "FAIL t128: emu_ticks"; tail -n 2 "$OUT/emu_ticks_t128.log"; step_failed $LINENO; }
echo "t128: $(env -u LD_PRELOAD tail -n 1 "$OUT/emu_ticks_t128.log")"
:
}
# T129 (Milestone 192, the user's photos): THE PLACE / TIME / GIL BOX STAYS WHILE A MEMBER IS PICKED -- every top-page command that picks a
# member (Job, Ability, Magic/Skills, Equipment, Status; Item opens its page, Row its own) with 5 and 8 members on a named map (11:400
# Mysidia): the window keeps the top page's texts (DrawMainMenu at sub mode 0 the same frame: "menu: place box kept (Mysidia | Time ..
# | Gil 1234)"), TEXT ROOM 0 violations. Replaces T97 (a)'s hiding (FFD_T97_CANARY=box retired; pad_crawl's canary is now
# FFD_T129_CANARY=empty). Canaries FFD_T129_CANARY=hide (the window gone) / empty (no texts) -> fails.
env -u LD_PRELOAD python3 -c '
f = 40; out = []
for c in range(8):
    out.append("%d press menu" % f); f += 34
    out += ["%d press up" % f, "%d press up" % (f + 6)]; f += 12
    for i in range(c): out.append("%d press down" % f); f += 6
    out.append("%d press confirm" % f); f += 30
    out.append("%d screenshot build/test/t129_pick%d_N.png" % (f, c)); f += 70
    out += ["%d press cancel" % f, "%d press cancel" % (f + 20), "%d press cancel" % (f + 40)]; f += 90
out.append("%d quit" % f); print("\n".join(out))' >"$OUT/t129.txt"
block t129
t_t129() {
local k c
t129_check() {  # t129_check <log>: each member-picking command shows the kept box with the place, Time and the Gil
    env -u LD_PRELOAD awk '/^menu: top pick / { p = $4 } /^menu: close/ { p = -1 }
        /^menu: place box kept \(Mysidia \| Time [0-9]+.[0-9][0-9] \| Gil 1234\)$/ && p >= 0 { ok[p] = 1 }
        END { n = 0; split("0 1 3 4 5", want, " "); for (i in want) if (!ok[want[i]]) { printf "t129: command %d: no kept box\n", want[i]; n++ }
              exit n > 0 }' "$1"; }
for k in 5 8; do
    sed "s/_N/_$k/" "$OUT/t129.txt" >"$OUT/t129_$k.txt"
    run "t129_$k" 0 --scene field --no-encounters --mute --size 640x384 --chapter 11 --map 400 --gil 1234 \
        --party "$([[ $k == 5 ]] && echo 0,1,2,3,4 || echo 0,1,2,3,4,5,6,7)" --replay "$OUT/t129_$k.txt"
    t129_check "$OUT/t129_$k.log" || { echo "FAIL t129 ($k members): the box went"; step_failed $LINENO; }
    grep -qE "^textroom: [1-9][0-9]* texts in windows, 0 violations" "$OUT/t129_$k.log" || { grep '^textroom' "$OUT/t129_$k.log" | head -3; echo "FAIL t129 $k: TEXT ROOM"; step_failed $LINENO; }
done
env -u LD_PRELOAD grep -v screenshot "$OUT/t129_5.txt" >"$OUT/t129_c.txt"
for c in hide empty; do
    FFD_T129_CANARY=$c run "t129_canary_$c" 0 --scene field --no-encounters --mute --size 640x384 --chapter 11 --map 400 --gil 1234 \
        --party 0,1,2,3,4 --replay "$OUT/t129_c.txt"
    if t129_check "$OUT/t129_canary_$c.log" >/dev/null; then echo "FAIL t129 canary $c not caught"; step_failed $LINENO
    else echo "ok   t129 canary $c caught"; fi
done
:
}
# T130 (Milestone 192, the user's pick status_cycle_gauge_turn.gif): A MEMBER'S BAD STATUSES TAKE TURNS WITH ITS ATB GAUGE IN THE BAR --
# battle 1 with members under 0 / 1 (Petrify, the user's case) / 3 (Poison, Blind, Silence) / 5 (Toxicity, Poison, Blind, Silence, Mini) /
# 1 (Frog) bad statuses (their record words +0x120): tools/check_t130.py over FFD_ROW_LOG's "atbcell" lines -- the gauge 60 ticks, then
# the icons three a turn 36 ticks each in the verified DrawPlayerErrorStatusIcon order, every frame of a tick the same, the icons inside
# the cell; at 60 and 240 Hz; TEXT ROOM 0 violations. Off (FFD_ORIGINAL=1, settings.status_cycle off): the gauge only. The cycle changes
# no state: emu_ticks 0 mismatches with it on and off. Canaries FFD_T130_CANARY=none / order -> check_t130.py fails.
printf '%s\n' '400 screenshot build/test/t130_a.png' '520 screenshot build/test/t130_b.png' '600 screenshot build/test/t130_c.png' '760 quit' >"$OUT/t130.txt"
env -u LD_PRELOAD grep -v screenshot "$OUT/t130.txt" >"$OUT/t130_c.txt"
echo '3040 quit' >"$OUT/t130_240.txt"  # (240 Hz: four frames a tick, the same ticks)
T130_ARGS="--scene field --no-encounters --mute --size 1280x720 --battle 1 --party 0,1,2,3,4 --member-word 1:0x120:64 --member-word 2:0x120:13 --member-word 3:0x120:31 --member-word 4:0x120:32"
T130_ROWS="--row 0: --row 1:57 --row 2:52,53,54 --row 3:181,52,53,54,55 --row 4:56"
block t130
t_t130() {
local c
# shellcheck disable=SC2086
{
FFD_ORIGINAL= FFD_ROW_LOG=1 FFD_BATTLE_AT=30 FFD_BTL_TRACE="$OUT/t130.btl" run t130 0 $T130_ARGS --replay "$OUT/t130.txt"
FFD_ORIGINAL= FFD_ROW_LOG=1 FFD_BATTLE_AT=30 run t130_240 0 $T130_ARGS --render-hz 240 --replay "$OUT/t130_240.txt"
FFD_ROW_LOG=1 FFD_BATTLE_AT=30 FFD_BTL_TRACE="$OUT/t130_off.btl" run t130_off 0 $T130_ARGS --replay "$OUT/t130_c.txt"
for c in none order; do FFD_ORIGINAL= FFD_T130_CANARY=$c FFD_ROW_LOG=1 FFD_BATTLE_AT=30 run "t130_canary_$c" 0 $T130_ARGS --replay "$OUT/t130_c.txt"; done
env -u LD_PRELOAD python3 tools/check_t130.py "$OUT/t130.log" $T130_ROWS || { echo "FAIL t130"; step_failed $LINENO; }
env -u LD_PRELOAD python3 tools/check_t130.py "$OUT/t130_240.log" $T130_ROWS || { echo "FAIL t130 at 240 Hz"; step_failed $LINENO; }
env -u LD_PRELOAD python3 tools/check_t130.py "$OUT/t130_off.log" --row 0: --row 1: --row 2: --row 3: --row 4: || { echo "FAIL t130 off: not the gauge only"; step_failed $LINENO; }
for c in none order; do
    env -u LD_PRELOAD python3 tools/check_t130.py "$OUT/t130_canary_$c.log" $T130_ROWS --expect-fail >/dev/null &&
        echo "ok   t130 canary $c caught" || { echo "FAIL t130 canary $c not caught"; step_failed $LINENO; }
done
}
grep -qE "^textroom: [1-9][0-9]* texts in windows, 0 violations" "$OUT/t130.log" || { grep '^textroom' "$OUT/t130.log" | head -3; echo "FAIL t130: TEXT ROOM"; step_failed $LINENO; }
for c in "" _off; do
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_ticks.py orig/android/lib/arm64-v8a/libjniproxy.so \
        orig/android/assets/main.obb "$OUT/t130$c.btl" >"$OUT/emu_ticks_t130$c.log" 2>&1 || true
    grep -qE "^emu_ticks: [1-9][0-9]* steps compared, [0-9]+ widget results applied, 0 mismatches" "$OUT/emu_ticks_t130$c.log" ||
        { echo "FAIL t130$c: emu_ticks"; tail -n 2 "$OUT/emu_ticks_t130$c.log"; step_failed $LINENO; }
    echo "t130$c: $(env -u LD_PRELOAD tail -n 1 "$OUT/emu_ticks_t130$c.log")"
done
:
}
# M201, T141: the buffs take turns with the ATB gauge after the bad statuses (BattleGfx::StatusCell / MarkGroup, btl::MagicStatusMarks);
# no mark over the HP / MP numbers; a word wider than the cell scrolls by whole letters (T130 left the gauge there). FFD_BTL_ACTWORD
# (test hook) puts the statuses no replay casts on the party actors at the fight's start: A = every buff mark (all seven slots, the
# eight element bars, Attack down blinking near its end) with a bad icon; B = every word of DrawPlayerErrorStatus2Msg's chain, the seven
# bad icons, a buff beside them. tools/check_t141.py judges each turn by the verified state at its start ("atbstate" lines: statuses the
# fight itself ends -- Sleep woken, a count run out -- leave at the next turn). Canaries FFD_T141_CANARY=over / bars / noscroll.
T141_A="0:0x140:0x18,0:0x1b8:150,1:0x140:0x28,1:0x1b8:30000,1:0x144:0x18,1:0x1bc:30000,1:0x14c:0x28,1:0x1c0:30000,1:0x138:0x18,1:0x1b4:30000,1:0xb8:0xa0,1:0x1e0:30000,1:0x1cc:30000,1:0x220:3,1:0x224:0xff,2:0x144:0x28,2:0x1bc:30000,2:0x14c:0x18,2:0x1c0:30000,2:0x138:0x8,2:0x1b4:30000,2:0xb4:1,3:0xb8:2,3:0x1b0:30000,4:0x220:3,4:0x224:0x81"
T141_B="0:0xb8:0x41,0:0x1ec:30000,0:0x1f0:99,0:0x1d0:30000,0:0x1d4:99,0:0x140:0x28,0:0x1b8:30000,1:0xb4:0x1800,2:0xb4:0x4200,3:0xb4:0x500,4:0xb4:0x7f,4:0x140:0x28,4:0x1b8:30000"
T141_ARGS="--scene field --no-encounters --mute --size 1280x720 --battle 1 --party 0,1,2,3,4"
T141_ROWS_A="--row 0:b113 --row 1:b112,b114,b117,b118,b121,b122,b123,b124,b125,b126,b127,b128,b129,b130 --row 2:i52,b115,b116,b120 --row 3:b119 --row 4:b123,b130 --blink 0:113"
T141_ROWS_B="--row 0:w295,w338,b112 --row 1:w292,w291 --row 2:w289,w294 --row 3:w290,w288 --row 4:i57,i181,i52,i53,i54,i55,i56,b112"
block t141
t_t141() {
local c r
echo '1000 quit' >"$OUT/t141.txt"; echo '4000 quit' >"$OUT/t141_240.txt"
# shellcheck disable=SC2086
{
for r in A B; do
    local w="T141_$r"
    FFD_ORIGINAL= FFD_BTL_ACTWORD="${!w}" FFD_ROW_LOG=1 FFD_BATTLE_AT=30 run t141_$r 0 $T141_ARGS --replay "$OUT/t141.txt" >/dev/null
    FFD_ORIGINAL= FFD_BTL_ACTWORD="${!w}" FFD_ROW_LOG=1 FFD_BATTLE_AT=30 run t141_${r}_240 0 $T141_ARGS --render-hz 240 --replay "$OUT/t141_240.txt" >/dev/null
done
env -u LD_PRELOAD python3 tools/check_t141.py "$OUT/t141_A.log" $T141_ROWS_A || { echo "FAIL t141 A"; step_failed $LINENO; }
env -u LD_PRELOAD python3 tools/check_t141.py "$OUT/t141_A_240.log" $T141_ROWS_A || { echo "FAIL t141 A at 240 Hz"; step_failed $LINENO; }
env -u LD_PRELOAD python3 tools/check_t141.py "$OUT/t141_B.log" $T141_ROWS_B || { echo "FAIL t141 B"; step_failed $LINENO; }
env -u LD_PRELOAD python3 tools/check_t141.py "$OUT/t141_B_240.log" $T141_ROWS_B || { echo "FAIL t141 B at 240 Hz"; step_failed $LINENO; }
for c in over:A bars:A noscroll:B; do
    r=${c#*:}; local w="T141_$r" rows="T141_ROWS_$r"
    FFD_ORIGINAL= FFD_T141_CANARY=${c%:*} FFD_BTL_ACTWORD="${!w}" FFD_ROW_LOG=1 FFD_BATTLE_AT=30 run t141_canary_${c%:*} 0 $T141_ARGS --replay "$OUT/t141.txt" >/dev/null
    env -u LD_PRELOAD python3 tools/check_t141.py "$OUT/t141_canary_${c%:*}.log" ${!rows} --expect-fail >/dev/null &&
        echo "ok   t141 canary ${c%:*} caught" || { echo "FAIL t141 canary ${c%:*} not caught"; step_failed $LINENO; }
done
}
for r in A B; do
    grep -qE "^textroom: [1-9][0-9]* texts in windows, 0 violations" "$OUT/t141_$r.log" || { grep '^textroom' "$OUT/t141_$r.log" | head -3; echo "FAIL t141 $r: TEXT ROOM"; step_failed $LINENO; }
done
:
}

# M209, T146 (the user's pick 2026-12-20, panel B): FLOAT IS SHOWN IN BATTLE -- a floating party member (+0xb4 bit 0x2000, not KO / stone)
# drawn 4 i-mode px higher, i-mode's strip (btl_system 16,51) at its unraised box's left / bottom - 3 i-mode px (class c b(Graphics)), and
# i-mode's wing (icon_all 48,0) a mark in T141's buff cycle. Rows: 0 Float alone; 1 Float gained at tick 100 and lost at 250
# (FFD_BTL_ACTWORD_AT); 2 Float + a bad status + one buff; 3 Float + 0x80 (nothing shown); 4 Float + three buffs (two turns). Attack until
# victory (step forward, hit, victory poses); 60 / 240 Hz and the 8-member party; FFD_ORIGINAL=1: nothing raised, no strip.
# tools/check_t146.py (every frame: raise, place, strip) + tools/check_t141.py (the wing's turn). Canaries FFD_T146_CANARY=noraise /
# nostrip (check_t146 fails) / nowing (check_t141 fails).
T146_W="0:0xb4:0x2000,2:0xb4:0x2001,2:0x140:0x28,2:0x1b8:30000,3:0xb4:0x2080,4:0xb4:0x2000,4:0x140:0x28,4:0x1b8:30000,4:0x144:0x18,4:0x1bc:30000,4:0x14c:0x28,4:0x1c0:30000"
T146_AT="100@1:0xb4:0x2000;250@1:0xb4:0"
T146_ARGS="--scene field --no-encounters --mute --size 1280x720 --battle 1"
T146_ROWS="--row 0:b4096 --row 1:b4096 --row 2:i52,b112,b4096 --row 4:b112,b114,b117,b4096"
block t146
t_t146() {
local c n
{ for n in $(seq 300 40 1500); do echo "$n press confirm"; done; echo '1800 quit'; } >"$OUT/t146.txt"
{ for n in $(seq 1200 160 6000); do echo "$n press confirm"; done; echo '7200 quit'; } >"$OUT/t146_240.txt"
# shellcheck disable=SC2086
{
FFD_ORIGINAL= FFD_FLOAT_LOG=1 FFD_ROW_LOG=1 FFD_BATTLE_AT=30 FFD_BTL_ACTWORD="$T146_W" FFD_BTL_ACTWORD_AT="$T146_AT" run t146_a 0 $T146_ARGS --party 0,1,2,3,4 --replay "$OUT/t146.txt" >/dev/null
FFD_ORIGINAL= FFD_FLOAT_LOG=1 FFD_ROW_LOG=1 FFD_BATTLE_AT=30 FFD_BTL_ACTWORD="$T146_W" FFD_BTL_ACTWORD_AT="$T146_AT" run t146_240 0 $T146_ARGS --party 0,1,2,3,4 --render-hz 240 --replay "$OUT/t146_240.txt" >/dev/null
FFD_ORIGINAL= FFD_FLOAT_LOG=1 FFD_ROW_LOG=1 FFD_BATTLE_AT=30 FFD_BTL_ACTWORD="$T146_W" FFD_BTL_ACTWORD_AT="$T146_AT" run t146_p8 0 $T146_ARGS --party 0,1,2,3,4,5,6,7 --replay "$OUT/t146.txt" >/dev/null
FFD_ORIGINAL=1 FFD_FLOAT_LOG=1 FFD_BATTLE_AT=30 FFD_BTL_ACTWORD="$T146_W" run t146_orig 0 $T146_ARGS --party 0,1,2,3,4 --replay "$OUT/t146.txt" >/dev/null
for n in a 240 p8; do
    grep -q '^battle: victory' "$OUT/t146_$n.log" || { echo "FAIL t146 $n: no victory"; step_failed $LINENO; }
    env -u LD_PRELOAD python3 tools/check_t146.py "$OUT/t146_$n.log" --need 0,2,4 --change 1 || { echo "FAIL t146 $n"; step_failed $LINENO; }
    env -u LD_PRELOAD python3 tools/check_t141.py "$OUT/t146_$n.log" $T146_ROWS || { echo "FAIL t146 $n: the wing's turn"; step_failed $LINENO; }
done
env -u LD_PRELOAD python3 tools/check_t146.py "$OUT/t146_orig.log" --off || { echo "FAIL t146 FFD_ORIGINAL"; step_failed $LINENO; }
for c in noraise:t146 nostrip:t146 nowing:t141; do
    n=${c%:*}
    FFD_ORIGINAL= FFD_T146_CANARY=$n FFD_FLOAT_LOG=1 FFD_ROW_LOG=1 FFD_BATTLE_AT=30 FFD_BTL_ACTWORD="$T146_W" FFD_BTL_ACTWORD_AT="$T146_AT" run t146_canary_$n 0 $T146_ARGS --party 0,1,2,3,4 --replay "$OUT/t146.txt" >/dev/null
    if [ "${c#*:}" = t146 ]; then env -u LD_PRELOAD python3 tools/check_t146.py "$OUT/t146_canary_$n.log" --need 0,2,4 --change 1 --expect-fail >/dev/null
    else env -u LD_PRELOAD python3 tools/check_t141.py "$OUT/t146_canary_$n.log" $T146_ROWS --expect-fail >/dev/null; fi &&
        echo "ok   t146 canary $n caught" || { echo "FAIL t146 canary $n not caught"; step_failed $LINENO; }
done
}
grep -qE "^textroom: [1-9][0-9]* texts in windows, 0 violations" "$OUT/t146_a.log" || { grep '^textroom' "$OUT/t146_a.log" | head -3; echo "FAIL t146: TEXT ROOM"; step_failed $LINENO; }
:
}

# M220 (T161, the user's "was Float also checked for surprise back attacks?"): T146's Float in a back (b) and a sneak (s) attack, Party Position new / original (o),
# 60 / 240 Hz: check_t146.py with --mirrored (the raise, the strip in the member's box and on the member's side of the screen; mirrored on a back attack
# only) and the wing's turn (check_t141.py). Canary FFD_T146_CANARY=nomirror (the strip where it lies without the back attack) -> must fail.
t161_run() {  # name surprise position [args]
    local n=$1 sv=$2 rp="$OUT/t161.txt"; mkdir -p "$OUT/${n}_save"; printf 'party_position = %s\n' "$3" >"$OUT/${n}_save/config.ini"; shift 3
    [[ $n == *240 ]] && rp="$OUT/t161_240.txt"
    # shellcheck disable=SC2086
    FFD_ORIGINAL= FFD_SAVE_DIR="$PWD/$OUT/${n}_save" FFD_SURPRISE=$sv FFD_T160_LOG=1 FFD_FLOAT_LOG=1 FFD_ROW_LOG=1 FFD_BATTLE_AT=30 FFD_BTL_ACTWORD="$T146_W" \
        FFD_BTL_ACTWORD_AT="$T146_AT" run "$n" 0 $T146_ARGS --party 0,1,2,3,4 "$@" --replay "$rp" >/dev/null
}
block t161
t_t161() {
local n pids=()
{ for n in $(seq 300 40 1500); do echo "$n press confirm"; done; echo '1800 quit'; } >"$OUT/t161.txt"
{ for n in $(seq 1200 160 6000); do echo "$n press confirm"; done; echo '7200 quit'; } >"$OUT/t161_240.txt"
t161_run t161_b 4 new & pids+=($!)
t161_run t161_bo 4 original & pids+=($!)
t161_run t161_b240 4 new --render-hz 240 & pids+=($!)
t161_run t161_s 2 new & pids+=($!)
t161_run t161_so 2 original & pids+=($!)
t161_run t161_s240 2 new --render-hz 240 & pids+=($!)
FFD_T146_CANARY=nomirror t161_run t161_canary 4 new & pids+=($!)
wait "${pids[@]}"
for n in b bo b240 s so s240; do
    grep -q '^battle: victory' "$OUT/t161_$n.log" || { echo "FAIL t161 $n: no victory"; step_failed $LINENO; }
    env -u LD_PRELOAD python3 tools/check_t146.py "$OUT/t161_$n.log" --need 0,2,4 --change 1 --mirrored "$([[ $n == b* ]] && echo 1 || echo 0)" || { echo "FAIL t161 $n"; step_failed $LINENO; }
    # shellcheck disable=SC2086
    env -u LD_PRELOAD python3 tools/check_t141.py "$OUT/t161_$n.log" $T146_ROWS || { echo "FAIL t161 $n: the wing's turn"; step_failed $LINENO; }
done
env -u LD_PRELOAD python3 tools/check_t146.py "$OUT/t161_canary.log" --need 0,2,4 --change 1 --mirrored 1 --expect-fail >/dev/null && echo "ok   t161 canary nomirror caught" ||
    { echo "FAIL t161 canary nomirror not caught"; step_failed $LINENO; }
:
}

# M212, T150 (the user's all-jobs cheat, game/all_jobs.h; ENHANCEMENT behind config.ini all_jobs, off under FFD_ORIGINAL; FFD_ALL_JOBS=1 /
# 0 the row for a run). (a) THE ART: the 40 (main character, other-side job) pairs in battle and on the pages (FFD_LOOK_LOG): each from
# its installed recolour alljobs/<sheet>_<set>.png (tools/check_t150.py looks; 10 runs, 4 members each, the jobs rotated), a 240 Hz
# run; canary FFD_T150_CANARY=art (the official fallback) -> fails. (b) THE LIST: the Job page of Sol with every job learnt: 13 jobs off,
# 18 on, Nacht's after R (JobFunc's own CreateJobList, made again widened) 18; canary FFD_T150_CANARY=ignored -> 13. (c) OFF -> JOBLESS:
# Nacht in Dragoon, the Config's Cheat row turned off in the menu -> "Nacht: Dragoon -> Jobless" through the verified ChangeJob, the Job
# page opens on 13 jobs; a quick save made with the option on, resumed with it off -> Jobless with the load's note; the records'
# diff (check_t150.py state): only the job, the equipment and SetJobStatus's words change, levels / JP / learnt kept, as an official
# job's change through the same calls (FFD_T150_REF=1); canary FFD_T150_CANARY=kept -> fails.
printf '%s\n' '40 press menu' '100 press cancel' '270 quit' >"$OUT/t150_b.txt"
printf '%s\n' '160 press menu' '400 press cancel' '1080 quit' >"$OUT/t150_b240.txt"  # (240 Hz: the replay counts frames)
printf '%s\n' '40 press menu' '74 press up' '79 press up' '84 press confirm' '94 press confirm' '110 press r' '130 quit' >"$OUT/t150_jp.txt"
{ printf '%s\n' '30 press menu' '64 press down' '69 press down' '74 press down' '79 press down' '84 press down' '94 press confirm'
  f=120; for k in r r r r r down down down down down right; do echo "$f press $k"; f=$((f + 6)); done
  printf '%s\n' '300 press cancel' '330 press cancel' '380 screenshot build/test/t150_menu_note.png' '400 press confirm' \
      '430 press up' '436 press up' '442 press up' '448 press up' '454 press up' '460 press up' '466 press up' '480 press confirm' \
      '495 press confirm' '530 press cancel' '550 press cancel' '570 press cancel' '620 quit'; } >"$OUT/t150_off.txt"
printf '%s\n' '40 press menu' '115 press up' '130 press up' '145 press up' '160 press up' '180 press confirm' '220 press confirm' \
    '260 press confirm' '340 quit' >"$OUT/t150_qs.txt"
printf '%s\n' '340 press start' '400 press confirm' '460 press up' '470 press confirm' '500 press confirm' \
    '700 screenshot build/test/t150_load_note.png' '720 press confirm' '820 quit' >"$OUT/t150_rs.txt"
block t150
t_t150() {
local k i c a hz
for c in "" art; do
    for k in 0 1 2 3 4; do
        for g in light dark; do
            a=()
            for i in 0 1 2 3; do
                if [[ $g == light ]]; then a+=(--job "$i:$((10 + 2 * ((k + i) % 5))):1"); else a+=(--job "$((i + 4)):$((9 + 2 * ((k + i) % 5))):1"); fi
            done
            [[ -n $c && $k -gt 0 ]] && continue
            FFD_ORIGINAL= FFD_ALL_JOBS=1 FFD_T150_CANARY=$c FFD_LOOK_LOG="$OUT/t150_${c:-a}_${k}_$g.looks" FFD_BATTLE_AT=80 \
                FFD_SAVE_DIR="$PWD/$OUT/t150_save_b" run "t150_${c:-a}_${k}_$g" 0 --scene field --battle 1 \
                --party "$([[ $g == light ]] && echo 0,1,2,3 || echo 4,5,6,7)" "${a[@]}" --mute --replay "$OUT/t150_b.txt"
        done
    done
done
env -u LD_PRELOAD python3 tools/check_t150.py looks "$OUT"/t150_a_*.looks >"$OUT/t150_looks.check" || { env -u LD_PRELOAD tail -5 "$OUT/t150_looks.check"; echo "FAIL t150 looks"; step_failed $LINENO; }
env -u LD_PRELOAD tail -n 1 "$OUT/t150_looks.check"
env -u LD_PRELOAD python3 tools/check_t150.py looks "$OUT"/t150_art_*.looks --need 8 --expect-fail >"$OUT/t150_art.check" || { echo "FAIL t150 canary art passed"; step_failed $LINENO; }
FFD_ORIGINAL= FFD_ALL_JOBS=1 FFD_LOOK_LOG="$OUT/t150_240.looks" FFD_BATTLE_AT=80 FFD_SAVE_DIR="$PWD/$OUT/t150_save_b" run t150_240 0 --scene field \
    --battle 1 --party 4,5,6,7 --job 4:9:1 --job 5:11:1 --job 6:13:1 --job 7:15:1 --render-hz 240 --mute --replay "$OUT/t150_b240.txt"
env -u LD_PRELOAD python3 tools/check_t150.py looks "$OUT/t150_240.looks" --need 4 >"$OUT/t150_240.check" || { env -u LD_PRELOAD tail -3 "$OUT/t150_240.check"; echo "FAIL t150 240 Hz"; step_failed $LINENO; }
for c in 0 1 ignored; do
    FFD_ORIGINAL= FFD_ALL_JOBS=$([[ $c == 0 ]] && echo 0 || echo 1) FFD_T150_CANARY=$([[ $c == ignored ]] && echo ignored) \
        FFD_SAVE_DIR="$PWD/$OUT/t150_save_j$c" run "t150_jobs_$c" 0 --scene field --no-encounters --mute --party 0,4 \
        --jobs 1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18 --replay "$OUT/t150_jp.txt"
done
env -u LD_PRELOAD python3 tools/check_t150.py jobs "$OUT/t150_jobs_0.log" Sol:13 Nacht:13 || { echo "FAIL t150 jobs off"; step_failed $LINENO; }
env -u LD_PRELOAD python3 tools/check_t150.py jobs "$OUT/t150_jobs_1.log" Sol:18 Nacht:18 || { echo "FAIL t150 jobs on"; step_failed $LINENO; }
if env -u LD_PRELOAD python3 tools/check_t150.py jobs "$OUT/t150_jobs_ignored.log" Sol:18 >/dev/null; then echo "FAIL t150 canary ignored passed"; step_failed $LINENO; fi
for c in "" kept; do
    FFD_ORIGINAL= FFD_ALL_JOBS=1 FFD_T150_LOG=1 FFD_T150_CANARY=$c FFD_SAVE_DIR="$PWD/$OUT/t150_save_off$c" run "t150_off${c:+_$c}" 0 --scene field \
        --no-encounters --mute --party 4,0 --job 4:9:5:2 --jobs 1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18 --replay "$OUT/t150_off.txt"
done
grep -q "^menu: all jobs off: Nacht: Dragoon -> Jobless" "$OUT/t150_off.log" && grep -q "^menu: Job page: Nacht (13 jobs)" "$OUT/t150_off.log" ||
    { echo "FAIL t150 off: no Jobless / Job page"; grep -E "all jobs|Job page" "$OUT/t150_off.log" | head -5; step_failed $LINENO; }
for k in on ref kept; do
    rm -rf "$OUT/t150_s_$k"; mkdir -p "$OUT/t150_s_$k"
    FFD_ORIGINAL= FFD_ALL_JOBS=1 FFD_SAVE_DIR="$PWD/$OUT/t150_s_$k" run "t150_qs_$k" 0 --scene field --no-encounters --mute --party 4,0 \
        --job "4:$([[ $k == ref ]] && echo 10 || echo 9):5:2" --replay "$OUT/t150_qs.txt"
    FFD_ORIGINAL= FFD_ALL_JOBS=0 FFD_T150_LOG=1 FFD_T150_REF=$([[ $k == ref ]] && echo 1) FFD_T150_CANARY=$([[ $k == kept ]] && echo kept) \
        FFD_SAVE_DIR="$PWD/$OUT/t150_s_$k" run "t150_rs_$k" 0 --mute --no-encounters --replay "$OUT/t150_rs.txt"
done
grep -q "^field: all jobs off: Nacht: Dragoon -> Jobless" "$OUT/t150_rs_on.log" && grep -q "^field: all jobs message closed" "$OUT/t150_rs_on.log" ||
    { echo "FAIL t150 load: no Jobless / note"; step_failed $LINENO; }
env -u LD_PRELOAD python3 tools/check_t150.py state "$OUT/t150_off.log" --ref "$OUT/t150_rs_ref.log" >"$OUT/t150_state.check" &&
    env -u LD_PRELOAD python3 tools/check_t150.py state "$OUT/t150_rs_on.log" >>"$OUT/t150_state.check" ||
    { env -u LD_PRELOAD cat "$OUT/t150_state.check"; echo "FAIL t150 state"; step_failed $LINENO; }
env -u LD_PRELOAD python3 tools/check_t150.py state "$OUT/t150_rs_kept.log" --expect-fail >"$OUT/t150_kept.check" &&
    env -u LD_PRELOAD python3 tools/check_t150.py state "$OUT/t150_off_kept.log" --expect-fail >>"$OUT/t150_kept.check" ||
    { echo "FAIL t150 canary kept passed"; step_failed $LINENO; }
echo "ok   t150: $(env -u LD_PRELOAD tail -n 1 "$OUT/t150_looks.check"); jobs 13 / 18; Jobless in the menu and on a load, state kept; canaries art / ignored / kept caught"
:
}
# T150's rest (Milestone 213, the user: "make sure 213 checks every recolored sprite in battle"): tools/parity/battle_sweep.py --group alljobs
# (FFD_SWEEP_ART=1: drawn with the i-mode art, each batch its art log): 40 battles, each main character in each job of the other side beside an
# official user of the job (the same sheet's sex), both giving every command of the job four times, then won; every battle equal to the
# original under unicorn, both users carried out every job command (the Memorist's 34: no auto turn takes it, listed), every draw of a
# recoloured user from its recolour, each of the 40 in >= 6 cells, every installed recolour the exact shape of an official colour set
# (tools/check_t150.py battles). Four shards (main characters 0-1, 2-3, 4-5, 6-7). Canary (shard 3): FFD_T150_CANARY=art on one battle -> the
# official fallback drawn for a recoloured user -> FAIL.
t150b_shard() {  # t150b_shard <k>
local k=$1 m keys
m="$((2 * k)),$((2 * k + 1))"
keys=$(env -u LD_PRELOAD python3 -c "import sys; print(','.join('alljobs:%d.%d' % (m, j) for m in map(int, sys.argv[1].split(',')) for j in ((10, 12, 14, 16, 18) if m < 4 else (9, 11, 13, 15, 17))))" "$m")
rm -rf "$OUT/t150b_$k"
env -u LD_PRELOAD FFD_SWEEP_ART=1 PYTHONPATH="$PYLIB:tools/parity" timeout -k 5 1100 python3 tools/parity/battle_sweep.py orig/android/lib/arm64-v8a/libjniproxy.so \
    orig/android/assets/main.obb "${BUILD:-build/debug}/ffd" "$OUT/t150b_$k" --group alljobs --only "$keys" --jobs 2 >"$OUT/t150b_$k.log" 2>&1 ||
    { echo "FAIL t150b_$k: a battle differs from the original"; grep -m 6 -E 'DIFF|FAULT' "$OUT/t150b_$k.log"; env -u LD_PRELOAD tail -2 "$OUT/t150b_$k.log"; step_failed $LINENO; }
env -u LD_PRELOAD tail -1 "$OUT/t150b_$k.log"
env -u LD_PRELOAD python3 tools/check_t150.py battles "$OUT/t150b_$k" --members "$m" >"$OUT/t150b_$k.check" 2>&1 && env -u LD_PRELOAD tail -1 "$OUT/t150b_$k.check" ||
    { env -u LD_PRELOAD grep -m 8 FAIL "$OUT/t150b_$k.check"; echo "FAIL t150b_$k"; step_failed $LINENO; }
if [[ $k == 2 ]]; then  # (Milestone 214, T150 WEAPONS: the battles' equipment dropped -> the bow of 0.10 is never drawn)
    rm -rf "$OUT/t150b_canary_w"
    env -u LD_PRELOAD FFD_SWEEP_ART=1 FFD_T150_CANARY=noweapon PYTHONPATH="$PYLIB:tools/parity" timeout -k 5 600 python3 tools/parity/battle_sweep.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "${BUILD:-build/debug}/ffd" "$OUT/t150b_canary_w" --group alljobs \
        --only alljobs:0.10 --jobs 1 >"$OUT/t150b_canary_w.log" 2>&1
    env -u LD_PRELOAD python3 tools/check_t150.py battles "$OUT/t150b_canary_w" --members 0 >"$OUT/t150b_canary_w.check" 2>&1 &&
        { echo "FAIL t150b canary noweapon passed"; step_failed $LINENO; }
    env -u LD_PRELOAD grep -qE "^FAIL weapon: alljobs:0.10: .*not drawn: item 190" "$OUT/t150b_canary_w.check" ||
        { echo "FAIL t150b canary noweapon: wrong reason"; env -u LD_PRELOAD grep -m 3 FAIL "$OUT/t150b_canary_w.check"; step_failed $LINENO; }
fi
if [[ $k == 3 ]]; then
    rm -rf "$OUT/t150b_canary"
    env -u LD_PRELOAD FFD_SWEEP_ART=1 FFD_T150_CANARY=art PYTHONPATH="$PYLIB:tools/parity" timeout -k 5 600 python3 tools/parity/battle_sweep.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "${BUILD:-build/debug}/ffd" "$OUT/t150b_canary" --group alljobs \
        --only alljobs:7.9 --jobs 1 >"$OUT/t150b_canary.log" 2>&1
    env -u LD_PRELOAD python3 tools/check_t150.py battles "$OUT/t150b_canary" --members 7 >"$OUT/t150b_canary.check" 2>&1 &&
        { echo "FAIL t150b canary art passed"; step_failed $LINENO; }
    env -u LD_PRELOAD grep -qE "^FAIL (a recoloured user drawn as fldchr|job picture 40, colour set 7: 0 cells drawn)" "$OUT/t150b_canary.check" ||
        { echo "FAIL t150b canary art: wrong reason"; env -u LD_PRELOAD grep -m 3 FAIL "$OUT/t150b_canary.check"; step_failed $LINENO; }
fi
}
block t150b_0
t_t150b_0() { t150b_shard 0; :; }
block t150b_1
t_t150b_1() { t150b_shard 1; :; }
block t150b_2
t_t150b_2() { t150b_shard 2; :; }
block t150b_3
t_t150b_3() { t150b_shard 3; :; }
# (Milestone 213, T150) the guests with the option on = off: two guests' Job pages and a battle, pictures and battle trace byte-identical; a
# Darkness character's Magic page shows a Light job's school: Nacht as Paladin with the option on = Sol as Paladin's (commands [ 12 5 ], the
# same spells), off: without 12. (Canary: the off run must differ from Sol's.)
block t150g
t_t150g() {
local v d
printf '%s\n' '40 press menu' '74 press down' '84 press confirm' '94 press confirm' '110 quit' >"$OUT/t150g_mg.txt"
for v in 0 1; do
    d="$OUT/t150g_$v"; rm -rf "$d"; mkdir -p "$d"
    printf '%s\n' '40 press menu' '74 press up' '79 press up' '84 press confirm' '94 press confirm' "100 screenshot $d/g_job.png" '110 press r' \
        "120 screenshot $d/g_job2.png" '130 quit' >"$d/jp.txt"
    printf '%s\n' '40 press menu' '100 press cancel' "200 screenshot $d/g_btl.png" '270 quit' >"$d/b.txt"
    FFD_ORIGINAL= FFD_ALL_JOBS=$v FFD_SAVE_DIR="$PWD/$d" run "t150g_page_$v" 0 --scene field --no-encounters --mute --party 8,9 \
        --jobs 1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18 --replay "$d/jp.txt"
    FFD_ORIGINAL= FFD_ALL_JOBS=$v FFD_BATTLE_AT=80 FFD_BTL_TRACE="$d/t.btl" FFD_SAVE_DIR="$PWD/$d" run "t150g_btl_$v" 0 --scene field \
        --battle 1 --mute --party 8,9 --replay "$d/b.txt"
done
for f in g_job.png g_job2.png g_btl.png t.btl; do
    [[ -s "$OUT/t150g_0/$f" ]] && cmp -s "$OUT/t150g_0/$f" "$OUT/t150g_1/$f" || { echo "FAIL t150g: the guests' $f differs with the option on"; step_failed $LINENO; }
done
for v in 4:1 4:0 0:0; do
    FFD_ORIGINAL= FFD_ALL_JOBS=${v#*:} FFD_SAVE_DIR="$PWD/$OUT/t150g_mg_${v/:/_}" run "t150g_mg_${v/:/_}" 0 --scene field --no-encounters --mute \
        --party "${v%:*}" --jobs 15 --job "${v%:*}:15:5" --magic "$(seq -s, 1 255)" --replay "$OUT/t150g_mg.txt"
done
mg() { { env -u LD_PRELOAD grep -m 1 '^menu: Magic list: member' "$OUT/t150g_mg_$1.log" || echo "no Magic list"; } | sed 's/member [0-9]* //'; }
[[ -n "$(mg 0_0)" && "$(mg 4_1)" == "$(mg 0_0)" ]] || { echo "FAIL t150g: Nacht as Paladin's Magic page (on) is not Sol's"; mg 4_1; mg 0_0; step_failed $LINENO; }
[[ "$(mg 4_0)" != "$(mg 0_0)" ]] || { echo "FAIL t150g canary: Nacht's page off = Sol's"; step_failed $LINENO; }
echo "ok   t150g: the guests' pages and battle identical on / off; Nacht's Magic page as Paladin = Sol's ($(mg 4_1 | cut -c1-60 || true))"
:
}
# T153 (Milestone 216, the user: "let's queue up the remaining tests for the 40 jobs"), every guest in battle ("testing that all guest characters
# work in battle"). (a) = blocks t150b_0..3: every battle a victory with EXP and job levels 5 -> 8 for both users, the records each battle leaves
# = the original's after its own BattleSceneEnd (battle_sweep.py --check); canary FFD_T153_CANARY=exp (another EXP left) here in t153l.
# (b) t153l: tools/t153_learn.py -- Sol / Ranger and Nacht / Seer from job level 0 learn, set and use Backup / Res. Element with the pad; the
# option off = the same; canary FFD_KEY_CANARY=confirm. (c) + (e) t153m: the Memorist's Memorandom picked with the pad by official Sarah and
# recoloured Diana, then a remembered spell cast, weapon swings, at 60 and 240 Hz: the same battle steps, emu_ticks 0 mismatches, draw-checks 0.
# (d) t153s_0..7 (one main character each): battle_sweep.py --group jobstatus + check_t150.py status: every status and KO, the recolour's
# cells drawn as the official user's; canary FFD_T150_CANARY=art. FAST: one of the five jobs each, all with FAST_FULL naming "t153".
t153_sweep() {  # t153_sweep <out dir> <group> <keys> [battle_sweep.py args]  (the port's own features on: Float is shown, the option counts)
env -u LD_PRELOAD FFD_ORIGINAL= FFD_SWEEP_ART=1 FFD_FLOAT_LOG=1 PYTHONPATH="$PYLIB:tools/parity" timeout -k 5 1700 python3 tools/parity/battle_sweep.py orig/android/lib/arm64-v8a/libjniproxy.so \
    orig/android/assets/main.obb "${BUILD:-build/debug}/ffd" "$OUT/$1" --group "$2" --only "$3" --jobs 1 --fresh "${@:4}" >"$OUT/$1.log" 2>&1
}
t153s_shard() {  # t153s_shard <main character>
local m=$1 keys all
if [[ $m -lt 4 ]]; then all=(10 12 14 16 18); else all=(9 11 13 15 17); fi
[[ $FAST -eq 1 && " $FAST_FULL " != *" t153 "* ]] && all=("${all[$((m % 5))]}")
keys=$(printf "jobstatus:$m.%s," "${all[@]}"); keys=${keys%,}
t153_sweep "t153s_$m" jobstatus "$keys" || { echo "FAIL t153s_$m: a battle differs from the original"; env -u LD_PRELOAD grep -m 6 -E 'DIFF|FAULT' "$OUT/t153s_$m.log"; step_failed $LINENO; }
env -u LD_PRELOAD python3 tools/check_t150.py status "$OUT/t153s_$m" --members "$m" --only "$keys" >"$OUT/t153s_$m.check" 2>&1 && env -u LD_PRELOAD tail -1 "$OUT/t153s_$m.check" ||
    { env -u LD_PRELOAD tail -9 "$OUT/t153s_$m.check"; echo "FAIL t153s_$m"; step_failed $LINENO; }
if [[ $m == 7 ]]; then
    FFD_T150_CANARY=art FFD_SWEEP_NOEMU=1 t153_sweep t153s_canary jobstatus jobstatus:7.9
    env -u LD_PRELOAD python3 tools/check_t150.py status "$OUT/t153s_canary" --members 7 --only jobstatus:7.9 >"$OUT/t153s_canary.check" 2>&1 &&
        { echo "FAIL t153s canary art passed"; step_failed $LINENO; }
    env -u LD_PRELOAD grep -qE "^FAIL jobstatus:7.9: under .* drawn from fldchr40_0 " "$OUT/t153s_canary.check" ||
        { echo "FAIL t153s canary art: wrong reason"; env -u LD_PRELOAD head -3 "$OUT/t153s_canary.check"; step_failed $LINENO; }
fi
}
block t153s_0
t_t153s_0() { t153s_shard 0; :; }
block t153s_1
t_t153s_1() { t153s_shard 1; :; }
block t153s_2
t_t153s_2() { t153s_shard 2; :; }
block t153s_3
t_t153s_3() { t153s_shard 3; :; }
block t153s_4
t_t153s_4() { t153s_shard 4; :; }
block t153s_5
t_t153s_5() { t153s_shard 5; :; }
block t153s_6
t_t153s_6() { t153s_shard 6; :; }
block t153s_7
# (Milestone 217: all five battles in FAST runs too -- 7.13 alone, 114 draws, is over the 5 % of cells no official user showed; the gate stays)
t_t153s_7() { local FAST_FULL="$FAST_FULL t153"; t153s_shard 7; :; }
env -u LD_PRELOAD python3 tools/t153_learn.py --write "$OUT" t153_learn >"$OUT/t153_learn.args.txt"
cp "$OUT/t153_learn.txt" "$OUT/t153_learn_off.txt"; cp "$OUT/t153_learn.txt" "$OUT/t153_learn_canary.txt"
block t153l
t_t153l() {
local e a c v k
IFS='|' read -r e a <"$OUT/t153_learn.args.txt"
for c in t153_learn:1: t153_learn_off:0: t153_learn_canary:1:confirm; do
    IFS=: read -r c v k <<<"$c"
    # shellcheck disable=SC2086
    (export ${e:?}; FFD_ORIGINAL= FFD_ALL_JOBS=$v FFD_KEY_CANARY=$k FFD_SAVE_DIR="$PWD/$OUT/${c}_save" FFD_LOOK_LOG="$OUT/$c.looks" FFD_FIELD_TRACE="$OUT/$c.ft" \
        FFD_BTL_TRACE="$OUT/${c}_@.btl" run "$c" 0 --size 640x400 --mute --scene field --no-encounters $a --replay "$OUT/$c.txt")
done
for c in 0 1; do
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_ticks.py orig/android/lib/arm64-v8a/libjniproxy.so \
        orig/android/assets/main.obb "$OUT/t153_learn_$c.btl" >"$OUT/emu_ticks_t153_learn_$c.log" 2>&1 || true
done
env -u LD_PRELOAD PYTHONPATH="$PYLIB" python3 tools/t153_learn.py --check "$OUT" t153_learn || { echo "FAIL t153l"; step_failed $LINENO; }
env -u LD_PRELOAD PYTHONPATH="$PYLIB" python3 tools/t153_learn.py --same "$OUT" t153_learn t153_learn_off || { echo "FAIL t153l: the option off differs"; step_failed $LINENO; }
env -u LD_PRELOAD PYTHONPATH="$PYLIB" python3 tools/t153_learn.py --check "$OUT" t153_learn_canary --expect-fail || { echo "FAIL t153l canary"; step_failed $LINENO; }
env -u LD_PRELOAD python3 tools/check_t150.py looks "$OUT/t153_learn.looks" --need 2 >"$OUT/t153_learn.lookcheck" || { env -u LD_PRELOAD tail -3 "$OUT/t153_learn.lookcheck"; echo "FAIL t153l looks"; step_failed $LINENO; }
FFD_T153_CANARY=exp t153_sweep t153a_canary alljobs alljobs:0.14 && { echo "FAIL t153a canary exp passed"; step_failed $LINENO; }
env -u LD_PRELOAD grep -q "^DIFF alljobs:0.14: after the battle: G+" "$OUT/t153a_canary.log" && echo "ok   t153a canary exp caught" ||
    { echo "FAIL t153a canary exp: wrong reason"; env -u LD_PRELOAD head -3 "$OUT/t153a_canary.log"; step_failed $LINENO; }
:
}
{ echo '450 press down'; for f in 460 480 500; do echo "$f press confirm"; done; echo '530 press down'; for f in 540 560 580; do echo "$f press confirm"; done
  for f in $(seq 700 10 3000); do echo "$f press confirm"; done; echo '3000 quit'; } >"$OUT/t153m_60.txt"
{ for f in $(seq 450 20 3600); do echo "$f press confirm"; done; echo '3600 quit'; } >"$OUT/t153g_60.txt"
for f in t153m t153g; do env -u LD_PRELOAD awk '{ if ($2 == "press") print $1 * 4, "press", $3, 8; else print $1 * 4, $2 }' "$OUT/${f}_60.txt" >"$OUT/${f}_240.txt"; done
cp "$OUT/t150_b240.txt" "$OUT/t153m_canary.txt"
t153_hz() {  # t153_hz <name> <replay> <ffd args>: at 60 and 240 Hz the same battle steps, draw-checks 0, the original's (emu_ticks)
local n=$1 r=$2 hz; shift 2
for hz in 60 240; do
    FFD_ORIGINAL= FFD_ALL_JOBS=1 FFD_BTL_SEED=5 FFD_LOOK_LOG="$OUT/${n}_$hz.looks" FFD_SAVE_DIR="$PWD/$OUT/${n}_${hz}_save" FFD_BTL_TRACE="$OUT/${n}_$hz.btl" run "${n}_$hz" 0 --size 640x400 \
        --render-hz $hz --mute --scene field --no-encounters --battle 1 "$@" --replay "$OUT/${r}_$hz.txt"
    grep -qE "^battle: draw-check [1-9][0-9]* actor frames .*, [1-9][0-9]* weapon frames, 0 mismatches" "$OUT/${n}_$hz.log" && grep -q "^battle: end (victory)" "$OUT/${n}_$hz.log" &&
        grep -qE "^battle: effect pictures: .*, 0 without a picture, 0 draw-check mismatches" "$OUT/${n}_$hz.log" && grep -qE "^battle: art-check .*, 0 without a cell table entry" "$OUT/${n}_$hz.log" ||
        { echo "FAIL ${n}_$hz: draw-checks / victory"; grep -E "draw-check|battle: end|art-check" "$OUT/${n}_$hz.log" | head -5; step_failed $LINENO; }
done
[[ -s "$OUT/${n}_60.btl" ]] && cmp -s <(grep -E '^[TW] ' "$OUT/${n}_60.btl") <(grep -E '^[TW] ' "$OUT/${n}_240.btl") || { echo "FAIL $n: 240 Hz plays another battle"; step_failed $LINENO; }
env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_ticks.py orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb \
    "$OUT/${n}_240.btl" >"$OUT/emu_ticks_$n.log" 2>&1 && env -u LD_PRELOAD tail -1 "$OUT/emu_ticks_$n.log" || { env -u LD_PRELOAD tail -3 "$OUT/emu_ticks_$n.log"; echo "FAIL $n: emu_ticks"; step_failed $LINENO; }
}
block t153m
t_t153m() {
local k n
t153_hz t153m t153m --party 6,3 --job 6:13:5 --job 3:13:5 --member-word 6:0x4e:135 --member-word 3:0x4e:135
# (Memorandom = row 1 of the command list, "W <step> 0 3 1 0"; the first two lists are Sarah's and Diana's, one pick each)
n=$(grep -cE '^W [0-9]+ 0 3 1 0( |$)' "$OUT/t153m_60.btl" || true)
k=$(env -u LD_PRELOAD awk '/^battle: commands of/ && c++ < 2 { sub(":", "", $4); printf " %s", $4 }' "$OUT/t153m_60.log")
[[ $n -ge 2 && "$k" == " Sarah Diana" ]] && grep -q '^battle: Diana casts ' "$OUT/t153m_60.log" ||
    { echo "FAIL t153m: Memorandom not used by both ($n picks,$k)"; step_failed $LINENO; }
env -u LD_PRELOAD python3 tools/check_t150.py looks "$OUT/t153m_240.looks" --need 1 >"$OUT/t153m.check" || true  # (no menu page in this run: the counts below)
env -u LD_PRELOAD grep -qE "[1-9][0-9]* \(job, set\) pairs in battle, .* 0 wrong files" "$OUT/t153m.check" || { env -u LD_PRELOAD tail -3 "$OUT/t153m.check"; echo "FAIL t153m looks"; step_failed $LINENO; }
FFD_ORIGINAL= FFD_ALL_JOBS=1 FFD_T150_CANARY=art FFD_BATTLE_AT=80 FFD_LOOK_LOG="$OUT/t153m_canary.looks" run t153m_canary 0 --size 640x400 --render-hz 240 --mute --scene field --no-encounters --battle 1 \
    --party 6,3 --job 6:13:5 --job 3:13:5 --replay "$OUT/t153m_canary.txt"
env -u LD_PRELOAD python3 tools/check_t150.py looks "$OUT/t153m_canary.looks" --need 1 >"$OUT/t153m_canary.check" || true
env -u LD_PRELOAD grep -qE ", [1-9][0-9]* wrong files" "$OUT/t153m_canary.check" || { echo "FAIL t153m canary art passed"; step_failed $LINENO; }
echo "ok   t153m: Memorandom by Sarah and the recoloured Diana ($n picks), 60 = 240 Hz, canary art caught"
:
}
# Every guest in battle (members 8..20, their own records): battle_sweep.py --group guests + check_t150.py guests -- each command and each spell
# they know carried out, equal to the original; their sheet, weapon, statuses, mini, toad, KO; the option "Characters Can Use All Jobs" on = off
# (traces, art logs and logs byte-identical). FAST: the first guest of each shard, all with FAST_FULL naming "t153". Canary FFD_T153_CANARY=nouse.
# t153h: the guests in live battles at 60 and 240 Hz.
t153g_shard() {  # t153g_shard <n> <guests>
local g=$2 keys o k
[[ $FAST -eq 1 && " $FAST_FULL " != *" t153 "* ]] && g=${g%%,*}
keys=$(for o in ${g//,/ }; do printf "guests:%d.s,guests:%d.v," "$o" "$o"; for k in 0 1 2 3 4; do printf 'guests:%d.%d,' "$o" "$k"; done; done); keys=${keys%,}
FFD_ALL_JOBS=0 t153_sweep "t153g_$1" guests "$keys" --keep || { echo "FAIL t153g_$1: a battle differs from the original"; env -u LD_PRELOAD grep -m 6 -E 'DIFF|FAULT' "$OUT/t153g_$1.log"; step_failed $LINENO; }
FFD_ALL_JOBS=1 FFD_SWEEP_NOEMU=1 t153_sweep "t153g_$1_on" guests "$keys" --keep || { echo "FAIL t153g_$1_on"; step_failed $LINENO; }
env -u LD_PRELOAD python3 tools/check_t150.py guests "$OUT/t153g_$1" "$OUT/t153g_$1_on" --guests "$g" --drop >"$OUT/t153g_$1.check" 2>&1 && env -u LD_PRELOAD tail -1 "$OUT/t153g_$1.check" ||
    { env -u LD_PRELOAD tail -9 "$OUT/t153g_$1.check"; echo "FAIL t153g_$1"; step_failed $LINENO; }
}
block t153g_0
t_t153g_0() {
t153g_shard 0 9,10,11
FFD_T153_CANARY=nouse FFD_SWEEP_NOEMU=1 t153_sweep t153g_canary guests guests:9.0,guests:9.s,guests:9.v
env -u LD_PRELOAD python3 tools/check_t150.py guests "$OUT/t153g_canary" --guests 9 >"$OUT/t153g_canary.check" 2>&1 && { echo "FAIL t153g canary nouse passed"; step_failed $LINENO; }
env -u LD_PRELOAD grep -q "^FAIL guest 9: never carried out" "$OUT/t153g_canary.check" || { echo "FAIL t153g canary nouse: wrong reason"; env -u LD_PRELOAD tail -4 "$OUT/t153g_canary.check"; step_failed $LINENO; }
:
}
block t153g_1
t_t153g_1() { t153g_shard 1 15,16; :; }
block t153g_2
t_t153g_2() { t153g_shard 2 17; :; }
block t153g_3
t_t153g_3() { t153g_shard 3 18; :; }
block t153g_4
t_t153g_4() { t153g_shard 4 12,13,14; :; }
block t153g_5
t_t153g_5() { t153g_shard 5 8,19,20; :; }
block t153h
t_t153h() {
t153_hz t153h_a t153g --party 8,9,10,11,12
t153_hz t153h_b t153g --party 13,14,15,16,17
t153_hz t153h_c t153g --party 18,19,20
:
}
# T96 (Milestone 217): every hero x every job (18 jobs x 8 heroes, the 40 recoloured ones with the option on) on every page, in the field and in
# battle, from the exported folder's files (tools/t96_jobs.py; the tree = folder_clean.py --tree, what build_windows.sh installs; run once
# against the real PC folder too: T96_FOLDER=<dir>). FAST: jobs 5 and 12, all with FAST_FULL naming "t96". Canaries: a woman's sheet left out of
# the folder; FFD_ART_CANARY=jobsheet.
t96_runs() {  # t96_runs <out> <folder> <jobs a,b> [check args]
local o="$PWD/$OUT/$1" f=$2 n e a l
rm -rf "$o"; mkdir -p "$o"
env -u LD_PRELOAD python3 tools/t96_jobs.py --write "$o" --jobs "$3" >"$o/args.txt"
while IFS='|' read -r n e a; do
    l="$o/s_${n%l}"; mkdir -p "$l"
    # shellcheck disable=SC2086
    (cd "$f" && env -u LD_PRELOAD timeout -k 5 600 setpriv --pdeathsig KILL env LD_PRELOAD="$LD_PRELOAD" $e FFD_ORIGINAL= FFD_ALL_JOBS=1 FFD_SAVE_DIR="$l" FFD_LOOK_LOG="$o/$n.looks" \
        FFD_ART_LOG="$o/$n.art" "$OLDPWD/$BUILD/ffd" --size 640x400 --mute --no-encounters $a --replay "$o/$n.txt" </dev/null >"$o/$n.log" 2>&1) || echo "t96 $n: exit $?"
done <"$o/args.txt"
env -u LD_PRELOAD python3 tools/t96_jobs.py --check "$o" --folder "$f" --jobs "$3" "${@:4}"
}
t96_shard() {
local jobs=$2 f="${T96_FOLDER:-$PWD/$OUT/t96_tree_$1}"
[[ $FAST -eq 1 && " $FAST_FULL " != *" t96 "* ]] && { [[ $1 == 0 ]] && jobs=5,12 || { echo "t96 shard $1: full runs only"; return; }; }
[[ -n ${T96_FOLDER-} ]] || env -u LD_PRELOAD python3 tools/win/folder_clean.py --tree "$f" >/dev/null
t96_runs "t96_$1" "$f" "$jobs" || { echo "FAIL t96_$1"; step_failed $LINENO; }
}
block t96_0
t_t96_0() { t96_shard 0 1,7,13; :; }
block t96_1
t_t96_1() { t96_shard 1 2,8,14; :; }
block t96_2
t_t96_2() { t96_shard 2 3,9,15; :; }
block t96_3
t_t96_3() { t96_shard 3 4,10,16; :; }
block t96_4
t_t96_4() { t96_shard 4 5,11,17; :; }
block t96_5
t_t96_5() { t96_shard 5 6,12,18; :; }
block t96_canary
t_t96_canary() {
env -u LD_PRELOAD python3 tools/win/folder_clean.py --tree "$PWD/$OUT/t96_treec" --drop assets/imode/chapter1_v1.0.0/sp/field_sprites/z11_005_pal3.png >/dev/null
t96_runs t96_c1 "$PWD/$OUT/t96_treec" 8 --expect-fail >"$OUT/t96_c1.txt" || true
grep -q "^caught t96_8a: Sarah drawn from .*, wanted z11_005_pal3.png" "$OUT/t96_c1.txt" && echo "ok   t96 canary (a sheet missing in the folder) caught" || { echo "FAIL t96 canary: the missing sheet"; step_failed $LINENO; }
env -u LD_PRELOAD python3 tools/win/folder_clean.py --tree "$PWD/$OUT/t96_treec" >/dev/null
(export FFD_ART_CANARY=jobsheet; t96_runs t96_c2 "$PWD/$OUT/t96_treec" 8 --expect-fail) >"$OUT/t96_c2.txt" || true
grep -q "^caught t96_8a: Sarah drawn from z11_039_pal3.png, wanted z11_005_pal3.png" "$OUT/t96_c2.txt" && echo "ok   t96 canary (a wrong job's sheet) caught" || { echo "FAIL t96 canary: the wrong sheet"; step_failed $LINENO; }
:
}
# Milestone 217, T155: a message's letters go on while a jingle holds the scene (SOUND_WAIT 1 -> MoveScenePause, which never calls MoveMessage:
# the page stood on its first letter). tools/t155_jingle.py starts every such event of the scripts (103; here 8, all with FAST_FULL naming "t155"),
# Confirm pressed all the time: one letter a tick in the pause, no key acts there. t155_tick: the scene with the typing on = the original's
# field ticks (the pause, its length, the message state). Canary FFD_T155_CANARY=frozen.
block t155
t_t155() {
local d="$OUT/t155" few="0:800:6,1:600:3,1:1500:6,4:1300:6,6:1400:6,8:1700:6,11:2000:14,15:500:4" a
rm -rf "$d"; mkdir -p "$d"
run t155_dump 0 --dump-events "$d/events.txt"
a=(--only "$few" --frames 900 --need 8); [[ " $FAST_FULL " != *" t155 "* ]] || a=(--need 80 --jobs 8)
env -u LD_PRELOAD ASAN_OPTIONS=detect_leaks=0 python3 tools/t155_jingle.py "./$BUILD/ffd" "$d/events.txt" "$d/on" "${a[@]}" || { echo "FAIL t155"; step_failed $LINENO; }
env -u LD_PRELOAD ASAN_OPTIONS=detect_leaks=0 FFD_T155_CANARY=frozen python3 tools/t155_jingle.py "./$BUILD/ffd" "$d/events.txt" "$d/frozen" --only "0:800:6,1:600:3" --frames 900 --need 2 >"$d/frozen.txt" &&
    { echo "FAIL t155 canary frozen passed"; step_failed $LINENO; }
env -u LD_PRELOAD grep -q "^FAIL t155: 0 typed, 2 needed" "$d/frozen.txt" && echo "ok   t155 canary frozen caught" || { echo "FAIL t155 canary frozen: wrong reason"; env -u LD_PRELOAD head -3 "$d/frozen.txt"; step_failed $LINENO; }
printf '%s\n' '150 press confirm' '170 press confirm' '190 press confirm' '900 quit' >"$OUT/t155_tick.txt"
FFD_MESSAGE_TYPING=1 FFD_TYPE_LOG=1 tick_run t155_tick --chapter 1 --map 1500 --start-event 6 --no-encounters --replay "$OUT/t155_tick.txt"
grep -qE "^message: typed ([0-9]+)/\1 tick [0-9]+ pause" "$OUT/t155_tick.log" || { echo "FAIL t155_tick: the page not typed out in the pause"; step_failed $LINENO; }
env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_fieldtick.py orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/t155_tick.ft" >"$OUT/t155_tick.emu" 2>&1 &&
    env -u LD_PRELOAD tail -1 "$OUT/t155_tick.emu" || { env -u LD_PRELOAD tail -3 "$OUT/t155_tick.emu"; echo "FAIL t155_tick: emu_fieldtick"; step_failed $LINENO; }
:
}
# T156: no pop when a sound is cut (config.ini declick, default on; off under FFD_ORIGINAL): tools/check_t156.py on the exact mix the device gets
# (FFD_AUDIO_RAW) and every stop of a sounding voice (FFD_AUDIO_STOPS): field -> battle -> victory -> field, the stairs' map change, the inn's jingle
# over the tune, the self-test's Stop / tune over a tune. Each run against the same run with "declick = off": the mix differs only in the 5 ms after
# the stops, and the audio trace (what the verified logic ordered, what each channel plays) and the battle / field logs are the same.
# Canary FFD_T156_CANARY=cut (the setting on, the ramp off).
{ printf '%s\n' '30 press right 400' '440 press down 400' '850 press left 400'; for f in $(seq 1300 20 2900); do echo "$f press confirm"; done; echo '3300 quit'; } >"$OUT/t156_battle.txt"
t156_run() {  # t156_run <case> <on | off | cut>
local n="t156_$1_$2" a e=()
case $1 in
    battle) a=(--scene field --replay "$OUT/t156_battle.txt") ;;
    stairs) a=(--scene field --map 600 --flag 1:151=1 --start-event 7 --no-encounters --replay "$OUT/stairs.txt") ;;
    inn) a=(--scene field --map 505 --start-event 9 --no-encounters --replay "$OUT/yes.txt") ;;
    self) a=(--audio-selftest); [[ $2 == off ]] || e=(FFD_SELFTEST_DECLICK=1) ;;
esac
rm -rf "${OUT:?}/${n}_save"; mkdir -p "$OUT/${n}_save"
[[ $2 != off ]] || echo 'declick = off' >"$OUT/${n}_save/config.ini"
(export FFD_ORIGINAL= FFD_BTL_SEED=5 FFD_SAVE_DIR="$PWD/$OUT/${n}_save" FFD_AUDIO_RAW="$OUT/$n.raw" FFD_AUDIO_STOPS="$OUT/$n.stops" FFD_AUDIO_TRACE="$OUT/$n.aud" "${e[@]}"
 [[ $1 != self ]] || export FFD_AUDIO_TRACE=  # (its line per tick resets the peaks the self-test reads)
 [[ $2 != cut ]] || export FFD_T156_CANARY=cut
 run "$n" 0 --mute "${a[@]}")
}
block t156
t_t156() {
local c need
for c in battle:3:0:1:2 stairs:0:0:0:0 inn:1:0:0:0 self:1:0:0:0; do
    IFS=: read -r c a0 _ a2 _ <<<"$c"
    t156_run "$c" on; t156_run "$c" off
    env -u LD_PRELOAD python3 tools/check_t156.py "$OUT/t156_${c}_on.raw" "$OUT/t156_${c}_on.stops" --against "$OUT/t156_${c}_off.raw" --need "$a0:0" --need "$a2:2" >"$OUT/t156_$c.check" &&
        echo "ok   t156 $c: $(env -u LD_PRELOAD tail -1 "$OUT/t156_$c.check")" || { env -u LD_PRELOAD tail -6 "$OUT/t156_$c.check"; echo "FAIL t156 $c"; step_failed $LINENO; }
    cmp -s "$OUT/t156_${c}_on.stops" "$OUT/t156_${c}_off.stops" && { [[ $c == self ]] || cmp -s "$OUT/t156_${c}_on.aud" "$OUT/t156_${c}_off.aud"; } || { echo "FAIL t156 $c: the ramp changed what the channels play"; step_failed $LINENO; }
done
env -u LD_PRELOAD python3 tools/parity/check_audio_trace.py "$OUT/t156_inn_on.aud" --jingle snd1_3.dat --then snd0_18.dat || { echo "FAIL t156 inn: the audio trace"; step_failed $LINENO; }
t156_run battle cut
env -u LD_PRELOAD python3 tools/check_t156.py "$OUT/t156_battle_cut.raw" "$OUT/t156_battle_cut.stops" >"$OUT/t156_cut.check" && { echo "FAIL t156 canary cut passed"; step_failed $LINENO; }
env -u LD_PRELOAD grep -q "^FAIL .* slot 0 cut: last sample" "$OUT/t156_cut.check" && echo "ok   t156 canary cut caught" || { echo "FAIL t156 canary cut: wrong reason"; step_failed $LINENO; }
rm -f "$OUT"/t156_*.raw
:
}
# T154: every menu ability of the 40 recoloured jobs (tools/t154_jobs.py: its head names the cases and gates): per other-side job its four
# recoloured users and an official one, by the pad -- the Job page's change, Magic/Skills, Equipment, Status, the field's casts, the battle's
# lists with every skill learnt (m) and none (n), the job's levels learnt in a battle and its abilities set / removed (a), each party's own learnt
# list and the merged one (x y z) -- the original's after every visit and battle. Canary FFD_T154_CANARY=droprow. FAST: jobs 10 and 17, all
# with FAST_FULL naming "t154". t154s_*: battle_sweep.py --group jobskills, every skill carried out by all five (check_t150.py skills; canary nouse).
env -u LD_PRELOAD python3 tools/t154_jobs.py --write "$OUT" >"$OUT/t154.args.txt"
t154_job() {  # t154_job <job> [<cases' letters>]
local j=$1 n e a names=""
[[ $FAST -eq 1 && " $FAST_FULL " != *" t154 "* && $j != 10 && $j != 17 ]] && { echo "t154 job $j: full runs only"; return; }
while IFS='|' read -r n e a; do
    [[ $n == t154["${2:-mnaxyz}"]_$j ]] || continue
    names+=",$n"
    rm -rf "${OUT:?}/${n}_save"
    # shellcheck disable=SC2086
    (eval "export $e"; export FFD_ORIGINAL= FFD_ALL_JOBS=1 FFD_SAVE_DIR="$PWD/$OUT/${n}_save" FFD_LOOK_LOG="$OUT/$n.looks" FFD_FIELD_TRACE="$OUT/$n.ft" FFD_BTL_TRACE="$OUT/$n.btl"
     run "$n" 0 --size 640x400 --mute --scene field --map 400 --pos 16,30 --no-encounters $a --replay "$OUT/$n.txt") </dev/null
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_ticks.py orig/android/lib/arm64-v8a/libjniproxy.so \
        orig/android/assets/main.obb "$OUT/$n.btl" >"$OUT/emu_ticks_$n.log" 2>&1 </dev/null || true
done <"$OUT/t154.args.txt"
env -u LD_PRELOAD PYTHONPATH="$PYLIB" python3 tools/t154_jobs.py --check "$OUT" --only "${names#,}" ${T154_EXPECT-} || { echo "FAIL t154 job $j"; step_failed $LINENO; }
}
t154_skills() {  # t154_skills <job> <last battle>: every skill of the job carried out by its five users
local j=$1
[[ $FAST -eq 1 && " $FAST_FULL " != *" t154 "* && $j != 13 && $j != 15 ]] && { echo "t154 skills $j: full runs only"; return; }
FFD_ALL_JOBS=1 t153_sweep "t154s_$j" jobskills "$(seq -s, -f "jobskills:$j.%g" 0 "$2")" || { echo "FAIL t154s_$j: a battle differs from the original"; env -u LD_PRELOAD grep -m 6 -E 'DIFF|FAULT' "$OUT/t154s_$j.log"; step_failed $LINENO; }
env -u LD_PRELOAD python3 tools/check_t150.py skills "$OUT/t154s_$j" --drop >"$OUT/t154s_$j.check" 2>&1 && env -u LD_PRELOAD tail -1 "$OUT/t154s_$j.check" ||
    { env -u LD_PRELOAD grep FAIL "$OUT/t154s_$j.check" | head -6; echo "FAIL t154s_$j"; step_failed $LINENO; }
}
block t154_9
t_t154_9() { t154_job 9; :; }
block t154_10
t_t154_10() { t154_job 10; :; }
block t154_11
t_t154_11() { t154_job 11; :; }
block t154_12
t_t154_12() { t154_job 12; :; }
block t154_13
t_t154_13() { t154_job 13; :; }
block t154_14
t_t154_14() { t154_job 14; :; }
block t154_15
t_t154_15() { t154_job 15; :; }
block t154_16
t_t154_16() { t154_job 16; :; }
block t154_17
t_t154_17() { t154_job 17; :; }
block t154_18
t_t154_18() { t154_job 18; :; }
block t154s_9
t_t154s_9() { t154_skills 9 1; :; }
block t154s_10
t_t154s_10() { t154_skills 10 1; :; }
block t154s_11
t_t154s_11() { t154_skills 11 1; :; }
block t154s_12
t_t154s_12() { t154_skills 12 1; :; }
block t154s_13
t_t154s_13() { t154_skills 13 0; :; }
block t154s_14
t_t154s_14() { t154_skills 14 1; :; }
block t154s_15
t_t154s_15() { t154_skills 15 1; :; }
block t154s_16
t_t154s_16() { t154_skills 16 7; :; }
block t154s_17
t_t154s_17() { t154_skills 17 14; :; }
block t154s_18
t_t154s_18() { t154_skills 18 4; :; }
block t154_canary
t_t154_canary() {
local e a
IFS='|' read -r _ e a < <(grep '^t154m_12|' "$OUT/t154.args.txt")
mkdir -p "$OUT/t154c"
# shellcheck disable=SC2086
(eval "export $e"; export FFD_T154_CANARY=droprow FFD_ORIGINAL= FFD_ALL_JOBS=1 FFD_SAVE_DIR="$PWD/$OUT/t154c_save" FFD_FIELD_TRACE="$OUT/t154c/t154m_12.ft"; run t154c/t154m_12 0 --size 640x400 --mute --scene field --map 400 --pos 16,30 --no-encounters $a --replay "$OUT/t154m_12.txt")
env -u LD_PRELOAD PYTHONPATH="$PYLIB" python3 tools/t154_jobs.py --check "$OUT/t154c" --only t154m_12 --expect-fail | env -u LD_PRELOAD tail -1 | env -u LD_PRELOAD grep "^ok " || { echo "FAIL t154 canary droprow passed"; step_failed $LINENO; }
FFD_ALL_JOBS=1 FFD_T154_CANARY=nouse FFD_SWEEP_NOEMU=1 t153_sweep t154s_canary jobskills jobskills:13.0,jobskills:15.0,jobskills:15.1
env -u LD_PRELOAD python3 tools/check_t150.py skills "$OUT/t154s_canary" >"$OUT/t154s_canary.check" 2>&1 && { echo "FAIL t154s canary nouse passed"; step_failed $LINENO; }
env -u LD_PRELOAD grep -q "^FAIL job 15, member 4: never carried out" "$OUT/t154s_canary.check" && echo "ok   t154s canary nouse caught" || { echo "FAIL t154s canary nouse: wrong reason"; step_failed $LINENO; }
:
}
# T157 (Milestone 218, the user's request): the skills the story gives by name to one side's four heroes (9 skills, 7 events), for the
# recoloured jobs with the all-jobs option on (tools/t157_starters.py: its head names the cases): given on the Job page once the official
# four have them, by the story's own event, by a load; not before the story, not with the option off; every skill used by all five in battle
# (emu_ticks). Canary FFD_T157_CANARY=nostarter. t157e: the events, live. T185: and the four skills it gives to one PARTY (Darkness, Fan Dance,
# Fire Breath, Lullaby), from the other party's own learnt list.
env -u LD_PRELOAD python3 tools/t157_starters.py --write "$OUT" >"$OUT/t157.args.txt"
# (Milestone 222: one after another they passed the 30-minute limit beside a full pool (M221, M222): three lanes by the job's number, the same
#  cases -- a job's save (t157s_) and its two loads (t157l_ / t157o_) stay in one lane, in their order)
t157_cases() {  # t157_cases <folder> <the kinds> [<canary>]
local k
for k in 0 1 2; do t157_lane "$k" "$@" & done
wait
:
}
t157_lane() {  # t157_lane <0..2> <folder> <the kinds> [<canary>]
local lane=$1 d=$2 kinds=$3 can=${4-} n e a
mkdir -p "$OUT/$d"
while IFS='|' read -r n e a; do
    [[ $n == t157["$kinds"]_* ]] || continue
    ((${n##*_} % 3 == lane)) || continue
    local sd="$PWD/$OUT/$d/${n}_save"
    [[ $n == t157[lo]_* ]] && sd="$PWD/$OUT/$d/t157s_${n#t157?_}_save"
    [[ $n == t157[lo]_* ]] || rm -rf "${sd:?}"
    # shellcheck disable=SC2086
    (eval "export $e"; [[ -z $can || $n == t157s_* ]] || export FFD_T157_CANARY=$can
     export FFD_ORIGINAL= FFD_SAVE_DIR="$sd"
     if [[ $n == t157[lo]_* ]]; then run "$d/$n" 0 --mute --no-encounters --replay "$OUT/$n.txt"
     else
         [[ $n == t157s_* ]] || export FFD_BTL_TRACE="$OUT/$d/$n.btl"
         run "$d/$n" 0 --size 640x400 --mute --scene field --map 400 --pos 16,30 --no-encounters $a --replay "$OUT/$n.txt"
     fi) </dev/null
    [[ $n == t157[gbp]_* ]] && { env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_ticks.py orig/android/lib/arm64-v8a/libjniproxy.so \
        orig/android/assets/main.obb "$OUT/$d/$n.btl" >"$OUT/$d/emu_ticks_$n.log" 2>&1 </dev/null || true; }
done <"$OUT/t157.args.txt"
:
}
block t157
t_t157() {
t157_cases t157 gbpslo
env -u LD_PRELOAD python3 tools/t157_starters.py --check "$OUT/t157" || { echo "FAIL t157"; step_failed $LINENO; }
:
}
block t157_canary
t_t157_canary() {
t157_cases t157c gbpslo nostarter
env -u LD_PRELOAD python3 tools/t157_starters.py --check "$OUT/t157c" --expect-fail | env -u LD_PRELOAD tail -1 | env -u LD_PRELOAD grep "^caught" && echo "ok   t157 canary nostarter caught" || { echo "FAIL t157 canary"; step_failed $LINENO; }
:
}
block t157e
t_t157e() {
local d="$OUT/t157e"
rm -rf "${d:?}"; mkdir -p "$d"
run t157e_dump 0 --dump-events "$d/events.txt"
env -u LD_PRELOAD ASAN_OPTIONS=detect_leaks=0 python3 tools/t157_starters.py --events "$PWD/$BUILD/ffd" "$d/events.txt" "$d/on" | env -u LD_PRELOAD tee "$d/on.txt" | env -u LD_PRELOAD tail -8
[[ $(env -u LD_PRELOAD grep -c "^ok " "$d/on.txt") == 16 ]] && ! env -u LD_PRELOAD grep -q FAIL "$d/on.txt" || { echo "FAIL t157e"; step_failed $LINENO; }
:
}
# T158 (Milestone 218, found by STEP 6 (a)'s common events): Item -> Discard -> an item that may not be discarded (its +0x26 bit 8: all 41 of
# them) froze the menu when no question had been answered in it before: the verified ItemFunc waits for a question IsItemDelete never opens.
# Every one of them refused in one visit, by the Discard command and by Start's tab, the list alive after each, the menu closed at the end
# and the player walking. Canary FFD_T158_CANARY=wait (the original's wait).
block t158
t_t158() {
local c n t items="19 38 39 46 47 49 58 59 67 68 69 114 117 130 131 152 171 183 187 189 201 208 234 393 418 437 438 439 440 463 464 465 466 467 469 470 471 472 475 483 495" a=()
for n in $items; do a+=(--item "$n"); done
for c in cmd tab wait; do
    { echo "60 press menu"; echo "200 press confirm"; t=260
      if [[ $c == tab ]]; then echo "$t press confirm"; echo "$((t + 40)) press start"; else echo "$t press down"; echo "$((t + 40)) press confirm"; fi
      t=$((t + 80))
      for n in $(seq 1 41); do
          echo "$t press confirm"
          if ((n % 2)); then echo "$((t + 16)) press right"; else echo "$((t + 16)) press left"; echo "$((t + 28)) press down"; fi
          t=$((t + 44))
      done
      for n in 1 2 3; do echo "$t press cancel"; t=$((t + 60)); done
      echo "$t press down 30"; echo "$((t + 60)) quit"; } >"$OUT/t158_$c.txt"
    FFD_T158_CANARY=$c run "t158_$c" 0 --scene field --no-encounters --mute --map 400 --pos 16,20 "${a[@]}" --replay "$OUT/t158_$c.txt"
done
t158_ok() {
    [[ $(grep -c "^menu: a story item is not discarded" "$1") == 41 ]] && grep -q "^menu: close" "$1" && ! grep -q "left the bag" "$1" &&
        env -u LD_PRELOAD awk '/^menu: close/ { c = 1 } c && /^field: hero at/ { w = 1 } END { exit !w }' "$1"
}
for c in cmd tab; do
    t158_ok "$OUT/t158_$c.log" && echo "ok   t158 $c: 41 items refused one after the other, the menu left, the player walks" || { echo "FAIL t158 $c"; grep "^menu" "$OUT/t158_$c.log" | tail -4; step_failed $LINENO; }
done
if t158_ok "$OUT/t158_wait.log"; then echo "FAIL t158 canary wait not caught"; step_failed $LINENO; else echo "ok   t158 canary wait caught"; fi
:
}
# STEP 6 (a) (Milestone 218): the COMMON EVENTS (256..281) from hand-built starts, in every scenario, against the original tick by tick
# (tools/parity/common_events.py; tools/parity/common_items.txt holds its 1,264 starts: the whole list outside this script, ~7 min). Here every
# 60th (FAST: every 160th); canary FFD_FIELD_TICK_CANARY.
block common_events
t_common_events() {
local d="$OUT/common_events" every=60
rm -rf "${d:?}"; mkdir -p "$d/c"
[[ $FAST -eq 1 ]] && every=160
env -u LD_PRELOAD PYTHONPATH="$PYLIB" python3 tools/parity/common_events.py trace --ffd "$PWD/$BUILD/ffd" --out "$d" --every "$every" --jobs 4 --chunk 4 >"$d/log.txt" 2>&1 &&
    env -u LD_PRELOAD tail -1 "$d/log.txt" || { env -u LD_PRELOAD tail -3 "$d/log.txt"; env -u LD_PRELOAD awk '$3 > 0' "$d/report.txt" | cut -c1-300 | head -3; echo "FAIL common_events"; step_failed $LINENO; }
FFD_FIELD_TICK_CANARY=1 env -u LD_PRELOAD PYTHONPATH="$PYLIB" python3 tools/parity/common_events.py trace --ffd "$PWD/$BUILD/ffd" --out "$d/c" --every 700 --jobs 2 --chunk 1 >"$d/c.txt" 2>&1 &&
    { echo "FAIL common_events canary passed"; step_failed $LINENO; }
env -u LD_PRELOAD grep -qE "[1-9][0-9]* items with a difference" "$d/c.txt" && echo "ok   common_events canary caught" || { echo "FAIL common_events canary: wrong reason"; env -u LD_PRELOAD tail -2 "$d/c.txt"; step_failed $LINENO; }
:
}
# STEP 6 (b) (Milestone 218): THE PLAYTHROUGH's first minutes (tools/playthrough.py: a new game played on by the auto-player, pad only, in parts,
# each saved by the menu's Quick Save and gone on from by Resume; the long run is outside this script): the state after each load = the saved
# one, the first ticks after it = the original's (field and battle). Canaries: a story flag dropped / an item lost in the save.
block playthrough
t_playthrough() {
local d="$OUT/playthrough" c
rm -rf "${d:?}"; mkdir -p "$d"
env -u LD_PRELOAD PYTHONPATH="$PYLIB" python3 tools/playthrough.py --ffd "$PWD/$BUILD/ffd" --out "$d/on" --parts 2 --ticks 5400 --trace 500 || { echo "FAIL playthrough"; step_failed $LINENO; }
# (M219: the chain on disk -- every part begins with the state the one before it saved; a stretch of part 1 once more: the field and battle traces
# against the original; its pictures: block c1real)
env -u LD_PRELOAD python3 tools/playthrough.py --out "$d/on" --verify || { echo "FAIL playthrough --verify"; step_failed $LINENO; }
env -u LD_PRELOAD PYTHONPATH="$PYLIB" python3 tools/playthrough_samples.py --ffd "$PWD/$BUILD/ffd" --run "$d/on" --out "$d/samples" --parts 1 --ticks 420 --only trace ||
    { echo "FAIL playthrough samples"; step_failed $LINENO; }
for c in flag item; do
    mkdir -p "$d/$c"; cp -r "$d/on/save_before1" "$d/$c/save"; cp "$d/on/state_before1.txt" "$d/$c/auto_state.txt"; cp "$d/on/part0.log" "$d/$c/"  # (on from the first part's save)
    FFD_PLAY_CANARY=$c env -u LD_PRELOAD python3 tools/playthrough.py --ffd "$PWD/$BUILD/ffd" --out "$d/$c" --from 1 --parts 2 --ticks 600 >"$d/$c.txt" && { echo "FAIL playthrough canary $c passed"; step_failed $LINENO; }
    env -u LD_PRELOAD python3 tools/playthrough.py --out "$d/$c" --verify >"$d/$c.verify.txt" && { echo "FAIL playthrough --verify passed canary $c"; step_failed $LINENO; }
    env -u LD_PRELOAD grep -q "after the load is not the saved one" "$d/$c.txt" && echo "ok   playthrough canary $c caught" || { echo "FAIL playthrough canary $c: wrong reason"; env -u LD_PRELOAD tail -3 "$d/$c.txt"; step_failed $LINENO; }
done
:
}
# T164 (user 2026-12-22: "add 16:9 to pc as an option, borderless full-screen is still default"): Settings, Display, Screen Shape: 16:9 on a 21:9 and a
# 16:10 screen = a 16:9 screen's picture in the middle, black around it (tools/check_shape.py; town, battle, world map); canary: Full screen there -> fails.
block screen_shape
t_screen_shape() {
local d="$OUT/screen_shape" k n sz shape args
rm -rf "$d"; mkdir -p "$d"
env -u LD_PRELOAD gcc -O2 -shared -fPIC -o "$d/shot.so" tools/full_shot.c -ldl -lSDL2 -lGL
echo '200 quit' >"$d/r.txt"
shot() {  # shot <name> <size> <shape> args...
    local n=$1 sz=$2 shape=$3; shift 3
    mkdir -p "$d/$n"; echo "screen_shape = $shape" >"$d/$n/config.ini"
    env LD_PRELOAD="$PWD/$d/shot.so" SHOT_AT=150 SHOT_TO="$d/$n.ppm" FFD_PORT_ROWS=1 FFD_ORIGINAL= FFD_SAVE_DIR="$PWD/$d/$n" timeout 120 build/lang/ffd --size "$sz" --mute \
        --no-encounters --replay "$d/r.txt" "$@" >"$d/$n.log" 2>&1 || { echo "FAIL screen_shape $n: exit $?"; step_failed $LINENO; }
}
for k in town battle world; do
    case $k in town) args="--scene field --map 600" ;; battle) args="--scene field --battle 1 --party 0,1" ;; world) args="--scene field --map 1" ;; esac
    # shellcheck disable=SC2086
    { shot $k 1280x720 full $args; shot ${k}_219 1720x720 16:9 $args; shot ${k}_1610 1280x800 16:9 $args; }
    for n in 219 1610; do env -u LD_PRELOAD python3 tools/check_shape.py "$d/${k}_$n.ppm" "$d/$k.ppm" || { echo "FAIL screen_shape $k $n"; step_failed $LINENO; }; done
done
shot canary 1720x720 full --scene field --map 600
if env -u LD_PRELOAD python3 tools/check_shape.py "$d/canary.ppm" "$d/town.ppm" >/dev/null; then echo "FAIL screen_shape canary passed"; step_failed $LINENO; else echo "ok   screen_shape canary (full screen) caught"; fi
rm -f "$d"/*.ppm
:
}
# T165 (user 2026-12-22, a player's report): the prologue's small world map scene (0:101, 27 cells wide) on a 21:9 screen: no black beside the ground (it goes
# on past the map's sides, mirrored: FieldScene::DrawLayer); canary FFD_WEDGE_CANARY=1: the black wedges -> found.
block wide_ground
t_wide_ground() {
local d="$OUT/wide_ground" c t
rm -rf "$d"; mkdir -p "$d/0" "$d/1"
for c in 0 1; do
    { printf '%s\n' '340 press start' '408 press confirm'; for t in $(seq 1480 40 3440); do echo "$t press confirm"; done
      for t in 2213 2413 3213; do echo "$t screenshot $d/$c/$t.png"; done; echo '3460 quit'; } | env -u LD_PRELOAD sort -ns >"$d/$c.txt"
    env LD_PRELOAD= $([[ $c == 0 ]] || echo FFD_WEDGE_CANARY=1) FFD_ORIGINAL= FFD_SAVE_DIR="$PWD/$d/$c" timeout 300 build/lang/ffd --size 1720x720 --mute --replay "$d/$c.txt" >"$d/$c.log" 2>&1 ||
        { echo "FAIL wide_ground $c: exit $?"; step_failed $LINENO; }
done
black() { env -u LD_PRELOAD python3 -c 'import sys
from PIL import Image
print(max(sum(1 for p in Image.open(f).convert("L").crop((0, 200, 1720, 420)).tobytes() if p == 0) for f in sys.argv[1:]))' "$d/$1"/*.png; }
[[ $(black 0) -lt 200 ]] && echo "ok   wide_ground: no black beside the prologue's ground at 21:9" || { echo "FAIL wide_ground: $(black 0) black pixels"; step_failed $LINENO; }
[[ $(black 1) -gt 5000 ]] && echo "ok   wide_ground canary (the wedges) caught" || { echo "FAIL wide_ground canary passed"; step_failed $LINENO; }
# the flat maps: a forest (3:110) without black at 21:9, a room (7:302) and a castle (14:1002) the same with and without the fill, the mine (1:405) without its bricks
local m
for m in 3:110 7:302 14:1002 1:405; do for c in 0 1; do
    printf '%s\n' "100 screenshot $d/flat_${m/:/_}_$c.png" '104 quit' >"$d/f.txt"; mkdir -p "$d/f"
    env LD_PRELOAD= $([[ $c == 0 ]] || echo FFD_WEDGE_CANARY=1) FFD_ORIGINAL= FFD_SAVE_DIR="$PWD/$d/f" timeout 120 build/lang/ffd --size 1720x720 --scene field --chapter ${m%:*} --map ${m#*:} --party 0,1,2,3 --mute \
        --no-encounters --replay "$d/f.txt" >"$d/flat.log" 2>&1 || { echo "FAIL wide_ground $m: exit $?"; step_failed $LINENO; }
done; done
env -u LD_PRELOAD python3 - "$d" <<'PY' && echo "ok   wide_ground: forest filled, mine without bricks, room and castle untouched" || { echo "FAIL wide_ground: the flat maps"; step_failed $LINENO; }
import sys
from PIL import Image
im = lambda m, c: Image.open("%s/flat_%s_%d.png" % (sys.argv[1], m, c)).convert("RGB")
black = lambda i: i.convert("L").histogram()[0] / (i.width * i.height)
brick = lambda i: sum(1 for r, g, b in i.crop((0, 0, 200, 220)).getdata() if r > 150 and 40 < g < 100 and b < 60)
ok = im("7_302", 0).tobytes() == im("7_302", 1).tobytes() and im("14_1002", 0).tobytes() == im("14_1002", 1).tobytes()
ok = ok and black(im("3_110", 1)) > .1 and black(im("3_110", 0)) < .05 and brick(im("1_405", 1)) > 5000 and brick(im("1_405", 0)) < 100
print(ok, black(im("3_110", 0)), black(im("3_110", 1)), brick(im("1_405", 0)), brick(im("1_405", 1)))
sys.exit(not ok)
PY
}
# T166 (user 2026-12-22: "look for the barbara flashback"): a tint over the original's whole 640 x 384 screen (the flashback 1:1030 / 1031 / 1032) covers the whole view
# at 16:9 and 21:9 (EffectGfx::Cover; FFD_SCREEN_EFC_LOG); canary FFD_SCREEN_EFC_CANARY=1: it ends as a box -> found. Screenshots build/test/screen_effect_*.png.
block screen_effect
t_screen_effect() {
local k z n c
for k in 1030:1 1031:1 1032:6; do for z in 1280x720 1720x720; do
    n=screen_effect_${k%:*}_$z
    printf '%s\n' '150 press confirm' "220 screenshot build/test/$n.png" '240 quit' >"$OUT/$n.txt"
    for c in "" 1; do
        (export FFD_ORIGINAL= FFD_SCREEN_EFC_LOG=1; [[ -z $c ]] || export FFD_SCREEN_EFC_CANARY=1; run "$n${c:+_canary}" 0 --size $z --scene field --chapter 1 --map ${k%:*} --start-event ${k#*:} \
            --party 0,1,2,3 --mute --no-encounters --replay "$OUT/$n.txt")
    done
    if grep -q '^screen effect: .*: whole$' "$OUT/$n.log" && ! grep -q '^screen effect: .*: BOX$' "$OUT/$n.log"; then echo "ok   $n: the tint covers the view"; else echo "FAIL $n"; grep -m3 '^screen effect' "$OUT/$n.log"; step_failed $LINENO; fi
    if grep -q '^screen effect: .*: BOX$' "$OUT/${n}_canary.log"; then echo "ok   $n canary caught"; else echo "FAIL $n canary passed"; step_failed $LINENO; fi
done; done
}
# T167 (user 2026-12-22): no black square on any map: every cell of all 1,674 maps whose chips have nothing drawn is a known one (tools/empty_chips.py); canary.
block empty_chips
t_empty_chips() {
env -u LD_PRELOAD python3 tools/empty_chips.py "$OUT/empty_chips" --jobs 8 >"$OUT/empty_chips.check" && env -u LD_PRELOAD tail -1 "$OUT/empty_chips.check" || { cat "$OUT/empty_chips.check"; echo "FAIL empty_chips"; step_failed $LINENO; }
env -u LD_PRELOAD python3 tools/empty_chips.py "$OUT/empty_chips_canary" --canary >"$OUT/empty_chips_canary.check" && echo "ok   empty_chips canary found" || { echo "FAIL empty_chips canary passed"; step_failed $LINENO; }
}
# T152 (Milestone 213; the user 2026-12-22: "make it use the whole thing, like item menu"): the shop's lists show whole rows down to the
# window's bottom, 10 buying / 9 selling (ShopRows: the view words and the drawing; the rows below the sixth from the verified functions six
# rows on, field_menu_items.cpp ShopNextView), nothing below; scrolling to the end every item shown in order and the hand on the last
# (tools/check_t152.py over FFD_T152_LOG). Buying: the 15 spells of 10:305 event 3. Canaries FFD_T152_CANARY=lone (6 rows, a lone cell) and
# =old (6 / 7 rows) -> FAIL. Screenshots build/test/t152_{sell,buy}_{rest,end}.png.
block t152
t_t152() {
local c s n k items
items=$(for c in $(seq 2 28); do printf -- '--item %d ' "$c"; done)
for c in "" lone old; do
    for s in sell buy; do
        n=t152_$s${c:+_$c}
        k=$([[ $s == buy ]] && echo 13 || echo 11)  # (Down to the last row: 15 rows of one, 13 rows of two; one more wraps)
        { [[ $s == buy ]] || echo '40 press r'; echo "60 screenshot build/test/${n}_rest.png"; for k in $(seq 0 $k); do echo "$((70 + k * 8)) press down"; done
          [[ $s == buy ]] || echo '190 press right'; echo "210 screenshot build/test/${n}_end.png"; echo '220 quit'; } >"$OUT/$n.txt"
        # shellcheck disable=SC2086
        if [[ $s == sell ]]; then
            FFD_T152_LOG=1 FFD_T152_CANARY=$c run "$n" 0 --scene field --map 507 --start-event 2 --gil 500 --no-encounters $items --party 0 --mute --replay "$OUT/$n.txt"
        else
            FFD_T152_LOG=1 FFD_T152_CANARY=$c run "$n" 0 --scene field --chapter 10 --map 305 --start-event 3 --gil 500 --no-encounters --party 0 --mute --replay "$OUT/$n.txt"
        fi
        if [[ -z $c ]]; then
            env -u LD_PRELOAD python3 tools/check_t152.py "$OUT/$n.log" >"$OUT/$n.check" && env -u LD_PRELOAD tail -1 "$OUT/$n.check" ||
                { env -u LD_PRELOAD head -6 "$OUT/$n.check"; echo "FAIL $n"; step_failed $LINENO; }
        else
            env -u LD_PRELOAD python3 tools/check_t152.py "$OUT/$n.log" --expect-fail >"$OUT/$n.check" || { echo "FAIL t152 canary $c ($s) passed"; step_failed $LINENO; }
        fi
    done
done
:
}
# T168 (user 2026-12-23): the battle lists' arrows in the Item page and the shop's Buy / Sell where rows are hidden: down only at the top, both
# in the middle, up only at the end, none in a list that fits. Canary both: always drawn -> FAIL.
block t168
t_t168() {
local n c many got want
many=$(for c in $(seq 418 429) $(seq 2 27); do printf -- '--item %d:99 ' "$c"; done)
t168_downs() { local k; for k in $(seq 0 $(($2 - 1))); do echo "$(($1 + k * 8)) press down"; done; }
{ printf '%s\n' '40 press menu' '60 press confirm' '80 press confirm' '100 press confirm'; t168_downs 130 17; echo '290 quit'; } >"$OUT/t168_item.txt"
{ t168_downs 70 14; echo '200 quit'; } >"$OUT/t168_buy.txt"
{ echo '40 press r'; t168_downs 70 17; echo '230 quit'; } >"$OUT/t168_sell.txt"
sed '/press down/d' "$OUT/t168_item.txt" >"$OUT/t168_few.txt"
for c in "" both; do for n in item few buy sell; do
    # shellcheck disable=SC2086
    case $n in
    item) FFD_T168_LOG=1 FFD_T168_CANARY=$c run "t168_$n${c:+_$c}" 0 --scene field --no-encounters --mute --party 0,6 $many --replay "$OUT/t168_$n.txt" ;;
    few) FFD_T168_LOG=1 FFD_T168_CANARY=$c run "t168_$n${c:+_$c}" 0 --scene field --no-encounters --mute --party 0,6 --item 420:2 --replay "$OUT/t168_$n.txt" ;;
    buy) FFD_T168_LOG=1 FFD_T168_CANARY=$c run "t168_$n${c:+_$c}" 0 --scene field --chapter 10 --map 305 --start-event 3 --gil 500 --no-encounters --party 0 --mute --replay "$OUT/t168_$n.txt" ;;
    sell) FFD_T168_LOG=1 FFD_T168_CANARY=$c run "t168_$n${c:+_$c}" 0 --scene field --map 507 --start-event 2 --gil 500 --no-encounters $many --party 0 --mute --replay "$OUT/t168_$n.txt" ;;
    esac
    got=$(grep '^t168' "$OUT/t168_$n${c:+_$c}.log" | cut -d' ' -f2-5 | uniq | tr '\n' ';' || true)
    want='up 0 down 1;up 1 down 1;up 1 down 0;'; [[ $n == few ]] && want=
    if [[ -z $c ]]; then [[ $got == "$want" ]] && echo "ok   t168 $n: ${got:-no arrows}" || { echo "FAIL t168 $n: $got"; step_failed $LINENO; }
    elif [[ $n != few && $got == "$want" ]]; then echo "FAIL t168 canary $c ($n) passed"; step_failed $LINENO; fi
done; done
:
}

# T169 (user 2026-12-23): the story's message window in a battle begins where the battlefield ends: no black row between them, at four screen sizes.
# Canary: T29's FFD_ROW_CANARY=band (the window's old top) must show black rows.
block t169
t_t169() {
local c z
for c in "" band; do for z in 640x384 1920x1080 2560x1600 2560x1080; do
    FFD_ROW_CANARY=$c run "t169_$z${c:+_$c}" 0 --size "$z" --scene field --chapter 3 --map 101 --pos 35,30 --battle 62 --mute --auto-quit 420 --screenshot "$OUT/t169_$z${c:+_$c}.png"
    grep -q '^battle: script message 180' "$OUT/t169_$z${c:+_$c}.log" || { echo "FAIL t169 $z: no message"; step_failed $LINENO; }
    if env -u LD_PRELOAD python3 -I - "$OUT/t169_$z${c:+_$c}.png" <<'PY'
import sys
from PIL import Image
im = Image.open(sys.argv[1]).convert('RGB'); w, h = im.size
black = [y for y in range(h * 6 // 10, h * 8 // 10) if max(v for _, v in im.crop((0, y, w, y + 1)).getextrema()) < 12]
frame = [y for y in range(h * 6 // 10, h * 8 // 10) if min(im.getpixel((w // 2, y))) > 230]
print('t169:', w, h, len(black), 'black rows, frame at', frame[:1]); sys.exit(1 if black or not frame else 0)
PY
    then [[ -z $c ]] || { echo "FAIL t169 canary band ($z) passed"; step_failed $LINENO; }
    else [[ -n $c ]] || { echo "FAIL t169 $z: a black bar over the message window"; step_failed $LINENO; }; fi
done; done
:
}

# T171 (user 2026-12-23): a status mark of several pieces: each piece stands from the mark's own place (blind showed a second pair of glasses beside the head; also paralysis,
# poison, toxicity), and blind is i-mode's one pair, its two frames at (-16, -10) from the figure's middle (i-mode's -6, 4 higher: the user's choice). Canary: FFD_T171_CANARY=1 (as before) must fail.
block t171
t_t171() {
local c
for c in "" 1; do
    printf '%s\n' "200 screenshot $OUT/t171${c}_a.png" "206 screenshot $OUT/t171${c}_b.png" "240 quit" >"$OUT/t171$c.rep"
    if [[ -n $c ]]; then export FFD_T171_CANARY=1; fi
    run "t171$c" 0 --size 640x384 --scene field --battle 1 --party 0 --member-word 0:0x120:4 --mute --replay "$OUT/t171$c.rep"
    unset FFD_T171_CANARY
    # (the glasses' own dark colours, right of the enemies: their box in both frames)
    if env -u LD_PRELOAD python3 - "$OUT/t171$c" <<'PY'
import sys
import numpy as np
from PIL import Image
g = np.array(Image.open('assets/imode/gladiators_hall_v1.7.0/btl_system.png').convert('RGBA')).astype(int)
bad = 0; seen = set()
for f in 'ab':
    a = np.array(Image.open(sys.argv[1] + '_' + f + '.png').convert('RGB')).astype(int)[::2, ::2]
    hits = []
    for n, y0 in ((0, 2), (1, 10)):
        q = g[y0:y0 + 6, 2:14]; m = q[..., 3] > 0
        hits += [(n, x, y) for y in range(20, 70) for x in range(230, 300) if (a[y:y + 6, x:x + 12][m] == q[m][:, :3]).all()]
    print('t171:', f, hits); seen |= {h[0] for h in hits}
    bad += len(hits) != 1 or hits[0][1:] != (256, 35)
sys.exit(1 if bad else 0)
PY
    then [[ -z $c ]] || { echo "FAIL t171 canary passed"; step_failed $LINENO; }
    else [[ -n $c ]] || { echo "FAIL t171: not one pair of glasses at its place"; step_failed $LINENO; }; fi
done
:
}

# T173 (user 2026-12-23): Cid beside Argy (6:120, 6:123) was not seen: his i-mode sheet has the walking rows only (80 x 72). Drawn from his own cell (0, 48) now.
# Canary: FFD_ART_CANARY=short (the region at the pictures' ratio, as before).
block t173
t_t173() {
local b c
for b in 120 123; do for c in "" short; do
    FFD_ART_CANARY=$c FFD_ART_LOG="$OUT/t173_$b$c.art" run "t173_$b$c" 0 --size 640x384 --scene field --chapter 6 --battle "$b" --party 0,1 --mute --auto-quit 120
    if grep -q '^fldchr66_0 z11_066.png .* : 16.00,48.00,' "$OUT/t173_$b$c.art"; then [[ -z $c ]] || { echo "FAIL t173 canary ($b) passed"; step_failed $LINENO; }
    else [[ -n $c ]] || { echo "FAIL t173 $b: Cid is not drawn from his sheet"; step_failed $LINENO; }; fi
done; done
:
}

# T174 (user 2026-12-23: "Anything else like this? Can you search?"): no picture of a battle is blank where the original's is not (check_blank.py). The fights with enemies
# drawn as persons (every kind of sheet; all 1,853 fights of all scenarios were scanned once: Cid and the Devoted Wife). Canary: FFD_ART_CANARY=short.
block t174
t_t174() {
local b c n
run t174_src 0 --mute --dump-art-sources "$OUT/t174.tsv"
for c in "" short; do n=
    for b in 0:150 1:65 6:120 6:122 6:123 8:154 10:34 11:225 12:13; do
        FFD_ART_CANARY=$c FFD_ART_LOG="$OUT/t174_${b/:/_}$c.art" run "t174_${b/:/_}$c" 0 --size 640x384 --scene field --chapter "${b%:*}" --battle "${b#*:}" --party 0 --mute --auto-quit 60
        n+=" $OUT/t174_${b/:/_}$c.art"
    done
    # shellcheck disable=SC2086
    if env -u LD_PRELOAD PYTHONPATH="$PYLIB" python3 tools/imode_art/check_blank.py "$OUT/t174.tsv" $n; then [[ -z $c ]] || { echo "FAIL t174 canary passed"; step_failed $LINENO; }
    else [[ -n $c ]] || { echo "FAIL t174: a blank picture"; step_failed $LINENO; }; fi
done
:
}

# T175 (2026-12-23): a click on the settings page hits what it points at on wide windows too (the page's margin was taken off twice: a click on a tab did nothing).
block t175
t_t175() {
local z
for z in "1280x720 600 105 600 285" "640x384 230 18 200 140"; do
    # shellcheck disable=SC2086
    set -- $z
    printf '%s\n' '40 press menu' '90 press down' '100 press down' '110 press down' '120 press down' '130 press down' '150 press confirm' "200 touch down $2 $3" "204 touch up $2 $3" '240 quit' >"$OUT/t175_$1.txt"
    run "t175_$1" 0 --size "$1" --scene field --map 400 --pos 16,30 --no-encounters --mute --replay "$OUT/t175_$1.txt"
    [[ $1 != 1280x720 ]] || { grep -q '^config: tab Display' "$OUT/t175_$1.log" || { echo "FAIL t175 $1: the click on Display missed"; step_failed $LINENO; }; }
    [[ $1 != 640x384 ]] || { grep -q '^config: tab ' "$OUT/t175_$1.log" || { echo "FAIL t175 $1: the click on a tab missed"; step_failed $LINENO; }; }
done
:
}

# T176 (user 2026-12-24, from a mock-up): Android's see-through corner panel (Coins, FP, the race's start lights, the banner of 11:2117) as i-mode windows. The counters have
# room for the most the events allow (999999, 99999): one width for every number. Canary: FFD_PANEL_CANARY=1 (Android's panel).
block t176
t_t176() {
local n c
printf '%s\n' "200 press confirm" "260 press confirm" "305 quit" >"$OUT/t176_fp.txt"
{ for n in $(seq 200 30 740); do echo "$n press confirm"; done; echo "765 quit"; } >"$OUT/t176_long.txt"
t176() { FFD_PANEL_LOG=1 run "t176_$1" 0 --mute --no-encounters --scene field "${@:2}"; }
t176 most --size 2400x1080 --chapter 7 --map 320 --pos 12,6 --var 1:40=5000000 --auto-quit 120
t176 few --size 640x384 --chapter 7 --map 320 --pos 12,6 --var 1:40=7 --auto-quit 120
t176 fp --size 1280x800 --chapter 10 --map 302 --start-event 4 --replay "$OUT/t176_fp.txt"
t176 lights --size 1280x800 --chapter 7 --map 360 --start-event 7 --replay "$OUT/t176_long.txt"
t176 banner --size 1280x800 --chapter 11 --map 2117 --start-event 9 --replay "$OUT/t176_long.txt"
FFD_PANEL_CANARY=1 t176 canary --size 640x384 --chapter 7 --map 320 --pos 12,6 --auto-quit 120
for c in 'most|counter x 8 w 196 "Coins: 999999"' 'few|counter x 8 w 196 "Coins: 7"' 'fp|counter x 8 w 134 "0 FP"' 'lights|lights x 68 w 152 ""' 'banner|banner x 0 w 640 "D Ability!"'; do
    n=$(grep '^panel:' "$OUT/t176_${c%%|*}.log" | head -1 || true)
    [[ $n == "panel: ${c#*|}" ]] && echo "ok   t176 ${c%%|*}: ${c#*|}" || { echo "FAIL t176 ${c%%|*}: ${n:-no window}"; step_failed $LINENO; }
done
grep -q '^panel:' "$OUT/t176_canary.log" && { echo "FAIL t176 canary"; step_failed $LINENO; }
:
}

# T177 (user 2026-12-24): a chara in half see-through grass or water stays whole up to the view's edges. DrawCharaAt's mode-1 scissor ends with the
# original's 384-row screen; round the look chara it cut the whole part of a chara that only the port's taller view shows (0:800's chocobo 9 cells over
# the hero, 1920x1080: 432 rows). Every chara frame there has both passes, the full one over the half one (check_t64.py). Canary: FFD_T177_CANARY=1.
block t177
t_t177() {
local c n
t177() { FFD_T64_LOG="$OUT/t177_$1.t64" run "t177_$1" 0 --mute --no-encounters --scene field --chapter 0 --map 800 --pos 22,22 --size 1920x1080 --auto-quit 60; }
t177 new
FFD_T177_CANARY=1 t177 canary
for c in new canary; do
    n=$(awk '$1 == "C" { k = $2 " " $3; if ($4 < 0.9) h[k]; else f[k] } END { for (k in h) { t++; if (!(k in f)) b++ } print t + 0, b + 0 }' "$OUT/t177_$c.t64")
    echo "t177 $c: charas with see-through legs, of them without a body: $n"
    [[ ${n% *} -ge 30 ]] || { echo "FAIL t177 $c: too few frames"; step_failed $LINENO; }
    if [[ $c == new ]]; then [[ ${n#* } == 0 ]] || { echo "FAIL t177: a body is missing"; step_failed $LINENO; }
    else [[ ${n#* } != 0 ]] || { echo "FAIL t177 canary"; step_failed $LINENO; }; fi
done
:
}

# T178 (user 2026-12-24): THE BIG PICTURES OF THE 3D MAPS (the crashed airship 130 on 1:1, the tree 10 on 3:1) stay until nothing of them can show: the
# billboards' margin was a person's (64 px at the sides, 96 under the view). FFD_SPRITE_LOG: a second chara beside the hero is drawn at each place.
# Canary: FFD_T178_CANARY=1 (the old margin): none of them.
block t178
t_t178() {
local c n k
t178() { FFD_SPRITE_LOG="$OUT/t178_$1.spr" run "t178_$1" 0 --mute --no-encounters --scene field --size 1920x1080 --auto-quit 40 "${@:2}"; }
t178 wreck_under --chapter 1 --map 1 --pos 77,18
t178 wreck_side --chapter 1 --map 1 --pos 87,24
t178 tree_under --chapter 3 --map 1 --pos 66,40
FFD_T178_CANARY=1 t178 canary_wreck_under --chapter 1 --map 1 --pos 77,18
FFD_T178_CANARY=1 t178 canary_wreck_side --chapter 1 --map 1 --pos 87,24
FFD_T178_CANARY=1 t178 canary_tree_under --chapter 3 --map 1 --pos 66,40
for c in wreck_under wreck_side tree_under; do
    n=$(awk '$1 == "Q" && $3 != 0 { s[$3] } END { print length(s) }' "$OUT/t178_$c.spr") k=$(awk '$1 == "Q" && $3 != 0 { s[$3] } END { print length(s) }' "$OUT/t178_canary_$c.spr")
    [[ $n -gt $k ]] && echo "ok   t178 $c: $n drawn beside the hero, with the old margin $k" || { echo "FAIL t178 $c: $n, with the old margin $k"; step_failed $LINENO; }
done
:
}

# T179 (user 2026-12-24): NO STRIP OF THE MINI MAP AS A BATTLE STARTS. The original's DrawEncountEffect zooms the map alone; the port's capture had the mini
# map in it. A random battle on the world map 1:1: its zoomed frames equal those of the same run with the mini map set to Off. Canary: FFD_T179_CANARY=1.
{ for n in $(seq 0 7); do echo "$((60 + n * 120)) press right 55"; echo "$((120 + n * 120)) press left 55"; done
  for n in 812 816 820 824 828; do echo "$n screenshot @$n.png"; done; echo '840 quit'; } | env -u LD_PRELOAD sort -s -n -k1,1 >"$OUT/t179.txt"
block t179
t_t179() {
local c n d="$OUT/t179" same=0 differ=0
rm -rf "$d"; mkdir -p "$d"/{on,off,canary}
printf 'minimap = off\n' >"$d/off/config.ini"
t179() { sed "s#@#$d/$1/#" "$OUT/t179.txt" >"$d/$1.txt"; FFD_SAVE_DIR="$PWD/$d/$1" run "t179_$1" 0 --mute --scene field --chapter 1 --map 1 --pos 85,34 --size 1920x1080 --replay "$d/$1.txt"; }
t179 on; t179 off
FFD_T179_CANARY=1 t179 canary
grep -q 'encounter effect 3' "$OUT/t179_on.log" || { echo "FAIL t179: no battle on the way"; step_failed $LINENO; }
for n in 812 816 820 824 828; do
    cmp -s "$d/on/$n.png" "$d/off/$n.png" && same=$((same + 1)) || { echo "FAIL t179: frame $n is not the map alone"; step_failed $LINENO; }
    cmp -s "$d/canary/$n.png" "$d/off/$n.png" || differ=$((differ + 1))
done
echo "t179: $same of 5 zoomed frames without the mini map; with it caught (canary) $differ differ"
[[ $differ == 5 ]] || { echo "FAIL t179 canary"; step_failed $LINENO; }
:
}
# T180 (user 2026-12-24, a boss's death at 21:9): A BATTLE'S FLASHES FILL THE WHOLE VIEW. Chosen effects in a real battle (FFD_BTL_EFFECT_AT) at 16:9, 21:9 and
# 32:9: every fill as large as the original's screen reaches all four sides (FFD_SCREEN_EFC_LOG); the fire tint (4:188, 5:3: a gradient picture) and the wall of
# flames (4:111) have no edge inside the view (check_flash_edges.py). Canary FFD_SCREEN_EFC_CANARY=1: boxes, edges.
block battle_flash
t_battle_flash() {
local e n z c d="$OUT/battle_flash"
rm -rf "$d"; mkdir -p "$d"
flash() { FFD_ORIGINAL= FFD_SCREEN_EFC_LOG=1 FFD_BTL_EFFECT_AT="150@$1" run "$2" 0 --size $3 --scene field --battle 1 --party 0,1,2,3 --mute --replay "$d/$4.txt"; }
echo '620 quit' >"$d/fill.txt"
for e in 6:48 4:195:p 4:195:m 4:195:e 1:72 1:79 1:85 4:92 4:232 6:14 6:21 6:27 6:38 6:44 6:45 6:53 7:71; do for z in 1720x720 1280x720 2560x720; do
    [[ $z != 1720x720 && $e != 6:48 && $e != 6:27 ]] && continue
    n=battle_flash_${e//:/_}_$z
    flash $e $n $z fill
    grep -q '^battle flash: .*: whole$' "$OUT/$n.log" && ! grep -q '^battle flash: .*: BOX$' "$OUT/$n.log" && echo "ok   $n" || { echo "FAIL $n"; grep -m2 '^battle flash' "$OUT/$n.log"; step_failed $LINENO; }
done; done
FFD_SCREEN_EFC_CANARY=1 flash 4:195:p battle_flash_canary_party 1720x720 fill  # (Gaia's Wrath by a member, the user's second picture: the tint moved right with the party)
grep -q '^battle flash: .*: BOX$' "$OUT/battle_flash_canary_party.log" && echo "ok   battle_flash canary (party) caught" || { echo "FAIL battle_flash canary (party) passed"; step_failed $LINENO; }
FFD_SCREEN_EFC_CANARY=1 flash 6:48 battle_flash_canary 1720x720 fill
grep -q '^battle flash: .*: BOX$' "$OUT/battle_flash_canary.log" && echo "ok   battle_flash canary caught" || { echo "FAIL battle_flash canary passed"; step_failed $LINENO; }
for e in 4:188 5:3 4:111; do for c in "" 1; do
    n=wall_${e/:/_}${c:+_canary}
    { for z in 350 370 390 406 420; do echo "$z screenshot $d/${n}_$z.png"; done; echo '440 quit'; } >"$d/$n.txt"
    (export LC_ALL=C; [[ -z $c ]] || export FFD_SCREEN_EFC_CANARY=1; flash $e battle_flash_$n 1720x720 $n)
    if env -u LD_PRELOAD python3 tools/check_flash_edges.py "$d/$n"_{350,370,390,406,420}.png >"$d/$n.check"; then [[ -z $c ]]; else [[ -n $c ]] && grep -q '^box: ' "$d/$n.check"; fi &&
        echo "ok   battle_flash $n" || { echo "FAIL battle_flash $n"; cat "$d/$n.check"; step_failed $LINENO; }
done; done
:
}
# T184 (user 2026-12-24): A LONG BEAM STAYS WITH ITS CASTER with the party on the right (T36) and runs off a wide view. The nine effects with efcimg2_20's beam at
# 16:9, 21:9 and 32:9 (FFD_BEAM_LOG; tools/check_beams.py). Canary FFD_BEAM_CANARY=1: the piece moved whole by its centre.
block beams
t_beams() {
local e z k n d="$OUT/beams"
rm -rf "$d"; mkdir -p "$d"
echo '700 quit' >"$d/r.txt"
for e in 5:17:p 4:191:e 1:42:p 1:50:p 4:63:e 4:189:e 4:210:e 4:224:e 5:11:p; do for z in 1280x720 1720x720 2560x720; do for k in "" 1; do
    [[ -n $k && ( $z != 1720x720 || ( $e != 5:17:p && $e != 4:191:e && $e != 1:42:p ) ) ]] && continue
    n=beams_${e//:/_}_$z${k:+_canary}
    (export FFD_ORIGINAL= FFD_BEAM_LOG=1 FFD_BTL_EFFECT_AT="150@$e"; [[ -z $k ]] || export FFD_BEAM_CANARY=1
        run "$n" 0 --size $z --scene field --battle 1 --party 0,1,2,3 --mute --replay "$d/r.txt")
    if env -u LD_PRELOAD python3 tools/check_beams.py "$OUT/$n.log" >"$d/$n.check"; then [[ -z $k ]]; else [[ -n $k ]] && grep -q '^BAD' "$d/$n.check"; fi &&
        echo "ok   $n" || { echo "FAIL $n"; cat "$d/$n.check"; step_failed $LINENO; }
done; done; done
:
}
# T180's cutscenes: an event's EFFECT line run alone on its own map (FFD_FIELD_EFFECT_AT) at 16:9 and 21:9: the sun's flash centred on a chara (6:27, 14:1), the flashback
# (6:38, 1:1000) and the water's tint (6:53, 4:209) reach all sides; the clouds (6:47, 10:100) have no edge inside the view. Canary FFD_SCREEN_EFC_CANARY=1.
block field_flash
t_field_flash() {
local e l c m z n k d="$OUT/field_flash"
mkdir -p "$d"
while read -r e c m l; do for z in 1720x720 1280x720; do for k in "" 1; do
    n=${e}_$z${k:+_canary}
    printf '%s\n' "160 screenshot $d/${n}_160.png" "212 screenshot $d/${n}_212.png" '230 quit' >"$d/$n.txt"
    (export FFD_ORIGINAL= FFD_SCREEN_EFC_LOG=1 FFD_FIELD_EFFECT_AT="70@$l"; [[ -z $k ]] || export FFD_SCREEN_EFC_CANARY=1
        run "field_flash_$n" 0 --size $z --scene field --chapter $c --map $m --party 0,1,2,3 --mute --no-encounters --replay "$d/$n.txt")
    if [[ $e == clouds ]]; then
        if env -u LD_PRELOAD python3 tools/check_flash_edges.py "$d/$n"_{160,212}.png >"$d/$n.check"; then [[ -z $k ]]; else [[ -n $k ]] && grep -q '^box: ' "$d/$n.check"; fi
    elif [[ -z $k ]]; then grep -q '^screen effect: .*: whole$' "$OUT/field_flash_$n.log" && ! grep -q '^screen effect: .*: BOX$' "$OUT/field_flash_$n.log"
    else grep -q '^screen effect: .*: BOX$' "$OUT/field_flash_$n.log"; fi && echo "ok   field_flash $n" || { echo "FAIL field_flash $n"; step_failed $LINENO; }
done; done; done <<'LINES'
sun 14 1 061b01070000000a000000000a00000c
flashback 1 1000 06260104000200000000020000000004
water 4 209 06350107000200000000020000000004
clouds 10 100 062f010700020000000002000000000c
LINES
:
}
# T181 (user 2026-12-24): THE STAFF ROLL AND THE OPEN MAPS ON WIDE VIEWS. (a) the names of the pages with two columns or long lines stand whole in the dark half, no line
# touching another, the scene or the side, at 16:9, 21:9, 16:10 and the original's size (check_staff.py); (b) the dark half reaches the view's side (14:1411) and nine maps
# have no bar at a side; canary FFD_STAFF_CANARY=1 / FFD_WEDGE_CANARY=1: found.
block staff_roll
t_staff_roll() {
local p z c m d="$OUT/staff_roll"
mkdir -p "$d"
for p in 1411 1421 1430 1434 1435 1437 1439 1440 1441; do for z in 1280x720 1720x720 1280x800 960x576; do
    printf '%s\n' "200 screenshot $d/${p}_$z.png" '400 quit' >"$d/$p.txt.$z"
    FFD_ORIGINAL= FFD_STAFF_LOG=1 run "staff_${p}_$z" 0 --size $z --scene field --chapter 14 --map $p --mute --no-encounters --replay "$d/$p.txt.$z"
done; done
env -u LD_PRELOAD python3 tools/check_staff.py "$OUT"/staff_14??_*x*.log && echo "ok   staff_roll: the names" || { echo "FAIL staff_roll: the names"; step_failed $LINENO; }
printf '%s\n' "200 screenshot $d/1411_canary.png" '400 quit' >"$d/canary.txt"
FFD_ORIGINAL= FFD_STAFF_LOG=1 FFD_STAFF_CANARY=1 run staff_canary 0 --size 1720x720 --scene field --chapter 14 --map 1411 --mute --no-encounters --replay "$d/canary.txt"
if env -u LD_PRELOAD python3 tools/check_staff.py "$OUT/staff_canary.log" >/dev/null; then echo "FAIL staff_roll canary passed"; step_failed $LINENO; else echo "ok   staff_roll canary caught"; fi
for m in 0:200 0:400 0:1400 5:813 6:1200 6:2009 14:1300 6:1601 6:2011; do for c in "" 1; do
    printf '%s\n' "90 screenshot $d/map_${m/:/_}$c.png" '94 quit' >"$d/m.txt"
    (export FFD_ORIGINAL=; [[ -z $c ]] || export FFD_WEDGE_CANARY=1; run "staff_map_${m/:/_}$c" 0 --size 1720x720 --scene field --chapter ${m%:*} --map ${m#*:} --mute --no-encounters --replay "$d/m.txt")
done; done
env -u LD_PRELOAD python3 - "$d" <<'PY' && echo "ok   staff_roll: no bar beside the open maps, the dark half to the side" || { echo "FAIL staff_roll: a bar"; step_failed $LINENO; }
import sys
import numpy as np
from PIL import Image
d = sys.argv[1]
def bar(f):  # the plain columns at the two sides
    a = np.asarray(Image.open(f).convert("RGB")).astype(int); out = []
    for b in (a, a[:, ::-1]):
        n = 0
        while n < 800 and (np.abs(b[:, n] - b[360, 0]).sum(-1) <= 6).all(): n += 1
        out.append(n)
    return max(out)
maps = ["0_200", "0_400", "0_1400", "5_813", "6_1200", "6_2009", "14_1300", "6_1601", "6_2011"]
now, was = [bar("%s/map_%s.png" % (d, m)) for m in maps], [bar("%s/map_%s1.png" % (d, m)) for m in maps]
p, c = (np.asarray(Image.open("%s/1411_%s.png" % (d, n)).convert("RGB")).astype(int) for n in ("1720x720", "canary"))
half = [int(np.abs(i[:, -4] - i[:, 1000]).sum()) for i in (p, c)]
print("bars now", now, "without the fill", was, "the half's far side", half)
sys.exit(not (max(now) < 6 and sum(w >= 6 for w in was) >= 7 and half[0] == 0 and half[1] > 0))
PY
}
# T183 (user 2026-12-24): RANDOM ENCOUNTERS "HALF": the steps to the first random battle over the same 24 walks (FFD_RAND_SEED) On and Half: 1.6 to 2.4 times as many.
block t183
t_t183() {
local r i d="$OUT/t183"
mkdir -p "$d"
python3 -c 'f = 30
while f < 9000:
    for d in ("right", "left"): print(f, "press", d, 300); f += 310
print("9100 quit")' >"$d/walk.txt"
for r in on half; do mkdir -p "$d/$r"; echo "random_encounters = $r" >"$d/$r/config.ini"; done
for i in $(seq 1 24); do for r in on half; do
    LD_PRELOAD= FFD_LOG_FULL=1 FFD_ORIGINAL= FFD_RAND_SEED=$((i * 7919 + 13)) FFD_SAVE_DIR="$PWD/$d/$r" timeout 200 build/lang/ffd --size 640x384 --scene field --chapter 1 --map 1 --pos 85,34 --mute \
        --auto-quit 9000 --replay "$d/walk.txt" >"$OUT/t183_${r}_$i.log" 2>&1 &
done; ((i % 4)) || wait; done
wait
env -u LD_PRELOAD python3 - "$OUT" <<'PY' && echo "ok   t183: Half" || { echo "FAIL t183: Half"; step_failed $LINENO; }
import sys
n = {}
for r in ("on", "half"):
    t = [open("%s/t183_%s_%d.log" % (sys.argv[1], r, i), errors="replace").read() for i in range(1, 25)]
    n[r] = [x.split("encounter group")[0].count("field: hero at") for x in t]
    print(r, sum("encounter group" in x for x in t), "of 24 walks met a battle,", sum(n[r]), "steps")
sys.exit(not (1.6 <= sum(n["half"]) / sum(n["on"]) <= 2.4 and all("encounter group" in x for x in t)))
PY
}
# M202, T142 (URGENT, the user's own route): A pressed while walking onto the airship took the party onto its deck (map 500): T47's kept A
# was fed at the cell's end as the original's confirm, which the airship's own event takes as "go inside". Now on a vehicle cell (button 0
# set, or a vehicle chara shown on the player's cell) the kept A goes to T125's vehicle key A (= Embark / Disembark; B stays the only way
# inside). (a) the user's quick save (tools/fixtures/t142_user_save.bin, the World of Dusk, map 1 at 127,157, the airship at 129,153;
# always_dash = 1): take-off (button 0 tapped, no map 500), at 60 and 240 Hz, emu_fieldtick 0 mismatches; canary FFD_T142_CANARY=1 (the
# old feed) -> map 500. (b) scenario 11's three vehicles (chocobo record 0 = vars 1:5..7, airship 1:8..10, black chocobo 1:11..13 on the
# exit cell 222,66): stepped off and walked back onto from the right and from below with A during the step -> one Embark tap each, never
# inside, emu_fieldtick 0 (FFD_ORIGINAL=1 + FFD_TALK_WALKING + FFD_VEHICLE_KEYS: the two features alone). (c) A while moving ON a ride
# (the chocobo): kept and = Disembark when the ride stops (T125's keep; T87's "A = the button").
block t142
t_t142() {
local d r v dir off f
printf '%s\n' '340 press start' '400 press confirm' '460 press up' '470 press confirm' '500 press confirm' '600 press right 36' '700 press up 80' \
    '840 press up 4' '842 press confirm' '1000 screenshot build/test/t142_user.png' '1300 quit' >"$OUT/t142_user.txt"
env -u LD_PRELOAD awk '{ if ($2 == "press") printf "%d press %s %d\n", $1 * 4, $3, ($4 == "" ? 2 : $4) * 4; else if ($2 == "quit") print $1 * 4, "quit"; else print $1 * 4, $2, $3 }' \
    "$OUT/t142_user.txt" | sed 's/t142_user.png/t142_user_240.png/' >"$OUT/t142_user_240.txt"
for f in user user_240 canary; do
    d="$OUT/t142_${f}_save"; rm -rf "$d"; mkdir -p "$d"; cp tools/fixtures/t142_user_save.bin "$d/save.bin"
    printf 'always_dash = 1\nkeep_settings_on_load = 0\n' >"$d/config.ini"
    local hz=() rp="$OUT/t142_user.txt" c=""
    [[ $f == user_240 ]] && hz=(--render-hz 240) && rp="$OUT/t142_user_240.txt"
    [[ $f == canary ]] && c=1
    FFD_ORIGINAL= FFD_VEHICLE_KEYS=1 FFD_T142_CANARY=$c FFD_FIELD_TRACE="$OUT/t142_$f.ft" FFD_SAVE_DIR="$PWD/$d" run "t142_$f" 0 --mute "${hz[@]}" --replay "$rp"
    grep -q "^field: loaded quick save: map 1 (127,157)" "$OUT/t142_$f.log" || { echo "FAIL t142_$f: the user's quick save not resumed"; step_failed $LINENO; }
done
for f in user user_240; do
    if grep -q "^field: SetMapChange map 500" "$OUT/t142_$f.log" || ! grep -q "^field: T47 A at the cell's end (129,153) on a vehicle cell" "$OUT/t142_$f.log" ||
        ! grep -q "^field: script button 0 pressed (A)" "$OUT/t142_$f.log"; then echo "FAIL t142_$f: not the take-off (deck / no tap)"; step_failed $LINENO
    else echo "ok   t142_$f: A while stepping onto the airship = Embark, no deck"; fi
done
grep -q "^field: SetMapChange map 500" "$OUT/t142_canary.log" && echo "ok   t142 canary (the old feed) caught: map 500" ||
    { echo "FAIL t142 canary not caught"; step_failed $LINENO; }
env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_fieldtick.py \
    orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/t142_user.ft" >"$OUT/emu_t142_user.log" 2>&1
grep -qE "^emu_fieldtick: [0-9]+ ticks, [0-9]+ map loads, 0 state mismatches, 0 count mismatches, 0 record mismatches$" "$OUT/emu_t142_user.log" ||
    { echo "FAIL emu_fieldtick t142_user"; grep MISMATCH "$OUT/emu_t142_user.log" | head -3 | cut -c1-300; step_failed $LINENO; }
for r in 1 2 3; do
    for dir in left up; do
        v=$((3 * r + 2)); off=right; [[ $dir == up ]] && off=down
        f="t142_v${r}_$dir"
        printf '%s\n' '40 press down 20' "300 press $off 12" "400 press $dir 8" '404 press confirm' '760 quit' >"$OUT/$f.txt"
        FFD_ORIGINAL=1 FFD_TALK_WALKING=1 FFD_VEHICLE_KEYS=1 FFD_FIELD_TRACE="$OUT/$f.ft" run "$f" 0 --scene field --mute $T87_ARGS \
            --var 1:$v=1 --var 1:$((v + 1))=222 --var 1:$((v + 2))=66 --replay "$OUT/$f.txt"
        if grep -q "^field: T47 A at the cell's end (222,66) on a vehicle cell" "$OUT/$f.log" && [[ $(grep -c "^field: script button 0 pressed (A)" "$OUT/$f.log") == 1 ]] &&
            ! grep -q "^field: SetMapChange map 50[0-9]" "$OUT/$f.log"; then echo "ok   $f: A while stepping on = one Embark tap"
        else echo "FAIL $f: not one Embark tap"; step_failed $LINENO; fi
        env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_fieldtick.py \
            orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/$f.ft" >"$OUT/emu_$f.log" 2>&1
        grep -qE "^emu_fieldtick: [0-9]+ ticks, [0-9]+ map loads, 0 state mismatches, 0 count mismatches, 0 record mismatches$" "$OUT/emu_$f.log" ||
            { echo "FAIL emu_fieldtick $f"; grep MISMATCH "$OUT/emu_$f.log" | head -3 | cut -c1-300; step_failed $LINENO; }
    done
done
printf '%s\n' '40 press down 20' '220 press confirm' '400 press right 30' '406 press confirm' '760 quit' >"$OUT/t142_ride.txt"
FFD_ORIGINAL=1 FFD_TALK_WALKING=1 FFD_VEHICLE_KEYS=1 run t142_ride 0 --scene field --mute $T87_ARGS --var 1:5=1 --var 1:6=222 --var 1:7=66 --replay "$OUT/t142_ride.txt"
env -u LD_PRELOAD awk '/^field: script button 0 pressed/ { p++ } /^field: vehicle key A = the button now/ { k++ } END { exit !(p == 2 && k == 1) }' "$OUT/t142_ride.log" &&
    echo "ok   t142_ride: A while riding = Disembark when the ride stops" || { echo "FAIL t142_ride: not board + one kept Disembark"; step_failed $LINENO; }
:
}
# M202, T119 (4) / T41's open gaps: (a) a greyed battle COMMAND -- Silence (+0x120 = 8 into BTLACT +0xb4 by InitBtl's SetBtlPlayerParam:
# IsAbilityUse's command mask; 0x20 is Toad) on Sol (White Mage): Confirm on White Magic = SE 3, the list does not open; (b) a greyed battle
# ITEM -- reached by the data (not a test word), in the Active battle mode: Aigis queues the party's only Potion behind Nacht's Attack, Dusk opens Item while it waits,
# the Potion is used, the verified BattleMenuItem's CheckBattleMenuSkill (each tick) greys Dusk's row (count 0): Confirm = SE 3. Both
# emu_ticks 0 mismatches; canary FFD_T41_CANARY=1 (no sound) on each.
block t202g
t_t202g() {
local c
{ echo "450 press down"; echo "460 press confirm"; echo "480 screenshot build/test/t202_silence.png"; echo "520 press cancel"; echo "560 quit"; } >"$OUT/t202g_sil.txt"
{ echo "450 press confirm"; echo "462 press confirm"; echo "484 press down"; echo "490 press down"; echo "496 press confirm"; echo "508 press confirm"
  echo "520 press confirm"; echo "540 press down"; echo "546 press down"; echo "552 press confirm"; echo "645 screenshot build/test/t202_item.png"
  echo "650 press confirm"; echo "700 quit"; } >"$OUT/t202g_item.txt"
# (FFD_T41_CANARY is on when set at all, empty too: the normal runs leave it out. The item case needs the Active battle mode, Config's
#  battle_wait = 0: in Wait mode the queued Potion waits while Dusk's list is open, so the row never greys)
local sd
for sd in t202g_item_save t202g_item1_save; do rm -rf "${OUT:?}/$sd"; mkdir -p "$OUT/$sd"; printf 'battle_wait = 0\n' >"$OUT/$sd/config.ini"; done
FFD_SE_LOG=1 FFD_BTL_TRACE="$OUT/t202g_sil.btl" run t202g_sil 0 --size 640x400 --mute --scene field --battle 1 --party 0 --jobs 5 \
    --job 0:5:10 --magic "$(seq -s, 1 48)" --member-word 0:0x120:8 --replay "$OUT/t202g_sil.txt"
FFD_SE_LOG=1 FFD_BTL_TRACE="$OUT/t202g_item.btl" FFD_SAVE_DIR="$PWD/$OUT/t202g_item_save" run t202g_item 0 --size 640x400 --mute --scene field --battle 1 \
    --party 0,1,2,3,4 --item 420:1 --replay "$OUT/t202g_item.txt"
FFD_SE_LOG=1 FFD_T41_CANARY=1 run t202g_sil1 0 --size 640x400 --mute --scene field --battle 1 --party 0 --jobs 5 \
    --job 0:5:10 --magic "$(seq -s, 1 48)" --member-word 0:0x120:8 --replay "$OUT/t202g_sil.txt"
FFD_SE_LOG=1 FFD_T41_CANARY=1 FFD_SAVE_DIR="$PWD/$OUT/t202g_item1_save" run t202g_item1 0 --size 640x400 --mute --scene field --battle 1 \
    --party 0,1,2,3,4 --item 420:1 --replay "$OUT/t202g_item.txt"
if [[ $(grep -c "^se: 3" "$OUT/t202g_sil.log") == 1 ]] && grep -q "^battle: T41 greyed row 1 of list 0: denied" "$OUT/t202g_sil.log"; then
    echo "ok   t202g silence: the greyed White Magic -> SE 3, no list"; else echo "FAIL t202g silence: no denied command"; step_failed $LINENO; fi
if [[ $(grep -c "^se: 3" "$OUT/t202g_item.log") == 1 ]] && grep -q "^battle: T41 greyed row 2 of list 1: denied" "$OUT/t202g_item.log" &&
    grep -q "^battle: top: Potion" "$OUT/t202g_item.log"; then echo "ok   t202g item: the Potion used while Dusk's list is open -> greyed -> SE 3"
else echo "FAIL t202g item: no greyed item row"; step_failed $LINENO; fi
for c in sil item; do
    grep -q "^se: 3" "$OUT/t202g_${c}1.log" && { echo "FAIL t202g canary ($c) passed"; step_failed $LINENO; } || echo "ok   t202g canary ($c, no sound) caught"
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_ticks.py orig/android/lib/arm64-v8a/libjniproxy.so \
        orig/android/assets/main.obb "$OUT/t202g_$c.btl" >"$OUT/emu_ticks_t202g_$c.log" 2>&1 || true
    grep -qE "emu_ticks: [1-9][0-9]* steps compared, [0-9]+ widget results applied, 0 mismatches" "$OUT/emu_ticks_t202g_$c.log" ||
        { echo "FAIL t202g $c: emu_ticks $(env -u LD_PRELOAD tail -1 "$OUT/emu_ticks_t202g_$c.log")"; step_failed $LINENO; }
done
:
}
# M202, T113's open gap (the save point's / the party questions' choices, the same ChoiceHeld path): the save point 11:2760:1 ("Save your
# progress?" Yes / No), the airship deck's "Ready, kids?" (11:500:20, Yes / No) and "Go to the World of Nil?" (12:300:42, a world / Leave):
# no bare frame after A (check_t113.py over their cover logs; FLASH_RUNS); each pick logged. The canary: block t113's (the same check).
block t202c
t_t202c() {
printf '%s\n' '60 press confirm' '120 press confirm' '200 press confirm' '600 quit' >"$OUT/t202c_yes.txt"
printf '%s\n' '60 press down' '80 press confirm' '400 quit' >"$OUT/t202c_no.txt"
printf '%s\n' '60 press up' '80 press confirm' '400 quit' >"$OUT/t202c_last.txt"
run t202c_save 0 --scene field --mute --no-encounters --chapter 11 --map 2760 --start-event 1 --replay "$OUT/t202c_yes.txt"
run t202c_saveno 0 --scene field --mute --no-encounters --chapter 11 --map 2760 --start-event 1 --replay "$OUT/t202c_no.txt"
run t202c_deck 0 --scene field --mute --no-encounters --chapter 11 --map 500 --start-event 20 --replay "$OUT/t202c_yes.txt"
run t202c_deckno 0 --scene field --mute --no-encounters --chapter 11 --map 500 --start-event 20 --replay "$OUT/t202c_no.txt"
run t202c_nil 0 --scene field --mute --no-encounters --chapter 12 --map 300 --start-event 42 --replay "$OUT/t202c_yes.txt"
run t202c_nilleave 0 --scene field --mute --no-encounters --chapter 12 --map 300 --start-event 42 --replay "$OUT/t202c_last.txt"
local a=() c want
for c in save:0 saveno:1 deck:0 deckno:1 nil:0 nilleave:3; do
    a+=("$OUT/t202c_${c%%:*}.log" "$OUT/t202c_${c%%:*}.cover")
    want=${c#*:}
    grep -q "^choice: picked $want -> " "$OUT/t202c_${c%%:*}.log" || { echo "FAIL t202c ${c%%:*}: choice $want not picked"; step_failed $LINENO; }
done
env -u LD_PRELOAD python3 tools/check_t113.py "${a[@]}" >"$OUT/t202c.check" || { cat "$OUT/t202c.check"; echo "FAIL t202c: a bare frame after a choice"; step_failed $LINENO; }
env -u LD_PRELOAD tail -1 "$OUT/t202c.check"
grep -q "^save: " "$OUT/t202c_save.log" && grep -q "^field: dialogue held after the choice (T113)" "$OUT/t202c_save.log" ||
    { echo "FAIL t202c save: no held dialogue / save"; step_failed $LINENO; }
:
}
# M202, T57 (d)'s chained-items scroll: a REAL map change from the drifting map 10:1024 (event 33's item, then the walk onto its exit
# event 1 at 2,25 -> map 1020) = the original's (emu_fieldtick 0 mismatches over the records incl. FieldClass +0xdba8's drift: the
# accumulator restarts at the load, 1020's own drift 4096,2048 after one tick). The M164 difference (items 10:1024:33 then 10:1025:23 in
# one sweep process) comes from the sweep's item boundary, not from a game path.
block t202s
t_t202s() {
local d="$OUT/t202s"
rm -rf "$d"; mkdir -p "$d/s"
printf '%s\n' 'item 0' 'zero' 'party 0 -1 -1 -1 -1' 'result 0' 'map 10 1024 -1 0 0 0 32033099' 'start 33' 'run 6000' 'goal 2 25' 'run 600' 'walk 120' >"$d/a.plan"
FFD_EVT_SWEEP="$d/a.plan" FFD_EVT_COVER="$d/a.cov" FFD_DEFAULT_SETTINGS=1 FFD_ORIGINAL=1 FFD_STUCK_TICKS=100000 LP_NUM_THREADS=0 \
    FFD_FIELD_TRACE="$d/a.ft" FFD_SAVE_DIR="$PWD/$d/s" run t202s_real 0 --scene field --mute --chapter 10 --map 0 --auto-quit 1000000000
grep -q "^field: map 1020 " "$OUT/t202s_real.log" || { echo "FAIL t202s: map 1020 not reached"; step_failed $LINENO; }
env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_fieldtick.py \
    orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$d/a.ft" >"$OUT/emu_t202s.log" 2>&1
grep -qE "^emu_fieldtick: [0-9]+ ticks, [0-9]+ map loads, 0 state mismatches, 0 count mismatches, 0 record mismatches$" "$OUT/emu_t202s.log" ||
    { echo "FAIL emu_fieldtick t202s"; grep MISMATCH "$OUT/emu_t202s.log" | head -3 | cut -c1-300; step_failed $LINENO; }
grep -q "drift0:8208,12304" "$d/a.ft" && grep -q "drift0:4096,2048,4096,2048" "$d/a.ft" ||
    { echo "FAIL t202s: not the drift of 1024 then 1020's own from 0"; step_failed $LINENO; }
:
}
# Milestone 193 (PHASE2.md T110 "NOT DONE" + T117 "THE BAR'S LISTS"; game/battle_system.cpp BattleGfx::Layout / EnemyName / DrawBarList;
# tools/check_row.py "windows" / "enemy" / "cut", tools/check_bar_outline.py): THE GUIDE's bar -- the party window 268 px (the guide's) or
# OPTION A's 288 (decided once at the fight's start: 8-letter names with 9999 / 999 -- FFD_BTL_MAXSTAT, the test hook), the command window
# the guide's + 7 i-mode px (every command whole), the enemy window the rest; with no command list the enemy window runs over the command
# window's place as one window, the counts unmoved unless a name is too long (then every name whole, the counts after the longest);
# long enemy names scroll on a command turn, a whole letter a step; the bar's lists in two columns, names cut at whole letters, only the
# hovered one scrolling; help pages at whole words. Runs: (a) the big state's F-Ability list (50 entries, the hover scroll, the last entry)
# and Item list, 640 x 384, 1280 x 800 and 240 Hz; (b) the max fight (chapter 11's "Itztlacoliuhqui" x 2) at 640 x 384 and 1408 x 768:
# merged, command turn, the Item page; (c) the light fight (formation 117, the guide's party) at 640 x 384. Checks: check_row.py over all,
# the party widths, TEXT ROOM 0 violations, the outlines of every kind of bar picture, a hovered row and an enemy name seen scrolling.
# Canaries FFD_ROW_CANARY= bounce (the counts follow the merged frame: 1408 x 768, every name fits) / widen (the width re-decided by the
# frame) / halfglyph (a pixel clip and scroll) / allscroll / midword / lineleft (a frame line left behind -> check_bar_outline.py) -> each must fail.
T193_LONG=(--scene field --chapter 11 --battle 114 --party 0,6,1,7,2 --name 0:Augustin --name 6:Gwendoly --name 1:Nightwyn --name 7:Seraphin --name 2:Vanguard --mute)
printf '%s\n' '418 screenshot build/test/t193_cmd.png' '420 press down' '424 press down' '428 press confirm' '440 screenshot build/test/t193_list.png' \
    '560 screenshot build/test/t193_hover.png' '566 press up' '572 press right' '600 screenshot build/test/t193_last.png' '606 press cancel' \
    '620 press down' '626 press confirm' '700 screenshot build/test/t193_items.png' '704 press up' '708 press up' '714 press right' \
    '760 screenshot build/test/t193_items2.png' '764 quit' >"$OUT/t193_list.txt"
sed 's#build/test/t193_#build/test/t193w_#' "$OUT/t193_list.txt" >"$OUT/t193_listw.txt"
awk '{ $1 = $1 * 4; print }' "$OUT/t193_list.txt" | sed 's#build/test/t193_#build/test/t193h_#' >"$OUT/t193_list240.txt"
printf '%s\n' '300 screenshot build/test/t193_max_merged.png' '1340 screenshot build/test/t193_max_cmd.png' '1404 press down' '1410 press confirm' \
    '1430 screenshot build/test/t193_max_list.png' '1432 quit' >"$OUT/t193_max.txt"
sed 's#t193_max_#t193_maxw_#' "$OUT/t193_max.txt" >"$OUT/t193_maxw.txt"
printf '%s\n' '418 screenshot build/test/t193_light_cmd.png' '420 press confirm' '430 press confirm' '436 screenshot build/test/t193_light_merged.png' '560 quit' >"$OUT/t193_light.txt"
# (M195: written outside the block -- block t195's canaries read them too)
printf '%s\n' '420 press down' '424 press down' '428 press confirm' '600 quit' >"$OUT/t193_c.txt"
printf '%s\n' '480 quit' >"$OUT/t193_c2.txt"
env -u LD_PRELOAD grep -v screenshot "$OUT/t193_list.txt" >"$OUT/t193_cm.txt"
env -u LD_PRELOAD grep -v screenshot "$OUT/t193_max.txt" >"$OUT/t193_cm2.txt"
block t193
t_t193() {
local c f n want logs=()
local L=(--scene field --battle 117 --party 0,6,1,7,2 --name 0:Augustin --job 0:5:1 --mute)
# shellcheck disable=SC2046
{
FFD_ROW_LOG=1 run t193_list 0 --size 640x384 "${L[@]}" $(grep -v '^#' tools/fixtures/max_state.txt) --replay "$OUT/t193_list.txt"
FFD_ROW_LOG=1 run t193_listw 0 --size 1280x800 "${L[@]}" $(grep -v '^#' tools/fixtures/max_state.txt) --replay "$OUT/t193_listw.txt"
FFD_BAR_TIGHT=1 FFD_ROW_LOG=1 run t193_list240 0 --size 640x384 --render-hz 240 "${L[@]}" $(grep -v '^#' tools/fixtures/max_state.txt) --replay "$OUT/t193_list240.txt"
}
FFD_BTL_MAXSTAT=1 FFD_ROW_LOG=1 FFD_ROW_NEEDS=1 run t193_max 0 --size 640x384 "${T193_LONG[@]}" --replay "$OUT/t193_max.txt"
FFD_BTL_MAXSTAT=1 FFD_ROW_LOG=1 FFD_ROW_NEEDS=1 run t193_maxw 0 --size 1408x768 "${T193_LONG[@]}" --replay "$OUT/t193_maxw.txt"
FFD_ROW_LOG=1 FFD_ROW_NEEDS=1 run t193_light 0 --size 640x384 --scene field --battle 117 --party 0,6,1,7,2 --mute --replay "$OUT/t193_light.txt"
for f in t193_list t193_listw t193_list240 t193_max t193_maxw t193_light; do logs+=("$OUT/$f.log")
    grep -qE "^textroom: [1-9][0-9]* texts in windows, 0 violations" "$OUT/$f.log" || { grep '^textroom' "$OUT/$f.log" | head -3; echo "FAIL t193 $f: TEXT ROOM"; step_failed $LINENO; }
done
env -u LD_PRELOAD python3 tools/check_row.py "${logs[@]}" >"$OUT/t193.check" 2>&1 && env -u LD_PRELOAD tail -1 "$OUT/t193.check" ||
    { env -u LD_PRELOAD tail -6 "$OUT/t193.check"; echo "FAIL t193 (check_row)"; step_failed $LINENO; }
for want in "t193_max rowwin W P 352 288 640" "t193_maxw rowwin W P 416 288 704" "t193_light rowwin W P 372 268 640" "t193_list rowwin W P 372 268 640"; do
    set -- $want; f=$1; shift
    grep -q "^$*\$" "$OUT/$f.log" && ! grep "^rowwin W P " "$OUT/$f.log" | grep -qv "^$*\$" ||
        { echo "FAIL t193 $f: the party window not '$*' in every frame"; step_failed $LINENO; }
done
# (M195, T133 / T132: at 640 wide no list name is cut any more (block t195's rowlistnames) and the enemy names have the room the member's
#  command window leaves: the hovered scroll is checked with FFD_BAR_TIGHT=1 (t193_list240, the names' room 10 letters narrower) and the
#  long enemy name on Augustin's own turn here is drawn WHOLE (it fits the room: T132); its scroll on a wider command window: block t195)
grep -qE '^rowcut S .* [1-9][0-9]* 1 ' "$OUT/t193_list240.log" || { echo "FAIL t193: no hovered list row seen scrolling"; step_failed $LINENO; }
! grep -q '^rowcut ' "$OUT/t193_list.log" || { echo "FAIL t193: a list name cut at 640 wide"; step_failed $LINENO; }
! grep -q '^rowcut E ' "$OUT/t193_max.log" || { echo "FAIL t193: the long enemy name cut on a turn whose room holds it"; step_failed $LINENO; }
grep -qE '^rowtext E [0-9]+ [0-9]+ 178 Itztlacoliuhqui$' "$OUT/t193_max.log" || { echo "FAIL t193: the long enemy name not whole in the merged window"; step_failed $LINENO; }
{ grep -ho "^rowscroll vw 640 optionA [01] room [0-9]* '[^']*'" "$OUT/t193_max.log" "$OUT/t193_light.log" || true; } | env -u LD_PRELOAD sort -u >"$OUT/t193_scrolling_names.txt"
echo "t193: $(grep -c . "$OUT/t193_scrolling_names.txt") enemy names scroll at 640 wide (t193_scrolling_names.txt)"
for f in "t193_cmd 4 2" "t193_list 3 2" "t193_hover 3 2" "t193_items 3 2" "t193w_cmd 4 4" "t193w_items 3 4" "t193_max_merged 3 2" "t193_max_cmd 4 2" \
         "t193_max_list 3 2" "t193_maxw_merged 3 4" "t193_maxw_cmd 4 4" "t193_light_merged 3 2" "t193_light_cmd 4 2"; do
    set -- $f
    env -u LD_PRELOAD python3 tools/check_bar_outline.py "build/test/$1.png" --frames "$2" --scale "$3" || { echo "FAIL t193: the outline of $1"; step_failed $LINENO; }
done
# (M195: canary handover retired with the two columns -- T133's one column has no right column; block t195's twocol / helpshort cover it.
#  Canary uncut retired: no list name of the game is cut at 640 wide any more (block t195's rowlistnames, t193_list's "no rowcut"), so
#  drawing them uncut changes nothing. halfglyph runs in the long-name fight beside Augustin's F-Ability window (the name cut there),
#  midword over t193_list's keys without its pictures (Gigaflare's help text: three pages at the new width).)
for c in bounce widen halfglyph allscroll midword; do
    case $c in
        bounce) FFD_ROW_CANARY=$c FFD_ROW_LOG=1 run "t193_canary_$c" 0 --size 1408x768 --scene field --battle 117 --party 0,6,1,7,2 --mute --replay "$OUT/t193_c2.txt" ;;
        halfglyph) FFD_BTL_MAXSTAT=1 FFD_ROW_CANARY=$c FFD_ROW_LOG=1 run "t193_canary_$c" 0 --size 640x384 "${T193_LONG[@]}" --job 0:5:1 --replay "$OUT/t193_cm2.txt" ;;
        midword) # shellcheck disable=SC2046
           FFD_ROW_CANARY=$c FFD_ROW_LOG=1 run "t193_canary_$c" 0 --size 640x384 "${L[@]}" $(grep -v '^#' tools/fixtures/max_state.txt) --replay "$OUT/t193_cm.txt" ;;
        widen) FFD_ROW_CANARY=$c FFD_ROW_LOG=1 run "t193_canary_$c" 0 --size 640x384 --scene field --battle 117 --party 0,6,1,7,2 --mute --replay "$OUT/t193_c2.txt" ;;
        *) # shellcheck disable=SC2046  (M195: allscroll needs cut names -- FFD_BAR_TIGHT)
           FFD_BAR_TIGHT=1 FFD_ROW_CANARY=$c FFD_ROW_LOG=1 run "t193_canary_$c" 0 --size 640x384 "${L[@]}" $(grep -v '^#' tools/fixtures/max_state.txt) --replay "$OUT/t193_c.txt" ;;
    esac
    env -u LD_PRELOAD python3 tools/check_row.py "$OUT/t193_canary_$c.log" >"$OUT/t193_canary_$c.check" 2>&1 || true
    if env -u LD_PRELOAD awk '/^FAIL/ && !/never reached its last entry/ { f = 1 } END { exit !f }' "$OUT/t193_canary_$c.check" ||
       ! grep -qE "^textroom: [1-9][0-9]* texts in windows, 0 violations" "$OUT/t193_canary_$c.log"; then echo "ok   t193 canary ($c) found"
    else echo "FAIL t193 canary $c passed"; step_failed $LINENO; fi
done
printf '%s\n' '300 screenshot build/test/t193_canary_lineleft.png' '302 quit' >"$OUT/t193_cl.txt"
FFD_ROW_CANARY=lineleft run t193_canary_lineleft 0 --size 640x384 "${T193_LONG[@]}" --replay "$OUT/t193_cl.txt"
if env -u LD_PRELOAD python3 tools/check_bar_outline.py build/test/t193_canary_lineleft.png --frames 3 --scale 2 >/dev/null 2>&1; then
    echo "FAIL t193 canary lineleft passed"; step_failed $LINENO
else echo "ok   t193 canary (lineleft) found"; fi
:
}
# Milestone 195 (PHASE2.md T131 / T132 / T133): THE BAR'S LISTS ONE NAME PER ROW, THEIR HELP LINE TO THE NUMBER EDGE, THE COMMAND WINDOW
# PER MEMBER. (a) five command turns in a row (confirm every 16 frames: Attack, a target) in the light fight at 640 x 384, 1280 x 800 and
# 240 Hz, and in both playtest saves (t66: LV 99 at 1280 x 768, t70 at 640 x 384; FFD_BATTLE_AT after the Continue): check_row.py's
# "cmdfit" (one place per turn, TEXT ROOM after the member's widest command, no command wider), the merged counts at the turn's column,
# TEXT ROOM 0 violations, at least three members' own widths; (b) the list replay (t193_list) at 640 with FFD_ROW_NEEDS: one column
# ("onecol"), the help line to the number edge ("helpw"), every item / spell name of the game whole at 640 ("rowlistnames .. long 0").
# Canaries FFD_ROW_CANARY= twocol (M193's two columns) / helpshort (the help line to the first column's end) / cmdbounce (the width moving
# inside a turn) / cmdwide (M193's fixed width) / cmdtight (one letter too narrow) -> check_row.py fails.
{ for t in $(seq 420 16 1500); do echo "$t press confirm"; done; echo '700 screenshot build/test/t195_turn.png'; echo '1502 quit'; } |
    env -u LD_PRELOAD sort -n >"$OUT/t195_turns.txt"
env -u LD_PRELOAD awk '{ $1 = $1 * 4; print }' "$OUT/t195_turns.txt" | sed 's#t195_turn.png#t195h_turn.png#' >"$OUT/t195_turns240.txt"
{ printf '%s\n' '420 press start' '480 press confirm' '530 press left' '560 press confirm' '820 press confirm'
  for t in $(seq 1100 16 2300); do echo "$t press confirm"; done; echo '2302 quit'; } >"$OUT/t195_s70.txt"
{ printf '%s\n' '420 press start' '480 press confirm' '500 press r' '506 press r' '512 press r' '530 press left' '560 press confirm' '820 press confirm'
  for t in $(seq 1500 16 2700); do echo "$t press confirm"; done; echo '2702 quit'; } >"$OUT/t195_s66.txt"
block t195
t_t195() {
local c f n t logs=()
local LT=(--scene field --battle 117 --party 0,6,1,7,2 --mute)
FFD_ROW_LOG=1 run t195_turns 0 --size 640x384 "${LT[@]}" --replay "$OUT/t195_turns.txt"
FFD_ROW_LOG=1 run t195_turnsw 0 --size 1280x800 "${LT[@]}" --replay "$OUT/t195_turns.txt"
FFD_ROW_LOG=1 run t195_turns240 0 --size 640x384 --render-hz 240 "${LT[@]}" --replay "$OUT/t195_turns240.txt"
rm -rf "$OUT/t195_save66" "$OUT/t195_save70"; mkdir -p "$OUT/t195_save66" "$OUT/t195_save70"
cp tools/fixtures/t66_playtest_save.bin "$OUT/t195_save66/save.bin"; cp tools/fixtures/t70_playtest2_save.bin "$OUT/t195_save70/save.bin"
FFD_ORIGINAL= FFD_BATTLE_AT=700 FFD_SAVE_DIR="$PWD/$OUT/t195_save66/" FFD_ROW_LOG=1 run t195_s66 0 --scene game --battle 100 --mute --size 1280x768 --replay "$OUT/t195_s66.txt"
FFD_ORIGINAL= FFD_BATTLE_AT=520 FFD_SAVE_DIR="$PWD/$OUT/t195_save70/" FFD_ROW_LOG=1 run t195_s70 0 --scene game --battle 117 --mute --size 640x384 --replay "$OUT/t195_s70.txt"
# shellcheck disable=SC2046
FFD_BTL_MAXSTAT=1 FFD_ROW_LOG=1 FFD_ROW_NEEDS=1 run t195_long 0 --size 640x384 "${T193_LONG[@]}" --job 0:5:1 --replay "$OUT/t193_cm2.txt"
# shellcheck disable=SC2046
FFD_ROW_LOG=1 FFD_ROW_NEEDS=1 run t195_list 0 --size 640x384 "${LT[@]}" --name 0:Augustin --job 0:5:1 $(grep -v '^#' tools/fixtures/max_state.txt) --replay "$OUT/t193_cm.txt"
for f in t195_turns t195_turnsw t195_turns240 t195_s66 t195_s70 t195_long t195_list; do logs+=("$OUT/$f.log")
    grep -qE "^textroom: [1-9][0-9]* texts in windows, 0 violations" "$OUT/$f.log" || { grep '^textroom' "$OUT/$f.log" | head -3; echo "FAIL t195 $f: TEXT ROOM"; step_failed $LINENO; }
done
env -u LD_PRELOAD python3 tools/check_row.py "${logs[@]}" >"$OUT/t195.check" 2>&1 && env -u LD_PRELOAD tail -1 "$OUT/t195.check" ||
    { env -u LD_PRELOAD tail -6 "$OUT/t195.check"; echo "FAIL t195 (check_row)"; step_failed $LINENO; }
for f in t195_turns t195_turnsw t195_turns240 t195_s66 t195_s70; do
    n=$(env -u LD_PRELOAD awk '$1 == "rowcmdfit" && $2 > 0 { print $5 }' "$OUT/$f.log" | env -u LD_PRELOAD sort -u | grep -c .)
    t=$(env -u LD_PRELOAD awk '$1 == "rowcmdfit" { print $2 }' "$OUT/$f.log" | env -u LD_PRELOAD sort -un | grep -c .)
    if [[ $n -ge 2 && $t -ge 5 ]]; then echo "ok   t195 $f: $t turns, $n members' own command widths"
    else echo "FAIL t195 $f: $t turns, $n widths (want >= 5 turns of >= 2 widths)"; step_failed $LINENO; fi
done
# (the long enemy name beside Augustin's F-Ability window (wider than his Attack-only one in t193_max): cut, scrolled while hovered)
grep -qE '^rowcut E .* [1-9][0-9]* 1 Itztlacoliuhqui\|' "$OUT/t195_long.log" || { echo "FAIL t195: the long enemy name not seen scrolling"; step_failed $LINENO; }
grep -qE '^rowlistnames vw 640 room [0-9]+ names [1-9][0-9]* long 0$' "$OUT/t195_list.log" && grep -h '^rowlistnames' "$OUT/t195_list.log" ||
    { grep -h '^rowlist' "$OUT/t195_list.log" | head -5; echo "FAIL t195: a list name of the game does not fit whole at 640 wide"; step_failed $LINENO; }
for c in twocol helpshort cmdbounce cmdwide cmdtight; do
    case $c in
        cmdwide|cmdtight) FFD_ROW_CANARY=$c FFD_ROW_LOG=1 run "t195_canary_$c" 0 --size 640x384 "${LT[@]}" --replay "$OUT/t193_c2.txt" ;;
        *) # shellcheck disable=SC2046
           FFD_ROW_CANARY=$c FFD_ROW_LOG=1 run "t195_canary_$c" 0 --size 640x384 "${LT[@]}" --name 0:Augustin --job 0:5:1 $(grep -v '^#' tools/fixtures/max_state.txt) --replay "$OUT/t193_c.txt" ;;
    esac
    if env -u LD_PRELOAD python3 tools/check_row.py "$OUT/t195_canary_$c.log" >"$OUT/t195_canary_$c.check" 2>&1; then echo "FAIL t195 canary $c passed"; step_failed $LINENO
    else echo "ok   t195 canary ($c) found: $(grep -m1 '^FAIL' "$OUT/t195_canary_$c.check" | cut -c1-120)"; fi
done
:
}
# T125 (Milestone 192, the user's "A enters the airship instead of flying it"): reproduced -- right after the walk onto the world map's airship
# (map 400 -> map 1: the airship's parallel event 261 polls the confirm before it sets the Embark button, then SyncScriptButton holds it off
# ~0.5 s) and right after a landing, A was the original's confirm press = "go inside" (map 500). Now while the player stands on / rides a
# vehicle (OnVehicle: field_constant +0x125..+0x128's vehicles, the data rule) or button 0 is set, A is kept (30 ticks) and taps Embark
# when the player waits, or is dropped. Every timing case: A takes off (bgm 29), never map 500; B still goes inside; emu_fieldtick 0
# mismatches. Canary FFD_T87_CANARY=moving (A falls through as before) -> map 500 -> fails.
for t in 96 104 112 120 128; do printf '%s\n' '40 press down 20' "$t press confirm" '300 quit' >"$OUT/t87_t$t.txt"; done
for t in 490 520; do printf '%s\n' '40 press down 20' '220 press confirm' '330 press right 30' '400 press confirm' "$t press confirm" '700 quit' >"$OUT/t87_l$t.txt"; done
printf '%s\n' '40 press down 20' '200 press cancel' '300 quit' >"$OUT/t87_tb.txt"
printf '%s\n' '40 press down 20' '104 press down 10' '108 press confirm' '300 quit' >"$OUT/t87_td.txt"
block t87_t
t_t87_t() {
local t
for t in 96 104 112 120 128; do t87_go t87_t$t t87_t$t "" $T87_SHIP; t87_want t87_t$t 1 0 1 0; done
for t in 490 520; do t87_go t87_l$t t87_l$t "" $T87_SHIP; t87_want t87_l$t 3 0 1 0; done
t87_go t87_tb t87_tb "" $T87_SHIP
grep -q '^field: SetMapChange map 500 ' "$OUT/t87_tb.log" || { echo "FAIL t87_tb: B no longer goes inside after the walk-in"; step_failed $LINENO; }
t87_go t87_td t87_td "" $T87_SHIP
if grep -q '^field: SetMapChange map 500 ' "$OUT/t87_td.log"; then echo "FAIL t87_td: A with a direction held went inside"; step_failed $LINENO
else echo "ok   t87_td: A with a direction held: not inside"; fi
t87_emu t87_t112
t87_emu t87_l490
t87_go t87_t_canary t87_t112 moving $T87_SHIP
if grep -q '^field: SetMapChange map 500 ' "$OUT/t87_t_canary.log"; then echo "ok   t87 canary moving caught (A went inside)"
else echo "FAIL t87 canary moving not caught"; step_failed $LINENO; fi
:
}
# Milestone 179 (T89): the poison step's green flash. The trigger host's IsMovePlayerActive answered false (the Host's default), so the
# VERIFIED DrawMoveTriggerDamage never drew; now the verified IsMovePlayerActive. Sol poisoned walks left on the world map: each poison
# damage (SE 12, the verified StepDamage) is a flash tick drawn on every rendered frame of it (60 Hz: 2, 240 Hz: 8), the tinted frames the
# screen blended with 0x008000 at 0x40 (tools/check_t89.py); the run's ticks against the original (emu_fieldtick). Canary
# FFD_T89_CANARY=off (the old false) -> fails.
T89_ARGS="--scene field --mute --map 1 --no-encounters --member-word 0:0x120:1"
{ echo '20 press left 150'; for f in $(seq 86 98); do echo "$f screenshot $OUT/t89_60_$f.png"; done; echo '200 quit'; } >"$OUT/t89_60.txt"
{ echo '80 press left 600'; for f in $(seq 360 384); do echo "$f screenshot $OUT/t89_240_$f.png"; done; echo '800 quit'; } >"$OUT/t89_240.txt"
block t89
t_t89() {
local c
FFD_FLASH_LOG=1 FFD_FIELD_TRACE="$OUT/t89_60.ft" run t89_60 0 $T89_ARGS --replay "$OUT/t89_60.txt"
FFD_FLASH_LOG=1 run t89_240 0 $T89_ARGS --render-hz 240 --replay "$OUT/t89_240.txt"
env -u LD_PRELOAD python3 tools/check_t89.py "$OUT/t89_60.log" 60 $(seq -f "$OUT/t89_60_%g.png" 86 98) || { echo "FAIL t89 60 Hz"; step_failed $LINENO; }
env -u LD_PRELOAD python3 tools/check_t89.py "$OUT/t89_240.log" 240 $(seq -f "$OUT/t89_240_%g.png" 360 384) || { echo "FAIL t89 240 Hz"; step_failed $LINENO; }
env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_fieldtick.py \
    orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/t89_60.ft" >"$OUT/emu_t89_60.log" 2>&1 &&
    grep -qE "^emu_fieldtick: [0-9]+ ticks, [0-9]+ map loads, 0 state mismatches, 0 count mismatches, 0 record mismatches$" "$OUT/emu_t89_60.log" ||
    { echo "FAIL t89: emu_fieldtick"; env -u LD_PRELOAD tail -3 "$OUT/emu_t89_60.log" | cut -c1-300; step_failed $LINENO; }
echo "t89_60: $(env -u LD_PRELOAD tail -1 "$OUT/emu_t89_60.log")"
FFD_T89_CANARY=off FFD_FLASH_LOG=1 run t89_canary 0 $T89_ARGS --replay "$OUT/t89_60.txt"
if env -u LD_PRELOAD python3 tools/check_t89.py "$OUT/t89_canary.log" 60 >/dev/null 2>&1; then echo "FAIL t89 canary off not caught"; step_failed $LINENO
else echo "ok   t89 canary off caught"; fi
:
}
# Milestone 180 (T89 (b)): every other field screen effect measured on its frames. The heal spring (scenario 1, map 402, event 12: FLASH
# white 1 tick + RECOVER), the inn (map 505, event 4: FADE out to black, RECOVER, FADE in) and a PALETTE change to black (map 1600,
# event 16 started by standing in its range: the original's change shows at once after its 14 ticks) at 60 and 240 Hz: FFD_FLASH_LOG adds each frame's fills with the
# frame's mean before / after them to the cover log (tools/check_t89b.py: the blend, nothing drawn over it, every frame of a tick);
# the fade block (the trace's "fade:") and the palette records against the original (emu_fieldtick). The others are measured
# elsewhere: the map change's cover (check_flash.py, every FLASH_RUNS run), the encounter transition New / Classic (block transition,
# check_encount.py), the shake (blocks shake / shake_kinds), the poison step (block t89); the damage floor (IsDamagedFloor) lies only on
# the forest walls of 6:1504 / 6:1514, where no step lands. Canaries: FFD_T89B_CANARY=fill / palette.
{ echo "80 press up 3"; for f in $(seq 100 20 360); do echo "$f press confirm"; done; echo "380 quit"; } >"$OUT/t89b_spring.txt"
{ for f in $(seq 60 20 400); do echo "$f press confirm"; done; echo "420 quit"; } >"$OUT/t89b_ev.txt"
for f in t89b_spring t89b_ev; do awk '{ $1 *= 4; if (NF > 3) $4 *= 4; print }' "$OUT/$f.txt" >"$OUT/${f}_240.txt"; done
block t89b
t_t89b() {
local n hz w a=(--no-encounters --mute --windowed --size 640x384)
local heal=(--scene field --chapter 1 --map 402 --pos 24,19) inn=(--scene field --map 505 --start-event 4) pal=(--scene field --map 1600 --pos 6,7)
FLASH_ALL=1 FFD_FLASH_LOG=1 FFD_FIELD_TRACE="$OUT/t89b_heal.ft" run t89b_heal 0 "${heal[@]}" "${a[@]}" --replay "$OUT/t89b_spring.txt"
FLASH_ALL=1 FFD_FLASH_LOG=1 run t89b_heal_240 0 "${heal[@]}" "${a[@]}" --render-hz 240 --replay "$OUT/t89b_spring_240.txt"
FLASH_ALL=1 FFD_FLASH_LOG=1 FFD_FIELD_TRACE="$OUT/t89b_inn.ft" run t89b_inn 0 "${inn[@]}" "${a[@]}" --replay "$OUT/t89b_ev.txt"
FLASH_ALL=1 FFD_FLASH_LOG=1 run t89b_inn_240 0 "${inn[@]}" "${a[@]}" --render-hz 240 --replay "$OUT/t89b_ev_240.txt"
FLASH_ALL=1 FFD_FLASH_LOG=1 FFD_FIELD_TRACE="$OUT/t89b_pal.ft" run t89b_pal 0 "${pal[@]}" "${a[@]}" --replay "$OUT/t89b_ev.txt"
while read -r n hz w; do
    env -u LD_PRELOAD python3 tools/check_t89b.py fill "$OUT/$n.cover" $hz $w || { echo "FAIL $n"; step_failed $LINENO; }
done <<<"t89b_heal 60 --flash ffffff 3
t89b_heal_240 240 --flash ffffff 3
t89b_inn 60 --fade 000000
t89b_inn_240 240 --fade 000000"
env -u LD_PRELOAD python3 tools/check_t89b.py palette "$OUT/t89b_pal.cover" "$OUT/t89b_pal.ft" || { echo "FAIL t89b_pal"; step_failed $LINENO; }
for n in heal inn pal; do
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_fieldtick.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/t89b_$n.ft" >"$OUT/emu_t89b_$n.log" 2>&1 &&
        grep -qE "^emu_fieldtick: [0-9]+ ticks, [0-9]+ map loads, 0 state mismatches, 0 count mismatches, 0 record mismatches$" "$OUT/emu_t89b_$n.log" ||
        { echo "FAIL t89b_$n: emu_fieldtick"; env -u LD_PRELOAD tail -3 "$OUT/emu_t89b_$n.log" | cut -c1-300; step_failed $LINENO; }
    echo "t89b_$n: $(env -u LD_PRELOAD tail -1 "$OUT/emu_t89b_$n.log")"
done
FFD_T89B_CANARY=fill FLASH_ALL=1 FFD_FLASH_LOG=1 run t89b_canary_fill 0 "${heal[@]}" "${a[@]}" --replay "$OUT/t89b_spring.txt"
if env -u LD_PRELOAD python3 tools/check_t89b.py fill "$OUT/t89b_canary_fill.cover" 60 --flash ffffff 3 >/dev/null 2>&1; then
    echo "FAIL t89b canary fill not caught"; step_failed $LINENO; else echo "ok   t89b canary fill caught"; fi
FFD_T89B_CANARY=palette FLASH_ALL=1 FFD_FLASH_LOG=1 FFD_FIELD_TRACE="$OUT/t89b_canary_pal.ft" run t89b_canary_pal 0 "${pal[@]}" "${a[@]}" --replay "$OUT/t89b_ev.txt"
if env -u LD_PRELOAD python3 tools/check_t89b.py palette "$OUT/t89b_canary_pal.cover" "$OUT/t89b_canary_pal.ft" >/dev/null 2>&1; then
    echo "FAIL t89b canary palette not caught"; step_failed $LINENO; else echo "ok   t89b canary palette caught"; fi
:
}
# Milestone 180 (T93): L on the first member opened an empty Status head -- the verified GetNextMemberPos scans all 8 party slots (L from slot 0
# = the last filled one), the menu's member list held only slots 0..4 (FieldScene::MenuMembers now 8, as GetMemberNum and the formation's 8
# places). Status, Equipment, Ability and Job, L then R past both ends: the playtester's save (8 members, the last slot filled) and a party
# of four with a gap (slots 0, 2, 3, 5: since M183 set by --party 0,-1,1,7,-1,6 -- the top page's Row reaches only the drawn members, T98);
# tools/check_t93.py: the original's wrap order, every head a member.
# Canary FFD_T93_CANARY=five (the old 5 slots).
block t93
t_t93() {
local c
for c in "" five; do
    mkdir -p "$OUT/t93_save${c:+_$c}"; cp tools/fixtures/t66_playtest_save.bin "$OUT/t93_save${c:+_$c}/save.bin"
    FFD_T93_CANARY=$c FFD_SAVE_DIR="$PWD/$OUT/t93_save${c:+_$c}/" run "t93_full${c:+_canary_$c}" 0 --scene game --mute --size 640x384 --replay tools/fixtures/t93_full.txt
done
run t93_gap 0 --scene field --no-encounters --mute --size 640x384 --party 0,-1,1,7,-1,6 --replay tools/fixtures/t93_gap.txt
env -u LD_PRELOAD python3 tools/check_t93.py "$OUT/t93_full.log" 0,1,2,3,4,5,6,7 9 || { echo "FAIL t93_full"; step_failed $LINENO; }
env -u LD_PRELOAD python3 tools/check_t93.py "$OUT/t93_gap.log" 0,2,3,5 5 || { echo "FAIL t93_gap"; step_failed $LINENO; }
if env -u LD_PRELOAD python3 tools/check_t93.py "$OUT/t93_full_canary_five.log" 0,1,2,3,4,5,6,7 9 >/dev/null; then
    echo "FAIL t93 canary five not caught"; step_failed $LINENO; else echo "ok   t93 canary five caught"; fi
:
}
# Milestone 180 (T94): X (the Save key) where the menu's Save is offered. The verified MovePlayer opens the save screen only on its own
# IsSaveMenuEnabled (the World of Dusk's MAP_FLAGS_CHANGE sets +0xdc31: no); FieldScene::SaveKeyRefused / SaveKeyAnywhere (ENHANCEMENT, beside
# it) give X the menu's answer with Save Anywhere. With the player's settings (FFD_ORIGINAL=): X on scenario 11's map 1 at (128,140) saves
# file 1, the title's Load Game brings it back there; the playtester's save (resume) and X; under FFD_ORIGINAL=1 the original's refusal.
# The pad's path: pad_cases f_save_anywhere / f_save_anywhere_town (block pad_field2). Canary FFD_T94_CANARY=bare (the bare IsSaveMenuEnabled).
block t94
t_t94() {
local c a=(--scene field --mute --chapter 11 --map 1 --pos 128,140 --no-encounters)
printf '%s\n' '60 press x' '200 press confirm' '240 press confirm' '280 press confirm' '320 press confirm' '400 quit' >"$OUT/t94_x.txt"
printf '%s\n' '420 press start' '470 press down' '490 press confirm' '540 press confirm' '600 press confirm' '700 press confirm' '1400 quit' >"$OUT/t94_load.txt"
printf '%s\n' '420 press start' '480 press confirm' '510 press left' '530 press confirm' '600 press confirm' '1000 press x' '1150 quit' >"$OUT/t94_resume.txt"
for c in t94_x t94_x_canary t94_x_original t94_resume; do rm -rf "$OUT/${c}_save"; mkdir -p "$OUT/${c}_save"; done
cp tools/fixtures/t66_playtest_save.bin "$OUT/t94_resume_save/save.bin"
FFD_ORIGINAL= FFD_SAVE_DIR="$PWD/$OUT/t94_x_save/" run t94_x 0 "${a[@]}" --replay "$OUT/t94_x.txt"
FFD_ORIGINAL= FFD_SAVE_DIR="$PWD/$OUT/t94_x_save/" run t94_load 0 --scene game --mute --replay "$OUT/t94_load.txt"
FFD_ORIGINAL= FFD_SAVE_DIR="$PWD/$OUT/t94_resume_save/" run t94_resume 0 --scene game --mute --replay "$OUT/t94_resume.txt"
FFD_SAVE_DIR="$PWD/$OUT/t94_x_original_save/" run t94_x_original 0 "${a[@]}" --replay "$OUT/t94_x.txt"
FFD_T94_CANARY=bare FFD_ORIGINAL= FFD_SAVE_DIR="$PWD/$OUT/t94_x_canary_save/" run t94_x_canary 0 "${a[@]}" --replay "$OUT/t94_x.txt"
for want in "t94_x:field: save key -> the save screen" "t94_x:save screen: saved file 1" "t94_load:save screen: load file 1" \
            "t94_load:start (128,140) layer 0" "t94_resume:save screen: open (save)"; do
    grep -qF "${want#*:}" "$OUT/${want%%:*}.log" || { echo "FAIL ${want%%:*}: missing '${want#*:}'"; step_failed $LINENO; }
done
grep -qE "^field: map 1 .*start \(128,140\)" "$OUT/t94_load.log" || { echo "FAIL t94_load: not back on map 1 at (128,140)"; step_failed $LINENO; }
! grep -q "save screen: open" "$OUT/t94_x_original.log" || { echo "FAIL t94_x_original: the original's X opened the save screen"; step_failed $LINENO; }
if grep -q "save screen: open" "$OUT/t94_x_canary.log"; then echo "FAIL t94 canary bare not caught"; step_failed $LINENO; else echo "ok   t94 canary bare caught"; fi
:
}
block tick_help
t_tick_help() {
printf '%s\n' '150 press confirm' '200 screenshot build/test/help_page.png' '285 press cancel' '360 quit' >"$OUT/tick_help.txt"
tick_run tick_help --map 301 --start-event 1 --no-encounters --replay "$OUT/tick_help.txt"
:
}
block tick_party
t_tick_party() {
# Milestone 112: the script's menu pages go through the menu pause, so the trace runs on past them: the formation (PARTY_EDIT:
# scenario 11, map 500 event 24; its back goes to the top page, as FormationFunc's), a shop, a script's save (scenario 2, map 1201).
{ for f in 60 90 120 150 350 380; do echo "$f press confirm"; done; for f in 440 470 500 530; do echo "$f press cancel"; done
  for f in $(seq 620 30 800); do echo "$f press confirm"; done; echo "900 press down 60"; echo "1100 quit"; } >"$OUT/tick_party.txt"
tick_run tick_party --chapter 11 --map 500 --start-event 24 --no-encounters --replay "$OUT/tick_party.txt"
grep -qF "menu: formation page" "$OUT/tick_party.log" && grep -qF "menu: Sol -> back row" "$OUT/tick_party.log" &&
    grep -qF "menu: close" "$OUT/tick_party.log" || { echo "FAIL tick_party"; step_failed $LINENO; }
:
}
block tick_shop
t_tick_shop() {
env -u LD_PRELOAD sed 's/^260 quit/330 press down 40\n600 quit/' "$OUT/shop.txt" >"$OUT/tick_shop.txt"
tick_run tick_shop --map 507 --start-event 2 --gil 500 --no-encounters --item 21 --replay "$OUT/tick_shop.txt"
:
}
block tick_save
t_tick_save() {
{ for f in $(seq 60 20 700); do echo "$f press confirm"; done; echo '1100 press down 60'; echo "1400 quit"; } >"$OUT/tick_save.txt"
rm -rf "$OUT/tick_save"
FFD_SAVE_DIR="$PWD/$OUT/tick_save" tick_run tick_save --chapter 2 --map 1201 --start-event 0 --no-encounters --replay "$OUT/tick_save.txt"
grep -qF "save screen: saved file 1" "$OUT/tick_save.log" || { echo "FAIL tick_save"; step_failed $LINENO; }
:
}
block tick_help_check tick_help
t_tick_help_check() {
grep -qF "event: HELP row 0 page 0" "$OUT/tick_help.log" && grep -qF "menu: help page (15 rows)" "$OUT/tick_help.log" ||
    { echo "FAIL tick_help"; step_failed $LINENO; }
:
}
block help_skip
t_help_skip() {
# Milestone 130 (PHASE2.md T15): a script's "How to play" page (page 0: scenario 0 map 301, scenario 1 map 200) stays away: no page, no sound,
# no key needed, and the story stands as after the page. Canary: the skip off (FFD_SCRIPT_HELP=1) never gets on without a key.
local k
printf '%s\n' '500 quit' >"$OUT/help_none.txt"
printf '%s\n' '300 press confirm' '360 press cancel' '700 quit' >"$OUT/help_keys.txt"
{ for f in $(seq 60 20 4000); do echo "$f press confirm"; done; echo "4000 quit"; } >"$OUT/help_scene1.txt"
local intro=(--scene field --mute --map 301 --start-event 1 --no-encounters) scene1=(--scene field --mute --size 320x180 --chapter 1 --map 200 --start-event 1 --no-encounters)
FFD_FIELD_TRACE="$OUT/help_skip.ft" run help_skip 0 "${intro[@]}" --replay "$OUT/help_none.txt"
FFD_SCRIPT_HELP=1 FFD_FIELD_TRACE="$OUT/help_page.ft" run help_page 0 "${intro[@]}" --replay "$OUT/help_keys.txt"
FFD_SCRIPT_HELP=1 FFD_FIELD_TRACE="$OUT/help_canary.ft" run help_canary 0 "${intro[@]}" --replay "$OUT/help_none.txt"
FFD_FIELD_TRACE="$OUT/help_skip1.ft" run help_skip1 0 "${scene1[@]}" --replay "$OUT/help_scene1.txt"
FFD_SCRIPT_HELP=1 FFD_FIELD_TRACE="$OUT/help_page1.ft" run help_page1 0 "${scene1[@]}" --replay "$OUT/help_scene1.txt"
for k in "301 page skip" "200 page1 skip1"; do
    read -r m a b <<<"$k"
    env -u LD_PRELOAD python3 tools/parity/check_help.py "$m" "$OUT/help_$a.ft" "$OUT/help_$b.ft" || { echo "FAIL help_skip: map $m"; step_failed $LINENO; }
    grep -qF "event: HELP page 0 skipped" "$OUT/help_$b.log" && ! grep -qE "menu: |^audio: se 2$|STUCK" "$OUT/help_$b.log" ||
        { echo "FAIL help_$b: the page, its sound or a soft lock"; step_failed $LINENO; }
done
if env -u LD_PRELOAD python3 tools/parity/check_help.py 301 "$OUT/help_page.ft" "$OUT/help_canary.ft" 2>/dev/null; then
    echo "FAIL help_skip canary not caught"; step_failed $LINENO
else
    echo "ok   help_skip canary (the page opens and waits) caught"
fi
# The scripts' other pages stay (row 9: scenario 0, map 2011, event 6; row 12: map 2902).
{ for f in $(seq 60 40 1400); do echo "$f press confirm"; done; echo "1400 quit"; } >"$OUT/help_other.txt"
local all_shards=(--flag 1:114=1)  # (the last crystal shard: the page about fusing the jobs)
for k in 102 103 104 105 106 107; do all_shards+=(--flag "1:$k=1"); done
run help_page9 0 --scene field --mute --map 2011 --pos 21,11 "${all_shards[@]}" --start-event 6 --no-encounters --replay "$OUT/help_other.txt"
run help_page12 0 --scene field --mute --map 2902 --start-event 0 --no-encounters --replay "$OUT/help_other.txt"
for k in 9 12; do
    grep -qF "event: HELP row $k page 0" "$OUT/help_page$k.log" && grep -qF "menu: help page" "$OUT/help_page$k.log" ||
        { echo "FAIL help_page$k: the page did not open"; step_failed $LINENO; }
done
:
}
block borderless
t_borderless() {
# Milestone 130 (PHASE2.md T13): where the Windows build's borderless window lies, on ten layouts of monitors. (What recorders see of it needs
# the real PC: tools/win/record_check.sh.)
env -u LD_PRELOAD g++ -std=c++17 -Wall -Wextra -Werror -o "$OUT/borderless_test" tools/win/borderless_test.cpp &&
    env -u LD_PRELOAD "$OUT/borderless_test" || { echo "FAIL borderless"; step_failed $LINENO; }
:
}
block help_intro opening
t_help_intro() {
# New Game through the whole intro.
grep -qF "event: HELP page 0 skipped" "$OUT/opening.log" && ! grep -qF "menu: help page" "$OUT/opening.log" &&
    grep -qF "field: SetMapChange map 1 layer 0 (66,84) dir 1 (from map 301)" "$OUT/opening.log" || { echo "FAIL help_intro: the page after the intro"; step_failed $LINENO; }
:
}
block tick_clear
t_tick_clear() {
# Milestone 113: a cleared scenario (scenario 3, map 1402 event 0: GAME_CLEAR then QUIT_TITLE). The clear save asks, saves, the script
# ends the field and the title comes back; the file then goes on at the place the script named (map 1 (38,48)). Second run: "return to
# the title without saving?" -- no file, the title.
rm -rf "$OUT/clear_save" "$OUT/clear_leave"
{ for f in $(seq 60 40 420); do echo "$f press confirm"; done; echo "520 screenshot build/test/clear_title.png"; echo "700 quit"; } >"$OUT/tick_clear.txt"
FFD_SAVE_DIR="$PWD/$OUT/clear_save" tick_run tick_clear --chapter 3 --map 1402 --no-encounters --replay "$OUT/tick_clear.txt"
for want in "event: GAME_CLEAR" "save screen: open (clear)" "save screen: Cleared The Ranger. If you save" "field: save map 1 (38,48) layer 0" \
            "save screen: saved file 1" "event: QUIT_TITLE" "field: the end -> main mode 1" "scene: Field -> Title"; do
    grep -qF "$want" "$OUT/tick_clear.log" || { echo "FAIL tick_clear: missing '$want'"; step_failed $LINENO; }
done
printf '%s\n' '340 press start' '400 press confirm' '450 press confirm' '480 press confirm' '510 press confirm' '900 quit' >"$OUT/clear_load.txt"
FFD_FIELD_TRACE="$OUT/tick_clear_load.ft" FFD_SAVE_DIR="$PWD/$OUT/clear_save" run clear_load 0 --no-encounters --replay "$OUT/clear_load.txt"
grep -qF "field: loaded save: map 1 (38,48) layer 0" "$OUT/clear_load.log" || { echo "FAIL clear_load"; step_failed $LINENO; }
{ for f in 60 80 100 120; do echo "$f press confirm"; done; echo "206 screenshot build/test/clear_ask.png"; echo "216 press cancel"
  echo "240 screenshot build/test/clear_leave.png"; echo "250 press confirm"; echo "500 quit"; } >"$OUT/clear_leave.txt"
FFD_SAVE_DIR="$PWD/$OUT/clear_leave" run clear_leave 0 --scene field --chapter 3 --map 1402 --no-encounters --replay "$OUT/clear_leave.txt"
grep -qF "save screen: left without saving -> title" "$OUT/clear_leave.log" && grep -qF "scene: Field -> Title" "$OUT/clear_leave.log" &&
    ! grep -qF "saved file" "$OUT/clear_leave.log" || { echo "FAIL clear_leave"; step_failed $LINENO; }
:
}
block tick_rest
t_tick_rest() {
# Milestone 116: GameClass's records in the trace (the P lines): a rest heals member 0 from 5 HP; the canary's rest does not.
tick_run tick_rest --map 505 --start-event 9 --hp 0:5 --no-encounters --replay "$OUT/yes.txt"
FFD_RECOVER_CANARY=1 tick_run tick_rest_canary --map 505 --start-event 9 --hp 0:5 --no-encounters --replay "$OUT/yes.txt"
:
}
block discard
t_discard() {
# Milestone 117: "Really discard <ite<usv15>>?" names the item (the menu host dropped GameClass::SetUserValue: the tag was shown).
# (T103, Milestone 181: the Item page's commands first -- Down to Discard, Confirm, then the item)
printf '%s\n' '50 press menu' '80 press confirm' '110 press down' '120 press confirm' '140 press confirm' '160 screenshot build/test/discard_ask.png' \
    '180 press cancel' '270 quit' | late >"$OUT/discard.txt"
run discard 0 --scene field --mute --no-encounters --item 21:3 --replay "$OUT/discard.txt"
grep -qF "menu: dialog 48: Really discard Broadsword?" "$OUT/discard.log" && ! grep -q "unhandled call" "$OUT/discard.log" ||
    { echo "FAIL discard: the question"; grep "menu" "$OUT/discard.log" | tail -4; step_failed $LINENO; }
:
}
block tick_canary
t_tick_canary() {
FFD_FIELD_TICK_CANARY=1 tick_run tick_canary --map 600 --no-encounters --replay "$OUT/tick_walk.txt"
:
}
block openings
t_openings() {
if [[ $FAST -eq 0 ]]; then  # every scenario's opening (suite_openings)
    jobs_n=0
    for c in 1 2 3 4 5 6 7 8 9 10 11 12 14 15; do
        m=0; [[ $c -eq 14 ]] && m=1  # (scenario 14 has no map 0)
        FFD_SCRIPT_HELP=1 FFD_FIELD_TRACE="$OUT/open$c.ft" ffd --scene field --mute --chapter $c --map $m --no-encounters \
            --replay "$OUT/tick_confirm.txt" >"$OUT/open$c.log" 2>&1 &
        (( ++jobs_n % 4 )) || wait
    done
    wait
    for c in 1 2 3 4 5 6 7 8 9 10 11 12 14 15; do
        grep -qE "ERROR: (Address|Leak)Sanitizer|runtime error:|^field: STUCK" "$OUT/open$c.log" && { echo "FAIL open$c"; step_failed $LINENO; }
        grep -q "^frames: " "$OUT/open$c.log" || { echo "FAIL open$c: no end"; step_failed $LINENO; }
    done
    echo "ok   the openings of 14 scenarios ran"
fi
:
}
block stuck_canary
t_stuck_canary() {
# The soft-lock check must be able to fire: the inn's rest waits longer than 20 ticks on one line.
FFD_STUCK_TICKS=20 run stuck_canary 0 --scene field --mute --map 505 --start-event 9 --no-encounters --replay "$OUT/yes.txt"
grep -q "^field: STUCK for 20 ticks: map 505, event 9" "$OUT/stuck_canary.log" && echo "ok   soft-lock check fires" ||
    { echo "FAIL the soft-lock check never fires"; step_failed $LINENO; }
:
}

block audit_events
t_audit_events() {
# 6d. --audit-events: every map of every chapter parses and the whole game
#     (all 1679 maps, 166863 lines) uses no Missing opcode and no unmodelled
#     GetReference kind / type / index (IF and VARIABLE lines).
ASAN_OPTIONS=detect_leaks=0 \
    ffd --audit-events "$OUT/audit_events.txt" >"$OUT/audit_events.log" 2>&1 && arc=0 || arc=$?
grep -qF "audit-events: 1679 maps," "$OUT/audit_events.log" && ! grep -q "PARSE ERROR" "$OUT/audit_events.txt" &&
    grep -qF "audit-events: all chapters complete: 0 missing opcodes, 0 unmodelled reference reads" "$OUT/audit_events.log" &&
    [[ $arc -eq 0 ]] || { echo "FAIL audit_events: not complete (exit $arc)"; tail -5 "$OUT/audit_events.log"; step_failed $LINENO; }
env -u LD_PRELOAD grep "audit-events:" "$OUT/audit_events.log" | env -u LD_PRELOAD tail -1
:
}
block parity_inventory
t_parity_inventory() {
# 6d0. Parity inventory (Milestone 29): every function in src/game, src/fs,
#      src/render and src/audio carries a PARITY status; a GUESS names the
#      original that replaces it (PARITY-TODO(<function @ address>)).
#      Guard G1 (Milestone 99): every VERIFIED function's normalized source matches tools/parity/verified.lock (a
#      changed verified function needs its harness rerun at full size, then tools/relock.py <function>).
env -u LD_PRELOAD python3 -I tools/parity_inventory.py --check >"$OUT/parity_inventory.log" 2>&1 ||
    { echo "FAIL parity_inventory"; { env -u LD_PRELOAD grep "parity_inventory: " "$OUT/parity_inventory.log" || tail -3 "$OUT/parity_inventory.log"; } | head -8; step_failed $LINENO; }
env -u LD_PRELOAD grep -E "^(game logic lines|verified lock):" "$OUT/parity_inventory.log"
:
}
block silent_scan
t_silent_scan() {
# Milestone 112: no live host leaves a call or a value unanswered without a reason (FUNCTION_MAP "Silent defaults").
env -u LD_PRELOAD python3 tools/silent_scan.py --check >"$OUT/silent_scan.log" 2>&1 ||
    { echo "FAIL silent_scan"; grep "NO REASON" "$OUT/silent_scan.log" | head -5; step_failed $LINENO; }
env -u LD_PRELOAD tail -1 "$OUT/silent_scan.log"
:
}
# 6d'. Milestone 27 opcodes in their own chapters (--chapter):
#      ch 1 map 0 event 1: MEMBER_ENTRY joins / leaves (byte [4]) and
#        MEMBER_LEVEL_CONTROL (SetLV: absolute 25);
#      ch 11 map 402 event 13 (spawn at 1,4): PARTY_MERGE folds the bags
#        (MargePartyData) and MEMBER_ENTRY brings members 4..7 back;
#      ch 4 map 1015 event 12: MEMBER_LEVEL_CONTROL member 19 -> 40 and
#        JOB_CHANGE refused (job 19 not learned: the original's error path);
#      ch 3 map 1: FOG_CONTROL 0xff588179; ch 6 map 0 event 1:
#        PARTY_MEMORY_PARAM_CONTROL absolute 10 on slots 0..4.
{ for f in $(seq 20 8 5992); do echo "$f press confirm"; done; echo "6000 quit"; } >"$OUT/confirm6000.txt"
block ch1_levels
t_ch1_levels() {
run ch1_levels 0 --scene field --chapter 1 --map 0 --start-event 1 --no-encounters --mute --auto-quit 120
for want in "event: member 0 level -> 25" "event: member 9 level -> 25" "event: member 9 joins (party 0 1 2 3 9)" \
            "event: member 9 leaves (party 0 1 2 3 -1)"; do
    grep -qF "$want" "$OUT/ch1_levels.log" || { echo "FAIL ch1_levels: missing '$want'"; step_failed $LINENO; }
done
:
}
block ch11_merge
t_ch11_merge() {
# (Milestone 112: the script's PARTY_EDIT opens the formation inside the event, as the original: Cancel leaves it.)
{ env -u LD_PRELOAD awk '$1 < 3590 || $1 > 3860' "$OUT/confirm6000.txt"
  printf '3660 press cancel\n3700 press cancel\n3740 press cancel\n'; } >"$OUT/ch11_merge.txt"
run ch11_merge 0 --scene field --chapter 11 --map 402 --pos 1,4 --gil 500 --no-encounters --mute --replay "$OUT/ch11_merge.txt"
for want in "event: PARTY_MERGE -> bag 0, 500 gil" "event: member 7 joins (party 0 4 5 6 7)" "event: end 13 (211 lines run)"; do
    grep -qF "$want" "$OUT/ch11_merge.log" || { echo "FAIL ch11_merge: missing '$want'"; step_failed $LINENO; }
done
:
}
block ch4_job
t_ch4_job() {
run ch4_job 0 --scene field --chapter 4 --map 1015 --start-event 12 --no-encounters --mute --replay "$OUT/confirm6000.txt"
for want in "event: member 19 level -> 40" "event: JOB_CHANGE job 19 not learned"; do
    grep -qF "$want" "$OUT/ch4_job.log" || { echo "FAIL ch4_job: missing '$want'"; step_failed $LINENO; }
done
:
}
block ch3_fog_ch6_memory
t_ch3_fog_ch6_memory() {
run ch3_fog 0 --scene field --chapter 3 --map 1 --no-encounters --mute --auto-quit 200
grep -qF "field: fog colour 0xff588179" "$OUT/ch3_fog.log" || { echo "FAIL ch3_fog: no FOG_CONTROL"; step_failed $LINENO; }
run ch6_memory 0 --scene field --chapter 6 --map 0 --start-event 1 --no-encounters --mute --auto-quit 200
[[ $(grep -c "event: memory [0-4] = 10" "$OUT/ch6_memory.log") -eq 5 ]] || { echo "FAIL ch6_memory"; step_failed $LINENO; }
:
}
block checkpoint
t_checkpoint() {
# 6e. Lux checkpoint (map 400): the soldier scene, then on re-entry the
#     map-local flags are cleared (InitFlagAndVariableOfSelect) and the
#     soldier says his after-scene line #138.
{ echo "30 key up down"; echo "160 key up up"; echo "170 press confirm"
  for f in $(seq 200 20 4400); do echo "$f press confirm"; done
  echo "4500 key up down"; echo "4700 key up up"; echo "4720 press confirm"; echo "4760 press confirm"; echo "4800 quit"; } >"$OUT/checkpoint.txt"
run checkpoint 0 --scene field --map 400 --pos 16,30 --no-encounters --replay "$OUT/checkpoint.txt"
for want in 'message: #131 Glaive: "Let her be, Sol."' "field: SetMapChange map 1 layer 0 (62,89) dir 1 (from map 400)" \
            'message: #138 Soldier: "No need for worry.'; do
    grep -qF "$want" "$OUT/checkpoint.log" || { echo "FAIL checkpoint: missing '$want'"; step_failed $LINENO; }
done
:
}
block post_checkpoint
t_post_checkpoint() {
# 6e'. Post-checkpoint regression (hero missing / world map stuck in the
#     flat, zoomed-in view): play map 400's checkpoint scene through to the
#     world map, then walk into a random battle. LoadMap -> InitPlayer
#     @ 0x3b65c0 sets the hero's drawn bit 0x400 again (the scene hid the
#     walking hero); the battle return (ModeBattlePause @ 0x3b3614 ->
#     SetMapChange Reload -> InitInit -> ReleaseMap) puts the view back to
#     flat so common event 261's VIEW_MODE_CHANGE toggles it to 3D.
{ echo "30 key up down"; echo "160 key up up"; echo "170 press confirm"
  for f in $(seq 200 20 3500); do echo "$f press confirm"; done
  echo "3700 screenshot build/post_checkpoint.png"; echo "3720 press down 40"; echo "3780 press left 20"; echo "3820 press down 100"
  for i in $(seq 0 14); do b=$((3950 + i * 260)); echo "$b press down 120"; echo "$((b + 130)) press up 120"; done
  for f in $(seq 7900 20 11400); do echo "$f press confirm"; done
  echo "11700 screenshot build/test/post_checkpoint_battle.png"; echo "11720 quit"; } >"$OUT/post_checkpoint.txt"
run post_checkpoint 0 --scene field --map 400 --pos 16,30 --mute --replay "$OUT/post_checkpoint.txt"
# Milestone 100: the verified SceneMain applies common event 261's VIEW_MODE_CHANGE at the end of the tick it ran in
# (the port used to apply it one tick later), so the player gets control on map 1 in the 3D view; the battle return
# must still go flat (ReleaseMap) and back to 3D.
grep -qF "field: control on map 1 at (62,89): hero drawn 1, view 3D, zoom 3072 (default 3072), oblique 40" "$OUT/post_checkpoint.log" ||
    { echo "FAIL post_checkpoint: hero hidden or zoom not reset on map 1"; grep "control on" "$OUT/post_checkpoint.log"; step_failed $LINENO; }
awk '/view mode flat \(battle reload\)/ {f=1} f && /field: view mode 3D/ {ok=1} END {exit !ok}' "$OUT/post_checkpoint.log" ||
    { echo "FAIL post_checkpoint: the battle return did not go flat and back to 3D"; step_failed $LINENO; }
awk '/SetMapChange map 1 .*from map 400/{m=1} m&&/^field: view mode 3D \(oblique 40, zoom 3072\)/{a=1}
     /^battle: back to map 1/{b=1} b&&/^field: view mode 3D/{c=1} b&&/^field: view mode flat \(oblique/{bad=1}
     END{exit !(a&&b&&c&&!bad)}' "$OUT/post_checkpoint.log" ||
    { echo "FAIL post_checkpoint: world map not back in 3D after the checkpoint / the battle"; step_failed $LINENO; }
:
}
block banner
t_banner() {
# 6f. Town name banner (map info +0x5b2 / +0x5b4, DrawMapName): Lux.
printf '20 screenshot build/test/town_banner.png\n30 quit\n' >"$OUT/banner.txt"
run banner 0 --scene field --map 500 --pos 33,40 --no-encounters --replay "$OUT/banner.txt"
grep -qF 'field: map name banner "Lux"' "$OUT/banner.log" || { echo "FAIL banner: no Lux banner"; step_failed $LINENO; }
:
}

# Milestone 99 (playtest B6): rendering at the display rate. Deterministic runs at 240 rendered frames per second
# (--render-hz 240: 8 frames per 30 Hz tick) with --interp-check: inside a tick, every interpolated position (the 2D /
# 3D camera, the charas, the battle actors, the effect layers, the fades) changes on every rendered frame and stays
# between the two ticks' values, and each tick starts where the last one ended (game/interp_probe.cpp).
# Canaries: FFD_INTERP_CANARY=1 (the camera draws the latest tick) and =2 (the pre-B6 second SyncCharas per tick,
# which left the hero and the camera without interpolation) must fail.
printf '40 press right 600\n700 press down 300\n1100 quit\n' >"$OUT/interp_walk.txt"
{ for f in $(seq 240 80 4000); do echo "$f press confirm"; done; echo "4000 quit"; } >"$OUT/interp_battle.txt"
block interp_town
t_interp_town() {
run interp_town 0 --scene field --map 600 --no-encounters --mute --render-hz 240 --interp-check --replay "$OUT/interp_walk.txt"
:
}
block interp_world
t_interp_world() {
run interp_world 0 --scene field --map 1 --no-encounters --mute --render-hz 240 --interp-check --replay "$OUT/interp_walk.txt"
:
}
block interp_battle
t_interp_battle() {
run interp_battle 0 --scene field --battle 1 --mute --render-hz 240 --interp-check --replay "$OUT/interp_battle.txt"
:
}
block interp_canary_cam
t_interp_canary_cam() {
FFD_INTERP_CANARY=1 run interp_canary_cam 0 --scene field --map 600 --no-encounters --mute --render-hz 240 --interp-check \
    --replay "$OUT/interp_walk.txt"
:
}
block interp_canary_sync
t_interp_canary_sync() {
FFD_INTERP_CANARY=2 run interp_canary_sync 0 --scene field --map 1 --no-encounters --mute --render-hz 240 --interp-check \
    --replay "$OUT/interp_walk.txt"
:
}
block interp_msg
t_interp_msg() {
# T57 (b) (Milestone 173): the message page's scroll (fieldmsg state 2: a MESSAGE line that keeps the old page, event 11:2116:3) at 144 and
# 240 rendered frames a second under --interp-check: every frame of a tick moves, between the two ticks' places. Canary FFD_INTERP_CANARY=3
# (the page drawn at the tick's place) -> the check must find the repeats.
local hz m
{ for m in $(seq 40 40 6000); do echo "$m press confirm"; done; echo "6100 quit"; } >"$OUT/interp_msg.txt"
for hz in 144 240; do
    run interp_msg_$hz 0 --scene field --chapter 11 --map 2116 --start-event 3 --no-encounters --mute --render-hz $hz --interp-check --replay "$OUT/interp_msg.txt"
    m=$(awk '$1=="interp:" && $2=="msg:" {print $5}' "$OUT/interp_msg_$hz.log")
    [[ ${m:-0} -ge 150 ]] && grep -q "^interp: .*check passed" "$OUT/interp_msg_$hz.log" && echo "ok   interp_msg $hz Hz: the page moved on $m frames" ||
        { echo "FAIL interp_msg $hz Hz: ${m:-0} moving frames or the check failed"; grep "^interp" "$OUT/interp_msg_$hz.log" | head -4; step_failed $LINENO; }
done
FFD_INTERP_CANARY=3 run interp_msg_canary 0 --scene field --chapter 11 --map 2116 --start-event 3 --no-encounters --mute --render-hz 240 --interp-check --replay "$OUT/interp_msg.txt"
grep -q "^interp: msg: .* [1-9][0-9]* repeats" "$OUT/interp_msg_canary.log" && grep -q "check FAILED" "$OUT/interp_msg_canary.log" ||
    { echo "FAIL interp_msg canary passed"; step_failed $LINENO; }
:
}
imov() { awk -v g="$2" '$1=="interp:" && $2==g":" {print $5; f=1} END {if (!f) print 0}' "$OUT/$1.log"; }
block interp_check interp_town interp_world interp_battle interp_canary_cam interp_canary_sync
t_interp_check() {
for cfg in "interp_town:camera:40" "interp_town:hero:100" "interp_town:chara:100" "interp_world:camera3d:300" \
           "interp_world:hero:300" "interp_battle:actor:200" "interp_battle:effect_layer:50" "interp_battle:fade:30"; do
    IFS=: read -r lg grp min <<<"$cfg"
    m=$(imov "$lg" "$grp")
    [[ $m -ge $min ]] || { echo "FAIL $lg: $grp moved on $m rendered frames (want >= $min)"; step_failed $LINENO; }
done
for lg in interp_town interp_world interp_battle; do
    grep -q "^interp: .*check passed" "$OUT/$lg.log" && echo "ok   $lg: $(grep -c '^interp: [a-z_0-9]*: ' "$OUT/$lg.log") channel groups, 0 repeats / outside / breaks" ||
        { echo "FAIL $lg: interpolation check"; grep "^interp" "$OUT/$lg.log" | head -8; step_failed $LINENO; }
done
grep -q "^interp: camera: .* [1-9][0-9]* repeats" "$OUT/interp_canary_cam.log" && grep -q "check FAILED" "$OUT/interp_canary_cam.log" &&
    echo "ok   interp canary (camera interpolation dropped): $(grep -oP '^interp: camera: .*moving frames, \K[0-9]+(?= repeats)' "$OUT/interp_canary_cam.log") repeats" ||
    { echo "FAIL interp canary (camera) passed"; step_failed $LINENO; }
grep -q "^interp: hero: .* [1-9][0-9]* breaks" "$OUT/interp_canary_sync.log" && grep -q "check FAILED" "$OUT/interp_canary_sync.log" &&
    echo "ok   interp canary (second sync per tick): $(grep -oP '^interp: hero: .*outside, \K[0-9]+(?= breaks)' "$OUT/interp_canary_sync.log") breaks" ||
    { echo "FAIL interp canary (sync) passed"; step_failed $LINENO; }
:
}

# P12 (Milestone 132): the shake, as drawn (FFD_SHAKE_LOG), against DrawChara's and the chips' rule (check_shake.py): one run per kind of SHAKE
# line (FL+0: 7 all, 8 a list of charas, 2 the charas alone, 9 the ground and a list, 3) in the flat and the tilted view, map 1100's crew on its drifting
# cloud layer. Canaries: the shake twice (FFD_SHAKE_CANARY), the crew drifting with the clouds (FFD_DRIFT_CANARY). suite_fieldtick runs all of them on the original.
{ for f in $(seq 60 40 2500); do echo "$f press confirm"; done; echo "2500 quit"; } >"$OUT/shake_60.txt"
{ for f in $(seq 60 40 4000); do echo "$f press confirm"; done; echo "4000 quit"; } >"$OUT/shake_60l.txt"
{ for f in $(seq 240 160 1600); do echo "$f press confirm"; done; echo "1600 quit"; } >"$OUT/shake_240.txt"
{ for f in $(seq 60 40 600); do echo "$f press confirm"; done; echo "600 quit"; } >"$OUT/shake_60s.txt"
shake_run() {  # name, chapter, map, event, hz, size, replay
    FFD_SCRIPT_HELP=1 FFD_FIELD_TRACE="$OUT/$1.ft" FFD_SHAKE_LOG="$OUT/$1.shake" run "$1" 0 --imode-art --scene field --chapter "$2" --map "$3" --start-event "$4" --no-encounters --mute \
        --windowed --size "$6" --render-hz "$5" --interp-check --replay "$OUT/$7.txt"
}
shake_check() { env -u LD_PRELOAD python3 tools/parity/check_shake.py "$OUT/$1.shake" "${@:2}"; }
block shake
t_shake() {
shake_run shake_all 0 300 4 240 1280x720 shake_240
shake_check shake_all --ground 1 --own all --view 2d --min 600 || { echo "FAIL shake_all"; step_failed $LINENO; }
grep -qE "screen chara: .* 0 tile-offset" "$OUT/shake_all.log" && grep -q "^interp: .*check passed" "$OUT/shake_all.log" || { echo "FAIL shake_all: interpolation"; grep "^interp" "$OUT/shake_all.log" | head -4; step_failed $LINENO; }
FFD_SHAKE_CANARY=1 shake_run shake_canary 0 300 4 240 1280x720 shake_240
shake_check shake_canary >"$OUT/shake_canary_check.txt" && { echo "FAIL shake canary passed"; step_failed $LINENO; }
grep -q " [1-9][0-9]* wrong" "$OUT/shake_canary_check.txt" || { echo "FAIL shake canary: nothing named"; step_failed $LINENO; }
grep -qE "screen chara: .* [1-9][0-9]* tile-offset" "$OUT/shake_canary.log" || { echo "FAIL shake canary: the interpolation check did not see it"; step_failed $LINENO; }
:
}
block shake_kinds
t_shake_kinds() {
local n c m e r o
while read -r n c m e r o; do
    shake_run shake_$n $c $m $e 60 640x384 $r
    shake_check shake_$n $o || { echo "FAIL shake_$n"; step_failed $LINENO; }
done <<<"list 10 432 14 shake_60l --own some --view 2d
charas 8 1140 17 shake_60l --ground 0 --own all --view 2d
three 1 1001 3 shake_60 --ground 1 --own all --view 2d
drift 1 1100 11 shake_60 --ground 1 --own some --view 2d --drift
tilted 14 1 11 shake_60 --ground 1 --own all --view 3d
tilted_charas 0 3100 11 shake_60 --own all --view 3d"
for n in charas list three drift tilted tilted_charas; do
    grep -E "draw-check [1-9][0-9]* anchors" "$OUT/shake_$n.log" | grep -vq ", 0 mismatches" && { echo "FAIL shake_$n: an effect off its chara"; step_failed $LINENO; }
done
grep -qE "^field: [1-9][0-9]+ of the anchors on a shaking chara" "$OUT/shake_tilted.log" || { echo "FAIL shake_tilted: no effect on a shaking chara"; step_failed $LINENO; }
FFD_DRIFT_CANARY=1 shake_run shake_drift_canary 1 1100 11 60 640x384 shake_60
shake_check shake_drift_canary >/dev/null && { echo "FAIL shake drift canary passed"; step_failed $LINENO; }
FFD_SHAKE_CANARY=1 shake_run shake_tilted_canary 14 1 11 60 640x384 shake_60
shake_check shake_tilted_canary >/dev/null && { echo "FAIL shake tilted canary passed"; step_failed $LINENO; }
:
}
block drift_maps
t_drift_maps() {
# The maps whose lowest layer drifts from the start (Milestone 133, the sweep of every map): no chara leaves its place, the ground where the rule says, at 60 frames a
# second. Canary: the charas drawn with the drift, as before Milestone 132.
local c m
drift_run() { FFD_SHAKE_LOG="$OUT/$1.shake" run "$1" 0 --imode-art --scene field --chapter "$2" --map "$3" --no-encounters --mute --windowed --size 640x384 --render-hz 60 --auto-quit 240; }
while read -r c m; do
    drift_run drift_${c}_$m $c $m
    shake_check drift_${c}_$m --still --drift --view 2d --min 150 || { echo "FAIL drift_${c}_$m"; step_failed $LINENO; }
done <<<"3 300
6 200
8 1500
10 100
11 700"
FFD_DRIFT_CANARY=1 drift_run drift_maps_canary 6 200
shake_check drift_maps_canary --still --drift --min 150 >"$OUT/drift_maps_canary.txt" && { echo "FAIL drift maps canary passed"; step_failed $LINENO; }
grep -q " [1-9][0-9]* wrong" "$OUT/drift_maps_canary.txt" || { echo "FAIL drift maps canary: nothing named"; step_failed $LINENO; }
# A sheet with rows for some maps only (chip_table.txt `mc27_0@3_500+3_505`): on its maps, and on no other.
run chip_maps_on 0 --imode-art --scene field --chapter 3 --map 500 --no-encounters --mute --windowed --size 640x384 --auto-quit 60
run chip_maps_off 0 --imode-art --scene field --chapter 9 --map 403 --no-encounters --mute --windowed --size 640x384 --auto-quit 60
grep -q "mc27_0.dat as on the maps 3_500+3_505" "$OUT/chip_maps_on.log" || { echo "FAIL chip maps: 3:500 does not show its own shore"; step_failed $LINENO; }
grep -q "as on the maps" "$OUT/chip_maps_off.log" && { echo "FAIL chip maps: 9:403 shows another map's rows"; step_failed $LINENO; }
# Single cells that show another chip of their sheet (Milestone 134, chip_table.txt `cell`: the shore at 3:500 as i-mode's own picture has it). Canary: without them.
for c in on cells-off; do
    FFD_ART_CANARY=${c/on/} run chip_cells_$c 0 --imode-art --scene field --chapter 3 --map 500 --pos 11,22 --no-encounters --mute --windowed --size 640x384 --auto-quit 60
done
grep -q "chip cells: map 3:500 cell 11,23 draws chip 15 of mc27 for 16" "$OUT/chip_cells_on.log" || { echo "FAIL chip cells: 3:500 11,23 is not i-mode's"; step_failed $LINENO; }
grep -q "chip cells:" "$OUT/chip_cells_cells-off.log" && { echo "FAIL chip cells canary not caught"; step_failed $LINENO; }
:
}
# The chara behind the trees (map 300, event 2) never shows a pixel: the same pictures without it. 1280x800: half the user's window.
# (Milestone 165, T59: one block per run, the check block shake_trees names them)
rm -rf "$OUT/shake_trees"
st_shots() { local g="$OUT/shake_trees"; rm -rf "${g:?}/$1"; mkdir -p "$g/$1"; FFD_GRID_SHOTS="$g/$1:7" run shake_trees_$1 0 --imode-art --scene field --map 300 --start-event 4 --no-encounters --mute --windowed --size 1280x800 --render-hz 60 --replay "$OUT/shake_60s.txt"; }
block st_with
t_st_with() { st_shots with; :; }
block st_without
t_st_without() { FFD_HIDE_CHARA=2 st_shots without; :; }
block st_canary
t_st_canary() { FFD_SHAKE_CANARY=1 st_shots canary; :; }
block st_canary_without
t_st_canary_without() { FFD_SHAKE_CANARY=1 FFD_HIDE_CHARA=2 st_shots canary_without; :; }
block shake_trees st_with st_without st_canary st_canary_without
t_shake_trees() {
local g="$OUT/shake_trees"
env -u LD_PRELOAD python3 tools/parity/check_shake.py "$g/with" --same "$g/without" --min 60 || { echo "FAIL shake_trees: the chara behind the trees shows"; step_failed $LINENO; }
env -u LD_PRELOAD python3 tools/parity/check_shake.py "$g/canary" --same "$g/canary_without" --min 60 && { echo "FAIL shake_trees canary passed"; step_failed $LINENO; }
rm -rf "$g"
:
}

block pacing_sim
t_pacing_sim() {
#  2. --pacing-sim: 60 s each of vsync 60 / 144 / 240, a driver-forced vsync at 240 and uncapped frames, with swap
#     jitter: 30.00 +/- 0.05 ticks/s, every presented step = its real interval within 10%, a monotonic fraction, even
#     tick spacing. FFD_FRAME_GATE_CANARY=1 (the old frame gate: MainScene::Run's slot test on raw frame times) must fail.
run pacing_sim 0 --pacing-sim
grep -c "check passed" "$OUT/pacing_sim.log" | grep -qx 120 && echo "ok   B7 / P6 / T10 / T37 / T61 pacing simulation: 23 of 23 cadences, 35 of 35 FPS caps, 50 of 50 early swaps, 12 of 12 swaps at once" ||
    { echo "FAIL B7 pacing simulation"; grep "pacing-sim" "$OUT/pacing_sim.log"; step_failed $LINENO; }
FFD_FRAME_GATE_CANARY=1 run pacing_sim_canary 2 --pacing-sim
[[ $(grep -c "check FAILED" "$OUT/pacing_sim_canary.log") -eq 20 ]] && echo "ok   B7 pacing canary (old frame gate): 20 of 20 cadences fail" ||
    { echo "FAIL B7 pacing canary passed"; grep "pacing-sim" "$OUT/pacing_sim_canary.log"; step_failed $LINENO; }
#     P6: 14 of the 20 run without vsync at 4,000 / 8,000 / 20,000 frames a second on 60 / 120 / 144 / 240 Hz (two of them: the driver reports
#     a vsync it does not do). FFD_CADENCE_CANARY=1 (the cadence locks without looking at the frame rate) must run away in 6 of them.
FFD_CADENCE_CANARY=1 run pacing_sim_canary2 2 --pacing-sim
[[ $(grep -c "check FAILED" "$OUT/pacing_sim_canary2.log") -eq 6 ]] && echo "ok   P6 pacing canary (locks at any frame rate): 6 cadences fail" ||
    { echo "FAIL P6 pacing canary passed"; grep "pacing-sim" "$OUT/pacing_sim_canary2.log"; step_failed $LINENO; }
# T10 (Milestone 149): the FPS Cap's rule (game/frame_cap.h: with vsync each picture stays up the same number of refreshes, the cap fitted
# to the monitor: 72 on 144, 82.5 on 165) on 59.94 / 60 / 75 / 100 / 120 / 144 / 165 / 240 Hz x 60 / 120 / uncapped, and 60 / 120 by the
# clock without vsync. FFD_CAP_CANARY=1 (plain 1 / cap deadlines under vsync) must break "60 on 144".
FFD_CAP_CANARY=1 run pacing_sim_canary3 2 --pacing-sim
grep -q "cap 60 on 144.00 Hz, vsync on: .*check FAILED" "$OUT/pacing_sim_canary3.log" && echo "ok   T10 cap canary (60 on 144 without the rule) found" ||
    { echo "FAIL T10 cap canary passed"; grep "pacing-sim: cap" "$OUT/pacing_sim_canary3.log"; step_failed $LINENO; }
# Milestone 150 (measured on the Windows build: VSync On whose swap returned at once gave 71 / 189 / 7,700 fps for 60 / 120 / uncapped on 240 Hz):
# 9 caps on 60 / 144 / 240 Hz with vsync on and a swap that does not wait: the rule's rate all the same (by deadlines). FFD_CAP_CANARY=trust (the
# pacer trusting the swap, as in M149) must fail all 9.
FFD_CAP_CANARY=trust run pacing_sim_canary4 2 --pacing-sim
[[ $(grep -c "(the swap does not wait).*check FAILED" "$OUT/pacing_sim_canary4.log") -eq 9 ]] && echo "ok   T10 cap canary (the swap trusted to wait): 9 of 9 fail" ||
    { echo "FAIL T10 cap canary (trust) passed"; grep "does not wait" "$OUT/pacing_sim_canary4.log"; step_failed $LINENO; }
# T37 (Milestone 170, the user's 62 fps at cap 60 on 240 Hz): a compositor's swap that returns 0..1 refresh before its refresh (always / half
# the time) on 60 / 120 / 144 / 165 / 240 Hz x caps 30 / 60 / 120 / 144 / uncapped: each picture held n refreshes (the pacer's absolute slots).
# FFD_CAP_CANARY=old (M150's sleep counted from the swap's return) must fail all 20 capped cases with n > 1.
FFD_CAP_CANARY=old run pacing_sim_canary5 2 --pacing-sim
[[ $(grep -cE "returns? early\).*check FAILED" "$OUT/pacing_sim_canary5.log") -eq 20 ]] && echo "ok   T37 cap canary (the old pacer): 20 of 20 fail" ||
    { echo "FAIL T37 cap canary (old) passed"; grep -E "returns? early" "$OUT/pacing_sim_canary5.log" | env -u LD_PRELOAD head; step_failed $LINENO; }
# T61 (Milestone 171, measured on the user's 240 Hz PC: uncapped in a borderless window gave 288 pictures a second and 32.85 logic ticks a
# second: ~10 % of the swaps return at once): 12 caps x monitors where 15 % of the swaps return at once and a picture that overtakes the queued
# one replaces it, plus the cadence alone with such frames. FFD_CAP_CANARY=t61 (no slots for one refresh a picture) must fail the 8 cases with
# n = 1; FFD_CADENCE_CANARY=k1 (every frame at least one refresh) must fail the 3 cadence cases and the 4 one-refresh caps on 120 / 144 Hz.
FFD_CAP_CANARY=t61 run pacing_sim_canary6 2 --pacing-sim
[[ $(grep -cE "return at once\).*check FAILED" "$OUT/pacing_sim_canary6.log") -eq 8 ]] && echo "ok   T61 cap canary (no slots at one refresh): 8 of 8 fail" ||
    { echo "FAIL T61 cap canary (t61) passed"; grep -E "return at once" "$OUT/pacing_sim_canary6.log" | env -u LD_PRELOAD head; step_failed $LINENO; }
FFD_CADENCE_CANARY=k1 run pacing_sim_canary7 2 --pacing-sim
[[ $(grep -cE "(swaps returning at once|return at once\)).*check FAILED" "$OUT/pacing_sim_canary7.log") -eq 7 ]] && echo "ok   T61 cadence canary (a period every frame): 7 fail" ||
    { echo "FAIL T61 cadence canary (k1) passed"; grep -E "at once" "$OUT/pacing_sim_canary7.log" | env -u LD_PRELOAD head; step_failed $LINENO; }
:
}
#  3. Field walk and battle at 240 Hz in a 2560x1600 window with +/- 1 ms swap jitter (--render-jitter), through the
#     vsync cadence: the drawn (snapped) hero / charas / battle actors step within 1 px of their constant per-frame
#     step (on screen and against the map), standing charas keep their exact offset to the tiles. The gate canary
#     must break the steps.
b7args="--mute --size 2560x1600 --render-hz 240 --render-jitter 1 --interp-check"
block b7_town
t_b7_town() {
run b7_town 0 --scene field --map 600 --no-encounters $b7args --replay "$OUT/interp_walk.txt"
:
}
block b7_battle
t_b7_battle() {
run b7_battle 0 --scene field --battle 1 $b7args --replay "$OUT/interp_battle.txt"
:
}
block b7_town_canary
t_b7_town_canary() {
FFD_FRAME_GATE_CANARY=1 run b7_town_canary 0 --scene field --map 600 --no-encounters $b7args --replay "$OUT/interp_walk.txt"
:
}
block b7_battle_canary
t_b7_battle_canary() {
FFD_FRAME_GATE_CANARY=1 run b7_battle_canary 0 --scene field --battle 1 $b7args --replay "$OUT/interp_battle.txt"
:
}
b7chk() { awk -v g="$2" '$1=="interp:" && $2=="screen" && $3==g":" {n=$4} END{print n+0}' "$OUT/$1.log"; }
block b7_check b7_town b7_battle b7_town_canary b7_battle_canary
t_b7_check() {
for cfg in "b7_town:hero:1000" "b7_town:chara:4000" "b7_battle:actor:5000"; do
    IFS=: read -r lg grp min <<<"$cfg"
    n=$(b7chk "$lg" "$grp")
    if [[ $n -ge $min ]] && grep -q "^interp: .*check passed" "$OUT/$lg.log" &&
        grep -qE "^interp: screen $grp: .*\(0 over 1\).*\(0 over 1\), [0-9]+ still, 0 tile-offset" "$OUT/$lg.log"; then
        echo "ok   B7 $lg $grp: $n steps, $(grep -oP "^interp: screen $grp: [0-9]+ steps checked, \K.*" "$OUT/$lg.log")"
    else
        echo "FAIL B7 $lg $grp ($n steps, want >= $min)"; grep "^interp: screen\|check" "$OUT/$lg.log" | head -6; step_failed $LINENO
    fi
done
for lg in b7_town_canary b7_battle_canary; do
    grep -q "^interp: .*check FAILED" "$OUT/$lg.log" && grep -qE "^interp: screen [a-z]+: .*\([1-9][0-9]* over 1\)" "$OUT/$lg.log" &&
        echo "ok   B7 canary $lg (old frame gate): steps broken" || { echo "FAIL B7 canary $lg passed"; step_failed $LINENO; }
done
:
}

# 7. Images, have the window size, and are not blank (after every block that takes a picture).
# T71 (Milestone 194): THE TITLE'S (C) AT THE PIXEL FONT'S SIZE -- the copyright line's sign cell 0xa8 drawn at one layout px per i-mode px
# (i-mode's own drawing, no new picture) beside the pixel font's capitals: its height = the capitals' +-1 px, its bottom on their baseline,
# one font space before "SQUARE" (MainLive::DrawCall kCell / kCellW; the verified TitleSceneDraw untouched). Canary FFD_T71_CANARY=1 (the old
# 2 x sign) -> the check fails.
printf '%s\n' '400 screenshot build/test/t71_title.png' '404 quit' >"$OUT/t71.txt"
printf '%s\n' '404 quit' >"$OUT/t71_c.txt"
block t71
t_t71() {
local c
t71_check() {  # t71_check <log>: "t71: sign W x H at X,TOP; capitals A..B"
    env -u LD_PRELOAD awk -F'[ x,.;]+' '/^t71: sign / { n++; w = $3; h = $4; top = $7; a = $9; b = $10
        cap = b - a + 1; d = h - cap; if (d < -1 || d > 1 || top + h - 1 != b) { printf "t71: sign %d x %d at top %d vs capitals %d..%d\n", w, h, top, a, b; bad++ } }
        END { if (!n) print "t71: no sign drawn"; exit (!n || bad) }' "$1"; }
FFD_T71_LOG=1 run t71 0 --mute --replay "$OUT/t71.txt"
t71_check "$OUT/t71.log" || { echo "FAIL t71: the (C) not at the font's size"; step_failed $LINENO; }
grep -m1 '^t71: sign' "$OUT/t71.log"
FFD_T71_LOG=1 FFD_T71_CANARY=1 run t71_canary 0 --mute --replay "$OUT/t71_c.txt"
if t71_check "$OUT/t71_canary.log" >/dev/null; then echo "FAIL t71 canary not caught"; step_failed $LINENO; else echo "ok   t71 canary caught"; fi
:
}
# T109's field part (Milestone 194): THE FIELD'S ONE-LINE WINDOWS SIT LEVEL -- text_room's "level" rule (the ink with its shadow 4 / 4 i-mode
# px inside a one-line window <= 24 i-mode px, +-1) now also over the field's windows ("fieldwin": the speaker's name box, the gil box):
# both were 3 / 5 (their cells centred) and moved 1 i-mode px down (field_scene.cpp WinGfx text_dy / money_dy). The runs: the gil box (map
# 506) and a speaker's name (the shop of map 2517) at 640 x 384, 1280 x 720 and 240 Hz; each must log its level line and 0 violations.
# Canary FFD_TEXTROOM_CANARY=fieldlevel (the old places) -> "level" violations.
printf '%s\n' '80 press up 2' '100 press confirm' '160 quit' >"$OUT/t109f_t81.txt"
printf '%s\n' '80 press up 2' '100 press confirm' '340 press confirm' '400 press confirm' '700 quit' >"$OUT/t109f_shop.txt"
awk '{ $1 = $1 * 4; print }' "$OUT/t109f_t81.txt" >"$OUT/t109f_t81h.txt"  # (replay times are frames: x 4 at 240 Hz)
awk '{ $1 = $1 * 4; print }' "$OUT/t109f_shop.txt" >"$OUT/t109f_shoph.txt"
block t109f
t_t109f() {
local n a
for n in "gil 640x384 --map 506 --pos 4,6 --gil 1234 t81" "gil_w 1280x720 --map 506 --pos 4,6 --gil 1234 t81" \
         "gil_240 640x384 --map 506 --pos 4,6 --gil 99999999 t81h --render-hz 240" \
         "name 640x384 --map 2517 --pos 4,6 --gil 0 shop" "name_240 640x384 --map 2517 --pos 4,6 --gil 0 shoph --render-hz 240"; do
    read -r -a a <<<"$n"
    FFD_TEXTROOM_LEVEL=1 FFD_SAVE_DIR="$PWD/$OUT/t109f_s_${a[0]}" run "t109f_${a[0]}" 0 --scene field --no-encounters --mute --size "${a[1]}" "${a[@]:2:6}" \
        "${a[@]:9}" --replay "$OUT/t109f_${a[8]}.txt"
    grep -qE "^textroom: [1-9][0-9]* texts in windows, 0 violations" "$OUT/t109f_${a[0]}.log" || { grep '^textroom' "$OUT/t109f_${a[0]}.log" | head -3; echo "FAIL t109f ${a[0]}: TEXT ROOM"; step_failed $LINENO; }
    grep -qE "^textroom: level fieldwin '[^']+' above 4 below 4 " "$OUT/t109f_${a[0]}.log" || { echo "FAIL t109f ${a[0]}: no level one-line field window seen"; step_failed $LINENO; }
done
FFD_TEXTROOM_CANARY=fieldlevel FFD_SAVE_DIR="$PWD/$OUT/t109f_s_c" run t109f_canary 0 --scene field --no-encounters --mute --map 2517 --pos 4,6 --replay "$OUT/t109f_shop.txt"
if grep -qE "^textroom: .* 0 violations" "$OUT/t109f_canary.log"; then echo "FAIL t109f canary not caught"; step_failed $LINENO; else echo "ok   t109f canary caught"; fi
:
}
# T119 (6) (Milestone 194): THE CONTROLS PAGE LISTS EVERY KEY THE PAD CODE READS -- the page-only keys were missing (Y: back on the top menu /
# save / questions, Change while picking a member, the Magic / Ability sort, the shop's item details, the name entry's Default; Select:
# Change on the top menu, the Item sort, Save / Load's delete, Settings' next tab; Start: Item's Use / Discard, the name entry's OK, the
# title; the field's questions: Start / Y). New rows in game/pad_layout's one table (the page draws it). tools/check_controls.py: every
# (file, key) read in src/game against the rows (0 unlisted), canary --drop ListSort -> fails; the page itself by the pad at 640 x 384:
# Field -> Menus, scrolled to its end, TEXT ROOM 0 violations, screenshots build/test/t119c_*.png.
printf '%s\n' '40 press menu' '60 press down' '65 press down' '70 press down' '85 press confirm' '100 press confirm' '120 press right' '140 press cancel' \
    '160 press down' '170 press confirm' '200 press cancel' '220 press down' '230 press confirm' '260 press r' '266 press r' '272 press r' '300 press l' \
    '306 press l' '312 press l' '320 press down' '326 press down' '332 press down' '338 press down' '344 press down' '350 press down' '360 press confirm' \
    '380 screenshot build/test/t119c_field.png' '390 press r' '396 press r' '420 screenshot build/test/t119c_menus0.png' '430 press down 60' \
    '500 screenshot build/test/t119c_menus1.png' '510 press down 160' '690 screenshot build/test/t119c_menus2.png' '700 quit' | late >"$OUT/t119c.txt"
block t119c
t_t119c() {
env -u LD_PRELOAD python3 tools/check_controls.py >"$OUT/t119c.check" 2>&1 && env -u LD_PRELOAD tail -1 "$OUT/t119c.check" ||
    { cat "$OUT/t119c.check"; echo "FAIL t119c: a key the Controls page does not list"; step_failed $LINENO; }
if env -u LD_PRELOAD python3 tools/check_controls.py --drop ListSort >/dev/null 2>&1; then echo "FAIL t119c canary not caught"; step_failed $LINENO
else echo "ok   t119c canary caught"; fi
FFD_SAVE_DIR="$PWD/$OUT/t119c_s" run t119c 0 --scene field --no-encounters --mute --party 0,6,1,7 --size 640x384 --replay "$OUT/t119c.txt"
grep -qF "config: controls Menus" "$OUT/t119c.log" || { echo "FAIL t119c: the Menus group not reached"; step_failed $LINENO; }
env -u LD_PRELOAD awk '/^config: controls scroll / { if ($4 == $6) end = 1 } END { exit !end }' "$OUT/t119c.log" ||
    { echo "FAIL t119c: the Menus group not scrolled to its end"; grep 'controls scroll' "$OUT/t119c.log" | env -u LD_PRELOAD tail -2; step_failed $LINENO; }
grep -qE "^textroom: [1-9][0-9]* texts in windows, 0 violations" "$OUT/t119c.log" || { grep '^textroom' "$OUT/t119c.log" | head -3; echo "FAIL t119c: TEXT ROOM"; step_failed $LINENO; }
:
}
# T122 (Milestone 194): EVERY BATTLE WITH DIALOGUE, SEEN WHOLE. tools/t122_list.py walks every formation's scripts (bsc.dat, battle_sweep.py's
# walker): 167 formations show a line (ops 12 top / 15 bottom), 69 distinct sets of lines, 372 lines. Each set's first formation runs as the
# battle sweep's "form" plan (the party kept up, the monsters' HP cut at 1000 / 1600 / 2200 / 2800 steps so the HP-bound lines come; the
# messages taken by Confirm as the pad's key) WITH its drawing (FFD_SWEEP_DRAW=1), in 6 shards: emu_ticks 0 differences on every battle, TEXT
# ROOM 0 violations, tools/check_t122.py: every started line drawn whole (top bar or bottom window, its words in order, no word cut, none
# skipped). Played by the pad at 60 / 240 Hz: Cocytus (10 / 176) by A only, the same checks. Its finds fixed (M194): the bottom page moves
# left when its longest pixel-font line would run out of the window (0 / 156 "We will eliminate ..."), a too-long top line breaks at a word
# (9 / 181), the party window decided again when a script's guest joins (5 / 40 "D. Knight"), the sweep's drawing closes each text-room
# frame. Canaries: FFD_T122_CANARY=cut / skip (check_t122.py), wide / topwide, FFD_ROW_CANARY=join (TEXT ROOM).
t122_forms() {  # t122_forms <shard> <of>: the formations of one shard ("form:C/F,...")
    env -u LD_PRELOAD PYTHONPATH="$PYLIB" python3 tools/t122_list.py orig/android/assets/main.obb --first |
        env -u LD_PRELOAD awk -v k="$1" -v n="$2" '/formation [0-9]+ script/ { f = "form:" $3 "/" $5; if (!(f in s)) { s[f] = 1; if (i++ % n == k) o = o (o ? "," : "") f } } END { print o }'
}
t122_sweep() {  # t122_sweep <name> <formations> [env...]: the sweep with drawing; its log, its emu result
    local name=$1 forms=$2; shift 2
    rm -rf "$OUT/$name"
    env -u LD_PRELOAD "$@" FFD_SWEEP_DRAW=1 FFD_T122_LOG=1 FFD_TEXTROOM_LOG=1 PYTHONPATH="$PYLIB:tools/parity" timeout -k 5 900 python3 tools/parity/battle_sweep.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "${BUILD:-build/debug}/ffd" "$OUT/$name" --group form --only "$forms" \
        --jobs 2 --keep >"$OUT/$name.log" 2>&1
}
t122_shard() {
    local k=$1
    t122_sweep "t122_$k" "$(t122_forms "$k" 6)" || { echo "FAIL t122_$k: a battle differs from the original"; grep -m 6 -E 'DIFF|FAULT' "$OUT/t122_$k.log"; env -u LD_PRELOAD tail -2 "$OUT/t122_$k.log"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/t122_$k.log"
    env -u LD_PRELOAD python3 tools/check_t122.py "$OUT"/t122_"$k"/b*/ffd.log --min 10 >"$OUT/t122_$k.check" 2>&1 && env -u LD_PRELOAD tail -1 "$OUT/t122_$k.check" ||
        { cat "$OUT/t122_$k.check"; echo "FAIL t122_$k: a line not drawn whole"; step_failed $LINENO; }
    env -u LD_PRELOAD awk '/^textroom: [0-9]+ texts in windows/ { n++; v += $6 } END { if (!n || v) { printf "t122: %d runs, %d TEXT ROOM violations\n", n, v; exit 1 } }' \
        "$OUT"/t122_"$k"/b*/ffd.log || { grep -h '^textroom: battle' "$OUT"/t122_"$k"/b*/ffd.log | head -4; echo "FAIL t122_$k: TEXT ROOM"; step_failed $LINENO; }
}
block t122_0
t_t122_0() { t122_shard 0; :; }
block t122_1
t_t122_1() { t122_shard 1; :; }
block t122_2
t_t122_2() { t122_shard 2; :; }
block t122_3
t_t122_3() { t122_shard 3; :; }
block t122_4
t_t122_4() { t122_shard 4; :; }
block t122_5
t_t122_5() { t122_shard 5; :; }
env -u LD_PRELOAD awk 'BEGIN { for (c = 60; c <= 3000; c += 10) { print c " press confirm"; if (c == 700) print "700 screenshot build/test/t122_cocytus.png" }
    print "3100 quit" }' >"$OUT/t122_pad.txt"
env -u LD_PRELOAD awk '{ $1 = $1 * 4; sub("t122_cocytus", "t122_cocytus240"); print }' "$OUT/t122_pad.txt" >"$OUT/t122_pad240.txt"
block t122 t122_0 t122_1 t122_2 t122_3 t122_4 t122_5
t_t122() {
local c n f
n=$(env -u LD_PRELOAD PYTHONPATH="$PYLIB" python3 tools/t122_list.py orig/android/assets/main.obb | env -u LD_PRELOAD tail -1)
echo "$n"
env -u LD_PRELOAD python3 tools/check_t122.py "$OUT"/t122_[0-5]/b*/ffd.log --min 300 | env -u LD_PRELOAD tail -1 || { echo "FAIL t122: fewer than 300 lines checked"; step_failed $LINENO; }
env -u LD_PRELOAD awk '/^battle: script message/ { s[$4] = 1 } END { print "t122: " length(s) " distinct lines started over the 69 battles" }' "$OUT"/t122_[0-5]/b*/ffd.log
# the pad: Cocytus by A only, at 60 and 240 Hz
FFD_T122_LOG=1 FFD_BTL_SEED=1 FFD_BTL_TRACE="$OUT/t122_pad.btl" run t122_pad 0 --scene field --chapter 10 --battle 176 --mute --replay "$OUT/t122_pad.txt"
FFD_T122_LOG=1 FFD_BTL_SEED=1 run t122_pad240 0 --scene field --chapter 10 --battle 176 --mute --render-hz 240 --replay "$OUT/t122_pad240.txt"
for f in t122_pad t122_pad240; do
    env -u LD_PRELOAD python3 tools/check_t122.py "$OUT/$f.log" --min 8 | env -u LD_PRELOAD tail -1 || { echo "FAIL $f: a line not drawn whole"; step_failed $LINENO; }
    grep -qE "^textroom: [1-9][0-9]* texts in windows, 0 violations" "$OUT/$f.log" || { grep '^textroom' "$OUT/$f.log" | head -3; echo "FAIL $f: TEXT ROOM"; step_failed $LINENO; }
done
env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_ticks.py orig/android/lib/arm64-v8a/libjniproxy.so \
    orig/android/assets/main.obb "$OUT/t122_pad.btl" >"$OUT/emu_t122_pad.log" 2>&1 && grep -qP "^emu_ticks: [1-9]\d{2,} steps compared, .* 0 mismatches" "$OUT/emu_t122_pad.log" &&
    echo "ok   t122_pad: $(env -u LD_PRELOAD tail -1 "$OUT/emu_t122_pad.log")" || { echo "FAIL t122_pad: the battle on the original"; tail -3 "$OUT/emu_t122_pad.log"; step_failed $LINENO; }
for c in cut skip; do
    FFD_T122_LOG=1 FFD_T122_CANARY=$c FFD_BTL_SEED=1 run "t122_canary_$c" 0 --scene field --chapter 10 --battle 176 --mute --replay "$OUT/t122_c.txt"
    env -u LD_PRELOAD python3 tools/check_t122.py "$OUT/t122_canary_$c.log" --expect-fail | env -u LD_PRELOAD tail -1 || { echo "FAIL t122 canary $c not caught"; step_failed $LINENO; }
done
:
}
env -u LD_PRELOAD grep -v screenshot "$OUT/t122_pad.txt" >"$OUT/t122_c.txt"
block t122_canary
t_t122_canary() {
local c
for c in "wide form:0/156 FFD_T122_CANARY=wide" "topwide form:9/181 FFD_T122_CANARY=topwide" "join form:5/40 FFD_ROW_CANARY=join"; do
    read -r -a a <<<"$c"
    t122_sweep "t122_canary_${a[0]}" "${a[1]}" "${a[2]}" || true
    if env -u LD_PRELOAD awk '/^textroom: [0-9]+ texts in windows/ { v += $6 } END { exit v > 0 }' "$OUT"/t122_canary_"${a[0]}"/b*/ffd.log; then
        echo "FAIL t122 canary ${a[0]} not caught"; step_failed $LINENO
    else echo "ok   t122 canary ${a[0]} caught"; fi
done
:
}
block check_images
for b in "${BLOCKS[@]}"; do
    [[ $b =~ ^t_(check_images|obb_verify|audio_verify|audit_events|parity_inventory|silent_scan|openings|interp_.*|b7_.*)$ ]] ||
        NEEDS[t_check_images]+=" ${b#t_}"
done
t_check_images() {
python3 -I - "$OUT" <<'PY' || { echo "FAIL image checks (the assertion above)"; step_failed $LINENO; }
import hashlib, struct, sys, zlib
out = sys.argv[1]

def png_rgba(path):
    """Minimal stdlib PNG reader: 8-bit RGBA, non-interlaced (what we write)."""
    b = open(path, 'rb').read()
    assert b[:8] == b'\x89PNG\r\n\x1a\n', path
    w, h, depth, ctype, _, _, lace = struct.unpack('>IIBBBBB', b[16:29])
    assert (depth, ctype, lace) == (8, 6, 0), (path, depth, ctype, lace)
    pos, idat = 8, b''
    while pos < len(b):
        n = struct.unpack('>I', b[pos:pos+4])[0]
        if b[pos+4:pos+8] == b'IDAT': idat += b[pos+8:pos+8+n]
        pos += 12 + n
    raw, stride = zlib.decompress(idat), w * 4
    px, prev = bytearray(), bytearray(stride)
    for y in range(h):
        f, line = raw[y*(stride+1)], bytearray(raw[y*(stride+1)+1:(y+1)*(stride+1)])
        for i in range(stride):
            a = line[i-4] if i >= 4 else 0; c = prev[i-4] if i >= 4 else 0; u = prev[i]
            if f == 1: line[i] = (line[i] + a) & 255
            elif f == 2: line[i] = (line[i] + u) & 255
            elif f == 3: line[i] = (line[i] + ((a + u) >> 1)) & 255
            elif f == 4:
                p = a + u - c; pa, pb, pc = abs(p-a), abs(p-u), abs(p-c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else u if pb <= pc else c)) & 255
        px += line; prev = line
    return w, h, bytes(px)

def png_palette(path):
    """PLTE colours of an indexed PNG (the extracted i-mode sheets)."""
    b = open(path, 'rb').read()
    pos = 8
    while pos < len(b):
        n = struct.unpack('>I', b[pos:pos+4])[0]
        if b[pos+4:pos+8] == b'PLTE':
            d = b[pos+8:pos+8+n]
            return {d[i:i+3] for i in range(0, n, 3)}
        pos += 12 + n
    raise AssertionError((path, 'no PLTE'))

def check_screen(path, w, h, must_contain=()):
    pw, ph, px = png_rgba(path)
    assert (pw, ph) == (w, h), (path, pw, ph)
    pixels = [px[i:i+3] for i in range(0, len(px), 4)]
    distinct = len(set(pixels[::97]))
    # "content" = clearly brighter than the dark gradient background
    ratio = sum(1 for p in pixels[::7] if max(p) > 60) / len(pixels[::7])
    assert distinct > 50 and ratio > 0.05, (path, 'looks blank', distinct, ratio)
    have = set(pixels)
    for rgb in must_contain:
        assert bytes(rgb) in have, (path, 'missing colour', rgb)
    print(f'ok   {path} {pw}x{ph}, {distinct} sampled colours, {ratio:.1%} non-blank')

# Boot frame 60 = SQUARE ENIX on white: only needs to be non-blank.
check_screen("build/boot.png", 1280, 720)
check_screen(out + '/replay_55.png', 1280, 720)
check_screen(out + '/replay_final.png', 1280, 720)
# Game flow: the logos, the title (prompt), the menu and the field must render.
check_screen(out + '/game_se.png', 1280, 720)
check_screen(out + '/game_matrix.png', 1280, 720)
check_screen(out + '/game_title.png', 1280, 720)
check_screen(out + '/game_menu.png', 1280, 720)
check_screen(out + '/town.png', 1280, 720)
check_screen(out + '/town_npc.png', 1280, 720)
check_screen(out + '/opening_move.png', 1280, 720)
check_screen(out + '/battle.png', 1280, 720)
check_screen(out + '/encounter_fx.png', 1280, 720)
check_screen(out + '/encounter_android.png', 1280, 720)
check_screen(out + '/battle_android.png', 1280, 720)
check_screen(out + '/battle_magic.png', 1280, 720)
check_screen(out + '/battle_result.png', 1280, 720)
for name in ('battle_cmd', 'battle_spell', 'battle_target', 'battle_win'):
    check_screen(out + '/' + name + '.png', 1280, 720)
# The menu frames differ from each other (the command list, the spell page, the target choice).
shots = [png_rgba(out + '/' + n + '.png')[2] for n in ('battle_cmd', 'battle_spell', 'battle_target')]
assert shots[0] != shots[1] and shots[1] != shots[2], 'battle menu frames identical'
print('ok   battle menu frames distinct')
check_screen(out + '/battle_goblin.png', 1280, 720)
# Post-checkpoint: the hero (red tunic) is drawn at the centre of the world
# map after map 400's scene and after a battle (0 such pixels when hidden).
for path in ('build/post_checkpoint.png', out + '/post_checkpoint_battle.png'):
    check_screen(path, 1280, 720)
    w, h, px = png_rgba(path)
    red = sum(1 for y in range(h * 2 // 5, h * 3 // 5) for x in range(w * 9 // 20, w * 11 // 20)
              if px[(y * w + x) * 4] > 150 and px[(y * w + x) * 4 + 1] < 70 and px[(y * w + x) * 4 + 2] < 70)
    assert red >= 60, (path, 'hero not visible', red)
    print(f'ok   {path} hero visible ({red} tunic pixels)')
_, _, lp = png_rgba(out + '/opening_logo.png')
lc = len(set(lp[i:i+3] for i in range(0, len(lp), 4 * 13)))
assert lc > 40, ('opening_logo.png: title logo not drawn', lc)
print(f'ok   {out}/opening_logo.png title logo, {lc} sampled colours')
check_screen(out + '/opening_end.png', 1280, 720)
# Opening crawl: PALETTE script mode 3 (PaletteCtrl GL_BLEND, colour 0000c8
# times the white clear chip 17 that fills the off-map cells) -- the whole
# view is the Android blue, with the white story text in the middle.
w, h, op = png_rgba(out + '/game_opening.png')
def opx(x, y):
    i = (y * w + x) * 4
    return tuple(op[i:i+3])
for pt in [(4, 4), (w - 5, 4), (4, h - 5), (w - 5, h - 5), (w // 2, h - 40)]:
    r, g, b = opx(*pt)
    assert r < 16 and g < 16 and 180 <= b <= 215, ('game_opening.png not blue at', pt, (r, g, b))
white = sum(1 for y in range(h // 4, h * 3 // 4, 2) for x in range(0, w, 2) if min(opx(x, y)) > 200)
assert white > 500, ('game_opening.png: story text missing', white)
print(f'ok   {out}/game_opening.png blue crawl background, {white} text samples')
check_screen(out + '/yes_no.png', 1280, 720)
check_screen('build/field_test.png', 1280, 720)

def check_no_bars(path):
    """Zero black bars: every window edge strip must be drawn (no pure-black
    letterbox / pillarbox columns or rows)."""
    w, h, px = png_rgba(path)
    def dark(x, y):
        i = (y * w + x) * 4
        return max(px[i:i+3]) < 8
    strips = {'left': [(x, y) for x in range(4) for y in range(0, h, 3)],
              'right': [(w - 1 - x, y) for x in range(4) for y in range(0, h, 3)],
              'top': [(x, y) for y in range(4) for x in range(0, w, 3)],
              'bottom': [(x, h - 1 - y) for y in range(4) for x in range(0, w, 3)]}
    for name, pts in strips.items():
        frac = sum(dark(x, y) for x, y in pts) / len(pts)
        assert frac < 0.02, (path, name, 'edge is black: bars?', frac)
    print(f'ok   {path} no black bars on any edge')

for path, w, h in [(out + '/game_menu.png', 1280, 720), ('build/field_test.png', 1280, 720),
                   (out + '/title_1610.png', 1280, 800), (out + '/title_219.png', 2520, 1080),
                   (out + '/field_1610.png', 1280, 800), (out + '/field_219.png', 2520, 1080),
                   (out + '/field_pp.png', 1366, 768)]:
    check_screen(path, w, h)
    check_no_bars(path)
import os
# i-mode pixel art on screen: GL_NEAREST keeps every texel colour exact, so
# nearly all of build/field_test.png must use colours of the i-mode tileset
# + Sol sheets (a filtered or Android-art frame mixes in thousands of others).
# The world map is drawn in the 3D view (common event 261): distance fog
# blends colours from eye depth 386 on, so only the near bottom rows (eye
# depth < 360 at the default tilt) are compared.
if os.path.isdir('assets/imode/chapter1_v1.0.0'):
    pal = set()
    for f in ('sp/tilesets/z12_0.png', 'sp/tilesets/z12_3_0.png', 'sp/field_sprites/z11_004.png'):
        pal |= png_palette('assets/imode/chapter1_v1.0.0/' + f)
    w, h, px = png_rgba('build/field_test.png')
    near = int(h * 0.9) * w * 4
    pix = [px[i:i+3] for i in range(near, len(px), 4 * 5)]
    ratio = sum(1 for p in pix if p in pal) / len(pix)
    assert ratio > 0.97, ('field_test.png: i-mode palette match only', ratio)
    print(f'ok   build/field_test.png {ratio:.1%} of pixels are exact i-mode palette colours')
# In-game menu (Milestone 138: i-mode's look): the 8 band colours of i-mode's window box (jar class j) cover the windows, the rest is the
# black i-mode clears with (was: the port's navy panels over 60% of the screen).
w, h, px = png_rgba(out + '/menu.png')
bands = {bytes((56 - i * 40 // 7, 56 - i * 40 // 7, 160 - i * 72 // 7)) for i in range(8)}
cells = range(0, len(px), 4 * 7)
band = sum(1 for i in cells if bytes(px[i:i+3]) in bands)
black = sum(1 for i in cells if bytes(px[i:i+3]) == bytes(3))
assert band > len(cells) * 0.3 and black > len(cells) * 0.2, ('menu.png: not the i-mode menu', band, black, len(cells))
print(f'ok   {out}/menu.png i-mode window bands cover {band / len(cells):.0%}, black {black / len(cells):.0%}')
# Mini map: top-right box with the player's green (0,255,0) cell, the
# terrain greys and at least one yellow (255,255,0) town marker.
w, h, px = png_rgba(out + '/minimap.png')
green = yellow = grey = 0
for y in range(0, h // 2):
    for x in range(w * 2 // 3, w):
        i = (y * w + x) * 4
        r, g, b = px[i], px[i+1], px[i+2]
        # (Milestone 106: the verified 62 % opacity, the field shows through; the box is 120 x 120 at (514, 52))
        if not (931 <= x < 1111 and 150 <= y < 330): continue
        if g > 200 and r < 110 and b < 60: green += 1
        elif r > 180 and g > 180 and b < 80: yellow += 1
        elif abs(r - g) < 30 and abs(g - b) < 30 and 40 < r < 210: grey += 1
assert green >= 4 and yellow >= 4 and grey > 5000, ('minimap.png', green, yellow, grey)
print(f'ok   {out}/minimap.png mini map: {green} player, {yellow} town, {grey} terrain pixels')
# Sky: the top rows are the blue sky gradient (airship tilt and the default
# tilt on the port's taller views), and the 3D pass ends where the fog
# saturates, so no wide band of flat fog colour separates the sky from the
# ground (the "broken sky" the far clip at 1024 left). The fog colour is
# Set3DFog's reading of GetColor(192, 208, 255, 0xff): (208, 255, 255).
def fog_band(path):
    w, h, px = png_rgba(path)
    run = best = 0
    for y in range(h):
        i = (y * w + w // 3) * 4
        r, g, b = px[i], px[i+1], px[i+2]
        run = run + 1 if abs(r - 208) <= 6 and abs(g - 255) <= 6 and abs(b - 255) <= 6 else 0
        best = max(best, run)
    return w, h, px, best
# Airship tilt (--oblique 80): the sky backdrop above the horizon. On foot
# (the default 40) the ground fills the view to the top edge like the
# Android field: no sky, no band of fog colour.
for path, sky in ((out + '/sky.png', True), (out + '/sky_android.png', True), ('build/field_test.png', False)):
    w, h, px, band = fog_band(path)
    top = [tuple(px[(4 * w + x) * 4:(4 * w + x) * 4 + 3]) for x in range(0, w // 2, 16)]
    blue = sum(1 for r, g, b in top if b > 200 and b > r + 80)
    if sky:
        assert blue == len(top), (path + ': no blue sky at the top', top[:3])
    else:
        assert blue == 0, (path + ': sky visible on foot', top[:3])
    # The airship tilt (Milestone 106, the verified Set3DMode / Set3DFog at oblique 80 on the port's 480-row view): the
    # eye is d = 463.5 away at 30 degrees, the fog is full at depth d + 192 sin 70 = 644 (75 px over the centre) and the
    # ground ends at depth 858 (123 px): 48 px = 72 window rows of fog colour, and 31 of Android's sky's own haze below +-6. The i-mode
    # sky fades into the fog (T2, Milestone 125): smoothstep over 12 px above the line and those 48 = 90 rows, from about (190, 220, 247): within 6 of the
    # fog's (208, 255, 255) where 35 (1 - s) < 6, s > 0.83, the last quarter: 23 rows, and the first ground rows, under 5. No flat band is left.
    lo, hi = ((95, 111) if 'android' in path else (18, 30)) if sky else (0, 40)
    assert lo <= band < hi, (path + ': flat fog band', band, 'rows; expected', lo, hi)
    print(f'ok   {path} {"sky" if sky else "ground"} at the top, fog band {band} rows')
# The opening crawl: white text on black.
w, h, px = png_rgba(out + '/game_opening.png')
bright = sum(1 for i in range(0, len(px), 4 * 3) if px[i] > 200 and px[i+1] > 200)
assert bright > 500, ('game_opening.png: no crawl text', bright)
print(f'ok   {out}/game_opening.png story crawl text visible ({bright} sampled bright pixels)')
w, h, px = png_rgba(out + '/escape.png')
assert (w, h) == (1280, 720), ('escape.png', w, h)
print('ok   escape.png 1280x720 after Esc -> windowed')
if os.path.exists(out + '/field_imode.png'):
    check_screen(out + '/field_imode.png', 1280, 720)
    check_no_bars(out + '/field_imode.png')

# Mascot palette colours (moogle fur, chocobo yellow) must reach the screen
# unfiltered: proves ICP palette decode + GL_NEAREST at integer scale.
check_screen('build/icp_test.png', 1280, 720, must_contain=[(248, 248, 248), (247, 240, 129)])

# Decoded res/raw ICP sheets, pixel-exact (cross-checked against an
# independent Python port of LoadICPDataBuffer when the hashes were recorded).
want = {'moogle.png': 'dff3fad2cb671a631c17c20eef7b9fa7a4e222e29e8876d597355614b848b0cf',
        'r_chocobo.png': 'a56218bcf8cca459676da7d5f1ee5f55ee61c2e42140618fe488b85ae6e13b5b'}
for name, digest in want.items():
    w, h, px = png_rgba(f'{out}/raw_dump/{name}')
    assert (w, h) == (250, 300), (name, w, h)
    got = hashlib.sha256(px).hexdigest()
    assert got == digest, (name, got)
    print(f'ok   raw_dump/{name} {w}x{h} sha256 matches')
PY
:
}

SUITES=()

# 6. Parity and event coverage (CLAUDE.md 1-to-1 binary parity rule).
# 6a. EventSystem::Support() matches Exec()'s switch.
env -u LD_PRELOAD python3 -I tools/check_op_support.py || step_failed $LINENO
# 6b. GetRand: the port's BSD random() equals libc random() bit for bit.
env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/check_rand.cpp src/game/game_rand.cpp \
    -o "$OUT/check_rand" && env -u LD_PRELOAD "$OUT/check_rand" || { echo "FAIL check_rand"; step_failed $LINENO; }
# 6c. BattleClass formulas vs the original ARM64 code under unicorn:
#     CalcPhysicAttackDmg, IsPhysicAttackHit, CalcMyTimer.
PYLIB="$PWD/build/pylib"
if ! env -u LD_PRELOAD PYTHONPATH="$PYLIB" python3 -c 'import unicorn, elftools' 2>/dev/null; then
    env -u LD_PRELOAD pip install -q --target "$PYLIB" unicorn pyelftools >/dev/null 2>&1 || true
fi
env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/battle_cases.cpp src/game/battle_formula.cpp \
    src/fs/item_data.cpp -o "$OUT/battle_cases" || step_failed $LINENO
if env -u LD_PRELOAD PYTHONPATH="$PYLIB" python3 -c 'import unicorn, elftools' 2>/dev/null; then
    suite_battle() {
    env -u LD_PRELOAD PYTHONPATH="$PYLIB" bash tools/parity/emu_fast.sh tools/parity/emu_battle.py orig/android/lib/arm64-v8a/libjniproxy.so \
        "$OUT/battle_cases" $(n 500) >"$OUT/emu_battle.log" 2>&1 || { echo "FAIL emu_battle"; tail -5 "$OUT/emu_battle.log"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/emu_battle.log"
    }
    suite_speed() {
    # 6c'. The original game data booted under unicorn (emu_core.Emu.boot:
    #      LoadBootData on main.obb). emu_speed: InitBtl with a write-watch on
    #      BattleClass+0x7de0 for each config speed index; emu_magic:
    #      CalcMagicDmg on real + synthetic magic records (callees injected),
    #      and fs::MagicTable vs the emulated LoadMagicData table.
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_speed.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/battle_cases" \
        >"$OUT/emu_speed.log" 2>&1 || { echo "FAIL emu_speed"; tail -8 "$OUT/emu_speed.log"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/emu_speed.log"
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_magic.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/battle_cases" $(n 3000) \
        >"$OUT/emu_magic.log" 2>&1 || { echo "FAIL emu_magic"; tail -8 "$OUT/emu_magic.log"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -2 "$OUT/emu_magic.log"
    }
    suite_member() {
    # 6c''. MEMBER_STATUS ability code (game/member_ability.cpp) under
    #       unicorn: the six boot_data tables byte for byte, then 3000 random
    #       cases of IsMagicLearn, InitMemberAbilitySlot, AddPassiveAbility,
    #       SetMemberPassiveAbility, SetMemberMgcLearnParam,
    #       MakeListToCommand, MakeList_Mgc, AddMemberSlotAbility, the
    #       SetJobStatus slot count and SetMemberEquipStatus's passive part
    #       (whole 0x4c4-byte member images + the menu-list region), and the
    #       boot roster's Counter rate (Sol: 50).
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/member_cases.cpp \
        src/game/member_ability.cpp -o "$OUT/member_cases" || step_failed $LINENO
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_member.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/member_cases" $(n 3000) \
        >"$OUT/emu_member.log" 2>&1 || { echo "FAIL emu_member"; tail -8 "$OUT/emu_member.log"; step_failed $LINENO; }
    grep -qF "emu_member: boot roster: Sol Counter rate (+0x13c) = 50" "$OUT/emu_member.log" || { echo "FAIL emu_member: Sol counter"; step_failed $LINENO; }
    [[ $(grep -c "^emu_member: table .*: ok$" "$OUT/emu_member.log") -eq 6 ]] || { echo "FAIL emu_member: tables"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/emu_member.log"
    }
    suite_status() {
    # 6c-status. BattleClass::CalcElementPoint / CalcRevisionDmg / GetCharacterParam
    #        and FieldClass::SetMemberCondition on random BTLACT / BattleClass /
    #        MEMBER_STATUS images (return value + whole BTLACT compared).
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_status.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/battle_cases" $(n 4000) \
        >"$OUT/emu_status.log" 2>&1 || { echo "FAIL emu_status"; tail -8 "$OUT/emu_status.log"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/emu_status.log"
    }
    suite_btlcmd() {
    # 6c-btlcmd (Milestone 30). BattleClass::SetBtlPlayerAbility (+
    #        CreateMemberSelectAbilityList), IsAtkRangeBack (+ CheckEquipFlag),
    #        CheckCounter, AddEnemyDropData / AddDropItem / AddDropExp / Gil /
    #        AP / InitDropData and BattleScaduleWin's reward step on booted
    #        game data (whole BTLACT + BattleClass images, Rand calls,
    #        SetStartAction calls, gil, select list) + the monster table.
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/btlcmd_cases.cpp \
        src/game/battle_core.cpp src/game/battle_formula.cpp src/game/member_ability.cpp -o "$OUT/btlcmd_cases" || step_failed $LINENO
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_btlcmd.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/btlcmd_cases" $(n 1600) \
        >"$OUT/emu_btlcmd.log" 2>&1 || { echo "FAIL emu_btlcmd"; tail -8 "$OUT/emu_btlcmd.log"; step_failed $LINENO; }
    grep -qF "emu_btlcmd: table monsters 645 records x 0x50 (+8..+0x50): ok" "$OUT/emu_btlcmd.log" || { echo "FAIL emu_btlcmd: monsters"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/emu_btlcmd.log"
    }
    suite_growth() {
    # 6c-growth (Milestone 31). Party growth: SetJobStatus, SetMemberEquipStatus,
    # CalcViewAtc, AddExp, LevelUp, AddAp, the full item records and the level table.
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/growth_cases.cpp \
        src/game/member_ability.cpp -o "$OUT/growth_cases" || step_failed $LINENO
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_growth.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/growth_cases" $(n 3000) \
        >"$OUT/emu_growth.log" 2>&1 || { echo "FAIL emu_growth"; tail -8 "$OUT/emu_growth.log"; step_failed $LINENO; }
    [[ $(grep -c "^emu_growth: table .*: ok$" "$OUT/emu_growth.log") -eq 2 ]] || { echo "FAIL emu_growth: tables"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/emu_growth.log"
    }
    suite_scen() {
    # 6c-scen (Milestone 88). GameClass::LoadScenarioData (boot_data.dat's scenario table: the scenario -> group table
    # LoadStoryGameData reads, the start data) and the scenario check FieldClass::LoadData / LoadMap share (SyncStory,
    # both copies). Full coverage but the proven-dead NULL-reader branch; a canary port must mismatch.
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/scen_cases.cpp \
        src/game/scenario_data.cpp -o "$OUT/scen_cases" || step_failed $LINENO
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_scen.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/scen_cases" $(n 1000) \
        >"$OUT/emu_scen.log" 2>&1 || { echo "FAIL emu_scen"; tail -8 "$OUT/emu_scen.log"; step_failed $LINENO; }
    grep -qF "emu_scen: boot_data.dat: 16 scenarios, groups [0, 0, 1, 2, 1, 2, 1, 2, 1, 2, 3, 4, 4, 4, 4, 4], start map 0" \
        "$OUT/emu_scen.log" || { echo "FAIL emu_scen: the real scenario table"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/emu_scen.log"
    if env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_scen.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/scen_cases" "$(cn 300)" 88 --canary \
        >"$OUT/emu_scen_canary.log" 2>&1; then
        env -u LD_PRELOAD tail -1 "$OUT/emu_scen_canary.log"
    else
        echo "FAIL emu_scen: the canary port produced no mismatches"; step_failed $LINENO
    fi
    }
    suite_abil() {
    # 6c-abil (Milestone 88). The Ability page's GameClass helpers (SortMemberSelectAbilityList,
    # MakeList_AbilitySetCheck, IsAbilitySetCheck, IsSetMemberSlotAbility(ToUpper), ReleaseMemberSlotAbility,
    # IsEquipChangeAbility, CheckRemoveAbilityEquipChange), MenuClass::MenuKeySelect, GameClass::SetDialogSelectSE.
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/abil_cases.cpp \
        src/game/ability_slots.cpp src/game/member_ability.cpp src/game/battle_core.cpp src/game/battle_formula.cpp \
        -o "$OUT/abil_cases" || step_failed $LINENO
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_abil.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/abil_cases" $(n 2000) \
        >"$OUT/emu_abil.log" 2>&1 || { echo "FAIL emu_abil"; tail -14 "$OUT/emu_abil.log"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/emu_abil.log"
    if env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_abil.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/abil_cases" "$(cn 500)" 88 --canary \
        >"$OUT/emu_abil_canary.log" 2>&1; then
        env -u LD_PRELOAD tail -1 "$OUT/emu_abil_canary.log"
    else
        echo "FAIL emu_abil: the canary port produced no mismatches"; step_failed $LINENO
    fi
    }
    suite_anm() {
    # 6c-anm (Milestone 91). The animation player (game/mtx_anm.cpp): MtxAnmCtrl (Initialize / Finalize / Release /
    # SetAnimeData x2 / CopyAnimeData / SetParentData / SetImageList / SetAnimeID / Exec / Draw), MtxAnmManager::Exec,
    # MtxAnmData (Initialize / SetData x2 / CalcLoopFrame / CalcFrameIndex / Draw), MtxObjCtrl (Initialize /
    # UpdateParam / Exec / Draw), MtxObjManager (Exec / IsObjMoving), color4f::ToRGBA, color4b::Mul, vector3::Add on
    # the real btlanm_sp / field_anm / sysanm data. Full coverage of 27 ranges (3 proven-dead stack guards); the
    # rare paths are directed cases; the canary (the facing -> flip copy dropped) must mismatch.
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/anm_cases.cpp \
        src/game/mtx_anm.cpp -o "$OUT/anm_cases" || step_failed $LINENO
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_anm.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/anm_cases" "$(n 4000)" \
        >"$OUT/emu_anm.log" 2>&1 || { echo "FAIL emu_anm"; tail -14 "$OUT/emu_anm.log"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/emu_anm.log"
    [[ $FAST -eq 1 ]] || [[ $(grep -cE "coverage .*instructions( \+ [0-9]+ dead)?$" "$OUT/emu_anm.log") -eq 27 ]] ||
        { echo "FAIL emu_anm: coverage"; grep "not run" "$OUT/emu_anm.log"; step_failed $LINENO; }
    for k in draw_parts after_images move_end_anime move_step list_copy type1_draw loop_wrap draw_loop_wrap half_texel \
        color_mul; do
        [[ $FAST -eq 1 ]] || [[ $(grep -oP "emu_anm: $k \K[0-9]+" "$OUT/emu_anm.log") -ge 100 ]] || { echo "FAIL emu_anm: $k under 100"; step_failed $LINENO; }
    done
    if env -u LD_PRELOAD EMU_CANARY=1 PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_anm.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/anm_cases" "$(cn 500)" \
        >"$OUT/emu_anm_canary.log" 2>&1; then
        env -u LD_PRELOAD tail -1 "$OUT/emu_anm_canary.log"
    else
        echo "FAIL emu_anm: the canary port produced no mismatches"; step_failed $LINENO
    fi
    }
    suite_efc() {
    # 6c-efc (Milestone 93). The effect player (game/mtx_efc.cpp): MtxEfcEventCtrl / KeyFrameParam / MtxEfcData
    # (SetData, the loop / key / anchor helpers, SetKeyViewParam, SetKeyViewInterpolateParam, SetViewParam),
    # MtxEfcCtrl (Initialize / Finalize / Release / SetEffectData x2 / the slot setters / Exec), MtxEfcManager (Exec /
    # IsPlaying / IsNotCheckPlaying), SinToDeg / CosToDeg / color4f::FromRGBA and BattleClass::EffectPlay x3 /
    # FreeEfcCtrl / SetEfcData / EfcCtrlWorkExec / PlayDamageEfc / PlayMissEfc / PlayStanEfc / PlayAttackMotion /
    # PlayAttackEffect on the real btlefc_sp / btlanm_sp data, effects run tick by tick to their end. Full coverage of
    # 38 ranges (proven-dead and open-gap instructions listed in the harness); rare paths are directed cases; the
    # canary (finished effects never released) must mismatch. Milestone 94 adds PlayMagicStartEffect /
    # PlayTargetMagicEffect / PlayActionEffect / SetTargetPalRotate / InitEffectWork / ReleaseEffectWork / MtxParticle
    # Initialize + Finalize / MtxObjCtrl::Finalize (their own seeded stream, n / 2 cases; 47 ranges; the canary also
    # drops the spell stagger).
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/efc_cases.cpp \
        src/game/mtx_efc.cpp src/game/mtx_anm.cpp -o "$OUT/efc_cases" || step_failed $LINENO
    local c1 c2  # (the canaries run beside the main run)
    env -u LD_PRELOAD EMU_CANARY=1 PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_efc.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/efc_cases" "$(cn 300)" \
        >"$OUT/emu_efc_canary.log" 2>&1 &
    c1=$!
    env -u LD_PRELOAD EMU_CANARY=draw PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_efc.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/efc_cases" "$(cn 300)" \
        >"$OUT/emu_efc_canary_draw.log" 2>&1 &
    c2=$!
    env -u LD_PRELOAD EMU_SHARDS=8 PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_efc.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/efc_cases" "$(n 2000)" \
        >"$OUT/emu_efc.log" 2>&1 || { echo "FAIL emu_efc"; tail -14 "$OUT/emu_efc.log"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -2 "$OUT/emu_efc.log"
    # (Milestone 97: 69 ranges with MtxEfcData / MtxEfcCtrl / MtxEfcManager::Draw, the texture manager's reference
    # work, ReadPackBufferImage / ReadWeaponImage, EfcCtrlWorkDraw and the sprite manager.)
    [[ $FAST -eq 1 ]] || [[ $(grep -cE "coverage .*instructions( \+ [0-9]+ dead)?$" "$OUT/emu_efc.log") -eq 69 ]] ||
        { echo "FAIL emu_efc: coverage"; grep "not run" "$OUT/emu_efc.log"; step_failed $LINENO; }
    for k in release sub_effect flash sound interp obj_update anime_layer weapon monster pack_images parent \
        finalize_anm finalize_efc digits whole each reflect stagger pal_fade rotate fin_particle fin_obj fin_efc \
        action_other action_noact; do
        [[ $FAST -eq 1 ]] || [[ $(grep -oP "emu_efc: $k \K[0-9]+" "$OUT/emu_efc.log") -ge 50 ]] || { echo "FAIL emu_efc: $k under 50"; step_failed $LINENO; }
    done
    for k in d_image d_sub d_anime d_fillrect d_rect d_fillcircle d_circle d_child d_env d_matrix spr_swap img_load \
        ref_alloc ref_get ref_release; do
        [[ $FAST -eq 1 ]] || [[ $(grep -oP "emu_efc: $k \K[0-9]+" "$OUT/emu_efc.log") -ge 20 ]] || { echo "FAIL emu_efc: $k under 20"; step_failed $LINENO; }
    done
    if wait "$c1"; then
        env -u LD_PRELOAD tail -1 "$OUT/emu_efc_canary.log"
    else
        echo "FAIL emu_efc: the canary port produced no mismatches"; step_failed $LINENO
    fi
    # Milestone 97's canary: MtxEfcData::Draw without a layer's own Flip must mismatch.
    if wait "$c2"; then
        env -u LD_PRELOAD tail -1 "$OUT/emu_efc_canary_draw.log"
    else
        echo "FAIL emu_efc: the draw canary produced no mismatches"; step_failed $LINENO
    fi
    }
    suite_fusion() {
    # 6c-fusion (Milestone 95). BattleClass::CheckInvokeFusion @ 0x3a2028 and GameClass::LearnMagic(int, int) @ 0x3e6fdc
    # (game/battle_core.cpp; found by the emu_ticks whole-battle replays: the old -1 stub skipped the Rand(256) per
    # fusion record): full coverage of both, the path gates (>= 20), synthetic kind >= 0x11 records as directed cases,
    # and the canary (Rand one more) must mismatch.
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/fusion_cases.cpp \
        src/game/battle_core.cpp src/game/battle_formula.cpp src/game/member_ability.cpp -o "$OUT/fusion_cases" || step_failed $LINENO
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_fusion.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/fusion_cases" 3000 \
        >"$OUT/emu_fusion.log" 2>&1 || { echo "FAIL emu_fusion"; tail -16 "$OUT/emu_fusion.log"; step_failed $LINENO; }
    env -u LD_PRELOAD grep -E "coverage|mismatches" "$OUT/emu_fusion.log"
    if env -u LD_PRELOAD EMU_CANARY=1 PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_fusion.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/fusion_cases" "$(cn 300)" \
        >"$OUT/emu_fusion_canary.log" 2>&1; then
        echo "FAIL emu_fusion: the canary port produced no mismatches"; step_failed $LINENO
    else
        env -u LD_PRELOAD tail -1 "$OUT/emu_fusion_canary.log"
    fi
    }
    suite_ticks() {
    # 6c-ticks (Milestone 95, CLAUDE.md TOP PRIORITY items 3 / 4). Whole battles on the original: tools/parity/emu_ticks.py
    # boots the game data under unicorn, sets up each traced battle as the game does (GameClass::init's pools,
    # LoadFormation, BattleSceneInit), continues the port's random() state and replays the recorded inputs; every
    # BattleScene step's state (scene words, frame count, action queue, each actor's HP / ATB / action words) and
    # every Rand call must equal the original's. The expectations come from the original's trace: the first Attack's
    # length in steps, each speed setting's ATB fill. The field chara animators (map 505) likewise step for step.
    local nm l sp prev=0
    for nm in battle battle_surprise2 battle_surprise4 battle_pause battle_ko battle_magic battle_row battle_item growth \
        battle_speed1 battle_speed2 battle_speed3 battle_speed4 battle_speed5 battle_speed6 battle_cure battle_sfx battle_bgefc battle_throw battle_element \
        target_both target_friends target_fire target_undead target_back target_attack battle_col_defend battle_col_change battle_col_refused battle_col_escape \
        bar_hands_swap bar_hands_shield bar_hands_refused bar_hands_back rw_both rw_seq rw_half rw_lonly rw_ronly rw_waitlist \
        rw_norun_story rw_norun_boss rw_norun_late sw_game1 sw_game6 fability; do
        env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_ticks.py \
            orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/$nm.btl" \
            >"$OUT/emu_ticks_$nm.log" 2>&1 || { echo "FAIL emu_ticks $nm"; tail -6 "$OUT/emu_ticks_$nm.log"; step_failed $LINENO; }
        echo "$nm: $(env -u LD_PRELOAD tail -1 "$OUT/emu_ticks_$nm.log")"
        # Milestone 96: every step's presentation state compared (D lines), 0 mismatches.
        grep -qP "draw state: [1-9]\d* steps compared, 0 mismatches" "$OUT/emu_ticks_$nm.log" ||
            { echo "FAIL emu_ticks $nm: draw state"; grep "draw state" "$OUT/emu_ticks_$nm.log"; step_failed $LINENO; }
    done
    # The target choice's draw calls on the original (SelectTargetDraw after each step): the Cure pick on Sol and the
    # Attack / Fire picks on the enemies.
    for nm in battle_cure battle_magic battle; do
        grep -qP "target draw: [1-9]\d* steps" "$OUT/emu_ticks_$nm.log" || { echo "FAIL emu_ticks $nm: no target draw"; step_failed $LINENO; }
    done
    if env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_ticks.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/battle_copyanm_canary.btl" \
        >"$OUT/emu_ticks_copyanm_canary.log" 2>&1; then
        echo "FAIL emu_ticks: the CopyAnimeData canary was not rejected"; step_failed $LINENO
    else
        echo "ok   ticks: CopyAnimeData canary rejected: $(env -u LD_PRELOAD tail -1 "$OUT/emu_ticks_copyanm_canary.log")"
    fi
    # Milestone 106: every step's palettes (the D lines' P part) are compared too; a battle without them must fail.
    if env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_ticks.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/battle_palette_canary.btl" \
        >"$OUT/emu_ticks_palette_canary.log" 2>&1; then
        echo "FAIL emu_ticks: the palette canary was not rejected"; step_failed $LINENO
    else
        echo "ok   ticks: palette canary rejected: $(env -u LD_PRELOAD tail -1 "$OUT/emu_ticks_palette_canary.log")"
    fi
    # One Attack (formation 1, Sol on a Goblin, speed setting 3): the original's length in steps, which the port's trace
    # matched step for step above.
    l=$(grep -oP "first party action: actor 0 action 10 at step [0-9]+, \K[0-9]+(?= steps long)" "$OUT/emu_ticks_battle.log" || true)
    [[ -n "$l" && $l -ge 30 ]] && echo "ok   ticks: the original's Attack takes $l steps; the port's equal" ||
        { echo "FAIL ticks: no Attack length ('$l')"; step_failed $LINENO; }
    # The ATB fill per speed setting: setting 1 fastest, each slower one strictly longer (the original's numbers).
    for sp in 1 2 3 4 5 6; do
        l=$(grep -oP "atb fill: actor 0 step [0-9]+ wait [0-9]+ full after \K[0-9]+" "$OUT/emu_ticks_battle_speed$sp.log" | head -1 || true)
        [[ -n "$l" && $l -gt $prev ]] && echo "ok   ticks: speed setting $sp: Sol's ATB fills in $l steps" ||
            { echo "FAIL ticks: speed setting $sp ATB fill '$l' (previous $prev)"; step_failed $LINENO; }
        prev=${l:-0}
    done
    if env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_ticks.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/battle_efc_canary.btl" \
        >"$OUT/emu_ticks_canary.log" 2>&1; then
        echo "FAIL emu_ticks: the effect-step canary was not rejected"; step_failed $LINENO
    else
        echo "ok   ticks: effect-step canary rejected: $(env -u LD_PRELOAD tail -1 "$OUT/emu_ticks_canary.log")"
    fi
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_ticks.py --field \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/field_anm.anm" \
        >"$OUT/emu_ticks_field.log" 2>&1 || { echo "FAIL emu_ticks --field"; tail -6 "$OUT/emu_ticks_field.log"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/emu_ticks_field.log"
    # The NPC idle (map 505: field_anm.dat block 320, anime 10 at speed 0.75): the original's cycle in ticks.
    grep -qF "data 320 anime 10 speed 0.75: 4 frames, cycle 22 ticks" "$OUT/emu_ticks_field.log" &&
        echo "ok   ticks: the original's NPC idle cycle is 22 ticks; the port's animator steps equal" ||
        { echo "FAIL ticks: NPC idle cycle"; grep "field anime" "$OUT/emu_ticks_field.log"; step_failed $LINENO; }
    if env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_ticks.py --field \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/field_anm_canary.anm" \
        >"$OUT/emu_ticks_field_canary.log" 2>&1; then
        echo "FAIL emu_ticks --field: the animator-step canary was not rejected"; step_failed $LINENO
    else
        echo "ok   ticks: animator-step canary rejected: $(env -u LD_PRELOAD tail -1 "$OUT/emu_ticks_field_canary.log")"
    fi
    }
    suite_sweep() {
    # 6c-sweep (Milestone 115, CLAUDE.md (16)). A sample of tools/parity/battle_sweep.py (the whole of it, 4,547 battles, runs outside:
    # build/sweep): the battles that found a bug, one of each group, every 25th battle (FAST: every 600th); every step's state,
    # records, presentation, sounds and Rand calls equal the original's. The canary (a waiting effect is never given back) must differ.
    local keep="form:0/0,form:3/22,form:3/181,form:12/13,form:10/176,form:2/50,form:1/163,script:1/3.1,command:22.0,command:25.1,passive:0.1,weapon:1.3,item2:11,item37:20,magic:269,replay:long"
    local ev=25; [[ $FAST -eq 1 ]] && ev=600
    rm -rf "$OUT/sweep" "$OUT/sweep_canary"
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/battle_sweep.py orig/android/lib/arm64-v8a/libjniproxy.so \
        orig/android/assets/main.obb "${BUILD:-build/debug}/ffd" "$OUT/sweep" --jobs 8 --every "$ev" --only "$keep" \
        >"$OUT/sweep.log" 2>&1 || { echo "FAIL battle_sweep"; grep -m 8 DIFF "$OUT/sweep.log"; tail -3 "$OUT/sweep.log"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/sweep.log"
    if FFD_EFC_RELEASE_CANARY=1 env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/battle_sweep.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "${BUILD:-build/debug}/ffd" "$OUT/sweep_canary" \
        --only form:0/0 >"$OUT/sweep_canary.log" 2>&1; then
        echo "FAIL battle_sweep: the canary was not rejected"; step_failed $LINENO
    else
        echo "canary: $(env -u LD_PRELOAD grep -m 1 DIFF "$OUT/sweep_canary.log" | cut -c1-150)"
        grep -q "^DIFF form:0/0: step" "$OUT/sweep_canary.log" || { echo "FAIL battle_sweep: no difference in the canary"; step_failed $LINENO; }
    fi
    }
    suite_fdraw() {
    # 6c-fdraw (Milestone 92). FieldClass::DrawChara (game/field_drawchara.cpp): the outer (position, loop-wrap copy,
    # cull, chip flags 0x40 / 0x100, alpha) and the inner (3D fade, the flag-0x8 animator, translate / billboard,
    # scale, texture filters, the mode-1 scissored passes), Get3DAnimeAlphaOfPosition, DrawCharaShadow,
    # IsShakeTargetOfChara, MtxAnmData::GetAnimeRect on the real field_anm / btlanm_sp / sysanm blocks. Full coverage
    # of 6 ranges (2 proven dead); the rare paths are directed cases; the canary (mode 1's half alpha dropped) must
    # mismatch. (Current milestone: full size.)
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/fdraw_cases.cpp \
        src/game/field_drawchara.cpp src/game/mtx_anm.cpp -o "$OUT/fdraw_cases" || step_failed $LINENO
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_fdraw.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/fdraw_cases" "$(n 4000)" \
        >"$OUT/emu_fdraw.log" 2>&1 || { echo "FAIL emu_fdraw"; tail -14 "$OUT/emu_fdraw.log"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/emu_fdraw.log"
    [[ $FAST -eq 1 ]] || [[ $(grep -cE "coverage .*instructions( \+ [0-9]+ dead)?$" "$OUT/emu_fdraw.log") -eq 6 ]] ||
        { echo "FAIL emu_fdraw: coverage"; grep "not run" "$OUT/emu_fdraw.log"; step_failed $LINENO; }
    for k in loop_recompute cull_x cull_pass attr_flags chip_read chip_hidden draw_call mode3d flag8 no_scale matrix \
        tex_bound nearest mode1 mode1_second alpha_loop_y alpha_ratio rect_part rect_skip_image; do
        [[ $FAST -eq 1 ]] || [[ $(grep -oP "emu_fdraw: $k \K[0-9]+" "$OUT/emu_fdraw.log") -ge 100 ]] || { echo "FAIL emu_fdraw: $k under 100"; step_failed $LINENO; }
    done
    if env -u LD_PRELOAD EMU_CANARY=1 PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_fdraw.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/fdraw_cases" "$(cn 1000)" \
        >"$OUT/emu_fdraw_canary.log" 2>&1; then
        env -u LD_PRELOAD tail -1 "$OUT/emu_fdraw_canary.log"
    else
        echo "FAIL emu_fdraw: the canary port produced no mismatches"; step_failed $LINENO
    fi
    }
    suite_start() {
    # 6c-start (Milestone 89). The new game's MEMBER_STATUS records (game/start_data.cpp): GameClass::ReadStartData
    # (chara_set.dat: the real file, redrawn and synthetic ones), GameClass::InitGameData's GameState part
    # (MEMBER_STATUS::Init, the party words, FieldClass::SetPartyMember), GameClass::AddJp. Full coverage but
    # ReadStartData's proven-dead NULL-reader branches; a canary port must mismatch. (Current milestone: full size.)
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/start_cases.cpp \
        src/game/start_data.cpp src/game/member_ability.cpp src/game/field_party.cpp -o "$OUT/start_cases" || step_failed $LINENO
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_start.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/start_cases" 2000 \
        >"$OUT/emu_start.log" 2>&1 || { echo "FAIL emu_start"; tail -14 "$OUT/emu_start.log"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/emu_start.log"
    if env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_start.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/start_cases" "$(cn 300)" 89 --canary \
        >"$OUT/emu_start_canary.log" 2>&1; then
        env -u LD_PRELOAD tail -1 "$OUT/emu_start_canary.log"
    else
        echo "FAIL emu_start: the canary port produced no mismatches"; step_failed $LINENO
    fi
    }
    suite_btlact() {
    # 6c-btlact (Milestones 32 / 33). The party BTLACT: SetBtlPlayerParam (data part),
    # SetMemberStatus, SetBtlEquipParam, CalcMyTimer, AddDamageHP, CalcParamLimitAdjust;
    # the physical swing: SetNormalPhysicAttack, CalcPhysicAttackDmg (BTLACT),
    # BTLACT::Init, SetBtlEnemyParam (data part); Milestone 34: SetStartAction,
    # DamageActionExec, SetChrStatusNoDisp; Milestone 35: SetUseWeaponParam,
    # SetMemberHp / SetMemberMp, MoveScript opcode 0x13; Milestone 36:
    # ReflectionDamageOne, ReflectionDamage; Milestone 37: CalcMagicDmg (images),
    # CalcMagicHpDamage, CalcMagicMpDamage, SetMagicDamage; Milestone 38: ClearCommand
    # (+ the queues), ClsWaitEffect, ClsChrGuard, InitATBWait, ClsStatus, SetMagicStatus;
    # Milestone 39: AddStatus, AddSlowlyStone, ClsDeadChrStatus, ResetAction,
    # DeadBtlCharacter; Milestone 41: CheckMagicStatusInterval, CheckChrStatusInterval
    # (its 0x389404..0x38943c is the palette flash: presentation); Milestone 42: CheckEnemyAutoAction,
    # CheckBattleEnd, BattleScaduleMain (the scheduler frame); with instruction coverage.
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/btlact_cases.cpp \
        src/game/battle_core.cpp src/game/battle_formula.cpp src/game/member_ability.cpp -o "$OUT/btlact_cases" || step_failed $LINENO
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_btlact.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/btlact_cases" $(n 40000) \
        >"$OUT/emu_btlact.log" 2>&1 || { echo "FAIL emu_btlact"; tail -8 "$OUT/emu_btlact.log"; step_failed $LINENO; }
    # Every reachable instruction of the swing runs (the 3 left in each are
    # unreachable / the object manager's list).
    covq "coverage CalcPhysicAttackDmg    366 / 366" "$OUT/emu_btlact.log" || { echo "FAIL emu_btlact: CalcPhysicAttackDmg coverage"; step_failed $LINENO; }
    covq "coverage SetNormalPhysicAttack  405 / 408" "$OUT/emu_btlact.log" || { echo "FAIL emu_btlact: SetNormalPhysicAttack coverage"; step_failed $LINENO; }
    covq "coverage SetBtlEnemyParam       241 / 244" "$OUT/emu_btlact.log" || { echo "FAIL emu_btlact: SetBtlEnemyParam coverage"; step_failed $LINENO; }
    covq "coverage SetStartAction         172 / 172" "$OUT/emu_btlact.log" || { echo "FAIL emu_btlact: SetStartAction coverage"; step_failed $LINENO; }
    covq "coverage DamageActionExec       343 / 343" "$OUT/emu_btlact.log" || { echo "FAIL emu_btlact: DamageActionExec coverage"; step_failed $LINENO; }
    # 0x3a0b48..0x3a0b50 need item flag 0x800, which no item in boot_data.dat has.
    covq "coverage SetUseWeaponParam      82 / 85" "$OUT/emu_btlact.log" || { echo "FAIL emu_btlact: SetUseWeaponParam coverage"; step_failed $LINENO; }
    # Milestone 35: SetMemberHp's 0x3d0318..0x3d0320 (KO + stone) follow a stone early-out, and the
    # opcode's inlined copy 0x3d5240..0x3d5254 follows a mask clearing KO / stone: both unreachable.
    covq "coverage SetMemberHp            27 / 30" "$OUT/emu_btlact.log" || { echo "FAIL emu_btlact: SetMemberHp coverage"; step_failed $LINENO; }
    covq "coverage SetMemberMp            20 / 20" "$OUT/emu_btlact.log" || { echo "FAIL emu_btlact: SetMemberMp coverage"; step_failed $LINENO; }
    covq "coverage op 0x13 one member     31 / 31" "$OUT/emu_btlact.log" || { echo "FAIL emu_btlact: op 0x13 coverage"; step_failed $LINENO; }
    covq "coverage op 0x13 party          42 / 48" "$OUT/emu_btlact.log" || { echo "FAIL emu_btlact: op 0x13 party coverage"; step_failed $LINENO; }
    # Milestone 36: the pending changes land (the harness's ClsStatus / DeadBtlCharacter
    # hooks clear / set KO and stone on both sides so the revival / death paths run).
    covq "coverage ReflectionDamageOne    265 / 265" "$OUT/emu_btlact.log" || { echo "FAIL emu_btlact: ReflectionDamageOne coverage"; step_failed $LINENO; }
    covq "coverage ReflectionDamage       70 / 70" "$OUT/emu_btlact.log" || { echo "FAIL emu_btlact: ReflectionDamage coverage"; step_failed $LINENO; }
    # Milestone 37: the magic swing (half the cases carry a synthetic magic record);
    # CalcMagicMpDamage 0x3a107c needs +0x42 bit 1 on a path that requires it clear.
    covq "coverage CalcMagicDmg           419 / 419" "$OUT/emu_btlact.log" || { echo "FAIL emu_btlact: CalcMagicDmg coverage"; step_failed $LINENO; }
    covq "coverage CalcMagicHpDamage      174 / 174" "$OUT/emu_btlact.log" || { echo "FAIL emu_btlact: CalcMagicHpDamage coverage"; step_failed $LINENO; }
    covq "coverage CalcMagicMpDamage      136 / 137" "$OUT/emu_btlact.log" || { echo "FAIL emu_btlact: CalcMagicMpDamage coverage"; step_failed $LINENO; }
    covq "coverage SetMagicDamage         442 / 442" "$OUT/emu_btlact.log" || { echo "FAIL emu_btlact: SetMagicDamage coverage"; step_failed $LINENO; }
    # Milestone 38: the status layer. ClsWaitEffect's 0x39bf00.. is the effect manager's list (PLATFORM);
    # SetMagicStatus's 0x3a33ec.. re-tests bits ClsChrGuard has just cleared (unreachable).
    for want in "ClearCommand           123 / 123" "AddMenuQueue           85 / 85" "AddCommandQueue        84 / 84" \
                "ClsWaitEffect          39 / 45" "ClsChrGuard            48 / 48" "InitATBWait            93 / 93" \
                "ClsStatus              96 / 96" "SetMagicStatus         295 / 301"; do
        covq "coverage $want" "$OUT/emu_btlact.log" || { echo "FAIL emu_btlact: coverage $want"; step_failed $LINENO; }
    done
    # Milestone 39: adding statuses and deaths (run for real inside the swing ops too).
    for want in "AddStatus              188 / 188" "AddSlowlyStone         52 / 52" "ClsDeadChrStatus       79 / 79" \
                "ResetAction            98 / 98" "DeadBtlCharacter       131 / 131" \
                "ReturnBtlCharacter     52 / 52" "CheckMagicStatusInterval 278 / 278" \
                "CheckChrStatusInterval 562 / 577" "CheckEnemyAutoAction   74 / 74" \
                "CheckBattleEnd         75 / 75" "BattleScaduleMain      519 / 519"; do
        covq "coverage $want" "$OUT/emu_btlact.log" || { echo "FAIL emu_btlact: coverage $want"; step_failed $LINENO; }
    done
    # Milestone 43: SetCommand and the action dispatch. ChrActionExec's 20 unrun
    # instructions are the `w0 == -1` re-checks after MATH_MAX(1, ..) (dead code).
    for want in "SetCommand             214 / 214" "StartTopMessage        29 / 29" \
                "ChrActionExec          313 / 333" "BattleScadule          309 / 309"; do
        covq "coverage $want" "$OUT/emu_btlact.log" || { echo "FAIL emu_btlact: coverage $want"; step_failed $LINENO; }
    done
    # Milestone 44: the action handlers (ops 43..46). ChrActionStart's 5 unrun
    # instructions (0x3a525c..0x3a526c) need a command with +0x24 bit 15, which no
    # boot command record has.
    for want in "SetPlayAction          58 / 58" "EneActionStart         67 / 67" \
                "ChrActionEnd           179 / 179" "ChrActionStart         798 / 803"; do
        covq "coverage $want" "$OUT/emu_btlact.log" || { echo "FAIL emu_btlact: coverage $want"; step_failed $LINENO; }
    done
    # Milestone 45: the physical attack and its targeting (ops 47..53; ops 41 / 42 run
    # ChrActionAttack for real). Unrun: ChrActionAttack 0x3a5a84..0x3a5ad8 (the
    # sprite's palette parts: presentation) and 0x3a61ac..0x3a61d0 (+0x7d70 == -1
    # after StartTopMessage(.., 30): dead); SetRandomTarget 0x39d780..0x39d79c
    # (no item in boot_data.dat has +0x26 bit 14); the __stack_chk_fail calls.
    for want in "ChrActionAttack        536 / 568" "SetAtkTargetBuf        401 / 402" \
                "CheckProtect           126 / 126" "CheckClitical          59 / 59" \
                "SetTarget              93 / 93" "SetRandomTarget        123 / 131" \
                "CreateTargetIDList     212 / 213" "QuickSort              122 / 122" \
                "IsBothHand             32 / 32"; do
        covq "coverage $want" "$OUT/emu_btlact.log" || { echo "FAIL emu_btlact: coverage $want"; step_failed $LINENO; }
    done
    # Milestone 46: the frame driver's callees, the auto command, the row-change
    # positions and action kind 16 (ops 54..61; CheckPlayerAutoCommand /
    # SetPlayerBasePos / MoveBasePos / ChrActionMoveBasePos also run for real inside
    # ops 18 / 19 / 29 / 39 / 41 / 42).
    for want in "IsBtlWait              143 / 143" "IsChrAction            127 / 127" \
                "CheckPlayerAutoCommand 78 / 78" "TopMessageExec         35 / 35" \
                "BtlBgExec              45 / 45" "SetPlayerBasePos       29 / 29" \
                "MoveBasePos            52 / 52" "ChrActionMoveBasePos   59 / 59"; do
        covq "coverage $want" "$OUT/emu_btlact.log" || { echo "FAIL emu_btlact: coverage $want"; step_failed $LINENO; }
    done
    # Milestone 47: the frame driver (BattleMain, op 62) and its callees (ops 63..67;
    # CheckEscape's 8 unrun instructions are the IsEscapeOK-false branch, dead after
    # the same inlined test). ShakeExec also runs inside op 58 (BtlBgExec).
    for want in "BattleMain             442 / 442" "ShakeExec              47 / 47" \
                "StatusDispExec         103 / 103" "CheckEscape            250 / 258" \
                "IsEscapeOK             114 / 114" "StartBattleMenu        112 / 112" \
                "GetSin                 18 / 18"; do
        covq "coverage $want" "$OUT/emu_btlact.log" || { echo "FAIL emu_btlact: coverage $want"; step_failed $LINENO; }
    done
    # Milestone 48: the sprite walk (MovePos / MtxObjCtrl::SetMove / MtxAnmCtrl::SetAnimeID on
    # the mapped sprite objects, compared whole in every op), the scheduler's end
    # states (ops 68..71) and the command menu's frame (op 72, and inside op 62).
    for want in "MovePos                66 / 66" "SetMove                16 / 16" \
                "SetAnimeID             2 / 2" "BattleScaduleLose      68 / 68" \
                "BattleScaduleEscape    136 / 136" "BattleScaduleEnd       28 / 28" \
                "BattleScaduelTelepo    136 / 136" "BattleMenuExec         299 / 299"; do
        covq "coverage $want" "$OUT/emu_btlact.log" || { echo "FAIL emu_btlact: coverage $want"; step_failed $LINENO; }
    done
    # Milestone 49: the command menu's logic layer (ops 74..80; real inside ops 38 / 39 / 42 /
    # 56 / 62 / 69 / 72). SetAutoModeCommand's one unrun instruction is __stack_chk_fail;
    # IsAbilityUse's weapon-mask branch and IsItemSelectForCommand's flag / bit 11 / bit 12
    # forms need command records boot_data.dat does not have.
    for want in "EndBattleMenu          104 / 104" "CheckBattleMenuCommand 78 / 78" \
                "StartSelectCommand     44 / 44" "SetAutoModeCommand     284 / 285" \
                "StartSelectTarget      107 / 107" "IsAbilityUse           32 / 58" \
                "GetMagicUseLostValue   96 / 96" "IsItemSelectForCommand 15 / 28" \
                "IsUseMagic             14 / 14"; do
        covq "coverage $want" "$OUT/emu_btlact.log" || { echo "FAIL emu_btlact: coverage $want"; step_failed $LINENO; }
    done
    # Milestone 50: the victory states and the wait pose (ops 81..83, drawn from their own
    # stream; SetChrWaitAnim runs for real inside every op that reaches it). Unrun:
    # BattleScaduleWin's __stack_chk_fail; SetChrWaitAnim 0x38a1f0..0x38a268, the second
    # effect release after SetChrStatusNoDisp has already cleared +0x188 (dead code).
    for want in "BattleScaduleWin       769 / 770" "SetChrWaitAnim         174 / 205" \
                "SetChrStatusDisp       71 / 71"; do
        covq "coverage $want" "$OUT/emu_btlact.log" || { echo "FAIL emu_btlact: coverage $want"; step_failed $LINENO; }
    done
    # Milestone 51: the spell / item action (ops 84..93, tools/parity/btlact_m51.py, a third
    # stream; ChrActionExec runs kinds 2 / 11 for real). Unrun: AddItem 0x3e321c (no free bag
    # slot: 0x280 slots hold at most 639 other ids, so one is always free); SetMagicTarget
    # 0x3a4220..0x3a4248 (the paired copy for >= 2 reflect-all targets: SetTarget adds one);
    # ChrActionMagic 0x3a661c..0x3a6644 (the `w0 == -1` re-check after MATH_MAX(1, ..): dead).
    for want in "IsMagicUse             28 / 28" "CalcMagicUseLostValue  23 / 23" \
                "AddItem                55 / 56" "IsMagicHit             117 / 117" \
                "CheckRefrec            79 / 79" "SetMagicHit            54 / 54" \
                "SetTargetMagicDamage   89 / 89" "SetMagicTarget         152 / 163" \
                "ChrActionMagic         459 / 470" "ChrActionMagicUse      377 / 377"; do
        covq "coverage $want" "$OUT/emu_btlact.log" || { echo "FAIL emu_btlact: coverage $want"; step_failed $LINENO; }
    done
    # Milestone 52: the remaining ChrActionExec handlers (ops 94..104, tools/parity/btlact_m52.py, a
    # fourth stream; Hooks::ChrAction is gone, op 41 / 42 run every handler). Unrun: ChrActionRibra's
    # three `cmn w0, #1` re-MAX blocks after MATH_MAX(1, ..) (dead); ActionChainExprosion's
    # __stack_chk_fail.
    for want in "ChrActionPlayMagicEffect 208 / 208" "ChrActionProtection    120 / 120" \
                "ChrActionRibra         181 / 212" "EneActionTransform     123 / 123" \
                "EneActionReturn        77 / 77" "EneActionDead          219 / 219" \
                "EneActionBossDead      355 / 355" "EneActionZanntetuDead  178 / 178" \
                "EneActionSwap          245 / 245" "ActionMyExprosion      109 / 109" \
                "ActionChainExprosion   242 / 244"; do
        covq "coverage $want" "$OUT/emu_btlact.log" || { echo "FAIL emu_btlact: coverage $want"; step_failed $LINENO; }
    done
    # Milestone 53: the target window (ops 105..107, tools/parity/btlact_m53.py, a fifth stream;
    # the windows' +0xc8 list pointers are real now). Unrun in SelectTargetExec: the -2 / -4 / -6
    # tails after the second tap (dead: the tapped id equals a hit rect id >= 0) and
    # __stack_chk_fail.
    for want in "SelectTargetExec       613 / 622" "SetSelectTarget        33 / 33" \
                "ChangeTargetOne_or_All 85 / 85"; do
        covq "coverage $want" "$OUT/emu_btlact.log" || { echo "FAIL emu_btlact: coverage $want"; step_failed $LINENO; }
    done
    # Milestone 54: the menu pages' data (ops 108..113, tools/parity/btlact_m54.py, a sixth
    # stream). Unrun: InitTargetCursor's -5 / -3 entry text (CreateTargetIDList never lists
    # them); StartBattleMenuSkill's null scroll-bar branch after SetFirstSelectID (operator new
    # never fails there); CheckBattleMenuSkill's spell kind (+0x18) outside 0..2 (the magic table
    # holds 0 / 1 / 2 only); IsEquip 0x411540 (jm set with the job bit clear already returned 0).
    for want in "InitTargetCursor       311 / 313" "StartBattleMenuSkill   378 / 380" \
                "CheckBattleMenuSkill   386 / 387" "StartBattleMenuEquipChange 273 / 273" \
                "IsEquip                234 / 235" "IsPartEquip            41 / 41"; do
        covq "coverage $want" "$OUT/emu_btlact.log" || { echo "FAIL emu_btlact: coverage $want"; step_failed $LINENO; }
    done
    # Milestone 55: the menu pages' per-frame logic (ops 114..121, tools/parity/btlact_m55.py, a
    # seventh stream). Unrun: BattleMenuSkill / BattleMenuItem's two 25-instruction stores through a
    # null +0x6e20 after CheckBattleMenuCommand (the menu actor is always set); BattleMenuEquipChange's
    # __stack_chk_fail; SelectItem's +0x24 bit 8 / 9 spell branches and zero-kind tail (no boot command /
    # item pair passes IsItemSelectForCommand there); MenuClass::Equip's part >= 5 _sprintf (IsEquip
    # already returned false).
    for want in "SetBtlPlayerCommand    147 / 147" "BattleMenuMain         563 / 563" \
                "BattleMenuSkill        293 / 343" "BattleMenuItem         304 / 354" \
                "BattleMenuEquipChange  313 / 314" "IsMenuQueueSetting     95 / 95" \
                "SelectItem             61 / 81" "MenuEquip              123 / 128"; do
        covq "coverage $want" "$OUT/emu_btlact.log" || { echo "FAIL emu_btlact: coverage $want"; step_failed $LINENO; }
    done
    # Milestone 63: the battle script's attack callees (ops 122..126, tools/parity/btlact_m63.py, an
    # eighth stream): every instruction runs.
    for want in "CalcNormalMagicAttackDmg 177 / 177" "SetNormalMagicAttack   134 / 134" \
                "SetTargetNormalPhysicAttack 80 / 80" "SetTargetNormalMagicAttack 86 / 86" \
                "SetActionMagicAttack   93 / 93"; do
        covq "coverage $want" "$OUT/emu_btlact.log" || { echo "FAIL emu_btlact: coverage $want"; step_failed $LINENO; }
    done
    env -u LD_PRELOAD grep "coverage" "$OUT/emu_btlact.log"
    env -u LD_PRELOAD tail -1 "$OUT/emu_btlact.log"
    # The mutation canary (Milestone 63): btlact_cases --canary (Rand shifted by one) must mismatch.
    if env -u LD_PRELOAD EMU_CANARY=1 PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_btlact.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/btlact_cases" "$(cn 1500)" \
        >"$OUT/emu_btlact_canary.log" 2>&1; then
        echo "FAIL emu_btlact: the canary port produced no mismatches"; step_failed $LINENO
    else
        env -u LD_PRELOAD tail -1 "$OUT/emu_btlact_canary.log" | sed 's/^/canary: /'
    fi
    }
    suite_btlinit() {
    # Milestone 56: the battle setup chain (tools/parity/emu_btlinit.py): InitBtl, InitBtlPlayerParam,
    # InitBtlEnemyParam, InitBtlStatus, AppearBtlCharacter, SetStartATB, InitBaseTimer, CheckEnemyPosition,
    # CalcBattleFieldParam. Unrun: InitBtlPlayerParam's 0x3999c0 (pass 2 finding no free slot needs
    # every slot filled by pass 1, which consumes every guest entry first).
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/btlinit_cases.cpp \
        src/game/battle_core.cpp src/game/battle_formula.cpp src/game/member_ability.cpp -o "$OUT/btlinit_cases" || step_failed $LINENO
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_btlinit.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/btlinit_cases" $(n 3000) \
        >"$OUT/emu_btlinit.log" 2>&1 || { echo "FAIL emu_btlinit"; tail -8 "$OUT/emu_btlinit.log"; step_failed $LINENO; }
    for want in "InitBtl                205 / 205" "InitBtlPlayerParam     171 / 172" \
                "InitBtlEnemyParam      32 / 32" "InitBtlStatus          278 / 278" \
                "AppearBtlCharacter     268 / 268" "SetStartATB            123 / 123" \
                "InitBaseTimer          75 / 75" "CheckEnemyPosition     80 / 80" \
                "CalcBattleFieldParam   124 / 124"; do
        covq "coverage $want" "$OUT/emu_btlinit.log" || { echo "FAIL emu_btlinit: coverage $want"; step_failed $LINENO; }
    done
    env -u LD_PRELOAD tail -1 "$OUT/emu_btlinit.log"
    }
    suite_btlend() {
    # Milestone 57: the battle frame's state machine and exit (tools/parity/emu_btlend.py): BattleScene,
    # GetBtlEndType, BattleResult, EndBattle, BattleSceneInit.
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/btlend_cases.cpp \
        src/game/battle_core.cpp src/game/battle_formula.cpp src/game/member_ability.cpp -o "$OUT/btlend_cases" || step_failed $LINENO
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_btlend.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/btlend_cases" $(n 3000) \
        >"$OUT/emu_btlend.log" 2>&1 || { echo "FAIL emu_btlend"; tail -8 "$OUT/emu_btlend.log"; step_failed $LINENO; }
    for want in "BattleScene    201 / 201" "GetBtlEndType  30 / 30" "BattleResult   61 / 61" \
                "EndBattle      278 / 278" "BattleSceneInit 558 / 558"; do
        covq "coverage $want" "$OUT/emu_btlend.log" || { echo "FAIL emu_btlend: coverage $want"; step_failed $LINENO; }
    done
    env -u LD_PRELOAD tail -1 "$OUT/emu_btlend.log"
    }
    suite_btldraw() {
    # Milestone 58: the battle scene's draw and teardown (tools/parity/emu_btldraw.py): BattleSceneDraw,
    # BattleDraw, BattleResultDraw, BattleMenuDraw, DrawMenuActCursor, DrawBattleMenu*, BattleSceneEnd.
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/btldraw_cases.cpp \
        src/game/battle_draw.cpp src/game/battle_core.cpp src/game/battle_formula.cpp src/game/member_ability.cpp \
        -o "$OUT/btldraw_cases" || step_failed $LINENO
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_btldraw.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/btldraw_cases" $(n 3000) \
        >"$OUT/emu_btldraw.log" 2>&1 || { echo "FAIL emu_btldraw"; tail -8 "$OUT/emu_btldraw.log"; step_failed $LINENO; }
    for want in "BattleSceneDraw     155 / 155" "BattleDraw          226 / 226" "BattleResultDraw    146 / 146" \
                "BattleMenuDraw      90 / 90" "DrawMenuActCursor   34 / 34" "DrawBattleMenuMain  2 / 2" \
                "DrawBattleMenuSkill 26 / 26" "DrawBattleMenuItem  34 / 34" "DrawBattleMenuEquip 32 / 32" \
                "BattleSceneEnd      129 / 129" "BottomMsgDraw       141 / 142" "SelectTargetDraw    276 / 277" \
                "DrawTargetCursor    109 / 109"; do
        # (Milestone 96: SelectTargetDraw's 0x3964a8 is dead: the -2 loop's re-read of +0x6e20, which the function
        # dereferenced unguarded at 0x396348 and nothing in between stores.)
        # (Milestone 64: BottomMsgDraw's one missing instruction is 0x387700, the __stack_chk_fail call.)
        covq "coverage $want" "$OUT/emu_btldraw.log" || { echo "FAIL emu_btldraw: coverage $want"; step_failed $LINENO; }
    done
    env -u LD_PRELOAD tail -1 "$OUT/emu_btldraw.log"
    # Milestone 96 (playtest B1): SelectTargetDraw / DrawTargetCursor (op 12), gates and the canary (the cursor's
    # bob dropped) that must mismatch.
    l=$(grep -oP "SelectTargetDraw +\d+ cases, 0 mismatches \(cursors \K\d+(?=, mirrored (\d+), several (\d+)\))" \
        "$OUT/emu_btldraw.log" || true)
    # (a coverage gate: full runs only -- FAST's ~10% stream holds fewer cursor cases)
    [[ $FAST -eq 1 ]] || [[ -n "$l" && "$l" -ge 20 ]] || { echo "FAIL emu_btldraw: SelectTargetDraw cursor cases (${l:-none})"; step_failed $LINENO; }
    if EMU_TARGET_CANARY=1 EMU_OPS=12 env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_btldraw.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/btldraw_cases" 1000 \
        >"$OUT/emu_btldraw_canary.log" 2>&1; then
        echo "FAIL emu_btldraw: the target-cursor canary was not rejected"; step_failed $LINENO
    else
        echo "ok   btldraw: target-cursor canary rejected: $(env -u LD_PRELOAD tail -1 "$OUT/emu_btldraw_canary.log")"
    fi
    }
    suite_btlmodel() {
    # Milestone 65: the battle models (tools/parity/emu_btlmodel.py): SetBtlEnemyModel, SetBtlPlayerModel,
    # ReadBtlPlayerModel. Unrun: 0x39a898 (GetJobData null: jobs + u8 id * 0x98 with the boot job table is never
    # null), 0x39ab2c / 0x39a6e4 (__stack_chk_fail).
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/btlmodel_cases.cpp \
        src/game/battle_core.cpp src/game/battle_formula.cpp src/game/member_ability.cpp -o "$OUT/btlmodel_cases" || step_failed $LINENO
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_btlmodel.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/btlmodel_cases" $(n 3000) \
        >"$OUT/emu_btlmodel.log" 2>&1 || { echo "FAIL emu_btlmodel"; tail -8 "$OUT/emu_btlmodel.log"; step_failed $LINENO; }
    for want in "SetBtlEnemyModel   164 / 165" "SetBtlPlayerModel  89 / 90" "ReadBtlPlayerModel 108 / 109"; do
        covq "coverage $want" "$OUT/emu_btlmodel.log" || { echo "FAIL emu_btlmodel: coverage $want"; step_failed $LINENO; }
    done
    env -u LD_PRELOAD tail -1 "$OUT/emu_btlmodel.log"
    # The mutation canary: btlmodel_cases --canary (LoadCharaImage's image + 1) must mismatch.
    if env -u LD_PRELOAD EMU_CANARY=1 PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_btlmodel.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/btlmodel_cases" "$(cn 1500)" \
        >"$OUT/emu_btlmodel_canary.log" 2>&1; then
        echo "FAIL emu_btlmodel: the canary port produced no mismatches"; step_failed $LINENO
    else
        env -u LD_PRELOAD tail -1 "$OUT/emu_btlmodel_canary.log" | sed 's/^/canary: /'
    fi
    }
    suite_texts() {
    # Milestone 128 (PHASE2.md P8): every string of the data that holds a tag (24,317 in six languages), as the live hosts show it, against
    # the original's StrParseMessageOneLine with the same values (tools/parity/emu_texts.py). Canary: one value changed in the probe.
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" EMU_TEXTS_STEP=$([[ $FAST -eq 1 ]] && echo 10 || echo 1) python3 tools/parity/emu_texts.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT"/text_probe_[0-5] >"$OUT/emu_texts.log" 2>&1 ||
        { echo "FAIL emu_texts"; grep -m 8 -E "DIFF|TAG|MISSING" "$OUT/emu_texts.log"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/emu_texts.log"
    sed 's/^W cha 1 .*/W cha 1 -51/' "$OUT/text_probe_1" >"$OUT/text_probe_canary_1"
    if env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" EMU_TEXTS_STEP=10 python3 tools/parity/emu_texts.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/text_probe_canary_1" >"$OUT/emu_texts_canary.log" 2>&1; then
        echo "FAIL emu_texts: the canary passed"; step_failed $LINENO
    else
        echo "canary: $(env -u LD_PRELOAD grep -m 1 DIFF "$OUT/emu_texts_canary.log")"
    fi
    }
    suite_text() {
    # Milestone 66: the message text parser (tools/parity/emu_text.py): StrParseMessageOneLine, StrParseMessage
    # (both), StrParseLine, StrParseWords, StrGetTagEnd, StrParseRegular, StrRegularToType / ToIndex,
    # StrGetRegularName, StrGetLineCount (both), StrGetLineBreak, ATOI, GetSystemMessage, FieldClass
    # GetMessageData (both) / GetMessageNameData, on generated strings and every real '<' string. Unrun:
    # 0x3ebf7c..0x3ebf98 (<ite n>, n >= 0x280: the inlined GetItemData error runs on into CalcStrLineCount;
    # no data has <ite>), 0x3ec4d4 (the '<' depth wrapping to 0: 2^32 '<' in an int-length string),
    # 0x3ec584 / 0x3ec300 / 0x3ec750 / 0x3ec1cc (__stack_chk_fail).
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/text_cases.cpp \
        src/game/text_parse.cpp -o "$OUT/text_cases" || step_failed $LINENO
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_text.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/text_cases" $(n 8000) \
        >"$OUT/emu_text.log" 2>&1 || { echo "FAIL emu_text"; tail -8 "$OUT/emu_text.log"; step_failed $LINENO; }
    for want in "StrParseMessageOneLine 93 / 93" "StrParseMessage        73 / 74" "StrParseMessage0       3 / 3" \
                "StrParseLine           114 / 115" "StrParseWords          87 / 87" "StrGetTagEnd           72 / 74" \
                "StrParseRegular        45 / 45" "StrRegularToType       126 / 126" "StrRegularToIndex      36 / 36" \
                "StrGetRegularName      105 / 113" "StrGetLineCount        32 / 32" "StrGetLineCountAt      32 / 32" \
                "StrGetLineBreak        48 / 49" "ATOI                   18 / 18" "GetSystemMessage       5 / 5" \
                "GetMessageData         7 / 7" "GetMessageData2        11 / 11" "GetMessageNameData     11 / 11"; do
        covq "coverage $want" "$OUT/emu_text.log" || { echo "FAIL emu_text: coverage $want"; step_failed $LINENO; }
    done
    grep -q " 0 mismatches (0 aborted)" "$OUT/emu_text.log" || { echo "FAIL emu_text: mismatches or aborts"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/emu_text.log"
    # The mutation canary: text_cases --canary (MemberName + "x") must mismatch.
    if env -u LD_PRELOAD EMU_CANARY=1 PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_text.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/text_cases" "$(cn 1500)" \
        >"$OUT/emu_text_canary.log" 2>&1; then
        echo "FAIL emu_text: the canary port produced no mismatches"; step_failed $LINENO
    else
        env -u LD_PRELOAD tail -1 "$OUT/emu_text_canary.log" | sed 's/^/canary: /'
    fi
    }
    suite_font() {
    # Milestone 67: MtxFont's measure / word wrap and the UTF-8 helpers (tools/parity/emu_font.py): GetUTF8Size,
    # GetUTF8Char, Length_MLS, PointerOfIndex_MLS, CharAt_MLS, CalcWordEnd, MtxFont GetUniCharWidth /
    # GetStringWidth / DrawString / GetStringSizeR / DrawStringR, GameClass CalcStrLineCount /
    # CreateStrParseMessage. Unrun: GetUTF8Char 0x37bbe8 and CharAt_MLS 0x37bf80 / 0x37bfdc..0x37bfe4 (a 0xf8..0xfb
    # lead copies 5 bytes into a 4-byte int: the stack guard aborts), CharAt_MLS 0x37bf98 / 0x37bf9c (dead: 0x37bf94
    # is reached only from the non-ASCII branches, bit 7 set), DrawStringR 0x36f8bc (dead: an empty string returned
    # at 0x36f630 already), and the __stack_chk_fail calls.
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/font_cases.cpp \
        src/game/font_wrap.cpp -o "$OUT/font_cases" || step_failed $LINENO
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_font.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/font_cases" $(n 3000) \
        >"$OUT/emu_font.log" 2>&1 || { echo "FAIL emu_font"; tail -8 "$OUT/emu_font.log"; step_failed $LINENO; }
    for want in "GetUTF8Size            31 / 31" "GetUTF8Char            45 / 47" "Length_MLS             40 / 40" \
                "PointerOfIndex_MLS     41 / 41" "CharAt_MLS             75 / 82" "CalcWordEnd            114 / 114" \
                "GetUniCharWidth        7 / 7" "GetStringWidth         5 / 5" "DrawString             281 / 281" \
                "GetStringSizeR         18 / 18" "DrawStringR            219 / 221" "CalcStrLineCount       27 / 28" \
                "CreateStrParseMessage  26 / 27"; do
        covq "coverage $want" "$OUT/emu_font.log" || { echo "FAIL emu_font: coverage $want"; step_failed $LINENO; }
    done
    grep -q " 0 mismatches (" "$OUT/emu_font.log" || { echo "FAIL emu_font: mismatches"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/emu_font.log"
    # The mutation canary: font_cases --canary (CalcWordEnd without the '-' break) must mismatch.
    if env -u LD_PRELOAD EMU_CANARY=1 EMU_OPS=6 PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_font.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/font_cases" 3000 \
        >"$OUT/emu_font_canary.log" 2>&1; then
        echo "FAIL emu_font: the canary port produced no mismatches"; step_failed $LINENO
    else
        env -u LD_PRELOAD tail -1 "$OUT/emu_font_canary.log" | sed 's/^/canary: /'
    fi
    }
    suite_fieldmsg() {
    # Milestone 68: FieldClass's message window (tools/parity/emu_fieldmsg.py): SetMessage, MoveMessage,
    # SetMessageYesNo, StartMessageSelect, MoveMessageSelect, DrawMessage, Init / Release, the flag / mode /
    # select setters. Unrun: StartMessageSelect 0x3c4c18..0x3c4c28 (the exception landing pad of operator new's
    # MenuItem constructor) and DrawMessage 0x3c52a8 (__stack_chk_fail).
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/fieldmsg_cases.cpp \
        src/game/field_msg.cpp src/game/font_wrap.cpp -o "$OUT/fieldmsg_cases" || step_failed $LINENO
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_fieldmsg.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/fieldmsg_cases" $(n 2000) \
        >"$OUT/emu_fieldmsg.log" 2>&1 || { echo "FAIL emu_fieldmsg"; tail -8 "$OUT/emu_fieldmsg.log"; step_failed $LINENO; }
    for want in "SetMessage             212 / 212" "MoveMessage            331 / 331" "SetMessageYesNo        27 / 27" \
                "StartMessageSelect     195 / 200" "MoveMessageSelect      31 / 31" "DrawMessage            73 / 74" \
                "ReleaseMessage         37 / 37" "InitMessageInfo        17 / 17"; do
        covq "coverage $want" "$OUT/emu_fieldmsg.log" || { echo "FAIL emu_fieldmsg: coverage $want"; step_failed $LINENO; }
    done
    for st in 0 1 2 3 4 5; do
        [[ $FAST -eq 1 ]] || [[ $(grep -oP "MoveMessage from state $st: \K[0-9]+" "$OUT/emu_fieldmsg.log") -ge 50 ]] ||
            { echo "FAIL emu_fieldmsg: MoveMessage from state $st under 50 times"; step_failed $LINENO; }
    done
    env -u LD_PRELOAD tail -1 "$OUT/emu_fieldmsg.log" | grep -q " 0 mismatches$" || { echo "FAIL emu_fieldmsg: mismatches"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/emu_fieldmsg.log"
    # The mutation canary: fieldmsg_cases --canary (the key delay one tick longer) must mismatch.
    if env -u LD_PRELOAD EMU_CANARY=1 PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_fieldmsg.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/fieldmsg_cases" "$(cn 300)" \
        >"$OUT/emu_fieldmsg_canary.log" 2>&1; then
        echo "FAIL emu_fieldmsg: the canary port produced no mismatches"; step_failed $LINENO
    else
        env -u LD_PRELOAD tail -1 "$OUT/emu_fieldmsg_canary.log" | sed 's/^/canary: /'
    fi
    }
    suite_fieldsent() {
    # Milestone 69: FieldClass's SENTENCE blocks (tools/parity/emu_fieldsent.py): ScriptSentence, MoveSentence,
    # DrawSentence, IsSentenceActive, both ReleaseSentence, InitSentenceInfo, InitSentence, SetSentenceNextMode,
    # and NAME_INPUT's SetMenuNameInput + MenuClass::Set_NameInputData (every instruction of all eleven).
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/fieldsent_cases.cpp \
        src/game/field_sentence.cpp src/game/field_name_input.cpp src/game/font_wrap.cpp -o "$OUT/fieldsent_cases" || step_failed $LINENO
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_fieldsent.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/fieldsent_cases" $(n 2000) \
        >"$OUT/emu_fieldsent.log" 2>&1 || { echo "FAIL emu_fieldsent"; tail -8 "$OUT/emu_fieldsent.log"; step_failed $LINENO; }
    for want in "ReleaseSentence()      180 / 180" "ReleaseSentence(slot)  37 / 37" "InitSentenceInfo       131 / 131" \
                "InitSentence           10 / 10" "SetSentenceNextMode    2 / 2" "ScriptSentence         262 / 262" \
                "IsSentenceActive       64 / 64" "MoveSentence           261 / 261" "DrawSentence           420 / 420" \
                "SetMenuNameInput       77 / 77" "Set_NameInputData      8 / 8"; do
        covqF "coverage $want" "$OUT/emu_fieldsent.log" || { echo "FAIL emu_fieldsent: coverage $want"; step_failed $LINENO; }
    done
    for st in 1 2 3; do
        [[ $FAST -eq 1 ]] || [[ $(grep -oP "MoveSentence slot in state $st: \K[0-9]+" "$OUT/emu_fieldsent.log") -ge 1000 ]] ||
            { echo "FAIL emu_fieldsent: MoveSentence slots in state $st under 1000"; step_failed $LINENO; }
    done
    grep -q "763 real SENTENCE lines" "$OUT/emu_fieldsent.log" || { echo "FAIL emu_fieldsent: real SENTENCE lines"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/emu_fieldsent.log" | grep -q " 0 mismatches$" || { echo "FAIL emu_fieldsent: mismatches"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/emu_fieldsent.log"
    # The mutation canary: fieldsent_cases --canary (mode 2 lines one tick late) must mismatch.
    if env -u LD_PRELOAD EMU_CANARY=1 PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_fieldsent.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/fieldsent_cases" "$(cn 300)" \
        >"$OUT/emu_fieldsent_canary.log" 2>&1; then
        echo "FAIL emu_fieldsent: the canary port produced no mismatches"; step_failed $LINENO
    else
        env -u LD_PRELOAD tail -1 "$OUT/emu_fieldsent_canary.log" | sed 's/^/canary: /'
    fi
    }
    suite_trigger() {
    # Milestone 70: FieldClass's trigger queue and event waits (tools/parity/emu_trigger.py): InitTriggerInfo,
    # AddTrigger (both), RemoveTrigger, GetTriggerInfo / Name, CheckTrigger, MoveTrigger, the 14 SetTrigger*,
    # SetTriggerKeyTrigger / KeyPush, MovePlayerOfTrigger, IsMovePlayerActiveOfTrigger,
    # IsAppearEventRangeInTrigger, SetRegistryPositive, UpdateWait, MoveWait.
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/trigger_cases.cpp \
        src/game/field_trigger.cpp -o "$OUT/trigger_cases" || step_failed $LINENO
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_trigger.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/trigger_cases" $(n 2000) \
        >"$OUT/emu_trigger.log" 2>&1 || { echo "FAIL emu_trigger"; tail -8 "$OUT/emu_trigger.log"; step_failed $LINENO; }
    # Full coverage except MoveTrigger's shift loop (dead: it always removes the last entry, i == count - 1)
    # and SetTriggerKeyPush's chara-not-found NULL load (0x3c2828, an original fault the cases never build).
    [[ $FAST -eq 1 ]] || [[ $(grep -c "coverage .*instructions$" "$OUT/emu_trigger.log") -eq 28 ]] ||
        { echo "FAIL emu_trigger: coverage"; grep "not run" "$OUT/emu_trigger.log"; step_failed $LINENO; }
    covqF "coverage MoveTrigger                  28 / 66" "$OUT/emu_trigger.log" || { echo "FAIL emu_trigger: MoveTrigger coverage"; step_failed $LINENO; }
    covqF "coverage SetTriggerKeyPush            282 / 283 instructions (not run: 0x3c2828)" "$OUT/emu_trigger.log" ||
        { echo "FAIL emu_trigger: SetTriggerKeyPush coverage"; step_failed $LINENO; }
    for k in touch_path wait_done overflow; do
        [[ $FAST -eq 1 ]] || [[ $(grep -oP "emu_trigger: $k \K[0-9]+" "$OUT/emu_trigger.log") -ge 500 ]] || { echo "FAIL emu_trigger: $k under 500"; step_failed $LINENO; }
    done
    env -u LD_PRELOAD tail -1 "$OUT/emu_trigger.log" | grep -q " 0 mismatches$" || { echo "FAIL emu_trigger: mismatches"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/emu_trigger.log"
    # The mutation canary: trigger_cases --canary (CheckTrigger ignores the param) must mismatch.
    if env -u LD_PRELOAD EMU_CANARY=1 PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_trigger.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/trigger_cases" "$(cn 300)" >"$OUT/emu_trigger_canary.log" 2>&1; then
        echo "FAIL emu_trigger: the canary port produced no mismatches"; step_failed $LINENO
    else
        env -u LD_PRELOAD tail -1 "$OUT/emu_trigger_canary.log" | sed 's/^/canary: /'
    fi
    }
    suite_event() {
    # Milestone 71: the event VM tick and boot checks (tools/parity/emu_event.py): the info stacks (Push / Pop),
    # MoveEvent (both), MoveEventScript, MoveEventWait, the wait blocks, CheckStartEvent, IsAppearEvent*,
    # UpdateEventAppear (both), GetEventActiveState, CheckRangeEvent and the count / ID / index lookups.
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/event_cases.cpp \
        src/game/field_eventvm.cpp src/game/field_trigger.cpp -o "$OUT/event_cases" || step_failed $LINENO
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_event.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/event_cases" $(n 2000) \
        >"$OUT/emu_event.log" 2>&1 || { echo "FAIL emu_event"; tail -8 "$OUT/emu_event.log"; step_failed $LINENO; }
    # Full coverage except the provably dead paths: IsAppearEventAuto / Parallel's and CheckStartEvent boots 4 / 5's
    # "ID not found" exits (the scan meets the event's own index) and MoveEvent's NULL info (0x3d2590: a state-4
    # pop needs the two infos a CALL pushes; only a scene change can interrupt that, and the field re-inits then).
    [[ $FAST -eq 1 ]] || [[ $(grep -c "coverage .*instructions$" "$OUT/emu_event.log") -eq 47 ]] ||
        { echo "FAIL emu_event: coverage"; grep "not run" "$OUT/emu_event.log"; step_failed $LINENO; }
    for want in "coverage IsAppearEventAuto            37 / 43" "coverage IsAppearEventParallel        37 / 43" \
                "coverage CheckStartEvent              134 / 136 instructions (not run: 0x3d1c4c 0x3d1cac)" \
                "coverage MoveEvent(i,b)               138 / 140 instructions (not run: 0x3d2590 0x3d2594)" \
                "coverage CallCommonEvent              42 / 43 instructions (not run: 0x3d1ff4)" \
                "coverage GetResultCommonEvent         40 / 41 instructions (not run: 0x3d20b4)"; do
        # M75 open gaps: CallCommonEvent / GetResultCommonEvent's "ID not found" (-1) paths go on to read
        # [FieldClass+0xf3e0][-1] (GetEventBootCondition / MoveEvent have no bounds check), so the generator only
        # calls loaded IDs; GetResultCommonEvent's second scan can only miss after CallCommonEvent's identical one.
        grep -qF "$want" "$OUT/emu_event.log" || { echo "FAIL emu_event: missing '$want'"; step_failed $LINENO; }
    done
    for k in call wait_set wait_done overflow range_trig result_call; do
        [[ $FAST -eq 1 ]] || [[ $(grep -oP "emu_event: $k \K[0-9]+" "$OUT/emu_event.log") -ge 100 ]] || { echo "FAIL emu_event: $k under 100"; step_failed $LINENO; }
    done
    env -u LD_PRELOAD tail -1 "$OUT/emu_event.log" | grep -q " 0 mismatches$" || { echo "FAIL emu_event: mismatches"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/emu_event.log"
    # The mutation canary: event_cases --canary (MoveEventScript's mode 3 advances two lines) must mismatch.
    if env -u LD_PRELOAD EMU_CANARY=1 PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_event.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/event_cases" "$(cn 300)" >"$OUT/emu_event_canary.log" 2>&1; then
        echo "FAIL emu_event: the canary port produced no mismatches"; step_failed $LINENO
    else
        env -u LD_PRELOAD tail -1 "$OUT/emu_event_canary.log" | sed 's/^/canary: /'
    fi
    }
    suite_chara() {
    # Milestone 72: the field chara lookups, CheckMovePass and the chara event producers (tools/parity/emu_chara.py):
    # SelectedEvent / IsSelectedEvent, MoveCharaActiveHit, MoveCharaPassiveHit (both), MoveCharaEvent,
    # GetCharaOf*, GetAppearEventDataOfPosition and the chara word predicates.
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/chara_cases.cpp \
        src/game/field_chara.cpp src/game/field_trigger.cpp -o "$OUT/chara_cases" || step_failed $LINENO
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_chara.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/chara_cases" $(n 2000) \
        >"$OUT/emu_chara.log" 2>&1 || { echo "FAIL emu_chara"; tail -8 "$OUT/emu_chara.log"; step_failed $LINENO; }
    # Full coverage except the provably dead counter-cell step on a bad layer (IsSelectedEvent 0x3b8328,
    # SelectedEvent 0x3b8a54): a layer < 0 or >= the layer count gives cell flags 1, never the counter bit 0x20.
    [[ $FAST -eq 1 ]] || [[ $(grep -c "coverage .*instructions$" "$OUT/emu_chara.log") -eq 26 ]] ||
        { echo "FAIL emu_chara: coverage"; grep "not run" "$OUT/emu_chara.log"; step_failed $LINENO; }
    for want in "coverage IsSelectedEvent                      116 / 117 instructions (not run: 0x3b8328)" \
                "coverage SelectedEvent                        171 / 172 instructions (not run: 0x3b8a54)"; do
        covqF "$want" "$OUT/emu_chara.log" || { echo "FAIL emu_chara: missing '$want'"; step_failed $LINENO; }
    done
    for k in blocked_chara select_trig turn overflow move_end_trig; do
        [[ $FAST -eq 1 ]] || [[ $(grep -oP "emu_chara: $k \K[0-9]+" "$OUT/emu_chara.log") -ge 100 ]] || { echo "FAIL emu_chara: $k under 100"; step_failed $LINENO; }
    done
    for k in active_trig passive_trig event_found; do
        [[ $FAST -eq 1 ]] || [[ $(grep -oP "emu_chara: $k \K[0-9]+" "$OUT/emu_chara.log") -ge 10 ]] || { echo "FAIL emu_chara: $k under 10"; step_failed $LINENO; }
    done
    env -u LD_PRELOAD tail -1 "$OUT/emu_chara.log" | grep -q " 0 mismatches$" || { echo "FAIL emu_chara: mismatches"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/emu_chara.log"
    # The mutation canary: chara_cases --canary (CheckMovePass skips the walking charas' after-cells) must mismatch.
    if env -u LD_PRELOAD EMU_CANARY=1 PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_chara.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/chara_cases" "$(cn 300)" >"$OUT/emu_chara_canary.log" 2>&1; then
        echo "FAIL emu_chara: the canary port produced no mismatches"; step_failed $LINENO
    else
        env -u LD_PRELOAD tail -1 "$OUT/emu_chara_canary.log" | sed 's/^/canary: /'
    fi
    }
    suite_script() {
    # Milestone 105: the rest of FieldClass::MoveScript (the 52 opcodes the earlier harnesses left) and the FieldClass /
    # GameClass functions it calls: the member HP / MP / condition / level writers, the party-wide tables, the bags
    # (AddItem, SortItem, MargeItem, MargePartyData), ScriptShop, the palette targets (tools/parity/emu_script.py): every
    # distinct shipped line (4830) on generated worlds, random and directed lines; every instruction of the ranges must
    # run. Canary: SetMemberHp ignores the "absolute" bit.
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/script_cases.cpp \
        src/game/field_script.cpp src/game/game_run.cpp src/game/battle_core.cpp src/game/battle_formula.cpp src/game/member_ability.cpp \
        src/game/ability_slots.cpp src/game/field_party.cpp -o "$OUT/script_cases" || step_failed $LINENO
    env -u LD_PRELOAD EMU_SCRIPT_REAL="$(n 100)" PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh \
        tools/parity/emu_script.py orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb \
        "$OUT/script_cases" "$(n 4000)" >"$OUT/emu_script.log" 2>&1 ||
        { echo "FAIL emu_script"; tail -8 "$OUT/emu_script.log"; step_failed $LINENO; }
    covq "(4830 of 4830 shipped lines), 0 mismatches, 0 ranges not full" "$OUT/emu_script.log" ||
        { echo "FAIL emu_script: shipped lines / coverage"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/emu_script.log"
    if env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_script.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/script_cases" 50 105 --canary \
        >"$OUT/emu_script_canary.log" 2>&1; then
        echo "ok   emu_script canary caught"
    else
        echo "FAIL emu_script canary not caught"; tail -3 "$OUT/emu_script_canary.log"; step_failed $LINENO
    fi
    }
    suite_load() {
    # Milestone 105: the file loaders (fs/rom_loaders.cpp): LoadMessageData / LoadMessageData_UTF8 / ReadStoryMessageData in
    # six languages, LoadMapHeader / InitMapDataInfo, ReadBuffPackAndHeaderMap and LoadCommonEvent / LoadEventData /
    # InitEventObserveTarget on every shipped map, LoadItemData's whole records (tools/parity/emu_load.py); every
    # instruction of the ranges must run. Canary: the next language's texts.
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/load_cases.cpp \
        src/fs/rom_loaders.cpp src/fs/map_data.cpp src/fs/obb_archive.cpp src/game/field_load.cpp src/game/field_eventvm.cpp \
        src/game/field_trigger.cpp src/game/member_ability.cpp -o "$OUT/load_cases" || step_failed $LINENO
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_load.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/load_cases" "$(n 100)" \
        >"$OUT/emu_load.log" 2>&1 || { echo "FAIL emu_load"; tail -8 "$OUT/emu_load.log"; step_failed $LINENO; }
    covq ", 0 mismatches, 0 ranges not full" "$OUT/emu_load.log" || { echo "FAIL emu_load: coverage"; step_failed $LINENO; }
    covq "1679 maps" "$OUT/emu_load.log" || { echo "FAIL emu_load: not every map"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/emu_load.log"
    if env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_load.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/load_cases" 5 --canary \
        >"$OUT/emu_load_canary.log" 2>&1; then
        echo "ok   emu_load canary caught"
    else
        echo "FAIL emu_load canary not caught"; tail -3 "$OUT/emu_load_canary.log"; step_failed $LINENO
    fi
    }
    suite_fieldtick() {
    # Milestone 105 ("Seam safety"): the field ticks of the tick_* replays against the original's SceneMain (real LoadMap,
    # scripts, charas, messages, player) under unicorn, state and call counts after every tick.
    local t want
    for t in "tick_town 747 4" "tick_world 429 2" "tick_scene 642 1" "tick_stairs 1050 2" "tick_inn 600 1" "tick_encount 1620 2" \
        "tick_opening 3118 10" "tick_harbour 3543 8" "tick_load 141 1" "tick_resume 161 1" "tick_castle 161 1" \
        "tick_menu 99 1" "tick_wmap 115 1" "tick_help 82 1" \
        "tick_party 349 2" "tick_shop 189 2" "tick_save 667 4" \
        "tick_clear 103 1" "tick_clear_load 176 1" "tick_rest 600 1" "tick_fog_sunset 250 1" "tick_fog_night 250 1" \
        "shake_all 200 1" "shake_list 1999 2" "shake_charas 990 3" "shake_three 1250 1" "shake_drift 1249 2" "shake_tilted 1249 2" "shake_tilted_charas 1248 3"; do
        read -r t want maps <<<"$t"
        env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_fieldtick.py \
            orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/$t.ft" >"$OUT/emu_$t.log" 2>&1 ||
            { echo "FAIL emu_fieldtick $t"; head -6 "$OUT/emu_$t.log" | cut -c1-400; step_failed $LINENO; }
        grep -qE "^emu_fieldtick: $want ticks, $maps map loads, 0 state mismatches, 0 count mismatches, 0 record mismatches$" "$OUT/emu_$t.log" ||
            { echo "FAIL emu_fieldtick $t: want $want ticks, $maps map loads"; step_failed $LINENO; }
        echo "$t: $(env -u LD_PRELOAD tail -1 "$OUT/emu_$t.log")"
    done
    if env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_fieldtick.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/tick_canary.ft" --canary \
        >"$OUT/emu_fieldtick_canary.log" 2>&1 && grep -q "MoveChara port 2 original 1" "$OUT/emu_fieldtick_canary.log"; then
        echo "ok   emu_fieldtick canary (charas stepped twice) caught"
    else
        echo "FAIL emu_fieldtick canary not caught"; tail -3 "$OUT/emu_fieldtick_canary.log"; step_failed $LINENO
    fi
    if env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_fieldtick.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/tick_rest_canary.ft" --canary \
        >"$OUT/emu_rest_canary.log" 2>&1 && grep -q "RECORDS tick .*members" "$OUT/emu_rest_canary.log"; then
        echo "ok   emu_fieldtick canary (a rest that does not heal) caught"
    else
        echo "FAIL emu_fieldtick records canary not caught"; tail -3 "$OUT/emu_rest_canary.log"; step_failed $LINENO
    fi
    if env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_fieldtick.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/tick_fog_canary.ft" --canary \
        >"$OUT/emu_fog_canary.log" 2>&1 && grep -q "colours fog c0d0ffff/ffffae88 menu" "$OUT/emu_fog_canary.log"; then
        echo "ok   emu_fieldtick canary (every colour is the default fog's) caught"
    else
        echo "FAIL emu_fieldtick fog canary not caught"; tail -3 "$OUT/emu_fog_canary.log"; step_failed $LINENO
    fi
    }
    suite_mapchg() {
    # Milestone 98 (playtest bug B5): MoveScript MAP_WRITE (0x2f) / MAP_FLAGS_CHANGE (0x64), IsMapFlags,
    # IsLayerEnable, IsLayerAttributeEnable, IsEventStartEnabled (tools/parity/emu_mapchg.py): the real MoveScript on a
    # generated map / flag state; every MAP_WRITE / MAP_FLAGS_CHANGE line of the shipped scripts (2109, from main.obb)
    # as directed cases; every instruction of the ranges must run. Canary: MAP_WRITE one row lower.
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/mapchg_cases.cpp \
        src/game/field_player.cpp src/game/field_eventvm.cpp src/game/field_charanim.cpp src/game/field_charscript.cpp src/game/field_charinit.cpp src/game/field_chartick.cpp src/game/field_charact.cpp src/game/field_chara.cpp src/game/field_trigger.cpp -o "$OUT/mapchg_cases" || step_failed $LINENO
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_mapchg.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/mapchg_cases" $(n 3000) \
        >"$OUT/emu_mapchg.log" 2>&1 || { echo "FAIL emu_mapchg"; tail -8 "$OUT/emu_mapchg.log"; step_failed $LINENO; }
    grep -qE "^emu_mapchg: [0-9]+ cases \(2109 shipped lines\), 0 mismatches, 0 ranges not full$" "$OUT/emu_mapchg.log" ||
        { echo "FAIL emu_mapchg: shipped lines / coverage"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/emu_mapchg.log"
    if env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_mapchg.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/mapchg_cases" "$(cn 300)" 98 --canary >"$OUT/emu_mapchg_canary.log" 2>&1; then
        echo "ok   emu_mapchg canary caught"
    else
        echo "FAIL emu_mapchg canary not caught"; tail -3 "$OUT/emu_mapchg_canary.log"; step_failed $LINENO
    fi
    }
    suite_scroll() {
    # Milestone 100 (After B6: the story-path verification): FieldClass's scroll records (InitScrollInfo, InitScroll,
    # MoveScroll, GetScrollPosX / Y / Z, GetScrollPosition, GetCurrentScrollX / Y, IsAddScroll, GetScrollDistanceX /
    # Y), the view mode / oblique / zoom state (InitViewMode, ChangeViewMode, SetNextViewMode, IsUpdateViewMode,
    # UpdateViewMode, IsViewMode3D, InitObliqueInfo, InitMapZoomInfo, SetOblique, SetMapZoom, MoveOblique,
    # MoveMapZoom, IsObliqueActive, IsMapZoomActive, GetFogAlpha), IsMiniMapVisible, IsTeleportEnabled,
    # GameClass::IsMapDataEnabled and MoveScript MAP_SCROLL / VIEW_MODE_CHANGE / OBLIQUE / MAP_ZOOM
    # (tools/parity/emu_scroll.py): op sequences on a generated FieldClass image; every shipped line of the four
    # opcodes (109, from main.obb) as directed cases; every instruction of the ranges must run. Canary: MoveScroll
    # drops the accumulator's modulo.
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/scroll_cases.cpp \
        src/game/field_scroll.cpp src/game/field_trigger.cpp src/game/field_chara.cpp -o "$OUT/scroll_cases" || step_failed $LINENO
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_scroll.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/scroll_cases" $(n 4000) \
        >"$OUT/emu_scroll.log" 2>&1 || { echo "FAIL emu_scroll"; tail -8 "$OUT/emu_scroll.log"; step_failed $LINENO; }
    grep -qE "^emu_scroll: [0-9]+ cases \(109 shipped lines\), 0 mismatches, 0 ranges not full$" "$OUT/emu_scroll.log" ||
        { echo "FAIL emu_scroll: shipped lines / coverage"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/emu_scroll.log"
    if env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_scroll.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/scroll_cases" "$(cn 300)" 100 --canary >"$OUT/emu_scroll_canary.log" 2>&1; then
        echo "ok   emu_scroll canary caught"
    else
        echo "FAIL emu_scroll canary not caught"; tail -3 "$OUT/emu_scroll_canary.log"; step_failed $LINENO
    fi
    }
    suite_fieldefc() {
    # Milestone 104: the field effects (AddEffect x 6 .. MoveEffect, MoveScript EFFECT / EFFECT_STOP), the background
    # layer anime, the far backdrop, LoadResource / LoadResourceImage (game/field_effect.cpp on shared memory images),
    # ScriptEncount / LoadFormation, SetMapChange + its callers, LoadChipImage / LoadChipAttribute / LoadEncountData
    # (game/field_load.cpp) and LoadMapInfo's fields against fs::ParseMapInfo on all 1679 maps
    # (tools/parity/emu_fieldefc.py): all 455 shipped EFFECT lines, every formation, every capk.dat block; every
    # instruction of the ranges must run (the proven-dead ones in DEAD) and every gate path. The canary (an anchor 16
    # px low, the parallax not halved, the sea's loop a tile short, an area a cell wide, ENCOUNT's flag 2 lost,
    # SetMapChange's keep flipped) must mismatch in all six kinds.
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/fieldefc_cases.cpp \
        src/game/field_effect.cpp src/game/field_load.cpp src/game/field_drawchara.cpp src/fs/map_data.cpp src/fs/rom_loaders.cpp \
        src/fs/obb_archive.cpp src/game/mtx_efc.cpp src/game/mtx_anm.cpp src/game/field_chartick.cpp \
        src/game/field_charact.cpp src/game/battle_core.cpp src/game/battle_formula.cpp src/game/member_ability.cpp \
        src/game/field_chara.cpp src/game/field_trigger.cpp src/game/field_player.cpp src/game/field_eventvm.cpp \
        src/game/field_charanim.cpp src/game/field_charscript.cpp src/game/field_charinit.cpp -o "$OUT/fieldefc_cases" || step_failed $LINENO
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_fieldefc.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/fieldefc_cases" "$(n 3000)" \
        >"$OUT/emu_fieldefc.log" 2>&1 || { echo "FAIL emu_fieldefc"; tail -8 "$OUT/emu_fieldefc.log"; step_failed $LINENO; }
    [[ $FAST -eq 1 ]] || grep -qE "455 EFFECT / 1 ENCOUNT lines, 1679 maps\), [0-9]+ instructions, 0 mismatches, 0 ranges not full, 0 gates at 0$" "$OUT/emu_fieldefc.log" ||
        { echo "FAIL emu_fieldefc: shipped lines / coverage / gates"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/emu_fieldefc.log"
    if env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_fieldefc.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/fieldefc_cases" 60 104 --canary \
        >"$OUT/emu_fieldefc_canary.log" 2>&1; then
        echo "ok   emu_fieldefc canary caught"
    else
        echo "FAIL emu_fieldefc: a canary kind produced no mismatch"; tail -3 "$OUT/emu_fieldefc_canary.log"; step_failed $LINENO
    fi
    }
    suite_palette() {
    # Milestone 106: PaletteCtrlClass (all 35 functions) and BattleClass's users of it (SetStatusPal, SetPaletteFade,
    # StartFlushPalette, BSC_SetPalette*, SetBtlBgFadeEvent ..., the palette calls inside the action functions)
    # (tools/parity/emu_palette.py): op sequences on the 512 work records and the texture colours, compared whole after
    # every op; every instruction of the ranges must run. Canary: PaletteExec twice a tick.
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/palette_cases.cpp \
        src/game/palette_ctrl.cpp src/game/battle_palette.cpp src/game/mtx_efc.cpp src/game/mtx_anm.cpp \
        src/game/battle_core.cpp src/game/battle_formula.cpp src/game/member_ability.cpp -o "$OUT/palette_cases" || step_failed $LINENO
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_palette.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/palette_cases" $(n 3000) \
        >"$OUT/emu_palette.log" 2>&1 || { echo "FAIL emu_palette"; tail -8 "$OUT/emu_palette.log"; step_failed $LINENO; }
    [[ $FAST -eq 1 ]] || grep -qE "^emu_palette: [0-9]+ cases \([0-9]+ ops\), 0 mismatches, 0 ranges not full$" "$OUT/emu_palette.log" ||
        { echo "FAIL emu_palette: coverage"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/emu_palette.log"
    if env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_palette.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/palette_cases" "$(cn 300)" 106 --canary >"$OUT/emu_palette_canary.log" 2>&1; then
        echo "ok   emu_palette canary caught"
    else
        echo "FAIL emu_palette canary not caught"; tail -3 "$OUT/emu_palette_canary.log"; step_failed $LINENO
    fi
    }
    suite_sound() {
    # Milestone 107 (B3): SoundCtrlClass, MtxSoundManager's sources, MtxSoundDataManager (tools/parity/emu_sound.py); the
    # OpenSL ES calls, the file loads and the clock are logged. Canary: a jingle leaves the running tune's id.
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/sound_cases.cpp src/audio/sound_ctrl.cpp \
        -o "$OUT/sound_cases" || step_failed $LINENO
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_sound.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/sound_cases" $(n 3000) \
        >"$OUT/emu_sound.log" 2>&1 || { echo "FAIL emu_sound"; tail -8 "$OUT/emu_sound.log"; step_failed $LINENO; }
    [[ $FAST -eq 1 ]] || grep -qE "^emu_sound: [0-9]+ cases \([0-9]+ ops\), 0 mismatches, 0 ranges not full, " "$OUT/emu_sound.log" ||
        { echo "FAIL emu_sound: coverage"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/emu_sound.log"
    if env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_sound.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/sound_cases" "$(cn 300)" 107 --canary >"$OUT/emu_sound_canary.log" 2>&1; then
        echo "ok   emu_sound canary caught"
    else
        echo "FAIL emu_sound canary not caught"; tail -3 "$OUT/emu_sound_canary.log"; step_failed $LINENO
    fi
    }
    suite_scene() {
    # Milestone 107: SceneDraw, the message / gil windows, the field timer, the screen filter, the connect / scene pause and end
    # modes, MtxParticle and the three monster deaths' spawns (tools/parity/emu_scene.py). Canary: the menu pause's fade is a
    # tick short, the particles have no gravity.
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/scene_cases.cpp \
        src/game/field_window.cpp src/game/field_pause.cpp src/game/mtx_particle.cpp src/game/mtx_efc.cpp src/game/mtx_anm.cpp \
        src/game/field_chartick.cpp src/game/field_charact.cpp src/game/battle_core.cpp src/game/battle_formula.cpp \
        src/game/member_ability.cpp src/game/field_chara.cpp src/game/field_trigger.cpp src/game/field_player.cpp \
        src/game/field_eventvm.cpp src/game/field_charanim.cpp src/game/field_charscript.cpp src/game/field_charinit.cpp \
        -o "$OUT/scene_cases" || step_failed $LINENO
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_scene.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/scene_cases" $(n 3000) \
        >"$OUT/emu_scene.log" 2>&1 || { echo "FAIL emu_scene"; tail -8 "$OUT/emu_scene.log"; step_failed $LINENO; }
    [[ $FAST -eq 1 ]] || grep -qE "^emu_scene: [0-9]+ cases, 0 mismatches, 0 ranges not full, " "$OUT/emu_scene.log" ||
        { echo "FAIL emu_scene: coverage"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/emu_scene.log"
    if env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_scene.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/scene_cases" "$(cn 300)" 107 --canary >"$OUT/emu_scene_canary.log" 2>&1; then
        echo "ok   emu_scene canary caught"
    else
        echo "FAIL emu_scene canary not caught"; tail -3 "$OUT/emu_scene_canary.log"; step_failed $LINENO
    fi
    }
    suite_lib() {
    # Milestone 114: the engine's leaf code (tools/parity/emu_lib.py): matrices, camera, sprite list, UI cells and icons, the file
    # reader, the ICP pictures, the random seed; every instruction of the ranges must run. Canary: LookAt without the eye's height,
    # the sprite layers turned over.
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc -Ithird_party/stb tools/parity/lib_cases.cpp \
        src/game/mtx_math.cpp src/game/mtx_efc.cpp src/game/mtx_anm.cpp src/game/sprite_list.cpp src/game/game_rand.cpp \
        src/render/icp_image.cpp src/render/stb_impl.cpp -o "$OUT/lib_cases" || step_failed $LINENO
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_lib.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/lib_cases" $(n 30000) \
        >"$OUT/emu_lib.log" 2>&1 || { echo "FAIL emu_lib"; tail -8 "$OUT/emu_lib.log"; step_failed $LINENO; }
    covq "^emu_lib: [0-9]* cases, 0 mismatches, 0 ranges not full" "$OUT/emu_lib.log" ||
        { echo "FAIL emu_lib: coverage"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/emu_lib.log"
    if env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_lib.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/lib_cases" "$(cn 1500)" 3 --canary >"$OUT/emu_lib_canary.log" 2>&1; then
        echo "ok   emu_lib canary caught"
    else
        echo "FAIL emu_lib canary not caught"; tail -3 "$OUT/emu_lib_canary.log"; step_failed $LINENO
    fi
    }
    suite_leaf() {
    # Milestone 118 (CLAUDE.md (22)): the last functions that were only ever compared inside their callers, called directly
    # (tools/parity/emu_leaf.py): ReadLevelData, GetCommandAbilityData, GetEnemyData, GetBootConditionName, MATH_MINF / MATH_MAXF.
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/leaf_cases.cpp src/game/member_ability.cpp \
        src/game/mtx_anm.cpp src/fs/event_data.cpp src/fs/battle_data.cpp src/fs/rom_loaders.cpp -o "$OUT/leaf_cases" || step_failed $LINENO
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_leaf.py orig/android/lib/arm64-v8a/libjniproxy.so \
        orig/android/assets/main.obb "$OUT/leaf_cases" $(n 20000) >"$OUT/emu_leaf.log" 2>&1 ||
        { echo "FAIL emu_leaf"; tail -8 "$OUT/emu_leaf.log"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/emu_leaf.log"
    if env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_leaf.py orig/android/lib/arm64-v8a/libjniproxy.so \
        orig/android/assets/main.obb "$OUT/leaf_cases" 100 --canary >"$OUT/emu_leaf_canary.log" 2>&1; then
        echo "ok   emu_leaf canary caught: $(env -u LD_PRELOAD tail -1 "$OUT/emu_leaf_canary.log")"
    else
        echo "FAIL emu_leaf canary not caught"; tail -3 "$OUT/emu_leaf_canary.log"; step_failed $LINENO
    fi
    }
    suite_run() {
    # Milestone 114: GameClass::run (the keys' repeat, the play time), init, LoadBootData, SettingMessageData, the monster records,
    # the members' looks and words (tools/parity/emu_run.py); every instruction of the ranges must run. Canary: the play time also
    # counts on the title.
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/run_cases.cpp src/game/game_run.cpp \
        src/game/member_ability.cpp -o "$OUT/run_cases" || step_failed $LINENO
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_run.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/run_cases" $(n 12000) \
        >"$OUT/emu_run.log" 2>&1 || { echo "FAIL emu_run"; tail -8 "$OUT/emu_run.log"; step_failed $LINENO; }
    covq "^emu_run: [0-9]* cases, 0 mismatches, 0 ranges not full" "$OUT/emu_run.log" ||
        { echo "FAIL emu_run: coverage"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/emu_run.log"
    if env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_run.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/run_cases" "$(cn 1500)" 3 --canary >"$OUT/emu_run_canary.log" 2>&1; then
        echo "ok   emu_run canary caught"
    else
        echo "FAIL emu_run canary not caught"; tail -3 "$OUT/emu_run_canary.log"; step_failed $LINENO
    fi
    }
    suite_title() {
    # Milestone 113: GameClass's main function and wipe, the scene change, the boot logos, the title, the error screen, the save
    # list's pictures (tools/parity/emu_title.py); every instruction of the ranges must run. Canary: the logo slides a step short.
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/title_cases.cpp src/game/game_main.cpp \
        src/game/save_images.cpp -o "$OUT/title_cases" || step_failed $LINENO
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_title.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/title_cases" $(n 30000) \
        >"$OUT/emu_title.log" 2>&1 || { echo "FAIL emu_title"; tail -8 "$OUT/emu_title.log"; step_failed $LINENO; }
    covq "^emu_title: [0-9]* cases, 0 mismatches, 0 ranges not full" "$OUT/emu_title.log" ||
        { echo "FAIL emu_title: coverage"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/emu_title.log"
    if env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_title.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/title_cases" "$(cn 1500)" 3 --canary >"$OUT/emu_title_canary.log" 2>&1; then
        echo "ok   emu_title canary caught"
    else
        echo "FAIL emu_title canary not caught"; tail -3 "$OUT/emu_title_canary.log"; step_failed $LINENO
    fi
    }
    suite_view() {
    # Milestones 110 / 111: layout.dat's player, the hand cursor and the draw functions of the menu's pages (all but Config)
    # (tools/parity/emu_view.py: every draw command in order); every instruction of the ranges must run. Canary: a
    # right-anchored text one pixel off.
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/view_cases.cpp \
        src/game/menu_view.cpp src/game/menu_view_pages.cpp src/game/menu_page.cpp src/game/menu_worldmap.cpp \
        src/game/menu_class.cpp src/game/menu_shop.cpp src/game/menu_equip.cpp src/game/menu_setup.cpp src/game/menu_job.cpp \
        src/game/battle_core.cpp src/game/battle_formula.cpp src/game/member_ability.cpp src/game/ability_slots.cpp \
        src/game/field_party.cpp src/game/save_view.cpp src/game/font_wrap.cpp -o "$OUT/view_cases" || step_failed $LINENO
    local c1 c2 c3  # (the canaries run beside the main run)
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_view.py orig/android/lib/arm64-v8a/libjniproxy.so \
        orig/android/assets/main.obb "$OUT/view_cases" "$(cn 300)" 110 --canary >"$OUT/emu_view_canary.log" 2>&1 &
    c1=$!
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_view.py orig/android/lib/arm64-v8a/libjniproxy.so \
        orig/android/assets/main.obb "$OUT/view_cases" "$(cn 300)" 111 --canary-cursor >"$OUT/emu_view_canary2.log" 2>&1 &
    c2=$!
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_view.py orig/android/lib/arm64-v8a/libjniproxy.so \
        orig/android/assets/main.obb "$OUT/view_cases" "$(cn 300)" 113 --canary-save >"$OUT/emu_view_canary3.log" 2>&1 &
    c3=$!
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_view.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/view_cases" $(n 20000) \
        >"$OUT/emu_view.log" 2>&1 || { echo "FAIL emu_view"; tail -8 "$OUT/emu_view.log"; step_failed $LINENO; }
    covq "^emu_view: [0-9]* cases, 0 mismatches, 0 ranges not full" "$OUT/emu_view.log" ||
        { echo "FAIL emu_view: coverage"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/emu_view.log"
    if wait "$c1"; then
        echo "ok   emu_view canary caught"
    else
        echo "FAIL emu_view canary not caught"; tail -3 "$OUT/emu_view_canary.log"; step_failed $LINENO
    fi
    if wait "$c2"; then
        echo "ok   emu_view cursor canary caught"
    else
        echo "FAIL emu_view cursor canary not caught"; tail -3 "$OUT/emu_view_canary2.log"; step_failed $LINENO
    fi
    if wait "$c3"; then
        echo "ok   emu_view save canary caught"
    else
        echo "FAIL emu_view save canary not caught"; tail -3 "$OUT/emu_view_canary3.log"; step_failed $LINENO
    fi
    }
    suite_btlwin() {
    # Milestone 112: the battle's windows, status marks, background, tints and target steps (tools/parity/emu_btlwin.py: every draw
    # leaf in order); every instruction of the ranges must run. Canary: the gauges' length rounds up.
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/btlwin_cases.cpp \
        src/game/battle_windows.cpp src/game/battle_core.cpp src/game/battle_formula.cpp src/game/member_ability.cpp \
        -o "$OUT/btlwin_cases" || step_failed $LINENO
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_btlwin.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/btlwin_cases" $(n 30000) \
        >"$OUT/emu_btlwin.log" 2>&1 || { echo "FAIL emu_btlwin"; tail -8 "$OUT/emu_btlwin.log"; step_failed $LINENO; }
    covq "^emu_btlwin: [0-9]* cases, 0 mismatches, 0 ranges not full" "$OUT/emu_btlwin.log" ||
        { echo "FAIL emu_btlwin: coverage"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/emu_btlwin.log"
    if env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_btlwin.py orig/android/lib/arm64-v8a/libjniproxy.so \
        orig/android/assets/main.obb "$OUT/btlwin_cases" "$(cn 300)" 1 --canary >"$OUT/emu_btlwin_canary.log" 2>&1; then
        echo "ok   emu_btlwin canary caught"
    else
        echo "FAIL emu_btlwin canary not caught"; tail -3 "$OUT/emu_btlwin_canary.log"; step_failed $LINENO
    fi
    }
    suite_flow() {
    # Milestone 112: MenuClass's formation page, name input, end and small helpers (tools/parity/emu_flow.py); every instruction of
    # the ranges must run. Canary: a swap leaves the rows with the places.
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/flow_cases.cpp src/game/menu_flow.cpp \
        src/game/menu_class.cpp src/game/menu_shop.cpp src/game/menu_equip.cpp src/game/menu_setup.cpp src/game/menu_job.cpp \
        src/game/battle_core.cpp src/game/battle_formula.cpp src/game/member_ability.cpp src/game/ability_slots.cpp \
        src/game/field_party.cpp src/game/font_wrap.cpp -o "$OUT/flow_cases" || step_failed $LINENO
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_flow.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/flow_cases" $(n 30000) \
        >"$OUT/emu_flow.log" 2>&1 || { echo "FAIL emu_flow"; tail -8 "$OUT/emu_flow.log"; step_failed $LINENO; }
    covq "^emu_flow: [0-9]* cases, 0 mismatches, 0 ranges not full" "$OUT/emu_flow.log" ||
        { echo "FAIL emu_flow: coverage"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/emu_flow.log"
    if env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_flow.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/flow_cases" "$(cn 1500)" 3 --canary >"$OUT/emu_flow_canary.log" 2>&1; then
        echo "ok   emu_flow canary caught"
    else
        echo "FAIL emu_flow canary not caught"; tail -3 "$OUT/emu_flow_canary.log"; step_failed $LINENO
    fi
    }
    suite_btltrans() {
    # Milestone 110: SetPlayerTransform, SetEnemyTransformStatus, CalcActivateParam, IsWeaponAnimeSetOK, SetBtlBgEffect,
    # PlayThrowItemEffect (tools/parity/emu_btltrans.py). Canary: the field's element lasts half as long.
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/btltrans_cases.cpp \
        src/game/battle_transform.cpp src/game/battle_core.cpp src/game/battle_formula.cpp src/game/member_ability.cpp \
        src/game/ability_slots.cpp src/game/field_party.cpp -o "$OUT/btltrans_cases" || step_failed $LINENO
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_btltrans.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/btltrans_cases" $(n 12000) \
        >"$OUT/emu_btltrans.log" 2>&1 || { echo "FAIL emu_btltrans"; tail -8 "$OUT/emu_btltrans.log"; step_failed $LINENO; }
    covq "^emu_btltrans: [0-9]* cases, 0 mismatches, 0 ranges not full" "$OUT/emu_btltrans.log" ||
        { echo "FAIL emu_btltrans: coverage"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/emu_btltrans.log"
    if env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_btltrans.py orig/android/lib/arm64-v8a/libjniproxy.so \
        orig/android/assets/main.obb "$OUT/btltrans_cases" 300 1 --canary >"$OUT/emu_btltrans_canary.log" 2>&1; then
        echo "ok   emu_btltrans canary caught"
    else
        echo "FAIL emu_btltrans canary not caught"; tail -3 "$OUT/emu_btltrans_canary.log"; step_failed $LINENO
    fi
    }
    suite_mapload() {
    # Milestone 109: FieldClass::LoadMap whole, InitEventData, Initialize, the Release* functions and the script buttons
    # (tools/parity/emu_mapload.py); every instruction of the ranges must run. Canary: a kept load takes the map's ratio.
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/mapload_cases.cpp \
        src/game/field_mapload.cpp src/game/field_button.cpp -o "$OUT/mapload_cases" || step_failed $LINENO
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_mapload.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/mapload_cases" $(n 6000) \
        >"$OUT/emu_mapload.log" 2>&1 || { echo "FAIL emu_mapload"; tail -8 "$OUT/emu_mapload.log"; step_failed $LINENO; }
    covq "^emu_mapload: [0-9]* cases, 0 mismatches, 0 ranges not full" "$OUT/emu_mapload.log" ||
        { echo "FAIL emu_mapload: coverage"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/emu_mapload.log"
    if env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_mapload.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/mapload_cases" "$(cn 300)" 109 --canary >"$OUT/emu_mapload_canary.log" 2>&1; then
        echo "ok   emu_mapload canary caught"
    else
        echo "FAIL emu_mapload canary not caught"; tail -3 "$OUT/emu_mapload_canary.log"; step_failed $LINENO
    fi
    }
    suite_page() {
    # Milestone 109: MenuClass's Config, Quick Save, Help, memory edit, item detail and world map pages, the member texts
    # (tools/parity/emu_page.py); every instruction of the ranges must run. Canary: the help's pages, a picked place.
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/page_cases.cpp \
        src/game/menu_page.cpp src/game/menu_worldmap.cpp \
        src/game/menu_class.cpp src/game/menu_shop.cpp src/game/menu_equip.cpp src/game/menu_setup.cpp src/game/menu_job.cpp \
        src/game/battle_core.cpp src/game/battle_formula.cpp src/game/member_ability.cpp src/game/ability_slots.cpp \
        src/game/field_party.cpp -o "$OUT/page_cases" || step_failed $LINENO
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_page.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/page_cases" $(n 5000) \
        >"$OUT/emu_page.log" 2>&1 || { echo "FAIL emu_page"; tail -8 "$OUT/emu_page.log"; step_failed $LINENO; }
    covq "^emu_page: [0-9]* cases, 0 mismatches, 0 ranges not full" "$OUT/emu_page.log" ||
        { echo "FAIL emu_page: coverage"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/emu_page.log"
    if env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_page.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/page_cases" "$(cn 300)" 109 --canary >"$OUT/emu_page_canary.log" 2>&1; then
        echo "ok   emu_page canary caught"
    else
        echo "FAIL emu_page canary not caught"; tail -3 "$OUT/emu_page_canary.log"; step_failed $LINENO
    fi
    }
    suite_save() {
    # Milestone 108: save.bin (the slot and suspend images, the member records, the summaries, the system block) and the save
    # scene's states and dialogs (tools/parity/emu_save.py); every instruction of the ranges must run. Canary: job points
    # read little endian, the list wraps one row early.
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/save_cases.cpp src/game/save_bin.cpp \
        src/game/save_flow.cpp src/game/member_ability.cpp src/game/field_var.cpp src/game/scenario_data.cpp \
        -o "$OUT/save_cases" || step_failed $LINENO
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_save.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/save_cases" $(n 6000) \
        >"$OUT/emu_save.log" 2>&1 || { echo "FAIL emu_save"; tail -8 "$OUT/emu_save.log"; step_failed $LINENO; }
    covq "^emu_save: [0-9]* cases, 0 mismatches, 0 ranges not full" "$OUT/emu_save.log" ||
        { echo "FAIL emu_save: coverage"; step_failed $LINENO; }
    covq "scene calls seen: 30 of 30 kinds" "$OUT/emu_save.log" || { echo "FAIL emu_save: scene calls"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/emu_save.log"
    if env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_save.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/save_cases" 100 108 --canary \
        >"$OUT/emu_save_canary.log" 2>&1; then
        echo "ok   emu_save canary caught"
    else
        echo "FAIL emu_save canary not caught"; tail -3 "$OUT/emu_save_canary.log"; step_failed $LINENO
    fi
    }
    suite_mapdraw() {
    # Milestone 106: how FieldClass draws a map (DrawMainProcess, DrawMapField, Set2DMode / Set3DMode, DrawMapChips and
    # the chip animation, DrawMapName) and the mini map (CreateMiniMapImage .. DrawMiniMapOfPoint)
    # (tools/parity/emu_mapdraw.py): every draw call with its arguments, every FieldClass word written; every instruction
    # of the ranges must run. Canary: the mini map's window one cell off.
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/mapdraw_cases.cpp \
        src/game/field_minimap.cpp src/game/field_mapdraw.cpp src/game/field_fx.cpp src/game/mtx_efc.cpp src/game/mtx_anm.cpp \
        src/game/field_chartick.cpp src/game/field_charact.cpp src/game/battle_core.cpp src/game/battle_formula.cpp \
        src/game/member_ability.cpp src/game/field_chara.cpp src/game/field_trigger.cpp src/game/field_player.cpp \
        src/game/field_eventvm.cpp src/game/field_charanim.cpp src/game/field_charscript.cpp src/game/field_charinit.cpp \
        -o "$OUT/mapdraw_cases" || step_failed $LINENO
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_mapdraw.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/mapdraw_cases" $(n 5000) \
        >"$OUT/emu_mapdraw.log" 2>&1 || { echo "FAIL emu_mapdraw"; tail -8 "$OUT/emu_mapdraw.log"; step_failed $LINENO; }
    [[ $FAST -eq 1 ]] || grep -qE "^emu_mapdraw: [0-9]+ cases .*, 0 mismatches, 0 ranges not full$" "$OUT/emu_mapdraw.log" ||
        { echo "FAIL emu_mapdraw: coverage"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/emu_mapdraw.log"
    if env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_mapdraw.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/mapdraw_cases" "$(cn 300)" 106 --canary >"$OUT/emu_mapdraw_canary.log" 2>&1; then
        echo "ok   emu_mapdraw canary caught"
    else
        echo "FAIL emu_mapdraw canary not caught"; tail -3 "$OUT/emu_mapdraw_canary.log"; step_failed $LINENO
    fi
    }
    suite_events() {
    # 6c-events (Milestone 117, CLAUDE.md (11)). A sample of tools/parity/event_sweep.py (the whole of it, every event of every map of all
    # scenarios, runs outside: build/evsweep): the items that found a bug (event_replays.txt) and every 60th event (FAST: every 600th);
    # every tick's state, records and calls equal the original's. The canary (a rest that heals nobody) must differ in the records.
    local ev=60; [[ $FAST -eq 1 ]] && ev=600
    local py=(env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/event_sweep.py)
    rm -rf "$OUT/events" "$OUT/events_canary"
    "${py[@]}" trace --ffd "${BUILD:-build/debug}/ffd" --out "$OUT/events" --jobs 8 --chunk 8 --sample "$ev" \
        --replays tools/parity/event_replays.txt >"$OUT/events.log" 2>&1 ||
        { echo "FAIL event_sweep"; awk '$3 > 0' "$OUT/events/report.txt" | cut -c1-300 | head -5; tail -3 "$OUT/events.log"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/events.log"
    if FFD_RECOVER_CANARY=1 "${py[@]}" trace --ffd "${BUILD:-build/debug}/ffd" --out "$OUT/events_canary" --key 12:1699:24:3000 >"$OUT/events_canary.log" 2>&1; then
        echo "FAIL event_sweep: the canary was not rejected"; step_failed $LINENO
    else
        grep -q "RECORDS.*members" "$OUT/events_canary/report.txt" && echo "ok   event_sweep canary (a rest that does not heal) caught" ||
            { echo "FAIL event_sweep: no record difference in the canary"; step_failed $LINENO; }
    fi
    }
    suite_scenarios() {
    # 6c-scenarios (Milestone 117, CLAUDE.md (12)). One replay per scenario (scenario_replays.txt; 13 ships no maps): the opening, a key
    # event, a boss fought to its end, the save, the title's Load Game -- the field ticks and the battle's steps equal the original's.
    local py=(env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/event_sweep.py)
    "${py[@]}" scenario --ffd "${BUILD:-build/debug}/ffd" --out "$OUT/scenarios" --jobs 8 >"$OUT/scenarios.log" 2>&1 ||
        { echo "FAIL scenario replays"; grep FAIL "$OUT/scenarios.log" | cut -c1-300; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/scenarios.log"
    }
    suite_finale() {
    # 6c-finale (Milestone 117, CLAUDE.md "M117 MUST check"). The end of the game as one run (finale.plan): Elgo, the party change, Nil, the
    # first party again, a formation swap with pad keys, Chaos Elgo, out on foot, the ending, the save, the epilogue, the staff roll, the
    # title; and a defeat in the last battle. The battles step by step with what they leave (records, party, gil, bag); the field's 61,000 ticks in
    # full runs and when FAST_FULL names the suite.
    local opt=(); [[ $FAST -eq 1 ]] && opt=(--no-field)
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/event_sweep.py finale --ffd "${BUILD:-build/debug}/ffd" \
        --out "$OUT/finale" --jobs 6 "${opt[@]}" >"$OUT/finale.log" 2>&1 || { echo "FAIL finale"; grep FAIL "$OUT/finale.log"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/finale.log"
    }
    suite_openings() {
    # Milestone 106: every scenario's opening (13 ships no maps) against the original's SceneMain, up to 3,550 ticks each
    # (the traces written by step 5-tick). Full runs only.
    [[ $FAST -eq 1 ]] && { echo "openings: full runs only"; return 0; }
    local c jobs=0
    for c in 1 2 3 4 5 6 7 8 9 10 11 12 14 15; do
        env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_fieldtick.py \
            orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/open$c.ft" >"$OUT/emu_open$c.log" 2>&1 &
        (( ++jobs % 4 )) || wait
    done
    wait
    for c in 1 2 3 4 5 6 7 8 9 10 11 12 14 15; do
        grep -qE "^emu_fieldtick: [1-9][0-9]{3} ticks, [0-9]+ map loads, 0 state mismatches, 0 count mismatches, 0 record mismatches$" "$OUT/emu_open$c.log" ||
            { echo "FAIL opening of scenario $c"; grep -m2 MISMATCH "$OUT/emu_open$c.log" | cut -c1-300; step_failed $LINENO; }
        echo "scenario $c: $(env -u LD_PRELOAD tail -1 "$OUT/emu_open$c.log")"
    done
    }
    suite_fieldfx() {
    # Milestone 103 (After B6 + the field scene presentation): the shake (InitShakeInfo / ScriptShake / MoveShake), the
    # fade / flash block (InitFadeInfo / SetFade / MoveFade / DrawFade, MoveScript FADE / FLASH / SHAKE and their waits,
    # GetColor), GetSceneEffectActive, the draw order (SortIndexOfChara / IndexSort / DrawMapAll), CallItemEvent and
    # the encounter transition (SetEncountEffect x 2 / MoveEncountEffect / DrawEncountEffect x 2, MATH_ABSF)
    # (tools/parity/emu_fieldfx.py): every shipped FADE / FLASH / SHAKE line (432) as directed cases; every
    # instruction of the ranges must run (proven-dead addresses in DEAD) and every gate path. Canary: the triangle
    # wave one pixel off / the layer split one higher / the transition one tick longer.
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/fieldfx_cases.cpp \
        src/game/field_fx.cpp src/game/mtx_efc.cpp src/game/mtx_anm.cpp src/game/field_chartick.cpp \
        src/game/field_charact.cpp src/game/battle_core.cpp src/game/battle_formula.cpp src/game/member_ability.cpp \
        src/game/field_chara.cpp src/game/field_trigger.cpp src/game/field_player.cpp src/game/field_eventvm.cpp \
        src/game/field_charanim.cpp src/game/field_charscript.cpp src/game/field_charinit.cpp -o "$OUT/fieldfx_cases" || step_failed $LINENO
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_fieldfx.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/fieldfx_cases" $(n 3000) \
        >"$OUT/emu_fieldfx.log" 2>&1 || { echo "FAIL emu_fieldfx"; tail -8 "$OUT/emu_fieldfx.log"; step_failed $LINENO; }
    [[ $FAST -eq 1 ]] || grep -qE "^emu_fieldfx: [0-9]+ cases \(432 shipped lines\), 0 mismatches, 0 ranges not full, 0 gates at 0$" "$OUT/emu_fieldfx.log" ||
        { echo "FAIL emu_fieldfx: shipped lines / coverage / gates"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/emu_fieldfx.log"
    if env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_fieldfx.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/fieldfx_cases" "$(cn 300)" 103 --canary >"$OUT/emu_fieldfx_canary.log" 2>&1; then
        echo "ok   emu_fieldfx canary caught"
    else
        echo "FAIL emu_fieldfx canary not caught"; tail -3 "$OUT/emu_fieldfx_canary.log"; step_failed $LINENO
    fi
    }
    suite_ref() {
    # Milestone 102 (After B6: the story-path verification): GetReferenceChara / Party / Event / Item / Battle / Etc /
    # MapPosition / Position / Map, the event info readers (GetCurrentEventInfoLine, GetPrev / RootEventInfoID /
    # Line), ToMoveCellX / Y, GetChipIDOfPosition, GetChipAttributeInfoOfPosition, GetFloorAttributeOfPosition,
    # CheckEventAppear(char*) and CheckEventAppearFlag / Variable / Item / Member / Timer, GameClass::GetMemory /
    # KeyRepeat / GetSaveSceneResultCode, MATH_MAX (tools/parity/emu_ref.py): ops on a generated world, return value
    # and the ordered outside-call log (sprintf text, the hooked verified callees); every shipped appear block (13420)
    # and every shipped IF / VARIABLE reference operand set (553) as directed cases; every instruction of the ranges
    # must run (2 proven-dead addresses listed in DEAD). Canary: GetReferenceChara type 2 index 3 reads +0x11c.
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/ref_cases.cpp \
        src/game/field_ref.cpp src/game/field_var.cpp src/game/field_eventvm.cpp src/game/field_chara.cpp \
        src/game/field_chartick.cpp src/game/field_trigger.cpp src/game/field_player.cpp src/game/field_charanim.cpp \
        src/game/field_charscript.cpp src/game/field_charinit.cpp src/game/field_charact.cpp -o "$OUT/ref_cases" || step_failed $LINENO
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_ref.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/ref_cases" $(n 3000) \
        >"$OUT/emu_ref.log" 2>&1 || { echo "FAIL emu_ref"; tail -8 "$OUT/emu_ref.log"; step_failed $LINENO; }
    [[ $FAST -eq 1 ]] || grep -qE "^emu_ref: [0-9]+ cases \(13420 shipped appear blocks, 553 shipped references\), 0 mismatches, [0-9]+ null ops, 0 ranges not full$" "$OUT/emu_ref.log" ||
        { echo "FAIL emu_ref: shipped data / coverage"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/emu_ref.log"
    if env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_ref.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/ref_cases" "$(cn 300)" 5 --canary >"$OUT/emu_ref_canary.log" 2>&1; then
        echo "ok   emu_ref canary caught"
    else
        echo "FAIL emu_ref canary not caught"; tail -3 "$OUT/emu_ref_canary.log"; step_failed $LINENO
    fi
    }
    suite_charact() {
    # Milestone 73: the chara command / action core (tools/parity/emu_charact.py): SetCharaAction, SetCharaCommand,
    # SetNextCharaCommand, IsValidCharaCommand, SetCharaState / Appear / Hide / InitCharaState*, MoveCharaAction and
    # its walk / jump / fly parts, GetAfterPosition*, GetLayerOfPosition, the CommandTo* table lookups; Milestone 74
    # adds ops 56..69: MoveCharaWait / Auto / Hide / Control, GetPassFlags*, SetMoveCharaControlParam,
    # PassFlagsToCharaCommand, KeyStateToMoveFlag, GetBuffToWord (both), GameClass::KeyState; Milestone 75 adds op 70:
    # MoveChara (the per-state dispatcher over all 64 charas, every tick run for real), ops 71..73: InitChara,
    # InitPlayer, InitEventDataOfChara (generator constraints: event bytes 0x28..0x2a < 41, 0x3c < 8, 0x36 < 8 -- the
    # anime type table / 0x797e0 rows they index unchecked). Milestone 76 adds ops 74..81: SetCharaPosition (both),
    # SetCharaLookDir (both), SetLookChara, InitCharaCommands, IsEventActorActionActive, and op 81 = the real
    # FieldClass::MoveScript on a generated chara line (LOOK_CHARA / CHARA_SPEED / CHARA_POSITION / CHARA_VISIBLE /
    # CHARA_OFFSET_X / Y / CHARA_HIT / CHARA_ACTION / CHARA_PARAM_CHANGE; generator constraint: CHARA_POSITION's chara
    # ID is loaded -- that handler reads through a NULL chara -- and dir words stay 0..7, the 0x797e0 index).
    # Milestone 78 adds ops 82..99 (tools/parity/charanim_m78.py): the chara anime / image helpers (CharaAnimeTypeTo*,
    # GetCharaAnimeType*, SetCharaAnime, SetCharaAnimeControl, UpdateCharaAnimeChanged, LoadCharaImage(int*, int,
    # int), the image info table, ReleaseCharaImage, ReloadEventDataOfChara) and op 81 lines QUIT_TITLE / GAME_CLEAR
    # (ReadScriptVariableParamsOfShort) / EVENT_ANIME_CHANGE (generator constraints: see charanim_m78.py).
    # Milestone 79 adds ops 100..120 (tools/parity/player_m79.py): MovePlayer, SetNextMode (both), GetModeName,
    # IsUpdateMode, GameClass::KeyTrigger, IsMenuChangeEnabled, IsSaveEnabled, IsSaveMenuEnabled,
    # IsDiseaseDamageEnabled, IsAttributeEffect, GetFloorAttributeOfChara, IsDamagedFloor, DamagedFloor,
    # IsDamagedPoison, DamagedPoison, IsMovePlayerActive, SetControlMember, InitControlMember (both),
    # IsControlMemberChanged.
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/charact_cases.cpp \
        src/game/field_player.cpp src/game/field_eventvm.cpp src/game/field_charanim.cpp src/game/field_charscript.cpp src/game/field_charinit.cpp src/game/field_chartick.cpp src/game/field_charact.cpp src/game/field_chara.cpp src/game/field_trigger.cpp -o "$OUT/charact_cases" || step_failed $LINENO
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_charact.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/charact_cases" $(n 2000) \
        >"$OUT/emu_charact.log" 2>&1 || { echo "FAIL emu_charact"; tail -8 "$OUT/emu_charact.log"; step_failed $LINENO; }
    # Full coverage except three provably dead ranges: SetNextCharaCommand 0x3b74fc (an invalid command is always in
    # the table: IsValidCharaCommand returns true for unknown ones), SetCharaAction 0x3b9f8c (actions 1..9 map to
    # anime types 1..5; the action is CommandToAction's word & 0xf <= 9), CommandToMoveDir 0x3ba5e0..0x3ba5ec (no
    # table word has move-dir kinds 0xa0..0xd0), MoveCharaAuto 0x3b7804..0x3b7808 (the pick's final sum is always
    # b3: GameClass::Rand(n) returns (GetRand() & 0x7fffffff) % n, and n >= 1 counts the set dir bits).
    # M78 open gaps (generator constraints, not dead): LoadCharaImage 0x3bc51c (a full image info table: the original
    # writes info -1 over its player pointers +0x9a6c..0x9a78) and ReloadEventDataOfChara 0x3bc690 (an unknown ID:
    # LoadCharaImage reads through NULL).
    # M79 dead tails (proofs): DamagedPoison 0x3d0288..0x3d029c and DamagedFloor 0x3d0408..0x3d041c clear condition
    # 0x80 after the HP step, but both loops only reach it for members whose entry test excludes 0x80 ((cond & 0xc1)
    # == 1, resp. (cond & 0x20c0) == 0 on the low half) and the condition word is not written in between.
    [[ $FAST -eq 1 ]] || [[ $(grep -c "coverage .*instructions$" "$OUT/emu_charact.log") -eq 66 ]] ||
        { echo "FAIL emu_charact: coverage"; grep "not run" "$OUT/emu_charact.log"; step_failed $LINENO; }
    for want in "131 / 132 instructions (not run: 0x3b74fc)" "459 / 460 instructions (not run: 0x3b9f8c)" \
                "435 / 439 instructions (not run: 0x3ba5e0 0x3ba5e4 0x3ba5e8 0x3ba5ec)" \
                "424 / 426 instructions (not run: 0x3b7804 0x3b7808)" \
                "153 / 154 instructions (not run: 0x3bc51c)" "165 / 166 instructions (not run: 0x3bc690)" \
                "159 / 165 instructions (not run: 0x3d0288 0x3d028c 0x3d0290 0x3d0294 0x3d0298 0x3d029c)" \
                "117 / 123 instructions (not run: 0x3d0408 0x3d040c 0x3d0410 0x3d0414 0x3d0418 0x3d041c)"; do
        covqF "$want" "$OUT/emu_charact.log" || { echo "FAIL emu_charact: missing '$want'"; step_failed $LINENO; }
    done
    for k in rand exec valid jump_after pad_dir common_event event_active auto_walk movechara_calls init_event \
             script_ops anime_change img_load img_recycle img_free look_changed floor_damage poison_damage player_select \
             player_active ctl_look null_member; do
        [[ $FAST -eq 1 ]] || [[ $(grep -oP "emu_charact: $k \K[0-9]+" "$OUT/emu_charact.log") -ge 100 ]] || { echo "FAIL emu_charact: $k under 100"; step_failed $LINENO; }
    done
    for k in passive_trig invalid move_end init_overflow script_missing actor_active anime_mode3 game_clear \
             save_request menu_request; do
        [[ $FAST -eq 1 ]] || [[ $(grep -oP "emu_charact: $k \K[0-9]+" "$OUT/emu_charact.log") -ge 10 ]] || { echo "FAIL emu_charact: $k under 10"; step_failed $LINENO; }
    done
    env -u LD_PRELOAD tail -1 "$OUT/emu_charact.log" | grep -q " 0 mismatches$" || { echo "FAIL emu_charact: mismatches"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/emu_charact.log"
    # The mutation canary: charact_cases --canary (MoveCharaActionOfWalk skips the loop-layer x wrap) must mismatch.
    if env -u LD_PRELOAD EMU_CANARY=1 PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_charact.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/charact_cases" "$(cn 300)" >"$OUT/emu_charact_canary.log" 2>&1; then
        echo "FAIL emu_charact: the canary port produced no mismatches"; step_failed $LINENO
    else
        env -u LD_PRELOAD tail -1 "$OUT/emu_charact_canary.log" | sed 's/^/canary: /'
    fi
    # The second canary (M74): --canary2 (SetNextCharaCommand ignores flag 0x2000, GetPassFlags skips the event
    # rectangle's bottom edge) must mismatch.
    if env -u LD_PRELOAD EMU_CANARY=2 PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_charact.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/charact_cases" "$(cn 300)" >"$OUT/emu_charact_canary2.log" 2>&1; then
        echo "FAIL emu_charact: the second canary port produced no mismatches"; step_failed $LINENO
    else
        env -u LD_PRELOAD tail -1 "$OUT/emu_charact_canary2.log" | sed 's/^/canary2: /'
    fi
    # The third canary (M78): --canary3 (LoadCharaImage's recycle path skips the reference count) must mismatch.
    if env -u LD_PRELOAD EMU_CANARY=3 PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_charact.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/charact_cases" "$(cn 300)" >"$OUT/emu_charact_canary3.log" 2>&1; then
        echo "FAIL emu_charact: the third canary port produced no mismatches"; step_failed $LINENO
    else
        env -u LD_PRELOAD tail -1 "$OUT/emu_charact_canary3.log" | sed 's/^/canary3: /'
    fi
    # The fourth canary (M79): --canary4 (DamagedFloor divides by field_constant +0x83, not +0x84) must mismatch.
    if env -u LD_PRELOAD EMU_CANARY=4 PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_charact.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/charact_cases" "$(cn 300)" >"$OUT/emu_charact_canary4.log" 2>&1; then
        echo "FAIL emu_charact: the fourth canary port produced no mismatches"; step_failed $LINENO
    else
        env -u LD_PRELOAD tail -1 "$OUT/emu_charact_canary4.log" | sed 's/^/canary4: /'
    fi
    }
    suite_var() {
    # Milestone 80: FieldClass's script flags / variables, references, conditions and resets (tools/parity/emu_var.py,
    # game/field_var.cpp): GetFlagSize / GetVariableSize, GetFlagValue / SetFlagValue / SetFlag / IsFlagEnabled,
    # IndexToBit / IndexToOffset, GetVariable / SetVariable, ScriptIf, GetReference (+ Index / Operator / FlagState /
    # Constant / Input / Random / Encount / Name), CheckCondition, SetRegistryNegative, SetReferenceFlag /
    # GetReferenceFlag, SetReferenceVariable / GetReferenceVariable, CalculateVariable, the flag / variable / operator
    # names, InitFlags / InitVariables (both), InitFlagAndVariableOf{Start,Select,Load,Continue,Reload},
    # KeyWaitParamTo*, GetInputKeys, GetBuffToLong, ReadScriptVariableParams{,OfShort,OfByte} and MoveScript VARIABLE /
    # FLAG / MEMBER_ANIME_CHANGE / IF / VARIABLE_SET_LIST / MENU_FLAGS_CONTROL. Full coverage except nine dead
    # instructions (each repeats the conditional branch right before it on unchanged flags).
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/var_cases.cpp \
        src/game/field_var.cpp -o "$OUT/var_cases" || step_failed $LINENO
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_var.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/var_cases" $(n 2000) \
        >"$OUT/emu_var.log" 2>&1 || { echo "FAIL emu_var"; tail -8 "$OUT/emu_var.log"; step_failed $LINENO; }
    [[ $FAST -eq 1 ]] || [[ $(grep -cE "coverage .*instructions( \+ [0-9] dead)?$" "$OUT/emu_var.log") -eq 54 ]] ||
        { echo "FAIL emu_var: coverage"; grep "not run" "$OUT/emu_var.log"; step_failed $LINENO; }
    [[ $(grep -oE "\+ [0-9] dead" "$OUT/emu_var.log" | awk '{s += $2} END {print s}') -eq 9 ]] ||
        { echo "FAIL emu_var: dead count"; step_failed $LINENO; }
    for k in jump no_jump log; do
        [[ $FAST -eq 1 ]] || [[ $(grep -oP "emu_var: $k \K[0-9]+" "$OUT/emu_var.log") -ge 500 ]] || { echo "FAIL emu_var: $k under 500"; step_failed $LINENO; }
    done
    for k in group_restore init_control set5 div0; do
        [[ $FAST -eq 1 ]] || [[ $(grep -oP "emu_var: $k \K[0-9]+" "$OUT/emu_var.log") -ge 3 ]] || { echo "FAIL emu_var: $k under 3"; step_failed $LINENO; }
    done
    env -u LD_PRELOAD tail -1 "$OUT/emu_var.log" | grep -q " 0 mismatches$" || { echo "FAIL emu_var: mismatches"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/emu_var.log"
    # The mutation canary: var_cases --canary (CalculateVariable's "-=" computes right - left) must mismatch.
    if env -u LD_PRELOAD EMU_CANARY=1 PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_var.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/var_cases" "$(cn 300)" >"$OUT/emu_var_canary.log" 2>&1; then
        echo "FAIL emu_var: the canary port produced no mismatches"; step_failed $LINENO
    else
        env -u LD_PRELOAD tail -1 "$OUT/emu_var_canary.log" | sed 's/^/canary: /'
    fi
    }
    suite_mode() {
    # Milestone 81: FieldClass's mode machine (tools/parity/emu_mode.py, game/field_mode.cpp): SceneMain, GetMode /
    # GetPrevMode / GetMainMode / GetSubMode (both), IsUpdateNextMainMode / IsUpdateMainMode / IsUpdateNextSceneChange,
    # UpdateMode, InitInit, InitMain / InitMenuPause / InitBattlePause / InitConnectPause / InitScenePause / InitEnd,
    # UpdateSoftkey, IsUpdateSoftkeyOfModeMain, ModeInit, ModeMain, ModeMenuPause, IsRootEventWait,
    # IsMenuChangeVisible, IsSaveMenuVisible and SyncScriptButton. FieldScene (a jump to SceneMain). Full coverage (16 ranges).
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/mode_cases.cpp \
        src/game/field_mode.cpp src/game/field_player.cpp src/game/field_eventvm.cpp src/game/field_charanim.cpp \
        src/game/field_charscript.cpp src/game/field_charinit.cpp src/game/field_chartick.cpp \
        src/game/field_charact.cpp src/game/field_chara.cpp src/game/field_trigger.cpp -o "$OUT/mode_cases" || step_failed $LINENO
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_mode.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/mode_cases" $(n 2000) \
        >"$OUT/emu_mode.log" 2>&1 || { echo "FAIL emu_mode"; tail -8 "$OUT/emu_mode.log"; step_failed $LINENO; }
    [[ $FAST -eq 1 ]] || [[ $(grep -cE "coverage .*instructions$" "$OUT/emu_mode.log") -eq 16 ]] ||
        { echo "FAIL emu_mode: coverage"; grep "not run" "$OUT/emu_mode.log"; step_failed $LINENO; }
    for k in to_main softkey softkey_on update_init update_menu update_battle menu_init menu_end load_map buttons_on; do
        [[ $FAST -eq 1 ]] || [[ $(grep -oP "emu_mode: $k \K[0-9]+" "$OUT/emu_mode.log") -ge 100 ]] || { echo "FAIL emu_mode: $k under 100"; step_failed $LINENO; }
    done
    for k in save_scene end_to_title resume overflow; do
        [[ $FAST -eq 1 ]] || [[ $(grep -oP "emu_mode: $k \K[0-9]+" "$OUT/emu_mode.log") -ge 10 ]] || { echo "FAIL emu_mode: $k under 10"; step_failed $LINENO; }
    done
    env -u LD_PRELOAD tail -1 "$OUT/emu_mode.log" | grep -q " 0 mismatches$" || { echo "FAIL emu_mode: mismatches"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/emu_mode.log"
    # The mutation canary: mode_cases --canary (ModeMenuPause's fades end at 6 ticks) must mismatch.
    if env -u LD_PRELOAD EMU_CANARY=1 PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_mode.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/mode_cases" "$(cn 300)" >"$OUT/emu_mode_canary.log" 2>&1; then
        echo "FAIL emu_mode: the canary port produced no mismatches"; step_failed $LINENO
    else
        env -u LD_PRELOAD tail -1 "$OUT/emu_mode_canary.log" | sed 's/^/canary: /'
    fi
    }
    suite_tick() {
    # Milestone 82: the field tick body and the battle hand-off (tools/parity/emu_tick.py, game/field_tick.cpp):
    # MoveMainProcess, ResetSystemMenuState, ResetSystemMenuButtonState, IsScriptButtonSelectPushEnable,
    # ModeBattlePause, SetMapChange, FieldSceneInit and GameClass::LoadStoryGameData. Full coverage (8 ranges; 39
    # proven dead instructions in MoveMainProcess: the stack canary call and the inlined MoveTrigger's shift).
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/tick_cases.cpp \
        src/game/field_tick.cpp src/game/field_load.cpp src/game/field_mode.cpp src/game/field_player.cpp src/game/field_eventvm.cpp \
        src/game/field_charanim.cpp src/game/field_charscript.cpp src/game/field_charinit.cpp \
        src/game/field_chartick.cpp src/game/field_charact.cpp src/game/field_chara.cpp src/game/field_trigger.cpp \
        -o "$OUT/tick_cases" || step_failed $LINENO
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_tick.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/tick_cases" $(n 2000) \
        >"$OUT/emu_tick.log" 2>&1 || { echo "FAIL emu_tick"; tail -8 "$OUT/emu_tick.log"; step_failed $LINENO; }
    [[ $FAST -eq 1 ]] || [[ $(grep -cE "coverage .*instructions( \+ [0-9]+ dead)?$" "$OUT/emu_tick.log") -eq 8 ]] ||
        { echo "FAIL emu_tick: coverage"; grep "not run" "$OUT/emu_tick.log"; step_failed $LINENO; }
    for k in touch pad_reset script_push save_btn fade menu_off ortho set3d map_name_end eff_play eff_unlink se \
        to_battle battle_end wipe story_ok story_fail wide_button; do
        [[ $FAST -eq 1 ]] || [[ $(grep -oP "emu_tick: $k \K[0-9]+" "$OUT/emu_tick.log") -ge 100 ]] || { echo "FAIL emu_tick: $k under 100"; step_failed $LINENO; }
    done
    for k in pad_active slide_keys suspend; do
        [[ $FAST -eq 1 ]] || [[ $(grep -oP "emu_tick: $k \K[0-9]+" "$OUT/emu_tick.log") -ge 20 ]] || { echo "FAIL emu_tick: $k under 20"; step_failed $LINENO; }
    done
    env -u LD_PRELOAD tail -1 "$OUT/emu_tick.log" | grep -q " 0 mismatches$" || { echo "FAIL emu_tick: mismatches"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/emu_tick.log"
    # The mutation canary: tick_cases --canary (the button fade step 0x1f) must mismatch.
    if env -u LD_PRELOAD EMU_CANARY=1 PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_tick.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/tick_cases" "$(cn 300)" >"$OUT/emu_tick_canary.log" 2>&1; then
        echo "FAIL emu_tick: the canary port produced no mismatches"; step_failed $LINENO
    else
        env -u LD_PRELOAD tail -1 "$OUT/emu_tick_canary.log" | sed 's/^/canary: /'
    fi
    }
    suite_menu() {
    # Milestone 83: MenuClass's entry / dispatch, the item page, the status / shop dispatch, the field use of items
    # and spells and the GameClass HP / MP helpers (tools/parity/emu_menu.py, game/menu_class.cpp). Full coverage (18
    # ranges; 1 proven dead instruction in ItemFunc: the sort page's cursor clamp).
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/menu_cases.cpp \
        src/game/menu_class.cpp src/game/menu_shop.cpp src/game/menu_equip.cpp src/game/menu_setup.cpp src/game/menu_job.cpp src/game/battle_core.cpp src/game/battle_formula.cpp \
        src/game/member_ability.cpp src/game/ability_slots.cpp src/game/field_party.cpp -o "$OUT/menu_cases" || step_failed $LINENO
    env -u LD_PRELOAD EMU_SHARDS=4 PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_menu.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/menu_cases" $(n 2000) \
        >"$OUT/emu_menu.log" 2>&1 || { echo "FAIL emu_menu"; tail -8 "$OUT/emu_menu.log"; step_failed $LINENO; }
    # Milestone 84: + the shop (tools/parity/menu_m84.py: 19 more ranges, their own 2000 cases).
    # Milestone 85: + the Equip / Magic pages (tools/parity/menu_m85.py: 17 more ranges, their own 2000 cases; 30 proven
    # dead instructions: MakeSort's key for passes outside 0..2, MagicFunc's repeated IsListSelect failing).
    # Milestone 86: + the page setup / member strip (tools/parity/menu_m86.py: 7 more ranges, their own 2000 cases; 2
    # proven dead instructions: MoveSlide's __stack_chk_fail, InitMenuMode's page 3 cursor clamp).
    # Milestone 87: + the top menu / Job / Ability pages (tools/parity/menu_m87.py: 13 more ranges, their own 2000 cases;
    # 2 proven dead instructions: MenuSelectFunc's member store at the confirm, w23 always equal to +0x38 there).
    [[ $FAST -eq 1 ]] || [[ $(grep -cE "coverage .*instructions( \+ [0-9]+ dead)?$" "$OUT/emu_menu.log") -eq 74 ]] ||
        { echo "FAIL emu_menu: coverage"; grep "not run" "$OUT/emu_menu.log"; step_failed $LINENO; }
    for k in buy_ok msg_known msg_gil bought learned sell_pick relist sold_out better same worse armour_worse \
        armour_better two_hand worn qty sell_qty sell_close; do
        [[ $FAST -eq 1 ]] || [[ $(grep -oP "emu_menu: $k \K[0-9]+" "$OUT/emu_menu.log") -ge 100 ]] || { echo "FAIL emu_menu: $k under 100"; step_failed $LINENO; }
    done
    for k in msg_full gil_cap to_sell to_buy; do
        [[ $FAST -eq 1 ]] || [[ $(grep -oP "emu_menu: $k \K[0-9]+" "$OUT/emu_menu.log") -ge 10 ]] || { echo "FAIL emu_menu: $k under 10"; step_failed $LINENO; }
    done
    for k in heal heal_all_div spread revive cure toggle full mp_cost models item_used item_up sort discard memory \
        use_page menu_close page_change; do
        [[ $FAST -eq 1 ]] || [[ $(grep -oP "emu_menu: $k \K[0-9]+" "$OUT/emu_menu.log") -ge 100 ]] || { echo "FAIL emu_menu: $k under 100"; step_failed $LINENO; }
    done
    for k in swap shop status; do
        [[ $FAST -eq 1 ]] || [[ $(grep -oP "emu_menu: $k \K[0-9]+" "$OUT/emu_menu.log") -ge 10 ]] || { echo "FAIL emu_menu: $k under 10"; step_failed $LINENO; }
    done
    for k in eq_pick_part eq_row2 eq_row1 eq_back eq_part_move eq_member eq_confirm eq_equip_fail eq_list_back \
        eq_preview eq_list2 eq_keep_cursor mg_open_list mg_cmd_move mg_member0 mg_list_back mg_member1 mg_cast \
        mg_cast_ok mg_cast_fail mg_tap_cast mg_mp_left mg_target_back sel_change sel_back del_ask del_now isel_no cnt_odd \
        sort_key0 sort_qs takeoff_full; do
        [[ $FAST -eq 1 ]] || [[ $(grep -oP "emu_menu: $k \K[0-9]+" "$OUT/emu_menu.log") -ge 100 ]] || { echo "FAIL emu_menu: $k under 100"; step_failed $LINENO; }
    done
    for k in eq_locked eq_takeoff eq_takeoff_full eq_strong eq_strong_none eq_unequip eq_unequip_fail eq_equip \
        eq_full_dialog eq_cursor eq_list_part eq_back11 eq_back10 mg_list_ok mg_list_ng mg_list_move mg_target mg_toggle \
        mg_all_tap mg_tap_pick mg_target_move mg_target_tap mg_mp_out isel_save after_other takeoff_part; do
        [[ $FAST -eq 1 ]] || [[ $(grep -oP "emu_menu: $k \K[0-9]+" "$OUT/emu_menu.log") -ge 5 ]] || { echo "FAIL emu_menu: $k under 5"; step_failed $LINENO; }
    done
    [[ $FAST -eq 1 ]] || [[ $(grep -oP "emu_menu: mg_field_spell \K[0-9]+" "$OUT/emu_menu.log") -ge 1 ]] || { echo "FAIL emu_menu: mg_field_spell"; step_failed $LINENO; }
    for k in cmd_job_pair cmd_job_one cmd_set_pair cmd_set_one cmd_learn_pair cmd_spell cmd_flag cmd_add cmd_job_mask \
        imm_itemctrl imm_formation imm_shop_top imm_job imm_release imm_set_ability imm_item_row imm_magic_list \
        imm_equip_atc imm_equip_strong imm_status imm_close imm_help_back imm_help_next imm_shop_list imm_shop_sell \
        imm_name imm_worldmap str_full str_off0 str_sort0 str_equip0 str_sort4 str_dual str_one_weapon str_pick \
        str_revert str_armour str_done esa_full esa_strong ms_start ms_horizontal ms_in ms_stop ms_step tap_scan \
        tap_rect tap_hit tap_none ccm_start; do
        [[ $FAST -eq 1 ]] || [[ $(grep -oP "emu_menu: $k \K[0-9]+" "$OUT/emu_menu.log") -ge 100 ]] || { echo "FAIL emu_menu: $k under 100"; step_failed $LINENO; }
    done
    for k in cmd_learn_one imm_change_job imm_item_odd imm_help_cfg str_pick_equip str_revert_equip0 \
        str_revert_equip1 str_two ms_vertical ms_wrap ms_release ms_cancel ms_out ccm_left ccm_right ccm_right_test; do
        [[ $FAST -eq 1 ]] || [[ $(grep -oP "emu_menu: $k \K[0-9]+" "$OUT/emu_menu.log") -ge 5 ]] || { echo "FAIL emu_menu: $k under 5"; step_failed $LINENO; }
    done
    for k in top_page_member top_open top_cmd_ng top_toggle0 top_item_cur top_item1_cur top_item_d8 top_marks \
        top_widget_pick top_toggle1 jb_cmd_ok jb_cmd_tap jb_member_list jb_all_master jb_list_back jb_preview \
        jb_preview_other jb_right jb_ng jb_member_ng ab_sort0 ab_sort1 ab_free ab_slide ab_set_upper ab_back_strong \
        ab_open_list ab_job_slot ab_cursor cjl_add cjl_swap cjl_own cjl_none csal_tail csal_vec cj_bag cj_key jam_no \
        jam_end lvmax back_slot0 back_slot5 sma_clear sma_one sma_wide sma_head sma_vec; do
        [[ $FAST -eq 1 ]] || [[ $(grep -oP "emu_menu: $k \K[0-9]+" "$OUT/emu_menu.log") -ge 100 ]] || { echo "FAIL emu_menu: $k under 100"; step_failed $LINENO; }
    done
    for k in top_save_q top_close top_cmd_move top_cmd_tap top_back_top top_back_page top_prev top_next jb_release \
        jb_cmd_lr jb_all_master_slide jb_anime0 jb_master_ask jb_left jb_up_down jb_row_low jb_move jb_change_full \
        jb_change_ok jb_detail jb_preview_back jb_master_yes jb_master_no ab_reenter ab_locked ab_member \
        ab_member_strong ab_release ab_set ab_busy ab_ng ab_key_select ab_scroll ab_back_full ab_back_ok ab_back_free \
        ab_prev ab_next ab_slide4 ab_icon ab_swipe ab_skip cj_unbag; do
        [[ $FAST -eq 1 ]] || [[ $(grep -oP "emu_menu: $k \K[0-9]+" "$OUT/emu_menu.log") -ge 5 ]] || { echo "FAIL emu_menu: $k under 5"; step_failed $LINENO; }
    done
    for k in top_tap_member jb_row_mid jb_row_low2 jb_down_mid jb_tap ab_slot_tap ab_list_page1; do
        [[ $FAST -eq 1 ]] || [[ $(grep -oP "emu_menu: $k \K[0-9]+" "$OUT/emu_menu.log") -ge 1 ]] || { echo "FAIL emu_menu: $k"; step_failed $LINENO; }
    done
    env -u LD_PRELOAD tail -1 "$OUT/emu_menu.log" | grep -q " 0 mismatches$" || { echo "FAIL emu_menu: mismatches"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/emu_menu.log"
    # The mutation canary: menu_cases --canary (UseMagic's spread divides by 99) must mismatch.
    if env -u LD_PRELOAD EMU_CANARY=1 PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_menu.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/menu_cases" "$(cn 300)" >"$OUT/emu_menu_canary.log" 2>&1; then
        echo "FAIL emu_menu: the canary port produced no mismatches"; step_failed $LINENO
    else
        env -u LD_PRELOAD tail -1 "$OUT/emu_menu_canary.log" | sed 's/^/canary: /'
    fi
    # The shop canary: menu_cases --canary84 (ShopFuncItemSealItem's unit price is price / 3) must mismatch.
    if env -u LD_PRELOAD EMU_CANARY=84 EMU_ONLY84=1 PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_menu.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/menu_cases" "$(cn 300)" >"$OUT/emu_menu_canary84.log" 2>&1; then
        echo "FAIL emu_menu: the shop canary port produced no mismatches"; step_failed $LINENO
    else
        env -u LD_PRELOAD tail -1 "$OUT/emu_menu_canary84.log" | sed 's/^/canary84: /'
    fi
    # The equip canary: menu_cases --canary85 (MakeSort's ascending flag flipped) must mismatch.
    if env -u LD_PRELOAD EMU_CANARY=85 EMU_ONLY85=1 PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_menu.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/menu_cases" "$(cn 300)" >"$OUT/emu_menu_canary85.log" 2>&1; then
        echo "FAIL emu_menu: the equip canary port produced no mismatches"; step_failed $LINENO
    else
        env -u LD_PRELOAD tail -1 "$OUT/emu_menu_canary85.log" | sed 's/^/canary85: /'
    fi
    # The setup canary: menu_cases --canary86 (MoveSlide's slide-in step one off) must mismatch.
    if env -u LD_PRELOAD EMU_CANARY=86 EMU_ONLY86=1 PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_menu.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/menu_cases" "$(cn 300)" >"$OUT/emu_menu_canary86.log" 2>&1; then
        echo "FAIL emu_menu: the setup canary port produced no mismatches"; step_failed $LINENO
    else
        env -u LD_PRELOAD tail -1 "$OUT/emu_menu_canary86.log" | sed 's/^/canary86: /'
    fi
    # The job canary: menu_cases --canary87 (JobFunc's cursor-right step wraps one short) must mismatch.
    if env -u LD_PRELOAD EMU_CANARY=87 EMU_ONLY87=1 PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_menu.py \
        orig/android/lib/arm64-v8a/libjniproxy.so "$OUT/menu_cases" "$(cn 300)" >"$OUT/emu_menu_canary87.log" 2>&1; then
        echo "FAIL emu_menu: the job canary port produced no mismatches"; step_failed $LINENO
    else
        env -u LD_PRELOAD tail -1 "$OUT/emu_menu_canary87.log" | sed 's/^/canary87: /'
    fi
    }
    suite_spar() {
    # Milestone 67: the opening's sparring hits (tools/parity/emu_spar.py): each logged "A -> B: n" against the
    # original CalcPhysicAttackDmg @ 0x39eb9c run on that call's dumped BattleClass / roster images with
    # GameClass::Rand pinned to 0 and n - 1 ("???" -> Rex 7..9, Rex -> "???" 12..17, the counter 6..8).
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_spar.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/opening_phys.bin" "$OUT/opening.log" \
        >"$OUT/emu_spar.log" 2>&1 || { echo "FAIL emu_spar"; tail -8 "$OUT/emu_spar.log"; step_failed $LINENO; }
    [[ $FAST -eq 1 ]] || [[ $(grep -c "\] ok$" "$OUT/emu_spar.log") -ge 5 ]] || { echo "FAIL emu_spar: fewer than 5 checked hits"; step_failed $LINENO; }
    grep -q "damage 7\.\.9$" "$OUT/emu_spar.log" && grep -q "damage 12\.\.17$" "$OUT/emu_spar.log" ||
        { echo "FAIL emu_spar: the plain ranges"; step_failed $LINENO; }
    env -u LD_PRELOAD tail -1 "$OUT/emu_spar.log"
    # The mutation canary: the first hit moved past its maximum must fail.
    if env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_spar.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/opening_phys.bin" "$OUT/opening.log" \
        --canary >"$OUT/emu_spar_canary.log" 2>&1; then
        echo "FAIL emu_spar: the canary passed"; step_failed $LINENO
    else
        env -u LD_PRELOAD tail -1 "$OUT/emu_spar_canary.log" | sed 's/^/canary: /'
    fi
    }
    suite_party() {
    # Milestone 59: the party table (tools/parity/emu_party.py): GameClass Get/SetPartyMemberID,
    # Get/SetUsePartyNumber, GetPartyMemberData, GetControlMemberPos, GetMemberNo; FieldClass
    # Init/Add/SetEntryPartyMember, SwapPartyMember, RemovePartyMember, SetPartyMember (both),
    # GetPartyMemberFormation, IsMemberExist, GetMemberPosition, GetPartyEmptyPosition, PartyMemberAway,
    # IsMemberCondition, SetMemberCondition. SwapPartyMember 0x3bd1f4..0x3bd208 are dead (slot a was
    # just emptied by SetPartyMember(a, -1, 0), so GetPartyMemberID(a) is -1): 65 / 71.
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/party_cases.cpp \
        src/game/field_party.cpp -o "$OUT/party_cases" || step_failed $LINENO
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_party.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/party_cases" $(n 3000) \
        >"$OUT/emu_party.log" 2>&1 || { echo "FAIL emu_party"; tail -8 "$OUT/emu_party.log"; step_failed $LINENO; }
    for want in "GetPartyMemberID        9 / 9" "SetPartyMemberID        9 / 9" "GetUsePartyNumber       4 / 4" \
                "SetUsePartyNumber       4 / 4" "GetPartyMemberData      19 / 19" "GetControlMemberPos     63 / 63" \
                "GetMemberNo             63 / 63" "InitEntryPartyMember    16 / 16" "AddEntryPartyMember     30 / 30" \
                "SetEntryPartyMember     38 / 38" "SwapPartyMember         65 / 71" "RemovePartyMember       3 / 3" \
                "SetPartyMember2         28 / 28" "SetPartyMember3         53 / 53" "GetPartyMemberFormation 21 / 21" \
                "IsMemberExist           7 / 7" "GetMemberPosition       72 / 72" "GetPartyEmptyPosition   66 / 66" \
                "PartyMemberAway         185 / 185" "IsMemberCondition       4 / 4" "SetMemberCondition      22 / 22"; do
        covq "coverage $want" "$OUT/emu_party.log" || { echo "FAIL emu_party: coverage $want"; step_failed $LINENO; }
    done
    env -u LD_PRELOAD tail -1 "$OUT/emu_party.log"
    # The mutation canary: the broken port (party_cases --canary) must mismatch.
    if env -u LD_PRELOAD EMU_CANARY=1 PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_party.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/party_cases" "$(cn 500)" \
        >"$OUT/emu_party_canary.log" 2>&1; then
        echo "FAIL emu_party: the canary port produced no mismatches"; step_failed $LINENO
    else
        env -u LD_PRELOAD tail -1 "$OUT/emu_party_canary.log" | sed 's/^/canary: /'
    fi
    }
    suite_bsc() {
    # Milestone 60: the battle-script VM's helpers (tools/parity/emu_bsc.py): StartBattleScript,
    # IsBattleScriptEnable, InitBattleScript, InitActionActWork, CheckBattleScriptState, SearchCharacter,
    # EndBattleScript, GetBscCharacter, the BSC_* flag / value / status / param / item / other accessors,
    # BSC_SearchCharacter / TargetSave / TargetLoad / SetCharacter / Set- / ClearAttackStatus,
    # GameClass::GetMoney / SetMoney -- on the real bsc.dat, 100% instruction coverage.
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/bsc_cases.cpp \
        src/game/battle_script.cpp src/game/battle_core.cpp src/game/battle_formula.cpp src/game/member_ability.cpp \
        -o "$OUT/bsc_cases" || step_failed $LINENO
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_bsc.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/bsc_cases" $(n 3000) \
        >"$OUT/emu_bsc.log" 2>&1 || { echo "FAIL emu_bsc"; tail -8 "$OUT/emu_bsc.log"; step_failed $LINENO; }
    for want in "StartBattleScript      101 / 101" "IsBattleScriptEnable   34 / 34" "InitBattleScript       40 / 40" \
                "InitActionActWork      10 / 10" "CheckBattleScriptState 5 / 5" "SearchCharacter        26 / 26" \
                "EndBattleScript        7 / 7" "GetBscCharacter        13 / 13" "BSC_GetFlag            116 / 116" \
                "BSC_SetFlag            131 / 131" "BSC_GetValue           105 / 105" "BSC_SetValue           99 / 99" \
                "BSC_GetStatus          40 / 40" "BSC_SetStatus          38 / 38" "BSC_SearchCharacter    102 / 102" \
                "BSC_TargetSave         29 / 29" "BSC_TargetLoad         85 / 85" "BSC_SetCharacter       19 / 19" \
                "BSC_SetAttackStatus    66 / 66" "BSC_ClearAttackStatus  9 / 9" "BSC_SetParamValue      149 / 149" \
                "BSC_SetItemParam       32 / 32" "BSC_SetOtherValue      33 / 33" "BSC_GetItemParam       45 / 45" \
                "BSC_GetOtherValue      117 / 117" "BSC_GetParamValue      144 / 144" "GetMoney               8 / 8" \
                "SetMoney               20 / 20"; do
        covq "coverage $want" "$OUT/emu_bsc.log" || { echo "FAIL emu_bsc: coverage $want"; step_failed $LINENO; }
    done
    env -u LD_PRELOAD tail -1 "$OUT/emu_bsc.log"
    # The mutation canary: the broken port (bsc_cases --canary) must mismatch.
    if env -u LD_PRELOAD EMU_CANARY=1 PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_bsc.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/bsc_cases" "$(cn 500)" \
        >"$OUT/emu_bsc_canary.log" 2>&1; then
        echo "FAIL emu_bsc: the canary port produced no mismatches"; step_failed $LINENO
    else
        env -u LD_PRELOAD tail -1 "$OUT/emu_bsc_canary.log" | sed 's/^/canary: /'
    fi
    }
    suite_bscexec() {
    # Milestone 61: BattleScriptExec part 1 (tools/parity/emu_bscexec.py): the frame loop and 30 opcode
    # handlers on synthetic scripts, BSC_SetTarget, BSC_SetAction, GameClass::IsAbilityLearn / IsMagicLearn
    # (int, int) -- 100% coverage of the instructions those handlers reach.
    env -u LD_PRELOAD $CASE_CXX -std=c++17 -O1 -Wall -Wextra -Werror -Isrc tools/parity/bscexec_cases.cpp \
        src/game/battle_script.cpp src/game/battle_core.cpp src/game/battle_formula.cpp src/game/member_ability.cpp \
        -o "$OUT/bscexec_cases" || step_failed $LINENO
    env -u LD_PRELOAD PYTHONPATH="$PYLIB:tools/parity" bash tools/parity/emu_fast.sh tools/parity/emu_bscexec.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/bscexec_cases" $(n 3000) \
        >"$OUT/emu_bscexec.log" 2>&1 || { echo "FAIL emu_bscexec"; tail -8 "$OUT/emu_bscexec.log"; step_failed $LINENO; }
    # Milestone 62 adds part 2 (the other 40 handlers + ResetChrAction / MoveActionPos: 1404 instructions),
    # BSC_SetEventStartParam (both forms) and BSC_SetEffect.
    for want in "BSC_SetTarget      151 / 151" "BSC_SetAction      205 / 205" "BattleScriptExec   1234 / 1234" \
                "IsAbilityLearn     34 / 34" "IsMagicLearn       5 / 5" "BattleScriptExec2  1404 / 1404" \
                "SetEventStartParam 131 / 131" "BSC_SetEffect      49 / 49" "StartBottomMsg     77 / 77"; do
        covq "coverage $want" "$OUT/emu_bscexec.log" || { echo "FAIL emu_bscexec: coverage $want"; step_failed $LINENO; }
    done
    # Milestone 64: the real-script replay (op 9): every bsc.dat entry (2080) runs with 0 mismatches.
    grep -q "BattleScriptReal    2080 cases, 0 mismatches" "$OUT/emu_bscexec.log" || {
        echo "FAIL emu_bscexec: the real-script replay"; step_failed $LINENO; }
    env -u LD_PRELOAD grep "real-script" "$OUT/emu_bscexec.log" | cut -c1-160
    env -u LD_PRELOAD tail -1 "$OUT/emu_bscexec.log"
    if env -u LD_PRELOAD EMU_CANARY=1 PYTHONPATH="$PYLIB:tools/parity" python3 tools/parity/emu_bscexec.py \
        orig/android/lib/arm64-v8a/libjniproxy.so orig/android/assets/main.obb "$OUT/bscexec_cases" "$(cn 500)" \
        >"$OUT/emu_bscexec_canary.log" 2>&1; then
        echo "FAIL emu_bscexec: the canary port produced no mismatches"; step_failed $LINENO
    else
        env -u LD_PRELOAD tail -1 "$OUT/emu_bscexec_canary.log" | sed 's/^/canary: /'
    fi
    }
    if [[ $REPLAYS_ONLY -eq 1 ]]; then echo "skip parity suites (--replays-only)"; else
    SUITES=(suite_finale suite_events suite_scenarios suite_sweep suite_lib suite_leaf suite_run suite_title suite_btlwin suite_flow
        suite_view suite_btltrans suite_mapload suite_page suite_save suite_sound suite_scene suite_palette suite_mapdraw
        suite_openings suite_script suite_load suite_fieldtick suite_fieldefc suite_fieldfx suite_ref suite_scroll suite_mapchg
        suite_ticks suite_fusion suite_efc suite_fdraw suite_anm suite_menu suite_btlact suite_fieldsent suite_fieldmsg
        suite_charact suite_bscexec suite_battle suite_speed suite_member suite_status suite_btlcmd suite_growth suite_scen
        suite_abil suite_start suite_btlinit suite_btlend suite_btldraw suite_btlmodel suite_text suite_texts suite_font suite_trigger
        suite_event suite_chara suite_var suite_mode suite_tick suite_spar suite_party suite_bsc)
    fi
else
    echo "FAIL emu_battle: unicorn / pyelftools not installable"; step_failed $LINENO
fi
if [[ -n $ONLY ]]; then
    want=() todo=(${ONLY//,/ })
    while ((${#todo[@]})); do
        fn=${todo[0]}; todo=("${todo[@]:1}")
        [[ " ${want[*]} " == *" $fn "* ]] && continue
        declare -F "$fn" >/dev/null || { echo "--only: no block or suite $fn"; exit 2; }
        want+=("$fn")
        for b in ${NEEDS[$fn]:-}; do todo+=("t_$b"); done
    done
    run_pool "${want[@]}"
    [[ $fail -eq 0 ]] && echo "ONLY ${want[*]}: passed (not a whole test run)" && exit 0
    echo "TESTS FAILED -- the failing steps:"; sed 's/^/  /' "$OUT/failed_steps"; exit 1
fi
run_pool "${BLOCKS[@]}" "${SUITES[@]}"

# 2026-12-16 (user: "all menu icons and status use i-mode"): every system picture (menu icons, status marks, digits, MISS / STUN) any run
# drew -- tools/imode_art/sys_cells.txt names its state; imode / ours pictures drawn from i-mode only (game/imode_sys.h). Canary runs left out.
syscells_check() {  # syscells_check <out>: the pictures of every log of this run, checked; at least one of each kind the table must show
    # (Milestone 222: block lang_battle_fr's French run draws French's own HP+ -- that one picture in that one log; anywhere else it fails)
    { find "$OUT" -maxdepth 1 -name '*.log' ! -name '*canary*' ! -name lang_battle_2.log -print0 | xargs -0 grep -h '^syscell: '
      grep -h '^syscell: ' "$OUT/lang_battle_2.log" 2>/dev/null | grep -vxF 'syscell: sysimg0 144 64 15 15 android'; } | sort -u >"$1" || true
    env -u LD_PRELOAD python3 tools/imode_art/sys_table.py --check "$1" >"$1.check" 2>&1 || { echo "FAIL syscells"; grep FAIL "$1.check" | head; step_failed syscells; }
    env -u LD_PRELOAD tail -1 "$1.check"
}
syscells_check "$OUT/syscells.txt"

# Milestone 153 (THE LEFTOVER SWEEP's end check, tools/imode_menu/check_frames.py): every window any run drew -- no gradient window outside the
# allowed scopes (an old frame), each screen of the inventory reached by a replay with its i-mode box, and every place-name banner centred both
# ways. Canary runs left out (theirs: block leftover).
frames_check() {
    local logs=() f
    for f in "$OUT"/*.log; do [[ "$f" == *canary* ]] || logs+=("$f"); done
    env -u LD_PRELOAD python3 tools/imode_menu/check_frames.py logs "${logs[@]}" --need "$FRAME_SCREENS" >"$OUT/frames.txt" 2>&1 ||
        { echo "FAIL frames"; grep FAIL "$OUT/frames.txt" | head; step_failed frames; }
    env -u LD_PRELOAD tail -1 "$OUT/frames.txt"
    env -u LD_PRELOAD python3 tools/imode_menu/check_frames.py banner "${logs[@]}" >"$OUT/frames_banner.txt" 2>&1 ||
        { echo "FAIL frames (banners)"; grep FAIL "$OUT/frames_banner.txt" | head; step_failed frames; }
    env -u LD_PRELOAD tail -1 "$OUT/frames_banner.txt"
}
FRAME_SCREENS=menu,save,help,shop,itemdetail,name,worldmap,config,controls,dialog,sentence,choice,fieldwin,banner,pause,battle
frames_check

# Milestone 154 (PHASE2.md section 3, TEXT ROOM AND ONE FONT; game/text_room, tools/imode_menu/check_textroom.py): every text drawn in an i-mode
# window in any run -- 6 free i-mode px from the side frames, 3 from the top / bottom, no two lines touching, the one font size. The screens
# fixed so far (every top bar, shop, config, banner) must have 0 violations; the others are printed OPEN (their fix: B4's rest). Canary runs
# left out (theirs: block textroom_canary).
textroom_check() {
    local logs=() f
    for f in "$OUT"/*.log; do [[ "$f" == *canary* ]] || logs+=("$f"); done
    env -u LD_PRELOAD python3 tools/imode_menu/check_textroom.py "${logs[@]}" >"$OUT/textroom.txt" 2>&1 ||
        { echo "FAIL textroom"; grep FAIL "$OUT/textroom.txt" | head; step_failed textroom; }
    { env -u LD_PRELOAD grep "^OPEN" "$OUT/textroom.txt" || true; } | head -20  # (M173: no OPEN screen left = grep finds nothing)
    env -u LD_PRELOAD tail -1 "$OUT/textroom.txt"
}
textroom_check

# Alone from here on: the pacing and timing checks (a busy CPU must not decide them).
# 5d'. Frame pacing: real clock (--pacing-test), 60 Hz high-precision cap,
#      scrolling the world map: zero frames over 1.5x the interval.
printf '10 press right 200\n' >"$OUT/pacing.txt"
run pacing 0 --scene field --no-encounters --pacing-test --fps 60 --replay "$OUT/pacing.txt" --auto-quit 180
grep -E "^pacing: " "$OUT/pacing.log" || true
grep -qE "^pacing: [0-9]+ frames, target 16.667 ms, .* spikes 0$" "$OUT/pacing.log" ||
    { echo "FAIL frame pacing spikes"; step_failed $LINENO; }

# Milestone 93: the real-time logic rate (the original's 30 Hz: MainScene::Run's 33.333 ms gate, GameClass::run's
# +0x20 / +0x24 step of 30) at 30 fps, 60 fps and uncapped rendering, +/- 1 tick per second; FFD_TICK_CANARY=1 (the
# step doubled) must fail the same check.
printf '120 quit\n' >"$OUT/pace30.txt"; printf '240 quit\n' >"$OUT/pace60.txt"; printf '40000 quit\n' >"$OUT/paceu.txt"
pace_ok() { awk '/logic ticks per real second/{r=$2} END{exit !(r>=29 && r<=31)}' "$1"; }
# (Milestone 101, B7: the uncapped run lasts 62 real seconds and also checks the presentation clock's own rate,
# 30.00 +/- 0.05 ticks/s over the last 61 s.)
printf '10 press right 100000\n' >"$OUT/paceu.txt"
for cfg in "30:--fps 30:pace30" "60:--fps 60:pace60" "uncapped:--no-vsync --run-seconds 62 --scene field --no-encounters --mute:paceu"; do
    IFS=: read -r name args rep <<<"$cfg"
    run pace_$name 0 --pacing-test $args --replay "$OUT/$rep.txt"
    pace_ok "$OUT/pace_$name.log" && echo "ok   logic rate at $name render: $(grep -oP 'pacing: \K[0-9.]+(?= logic)' "$OUT/pace_$name.log") ticks/s" ||
        { echo "FAIL logic rate at $name render"; grep "pacing" "$OUT/pace_$name.log"; step_failed $LINENO; }
done
FFD_TICK_CANARY=1 run pace_canary 0 --pacing-test --fps 60 --replay "$OUT/pace60.txt"
pace_ok "$OUT/pace_canary.log" && { echo "FAIL logic rate canary (step doubled) passed"; step_failed $LINENO; } ||
    echo "ok   logic rate canary (step doubled): $(grep -oP 'pacing: \K[0-9.]+(?= logic)' "$OUT/pace_canary.log") ticks/s rejected"
# Milestone 101 (playtest B7, judder): the fixed-step presentation clock (game/present_clock.h).
#  1. Its own rate over the 62 s uncapped run: 30.00 +/- 0.05 ticks per real second.
awk '/^pacing: clock /{r=$3} END{exit !(r>=29.95 && r<=30.05)}' "$OUT/pace_uncapped.log" &&
    echo "ok   B7 presentation clock: $(grep -oP '^pacing: clock \K.*' "$OUT/pace_uncapped.log")" ||
    { echo "FAIL B7 presentation clock rate"; grep "^pacing" "$OUT/pace_uncapped.log"; step_failed $LINENO; }
# The frame-time report at uncapped rendering (rendered fps, 1% low) from the pacing run above.
grep -qE "^pacing: rendered [0-9.]+ fps, 1% low [0-9.]+ fps" "$OUT/pace_uncapped.log" &&
    echo "ok   uncapped frame times: $(grep -oP '^pacing: rendered \K.*(?= \()' "$OUT/pace_uncapped.log")" ||
    { echo "FAIL uncapped frame-time report missing"; step_failed $LINENO; }

# T10 (Milestone 150): the Display rows measured as a player's start reads them (FFD_MEASURE_ROWS=1: config.ini's Screen / Window size /
# FPS Cap / VSync applied in a --pacing-test run, the real clock): FPS Cap 60 / 120 = that many pictures a second, Uncapped above the
# highest cap (no VSync on the offscreen driver: the Linux side of "Uncapped + VSync Off goes above the monitor's rate"), 30 logic steps a
# second in each; Windowed = the chosen size, Borderless = the whole (offscreen) display. Canary FFD_CONFIG_CANARY=cap (the row ignored at
# start: the 60 run uncapped) must fail. The Windows build: tools/win/settings_measure.sh (all six FPS Cap x VSync pairs, both screens).
printf '10 press right 100000\n' >"$OUT/sw_disp.txt"
sw_disp() {  # sw_disp <name> <cap> <screen> [VAR=value ...] -> the run's log
    local n=$1 cap=$2 scr=$3 a; shift 3
    rm -rf "${OUT:?}/sw_disp/${n:?}"; mkdir -p "$OUT/sw_disp/$n"
    printf 'fps_cap = %s\nvsync = off\nscreen = %s\nwindow_size = 960x540\n' "$cap" "$scr" >"$OUT/sw_disp/$n/config.ini"
    for a in "$@"; do export "${a?}"; done
    FFD_MEASURE_ROWS=1 FFD_SAVE_DIR="$PWD/$OUT/sw_disp/$n" run "$n" 0 --pacing-test --run-seconds 4 --scene field --no-encounters --mute --replay "$OUT/sw_disp.txt"
    for a in "$@"; do unset "${a%%=*}"; done
}
sw_disp_ok() {  # sw_disp_ok <log> <min fps> <max fps> <window line>
    awk -v lo="$2" -v hi="$3" '/^pacing: rendered /{f=$3} /logic ticks per real second/{r=$2} END{exit !(f>=lo && f<=hi && r>=29 && r<=31)}' "$1" &&
        grep -q "^window: $4" "$1"
}
for c in "60:windowed:57:63:windowed 960x540" "120:windowed:114:126:windowed 960x540" "uncapped:borderless:130:100000:borderless fullscreen"; do
    IFS=: read -r cap scr lo hi win <<<"$c"
    sw_disp "sw_disp_$cap" "$cap" "$scr"
    if sw_disp_ok "$OUT/sw_disp_$cap.log" "$lo" "$hi" "$win"; then
        echo "ok   Display FPS Cap $cap / $scr: $(grep -oP '^pacing: rendered \K[0-9.]+' "$OUT/sw_disp_$cap.log") fps, $(grep -oP 'pacing: \K[0-9.]+(?= logic)' "$OUT/sw_disp_$cap.log") logic steps/s, $(grep -oP '^window: \K[a-z ]+[0-9]+x[0-9]+' "$OUT/sw_disp_$cap.log")"
        grep -oP '^pacing: rendered \K[0-9.]+' "$OUT/sw_disp_$cap.log" >"$OUT/sw_disp/$cap.fps"
    else
        echo "FAIL Display FPS Cap $cap / $scr"; grep "^pacing\|^window\|^video" "$OUT/sw_disp_$cap.log"; step_failed $LINENO
    fi
done
sw_disp sw_disp_canary 60 windowed FFD_CONFIG_CANARY=cap
sw_disp_ok "$OUT/sw_disp_canary.log" 57 63 "windowed 960x540" && { echo "FAIL Display canary (FPS Cap ignored at start) passed"; step_failed $LINENO; } ||
    echo "ok   Display canary (FPS Cap ignored at start): $(grep -oP '^pacing: rendered \K[0-9.]+' "$OUT/sw_disp_canary.log") fps rejected"

# Milestone 91: every battle's draw-check (the actors drawn from the verified animators) with 0 mismatches.
nchk=$( (env -u LD_PRELOAD grep -h "battle: draw-check [0-9]" "$OUT"/*.log || true) | wc -l)
nbad=$( (env -u LD_PRELOAD grep -l "battle: draw-check [0-9].*, [1-9][0-9]* mismatches" "$OUT"/*.log || true) |
    (env -u LD_PRELOAD grep -v battle_draw_canary || true) | wc -l)
[[ $nchk -ge 10 && $nbad -eq 0 ]] && echo "ok   battle draw-checks: $nchk battles, 0 with mismatches" ||
    { echo "FAIL battle draw-checks: $nchk battles, $nbad logs with mismatches"; step_failed $LINENO; }

# Milestone 157 (T36): every battle's party shift check (game/party_right.h: members' draws the whole offset, enemies' none) with 0 mismatches.
nchk=$( (env -u LD_PRELOAD grep -h "battle: t36 party shift [1-9]" "$OUT"/*.log || true) | wc -l)
nbad=$( (env -u LD_PRELOAD grep -l "battle: t36 party shift .*, [1-9][0-9]* mismatches" "$OUT"/*.log || true) |
    (env -u LD_PRELOAD grep -v t36_canary || true) | wc -l)
[[ $nchk -ge 10 && $nbad -eq 0 ]] && echo "ok   battle t36 checks: $nchk battles shifted, 0 with mismatches" ||
    { echo "FAIL battle t36 checks: $nchk battles shifted, $nbad logs with mismatches:"
      (env -u LD_PRELOAD grep -l "battle: t36 party shift .*, [1-9][0-9]* mismatches" "$OUT"/*.log | grep -v t36_canary | head -5) || true; step_failed $LINENO; }

# Milestone 93: every battle's effects live exactly their data's frame count in ticks (MtxEfcManager::Exec once per
# BattleMain), none ends early; the replays start >= 20 effects.
# (Milestone 95: the canary runs -- battle_efc_canary steps the effects twice on purpose -- are not counted. Milestone 121: nor the
# drawn sweep battles, battle_art_live, levelup, text_probe (Milestone 128) battle_auto (Milestone 142) and t33s_auto (Milestone 160, T33 (c): auto battle under emu_ticks): they run in the auto mode, whose two battle steps a tick halve every length in ticks.)
ne=$( (env -u LD_PRELOAD grep -h "battle: effects: " $(ls "$OUT"/*.log | grep -v -e canary -e battle_art_live -e levelup -e text_probe -e battle_auto -e t33s_auto) || true) | awk '{e+=$3; x+=$5; s+=$(NF-2)} END{print e+0, x+0, s+0}')
read -r e_end e_exact e_short <<<"$ne"
[[ $e_end -ge 20 && $e_short -eq 0 ]] && echo "ok   battle effects: $e_end ended, $e_exact exactly their length, 0 early" ||
    { echo "FAIL battle effects: $ne (ended, exact, early)"; step_failed $LINENO; }

# Milestone 92: every field draw-check (the charas drawn through the verified FieldClass::DrawChara and their
# MtxAnmCtrl animators: each drawn chara's image region and mirror against the frame MtxAnmData::Draw's walk picks)
# with 0 mismatches; the field replay draws >= 5000 chara frames, >= 500 mirrored, and the mode-1 half alpha.
nchk=$( (env -u LD_PRELOAD grep -h "field: draw-check [0-9]" "$OUT"/*.log || true) | wc -l)
nbad=$( (env -u LD_PRELOAD grep -l "field: draw-check [0-9].*, [1-9][0-9]* mismatches" "$OUT"/*.log || true) |
    (env -u LD_PRELOAD grep -v draw_canary || true) | wc -l)
[[ $nchk -ge 10 && $nbad -eq 0 ]] && echo "ok   field draw-checks: $nchk map visits, 0 with mismatches" ||
    { echo "FAIL field draw-checks: $nchk map visits, $nbad logs with mismatches"; step_failed $LINENO; }
read -r fframes fmir fhalf < <(env -u LD_PRELOAD grep -oP "field: draw-check \K[0-9]+ chara frames \([0-9]+ mirrored\), [0-9]+ hidden, [0-9]+ half" \
    "$OUT/field.log" | awk '{f+=$1; gsub(/\(/,"",$4); m+=$4; h+=$8} END {print f+0, m+0, h+0}')
[[ $fframes -ge 5000 && $fmir -ge 500 && $fhalf -ge 100 ]] &&
    echo "ok   field draw-check: $fframes chara frames, $fmir mirrored, $fhalf half-alpha" ||
    { echo "FAIL field draw-check: $fframes frames / $fmir mirrored / $fhalf half-alpha"; step_failed $LINENO; }

# The soft-lock check (Milestone 105): no replay is held by an event that does not move on for 60 s.
if env -u LD_PRELOAD grep -l "^field: STUCK" "$OUT"/*.log | (env -u LD_PRELOAD grep -v stuck_canary || true) | grep -q .; then
    echo "FAIL soft lock:"; env -u LD_PRELOAD grep -H "^field: STUCK" "$OUT"/*.log | (env -u LD_PRELOAD grep -v stuck_canary || true) | head -5; step_failed $LINENO
else
    echo "ok   no replay is stuck"
fi

export -n LD_PRELOAD  # (no run of the game after this)
# Audit A1: the original functions called with 7 or 8 integer arguments (x6 / x7 now loaded by emu_core.call).
if [[ -s "$FFD_A1_LOG" ]]; then
    echo "A1: $(sort -u "$FFD_A1_LOG" | wc -l) (harness, function) pairs called with > 6 integer arguments:" \
        "$(sort -u "$FFD_A1_LOG" | awk '{print $1 ":" $2 "/" $3}' | paste -sd' ')"
else
    echo "A1: no emu_core.call with > 6 integer arguments"
fi
if [[ $fail -eq 0 ]]; then
    echo "ALL TESTS PASSED"
else
    echo "TESTS FAILED -- the failing steps:"
    # A line number names its check by the FAIL text (or the code) on it.
    env -u LD_PRELOAD awk 'NR==FNR {if ($0 ~ /^[0-9]+$/) want[$0]=1; else print "  " $0; next}
        FNR in want {s=$0; if (match(s, /FAIL [^"$]*/)) s=substr(s, RSTART+5, RLENGTH-5); sub(/^ */, "", s); print "  line " FNR ": " substr(s, 1, 150)}' \
        "$OUT/failed_steps" "$0" | env -u LD_PRELOAD sort -u
fi
exit $fail
