/* High-level emulation of AmigaOS: libraries implemented natively in C. */
#ifndef AMI_OS_H
#define AMI_OS_H

#include "cpu.h"
#include "util.h"
#include <stdint.h>

/* A native implementation of a library function.  It reads its arguments
 * from the 68k registers and leaves the result in D0 (D1).  Return 0 to
 * return to the caller (RTS), 1 if the function set c->pc itself. */
typedef int (*native_fn)(cpu_t *c);

typedef struct { const char *name; native_fn fn; } native_def_t;

#define D(n) (c->d[n])
#define A(n) (c->a[n])
#define NATIVE(name) static int name(cpu_t *c)

/* --- Amiga constants --- */
#define NT_TASK      1
#define NT_DEVICE    3
#define NT_MSGPORT   4
#define NT_MESSAGE   5
#define NT_FREEMSG   6
#define NT_REPLYMSG  7
#define NT_LIBRARY   9
#define NT_PROCESS   13
#define NT_SEMAPHORE 15

#define MEMF_PUBLIC  (1u << 0)
#define MEMF_CHIP    (1u << 1)
#define MEMF_FAST    (1u << 2)
#define MEMF_CLEAR   (1u << 16)
#define MEMF_LARGEST (1u << 17)
#define MEMF_REVERSE (1u << 18)
#define MEMF_TOTAL   (1u << 19)

#define SIGBREAKF_CTRL_C (1u << 12)
#define SIGBREAKF_CTRL_D (1u << 13)
#define SIGBREAKF_CTRL_E (1u << 14)
#define SIGBREAKF_CTRL_F (1u << 15)

#define DOSTRUE  0xFFFFFFFFu
#define DOSFALSE 0u

/* struct offsets (verified against the NDK / amitools) */
#define LN_SUCC 0
#define LN_PRED 4
#define LN_TYPE 8
#define LN_PRI  9
#define LN_NAME 10
#define LH_HEAD 0
#define LH_TAIL 4
#define LH_TAILPRED 8
#define LIB_FLAGS 14
#define LIB_NEGSIZE 16
#define LIB_POSSIZE 18
#define LIB_VERSION 20
#define LIB_REVISION 22
#define LIB_IDSTRING 24
#define LIB_OPENCNT 32
#define MP_FLAGS 14
#define MP_SIGBIT 15
#define MP_SIGTASK 16
#define MP_MSGLIST 20
#define MN_REPLYPORT 14
#define MN_LENGTH 18
#define IO_DEVICE 20
#define IO_UNIT 24
#define IO_COMMAND 28
#define IO_FLAGS 30
#define IO_ERROR 31
#define IO_ACTUAL 32
#define IO_LENGTH 36
#define IO_DATA 40
#define TC_SIGALLOC 18
#define TC_SIGWAIT 22
#define TC_SIGRECVD 26
#define TC_SPLOWER 58
#define TC_SPUPPER 62
#define PR_MSGPORT 92
#define PR_SEGLIST 128
#define PR_STACKSIZE 132
#define PR_RESULT2 148
#define PR_CURRENTDIR 152
#define PR_CIS 156
#define PR_COS 160
#define PR_CONSOLETASK 164
#define PR_CLI 172
#define PR_RETURNADDR 176
#define PR_WINDOWPTR 184
#define PR_HOMEDIR 188
#define PR_ARGUMENTS 204
#define PR_CES 224
#define CLI_COMMANDNAME 16
#define CLI_DEFAULTSTACK 52
#define CLI_STANDARDINPUT 28
#define CLI_CURRENTINPUT 32
#define CLI_INTERACTIVE 40
#define CLI_CURRENTOUTPUT 48
#define CLI_STANDARDOUTPUT 56
#define CLI_PROMPT 24
#define CLI_SETNAME 4
#define CLI_MODULE 60
#define CLI_COMMANDDIR 8

/* --- guest memory helpers (os.c) --- */
uint32_t mem_alloc(uint32_t size, uint32_t flags);
void     mem_free(uint32_t addr, uint32_t size);
uint32_t mem_avail(uint32_t flags);
void mem_set_headers(uint32_t chip, uint32_t fast);
void     mem_alloc_init(void);

uint32_t guest_strdup(const char *s);                 /* AllocVec'd copy */
char    *host_str(uint32_t a);                        /* malloc'd copy of a C string */
char    *host_bstr(uint32_t bptr);                    /* malloc'd copy of a BSTR */
void     guest_strncpy(uint32_t dst, const char *s, uint32_t max);
uint32_t guest_bstr(const char *s);                   /* new BSTR, returns BPTR */
static inline uint32_t BADDR(uint32_t bptr) { return bptr << 2; }
static inline uint32_t MKBADDR(uint32_t a) { return a >> 2; }

/* exec lists */
void list_init(uint32_t l);
void list_addtail(uint32_t l, uint32_t n);
void list_addhead(uint32_t l, uint32_t n);
void list_remove(uint32_t n);
uint32_t list_remhead(uint32_t l);

