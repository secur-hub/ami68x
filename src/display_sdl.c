/* SDL2 implementation of the host display (see display.h).
 *
 * Each Amiga window (or custom screen) is a native window. Its contents are
 * an 8-bit pen buffer drawn by graphics.library; presenting converts pens
 * through the screen palette and scales by g_disp_scale into the window
 * surface. Only SDL's surface API is used, so it also runs with the
 * "dummy" video driver (headless tests). */
#include "display.h"
#include "util.h"
#include <SDL2/SDL.h>
#ifdef _WIN32
#include <SDL2/SDL_syswm.h>
#include <windows.h>
#endif
#include <stdlib.h>
#include <math.h>
#include <string.h>

int g_disp_scale = 2;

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
    int tb_x0[8], tb_x1[8];            /* where they were drawn (window coordinates) */
    char tb_msg[128];                  /* a message at the right, until tb_until (SDL ticks) */
    Uint32 tb_until;
    SDL_Texture *font;
    SDL_Rect dst;                      /* the picture in the window (window coordinates) */
    float rx, ry;                      /* the grabbed mouse: movement not counted yet */
};

extern const uint8_t font8x8[95][8];

/* the toolbar's height for a window ww wide (window coordinates): 0 without
 * one or in full screen; the letters twice as big in a large window */
static int tb_scale(int ww) { return ww >= 1200 ? 2 : 1; }
static int tb_height(disp_t *d, int ww)
{
    if (!d || !d->ren || !d->tb_n || d->fs) return 0;
    return 8 * tb_scale(ww) + 12;
}

/* the button at x (window coordinates), -1 none */
static int tb_hit(disp_t *d, int x)
{
    for (int i = 0; i < d->tb_n; i++) if (x >= d->tb_x0[i] && x < d->tb_x1[i]) return i;
    return -1;
}

/* a line of Latin-1 text at (x, y) in output pixels, letters gs*k big */
static void tb_text(disp_t *d, const char *t, double x, double y, double px, Uint8 r, Uint8 g, Uint8 b)
{
    if (!d->font) {
        SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, 95 * 8, 8, 32, SDL_PIXELFORMAT_ARGB8888);
        if (!s) return;
        for (int c = 0; c < 95; c++)
            for (int row = 0; row < 8; row++)
                for (int col = 0; col < 8; col++)
                    ((uint32_t *)((uint8_t *)s->pixels + row * s->pitch))[c * 8 + col] =
                        (font8x8[c][row] >> (7 - col)) & 1 ? 0xFFFFFFFFu : 0x00FFFFFFu;
        d->font = SDL_CreateTextureFromSurface(d->ren, s);
        SDL_FreeSurface(s);
        if (!d->font) return;
        SDL_SetTextureBlendMode(d->font, SDL_BLENDMODE_BLEND);
    }
    SDL_SetTextureColorMod(d->font, r, g, b);
    for (const unsigned char *p = (const unsigned char *)t; *p; p++, x += px) {
        int c = *p >= 32 && *p < 127 ? *p - 32 : '?' - 32;
        SDL_Rect src = { c * 8, 0, 8, 8 };
        SDL_Rect to = { (int)(x + 0.5), (int)(y + 0.5), (int)(px + 0.5), (int)(px + 0.5) };
        SDL_RenderCopy(d->ren, d->font, &src, &to);
    }
}

