/* The HD filter: a picture four times bigger, its edges rebuilt.
 *
 * Each pixel becomes 4 x 4. For each of its four corners the pixels around
 * decide whether an edge passes across that corner: the colour differences
 * along the two diagonals through it are weighed, and when the edge runs
 * along one diagonal more than across it, the corner is cut by a line and
 * the part beyond takes the neighbour's colour. The line is at 45 degrees,
 * or flatter (2:1) or steeper (1:2) when the next pixels along it agree, so
 * stairs become straight slopes and curves round. The cut is antialiased:
 * a sub-pixel the line crosses takes a share of both colours. Colours are
 * compared by brightness first, then hue (a weighted YUV difference), so a
 * shadow of one colour is not taken for an edge.
 *
 * Before that, as for the super filter, the dithering melts: a pixel of a
 * checkerboard or of alternate lines or columns takes half its neighbours'
 * colour. The edge tests look at the game's own colours.
 *
 * Written for ami68x; the idea of weighing the two diagonals is the one
 * the xBR family of filters describes. */
#include "hd_scale.h"
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

static inline uint32_t mix2(uint32_t a, uint32_t b)
{
    return ((a & 0xFEFEFE) >> 1) + ((b & 0xFEFEFE) >> 1) + (a & b & 0x010101);
}

/* a + (b - a) * k / 256 per channel */
static inline uint32_t blend(uint32_t a, uint32_t b, int k)
{
    if (k <= 0) return a;
    if (k >= 256) return b;
    uint32_t rb = ((a & 0xFF00FF) * (uint32_t)(256 - k) + (b & 0xFF00FF) * (uint32_t)k) >> 8;
    uint32_t g = ((a & 0x00FF00) * (uint32_t)(256 - k) + (b & 0x00FF00) * (uint32_t)k) >> 8;
    return (rb & 0xFF00FF) | (g & 0x00FF00);
}

/* the colour's YUV, packed: Y 0..255 at bits 0-9, U and V +512 */
static inline uint32_t yuv(uint32_t c)
{
    int r = (int)(c >> 16 & 255), g = (int)(c >> 8 & 255), b = (int)(c & 255);
    int y = (r * 77 + g * 150 + b * 29) >> 8;
    int u = ((b - y) * 144 >> 8) + 512, v = ((r - y) * 230 >> 8) + 512;
    return (uint32_t)y | (uint32_t)u << 10 | (uint32_t)v << 20;
}

static inline int dist(uint32_t a, uint32_t b)
{
    int dy = abs((int)(a & 1023) - (int)(b & 1023));
    int du = abs((int)(a >> 10 & 1023) - (int)(b >> 10 & 1023));
    int dv = abs((int)(a >> 20 & 1023) - (int)(b >> 20 & 1023));
    return dy * 48 + du * 7 + dv * 6;
}

/* the share (0..256) of each of the 16 sub-pixels beyond the line, for the
 * bottom right corner: [0] 45 degrees, [1] flat, [2] steep, [3] both */
static uint16_t cov[4][16];
static int cov_done;

static void cov_make(void)
{
    for (int k = 0; k < 4; k++)
        for (int s = 0; s < 16; s++) {
            int n = 0;
            for (int sy = 0; sy < 4; sy++)            /* 4 x 4 samples in each sub-pixel */
                for (int sx = 0; sx < 4; sx++) {
                    double u = ((s & 3) + (sx + 0.5) / 4) / 4, v = ((s >> 2) + (sy + 0.5) / 4) / 4;
                    int in = 0;
                    if (k == 0) in = u + v > 1.5;
                    if (k == 1 || k == 3) in |= v + u / 2 > 1.25;
                    if (k == 2 || k == 3) in |= u + v / 2 > 1.25;
                    if (k == 3) in |= u + v > 1.5;
                    n += in;
                }
            cov[k][s] = (uint16_t)(n * 16);
        }
    cov_done = 1;
}

/* the sub-pixel index (in the bottom right orientation) of output
 * sub-pixel (x, y) for corner r: 0 bottom right, 1 bottom left, 2 top left,
 * 3 top right */
static inline int rot_sub(int r, int x, int y)
{
    switch (r) {
    case 0: return y * 4 + x;
    case 1: return y * 4 + (3 - x);
    case 2: return (3 - y) * 4 + (3 - x);
    default: return (3 - y) * 4 + x;
    }
}

/* the corners of rows y0..y1: each row reads only the melted picture and
 * the YUV, so bands of rows go to different cores */
