/* ami68x with no arguments, as a double click on its icon starts it: the
 * settings window, where one chooses the Workbench's disk (an HDF with
 * AmigaOS installed, or the Workbench 3.1 floppy as an ADF), the folder
 * that becomes Work:, where the Kickstart ROMs are, the Workbench's icons
 * and how the WHDLoad games look. Saved, the next double click starts the
 * Workbench at once; Shift held while it starts (or ami68x --settings)
 * brings the window back.
 *
 * The settings are in ~/.ami68x/ami68x.prefs (Windows: %USERPROFILE%\.ami68x),
 * lines of Workbench=, Work=, Kickstarts=, Icons= and AutoStart=; the games'
 * picture in whdload.prefs, the default of every game (the toolbar's
 * buttons change only the game being played). */
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include <fcntl.h>
#include "launcher.h"
#include "util.h"
#include "whd.h"
#include "display.h"
#include "os.h"
#include "lha.h"
#include <dirent.h>
#ifndef _WIN32
#include <sys/wait.h>
#endif
#ifdef HAVE_SDL
#include <SDL2/SDL.h>
#ifdef _WIN32
#include <SDL2/SDL_syswm.h>
#endif
#endif
#ifdef _WIN32
#include <windows.h>
#include <commdlg.h>
#include <shlobj.h>
#include <shellapi.h>
#include <conio.h>
#endif
#ifdef __APPLE__
#include <mach-o/dyld.h>
#include <dlfcn.h>
#endif

typedef struct {
    char wb[PATH_MAX];                            /* the Workbench's disk: .hdf or .adf */
    char work[PATH_MAX];                          /* Work:; empty = ami68x's folder */
    char kick[PATH_MAX];                          /* the Kickstart ROMs; empty = the usual places */
    int icons;                                    /* 0 the disk's own, 1 NewIcons, 2 GlowIcons */
    int filter, fit, fs;                          /* the games' picture (whd.h's numbers), full screen */
    int resume;                                   /* a game starts and it has a saved state: WHD_RESUME_* */
    int autostart;                                /* the next start opens the Workbench at once */
} lprefs_t;

static char exedir[PATH_MAX];                     /* where ami68x is: libs/, NewIcons46.lha */
static int it;                                    /* Italian */
#define T(i, e) (it ? (i) : (e))

static const char *base_name(const char *p);
static const char *const icon_keys[3] = { "Disk", "NewIcons", "GlowIcons" };

#ifdef _WIN32
static void slashes(char *p) { for (; *p; p++) if (*p == '\\') *p = '/'; }
#endif

static void exe_dir(void)
{
    char p[PATH_MAX] = "";
#ifdef _WIN32
    DWORD n = GetModuleFileNameA(NULL, p, sizeof p);
    if (!n || n >= sizeof p) p[0] = 0;
    slashes(p);
#elif defined(__APPLE__)
    char raw[PATH_MAX];
    uint32_t n = sizeof raw;
    if (_NSGetExecutablePath(raw, &n) != 0 || !realpath(raw, p)) p[0] = 0;
#else
    ssize_t n = readlink("/proc/self/exe", p, sizeof p - 1);
    p[n > 0 ? n : 0] = 0;
#endif
    char *sl = strrchr(p, '/');
    if (sl) *sl = 0;
    else if (!getcwd(p, sizeof p)) snprintf(p, sizeof p, ".");
    snprintf(exedir, sizeof exedir, "%s", p);
}

static int is_file(const char *p)
{
    struct stat st;
    return *p && stat(p, &st) == 0 && S_ISREG(st.st_mode);
}

static int is_dir(const char *p)
{
    struct stat st;
    return *p && stat(p, &st) == 0 && S_ISDIR(st.st_mode);
}

static int has_ext(const char *p, const char *ext)
{
    size_t l = strlen(p), e = strlen(ext);
    return l > e && !strcasecmp(p + l - e, ext);
}

/* ~/.ami68x/ami68x.prefs */
static int prefs_path(char *out, size_t n, int make)
{
    const char *home = getenv("HOME");
    if (!home || !*home) return 0;
    if (make) {
        snprintf(out, n, "%.3900s/.ami68x", home);
        mkdir(out, 0755);
    }
    snprintf(out, n, "%.3900s/.ami68x/ami68x.prefs", home);
    return 1;
}

/* 1 = the file was there */
static int prefs_load(lprefs_t *p)
{
    memset(p, 0, sizeof *p);
    p->autostart = 1;
    whd_video_prefs_read(&p->filter, &p->fit, &p->fs, &p->resume);
    char path[4096], line[PATH_MAX + 32];
    FILE *f = prefs_path(path, sizeof path, 0) ? fopen(path, "r") : NULL;
    if (!f) return 0;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        char *v = strchr(line, '=');
        if (!v) continue;
        *v++ = 0;
        if (!strcasecmp(line, "Workbench")) snprintf(p->wb, sizeof p->wb, "%s", v);
        else if (!strcasecmp(line, "Work")) snprintf(p->work, sizeof p->work, "%s", v);
        else if (!strcasecmp(line, "Kickstarts")) snprintf(p->kick, sizeof p->kick, "%s", v);
        else if (!strcasecmp(line, "AutoStart")) p->autostart = !strcasecmp(v, "Yes") || atoi(v) == 1;
        else if (!strcasecmp(line, "Icons"))
            for (int k = 0; k < 3; k++) if (!strcasecmp(v, icon_keys[k])) p->icons = k;
    }
    fclose(f);
    return 1;
}

static int prefs_save(const lprefs_t *p)
{
    char path[4096];
    if (!prefs_path(path, sizeof path, 1)) return -1;
    FILE *f = fopen(path, "w");
    if (!f) return -1;
    fprintf(f, "Workbench=%s\nWork=%s\nKickstarts=%s\nIcons=%s\nAutoStart=%s\n",
            p->wb, p->work, p->kick, icon_keys[p->icons % 3], p->autostart ? "Yes" : "No");
    if (fclose(f)) return -1;
    return whd_video_prefs_write(p->filter, p->fit, p->fs, p->resume);
}

/* the command line to run, kept here: main() goes on with it */
static char *nargv[48];
static char nbuf[6][PATH_MAX + 32];
/* further disks to put in drives, from a double click or files dropped on
 * ami68x's icon: DF1:, DH1:... after the Workbench's own */
enum { MAXDISKS = 8 };
static char disk[MAXDISKS][PATH_MAX], diskarg[MAXDISKS][PATH_MAX + 8];
static int ndisks;

/* the Work: folder as the current directory, the Kickstarts for the games;
 * 0 = done, else a message in err. A game does not need Work: (its files
 * are next to its Slave): a Work: folder that is gone does not stop it */
static int place(const lprefs_t *p, char *err, size_t errn, int game)
{
    const char *work = *p->work ? p->work : exedir;
    if (chdir(work) != 0 && !game) {
        snprintf(err, errn, T("Non riesco ad aprire la cartella Work: %s", "Cannot open the Work: folder %s"), work);
        return -1;
    }
    if (*p->kick) {
        char v[PATH_MAX * 2];
        const char *old = getenv("AMI68X_KICKSTARTS");
        snprintf(v, sizeof v, "%s%s%s", p->kick, old && *old ? ";" : "", old && *old ? old : "");
#ifdef _WIN32
        _putenv_s("AMI68X_KICKSTARTS", v);
#else
        setenv("AMI68X_KICKSTARTS", v, 1);
#endif
    }
    return 0;
}

/* a disk for the Workbench: 0 = it has one; else why not, in err */
static int wb_disk_bad(const char *wb, char *err, size_t errn)
{
    int sys = dos_image_probe(wb, NULL, 0);
    if (sys < 0) {
        snprintf(err, errn, T("%s non \xE8 un disco AmigaDOS leggibile: il file \xE8 rovinato o incompleto, oppure \xE8 un gioco che "
                              "parte da solo dal dischetto. Scegli l'HDF con AmigaOS installato o il dischetto del Workbench.",
                              "%s is not a readable AmigaDOS disk: the file is damaged or incomplete, or it is a game that boots "
                              "by itself from the floppy. Choose the HDF with AmigaOS installed or the Workbench floppy."), base_name(wb));
        return -1;
    }
    if (sys == 0) {
        snprintf(err, errn, T("%s non ha il Workbench (manca C/LoadWB): scegli l'HDF con AmigaOS installato o il dischetto del Workbench.",
                              "%s has no Workbench (no C/LoadWB): choose the HDF with AmigaOS installed or the Workbench floppy."), base_name(wb));
        return -1;
    }
    return 0;
}

/* StandardGlowIcons from Aminet: a collection of icons by many authors
 * whose readme gives no permission to pass it on, so ami68x does not ship
 * it (NewIcons' licence allows it, intact). Chosen in the settings and not
 * beside ami68x, the user is asked and it is fetched from Aminet itself,
 * as the user would. 0 = it is there now */
static int ask(const char *m);
#define GLOW_URL "https://aminet.net/pix/gicon/StandardGlowIcons.lha"
static int glow_path(char *out, size_t n) { snprintf(out, n, "%.4000s/StandardGlowIcons.lha", exedir); return is_file(out); }

static int lha_ok(const char *path)
{
    unsigned char b[8];
    struct stat st;
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    size_t r = fread(b, 1, sizeof b, f);
    fclose(f);
    return r == sizeof b && !memcmp(b + 2, "-lh", 3) && !stat(path, &st) && st.st_size > 100000;
}

