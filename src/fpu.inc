/* 68881/68882 FPU (included from cpu.c).
 * Registers are host doubles: precision is IEEE double, not 80-bit extended,
 * which is what Amiga C programs actually need in practice. */
#include <math.h>

enum { FK_GEN = 1, FK_OUT, FK_CTRL, FK_MOVEM, FK_BCC, FK_SCC, FK_DBCC, FK_TRAPCC, FK_SAVE, FK_RESTORE };

#define FPSR_N   0x08000000u
#define FPSR_Z   0x04000000u
#define FPSR_I   0x02000000u
#define FPSR_NAN 0x01000000u

static const int fmt_size[8] = { 4, 4, 12, 12, 2, 8, 1, 0 };

static double ext_to_double(uint32_t a)
{
    uint32_t se = rd16(a);
    uint64_t m = ((uint64_t)rd32(a + 4) << 32) | rd32(a + 8);
    int sign = se >> 15, e = se & 0x7FFF;
    double v;
    if (e == 0x7FFF) v = (m << 1) == 0 ? INFINITY : NAN;
    else if (m == 0) v = 0.0;
    else v = ldexp((double)m, e - 16383 - 63);
    return sign ? -v : v;
}

static void double_to_ext(uint32_t a, double d)
{
    uint32_t se = signbit(d) ? 0x8000 : 0;
    uint64_t m = 0;
    if (isnan(d)) { se |= 0x7FFF; m = 0xC000000000000000ull; }
    else if (isinf(d)) se |= 0x7FFF;
    else if (d != 0) {
        int ex;
        double f = frexp(fabs(d), &ex);
        m = (uint64_t)ldexp(f, 64);
        se |= (uint32_t)(ex - 1 + 16383) & 0x7FFF;
    }
    wr16(a, se); wr16(a + 2, 0);
    wr32(a + 4, (uint32_t)(m >> 32)); wr32(a + 8, (uint32_t)m);
}

static double rd_double(uint32_t a)
{
    uint64_t v = ((uint64_t)rd32(a) << 32) | rd32(a + 4);
    double d; memcpy(&d, &v, 8); return d;
}

static void wr_double(uint32_t a, double d)
{
    uint64_t v; memcpy(&v, &d, 8);
    wr32(a, (uint32_t)(v >> 32)); wr32(a + 4, (uint32_t)v);
}

static void fp_setcc(cpu_t *c, double r)
{
    uint32_t cc = 0;
    if (isnan(r)) cc = FPSR_NAN;
    else {
        if (signbit(r)) cc |= FPSR_N;
        if (r == 0) cc |= FPSR_Z;
        if (isinf(r)) cc |= FPSR_I;
    }
    c->fpsr = (c->fpsr & 0x00FFFFFF) | cc;
}

static int fp_test(cpu_t *c, int cond)
{
    int n = (c->fpsr & FPSR_N) != 0, z = (c->fpsr & FPSR_Z) != 0, nan = (c->fpsr & FPSR_NAN) != 0;
    switch (cond & 15) {
    case 0:  return 0;
    case 1:  return z;
    case 2:  return !(nan || z || n);
    case 3:  return z || !(nan || n);
    case 4:  return n && !(nan || z);
    case 5:  return z || (n && !nan);
    case 6:  return !(nan || z);
    case 7:  return !nan;
    case 8:  return nan;
    case 9:  return nan || z;
    case 10: return nan || !(n || z);
    case 11: return nan || z || !n;
    case 12: return nan || (n && !z);
    case 13: return nan || z || n;
    case 14: return !z;
    default: return 1;
    }
}

static double fp_round(cpu_t *c, double v)
{
    switch ((c->fpcr >> 4) & 3) {
    case 0:  return nearbyint(v);
    case 1:  return trunc(v);
    case 2:  return floor(v);
    default: return ceil(v);
    }
}

static double fp_read_src(cpu_t *c, const insn_t *in, int fmt)
{
    uint32_t v;
    float f;
    switch (fmt) {
    case 0: return (int32_t)ea_read(c, &in->src, 4);
    case 4: return (int16_t)ea_read(c, &in->src, 2);
    case 6: return (int8_t)ea_read(c, &in->src, 1);
    case 1: v = ea_read(c, &in->src, 4); memcpy(&f, &v, 4); return f;
    case 5: return rd_double(ea_addr(c, &in->src, 8));
    case 2: return ext_to_double(ea_addr(c, &in->src, 12));
    }
    guru(c, "FPU packed-decimal format not supported (at $%08x)", in->pc);
}

