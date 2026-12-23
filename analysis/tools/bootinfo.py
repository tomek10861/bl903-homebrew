#!/usr/bin/env python3
"""Odczyt nagłówków rozruchowych BL-903 na podstawie SDK lib/ota/fwinfo.h."""
import argparse
import hashlib
import struct
import zlib
from pathlib import Path


def crc16(data):
    crc = 0xffff
    for byte in data:
        crc ^= byte
        for _ in range(8):
            crc = (crc >> 1) ^ (0xa001 if crc & 1 else 0)
    return crc


def inspect(path):
    data = path.read_bytes()
    if len(data) < 184 or data[:4] != bytes.fromhex("69 5a 00 1c"):
        raise ValueError(f"{path} — nieobsługiwany format")
    pos = 0
    for kind, size in [(0x69, 28), (1, 72), (2, 23), (3, 4), (4, 38)]:
        if data[pos] != kind or data[pos + (3 if not pos else 1)] != size:
            raise ValueError(f"Nieznany nagłówek pod {pos:#x}")
        end = pos + size + (2 if not pos else 0)
        if crc16(data[pos:end]) != int.from_bytes(data[end:end+2], 'little'):
            raise ValueError(f"Błąd CRC16 nagłówka pod {pos:#x}")
        pos = end + 2
    load, run, start, length, check = struct.unpack_from('<IIIIH', data, 4)
    mode = struct.unpack_from('<H', data, 26)[0]
    chip, cpu, check32 = struct.unpack_from('<HBI', data, 120)
    customer = struct.unpack_from('<H', data, 133)[0]
    end = start + length
    if start < pos or not length or end > len(data):
        raise ValueError("Zakres kodu poza obrazem lub nachodzi na nagłówki")
    raw = data[start:end]
    print(f"{path} — 5 poprawnych CRC16 nagłówków")
    print(f"CHIP_ID z pliku {chip:#06x}, CPU_ID {cpu}, CustomerID {customer}")
    print(f"AES {bool(mode & 1024)}, CRC {bool(mode & 2048)}")
    print(f"ładowanie {load:#x}, start CPU {run:#x}, plik [{start:#x}, {end:#x})")
    print(f"CRC16 i CRC32 w nagłówkach {check:04x} {check32:08x}")
    print(f"CRC16/MODBUS i CRC32 surowego zakresu {crc16(raw):04x} {zlib.crc32(raw):08x}")
    print("SHA-256 zakresu", hashlib.sha256(raw).hexdigest())
    return data[:end]


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('obraz', type=Path)
    parser.add_argument('porownaj', type=Path, nargs='?')
    args = parser.parse_args()
    try:
        boot = inspect(args.obraz)
        if args.porownaj:
            if boot != inspect(args.porownaj):
                raise ValueError("Obrazy różnią się w części rozruchowej")
            print(f"Identyczne bajty od 0 do {len(boot):#x} wyłącznie")
    except (OSError, ValueError) as error:
        parser.error(str(error))
