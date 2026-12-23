# SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
# SPDX-License-Identifier: GPL-2.0-only
#
# 1oom (a Master of Orion 1 engine) as an ESP-IDF component.
#
# The engine comes from the 1oom/ submodule, unchanged. Upstream builds with
# autotools into 1oom_classic_sdl2; this file lists the same sources
# (src/Makefile.am: util, audio and ui sources; src/game; src/ui/classic),
# with these differences:
#  - no src/hw/sdl: port/hw_*.c is the hardware layer (the functions of
#    src/hw.h), and port/moo_music.c plays the music on components/dbopl;
#  - no src/os/unix: port/os_tanmatsu.c and port/osdefs.h;
#  - port/config.h stands in for autoconf's, and version.inc is written here.

set(O ${CMAKE_CURRENT_LIST_DIR}/1oom)
set(S ${O}/src)
set(P ${CMAKE_CURRENT_LIST_DIR}/port)
set(GEN ${CMAKE_CURRENT_BINARY_DIR}/generated)

if(NOT EXISTS ${S}/main.c)
    message(FATAL_ERROR "1oom is missing. Run: git submodule update --init --recursive")
endif()

set(util_srcs cfg.c gfxaux.c lbx.c lbxfont.c lbxgfx.c lbxpal.c lib.c log.c main.c menu.c options.c pbx.c rnd.c
    util.c util_cstr.c util_math.c)
set(audio_srcs fmt_mus.c fmt_sfx.c)
set(ui_srcs font8x8.c font8x8_draw.c kbd.c mouse.c palette.c)
set(srcs)
foreach(f ${util_srcs} ${audio_srcs} ${ui_srcs})
    list(APPEND srcs ${S}/${f})
endforeach()
# Every game file (libgame.a and libgamemain.a) and the whole classic UI.
file(GLOB game_srcs ${S}/game/*.c)
file(GLOB uiclassic_srcs ${S}/ui/classic/*.c)
list(APPEND srcs ${game_srcs} ${uiclassic_srcs})

set(port_srcs
    ${P}/hw_tanmatsu.c
    ${P}/hw_input.c
    ${P}/hw_video.c
    ${P}/hw_audio.c
    ${P}/moo_music.c
    ${P}/os_tanmatsu.c
    ${P}/moo_tanmatsu.c)

idf_component_register(
    SRCS ${srcs} ${port_srcs}
    INCLUDE_DIRS port/include
    PRIV_INCLUDE_DIRS port ${S} ${S}/game ${S}/ui/classic
    PRIV_REQUIRES
        badge-bsp
        esp_timer
        esp_pm
        fatfs
        dbopl
        tpk_badge_hid
        tpk_display
        tpk_audio
        tpk_sdlog
        tpk_crashlog
    LDFRAGMENTS linker.lf)

# version.inc, as src/version.sh writes it.
if(NOT CMAKE_BUILD_EARLY_EXPANSION)
    file(MAKE_DIRECTORY ${GEN})
    execute_process(COMMAND git -C ${O} describe --tags --always
        OUTPUT_VARIABLE oom_version OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    if(NOT oom_version)
        set(oom_version "unknown")
    endif()
    file(WRITE ${GEN}/version.inc.new "#define VERSION_STR \"${oom_version}\"\n")
    execute_process(COMMAND ${CMAKE_COMMAND} -E copy_if_different ${GEN}/version.inc.new ${GEN}/version.inc)
endif()

target_include_directories(${COMPONENT_LIB} PRIVATE ${GEN})

# The engine is C99 with its own bool use; its warnings are upstream's.
target_compile_options(${COMPONENT_LIB} PRIVATE
    $<$<COMPILE_LANGUAGE:C>:-std=gnu17>
    -Wno-error -w
    # int against int32_t (long on riscv32, the same size): an error in GCC 14 and later.
    -Wno-incompatible-pointer-types)
set_source_files_properties(${port_srcs} PROPERTIES COMPILE_OPTIONS "-Wall;-Wextra;-Wno-unused-parameter")

if(MOO_RELEASE)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE MOO_RELEASE=1)
endif()

# exit() goes back to the launcher, after the functions the engine gave to
# atexit() (it saves its configuration there): port/moo_tanmatsu.c.
foreach(sym exit atexit)
    target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=${sym}")
endforeach()
