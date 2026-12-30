# Sega core source

`genplus_plus_libretro.so`, embedded in `patch_atari_usb_menu_lynx_v8.py` and every later version, is built from
[Genesis Plus GX](https://github.com/libretro/Genesis-Plus-GX) at commit
`5d0164bc3f6795c84bc1f0035554743d14604acc`, plus one added file. Genesis Plus GX's own source is not changed.

- `plussega.c`: added file. It draws with SDL2 and reads the console's switches and controllers, including the FM switch.
  This is the v9 file; the v8 one is in this repository's history (commit `99b87a9`).
- `genesis-plus-gx-5d0164b.tar.xz`: the Genesis Plus GX source used (its `core` and `libretro` folders and makefile).
- `build.sh`: the build commands used (Zig as the cross-compiler). It links against the console's own SDL2 library,
  which is not included here.
- `LICENSE.txt`: Genesis Plus GX's license, which also covers `plussega.c`. **It does not allow selling this core or
  using it commercially.** Some parts have their own licenses, listed in the same file.
