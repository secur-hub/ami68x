/* diskfont.library and graphics text with fonts from FONTS: */
#include <exec/types.h>
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <graphics/text.h>
#include <libraries/diskfont.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/diskfont.h>
#include <stdio.h>
#include <string.h>

struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;
struct Library *DiskfontBase;

static void riga(struct RastPort *rp, struct TextFont *tf, int y, ULONG stile, const char *s)
{
    SetFont(rp, tf);
    SetSoftStyle(rp, stile, AskSoftStyle(rp));
    Move(rp, 10, y + rp->TxBaseline);
    Text(rp, (STRPTR)s, strlen(s));
}

int main(void)
{
    struct TextAttr pa = { "cleanprop.font", 13, 0, 0 }, fa = { "clean.font", 12, 0, 0 };
    struct TextAttr ba = { "cleanbold.font", 13, 0, 0 }, na = { "inesistente.font", 8, 0, 0 }, ta = { "topaz.font", 8, 0, 0 };
    struct TextFont *prop, *fisso, *grassetto, *topaz;
    struct AvailFontsHeader *afh;
    struct AvailFonts *af;
    struct TextExtent te;
    struct Window *w;
    struct RastPort *rp;
    LONG i, n;

    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 37);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 37);
    DiskfontBase = OpenLibrary("diskfont.library", 37);
    if (!DiskfontBase) { printf("diskfont.library mancante\n"); return 20; }

    afh = (struct AvailFontsHeader *)AllocMem(4096, MEMF_CLEAR);
    if (AvailFonts((STRPTR)afh, 4096, AFF_DISK) == 0) {
        af = (struct AvailFonts *)(afh + 1);
        printf("font su disco: %d\n", afh->afh_NumEntries);
        for (i = 0; i < afh->afh_NumEntries; i++) printf("disco: %s %d\n", af[i].af_Attr.ta_Name, af[i].af_Attr.ta_YSize);
    }
    FreeMem(afh, 4096);

    prop = OpenDiskFont(&pa);
    fisso = OpenDiskFont(&fa);
    grassetto = OpenDiskFont(&ba);
    topaz = OpenFont(&ta);
    if (!prop || !fisso || !grassetto || !topaz) { printf("font non aperti\n"); return 20; }
    printf("cleanprop: %d punti, larghezza %d, baseline %d, %s\n", prop->tf_YSize, prop->tf_XSize, prop->tf_Baseline,
           (prop->tf_Flags & FPF_PROPORTIONAL) ? "proporzionale" : "fisso");
    printf("clean 12 -> %d punti, %s\n", fisso->tf_YSize, (fisso->tf_Flags & FPF_PROPORTIONAL) ? "proporzionale" : "fisso");
    printf("OpenFont trova cleanprop in memoria: %s\n", OpenFont(&pa) == prop ? "si" : "no");
    CloseFont(prop);
    printf("OpenFont di un font assente: %s\n", OpenFont(&na) ? "trovato?!" : "NULL");

    w = OpenWindowTags(NULL, WA_Left, 20, WA_Top, 20, WA_InnerWidth, 360, WA_InnerHeight, 130, WA_Title, (ULONG)"Font su ami68x",
                       WA_DragBar, TRUE, WA_CloseGadget, TRUE, WA_IDCMP, IDCMP_CLOSEWINDOW, TAG_DONE);
    if (!w) { printf("finestra non aperta\n"); return 20; }
    rp = w->RPort;
    SetAPen(rp, 1);
    SetDrMd(rp, JAM1);
    SetFont(rp, prop);
    printf("TextLength proporzionale \"Amiga illumina\": %ld\n", TextLength(rp, "Amiga illumina", 14));
    TextExtent(rp, "Testo", 5, &te);
    printf("TextExtent \"Testo\": %d x %d, y da %d a %d\n", te.te_Width, te.te_Height, te.te_Extent.MinY, te.te_Extent.MaxY);
    n = TextFit(rp, "Amiga illumina", 14, &te, NULL, 1, 40, 20);
    printf("TextFit in 40 pixel: %ld caratteri (%d pixel)\n", n, te.te_Width);
    SetFont(rp, fisso);
    printf("TextLength fisso \"Amiga illumina\": %ld\n", TextLength(rp, "Amiga illumina", 14));
    SetSoftStyle(rp, FSF_BOLD, AskSoftStyle(rp));
    printf("TextLength in grassetto: %ld\n", TextLength(rp, "Amiga", 5));
    SetSoftStyle(rp, 0, AskSoftStyle(rp));

    riga(rp, topaz, w->BorderTop + 4, 0, "topaz/8: il font predefinito");
    riga(rp, prop, w->BorderTop + 16, 0, "cleanprop/13: Amiga illumina il mondo");
    riga(rp, fisso, w->BorderTop + 32, 0, "clean/13: Amiga illumina il mondo");
    riga(rp, grassetto, w->BorderTop + 48, 0, "cleanbold/13: grassetto disegnato");
    riga(rp, prop, w->BorderTop + 64, FSF_BOLD | FSF_UNDERLINED, "grassetto e sottolineato");
    riga(rp, prop, w->BorderTop + 80, FSF_ITALIC, "corsivo algoritmico");
    SetAPen(rp, 2); SetBPen(rp, 3); SetDrMd(rp, JAM2);
    riga(rp, prop, w->BorderTop + 98, 0, " testo su sfondo (JAM2) ");
    SetDrMd(rp, JAM1); SetAPen(rp, 1);

    Wait(1L << w->UserPort->mp_SigBit);
    CloseWindow(w);
    CloseFont(prop); CloseFont(fisso); CloseFont(grassetto); CloseFont(topaz);
    printf("fine\n");
    return 0;
}
