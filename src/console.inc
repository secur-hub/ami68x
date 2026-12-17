/* Console windows: CON: and RAW: become real windows.  Included by
 * intuition.c.
 *
 * A console is a grid of character cells drawn with the default font into
 * a window of its own.  Output understands the Amiga console's control
 * codes (CR LF BS TAB FF, CSI cursor movement, erasing, SGR colours and
 * styles, window status and cursor position reports).  Input: CON: edits a
 * line (echoed) and hands it over at Return; RAW: (or after SetMode(fh, 1))
 * gives every key at once, special keys as CSI sequences. */

#include <ctype.h>

typedef struct console {
    iwin_t *iw;
    uint32_t owner;                    /* task signalled by Ctrl-C */
    int cols, rows, cx, cy;
    uint8_t *ch, *fg, *bg, *st;        /* cell contents, pens and styles */
    int pen_fg, pen_bg, style, inverse;
    int raw, closed, eof, wait, cursor_on, cursor_shown;
    uint8_t in[4096];                  /* bytes ready for Read() */
    int nin;
    char line[512];                    /* CON: the line being edited */
    int nline;
    int esc;                           /* parser: 0 text, 1 ESC, 2 CSI */
    char csi[64];
    int ncsi;
    char spec[256];                    /* AUTO: the window still to open */
    uint32_t unit;                     /* console.device on a program's window: its ConUnit */
    uint32_t reads[16];                /* CMD_READ requests waiting for keys */
    int nreads;
    int borrowed;                      /* on a program's own window: never opened or closed here */
    uint32_t port;                     /* Kickstart 1.x CON: handler on that window: its port */
} console_t;

#define MAXCON 16
static console_t *consoles[MAXCON];

static console_t *con_of(iwin_t *iw)
{
    for (int i = 0; i < MAXCON; i++) if (consoles[i] && consoles[i]->iw == iw) return consoles[i];
    return NULL;
}

/* --- drawing --- */

static void con_cell(console_t *c, int x, int y)
{
    iwin_t *iw = c->iw;
    if (!iw || x < 0 || y < 0 || x >= c->cols || y >= c->rows) return;
    int i = y * c->cols + x, px = iw->bl + 8 * x, py = iw->bt + 8 * y;
    int fg = c->fg[i], bg = c->bg[i], st = c->st[i];
    if (st & 0x80) { int t = fg; fg = bg; bg = t; }   /* inverse */
    uint8_t chr = c->ch[i] ? c->ch[i] : ' ';
    gfx_rp_text_font(iw->rp, gfx_default_font(), px, py, &chr, 1, fg, bg, JAM2, st & 7);
}

static void con_redraw(console_t *c)
{
    if (!c->iw) return;
    for (int y = 0; y < c->rows; y++)
        for (int x = 0; x < c->cols; x++) con_cell(c, x, y);
    c->cursor_shown = 0;
}

static void con_cursor(console_t *c, int show)
{
    if (!c->iw || show == c->cursor_shown || c->cx >= c->cols || c->cy >= c->rows) return;
    int px = c->iw->bl + 8 * c->cx, py = c->iw->bt + 8 * c->cy;
    gfx_rp_fill(c->iw->rp, px, py, px + 7, py + 7, 0, COMPLEMENT);
    c->cursor_shown = show;
}

static void con_resize_grid(console_t *c, int cols, int rows)
{
    if (cols < 1) cols = 1;
    if (rows < 1) rows = 1;
    uint8_t *ch = calloc((size_t)(cols * rows), 1), *fg = malloc((size_t)(cols * rows)), *bg = malloc((size_t)(cols * rows)), *st = calloc((size_t)(cols * rows), 1);
    memset(fg, 1, (size_t)(cols * rows));
    memset(bg, 0, (size_t)(cols * rows));
    for (int y = 0; y < rows && y < c->rows; y++)
        for (int x = 0; x < cols && x < c->cols; x++) {
            int a = y * cols + x, b = y * c->cols + x;
            ch[a] = c->ch[b]; fg[a] = c->fg[b]; bg[a] = c->bg[b]; st[a] = c->st[b];
        }
    free(c->ch); free(c->fg); free(c->bg); free(c->st);
    c->ch = ch; c->fg = fg; c->bg = bg; c->st = st;
    c->cols = cols; c->rows = rows;
    if (c->cx >= cols) c->cx = cols - 1;
    if (c->cy >= rows) c->cy = rows - 1;
}

