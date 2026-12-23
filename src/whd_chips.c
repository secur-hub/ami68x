/* WHDLoad mode, M5: time, the vertical blank, the CIAs and the keyboard
 * (WHDLOAD.md).
 *
 * The clock. The emulated time is the 68000 cycles of the instructions
 * the interpreter has run (the timing tables of the M68000 manual, worked
 * out per instruction in cputime.c) on a 7.09 MHz PAL 68000 (with the
 * option Turbo, a 68000 that many times faster: the chips keep their time,
 * as with an accelerator board), and it moves ahead at once to the next event while the CPU is
 * stopped (STOP) or WHDLoad waits (resload_Delay). At every frame the
 * emulated time is held back to the host's clock: a frame is 20 ms of real
 * time, unless AMI68X_WHDFAST=1 (tests).
 *
 * From the clock: the beam (VPOSR/VHPOSR: 313 lines of 227 colour clocks),
 * the vertical blank interrupt (INTREQ VERTB) at the start of each frame,
 * and the two 8520 CIAs: timers A and B (one-shot or continuous, B also
 * counting A's underflows), the time-of-day counters (CIA-A: frames,
 * CIA-B: lines) with their latch and alarm, the interrupt control register,
 * the serial port that the keyboard talks to, and their interrupts, CIA-A
 * on level 2 (PORTS) and CIA-B on level 6 (EXTER). CIA-A's port A gives
 * the fire buttons (up: not pressed) and the disk signals (no disk).
 *
 * The keyboard: a key goes to CIA-A's serial data register as the Amiga's
 * keyboard sends it (rotated, inverted), with the SP interrupt; the next
 * one waits for the program's handshake (CRA SPMODE) or 10 ms. The quit key
 * (ws_keyexit or QuitKey=) ends the program as WHDLoad does, the debug key
 * with TDREASON_DEBUG; with NoVBRMove WHDLoad cannot see them, the Slave
 * must. AMI68X_WHDKEYS="frame:code,..." types keys for tests (a code with
 * bit 7 set is a key going up). */
#define _POSIX_C_SOURCE 200809L
#include "whd.h"
#include "cpu.h"
#include "chip.h"
#include "util.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/resource.h>
#endif

#define ECLK_DIV    10u                      /* the E clock: CPU / 10 */

/* the beam: a line of g_whd_line_cc colour clocks (2 CPU cycles each), a
 * frame of g_whd_lines lines; set at each frame from BEAMCON0 (geometry) */
uint32_t g_whd_line_cc = 227, g_whd_lines = 313;

static uint64_t cyc;                         /* emulated time, CPU cycles */
static uint64_t seen_cycles;
static uint64_t frame_start;                 /* cycles: this frame's start */
static uint32_t line_no;                     /* lines of this frame drawn (whd_display.c) */
static int64_t  due_ns;                      /* host ns by which this frame should end */
static uint64_t blit_end;                    /* the blit going on ends then (0: none) */
static uint64_t frames;
static uint64_t cia_done;                    /* E clocks the CIAs have counted */
static int fast;
/* AMI68X_WHDSTATS: the host's time per frame */
static struct { uint64_t n, late, over, cyc0; int64_t work_sum, work_max, late_max, t0, wake; } st;
/* the automatic Turbo (turbo_frame) */
static int turbo_now = 1;                    /* the speed in effect */
static int idle_seen;                        /* this frame: the CPU waited */
static int64_t last_idle = -1000000, last_late = -1000000;
static uint32_t loop_pc, loop_regs[16];
static int loop_n;
static struct { uint64_t fast, all; } tst;   /* AMI68X_WHDSTATS: the frames at more than an A500's speed */

static int64_t host_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000000000 + ts.tv_nsec;
}

/* ---- the CIAs ---- */

typedef struct {
    uint8_t  pra, prb, ddra, ddrb, sdr, icr, mask, cra, crb;
    uint16_t ta, tb, la, lb;                 /* counters, latches */
    uint32_t tod, alarm, todlatch;
    int      todlatched, todstopped;
    uint16_t irqbit;                         /* INTREQ bit */
} cia_t;
static cia_t cia[2];                         /* 0 = CIA-A ($BFE001), 1 = CIA-B ($BFD000) */

/* CIA-A PA1 low: the power LED bright, and Paula's audio filter on with it */
int whd_cia_led(void) { return (cia[0].ddra & 2) && !(cia[0].pra & 2); }

/* the keyboard */
#define KQ 64
static uint8_t kq[KQ];
static int kq_head, kq_tail;
static uint64_t key_ready;                   /* cycles: when the next key may go */
static int key_wait_hs;                      /* a key sent, the handshake not seen yet */
static int quitkey, debugkey;

static struct { uint64_t frame; uint8_t code; } script[256];
static int nscript, script_pos;

static void cia_irq(int n, uint8_t bits)
{
    cia_t *x = &cia[n];
    x->icr |= bits;
    if (x->icr & x->mask & 0x1F) chip_intreq(x->irqbit);
}