static int glow_fetch(void)
{
    char dst[4200], tmp[4300];
    if (glow_path(dst, sizeof dst)) return 0;
    if (!ask(T("Le icone GlowIcons (StandardGlowIcons.lha) non sono incluse in ami68x: sono di molti autori "
               "e il loro readme non ne permette la ridistribuzione.\n\nScaricarle adesso da Aminet "
               "(aminet.net, circa 8 MB) nella cartella di ami68x?",
               "The GlowIcons (StandardGlowIcons.lha) are not included in ami68x: they are by many authors "
               "and their readme does not allow passing them on.\n\nDownload them now from Aminet "
               "(aminet.net, about 8 MB) into ami68x's folder?"))) return -1;
    snprintf(tmp, sizeof tmp, "%s.part", dst);
    remove(tmp);
#ifdef _WIN32
    typedef HRESULT (WINAPI *dl_t)(void *, const char *, const char *, DWORD, void *);
    HMODULE um = LoadLibraryA("urlmon.dll");
    dl_t dl = um ? (dl_t)(void *)GetProcAddress(um, "URLDownloadToFileA") : NULL;
    int ok = dl && dl(NULL, GLOW_URL, tmp, 0, NULL) == S_OK;
#else
    int ok = 0;
    pid_t pid = fork();
    if (pid == 0) {
        execlp("curl", "curl", "-fsSL", "--max-time", "300", "-o", tmp, GLOW_URL, (char *)NULL);
        _exit(127);
    }
    if (pid > 0) { int st; ok = waitpid(pid, &st, 0) == pid && WIFEXITED(st) && WEXITSTATUS(st) == 0; }
#endif
    if (ok && lha_ok(tmp) && !rename(tmp, dst)) return 0;
    remove(tmp);
    return -2;
}

/* the Workbench: ami68x -M DH0=disk.hdf DH0:, or for the floppy
 * ami68x -L workbench.library -A LIBS=<ami68x>/libs -M DF0=disk.adf DF0:C/LoadWB */
static int build_wb_from(const lprefs_t *p, const char *wb, char *argv0, int *argc, char ***argv, char *err, size_t errn)
{
    if (!*wb) { snprintf(err, errn, "%s", T("Scegli prima il disco del Workbench (HDF o ADF)", "Choose the Workbench's disk first (HDF or ADF)")); return -1; }
    if (!is_file(wb)) { snprintf(err, errn, T("Non trovo %s", "%s not found"), wb); return -1; }
    if (wb_disk_bad(wb, err, errn)) return -1;
    int adf = has_ext(wb, ".adf");
    char lib[PATH_MAX + 32];
    snprintf(lib, sizeof lib, "%s/libs/workbench.library", exedir);
    if (adf && !is_file(lib)) {
        snprintf(err, errn, "%s", T("Per il dischetto ADF serve libs/workbench.library accanto ad ami68x",
                                    "The ADF floppy needs libs/workbench.library next to ami68x"));
        return -1;
    }
    if (place(p, err, errn, 0)) return -1;
    int n = 0;
    nargv[n++] = argv0;
    if (adf) {
        snprintf(nbuf[0], sizeof nbuf[0], "LIBS=%s/libs", exedir);
        nargv[n++] = "-L"; nargv[n++] = "workbench.library";
        nargv[n++] = "-A"; nargv[n++] = nbuf[0];
    }
    snprintf(nbuf[1], sizeof nbuf[1], "%s=%s", adf ? "DF0" : "DH0", wb);
    nargv[n++] = "-M"; nargv[n++] = nbuf[1];
    int df = adf, dh = !adf;                      /* the next free drive of each kind */
    for (int k = 0; k < ndisks; k++) {
        if (!strcmp(disk[k], wb)) continue;
        int h = has_ext(disk[k], ".hdf");
        snprintf(diskarg[k], sizeof diskarg[k], "%s%d=%.4000s", h ? "DH" : "DF", (h ? dh++ : df++) & 15, disk[k]);
        nargv[n++] = "-M"; nargv[n++] = diskarg[k];
    }
    snprintf(nbuf[2], sizeof nbuf[2], "%s/NewIcons46.lha", exedir);
    if (p->icons == 2) {                          /* beside ami68x (fetched from Aminet), else DH0:Icone */
        nargv[n++] = "-I";
        nargv[n++] = glow_path(nbuf[3], sizeof nbuf[3]) ? nbuf[3] : "StandardGlowIcons.lha";
    }
    if (p->icons && is_file(nbuf[2])) { nargv[n++] = "-I"; nargv[n++] = nbuf[2]; }
    nargv[n++] = adf ? "DF0:C/LoadWB" : "DH0:";
    nargv[n] = NULL;
    *argc = n;
    *argv = nargv;
    return 0;
}

static int build_wb(const lprefs_t *p, char *argv0, int *argc, char ***argv, char *err, size_t errn)
{
    return build_wb_from(p, p->wb, argv0, argc, argv, err, errn);
}

/* a WHDLoad game: ami68x --whdload <file.slave or its icon> */
static int build_game(const lprefs_t *p, const char *slave, char *argv0, int *argc, char ***argv, char *err, size_t errn)
{
    if (!is_file(slave)) { snprintf(err, errn, T("Non trovo %s", "%s not found"), slave); return -1; }
    snprintf(nbuf[3], sizeof nbuf[3], "%s", slave);
    if (place(p, err, errn, 1)) return -1;
    nargv[0] = argv0;
    nargv[1] = "--whdload";
    nargv[2] = nbuf[3];
    nargv[3] = NULL;
    *argc = 3;
    *argv = nargv;
    return 0;
}

static int shift_held(void)
{
#ifdef _WIN32
    return (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
#elif defined(__APPLE__)
    /* CGEventSourceFlagsState(kCGEventSourceStateHIDSystemState) & kCGEventFlagMaskShift */
    void *cg = dlopen("/System/Library/Frameworks/CoreGraphics.framework/CoreGraphics", RTLD_LAZY);
    uint64_t (*flags)(int) = cg ? (uint64_t (*)(int))dlsym(cg, "CGEventSourceFlagsState") : NULL;
    return flags && (flags(1) & 0x20000);
#else
    return 0;
#endif
}

#ifndef _WIN32
static void latin1_to_utf8(const char *in, char *out, size_t max)
{
    size_t o = 0;
    for (const unsigned char *p = (const unsigned char *)in; *p && o + 3 < max; p++) {
        if (*p < 0x80) out[o++] = (char)*p;
        else { out[o++] = (char)(0xC0 | (*p >> 6)); out[o++] = (char)(0x80 | (*p & 0x3F)); }
    }
    out[o] = 0;
}
#endif

/* a message in a window of the host's own (Latin-1 text) */
static void alert(const char *m)
{
#ifdef _WIN32
    MessageBoxA(NULL, m, "ami68x", MB_OK | MB_ICONWARNING | MB_SETFOREGROUND);
#else
    char u[4096];
    latin1_to_utf8(m, u, sizeof u);
#ifdef HAVE_SDL
    if (SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, "ami68x", u, NULL) == 0) return;
#endif
    fprintf(stderr, "ami68x: %s\n", u);
#endif
}

/* ---- no console to read what ami68x writes (a double click): it goes into
 * .ami68x/ami68x.log, and a run that fails shows its last lines ---- */
#ifdef _WIN32
static int noconsole;                             /* the console was let go */
#endif
static char logpath[PATH_MAX];
static int exit_code;

void launcher_exit_code(int code) { exit_code = code; }
int launcher_logging(void) { return *logpath != 0; }

static void report(void)
{
    if (exit_code < 10 || !*logpath) return;
    fflush(stdout);
    fflush(stderr);
    enum { KEEP = 12 };
    char last[KEEP][200], l[1024];
    int n = 0;
    FILE *f = fopen(logpath, "r");
    if (f) {
        while (fgets(l, sizeof l, f)) {
            if (strstr(l, "unimplemented:") || l[0] == '\n' || l[0] == '\r') continue;   /* the usual notes */
            if (!strncmp(l, "  #", 3)) continue;  /* WHDLoad's details after a fault: for the log (whd_cpu.c) */
            l[strcspn(l, "\r\n")] = 0;
            snprintf(last[n % KEEP], sizeof last[0], "%.199s", l);
            n++;
        }
        fclose(f);
    }
    char body[KEEP * 202] = "";
    for (int k = n > KEEP ? n - KEEP : 0; k < n; k++) {
        size_t b = strlen(body);
        snprintf(body + b, sizeof body - b, "%s\n", last[k % KEEP]);
    }
    char shown[PATH_MAX];                         /* the log's path as the host writes it */
    snprintf(shown, sizeof shown, "%s", logpath);
#ifdef _WIN32
    for (char *q = shown; *q; q++) if (*q == '/') *q = '\\';
#endif
    char m[sizeof body + PATH_MAX + 200];
    snprintf(m, sizeof m, T("ami68x si \xE8 fermato (codice %d).\n\n%s\nTutto quello che ha scritto \xE8 in\n%s",
                            "ami68x stopped (code %d).\n\n%s\nAll it wrote is in\n%s"),
             exit_code, n ? body : T("(nessun messaggio)\n", "(no message)\n"), shown);
    alert(m);
}

