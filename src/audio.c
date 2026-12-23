/* Sound: a host mixer behind audio.device (the four Paula channels),
 * ahi.device (its device interface and the AHI_ library functions) and
 * the sound datatype.
 *
 * Every playing sample is a voice, resampled with linear interpolation
 * into 16-bit stereo at the host rate.  The mixer runs in the host audio
 * thread (SDL), or in a thread of its own that keeps real time when there
 * is no audio device or the output goes to a WAV file
 * (AMI68X_AUDIO_WAV=file.wav); AMI68X_AUDIO=none discards it.  Requests
 * complete in the mixer thread, which only queues events: the emulated
 * side replies the I/O requests, sends the write messages and calls the
 * AHI sound and player hooks when exec polls (Wait, WaitIO, CheckIO...). */
#include "os.h"
#include "cpu.h"
#include "launcher.h"
#include <pthread.h>
#include <math.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
#ifdef HAVE_SDL
#include <SDL.h>
#endif

volatile int g_audio_active;            /* requests in flight: exec polls often */
void (*g_audio_poll)(void);

static int out_rate = 44100;
static pthread_mutex_t mx = PTHREAD_MUTEX_INITIALIZER;
#define LOCK() pthread_mutex_lock(&mx)
#define UNLOCK() pthread_mutex_unlock(&mx)

/* ------------------------------------------------------------------ */
/* Voices                                                              */

/* sample types: the AHIST_ values */
#define T_M8 0
#define T_M16 1
#define T_S8 2
#define T_S16 3
#define T_M32 8
#define T_S32 10

static int frame_size(int t)
{
    switch (t) {
    case T_M8: return 1;
    case T_M16: case T_S8: return 2;
    case T_S16: case T_M32: return 4;
    case T_S32: return 8;
    }
    return 0;
}

typedef struct voice {
    int on, paused;
    uint32_t addr, frames;
    int type;
    double pos, step;
    float gl, gr;
    void (*end)(struct voice *v);    /* reached the end: reload, loop or stop (mixer thread, locked) */
    int owner, idx;
} voice_t;

#define MAXV 64
static voice_t voices[MAXV];          /* 0-3: Paula channels */

static voice_t *voice_new(void)
{
    for (int i = 4; i < MAXV; i++)
        if (!voices[i].on && !voices[i].owner) { memset(&voices[i], 0, sizeof voices[i]); return &voices[i]; }
    return NULL;
}

static inline void fetch(const voice_t *v, uint32_t i, float *l, float *r)
{
    const uint8_t *p = H(v->addr);
    switch (v->type) {
    case T_M8: *l = *r = (int8_t)p[i] / 128.0f; break;
    case T_S8: *l = (int8_t)p[2 * i] / 128.0f; *r = (int8_t)p[2 * i + 1] / 128.0f; break;
    case T_M16: *l = *r = (int16_t)(p[2 * i] << 8 | p[2 * i + 1]) / 32768.0f; break;
    case T_S16:
        *l = (int16_t)(p[4 * i] << 8 | p[4 * i + 1]) / 32768.0f;
        *r = (int16_t)(p[4 * i + 2] << 8 | p[4 * i + 3]) / 32768.0f;
        break;
    case T_M32: *l = *r = (int32_t)((uint32_t)p[4 * i] << 24 | p[4 * i + 1] << 16 | p[4 * i + 2] << 8 | p[4 * i + 3]) / 2147483648.0f; break;
    case T_S32:
        *l = (int32_t)((uint32_t)p[8 * i] << 24 | p[8 * i + 1] << 16 | p[8 * i + 2] << 8 | p[8 * i + 3]) / 2147483648.0f;
        *r = (int32_t)((uint32_t)p[8 * i + 4] << 24 | p[8 * i + 5] << 16 | p[8 * i + 6] << 8 | p[8 * i + 7]) / 2147483648.0f;
        break;
    default: *l = *r = 0;
    }
}

static void mix(int16_t *out, int n)
{
    for (int k = 0; k < n; k++) {
        float L = 0, R = 0;
        for (int i = 0; i < MAXV; i++) {
            voice_t *v = &voices[i];
            if (!v->on || v->paused || !v->frames) continue;
            if (!mem_valid(v->addr, v->frames * (uint32_t)frame_size(v->type))) { v->on = 0; continue; }
            uint32_t s = (uint32_t)v->pos;
            float f = (float)(v->pos - s), al, ar, bl, br;
            fetch(v, s, &al, &ar);
            fetch(v, s + 1 < v->frames ? s + 1 : s, &bl, &br);
            L += (al + (bl - al) * f) * v->gl;
            R += (ar + (br - ar) * f) * v->gr;
            v->pos += v->step;
            for (int guard = 0; v->on && v->pos >= v->frames && guard < 64; guard++) {
                v->pos -= v->frames;
                if (v->end) v->end(v); else v->on = 0;
                if (!v->frames) v->on = 0;
            }
        }
        L = L > 1 ? 1 : L < -1 ? -1 : L;
        R = R > 1 ? 1 : R < -1 ? -1 : R;
        out[2 * k] = (int16_t)lrintf(L * 32767);
        out[2 * k + 1] = (int16_t)lrintf(R * 32767);
    }
}

/* ------------------------------------------------------------------ */
/* Events for the emulated side                                        */

enum { EV_REPLY, EV_REPLYMSG, EV_SOUNDFUNC, EV_SIGNAL };
typedef struct { int kind; uint32_t a, b; } aev_t;
#define MAXEV 1024
static aev_t evq[MAXEV];
static int evh, evt;

static void ev_push(int kind, uint32_t a, uint32_t b)     /* locked */
{
    int n = (evt + 1) % MAXEV;
    if (n == evh) return;
    evq[evt] = (aev_t){ kind, a, b };
    evt = n;
}

/* ------------------------------------------------------------------ */
/* Output                                                              */

static int started;
static FILE *wavf;
static uint64_t wav_frames;
static pthread_t thr;
static volatile int thr_run;
#ifdef HAVE_SDL
static SDL_AudioDeviceID sdl_dev;
static void sdl_cb(void *ud, Uint8 *stream, int len)
{
    (void)ud;
    LOCK();
    mix((int16_t *)stream, len / 4);
    UNLOCK();
}
#endif

static uint64_t mono_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000 + (uint64_t)ts.tv_nsec / 1000;
}

/* keeps real time without an audio device (or into a WAV file) */
static void *clock_thread(void *arg)
{
    (void)arg;
    uint64_t t0 = mono_us(), done = 0;
    int16_t buf[2 * 1024];
    while (thr_run) {
        usleep(4000);
        uint64_t due = (mono_us() - t0) * (uint64_t)out_rate / 1000000;
        while (done < due) {
            int n = due - done > 1024 ? 1024 : (int)(due - done);
            LOCK();
            mix(buf, n);
            UNLOCK();
            if (wavf) { fwrite(buf, 4, (size_t)n, wavf); wav_frames += (uint64_t)n; }
            done += (uint64_t)n;
        }
    }
    return NULL;
}

