/* ami68x: run AmigaOS 68k command-line programs on an x86-64 host.
 *
 * Like Rosetta, it translates the program's CPU code and runs the operating
 * system natively: library calls go to C implementations of exec, dos,
 * utility and the math libraries instead of an emulated Amiga. */
#define _GNU_SOURCE
#include "util.h"
#include "os.h"
#include "lha.h"
#include "whd.h"
#include "launcher.h"
#include "unix.h"
#include "chip.h"
#include "display.h"
#include <signal.h>
#include <strings.h>
#include <stdlib.h>
#include <limits.h>
#include <unistd.h>
#include <sys/stat.h>
#include <dirent.h>
#include <ucontext.h>

static int show_stats;
static int iprefs = 1;

__attribute__((noreturn)) void os_exit(int code)
{
    dos_child_exit(code);   /* a program started by SystemTagList(): back to its parent */
    if (!exec_is_main_task()) dos_process_exit(code);   /* Exit() in a process of its own */
    exec_linger_for("Workbench", code);   /* after LoadWB: on until the Workbench quits */
    exec_linger_for("Shell Process", code);   /* after NewShell: on until that Shell ends */
    os_shutdown(code);
}

__attribute__((noreturn)) void os_shutdown(int code)
{
    dos_flush_all();
    fflush(stdout);
    audio_shutdown();
    intui_shutdown();
    if (show_stats) {
        translate_stats();
        jit_stats();
    }
    launcher_exit_code(code);
    exit(code < 0 ? 255 : code > 255 ? 255 : code);
}

static const char *hw_region(uint32_t a)
{
    if (a >= 0xDFF000 && a < 0xE00000) return "custom chip registers (Agnus/Denise/Paula)";
    if (a >= 0xBFD000 && a < 0xBFF000) return "CIA chips";
    if (a >= 0xF80000 && a < 0x1000000) return "Kickstart ROM";
    if (a >= 0xC00000 && a < 0xDC0000) return "slow RAM / Ranger area";
    if (a >= 0xDC0000 && a < 0xDD0000) return "real-time clock";
    if (a >= 0xE80000 && a < 0xF00000) return "Zorro autoconfig area";
    return NULL;
}

/* WHDLoad mode: a guest access outside the memory the Slave has is an
 * access fault, reported as WHDLoad does (whd_resload.c) */
void (*g_fault_hook)(uint32_t ga, int write, int width);
/* WHDLoad mode: a fault on a page that resload_Protect* turned off (whd_cpu.c); 1 = handled */
int (*g_page_hook)(uint32_t ga, uint64_t *rip, uint64_t *const regs[16]);

static void on_fault(int sig, uintptr_t fa, uintptr_t rip)
{
    uintptr_t base = (uintptr_t)g_mem;
    cpu_t *c = &g_cpu;
    if (g_fault_hook && fa >= base && fa < base + ((uintptr_t)1 << 32) + 65536) {
        int width = 0, kind = rip ? x86_mem_access((const uint8_t *)rip, &width) : -1;
        g_fault_hook((uint32_t)(fa - base), kind, width);
    }
    uint32_t jpc = jit_guest_pc(rip);
    dos_flush_all();
    fflush(stdout);
    if (fa >= base && fa < base + ((uintptr_t)1 << 32) + 65536) {
        uint32_t ga = (uint32_t)(fa - base);
        const char *hw = hw_region(ga & 0xFFFFFF);
        fprintf(stderr, "\n*** Guru Meditation: access to unmapped address $%08x", ga);
        if (jpc) fprintf(stderr, " by instruction at $%08x", jpc);
        else if (c->cur) fprintf(stderr, " by instruction at $%08x", c->cur->pc);
        fprintf(stderr, "\n");
        if (hw)
            fprintf(stderr, "    $%06x is the Amiga's %s: this program talks to the hardware\n"
                            "    directly, which needs a full machine emulator (UAE), not ami68x.\n",
                    ga & 0xFFFFFF, hw);
        cpu_dump(c);
    } else {
        fprintf(stderr, "\n*** ami68x internal error: signal %d at host address %p (host pc %p)\n", sig, (void *)fa, (void *)rip);
        if (c->cur) cpu_dump(c);
    }
    audio_shutdown();          /* close a WAV capture properly */
    launcher_report(20);       /* started with no console: the message in a window */
    _exit(20);
}

