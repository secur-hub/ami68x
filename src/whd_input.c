/* WHDLoad mode, M7: joystick and mouse (WHDLOAD.md).
 *
 * Port 0 (the mouse port): the host mouse over the window. Its movement
 * counts in JOY0DAT (one count a lores pixel or a line), the left button
 * on CIA-A PRA bit 6, the right one on POTGOR's DATLY (bit 10), the middle
 * one on DATLX (bit 8).
 * Port 1 (the joystick port): the host's first game controller or
 * joystick (stick or d-pad, A fire, B the second button, Start), and with
 * the JoyKeys option the cursor keys with Ctrl as fire and right Alt as
 * the second button (those keys then do not reach the keyboard). The
 * directions in JOY1DAT as the hardware encodes them, fire on CIA-A PRA
 * bit 7, the second button on POTGOR's DATRY (bit 14).
 * Port 1 always answers as a CD32 pad (a pad is a two-button joystick
 * until a program shifts its buttons out, and some games, Super Street
 * Fighter II Turbo, read only that way): the fire button is red, the
 * second one blue. A game controller on the host (or a joystick with 4
 * buttons or more) has the pad's other buttons too: A red, B blue, X yellow, Y green, the shoulders reverse and
 * forward, Start play. Its seven buttons come out the way the pad sends
 * them: with POTGO driving pin 5 low (OUTRX set, DATRX clear) the pad
 * latches them, each rising edge of the fire line driven by CIA-A (DDRA
 * and PRA bit 7) shifts out the next one on pin 9 (POTGOR DATRY, low:
 * pressed): blue, red, yellow, green, forward, reverse, play, then a high
 * bit and low ones, which is how programs (lowlevel.library, the CD32
 * Slaves' ReadJoypad.s) tell a pad from a joystick.
 * resload_ReadJoyPort reads the same (g_whd.joy, g_whd.mouse; RJP_TYPE_GAMECTRL
 * with a pad).
 * For tests: AMI68X_WHDJOY="frame:bits,..." (DJ_* bits in hex, port 1)
 * and AMI68X_WHDMOUSE="frame:dx/dy/buttons,..." (buttons: 1 left, 2 right,
 * 4 middle). */
#include "whd.h"
#include "chip.h"
#include "display.h"
#include <stdlib.h>
#include <string.h>

#define RJ_RED    (1u << 22)
#define RJ_BLUE   (1u << 23)
#define RJ_YELLOW (1u << 21)
#define RJ_PLAY   (1u << 17)

static int mx, my;                      /* mouse counters */
static int fx, fy;                      /* host pixels not counted yet */
static int lx = -1, ly = -1;            /* last host position */
static int mb;                          /* mouse buttons: 1 left, 2 right, 4 middle */
static int mb_new, mb_up, mb_late;          /* pressed since the last frame; released before it saw them */
static int kj;                          /* JoyKeys: DJ_* bits from the keyboard */
static int sj = -1;                     /* scripted joystick (tests), -1 none */
static int bits;                        /* port 1 now: DJ_* */
static int held;                        /* DJ_* bits of the controller that are not the game's until released (whd_input_hold) */
static int pad_on;                      /* port 1's pad shifting (POTGO: pin 5 an output, low) */
static int pad_k;                       /* bits shifted out since */
static int pad_bits;                    /* latched: blue first, a set bit pressed */
static int pad_clk;                     /* the fire line as CIA-A drives it */

static struct { uint64_t frame; int kind, a, b, c; } script[256];
static int nscript, spos;

