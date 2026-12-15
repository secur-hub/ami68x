/* Benchmark for code that jumps between blocks: branches inside a loop,
 * a call per iteration and a loop of two if/else.  Each kernel prints a
 * checksum, so the interpreter and the JIT can be compared. */
#include "amiga.h"
#include "mini.h"
APTR DOSBase;
static unsigned char text[8192];
static long arr[4096];
static __attribute__((noinline)) long f(long a, long b) { return a > b ? a - b : b - a + 1; }
static long branchy(void)
{
    long a = 0, b = 0, c = 0;
    for (int rep = 0; rep < 4000; rep++)
        for (int i = 0; i < 8192; i++) {
            unsigned char ch = text[i];
            if (ch < 'h') a += ch; else if (ch < 'q') b ^= ch; else c += a & 7;
        }
    return a + b + c;
}
static long calls(void)
{
    long s = 0;
    for (int rep = 0; rep < 3000; rep++)
        for (int i = 0; i < 4096; i++) s += f(arr[i], i);
    return s;
}
static long state(void)
{
    long x = 1, y = 2, z = 3, w = 4;
    for (long i = 0; i < 30000000; i++) {
        if (x & 1) { x = x * 5 + y; } else { x >>= 1; z += x; }
        if (z & 2) w ^= z; else y += w;
    }
    return x + y + z + w;
}
int __main(void)
{
    DOSBase = OpenLibrary("dos.library", 37);
    for (int i = 0; i < 8192; i++) text[i] = 'a' + (i * 7) % 26;
    for (int i = 0; i < 4096; i++) arr[i] = (i * 2654435761u) >> 20;
    Printf("branchy %ld\n", branchy());
    Printf("calls   %ld\n", calls());
    Printf("state   %ld\n", state());
    CloseLibrary(DOSBase);
    return 0;
}
