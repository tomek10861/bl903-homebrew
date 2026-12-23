# SPARKSOME: kosmiczne demo na BL-903

[English](README.md) | **Polski**

Demo w klimacie amigowej demosceny: kosmos, bryły 3D i muzyka z modułu MOD. Leci samo, a przyciskami dorzucasz efekty. Obsługą sprzętu zajmuje się wspólne [SDK](../../sdk/README.pl.md).

## Co zobaczysz

Pięć spokojnych scen, które płynnie zmieniają się co 15,4 s:

- **DEEP SPACE**: mgławica przewijana w poziomie i gwiazdy w trzech warstwach paralaksy z łagodnym migotaniem.
- **PLANET**: obracająca się planeta. Jest zrobiona przez tablicę odwzorowania sfery: dla każdego piksela długość i szerokość geograficzna oraz cień. Tekstura to szum fraktalny (oceany, ląd, czapy polarne). Planeta ma chmury, poświatę atmosfery i krążący księżyc, który chowa się za nią.
- **GALAXY**: spiralna galaktyka z 1200 gwiazd, obracana i pochylona w 3D, z ciepłą poświatą jądra. Nad nią po elipsie przelatuje neonowy myśliwiec, zawsze dziobem w kierunku lotu.
- **CRYSTAL**: wypełniona, cieniowana bryła 3D (dwudziestościan z kolcami, odrzucanie tylnych ścian, sortowanie głębi).
- **NEON FLIGHT**: pionowa „strzelanka” w stylu neonowych gier. Siatka i gwiazdy przesuwają się w dół, spadają obracające się żółte gwiazdki. Zielony myśliwiec z płomieniami silników kołysze się na dole i co 1,5 s spokojnie strzela, a nad nim leci szyk trzech cyjanowych statków. Statki to własny projekt: kontur z linii z poświatą, rysowany addytywnie.

![Scena CRYSTAL na konsoli](../../docs/images/console-space-demo.jpg)

Na każdej scenie są logo Sparksome i powolny scroller w kolorach motywu. Co kilka sekund przelatuje kometa.

**Bezpieczeństwo (fotowrażliwość):** demo nie ma rozbłysków, stroboskopu, szybkiej zmiany kolorów ani pulsowania jasności w rytm muzyki. Odpowiada to wytycznym WCAG 2.3: nie więcej niż 3 błyski na sekundę, a ostrożniej żadnych. Jasność przejść jest jednym poziomem zmienianym o mały krok na klatkę (16 stopni ściemnienia), więc szybkie naciskanie strzałek nie daje skoków. Pomiar na zrzutach klatek objął start, kilka szybkich zmian sceny, kometę, strzały i zmianę motywu. Średnia jasność zmieniała się najwyżej o 2,5% na klatkę (6,5/255). Wyraźna zmiana jasności (powyżej 10%) obejmowała najwyżej 5,9% ekranu. To pomiary z emulatora, a nie badanie medyczne.

Muzyka to moduł ProTracker (4 kanały) generowany przez `tools/makemod.py`. Zaczyna się łagodnie: przez pierwsze 7,7 s gra sam miękki pad narastający od ciszy, potem dochodzą bas i ciche hi-haty, a pełna perkusja wchodzi po 15 s. Fale kwadratowe i piła są wygładzone, a hi-haty i werbel ściszone. Utwór ma molowe arpeggia na efekcie `0xy`, oktawowy bas i melodię. Odtwarza ją micromod (Martin Cameron, BSD-3) przez DAC z DMA i przerwaniem połowy bufora.

## Sterowanie

| Przycisk (klawisz w emulatorze) | Działanie |
|---|---|
| lewo / prawo (strzałki) | poprzednia / następna scena (automat wraca po 30 s) |
| góra / dół (strzałki) | tempo animacji |
| A (Z) | kometa (w NEON FLIGHT: strzał) |
| B (X) | motyw: błękitny, rdzawy, lodowy, fioletowy |
| SELECT (Spacja) | logo: unoszenie, falowanie, bez ruchu |
| START (Enter) | muzyka wł./wył. |
| SELECT+START albo F1 (pin 41) | powrót do menu, jak w grach: pusta ścieżka w DFPA i reset przez CHR |

Konsola nie ma przycisku SELECT, więc te funkcje na razie działają na pewno tylko w emulatorze ([więcej o przyciskach](../../docs/HARDWARE.pl.md)).

## Budowanie

Potrzebny jest cross-kompilator `csky-elf` (binutils 2.43 i gcc 14.2, tylko C, `--with-cpu=ck803`). Makefile szuka go w `runs/toolchain/prefix/bin` (zmienna `TC`), a buduje go `tools/build_toolchain.sh`. Na macOS budowa wymaga `--with-system-zlib` i `MAKEINFO=true`.

```bash
./play.sh sparksome                 # emulator, bez dumpu i kompilatora
make -C demo/sparksome              # własna kompilacja: build/sparksome.img
tools/build_dump.sh sparksome       # obraz na konsolę z własnego dumpu
```

Obraz na konsolę składa `tools/make_custom_dump.py`. Skrypt czyta `u7_work.bin` i sprawdza jego SHA-256 z `dump/u7_1MHz.bin.sha256`. Wynik zapisuje razem z plikiem `.sha256`. Do `dump/` nie zapisuje. W FAT podmienia trzy rzeczy:

- program `.dfxz`: nagłówek CRC-16/KERMIT danych po rozpakowaniu i XZ (CRC64, LZMA2, słownik 32 KiB, jak w oryginałach);
- miniaturę `.xmp` (BMP RGB565);
- wiersz gry we wszystkich `GameList*.txt`.

Zmienia też długie nazwy plików gry. Menu buduje ścieżkę `code_<nazwa>.bin` z `GameList.txt`, więc nazwa w liście i nazwa pliku muszą się zgadzać.

## Pliki

| Plik | Opis |
|---|---|
| `demo.c` | efekty, miksowanie audio, pętla główna |
| `../../sdk/*` | start, przejęcie od gospodarza, LCD, DAC, pad, skrypt linkera |
| `tools/svg2logo.py` | rasteryzacja logo SVG (ścieżki M/L/H/V/C/Z) do RGB565 i alfy |
| `tools/makemod.py` | generator modułu MOD |
| `tools/mktables.py` | sinus, bryła 3D, tekstura i odwzorowanie planety, księżyc, punkty galaktyki |
| `tools/bin2c.py` | moduł MOD jako tablica C |
| `third_party/micromod` | odtwarzacz MOD (BSD-3, `licence.txt`) z jedną dodaną zmienną `micromod_trigger_mask` (obecnie nieużywaną) |
| `third_party/font8x8` | czcionka 8×8 (public domain) |
| `assets/sparksome_logo.svg` | logo pobrane z sparksome.pl |

## Co przetestowane

Na razie wszystko poniżej w emulatorze:

- Demo działa w 25 klatkach/s z ciągłym audio. Pełny cykl pięciu scen (101 s emulacji) zajął 52 s na MacBooku M2. Najcięższa scena (planeta) ma około 1,3× zapasu względem czasu rzeczywistego, a NEON FLIGHT 1,7×.
- Pad przetestowano wejściem skryptowym: zmiana sceny, kometa, motyw i tryb logo działają.
- Na nowym dumpie przeszedł test: menu, demo, powrót do menu i ponowny start (wersja robocza emulatora).

Wyniki na fizycznej konsoli są w [docs/REVISIONS.pl.md](../../docs/REVISIONS.pl.md).
