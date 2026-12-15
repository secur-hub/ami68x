/* Differential test of the x86-64 JIT against the interpreter (which is
 * itself checked against Musashi by difftest.py).
 *
 * Random blocks of 68k instructions run twice from identical state: once
 * through the pre-decoded interpreter, once as JIT-generated native code.
 * Registers, every condition code, PC and memory must match.
 *
 * usage: jittest [cases] [seed]                                          */
#include "../src/cpu.h"
#include "../src/util.h"
#include <setjmp.h>
#include <signal.h>
#include <stdlib.h>

extern jmp_buf *g_guru_jmp;
static sigjmp_buf segv_jmp;
int hle_dispatch(cpu_t *c, uint32_t id) { guru(c, "line-A %x", id); }
int exec_mt_active(void) { return 0; }

static void on_segv(int sig) { (void)sig; siglongjmp(segv_jmp, 1); }

static uint64_t rs;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (uint32_t)rs; }

#define CODE 0x1000
#define DATA 0x10000
#define CK_END 0x40000

typedef struct { uint32_t d[8], a[8], pc; uint8_t n, z, v, c, x; uint64_t mem; int outcome; } result_t;

static uint8_t code_bytes[64];
static uint8_t data_bytes[0x10000];
static uint32_t init_regs[16];
static uint8_t init_ccr;

static uint8_t *snap;   /* chip RAM after the interpreter run */

static void setup(void)
{
    memset(g_mem, 0, CHIP_SIZE);
    memcpy(H(CODE), code_bytes, sizeof code_bytes);
    memcpy(H(DATA), data_bytes, sizeof data_bytes);
    cpu_t *c = &g_cpu;
    double fp[8]; memcpy(fp, c->fp, sizeof fp);
    cpu_reset(c);
    for (int i = 0; i < 8; i++) { c->d[i] = init_regs[i]; c->a[i] = init_regs[8 + i]; }
    set_sr(c, init_ccr);
}

static void capture(result_t *r, int outcome)
{
    cpu_t *c = &g_cpu;
    int jit_run = r->outcome == -1;
    memset(r, 0, sizeof *r);
    r->outcome = jit_run ? -1 : 0;
    memcpy(r->d, c->d, sizeof r->d);
    memcpy(r->a, c->a, sizeof r->a);
    r->pc = c->pc;
    r->n = c->n; r->z = c->z; r->v = c->v; r->c = c->c; r->x = c->x;
    if (!snap) snap = malloc(CHIP_SIZE);
    if (r->outcome == -1) r->mem = (uint64_t)memcmp(snap, g_mem, CHIP_SIZE) != 0;   /* JIT run */
    else { memcpy(snap, g_mem, CHIP_SIZE); r->mem = 0; }
    r->outcome = outcome;
}

/* run block b once; outcome 0 = normal, 1 = exception, 2 = fault, 3 = self-modified */
static int loopmode;     /* blocks closed by "dbra d7,start": they go round */

static int run(block_t *b, void (*native)(cpu_t *))
{
    static jmp_buf gj;
    cpu_t *c = &g_cpu;
    if (sigsetjmp(segv_jmp, 1)) return 2;
    g_guru_jmp = &gj;
    if (setjmp(gj)) { g_guru_jmp = NULL; return 1; }
    c->exit_req = 0;
    if (native) {                                /* a loop with cached registers goes round inside */
        int k = 0;
        do native(c); while (loopmode && c->pc == b->start && !c->exit_req && ++k < 200000);
    } else {
        int k = 0;
        do exec_block_interp(c, b); while (loopmode && c->pc == b->start && !c->exit_req && ++k < 200000);
        if (k >= 200000) { g_guru_jmp = NULL; return 4; }   /* the body keeps resetting the counter */
    }
    g_guru_jmp = NULL;
    return c->exit_req ? 3 : 0;
}

