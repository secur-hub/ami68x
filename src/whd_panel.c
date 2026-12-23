/* WHDLoad mode: the panel of the saved states (WHDLOAD.md §25), over the
 * game's picture while the game waits.
 *
 * "Save state" and "Load state" open the six slots under their button:
 * number, picture, date. Saving over a state and loading one ask first, in
 * the panel; an empty slot is saved to at once. The same panel asks, before
 * the game starts, whether to go on from the last state saved.
 *
 * Only what is drawn and what the events do is here: whd_display.c runs the
 * panel (its loop, in place of the game's frames) and does what was chosen.
 * All in output pixels, u of them a unit (a letter is 8 units wide), as big
 * as the window lets it be; in a window too small for the pictures the
 * slots are a list. */
#include "whd.h"
#include "display.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { H_OUT, H_SLOT1, H_YES = H_SLOT1 + WHD_SLOTS, H_NO, H_BOX, H_BODY, H_COUNT };
enum { TW = 128, TH = 96, PAD = 10, GW = 3 * TW + 4 * PAD, GH = 292, LW = 176 };   /* units */

/* the toolbar's greys, the yellow of its messages */
enum { C_PANEL = 0x2A2D34, C_EDGE = 0x6A707C, C_WELL = 0x16181D, C_CELL = 0x3C414C, C_BTN = 0x444852, C_FOCUS = 0x3A5C9C,
       C_TEXT = 0xF0F0F0, C_DIM = 0xA4AAB6, C_MARK = 0xFFD860 };

static struct {
    int op;                             /* WHD_PANEL_* */
    int done, slot;                     /* over; the slot chosen, 0 none */
    int confirm;                        /* the slot it asks about, 0: the slots are shown */
    int sel, focus, down;               /* the slot under the keys, the button (0 yes, 1 no, 2 the box), what was pressed */
    int always;                         /* the box is ticked */
    int last;                           /* the last slot used */
    int any;                            /* there is a state that can be loaded */
    int ready;                          /* the pictures are the display's */
    whd_slot_t s[WHD_SLOTS + 1];
    struct { int x, y, w, h; } r[H_COUNT];   /* where each thing was drawn last */
} P;

static const char *T(const char *it, const char *en) { return g_whd.it ? it : en; }
#define ALPHA(c) (0xFF000000u | (uint32_t)(c))

static void when(int n, char *out, size_t max)
{
    time_t t = (time_t)(P.s[n].when / 1000);
    struct tm *tm = localtime(&t);
    if (!tm || !strftime(out, max, T("%d/%m/%Y %H:%M", "%Y-%m-%d %H:%M"), tm)) snprintf(out, max, "?");
}

static int can(int n) { return P.op == WHD_PANEL_SAVE || P.s[n].st == WHD_SLOT_OK; }

static void start_at(int op)
{
    P.op = op;
    P.confirm = P.focus = P.down = 0;
    P.sel = P.last && can(P.last) ? P.last : 0;
    for (int n = 1; n <= WHD_SLOTS && !P.sel; n++) if (can(n)) P.sel = n;
}

void whd_panel_open(int op)
{
    memset(&P, 0, sizeof P);
    for (int n = 1; n <= WHD_SLOTS; n++) {
        whd_state_slot(n, &P.s[n], 0);
        if (P.s[n].st == WHD_SLOT_OK) P.any = 1;
    }
    P.last = whd_state_last(P.s);
    start_at(op);
}

/* the question at the start about slot n, whose data s is (kept until whd_panel_close) */
void whd_panel_ask(int n, const whd_slot_t *s)
{
    memset(&P, 0, sizeof P);
    P.op = WHD_PANEL_ASK;
    P.sel = P.last = P.confirm = n;
    P.s[n] = *s;
}

int whd_panel_done(void) { return P.done; }
void whd_panel_cancel(void) { P.done = 1; P.slot = P.always = 0; }

int whd_panel_close(int *always)
{
    if (always) *always = P.always;
    for (int n = 1; n <= WHD_SLOTS; n++) { free(P.s[n].thumb); P.s[n].thumb = NULL; }
    return P.slot;
}

/* ---- drawing ---- */

static int u;                           /* output pixels a unit */

static int width(const char *t) { return (int)strlen(t) * 8 * u; }

