# Programator pamięci i terminal UART przez Wi-Fi (WeMos D1 R1, ESP8266)

[English](README.md) | **Polski**

Zwykła płytka z ESP8266 odczyta i zapisze pamięć wylutowaną z BL-903 (Macronix MX25L256xx, 32 MiB, JEDEC `C2 20 19`). Potrafi też pokazać logi konsoli przez UART (921600 8N1). Sterujesz nią z przeglądarki albo przez `curl`.

## Podłączenie pamięci (SOP-16)

| ESP8266 (D1 R1) | Pamięć | Sygnał |
|---|---|---|
| 3.3V | 2 | VCC |
| GND | 10 | GND |
| GPIO13 (D11) | 15 | SI |
| GPIO12 (D12) | 8 | SO |
| GPIO14 (D13) | 16 | SCLK |
| GPIO4 (D14) | 7 | CS# |
| 3.3V przez 10 kΩ | 1 | HOLD#/SIO3 |
| 3.3V przez 10 kΩ | 9 | WP#/SIO2 |

![Schemat połączeń](../../docs/images/wiring-esp8266.jpg)

Na schemacie nie ma rezystorów 10 kΩ z tabeli, ale musisz je dodać.

![Programator, schemat i konsola](../../docs/images/programmer-setup.jpg)

Piny 1 i 9 nie mogą wisieć w powietrzu. Przy bicie QE = 0 niski stan HOLD# zatrzymuje pamięć: wtedy JEDEC odczytuje się jako `FF FF FF` albo dane są losowe. W wersjach z wyprowadzeniem RESET# (np. MX25L25645G, pin 3) ten pin też podłącz do 3,3 V przez 10 kΩ. Przewody powinny być krótkie (do ok. 10 cm). Przy błędach weryfikacji zmniejsz zegar (pole MHz, np. 2).

Pamięć musi być **odłączona od konsoli**. Zasilanie 3,3 V z ESP podane na pamięć w płytce zasiliłoby wstecznie cały układ konsoli.

## Tryby (konflikt pinów)

GPIO13 jest jednocześnie MOSI i (po `Serial.swap()`) RX UART0. Dlatego tryby są rozłączne:

- **IDLE** (po starcie): wszystkie linie są wejściami, CS# podciągnięte do 3,3 V;
- **SPI**: sprzętowe HSPI + CS# na GPIO4. Przed włączeniem trzeba potwierdzić, że pamięć jest odłączona od konsoli (pole wyboru w panelu, `confirm=1` w API);
- **UART**: UART0 na GPIO13 (RX ← TX konsoli) i GPIO15 (TX → RX konsoli), 921600 8N1. SPI jest wyłączone. Konsola wymaga wspólnej masy. GPIO15 musi być w stanie niskim przy starcie ESP, więc RX konsoli podłączaj dopiero po uruchomieniu ESP. W tym trybie log USB ESP milknie.

Terminal działa w panelu i jako surowe gniazdo TCP: `nc 192.168.4.1 2323`.

## Zapis i bezpieczeństwo

- Przed każdą operacją firmware sprawdza JEDEC `C2 20 19`. Zapis wymaga też braku ochrony BP/SRWD oraz pliku o rozmiarze dokładnie 33554432 B (`size=`).
- Adresy 4-bajtowe przez EN4B/EX4B, z kontrolą bitu 4BYTE. Po każdej operacji pamięć wraca do trybu 3-bajtowego.
- Zapis idzie sektorami 4 KiB:
  - sektor identyczny z zawartością układu jest pomijany;
  - inny sektor jest kasowany, programowany i od razu weryfikowany.
- `/api/unprotect` zdejmuje bity BP i SRWD. Zachowuje bit QE, a rejestru konfiguracyjnego nie zmienia.
- Odpowiedź zapisu zawiera SHA-256 odebranych danych, a `/api/sha256` liczy SHA-256 ponownie odczytanego układu.

## Kompilacja i wgranie firmware

```bash
cd tools/esp_prog
pio run -t upload            # PlatformIO; port wykrywany automatycznie (CH340: /dev/cu.usbserial-* na macOS, /dev/ttyUSB* na Linuksie)
```

Przed kompilacją `./gen-secrets.sh` tworzy `include/secrets.h` (git-ignored) z `~/.config/u7-prog/secrets.env`: sieć lokalna (`WIFI_SSID`, `WIFI_PASS`), hasło panelu (`ADMIN_USER`, `ADMIN_PASS`) i hasło sieci awaryjnej (`AP_PASS`).

ESP łączy się z siecią lokalną jako `u7-prog` (DHCP, adres `u7-prog.local`). Gdy sieć nie odpowie w 25 s, uruchamia własną sieć `U7-PROG` pod `192.168.4.1`. Wszystkie adresy HTTP wymagają HTTP Digest. Dla curla dane logowania leżą w `~/.config/u7-prog/curlrc` (`curl -K ~/.config/u7-prog/curlrc ...`), więc hasło nie trafia do linii poleceń.

Port TCP 2323 (most UART) nie ma uwierzytelnienia i działa tylko w trybie UART.

## Procedura (z katalogu repozytorium)

```bash
E=http://u7-prog.local; C="-K $HOME/.config/u7-prog/curlrc"
mkdir -p runs/hw
# 1. pamięć odseparowana od konsoli -> tryb SPI, JEDEC
curl $C "$E/api/mode?m=spi&confirm=1&mhz=8"         # oczekiwane: "jedec":"c22019","jedec_ok":true
# 2. backup: dwa odczyty muszą być identyczne
curl $C -o runs/hw/backup1.bin $E/api/read
curl $C -o runs/hw/backup2.bin $E/api/read
shasum -a 256 runs/hw/backup1.bin runs/hw/backup2.bin   # Linux: sha256sum
curl $C $E/api/sha256                               # ta sama suma liczona na ESP
# 3. zapis dumpu
tools/esp_prog/flash.py runs/xmas/u7_xmas.bin --host u7-prog.local
# 4. weryfikacja przez ponowny odczyt
curl $C "$E/api/sha256?expect=$(cut -c1-64 runs/xmas/u7_xmas.bin.sha256)"   # "match":true
# 5. przed odłączeniem
curl $C "$E/api/mode?m=idle"
```

W zsh użyj `${=C}` zamiast `$C` albo uruchom polecenia w bashu.

Zapis: `flash.py` przez TCP :2324, sektorami 4 KiB. Uwierzytelnienie to wyzwanie i odpowiedź SHA-256 z `ADMIN_PASS`. Dla każdego sektora ESP najpierw podaje SHA-256 zawartości układu; dane idą tylko dla sektorów różnych od obrazu. Po zerwaniu połączenia skrypt łączy się ponownie i ponawia ten sam sektor. Porównanie całej pamięci trwa ok. 140 s.

`/api/write` (formularz multipart) zostaje dla panelu WWW, ale do 32 MiB się nie nadaje. Serwer HTTP ESP czyta formularz bajt po bajcie i porzuca transfer po 5 s przerwy w danych. W teście 22.12.2026 przesyłanie trwało 653 s i skończyło się pustą odpowiedzią (zapis przerwany przed końcem).

Pomiary z 22.12.2026: odczyt 32 MiB przez HTTP 400–530 s, SHA-256 całej pamięci na ESP 53 s.
