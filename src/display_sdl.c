/* SDL2 implementation of the host display (see display.h).
 *
 * Each Amiga window (or custom screen) is a native window. Its contents are
 * an 8-bit pen buffer drawn by graphics.library; presenting converts pens
 * through the screen palette and scales by g_disp_scale into the window
 * surface. Only SDL's surface API is used, so it also runs with the
 * "dummy" video driver (headless tests). */
#include "display.h"
#include "hd_scale.h"
#include "gpu.h"
#include "util.h"
#include <SDL2/SDL.h>
#ifdef _WIN32
#include <SDL2/SDL_syswm.h>
#include <windows.h>
#endif
#include <stdlib.h>
#include <math.h>
#include <string.h>

double g_disp_scale = 2;

double disp_scale_round(double s) { return s > 1 ? floor(s * 64) / 64 : 1; }
/* the host pixels v Amiga ones take, the last one whole (a window's size,
 * a place); the Amiga pixel shown at a host one: apx(hpx(v)) is v */
static int hpx(int v) { return (int)ceil(v * g_disp_scale); }
static int apx(int v) { return (int)floor(v / g_disp_scale); }

static int own_pixels;

/* Windows enlarges the windows of a program that does not ask otherwise when
 * the display is at 125%, 150%...: blurred, and its desktop of 1920 is 1536
 * wide for them although the display mode says 1920, so that a resolution
 * chosen in ScreenMode came out wrong. Asked for this thread only, and once the
 * settings window is gone: that one and the games' (other processes) stay as
 * Windows makes them */
void disp_own_pixels(void)
{
    own_pixels = 1;
#ifdef _WIN32
    typedef HANDLE (WINAPI *ctx_t)(HANDLE);
    typedef UINT (WINAPI *dpi_t)(void);
    HMODULE u = GetModuleHandleA("user32.dll");
    ctx_t set = u ? (ctx_t)(void *)GetProcAddress(u, "SetThreadDpiAwarenessContext") : NULL;   /* Windows 10 */
    dpi_t dpi = u ? (dpi_t)(void *)GetProcAddress(u, "GetDpiForSystem") : NULL;
    if (set && dpi && set((HANDLE)(intptr_t)-2)) {      /* DPI_AWARENESS_CONTEXT_SYSTEM_AWARE */
        UINT n = dpi();
        if (n > 96) g_disp_scale = disp_scale_round(g_disp_scale * n / 96);
    }
#endif
}

struct disp {
    SDL_Window *win;
    uint32_t id;
    int w, h;          /* logical size */
    int overlay;       /* 1: not shown yet, 2: shown */
    int resizable;     /* the host's frame can size it (else only disp_resize does) */
    int stale;         /* presents made while the surface still had the old size */
    SDL_Renderer *ren; /* disp_vsync: drawn with a renderer, on the vertical blank */
    SDL_Texture *tex;
    int tw, th;        /* the texture's size */
    int vsync;         /* presents wait for the vertical blank */
    int fs;            /* 0 window, 1 full screen on the desktop, 2 in a mode of its own */
    /* disp_toolbar: a bar of buttons above the picture, in the window only */
    int tb_n, tb_hot, tb_down;         /* buttons; the one under the pointer, the one pressed (-1: none) */
    char tb_lab[8][64];
    int tb_x0[8], tb_x1[8];            /* where they go (window coordinates), in rows if one is not enough */
    int tb_y0[8], tb_y1[8];
    int tb_on;                         /* the button whose panel is open, + 1 (disp_ui) */
    char tb_msg[128];                  /* a message at the right, until tb_until (SDL ticks) */
    Uint32 tb_until;
    SDL_Texture *font;
    SDL_Rect dst;                      /* the picture in the window (window coordinates) */
    float rx, ry;                      /* the grabbed mouse: movement not counted yet */
    /* disp_video: how disp_present_rgb draws the picture */
    int filter, fit, rpl;              /* DISP_SOFT.., 1 = stretched over the window, picture rows a line */
    SDL_Rect crop;                     /* the part of the picture shown (its pixels), w 0: all of it */
    SDL_Rect src;                      /* the part shown by the last present */
    SDL_Texture *tex2;                 /* the picture made bigger: nearest (sharp), CRT lines, Scale2x */
    int t2w, t2h, t2target;
    SDL_Texture *tex3;                 /* super: tex2 made bigger by whole numbers, nearest */
    int t3w, t3h;
    uint32_t *buf, *buf2;              /* the filters made by the CPU */
    size_t bufn, buf2n;
    int maxtex;                        /* the renderer's largest texture */
    /* ultra: drawn by the graphics card (gpu.h) */
    gpu_t *gpu;
    int gpu_no;                        /* it cannot, or is too slow for it: HD instead */
    int gpu_level, gpu_ow, gpu_oh;     /* how much it does (GPU_*), chosen for a picture that big in the window */
    unsigned lost;                     /* lost_n when the textures were made */
    int gpu_n;                         /* the times measured at that level, */
    double gpu_ms;                     /* and their sum */
    /* disp_ui: a panel over the picture */
    disp_ui_fn ui;
    void *ui_ud;
    SDL_Texture *ui_tex[8];
    char shot[1024];                   /* disp_test: the next present saved there */
};

static unsigned lost_n;                    /* how many times the graphics card was lost (disp_poll) */

static void ultra_close(disp_t *d);

extern const uint8_t font8x8[95][8];

/* the letters of the toolbar, of the panels and of the settings window
 * (launcher.c): font8x8, then the Latin-1 ones Italian needs, made from its
 * vowels: a, e grave, e acute, i, o, u grave */
static const unsigned char accented[6] = { 0xE0, 0xE8, 0xE9, 0xEC, 0xF2, 0xF9 };

int disp_glyph(unsigned char c)
{
    if (c >= 32 && c < 127) return c - 32;
    for (int k = 0; k < 6; k++) if (c == accented[k]) return 95 + k;
    return '?' - 32;
}

void *disp_font_surface(void)
{
    uint8_t g[DISP_GLYPHS][8];
    static const char base[6] = { 'a', 'e', 'e', 'i', 'o', 'u' };
    memcpy(g, font8x8, 95 * 8);
    for (int k = 0; k < 6; k++) {
        memcpy(g[95 + k], font8x8[base[k] - 32], 8);
        g[95 + k][0] = k == 2 ? 0x04 : 0x10;
        g[95 + k][1] = 0x08;
    }
    SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, DISP_GLYPHS * 8, 8, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!s) return NULL;
    for (int c = 0; c < DISP_GLYPHS; c++)
        for (int row = 0; row < 8; row++)
            for (int col = 0; col < 8; col++)
                ((uint32_t *)((uint8_t *)s->pixels + row * s->pitch))[c * 8 + col] =
                    (g[c][row] >> (7 - col)) & 1 ? 0xFFFFFFFFu : 0x00FFFFFFu;
    return s;
}

/* the toolbar's height for a window ww wide (window coordinates): 0 without
 * one or in full screen; the letters twice as big in a large window */
static int tb_scale(int ww) { return ww >= 1200 ? 2 : 1; }
static int tb_rowh(int ww) { return 8 * tb_scale(ww) + 12; }

/* where the buttons go across a window ww wide: a new row when the next
 * one does not fit. The rows */
static int tb_layout(disp_t *d, int ww)
{
    int cw = 8 * tb_scale(ww), rh = tb_rowh(ww), x = 4, row = 0;
    for (int i = 0; i < d->tb_n; i++) {
        int bw = (int)strlen(d->tb_lab[i]) * cw + 16;
        if (x > 4 && x + bw > ww - 4) { row++; x = 4; }
        d->tb_x0[i] = x; d->tb_x1[i] = x + bw;
        d->tb_y0[i] = row * rh; d->tb_y1[i] = row * rh + rh;
        x += bw + 6;
    }
    return row + 1;
}

static int tb_height(disp_t *d, int ww)
{
    if (!d || !d->ren || !d->tb_n || d->fs) return 0;
    return tb_layout(d, ww) * tb_rowh(ww);
}

/* the button at (x, y) (window coordinates), -1 none */
static int tb_hit(disp_t *d, int x, int y)
{
    for (int i = 0; i < d->tb_n; i++)
        if (x >= d->tb_x0[i] && x < d->tb_x1[i] && y >= d->tb_y0[i] && y < d->tb_y1[i]) return i;
    return -1;
}

/* a line of Latin-1 text at (x, y) in output pixels, letters gs*k big */
static void tb_text(disp_t *d, const char *t, double x, double y, double px, Uint8 r, Uint8 g, Uint8 b)
{
    if (!d->font) {
        SDL_Surface *s = disp_font_surface();
        if (!s) return;
        d->font = SDL_CreateTextureFromSurface(d->ren, s);
        SDL_FreeSurface(s);
        if (!d->font) return;
        SDL_SetTextureBlendMode(d->font, SDL_BLENDMODE_BLEND);
    }
    SDL_SetTextureColorMod(d->font, r, g, b);
    SDL_SetTextureScaleMode(d->font, (int)(px + 0.5) % 8 ? SDL_ScaleModeLinear : SDL_ScaleModeNearest);   /* clean when it can be */
    for (const unsigned char *p = (const unsigned char *)t; *p; p++, x += px) {
        int c = disp_glyph(*p);
        SDL_Rect src = { c * 8, 0, 8, 8 };
        SDL_Rect to = { (int)(x + 0.5), (int)(y + 0.5), (int)(px + 0.5), (int)(px + 0.5) };
        SDL_RenderCopy(d->ren, d->font, &src, &to);
    }
}

/* the bar, th high, across a window ww x wh; k output pixels a window
 * pixel. The message at the right of the last row, or where it does not
 * fit, on a dark strip at the bottom of the picture */
