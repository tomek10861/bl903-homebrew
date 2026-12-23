# BL-903-16B V2.0 hardware

**English** | [Polski](HARDWARE.pl.md)

This description comes from dump analysis, emulation traces, board photos and public TXW81x material. Labels: **[F]** established from data, **[H]** hypothesis.

## Board

![BL-903-16B V2.0 board](images/pcb-overview.jpg)

| Label | Part |
|---|---|
| U1 | SoC, QFN package, no readable marking |
| U7 | 32 MiB flash, SOP-16; under it an empty U2 footprint for a smaller package |
| U4 | `8002D` audio amplifier |
| U5 | small chip near the power switch, most likely a regulator [H] |
| Y1 | crystal |
| CN1 | screen ribbon connector |
| SW1, VR | power switch, volume wheel |
| BAT+/BAT−, SPK | batteries, speaker |
| U, D, L, R, A, B, HOME, START | button pads; there is **no SELECT** |

| SoC (U1) | Flash (U7) | Amplifier (U4) |
|---|---|---|
| ![SoC](images/pcb-soc.jpg) | ![Flash](images/pcb-flash.jpg) | ![Amplifier](images/pcb-amplifier.jpg) |

The back of the board has not been photographed.

## Wiring the desoldered flash chip

Connect the chip only after desoldering it, and only to 3.3 V, never 5 V.

| U7 (SOP-16) | Signal | WeMos D1 R1 (ESP8266) | Raspberry Pi 4B, J8 header |
|---|---|---|---|
| 2 | VCC 3.3 V | 3.3V | 17 |
| 10 | GND | GND | 25 |
| 7 | CS# | GPIO4 (D14) | 24 |
| 8 | SO / MISO | GPIO12 (D12) | 21 |
| 15 | SI / MOSI | GPIO13 (D11) | 19 |
| 16 | SCLK | GPIO14 (D13) | 23 |
| 1 and 9 | HOLD#, WP# | each through its own 10 kΩ to 3.3 V | same |

The labels in both diagrams are in Polish; the table above contains the same connections.

![ESP8266 wiring diagram](images/wiring-esp8266.jpg)

The ESP8266 diagram does not show the two 10 kΩ resistors on pins 1 and 9. They are required. Programmer documentation: [tools/esp_prog](../tools/esp_prog/README.md).

![Raspberry Pi wiring diagram](images/wiring-raspberry-pi.jpg)

The Raspberry Pi diagram was made before the chip was read and mentions W25Q128JV. Our console has a **32 MiB Macronix** chip (JEDEC `C2 20 19`). The pins match, but the size and addressing commands differ.

## System

- [F] C-SKY ABIv2 CPU, CK803 class, 240 MHz, 1 ms system tick.
- [F] 272 KB SRAM, at least 4 MB PSRAM, 32 MiB flash.
- [F] 320×240 RGB565 screen, MCU-8080 interface.
- [F] Each game is a standalone program loaded at `0x38000000`. Switching between the menu and a game is a reset.
- [H] Boot code in flash (encrypted, not read) selects and unpacks the program.

## Memory map

| Address | Contents |
|---|---|
| `0x00000000` | Boot ROM |
| `0x18000000` | flash window |
| `0x20000000–0x20043FFF` | SRAM |
| `0x20043800–0x20043BFF` | DFPA block: data passed between the menu and a game |
| `0x38000000` | PSRAM, running program |
| `0x40004000` | UART0 |
| `0x40007000` | LCD controller (IRQ 4) |
| `0x40008000` | DAC with DMA (IRQ 17) |
| `0x40015000` | watchdog |
| `0x40020A00`, `0x40020C00` | GPIOA, GPIOC |
| `0xE000E000` | CORET timer (IRQ 25) and interrupt controller |

Registers used by the SDK are in [`sdk/hw.h`](../sdk/hw.h).

## Flash layout

| Offset | Contents |
|---|---|
| `0x0` | header and encrypted boot code |
| `0x65000` | FAT16, 4096 B sectors |
| `0x66000` / `0x6A000` / `0x6E000` | FAT table / root directory / data |
| `0x1FE000`, `0x1FF000` | settings |

Programs are `code_<NAME>.bin.dfxz` files: 2 bytes of CRC-16/KERMIT of the unpacked data, then an XZ stream. The menu builds the file name from `GameList*.txt`, so the name in the list and the file name must match.

## Pad and buttons

The description below comes from BIG EATER code, not from measurements on the board. NES-style shift register, active low: latch PA11, clock PA10, data PA8 (player 1) and PA9 (player 2). Order: A, B, SELECT, START, up, down, left, right. The original holds each state for 10 µs. The menu button is PC9.

[H] This routine may not serve this console's own buttons at all, but an external pad:

- there is no shift register on the visible side of the board, and the button traces run to the SoC;
- the board has no SELECT, although the routine reads it;
- the program chooses the reading method from the board PID, which we do not know.

Still to be found: which SoC pins serve U, D, L, R, A, B, HOME and START.

## UART

- [F] The original programs send logs through UART0 TX on **PA12**, 921600 8N1.
- [F] According to the TXW818-C0xL datasheet this is chip pin 45, 3.3 V level.
- This was not measured on the board. Check continuity and voltage before connecting. Console TX and a common ground are enough for listening.
- RX is not configured in the programs we checked.

## Emulator assumptions

These are not hardware facts: CHIP_ID, eFuse values, the 100 ms watchdog limit in strict mode, and 1 instruction = 1 cycle.
