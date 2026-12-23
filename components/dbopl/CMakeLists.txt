# SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
# SPDX-License-Identifier: GPL-2.0-or-later
#
# The DOSBox OPL2/OPL3 emulator (dosbox/dbopl.cpp, GPL-2.0-or-later, The
# DOSBox Team) with a C interface (dbopl_c.h), for Crispy Doom's OPL music on
# the Tanmatsu. dosbox/ and common/ are copied unchanged from libADLMIDI
# 117a2d7 (src/chips/dosbox/, src/chips/common/): see REUSE.toml.
#
# Chosen over Crispy's Nuked OPL3 because it runs at the output rate (44100 Hz)
# instead of the chip's 49716 Hz: about a fifth of the CPU time at 44100 Hz
# (NOTES.md, "Sound").
idf_component_register(
    SRCS dbopl_c.cpp dosbox/dbopl.cpp
    INCLUDE_DIRS include
    PRIV_INCLUDE_DIRS .
    PRIV_REQUIRES heap
    LDFRAGMENTS linker.lf)
target_compile_options(${COMPONENT_LIB} PRIVATE -O2 -w)