void launcher_report(int code)
{
    exit_code = code;
    report();
    exit_code = 0;                                /* once */
}

/* stderr is nowhere to be read: Windows, no console window (a double
 * click, or a game the Workbench started); else /dev/null (the Finder) */
static int unseen(void)
{
#ifdef _WIN32
    return noconsole || GetConsoleWindow() == NULL;
#else
    struct stat a, b;
    return !fstat(2, &a) && !stat("/dev/null", &b) && S_ISCHR(a.st_mode) && a.st_rdev == b.st_rdev;
#endif
}

/* the run starts: with no console, what it writes into the log name */
static void capture_to(const char *name)
{
    if (*logpath || !unseen()) return;            /* once */
    char d[PATH_MAX];
    if (!prefs_path(d, sizeof d, 1)) return;
    char *s = strrchr(d, '/');
    if (!s) return;
    snprintf(s + 1, sizeof d - (size_t)(s + 1 - d), "%s", name);
    if (!freopen(d, "w", stderr)) return;
    setvbuf(stderr, NULL, _IONBF, 0);
    snprintf(logpath, sizeof logpath, "%s", d);
    g_on_exit_code = launcher_exit_code;
    atexit(report);
}

static void capture(void) { capture_to("ami68x.log"); }

void launcher_capture_game(void)
{
#ifdef _WIN32
    it = host_italian();
    capture_to("whdload.log");                    /* the Workbench may be writing ami68x.log */
#endif
}

static int run(int r) { if (r == 0) capture(); return r; }

/* an icon (.info) whose tool types name a Slave: a WHDLoad game's */
static int is_whd_icon(const char *path)
{
    if (!has_ext(path, ".info")) return 0;
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    static char b[1 << 16];
    size_t n = fread(b, 1, sizeof b, f);
    fclose(f);
    for (size_t i = 0; i + 6 <= n; i++) if (!strncasecmp(b + i, "SLAVE=", 6)) return 1;
    return 0;
}

static const char *base_name(const char *p)
{
    const char *s = strrchr(p, '/');
#ifdef _WIN32
    const char *b = strrchr(p, '\\');
    if (b && (!s || b > s)) s = b;
#endif
    return s ? s + 1 : p;
}

/* 1 = yes; asked in a window of the host's own (Latin-1 text) */
static int ask(const char *m)
{
#ifdef _WIN32
    return MessageBoxA(NULL, m, "ami68x", MB_YESNO | MB_ICONQUESTION | MB_SETFOREGROUND) == IDYES;
#else
    char u[4096];
    latin1_to_utf8(m, u, sizeof u);
#ifdef HAVE_SDL
    const SDL_MessageBoxButtonData b[2] = {
        { SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "No" },
        { SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, it ? "S\xC3\xAC" : "Yes" } };
    const SDL_MessageBoxData d = { SDL_MESSAGEBOX_INFORMATION, NULL, "ami68x", u, 2, b, NULL };
    int id = 0;
    if (SDL_ShowMessageBox(&d, &id) == 0) return id == 1;
#endif
    fprintf(stderr, "ami68x: %s\n", u);
    return 0;
#endif
}

/* a folder in the host's file manager */
static void show_folder(const char *d)
{
#ifdef _WIN32
    char w[MAX_PATH];
    snprintf(w, sizeof w, "%s", d);
    for (char *q = w; *q; q++) if (*q == '/') *q = '\\';
    ShellExecuteA(NULL, "open", w, NULL, NULL, SW_SHOWNORMAL);
#else
    if (fork() == 0) {
        int nul = open("/dev/null", O_WRONLY);
        if (nul >= 0) { dup2(nul, 1); dup2(nul, 2); }
#ifdef __APPLE__
        execlp("open", "open", d, (char *)NULL);
#else
        execlp("xdg-open", "xdg-open", d, (char *)NULL);
#endif
        _exit(127);
    }
#endif
}

static void make_dirs(const char *p)
{
    char t[PATH_MAX];
    snprintf(t, sizeof t, "%s", p);
    for (char *q = t + 1; *q; q++)
        if (*q == '/') { *q = 0; mkdir(t, 0755); *q = '/'; }
    mkdir(t, 0755);
}

/* the names in an LhA archive: 1 = a Slave among them, 0 = none, -1 not an archive */
static int lha_has_slave(const char *arc)
{
    FILE *f = fopen(arc, "rb");
    if (!f) return -1;
    fseek(f, 0, SEEK_END);
    long len = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *b = len > 0 ? malloc((size_t)len) : NULL;
    int r = -1;
    if (b && fread(b, 1, (size_t)len, f) == (size_t)len) {
        lha_entry_t *e = NULL;
        int n = lha_index(b, (size_t)len, &e);
        if (n > 0) r = 0;
        for (int k = 0; k < n; k++) if (e[k].name && has_ext(e[k].name, ".slave")) r = 1;
        lha_free_index(e, n > 0 ? n : 0);
    }
    free(b);
    fclose(f);
    return r;
}

/* the game in a folder: the icon of a Slave (its tool types count) before
 * the Slave itself, the one nearest the top, by name */
static void find_slave(const char *dir, int depth, char *best, size_t n, int *score)
{
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char f[PATH_MAX];
        if (snprintf(f, sizeof f, "%s/%s", dir, e->d_name) >= (int)sizeof f) continue;
        if (is_dir(f)) {
            if (depth < 3) find_slave(f, depth + 1, best, n, score);
            continue;
        }
        int sc = has_ext(f, ".slave") ? depth * 2 + 1 : is_whd_icon(f) ? depth * 2 : -1;
        if (sc < 0) continue;
        if (*score < 0 || sc < *score || (sc == *score && strcasecmp(f, best) < 0)) {
            snprintf(best, n, "%s", f);
            *score = sc;
        }
    }
    closedir(d);
}

/* a WHDLoad game in an LhA archive (as they come from the Internet):
 * unpacked once into ~/.ami68x/WHDLoad/<name>, again only when the archive
 * changes, so the game's saves stay there. 0 = its Slave (or icon) in
 * slave; 1 = no game in it (the archive unpacked beside itself, if wanted);
 * -1 = err says why */
static int lha_game(const char *arc, char *slave, size_t sn, char *err, size_t errn)
{
    struct stat st;
    if (stat(arc, &st)) { snprintf(err, errn, T("Non trovo %s", "%s not found"), arc); return -1; }
    int has = lha_has_slave(arc);
    if (has < 0) { snprintf(err, errn, T("%s: non \xE8 un archivio LhA", "%s: not an LhA archive"), base_name(arc)); return -1; }
    char name[256], dir[PATH_MAX], mark[PATH_MAX + 32], want[PATH_MAX + 64], got[PATH_MAX + 64] = "";
    snprintf(name, sizeof name, "%s", base_name(arc));
    char *dot = strrchr(name, '.');
    if (dot && dot > name) *dot = 0;
    if (!has) {
        char m[1024];
        snprintf(m, sizeof m, T("In %s non c'\xE8 un gioco WHDLoad (nessun file .slave).\n\nLo estraggo in una cartella "
                                "accanto all'archivio?",
                                "%s holds no WHDLoad game (no .slave file).\n\nUnpack it into a folder beside the archive?"),
                 base_name(arc));
        if (!ask(m)) return 1;
        char base[PATH_MAX];
        snprintf(base, sizeof base, "%s", arc);
        char *e = strrchr(base, '.'), *sl = strrchr(base, '/');
        if (e && (!sl || e > sl)) *e = 0;
        snprintf(dir, sizeof dir, "%s", base);
        for (int k = 2; k < 100 && (is_dir(dir) || is_file(dir)); k++) snprintf(dir, sizeof dir, "%.4000s (%d)", base, k);
        make_dirs(dir);
        if (host_extract_lha(arc, dir, 1) == 20) { snprintf(err, errn, T("Non riesco a estrarre %s", "Cannot unpack %s"), base_name(arc)); return -1; }
        show_folder(dir);
        return 1;
    }
    const char *home = getenv("HOME");
    if (!home || !*home) { snprintf(err, errn, "%s", T("Non trovo la cartella dell'utente (HOME)", "No user folder (HOME)")); return -1; }
    snprintf(want, sizeof want, "%s\n%lld %lld\n", arc, (long long)st.st_size, (long long)st.st_mtime);
    for (int k = 1; k < 100; k++) {
        if (k == 1) snprintf(dir, sizeof dir, "%.3000s/.ami68x/WHDLoad/%s", home, name);
        else snprintf(dir, sizeof dir, "%.3000s/.ami68x/WHDLoad/%s (%d)", home, name, k);
        snprintf(mark, sizeof mark, "%s/.ami68x-from", dir);
        got[0] = 0;
        FILE *f = fopen(mark, "rb");
        if (f) { size_t l = fread(got, 1, sizeof got - 1, f); got[l] = 0; fclose(f); }
        else if (!is_dir(dir)) break;             /* a new one */
        if (!strncmp(got, arc, strlen(arc)) && got[strlen(arc)] == '\n') break;   /* this archive's, maybe older */
    }
    if (strcmp(got, want)) {                      /* not unpacked yet, or the archive changed */
        make_dirs(dir);
        remove(mark);
        int r = host_extract_lha(arc, dir, 1);
        if (r == 20) { snprintf(err, errn, T("Non riesco a estrarre %s", "Cannot unpack %s"), base_name(arc)); return -1; }
        FILE *f = fopen(mark, "wb");
        if (f) {
            if (r) fprintf(f, "%s\nsome files missing\n", arc);   /* again next time, in here */
            else fputs(want, f);
            fclose(f);
        }
    }
    int score = -1;
    find_slave(dir, 0, slave, sn, &score);
    if (score < 0) { snprintf(err, errn, T("Non trovo il .slave estratto da %s", "No .slave unpacked from %s"), base_name(arc)); return -1; }
    return 0;
}

