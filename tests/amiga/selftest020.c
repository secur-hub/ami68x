/* Self-checking test of the CPU translation and the native AmigaOS layer.
 * Exit code 0 = all checks passed, 10 = some failed. */
#include "amiga.h"
#include "mini.h"

APTR DOSBase;
static int failures, checks;

#define CHECK(cond, what) do { checks++; if (!(cond)) { failures++; \
    Printf("  FAIL: %s (line %ld)\n", (long)(what), (long)__LINE__); } } while (0)

/* ------------------------------------------------------------------ */
struct bits { unsigned a : 3, b : 7, c : 13, d : 9; };

static long fib(long n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }
static long add3(long a, long b, long c) { return a + b * c; }
static long (*volatile fptr)(long, long, long) = add3;

static long sw(long x)
{
    switch (x) {
    case 0: return 10; case 1: return 21; case 2: return 32; case 3: return 43;
    case 4: return 54; case 5: return 65; case 7: return 87; default: return -1;
    }
}

static void test_cpu(void)
{
    PutStr("cpu: integer, 64-bit, bitfields, switch, recursion\n");
    volatile long a = 123456789, b = -9876;
    CHECK(a * 3 == 370370367, "mul32");
    CHECK(a / b == -12500, "div signed");
    CHECK(a % b == 6789, "mod signed");
    volatile unsigned long ua = 4000000000UL, ub = 7;
    CHECK(ua / ub == 571428571UL, "div unsigned");
    CHECK(ua % ub == 3, "mod unsigned");
    volatile long long ll = 0x123456789ALL;
    CHECK(ll * 1000 == 78187493530000LL, "mul64");
    CHECK(ll / 977 == 80028140LL, "div64");
    CHECK((ll >> 9) == 0x91A2B3CLL, "shr64");
    CHECK(((unsigned long)a >> 5) == 3858024, "shr");
    CHECK((-a >> 3) == -15432099, "sar");

    struct bits s = { 0 };
    s.a = 5; s.b = 100; s.c = 8000; s.d = 300;
    CHECK(s.a == 5 && s.b == 100 && s.c == 8000 && s.d == 300, "bitfields");
    s.c += 191;
    CHECK(s.c == 8191 && s.d == 300 && s.b == 100 && s.a == 5, "bitfield update");

    long t = 0;
    for (long i = -1; i <= 8; i++) t += sw(i);
    CHECK(t == 309, "switch table");
    CHECK(fib(20) == 6765, "recursion");
    CHECK(fptr(2, 3, 4) == 14, "function pointer");

    unsigned long sum = 0;
    for (int i = 0; i < 64; i++) sum = (sum << 1 | sum >> 31) ^ (unsigned char)(i * 7);
    CHECK(sum == 0xF0F77C7DUL, "rotate/xor loop");

    volatile signed char sc = -100;
    volatile short ss = -30000;
    CHECK(sc * 3 == -300 && ss / 7 == -4285 && (short)(ss * 2) == 5536, "narrow ints");
}

/* ------------------------------------------------------------------ */
static const UWORD putch[] = { 0x16C0, 0x4E75 };   /* move.b d0,(a3)+ ; rts */

static UWORD *pw(UWORD *p, UWORD v) { *p++ = v; return p; }
static UWORD *pl(UWORD *p, ULONG v) { *p++ = (UWORD)(v >> 16); *p++ = (UWORD)v; return p; }

static void test_fmt(void)
{
    PutStr("exec: RawDoFmt\n");
    char out[128];
    UWORD data[16], *p = data;
    p = pw(p, (UWORD)-42);              /* %d   : WORD */
    p = pl(p, 1234567);                 /* %ld  : LONG */
    p = pl(p, (ULONG)"str");            /* %-5s */
    p = pl(p, 0xBEEF);                  /* %08lx */
    p = pw(p, 'X');                     /* %c   : WORD */
    p = pl(p, 234);                     /* %5ld */
    APTR end = RawDoFmt("[%d|%ld|%-5s|%08lx|%c|%5ld]", data, putch, out);
    CHECK(streq(out, "[-42|1234567|str  |0000BEEF|X|  234]"), "RawDoFmt output");
    CHECK(end == (APTR)p, "RawDoFmt returns end of data");
}