static void con_clear_cells(console_t *c, int from, int to)   /* [from, to) */
{
    for (int i = from; i < to && i < c->cols * c->rows; i++) {
        c->ch[i] = ' '; c->fg[i] = (uint8_t)c->pen_fg; c->bg[i] = (uint8_t)c->pen_bg; c->st[i] = 0;
    }
}

static void con_scroll(console_t *c)
{
    memmove(c->ch, c->ch + c->cols, (size_t)(c->cols * (c->rows - 1)));
    memmove(c->fg, c->fg + c->cols, (size_t)(c->cols * (c->rows - 1)));
    memmove(c->bg, c->bg + c->cols, (size_t)(c->cols * (c->rows - 1)));
    memmove(c->st, c->st + c->cols, (size_t)(c->cols * (c->rows - 1)));
    con_clear_cells(c, c->cols * (c->rows - 1), c->cols * c->rows);
    con_redraw(c);
}

static void con_newline(console_t *c)
{
    c->cx = 0;
    if (++c->cy >= c->rows) { c->cy = c->rows - 1; con_scroll(c); }
}

static void con_put(console_t *c, uint8_t chr)
{
    if (c->cx >= c->cols) con_newline(c);
    int i = c->cy * c->cols + c->cx;
    c->ch[i] = chr; c->fg[i] = (uint8_t)c->pen_fg; c->bg[i] = (uint8_t)c->pen_bg;
    c->st[i] = (uint8_t)(c->style | (c->inverse ? 0x80 : 0));
    con_cell(c, c->cx, c->cy);
    c->cx++;
}

static void condev_feed(console_t *c);

/* input the program reads */
static void con_input(console_t *c, const char *s, int n)
{
    for (int i = 0; i < n && c->nin < (int)sizeof c->in; i++) c->in[c->nin++] = (uint8_t)s[i];
    if (c->unit) condev_feed(c);
}

static void con_csi(console_t *c, char cmd)
{
    int arg[8] = { 0 }, na = 0;
    char inter = 0;
    for (char *p = c->csi; *p && na < 8;) {
        if (*p >= '0' && *p <= '9') { arg[na] = (int)strtol(p, &p, 10); }
        if (*p == ';') { na++; p++; continue; }
        if (*p == ' ' || *p == '?' || *p == '>') { inter = *p; p++; continue; }
        if (*p && !(*p >= '0' && *p <= '9')) p++;
    }
    na++;
    int n1 = arg[0] ? arg[0] : 1;
    switch (cmd) {
    case 'A': c->cy -= n1; if (c->cy < 0) c->cy = 0; break;
    case 'B': c->cy += n1; if (c->cy >= c->rows) c->cy = c->rows - 1; break;
    case 'C': c->cx += n1; if (c->cx >= c->cols) c->cx = c->cols - 1; break;
    case 'D': c->cx -= n1; if (c->cx < 0) c->cx = 0; break;
    case 'E': c->cx = 0; c->cy += n1; if (c->cy >= c->rows) c->cy = c->rows - 1; break;
    case 'F': c->cx = 0; c->cy -= n1; if (c->cy < 0) c->cy = 0; break;
    case 'H': case 'f':
        c->cy = (arg[0] ? arg[0] : 1) - 1;
        c->cx = (na > 1 && arg[1] ? arg[1] : 1) - 1;
        if (c->cy >= c->rows) c->cy = c->rows - 1;
        if (c->cx >= c->cols) c->cx = c->cols - 1;
        break;
    case 'J':                                          /* erase to the end of the window */
        con_clear_cells(c, arg[0] == 2 ? 0 : c->cy * c->cols + c->cx, c->cols * c->rows);
        con_redraw(c);
        break;
    case 'K':                                          /* erase to the end of the line */
        con_clear_cells(c, c->cy * c->cols + c->cx, (c->cy + 1) * c->cols);
        for (int x = c->cx; x < c->cols; x++) con_cell(c, x, c->cy);
        break;
    case 'm':
        for (int k = 0; k < na; k++) {
            int a = arg[k];
            if (a == 0) { c->style = 0; c->inverse = 0; c->pen_fg = 1; c->pen_bg = 0; }
            else if (a == 1) c->style |= 2;
            else if (a == 3) c->style |= 4;
            else if (a == 4) c->style |= 1;
            else if (a == 7) c->inverse = 1;
            else if (a == 22) c->style &= ~2;
            else if (a == 23) c->style &= ~4;
            else if (a == 24) c->style &= ~1;
            else if (a == 27) c->inverse = 0;
            else if (a >= 30 && a <= 37) c->pen_fg = a - 30;
            else if (a == 39) c->pen_fg = 1;
            else if (a >= 40 && a <= 47) c->pen_bg = a - 40;
            else if (a == 49) c->pen_bg = 0;
        }
        break;
    case 'p': if (inter == ' ') c->cursor_on = arg[0] != 0; break;   /* CSI 0 p: cursor off */
    case 'q':                                          /* window status request */
        if (inter == ' ') {
            char r[32];
            int n = snprintf(r, sizeof r, "\x9b" "1;1;%d;%d r", c->rows, c->cols);
            con_input(c, r, n);
        }
        break;
    case 'n':                                          /* device status: cursor position */
        if (arg[0] == 6) {
            char r[32];
            int n = snprintf(r, sizeof r, "\x9b%d;%dR", c->cy + 1, c->cx + 1);
            con_input(c, r, n);
        }
        break;
    }
}