static void tb_draw(disp_t *d, int ww, int wh, int th, double k)
{
    int gs = tb_scale(ww), cw = 8 * gs, rh = tb_rowh(ww), x = 4, y = 0;
    tb_layout(d, ww);
    SDL_Rect bar = { 0, 0, (int)(ww * k + 0.5), (int)(th * k + 0.5) };
    SDL_SetRenderDrawColor(d->ren, 0x2A, 0x2D, 0x34, 255);
    SDL_RenderFillRect(d->ren, &bar);
    SDL_Rect line = { 0, (int)((th - 1) * k), bar.w, (int)(k + 0.5) > 0 ? (int)(k + 0.5) : 1 };
    SDL_SetRenderDrawColor(d->ren, 0x10, 0x10, 0x14, 255);
    SDL_RenderFillRect(d->ren, &line);
    for (int i = 0; i < d->tb_n; i++) {
        int bw = d->tb_x1[i] - d->tb_x0[i];
        x = d->tb_x0[i]; y = d->tb_y0[i];
        SDL_Rect r = { (int)(x * k + 0.5), (int)((y + 3) * k + 0.5), (int)(bw * k + 0.5), (int)((rh - 7) * k + 0.5) };
        int hot = i == d->tb_hot, down = (i == d->tb_down && hot) || i + 1 == d->tb_on;
        SDL_SetRenderDrawColor(d->ren, down ? 0x30 : hot ? 0x5A : 0x44, down ? 0x50 : hot ? 0x62 : 0x48,
                               down ? 0x90 : hot ? 0x70 : 0x52, 255);
        SDL_RenderFillRect(d->ren, &r);
        SDL_SetRenderDrawColor(d->ren, 0x6A, 0x70, 0x7C, 255);
        SDL_RenderDrawRect(d->ren, &r);
        tb_text(d, d->tb_lab[i], (x + 8) * k, (y + (rh - 1 - cw) / 2.0) * k, cw * k, 0xF0, 0xF0, 0xF0);
        x += bw + 6;
    }
    if (*d->tb_msg && SDL_TICKS_PASSED(SDL_GetTicks(), d->tb_until)) *d->tb_msg = 0;
    int len = (int)strlen(d->tb_msg), mx = ww - 8 - len * cw;
    if (len && mx >= x + 4) tb_text(d, d->tb_msg, mx * k, (y + (rh - 1 - cw) / 2.0) * k, cw * k, 0xFF, 0xD8, 0x60);
    else if (len) {
        while (len > 1 && len * cw + 16 > ww) len--;
        char t[128];
        snprintf(t, sizeof t, "%.*s", len, d->tb_msg);
        SDL_Rect r = { 0, (int)((wh - rh) * k + 0.5), bar.w, (int)(rh * k + 0.5) };
        SDL_SetRenderDrawBlendMode(d->ren, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(d->ren, 0x10, 0x10, 0x14, 0xC0);
        SDL_RenderFillRect(d->ren, &r);
        SDL_SetRenderDrawBlendMode(d->ren, SDL_BLENDMODE_NONE);
        tb_text(d, t, 8 * k, (wh - rh + (rh - 1 - cw) / 2.0) * k, cw * k, 0xFF, 0xD8, 0x60);
    }
}

void disp_toolbar(disp_t *d, const char *const *labels, int n)
{
    if (!d || !d->ren) return;
    int ww, wh;
    SDL_GetWindowSize(d->win, &ww, &wh);
    int old = tb_height(d, ww);
    if (n > 8) n = 8;
    for (int i = 0; i < n; i++) snprintf(d->tb_lab[i], sizeof d->tb_lab[i], "%s", labels[i]);
    d->tb_n = n;
    d->tb_hot = d->tb_down = -1;
    if (!d->fs) SDL_SetWindowSize(d->win, ww, wh - old + tb_height(d, ww));
}

void disp_toolbar_msg(disp_t *d, const char *text, int ms)
{
    if (!d) return;
    snprintf(d->tb_msg, sizeof d->tb_msg, "%s", text ? text : "");
    d->tb_until = SDL_GetTicks() + (Uint32)ms;
}

/* ---- a panel over the picture ---- */

/* output pixels a window pixel (more than 1 where the host scales) */
static double win_k(disp_t *d)
{
    int ww, wh, ow, oh;
    SDL_GetWindowSize(d->win, &ww, &wh);
    if (SDL_GetRendererOutputSize(d->ren, &ow, &oh) || ww <= 0) return 1;
    return (double)ow / ww;
}

void disp_ui(disp_t *d, disp_ui_fn fn, void *ud)
{
    if (!d) return;
    d->ui = d->ren ? fn : NULL;
    d->ui_ud = ud;
    d->tb_hot = d->tb_down = -1;
    d->tb_on = 0;
    if (fn) return;
    for (int i = 0; i < 8; i++) if (d->ui_tex[i]) { SDL_DestroyTexture(d->ui_tex[i]); d->ui_tex[i] = NULL; }
}

void disp_ui_fill(disp_t *d, int x, int y, int w, int h, uint32_t argb)
{
    SDL_Rect r = { x, y, w, h };
    int a = argb >> 24;
    SDL_SetRenderDrawBlendMode(d->ren, a < 255 ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(d->ren, (argb >> 16) & 255, (argb >> 8) & 255, argb & 255, (Uint8)a);
    SDL_RenderFillRect(d->ren, &r);
    SDL_SetRenderDrawBlendMode(d->ren, SDL_BLENDMODE_NONE);
}

void disp_ui_text(disp_t *d, const char *t, int x, int y, int px, uint32_t rgb)
{
    tb_text(d, t, x, y, px, (rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255);
}

void disp_ui_picture(disp_t *d, int i, const uint32_t *rgb, int w, int h)
{
    if (!d || !d->ren || i < 0 || i > 7) return;
    if (d->ui_tex[i]) SDL_DestroyTexture(d->ui_tex[i]);
    d->ui_tex[i] = SDL_CreateTexture(d->ren, SDL_PIXELFORMAT_RGB888, SDL_TEXTUREACCESS_STATIC, w, h);
    if (!d->ui_tex[i]) return;
    SDL_UpdateTexture(d->ui_tex[i], NULL, rgb, w * 4);
    SDL_SetTextureScaleMode(d->ui_tex[i], SDL_ScaleModeLinear);
}

void disp_ui_image(disp_t *d, int i, int x, int y, int w, int h)
{
    SDL_Rect r = { x, y, w, h };
    if (d->ui_tex[i & 7]) SDL_RenderCopy(d->ren, d->ui_tex[i & 7], NULL, &r);
}

int disp_ui_tool(disp_t *d, int i, int *x, int *y)
{
    d->tb_on = i + 1;
    if (d->fs || i < 0 || i >= d->tb_n) return 0;
    double k = win_k(d);
    *x = (int)(d->tb_x0[i] * k + 0.5);
    *y = (int)(d->tb_y1[i] * k + 0.5);
    return 1;
}

int disp_ui_tool_at(disp_t *d, int x, int y)
{
    double k = win_k(d);
    return d->fs ? -1 : tb_hit(d, (int)(x / k), (int)(y / k));
}

/* the window as it is about to be shown, into a file (disp_test) */
static void shot_save(disp_t *d, int ow, int oh)
{
    SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, ow, oh, 32, SDL_PIXELFORMAT_XRGB8888);
    if (!s || SDL_RenderReadPixels(d->ren, NULL, SDL_PIXELFORMAT_XRGB8888, s->pixels, s->pitch) || SDL_SaveBMP(s, d->shot))
        fprintf(stderr, "ami68x: cannot write %s\n", d->shot);
    if (s) SDL_FreeSurface(s);
    d->shot[0] = 0;
}

int disp_dummy(void)
{
    const char *drv = SDL_GetCurrentVideoDriver();
    return !drv || !strcmp(drv, "dummy") || !strcmp(drv, "offscreen");
}

static void test_click(disp_t *d, int x, int y)
{
    SDL_Event e;
    memset(&e, 0, sizeof e);
    e.type = SDL_MOUSEMOTION; e.motion.windowID = d->id; e.motion.x = x; e.motion.y = y;
    SDL_PushEvent(&e);
    for (int up = 0; up < 2; up++) {
        memset(&e, 0, sizeof e);
        e.type = up ? SDL_MOUSEBUTTONUP : SDL_MOUSEBUTTONDOWN;
        e.button.windowID = d->id; e.button.button = SDL_BUTTON_LEFT; e.button.x = x; e.button.y = y;
        SDL_PushEvent(&e);
    }
}

void disp_test(disp_t *d, const char *s)
{
    int a, b;
    if (!d || !d->ren) return;
    if (!strncmp(s, "shot=", 5)) snprintf(d->shot, sizeof d->shot, "%s", s + 5);
    else if (sscanf(s, "size=%dx%d", &a, &b) == 2) SDL_SetWindowSize(d->win, a, b);
    else if (sscanf(s, "click=%d/%d", &a, &b) == 2) test_click(d, a, b);
    else if (sscanf(s, "tool=%d", &a) == 1 && a >= 0 && a < d->tb_n)
        test_click(d, (d->tb_x0[a] + d->tb_x1[a]) / 2, (d->tb_y0[a] + d->tb_y1[a]) / 2);
    else if (!strcmp(s, "lost")) {                     /* as when the graphics card is lost and found again */
        SDL_Event e;
        memset(&e, 0, sizeof e);
        e.type = SDL_RENDER_DEVICE_RESET;
        SDL_PushEvent(&e);
    }
    else if (!strncmp(s, "key=", 4)) {
        SDL_Event e;
        memset(&e, 0, sizeof e);
        s += 4;
        if (!strncmp(s, "Shift+", 6)) { e.key.keysym.mod = KMOD_LSHIFT; s += 6; }
        e.key.windowID = d->id;
        e.key.keysym.sym = SDL_GetKeyFromName(s);
        e.key.keysym.scancode = SDL_GetScancodeFromKey(e.key.keysym.sym);
        e.type = SDL_KEYDOWN; e.key.state = SDL_PRESSED;
        SDL_PushEvent(&e);
        e.type = SDL_KEYUP; e.key.state = SDL_RELEASED;
        SDL_PushEvent(&e);
    } else fprintf(stderr, "ami68x: AMI68X_WHDUI: %s?\n", s);
}

/* 1 = the window surface has the size of the canvas (or stopped catching up) */
static int surface_fits(disp_t *d, SDL_Surface *s, int w, int h)
{
    if (s->w == hpx(w) && s->h == hpx(h)) { d->stale = 0; return 1; }
    return ++d->stale > 50;          /* the host would not give it that size: show what fits */
}

static int inited, ok;

int disp_init(void)
{
    if (inited) return ok;
    inited = 1;
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
    SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "1");
    /* as on the Amiga, the click that activates a window also counts: without
       this, SDL on Windows drops it, and a double-click on an icon of an
       inactive window becomes a single click */
    SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1");
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        warn("no display available (%s): windows cannot be opened", SDL_GetError());
        return ok = 0;
    }
    SDL_StartTextInput();
    return ok = 1;
}

static void latin1_to_utf8(const char *in, char *out, size_t max)
{
    size_t o = 0;
    for (const unsigned char *p = (const unsigned char *)in; *p && o + 3 < max; p++) {
        if (*p < 0x80) out[o++] = (char)*p;
        else { out[o++] = (char)(0xC0 | (*p >> 6)); out[o++] = (char)(0x80 | (*p & 0x3F)); }
    }
    out[o] = 0;
}

static int SDLCALL drop_expose(void *flag, SDL_Event *e)
{
    if (e->type == SDL_WINDOWEVENT && e->window.event == SDL_WINDOWEVENT_EXPOSED) { *(int *)flag = 1; return 0; }
    return 1;
}

void disp_warp(disp_t *d, int x, int y)
{
    const char *drv = SDL_GetCurrentVideoDriver();
    if (d && drv && strcmp(drv, "dummy") && strcmp(drv, "offscreen"))
        SDL_WarpMouseInWindow(d->win, (int)((x + 0.5) * g_disp_scale), (int)((y + 0.5) * g_disp_scale));
}

int disp_usable(disp_t *d, int *x, int *y, int *w, int *h)
{
    const char *drv = SDL_GetCurrentVideoDriver();
    if (!d || !drv || !strcmp(drv, "dummy") || !strcmp(drv, "offscreen")) return 0;
    int i = SDL_GetWindowDisplayIndex(d->win);
    SDL_Rect r;
    if (i < 0 || SDL_GetDisplayUsableBounds(i, &r) != 0 || r.w <= 0 || r.h <= 0) return 0;
    *x = apx(r.x); *y = apx(r.y); *w = apx(r.w); *h = apx(r.h);
    return 1;
}

int disp_keepalive(void)
{
    if (!inited || !ok) return 0;
    int exposed = 0;
    SDL_PumpEvents();
    SDL_FilterEvents(drop_expose, &exposed);
    return exposed;
}

#include "app_icon.inc"

/* the ami68x logo on every window (title bar, taskbar, dock); the settings
 * window (launcher.c) shows it too */
void *disp_logo_surface(void)
{
    static SDL_Surface *icon;
    if (!icon) icon = SDL_CreateRGBSurfaceFrom((void *)app_icon, 48, 48, 32, 48 * 4,
                                               0x00FF0000u, 0x0000FF00u, 0x000000FFu, 0xFF000000u);
    return icon;
}

