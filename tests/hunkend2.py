"""Add a second HUNK_END after the first hunk of an AmigaOS executable,
as some 1985 linkers did (MetaComCo's ABasiC): AmigaOS's LoadSeg counts
hunks at CODE/DATA/BSS, so the file still loads. Usage: hunkend2.py file"""
import struct, sys

d = bytearray(open(sys.argv[1], 'rb').read())
L = lambda p: struct.unpack('>I', d[p:p + 4])[0]
assert L(0) == 0x3F3 and L(4) == 0
first, last = L(12), L(16)
p = 20 + 4 * (last - first + 1)
while True:
    t = L(p) & 0x3FFFFFFF
    p += 4
    if t in (0x3E9, 0x3EA):
        p += 4 + 4 * L(p)
    elif t == 0x3EB:
        p += 4
    elif t == 0x3EC:
        while L(p):
            p += 8 + 4 * L(p)
        p += 4
    elif t in (0x3F7, 0x3FC):                     # RELOC32SHORT: 16-bit words
        W = lambda q: struct.unpack('>H', d[q:q + 2])[0]
        while W(p):
            p += 4 + 2 * W(p)
        p += 2
        p += p & 2                                # long-aligned
    elif t == 0x3F2:
        break
    else:
        sys.exit('unexpected hunk type $%x' % t)
d[p:p] = struct.pack('>I', 0x3F2)
open(sys.argv[1], 'wb').write(d)
