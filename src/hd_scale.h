/* The HD filter (hd_scale.c): the picture four times bigger, edges rebuilt */
#ifndef HD_SCALE_H
#define HD_SCALE_H
#include <stdint.h>

/* a (w x h, 0xRRGGBB) into o (4w x 4h), only the rows y0..y1 of a
 * (0, h: all); work: 2 * w * h words, kept between calls */
void hd_scale(const uint32_t *a, int w, int h, uint32_t *o, uint32_t *work, int y0, int y1);

#endif
