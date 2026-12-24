cmake_minimum_required(VERSION 3.20)
project(ffd_native LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# ccache (CLAUDE.md "Test speed"): the system one, else a local copy in build/tools/ (not in the repository).
find_program(FFD_CCACHE ccache HINTS ${CMAKE_SOURCE_DIR}/build/tools)
if(FFD_CCACHE)
    set(CMAKE_C_COMPILER_LAUNCHER ${FFD_CCACHE})
    set(CMAKE_CXX_COMPILER_LAUNCHER ${FFD_CCACHE})
endif()

# FFD_GLES1=ON: native OpenGL ES 1.1 driver (embedded Linux, Switch, Android).
# Default: desktop OpenGL compatibility profile, which carries the same
# fixed-function entry points (see src/platform/gl.h).
option(FFD_GLES1 "Target a native GLES 1.1 driver instead of desktop GL" OFF)

find_package(SDL2 REQUIRED)

set(FFD_SOURCES
    src/main.cpp
    src/platform/platform_sdl.cpp
    src/fs/obb_archive.cpp
    src/fs/raw_resource.cpp
    src/render/gles1_renderer.cpp
    src/render/icp_image.cpp
    src/render/stb_impl.cpp
    src/game/bringup_scene.cpp
    src/game/game_core.cpp
    src/game/hand_cursor.cpp
    src/game/interp_probe.cpp
    src/game/present_clock.cpp
    src/game/frame_cap.cpp
    src/game/game_main.cpp
    src/game/live_dialog.cpp
    src/game/main_live.cpp
    src/game/save_images.cpp
    src/game/save_view.cpp
    src/game/pad_input.cpp
    src/game/pad_layout.cpp
    src/fs/message_table.cpp
    src/fs/map_data.cpp
    src/fs/rom_loaders.cpp
    src/render/bitmap_font.cpp
    src/render/lang_font.cpp
    src/game/lang.cpp
    src/game/lang_es.cpp
    src/game/lang_android.cpp
    src/game/field_drawchara.cpp
    src/game/field_chara_draw.cpp
    src/game/field_scene.cpp
    src/game/original_fixes.cpp
    src/game/scenario_data.cpp
    src/game/start_data.cpp
    src/game/field_menu.cpp
    src/game/field_menu_items.cpp
    src/game/field_menu_pages.cpp
    src/game/field_menu_view.cpp
    src/game/field_menu_view_pages.cpp
    src/game/field_menu_t26.cpp
    src/game/job_looks.cpp
    src/game/menu_t26.cpp
    src/game/save_bin.cpp
    src/game/save_data.cpp
    src/game/save_flow.cpp
    src/game/save_live.cpp
    src/game/settings.cpp
    src/game/log_mode.cpp
    src/game/cheats.cpp
    src/game/all_jobs.cpp
    src/game/menu_draw.cpp
    src/game/save_screen.cpp
    src/game/config_screen.cpp
    src/fs/item_data.cpp
    src/game/battle_core.cpp
    src/game/battle_script.cpp
    src/game/battle_draw.cpp
    src/game/battle_windows.cpp
    src/game/battle_system.cpp
    src/game/battle_sweep.cpp
    src/game/auto_play.cpp
    src/game/auto_plan.cpp
    src/game/auto_menu.cpp
    src/game/event_sweep.cpp
    src/game/field_view3d.cpp
    src/game/field_event.cpp
    src/game/field_party.cpp
    src/game/game_rand.cpp
    src/game/battle_formula.cpp
    src/game/member_ability.cpp
    src/game/text_parse.cpp
    src/game/text_host.cpp
    src/game/text_probe.cpp
    src/game/font_wrap.cpp
    src/game/field_msg.cpp
    src/game/field_sentence.cpp
    src/game/field_trigger.cpp
    src/game/field_eventvm.cpp
    src/game/field_chara.cpp
    src/game/field_charact.cpp
    src/game/field_charinit.cpp
    src/game/field_charscript.cpp
    src/game/field_script.cpp
    src/game/field_scroll.cpp
    src/game/field_ref.cpp
    src/game/field_fx.cpp
    src/game/field_effect.cpp
    src/game/field_minimap.cpp
    src/game/field_mapdraw.cpp
    src/game/field_pause.cpp
    src/game/field_save_live.cpp
    src/game/field_window.cpp
    src/game/mtx_particle.cpp
    src/game/field_map_live.cpp
    src/game/palette_ctrl.cpp
    src/game/battle_palette.cpp
    src/game/battle_transform.cpp
    src/game/field_effect_live.cpp
    src/game/field_load.cpp
    src/game/field_charanim.cpp
    src/game/field_player.cpp
    src/game/field_var.cpp
    src/game/field_button.cpp
    src/game/field_mapload.cpp
    src/game/field_mode.cpp
    src/game/field_tick.cpp
    src/game/field_menu_more.cpp
    src/game/pad_list.cpp
    src/game/field_menu_name.cpp
    src/game/menu_class.cpp
    src/game/menu_page.cpp
    src/game/menu_flow.cpp
    src/game/menu_worldmap.cpp
    src/game/menu_view.cpp
    src/game/menu_view_live.cpp
    src/game/menu_view_pages.cpp
    src/game/menu_shop.cpp
    src/game/menu_equip.cpp
    src/game/menu_setup.cpp
    src/game/menu_job.cpp
    src/game/ability_slots.cpp
    src/game/mtx_anm.cpp
    src/game/mtx_efc.cpp
    src/game/mtx_math.cpp
    src/game/sprite_list.cpp
    src/game/game_run.cpp
    src/game/boot_live.cpp
    src/game/field_chartick.cpp
    src/game/field_name_input.cpp
    src/fs/event_data.cpp
    src/fs/battle_data.cpp
    src/fs/field_constant.cpp
    src/game/asset_override.cpp
    src/game/effect_player.cpp
    src/game/imode_battle.cpp
    src/game/imode_sys.cpp
    src/game/imode_window.cpp
    src/game/text_room.cpp
    src/game/menu_place_log.cpp
    src/game/pad_crawl.cpp
    src/game/pad_reach.cpp
    src/game/imode_effects.cpp
    src/game/imode_field.cpp
    src/audio/sound_ctrl.cpp
    src/audio/mfi.cpp
    src/audio/sound_system.cpp
    src/audio/stb_vorbis_impl.cpp
    src/platform/audio_sdl.cpp
    src/test/replay.cpp
)
if(ANDROID)  # (android/build.sh: libmain.so, loaded by SDL's activity)
    add_library(ffd SHARED ${FFD_SOURCES} src/platform/assets_android.cpp src/platform/bridge_android.cpp src/platform/saves_android.cpp)
    set_target_properties(ffd PROPERTIES OUTPUT_NAME main)
    # As on the PC: char is signed, no fused multiply-add (ARM's defaults differ; the logic was checked with these).
    target_compile_options(ffd PRIVATE -fsigned-char -ffp-contract=off)
    target_link_libraries(ffd PRIVATE log android)
else()
    add_executable(ffd ${FFD_SOURCES})
endif()

# Vendored public-domain stb: not our code to warn about (GCC -O2 emits a
# known -Wmaybe-uninitialized false positive inside stb_image.h).
set_source_files_properties(src/render/stb_impl.cpp src/audio/stb_vorbis_impl.cpp PROPERTIES COMPILE_OPTIONS "-w")

# Windows: application icon resource (src/platform/ffd_win.rc).
if(WIN32)
    enable_language(RC)
    target_sources(ffd PRIVATE src/platform/ffd_win.rc)
endif()

target_include_directories(ffd PRIVATE src include)
target_include_directories(ffd SYSTEM PRIVATE third_party/stb)

# SDL2 ships either imported targets (SDL2::SDL2 / SDL2::SDL2main) or the
# legacy SDL2_INCLUDE_DIRS / SDL2_LIBRARIES variables; accept both.
if(TARGET SDL2::SDL2)
    if(WIN32 AND TARGET SDL2::SDL2main)
        target_link_libraries(ffd PRIVATE SDL2::SDL2main)
    endif()
    target_link_libraries(ffd PRIVATE SDL2::SDL2)
else()
    target_include_directories(ffd PRIVATE ${SDL2_INCLUDE_DIRS})
    target_link_libraries(ffd PRIVATE ${SDL2_LIBRARIES})
endif()

if(FFD_GLES1)
    target_compile_definitions(ffd PRIVATE FFD_GLES1=1)
    target_link_libraries(ffd PRIVATE GLESv1_CM)
elseif(WIN32)
    target_link_libraries(ffd PRIVATE opengl32)
else()
    find_package(OpenGL REQUIRED)
    target_link_libraries(ffd PRIVATE OpenGL::GL)
endif()

if(WIN32)
    # GUI subsystem: no console window opens with the game. Interactive runs
    # log to ffd.log next to ffd.exe; automated runs (--auto-quit, --replay)
    # still print to a redirected stdout. Static runtime so only SDL2.dll
    # ships next to ffd.exe.
    set_target_properties(ffd PROPERTIES WIN32_EXECUTABLE TRUE)
    if(MINGW)
        target_link_options(ffd PRIVATE -static-libgcc -static-libstdc++ -static)
    endif()
endif()

# CLAUDE.md recursive loop: warnings are errors in every build of our code
# (vendored stb is compiled with -w above). FFD_WERROR=OFF to relax locally.
option(FFD_WERROR "Treat compiler warnings as errors" ON)
if(NOT MSVC)
    target_compile_options(ffd PRIVATE -Wall -Wextra)
    if(FFD_WERROR)
        target_compile_options(ffd PRIVATE -Werror)
    endif()
endif()

if(ANDROID)  # (clang's own warnings about the PC code, which GCC builds with -Werror)
    target_compile_options(ffd PRIVATE -Wno-unused-const-variable -Wno-c++20-extensions)
endif()

if(CMAKE_BUILD_TYPE STREQUAL "Debug" AND NOT WIN32)
    target_compile_options(ffd PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer
                                       -fno-sanitize-recover=undefined)
    target_link_options(ffd PRIVATE -fsanitize=address,undefined)
endif()