static void wav_header(FILE *f, uint32_t frames)
{
    uint32_t data = frames * 4;
    uint8_t h[44] = { 'R','I','F','F', 0,0,0,0, 'W','A','V','E', 'f','m','t',' ', 16,0,0,0, 1,0, 2,0,
                      0,0,0,0, 0,0,0,0, 4,0, 16,0, 'd','a','t','a', 0,0,0,0 };
    uint32_t riff = 36 + data, rate = (uint32_t)out_rate, bps = rate * 4;
    memcpy(h + 4, &riff, 4); memcpy(h + 24, &rate, 4); memcpy(h + 28, &bps, 4); memcpy(h + 40, &data, 4);
    fseek(f, 0, SEEK_SET);
    fwrite(h, 1, 44, f);
}

#ifdef HAVE_SDL
/* the host's sound device: the driver SDL picks first (WASAPI on Windows),
 * else each of the others in turn (a card WASAPI cannot open may play
 * with DirectSound or winmm); what failed, and the device that played,
 * go to stderr: into the log with no console (launcher.c) */
uint32_t host_audio_open(const void *want_, void *have_, int changes)
{
    const SDL_AudioSpec *want = want_;
    SDL_AudioSpec *have = have_;
    int quiet = !g_verbose && !launcher_logging();
    const char *forced = getenv("SDL_AUDIODRIVER");
    int n = forced && *forced ? 0 : SDL_GetNumAudioDrivers();
    char first[32] = "";
    for (int i = -1; i < n; i++) {
        const char *name = i < 0 ? NULL : SDL_GetAudioDriver(i);
        if (name) {
            if (!strcmp(name, "dummy") || !strcmp(name, "disk") || !strcmp(name, first)) continue;
            SDL_QuitSubSystem(SDL_INIT_AUDIO);
            SDL_SetHint(SDL_HINT_AUDIODRIVER, name);
        }
        if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
            if (!quiet && !name) fprintf(stderr, "ami68x: audio: %s\n", SDL_GetError());
            continue;
        }
        if (!name) snprintf(first, sizeof first, "%s", SDL_GetCurrentAudioDriver() ? SDL_GetCurrentAudioDriver() : "");
        SDL_AudioDeviceID d = SDL_OpenAudioDevice(NULL, 0, want, have, changes);
        const char *drv = SDL_GetCurrentAudioDriver();
        if (d) {
            if (!quiet || i >= 0) {
                const char *dev = NULL;
#if SDL_VERSION_ATLEAST(2, 24, 0)
                char *dn = NULL;
                SDL_AudioSpec ds;
                if (SDL_GetDefaultAudioInfo(&dn, &ds, 0) == 0) dev = dn;
#endif
                fprintf(stderr, "ami68x: audio: %s, %d Hz%s%s\n", drv ? drv : "?", have->freq, dev ? ", " : "", dev ? dev : "");
#if SDL_VERSION_ATLEAST(2, 24, 0)
                SDL_free(dn);
#endif
            }
            return d;
        }
        if (!quiet) fprintf(stderr, "ami68x: audio: %s: %s\n", drv ? drv : "?", SDL_GetError());
    }
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
    if (n) SDL_SetHint(SDL_HINT_AUDIODRIVER, NULL);
    fprintf(stderr, "ami68x: audio: no sound device could be opened: no sound\n");
    return 0;
}
#endif

static void audio_start(void)
{
    if (started) return;
    started = 1;
    static int registered;
    if (!registered) { registered = 1; atexit(audio_shutdown); }   /* guru exits too */
    const char *wav = getenv("AMI68X_AUDIO_WAV"), *mode = getenv("AMI68X_AUDIO");
    if (wav && *wav) {
        wavf = fopen(wav, "wb");
        if (wavf) wav_header(wavf, 0);
        else warn("AMI68X_AUDIO_WAV: cannot create %s", wav);
    }
#ifdef HAVE_SDL
    if (!wavf && !(mode && !strcmp(mode, "none"))) {
        SDL_AudioSpec want = { 0 }, have;
        want.freq = 44100; want.format = AUDIO_S16SYS; want.channels = 2; want.samples = 1024; want.callback = sdl_cb;
        sdl_dev = host_audio_open(&want, &have, SDL_AUDIO_ALLOW_FREQUENCY_CHANGE);
        if (sdl_dev) {
            out_rate = have.freq;
            SDL_PauseAudioDevice(sdl_dev, 0);
            return;
        }
    }
#else
    (void)mode;
#endif
    thr_run = 1;
    pthread_create(&thr, NULL, clock_thread, NULL);
}

void audio_shutdown(void)
{
    if (!started) return;
#ifdef HAVE_SDL
    if (sdl_dev) { SDL_CloseAudioDevice(sdl_dev); sdl_dev = 0; }
#endif
    if (thr_run) { thr_run = 0; pthread_join(thr, NULL); }
    if (wavf) {
        wav_header(wavf, (uint32_t)wav_frames);
        fclose(wavf);
        wavf = NULL;
    }
    started = 0;
}

/* ------------------------------------------------------------------ */
/* audio.device: the four Paula channels                               */

#define PAULA_CLOCK 3546895.0         /* PAL */
#define CMD_RESET 1
#define CMD_READ 2
#define CMD_WRITE 3
#define CMD_UPDATE 4
#define CMD_CLEAR 5
#define CMD_STOP 6
#define CMD_START 7
#define CMD_FLUSH 8
#define ADCMD_FREE 9
#define ADCMD_SETPREC 10
#define ADCMD_FINISH 11
#define ADCMD_PERVOL 12
#define ADCMD_LOCK 13
#define ADCMD_WAITCYCLE 14
#define ADCMD_ALLOCATE 32
#define ADIOF_PERVOL 0x10
#define ADIOF_SYNCCYCLE 0x20
#define ADIOF_WRITEMESSAGE 0x80
#define IOERR_NOCMD -3
#define IOERR_ABORTED -2
#define ADIOERR_ALLOCFAILED -11
#define IOA_ALLOCKEY 32
#define IOA_DATA 34
#define IOA_LENGTH 38
#define IOA_PERIOD 42
#define IOA_VOLUME 44
#define IOA_CYCLES 46
#define IOA_WRITEMSG 48

typedef struct pwrite {
    uint32_t io, addr, len, period, vol, cycles, flags;
    int finish;
    struct pwrite *next;
} pwrite_t;

typedef struct {
    pwrite_t *head;
    int cycles_done, stopped, allocated, prec;
    uint32_t key, period, vol;
    uint32_t wait[16];                /* ADCMD_WAITCYCLE requests */
    int nwait;
} pchan_t;

static pchan_t pch[4];
static uint32_t audio_base, ahi_base, keyseq;
static uint32_t locks[16];            /* ADCMD_LOCK requests: pending until the channel is stolen (never) */

static void paula_gain(int ch)
{
    voice_t *v = &voices[ch];
    float g = (pch[ch].vol > 64 ? 64 : pch[ch].vol) / 64.0f * 0.5f;
    int left = ch == 0 || ch == 3;
    v->gl = left ? g : 0;
    v->gr = left ? 0 : g;
    uint32_t per = pch[ch].period < 124 ? 124 : pch[ch].period;
    v->step = PAULA_CLOCK / per / out_rate;
}

static void paula_end(voice_t *v);

