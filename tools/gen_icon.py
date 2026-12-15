#!/usr/bin/env python3
"""Write an AmigaOS icon file (NAME.info) in the classic DiskObject format.

usage: gen_icon.py NAME [--type tool|project|drawer|disk] [--stack N]
                        [--tool DEFAULT_TOOL] [--tt TOOLTYPE]... [--window SPEC]
"""
import argparse, struct

TYPES = {"disk": 1, "drawer": 2, "tool": 3, "project": 4}
ART = ["################################",
       "#..............................#",
       "#.##########################...#",
       "#.#........................#...#",
       "#.#..++++..++++..++++......#...#",
       "#.#..+..+..+..+..+..+......#...#",
       "#.#..++++..++++..++++......#...#",
       "#.#........................#...#",
       "#.##########################...#",
       "#..............................#",
       "#..............................#",
       "################################"]


def image():
    w, h, d = 32, len(ART), 2
    planes = bytearray(4 * h * d)
    for y, row in enumerate(ART):
        for x, c in enumerate(row):
            pen = {"#": 1, "+": 3}.get(c, 0)
            for p in range(d):
                if pen & (1 << p):
                    planes[p * 4 * h + y * 4 + x // 8] |= 0x80 >> (x % 8)
    hdr = struct.pack(">hhhhhIBBI", 0, 0, w, h, d, 1, 3, 0, 0)
    return w, h, hdr + bytes(planes)


def string(s):
    b = s.encode("latin-1") + b"\0"
    return struct.pack(">I", len(b)) + b


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("name")
    ap.add_argument("--type", default="tool", choices=TYPES)
    ap.add_argument("--stack", type=int, default=4096)
    ap.add_argument("--tool")
    ap.add_argument("--tt", action="append", default=[])
    ap.add_argument("--window")
    a = ap.parse_args()
    t = TYPES[a.type]
    w, h, img = image()
    drawer = t in (1, 2)
    # Gadget: next, left, top, w, h, flags, activation, type, render, select, text, mutex, special, id, userdata
    gadget = struct.pack(">IhhhhHHHIIIIIHI", 0, 0, 0, w, h, 5, 3, 1, 1, 0, 0, 0, 0, 0, 1)
    dob = struct.pack(">HH", 0xE310, 1) + gadget + struct.pack(">BB", t, 0)
    dob += struct.pack(">IIiiIII", 1 if a.tool else 0, 1 if a.tt else 0, -2**31, -2**31, 1 if drawer else 0,
                       1 if a.window else 0, a.stack)
    out = dob
    if drawer:
        out += bytes(48) + struct.pack(">ii", -2**31, -2**31)      # OldDrawerData
    out += img
    if a.tool:
        out += string(a.tool)
    if a.tt:
        out += struct.pack(">I", 4 * (len(a.tt) + 1)) + b"".join(string(x) for x in a.tt)
    if a.window:
        out += string(a.window)
    if drawer:
        out += struct.pack(">IH", 0, 0)                              # DrawerData2 (OS 2.x)
    with open(a.name + ".info", "wb") as f:
        f.write(out)


if __name__ == "__main__":
    main()
