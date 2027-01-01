# Lost Kingdoms for PC

An unofficial fan project that runs **Lost Kingdoms** (GameCube, 2002) as a Windows program. The
game's own code is recompiled for the PC, so there is no emulator involved.

**You need your own copy of the game: the US version, GRNE52.** No disc, art, music, models or
levels are in this repository or its releases. Please don't ask for the game or share it here.

## What it adds

| | |
|---|---|
| Picture | 16:9, higher resolutions, anti-aliasing, windowed, borderless and full screen |
| Mouse camera | Turn the camera with the mouse |
| Free camera | Fly around the levels, past where the game lets you go |
| Characters | The four outfits of the two-player mode for Katia |
| Custom cards and characters | Made with [Lost Kingdoms Creator](https://github.com/HallowSL/Lost-Kingdoms-Creator) |
| Controls | Keyboard, mouse and controller, all changeable |

All of it is under PC Settings in the game's own Options menu, or F1.

## Playing

1. Download the zip from [Releases](../../releases) and unzip it somewhere you can write to.
2. Run `lostkingdoms1.exe`.
3. If it doesn't find your game by itself, it asks for it. Choose an `.iso`, `.gcm` or `.ciso`
   image, or `sys/main.dol` of an extracted disc. RVZ, WIA and GCZ need converting to ISO first,
   which Dolphin can do.

It needs 64-bit Windows 10 or 11 and OpenGL 4 graphics drivers. The program isn't signed, so
Windows may warn about an unknown publisher.

| Key | |
|---|---|
| W A S D or arrows | Move |
| Mouse | Turn the camera |
| Space or left click | A |
| Shift or right click | B |
| E | X |
| Q | Y |
| Tab or middle click | Z |
| F, R | L, R |
| Enter | Start |
| F1 | Settings |
| F2 | Free camera, in a level |
| Alt+Enter | Full screen |

The memory card, settings and a log are kept in `saves`, next to the program. If something goes
wrong, please attach `saves/log.txt` to an issue.

## Custom cards and characters

[Lost Kingdoms Creator](https://github.com/HallowSL/Lost-Kingdoms-Creator) makes them and puts them in. Files from
other people, `.lkcard` and `.lkchar`, go in a folder called `mods` next to `lostkingdoms1.exe`.

- **Cards:** you're given copies the first time you play with them. Put them in a deck as usual.
- **Characters:** press F1, open **Game**, and choose one under **Play as**. It changes at once, in
  levels, battles, shops and the story's scenes.
- While custom cards are in, your game is saved in `saves/custom`, starting from a copy of your own
  saves. Take the cards out and you're back to your own.
- `mods/log.txt` says what was loaded, and what wasn't and why.

## Building

The build translates the program on **your** disc into C and compiles that, so it needs the disc
as well. What it makes from the game stays in the build folder, which git ignores.

For Windows, on Linux or in WSL (tested on Ubuntu 24.04):

```sh
sudo apt install build-essential cmake ninja-build python3 curl g++-mingw-w64-x86-64-posix
./build-windows.sh "/path/to/Lost Kingdoms.iso"
```

For Linux:

```sh
sudo apt install build-essential cmake ninja-build python3 libsdl2-dev
cmake -S . -B build -G Ninja -DGAME_ISO="/path/to/Lost Kingdoms.iso"
cmake --build build --target lostkingdoms1
build/lostkingdoms1 "/path/to/Lost Kingdoms.iso"
```

`GAME_ISO` can be an `.iso`, a `.ciso` or the folder of an extracted disc. On Linux there is no
file picker: give the disc on the command line or put it in a `rom` folder.

## What is where

| | |
|---|---|
| `src/glue.cpp` | The mouse camera, the Options row, the characters and other changes to the game |
| `src/cull.h`, `src/freecam.h` | Drawing what 16:9 and a free camera can see; the free camera |
| `src/custom.h`, `src/person.h` | Custom cards; who the player is seen as, and swapping their model as it's drawn |
| `kit/` | Reading and writing the game's formats, shared with the creator |
| `src/disc.cpp` | Finding, checking and asking for the player's disc |
| `recomp/patches.txt` | The places where the game's own code is changed or calls ours |
| `analysis/symbols.txt` | Where the game's functions begin and end |
| `gcn-recomp/` | The recompiler and runtime, changed for this project |

The settings and the window are in `gcn-recomp/runtime` (`settings.cpp`, `host_ui.cpp`).

## Credits and licences

Built on [gcn-recomp](https://github.com/ethannicholas/gcn-recomp) by Ethan Nicholas, under the
MIT licence in `gcn-recomp/LICENSE`. The first commit has it as published; the next has the
changes. The Windows program also contains SDL2, a DejaVu font and others: see `LICENSES.txt`.

Lost Kingdoms was made by FromSoftware. All rights to it belong to its owners, who have nothing to do
with this project.
