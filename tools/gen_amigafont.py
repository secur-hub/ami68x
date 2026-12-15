#!/usr/bin/env python3
"""Convert X11 PCF bitmap fonts to Amiga disk fonts, for testing
diskfont.library under ami68x without the copyrighted Amiga fonts.

Writes OUTDIR/NAME.font (a FontContentsHeader listing the sizes) and
OUTDIR/NAME/<ysize> for every input font: an AmigaDOS hunk executable that
starts with "moveq #-1,d0; rts" followed by a DiskFontHeader whose TextFont
points at the glyph strike, tf_CharLoc and (proportional fonts)
tf_CharSpace/tf_CharKern, all relocated with HUNK_RELOC32.

With --prop every glyph is cut down to its ink and spaced one pixel apart,
which turns a fixed-width font into a proportional one.

usage: gen_amigafont.py [--prop] OUTDIR NAME font.pcf[.gz]...
The Schumacher "Clean" fonts (xfonts-base) may be redistributed.
"""
import gzip, io, os, struct, sys
from PIL import PcfFontFile

NT_FONT = 12
DFH_ID, FCH_ID = 0x0F80, 0x0F00
FPF_DISKFONT, FPF_PROPORTIONAL, FPF_DESIGNED = 0x02, 0x20, 0x40


def load(path):
    data = gzip.open(path).read() if path.endswith(".gz") else open(path, "rb").read()
    return PcfFontFile.PcfFontFile(io.BytesIO(data))


def glyph_cells(font, lo, hi):
    """bitmap rows (lists of 0/1) for every char, in a common cell"""
    gl = {}
    asc = desc = width = 0
    for ch in range(lo, hi + 1):
        g = font.glyph[ch] if ch < len(font.glyph) else None
        if not g:
            continue
        (dx, dy), (x0, y0, x1, y1), _, im = g
        asc, desc, width = max(asc, -y0), max(desc, y1), max(width, dx, x1)
        gl[ch] = (x0, y0, im)
    h = asc + desc
    cells = {}
    for ch, (x0, y0, im) in gl.items():
        rows = [[0] * width for _ in range(h)]
        for y in range(im.size[1]):
            for x in range(im.size[0]):
                cy, cx = asc + y0 + y, x0 + x
                if im.getpixel((x, y)) and 0 <= cy < h and 0 <= cx < width:
                    rows[cy][cx] = 1
        cells[ch] = rows
    return cells, width, h, asc