static int32_t sat(double v, double lo, double hi)
{
    if (isnan(v)) return (int32_t)hi;
    return v < lo ? (int32_t)lo : v > hi ? (int32_t)hi : (int32_t)v;
}

static void fp_write_dst(cpu_t *c, const insn_t *in, int fmt, double d)
{
    float f; uint32_t v;
    switch (fmt) {
    case 0: ea_write(c, &in->dst, 4, (uint32_t)sat(fp_round(c, d), -2147483648.0, 2147483647.0)); return;
    case 4: ea_write(c, &in->dst, 2, (uint32_t)sat(fp_round(c, d), -32768, 32767)); return;
    case 6: ea_write(c, &in->dst, 1, (uint32_t)sat(fp_round(c, d), -128, 127)); return;
    case 1: f = (float)d; memcpy(&v, &f, 4); ea_write(c, &in->dst, 4, v); return;
    case 5: wr_double(ea_addr(c, &in->dst, 8), d); return;
    case 2: double_to_ext(ea_addr(c, &in->dst, 12), d); return;
    }
    guru(c, "FPU packed-decimal format not supported (at $%08x)", in->pc);
}

static double fmovecr(int k)
{
    switch (k) {
    case 0x00: return M_PI;
    case 0x0B: return 0.30102999566398119521;   /* log10(2) */
    case 0x0C: return M_E;
    case 0x0D: return M_LOG2E;
    case 0x0E: return M_LOG10E;
    case 0x0F: return 0.0;
    case 0x30: return M_LN2;
    case 0x31: return M_LN10;
    case 0x32: return 1e0;
    case 0x33: return 1e1;
    case 0x34: return 1e2;
    case 0x35: return 1e4;
    case 0x36: return 1e8;
    case 0x37: return 1e16;
    case 0x38: return 1e32;
    case 0x39: return 1e64;
    case 0x3A: return 1e128;
    case 0x3B: return 1e256;
    case 0x3C: case 0x3D: case 0x3E: case 0x3F: return INFINITY;
    }
    return 0.0;
}

static void fp_general(cpu_t *c, const insn_t *in)
{
    uint32_t ext = in->ext;
    int rm = (ext >> 14) & 1, src = (ext >> 10) & 7, dst = (ext >> 7) & 7, opm = ext & 0x7F;
    double s, d = c->fp[dst], r;

    if (rm && src == 7) {   /* FMOVECR */
        c->fp[dst] = fmovecr(opm);
        fp_setcc(c, c->fp[dst]);
        return;
    }
    s = rm ? fp_read_src(c, in, src) : c->fp[src];

    int single = 0;
    if (opm >= 0x40) {          /* 68040 FSxxx (single) / FDxxx (double) */
        single = !(opm & 4);
        switch (opm & ~4) {
        case 0x40: opm = 0x00; break;
        case 0x41: opm = 0x04; break;
        case 0x58: opm = 0x18; break;
        case 0x5A: opm = 0x1A; break;
        case 0x60: opm = 0x20; break;
        case 0x62: opm = 0x22; break;
        case 0x63: opm = 0x23; break;
        case 0x68: opm = 0x28; break;
        default: guru(c, "unsupported FPU operation $%02x at $%08x", opm, in->pc);
        }
    }
    switch (opm) {
    case 0x00: r = s; break;
    case 0x01: r = fp_round(c, s); break;
    case 0x02: r = sinh(s); break;
    case 0x03: r = trunc(s); break;
    case 0x04: case 0x05: r = sqrt(s); break;
    case 0x06: r = log1p(s); break;
    case 0x08: r = expm1(s); break;
    case 0x09: r = tanh(s); break;
    case 0x0A: r = atan(s); break;
    case 0x0C: r = asin(s); break;
    case 0x0D: r = atanh(s); break;
    case 0x0E: r = sin(s); break;
    case 0x0F: r = tan(s); break;
    case 0x10: r = exp(s); break;
    case 0x11: r = exp2(s); break;
    case 0x12: r = pow(10.0, s); break;
    case 0x14: r = log(s); break;
    case 0x15: r = log10(s); break;
    case 0x16: r = log2(s); break;
    case 0x18: r = fabs(s); break;
    case 0x19: r = cosh(s); break;
    case 0x1A: r = -s; break;
    case 0x1C: r = acos(s); break;
    case 0x1D: r = cos(s); break;
    case 0x1E: r = (s == 0 || !isfinite(s)) ? s : (double)ilogb(s); break;
    case 0x1F: { int e; r = (s == 0 || !isfinite(s)) ? s : frexp(s, &e) * 2.0; break; }
    case 0x20: r = d / s; break;
    case 0x21: r = fmod(d, s); break;
    case 0x22: r = d + s; break;
    case 0x23: r = d * s; break;
    case 0x24: r = (float)d / (float)s; break;
    case 0x25: r = remainder(d, s); break;
    case 0x26: r = ldexp(d, (int)s); break;
    case 0x27: r = (double)((float)d * (float)s); break;
    case 0x28: r = d - s; break;
    case 0x38: fp_setcc(c, d - s); if (d == s) c->fpsr = (c->fpsr & 0x00FFFFFF) | FPSR_Z | (signbit(d) && d != 0 ? FPSR_N : 0); return;
    case 0x3A: fp_setcc(c, s); return;
    default:
        if (opm >= 0x30 && opm <= 0x37) {   /* FSINCOS */
            c->fp[opm & 7] = cos(s);
            r = sin(s);
            break;
        }
        guru(c, "unsupported FPU operation $%02x at $%08x", opm, in->pc);
    }
    if (single) r = (float)r;
    c->fp[dst] = r;
    fp_setcc(c, r);
}

