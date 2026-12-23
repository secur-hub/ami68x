/* The Amiga's custom chips at $DFF000, as far as ami68x has them.
 *
 * ami68x reimplements AmigaOS, so most programs never touch the chips.
 * Some well-behaved ones still do in a few places: Deluxe Paint IV switches
 * bitplane DMA with DMACON and drives the blitter itself, between OwnBlitter()
 * and DisownBlitter(). The page of the registers stays unmapped: an access
 * faults, and the faulting x86 instruction (a plain load or store, from the
 * JIT or the interpreter) is done here on the registers (chip_mmio_x86).
 * The blitter works at once, on guest memory, when its size is written. */
#ifndef AMI_CHIP_H
#define AMI_CHIP_H

#include <stdint.h>

#define CHIP_REGS 0x00DFF000u

uint16_t chip_read16(uint32_t reg);             /* reg: offset from $DFF000, even */
void     chip_write16(uint32_t reg, uint16_t v);

/* A host instruction at *rip faulted on guest address ga in the custom chip
 * page. regs[0..15] point at the host registers (rax, rcx, rdx, rbx, rsp,
 * rbp, rsi, rdi, r8..r15) in the signal context. 1 = done, *rip moved past
 * it; 0 = not an instruction handled here. */
int chip_mmio_x86(uint64_t *rip, uint64_t *const regs[16], uint32_t ga);
/* the same on the n bytes at b, in memory order, with no host instruction
 * to decode (the interpreter: main.c, mmio_direct) */
void chip_access(uint32_t ga, uint8_t *b, int n, int write);
int x86_emul_access(uint64_t *rip, uint64_t *const regs[16], uint32_t ga,
                    int (*acc)(uint32_t ga, uint8_t *b, int width, int write));

void chip_whd_reset(int aga, int ntsc);
int  chip_irq_level(void);
void chip_intreq(uint16_t bits);                 /* INTREQ |= bits (an interrupt source) */
extern uint32_t (*g_beam_hook)(void);
extern void (*g_chip_wr_hook)(uint32_t reg, uint16_t v);   /* after every register write (copper, display) */
extern int g_beam_lof;
extern int (*g_blit_hook)(uint32_t cycles);       /* WHDLoad mode: a blit started, lasting cycles; 1 = it raises BLIT */
extern int (*g_blit_busy)(void);                  /* DMACONR's BBUSY */
extern void (*g_blit_save)(int w, int h);         /* WHDLoad mode: before an area blit changes anything */
extern uint16_t (*g_input_rd)(uint32_t reg);     /* WHDLoad mode: JOY0DAT, JOY1DAT, POTGOR */
uint16_t chip_dmacon(void);                       /* DMACON as it is (no side effects) */
uint16_t chip_adkcon(void);                       /* ADKCON */
uint16_t *chip_latch(void);                      /* the registers as last written, by reg / 2 */            /* WHDLoad mode: the beam from the emulated clock */
extern uint8_t (*g_cia_rd)(uint32_t ga);         /* WHDLoad mode: the CIA page ($BFD000-$BFEFFF) */
extern void (*g_cia_wr)(uint32_t ga, uint8_t v);   /* the interrupt level INTENA/INTREQ ask for (0: none) */
extern int g_chip_in_blit;
extern uint32_t g_chip_polls;                     /* reads of DMACONR, VPOSR, VHPOSR, INTENAR, INTREQR, the CIAs */
void chip_host_init(void);
uint32_t chip_host_joyport(int port);   /* lowlevel.library's ReadJoyPort, from the host */   /* not WHDLoad: the CIAs and game ports from the host's mouse, pad and keys (chip_host.c) */   /* set while the blitter runs */

/* The x86 load or store at rip: 0 = load, 1 = store, -1 = not one decoded
 * here; *width = its size in bytes */
int x86_mem_access(const uint8_t *rip, int *width);   /* WHDLoad mode: dmacon = intena = 0, cop1lc = cop2lc = $1000 */

/* AMI68X_CHIPLOG=1: every register access on stderr */
extern int g_chip_log;

#endif