static void timer_run(int n, uint64_t ticks)
{
    cia_t *x = &cia[n];
    uint64_t under_a = 0;
    if (x->cra & 1) {
        if (!(x->cra & 0x20)) {                  /* counts E clocks */
            uint64_t t = ticks, cnt = x->ta;
            if (t > cnt) {                       /* underflows */
                uint64_t per = (uint64_t)x->la + 1;
                t -= cnt + 1;
                under_a = 1 + (x->cra & 8 ? 0 : t / per);
                if (x->cra & 8) { x->cra &= ~1; x->ta = x->la; }      /* one-shot: stops, reloaded */
                else x->ta = (uint16_t)(x->la - t % per);
                cia_irq(n, 1);
            } else x->ta = (uint16_t)(cnt - t);
        }
    }
    if (x->crb & 1) {
        int in = (x->crb >> 5) & 3;
        uint64_t t = in == 0 ? ticks : in >= 2 ? under_a : 0;
        uint64_t cnt = x->tb;
        if (t > cnt) {
            uint64_t per = (uint64_t)x->lb + 1;
            t -= cnt + 1;
            if (x->crb & 8) { x->crb &= ~1; x->tb = x->lb; }
            else x->tb = (uint16_t)(x->lb - t % per);
            cia_irq(n, 2);
        } else x->tb = (uint16_t)(cnt - t);
    }
}

static void tod_add(int n, uint32_t k)
{
    cia_t *x = &cia[n];
    if (x->todstopped || !k) return;
    uint32_t old = x->tod;
    x->tod = (x->tod + k) & 0xFFFFFF;
    if (((x->alarm - old - 1) & 0xFFFFFF) < k) cia_irq(n, 4);     /* passed the alarm */
}

static uint64_t cia_next_event(void)         /* cycles: the next timer underflow */
{
    uint64_t best = UINT64_MAX;
    for (int n = 0; n < 2; n++) {
        cia_t *x = &cia[n];
        if ((x->cra & 1) && !(x->cra & 0x20)) {
            uint64_t e = (cia_done + x->ta + 1) * ECLK_DIV;
            if (e < best) best = e;
        }
        if ((x->crb & 1) && !((x->crb >> 5) & 3)) {
            uint64_t e = (cia_done + x->tb + 1) * ECLK_DIV;
            if (e < best) best = e;
        }
    }
    return best;
}

static uint8_t cia_rd(uint32_t ga)
{
    int n;
    if ((ga & 1) && !(ga & 0x1000)) n = 0;       /* CIA-A: A12 low, odd bytes */
    else if (!(ga & 1) && !(ga & 0x2000)) n = 1; /* CIA-B: A13 low, even bytes */
    else return 0xFF;
    cia_t *x = &cia[n];
    switch ((ga >> 8) & 15) {
    case 0: {
        uint8_t in = n == 0 ? (uint8_t)(0xFC & ~g_whd.fire) : 0xFF;   /* fire buttons, no disk */
        uint8_t v = (uint8_t)((x->pra & x->ddra) | (in & ~x->ddra));
        /* a pressed button grounds its pin even while the CIA drives it
         * high: the CIA reads the pin (games that poll a CD32 pad with
         * the fire line an output still see a joystick's fire) */
        if (n == 0) v &= (uint8_t)~(g_whd.fire & (whd_input_pad_shift() ? 0x40 : 0xC0));
        return v;
    }
    case 1: return (uint8_t)((x->prb & x->ddrb) | (0xFF & ~x->ddrb));
    case 2: return x->ddra;
    case 3: return x->ddrb;
    case 4: return (uint8_t)x->ta;
    case 5: return (uint8_t)(x->ta >> 8);
    case 6: return (uint8_t)x->tb;
    case 7: return (uint8_t)(x->tb >> 8);
    case 8: { uint32_t t = x->todlatched ? x->todlatch : x->tod; x->todlatched = 0; return (uint8_t)t; }
    case 9: return (uint8_t)((x->todlatched ? x->todlatch : x->tod) >> 8);
    case 10: x->todlatch = x->tod; x->todlatched = 1; return (uint8_t)(x->tod >> 16);
    case 12: return x->sdr;
    case 13: {
        uint8_t v = x->icr | ((x->icr & x->mask & 0x1F) ? 0x80 : 0);
        x->icr = 0;                               /* reading clears it */
        return v;
    }
    case 14: return x->cra & ~0x10;
    case 15: return x->crb & ~0x10;
    }
    return 0xFF;
}

