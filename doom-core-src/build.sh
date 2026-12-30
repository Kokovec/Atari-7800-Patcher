#!/bin/bash
# Builds prboom_plus_libretro.so. Run in Linux or WSL, inside a libretro-prboom checkout at commit
# a9eee3cf7f2a2223d35cc7c31a45d1e3a8a30849, after applying the fix once: git apply /path/to/doom-core-src/r_main.c.patch
# Needs make and Zig 0.17.1 (the cross-compiler).
#   SDL2=/path/to/libSDL2-2.0.so.0.12.0 bash /path/to/doom-core-src/build.sh [output.so]
# SDL2 is the console's own library, which is not included here. ZIG sets the Zig program (default: zig).
set -e
HERE=$(cd "$(dirname "$0")" && pwd); Z=${ZIG:-zig}; : "${SDL2:?set SDL2 to the console SDL2 library}"
grep -q 'Atari 7800+' src/r_main.c || { echo "apply r_main.c.patch first"; exit 1; }
OUT=${1:-prboom_plus_libretro.so}; N=$(mktemp -d); trap 'rm -rf "$N"' EXIT
ARM="-target arm-linux-gnueabihf.2.28 -mcpu=cortex_a7"
# Some functions of PrBoom's libretro.c are renamed so that plusdoom.c can wrap them
REN="-DI_StartDisplay=prb_I_StartDisplay"; for f in set_environment set_audio_sample_batch set_video_refresh set_input_poll set_input_state load_game unload_game deinit run; do REN="$REN -Dretro_$f=prb_$f"; done
F="$ARM -O2 -fPIC -fsigned-char -fomit-frame-pointer -fno-sanitize=undefined -ffunction-sections -fdata-sections -std=gnu99 -D_GNU_SOURCE -DNDEBUG -D__LIBRETRO__ -DHAVE_MMAP -DHAVE_THREADS -DRETRO_EVENTCOUNT_FIXED_SPIN=256 -DHAVE_RVORBIS -DHAVE_RMP3 -DHAVE_RMODTRACKER -DHAVE_RWAV -DHAVE_RPNG -DHAVE_RJPEG -DHAVE_RAR -DHAVE_7ZIP -DINLINE=inline -I. -Isrc -Ilibretro/libretro-common/include -Wno-everything"
SRC=$(make -n -B platform=unix HAVE_HW_RENDER=0 HAVE_HW_GL=0 HAVE_HW_VULKAN=0 | grep -oE '[^ ]+\.c( |$)' | sort -u)
$Z cc $F $REN -c libretro/libretro.c -o "$N/libretro.o"
$Z cc $F -c "$HERE/plusdoom.c" -o "$N/plusdoom.o"
for f in $SRC; do case $f in */libretro/libretro.c|libretro/libretro.c) ;; *) echo "$f $N/$(echo ${f%.c} | tr / _).o";; esac; done | xargs -P 8 -L 1 sh -c "$Z cc $F -c \$0 -o \$1"
$Z cc $ARM -shared -s -Wl,--gc-sections -Wl,--version-script=libretro/link.T -o "$OUT" $(ls "$N"/*.o | LC_ALL=C sort) "$SDL2" -lm -lpthread -lrt
