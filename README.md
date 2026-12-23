# BL-903 homebrew

**English** | [Polski](README.pl.md)

Unofficial tools for the cheap "Retro 32-bit" handheld with 100 games sold in **Action** stores: a small SDK, an emulator, demos, a game and a flash programmer.

![NEON RAID running on the real console](docs/images/console-neon-raid.jpg)

## Which console is it

| Feature | Value |
|---|---|
| shop and brand | Action, Connect brand, art. no. 322617 (our unit: batch 05/2026) |
| on the box | 100 games, 2.8" screen, 4×AAA batteries |
| board | **BL-903-16B V2.0** (printed near the A and B buttons) |
| chip | most likely Taixin TXW818, C-SKY CK803 at 240 MHz |

Another batch with the same article number may contain a different board. Compare yours with the [photos](docs/HARDWARE.md) before you solder anything.

## What is here

The demos and the game run in the emulator straight after cloning, with no console and no dump. This repository does **not contain** the console firmware, the original games or the vendor SDK. You only need a dump of your own console to build an image for real hardware. The project is not affiliated with Action, Connect, the console manufacturer or Taixin.

| Directory | Contents |
|---|---|
| [`sdk/`](sdk/README.md) | our own SDK: video, sound, pad, timer, return to menu |
| [`demo/xmas/`](demo/xmas/README.md) | Christmas demo with "Jingle Bells" |
| [`demo/sparksome/`](demo/sparksome/README.md) | space demo |
| [`demo/neonraid/`](demo/neonraid/README.md) | the game NEON RAID |
| `demo/prebuilt/` | ready-made demo images for the emulator (our code only) |
| `emu/` | emulator for homebrew programs, macOS and Linux (C, SDL2) |
| [`tools/esp_prog/`](tools/esp_prog/README.md) | ESP8266 SPI programmer and UART terminal |
| `tools/`, `analysis/tools/` | tests, and building a console image from your own dump |
| [`docs/HARDWARE.md`](docs/HARDWARE.md) | board photos, components, memory map, UART |
| [`docs/REVISIONS.md`](docs/REVISIONS.md) | hardware, firmware and dump revisions |
| [`LEGAL.md`](LEGAL.md) | licences, and what is not included |

Comments in the source code and messages printed by the scripts are in Polish.

## Status (2026-12-23)

- Both demos and NEON RAID work in the emulator.
- Version v2 (space demo and NEON RAID) was confirmed to start on the console. In that version every button returned to the menu.
- An attempted button fix (v4) is **not yet confirmed on the console**.

You flash at your own risk. Repeated soldering of the flash chip can damage the board.

## Quick start: emulator (macOS and Linux)

You need a C compiler, `make` and SDL2. On macOS the compiler comes with `xcode-select --install`.

| System | Install |
|---|---|
| macOS (Homebrew) | `brew install sdl2` |
| Debian, Ubuntu | `sudo apt install build-essential libsdl2-dev` |
| Fedora | `sudo dnf install gcc make SDL2-devel` |
| Arch | `sudo pacman -S base-devel sdl2` |

Tested on macOS (Apple silicon), Debian 12 (ARM64) and Ubuntu 24.04 (x86-64). The Linux tests ran in containers with a virtual display and no speaker. The Fedora and Arch commands have not been tested, and neither has building the C-SKY compiler on Linux.

```bash
./play.sh              # Christmas demo
./play.sh neonraid     # game
./play.sh sparksome    # space demo
tools/test_demos.sh    # test without a window
```

Keys: arrows, Z = A, X = B, Enter = START, space = SELECT, P = pause, F5/F8 = save/load state, F11 = full screen, F12 = screenshot, Esc = quit. Holding F1 or space + Enter for about 1 s ends the program.

## Your own program

You need the `csky-elf-gcc` compiler. `tools/build_toolchain.sh` builds it from GNU sources.

```bash
make -C demo/xmas      # build/xmas.img; play.sh uses it instead of the prebuilt one
```

Start with [`sdk/README.md`](sdk/README.md) and copy `demo/xmas/Makefile`.

## What the emulator runs, and what it does not

The emulator executes a program's instructions exactly as written. It contains no code from the console and is meant for programs built with our SDK.

**The original games are not supported.** At start they check a key tied to the console's flash chip. The emulator neither models that key nor skips the check. We do not accept changes in this area (see [LEGAL.md](LEGAL.md)). Want to run something new? Write it with the SDK.

Working in the emulator does not guarantee working on the console: pad timing and screen initialisation, among other things, are not reproduced.

## Console image

```bash
cp /path/to/your_dump.bin dump/u7_1MHz.bin   # 32 MiB, from your own console
tools/rebuild_from_dump.sh                   # checks the hash and unpacks locally
tools/build_dump.sh xmas                     # runs/xmas/u7_xmas.bin
```

On the console, our program starts through the original game BIG EATER from your dump, which initialises the hardware and performs its own checks as usual. The result contains the original firmware, so **do not publish it**. Do not flash the `.img` files to the console: they do not initialise the hardware.

The dump must have the SHA-256 given in `dump/u7_1MHz.bin.sha256`. A different hash means a different firmware revision or a read error.

## Licence

Code: GPL-3.0-or-later. The Sparksome logo and third-party components have their own terms, described in [LEGAL.md](LEGAL.md).
