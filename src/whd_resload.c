/* WHDLoad mode: ami68x --whdload Game.slave [options]  (WHDLOAD.md, M2)
 *
 * The Slave is started the way WHDLoad starts it (autodoc, "CONVENTIONS for
 * ws_GameLoader"), with the operating system off:
 *  - BaseMem from $0: $4 = $f0000001, $1000 = $FFFFFFFE (copper end),
 *    the rest $CCCCCCCC (0 with WHDLF_ClearMem);
 *  - the Slave, the resload tower and ExpMem ($DDDDDDDD) in fast RAM, apart
 *    from each other, so that a reference that leaves one of them is caught;
 *  - SR = $2000, SSP = BaseMem, USP = SSP - $400, A0 = resload base;
 *  - dmacon = intena = 0, cop1lc = cop2lc = $1000.
 * The tower has 4 bytes per function, as WHDLoad's JMP tower: a line-A
 * opcode that calls the C function here, and RTS. The functions follow the
 * autodoc's entries one by one; one not written yet stops the program with
 * a message that names it, it never pretends to work.
 *
 * The CPU runs on the interpreter in this mode (the JIT is not needed at
 * the speed of an A500), with separate supervisor and user stacks. */
#define _GNU_SOURCE
#include "whd.h"
#include "cpu.h"
#include "chip.h"
#include "util.h"
#include "launcher.h"
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>
#include <limits.h>
#include <sys/stat.h>
#include <errno.h>

whd_t g_whd;
extern int g_sv_stacks;                      /* cpu.c: SR's S bit switches A7 */
extern int (*g_hle_hook)(cpu_t *c, uint32_t id);
void chip_whd_reset(int aga, int ntsc);

#define T_FIRST 0x800                         /* line-A numbers of the tower */
#define T_COUNT 36                            /* resload_Install .. resload_ReadJoyPort */

static const char *const fnames[T_COUNT] = {
    "Install", "Abort", "LoadFile", "SaveFile", "SetCACR", "ListFiles", "Decrunch", "LoadFileDecrunch",
    "FlushCache", "GetFileSize", "DiskLoad", "DiskLoadDev", "CRC16", "Control", "SaveFileOffset",
    "ProtectRead", "ProtectReadWrite", "ProtectWrite", "ProtectRemove", "LoadFileOffset", "Relocate",
    "Delay", "DeleteFile", "ProtectSMC", "SetCPU", "Patch", "LoadKick", "Delta", "GetFileSizeDec",
    "PatchSeg", "Examine", "ExNext", "GetCustom", "VSNPrintF", "Log", "ReadJoyPort",
};

static const char *const reasons[] = {
    [1] = "DOSREAD", "DOSWRITE", "EXCEPTION", "RESET", "DEBUG", "DOSLIST", "DISKLOAD", "DISKLOADDEV",
    "WRONGVER", "OSEMUFAIL", "REQ68020", "REQAGA", "MUSTNTSC", "MUSTPAL", "MUSTREG", "BADEXE", "BADSR",
    "BADRETREGS", "MMUTABLE", "BADSP", "ILLEGALARGS", "BADVERSION", "FALSEMODE", "ACCESSFAULT", "BLITWAIT",
    "BLITSIZE", "DELETEFILE", "INTERNAL", "SMC", "DECRUNCH", "RESLOADTWICE", "SNOOPSSPMODI", "LOADKICKLOAD",
    "LOADKICKCRC", NULL, "LOADKICKREL", "WDLTWD", "WDLTIN", "WDLTAPPLY", "WDLTOUT", "BADCACR", "BADCOP",
    "FAILMSG", "XPKPACKED", "RESTART", "EXTINT", "BADVBR", "PROTECTSMC", "PRELOAD", "PATCHCMD", "PATCHDEST",
    "PATCHSEGOFF", "PATCHDATA", "PATCHBADSEG", "SMCISTMISS", "BLITLINE", "FULLCHIP", "PATCHMAX",
    "LOADKICKEXT", "ILLEGALNAME", "RESINTBLT", "BADSPINT", "PATCHALIGN", "PATCHIF", "PATCHIFBITS",
    "AFTWICE", "FCFLUSH", "NOEXAMINE", "RELOCATEOVERLAP", "PRELOADSMART", "BADQUITKEY", "COPJMPBLT",
    "PATCHSLAVE",
};

static const char *reason_name(uint32_t r)
{
    if (r == (uint32_t)TDREASON_OK) return "OK";
    return r < sizeof reasons / sizeof *reasons && reasons[r] ? reasons[r] : "?";
}

char *whd_gstr(uint32_t a)
{
    size_t n = 0;
    while (n < 4096 && mem_valid(a + (uint32_t)n, 1) && rd8(a + (uint32_t)n)) n++;
    char *s = malloc(n + 1);
    if (!s) fatal("out of memory");
    for (size_t i = 0; i < n; i++) s[i] = (char)rd8(a + (uint32_t)i);
    s[n] = 0;
    return s;
}

void whd_finish(int code)
{
    if (whd_fullchip_check()) code = 100 + TDREASON_FULLCHIP;
    if (whd_files_flush() && code == 0) code = 100 + TDREASON_FCFLUSH;   /* the write cache could not be written */
    const char *st = getenv("AMI68X_WHDSTATS");
    if (st && *st == '1') whd_stats_print();
    fflush(stdout);
    fflush(stderr);
    launcher_exit_code(code);
    exit(code);
}

/* ---- the end: resload_Abort and the errors WHDLoad stops with ---- */

void whd_abort(uint32_t reason, uint32_t primary, uint32_t secondary)
{
    int it = g_whd.it;
    char *s = NULL;
    if (g_whd.trace) fprintf(stderr, "[whd] abort TDREASON_%s (%d) $%X $%X\n", reason_name(reason), (int)reason, primary, secondary);
    switch ((int)reason) {
    case TDREASON_OK:
        whd_finish(0);
    case TDREASON_DOSREAD: case TDREASON_DOSWRITE: case TDREASON_DELETEFILE: case TDREASON_DOSLIST:
        s = whd_gstr(secondary);
        fprintf(stderr, it ? "WHDLoad: TDREASON_%s: errore DOS #%u su \"%s\"\n" : "WHDLoad: TDREASON_%s: DOS error #%u on \"%s\"\n",
                reason_name(reason), primary, s);
        break;
    case TDREASON_DISKLOAD:
        fprintf(stderr, it ? "WHDLoad: TDREASON_DISKLOAD: errore DOS #%u leggendo il disco %u\n"
                           : "WHDLoad: TDREASON_DISKLOAD: DOS error #%u reading disk %u\n", primary, secondary);
        break;
    case TDREASON_DISKLOADDEV:
        fprintf(stderr, it ? "WHDLoad: TDREASON_DISKLOADDEV: errore trackdisk #%u\n" : "WHDLoad: TDREASON_DISKLOADDEV: trackdisk error #%u\n",
                primary);
        break;
    case TDREASON_FAILMSG:
        s = whd_gstr(primary);
        fprintf(stderr, "WHDLoad: TDREASON_FAILMSG: %s\n", s);
        break;
    case TDREASON_DEBUG:
        fprintf(stderr, it ? "WHDLoad: uscita con debug, PC=$%08X SR=$%04X (ami68x non scrive file di dump)\n"
                           : "WHDLoad: quit with debug, PC=$%08X SR=$%04X (ami68x writes no dump files)\n", primary, secondary & 0xFFFF);
        break;
    default:
        fprintf(stderr, "WHDLoad: TDREASON_%s (%d) $%X $%X\n", reason_name(reason), (int)reason, primary, secondary);
    }
    free(s);
    whd_finish(reason <= 155 ? 100 + (int)reason : 20);
}

void whd_fail(uint32_t reason, const char *fmt, ...)
{
    va_list ap;
    if (g_whd.fn) fprintf(stderr, "WHDLoad: TDREASON_%s: resload_%s: ", reason_name(reason), g_whd.fn);
    else fprintf(stderr, "WHDLoad: TDREASON_%s: ", reason_name(reason));      /* before the Slave runs */
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fprintf(stderr, "\n");
    if (g_whd.trace) fprintf(stderr, "[whd] abort TDREASON_%s (%d)\n", reason_name(reason), (int)reason);
    whd_finish(100 + (int)reason);
}

/* ---- memory arguments ---- */