static int con_realize(console_t *c);

void con_write(void *cv, const uint8_t *p, size_t n)
{
    console_t *c = cv;
    if (!c->iw && (!n || !con_realize(c))) return;
    con_cursor(c, 0);
    for (size_t i = 0; i < n; i++) {
        uint8_t b = p[i];
        if (c->esc == 1) {
            if (b == '[') { c->esc = 2; c->ncsi = 0; c->csi[0] = 0; }
            else if (b == 'c') { con_clear_cells(c, 0, c->cols * c->rows); c->cx = c->cy = 0; c->esc = 0; con_redraw(c); }
            else c->esc = 0;
            continue;
        }
        if (c->esc == 2) {                             /* CSI: parameters, then a final byte */
            if (b >= 0x40 && b <= 0x7E) {
                c->csi[c->ncsi] = 0;
                con_csi(c, (char)b);
                c->esc = 0;
            } else if (b >= 0x20 && b <= 0x3F) {
                if (c->ncsi < (int)sizeof c->csi - 1) c->csi[c->ncsi++] = (char)b;
            } else c->esc = 0;
            continue;
        }
        switch (b) {
        case 0x1B: c->esc = 1; break;
        case 0x9B: c->esc = 2; c->ncsi = 0; c->csi[0] = 0; break;
        case '\n': con_newline(c); break;
        case '\r': c->cx = 0; break;
        case 8: if (c->cx > 0) c->cx--; break;
        case 9: c->cx = (c->cx / 8 + 1) * 8; if (c->cx >= c->cols) con_newline(c); break;
        case 12: con_clear_cells(c, 0, c->cols * c->rows); c->cx = c->cy = 0; con_redraw(c); break;
        case 7: break;                                 /* bell */
        default:
            if (b >= 32 && b != 0x7F && !(b >= 0x80 && b < 0xA0)) con_put(c, b);
        }
    }
    if (c->cursor_on) con_cursor(c, 1);
    gfx_after_draw();
}

/* a key in a console window (from handle()) */
static void con_key(console_t *c, int vanilla, int rawkey, uint32_t qual)
{
    if (c->raw) {
        uint8_t out[8];
        int n = 0;
        if (vanilla >= 0) out[n++] = (uint8_t)vanilla;
        else if (rawkey >= 0 && !(rawkey & 0x80)) {
            n = con_rawkey(rawkey, (int)qual, out);
            /* a key that types a character: the host sends that character
             * as text too (DE_TEXT), so here it would come out twice */
            if (n == 1 && out[0] >= 32 && out[0] != 127 && !(out[0] >= 0x80 && out[0] < 0xA0)) n = 0;
        }
        con_input(c, (const char *)out, n);
        return;
    }
    if (vanilla == 3 || vanilla == 4 || vanilla == 5 || vanilla == 6) {   /* Ctrl-C..F: break signals */
        exec_signal(c->owner, 1u << (12 + vanilla - 3));
        return;
    }
    if (vanilla == 0x1C) { c->eof = 1; return; }       /* Ctrl-\: end of file */
    if (vanilla == 13 || vanilla == 10) {
        con_write(c, (const uint8_t *)"\n", 1);
        con_input(c, c->line, c->nline);
        con_input(c, "\n", 1);
        c->nline = 0;
        return;
    }
    if (vanilla == 8) {
        if (c->nline > 0) { c->nline--; con_write(c, (const uint8_t *)"\b \b", 3); }
        return;
    }
    if (vanilla == 0x18) {                             /* Ctrl-X: drop the line */
        while (c->nline > 0) { c->nline--; con_write(c, (const uint8_t *)"\b \b", 3); }
        return;
    }
    if (vanilla >= 32 && vanilla != 127 && c->nline < (int)sizeof c->line - 1) {
        uint8_t b = (uint8_t)vanilla;
        c->line[c->nline++] = (char)b;
        con_write(c, &b, 1);
    }
}