/* the head write starts playing (locked) */
static void paula_load(int ch)
{
    pchan_t *p = &pch[ch];
    voice_t *v = &voices[ch];
    pwrite_t *w = p->head;
    p->cycles_done = 0;
    if (!w) { v->on = 0; v->frames = 0; return; }
    if (w->flags & ADIOF_PERVOL) { p->period = w->period; p->vol = w->vol; }
    v->addr = w->addr; v->frames = w->len; v->type = T_M8;
    v->end = paula_end; v->idx = ch; v->owner = 1;
    v->paused = p->stopped;
    paula_gain(ch);
    v->on = w->len > 0;
    if (w->flags & ADIOF_WRITEMESSAGE) ev_push(EV_REPLYMSG, w->io + IOA_WRITEMSG, 0);
}

static void paula_pop(int ch, int err)
{
    pchan_t *p = &pch[ch];
    pwrite_t *w = p->head;
    if (!w) return;
    p->head = w->next;
    ev_push(EV_REPLY, w->io, (uint32_t)err);
    free(w);
    g_audio_active--;
}

static void paula_end(voice_t *v)
{
    int ch = v->idx;
    pchan_t *p = &pch[ch];
    for (int i = 0; i < p->nwait; i++) { ev_push(EV_REPLY, p->wait[i], 0); g_audio_active--; }
    p->nwait = 0;
    pwrite_t *w = p->head;
    if (!w) { v->frames = 0; return; }
    if (w->finish) { paula_pop(ch, IOERR_ABORTED); paula_load(ch); return; }
    if (w->cycles == 0) return;                    /* forever */
    if (++p->cycles_done < (int)w->cycles) return;
    paula_pop(ch, 0);
    paula_load(ch);
    if (!p->head) v->frames = 0;
}

static void paula_flush(int ch, int err)
{
    pchan_t *p = &pch[ch];
    while (p->head) paula_pop(ch, err);
    for (int i = 0; i < p->nwait; i++) { ev_push(EV_REPLY, p->wait[i], (uint32_t)err); g_audio_active--; }
    p->nwait = 0;
    voices[ch].on = 0;
    voices[ch].frames = 0;
}

static int lowest_channel(uint32_t mask)
{
    for (int c = 0; c < 4; c++) if (mask & (1u << c)) return c;
    return -1;
}

/* ADCMD_ALLOCATE, also done by OpenDevice when ioa_Length is set */
static void paula_allocate(uint32_t io)
{
    uint32_t arr = rd32(io + IOA_DATA), n = rd32(io + IOA_LENGTH);
    int prec = (int8_t)rd8(io + LN_PRI);
    wr8(io + IO_ERROR, (uint32_t)ADIOERR_ALLOCFAILED);
    for (uint32_t i = 0; i < n && arr; i++) {
        uint32_t m = rd8(arr + i) & 15;
        int ok = 1;
        for (int c = 0; c < 4; c++) if ((m & (1u << c)) && pch[c].allocated && pch[c].prec >= prec) ok = 0;
        if (!ok) continue;
        uint32_t key = ++keyseq & 0x7FFF;
        if (!key) key = ++keyseq & 0x7FFF;
        for (int c = 0; c < 4; c++)
            if (m & (1u << c)) {
                if (pch[c].allocated) paula_flush(c, IOERR_ABORTED);   /* stolen by a higher precedence */
                pch[c].allocated = 1; pch[c].prec = prec; pch[c].key = key;
            }
        wr32(io + IO_UNIT, m);
        wr16(io + IOA_ALLOCKEY, key);
        wr8(io + IO_ERROR, 0);
        return;
    }
}

static void paula_free(uint32_t mask)
{
    for (int c = 0; c < 4; c++)
        if (mask & (1u << c)) {
            paula_flush(c, IOERR_ABORTED);
            pch[c].allocated = 0; pch[c].key = 0; pch[c].stopped = 0;
        }
}

/* returns 1 if the request stays pending */
static int paula_beginio(uint32_t io)
{
    uint32_t cmd = rd16(io + IO_COMMAND), mask = rd32(io + IO_UNIT) & 15, fl = rd8(io + IO_FLAGS);
    wr8(io + IO_ERROR, 0);
    switch (cmd) {
    case ADCMD_ALLOCATE: paula_allocate(io); return 0;
    case ADCMD_FREE: paula_free(mask); return 0;
    case ADCMD_SETPREC: for (int c = 0; c < 4; c++) if (mask & (1u << c)) pch[c].prec = (int8_t)rd8(io + LN_PRI); return 0;
    case CMD_WRITE: {
        int ch = lowest_channel(mask);
        if (ch < 0) { wr8(io + IO_ERROR, (uint32_t)-10); return 0; }   /* ADIOERR_NOALLOCATION */
        pwrite_t *w = calloc(1, sizeof *w);
        w->io = io; w->addr = rd32(io + IOA_DATA); w->len = rd32(io + IOA_LENGTH);
        w->period = rd16(io + IOA_PERIOD); w->vol = rd16(io + IOA_VOLUME); w->cycles = rd16(io + IOA_CYCLES);
        w->flags = fl;
        pchan_t *p = &pch[ch];
        pwrite_t **t = &p->head;
        while (*t) t = &(*t)->next;
        *t = w;
        g_audio_active++;
        if (p->head == w) paula_load(ch);
        return 1;
    }
    case ADCMD_PERVOL:
        for (int c = 0; c < 4; c++)
            if (mask & (1u << c)) { pch[c].period = rd16(io + IOA_PERIOD); pch[c].vol = rd16(io + IOA_VOLUME); paula_gain(c); }
        return 0;
    case ADCMD_FINISH:
        for (int c = 0; c < 4; c++) {
            if (!(mask & (1u << c)) || !pch[c].head) continue;
            if (fl & ADIOF_SYNCCYCLE) pch[c].head->finish = 1;
            else { paula_pop(c, IOERR_ABORTED); paula_load(c); }
        }
        return 0;
    case ADCMD_WAITCYCLE: {
        int ch = lowest_channel(mask);
        if (ch < 0 || !pch[ch].head || pch[ch].nwait >= 16) return 0;
        pch[ch].wait[pch[ch].nwait++] = io;
        g_audio_active++;
        return 1;
    }
    case ADCMD_LOCK:
        for (int i = 0; i < 16; i++) if (!locks[i]) { locks[i] = io; return 1; }
        return 0;
    case CMD_FLUSH: for (int c = 0; c < 4; c++) if (mask & (1u << c)) paula_flush(c, IOERR_ABORTED); return 0;
    case CMD_RESET:
        for (int c = 0; c < 4; c++)
            if (mask & (1u << c)) { paula_flush(c, IOERR_ABORTED); pch[c].stopped = 0; pch[c].period = 0; pch[c].vol = 0; }
        return 0;
    case CMD_STOP: for (int c = 0; c < 4; c++) if (mask & (1u << c)) { pch[c].stopped = 1; voices[c].paused = 1; } return 0;
    case CMD_START: for (int c = 0; c < 4; c++) if (mask & (1u << c)) { pch[c].stopped = 0; voices[c].paused = 0; } return 0;
    case CMD_READ: {
        int ch = lowest_channel(mask);
        wr32(io + IO_DATA, ch >= 0 && pch[ch].head ? pch[ch].head->io : 0);
        return 0;
    }
    case CMD_UPDATE: case CMD_CLEAR: return 0;
    }
    wr8(io + IO_ERROR, (uint32_t)IOERR_NOCMD);
    return 0;
}

