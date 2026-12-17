#!/usr/bin/env python3
"""Make the images for tests/whd/kick.s (tests/run_whd.sh): not a Kickstart,
256 KB of test code with a CRC16 of $C0DE, written as

  plain      the image as it is
  swapped    the image with the bytes of each word swapped (a dump)
  encrypted  "AMIROMTYPE1" and the image XORed with a key (rom.key beside it)
  other      another image (another CRC16)

usage: whdkick.py <kind> <file> [rom.key]"""
import os, struct, sys

def crc16(b, crc=0):
    for x in b:
        crc ^= x
        for _ in range(8):
            crc = (crc >> 1) ^ 0xA001 if crc & 1 else crc >> 1
    return crc

def image(want=0xC0DE):
    r = bytearray(0x40000)
    r[0:2] = b"\x11\x11"
    r[2:8] = bytes.fromhex("4EF900FC00D2")          # jmp $FC00D2
    struct.pack_into(">L", r, 0x10, 0x12345678)
    r[0xD2:0xE2] = bytes.fromhex("43FAFF2C" "203900FC0010" "4EF900FC0200")  # lea (-$D4,pc),a1; move.l $FC0010,d0; jmp $FC0200
    r[0x200:0x206] = bytes.fromhex("4AFC4AFC4AFC")   # ILLEGAL, patched into a jmp
    for i in range(0x300, 0x40000 - 2):
        r[i] = (i * 7 + (i >> 8)) & 0xFF
    c = crc16(r[:-2])
    for v in range(0x10000):                         # the last word: the CRC16 wanted
        if crc16(bytes((v >> 8, v & 0xFF)), c) == want:
            struct.pack_into(">H", r, 0x3FFFE, v)
            return bytes(r)
    raise SystemExit("no word gives the CRC16")

kind, out = sys.argv[1], sys.argv[2]
img = image(0xBEEF if kind == "other" else 0xC0DE)
if kind == "swapped":
    img = bytes(img[i ^ 1] for i in range(len(img)))
elif kind == "encrypted":
    key = bytes((i * 131 + 17) & 0xFF for i in range(1789))
    if len(sys.argv) > 3:
        open(sys.argv[3], "wb").write(key)
    img = b"AMIROMTYPE1" + bytes(x ^ key[i % len(key)] for i, x in enumerate(img))
open(out, "wb").write(img)
