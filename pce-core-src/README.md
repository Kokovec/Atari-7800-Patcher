# TurboGrafx-16 core source

`pce_plus_libretro.so`, embedded in `patch_atari_usb_menu_lynx_v14.py` and `patch_atari_usb_menu_all_v12.py`, is built from
[beetle-pce-fast-libretro](https://github.com/libretro/beetle-pce-fast-libretro) at commit
`2e08e70fdb558ad865b738d48ffab5b03c4716e7`, plus one added file. The emulator's own source is not changed.

- `pluspce.c`: added file. It draws with SDL2, reads the console's switches and controllers, contains the turbo buttons
  and finds the System Card on the flash drive.
- `build.sh`: the build commands used (Zig as the cross-compiler). It links against the console's own SDL2 library,
  which is not included here.
- `COPYING.txt`: the GNU General Public License version 2, the emulator's license. It also covers `pluspce.c`.