static void set_icon(SDL_Window *win)
{
    SDL_Surface *icon = disp_logo_surface();
    if (icon) SDL_SetWindowIcon(win, icon);
}

disp_t *disp_open(const char *title, int x, int y, int w, int h, int flags)
{
    if (!disp_init()) return NULL;
    char t[512];
    latin1_to_utf8(title ? title : "", t, sizeof t);
    Uint32 fl = SDL_WINDOW_SHOWN | (flags & DISP_RESIZABLE ? SDL_WINDOW_RESIZABLE : 0) |
                (flags & DISP_BORDERLESS ? SDL_WINDOW_BORDERLESS : 0);
    int px = x >= 0 ? hpx(x) : (int)SDL_WINDOWPOS_UNDEFINED, py = y >= 0 ? hpx(y) : (int)SDL_WINDOWPOS_UNDEFINED;
    SDL_Window *win = SDL_CreateWindow(t, px, py, hpx(w), hpx(h), fl);
    if (!win) { warn("cannot open window: %s", SDL_GetError()); return NULL; }
    set_icon(win);
    disp_t *d = calloc(1, sizeof *d);
    d->win = win;
    d->id = SDL_GetWindowID(win);
    d->w = w;
    d->h = h;
    d->resizable = (flags & DISP_RESIZABLE) != 0;
    SDL_SetWindowData(win, "ami68x", d);
    return d;
}

disp_t *disp_overlay(int x, int y, int w, int h)
{
    if (!disp_init()) return NULL;
    SDL_SetHint(SDL_HINT_WINDOW_NO_ACTIVATION_WHEN_SHOWN, "1");
    SDL_Window *win = SDL_CreateWindow("", hpx(x), hpx(y), hpx(w), hpx(h),
                                       SDL_WINDOW_HIDDEN | SDL_WINDOW_BORDERLESS | SDL_WINDOW_ALWAYS_ON_TOP | SDL_WINDOW_SKIP_TASKBAR);
    if (!win) return NULL;
#ifdef _WIN32
    SDL_SysWMinfo wi;
    SDL_VERSION(&wi.version);
    if (SDL_GetWindowWMInfo(win, &wi)) {                /* see-through, click-through, never active */
        HWND hw = wi.info.win.window;
        SetWindowLongPtr(hw, GWL_EXSTYLE, GetWindowLongPtr(hw, GWL_EXSTYLE) | WS_EX_LAYERED | WS_EX_TRANSPARENT |
                                         WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TOPMOST);
        SetLayeredWindowAttributes(hw, RGB((DISP_KEY >> 16) & 255, (DISP_KEY >> 8) & 255, DISP_KEY & 255), 0, LWA_COLORKEY);
    }
#endif
    disp_t *d = calloc(1, sizeof *d);
    d->win = win;
    d->id = SDL_GetWindowID(win);
    d->w = w;
    d->h = h;
    d->overlay = 1;
    SDL_SetWindowData(win, "ami68x", d);
    return d;
}

int disp_overlay_keyed(void)
{
#ifdef _WIN32
    return 1;
#else
    return 0;
#endif
}

void disp_position(disp_t *d, int *x, int *y)
{
    int wx = 0, wy = 0;
    if (d) SDL_GetWindowPosition(d->win, &wx, &wy);
    *x = apx(wx);
    *y = apx(wy);
}

void disp_close(disp_t *d)
{
    if (!d) return;
    if (d->tex) SDL_DestroyTexture(d->tex);
    if (d->font) SDL_DestroyTexture(d->font);
    disp_ui(d, NULL, NULL);
    if (d->tex2) SDL_DestroyTexture(d->tex2);
    if (d->tex3) SDL_DestroyTexture(d->tex3);
    free(d->buf); free(d->buf2);
    ultra_close(d);
    if (d->ren) SDL_DestroyRenderer(d->ren);
    SDL_DestroyWindow(d->win);
    free(d);
}

void disp_title(disp_t *d, const char *title)
{
    char t[512];
    latin1_to_utf8(title ? title : "", t, sizeof t);
    if (d) SDL_SetWindowTitle(d->win, t);
}

void disp_resize(disp_t *d, int w, int h)
{
    if (!d) return;
    d->w = w; d->h = h;
    if (d->ren && d->fs) return;                 /* full screen: the picture is scaled into it */
    SDL_SetWindowSize(d->win, hpx(w), hpx(h) + tb_height(d, hpx(w)));
}

void disp_move(disp_t *d, int x, int y) { if (d) SDL_SetWindowPosition(d->win, hpx(x), hpx(y)); }
void disp_raise(disp_t *d) { if (d) SDL_RaiseWindow(d->win); }

