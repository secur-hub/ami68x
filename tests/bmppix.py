"""Checks pixels of a BMP saved by ami68x (24 or 32 bits, bottom-up or top-down).
python3 tests/bmppix.py file.bmp x,y=RRGGBB ...  -> prints "ok", or what differs."""
import struct
import sys


def main():
    try:
        b = open(sys.argv[1], 'rb').read()
    except OSError as e:
        print('no picture: %s' % e)
        return 1
    off = struct.unpack('<I', b[10:14])[0]
    w, h = struct.unpack('<ii', b[18:26])
    bp = struct.unpack('<H', b[28:30])[0] // 8
    stride = (w * bp + 3) & ~3
    bad = []
    for arg in sys.argv[2:]:
        xy, want = arg.split('=')
        x, y = (int(v) for v in xy.split(','))
        row = abs(h) - 1 - y if h > 0 else y
        o = off + row * stride + x * bp
        got = '%02X%02X%02X' % (b[o + 2], b[o + 1], b[o])
        if got != want.upper():
            bad.append('(%d,%d) %s, expected %s' % (x, y, got, want))
    print('; '.join(bad) if bad else 'ok')
    return 1 if bad else 0


sys.exit(main())
