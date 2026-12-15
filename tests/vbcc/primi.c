/* Compilato da vbcc (un compilatore Amiga) eseguito sotto ami68x. */
extern void *SysBase;
void *DOSBase;

/* chiamate AmigaOS come funzioni inline di vbcc */
void *__OpenLibrary(__reg("a6") void *, __reg("a1") const char *,
                    __reg("d0") unsigned long) = "\tjsr\t-552(a6)";
void __CloseLibrary(__reg("a6") void *, __reg("a1") void *) = "\tjsr\t-414(a6)";
long __VPrintf(__reg("a6") void *, __reg("d1") const char *,
               __reg("d2") long *) = "\tjsr\t-954(a6)";

static void print(const char *fmt, long a, long b)
{
    long args[2];
    args[0] = a;
    args[1] = b;
    __VPrintf(DOSBase, fmt, args);
}

static unsigned char crivello[20000];

struct punto { long x, y; };

static long fib(long n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }

int main(void)
{
    long i, k, n = 0, somma = 0;
    struct punto p[4];

    DOSBase = __OpenLibrary(SysBase, "dos.library", 37);
    if (!DOSBase) return 20;

    for (i = 2; i < 20000; i++) crivello[i] = 1;
    for (i = 2; i < 20000; i++) {
        if (!crivello[i]) continue;
        n++;
        somma += i;
        for (k = i * i; k < 20000; k += i) crivello[k] = 0;
    }
    print("Numeri primi sotto 20000: %ld (somma %ld)\n", n, somma);
    print("fib(25) = %ld, fib(30) = %ld\n", fib(25), fib(30));

    for (i = 0; i < 4; i++) { p[i].x = i * 3 - 4; p[i].y = (i * i) % 5; }
    somma = 0;
    for (i = 0; i < 4; i++) somma += p[i].x * p[i].y;
    print("prodotto scalare = %ld, divisione %ld\n", somma, -1000000L / 37);

    __CloseLibrary(SysBase, DOSBase);
    return 0;
}
