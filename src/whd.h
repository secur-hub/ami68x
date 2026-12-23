/* WHDLoad support: the Slave of an installed game or demo (see WHDLOAD.md).
 *
 * ami68x does not run the WHDLoad program: it reads the Slave itself, from
 * the structure documented in WHDLoad's autodoc ("WHDLoad.Slave/--Overview--")
 * and include file whdload.i. */
#ifndef AMI_WHD_H
#define AMI_WHD_H

#include <stdint.h>
#include <stdio.h>
#include <stddef.h>

#define WHD_MAX_VERSION 20      /* the newest Slave structure known (WHDLoad 20.x) */
#define WHD_MAX_KICKS   16
#define WHD_MAX_MEMCFG  32
#define WHD_MAX_WARN    16

/* ws_Flags */
#define WHDLF_Disk        (1u << 0)
#define WHDLF_NoError     (1u << 1)
#define WHDLF_EmulTrap    (1u << 2)
#define WHDLF_NoDivZero   (1u << 3)
#define WHDLF_Req68020    (1u << 4)
#define WHDLF_ReqAGA      (1u << 5)
#define WHDLF_NoKbd       (1u << 6)
#define WHDLF_EmulLineA   (1u << 7)
#define WHDLF_EmulTrapV   (1u << 8)
#define WHDLF_EmulChk     (1u << 9)
#define WHDLF_EmulPriv    (1u << 10)
#define WHDLF_EmulLineF   (1u << 11)
#define WHDLF_ClearMem    (1u << 12)
#define WHDLF_Examine     (1u << 13)
#define WHDLF_EmulDivZero (1u << 14)
#define WHDLF_EmulIllegal (1u << 15)

typedef struct {
    uint8_t  *code;         /* the Slave's only hunk: file data, then zeroes up to alloc_len */
    uint32_t  code_len;     /* bytes of code in the file */
    uint32_t  alloc_len;    /* the hunk's size from the hunk header */
    uint32_t  hdr_size;     /* bytes of the WHDLoadSlave structure for this ws_Version */

    uint16_t  version, flags;
    int       newer;        /* ws_Version > WHD_MAX_VERSION: read as a version 20 structure,
                               shown by --whdinfo, but it must not be started */
    uint32_t  basemem;
    uint16_t  gameloader;                   /* offset of the entry point */
    const char *currentdir, *dontcache;     /* NULL if not set */
    int       has_keys;                     /* ws_Version >= 4 */
    uint8_t   keydebug, keyexit;
    int       has_expmem;                   /* ws_Version >= 8 */
    int32_t   expmem;                       /* < 0: optional */
    const char *name, *copy, *info;         /* ws_Version >= 10 */
    uint32_t  kicksize;                     /* ws_Version >= 16 */
    uint16_t  kickcrc;                      /* 0xFFFF: a table of Kickstarts */
    int       nkick;
    struct { uint16_t crc; const char *name; } kick[WHD_MAX_KICKS];
    const char *config;                     /* ws_Version >= 17 */
    int       nmemcfg;                      /* ws_Version >= 20 */
    struct { uint32_t base; int32_t exp; } memcfg[WHD_MAX_MEMCFG];

    int       nwarn;                        /* problems that do not stop it */
    char      warn[WHD_MAX_WARN][200];
} whd_slave_t;

/* Reads and checks a Slave file held in memory. 0 = valid (s filled, free it
 * with whd_slave_free), -1 = not a valid Slave: err says why, in the host's
 * language. Nothing of the Slave is run. A Slave for a newer WHDLoad than
 * the structures known here is read as far as they go, with s->newer set:
 * whoever starts a Slave must refuse it then. */
int  whd_slave_parse(const uint8_t *file, size_t len, whd_slave_t *s, char *err, size_t errlen);
void whd_slave_free(whd_slave_t *s);

/* ami68x --whdinfo <file>: prints what the Slave says; exit code 0 if valid,
 * 5 if valid but for a newer WHDLoad, 10 if not a valid Slave, 20 if unreadable */
int  whd_info(const char *path);

const char *whd_rawkey_name(int code, char *buf, size_t n);

/* ---- the WHDLoad mode: ami68x --whdload (whd_resload.c, whd_files.c, whd_patch.c) ----
 *
 * The Slave runs as WHDLoad would run it, with the operating system off:
 * BaseMem from $0, ExpMem and the Slave in fast RAM, the resload tower
 * (line-A opcode + RTS for each function) given in A0. The process ends
 * with resload_Abort: exit code 0 for TDREASON_OK, else 100 + the reason,
 * as WHDLoad's own QA suite (qa.pl) reads them; 20 when ami68x itself
 * cannot go on (a function not written yet, a crash of the program). */