int whd_input_event(const void *ev)
{
    const disp_event_t *e = ev;
    switch (e->type) {
    case DE_MOTION:
        if (g_whd.grab) {                              /* the movement itself: the pointer does not move */
            fx += e->dx; fy += e->dy;
            mx += fx / 2; fx %= 2;
            my += fy / 2; fy %= 2;
            lx = -1;
            return 1;
        }
        if (lx >= 0) {
            fx += e->x - lx; fy += e->y - ly;
            mx += fx / 2; fx %= 2;                     /* hires pixels, two host rows a line */
            my += fy / 2; fy %= 2;
        }
        lx = e->x; ly = e->y;
        return 1;
    case DE_BUTTON: {
        int b = e->button == 1 ? 1 : e->button == 3 ? 2 : 4;
        /* a quick click, down and up between two frames: the program
         * still sees the button for one frame (The Settlers' right click) */
        if (e->down) { mb |= b; mb_new |= b; mb_up &= ~b; }
        else if (mb_new & b) mb_up |= b;
        else mb &= ~b;
        return 1;
    }
    case DE_KEY: {
        if (!g_whd.joykeys) return 0;
        int b = 0;
        switch (e->rawkey) {
        case 0x4C: b = DJ_UP; break;
        case 0x4D: b = DJ_DOWN; break;
        case 0x4E: b = DJ_RIGHT; break;
        case 0x4F: b = DJ_LEFT; break;
        case 0x63: b = DJ_FIRE; break;                 /* Ctrl */
        case 0x65: b = DJ_FIRE2; break;                /* right Alt */
        }
        if (!b) return 0;
        if (e->down) kj |= b; else kj &= ~b;
        return 1;
    }
    }
    return 0;
}

/* once a frame: the host's controller, and what the program reads */
void whd_input_frame(uint64_t frame)
{
    while (spos < nscript && script[spos].frame <= frame) {
        if (script[spos].kind == 0) sj = script[spos].a;
        else { mx += script[spos].a; my += script[spos].b; mb = script[spos].c; }
        spos++;
    }
    mb &= ~mb_late; mb_late = 0;
    int j1 = disp_joy();
    held &= j1;
    bits = (j1 & ~held) | kj | (sj > 0 ? sj : 0);
    g_whd.fire = (uint8_t)((mb & 1 ? 0x40 : 0) | (bits & DJ_FIRE ? 0x80 : 0));
    uint32_t j = 0;
    if (bits & DJ_UP) j |= 8;
    if (bits & DJ_DOWN) j |= 4;
    if (bits & DJ_LEFT) j |= 2;
    if (bits & DJ_RIGHT) j |= 1;
    if (bits & DJ_FIRE) j |= RJ_RED;
    if (bits & DJ_FIRE2) j |= RJ_BLUE;
    if (bits & DJ_PLAY) j |= RJ_PLAY;
    if (bits & DJ_YELLOW) j |= RJ_YELLOW;
    if (bits & DJ_GREEN) j |= 1u << 20;
    if (bits & DJ_FWD) j |= 1u << 19;
    if (bits & DJ_REV) j |= 1u << 18;
    if (bits & DJ_PAD) j |= 1u << 28;                  /* RJP_TYPE_GAMECTRL, not JOYSTK */
    g_whd.joy[1] = j;
    g_whd.joy[0] = (mb & 1 ? RJ_RED : 0) | (mb & 2 ? RJ_BLUE : 0) | (mb & 4 ? RJ_YELLOW : 0);
    g_whd.mouse = (uint16_t)((my & 0xFF) << 8 | (mx & 0xFF));
    mb_late = mb_up; mb_up = 0; mb_new = 0;
}

/* the game goes on after a panel (whd_display.c): the buttons that worked
 * it, still held, are not the game's, and the pointer moved without it */
void whd_input_hold(void)
{
    held = disp_joy() & ~DJ_PAD;
    lx = ly = -1;
    fx = fy = 0;
}

