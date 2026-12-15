/* BOOPSI: a custom gadget class written in C, system gadget classes,
 * interconnection through modelclass/icclass and IDCMP_IDCMPUPDATE,
 * plus an old-style proportional gadget. */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <intuition/classes.h>
#include <intuition/classusr.h>
#include <intuition/gadgetclass.h>
#include <intuition/imageclass.h>
#include <intuition/icclass.h>
#include <intuition/cghooks.h>
#include <utility/tagitem.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/utility.h>
#include <clib/alib_protos.h>
#include <stdio.h>

struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;
struct Library *UtilityBase;

#define CONT_Count (TAG_USER + 1)
#define CONT_Ticks (TAG_USER + 2)
struct contatore { LONG count, ticks; };

static void disegna(struct IClass *cl, struct Gadget *g, struct RastPort *rp, struct GadgetInfo *gi)
{
    struct contatore *d = INST_DATA(cl, g);
    UWORD *pens = gi->gi_DrInfo->dri_Pens;
    char buf[16];
    int n = sprintf(buf, "%ld", d->count);
    SetAPen(rp, pens[(g->Flags & GFLG_SELECTED) ? FILLPEN : BACKGROUNDPEN]);
    RectFill(rp, g->LeftEdge, g->TopEdge, g->LeftEdge + g->Width - 1, g->TopEdge + g->Height - 1);
    SetAPen(rp, pens[SHINEPEN]);
    Move(rp, g->LeftEdge, g->TopEdge + g->Height - 1); Draw(rp, g->LeftEdge, g->TopEdge); Draw(rp, g->LeftEdge + g->Width - 1, g->TopEdge);
    SetAPen(rp, pens[SHADOWPEN]);
    Draw(rp, g->LeftEdge + g->Width - 1, g->TopEdge + g->Height - 1); Draw(rp, g->LeftEdge, g->TopEdge + g->Height - 1);
    SetAPen(rp, pens[TEXTPEN]);
    SetDrMd(rp, JAM1);
    Move(rp, g->LeftEdge + (g->Width - 8 * n) / 2, g->TopEdge + (g->Height - 8) / 2 + 6);
    Text(rp, buf, n);
}

static ULONG dispatcher(__reg("a0") struct IClass *cl, __reg("a2") Object *o, __reg("a1") Msg msg)
{
    struct contatore *d;
    struct RastPort *rp;
    switch (msg->MethodID) {
    case OM_NEW:
        if ((o = (Object *)DoSuperMethodA(cl, o, msg)) != NULL) {
            d = INST_DATA(cl, o);
            d->count = GetTagData(CONT_Count, 0, ((struct opSet *)msg)->ops_AttrList);
        }
        return (ULONG)o;
    case OM_GET:
        if (((struct opGet *)msg)->opg_AttrID == CONT_Count) {
            *((struct opGet *)msg)->opg_Storage = ((struct contatore *)INST_DATA(cl, o))->count;
            return TRUE;
        }
        if (((struct opGet *)msg)->opg_AttrID == CONT_Ticks) {
            *((struct opGet *)msg)->opg_Storage = ((struct contatore *)INST_DATA(cl, o))->ticks;
            return TRUE;
        }
        return DoSuperMethodA(cl, o, msg);
    case GM_RENDER:
        disegna(cl, (struct Gadget *)o, ((struct gpRender *)msg)->gpr_RPort, ((struct gpRender *)msg)->gpr_GInfo);
        return 0;
    case GM_GOACTIVE:
        ((struct Gadget *)o)->Flags |= GFLG_SELECTED;
        if ((rp = ObtainGIRPort(((struct gpInput *)msg)->gpi_GInfo)) != NULL) {
            disegna(cl, (struct Gadget *)o, rp, ((struct gpInput *)msg)->gpi_GInfo);
            ReleaseGIRPort(rp);
        }
        return GMR_MEACTIVE;
    case GM_HANDLEINPUT: {
        struct gpInput *gp = (struct gpInput *)msg;
        d = INST_DATA(cl, o);
        if (gp->gpi_IEvent->ie_Class == IECLASS_RAWKEY && gp->gpi_IEvent->ie_Code == 0x4C) {   /* cursor up */
            d->count += 10;
            return GMR_MEACTIVE;
        }
        if (gp->gpi_IEvent->ie_Class == IECLASS_TIMER) { d->ticks++; return GMR_MEACTIVE; }
        if (gp->gpi_IEvent->ie_Class == IECLASS_RAWMOUSE && gp->gpi_IEvent->ie_Code == SELECTUP) {
            d = INST_DATA(cl, o);
            d->count++;
            *gp->gpi_Termination = d->count;
            return GMR_NOREUSE | GMR_VERIFY;
        }
        return GMR_MEACTIVE;
    }
    case GM_GOINACTIVE:
        ((struct Gadget *)o)->Flags &= ~GFLG_SELECTED;
        if ((rp = ObtainGIRPort(((struct gpGoInactive *)msg)->gpgi_GInfo)) != NULL) {
            disegna(cl, (struct Gadget *)o, rp, ((struct gpGoInactive *)msg)->gpgi_GInfo);
            ReleaseGIRPort(rp);
        }
        return 0;
    }
    return DoSuperMethodA(cl, o, msg);
}