static int paula_abort(uint32_t io)
{
    for (int c = 0; c < 4; c++) {
        pchan_t *p = &pch[c];
        for (pwrite_t **t = &p->head; *t; t = &(*t)->next) {
            if ((*t)->io != io) continue;
            if (*t == p->head) { paula_pop(c, IOERR_ABORTED); paula_load(c); }
            else { pwrite_t *w = *t; *t = w->next; ev_push(EV_REPLY, io, (uint32_t)IOERR_ABORTED); free(w); g_audio_active--; }
            return 1;
        }
        for (int i = 0; i < p->nwait; i++)
            if (p->wait[i] == io) {
                p->wait[i] = p->wait[--p->nwait];
                ev_push(EV_REPLY, io, (uint32_t)IOERR_ABORTED);
                g_audio_active--;
                return 1;
            }
    }
    for (int i = 0; i < 16; i++)
        if (locks[i] == io) { locks[i] = 0; ev_push(EV_REPLY, io, (uint32_t)IOERR_ABORTED); return 1; }
    return 0;
}

static int paula_pending(uint32_t io)
{
    for (int c = 0; c < 4; c++) {
        for (pwrite_t *w = pch[c].head; w; w = w->next) if (w->io == io) return 1;
        for (int i = 0; i < pch[c].nwait; i++) if (pch[c].wait[i] == io) return 1;
    }
    for (int i = 0; i < 16; i++) if (locks[i] == io) return 1;
    return 0;
}

/* ------------------------------------------------------------------ */
/* ahi.device: device interface                                        */

#define AHIR_TYPE 60
#define AHIR_FREQ 64
#define AHIR_VOLUME 68
#define AHIR_POSITION 72
#define AHIR_LINK 76

typedef struct areq {
    uint32_t io, link;
    voice_t *v;                       /* NULL while waiting for the linked request */
    struct areq *next;
} areq_t;
static areq_t *areqs;

static void set_pan(voice_t *v, int32_t vol, int32_t pan, int stereo)
{
    float fv = vol / 65536.0f, fp = pan / 65536.0f;
    if (fp < 0) fp = 0;
    if (fp > 1) fp = 1;
    if (stereo) { v->gl = fv * (fp <= 0.5f ? 1 : 2 * (1 - fp)); v->gr = fv * (fp >= 0.5f ? 1 : 2 * fp); }
    else { v->gl = fv * (1 - fp); v->gr = fv * fp; }
}

static void ahireq_end(voice_t *v);

static void ahireq_start(areq_t *r, voice_t *v)
{
    uint32_t io = r->io;
    int type = (int)rd32(io + AHIR_TYPE);
    int fs = frame_size(type);
    r->v = v;
    v->owner = 2;
    v->addr = rd32(io + IO_DATA);
    v->frames = fs ? rd32(io + IO_LENGTH) / (uint32_t)fs : 0;
    v->type = type;
    v->step = (double)rd32(io + AHIR_FREQ) / out_rate;
    set_pan(v, (int32_t)rd32(io + AHIR_VOLUME), (int32_t)rd32(io + AHIR_POSITION), type == T_S8 || type == T_S16 || type == T_S32);
    v->end = ahireq_end;
    v->paused = 0;
    v->on = v->frames > 0;
}

static void ahireq_end(voice_t *v)
{
    areq_t **pp = &areqs, *r = NULL;
    for (; *pp; pp = &(*pp)->next) if ((*pp)->v == v) { r = *pp; break; }
    if (!r) { v->frames = 0; v->owner = 0; return; }
    *pp = r->next;
    ev_push(EV_REPLY, r->io, 0);
    g_audio_active--;
    uint32_t done = r->io;
    free(r);
    for (areq_t *n = areqs; n; n = n->next)
        if (!n->v && n->link == done) { double keep = v->pos; ahireq_start(n, v); v->pos = keep; return; }
    v->frames = 0;
    v->owner = 0;
}

static int ahi_beginio(uint32_t io)
{
    uint32_t cmd = rd16(io + IO_COMMAND);
    wr8(io + IO_ERROR, 0);
    switch (cmd) {
    case CMD_WRITE: {
        areq_t *r = calloc(1, sizeof *r);
        r->io = io;
        r->link = rd32(io + AHIR_LINK);
        int waiting = 0;
        for (areq_t *n = areqs; n; n = n->next) if (r->link && n->io == r->link) waiting = 1;
        r->next = areqs;
        areqs = r;
        g_audio_active++;
        wr32(io + IO_ACTUAL, rd32(io + IO_LENGTH));
        if (!waiting) {
            voice_t *v = voice_new();
            if (!v) { areqs = r->next; free(r); g_audio_active--; wr8(io + IO_ERROR, 1); return 0; }  /* AHIE_NOMEM */
            ahireq_start(r, v);
        }
        return 1;
    }
    case CMD_READ:                    /* no recording */
        wr32(io + IO_ACTUAL, 0);
        wr8(io + IO_ERROR, 6);        /* AHIE_HALFDUPLEX */
        return 0;
    case CMD_FLUSH: case CMD_RESET:
        while (areqs) {
            areq_t *r = areqs;
            areqs = r->next;
            if (r->v) { r->v->on = 0; r->v->frames = 0; r->v->owner = 0; }
            ev_push(EV_REPLY, r->io, (uint32_t)IOERR_ABORTED);
            g_audio_active--;
            free(r);
        }
        return 0;
    case CMD_STOP: case CMD_START:
        for (areq_t *r = areqs; r; r = r->next) if (r->v) r->v->paused = cmd == CMD_STOP;
        return 0;
    case CMD_UPDATE: case CMD_CLEAR: return 0;
    }
    wr8(io + IO_ERROR, (uint32_t)IOERR_NOCMD);
    return 0;
}

static int ahi_abort(uint32_t io)
{
    for (areq_t **pp = &areqs; *pp; pp = &(*pp)->next) {
        areq_t *r = *pp;
        if (r->io != io) continue;
        *pp = r->next;
        if (r->v) { r->v->on = 0; r->v->frames = 0; r->v->owner = 0; }
        ev_push(EV_REPLY, io, (uint32_t)IOERR_ABORTED);
        g_audio_active--;
        free(r);
        return 1;
    }
    return 0;
}

static int ahi_pending(uint32_t io)
{
    for (areq_t *r = areqs; r; r = r->next) if (r->io == io) return 1;
    return 0;
}

/* ------------------------------------------------------------------ */
/* Device entry points                                                 */

int audio_owns(uint32_t dev) { return dev && (dev == audio_base || dev == ahi_base); }

uint32_t audio_open(const char *name, uint32_t unit, uint32_t io)
{
    audio_start();
    if (!strcasecmp(name, "audio.device")) {
        if (!audio_base) audio_base = make_library("audio.device", 64, 40, 0);
        wr32(io + IO_DEVICE, audio_base);
        wr32(io + IO_UNIT, 0);
        wr8(io + IO_ERROR, 0);
        if (rd32(io + IOA_LENGTH)) {
            LOCK();
            paula_allocate(io);
            UNLOCK();
            if (rd8(io + IO_ERROR)) { wr32(io + IO_DEVICE, 0); return (uint32_t)(int8_t)rd8(io + IO_ERROR); }
        }
        return 0;
    }
    if (!ahi_base) ahi_base = make_library("ahi.device", 64, 6, 0);
    wr32(io + IO_DEVICE, ahi_base);
    wr32(io + IO_UNIT, unit);
    wr8(io + IO_ERROR, 0);
    return 0;
}

