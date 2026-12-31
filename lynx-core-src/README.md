# Lynx core source changes

`handy_plus_libretro.so`, embedded in `patch_atari_usb_menu_lynx_v14.py` and `patch_atari_usb_menu_all_v12.py`, is a modified build of
[libretro-handy](https://github.com/libretro/libretro-handy) at commit
`bc55d462f0b2d6b073ea93dc552ebd73cec60fd1`. It is not the original Handy.

- `plus7800.cpp`, `plus7800.h`: added files. They draw with SDL2 and read the console's switches and controllers.
- `libretro.cpp.patch`: changes to `libretro/libretro.cpp`.
- `plus_link.T`: linker export list.
- `build.sh`: the build commands used (Zig as the cross-compiler). The paths match the original build folder, and it
  links against the console's own SDL2 library, which is not included here.
- `HANDY_LICENSE.txt`: Handy's license. Other parts of libretro-handy have their own licenses; see that project.
