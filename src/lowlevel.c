/* lowlevel.library, served by ami68x (V40).
 *
 * The library of the CD32 and of games that want the joystick, the pad and
 * the keyboard without the input system. Workbench 3.1's own needs the
 * keyboard.device and the chips, so ami68x has its own (-L lowlevel.library
 * takes the one from disk all the same):
 *   ReadJoyPort      port 0 the mouse (its counters, left button red, right
 *                    blue), port 1 the host's game controller (a CD32 pad:
 *                    JP_TYPE_GAMECTLR with its seven buttons) or joystick, and
 *                    the cursor keys, Ctrl and right Alt while an ami68x
 *                    window has the keyboard (chip_host.c)
 *   GetKey, QueryKeys  the host keyboard now, by Amiga raw key codes
 *   GetLanguageSelection  the host's language (Italian or English)
 *   ElapsedTime      the E clock (709379 Hz) since the last call, 16.16 seconds
 *   SystemControlA   accepted: there is no system to take over
 * AddKBInt, AddTimerInt, AddVBlankInt and the timer calls give a handle and
 * are accepted, but their routines are not called: ami68x has no interrupts
 * outside WHDLoad mode (exec's AddIntServer does nothing either). */
#include "os.h"
#include "cpu.h"
#include "chip.h"
#include "display.h"
#include "util.h"
#include <sys/time.h>

NATIVE(ll_ReadJoyPort) { D(0) = chip_host_joyport((int)D(0)); return 0; }

NATIVE(ll_GetLanguageSelection) { D(0) = host_italian() ? 6 : 2; return 0; }   /* LANG_ITALIAN, LANG_ENGLISH */

NATIVE(ll_GetKey)
{
    int q, k = disp_key_now(&q);
    D(0) = (uint32_t)(q & 0xFF) << 16 | (k < 0 ? 0xFFu : (uint32_t)k);
    return 0;
}

NATIVE(ll_QueryKeys)
{
    uint32_t a = A(0);
    for (uint32_t i = 0; i < (D(1) & 0xFF); i++, a += 4)     /* struct KeyQuery: kq_KeyCode, kq_Pressed */
        wr16(a + 2, disp_rawkey_down(rd16(a)) ? 0xFFFF : 0);
    return 0;
}

/* a handle for the interrupts that never come */
NATIVE(ll_AddInt)
{
    uint32_t h = mem_alloc(8, MEMF_PUBLIC | MEMF_CLEAR);
    if (h) { wr32(h, A(0)); wr32(h + 4, A(1)); }
    D(0) = h;
    return 0;
}

NATIVE(ll_RemInt) { if (A(1)) mem_free(A(1), 8); return 0; }

NATIVE(ll_Nop) { return 0; }

NATIVE(ll_Zero) { D(0) = 0; return 0; }

NATIVE(ll_True) { D(0) = 1; return 0; }

NATIVE(ll_ElapsedTime)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    uint64_t now = ((uint64_t)tv.tv_sec * 1000000u + (uint64_t)tv.tv_usec) * 709379u / 1000000u;
    uint32_t ctx = A(0);
    uint64_t then = (uint64_t)rd32(ctx) << 32 | rd32(ctx + 4);
    wr32(ctx, (uint32_t)(now >> 32));
    wr32(ctx + 4, (uint32_t)now);
    uint64_t d = now - then, fx = d * 65536u / 709379u;      /* 16.16 seconds, at most $FFFFFFFF */
    D(0) = then == 0 || fx > 0xFFFFFFFFu ? 0xFFFFFFFFu : (uint32_t)fx;
    return 0;
}

static const native_def_t ll_natives[] = {
    { "ReadJoyPort", ll_ReadJoyPort }, { "GetLanguageSelection", ll_GetLanguageSelection },
    { "GetKey", ll_GetKey }, { "QueryKeys", ll_QueryKeys },
    { "AddKBInt", ll_AddInt }, { "RemKBInt", ll_RemInt },
    { "SystemControlA", ll_Zero },
    { "AddTimerInt", ll_AddInt }, { "RemTimerInt", ll_RemInt }, { "StopTimerInt", ll_Nop }, { "StartTimerInt", ll_Nop },
    { "ElapsedTime", ll_ElapsedTime },
    { "AddVBlankInt", ll_AddInt }, { "RemVBlankInt", ll_RemInt },
    { "SetJoyPortAttrsA", ll_True },
    { 0, 0 }
};

void lowlevel_init(void) { hle_register("lowlevel.library", ll_natives); }