void audio_close(uint32_t io)
{
    uint32_t dev = rd32(io + IO_DEVICE);
    if (dev != audio_base || !dev) return;
    LOCK();
    uint32_t mask = rd32(io + IO_UNIT) & 15, key = rd16(io + IOA_ALLOCKEY);
    for (int c = 0; c < 4; c++) if ((mask & (1u << c)) && pch[c].key != key) mask &= ~(1u << c);
    paula_free(mask);
    UNLOCK();
}

int audio_pending(uint32_t io)
{
    if (!started) return 0;
    LOCK();
    int r = paula_pending(io) || ahi_pending(io);
    UNLOCK();
    return r;
}

/* returns 1 if the request is pending (IOF_QUICK cleared) */
int audio_beginio(uint32_t io)
{
    uint32_t dev = rd32(io + IO_DEVICE);
    LOCK();
    int pend = dev == audio_base ? paula_beginio(io) : ahi_beginio(io);
    UNLOCK();
    if (pend) {
        wr8(io + IO_FLAGS, rd8(io + IO_FLAGS) & ~1u);
        wr8(io + LN_TYPE, NT_MESSAGE);
    }
    if (g_audio_poll) g_audio_poll();             /* flushed requests reply now */
    return pend;
}

int audio_abort(uint32_t io)
{
    if (!started) return 0;
    LOCK();
    int r = paula_abort(io) || ahi_abort(io);
    UNLOCK();
    if (r && g_audio_poll) g_audio_poll();
    return r;
}

NATIVE(au_BeginIO)
{
    uint32_t io = A(1);
    int quick = rd8(io + IO_FLAGS) & 1;
    if (!audio_beginio(io) && !quick) exec_reply_msg(io);
    return 0;
}

NATIVE(au_AbortIO) { audio_abort(A(1)); D(0) = 0; return 0; }

/* ------------------------------------------------------------------ */
/* AHI library functions                                               */

#define AHI_TB 0x80000000u
#define AHIA_AudioID (AHI_TB + 1)
#define AHIA_MixFreq (AHI_TB + 2)
#define AHIA_Channels (AHI_TB + 3)
#define AHIA_Sounds (AHI_TB + 4)
#define AHIA_SoundFunc (AHI_TB + 5)
#define AHIA_PlayerFunc (AHI_TB + 6)
#define AHIA_PlayerFreq (AHI_TB + 7)
#define AHIA_UserData (AHI_TB + 11)
#define AHIP_BeginChannel (AHI_TB + 40)
#define AHIP_EndChannel (AHI_TB + 41)
#define AHIP_Freq (AHI_TB + 50)
#define AHIP_Vol (AHI_TB + 51)
#define AHIP_Pan (AHI_TB + 52)
#define AHIP_Sound (AHI_TB + 53)
#define AHIP_Offset (AHI_TB + 54)
#define AHIP_Length (AHI_TB + 55)
#define AHIP_LoopFreq (AHI_TB + 60)
#define AHIP_LoopVol (AHI_TB + 61)
#define AHIP_LoopPan (AHI_TB + 62)
#define AHIP_LoopSound (AHI_TB + 63)
#define AHIP_LoopOffset (AHI_TB + 64)
#define AHIP_LoopLength (AHI_TB + 65)
#define AHIC_Play (AHI_TB + 80)
#define AHIC_MixFreq_Query (AHI_TB + 84)
#define AHIDB_AudioID (AHI_TB + 100)
#define AHI_TBR 0x80008000u              /* AHI_TagBaseR: tags whose data is a string */
#define AHIDB_Driver (AHI_TBR + 101)
#define AHIDB_Volume (AHI_TB + 103)
#define AHIDB_Panning (AHI_TB + 104)
#define AHIDB_Stereo (AHI_TB + 105)
#define AHIDB_HiFi (AHI_TB + 106)
#define AHIDB_PingPong (AHI_TB + 107)
#define AHIDB_Name (AHI_TBR + 109)
#define AHIDB_Bits (AHI_TB + 110)
#define AHIDB_MaxChannels (AHI_TB + 111)
#define AHIDB_MinMixFreq (AHI_TB + 112)
#define AHIDB_MaxMixFreq (AHI_TB + 113)
#define AHIDB_Record (AHI_TB + 114)
#define AHIDB_Frequencies (AHI_TB + 115)
#define AHIDB_FrequencyArg (AHI_TB + 116)
#define AHIDB_Frequency (AHI_TB + 117)
#define AHIDB_Author (AHI_TBR + 118)
#define AHIDB_Copyright (AHI_TBR + 119)
#define AHIDB_Version (AHI_TBR + 120)
#define AHIDB_Annotation (AHI_TBR + 121)
#define AHIDB_BufferLen (AHI_TB + 122)
#define AHIDB_IndexArg (AHI_TB + 123)
#define AHIDB_Index (AHI_TB + 124)
#define AHIDB_Realtime (AHI_TB + 125)
#define AHIDB_MaxPlaySamples (AHI_TB + 126)
#define AHIDB_FullDuplex (AHI_TB + 129)
#define AHISF_IMM 1
#define AHI_NOSOUND 0xFFFF
#define AHI_MODE_ID 0x00330001u       /* the one audio mode */
#define AHI_INVALID_ID 0xFFFFFFFFu

typedef struct {
    voice_t *v;
    int sound;
    uint32_t off, len;
    uint32_t freq;
    int32_t vol, pan;
    int nsound;                       /* pending (non-AHISF_IMM) changes, -1 = none, -2 = stop */
    uint32_t noff, nlen;
    int has_nfreq, has_nvol;
    uint32_t nfreq;
    int32_t nvol, npan;
} ahich_t;

typedef struct {
    uint32_t guest, msg;
    int nch, nsnd, playing;
    uint32_t mixfreq, soundfunc, playerfunc;
    double playerfreq;
    uint64_t t0, ticks;
    struct { uint32_t type, addr, frames; int loaded; } *snd;
    ahich_t *ch;
} actrl_t;

#define MAXCTRL 8
static actrl_t *ctrls[MAXCTRL];

static actrl_t *ctrl_of(uint32_t g)
{
    for (int i = 0; i < MAXCTRL; i++) if (ctrls[i] && ctrls[i]->guest == g) return ctrls[i];
    return NULL;
}

static uint32_t tagval(uint32_t tags, uint32_t tag, uint32_t def)
{
    for (int guard = 0; tags && guard < 256; guard++) {
        uint32_t t = rd32(tags), v = rd32(tags + 4);
        if (t == 0) break;
        if (t == 1) { tags += 8; continue; }
        if (t == 2) { tags = v; continue; }
        if (t == 3) { tags += 8 * (v + 1); continue; }
        if (t == tag) return v;
        tags += 8;
    }
    return def;
}

static void ahich_end(voice_t *v);

/* apply the channel's current sound/frequency/volume to its voice (locked) */
static void ahich_apply(actrl_t *a, int c)
{
    ahich_t *h = &a->ch[c];
    voice_t *v = h->v;
    if (!v) return;
    if (h->sound < 0 || h->sound >= a->nsnd || !a->snd[h->sound].loaded) { v->frames = 0; v->on = 0; return; }
    int type = (int)a->snd[h->sound].type, fs = frame_size(type);
    uint32_t total = a->snd[h->sound].frames;
    uint32_t off = h->off < total ? h->off : 0;
    uint32_t len = h->len && h->len <= total - off ? h->len : total - off;
    v->addr = a->snd[h->sound].addr + off * (uint32_t)fs;
    v->frames = len;
    v->type = type;
    v->step = (double)h->freq / out_rate;
    set_pan(v, h->vol, h->pan, type == T_S8 || type == T_S16 || type == T_S32);
    v->paused = !a->playing || !h->freq;
    v->end = ahich_end;
    v->on = len > 0;
}

