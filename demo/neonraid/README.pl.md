# NEON RAID: strzelanka na BL-903

[English](README.md) | **Polski**

![NEON RAID na konsoli](../../docs/images/console-neon-raid.jpg)

Klasyczna strzelanka od Sparksome: wrogowie lecą falami i nurkują na gracza, a co piątą falę czeka boss. Wygląda jak neonowe demo [SPARKSOME](../sparksome/README.pl.md). Statki, wrogowie, dźwięki i muzyka są zrobione od zera na potrzeby tej gry. Obsługą sprzętu zajmuje się wspólne [SDK](../../sdk/README.pl.md).

## Rozgrywka

- **Fale.** Wrogowie wlatują łukami z górnych rogów (krzywe Béziera) i ustawiają się w kołyszący się szyk. Co chwilę któryś nurkuje w stronę gracza, strzela w połowie lotu, wylatuje dołem i wraca do szyku od góry. Zestrzelenie w locie daje podwójne punkty.
- **Wrogowie:**

  | Wróg | Kolor | Wytrzymałość | Punkty | Zachowanie |
  |---|---|---|---|---|
  | zwiad | cyjan | 1 | 100 | szybkie nurkowanie |
  | spodek | magenta | 2 | 150 | zwykłe nurkowanie |
  | wirnik | pomarańcz | 2 | 200 | nurkuje zygzakiem |
  | krążownik | limonka | 4 | 300 | strzela dwójkami, a w locie trójkami |

- **Trudność.** Z każdą falą wrogowie częściej nurkują i strzelają, a ich pociski lecą szybciej. Od fali 4 szyk ma 7 kolumn, od fali 8 ma 8 kolumn. Od fali 11 wrogowie mają +1 do wytrzymałości.
- **Boss** (co 5 fal) to okręt-matka z paskiem życia:
  - strzela salwami po trzy pociski na zmianę z dwóch działek;
  - co kilka sekund wypuszcza pierścień pocisków;
  - poniżej połowy życia strzela częściej i wysyła zwiadowców.

  Muzyka przechodzi wtedy w osobną sekcję. Po zestrzeleniu bossa jest seria wybuchów, premia 5000 × poziom bossa i deszcz znajdziek.
- **Znajdźki** wypadają z wrogów:
  - **P** to broń o poziom wyżej, od 1 do 5 (pojedynczy, podwójny, potrójny wachlarz, poczwórny, pięciokrotny wachlarz);
  - **B** to dodatkowa bomba;
  - **gwiazdka** daje 250 punktów.
- **Śmierć gracza** odbiera jeden poziom broni. Gra zaczyna się z 3 życiami i 2 bombami. Co 20 000 punktów jest dodatkowe życie. Po odrodzeniu gracz ma 4 s tarczy.
- **Bomba** to rozszerzający się neonowy okrąg wokół gracza. Kasuje pociski wrogów, zadaje 3 punkty obrażeń wrogom i 20 bossowi.
- **Rekord** jest trzymany tylko w RAM. Gra niczego nie zapisuje do flash, więc rekord znika po wyłączeniu.

## Sterowanie

| Przycisk (klawisz w emulatorze) | Działanie |
|---|---|
| krzyżak (strzałki) | ruch w dolnej części ekranu |
| A (Z) | ogień (przytrzymaj) |
| B (X) | bomba |
| START (Enter) | start gry, pauza |
| SELECT+START albo F1 (pin 41) | powrót do menu konsoli |

Konsola nie ma przycisku SELECT, więc te funkcje na razie działają na pewno tylko w emulatorze ([więcej o przyciskach](../../docs/HARDWARE.pl.md)).

Na ekranie tytułowym gra toczy się sama: prosty autopilot omija pociski i ustawia się pod najbliższym wrogiem. Efekty dźwiękowe są wtedy wyciszone, a punkty się nie liczą.

## Grafika i dźwięk

