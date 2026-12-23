/* Host display: native windows showing 8-bit pen framebuffers.
 * Implemented with SDL2 (display_sdl.c) or as a stub (display_none.c). */
#ifndef AMI_DISPLAY_H
#define AMI_DISPLAY_H

#include <stdint.h>

typedef struct disp disp_t;

enum { DE_NONE, DE_CLOSE, DE_MOTION, DE_BUTTON, DE_KEY, DE_TEXT, DE_FOCUS, DE_RESIZE, DE_EXPOSE,
       DE_FULLSCREEN, DE_GRAB,     /* on a window of disp_vsync: DE_FULLSCREEN F12 or Alt+Return, DE_GRAB F11; button 1 with Shift */
       DE_TOOL };                  /* a button of disp_toolbar clicked: its index in button */

typedef struct {
    int type;
    disp_t *d;
    int x, y;            /* logical (Amiga) pixel coordinates */
    int dx, dy;          /* DE_MOTION: the movement, logical pixels (also with the mouse grabbed) */
    int button, down;    /* 1 = left, 2 = middle, 3 = right */
    int rawkey;          /* Amiga raw key code, -1 if none */
    int vanilla;         /* character for control keys (Return, Esc...), -1 if none */
    int qual;            /* Amiga qualifier bits */
    int key;             /* DE_KEY: lowercase ASCII of the key, 0 if none (menu shortcuts) */
    char text[16];       /* DE_TEXT: ISO-8859-1 characters */
    int w, h;            /* DE_RESIZE: new logical size */
    int gained;          /* DE_FOCUS */
    unsigned age_ms;     /* how long ago it happened on the host (0: just now) */
} disp_event_t;

extern double g_disp_scale;   /* host pixels per Amiga pixel, 1 or more, in 64ths (disp_scale_round): the
                                  sizes made with it are exact */
double  disp_scale_round(double s);
/* before the first window, for the Workbench: its windows in the display's
 * own pixels where the host would enlarge them (Windows at 125%, 150%...);
 * the scale grows as much, so that they keep their size */
void    disp_own_pixels(void);

int     disp_init(void);   /* 0 = no display available */
enum { DISP_RESIZABLE = 1, DISP_BORDERLESS = 2 };
disp_t *disp_open(const char *title, int x, int y, int w, int h, int flags);   /* DISP_* */
void    disp_close(disp_t *d);
void    disp_title(disp_t *d, const char *title_latin1);
void    disp_resize(disp_t *d, int w, int h);
void    disp_move(disp_t *d, int x, int y);
void    disp_raise(disp_t *d);
void    disp_lower(disp_t *d);                          /* behind the other windows, where the host can */
void    disp_position(disp_t *d, int *x, int *y);   /* desktop position, in Amiga pixels */
/* an overlay: borderless, on top of everything, never focused, shown at its first
 * disp_present_rgb; pixels of DISP_KEY are transparent where the host can do that
 * (Windows), else they show as they are */
#define DISP_KEY 0x00FF00FFu
disp_t *disp_overlay(int x, int y, int w, int h);
int     disp_overlay_keyed(void);                       /* 1 = DISP_KEY is transparent */
void    disp_mouse_global(disp_t *d, int lx, int ly, int *gx, int *gy);   /* desktop position of a point of d */
void    disp_grab(disp_t *d, int on);    /* the mouse only for d: no host pointer, movement without end */
int     disp_buttons_global(void);      /* the mouse buttons down now, wherever the pointer is: 1 left, 2 right, 4 middle */
/* 0 = the window has not taken its new size yet: present again later */
int     disp_present(disp_t *d, const uint8_t *pix, int w, int h, const uint32_t *pal);
int     disp_present_rgb(disp_t *d, const uint32_t *rgb, int w, int h);   /* 0x00RRGGBB */
/* WHDLoad's window: drawn with a renderer on the vertical blank, resizable
 * (1 = the presents wait for the vertical blank); the display's refresh in
 * whole Hz (0 unknown); full screen, in a mode at hz if the display has one
 * (0 not possible, 1 on the desktop, 2 in a mode at hz) */
int     disp_vsync(disp_t *d);
int     disp_scaled(disp_t *d);         /* the same without the wait; 0 not possible */
int     disp_refresh(disp_t *d);
int     disp_fullscreen(disp_t *d, int on, int hz);
int     disp_is_fullscreen(disp_t *d);
/* a window of disp_vsync: how the picture goes into it. filter: DISP_SOFT
 * scaled linearly (blurred), DISP_SHARP square pixels with clean edges,
 * DISP_CRT a television's lines and softness, DISP_SMOOTH stairs rounded (Scale2x),
 * DISP_SUPER dithering melted, stairs softened, edges clean, DISP_HD
 * four times bigger with the edges rebuilt (hd_scale.c), DISP_ULTRA the
 * contours, the tones and the light redrawn by the graphics card (gpu.h;
 * DISP_HD where it cannot); fit 1 stretched over the window, 0 with its proportions; the
 * part shown (cw 0: all); rpl rows of the picture a line of the game */
