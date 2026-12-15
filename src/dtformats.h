/* Picture and sound file decoders for the datatypes (dtformats.c). */
#ifndef AMI_DTFORMATS_H
#define AMI_DTFORMATS_H
#include <stdint.h>
#include <stddef.h>

typedef struct {
    int w, h, depth;            /* depth: bits per pixel of the source (24 for truecolor) */
    int ncolors;                /* palette entries (indexed pictures) */
    uint32_t pal[256];          /* 0x00RRGGBB */
    uint8_t *pens;              /* indexed pixels, or NULL */
    uint32_t *rgb;              /* truecolor pixels 0x00RRGGBB, or NULL */
    int transparent;            /* transparent colour index, -1 = none */
    int xaspect, yaspect;
    uint32_t modeid;            /* ILBM CAMG */
    char format[8];             /* "ilbm", "png", "gif", "bmp" */
    char err[64];
} pic_t;

typedef struct {
    int rate, bits, channels, volume;   /* volume 0-64 */
    size_t frames, bytes;
    void *data;                 /* signed, big-endian when 16 bit, interleaved when stereo */
    uint32_t oneshot, repeat;   /* 8SVX */
    char format[8];             /* "8svx", "wave" */
    char err[64];
} snd_t;

int  pic_load(const uint8_t *data, size_t n, pic_t *p);   /* 0 = ok */
int  pic_sniff(const uint8_t *data, size_t n);
void pic_free(pic_t *p);
int  snd_load(const uint8_t *data, size_t n, snd_t *s);
int  snd_sniff(const uint8_t *data, size_t n);
void snd_free(snd_t *s);

#endif
