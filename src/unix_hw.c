/* The Unix mode's machine: an Amiga 4000 as far as NetBSD/amiga asks for it.
 *
 *   ami68x --netbsd <kernel> [disk image]... [-m <MB>] [-g] [-s] [-a]
 *
 * The kernel (an ELF file, also as the .gz it comes in) is put at the start of the fast RAM
 * with what NetBSD's own loader, loadbsd, hands over in the registers and
 * behind it, and started: no Kickstart and no AmigaOS. The console is the
 * serial port, that is ami68x's own input and output; with -g it is the
 * Amiga's screen, keyboard and mouse, in a window (unix_disp.c), as the X
 * server needs, and the serial port is a second terminal. The disk images
 * are the drives of the A4000's IDE port.
 *
 * Time is counted in instructions, 32 for each tick of the E clock (709379
 * a second), and the machine jumps to the next event while the processor is
 * stopped. It waits for the host's clock when it is ahead; the processor is
 * then made as fast as the host allows (speed(): more instructions a tick).
 * With AMI68X_UNIXFAST it stays at 32, so that a run repeats itself.
 *
 * Ctrl+] leaves. For tests: AMI68X_UNIXFAST=1 (as fast as it can),
 * AMI68X_UNIXSECS=n (stops after n seconds of the machine's time),
 * AMI68X_UNIXKEYS (script_step below), AMI68X_UNIXONCE=1 (a reboot ends
 * it), AMI68X_UNIXTRACE=1 or 2, AMI68X_UNIXSTATS=1. */
#include "unix.h"
#include "util.h"
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#ifndef _WIN32
#include <termios.h>
#endif
#ifndef O_BINARY
#define O_BINARY 0
#endif

uint8_t *u_ram;
uint32_t u_fast_size;

#define ECLOCK 709379u
#define FRAME  14188u               /* E clocks in a PAL frame */

/* the time in E clocks: from tick0, at instruction time0, one every per */
static uint64_t tick0, time0;
static unsigned per = 32;
static inline uint64_t NOW(void) { return tick0 + (u_time - time0) / per; }
uint64_t u_eclock(void) { return NOW(); }

/* ------------------------------------------------------------------ */
/* Interrupts                                                           */

#define I_TBE   0x0001
#define I_PORTS 0x0008
#define I_VERTB 0x0020
#define I_BLIT  0x0040
#define I_RBF   0x0800
#define I_EXTER 0x2000
#define I_INTEN 0x4000

static uint16_t intena, intreq, dmacon, adkcon;
static uint16_t custom[0x100];

typedef struct {
    uint8_t reg[16];
    uint8_t icr, mask;
    uint16_t latch[2], count[2];
    uint64_t zero[2];               /* running: when it underflows next */
    uint32_t tod;
    uint16_t line;                  /* the INTREQ bit its interrupt sets */
} cia_t;
static cia_t cia[2];                /* A, B */

typedef struct {
    int fd;                         /* -1: no drive */
    uint32_t sectors, cyls;
    int ro;
} disk_t;
static struct {
    disk_t d[2];
    uint8_t feat, cnt, sec, cl, ch, dh, status, err, ctl;
    int irq;
    uint8_t buf[512];
    int pos, writing;
    uint32_t lba, left;
    int identify;
} ide;

static void irq_update(void)
{
    for (int i = 0; i < 2; i++) if (cia[i].icr & cia[i].mask) intreq |= cia[i].line;
    if (ide.irq && !(ide.ctl & 2)) intreq |= I_PORTS;
    uint16_t p = intena & I_INTEN ? intreq & intena & 0x3FFF : 0;
    u_ipl = p & 0x2000 ? 6 : p & 0x1800 ? 5 : p & 0x0780 ? 4 : p & 0x0070 ? 3 : p & 0x0008 ? 2 : p & 0x0007 ? 1 : 0;
}

/* ------------------------------------------------------------------ */
/* CIAs                                                                 */

static void cia_timers(cia_t *k, uint64_t now)
{
    for (int i = 0; i < 2; i++) {
        uint8_t *cr = &k->reg[14 + i];
        if (!(*cr & 1) || k->zero[i] > now) continue;
        k->icr |= (uint8_t)(1 << i);
        if (*cr & 8) { *cr &= (uint8_t)~1; k->count[i] = k->latch[i]; }     /* one shot */
        else {
            uint64_t p = (uint64_t)k->latch[i] + 1;
            k->zero[i] += ((now - k->zero[i]) / p + 1) * p;
        }
    }
}

static uint16_t cia_count(const cia_t *k, int i, uint64_t now)
{
    if (!(k->reg[14 + i] & 1)) return k->count[i];
    return (uint16_t)(k->zero[i] - now - 1);
}