void disp_lower(disp_t *d)
{
#ifdef _WIN32
    SDL_SysWMinfo wi;
    SDL_VERSION(&wi.version);
    if (d && SDL_GetWindowWMInfo(d->win, &wi))
        SetWindowPos(wi.info.win.window, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
#else
    (void)d;                                            /* SDL cannot lower a window */
#endif
}

/* the mouse grabbed by d: the host pointer hidden and kept inside, the
 * movement counted even where the pointer would stop at the screen's edge */
void disp_grab(disp_t *d, int on)
{
    if (!ok) return;
    if (on && d) SDL_RaiseWindow(d->win);
    SDL_SetRelativeMouseMode(on ? SDL_TRUE : SDL_FALSE);
}

/* the buttons down now for the system, not only as this program's windows
 * saw them go (a release over another program's window); without a real
 * pointer, as SDL saw them */
int disp_buttons_global(void)
{
    const char *drv = SDL_GetCurrentVideoDriver();
    Uint32 b = drv && strcmp(drv, "dummy") && strcmp(drv, "offscreen") ? SDL_GetGlobalMouseState(NULL, NULL)
                                                                      : SDL_GetMouseState(NULL, NULL);
    return (b & SDL_BUTTON_LMASK ? 1 : 0) | (b & SDL_BUTTON_RMASK ? 2 : 0) | (b & SDL_BUTTON_MMASK ? 4 : 0);
}

/* where a point of the window is on the desktop: the pointer itself while it is
 * over the desktop (dragging a window), or the window position plus the point
 * without a real pointer (the dummy driver of the tests) */
void disp_mouse_global(disp_t *d, int lx, int ly, int *gx, int *gy)
{
    int wx = 0, wy = 0;
    const char *drv = SDL_GetCurrentVideoDriver();
    if (drv && strcmp(drv, "dummy") && strcmp(drv, "offscreen")) {
        SDL_GetGlobalMouseState(gx, gy);
        *gx = apx(*gx); *gy = apx(*gy);
        return;
    }
    if (d) SDL_GetWindowPosition(d->win, &wx, &wy);
    *gx = apx(wx) + lx;
    *gy = apx(wy) + ly;
}

static uint32_t *buf_get(uint32_t **b, size_t *have, size_t n);

/* the host pixel at along a line of n Amiga ones: the first of them it shows
 * << 9 | how much of it, of 256, the next one covers; -1 past the end */
static int split(int at, int n)
{
    int i = apx(at);
    if (i >= n) return -1;
    double over = at + 1 - (i + 1) * g_disp_scale;
    return i << 9 | (over > 0 && i + 1 < n ? (int)(over * 256 + 0.5) : 0);
}

/* f of 256 of b, the rest a: the bytes of any 32-bit format. The see-through
 * colour of an overlay does not mix: the larger part alone */
static uint32_t mix(uint32_t a, uint32_t b, uint32_t f, int keyed)
{
    if (keyed && ((a & 0xFFFFFF) == DISP_KEY || (b & 0xFFFFFF) == DISP_KEY)) return f > 128 ? b : a;
    uint32_t lo = ((a & 0xFF00FF) * (256 - f) + (b & 0xFF00FF) * f) >> 8 & 0xFF00FF;
    return lo | (((a >> 8 & 0xFF00FF) * (256 - f) + (b >> 8 & 0xFF00FF) * f) & 0xFF00FF00);
}

/* the picture, w x h pens (pix, through pal) or colours (rgb), scaled into
 * the window's surface. By a whole number, each pixel a square; else the
 * host pixels where two of the picture's meet mix them, each for the part
 * it covers: the strokes of the letters stay all as thick, and sharp */
static void put_picture(SDL_Surface *s, const uint8_t *pix, const uint32_t *pal, const uint32_t *rgb, int w, int h, int keyed)
{
    static uint32_t *buf;
    static size_t bufn;
    SDL_PixelFormat *f = s->format;
    int sw = s->w, sh = s->h;
    if (f->BytesPerPixel != 4 || !buf_get(&buf, &bufn, (size_t)w + 3 * (size_t)sw)) return;
    int native = f->Rmask == 0xFF0000 && f->Gmask == 0xFF00 && f->Bmask == 0xFF;
    uint32_t map[256], *in = buf, *line[2] = { buf + w, buf + w + sw };
    int *col = (int *)(buf + w + 2 * (size_t)sw), have[2] = { -1, -1 };
    if (pix) for (int i = 0; i < 256; i++) map[i] = SDL_MapRGB(f, (pal[i] >> 16) & 0xFF, (pal[i] >> 8) & 0xFF, pal[i] & 0xFF);
    for (int x = 0; x < sw; x++) col[x] = split(x, w);
    SDL_LockSurface(s);
    for (int y = 0; y < sh; y++) {
        uint32_t *row = (uint32_t *)((uint8_t *)s->pixels + (size_t)y * s->pitch);
        int v = split(y, h), sy = v >> 9, part = v & 511;
        if (v < 0) { memset(row, 0, (size_t)sw * 4); continue; }
        if (rgb && native && g_disp_scale == 1 && sw <= w) { memcpy(row, rgb + (size_t)y * w, (size_t)sw * 4); continue; }
        for (int k = sy; k <= sy + (part != 0); k++) {   /* the picture's lines it shows, already as wide */
            if (have[k & 1] == k) continue;
            have[k & 1] = k;
            uint32_t *o = line[k & 1];
            const uint32_t *c = in;
            if (pix) for (int x = 0; x < w; x++) in[x] = map[pix[(size_t)k * w + x]];
            else if (native) c = rgb + (size_t)k * w;
            else for (int x = 0; x < w; x++) {
                uint32_t p = rgb[(size_t)k * w + x];
                in[x] = SDL_MapRGB(f, (p >> 16) & 0xFF, (p >> 8) & 0xFF, p & 0xFF);
            }
            for (int x = 0; x < sw; x++) {
                int i = col[x] >> 9, m = col[x] & 511;
                o[x] = col[x] < 0 ? 0 : m ? mix(c[i], c[i + 1], (uint32_t)m, keyed) : c[i];
            }
        }
        if (!part) memcpy(row, line[sy & 1], (size_t)sw * 4);
        else for (int x = 0; x < sw; x++) row[x] = mix(line[sy & 1][x], line[~sy & 1][x], (uint32_t)part, keyed);
    }
    SDL_UnlockSurface(s);
}

int disp_present(disp_t *d, const uint8_t *pix, int w, int h, const uint32_t *pal)
{
    if (!d) return 1;
    SDL_Surface *s = SDL_GetWindowSurface(d->win);
    if (!s) return 1;
    int fits = surface_fits(d, s, w, h);
    put_picture(s, pix, pal, NULL, w, h, 0);
    SDL_UpdateWindowSurface(d->win);
    return fits;
}

void disp_video(disp_t *d, int filter, int fit, int cx, int cy, int cw, int ch, int rpl)
{
    if (!d) return;
    d->filter = filter; d->fit = fit; d->rpl = rpl > 0 ? rpl : 1;
    d->crop.x = cx; d->crop.y = cy; d->crop.w = cw; d->crop.h = ch;
}

/* the second texture, w x h, a render target or streamed into; 0 none */
static int tex2_get(disp_t *d, int w, int h, int target)
{
    if (d->tex2 && d->t2w == w && d->t2h == h && d->t2target == target) return 1;
    if (d->tex2) SDL_DestroyTexture(d->tex2);
    d->tex2 = SDL_CreateTexture(d->ren, SDL_PIXELFORMAT_RGB888,
                                target ? SDL_TEXTUREACCESS_TARGET : SDL_TEXTUREACCESS_STREAMING, w, h);
    d->t2w = w; d->t2h = h; d->t2target = target;
    if (d->tex2) SDL_SetTextureScaleMode(d->tex2, SDL_ScaleModeLinear);
    return d->tex2 != NULL;
}

static uint32_t *buf_get(uint32_t **b, size_t *have, size_t n)
{
    if (*have < n) {
        uint32_t *nb = realloc(*b, n * 4);
        if (!nb) return NULL;
        *b = nb; *have = n;
    }
    return *b;
}

/* CRT: a television's lines. Each line of the game is R rows (as many as
 * fit in the height it gets, 2 to 6), bright in the middle and dark at the
 * bottom, the dark row lighter where the line is bright (the beam is
 * wider); across, each pixel mixed with its neighbours [1 4 6 4 1] / 16, so
 * the dithering melts into the colours it stands for, as on a TV. The GPU
 * then scales it into the window */
static int crt_make(disp_t *d, const uint32_t *rgb, int w, SDL_Rect sr, int toh)
{
    int rpl = d->rpl, L = sr.h / rpl;
    if (L < 1) L = 1;
    int R = (toh + L / 2) / L;
    if (R < 2) R = 2;
    if (R > 6) R = 6;
    int W = sr.w, H = L * R;
    if (W > d->maxtex || H > d->maxtex) return 0;
    uint32_t *o = buf_get(&d->buf, &d->bufn, (size_t)W * H);
    uint32_t *hb = buf_get(&d->buf2, &d->buf2n, (size_t)W * 3);
    if (!o || !hb) return 0;
    static uint8_t lut[7][256];                  /* per row of a line; [R - 1] the dark one */
    static int lut_r;
    int wt[6];
    double m = (R - 2) / 2.0;
    for (int i = 0; i < R - 1; i++) {
        double t = m > 0 ? (i - m) / m : 0;
        wt[i] = (int)((1.0 - 0.25 * t * t) * 1000);
    }
    wt[R - 1] = -1;
    if (lut_r != R) {
        for (int i = 0; i < R; i++)
            for (int v = 0; v < 256; v++) {
                double f = wt[i] >= 0 ? wt[i] / 1000.0 : 0.35 + 0.30 * v / 255.0;
                int q = (int)(v * f * 1.2 + 0.5);
                lut[i][v] = (uint8_t)(q > 255 ? 255 : q);
            }
        lut_r = R;
    }
    for (int l = 0; l < L; l++) {
        const uint32_t *row = rgb + (size_t)(sr.y + l * rpl) * w + sr.x;
        uint32_t *c = hb;
        for (int x = 0; x < W; x++) {
            int a = x > 1 ? x - 2 : 0, b = x > 0 ? x - 1 : 0, e = x < W - 1 ? x + 1 : W - 1, f = x < W - 2 ? x + 2 : W - 1;
            uint32_t pa = row[a], pb = row[b], pc = row[x], pe = row[e], pf = row[f];
            uint32_t rb = (pa & 0xFF00FF) + (pf & 0xFF00FF) + ((pb & 0xFF00FF) + (pe & 0xFF00FF)) * 4 + (pc & 0xFF00FF) * 6;
            uint32_t g = (pa & 0xFF00) + (pf & 0xFF00) + ((pb & 0xFF00) + (pe & 0xFF00)) * 4 + (pc & 0xFF00) * 6;
            c[0] = (rb >> 20) & 0xFF; c[1] = (g >> 12) & 0xFF; c[2] = (rb >> 4) & 0xFF;
            c += 3;
        }
        for (int i = 0; i < R; i++) {
            uint32_t *out = o + (size_t)(l * R + i) * W;
            int same = -1;
            for (int j = 0; j < i; j++) if (wt[j] == wt[i]) { same = j; break; }
            if (same >= 0) { memcpy(out, o + (size_t)(l * R + same) * W, (size_t)W * 4); continue; }
            const uint8_t *t = lut[i];
            const uint32_t *q = hb;
            for (int x = 0; x < W; x++, q += 3) out[x] = (uint32_t)t[q[0]] << 16 | (uint32_t)t[q[1]] << 8 | t[q[2]];
        }
    }
    if (!tex2_get(d, W, H, 0)) return 0;
    SDL_UpdateTexture(d->tex2, NULL, o, W * 4);
    return 1;
}

/* Scale2x (EPX): a pixel becomes four, its corners taking the colour of two
 * neighbours that agree, so stairs become diagonals and curves rounder;
 * nothing new is invented, the colours stay the game's */
static void scale2x(const uint32_t *s, int w, int h, uint32_t *o)
{
    for (int y = 0; y < h; y++) {
        const uint32_t *r = s + (size_t)y * w, *u = y ? r - w : r, *n = y < h - 1 ? r + w : r;
        uint32_t *o0 = o + (size_t)y * 2 * (2 * w), *o1 = o0 + 2 * w;
        for (int x = 0; x < w; x++) {
            uint32_t E = r[x], B = u[x], H = n[x], D = x ? r[x - 1] : E, F = x < w - 1 ? r[x + 1] : E;
            if (B != H && D != F) {
                o0[2 * x] = D == B ? D : E; o0[2 * x + 1] = B == F ? F : E;
                o1[2 * x] = D == H ? D : E; o1[2 * x + 1] = H == F ? F : E;
            } else o0[2 * x] = o0[2 * x + 1] = o1[2 * x] = o1[2 * x + 1] = E;
        }
    }
}

/* smooth: a line a row; a lores picture (pixels two wide) at its own
 * pixels and Scale2x twice, else once. The GPU then scales it */
static int smooth_make(disp_t *d, const uint32_t *rgb, int w, SDL_Rect sr)
{
    int rpl = d->rpl, L = sr.h / rpl;
    if (L < 1) L = 1;
    int lores = !(sr.x & 1) && sr.w >= 2;
    for (int l = 0; l < L && lores; l++) {
        const uint32_t *row = rgb + (size_t)(sr.y + l * rpl) * w + sr.x;
        for (int x = 0; x + 1 < sr.w; x += 2) if (row[x] != row[x + 1]) { lores = 0; break; }
    }
    int bw = lores ? sr.w / 2 : sr.w;
    int W = bw * 2, H = L * 2;
    if (lores) { W *= 2; H *= 2; }
    if (W > d->maxtex || H > d->maxtex) return 0;
    size_t nb = (size_t)bw * L, n1 = nb * 4;
    uint32_t *a = buf_get(&d->buf2, &d->buf2n, nb + n1);
    uint32_t *o = buf_get(&d->buf, &d->bufn, (size_t)W * H);
    if (!a || !o) return 0;
    uint32_t *one = a + nb;
    for (int l = 0; l < L; l++) {
        const uint32_t *row = rgb + (size_t)(sr.y + l * rpl) * w + sr.x;
        uint32_t *t = a + (size_t)l * bw;
        if (lores) for (int x = 0; x < bw; x++) t[x] = row[2 * x];
        else memcpy(t, row, (size_t)bw * 4);
    }
    if (lores) { scale2x(a, bw, L, one); scale2x(one, bw * 2, L * 2, o); }
    else scale2x(a, bw, L, o);
    if (!tex2_get(d, W, H, 0)) return 0;
    SDL_UpdateTexture(d->tex2, NULL, o, W * 4);
    return 1;
}

/* sharp: each pixel made a whole number of pixels bigger, nearest, until
 * the picture is at least as big as where it goes (into the render target
 * *t, *tw x *th), then scaled there linearly: square pixels with clean
 * edges, and no pixel wider than its neighbour at sizes that are not a
 * multiple. NULL: draw src itself (nearest) */
static SDL_Texture *sharp_up(disp_t *d, SDL_Texture *src, SDL_Rect sr, SDL_Rect to, SDL_Texture **t, int *tw, int *th)
{
    int nx = (to.w + sr.w - 1) / sr.w, ny = (to.h + sr.h - 1) / sr.h;
    if (nx < 1) nx = 1;
    if (ny < 1) ny = 1;
    while (nx > 1 && sr.w * nx > d->maxtex) nx--;
    while (ny > 1 && sr.h * ny > d->maxtex) ny--;
    SDL_SetTextureScaleMode(src, SDL_ScaleModeNearest);
    if ((to.w == sr.w * nx && to.h == sr.h * ny) || !SDL_RenderTargetSupported(d->ren)) return NULL;
    if (!*t || *tw != sr.w * nx || *th != sr.h * ny) {
        if (*t) SDL_DestroyTexture(*t);
        *t = SDL_CreateTexture(d->ren, SDL_PIXELFORMAT_RGB888, SDL_TEXTUREACCESS_TARGET, sr.w * nx, sr.h * ny);
        *tw = sr.w * nx; *th = sr.h * ny;
        if (!*t) return NULL;
        SDL_SetTextureScaleMode(*t, SDL_ScaleModeLinear);
    }
    if (SDL_SetRenderTarget(d->ren, *t)) return NULL;
    SDL_RenderCopy(d->ren, src, &sr, NULL);
    SDL_SetRenderTarget(d->ren, NULL);
    return *t;
}

static int sharp_draw(disp_t *d, SDL_Rect sr, SDL_Rect to)
{
    if (d->tex2 && !d->t2target) { SDL_DestroyTexture(d->tex2); d->tex2 = NULL; }
    d->t2target = 1;
    return sharp_up(d, d->tex, sr, to, &d->tex2, &d->t2w, &d->t2h) != NULL;
}

static inline uint32_t mix2(uint32_t a, uint32_t b)       /* half and half */
{
    return ((a & 0xFEFEFE) >> 1) + ((b & 0xFEFEFE) >> 1) + (a & b & 0x010101);
}

/* super: between soft, smooth and sharp. At the picture's own pixels
 * (lores ones when every pixel is two wide), a line a row:
 * 1. the dithering melts, as on a TV: a pixel of a checkerboard (its four
 *    neighbours one colour, its diagonals its own), of alternate columns
 *    or of alternate lines (the same five across or down and the rows or
 *    columns beside), takes half its neighbours' colour. A line of text one
 *    pixel thick is none of these, and stays sharp;
 * 2. Scale2x at half strength: a corner where two neighbours agree takes
 *    half their colour, not all of it, so stairs soften without becoming
 *    round blobs, and the tests are on the game's colours, so a
 *    checkerboard is not taken for edges;
 * 3. the GPU makes it bigger by whole numbers, nearest, then scales it
 *    linearly where it goes (as sharp): clean edges. */
static int super_make(disp_t *d, const uint32_t *rgb, int w, SDL_Rect sr)
{
    int rpl = d->rpl, L = sr.h / rpl;
    if (L < 1) L = 1;
    int lores = !(sr.x & 1) && sr.w >= 2;
    for (int l = 0; l < L && lores; l++) {
        const uint32_t *row = rgb + (size_t)(sr.y + l * rpl) * w + sr.x;
        for (int x = 0; x + 1 < sr.w; x += 2) if (row[x] != row[x + 1]) { lores = 0; break; }
    }
    int bw = lores ? sr.w / 2 : sr.w, W = bw * 2, H = L * 2;
    if (W > d->maxtex || H > d->maxtex) return 0;
    size_t nb = (size_t)bw * L;
    uint32_t *a = buf_get(&d->buf2, &d->buf2n, nb * 2);
    uint32_t *o = buf_get(&d->buf, &d->bufn, (size_t)W * H);
    if (!a || !o) return 0;
    uint32_t *m = a + nb;                            /* a the game's pixels, m with the dithering melted */
    for (int l = 0; l < L; l++) {
        const uint32_t *row = rgb + (size_t)(sr.y + l * rpl) * w + sr.x;
        uint32_t *t = a + (size_t)l * bw;
        if (lores) for (int x = 0; x < bw; x++) t[x] = row[2 * x];
        else memcpy(t, row, (size_t)bw * 4);
    }
    memcpy(m, a, nb * 4);
#define A(x, y) a[(size_t)(y) * bw + (x)]
    for (int y = 2; y < L - 2; y++)
        for (int x = 2; x < bw - 2; x++) {
            uint32_t C = A(x, y), Lf = A(x - 1, y), Rt = A(x + 1, y), U = A(x, y - 1), D = A(x, y + 1);
            uint32_t n = C;
            if (Lf == Rt && U == D && Lf == U && Lf != C) {                       /* a checkerboard */
                if ((A(x - 1, y - 1) == C || A(x + 1, y + 1) == C) && (A(x + 1, y - 1) == C || A(x - 1, y + 1) == C)) n = Lf;
            } else if (Lf == Rt && Lf != C && U == C && D == C && A(x - 2, y) == C && A(x + 2, y) == C
                       && A(x - 1, y - 1) == Lf && A(x + 1, y - 1) == Lf && A(x - 1, y + 1) == Lf && A(x + 1, y + 1) == Lf) {
                n = Lf;                                                            /* alternate columns */
            } else if (U == D && U != C && Lf == C && Rt == C && A(x, y - 2) == C && A(x, y + 2) == C
                       && A(x - 1, y - 1) == U && A(x + 1, y - 1) == U && A(x - 1, y + 1) == U && A(x + 1, y + 1) == U) {
                n = U;                                                             /* alternate lines */
            }
            if (n != C) m[(size_t)y * bw + x] = mix2(C, n);
        }
    for (int y = 0; y < L; y++) {
        uint32_t *o0 = o + (size_t)y * 2 * W, *o1 = o0 + W;
        for (int x = 0; x < bw; x++) {
            uint32_t E = A(x, y), B = y ? A(x, y - 1) : E, Hh = y < L - 1 ? A(x, y + 1) : E;
            uint32_t Dd = x ? A(x - 1, y) : E, F = x < bw - 1 ? A(x + 1, y) : E;
            uint32_t e = m[(size_t)y * bw + x];
            uint32_t c0 = e, c1 = e, c2 = e, c3 = e;
            if (B != Hh && Dd != F) {
                if (Dd == B) c0 = mix2(e, m[(size_t)y * bw + x - 1]);
                if (B == F) c1 = mix2(e, m[(size_t)y * bw + x + 1]);
                if (Dd == Hh) c2 = mix2(e, m[(size_t)y * bw + x - 1]);
                if (Hh == F) c3 = mix2(e, m[(size_t)y * bw + x + 1]);
            }
            o0[2 * x] = c0; o0[2 * x + 1] = c1; o1[2 * x] = c2; o1[2 * x + 1] = c3;
        }
    }
#undef A
    if (d->tex2 && d->t2target) { SDL_DestroyTexture(d->tex2); d->tex2 = NULL; }
    if (!tex2_get(d, W, H, 0)) return 0;
    SDL_UpdateTexture(d->tex2, NULL, o, W * 4);
    return 1;
}

/* HD: at the picture's own pixels (lores ones when every pixel is two
 * wide), a line a row, four times bigger with the edges rebuilt
 * (hd_scale.c); the GPU then scales it linearly where it goes */
static int hd_stale = 1;                 /* another filter drew since: all the rows again */

static int hd_make(disp_t *d, const uint32_t *rgb, int w, SDL_Rect sr)
{
    int rpl = d->rpl, L = sr.h / rpl;
    if (L < 1) L = 1;
    int lores = !(sr.x & 1) && sr.w >= 2;
    for (int l = 0; l < L && lores; l++) {
        const uint32_t *row = rgb + (size_t)(sr.y + l * rpl) * w + sr.x;
        for (int x = 0; x + 1 < sr.w; x += 2) if (row[x] != row[x + 1]) { lores = 0; break; }
    }
    int bw = lores ? sr.w / 2 : sr.w, W = bw * 4, H = L * 4;
    if (W > d->maxtex || H > d->maxtex) return 0;
    size_t nb = (size_t)bw * L;
    uint32_t *a = buf_get(&d->buf2, &d->buf2n, nb * 3);
    uint32_t *o = buf_get(&d->buf, &d->bufn, (size_t)W * H);
    if (!a || !o) return 0;
    for (int l = 0; l < L; l++) {
        const uint32_t *row = rgb + (size_t)(sr.y + l * rpl) * w + sr.x;
        uint32_t *t = a + (size_t)l * bw;
        if (lores) for (int x = 0; x < bw; x++) t[x] = row[2 * x];
        else memcpy(t, row, (size_t)bw * 4);
    }
    if (d->tex2 && d->t2target) { SDL_DestroyTexture(d->tex2); d->tex2 = NULL; }
    if (!tex2_get(d, W, H, 0)) return 0;
    /* only the rows that changed since the last picture (most of a frame
     * stays still: The Settlers), when the last picture is still there */
    static uint32_t *prev, *po, *pa;
    static size_t prevn;
    static SDL_Texture *ptex;
    static int pbw, pL;
    int y0 = 0, y1 = L;
    if (!hd_stale && prev && prevn >= nb && pbw == bw && pL == L && po == o && pa == a && ptex == d->tex2) {
        while (y0 < L && !memcmp(prev + (size_t)y0 * bw, a + (size_t)y0 * bw, (size_t)bw * 4)) y0++;
        if (y0 == L) return 1;                     /* the same picture */
        while (y1 > y0 && !memcmp(prev + (size_t)(y1 - 1) * bw, a + (size_t)(y1 - 1) * bw, (size_t)bw * 4)) y1--;
        y0 = y0 - 4 < 0 ? 0 : y0 - 4;              /* a row's output reads four rows around it */
        y1 = y1 + 4 > L ? L : y1 + 4;
    }
    if (prevn < nb) { free(prev); prev = malloc(nb * 4); prevn = prev ? nb : 0; }
    if (prev) memcpy(prev, a, nb * 4);
    hd_stale = 0;
    pbw = bw; pL = L; po = o; pa = a; ptex = d->tex2;
    hd_scale(a, bw, L, o, a + nb, y0, y1);
    SDL_SetTextureScaleMode(d->tex2, SDL_ScaleModeLinear);
    SDL_Rect r = { 0, y0 * 4, W, (y1 - y0) * 4 };
    SDL_UpdateTexture(d->tex2, &r, o + (size_t)y0 * 4 * W, W * 4);
    return 1;
}

/* ULTRA: the picture as hd_make takes it, then all is up to the graphics card
 * (gpu.h), which draws at the window's own pixels. How much of it is done
 * follows the time it takes: all; all but the last pass at most four times
 * the picture's size; the contours only; at last not at all, and HD draws
 * from then on. Until that, a bigger or smaller window tries it all again */
#ifdef _WIN32
#define ULTRA_MS 11.0                    /* more than this a frame, for ULTRA_N of them in the mean: too slow */
#define ULTRA_N 40

static int ultra_ready(disp_t *d)
{
    if (d->gpu) return 1;
    if (d->gpu_no || !d->ren) return 0;
    Uint32 t0 = SDL_GetTicks();
    void *dev = SDL_RenderGetD3D11Device(d->ren);
    if (dev) {
        SDL_RenderFlush(d->ren);
        d->gpu = gpu_open(dev);
    }
    if (!d->gpu) d->gpu_no = 1;
    d->gpu_level = 0;
    if (getenv("AMI68X_GPULOG")) fprintf(stderr, "[gpu] ultra: %s, %u ms\n", d->gpu ? "ready" : "not possible", (unsigned)(SDL_GetTicks() - t0));
    return d->gpu != NULL;
}

static void ultra_close(disp_t *d)
{
    gpu_close(d->gpu);
    d->gpu = NULL;
}

/* 1: drawn, at to in the window */
static int ultra_draw(disp_t *d, const uint32_t *rgb, int w, SDL_Rect sr, SDL_Rect to)
{
    static int bw, L;
    static disp_t *of;
    if (!ultra_ready(d)) return 0;
    uint32_t *a = NULL;
    if (rgb) {
        int rpl = d->rpl, lores = !(sr.x & 1) && sr.w >= 2;
        L = sr.h / rpl;
        if (L < 1) L = 1;
        for (int l = 0; l < L && lores; l++) {
            const uint32_t *row = rgb + (size_t)(sr.y + l * rpl) * w + sr.x;
            for (int x = 0; x + 1 < sr.w; x += 2) if (row[x] != row[x + 1]) { lores = 0; break; }
        }
        bw = lores ? sr.w / 2 : sr.w;
        a = buf_get(&d->buf2, &d->buf2n, (size_t)bw * L);
        if (!a) return 0;
        for (int l = 0; l < L; l++) {
            const uint32_t *row = rgb + (size_t)(sr.y + l * rpl) * w + sr.x;
            uint32_t *t = a + (size_t)l * bw;
            if (lores) for (int x = 0; x < bw; x++) t[x] = row[2 * x];
            else memcpy(t, row, (size_t)bw * 4);
        }
        of = d;
    } else if (of != d) return 0;
    int force = 0, lv;
    const char *e = getenv("AMI68X_ULTRA");      /* tests: 1 to 3, always that level */
    if (e && *e >= '1' && *e <= '3') force = *e - '0';
    double most = ULTRA_MS;
    if ((e = getenv("AMI68X_ULTRAMS")) && *e) most = atof(e);    /* tests: as if the card were slow */
    if (!d->gpu_level || d->gpu_ow != to.w || d->gpu_oh != to.h) {
        d->gpu_level = GPU_ALL;
        d->gpu_ow = to.w; d->gpu_oh = to.h;
        d->gpu_n = 0; d->gpu_ms = 0;
    }
    for (double ms; (ms = gpu_time(d->gpu, &lv)) >= 0; ) {
        if (lv != d->gpu_level || ms == 0) continue;
        d->gpu_ms += ms;
        if (++d->gpu_n < ULTRA_N) continue;
        double mean = d->gpu_ms / d->gpu_n;
        if (getenv("AMI68X_GPULOG")) fprintf(stderr, "[gpu] ultra: level %d, %dx%d to %dx%d, %.2f ms\n", lv, bw, L, to.w, to.h, mean);
        d->gpu_n = 0; d->gpu_ms = 0;
        if (mean <= most || force) continue;
        if (d->gpu_level > GPU_CONTOURS) d->gpu_level--;
        else { ultra_close(d); d->gpu_no = 1; return 0; }
    }
    if (force) d->gpu_level = force;
    return gpu_draw(d->gpu, a, bw, L, to.x, to.y, to.w, to.h, d->gpu_level);
}
#else
static int  ultra_ready(disp_t *d) { (void)d; return 0; }
static void ultra_close(disp_t *d) { (void)d; }
static int  ultra_draw(disp_t *d, const uint32_t *rgb, int w, SDL_Rect sr, SDL_Rect to) { (void)d; (void)rgb; (void)w; (void)sr; (void)to; return 0; }
#endif

int disp_filter_ready(disp_t *d, int filter) { return d && (filter != DISP_ULTRA || ultra_ready(d)); }

void disp_filter_less(disp_t *d)
{
    if (!d || d->filter != DISP_ULTRA || !d->gpu || d->gpu_level <= GPU_CONTOURS) return;
    d->gpu_level--;
    d->gpu_n = 0; d->gpu_ms = 0;
    if (getenv("AMI68X_GPULOG")) fprintf(stderr, "[gpu] ultra: late, level %d\n", d->gpu_level);
}

/* the graphics card was lost and SDL has made its device again (a new driver,
 * a computer woken up): the textures are empty and must be made again */
static void textures_lost(disp_t *d)
{
    SDL_Texture **t[] = { &d->tex, &d->tex2, &d->tex3, &d->font };
    for (int i = 0; i < 4; i++) if (*t[i]) { SDL_DestroyTexture(*t[i]); *t[i] = NULL; }
    for (int i = 0; i < 8; i++) if (d->ui_tex[i]) { SDL_DestroyTexture(d->ui_tex[i]); d->ui_tex[i] = NULL; }
    d->lost = lost_n;
    ultra_close(d);
    hd_stale = 1;
}

int disp_present_rgb(disp_t *d, const uint32_t *rgb, int w, int h)
{
    if (!d) return 1;
    if (d->ren) {                                /* disp_vsync: a texture, scaled into the window */
        if (d->lost != lost_n) textures_lost(d);
        int filter = d->filter;
        if (filter == DISP_ULTRA && !ultra_ready(d)) filter = DISP_HD;
        if (filter != DISP_HD) hd_stale = 1;
        if (!d->tex || d->tw != w || d->th != h) {
            if (d->tex) SDL_DestroyTexture(d->tex);
            d->tex = SDL_CreateTexture(d->ren, SDL_PIXELFORMAT_RGB888, SDL_TEXTUREACCESS_STREAMING, w, h);
            d->tw = w; d->th = h;
        }
        if (rgb && d->tex && filter != DISP_ULTRA) SDL_UpdateTexture(d->tex, NULL, rgb, w * 4);
        /* the part shown: the crop of disp_video, else all */
        SDL_Rect sr = { 0, 0, w, h };
        if (d->crop.w > 0 && d->crop.h > 0) {
            int x0 = d->crop.x < 0 ? 0 : d->crop.x, y0 = d->crop.y < 0 ? 0 : d->crop.y;
            int x1 = d->crop.x + d->crop.w > w ? w : d->crop.x + d->crop.w;
            int y1 = d->crop.y + d->crop.h > h ? h : d->crop.y + d->crop.h;
            if (x1 - x0 >= 16 && y1 - y0 >= 16) { sr.x = x0; sr.y = y0; sr.w = x1 - x0; sr.h = y1 - y0; }
        }
        /* below the toolbar: with its proportions, black bars around, or stretched over it all */
        int ww, wh, ow, oh;
        SDL_GetWindowSize(d->win, &ww, &wh);
        if (SDL_GetRendererOutputSize(d->ren, &ow, &oh) || ww <= 0 || wh <= 0) { ow = ww; oh = wh; }
        double k = ww > 0 ? (double)ow / ww : 1;
        int th = tb_height(d, ww), ah = wh - th;
        if (ah < 1) ah = 1;
        if (d->fit) { d->dst.x = 0; d->dst.y = th; d->dst.w = ww; d->dst.h = ah; }
        else {
            double sc = (double)ww / sr.w < (double)ah / sr.h ? (double)ww / sr.w : (double)ah / sr.h;
            int dw = (int)(sr.w * sc + 0.5), dh = (int)(sr.h * sc + 0.5);
            d->dst.x = (ww - dw) / 2; d->dst.y = th + (ah - dh) / 2; d->dst.w = dw; d->dst.h = dh;
        }
        d->src = sr;
        SDL_Rect to = { (int)(d->dst.x * k + 0.5), (int)(d->dst.y * k + 0.5), (int)(d->dst.w * k + 0.5), (int)(d->dst.h * k + 0.5) };
        if (!d->maxtex) {
            SDL_RendererInfo ri;
            d->maxtex = !SDL_GetRendererInfo(d->ren, &ri) && ri.max_texture_width > 0 ? ri.max_texture_width : 4096;
            if (ri.max_texture_height > 0 && ri.max_texture_height < d->maxtex) d->maxtex = ri.max_texture_height;
        }
        /* the filter: what goes into the window, the picture or tex2 */
        SDL_Texture *t = d->tex;
        const SDL_Rect *from = &sr;
        SDL_SetRenderDrawColor(d->ren, 0, 0, 0, 255);
        if (filter == DISP_ULTRA) {
            SDL_RenderClear(d->ren);
            SDL_RenderFillRect(d->ren, &to);                 /* (with a drawing the window becomes the target) */
            SDL_RenderFlush(d->ren);
            if (ultra_draw(d, rgb, w, sr, to)) t = NULL;
            else {                                           /* this frame soft; HD from the next, if the card gave up */
                filter = DISP_SOFT;
                if (rgb && d->tex) SDL_UpdateTexture(d->tex, NULL, rgb, w * 4);
            }
        }
        if (t) {
            int made = 0;
            if (filter == DISP_SHARP) made = sharp_draw(d, sr, to);
            else if (filter == DISP_CRT || filter == DISP_SMOOTH || filter == DISP_SUPER || filter == DISP_HD) {
                made = !rgb && d->tex2 && !d->t2target;              /* the same frame again: as made last time */
                if (rgb) made = filter == DISP_CRT ? crt_make(d, rgb, w, sr, to.h)
                              : filter == DISP_SMOOTH ? smooth_make(d, rgb, w, sr)
                              : filter == DISP_HD ? hd_make(d, rgb, w, sr) : super_make(d, rgb, w, sr);
            }
            if (made) { t = d->tex2; from = NULL; }
            else if (filter != DISP_SHARP) SDL_SetTextureScaleMode(d->tex, SDL_ScaleModeLinear);   /* sharp: nearest */
            if (made && filter == DISP_SUPER) {                   /* then as sharp */
                SDL_Rect all = { 0, 0, d->t2w, d->t2h };
                SDL_Texture *up = sharp_up(d, d->tex2, all, to, &d->tex3, &d->t3w, &d->t3h);
                if (up) t = up;
            }
        }
        if (t) {
            SDL_SetRenderDrawColor(d->ren, 0, 0, 0, 255);
            SDL_RenderClear(d->ren);
            SDL_RenderCopy(d->ren, t, from, &to);
        }
        if (th) tb_draw(d, ww, wh, th, k);
        if (d->ui) d->ui(d, ow, oh, (int)(th * k + 0.5), d->ui_ud);
        if (*d->shot) shot_save(d, ow, oh);
        SDL_RenderPresent(d->ren);
        return 1;
    }
    if (d->overlay == 1) { SDL_ShowWindow(d->win); d->overlay = 2; }
    SDL_Surface *s = SDL_GetWindowSurface(d->win);
    if (!s) return 1;
    int fits = surface_fits(d, s, w, h);
    put_picture(s, NULL, NULL, rgb, w, h, d->overlay && disp_overlay_keyed());
    SDL_UpdateWindowSurface(d->win);
    return fits;
}

/* the window draws with a renderer that waits for the vertical blank: no
 * tearing, and the program can keep time with the display; it can be resized
 * (the picture keeps its proportions, black bars around). 1 = the presents
 * wait for the vertical blank */
static int with_renderer(disp_t *d, Uint32 wait)
{
    if (!d) return 0;
    if (d->ren) return d->vsync;
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");
#ifdef _WIN32
    SDL_SetHint(SDL_HINT_RENDER_DRIVER, "direct3d11");     /* for DISP_ULTRA; without it SDL takes what there is */
#endif
    d->lost = lost_n;
    d->ren = SDL_CreateRenderer(d->win, -1, SDL_RENDERER_ACCELERATED | wait);
    if (!d->ren && wait) d->ren = SDL_CreateRenderer(d->win, -1, wait);
    if (!d->ren) d->ren = SDL_CreateRenderer(d->win, -1, 0);
    if (!d->ren) return 0;
    SDL_RendererInfo ri;
    d->vsync = !SDL_GetRendererInfo(d->ren, &ri) && (ri.flags & SDL_RENDERER_PRESENTVSYNC);
    SDL_SetWindowResizable(d->win, SDL_TRUE);
    return d->vsync;
}

int disp_vsync(disp_t *d) { return with_renderer(d, SDL_RENDERER_PRESENTVSYNC); }
int disp_scaled(disp_t *d) { with_renderer(d, 0); return d && d->ren; }

/* the display's refresh as the host gives it, in whole Hz (0: unknown) */
int disp_refresh(disp_t *d)
{
    SDL_DisplayMode m;
    int di = d ? SDL_GetWindowDisplayIndex(d->win) : 0;
    if (di < 0) di = 0;
    if (d && d->fs == 2 && !SDL_GetWindowDisplayMode(d->win, &m)) return m.refresh_rate;
    return SDL_GetCurrentDisplayMode(di, &m) ? 0 : m.refresh_rate;
}

/* full screen (on) or back to the window. With hz, a display mode at that
 * refresh is taken if the display has one (the desktop's size first, else
 * the largest): a PAL game on a 50 Hz screen. 0 = not possible, 1 = full
 * screen on the desktop as it is, 2 = in a mode at hz */
int disp_fullscreen(disp_t *d, int on, int hz)
{
    if (!d) return 0;
    if (!on) { SDL_SetWindowFullscreen(d->win, 0); d->fs = 0; return 1; }
    int di = SDL_GetWindowDisplayIndex(d->win);
    if (di < 0) di = 0;
    SDL_DisplayMode desk, best, m;
    int found = 0;
    long long bscore = -1;
    if (hz && !SDL_GetDesktopDisplayMode(di, &desk)) {
        int n = SDL_GetNumDisplayModes(di);
        for (int i = 0; i < n; i++) {
            if (SDL_GetDisplayMode(di, i, &m) || m.refresh_rate != hz) continue;
            long long score = (m.w == desk.w && m.h == desk.h) ? 1LL << 40 : (long long)m.w * m.h;
            if (score > bscore) { best = m; bscore = score; found = 1; }
        }
        if (found && desk.refresh_rate == hz && best.w == desk.w && best.h == desk.h) found = 0;   /* the desktop already is */
    }
    if (found && !SDL_SetWindowDisplayMode(d->win, &best) && !SDL_SetWindowFullscreen(d->win, SDL_WINDOW_FULLSCREEN)) {
        d->fs = 2;
        return 2;
    }
    if (SDL_SetWindowFullscreen(d->win, SDL_WINDOW_FULLSCREEN_DESKTOP)) return 0;
    d->fs = 1;
    return 1;
}

int disp_is_fullscreen(disp_t *d) { return d ? d->fs : 0; }

static disp_t *from_id(uint32_t id)
{
    SDL_Window *w = SDL_GetWindowFromID(id);
    return w ? SDL_GetWindowData(w, "ami68x") : NULL;
}

/* SDL scancode -> Amiga raw key code (US layout positions) */
static int rawkey(SDL_Scancode sc)
{
    if (sc >= SDL_SCANCODE_A && sc <= SDL_SCANCODE_Z) {
        static const uint8_t letters[26] = {
            0x20, 0x35, 0x33, 0x22, 0x12, 0x23, 0x24, 0x25, 0x17, 0x26, 0x27, 0x28, 0x37,
            0x36, 0x18, 0x19, 0x10, 0x13, 0x21, 0x14, 0x16, 0x34, 0x11, 0x32, 0x15, 0x31 };
        return letters[sc - SDL_SCANCODE_A];
    }
    if (sc >= SDL_SCANCODE_1 && sc <= SDL_SCANCODE_9) return 0x01 + (sc - SDL_SCANCODE_1);
    if (sc >= SDL_SCANCODE_F1 && sc <= SDL_SCANCODE_F10) return 0x50 + (sc - SDL_SCANCODE_F1);
    switch (sc) {
    case SDL_SCANCODE_0: return 0x0A;
    case SDL_SCANCODE_GRAVE: return 0x00;
    case SDL_SCANCODE_MINUS: return 0x0B;
    case SDL_SCANCODE_EQUALS: return 0x0C;
    case SDL_SCANCODE_BACKSLASH: return 0x0D;
    case SDL_SCANCODE_LEFTBRACKET: return 0x1A;
    case SDL_SCANCODE_RIGHTBRACKET: return 0x1B;
    case SDL_SCANCODE_SEMICOLON: return 0x29;
    case SDL_SCANCODE_APOSTROPHE: return 0x2A;
    case SDL_SCANCODE_NONUSBACKSLASH: return 0x30;
    case SDL_SCANCODE_COMMA: return 0x38;
    case SDL_SCANCODE_PERIOD: return 0x39;
    case SDL_SCANCODE_SLASH: return 0x3A;
    case SDL_SCANCODE_SPACE: return 0x40;
    case SDL_SCANCODE_BACKSPACE: return 0x41;
    case SDL_SCANCODE_TAB: return 0x42;
    case SDL_SCANCODE_KP_ENTER: return 0x43;
    case SDL_SCANCODE_RETURN: return 0x44;
    case SDL_SCANCODE_ESCAPE: return 0x45;
    case SDL_SCANCODE_DELETE: return 0x46;
    case SDL_SCANCODE_KP_MINUS: return 0x4A;
    case SDL_SCANCODE_UP: return 0x4C;
    case SDL_SCANCODE_DOWN: return 0x4D;
    case SDL_SCANCODE_RIGHT: return 0x4E;
    case SDL_SCANCODE_LEFT: return 0x4F;
    case SDL_SCANCODE_HELP: case SDL_SCANCODE_F11: return 0x5F;
    case SDL_SCANCODE_KP_0: return 0x0F;
    case SDL_SCANCODE_KP_1: return 0x1D;
    case SDL_SCANCODE_KP_2: return 0x1E;
    case SDL_SCANCODE_KP_3: return 0x1F;
    case SDL_SCANCODE_KP_4: return 0x2D;
    case SDL_SCANCODE_KP_5: return 0x2E;
    case SDL_SCANCODE_KP_6: return 0x2F;
    case SDL_SCANCODE_KP_7: return 0x3D;
    case SDL_SCANCODE_KP_8: return 0x3E;
    case SDL_SCANCODE_KP_9: return 0x3F;
    case SDL_SCANCODE_KP_PERIOD: return 0x3C;
    case SDL_SCANCODE_KP_DIVIDE: return 0x5C;
    case SDL_SCANCODE_KP_MULTIPLY: return 0x5D;
    case SDL_SCANCODE_KP_PLUS: return 0x5E;
    case SDL_SCANCODE_LSHIFT: return 0x60;
    case SDL_SCANCODE_RSHIFT: return 0x61;
    case SDL_SCANCODE_CAPSLOCK: return 0x62;
    case SDL_SCANCODE_LCTRL: case SDL_SCANCODE_RCTRL: return 0x63;
    case SDL_SCANCODE_LALT: return 0x64;
    case SDL_SCANCODE_RALT: return 0x65;
    case SDL_SCANCODE_LGUI: return 0x66;
    case SDL_SCANCODE_RGUI: return 0x67;
    default: return -1;
    }
}

static int qualifier(void)
{
    SDL_Keymod m = SDL_GetModState();
    Uint32 b = SDL_GetMouseState(NULL, NULL);
    int q = 0;
    if (m & KMOD_LSHIFT) q |= 0x0001;
    if (m & KMOD_RSHIFT) q |= 0x0002;
    if (m & KMOD_CAPS) q |= 0x0004;
    if (m & KMOD_CTRL) q |= 0x0008;
    if (m & KMOD_LALT) q |= 0x0010;
    if (m & KMOD_RALT) q |= 0x0020;
    if (m & KMOD_LGUI) q |= 0x0040;
    if (m & KMOD_RGUI) q |= 0x0080;
    if (b & SDL_BUTTON_MMASK) q |= 0x1000;
    if (b & SDL_BUTTON_RMASK) q |= 0x2000;
    if (b & SDL_BUTTON_LMASK) q |= 0x4000;
    return q;
}

static int win_w(disp_t *d)
{
    int ww, wh;
    SDL_GetWindowSize(d->win, &ww, &wh);
    return ww;
}

/* a point of a window of disp_vsync, in the picture's pixels */
static void to_picture(disp_t *d, int wx, int wy, int *x, int *y)
{
    if (d->dst.w <= 0 || d->dst.h <= 0 || d->src.w <= 0 || d->src.h <= 0) { *x = wx; *y = wy; return; }
    *x = d->src.x + (int)floor((double)(wx - d->dst.x) * d->src.w / d->dst.w);
    *y = d->src.y + (int)floor((double)(wy - d->dst.y) * d->src.h / d->dst.h);
}

int disp_poll(disp_event_t *ev, int timeout_ms)
{
    SDL_Event e;
    memset(ev, 0, sizeof *ev);
    ev->rawkey = ev->vanilla = -1;
    if (!ok) return 0;
    int got = timeout_ms > 0 ? SDL_WaitEventTimeout(&e, timeout_ms) : SDL_PollEvent(&e);
    while (got) {
        ev->qual = qualifier();
        ev->age_ms = SDL_GetTicks() - e.common.timestamp;   /* the program may have been busy */
        if (ev->age_ms > 10000) ev->age_ms = 0;
        switch (e.type) {
        case SDL_RENDER_DEVICE_RESET: lost_n++; break;
        case SDL_WINDOWEVENT:
            ev->d = from_id(e.window.windowID);
            switch (e.window.event) {
            case SDL_WINDOWEVENT_CLOSE: ev->type = DE_CLOSE; return 1;
            case SDL_WINDOWEVENT_FOCUS_GAINED: ev->type = DE_FOCUS; ev->gained = 1; return 1;
            case SDL_WINDOWEVENT_FOCUS_LOST: ev->type = DE_FOCUS; ev->gained = 0; return 1;
            case SDL_WINDOWEVENT_EXPOSED: ev->type = DE_EXPOSE; return 1;
            case SDL_WINDOWEVENT_LEAVE: if (ev->d) ev->d->tb_hot = -1; break;
            case SDL_WINDOWEVENT_SIZE_CHANGED:
                /* a window only ami68x sizes: this is the echo of an earlier
                   disp_resize, maybe already overtaken by a newer one; it only
                   needs drawing at its new size */
                if (ev->d && !ev->d->resizable) { ev->type = DE_EXPOSE; return 1; }
                ev->type = DE_RESIZE;
                ev->w = apx(e.window.data1); ev->h = apx(e.window.data2);
                if (ev->d) { ev->d->w = ev->w; ev->d->h = ev->h; }
                return 1;
            }
            break;
        case SDL_MOUSEMOTION:
            ev->type = DE_MOTION; ev->d = from_id(e.motion.windowID);
            ev->x = apx(e.motion.x); ev->y = apx(e.motion.y);
            ev->dx = (int)(e.motion.xrel / g_disp_scale); ev->dy = (int)(e.motion.yrel / g_disp_scale);
            if (ev->d && ev->d->ui) {                  /* a panel is open: all is for it */
                double k = win_k(ev->d);
                ev->x = (int)(e.motion.x * k); ev->y = (int)(e.motion.y * k);
                return 1;
            }
            if (ev->d && ev->d->ren) {
                disp_t *d = ev->d;
                if (!SDL_GetRelativeMouseMode() && e.motion.y < tb_height(d, win_w(d))) {
                    d->tb_hot = tb_hit(d, e.motion.x, e.motion.y);      /* over the toolbar: not the program's */
                    break;
                }
                d->tb_hot = -1;
                to_picture(d, e.motion.x, e.motion.y, &ev->x, &ev->y);
                if (d->dst.w > 0 && d->dst.h > 0 && d->src.w > 0) {   /* the movement in the picture's pixels */
                    d->rx += (float)e.motion.xrel * d->src.w / d->dst.w;
                    d->ry += (float)e.motion.yrel * d->src.h / d->dst.h;
                    ev->dx = (int)d->rx; ev->dy = (int)d->ry;
                    d->rx -= (float)ev->dx; d->ry -= (float)ev->dy;
                }
            }
            ev->qual &= ~0x7000;                       /* the buttons as they were when it moved, not now */
            if (e.motion.state & SDL_BUTTON_MMASK) ev->qual |= 0x1000;
            if (e.motion.state & SDL_BUTTON_RMASK) ev->qual |= 0x2000;
            if (e.motion.state & SDL_BUTTON_LMASK) ev->qual |= 0x4000;
            return 1;
        case SDL_MOUSEBUTTONDOWN: case SDL_MOUSEBUTTONUP:
            ev->type = DE_BUTTON; ev->d = from_id(e.button.windowID);
            ev->x = apx(e.button.x); ev->y = apx(e.button.y);
            if (ev->d && ev->d->ui) {
                double k = win_k(ev->d);
                ev->x = (int)(e.button.x * k); ev->y = (int)(e.button.y * k);
                ev->button = e.button.button == SDL_BUTTON_LEFT ? 1 : e.button.button == SDL_BUTTON_MIDDLE ? 2 : 3;
                ev->down = e.type == SDL_MOUSEBUTTONDOWN;
                return 1;
            }
            if (ev->d && ev->d->ren && ev->d->tb_n && !SDL_GetRelativeMouseMode()) {
                disp_t *d = ev->d;
                int in_bar = e.button.y < tb_height(d, win_w(d));
                if (e.type == SDL_MOUSEBUTTONDOWN && in_bar) {   /* a button of the toolbar: not the program's */
                    if (e.button.button == SDL_BUTTON_LEFT) d->tb_down = d->tb_hot = tb_hit(d, e.button.x, e.button.y);
                    break;
                }
                if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT && d->tb_down >= 0) {
                    int hit = in_bar ? tb_hit(d, e.button.x, e.button.y) : -1, was = d->tb_down;
                    d->tb_down = -1;
                    if (hit != was) break;
                    ev->type = DE_TOOL;
                    ev->button = hit;
                    return 1;
                }
                if (in_bar) break;
            }
            if (ev->d && ev->d->ren) to_picture(ev->d, e.button.x, e.button.y, &ev->x, &ev->y);
            ev->button = e.button.button == SDL_BUTTON_LEFT ? 1 : e.button.button == SDL_BUTTON_MIDDLE ? 2 : 3;
            ev->down = e.type == SDL_MOUSEBUTTONDOWN;
            return 1;
        case SDL_KEYDOWN: case SDL_KEYUP:
            ev->type = DE_KEY; ev->d = from_id(e.key.windowID);
            /* a window of disp_vsync: F11 takes or frees the mouse (with
             * Shift the program may do something else: button is 1) */
            if (ev->d && ev->d->ren && e.key.keysym.sym == SDLK_F11) {
                if (e.type == SDL_KEYUP || e.key.repeat) break;
                ev->type = DE_GRAB;
                ev->button = (e.key.keysym.mod & KMOD_SHIFT) != 0;
                return 1;
            }
            /* a window of disp_vsync (a game): the Menu key held is the right
             * mouse button held, for a laptop's touchpad (The Settlers: the
             * right button on a flag, then the left one) */
            if (ev->d && ev->d->ren && e.key.keysym.scancode == SDL_SCANCODE_APPLICATION) {
                if (e.key.repeat || ev->d->ui) break;
                int mx, my;
                SDL_GetMouseState(&mx, &my);
                ev->type = DE_BUTTON;
                to_picture(ev->d, mx, my, &ev->x, &ev->y);
                ev->button = 3;
                ev->down = e.type == SDL_KEYDOWN;
                return 1;
            }
            /* a window of disp_vsync: F12 or Alt+Return, full screen or back */
            if (ev->d && ev->d->ren && (e.key.keysym.sym == SDLK_F12 ||
                                        (e.key.keysym.sym == SDLK_RETURN && (e.key.keysym.mod & KMOD_ALT)))) {
                if (e.type == SDL_KEYUP || e.key.repeat) break;
                ev->type = DE_FULLSCREEN;
                ev->button = e.key.keysym.sym == SDLK_F12 && (e.key.keysym.mod & KMOD_SHIFT);   /* Shift+F12, as Shift+F11 */
                return 1;
            }
            ev->down = e.type == SDL_KEYDOWN;
            ev->rawkey = rawkey(e.key.keysym.scancode);
            if (e.key.keysym.sym >= 32 && e.key.keysym.sym < 127) ev->key = (int)e.key.keysym.sym;
            if (e.key.repeat) ev->qual |= 0x0200;
            switch (e.key.keysym.sym) {
            case SDLK_RETURN: case SDLK_KP_ENTER: ev->vanilla = 13; break;
            case SDLK_ESCAPE: ev->vanilla = 27; break;
            case SDLK_BACKSPACE: ev->vanilla = 8; break;
            case SDLK_TAB: ev->vanilla = 9; break;
            case SDLK_DELETE: ev->vanilla = 127; break;
            default:
                /* Ctrl+letter has no text event: deliver the control code */
                if ((SDL_GetModState() & KMOD_CTRL) && e.key.keysym.sym >= 'a' && e.key.keysym.sym <= 'z')
                    ev->vanilla = e.key.keysym.sym - 'a' + 1;
            }
            return 1;
        case SDL_TEXTINPUT: {
            ev->type = DE_TEXT; ev->d = from_id(e.text.windowID);
            /* UTF-8 -> ISO-8859-1 */
            size_t o = 0;
            for (const unsigned char *p = (const unsigned char *)e.text.text; *p && o < sizeof ev->text - 1; p++) {
                if (*p < 0x80) ev->text[o++] = (char)*p;
                else if ((*p & 0xE0) == 0xC0 && p[1]) { unsigned cp = ((*p & 0x1Fu) << 6) | (p[1] & 0x3Fu); p++; ev->text[o++] = cp < 256 ? (char)cp : '?'; }
                else { while (p[1] && (p[1] & 0xC0) == 0x80) p++; ev->text[o++] = '?'; }
            }
            ev->text[o] = 0;
            return 1;
        }
        case SDL_QUIT:
            break;
        }
        got = SDL_PollEvent(&e);
    }
    return 0;
}