enum { DISP_SOFT, DISP_SHARP, DISP_CRT, DISP_SMOOTH, DISP_SUPER, DISP_HD, DISP_ULTRA, DISP_FILTERS };
void    disp_video(disp_t *d, int filter, int fit, int cx, int cy, int cw, int ch, int rpl);
/* 1: the window can draw with that filter as it is; DISP_ULTRA is made ready
 * now (up to half a second: better before a game starts than in it) */
int     disp_filter_ready(disp_t *d, int filter);
void    disp_filter_less(disp_t *d);    /* the frames stay late: DISP_ULTRA does less of its work, if it can */
/* a window of disp_vsync: a bar of buttons (Latin-1 labels) above the picture,
 * hidden in full screen; a click on one is a DE_TOOL event. A message shown
 * at the bar's right for ms milliseconds */
void    disp_toolbar(disp_t *d, const char *const *labels, int n);
void    disp_toolbar_msg(disp_t *d, const char *text, int ms);
/* a window of disp_vsync: a panel over the picture. fn draws it at the end
 * of each present, with the disp_ui_ calls: w x h the window in output
 * pixels, top the toolbar's height (0 in full screen). While there is one
 * (fn not NULL) the mouse events of disp_poll carry output pixels, the
 * toolbar's buttons do not click and the Menu key is nothing. The pictures
 * (0-7) last until the panel closes. disp_ui_tool: where the panel of the
 * toolbar's button i goes, under it (0: no toolbar), and the button drawn
 * pressed; disp_ui_tool_at: the button there, -1 none */
typedef void (*disp_ui_fn)(disp_t *d, int w, int h, int top, void *ud);
void    disp_ui(disp_t *d, disp_ui_fn fn, void *ud);
void    disp_ui_fill(disp_t *d, int x, int y, int w, int h, uint32_t argb);
void    disp_ui_text(disp_t *d, const char *latin1, int x, int y, int px, uint32_t rgb);   /* letters px x px */
void    disp_ui_picture(disp_t *d, int i, const uint32_t *rgb, int w, int h);
void    disp_ui_image(disp_t *d, int i, int x, int y, int w, int h);
int     disp_ui_tool(disp_t *d, int i, int *x, int *y);
int     disp_ui_tool_at(disp_t *d, int x, int y);
/* the letters of the toolbar and the settings window: a glyph's index, and
 * an SDL_Surface with the DISP_GLYPHS of them in a row */
#define DISP_GLYPHS 101
int     disp_glyph(unsigned char latin1);
void   *disp_font_surface(void);
/* tests: 1 = no real display (SDL_VIDEODRIVER=dummy); a simulated event on
 * a window of disp_vsync: key=<SDL's name, Shift+ before it>, click=x/y,
 * tool=n (a click on that button), size=WxH, lost (the graphics card lost and
 * found again, as SDL says it); shot=file.bmp, what the next
 * present shows */
int     disp_dummy(void);
void    disp_test(disp_t *d, const char *step);
int     disp_poll(disp_event_t *ev, int timeout_ms);   /* 1 = got an event */
/* lets the host's window system run without taking input (it stays queued for
   disp_poll); 1 = some window must be drawn again (its exposures are consumed) */
int     disp_keepalive(void);
/* scripted events on a real display: the host pointer goes there too */
void    disp_warp(disp_t *d, int x, int y);
/* the part of the desktop windows may use (no taskbar) around d: 0 if unknown */
int     disp_usable(disp_t *d, int *x, int *y, int *w, int *h);
void    disp_desktop_size(int *w, int *h);              /* in Amiga pixels */
/* modal message box; returns the index of the chosen button, -1 if impossible */
int     disp_message_box(const char *title, const char *text, const char **buttons, int nbuttons);
int     disp_save_bmp(const char *path, const uint8_t *pix, int w, int h, const uint32_t *pal);
int     disp_save_bmp_rgb(const char *path, const uint32_t *rgb, int w, int h);
int     disp_save_window(disp_t *d, const char *path);    /* the window as the host shows it, scaled */
void    disp_beep(void);
/* the first game controller or joystick of the host, 0 if none */
enum { DJ_RIGHT = 1, DJ_LEFT = 2, DJ_DOWN = 4, DJ_UP = 8, DJ_FIRE = 16, DJ_FIRE2 = 32, DJ_PLAY = 64,
       DJ_YELLOW = 128, DJ_GREEN = 256, DJ_FWD = 512, DJ_REV = 1024,   /* a CD32 pad's other buttons */
       DJ_PAD = 0x8000 };                                               /* a pad with them is there */
int     disp_joy(void);
int     disp_keys_joy(void);
int     disp_rawkey_down(int raw);          /* the key with that Amiga raw code is down now */
int     disp_key_now(int *qual);            /* an Amiga raw key down now (not a qualifier), -1 none; *qual its qualifiers */   /* the cursor keys, Ctrl and right Alt as DJ_* bits, while an ami68x window has the keyboard */

#endif
