#!/usr/bin/env python3
"""Write an LhA archive (.lha), as Amiga LhA does: methods -lh0- (stored) and
-lh5-/-lh6-/-lh7- (LZSS with static Huffman blocks), header levels 0, 1 and 2.
Made for the tests of ami68x's own LhA reader (src/lha.c): an archive written
here can be checked with any other LhA tool (lha t, Lhasa).

    gen_lha.py out.lha [--method lh5] [--level 2] [--append] file...

Members are stored under the paths given ('/' separated)."""
import argparse, heapq, os, struct

DICBIT = {"lh5": 13, "lh6": 15, "lh7": 16}
NC, NT, TBIT, CBIT = 510, 19, 5, 9


def crc16(data):
    c = 0
    for b in data:
        c ^= b
        for _ in range(8):
            c = (c >> 1) ^ 0xA001 if c & 1 else c >> 1
    return c


class Bits:
    def __init__(self):
        self.out, self.acc, self.n = bytearray(), 0, 0

    def put(self, v, k):
        for i in range(k - 1, -1, -1):
            self.acc = self.acc << 1 | (v >> i) & 1
            self.n += 1
            if self.n == 8:
                self.out.append(self.acc)
                self.acc, self.n = 0, 0

    def done(self):
        if self.n:
            self.out.append(self.acc << (8 - self.n))
        return bytes(self.out)


