/* The 68030's MMU instructions and MOVES (included from cpu.c when
 * unix_cpu.c compiles it). */

/* the function code an MMU instruction names */
static int pmmu_fc(cpu_t *c, uint32_t f)
{
    if (f & 0x10) return f & 7;
    if (f & 0x08) return c->d[f & 7] & 7;
    return (f & 1 ? m_dfc : m_sfc) & 7;
}

OP(op_pmmu)
{
    if (priv(c, in)) return;
    uint32_t x = in->ext, r = (x >> 10) & 7, tomem = x & 0x200, a;
    switch (x >> 13) {
    case 0:                                     /* PMOVE TT0, TT1 */
        if (r != 2 && r != 3) break;
        a = ea_addr(c, &in->dst, 4);
        if (tomem) wr32(a, m_tt[r - 2]); else { m_tt[r - 2] = rd32(a); tlb_flush(); }
        return;
    case 1:                                     /* PLOAD, PFLUSH */
        if (r == 0) return;
        if (r == 6) tlb_flush_page(ea_addr(c, &in->dst, 4));
        else tlb_flush();
        return;
    case 2:                                     /* PMOVE TC, SRP, CRP */
        a = ea_addr(c, &in->dst, 4);
        if (r == 0) {
            if (tomem) { wr32(a, m_tc); return; }
            uint32_t v = rd32(a);
            if ((v & 0x80000000u) && ((v >> 20) & 15) < 12) guru(c, "MMU pages under 4 KB are not supported (TC $%08x)", v);
            m_tc = v;
        } else if (r == 2 || r == 3) {
            uint32_t *rp = r == 2 ? m_srp : m_crp;
            if (tomem) { wr32(a, rp[0]); wr32(a + 4, rp[1]); return; }
            uint32_t h = rd32(a), l = rd32(a + 4);
            rp[0] = h; rp[1] = l;
        } else break;
        tlb_flush();
        return;
    case 3:                                     /* PMOVE MMUSR */
        a = ea_addr(c, &in->dst, 4);
        if (tomem) wr16(a, m_psr); else m_psr = rd16(a);
        return;
    case 4: {                                   /* PTEST */
        int fc = pmmu_fc(c, x & 31), write = !tomem;
        uint32_t pa;
        a = ea_addr(c, &in->dst, 4);
        if (tt_match(a, fc, write)) m_psr = ST_T;
        else if (r == 0) m_psr = 0;
        else {
            walk(a, fc >> 2, 0, &pa, 1, &m_psr);
            m_psr |= 2;                         /* the levels searched */
        }
        return;
    }
    }
    exception(c, 11, in->pc, in->pc);
}

OP(op_moves)
{
    if (priv(c, in)) return;
    int r = (in->ext >> 12) & 15, sz = in->sz;
    uint32_t a = ea_addr(c, &in->dst, sz);
    if (in->ext & 0x800) {
        /* An with (An)+ or -(An): the register as it is now */
        uint32_t v = r < 8 ? c->d[r] : c->a[r - 8];
        wr_slow(a, sz, v & MASK(sz), (int)m_dfc);
    } else {
        uint32_t v = rd_slow(a, sz, (int)m_sfc, 0);
        if (r < 8) setd(c, r, sz, v); else c->a[r - 8] = (uint32_t)sext(v, sz);
    }
}