int whd_run(int argc, char **argv);

#define TDREASON_OK             (-1)
#define TDREASON_DOSREAD        1
#define TDREASON_DOSWRITE       2
#define TDREASON_EXCEPTION      3
#define TDREASON_DEBUG          5
#define TDREASON_DOSLIST        6
#define TDREASON_DISKLOAD       7
#define TDREASON_DISKLOADDEV    8
#define TDREASON_BADEXE         16
#define TDREASON_ILLEGALARGS    21
#define TDREASON_ACCESSFAULT    24
#define TDREASON_DELETEFILE     27
#define TDREASON_FCFLUSH        67
#define TDREASON_DECRUNCH       30
#define TDREASON_LOADKICKLOAD   33
#define TDREASON_LOADKICKCRC    34
#define TDREASON_WDLTWD         37
#define TDREASON_WDLTIN         38
#define TDREASON_WDLTAPPLY      39
#define TDREASON_WDLTOUT        40
#define TDREASON_FAILMSG        43
#define TDREASON_PATCHCMD       50
#define TDREASON_PATCHDEST      51
#define TDREASON_PATCHSEGOFF    52
#define TDREASON_PATCHDATA      53
#define TDREASON_PATCHBADSEG    54
#define TDREASON_FULLCHIP       57
#define TDREASON_ILLEGALNAME    60
#define TDREASON_PATCHALIGN     63
#define TDREASON_PATCHIF        64
#define TDREASON_PATCHIFBITS    65
#define TDREASON_NOEXAMINE      68
#define TDREASON_RELOCATEOVERLAP 69
#define TDREASON_PATCHSLAVE     73

/* AmigaDOS error codes the resload functions give */
#define WERR_NO_FREE_STORE      103
#define WERR_OBJECT_NOT_FOUND   205
#define WERR_OBJECT_WRONG_TYPE  212
#define WERR_DISK_WRITE_PROT    214
#define WERR_DIR_NOT_EMPTY      216
#define WERR_SEEK               219
#define WERR_DISK_FULL          221
#define WERR_DELETE_PROTECTED   222
#define WERR_WRITE_PROTECTED    223
#define WERR_READ_PROTECTED     224
#define WERR_NO_MORE_ENTRIES    232

struct cpu;
typedef struct {
    whd_slave_t s;
    uint32_t basemem;                /* BaseMem: $0 .. basemem */
    uint32_t exp, expsize;           /* ExpMem (expsize 0: none) */
    uint32_t slave, slave_end;       /* the Slave's hunk in guest memory */
    uint32_t tower, priv;            /* resload base; WHDLoad's own data (time, keymap) */
    int32_t  custom[5];
    int      buttonwait, preload, nofilecache, nowritecache, filelog;
    int      novbrmove, fullchip;    /* NoVBRMove/S, FullChip/S (whd_cpu.c) */
    int      quitkey;                /* QuitKey/K/N (-1: the Slave's ws_keyexit) */
    uint8_t  fire;                   /* CIA-A PRA fire buttons pressed: $40 port 0, $80 port 1 */
    uint32_t joy[4];                 /* resload_ReadJoyPort: buttons and directions by port */
    uint16_t mouse;                  /* port 0's counters: vertical << 8 | horizontal */
    int      joykeys;                /* JoyKeys: cursor keys and Ctrl as the joystick */
    int      grab;                   /* the window has the mouse (a click in it; F11 frees it) */
    int      fullscreen;             /* option FullScreen: full screen, in a mode at the game's rate if there is one */
    int      blend;                  /* option Blend: on a display at another rate, frames blended at each refresh */
    int      turbo;                  /* the CPU: 1 an A500's 68000 (the default), 2..8 that many times faster, 0 automatic */
    int      turbo_opt;              /* the option Turbo or NoTurbo was given: the game's .ami68x file does not count */
    int      turbo_fast;             /* the speed of Turbo when it is on: the option's, else 4 */
    int      resume;                 /* Resume=, a state saved and the game starts: WHD_RESUME_* */
    int      resume_opt;             /* the option Resume= was given: whdload.prefs does not count */
    int      steady;                 /* SteadyColors: the picture does not take a sprite colour's cycle (whd_display.c) */
    int      steady_opt;             /* the option SteadyColors or NoSteadyColors was given: the .ami68x file does not count */
    int      filter;                 /* the picture's filter: 0 soft, 1 sharp, 2 CRT, 3 smooth, 4 super, 5 HD (the default), 6 ultra (DISP_SOFT..) */
    int      fit;                    /* 0 the whole frame, 1 zoomed on the game's picture, 2 that stretched over the window (the default) */
    int      filter_opt, fit_opt;    /* the options Filter= and Fit= were given: ~/.ami68x/whdload.prefs does not count */
    int      turbo_own, steady_own;  /* the game's .ami68x file says it, or its button was pressed: the file keeps it */
    int      filter_own;             /* the same for the filter: its number + 1, 0 = the one of every game */
    int      aga;                    /* the AGA chipset (WHDLF_ReqAGA, or the AGA option): Alice and Lisa */
    int      ntsc;                   /* an NTSC machine (the NTSC option): Agnus, clocks, 60 Hz */
    int      key_pressed;            /* the last key went down (resload_Delay ends) */
    uint64_t delay_end;              /* resload_Delay waiting until (cycles), 0 = not */
    char    *custom_str;             /* Custom/K */
    char     slavedir[4096];         /* host directory of the Slave file */
    char     slavefile[256];         /* the Slave file's name */
    char     kickpath[1200];         /* kickemu: the Kickstart image's file, "" = none */
    char     data[4096];             /* host data directory */
    int      data_ro;                /* Data= was an archive: read-only (whd_vfs.c) */
    char     save[4096];             /* SavePath + SaveDir, "" = none */
    uint32_t ioerr;                  /* WHDLTAG_IOERR_GET */
    uint32_t cacr, cpu;              /* resload_SetCACR / SetCPU settings */
    uint32_t cbswitch, cbaf, dbgadr; /* kept: the switch never happens; CBAF is not called yet */
    int      trace;                  /* AMI68X_WHDTRACE=1 */
    int      it;                     /* messages in Italian */
    const char *fn;                  /* the resload function running (for messages) */
} whd_t;
extern whd_t g_whd;