static void frame(disp_t *d, int x, int y, int w, int h, int n, int c)
{
    disp_ui_fill(d, x, y, w, n, ALPHA(c));
    disp_ui_fill(d, x, y + h - n, w, n, ALPHA(c));
    disp_ui_fill(d, x, y + n, n, h - 2 * n, ALPHA(c));
    disp_ui_fill(d, x + w - n, y + n, n, h - 2 * n, ALPHA(c));
}

static void spot(int i, int x, int y, int w, int h) { P.r[i].x = x; P.r[i].y = y; P.r[i].w = w; P.r[i].h = h; }

/* t in lines of at most cols letters, broken at spaces; drawn if d. How many */
static int wrapped(disp_t *d, const char *t, int x, int y, int cols, int c)
{
    int n = 0;
    while (*t) {
        int l = (int)strlen(t);
        if (l > cols) {
            l = cols;
            while (l > 0 && t[l] != ' ') l--;
            if (!l) l = cols;
        }
        char line[96];
        snprintf(line, sizeof line, "%.*s", l, t);
        if (d) disp_ui_text(d, line, x, y + n * 12 * u, 8 * u, (uint32_t)c);
        n++;
        t += l;
        while (*t == ' ') t++;
    }
    return n;
}

static const char *slot_says(int n)
{
    switch (P.s[n].st) {
    case WHD_SLOT_EMPTY: return T("vuoto", "empty");
    case WHD_SLOT_VERSION: return T("altra versione", "other version");
    case WHD_SLOT_GAME: return T("altro gioco", "other game");
    case WHD_SLOT_BAD: return T("rovinato", "damaged");
    }
    return P.s[n].thumb ? "" : T("senza immagine", "no picture");
}

/* the slot's picture in w x h, its proportions kept; or why there is none */
static void picture(disp_t *d, int n, int x, int y, int w, int h, int dim)
{
    const whd_slot_t *s = &P.s[n];
    disp_ui_fill(d, x, y, w, h, ALPHA(C_WELL));
    if (s->thumb && s->st == WHD_SLOT_OK) {
        int iw = w, ih = s->th * w / s->tw;
        if (ih > h) { ih = h; iw = s->tw * h / s->th; }
        disp_ui_image(d, n, x + (w - iw) / 2, y + (h - ih) / 2, iw, ih);
    } else {
        const char *t = slot_says(n);
        disp_ui_text(d, t, x + (w - width(t)) / 2, y + (h - 8 * u) / 2, 8 * u, dim ? 0x6C727E : C_DIM);
    }
}

static void button(disp_t *d, int i, int foc, int x, int y, int w, const char *t)
{
    int h = 22 * u;
    spot(i, x, y, w, h);
    disp_ui_fill(d, x, y, w, h, ALPHA(foc ? C_FOCUS : C_BTN));
    frame(d, x, y, w, h, u, foc ? 0x9CB8EC : C_EDGE);
    disp_ui_text(d, t, x + (w - width(t)) / 2, y + (h - 8 * u) / 2, 8 * u, C_TEXT);
}

/* the panel's box; where it goes: under its button, or in the middle */
static void body(disp_t *d, int w, int h, int top, int pw, int ph, int *x, int *y)
{
    int bx, by;
    *x = (w - pw) / 2;
    *y = top + (h - top - ph) / 2;
    if (P.op != WHD_PANEL_ASK && disp_ui_tool(d, P.op == WHD_PANEL_SAVE ? 0 : 1, &bx, &by)) { *x = bx; *y = by + 3 * u; }
    if (*x > w - pw - 4) *x = w - pw - 4;
    if (*y > h - ph - 4) *y = h - ph - 4;
    if (*x < 0) *x = 0;
    if (*y < top) *y = top;
    spot(H_BODY, *x, *y, pw, ph);
    disp_ui_fill(d, *x + 4 * u, *y + 4 * u, pw, ph, 0x70000000u);
    disp_ui_fill(d, *x, *y, pw, ph, ALPHA(C_PANEL));
    frame(d, *x, *y, pw, ph, u, C_EDGE);
}

