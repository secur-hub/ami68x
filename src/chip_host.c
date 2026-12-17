/* The CIAs and the game ports for programs that run on the Workbench and
 * still read the hardware (not in WHDLoad mode: whd_chips.c, whd_input.c).
 *
 * Small Workbench games (MiniArcanoid, from Aminet) open their window like
 * any program and then read the fire buttons on CIA-A's port A ($BFE001),
 * the joystick in JOY1DAT and the right mouse button in POTGOR, as many
 * Amiga programs did. The CIA page ($BFD000-$BFEFFF) stays unmapped, as the
 * custom chips' page: an access faults and is done here (chip_custom.c).
 *
 * What they read comes from the host: the mouse buttons wherever the
 * pointer is (left on PRA bit 6, right on POTGOR's DATLY), the first game
 * controller on port 1 (directions in JOY1DAT, fire on PRA bit 7, the second
 * button on POTGOR's DATRY), and, while an ami68x window has the keyboard,
 * the cursor keys, Ctrl and right Alt as that joystick too (the keys also
 * reach the window as keys). JOY0DAT counts the host pointer's movement.
 * The timers run at the E clock and the TOD counters at 50 Hz (CIA-A) and
 * the line rate (CIA-B), from the host's clock; other registers keep what
 * was written. Nothing else of the chips is there: no interrupts, no
 * serial port, no disk. */
#include "chip.h"
#include "display.h"
#include <stdint.h>
#include <string.h>
#include <time.h>
#include <sys/time.h>

static uint8_t reg[2][16];      /* [0] CIA-A ($BFE001, odd), [1] CIA-B ($BFD000, even) */

static uint64_t host_us(void)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (uint64_t)tv.tv_sec * 1000000u + (uint64_t)tv.tv_usec;
}

static int port1(void)          /* DJ_* bits */
{
    return disp_joy() | disp_keys_joy();
}

static uint8_t cia_rd(uint32_t ga)
{
    int b = (ga & 0xF000) == 0xD000, r = (ga >> 8) & 15;
    uint64_t us = host_us();
    uint32_t e = (uint32_t)(us * 709379u / 1000000u);        /* E clock ticks */
    switch (r) {
    case 0x0:
        if (!b) {                                              /* PRA: /FIR1, /FIR0, /RDY, /TK0, /WPRO, /CHNG, LED, OVL */
            int btn = disp_buttons_global(), in = 0xFC;
            if (btn & 1) in &= ~0x40;
            if (port1() & DJ_FIRE) in &= ~0x80;
            return (uint8_t)((in & ~reg[0][2]) | (reg[0][0] & reg[0][2]));
        }
        return (uint8_t)((0xFF & ~reg[1][2]) | (reg[1][0] & reg[1][2]));   /* serial and parallel lines: high */
    case 0x1: return (uint8_t)((0xFF & ~reg[b][3]) | (reg[b][1] & reg[b][3]));   /* PRB */
    case 0x4: return (uint8_t)~e;                              /* timer A, counting down */
    case 0x5: return (uint8_t)(~e >> 8);
    case 0x6: return (uint8_t)(~e >> 3);                       /* timer B */
    case 0x7: return (uint8_t)(~e >> 11);
    case 0x8: case 0x9: case 0xA: {                            /* TOD: frames (CIA-A), lines (CIA-B) */
        uint32_t t = b ? (uint32_t)(us * 15625u / 1000000u) : (uint32_t)(us / 20000u);
        return (uint8_t)(t >> ((r - 8) * 8));
    }
    case 0xC: return 0xFF;                                     /* SDR: no key from here */
    case 0xD: return 0;                                        /* ICR: nothing pending */
    }
    return reg[b][r];
}

static void cia_wr(uint32_t ga, uint8_t v)
{
    int b = (ga & 0xF000) == 0xD000, r = (ga >> 8) & 15;
    reg[b][r] = v;
}

static uint16_t input_rd(uint32_t r)
{
    if (r == 0x00A) {                                          /* JOY0DAT: the pointer's movement */
        int gx, gy;
        disp_mouse_global(NULL, 0, 0, &gx, &gy);
        return (uint16_t)((gy & 0xFF) << 8 | (gx & 0xFF));
    }
    if (r == 0x00C) {                                          /* JOY1DAT: the joystick */
        int j = port1();
        uint16_t v = 0;
        if (j & DJ_RIGHT) v |= 0x0002;
        if (j & DJ_LEFT) v |= 0x0200;
        if (!!(j & DJ_DOWN) ^ !!(v & 0x0002)) v |= 0x0001;
        if (!!(j & DJ_UP) ^ !!(v & 0x0200)) v |= 0x0100;
        return v;
    }
    uint16_t v = 0xFF00;                                       /* POTGOR: the buttons up */
    if (disp_buttons_global() & 2) v &= (uint16_t)~0x0400;    /* right mouse button: DATLY */
    if (disp_buttons_global() & 4) v &= (uint16_t)~0x0100;    /* middle: DATLX */
    if (port1() & DJ_FIRE2) v &= (uint16_t)~0x4000;           /* port 1's second button: DATRY */
    return v;
}

/* lowlevel.library's ReadJoyPort: port 0 the mouse, port 1 a joystick or
 * a game controller (a host pad with the CD32's seven buttons) */
uint32_t chip_host_joyport(int port)
{
    if (port == 0) {
        int b = disp_buttons_global();
        uint32_t v = 0x20000000u | input_rd(0x00A);            /* JP_TYPE_MOUSE, the counters */
        if (b & 1) v |= 1u << 22;                              /* JPF_BUTTON_RED: left */
        if (b & 2) v |= 1u << 23;                              /* JPF_BUTTON_BLUE: right */
        if (b & 4) v |= 1u << 17;                              /* the middle one: PLAY */
        return v;
    }
    if (port != 1) return 0;                                   /* JP_TYPE_NOTAVAIL */
    int j = port1();
    uint32_t v = (j & DJ_PAD) ? 0x10000000u : 0x30000000u;    /* JP_TYPE_GAMECTLR, JP_TYPE_JOYSTK */
    if (j & DJ_UP) v |= 8;
    if (j & DJ_DOWN) v |= 4;
    if (j & DJ_LEFT) v |= 2;
    if (j & DJ_RIGHT) v |= 1;
    if (j & DJ_FIRE) v |= 1u << 22;
    if (j & DJ_FIRE2) v |= 1u << 23;
    if (j & DJ_YELLOW) v |= 1u << 21;
    if (j & DJ_GREEN) v |= 1u << 20;
    if (j & DJ_FWD) v |= 1u << 19;
    if (j & DJ_REV) v |= 1u << 18;
    if (j & DJ_PLAY) v |= 1u << 17;
    return v;
}

void chip_host_init(void)
{
    memset(reg, 0, sizeof reg);
    reg[0][0] = 0x03; reg[0][2] = 0x03;                       /* LED and OVL: outputs */
    g_cia_rd = cia_rd;
    g_cia_wr = cia_wr;
    g_input_rd = input_rd;
}
