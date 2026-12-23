# SPARKSOME XMAS: a Christmas demo for the BL-903

**English** | [Polski](README.pl.md)

A calm demo with the Sparksome logo in a Santa hat, snow and "Jingle Bells" in the background. It runs by itself; the pad only adds effects. On the console it runs as a "guest" of BIG EATER, which initialises the hardware; in the emulator it runs standalone (see [sdk/README.md](../../sdk/README.md)). The space demo is in [demo/sparksome](../sparksome/README.md).

## Scenes (12.8 s each)

1. a Christmas tree with baubles, lights and presents;
2. Santa's sleigh and reindeer over a village;
3. a 3D tree made of lights;
4. a waving snowman;
5. a fireplace, with snow falling outside the window.

## Controls

| Button | Action |
|---|---|
| left, right | previous, next scene |
| up, down | more, less snow |
| A | a present on a parachute |
| B | light colours |
| SELECT | wind |
| START | music on/off |
| SELECT+START or the menu button, about 1 s | return to the console menu |

The console has no SELECT button, so these functions are unconfirmed on hardware (see [docs/HARDWARE.md](../../docs/HARDWARE.md)).

## Running

```bash
./play.sh xmas                      # emulator, no dump or compiler needed
make -C demo/xmas                   # your own build: build/xmas.img
tools/build_dump.sh xmas            # console image from your own dump
```

The dump has the demo in position 001 (replacing ADVENTURE BUNNY) and NEON RAID in position 003 (replacing BIG EATER).

## Viewing safety

The lights change brightness with a period of about 5 s. Within scenes, average screen brightness changes by at most 1.8/255 per frame. A scene change is one fade-out and one fade-in of 0.7 s each. These are emulator measurements, not a medical assessment.

## Sources

- "Jingle Bells" melody: J. L. Pierpont, 1857, public domain. The arrangement and synthetic samples are ours (`tools/makejingle.py`).
- micromod player and font8x8 font: copies and licences in `demo/sparksome/third_party/`.
- The graphics are drawn by code (`demo.c`); the logo comes from `demo/sparksome/assets/`.
