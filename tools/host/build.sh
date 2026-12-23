#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
# SPDX-License-Identifier: GPL-2.0-only
#
# Builds the PC test of the music into build/host/render_music.
set -euo pipefail
cd "$(dirname "$0")/../.."
O=build/host
mkdir -p $O
C=components
INC="-I$C/oom/port -I$C/oom/1oom/src -I$C/dbopl/include -I$C/dbopl"
g++ -O2 -w -c $INC $C/dbopl/dosbox/dbopl.cpp -o $O/dbopl.o
g++ -O2 -w -c $INC $C/dbopl/dbopl_c.cpp -o $O/dbopl_c.o
gcc -O2 -Wall -Wextra -c $INC $C/oom/port/moo_music.c -o $O/moo_music.o
gcc -O2 -w -c $INC $C/oom/1oom/src/fmt_mus.c -o $O/fmt_mus.o
gcc -O2 -Wall -Wextra -c $INC tools/host/render_music.c -o $O/render_music.o
g++ $O/*.o -lm -o $O/render_music
echo $O/render_music