void disp_desktop_size(int *w, int *h)
{
    SDL_DisplayMode m = { 0 };
    SDL_Rect r;
    const char *e = getenv("AMI68X_DESKTOP");           /* for the tests: a desktop of so many host pixels */
    *w = 640; *h = 480;
    if (e && sscanf(e, "%dx%d", &m.w, &m.h) == 2) {}
    else if (!ok || SDL_GetDesktopDisplayMode(0, &m)) return;
    else if (own_pixels && !SDL_GetDisplayBounds(0, &r)) { m.w = r.w; m.h = r.h; }   /* in the windows' pixels */
    if (m.w <= 0 || m.h <= 0) return;
    *w = apx(m.w);
    *h = apx(m.h);
}

int disp_message_box(const char *title, const char *text, const char **buttons, int n)
{
    if (!disp_init()) return -1;
    char t[256], x[2048], b[8][128];
    SDL_MessageBoxButtonData bd[8];
    if (n > 8) n = 8;
    latin1_to_utf8(title, t, sizeof t);
    latin1_to_utf8(text, x, sizeof x);
    for (int i = 0; i < n; i++) {
        latin1_to_utf8(buttons[i], b[i], sizeof b[i]);
        bd[i].flags = i == 0 ? SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT :
                      i == n - 1 ? SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT : 0;
        bd[i].buttonid = i;
        bd[i].text = b[i];
    }
    SDL_MessageBoxData md = { SDL_MESSAGEBOX_INFORMATION, NULL, t, x, n, bd, NULL };
    int hit = -1;
    if (SDL_ShowMessageBox(&md, &hit) != 0) return -1;
    return hit;
}

