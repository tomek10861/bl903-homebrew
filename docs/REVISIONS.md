# Revisions

**English** | [Polski](REVISIONS.pl.md)

## The unit we examined

| Item | Value | Source |
|---|---|---|
| product | Connect "Retro 32-bit", art. no. 322617, batch 05/2026, sold in Action | box |
| board | BL-903-16B V2.0 | board marking |
| SoC | Taixin, TXW81x family, most likely TXW818 | matching registers, ROM and package; C04L/C08L variant not determined |
| flash (U7) | Macronix 32 MiB, SOP-16, JEDEC `C2 20 19` | read from the chip |
| SDK in firmware | `hgSDK-v2.5.2.7-27685`, built 6 May 2026 | strings in the programs |
| version in menu | `VERSION2` | settings screen |
| version file | `XBL_BL903A100.txt` | file system |
| contents | menu and 100 games | file system |
| board PID | unknown | not read |

SHA-256 of the original dump: `37bd891c5b5d11f1577a6bc52cc1b0c915ea05f50c8addb2aab0e163a6c2cda1` (two independent reads). The project was checked only with this revision. Other boards may have a different panel, pad and addresses.

## Our dumps

The images are not published. The hashes let you recognise what is flashed.

| Version | Date | SHA-256 (start) | Changes | Result on the console |
|---|---|---|---|---|
| v1 | before 2026-12-22 | `f8bcf334` | standalone programs without hardware initialisation | menu and games work; demo and NEON RAID: black screen |
| v2-pre | 2026-12-22 | `4aa840d9` | initialisation through BIG EATER | not flashed; watchdog reset in the emulator |
| v2 | 2026-12-22 | `66a5e181` | watchdog feeding | demo and game title screen work; every button returns to the menu |
| v3 | 2026-12-22 | `550162e2` | pad delays 12/6 µs, exit after 1 s | not flashed; delays shorter than in the original |
| v4 | 2026-12-23 | `3a49bc47` | pad read as in BIG EATER code (10 µs), Christmas demo | flashed and verified in the programmer; not yet confirmed on the console |
