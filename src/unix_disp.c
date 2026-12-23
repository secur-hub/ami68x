/* The Unix mode's screen, keyboard and mouse (ami68x --netbsd ... -g).
 *
 * The picture is made once a frame from what the kernel leaves in the chip
 * RAM: its copper list, run from COP1LC to its end as NetBSD's lists are
 * (they set the registers above the picture and do nothing further down),
 * then the bitplanes, in the 15 kHz modes, interlaced or not, and in AGA's
 * doubled ones, up to 256 colours. No sprites and no blitter: NetBSD does
 * not use them (its wscons driver and the X server's draw with the CPU).
 *
 * The keyboard is CIA-A's serial port, the mouse JOY0DAT. NetBSD's console
 * and its X server start with the American key map, and have none for many
 * keyboards (Italian for one): the host says which character a key types,
 * and it goes to the Amiga as the American key, with or without Shift,
 * that types it.
 *
 * For tests: AMI68X_UNIXSHOT=seconds:file.bmp,... (the machine's time),
 * AMI68X_UNIXINPUT=seconds:command,... with kHH (raw key, pressed and let
 * go), tTEXT (typed; no commas), mX/Y (the mouse moved), bN (button N, 1 left,
 * 2 middle, 3 right, clicked), AMI68X_UNIXNODISP=1 (no window). */
#include "unix.h"
#include "display.h"
#include "util.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ECLOCK 709379u
#define REG(r) reg[(r) >> 1]
#define MAXW 1024
#define MAXH 1024
#define CHIP_W(a) ((uint32_t)u_ram[a] << 8 | u_ram[(a) + 1])

static uint16_t *reg;                   /* the custom chips' registers (unix_hw.c) */
static disp_t *win;
static int on, grab;

/* ---- the palette ---- */
static uint32_t pal[256];
static int diwhigh;

/* a register that means more than its value: from the CPU or the copper */
void u_disp_reg(uint32_t r, uint16_t v)
{
    if (r >= 0x180 && r < 0x1C0) {
        int con3 = REG(0x106);
        uint32_t *p = &pal[(con3 >> 13 & 7) * 32 + ((r - 0x180) >> 1)];
        uint32_t c = (uint32_t)(v & 0xF00) << 8 | (uint32_t)(v & 0xF0) << 4 | (uint32_t)(v & 15);
        *p = con3 & 0x200 ? (*p & 0xF0F0F0) | c : c * 17;        /* LOCT: the low four bits */
    } else if (r == 0x1E4) diwhigh = 1;
    else if (r == 0x08E || r == 0x090) diwhigh = 0;
}

static void copper(void)
{
    uint32_t pc = ((uint32_t)REG(0x080) << 16 | REG(0x082)) & (U_CHIP - 2);
    for (int i = 0; i < 4000 && pc < U_CHIP - 4; i++, pc += 4) {
        uint32_t a = CHIP_W(pc), b = CHIP_W(pc + 2);
        if (a & 1) {
            if (a == 0xFFFF && !(b & 1)) return;
            continue;                                   /* a WAIT for a line: nothing changes before it */
        }
        a &= 0x1FE;
        if (a < 0x80 || a == 0x88 || a == 0x8A) return;
        REG(a) = (uint16_t)b;
        u_disp_reg(a, (uint16_t)b);
    }
}

/* ---- the picture ---- */
static uint32_t *fb;
static uint8_t (*seen)[MAXW / 8 * 8];   /* the bitplane data each row was drawn from */
static int fw, fh, fdbl;                /* the size drawn; each row twice */
static uint32_t drawn_pal[256];
static uint64_t spread[256];            /* a byte of a plane as 8 bytes of 0 or 1 */
static uint8_t black[MAXW / 8];