/* an old-style proportional gadget */
static struct Image knob;
static struct PropInfo pinfo = { AUTOKNOB | FREEVERT | PROPNEWLOOK, 0, 0, MAXBODY, MAXBODY / 4 };
static struct Gadget classico = { NULL, 420, 20, 16, 80, GFLG_GADGHNONE, GACT_RELVERIFY | GACT_IMMEDIATE, GTYP_PROPGADGET,
                                  &knob, NULL, NULL, 0, &pinfo, 9, NULL };

int main(void)
{
    struct IClass *cl;
    struct Window *w;
    struct DrawInfo *dri;
    struct Screen *scr;
    Object *frame, *check, *model, *ic;
    struct Gadget *bottone, *toggle, *cont, *prop, *strg, *gruppo, *uno, *due;
    Object *cornice;
    struct IntuiMessage *im;
    struct TagItem map1[] = { { PGA_Top, STRINGA_LongVal }, { TAG_END, 0 } };
    struct TagItem *tl;
    ULONG val, ultimo = ~0UL, aggiornamenti = 0;
    Object *arrow, *ridge;
    int fine = 0;

    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 37);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 37);
    UtilityBase = OpenLibrary("utility.library", 37);
    scr = LockPubScreen(NULL);
    dri = GetScreenDrawInfo(scr);

    cl = MakeClass(NULL, "gadgetclass", NULL, sizeof(struct contatore), 0);
    if (!cl) { printf("MakeClass fallita\n"); return 20; }
    cl->cl_Dispatcher.h_Entry = (HOOKFUNC)dispatcher;
    printf("classe creata, istanza a %d\n", cl->cl_InstOffset);

    frame = NewObject(NULL, "frameiclass", IA_FrameType, FRAME_BUTTON, IA_Width, 90, IA_Height, 16, TAG_DONE);
    bottone = (struct Gadget *)NewObject(NULL, "frbuttonclass", GA_Left, 20, GA_Top, 20, GA_Image, frame,
                                         GA_Text, "Premi", GA_ID, 1, GA_RelVerify, TRUE, GA_DrawInfo, dri, TAG_DONE);
    check = NewObject(NULL, "sysiclass", SYSIA_Which, CHECKIMAGE, SYSIA_DrawInfo, dri, TAG_DONE);
    toggle = (struct Gadget *)NewObject(NULL, "buttongclass", GA_Left, 130, GA_Top, 22, GA_Width, 26, GA_Height, 11,
                                        GA_Image, check, GA_ID, 2, GA_RelVerify, TRUE, GA_ToggleSelect, TRUE,
                                        GA_Previous, bottone, TAG_DONE);
    cont = (struct Gadget *)NewObject(cl, NULL, GA_Left, 180, GA_Top, 18, GA_Width, 60, GA_Height, 20, GA_ID, 3,
                                      GA_RelVerify, TRUE, CONT_Count, 40, GA_Previous, toggle, TAG_DONE);
    strg = (struct Gadget *)NewObject(NULL, "strgclass", GA_Left, 280, GA_Top, 70, GA_Width, 80, GA_Height, 12, GA_ID, 5,
                                      GA_RelVerify, TRUE, GA_TabCycle, TRUE, STRINGA_LongVal, 0, STRINGA_MaxChars, 8,
                                      GA_Previous, cont, TAG_DONE);
    model = NewObject(NULL, "modelclass", ICA_TARGET, ICTARGET_IDCMP, TAG_DONE);
    ic = NewObject(NULL, "icclass", ICA_TARGET, strg, ICA_MAP, map1, TAG_DONE);
    DoMethod(model, OM_ADDMEMBER, ic);
    prop = (struct Gadget *)NewObject(NULL, "propgclass", GA_Left, 20, GA_Top, 70, GA_Width, 240, GA_Height, 12, GA_ID, 4,
                                      GA_RelVerify, TRUE, PGA_Freedom, FREEHORIZ, PGA_Total, 100, PGA_Visible, 10, PGA_Top, 0,
                                      PGA_NewLook, TRUE, ICA_TARGET, model, GA_Previous, strg, TAG_DONE);
    cornice = NewObject(NULL, "frameiclass", IA_FrameType, FRAME_BUTTON, IA_Width, 50, IA_Height, 14, TAG_DONE);
    gruppo = (struct Gadget *)NewObject(NULL, "groupgclass", GA_Left, 250, GA_Top, 105, GA_ID, 20, GA_RelVerify, TRUE, TAG_DONE);
    uno = (struct Gadget *)NewObject(NULL, "frbuttonclass", GA_Left, 0, GA_Top, 0, GA_Image, cornice, GA_Text, "Uno",
                                     GA_ID, 21, GA_RelVerify, TRUE, TAG_DONE);
    due = (struct Gadget *)NewObject(NULL, "frbuttonclass", GA_Left, 60, GA_Top, 0, GA_Image, cornice, GA_Text, "Due",
                                     GA_ID, 22, GA_RelVerify, TRUE, TAG_DONE);
    DoMethod((Object *)gruppo, OM_ADDMEMBER, uno);
    DoMethod((Object *)gruppo, OM_ADDMEMBER, due);
    printf("gruppo: %d,%d %dx%d\n", gruppo->LeftEdge, gruppo->TopEdge, gruppo->Width, gruppo->Height);
    classico.NextGadget = gruppo;
    prop->NextGadget = &classico;
    if (!bottone || !toggle || !cont || !strg || !prop || !model || !ic) { printf("NewObject fallita\n"); return 20; }

    w = OpenWindowTags(NULL, WA_Left, 40, WA_Top, 30, WA_InnerWidth, 460, WA_InnerHeight, 130,
                       WA_Title, "BOOPSI su ami68x", WA_Gadgets, bottone, WA_DragBar, TRUE, WA_CloseGadget, TRUE,
                       WA_DepthGadget, TRUE, WA_Activate, TRUE,
                       WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_GADGETUP | IDCMP_IDCMPUPDATE, TAG_DONE);
    if (!w) { printf("finestra non aperta\n"); return 20; }
    arrow = NewObject(NULL, "sysiclass", SYSIA_Which, RIGHTIMAGE, SYSIA_DrawInfo, dri, TAG_DONE);
    ridge = NewObject(NULL, "frameiclass", IA_FrameType, FRAME_RIDGE, IA_Width, 120, IA_Height, 14, TAG_DONE);
    DrawImageState(w->RPort, (struct Image *)ridge, 20, 95, IDS_NORMAL, dri);
    DrawImageState(w->RPort, (struct Image *)arrow, 150, 96, IDS_NORMAL, dri);
    DrawImageState(w->RPort, (struct Image *)arrow, 170, 96, IDS_SELECTED, dri);

    while (!fine) {
        WaitPort(w->UserPort);
        while ((im = (struct IntuiMessage *)GetMsg(w->UserPort)) != NULL) {
            ULONG cls = im->Class;
            UWORD code = im->Code;
            APTR ia = im->IAddress;
            if (cls == IDCMP_IDCMPUPDATE) {
                tl = (struct TagItem *)ia;
                ultimo = GetTagData(PGA_Top, ultimo, tl);
                aggiornamenti++;
            }
            ReplyMsg((struct Message *)im);
            if (cls == IDCMP_CLOSEWINDOW) fine = 1;
            if (cls == IDCMP_GADGETUP) {
                switch (((struct Gadget *)ia)->GadgetID) {
                case 1: printf("premi\n"); break;
                case 2: GetAttr(GA_Selected, toggle, &val); printf("toggle -> %ld (codice %d)\n", val, code); break;
                case 3: GetAttr(CONT_Count, cont, &val); printf("contatore -> %d (attributo %ld)\n", code, val);
                        GetAttr(CONT_Ticks, cont, &val); if (val) printf("tick del timer ricevuti\n"); break;
                case 20: printf("gruppo -> membro %d\n", code); break;
                case 4: GetAttr(PGA_Top, prop, &val); printf("prop -> %ld\n", val); break;
                case 5: GetAttr(STRINGA_LongVal, strg, &val); printf("stringa -> %ld\n", val); break;
                case 9: printf("prop classico -> %d\n", pinfo.VertPot >> 12); break;
                }
            }
        }
    }
    GetAttr(STRINGA_LongVal, strg, &val);
    printf("aggiornamenti idcmp: %s, ultimo top %ld, stringa %ld\n", aggiornamenti ? "si" : "no", ultimo, val);
    SetGadgetAttrs(prop, w, NULL, PGA_Top, 50, TAG_DONE);
    GetAttr(STRINGA_LongVal, strg, &val);
    printf("dopo SetGadgetAttrs: stringa %ld\n", val);

    RemoveGList(w, bottone, -1);
    CloseWindow(w);
    DisposeObject(gruppo); DisposeObject(cornice);
    DisposeObject(prop); DisposeObject(strg); DisposeObject(cont); DisposeObject(toggle); DisposeObject(bottone);
    DisposeObject(model);
    DisposeObject(frame); DisposeObject(check); DisposeObject(arrow); DisposeObject(ridge);
    printf("FreeClass: %s\n", FreeClass(cl) ? "ok" : "oggetti ancora vivi");
    FreeScreenDrawInfo(scr, dri);
    UnlockPubScreen(NULL, scr);
    return 0;
}