/* ------------------------------------------------------------------ */
static void test_mem(void)
{
    PutStr("exec: memory, pools\n");
    ULONG before = AvailMem(0);
    unsigned char *m = AllocMem(1000, MEMF_CLEAR);
    int zero = 1;
    for (int i = 0; i < 1000; i++) if (m[i]) zero = 0;
    CHECK(m && zero, "AllocMem MEMF_CLEAR");
    FreeMem(m, 1000);
    long *v = AllocVec(4096, 0);
    CHECK(v != NULL, "AllocVec");
    for (int i = 0; i < 1024; i++) v[i] = i;
    FreeVec(v);
    APTR pool = CreatePool(0, 4096, 1024);
    CHECK(pool != NULL, "CreatePool");
    APTR blk[200];
    for (int i = 0; i < 200; i++) {
        blk[i] = AllocPooled(pool, 16 + i * 3);
        memset(blk[i], i, 16 + i * 3);
    }
    int ok = 1;
    for (int i = 0; i < 200; i++) if (((unsigned char *)blk[i])[15] != (unsigned char)i) ok = 0;
    CHECK(ok, "pool contents");
    for (int i = 0; i < 200; i += 2) FreePooled(pool, blk[i], 16 + i * 3);
    DeletePool(pool);
    CHECK(AvailMem(0) == before, "no leaks after pools");
}

/* ------------------------------------------------------------------ */
#define ERROR_OBJECT_NOT_FOUND 205
#define AllocDosObject(t, tags)  ((APTR)LP2(228, DOSBase, t, d1, tags, d2))
#define FreeDosObject(t, p)      LP2(234, DOSBase, t, d1, p, d2)

static void test_files(void)
{
    PutStr("dos: files, locks, directories, patterns\n");
    BPTR f = Open("T:ami68x-test.txt", MODE_NEWFILE);
    CHECK(f != 0, "Open MODE_NEWFILE");
    Write(f, "line one\n", 9);
    FPuts(f, "line two\n");
    FPutC(f, 'Z');
    Close(f);

    f = Open("t:AMI68X-TEST.TXT", MODE_OLDFILE);     /* case-insensitive */
    CHECK(f != 0, "Open case-insensitive");
    char line[64];
    CHECK(FGets(f, line, sizeof line) && streq(line, "line one\n"), "FGets 1");
    CHECK(FGets(f, line, sizeof line) && streq(line, "line two\n"), "FGets 2");
    CHECK(FGetC(f) == 'Z' && FGetC(f) == -1, "FGetC / EOF");
    CHECK(Seek(f, 5, -1) == 19, "Seek returns old position");
    char buf[8];
    CHECK(Read(f, buf, 3) == 3 && buf[0] == 'o' && buf[2] == 'e', "Read after Seek");
    Close(f);

    BPTR lk = Lock("T:ami68x-test.txt", SHARED_LOCK);
    CHECK(lk != 0, "Lock");
    char name[128];
    CHECK(NameFromLock(lk, name, sizeof name) && streq(name, "T:ami68x-test.txt"), "NameFromLock");
    struct FileInfoBlock *fib = AllocDosObject(2, 0);
    CHECK(Examine(lk, fib) && fib->fib_Size == 19 && fib->fib_DirEntryType < 0, "Examine file");
    UnLock(lk);

    lk = Lock("T:", SHARED_LOCK);
    int found = 0;
    if (Examine(lk, fib)) {
        while (ExNext(lk, fib))
            if (streq(fib->fib_FileName, "ami68x-test.txt")) found = 1;
    }
    CHECK(found, "ExNext finds file");
    UnLock(lk);
    FreeDosObject(2, fib);

    /* MatchFirst with a wildcard */
    static const char *names[] = { "T:mt_a.txt", "T:mt_b.txt", "T:mt_c.dat" };
    for (int i = 0; i < 3; i++) Close(Open(names[i], MODE_NEWFILE));
    unsigned char *ap = AllocVec(280 + 256, MEMF_CLEAR);
    *(UWORD *)(ap + 18) = 256;                 /* ap_Strlen */
    int n = 0, first_ok = 0;
    for (long r = MatchFirst("T:mt_#?.txt", ap); r == 0; r = MatchNext(ap)) {
        if (n == 0 && streq((char *)ap + 280, "T:mt_a.txt")) first_ok = 1;
        n++;
    }
    MatchEnd(ap);
    FreeVec(ap);
    CHECK(n == 2 && first_ok, "MatchFirst #? pattern");
    for (int i = 0; i < 3; i++) DeleteFile(names[i]);

    CHECK(DeleteFile("T:ami68x-test.txt"), "DeleteFile");
    CHECK(Lock("T:ami68x-test.txt", SHARED_LOCK) == 0 && IoErr() == ERROR_OBJECT_NOT_FOUND, "deleted");

    char path[64] = "Work:src";
    CHECK(AddPart(path, "/include/x.h", 64) && streq(path, "Work:include/x.h"), "AddPart with /");
    CHECK(streq(FilePart("dh0:a/b/c.txt"), "c.txt"), "FilePart");
}

