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
#define DTERROR_UNKNOWN_DATATYPE 2000
#define DTERROR_COULDNT_OPEN 2002
#define DTERROR_INVALID_DATA 2008
#define DTERROR_NOT_AVAILABLE 2009
#define ERROR_OBJECT_NOT_FOUND 205
#define ERROR_OBJECT_WRONG_TYPE 212
#define ERROR_NO_FREE_STORE 103

/* the datatypes known here: header data for struct DataType */
enum { F_ILBM, F_PNG, F_GIF, F_BMP, F_8SVX, F_WAVE, F_N };
static const struct { const char *name, *base, *cls; uint32_t group, id; int bc; } dtfmt[F_N] = {
    { "ILBM", "ilbm", "ilbm.datatype", GID_PICTURE, 0x494C424Du, BC_ILBMDT },
    { "PNG", "png", "png.datatype", GID_PICTURE, 0x504E4720u, BC_PNGDT },
    { "GIF", "gif", "gif.datatype", GID_PICTURE, 0x47494620u, BC_GIFDT },
    { "BMP", "bmp", "bmp.datatype", GID_PICTURE, 0x424D5020u, BC_BMPDT },
    { "8SVX", "8svx", "8svx.datatype", GID_SOUND, 0x38535658u, BC_8SVXDT },
    { "WAVE", "wave", "wave.datatype", GID_SOUND, 0x57415645u, BC_WAVEDT },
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
    wr16(h + 28, f >= F_8SVX || f == F_ILBM ? 2 : 0);              /* DTF_IFF / DTF_BINARY */
    dt_types[f] = t;
    return t;
}

