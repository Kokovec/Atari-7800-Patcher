# Menu add-on source

`romenu_fat.so`, embedded in `patch_atari_usb_menu_all_v13.py`, is loaded together with the menu program.

- `romenu_fat.c`: takes the size of each game from the folder tables of a FAT32 or FAT16 drive, instead of opening every
  file. It also leaves out fire button presses that repeat within 60 milliseconds, and records the controller signals
  that the menu receives in `romenu_pads.txt` on the flash drive. It also asks about and deletes
  a game when Pause is pressed, using fixed addresses in the menu program `romenu.bin` inside the patcher.

Build it with Zig 0.17.1:

    zig cc -target arm-linux-gnueabihf.2.28 -mcpu=cortex_a7 -O2 -fPIC -fno-sanitize=undefined -Wall -shared -s -o romenu_fat.so romenu_fat.c -ldl -lpthread