int whd_Protect(struct cpu *c, int mode);                     /* resload_Protect*: 1 read, 2 write, 3 both, 4 SMC (whd_cpu.c) */
int whd_ProtectRemove(struct cpu *c);
void whd_prot_hold(int on);                               /* resload at work: the protection off */
__attribute__((noreturn)) void whd_finish(int code);         /* the end: exit code (FullChip/S checked first) */
/* whd_cpu.c: exceptions, interrupts, access faults, FullChip/S (M4) */
void whd_cpu_setup(void);
void whd_mem_off(uint32_t a, uint32_t end);                  /* [a, end) no longer accessible (whole pages) */
/* kickemu (whd_kick.c): ExpMem at the ROM's address, the user's image there */
uint32_t whd_kick_base(uint32_t size);                       /* $FC0000, $F80000; 0: no such ROM */
#define KICK_EXP     0x00200000u                              /* kickemu's ExpMem: Zorro II fast RAM, below 16 MB */
#define KICK_EXP_MAX 0x00800000u                              /* up to $A00000 */
uint32_t whd_kick_exp(uint32_t expsize);                     /* KICK_EXP; 0: too big, at the ROM's address */
uint32_t whd_kick_mirrored(void);                            /* the size of the image kept at the ROM's address too, 0 none */
void whd_kick_state(uint32_t size);                          /* a state loaded: the image of its ExpMem there (0: none) */
uint32_t whd_kick_guess(void);                               /* the size of the image in ExpMem, for a state that does not say it */
int whd_kick_rom(uint32_t a, uint32_t *start, uint32_t *end); /* 1: a is in the image's copy at the ROM's address */
void whd_kick_setup(void);
void whd_kick_init(void);                                    /* at the start: AMI68X_KICKTMP removed at the end */
void whd_move_expmem(uint32_t base);
int  whd_LoadKick(struct cpu *c);
int  whd_fullchip_check(void);                               /* 1 = changed (message printed) */
int  whd_code_ok(uint32_t pc);
int  whd_wait_irq(struct cpu *c);                            /* STOP: 1 when an interrupt may have come */
/* whd_chips.c: the clock, VBL, CIAs, keyboard (M5) */
void whd_chips_setup(void);
int whd_vfs_is_archive(const char *path);                     /* Data= an LhA/Zip file */
int whd_vfs_open(const char *path, char *dir, size_t n);      /* unpacked into a temp dir: 0 = done */
void whd_display_setup(void);                                /* M6: copper, bitplanes, sprites, the window */
void whd_display_line(int line);                             /* a line has gone by (0-312 PAL) */
void whd_display_frame(void);                                /* the end of a frame */
uint32_t whd_cpu_hz(void);
int whd_files_flush(void);                                   /* the end: the write cache's error, if any (whd_files.c) */
int whd_find_ci(const char *path, char *out, size_t n);       /* a host path, case ignored in each part (whd_files.c) */
void whd_input_potgo(uint16_t v);                            /* the CD32 pad (whd_input.c): POTGO written */
int whd_input_pad_shift(void);                                /* the CD32 pad shifting its buttons out on pin 9 */
void whd_input_ciaa(uint8_t pra, uint8_t ddra);              /* CIA-A port A written */                                   /* the 68000's clock: PAL 7093790, NTSC 7159090 */
extern uint32_t g_whd_line_cc, g_whd_lines;                  /* the beam: colour clocks a line, lines this frame */
void whd_paula_setup(void);                                  /* M7: Paula's audio DMA */
void whd_paula_run(uint64_t now);                            /* the sound up to now (cycles) */
void whd_paula_write(uint32_t reg, uint16_t v);              /* a register written */
uint64_t whd_paula_next(void);                               /* the next audio interrupt (cycles) */
void whd_paula_frame(void);                                  /* once a frame: the rate follows the host's audio clock */
void whd_paula_stats(FILE *o);                               /* AMI68X_WHDSTATS: underruns, latency */
void whd_stats_print(void);
int64_t whd_host_ns(void);                                   /* the host's monotonic clock */
void whd_sleep_until(int64_t t);                              /* waits until whd_host_ns() reads t */
void whd_display_late(int64_t by, int64_t work);                 /* each frame: ns after its time, ns the emulation took */
int64_t whd_display_paced(void);                             /* ns a frame when the display's refresh keeps time, else 0 */
int whd_display_wait(int64_t until_ns);
int64_t whd_display_waited(void);                            /* ns the presents waited since the last call */                      /* Blend: presents until then; 0 = not doing it */
void whd_display_stats(FILE *o);                             /* AMI68X_WHDSTATS: the display */                                  /* AMI68X_WHDSTATS=1: printed at the end */
double whd_host_cpu_seconds(void);                           /* the process's CPU time, -1 if unknown */
int whd_cia_led(void);                                       /* the power LED on: Paula's low-pass filter too */
void whd_input_setup(void);                                  /* M7: joystick and mouse */
void whd_input_frame(uint64_t frame);
int  whd_input_event(const void *disp_event);                /* a disp_event_t of the window; 1 = taken */
void whd_tick(struct cpu *c);                                /* before each block: time goes on */
void whd_idle(uint64_t until);                               /* nothing runs: on to until or the next event */
uint64_t whd_cycles(void);
void whd_key(int rawkey, int down);                          /* a key from the host */
__attribute__((noreturn)) void whd_abort(uint32_t reason, uint32_t primary, uint32_t secondary);
__attribute__((noreturn, format(printf, 2, 3))) void whd_fail(uint32_t reason, const char *fmt, ...);
/* a memory argument: [a, a+n) must be in BaseMem, ExpMem or the Slave (and,
 * if written, off the stacks), else TDREASON_ILLEGALARGS naming the register */