/* a game: its Slave, its icon or its archive. 0 = the command line is
 * built; otherwise err says why, or is empty when there is nothing to say */
static int start_game(const lprefs_t *p, const char *f, char *argv0, int *argc, char ***argv, char *err, size_t errn)
{
    char sl[PATH_MAX];
    *err = 0;
    if (has_ext(f, ".lha") || has_ext(f, ".lzh")) {
        if (lha_game(f, sl, sizeof sl, err, errn)) return -1;
        f = sl;
    }
    return build_game(p, f, argv0, argc, argv, err, errn);
}

#ifdef _WIN32
/* ---- the files Windows opens with ami68x: in HKEY_CURRENT_USER, so no
 * administrator is needed, and only for this user ---- */
#define NASSOC 5
/* soft: the double click only if no other program (WinRAR, 7-Zip) has the
 * type; ami68x is in its Open with all the same */
static const struct { const char *ext, *progid, *it, *en; int soft; } assoc[NASSOC] = {
    { ".adf", "ami68x.adf", "Dischetto Amiga (ADF)", "Amiga floppy disk (ADF)", 0 },
    { ".hdf", "ami68x.hdf", "Hard disk Amiga (HDF)", "Amiga hard disk (HDF)", 0 },
    { ".slave", "ami68x.slave", "Gioco WHDLoad (Slave)", "WHDLoad game (Slave)", 0 },
    { ".lha", "ami68x.lha", "Archivio LhA (gioco WHDLoad)", "LhA archive (WHDLoad game)", 1 },
    { ".lzh", "ami68x.lzh", "Archivio LhA (gioco WHDLoad)", "LhA archive (WHDLoad game)", 1 } };

static void exe_path(char *out, DWORD n)
{
    DWORD l = GetModuleFileNameA(NULL, out, n);
    if (!l || l >= n) out[0] = 0;
}

static int reg_set(const char *key, const char *name, const char *val)
{
    HKEY k;
    if (RegCreateKeyExA(HKEY_CURRENT_USER, key, 0, NULL, 0, KEY_SET_VALUE, NULL, &k, NULL) != ERROR_SUCCESS) return -1;
    LONG r = RegSetValueExA(k, name, 0, REG_SZ, (const BYTE *)val, (DWORD)strlen(val) + 1);
    RegCloseKey(k);
    return r == ERROR_SUCCESS ? 0 : -1;
}

static int reg_get(const char *key, const char *name, char *out, DWORD n)
{
    out[0] = 0;
    return RegGetValueA(HKEY_CURRENT_USER, key, name, RRF_RT_REG_SZ, NULL, out, &n) == ERROR_SUCCESS ? 0 : -1;
}

/* the shortcut in Send To, for any file (Amiga programs have no extension) */
static int sendto_path(char *out)
{
    char d[MAX_PATH];
    if (SHGetFolderPathA(NULL, CSIDL_SENDTO, NULL, 0, d) != S_OK) return -1;
    snprintf(out, MAX_PATH, "%s\\ami68x.lnk", d);
    return 0;
}

static int sendto_make(const char *exe, const char *lnk)
{
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    IShellLinkA *sl = NULL;
    IPersistFile *pf = NULL;
    int ok = 0;
    if (SUCCEEDED(CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, &IID_IShellLinkA, (void **)&sl))) {
        sl->lpVtbl->SetPath(sl, exe);
        sl->lpVtbl->SetIconLocation(sl, exe, 0);
        sl->lpVtbl->SetDescription(sl, "ami68x");
        if (SUCCEEDED(sl->lpVtbl->QueryInterface(sl, &IID_IPersistFile, (void **)&pf))) {
            wchar_t w[MAX_PATH];
            if (MultiByteToWideChar(CP_ACP, 0, lnk, -1, w, MAX_PATH)) ok = SUCCEEDED(pf->lpVtbl->Save(pf, w, TRUE));
            pf->lpVtbl->Release(pf);
        }
        sl->lpVtbl->Release(sl);
    }
    return ok ? 0 : -1;
}

/* 1 = .adf, .hdf and .slave open with this ami68x */
static int assoc_is_set(void)
{
    char exe[MAX_PATH], cmd[MAX_PATH + 16], want[MAX_PATH + 16];
    exe_path(exe, sizeof exe);
    snprintf(want, sizeof want, "\"%s\" \"%%1\"", exe);
    return !reg_get("Software\\Classes\\ami68x.adf\\shell\\open\\command", NULL, cmd, sizeof cmd) && !strcasecmp(cmd, want);
}

/* on: the three types with their name and icon, ami68x in Open with,
 * "Open with ami68x" in the menu of every file, ami68x in Send To;
 * off: all of it taken away. 0 = done */
static int assoc_set(int on)
{
    char exe[MAX_PATH], cmd[MAX_PATH + 16], icon[MAX_PATH + 8], key[512], lnk[MAX_PATH], v[256];
    exe_path(exe, sizeof exe);
    if (!*exe) return -1;
    RegDeleteTreeA(HKEY_CURRENT_USER, "Software\\Classes\\Applications\\ami68xw.exe");  /* v0.2.24's, now gone */
    const char *base = strrchr(exe, '\\') ? strrchr(exe, '\\') + 1 : exe;
    snprintf(cmd, sizeof cmd, "\"%s\" \"%%1\"", exe);
    snprintf(icon, sizeof icon, "\"%s\",0", exe);
    int bad = 0;
    for (int k = 0; k < NASSOC; k++) {
        snprintf(key, sizeof key, "Software\\Classes\\%s", assoc[k].progid);
        if (on) {
            bad |= reg_set(key, NULL, it ? assoc[k].it : assoc[k].en);
            snprintf(key, sizeof key, "Software\\Classes\\%s\\DefaultIcon", assoc[k].progid);
            bad |= reg_set(key, NULL, icon);
            snprintf(key, sizeof key, "Software\\Classes\\%s\\shell\\open\\command", assoc[k].progid);
            bad |= reg_set(key, NULL, cmd);
            snprintf(key, sizeof key, "Software\\Classes\\%s", assoc[k].ext);
            DWORD vn = sizeof v;                  /* what Windows opens it with now, for everyone */
            if (!assoc[k].soft || RegGetValueA(HKEY_CLASSES_ROOT, assoc[k].ext, NULL, RRF_RT_REG_SZ, NULL, v, &vn) != ERROR_SUCCESS ||
                !*v || !strcasecmp(v, assoc[k].progid))
                bad |= reg_set(key, NULL, assoc[k].progid);
            snprintf(key, sizeof key, "Software\\Classes\\%s\\OpenWithProgids", assoc[k].ext);
            bad |= reg_set(key, assoc[k].progid, "");
        } else {
            RegDeleteTreeA(HKEY_CURRENT_USER, key);
            snprintf(key, sizeof key, "Software\\Classes\\%s", assoc[k].ext);
            if (!reg_get(key, NULL, v, sizeof v) && !strcasecmp(v, assoc[k].progid)) RegDeleteKeyValueA(HKEY_CURRENT_USER, key, NULL);
            snprintf(key, sizeof key, "Software\\Classes\\%s\\OpenWithProgids", assoc[k].ext);
            RegDeleteKeyValueA(HKEY_CURRENT_USER, key, assoc[k].progid);
        }
    }
    snprintf(key, sizeof key, "Software\\Classes\\Applications\\%s", base);
    if (on) {
        bad |= reg_set(key, "FriendlyAppName", "ami68x");
        snprintf(key, sizeof key, "Software\\Classes\\Applications\\%s\\shell\\open\\command", base);
        bad |= reg_set(key, NULL, cmd);
        snprintf(key, sizeof key, "Software\\Classes\\Applications\\%s\\SupportedTypes", base);
        for (int k = 0; k < NASSOC; k++) bad |= reg_set(key, assoc[k].ext, "");
    } else RegDeleteTreeA(HKEY_CURRENT_USER, key);
    if (on) {
        bad |= reg_set("Software\\Classes\\*\\shell\\ami68x", NULL, T("Apri con ami68x", "Open with ami68x"));
        bad |= reg_set("Software\\Classes\\*\\shell\\ami68x", "Icon", icon);
        bad |= reg_set("Software\\Classes\\*\\shell\\ami68x\\command", NULL, cmd);
    } else RegDeleteTreeA(HKEY_CURRENT_USER, "Software\\Classes\\*\\shell\\ami68x");
    if (!sendto_path(lnk)) {
        if (on) bad |= sendto_make(exe, lnk);
        else DeleteFileA(lnk);
    }
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, NULL, NULL);
    return bad ? -1 : 0;
}

/* types associated with ami68xw.exe (v0.2.24, next to this ami68x.exe):
 * now with ami68x.exe, which has no console window of its own */
