/* iffparse.library and datatypes.library: an ILBM and an 8SVX written
 * with iffparse and read back (PropChunk/StopChunk and step by step), then
 * pictures (ILBM, PNG, GIF, BMP) and sounds (8SVX, WAV) loaded through the
 * datatypes, drawn in a window on a 24-bit screen and played; a UTF-8 text
 * file read through ascii.datatype as Latin-1 lines. */
#include <exec/types.h>
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <libraries/iffparse.h>
#include <datatypes/datatypes.h>
#include <datatypes/datatypesclass.h>
#include <datatypes/pictureclass.h>
#include <datatypes/soundclass.h>
#include <datatypes/textclass.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/iffparse.h>
#include <proto/datatypes.h>
#include <clib/alib_protos.h>
#define CLIB_CYBERGRAPHICS_PROTOS_H
#include <proto/cybergraphics.h>
#include <stdio.h>
#include <string.h>

struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;
struct Library *IFFParseBase, *DataTypesBase, *CyberGfxBase;

static ULONG leggi(struct Window *w, int x, int y) { return ReadRGBPixel(w->RPort, x, y) & 0xFFFFFF; }

#define W 64
#define H 32

static void scrivi_ilbm(const char *nome)
{
    struct IFFHandle *iff = AllocIFF();
    struct BitMapHeader bmhd;
    static UBYTE cmap[8 * 3];
    static UBYTE riga[3][W / 8];
    int i, y, p;
    iff->iff_Stream = Open(nome, MODE_NEWFILE);
    InitIFFasDOS(iff);
    OpenIFF(iff, IFFF_WRITE);
    PushChunk(iff, ID_ILBM, ID_FORM, IFFSIZE_UNKNOWN);
    memset(&bmhd, 0, sizeof bmhd);
    bmhd.bmh_Width = W; bmhd.bmh_Height = H; bmhd.bmh_Depth = 3;
    bmhd.bmh_XAspect = bmhd.bmh_YAspect = 1;
    bmhd.bmh_PageWidth = W; bmhd.bmh_PageHeight = H;
    PushChunk(iff, 0, ID_BMHD, sizeof bmhd);
    WriteChunkBytes(iff, &bmhd, sizeof bmhd);
    PopChunk(iff);
    for (i = 0; i < 8; i++) { cmap[3 * i] = i & 1 ? 255 : 0; cmap[3 * i + 1] = i & 2 ? 255 : 0; cmap[3 * i + 2] = i & 4 ? 255 : 0; }
    PushChunk(iff, 0, ID_CMAP, sizeof cmap);
    WriteChunkBytes(iff, cmap, sizeof cmap);
    PopChunk(iff);
    PushChunk(iff, 0, ID_BODY, IFFSIZE_UNKNOWN);
    for (y = 0; y < H; y++) {
        memset(riga, 0, sizeof riga);
        for (i = 0; i < W; i++) {
            int col = i / 8;                           /* 8 vertical bars, colours 0-7 */
            for (p = 0; p < 3; p++) if (col & (1 << p)) riga[p][i / 8] |= 0x80 >> (i & 7);
        }
        WriteChunkBytes(iff, riga, sizeof riga);
    }
    PopChunk(iff);
    PopChunk(iff);
    CloseIFF(iff);
    Close(iff->iff_Stream);
    FreeIFF(iff);
}

static void scrivi_8svx(const char *nome)
{
    struct IFFHandle *iff = AllocIFF();
    static BYTE campioni[8000];
    struct VoiceHeader vh;
    int i;
    for (i = 0; i < 8000; i++) campioni[i] = (i / 10) & 1 ? 90 : -90;   /* 400 Hz at 8000/s */
    memset(&vh, 0, sizeof vh);
    vh.vh_OneShotHiSamples = 8000; vh.vh_SamplesPerSec = 8000; vh.vh_Octaves = 1; vh.vh_Volume = 0x10000;
    iff->iff_Stream = Open(nome, MODE_NEWFILE);
    InitIFFasDOS(iff);
    OpenIFF(iff, IFFF_WRITE);
    PushChunk(iff, ID_8SVX, ID_FORM, IFFSIZE_UNKNOWN);
    PushChunk(iff, 0, ID_VHDR, sizeof vh);
    WriteChunkBytes(iff, &vh, sizeof vh);
    PopChunk(iff);
    PushChunk(iff, 0, ID_BODY, sizeof campioni);
    WriteChunkBytes(iff, campioni, sizeof campioni);
    PopChunk(iff);
    PopChunk(iff);
    CloseIFF(iff);
    Close(iff->iff_Stream);
    FreeIFF(iff);
}