static void op_fpu(cpu_t *c, const insn_t *in)
{
#ifdef CPU_MMU
    if ((in->cc == FK_SAVE || in->cc == FK_RESTORE) && priv(c, in)) return;
    if (in->cc != FK_SAVE && in->cc != FK_RESTORE) mmu_fpu_used = 1;      /* FNOP too: NetBSD makes its idle frame so */
#endif
    switch (in->cc) {
    case FK_GEN: fp_general(c, in); break;
    case FK_OUT: {
        int fmt = (in->ext >> 10) & 7;
        fp_write_dst(c, in, fmt, c->fp[(in->ext >> 7) & 7]);
        break;
    }
    case FK_CTRL: {
        int list = (in->ext >> 10) & 7, tomem = (in->ext >> 13) & 1;
        uint32_t *regs[3] = { &c->fpcr, &c->fpsr, &c->fpiar };
        int cnt = __builtin_popcount(list);
        if (cnt == 1 && (in->dst.mode == EA_DREG || in->dst.mode == EA_AREG || in->dst.mode == EA_IMM)) {
            uint32_t *rp = regs[list == 4 ? 0 : list == 2 ? 1 : 2];
            if (tomem) ea_write(c, &in->dst, 4, *rp); else *rp = ea_read(c, &in->dst, 4);
            break;
        }
        uint32_t a = ea_addr(c, &in->dst, 4 * cnt);
        for (int i = 0; i < 3; i++) {
            if (!(list & (4 >> i))) continue;
            if (tomem) wr32(a, *regs[i]); else *regs[i] = rd32(a);
            a += 4;
        }
        break;
    }
    case FK_MOVEM: {
        uint32_t ext = in->ext;
        int tomem = (ext >> 13) & 1, mode = (ext >> 11) & 3;
        uint32_t list = (mode & 1) ? (c->d[(ext >> 4) & 7] & 0xFF) : (ext & 0xFF);
        if (in->dst.mode == EA_PREDEC) {
            uint32_t a = c->a[in->dst.reg];
            for (int i = 7; i >= 0; i--) {
                if (!(list & (1u << i))) continue;         /* predec list: bit 7 = FP7 */
                a -= 12;
                double_to_ext(a, c->fp[i]);
            }
            c->a[in->dst.reg] = a;
        } else {
            uint32_t a = in->dst.mode == EA_POSTINC ? c->a[in->dst.reg] : ea_addr(c, &in->dst, 12);
            for (int i = 0; i < 8; i++) {
                if (!(list & (0x80u >> i))) continue;      /* bit 7 = FP0 */
                if (tomem) double_to_ext(a, c->fp[i]); else c->fp[i] = ext_to_double(a);
                a += 12;
            }
            if (in->dst.mode == EA_POSTINC) c->a[in->dst.reg] = a;
        }
        break;
    }
    case FK_BCC:
        if (fp_test(c, in->ext)) c->pc = (uint32_t)in->imm;
        break;
    case FK_SCC:
        ea_write(c, &in->dst, 1, fp_test(c, in->ext) ? 0xFF : 0);
        break;
    case FK_DBCC:
        if (!fp_test(c, in->ext)) {
            uint32_t w = (c->d[in->r1] - 1) & 0xFFFF;
            c->d[in->r1] = (c->d[in->r1] & 0xFFFF0000u) | w;
            if (w != 0xFFFF) c->pc = (uint32_t)in->imm;
        }
        break;
    case FK_TRAPCC:
        if (fp_test(c, in->ext)) guru(c, "FTRAPcc at $%08x", in->pc);
        break;
#ifdef CPU_MMU
    case FK_SAVE: {                    /* 68882: a null frame before its first use, else an idle one */
        uint32_t n = mmu_fpu_used ? 60 : 4, a;
        if (in->dst.mode == EA_PREDEC) a = c->a[in->dst.reg] - n; else a = ea_addr(c, &in->dst, 4);
        wr32(a, n == 4 ? 0 : 0x1F380000u);
        for (uint32_t i = 4; i < n; i += 4) wr32(a + i, i == 56 ? 0x70000000u : 0);
        if (in->dst.mode == EA_PREDEC) c->a[in->dst.reg] = a;
        break;
    }
    case FK_RESTORE: {
        uint32_t a = in->dst.mode == EA_POSTINC ? c->a[in->dst.reg] : ea_addr(c, &in->dst, 4);
        uint32_t f = rd32(a), n = f >> 24 ? 4 + ((f >> 16) & 0xFF) : 4;
        if (in->dst.mode == EA_POSTINC) c->a[in->dst.reg] = a + n;
        mmu_fpu_used = n != 4;
        if (n == 4) { for (int i = 0; i < 8; i++) c->fp[i] = NAN; c->fpcr = c->fpsr = c->fpiar = 0; }
        break;
    }
#else
    case FK_SAVE:
        ea_write(c, &in->dst, 4, 0);   /* null state frame */
        break;
    case FK_RESTORE:
        (void)ea_read(c, &in->dst, 4);
        break;
#endif
    }
}

