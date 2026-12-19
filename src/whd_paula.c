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
#include "os.h"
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
static int orate = 44100;               /* the rate the ring is filled at: rate, nudged to the host's audio clock */
static unsigned host_n = 1024;          /* the host's buffer, in samples */
static double fill_avg = -1;            /* the ring's fill, averaged over frames */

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
/* AMI68X_WHDSTATS: host callbacks that ran short, the samples of silence they
 * played, samples dropped with the ring full, the ring's fill at each frame */
static volatile unsigned st_short, st_silence, st_started;
static unsigned st_dropped, st_fill_n, st_fill_max;
static uint64_t st_fill_sum;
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
    /* the emulation makes a frame of samples at a time (20 ms) and the host
     * asks for a buffer at a time: play only with three buffers waiting, and
     * after running dry wait for them again, so the two rhythms never meet
     * on an empty ring; too far ahead (the two clocks drift apart), drop the
     * excess, so the delay stays near the target */
    static int playing;
    unsigned have_n = h - t, target = 3u * (unsigned)n;
    if (!playing && have_n >= target) playing = 1;
    if (playing && have_n > 3 * target) t = h - target;
    int miss = 0;
    for (int i = 0; i < n; i++) {
        if (playing && t != h) { o[2 * i] = ring[t % RING][0]; o[2 * i + 1] = ring[t % RING][1]; t++; }
        else { o[2 * i] = o[2 * i + 1] = 0; miss++; }   /* behind: silence */
    }
    if (miss && playing) { st_short++; st_silence += (unsigned)miss; playing = 0; }   /* not the wait at the start */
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
    if (h - t >= RING - 1) { st_dropped++; return; }   /* the host is behind (or time ran fast): dropped */
    st_started = 1;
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

/* channel n's period in colour clocks: 0 is the longest (the counter goes
 * round, 65536), as on the chip, which some players write to keep a
 * channel still; with DMA at least 124, as Paula's slots allow */
static uint32_t period(int n, int dma)
{
    uint32_t per = REG(0x0A6 + n * 16);
    if (!per) return 65536;
    return dma && per < 124 ? 124 : per;
}

/* DMA started on channel n: the first block, its location and length
 * taken at once (Paula takes them within the line; a player then writes
 * those of the block to repeat, often a silent word) */
static void chan_start(int n)
{
    chan_t *c = &ch[n];
    int mod = modulates(n);
    c->on = 1;
    c->modsel = 0;
    reload(n);
    next_word(n);
    c->acc = 0;
    if (mod) modulate(n, mod);
}

/* colour clocks go by on channel n */
static void chan_run(int n, uint32_t cc)
{
    chan_t *c = &ch[n];
    int on = dma_on(n);
    int mod = modulates(n);
    if (on && !c->on) chan_start(n);                /* DMA started: the first block */
    else if (!on && c->on) {
        c->on = 0;
        c->byte = 2;
    }
    if (c->byte == 2) { c->sample = 0; if (c->man_pending) next_word(n); if (c->byte == 2) return; }
    uint32_t per = period(n, c->on);
    c->acc += cc;
    while (c->acc >= per) {
        c->acc -= per;
        if (c->byte == 0 && !mod) c->byte = 1;
        else {
            next_word(n);
            if (mod && c->byte == 0) {               /* a word for the next channel */
                modulate(n, mod);
                per = period(n, c->on);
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
        uint64_t need = (CPU_HZ - out_frac + orate - 1) / orate;   /* cycles to it */
        if (need == 0) need = 1;
        if (done + need > now) {                   /* not there yet */
            uint64_t k = now - done;
            uint32_t cc = (uint32_t)(((done + k) >> 1) - (done >> 1));
            for (int n = 0; n < 4; n++) chan_run(n, cc);
            out_frac += k * orate;
            done = now;
            break;
        }
        uint32_t cc = (uint32_t)(((done + need) >> 1) - (done >> 1));
        for (int n = 0; n < 4; n++) chan_run(n, cc);
        done += need;
        out_frac = out_frac + need * orate - CPU_HZ;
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
    /* DMACON: the sound so far, then the channels it starts take their
     * block now, not when the time next goes on (after the CPU may have
     * written the next block's location: the sample would never play) */
    if (reg == 0x096 && R && (v & 0x020F)) {
        whd_paula_run(whd_cycles());
        for (int n = 0; n < 4; n++) if (dma_on(n) && !ch[n].on) chan_start(n);
    }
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
    if (!(mode && !strcmp(mode, "none"))) {
        SDL_AudioSpec want = { 0 }, have;
        want.freq = 44100; want.format = AUDIO_S16SYS; want.channels = 2; want.samples = 1024; want.callback = host_cb;
        dev = host_audio_open(&want, &have, 0);   /* SDL converts to the host's rate */
        if (dev) {
            host_on = 1;
            if (have.samples) host_n = have.samples;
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

/* once a frame: the host's audio clock and the clock the emulation keeps
 * time with drift apart (a sound card off by 0.1% drains or fills the ring
 * by 44 samples a second), so the rate the ring is filled at follows its
 * fill, up to 1% either way (the display may keep time, whd_display.c),
 * around three host buffers; sound for a WAV
 * stays at the exact rate. Also the fill for AMI68X_WHDSTATS */
void whd_paula_frame(void)
{
    if (!host_on) return;
    unsigned f = r_head - __atomic_load_n(&r_tail, __ATOMIC_ACQUIRE);
    st_fill_sum += f; st_fill_n++;
    if (f > st_fill_max) st_fill_max = f;
    if (wav || !st_started) return;
    fill_avg = fill_avg < 0 ? f : fill_avg * 0.95 + f * 0.05;
    double target = 3.5 * host_n, err = (target - fill_avg) / target;
    if (err > 1) err = 1;
    if (err < -1) err = -1;
    orate = (int)(rate * (1 + 0.01 * err) + 0.5);
}

void whd_paula_stats(FILE *o)
{
    if (!host_on) { fprintf(o, "  audio: not to the host (AMI68X_AUDIO=none or no device)\n"); return; }
    double ms = 1000.0 / rate;
    fprintf(o, "  audio: %d Hz; latency (samples waiting) %.0f ms on average, %.0f ms at most\n", rate,
            st_fill_n ? (double)st_fill_sum / st_fill_n * ms : 0.0, st_fill_max * ms);
    fprintf(o, "  audio: %u underruns (%.0f ms of silence put in), %u samples dropped (ring full)\n",
            st_short, st_silence * ms, st_dropped);
}

/* a state (whd_state.c): the four channels and the filter */
void whd_paula_state(whd_sio_t *s)
{
    WHD_SIO(s, ch); WHD_SIO(s, done); WHD_SIO(s, out_frac); WHD_SIO(s, fz);
}