static void draw_slots(disp_t *d, int w, int h, int top, int big)
{
    int x, y, pw = (big ? GW : LW) * u, ph = (big ? GH : PAD + 8 + 6 + WHD_SLOTS * 14 + 6) * u;
    body(d, w, h, top, pw, ph, &x, &y);
    const char *title = P.op == WHD_PANEL_SAVE ? T("Salva stato", "Save state") : T("Carica stato", "Load state");
    const char *right = T("gioco in pausa", "game paused");
    disp_ui_text(d, title, x + PAD * u, y + PAD * u, 8 * u, C_TEXT);
    if (big) disp_ui_text(d, right, x + pw - PAD * u - width(right), y + PAD * u, 8 * u, C_DIM);
    for (int n = 1; n <= WHD_SLOTS; n++) {
        const whd_slot_t *s = &P.s[n];
        int ok = can(n), sel = n == P.sel, last = n == P.last;
        char date[40] = "", num[2] = { (char)('0' + n), 0 };
        if (s->st != WHD_SLOT_EMPTY) when(n, date, sizeof date);
        if (!big) {
            int cy = y + (PAD + 8 + 6 + (n - 1) * 14) * u;
            spot(H_SLOT1 + n - 1, x + 2 * u, cy, pw - 4 * u, 14 * u);
            if (sel) disp_ui_fill(d, x + 2 * u, cy, pw - 4 * u, 14 * u, ALPHA(C_FOCUS));
            disp_ui_text(d, num, x + PAD * u, cy + 3 * u, 8 * u, last ? C_MARK : ok ? C_TEXT : C_DIM);
            disp_ui_text(d, s->st == WHD_SLOT_OK ? date : slot_says(n), x + (PAD + 20) * u, cy + 3 * u, 8 * u, ok ? C_TEXT : C_DIM);
            continue;
        }
        int cx = x + (PAD + (n - 1) % 3 * (TW + PAD)) * u, cy = y + (28 + (n - 1) / 3 * (TH + 28)) * u;
        spot(H_SLOT1 + n - 1, cx - 4 * u, cy - 4 * u, (TW + 8) * u, (TH + 24) * u);
        if (sel) {
            disp_ui_fill(d, cx - 4 * u, cy - 4 * u, (TW + 8) * u, (TH + 24) * u, ALPHA(C_CELL));
            frame(d, cx - 4 * u, cy - 4 * u, (TW + 8) * u, (TH + 24) * u, u, C_MARK);
        }
        picture(d, n, cx, cy, TW * u, TH * u, !ok);
        disp_ui_fill(d, cx, cy, 14 * u, 14 * u, ALPHA(C_PANEL));
        disp_ui_text(d, num, cx + 3 * u, cy + 3 * u, 8 * u, ok ? C_TEXT : C_DIM);
        if (last) {
            const char *t = T("ultimo", "last");
            disp_ui_fill(d, cx + TW * u - width(t) - 6 * u, cy, width(t) + 6 * u, 14 * u, ALPHA(C_MARK));
            disp_ui_text(d, t, cx + TW * u - width(t) - 3 * u, cy + 3 * u, 8 * u, 0x202020);
        }
        disp_ui_text(d, date, cx + (TW * u - width(date)) / 2, cy + (TH + 6) * u, 8 * u, ok ? C_TEXT : C_DIM);
    }
    if (!big) return;
    const char *foot = P.op == WHD_PANEL_LOAD && !P.any ? T("Nessuno stato salvato per questo gioco", "No state saved for this game")
                                                        : T("1-6, o frecce e Invio. Esc chiude", "1-6, or arrows and Enter. Esc closes");
    disp_ui_text(d, foot, x + PAD * u, y + ph - (PAD + 8) * u, 8 * u, C_DIM);
}