static void ahich_end(voice_t *v)
{
    actrl_t *a = ctrls[v->owner - 16];
    if (!a) { v->frames = 0; return; }
    int c = v->idx;
    ahich_t *h = &a->ch[c];
    if (h->nsound == -2) { h->sound = AHI_NOSOUND; h->nsound = -1; }
    else if (h->nsound >= 0) { h->sound = h->nsound; h->off = h->noff; h->len = h->nlen; h->nsound = -1; }
    if (h->has_nfreq) { h->freq = h->nfreq; h->has_nfreq = 0; }
    if (h->has_nvol) { h->vol = h->nvol; h->pan = h->npan; h->has_nvol = 0; }
    ahich_apply(a, c);
    if (a->soundfunc) ev_push(EV_SOUNDFUNC, a->guest, (uint32_t)c);
}

NATIVE(ahi_AllocAudioA)
{
    uint32_t tags = A(1);
    int slot = -1;
    for (int i = 0; i < MAXCTRL; i++) if (!ctrls[i]) { slot = i; break; }
    int nch = (int)tagval(tags, AHIA_Channels, 1), nsnd = (int)tagval(tags, AHIA_Sounds, 1);
    D(0) = 0;
    if (slot < 0 || nch < 1 || nch > 32 || nsnd < 1 || nsnd > 4096) return 0;
    audio_start();
    actrl_t *a = calloc(1, sizeof *a);
    a->guest = mem_alloc(64, MEMF_PUBLIC | MEMF_CLEAR);
    a->msg = mem_alloc(8, MEMF_PUBLIC | MEMF_CLEAR);
    wr32(a->guest, tagval(tags, AHIA_UserData, 0));          /* ahiac_UserData */
    a->nch = nch; a->nsnd = nsnd;
    a->mixfreq = tagval(tags, AHIA_MixFreq, 44100);
    if (!a->mixfreq) a->mixfreq = 44100;
    a->soundfunc = tagval(tags, AHIA_SoundFunc, 0);
    a->playerfunc = tagval(tags, AHIA_PlayerFunc, 0);
    uint32_t pf = tagval(tags, AHIA_PlayerFreq, 50u << 16);
    a->playerfreq = pf >= 0x10000 ? pf / 65536.0 : (double)pf;
    a->snd = calloc((size_t)nsnd, sizeof *a->snd);
    a->ch = calloc((size_t)nch, sizeof *a->ch);
    LOCK();
    for (int c = 0; c < nch; c++) {
        a->ch[c].sound = AHI_NOSOUND;
        a->ch[c].nsound = -1;
        a->ch[c].vol = 0x10000; a->ch[c].pan = 0x8000;
        voice_t *v = voice_new();
        if (v) { v->owner = 16 + slot; v->idx = c; v->end = ahich_end; }
        a->ch[c].v = v;
    }
    ctrls[slot] = a;
    UNLOCK();
    D(0) = a->guest;
    return 0;
}

static void ctrl_free(actrl_t *a)
{
    for (int i = 0; i < MAXCTRL; i++) if (ctrls[i] == a) ctrls[i] = NULL;
    for (int c = 0; c < a->nch; c++) if (a->ch[c].v) { a->ch[c].v->on = 0; a->ch[c].v->owner = 0; a->ch[c].v->frames = 0; }
    if (a->playing) g_audio_active--;
}

NATIVE(ahi_FreeAudio)
{
    actrl_t *a = ctrl_of(A(2));
    if (!a) { D(0) = 0; return 0; }
    LOCK();
    ctrl_free(a);
    UNLOCK();
    mem_free(a->guest, 64);
    mem_free(a->msg, 8);
    free(a->snd);
    free(a->ch);
    free(a);
    D(0) = 0;
    return 0;
}

NATIVE(ahi_ControlAudioA)
{
    actrl_t *a = ctrl_of(A(2));
    uint32_t tags = A(1);
    D(0) = 0;
    if (!a) return 0;
    for (int guard = 0; tags && guard < 64; guard++) {
        uint32_t t = rd32(tags), v = rd32(tags + 4);
        if (t == 0) break;
        if (t == 2) { tags = v; continue; }
        tags += 8;
        if (t == AHIC_Play) {
            LOCK();
            if (v && !a->playing) { a->playing = 1; a->t0 = mono_us(); a->ticks = 0; g_audio_active++; }
            else if (!v && a->playing) { a->playing = 0; g_audio_active--; }
            for (int c = 0; c < a->nch; c++) if (a->ch[c].v) a->ch[c].v->paused = !a->playing || !a->ch[c].freq;
            UNLOCK();
        } else if (t == AHIC_MixFreq_Query && v) wr32(v, a->mixfreq);
    }
    return 0;
}

static void set_sound(actrl_t *a, int c, uint32_t sound, uint32_t off, int32_t len, int imm)
{
    ahich_t *h = &a->ch[c];
    uint32_t l = len < 0 ? (uint32_t)-len : (uint32_t)len;    /* backwards play: forwards */
    if (imm) {
        h->sound = (int)sound; h->off = off; h->len = l; h->nsound = -1;
        if (h->v) { h->v->pos = 0; ahich_apply(a, c); }
        if (a->soundfunc && sound != AHI_NOSOUND) ev_push(EV_SOUNDFUNC, a->guest, (uint32_t)c);
    } else if (sound == AHI_NOSOUND) h->nsound = -2;
    else { h->nsound = (int)sound; h->noff = off; h->nlen = l; }
    if (!imm && h->sound == AHI_NOSOUND && sound != AHI_NOSOUND) {   /* nothing playing: start now */
        h->sound = (int)sound; h->off = off; h->len = l; h->nsound = -1;
        if (h->v) { h->v->pos = 0; ahich_apply(a, c); }
    }
}

static void set_freq(actrl_t *a, int c, uint32_t f, int imm)
{
    ahich_t *h = &a->ch[c];
    if (imm || h->sound == AHI_NOSOUND) { h->freq = f; if (h->v) { h->v->step = (double)f / out_rate; h->v->paused = !a->playing || !f; } }
    else { h->nfreq = f; h->has_nfreq = 1; }
}

static void set_vol(actrl_t *a, int c, int32_t vol, int32_t pan, int imm)
{
    ahich_t *h = &a->ch[c];
    if (imm || h->sound == AHI_NOSOUND) {
        h->vol = vol; h->pan = pan;
        if (h->v && h->sound != AHI_NOSOUND && h->sound < a->nsnd) {
            int t = (int)a->snd[h->sound].type;
            set_pan(h->v, vol, pan, t == T_S8 || t == T_S16 || t == T_S32);
        }
    } else { h->nvol = vol; h->npan = pan; h->has_nvol = 1; }
}

