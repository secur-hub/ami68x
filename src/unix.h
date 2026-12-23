/* The Unix mode: an operating system of its own (NetBSD/amiga) on an
 * emulated Amiga 4000 with a 68030, its MMU and a 68882, no AmigaOS and no
 * Kickstart. Nothing here is used by the Workbench or by WHDLoad.
 *   unix_cpu.c   the 68030: address translation, bus errors, run loop
 *   unix_hw.c    the machine: chips, clock, serial port, IDE disks, loader
 *   unix_disp.c  its screen, keyboard and mouse, in a window (-g) */
#ifndef AMI_UNIX_H
#define AMI_UNIX_H

#include <stddef.h>
#include <stdint.h>

/* physical memory: 2 MB of chip RAM at 0 and the fast RAM, one host block */
#define U_CHIP      0x00200000u
#define U_FAST      0x08000000u
extern uint8_t *u_ram;
extern uint32_t u_fast_size;
/* offset in u_ram of a physical address, ~0 = not RAM */
static inline uint32_t u_ram_off(uint32_t pa)
{
    if (pa < U_CHIP) return pa;
    if (pa - U_FAST < u_fast_size) return pa - U_FAST + U_CHIP;
    return ~0u;
}

/* unix_cpu.c */
void u_cpu_init(void);
void u_cpu_start(const uint32_t d[8], const uint32_t a[8], uint32_t pc);
void u_cpu_run(void);                   /* until u_stop */
void u_cpu_dump(void);
extern uint64_t u_time;                 /* instructions run: the machine's clock */
extern uint64_t u_next;                 /* u_events() is due at this time */
extern uint64_t u_idle;                 /* the part of u_time skipped, the processor stopped */
extern int u_ipl;                       /* the interrupt level the chips ask for */
extern int u_stop;
extern int u_trace;                     /* AMI68X_UNIXTRACE */

/* unix_hw.c: the registers; 0 = nothing answers there (bus error) */
int u_io_read(uint32_t pa, int sz, uint32_t *v);
int u_io_write(uint32_t pa, int sz, uint32_t v);
void u_events(void);
uint64_t u_eclock(void);                /* the machine's time in E clocks */
uint8_t *gunzip(const uint8_t *in, size_t n, size_t *len);      /* whd_vfs.c */
int unix_run(int argc, char **argv);    /* ami68x --netbsd ... */

/* unix_disp.c */
int u_disp_open(uint16_t *custom);      /* the chips' registers, by word; 0 = no window */
int u_disp_on(void);
void u_disp_reset(void);
void u_disp_reg(uint32_t r, uint16_t v);
void u_disp_frame(int lof, uint16_t dmacon);
int u_disp_key(void);
uint16_t u_disp_mouse(void);            /* JOY0DAT */
int u_disp_buttons(void);               /* 1 left, 2 right, 4 middle */

#endif
