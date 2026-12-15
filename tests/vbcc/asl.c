/* The three ASL requesters: file (single and multiple), font, screen mode. */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <libraries/asl.h>
#include <graphics/text.h>
#include <workbench/startup.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/asl.h>
#include <proto/dos.h>
#include <stdio.h>
#include <string.h>

struct IntuitionBase *IntuitionBase;
struct Library *AslBase;

int main(void)
{
    struct Window *w;
    struct FileRequester *fr;
    struct FontRequester *fo;
    struct ScreenModeRequester *sm;
    char nome[300];
    int i;

    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 37);
    AslBase = OpenLibrary("asl.library", 38);
    if (!AslBase) { printf("asl.library mancante\n"); return 20; }
    w = OpenWindowTags(NULL, WA_Left, 20, WA_Top, 20, WA_Width, 300, WA_Height, 60,
                       WA_Title, (ULONG)"Prova ASL", WA_DragBar, TRUE, WA_Activate, TRUE, TAG_DONE);

    /* 1: open a file */
    fr = AllocAslRequestTags(ASL_FileRequest, ASLFR_TitleText, (ULONG)"Apri un file",
                             ASLFR_InitialDrawer, (ULONG)"dati:", ASLFR_DoPatterns, TRUE,
                             ASLFR_Window, (ULONG)w, TAG_DONE);
    if (AslRequest(fr, NULL)) {
        strcpy(nome, fr->fr_Drawer);
        AddPart(nome, fr->fr_File, sizeof nome);
        printf("file: drawer \"%s\" file \"%s\" -> %s (pattern %s)\n", fr->fr_Drawer, fr->fr_File, nome, fr->fr_Pattern);
    } else printf("file: annullato\n");

    /* 2: several files at once */
    if (AslRequestTags(fr, ASLFR_TitleText, (ULONG)"Scegli piu' file", ASLFR_DoMultiSelect, TRUE,
                       ASLFR_DoPatterns, FALSE, ASLFR_RejectIcons, TRUE, TAG_DONE)) {
        printf("multi: %ld file\n", fr->fr_NumArgs);
        for (i = 0; i < fr->fr_NumArgs; i++) {
            NameFromLock(fr->fr_ArgList[i].wa_Lock, nome, sizeof nome);
            AddPart(nome, fr->fr_ArgList[i].wa_Name, sizeof nome);
            printf("  %s\n", nome);
        }
    } else printf("multi: annullato\n");
    FreeAslRequest(fr);

    /* 3: font */
    fo = AllocAslRequestTags(ASL_FontRequest, ASLFO_TitleText, (ULONG)"Scegli un font",
                             ASLFO_DoStyle, TRUE, ASLFO_DoFrontPen, TRUE, ASLFO_DoBackPen, TRUE,
                             ASLFO_DoDrawMode, TRUE, ASLFO_InitialSize, 8, ASLFO_Window, (ULONG)w, TAG_DONE);
    if (AslRequest(fo, NULL))
        printf("font: %s %ld stile %ld penne %ld/%ld modo %ld\n", fo->fo_Attr.ta_Name, (long)fo->fo_Attr.ta_YSize,
               (long)fo->fo_Attr.ta_Style, (long)fo->fo_FrontPen, (long)fo->fo_BackPen, (long)fo->fo_DrawMode);
    else printf("font: annullato\n");
    FreeAslRequest(fo);

    /* 4: screen mode */
    sm = AllocAslRequestTags(ASL_ScreenModeRequest, ASLSM_DoWidth, TRUE, ASLSM_DoHeight, TRUE,
                             ASLSM_DoDepth, TRUE, ASLSM_DoOverscanType, TRUE, ASLSM_DoAutoScroll, TRUE,
                             ASLSM_InitialDisplayDepth, 3, ASLSM_Window, (ULONG)w, TAG_DONE);
    if (AslRequest(sm, NULL))
        printf("schermo: id $%08lx %ldx%ld profondita' %ld overscan %ld autoscroll %ld\n", sm->sm_DisplayID,
               sm->sm_DisplayWidth, sm->sm_DisplayHeight, (long)sm->sm_DisplayDepth, (long)sm->sm_OverscanType,
               (long)sm->sm_AutoScroll);
    else printf("schermo: annullato\n");
    FreeAslRequest(sm);

    if (w) CloseWindow(w);
    CloseLibrary(AslBase);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
