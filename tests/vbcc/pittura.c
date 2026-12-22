/* what a paint program (Personal Paint) needs of the system: ExecBase->MemList
 * with its MemHeaders and their free counts; resources, and draco.resource,
 * which tells there are no custom chips to program; a BitMap drawn into
 * through a layer of the program's own (layers.library on any BitMap);
 * BltTemplate; ExtendFont/StripFont; GetPrefs; DrawEllipse with no radius;
 * BltBitMap into and out of a screen's BitMap, which is what the screen
 * shows, windows and all; a picture stretched downwards from a BitMap with
 * BytesPerRow 0; keys going to the active window wherever the pointer is */
#include <exec/types.h>
#include <exec/memory.h>
#include <exec/execbase.h>
#include <exec/resident.h>
#include <intuition/intuition.h>
#include <intuition/preferences.h>
#include <graphics/gfx.h>
#include <graphics/text.h>
#include <graphics/layers.h>
#include <graphics/clip.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/layers.h>
#include <stdio.h>
#include <string.h>

struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;
struct Library *LayersBase;
extern struct ExecBase *SysBase;

static void memoria(void)
{
    struct MemHeader *mh, *chip = NULL, *fast = NULL;
    ULONG prima;
    APTR p;
    Forbid();
    for (mh = (struct MemHeader *)SysBase->MemList.lh_Head; mh->mh_Node.ln_Succ; mh = (struct MemHeader *)mh->mh_Node.ln_Succ) {
        if ((mh->mh_Attributes & MEMF_CHIP) && !chip) chip = mh;
        if ((mh->mh_Attributes & MEMF_FAST) && !fast) fast = mh;
    }
    Permit();
    printf("MemList: chip %s, fast %s\n", chip ? "si" : "no", fast ? "si" : "no");
    if (!chip) return;
    printf("chip: tipo %d, limiti giusti %s\n", chip->mh_Node.ln_Type,
           (ULONG)chip->mh_Lower < (ULONG)chip->mh_Upper && chip->mh_Free <= (ULONG)chip->mh_Upper - (ULONG)chip->mh_Lower ? "si" : "no");
    prima = chip->mh_Free;
    p = AllocMem(100000, MEMF_CHIP);
    printf("mh_Free cala con AllocMem: %s\n", p && prima - chip->mh_Free >= 100000 && prima - chip->mh_Free < 100100 ? "si" : "no");
    if (p) FreeMem(p, 100000);
    printf("e risale con FreeMem: %s\n", chip->mh_Free == prima ? "si" : "no");
}

static void risorse(void)
{
    static struct Library mia;
    printf("draco.resource: %s\n", OpenResource((STRPTR)"draco.resource") ? "si" : "no");
    printf("risorsa inesistente: %s\n", OpenResource((STRPTR)"nessuna.resource") ? "si" : "no");
    mia.lib_Node.ln_Type = NT_RESOURCE;
    mia.lib_Node.ln_Name = (char *)"prova.resource";
    AddResource(&mia);
    printf("AddResource poi OpenResource: %s\n", OpenResource((STRPTR)"prova.resource") == &mia ? "si" : "no");
    RemResource(&mia);
    printf("dopo RemResource: %s\n", OpenResource((STRPTR)"prova.resource") ? "c'e'" : "sparita");
}