/* the pages of the custom chips and, in the WHDLoad mode, of the CIAs */
static int mmio_page(uint32_t ga)
{
    return (ga >= CHIP_REGS && ga < CHIP_REGS + 0x1000) || (g_cia_rd && ga >= 0xBFD000u && ga < 0xBFF000u);
}

/* An access of the interpreter to those pages (g_mmio in mem.h): what
 * on_mmio does, without the fault. A page with memory (ExpMem) is not theirs. */
static int mmio_direct(uint32_t ga, uint8_t *b, int n, int write)
{
    if (!mmio_page(ga) || mem_valid(ga, 1)) return 0;
    int in = g_in_insn;
    g_in_insn = 0;                              /* as in on_mmio */
    chip_access(ga, b, n, write);
    g_in_insn = in;
    if (in && g_prot_paused) g_prot_resume();
    return 1;
}

/* A load or store on the custom chips' page: done on their registers. */
static int on_mmio(uintptr_t fa, uint64_t *rip, uint64_t *const regs[16])
{
    uintptr_t base = (uintptr_t)g_mem;
    if (g_page_hook && fa >= base && fa < base + ((uintptr_t)1 << 32) && g_page_hook((uint32_t)(fa - base), rip, regs)) return 1;
    if (fa < base || fa >= base + ((uintptr_t)1 << 32) || !mmio_page((uint32_t)(fa - base))) return 0;
    int in = g_in_insn, ok;
    g_in_insn = 0;                              /* what the chips do now (a blit) is not the 68000's */
    ok = chip_mmio_x86(rip, regs, (uint32_t)(fa - base));
    g_in_insn = in;
    if (in && g_prot_paused) g_prot_resume();     /* the blit is over: the 68000 again */
    if (ok) return 1;
    const uint8_t *p = (const uint8_t *)(uintptr_t)*rip;
    fprintf(stderr, "ami68x: custom chip access by a host instruction not handled: %02x %02x %02x %02x %02x %02x\n",
            p[0], p[1], p[2], p[3], p[4], p[5]);
    return 0;
}

#ifdef _WIN32
static void on_win_fault(uintptr_t addr, uintptr_t pc) { on_fault(SIGSEGV, addr, pc); }
#else
static void on_segv(int sig, siginfo_t *si, void *ucv)
{
    ucontext_t *uc = ucv;
#if defined(__APPLE__) && defined(__x86_64__)
    {
        __typeof__(uc->uc_mcontext->__ss) *ss = &uc->uc_mcontext->__ss;
        uint64_t *const regs[16] = { &ss->__rax, &ss->__rcx, &ss->__rdx, &ss->__rbx, &ss->__rsp, &ss->__rbp, &ss->__rsi, &ss->__rdi,
                                     &ss->__r8, &ss->__r9, &ss->__r10, &ss->__r11, &ss->__r12, &ss->__r13, &ss->__r14, &ss->__r15 };
        if (on_mmio((uintptr_t)si->si_addr, &ss->__rip, regs)) return;
    }
#elif defined(__x86_64__)
    {
        greg_t *g = uc->uc_mcontext.gregs;
        uint64_t *const regs[16] = { (uint64_t *)&g[REG_RAX], (uint64_t *)&g[REG_RCX], (uint64_t *)&g[REG_RDX], (uint64_t *)&g[REG_RBX],
                                     (uint64_t *)&g[REG_RSP], (uint64_t *)&g[REG_RBP], (uint64_t *)&g[REG_RSI], (uint64_t *)&g[REG_RDI],
                                     (uint64_t *)&g[REG_R8], (uint64_t *)&g[REG_R9], (uint64_t *)&g[REG_R10], (uint64_t *)&g[REG_R11],
                                     (uint64_t *)&g[REG_R12], (uint64_t *)&g[REG_R13], (uint64_t *)&g[REG_R14], (uint64_t *)&g[REG_R15] };
        if (on_mmio((uintptr_t)si->si_addr, (uint64_t *)&g[REG_RIP], regs)) return;
    }
#endif
#if defined(__APPLE__) && defined(__x86_64__)
    uintptr_t pc = (uintptr_t)uc->uc_mcontext->__ss.__rip;
#elif defined(__APPLE__) && defined(__aarch64__)
    uintptr_t pc = (uintptr_t)uc->uc_mcontext->__ss.__pc;
#elif defined(__x86_64__)
    uintptr_t pc = (uintptr_t)uc->uc_mcontext.gregs[REG_RIP];
#else
    uintptr_t pc = 0;
#endif
    on_fault(sig, (uintptr_t)si->si_addr, pc);
}
#endif