int whd_area(uint32_t a, uint32_t *start, uint32_t *end)
{
    if (a < g_whd.basemem) { *start = 0; *end = g_whd.basemem; return 1; }
    if (g_whd.expsize && a >= g_whd.exp && a - g_whd.exp < g_whd.expsize) { *start = g_whd.exp; *end = g_whd.exp + g_whd.expsize; return 2; }
    if (a >= g_whd.slave && a < g_whd.slave_end) { *start = g_whd.slave; *end = g_whd.slave_end; return 3; }
    if (whd_kick_rom(a, start, end)) return 4;     /* kickemu: the image's copy at the ROM's address */
    return 0;
}

static int overlap(uint32_t a, uint32_t n, uint64_t lo, uint64_t hi) { return (uint64_t)a < hi && (uint64_t)a + n > lo; }

void whd_chk(cpu_t *c, uint32_t a, uint32_t n, const char *areg, const char *nreg, int write)
{
    uint32_t s, e;
    int it = g_whd.it;
    if (!n) return;
    if (!whd_area(a, &s, &e))
        whd_fail(TDREASON_ILLEGALARGS, it ? "%s = $%X non è in BaseMem, ExpMem o nello Slave" : "%s = $%X is not in BaseMem, ExpMem or the Slave", areg, a);
    if ((uint64_t)a + n > e)
        whd_fail(TDREASON_ILLEGALARGS, it ? "%s = $%X: l'area $%X-$%X va oltre la fine della memoria ($%X)"
                                          : "%s = $%X: the area $%X-$%X goes past the end of its memory ($%X)",
                 nreg, n, a, (uint32_t)((uint64_t)a + n - 1), e);
    if (write != 1) return;
    /* WHDLoad keeps the stacks for itself: 64 bytes below the active one
     * (and the return address on it), 64 below the other one. Only for the
     * functions given a length (write == 1): LoadFile, LoadFileDecrunch and
     * Decrunch have none, and WHDLoad does not check them (write == 2) */
    int super = c->sr_hi & 0x2000;
    uint32_t sp = c->a[7], osp = c->other_sp;
    if (overlap(a, n, (uint64_t)sp - 64, (uint64_t)sp + 4))
        whd_fail(TDREASON_ILLEGALARGS, it ? "%s = $%08X: l'area $%X-$%X tocca lo stack" : "%s = $%08X: the area $%X-$%X meets the stack",
                 super ? "SSP" : "USP", sp, a, a + n - 1);
    if (overlap(a, n, (uint64_t)osp - 64, osp))
        whd_fail(TDREASON_ILLEGALARGS, it ? "%s = $%08X: l'area $%X-$%X tocca lo stack" : "%s = $%08X: the area $%X-$%X meets the stack",
                 super ? "USP" : "SSP", osp, a, a + n - 1);
}

void whd_wrote(uint32_t a, uint32_t n)
{
    if (n) blocks_flush_range(a, n);
}

/* ---- resload_Control ---- */

#define WHDLTAG 0x88000000u
enum {
    T_ATTNFLAGS, T_ECLOCKFREQ, T_MONITOR, T_P1, T_P2, T_P3, T_BUTTONWAIT, T_CUSTOM1, T_CUSTOM2, T_CUSTOM3,
    T_CUSTOM4, T_CUSTOM5, T_CBSWITCH, T_CHIPREVBITS, T_IOERR, T_P4, T_CBAF, T_VERSION, T_REVISION, T_BUILD,
    T_TIME, T_BPLCON0, T_KEYTRANS, T_CHKBLTWAIT, T_CHKBLTSIZE, T_CHKBLTHOG, T_CHKCOLBST, T_LANG, T_DBGADR,
    T_DBGSEG, T_CHKCOPCON, T_P5, T_CUST_DISABLE, T_CUST_READ, T_CUST_WRITE, T_CUST_STROBE, T_P6, T_P7, T_P8,
    T_P9, T_EXPMEMSIZE,
};

#define PRIV_TIME    0                        /* whdload_time, 18 bytes */
#define PRIV_KEYS    32                       /* 512 bytes: rawkey -> ASCII */
#define PRIV_SIZE    (PRIV_KEYS + 512)

static void fill_time(uint32_t p)
{
    time_t t = time(NULL);
    struct tm tm;
    localtime_r(&t, &tm);
    long long local = (long long)t + host_gmtoff((long long)t);
    long long days = local / 86400 - 2922;            /* 1978-01-01 */
    long secs = (long)(local % 86400);
    wr32(p + 0, (uint32_t)days);
    wr32(p + 4, (uint32_t)(secs / 60));
    wr32(p + 8, (uint32_t)(secs % 60) * 50);
    wr8(p + 12, (uint32_t)(tm.tm_year % 100));
    wr8(p + 13, (uint32_t)tm.tm_mon + 1);
    wr8(p + 14, (uint32_t)tm.tm_mday);
    wr8(p + 15, (uint32_t)tm.tm_hour);
    wr8(p + 16, (uint32_t)tm.tm_min);
    wr8(p + 17, (uint32_t)tm.tm_sec);
}

/* the US keymap, for WHDLTAG_KEYTRANS_GET: no modifier, Shift, Alt, Shift+Alt */
static void fill_keys(uint32_t p)
{
    static const char *const rows[2] = {
        "`1234567890-=\\\0" "0qwertyuiop[]\0" "123asdfghjkl;'\0\0" "456\0zxcvbnm,./\0.789 ",
        "~!@#$%^&*()_+|\0" "0QWERTYUIOP{}\0" "123ASDFGHJKL:\"\0\0" "456\0ZXCVBNM<>?\0.789 ",
    };
    for (int sh = 0; sh < 2; sh++) {
        uint8_t t[128] = { 0 };
        memcpy(t, rows[sh], 0x41);
        t[0x41] = 8; t[0x42] = 9; t[0x43] = 13; t[0x44] = 13; t[0x46] = 0x7F; t[0x4A] = '-';
        t[0x5A] = '('; t[0x5B] = ')'; t[0x5C] = '/'; t[0x5D] = '*'; t[0x5E] = '+';
        for (int k = 0; k < 128; k++) {
            wr8(p + (uint32_t)(sh * 128 + k), t[k]);
            wr8(p + (uint32_t)(256 + sh * 128 + k), t[k]);   /* Alt: as without it */
        }
    }
}

static int r_Control(cpu_t *c)
{
    uint32_t p = c->a[0];
    int ok = 1, n = 0;
    while (p && n++ < 1000) {
        uint32_t s, e;
        if (!whd_area(p, &s, &e) || p + 4 > e) whd_fail(TDREASON_ILLEGALARGS, "A0 = $%X", p);
        uint32_t tag = rd32(p);
        if (tag == 0) break;                          /* TAG_DONE: no ti_Data read */
        if (p + 8 > e) whd_fail(TDREASON_ILLEGALARGS, "A0 = $%X", p);
        uint32_t data = rd32(p + 4);
        if (tag == 1) { p += 8; continue; }           /* TAG_IGNORE */
        if (tag == 2) { p = data; continue; }         /* TAG_MORE */
        if (tag == 3) { p += 8 * (data + 1); continue; }   /* TAG_SKIP */
        uint32_t v = 0;
        int get = 1;
        switch (tag - WHDLTAG) {
        case T_ATTNFLAGS:    v = 0x0033; break;      /* 68010 68020 68881 68882: ami68x's CPU */
        case T_ECLOCKFREQ:   v = whd_cpu_hz() / 10; break;                 /* PAL 709379, NTSC 715909 */
        case T_MONITOR:      v = g_whd.ntsc ? 0x00011000 : 0x00021000; break;   /* NTSC_MONITOR_ID, PAL_MONITOR_ID */
        case T_BUTTONWAIT:   v = g_whd.buttonwait ? 0xFFFFFFFFu : 0; break;
        case T_CUSTOM1: case T_CUSTOM2: case T_CUSTOM3: case T_CUSTOM4: case T_CUSTOM5:
            v = (uint32_t)g_whd.custom[tag - WHDLTAG - T_CUSTOM1]; break;
        case T_CHIPREVBITS:  v = g_whd.aga ? 0x0F : 0x03; break;   /* HR Agnus, HR Denise; AGA: AA Alice, AA Lisa */
        case T_IOERR:        v = g_whd.ioerr; break;
        case T_VERSION:      v = WHD_MAX_VERSION; break;
        case T_REVISION:     v = 0; break;
        case T_BUILD:        v = 0; break;
        case T_TIME:         fill_time(g_whd.priv + PRIV_TIME); v = g_whd.priv + PRIV_TIME; break;
        case T_BPLCON0:      v = 0x0200; break;
        case T_KEYTRANS:     v = g_whd.priv + PRIV_KEYS; break;
        case T_LANG:         v = g_whd.it ? 6 : 2; break;   /* lowlevel.library: LANG_ITALIAN, LANG_ENGLISH */
        case T_EXPMEMSIZE:   v = g_whd.expsize; break;
        /* Private3: not 0 for a registered WHDLoad. Slaves of its shareware
         * years ("Civilization" AGA, 2009) stop with TDREASON_MUSTREG on 0.
         * WHDLoad ended registration with 18.2, and ami68x says it is 20 */
        case T_P3:           v = 1; break;
        /* WHDLoad's private borders between the shadow memory (the low and
         * the high part of BaseMem, swapped with the OS's) and the memory it
         * gives directly; its QA suite saves files across them. BaseMem is
         * one block of host memory here: the borders said are a quarter and
         * three quarters of it, nothing changes at them */
        case T_P6: case T_P7: v = 0; break;           /* other private ones, known to WHDLoad: nothing here */
        case T_P8:           v = (g_whd.basemem / 4) & ~0xFFFu; break;
        case T_P9:           v = (g_whd.basemem / 4 * 3) & ~0xFFFu; break;
        case T_CBSWITCH:     g_whd.cbswitch = data; get = 0; break;   /* never called: no switch to the OS here */
        case T_CBAF:         g_whd.cbaf = data; get = 0; break;
        case T_DBGADR:       g_whd.dbgadr = data; get = 0; break;
        case T_DBGSEG:       g_whd.dbgadr = data * 4 + 4; get = 0; break;
        /* the Snoop checks need the MMU of a real Amiga: no Snoop here */
        case T_CHKBLTWAIT: case T_CHKBLTSIZE: case T_CHKBLTHOG: case T_CHKCOLBST: case T_CHKCOPCON:
        case T_CUST_DISABLE: case T_CUST_READ: case T_CUST_WRITE: case T_CUST_STROBE:
            get = 0; break;
        default:
            /* autodoc, BUGS: an unknown tag stops the processing */
            if (g_whd.trace) fprintf(stderr, "[whd]   Control: tag $%08X unknown, stop\n", tag);
            ok = 0;
            p = 0;
            continue;
        }
        if (get) wr32(p + 4, v);
        if (g_whd.trace) fprintf(stderr, "[whd]   Control: tag $%08X %s $%X\n", tag, get ? "=" : "<-", get ? v : data);
        p += 8;
    }
    c->d[0] = ok ? 0xFFFFFFFFu : 0;
    return 0;
}

