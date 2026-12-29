#!/bin/bash
# Builds fceumm_plus_libretro.so. Run in Linux or WSL, inside a libretro-fceumm checkout at commit
# 261ae5db3be626f39c8ff355cce333ac91e9a9d3. Needs make and Zig 0.17.1 (the cross-compiler).
#   SDL2=/path/to/libSDL2-2.0.so.0.12.0 bash /path/to/nes-core-src/build.sh [output.so]
# SDL2 is the console's own library, which is not included here. ZIG sets the Zig program (default: zig).
set -e
HERE=$(cd "$(dirname "$0")" && pwd); Z=${ZIG:-zig}; : "${SDL2:?set SDL2 to the console SDL2 library}"
OUT=${1:-fceumm_plus_libretro.so}; N=$(mktemp -d); trap 'rm -rf "$N"' EXIT
ARM="-target arm-linux-gnueabihf.2.28 -mcpu=cortex_a7"
# FCEUmm is not changed: six functions of its libretro.c are renamed so that plusnes.c can wrap them
REN=""; for f in set_video_refresh set_input_poll set_input_state load_game unload_game deinit; do REN="$REN -Dretro_$f=fceu_$f"; done
F="$ARM -O2 -fPIC -fsigned-char -fno-sanitize=undefined -DNDEBUG -D__LIBRETRO__ -DPATH_MAX=1024 -DFCEU_VERSION_NUMERIC=9901 -DFRONTEND_SUPPORTS_RGB565 -DGIT_VERSION=\"\" -Isrc/drivers/libretro -Isrc/drivers/libretro/libretro-common/include -Isrc -Wno-everything"
SRC=$(make -n -B -f Makefile.libretro platform=unix HAVE_NTSC=0 HAVE_HDPACK=0 | grep -oE ' src/[^ ]+\.c( |$)' | sort -u)
$Z cc $F $REN -c src/drivers/libretro/libretro.c -o "$N/libretro.o"
$Z cc $F -c "$HERE/plusnes.c" -o "$N/plusnes.o"
for f in $SRC; do [ $f = src/drivers/libretro/libretro.c ] || echo "$f $N/$(echo ${f%.c} | tr / _).o"; done | xargs -P 8 -L 1 sh -c "$Z cc $(printf '%s' "$F" | sed 's/"/\\"/g') -c \$0 -o \$1"
$Z cc $ARM -shared -s -Wl,--version-script=src/drivers/libretro/link.T -o "$OUT" $(ls "$N"/*.o | LC_ALL=C sort) "$SDL2" -lm -lpthread