/* the question about slot P.confirm: save over it, load it, or go on from it at the start */
static void draw_question(disp_t *d, int w, int h, int top, int big)
{
    char q[160], date[40];
    int n = P.confirm, ask = P.op == WHD_PANEL_ASK, x, y;
    when(n, date, sizeof date);
    if (ask) snprintf(q, sizeof q, "%s", T("Riprendere dall'ultimo stato salvato?", "Resume from the last saved state?"));
    else if (P.op == WHD_PANEL_SAVE) snprintf(q, sizeof q, T("Sostituire lo stato del %s?", "Replace the state of %s?"), date);
    else snprintf(q, sizeof q, T("Caricare lo stato %d? La partita in corso si perde.", "Load state %d? The game in progress is lost."), n);
    const char *yes = ask ? T("Riprendi", "Resume") : P.op == WHD_PANEL_SAVE ? T("Sostituisci", "Replace") : T("Carica", "Load");
    const char *no = ask ? T("Dall'inizio", "From the start") : T("Annulla", "Cancel");
    const char *always = T("Fai sempre cos\xEC per tutti i giochi", "Always do this, for every game");
    const char *where = T("Si cambia nelle Impostazioni di ami68x", "To change it: the ami68x settings");
    char what[64];
    snprintf(what, sizeof what, T("Stato %d", "State %d"), n);

    int pw = (big ? GW : LW) * u, iw = 192 * u, ih = 144 * u;
    int cols = (big ? GW - 192 - 3 * PAD : LW - 2 * PAD) / 8, bcols = (LW - 2 * PAD - 18) / 8;
    int lines = wrapped(NULL, q, 0, 0, cols, 0), blines = big ? 2 : wrapped(NULL, always, 0, 0, bcols, 0);
    int ph = big ? (ask ? PAD + 144 + 14 + 24 + PAD + 4 : PAD + 144 + PAD) * u
                 : (PAD + lines * 12 + 14 + 6 + 2 * 26 + (ask ? blines * 12 + 6 : 0) + PAD) * u;
    body(d, w, h, top, pw, ph, &x, &y);
    int tx = x + PAD * u, ty = y + PAD * u;
    if (big) {
        picture(d, n, tx, ty, iw, ih, 0);
        frame(d, tx, ty, iw, ih, u, C_EDGE);
        tx += iw + PAD * u;
        ty += 4 * u;
    }
    wrapped(d, q, tx, ty, cols, C_TEXT);
    ty += (lines * 12 + 2) * u;
    if (ask || P.op == WHD_PANEL_LOAD) {
        if (big) {
            ty += 6 * u;
            disp_ui_text(d, what, tx, ty, 8 * u, C_DIM);
            ty += 12 * u;
        }
        disp_ui_text(d, date, tx, ty, 8 * u, C_DIM);
    } else disp_ui_text(d, what, tx, ty + (big ? 6 * u : 0), 8 * u, C_DIM);
    int bw = (int)(strlen(yes) > strlen(no) ? strlen(yes) : strlen(no)) * 8 * u + 24 * u;
    if (big) {                                        /* the buttons one over the other, at the picture's foot */
        int bx = x + pw - PAD * u - bw, by = y + (PAD + 144 - 22) * u;
        button(d, H_NO, P.focus == 1, bx, by, bw, no);
        button(d, H_YES, P.focus == 0, bx, by - 28 * u, bw, yes);
        tx = x + PAD * u;
        ty = y + (PAD + 144 + 14) * u;
    } else {
        ty += 18 * u;
        bw = pw - 2 * PAD * u;
        button(d, H_YES, P.focus == 0, tx, ty, bw, yes);
        button(d, H_NO, P.focus == 1, tx, ty + 26 * u, bw, no);
        ty += (2 * 26 + 4) * u;
    }
    if (!ask) return;
    spot(H_BOX, tx, ty - 2 * u, pw - 2 * PAD * u, (blines * 12 + 2) * u);
    disp_ui_fill(d, tx, ty - 2 * u, 12 * u, 12 * u, ALPHA(C_WELL));
    frame(d, tx, ty - 2 * u, 12 * u, 12 * u, u, P.focus == 2 ? 0x9CB8EC : C_EDGE);
    if (P.always) disp_ui_fill(d, tx + 3 * u, ty + u, 6 * u, 6 * u, ALPHA(C_MARK));
    if (big) {
        disp_ui_text(d, always, tx + 18 * u, ty, 8 * u, C_TEXT);
        disp_ui_text(d, where, tx + 18 * u, ty + 14 * u, 8 * u, C_DIM);
    } else wrapped(d, always, tx + 18 * u, ty, bcols, C_TEXT);
}

void whd_panel_draw(disp_t *d, int w, int h, int top, void *ud)
{
    (void)ud;
    if (!P.ready) {
        for (int n = 1; n <= WHD_SLOTS; n++) if (P.s[n].thumb) disp_ui_picture(d, n, P.s[n].thumb, P.s[n].tw, P.s[n].th);
        P.ready = 1;
    }
    memset(P.r, 0, sizeof P.r);
    disp_ui_fill(d, 0, top, w, h - top, 0x70000000u);              /* the game waits: darker */
    /* as big as two thirds of the window allow; under its smallest size, no pictures */
    u = 1;
    while (u < 5 && GW * (u + 1) * 3 <= w * 2 && GH * (u + 1) * 5 <= (h - top) * 4) u++;
    int big = GW * u + 8 <= w && GH * u + 8 <= h - top;
    if (P.confirm) draw_question(d, w, h, top, big);
    else draw_slots(d, w, h, top, big);
}