/* libraries */
uint32_t make_library(const char *name, uint32_t possize, int version, int revision);
uint32_t lib_base(const char *name);                  /* already created? */
const char *hle_name(uint32_t id);
void     hle_register(const char *lib, const native_def_t *defs);
uint32_t hle_stub_for(const char *lib, const char *fn);   /* address of a native stub */
uint32_t hle_stub_of_op(uint32_t op);                  /* the stub of a line-A opcode, or 0 */

/* exec state */
extern uint32_t g_execbase, g_dosbase, g_this_task;
uint32_t exec_this_task(void);
void     exec_signal(uint32_t task, uint32_t sigs);
/* multitasking (os_task.c) */
int      exec_mt_active(void);                       /* more than one task alive */
int      exec_is_main_task(void);
uint32_t exec_main_task(void);
uint32_t exec_spawn(uint32_t task, const cpu_t *init, void *dosctx);
__attribute__((noreturn)) void exec_task_exit(void);
void     exec_kill_task(uint32_t task);
void     exec_block(uint32_t mask, uint64_t delay_us);
void     exec_sleep_us(uint64_t us);
void     exec_maybe_yield(void);
void     exec_priority_changed(void);
uint32_t exec_find_task(const char *name);
void     exec_timer_add(uint32_t io, uint64_t delay_us);
int      exec_timer_remove(uint32_t io);
int      exec_timer_pending(uint32_t io);
void     exec_timer_poll(void);
uint64_t exec_timer_wait_us(void);
/* dos.library per-process host state (os_dos.c) */
void    *dos_ctx_new(void);
void     dos_ctx_switch(void *ctx);
void     dos_ctx_free(void *ctx);
__attribute__((noreturn)) void dos_process_exit(int code);
uint32_t exec_wait(cpu_t *c, uint32_t mask);
void     exec_put_msg(uint32_t port, uint32_t msg);
void     exec_reply_msg(uint32_t msg);
int      condev_open(uint32_t io);       /* console.device on a program's window (console.inc) */
int      condev_beginio(uint32_t io);
int      condev_pending(uint32_t io);
int      condev_abort(uint32_t io);
void     condev_close(uint32_t io);
uint32_t keymap_struct(void);            /* the default struct KeyMap (os_misc.c) */
/* commodities (os_misc.c): the commodity MagicMenu is there and active; a key
   is the one of an input description, such as "ramiga space" */
int      cx_magicmenu_active(void);
int      cx_key_match(const char *descr, int rawkey, int qual);
enum { MM_MADE, MM_ACTIVE, MM_GONE };
void     mm_broker(int what);            /* the commodity MagicMenu (magicmenu.inc in intuition.c) */
extern void (*g_put_spy)(uint32_t port, uint32_t msg);   /* told of the messages PutMsg() sends, when set */
extern void (*g_gui_pump)(int timeout_ms);   /* gfx.c: set while windows are open */
void     os_check_break(void);
extern volatile int g_sigint;

/* modules */
void exec_init(void);
void dos_init(void);
void misc_init(void);
void icon_init(void);
uint32_t icon_get(const char *amiga_name);           /* GetDiskObject, or 0 */
/* console windows (console.inc in intuition.c) */
void *con_open(const char *spec, int raw);           /* NULL: no window */
void  con_write(void *con, const uint8_t *p, size_t n);
int   con_read(void *con, uint8_t *dst, int n);      /* 0 = end of file */
int   con_wait_char(void *con, uint32_t us);
void  con_set_raw(void *con, int raw);
int   con_ready(void *con);                          /* input, end of file or closed */
uint32_t con_window(void *con);                      /* its Window, for ACTION_DISK_INFO */
void  dos_pending_poll(void);                        /* console reads sent with PutMsg */
void  con_close(void *con);
uint32_t con_port_on_window(uint32_t win, int raw);           /* Kickstart 1.x CON: on a program's window: its port */
void *con_of_port(uint32_t port);
int   con_rawkey(int code, int qual, uint8_t *out);   /* os_misc.c: keymap */
void dos_wb_start(uint32_t seglist, const char *progpath, int nfiles, char **files);
void gfx_init(void);
/* audio.c: audio.device, ahi.device, one-shot samples */
void     audio_init(void);
void     iffparse_init(void);
void     lowlevel_init(void);
void     audio_shutdown(void);
/* the host's sound device (SDL): want and have are SDL_AudioSpecs; 0 = none */
uint32_t host_audio_open(const void *want, void *have, int changes);
int      audio_owns(uint32_t dev);
uint32_t audio_open(const char *name, uint32_t unit, uint32_t io);
void     audio_close(uint32_t io);
int      audio_beginio(uint32_t io);                  /* 1 = pending */
int      audio_pending(uint32_t io);
int      audio_abort(uint32_t io);
int      audio_play(uint32_t addr, uint32_t frames, int type, uint32_t freq, int32_t vol, int32_t pan, int cycles,
                    uint32_t task, uint32_t sigmask);  /* handle or -1 */
