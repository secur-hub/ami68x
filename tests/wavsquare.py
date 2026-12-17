"""Measures the square wave in a WAV saved by ami68x --whdload (AMI68X_WHDWAV):
python3 tests/wavsquare.py file.wav hz left right -> "ok", or what differs.
hz: the frequency expected (within 1%), left/right: the peak expected on
each side (within 1%)."""
import struct
import sys


def main():
    path, hz, pl, pr = sys.argv[1], float(sys.argv[2]), int(sys.argv[3]), int(sys.argv[4])
    try:
        b = open(path, 'rb').read()
    except OSError as e:
        print('no WAV: %s' % e)
        return 1
    rate = struct.unpack('<I', b[24:28])[0]
    n = struct.unpack('<I', b[40:44])[0] // 4
    s = struct.unpack('<%dh' % (2 * n), b[44:44 + 4 * n])
    left, right = s[0::2], s[1::2]
    sound = [i for i, v in enumerate(left) if v]
    if not sound:
        print('silence')
        return 1
    a, z = sound[0], sound[-1]
    rises = [i for i in range(a + 1, z) if left[i] > 0 >= left[i - 1]]
    bad = []
    if len(rises) < 10:
        bad.append('%d periods only' % len(rises))
    else:
        f = (len(rises) - 1) * rate / (rises[-1] - rises[0])
        if abs(f - hz) > hz / 100:
            bad.append('%.1f Hz, expected %.1f' % (f, hz))
    for name, side, want in (('left', left, pl), ('right', right, pr)):
        got = max(side[a:z + 1])
        if abs(got - want) > abs(want) / 100:
            bad.append('%s peak %d, expected %d' % (name, got, want))
    print('; '.join(bad) if bad else 'ok')
    return 1 if bad else 0


sys.exit(main())
