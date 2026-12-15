/* graphics.library regions and layers.library InstallClipRegion */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <graphics/regions.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/layers.h>
#include <stdio.h>

struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;
struct Library *LayersBase;

static void mostra(const char *cosa, struct Region *r)
{
    struct RegionRectangle *rr;
    long area = 0;
    int n = 0;
    for (rr = r->RegionRectangle; rr; rr = rr->Next) {
        area += (long)(rr->bounds.MaxX - rr->bounds.MinX + 1) * (rr->bounds.MaxY - rr->bounds.MinY + 1);
        n++;
    }
    printf("%s: area %ld, limiti %d,%d-%d,%d\n", cosa, area, r->bounds.MinX, r->bounds.MinY, r->bounds.MaxX, r->bounds.MaxY);
}

int main(void)
{
    struct Rectangle q;
    struct Region *r, *s, *clip, *old;
    struct Window *w;
    struct RastPort *rp;

    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 37);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 37);
    LayersBase = OpenLibrary("layers.library", 37);

    r = NewRegion();
    q.MinX = 0; q.MinY = 0; q.MaxX = 99; q.MaxY = 99; OrRectRegion(r, &q);
    q.MinX = 50; q.MinY = 50; q.MaxX = 149; q.MaxY = 149; OrRectRegion(r, &q);
    mostra("or", r);
    q.MinX = 25; q.MinY = 25; q.MaxX = 124; q.MaxY = 124; AndRectRegion(r, &q);
    mostra("and", r);
    q.MinX = 0; q.MinY = 0; q.MaxX = 49; q.MaxY = 49; XorRectRegion(r, &q);
    mostra("xor", r);
    q.MinX = 0; q.MinY = 0; q.MaxX = 199; q.MaxY = 59; ClearRectRegion(r, &q);
    mostra("clear", r);
    s = NewRegion();
    q.MinX = 100; q.MinY = 0; q.MaxX = 199; q.MaxY = 199; OrRectRegion(s, &q);
    OrRegionRegion(r, s);
    mostra("or regioni", s);
    q.MinX = 0; q.MinY = 100; q.MaxX = 199; q.MaxY = 119; ClearRegion(r); OrRectRegion(r, &q);
    AndRegionRegion(r, s);
    mostra("and regioni", s);
    XorRegionRegion(r, s);
    mostra("xor regioni", s);
    DisposeRegion(r);
    DisposeRegion(s);

    w = OpenWindowTags(NULL, WA_Left, 20, WA_Top, 20, WA_Width, 200, WA_Height, 120, WA_Title, (ULONG)"Regioni",
                       WA_Flags, WFLG_DRAGBAR, TAG_DONE);
    if (!w) { printf("finestra non aperta\n"); return 20; }
    rp = w->RPort;
    clip = NewRegion();
    q.MinX = 20; q.MinY = 30; q.MaxX = 79; q.MaxY = 69; OrRectRegion(clip, &q);
    q.MinX = 120; q.MinY = 30; q.MaxX = 179; q.MaxY = 99; OrRectRegion(clip, &q);
    old = InstallClipRegion(w->WLayer, clip);
    SetAPen(rp, 3);
    RectFill(rp, 4, 12, 195, 117);
    SetAPen(rp, 2);
    Move(rp, 0, 50); Draw(rp, 199, 50);
    InstallClipRegion(w->WLayer, old);
    printf("dentro la regione: %ld %ld, fuori: %ld %ld\n", ReadPixel(rp, 50, 40), ReadPixel(rp, 150, 90),
           ReadPixel(rp, 100, 40), ReadPixel(rp, 50, 80));
    printf("linea solo nella regione: %ld %ld %ld\n", ReadPixel(rp, 30, 50), ReadPixel(rp, 100, 50), ReadPixel(rp, 150, 50));
    SetAPen(rp, 1);
    RectFill(rp, 90, 100, 110, 110);
    printf("senza regione si disegna ovunque: %ld\n", ReadPixel(rp, 100, 105));
    DisposeRegion(clip);
    CloseWindow(w);
    printf("fine\n");
    return 0;
}