static void install_fault_handlers(void)
{
    const char *trap = getenv("AMI68X_CHIPTRAP");   /* =1: every access through the fault, to compare */
    if (!(trap && *trap == '1')) g_mmio = mmio_direct;
#ifdef _WIN32
    win_fault_handler(on_win_fault);
    win_mmio_handler(on_mmio);
#else
    struct sigaction sa = { 0 };
    sa.sa_sigaction = on_segv;
    sa.sa_flags = SA_SIGINFO | SA_NODEFER;          /* a fault while one is handled (the blitter, started by a register write) */
    sigaction(SIGSEGV, &sa, NULL);
    sigaction(SIGBUS, &sa, NULL);
#endif
}

static void usage(void)
{
    fprintf(stderr,
        "usage: ami68x [options] <amiga-program> [arguments...]\n"
        "\n"
        "Runs an AmigaOS 68k command-line program (hunk executable) natively:\n"
        "68k code is translated to x86-64, AmigaOS calls are served by the host.\n"
        "\n"
        "options:\n"
        "  -t            trace every library call\n"
        "  -s            stop at the first unimplemented library function\n"
        "  -v            print translation statistics at exit\n"
        "  -i            interpret pre-decoded blocks only (no x86-64 JIT)\n"
        "  -w            start it as from Workbench: no CLI, a WBStartup message with\n"
        "                the program and the files that follow as WBArgs\n"
        "  -m <MB>       fast RAM size (default 64)\n"
        "  -a <MB>       AvailMem tells programs at most this much free memory: for\n"
        "                old programs that miscount with more (Deluxe Paint: 30 by itself)\n"
        "  -S <KB>       stack size (default 256)\n"
        "  -A NAME=dir   add an assign, e.g. -A Work=/home/me/amiga or -A C=DF0:C\n"
        "  -L name       use the library name from disk (LIBS:), not ami68x's own,\n"
        "                e.g. -L workbench.library\n"
        "  -P dir        add a directory to the command search path (for child programs)\n"
        "  -M NAME=file  mount a device served by an AmigaDOS handler: file is a\n"
        "                DOSDrivers entry, a MountList, the handler itself or a\n"
        "                disk image (ADF/HDF), e.g. -M DF0=disk.adf\n"
        "  -n            started from a disk, do not mount the ADF/HDF files of\n"
        "                the current directory (Work:) as further disks\n"
        "  -z <n>        window scale: host pixels per Amiga pixel, 1.5 too (default 2)\n"
        "  -I <set>      show the icons of an icon set: a directory of .info files\n"
        "                or an LhA archive, e.g. NewIcons46.lha or StandardGlowIcons.lha\n"
        "                from Aminet; repeat it to fall back to further sets\n"
        "                (also AMI68X_ICONS, the sets separated by ';')\n"
        "  -b            menus in the bar on the window's title bar, as on the Amiga\n"
        "                (default: pop-up menus at the pointer)\n"
        "\n"
        "       ami68x [--settings]\n"
        "  with no arguments (a double click on its icon), or with --settings\n"
        "  (--impostazioni): the settings window, where the Workbench's disk,\n"
        "  the Work: folder, the Kickstarts and the games' picture are chosen;\n"
        "  once saved, a start with no arguments opens the Workbench at once\n"
        "  (Shift held: the window again)\n"
        "\n"
        "       ami68x <disk.adf|disk.hdf|game.slave|game.lha>...\n"
        "  as a double click on these files opens them: a disk with C/LoadWB\n"
        "  starts as the Workbench, other disks go into the Workbench of the\n"
        "  settings, a Slave (or a WHDLoad game's icon) starts the game; a\n"
        "  game's LhA archive is unpacked once into ~/.ami68x/WHDLoad/<name>\n"
        "  (again only when the archive changes) and started from there\n"
        "\n"
        "       ami68x -X <archive.lha> <dir>\n"
        "  extracts an LhA archive (also one inside a self-extracting .run) into a\n"
        "  host directory, with ami68x's own LhA reader, and exits\n"
        "\n"
        "       ami68x --whdinfo <file.slave>\n"
        "       ami68x --whdload <file.slave>|<icon.info> [Data=<dir>] [Custom1=<n>...] [WHDLoad options]\n"
        "  checks a WHDLoad Slave and prints what it asks for (memory, keys,\n"
        "  Kickstart, configuration); nothing of it is run\n"
        "\n"
        "       ami68x --netbsd <kernel> [disk image [disk image]] [-m <MB>] [-g] [-s] [-a]\n"
        "  starts NetBSD/amiga (experimental) on an Amiga 4000 of its own, with a\n"
        "  68030, its MMU and IDE disks; the console is this terminal, Ctrl+] leaves\n"
        "  (-m: memory, default 64; -g: the Amiga's screen in a window, with keyboard\n"
        "  and mouse; -s: single user; -a: asks for the root disk)\n");
    exit(10);
}