/* --- the window --- */

static uint32_t con_call(native_fn fn, uint32_t a0, uint32_t a1)
{
    cpu_t *cp = &g_cpu;
    uint32_t sd[8], sa[8];
    memcpy(sd, cp->d, sizeof sd);
    memcpy(sa, cp->a, sizeof sa);
    cp->a[0] = a0; cp->a[1] = a1;
    fn(cp);
    uint32_t r = cp->d[0];
    memcpy(cp->d, sd, sizeof sd);
    memcpy(cp->a, sa, sizeof sa);
    return r;
}

/* the options of a spec "x/y/w/h/title/options" (after CON: or RAW:), upper case */
static void con_parse(const char *spec, int v[4], char *title, size_t tsz, char *opts, size_t osz)
{
    int k = 0;
    const char *p = spec;
    v[0] = 0; v[1] = 0; v[2] = 640; v[3] = 200;
    *title = *opts = 0;
    while (k < 4 && *p) {
        v[k++] = atoi(p);
        p = strchr(p, '/');
        if (!p) break;
        p++;
    }
    if (p && k == 4) {
        const char *sl = strchr(p, '/');
        snprintf(title, tsz, "%.*s", sl ? (int)(sl - p) : (int)strlen(p), p);
        if (sl) snprintf(opts, osz, "%s", sl + 1);
    }
    for (char *q = opts; *q; q++) *q = (char)toupper((unsigned char)*q);
    if (v[2] < 64) v[2] = 640;
    if (v[3] < 32) v[3] = 200;
}

/* open the console's window; 0 if Intuition refused */
static int con_realize(console_t *c)
{
    if (c->iw) return 1;
    if (c->borrowed) return 0;                         /* the program closed its window */
    int v[4];
    char title[128], opts[256];
    con_parse(c->spec, v, title, sizeof title, opts, sizeof opts);
    uint32_t tl = mem_alloc(8 * 12, MEMF_PUBLIC | MEMF_CLEAR), tp = tl;
    uint32_t gtitle = guest_strdup(*title ? title : "Console");
#define CTAG(t, val) do { wr32(tp, (t)); wr32(tp + 4, (uint32_t)(val)); tp += 8; } while (0)
    CTAG(0x80000064, v[0]); CTAG(0x80000065, v[1]); CTAG(0x80000066, v[2]); CTAG(0x80000067, v[3]);
    CTAG(0x8000006E, gtitle);
    uint32_t fl = WFLG_DRAGBAR | WFLG_DEPTHGADGET | WFLG_ACTIVATE | (strstr(opts, "NOSIZE") ? 0 : WFLG_SIZEGADGET);
    if (strstr(opts, "CLOSE")) fl |= WFLG_CLOSEGADGET;
    CTAG(0x8000006B, fl);
    CTAG(0x80000072, 80); CTAG(0x80000073, 40); CTAG(0x80000074, 4096); CTAG(0x80000075, 4096);
    CTAG(0, 0);
#undef CTAG
    uint32_t win = con_call(i_OpenWindowTagList, 0, tl);
    mem_free(tl, 8 * 12);
    iwin_t *iw = win ? find_win(win) : NULL;
    if (!iw) return 0;
    c->iw = iw;
    c->closed = 0;
    con_resize_grid(c, (iw->w - iw->bl - iw->br) / 8, (iw->h - iw->bt - iw->bb) / 8);
    con_clear_cells(c, 0, c->cols * c->rows);
    c->cx = c->cy = 0;
    con_redraw(c);
    con_cursor(c, 1);
    gfx_after_draw();
    return 1;
}

/* spec: "x/y/w/h/title/options" (after CON: or RAW:); with AUTO the window
   opens only when the program first reads or writes */