/* 1 = something changed */
static int render(int lof)
{
    uint16_t con0 = REG(0x100), diwstrt = REG(0x08E), diwstop = REG(0x090), dh = REG(0x1E4);
    int res = con0 & 0x40 ? 2 : con0 >> 15 & 1, lace = con0 >> 2 & 1;
    int bpu = con0 & 0x10 ? 8 : con0 >> 12 & 7;
    int vstart = diwstrt >> 8, vstop = (diwstop >> 8) | (diwstop & 0x8000 ? 0 : 0x100);
    int hstart = diwstrt & 0xFF, hstop = (diwstop & 0xFF) | 0x100;
    if (diwhigh) {
        vstart |= (dh & 7) << 8; vstop = (diwstop >> 8) | (dh >> 8 & 7) << 8;
        hstart |= (dh >> 5 & 1) << 8; hstop = (diwstop & 0xFF) | (dh >> 13 & 1) << 8;
    }
    int w = ((hstop - hstart) << res) & ~7, lines = vstop - vstart;
    int dbl = !lace && !(REG(0x1DC) & 0x80) && res;     /* 15 kHz, not interlaced: lines twice as high as the pixels are wide */
    int h = lace ? lines * 2 : lines;
    int lit = bpu && w >= 64 && w <= MAXW && lines >= 16 && h <= MAXH / (dbl ? 2 : 1) &&
              (REG(0x096) & 0x300) == 0x300;
    int all = 0;
    if (lit && (w != fw || h != fh || dbl != fdbl)) {
        fw = w; fh = h; fdbl = dbl;
        memset(fb, 0, (size_t)MAXW * MAXH * 4);
        all = 1;
    }
    if (!fw) { fw = 640; fh = 512; fdbl = 0; all = 1; }
    if (memcmp(pal, drawn_pal, sizeof pal)) { memcpy(drawn_pal, pal, sizeof pal); all = 1; }

    int fm = REG(0x1FC) & 3, fwd = fm == 0 ? 1 : fm == 3 ? 4 : 2, blk = 8 * fwd >> res;
    if (blk < 8) blk = 8;
    int ds = REG(0x092) & 0xFC, de = REG(0x094) & 0xFC;
    if (de < ds) de = ds;
    int bytes = ((de - ds + blk - 1) / blk + 1) * blk * (2 << res) / 8, wb = fw / 8;
    int changed = all, step = lace ? 2 : 1;
    if (!lit) step = 1;
    for (int y = lit && lace && !lof, l = 0; y < fh; y += step, l++) {
        const uint8_t *src[8];
        int dirty = all;
        for (int p = 0; p < 8; p++) {
            src[p] = black;
            if (!lit || p >= bpu) continue;
            uint32_t at = (uint32_t)REG(0x0E0 + p * 4) << 16 | (REG(0x0E2 + p * 4) & 0xFFFE);
            at += (uint32_t)(l * (bytes + (int16_t)REG(p & 1 ? 0x10A : 0x108)));
            if (at < U_CHIP - MAXW / 8) src[p] = u_ram + at;
        }
        for (int p = 0; p < 8; p++) {
            uint8_t *was = seen[y] + p * (MAXW / 8);
            if (memcmp(was, src[p], (size_t)wb)) { memcpy(was, src[p], (size_t)wb); dirty = 1; }
        }
        if (!dirty) continue;
        changed = 1;
        uint32_t *o = fb + (size_t)(fdbl ? y * 2 : y) * (size_t)fw;
        for (int x = 0; x < wb; x++) {
            uint64_t v = 0;
            for (int p = 0; p < 8; p++) v |= spread[src[p][x]] << p;
            uint8_t ix[8];
            memcpy(ix, &v, 8);
            for (int k = 0; k < 8; k++) o[x * 8 + k] = pal[ix[k]];
        }
        if (fdbl) memcpy(o + fw, o, (size_t)fw * 4);
    }
    return changed;
}

/* ---- the keyboard ---- */
static uint8_t keys[256];
static unsigned key_in, key_out;
static uint8_t held[128];               /* raw keys down, as the Amiga knows them */

static void key(int raw, int down)
{
    if (raw < 0 || raw > 0x77 || held[raw] == down) return;
    held[raw] = (uint8_t)down;
    if (key_in - key_out < sizeof keys) keys[key_in++ % sizeof keys] = (uint8_t)(raw | (down ? 0 : 0x80));
}

/* the next code for the keyboard's serial line, -1 none */
int u_disp_key(void) { return key_in == key_out ? -1 : keys[key_out++ % sizeof keys]; }

/* the American key that types a character: | 0x100 with Shift, -1 none */
static int us_key(int c)
{
    static const struct { uint8_t raw; const char *lo, *up; } row[] = {
        { 0x00, "`1234567890-=\\", "~!@#$%^&*()_+|" },
        { 0x10, "qwertyuiop[]", "QWERTYUIOP{}" },
        { 0x20, "asdfghjkl;'", "ASDFGHJKL:\"" },
        { 0x31, "zxcvbnm,./", "ZXCVBNM<>?" },
        { 0x40, " ", " " },
    };
    const char *s;
    if (c <= 0 || c > 126) return -1;
    for (size_t i = 0; i < sizeof row / sizeof *row; i++) {
        if ((s = strchr(row[i].lo, c))) return row[i].raw + (int)(s - row[i].lo);
        if ((s = strchr(row[i].up, c))) return (row[i].raw + (int)(s - row[i].up)) | 0x100;
    }
    return -1;
}

static int16_t typed[128];              /* a host key held: the American one it is on the Amiga (+1), 0 none */
static int altgr, last = -1;

