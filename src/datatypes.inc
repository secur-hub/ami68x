/* datatypes.library, included by intuition.c after boopsi.inc.
 *
 * datatypesclass is a gadget class; picture.datatype and sound.datatype
 * are its subclasses, and each file format gets its own subclass
 * (ilbm.datatype, png.datatype, gif.datatype, bmp.datatype,
 * 8svx.datatype, wave.datatype), as on a real system.  The files are
 * decoded on the host (dtformats.c); the object keeps the pixels or the
 * samples in a host record and gives the program the usual structures:
 * BitMapHeader, ColorRegisters, CRegs, a source BitMap, a destination
 * BitMap laid out for a screen (planar with nearest pens, or ARGB32 on an
 * RTG screen), VoiceHeader and the sample in guest memory.  Added to a
 * window, a picture draws itself (scrollable with DTA_TopVert/TopHoriz)
 * and a sound shows its waveform and plays when clicked or triggered. */
#include "dtformats.h"

#define DTA_Dummy 0x80001000u
#define DTA_TopVert (DTA_Dummy + 11)
#define DTA_VisibleVert (DTA_Dummy + 12)
#define DTA_TotalVert (DTA_Dummy + 13)
#define DTA_VertUnit (DTA_Dummy + 14)
#define DTA_TopHoriz (DTA_Dummy + 15)
#define DTA_VisibleHoriz (DTA_Dummy + 16)
#define DTA_TotalHoriz (DTA_Dummy + 17)
#define DTA_HorizUnit (DTA_Dummy + 18)
#define DTA_Title (DTA_Dummy + 20)
#define DTA_TriggerMethods (DTA_Dummy + 21)
#define DTA_Methods (DTA_Dummy + 24)
#define DTA_Busy (DTA_Dummy + 28)
#define DTA_Sync (DTA_Dummy + 29)
#define DTA_BaseName (DTA_Dummy + 30)
#define DTA_GroupID (DTA_Dummy + 31)
#define DTA_ErrorNumber (DTA_Dummy + 33)
#define DTA_Immediate (DTA_Dummy + 37)
#define DTA_Repeat (DTA_Dummy + 38)
#define DTA_SourceAddress (DTA_Dummy + 39)
#define DTA_SourceSize (DTA_Dummy + 40)
#define DTA_Name (DTA_Dummy + 100)
#define DTA_SourceType (DTA_Dummy + 101)
#define DTA_Handle (DTA_Dummy + 102)
#define DTA_DataType (DTA_Dummy + 103)
#define DTA_Domain (DTA_Dummy + 104)
#define DTA_ObjName (DTA_Dummy + 109)
#define DTA_UserData (DTA_Dummy + 115)
#define DTA_NominalVert (DTA_Dummy + 124)
#define DTA_NominalHoriz (DTA_Dummy + 125)
#define PDTA_ModeID (DTA_Dummy + 200)
#define PDTA_BitMapHeader (DTA_Dummy + 201)
#define PDTA_BitMap (DTA_Dummy + 202)
#define PDTA_ColorRegisters (DTA_Dummy + 203)
#define PDTA_CRegs (DTA_Dummy + 204)
#define PDTA_GRegs (DTA_Dummy + 205)
#define PDTA_ColorTable (DTA_Dummy + 206)
#define PDTA_ColorTable2 (DTA_Dummy + 207)
#define PDTA_NumColors (DTA_Dummy + 209)
#define PDTA_NumAlloc (DTA_Dummy + 210)
#define PDTA_Remap (DTA_Dummy + 211)
#define PDTA_Screen (DTA_Dummy + 212)
#define PDTA_FreeSourceBitMap (DTA_Dummy + 213)
#define PDTA_DestBitMap (DTA_Dummy + 215)
#define PDTA_ClassBitMap (DTA_Dummy + 216)
#define PDTA_DestMode (DTA_Dummy + 251)
#define SDTA_VoiceHeader (DTA_Dummy + 501)
#define SDTA_Sample (DTA_Dummy + 502)
#define SDTA_SampleLength (DTA_Dummy + 503)
#define SDTA_Period (DTA_Dummy + 504)
#define SDTA_Volume (DTA_Dummy + 505)
#define SDTA_Cycles (DTA_Dummy + 506)
#define SDTA_SignalTask (DTA_Dummy + 507)
#define SDTA_SignalBit (DTA_Dummy + 508)
#define SDTA_Continuous (DTA_Dummy + 509)
#define SDTA_SignalBitNumber (DTA_Dummy + 510)
#define SDTA_SamplesPerSec (DTA_Dummy + 511)
#define SDTA_ReplayPeriod (DTA_Dummy + 512)
#define SDTA_LeftSample (DTA_Dummy + 513)
#define SDTA_RightSample (DTA_Dummy + 514)
#define SDTA_Pan (DTA_Dummy + 515)
#define SDTA_BitsPerSample (DTA_Dummy + 518)

#define DTST_RAM 1
#define DTST_FILE 2
#define DTST_MEMORY 5
#define DTM_FRAMEBOX 0x601
#define DTM_PROCLAYOUT 0x602
#define DTM_ASYNCLAYOUT 0x603
#define DTM_REMOVEDTOBJECT 0x604
#define DTM_SELECT 0x605
#define DTM_CLEARSELECTED 0x606
#define DTM_COPY 0x607
#define DTM_PRINT 0x608
#define DTM_GOTO 0x630
#define DTM_TRIGGER 0x631
#define DTM_DRAW 0x641
#define DTM_WRITE 0x650
#define PDTM_WRITEPIXELARRAY 0x660
#define PDTM_READPIXELARRAY 0x661
#define STM_PAUSE 1
#define STM_PLAY 2
#define STM_STOP 14
#define STM_RESUME 15
#define GID_PICTURE 0x70696374u      /* 'pict' */
#define GID_SOUND 0x736F756Eu        /* 'soun' */
#define GID_TEXT 0x74657874u         /* 'text' */
#define TDTA_Buffer (DTA_Dummy + 300)
#define TDTA_BufferLen (DTA_Dummy + 301)
#define TDTA_LineList (DTA_Dummy + 302)
#define TDTA_WordSelect (DTA_Dummy + 303)
#define TDTA_WordDelim (DTA_Dummy + 304)
#define TDTA_WordWrap (DTA_Dummy + 305)
#define DTERROR_UNKNOWN_DATATYPE 2000
#define DTERROR_COULDNT_OPEN 2002
#define DTERROR_INVALID_DATA 2008
#define DTERROR_NOT_AVAILABLE 2009
#define ERROR_OBJECT_NOT_FOUND 205
#define ERROR_OBJECT_WRONG_TYPE 212
#define ERROR_NO_FREE_STORE 103

/* the datatypes known here: header data for struct DataType */
enum { F_ILBM, F_PNG, F_GIF, F_BMP, F_8SVX, F_WAVE, F_ASCII, F_GUIDE, F_N };
static const struct { const char *name, *base, *cls; uint32_t group, id; int bc; } dtfmt[F_N] = {
    { "ILBM", "ilbm", "ilbm.datatype", GID_PICTURE, 0x494C424Du, BC_ILBMDT },
    { "PNG", "png", "png.datatype", GID_PICTURE, 0x504E4720u, BC_PNGDT },
    { "GIF", "gif", "gif.datatype", GID_PICTURE, 0x47494620u, BC_GIFDT },
    { "BMP", "bmp", "bmp.datatype", GID_PICTURE, 0x424D5020u, BC_BMPDT },
    { "8SVX", "8svx", "8svx.datatype", GID_SOUND, 0x38535658u, BC_8SVXDT },
    { "WAVE", "wave", "wave.datatype", GID_SOUND, 0x57415645u, BC_WAVEDT },
    { "ascii", "ascii", "ascii.datatype", GID_TEXT, 0x61736369u, BC_ASCIIDT },
    { "AmigaGuide", "amigaguide", "amigaguide.datatype", GID_TEXT, 0x61677569u, BC_ASCIIDT },   /* 'agui' */
};
static uint32_t dt_types[F_N];