/* the bar, th high, across a window ww wide; k output pixels a window pixel */
static void tb_draw(disp_t *d, int ww, int th, double k)
{
    int gs = tb_scale(ww), cw = 8 * gs, x = 4;
    SDL_Rect bar = { 0, 0, (int)(ww * k + 0.5), (int)(th * k + 0.5) };
    SDL_SetRenderDrawColor(d->ren, 0x2A, 0x2D, 0x34, 255);
    SDL_RenderFillRect(d->ren, &bar);
    SDL_Rect line = { 0, (int)((th - 1) * k), bar.w, (int)(k + 0.5) > 0 ? (int)(k + 0.5) : 1 };
    SDL_SetRenderDrawColor(d->ren, 0x10, 0x10, 0x14, 255);
    SDL_RenderFillRect(d->ren, &line);
    for (int i = 0; i < d->tb_n; i++) {
        int len = (int)strlen(d->tb_lab[i]), bw = len * cw + 16;
        d->tb_x0[i] = x; d->tb_x1[i] = x + bw;
        SDL_Rect r = { (int)(x * k + 0.5), (int)(3 * k + 0.5), (int)(bw * k + 0.5), (int)((th - 7) * k + 0.5) };
        int hot = i == d->tb_hot, down = i == d->tb_down && hot;
        SDL_SetRenderDrawColor(d->ren, down ? 0x30 : hot ? 0x5A : 0x44, down ? 0x50 : hot ? 0x62 : 0x48,
                               down ? 0x90 : hot ? 0x70 : 0x52, 255);
        SDL_RenderFillRect(d->ren, &r);
        SDL_SetRenderDrawColor(d->ren, 0x6A, 0x70, 0x7C, 255);
        SDL_RenderDrawRect(d->ren, &r);
        tb_text(d, d->tb_lab[i], (x + 8) * k, (th - 1 - cw) / 2.0 * k, cw * k, 0xF0, 0xF0, 0xF0);
        x += bw + 6;
    }
    if (*d->tb_msg && SDL_TICKS_PASSED(SDL_GetTicks(), d->tb_until)) *d->tb_msg = 0;
    int len = (int)strlen(d->tb_msg), mx = ww - 8 - len * cw;
    if (len && mx >= x + 4) tb_text(d, d->tb_msg, mx * k, (th - 1 - cw) / 2.0 * k, cw * k, 0xFF, 0xD8, 0x60);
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

/* 1 = the window surface has the size of the canvas (or stopped catching up) */
static int surface_fits(disp_t *d, SDL_Surface *s, int w, int h)
{
    if (s->w == w * g_disp_scale && s->h == h * g_disp_scale) { d->stale = 0; return 1; }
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
        SDL_WarpMouseInWindow(d->win, x * g_disp_scale + g_disp_scale / 2, y * g_disp_scale + g_disp_scale / 2);
}

int disp_usable(disp_t *d, int *x, int *y, int *w, int *h)
{
    const char *drv = SDL_GetCurrentVideoDriver();
    if (!d || !drv || !strcmp(drv, "dummy") || !strcmp(drv, "offscreen")) return 0;
    int i = SDL_GetWindowDisplayIndex(d->win);
    SDL_Rect r;
    if (i < 0 || SDL_GetDisplayUsableBounds(i, &r) != 0 || r.w <= 0 || r.h <= 0) return 0;
    int s = g_disp_scale;
    *x = r.x / s; *y = r.y / s; *w = r.w / s; *h = r.h / s;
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

/* the ami68x logo on every window (title bar, taskbar, dock) */
static void set_icon(SDL_Window *win)
{
    static SDL_Surface *icon;
    if (!icon) icon = SDL_CreateRGBSurfaceFrom((void *)app_icon, 48, 48, 32, 48 * 4,
                                               0x00FF0000u, 0x0000FF00u, 0x000000FFu, 0xFF000000u);
    if (icon) SDL_SetWindowIcon(win, icon);
}

disp_t *disp_open(const char *title, int x, int y, int w, int h, int flags)
{
    if (!disp_init()) return NULL;
    char t[512];
    latin1_to_utf8(title ? title : "", t, sizeof t);
    int s = g_disp_scale;
    Uint32 fl = SDL_WINDOW_SHOWN | (flags & DISP_RESIZABLE ? SDL_WINDOW_RESIZABLE : 0) |
                (flags & DISP_BORDERLESS ? SDL_WINDOW_BORDERLESS : 0);
    int px = x >= 0 ? x * s : (int)SDL_WINDOWPOS_UNDEFINED, py = y >= 0 ? y * s : (int)SDL_WINDOWPOS_UNDEFINED;
    SDL_Window *win = SDL_CreateWindow(t, px, py, w * s, h * s, fl);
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
    int s = g_disp_scale;
    SDL_SetHint(SDL_HINT_WINDOW_NO_ACTIVATION_WHEN_SHOWN, "1");
    SDL_Window *win = SDL_CreateWindow("", x * s, y * s, w * s, h * s,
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
    *x = wx / g_disp_scale;
    *y = wy / g_disp_scale;
}

void disp_close(disp_t *d)
{
    if (!d) return;
    if (d->tex) SDL_DestroyTexture(d->tex);
    if (d->font) SDL_DestroyTexture(d->font);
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
    SDL_SetWindowSize(d->win, w * g_disp_scale, h * g_disp_scale + tb_height(d, w * g_disp_scale));
}

void disp_move(disp_t *d, int x, int y) { if (d) SDL_SetWindowPosition(d->win, x * g_disp_scale, y * g_disp_scale); }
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
    int s = g_disp_scale, wx = 0, wy = 0;
    const char *drv = SDL_GetCurrentVideoDriver();
    if (drv && strcmp(drv, "dummy") && strcmp(drv, "offscreen")) {
        SDL_GetGlobalMouseState(gx, gy);
        *gx /= s; *gy /= s;
        return;
    }
    if (d) SDL_GetWindowPosition(d->win, &wx, &wy);
    *gx = wx / s + lx;
    *gy = wy / s + ly;
}

int disp_present(disp_t *d, const uint8_t *pix, int w, int h, const uint32_t *pal)
{
    if (!d) return 1;
    SDL_Surface *s = SDL_GetWindowSurface(d->win);
    if (!s) return 1;
    int fits = surface_fits(d, s, w, h);
    int sc = g_disp_scale;
    SDL_LockSurface(s);
    int sw = s->w, sh = s->h;
    SDL_PixelFormat *f = s->format;
    uint32_t map[256];
    for (int i = 0; i < 256; i++)
        map[i] = SDL_MapRGB(f, (pal[i] >> 16) & 0xFF, (pal[i] >> 8) & 0xFF, pal[i] & 0xFF);
    if (f->BytesPerPixel == 4) {
        for (int y = 0; y < sh; y++) {
            uint32_t *row = (uint32_t *)((uint8_t *)s->pixels + (size_t)y * s->pitch);
            int sy = y / sc;
            if (sy >= h) { memset(row, 0, (size_t)sw * 4); continue; }
            const uint8_t *src = pix + (size_t)sy * w;
            for (int x = 0; x < sw; x++) {
                int sx = x / sc;
                row[x] = sx < w ? map[src[sx]] : 0;
            }
        }
    }
    SDL_UnlockSurface(s);
    SDL_UpdateWindowSurface(d->win);
    return fits;
}

int disp_present_rgb(disp_t *d, const uint32_t *rgb, int w, int h)
{
    if (!d) return 1;
    if (d->ren) {                                /* disp_vsync: a texture, scaled into the window */
        if (!d->tex || d->tw != w || d->th != h) {
            if (d->tex) SDL_DestroyTexture(d->tex);
            d->tex = SDL_CreateTexture(d->ren, SDL_PIXELFORMAT_RGB888, SDL_TEXTUREACCESS_STREAMING, w, h);
            d->tw = w; d->th = h;
        }
        if (rgb && d->tex) SDL_UpdateTexture(d->tex, NULL, rgb, w * 4);
        /* the picture keeps its proportions below the toolbar, black bars around */
        int ww, wh, ow, oh;
        SDL_GetWindowSize(d->win, &ww, &wh);
        if (SDL_GetRendererOutputSize(d->ren, &ow, &oh) || ww <= 0 || wh <= 0) { ow = ww; oh = wh; }
        double k = ww > 0 ? (double)ow / ww : 1;
        int th = tb_height(d, ww), ah = wh - th;
        if (ah < 1) ah = 1;
        double sc = (double)ww / w < (double)ah / h ? (double)ww / w : (double)ah / h;
        int dw = (int)(w * sc + 0.5), dh = (int)(h * sc + 0.5);
        d->dst.x = (ww - dw) / 2; d->dst.y = th + (ah - dh) / 2; d->dst.w = dw; d->dst.h = dh;
        SDL_SetRenderDrawColor(d->ren, 0, 0, 0, 255);
        SDL_RenderClear(d->ren);
        SDL_Rect to = { (int)(d->dst.x * k + 0.5), (int)(d->dst.y * k + 0.5), (int)(dw * k + 0.5), (int)(dh * k + 0.5) };
        if (d->tex) SDL_RenderCopy(d->ren, d->tex, NULL, &to);
        if (th) tb_draw(d, ww, th, k);
        SDL_RenderPresent(d->ren);
        return 1;
    }
    if (d->overlay == 1) { SDL_ShowWindow(d->win); d->overlay = 2; }
    SDL_Surface *s = SDL_GetWindowSurface(d->win);
    if (!s) return 1;
    int fits = surface_fits(d, s, w, h);
    int sc = g_disp_scale;
    SDL_LockSurface(s);
    int sw = s->w, sh = s->h;
    SDL_PixelFormat *f = s->format;
    if (f->BytesPerPixel == 4) {
        int native = f->Rmask == 0xFF0000 && f->Gmask == 0xFF00 && f->Bmask == 0xFF;
        for (int y = 0; y < sh; y++) {
            uint32_t *row = (uint32_t *)((uint8_t *)s->pixels + (size_t)y * s->pitch);
            int sy = y / sc;
            if (sy >= h) { memset(row, 0, (size_t)sw * 4); continue; }
            const uint32_t *src = rgb + (size_t)sy * w;
            if (native && sc == 1) {
                int n = sw < w ? sw : w;
                memcpy(row, src, (size_t)n * 4);
                if (sw > n) memset(row + n, 0, (size_t)(sw - n) * 4);
                continue;
            }
            for (int x = 0; x < sw; x++) {
                int sx = x / sc;
                uint32_t c = sx < w ? src[sx] : 0;
                row[x] = native ? c : SDL_MapRGB(f, (c >> 16) & 0xFF, (c >> 8) & 0xFF, c & 0xFF);
            }
        }
    }
    SDL_UnlockSurface(s);
    SDL_UpdateWindowSurface(d->win);
    return fits;
}

/* the window draws with a renderer that waits for the vertical blank: no
 * tearing, and the program can keep time with the display; it can be resized
 * (the picture keeps its proportions, black bars around). 1 = the presents
 * wait for the vertical blank */
int disp_vsync(disp_t *d)
{
    if (!d) return 0;
    if (d->ren) return d->vsync;
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");
    d->ren = SDL_CreateRenderer(d->win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!d->ren) d->ren = SDL_CreateRenderer(d->win, -1, SDL_RENDERER_PRESENTVSYNC);
    if (!d->ren) d->ren = SDL_CreateRenderer(d->win, -1, 0);
    if (!d->ren) return 0;
    SDL_RendererInfo ri;
    d->vsync = !SDL_GetRendererInfo(d->ren, &ri) && (ri.flags & SDL_RENDERER_PRESENTVSYNC);
    SDL_SetWindowResizable(d->win, SDL_TRUE);
    return d->vsync;
}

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
    if (d->dst.w <= 0 || d->dst.h <= 0) { *x = wx; *y = wy; return; }
    *x = (int)floor((double)(wx - d->dst.x) * d->tw / d->dst.w);
    *y = (int)floor((double)(wy - d->dst.y) * d->th / d->dst.h);
}

int disp_poll(disp_event_t *ev, int timeout_ms)
{
    SDL_Event e;
    memset(ev, 0, sizeof *ev);
    ev->rawkey = ev->vanilla = -1;
    if (!ok) return 0;
    int got = timeout_ms > 0 ? SDL_WaitEventTimeout(&e, timeout_ms) : SDL_PollEvent(&e);
    while (got) {
        int s = g_disp_scale;
        ev->qual = qualifier();
        ev->age_ms = SDL_GetTicks() - e.common.timestamp;   /* the program may have been busy */
        if (ev->age_ms > 10000) ev->age_ms = 0;
        switch (e.type) {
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
                ev->w = e.window.data1 / s; ev->h = e.window.data2 / s;
                if (ev->d) { ev->d->w = ev->w; ev->d->h = ev->h; }
                return 1;
            }
            break;
        case SDL_MOUSEMOTION:
            ev->type = DE_MOTION; ev->d = from_id(e.motion.windowID);
            ev->x = e.motion.x / s; ev->y = e.motion.y / s;
            ev->dx = e.motion.xrel / s; ev->dy = e.motion.yrel / s;
            if (ev->d && ev->d->ren) {
                disp_t *d = ev->d;
                if (!SDL_GetRelativeMouseMode() && e.motion.y < tb_height(d, win_w(d))) {
                    d->tb_hot = tb_hit(d, e.motion.x);      /* over the toolbar: not the program's */
                    break;
                }
                d->tb_hot = -1;
                to_picture(d, e.motion.x, e.motion.y, &ev->x, &ev->y);
                if (d->dst.w > 0 && d->dst.h > 0) {         /* the movement in the picture's pixels */
                    d->rx += (float)e.motion.xrel * d->tw / d->dst.w;
                    d->ry += (float)e.motion.yrel * d->th / d->dst.h;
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
            ev->x = e.button.x / s; ev->y = e.button.y / s;
            if (ev->d && ev->d->ren && ev->d->tb_n && !SDL_GetRelativeMouseMode()) {
                disp_t *d = ev->d;
                int in_bar = e.button.y < tb_height(d, win_w(d));
                if (e.type == SDL_MOUSEBUTTONDOWN && in_bar) {   /* a button of the toolbar: not the program's */
                    if (e.button.button == SDL_BUTTON_LEFT) d->tb_down = d->tb_hot = tb_hit(d, e.button.x);
                    break;
                }
                if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT && d->tb_down >= 0) {
                    int hit = in_bar ? tb_hit(d, e.button.x) : -1, was = d->tb_down;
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
            /* a window of disp_vsync: F11 takes or frees the mouse */
            if (ev->d && ev->d->ren && e.key.keysym.sym == SDLK_F11) {
                if (e.type == SDL_KEYUP || e.key.repeat) break;
                ev->type = DE_GRAB;
                return 1;
            }
            /* a window of disp_vsync: F12 or Alt+Return, full screen or back */
            if (ev->d && ev->d->ren && (e.key.keysym.sym == SDLK_F12 ||
                                        (e.key.keysym.sym == SDLK_RETURN && (e.key.keysym.mod & KMOD_ALT)))) {
                if (e.type == SDL_KEYUP || e.key.repeat) break;
                ev->type = DE_FULLSCREEN;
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
    SDL_DisplayMode m;
    *w = 640; *h = 480;
    if (ok && SDL_GetDesktopDisplayMode(0, &m) == 0 && m.w > 0) {
        *w = m.w / g_disp_scale;
        *h = m.h / g_disp_scale;
    }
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

void disp_beep(void) { fputc('\a', stderr); }