static void cia_start(cia_t *k, int i, uint64_t now) { k->zero[i] = now + k->count[i] + 1; }

static void next_event(void);

/* the keyboard: a code goes out once the last one has been acknowledged
 * (CIA-A's serial line turned round for a while) or given up */
static uint64_t key_at;
static void key_poll(uint64_t now)
{
    if (now < key_at) return;
    int c = u_disp_key();
    if (c < 0) return;
    cia[0].reg[12] = (uint8_t)~(c << 1 | c >> 7);
    cia[0].icr |= 8;
    key_at = now + ECLOCK / 7;
}

static uint8_t cia_read(int n, int r)
{
    cia_t *k = &cia[n];
    uint64_t now = NOW();
    cia_timers(k, now);
    switch (r) {
    case 0: {
        /* A: no fire button, no floppy drive (RDY high). B: a terminal is there (DSR, CTS, CD low) */
        uint8_t in = n ? 0x07 : u_disp_buttons() & 1 ? 0xAB : 0xEB;
        return (uint8_t)((k->reg[0] & k->reg[2]) | (in & ~k->reg[2]));
    }
    case 1: return (uint8_t)((k->reg[1] & k->reg[3]) | (uint8_t)~k->reg[3]);
    case 4: return (uint8_t)cia_count(k, 0, now);
    case 5: return (uint8_t)(cia_count(k, 0, now) >> 8);
    case 6: return (uint8_t)cia_count(k, 1, now);
    case 7: return (uint8_t)(cia_count(k, 1, now) >> 8);
    case 8: return (uint8_t)k->tod;
    case 9: return (uint8_t)(k->tod >> 8);
    case 10: return (uint8_t)(k->tod >> 16);
    case 13: {
        uint8_t v = k->icr;
        if (v & k->mask) v |= 0x80;
        k->icr = 0;
        irq_update();
        return v;
    }
    }
    return k->reg[r];
}

static void cia_write(int n, int r, uint8_t v)
{
    cia_t *k = &cia[n];
    uint64_t now = NOW();
    cia_timers(k, now);
    switch (r) {
    case 4: case 6: k->latch[(r - 4) / 2] = (uint16_t)((k->latch[(r - 4) / 2] & 0xFF00) | v); break;
    case 5: case 7: {
        int i = (r - 5) / 2;
        k->latch[i] = (uint16_t)((k->latch[i] & 0xFF) | v << 8);
        if (!(k->reg[14 + i] & 1)) {
            k->count[i] = k->latch[i];
            if (k->reg[14 + i] & 8) { k->reg[14 + i] |= 1; cia_start(k, i, now); }
        }
        break;
    }
    case 8: k->tod = (k->tod & ~0xFFu) | v; break;
    case 9: k->tod = (k->tod & ~0xFF00u) | (uint32_t)v << 8; break;
    case 10: k->tod = (k->tod & 0xFFFF) | (uint32_t)v << 16; break;
    case 13: if (v & 0x80) k->mask |= v & 0x1F; else k->mask &= (uint8_t)~v; break;
    case 14: case 15: {
        int i = r - 14, was = k->reg[r] & 1;
        if (!n && !i && (k->reg[14] & 0x40) && !(v & 0x40)) key_at = now + ECLOCK / 1000;
        if (was) k->count[i] = cia_count(k, i, now);
        if (v & 0x10) k->count[i] = k->latch[i];
        k->reg[r] = v & (uint8_t)~0x10;
        if (v & 1) cia_start(k, i, now);
        break;
    }
    default: k->reg[r] = v;
    }
    irq_update();
    next_event();
}

/* ------------------------------------------------------------------ */
/* The console: the serial port                                         */

static uint8_t in_ring[4096];
static volatile unsigned in_head, in_tail;      /* filled by the reading thread */
static volatile int in_eof;
static uint8_t ser_data;
static int out_dirty;
static const char *script;                      /* AMI68X_UNIXKEYS */
static char tail[128];
static int ntail;

static void *read_input(void *arg)
{
    (void)arg;
    uint8_t b[256];
    ssize_t n;
    while ((n = read(0, b, sizeof b)) > 0)
        for (ssize_t i = 0; i < n; i++) {
            if (b[i] == 0x1D && isatty(0)) { u_stop = 3; return NULL; }     /* Ctrl+] */
            while (in_head - in_tail >= sizeof in_ring) usleep(5000);
            in_ring[in_head % sizeof in_ring] = b[i];
            __sync_synchronize();
            in_head++;
        }
    in_eof = 1;
    return NULL;
}

/* AMI68X_UNIXKEYS="text=>keys<newline>text=>keys...": types the keys once the text
 * has come out (\r in them: Return); for tests */
