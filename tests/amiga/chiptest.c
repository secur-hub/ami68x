/* The custom chips at $DFF000 as a well-behaved program meets them: the
 * registers it reads, DMACON, and the blitter (copies with a shift and masks,
 * descending mode, area fill, lines, BZERO), with word, byte and long
 * accesses. */
#include "amiga.h"
#include "mini.h"

APTR DOSBase;
static int failures, checks;
#define CHECK(cond, what) do { checks++; if (!(cond)) { failures++; \
    Printf("  FAIL: %s (line %ld)\n", (long)(what), (long)__LINE__); } } while (0)

typedef volatile unsigned short vu16;
typedef volatile unsigned char vu8;
typedef volatile unsigned long vu32;
#define REG(o)  (*(vu16 *)(0xDFF000 + (o)))
#define REGB(o) (*(vu8 *)(0xDFF000 + (o)))
#define REGL(o) (*(vu32 *)(0xDFF000 + (o)))

enum { DMACONR = 0x002, VPOSR = 0x004, VHPOSR = 0x006, POTGOR = 0x016, INTENAR = 0x01C, INTREQR = 0x01E,
       BLTCON0 = 0x040, BLTCON1 = 0x042, BLTAFWM = 0x044, BLTALWM = 0x046, BLTCPT = 0x048, BLTBPT = 0x04C,
       BLTAPT = 0x050, BLTDPT = 0x054, BLTSIZE = 0x058, BLTCMOD = 0x060, BLTBMOD = 0x062, BLTAMOD = 0x064,
       BLTDMOD = 0x066, BLTBDAT = 0x072, BLTADAT = 0x074, DENISEID = 0x07C, DMACON = 0x096, INTREQ = 0x09C };

static void wait_blit(void)
{
    (void)REG(DMACONR);                         /* the first read, as the HRM says */
    while (REG(DMACONR) & 0x4000) ;             /* BBUSY */
}

static unsigned short *buf;                     /* chip RAM: 16 rows of 4 words */
#define ROWW 4
static unsigned short *row(int y) { return buf + y * ROWW; }