static void hd_rows(const uint32_t *m, const uint32_t *p, int w, int h, uint32_t *o, int y0, int y1)
{
    /* the neighbours, turned for each corner: (dx, dy) in the bottom right
     * orientation becomes (dx, dy), (-dx, dy), (-dx, -dy), (dx, -dy) */
    static const int sx[4] = { 1, -1, -1, 1 }, sy[4] = { 1, 1, -1, -1 };
    int W = w * 4;
    for (int y = y0; y < y1; y++) {
        for (int x = 0; x < w; x++) {
            uint32_t sub[16];
            uint32_t e = m[(size_t)y * w + x];
            for (int i = 0; i < 16; i++) sub[i] = e;
            for (int r = 0; r < 4; r++) {
#define P(dx, dy) p[(size_t)(y + sy[r] * (dy) < 0 ? 0 : y + sy[r] * (dy) >= h ? h - 1 : y + sy[r] * (dy)) * w \
                    + (x + sx[r] * (dx) < 0 ? 0 : x + sx[r] * (dx) >= w ? w - 1 : x + sx[r] * (dx))]
                /* the 3 x 3 around E and the ones beyond, as the bottom right sees them:
                 *        B1      C1?
                 *    A   B   C
                 *    D   E   F   F4
                 *    G   H   I   I4
                 *        H5  I5          */
                uint32_t E = P(0, 0), F = P(1, 0), H = P(0, 1), I = P(1, 1);
                if (E == F || E == H) continue;
                uint32_t B = P(0, -1), C = P(1, -1), D = P(-1, 0), G = P(-1, 1);
                uint32_t F4 = P(2, 0), I4 = P(2, 1), H5 = P(0, 2), I5 = P(1, 2);
                int along = dist(E, C) + dist(E, G) + dist(I, H5) + dist(I, F4) + 4 * dist(H, F);
                int across = dist(H, D) + dist(H, I5) + dist(F, I4) + dist(F, B) + 4 * dist(E, I);
                if (along >= across) continue;
                int kind = 0;
                int ke = dist(F, G), ki = dist(H, C);
                int flat = 2 * ke <= ki && E != G && D != G;
                int steep = ke >= 2 * ki && E != C && B != C;
                if (flat && steep) kind = 3;
                else if (flat) kind = 1;
                else if (steep) kind = 2;
                /* the colour beyond: of the two neighbours, the nearer to E */
                int fy = y + sy[r], fx = x + sx[r];
                fy = fy < 0 ? 0 : fy >= h ? h - 1 : fy;
                fx = fx < 0 ? 0 : fx >= w ? w - 1 : fx;
                uint32_t nc = dist(E, F) <= dist(E, H) ? m[(size_t)y * w + fx] : m[(size_t)fy * w + x];
                for (int sy2 = 0; sy2 < 4; sy2++)
                    for (int sx2 = 0; sx2 < 4; sx2++) {
                        int k = cov[kind][rot_sub(r, sx2, sy2)];
                        if (k) sub[sy2 * 4 + sx2] = blend(sub[sy2 * 4 + sx2], nc, k);
                    }
#undef P
            }
            uint32_t *q = o + (size_t)y * 4 * W + (size_t)x * 4;
            for (int sy2 = 0; sy2 < 4; sy2++) memcpy(q + (size_t)sy2 * W, sub + sy2 * 4, 16);
        }
    }
}

/* the workers: the picture's rows in bands, one a core (at most 8); the
 * caller does the first band and waits for the others. Up to now the HD
 * filter took the emulation's own core, and on a slow PC the game, its
 * sound with it, fell behind */
#ifndef HD_NOTHREADS
#include <pthread.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif
#define HD_MAXT 8
static pthread_mutex_t hmx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t hgo = PTHREAD_COND_INITIALIZER, hdone = PTHREAD_COND_INITIALIZER;
static int nthreads = -1, pending;
static unsigned gen;
static struct { const uint32_t *m, *p; int w, h, ya, yb; uint32_t *o; } job;

static void band(int k, int *y0, int *y1)
{
    *y0 = job.ya + (job.yb - job.ya) * k / nthreads;
    *y1 = job.ya + (job.yb - job.ya) * (k + 1) / nthreads;
}