static void script_step(void)
{
    if (!script || !*script) return;
    const char *arrow = strstr(script, "=>"), *end = strchr(script, '\n');
    if (!arrow) { script = NULL; return; }
    size_t l = (size_t)(arrow - script);
    if (l > (size_t)ntail || l >= sizeof tail || memcmp(tail + ntail - l, script, l)) return;
    if (!end) end = script + strlen(script);
    for (const char *p = arrow + 2; p < end; p++) {
        uint8_t ch = (uint8_t)*p;
        if (ch == '\\' && p + 1 < end && p[1] == 'r') { ch = '\r'; p++; }
        in_ring[in_head++ % sizeof in_ring] = ch;
    }
    script = *end ? end + 1 : NULL;
}

static void ser_out(uint8_t ch)
{
    putchar(ch);
    out_dirty = 1;
    if (ntail == (int)sizeof tail) { memmove(tail, tail + 64, 64); ntail = 64; }
    tail[ntail++] = (char)ch;
    script_step();
}

static void ser_poll(void)
{
    if ((intreq & I_RBF) || in_tail == in_head) return;
    ser_data = in_ring[in_tail % sizeof in_ring];
    in_tail++;
    intreq |= I_RBF;
}

/* ------------------------------------------------------------------ */
/* The IDE port                                                         */

#define DRV (&ide.d[(ide.dh >> 4) & 1])

static void ide_done(uint8_t err)
{
    ide.err = err;
    ide.status = (uint8_t)(0x50 | (err ? 1 : 0));
    ide.irq = 1;
}

static uint32_t ide_lba(void)
{
    if (ide.dh & 0x40) return (uint32_t)(ide.dh & 15) << 24 | (uint32_t)ide.ch << 16 | (uint32_t)ide.cl << 8 | ide.sec;
    return (((uint32_t)ide.ch << 8 | ide.cl) * 16 + (ide.dh & 15)) * 63 + ide.sec - 1;
}

static void ide_set_lba(uint32_t l)
{
    if (ide.dh & 0x40) {
        ide.sec = (uint8_t)l; ide.cl = (uint8_t)(l >> 8); ide.ch = (uint8_t)(l >> 16);
        ide.dh = (uint8_t)((ide.dh & 0xF0) | ((l >> 24) & 15));
    } else {
        uint32_t cy = l / (16 * 63);
        ide.sec = (uint8_t)(l % 63 + 1); ide.dh = (uint8_t)((ide.dh & 0xF0) | (l / 63 % 16));
        ide.cl = (uint8_t)cy; ide.ch = (uint8_t)(cy >> 8);
    }
}

static int ide_load(void)
{
    disk_t *d = DRV;
    if (ide.lba >= d->sectors) return 0;
    memset(ide.buf, 0, 512);                    /* the file may end inside its last sector */
    return pread(d->fd, ide.buf, 512, (off_t)ide.lba * 512) >= 0;
}

static void ide_string(int w, int n, const char *s)
{
    for (int i = 0; i < n * 2; i++) ide.buf[(w * 2 + i) ^ 1] = (uint8_t)(*s ? *s++ : ' ');
}
static void ide_word(int w, uint32_t v) { ide.buf[w * 2] = (uint8_t)v; ide.buf[w * 2 + 1] = (uint8_t)(v >> 8); }

static void ide_command(uint8_t cmd)
{
    disk_t *d = DRV;
    if (u_trace) fprintf(stderr, "[ide%d: command $%02x lba %u count %u]\n", (ide.dh >> 4) & 1, cmd, ide_lba(), ide.cnt);
    if (d->fd < 0) return;
    ide.irq = 0;
    ide.pos = 0; ide.writing = 0; ide.identify = 0;
    switch (cmd) {
    case 0xEC: {
        char ser[24];
        memset(ide.buf, 0, 512);
        snprintf(ser, sizeof ser, "AMI68X%d", (ide.dh >> 4) & 1);
        ide_word(0, 0x0040);
        ide_word(1, d->cyls); ide_word(3, 16); ide_word(6, 63);
        ide_string(10, 10, ser);
        ide_string(23, 4, "1.0");
        ide_string(27, 20, "ami68x disk image");
        ide_word(47, 0x8001);
        ide_word(49, 0x0200);                   /* LBA, no DMA */
        ide_word(51, 0x0200);
        ide_word(53, 1);
        ide_word(54, d->cyls); ide_word(55, 16); ide_word(56, 63);
        ide_word(57, d->cyls * 16 * 63); ide_word(58, (d->cyls * 16 * 63) >> 16);
        ide_word(60, d->sectors); ide_word(61, d->sectors >> 16);
        ide_word(80, 0x001E);                   /* ATA-1 to ATA-4 */
        ide.identify = 1; ide.left = 1;
        ide.err = 0; ide.status = 0x58; ide.irq = 1;
        return;
    }
    case 0x20: case 0x21: case 0xC4:
        ide.lba = ide_lba(); ide.left = ide.cnt ? ide.cnt : 256;
        if (!ide_load()) { ide_done(0x10); return; }
        ide.err = 0; ide.status = 0x58; ide.irq = 1;
        return;
    case 0x30: case 0x31: case 0xC5:
        ide.lba = ide_lba(); ide.left = ide.cnt ? ide.cnt : 256;
        if (d->ro) { ide_done(0x40); return; }
        if (ide.lba >= d->sectors) { ide_done(0x10); return; }
        ide.writing = 1;
        ide.err = 0; ide.status = 0x58;         /* the first sector is asked for with no interrupt */
        return;
    case 0x90: ide.err = 1; ide.status = 0x50; ide.irq = 1; return;
    case 0x91: case 0xC6: case 0xEF: case 0xE0: case 0xE1: case 0xE2: case 0xE3: case 0xE6: case 0xE7: case 0x40: case 0x41:
        ide_done(0); return;
    case 0xE5: ide.cnt = 0xFF; ide_done(0); return;
    default:
        if (cmd >> 4 == 1 || cmd >> 4 == 7) { ide_done(0); return; }
        ide_done(4);                            /* aborted */
    }
}

