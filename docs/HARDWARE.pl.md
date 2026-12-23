# Sprzęt BL-903-16B V2.0

[English](HARDWARE.md) | **Polski**

Wszystko, co udało się ustalić z dumpu, emulatora, zdjęć płytki i publicznych materiałów o TXW81x. **[F]** to rzeczy potwierdzone w danych, **[H]** to nasze przypuszczenia.

## Płytka

![Płytka BL-903-16B V2.0](images/pcb-overview.jpg)

| Oznaczenie | Element |
|---|---|
| U1 | SoC, obudowa QFN, bez czytelnego napisu |
| U7 | pamięć flash 32 MiB, SOP-16; pod nią puste pole U2 na mniejszą obudowę |
| U4 | wzmacniacz audio `8002D` |
| U5 | mały układ przy włączniku, najpewniej stabilizator [H] |
| Y1 | rezonator kwarcowy |
| CN1 | złącze taśmy ekranu |
| SW1, VR | włącznik, pokrętło głośności |
| BAT+/BAT−, SPK | baterie, głośnik |
| U, D, L, R, A, B, HOME, START | pola przycisków; **SELECT nie ma** |

| SoC (U1) | Flash (U7) | Wzmacniacz (U4) |
|---|---|---|
| ![SoC](images/pcb-soc.jpg) | ![Flash](images/pcb-flash.jpg) | ![Wzmacniacz](images/pcb-amplifier.jpg) |

Zdjęć tyłu płytki jeszcze nie mamy.

## Podłączenie wylutowanej pamięci

Podłączaj dopiero wylutowaną pamięć i zasilaj ją z 3,3 V. Nigdy z 5 V.

| U7 (SOP-16) | Sygnał | WeMos D1 R1 (ESP8266) | Raspberry Pi 4B, złącze J8 |
|---|---|---|---|
| 2 | VCC 3,3 V | 3.3V | 17 |
| 10 | GND | GND | 25 |
| 7 | CS# | GPIO4 (D14) | 24 |
| 8 | SO / MISO | GPIO12 (D12) | 21 |
| 15 | SI / MOSI | GPIO13 (D11) | 19 |
| 16 | SCLK | GPIO14 (D13) | 23 |
| 1 i 9 | HOLD#, WP# | każdy osobno przez 10 kΩ do 3,3 V | tak samo |

![Schemat dla ESP8266](images/wiring-esp8266.jpg)

Na schemacie brakuje dwóch rezystorów 10 kΩ przy nóżkach 1 i 9, a bez nich odczyt może nie działać. Więcej o programatorze: [tools/esp_prog](../tools/esp_prog/README.pl.md).

![Schemat dla Raspberry Pi](images/wiring-raspberry-pi.jpg)

Ten schemat powstał, zanim odczytaliśmy układ, dlatego jest na nim W25Q128JV. W naszej konsoli siedzi **Macronix 32 MiB** (JEDEC `C2 20 19`). Nóżki są te same, ale pamięć jest większa i inaczej się ją adresuje.

## Układ

- [F] CPU C-SKY ABIv2 klasy CK803, 240 MHz, takt systemowy 1 ms.
- [F] SRAM 272 KB, PSRAM co najmniej 4 MB, flash 32 MiB.
- [F] Ekran 320×240 RGB565, interfejs MCU-8080.
- [F] Każda gra jest samodzielnym programem ładowanym pod `0x38000000`. Przejście między menu a grą to reset.
- [H] Kod startowy z flash (zaszyfrowany, nieodczytany) wybiera i rozpakowuje program.

## Mapa pamięci

| Adres | Zawartość |
|---|---|
| `0x00000000` | Boot ROM |
| `0x18000000` | okno flash |
| `0x20000000–0x20043FFF` | SRAM |
| `0x20043800–0x20043BFF` | blok DFPA: dane przekazywane między menu a grą |
| `0x38000000` | PSRAM, uruchomiony program |
| `0x40004000` | UART0 |
| `0x40007000` | kontroler LCD (IRQ 4) |
| `0x40008000` | DAC z DMA (IRQ 17) |
| `0x40015000` | watchdog |
| `0x40020A00`, `0x40020C00` | GPIOA, GPIOC |
| `0xE000E000` | zegar CORET (IRQ 25) i kontroler przerwań |

Rejestry używane przez SDK są w [`sdk/hw.h`](../sdk/hw.h).

## Układ flash

| Offset | Zawartość |
|---|---|
| `0x0` | nagłówek i zaszyfrowany kod startowy |
| `0x65000` | FAT16, sektor 4096 B |
| `0x66000` / `0x6A000` / `0x6E000` | tablica FAT / katalog główny / dane |
| `0x1FE000`, `0x1FF000` | ustawienia |

Programy to pliki `code_<NAZWA>.bin.dfxz`: 2 bajty CRC-16/KERMIT danych po rozpakowaniu, potem strumień XZ. Menu buduje nazwę pliku z `GameList*.txt`, więc nazwa w liście i nazwa pliku muszą się zgadzać.

## Pad i przyciski

Tak czyta przyciski gra BIG EATER. Na płytce tego nie mierzyliśmy. Rejestr przesuwny w stylu NES, stan aktywny niski: zatrzask PA11, zegar PA10, dane PA8 (gracz 1) i PA9 (gracz 2). Kolejność: A, B, SELECT, START, góra, dół, lewo, prawo. Oryginał trzyma każdy stan przez 10 µs. Przycisk menu to PC9.

[H] Możliwe jednak, że ten kod obsługuje zewnętrznego pada, a nie przyciski konsoli:

- na widocznej stronie płytki nie ma rejestru przesuwnego, a ścieżki przycisków biegną do SoC;
- płytka nie ma SELECT, choć procedura go czyta;
- program wybiera sposób odczytu według PID płytki, którego nie znamy.

Trzeba jeszcze ustalić, do których nóżek procesora idą U, D, L, R, A, B, HOME i START.

## UART

- [F] Oryginalne programy wysyłają logi przez UART0 TX na **PA12**, 921600 8N1.
- [F] Według datasheetu TXW818-C0xL to nóżka 45 układu, poziom 3,3 V.
- Na płytce tego nie mierzyliśmy, więc przed podłączeniem sprawdź miernikiem połączenie i napięcie. Do podglądu logów wystarczą TX konsoli i wspólna masa.
- Sprawdzone programy nie używają RX.

## Co emulator zakłada

Tych wartości nie zmierzyliśmy, emulator po prostu je przyjmuje: CHIP_ID, wartości eFuse, limit watchdoga 100 ms w trybie ścisłym oraz 1 instrukcja = 1 cykl.