/* Called by decode_insn for line-F coprocessor 1 opcodes. */
static int decode_fpu(insn_t *in)
{
    uint32_t op = in->op;
    int mode = (op >> 3) & 7, reg = op & 7;
    in->fn = op_fpu;
    switch ((op >> 6) & 7) {
    case 0: {           /* general */
        uint32_t ext = fetch16();
        in->ext = (uint16_t)ext;
        int type = ext >> 13;
        if (type == 0) { in->cc = FK_GEN; return 1; }
        if (type == 2) {
            int fmt = (ext >> 10) & 7;
            in->cc = FK_GEN;
            if (fmt == 7) return 1;                      /* FMOVECR */
            if (mode == 7 && reg == 4 && fmt_size[fmt] > 4) {   /* #imm double/extended */
                in->src.mode = EA_ABS; in->src.disp = (int32_t)dpc;
                dpc += fmt_size[fmt];
                return 1;
            }
            return dec_ea(mode, reg, fmt_size[fmt], &in->src);
        }
        if (type == 3) {
            in->cc = FK_OUT;
            return dec_ea(mode, reg, fmt_size[(ext >> 10) & 7], &in->dst);
        }
        if (type == 4 || type == 5) {
            int cnt = __builtin_popcount((ext >> 10) & 7);
            in->cc = FK_CTRL;
            if (cnt == 0) return 0;
            if (mode == 7 && reg == 4 && cnt > 1) {
                in->dst.mode = EA_ABS; in->dst.disp = (int32_t)dpc;
                dpc += 4 * cnt;
                return 1;
            }
            return dec_ea(mode, reg, 4, &in->dst);
        }
        in->cc = FK_MOVEM;
        return dec_ea(mode, reg, 12, &in->dst);
    }
    case 1: {           /* FScc / FDBcc / FTRAPcc */
        uint32_t ext = fetch16();
        in->ext = ext & 0x3F;
        if (mode == 1) {
            in->cc = FK_DBCC; in->r1 = reg;
            uint32_t b = dpc;
            in->imm = (int32_t)(b + (int16_t)fetch16());
            in->flow = 1;
            return 1;
        }
        if (mode == 7 && reg >= 2 && reg <= 4) {
            in->cc = FK_TRAPCC;
            if (reg == 2) fetch16(); else if (reg == 3) fetch32();
            return 1;
        }
        in->cc = FK_SCC;
        return dec_ea(mode, reg, 1, &in->dst);
    }
    case 2: case 3: {   /* FBcc */
        uint32_t b = in->pc + 2;
        int32_t d = ((op >> 6) & 7) == 2 ? (int16_t)fetch16() : (int32_t)fetch32();
        in->cc = FK_BCC;
        in->ext = op & 0x3F;
        in->imm = (int32_t)(b + d);
        in->flow = 1;
        return 1;
    }
    case 4: in->cc = FK_SAVE;    return dec_ea(mode, reg, 4, &in->dst);
    case 5: in->cc = FK_RESTORE; return dec_ea(mode, reg, 4, &in->dst);
    }
    return 0;
}
