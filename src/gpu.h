/* The "Ultra" filter on the graphics card, inside SDL's own renderer: passes
 * of ours between SDL_RenderClear and the toolbar, into the window (see
 * src/ultra). Only Direct3D 11 (Windows, gpu_d3d11.c) has it for now. */
#ifndef AMI68X_GPU_H
#define AMI68X_GPU_H
#include <stdint.h>

typedef struct gpu gpu_t;

/* how much is done, from the lightest: the contours only; all, the last pass
 * at most four times the picture's size, then stretched; all at the window's
 * own pixels */
enum { GPU_CONTOURS = 1, GPU_ALL4, GPU_ALL };

/* dev: the renderer's device (ID3D11Device), given up to it. Every pass is drawn once, away
 * from the window, since the driver compiles it then. NULL: not possible */
gpu_t *gpu_open(void *dev);
void   gpu_close(gpu_t *g);

/* the picture pic (w x h, 0x00RRGGBB; NULL: the last one again) drawn at x, y,
 * ow x oh of what the renderer draws into now. 0: failed, nothing drawn */
int    gpu_draw(gpu_t *g, const uint32_t *pic, int w, int h, int x, int y, int ow, int oh, int level);

/* the next measured time of a drawing, on the card, in ms, with its level
 * (not of a picture drawn again: only its last pass runs);
 * < 0: none ready. It never waits */
double gpu_time(gpu_t *g, int *level);
#endif