/* a layer of the program's own on a plain BitMap, as Personal Paint draws its picture */
static void strati(void)
{
    struct BitMap *bm = AllocBitMap(64, 32, 2, BMF_CLEAR, NULL);
    struct Layer_Info *li = NewLayerInfo();
    struct Layer *l;
    struct RastPort rp;
    if (!bm || !li) { printf("strati: niente memoria\n"); return; }
    l = CreateUpfrontLayer(li, bm, 10, 4, 41, 19, LAYERSIMPLE, NULL);
    printf("CreateUpfrontLayer: %s\n", l && l->rp && l->rp->Layer == l ? "si" : "no");
    if (!l) return;
    SetAPen(l->rp, 1);
    RectFill(l->rp, 0, 0, 100, 100);                 /* clipped to the layer */
    InitRastPort(&rp);
    rp.BitMap = bm;
    printf("dentro il layer: %ld, fuori: %ld %ld\n", ReadPixel(&rp, 10, 4), ReadPixel(&rp, 9, 4), ReadPixel(&rp, 42, 19));
    SetAPen(l->rp, 2);
    WritePixel(l->rp, 3, 2);                         /* layer coordinates */
    printf("WritePixel nel layer (3,2): %ld\n", ReadPixel(&rp, 13, 6));
    MoveLayer(NULL, l, 5, 0);
    printf("MoveLayer: %d,%d\n", l->bounds.MinX, l->bounds.MinY);
    DeleteLayer(0, l);
    DisposeLayerInfo(li);
    printf("DeleteLayer: fatto\n");

    /* BltTemplate: a bit pattern in the foreground pen */
    {
        static UWORD tpl[2] = { 0xF0F0, 0x0F0F };
        UWORD *chipt = AllocMem(4, MEMF_CHIP);
        chipt[0] = tpl[0]; chipt[1] = tpl[1];
        SetRast(&rp, 0);
        SetAPen(&rp, 3); SetDrMd(&rp, JAM1);
        BltTemplate((PLANEPTR)chipt, 0, 2, &rp, 0, 0, 16, 2);
        printf("BltTemplate: %ld%ld%ld%ld %ld%ld%ld%ld\n", ReadPixel(&rp, 0, 0), ReadPixel(&rp, 3, 0), ReadPixel(&rp, 4, 0),
               ReadPixel(&rp, 7, 0), ReadPixel(&rp, 0, 1), ReadPixel(&rp, 3, 1), ReadPixel(&rp, 4, 1), ReadPixel(&rp, 7, 1));
        FreeMem(chipt, 4);
    }
    /* DrawEllipse with no radius: one point */
    SetRast(&rp, 0);
    SetAPen(&rp, 2);
    DrawEllipse(&rp, 20, 10, 0, 0);
    DrawEllipse(&rp, 40, 10, 3, 0);
    printf("ellisse senza raggio: %ld, piatta: %ld%ld%ld\n", ReadPixel(&rp, 20, 10), ReadPixel(&rp, 37, 10), ReadPixel(&rp, 43, 10), ReadPixel(&rp, 44, 10));
    FreeBitMap(bm);
}

static void caratteri(void)
{
    struct TextAttr ta = { (STRPTR)"topaz.font", 8, 0, 0 };
    struct TextFont *tf = OpenFont(&ta);
    struct Preferences pr;
    if (tf) {
        struct TextFontExtension *tfe;
        printf("ExtendFont: %s\n", ExtendFont(tf, NULL) ? "si" : "no");
        tfe = (struct TextFontExtension *)tf->tf_Message.mn_ReplyPort;
        printf("estensione: %s\n", tfe && tfe->tfe_MatchWord == 0xF00D && tfe->tfe_BackPtr == tf ? "si" : "no");
        StripFont(tf);
        printf("StripFont: %s\n", (struct TextFontExtension *)tf->tf_Message.mn_ReplyPort != tfe ? "si" : "no");
        CloseFont(tf);
    }
    memset(&pr, 0xFF, sizeof pr);
    GetPrefs(&pr, sizeof pr);
    printf("GetPrefs: font %d, doppio clic %lu.%06lu\n", pr.FontHeight, pr.DoubleClick.tv_secs, pr.DoubleClick.tv_micro);
}

/* Deluxe Paint IV's buttons on a dense screen: with BytesPerRow 0 every line
   of the source is the same one, so a blit of n lines makes it n times as
   tall; the program moves the plane pointer to the next line itself */
static void allungata(void)
{
    static UWORD __chip righe[3] = { 0x0000, 0xF00F, 0x0FF0 };
    struct BitMap da, a;
    struct RastPort rp;
    UWORD *d;
    int i;
    InitBitMap(&da, 1, 16, 3);
    da.BytesPerRow = 0;
    InitBitMap(&a, 1, 16, 16);
    if (!(a.Planes[0] = AllocRaster(16, 16))) return;
    BltClear(a.Planes[0], 32, 1);
    InitRastPort(&rp);
    rp.BitMap = &a;
    for (i = 0; i < 3; i++) {
        da.Planes[0] = (PLANEPTR)&righe[i];
        BltBitMap(&da, 0, 0, &a, 0, i * 2, 16, 2, 0xC0, 0xFF, NULL);
        BltBitMapRastPort(&da, 0, 0, &rp, 0, 8 + i * 2, 16, 2, 0xC0);
    }
    WaitBlit();
    d = (UWORD *)a.Planes[0];
    printf("BltBitMap da BytesPerRow 0: %04x %04x %04x %04x %04x %04x %04x\n", d[0], d[1], d[2], d[3], d[4], d[5], d[6]);
    printf("BltBitMapRastPort da BytesPerRow 0: %04x %04x %04x %04x %04x %04x %04x\n", d[8], d[9], d[10], d[11], d[12], d[13], d[14]);
    FreeRaster(a.Planes[0], 16, 16);
}