void *con_open(const char *spec, int raw)
{
    int v[4];
    char title[128], opts[256];
    con_parse(spec, v, title, sizeof title, opts, sizeof opts);
    console_t *c = calloc(1, sizeof *c);
    snprintf(c->spec, sizeof c->spec, "%s", spec);
    c->owner = g_this_task;
    c->raw = raw;
    c->wait = strstr(opts, "WAIT") != NULL;
    c->cursor_on = 1;
    c->pen_fg = 1;
    if (!strstr(opts, "AUTO") && !con_realize(c)) { free(c); return NULL; }
    for (int i = 0; i < MAXCON; i++) if (!consoles[i]) { consoles[i] = c; break; }
    return c;
}

void con_set_raw(void *cv, int raw) { ((console_t *)cv)->raw = raw; }
int con_ready(void *cv) { console_t *c = cv; return c->nin > 0 || c->eof || c->closed; }
uint32_t con_window(void *cv) { console_t *c = cv; con_realize(c); return c->iw ? c->iw->win : 0; }

/* the close gadget: end of file for Read(), and the end of a WAIT */
static void con_window_gone(console_t *c) { c->closed = 1; }

static void condev_sync(console_t *c);

/* the window changed size: as many cells as fit */
static void con_resized(console_t *c)
{
    iwin_t *iw = c->iw;
    con_resize_grid(c, (iw->w - iw->bl - iw->br) / 8, (iw->h - iw->bt - iw->bb) / 8);
    if (c->unit) condev_sync(c);
    gfx_rp_fill(iw->rp, iw->bl, iw->bt, iw->w - iw->br - 1, iw->h - iw->bb - 1, 0, JAM2);
    con_redraw(c);
    if (c->cursor_on) con_cursor(c, 1);
}

/* Read(): blocks until something can be returned; 0 at end of file */
int con_read(void *cv, uint8_t *dst, int n)
{
    console_t *c = cv;
    dos_flush_all();
    if (!con_realize(c)) return 0;
    while (!c->nin) {
        if (c->eof || c->closed) { c->eof = 0; return 0; }
        exec_sleep_us(20000);                          /* windows and other tasks keep running */
        if (rd32(g_this_task + TC_SIGRECVD) & SIGBREAKF_CTRL_C) break;
    }
    int k = n < c->nin ? n : c->nin;
    memcpy(dst, c->in, (size_t)k);
    memmove(c->in, c->in + k, (size_t)(c->nin - k));
    c->nin -= k;
    return k;
}

/* WaitForChar(): is input there within 'us' microseconds? */
int con_wait_char(void *cv, uint32_t us)
{
    console_t *c = cv;
    uint64_t end = now_ms() + us / 1000;
    for (;;) {
        if (c->nin || c->closed) return c->nin > 0;
        if (now_ms() >= end) return 0;
        exec_sleep_us(10000);
    }
}

void con_close(void *cv)
{
    console_t *c = cv;
    if (c->wait && c->iw && !c->closed) {              /* WAIT: until the user closes it */
        while (!c->closed && !(rd32(g_this_task + TC_SIGRECVD) & SIGBREAKF_CTRL_C)) exec_sleep_us(20000);
    }
    if (c->iw && !c->borrowed) con_call(i_CloseWindow, c->iw->win, 0);
    else if (c->iw) con_cursor(c, 0);
    if (c->port) mem_free(c->port, 34);
    for (int i = 0; i < MAXCON; i++) if (consoles[i] == c) consoles[i] = NULL;
    free(c->ch); free(c->fg); free(c->bg); free(c->st);
    free(c);
}

/* Kickstart 1.x: the CON: handler started on a program's own window
 * (ABasiC asks AmigaDOS's BCPL routines for it, then puts the handler's
 * port in pr_ConsoleTask and opens "*"). A console as CON: or RAW: gives
 * it (raw: ABasiC asks for it with dn_Startup = -1), on that window; its port is a MsgPort of its own,
 * known by con_of_port(). */
