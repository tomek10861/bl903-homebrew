# SDK: a platform for your own BL-903 programs

**English** | [Polski](README.pl.md)

A small SDK of our own for writing programs in C. It provides video, sound, pad, timer and return to the menu. It contains no Taixin SDK code. The same program can be built in two ways:

- `make` gives `build/<name>.img` for the emulator: our own startup (`boot.S`) and the program, no console code;
- `make console` gives `build/<name>.bin` for the console: the original game BIG EATER from your dump initialises the hardware.

## API (`platform.h`)

| Function | Purpose |
|---|---|
| `platform_init(cb)` | takes over LCD and DAC; `cb(buffer, count)` fills PCM16 mono samples |
| `lcd_present(frame)` | sends a 320×240 RGB565 frame |
| `pad_read()` | bits `PAD_A`, `PAD_B`, `PAD_SELECT`, `PAD_START`, `PAD_UP`, `PAD_DOWN`, `PAD_LEFT`, `PAD_RIGHT` |
| `menu_button()` | menu button (PC9) |
| `ms`, `idle_until(t)` | time in ms, and waiting |
| `dac_rate()` | DAC rate set by the host (8 kHz) |
| `exit_to_menu()` | return to the console menu |

New program: copy `demo/xmas/Makefile`, set `NAME` and `OBJS_EXTRA`, include `../../sdk/host.mk`. In `main()` prepare your data, call `platform_init()`, then loop over `lcd_present()` and `idle_until()`.

## Why it works this way

The first versions of the SPARKSOME demo and NEON RAID were standalone images at `0x38000000`, without the hardware initialisation done by the SDK. They worked in the emulator, but both gave a black screen on the real console (the menu, original games and thumbnails worked). The emulator does not model clocks, pinmux, panel initialisation or the backlight, so it did not reveal the error.

## How it works on the console

The program image has two parts:

1. **Host:** the original, otherwise unmodified `code_BIG EATER.bin` (185616 B, SHA-256 `a89357655e4377bd4e29df8609fce074aee3c0ca829a1a8071559cb349aca1fe`). Its SDK code does the full initialisation: clocks, pins, panel, backlight, DAC.
2. **Guest:** our program, linked at `0x3802D800`. `tools/make_host_image.py` appends it after the host.

One instruction in the host is changed. In the game loop, at `0x380095A8`, the call `bsr 0x38017048` (send a frame to the LCD) becomes `bsr hook_entry`.

`hook_entry` (`start.S`):

- until the host enables the DAC (bit 0 of register `0x40008000`), it clears the host's frame to black and passes it to the original send function, so BIG EATER graphics are not visible;
- once the DAC is on (after `HOOK_MIN` = 3 calls at the earliest, `HOOK_MAX` = 400 at the latest), it takes control:
  - disables interrupts and clears the VIC;
  - sets VBR to our vectors and SP to `0x2003F000`;
  - clears `.bss` and calls `main`.

In the emulator the takeover happens about 1 s after the program starts. The screen is black during that time.

After the takeover `platform.c` uses the same sequences as the SDK. They were read from the MMIO trace of BIG EATER (`U7_MMIO_TRACE`):

- **LCD:** panel command `0x2C` through CON1/LCD_CMD; OSD0 CFG/WIN/ADR/WLEN; toggle of LCDCON bit 6; start with CON1 bit 20. The frame being sent lives in SRAM (`0x20010000`), not in cached PSRAM.
- **DAC:** `DMA_CTRL` thresholds as in the SDK (unit of 64 samples), interrupt 17 handling half and full buffer, buffer in SRAM (`0x20036000`). The sample rate is read from the CLOCK register set by the host (BIG EATER: 8 kHz).
- **Time:** CORET (interrupt 25) every 1 ms. The idle loop is a busy wait without `wait`, as in the SDK. `platform_tick_start()` starts the tick from `start.S`, before `main`.
- **Watchdog:** the host enables the watchdog at start (BIG EATER `0x3800f740`: keys `0xDDDD`, `0xAA55`, `0x5555`, divider 4, `0xCCCC`). It feeds it with key `0xAAAA` at `0x40015004` in the system tick interrupt (`0x3801a5b2`). We do the same at takeover and in every CORET interrupt.
- **Return to menu:** clear the path in DFPA and reset through CHR `0xABCD`.