/* struct DataType + DataTypeHeader in guest memory, made once per format */
static uint32_t dt_type(int f)
{
    if (dt_types[f]) return dt_types[f];
    uint32_t t = mem_alloc(58 + 32, MEMF_PUBLIC | MEMF_CLEAR), h = t + 58;
    wr32(t + 10, guest_strdup(dtfmt[f].name));                     /* dtn_Node1.ln_Name */
    wr32(t + 28, h);
    list_init(t + 32);                                             /* dtn_ToolList */
    wr32(t + 54, 58);
    wr32(h, rd32(t + 10));                                         /* dth_Name */
    wr32(h + 4, guest_strdup(dtfmt[f].base));
    wr32(h + 8, guest_strdup("#?"));
    wr32(h + 16, dtfmt[f].group);
    wr32(h + 20, dtfmt[f].id);
    wr16(h + 28, f == F_ASCII || f == F_GUIDE ? 1 : f >= F_8SVX || f == F_ILBM ? 2 : 0);   /* DTF_ASCII / DTF_IFF / DTF_BINARY */
    dt_types[f] = t;
    return t;
}

typedef struct dto {
    uint32_t o;
    int kind;                         /* 1 picture, 2 sound, 3 text */
    int fmt;
    uint32_t name, objname;           /* guest strings */
    uint32_t userdata;
    int topv, toph;
    /* picture */
    pic_t pic;
    uint32_t bmhd, colregs, cregs, gregs, srcbm, destbm, screen;
    int remap, laid_out;
    /* sound */
    uint32_t vhdr, sample, slen, play, playbytes, playtype;   /* play: the buffer played (16-bit or stereo) */
    uint32_t period, volume, cycles, sigtask, sigmask, rate;
    int bits, channels, handle, owns_sample;
    /* text: Latin-1 with the tabs expanded, split in lines */
    char *txt;
    int *lofs, *llen, nlines, maxlen;
    int fw, fh;                       /* the font's cell: the units of the scrollers */
    uint32_t tbuf, tbuflen;           /* TDTA_Buffer: the text as read (in Latin-1) */
    struct guide *ag;                 /* an AmigaGuide document (amigaguide.inc) */
} dto_t;

#define MAXDTO 64
static dto_t *dtos[MAXDTO];

static dto_t *dto_of(uint32_t o)
{
    for (int i = 0; i < MAXDTO; i++) if (dtos[i] && dtos[i]->o == o) return dtos[i];
    return NULL;
}

static int dt_class_fmt(int id)
{
    for (int f = 0; f < F_N; f++) if (dtfmt[f].bc == id) return f;
    return -1;
}

/* ---- pictures ---- */

static void pic_structs(dto_t *d)
{
    pic_t *p = &d->pic;
    if (!d->bmhd) d->bmhd = mem_alloc(20, MEMF_PUBLIC | MEMF_CLEAR);
    wr16(d->bmhd, (uint32_t)p->w); wr16(d->bmhd + 2, (uint32_t)p->h);
    wr8(d->bmhd + 8, (uint32_t)p->depth);
    wr8(d->bmhd + 9, p->transparent >= 0 ? 2 : 0);
    wr16(d->bmhd + 12, p->transparent >= 0 ? (uint32_t)p->transparent : 0);
    wr8(d->bmhd + 14, (uint32_t)(p->xaspect ? p->xaspect : 1)); wr8(d->bmhd + 15, (uint32_t)(p->yaspect ? p->yaspect : 1));
    wr16(d->bmhd + 16, (uint32_t)p->w); wr16(d->bmhd + 18, (uint32_t)p->h);
    int n = p->ncolors;
    if (p->rgb && !n) {               /* truecolor: a 3-3-2 table, as picture.datatype gives V42 programs */
        for (int i = 0; i < 256; i++)
            p->pal[i] = (uint32_t)((i >> 5) * 255 / 7) << 16 | (uint32_t)(((i >> 2) & 7) * 255 / 7) << 8 | (uint32_t)((i & 3) * 255 / 3);
        n = 256;
    }
    if (n > 0) {
        if (!d->colregs) d->colregs = mem_alloc(3 * 256, MEMF_PUBLIC | MEMF_CLEAR);
        if (!d->cregs) d->cregs = mem_alloc(12 * 256, MEMF_PUBLIC | MEMF_CLEAR);
        if (!d->gregs) d->gregs = mem_alloc(4 * 256, MEMF_PUBLIC | MEMF_CLEAR);
        for (int i = 0; i < n; i++) {
            uint32_t c = p->pal[i];
            wr8(d->colregs + 3 * (uint32_t)i, c >> 16); wr8(d->colregs + 3 * (uint32_t)i + 1, c >> 8); wr8(d->colregs + 3 * (uint32_t)i + 2, c);
            wr32(d->cregs + 12 * (uint32_t)i, ((c >> 16) & 255) * 0x01010101u);
            wr32(d->cregs + 12 * (uint32_t)i + 4, ((c >> 8) & 255) * 0x01010101u);
            wr32(d->cregs + 12 * (uint32_t)i + 8, (c & 255) * 0x01010101u);
            wr32(d->gregs + 4 * (uint32_t)i, (uint32_t)i);
        }
    }
}

/* a guest RastPort drawing into bitmap bm */
static uint32_t bm_rastport(uint32_t bm)
{
    static uint32_t rp;
    if (!rp) rp = mem_alloc(RP_SIZE, MEMF_PUBLIC | MEMF_CLEAR);
    gfx_init_rastport(rp);
    wr32(rp + RP_BITMAP, bm);
    wr8(rp + RP_MASK, 0xFF);
    return rp;
}

/* the picture's pens mapped to a screen's palette */
static void pen_map(dto_t *d, gscreen_t *s, uint8_t *map)
{
    int np = s ? 1 << (s->depth > 8 ? 8 : s->depth) : 256;
    for (int i = 0; i < 256; i++) {
        uint32_t c = d->pic.pal[i];
        int best = 0;
        int64_t bd = (int64_t)1 << 30;
        for (int k = 0; s && k < np; k++) {
            int64_t dr = (int64_t)((s->pal[k] >> 16) & 255) - ((c >> 16) & 255);
            int64_t dg = (int64_t)((s->pal[k] >> 8) & 255) - ((c >> 8) & 255);
            int64_t db = (int64_t)(s->pal[k] & 255) - (c & 255);
            int64_t e = dr * dr + dg * dg + db * db;
            if (e < bd) { bd = e; best = k; }
        }
        map[i] = (uint8_t)(s ? best : i);
    }
}

/* draw the picture through rp: colours on truecolor targets or when remapping, pens otherwise */
static void pic_draw(dto_t *d, uint32_t rp, gscreen_t *s, int x, int y, int sx, int sy, int w, int h, int cx0, int cy0, int cx1, int cy1)
{
    pic_t *p = &d->pic;
    if (sx < 0) sx = 0;
    if (sy < 0) sy = 0;
    if (w > p->w - sx) w = p->w - sx;
    if (h > p->h - sy) h = p->h - sy;
    if (w <= 0 || h <= 0) return;
    if (p->rgb) { gfx_rp_pixels(rp, x, y, w, h, p->rgb + (size_t)sy * p->w + sx, NULL, NULL, p->w, cx0, cy0, cx1, cy1); return; }
    if (gfx_rp_truecolor(rp)) {
        uint32_t *row = malloc((size_t)w * h * 4);
        for (int j = 0; j < h; j++)
            for (int i = 0; i < w; i++) row[(size_t)j * w + i] = p->pal[p->pens[(size_t)(sy + j) * p->w + sx + i]];
        gfx_rp_pixels(rp, x, y, w, h, row, NULL, NULL, w, cx0, cy0, cx1, cy1);
        free(row);
        return;
    }
    uint8_t map[256];
    if (d->remap) pen_map(d, s, map);
    gfx_rp_pixels(rp, x, y, w, h, NULL, p->pens + (size_t)sy * p->w + sx, d->remap ? map : NULL, p->w, cx0, cy0, cx1, cy1);
}

/* PDTA_BitMap: the picture in its own depth (planar), or ARGB32 when truecolor */
static uint32_t pic_srcbm(dto_t *d)
{
    pic_t *p = &d->pic;
    if (d->srcbm || !p->w) return d->srcbm;
    d->srcbm = gfx_alloc_bitmap((uint32_t)p->w, (uint32_t)p->h, p->rgb ? 24 : (uint32_t)(p->depth > 8 ? 8 : p->depth), 1, 0);
    if (!d->srcbm) return 0;
    int save = d->remap;
    d->remap = 0;
    uint32_t rp = bm_rastport(d->srcbm);
    if (p->rgb) gfx_rp_pixels(rp, 0, 0, p->w, p->h, p->rgb, NULL, NULL, p->w, 0, 0, p->w - 1, p->h - 1);
    else {
        gfx_rp_pixels(rp, 0, 0, p->w, p->h, NULL, p->pens, NULL, p->w, 0, 0, p->w - 1, p->h - 1);
        /* its own pens, which a screen's palette does not have: the colours go with them */
        uint32_t *rgb = malloc((size_t)p->w * p->h * 4);
        for (size_t i = 0; i < (size_t)p->w * p->h; i++) rgb[i] = p->pal[p->pens[i]];
        gfx_color_bitmap(d->srcbm, rgb, p->w, p->h);
        free(rgb);
    }
    d->remap = save;
    return d->srcbm;
}