/* ------------------------------------------------------------------ */
static void test_readargs(void)
{
    PutStr("dos: ReadArgs\n");
    static char line[] = "foo.txt TO=bar.out 42 VERBOSE \"two words\" last\n";
    long *rda = AllocDosObject(5, 0);
    rda[0] = (long)line;                 /* RDA_Source.CS_Buffer */
    rda[1] = sizeof line - 1;            /* CS_Length */
    rda[2] = 0;                          /* CS_CurChr */
    long arr[6] = { 0, 0, 0, 0, 0, 0 };
    APTR r = ReadArgs("FILE/A,TO/K,NUM/N,VERBOSE/S,QUIET/S,REST/M", arr, rda);
    CHECK(r != NULL, "ReadArgs succeeds");
    if (r) {
        CHECK(streq((char *)arr[0], "foo.txt"), "positional /A");
        CHECK(streq((char *)arr[1], "bar.out"), "keyword /K with =");
        CHECK(arr[2] && *(long *)arr[2] == 42, "/N number");
        CHECK(arr[3] == -1 && arr[4] == 0, "/S switches");
        char **rest = (char **)arr[5];
        CHECK(rest && streq(rest[0], "two words") && streq(rest[1], "last") && !rest[2], "/M with quotes");
        FreeArgs(r);
    }
    static char bad[] = "TO=x\n";
    rda[0] = (long)bad; rda[1] = sizeof bad - 1; rda[2] = 0;
    CHECK(ReadArgs("FILE/A,TO/K", arr, rda) == NULL && IoErr() == 116, "missing /A -> error 116");
    FreeDosObject(5, rda);
}

/* ------------------------------------------------------------------ */
/* Self-modifying code: the translator must notice and retranslate. */
static UWORD smc[8] __attribute__((aligned(4)));

static void test_smc(void)
{
    PutStr("cpu: self-modifying code\n");
    long (*f)(void) = (long (*)(void))smc;
    smc[0] = 0x7005;                 /* moveq #5,d0 */
    smc[1] = 0x4E75;                 /* rts */
    CHECK(f() == 5, "generated code runs");
    smc[0] = 0x704D;                 /* moveq #77,d0 */
    CacheClearU();
    CHECK(f() == 77, "patched code runs (with CacheClearU)");
    long s = 0;
    for (int i = 0; i < 100; i++) {
        smc[0] = (UWORD)(0x7000 | i); /* no CacheClearU: write tracking must catch it */
        s += f();
    }
    CHECK(s == 4950, "patched 100 times without CacheClearU");
}

/* ------------------------------------------------------------------ */
/* Math libraries: doubles travel in d0:d1 */
#define LPD(off, base, x, y) ({ \
    register unsigned long _d0 _R(d0) = (unsigned long long)(x) >> 32, _d1 _R(d1) = (unsigned long)(x); \
    register unsigned long _d2 _R(d2) = (unsigned long long)(y) >> 32, _d3 _R(d3) = (unsigned long)(y); \
    register long _a0 _R(a0); register long _a1 _R(a1); \
    register APTR _a6 _R(a6) = (base); \
    __asm__ volatile ("jsr %c4(%%a6)" : "+r"(_d0), "+r"(_d1), "=r"(_a0), "=r"(_a1) \
                      : "i"(-(off)), "r"(_a6), "r"(_d2), "r"(_d3) : "cc", "memory"); \
    ((unsigned long long)_d0 << 32) | _d1; })