/* a screen's BitMap is the screen as shown: a blit into it lands in the
   window over it, one out of it reads that window's pixels */
static void schermo(void)
{
    struct Screen *s = OpenScreenTags(NULL, SA_Width, 320, SA_Height, 200, SA_Depth, 3, SA_Quiet, TRUE, SA_ShowTitle, FALSE, TAG_DONE);
    struct Window *w1, *w2;
    struct BitMap *bm;
    struct RastPort rp;
    struct IntuiMessage *im;
    int tasto = -1, i;
    if (!s) { printf("schermo: no\n"); return; }
    w1 = OpenWindowTags(NULL, WA_CustomScreen, s, WA_Left, 100, WA_Top, 50, WA_Width, 100, WA_Height, 60,
                        WA_Borderless, TRUE, WA_IDCMP, IDCMP_VANILLAKEY, WA_Activate, TRUE, TAG_DONE);
    w2 = OpenWindowTags(NULL, WA_CustomScreen, s, WA_Left, 0, WA_Top, 0, WA_Width, 60, WA_Height, 40,
                        WA_Borderless, TRUE, WA_IDCMP, IDCMP_VANILLAKEY, TAG_DONE);
    bm = AllocBitMap(64, 64, 3, BMF_CLEAR, NULL);
    if (!w1 || !w2 || !bm) { printf("schermo: niente finestre\n"); return; }
    InitRastPort(&rp);
    rp.BitMap = bm;
    SetAPen(&rp, 5);
    RectFill(&rp, 0, 0, 63, 63);
    BltBitMap(bm, 0, 0, &s->BitMap, 80, 40, 40, 20, 0xC0, 0xFF, NULL);      /* half on the window */
    printf("blit nella BitMap dello schermo: finestra %ld, schermo %ld, accanto %ld\n",
           ReadPixel(w1->RPort, 5, 5), ReadPixel(&s->RastPort, 85, 45), ReadPixel(w1->RPort, 25, 5));
    SetAPen(w1->RPort, 6);
    RectFill(w1->RPort, 40, 20, 49, 29);
    SetRast(&rp, 0);
    BltBitMap(&s->BitMap, 135, 65, bm, 0, 0, 20, 20, 0xC0, 0xFF, NULL);
    printf("blit dalla BitMap dello schermo: %ld %ld\n", ReadPixel(&rp, 7, 7), ReadPixel(&rp, 0, 0));

    ActivateWindow(w1);
    for (i = 0; i < 100 && tasto < 0; i++) {
        WaitTOF();
        while ((im = (struct IntuiMessage *)GetMsg(w1->UserPort))) {
            if (im->Class == IDCMP_VANILLAKEY) tasto = im->Code;
            ReplyMsg((struct Message *)im);
        }
        while ((im = (struct IntuiMessage *)GetMsg(w2->UserPort))) {
            if (im->Class == IDCMP_VANILLAKEY) tasto = 1000;
            ReplyMsg((struct Message *)im);
        }
    }
    printf("tasto alla finestra attiva: %s\n", tasto == 'k' ? "si" : tasto == 1000 ? "no, all'altra" : "nessuno");
    FreeBitMap(bm);
    CloseWindow(w2);
    CloseWindow(w1);
    CloseScreen(s);
}

int main(void)
{
    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 39);
    GfxBase = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 39);
    LayersBase = OpenLibrary((STRPTR)"layers.library", 39);
    if (!IntuitionBase || !GfxBase || !LayersBase) return 20;
    memoria();
    risorse();
    strati();
    caratteri();
    allungata();
    schermo();
    printf("fine\n");
    CloseLibrary(LayersBase);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
