/* Random frames (registers, copper lists, sprites, CPU writes in mid-frame)
 * through whd_display.c, a hash a frame: for a change that must not alter the
 * picture, the version before and the one after must print the same.
 * Usage: linefuzz seed frames [time]; odd seeds AGA, even ones ECS; with
 * "time", the milliseconds a frame instead. On Linux, after make:
 *   git show HEAD:src/whd_display.c > src/old_display.c
 *   objcopy --redefine-sym main=ami_main build/main.o /tmp/main.o
 *   O="/tmp/main.o $(ls build/*.o | grep -v -e build/main.o -e whd_display.o)"
 *   for v in old_display whd_display; do
 *     gcc -O2 -std=gnu11 -Isrc -DSRC="\"../src/$v.c\"" -o /tmp/$v \
 *         tests/linefuzz.c $O -lm -lpthread $(pkg-config --libs libpng)
 *     for s in 0 1 2 3; do /tmp/$v $s 300; done > /tmp/$v.txt
 *   done; cmp /tmp/old_display.txt /tmp/whd_display.txt; rm src/old_display.c */
#include SRC
static uint64_t rs;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (uint32_t)(rs >> 16); }
static uint64_t hash(uint64_t h, const void *p, size_t n)
{ const uint8_t *b = p; for (; n >= 8; b += 8, n -= 8) { uint64_t v; memcpy(&v, b, 8); h = (h ^ v) * 0x100000001B3ull; h ^= h >> 29; } while (n--) h = (h ^ *b++) * 0x100000001B3ull; return h; }
static void w(uint32_t r, uint32_t v) { chip_write16(r, (uint16_t)v); }
static void poke16(uint32_t a, uint32_t v) { g_mem[a] = (uint8_t)(v >> 8); g_mem[a + 1] = (uint8_t)v; }
static uint32_t con0(void)
{
    uint32_t v = (rnd() % 8) << 12;
    if (rnd() % 3 == 0) v |= 0x8000;
    if (rnd() % 4 == 0) v |= 0x800;
    if (rnd() % 4 == 0) v |= 0x400;
    if (rnd() % 8 == 0) v |= 0x40;
    if (rnd() % 8 == 0) v |= 4;
    if (rnd() % 4 == 0) v |= 0x10;
    if (rnd() % 2) v |= 1;
    return v;
}
static uint32_t any_reg(uint32_t *v)
{
    static const uint16_t rg[] = { 0x100, 0x102, 0x104, 0x106, 0x10C, 0x108, 0x10A, 0x08E, 0x090, 0x092, 0x094, 0x1E4, 0x1FC };
    *v = rnd() & 0xFFFF;
    switch (rnd() % 10) {
    case 0: *v = con0(); return 0x100;
    case 1: return rg[1 + rnd() % 4];
    case 2: { uint32_t r = 0x0E0 + (rnd() % 16) * 2; if (!(r & 2)) *v &= 0x1F; return r; }
    case 3: { uint32_t r = 0x120 + (rnd() % 16) * 2; if (!(r & 2)) *v &= 0x1F; return r; }
    case 4: return 0x140 + (rnd() % 32) * 2;
    default: return 0x180 + (rnd() % 32) * 2;
    }
}
static void setup_frame(int tame)
{
    uint32_t v;
    for (int i = 0; i < 32; i++) w(0x180 + i * 2, rnd());
    w(0x106, rnd() % 2 ? rnd() : 0xC00); w(0x10C, rnd() % 2 ? rnd() : 0x11);
    w(0x100, tame ? 0x5200 : con0()); w(0x102, rnd()); w(0x104, rnd() % 3 ? rnd() & 0x7F : rnd());
    w(0x108, rnd() % 2 ? 0 : (rnd() & 0xFE) - 0x40); w(0x10A, rnd() % 2 ? 0 : (rnd() & 0xFE) - 0x40);
    w(0x092, rnd() % 2 ? 0x38 : rnd() & 0xFF); w(0x094, rnd() % 2 ? 0xD0 : rnd() & 0xFF);
    w(0x08E, rnd() % 2 ? 0x2C81 : rnd()); w(0x090, rnd() % 2 ? 0x2CC1 : rnd());
    if (rnd() % 4 == 0) w(0x1E4, rnd() & 0x3FFF & ~0x0606);
    w(0x1FC, rnd() % 2 ? 0 : rnd() & 0xC00F);
    for (int i = 0; i < 8; i++) { w(0x0E0 + i * 4, rnd() & 0x1F); w(0x0E2 + i * 4, rnd()); }
    for (int i = 0; i < 8; i++) {                       /* sprites: control words in memory that mostly make sense */
        uint32_t a = 0x100000 + (rnd() & 0x7FFF8);
        uint32_t y = 0x1A + rnd() % 200, h = 1 + rnd() % 80, x = rnd() % 0x1D0;
        int by = 2 << (rnd() % 3); if (by == 2 || !g_whd.aga) by = 2;
        poke16(a, (y & 255) << 8 | x >> 1); poke16(a + (uint32_t)by, ((y + h) & 255) << 8 | (rnd() & 0x90) | (y >> 8) << 2 | ((y + h) >> 8) << 1 | (x & 1));
        w(0x120 + i * 4, a >> 16); w(0x122 + i * 4, a);
    }
    /* a copper list: waits going down, writes */
    uint32_t c = 0x1000, line = 0x10 + rnd() % 0x30;
    w(0x080, 0); w(0x082, 0x1000);
    int n = rnd() % 4 == 0 ? 0 : rnd() % 300;
    for (int i = 0; i < n; i++) {
        if (rnd() % 5 == 0) {
            line += rnd() % 4; if (line > 255) line = 255;
            poke16(c, line << 8 | (rnd() & 0xFE) | 1); poke16(c + 2, rnd() % 8 ? 0xFFFE : (rnd() & 0xFFFE)); c += 4;
        } else { uint32_t r = any_reg(&v); if (r >= 0x120 && r < 0x140) r = 0x180; poke16(c, r); poke16(c + 2, v); c += 4; }
    }
    poke16(c, 0xFFFF); poke16(c + 2, 0xFFFE);
    w(0x096, 0x7FF); w(0x096, 0x8200 | (rnd() % 8 ? 0x100 : 0) | (rnd() % 8 ? 0x80 : 0) | (rnd() % 4 ? 0x20 : 0));
}
int main(int argc, char **argv)
{
    int seed = atoi(argv[1]), frames = atoi(argv[2]), timing = argc > 3;
    rs = 0x9E3779B97F4A7C15ull * (uint64_t)(seed + 1);
    setenv("AMI68X_WHDNODISP", "1", 1);
    mem_init(8);
    for (uint32_t a = 0x2000; a < CHIP_SIZE; a += 2) poke16(a, rnd() % 4 == 0 ? 0 : rnd() % 16 == 0 ? 0xFFFF : rnd());
    g_whd.aga = seed & 1;
    whd_display_setup();
    chip_whd_reset(g_whd.aga, 0);
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (int f = 0; f < frames; f++) {
        if (!timing || f % 50 == 0) {
            int vga = rnd() % 8 == 0;
            g_whd_line_cc = vga ? 114 : 227; g_whd_lines = vga ? 525 : 313; g_beam_lof = rnd() & 1; field = rnd() & 1;
            g_whd.steady = rnd() & 1;
            if (vga) { w(0x1C4, rnd() % 2 ? 1 : rnd() & 255); w(0x1C6, rnd() % 2 ? 0x15 : rnd() & 255); }
            setup_frame(timing);
        }
        for (int l = 0; l < (int)g_whd_lines; l++) {
            if (!timing && rnd() % 60 == 0) { uint32_t v, r = any_reg(&v); w(r, v); }      /* the CPU */
            whd_display_line(l);
        }
        if (timing) continue;
        uint64_t h = hash(1, fb, (size_t)FW * (size_t)FH * 4);
        h = hash(h, chip_latch(), 512); h = hash(h, &bb_now, sizeof bb_now); h = hash(h, cpal, sizeof cpal); h = hash(h, &cop_pc, 4);
        for (int i = 0; i < 8; i++) { h = hash(h, &spr[i].da, 16); h = hash(h, &spr[i].state, 12); }
        printf("%d %d %dx%d con0 %04x %016llx\n", seed, f, FW, FH, REG(0x100), (unsigned long long)h);
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    if (timing) printf("%d: %.3f ms a frame\n", seed, ((double)(t1.tv_sec - t0.tv_sec) * 1e3 + (double)(t1.tv_nsec - t0.tv_nsec) / 1e6) / frames);
    return 0;
}
