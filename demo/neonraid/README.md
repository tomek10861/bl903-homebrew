# NEON RAID: a shooter for the BL-903

**English** | [Polski](README.pl.md)

![NEON RAID on the console](../../docs/images/console-neon-raid.jpg)

Sparksome's own fixed shooter (enemy waves in formation, diving, a boss) in the neon style of the [SPARKSOME](../sparksome/README.md) demo. It is not a copy of any existing game: the enemies, ships, boss, sounds and music were made for this project. On the console the game runs as a "guest" of the original BIG EATER code, which initialises the hardware (see [sdk/README.md](../../sdk/README.md)). The platform layer (LCD, DAC, interrupts, pad, return to menu) is shared with the demos and lives in `sdk/`.

## Gameplay

- **Waves.** Enemies fly in along arcs from the upper corners (Bézier curves) and form a swaying formation. Every so often one dives at the player, shoots halfway, leaves at the bottom and rejoins from the top. Shooting an enemy in flight gives double points.
- **Enemies:**

  | Enemy | Colour | Hits | Points | Behaviour |
  |---|---|---|---|---|
  | scout | cyan | 1 | 100 | fast dive |
  | saucer | magenta | 2 | 150 | normal dive |
  | rotor | orange | 2 | 200 | zigzag dive |
  | cruiser | lime | 4 | 300 | fires pairs, and triples in flight |

- **Difficulty.** With each wave enemies dive and shoot more often, and their shots fly faster. The formation has 7 columns from wave 4 and 8 from wave 8. From wave 11 enemies take one more hit.
- **Boss** (every 5 waves), a mothership with a health bar:
  - fires three-shot volleys alternately from two cannons;
  - releases a ring of shots every few seconds;
  - below half health it fires more often and sends scouts.

  The music switches to a separate section. Destroying the boss gives a series of explosions, a bonus of 5000 × boss level and a shower of pickups.
- **Pickups** dropped by enemies:
  - **P** raises the weapon level, from 1 to 5 (single, double, triple fan, quadruple, five-way fan);
  - **B** is an extra bomb;
  - a **star** gives 250 points.
- **Losing a life** costs one weapon level. You start with 3 lives and 2 bombs. Every 20,000 points gives an extra life. After respawning you have a 4 s shield.
- **The bomb** is an expanding neon ring around the player. It removes enemy shots and deals 3 damage to enemies and 20 to the boss.
- **The high score** is kept only in RAM. The game writes nothing to flash, so the score is lost at power-off.

## Controls

| Button (emulator key) | Action |
|---|---|
| d-pad (arrows) | move in the lower part of the screen |
| A (Z) | fire (hold) |
| B (X) | bomb |
| START (Enter) | start, pause |
| SELECT+START or F1 (pin 41) | return to the console menu |

The console has no SELECT button, so these functions are unconfirmed on hardware (see [docs/HARDWARE.md](../../docs/HARDWARE.md)).

On the title screen the game plays itself: a simple autopilot dodges shots and lines up with the nearest enemy. Sound effects are muted then, and points and pickups do not count.

## Graphics and sound

- **Screen and background.** 320×240 RGB565 with double buffering, 30 fps. The background is a scrolling grid and three layers of stars.
- **Sprites** are drawn once at start with neon lines (glow plus a bright core, additive blending) into a shared atlas. During play they are only copied, which is much cheaper than drawing lines every frame. The animated frames cover the rotor's spin, the scout's flames, the saucer's lights and the tilt of the player's ship. The player's fighter has the same outline as in the demo.
- **Explosions** are sparks (short fading streaks) and expanding rings.
- **Music** is a MOD module from `tools/mkmusic.py`, based on samples and functions from `../sparksome/tools/makemod.py`: E minor, 100 ms per row, with a gentle pad-only intro. The main loop uses patterns 2–5 and the boss section patterns 6–7. The game switches between them with `micromod_set_position()`.
- **Sound effects** are synthesised at start: shot, hit, explosion, big explosion, pickup and bomb. Five voices are mixed in the DAC interrupt after micromod. The shot has its own voice so that it does not cut off explosions.

**Safety (photosensitivity).** The game has no full-screen flashes, strobing or blinking. Screens (title, game, game over) change through a fade (16 steps, about 0.5 s). The respawn shield is a calmly pulsing ring instead of a blinking ship. PRESS START pulses gently with a period of about 2.8 s. We measured 400 consecutive frames covering start, the transition from title to game, a boss and two bombs. Average brightness changed by at most 1.6% per frame (4.0/255). A clear change (over 10%) covered at most 7.6% of the screen. These are emulator measurements, not a medical assessment.

## Building and running

```bash
./play.sh neonraid                  # emulator, no dump or compiler needed
make -C demo/neonraid               # your own build: build/neonraid.img
tools/build_dump.sh xmas            # console image: the game is in position 003
```

Test build: `make -C demo/neonraid clean all EXTRA="-DSTART_WAVE=5 -DTEST_GOD"` (starts at the boss, invincible).

The menu thumbnail is the game screenshot `assets/screenshot.bmp`, scaled down by the `--thumb-bmp` option. The original `dump/` is not modified.

## Files

| File | Contents |
|---|---|
| `game.c` | the whole game: sound, sprites, wave logic, boss, player, autopilot, screens, small Sparksome logo on the bottom bar |
| `tools/mkmusic.py` | MOD music module (positions `MAIN_POS` = 2, `BOSS_POS` = 6) |
| `tools/mksin.py` | sine table |
| `assets/screenshot.bmp` | emulator screenshot used as the thumbnail |
| `Makefile` | build |

The platform layer is in `../../sdk`. Micromod, font8x8 and the SVG logo come from `../sparksome`.

## What was checked (emulator only)

- **Title screen with autopilot:** 258 s of play, including several full games that returned to the title. The emulator ran about 1.4 times faster than real time.
- **Game with scripted input:** waves 1–3, pickups, losing lives, GAME OVER, new high score and return to the title.
- **Boss** (test build): entry, attacks, health bar, destruction and wave 6.
- **Menu on the new dump** (tested in a working version of the emulator): start, return to the menu and start again.

Results on the real console are in [docs/REVISIONS.md](../../docs/REVISIONS.md).