uint32_t con_port_on_window(uint32_t win, int raw)
{
    iwin_t *iw = win ? find_win(win) : NULL;
    if (!iw) return 0;
    console_t *c = con_of(iw);
    if (c) return c->port;
    int slot = -1;
    for (int i = 0; i < MAXCON && slot < 0; i++) if (!consoles[i]) slot = i;
    if (slot < 0) return 0;
    c = calloc(1, sizeof *c);
    c->iw = iw;
    c->borrowed = 1;
    c->raw = raw;
    c->owner = g_this_task;
    c->cursor_on = 1;
    c->pen_fg = 1;
    c->port = mem_alloc(34, MEMF_PUBLIC | MEMF_CLEAR);
    wr8(c->port + 8, 4);                               /* ln_Type: NT_MSGPORT */
    wr8(c->port + 14, 2);                              /* mp_Flags: PA_IGNORE */
    list_init(c->port + 20);
    con_resize_grid(c, (iw->w - iw->bl - iw->br) / 8, (iw->h - iw->bt - iw->bb) / 8);
    con_clear_cells(c, 0, c->cols * c->rows);
    consoles[slot] = c;
    return c->port;
}

void *con_of_port(uint32_t port)
{
    for (int i = 0; port && i < MAXCON; i++) if (consoles[i] && consoles[i]->port == port) return consoles[i];
    return NULL;
}

/* the program closes the window first: the console stays, without it */
static void con_window_closing(iwin_t *iw)
{
    console_t *c = con_of(iw);
    if (c && c->borrowed) { c->iw = NULL; c->closed = 1; }
}

/* ------------------------------------------------------------------ */
/* console.device on a program's own window (OpenDevice unit 0, 1 or 3
 * with io_Data = the Window): the same grid of cells, always raw. CMD_WRITE
 * draws, CMD_READ gets the keys (as RAW: gives them, special keys as CSI
 * sequences), waiting for them when there are none; the unit is a ConUnit
 * with the window, the cursor and the size in characters. MEmacs is one. */

#define CU_WINDOW 34
#define CU_XCP 38
#define CU_YCP 40
#define CU_XMAX 42
#define CU_YMAX 44
#define CU_XRSIZE 46
#define CU_YRSIZE 48
#define CU_SIZE 296

static console_t *condev_of(uint32_t unit)
{
    for (int i = 0; unit && i < MAXCON; i++) if (consoles[i] && consoles[i]->unit == unit) return consoles[i];
    return NULL;
}

/* the ConUnit's cursor and size, as the program may read them */
static void condev_sync(console_t *c)
{
    wr16(c->unit + CU_XCP, (uint32_t)c->cx); wr16(c->unit + CU_YCP, (uint32_t)c->cy);
    wr16(c->unit + CU_XMAX, (uint32_t)(c->cols - 1)); wr16(c->unit + CU_YMAX, (uint32_t)(c->rows - 1));
}

int condev_open(uint32_t io)
{
    uint32_t win = rd32(io + IO_DATA);
    iwin_t *iw = win ? find_win(win) : NULL;
    if (!iw || con_of(iw)) return 0;
    int slot = -1;
    for (int i = 0; i < MAXCON && slot < 0; i++) if (!consoles[i]) slot = i;
    if (slot < 0) return 0;
    console_t *c = calloc(1, sizeof *c);
    c->iw = iw;
    c->borrowed = 1;
    c->owner = g_this_task;
    c->raw = 1;
    c->cursor_on = 1;
    c->pen_fg = 1;
    c->unit = mem_alloc(CU_SIZE, MEMF_PUBLIC | MEMF_CLEAR);
    list_init(c->unit + 20);                       /* its MsgPort's list */
    wr32(c->unit + CU_WINDOW, win);
    wr16(c->unit + CU_XRSIZE, 8); wr16(c->unit + CU_YRSIZE, 8);
    con_resize_grid(c, (iw->w - iw->bl - iw->br) / 8, (iw->h - iw->bt - iw->bb) / 8);
    con_clear_cells(c, 0, c->cols * c->rows);
    condev_sync(c);
    consoles[slot] = c;
    wr32(io + IO_UNIT, c->unit);
    return 1;
}

/* waiting reads get what has been typed */
static void condev_feed(console_t *c)
{
    while (c->nreads && c->nin) {
        uint32_t io = c->reads[0];
        int n = (int)rd32(io + IO_LENGTH), k = n < c->nin ? n : c->nin;
        for (int i = 0; i < k; i++) wr8(rd32(io + IO_DATA) + (uint32_t)i, c->in[i]);
        memmove(c->in, c->in + k, (size_t)(c->nin - k));
        c->nin -= k;
        wr32(io + IO_ACTUAL, (uint32_t)k);
        wr8(io + IO_ERROR, 0);
        memmove(c->reads, c->reads + 1, (size_t)--c->nreads * sizeof *c->reads);
        exec_reply_msg(io);
    }
}

