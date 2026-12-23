#!/usr/bin/env python3
"""Zapis obrazu 32 MiB do pamięci SPI przez programator ESP (TCP :2324), sektorami 4 KiB.

Dla każdego sektora ESP podaje SHA-256 zawartości układu; dane są wysyłane tylko
dla sektorów różnych od obrazu. ESP kasuje, programuje i weryfikuje sektor.
Po zerwaniu połączenia skrypt łączy się ponownie i ponawia ten sam sektor.

  tools/esp_prog/flash.py runs/xmas/u7_xmas.bin --host u7-prog.local
Hasło: ADMIN_PASS z ~/.config/u7-prog/secrets.env. ESP musi być w trybie SPI.
"""
import argparse, hashlib, os, socket, struct, sys, time
from pathlib import Path

SECTOR, SIZE = 4096, 32 << 20


def password():
    env = Path(os.environ.get("U7PROG_SECRETS", Path.home() / ".config/u7-prog/secrets.env"))
    for line in env.read_text().splitlines():
        if line.startswith("ADMIN_PASS="):
            return line.split("=", 1)[1].encode()
    raise SystemExit(f"brak ADMIN_PASS w {env}")


def recv(s, n):
    b = b""
    while len(b) < n:
        part = s.recv(n - len(b))
        if not part:
            raise ConnectionError("rozłączono")
        b += part
    return b


def connect(host, pw):
    s = socket.create_connection((host, 2324), timeout=15)
    s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
    nonce = recv(s, 16)
    s.sendall(hashlib.sha256(nonce + pw).digest())
    r = recv(s, 1)
    if r != b"K":
        raise SystemExit({b"E": "złe hasło", b"P": "ESP nie w trybie SPI, zły JEDEC albo ochrona zapisu"}.get(r, f"odpowiedź {r!r}"))
    return s


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("image", type=Path)
    ap.add_argument("--host", default="u7-prog.local")
    o = ap.parse_args()
    data = o.image.read_bytes()
    if len(data) != SIZE:
        raise SystemExit(f"obraz ma {len(data)} B, oczekiwano {SIZE}")
    pw = password()
    s = connect(o.host, pw)
    same = written = retries = 0
    t0 = time.time()
    a = 0
    while a < SIZE:
        chunk = data[a:a + SECTOR]
        try:
            s.sendall(b"H" + struct.pack("<I", a))
            if recv(s, 32) == hashlib.sha256(chunk).digest():
                same += 1
            else:
                s.sendall(b"W" + struct.pack("<I", a) + chunk)
                r = recv(s, 1)
                if r != b"K":
                    raise IOError(f"błąd zapisu sektora 0x{a:07x} ({r!r})")
                written += 1
            a += SECTOR
        except (OSError, ConnectionError) as e:
            retries += 1
            if retries > 20:
                raise SystemExit(f"przerwano przy 0x{a:07x}: {e}")
            print(f"\n0x{a:07x}: {e}; ponawiam", file=sys.stderr)
            try:
                s.close()
            except OSError:
                pass
            time.sleep(2)
            s = connect(o.host, pw)
            continue
        if a % (256 * SECTOR) == 0 or a == SIZE:
            print(f"\r{a * 100 // SIZE:3d}%  zapisane {written}  identyczne {same}  {time.time() - t0:.0f} s", end="", flush=True)
    s.close()
    print(f"\ngotowe: zapisanych sektorów {written}, identycznych {same}, ponowień {retries}")
    print("SHA-256 obrazu:", hashlib.sha256(data).hexdigest())


if __name__ == "__main__":
    main()