static void cia_wr(uint32_t ga, uint8_t v)
{
    int n;
    if ((ga & 1) && !(ga & 0x1000)) n = 0;
    else if (!(ga & 1) && !(ga & 0x2000)) n = 1;
    else return;
    cia_t *x = &cia[n];
    switch ((ga >> 8) & 15) {
    case 0: x->pra = v; if (n == 0) whd_input_ciaa(x->pra, x->ddra); break;
    case 1: x->prb = v; break;
    case 2: x->ddra = v; if (n == 0) whd_input_ciaa(x->pra, x->ddra); break;
    case 3: x->ddrb = v; break;
    case 4: x->la = (uint16_t)((x->la & 0xFF00) | v); break;
    case 5:
        x->la = (uint16_t)((x->la & 0xFF) | v << 8);
        if (!(x->cra & 1)) x->ta = x->la;
        if (x->cra & 8) x->cra |= 1;              /* one-shot: writing the high byte starts it */
        break;
    case 6: x->lb = (uint16_t)((x->lb & 0xFF00) | v); break;
    case 7:
        x->lb = (uint16_t)((x->lb & 0xFF) | v << 8);
        if (!(x->crb & 1)) x->tb = x->lb;
        if (x->crb & 8) x->crb |= 1;
        break;
    case 8: case 9: case 10: {
        int sh = ((ga >> 8) & 15) == 8 ? 0 : ((ga >> 8) & 15) == 9 ? 8 : 16;
        uint32_t *t = (x->crb & 0x80) ? &x->alarm : &x->tod;
        *t = (*t & ~(0xFFu << sh)) | (uint32_t)v << sh;
        if (!(x->crb & 0x80)) x->todstopped = sh != 0;   /* a write to TODHI/MID stops it until TODLO */
        break;
    }
    case 12: x->sdr = v; break;
    case 13:
        if (v & 0x80) x->mask |= v & 0x1F; else x->mask &= ~(v & 0x1F);
        if (x->icr & x->mask & 0x1F) chip_intreq(x->irqbit);
        break;
    case 14:
        if (n == 0 && (x->cra & 0x40) && !(v & 0x40) && key_wait_hs) {   /* the keyboard handshake ends */
            key_wait_hs = 0;
            key_ready = cyc + 2000;
        }
        if (v & 0x10) x->ta = x->la;              /* LOAD */
        x->cra = v & ~0x10;
        break;
    case 15:
        if (v & 0x10) x->tb = x->lb;
        x->crb = v & ~0x10;
        break;
    }
}

/* ---- the beam and the frame ---- */

static uint32_t beam_reads;               /* VHPOSR/VPOSR read: whd_tick sees a loop on the beam */

static uint32_t beam_now(void)
{
    beam_reads++;
    uint32_t in = (uint32_t)((cyc - frame_start) / 2);       /* colour clocks into the frame */
    uint32_t v = in / g_whd_line_cc;
    if (v >= g_whd_lines) v = g_whd_lines - 1;
    return v << 16 | (in % g_whd_line_cc);
}

/* the machine's clock: a PAL Amiga's 68000 runs at 7.09 MHz, an NTSC one's
 * at 7.16 MHz (the colour clock is half of it) */
uint32_t whd_cpu_hz(void) { return g_whd.ntsc ? 7159090u : 7093790u; }

/* the geometry of the next frame: with BEAMCON0 VARBEAMEN, HTOTAL and
 * VTOTAL (the 31 kHz modes); without, PAL (BEAMCON0's PAL bit) 313 lines,
 * NTSC 263, a line less in the short frames of interlace */
static void geometry(void)
{
    uint16_t *L = chip_latch();
    uint16_t bc = L[0x1DC / 2];
    if (bc & 0x80) {
        g_whd_line_cc = (L[0x1C0 / 2] & 0xFF) + 1u;
        g_whd_lines = (L[0x1C8 / 2] & 0x7FF) + (g_beam_lof ? 1u : 0u);
        if (g_whd_line_cc < 32) g_whd_line_cc = 32;
        if (g_whd_lines < 32) g_whd_lines = 32;
    } else {
        g_whd_line_cc = 227;
        g_whd_lines = ((bc & 0x20) ? 312u : 262u) + (g_beam_lof ? 1u : 0u);
    }
}

static uint64_t frame_cyc(void) { return (uint64_t)g_whd_line_cc * 2u * g_whd_lines; }