/* the data register, a word in the order of the bytes on the disk */
static uint16_t ide_data_read(void)
{
    if (!(ide.status & 8) || ide.writing) return 0xFFFF;
    uint16_t v = (uint16_t)(ide.buf[ide.pos] << 8 | ide.buf[ide.pos + 1]);
    if ((ide.pos += 2) < 512) return v;
    ide.pos = 0;
    if (ide.identify || --ide.left == 0) {
        if (!ide.identify) { ide_set_lba(ide.lba); ide.cnt = 0; }
        ide.status = 0x50;
        return v;
    }
    ide.lba++;
    if (!ide_load()) ide_done(0x10);
    else { ide.status = 0x58; ide.irq = 1; irq_update(); }
    return v;
}

static void ide_data_write(uint16_t v)
{
    if (!(ide.status & 8) || !ide.writing) return;
    ide.buf[ide.pos] = (uint8_t)(v >> 8); ide.buf[ide.pos + 1] = (uint8_t)v;
    if ((ide.pos += 2) < 512) return;
    ide.pos = 0;
    int ok = ide.lba < DRV->sectors && pwrite(DRV->fd, ide.buf, 512, (off_t)ide.lba * 512) == 512;
    if (!ok) { ide.writing = 0; ide_done(0x40); }
    else if (--ide.left == 0) { ide_set_lba(ide.lba); ide.cnt = 0; ide.writing = 0; ide_done(0); }
    else { ide.lba++; ide.status = 0x58; ide.irq = 1; }
    irq_update();
}

static uint8_t ide_read(int r)
{
    uint8_t v = 0;
    if (r && DRV->fd < 0) return ide.d[0].fd < 0 ? 0x7F : 0;     /* no drive; none at all: the bus floats, BSY pulled low */
    switch (r) {
    case 0: v = (uint8_t)ide_data_read(); break;
    case 1: v = ide.err; break;
    case 2: v = ide.cnt; break;
    case 3: v = ide.sec; break;
    case 4: v = ide.cl; break;
    case 5: v = ide.ch; break;
    case 6: v = (uint8_t)(ide.dh | 0xA0); break;
    case 7: v = ide.status; ide.irq = 0; break;
    }
    return v;
}

static void ide_reset(void)
{
    ide.cnt = ide.sec = 1; ide.cl = ide.ch = 0; ide.dh = 0; ide.err = 1; ide.status = 0x50;
    ide.irq = 0; ide.pos = 0; ide.writing = 0;
}

static void ide_write(int r, uint8_t v)
{
    switch (r) {
    case 1: ide.feat = v; break;
    case 2: ide.cnt = v; break;
    case 3: ide.sec = v; break;
    case 4: ide.cl = v; break;
    case 5: ide.ch = v; break;
    case 6: ide.dh = v; break;
    case 7: ide_command(v); break;
    }
    irq_update();
}

/* ------------------------------------------------------------------ */
/* The custom chips, the clock, the address map                         */

