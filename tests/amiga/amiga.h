/* Tiny freestanding AmigaOS API for the test programs (no NDK needed).
 * Library calls use the NDK "inline macros" technique: arguments are bound
 * to the registers the .fd file names, then jsr -LVO(a6). */
#ifndef AMIGA_H
#define AMIGA_H

typedef unsigned char  UBYTE;
typedef unsigned short UWORD;
typedef unsigned long  ULONG;
typedef long           LONG;
typedef void          *APTR;
typedef long           BPTR;
#define NULL ((void *)0)

extern APTR SysBase;
extern APTR DOSBase;
extern char *__argstr;
extern long __arglen;

#define _R(r) __asm__(#r)

#define LP0(off, base) ({ \
    register long _d0 _R(d0); register long _d1 _R(d1); register long _a0 _R(a0); register long _a1 _R(a1); \
    register APTR _a6 _R(a6) = (base); \
    __asm__ volatile ("jsr %c4(%%a6)" : "=r"(_d0), "=r"(_d1), "=r"(_a0), "=r"(_a1) \
                      : "i"(-(off)), "r"(_a6) : "fp0", "fp1", "cc", "memory"); _d0; })

#define LP1(off, base, v1, r1) ({ \
    long _v1 = (long)(v1); \
    register long _d0 _R(d0); register long _d1 _R(d1); register long _a0 _R(a0); register long _a1 _R(a1); \
    register APTR _a6 _R(a6) = (base); register long _n1 _R(r1) = _v1; \
    __asm__ volatile ("jsr %c4(%%a6)" : "=r"(_d0), "=r"(_d1), "=r"(_a0), "=r"(_a1) \
                      : "i"(-(off)), "r"(_a6), "r"(_n1) : "fp0", "fp1", "cc", "memory"); _d0; })

#define LP2(off, base, v1, r1, v2, r2) ({ \
    long _v1 = (long)(v1), _v2 = (long)(v2); \
    register long _d0 _R(d0); register long _d1 _R(d1); register long _a0 _R(a0); register long _a1 _R(a1); \
    register APTR _a6 _R(a6) = (base); register long _n1 _R(r1) = _v1; register long _n2 _R(r2) = _v2; \
    __asm__ volatile ("jsr %c4(%%a6)" : "=r"(_d0), "=r"(_d1), "=r"(_a0), "=r"(_a1) \
                      : "i"(-(off)), "r"(_a6), "r"(_n1), "r"(_n2) : "fp0", "fp1", "cc", "memory"); _d0; })

#define LP3(off, base, v1, r1, v2, r2, v3, r3) ({ \
    long _v1 = (long)(v1), _v2 = (long)(v2), _v3 = (long)(v3); \
    register long _d0 _R(d0); register long _d1 _R(d1); register long _a0 _R(a0); register long _a1 _R(a1); \
    register APTR _a6 _R(a6) = (base); register long _n1 _R(r1) = _v1; register long _n2 _R(r2) = _v2; \
    register long _n3 _R(r3) = _v3; \
    __asm__ volatile ("jsr %c4(%%a6)" : "=r"(_d0), "=r"(_d1), "=r"(_a0), "=r"(_a1) \
                      : "i"(-(off)), "r"(_a6), "r"(_n1), "r"(_n2), "r"(_n3) : "fp0", "fp1", "cc", "memory"); _d0; })

#define LP4(off, base, v1, r1, v2, r2, v3, r3, v4, r4) ({ \
    long _v1 = (long)(v1), _v2 = (long)(v2), _v3 = (long)(v3), _v4 = (long)(v4); \
    register long _d0 _R(d0); register long _d1 _R(d1); register long _a0 _R(a0); register long _a1 _R(a1); \
    register APTR _a6 _R(a6) = (base); register long _n1 _R(r1) = _v1; register long _n2 _R(r2) = _v2; \
    register long _n3 _R(r3) = _v3; register long _n4 _R(r4) = _v4; \
    __asm__ volatile ("jsr %c4(%%a6)" : "=r"(_d0), "=r"(_d1), "=r"(_a0), "=r"(_a1) \
                      : "i"(-(off)), "r"(_a6), "r"(_n1), "r"(_n2), "r"(_n3), "r"(_n4) : "fp0", "fp1", "cc", "memory"); _d0; })

/* exec.library */
#define OpenLibrary(n, v)        ((APTR)LP2(552, SysBase, n, a1, v, d0))
#define CloseLibrary(b)          LP1(414, SysBase, b, a1)
#define AllocMem(s, f)           ((APTR)LP2(198, SysBase, s, d0, f, d1))
#define FreeMem(p, s)            LP2(210, SysBase, p, a1, s, d0)
#define AllocVec(s, f)           ((APTR)LP2(684, SysBase, s, d0, f, d1))
#define FreeVec(p)               LP1(690, SysBase, p, a1)
#define AvailMem(f)              LP1(216, SysBase, f, d1)
#define FindTask(n)              ((APTR)LP1(294, SysBase, n, a1))
#define SetSignal(n, m)          ((ULONG)LP2(306, SysBase, n, d0, m, d1))
#define CreatePool(f, p, t)      ((APTR)LP3(696, SysBase, f, d0, p, d1, t, d2))
#define DeletePool(p)            LP1(702, SysBase, p, a0)
#define AllocPooled(p, s)        ((APTR)LP2(708, SysBase, p, a0, s, d0))
#define FreePooled(p, m, s)      LP3(714, SysBase, p, a0, m, a1, s, d0)
#define RawDoFmt(f, d, p, a)     ((APTR)LP4(522, SysBase, f, a0, d, a1, p, a2, a, a3))
#define CopyMem(s, d, n)         LP3(624, SysBase, s, a0, d, a1, n, d0)
#define CacheClearU()            LP0(636, SysBase)
#define CreateMsgPort()          ((APTR)LP0(666, SysBase))
#define DeleteMsgPort(p)         LP1(672, SysBase, p, a0)
#define PutMsg(p, m)             LP2(366, SysBase, p, a0, m, a1)
#define GetMsg(p)                ((APTR)LP1(372, SysBase, p, a0))
#define SetFunction(l, o, f)     ((APTR)LP3(420, SysBase, l, a1, o, a0, f, d0))

