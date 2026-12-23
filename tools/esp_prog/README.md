# SPI programmer and UART terminal over Wi-Fi (WeMos D1 R1, ESP8266)

**English** | [Polski](README.pl.md)

Firmware for the Macronix MX25L256xx flash (32 MiB, JEDEC `C2 20 19`) desoldered from the BL-903 console, plus a 921600 8N1 UART bridge. Controlled from a web panel or with `curl`. The panel is in Polish.

## Wiring the flash chip (SOP-16)

| ESP8266 (D1 R1) | Flash | Signal |
|---|---|---|
| 3.3V | 2 | VCC |
| GND | 10 | GND |
| GPIO13 (D11) | 15 | SI |
| GPIO12 (D12) | 8 | SO |
| GPIO14 (D13) | 16 | SCLK |
| GPIO4 (D14) | 7 | CS# |
| 3.3V through 10 kΩ | 1 | HOLD#/SIO3 |
| 3.3V through 10 kΩ | 9 | WP#/SIO2 |

![Wiring diagram](../../docs/images/wiring-esp8266.jpg)

The diagram (labels in Polish) does not show the 10 kΩ resistors from the table. You have to add them.

![Programmer, diagram and console](../../docs/images/programmer-setup.jpg)

Pins 1 and 9 must not float. With QE = 0 a low HOLD# pauses the chip: JEDEC then reads as `FF FF FF` or the data is random. On versions with a RESET# pin (e.g. MX25L25645G, pin 3) also tie that pin to 3.3 V through 10 kΩ. Keep the wires short (up to about 10 cm). If verification fails, lower the clock (MHz field, e.g. 2).

The chip must be **disconnected from the console**. Feeding 3.3 V from the ESP to a chip still on the board would back-power the whole console.

## Modes (pin conflict)

GPIO13 is both MOSI and, after `Serial.swap()`, UART0 RX. The modes are therefore exclusive:

- **IDLE** (after start): all lines are inputs, CS# pulled up to 3.3 V;
- **SPI**: hardware HSPI + CS# on GPIO4. Enabling it requires confirming that the chip is disconnected from the console (checkbox in the panel, `confirm=1` in the API);
- **UART**: UART0 on GPIO13 (RX ← console TX) and GPIO15 (TX → console RX), 921600 8N1. SPI is off. The console needs a common ground. GPIO15 must be low when the ESP starts, so connect console RX only after the ESP is running. The ESP's USB log is silent in this mode.

The terminal is available in the panel and as a raw TCP socket: `nc 192.168.4.1 2323`.

## Writing and safety

- Before every operation the firmware checks JEDEC `C2 20 19`. Writing also requires no BP/SRWD protection and a file of exactly 33554432 B (`size=`).
- 4-byte addresses through EN4B/EX4B, with a check of the 4BYTE bit. The chip returns to 3-byte mode after every operation.
- Writing works in 4 KiB sectors:
  - a sector identical to the chip's contents is skipped;
  - any other sector is erased, programmed and verified immediately.
- `/api/unprotect` clears the BP and SRWD bits. It keeps the QE bit and does not change the configuration register.
- The write response contains the SHA-256 of the received data, and `/api/sha256` computes the SHA-256 of the chip read back again.

## Building and uploading the firmware

```bash
cd tools/esp_prog
pio run -t upload            # PlatformIO; the port is detected automatically (CH340: /dev/cu.usbserial-* on macOS, /dev/ttyUSB* on Linux)
```

Before the build, `./gen-secrets.sh` creates `include/secrets.h` (git-ignored) from `~/.config/u7-prog/secrets.env`: local network (`WIFI_SSID`, `WIFI_PASS`), panel login (`ADMIN_USER`, `ADMIN_PASS`) and fallback network password (`AP_PASS`).

The ESP joins the local network as `u7-prog` (DHCP, address `u7-prog.local`). If the network does not answer within 25 s, it starts its own network `U7-PROG` at `192.168.4.1`. All HTTP addresses require HTTP Digest. The login for curl is kept in `~/.config/u7-prog/curlrc` (`curl -K ~/.config/u7-prog/curlrc ...`), so the password never appears on the command line.

TCP port 2323 (UART bridge) has no authentication and works only in UART mode.

## Procedure (from the repository directory)

```bash
E=http://u7-prog.local; C="-K $HOME/.config/u7-prog/curlrc"
mkdir -p runs/hw
# 1. chip disconnected from the console -> SPI mode, JEDEC
curl $C "$E/api/mode?m=spi&confirm=1&mhz=8"         # expected: "jedec":"c22019","jedec_ok":true
# 2. backup: two reads must be identical
curl $C -o runs/hw/backup1.bin $E/api/read
curl $C -o runs/hw/backup2.bin $E/api/read
shasum -a 256 runs/hw/backup1.bin runs/hw/backup2.bin   # Linux: sha256sum
curl $C $E/api/sha256                               # the same hash computed on the ESP
# 3. write the dump
tools/esp_prog/flash.py runs/xmas/u7_xmas.bin --host u7-prog.local
# 4. verify by reading back
curl $C "$E/api/sha256?expect=$(cut -c1-64 runs/xmas/u7_xmas.bin.sha256)"   # "match":true
# 5. before disconnecting
curl $C "$E/api/mode?m=idle"
```

In zsh use `${=C}` instead of `$C`, or run the commands in bash.

Writing: `flash.py` over TCP :2324, in 4 KiB sectors. Authentication is a SHA-256 challenge and response based on `ADMIN_PASS`. For each sector the ESP first reports the SHA-256 of the chip's contents; data is sent only for sectors that differ from the image. If the connection drops, the script reconnects and repeats the same sector. Comparing the whole chip takes about 140 s.

`/api/write` (multipart form) remains for the web panel but is not suitable for 32 MiB. The ESP HTTP server reads the form byte by byte and drops the transfer after a 5 s gap in the data. In a test on 22 December 2026 the upload took 653 s and ended with an empty response (the write stopped before the end).

Measurements from 22 December 2026: reading 32 MiB over HTTP 400–530 s, SHA-256 of the whole chip on the ESP 53 s.
