"""Checks the WAV of tests/whd/audio.s (AMI68X_WHDWAV) -> "ok", or what differs.
python3 tests/wavmod.py file.wav per|vol|both|filter|oneshot

per:    the right side holds square waves of 2216.8 and 1108.4 Hz (within
        2%), each a fifth of the periods at least;
vol:    its positive samples are 18288 and 4572 (volumes 64 and 16) only;
both:   both frequencies and both volumes;
        and in these three channel 0 (left) is not heard: every left sample
        is a third of the right one (channel 1 alone, 1/4 across);
filter: the left side, a 2216.8 Hz square wave of peak 18288 through the
        LED's low-pass filter: most samples between the two levels, the
        frequency kept, the peak a little over (a Butterworth rings);
oneshot: the right side, the 2216.8 Hz square wave for 256 words (512
        bytes at period 200: 28.9 ms) once, then silence."""
import struct
import sys

F1, F2 = 3546895 / 1600, 3546895 / 3200
P64, P16 = 18288, 4572


def freqs(side, rate):
    rises = [i for i in range(1, len(side)) if side[i] > 0 >= side[i - 1]]
    return [rate / (b - a) for a, b in zip(rises, rises[1:])]


def share(fs, f):
    return sum(1 for x in fs if abs(x - f) <= f / 50) / max(1, len(fs))


def main():
    path, mode = sys.argv[1], sys.argv[2]
    try:
        b = open(path, 'rb').read()
    except OSError as e:
        print('no WAV: %s' % e)
        return 1
    rate = struct.unpack('<I', b[24:28])[0]
    n = struct.unpack('<I', b[40:44])[0] // 4
    s = struct.unpack('<%dh' % (2 * n), b[44:44 + 4 * n])
    left, right = s[0::2], s[1::2]
    bad = []
    if mode == 'filter':
        sound = [v for v in left if v]
        if len(sound) < 1000:
            print('silence')
            return 1
        mid = sum(1 for v in sound if abs(v) < P64 * 0.95) / len(sound)
        if mid < 0.3:
            bad.append('%.0f%% of the samples between the levels: not filtered' % (mid * 100))
        if share(freqs(left, rate), F1) < 0.8:
            bad.append('the frequency is not %.1f Hz' % F1)
        top = max(sound)
        if not P64 < top < P64 * 1.1:
            bad.append('peak %d, expected a little over %d' % (top, P64))
    elif mode == 'oneshot':
        on = [i for i in range(n) if right[i]]
        if not on:
            print('silence')
            return 1
        ms = (on[-1] - on[0] + 1) * 1000 / rate
        want = 512 * 200 * 1000 / 3546895
        if abs(ms - want) > want / 10:
            bad.append('%.1f ms of sound, expected %.1f' % (ms, want))
        if share(freqs(right[on[0]:on[-1] + 1], rate), F1) < 0.8:
            bad.append('the frequency is not %.1f Hz' % F1)
        if n - on[-1] < rate // 50:
            bad.append('no silence after it: the block repeats')
    else:
        if not any(right):
            print('silence')
            return 1
        heard = [i for i in range(n) if left[i] * 3 != right[i] and abs(left[i] * 3 - right[i]) > 3]
        if heard:
            bad.append('channel 0 is heard (left %d right %d at %d)' % (left[heard[0]], right[heard[0]], heard[0]))
        if mode in ('per', 'both'):
            fs = freqs(right, rate)
            for f in (F1, F2):
                if share(fs, f) < 0.2:
                    bad.append('%.1f Hz: %.0f%% of the periods' % (f, share(fs, f) * 100))
        if mode in ('vol', 'both'):
            pos = sorted(set(v for v in right if v > 0))
            if pos != [P16, P64]:
                bad.append('positive samples %s, expected [%d, %d]' % (pos[:6], P16, P64))
    print('; '.join(bad) if bad else 'ok')
    return 1 if bad else 0


sys.exit(main())