/* ---- the simple ones ---- */

static int r_Abort(cpu_t *c)
{
    uint32_t sp = c->a[7], s, e;   /* reached by JMP: the arguments are at (a7) */
    if (!whd_area(sp, &s, &e) || sp + 4 > e) whd_fail(TDREASON_ILLEGALARGS, "SP = $%X", sp);
    /* the primary and secondary arguments only as far as the stack goes:
     * TDREASON_OK pushed alone at the top of BaseMem has none */
    whd_abort(rd32(sp), sp + 8 <= e ? rd32(sp + 4) : 0, sp + 12 <= e ? rd32(sp + 8) : 0);
}

static uint16_t crc16_at(uint32_t a, uint32_t n)
{
    uint16_t crc = 0;                             /* CRC-16/ARC: polynomial $8005, reflected */
    for (uint32_t i = 0; i < n; i++) {
        crc ^= (uint16_t)rd8(a + i);
        for (int b = 0; b < 8; b++) crc = (crc & 1) ? (uint16_t)((crc >> 1) ^ 0xA001) : (uint16_t)(crc >> 1);
    }
    return crc;
}

/* resload_Delta(src A0, dest A1, delta A2): a WDelta file (Bert Jahn's
 * WDelta, Aminet util/cli/WDelta.lha) turns src into dest. The header:
 * "WDLT", the lengths of input, output and commands, their CRC16s and
 * the header's (bytes 4-$15); then commands, a byte each: bits 6-5 the
 * kind (0 copy from src, 1 replace: skip src and copy from the delta,
 * 2 insert from the delta, 3 skip src), bits 4-0 the count - 1, or with
 * bit 7 set those 5 bits and the next byte, + 32 */
static int r_Delta(cpu_t *c)
{
    whd_t *w = &g_whd;
    uint32_t src = c->a[0], dst = c->a[1], d = c->a[2];
    whd_chk(c, d, 0x18, "A2", "A2", 0);
    uint32_t lin = rd32(d + 4), lout = rd32(d + 8), lwd = rd32(d + 12);
    if (rd32(d) != 0x57444C54u || crc16_at(d + 4, 0x12) != rd16(d + 0x16))
        whd_fail(TDREASON_WDLTWD, w->it ? "A2 = $%X non è un file WDelta (o la sua intestazione è rovinata)"
                                        : "A2 = $%X is not a WDelta file (or its header is damaged)", d);
    whd_chk(c, d + 0x18, lwd, "A2", "A2", 0);
    if (crc16_at(d + 0x18, lwd) != rd16(d + 0x14))
        whd_fail(TDREASON_WDLTWD, w->it ? "il CRC16 dei dati WDelta a $%X è sbagliato" : "the CRC16 of the WDelta data at $%X is wrong", d);
    whd_chk(c, src, lin, "A0", "A0", 0);
    whd_chk(c, dst, lout, "A1", "A1", 1);
    uint16_t cin = crc16_at(src, lin);
    if (cin != rd16(d + 0x10))
        whd_fail(TDREASON_WDLTIN, w->it ? "i dati a $%X (CRC16 $%04X) non sono quelli per cui è fatto il file WDelta ($%04X)"
                                        : "the data at $%X (CRC16 $%04X) are not those the WDelta file is for ($%04X)", src, cin, rd16(d + 0x10));
    uint8_t *out = malloc(lout ? lout : 1);
    uint32_t o = 0, i = 0, p = d + 0x18, pe = p + lwd;
    int bad = 0;
    while (o < lout && !bad) {
        if (p >= pe) { bad = 1; break; }
        uint32_t b = rd8(p++), n = b & 0x1F;
        if (b & 0x80) { if (p >= pe) { bad = 1; break; } n = (n << 8 | rd8(p++)) + 32; }
        n++;
        uint32_t k = (b >> 5) & 3;
        if (k == 3) { i += n; continue; }                        /* skip input */
        if (o + n > lout) { bad = 1; break; }
        if (k == 0) {                                            /* copy input */
            if ((uint64_t)i + n > lin) { bad = 1; break; }
            for (uint32_t j = 0; j < n; j++) out[o++] = rd8(src + i++);
        } else {                                                 /* 1 replace, 2 insert: from the delta */
            if ((uint64_t)p + n > pe) { bad = 1; break; }
            if (k == 1) i += n;
            for (uint32_t j = 0; j < n; j++) out[o++] = rd8(p++);
        }
    }
    if (bad || o != lout || p != pe) {
        free(out);
        whd_fail(TDREASON_WDLTAPPLY, w->it ? "il file WDelta a $%X non si applica: i comandi escono dai dati"
                                           : "the WDelta file at $%X does not apply: its commands run out of the data", d);
    }
    for (uint32_t j = 0; j < lout; j++) wr8(dst + j, out[j]);
    free(out);
    whd_wrote(dst, lout);
    if (crc16_at(dst, lout) != rd16(d + 0x12))
        whd_fail(TDREASON_WDLTOUT, w->it ? "il risultato a $%X non ha il CRC16 atteso ($%04X)"
                                         : "the result at $%X does not have the CRC16 expected ($%04X)", dst, rd16(d + 0x12));
    return 0;
}

static int r_CRC16(cpu_t *c)
{
    uint32_t n = c->d[0], a = c->a[0];
    whd_chk(c, a, n, "A0", "D0", 0);
    uint16_t crc = 0;                             /* CRC-16/ARC: polynomial $8005, reflected */
    for (uint32_t i = 0; i < n; i++) {
        crc ^= (uint16_t)rd8(a + i);
        for (int b = 0; b < 8; b++) crc = (crc & 1) ? (uint16_t)((crc >> 1) ^ 0xA001) : (uint16_t)(crc >> 1);
    }
    c->d[0] = crc;
    return 0;
}

static int r_FlushCache(cpu_t *c) { return 0; }   /* translated code follows every write already */

static int r_SetCACR(cpu_t *c)
{
    uint32_t old = g_whd.cacr;
    g_whd.cacr = (old & ~c->d[1]) | (c->d[0] & c->d[1] & 0x0101);
    c->d[0] = old;
    return 0;
}

static int r_SetCPU(cpu_t *c)
{
    uint32_t old = g_whd.cpu;
    g_whd.cpu = (old & ~c->d[1]) | (c->d[0] & c->d[1]);
    c->d[0] = old;
    return 0;
}

/* D0 tenths of a second on the emulated clock, or until a key or a button
 * goes down. The program's interrupts go on meanwhile: the line-A runs
 * again until the time is over, time jumping to the next event each time. */
