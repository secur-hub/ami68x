/* CPU-bound benchmark: every kernel prints a checksum so that the
 * interpreter and the JIT can be compared for correctness and speed. */
#include "amiga.h"
#include "mini.h"

APTR DOSBase;

static unsigned long seed = 12345;
static unsigned long rnd(void) { seed = seed * 1103515245UL + 12345UL; return seed >> 8; }

static unsigned char flags[200001];
static long sieve(void)
{
    long count = 0;
    for (int rep = 0; rep < 10; rep++) {
        count = 0;
        memset(flags, 1, sizeof flags);
        for (long i = 2; i < (long)sizeof flags; i++) {
            if (!flags[i]) continue;
            count++;
            for (long k = i + i; k < (long)sizeof flags; k += i) flags[k] = 0;
        }
    }
    return count;
}

static unsigned long crctab[256];
static unsigned long crc32(void)
{
    for (unsigned long n = 0; n < 256; n++) {
        unsigned long c = n;
        for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320UL ^ (c >> 1) : c >> 1;
        crctab[n] = c;
    }
    unsigned long crc = 0xFFFFFFFFUL;
    for (long i = 0; i < 2000000; i++) crc = crctab[(crc ^ (unsigned char)(i * 31)) & 0xFF] ^ (crc >> 8);
    return crc ^ 0xFFFFFFFFUL;
}

static long arr[50000];
static void qsort_l(long *a, long lo, long hi)
{
    while (lo < hi) {
        long p = a[(lo + hi) / 2], i = lo, j = hi;
        while (i <= j) {
            while (a[i] < p) i++;
            while (a[j] > p) j--;
            if (i <= j) { long t = a[i]; a[i] = a[j]; a[j] = t; i++; j--; }
        }
        if (j - lo < hi - i) { qsort_l(a, lo, j); lo = i; }
        else { qsort_l(a, i, hi); hi = j; }
    }
}
static unsigned long sort(void)
{
    unsigned long h = 0;
    for (int rep = 0; rep < 4; rep++) {
        for (long i = 0; i < 50000; i++) arr[i] = (long)(rnd() % 1000000);
        qsort_l(arr, 0, 49999);
        for (long i = 0; i < 50000; i += 97) h = h * 31 + (unsigned long)arr[i];
    }
    return h;
}

static long ma[60][60], mb[60][60], mc[60][60];
static long matmul(void)
{
    for (int i = 0; i < 60; i++) for (int j = 0; j < 60; j++) { ma[i][j] = i + 2 * j; mb[i][j] = i * j - 7; }
    long tr = 0;
    for (int rep = 0; rep < 8; rep++) {
        for (int i = 0; i < 60; i++)
            for (int j = 0; j < 60; j++) {
                long s = 0;
                for (int k = 0; k < 60; k++) s += ma[i][k] * mb[k][j];
                mc[i][j] = s;
            }
        for (int i = 0; i < 60; i++) tr += mc[i][i];
    }
    return tr;
}

static char text[4096];
static long strops(void)
{
    long total = 0;
    for (int rep = 0; rep < 300; rep++) {
        for (int i = 0; i < 4095; i++) text[i] = (char)('a' + (i * 7 + rep) % 26);
        text[4095] = 0;
        long words = 0;
        for (char *p = text; *p; p++) if (*p == 'e' || *p == 'q') words++;
        total += words + strlen_(text);
    }
    return total;
}

int __main(void)
{
    DOSBase = OpenLibrary("dos.library", 37);
    if (!DOSBase) return 20;
    Printf("sieve   %ld\n", sieve());
    Printf("crc32   %08lx\n", crc32());
    Printf("sort    %08lx\n", sort());
    Printf("matmul  %ld\n", matmul());
    Printf("strops  %ld\n", strops());
    CloseLibrary(DOSBase);
    return 0;
}
