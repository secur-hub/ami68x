#!/usr/bin/env python3
"""Differential test: ami68x CPU core vs Musashi (via the machine68k package).

Random 68020 instructions run on both cores from identical state; registers,
SR, PC and a checksum of low memory must match.

usage: difftest.py [count] [seed]
"""
import random, subprocess, sys, os
import machine68k as M

HERE = os.path.dirname(os.path.abspath(__file__))
COUNT = int(sys.argv[1]) if len(sys.argv) > 1 else 20000
SEED = int(sys.argv[2]) if len(sys.argv) > 2 else 1
rng = random.Random(SEED)

CK_END = 0x40000
EXC_ADDR = 0xF0000

m = M.Machine(M.CPUType.M68020, 2048)
cpu, mem = m.cpu, m.mem
bad_access = [False]
mem.set_invalid_func(lambda *a: bad_access.__setitem__(0, True))
R = M.Register


def xorshift_fill(seed):
    xs = seed or 1
    out = bytearray()
    for _ in range(0x10000 // 4):
        xs ^= (xs << 13) & 0xFFFFFFFF
        xs ^= xs >> 17
        xs ^= (xs << 5) & 0xFFFFFFFF
        out += xs.to_bytes(4, "big")
    return bytes(out)


def fnv(data):
    h = 1469598103934665603
    for b in data:
        h ^= b
        h = (h * 1099511628211) & 0xFFFFFFFFFFFFFFFF
    return h


# Privileged / system instructions: Musashi (user mode) traps, we run them.
def privileged(op):
    if op in (0x007C, 0x027C, 0x0A7C, 0x4E70, 0x4E72, 0x4E73, 0x4E7A, 0x4E7B):
        return True
    if (op & 0xFFC0) in (0x46C0, 0x40C0):  # MOVE to/from SR (from SR allowed on purpose: 68000 code)
        return True
    if (op & 0xFFF0) == 0x4E60:  # MOVE USP
        return True
    return False


def gen_case():
    while True:
        op = rng.getrandbits(16)
        top = op >> 12
        if top in (0xA, 0xF):
            continue
        if privileged(op):
            continue
        if (op & 0xFFF0) == 0x06C0 or (op & 0xF9C0) == 0x00C0 or op in (0x0CFC, 0x0EFC):
            continue  # RTM/CALLM, CMP2/CHK2, CAS2: not used by Amiga software
        break
    words = [op] + [rng.getrandbits(16) for _ in range(9)]
    # bias extension words toward small displacements so operands stay in RAM
    for i in range(1, 10):
        if rng.random() < 0.6:
            words[i] &= 0x00FF if rng.random() < 0.5 else 0x0F0F
    regs = []
    for i in range(8):
        regs.append(rng.getrandbits(32) if rng.random() < 0.5 else rng.getrandbits(8))
    for i in range(8):
        regs.append(0x10000 + (rng.getrandbits(15) & ~1) + 0x800)
    sr = rng.getrandbits(5)
    seed = rng.getrandbits(32) | 1
    return words, regs, sr, seed


def musashi(words, regs, sr, data):
    mem.clear_block(0, CK_END, 0)
    for v in range(256):
        mem.w32(v * 4, EXC_ADDR)
    code = b"".join(w.to_bytes(2, "big") for w in words)
    mem.w_block(0x1000, code)
    mem.w_block(0x10000, data)
    cpu.w_reg(R.SR, 0x2700)
    cpu.w_reg(R.SR, sr)          # user mode
    cpu.w_reg(R.ISP, 0x30000)    # supervisor stack for exceptions
    for i in range(8):
        cpu.w_reg(getattr(R, "D%d" % i), regs[i])
        cpu.w_reg(getattr(R, "A%d" % i), regs[8 + i])
    cpu.w_reg(R.PC, 0x1000)
    bad_access[0] = False
    cpu.execute(1)
    if bad_access[0]:
        return "SEGV"
    pc = cpu.r_reg(R.PC)
    if pc == EXC_ADDR or (cpu.r_reg(R.SR) & 0x2000):
        return "EXC"
    out = [pc, cpu.r_reg(R.SR)]
    out += [cpu.r_reg(getattr(R, "D%d" % i)) for i in range(8)]
    out += [cpu.r_reg(getattr(R, "A%d" % i)) for i in range(8)]
    out.append(fnv(mem.r_block(0, CK_END)))
    return " ".join("%x" % v for v in out)


def main():
    proc = subprocess.Popen([os.path.join(HERE, "cputest")], stdin=subprocess.PIPE,
                            stdout=subprocess.PIPE, text=True)
    stats = {"ok": 0, "skip": 0, "fail": 0, "exc": 0}
    fails = {}
    for n in range(COUNT):
        words, regs, sr, seed = gen_case()
        data = xorshift_fill(seed)
        line = "".join("%04x" % w for w in words) + " " + " ".join("%x" % r for r in regs) + " %x %x\n" % (sr, seed)
        proc.stdin.write(line)
        proc.stdin.flush()
        ours = proc.stdout.readline().strip()
        tag, _, ours = ours.partition(" ")
        if tag != "%x" % seed:
            raise SystemExit("protocol desync: sent seed %x got %r" % (seed, tag + " " + ours))
        ref = musashi(words, regs, sr, data)
        if ref == "SEGV" or ours == "SEGV":
            stats["skip"] += 1
            continue
        if ref not in ("EXC", "SEGV") and ours not in ("EXC", "SEGV"):
            div = (words[0] & 0xF0C0) == 0x80C0 or (words[0] & 0xFFC0) == 0x4C40
            a, b = ref.split(), ours.split()
            if div and int(a[1], 16) & 2:   # overflow: C documented cleared, Musashi keeps it
                a[1] = "%x" % (int(a[1], 16) & ~1); b[1] = "%x" % (int(b[1], 16) & ~1)
                ref, ours = " ".join(a), " ".join(b)
        if ref == ours:
            stats["exc" if ref == "EXC" else "ok"] += 1
            continue
        stats["fail"] += 1
        if (words[0] & 0xF1F0) in (0x8140, 0x8180) and (words[0] & 8):
            stats["fail"] -= 1; stats["skip"] += 1   # PACK/UNPK -(An): old Musashi byte-order bug
            continue
        key = words[0] & 0xF1F8 if (words[0] >> 12) not in (1, 2, 3) else words[0] & 0xF000
        if key not in fails:
            cpu.w_reg(R.PC, 0x1000)
            mem.w_block(0x1000, b"".join(w.to_bytes(2, "big") for w in words))
            try:
                dis = cpu.disassemble(0x1000)
            except Exception as e:
                dis = str(e)
            fails[key] = (words[0], dis, regs, sr, ref, ours, line)
    proc.stdin.close()
    proc.wait()
    print("results:", stats)
    names = "PC SR D0 D1 D2 D3 D4 D5 D6 D7 A0 A1 A2 A3 A4 A5 A6 A7 MEM".split()
    for key, (op, dis, regs, sr, ref, ours, line) in sorted(fails.items())[:60]:
        if os.environ.get('SHOWLINE'): print('   ', line.strip())
        diff = ""
        if ref not in ("EXC", "SEGV") and ours not in ("EXC", "SEGV"):
            a, b = ref.split(), ours.split()
            diff = " ".join("%s: ref=%s ours=%s" % (names[i], a[i], b[i]) for i in range(len(a)) if a[i] != b[i])
        else:
            diff = "ref=%s ours=%s" % (ref[:20], ours[:20])
        print("%04x %-40s ccr=%02x %s" % (op, dis, sr, diff))
    return 1 if stats["fail"] else 0


if __name__ == "__main__":
    sys.exit(main())