NATIVE(ahi_SetSound)
{
    actrl_t *a = ctrl_of(A(2));
    int cn = (int)(D(0) & 0xFFFF);
    if (a && cn < a->nch) { LOCK(); set_sound(a, cn, D(1) & 0xFFFF, D(2), (int32_t)D(3), D(4) & AHISF_IMM); UNLOCK(); }
    return 0;
}

NATIVE(ahi_SetFreq)
{
    actrl_t *a = ctrl_of(A(2));
    int cn = (int)(D(0) & 0xFFFF);
    if (a && cn < a->nch) { LOCK(); set_freq(a, cn, D(1), D(2) & AHISF_IMM); UNLOCK(); }
    return 0;
}

NATIVE(ahi_SetVol)
{
    actrl_t *a = ctrl_of(A(2));
    int cn = (int)(D(0) & 0xFFFF);
    if (a && cn < a->nch) { LOCK(); set_vol(a, cn, (int32_t)D(1), (int32_t)D(2), D(3) & AHISF_IMM); UNLOCK(); }
    return 0;
}

NATIVE(ahi_PlayA)
{
    actrl_t *a = ctrl_of(A(2));
    uint32_t tags = A(1);
    if (!a) return 0;
    int cn = 0;
    uint32_t snd = AHI_NOSOUND, off = 0, len = 0, lsnd = AHI_NOSOUND, loff = 0, llen = 0;
    int has_snd = 0, has_lsnd = 0, has_f = 0, has_lf = 0, has_v = 0, has_lv = 0;
    uint32_t f = 0, lf = 0;
    int32_t vol = 0x10000, pan = 0x8000, lvol = 0x10000, lpan = 0x8000;
    LOCK();
    for (int guard = 0; tags && guard < 512; guard++) {
        uint32_t t = rd32(tags), v = rd32(tags + 4);
        if (t == 0) break;
        if (t == 2) { tags = v; continue; }
        tags += 8;
        switch (t) {
        case AHIP_BeginChannel: cn = (int)v; has_snd = has_lsnd = has_f = has_lf = has_v = has_lv = 0; off = len = loff = llen = 0; break;
        case AHIP_Freq: f = v; has_f = 1; break;
        case AHIP_Vol: vol = (int32_t)v; has_v = 1; break;
        case AHIP_Pan: pan = (int32_t)v; has_v = 1; break;
        case AHIP_Sound: snd = v; has_snd = 1; break;
        case AHIP_Offset: off = v; break;
        case AHIP_Length: len = v; break;
        case AHIP_LoopFreq: lf = v; has_lf = 1; break;
        case AHIP_LoopVol: lvol = (int32_t)v; has_lv = 1; break;
        case AHIP_LoopPan: lpan = (int32_t)v; has_lv = 1; break;
        case AHIP_LoopSound: lsnd = v; has_lsnd = 1; break;
        case AHIP_LoopOffset: loff = v; break;
        case AHIP_LoopLength: llen = v; break;
        case AHIP_EndChannel:
            if (cn >= 0 && cn < a->nch) {
                if (has_f) set_freq(a, cn, f, 1);
                if (has_v) set_vol(a, cn, vol, pan, 1);
                if (has_snd) set_sound(a, cn, snd, off, (int32_t)len, 1);
                if (has_lf) set_freq(a, cn, lf, 0);
                if (has_lv) set_vol(a, cn, lvol, lpan, 0);
                if (has_lsnd) set_sound(a, cn, lsnd, loff, (int32_t)llen, 0);
            }
            break;
        }
    }
    UNLOCK();
    return 0;
}

NATIVE(ahi_LoadSound)
{
    actrl_t *a = ctrl_of(A(2));
    uint32_t n = D(0) & 0xFFFF, type = D(1), info = A(0);
    D(0) = 5;                                      /* AHIE_UNKNOWN */
    if (!a || n >= (uint32_t)a->nsnd) return 0;
    if (type > 1) { D(0) = 2; return 0; }          /* AHIE_BADSOUNDTYPE: no AHIST_INPUT */
    uint32_t st = rd32(info), fs = (uint32_t)frame_size((int)st);
    if (!fs) { D(0) = 3; return 0; }               /* AHIE_BADSAMPLETYPE */
    LOCK();
    a->snd[n].type = st; a->snd[n].addr = rd32(info + 4); a->snd[n].frames = rd32(info + 8); a->snd[n].loaded = 1;
    UNLOCK();
    D(0) = 0;
    return 0;
}

NATIVE(ahi_UnloadSound)
{
    actrl_t *a = ctrl_of(A(2));
    uint32_t n = D(0) & 0xFFFF;
    if (a && n < (uint32_t)a->nsnd) { LOCK(); a->snd[n].loaded = 0; UNLOCK(); }
    return 0;
}

NATIVE(ahi_SetEffect) { D(0) = 0; return 0; }
NATIVE(ahi_KillAudio) { return 0; }

NATIVE(ahi_NextAudioID) { D(0) = D(0) == AHI_INVALID_ID || D(0) == 0 ? AHI_MODE_ID : AHI_INVALID_ID; return 0; }
NATIVE(ahi_BestAudioIDA) { D(0) = AHI_MODE_ID; return 0; }
NATIVE(ahi_SampleFrameSize) { D(0) = (uint32_t)frame_size((int)D(0)); return 0; }

static const uint32_t ahi_freqs[] = { 8000, 11025, 16000, 22050, 32000, 44100, 48000 };
#define NFREQ 7

NATIVE(ahi_GetAudioAttrsA)
{
    actrl_t *a = ctrl_of(A(2));
    uint32_t tags = A(1), buflen = tagval(tags, AHIDB_BufferLen, 0), fa = tagval(tags, AHIDB_FrequencyArg, 0);
    uint32_t ia = tagval(tags, AHIDB_IndexArg, 44100);
    uint32_t id = D(0);
    D(0) = 0;
    if (!a && id != AHI_MODE_ID && id != 0) return 0;          /* 0: AHI_DEFAULT_ID */
    for (int guard = 0; tags && guard < 64; guard++) {
        uint32_t t = rd32(tags), p = rd32(tags + 4);
        if (t == 0) break;
        if (t == 2) { tags = p; continue; }
        tags += 8;
        const char *s = NULL;
        uint32_t v = 0;
        int isnum = 1;
        switch (t) {
        case AHIDB_AudioID: v = AHI_MODE_ID; break;
        case AHIDB_Volume: case AHIDB_Panning: case AHIDB_Stereo: case AHIDB_HiFi: case AHIDB_PingPong: case AHIDB_Realtime: v = 1; break;
        case AHIDB_Record: case AHIDB_FullDuplex: v = 0; break;
        case AHIDB_Bits: v = 16; break;
        case AHIDB_MaxChannels: v = 32; break;
        case AHIDB_MinMixFreq: v = ahi_freqs[0]; break;
        case AHIDB_MaxMixFreq: v = ahi_freqs[NFREQ - 1]; break;
        case AHIDB_Frequencies: v = NFREQ; break;
        case AHIDB_Frequency: v = fa < NFREQ ? ahi_freqs[fa] : 0; break;
        case AHIDB_Index: { v = 0; for (int i = 0; i < NFREQ; i++) if (ahi_freqs[i] <= ia) v = (uint32_t)i; break; }
        case AHIDB_MaxPlaySamples: v = 1024; break;
        case AHIDB_Version: s = "ami68x 1.0"; isnum = 0; break;
        case AHIDB_Name: s = "ami68x: host audio, stereo, 16 bit"; isnum = 0; break;
        case AHIDB_Driver: s = "ami68x"; isnum = 0; break;
        case AHIDB_Author: s = "ami68x"; isnum = 0; break;
        case AHIDB_Copyright: s = "free"; isnum = 0; break;
        case AHIDB_Annotation: s = "mixed by the host"; isnum = 0; break;
        default: continue;
        }
        if (!p) continue;
        if (isnum) wr32(p, v);
        else if (buflen) guest_strncpy(p, s, buflen);
    }
    D(0) = 1;
    return 0;
}

