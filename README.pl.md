# BL-903 homebrew

[English](README.md) | **Polski**

W sklepach **Action** można kupić małą konsolkę „Retro 32-bit” ze 100 grami. To repo pozwala pisać na nią własne programy. Jest tu proste SDK, emulator na komputer, dwa dema, gra i programator do pamięci.

![NEON RAID na prawdziwej konsoli](docs/images/console-neon-raid.jpg)

Dema i grę odpalisz w emulatorze od razu, konsola nie jest do tego potrzebna.

## Szybki start (macOS i Linux)

Zainstaluj SDL2 i kompilator C (na macOS: `xcode-select --install`):

| System | Polecenie |
|---|---|
| macOS (Homebrew) | `brew install sdl2` |
| Debian, Ubuntu | `sudo apt install build-essential libsdl2-dev` |
| Fedora | `sudo dnf install gcc make SDL2-devel` |
| Arch | `sudo pacman -S base-devel sdl2` |

Potem wystarczy:

```bash
./play.sh              # świąteczne demo
./play.sh neonraid     # gra NEON RAID
./play.sh sparksome    # kosmiczne demo
```

| Klawisz | Co robi |
|---|---|
| strzałki | krzyżak |
| Z, X | A, B |
| Enter, spacja | START, SELECT |
| P | pauza |
| F5, F8 | zapis i odczyt stanu |
| F11, F12 | pełny ekran, zrzut ekranu |
| F1 albo spacja + Enter (przytrzymaj sekundę) | wyjście z programu |
| Esc | zamknięcie emulatora |

Emulator przetestowany na macOS (Apple silicon), Debianie 12 (ARM64) i Ubuntu 24.04 (x86-64). Na Linuksie testy szły w kontenerach, z wirtualnym ekranem i bez głośnika. Poleceń dla Fedory i Arch nikt jeszcze nie sprawdził.

## Która to konsola

| | |
|---|---|
| sklep i marka | Action, marka Connect, nr art. 322617 |
| na pudełku | 100 gier, ekran 2,8", 4 baterie AAA |
| płytka | **BL-903-16B V2.0**, napis jest obok przycisków A i B |
| procesor | najpewniej Taixin TXW818 (C-SKY CK803, 240 MHz) |

Opis dotyczy sztuki z partii 05/2026. W innej partii pod tym samym numerem może siedzieć inna płytka, więc zanim chwycisz za lutownicę, porównaj swoją ze [zdjęciami](docs/HARDWARE.pl.md).

## Co gdzie leży

| Katalog | Co w nim jest |
|---|---|
| [`sdk/`](sdk/README.pl.md) | SDK: obraz, dźwięk, przyciski, zegar, powrót do menu |
| [`demo/xmas/`](demo/xmas/README.pl.md) | świąteczne demo z „Jingle Bells” |
| [`demo/sparksome/`](demo/sparksome/README.pl.md) | kosmiczne demo |
| [`demo/neonraid/`](demo/neonraid/README.pl.md) | strzelanka NEON RAID |
| `demo/prebuilt/` | gotowe programy dla emulatora |
| `emu/` | emulator (C, SDL2) |
| [`tools/esp_prog/`](tools/esp_prog/README.pl.md) | programator pamięci i terminal UART na ESP8266 |
| `tools/`, `analysis/tools/` | testy i skrypty do składania obrazu na konsolę |
| [`docs/HARDWARE.pl.md`](docs/HARDWARE.pl.md) | płytka, podłączenie pamięci, mapa pamięci, UART |
| [`docs/REVISIONS.pl.md`](docs/REVISIONS.pl.md) | wersje sprzętu, firmware i naszych obrazów |
| [`LEGAL.pl.md`](LEGAL.pl.md) | licencje |

## Co już działa

- W emulatorze: oba dema i gra.
- Na konsoli: kosmiczne demo i ekran tytułowy NEON RAID uruchamiają się, ale każdy przycisk wyrzuca do menu.
- Jest próba poprawki przycisków (v4), ale jej działania na konsoli jeszcze nie potwierdzono.

## Piszesz własny program?

Zacznij od [`sdk/README.pl.md`](sdk/README.pl.md) i skopiuj `demo/xmas/Makefile`. Potrzebujesz kompilatora `csky-elf-gcc`, który zbuduje `tools/build_toolchain.sh` (na razie sprawdzony tylko na macOS).

```bash
make -C demo/xmas      # powstaje build/xmas.img, a play.sh sam go użyje
tools/test_demos.sh    # szybki test bez okna
```

Emulator nie udaje wszystkiego, np. czasów odczytu przycisków ani uruchamiania ekranu. To, że program działa na komputerze, nie znaczy jeszcze, że ruszy na konsoli.

## Wgrywanie na konsolę

Pamięć trzeba wylutować, zgrać jej zawartość i wgrać zmieniony obraz. Robisz to na własne ryzyko, bo przy lutowaniu łatwo uszkodzić płytkę.

```bash
cp /ścieżka/do/twojego_dumpu.bin dump/u7_1MHz.bin   # 32 MiB z Twojej konsoli
tools/rebuild_from_dump.sh                          # sprawdza sumę i rozpakowuje dump
tools/build_dump.sh xmas                            # gotowy obraz: runs/xmas/u7_xmas.bin
```

Suma SHA-256 dumpu musi się zgadzać z `dump/u7_1MHz.bin.sha256`. Jeśli jest inna, masz inną wersję firmware albo odczyt się nie udał.

Sprzęt uruchamia oryginalna gra BIG EATER z Twojego dumpu, a dopiero potem startuje nasz program. Dlatego:

- **nie publikuj gotowego obrazu**, bo jest w nim oryginalny firmware;
- nie wgrywaj na konsolę plików `.img`, są tylko dla emulatora.

## A oryginalne gry?

W emulatorze nie działają i tak zostanie. Sprawdzają klucz powiązany z pamięcią konsoli, a emulator ani go nie zna, ani nie omija tej kontroli. Zmian, które by to dodawały, nie przyjmujemy ([dlaczego](LEGAL.pl.md)). W repo nie ma też firmware konsoli, jej gier ani SDK producenta.

## Licencja

Kod jest na GPL-3.0 lub nowszej. Logo Sparksome i rzeczy innych autorów mają własne zasady, opisane w [LEGAL.pl.md](LEGAL.pl.md).

Projekt jest nieoficjalny i nie ma związku z Action, Connect, producentem konsoli ani firmą Taixin.