static void host_sync(void)
{
    int64_t frame_ns = (int64_t)(frame_cyc() * 1000000000u / whd_cpu_hz());
    int64_t at = host_ns(), waited = whd_display_waited();
    st.n++;
    if (st.wake) {                                /* the host's work for the frame just made (not the vertical blank) */
        int64_t w = at - st.wake - waited;
        st.work_sum += w;
        if (w > st.work_max) st.work_max = w;
        if (w > frame_ns) st.over++;
    }
    whd_paula_frame();
    if (st.n == 1) { st.t0 = at - frame_ns; st.cyc0 = cyc > frame_cyc() ? cyc - frame_cyc() : 0; }   /* the figures start here, not with the starting up */
    if (fast) { st.wake = host_ns(); return; }
    int64_t vs = whd_display_paced();
    if (vs) {                                     /* the display keeps time: the present waited for its refresh */
        due_ns += vs;
        if (at > due_ns + vs / 2 && st.n > 1) { st.late++; if (at - due_ns > st.late_max) st.late_max = at - due_ns; }
        if (at > due_ns) due_ns = at;
        else if (at < due_ns - vs) whd_sleep_until(due_ns - vs);   /* the presents are not waiting: keep the pace */
        st.wake = host_ns();
        return;
    }
    due_ns += frame_ns;
    if (st.wake) whd_display_late(at - due_ns, at - st.wake - waited);
    if (at > due_ns && st.n > 1) { st.late++; if (at - due_ns > st.late_max) st.late_max = at - due_ns; }
    if (at > due_ns + 200000000) { due_ns = at; st.wake = host_ns(); return; }   /* far behind: no catching up */
    if (due_ns > at && !whd_display_wait(due_ns)) whd_sleep_until(due_ns);   /* Blend: the display presents until then */
    st.wake = host_ns();
}

int64_t whd_host_ns(void) { return host_ns(); }

/* Waits until the host's clock reads t, to within a fraction of a
 * millisecond: the pace of the frames. Windows' Sleep (and mingw's
 * nanosleep on it) counts whole milliseconds, rounded down, so a high
 * resolution waitable timer is used when the system has one (Windows 10
 * 1803 and later), and else Sleep up to 2 ms before t, then giving the
 * CPU away until t. */
void whd_sleep_until(int64_t t)
{
#ifdef _WIN32
    static HANDLE tm;
    static int tried;
    if (!tried) {
        tried = 1;
        tm = CreateWaitableTimerExW(NULL, NULL, 0x00000002 /* CREATE_WAITABLE_TIMER_HIGH_RESOLUTION */, TIMER_ALL_ACCESS);
    }
    for (;;) {
        int64_t rem = t - host_ns();
        if (rem <= 0) return;
        if (tm && rem > 100000) {
            LARGE_INTEGER due;
            due.QuadPart = -(rem / 100);              /* relative, in 100 ns */
            if (SetWaitableTimer(tm, &due, 0, NULL, NULL, FALSE)) { WaitForSingleObject(tm, INFINITE); continue; }
            CloseHandle(tm);
            tm = NULL;
        }
        if (rem > 2000000) Sleep((DWORD)((rem - 2000000) / 1000000));
        else SwitchToThread();
    }
#else
    for (;;) {
        int64_t rem = t - host_ns();
        if (rem <= 0) return;
        struct timespec d = { (time_t)(rem / 1000000000), (long)(rem % 1000000000) };
        nanosleep(&d, NULL);
    }
#endif
}

/* AMI68X_WHDSTATS=1: at the end, how fast the host kept up */
void whd_stats_print(void)
{
    FILE *o = stderr;
    int64_t wall = host_ns() - st.t0;
    double emu = (double)(cyc - st.cyc0) / whd_cpu_hz(), fr = (double)g_whd_line_cc * 2 * g_whd_lines;
    double frame_ms = fr * 1000.0 / whd_cpu_hz();
    double cpu = whd_host_cpu_seconds();
    fprintf(o, "ami68x WHDLoad stats:\n");
    fprintf(o, "  %llu frames, %.1f s of Amiga time in %.1f s: %.0f%% of real time%s\n", (unsigned long long)frames, emu,
            wall / 1e9, wall ? emu * 1e11 / wall : 0.0, fast ? " (AMI68X_WHDFAST: as fast as it can)" : "");
    if (st.n > 1) {
        double avg = st.work_sum / 1e6 / (double)(st.n - 1);
        fprintf(o, "  host work per frame: %.2f ms on average, %.2f ms at most, of %.2f ms; %llu frames over it\n",
                avg, st.work_max / 1e6, frame_ms, (unsigned long long)st.over);
        fprintf(o, "  as fast as it can: about %.1f times real time (%.0f frames a second)\n",
                avg > 0 ? frame_ms / avg : 0.0, avg > 0 ? 1000.0 / avg : 0.0);
    }
    if (!fast) fprintf(o, "  frames late: %llu, the worst by %.1f ms\n", (unsigned long long)st.late, st.late_max / 1e6);
    fprintf(o, "  CPU: %s, faster than an A500's in %llu of %llu frames\n",
            g_whd.turbo == 0 ? "automatic" : g_whd.turbo == 1 ? "an A500's" : "Turbo",
            (unsigned long long)tst.fast, (unsigned long long)tst.all);
    if (cpu >= 0 && wall) fprintf(o, "  host CPU: %.1f s, %.0f%% of one core\n", cpu, cpu * 1e11 / wall);
    whd_display_stats(o);
    whd_paula_stats(o);
}