void     audio_stop(int h);
int      audio_playing(int h);
extern volatile int g_audio_active;
extern void (*g_audio_poll)(void);
void gfx_lib_init(uint32_t base);
uint32_t gfx_ensure_font(void);
void intui_init(void);
void intui_lib_init(uint32_t base);
void intui_class_library_init(uint32_t base);
void intui_shutdown(void);
void     os_prefer_disk(const char *name);
int      os_is_prefer_disk(const char *name);
int      dos_boot_script(const char *file);
int      dos_multi_alt(const char *aname, int k, char *out, size_t max);
const char *icon_volume_path(int ram);       /* the Disk.info of RAM: (1) or SYS: (0) */
int      exec_linger_for(const char *name, int rc);
uint32_t os_open_library(const char *name, uint32_t version);

/* dos / process */
void     dos_setup_process(const char *progname, const char *args, uint32_t seglist,
                           uint32_t stacksize, const char *progdir);
void     dos_add_assign(const char *name, const char *hostpath);
void     dos_flush_all(void);
void     dos_add_cmd_path(const char *hostdir);
void     dos_child_exit(int code);            /* longjmps out of a child program */
__attribute__((noreturn)) void os_exit(int code);
__attribute__((noreturn)) void os_shutdown(int code);
int      dos_mount(const char *dev, const char *hostfile);  /* dos_handler.inc: 0 or an error code */
int      dos_automount_dir(const char *hostdir);           /* the ADF/HDF files in it become disks */
int      dos_image_probe(const char *file, char *vn, size_t max);   /* -1 not AmigaDOS, 0 files, 1 has C/LoadWB */
void     dos_wake_disks(void);
void     dos_root_init(uint32_t dosbase);      /* dl_Root: RootNode and DosInfo */
void     dos_root_refresh(void);               /* di_DevInfo: the DosList of now */
int      dos_boot_command(const char *line);               /* run before the program (IPrefs before LoadWB) */                             /* start the handlers of the mounted disk images */
uint32_t load_seg(const char *hostpath, int *err);    /* hunk.c: returns seglist BPTR */
uint32_t load_seg_mem(const uint8_t *buf, size_t len, int *err);
/* files by Amiga name, on the host or on a handler's device (os_dos.c) */
uint8_t *dos_read_file(const char *aname, size_t *len, int *err);   /* malloc'd */
const char *dos_mount_name(int k);                                  /* DH0, DF1...: disk images mounted */
uint8_t *dos_image_slurp(const char *aname, size_t *len);           /* DH0:path, straight from the image */
void dos_cur_dir_name(char *out, size_t max);
void dos_boot_nodes(uint32_t list);              /* expansion.library's eb_MountList */   /* "Workbench3.1:Utilities" */
int icon_theme_add(const char *path);           /* -I: an icon set, directory or LhA archive */
int      dos_write_file(const char *aname, const void *p, size_t n);
uint32_t dos_load_seg_handler(const char *aname, int *err, int *handled);
uint32_t dos_load_seg_any(const char *aname, int *err);
void     dos_home_from(const char *aname);
uint32_t dos_boot_seglist(const char *aname, uint32_t seg);   /* aname on a device, or seg */
int dos_is_whdload_name(const char *name);   /* "WHDLoad", "C:WHDLoad": ami68x's own instead */
uint32_t dos_whdload_seglist(void);
void     dos_defer_assign(const char *name, const char *target, int quiet);
int      dos_deferred_assigns(void);  /* the main program on a mounted device */
/* the entries of a directory a handler serves (-1: not a handler's name) */
int      dos_handler_list(const char *aname, void (*cb)(void *ud, const char *name, int dir, long long size), void *ud);
const char *dos_handler_volume(int i);        /* the name of the i-th mounted device or volume */
uint32_t dos_lock_amiga(const char *aname);    /* a shared lock, ours or a handler's */
void     unload_seg(uint32_t seglist);
uint32_t dos_ioerr_set(uint32_t err);
char    *dos_to_host(const char *apath);           /* Amiga path (current dir) -> malloc'd host path */
void     dos_to_amiga(const char *host, char *out, size_t max);
uint32_t dos_lock_host(const char *host);          /* shared lock BPTR */
void     dos_unlock(uint32_t bptr);
int32_t  dos_fh_read(uint32_t fh, uint32_t buf, int32_t n);     /* Read()/Write()/Seek() on a BPTR */
const char *dos_lock_path(uint32_t bptr);              /* host path of a lock, or NULL */
int32_t  dos_fh_write(uint32_t fh, uint32_t buf, int32_t n);
int32_t  dos_fh_seek(uint32_t fh, int32_t off, int32_t mode);
extern uint32_t g_dos_handler_port, g_dos_ram_port;
void     dos_packet(uint32_t port, uint32_t msg);               /* PutMsg() to the handler port */
int      dos_assign_get(int i, const char **name, const char **host);
int      amiga_match(const char *pat, const char *s, int nocase);

/* formatting (RawDoFmt semantics: default WORD arguments) */
typedef void (*putch_fn)(void *ctx, int ch);
uint32_t raw_do_fmt(uint32_t fmt, uint32_t data, putch_fn put, void *ctx);

#endif