def huff_lengths(freq, limit=16):
    """Huffman code lengths of the symbols that occur (none longer than limit)"""
    used = [i for i, f in enumerate(freq) if f]
    lens = [0] * len(freq)
    if len(used) < 2:
        return lens
    f = list(freq)
    while True:
        heap = [(f[i], i, (i,)) for i in used]
        heapq.heapify(heap)
        depth = dict.fromkeys(used, 0)
        k = len(freq)
        while len(heap) > 1:
            a, b = heapq.heappop(heap), heapq.heappop(heap)
            for s in a[2] + b[2]:
                depth[s] += 1
            heapq.heappush(heap, (a[0] + b[0], k, a[2] + b[2]))
            k += 1
        if max(depth.values()) <= limit:
            for s, d in depth.items():
                lens[s] = d
            return lens
        f = [(x + 1) // 2 if x else 0 for x in f]     # flatter, so shorter


def canonical(lens):
    """the codes of canonical Huffman lengths: shorter first, then by symbol"""
    codes, code = [0] * len(lens), 0
    for l in range(1, 17):
        for s, sl in enumerate(lens):
            if sl == l:
                codes[s] = code
                code += 1
        code <<= 1
    return codes


class Tree:
    """a table of the block: its lengths and codes, or one symbol with no code"""
    def __init__(self, freq):
        self.lens = huff_lengths(freq)
        used = [i for i, f in enumerate(freq) if f]
        self.single = used[0] if len(used) == 1 else (0 if not used else None)
        self.codes = canonical(self.lens)

    def put(self, bits, s):
        if self.single is None:
            bits.put(self.codes[s], self.lens[s])


def put_pt(bits, tree, nn, nbit, special):
    if tree.single is not None:
        bits.put(0, nbit)
        bits.put(tree.single, nbit)
        return
    n = max(i for i, l in enumerate(tree.lens) if l) + 1
    bits.put(n, nbit)
    i = 0
    while i < n:
        l = tree.lens[i]
        if l <= 6:
            bits.put(l, 3)
        else:
            bits.put(7, 3)
            bits.put((1 << (l - 7)) - 1 << 1, l - 6)    # l-7 ones, then a zero
        i += 1
        if i == special:
            z = 0
            while z < 3 and i + z < n and tree.lens[i + z] == 0:
                z += 1
            bits.put(z, 2)
            i += z


def c_len_symbols(lens):
    """the C table's lengths as T symbols: (symbol, extra bits, extra width)"""
    n = max(i for i, l in enumerate(lens) if l) + 1
    out, i = [], 0
    while i < n:
        if lens[i]:
            out.append((lens[i] + 2, 0, 0))
            i += 1
            continue
        z = 0
        while i + z < n and lens[i + z] == 0:
            z += 1
        i += z
        while z:
            if z <= 2:
                out.append((0, 0, 0)); z -= 1
            elif z <= 18:
                out.append((1, z - 3, 4)); z = 0
            elif z == 19:
                out.append((0, 0, 0)); out.append((1, 15, 4)); z = 0
            else:
                k = min(z, 20 + 511)
                out.append((2, k - 20, 9)); z -= k
    return n, out


def lzss(data, dicbit):
    """(literal) or (length, distance - 1): matches of 3 to 256 bytes"""
    window, out, heads, i = 1 << dicbit, [], {}, 0
    while i < len(data):
        best, bpos = 0, 0
        if i + 3 <= len(data):
            key = data[i:i + 3]
            for p in reversed(heads.get(key, [])[-64:]):
                if i - p > window - 1:
                    break
                l = 0
                while l < 256 and i + l < len(data) and data[p + l] == data[i + l]:
                    l += 1
                if l > best:
                    best, bpos = l, p
                    if l == 256:
                        break
        step = best if best >= 3 else 1
        for k in range(i, min(i + step, len(data) - 2)):
            heads.setdefault(data[k:k + 3], []).append(k)
        out.append((best, i - bpos - 1) if best >= 3 else (data[i],))
        i += step
    return out


def compress(data, method):
    dicbit = DICBIT[method]
    np, pbit = dicbit + 1, 4 if dicbit == 13 else 5
    toks = lzss(data, dicbit)
    bits = Bits()
    for b0 in range(0, len(toks), 65535):
        block = toks[b0:b0 + 65535]
        cf, pf = [0] * NC, [0] * np
        for t in block:
            if len(t) == 1:
                cf[t[0]] += 1
            else:
                cf[t[0] + 253] += 1
                pf[t[1].bit_length()] += 1
        ct, pt = Tree(cf), Tree(pf)
        bits.put(len(block), 16)
        if ct.single is not None:              # one symbol: no lengths to send
            tt = Tree([1] + [0] * (NT - 1))
            put_pt(bits, tt, NT, TBIT, 3)
            bits.put(0, CBIT)
            bits.put(ct.single, CBIT)
        else:
            n, syms = c_len_symbols(ct.lens)
            tf = [0] * NT
            for s, _, _ in syms:
                tf[s] += 1
            tt = Tree(tf)
            put_pt(bits, tt, NT, TBIT, 3)
            bits.put(n, CBIT)
            for s, v, w in syms:
                tt.put(bits, s)
                if w:
                    bits.put(v, w)
        put_pt(bits, pt, np, pbit, -1)
        for t in block:
            if len(t) == 1:
                ct.put(bits, t[0])
            else:
                ct.put(bits, t[0] + 253)
                j = t[1].bit_length()
                pt.put(bits, j)
                if j > 1:
                    bits.put(t[1] & ((1 << (j - 1)) - 1), j - 1)
    return bits.done()


def member(path, data, method, level):
    packed = data if method == "lh0" else compress(data, method)
    if method != "lh0" and len(packed) >= len(data):
        method, packed = "lh0", data                 # as LhA does: stored when it does not shrink
    m = ("-%s-" % method).encode()
    crc = crc16(data)
    d, _, n = path.rpartition("/")
    name, dirb = n.encode("latin-1"), d.replace("/", "\xff").encode("latin-1") + (b"\xff" if d else b"")
    if level == 0:
        nm = path.replace("/", "\\").encode("latin-1")
        body = m + struct.pack("<IIIBB", len(packed), len(data), 0x5A210000, 0x20, 0) + bytes([len(nm)]) + nm + struct.pack("<H", crc)
        return bytes([len(body), sum(body) & 0xFF]) + body + packed
    # extended headers (levels 1, 2): [type][data][size of the next one]
    exts = ([b"\x01" + name] if level == 2 else []) + ([b"\x02" + dirb] if d else [])
    sizes = [len(e) + 2 for e in exts] + [0]
    chain = b"".join(e + struct.pack("<H", sizes[k + 1]) for k, e in enumerate(exts))
    if level == 1:                                   # the name in the base header; packed size counts the extensions
        body = m + struct.pack("<IIIBB", len(packed) + len(chain), len(data), 0x5A210000, 0x20, 1) + bytes([len(name)]) + name \
            + struct.pack("<H", crc) + b"A" + struct.pack("<H", sizes[0])
        return bytes([len(body), sum(body) & 0xFF]) + body + chain + packed
    head = m + struct.pack("<IIIBB", len(packed), len(data), 1700000000, 0x20, 2) + struct.pack("<H", crc) + b"A" + struct.pack("<H", sizes[0])
    return struct.pack("<H", 2 + len(head) + len(chain)) + head + chain + packed


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("archive")
    ap.add_argument("files", nargs="+")
    ap.add_argument("--method", default="lh5", choices=["lh0", "lh5", "lh6", "lh7"])
    ap.add_argument("--level", type=int, default=2, choices=[0, 1, 2])
    ap.add_argument("--append", action="store_true")
    ap.add_argument("-C", dest="root", default=".", help="the files' paths are relative to this directory")
    a = ap.parse_args()
    out = b""
    if a.append and os.path.exists(a.archive):
        with open(a.archive, "rb") as f:
            out = f.read()
        if out.endswith(b"\0"):
            out = out[:-1]                           # the end mark
    for p in a.files:
        with open(os.path.join(a.root, p), "rb") as f:
            out += member(p, f.read(), a.method, a.level)
    with open(a.archive, "wb") as f:
        f.write(out + b"\0")


if __name__ == "__main__":
    main()
