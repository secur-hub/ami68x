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
 * picture in whdload.prefs, the file their toolbar buttons write. */
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include "launcher.h"
#include "util.h"
#include "whd.h"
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
    int autostart;                                /* the next start opens the Workbench at once */
} lprefs_t;

static char exedir[PATH_MAX];                     /* where ami68x is: libs/, NewIcons46.lha */
static int it;                                    /* Italian */
#define T(i, e) (it ? (i) : (e))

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
    whd_video_prefs_read(&p->filter, &p->fit, &p->fs);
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
    return whd_video_prefs_write(p->filter, p->fit, p->fs);
}

/* the command line to run, kept here: main() goes on with it */
static char *nargv[24];
static char nbuf[6][PATH_MAX + 32];

/* the Work: folder as the current directory, the Kickstarts for the games;
 * 0 = done, else a message in err */
static int place(const lprefs_t *p, char *err, size_t errn)
{
    const char *work = *p->work ? p->work : exedir;
    if (chdir(work) != 0) {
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

/* the Workbench: ami68x -M DH0=disk.hdf DH0:, or for the floppy
 * ami68x -L workbench.library -A LIBS=<ami68x>/libs -M DF0=disk.adf DF0:C/LoadWB */
static int build_wb(const lprefs_t *p, char *argv0, int *argc, char ***argv, char *err, size_t errn)
{
    if (!*p->wb) { snprintf(err, errn, "%s", T("Scegli prima il disco del Workbench (HDF o ADF)", "Choose the Workbench's disk first (HDF or ADF)")); return -1; }
    if (!is_file(p->wb)) { snprintf(err, errn, T("Non trovo %s", "%s not found"), p->wb); return -1; }
    int adf = has_ext(p->wb, ".adf");
    char lib[PATH_MAX + 32];
    snprintf(lib, sizeof lib, "%s/libs/workbench.library", exedir);
    if (adf && !is_file(lib)) {
        snprintf(err, errn, "%s", T("Per il dischetto ADF serve libs/workbench.library accanto ad ami68x",
                                    "The ADF floppy needs libs/workbench.library next to ami68x"));
        return -1;
    }
    if (place(p, err, errn)) return -1;
    int n = 0;
    nargv[n++] = argv0;
    if (adf) {
        snprintf(nbuf[0], sizeof nbuf[0], "LIBS=%s/libs", exedir);
        nargv[n++] = "-L"; nargv[n++] = "workbench.library";
        nargv[n++] = "-A"; nargv[n++] = nbuf[0];
    }
    snprintf(nbuf[1], sizeof nbuf[1], "%s=%s", adf ? "DF0" : "DH0", p->wb);
    nargv[n++] = "-M"; nargv[n++] = nbuf[1];
    snprintf(nbuf[2], sizeof nbuf[2], "%s/NewIcons46.lha", exedir);
    if (p->icons == 2) { nargv[n++] = "-I"; nargv[n++] = "StandardGlowIcons.lha"; }   /* DH0:Icone */
    if (p->icons && is_file(nbuf[2])) { nargv[n++] = "-I"; nargv[n++] = nbuf[2]; }
    nargv[n++] = adf ? "DF0:C/LoadWB" : "DH0:";
    nargv[n] = NULL;
    *argc = n;
    *argv = nargv;
    return 0;
}

/* a WHDLoad game: ami68x --whdload <file.slave or its icon> */
static int build_game(const lprefs_t *p, const char *slave, char *argv0, int *argc, char ***argv, char *err, size_t errn)
{
    if (!is_file(slave)) { snprintf(err, errn, T("Non trovo %s", "%s not found"), slave); return -1; }
    snprintf(nbuf[3], sizeof nbuf[3], "%s", slave);
    if (place(p, err, errn)) return -1;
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

#ifdef HAVE_SDL
/* ---- the window ---- */

void *disp_logo_surface(void);                    /* display_sdl.c */
extern const uint8_t font8x8[95][8];

enum { WW = 1000, WH = 664, S = 2, CH = 8 * S };   /* the window; letters 16 pixels */

enum { H_NONE = -1, H_WB, H_WORK, H_KICK, H_CLR_WB, H_CLR_WORK, H_CLR_KICK, H_PICK_WB, H_PICK_WORK, H_PICK_KICK,
       H_ICONS, H_FILTER, H_FIT, H_FS, H_AUTO, H_START, H_GAME, H_SAVE, H_QUIT, H_COUNT };

static SDL_Window *win;
static SDL_Renderer *ren;
static SDL_Texture *font, *logo;
static SDL_Rect hot[H_COUNT];
static int hover = H_NONE, down = H_NONE;
static Uint32 quiet_until;                        /* the click that closed a dialog is not ours */
static char msg[PATH_MAX + 512];
static int msg_err;
static Uint32 msg_until;

/* the Latin-1 letters Italian needs, over the font's vowels: à è é ì ò ù */
static const unsigned char accented[6] = { 0xE0, 0xE8, 0xE9, 0xEC, 0xF2, 0xF9 };

static int glyph(unsigned char c)
{
    if (c >= 32 && c < 127) return c - 32;
    for (int k = 0; k < 6; k++) if (c == accented[k]) return 95 + k;
    return '?' - 32;
}

static void make_font(void)
{
    uint8_t g[101][8];
    memcpy(g, font8x8, sizeof font8x8);
    static const char base[6] = { 'a', 'e', 'e', 'i', 'o', 'u' };
    for (int k = 0; k < 6; k++) {
        memcpy(g[95 + k], font8x8[base[k] - 32], 8);
        int acute = k == 2;
        g[95 + k][0] = acute ? 0x04 : 0x10;
        g[95 + k][1] = 0x08;
    }
    SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, 101 * 8, 8, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!s) return;
    for (int c = 0; c < 101; c++)
        for (int row = 0; row < 8; row++)
            for (int col = 0; col < 8; col++)
                ((uint32_t *)((uint8_t *)s->pixels + row * s->pitch))[c * 8 + col] =
                    (g[c][row] >> (7 - col)) & 1 ? 0xFFFFFFFFu : 0x00FFFFFFu;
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
        SDL_Rect src = { glyph(*p) * 8, 0, 8, 8 }, dst = { x, y, 8 * s, 8 * s };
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
        return T("Le icone del Workbench: quelle del disco, NewIcons (incluso) o GlowIcons (in DH0:Icone)",
                 "The Workbench's icons: the disk's own, NewIcons (included) or GlowIcons (in DH0:Icone)");
    case H_FILTER: return T("Come si vedono i giochi WHDLoad (clic destro: indietro)", "How the WHDLoad games look (right click: back)");
    case H_FIT: return T("Pieno: su tutto lo schermo; originale: con il bordo; zoom: con le proporzioni",
                         "Stretch: over the whole screen; frame: with the border; zoom: with the proportions");
    case H_FS: return T("I giochi partono a schermo intero (F12 cambia mentre giochi)", "The games start in full screen (F12 changes it while playing)");
    case H_AUTO:
#if defined(_WIN32) || defined(__APPLE__)
        return T("Tieni premuto Maiusc mentre avvii ami68x per tornare a questa finestra",
                 "Hold Shift while ami68x starts to come back to this window");
#else
        return T("ami68x --impostazioni riapre questa finestra", "ami68x --settings opens this window again");
#endif
    case H_START: return T("Salva e avvia il Workbench (Invio)", "Save and start the Workbench (Enter)");
    case H_GAME: return T("Salva e avvia un gioco WHDLoad: il suo .slave o la sua icona", "Save and start a WHDLoad game: its .slave or its icon");
    case H_SAVE: return T("Salva le impostazioni", "Save the settings");
    case H_QUIT: return T("Chiudi senza avviare niente (Esc)", "Close without starting anything (Esc)");
    }
    return "";
}

static void say(int err, const char *fmt, const char *arg)
{
    snprintf(msg, sizeof msg, fmt, arg ? arg : "");
    msg_err = err;
    msg_until = SDL_GetTicks() + 6000;
}

static const int filter_order[5] = { 4, 2, 1, 3, 0 };   /* super, CRT, sharp, smooth, soft: as the toolbar */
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
    static const char *const filter_it[5] = { "morbido", "nitido", "CRT", "liscio", "super" };
    static const char *const filter_en[5] = { "soft", "sharp", "CRT", "smooth", "super" };
    static const char *const fit_it[3] = { "originale", "zoom", "pieno" };
    static const char *const fit_en[3] = { "frame", "zoom", "stretch" };
    int lx = 24, cx = 460, cw = 300, y = 300;
    text(T("Icone del Workbench", "Workbench icons"), lx, y + 7, S, C_TEXT);
    cycle(H_ICONS, cx, y, cw, (it ? icons_it : icons_en)[p->icons % 3]);
    y += 42;
    text(T("Filtro dei giochi", "Games' filter"), lx, y + 7, S, C_TEXT);
    cycle(H_FILTER, cx, y, cw, (it ? filter_it : filter_en)[p->filter % 5]);
    y += 42;
    text(T("Formato dei giochi", "Games' format"), lx, y + 7, S, C_TEXT);
    cycle(H_FIT, cx, y, cw, (it ? fit_it : fit_en)[p->fit % 3]);
    y += 42;
    text(T("Giochi a schermo intero", "Games in full screen"), lx, y + 7, S, C_TEXT);
    cycle(H_FS, cx, y, cw, p->fs ? T("s\xEC", "yes") : "no");
    y += 54;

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
    SDL_RenderPresent(ren);
}