static void key_deliver(void)
{
    if (kq_head == kq_tail || cyc < key_ready || key_wait_hs) return;
    uint8_t code = kq[kq_tail];
    kq_tail = (kq_tail + 1) % KQ;
    int down = !(code & 0x80);
    uint8_t raw = code & 0x7F;
    if (down && !g_whd.novbrmove) {
        if (quitkey && raw == quitkey) {
            if (g_whd.trace) fprintf(stderr, "[whd] quit key $%02X\n", raw);
            whd_finish(0);
        }
        if (debugkey && raw == debugkey) {
            cpu_t *c = &g_cpu;
            whd_abort(TDREASON_DEBUG, c->pc, get_sr(c));
        }
    }
    cia[0].sdr = (uint8_t)~((code << 1) | (code >> 7));     /* as the keyboard shifts it out */
    cia_irq(0, 8);
    key_wait_hs = 1;
    key_ready = cyc + whd_cpu_hz() / 100;                  /* 10 ms without a handshake: the next one anyway */
    g_whd.key_pressed = down;
}

void whd_key(int code, int down)
{
    int nh = (kq_head + 1) % KQ;
    if (nh == kq_tail) return;                              /* full: dropped, as the real buffer does */
    kq[kq_head] = (uint8_t)((code & 0x7F) | (down ? 0 : 0x80));
    kq_head = nh;
}

/* The automatic Turbo (Turbo=Auto, or the CPU button on Auto). A frame in which
 * the CPU waited (STOP, resload_Delay, a loop that changes no register) is
 * one the game was on time for; one without a wait, a frame it was late
 * for. When a game that waits (in the last 2 seconds) is late (in the last
 * half second), the 68000 goes 4 times as fast (turbo_fast), as with an
 * accelerator board; when it is on time again, back to an A500's. A game
 * that never waits (one that counts its time with the CPU) stays an
 * A500's, so it does not run too fast. Decided at each frame's start. */
#define AUTO_WAITS 100                       /* frames: a wait this recent, a game that waits */
#define AUTO_LATE  25                        /* frames: late this recently, faster */

int whd_turbo_now(void) { return turbo_now; }

static void turbo_frame(void)
{
    if (idle_seen) last_idle = (int64_t)frames; else last_late = (int64_t)frames;
    idle_seen = 0;
    int fast4 = g_whd.turbo_fast > 1 ? g_whd.turbo_fast : 4;
    int t = g_whd.turbo >= 1 ? g_whd.turbo
          : (int64_t)frames - last_idle <= AUTO_WAITS && (int64_t)frames - last_late <= AUTO_LATE ? fast4 : 1;
    tst.all++;
    if (t > 1) tst.fast++;
    if (t != turbo_now) {
        turbo_now = t;
        if (g_whd.trace) fprintf(stderr, "[whd] frame %llu: CPU x%d\n", (unsigned long long)frames, t);
        whd_display_turbo();
    }
}

/* everything up to the emulated time cyc */
/* ---- the blitter's time ----
 *
 * The blitter works in the colour clocks the chips' other DMA leaves free:
 * the memory refresh has 4 a line and the bitplanes theirs (5 lores planes
 * of 320 pixels take 100 of a line's 227), so a blit lasts longer while the
 * picture is on the screen. The copper, the sprites, Paula and the CPU are
 * not counted. */
static uint32_t bus_free(const whd_bplbus_t *b, uint32_t line, int h0, int h1)
{
    int n = h1 - h0, r0 = h0 < 8 ? h0 : 8, r1 = h1 < 8 ? h1 : 8;
    n -= r1 / 2 - r0 / 2;                                    /* the refresh */
    if ((int)line >= b->v0 && (int)line < b->v1) {
        int a = h0 > b->h0 ? h0 : b->h0, z = h1 < b->h1 ? h1 : b->h1;
        if (z > a) n -= (z - b->h0) * b->num / b->den - (a - b->h0) * b->num / b->den;
    }
    return n > 0 ? (uint32_t)n : 0;
}

/* the emulated time at which n free clocks have gone by since t */
static uint64_t bus_after(const whd_bplbus_t *b, uint64_t t, uint64_t n)
{
    uint64_t c = t > frame_start ? (t - frame_start) / 2 : 0;
    uint32_t line = (uint32_t)(c / g_whd_line_cc);
    int h = (int)(c % g_whd_line_cc), lcc = (int)g_whd_line_cc;
    for (;;) {
        uint32_t f = bus_free(b, line % g_whd_lines, h, lcc);
        if (f >= n) break;
        n -= f;
        t += (uint64_t)(lcc - h) * 2;
        h = 0;
        line++;
    }
    int lo = h, hi = lcc;
    while (lo < hi) {
        int m = (lo + hi) / 2;
        if (bus_free(b, line % g_whd_lines, h, m) >= n) hi = m; else lo = m + 1;
    }
    return t + (uint64_t)(lo - h) * 2;
}