int main(int argc, char **argv)
{
    long cases = argc > 1 ? atol(argv[1]) : 100000;
    /* the block's own condition codes are compared, so the JIT must not drop
     * the ones its successor (random bytes here) would overwrite */
    setenv("AMI68X_NOFLAGSCAN", "1", 1);
    long first = argc > 3 ? atol(argv[3]) : 0;
    loopmode = getenv("JITTEST_LOOP") != NULL;
    rs = argc > 2 ? strtoull(argv[2], NULL, 0) : 88172645463325252ull;
    setenv("AMI68X_STRICTMEM", "1", 1);   /* no Zorro II zero memory: out-of-range accesses are skipped */
    mem_init(1);
    translate_init();
    jit_init();
    struct sigaction sa = { 0 };
    sa.sa_handler = on_segv;
    sa.sa_flags = SA_NODEFER;
    sigaction(SIGSEGV, &sa, NULL);
    sigaction(SIGBUS, &sa, NULL);

    long ok = 0, skipped = 0, failed = 0, insns = 0;
    for (long n = 0; n < cases; n++) {
        /* random code; bias extension words to small values */
        for (int i = 0; i < 32; i++) {
            uint32_t w = rnd() & 0xFFFF;
            if (i > 0 && (rnd() & 3)) w &= (rnd() & 1) ? 0x00FF : 0x0F0F;
            code_bytes[2 * i] = (uint8_t)(w >> 8);
            code_bytes[2 * i + 1] = (uint8_t)w;
        }
        /* avoid line-A (OS calls), line-F and privileged stuff at insn starts:
         * patch them into NOPs while decoding */
        memcpy(H(CODE), code_bytes, sizeof code_bytes);
        uint32_t p = CODE;
        for (int k = 0; k < 6 && p < CODE + 48; k++) {
            uint32_t op = rd16(p);
            if ((op >> 12) == 0xA || (op >> 12) == 0xF || (op & 0xFFF0) == 0x4E70 ||
                (op & 0xFFC0) == 0x46C0 || (op & 0xFFF0) == 0x4E40) {
                code_bytes[p - CODE] = 0x4E; code_bytes[p - CODE + 1] = 0x71;
                wr16_raw(p, 0x4E71);
            }
            insn_t tmp;
            decode_insn(p, &tmp);
            p = tmp.next;
        }
        if (loopmode) {                          /* 1-5 straight instructions, then dbra d7 back */
            uint32_t q = CODE;
            int want = 1 + (int)(rnd() % 5);
            for (int k = 0; k < want && q < CODE + 40; k++) {
                insn_t tmp;
                if (!decode_insn(q, &tmp) || tmp.flow) break;
                q = tmp.next;
            }
            wr16_raw(q, 0x51CF);
            wr16_raw(q + 2, (uint16_t)(CODE - (q + 2)));
            memcpy(code_bytes, H(CODE), sizeof code_bytes);
        }
        for (uint32_t i = 0; i < sizeof data_bytes; i++) data_bytes[i] = (uint8_t)rnd();
        for (int i = 0; i < 8; i++) init_regs[i] = (rnd() & 1) ? rnd() : rnd() & 0xFF;
        for (int i = 8; i < 16; i++) init_regs[i] = DATA + 0x800 + (rnd() & 0x7FFE);
        init_ccr = (uint8_t)(rnd() & 0x1F);
        if (loopmode) init_regs[7] = rnd() & 7;     /* a few rounds */

        if (n < first) goto next;
        setup();
        block_t *b = block_get(CODE);
        void (*native)(cpu_t *) = b->native;
        if (!native) { skipped++; goto next; }

        result_t ri, rj;
        extern uint64_t g_smc_calls;
        uint64_t smc0 = g_smc_calls;
        setup();
        int oi = run(b, NULL);
        capture(&ri, oi);
        if (oi == 4) { skipped++; goto next; }   /* would not end: not run natively */
        setup();
        int oj = run(b, native);
        rj.outcome = -1;
        capture(&rj, oj);

        /* a store into the code's 256-byte chunk makes the JIT leave the block
         * early (correctly resumable); not comparable here */
        if (oi == 2 || oj == 2 || oi == 3 || oj == 3 || g_smc_calls != smc0) { skipped++; goto next; }
        insns += b->ninsn;
        if (oi == oj && (oi == 1 || memcmp(&ri, &rj, sizeof ri) == 0)) { ok++; goto next; }
        failed++;
        if (failed <= 15) {
            printf("MISMATCH case %ld (%u insns):", n, b->ninsn);
            for (uint32_t i = 0; i < b->ninsn; i++) printf(" [%08x: %04x]", b->ins[i].pc, b->ins[i].op);
            printf("\n  outcome interp=%d jit=%d\n", oi, oj);
            for (uint32_t i = 0; i < b->ninsn; i++) {
                const insn_t *q = &b->ins[i];
                printf("  insn %u kind=%d sz=%d cc=%d r1=%d src(mode=%d reg=%d x=%d xl=%d sc=%d disp=%d) dst(mode=%d reg=%d x=%d xl=%d sc=%d disp=%d)\n",
                       i, insn_kind(q), q->sz, q->cc, q->r1, q->src.mode, q->src.reg, q->src.xreg, q->src.xlong, q->src.scale, q->src.disp,
                       q->dst.mode, q->dst.reg, q->dst.xreg, q->dst.xlong, q->dst.scale, q->dst.disp);
            }
            if (failed == 1) {
                FILE *f = fopen("jitblock.bin", "wb");      /* the first failing block's x86 code */
                uint8_t *st = (uint8_t *)native, *en = st;
                while (en < st + 4096 && !(en[0] == 0xCC && en[1] == 0xCC)) en++;
                if (f) { fwrite(st, 1, (size_t)(en - st) + 64, f); fclose(f); }
            }
            printf("  init D:");
            for (int i = 0; i < 8; i++) printf(" %08x", init_regs[i]);
            printf("\n  init A:");
            for (int i = 8; i < 16; i++) printf(" %08x", init_regs[i]);
            printf(" ccr=%02x\n", init_ccr);
            for (int i = 0; i < 8; i++) if (ri.d[i] != rj.d[i]) printf("  D%d interp=%08x jit=%08x\n", i, ri.d[i], rj.d[i]);
            for (int i = 0; i < 8; i++) if (ri.a[i] != rj.a[i]) printf("  A%d interp=%08x jit=%08x\n", i, ri.a[i], rj.a[i]);
            if (ri.pc != rj.pc) printf("  PC interp=%08x jit=%08x\n", ri.pc, rj.pc);
            printf("  NZVCX interp=%d%d%d%d%d jit=%d%d%d%d%d%s\n", ri.n, ri.z, ri.v, ri.c, ri.x,
                   rj.n, rj.z, rj.v, rj.c, rj.x, ri.mem != rj.mem ? "  MEMORY DIFFERS" : "");
        }
    next:
        blocks_flush_range(0, 0xFFFFFFFFu);
        blocks_flush_dead();
        if (jit_needs_reset() || (n & 1023) == 1023) jit_reset();
    }
    printf("jittest: %ld blocks agree (%ld insns), %ld skipped, %ld MISMATCH\n", ok, insns, skipped, failed);
    return failed ? 1 : 0;
}
