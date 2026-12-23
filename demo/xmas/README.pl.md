# SPARKSOME XMAS: świąteczne demo na BL-903

[English](README.md) | **Polski**

Logo Sparksome w czapce Mikołaja, padający śnieg i „Jingle Bells” w tle. Demo leci samo, a przyciskami można się nim trochę pobawić. Kosmiczne demo jest w [demo/sparksome](../sparksome/README.pl.md).

## Sceny

Każda trwa 12,8 s:

1. choinka z bombkami, światełkami i prezentami;
2. sanie Mikołaja z reniferami nad wioską;
3. choinka 3D ze światełek;
4. machający bałwan;
5. kominek, a za oknem śnieg.

## Sterowanie

| Przycisk | Co robi |
|---|---|
| lewo, prawo | poprzednia, następna scena |
| góra, dół | więcej, mniej śniegu |
| A | zrzuca prezent na spadochronie |
| B | zmienia kolory światełek |
| SELECT | wiatr |
| START | włącza i wyłącza muzykę |
| SELECT+START albo przycisk menu, ok. 1 s | powrót do menu konsoli |

Konsola nie ma przycisku SELECT, więc te funkcje na razie działają na pewno tylko w emulatorze ([więcej o przyciskach](../../docs/HARDWARE.pl.md)).

## Uruchomienie

```bash
./play.sh xmas                      # emulator
make -C demo/xmas                   # własna kompilacja: build/xmas.img
tools/build_dump.sh xmas            # obraz na konsolę z Twojego dumpu
```

W menu konsoli demo jest na pozycji 001 (zamiast ADVENTURE BUNNY), a NEON RAID na 003 (zamiast BIG EATER). Jak program startuje na konsoli, opisuje [sdk/README.pl.md](../../sdk/README.pl.md).

## Bez migania

Światełka zmieniają jasność powoli, mniej więcej co 5 s, a sceny przechodzą jedna w drugą przez łagodne ściemnienie (0,7 s) i rozjaśnienie (0,7 s). W obrębie sceny średnia jasność ekranu zmienia się najwyżej o 1,8/255 na klatkę. To pomiar z emulatora, a nie badanie medyczne.

## Skąd co pochodzi

- „Jingle Bells” napisał J. L. Pierpont w 1857 r., utwór jest w domenie publicznej. Aranżacja i brzmienia są nasze (`tools/makejingle.py`).
- Odtwarzacz micromod i czcionka font8x8 leżą razem z licencjami w `demo/sparksome/third_party/`.
- Grafikę rysuje kod (`demo.c`), a logo jest z `demo/sparksome/assets/`.
