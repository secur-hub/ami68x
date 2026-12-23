/* Display stub for builds without SDL2: windows cannot be opened, so
 * OpenWindow() fails cleanly and command-line programs work as before. */
#include "display.h"
#include "util.h"
#include <stddef.h>

double g_disp_scale = 2;
double disp_scale_round(double s) { return s < 1 ? 1 : s; }
void disp_own_pixels(void) {}

int disp_init(void)
{
    static int warned;
    if (!warned) warn("built without SDL2: windows cannot be opened");
    warned = 1;
    return 0;
}
disp_t *disp_open(const char *t, int x, int y, int w, int h, int r) { (void)t; (void)x; (void)y; (void)w; (void)h; (void)r; disp_init(); return NULL; }
void disp_close(disp_t *d) { (void)d; }
void disp_title(disp_t *d, const char *t) { (void)d; (void)t; }
void disp_resize(disp_t *d, int w, int h) { (void)d; (void)w; (void)h; }
void disp_move(disp_t *d, int x, int y) { (void)d; (void)x; (void)y; }
void disp_raise(disp_t *d) { (void)d; }
void disp_lower(disp_t *d) { (void)d; }
void disp_position(disp_t *d, int *x, int *y) { (void)d; *x = *y = 0; }
disp_t *disp_overlay(int x, int y, int w, int h) { (void)x; (void)y; (void)w; (void)h; return NULL; }
int disp_overlay_keyed(void) { return 0; }
void disp_mouse_global(disp_t *d, int lx, int ly, int *gx, int *gy) { (void)d; *gx = lx; *gy = ly; }
int disp_buttons_global(void) { return 0; }
int disp_keys_joy(void) { return 0; }
int disp_rawkey_down(int raw) { (void)raw; return 0; }
int disp_key_now(int *qual) { *qual = 0; return -1; }
void disp_grab(disp_t *d, int on) { (void)d; (void)on; }
int disp_present(disp_t *d, const uint8_t *p, int w, int h, const uint32_t *pal) { (void)d; (void)p; (void)w; (void)h; (void)pal; return 1; }
int disp_poll(disp_event_t *ev, int t) { (void)ev; (void)t; return 0; }
int disp_keepalive(void) { return 0; }
void disp_warp(disp_t *d, int x, int y) { (void)d; (void)x; (void)y; }
int disp_usable(disp_t *d, int *x, int *y, int *w, int *h) { (void)d; (void)x; (void)y; (void)w; (void)h; return 0; }
void disp_desktop_size(int *w, int *h) { *w = 640; *h = 480; }
int disp_message_box(const char *t, const char *x, const char **b, int n) { (void)t; (void)x; (void)b; (void)n; return -1; }
int disp_save_bmp(const char *p, const uint8_t *x, int w, int h, const uint32_t *pal) { (void)p; (void)x; (void)w; (void)h; (void)pal; return 0; }
void disp_beep(void) {}
int disp_present_rgb(disp_t *d, const uint32_t *p, int w, int h) { (void)d; (void)p; (void)w; (void)h; return 1; }
int disp_save_bmp_rgb(const char *p, const uint32_t *x, int w, int h) { (void)p; (void)x; (void)w; (void)h; return 0; }
int disp_save_window(disp_t *d, const char *p) { (void)d; (void)p; return 0; }
int disp_joy(void) { return 0; }
int disp_vsync(disp_t *d) { (void)d; return 0; }
int disp_scaled(disp_t *d) { (void)d; return 0; }
int disp_refresh(disp_t *d) { (void)d; return 0; }
int disp_fullscreen(disp_t *d, int on, int hz) { (void)d; (void)on; (void)hz; return 0; }
int disp_is_fullscreen(disp_t *d) { (void)d; return 0; }
void disp_video(disp_t *d, int filter, int fit, int cx, int cy, int cw, int ch, int rpl)
{ (void)d; (void)filter; (void)fit; (void)cx; (void)cy; (void)cw; (void)ch; (void)rpl; }
void disp_toolbar(disp_t *d, const char *const *labels, int n) { (void)d; (void)labels; (void)n; }
void disp_toolbar_msg(disp_t *d, const char *text, int ms) { (void)d; (void)text; (void)ms; }
void disp_ui(disp_t *d, disp_ui_fn fn, void *ud) { (void)d; (void)fn; (void)ud; }
void disp_ui_fill(disp_t *d, int x, int y, int w, int h, uint32_t c) { (void)d; (void)x; (void)y; (void)w; (void)h; (void)c; }
void disp_ui_text(disp_t *d, const char *t, int x, int y, int px, uint32_t c) { (void)d; (void)t; (void)x; (void)y; (void)px; (void)c; }
void disp_ui_picture(disp_t *d, int i, const uint32_t *p, int w, int h) { (void)d; (void)i; (void)p; (void)w; (void)h; }
void disp_ui_image(disp_t *d, int i, int x, int y, int w, int h) { (void)d; (void)i; (void)x; (void)y; (void)w; (void)h; }
int disp_ui_tool(disp_t *d, int i, int *x, int *y) { (void)d; (void)i; (void)x; (void)y; return 0; }
int disp_ui_tool_at(disp_t *d, int x, int y) { (void)d; (void)x; (void)y; return -1; }
int disp_dummy(void) { return 1; }
void disp_test(disp_t *d, const char *step) { (void)d; (void)step; }
int disp_filter_ready(disp_t *d, int filter) { (void)d; (void)filter; return 0; }
void disp_filter_less(disp_t *d) { (void)d; }