/* struct AHIAudioModeRequester: AudioID, MixFreq, then the window box */
NATIVE(ahi_AllocAudioRequestA)
{
    uint32_t r = mem_alloc(32, MEMF_PUBLIC | MEMF_CLEAR);
    if (r) { wr32(r, AHI_MODE_ID); wr32(r + 4, 44100); }
    D(0) = r;
    return 0;
}

NATIVE(ahi_AudioRequestA)
{
    uint32_t r = A(0);
    if (r) { wr32(r, AHI_MODE_ID); wr32(r + 4, 44100); }
    D(0) = r != 0;
    return 0;
}

NATIVE(ahi_FreeAudioRequest) { if (A(0)) mem_free(A(0), 32); return 0; }

/* ------------------------------------------------------------------ */
/* One-shot samples (sound datatype)                                   */

typedef struct { voice_t *v; uint32_t task, sigmask; int cycles; } shot_t;
#define MAXSHOT 16
static shot_t shots[MAXSHOT];

static void shot_end(voice_t *v)
{
    shot_t *s = &shots[v->idx];
    if (s->cycles == 0 || --s->cycles > 0) return;   /* 0: loop until stopped */
    if (s->task && s->sigmask) ev_push(EV_SIGNAL, s->task, s->sigmask);
    v->frames = 0; v->owner = 0;
    s->v = NULL;
    g_audio_active--;
}

int audio_play(uint32_t addr, uint32_t frames, int type, uint32_t freq, int32_t vol, int32_t pan, int cycles,
               uint32_t task, uint32_t sigmask)
{
    audio_start();
    LOCK();
    int slot = -1;
    for (int i = 0; i < MAXSHOT; i++) if (!shots[i].v) { slot = i; break; }
    voice_t *v = slot >= 0 ? voice_new() : NULL;
    if (!v) { UNLOCK(); return -1; }
    shots[slot] = (shot_t){ v, task, sigmask, cycles };
    v->owner = 3; v->idx = slot;
    v->addr = addr; v->frames = frames; v->type = type;
    v->step = (double)freq / out_rate;
    set_pan(v, vol, pan, type == T_S8 || type == T_S16 || type == T_S32);
    v->end = shot_end;
    v->on = frames > 0;
    g_audio_active++;
    UNLOCK();
    return slot;
}

void audio_stop(int h)
{
    if (h < 0 || h >= MAXSHOT) return;
    LOCK();
    shot_t *s = &shots[h];
    if (s->v) { s->v->on = 0; s->v->frames = 0; s->v->owner = 0; s->v = NULL; g_audio_active--; }
    UNLOCK();
}

int audio_playing(int h)
{
    if (h < 0 || h >= MAXSHOT) return 0;
    LOCK();
    int r = shots[h].v != NULL;
    UNLOCK();
    return r;
}

/* ------------------------------------------------------------------ */
/* The emulated side: replies and hooks                                */

static void call_hook(uint32_t hook, uint32_t obj, uint32_t msg)
{
    uint32_t entry = rd32(hook + 8);
    if (!entry) return;
    cpu_t *c = &g_cpu;
    uint32_t sd[8], sa[8];
    memcpy(sd, c->d, sizeof sd);
    memcpy(sa, c->a, sizeof sa);
    c->a[0] = hook; c->a[2] = obj; c->a[1] = msg;
    cpu_call(c, entry);
    memcpy(c->d, sd, sizeof sd);
    memcpy(c->a, sa, sizeof sa);
}

static void audio_poll(void)
{
    static int busy;
    if (busy || !started) return;
    busy = 1;
    for (;;) {
        LOCK();
        if (evh == evt) { UNLOCK(); break; }
        aev_t e = evq[evh];
        evh = (evh + 1) % MAXEV;
        UNLOCK();
        switch (e.kind) {
        case EV_REPLY:
            wr8(e.a + IO_ERROR, e.b);
            if (rd32(e.a + MN_REPLYPORT)) exec_reply_msg(e.a);
            else wr8(e.a + LN_TYPE, NT_REPLYMSG);
            break;
        case EV_REPLYMSG:
            if (rd32(e.a + MN_REPLYPORT)) exec_reply_msg(e.a);
            break;
        case EV_SIGNAL: exec_signal(e.a, e.b); break;
        case EV_SOUNDFUNC: {
            actrl_t *a = ctrl_of(e.a);
            if (a && a->soundfunc) { wr16(a->msg, e.b); call_hook(a->soundfunc, a->guest, a->msg); }
            break;
        }
        }
    }
    /* player hooks at their frequency */
    uint64_t now = mono_us();
    for (int i = 0; i < MAXCTRL; i++) {
        actrl_t *a = ctrls[i];
        if (!a || !a->playing || !a->playerfunc || a->playerfreq <= 0) continue;
        uint64_t due = (uint64_t)((double)(now - a->t0) * a->playerfreq / 1e6);
        if (due > a->ticks + 8) a->ticks = due - 8;    /* the program was busy: don't race */
        while (a->ticks < due && ctrls[i] == a && a->playing) {
            a->ticks++;
            call_hook(a->playerfunc, a->guest, 0);
        }
    }
    busy = 0;
}

static const native_def_t audio_natives[] = {
    { "BeginIO", au_BeginIO }, { "AbortIO", au_AbortIO }, { 0, 0 }
};

static const native_def_t ahi_natives[] = {
    { "BeginIO", au_BeginIO }, { "AbortIO", au_AbortIO },
    { "AHI_AllocAudioA", ahi_AllocAudioA }, { "AHI_FreeAudio", ahi_FreeAudio }, { "AHI_KillAudio", ahi_KillAudio },
    { "AHI_ControlAudioA", ahi_ControlAudioA }, { "AHI_SetVol", ahi_SetVol }, { "AHI_SetFreq", ahi_SetFreq },
    { "AHI_SetSound", ahi_SetSound }, { "AHI_SetEffect", ahi_SetEffect }, { "AHI_LoadSound", ahi_LoadSound },
    { "AHI_UnloadSound", ahi_UnloadSound }, { "AHI_NextAudioID", ahi_NextAudioID },
    { "AHI_GetAudioAttrsA", ahi_GetAudioAttrsA }, { "AHI_BestAudioIDA", ahi_BestAudioIDA },
    { "AHI_AllocAudioRequestA", ahi_AllocAudioRequestA }, { "AHI_AudioRequestA", ahi_AudioRequestA },
    { "AHI_FreeAudioRequest", ahi_FreeAudioRequest }, { "AHI_PlayA", ahi_PlayA },
    { "AHI_SampleFrameSize", ahi_SampleFrameSize },
    { 0, 0 }
};

void audio_init(void)
{
    hle_register("audio.device", audio_natives);
    hle_register("ahi.device", ahi_natives);
    g_audio_poll = audio_poll;
}