/* the free clocks from t0 to t1 */
static uint64_t bus_between(const whd_bplbus_t *b, uint64_t t0, uint64_t t1)
{
    uint64_t c = t0 > frame_start ? (t0 - frame_start) / 2 : 0, z = t1 > frame_start ? (t1 - frame_start) / 2 : 0, n = 0;
    while (c < z) {
        uint64_t l = c / g_whd_line_cc, e = (l + 1) * g_whd_line_cc;
        if (e > z) e = z;
        n += bus_free(b, (uint32_t)(l % g_whd_lines), (int)(c - l * g_whd_line_cc), (int)(e - l * g_whd_line_cc));
        c = e;
    }
    return n;
}

/* What the beam sees of a blit. The data of a blit are in memory at once,
 * and the program finds them there; but on the chip the blitter gets to a
 * word after another, and the beam that goes by before it still shows what
 * was there. Toki starts to draw the next picture at line 200, in the
 * buffer the beam is still showing the last 36 lines of: the blit starts
 * from the top and never reaches the beam. So the words an area blit is
 * about to change are kept, with the time it takes, until it is over, and
 * the bitplane fetch (whd_display.c) takes the ones not written yet from
 * there. A blit started when the one before is not over yet (a program
 * that does not wait) ends that one. */
#define SEEN_N   8
#define SEEN_MAX 0x40000u                    /* words: a blit larger than this is seen at once */
static struct {
    uint16_t *old;
    uint32_t room, d, w, h, stride;          /* old: words allocated; the destination, its rows' distance in bytes */
    int desc;
    uint64_t t0, end;                        /* from, to (0: free) */
    uint64_t t, done;                        /* free clocks gone by at t */
    uint64_t n, d0, d1;                      /* clocks in all; the words written when the line's fetch starts, ends */
    whd_bplbus_t bus;
} seen[SEEN_N];                              /* the newest first */
static int seen_new;                         /* one just kept: blit_start gives it its time */
static int seen_any;

static void blit_save(int w, int h)
{
    seen_new = 0;
    const uint16_t *L = chip_latch();
    if (!(L[0x040 / 2] & 0x100) || (chip_dmacon() & 0x0300) != 0x0300) return;    /* no D, or no picture */
    if (whd_prot_active()) return;                           /* resload_Protect: only the blitter's own accesses */
    int32_t stride = w * 2 + (h > 1 ? (int16_t)L[0x066 / 2] : 0);
    uint32_t d = (uint32_t)L[0x054 / 2] << 16 | (L[0x056 / 2] & 0xFFFE), n = (uint32_t)w * (uint32_t)h;
    if (stride < w * 2 || n > SEEN_MAX) return;
    int desc = (L[0x042 / 2] & 2) != 0;
    uint32_t last = (uint32_t)(h - 1) * (uint32_t)stride + (uint32_t)w * 2 - 2;
    if (d >= CHIP_SIZE || (desc ? last > d : last >= CHIP_SIZE - d)) return;
    __typeof__(seen[0]) s = seen[SEEN_N - 1];
    if (s.room < n) {
        uint16_t *p = realloc(s.old, n * sizeof *p);
        if (!p) return;
        s.old = p; s.room = n;
    }
    memmove(&seen[1], &seen[0], sizeof seen - sizeof seen[0]);
    s.d = d; s.w = (uint32_t)w; s.h = (uint32_t)h; s.stride = (uint32_t)stride; s.desc = desc;
    s.end = 0;
    uint16_t *o = s.old;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            uint32_t off = (uint32_t)y * (uint32_t)stride + (uint32_t)x * 2;
            *o++ = (uint16_t)rd16(desc ? d - off : d + off);
        }
    seen[0] = s;
    seen_new = 1;
}

/* a blit started (chip_custom.c): the data are there at once for the
 * program, BBUSY and the BLIT interrupt follow its time, and the beam sees
 * it go on */
static int blit_start(uint32_t cycles)
{
    whd_bplbus_t bus;
    whd_display_bus(&bus);
    for (int i = seen_new; i < SEEN_N; i++) if (seen[i].end > cyc) seen[i].end = 0;
    blit_end = bus_after(&bus, cyc, cycles / 2);
    if (seen_new) {
        seen[0].t0 = seen[0].t = cyc; seen[0].end = blit_end;
        seen[0].done = 0; seen[0].n = cycles / 2;
        seen[0].bus = bus;
        seen_any = 1;
    }
    seen_new = 0;
    return 1;
}

int whd_blit_line(int line, int h0, int h1)
{
    if (!seen_any) return 0;
    uint64_t t = frame_start + ((uint64_t)(uint32_t)line * g_whd_line_cc + (uint64_t)(uint32_t)h0) * 2, z = t + (uint64_t)(uint32_t)(h1 - h0) * 2;
    int any = 0;
    seen_any = 0;
    for (int i = 0; i < SEEN_N; i++) {
        __typeof__(seen[0]) *s = &seen[i];
        if (!s->end) continue;
        if (t >= s->end) { s->end = 0; continue; }           /* over, for this line and the next ones */
        seen_any = any = 1;
        if (t > s->t) { s->done += bus_between(&s->bus, s->t, t); s->t = t; }
        uint64_t all = (uint64_t)s->w * s->h, e = z > s->t ? s->done + bus_between(&s->bus, s->t, z) : s->done;
        s->d0 = s->done >= s->n ? all : s->done * all / s->n;
        s->d1 = z >= s->end || e >= s->n ? all : e * all / s->n;
    }
    return any;
}

