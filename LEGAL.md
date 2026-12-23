# Licences and third-party material

**English** | [Polski](LEGAL.pl.md)

## Project licence

Our own code and documentation: **GNU GPL version 3 or later** (`LICENSE`). The emulator uses the instruction table from GNU binutils, which is GPLv3+, so it needs a compatible licence. For simplicity the whole project uses the same one.

## Third-party components in this repository

| Component | Location | Licence |
|---|---|---|
| C-SKY instruction table from GNU binutils | `emu/ref/csky-opc.h`, `emu/inc/opcode/csky.h` | GPL-3.0-or-later, Free Software Foundation |
| micromod, Martin Cameron | `demo/sparksome/third_party/micromod` | BSD-3-Clause (`licence.txt`); variable `micromod_trigger_mask` added |
| font8x8, Daniel Hepper | `demo/sparksome/third_party/font8x8` | public domain |
| "Jingle Bells" melody, J. L. Pierpont, 1857 | `demo/xmas/tools/makejingle.py` | public domain; arrangement and samples are ours |

**The Sparksome logo and name** (`demo/sparksome/assets/sparksome_logo.svg` and the screenshots) are not covered by the GPL. Use your own logo in derived versions.

**Photos and diagrams** in `docs/images/` are our own, under the project licence (excluding logos and trademarks visible in them).

## What is not here

| Material | Where to get it |
|---|---|
| flash dump, menu, games, console graphics and sounds | read them from your own console |
| ready-made flash images with our programs (they contain the original firmware and games) | build locally from your own dump |
| `demo/*/build/*.bin` files from `make console` (they contain BIG EATER code) | as above |
| Taixin TXW81x SDK and TXW818 datasheet | the manufacturer's website |
| photos of the box (the vendor's artwork and game screenshots) | not published |
| firmware disassembly and data from the encryption analysis | not published |

`.gitignore` blocks the usual extensions of these files. Do not add them with `git add -f` or in Releases.

## Prebuilt images `demo/prebuilt/*.img`

They contain only code from this repository (`sdk/`, `demo/`, micromod, font8x8) and possibly libgcc helper functions, covered by the GCC Runtime Library Exception. You can reproduce them with `make -C demo/<name>`.

## Key check in the original programs

The original menu and games check a key tied to the console's flash chip. This project does not contain the key, does not skip the check and does not describe how to bypass it. That is why the emulator does not support the original games. Please do not submit changes that add this.

## Notes

- The documentation describes addresses, registers and hardware behaviour established during analysis. It contains no listings of the manufacturer's code.
- Product and game names belong to their owners and are used only for identification.
- This file is not legal advice.
