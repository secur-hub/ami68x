#!/usr/bin/env python3
"""Convert an m68k ELF executable linked at address 0 with --emit-relocs
(see tests/amiga/amiga.ld) into an AmigaDOS hunk executable.

Layout: one CODE hunk holding text+data, one BSS hunk; every absolute
R_68K_32 relocation becomes a HUNK_RELOC32 entry.

usage: elf2hunk.py in.elf out
"""
import struct, sys
from elftools.elf.elffile import ELFFile
from elftools.elf.relocation import RelocationSection

HUNK_HEADER, HUNK_CODE, HUNK_BSS, HUNK_RELOC32, HUNK_END = 0x3F3, 0x3E9, 0x3EB, 0x3EC, 0x3F2
R_68K_32 = 1
R_68K_PC_TYPES = {4, 5, 6}  # PC32/PC16/PC8: already resolved by the final link


def main(src, dst):
    elf = ELFFile(open(src, "rb"))
    alloc = [s for s in elf.iter_sections() if s["sh_flags"] & 2 and s["sh_size"] > 0]
    progbits = [s for s in alloc if s["sh_type"] != "SHT_NOBITS"]
    nobits = [s for s in alloc if s["sh_type"] == "SHT_NOBITS"]
    code_end = max((s["sh_addr"] + s["sh_size"] for s in progbits), default=0)
    bss_start = min((s["sh_addr"] for s in nobits), default=code_end)
    bss_end = max((s["sh_addr"] + s["sh_size"] for s in nobits), default=code_end)
    if bss_start < code_end:
        sys.exit("BSS overlaps code")
    code = bytearray((code_end + 3) & ~3)
    for s in progbits:
        code[s["sh_addr"]:s["sh_addr"] + s["sh_size"]] = s.data()

    relocs = {0: [], 1: []}
    for sec in elf.iter_sections():
        if not isinstance(sec, RelocationSection):
            continue
        target = elf.get_section(sec["sh_info"])
        if not target["sh_flags"] & 2:
            continue
        symtab = elf.get_section(sec["sh_link"])
        for r in sec.iter_relocations():
            t = r["r_info_type"]
            if t in R_68K_PC_TYPES or t == 0:
                continue
            if t != R_68K_32:
                sys.exit("unsupported relocation type %d" % t)
            off = r["r_offset"]
            if off + 4 > len(code):
                sys.exit("relocation outside code at %x" % off)
            value = struct.unpack(">I", code[off:off + 4])[0]
            sym = symtab.get_symbol(r["r_info_sym"])
            # the linked value is an absolute address in our 0-based image;
            # anything at or past the BSS start (incl. one-past-the-end
            # pointers) belongs to the BSS hunk
            hunk = 1 if nobits and value >= bss_start else 0
            if hunk == 1:
                struct.pack_into(">I", code, off, value - bss_start)
            relocs[hunk].append(off)

    out = bytearray()
    w = lambda v: out.extend(struct.pack(">I", v))
    nh = 2 if nobits else 1
    w(HUNK_HEADER); w(0); w(nh); w(0); w(nh - 1)
    w(len(code) // 4)
    if nobits:
        w(((bss_end - bss_start) + 3) // 4)
    w(HUNK_CODE); w(len(code) // 4); out.extend(code)
    if relocs[0] or relocs[1]:
        w(HUNK_RELOC32)
        for h in (0, 1):
            if relocs[h]:
                w(len(relocs[h])); w(h)
                for o in sorted(relocs[h]):
                    w(o)
        w(0)
    w(HUNK_END)
    if nobits:
        w(HUNK_BSS); w(((bss_end - bss_start) + 3) // 4); w(HUNK_END)
    open(dst, "wb").write(out)


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