static void type_char(int c)
{
    int u = us_key(c), raw = u & 0xFF, shift = u >> 8, had = held[0x60], had2 = held[0x61];
    if (u < 0) return;
    int fix = shift != (had | had2);
    if (altgr) key(0x63, 0);
    if (fix) { if (shift) key(0x60, 1); else { key(0x60, 0); key(0x61, 0); } }
    key(raw, 0);
    key(raw, 1);
    if (fix || last < 0) key(raw, 0);
    else typed[last] = (int16_t)(raw + 1);              /* held as long as the host's key */
    if (fix) { key(0x60, had); key(0x61, had2); }
    last = -1;
}

/* keys that type a character on the host */
static int text_key(int r)
{
    return r <= 0x40 || r == 0x4A || (r >= 0x5A && r <= 0x5E);
}

static void host_key(const disp_event_t *e)
{
    int r = e->rawkey;
    if (r < 0 || r > 0x67) return;
    if (r == 0x65) {                                    /* right Alt: AltGr, which Windows sends with Ctrl */
        altgr = e->down;
        if (altgr) key(0x63, 0);
        return;
    }
    if (r == 0x62) return;                              /* Caps Lock: the characters come as they are */
    if (r >= 0x60) { if (!(r == 0x63 && altgr && e->down)) key(r, e->down); return; }
    if (!text_key(r)) { key(r, e->down); return; }
    if (!e->down) {
        if (typed[r]) key(typed[r] - 1, 0);
        typed[r] = 0;
        if (last == r) last = -1;
        return;
    }
    if (!altgr && (held[0x63] || held[0x64] || held[0x66] || held[0x67])) {     /* Ctrl, Alt, Amiga: no text comes */
        int u = us_key(e->key);
        if (typed[r] || u < 0) return;
        key(u & 0xFF, 1);
        typed[r] = (int16_t)((u & 0xFF) + 1);
        return;
    }
    last = e->qual & 0x0200 ? -2 : r;                   /* its DE_TEXT comes next */
}

static void host_text(const char *s)
{
    if (last == -2) {                                   /* the host repeats a key: the Amiga does it itself if it holds it */
        last = -1;
        for (int i = 0; i < 128; i++) if (typed[i]) return;
    }
    if (!altgr && (held[0x63] || held[0x64])) return;
    for (; *s; s++) type_char((uint8_t)*s);
}

static void all_up(void)
{
    for (int i = 0; i < 128; i++) { key(i, 0); typed[i] = 0; }
    altgr = 0; last = -1;
}

/* ---- the mouse ---- */
static int px, py;                      /* movement not told yet */
static uint8_t mx, my;                  /* JOY0DAT's counters */
static int mb, mb_now;                  /* the buttons as told; as they are: 1 left, 2 right, 4 middle */
static uint8_t mbq[16];                 /* the changes between: each lasts a reading */
static unsigned mbq_in, mbq_out;
static uint64_t read_at;

static int toward(int *p)
{
    int d = *p > 100 ? 100 : *p < -100 ? -100 : *p;
    *p -= d;
    return d;
}

/* NetBSD reads the buttons, then the counters: that ends a reading */
uint16_t u_disp_mouse(void)
{
    uint16_t v;
    if (u_eclock() - read_at > ECLOCK / 4) { px = py = 0; mbq_out = mbq_in; mb = mb_now; }     /* nobody was looking */
    read_at = u_eclock();
    mx = (uint8_t)(mx + toward(&px));
    my = (uint8_t)(my + toward(&py));
    v = (uint16_t)(my << 8 | mx);
    if (mbq_out != mbq_in) mb = mbq[mbq_out++ % 16];
    return v;
}
int u_disp_buttons(void) { return mb; }

static void button(int b, int down)
{
    int m = b == 1 ? 1 : b == 3 ? 2 : 4;
    mb_now = down ? mb_now | m : mb_now & ~m;
    if (mbq_in - mbq_out < 16) mbq[mbq_in++ % 16] = (uint8_t)mb_now;
}

/* ---- the window ---- */
static void set_grab(int g)
{
    char t[120];
    grab = g;
    disp_grab(win, g);
    snprintf(t, sizeof t, "NetBSD/amiga%s", !g ? "" : host_italian() ? " - F11 libera il mouse" : " - F11 frees the mouse");
    disp_title(win, t);
}

static int leave(void)
{
    const char *it[] = { "Continua", "Chiudi" }, *en[] = { "Go on", "Close" };
    if (grab) set_grab(0);
    all_up();
    return disp_message_box("ami68x", host_italian()
        ? "NetBSD va spento con il comando \"shutdown -p now\" (o \"halt\") prima di chiudere la finestra,\n"
          "o si possono perdere gli ultimi dati scritti. Se l'hai gi\xe0 fatto, chiudi pure."
        : "Shut NetBSD down with \"shutdown -p now\" (or \"halt\") before closing the window,\n"
          "or the data written last may be lost. If you have already, close it.",
        host_italian() ? it : en, 2) != 0;
}