static void test_math(void)
{
    PutStr("math: mathieeedoubbas / mathieeedoubtrans\n");
    APTR bas = OpenLibrary("mathieeedoubbas.library", 34);
    APTR trans = OpenLibrary("mathieeedoubtrans.library", 34);
    CHECK(bas && trans, "open math libraries");
    if (!bas || !trans) return;
    unsigned long long two = LPD(36, bas, 2ULL << 32, 0);          /* IEEEDPFlt(d0 = 2) */
    CHECK(two == 0x4000000000000000ULL, "IEEEDPFlt");
    unsigned long long r = LPD(96, trans, two, 0);                  /* IEEEDPSqrt */
    CHECK(r == 0x3FF6A09E667F3BCDULL, "IEEEDPSqrt(2) bit-exact");
    unsigned long long q = LPD(84, bas, r, two);                    /* IEEEDPDiv(sqrt2, 2) */
    unsigned long long m = LPD(78, bas, q, two);                    /* IEEEDPMul(.., 2) */
    CHECK(m == r, "IEEEDPDiv/Mul round trip");
    CHECK((long)(LPD(30, bas, 0x4059000000000000ULL, 0) >> 32) == 100, "IEEEDPFix(100.0)");
    CloseLibrary(trans);
    CloseLibrary(bas);
}

/* ------------------------------------------------------------------ */
static void test_misc(void)
{
    PutStr("exec/dos: tasks, signals, variables\n");
    char *task = FindTask(NULL);
    CHECK(task && streq(*(char **)(task + 10), "selftest020"), "FindTask(NULL) name");
    CHECK((SetSignal(0, 0) & SIGBREAKF_CTRL_C) == 0, "no Ctrl-C pending");
    CHECK(SetVar("AMI68XTEST", "hello", -1, 0x200), "SetVar local");
    char vb[32];
    CHECK(GetVar("ami68xtest", vb, sizeof vb, 0x200) == 5 && streq(vb, "hello"), "GetVar");
    long val = 0;
    CHECK(StrToLong("  -1234xyz", &val) == 7 && val == -1234, "StrToLong");
    struct DateStamp ds;
    DateStamp(&ds);
    CHECK(ds.ds_Days > 16000, "DateStamp after 2021");
}

/* ------------------------------------------------------------------ */
static void test_system(void)
{
    PutStr("dos: child programs (SystemTagList)\n");
    long rc = SystemTagList("PROGDIR:hello uno due >T:ami68x-child.txt", 0);
    CHECK(rc == 0, "child runs, rc 0");
    char buf[200];
    BPTR f = Open("T:ami68x-child.txt", MODE_OLDFILE);
    long n = f ? Read(f, buf, sizeof buf - 1) : 0;
    if (f) Close(f);
    buf[n > 0 ? n : 0] = 0;
    int found = 0;
    for (char *q = buf; *q; q++) if (streq_prefix(q, "Arguments: uno due")) found = 1;
    CHECK(found, "child output redirected to a file");
    CHECK(SystemTagList("PROGDIR:exitcode", 0) == 7, "Exit(7) in a child returns 7");
    CHECK(SystemTagList("delete quiet T:ami68x-child.txt", 0) == 0, "built-in Delete");
    CHECK(Lock("T:ami68x-child.txt", SHARED_LOCK) == 0, "file deleted");
    CHECK(SystemTagList("no-such-command", 0) == 20, "unknown command -> 20");
}

int __main(void)
{
    DOSBase = OpenLibrary("dos.library", 37);
    if (!DOSBase) return 20;
    test_cpu();
    test_fmt();
    test_mem();
    test_files();
    test_readargs();
    test_smc();
    test_math();
    test_misc();
    test_system();
    Printf("%ld/%ld checks passed\n", (long)(checks - failures), (long)checks);
    CloseLibrary(DOSBase);
    return failures ? 10 : 0;
}