/* ---- what the events do ---- */

static int hit(int x, int y)
{
    for (int i = 1; i < H_COUNT; i++)
        if (P.r[i].w && x >= P.r[i].x && x < P.r[i].x + P.r[i].w && y >= P.r[i].y && y < P.r[i].y + P.r[i].h) return i;
    return H_OUT;
}

static void finish(int slot) { P.done = 1; P.slot = slot; }

static void pick(int n)
{
    if (n < 1 || !can(n)) return;
    P.sel = n;
    if (P.op == WHD_PANEL_SAVE && P.s[n].st == WHD_SLOT_EMPTY) finish(n);   /* nothing to lose */
    else { P.confirm = n; P.focus = 0; }
}

static void act(int i)
{
    if (i >= H_SLOT1 && i < H_SLOT1 + WHD_SLOTS) pick(i - H_SLOT1 + 1);
    else if (i == H_YES) finish(P.confirm);
    else if (i == H_NO) { if (P.op == WHD_PANEL_ASK) finish(0); else P.confirm = 0; }
    else if (i == H_BOX) P.always = !P.always;
}

/* the next slot that can be chosen, by steps of by, from sel */
static void move(int by)
{
    for (int n = P.sel + by; n >= 1 && n <= WHD_SLOTS; n += by)
        if (can(n)) { P.sel = n; return; }
}

static void key(int raw)
{
    static const uint8_t pad[6] = { 0x1D, 0x1E, 0x1F, 0x2D, 0x2E, 0x2F };   /* the keypad's 1-6 */
    int up = raw == 0x4C, dn = raw == 0x4D, rt = raw == 0x4E, lf = raw == 0x4F, enter = raw == 0x44 || raw == 0x43, esc = raw == 0x45;
    if (P.confirm) {
        int ask = P.op == WHD_PANEL_ASK;
        if (enter) act(H_YES + P.focus);
        else if (esc) act(H_NO);
        else if (ask && raw == 0x40) act(H_BOX);                          /* space */
        else if (up || lf) { if (P.focus) P.focus--; }
        else if (dn || rt || raw == 0x42) P.focus = P.focus < (ask ? 2 : 1) ? P.focus + 1 : raw == 0x42 ? 0 : P.focus;
        return;
    }
    for (int n = 1; n <= WHD_SLOTS; n++) if (raw == n || raw == pad[n - 1]) { pick(n); return; }
    if (enter) pick(P.sel);
    else if (esc) finish(0);
    else if (rt) move(1);
    else if (lf) move(-1);
    else if (up || dn) {
        int list = P.r[H_SLOT1 + 1].x == P.r[H_SLOT1].x, n = P.sel + (dn ? 3 : -3);
        if (list) move(dn ? 1 : -1);
        else if (n >= 1 && n <= WHD_SLOTS && can(n)) P.sel = n;
    }
}

void whd_panel_event(disp_t *d, const void *ev)
{
    const disp_event_t *e = ev;
    int i;
    switch (e->type) {
    case DE_MOTION:
        i = hit(e->x, e->y);
        if (i >= H_SLOT1 && i < H_SLOT1 + WHD_SLOTS && can(i - H_SLOT1 + 1)) P.sel = i - H_SLOT1 + 1;
        if (i == H_YES || i == H_NO || i == H_BOX) P.focus = i - H_YES;
        break;
    case DE_BUTTON:
        if (e->button != 1) break;
        i = hit(e->x, e->y);
        if (!e->down) { if (i && i == P.down) act(i); P.down = 0; break; }
        P.down = i;
        if (i || P.op == WHD_PANEL_ASK) break;
        /* outside: closed; on the other button of the toolbar: its panel */
        i = disp_ui_tool_at(d, e->x, e->y);
        if ((i == 0 && P.op == WHD_PANEL_LOAD) || (i == 1 && P.op == WHD_PANEL_SAVE)) start_at(i ? WHD_PANEL_LOAD : WHD_PANEL_SAVE);
        else finish(0);
        break;
    case DE_KEY:
        if (e->down) key(e->rawkey);
        break;
    }
}
