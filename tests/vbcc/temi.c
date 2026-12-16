/* icon sets (ami68x -I): an icon whose name the set has shows the set's
 * picture, keeps its own tool types and (spread out) its place; written back,
 * it has its own picture and place again; the made-up icons are the set's
 * def_*; one the set has not got is ami68x's own */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <workbench/workbench.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/icon.h>
#define CLIB_CYBERGRAPHICS_PROTOS_H     /* the vbcc target has no clib header for it */
#include <proto/cybergraphics.h>
#include <stdio.h>

struct Library *IconBase, *CyberGfxBase;
struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;

static ULONG leggi(struct Window *w, int x, int y) { return ReadRGBPixel(w->RPort, x, y) & 0xFFFFFF; }

static void descrivi(const char *nome, struct DiskObject *d)
{
    if (!d) { printf("%s: non letta\n", nome); return; }
    printf("%s: tipo %d, %dx%d", nome, d->do_Type, d->do_Gadget.Width, d->do_Gadget.Height);
    if (d->do_CurrentX == NO_ICON_POSITION) printf(", senza posto");
    else printf(", posto %ld,%ld", (long)d->do_CurrentX, (long)d->do_CurrentY);
    printf(", cassetto %s\n", d->do_DrawerData ? "si" : "no");
}

int main(void)
{
    struct DiskObject *d, *c, *n;
    struct Window *w;
    STRPTR v;
    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 37);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 37);
    IconBase = OpenLibrary("icon.library", 37);
    CyberGfxBase = OpenLibrary("cybergraphics.library", 40);
    if (!IconBase || !CyberGfxBase) { printf("librerie mancanti\n"); return 20; }
    d = GetDiskObject("dati/prova");
    descrivi("prova", d);
    if (!d) return 10;
    v = FindToolType(d->do_ToolTypes, "TEMA");
    printf("tooltype TEMA = \"%s\"\n", v ? (char *)v : "(assente)");
    w = OpenWindowTags(NULL, WA_Left, 20, WA_Top, 20, WA_InnerWidth, 200, WA_InnerHeight, 100,
                       WA_Title, (ULONG)"Temi di icone", WA_DragBar, TRUE, WA_GimmeZeroZero, TRUE, TAG_DONE);
    if (!w) { printf("finestra non aperta\n"); return 10; }
    DrawImage(w->RPort, (struct Image *)d->do_Gadget.GadgetRender, 10, 10);
    printf("disegnata: sopra %06lx, sotto %06lx, angolo %06lx\n", leggi(w, 30, 15), leggi(w, 30, 35), leggi(w, 10, 10));
    CloseWindow(w);
    PutDiskObject("dati/copia", d);
    FreeDiskObject(d);
    c = GetDiskObject("dati/copia");
    descrivi("copia", c);
    if (c) {
        v = FindToolType(c->do_ToolTypes, "TEMA");
        printf("copia TEMA = \"%s\"\n", v ? (char *)v : "(assente)");
        FreeDiskObject(c);
    }
    n = GetDiskObjectNew("dati/senza");
    descrivi("senza icona", n);
    if (n) {
        printf("senza icona: tool types %s\n", n->do_ToolTypes ? "presenti" : "nessuno");
        FreeDiskObject(n);
    }
    n = GetDefDiskObject(WBDRAWER);
    descrivi("cassetto predefinito", n);
    if (n) FreeDiskObject(n);
    n = GetDefDiskObject(WBTOOL);
    descrivi("strumento predefinito", n);
    if (n) FreeDiskObject(n);
    printf("fine\n");
    return 0;
}