static char *join_args(int argc, char **argv)
{
    size_t n = 2;
    for (int i = 0; i < argc; i++) n += strlen(argv[i]) * 2 + 3;
    char *s = malloc(n), *p = s;
    for (int i = 0; i < argc; i++) {
        if (i) *p++ = ' ';
        int q = !*argv[i] || strpbrk(argv[i], " \t=;\"") != NULL;
        if (q) *p++ = '"';
        for (const char *a = argv[i]; *a; a++) {
            if (q && (*a == '"' || *a == '*')) *p++ = '*';
            *p++ = *a;
        }
        if (q) *p++ = '"';
    }
    *p++ = '\n';
    *p = 0;
    return s;
}

static void mkdirs(const char *p);

/* ENV:Sys, as on every Amiga, and the Workbench's settings when there are
 * none yet: its main window as an ordinary window (scrollers at the bottom
 * and on the right) instead of a backdrop as big as the desktop. Backdrop
 * (Workbench menu) then Window > Snapshot > Window gives the backdrop back. */
static void default_prefs(const char *env)
{
    char p[PATH_MAX];
    snprintf(p, sizeof p, "%s/sys", env);
    mkdirs(p);
    snprintf(p, sizeof p, "%s/sys/wbconfig.prefs", env);
    struct stat st;
    if (stat(p, &st) == 0) return;
    static const unsigned char wbcf[54] = {
        'F', 'O', 'R', 'M', 0, 0, 0, 46, 'P', 'R', 'E', 'F',
        'P', 'R', 'H', 'D', 0, 0, 0, 6, 0, 0, 0, 0, 0, 0,
        'W', 'B', 'C', 'F', 0, 0, 0, 20,
        0, 0, 0, 1, 0, 0, 0, 0,                          /* 1: the box below is used */
        0, 0, 0, 11, 500 >> 8, 500 & 255, 0, 220,         /* left, top, width, height */
        0, 0, 0, 0 };
    FILE *f = fopen(p, "wb");
    if (!f) return;
    fwrite(wbcf, 1, sizeof wbcf, f);
    fclose(f);
}

static void mkdirs(const char *p)
{
    char tmp[PATH_MAX];
    snprintf(tmp, sizeof tmp, "%s", p);
    for (char *s = tmp + 1; *s; s++) {
        if (*s == '/') { *s = 0; mkdir(tmp, 0755); *s = '/'; }
    }
    mkdir(tmp, 0755);
}

/* what is in a directory, deleted (RAM: of a disk that boots starts empty) */
static void empty_dir(const char *p)
{
    DIR *d = opendir(p);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char sub[PATH_MAX];
        snprintf(sub, sizeof sub, "%s/%s", p, e->d_name);
        struct stat st;
        if (stat(sub, &st) == 0 && S_ISDIR(st.st_mode)) { empty_dir(sub); rmdir(sub); }
        else remove(sub);
    }
    closedir(d);
}

/* the RAM: of a disk that boots is emptied at the start: not while another
 * ami68x has it as its own, then the next one (p-2, p-3...). The programs
 * run without a disk share theirs, which is never emptied */