- **Ekran i tło.** Ekran ma 320×240 RGB565 z podwójnym buforowaniem, gra działa w 30 kl./s. Tło to przewijana siatka i gwiazdy w trzech warstwach.
- **Sprite'y** są rysowane raz przy starcie neonowymi liniami (poświata plus jasny rdzeń, dodawanie addytywne) do wspólnego atlasu. W grze są już tylko kopiowane, co jest dużo tańsze niż rysowanie linii w każdej klatce. Animowane klatki to obrót wirnika, płomienie zwiadowcy, światła spodka i przechył statku gracza. Myśliwiec gracza to ten sam kontur co w demie.
- **Wybuchy** to iskry (krótkie smugi gasnące z czasem) i rozszerzające się pierścienie.
- **Muzyka** to moduł MOD z `tools/mkmusic.py`, oparty na próbkach i funkcjach z `../sparksome/tools/makemod.py`. Ma E-moll, tempo 100 ms na wiersz i łagodne intro z samego padu. Główna pętla zajmuje wzorce 2–5, a sekcja bossa wzorce 6–7. Gra przełącza się między nimi przez `micromod_set_position()`.
- **Efekty dźwiękowe** są syntetyzowane przy starcie: strzał, trafienie, wybuch, duży wybuch, zebranie znajdźki i bomba. Pięć głosów miesza się w przerwaniu DAC po micromodzie. Strzał ma własny głos, żeby nie zagłuszał wybuchów.

**Bezpieczeństwo (fotowrażliwość).** Gra nie ma rozbłysków całego ekranu, stroboskopu ani migania. Ekrany (tytuł, gra, koniec gry) zmieniają się przez ściemnienie i rozjaśnienie (16 stopni, ok. 0,5 s). Tarcza po odrodzeniu to spokojnie pulsujący okrąg, a nie miganie statku. Napis PRESS START pulsuje łagodnie, z okresem ok. 2,8 s. Pomiar objął 400 kolejnych klatek: start, przejście z tytułu do gry, bossa i dwie bomby. Średnia jasność zmieniała się najwyżej o 1,6% na klatkę (4,0/255). Wyraźna zmiana (powyżej 10%) obejmowała najwyżej 7,6% ekranu. To pomiary z emulatora, a nie badanie medyczne.

## Budowanie i uruchamianie

```bash
./play.sh neonraid                  # emulator, bez dumpu i kompilatora
make -C demo/neonraid               # własna kompilacja: build/neonraid.img
tools/build_dump.sh xmas            # obraz na konsolę: gra na pozycji 003
```

Build testowy: `make -C demo/neonraid clean all EXTRA="-DSTART_WAVE=5 -DTEST_GOD"` (start od bossa, nieśmiertelność).

Miniaturka w menu to zrzut z gry `assets/screenshot.bmp`, pomniejszony opcją `--thumb-bmp`. Oryginalny `dump/` nie jest zmieniany.

## Pliki

| Plik | Zawartość |
|---|---|
| `game.c` | cała gra: dźwięk, sprite'y, logika fal, boss, gracz, autopilot, ekrany, małe logo Sparksome na dolnym pasku |
| `tools/mkmusic.py` | moduł MOD z muzyką (pozycje `MAIN_POS` = 2, `BOSS_POS` = 6) |
| `tools/mksin.py` | tablica sinusa |
| `assets/screenshot.bmp` | zrzut z emulatora użyty jako miniatura |
| `Makefile` | budowa |

Platforma jest w `../../sdk`. Micromod, font8x8 i logo SVG są brane z `../sparksome`.

## Co przetestowane (na razie w emulatorze)

- **Ekran tytułowy z autopilotem:** 258 s gry, w tym kilka pełnych partii zakończonych powrotem do tytułu. Emulator liczył to ok. 1,4 raza szybciej niż czas rzeczywisty.
- **Gra ze skryptowanym wejściem:** fale 1–3, znajdźki, utrata żyć, GAME OVER, nowy rekord i powrót do tytułu.
- **Boss** (build testowy): wlot, ataki, pasek życia, śmierć bossa i fala 6.
- **Menu na nowym dumpie** (testy w wersji roboczej emulatora): uruchomienie, powrót do menu i ponowne uruchomienie.

Wyniki na fizycznej konsoli są w [docs/REVISIONS.pl.md](../../docs/REVISIONS.pl.md).