/* the keyboard as a joystick, as it is now: only while one of the windows
 * has the keyboard */
int disp_keys_joy(void)
{
    if (!ok || !SDL_GetKeyboardFocus()) return 0;
    const Uint8 *k = SDL_GetKeyboardState(NULL);
    int b = 0;
    if (k[SDL_SCANCODE_RIGHT]) b |= DJ_RIGHT;
    if (k[SDL_SCANCODE_LEFT]) b |= DJ_LEFT;
    if (k[SDL_SCANCODE_DOWN]) b |= DJ_DOWN;
    if (k[SDL_SCANCODE_UP]) b |= DJ_UP;
    if (k[SDL_SCANCODE_LCTRL] || k[SDL_SCANCODE_RCTRL]) b |= DJ_FIRE;
    if (k[SDL_SCANCODE_RALT]) b |= DJ_FIRE2;
    return b;
}

/* the keyboard as it is now, by Amiga raw key codes (lowlevel.library) */
int disp_rawkey_down(int raw)
{
    if (!ok || raw < 0) return 0;
    int n;
    const Uint8 *k = SDL_GetKeyboardState(&n);
    for (int sc = 0; sc < n; sc++) if (k[sc] && rawkey((SDL_Scancode)sc) == raw) return 1;
    return 0;
}