uint16_t whd_blit_seen(uint32_t a, uint16_t v, int w, int words)
{
    for (int i = 0; i < SEEN_N; i++) {
        __typeof__(seen[0]) *s = &seen[i];
        if (!s->end) continue;
        uint32_t off = s->desc ? s->d - a : a - s->d;        /* before it: a large number */
        if (off >= s->h * s->stride) continue;
        uint32_t y = off / s->stride, x = off % s->stride / 2;
        if (x >= s->w) continue;
        uint32_t k = y * s->w + x;
        if (k >= s->d0 + (s->d1 - s->d0) * (uint32_t)w / (uint32_t)words) v = s->old[k];
    }
    return v;
}

/* DMACONR read while the blitter is busy: the program waits for it, so
 * time goes on (half of what is left each read, as the waiting loop would) */
static int blit_busy(void)
{
    if (!blit_end || cyc >= blit_end) return 0;
    uint64_t r = blit_end - cyc;
    cyc += r / 2 > 4 ? r / 2 : r < 4 ? r : 4;
    return 1;
}

static void advance(void)
{
    uint64_t e = cyc / ECLK_DIV;
    if (e > cia_done) {
        uint64_t k = e - cia_done;
        cia_done = e;
        for (int n = 0; n < 2; n++) timer_run(n, k);
    }
    if (blit_end && cyc >= blit_end) { blit_end = 0; chip_intreq(0x0040); }   /* BLIT */
    whd_paula_run(cyc);
    for (;;) {                                               /* lines and frames, in their order */
        uint64_t lc = (uint64_t)g_whd_line_cc * 2u, vbl = frame_start + frame_cyc();
        uint64_t nl = frame_start + (line_no + 1) * lc;
        if (nl <= vbl && nl <= cyc) {
            whd_display_line((int)line_no);
            line_no++;
            tod_add(1, 1);                                   /* CIA-B: lines */
            continue;
        }
        if (cyc < vbl) break;
        whd_display_frame();
        host_sync();
        frame_start = vbl;
        line_no = 0;
        geometry();
        frames++;
        turbo_frame();
        chip_intreq(0x0020);                                 /* VERTB */
        tod_add(0, 1);                                       /* CIA-A: frames */
        while (script_pos < nscript && script[script_pos].frame <= frames) {
            whd_key(script[script_pos].code & 0x7F, !(script[script_pos].code & 0x80));
            script_pos++;
        }
    }
    key_deliver();
}

/* the run hook's clock: called before each block */
void whd_tick(cpu_t *c)
{
    static uint64_t rest;                    /* Turbo: the cycles not counted yet */
    uint64_t d = c->cycles - seen_cycles;
    seen_cycles = c->cycles;
    if (turbo_now > 1) { d += rest; rest = d % (unsigned)turbo_now; d /= (unsigned)turbo_now; }
    cyc += d;
    /* the automatic Turbo: the same block again, with the same registers or
       after reading the beam, INTREQR, DMACONR or a CIA, is a loop that
       waits (for a flag set by the VBL, a line, the blitter...); a loop
       that works changes registers and reads no such register */
    static uint32_t polls0;
    static uint32_t beam0;
    int polled = g_chip_polls != polls0;
    polls0 = g_chip_polls;
    uint32_t beam0_was = beam0;
    beam0 = beam_reads;
    if (c->pc == loop_pc) {
        if (polled || (!memcmp(loop_regs, c->d, sizeof c->d) && !memcmp(loop_regs + 8, c->a, sizeof c->a))) {
            if (++loop_n >= 3) {
                idle_seen = 1;
                /* a loop waiting for a line (Superfrog's intro, thousands of
                 * VHPOSR reads a frame, each a trap of the host): time goes
                 * on an eighth of a line between two reads, fewer turns of
                 * the loop for the same wait */
                if (beam0 != beam0_was) whd_idle(cyc + g_whd_line_cc / 4);
            }
        } else {
            memcpy(loop_regs, c->d, sizeof c->d); memcpy(loop_regs + 8, c->a, sizeof c->a);
            loop_n = 0;
        }
    } else {
        loop_pc = c->pc;
        memcpy(loop_regs, c->d, sizeof c->d); memcpy(loop_regs + 8, c->a, sizeof c->a);
        loop_n = 0;
    }
    advance();
}

uint64_t whd_cycles(void) { return cyc; }

