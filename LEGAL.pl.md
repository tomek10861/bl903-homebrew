# Licencje

[English](LEGAL.md) | **Polski**

## Licencja projektu

Nasz kod i dokumentacja są na licencji **GNU GPL w wersji 3 lub nowszej** (`LICENSE`). Wymusza to emulator, bo korzysta z tablicy instrukcji z GNU binutils. Dla prostoty reszta projektu ma tę samą licencję.

## Rzeczy innych autorów

| Co | Miejsce | Licencja |
|---|---|---|
| tablica instrukcji C-SKY z GNU binutils | `emu/ref/csky-opc.h`, `emu/inc/opcode/csky.h` | GPL-3.0-or-later, Free Software Foundation |
| micromod, Martin Cameron | `demo/sparksome/third_party/micromod` | BSD-3-Clause (`licence.txt`); dodana zmienna `micromod_trigger_mask` |
| font8x8, Daniel Hepper | `demo/sparksome/third_party/font8x8` | domena publiczna |
| melodia „Jingle Bells”, J. L. Pierpont, 1857 | `demo/xmas/tools/makejingle.py` | domena publiczna; aranżacja i próbki własne |

**Logo i nazwa Sparksome** (`demo/sparksome/assets/sparksome_logo.svg` oraz zrzuty ekranu) nie są objęte GPL. Jeśli robisz własną wersję, podmień logo na swoje.

**Zdjęcia i schematy** w `docs/images/` są nasze i mają tę samą licencję co projekt. Nie dotyczy to widocznych na nich logo i znaków towarowych.

## Czego tu nie ma

| Materiał | Skąd go wziąć |
|---|---|
| dump pamięci, menu, gry, grafiki i dźwięki konsoli | odczyt z własnej konsoli |
| gotowe obrazy flash z naszymi programami (zawierają oryginalny firmware i gry) | zbuduj lokalnie z własnego dumpu |
| pliki `demo/*/build/*.bin` z `make console` (zawierają kod gry BIG EATER) | jak wyżej |
| SDK Taixin TXW81x i datasheet TXW818 | strona producenta |
| zdjęcia pudełka (grafika i zrzuty gier producenta) | nie publikujemy |
| deasemblacje firmware i dane z analizy szyfrowania | nie publikujemy |

`.gitignore` blokuje typowe rozszerzenia tych plików. Nie dodawaj ich przez `git add -f` ani w wydaniach (Releases).

## Gotowe obrazy `demo/prebuilt/*.img`

Zawierają tylko kod z tego repozytorium (`sdk/`, `demo/`, micromod, font8x8) i ewentualnie funkcje pomocnicze libgcc, objęte wyjątkiem GCC Runtime Library Exception. Odtworzysz je przez `make -C demo/<nazwa>`.

## Kontrola klucza w oryginalnych programach

Oryginalne menu i gry sprawdzają klucz powiązany z układem pamięci konsoli. Ten projekt nie zawiera klucza, nie pomija kontroli i nie opisuje, jak ją obejść. Dlatego emulator nie obsługuje oryginalnych gier. Prosimy nie przysyłać zmian, które by to dodawały.

## Uwagi

- W dokumentacji są adresy, rejestry i opis działania sprzętu, ale nie ma listingów kodu producenta.
- Nazwy produktów i gier należą do ich właścicieli i służą tylko do identyfikacji.
- Ten plik nie jest poradą prawną.