static uint16_t cust_read(uint32_t r)
{
    uint64_t e = NOW() % (2 * FRAME);
    uint32_t line = (uint32_t)(e % FRAME * 313 / FRAME), h = (uint32_t)(e % FRAME * 313 % FRAME * 227 / FRAME);
    switch (r) {
    case 0x002: return dmacon & 0x07FF;
    case 0x004: return (uint16_t)((e >= FRAME ? 0x8000 : 0) | 0x2300 | line >> 8);     /* PAL, AGA */
    case 0x006: return (uint16_t)(line << 8 | h);
    case 0x00A: return u_disp_mouse();
    case 0x00C: return 0;
    case 0x010: return adkcon;
    case 0x016: return (uint16_t)(0xFF00 & ~(u_disp_buttons() & 2 ? 0x400 : 0) & ~(u_disp_buttons() & 4 ? 0x100 : 0));
    case 0x018: return (uint16_t)((intreq & I_RBF ? 0x4000 : 0) | 0x3900 | ser_data);  /* TBE, TSRE, RXD high, stop bit */
    case 0x01C: return intena & 0x7FFF;
    case 0x01E: return intreq;
    case 0x07C: return 0x00F8;
    }
    return 0xFFFF;
}

static void setclr(uint16_t *r, uint16_t v) { if (v & 0x8000) *r |= v & 0x7FFF; else *r &= (uint16_t)~v; }

static void cust_write(uint32_t r, uint16_t v)
{
    custom[r >> 1] = v;
    u_disp_reg(r, v);
    switch (r) {
    case 0x030: ser_out((uint8_t)v); intreq |= I_TBE; irq_update(); break;
    case 0x058: case 0x05E: intreq |= I_BLIT; irq_update(); break;       /* NetBSD does not draw with it: no blit */
    case 0x096: setclr(&dmacon, v); break;
    case 0x09A: setclr(&intena, v); irq_update(); break;
    case 0x09C: setclr(&intreq, v); if (!(intreq & I_RBF)) ser_poll(); irq_update(); break;
    case 0x09E: setclr(&adkcon, v); break;
    }
}

static uint8_t rtc_ctl;
static uint8_t rtc_read(int n)
{
    time_t t = time(NULL);
    struct tm m;
    gmtime_r(&t, &m);
    int v[13] = { m.tm_sec % 10, m.tm_sec / 10, m.tm_min % 10, m.tm_min / 10, m.tm_hour % 10, m.tm_hour / 10, m.tm_wday,
                  m.tm_mday % 10, m.tm_mday / 10, (m.tm_mon + 1) % 10, (m.tm_mon + 1) / 10, m.tm_year % 10, m.tm_year / 10 % 10 };
    return n < 13 ? (uint8_t)v[n] : n == 13 ? rtc_ctl : 0;
}

static void io_note(const char *what, uint32_t pa, int sz)
{
    static uint32_t seen[64];
    if (!u_trace) return;
    for (int i = 0; i < 64; i++) {
        if (seen[i] == (pa | 1u << 31)) return;
        if (!seen[i]) { seen[i] = pa | 1u << 31; break; }
    }
    fprintf(stderr, "[%s of %d at $%08x, where there is nothing]\n", what, sz, pa);
}

int u_io_read(uint32_t pa, int sz, uint32_t *v)
{
    if (pa >= 0x01000000u) { io_note("read", pa, sz); return 0; }
    if (sz == 4) {
        uint32_t h, l;
        if (!u_io_read(pa, 2, &h) || !u_io_read(pa + 2, 2, &l)) return 0;
        *v = h << 16 | l;
        return 1;
    }
    uint32_t ones = sz == 2 ? 0xFFFF : 0xFF;
    /* no ROM, but its size and its start, which a reboot looks for: there it does a RESET */
    if (sz == 2 && ((pa & ~3u) == 0xFFFFEC || (pa & ~3u) == 0xF80004)) {
        uint32_t l = pa >= 0xFFFFEC ? 0x00080000 : 0x00F80010;
        *v = pa & 2 ? l & 0xFFFF : l >> 16;
        return 1;
    }
    if (pa >= 0xDFF000 && pa < 0xDFF200) {
        uint32_t w = cust_read(pa & 0x1FE);
        *v = sz == 2 ? w : pa & 1 ? w & 0xFF : w >> 8;
    } else if (pa >= 0xBFD000 && pa < 0xBFF000) {               /* CIA-B: even addresses, A: odd */
        int r = (pa >> 8) & 15;
        uint32_t hi = 0xFF, lo = 0xFF;
        if (!(pa & 0x2000) && (sz == 2 || !(pa & 1))) hi = cia_read(1, r);
        if (!(pa & 0x1000) && (sz == 2 || (pa & 1))) lo = cia_read(0, r);
        *v = sz == 2 ? hi << 8 | lo : pa & 1 ? lo : hi;
    } else if (pa >= 0xDD2020 && pa < 0xDD2040) {
        int r = (int)(pa >> 2) & 7;
        *v = r == 0 && sz == 2 ? ide_data_read() : sz == 2 ? (uint32_t)ide_read(r) << 8 | 0xFF : pa & 1 ? 0xFF : ide_read(r);
        irq_update();
    } else if (pa >= 0xDD3038 && pa < 0xDD303C) *v = DRV->fd < 0 ? ide_read(7) : ide.status;
    else if (pa >= 0xDD3020 && pa < 0xDD3022) {
        uint32_t b = ide.irq ? 0x80 : 0;
        *v = sz == 2 ? b << 8 : b;
    } else if (pa >= 0xDC0000 && pa < 0xDC0040) *v = rtc_read((int)(pa >> 2) & 15);
    else { io_note("read", pa, sz); *v = ones; }
    return 1;
}