static void assoc_update(void)
{
    char exe[MAX_PATH], cmd[MAX_PATH + 16], old[MAX_PATH + 16];
    exe_path(exe, sizeof exe);
    char *b = strrchr(exe, '\\');
    if (!b) return;
    snprintf(old, sizeof old, "\"%.*s\\ami68xw.exe\" \"%%1\"", (int)(b - exe), exe);
    if (!reg_get("Software\\Classes\\ami68x.adf\\shell\\open\\command", NULL, cmd, sizeof cmd) && !strcasecmp(cmd, old))
        assoc_set(1);
}
#endif

#ifdef HAVE_SDL
/* ---- the window ---- */

void *disp_logo_surface(void);                    /* display_sdl.c */

#ifdef _WIN32
#define ASSOC_ROW 1                               /* the row of the file types */
#else
#define ASSOC_ROW 0
#endif
enum { WW = 1000, WH = 654 + 36 * ASSOC_ROW, S = 2, CH = 8 * S };   /* the window; letters 16 pixels */

enum { H_NONE = -1, H_WB, H_WORK, H_KICK, H_CLR_WB, H_CLR_WORK, H_CLR_KICK, H_PICK_WB, H_PICK_WORK, H_PICK_KICK,
       H_ICONS, H_FILTER, H_FIT, H_FS, H_RESUME, H_AUTO, H_START, H_GAME, H_SAVE, H_QUIT, H_ASSOC, H_COUNT };

static SDL_Window *win;
static SDL_Renderer *ren;
static SDL_Texture *font, *logo;
static SDL_Rect hot[H_COUNT];
static int hover = H_NONE, down = H_NONE;
static Uint32 quiet_until;                        /* the click that closed a dialog is not ours */
#ifdef _WIN32
static int assoc_on;                              /* .adf, .hdf, .slave open with this ami68x */
#endif
static char msg[PATH_MAX + 512];
static int msg_err;
static Uint32 msg_until;

static void make_font(void)
{
    SDL_Surface *s = disp_font_surface();         /* the toolbar's letters (display_sdl.c) */
    if (!s) return;
    font = SDL_CreateTextureFromSurface(ren, s);
    SDL_FreeSurface(s);
    if (font) SDL_SetTextureBlendMode(font, SDL_BLENDMODE_BLEND);
}

static void color(uint32_t rgb) { SDL_SetRenderDrawColor(ren, rgb >> 16, (rgb >> 8) & 255, rgb & 255, 255); }

static void fill(int x, int y, int w, int h, uint32_t rgb)
{
    SDL_Rect r = { x, y, w, h };
    color(rgb);
    SDL_RenderFillRect(ren, &r);
}

static void box(int x, int y, int w, int h, uint32_t rgb)
{
    SDL_Rect r = { x, y, w, h };
    color(rgb);
    SDL_RenderDrawRect(ren, &r);
}

/* Latin-1 text at (x, y), letters 8*s pixels */
static void text(const char *t, int x, int y, int s, uint32_t rgb)
{
    if (!font) return;
    SDL_SetTextureColorMod(font, rgb >> 16, (rgb >> 8) & 255, rgb & 255);
    for (const unsigned char *p = (const unsigned char *)t; *p; p++, x += 8 * s) {
        SDL_Rect src = { disp_glyph(*p) * 8, 0, 8, 8 }, dst = { x, y, 8 * s, 8 * s };
        SDL_RenderCopy(ren, font, &src, &dst);
    }
}

static int text_w(const char *t, int s) { return (int)strlen(t) * 8 * s; }

/* a path that fits in n letters: its end, after "..." */
static void fit_path(const char *p, char *out, size_t outn, int n)
{
    int l = (int)strlen(p);
    if (l <= n) snprintf(out, outn, "%s", p);
    else snprintf(out, outn, "...%s", p + l - (n - 3));
}

enum { C_BG = 0x1E2430, C_PANEL = 0x161B24, C_LINE = 0x3A4558, C_TEXT = 0xE8ECF2, C_DIM = 0x8C96A8,
       C_BTN = 0x334056, C_BTN_HI = 0x44567A, C_ACC = 0xF08A24, C_ACC_HI = 0xFFA448, C_ERR = 0xFF6B6B, C_OK = 0x7BD88F };

static void button(int id, int x, int y, int w, int h, const char *label, int primary)
{
    hot[id] = (SDL_Rect){ x, y, w, h };
    int hi = hover == id, pr = hi && down == id;
    uint32_t bg = primary ? (hi ? C_ACC_HI : C_ACC) : (hi ? C_BTN_HI : C_BTN);
    fill(x, y + pr, w, h, bg);
    box(x, y + pr, w, h, primary ? 0xFFC080 : C_LINE);
    text(label, x + (w - text_w(label, S)) / 2, y + pr + (h - CH) / 2, S, primary ? 0x1A1206 : C_TEXT);
}

/* a value that changes with a click: < value > */
static void cycle(int id, int x, int y, int w, const char *value)
{
    hot[id] = (SDL_Rect){ x, y, w, 30 };
    int hi = hover == id;
    fill(x, y, w, 30, hi ? C_BTN_HI : C_BTN);
    box(x, y, w, 30, C_LINE);
    text("<", x + 8, y + 7, S, C_DIM);
    text(">", x + w - 8 - CH, y + 7, S, C_DIM);
    text(value, x + (w - text_w(value, S)) / 2, y + 7, S, C_TEXT);
}

static void path_row(int id, int y, const char *label, const char *val, const char *empty)
{
    text(label, 24, y, S, C_TEXT);
    int fx = 24, fy = y + 22, fw = WW - 48 - 160 - 8, fh = 32;
    hot[id] = (SDL_Rect){ fx, fy, fw, fh };
    fill(fx, fy, fw, fh, C_PANEL);
    box(fx, fy, fw, fh, hover == id ? C_ACC : C_LINE);
    int room = (fw - 16 - (*val ? 36 : 0)) / CH;
    char shown[PATH_MAX];
    fit_path(*val ? val : empty, shown, sizeof shown, room);
    text(shown, fx + 8, fy + 8, S, *val ? C_TEXT : C_DIM);
    int clr = id + H_CLR_WB;
    if (*val) {
        hot[clr] = (SDL_Rect){ fx + fw - 32, fy + 2, 30, fh - 4 };
        if (hover == clr) fill(fx + fw - 32, fy + 2, 30, fh - 4, C_BTN);
        text("x", fx + fw - 32 + 7, fy + 8, S, hover == clr ? C_TEXT : C_DIM);
    } else hot[clr] = (SDL_Rect){ 0, 0, 0, 0 };
    button(id + H_PICK_WB, WW - 24 - 160, fy, 160, fh, T("Scegli...", "Choose..."), 0);
}

static const char *help(int id)
{
    switch (id) {
    case H_WB: case H_PICK_WB:
        return T("Il disco del Workbench: un HDF con AmigaOS installato, o il dischetto Workbench 3.1 (ADF)",
                 "The Workbench's disk: an HDF with AmigaOS installed, or the Workbench 3.1 floppy (ADF)");
    case H_WORK: case H_PICK_WORK:
        return T("La cartella che diventa il disco Work:; i suoi .adf e .hdf sono dischi inseriti",
                 "The folder that becomes the disk Work:; its .adf and .hdf files are disks in drives");
    case H_KICK: case H_PICK_KICK:
        return T("Dove sono le ROM Kickstart che possiedi, per i giochi WHDLoad che le chiedono",
                 "Where the Kickstart ROMs you own are, for the WHDLoad games that ask for one");
    case H_CLR_WB: case H_CLR_WORK: case H_CLR_KICK: return T("Togli la scelta", "Clear it");
    case H_ICONS:
        return T("Le icone del Workbench: quelle del disco, NewIcons (incluso) o GlowIcons (scaricato da Aminet)",
                 "The Workbench's icons: the disk's own, NewIcons (included) or GlowIcons (downloaded from Aminet)");
    case H_FILTER: return T("Come si vedono i giochi WHDLoad (clic destro: indietro)", "How the WHDLoad games look (right click: back)");
    case H_FIT: return T("Pieno: su tutto lo schermo; originale: con il bordo; zoom: con le proporzioni",
                         "Stretch: over the whole screen; frame: with the border; zoom: with the proportions");
    case H_FS: return T("I giochi partono a schermo intero (F12 cambia mentre giochi)", "The games start in full screen (F12 changes it while playing)");
    case H_RESUME: return T("Quando un gioco ha uno stato salvato: chiedere, riprendere dall'ultimo o cominciare dall'inizio",
                            "When a game has a saved state: ask, resume from the last one or start from the beginning");
    case H_AUTO:
#if defined(_WIN32) || defined(__APPLE__)
        return T("Tieni premuto Maiusc mentre avvii ami68x per tornare a questa finestra",
                 "Hold Shift while ami68x starts to come back to this window");
#else
        return T("ami68x --impostazioni riapre questa finestra", "ami68x --settings opens this window again");
#endif
    case H_START: return T("Salva e avvia il Workbench (Invio)", "Save and start the Workbench (Enter)");
    case H_GAME: return T("Salva e avvia un gioco WHDLoad: il suo .slave, la sua icona o il suo archivio .lha",
                          "Save and start a WHDLoad game: its .slave, its icon or its .lha archive");
    case H_SAVE: return T("Salva le impostazioni", "Save the settings");
    case H_QUIT: return T("Chiudi senza avviare niente (Esc)", "Close without starting anything (Esc)");
    case H_ASSOC:
        return T("Doppio clic su .adf .hdf .slave (e .lha, se non c'\xE8 WinRAR) apre ami68x; e \"Apri con ami68x\" per gli altri file",
                 "A double click on .adf .hdf .slave (and .lha, if no WinRAR) opens ami68x; \"Open with ami68x\" for the rest");
    }
    return "";
}

