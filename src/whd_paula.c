/* WHDLoad mode, M7: Paula's four audio channels on the emulated clock
 * (WHDLOAD.md).
 *
 * Each channel, with its DMA on (DMACON AUDxEN and DMAEN): from AUDxLC,
 * AUDxLEN words (0: 65536), one byte every AUDxPER colour clocks (at least
 * 124 with DMA, as the chip's slots allow), at volume AUDxVOL (0-64); the
 * location and length are taken again at the end of each block, and the
 * channel's interrupt (AUD0-AUD3, level 4) comes when they are taken, so
 * the program can already set the next block. With DMA off, words written
 * to AUDxDAT play once each, with the interrupt when Paula wants the next
 * one. Channels 0 and 3 left, 1 and 2 right (a quarter of each side goes
 * to the other, for headphones).
 *
 * The samples are made in emulated time, at the host's rate, into a ring
 * the host audio thread empties (SDL); time is kept in step with the host
 * every frame (whd_chips.c), so they come at the right speed.
 * ADKCON: a channel that modulates the next one (USExVy, USExPy) is not
 * heard; each of its words lasts one period and goes to the next channel's
 * volume (bits 6-0) or period, the two by turns when both are on (volume
 * first). The low-pass filter: with the power LED on (CIA-A PA1 low), a
 * 2-pole Butterworth at 3275 Hz, as on the A500 and A1200.
 * AMI68X_AUDIO=none: nothing to the host; AMI68X_WHDWAV=file.wav: all the
 * sound into a WAV file, in emulated time (tests). */
#include "whd.h"
#include "chip.h"
#include "mem.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#ifdef HAVE_SDL
#include <SDL.h>
#endif

#define CPU_HZ whd_cpu_hz()             /* PAL or NTSC 68000; Paula counts colour clocks, half of it */

typedef struct {
    int on;                             /* DMA running */
    uint32_t pt;                        /* next word */
    uint32_t left;                      /* words left in the block */
    uint16_t word;                      /* the word playing */
    int byte;                           /* 0: high byte, 1: low byte, 2: none */
    uint32_t acc;                       /* colour clocks into this byte */
    int8_t sample;
    int man_pending;                    /* DMA off: a word written to AUDxDAT waits */
    uint16_t man_word;
    int modsel;                         /* modulating volume and period: 1 = the next word is a period */
} chan_t;

static chan_t ch[4];
static uint16_t *R;
#define REG(o) R[(o) / 2]

static uint64_t done;                   /* emulated time made into sound (CPU cycles) */
static uint64_t out_frac;               /* cycles * rate, to the next output sample */
static int rate = 44100;

/* the LED filter: a biquad for each side (RBJ's low-pass, Q = 1/sqrt 2) */
static double fb0, fb1, fb2, fa1, fa2, fz[2][2];

static void filter_setup(void)
{
    double w = 2 * 3.14159265358979 * 3275.0 / rate, cs = cos(w), al = sin(w) / (2 * 0.70710678118655), a0 = 1 + al;
    fb0 = (1 - cs) / 2 / a0; fb1 = (1 - cs) / a0; fb2 = fb0;
    fa1 = -2 * cs / a0; fa2 = (1 - al) / a0;
}

static double filter(int side, double x)
{
    double y = fb0 * x + fz[side][0];                /* transposed direct form II */
    fz[side][0] = fb1 * x - fa1 * y + fz[side][1];
    fz[side][1] = fb2 * x - fa2 * y;
    return y;
}

/* what channel n does to the next one: 1 volume, 2 period, 3 both */
static int modulates(int n)
{
    if (n == 3) return 0;
    uint16_t a = chip_adkcon();
    return (a >> n & 1) | (a >> (n + 4) & 1) << 1;
}

/* the ring the host thread empties: stereo 16-bit frames */
#define RING 16384
static int16_t ring[RING][2];
static volatile unsigned r_head, r_tail;   /* written here / read by the host thread */
static int host_on;
static FILE *wav;
static uint32_t wav_frames;

static void wav_header(void)
{
    uint32_t data = wav_frames * 4, riff = 36 + data, r = (uint32_t)rate, bps = r * 4;
    uint8_t h[44] = { 'R','I','F','F', 0,0,0,0, 'W','A','V','E', 'f','m','t',' ', 16,0,0,0, 1,0, 2,0,
                      0,0,0,0, 0,0,0,0, 4,0, 16,0, 'd','a','t','a', 0,0,0,0 };
    memcpy(h + 4, &riff, 4); memcpy(h + 24, &r, 4); memcpy(h + 28, &bps, 4); memcpy(h + 40, &data, 4);
    fseek(wav, 0, SEEK_SET);
    fwrite(h, 1, 44, wav);
    fseek(wav, 0, SEEK_END);
}