static void leggi_ilbm(const char *nome)
{
    struct IFFHandle *iff = AllocIFF();
    struct StoredProperty *sp;
    struct ContextNode *cn;
    char id[5], elenco[80];
    LONG err;
    UBYTE body[W / 8 * 3];
    iff->iff_Stream = Open(nome, MODE_OLDFILE);
    InitIFFasDOS(iff);
    OpenIFF(iff, IFFF_READ);
    PropChunk(iff, ID_ILBM, ID_BMHD);
    PropChunk(iff, ID_ILBM, ID_CMAP);
    StopChunk(iff, ID_ILBM, ID_BODY);
    err = ParseIFF(iff, IFFPARSE_SCAN);
    sp = FindProp(iff, ID_ILBM, ID_BMHD);
    cn = CurrentChunk(iff);
    printf("ParseIFF %ld, BMHD %dx%d profondita' %d, CMAP %ld byte\n", err,
           ((struct BitMapHeader *)sp->sp_Data)->bmh_Width, ((struct BitMapHeader *)sp->sp_Data)->bmh_Height,
           ((struct BitMapHeader *)sp->sp_Data)->bmh_Depth, FindProp(iff, ID_ILBM, ID_CMAP)->sp_Size);
    err = ReadChunkBytes(iff, body, sizeof body);
    printf("fermo su %s, %ld byte; prima riga: %ld byte letti, %02x %02x %02x\n", IDtoStr(cn->cn_ID, id), cn->cn_Size,
           err, body[1], body[10], body[20]);
    CloseIFF(iff);
    Close(iff->iff_Stream);
    /* step by step */
    iff->iff_Stream = Open(nome, MODE_OLDFILE);
    InitIFFasDOS(iff);
    OpenIFF(iff, IFFF_READ);
    elenco[0] = 0;
    while ((err = ParseIFF(iff, IFFPARSE_STEP)) == 0 || err == IFFERR_EOC) {
        if (err) continue;
        cn = CurrentChunk(iff);
        strcat(elenco, IDtoStr(cn->cn_ID, id));
        strcat(elenco, " ");
    }
    printf("passo passo: %s(fine %ld)\n", elenco, err);
    CloseIFF(iff);
    Close(iff->iff_Stream);
    FreeIFF(iff);
}

static ULONG pixel(Object *o, int x, int y)
{
    static UBYTE rgb[3];
    DoMethod(o, PDTM_READPIXELARRAY, (ULONG)rgb, PBPAFMT_RGB, 3, x, y, 1, 1);
    return (ULONG)rgb[0] << 16 | rgb[1] << 8 | rgb[2];
}

static Object *immagine(const char *nome)
{
    Object *o = NewDTObject((APTR)nome, DTA_GroupID, GID_PICTURE, TAG_DONE);
    struct BitMapHeader *bmhd = NULL;
    struct DataType *dt = NULL;
    ULONG ncol = 0;
    STRPTR on = NULL;
    if (!o) { printf("%s: non caricata (IoErr %ld)\n", nome, IoErr()); return NULL; }
    GetDTAttrs(o, PDTA_BitMapHeader, (ULONG)&bmhd, PDTA_NumColors, (ULONG)&ncol, DTA_DataType, (ULONG)&dt,
               DTA_ObjName, (ULONG)&on, TAG_DONE);
    printf("%s: %s, %dx%d, %d bit, %lu colori, pixel (5,5) %06lx\n", on, dt->dtn_Header->dth_Name, bmhd->bmh_Width,
           bmhd->bmh_Height, bmhd->bmh_Depth, ncol, pixel(o, 5, 5));
    return o;
}

