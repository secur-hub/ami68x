/* Single-instruction harness for differential testing against Musashi.
 * stdin, one case per line (hex): <code words> d0..d7 a0..a7 sr seed
 * stdout: "pc sr d0..d7 a0..a7 cksum"  |  "EXC"  |  "SEGV"            */
#include "../src/cpu.h"
#include "../src/util.h"
#include <setjmp.h>
#include <signal.h>
#include <stdlib.h>

extern jmp_buf *g_guru_jmp;
static sigjmp_buf segv_jmp;

int hle_dispatch(cpu_t *c, uint32_t id) { guru(c, "line-A %x", id); }
int exec_mt_active(void) { return 0; }
void translate_init(void);

static void on_segv(int sig) { (void)sig; siglongjmp(segv_jmp, 1); }

static uint32_t xs;
static uint32_t xorshift(void) { xs ^= xs << 13; xs ^= xs >> 17; xs ^= xs << 5; return xs; }

#define CK_END 0x40000

int main(void)
{
    setenv("AMI68X_STRICTMEM", "1", 1);
    mem_init(1);
    translate_init();
    g_use_jit = 0;
    struct sigaction sa = { 0 };
    sa.sa_handler = on_segv;
    sa.sa_flags = SA_NODEFER;
    sigaction(SIGSEGV, &sa, NULL);
    sigaction(SIGBUS, &sa, NULL);

    char line[4096];
    jmp_buf gj;
    while (fgets(line, sizeof line, stdin)) {
        char code[256];
        uint32_t r[16], sr, seed;
        if (sscanf(line, "%255s %x %x %x %x %x %x %x %x %x %x %x %x %x %x %x %x %x %x", code,
                   &r[0], &r[1], &r[2], &r[3], &r[4], &r[5], &r[6], &r[7],
                   &r[8], &r[9], &r[10], &r[11], &r[12], &r[13], &r[14], &r[15], &sr, &seed) != 19)
        { printf("BADLINE\n"); fflush(stdout); continue; }
        printf("%x ", seed);
        memset(g_mem, 0, CK_END);
        memset(g_codepage, 0, 1 << 20);
        for (uint32_t v = 0; v < 256; v++) wr32_raw(v * 4, 0xF0000);
        size_t n = strlen(code) / 2;
        for (size_t i = 0; i < n; i++) {
            unsigned b; sscanf(code + 2 * i, "%2x", &b);
            wr8_raw(0x1000 + (uint32_t)i, b);
        }
        xs = seed ? seed : 1;
        for (uint32_t a = 0x10000; a < 0x20000; a += 4) wr32_raw(a, xorshift());

        cpu_t *c = &g_cpu;
        cpu_reset(c);
        for (int i = 0; i < 8; i++) { c->d[i] = r[i]; c->a[i] = r[8 + i]; }
        set_sr(c, sr);

        insn_t in;
        if (sigsetjmp(segv_jmp, 1)) { printf("SEGV\n"); fflush(stdout); continue; }
        g_guru_jmp = &gj;
        if (setjmp(gj)) { printf("EXC\n"); fflush(stdout); continue; }
        decode_insn(0x1000, &in);
        c->pc = in.next;
        c->cur = &in;
        in.fn(c, &in);
        g_guru_jmp = NULL;

        if (getenv("DUMPADDR")) {
            uint32_t da = (uint32_t)strtoul(getenv("DUMPADDR"), NULL, 16);
            fprintf(stderr, "dump %x:", da);
            for (int i = 0; i < 8; i++) fprintf(stderr, " %02x", g_mem[da + i]);
            fprintf(stderr, "\n");
        }
        uint64_t h = 1469598103934665603ull;
        for (uint32_t a = 0; a < CK_END; a++) { h ^= g_mem[a]; h *= 1099511628211ull; }
        printf("%x %x", c->pc, get_sr(c));
        for (int i = 0; i < 8; i++) printf(" %x", c->d[i]);
        for (int i = 0; i < 8; i++) printf(" %x", c->a[i]);
        printf(" %llx\n", (unsigned long long)h);
        fflush(stdout);
    }
    return 0;
}