int disp_key_now(int *qual)
{
    *qual = 0;
    if (!ok) return -1;
    *qual = qualifier() & 0xFF;
    int n;
    const Uint8 *k = SDL_GetKeyboardState(&n);
    for (int sc = 0; sc < n; sc++) {
        int r = k[sc] ? rawkey((SDL_Scancode)sc) : -1;
        if (r >= 0 && (r < 0x60 || r > 0x67)) return r;
    }
    return -1;
}

/* the first game controller (or joystick) plugged in: DJ_* bits */
int disp_joy(void)
{
    static int inited;
    static SDL_GameController *gc;
    static SDL_Joystick *js;
    if (!ok) return 0;
    if (!inited) { inited = 1; SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER | SDL_INIT_JOYSTICK); }
    if (gc && !SDL_GameControllerGetAttached(gc)) { SDL_GameControllerClose(gc); gc = NULL; }
    if (js && !SDL_JoystickGetAttached(js)) { SDL_JoystickClose(js); js = NULL; }
    if (!gc && !js) {
        int n = SDL_NumJoysticks();
        for (int i = 0; i < n && !gc && !js; i++) {
            if (SDL_IsGameController(i)) gc = SDL_GameControllerOpen(i);
            else js = SDL_JoystickOpen(i);
        }
        if (!gc && !js) return 0;
    }
    int b = 0;
    const int dead = 16000;
    if (gc) {
        int x = SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_LEFTX), y = SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_LEFTY);
        if (x > dead || SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_RIGHT)) b |= DJ_RIGHT;
        if (x < -dead || SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_LEFT)) b |= DJ_LEFT;
        if (y > dead || SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_DOWN)) b |= DJ_DOWN;
        if (y < -dead || SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_UP)) b |= DJ_UP;
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_A)) b |= DJ_FIRE;
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_B)) b |= DJ_FIRE2;
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_START)) b |= DJ_PLAY;
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_X)) b |= DJ_YELLOW;
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_Y)) b |= DJ_GREEN;
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER)) b |= DJ_FWD;
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_LEFTSHOULDER)) b |= DJ_REV;
        b |= DJ_PAD;
    } else {
        int x = SDL_JoystickNumAxes(js) > 0 ? SDL_JoystickGetAxis(js, 0) : 0, y = SDL_JoystickNumAxes(js) > 1 ? SDL_JoystickGetAxis(js, 1) : 0;
        int hat = SDL_JoystickNumHats(js) > 0 ? SDL_JoystickGetHat(js, 0) : 0;
        if (x > dead || (hat & SDL_HAT_RIGHT)) b |= DJ_RIGHT;
        if (x < -dead || (hat & SDL_HAT_LEFT)) b |= DJ_LEFT;
        if (y > dead || (hat & SDL_HAT_DOWN)) b |= DJ_DOWN;
        if (y < -dead || (hat & SDL_HAT_UP)) b |= DJ_UP;
        if (SDL_JoystickNumButtons(js) > 0 && SDL_JoystickGetButton(js, 0)) b |= DJ_FIRE;
        if (SDL_JoystickNumButtons(js) > 1 && SDL_JoystickGetButton(js, 1)) b |= DJ_FIRE2;
        static const int more[5] = { DJ_YELLOW, DJ_GREEN, DJ_REV, DJ_FWD, DJ_PLAY };   /* buttons 2-6 */
        int nb = SDL_JoystickNumButtons(js);
        for (int i = 0; i < 5 && i + 2 < nb; i++) if (SDL_JoystickGetButton(js, i + 2)) b |= more[i];
        if (nb >= 4) b |= DJ_PAD;
    }
    return b;
}