static int r_Delay(cpu_t *c)
{
    whd_t *w = &g_whd;
    if (!w->delay_end) {
        if (!c->d[0]) return 0;
        w->delay_end = whd_cycles() + (uint64_t)c->d[0] * (whd_cpu_hz() / 10);   /* tenths of a second */
        w->key_pressed = 0;
    }
    if (whd_cycles() >= w->delay_end || w->key_pressed || w->fire || (w->joy[0] | w->joy[1]) & 0x00E00000u) {
        w->delay_end = 0;
        return 0;
    }
    whd_idle(w->delay_end);
    c->pc = c->cur->pc;                                /* the same line-A, once more */
    return 1;
}

/* the state of a joystick port as lowlevel.library's ReadJoyPort gives it */
static int r_ReadJoyPort(cpu_t *c)
{
    uint32_t a = c->d[0], port = a & 0x3FFFFFFFu;
    if (port > 3) whd_fail(TDREASON_ILLEGALARGS, "D0 = $%X", a);
    if (port < 2) chip_write16(0x034, 0xFF00);         /* POTGO, as WHDLoad leaves it */
    c->d[0] = (a & 0x40000000u) ? 0x20000000u | (g_whd.joy[port] & 0x00E00000u) | (port == 0 ? g_whd.mouse : 0)   /* RJP_TYPE_MOUSE */
                                : (g_whd.joy[port] & 0x10000000u ? 0x10000000u : 0x30000000u)   /* RJP_TYPE_GAMECTRL (a CD32 pad), JOYSTK */
                                  | (g_whd.joy[port] & 0x00FF000Fu);
    return 0;
}

static int r_GetCustom(cpu_t *c)
{
    uint32_t n = c->d[0], a = c->a[0];
    const char *s = g_whd.custom_str ? g_whd.custom_str : "";
    size_t len = strlen(s);
    whd_chk(c, a, n, "A0", "D0", 1);
    if (n) {
        size_t k = len < n - 1 ? len : n - 1;
        for (size_t i = 0; i < k; i++) wr8(a + (uint32_t)i, (uint8_t)s[i]);
        wr8(a + (uint32_t)k, 0);
        whd_wrote(a, (uint32_t)k + 1);
    }
    c->d[0] = n && len < n ? 0xFFFFFFFFu : 0;
    return 0;
}

/* resload_VSNPrintF's formatting (autodoc): %[flags][width][.limit][length]type,
 * flags 0 - ', length l or ll, types b B c d s u x. Into a host buffer. */
static size_t vsn(char *out, size_t cap, uint32_t fmt, uint32_t *args)
{
    size_t n = 0;
#define PUT(ch) do { if (n + 1 < cap) out[n] = (char)(ch); n++; } while (0)
    for (uint32_t f = fmt; ; f++) {
        int ch = (int)rd8(f);
        if (!ch) break;
        if (ch != '%') { PUT(ch); continue; }
        f++;
        int zero = 0, left = 0, sep = 0, width = 0, limit = -1, lng = 0;
        for (;; f++) {
            ch = (int)rd8(f);
            if (ch == '0') zero = 1; else if (ch == '-') left = 1; else if (ch == '\'') sep = 1; else break;
        }
        while ((ch = (int)rd8(f)) >= '0' && ch <= '9') { width = width * 10 + ch - '0'; f++; }
        if (rd8(f) == '.') { f++; limit = 0; while ((ch = (int)rd8(f)) >= '0' && ch <= '9') { limit = limit * 10 + ch - '0'; f++; } }
        while (rd8(f) == 'l') { lng++; f++; }
        ch = (int)rd8(f);
        if (!ch) break;
        char tmp[64], *s = tmp;
        uint64_t v = 0;
        if (ch == 'd' || ch == 'u' || ch == 'x' || ch == 'X' || ch == 'c') {
            if (lng >= 2) { v = (uint64_t)rd32(*args) << 32 | rd32(*args + 4); *args += 8; }
            else if (lng == 1) { v = rd32(*args); *args += 4; if (ch == 'd') v = (uint64_t)(int64_t)(int32_t)v; }
            else { v = rd16(*args); *args += 2; if (ch == 'd') v = (uint64_t)(int64_t)(int16_t)v; }
        }
        switch (ch) {
        case 'd': case 'u': {
            char d[32];
            int neg = ch == 'd' && (int64_t)v < 0, k = 0, cnt = 0;
            uint64_t u = neg ? (uint64_t)-(int64_t)v : v;
            do { if (sep && cnt && cnt % 3 == 0) d[k++] = ','; d[k++] = (char)('0' + u % 10); u /= 10; cnt++; } while (u);
            if (neg) d[k++] = '-';
            for (int i = 0; i < k; i++) tmp[i] = d[k - 1 - i];
            tmp[k] = 0;
            break;
        }
        case 'x': case 'X': snprintf(tmp, sizeof tmp, ch == 'x' ? "%llx" : "%llX", (unsigned long long)v); break;
        case 'c': tmp[0] = (char)v; tmp[1] = 0; break;
        case 'B': { uint32_t b = rd32(*args); *args += 4; snprintf(tmp, sizeof tmp, "%x", b * 4); break; }
        case 's': case 'b': {
            uint32_t p = rd32(*args);
            *args += 4;
            s = NULL;
            if (ch == 'b' && p) {                 /* BPTR to a count and the bytes */
                uint32_t a = p * 4, len = mem_valid(a, 1) ? rd8(a) : 0;
                for (uint32_t i = 0; i < len; i++) {
                    if (limit >= 0 && (int)i >= limit) break;
                    PUT(rd8(a + 1 + i));
                }
                continue;
            }
            int len = 0;
            while (p && mem_valid(p + (uint32_t)len, 1) && rd8(p + (uint32_t)len) && (limit < 0 || len < limit)) len++;
            int pad = width > len ? width - len : 0;
            if (!left) while (pad-- > 0) PUT(' ');
            for (int i = 0; i < len; i++) PUT(rd8(p + (uint32_t)i));
            if (left) while (pad-- > 0) PUT(' ');
            continue;
        }
        case '%': PUT('%'); continue;
        default: PUT('%'); PUT(ch); continue;
        }
        int len = (int)strlen(s), pad = width > len ? width - len : 0;
        if (left) { for (int i = 0; i < len; i++) PUT(s[i]); while (pad-- > 0) PUT(' '); }
        else if (zero && pad) {
            int i = 0;
            if (s[0] == '-') { PUT('-'); i = 1; }
            while (pad-- > 0) PUT('0');
            for (; i < len; i++) PUT(s[i]);
        } else { while (pad-- > 0) PUT(' '); for (int i = 0; i < len; i++) PUT(s[i]); }
    }
    if (cap) out[n < cap ? n : cap - 1] = 0;
#undef PUT
    return n;
}

static int r_VSNPrintF(cpu_t *c)
{
    uint32_t cap = c->d[0], buf = c->a[0], args = c->a[2];
    char *tmp = malloc((size_t)(cap ? cap : 1));
    if (!tmp) fatal("out of memory");
    size_t n = vsn(tmp, cap, c->a[1], &args);
    if (cap) {
        size_t k = n < cap ? n : cap - 1;
        whd_chk(c, buf, (uint32_t)k + 1, "A0", "D0", 1);
        for (size_t i = 0; i <= k; i++) wr8(buf + (uint32_t)i, (uint8_t)tmp[i]);
        whd_wrote(buf, (uint32_t)k + 1);
        c->a[0] = buf + (uint32_t)k;
    }
    free(tmp);
    c->d[0] = (uint32_t)n;
    return 0;
}

static int r_Log(cpu_t *c)
{
    uint32_t args = c->a[7] + 4;                  /* after the return address of the JSR */
    char line[1024];
    vsn(line, sizeof line, c->a[0], &args);
    if (g_whd.trace) fprintf(stderr, "[whd]   Log: %s\n", line);
    if (g_whd.filelog) {                          /* option FileLog: .whdl_log next to the Slave */
        char path[4200];
        snprintf(path, sizeof path, "%s/.whdl_log", g_whd.slavedir);
        FILE *f = fopen(path, "a");
        if (f) { fprintf(f, "%s\n", line); fclose(f); }
    }
    return 0;
}

static int r_Install(cpu_t *c)
{
    fprintf(stderr, g_whd.it ? "WHDLoad: resload_Install è privata di WHDLoad\n" : "WHDLoad: resload_Install is private to WHDLoad\n");
    whd_finish(20);
}

/* resload_LoadKick: ExpMem moves to where kickemu has it (whd_kick.c), its
 * contents with it; the old place is no longer accessible */