static uint16_t input_rd(uint32_t reg)
{
    switch (reg) {
    case 0x00A: return (uint16_t)((my & 0xFF) << 8 | (mx & 0xFF));   /* JOY0DAT: the mouse */
    case 0x00C: {                                                     /* JOY1DAT: the joystick */
        int r = !!(bits & DJ_RIGHT), l = !!(bits & DJ_LEFT), d = !!(bits & DJ_DOWN), u = !!(bits & DJ_UP);
        return (uint16_t)(l << 9 | (l ^ u) << 8 | r << 1 | (r ^ d));
    }
    case 0x016: {                                                     /* POTGOR: the second buttons */
        uint16_t v = 0xFF00;
        if (mb & 2) v &= (uint16_t)~0x0400;
        if (mb & 4) v &= (uint16_t)~0x0100;
        if (bits & DJ_FIRE2) v &= (uint16_t)~0x4000;
        if (pad_on) {                                  /* the pad's shift register on pin 9 */
            int low = pad_k < 7 ? (pad_bits >> pad_k) & 1 : pad_k > 7;
            v = (uint16_t)(low ? v & ~0x4000 : v | 0x4000);
        }
        return v;
    }
    }
    return 0;
}

/* POTGO written: pin 5 of port 1 an output and low puts the pad in shift
 * mode, latching its buttons */
void whd_input_potgo(uint16_t v)
{
    int on = (v & 0x2000) && !(v & 0x1000);
    if (on && !pad_on) {
        pad_k = 0;
        pad_bits = (bits & DJ_FIRE2 ? 1 : 0) | (bits & DJ_FIRE ? 2 : 0) | (bits & DJ_YELLOW ? 4 : 0)
                 | (bits & DJ_GREEN ? 8 : 0) | (bits & DJ_FWD ? 16 : 0) | (bits & DJ_REV ? 32 : 0)
                 | (bits & DJ_PLAY ? 64 : 0);
    }
    pad_on = on;
}

int whd_input_pad_shift(void) { return pad_on; }

/* CIA-A port A written: port 1's fire line, when driven, clocks the pad */
void whd_input_ciaa(uint8_t pra, uint8_t ddra)
{
    int clk = (ddra & 0x80) && (pra & 0x80);
    if (pad_on && clk && !pad_clk) pad_k++;
    pad_clk = clk;
}

void whd_input_setup(void)
{
    g_input_rd = input_rd;
    const char *s = getenv("AMI68X_WHDJOY");
    while (s && *s && nscript < 256) {
        char *e;
        script[nscript].frame = strtoull(s, &e, 10);
        if (*e != ':') break;
        script[nscript].kind = 0;
        script[nscript].a = (int)strtol(e + 1, &e, 16);
        nscript++;
        s = *e == ',' ? e + 1 : e;
    }
    s = getenv("AMI68X_WHDMOUSE");
    int n0 = nscript;
    while (s && *s && nscript < 256) {
        char *e;
        script[nscript].frame = strtoull(s, &e, 10);
        if (*e != ':') break;
        script[nscript].kind = 1;
        script[nscript].a = (int)strtol(e + 1, &e, 10);
        if (*e == '/') script[nscript].b = (int)strtol(e + 1, &e, 10);
        if (*e == '/') script[nscript].c = (int)strtol(e + 1, &e, 10);
        nscript++;
        s = *e == ',' ? e + 1 : e;
    }
    /* both lists in frame order */
    for (int i = n0; i < nscript; i++)
        for (int k = i; k > 0 && script[k - 1].frame > script[k].frame; k--) {
            __typeof__(script[0]) t = script[k]; script[k] = script[k - 1]; script[k - 1] = t;
        }
}

/* a state (whd_state.c): the mouse counters and the pad's shifting; the
 * buttons and the joystick stay as the host has them now */
void whd_input_state(whd_sio_t *s)
{
    WHD_SIO(s, mx); WHD_SIO(s, my);
    WHD_SIO(s, pad_on); WHD_SIO(s, pad_k); WHD_SIO(s, pad_bits); WHD_SIO(s, pad_clk);
    if (whd_sio_loading(s)) { lx = ly = -1; fx = fy = 0; }
}