static void say(int err, const char *fmt, const char *arg)
{
    snprintf(msg, sizeof msg, fmt, arg ? arg : "");
    msg_err = err;
    msg_until = SDL_GetTicks() + 6000;
}

static const int filter_order[7] = { 5, 6, 2, 1, 3, 0, 4 };   /* HD, ultra, CRT, sharp, smooth, soft, super: as the toolbar */
static const int fit_order[3] = { 2, 0, 1 };            /* stretch, frame, zoom */

static int step(const int *order, int n, int v, int dir)
{
    int k = 0;
    while (k < n && order[k] != v) k++;
    return order[((k < n ? k : 0) + dir + n) % n];
}

static void draw(const lprefs_t *p)
{
    color(C_BG);
    SDL_RenderClear(ren);
    for (int k = 0; k < H_COUNT; k++) hot[k] = (SDL_Rect){ 0, 0, 0, 0 };
    if (logo) { SDL_Rect r = { 24, 16, 48, 48 }; SDL_RenderCopy(ren, logo, NULL, &r); }
    text(T("Impostazioni di ami68x", "ami68x settings"), 88, 18, 3, C_TEXT);
    text(T("Il Workbench e i giochi Amiga con un doppio clic", "The Workbench and the Amiga games with a double click"), 88, 48, S, C_DIM);
    fill(24, 78, WW - 48, 1, C_LINE);

    path_row(H_WB, 92, T("Disco del Workbench (HDF o ADF)", "Workbench disk (HDF or ADF)"), p->wb,
             T("trascina qui il file .hdf o .adf, o Scegli...", "drop the .hdf or .adf file here, or Choose..."));
    path_row(H_WORK, 158, T("Cartella Work:", "Work: folder"), p->work, *exedir ? exedir : ".");
    path_row(H_KICK, 224, T("Cartella delle ROM Kickstart (giochi WHDLoad)", "Kickstart ROMs folder (WHDLoad games)"), p->kick,
             T("nessuna: le solite (.ami68x/Kickstarts)", "none: the usual ones (.ami68x/Kickstarts)"));

    static const char *const icons_it[3] = { "del disco", "NewIcons", "GlowIcons" };
    static const char *const icons_en[3] = { "the disk's own", "NewIcons", "GlowIcons" };
    static const char *const filter_it[7] = { "morbido", "nitido", "CRT", "liscio", "super", "HD", "ultra" };
    static const char *const filter_en[7] = { "soft", "sharp", "CRT", "smooth", "super", "HD", "ultra" };
    static const char *const fit_it[3] = { "originale", "zoom", "pieno" };
    static const char *const fit_en[3] = { "frame", "zoom", "stretch" };
    static const char *const resume_it[3] = { "chiedi", "riprendi", "dall'inizio" };
    static const char *const resume_en[3] = { "ask", "resume", "from the start" };
    int lx = 24, cx = 460, cw = 300, y = 296;
    text(T("Icone del Workbench", "Workbench icons"), lx, y + 7, S, C_TEXT);
    cycle(H_ICONS, cx, y, cw, (it ? icons_it : icons_en)[p->icons % 3]);
    y += 36;
    text(T("Filtro dei giochi", "Games' filter"), lx, y + 7, S, C_TEXT);
    cycle(H_FILTER, cx, y, cw, (it ? filter_it : filter_en)[p->filter % 7]);
    y += 36;
    text(T("Formato dei giochi", "Games' format"), lx, y + 7, S, C_TEXT);
    cycle(H_FIT, cx, y, cw, (it ? fit_it : fit_en)[p->fit % 3]);
    y += 36;
    text(T("Giochi a schermo intero", "Games in full screen"), lx, y + 7, S, C_TEXT);
    cycle(H_FS, cx, y, cw, p->fs ? T("s\xEC", "yes") : "no");
    y += 36;
    text(T("Stato salvato all'avvio", "Saved state at the start"), lx, y + 7, S, C_TEXT);
    cycle(H_RESUME, cx, y, cw, (it ? resume_it : resume_en)[p->resume % 3]);
    y += 36;
#ifdef _WIN32
    text(".adf .hdf .slave .lha", lx, y + 7, S, C_TEXT);
    {
        const char *l = assoc_on ? T("Togli l'associazione", "Remove the association") : T("Associa ad ami68x", "Open them with ami68x");
        int bw = text_w(l, S) + 24 > cw ? text_w(l, S) + 24 : cw;
        button(H_ASSOC, cx, y, bw, 30, l, 0);
    }
    y += 36;
#endif
    y += 8;

    hot[H_AUTO] = (SDL_Rect){ lx, y, WW - 48, 44 };
    fill(lx, y + 2, 22, 22, C_PANEL);
    box(lx, y + 2, 22, 22, hover == H_AUTO ? C_ACC : C_LINE);
    if (p->autostart) fill(lx + 5, y + 7, 12, 12, C_ACC);
    text(T("Al prossimo avvio apri subito il Workbench", "Start the Workbench at once next time"), lx + 36, y + 5, S, C_TEXT);
#if defined(_WIN32) || defined(__APPLE__)
    text(T("(per tornare qui: tieni premuto Maiusc all'avvio)", "(to come back here: hold Shift while it starts)"), lx + 36, y + 27, S, C_DIM);
#else
    text(T("(ami68x --impostazioni per tornare qui)", "(ami68x --settings to come back here)"), lx + 36, y + 27, S, C_DIM);
#endif
    y += 66;

    fill(24, y - 10, WW - 48, 1, C_LINE);
    const char *ls = T("Avvia il Workbench", "Start the Workbench"), *lg = T("Avvia un gioco...", "Start a game..."),
               *lv = T("Salva", "Save"), *lq = T("Esci", "Quit");
    int bw1 = text_w(ls, S) + 40, bw2 = text_w(lg, S) + 32, bw3 = text_w(lv, S) + 40, bw4 = text_w(lq, S) + 40;
    button(H_START, 24, y + 4, bw1, 40, ls, 1);
    button(H_GAME, 24 + bw1 + 12, y + 4, bw2, 40, lg, 0);
    button(H_QUIT, WW - 24 - bw4, y + 4, bw4, 40, lq, 0);
    button(H_SAVE, WW - 24 - bw4 - 12 - bw3, y + 4, bw3, 40, lv, 0);
    y += 60;

    char line[PATH_MAX + 512];
    const char *m = SDL_TICKS_PASSED(SDL_GetTicks(), msg_until) ? NULL : msg;
    uint32_t mc = msg_err ? C_ERR : C_OK;
    if (!m && hover != H_NONE) { m = help(hover); mc = C_DIM; }
    if (m && *m) {
        /* two lines at most, cut at a space */
        int room = (WW - 48) / CH;
        snprintf(line, sizeof line, "%s", m);
        int l = (int)strlen(line);
        if (l > room) {
            int cut = room;
            while (cut > 0 && line[cut] != ' ') cut--;
            if (!cut) cut = room;
            line[cut] = 0;
            text(line, 24, y, S, mc);
            char rest[PATH_MAX + 512];
            fit_path(line + cut + 1, rest, sizeof rest, room);
            text(rest, 24, y + 22, S, mc);
        } else text(line, 24, y, S, mc);
    }
    const char *shot = getenv("AMI68X_SETTINGSSHOT");   /* tests: the window saved as it is, and closed */
    if (shot && *shot) {
        SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, WW, WH, 32, SDL_PIXELFORMAT_XRGB8888);
        int r = !s || SDL_RenderReadPixels(ren, NULL, SDL_PIXELFORMAT_XRGB8888, s->pixels, s->pitch) || SDL_SaveBMP(s, shot);
        exit(r ? 20 : 0);
    }
    SDL_RenderPresent(ren);
}

/* ---- choosing a file or a folder, with the host's own dialog ---- */

#ifndef _WIN32
/* the first line a command prints: 1 = there is one */
static int run_line(const char *cmd, char *out, size_t n)
{
    FILE *f = popen(cmd, "r");
    if (!f) return 0;
    out[0] = 0;
    if (!fgets(out, (int)n, f)) out[0] = 0;
    pclose(f);
    out[strcspn(out, "\r\n")] = 0;
    return *out != 0;
}
#endif

static int pick_host(int kind, const char *title, char *out, size_t n);

/* kind: 0 a disk image, 1 a WHDLoad game, 2 a folder; 1 = chosen */
static int pick(int kind, const char *title, char *out, size_t n)
{
    int r = pick_host(kind, title, out, n);
    SDL_PumpEvents();
    SDL_FlushEvents(SDL_MOUSEMOTION, SDL_MOUSEWHEEL);
    down = H_NONE;
    quiet_until = SDL_GetTicks() + 400;
    return r;
}