void whd_move_expmem(uint32_t base)
{
    whd_t *w = &g_whd;
    uint32_t n = (w->expsize + 0xFFF) & ~0xFFFu;
    mem_map(base, n);
    memcpy(H(base), H(w->exp), w->expsize);
    whd_mem_off(w->exp, w->exp + n);
    w->exp = base;
    wr32_raw(w->slave + 32, base);                 /* ws_ExpMem */
}

static int r_ProtectRead(cpu_t *c) { return whd_Protect(c, 1); }
static int r_ProtectWrite(cpu_t *c) { return whd_Protect(c, 2); }
static int r_ProtectReadWrite(cpu_t *c) { return whd_Protect(c, 3); }
static int r_ProtectSMC(cpu_t *c) { return whd_Protect(c, 4); }

typedef int (*rfn)(cpu_t *);
static const rfn fns[T_COUNT] = {
    r_Install, r_Abort, whd_LoadFile, whd_SaveFile, r_SetCACR, whd_ListFiles, whd_Decrunch, whd_LoadFileDecrunch,
    r_FlushCache, whd_GetFileSize, whd_DiskLoad, whd_DiskLoadDev, r_CRC16, r_Control, whd_SaveFileOffset,
    r_ProtectRead, r_ProtectReadWrite, r_ProtectWrite, whd_ProtectRemove, whd_LoadFileOffset, whd_Relocate,
    r_Delay, whd_DeleteFile, r_ProtectSMC, r_SetCPU, whd_Patch, whd_LoadKick, r_Delta, whd_GetFileSizeDec,
    whd_PatchSeg, whd_Examine, whd_ExNext, r_GetCustom, r_VSNPrintF, r_Log, r_ReadJoyPort,
};
/* functions that keep every register (autodoc NOTEs) */
static const uint8_t keep_all[T_COUNT] = { [8] = 1, [21] = 1, [34] = 1 };

static int dispatch(cpu_t *c, uint32_t id)
{
    uint32_t pc = c->cur ? c->cur->pc : 0;
    if (id < T_FIRST || id >= T_FIRST + T_COUNT || pc != g_whd.tower + (id - T_FIRST) * 4)
        return cpu_exception(c, 10, pc, pc);        /* a line-A of the program's own: the exception */
    int i = (int)(id - T_FIRST);
    int again = i == 21 && g_whd.delay_end;           /* resload_Delay going on */
    if (g_whd.delay_end && i != 21 && i != 35) {      /* from an interrupt during Delay: only ReadJoyPort may */
        fprintf(stderr, g_whd.it ? "WHDLoad: TDREASON_RESLOADTWICE: resload_%s chiamata mentre resload_Delay è in corso\n"
                                 : "WHDLoad: TDREASON_RESLOADTWICE: resload_%s called while resload_Delay is running\n", fnames[i]);
        whd_finish(100 + 31);
    }
    uint32_t save[4] = { c->d[0], c->d[1], c->a[0], c->a[1] };
    g_whd.fn = fnames[i];
    if (g_whd.trace && !again)
        fprintf(stderr, "[whd] resload_%s(d0=$%X d1=$%X d2=$%X a0=$%X a1=$%X a2=$%X) from $%08X\n", fnames[i],
                c->d[0], c->d[1], c->d[2], c->a[0], c->a[1], c->a[2], rd32(c->a[7]));
    if (g_whd.trace && !again && (i == 2 || i == 3 || i == 5 || i == 7 || i == 9 || i == 14 || i == 19 || i == 22
                                  || i == 26 || i == 28 || i == 30)) {   /* the ones with a name in A0 */
        char *nm = whd_gstr(c->a[0]);
        fprintf(stderr, "[whd]   name \"%s\"\n", nm ? nm : "?");
        free(nm);
    }
    int in = g_in_insn;
    g_in_insn = 0;                                    /* resload_Protect*: what resload does is WHDLoad's */
    whd_prot_hold(1);
    int r = fns[i](c);
    whd_prot_hold(0);
    g_in_insn = in;
    if (keep_all[i]) { c->d[0] = save[0]; c->d[1] = save[1]; c->a[0] = save[2]; c->a[1] = save[3]; }
    else { c->n = (int32_t)c->d[0] < 0; c->z = c->d[0] == 0; c->v = c->c = 0; }   /* condition codes from D0.L */
    if (g_whd.trace && !(i == 21 && g_whd.delay_end)) fprintf(stderr, "[whd]   = d0=$%X d1=$%X\n", c->d[0], c->d[1]);
    g_whd.fn = NULL;
    return r;
}

/* ---- starting the Slave ---- */

static int parse_num(const char *s, int32_t *v)
{
    char *e;
    long long x;
    if (*s == '$') x = strtoll(s + 1, &e, 16);
    else if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) x = strtoll(s + 2, &e, 16);
    else x = strtoll(s, &e, 10);
    if (e == s || *e) return -1;
    *v = (int32_t)x;
    return 0;
}

static void usage_whd(void)
{
    fprintf(stderr,
        "usage: ami68x --whdload <file.slave>|<icon.info> [Data=<dir>] [Custom1=<n>..Custom5=<n>] [Custom=<text>]\n"
        "                       [ButtonWait] [PreLoad] [NoFileCache] [NoWriteCache] [FileLog]\n"
        "                       [SavePath=<dir>] [SaveDir=<name>]\n"
        "                       [NoVBRMove] [FullChip] [QuitKey=<rawkey>] [JoyKeys] [NoJoyKeys] [AGA] [ECS] [NTSC] [PAL] [FullScreen] [Blend]\n"
        "                       [Turbo[=<1..8>|Auto]] [NoTurbo] [SteadyColors] [NoSteadyColors]\n"
        "                       [Filter=HD|Ultra|Super|CRT|Sharp|Smooth|Soft] [Fit=Stretch|Zoom|Frame] [Resume=Ask|Yes|No]\n"
        "Kickstart images (kickemu): the directories of AMI68X_KICKSTARTS, then ~/.ami68x/Kickstarts\n"
        "exit code: 0 = TDREASON_OK, 100 + n = TDREASON n, 20 = stopped by ami68x\n");
    exit(20);
}

/* The game's choices, in a file next to the Slave with its name and
 * .ami68x (OscarAGA.Slave -> OscarAGA.ami68x), lines of keyword=value:
 * Turbo= (Auto, 1..8), SteadyColors= (0, 1) and Filter=, what the CPU, the
 * colours and the filter buttons chose last time; a line only for what was
 * chosen in this game, so the rest goes on following the defaults. The
 * options Turbo and NoTurbo, SteadyColors and NoSteadyColors, Filter= count
 * over it. A game copied from a disk image takes it back onto the image at
 * the end, as its .state. */
static const char *const filter_names[7] = { "Soft", "Sharp", "CRT", "Smooth", "Super", "HD", "Ultra" };

static int name_index(const char *v, const char *const *names, int n)
{
    for (int i = 0; i < n; i++) if (!strcasecmp(v, names[i])) return i;
    return -1;
}

static void game_prefs_path(char *out, size_t n)
{
    char base[256];
    snprintf(base, sizeof base, "%s", g_whd.slavefile);
    char *dot = strrchr(base, '.');
    if (dot && dot != base) *dot = 0;
    snprintf(out, n, "%.3800s/%.200s.ami68x", g_whd.slavedir, base);
}

/* Games known to want another CPU than an A500's, tried by hand: the
 * speed they start with when no option and no .ami68x file of the game say
 * otherwise. A game is known by its Slave's file name (no extension) or its
 * ws_Name, in any case, spaces and underscores left out. Many games run
 * faster with a faster CPU (Oscar AGA: its introduction at twice the pace
 * with Turbo=2), so there is no rule by the chips: each one goes here
 * after a try. */
static const struct { const char *name; int turbo; } known_games[] = {
    { "zoolaga", 4 },                       /* Zool AGA: at an A500's speed it drops frames */
    { "civilization(aga)", 8 },             /* Civilization AGA (ws_Name): at an A500's speed a new world takes about 4 minutes */
};

/* s squeezed: lower case, no spaces, underscores or dashes */
static void squeeze(char *out, size_t n, const char *s)
{
    size_t k = 0;
    for (; s && *s && k + 1 < n; s++)
        if (*s != ' ' && *s != '_' && *s != '-') out[k++] = (char)tolower((unsigned char)*s);
    out[k] = 0;
}