static void wav_close(void)
{
    if (!wav) return;
    wav_header();
    fclose(wav);
    wav = NULL;
}

#ifdef HAVE_SDL
static SDL_AudioDeviceID dev;
static void host_cb(void *ud, Uint8 *stream, int len)
{
    (void)ud;
    int16_t *o = (int16_t *)stream;
    int n = len / 4;
    unsigned t = __atomic_load_n(&r_tail, __ATOMIC_ACQUIRE), h = __atomic_load_n(&r_head, __ATOMIC_ACQUIRE);
    for (int i = 0; i < n; i++) {
        if (t != h) { o[2 * i] = ring[t % RING][0]; o[2 * i + 1] = ring[t % RING][1]; t++; }
        else o[2 * i] = o[2 * i + 1] = 0;          /* behind: silence */
    }
    __atomic_store_n(&r_tail, t, __ATOMIC_RELEASE);
}
#endif

static void put(int16_t l, int16_t r)
{
    if (wav) {
        int16_t f[2] = { l, r };
        fwrite(f, 2, 2, wav);
        wav_frames++;
    }
    if (!host_on) return;
    unsigned h = r_head, t = __atomic_load_n(&r_tail, __ATOMIC_ACQUIRE);
    if (h - t >= RING - 1) return;                 /* the host is behind (or time ran fast): dropped */
    ring[h % RING][0] = l; ring[h % RING][1] = r;
    __atomic_store_n(&r_head, h + 1, __ATOMIC_RELEASE);
}

static int dma_on(int n)
{
    uint16_t d = chip_dmacon();
    return (d & 0x200) && (d & (1u << n));
}

static uint32_t lc(int n) { return ((uint32_t)REG(0x0A0 + n * 16) << 16 | REG(0x0A2 + n * 16)) & 0x1FFFFEu; }

/* location and length taken: the channel's interrupt */
static void reload(int n)
{
    ch[n].pt = lc(n);
    ch[n].left = REG(0x0A4 + n * 16) ? REG(0x0A4 + n * 16) : 65536u;
    chip_intreq((uint16_t)(0x0080 << n));
}

static void next_word(int n)
{
    chan_t *c = &ch[n];
    if (c->on) {
        if (!c->left) reload(n);
        c->word = (uint16_t)rd16(c->pt);
        c->pt = (c->pt + 2) & 0x1FFFFEu;
        c->left--;
        c->byte = 0;
    } else if (c->man_pending) {
        c->word = c->man_word;
        c->man_pending = 0;
        c->byte = 0;
        chip_intreq((uint16_t)(0x0080 << n));      /* ready for the next word */
    } else c->byte = 2;
}

/* channel n's word goes to the next channel's volume or period */
static void modulate(int n, int mod)
{
    chan_t *c = &ch[n];
    int per = mod == 2 || (mod == 3 && c->modsel);
    if (per) REG(0x0A6 + (n + 1) * 16) = c->word;
    else REG(0x0A8 + (n + 1) * 16) = c->word & 0x7F;
    if (mod == 3) c->modsel ^= 1;
}

/* colour clocks go by on channel n */
static void chan_run(int n, uint32_t cc)
{
    chan_t *c = &ch[n];
    int on = dma_on(n);
    int mod = modulates(n);
    if (on && !c->on) {                            /* DMA started: the first block */
        c->on = 1;
        c->modsel = 0;
        reload(n);
        next_word(n);
        c->acc = 0;
        if (mod) modulate(n, mod);
    } else if (!on && c->on) {
        c->on = 0;
        c->byte = 2;
    }
    if (c->byte == 2) { c->sample = 0; if (c->man_pending) next_word(n); if (c->byte == 2) return; }
    uint32_t per = REG(0x0A6 + n * 16);
    if (c->on && per < 124) per = 124;
    if (per < 1) per = 1;
    c->acc += cc;
    while (c->acc >= per) {
        c->acc -= per;
        if (c->byte == 0 && !mod) c->byte = 1;
        else {
            next_word(n);
            if (mod && c->byte == 0) {               /* a word for the next channel */
                modulate(n, mod);
                per = REG(0x0A6 + n * 16);
                if (c->on && per < 124) per = 124;
                if (per < 1) per = 1;
            }
        }
        if (c->byte == 2) break;
    }
    c->sample = c->byte == 2 ? 0 : (int8_t)(c->byte == 0 ? c->word >> 8 : c->word & 0xFF);
}

