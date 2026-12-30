# Atari-7800-Patcher
**This fork adds Atari Lynx, NES, Sega Master System, Game Gear and SG-1000 games: see [Atari Lynx support](#atari-lynx-support-this-fork), [NES support](#nes-support-this-fork) and [Sega support](#sega-master-system-game-gear-and-sg-1000-support-this-fork). A separate [Doom edition](#doom-edition-this-fork) plays Doom instead.**

## Versions in this fork

There are two separate patchers. The console runs one at a time, so choose the one with the games you want:

| | 2600 and 7800 | Lynx, NES and Sega | Doom |
|---|---|---|---|
| **Main version:** `patch_atari_usb_menu_lynx_v9.py` | Yes | Yes | No |
| **Doom edition:** `patch_atari_usb_menu_doom_v10.py` | Yes | No | Yes |

### Main version

**Each version in this table includes all the emulators and features of the version before it, so you only need the newest one: `patch_atari_usb_menu_lynx_v9.py`.** The file names still say "lynx", but the newer versions run much more than Lynx games.

| Version | 2600 and 7800 | Lynx | NES | Master System, Game Gear, SG-1000 | What it added |
|---|---|---|---|---|---|
| **v9 (newest)** | Yes | Yes | Yes | Yes | Game Gear picture sizes |
| v8 | Yes | Yes | Yes | Yes | Sega games and the FM sound switch |
| v7 | Yes | Yes | Yes | No | NES games |
| v5 | Yes | Yes | No | No | Lynx games |

### Doom edition

It has its own version numbers, so Doom v10 is not a newer version of v9 above. Only v10 is published here. See [Doom edition](#doom-edition-this-fork).

### Before you patch

Always patch the stock, unpatched firmware file. To change from one patcher to the other, patch the stock file again and run the updater again. Don't run one version on a file that another version has already patched.

## About the original patcher

Patch the Atari 7800+ to play games off a flash drive.
This console has retroarch built in and that is being used to emulate the carts. What this does is it creates a menu to allow you to load backups from a flash drive and also load cartridges.

Required: 
A USB-C otg cable with power delivery, or y-cable for example.

Flash drive formatted to fat32.

Windows PC to flash the firmware.

Your own games.

Features:
Original carts work!
Controllers work. Original joystick, original paddles, and CX78+ works!
Boxart!

To install:
1. Download the official firmware installer 2.0.1.7 from Atari age
2. Extract the .exe you downloaded.
3. Install Python 3 (3.9 is available in the windows store.
4. Copy the python script to the extracted folder.
5. Open terminal or cmd in the folder where the firmware and script are
6. Run "python3 patch_atari_usb_menu.py Atari_Firmware.img patched.img"
7. Delete "Atari_Firmware.img" and rename "patched.img" to "Atari_Firmware.img"
8. Run the updater exe in the folder and update the console like normal
9. Setup your usb and plug it all in.

How it works:
When booting the console with a game and flash drive connected you are brought to a menu. You can either choose a game on the flash drive or select load cartridge. 
When booting without a usb and have a cartridge inserted, then it will default to the cartridge.
When booting without a flash drive and without a cartridge you are brought to the "no game detected" screen. The options menu comes up when pressing Select-Reset"
If you want to exit and go back to the rom selection screen hold "Select+Reset" for 3 seconds and the console will reset. 
Directories can go up to 5 levels deep.
For boxart the images need to be in the rom directory/images. .jpg and .png are supported. Needs to be the same name as the rom. So if you want box art for rom usb://2600/berzerk.a26, the berserk.jpg needs to go in usb://2600/images/. 
Paddles work, but you have to press fire to establish player 1. 

*Claude was used to help create this script. I tested over 30 different firmware revisions and settled on this one. 


## Atari Lynx support (this fork)

Included in v5 and every later version. The newest, `patch_atari_usb_menu_lynx_v9.py`, does everything the original script does and also runs Atari Lynx (`.lnx`), NES (`.nes`), Master System (`.sms`), Game Gear (`.gg`) and SG-1000 (`.sg`) games from the USB menu. It is for the Atari 7800+ with firmware 2.0.1.7 and has been tested on a real console.

To install, follow the steps above, but use the stock, unpatched firmware file and run:

`python3 patch_atari_usb_menu_lynx_v9.py Atari_Firmware.img patched.img`

Keep a copy of the stock firmware file so you can go back.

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

Other changes, for all games:
- The exit shortcut now needs exactly Select + Reset, so flipping a switch while holding one of them no longer quits a game.
- A flash drive that the console mounts twice while booting is listed only once.

The Lynx emulator is a modified build of [libretro-handy](https://github.com/libretro/libretro-handy). The changes are in `lynx-core-src`. No games or Atari firmware are included.

## NES support (this fork)

Included in v7 and every later version; install it as described above. Put your own unzipped `.nes` files, up to 4 MB each, on the flash drive.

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

## Sega Master System, Game Gear and SG-1000 support (this fork)

Included in v8 and every later version; install it as described above. Put your own unzipped `.sms`, `.gg` or `.sg` files, up to 4 MB each, on the flash drive.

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

Game Gear picture sizes (v9 and later) are whole multiples of its 160x144 screen. To choose your own, put a file named `gg_size.txt` in the top folder of the flash drive with two numbers from 1 to 5, the size for 16:9 and then 4:3. The default is `5 3`.

| Number | Picture size |
|---|---|
| 1 | 160x144 |
| 2 | 320x288 |
| 3 | 480x432 (4:3 default) |
| 4 | 640x576 |
| 5 | 800x720 (16:9 default) |

For example, `5 4` gives 800x720 in 16:9 and 640x576 in 4:3. The file is read each time a Game Gear game starts and does not affect other games.

The emulator is [Genesis Plus GX](https://github.com/libretro/Genesis-Plus-GX) with an added display and controller layer. Its license does not allow selling it or using it commercially, and that applies to v8 and every later version of the patcher too, because the emulator is inside them. The source and license are in `sega-core-src`.

## Doom edition (this fork)

`patch_atari_usb_menu_doom_v10.py` is a separate patcher. It plays 2600 and 7800 games, cartridges, and Doom games (`.wad`) from the USB menu. **It does not include Lynx, NES or Sega games.**

No games are included. Use your own WAD files, up to 512 MB each. The free game [Freedoom](https://freedoom.github.io) also works, tested in emulation.

To install, follow the steps at the top, but use the stock, unpatched firmware file and run:

`python3 patch_atari_usb_menu_doom_v10.py Atari_Firmware.img patched.img`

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