int __main(void)
{
    DOSBase = OpenLibrary("dos.library", 37);
    if (!DOSBase) return 20;
    PutStr("chips: custom registers and the blitter\n");

    /* what is there to read */
    CHECK((REG(VPOSR) & 0x7F00) == 0x2300, "VPOSR: Alice, PAL");
    CHECK((REG(DENISEID) & 0xFF) == 0xF8, "DENISEID: Lisa");
    CHECK(REG(POTGOR) == 0xFF00, "POTGOR: mouse buttons up");
    CHECK(REGB(DENISEID + 1) == 0xF8, "a byte read");
    int moved = 0;
    unsigned short b0 = REG(VHPOSR);
    for (long i = 0; i < 200000 && !moved; i++) moved = REG(VHPOSR) != b0;
    CHECK(moved, "the beam moves");

    /* DMACON: set and clear, bit 15 says which */
    REG(DMACON) = 0x0100;
    CHECK(!(REG(DMACONR) & 0x0100), "DMACON: BPLEN cleared");
    REG(DMACON) = 0x8100;
    CHECK(REG(DMACONR) & 0x0100, "DMACON: BPLEN set");
    CHECK(REGB(DMACONR) & 0x02, "a byte read of DMACONR: BPLEN");

    buf = AllocMem(16 * ROWW * 2, 0x10003);     /* MEMF_CHIP | MEMF_PUBLIC | MEMF_CLEAR */
    if (!buf) { PutStr("no chip memory\n"); return 20; }

    /* A to D, shifted 4 bits right, masks on the first and last word: rows 0-1 into rows 4-5 */
    row(0)[0] = 0x1234; row(0)[1] = 0x5678; row(0)[2] = 0x9ABC;
    row(1)[0] = 0xFFFF; row(1)[1] = 0xFFFF; row(1)[2] = 0xFFFF;
    wait_blit();
    REGL(BLTCON0) = 0x49F00000;                 /* a long write: BLTCON0 = $49F0 (A D, D = A, shift 4), BLTCON1 = 0 */
    REGL(BLTAFWM) = 0xFFFFFF00;                 /* FWM = $FFFF, LWM = $FF00 */
    REGL(BLTAPT) = (unsigned long)row(0);
    REGL(BLTDPT) = (unsigned long)row(4);
    REG(BLTAMOD) = (ROWW - 3) * 2;
    REG(BLTDMOD) = (ROWW - 3) * 2;
    REG(BLTSIZE) = 2 << 6 | 3;
    wait_blit();
    CHECK(row(4)[0] == 0x0123 && row(4)[1] == 0x4567 && row(4)[2] == 0x89A0, "A to D with a shift and LWM");
    CHECK(row(5)[0] == 0x0FFF && row(5)[1] == 0xFFFF && row(5)[2] == 0xFFF0, "the shift carries from word to word");
    CHECK(REG(INTREQR) & 0x0040, "INTREQ: BLIT");
    REG(INTREQ) = 0x0040;
    CHECK(!(REG(INTREQR) & 0x0040), "INTREQ cleared");
    CHECK(!(REG(DMACONR) & 0x2000), "BZERO off: something was written");

    /* minterm with C: D = A xor C (an inversion where A is 1), A from BLTADAT */
    row(6)[0] = 0x00FF; row(6)[1] = 0x0F0F;
    REG(BLTCON0) = 0x035A;                      /* C D, minterm A xor C */
    REG(BLTCON1) = 0;
    REG(BLTAFWM) = 0xFFFF; REG(BLTALWM) = 0xFFFF;
    REG(BLTADAT) = 0xFFFF;
    REGL(BLTCPT) = (unsigned long)row(6);
    REGL(BLTDPT) = (unsigned long)row(6);
    REG(BLTCMOD) = 0; REG(BLTDMOD) = 0;
    REG(BLTSIZE) = 1 << 6 | 2;
    wait_blit();
    CHECK(row(6)[0] == 0xFF00 && row(6)[1] == 0xF0F0, "A xor C from BLTADAT");

    /* nothing written: BZERO */
    REG(BLTCON0) = 0x0100;                      /* D only, minterm 0 */
    REGL(BLTDPT) = (unsigned long)row(7);
    REG(BLTSIZE) = 1 << 6 | 1;
    wait_blit();
    CHECK(REG(DMACONR) & 0x2000, "BZERO on: all zero");
    CHECK(REGB(DMACONR) & 0x20, "BZERO in a byte read");

    /* descending: B to D, shifted 4 bits left, from the last word */
    row(8)[0] = 0x1234; row(8)[1] = 0x5678;
    REG(BLTCON0) = 0x05CC;                      /* B D, D = B */
    REG(BLTCON1) = 0x4002;                      /* B shift 4, DESC */
    REGL(BLTBPT) = (unsigned long)&row(8)[1];
    REGL(BLTDPT) = (unsigned long)&row(9)[1];
    REG(BLTBMOD) = 0; REG(BLTDMOD) = 0;
    REG(BLTSIZE) = 1 << 6 | 2;
    wait_blit();
    CHECK(row(9)[0] == 0x2345 && row(9)[1] == 0x6780, "descending, B shifted left");

    /* inclusive fill: the outline of a box, filled from the right edge, descending */
    row(10)[0] = 0x0810; row(11)[0] = 0x0810; row(12)[0] = 0x0000;
    REG(BLTCON0) = 0x09F0;                      /* A D, D = A */
    REG(BLTCON1) = 0x000A;                      /* IFE, DESC */
    REG(BLTAFWM) = 0xFFFF; REG(BLTALWM) = 0xFFFF;
    REGL(BLTAPT) = (unsigned long)&row(12)[0];
    REGL(BLTDPT) = (unsigned long)&row(12)[0];
    REG(BLTAMOD) = (ROWW - 1) * 2; REG(BLTDMOD) = (ROWW - 1) * 2;
    REG(BLTSIZE) = 3 << 6 | 1;
    wait_blit();
    CHECK(row(10)[0] == 0x0FF0 && row(11)[0] == 0x0FF0 && row(12)[0] == 0, "inclusive fill");

    /* exclusive fill: the right edge stays out */
    row(10)[0] = 0x0810;
    REG(BLTCON1) = 0x0012;                      /* EFE, DESC */
    REGL(BLTAPT) = (unsigned long)&row(10)[0];
    REGL(BLTDPT) = (unsigned long)&row(10)[0];
    REG(BLTSIZE) = 1 << 6 | 1;
    wait_blit();
    CHECK(row(10)[0] == 0x07F0, "exclusive fill");

    /* a line from (0, 14) to (7, 14): octant 4 (dx > dy, right, down), dy = 0 */
    {
        int dx = 7, dy = 0, x0 = 0, y0 = 14;
        unsigned short *start = row(y0) + (x0 >> 4);
        REG(BLTADAT) = 0x8000;
        REG(BLTBDAT) = 0xFFFF;                  /* texture: solid */
        REG(BLTAFWM) = 0xFFFF; REG(BLTALWM) = 0xFFFF;
        REG(BLTAMOD) = (unsigned short)(4 * (dy - dx));
        REG(BLTBMOD) = (unsigned short)(4 * dy);
        REG(BLTCMOD) = ROWW * 2; REG(BLTDMOD) = ROWW * 2;
        REGL(BLTAPT) = (unsigned long)(short)(4 * dy - 2 * dx);
        REGL(BLTCPT) = (unsigned long)start;
        REGL(BLTDPT) = (unsigned long)start;
        REG(BLTCON0) = (unsigned short)((x0 & 15) << 12 | 0x0BCA);   /* A C D, D = A ? B : C */
        REG(BLTCON1) = (unsigned short)((4 * dy - 2 * dx) < 0 ? 0x0040 : 0) | 0x0010 | 0x0001;   /* octant SUD, LINE */
        REG(BLTSIZE) = (unsigned short)((dx + 1) << 6 | 2);
        wait_blit();
        CHECK(row(14)[0] == 0xFF00, "a horizontal line");
    }

    FreeMem(buf, 16 * ROWW * 2);
    Printf("%ld/%ld checks passed\n", (long)(checks - failures), (long)checks);
    CloseLibrary(DOSBase);
    return failures ? 10 : 0;
}