/* nothing to run until 'until' (cycles) or the next event, whichever is first */
void whd_idle(uint64_t until)
{
    idle_seen = 1;                                           /* the automatic Turbo: a wait */
    uint64_t t = frame_start + frame_cyc();
    uint64_t ce = cia_next_event();
    if (ce < t) t = ce;
    if (kq_head != kq_tail && !key_wait_hs && key_ready < t) t = key_ready > cyc ? key_ready : cyc + 1;
    if (blit_end && blit_end < t) t = blit_end;
    uint64_t pn = whd_paula_next();
    if (pn < t) t = pn > cyc ? pn : cyc + 1;
    if (until < t) t = until;
    if (t > cyc) cyc = t;
    advance();
}

/* STOP: 1 if an interrupt can still come (time goes on to the next event) */
int whd_wait_irq(cpu_t *c)
{
    (void)c;
    uint16_t ena = chip_read16(0x01C);
    if (!(ena & 0x4000)) return 0;
    /* sources that come by themselves: VERTB, the CIAs (PORTS, EXTER), BLIT is
       over at once, COPER and the audio with M6/M7 */
    int cia_on = (cia[0].mask && (ena & 0x0008)) || (cia[1].mask && (ena & 0x2000));
    int other = (blit_end && (ena & 0x0040)) || ((ena & 0x0780) && whd_paula_next() != UINT64_MAX);
    if (!(ena & 0x0020) && !cia_on && !other) return 0;
    whd_idle(UINT64_MAX);
    return 1;
}

void whd_chips_setup(void)
{
    g_blit_hook = blit_start;
    g_blit_busy = blit_busy;
    g_blit_save = blit_save;
    const char *f = getenv("AMI68X_WHDFAST");
    fast = f && *f == '1';
    due_ns = host_ns();
    st.t0 = due_ns;
    geometry();
    memset(cia, 0, sizeof cia);
    cia[0].irqbit = 0x0008;                    /* PORTS, level 2 */
    cia[1].irqbit = 0x2000;                    /* EXTER, level 6 */
    cia[0].pra = 0x03; cia[0].ddra = 0x03;     /* LED and OVL outputs */
    cia[0].ta = cia[0].tb = cia[1].ta = cia[1].tb = 0xFFFF;
    cia[0].la = cia[0].lb = cia[1].la = cia[1].lb = 0xFFFF;
    quitkey = g_whd.quitkey >= 0 ? g_whd.quitkey : g_whd.s.has_keys && g_whd.s.keyexit ? g_whd.s.keyexit : 0x59;   /* F10 by default */
    debugkey = g_whd.s.has_keys ? g_whd.s.keydebug : 0;
    const char *ks = getenv("AMI68X_WHDKEYS");
    while (ks && *ks && nscript < 256) {
        unsigned long fr = strtoul(ks, (char **)&ks, 10);
        if (*ks != ':') break;
        unsigned long code = strtoul(ks + 1, (char **)&ks, 16);
        script[nscript].frame = fr;
        script[nscript].code = (uint8_t)code;
        nscript++;
        if (*ks == ',') ks++;
    }
    turbo_now = g_whd.turbo >= 1 ? g_whd.turbo : 1;
    g_beam_hook = beam_now;
    g_cia_rd = cia_rd;
    g_cia_wr = cia_wr;
}

double whd_host_cpu_seconds(void)
{
#ifdef _WIN32
    FILETIME c, e, k, u;
    if (!GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u)) return -1;
    ULARGE_INTEGER a, b;
    a.LowPart = k.dwLowDateTime; a.HighPart = k.dwHighDateTime;
    b.LowPart = u.dwLowDateTime; b.HighPart = u.dwHighDateTime;
    return (double)(a.QuadPart + b.QuadPart) / 1e7;
#else
    struct rusage r;
    if (getrusage(RUSAGE_SELF, &r)) return -1;
    return r.ru_utime.tv_sec + r.ru_stime.tv_sec + (r.ru_utime.tv_usec + r.ru_stime.tv_usec) / 1e6;
#endif
}

/* a state (whd_state.c): the clock, the beam, the CIAs; keys waiting are
 * dropped, and the host's pace starts again from now */
void whd_chips_state(whd_sio_t *s)
{
    WHD_SIO(s, cyc); WHD_SIO(s, seen_cycles); WHD_SIO(s, frame_start); WHD_SIO(s, line_no);
    WHD_SIO(s, blit_end); WHD_SIO(s, frames); WHD_SIO(s, cia_done); WHD_SIO(s, cia);
    WHD_SIO(s, key_ready); WHD_SIO(s, key_wait_hs);
    WHD_SIO(s, g_whd_line_cc); WHD_SIO(s, g_whd_lines);
    WHD_SIO(s, turbo_now); WHD_SIO(s, idle_seen); WHD_SIO(s, last_idle); WHD_SIO(s, last_late);
    if (whd_sio_loading(s)) {
        kq_head = kq_tail = 0; due_ns = host_ns();
        for (int i = 0; i < SEEN_N; i++) seen[i].end = 0;    /* a blit going on is seen as over */
        seen_any = 0;
    }
}