/* ---- choosing a file or a folder, with the host's own dialog ---- */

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
                                  : "WHDLoad (*.slave, *.info)\0*.slave;*.info\0*.*\0*.*\0";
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
                else if (has_ext(dropped, ".slave") || has_ext(dropped, ".info")) {
                    if (prefs_save(p)) say(1, T("Non riesco a salvare le impostazioni", "Cannot save the settings"), NULL);
                    if (!build_game(p, dropped, argv0, argc, argv, err, sizeof err)) return 0;
                    say(1, "%s", err);
                    continue;
                } else h = H_KICK;                /* a ROM: its folder */
            }
            if (h == H_WB) {
                if (dir || !(has_ext(dropped, ".hdf") || has_ext(dropped, ".adf"))) { say(1, "%s", T("Il Workbench vuole un file .hdf o .adf", "The Workbench needs an .hdf or .adf file")); continue; }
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
            if (pick(0, T("Il disco del Workbench (HDF o ADF)", "The Workbench's disk (HDF or ADF)"), got, sizeof got))
                snprintf(p->wb, sizeof p->wb, "%s", got);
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
        case H_ICONS: p->icons = (p->icons + (back ? 2 : 1)) % 3; break;
        case H_FILTER: p->filter = step(filter_order, 5, p->filter, back ? -1 : 1); break;
        case H_FIT: p->fit = step(fit_order, 3, p->fit, back ? -1 : 1); break;
        case H_FS: p->fs = !p->fs; break;
        case H_AUTO: p->autostart = !p->autostart; break;
        case H_SAVE:
            if (prefs_save(p)) say(1, T("Non riesco a salvare le impostazioni", "Cannot save the settings"), NULL);
            else say(0, T("Impostazioni salvate", "Settings saved"), NULL);
            break;
        case H_QUIT: return 1;
        case H_START:
            if (build_wb(p, argv0, argc, argv, err, sizeof err)) { say(1, "%s", err); break; }
            if (prefs_save(p)) fprintf(stderr, "ami68x: cannot save the settings\n");
            return 0;
        case H_GAME:
            if (!pick(1, T("Un gioco WHDLoad: il suo .slave o la sua icona", "A WHDLoad game: its .slave or its icon"), got, sizeof got)) break;
            if (prefs_save(p)) fprintf(stderr, "ami68x: cannot save the settings\n");
            if (!build_game(p, got, argv0, argc, argv, err, sizeof err)) return 0;
            say(1, "%s", err);
            break;
        }
    }
}

/* -1 = no display */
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
    if (first_msg && *first_msg) say(1, "%s", first_msg);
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
    /* a double click gives ami68x a console window of its own: not needed here */
    DWORD pids[2];
    if (GetConsoleProcessList(pids, 2) == 1) FreeConsole();
#endif
    lprefs_t p;
    int had = prefs_load(&p);
    char err[PATH_MAX + 128] = "";
    if (!force && had && p.autostart && *p.wb && !shift_held()) {
        if (!build_wb(&p, argv0, argc, argv, err, sizeof err)) return 0;
    }
#ifdef HAVE_SDL
    return window(&p, err, argv0, argc, argv);
#else
    (void)build_game; (void)prefs_save; (void)is_dir;   /* used by the window */
    if (*err) fprintf(stderr, "ami68x: %s\n", err);
    return -1;
#endif
}