void whd_chk(struct cpu *c, uint32_t a, uint32_t n, const char *areg, const char *nreg, int write);
int  whd_area(uint32_t a, uint32_t *start, uint32_t *end);   /* 0: none, 1 base, 2 exp, 3 Slave */
void whd_wrote(uint32_t a, uint32_t n);                       /* written by native code: code there is stale */
char *whd_gstr(uint32_t a);                                  /* a guest C string (malloc'd, bounded) */

/* states (whd_state.c): the machine saved to a file and loaded back. Each
 * module gives its fields, in a fixed order, to whd_sio, which writes or
 * reads them (or only counts them); loading, a module also fixes what
 * follows from them */
typedef struct whd_sio whd_sio_t;
void whd_sio(whd_sio_t *s, void *p, size_t n);
#define WHD_SIO(s, x) whd_sio((s), &(x), sizeof(x))
int  whd_sio_loading(const whd_sio_t *s);
void chip_whd_state(whd_sio_t *s);                           /* chip_custom.c: the registers */
/* the bus the bitplanes take from the blitter (whd_display.c): on the lines
 * [v0, v1), from colour clock h0 to h1, num clocks in every den */
typedef struct { int v0, v1, h0, h1, num, den; } whd_bplbus_t;
void whd_display_bus(whd_bplbus_t *b);
/* a line's bitplane fetch, colour clocks h0 to h1: 1 when the beam meets a
 * blit not over yet; then each word as the beam sees it (whd_chips.c) */
