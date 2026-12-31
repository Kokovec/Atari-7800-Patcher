# Doom core source

`prboom_plus_libretro.so`, embedded in `patch_atari_usb_menu_doom_v10.py` and `patch_atari_usb_menu_all_v12.py`, is built from
[libretro-prboom](https://github.com/libretro/libretro-prboom) at commit
`a9eee3cf7f2a2223d35cc7c31a45d1e3a8a30849`, plus one added file and a one-line fix.

- `plusdoom.c`: added file. It draws with SDL2, reads the console's switches and controllers, finds the game that an
  add-on WAD needs, and contains the walk/run and god mode switches.
- `r_main.c.patch`: fixes a crash when Heretic starts.
- `build.sh`: the build commands used (Zig as the cross-compiler). It links against the console's own SDL2 library,
  which is not included here.
- `COPYING.txt`: the GNU General Public License version 2, PrBoom's license. It also covers `plusdoom.c`.
