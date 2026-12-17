#!/usr/bin/env python3
"""Make the files for tests/whd/delta.s (tests/run_whd.sh): src.bin, dst.bin
and d.wdlt, a WDelta file (the format of Bert Jahn's WDelta, Aminet
util/cli/WDelta.lha) that turns src.bin into dst.bin, written here with
all four commands and both length forms. The kind of d.wdlt:

  good   the right one
  header the header's CRC16 wrong: TDREASON_WDLTWD
  input  for another src.bin: TDREASON_WDLTIN
  short  commands for less output than the header says: TDREASON_WDLTAPPLY
  output the output's CRC16 wrong: TDREASON_WDLTOUT

usage: whddelta.py <kind> <dir>"""
import os, struct, sys

def crc16(b):
    crc = 0
    for x in b:
        crc ^= x
        for _ in range(8):
            crc = (crc >> 1) ^ 0xA001 if crc & 1 else crc >> 1
    return crc

COPY, REPLACE, INSERT, SKIP = 0, 1, 2, 3

def cmd(kind, n):
    """one command for n bytes (1..8224)"""
    if n <= 32:
        return bytes([kind << 5 | (n - 1)])
    m = n - 1 - 32
    return bytes([0x80 | kind << 5 | m >> 8, m & 0xFF])

def build(src):
    ops = [(COPY, 20), (REPLACE, b"ami68x"), (COPY, 300), (SKIP, 40), (INSERT, bytes(range(200))),
           (COPY, 33), (REPLACE, bytes(1000)), (SKIP, 5), (COPY, 2000), (INSERT, b"!"), (COPY, 590)]
    out, d, i = bytearray(), bytearray(), 0
    for kind, x in ops:
        n = x if isinstance(x, int) else len(x)
        d += cmd(kind, n)
        if kind == COPY: out += src[i:i + n]; i += n
        elif kind == REPLACE: d += x; out += x; i += n
        elif kind == INSERT: d += x; out += x
        else: i += n
    return bytes(out), bytes(d)

def wdelta(src, out, d, lenout=None, crcout=None, badhead=False):
    h = struct.pack(">LLLHHH", len(src), len(out) if lenout is None else lenout, len(d),
                    crc16(src), crc16(out) if crcout is None else crcout, crc16(d))
    hc = crc16(h) ^ (1 if badhead else 0)
    return b"WDLT" + h + struct.pack(">H", hc) + d

kind, dir = sys.argv[1], sys.argv[2]
src = bytes((i * 37 + (i >> 7)) & 0xFF for i in range(4000))
out, d = build(src)
if kind == "good": w = wdelta(src, out, d)
elif kind == "header": w = wdelta(src, out, d, badhead=True)
elif kind == "input": w = wdelta(src[:-1] + b"\x00", out, d)
elif kind == "short": w = wdelta(src, out, d, lenout=len(out) + 10)
elif kind == "output": w = wdelta(src, out, d, crcout=crc16(out) ^ 0x5555)
else: raise SystemExit(__doc__)
for name, data in (("src.bin", src), ("dst.bin", out), ("d.wdlt", w)):
    with open(os.path.join(dir, name), "wb") as f:
        f.write(data)