static void poll_host(void)
{
    static int full;
    disp_event_t e;
    while (disp_poll(&e, 0)) {
        switch (e.type) {
        case DE_CLOSE: if (leave()) u_stop = 3; break;
        case DE_FULLSCREEN: full = !full; disp_fullscreen(win, full, 0); break;
        case DE_GRAB: set_grab(!grab); break;
        case DE_FOCUS: if (!e.gained) { all_up(); if (grab) set_grab(0); } break;
        case DE_RESIZE: case DE_EXPOSE: disp_present_rgb(win, NULL, fw, fdbl ? fh * 2 : fh); break;
        case DE_BUTTON:
            if (!grab) { if (e.down) set_grab(1); }     /* the click that takes the mouse is not NetBSD's */
            else button(e.button, e.down);
            break;
        case DE_MOTION: if (grab) { px += e.dx; py += e.dy; } break;
        case DE_KEY: host_key(&e); break;
        case DE_TEXT: host_text(e.text); break;
        }
    }
}

/* ---- the tests' script ---- */
static const char *shots, *input;

/* due: the text after "seconds:", up to the comma */
static int due(const char **s, double now, char *out, size_t n)
{
    char *end;
    if (!*s || !**s || strtod(*s, &end) > now || *end != ':') return 0;
    size_t l = strcspn(end + 1, ",");
    snprintf(out, n, "%.*s", (int)l, end + 1);
    *s = end[1 + l] ? end + 2 + l : NULL;
    return 1;
}

static void script(void)
{
    double now = (double)u_eclock() / ECLOCK;
    char a[300];
    while (due(&input, now, a, sizeof a)) {
        int x, y;
        if (*a == 'k') { x = (int)strtol(a + 1, NULL, 16); key(x, 1); key(x, 0); }
        else if (*a == 't') for (char *p = a + 1; *p; p++) type_char(*p);
        else if (*a == 'm' && sscanf(a + 1, "%d/%d", &x, &y) == 2) { px += x; py += y; }
        else if (*a == 'b') { button(atoi(a + 1), 1); button(atoi(a + 1), 0); }
    }
    while (due(&shots, now, a, sizeof a))
        if (!disp_save_bmp_rgb(a, fb, fw, fdbl ? fh * 2 : fh)) fprintf(stderr, "ami68x: cannot write %s\n", a);
}

/* ------------------------------------------------------------------ */

int u_disp_on(void) { return on; }

/* once a frame, some way below its start (the kernel sets COP1LC in the
 * vertical blank); lof: the long field of an interlaced picture */
void u_disp_frame(int lof, uint16_t dmacon)
{
    if (!on) return;
    REG(0x096) = dmacon;
    if (dmacon & 0x80) copper();
    int ch = render(lof);
    if (win) {
        if (ch) disp_present_rgb(win, fb, fw, fdbl ? fh * 2 : fh);
        poll_host();
    }
    script();
}

/* the machine starts again */
void u_disp_reset(void)
{
    key_in = key_out = 0;
    memset(held, 0, sizeof held);
    memset(typed, 0, sizeof typed);
    memset(pal, 0, sizeof pal);
}

/* 0 = no window possible */
int u_disp_open(uint16_t *custom)
{
    const char *e = getenv("AMI68X_UNIXNODISP");
    reg = custom;
    fb = calloc((size_t)MAXW * MAXH, 4);
    seen = calloc(MAXH, sizeof *seen);
    if (!fb || !seen) return 0;
    for (int i = 0; i < 256; i++) {
        uint8_t b[8];
        for (int k = 0; k < 8; k++) b[k] = i >> (7 - k) & 1;
        memcpy(&spread[i], b, 8);
    }
    shots = getenv("AMI68X_UNIXSHOT");
    input = getenv("AMI68X_UNIXINPUT");
    on = 1;
    if (e && *e == '1') return 1;
    int dw, dh;
    if (!disp_init()) return 0;
    g_disp_scale = 1;
    disp_desktop_size(&dw, &dh);
    /* the size of the wscons kernel's screen, 640 x 400, as many times as
     * the desktop has room for, in halves */
    int k = 2;
    while (k < 8 && dw >= 320 * (k + 1) + 40 && dh >= 200 * (k + 1) + 120) k++;
    win = disp_open("NetBSD/amiga", -1, -1, 320 * k, 200 * k, 0);
    if (!win) return 0;
    disp_scaled(win);
    disp_video(win, DISP_SHARP, 0, 0, 0, 0, 0, 1);
    return 1;
}