static int pick_host(int kind, const char *title, char *out, size_t n)
{
#ifdef _WIN32
    HWND owner = NULL;
    SDL_SysWMinfo info;
    SDL_VERSION(&info.version);
    if (SDL_GetWindowWMInfo(win, &info)) owner = info.info.win.window;
    char got[MAX_PATH] = "";
    if (kind < 2) {
        OPENFILENAMEA o;
        memset(&o, 0, sizeof o);
        o.lStructSize = sizeof o;
        o.hwndOwner = owner;
        o.lpstrFilter = kind == 0 ? "Amiga HDF / ADF (*.hdf, *.adf)\0*.hdf;*.adf\0*.*\0*.*\0"
                                  : "WHDLoad (*.slave, *.info, *.lha)\0*.slave;*.info;*.lha;*.lzh\0*.*\0*.*\0";
        o.lpstrFile = got;
        o.nMaxFile = sizeof got;
        o.lpstrTitle = title;
        o.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER | OFN_HIDEREADONLY;
        if (!GetOpenFileNameA(&o)) return 0;
    } else {
        CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
        BROWSEINFOA b;
        memset(&b, 0, sizeof b);
        b.hwndOwner = owner;
        b.lpszTitle = title;
        b.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
        LPITEMIDLIST l = SHBrowseForFolderA(&b);
        if (!l) return 0;
        int ok = SHGetPathFromIDListA(l, got);
        CoTaskMemFree(l);
        if (!ok) return 0;
    }
    slashes(got);
    snprintf(out, n, "%s", got);
    return 1;
#else
    char t[256], cmd[1024], got[PATH_MAX];
    latin1_to_utf8(title, t, sizeof t);
    for (char *q = t; *q; q++) if (*q == '"' || *q == '\'' || *q == '\\') *q = ' ';
#ifdef __APPLE__
    snprintf(cmd, sizeof cmd, "osascript -e 'POSIX path of (choose %s with prompt \"%s\")' 2>/dev/null",
             kind == 2 ? "folder" : "file", t);
#else
    snprintf(cmd, sizeof cmd,
             "if command -v zenity >/dev/null 2>&1; then zenity --file-selection %s --title='%s' 2>/dev/null;"
             " elif command -v kdialog >/dev/null 2>&1; then kdialog %s 2>/dev/null; else echo '?'; fi",
             kind == 2 ? "--directory" : "", t, kind == 2 ? "--getexistingdirectory ." : "--getopenfilename .");
#endif
    if (!run_line(cmd, got, sizeof got)) return 0;
    if (!strcmp(got, "?")) {
        say(1, "%s", T("Nessuna finestra di scelta (zenity o kdialog): trascina il file sulla finestra",
                       "No file dialog (zenity or kdialog): drop the file onto the window"));
        return 0;
    }
    size_t l = strlen(got);
    if (l > 1 && got[l - 1] == '/') got[l - 1] = 0;
    snprintf(out, n, "%s", got);
    return 1;
#endif
}

/* a dropped file's name (UTF-8) as the host's file functions want it */
static void host_name(const char *utf8, char *out, size_t n)
{
#ifdef _WIN32
    wchar_t w[MAX_PATH * 2];
    if (!MultiByteToWideChar(CP_UTF8, 0, utf8, -1, w, MAX_PATH * 2) ||
        !WideCharToMultiByte(CP_ACP, 0, w, -1, out, (int)n, NULL, NULL))
        snprintf(out, n, "%s", utf8);
    slashes(out);
#else
    snprintf(out, n, "%s", utf8);
#endif
}

static void dir_of(const char *p, char *out, size_t n)
{
    snprintf(out, n, "%s", p);
    char *sl = strrchr(out, '/');
    if (sl && sl != out) *sl = 0;
}

static int inside(const SDL_Rect *r, int x, int y) { return x >= r->x && x < r->x + r->w && y >= r->y && y < r->y + r->h; }

static int hit(int x, int y)
{
    for (int k = H_CLR_WB; k <= H_CLR_KICK; k++) if (inside(&hot[k], x, y)) return k;   /* over its field */
    for (int k = 0; k < H_COUNT; k++) if (inside(&hot[k], x, y)) return k;
    return H_NONE;
}

/* 0 = start (argv built), 1 = closed */
static int window_loop(lprefs_t *p, char *argv0, int *argc, char ***argv)
{
    char err[PATH_MAX + 128];
    for (;;) {
        draw(p);
        SDL_Event e;
        if (!SDL_WaitEventTimeout(&e, 250)) continue;
        int act = H_NONE, back = 0;
        char dropped[PATH_MAX] = "";
        switch (e.type) {
        case SDL_QUIT: return 1;
        case SDL_WINDOWEVENT:
            if (e.window.event == SDL_WINDOWEVENT_LEAVE) hover = H_NONE;
            if (e.window.event == SDL_WINDOWEVENT_CLOSE) return 1;
            break;
        case SDL_MOUSEMOTION: hover = hit(e.motion.x, e.motion.y); break;
        case SDL_MOUSEBUTTONDOWN: down = SDL_TICKS_PASSED(SDL_GetTicks(), quiet_until) ? hit(e.button.x, e.button.y) : H_NONE; break;
        case SDL_MOUSEBUTTONUP: {
            int h = hit(e.button.x, e.button.y);
            if (h != H_NONE && h == down) { act = h; back = e.button.button == SDL_BUTTON_RIGHT; }
            down = H_NONE;
            break;
        }
        case SDL_KEYDOWN:
            if (e.key.keysym.sym == SDLK_ESCAPE) return 1;
            if (e.key.keysym.sym == SDLK_RETURN || e.key.keysym.sym == SDLK_KP_ENTER) act = H_START;
            break;
        case SDL_DROPFILE:
            host_name(e.drop.file, dropped, sizeof dropped);
            SDL_free(e.drop.file);
            break;
        }
        if (*dropped) {
            /* onto a field: that one; elsewhere: by what it is */
            int mx, my, wx, wy;
            SDL_GetGlobalMouseState(&mx, &my);
            SDL_GetWindowPosition(win, &wx, &wy);
            int h = hit(mx - wx, my - wy);
            if (h >= H_CLR_WB && h <= H_PICK_KICK) h = (h - H_WB) % 3;
            int dir = is_dir(dropped);
            if (h != H_WB && h != H_WORK && h != H_KICK) {
                if (dir) h = H_WORK;
                else if (has_ext(dropped, ".hdf") || has_ext(dropped, ".adf")) h = H_WB;
                else if (has_ext(dropped, ".slave") || has_ext(dropped, ".info") || has_ext(dropped, ".lha") || has_ext(dropped, ".lzh")) {
                    if (prefs_save(p)) say(1, T("Non riesco a salvare le impostazioni", "Cannot save the settings"), NULL);
                    if (!start_game(p, dropped, argv0, argc, argv, err, sizeof err)) return 0;
                    if (*err) say(1, "%s", err);
                    continue;
                } else h = H_KICK;                /* a ROM: its folder */
            }
            if (h == H_WB) {
                if (dir || !(has_ext(dropped, ".hdf") || has_ext(dropped, ".adf"))) { say(1, "%s", T("Il Workbench vuole un file .hdf o .adf", "The Workbench needs an .hdf or .adf file")); continue; }
                if (wb_disk_bad(dropped, err, sizeof err)) { say(1, "%s", err); alert(err); continue; }
                snprintf(p->wb, sizeof p->wb, "%s", dropped);
            } else {
                char d[PATH_MAX];
                if (dir) snprintf(d, sizeof d, "%s", dropped);
                else dir_of(dropped, d, sizeof d);
                snprintf(h == H_WORK ? p->work : p->kick, PATH_MAX, "%s", d);
            }
            continue;
        }
        char got[PATH_MAX];
        switch (act) {
        case H_WB: case H_PICK_WB:
            if (pick(0, T("Il disco del Workbench (HDF o ADF)", "The Workbench's disk (HDF or ADF)"), got, sizeof got)) {
                if (wb_disk_bad(got, err, sizeof err)) { say(1, "%s", err); alert(err); break; }
                snprintf(p->wb, sizeof p->wb, "%s", got);
            }
            break;
        case H_WORK: case H_PICK_WORK:
            if (pick(2, T("La cartella che diventa Work:", "The folder that becomes Work:"), got, sizeof got))
                snprintf(p->work, sizeof p->work, "%s", got);
            break;
        case H_KICK: case H_PICK_KICK:
            if (pick(2, T("La cartella delle ROM Kickstart", "The Kickstart ROMs folder"), got, sizeof got))
                snprintf(p->kick, sizeof p->kick, "%s", got);
            break;
        case H_CLR_WB: p->wb[0] = 0; break;
        case H_CLR_WORK: p->work[0] = 0; break;
        case H_CLR_KICK: p->kick[0] = 0; break;
        case H_ICONS:
            p->icons = (p->icons + (back ? 2 : 1)) % 3;
            if (p->icons == 2) {
                say(0, T("Scarico StandardGlowIcons.lha da Aminet...", "Downloading StandardGlowIcons.lha from Aminet..."), NULL);
                int r = glow_fetch();
                if (r == 0) say(0, T("GlowIcons pronte", "GlowIcons ready"), NULL);
                else if (r == -2) say(1, T("Download non riuscito: scarica StandardGlowIcons.lha da aminet.net/pix/gicon e mettilo accanto ad ami68x",
                                         "Download failed: get StandardGlowIcons.lha from aminet.net/pix/gicon and put it beside ami68x"), NULL);
            }
            break;
        case H_FILTER: p->filter = step(filter_order, 7, p->filter, back ? -1 : 1); break;
        case H_FIT: p->fit = step(fit_order, 3, p->fit, back ? -1 : 1); break;
        case H_FS: p->fs = !p->fs; break;
        case H_RESUME: p->resume = (p->resume + (back ? 2 : 1)) % 3; break;
        case H_AUTO: p->autostart = !p->autostart; break;
        case H_SAVE:
            if (prefs_save(p)) say(1, T("Non riesco a salvare le impostazioni", "Cannot save the settings"), NULL);
            else say(0, T("Impostazioni salvate", "Settings saved"), NULL);
            break;
        case H_QUIT: return 1;
#ifdef _WIN32
        case H_ASSOC:
            if (assoc_set(!assoc_on)) say(1, "%s", T("Non riesco a scrivere nel registro di Windows", "Cannot write to the Windows registry"));
            else if (!assoc_on) say(0, "%s", T("Fatto: il doppio clic su .adf .hdf .slave .lha apre ami68x (se no: tasto destro, Apri con)",
                                               "Done: a double click on .adf .hdf .slave .lha opens ami68x (if not: right click, Open with)"));
            else say(0, "%s", T("Associazione tolta", "Association removed"));
            assoc_on = assoc_is_set();
            break;
#endif
        case H_START:
            if (build_wb(p, argv0, argc, argv, err, sizeof err)) { say(1, "%s", err); alert(err); break; }
            if (prefs_save(p)) fprintf(stderr, "ami68x: cannot save the settings\n");
            return 0;
        case H_GAME:
            if (!pick(1, T("Un gioco WHDLoad: il suo .slave, la sua icona o il suo archivio .lha",
                           "A WHDLoad game: its .slave, its icon or its .lha archive"), got, sizeof got)) break;
            if (prefs_save(p)) fprintf(stderr, "ami68x: cannot save the settings\n");
            if (!start_game(p, got, argv0, argc, argv, err, sizeof err)) return 0;
            if (*err) say(1, "%s", err);
            break;
        }
    }
}