int  whd_blit_line(int line, int h0, int h1);
uint16_t whd_blit_seen(uint32_t a, uint16_t v, int w, int words);
void whd_chips_state(whd_sio_t *s);                          /* the clock, the CIAs */
void whd_display_state(whd_sio_t *s);                        /* copper, sprites, palette */
void whd_paula_state(whd_sio_t *s);
void whd_input_state(whd_sio_t *s);
int  whd_prot_active(void);                                  /* resload_Protect areas: no state then */
void whd_state_request(int op, int slot);                    /* 1 save, 2 load: before the next block */
void whd_state_run(struct cpu *c);                           /* whd_cpu.c, before each block */
void whd_state_resume(void);                                 /* before the first one: Resume= */
const char *whd_state_refused(void);                         /* why no state can be saved now; NULL: it can */
/* the slots: slot 1 is <Slave>.state, slot n <Slave>.n.state */
#define WHD_SLOTS 6
enum { WHD_SLOT_EMPTY, WHD_SLOT_OK, WHD_SLOT_VERSION, WHD_SLOT_GAME, WHD_SLOT_BAD };   /* of another ami68x, another game, damaged */
typedef struct {
    int      st;                     /* WHD_SLOT_* */
    int64_t  when;                   /* saved then: ms from 1970 */
    uint32_t *thumb;                 /* its picture, tw x th, 0x00RRGGBB; NULL none */
    int      tw, th;
} whd_slot_t;
void whd_state_slot(int n, whd_slot_t *o, int full);         /* what slot n holds (full: all the file checked) */
int  whd_state_last(const whd_slot_t s[WHD_SLOTS + 1]);      /* the last one used, 0 none */
enum { WHD_RESUME_ASK, WHD_RESUME_YES, WHD_RESUME_NO };
int  whd_display_asks(void);                                 /* there is a window, to ask in */
int  whd_display_ask(int n, whd_slot_t *s, int *always);     /* 1: resume from slot n; always: for every game */
uint32_t *whd_display_thumb(int mw, int mh, int *tw, int *th);   /* the picture shown, made smaller; malloc'd */
/* the slots' panel (whd_panel.c): what is drawn and what the events do */
enum { WHD_PANEL_SAVE = 1, WHD_PANEL_LOAD, WHD_PANEL_ASK };
void whd_panel_open(int op);
void whd_panel_ask(int n, const whd_slot_t *s);
int  whd_panel_done(void);
struct disp;
void whd_panel_draw(struct disp *d, int w, int h, int top, void *ud);   /* a disp_ui_fn */
void whd_panel_event(struct disp *d, const void *disp_event);
void whd_panel_cancel(void);
int  whd_panel_close(int *always);                           /* the slot chosen, 0 none */
void whd_input_hold(void);                                   /* the game goes on: what is held now is not for it */
/* the file's Filter=, Fit= (whd.filter/fit numbers), FullScreen= and Resume=, the
 * defaults where it has none; and written (0 = done): for the settings window */
void whd_video_prefs_read(int *filter, int *fit, int *fs, int *resume);
int  whd_video_prefs_write(int filter, int fit, int fs, int resume);
void whd_resume_pref_write(int resume);                      /* Resume= alone, the rest as it was */
void whd_game_prefs_save(void);                             /* the game's .ami68x file: the CPU, colours and filter buttons' choices */
void whd_game_filter(int filter);                           /* the filter button: this game's filter, remembered in that file */
void whd_display_turbo(void);                               /* the CPU's speed changed: the toolbar's button */
int  whd_turbo_now(void);                                   /* the speed in effect: 1 an A500's (whd_chips.c) */
void whd_display_msg(const char *text);                      /* on the toolbar (and stderr) */

int whd_LoadFile(struct cpu *c), whd_LoadFileOffset(struct cpu *c), whd_GetFileSize(struct cpu *c),
    whd_Decrunch(struct cpu *c), whd_LoadFileDecrunch(struct cpu *c), whd_GetFileSizeDec(struct cpu *c),
    whd_SaveFile(struct cpu *c), whd_SaveFileOffset(struct cpu *c), whd_DeleteFile(struct cpu *c),
    whd_Examine(struct cpu *c), whd_ExNext(struct cpu *c), whd_ListFiles(struct cpu *c),
    whd_DiskLoad(struct cpu *c), whd_DiskLoadDev(struct cpu *c);
int whd_Patch(struct cpu *c), whd_PatchSeg(struct cpu *c), whd_Relocate(struct cpu *c);

#endif