/* BeginIO for such a unit; 0 if the unit is not one */
int condev_beginio(uint32_t io)
{
    console_t *c = condev_of(rd32(io + IO_UNIT));
    if (!c) return 0;
    uint32_t cmd = rd16(io + IO_COMMAND), buf = rd32(io + IO_DATA);
    int32_t len = (int32_t)rd32(io + IO_LENGTH);
    wr8(io + IO_ERROR, 0);
    wr32(io + IO_ACTUAL, 0);
    switch (cmd) {
    case 3: {                                      /* CMD_WRITE: -1 for a NUL-terminated string */
        if (len < 0) for (len = 0; mem_valid(buf + (uint32_t)len, 1) && rd8(buf + (uint32_t)len); len++) ;
        if (!c->iw || c->closed || !mem_valid(buf, (uint32_t)(len ? len : 1))) break;
        uint8_t *tmp = malloc((size_t)len + 1);
        for (int32_t i = 0; i < len; i++) tmp[i] = (uint8_t)rd8(buf + (uint32_t)i);
        con_write(c, tmp, (size_t)len);
        free(tmp);
        wr32(io + IO_ACTUAL, (uint32_t)len);
        condev_sync(c);
        break;
    }
    case 2:                                        /* CMD_READ */
        if (len <= 0 || !mem_valid(buf, (uint32_t)len)) break;
        if (rd8(io + IO_FLAGS) & 1) {              /* DoIO: until there is something */
            while (!c->nin && !c->closed && !(rd32(g_this_task + TC_SIGRECVD) & SIGBREAKF_CTRL_C)) exec_sleep_us(20000);
            int k = len < c->nin ? len : c->nin;
            for (int i = 0; i < k; i++) wr8(buf + (uint32_t)i, c->in[i]);
            memmove(c->in, c->in + k, (size_t)(c->nin - k));
            c->nin -= k;
            wr32(io + IO_ACTUAL, (uint32_t)k);
            break;
        }
        if (c->nreads < 16) {                      /* SendIO: replied when keys come */
            wr8(io + LN_TYPE, NT_MESSAGE);
            c->reads[c->nreads++] = io;
            condev_feed(c);
        } else wr8(io + IO_ERROR, 0xFF);
        break;
    case 5: c->nin = 0; break;                     /* CMD_CLEAR: the keys not read yet */
    case 9: case 11:                               /* CD_ASKKEYMAP, CD_ASKDEFAULTKEYMAP */
        if (mem_valid(buf, 32)) for (uint32_t i = 0; i < 32; i += 4) wr32(buf + i, rd32(keymap_struct() + i));
        wr32(io + IO_ACTUAL, 32);
        break;
    case 1: case 4: case 8: case 10: case 12:      /* CMD_RESET/UPDATE/FLUSH, CD_SETKEYMAP, CD_SETDEFAULTKEYMAP */
        break;
    default:
        wr8(io + IO_ERROR, 0xFD);                  /* IOERR_NOCMD */
    }
    return 1;
}

/* a read still waiting for keys? */
int condev_pending(uint32_t io)
{
    console_t *c = condev_of(rd32(io + IO_UNIT));
    for (int i = 0; c && i < c->nreads; i++) if (c->reads[i] == io) return 1;
    return 0;
}

/* AbortIO: a waiting read comes back with IOERR_ABORTED */
int condev_abort(uint32_t io)
{
    console_t *c = condev_of(rd32(io + IO_UNIT));
    for (int i = 0; c && i < c->nreads; i++)
        if (c->reads[i] == io) {
            memmove(c->reads + i, c->reads + i + 1, (size_t)(--c->nreads - i) * sizeof *c->reads);
            wr8(io + IO_ERROR, (uint32_t)-2);
            exec_reply_msg(io);
            return 1;
        }
    return 0;
}

/* CloseDevice: the window stays, it is the program's */
void condev_close(uint32_t io)
{
    console_t *c = condev_of(rd32(io + IO_UNIT));
    if (!c) return;
    while (c->nreads) condev_abort(c->reads[0]);
    con_cursor(c, 0);
    for (int i = 0; i < MAXCON; i++) if (consoles[i] == c) consoles[i] = NULL;
    mem_free(c->unit, CU_SIZE);
    free(c->ch); free(c->fg); free(c->bg); free(c->st);
    free(c);
    wr32(io + IO_UNIT, 0);
}
