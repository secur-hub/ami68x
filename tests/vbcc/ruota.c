/* colorwheel.gadget and gradientslider.gadget: the class libraries, the
 * colour conversions, a wheel tied to a slider that sets its brightness,
 * attributes, notifications and mouse input. */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <intuition/classes.h>
#include <intuition/classusr.h>
#include <intuition/gadgetclass.h>
#include <intuition/icclass.h>
#include <gadgets/colorwheel.h>
#include <gadgets/gradientslider.h>
#include <utility/tagitem.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/utility.h>
#include <proto/colorwheel.h>
#include <stdio.h>

struct IntuitionBase *IntuitionBase;
struct Library *UtilityBase, *ColorWheelBase, *GradientSliderBase;

static ULONG attr(Object *o, ULONG id) { ULONG v = 0; GetAttr(id, o, &v); return v; }

int main(void)
{
    struct ColorWheelHSB hsb;
    struct ColorWheelRGB rgb;
    struct Screen *scr;
    struct Window *w;
    struct Gadget *grad, *wheel;
    UWORD pens[] = { 2, 3, 1, (UWORD)~0 };
    int done = 0, updates = 0;

    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 39);
    UtilityBase = OpenLibrary("utility.library", 39);
    ColorWheelBase = OpenLibrary("gadgets/colorwheel.gadget", 39);
    GradientSliderBase = OpenLibrary("gadgets/gradientslider.gadget", 39);
    printf("librerie: %s %s\n", ColorWheelBase ? "colorwheel" : "-", GradientSliderBase ? "gradientslider" : "-");
    if (!IntuitionBase || !ColorWheelBase || !GradientSliderBase) return 20;

    hsb.cw_Hue = 0; hsb.cw_Saturation = 0xFFFFFFFF; hsb.cw_Brightness = 0xFFFFFFFF;
    ConvertHSBToRGB(&hsb, &rgb);
    printf("HSB rosso -> RGB %08lx %08lx %08lx\n", rgb.cw_Red, rgb.cw_Green, rgb.cw_Blue);
    rgb.cw_Red = 0; rgb.cw_Green = 0xFFFFFFFF; rgb.cw_Blue = 0;
    ConvertRGBToHSB(&rgb, &hsb);
    printf("RGB verde -> tinta %02lx saturazione %02lx luminosita' %02lx\n", hsb.cw_Hue >> 24, hsb.cw_Saturation >> 24, hsb.cw_Brightness >> 24);

    scr = LockPubScreen(NULL);
    grad = (struct Gadget *)NewObject(NULL, "gradientslider.gadget",
        GA_Left, 230, GA_Top, 20, GA_Width, 20, GA_Height, 100, GA_ID, 2, GA_RelVerify, TRUE,
        PGA_Freedom, LORIENT_VERT, GRAD_KnobPixels, 8, GRAD_PenArray, pens, TAG_DONE);
    wheel = (struct Gadget *)NewObject(NULL, "colorwheel.gadget",
        GA_Left, 10, GA_Top, 20, GA_Width, 200, GA_Height, 100, GA_ID, 1, GA_RelVerify, TRUE, GA_Previous, grad,
        WHEEL_Screen, scr, WHEEL_GradientSlider, grad, WHEEL_BevelBox, TRUE, ICA_TARGET, ICTARGET_IDCMP, TAG_DONE);
    printf("oggetti: %s, la classe della libreria e' quella dell'oggetto: %s\n", grad && wheel ? "si" : "no",
           wheel && ((struct ClassLibrary *)ColorWheelBase)->cl_Class == OCLASS(wheel) ? "si" : "no");
    if (!grad || !wheel) return 20;
    printf("cursore all'inizio: %04lx (luminosita' piena)\n", attr((Object *)grad, GRAD_CurVal));

    w = OpenWindowTags(NULL, WA_Left, 0, WA_Top, 0, WA_Width, 270, WA_Height, 130, WA_Title, (ULONG)"Ruota dei colori",
        WA_Gadgets, grad, WA_CloseGadget, TRUE, WA_DragBar, TRUE, WA_Activate, TRUE, WA_PubScreen, scr,
        WA_IDCMP, IDCMP_GADGETUP | IDCMP_CLOSEWINDOW | IDCMP_IDCMPUPDATE, TAG_DONE);
    UnlockPubScreen(NULL, scr);
    if (!w) return 20;

    rgb.cw_Red = 0; rgb.cw_Green = 0; rgb.cw_Blue = 0xFFFFFFFF;
    SetGadgetAttrs(wheel, w, NULL, WHEEL_RGB, &rgb, TAG_DONE);
    printf("blu: tinta %02lx saturazione %02lx\n", attr((Object *)wheel, WHEEL_Hue) >> 24, attr((Object *)wheel, WHEEL_Saturation) >> 24);
    SetGadgetAttrs(grad, w, NULL, GRAD_CurVal, 0xC000, TAG_DONE);
    printf("cursore a c000 -> luminosita' %08lx\n", attr((Object *)wheel, WHEEL_Brightness));
    SetGadgetAttrs(wheel, w, NULL, WHEEL_Brightness, 0xFFFFFFFF, TAG_DONE);
    printf("luminosita' piena -> cursore %04lx\n", attr((Object *)grad, GRAD_CurVal));

    while (!done) {
        struct IntuiMessage *m;
        WaitPort(w->UserPort);
        while ((m = (struct IntuiMessage *)GetMsg(w->UserPort)) != NULL) {
            ULONG cl = m->Class;
            struct Gadget *g = (struct Gadget *)m->IAddress;
            ReplyMsg((struct Message *)m);
            if (cl == IDCMP_CLOSEWINDOW) done = 1;
            else if (cl == IDCMP_IDCMPUPDATE) updates++;
            else if (cl == IDCMP_GADGETUP && g == wheel)
                printf("ruota: tinta %02lx saturazione %02lx\n", attr((Object *)wheel, WHEEL_Hue) >> 24, attr((Object *)wheel, WHEEL_Saturation) >> 24);
            else if (cl == IDCMP_GADGETUP && g == grad)
                printf("cursore: %04lx, luminosita' %08lx\n", attr((Object *)grad, GRAD_CurVal), attr((Object *)wheel, WHEEL_Brightness));
        }
    }
    printf("aggiornamenti dalla ruota: %s\n", updates ? "si" : "no");
    RemoveGList(w, grad, -1);
    CloseWindow(w);
    DisposeObject(wheel); DisposeObject(grad);
    CloseLibrary(GradientSliderBase); CloseLibrary(ColorWheelBase);
    CloseLibrary(UtilityBase); CloseLibrary((struct Library *)IntuitionBase);
    printf("fine\n");
    return 0;
}