int main(void)
{
    Object *ilbm, *png, *gif, *bmp, *suono, *wav;
    struct Screen *s;
    struct Window *w;
    struct BitMap *dest = NULL;
    struct IntuiMessage *im;
    ULONG lung = 0, per = 0, bit = 0, sig;
    BYTE segnale;
    int fine = 0;

    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 39);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 39);
    IFFParseBase = OpenLibrary("iffparse.library", 39);
    DataTypesBase = OpenLibrary("datatypes.library", 39);
    CyberGfxBase = OpenLibrary("cybergraphics.library", 41);
    if (!IFFParseBase || !DataTypesBase) { printf("librerie assenti\n"); return 20; }

    scrivi_ilbm("barre.ilbm");
    scrivi_8svx("onda.8svx");
    leggi_ilbm("barre.ilbm");

    ilbm = immagine("barre.ilbm");
    png = immagine("media/prova.png");
    gif = immagine("media/prova.gif");
    bmp = immagine("media/prova.bmp");
    if (!NewDTObject((APTR)"media/prova.png", DTA_GroupID, GID_SOUND, TAG_DONE))
        printf("png come suono: rifiutato (IoErr %ld)\n", IoErr());

    s = OpenScreenTags(NULL, SA_Width, 640, SA_Height, 480, SA_Depth, 24, SA_Title, (ULONG)"Datatypes", TAG_DONE);
    w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)s, WA_Left, 10, WA_Top, 20, WA_Width, 400, WA_Height, 220,
                       WA_Title, (ULONG)"Immagini e suoni", WA_CloseGadget, TRUE, WA_DragBar, TRUE,
                       WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_GADGETUP, TAG_DONE);
    /* the ILBM as a gadget in the window, the PNG through its destination bitmap */
    SetDTAttrs(ilbm, NULL, NULL, GA_Left, 10, GA_Top, 20, GA_Width, 64, GA_Height, 32, TAG_DONE);
    AddDTObject(w, NULL, ilbm, -1);
    RefreshDTObjects(ilbm, w, NULL, NULL);
    SetDTAttrs(png, NULL, NULL, PDTA_Screen, (ULONG)s, TAG_DONE);
    DoDTMethod(png, NULL, NULL, DTM_PROCLAYOUT, NULL, TRUE);
    GetDTAttrs(png, PDTA_DestBitMap, (ULONG)&dest, TAG_DONE);
    if (dest) BltBitMapRastPort(dest, 0, 0, w->RPort, 90, 20, 48, 32, 0xC0);
    if (gif) DoMethod(gif, DTM_DRAW, (ULONG)w->RPort, 150, 20, 48, 32, 0, 0, NULL);
    printf("finestra: barre in (35,25) %06lx, png in (95,25) %06lx, gif in (155,25) %06lx\n", leggi(w, 35, 25), leggi(w, 95, 25), leggi(w, 155, 25));

    /* sounds */
    suono = NewDTObject((APTR)"onda.8svx", DTA_GroupID, GID_SOUND, TAG_DONE);
    GetDTAttrs(suono, SDTA_SampleLength, (ULONG)&lung, SDTA_Period, (ULONG)&per, TAG_DONE);
    printf("8svx: %lu campioni, periodo %lu\n", lung, per);
    SetDTAttrs(suono, NULL, NULL, GA_Left, 10, GA_Top, 70, GA_Width, 200, GA_Height, 50, TAG_DONE);
    AddDTObject(w, NULL, suono, -1);
    RefreshDTObjects(suono, w, NULL, NULL);
    wav = NewDTObject((APTR)"media/prova.wav", DTA_GroupID, GID_SOUND, TAG_DONE);
    GetDTAttrs(wav, SDTA_SampleLength, (ULONG)&lung, SDTA_Period, (ULONG)&per, SDTA_BitsPerSample, (ULONG)&bit, TAG_DONE);
    printf("wav: %lu campioni, periodo %lu, %lu bit\n", lung, per, bit);
    segnale = AllocSignal(-1);
    SetDTAttrs(suono, NULL, NULL, SDTA_SignalTask, (ULONG)FindTask(NULL), SDTA_SignalBit, 1L << segnale, TAG_DONE);
    DoDTMethod(suono, NULL, NULL, DTM_TRIGGER, NULL, STM_PLAY, NULL);
    sig = Wait(1L << segnale);
    printf("suono finito: %s\n", sig & (1L << segnale) ? "si" : "no");
    DoDTMethod(wav, NULL, NULL, DTM_TRIGGER, NULL, STM_PLAY, NULL);

    /* text: no group asked for, the file says what it is */
    {
        Object *t = NewDTObject((APTR)"media/prova.txt", TAG_DONE);
        STRPTR buf = NULL;
        ULONG len = 0, righe = 0, col = 0;
        struct DataType *dt = NULL;
        if (!t) printf("testo: non caricato (IoErr %ld)\n", IoErr());
        else {
            GetDTAttrs(t, TDTA_Buffer, (ULONG)&buf, TDTA_BufferLen, (ULONG)&len, DTA_TotalVert, (ULONG)&righe,
                       DTA_TotalHoriz, (ULONG)&col, DTA_DataType, (ULONG)&dt, TAG_DONE);
            printf("testo: %s, gruppo %s, %lu byte, %lu righe, %lu colonne, quinto carattere %02x\n",
                   dt->dtn_Header->dth_Name, dt->dtn_Header->dth_GroupID == GID_TEXT ? "text" : "altro",
                   len, righe, col, buf ? (unsigned char)buf[4] : 0);
            DisposeDTObject(t);
        }
    }

    /* AmigaGuide: the nodes, the text of "main" (its commands and
     * attributes are not lines), the button row above it */
    {
        Object *g = NewDTObject((APTR)"media/prova.guide", TAG_DONE);
        ULONG righe = 0, unita = 0;
        struct DataType *dt = NULL;
        if (!g) printf("guida: non caricata (IoErr %ld)\n", IoErr());
        else {
            GetDTAttrs(g, DTA_TotalVert, (ULONG)&righe, DTA_VertUnit, (ULONG)&unita, DTA_DataType, (ULONG)&dt, TAG_DONE);
            printf("guida: %s, %lu righe di main, alte %lu\n", dt->dtn_Header->dth_Name, righe, unita);
            DisposeDTObject(g);
        }
    }

    while (!fine) {
        Wait(1L << w->UserPort->mp_SigBit);
        while ((im = (struct IntuiMessage *)GetMsg(w->UserPort))) {
            if (im->Class == IDCMP_CLOSEWINDOW) fine = 1;
            ReplyMsg((struct Message *)im);
        }
    }
    RemoveDTObject(w, ilbm);
    RemoveDTObject(w, suono);
    CloseWindow(w);
    CloseScreen(s);
    DisposeDTObject(ilbm); DisposeDTObject(png); DisposeDTObject(gif); DisposeDTObject(bmp);
    DisposeDTObject(suono); DisposeDTObject(wav);
    printf("fine\n");
    return 0;
}
