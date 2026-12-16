#!/usr/bin/env python3
"""Write an AmigaOS icon file (NAME.info) in the classic DiskObject format.

usage: gen_icon.py NAME [--type tool|project|drawer|disk] [--stack N]
                        [--tool DEFAULT_TOOL] [--tt TOOLTYPE]... [--window SPEC]
                        [--glow | --newicon]

--glow adds a colour picture as a GlowIcon (the FORM ICON of OS 3.5 and later),
--newicon as NewIcons tool types: a 40x30 disc, four colours, colour 0 clear.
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


CPAL = [(0, 0, 0), (0xC8, 0x64, 0x32), (0x32, 0xA0, 0xC8), (0x80, 0x40, 0xC0)]


def picture():
    """40x30, colour 0 around a disc: colour 3 its rim, 1 its top half, 2 the bottom"""
    w, h = 40, 30
    px = []
    for y in range(h):
        for x in range(w):
            d = (x - 20) ** 2 + (y - 15) ** 2
            px.append(0 if d > 13 ** 2 else 3 if d > 11 ** 2 else 1 if y < 15 else 2)
    return w, h, px


def rle_literal(values, depth):
    """GlowIcon run-length coding with literal runs only (count byte c < 128: c+1 values)"""
    bits = []
    for i in range(0, len(values), 128):
        run = values[i:i + 128]
        bits += [(len(run) - 1) >> (7 - k) & 1 for k in range(8)]
        for v in run:
            bits += [v >> (depth - 1 - k) & 1 for k in range(depth)]
    bits += [0] * (-len(bits) % 8)
    return bytes(int("".join(map(str, bits[i:i + 8])), 2) for i in range(0, len(bits), 8))


def chunk(tag, data):
    return tag + struct.pack(">I", len(data)) + data + (b"\0" if len(data) & 1 else b"")


def glow():
    w, h, px = picture()
    img = rle_literal(px, 2)
    pal = rle_literal([c for rgb in CPAL for c in rgb], 8)
    face = struct.pack(">BBBBH", w - 1, h - 1, 0, 0, len(CPAL) * 3 - 1)
    imag = struct.pack(">BBBBBBHH", 0, len(CPAL) - 1, 3, 1, 1, 2, len(img) - 1, len(pal) - 1) + img + pal
    body = b"ICON" + chunk(b"FACE", face) + chunk(b"IMAG", imag)
    return b"FORM" + struct.pack(">I", len(body)) + body


def ni_chars(bits):
    """NewIcons: 7 bits a character, 0x20-0x6F and 0xA1-0xD0"""
    bits = bits + [0] * (-len(bits) % 7)
    out = ""
    for i in range(0, len(bits), 7):
        v = int("".join(map(str, bits[i:i + 7])), 2)
        out += chr(v + 0x20 if v < 80 else v + 0x51)
    return out


def newicon():
    w, h, px = picture()
    head = "B" + chr(w + 0x21) + chr(h + 0x21) + chr((len(CPAL) >> 6) + 0x21) + chr((len(CPAL) & 63) + 0x21)
    head += ni_chars([c >> (7 - k) & 1 for rgb in CPAL for c in rgb for k in range(8)])
    lines = ["IM1=" + head]
    # each line starts a new bit stream: 112 pixels of 2 bits fill 32 characters exactly
    for i in range(0, len(px), 112):
        lines.append("IM1=" + ni_chars([v >> (1 - k) & 1 for v in px[i:i + 112] for k in range(2)]))
    return lines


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
    ap.add_argument("--glow", action="store_true")
    ap.add_argument("--newicon", action="store_true")
    ap.add_argument("--pos", help="X,Y: the icon's place in its drawer (default: none)")
    a = ap.parse_args()
    if a.newicon:
        a.tt += ["*** DON'T EDIT THE FOLLOWING LINES!! ***"] + newicon()
    t = TYPES[a.type]
    w, h, img = image()
    drawer = t in (1, 2)
    # Gadget: next, left, top, w, h, flags, activation, type, render, select, text, mutex, special, id, userdata
    gadget = struct.pack(">IhhhhHHHIIIIIHI", 0, 0, 0, w, h, 5, 3, 1, 1, 0, 0, 0, 0, 0, 1)
    dob = struct.pack(">HH", 0xE310, 1) + gadget + struct.pack(">BB", t, 0)
    x, y = (int(v) for v in a.pos.split(",")) if a.pos else (-2**31, -2**31)
    dob += struct.pack(">IIiiIII", 1 if a.tool else 0, 1 if a.tt else 0, x, y, 1 if drawer else 0,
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
    if a.glow:
        out += glow()
    with open(a.name + ".info", "wb") as f:
        f.write(out)


if __name__ == "__main__":
    main()