int disp_save_bmp(const char *path, const uint8_t *pix, int w, int h, const uint32_t *pal)
{
    SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_XRGB8888);
    if (!s) return 0;
    for (int y = 0; y < h; y++) {
        uint32_t *row = (uint32_t *)((uint8_t *)s->pixels + (size_t)y * s->pitch);
        for (int x = 0; x < w; x++) row[x] = pal[pix[(size_t)y * w + x]] & 0xFFFFFF;
    }
    int r = SDL_SaveBMP(s, path) == 0;
    SDL_FreeSurface(s);
    return r;
}

int disp_save_bmp_rgb(const char *path, const uint32_t *rgb, int w, int h)
{
    SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_XRGB8888);
    if (!s) return 0;
    for (int y = 0; y < h; y++)
        memcpy((uint8_t *)s->pixels + (size_t)y * s->pitch, rgb + (size_t)y * w, (size_t)w * 4);
    int r = SDL_SaveBMP(s, path) == 0;
    SDL_FreeSurface(s);
    return r;
}

int disp_save_window(disp_t *d, const char *path)
{
    SDL_Surface *s = d && !d->ren ? SDL_GetWindowSurface(d->win) : NULL;
    return s && SDL_SaveBMP(s, path) == 0;
}

void disp_beep(void) { fputc('\a', stderr); }