/* DTM_PROCLAYOUT: the destination bitmap for the screen */
static void pic_layout(dto_t *d, uint32_t scr)
{
    pic_t *p = &d->pic;
    if (scr) d->screen = scr;
    d->laid_out = 1;
    if (!p->w) return;
    if (!d->screen) { wb_init(); d->screen = wb.guest; }   /* no screen given: the Workbench's */
    gscreen_t *s = d->screen ? find_screen(d->screen) : NULL;
    if (!s) return;
    if (d->destbm) { gfx_free_bitmap(d->destbm); d->destbm = 0; }
    uint32_t sbm = s->guest + S_BITMAP;
    int depth = s->truecolor ? s->truecolor : d->remap ? s->depth : (p->depth > 8 ? 8 : p->depth);
    d->destbm = gfx_alloc_bitmap((uint32_t)p->w, (uint32_t)p->h, (uint32_t)depth, 1, s->truecolor ? sbm : 0);
    if (d->destbm) pic_draw(d, bm_rastport(d->destbm), s, 0, 0, 0, 0, p->w, p->h, 0, 0, p->w - 1, p->h - 1);
    if (d->destbm && !s->truecolor) {              /* pens for the screen; the colours stay behind them */
        uint32_t *rgb = p->rgb;
        if (!rgb) {
            rgb = malloc((size_t)p->w * p->h * 4);
            for (size_t i = 0; i < (size_t)p->w * p->h; i++) rgb[i] = p->pal[p->pens[i]];
        }
        gfx_color_bitmap(d->destbm, rgb, p->w, p->h);
        if (rgb != p->rgb) free(rgb);
    }
}

/* ---- sounds ---- */

static void snd_from(dto_t *d, snd_t *s)
{
    d->rate = (uint32_t)(s->rate ? s->rate : 8363);
    d->period = (uint32_t)(3546895 / d->rate);
    d->volume = (uint32_t)(s->volume ? s->volume : 64);
    d->cycles = 1;
    d->bits = s->bits;
    d->channels = s->channels;
    uint32_t frames = (uint32_t)s->frames;
    /* SDTA_Sample: 8-bit mono, as the classic API expects */
    d->sample = mem_alloc(frames ? frames : 1, MEMF_PUBLIC);
    d->slen = frames;
    d->owns_sample = 1;
    const uint8_t *src = s->data;
    for (uint32_t i = 0; i < frames; i++) {
        int v;
        if (s->bits == 8) v = s->channels == 2 ? ((int8_t)src[2 * i] + (int8_t)src[2 * i + 1]) / 2 : (int8_t)src[i];
        else {
            int l = (int16_t)(src[2 * s->channels * i] << 8 | src[2 * s->channels * i + 1]);
            int r = s->channels == 2 ? (int16_t)(src[4 * i + 2] << 8 | src[4 * i + 3]) : l;
            v = ((l + r) / 2) >> 8;
        }
        wr8(d->sample + i, (uint32_t)v);
    }
    /* what is played: the original data when it has more than 8-bit mono */
    if (s->bits == 16 || s->channels == 2) {
        d->playbytes = (uint32_t)s->bytes;
        d->play = mem_alloc(d->playbytes ? d->playbytes : 1, MEMF_PUBLIC);
        memcpy(H(d->play), s->data, s->bytes);
        d->playtype = s->bits == 16 ? (s->channels == 2 ? 3 : 1) : 2;    /* AHIST_S16S / M16S / S8S */
    }
    d->vhdr = mem_alloc(20, MEMF_PUBLIC | MEMF_CLEAR);
    wr32(d->vhdr, s->oneshot ? s->oneshot : frames);
    wr32(d->vhdr + 4, s->repeat);
    wr16(d->vhdr + 12, d->rate);
    wr8(d->vhdr + 14, 1);
    wr32(d->vhdr + 16, d->volume >= 64 ? 0x10000 : d->volume * 0x10000 / 64);
}

static void snd_stop(dto_t *d)
{
    if (d->handle >= 0) audio_stop(d->handle);
    d->handle = -1;
}

static void snd_play(dto_t *d)
{
    snd_stop(d);
    if (!d->sample && !d->play) return;
    uint32_t task = d->sigtask ? d->sigtask : exec_this_task();
    int32_t vol = (int32_t)((d->volume > 64 ? 64 : d->volume) * 0x10000 / 64);
    uint32_t rate = d->period ? 3546895 / d->period : d->rate;
    int cyc = (int)d->cycles;
    if (d->play) {
        uint32_t fs = d->playtype == 3 ? 4 : 2;
        d->handle = audio_play(d->play, d->playbytes / fs, (int)d->playtype, rate, vol, 0x8000, cyc, task, d->sigmask);
    } else d->handle = audio_play(d->sample, d->slen, 0, rate, vol, 0x8000, cyc, task, d->sigmask);
}

/* ---- text ---- */

/* a text file as Latin-1, the Amiga's character set: a file that is valid
 * UTF-8 (what host editors write) is converted, anything else kept as is */
