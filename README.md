# Atari-7800-Patcher

Play games from a USB flash drive on the Atari 7800+. The patcher adds a game menu to the console's firmware, and original cartridges still work.

This is a fork of [hiretsume/Atari-7800-Patcher](https://github.com/hiretsume/Atari-7800-Patcher), which made the USB menu for 2600 and 7800 games. This fork adds more systems.

**[Watch it running Doom on a real console](https://youtu.be/CDRnpi3QjtE)** (YouTube)

## Choose a patcher

The console runs one at a time, so choose the one with the games you want:

| Patcher | Games it plays |
|---|---|
| `patch_atari_usb_menu_lynx_v14.py` | **All systems except Doom:** Atari 2600, 7800 and [Lynx](#atari-lynx), [NES](#nes), [Sega Master System, Game Gear and SG-1000](#sega-master-system-game-gear-and-sg-1000), [TurboGrafx-16 / PC Engine](#turbografx-16--pc-engine) on HuCard and CD |
| `patch_atari_usb_menu_doom_v10.py` | **[Doom](#doom)**, plus Atari 2600 and 7800 |
| `patch_atari_usb_menu_all_v12.py` | **Everything:** all the games of both patchers above, TurboGrafx-16 and Doom included |

Each file is the newest version and contains everything it needs. The numbers don't tell you which patcher has more in it: Doom v10 is a separate line, not an older version of v14.

In the patcher with everything, the games play the same way as in the other two, because it has the same emulators inside. New in its v12, which contains everything that its v10 had:

- TurboGrafx-16 / PC Engine games on HuCard and CD.
- The menu opens much faster. Reading a drive with about 8000 games takes under one second on a real console.
- The menu lists up to 20000 games instead of 4000.
- The emulators are stored compressed, and the one for your game is unpacked when it starts. This takes about 0.2 seconds or less.

`patch_atari_usb_menu_lynx_v14.py` has the same menu. The Doom patcher still has the older one: it reads large drives more slowly and stops at 4000 games, so on a drive with more, some folders are missing or incomplete.

All three are for the Atari 7800+ with firmware 2.0.1.7 and have been tested on a real console. For the Atari 2600+, see the [original project](https://github.com/hiretsume/Atari-7800-Patcher).

## What you need

- A USB-C OTG cable with power delivery, or a Y-cable, for example.
- A flash drive formatted as FAT32.
- A Windows PC to update the console.
- Your own games. No games or Atari firmware are included here.

## Install

1. Download the official firmware installer 2.0.1.7 from AtariAge and extract the .exe.
2. Install Python 3. It is available in the Windows Store.
3. Copy the patcher you chose into the extracted folder, and keep a copy of the stock `Atari_Firmware.img` somewhere safe so you can go back.
4. Open a terminal in that folder and run one of these:

   `python3 patch_atari_usb_menu_lynx_v14.py Atari_Firmware.img patched.img`

   `python3 patch_atari_usb_menu_doom_v10.py Atari_Firmware.img patched.img`

   `python3 patch_atari_usb_menu_all_v12.py Atari_Firmware.img patched.img`
5. Delete `Atari_Firmware.img` and rename `patched.img` to `Atari_Firmware.img`.
6. Run the updater .exe in the folder and update the console as usual.
7. Put your games on the flash drive and connect it.

**Always patch the stock firmware file**, not one that has already been patched. To change to another patcher, or from an older version, patch the stock file again and run the updater again.

## Using the menu

- With a flash drive connected, the console starts with a menu. Choose a game, or choose to load the cartridge.
- Without a flash drive, an inserted cartridge starts by itself. With neither, you see the "no game detected" screen.
- **To leave a game, hold Select + Reset for 3 seconds.** This goes back to the menu.
- **7800 games must have names ending in `.a78`.** The menu starts every `.bin` file as a 2600 game, so a 7800 game named `.bin` gives static instead of playing. Rename it to `.a78`. For 2600 games, both `.a26` and `.bin` work.
- Games can be in folders, up to 5 levels deep.
- The original joystick, the original paddles and the CX78+ controller work. With paddles, press fire first to become player 1.
- `patch_atari_usb_menu_lynx_v14.py` and `patch_atari_usb_menu_all_v12.py` read FAT32 drives quickly. Other formats are read the slow way.
- The menu writes `romenu_log.txt` on the flash drive, which helps to find problems. The same two patchers also write `romenu_pads.txt`, a record of the controller signals in the menu. You can delete both.
- Box art: put .jpg or .png pictures in a folder named `images` next to the games, with the same name as the game. For `2600/berzerk.a26`, use `2600/images/berzerk.jpg`.

## Atari Lynx

In `patch_atari_usb_menu_lynx_v14.py` and `patch_atari_usb_menu_all_v12.py`. Put your own `.lnx` files on the flash drive.

| Console | Lynx |
|---|---|
| Joystick and two fire buttons | Direction pad, A and B |
| Select | Option 1 |
| Reset | Option 2 |
| Pause | Pause |
| 16:9 / 4:3 switch | Large picture (1120x714) / small picture (480x306), can be changed during a game |

Optional files in the top folder of the flash drive:
- `lynx_size.txt`: two numbers from 1 to 7, the picture size for 16:9 and then 4:3 (see the table below). The default is `7 3`.
- `lynx_swap_ab`: an empty file that swaps the A and B buttons.

Sizes for `lynx_size.txt`, on the console's 1280x720 screen:

| Number | Picture size |
|---|---|
| 1 | 160x102 |
| 2 | 320x204 |
| 3 | 480x306 (4:3 default) |
| 4 | 640x408 |
| 5 | 800x510 |
| 6 | 960x612 |
| 7 | 1120x714 (16:9 default) |

For example, `5 3` gives 800x510 in 16:9 and 480x306 in 4:3. The file is read each time a Lynx game starts. Games played with the Lynx held upright have width and height swapped and stop at size 4 (408x640), the largest that fits.

The Lynx emulator is a modified build of [libretro-handy](https://github.com/libretro/libretro-handy). The changes are in `lynx-core-src`.

## NES

In `patch_atari_usb_menu_lynx_v14.py` and `patch_atari_usb_menu_all_v12.py`. Put your own unzipped `.nes` files, up to 4 MB each, on the flash drive.

**NES controllers are not supported.** NES games are played with the Atari 7800 controller only.

| Console | NES |
|---|---|
| Joystick | Direction pad |
| First fire button | B |
| Second fire button | A |
| Select | Select |
| Reset or Pause | Start |
| Controller in the right port | Player 2 |
| 16:9 / 4:3 switch | Full screen width / the shape of an old TV |

- To swap A and B, put an empty file named `nes_swap_ab` in the top folder of the flash drive.
- Games with a battery save are saved on the console about every 10 seconds and when you leave the game with Select + Reset.
- Light gun games do not work.

The NES emulator is [libretro-fceumm](https://github.com/libretro/libretro-fceumm) (GPL version 2) with an added display and controller layer. The source is in `nes-core-src`.

## Sega Master System, Game Gear and SG-1000

In `patch_atari_usb_menu_lynx_v14.py` and `patch_atari_usb_menu_all_v12.py`. Put your own unzipped `.sms`, `.gg` or `.sg` files, up to 4 MB each, on the flash drive.

**Sega controllers are not supported.** These games are played with the Atari 7800 controller only.

| Console | Sega |
|---|---|
| Joystick | Direction pad |
| First fire button | Button 1 |
| Second fire button | Button 2 |
| Pause | Pause (Start on Game Gear) |
| Reset | Restarts the game |
| Right difficulty switch | B = FM sound, A = standard sound |
| Controller in the right port | Player 2 |
| 16:9 / 4:3 switch | Master System and SG-1000: full screen width / the shape of an old TV. Game Gear: large picture (800x720) / small picture (480x432) |

- FM sound: some Master System games have a second soundtrack for Sega's FM sound chip. Games look for the chip only when they start, so set the switch first, or flip it during a game and press Reset. Reset starts the game from the beginning.
- To swap buttons 1 and 2, put an empty file named `sega_swap_12` in the top folder of the flash drive.
- Games with a battery save are saved on the console about every 10 seconds and when you leave the game with Select + Reset.
- Light gun, paddle and trackball games do not work properly.

Game Gear picture sizes are whole multiples of its 160x144 screen. To choose your own, put a file named `gg_size.txt` in the top folder of the flash drive with two numbers from 1 to 5, the size for 16:9 and then 4:3. The default is `5 3`.

| Number | Picture size |
|---|---|
| 1 | 160x144 |
| 2 | 320x288 |
| 3 | 480x432 (4:3 default) |
| 4 | 640x576 |
| 5 | 800x720 (16:9 default) |

For example, `5 4` gives 800x720 in 16:9 and 640x576 in 4:3. The file is read each time a Game Gear game starts and does not affect other games.

The emulator is [Genesis Plus GX](https://github.com/libretro/Genesis-Plus-GX) with an added display and controller layer. Its license does not allow selling it or using it commercially, and that applies to `patch_atari_usb_menu_lynx_v14.py` and `patch_atari_usb_menu_all_v12.py` too, because the emulator is inside them. The source and license are in `sega-core-src`.

## TurboGrafx-16 / PC Engine

In `patch_atari_usb_menu_lynx_v14.py` and `patch_atari_usb_menu_all_v12.py`. Put your own games on the flash drive:

| Type | Files | Tested |
|---|---|---|
| HuCard | Unzipped `.pce`, up to 4 MB | On a real Atari 7800+ |
| CD-ROM² and Super CD-ROM² | `.chd`, or `.cue` with its `.bin` files in the same folder, up to 1 GB for each file | Two games (`.chd`) on a real console; `.cue` only in emulation |
| Arcade CD-ROM² | The same as for CD-ROM² | Not tested. The emulator includes the Arcade Card |
| SuperGrafx | | Not supported |

**CD games need your own System Card 3.0 file**, named `syscard3.pce`, on the flash drive, for example in the top folder. It is not included here. Without it, a CD game goes back to the menu and `romenu_log.txt` says `MISSING SYSTEM CARD`.

**TurboGrafx-16 controllers are not supported.** These games are played with the Atari 7800 controller only.

| Console | TurboGrafx-16 |
|---|---|
| Joystick | Direction pad |
| First fire button | I |
| Second fire button | II |
| Select | Select |
| Reset | Run |
| Pause | Turbo on / off, for both controllers. It is off when a game starts |
| Left difficulty switch | Turbo speed of button I: B = setting 2 (slower), A = setting 3 (faster) |
| Right difficulty switch | Turbo speed of button II, the same way |
| Controller in the right port | Player 2 |
| 16:9 / 4:3 switch | Full screen width / the shape of an old TV |

- To swap I and II, put an empty file named `tg16_swap_12` in the top folder of the flash drive.
- `.chd` is the simplest format for CD games. With `.cue`, tracks smaller than about 500 KB can also appear in the menu as 2600 games.
- Games that save are saved on the console about every 10 seconds and when you leave the game with Select + Reset.

The emulator is [Beetle PCE Fast](https://github.com/libretro/beetle-pce-fast-libretro) (GPL version 2) with an added display and controller layer. The source is in `pce-core-src`.

## Doom

In `patch_atari_usb_menu_doom_v10.py`, which does not include Lynx, NES, Sega or TurboGrafx-16 games, and in `patch_atari_usb_menu_all_v12.py`, which does. Put your own `.wad` files, up to 512 MB each, on the flash drive. The free game [Freedoom](https://freedoom.github.io) also works, tested in emulation.

What has been tested:

| Game | Tested |
|---|---|
| Doom, Doom shareware, Doom II | On a real Atari 7800+ |
| Hexen | Briefly on a real console with an earlier build. The difficulty switches below have not been tried in it |
| Heretic | Only in emulation, with the free game Blasphemer |
| Add-on WADs | Mostly in emulation |

### Controls

| Console | Doom |
|---|---|
| Joystick | Walk and turn |
| First fire button | Shoot; choose in menus |
| Second fire button, tapped | Use: open doors and press switches; go back in menus |
| Second fire button, held + left or right | Sidestep |
| Select | Next weapon |
| Reset | Map |
| Pause | Menu, where you can save and load games |
| Left difficulty switch | A = walk, B = run |
| Right difficulty switch | A = normal game, B = god mode, all weapons and unlimited ammo |
| 16:9 / 4:3 switch | Wider view / original shape |
| Select + Reset for 3 seconds | Back to the game list |

In Heretic and Hexen, hold Select and use the joystick left or right to choose an item, up or down to fly, and the first fire button to use the item. In Hexen, Select + the second fire button jumps.

- **Set both difficulty switches to A for a normal game.** You can flip them at any time while playing.
- When the right switch goes back to A, you keep the ammo but lose the weapons that the switch gave you. A weapon you pick up while the switch is on B is lost too.
- In Doom and Heretic, a game saved with the right switch on B keeps all the weapons when you load it.
- God mode turns off on the floor that ends Doom's first episode, because that level only ends when you are nearly killed.
- Saved games are kept in the console, separately for each WAD.

### Add-on WADs

Put the add-on and the full game it needs (for example `DOOM2.WAD`) on the flash drive, then choose the add-on in the menu. The full game is found automatically.

- To choose the full game yourself, put a text file next to the add-on, named like it. For `mylevels.wad`, make `mylevels.game.txt` with the file name of the game in it, for example `TNT.WAD`.
- To load several add-ons together, make a text file ending in `.m3u` with one file name on each line, and choose that in the menu.
- A `.deh` or `.bex` file with the same name as the add-on is loaded with it.
- If a game returns to the menu straight away, open `romenu_log.txt` on the flash drive and look for `MISSING GAME` or `MISSING FILE`.
- Add-ons made for newer Doom programs such as GZDoom may not work.

The Doom engine is [PrBoom](https://github.com/libretro/libretro-prboom) (GPL version 2) with an added display and controller layer. The source is in `doom-core-src`.

## Credits

The USB menu and the original patcher are by [hiretsume](https://github.com/hiretsume/Atari-7800-Patcher), who used Claude to help create the script and tested over 30 firmware revisions. The Lynx, NES, Sega, TurboGrafx-16 and Doom support in this fork was also made with Claude.

## Video: Doom on an Atari 7800+

Click the picture to watch it on YouTube. To open it in a new tab, use Ctrl+click (Cmd+click on a Mac).

[![Doom Running on an Atari 7800+](https://img.youtube.com/vi/CDRnpi3QjtE/maxresdefault.jpg)](https://youtu.be/CDRnpi3QjtE)