def build(path, name, prop):
    font = load(path)
    lo, hi = 32, 126
    if any(ch < len(font.glyph) and font.glyph[ch] for ch in range(160, 256)):
        hi = 255
    cells, cw, ysize, asc = glyph_cells(font, lo, hi)
    box = [[1 if (x in (0, cw - 2) or y in (1, ysize - 2)) and 0 < y < ysize - 1 and x < cw - 1 else 0
            for x in range(cw)] for y in range(ysize)]
    glyphs, space, kern = [], [], []
    for ch in list(range(lo, hi + 1)) + [None]:              # the last one: "not defined"
        rows = cells.get(ch) if ch is not None else box
        if rows is None:
            rows = box
        if prop and ch != 32:
            cols = [x for x in range(cw) if any(r[x] for r in rows)] or [0]
            a, b = min(cols), max(cols)
            glyphs.append([r[a:b + 1] for r in rows])
            space.append(b - a + 2)
            kern.append(0)
        elif prop:
            glyphs.append([[] for _ in rows])
            space.append(max(3, cw // 2))
            kern.append(0)
        else:
            glyphs.append(rows)
    total = sum(len(g[0]) for g in glyphs)
    modulo = (total + 15) // 16 * 2
    strike = bytearray(modulo * ysize)
    locs, off = [], 0
    for g in glyphs:
        w = len(g[0])
        for y in range(ysize):
            for x in range(w):
                if g[y][x]:
                    bit = off + x
                    strike[y * modulo + bit // 8] |= 0x80 >> (bit % 8)
        locs.append((off << 16) | w)
        off += w

    # the code hunk
    fname = name + ".font"
    out = bytearray(struct.pack(">HH", 0x70FF, 0x4E75))
    relocs = []

    def ptr_at(pos):
        relocs.append(pos)

    hdr = 4
    out += bytes(106)
    tf = hdr + 54
    flags = FPF_DISKFONT | FPF_DESIGNED | (FPF_PROPORTIONAL if prop else 0)
    while len(out) % 4:
        out.append(0)
    data_off = len(out)
    out += strike
    while len(out) % 4:
        out.append(0)
    loc_off = len(out)
    for v in locs:
        out += struct.pack(">I", v)
    sp_off = kern_off = 0
    if prop:
        sp_off = len(out)
        for v in space:
            out += struct.pack(">h", v)
        kern_off = len(out)
        for v in kern:
            out += struct.pack(">h", v)
    while len(out) % 4:
        out.append(0)
    name_off = len(out)
    out += fname.encode() + b"\0"
    while len(out) % 4:
        out.append(0)

    def put(fmt, pos, *v):
        out[pos:pos + struct.calcsize(fmt)] = struct.pack(fmt, *v)

    # DiskFontHeader: Node, FileID, Revision, Segment, Name[32]
    put(">BB", hdr + 8, NT_FONT, 0)
    put(">I", hdr + 10, name_off); ptr_at(hdr + 10)
    put(">HHI", hdr + 14, DFH_ID, 1, 0)
    put("32s", hdr + 22, fname.encode()[:31])
    # TextFont
    put(">BB", tf + 8, NT_FONT, 0)
    put(">I", tf + 10, name_off); ptr_at(tf + 10)
    put(">H", tf + 18, len(out) - tf)                      # mn_Length
    put(">HBBHHHH", tf + 20, ysize, 0, flags, cw, max(asc - 1, 0), 1, 0)
    put(">BB", tf + 32, lo, hi)
    put(">IH", tf + 34, data_off, modulo); ptr_at(tf + 34)
    put(">I", tf + 40, loc_off); ptr_at(tf + 40)
    if prop:
        put(">I", tf + 44, sp_off); ptr_at(tf + 44)
        put(">I", tf + 48, kern_off); ptr_at(tf + 48)

    n = len(out) // 4
    hunk = struct.pack(">IIIIII", 0x3F3, 0, 1, 0, 0, n)
    hunk += struct.pack(">II", 0x3E9, n) + bytes(out)
    hunk += struct.pack(">III", 0x3EC, len(relocs), 0) + b"".join(struct.pack(">I", r) for r in relocs) + struct.pack(">I", 0)
    hunk += struct.pack(">I", 0x3F2)
    return ysize, flags, hunk


def main():
    args = sys.argv[1:]
    prop = "--prop" in args
    args = [a for a in args if a != "--prop"]
    if len(args) < 3:
        sys.exit(__doc__)
    outdir, name, pcfs = args[0], args[1], args[2:]
    os.makedirs(os.path.join(outdir, name), exist_ok=True)
    entries = []
    for p in pcfs:
        ysize, flags, hunk = build(p, name, prop)
        with open(os.path.join(outdir, name, str(ysize)), "wb") as f:
            f.write(hunk)
        entries.append((ysize, flags))
    entries.sort()
    fch = struct.pack(">HH", FCH_ID, len(entries))
    for ysize, flags in entries:
        fch += struct.pack(">256sHBB", ("%s/%d" % (name, ysize)).encode(), ysize, 0, flags)
    with open(os.path.join(outdir, name + ".font"), "wb") as f:
        f.write(fch)
    print("%s.font: sizes %s%s" % (name, ", ".join(str(e[0]) for e in entries), " (proportional)" if prop else ""))


if __name__ == "__main__":
    main()
