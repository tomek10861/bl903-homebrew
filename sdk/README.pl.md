# SDK do pisania programów na BL-903

[English](README.md) | **Polski**

Niewielkie SDK w C, napisane od zera, bez kodu Taixin. Obsługuje obraz, dźwięk, przyciski, zegar i powrót do menu. Ten sam program budujesz na dwa sposoby:

- `make` daje `build/<nazwa>.img` dla emulatora: własny start (`boot.S`) i program, bez kodu konsoli;
- `make console` daje `build/<nazwa>.bin` na konsolę: inicjalizację sprzętu wykonuje oryginalna gra BIG EATER z Twojego dumpu.

## API (`platform.h`)

| Funkcja | Działanie |
|---|---|
| `platform_init(cb)` | przejęcie LCD i DAC; `cb(bufor, liczba)` wypełnia próbki PCM16 mono |
| `lcd_present(klatka)` | wysłanie klatki 320×240 RGB565 |
| `pad_read()` | bity `PAD_A`, `PAD_B`, `PAD_SELECT`, `PAD_START`, `PAD_UP`, `PAD_DOWN`, `PAD_LEFT`, `PAD_RIGHT` |
| `menu_button()` | przycisk menu (PC9) |
| `ms`, `idle_until(t)` | czas w ms i czekanie |
| `dac_rate()` | częstotliwość DAC ustawiona przez gospodarza (8 kHz) |
| `exit_to_menu()` | powrót do menu konsoli |

Nowy program: skopiuj `demo/xmas/Makefile`, ustaw `NAME` i `OBJS_EXTRA`, dołącz `../../sdk/host.mk`. W `main()` przygotuj dane, wywołaj `platform_init()` i w pętli `lcd_present()` oraz `idle_until()`.

## Po co ten trik z BIG EATER

Pierwsze wersje dema SPARKSOME i gry NEON RAID startowały samodzielnie spod `0x38000000`, bez uruchamiania sprzętu. W emulatorze działały, a na konsoli był czarny ekran, choć menu i oryginalne gry chodziły normalnie. Emulator nie odtwarza zegarów, konfiguracji pinów, startu ekranu ani podświetlenia, więc niczego nie wykrył.

## Jak to działa na konsoli

Obraz programu składa się z dwóch części:

1. **Gospodarz:** oryginalny, niezmieniony `code_BIG EATER.bin` (185616 B, SHA-256 `a89357655e4377bd4e29df8609fce074aee3c0ca829a1a8071559cb349aca1fe`). Jego kod SDK robi pełną inicjalizację: zegary, piny, panel, podświetlenie, DAC.
2. **Gość:** nasz program, linkowany pod `0x3802D800`. Skrypt `tools/make_host_image.py` dokleja go za gospodarzem.

W gospodarzu zmieniona jest jedna instrukcja. W pętli gry, pod `0x380095A8`, wywołanie `bsr 0x38017048` (wysłanie klatki na LCD) zostaje zamienione na `bsr hook_entry`.

`hook_entry` (`start.S`):

- dopóki gospodarz nie włączy DAC (bit 0 rejestru `0x40008000`), czyści jego klatkę na czarno i przekazuje ją do oryginalnej funkcji wysyłania. Dzięki temu nie widać grafiki BIG EATER;
- gdy DAC jest włączony (najwcześniej po `HOOK_MIN` = 3 wywołaniach, najpóźniej po `HOOK_MAX` = 400), przejmuje sterowanie:
  - wyłącza przerwania i czyści VIC;
  - ustawia VBR na nasze wektory, a SP na `0x2003F000`;
  - zeruje `.bss` i wywołuje `main`.

W emulatorze przejęcie następuje ok. 1 s po starcie programu. Przez ten czas ekran jest czarny.

Po przejęciu `platform.c` używa tych samych sekwencji co SDK. Odczytano je ze śladu MMIO BIG EATER (`U7_MMIO_TRACE`):

- **LCD:** komenda panelu `0x2C` przez CON1/LCD_CMD; OSD0 CFG/WIN/ADR/WLEN; przełączenie bitu 6 LCDCON; start bitem 20 CON1. Ramka do wysłania leży w SRAM (`0x20010000`), nie w PSRAM z cache.
- **DAC:** progi w `DMA_CTRL` jak w SDK (jednostka 64 próbki), przerwanie 17 z obsługą połowy i pełnego bufora, bufor w SRAM (`0x20036000`). Częstotliwość próbkowania odczytujemy z rejestru CLOCK ustawionego przez gospodarza (BIG EATER: 8 kHz).
- **Czas:** CORET (przerwanie 25) co 1 ms. Pętla bezczynności to aktywne czekanie, bez `wait`, jak w SDK. Takt startuje `platform_tick_start()` z `start.S` jeszcze przed `main`.
- **Watchdog:** gospodarz włącza watchdog przy starcie (BIG EATER `0x3800f740`: klucze `0xDDDD`, `0xAA55`, `0x5555`, dzielnik 4, `0xCCCC`). Karmi go kluczem `0xAAAA` pod `0x40015004` w przerwaniu taktu systemu (`0x3801a5b2`). Robimy to samo: przy przejęciu i w każdym przerwaniu CORET.
- **Wyjście do menu:** wyczyszczenie ścieżki w DFPA i reset przez CHR `0xABCD`.

