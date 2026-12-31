#!/bin/bash
# Builds pce_plus_libretro.so. Run in Linux or WSL, inside a beetle-pce-fast-libretro checkout at commit
# 2e08e70fdb558ad865b738d48ffab5b03c4716e7. Needs make and Zig 0.17.1 (the cross-compiler).
#   SDL2=/path/to/libSDL2-2.0.so.0.12.0 bash /path/to/pce-core-src/build.sh [output.so]
# SDL2 is the console's own library, which is not included here. ZIG sets the Zig program (default: zig).
set -e
HERE=$(cd "$(dirname "$0")" && pwd); Z=${ZIG:-zig}; : "${SDL2:?set SDL2 to the console SDL2 library}"
OUT=${1:-pce_plus_libretro.so}; N=$(mktemp -d); trap 'rm -rf "$N"' EXIT
ARM="-target arm-linux-gnueabihf.2.28 -mcpu=cortex_a7"
# Beetle PCE Fast is not changed: functions of its libretro.c are renamed so that pluspce.c can wrap them
REN=""; for f in set_environment set_video_refresh set_audio_sample_batch set_input_poll set_input_state load_game unload_game deinit run; do REN="$REN -Dretro_$f=bpce_$f"; done
MK=$(make -n -B platform=unix HAVE_CDROM=0 | grep -E ' -c ')
F="$ARM -O2 -fPIC -fsigned-char -fno-sanitize=undefined -ffunction-sections -fdata-sections -DNDEBUG $(echo "$MK" | head -1 | grep -oE ' -(D|I)[^ ]+' | sort -u | tr -d '\n"') -Wno-everything"
SRC=$(echo "$MK" | grep -oE ' [^ ]+\.c( |$)' | sort -u)
$Z cc $F $REN -c libretro.c -o "$N/libretro.o"
$Z cc $F -c "$HERE/pluspce.c" -o "$N/pluspce.o"
for f in $SRC; do [ $f = libretro.c ] || [ $f = ./libretro.c ] || echo "$f $N/$(echo ${f%.c} | tr / _).o"; done | xargs -P 8 -L 1 sh -c "$Z cc $(printf '%s' "$F" | sed 's/"/\\"/g') -c \$0 -o \$1"
$Z cc $ARM -shared -s -Wl,--gc-sections -Wl,--version-script=link.T -o "$OUT" $(ls "$N"/*.o | LC_ALL=C sort) "$SDL2" -lm -lpthread
