set -e
cd "$1/lynx/src"; O=../build; Z="$1/py/ziglang/zig.exe"
T="-target arm-linux-gnueabihf.2.28 -mcpu=cortex_a7 -O2 -fPIC -fno-sanitize=undefined -DNDEBUG -D__LIBRETRO__ -DFRONTEND_SUPPORTS_RGB565 -DINLINE=inline -DWANT_CRC32 -I lynx -I libretro -I . -I libretro-common/include -Wno-everything"
CXX="lynx/lynxdec.cpp lynx/cart.cpp lynx/memmap.cpp lynx/mikie.cpp lynx/ram.cpp lynx/rom.cpp lynx/susie.cpp lynx/system.cpp lynx/eeprom.cpp libretro/libretro.cpp libretro/plus7800.cpp blip/Blip_Buffer.cpp blip/Stereo_Buffer.cpp"
C="compat/compat_posix_string compat/compat_snprintf compat/compat_strcasestr compat/compat_strl compat/fopen_utf8 encodings/encoding_utf file/file_path file/file_path_io streams/file_stream streams/file_stream_transforms string/stdstring time/rtime vfs/vfs_implementation"
OB=""
"$Z" c++ $T -fno-exceptions -fno-rtti -c libretro/plus7800.cpp -o $O/plus7800.o   # primes the cache once
n=0
for f in $CXX; do o=$O/$(basename $f .cpp).o; OB="$OB $o"; [ $f = libretro/plus7800.cpp ] || "$Z" c++ $T -fno-exceptions -fno-rtti -c $f -o $o & n=$((n+1)); [ $((n%4)) = 0 ] && wait; done
for f in $C; do o=$O/$(basename $f).o; OB="$OB $o"; "$Z" cc $T -c libretro-common/$f.c -o $o & n=$((n+1)); [ $((n%4)) = 0 ] && wait; done
wait
"$Z" c++ -target arm-linux-gnueabihf.2.28 -mcpu=cortex_a7 -shared -s -Wl,--version-script=plus_link.T -o $O/handy_plus_libretro.so $OB "$1/fw/root/usr/lib/libSDL2-2.0.so.0.12.0" -lm -lpthread
ls -la $O/*.so