/* dos.library */
#define Open(n, m)               ((BPTR)LP2(30, DOSBase, n, d1, m, d2))
#define Close(f)                 LP1(36, DOSBase, f, d1)
#define Read(f, b, l)            LP3(42, DOSBase, f, d1, b, d2, l, d3)
#define Write(f, b, l)           LP3(48, DOSBase, f, d1, b, d2, l, d3)
#define Input()                  ((BPTR)LP0(54, DOSBase))
#define Output()                 ((BPTR)LP0(60, DOSBase))
#define Seek(f, p, m)            LP3(66, DOSBase, f, d1, p, d2, m, d3)
#define DeleteFile(n)            LP1(72, DOSBase, n, d1)
#define Lock(n, m)               ((BPTR)LP2(84, DOSBase, n, d1, m, d2))
#define UnLock(l)                LP1(90, DOSBase, l, d1)
#define Examine(l, f)            LP2(102, DOSBase, l, d1, f, d2)
#define ExNext(l, f)             LP2(108, DOSBase, l, d1, f, d2)
#define CreateDir(n)             ((BPTR)LP1(120, DOSBase, n, d1))
#define CurrentDir(l)            ((BPTR)LP1(126, DOSBase, l, d1))
#define IoErr()                  LP0(132, DOSBase)
#define DateStamp(d)             LP1(192, DOSBase, d, d1)
#define Delay(t)                 LP1(198, DOSBase, t, d1)
#define FGetC(f)                 LP1(306, DOSBase, f, d1)
#define FPutC(f, c)              LP2(312, DOSBase, f, d1, c, d2)
#define FGets(f, b, n)           ((char *)LP3(336, DOSBase, f, d1, b, d2, n, d3))
#define FPuts(f, s)              LP2(342, DOSBase, f, d1, s, d2)
#define VFPrintf(f, s, a)        LP3(354, DOSBase, f, d1, s, d2, a, d3)
#define NameFromLock(l, b, n)    LP3(402, DOSBase, l, d1, b, d2, n, d3)
#define PrintFault(c, h)         LP2(474, DOSBase, c, d1, h, d2)
#define ReadArgs(t, a, r)        ((APTR)LP3(798, DOSBase, t, d1, a, d2, r, d3))
#define FreeArgs(r)              LP1(858, DOSBase, r, d1)
#define MatchFirst(p, a)         LP2(822, DOSBase, p, d1, a, d2)
#define MatchNext(a)             LP1(828, DOSBase, a, d1)
#define MatchEnd(a)              LP1(834, DOSBase, a, d1)
#define GetVar(n, b, s, f)       LP4(906, DOSBase, n, d1, b, d2, s, d3, f, d4)
#define SetVar(n, b, s, f)       LP4(900, DOSBase, n, d1, b, d2, s, d3, f, d4)
#define PutStr(s)                LP1(948, DOSBase, s, d1)
#define SystemTagList(c, t)      LP2(606, DOSBase, c, d1, t, d2)
#define VPrintf(f, a)            LP2(954, DOSBase, f, d1, a, d2)
#define StrToLong(s, v)          LP2(816, DOSBase, s, d1, v, d2)
#define FilePart(p)              ((char *)LP1(870, DOSBase, p, d1))
#define AddPart(d, f, n)         LP3(882, DOSBase, d, d1, f, d2, n, d3)

#define MODE_OLDFILE   1005
#define MODE_NEWFILE   1006
#define SHARED_LOCK    -2
#define MEMF_ANY       0
#define MEMF_CLEAR     (1L << 16)
#define SIGBREAKF_CTRL_C (1L << 12)

struct DateStamp { LONG ds_Days, ds_Minute, ds_Tick; };
struct FileInfoBlock {
    LONG fib_DiskKey, fib_DirEntryType;
    char fib_FileName[108];
    LONG fib_Protection, fib_EntryType, fib_Size, fib_NumBlocks;
    struct DateStamp fib_Date;
    char fib_Comment[80];
    UWORD fib_OwnerUID, fib_OwnerGID;
    char fib_Reserved[32];
} __attribute__((aligned(4)));

/* Printf through dos.library VPrintf: RawDoFmt rules, so %ld for longs.
 * On the 68k all arguments are on the stack, so they already form the
 * argument array VPrintf wants (the classic Amiga idiom). */
__attribute__((noinline, unused)) static long Printf(const char *fmt, ...)
{
    __builtin_va_list ap;              /* on the 68k: pointer to the stacked arguments */
    __builtin_va_start(ap, fmt);
    long r = VPrintf(fmt, (long *)ap);
    __builtin_va_end(ap);
    return r;
}

static inline int strlen_(const char *s) { int n = 0; while (s[n]) n++; return n; }

#endif
