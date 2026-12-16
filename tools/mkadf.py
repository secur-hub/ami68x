#!/usr/bin/env python3
"""Make an Amiga disk image (ADF, or an HDF of any size) with the OFS or FFS
file system, and copy host files and directories into it.

  mkadf.py disk.adf [-n NAME] [--ofs] [--intl] [--size BYTES] [host[=amiga/path]]...

Without --size it is a 880 KB double density floppy.  A host directory is
copied with everything in it; "host=path" puts it at that path on the disk.
"""
import argparse
import os
import struct
import sys
import time

BS = 512
HT = BS // 4 - 56            # 72 hash slots
T_HEADER, T_DATA, T_LIST = 2, 8, 16
ST_ROOT, ST_USERDIR, ST_FILE = 1, 2, -3


def amiga_now():
    t = time.time()
    local = int(t) + time.localtime(t).tm_gmtoff - 252460800   # 1978-01-01
    local = max(local, 0)
    return local // 86400, (local % 86400) // 60, (local % 60) * 50


class Disk:
    def __init__(self, nblocks, ffs, intl, name):
        self.n = nblocks
        self.ffs = ffs
        self.intl = intl
        self.dsz = BS if ffs else BS - 24
        self.blocks = {}
        self.meta = set()            # header and list blocks: they get a checksum
        self.used = set([0, 1])
        self.root = (nblocks - 1 + 2) // 2
        self.used.add(self.root)
        self.now = amiga_now()
        bits = nblocks - 2
        self.nbm = (bits + (BS // 4 - 1) * 32 - 1) // ((BS // 4 - 1) * 32)
        self.bm = [self.alloc(self.root) for _ in range(self.nbm)]
        # past 25 bitmap blocks (some 50 MB): bitmap extension blocks, each
        # with 127 more and the next extension block last
        rest = self.bm[25:]
        self.bmext = [self.alloc(self.root) for _ in range((len(rest) + BS // 4 - 2) // (BS // 4 - 1))]
        for k, e in enumerate(self.bmext):
            b = bytearray(BS)
            for j, p in enumerate(rest[k * (BS // 4 - 1):(k + 1) * (BS // 4 - 1)]):
                self.put(b, 4 * j, p)
            self.put(b, BS - 4, self.bmext[k + 1] if k + 1 < len(self.bmext) else 0)
            self.blocks[e] = b
        root = bytearray(BS)
        self.put(root, 0, T_HEADER)
        self.put(root, 12, HT)
        self.put(root, BS - 200, 0xFFFFFFFF)
        for i, b in enumerate(self.bm[:25]):
            self.put(root, BS - 196 + 4 * i, b)
        if self.bmext:
            self.put(root, BS - 96, self.bmext[0])
        for off in (BS - 92, BS - 40, BS - 28):
            self.stamp(root, off)
        self.setname(root, name)
        self.put(root, BS - 4, ST_ROOT)
        self.blocks[self.root] = root
        self.meta.add(self.root)

    @staticmethod
    def put(b, off, v):
        struct.pack_into(">I", b, off, v & 0xFFFFFFFF)

    @staticmethod
    def get(b, off):
        return struct.unpack_from(">I", b, off)[0]

    def stamp(self, b, off):
        for k, v in enumerate(self.now):
            self.put(b, off + 4 * k, v)

    def setname(self, b, name):
        n = name.encode("latin-1")[:30]
        b[BS - 80] = len(n)
        b[BS - 79:BS - 79 + len(n)] = n

    def alloc(self, hint):
        for b in list(range(hint, self.n)) + list(range(2, hint)):
            if b not in self.used:
                self.used.add(b)
                return b
        sys.exit("mkadf: the disk is full")

    def upper(self, c):
        if 97 <= c <= 122 or (self.intl and 224 <= c <= 254 and c != 247):
            return c - 32
        return c

    def hash(self, name):
        n = name.encode("latin-1")
        h = len(n)
        for c in n:
            h = (h * 13 + self.upper(c)) & 0x7FF
        return h % HT

    def lookup(self, d, name):
        key = self.get(self.blocks[d], 24 + 4 * self.hash(name))
        while key:
            b = self.blocks[key]
            n = bytes(b[BS - 79:BS - 79 + b[BS - 80]]).decode("latin-1")
            if n.upper() == name.upper():
                return key
            key = self.get(b, BS - 16)
        return 0

    def link(self, d, key, hdr):
        slot = 24 + 4 * self.hash(bytes(hdr[BS - 79:BS - 79 + hdr[BS - 80]]).decode("latin-1"))
        db = self.blocks[d]
        first = self.get(db, slot)
        self.put(hdr, BS - 12, d)
        if not first or first > key:           # chains sorted by block number
            self.put(hdr, BS - 16, first)
            self.put(db, slot, key)
        else:
            prev = first
            while True:
                nx = self.get(self.blocks[prev], BS - 16)
                if not nx or nx > key:
                    self.put(hdr, BS - 16, nx)
                    self.put(self.blocks[prev], BS - 16, key)
                    break
                prev = nx
        self.blocks[key] = hdr

    def header(self, d, name, sectype):
        key = self.alloc(self.root)
        h = bytearray(BS)
        self.put(h, 0, T_HEADER)
        self.put(h, 4, key)
        self.stamp(h, BS - 92)
        self.setname(h, name)
        self.put(h, BS - 4, sectype)
        self.link(d, key, h)
        self.meta.add(key)
        return key

    def mkdir(self, path):
        d = self.root
        for part in [p for p in path.split("/") if p]:
            k = self.lookup(d, part)
            if not k:
                k = self.header(d, part, ST_USERDIR)
            d = k
        return d

    def write(self, path, data):
        parts = [p for p in path.split("/") if p]
        d = self.mkdir("/".join(parts[:-1]))
        if self.lookup(d, parts[-1]):
            sys.exit("mkadf: %s is there twice" % path)
        key = self.header(d, parts[-1], ST_FILE)
        h = self.blocks[key]
        nblk = (len(data) + self.dsz - 1) // self.dsz
        blk = []
        for _ in range(nblk):
            blk.append(self.alloc(blk[-1] + 1 if blk else key + 1))
        for i, b in enumerate(blk):
            chunk = data[i * self.dsz:(i + 1) * self.dsz]
            if self.ffs:
                self.blocks[b] = bytearray(chunk.ljust(BS, b"\0"))
            else:
                db = bytearray(BS)
                self.put(db, 0, T_DATA)
                self.put(db, 4, key)
                self.put(db, 8, i + 1)
                self.put(db, 12, len(chunk))
                self.put(db, 16, blk[i + 1] if i + 1 < nblk else 0)
                db[24:24 + len(chunk)] = chunk
                self.blocks[b] = db
                self.sum(db)
        tables = [h]
        nx = (max(nblk - HT, 0) + HT - 1) // HT
        exts = [self.alloc(key) for _ in range(nx)]
        for j, e in enumerate(exts):
            x = bytearray(BS)
            self.put(x, 0, T_LIST)
            self.put(x, 4, e)
            self.put(x, BS - 12, key)
            self.put(x, BS - 4, ST_FILE)
            self.blocks[e] = x
            self.meta.add(e)
            tables.append(x)
        for t, tb in enumerate(tables):
            part = blk[t * HT:(t + 1) * HT]
            for i, b in enumerate(part):
                self.put(tb, 24 + 4 * (HT - 1 - i), b)
            self.put(tb, 8, len(part))
            self.put(tb, BS - 8, exts[t] if t < len(exts) else 0)
        self.put(h, 16, blk[0] if blk else 0)
        self.put(h, BS - 188, len(data))

    @staticmethod
    def sum(b):
        struct.pack_into(">I", b, 20, 0)
        s = sum(struct.unpack(">%dI" % (BS // 4), bytes(b))) & 0xFFFFFFFF
        struct.pack_into(">I", b, 20, (-s) & 0xFFFFFFFF)

    def image(self, boot):
        out = bytearray(self.n * BS)
        out[0:4] = boot
        for k, b in self.blocks.items():
            if k in self.meta:
                self.sum(b)
            out[k * BS:(k + 1) * BS] = b
        per = BS // 4 - 1
        for i, bb in enumerate(self.bm):
            longs = [0] * per
            for j in range(per * 32):
                blkno = 2 + i * per * 32 + j
                if blkno < self.n and blkno not in self.used:
                    longs[j // 32] |= 1 << (j % 32)
            data = struct.pack(">%dI" % per, *longs)
            s = (-sum(longs)) & 0xFFFFFFFF
            out[bb * BS:(bb + 1) * BS] = struct.pack(">I", s) + data
        return bytes(out)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("image")
    ap.add_argument("files", nargs="*")
    ap.add_argument("-n", "--name", default="Empty")
    ap.add_argument("--ofs", action="store_true", help="the old file system (default: FFS)")
    ap.add_argument("--intl", action="store_true", help="international names (DOS\\2, DOS\\3)")
    ap.add_argument("--size", type=int, default=901120, help="bytes (default: 880 KB)")
    a = ap.parse_args()
    ffs = not a.ofs
    n = a.size // BS
    if n not in (1760, 3520):
        n -= n % 32                 # an HDF: whole cylinders of 32 blocks, as WinUAE counts them
    d = Disk(n, ffs, a.intl, a.name)
    for spec in a.files:
        host, _, dest = spec.partition("=")
        dest = dest or os.path.basename(host.rstrip("/"))
        if os.path.isdir(host):
            for top, dirs, files in os.walk(host):
                rel = os.path.relpath(top, host)
                base = dest if rel == "." else dest + "/" + rel
                d.mkdir(base)
                for f in sorted(files):
                    with open(os.path.join(top, f), "rb") as fp:
                        d.write(base + "/" + f, fp.read())
        else:
            with open(host, "rb") as fp:
                d.write(dest, fp.read())
    boot = b"DOS" + bytes([(1 if ffs else 0) | (2 if a.intl else 0)])
    with open(a.image, "wb") as fp:
        fp.write(d.image(boot).ljust(a.size, b"\0"))


if __name__ == "__main__":
    main()