static void known_game_turbo(void)
{
    whd_t *w = &g_whd;
    if (w->turbo_opt) return;
    char file[256], name[256];
    snprintf(file, sizeof file, "%.255s", w->slavefile);
    char *dot = strrchr(file, '.');
    if (dot && dot != file) *dot = 0;
    squeeze(file, sizeof file, file);
    squeeze(name, sizeof name, w->s.name);
    for (size_t i = 0; i < sizeof known_games / sizeof known_games[0]; i++)
        if (!strcmp(file, known_games[i].name) || !strcmp(name, known_games[i].name)) {
            w->turbo = known_games[i].turbo;
            if (w->turbo > 1) w->turbo_fast = w->turbo;
            if (w->trace) fprintf(stderr, "[whd] a known game: Turbo=%d\n", w->turbo);
            return;
        }
}

static void game_prefs_load(void)
{
    whd_t *w = &g_whd;
    char path[4096], line[256];
    game_prefs_path(path, sizeof path);
    FILE *f = fopen(path, "r");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (!strncasecmp(line, "Filter=", 7)) {
            int k = name_index(line + 7, filter_names, 7);
            if (k >= 0) { w->filter_own = k + 1; if (!w->filter_opt) w->filter = k; }
            continue;
        }
        if (!strncasecmp(line, "SteadyColors=", 13)) {
            w->steady_own = 1;
            if (!w->steady_opt) w->steady = line[13] == '1';
            continue;
        }
        if (strncasecmp(line, "Turbo=", 6)) continue;
        w->turbo_own = 1;
        if (w->turbo_opt) continue;
        const char *v = line + 6;
        if (!strcasecmp(v, "Auto")) w->turbo = 0;
        else if (*v >= '1' && *v <= '8' && !v[1]) w->turbo = *v - '0';
        if (w->turbo > 1) w->turbo_fast = w->turbo;
    }
    fclose(f);
    if (w->trace) fprintf(stderr, "[whd] %s: Turbo=%d SteadyColors=%d\n", path, w->turbo, w->steady);
}

void whd_game_prefs_save(void)
{
    char path[4096];
    game_prefs_path(path, sizeof path);
    FILE *f = fopen(path, "w");
    if (!f) { fprintf(stderr, "ami68x: cannot write %s\n", path); return; }
    if (g_whd.turbo_own && g_whd.turbo == 0) fprintf(f, "Turbo=Auto\n");
    else if (g_whd.turbo_own) fprintf(f, "Turbo=%d\n", g_whd.turbo);
    if (g_whd.steady_own) fprintf(f, "SteadyColors=%d\n", g_whd.steady);
    if (g_whd.filter_own) fprintf(f, "Filter=%s\n", filter_names[(g_whd.filter_own - 1) % 7]);
    fclose(f);
}

/* The picture's filter and format, the same for every game: in
 * ~/.ami68x/whdload.prefs (Windows: %USERPROFILE%\.ami68x), lines of
 * Filter= and Fit=, and FullScreen=Yes for the full screen at once: the
 * settings window writes it (the toolbar's buttons change only the game
 * being played: the filter is remembered in its .ami68x file, above). Resume=Ask, Yes or No too: what to do with a state saved
 * when a game starts (whd_state.c); the box of that question writes it. The
 * options Filter=, Fit= and Resume= count over it */
static const char *const fit_names[3] = { "Frame", "Zoom", "Stretch" };
static const char *const resume_names[3] = { "Ask", "Yes", "No" };

static int video_prefs_path(char *out, size_t n, int make)
{
    const char *home = getenv("HOME");
    if (!home || !*home) home = getenv("USERPROFILE");
    if (!home || !*home) return 0;
    if (make) {
        snprintf(out, n, "%.3900s/.ami68x", home);
        mkdir(out, 0755);
    }
    snprintf(out, n, "%.3900s/.ami68x/whdload.prefs", home);
    return 1;
}

/* the file's values, the defaults where it says nothing: for the games and
 * for the settings window (launcher.c), which writes them too */
void whd_video_prefs_read(int *filter, int *fit, int *fs, int *resume)
{
    char path[4096], line[256];
    *filter = 5;                                  /* HD */
    *fit = 2;                                     /* stretch */
    *fs = 0;
    *resume = WHD_RESUME_ASK;
    FILE *f = video_prefs_path(path, sizeof path, 0) ? fopen(path, "r") : NULL;
    while (f && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        int k;
        if (!strncasecmp(line, "Filter=", 7) && (k = name_index(line + 7, filter_names, 7)) >= 0) *filter = k;
        if (!strncasecmp(line, "Fit=", 4) && (k = name_index(line + 4, fit_names, 3)) >= 0) *fit = k;
        if (!strncasecmp(line, "FullScreen=", 11)) *fs = !strcasecmp(line + 11, "Yes") || atoi(line + 11) == 1;
        if (!strncasecmp(line, "Resume=", 7) && (k = name_index(line + 7, resume_names, 3)) >= 0) *resume = k;
    }
    if (f) fclose(f);
}

int whd_video_prefs_write(int filter, int fit, int fs, int resume)
{
    char path[4096];
    if (!video_prefs_path(path, sizeof path, 1)) return -1;
    FILE *f = fopen(path, "w");
    if (!f) { fprintf(stderr, "ami68x: cannot write %s\n", path); return -1; }
    fprintf(f, "Filter=%s\nFit=%s\n", filter_names[filter % 7], fit_names[fit % 3]);
    if (fs) fprintf(f, "FullScreen=Yes\n");
    if (resume != WHD_RESUME_ASK) fprintf(f, "Resume=%s\n", resume_names[resume % 3]);
    return fclose(f) ? -1 : 0;
}

/* the filter button: this game's filter from now on; the same as every
 * game's (whdload.prefs) is no choice of its own, and follows it again */
void whd_game_filter(int filter)
{
    int all, fit, fs, resume;
    whd_video_prefs_read(&all, &fit, &fs, &resume);
    g_whd.filter = filter;
    g_whd.filter_own = filter == all ? 0 : filter + 1;
    whd_game_prefs_save();
}

void whd_resume_pref_write(int resume)
{
    int filter, fit, fs, was;
    whd_video_prefs_read(&filter, &fit, &fs, &was);
    if (resume != was) whd_video_prefs_write(filter, fit, fs, resume);
}

static int fs_pref;                               /* the file's FullScreen= */

static void video_prefs_load(void)
{
    whd_t *w = &g_whd;
    int filter, fit, resume;
    whd_video_prefs_read(&filter, &fit, &fs_pref, &resume);
    if (!w->resume_opt) w->resume = resume;
    if (!w->filter_opt && !w->filter_own) w->filter = filter;
    if (!w->fit_opt) w->fit = fit;
    if (fs_pref) w->fullscreen = 1;               /* FullScreen=Yes: as the option FullScreen */
    if (w->trace) fprintf(stderr, "[whd] the picture: Filter=%s Fit=%s%s\n", filter_names[w->filter % 7],
                          fit_names[w->fit % 3], w->fullscreen ? " FullScreen" : "");
}


static void join(char *out, size_t n, const char *dir, const char *rel)
{
    int k = rel[0] == '/' ? snprintf(out, n, "%s", rel) : snprintf(out, n, "%.3000s/%.1000s", dir, rel);
    if (k < 0 || (size_t)k >= n) out[0] = 0;
}

/* The tool types of an icon (.info) on the host: n strings in *out, or -1
 * when it is not an icon. The layout is in os_icon.c: the DiskObject (78
 * bytes), the drawer data, one or two images, the default tool, the tool
 * types. */
static uint32_t ibe32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

static int info_tooltypes(const char *path, char ***out)
{
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    uint8_t *b = malloc(1u << 20);
    size_t len = b ? fread(b, 1, 1u << 20, f) : 0, p = 78;
    fclose(f);
    int n = -1;
    *out = NULL;
    if (len < 78 || b[0] != 0xE3 || b[1] != 0x10) goto done;
    if (ibe32(b + 66)) p += 56;                                /* do_DrawerData */
    for (int k = 0; k < 2; k++) {                              /* gg_GadgetRender, gg_SelectRender */
        if (!ibe32(b + (k ? 26 : 22))) continue;
        if (p + 20 > len) goto done;
        int w = (int16_t)(b[p + 4] << 8 | b[p + 5]), h = (int16_t)(b[p + 6] << 8 | b[p + 7]), d = (int16_t)(b[p + 8] << 8 | b[p + 9]);
        int data = ibe32(b + p + 10) != 0;
        p += 20;
        if (data && w > 0 && h > 0 && d > 0) p += (size_t)((w + 15) / 16 * 2 * h * d);
    }
    if (ibe32(b + 50)) {                                       /* do_DefaultTool */
        if (p + 4 > len) goto done;
        p += 4 + ibe32(b + p);
    }
    n = 0;
    if (!ibe32(b + 54)) goto done;                             /* do_ToolTypes */
    if (p + 4 > len) { n = -1; goto done; }
    uint32_t cnt = ibe32(b + p) / 4;
    p += 4;
    if (!cnt || cnt > 4096) { n = -1; goto done; }
    *out = calloc(cnt, sizeof **out);
    for (uint32_t k = 0; k + 1 < cnt && *out; k++) {
        if (p + 4 > len) break;
        uint32_t l = ibe32(b + p);
        p += 4;
        if (p + l > len) break;
        char *t = malloc(l + 1);
        memcpy(t, b + p, l);
        t[l] = 0;
        p += l;
        (*out)[n++] = t;
    }
done:
    free(b);
    return n;
}