int u_io_write(uint32_t pa, int sz, uint32_t v)
{
    if (pa >= 0x01000000u) { io_note("write", pa, sz); return 0; }
    if (sz == 4) return u_io_write(pa, 2, v >> 16) && u_io_write(pa + 2, 2, v & 0xFFFF);
    if (pa >= 0xDFF000 && pa < 0xDFF200) cust_write(pa & 0x1FE, (uint16_t)(sz == 2 ? v : v << 8 | v));
    else if (pa >= 0xBFD000 && pa < 0xBFF000) {
        int r = (pa >> 8) & 15;
        if (!(pa & 0x2000) && (sz == 2 || !(pa & 1))) cia_write(1, r, (uint8_t)(sz == 2 ? v >> 8 : v));
        if (!(pa & 0x1000) && (sz == 2 || (pa & 1))) cia_write(0, r, (uint8_t)v);
    } else if (pa >= 0xDD2020 && pa < 0xDD2040) {
        int r = (int)(pa >> 2) & 7;
        if (r == 0) { if (sz == 2) ide_data_write((uint16_t)v); }
        else ide_write(r, (uint8_t)(sz == 2 ? v >> 8 : v));
    } else if (pa >= 0xDD3038 && pa < 0xDD303C) {
        uint8_t b = (uint8_t)(sz == 2 ? v >> 8 : v);
        if ((ide.ctl & 4) && !(b & 4)) ide_reset();
        ide.ctl = b;
        irq_update();
    } else if (pa >= 0xDC0000 && pa < 0xDC0040) { if (((pa >> 2) & 15) == 13) rtc_ctl = v & 15; }
    else if (!(pa >= 0xDD3020 && pa < 0xDD3022)) io_note("write", pa, sz);
    return 1;
}

/* ------------------------------------------------------------------ */
/* Time                                                                 */

static uint64_t vbl_at = FRAME, disp_at = FRAME / 4, poll_at, limit;
static int fast;

static void next_event(void)
{
    uint64_t n = vbl_at < poll_at ? vbl_at : poll_at;
    if (disp_at < n) n = disp_at;
    for (int k = 0; k < 2; k++)
        for (int i = 0; i < 2; i++)
            if ((cia[k].reg[14 + i] & 1) && cia[k].zero[i] < n) n = cia[k].zero[i];
    u_next = n > tick0 ? time0 + (n - tick0) * per : u_time;
}

static double host_now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

/* the processor's speed: four fifths of what the host is seen to do in the
 * slices between two calls in which the processor never stops. in, out: the
 * host's time as the call starts and ends */
static void speed(double in, double out)
{
    static double left = -1, used;
    static uint64_t b0, i0, done;
    if (left >= 0 && u_idle == i0) { done += u_time - b0; used += in - left; }
    left = out; b0 = u_time; i0 = u_idle;
    if (done < 4000000 || used <= 0) return;
    double p = (double)done / used * 0.8 / ECLOCK;
    p = p < 32 ? 32 : p > 2000 ? 2000 : p;
    done = 0; used = 0;
    tick0 = NOW(); time0 = u_time;
    per = (unsigned)((per + p) / 2);
}

void u_events(void)
{
    static double base = -1;
    uint64_t now = NOW();
    cia_timers(&cia[0], now);
    cia_timers(&cia[1], now);
    if (now >= vbl_at) {
        vbl_at += FRAME;
        cia[0].tod = (cia[0].tod + 1) & 0xFFFFFF;
        cia[1].tod = (cia[1].tod + 313) & 0xFFFFFF;
        intreq |= I_VERTB;
    }
    if (now >= disp_at) {
        u_disp_frame(now % (2 * FRAME) >= FRAME, dmacon);
        disp_at = vbl_at + FRAME / 4;
    }
    if (now >= poll_at) {
        poll_at = now + ECLOCK / 1000;
        ser_poll();
        key_poll(now);
        if (out_dirty) { fflush(stdout); out_dirty = 0; }
        if (limit && now >= limit) u_stop = 4;
        if (!fast) {
            double t = (double)now / ECLOCK, h = host_now();
            if (base < 0 || h - base > t + 0.2) base = h - t;       /* the host is slower: no race afterwards */
            else if (t - (h - base) > 0.002) {
                usleep((useconds_t)((t - (h - base)) * 1e6));
                speed(h, host_now());
            } else speed(h, h);
        }
    }
    irq_update();
    next_event();
}