/* -1 = no display */
/* the window in front and not minimized: started with Shift held, Windows
 * may give it to the taskbar, or leave the console's window in front */
static void to_front(SDL_Window *w)
{
    SDL_RestoreWindow(w);
    SDL_RaiseWindow(w);
#ifdef _WIN32
    SDL_SysWMinfo wi;
    SDL_VERSION(&wi.version);
    if (!SDL_GetWindowWMInfo(w, &wi)) return;
    HWND h = wi.info.win.window, fg = GetForegroundWindow();
    DWORD ft = fg ? GetWindowThreadProcessId(fg, NULL) : 0, me = GetCurrentThreadId();
    if (ft && ft != me) AttachThreadInput(ft, me, TRUE);   /* allowed to take the foreground */
    ShowWindow(h, SW_RESTORE);
    BringWindowToTop(h);
    SetForegroundWindow(h);
    if (ft && ft != me) AttachThreadInput(ft, me, FALSE);
#endif
}

static int window(lprefs_t *p, const char *first_msg, char *argv0, int *argc, char ***argv)
{
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
    if (SDL_Init(SDL_INIT_VIDEO) != 0) return -1;
    win = SDL_CreateWindow(T("ami68x - Impostazioni", "ami68x - Settings"), SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, WW, WH, SDL_WINDOW_SHOWN);
    if (!win) { SDL_Quit(); return -1; }
    SDL_Surface *icon = disp_logo_surface();
    if (icon) SDL_SetWindowIcon(win, icon);
    ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!ren) ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE);
    if (!ren) { SDL_DestroyWindow(win); SDL_Quit(); return -1; }
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    make_font();
    if (icon) logo = SDL_CreateTextureFromSurface(ren, icon);
    SDL_EventState(SDL_DROPFILE, SDL_ENABLE);
    to_front(win);
    if (first_msg && *first_msg) say(1, "%s", first_msg);
#ifdef _WIN32
    assoc_on = assoc_is_set();
#endif
    int r = window_loop(p, argv0, argc, argv);
    if (logo) SDL_DestroyTexture(logo);
    if (font) SDL_DestroyTexture(font);
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    logo = font = NULL;
    ren = NULL;
    win = NULL;
    SDL_Quit();                                   /* the Workbench's windows start SDL afresh */
    return r;
}
#endif

int launcher(int *argc, char ***argv, int force)
{
    char *argv0 = *argc > 0 ? (*argv)[0] : "ami68x";
    it = host_italian();
    exe_dir();
#ifdef _WIN32
    /* a console of its own only (none to give back to a shell): not needed here */
    DWORD pids[2];
    if (GetConsoleProcessList(pids, 2) == 1) { FreeConsole(); noconsole = 1; }
    assoc_update();
#endif
    lprefs_t p;
    int had = prefs_load(&p);
    char err[PATH_MAX + 128] = "";
    if (!force && had && p.autostart && *p.wb && !shift_held()) {
        if (!build_wb(&p, argv0, argc, argv, err, sizeof err)) return run(0);
    }
#ifdef HAVE_SDL
    return run(window(&p, err, argv0, argc, argv));
#else
    (void)build_game; (void)prefs_save; (void)is_dir;   /* used by the window */
    if (*err) fprintf(stderr, "ami68x: %s\n", err);
    return -1;
#endif
}

int launcher_open(int *argc, char ***argv)
{
    int n = *argc;
    char **a = *argv;
    if (n < 2 || a[1][0] == '-') return -1;
    if (!has_ext(a[1], ".adf") && !has_ext(a[1], ".hdf") && !has_ext(a[1], ".slave") && !is_whd_icon(a[1]) &&
        !has_ext(a[1], ".lha") && !has_ext(a[1], ".lzh")) return -1;
    for (int k = 1; k < n; k++) if (!is_file(a[k])) return -1;   /* not only files: as before */
    char *argv0 = a[0];
    it = host_italian();
    exe_dir();
#ifdef _WIN32
    DWORD pids[2];                                /* started by Explorer: its console is not needed */
    if (GetConsoleProcessList(pids, 2) == 1) { FreeConsole(); noconsole = 1; }
    assoc_update();
#endif
    lprefs_t p;
    prefs_load(&p);
    char err[PATH_MAX + 256] = "", boot[PATH_MAX] = "", bad[1024] = "", full[PATH_MAX];
    ndisks = 0;
    for (int k = 1; k < n; k++) {
        if (!realpath(a[k], full)) snprintf(full, sizeof full, "%s", a[k]);
        if (has_ext(full, ".slave") || is_whd_icon(full) || has_ext(full, ".lha") || has_ext(full, ".lzh")) {
            if (!start_game(&p, full, argv0, argc, argv, err, sizeof err)) return run(0);   /* a game: that one */
            if (*err) alert(err);
            return 1;
        }
        if (!has_ext(full, ".adf") && !has_ext(full, ".hdf")) continue;
        int t = dos_image_probe(full, NULL, 0);
        if (t < 0) {
            size_t l = strlen(bad);
            snprintf(bad + l, sizeof bad - l, "%s%s", l ? ", " : "", base_name(full));
        } else if (t == 1 && !*boot) snprintf(boot, sizeof boot, "%s", full);   /* it boots: the Workbench */
        else if (ndisks < MAXDISKS) snprintf(disk[ndisks++], PATH_MAX, "%s", full);
    }
    if (*bad) {
        char m[2048];
        snprintf(m, sizeof m, T("%s: non \xE8 un disco AmigaDOS. \xC8 probabilmente un gioco o una demo che parte da sola dal "
                                "dischetto: ami68x non emula un Amiga intero, e i giochi girano installati con WHDLoad "
                                "(il loro .slave).",
                                "%s: not an AmigaDOS disk. It is probably a game or a demo that boots by itself from the "
                                "floppy: ami68x does not emulate a whole Amiga, and the games run installed with WHDLoad "
                                "(their .slave)."), bad);
        alert(m);
        if (!*boot && !ndisks) return 1;
    }
    /* a disk that boots is the Workbench; the others go into the one of the settings */
    if (!build_wb_from(&p, *boot ? boot : p.wb, argv0, argc, argv, err, sizeof err)) return run(0);
    if (*boot) { alert(err); return 1; }
#ifdef HAVE_SDL
    /* no Workbench chosen yet: the settings window, the disks waiting for it */
    if (!*p.wb) snprintf(err, sizeof err, T("Per aprire %s scegli prima il disco del Workbench", "To open %s, choose the Workbench's disk first"),
                         base_name(disk[0]));
    int r = window(&p, err, argv0, argc, argv);
    return r < 0 ? 1 : run(r);
#else
    alert(err);
    return 1;
#endif
}

#ifdef _WIN32
static void hold(void)
{
    fflush(stdout);
    fprintf(stderr, "%s", T("\n[ami68x] Premi un tasto per chiudere questa finestra\n", "\n[ami68x] Press a key to close this window\n"));
    _getch();
}
#endif

void launcher_hold_console(void)
{
#ifdef _WIN32
    /* opened from Explorer (Open with, Send To), with no console: one to show
     * what the program writes, kept open at the end */
    if (win_console_new()) { it = host_italian(); atexit(hold); }
#endif
}