typedef struct dto {
    uint32_t o;
    int kind;                         /* 1 picture, 2 sound */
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
    else gfx_rp_pixels(rp, 0, 0, p->w, p->h, NULL, p->pens, NULL, p->w, 0, 0, p->w - 1, p->h - 1);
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
    gscreen_t *s = d->screen ? find_screen(d->screen) : NULL;
    if (!s) return;
    if (d->destbm) { gfx_free_bitmap(d->destbm); d->destbm = 0; }
    uint32_t sbm = s->guest + S_BITMAP;
    int depth = s->truecolor ? s->truecolor : d->remap ? s->depth : (p->depth > 8 ? 8 : p->depth);
    d->destbm = gfx_alloc_bitmap((uint32_t)p->w, (uint32_t)p->h, (uint32_t)depth, 1, s->truecolor ? sbm : 0);
    if (d->destbm) pic_draw(d, bm_rastport(d->destbm), s, 0, 0, 0, 0, p->w, p->h, 0, 0, p->w - 1, p->h - 1);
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

/* ---- loading ---- */

static uint8_t *read_host_file(const char *apath, size_t *n, uint32_t *err)
{
    int e = 0;
    uint8_t *b = dos_read_file(apath, n, &e);     /* on the host or on a disk image */
    if (!b) *err = e ? (uint32_t)e : ERROR_OBJECT_NOT_FOUND;
    return b;
}

static int sniff_fmt(const uint8_t *b, size_t n)
{
    if (n >= 12 && !memcmp(b, "FORM", 4) && !memcmp(b + 8, "ILBM", 4)) return F_ILBM;
    if (n >= 12 && !memcmp(b, "FORM", 4) && !memcmp(b + 8, "8SVX", 4)) return F_8SVX;
    if (n >= 12 && !memcmp(b, "RIFF", 4) && !memcmp(b + 8, "WAVE", 4)) return F_WAVE;
    if (n >= 4 && !memcmp(b, "GIF8", 4)) return F_GIF;
    if (n >= 8 && !memcmp(b, "\x89PNG", 4)) return pic_sniff(b, n) ? F_PNG : -1;
    if (n >= 14 && b[0] == 'B' && b[1] == 'M') return F_BMP;
    return -1;
}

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

static int dt_get(dto_t *d, uint32_t tag, uint32_t store)
{
    uint32_t v;
    pic_t *p = &d->pic;
    switch (tag) {
    case DTA_Name: v = d->name; break;
    case DTA_ObjName: v = d->objname; break;
    case DTA_DataType: v = d->fmt >= 0 ? dt_type(d->fmt) : 0; break;
    case DTA_UserData: v = d->userdata; break;
    case DTA_TopVert: v = (uint32_t)d->topv; break;
    case DTA_TopHoriz: v = (uint32_t)d->toph; break;
    case DTA_TotalVert: case DTA_NominalVert: v = d->kind == 1 ? (uint32_t)p->h : 64; break;
    case DTA_TotalHoriz: case DTA_NominalHoriz: v = d->kind == 1 ? (uint32_t)p->w : 256; break;
    case DTA_VertUnit: case DTA_HorizUnit: v = 1; break;
    case DTA_VisibleVert: v = (uint32_t)(int16_t)rd16(d->o + G_HEIGHT); break;
    case DTA_VisibleHoriz: v = (uint32_t)(int16_t)rd16(d->o + G_WIDTH); break;
    case DTA_Busy: case DTA_Sync: v = 0; break;
    case DTA_Methods: case DTA_TriggerMethods: return 0;
    case PDTA_ModeID: v = p->modeid ? p->modeid : 0x8000; break;
    case PDTA_BitMapHeader: if (d->kind != 1) return 0; v = d->bmhd; break;
    case PDTA_BitMap: case PDTA_ClassBitMap: if (d->kind != 1) return 0; v = pic_srcbm(d); break;
    case PDTA_DestBitMap:
        if (d->kind != 1) return 0;
        if (!d->destbm && d->screen) pic_layout(d, d->screen);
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
    }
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
            d->kind = id == BC_SNDDT || (d->fmt >= 0 && dtfmt[d->fmt].group == GID_SOUND) ? 2 : 1;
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
        if (gi) {                                      /* tell the application: layout done (DTA_Sync) */
            pic_t *p = &d->pic;
            int x, y, w = 0, h = 0;
            iwin_t *iw = win_with_gadget(o);
            if (iw) gad_box(iw, o, &x, &y, &w, &h);
            uint32_t pairs[] = { GA_ID, rd16(o + G_GADGETID), DTA_TopVert, (uint32_t)d->topv,
                                 DTA_VisibleVert, (uint32_t)h, DTA_TotalVert, d->kind == 1 ? (uint32_t)p->h : 64,
                                 DTA_TopHoriz, (uint32_t)d->toph, DTA_VisibleHoriz, (uint32_t)w,
                                 DTA_TotalHoriz, d->kind == 1 ? (uint32_t)p->w : 256, DTA_Busy, 0, DTA_Sync, 1 };
            bo_notify(o, gi, 0, pairs, (int)(sizeof pairs / sizeof *pairs / 2));
            if (iw && m != DTM_PROCLAYOUT) { render_gadget(iw, o); gfx_after_draw(); }   /* as the layout task does */
        }
        return 1;
    }
    case GM_HITTEST: return GMR_GADGETHIT;
    case GM_GOACTIVE:
        if (d->kind == 2) snd_play(d);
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
        wr32(fi + 12, d->kind == 1 ? (uint32_t)p->w : 256);
        wr32(fi + 16, d->kind == 1 ? (uint32_t)p->h : 64);
        wr32(fi + 20, d->kind == 1 ? (uint32_t)(tc ? 24 : p->depth > 8 ? 8 : p->depth) : 1);
        wr32(fi + 32, d->kind == 1 ? (tc ? 0 : 4u) | 2u : 0);   /* FIF_REMAPPABLE, FIF_SCROLLABLE */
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
        int f = group == GID_SOUND ? F_8SVX : F_ILBM;
        bo_init();
        uint32_t base = bo_class[group == GID_SOUND ? BC_SNDDT : BC_PICDT];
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
    if (dtfmt[f].group == GID_PICTURE) { d->pic = pic; pic_structs(d); }
    else { snd_from(d, &snd); snd_free(&snd); }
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
    D(0) = add_glist(win, o, (int16_t)D(0), 1);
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

static uint32_t dt_methods_pic, dt_methods_snd, dt_trig_snd;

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
    }
    D(0) = !d ? 0 : d->kind == 2 ? dt_methods_snd : dt_methods_pic;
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