/* ------------------------------------------------------------------ */
/* The kernel, and what loadbsd gives it                                */

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint32_t be16(const uint8_t *p) { return (uint32_t)p[0] << 8 | p[1]; }
static void put32(uint32_t o, uint32_t v) { for (int i = 0; i < 4; i++) u_ram[o + (uint32_t)i] = (uint8_t)(v >> (24 - 8 * i)); }
static void put16(uint32_t o, uint32_t v) { u_ram[o] = (uint8_t)(v >> 8); u_ram[o + 1] = (uint8_t)v; }

static uint8_t *load_file(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    uint8_t *b = NULL;
    if (f && !fseek(f, 0, SEEK_END)) {
        long n = ftell(f);
        rewind(f);
        if (n > 0 && (b = malloc((size_t)n)) && fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); b = NULL; }
        *len = (size_t)n;
    }
    if (f) fclose(f);
    return b;
}

/* the ELF file at the start of the fast RAM: 0 = no kernel for the 68k */
static int load_kernel(const uint8_t *b, size_t n, uint32_t *entry, uint32_t *end)
{
    if (n < 52 || memcmp(b, "\177ELF\1\2", 6) || be16(b + 18) != 4) return 0;
    uint32_t ph = be32(b + 28), sz = be16(b + 42), np = be16(b + 44);
    *entry = be32(b + 24); *end = 0;
    for (uint32_t i = 0; i < np; i++) {
        uint64_t o = ph + (uint64_t)i * sz;
        if (sz < 32 || o + 32 > n) return 0;
        const uint8_t *p = b + o;
        uint32_t off = be32(p + 4), va = be32(p + 8), fs = be32(p + 16), ms = be32(p + 20);
        if (be32(p) != 1 || !ms) continue;
        if ((uint64_t)off + fs > n || fs > ms || (uint64_t)va + ms > u_fast_size / 2) return 0;
        memcpy(u_ram + U_CHIP + va, b + off, fs);
        if (va + ms > *end) *end = va + ms;
    }
    return *end != 0;
}

#ifdef _WIN32
void win_console_raw(int on);
#define console_raw win_console_raw
#else
static void console_raw(int on)
{
    static struct termios old;
    static int have;
    if (on) {
        if (tcgetattr(0, &old)) return;
        have = 1;
        struct termios t = old;
        t.c_iflag &= (tcflag_t)~(BRKINT | ICRNL | INPCK | ISTRIP | IXON);
        t.c_lflag &= (tcflag_t)~(ECHO | ICANON | IEXTEN | ISIG);
        t.c_cc[VMIN] = 1; t.c_cc[VTIME] = 0;
        tcsetattr(0, TCSANOW, &t);
    } else if (have) tcsetattr(0, TCSANOW, &old);
}
#endif
static void console_restore(void) { console_raw(0); }

/* the machine as after a RESET, with the kernel loaded: 0 = not a kernel */
static int boot(const uint8_t *k, size_t n, uint32_t howto)
{
    uint32_t entry, end;
    memset(u_ram, 0, (size_t)U_CHIP + u_fast_size);
    if (!load_kernel(k, n, &entry, &end)) return 0;

    /* behind the kernel: no Zorro boards, then the memory */
    uint32_t o = U_CHIP + ((end + 3) & ~3u);
    put32(o, 0); o += 4;
    put32(o, 2); o += 4;
    put32(o, U_FAST); put32(o + 4, u_fast_size); put16(o + 8, 5); put16(o + 10, 30); o += 12;
    put32(o, 0); put32(o + 4, U_CHIP); put16(o + 8, 3); put16(o + 10, (uint32_t)-10 & 0xFFFF);

    memset(cia, 0, sizeof cia);
    cia[0].line = I_PORTS; cia[1].line = I_EXTER;
    for (int i = 0; i < 2; i++) cia[i].latch[0] = cia[i].latch[1] = cia[i].count[0] = cia[i].count[1] = 0xFFFF;
    intena = intreq = dmacon = adkcon = 0;
    u_ipl = 0;
    key_at = 0;
    u_disp_reset();
    ide.ctl = 0;
    ide_reset();
    uint32_t d[8] = { u_fast_size, U_CHIP, 0, u_disp_on() ? 1 /* AGA */ : 1 << 3 /* serial console */, ECLOCK,
                      4000u << 16 | 0x37 /* A4000, 68030, 68882 */, 0, howto };
    uint32_t a[8] = { U_FAST, 0, 0, 0, 0, 0, 0, U_FAST + entry };
    u_cpu_start(d, a, U_FAST + entry);
    next_event();
    return 1;
}