## Memory map

| Range | Contents |
|---|---|
| `0x38000000–0x3802D50F` | BIG EATER host (code and data) |
| `0x3802D800–0x38063D0F` | guest. A test with `0xA5` fill (`U7_PSRAM_FILL`) showed that the host does not write to this range before or after the takeover. |
| `0x20010000` | LCD frame in SRAM (153600 B) |
| `0x20036000` | audio buffer in SRAM |
| `0x20037000–0x2003F000` | guest stack |

`make_host_image.py` rejects a guest that does not fit below `0x38063D10`.

## Resource file

At start the host loads its resource file (`BIG EATER.bin` in the RESOURCE directory). The slot that receives our program must therefore have a copy of it. The `--resource-from "BIG EATER"` option of `tools/make_custom_dump.py` does this, and `tools/build_dump.sh` uses it.

## Files

| File | Description |
|---|---|
| `boot.S` | standalone startup for the emulator |
| `start.S` | vectors, `hook_entry`, takeover, interrupt handling, `SPKIDLE` marker for the emulator's HLE |
| `platform.c`, `platform.h` | LCD, DAC, CORET, NES pad, menu button, return to menu |
| `hw.h` | register addresses |
| `link.ld` | guest at `0x3802D800` |
| `host.mk` | shared make rules (guest → `.raw` → image with the host) |

## Reproducing the errors in the emulator (strict mode)

The normal emulator does not model the panel or the watchdog, so it showed neither the black screen nor the reset. `U7_STRICT_HW=1` adds two behaviours. Both are a **simulation** based on traces of the original games, not hardware measurements:

- after reset the panel sleeps with its display off; frames are visible only after commands `0x11` (Sleep Out) and `0x29` (Display ON);
- after key `0xCCCC`, not feeding the watchdog for longer than `U7_WDT_MS` (100 ms by default) resets the chip. The real limit is unknown.

The models were calibrated on traces of the original programs in a working version of the emulator that we do not publish. The `.img` files do not wake the panel or enable the watchdog, so they show a black screen in strict mode. This is expected.

Results of each version on the real console are in [docs/REVISIONS.md](../docs/REVISIONS.md).

## Pad: read as in BIG EATER

> **Note:** this routine most likely reads an external NES-style pad, not the console's own buttons (hypothesis, reasons in [docs/HARDWARE.md](../docs/HARDWARE.md)). If so, the delay fix will not repair the buttons and `pad_read()` will have to be rewritten for other pins.

Version v2 clocked the pad register without any delays. The original routine (`0x380044b0`, delay `0x38015814`) works like this:

1. latch PA11 = 1, 10 µs, latch = 0, 10 µs;
2. eight times: read PA8 (pad 1) and PA9 (pad 2), clock PA10 = 1, 10 µs, clock = 0, 10 µs;
3. a reading of `0xFF` (everything pressed) means no pad.

`pad_read()` in `platform.c` now does the same. The MMIO trace in the emulator shows about 2430 cycles between edges, that is 10.1 µs at 240 MHz. Additional safeguards:

- a reading with up+down or left+right is rejected;
- returning to the menu requires holding for about 1 s;
- while a button is pressed, 9 small squares appear in the lower left corner: A, B, SELECT, START, up, down, left, right, menu button (PC9). A lit square is a button that was read.

## What is not known (hardware)

- Whether `pad_read()` reads the right pins on this board.
- Whether the missing delays were the only cause of the returns to the menu. The emulator does not model pad timing, so it does not reproduce this error. The fix has not been confirmed on the console.
- What the real watchdog limit is (the model assumes 100 ms; our programs pass at 20 ms).
- Whether the DAC rate from the CLOCK register gives the right music tempo.
