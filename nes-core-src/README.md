# NES core source

`fceumm_plus_libretro.so`, embedded in `patch_atari_usb_menu_lynx_v14.py` and `patch_atari_usb_menu_all_v12.py`, is built from
[libretro-fceumm](https://github.com/libretro/libretro-fceumm) at commit
`261ae5db3be626f39c8ff355cce333ac91e9a9d3`, plus one added file. FCEUmm's own source is not changed.

- `plusnes.c`: added file. It draws with SDL2 and reads the console's switches and controllers.
- `build.sh`: the build commands used (Zig as the cross-compiler). It links against the console's own SDL2 library,
  which is not included here.
- `COPYING.txt`: the GNU General Public License version 2, FCEUmm's license. It also covers `plusnes.c`.