static void ram_own(char *p, size_t max)
{
    size_t n = strlen(p);
    char lock[PATH_MAX + 8];
    for (int k = 1; k < 100; k++) {
        if (k > 1) snprintf(p + n, max - n, "-%d", k);
        snprintf(lock, sizeof lock, "%s.lock", p);
        if (host_hold_file(lock)) return;
    }
    snprintf(p + n, max - n, "-p%ld", (long)getpid());
}

/* ami68x -X archive dir: every member of an LhA archive into dir. An
   Aminet .run (an executable that extracts itself) holds the archive after
   its code: the first header found that reads as one is taken. */
int host_extract_lha(const char *arcpath, const char *dir, int quiet)
{
    FILE *f = fopen(arcpath, "rb");
    if (!f) { fprintf(stderr, "ami68x: %s: cannot open\n", arcpath); return 20; }
    fseek(f, 0, SEEK_END);
    long len = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *b = len > 0 ? malloc((size_t)len) : NULL;
    if (!b || fread(b, 1, (size_t)len, f) != (size_t)len) { fclose(f); free(b); fprintf(stderr, "ami68x: %s: cannot read\n", arcpath); return 20; }
    fclose(f);
    int total = 0, bad = 0, narc = 0;
    for (size_t p = 0; p + 22 <= (size_t)len; p++) {
        if (b[p + 2] != '-' || b[p + 3] != 'l' || b[p + 6] != '-' || b[p + 20] > 2) continue;
        lha_entry_t *e = NULL;
        int n = lha_index(b + p, (size_t)len - p, &e);
        if (n <= 0) { lha_free_index(e, 0); continue; }
        narc++;
        size_t end = p;
        for (int k = 0; k < n; k++) {
            if (e[k].off + e[k].packed > end - p) end = p + e[k].off + e[k].packed;
            const char *nm = e[k].name ? e[k].name : "";
            int up = 0;                                 /* a ".." component would leave dir */
            for (const char *c = nm; *c; c = strchr(c, '/') ? strchr(c, '/') + 1 : c + strlen(c))
                if (c[0] == '.' && c[1] == '.' && (c[2] == '/' || !c[2])) up = 1;
            if (!*nm || nm[0] == '/' || up) { bad++; continue; }
            uint8_t *data = lha_extract(b + p, &e[k]);
            if (!data && e[k].orig) { fprintf(stderr, "ami68x: %s: %s: damaged\n", arcpath, nm); bad++; continue; }
            char path[PATH_MAX];
            snprintf(path, sizeof path, "%s/%s", dir, nm);
            char *sl = strrchr(path, '/');
            if (sl) { *sl = 0; mkdirs(path); *sl = '/'; }
            FILE *o = fopen(path, "wb");
            if (!o || (e[k].orig && fwrite(data, 1, e[k].orig, o) != e[k].orig)) { fprintf(stderr, "ami68x: %s: cannot write\n", path); bad++; }
            else total++;
            if (o) fclose(o);
            free(data);
        }
        lha_free_index(e, n);
        p = end - 1;                                    /* a .run may hold several archives */
    }
    free(b);
    if (!narc) { fprintf(stderr, "ami68x: %s: not an LhA archive\n", arcpath); return 20; }
    if (!quiet) printf("%s: %d files%s\n", arcpath, total, bad ? ", some not extracted" : "");
    return bad ? 10 : 0;
}

