#!/usr/bin/env python3
"""Checks the pace of the picture from AMI68X_WHDPRESLOG (tests/run_whd.sh):
a line a present, "host-ms frame weight".
  whdpres.py log hold K MS   each frame shown K refreshes in a row, a new
                             frame every MS ms (within 2%, steady)
  whdpres.py log blend STEP  at each refresh the picture moves STEP frames
                             (the two last frames mixed), steadily
Frames before 30 are left out (the start). Prints "ok" or what is wrong."""
import statistics as st
import sys

def main():
    path, mode = sys.argv[1], sys.argv[2]
    rows = []
    for line in open(path):
        a, b, c = line.split()
        if int(b) >= 30:
            rows.append((float(a), int(b), int(c)))
    if len(rows) < 50:
        return "only %d presents" % len(rows)
    rows = rows[:-2]                                      # the last frame may be cut short
    if mode == "hold":
        k, ms = int(sys.argv[3]), float(sys.argv[4])
        first, count = {}, {}
        for t, f, _ in rows:
            first.setdefault(f, t)
            count[f] = count.get(f, 0) + 1
        frames = sorted(first)[:-1]
        bad = [f for f in frames if count[f] != k]
        if bad:
            return "%d frames not shown %d times (frame %d: %d)" % (len(bad), k, bad[0], count[bad[0]])
        d = [first[frames[i + 1]] - first[frames[i]] for i in range(len(frames) - 1)]
        if abs(st.mean(d) - ms) > ms * 0.02:
            return "a new frame every %.2f ms, not %.2f" % (st.mean(d), ms)
        if st.pstdev(d) > ms * 0.1:
            return "uneven: %.2f ms apart, sd %.2f" % (st.mean(d), st.pstdev(d))
        return "ok"
    step = float(sys.argv[3])
    pos = [f - 1 + w / 256 for _, f, w in rows]
    s = [pos[i + 1] - pos[i] for i in range(len(pos) - 1)]
    if abs(st.mean(s) - step) > 0.03:
        return "moves %.3f frames a refresh, not %.3f" % (st.mean(s), step)
    if st.pstdev(s) > 0.1:
        return "uneven: sd %.3f" % st.pstdev(s)
    return "ok"

print(main())