static int unix_usage(void)
{
    fprintf(stderr, "usage: ami68x --netbsd <kernel> [<disk image> [<disk image>]] [-m <MB>] [-g] [-s] [-a]\n");
    return 10;
}

int unix_run(int argc, char **argv)
{
    int it = host_italian(), nd = 0, graphic = 0;
    uint32_t mb = 64, howto = 0;
    const char *kernel = NULL, *e;
    ide.d[0].fd = ide.d[1].fd = -1;
    for (int i = 0; i < argc; i++) {
        if (!strcmp(argv[i], "-m") && i + 1 < argc) mb = (uint32_t)atoi(argv[++i]);
        else if (!strcmp(argv[i], "-g")) graphic = 1;
        else if (!strcmp(argv[i], "-s")) howto |= 2;            /* RB_SINGLE */
        else if (!strcmp(argv[i], "-a")) howto |= 1;            /* RB_ASKNAME */
        else if (argv[i][0] == '-' || (kernel && nd == 2)) return unix_usage();
        else if (!kernel) kernel = argv[i];
        else {
            struct stat st;
            disk_t *d = &ide.d[nd++];
            d->fd = open(argv[i], O_RDWR | O_BINARY);
            if (d->fd < 0) { d->fd = open(argv[i], O_RDONLY | O_BINARY); d->ro = 1; }
            if (d->fd < 0 || fstat(d->fd, &st)) {
                fprintf(stderr, it ? "ami68x: non riesco ad aprire il disco %s\n" : "ami68x: cannot open the disk %s\n", argv[i]);
                return 10;
            }
            d->sectors = (uint32_t)((st.st_size + 511) / 512);
            d->cyls = d->sectors / (16 * 63);
            if (d->cyls > 16383) d->cyls = 16383;
            if (!d->cyls) d->cyls = 1;
        }
    }
    if (!kernel) return unix_usage();
    if (mb < 8) mb = 8;
    if (mb > 1024) mb = 1024;
    u_fast_size = mb << 20;
    size_t n = 0, zn = 0;
    uint8_t *k = load_file(kernel, &n), *z = k ? gunzip(k, n, &zn) : NULL;
    if (z) { free(k); k = z; n = zn; }
    u_ram = malloc((size_t)U_CHIP + u_fast_size);
    if (!u_ram) { fprintf(stderr, "ami68x: out of memory\n"); return 20; }
    u_cpu_init();
    if (graphic && !u_disp_open(custom)) {
        fprintf(stderr, it ? "ami68x: non riesco ad aprire la finestra\n" : "ami68x: cannot open the window\n");
        return 20;
    }
    if (!k || !boot(k, n, howto)) {
        fprintf(stderr, it ? "ami68x: %s non è un kernel NetBSD/amiga (ELF per 68k)\n" : "ami68x: %s is not a NetBSD/amiga kernel (ELF for the 68k)\n", kernel);
        return 10;
    }

    if ((e = getenv("AMI68X_UNIXTRACE"))) u_trace = atoi(e);
    if ((e = getenv("AMI68X_UNIXFAST"))) fast = atoi(e);
    if ((e = getenv("AMI68X_UNIXSECS"))) limit = (uint64_t)atoi(e) * ECLOCK;
    script = getenv("AMI68X_UNIXKEYS");
    int once = getenv("AMI68X_UNIXONCE") != NULL;

    if (isatty(0)) fprintf(stderr, it ? "ami68x: per uscire Ctrl+]\n" : "ami68x: Ctrl+] leaves\n");
    console_raw(1);
    atexit(console_restore);
    pthread_t th;
    if (!pthread_create(&th, NULL, read_input, NULL)) pthread_detach(th);
    double t0 = host_now();
    do {
        u_stop = 0;
        u_cpu_run();
    } while (u_stop == 1 && !once && boot(k, n, howto));        /* RESET: the machine starts again */
    double secs = host_now() - t0;
    fflush(stdout);
    console_restore();
    if (u_trace || u_stop == 2 || getenv("AMI68X_UNIXSTATS")) {
        fprintf(stderr, "\nami68x: %.1f s of Amiga time in %.1f s\n", (double)NOW() / ECLOCK, secs);
        fprintf(stderr, "ami68x: %.1f million instructions, %u a tick\n", (double)(u_time - u_idle) / 1e6, per);
        u_cpu_dump();
    }
    return u_stop == 2 ? 20 : 0;
}