static char *txt_latin1(const uint8_t *b, size_t n, size_t *out)
{
    int utf8 = 0;
    for (size_t i = 0; i < n;) {
        uint8_t c = b[i];
        int k = c < 0x80 ? 0 : (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 ? 3 : -1;
        if (k < 0 || i + (size_t)k >= n + (k == 0)) { utf8 = 0; break; }
        for (int j = 1; j <= k; j++) if ((b[i + (size_t)j] & 0xC0) != 0x80) { k = -1; break; }
        if (k < 0) { utf8 = 0; break; }
        if (k) utf8 = 1;
        i += (size_t)k + 1;
    }
    char *s = malloc(n * 3 + 1);
    size_t o = 0;
    if (n >= 3 && b[0] == 0xEF && b[1] == 0xBB && b[2] == 0xBF && utf8) b += 3, n -= 3;   /* BOM */
    for (size_t i = 0; i < n;) {
        uint32_t c = b[i];
        if (!utf8 || c < 0x80) { s[o++] = (char)c; i++; continue; }
        int k = (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : 3;
        c &= 0x3Fu >> k;
        for (int j = 1; j <= k; j++) c = c << 6 | (b[i + (size_t)j] & 0x3F);
        i += (size_t)k + 1;
        const char *rep = NULL;
        switch (c) {
        case 0x2018: case 0x2019: case 0x201A: case 0x2032: rep = "'"; break;
        case 0x201C: case 0x201D: case 0x201E: case 0x2033: rep = "\""; break;
        case 0x2013: case 0x2014: case 0x2212: rep = "-"; break;
        case 0x2026: rep = "..."; break;
        case 0x2022: case 0x2219: rep = "\xB7"; break;
        case 0x20AC: rep = "EUR"; break;
        case 0x2192: rep = "->"; break;
        case 0x2190: rep = "<-"; break;
        case 0x00A0: case 0x2002: case 0x2003: case 0x2009: case 0x202F: rep = " "; break;
        }
        if (rep) { size_t l = strlen(rep); memcpy(s + o, rep, l); o += l; }
        else s[o++] = c <= 0xFF ? (char)c : '?';
    }
    s[o] = 0;
    *out = o;
    return s;
}

static void txt_free(dto_t *d)
{
    free(d->txt); free(d->lofs); free(d->llen);
    d->txt = NULL; d->lofs = d->llen = NULL;
    d->nlines = d->maxlen = 0;
    if (d->tbuf) mem_free(d->tbuf, d->tbuflen + 1);
    d->tbuf = d->tbuflen = 0;
}

static void txt_load(dto_t *d, const uint8_t *b, size_t n)
{
    size_t ln;
    char *l1 = txt_latin1(b, n, &ln);
    txt_free(d);
    d->tbuflen = (uint32_t)ln;
    d->tbuf = mem_alloc(d->tbuflen + 1, MEMF_PUBLIC | MEMF_CLEAR);
    if (d->tbuf) memcpy(H(d->tbuf), l1, ln);
    size_t cap = ln * 2 + 64, o = 0;
    d->txt = malloc(cap);
    int lcap = 64, col = 0;
    d->lofs = malloc(sizeof(int) * (size_t)lcap);
    d->llen = malloc(sizeof(int) * (size_t)lcap);
    d->lofs[0] = 0;
    for (size_t i = 0; i <= ln; i++) {
        int c = i < ln ? (uint8_t)l1[i] : '\n';
        if (c == '\r') { if (i + 1 < ln && l1[i + 1] == '\n') continue; c = '\n'; }
        if (c == '\n' || c == '\f') {
            if (i == ln && col == 0 && d->nlines > 0) break;      /* no empty line after the last newline */
            d->llen[d->nlines] = col;
            if (col > d->maxlen) d->maxlen = col;
            d->nlines++;
            if (d->nlines >= lcap) {
                lcap *= 2;
                d->lofs = realloc(d->lofs, sizeof(int) * (size_t)lcap);
                d->llen = realloc(d->llen, sizeof(int) * (size_t)lcap);
            }
            d->lofs[d->nlines] = (int)o;
            col = 0;
            continue;
        }
        int rep = c == '\t' ? 8 - col % 8 : 1;
        if (o + (size_t)rep + 1 > cap) { cap = cap * 2 + (size_t)rep; d->txt = realloc(d->txt, cap); }
        for (int k = 0; k < rep; k++) d->txt[o++] = c == '\t' ? ' ' : c < 32 && c != 27 ? ' ' : (char)c;
        col += rep;
    }
    free(l1);
}

/* the font the text is drawn with: the window's, or topaz 8 */
static void txt_font(dto_t *d, uint32_t rp)
{
    uint32_t tf = rp ? rd32(rp + RP_FONT) : 0;
    d->fw = tf ? (int)rd16(tf + 24) : 8;
    d->fh = tf ? (int)rd16(tf + 20) : 8;
    if (d->fw <= 0) d->fw = 8;
    if (d->fh <= 0) d->fh = 8;
}

static int looks_like_text(const uint8_t *b, size_t n)
{
    if (!n) return 1;
    size_t bad = 0;
    for (size_t i = 0; i < n; i++) {
        uint8_t c = b[i];
        if (!c) return 0;
        if (c < 32 && c != '\t' && c != '\n' && c != '\r' && c != '\f' && c != 27) bad++;
    }
    return bad * 20 < n;
}

/* ---- loading ---- */

/* the picture the Workbench's main window shows: the root pattern (PTRN
   with wbp_Which 0) of ENV:Sys/wbpattern.prefs. The names match without
   regard to case, or by what follows the volume (SYS: or DH0:). */
static int wb_root_picture(uint32_t gname)
{
    size_t n;
    int err;
    uint8_t *b = dos_read_file("ENV:Sys/wbpattern.prefs", &n, &err);
    if (!b) return 0;
    char *name = host_str(gname);
    int hit = 0;
    for (size_t i = 12; !hit && i + 8 <= n; ) {
        uint32_t len = (uint32_t)b[i + 4] << 24 | (uint32_t)b[i + 5] << 16 | (uint32_t)b[i + 6] << 8 | b[i + 7];
        if (len > n - i - 8) break;
        const uint8_t *c = b + i + 8;
        if (!memcmp(b + i, "PTRN", 4) && len > 24 && (c[16] << 8 | c[17]) == 0) {
            char root[256];
            size_t k = 0;
            for (; k < len - 24 && k < sizeof root - 1 && c[24 + k]; k++) root[k] = (char)c[24 + k];
            root[k] = 0;
            const char *a = strchr(root, ':'), *z = strchr(name, ':');
            hit = root[0] && (!strcasecmp(root, name) || (a && z && !strcasecmp(a, z)));
        }
        i += 8 + len + (len & 1);
    }
    free(name); free(b);
    return hit;
}

static uint8_t *read_host_file(const char *apath, size_t *n, uint32_t *err)
{
    int e = 0;
    uint8_t *b = dos_read_file(apath, n, &e);     /* on the host or on a disk image */
    if (!b) *err = e ? (uint32_t)e : ERROR_OBJECT_NOT_FOUND;
    return b;
}

static int ag_is_guide(const uint8_t *b, size_t n);

static int sniff_fmt(const uint8_t *b, size_t n)
{
    if (n >= 12 && !memcmp(b, "FORM", 4) && !memcmp(b + 8, "ILBM", 4)) return F_ILBM;
    if (n >= 12 && !memcmp(b, "FORM", 4) && !memcmp(b + 8, "8SVX", 4)) return F_8SVX;
    if (n >= 12 && !memcmp(b, "RIFF", 4) && !memcmp(b + 8, "WAVE", 4)) return F_WAVE;
    if (n >= 4 && !memcmp(b, "GIF8", 4)) return F_GIF;
    if (n >= 8 && !memcmp(b, "\x89PNG", 4)) return pic_sniff(b, n) ? F_PNG : -1;
    if (n >= 14 && b[0] == 'B' && b[1] == 'M') return F_BMP;
    if (ag_is_guide(b, n)) return F_GUIDE;
    if (looks_like_text(b, n)) return F_ASCII;
    return -1;
}

#include "amigaguide.inc"

/* ---- the classes ---- */

static uint32_t dt_tagval(uint32_t tags, uint32_t tag, uint32_t def)
{
    for (uint32_t p = tags, t; (t = next_tag(&p));) if (rd32(t) == tag) return rd32(t + 4);
    return def;
}

/* returns 1 if something visible changed */
static int dt_set(dto_t *d, uint32_t tags)
{
    int vis = 0;
    for (uint32_t p = tags, t; (t = next_tag(&p));) {
        uint32_t v = rd32(t + 4);
        switch (rd32(t)) {
        case DTA_TopVert: d->topv = (int)v; vis = 1; break;
        case DTA_TopHoriz: d->toph = (int)v; vis = 1; break;
        case DTA_UserData: d->userdata = v; break;
        case PDTA_Remap: d->remap = v != 0; break;
        case PDTA_Screen: d->screen = v; break;
        case SDTA_Sample:
            if (d->owns_sample && d->sample) mem_free(d->sample, d->slen ? d->slen : 1);
            d->sample = v; d->owns_sample = 0;
            if (d->play) { mem_free(d->play, d->playbytes ? d->playbytes : 1); d->play = 0; }
            vis = 1;
            break;
        case SDTA_SampleLength: if (!d->owns_sample) d->slen = v; vis = 1; break;
        case SDTA_Period: d->period = v & 0xFFFF; if (d->period) d->rate = 3546895 / d->period; break;
        case SDTA_SamplesPerSec: d->rate = v; if (v) d->period = 3546895 / v; break;
        case SDTA_Volume: d->volume = v; break;
        case SDTA_Cycles: d->cycles = v; break;
        case SDTA_SignalTask: d->sigtask = v; break;
        case SDTA_SignalBit: d->sigmask = v; break;
        case SDTA_SignalBitNumber: d->sigmask = (int32_t)v >= 0 ? 1u << (v & 31) : 0; break;
        }
    }
    return vis;
}

/* the size of the contents in units (pixels, or characters and lines for text) */
static int dt_total(dto_t *d, int vert)
{
    if (d->kind == 1) return vert ? d->pic.h : d->pic.w;
    if (d->kind == 3) return vert ? d->nlines : d->maxlen;
    return vert ? 64 : 256;
}

static int dt_unit(dto_t *d, int vert)
{
    if (d->kind != 3) return 1;
    if (!d->fh) txt_font(d, 0);
    return vert ? d->fh + (d->ag ? 2 : 0) : d->fw;
}

/* the height above the contents: the row of buttons of a guide */
static int dt_bar(dto_t *d) { return d->ag ? AG_BAR(d) + 1 : 0; }

static int dt_get(dto_t *d, uint32_t tag, uint32_t store)
{
    uint32_t v;
    pic_t *p = &d->pic;
    switch (tag) {
    case DTA_Name: v = d->name; break;
    case DTA_ObjName: case DTA_Title: v = d->objname; break;
    case DTA_DataType: v = d->fmt >= 0 ? dt_type(d->fmt) : 0; break;
    case DTA_UserData: v = d->userdata; break;
    case DTA_TopVert: v = (uint32_t)d->topv; break;
    case DTA_TopHoriz: v = (uint32_t)d->toph; break;
    case DTA_TotalVert: v = (uint32_t)dt_total(d, 1); break;
    case DTA_TotalHoriz: v = (uint32_t)dt_total(d, 0); break;
    case DTA_NominalVert: v = (uint32_t)(dt_total(d, 1) * dt_unit(d, 1)); break;
    case DTA_NominalHoriz: v = (uint32_t)(dt_total(d, 0) * dt_unit(d, 0)); break;
    case DTA_VertUnit: v = (uint32_t)dt_unit(d, 1); break;
    case DTA_HorizUnit: v = (uint32_t)dt_unit(d, 0); break;
    case DTA_VisibleVert: v = (uint32_t)(((int16_t)rd16(d->o + G_HEIGHT) - dt_bar(d)) / dt_unit(d, 1)); break;
    case DTA_VisibleHoriz: v = (uint32_t)((int16_t)rd16(d->o + G_WIDTH) / dt_unit(d, 0)); break;
    case TDTA_Buffer: if (d->kind != 3) return 0; v = d->tbuf; break;
    case TDTA_BufferLen: if (d->kind != 3) return 0; v = d->tbuflen; break;
    case TDTA_WordWrap: v = 0; break;
    case DTA_Busy: case DTA_Sync: v = 0; break;
    case DTA_Methods: case DTA_TriggerMethods: return 0;
    case PDTA_ModeID: v = p->modeid ? p->modeid : 0x8000; break;
    case PDTA_BitMapHeader: if (d->kind != 1) return 0; v = d->bmhd; break;
    case PDTA_BitMap: case PDTA_ClassBitMap:
        /* after DTM_PROCLAYOUT, as in V39-V40, the BitMap laid out for the screen */
        if (d->kind != 1) return 0;
        v = d->laid_out && d->remap && d->destbm ? d->destbm : pic_srcbm(d);
        break;
    case PDTA_DestBitMap:
        if (d->kind != 1) return 0;
        /* laid out for its screen; with none given, for the Workbench's
           (the default public screen), as IPrefs expects for a backdrop */
        if (!d->destbm) pic_layout(d, d->screen);
        v = d->destbm ? d->destbm : pic_srcbm(d);
        break;
    case PDTA_ColorRegisters: if (d->kind != 1) return 0; v = d->colregs; break;
    case PDTA_CRegs: if (d->kind != 1) return 0; v = d->cregs; break;
    case PDTA_GRegs: case PDTA_ColorTable: case PDTA_ColorTable2: if (d->kind != 1) return 0; v = d->gregs; break;
    case PDTA_NumColors: case PDTA_NumAlloc: if (d->kind != 1) return 0; v = (uint32_t)(p->rgb && !p->ncolors ? 256 : p->ncolors); break;
    case PDTA_Remap: v = (uint32_t)d->remap; break;
    case PDTA_Screen: v = d->screen; break;
    case SDTA_VoiceHeader: if (d->kind != 2) return 0; v = d->vhdr; break;
    case SDTA_Sample: case SDTA_LeftSample: if (d->kind != 2) return 0; v = d->sample; break;
    case SDTA_RightSample: v = 0; break;
    case SDTA_SampleLength: v = d->slen; break;
    case SDTA_Period: case SDTA_ReplayPeriod: v = d->period; break;
    case SDTA_SamplesPerSec: v = d->rate; break;
    case SDTA_Volume: v = d->volume; break;
    case SDTA_Cycles: v = d->cycles; break;
    case SDTA_SignalTask: v = d->sigtask; break;
    case SDTA_SignalBit: v = d->sigmask; break;
    case SDTA_BitsPerSample: v = (uint32_t)(d->bits ? d->bits : 8); break;
    default: if (g_verbose) warn("datatype: no attribute $%x", tag); return 0;
    }
    if (store) wr32(store, v);
    return 1;
}

static void dto_free(dto_t *d)
{
    wall_drop(d);
    snd_stop(d);
    if (d->srcbm) gfx_free_bitmap(d->srcbm);
    if (d->destbm) gfx_free_bitmap(d->destbm);
    if (d->bmhd) mem_free(d->bmhd, 20);
    if (d->colregs) mem_free(d->colregs, 3 * 256);
    if (d->cregs) mem_free(d->cregs, 12 * 256);
    if (d->gregs) mem_free(d->gregs, 4 * 256);
    if (d->owns_sample && d->sample) mem_free(d->sample, d->slen ? d->slen : 1);
    if (d->play) mem_free(d->play, d->playbytes ? d->playbytes : 1);
    if (d->vhdr) mem_free(d->vhdr, 20);
    pic_free(&d->pic);
    txt_free(d);
    ag_free(d->ag);
    for (int i = 0; i < MAXDTO; i++) if (dtos[i] == d) dtos[i] = NULL;
    free(d);
}

static void dt_render(dto_t *d, iwin_t *iw, uint32_t rp)
{
    int x, y, w, h;
    gad_box(iw, d->o, &x, &y, &w, &h);
    if (w <= 0 || h <= 0) return;
    gscreen_t *s = iw->scr;
    if (d->kind == 1) {
        pic_t *p = &d->pic;
        int shown_w = p->w - d->toph, shown_h = p->h - d->topv;
        if (shown_w < w || shown_h < h) gfx_rp_fill(rp, x, y, x + w - 1, y + h - 1, pen(s, P_BACKGROUND), JAM2);
        pic_draw(d, rp, s, x, y, d->toph, d->topv, w, h, x, y, x + w - 1, y + h - 1);
    } else if (d->kind == 2) {                       /* the waveform */
        gfx_rp_fill(rp, x, y, x + w - 1, y + h - 1, pen(s, P_BACKGROUND), JAM2);
        int mid = y + h / 2;
        gfx_rp_line(rp, x, mid, x + w - 1, mid, pen(s, P_SHADOW), JAM1);
        for (int i = 0; d->sample && d->slen && i < w; i++) {
            uint32_t a = (uint32_t)((uint64_t)i * d->slen / (uint32_t)w), b = (uint32_t)((uint64_t)(i + 1) * d->slen / (uint32_t)w);
            int lo = 0, hi = 0;
            for (uint32_t k = a; k < b || k == a; k++) {
                int v = (int8_t)rd8(d->sample + k);
                if (v < lo) lo = v;
                if (v > hi) hi = v;
                if (k + 1 >= d->slen) break;
            }
            gfx_rp_line(rp, x + i, mid - hi * (h / 2 - 1) / 128, x + i, mid - lo * (h / 2 - 1) / 128, pen(s, P_FILL), JAM1);
        }
    } else if (d->kind == 3 && d->ag) {
        txt_font(d, rp);
        ag_render(d, s, rp, x, y, w, h);
    } else if (d->kind == 3) {                       /* the lines from TopVert, the columns from TopHoriz */
        txt_font(d, rp);
        uint32_t tf = rd32(rp + RP_FONT);
        gfx_rp_fill(rp, x, y, x + w - 1, y + h - 1, pen(s, P_BACKGROUND), JAM2);
        int rows = h / d->fh, cols = (w + d->fw - 1) / d->fw;
        for (int r = 0; r < rows; r++) {
            int ln = d->topv + r;
            if (ln < 0) continue;
            if (ln >= d->nlines) break;
            int n = d->llen[ln] - d->toph;
            if (n > cols) n = cols;
            if (n <= 0) continue;
            const uint8_t *t = (const uint8_t *)d->txt + d->lofs[ln] + d->toph;
            while (n > 0 && gfx_text_width(tf, t, n) > w) n--;    /* proportional fonts: what fits */
            if (n > 0) gfx_rp_text_font(rp, tf, x, y + r * d->fh, t, n, pen(s, P_TEXT), 0, JAM1, 0);
        }
    }
}

/* tell the application where the contents are now (after a layout, or a
 * guide gone to another node), and draw them */
static void dt_sync(dto_t *d, uint32_t o, uint32_t gi, int draw)
{
    int x, y, w = 0, h = 0;
    iwin_t *iw = win_with_gadget(o);
    if (iw) gad_box(iw, o, &x, &y, &w, &h);
    if (d->ag && d->fw) ag_wrap(d, (w - 4) / d->fw);
    int uv = dt_unit(d, 1), uh = dt_unit(d, 0);
    uint32_t pairs[] = { GA_ID, rd16(o + G_GADGETID), DTA_TopVert, (uint32_t)d->topv,
                         DTA_VisibleVert, (uint32_t)((h - dt_bar(d)) / uv), DTA_TotalVert, (uint32_t)dt_total(d, 1),
                         DTA_TopHoriz, (uint32_t)d->toph, DTA_VisibleHoriz, (uint32_t)(w / uh),
                         DTA_TotalHoriz, (uint32_t)dt_total(d, 0), DTA_VertUnit, (uint32_t)uv,
                         DTA_HorizUnit, (uint32_t)uh, d->objname ? DTA_Title : 1u /* TAG_IGNORE */, d->objname,
                         DTA_Busy, 0, DTA_Sync, 1 };
    bo_notify(o, gi, 0, pairs, (int)(sizeof pairs / sizeof *pairs / 2));
    if (iw && draw) { render_gadget(iw, o); gfx_after_draw(); }   /* as the layout task does */
}

static uint32_t dt_dispatch(int id, uint32_t cl, uint32_t o, uint32_t msg)
{
    uint32_t m = rd32(msg);
    dto_t *d = m == OM_NEW ? NULL : dto_of(o);
    switch (m) {
    case OM_NEW: {
        uint32_t ob = bo_super(cl, o, msg);
        if (!ob) return 0;
        if (id != BC_DT && !dto_of(ob)) {             /* the format subclasses pass through: one record */
            int slot = -1;
            for (int i = 0; i < MAXDTO; i++) if (!dtos[i]) { slot = i; break; }
            if (slot < 0) return ob;
            d = calloc(1, sizeof *d);
            d->o = ob;
            d->fmt = dt_class_fmt(bo_builtin(o));
            d->kind = id == BC_SNDDT || (d->fmt >= 0 && dtfmt[d->fmt].group == GID_SOUND) ? 2 :
                      id == BC_TEXTDT || (d->fmt >= 0 && dtfmt[d->fmt].group == GID_TEXT) ? 3 : 1;
            d->remap = 1;
            d->handle = -1;
            d->cycles = 1; d->volume = 64; d->rate = 8363; d->period = 3546895 / 8363;
            dtos[slot] = d;
            dt_set(d, rd32(msg + 4));
        }
        return ob;
    }
    case OM_DISPOSE:
        if (d && id == BC_DT) dto_free(d);             /* the base class, last before gadgetclass */
        return bo_super(cl, o, msg);
    case OM_SET: case OM_UPDATE: {
        uint32_t r = bo_super(cl, o, msg);
        if (d && id == BC_DT) r |= (uint32_t)dt_set(d, rd32(msg + 4));
        return r;
    }
    case OM_GET:
        if (d && id == BC_DT && dt_get(d, rd32(msg + 4), rd32(msg + 8))) return 1;
        return bo_super(cl, o, msg);
    }
    if (id != BC_DT) return bo_super(cl, o, msg);   /* everything else is datatypesclass's */
    if (!d) return bo_super(cl, o, msg);
    switch (m) {
    case GM_RENDER: {
        iwin_t *iw = win_with_gadget(o);
        if (iw) dt_render(d, iw, rd32(msg + 8));
        return 0;
    }
    case GM_LAYOUT: case DTM_PROCLAYOUT: case DTM_ASYNCLAYOUT: {
        uint32_t gi = rd32(msg + 4);
        if (d->kind == 1) pic_layout(d, gi ? rd32(gi) : 0);
        if (d->kind == 3) txt_font(d, gi ? rd32(gi + 12) : 0);
        if (gi) dt_sync(d, o, gi, m != DTM_PROCLAYOUT);
        return 1;
    }
    case GM_HITTEST: return GMR_GADGETHIT;
    case GM_GOACTIVE:
        if (d->kind == 2) snd_play(d);
        if (d->ag) {                                   /* a button or a link of a guide */
            uint32_t gi = rd32(msg + 4);
            iwin_t *iw = gi ? find_win(rd32(gi + 4)) : win_with_gadget(o);
            if (iw) {
                int x, y, w, h;
                gad_box(iw, o, &x, &y, &w, &h);
                int mx = (int16_t)rd16(iw->win + W_MOUSEX) - x, my = (int16_t)rd16(iw->win + W_MOUSEY) - y;
                if (ag_click(d, rd32(iw->rp + RP_FONT), mx, my, w) && gi) dt_sync(d, o, gi, 1);
            }
        }
        return GMR_NOREUSE;
    case GM_HANDLEINPUT: return GMR_NOREUSE;
    case DTM_TRIGGER: {
        uint32_t f = rd32(msg + 8) & 0xFFFF;
        if (d->kind == 2) {
            if (f == STM_PLAY || f == STM_RESUME) snd_play(d);
            else if (f == STM_STOP || f == STM_PAUSE) snd_stop(d);
        }
        return 0;
    }
    case DTM_DRAW: {                                   /* DrawDTObject */
        uint32_t rp = rd32(msg + 4);
        int x = (int32_t)rd32(msg + 8), y = (int32_t)rd32(msg + 12), w = (int32_t)rd32(msg + 16), h = (int32_t)rd32(msg + 20);
        if (d->kind == 1) pic_draw(d, rp, NULL, x, y, (int32_t)rd32(msg + 24), (int32_t)rd32(msg + 28), w, h, x, y, x + w - 1, y + h - 1);
        return 1;
    }
    case PDTM_READPIXELARRAY: case PDTM_WRITEPIXELARRAY: {
        if (d->kind != 1) return 0;
        pic_t *p = &d->pic;
        uint32_t buf = rd32(msg + 4), fmt = rd32(msg + 8), mod = rd32(msg + 12);
        int l = (int)rd32(msg + 16), t = (int)rd32(msg + 20), w = (int)rd32(msg + 24), h = (int)rd32(msg + 28);
        int bpp = fmt == 0 ? 3 : fmt >= 3 ? 1 : 4;
        for (int j = 0; j < h; j++)
            for (int i = 0; i < w; i++) {
                int px = l + i, py = t + j;
                if (px < 0 || py < 0 || px >= p->w || py >= p->h) continue;
                uint32_t a = buf + (uint32_t)j * mod + (uint32_t)(i * bpp);
                size_t k = (size_t)py * p->w + px;
                if (m == PDTM_READPIXELARRAY) {
                    uint32_t col = p->rgb ? p->rgb[k] : p->pal[p->pens[k]];
                    switch (fmt) {
                    case 0: wr8(a, col >> 16); wr8(a + 1, col >> 8); wr8(a + 2, col); break;
                    case 1: wr32(a, col << 8 | 0xFF); break;
                    case 2: wr32(a, 0xFF000000u | col); break;
                    case 3: wr8(a, p->pens ? p->pens[k] : 0); break;
                    case 4: wr8(a, (((col >> 16) & 255) * 77 + ((col >> 8) & 255) * 151 + (col & 255) * 28) >> 8); break;
                    }
                } else {
                    uint32_t col = fmt == 0 ? (uint32_t)rd8(a) << 16 | rd8(a + 1) << 8 | rd8(a + 2) :
                                   fmt == 1 ? rd32(a) >> 8 : fmt == 2 ? rd32(a) & 0xFFFFFF : fmt == 4 ? rd8(a) * 0x010101u : 0;
                    if (fmt == 3 && p->pens) p->pens[k] = (uint8_t)rd8(a);
                    else if (p->rgb) p->rgb[k] = col;
                }
            }
        return 1;
    }
    case DTM_FRAMEBOX: {                               /* struct FrameInfo: what the object needs */
        /* the FrameInfo to fill: dtf_FrameInfo, or with FRAMEF_SPECIFY dtf_ContentsInfo (MultiView
         * passes only that one and leaves dtf_FrameInfo uninitialised) */
        uint32_t a = rd32(msg + 8), b = rd32(msg + 12), fi = rd32(msg + 20) & 1 ? a : b;
        if (fi < 0x400 || (fi & 1) || !mem_valid(fi, 36)) fi = fi == a ? b : a;
        if (fi < 0x400 || (fi & 1) || !mem_valid(fi, 36)) return 0;
        pic_t *p = &d->pic;
        int tc = p->rgb != NULL;
        for (int i = 0; i < 36; i += 4) wr32(fi + (uint32_t)i, 0);
        wr32(fi, d->kind == 1 ? (p->modeid ? p->modeid : 0x8000) : 0);
        wr16(fi + 4, 44); wr16(fi + 6, 44);
        wr8(fi + 8, tc ? 8 : 4); wr8(fi + 9, tc ? 8 : 4); wr8(fi + 10, tc ? 8 : 4);
        wr32(fi + 12, (uint32_t)(dt_total(d, 0) * dt_unit(d, 0)));
        wr32(fi + 16, (uint32_t)(dt_total(d, 1) * dt_unit(d, 1)));
        wr32(fi + 20, d->kind == 1 ? (uint32_t)(tc ? 24 : p->depth > 8 ? 8 : p->depth) : 1);
        wr32(fi + 32, d->kind == 1 ? (tc ? 0 : 4u) | 2u : d->kind == 3 ? 2u : 0);   /* FIF_REMAPPABLE, FIF_SCROLLABLE */
        return 1;
    }
    case DTM_REMOVEDTOBJECT: case DTM_SELECT: case DTM_CLEARSELECTED:
    case DTM_COPY: case DTM_PRINT: case DTM_WRITE: case DTM_GOTO:
        return 0;
    }
    return bo_super(cl, o, msg);
}

/* ---- datatypes.library ---- */

static uint32_t dt_strings(uint32_t id)
{
    static struct { uint32_t id; const char *s; uint32_t g; } tab[] = {
        { 2000, "Unknown data type", 0 }, { 2001, "Couldn't save", 0 }, { 2002, "Couldn't open", 0 },
        { 2003, "Couldn't send message", 0 }, { 2004, "Couldn't open clipboard", 0 }, { 2006, "Unknown compression", 0 },
        { 2007, "Not enough data", 0 }, { 2008, "Invalid data", 0 }, { 2009, "Not available", 0 },
        { 2101, "Play", 0 }, { 2102, "Stop", 0 }, { 2103, "Pause", 0 },
    };
    for (unsigned i = 0; i < sizeof tab / sizeof *tab; i++)
        if (tab[i].id == id) { if (!tab[i].g) tab[i].g = guest_strdup(tab[i].s); return tab[i].g; }
    static uint32_t empty;
    if (!empty) empty = guest_strdup("");
    return empty;
}

NATIVE(dt_GetDTString) { D(0) = dt_strings(D(0)); return 0; }

static uint32_t new_dt_object(int f, uint32_t tags)
{
    bo_init();
    uint32_t cl = bo_class[dtfmt[f].bc];
    uint32_t w[3] = { OM_NEW, tags, 0 }, msg = bo_msg(3, w);
    uint32_t o = bo_call(cl, cl, msg);
    bo_msg_free(msg);
    return o;
}

NATIVE(dt_NewDTObjectA)
{
    uint32_t name = D(0), tags = A(0);
    uint32_t stype = dt_tagval(tags, DTA_SourceType, DTST_FILE), group = dt_tagval(tags, DTA_GroupID, 0);
    D(0) = 0;
    uint8_t *data = NULL;
    size_t n = 0;
    uint32_t err = 0;
    char *hname = name ? host_str(name) : NULL;
    if (stype == DTST_FILE) {
        if (!hname) { dos_ioerr_set(ERROR_OBJECT_NOT_FOUND); return 0; }
        data = read_host_file(hname, &n, &err);
        if (!data) { free(hname); dos_ioerr_set(err); return 0; }
    } else if (stype == DTST_MEMORY) {
        uint32_t a = dt_tagval(tags, DTA_SourceAddress, 0), sz = dt_tagval(tags, DTA_SourceSize, 0);
        if (!a || !sz || !mem_valid(a, sz)) { free(hname); dos_ioerr_set(DTERROR_INVALID_DATA); return 0; }
        data = malloc(sz);
        memcpy(data, H(a), sz);
        n = sz;
    } else if (stype == DTST_RAM) {                    /* an empty object of the group asked for */
        int f = group == GID_SOUND ? F_8SVX : group == GID_TEXT ? F_ASCII : F_ILBM;
        bo_init();
        uint32_t base = bo_class[group == GID_SOUND ? BC_SNDDT : group == GID_TEXT ? BC_TEXTDT : BC_PICDT];
        uint32_t w[3] = { OM_NEW, tags, 0 }, msg = bo_msg(3, w);
        uint32_t o = bo_call(base, base, msg);
        bo_msg_free(msg);
        dto_t *d = dto_of(o);
        if (d) { d->fmt = f; if (hname) d->name = guest_strdup(hname); }
        free(hname);
        D(0) = o;
        return 0;
    } else { free(hname); dos_ioerr_set(DTERROR_NOT_AVAILABLE); return 0; }
    int f = sniff_fmt(data, n);
    if (f < 0) { free(data); free(hname); dos_ioerr_set(DTERROR_UNKNOWN_DATATYPE); return 0; }
    if (group && dtfmt[f].group != group) { free(data); free(hname); dos_ioerr_set(ERROR_OBJECT_WRONG_TYPE); return 0; }
    pic_t pic;
    snd_t snd;
    if (dtfmt[f].group == GID_TEXT) {
        uint32_t o = new_dt_object(f, tags);
        dto_t *d = dto_of(o);
        if (!d) { free(data); free(hname); dos_ioerr_set(ERROR_NO_FREE_STORE); return 0; }
        d->fmt = f;
        txt_load(d, data, n);
        if (f == F_GUIDE) {
            d->ag = ag_new(hname, data, n);
            txt_font(d, 0);
            ag_wrap(d, 76);
        }
        free(data);
        if (hname) {
            d->name = guest_strdup(hname);
            const char *b = strrchr(hname, '/');
            if (!b) b = strrchr(hname, ':');
            d->objname = guest_strdup(b ? b + 1 : hname);
        }
        free(hname);
        dt_set(d, tags);
        D(0) = o;
        return 0;
    }
    if (dtfmt[f].group == GID_PICTURE ? pic_load(data, n, &pic) : snd_load(data, n, &snd)) {
        if (g_verbose) warn("NewDTObject: %s", dtfmt[f].group == GID_PICTURE ? pic.err : snd.err);
        free(data); free(hname);
        dos_ioerr_set(DTERROR_INVALID_DATA);
        return 0;
    }
    free(data);
    uint32_t o = new_dt_object(f, tags);
    dto_t *d = dto_of(o);
    if (!d) {
        if (dtfmt[f].group == GID_PICTURE) pic_free(&pic); else snd_free(&snd);
        free(hname);
        dos_ioerr_set(ERROR_NO_FREE_STORE);
        return 0;
    }
    d->fmt = f;
    if (hname) {
        d->name = guest_strdup(hname);
        const char *b = strrchr(hname, '/');
        if (!b) b = strrchr(hname, ':');
        d->objname = guest_strdup(b ? b + 1 : hname);
    }
    free(hname);
    if (dtfmt[f].group == GID_PICTURE) {
        d->pic = pic;
        pic_structs(d);
        if (pic.w >= 640 && d->name && wb_root_picture(d->name)) {   /* the Workbench's wallpaper */
            uint32_t *rgb = pic.rgb;
            if (!rgb && (rgb = malloc((size_t)pic.w * pic.h * 4)))
                for (size_t i = 0; i < (size_t)pic.w * pic.h; i++) rgb[i] = pic.pal[pic.pens[i]];
            if (rgb) wall_set(d, rgb, pic.w, pic.h);
            if (rgb != pic.rgb) free(rgb);
        }
    } else { snd_from(d, &snd); snd_free(&snd); }
    dt_set(d, tags);
    D(0) = o;
    return 0;
}

NATIVE(dt_DisposeDTObject)
{
    if (A(0)) { uint32_t w[1] = { OM_DISPOSE }; bo_do_n(A(0), 1, w); }
    return 0;
}

NATIVE(dt_GetDTAttrsA)
{
    uint32_t o = A(0), tags = A(2), n = 0;
    for (uint32_t p = tags, t; o && (t = next_tag(&p));) {
        uint32_t w[3] = { OM_GET, rd32(t), rd32(t + 4) };
        if (bo_do_n(o, 3, w)) n++;
    }
    D(0) = n;
    return 0;
}

NATIVE(dt_SetDTAttrsA)
{
    uint32_t o = A(0), win = A(1);
    iwin_t *iw = win ? find_win(win) : NULL;
    uint32_t w[3] = { OM_SET, A(3), iw ? gad_info(iw) : 0 };
    D(0) = o ? bo_do_n(o, 3, w) : 0;
    if (iw && D(0) && win_with_gadget(o)) { render_gadget(iw, o); gfx_after_draw(); }
    return 0;
}

static void dt_layout_in(uint32_t o, iwin_t *iw)
{
    uint32_t w[3] = { GM_LAYOUT, iw ? gad_info(iw) : 0, 1 };
    bo_do_n(o, 3, w);
}

NATIVE(dt_AddDTObject)
{
    uint32_t win = A(0), o = A(2);
    iwin_t *iw = find_win(win);
    D(0) = (uint32_t)-1;
    if (!iw || !o) return 0;
    D(0) = add_glist(win, o, (int16_t)D(0), 1, 0);
    dt_layout_in(o, iw);
    return 0;
}

NATIVE(dt_RemoveDTObject)
{
    D(0) = A(1) ? remove_glist(A(0), A(1), 1) : (uint32_t)-1;
    dto_t *d = dto_of(A(1));
    if (d) snd_stop(d);
    return 0;
}

NATIVE(dt_RefreshDTObjectA)
{
    iwin_t *iw = find_win(A(1));
    if (iw && A(0)) { render_gadget(iw, A(0)); gfx_after_draw(); }
    return 0;
}

NATIVE(dt_DoAsyncLayout)
{
    uint32_t o = A(0), gpl = A(1);
    if (o) {
        uint32_t w[3] = { DTM_PROCLAYOUT, gpl ? rd32(gpl + 4) : 0, 1 };
        bo_do_n(o, 3, w);
    }
    D(0) = 1;
    return 0;
}

NATIVE(dt_DoDTMethodA)
{
    uint32_t o = A(0), win = A(1), msg = A(3);
    D(0) = 0;
    if (!o || !msg) return 0;
    uint32_t m = rd32(msg);
    iwin_t *iw = win ? find_win(win) : NULL;
    /* the methods with a GadgetInfo in their second field */
    if (iw && (m <= GM_LAYOUT || m == DTM_PROCLAYOUT || m == DTM_ASYNCLAYOUT || m == DTM_TRIGGER || m == DTM_FRAMEBOX ||
               m == DTM_SELECT || m == DTM_CLEARSELECTED || m == DTM_COPY || m == DTM_GOTO))
        wr32(msg + 4, gad_info(iw));
    D(0) = bo_do(o, msg);
    if (iw && m == DTM_PROCLAYOUT && win_with_gadget(o)) { render_gadget(iw, o); gfx_after_draw(); }
    return 0;
}

static uint32_t dt_methods_pic, dt_methods_snd, dt_methods_txt, dt_trig_snd;

NATIVE(dt_GetDTMethods)
{
    dto_t *d = dto_of(A(0));
    if (!dt_methods_pic) {
        static const uint32_t pm[] = { OM_NEW, OM_GET, OM_SET, OM_UPDATE, OM_DISPOSE, GM_LAYOUT, GM_HITTEST, GM_RENDER,
                                       DTM_PROCLAYOUT, DTM_ASYNCLAYOUT, DTM_DRAW, PDTM_READPIXELARRAY, PDTM_WRITEPIXELARRAY, 0xFFFFFFFFu };
        static const uint32_t sm[] = { OM_NEW, OM_GET, OM_SET, OM_UPDATE, OM_DISPOSE, GM_LAYOUT, GM_HITTEST, GM_RENDER,
                                       GM_GOACTIVE, DTM_PROCLAYOUT, DTM_TRIGGER, 0xFFFFFFFFu };
        dt_methods_pic = mem_alloc(sizeof pm, MEMF_PUBLIC);
        for (unsigned i = 0; i < sizeof pm / 4; i++) wr32(dt_methods_pic + 4 * i, pm[i]);
        dt_methods_snd = mem_alloc(sizeof sm, MEMF_PUBLIC);
        for (unsigned i = 0; i < sizeof sm / 4; i++) wr32(dt_methods_snd + 4 * i, sm[i]);
        static const uint32_t tm[] = { OM_NEW, OM_GET, OM_SET, OM_UPDATE, OM_DISPOSE, GM_LAYOUT, GM_HITTEST, GM_RENDER,
                                       DTM_PROCLAYOUT, DTM_ASYNCLAYOUT, 0xFFFFFFFFu };
        dt_methods_txt = mem_alloc(sizeof tm, MEMF_PUBLIC);
        for (unsigned i = 0; i < sizeof tm / 4; i++) wr32(dt_methods_txt + 4 * i, tm[i]);
    }
    D(0) = !d ? 0 : d->kind == 2 ? dt_methods_snd : d->kind == 3 ? dt_methods_txt : dt_methods_pic;
    return 0;
}

NATIVE(dt_GetDTTriggerMethods)
{
    dto_t *d = dto_of(A(0));
    if (!dt_trig_snd) {                                /* struct DTMethod { Label, Command, Method } */
        dt_trig_snd = mem_alloc(12 * 3, MEMF_PUBLIC | MEMF_CLEAR);
        wr32(dt_trig_snd, dt_strings(2101)); wr32(dt_trig_snd + 4, guest_strdup("PLAY")); wr32(dt_trig_snd + 8, STM_PLAY);
        wr32(dt_trig_snd + 12, dt_strings(2102)); wr32(dt_trig_snd + 16, guest_strdup("STOP")); wr32(dt_trig_snd + 20, STM_STOP);
    }
    D(0) = d && d->kind == 2 ? dt_trig_snd : 0;
    return 0;
}

NATIVE(dt_ObtainDataTypeA)
{
    uint32_t type = D(0), handle = A(0);
    uint8_t *data = NULL;
    size_t n = 0;
    D(0) = 0;
    if (type == DTST_FILE) {
        const char *p = dos_lock_path(handle);
        if (g_verbose) warn("ObtainDataType: lock $%x -> %s", handle, p ? p : "(not on the host)");
        FILE *fp = p ? fopen(p, "rb") : NULL;
        if (!fp) { dos_ioerr_set(ERROR_OBJECT_NOT_FOUND); return 0; }
        data = malloc(64);
        n = fread(data, 1, 64, fp);
        fclose(fp);
    } else if (type == DTST_MEMORY || type == DTST_RAM) {
        uint32_t tags = A(1), a = dt_tagval(tags, DTA_SourceAddress, handle), sz = dt_tagval(tags, DTA_SourceSize, 64);
        if (!a || !mem_valid(a, sz < 64 ? sz : 64)) { dos_ioerr_set(DTERROR_INVALID_DATA); return 0; }
        n = sz < 64 ? sz : 64;
        data = malloc(n);
        memcpy(data, H(a), n);
    }
    int f = data ? sniff_fmt(data, n) : -1;
    free(data);
    if (f < 0) { dos_ioerr_set(DTERROR_UNKNOWN_DATATYPE); return 0; }
    D(0) = dt_type(f);
    return 0;
}

NATIVE(dt_FindMethod)
{
    uint32_t p = A(0), id = A(1);
    D(0) = 0;
    for (int i = 0; p && i < 1024; i++, p += 4) {
        uint32_t v = rd32(p);
        if (v == 0xFFFFFFFFu) break;
        if (v == id) { D(0) = p; break; }
    }
    return 0;
}

NATIVE(dt_FindTriggerMethod)
{
    uint32_t p = A(0), cmd = A(1), method = D(0);
    char *want = cmd ? host_str(cmd) : NULL;
    D(0) = 0;
    for (int i = 0; p && i < 256 && rd32(p); i++, p += 12) {
        int ok = 1;
        if (want) { char *c2 = host_str(rd32(p + 4)); ok = !strcasecmp(c2, want); free(c2); }
        if (ok && (method == 0xFFFFFFFFu || rd32(p + 8) == method)) { D(0) = p; break; }
    }
    free(want);
    return 0;
}

NATIVE(dt_GetDTTriggerMethodDataFlags) { D(0) = D(0) & 0x00FF0000u; return 0; }

NATIVE(i_Nop_dt) { return 0; }
NATIVE(i_Zero_dt) { D(0) = 0; return 0; }

static const native_def_t dt_natives[] = {
    { "ObtainDataTypeA", dt_ObtainDataTypeA }, { "ReleaseDataType", i_Nop_dt },
    { "NewDTObjectA", dt_NewDTObjectA }, { "DisposeDTObject", dt_DisposeDTObject },
    { "SetDTAttrsA", dt_SetDTAttrsA }, { "GetDTAttrsA", dt_GetDTAttrsA }, { "AddDTObject", dt_AddDTObject },
    { "RefreshDTObjectA", dt_RefreshDTObjectA }, { "DoAsyncLayout", dt_DoAsyncLayout }, { "DoDTMethodA", dt_DoDTMethodA },
    { "RemoveDTObject", dt_RemoveDTObject }, { "GetDTMethods", dt_GetDTMethods }, { "GetDTTriggerMethods", dt_GetDTTriggerMethods },
    { "PrintDTObjectA", i_Zero_dt }, { "GetDTString", dt_GetDTString }, { "FindMethod", dt_FindMethod },
    { "FindTriggerMethod", dt_FindTriggerMethod }, { "CopyDTMethods", i_Zero_dt }, { "CopyDTTriggerMethods", i_Zero_dt },
    { "FreeDTMethods", i_Nop_dt }, { "GetDTTriggerMethodDataFlags", dt_GetDTTriggerMethodDataFlags },
    { "SaveDTObjectA", i_Zero_dt }, { "StartDragSelect", i_Zero_dt },
    { 0, 0 }
};