/* the sound up to the emulated time now (CPU cycles) */
void whd_paula_run(uint64_t now)
{
    if (!R) return;
    while (done < now) {
        /* the next output sample: out_frac counts cycles * rate */
        uint64_t need = (CPU_HZ - out_frac + rate - 1) / rate;   /* cycles to it */
        if (need == 0) need = 1;
        if (done + need > now) {                   /* not there yet */
            uint64_t k = now - done;
            uint32_t cc = (uint32_t)(((done + k) >> 1) - (done >> 1));
            for (int n = 0; n < 4; n++) chan_run(n, cc);
            out_frac += k * rate;
            done = now;
            break;
        }
        uint32_t cc = (uint32_t)(((done + need) >> 1) - (done >> 1));
        for (int n = 0; n < 4; n++) chan_run(n, cc);
        done += need;
        out_frac = out_frac + need * rate - CPU_HZ;
        int32_t a = 0, b = 0;
        for (int n = 0; n < 4; n++) {
            if (modulates(n)) continue;                /* a modulator is not heard */
            int v = REG(0x0A8 + n * 16) & 0x7F;
            if (v > 64) v = 64;
            int32_t s = ch[n].sample * v;              /* -8192..8128 */
            if (n == 0 || n == 3) a += s; else b += s;
        }
        int32_t l = (a * 3 + b) * 3 / 4, r = (b * 3 + a) * 3 / 4;   /* 3/4 to its side, 1/4 across */
        if (whd_cia_led()) { l = (int32_t)lrint(filter(0, l)); r = (int32_t)lrint(filter(1, r)); }
        else fz[0][0] = fz[0][1] = fz[1][0] = fz[1][1] = 0;
        l = l > 32767 ? 32767 : l < -32768 ? -32768 : l;
        r = r > 32767 ? 32767 : r < -32768 ? -32768 : r;
        put((int16_t)l, (int16_t)r);
    }
}

/* the CPU writes AUDxDAT: with DMA off it plays once */
static void on_dat(int n, uint16_t v)
{
    if (ch[n].on) return;
    ch[n].man_word = v;
    ch[n].man_pending = 1;
}

void whd_paula_write(uint32_t reg, uint16_t v)
{
    if (reg >= 0x0A0 && reg < 0x0E0 && (reg & 15) == 0x0A) on_dat((int)(reg - 0x0A0) / 16, v);
}

void whd_paula_setup(void)
{
    R = chip_latch();
    filter_setup();
    memset(ch, 0, sizeof ch);
    for (int n = 0; n < 4; n++) ch[n].byte = 2;
    const char *w = getenv("AMI68X_WHDWAV"), *mode = getenv("AMI68X_AUDIO");
    if (w && *w) {
        wav = fopen(w, "wb");
        if (wav) { wav_header(); atexit(wav_close); }
        else fprintf(stderr, "ami68x: cannot create %s\n", w);
    }
#ifdef HAVE_SDL
    if (!(mode && !strcmp(mode, "none")) && SDL_InitSubSystem(SDL_INIT_AUDIO) == 0) {
        SDL_AudioSpec want = { 0 }, have;
        want.freq = 44100; want.format = AUDIO_S16SYS; want.channels = 2; want.samples = 1024; want.callback = host_cb;
        dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);   /* SDL converts to the host's rate */
        if (dev) {
            host_on = 1;
            SDL_PauseAudioDevice(dev, 0);
        }
    }
#else
    (void)mode;
#endif
}

/* when the next audio interrupt comes (cycles), UINT64_MAX if none will */
uint64_t whd_paula_next(void)
{
    if (!R) return UINT64_MAX;
    uint64_t best = UINT64_MAX;
    for (int n = 0; n < 4; n++) {
        chan_t *c = &ch[n];
        if (dma_on(n) && !c->on) return done;            /* starting: at once */
        if (!c->on && !c->man_pending) continue;
        if (c->byte == 2) { if (c->man_pending) return done; continue; }
        uint32_t per = REG(0x0A6 + n * 16);
        if (c->on && per < 124) per = 124;
        if (per < 1) per = 1;
        int words = modulates(n) ? 1 : 2;               /* a modulator's word lasts one period */
        uint64_t cc = (per > c->acc ? per - c->acc : 1) + (c->byte == 0 && words == 2 ? per : 0) + (c->on ? (uint64_t)c->left * words * per : 0);
        uint64_t t = done + cc * 2;
        if (t < best) best = t;
    }
    return best;
}
