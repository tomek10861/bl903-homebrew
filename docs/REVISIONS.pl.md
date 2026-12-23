# Wersje sprzętu i oprogramowania

[English](REVISIONS.md) | **Polski**

## Nasza konsola

| Element | Wartość | Źródło |
|---|---|---|
| produkt | Connect „Retro 32-bit”, nr art. 322617, partia 05/2026, sprzedawany w Action | pudełko |
| płytka | BL-903-16B V2.0 | oznaczenie płytki |
| SoC | Taixin, rodzina TXW81x, najpewniej TXW818 | pasują rejestry, ROM i obudowa; nie wiadomo, czy to C04L, czy C08L |
| pamięć flash (U7) | Macronix 32 MiB, SOP-16, JEDEC `C2 20 19` | odczyt z układu |
| SDK w firmware | `hgSDK-v2.5.2.7-27685`, kompilacja 6 maja 2026 | napisy w programach |
| wersja w menu | `VERSION2` | ekran ustawień |
| plik wersji | `XBL_BL903A100.txt` | system plików |
| zawartość | menu i 100 gier | system plików |
| PID płytki | nieznany | nieodczytany |

SHA-256 oryginalnego dumpu: `37bd891c5b5d11f1577a6bc52cc1b0c915ea05f50c8addb2aab0e163a6c2cda1` (odczytany dwa razy, z tym samym wynikiem). Wszystko tutaj sprawdzaliśmy tylko na tej wersji. Inna płytka może mieć inny ekran, przyciski i adresy.

## Nasze obrazy pamięci

Samych obrazów nie publikujemy, bo zawierają oryginalny firmware. Po sumach można rozpoznać, co jest wgrane.

| Wersja | Data | SHA-256 (początek) | Zmiany | Wynik na konsoli |
|---|---|---|---|---|
| v1 | przed 2026-12-22 | `f8bcf334` | samodzielne programy bez inicjalizacji sprzętu | menu i gry działają, demo i NEON RAID: czarny ekran |
| v2-pre | 2026-12-22 | `4aa840d9` | inicjalizacja przez BIG EATER | niewgrany; w emulatorze reset przez watchdog |
| v2 | 2026-12-22 | `66a5e181` | karmienie watchdoga | demo i ekran tytułowy gry działają; każdy przycisk wraca do menu |
| v3 | 2026-12-22 | `550162e2` | opóźnienia pada 12/6 µs, wyjście po 1 s | niewgrany; opóźnienia krótsze niż w oryginale |
| v4 | 2026-12-23 | `3a49bc47` | odczyt pada jak w kodzie BIG EATER (10 µs), demo świąteczne | wgrany, suma z układu się zgadza; na konsoli jeszcze niepotwierdzony |