static int ends_with_info(const char *a)
{
    size_t l = strlen(a);
    return !strchr(a, '=') && l > 5 && !strcasecmp(a + l - 5, ".info");
}

int whd_run(int argc, char **argv)
{
    whd_t *w = &g_whd;
    const char *path = NULL, *data = NULL, *savepath = NULL, *savedir = NULL;
    int chips = -1;                                   /* AGA or ECS option; -1: from the Slave */
    int from_icon = 0;                                /* the first arguments are the icon's tool types */
    w->it = host_italian();
    whd_kick_init();
    /* an icon, as WHDLoad started from the Workbench: the current directory
       is the icon's, its tool types are the options (Slave=, Data=,
       PreLoad, ...), the other arguments come after them and win */
    for (int i = 0; i < argc; i++) {
        if (!ends_with_info(argv[i])) continue;
        char **tt;
        int n = info_tooltypes(argv[i], &tt);
        if (n < 0) {
            fprintf(stderr, w->it ? "ami68x: %s: non è un'icona\n" : "ami68x: %s: not an icon\n", argv[i]);
            return 20;
        }
        char dir[PATH_MAX];
        snprintf(dir, sizeof dir, "%s", argv[i]);
        char *sl = strrchr(dir, '/');
#ifdef _WIN32
        char *bs = strrchr(dir, '\\');
        if (bs && (!sl || bs > sl)) sl = bs;
#endif
        if (sl) { *sl = 0; if (*dir && chdir(dir)) { fprintf(stderr, "ami68x: %s: %s\n", dir, strerror(errno)); return 20; } }
        char **nv = calloc((size_t)(n + argc), sizeof *nv);
        int nc = 0;
        for (int k = 0; k < n; k++)
            if (tt[k][0] && tt[k][0] != '(' && tt[k][0] != ';') nv[nc++] = tt[k];   /* "(PreLoad)": turned off */
        from_icon = nc;
        for (int k = 0; k < argc; k++) if (k != i) nv[nc++] = argv[k];
        argc = nc;
        argv = nv;
        break;
    }
    w->quitkey = -1;
    w->turbo = 1;                           /* an A500's 68000, unless Turbo, the game's .ami68x file or known_games say otherwise */
    w->filter = 5;                          /* HD, and the game's picture over the whole window or screen, */
    w->fit = 2;                             /* unless Filter=, Fit= or whdload.prefs say otherwise */
#ifdef _WIN32
    w->joykeys = 1;                         /* Windows: the keyboard is a joystick too, NoJoyKeys takes it away */
#endif
    const char *tr = getenv("AMI68X_WHDTRACE");
    w->trace = tr && *tr == '1';
    for (int i = 0; i < argc; i++) {
        const char *a = argv[i], *eq = strchr(a, '=');
        size_t kl = eq ? (size_t)(eq - a) : strlen(a);
        const char *v = eq ? eq + 1 : NULL;
#define KEY(k) (kl == strlen(k) && !strncasecmp(a, k, kl))
        int tt = i < from_icon;               /* a tool type: only keywords (Slave=, not a name alone) */
        if (!tt && !eq && !path && !KEY("ButtonWait") && !KEY("PreLoad") && !KEY("NoFileCache") && !KEY("NoWriteCache")
            && !KEY("FileLog") && !KEY("NoReq") && !KEY("NoNetwork") && !KEY("NoVBRMove") && !KEY("FullChip")
            && !KEY("JoyKeys") && !KEY("NoJoyKeys") && !KEY("AGA") && !KEY("ECS") && !KEY("FullScreen") && !KEY("Blend") && !KEY("NTSC") && !KEY("PAL") && !KEY("Turbo") && !KEY("NoTurbo")
            && !KEY("SteadyColors") && !KEY("NoSteadyColors")) path = a;
        else if (v && KEY("Slave")) path = v;
        else if (v && KEY("Data")) data = v;
        else if (v && KEY("Custom")) w->custom_str = strdup(v);
        else if (v && kl == 7 && !strncasecmp(a, "Custom", 6) && a[6] >= '1' && a[6] <= '5') {
            if (parse_num(v, &w->custom[a[6] - '1'])) usage_whd();
        }
        else if (KEY("ButtonWait")) w->buttonwait = 1;
        else if (KEY("PreLoad")) w->preload = 1;
        else if (KEY("NoFileCache")) w->nofilecache = 1;
        else if (KEY("NoWriteCache")) w->nowritecache = 1;
        else if (KEY("FileLog")) w->filelog = 1;
        else if (KEY("NoVBRMove")) w->novbrmove = 1;
        else if (KEY("FullChip")) w->fullchip = 1;
        else if (KEY("JoyKeys")) w->joykeys = 1;
        else if (KEY("NoJoyKeys")) w->joykeys = 0;
        else if (KEY("AGA")) chips = 1;
        else if (KEY("ECS")) chips = 0;
        else if (KEY("FullScreen")) w->fullscreen = 1;
        else if (KEY("Blend")) w->blend = 1;
        else if (KEY("Turbo")) {              /* Turbo: 4 times always; Turbo=2..8; Turbo=1 an A500; Turbo=Auto */
            int32_t k = 4;
            if (v && !strcasecmp(v, "Auto")) k = 0;
            else if (v && (parse_num(v, &k) || k < 1 || k > 8)) usage_whd();
            w->turbo = k;
            w->turbo_opt = 1;
            if (k > 1) w->turbo_fast = k;
        }
        else if (KEY("NoTurbo")) { w->turbo = 1; w->turbo_opt = 1; }
        else if (KEY("SteadyColors")) { w->steady = 1; w->steady_opt = 1; }
        else if (KEY("NoSteadyColors")) { w->steady = 0; w->steady_opt = 1; }
        else if (v && KEY("Filter")) {
            int k = name_index(v, filter_names, 7);
            if (k < 0) usage_whd();
            w->filter = k; w->filter_opt = 1;
        }
        else if (v && KEY("Fit")) {
            int k = name_index(v, fit_names, 3);
            if (k < 0) usage_whd();
            w->fit = k; w->fit_opt = 1;
        }
        else if (v && KEY("Resume")) {
            int k = name_index(v, resume_names, 3);
            if (k < 0) usage_whd();
            w->resume = k; w->resume_opt = 1;
        }
        else if (KEY("NTSC")) w->ntsc = 1;
        else if (KEY("PAL")) w->ntsc = 0;
        else if (v && KEY("QuitKey")) { int32_t k; if (parse_num(v, &k) || k < 0 || k > 0x7F) usage_whd(); w->quitkey = k; }
        else if (v && KEY("SavePath")) savepath = v;
        else if (v && KEY("SaveDir")) savedir = v;
        else if (KEY("NoReq") || KEY("NoNetwork") || KEY("SplashDelay")) ;   /* nothing to show or to reach here */
        else if (tt) {                        /* WHDLoad looks for its own tool types only: others, as the
                                                 image of a NewIcons icon (IM1=, IM2=), are not for it */
            if (w->trace) fprintf(stderr, "[whd] tool type %.60s not for WHDLoad\n", a);
        }
        else fprintf(stderr, w->it ? "ami68x: WHDLoad: opzione %s ignorata\n" : "ami68x: WHDLoad: option %s ignored\n", a);
#undef KEY
    }
    if (!path) usage_whd();

    /* the Slave */
    char full[PATH_MAX];
    char ci[PATH_MAX];
    if (!realpath(path, full) && whd_find_ci(path, ci, sizeof ci)) path = ci;   /* "Slave=Game.slave" for Game.Slave */
    if (!realpath(path, full)) { fprintf(stderr, w->it ? "ami68x: %s: non trovato\n" : "ami68x: %s: not found\n", path); return 20; }
    FILE *f = fopen(full, "rb");
    if (!f) { fprintf(stderr, w->it ? "ami68x: non riesco ad aprire %s\n" : "ami68x: cannot open %s\n", path); return 20; }
    uint8_t *buf = malloc(1u << 20);
    size_t len = buf ? fread(buf, 1, 1u << 20, f) : 0;
    fclose(f);
    char err[256];
    if (!buf || whd_slave_parse(buf, len, &w->s, err, sizeof err)) {
        fprintf(stderr, w->it ? "%s: Slave non valido: %s\n" : "%s: not a valid Slave: %s\n", path, buf ? err : "out of memory");
        return 10;
    }
    free(buf);
    whd_slave_t *s = &w->s;
    if (s->newer) {
        fprintf(stderr, w->it ? "%s: lo Slave chiede WHDLoad %u, ami68x conosce fino alla %u\n"
                              : "%s: the Slave asks for WHDLoad %u, ami68x knows up to %u\n", path, s->version, WHD_MAX_VERSION);
        return 10;
    }
    /* the chips: AGA when the Slave asks for them; Slaves older than
     * WHDLF_ReqAGA (ws_Version 13) only say it in their name ("OscarAGA",
     * "Game AGA"), so an "AGA" in capitals in the file's name or in ws_Name
     * counts too: WHDLoad itself runs them on an A1200. The AGA and ECS
     * options decide over both */
    if (chips >= 0) w->aga = chips;
    else {
        const char *b = strrchr(full, '/');
#ifdef _WIN32
        const char *b2 = strrchr(full, '\\');
        if (b2 > b) b = b2;
#endif
        b = b ? b + 1 : full;
        w->aga = (s->flags & WHDLF_ReqAGA) || strstr(b, "AGA") || (s->name && strstr(s->name, "AGA"));
        if (w->aga && !(s->flags & WHDLF_ReqAGA) && w->trace) fprintf(stderr, "[whd] AGA from the Slave's name\n");
    }
    if (s->nkick) {
        uint32_t kexp = s->has_expmem ? (uint32_t)(s->expmem < 0 ? -s->expmem : s->expmem) : 0;
        if (!whd_kick_base(s->kicksize)) {         /* WHDLoad's images are 1.2, 1.3 and 3.1: 256 or 512 KB */
            fprintf(stderr, w->it ? "ami68x: WHDLoad: lo Slave chiede un Kickstart di %u KB; WHDLoad usa solo immagini da 256 o 512 KB "
                                    "(gli Slave CD32 usano il 3.1 dell'A1200, kick40068.A1200)\n"
                                  : "ami68x: WHDLoad: the Slave asks for a Kickstart of %u KB; WHDLoad only uses 256 or 512 KB images "
                                    "(the CD32 Slaves use the A1200's 3.1, kick40068.A1200)\n", (unsigned)(s->kicksize >> 10));
            whd_finish(20);
        }
        if (kexp < s->kicksize)
            whd_fail(TDREASON_ILLEGALARGS, w->it ? "la ExpMem ($%X) è più piccola del Kickstart ($%X)"
                                                 : "ExpMem ($%X) is smaller than the Kickstart ($%X)", kexp, s->kicksize);
    }
    snprintf(w->slavefile, sizeof w->slavefile, "%s", strrchr(full, '/') + 1);
    snprintf(w->slavedir, sizeof w->slavedir, "%s", full);
    *strrchr(w->slavedir, '/') = 0;
    if (!*w->slavedir) snprintf(w->slavedir, sizeof w->slavedir, "/");
    known_game_turbo();
    game_prefs_load();
    video_prefs_load();
    if (data) join(w->data, sizeof w->data, w->slavedir, data);
    else if (s->currentdir) join(w->data, sizeof w->data, w->slavedir, s->currentdir);
    else memcpy(w->data, w->slavedir, sizeof w->data);
    if (whd_vfs_is_archive(w->data)) {             /* Data=game.lha / game.zip: WHDLoad's VFS */
        char arc[4096];
        memcpy(arc, w->data, sizeof arc);
        if (whd_vfs_open(arc, w->data, sizeof w->data)) return 20;
        w->data_ro = 1;
    }
    if (savepath) {
        char sp[4096];
        if (!strcasecmp(savepath, "T:") || !strncasecmp(savepath, "T:", 2)) {   /* the Amiga's T: is a host temp dir */
            const char *td = getenv("TMPDIR");
            snprintf(sp, sizeof sp, "%s/ami68x-whd-T-%u%s%s", td && *td ? td : "/tmp", (unsigned)getuid(),
                     savepath[2] ? "/" : "", savepath + 2);
            mkdir(sp, 0700);
        } else join(sp, sizeof sp, w->slavedir, savepath);
        char base[256];
        const char *sl = strrchr(full, '/') + 1;
        snprintf(base, sizeof base, "%s", sl);
        char *dot = strrchr(base, '.');
        if (dot && dot != base) *dot = 0;
        snprintf(w->save, sizeof w->save, "%.3000s/%.255s", sp, savedir ? savedir : base);
    }

    /* memory: BaseMem in chip RAM; tower, private data, Slave and ExpMem in fast RAM */
    w->basemem = s->basemem;
    uint32_t expsize = s->has_expmem ? (uint32_t)(s->expmem < 0 ? -s->expmem : s->expmem) : 0;
    uint32_t slave_pages = (s->alloc_len + 0xFFF) & ~0xFFFu;
    uint64_t need = 0x2000 + slave_pages + 0x10000 + expsize + 0x10000;
    uint32_t fast_mb = (uint32_t)((need >> 20) + 2);
    if (fast_mb < 16) fast_mb = 16;
    mem_init(fast_mb);
    translate_init();
    jit_init();
    g_use_jit = 0;
    g_cpu_timing = 1;                               /* the clock counts 68000 cycles */

    uint32_t m = s->flags & WHDLF_ClearMem ? 0 : 0xCCCCCCCCu;
    for (uint32_t a = 0; a < w->basemem; a += 4) wr32_raw(a, m);
    wr32_raw(0, 0);
    wr32_raw(4, 0xF0000001u);
    wr32_raw(0x1000, 0xFFFFFFFEu);
    w->tower = FAST_BASE;
    for (int i = 0; i < T_COUNT; i++) {
        wr16_raw(w->tower + (uint32_t)i * 4, LINEA_BASE | (T_FIRST + (uint32_t)i));
        wr16_raw(w->tower + (uint32_t)i * 4 + 2, 0x4E75);
    }
    w->priv = FAST_BASE + 0x400;
    fill_keys(w->priv + PRIV_KEYS);
    w->slave = FAST_BASE + 0x2000;
    w->slave_end = w->slave + s->alloc_len;
    memcpy(H(w->slave), s->code, s->alloc_len);
    if (expsize) {
        w->exp = w->slave + slave_pages + 0x10000;     /* a gap: nothing runs from the Slave into it */
        if (s->nkick) {                                /* kickemu: below 16 MB, the image also at the ROM's address (whd_kick.c) */
            w->exp = whd_kick_exp(expsize);
            if (!w->exp) w->exp = whd_kick_base(s->kicksize);
            mem_map(w->exp, (expsize + 0xFFF) & ~0xFFFu);
        }
        w->expsize = expsize;
        uint32_t e = s->flags & WHDLF_ClearMem ? 0 : 0xDDDDDDDDu;
        for (uint32_t a = 0; a < expsize; a += 4) wr32_raw(w->exp + a, e);
        wr32_raw(w->slave + 32, w->exp);           /* ws_ExpMem: WHDLoad writes the address there */
    }
    if (s->nkick) whd_kick_setup();
    chip_whd_reset(w->aga, w->ntsc);
    whd_cpu_setup();
    whd_chips_setup();
    whd_display_setup();
    whd_paula_setup();
    whd_input_setup();

    cpu_t *c = &g_cpu;
    cpu_reset(c);
    for (int i = 0; i < 8; i++) { c->d[i] = 0xD0D0D0D0u + 0x01010101u * (uint32_t)i; c->a[i] = 0xA0A0A0A0u + 0x01010101u * (uint32_t)i; }
    g_sv_stacks = 1;
    c->sr_hi = 0x2000;
    c->a[7] = w->basemem;
    c->other_sp = w->basemem - 0x400;
    c->a[0] = w->tower;
    c->pc = w->slave + s->gameloader;
    g_hle_hook = dispatch;
    if (w->trace)
        fprintf(stderr, "[whd] Slave %s: $%08X-$%08X, BaseMem $%X, ExpMem $%08X+$%X, resload $%08X, data %s%s%s\n",
                full, w->slave, w->slave_end, w->basemem, w->exp, w->expsize, w->tower, w->data, *w->save ? ", save " : "", w->save);
    whd_state_resume();
    cpu_run(c);
    fprintf(stderr, "ami68x: WHDLoad: the CPU stopped\n");
    return 20;
}