int main(int argc, char **argv)
{
#ifdef _WIN32
    win_init();
#endif
    uint32_t fast_mb = 64, stack_kb = 256;
    const char *extra_assigns[32], *mounts[16];
    int nextra = 0, nmount = 0, wb = 0, automount = 1, defer_assign[32] = { 0 };
    const char *themes[8];                        /* -I: added once the disks are mounted */
    int nthemes = 0;
    int i;
    /* a double click on ami68x: the settings window, or the Workbench at once */
    int settings = argc == 2 && (!strcmp(argv[1], "--settings") || !strcmp(argv[1], "--impostazioni"));
    if (argc == 1 || settings) {
        int r = launcher(&argc, &argv, settings);
        if (r == 1) return 0;
        if (r < 0) usage();
    } else if (argc >= 2 && argv[1][0] != '-') {
        /* files opened with ami68x: disks, a game; else a program */
        int r = launcher_open(&argc, &argv);
        if (r == 1) return 0;
        if (r < 0) launcher_hold_console();
    }
    if (argc == 4 && !strcmp(argv[1], "-X")) return host_extract_lha(argv[2], argv[3], 0);
    if (argc == 3 && !strcmp(argv[1], "--whdinfo")) return whd_info(argv[2]);
    if (argc >= 3 && !strcmp(argv[1], "--netbsd")) return unix_run(argc - 2, argv + 2);
    if (argc >= 3 && !strcmp(argv[1], "--whdload")) {
        install_fault_handlers();
        launcher_capture_game();
        int r = whd_run(argc - 2, argv + 2);
        launcher_exit_code(r);
        return r;
    }
    for (i = 1; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
        const char *o = argv[i];
        if (!strcmp(o, "--")) { i++; break; }
        if (!strcmp(o, "-t")) g_trace_calls = 1;
        else if (!strcmp(o, "-s")) g_strict = 1;
        else if (!strcmp(o, "-v")) { g_verbose = 1; show_stats = 1; }
        else if (!strcmp(o, "-i")) g_use_jit = 0;
        else if (!strcmp(o, "-w")) wb = 1;
        else if (!strcmp(o, "-n")) automount = 0;
        else if (!strcmp(o, "-p")) iprefs = 0;
        else if (!strcmp(o, "-b")) { extern int g_menu_bar; g_menu_bar = 1; }
        else if (!strcmp(o, "-m") && i + 1 < argc) fast_mb = (uint32_t)atoi(argv[++i]);
        else if (!strcmp(o, "-a") && i + 1 < argc) { int mb = atoi(argv[++i]); g_avail_cap = mb > 0 && mb < 4096 ? (uint32_t)mb << 20 : 0; }
        else if (!strcmp(o, "-S") && i + 1 < argc) stack_kb = (uint32_t)atoi(argv[++i]);
        else if (!strcmp(o, "-A") && i + 1 < argc && nextra < 32) extra_assigns[nextra++] = argv[++i];
        else if (!strcmp(o, "-L") && i + 1 < argc) os_prefer_disk(argv[++i]);
        else if (!strcmp(o, "-P") && i + 1 < argc) dos_add_cmd_path(argv[++i]);
        else if (!strcmp(o, "-I") && i + 1 < argc && nthemes < 8) themes[nthemes++] = argv[++i];
        else if (!strcmp(o, "-M") && i + 1 < argc && nmount < 16) mounts[nmount++] = argv[++i];
        else if (!strcmp(o, "-z") && i + 1 < argc) g_disp_scale = disp_scale_round(atof(argv[++i]));
        else usage();
    }
    if (i >= argc) usage();
    if (fast_mb < 1 || fast_mb > 1024) fast_mb = 64;
    if (stack_kb < 4) stack_kb = 4;

    const char *prog = argv[i];
    char progpath[PATH_MAX], progdir[PATH_MAX];
    int on_device = 0;                            /* the program is on a mounted device: DF0:c/Dir */
    if (!realpath(prog, progpath) && dos_is_whdload_name(prog)) {   /* ami68x's own WHDLoad: ami68x -w WHDLoad game */
        if (!getcwd(progdir, sizeof progdir)) snprintf(progdir, sizeof progdir, "/");
        snprintf(progpath, sizeof progpath, "%.4000s/WHDLoad", progdir);
    } else if (!realpath(prog, progpath)) {
        if (!nmount || !strchr(prog, ':')) { fprintf(stderr, "ami68x: %s: not found\n", prog); launcher_exit_code(20); return 20; }
        on_device = 1;
        snprintf(progpath, sizeof progpath, "%s", prog);
        if (!getcwd(progdir, sizeof progdir)) snprintf(progdir, sizeof progdir, "/");
    } else {
        snprintf(progdir, sizeof progdir, "%s", progpath);
        *strrchr(progdir, '/') = 0;
        if (!*progdir) snprintf(progdir, sizeof progdir, "/");
    }

    install_fault_handlers();

    mem_init(fast_mb);
    chip_host_init();
    { const char *cl = getenv("AMI68X_CHIPLOG"); g_chip_log = cl && *cl == '1'; }
    translate_init();
    jit_init();
    mem_alloc_init();

    /* assigns */
    char cwd[PATH_MAX], tmp[PATH_MAX];
    if (!getcwd(cwd, sizeof cwd)) snprintf(cwd, sizeof cwd, "/");
    dos_add_assign("SYS", cwd);
    const char *td = getenv("TMPDIR");
    size_t pl = strlen(prog);
    int disk_boot = on_device && pl && prog[pl - 1] == ':';   /* ami68x -M DH0=wb.hdf DH0: */
    snprintf(tmp, sizeof tmp, "%s/ami68x-ram-%u%s", td && *td ? td : "/tmp", (unsigned)getuid(), disk_boot ? "-boot" : "");
    if (disk_boot) ram_own(tmp, sizeof tmp);
    mkdirs(tmp);
    if (disk_boot) empty_dir(tmp);                /* a fresh RAM:, as after a reset */
    dos_add_assign("RAM", tmp);
    snprintf(tmp + strlen(tmp), sizeof tmp - strlen(tmp), "/T");
    if (!disk_boot) mkdirs(tmp);                  /* a booting disk's Startup-Sequence makes it */
    dos_add_assign("T", tmp);
    const char *home = getenv("HOME");
    snprintf(tmp, sizeof tmp, "%s/.ami68x/env", home ? home : "/tmp");
    mkdirs(tmp);
    dos_add_assign("ENV", tmp);
    dos_add_assign("ENVARC", tmp);
    default_prefs(tmp);
    dos_add_assign("HOST", "/");
    dos_add_assign("PROGDIR", progdir);
    for (int k = 0; k < nextra; k++) {
        char *eq = strchr(extra_assigns[k], '=');
        if (!eq) usage();
        *eq = 0;
#ifdef _WIN32
        for (char *q = eq + 1; *q; q++) if (*q == '\\') *q = '/';   /* C:\Amiga\libs -> C:/Amiga/libs */
#endif
        struct stat ast;
        if (strchr(eq + 1, ':') && stat(eq + 1, &ast) != 0) defer_assign[k] = 1;   /* DEV:path */
        else dos_add_assign(extra_assigns[k], eq + 1);
    }

    dos_add_cmd_path(progdir);   /* commands next to the main program, like vbcc:bin */
    exec_init();
    dos_init();
    for (int k = 0; k < nmount; k++) {
        char dev[64];
        const char *eq = strchr(mounts[k], '=');
        if (!eq || eq == mounts[k] || (size_t)(eq - mounts[k]) >= sizeof dev) usage();
        snprintf(dev, sizeof dev, "%.*s", (int)(eq - mounts[k]), mounts[k]);
        if (dos_mount(dev, eq + 1)) { launcher_exit_code(20); return 20; }
    }
    for (int k = 0; k < nextra; k++)
        if (defer_assign[k]) dos_defer_assign(extra_assigns[k], extra_assigns[k] + strlen(extra_assigns[k]) + 1, 0);
    if (on_device) {
        /* started from a disk, as an Amiga boots: SYS: and the system
         * directories are on it (unless -A says otherwise), the host
         * directory is the volume Work: */
        static const char *const boot[][2] = { { "SYS", "" }, { "C", "C" }, { "S", "S" }, { "L", "L" },
                                               { "DEVS", "Devs" }, { "FONTS", "Fonts" }, { "LIBS", "Libs" },
                                               { "ENVARC", "Prefs/Env-Archive" }, { "LOCALE", "Locale" } };
        char dev[64], t[96];
        snprintf(dev, sizeof dev, "%.*s", (int)(strchr(prog, ':') - prog + 1), prog);
        for (unsigned b = 0; b < sizeof boot / sizeof *boot; b++) {
            int given = 0;
            for (int k = 0; k < nextra; k++) if (!strcasecmp(extra_assigns[k], boot[b][0])) given = 1;
            if (given) continue;
            snprintf(t, sizeof t, "%s%s", dev, boot[b][1]);
            dos_defer_assign(boot[b][0], t, 1);
            if (!b) dos_add_assign("Work", cwd);
        }
        if (automount) dos_automount_dir(cwd);    /* the disk images in Work: are in drives */
    }
    misc_init();
    icon_init();
    /* icon sets: on the host, or on the disks just mounted (DH0:Icone/...) */
    for (int k = 0; k < nthemes; k++) icon_theme_add(themes[k]);
    const char *ienv = getenv("AMI68X_ICONS");
    if (ienv && *ienv) {
        char *dup = strdup(ienv), *save = NULL;
        for (char *t = strtok_r(dup, ";", &save); t; t = strtok_r(NULL, ";", &save)) if (*t) icon_theme_add(t);
        free(dup);
    }
    gfx_init();
    audio_init();
    {
        extern uint32_t g_watch_addr, g_watch_val;
        const char *wa = getenv("AMI68X_WATCH");
        if (wa) { g_watch_addr = (uint32_t)strtoul(wa, NULL, 16); g_watch_val = rd32(g_watch_addr); }
    }
    iffparse_init();
    lowlevel_init();
    intui_init();
    g_dosbase = os_open_library("dos.library", 0);

    /* stubs: return-to-native and program exit */
    uint32_t stubs = mem_alloc(8, MEMF_PUBLIC);
    wr16_raw(stubs, LINEA_BASE | HLE_RET);
    wr16_raw(stubs + 2, LINEA_BASE | HLE_EXIT);
    g_ret_stub = stubs;

    int err = 0;
    uint32_t seglist = on_device ? dos_boot_seglist(prog, 0)
                     : dos_is_whdload_name(prog) ? dos_whdload_seglist() : load_seg(progpath, &err);
    int wb_on_disk = 0;                           /* -w prog DF0:file: its WBArg lock comes from the disk */
    for (int k = i + 1; wb && nmount && k < argc; k++) if (strchr(argv[k], ':')) wb_on_disk = 1;
    if (seglist && !on_device && (dos_deferred_assigns() || wb_on_disk)) seglist = dos_boot_seglist(NULL, seglist);
    if (!seglist) {
        fprintf(stderr, "ami68x: %s: %s (error %d)\n", prog,
                err == 121 ? "not an AmigaOS executable" : err == 103 ? "out of memory" : "cannot load", err);
        launcher_exit_code(20);
        return 20;
    }

    const char *pname = strrchr(prog, '/') ? strrchr(prog, '/') + 1 : prog;
    char *args = join_args(argc - i - 1, argv + i + 1);
    uint32_t stacksize = stack_kb * 1024;
    if (wb && !on_device) {                       /* the stack size in the program's icon (on a disk
                                                     it could only be read once the handler runs) */
        char aname[PATH_MAX];
        dos_to_amiga(progpath, aname, sizeof aname);
        uint32_t dob = icon_get(aname);
        if (dob && rd32(dob + 74) > stacksize) stacksize = (rd32(dob + 74) + 3) & ~3u;
    }
    dos_setup_process(pname, wb ? "" : args, seglist, stacksize, progdir);
    if (wb) dos_wb_start(seglist, progpath, argc - i - 1, argv + i + 1);

    uint32_t stack = mem_alloc(stacksize, MEMF_PUBLIC);
    if (!stack) fatal("cannot allocate %u KB of stack", stack_kb);
    uint32_t top = stack + stacksize;
    wr32(g_this_task + TC_SPLOWER, stack);
    wr32(g_this_task + TC_SPUPPER, top);

    cpu_t *c = &g_cpu;
    cpu_reset(c);
    c->a[7] = top - 8;
    wr32(top - 8, stubs + 2);      /* return address: program exit */
    wr32(top - 4, stacksize);      /* 4(sp) = stack size */
    wr32(g_this_task + PR_RETURNADDR, top - 4);   /* as dos: the stack size word, entry sp + 4 */
    uint32_t argp = rd32(g_this_task + PR_ARGUMENTS);
    c->d[0] = (uint32_t)strlen(args);
    c->a[0] = argp;
    c->a[6] = g_execbase;
    c->pc = BADDR(seglist) + 4;

    /* LoadWB from a disk: IPrefs first, as the Startup-Sequence runs it (it
       stays on as a process of its own and applies the preferences) */
    if (on_device && iprefs && !strcasecmp(pname, "LoadWB")) {
        char ip[PATH_MAX];                        /* next to LoadWB: the disk's C: */
        snprintf(ip, sizeof ip, "%.*sIPrefs", (int)(pname - prog), prog);
        dos_boot_command(ip);
        cpu_reset(c);
        c->a[7] = top - 8; c->d[0] = (uint32_t)strlen(args); c->a[0] = argp; c->a[6] = g_execbase;
        c->pc = BADDR(seglist) + 4;
    }
    cpu_run(c);
    os_exit((int)c->d[0]);
}
