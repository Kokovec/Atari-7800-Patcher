#!/bin/bash
# Builds genplus_plus_libretro.so. Run in Linux or WSL, inside the unpacked genesis-plus-gx-5d0164b.tar.xz or a
# Genesis-Plus-GX checkout at commit 5d0164bc3f6795c84bc1f0035554743d14604acc. Needs make and Zig 0.17.1.
#   SDL2=/path/to/libSDL2-2.0.so.0.12.0 bash /path/to/sega-core-src/build.sh [output.so]
# SDL2 is the console's own library, which is not included here. ZIG sets the Zig program (default: zig).
set -e
HERE=$(cd "$(dirname "$0")" && pwd); Z=${ZIG:-zig}; : "${SDL2:?set SDL2 to the console SDL2 library}"
OUT=${1:-genplus_plus_libretro.so}; N=$(mktemp -d); trap 'rm -rf "$N"' EXIT
ARM="-target arm-linux-gnueabihf.2.28 -mcpu=cortex_a7"
# Genesis Plus GX is not changed: functions of its libretro.c are renamed so that plussega.c can wrap them
REN=""; for f in set_environment set_video_refresh set_input_poll set_input_state load_game unload_game deinit run; do REN="$REN -Dretro_$f=gpgx_$f"; done
F="$ARM -O2 -fPIC -fsigned-char -fno-sanitize=undefined -ffunction-sections -fdata-sections -DNDEBUG -D__LIBRETRO__ -DUSE_LIBTREMOR -DUSE_PER_SOUND_CHANNELS_CONFIG -DUSE_16BPP_RENDERING -DFRONTEND_SUPPORTS_RGB565 -DLSB_FIRST -DBYTE_ORDER=LITTLE_ENDIAN -DALIGN_LONG -DHAVE_ZLIB -DUSE_LIBRETRO_VFS -DM68K_OVERCLOCK_SHIFT=20 -DZ80_OVERCLOCK_SHIFT=20 -DHAVE_YM3438_CORE -DHAVE_OPLL_CORE -DMAXROMSIZE=10485760 -DINLINE=static\ inline -DGIT_VERSION=\"\""
F="$F $(for d in core core/z80 core/m68k core/ntsc core/sound core/sound/minimp3 core/input_hw core/cd_hw core/cart_hw core/cart_hw/svp libretro libretro/libretro-common/include libretro/deps/zlib-1.2.11; do printf -- '-I%s ' $d; done) -Wno-everything"
SRC=$(make -n -B -f Makefile.libretro platform=unix HAVE_CHD=0 HAVE_CDROM=0 | grep -oE ' -c [^ ]+\.c( |$)' | sed 's/ -c //' | sort -u)
printf '%s\n' "$F" | sed 's/static\\ inline/"static inline"/; s/GIT_VERSION=""/GIT_VERSION=\\"\\"/' > "$N/flags"
$Z cc "@$N/flags" $REN -c libretro/libretro.c -o "$N/libretro.o"
$Z cc "@$N/flags" -c "$HERE/plussega.c" -o "$N/plussega.o"
for f in $SRC; do [ $f = libretro/libretro.c ] || echo "$f $N/$(echo ${f%.c} | tr / _).o"; done | xargs -P 8 -L 1 sh -c "$Z cc @$N/flags -c \$0 -o \$1"
$Z cc $ARM -shared -s -Wl,--gc-sections -Wl,--version-script=libretro/link.T -o "$OUT" $(ls "$N"/*.o | LC_ALL=C sort) "$SDL2" -lm -lpthread