static void *worker(void *arg)
{
    int k = (int)(intptr_t)arg;
    unsigned seen = 0;
    for (;;) {
        pthread_mutex_lock(&hmx);
        while (gen == seen) pthread_cond_wait(&hgo, &hmx);
        seen = gen;
        pthread_mutex_unlock(&hmx);
        int y0, y1;
        band(k, &y0, &y1);
        hd_rows(job.m, job.p, job.w, job.h, job.o, y0, y1);
        pthread_mutex_lock(&hmx);
        if (--pending == 0) pthread_cond_signal(&hdone);
        pthread_mutex_unlock(&hmx);
    }
    return NULL;
}

static void start_pool(void)
{
    int n;
#ifdef _WIN32
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    n = (int)si.dwNumberOfProcessors;
#else
    n = (int)sysconf(_SC_NPROCESSORS_ONLN);
#endif
    n = n - 1;                                    /* one core stays the emulation's */
    if (n > HD_MAXT) n = HD_MAXT;
    nthreads = 1;
    for (int k = 1; k < n; k++) {
        pthread_t t;
        if (pthread_create(&t, NULL, worker, (void *)(intptr_t)k)) break;
        pthread_detach(t);
        nthreads = k + 1;
    }
}

static void all_rows(const uint32_t *m, const uint32_t *p, int w, int h, uint32_t *o, int ya, int yb)
{
    if (nthreads < 0) start_pool();
    if (nthreads <= 1 || yb - ya < 32) { hd_rows(m, p, w, h, o, ya, yb); return; }
    pthread_mutex_lock(&hmx);
    job.m = m; job.p = p; job.w = w; job.h = h; job.ya = ya; job.yb = yb; job.o = o;
    pending = nthreads - 1;
    gen++;
    pthread_cond_broadcast(&hgo);
    pthread_mutex_unlock(&hmx);
    int y0, y1;
    band(0, &y0, &y1);
    hd_rows(m, p, w, h, o, y0, y1);
    pthread_mutex_lock(&hmx);
    while (pending) pthread_cond_wait(&hdone, &hmx);
    pthread_mutex_unlock(&hmx);
}
#else
static void all_rows(const uint32_t *m, const uint32_t *p, int w, int h, uint32_t *o, int ya, int yb) { hd_rows(m, p, w, h, o, ya, yb); }
#endif

void hd_scale(const uint32_t *a, int w, int h, uint32_t *o, uint32_t *work, int y0, int y1)
{
    if (!cov_done) cov_make();
    size_t n = (size_t)w * h;
    uint32_t *m = work, *p = work + n;                 /* m: the dithering melted; p: YUV */
    if (y0 < 0) y0 = 0;
    if (y1 > h) y1 = h;
    if (y0 >= y1) return;
    /* the rows y0..y1 read the melted picture two rows around them */
    int r0 = y0 - 2 < 0 ? 0 : y0 - 2, r1 = y1 + 2 > h ? h : y1 + 2;
    size_t i0 = (size_t)r0 * w, i1 = (size_t)r1 * w;
    memcpy(m + i0, a + i0, (i1 - i0) * 4);
    for (size_t i = i0; i < i1; i++) p[i] = yuv(a[i]);
#define A(x, y) a[(size_t)(y) * w + (x)]
    for (int y = r0 < 2 ? 2 : r0; y < h - 2 && y < r1; y++)
        for (int x = 2; x < w - 2; x++) {
            uint32_t C = A(x, y), Lf = A(x - 1, y), Rt = A(x + 1, y), U = A(x, y - 1), D = A(x, y + 1);
            uint32_t c = C;
            if (Lf == Rt && U == D && Lf == U && Lf != C) {
                if ((A(x - 1, y - 1) == C || A(x + 1, y + 1) == C) && (A(x + 1, y - 1) == C || A(x - 1, y + 1) == C)) c = Lf;
            } else if (Lf == Rt && Lf != C && U == C && D == C && A(x - 2, y) == C && A(x + 2, y) == C
                       && A(x - 1, y - 1) == Lf && A(x + 1, y - 1) == Lf && A(x - 1, y + 1) == Lf && A(x + 1, y + 1) == Lf) {
                c = Lf;
            } else if (U == D && U != C && Lf == C && Rt == C && A(x, y - 2) == C && A(x, y + 2) == C
                       && A(x - 1, y - 1) == U && A(x + 1, y - 1) == U && A(x - 1, y + 1) == U && A(x + 1, y + 1) == U) {
                c = U;
            }
            if (c != C) m[(size_t)y * w + x] = mix2(C, c);
        }
#undef A
    all_rows(m, p, w, h, o, y0, y1);
}