## Mapa pamięci

| Zakres | Zawartość |
|---|---|
| `0x38000000–0x3802D50F` | gospodarz BIG EATER (kod i dane) |
| `0x3802D800–0x38063D0F` | gość. Test wypełnienia `0xA5` (`U7_PSRAM_FILL`) pokazał, że gospodarz nie pisze w tym zakresie ani przed przejęciem, ani po nim. |
| `0x20010000` | ramka LCD w SRAM (153600 B) |
| `0x20036000` | bufor audio w SRAM |
| `0x20037000–0x2003F000` | stos gościa |

`make_host_image.py` odrzuca gościa, który nie mieści się poniżej `0x38063D10`.

## Plik zasobów

Gospodarz przy starcie wczytuje swój plik zasobów (`BIG EATER.bin` w katalogu RESOURCE). Dlatego slot, w który wkładamy program, musi mieć kopię tego pliku. W `tools/make_custom_dump.py` służy do tego opcja `--resource-from "BIG EATER"`, a `tools/build_dump.sh` dodaje ją sam.

## Pliki

| Plik | Opis |
|---|---|
| `boot.S` | samodzielny start dla emulatora |
| `start.S` | wektory, `hook_entry`, przejęcie, obsługa przerwań, znacznik `SPKIDLE` dla HLE emulatora |
| `platform.c`, `platform.h` | LCD, DAC, CORET, pad NES, przycisk menu, wyjście do menu |
| `hw.h` | adresy rejestrów |
| `link.ld` | gość pod `0x3802D800` |
| `host.mk` | wspólne reguły make (gość → `.raw` → obraz z gospodarzem) |

## Odtworzenie błędów w emulatorze (tryb ścisły)

Zwykły emulator nie modeluje panelu ani watchdoga, więc nie pokazał ani czarnego ekranu, ani resetu. Tryb `U7_STRICT_HW=1` dodaje dwa zachowania. Oba to **symulacja** oparta na śladach oryginalnych gier, nie pomiar sprzętu:

- panel po resecie śpi i ma wyłączony obraz; klatki są widoczne dopiero po komendach `0x11` (Sleep Out) i `0x29` (Display ON);
- po kluczu `0xCCCC` brak karmienia watchdoga dłużej niż `U7_WDT_MS` (domyślnie 100 ms) resetuje układ. Prawdziwy limit nie jest znany.

Modele skalibrowano na śladach oryginalnych programów w wersji roboczej emulatora, której nie publikujemy. Obrazy `.img` nie budzą panelu i nie włączają watchdoga, więc w trybie ścisłym pokazują czarny ekran. To oczekiwane.

Wyniki kolejnych wersji na fizycznej konsoli są w [docs/REVISIONS.pl.md](../docs/REVISIONS.pl.md).

## Pad: odczyt jak w BIG EATER

> **Uwaga:** ta procedura najpewniej czyta zewnętrzny pad w stylu NES, a nie przyciski samej konsoli (hipoteza, uzasadnienie w [docs/HARDWARE.pl.md](../docs/HARDWARE.pl.md)). Jeśli tak jest, poprawka opóźnień nie naprawi przycisków i `pad_read()` trzeba będzie napisać dla innych nóżek.

Wersja v2 taktowała rejestr pada bez żadnych opóźnień. Procedura oryginału (`0x380044b0`, opóźnienie `0x38015814`) wygląda tak:

1. zatrzask PA11 = 1, 10 µs, zatrzask = 0, 10 µs;
2. osiem razy: odczyt PA8 (pad 1) i PA9 (pad 2), zegar PA10 = 1, 10 µs, zegar = 0, 10 µs;
3. odczyt `0xFF` (wszystko wciśnięte) oznacza brak pada.

`pad_read()` w `platform.c` robi teraz to samo. Ślad MMIO w emulatorze pokazuje ok. 2430 cykli między zboczami, czyli 10,1 µs przy 240 MHz. Dodatkowe zabezpieczenia:

- odczyt góra+dół albo lewo+prawo jest odrzucany;
- wyjście do menu wymaga ok. 1 s trzymania;
- przy wciśniętym przycisku w lewym dolnym rogu widać 9 kwadracików: A, B, SELECT, START, góra, dół, lewo, prawo, przycisk menu (PC9). Zapalony kwadracik to odczytany przycisk.

## Czego jeszcze nie wiemy

- Czy `pad_read()` czyta właściwe nóżki na tej płytce.
- Czy brak opóźnień był jedyną przyczyną wychodzenia do menu. Emulator nie modeluje czasów pada, więc nie odtwarza tego błędu. Poprawka nie została potwierdzona na konsoli.
- Jaki jest prawdziwy limit watchdoga (model zakłada 100 ms; nasze programy przechodzą przy 20 ms).
- Czy częstotliwość DAC z rejestru CLOCK daje właściwe tempo muzyki.
