/* BOOPSI: Intuition's object system.  Included by intuition.c.
 *
 * Classes and objects live in guest memory with the real layouts
 * (struct IClass, struct _Object before every object), so 68k code can
 * subclass the system classes and call DoMethod()/DoSuperMethod() from
 * amiga.lib directly through cl_Dispatcher.  The system classes are written
 * in C: their dispatcher hook points at a native stub, and when native code
 * calls one of them it skips the 68k round trip. */

#define CL_ENTRY 8
#define CL_SUPER 24
#define CL_ID 28
#define CL_INSTOFF 32
#define CL_INSTSIZE 34
#define CL_USERDATA 36
#define CL_SUBCOUNT 40
#define CL_OBJCOUNT 44
#define CL_FLAGS 48
#define CL_SIZE 52
#define CLF_INLIST 1
#define OCLASS(o) rd32((o) - 4)

#define OM_NEW 0x101
#define OM_DISPOSE 0x102
#define OM_SET 0x103
#define OM_GET 0x104
#define OM_ADDTAIL 0x105
#define OM_REMOVE 0x106
#define OM_NOTIFY 0x107
#define OM_UPDATE 0x108
#define OM_ADDMEMBER 0x109
#define OM_REMMEMBER 0x10A
#define OPUF_INTERIM 1

#define GM_HITTEST 0
#define GM_RENDER 1
#define GM_GOACTIVE 2
#define GM_HANDLEINPUT 3
#define GM_GOINACTIVE 4
#define GM_LAYOUT 6
#define GMR_MEACTIVE 0
#define GMR_NOREUSE 2
#define GMR_REUSE 4
#define GMR_VERIFY 8
#define GMR_GADGETHIT 4
#define GREDRAW_UPDATE 2
#define GREDRAW_REDRAW 1

#define IM_DRAW 0x202
#define IM_HITTEST 0x203
#define IM_ERASE 0x204
#define IM_DRAWFRAME 0x206
#define IM_FRAMEBOX 0x207
#define IM_HITFRAME 0x208
#define IM_ERASEFRAME 0x209
#define IDS_NORMAL 0
#define IDS_SELECTED 1
#define IDS_DISABLED 2
#define IDS_INACTIVENORMAL 5
#define IDS_INACTIVESELECTED 6
#define IDS_SELECTEDDISABLED 8

#define IDCMP_IDCMPUPDATE 0x00800000u
#define ICTARGET_IDCMP 0xFFFFFFFFu

/* attribute tags (NDK 3.2) */
#define GA_Left 0x80030001u
#define GA_RelRight 0x80030002u
#define GA_Top 0x80030003u
#define GA_RelBottom 0x80030004u
#define GA_Width 0x80030005u
#define GA_RelWidth 0x80030006u
#define GA_Height 0x80030007u
#define GA_RelHeight 0x80030008u
#define GA_Text 0x80030009u
#define GA_Image 0x8003000Au
#define GA_Border 0x8003000Bu
#define GA_SelectRender 0x8003000Cu
#define GA_Highlight 0x8003000Du
/* GA_Disabled (0x8003000E) comes from gadtools.inc */
#define GA_GZZGadget 0x8003000Fu
#define GA_ID 0x80030010u
#define GA_UserData 0x80030011u
#define GA_SpecialInfo 0x80030012u
#define GA_Selected 0x80030013u
#define GA_EndGadget 0x80030014u
#define GA_Immediate 0x80030015u
#define GA_RelVerify 0x80030016u
#define GA_FollowMouse 0x80030017u
#define GA_RightBorder 0x80030018u
#define GA_LeftBorder 0x80030019u
#define GA_TopBorder 0x8003001Au
#define GA_BottomBorder 0x8003001Bu
#define GA_ToggleSelect 0x8003001Cu
#define GA_SysGType 0x8003001Eu
#define GA_Previous 0x8003001Fu
#define GA_Next 0x80030020u
#define GA_DrawInfo 0x80030021u
#define GA_IntuiText 0x80030022u
#define GA_LabelImage 0x80030023u
/* GA_TabCycle (0x80030024) comes from gadtools.inc */
#define PGA_Freedom 0x80031001u
#define PGA_Borderless 0x80031002u
#define PGA_HorizPot 0x80031003u
#define PGA_HorizBody 0x80031004u
#define PGA_VertPot 0x80031005u
#define PGA_VertBody 0x80031006u
#define PGA_Total 0x80031007u
#define PGA_Visible 0x80031008u
#define PGA_Top 0x80031009u
#define PGA_NewLook 0x8003100Au
#define STRINGA_MaxChars 0x80032001u
#define STRINGA_Buffer 0x80032002u
#define STRINGA_UndoBuffer 0x80032003u
#define STRINGA_BufferPos 0x80032005u
#define STRINGA_DispPos 0x80032006u
#define STRINGA_Justification 0x80032010u
#define STRINGA_LongVal 0x80032011u
#define STRINGA_TextVal 0x80032012u
#define ICA_TARGET 0x80040001u
#define ICA_MAP 0x80040002u
#define ICSPECIAL_CODE 0x80040003u
#define IA_Left 0x80020001u
#define IA_Top 0x80020002u
#define IA_Width 0x80020003u
#define IA_Height 0x80020004u
#define IA_FGPen 0x80020005u
#define IA_BGPen 0x80020006u
#define IA_Data 0x80020007u
#define IA_Pens 0x8002000Eu
#define IA_Mode 0x80020012u
#define IA_APattern 0x80020010u
#define IA_APatSize 0x80020011u
#define IA_Recessed 0x80020015u
#define IA_DoubleEmboss 0x80020016u
#define IA_EdgesOnly 0x80020017u
#define IA_FrameType 0x8002001Bu
#define SYSIA_Size 0x8002000Bu
#define SYSIA_Which 0x8002000Du
#define SYSIA_DrawInfo 0x80020018u

#define FREEHORIZ 0x2
#define FREEVERT 0x4
#define AUTOKNOB 0x1
#define PROPBORDERLESS 0x8
#define KNOBHIT 0x100
#define MAXPOT 0xFFFFu

/* struct ExtGadget fields past struct Gadget */
#define G_GADGETID 38
#define G_USERDATA 40
#define G_MOREFLAGS 44
#define GFLG_LABELSTRING 0x1000
#define GFLG_LABELIMAGE 0x2000
#define GFLG_EXTENDED 0x8000
#define GACT_LONGINT 0x0800

/* the system classes */
enum { BC_ROOT = 1, BC_IMAGE, BC_FRAMEI, BC_SYSI, BC_FILLRECT, BC_ITEXTI, BC_GADGET, BC_BUTTONG,
       BC_FRBUTTON, BC_PROPG, BC_STRG, BC_IC, BC_MODEL, BC_GROUPG,
       BC_DT, BC_PICDT, BC_SNDDT, BC_ILBMDT, BC_PNGDT, BC_GIFDT, BC_BMPDT, BC_8SVXDT, BC_WAVEDT, BC_TEXTDT, BC_ASCIIDT, BC_CWHEEL, BC_GRADS, BC_POINTER, BC_MAX };

/* instance layout: offsets from the object pointer */
#define IMG_PRIV 20                     /* after struct Image */
#define FR_RECESSED (IMG_PRIV + 0)
#define FR_EDGES (IMG_PRIV + 1)
#define FR_TYPE (IMG_PRIV + 2)
#define SY_WHICH (IMG_PRIV + 0)
#define SY_DRI (IMG_PRIV + 4)
#define FI_PAT (IMG_PRIV + 0)
#define FI_PATSZ (IMG_PRIV + 4)
#define FI_MODE (IMG_PRIV + 5)
#define FI_SET (IMG_PRIV + 6)
#define GAD_TARGET 56                   /* after struct ExtGadget */
#define GAD_MAP 60
#define GAD_LOOP 64
#define GAD_STATE 68                    /* toggle state when the button went active */
#define GAD_SIZE 72
#define PR_INFO (GAD_SIZE + 0)          /* struct PropInfo (22) */
#define PR_TOTAL (GAD_SIZE + 24)
#define PR_VISIBLE (GAD_SIZE + 28)
#define PR_TOP (GAD_SIZE + 32)
#define PR_SIZE 36
#define ST_INFO (GAD_SIZE + 0)          /* struct StringInfo (36) */
#define ST_OWNBUF (GAD_SIZE + 36)       /* buffers we allocated */
#define ST_OWNUNDO (GAD_SIZE + 40)
#define ST_BUFSZ (GAD_SIZE + 44)
#define ST_EXT (GAD_SIZE + 48)          /* struct StringExtend (36): strgclass always has one */
#define ST_SIZE 84
#define GR_LIST (GAD_SIZE + 0)          /* groupgclass: members (MinList) */
#define GR_ACTIVE (GAD_SIZE + 12)       /* the member that is active */
#define GR_SIZE 16
#define IC_TARGET 0
#define IC_MAP 4
#define IC_LOOP 8
#define MD_LIST 12                      /* modelclass: member list after icclass */

static uint32_t bo_class[BC_MAX];
static uint32_t bo_stub;                /* native dispatcher entry */
static uint32_t bo_public[64];          /* AddClass()ed classes */
static int nbo_public;
static uint32_t bo_activate_str;        /* set by strgclass GM_GOACTIVE */

static int bo_builtin(uint32_t cl)
{
    for (int i = 1; i < BC_MAX; i++) if (bo_class[i] && bo_class[i] == cl) return i;
    return 0;
}

/* is obj an instance of the system class id (or of a subclass of it)? */
static int bo_isa(uint32_t obj, int id)
{
    if (!obj || !bo_class[id]) return 0;
    if (!mem_valid(obj - 4, 4)) return 0;
    for (uint32_t cl = OCLASS(obj); cl && mem_valid(cl, CL_SUPER + 4); cl = rd32(cl + CL_SUPER)) if (cl == bo_class[id]) return 1;
    return 0;
}

static uint32_t bo_dispatch(uint32_t cl, uint32_t obj, uint32_t msg);

/* call the dispatcher of class cl */
static uint32_t bo_call(uint32_t cl, uint32_t obj, uint32_t msg)
{
    if (!cl) return 0;
    uint32_t entry = rd32(cl + CL_ENTRY);
    if (entry == bo_stub && bo_builtin(cl)) return bo_dispatch(cl, obj, msg);
    if (!entry) return 0;
    cpu_t *c = &g_cpu;
    uint32_t sd[8], sa[8];
    memcpy(sd, c->d, sizeof sd);
    memcpy(sa, c->a, sizeof sa);
    c->a[0] = cl; c->a[2] = obj; c->a[1] = msg;
    cpu_call(c, entry);
    uint32_t r = c->d[0];
    memcpy(c->d, sd, sizeof sd);
    memcpy(c->a, sa, sizeof sa);
    return r;
}

/* Intuition sends the gadget methods (GM_*, ids below 0x100) to the hook in
 * Gadget.MutualExclude, which gadgetclass points at the object's class: a
 * program may make a GTYP_CUSTOMGADGET by hand with a hook of its own (the
 * Commodore Installer does), with no BOOPSI object around it */
static uint32_t bo_do(uint32_t obj, uint32_t msg)
{
    if (!obj) return 0;
    uint32_t hook = rd32(obj + 30);
    if (rd32(msg) < 0x100 && hook && hook != OCLASS(obj) && mem_valid(hook, 16)) return bo_call(hook, obj, msg);
    return bo_call(OCLASS(obj), obj, msg);
}
static uint32_t bo_super(uint32_t cl, uint32_t obj, uint32_t msg) { return bo_call(rd32(cl + CL_SUPER), obj, msg); }

/* a message in guest memory: up to 8 longwords */
static uint32_t bo_msg(int n, const uint32_t *w)
{
    uint32_t m = mem_alloc(32, MEMF_PUBLIC | MEMF_CLEAR);
    for (int i = 0; i < n && i < 8; i++) wr32(m + 4 * (uint32_t)i, w[i]);
    return m;
}
static void bo_msg_free(uint32_t m) { mem_free(m, 32); }

static uint32_t bo_do_n(uint32_t obj, int n, const uint32_t *w)
{
    uint32_t m = bo_msg(n, w), r = bo_do(obj, m);
    bo_msg_free(m);
    return r;
}

/* a tag list in guest memory from host pairs */
static uint32_t bo_tags(const uint32_t *pairs, int n)
{
    uint32_t t = mem_alloc(8 * (uint32_t)n + 8, MEMF_PUBLIC | MEMF_CLEAR);
    for (int i = 0; i < n; i++) { wr32(t + 8 * (uint32_t)i, pairs[2 * i]); wr32(t + 8 * (uint32_t)i + 4, pairs[2 * i + 1]); }
    return t;
}
static void bo_tags_free(uint32_t t, int n) { mem_free(t, 8 * (uint32_t)n + 8); }

static uint32_t bo_find_public(uint32_t id)
{
    if (!id) return 0;
    char *want = host_str(id);
    uint32_t found = 0;
    for (int i = 0; i < nbo_public && !found; i++) {
        uint32_t n = rd32(bo_public[i] + CL_ID);
        if (!n) continue;
        char *h = host_str(n);
        if (!strcmp(h, want)) found = bo_public[i];
        free(h);
    }
    free(want);
    return found;
}

static uint32_t make_class(uint32_t id, uint32_t superid, uint32_t superp, uint32_t isize)
{
    uint32_t super = superp ? superp : bo_find_public(superid);
    if (!super && (superid || superp)) return 0;
    uint32_t cl = mem_alloc(CL_SIZE, MEMF_PUBLIC | MEMF_CLEAR);
    wr32(cl + CL_SUPER, super);
    wr32(cl + CL_ID, id);
    if (super) {
        wr16(cl + CL_INSTOFF, rd16(super + CL_INSTOFF) + rd16(super + CL_INSTSIZE));
        wr32(super + CL_SUBCOUNT, rd32(super + CL_SUBCOUNT) + 1);
    }
    wr16(cl + CL_INSTSIZE, isize);
    return cl;
}

static void add_class(uint32_t cl)
{
    if (!cl || (rd32(cl + CL_FLAGS) & CLF_INLIST) || nbo_public >= 64) return;
    bo_public[nbo_public++] = cl;
    wr32(cl + CL_FLAGS, rd32(cl + CL_FLAGS) | CLF_INLIST);
}

static void remove_class(uint32_t cl)
{
    for (int i = 0; i < nbo_public; i++)
        if (bo_public[i] == cl) { bo_public[i] = bo_public[--nbo_public]; break; }
    wr32(cl + CL_FLAGS, rd32(cl + CL_FLAGS) & ~(uint32_t)CLF_INLIST);
}

/* ------------------------------------------------------------------ */
/* drawing helpers on a RastPort                                       */

static int dri_pen(uint32_t dri, int which)
{
    if (dri && rd32(dri + 4) && which < (int)rd16(dri + 2)) return rd16(rd32(dri + 4) + 2 * (uint32_t)which);
    wb_init();
    return wb.pens[which];
}

static void rp_bevel(uint32_t rp, int x, int y, int w, int h, int a, int b, int wide)
{
    if (w < 2 || h < 2) return;
    gfx_rp_line(rp, x, y, x + w - 2, y, a, JAM1);
    gfx_rp_line(rp, x, y, x, y + h - 1, a, JAM1);
    if (wide) gfx_rp_line(rp, x + 1, y, x + 1, y + h - 2, a, JAM1);
    gfx_rp_line(rp, x + 1, y + h - 1, x + w - 1, y + h - 1, b, JAM1);
    gfx_rp_line(rp, x + w - 1, y, x + w - 1, y + h - 1, b, JAM1);
    if (wide) gfx_rp_line(rp, x + w - 2, y + 1, x + w - 2, y + h - 1, b, JAM1);
}

static void rp_ghost(uint32_t rp, int x, int y, int w, int h, int p)
{
    /* the ghosting pattern {$8888, $2222} of Intuition, aligned to the raster */
    for (int yy = y; yy < y + h; yy++)
        for (int xx = x + ((((yy & 1) * 2) - x) & 3); xx < x + w; xx += 4) gfx_rp_fill(rp, xx, yy, xx, yy, p, JAM1);
}

static void rp_text_center(uint32_t rp, int x, int y, int w, int h, uint32_t s, int fg)
{
    if (!s) return;
    int n = 0;
    while (n < 256 && rd8(s + (uint32_t)n)) n++;
    char buf[257] = { 0 };
    int k = 0, ul = -1;
    for (int i = 0; i < n; i++) {
        if (rd8(s + (uint32_t)i) == '_' && i + 1 < n && ul < 0) { ul = k; continue; }
        buf[k++] = (char)rd8(s + (uint32_t)i);
    }
    int tx = x + (w - 8 * k) / 2, ty = y + (h - 8) / 2;
    gfx_rp_text(rp, tx, ty, (const uint8_t *)buf, k, fg, 0, JAM1);
    if (ul >= 0) gfx_rp_line(rp, tx + 8 * ul, ty + 8, tx + 8 * ul + 7, ty + 8, fg, JAM1);
}

/* draw a frame like frameiclass does */
static void draw_frame_box(uint32_t rp, int x, int y, int w, int h, int type, int recessed, int edges, int state, uint32_t dri)
{
    int shine = dri_pen(dri, P_SHINE), shadow = dri_pen(dri, P_SHADOW);
    int sel = state == IDS_SELECTED || state == IDS_INACTIVESELECTED || state == IDS_SELECTEDDISABLED;
    if (sel) recessed = !recessed;
    int a = recessed ? shadow : shine, b = recessed ? shine : shadow;
    if (!edges) gfx_rp_fill(rp, x + 1, y + 1, x + w - 2, y + h - 2, dri_pen(dri, sel ? P_FILL : P_BACKGROUND), JAM2);
    switch (type) {
    case 0: rp_bevel(rp, x, y, w, h, a, b, 0); break;              /* FRAME_DEFAULT */
    case 2:                                                        /* FRAME_RIDGE */
        rp_bevel(rp, x, y, w, h, a, b, 1);
        rp_bevel(rp, x + 2, y + 1, w - 4, h - 2, b, a, 1);
        break;
    case 3:                                                        /* FRAME_ICONDROPBOX */
        rp_bevel(rp, x, y, w, h, a, b, 1);
        rp_bevel(rp, x + 4, y + 2, w - 8, h - 4, b, a, 1);
        break;
    default: rp_bevel(rp, x, y, w, h, a, b, 1); break;            /* FRAME_BUTTON */
    }
}

static void draw_arrow(uint32_t rp, int x, int y, int w, int h, int dir, int p)   /* 0 left 1 up 2 right 3 down */
{
    int cx = x + w / 2, cy = y + h / 2;
    for (int i = 0; i < 4; i++) {
        switch (dir) {
        case 0: gfx_rp_line(rp, cx - 2 + i, cy - i, cx - 2 + i, cy + i, p, JAM1); break;
        case 2: gfx_rp_line(rp, cx + 2 - i, cy - i, cx + 2 - i, cy + i, p, JAM1); break;
        case 1: gfx_rp_line(rp, cx - i, cy - 2 + i, cx + i, cy - 2 + i, p, JAM1); break;
        default: gfx_rp_line(rp, cx - i, cy + 2 - i, cx + i, cy + 2 - i, p, JAM1); break;
        }
    }
}

static void draw_sysimage(uint32_t rp, int which, int x, int y, int w, int h, int state, uint32_t dri)
{
    int sel = state == IDS_SELECTED || state == IDS_INACTIVESELECTED;
    int shine = dri_pen(dri, P_SHINE), shadow = dri_pen(dri, P_SHADOW), text = dri_pen(dri, P_TEXT);
    switch (which) {
    case 10: case 11: case 12: case 13: {                         /* arrows */
        gfx_rp_fill(rp, x, y, x + w - 1, y + h - 1, dri_pen(dri, sel ? P_FILL : P_BACKGROUND), JAM2);
        rp_bevel(rp, x, y, w, h, sel ? shadow : shine, sel ? shine : shadow, 0);
        static const int dir[4] = { 0, 1, 2, 3 };
        draw_arrow(rp, x, y, w, h, dir[which - 10], sel ? dri_pen(dri, P_FILLTEXT) : text);
        break;
    }
    case 14:                                                       /* CHECKIMAGE */
        gfx_rp_fill(rp, x, y, x + w - 1, y + h - 1, dri_pen(dri, P_BACKGROUND), JAM2);
        rp_bevel(rp, x, y, w, h, shine, shadow, 1);
        if (sel) {
            int bx = x + w / 2 - 6, by = y + h / 2 - 3;
            for (int i = 0; i < 3; i++) gfx_rp_line(rp, bx + i, by + 3 + i, bx + i + 1, by + 3 + i, text, JAM1);
            for (int i = 0; i < 6; i++) gfx_rp_line(rp, bx + 3 + i, by + 5 - i, bx + 4 + i, by + 5 - i, text, JAM1);
        }
        break;
    case 15:                                                       /* MXIMAGE */
        gfx_rp_fill(rp, x, y, x + w - 1, y + h - 1, dri_pen(dri, sel ? P_FILL : P_BACKGROUND), JAM2);
        rp_bevel(rp, x, y, w, h, sel ? shadow : shine, sel ? shine : shadow, 1);
        break;
    case 16: {                                                     /* MENUCHECK */
        int bx = x + 2, by = y + 1;
        for (int i = 0; i < 3; i++) gfx_rp_line(rp, bx + i, by + 3 + i, bx + i + 1, by + 3 + i, dri_pen(dri, P_BARDETAIL), JAM1);
        for (int i = 0; i < 6; i++) gfx_rp_line(rp, bx + 3 + i, by + 5 - i, bx + 4 + i, by + 5 - i, dri_pen(dri, P_BARDETAIL), JAM1);
        break;
    }
    case 17:                                                       /* AMIGAKEY */
        gfx_rp_fill(rp, x, y, x + w - 1, y + h - 1, dri_pen(dri, P_BARDETAIL), JAM2);
        gfx_rp_text(rp, x + (w - 8) / 2, y, (const uint8_t *)"A", 1, dri_pen(dri, P_BARBLOCK), 0, JAM1);
        break;
    default:                                                       /* window gadgets */
        gfx_rp_fill(rp, x, y, x + w - 1, y + h - 1, dri_pen(dri, sel ? P_FILL : P_BACKGROUND), JAM2);
        rp_bevel(rp, x, y, w, h, sel ? shadow : shine, sel ? shine : shadow, 0);
        if (which == 3) gfx_rp_fill(rp, x + w / 2 - 2, y + h / 2 - 2, x + w / 2 + 1, y + h / 2 + 1, text, JAM2);   /* close */
        else if (which == 0 || which == 1) {                       /* depth / zoom */
            rp_bevel(rp, x + 4, y + 2, w / 2, h / 2, text, text, 0);
            rp_bevel(rp, x + w / 2 - 2, y + h / 2 - 1, w / 2, h / 2, text, text, 0);
        } else if (which == 2) {                                   /* size */
            for (int i = 0; i < 6; i++) gfx_rp_line(rp, x + w - 4 - i, y + h - 3, x + w - 4, y + h - 3 - i, text, JAM1);
        }
        break;
    }
}

/* ------------------------------------------------------------------ */
/* gadget support                                                      */

static iwin_t *win_with_gadget(uint32_t g)
{
    for (int i = 0; i < MAXWIN; i++)
        if (wins[i])
            for (uint32_t x = rd32(wins[i]->win + W_FIRSTGADGET); x; x = rd32(x + G_NEXT))
                if (x == g) return wins[i];
    return NULL;
}

/* a GadgetInfo for window iw (one per window, refreshed on use) */
static uint32_t gad_info(iwin_t *iw)
{
    static uint32_t gi[MAXWIN + 1];
    int slot = MAXWIN;
    for (int i = 0; i < MAXWIN; i++) if (wins[i] == iw) slot = i;
    if (!gi[slot]) gi[slot] = mem_alloc(64, MEMF_PUBLIC | MEMF_CLEAR);
    uint32_t g = gi[slot];
    if (!iw) return 0;
    wr32(g + 0, iw->scr->guest);
    wr32(g + 4, iw->win);
    wr32(g + 8, 0);
    wr32(g + 12, gad_rp(iw));
    wr32(g + 16, iw->layer);
    wr16(g + 20, (uint32_t)(iw->brp ? iw->bl : 0));
    wr16(g + 22, (uint32_t)(iw->brp ? iw->bt : 0));
    wr16(g + 24, (uint32_t)(iw->brp ? iw->w - iw->bl - iw->br : iw->w));
    wr16(g + 26, (uint32_t)(iw->brp ? iw->h - iw->bt - iw->bb : iw->h));
    wr8(g + 28, rd8(iw->win + W_DETAILPEN));
    wr8(g + 29, rd8(iw->win + W_BLOCKPEN));
    wr32(g + 30, iw->scr->drawinfo);
    return g;
}

/* draw an image: planar, or BOOPSI (IM_DRAW / IM_DRAWFRAME) */
static void draw_image_state(uint32_t rp, uint32_t img, int x, int y, int state, uint32_t dri, int fw, int fh)
{
    if (!img) return;
    if ((int16_t)rd16(img + 8) != -1) { gfx_rp_image(rp, img, x, y); return; }
    uint32_t w[6] = { fw > 0 ? IM_DRAWFRAME : IM_DRAW, rp, ((uint32_t)(uint16_t)x << 16) | (uint16_t)y, (uint32_t)state, dri,
                      ((uint32_t)(uint16_t)fw << 16) | (uint16_t)fh };
    bo_do_n(img, 6, w);
}

/* --- proportional gadgets (classic PROPGADGET and propgclass) --- */

static void prop_container(int x, int y, int w, int h, uint32_t pi, int *cx, int *cy, int *cw, int *ch)
{
    int bl = (rd16(pi) & PROPBORDERLESS) ? 0 : 1;
    *cx = x + bl * 2; *cy = y + bl; *cw = w - bl * 4; *ch = h - bl * 2;
    if (*cw < 1) *cw = 1;
    if (*ch < 1) *ch = 1;
}

static void prop_knob(uint32_t pi, int cx, int cy, int cw, int ch, int *kx, int *ky, int *kw, int *kh)
{
    uint32_t fl = rd16(pi);
    int hb = rd16(pi + 6), vb = rd16(pi + 8), hp = rd16(pi + 2), vp = rd16(pi + 4);
    *kw = cw; *kh = ch; *kx = cx; *ky = cy;
    if (fl & FREEHORIZ) {
        *kw = (int)((long)cw * hb / MAXPOT);
        if (*kw < 6) *kw = 6;
        if (*kw > cw) *kw = cw;
        *kx = cx + (int)((long)(cw - *kw) * hp / MAXPOT);
    }
    if (fl & FREEVERT) {
        *kh = (int)((long)ch * vb / MAXPOT);
        if (*kh < 4) *kh = 4;
        if (*kh > ch) *kh = ch;
        *ky = cy + (int)((long)(ch - *kh) * vp / MAXPOT);
    }
}

static void prop_render(iwin_t *iw, uint32_t rp, uint32_t g, int x, int y, int w, int h)
{
    uint32_t pi = rd32(g + G_SPECIAL);
    if (!pi) return;
    gscreen_t *s = iw->scr;
    int cx, cy, cw, ch, kx, ky, kw, kh;
    prop_container(x, y, w, h, pi, &cx, &cy, &cw, &ch);
    gfx_rp_fill(rp, cx, cy, cx + cw - 1, cy + ch - 1, pen(s, P_BACKGROUND), JAM2);
    if (!(rd16(pi) & PROPBORDERLESS)) rp_bevel(rp, x, y, w, h, pen(s, P_SHADOW), pen(s, P_SHINE), 1);
    prop_knob(pi, cx, cy, cw, ch, &kx, &ky, &kw, &kh);
    if ((rd16(pi) & AUTOKNOB) || !rd32(g + G_RENDER)) {
        int hit = (rd16(pi) & KNOBHIT) != 0;
        gfx_rp_fill(rp, kx, ky, kx + kw - 1, ky + kh - 1, pen(s, hit ? P_FILL : P_BACKGROUND), JAM2);
        rp_bevel(rp, kx, ky, kw, kh, pen(s, P_SHINE), pen(s, P_SHADOW), 1);
    } else {
        gfx_rp_image(rp, rd32(g + G_RENDER), kx, ky);
    }
    if (rd16(g + G_FLAGS) & 0x100) rp_ghost(rp, x, y, w, h, pen(s, P_BLOCK));
}

/* mouse at (mx,my) in window coordinates; what: 0 down 1 move 2 up.
 * Returns 1 if the pots changed. grab holds the offset inside the knob. */
static int prop_track(iwin_t *iw, uint32_t g, int mx, int my, int what, int *grab, int *dragging)
{
    uint32_t pi = rd32(g + G_SPECIAL);
    if (!pi) return 0;
    int x, y, w, h, cx, cy, cw, ch, kx, ky, kw, kh;
    gad_box(iw, g, &x, &y, &w, &h);
    prop_container(x, y, w, h, pi, &cx, &cy, &cw, &ch);
    prop_knob(pi, cx, cy, cw, ch, &kx, &ky, &kw, &kh);
    uint32_t fl = rd16(pi);
    int ohp = rd16(pi + 2), ovp = rd16(pi + 4);
    if (what == 0) {
        if (mx >= kx && mx < kx + kw && my >= ky && my < ky + kh) {
            *dragging = 1;
            *grab = (fl & FREEVERT) ? my - ky : mx - kx;
            wr16(pi, fl | KNOBHIT);
            return 0;
        }
        *dragging = 0;                                     /* click beside the knob: one page */
        if (fl & FREEHORIZ) {
            int64_t step = rd16(pi + 6) ? rd16(pi + 6) : MAXPOT / 8, v = ohp + (mx < kx ? -step : step);
            wr16(pi + 2, (uint32_t)(v < 0 ? 0 : v > (int64_t)MAXPOT ? MAXPOT : v));
        }
        if (fl & FREEVERT) {
            int64_t step = rd16(pi + 8) ? rd16(pi + 8) : MAXPOT / 8, v = ovp + (my < ky ? -step : step);
            wr16(pi + 4, (uint32_t)(v < 0 ? 0 : v > (int64_t)MAXPOT ? MAXPOT : v));
        }
    } else if (*dragging) {
        if ((fl & FREEHORIZ) && cw > kw) {
            int64_t v = (int64_t)(mx - *grab - cx) * MAXPOT / (cw - kw);
            wr16(pi + 2, (uint32_t)(v < 0 ? 0 : v > (int64_t)MAXPOT ? MAXPOT : v));
        }
        if ((fl & FREEVERT) && ch > kh) {
            int64_t v = (int64_t)(my - *grab - cy) * MAXPOT / (ch - kh);
            wr16(pi + 4, (uint32_t)(v < 0 ? 0 : v > (int64_t)MAXPOT ? MAXPOT : v));
        }
        if (what == 2) { *dragging = 0; wr16(pi, rd16(pi) & ~(uint32_t)KNOBHIT); }
    }
    return rd16(pi + 2) != (uint32_t)ohp || rd16(pi + 4) != (uint32_t)ovp;
}

/* propgclass: Top/Total/Visible <-> pots and bodies */
static void prop_from_top(uint32_t o)
{
    uint32_t pi = o + PR_INFO;
    int64_t total = (int32_t)rd32(o + PR_TOTAL), vis = (int32_t)rd32(o + PR_VISIBLE), top = (int32_t)rd32(o + PR_TOP);
    if (top > total - vis) top = total - vis;
    if (top < 0) top = 0;
    wr32(o + PR_TOP, (uint32_t)top);
    uint32_t body = (vis >= total || total <= 0) ? MAXPOT : (uint32_t)(vis * (int64_t)MAXPOT / total);
    uint32_t pot = total > vis ? (uint32_t)(top * (int64_t)MAXPOT / (total - vis)) : 0;
    if (rd16(pi) & FREEHORIZ) { wr16(pi + 2, pot); wr16(pi + 6, body); }
    else { wr16(pi + 4, pot); wr16(pi + 8, body); }
}

static int prop_to_top(uint32_t o)
{
    uint32_t pi = o + PR_INFO;
    int64_t total = (int32_t)rd32(o + PR_TOTAL), vis = (int32_t)rd32(o + PR_VISIBLE);
    int64_t pot = (rd16(pi) & FREEHORIZ) ? rd16(pi + 2) : rd16(pi + 4);
    int64_t top = total > vis ? (pot * (total - vis) + MAXPOT / 2) / MAXPOT : 0;
    int changed = top != (int32_t)rd32(o + PR_TOP);
    wr32(o + PR_TOP, (uint32_t)top);
    return changed;
}

/* ------------------------------------------------------------------ */
/* notification (gadgetclass, icclass, modelclass)                     */

#define NOTIFY_RING 32
static uint32_t notify_ring[NOTIFY_RING];
static int notify_next;

/* send attrs (host pairs) from obj to its ICA_TARGET */
static void bo_notify(uint32_t obj, uint32_t gi, uint32_t flags, const uint32_t *pairs, int n)
{
    uint32_t w[4] = { OM_NOTIFY, 0, gi, flags };
    w[1] = bo_tags(pairs, n);
    bo_do_n(obj, 4, w);
    bo_tags_free(w[1], n);
}

/* default OM_NOTIFY: map the attributes and pass them to the target */
static uint32_t ic_forward(uint32_t obj, uint32_t tgt_off, uint32_t map_off, uint32_t loop_off, uint32_t msg)
{
    uint32_t target = rd32(obj + tgt_off), map = rd32(obj + map_off);
    if (!target || rd32(obj + loop_off)) return 0;
    uint32_t attrs = rd32(msg + 4), gi = rd32(msg + 8), flags = rd32(msg + 12);
    uint32_t pairs[64];
    int n = 0;
    uint32_t code = 0;
    for (uint32_t p = attrs, t; (t = next_tag(&p)) && n < 31;) {
        uint32_t tag = rd32(t), v = rd32(t + 4);
        if (tag == ICSPECIAL_CODE) { code = v; continue; }
        for (uint32_t q = map, m; (m = next_tag(&q));) if (rd32(m) == tag) { tag = rd32(m + 4); break; }
        if (tag == 1) continue;                            /* mapped to TAG_IGNORE */
        pairs[2 * n] = tag; pairs[2 * n + 1] = v; n++;
    }
    if (target == ICTARGET_IDCMP) {
        iwin_t *iw = gi ? find_win(rd32(gi + 4)) : NULL;
        if (!iw || !(rd32(iw->win + W_IDCMPFLAGS) & IDCMP_IDCMPUPDATE)) return 0;
        if (!notify_ring[notify_next]) notify_ring[notify_next] = mem_alloc(8 * 32 + 8, MEMF_PUBLIC | MEMF_CLEAR);
        uint32_t tl = notify_ring[notify_next];
        notify_next = (notify_next + 1) % NOTIFY_RING;
        for (int i = 0; i < n; i++) { wr32(tl + 8 * (uint32_t)i, pairs[2 * i]); wr32(tl + 8 * (uint32_t)i + 4, pairs[2 * i + 1]); }
        wr32(tl + 8 * (uint32_t)n, 0);
        post(iw, IDCMP_IDCMPUPDATE, code, 0, tl);
        return 1;
    }
    wr32(obj + loop_off, 1);
    uint32_t w[4] = { OM_UPDATE, bo_tags(pairs, n), gi, flags };
    bo_do_n(target, 4, w);
    bo_tags_free(w[1], n);
    wr32(obj + loop_off, 0);
    return 1;
}

/* ------------------------------------------------------------------ */
/* system class methods                                                */

static uint32_t image_set(uint32_t o, uint32_t tags)
{
    uint32_t r = 0;
    for (uint32_t p = tags, t; (t = next_tag(&p));) {
        uint32_t v = rd32(t + 4);
        switch (rd32(t)) {
        case IA_Left: wr16(o + 0, v); r = 1; break;
        case IA_Top: wr16(o + 2, v); r = 1; break;
        case IA_Width: wr16(o + 4, v); r = 1; break;
        case IA_Height: wr16(o + 6, v); r = 1; break;
        case IA_FGPen: wr8(o + 14, v); r = 1; break;
        case IA_BGPen: wr8(o + 15, v); r = 1; break;
        case IA_Data: wr32(o + 10, v); r = 1; break;
        }
    }
    return r;
}

static uint32_t image_get(uint32_t o, uint32_t msg)
{
    uint32_t id = rd32(msg + 4), st = rd32(msg + 8), v;
    switch (id) {
    case IA_Left: v = (uint32_t)(int32_t)(int16_t)rd16(o); break;
    case IA_Top: v = (uint32_t)(int32_t)(int16_t)rd16(o + 2); break;
    case IA_Width: v = rd16(o + 4); break;
    case IA_Height: v = rd16(o + 6); break;
    case IA_FGPen: v = rd8(o + 14); break;
    case IA_BGPen: v = rd8(o + 15); break;
    case IA_Data: v = rd32(o + 10); break;
    default: return 0;
    }
    if (st) wr32(st, v);
    return 1;
}

static void img_origin(uint32_t o, uint32_t msg, int *x, int *y, int *w, int *h)
{
    uint32_t off = rd32(msg + 8);
    *x = (int16_t)rd16(o) + (int16_t)(off >> 16);
    *y = (int16_t)rd16(o + 2) + (int16_t)(off & 0xFFFF);
    *w = (int16_t)rd16(o + 4); *h = (int16_t)rd16(o + 6);
    if (rd32(msg) == IM_DRAWFRAME || rd32(msg) == IM_ERASEFRAME) {
        uint32_t dim = rd32(msg + 20);
        if ((int16_t)(dim >> 16) > 0) *w = (int16_t)(dim >> 16);
        if ((int16_t)(dim & 0xFFFF) > 0) *h = (int16_t)(dim & 0xFFFF);
    }
}

/* init: OM_NEW; otherwise OM_SET/OM_UPDATE, where the creation-only
 * attributes (GA_ID, GA_Previous, the activation flags) are ignored */
static uint32_t gadget_set(uint32_t o, uint32_t tags, int init)
{
    uint32_t r = 0;
    for (uint32_t p = tags, t; (t = next_tag(&p));) {
        uint32_t v = rd32(t + 4), fl = rd16(o + G_FLAGS), act = rd16(o + G_ACTIVATION), tag = rd32(t);
        if (!init && (tag == GA_ID || tag == GA_Previous || tag == GA_SysGType || (tag >= GA_EndGadget && tag <= GA_ToggleSelect)))
            continue;
        switch (tag) {
        case GA_Left: wr16(o + G_LEFT, v); fl &= ~0x10u; r = 1; break;
        case GA_RelRight: wr16(o + G_LEFT, v); fl |= 0x10; r = 1; break;
        case GA_Top: wr16(o + G_TOP, v); fl &= ~0x08u; r = 1; break;
        case GA_RelBottom: wr16(o + G_TOP, v); fl |= 0x08; r = 1; break;
        case GA_Width: wr16(o + G_WIDTH, v); fl &= ~0x20u; r = 1; break;
        case GA_RelWidth: wr16(o + G_WIDTH, v); fl |= 0x20; r = 1; break;
        case GA_Height: wr16(o + G_HEIGHT, v); fl &= ~0x40u; r = 1; break;
        case GA_RelHeight: wr16(o + G_HEIGHT, v); fl |= 0x40; r = 1; break;
        case GA_Text: wr32(o + G_TEXT, v); fl = (fl & ~0x3000u) | GFLG_LABELSTRING; r = 1; break;
        case GA_IntuiText: wr32(o + G_TEXT, v); fl &= ~0x3000u; r = 1; break;
        case GA_LabelImage: wr32(o + G_TEXT, v); fl = (fl & ~0x3000u) | GFLG_LABELIMAGE; r = 1; break;
        case GA_Image: wr32(o + G_RENDER, v); fl |= 0x4; r = 1; break;
        case GA_Border: wr32(o + G_RENDER, v); fl &= ~0x4u; r = 1; break;
        case GA_SelectRender: wr32(o + G_SELECT, v); fl = (fl & ~3u) | 2; r = 1; break;
        case GA_Highlight: fl = (fl & ~3u) | (v & 3); break;
        case GA_Disabled: fl = v ? fl | 0x100 : fl & ~0x100u; r = 1; break;
        case GA_Selected: fl = v ? fl | 0x80 : fl & ~0x80u; r = 1; break;
        case GA_ID: wr16(o + G_GADGETID, v); break;
        case GA_UserData: wr32(o + G_USERDATA, v); break;
        case GA_SpecialInfo: wr32(o + G_SPECIAL, v); break;
        case GA_Immediate: act = v ? act | 2 : act & ~2u; break;
        case GA_RelVerify: act = v ? act | 1 : act & ~1u; break;
        case GA_EndGadget: act = v ? act | 4 : act & ~4u; break;
        case GA_FollowMouse: act = v ? act | 8 : act & ~8u; break;
        case GA_RightBorder: act = v ? act | 0x10 : act & ~0x10u; break;
        case GA_LeftBorder: act = v ? act | 0x20 : act & ~0x20u; break;
        case GA_TopBorder: act = v ? act | 0x40 : act & ~0x40u; break;
        case GA_BottomBorder: act = v ? act | 0x80 : act & ~0x80u; break;
        case GA_ToggleSelect: act = v ? act | 0x100 : act & ~0x100u; break;
        case GA_TabCycle: fl = v ? fl | 0x200 : fl & ~0x200u; break;
        case GA_Previous: if (v) wr32(v + G_NEXT, o); break;
        case ICA_TARGET: wr32(o + GAD_TARGET, v); break;
        case ICA_MAP: wr32(o + GAD_MAP, v); break;
        }
        wr16(o + G_FLAGS, fl);
        wr16(o + G_ACTIVATION, act);
    }
    return r;
}

static uint32_t gadget_get(uint32_t o, uint32_t msg)
{
    uint32_t id = rd32(msg + 4), st = rd32(msg + 8), v;
    switch (id) {
    case GA_ID: v = rd16(o + G_GADGETID); break;
    case GA_UserData: v = rd32(o + G_USERDATA); break;
    case GA_Selected: v = (rd16(o + G_FLAGS) & 0x80) != 0; break;
    case GA_Disabled: v = (rd16(o + G_FLAGS) & 0x100) != 0; break;
    case GA_Left: case GA_RelRight: v = (uint32_t)(int32_t)(int16_t)rd16(o + G_LEFT); break;
    case GA_Top: case GA_RelBottom: v = (uint32_t)(int32_t)(int16_t)rd16(o + G_TOP); break;
    case GA_Width: case GA_RelWidth: v = (uint32_t)(int32_t)(int16_t)rd16(o + G_WIDTH); break;
    case GA_Height: case GA_RelHeight: v = (uint32_t)(int32_t)(int16_t)rd16(o + G_HEIGHT); break;
    case GA_Text: case GA_IntuiText: case GA_LabelImage: v = rd32(o + G_TEXT); break;
    case GA_Image: v = rd32(o + G_RENDER); break;
    case ICA_TARGET: v = rd32(o + GAD_TARGET); break;
    case ICA_MAP: v = rd32(o + GAD_MAP); break;
    default: return 0;
    }
    if (st) wr32(st, v);
    return 1;
}

static int gad_state(uint32_t g, iwin_t *iw)
{
    int sel = (rd16(g + G_FLAGS) & 0x80) != 0, dis = (rd16(g + G_FLAGS) & 0x100) != 0;
    if (dis) return sel ? IDS_SELECTEDDISABLED : IDS_DISABLED;
    if (iw && !iw->active && !iw->own) return sel ? IDS_INACTIVESELECTED : IDS_INACTIVENORMAL;
    return sel ? IDS_SELECTED : IDS_NORMAL;
}

static void button_render(int frame, uint32_t o, uint32_t gi, uint32_t rp)
{
    iwin_t *iw = gi ? find_win(rd32(gi + 4)) : win_with_gadget(o);
    if (!iw || !rp) return;
    int x, y, w, h;
    gad_box(iw, o, &x, &y, &w, &h);
    uint32_t fl = rd16(o + G_FLAGS), img = rd32(o + G_RENDER), dri = iw->scr->drawinfo;
    int state = gad_state(o, iw), sel = (fl & 0x80) != 0;
    if (frame && !img) draw_frame_box(rp, x, y, w, h, 1, 0, 0, state, dri);
    if (fl & 0x4) {
        uint32_t use = sel && (fl & 3) == 2 && rd32(o + G_SELECT) ? rd32(o + G_SELECT) : img;
        if (frame && use && (int16_t)rd16(use + 8) == -1) draw_image_state(rp, use, x, y, state, dri, w, h);
        else draw_image_state(rp, use, x, y, state, dri, 0, 0);
    } else if (img) {
        gfx_rp_fill(rp, x, y, x + w - 1, y + h - 1, pen(iw->scr, sel ? P_FILL : P_BACKGROUND), JAM2);
        draw_border(rp, img, x, y);
    }
    uint32_t lab = rd32(o + G_TEXT);
    if (lab) {
        int fg = pen(iw->scr, sel ? P_FILLTEXT : P_TEXT);
        if (fl & GFLG_LABELSTRING) rp_text_center(rp, x, y, w, h, lab, fg);
        else if (fl & GFLG_LABELIMAGE) {
            int iw2 = (int16_t)rd16(lab + 4), ih2 = (int16_t)rd16(lab + 6);
            draw_image_state(rp, lab, x + (w - iw2) / 2, y + (h - ih2) / 2, state, dri, 0, 0);
        } else print_itext(rp, lab, x, y);
    }
    if (sel && (fl & 3) == 0 && !(fl & 0x4) && !frame) gfx_rp_fill(rp, x, y, x + w - 1, y + h - 1, 0, COMPLEMENT);
    if (fl & 0x100) rp_ghost(rp, x, y, w, h, pen(iw->scr, P_BLOCK));
}

/* draw the text of a string gadget: shared with Intuition's STRGADGET */
static void string_render_text(iwin_t *iw, uint32_t rp, uint32_t g, int x, int y, int w, int h);

/* groupgclass: the member under (x, y) in window coordinates */
static uint32_t group_member_at(iwin_t *iw, uint32_t o, int x, int y)
{
    uint32_t hit = 0;
    for (uint32_t n = rd32(o + GR_LIST); n && rd32(n); n = rd32(n)) {
        uint32_t m = n + 12;
        int mx, my, mw, mh;
        gad_box(iw, m, &mx, &my, &mw, &mh);
        if (x >= mx && y >= my && x < mx + mw && y < my + mh && !(rd16(m + G_FLAGS) & 0x100)) hit = m;
    }
    return hit;
}

/* forward a GM_ message carrying gpi_Mouse/gpht_Mouse (window -> member relative) */
static uint32_t group_forward(iwin_t *iw, uint32_t o, uint32_t m, uint32_t msg, int mouse_off)
{
    int gx, gy, gw, gh, mx, my, mw, mh;
    gad_box(iw, o, &gx, &gy, &gw, &gh);
    gad_box(iw, m, &mx, &my, &mw, &mh);
    uint32_t w[6];
    for (int i = 0; i < 6; i++) w[i] = rd32(msg + 4 * (uint32_t)i);
    if (mouse_off) {
        uint32_t ms = w[mouse_off / 4];
        int px = (int16_t)(ms >> 16) + gx - mx, py = (int16_t)(ms & 0xFFFF) + gy - my;
        w[mouse_off / 4] = ((uint32_t)(uint16_t)px << 16) | (uint16_t)py;
    }
    return bo_do_n(m, 6, w);
}

/* the group's box: around all its members */
static void group_bounds(uint32_t o)
{
    int x0 = 1 << 30, y0 = 1 << 30, x1 = -(1 << 30), y1 = -(1 << 30), any = 0;
    for (uint32_t n = rd32(o + GR_LIST); n && rd32(n); n = rd32(n)) {
        uint32_t m = n + 12;
        int x = (int16_t)rd16(m + G_LEFT), y = (int16_t)rd16(m + G_TOP), w = (int16_t)rd16(m + G_WIDTH), h = (int16_t)rd16(m + G_HEIGHT);
        if (x < x0) x0 = x;
        if (y < y0) y0 = y;
        if (x + w > x1) x1 = x + w;
        if (y + h > y1) y1 = y + h;
        any = 1;
    }
    if (!any) return;
    int gx = (int16_t)rd16(o + G_LEFT), gy = (int16_t)rd16(o + G_TOP);
    int gx1 = gx + (int16_t)rd16(o + G_WIDTH), gy1 = gy + (int16_t)rd16(o + G_HEIGHT);
    if (rd16(o + G_WIDTH) == 0 && rd16(o + G_HEIGHT) == 0) { gx = x0; gy = y0; gx1 = x1; gy1 = y1; }
    if (x0 < gx) gx = x0;
    if (y0 < gy) gy = y0;
    if (x1 > gx1) gx1 = x1;
    if (y1 > gy1) gy1 = y1;
    wr16(o + G_LEFT, (uint32_t)gx); wr16(o + G_TOP, (uint32_t)gy);
    wr16(o + G_WIDTH, (uint32_t)(gx1 - gx)); wr16(o + G_HEIGHT, (uint32_t)(gy1 - gy));
}

static uint32_t dt_dispatch(int id, uint32_t cl, uint32_t o, uint32_t msg);
static uint32_t cw_dispatch(int id, uint32_t cl, uint32_t o, uint32_t msg);

static uint32_t bo_dispatch(uint32_t cl, uint32_t o, uint32_t msg)
{
    int id = bo_builtin(cl);
    uint32_t m = rd32(msg);
    switch (id) {
    case BC_ROOT:
        switch (m) {
        case OM_NEW: {                                     /* o is the true class */
            uint32_t size = 12 + rd16(o + CL_INSTOFF) + rd16(o + CL_INSTSIZE);
            uint32_t mem = mem_alloc(size, MEMF_PUBLIC | MEMF_CLEAR);
            if (!mem) return 0;
            wr32(mem + 8, o);
            wr32(o + CL_OBJCOUNT, rd32(o + CL_OBJCOUNT) + 1);
            return mem + 12;
        }
        case OM_DISPOSE: {
            uint32_t tc = OCLASS(o);
            wr32(tc + CL_OBJCOUNT, rd32(tc + CL_OBJCOUNT) - 1);
            mem_free(o - 12, 12 + rd16(tc + CL_INSTOFF) + rd16(tc + CL_INSTSIZE));
            return 0;
        }
        case OM_ADDTAIL: list_addtail(rd32(msg + 4), o - 12); return 0;
        case OM_REMOVE: list_remove(o - 12); return 0;
        default: return 0;
        }

    case BC_IMAGE:
        switch (m) {
        case OM_NEW: {
            uint32_t ob = bo_super(cl, o, msg);
            if (!ob) return 0;
            wr16(ob + 8, 0xFFFF);                          /* CUSTOMIMAGEDEPTH */
            wr8(ob + 14, 1);                               /* FGPen */
            image_set(ob, rd32(msg + 4));
            return ob;
        }
        case OM_SET: case OM_UPDATE: return image_set(o, rd32(msg + 4)) | bo_super(cl, o, msg);
        case OM_GET: return image_get(o, msg) ? 1 : bo_super(cl, o, msg);
        case IM_HITTEST: case IM_HITFRAME: {
            uint32_t pt = rd32(msg + 4);
            int px = (int16_t)(pt >> 16), py = (int16_t)(pt & 0xFFFF);
            int w = (int16_t)rd16(o + 4), h = (int16_t)rd16(o + 6);
            if (m == IM_HITFRAME) { uint32_t d = rd32(msg + 8); w = (int16_t)(d >> 16); h = (int16_t)(d & 0xFFFF); }
            return px >= 0 && py >= 0 && px < w && py < h;
        }
        case IM_ERASE: case IM_ERASEFRAME: {
            int x, y, w, h;
            img_origin(o, msg, &x, &y, &w, &h);
            gfx_rp_fill(rd32(msg + 4), x, y, x + w - 1, y + h - 1, 0, JAM2);
            return 0;
        }
        case IM_DRAWFRAME: {                               /* plain images ignore the frame */
            uint32_t w[5] = { IM_DRAW, rd32(msg + 4), rd32(msg + 8), rd32(msg + 12), rd32(msg + 16) };
            return bo_do_n(o, 5, w);
        }
        case IM_DRAW: return 0;
        case IM_FRAMEBOX: return 0;
        default: return bo_super(cl, o, msg);
        }

    case BC_FRAMEI:
        switch (m) {
        case OM_NEW: {
            uint32_t ob = bo_super(cl, o, msg);
            if (!ob) return 0;
            wr16(ob + FR_TYPE, 1);
            for (uint32_t p = rd32(msg + 4), t; (t = next_tag(&p));) {
                if (rd32(t) == IA_Recessed) wr8(ob + FR_RECESSED, rd32(t + 4) != 0);
                if (rd32(t) == IA_EdgesOnly) wr8(ob + FR_EDGES, rd32(t + 4) != 0);
                if (rd32(t) == IA_FrameType) wr16(ob + FR_TYPE, rd32(t + 4));
            }
            return ob;
        }
        case OM_SET: case OM_UPDATE:
            for (uint32_t p = rd32(msg + 4), t; (t = next_tag(&p));) {
                if (rd32(t) == IA_Recessed) wr8(o + FR_RECESSED, rd32(t + 4) != 0);
                if (rd32(t) == IA_EdgesOnly) wr8(o + FR_EDGES, rd32(t + 4) != 0);
                if (rd32(t) == IA_FrameType) wr16(o + FR_TYPE, rd32(t + 4));
            }
            return bo_super(cl, o, msg);
        case IM_DRAW: case IM_DRAWFRAME: {
            int x, y, w, h;
            img_origin(o, msg, &x, &y, &w, &h);
            draw_frame_box(rd32(msg + 4), x, y, w, h, rd16(o + FR_TYPE), rd8(o + FR_RECESSED), rd8(o + FR_EDGES),
                           (int)rd32(msg + 12), rd32(msg + 16));
            return 0;
        }
        case IM_FRAMEBOX: {                                /* contents box -> frame box */
            uint32_t cb = rd32(msg + 4), fb = rd32(msg + 8);
            int bw = rd16(o + FR_TYPE) == 2 || rd16(o + FR_TYPE) == 3 ? 4 : 2, bh = rd16(o + FR_TYPE) == 3 ? 3 : 2;
            wr16(fb, (uint32_t)((int16_t)rd16(cb) - bw));
            wr16(fb + 2, (uint32_t)((int16_t)rd16(cb + 2) - bh));
            wr16(fb + 4, (uint32_t)((int16_t)rd16(cb + 4) + 2 * bw));
            wr16(fb + 6, (uint32_t)((int16_t)rd16(cb + 6) + 2 * bh));
            return 1;
        }
        default: return bo_super(cl, o, msg);
        }

    case BC_SYSI:
        switch (m) {
        case OM_NEW: {
            uint32_t ob = bo_super(cl, o, msg);
            if (!ob) return 0;
            int which = 14;
            uint32_t dri = 0;
            for (uint32_t p = rd32(msg + 4), t; (t = next_tag(&p));) {
                if (rd32(t) == SYSIA_Which) which = (int)rd32(t + 4);
                if (rd32(t) == SYSIA_DrawInfo) dri = rd32(t + 4);
            }
            static const int sw[18] = { 23, 23, 18, 20, 0, 0, 0, 0, 0, 0, 16, 18, 16, 18, 26, 17, 15, 23 };
            static const int sh[18] = { 11, 11, 10, 11, 0, 0, 0, 0, 0, 0, 11, 11, 11, 11, 11, 9, 8, 8 };
            wr16(ob + SY_WHICH, (uint32_t)which);
            wr32(ob + SY_DRI, dri);
            if (which >= 0 && which < 18) {
                if (!rd16(ob + 4)) wr16(ob + 4, (uint32_t)sw[which]);
                if (!rd16(ob + 6)) wr16(ob + 6, (uint32_t)sh[which]);
            }
            return ob;
        }
        case IM_DRAW: case IM_DRAWFRAME: {
            int x, y, w, h;
            img_origin(o, msg, &x, &y, &w, &h);
            draw_sysimage(rd32(msg + 4), rd16(o + SY_WHICH), x, y, w, h, (int)rd32(msg + 12), rd32(msg + 16) ? rd32(msg + 16) : rd32(o + SY_DRI));
            return 0;
        }
        default: return bo_super(cl, o, msg);
        }

    case BC_FILLRECT:
        switch (m) {
        case OM_NEW: case OM_SET: case OM_UPDATE: {
            uint32_t ob = bo_super(cl, o, msg);
            if (!ob) return 0;
            uint32_t self = m == OM_NEW ? ob : o;
            if (m == OM_NEW) wr8(self + FI_MODE, JAM2);
            for (uint32_t p = rd32(msg + 4), t; (t = next_tag(&p));) {
                if (rd32(t) == IA_APattern) wr32(self + FI_PAT, rd32(t + 4));
                if (rd32(t) == IA_APatSize) wr8(self + FI_PATSZ, rd32(t + 4));
                if (rd32(t) == IA_Mode) wr8(self + FI_MODE, rd32(t + 4));
            }
            return ob;
        }
        case IM_DRAW: case IM_DRAWFRAME: {
            int x, y, w, h;
            img_origin(o, msg, &x, &y, &w, &h);
            if (rd32(o + FI_PAT))
                gfx_rp_fill_pat(rd32(msg + 4), x, y, x + w - 1, y + h - 1, rd8(o + 14), rd8(o + 15), rd8(o + FI_MODE),
                                rd32(o + FI_PAT), (int8_t)rd8(o + FI_PATSZ));
            else
                gfx_rp_fill(rd32(msg + 4), x, y, x + w - 1, y + h - 1, rd8(o + 14), rd8(o + FI_MODE));
            return 0;
        }
        default: return bo_super(cl, o, msg);
        }

    case BC_ITEXTI:
        if (m == IM_DRAW || m == IM_DRAWFRAME) {
            int x, y, w, h;
            img_origin(o, msg, &x, &y, &w, &h);
            if (rd32(o + 10)) print_itext(rd32(msg + 4), rd32(o + 10), x, y);
            return 0;
        }
        return bo_super(cl, o, msg);

    case BC_GADGET:
        switch (m) {
        case OM_NEW: {
            uint32_t ob = bo_super(cl, o, msg);
            if (!ob) return 0;
            wr16(ob + G_TYPE, 5);                          /* GTYP_CUSTOMGADGET */
            wr32(ob + 30, OCLASS(ob));                     /* MutualExclude: the dispatcher hook */
            wr16(ob + G_FLAGS, GFLG_EXTENDED | 3);
            gadget_set(ob, rd32(msg + 4), 1);
            return ob;
        }
        case OM_SET: case OM_UPDATE: {
            uint32_t r = gadget_set(o, rd32(msg + 4), 0);
            return r | bo_super(cl, o, msg);
        }
        case OM_GET: return gadget_get(o, msg) ? 1 : bo_super(cl, o, msg);
        case OM_NOTIFY: return ic_forward(o, GAD_TARGET, GAD_MAP, GAD_LOOP, msg);
        case GM_HITTEST: return GMR_GADGETHIT;
        case GM_RENDER: return 0;
        case GM_GOACTIVE: case GM_HANDLEINPUT: return GMR_NOREUSE;
        case GM_GOINACTIVE: return 0;
        default: return bo_super(cl, o, msg);
        }

    case BC_BUTTONG: case BC_FRBUTTON:
        switch (m) {
        case OM_NEW: {
            uint32_t ob = bo_super(cl, o, msg);
            if (!ob) return 0;
            wr16(ob + G_ACTIVATION, rd16(ob + G_ACTIVATION));
            if (id == BC_FRBUTTON) {                       /* size from the frame around the label */
                uint32_t img = rd32(ob + G_RENDER);
                if (img && (int16_t)rd16(img + 8) == -1 && !rd16(ob + G_WIDTH)) {
                    wr16(ob + G_WIDTH, rd16(img + 4));
                    wr16(ob + G_HEIGHT, rd16(img + 6));
                }
            }
            return ob;
        }
        case GM_RENDER: button_render(id == BC_FRBUTTON, o, rd32(msg + 4), rd32(msg + 8)); return 0;
        case GM_GOACTIVE: {
            int toggle = (rd16(o + G_ACTIVATION) & 0x100) != 0;
            wr32(o + GAD_STATE, (rd16(o + G_FLAGS) & 0x80) != 0);
            if (toggle && (rd16(o + G_FLAGS) & 0x80)) wr16(o + G_FLAGS, rd16(o + G_FLAGS) & ~0x80u);
            else wr16(o + G_FLAGS, rd16(o + G_FLAGS) | 0x80);
            uint32_t gi = rd32(msg + 4);
            iwin_t *iw = gi ? find_win(rd32(gi + 4)) : NULL;
            if (iw) render_gadget(iw, o);
            uint32_t pairs[2] = { GA_ID, rd16(o + G_GADGETID) };
            bo_notify(o, gi, OPUF_INTERIM, pairs, 1);
            return GMR_MEACTIVE;
        }
        case GM_HANDLEINPUT: {
            uint32_t gi = rd32(msg + 4), ie = rd32(msg + 8), mouse = rd32(msg + 16);
            iwin_t *iw = gi ? find_win(rd32(gi + 4)) : NULL;
            int mx = (int16_t)(mouse >> 16), my = (int16_t)(mouse & 0xFFFF), x, y, w, h;
            if (!iw) return GMR_NOREUSE;
            gad_box(iw, o, &x, &y, &w, &h);
            int inside = mx >= 0 && my >= 0 && mx < w && my < h;
            uint32_t code = rd16(ie + 6);
            int toggle = (rd16(o + G_ACTIVATION) & 0x100) != 0, was = rd32(o + GAD_STATE) != 0;
            if (rd8(ie + 4) == 2 && code == 0xE8) {        /* IECLASS_RAWMOUSE, SELECTUP */
                int on = toggle ? (inside ? !was : was) : 0;
                wr16(o + G_FLAGS, on ? rd16(o + G_FLAGS) | 0x80 : rd16(o + G_FLAGS) & ~0x80u);
                render_gadget(iw, o);
                if (inside) {
                    uint32_t pairs[4] = { GA_ID, rd16(o + G_GADGETID), GA_Selected, (uint32_t)on };
                    bo_notify(o, gi, 0, pairs, toggle ? 2 : 1);
                    wr32(rd32(msg + 12), toggle ? (uint32_t)on : rd16(o + G_GADGETID));
                    return GMR_NOREUSE | GMR_VERIFY;
                }
                return GMR_NOREUSE;
            }
            if (rd8(ie + 4) == 2 && code == 0xE9) return GMR_NOREUSE;   /* menu button: abort */
            int sel = (rd16(o + G_FLAGS) & 0x80) != 0, want = toggle ? (inside ? !was : was) : inside;
            if (want != sel) {
                wr16(o + G_FLAGS, want ? rd16(o + G_FLAGS) | 0x80 : rd16(o + G_FLAGS) & ~0x80u);
                render_gadget(iw, o);
            }
            return GMR_MEACTIVE;
        }
        case GM_GOINACTIVE: return 0;
        default: return bo_super(cl, o, msg);
        }

    case BC_PROPG:
        switch (m) {
        case OM_NEW: {
            uint32_t ob = bo_super(cl, o, msg);
            if (!ob) return 0;
            uint32_t pi = ob + PR_INFO;
            wr16(pi, AUTOKNOB | FREEVERT | 0x10);          /* PROPNEWLOOK */
            wr32(ob + G_SPECIAL, pi);
            wr32(ob + PR_TOTAL, 1); wr32(ob + PR_VISIBLE, 1);
            for (uint32_t p = rd32(msg + 4), t; (t = next_tag(&p));) {
                uint32_t v = rd32(t + 4);
                switch (rd32(t)) {
                case PGA_Freedom: wr16(pi, (rd16(pi) & ~6u) | (v & 6)); break;
                case PGA_Borderless: wr16(pi, v ? rd16(pi) | PROPBORDERLESS : rd16(pi) & ~(uint32_t)PROPBORDERLESS); break;
                case PGA_Total: wr32(ob + PR_TOTAL, v); break;
                case PGA_Visible: wr32(ob + PR_VISIBLE, v); break;
                case PGA_Top: wr32(ob + PR_TOP, v); break;
                }
            }
            prop_from_top(ob);
            for (uint32_t p = rd32(msg + 4), t; (t = next_tag(&p));) {   /* explicit pots win */
                uint32_t v = rd32(t + 4);
                switch (rd32(t)) {
                case PGA_HorizPot: wr16(pi + 2, v); break;
                case PGA_HorizBody: wr16(pi + 6, v); break;
                case PGA_VertPot: wr16(pi + 4, v); break;
                case PGA_VertBody: wr16(pi + 8, v); break;
                }
            }
            return ob;
        }
        case OM_SET: case OM_UPDATE: {
            uint32_t r = bo_super(cl, o, msg), any = 0, old = rd32(o + PR_TOP);
            for (uint32_t p = rd32(msg + 4), t; (t = next_tag(&p));) {
                uint32_t v = rd32(t + 4);
                switch (rd32(t)) {
                case PGA_Total: wr32(o + PR_TOTAL, v); any = 1; break;
                case PGA_Visible: wr32(o + PR_VISIBLE, v); any = 1; break;
                case PGA_Top: wr32(o + PR_TOP, v); any = 1; break;
                }
            }
            if (any) {
                prop_from_top(o);
                r = 1;
                uint32_t gi = rd32(msg + 8);
                if (gi) {
                    iwin_t *iw = find_win(rd32(gi + 4));
                    if (iw) render_gadget(iw, o);
                }
                if (m == OM_UPDATE || old != rd32(o + PR_TOP)) {
                    uint32_t pairs[4] = { PGA_Top, rd32(o + PR_TOP), GA_ID, rd16(o + G_GADGETID) };
                    bo_notify(o, gi, m == OM_UPDATE ? rd32(msg + 12) : 0, pairs, 2);
                }
            }
            return r;
        }
        case OM_GET: {
            uint32_t idt = rd32(msg + 4), st = rd32(msg + 8);
            if (idt == PGA_Top || idt == PGA_Total || idt == PGA_Visible) {
                if (st) wr32(st, rd32(o + (idt == PGA_Top ? PR_TOP : idt == PGA_Total ? PR_TOTAL : PR_VISIBLE)));
                return 1;
            }
            return bo_super(cl, o, msg);
        }
        case GM_RENDER: {
            uint32_t gi = rd32(msg + 4);
            iwin_t *iw = gi ? find_win(rd32(gi + 4)) : win_with_gadget(o);
            if (!iw) return 0;
            int x, y, w, h;
            gad_box(iw, o, &x, &y, &w, &h);
            prop_render(iw, rd32(msg + 8), o, x, y, w, h);
            return 0;
        }
        case GM_GOACTIVE: case GM_HANDLEINPUT: {
            uint32_t gi = rd32(msg + 4), ie = rd32(msg + 8);
            iwin_t *iw = gi ? find_win(rd32(gi + 4)) : NULL;
            if (!iw) return GMR_NOREUSE;
            uint32_t mouse = m == GM_GOACTIVE ? 0 : rd32(msg + 16);
            int x, y, w, h;
            gad_box(iw, o, &x, &y, &w, &h);
            int mx, my;
            if (m == GM_GOACTIVE) { mx = (int16_t)rd16(iw->win + W_MOUSEX); my = (int16_t)rd16(iw->win + W_MOUSEY); }
            else { mx = x + (int16_t)(mouse >> 16); my = y + (int16_t)(mouse & 0xFFFF); }
            int what = m == GM_GOACTIVE ? 0 : (ie && rd8(ie + 4) == 2 && rd16(ie + 6) == 0xE8) ? 2 : 1;
            int changed = prop_track(iw, o, mx, my, what, &iw->pgrab, &iw->pdrag);
            int final = what == 2 || (what == 0 && !iw->pdrag);
            if (changed || final) {
                prop_to_top(o);
                render_gadget(iw, o);
                uint32_t pairs[4] = { PGA_Top, rd32(o + PR_TOP), GA_ID, rd16(o + G_GADGETID) };
                bo_notify(o, gi, final ? 0 : OPUF_INTERIM, pairs, 2);
            }
            if (final) {
                prop_from_top(o);                              /* snap the knob to the value */
                render_gadget(iw, o);
                if (m == GM_HANDLEINPUT) wr32(rd32(msg + 12), rd32(o + PR_TOP));
                return GMR_NOREUSE | GMR_VERIFY;
            }
            return GMR_MEACTIVE;
        }
        case GM_GOINACTIVE: return 0;
        default: return bo_super(cl, o, msg);
        }

    case BC_STRG:
        switch (m) {
        case OM_NEW: {
            uint32_t ob = bo_super(cl, o, msg);
            if (!ob) return 0;
            uint32_t si = ob + ST_INFO;
            wr32(ob + G_SPECIAL, si);
            int maxc = 128;
            uint32_t buf = 0, undo = 0, text = 0, lng = 0;
            int has_long = 0;
            for (uint32_t p = rd32(msg + 4), t; (t = next_tag(&p));) {
                uint32_t v = rd32(t + 4);
                switch (rd32(t)) {
                case STRINGA_MaxChars: maxc = (int)v; break;
                case STRINGA_Buffer: buf = v; break;
                case STRINGA_UndoBuffer: undo = v; break;
                case STRINGA_TextVal: text = v; break;
                case STRINGA_LongVal: lng = v; has_long = 1; break;
                }
            }
            if (maxc < 2) maxc = 2;
            if (!buf) { buf = mem_alloc((uint32_t)maxc + 2, MEMF_PUBLIC | MEMF_CLEAR); wr32(ob + ST_OWNBUF, buf); }
            if (!undo) { undo = mem_alloc((uint32_t)maxc + 2, MEMF_PUBLIC | MEMF_CLEAR); wr32(ob + ST_OWNUNDO, undo); }
            wr32(ob + ST_BUFSZ, (uint32_t)maxc + 2);
            wr32(si, buf); wr32(si + 4, undo); wr16(si + 10, (uint32_t)maxc);
            uint32_t sx = ob + ST_EXT;                     /* StringInfo->Extension */
            wr32(si + 24, sx);
            wr32(sx, gfx_default_font());                  /* sx_Font */
            wr8(sx + 4, 1); wr8(sx + 5, 0);                /* sx_Pens */
            wr8(sx + 6, 1); wr8(sx + 7, 0);                /* sx_ActivePens */
            if (has_long) {
                char n[16];
                snprintf(n, sizeof n, "%d", (int32_t)lng);
                guest_strncpy(buf, n, (uint32_t)maxc);
                wr32(si + 28, lng);
                wr16(ob + G_ACTIVATION, rd16(ob + G_ACTIVATION) | GACT_LONGINT);
            } else if (text) {
                char *s = host_str(text);
                guest_strncpy(buf, s, (uint32_t)maxc);
                free(s);
            }
            return ob;
        }
        case OM_DISPOSE:
            if (rd32(o + ST_OWNBUF)) mem_free(rd32(o + ST_OWNBUF), rd32(o + ST_BUFSZ));
            if (rd32(o + ST_OWNUNDO)) mem_free(rd32(o + ST_OWNUNDO), rd32(o + ST_BUFSZ));
            return bo_super(cl, o, msg);
        case OM_SET: case OM_UPDATE: {
            uint32_t r = bo_super(cl, o, msg), si = o + ST_INFO;
            int maxc = (int16_t)rd16(si + 10);
            for (uint32_t p = rd32(msg + 4), t; (t = next_tag(&p));) {
                uint32_t v = rd32(t + 4);
                if (rd32(t) == STRINGA_TextVal) { char *s = v ? host_str(v) : strdup(""); guest_strncpy(rd32(si), s, (uint32_t)maxc); free(s); wr16(si + 8, 0); r = 1; }
                if (rd32(t) == STRINGA_LongVal) { char n[16]; snprintf(n, sizeof n, "%d", (int32_t)v); guest_strncpy(rd32(si), n, (uint32_t)maxc); wr32(si + 28, v); wr16(si + 8, 0); r = 1; }
            }
            uint32_t gi = rd32(msg + 8);
            if (r && gi && find_win(rd32(gi + 4))) render_gadget(find_win(rd32(gi + 4)), o);
            return r;
        }
        case OM_GET: {
            uint32_t idt = rd32(msg + 4), st = rd32(msg + 8), si = o + ST_INFO;
            if (idt == STRINGA_TextVal) { if (st) wr32(st, rd32(si)); return 1; }
            if (idt == STRINGA_LongVal) { if (st) wr32(st, rd32(si + 28)); return 1; }
            if (idt == STRINGA_BufferPos) { if (st) wr32(st, rd16(si + 8)); return 1; }
            return bo_super(cl, o, msg);
        }
        case GM_RENDER: {
            uint32_t gi = rd32(msg + 4);
            iwin_t *iw = gi ? find_win(rd32(gi + 4)) : win_with_gadget(o);
            if (!iw) return 0;
            int x, y, w, h;
            gad_box(iw, o, &x, &y, &w, &h);
            uint32_t rp = rd32(msg + 8);
            gfx_rp_fill(rp, x, y, x + w - 1, y + h - 1, pen(iw->scr, P_BACKGROUND), JAM2);
            if (rd32(o + G_RENDER)) {
                if (rd16(o + G_FLAGS) & 0x4) draw_image_state(rp, rd32(o + G_RENDER), x, y, IDS_NORMAL, iw->scr->drawinfo, 0, 0);
                else draw_border(rp, rd32(o + G_RENDER), x, y);
            }
            string_render_text(iw, rp, o, x, y, w, h);
            if (rd16(o + G_FLAGS) & 0x100) rp_ghost(rp, x, y, w, h, pen(iw->scr, P_BLOCK));
            return 0;
        }
        case GM_GOACTIVE: {
            uint32_t gi = rd32(msg + 4), si = o + ST_INFO;
            iwin_t *iw = gi ? find_win(rd32(gi + 4)) : NULL;
            if (iw) {
                int x, y, w, h, n = 0;
                gad_box(iw, o, &x, &y, &w, &h);
                while (rd32(si) && rd8(rd32(si) + (uint32_t)n) && n < 4096) n++;
                int pos = (int16_t)rd16(si + 12) + ((int16_t)rd16(iw->win + W_MOUSEX) - x) / 8;
                wr16(si + 8, (uint32_t)(pos < 0 ? 0 : pos < n ? pos : n));
            }
            bo_activate_str = o;
            return GMR_MEACTIVE;
        }
        case GM_HANDLEINPUT: return GMR_MEACTIVE;
        default: return bo_super(cl, o, msg);
        }

    case BC_GROUPG: {
        uint32_t gi = (m <= 10) ? rd32(msg + 4) : 0;
        iwin_t *iw = gi ? find_win(rd32(gi + 4)) : win_with_gadget(o);
        switch (m) {
        case OM_NEW: {
            uint32_t ob = bo_super(cl, o, msg);
            if (ob) list_init(ob + GR_LIST);
            return ob;
        }
        case OM_ADDMEMBER: {                         /* member coordinates are relative to the group */
            uint32_t mem = rd32(msg + 4);
            if (!mem) return 0;
            wr16(mem + G_LEFT, rd16(mem + G_LEFT) + rd16(o + G_LEFT));
            wr16(mem + G_TOP, rd16(mem + G_TOP) + rd16(o + G_TOP));
            uint32_t w[2] = { OM_ADDTAIL, o + GR_LIST };
            bo_do_n(mem, 2, w);
            group_bounds(o);
            return 0;
        }
        case OM_REMMEMBER: { uint32_t w[1] = { OM_REMOVE }; bo_do_n(rd32(msg + 4), 1, w); return 0; }
        case OM_SET: case OM_UPDATE: {               /* moving the group moves its members */
            int ox = (int16_t)rd16(o + G_LEFT), oy = (int16_t)rd16(o + G_TOP);
            uint32_t r = bo_super(cl, o, msg);
            int dx = (int16_t)rd16(o + G_LEFT) - ox, dy = (int16_t)rd16(o + G_TOP) - oy;
            if (dx || dy)
                for (uint32_t n = rd32(o + GR_LIST); n && rd32(n); n = rd32(n)) {
                    wr16(n + 12 + G_LEFT, rd16(n + 12 + G_LEFT) + (uint32_t)dx);
                    wr16(n + 12 + G_TOP, rd16(n + 12 + G_TOP) + (uint32_t)dy);
                }
            return r;
        }
        case OM_DISPOSE:
            for (uint32_t n = rd32(o + GR_LIST); n && rd32(n);) {
                uint32_t next = rd32(n), w[1] = { OM_DISPOSE };
                list_remove(n);
                bo_do_n(n + 12, 1, w);
                n = next;
            }
            return bo_super(cl, o, msg);
        case GM_RENDER:
            for (uint32_t n = rd32(o + GR_LIST); n && rd32(n); n = rd32(n)) {
                uint32_t w[4] = { GM_RENDER, rd32(msg + 4), rd32(msg + 8), rd32(msg + 12) };
                bo_do_n(n + 12, 4, w);
            }
            return 0;
        case GM_HITTEST: {
            if (!iw) return 0;
            int gx, gy, gw, gh;
            gad_box(iw, o, &gx, &gy, &gw, &gh);
            uint32_t ms = rd32(msg + 8);
            uint32_t mem = group_member_at(iw, o, gx + (int16_t)(ms >> 16), gy + (int16_t)(ms & 0xFFFF));
            if (!mem) return 0;
            uint32_t r = group_forward(iw, o, mem, msg, 8);
            if (r & GMR_GADGETHIT) wr32(o + GR_ACTIVE, mem);
            return r & GMR_GADGETHIT;
        }
        case GM_GOACTIVE: {
            uint32_t mem = rd32(o + GR_ACTIVE);
            if (!mem || !iw) return GMR_NOREUSE;
            uint32_t r = group_forward(iw, o, mem, msg, 16);
            if (r != GMR_MEACTIVE) {
                uint32_t gin[3] = { GM_GOINACTIVE, rd32(msg + 4), 0 };
                bo_do_n(mem, 3, gin);
                wr32(o + GR_ACTIVE, 0);
            }
            return r;
        }
        case GM_HANDLEINPUT: {
            uint32_t mem = rd32(o + GR_ACTIVE);
            if (!mem || !iw) return GMR_NOREUSE;
            uint32_t r = group_forward(iw, o, mem, msg, 16);
            return r;
        }
        case GM_GOINACTIVE: {
            uint32_t mem = rd32(o + GR_ACTIVE);
            if (mem) { bo_do_n(mem, 3, (uint32_t[3]){ GM_GOINACTIVE, rd32(msg + 4), rd32(msg + 8) }); wr32(o + GR_ACTIVE, 0); }
            return 0;
        }
        default: return bo_super(cl, o, msg);
        }
    }

    case BC_IC:
        switch (m) {
        case OM_NEW: {
            uint32_t ob = bo_super(cl, o, msg);
            if (!ob) return 0;
            for (uint32_t p = rd32(msg + 4), t; (t = next_tag(&p));) {
                if (rd32(t) == ICA_TARGET) wr32(ob + rd16(cl + CL_INSTOFF) + IC_TARGET, rd32(t + 4));
                if (rd32(t) == ICA_MAP) wr32(ob + rd16(cl + CL_INSTOFF) + IC_MAP, rd32(t + 4));
            }
            return ob;
        }
        case OM_SET: case OM_UPDATE: case OM_NOTIFY: {
            uint32_t base = o + rd16(cl + CL_INSTOFF);
            if (m == OM_SET)
                for (uint32_t p = rd32(msg + 4), t; (t = next_tag(&p));) {
                    if (rd32(t) == ICA_TARGET) wr32(base + IC_TARGET, rd32(t + 4));
                    if (rd32(t) == ICA_MAP) wr32(base + IC_MAP, rd32(t + 4));
                }
            if (m == OM_SET) return 0;
            uint32_t mm = msg;
            if (m == OM_UPDATE) {                          /* pass the update on */
                uint32_t w[4] = { OM_NOTIFY, rd32(msg + 4), rd32(msg + 8), rd32(msg + 12) };
                mm = bo_msg(4, w);
            }
            uint32_t r = ic_forward(base, IC_TARGET, IC_MAP, IC_LOOP, mm);
            if (mm != msg) bo_msg_free(mm);
            return r;
        }
        case OM_GET: {
            uint32_t base = o + rd16(cl + CL_INSTOFF), idt = rd32(msg + 4), st = rd32(msg + 8);
            if (idt == ICA_TARGET) { if (st) wr32(st, rd32(base + IC_TARGET)); return 1; }
            if (idt == ICA_MAP) { if (st) wr32(st, rd32(base + IC_MAP)); return 1; }
            return bo_super(cl, o, msg);
        }
        default: return bo_super(cl, o, msg);
        }

    case BC_MODEL: {
        uint32_t base = o + rd16(cl + CL_INSTOFF);
        switch (m) {
        case OM_NEW: {
            uint32_t ob = bo_super(cl, o, msg);
            if (ob) list_init(ob + rd16(cl + CL_INSTOFF));
            return ob;
        }
        case OM_ADDMEMBER: {
            uint32_t mem = rd32(msg + 4), w[2] = { OM_ADDTAIL, base };
            bo_do_n(mem, 2, w);
            return 0;
        }
        case OM_REMMEMBER: { uint32_t w[1] = { OM_REMOVE }; bo_do_n(rd32(msg + 4), 1, w); return 0; }
        case OM_DISPOSE:
            for (uint32_t n = rd32(base); n && rd32(n);) {
                uint32_t next = rd32(n), w[1] = { OM_DISPOSE };
                list_remove(n);
                bo_do_n(n + 12, 1, w);
                n = next;
            }
            return bo_super(cl, o, msg);
        case OM_UPDATE: case OM_NOTIFY: {
            uint32_t r = bo_super(cl, o, msg);             /* icclass: our own target */
            uint32_t ic = o + rd16(bo_class[BC_IC] + CL_INSTOFF);
            if (rd32(ic + IC_LOOP)) return r;
            wr32(ic + IC_LOOP, 1);
            for (uint32_t n = rd32(base); n && rd32(n); n = rd32(n)) {
                uint32_t w[4] = { OM_UPDATE, rd32(msg + 4), rd32(msg + 8), rd32(msg + 12) };
                bo_do_n(n + 12, 4, w);
            }
            wr32(ic + IC_LOOP, 0);
            return r;
        }
        default: return bo_super(cl, o, msg);
        }
    }
    case BC_DT: case BC_PICDT: case BC_SNDDT: case BC_ILBMDT: case BC_PNGDT: case BC_GIFDT: case BC_BMPDT:
    case BC_8SVXDT: case BC_WAVEDT: case BC_TEXTDT: case BC_ASCIIDT:
        return dt_dispatch(id, cl, o, msg);
    case BC_CWHEEL: case BC_GRADS:
        return cw_dispatch(id, cl, o, msg);
    case BC_POINTER:                                       /* the host draws its own pointer */
        return bo_super(cl, o, msg);
    default:
        return 0;
    }
}

NATIVE(i_BoopsiDispatch) { D(0) = bo_dispatch(A(0), A(2), A(1)); return 0; }

static void bo_init(void)
{
    if (bo_class[BC_ROOT]) return;
    bo_stub = hle_stub_for("intuition.library", "__boopsi_dispatch");
    static const struct { int id, super; const char *name; int isize; } defs[] = {
        { BC_ROOT, 0, "rootclass", 0 }, { BC_IMAGE, BC_ROOT, "imageclass", IMG_PRIV },
        { BC_FRAMEI, BC_IMAGE, "frameiclass", 4 }, { BC_SYSI, BC_IMAGE, "sysiclass", 8 },
        { BC_FILLRECT, BC_IMAGE, "fillrectclass", 8 }, { BC_ITEXTI, BC_IMAGE, "itexticlass", 0 },
        { BC_GADGET, BC_ROOT, "gadgetclass", GAD_SIZE }, { BC_BUTTONG, BC_GADGET, "buttongclass", 0 },
        { BC_FRBUTTON, BC_BUTTONG, "frbuttonclass", 0 }, { BC_PROPG, BC_GADGET, "propgclass", PR_SIZE },
        { BC_STRG, BC_GADGET, "strgclass", ST_SIZE }, { BC_IC, BC_ROOT, "icclass", 12 },
        { BC_MODEL, BC_IC, "modelclass", 12 },
        { BC_GROUPG, BC_GADGET, "groupgclass", GR_SIZE },
        { BC_DT, BC_GADGET, "datatypesclass", 0 }, { BC_PICDT, BC_DT, "picture.datatype", 0 },
        { BC_SNDDT, BC_DT, "sound.datatype", 0 }, { BC_ILBMDT, BC_PICDT, "ilbm.datatype", 0 },
        { BC_PNGDT, BC_PICDT, "png.datatype", 0 }, { BC_GIFDT, BC_PICDT, "gif.datatype", 0 },
        { BC_BMPDT, BC_PICDT, "bmp.datatype", 0 }, { BC_8SVXDT, BC_SNDDT, "8svx.datatype", 0 },
        { BC_WAVEDT, BC_SNDDT, "wave.datatype", 0 }, { BC_TEXTDT, BC_DT, "text.datatype", 0 },
        { BC_ASCIIDT, BC_TEXTDT, "ascii.datatype", 0 },
        { BC_CWHEEL, BC_GADGET, "colorwheel.gadget", 24 }, { BC_GRADS, BC_GADGET, "gradientslider.gadget", 24 },
        { BC_POINTER, BC_ROOT, "pointerclass", 0 },
    };
    for (unsigned i = 0; i < sizeof defs / sizeof *defs; i++) {
        uint32_t cl = make_class(guest_strdup(defs[i].name), 0, defs[i].super ? bo_class[defs[i].super] : 0, (uint32_t)defs[i].isize);
        wr32(cl + CL_ENTRY, bo_stub);
        bo_class[defs[i].id] = cl;
        add_class(cl);
    }
}

/* ------------------------------------------------------------------ */
/* intuition.library entry points                                      */

NATIVE(i_MakeClass) { bo_init(); D(0) = make_class(A(0), A(1), A(2), D(0) & 0xFFFF); return 0; }
NATIVE(i_AddClass) { add_class(A(0)); return 0; }
NATIVE(i_RemoveClass) { remove_class(A(0)); return 0; }

NATIVE(i_FreeClass)
{
    uint32_t cl = A(0);
    D(0) = 0;
    if (!cl || rd32(cl + CL_OBJCOUNT) || rd32(cl + CL_SUBCOUNT)) return 0;
    remove_class(cl);
    uint32_t super = rd32(cl + CL_SUPER);
    if (super) wr32(super + CL_SUBCOUNT, rd32(super + CL_SUBCOUNT) - 1);
    mem_free(cl, CL_SIZE);
    D(0) = DOSTRUE;
    return 0;
}

NATIVE(i_NewObjectA)
{
    bo_init();
    uint32_t cl = A(0) ? A(0) : bo_find_public(A(1));
    D(0) = 0;
    if (!cl) {
        if (g_verbose && A(1)) { char *n = host_str(A(1)); warn("NewObject: no class \"%s\"", n); free(n); }
        return 0;
    }
    uint32_t w[3] = { OM_NEW, A(2), 0 }, m = bo_msg(3, w);
    D(0) = bo_call(cl, cl, m);
    bo_msg_free(m);
    return 0;
}

NATIVE(i_DisposeObject) { if (A(0)) { uint32_t w[1] = { OM_DISPOSE }; bo_do_n(A(0), 1, w); } return 0; }

NATIVE(i_SetAttrsA)
{
    uint32_t w[3] = { OM_SET, A(1), 0 };
    D(0) = A(0) ? bo_do_n(A(0), 3, w) : 0;
    return 0;
}

NATIVE(i_GetAttr)
{
    uint32_t w[3] = { OM_GET, D(0), A(1) };
    D(0) = A(0) ? bo_do_n(A(0), 3, w) : 0;
    return 0;
}

NATIVE(i_SetGadgetAttrsA)
{
    uint32_t g = A(0);
    iwin_t *iw = A(1) ? find_win(A(1)) : NULL;
    uint32_t w[3] = { OM_SET, A(3), iw ? gad_info(iw) : 0 };
    D(0) = g ? bo_do_n(g, 3, w) : 0;
    if (D(0) && iw && win_with_gadget(g) == iw) { render_gadget(iw, g); gfx_after_draw(); }
    return 0;
}

NATIVE(i_NextObject)
{
    uint32_t pp = A(0), node = rd32(pp);
    D(0) = 0;
    if (!node || !rd32(node)) return 0;
    wr32(pp, rd32(node));
    D(0) = node + 12;
    return 0;
}

NATIVE(i_DoGadgetMethodA)
{
    iwin_t *iw = A(1) ? find_win(A(1)) : NULL;
    uint32_t msg = A(3), m = rd32(msg), gi = iw ? gad_info(iw) : 0;
    if (m <= 10) wr32(msg + 4, gi);                        /* GM_xxx */
    else if (m == OM_SET || m == OM_UPDATE || m == OM_NOTIFY) wr32(msg + 8, gi);
    D(0) = bo_do(A(0), msg);
    if (iw) gfx_after_draw();
    return 0;
}

/* a gadget draws in a copy of the window's RastPort, as on the Amiga: what it
 * changes there (pens, an area pattern for ghosting) stays out of the window's */
#define GIR_MAX 16
static uint32_t gir_rp[GIR_MAX];
static int gir_used[GIR_MAX];
static uint32_t gir_obtain(uint32_t rp)
{
    if (!rp) return 0;
    for (int i = 0; i < GIR_MAX; i++) {
        if (gir_used[i]) continue;
        if (!gir_rp[i]) gir_rp[i] = mem_alloc(100, MEMF_PUBLIC | MEMF_CLEAR);
        for (uint32_t k = 0; k < 100; k += 4) wr32(gir_rp[i] + k, rd32(rp + k));
        gir_used[i] = 1;
        return gir_rp[i];
    }
    return rp;                                             /* too deep: the window's own */
}
static void gir_release(uint32_t rp)
{
    for (int i = 0; i < GIR_MAX; i++) if (gir_used[i] && gir_rp[i] == rp) gir_used[i] = 0;
}

NATIVE(i_ObtainGIRPort) { D(0) = A(0) ? gir_obtain(rd32(A(0) + 12)) : 0; return 0; }
NATIVE(i_ReleaseGIRPort) { gir_release(A(0)); gfx_after_draw(); return 0; }

NATIVE(i_PointInImage)
{
    uint32_t img = A(0), pt = D(0);
    if (!img) { D(0) = 0; return 0; }
    if ((int16_t)rd16(img + 8) == -1) { uint32_t w[2] = { IM_HITTEST, pt }; D(0) = bo_do_n(img, 2, w); return 0; }
    int px = (int16_t)(pt >> 16) - (int16_t)rd16(img), py = (int16_t)(pt & 0xFFFF) - (int16_t)rd16(img + 2);
    D(0) = px >= 0 && py >= 0 && px < (int16_t)rd16(img + 4) && py < (int16_t)rd16(img + 6) ? DOSTRUE : 0;
    return 0;
}

static const native_def_t boopsi_natives[] = {
    { "__boopsi_dispatch", i_BoopsiDispatch },
    { "MakeClass", i_MakeClass }, { "AddClass", i_AddClass }, { "RemoveClass", i_RemoveClass }, { "FreeClass", i_FreeClass },
    { "NewObjectA", i_NewObjectA }, { "DisposeObject", i_DisposeObject }, { "SetAttrsA", i_SetAttrsA },
    { "GetAttr", i_GetAttr }, { "SetGadgetAttrsA", i_SetGadgetAttrsA }, { "NextObject", i_NextObject },
    { "DoGadgetMethodA", i_DoGadgetMethodA }, { "ObtainGIRPort", i_ObtainGIRPort }, { "ReleaseGIRPort", i_ReleaseGIRPort },
    { "PointInImage", i_PointInImage },
    { 0, 0 }
};

/* ------------------------------------------------------------------ */
/* Intuition side: custom gadgets in windows                          */

/* GM_RENDER for a custom gadget */
static void bo_render(iwin_t *iw, uint32_t g, int how)
{
    uint32_t rp = gir_obtain(gad_rp(iw));
    uint32_t w[4] = { GM_RENDER, gad_info(iw), rp, (uint32_t)how };
    bo_do_n(g, 4, w);
    gir_release(rp);
}

/* an InputEvent for GM_GOACTIVE / GM_HANDLEINPUT */
static uint32_t bo_ievent(int cls, int code, uint32_t qual, int x, int y)
{
    static uint32_t ie;
    if (!ie) ie = mem_alloc(24, MEMF_PUBLIC | MEMF_CLEAR);
    wr32(ie, 0);
    wr8(ie + 4, (uint32_t)cls);
    wr8(ie + 5, 0);
    wr16(ie + 6, (uint32_t)code);
    wr16(ie + 8, qual);
    wr16(ie + 10, (uint32_t)x);
    wr16(ie + 12, (uint32_t)y);
    return ie;
}

/* Input for a custom gadget.  what: 0 button down (hit test, GM_GOACTIVE),
 * 1 mouse move, 2 button up, 3 button down while it is active, 4 a key
 * (raw code in 'code', bit 7 = released), 5 a timer tick.
 * Returns 1 if it stays active, 0 if not, 2 if not and the event must be
 * used again (GMR_REUSE), -1 if a button down missed it. */
static int bo_input(iwin_t *iw, uint32_t g, int wx, int wy, int what, uint32_t qual, int code)
{
    int x, y, w, h;
    gad_box(iw, g, &x, &y, &w, &h);
    uint32_t gi = gad_info(iw), mouse = ((uint32_t)(uint16_t)(wx - x) << 16) | (uint16_t)(wy - y);
    uint32_t act = rd16(g + G_ACTIVATION);
    static uint32_t term;
    if (!term) term = mem_alloc(4, MEMF_PUBLIC | MEMF_CLEAR);
    wr32(term, 0);
    uint32_t r;
    if (what == 0) {
        uint32_t ht[3] = { GM_HITTEST, gi, mouse };
        if (!(bo_do_n(g, 3, ht) & GMR_GADGETHIT)) return -1;
        bo_activate_str = 0;
        uint32_t ga[5] = { GM_GOACTIVE, gi, bo_ievent(2, 0x68, qual, wx - x, wy - y), term, mouse };
        r = bo_do_n(g, 5, ga);
        if (act & 2) post(iw, IDCMP_GADGETDOWN, 0, qual, g);
        if (bo_activate_str) {                             /* strgclass (perhaps in a group): Intuition edits it */
            iw->strgad = bo_activate_str;
            bo_activate_str = 0;
            render_gadget(iw, iw->strgad);
            gfx_after_draw();
            return 0;
        }
    } else {
        int cls = what == 4 ? 1 : what == 5 ? 6 : 2;       /* IECLASS_RAWKEY, IECLASS_TIMER, IECLASS_RAWMOUSE */
        int ecode = what == 4 ? code : what == 2 ? 0xE8 : what == 3 ? 0x68 : what == 5 ? 0 : 0xFF;
        uint32_t hi[6] = { GM_HANDLEINPUT, gi, bo_ievent(cls, ecode, qual, wx - x, wy - y), term, mouse, 0 };
        r = bo_do_n(g, 6, hi);
        if ((act & 8) && what == 1) post(iw, IDCMP_MOUSEMOVE, 0, qual, g);
    }
    if (r == GMR_MEACTIVE) { gfx_after_draw(); return 1; }
    uint32_t gin[3] = { GM_GOINACTIVE, gi, 0 };
    bo_do_n(g, 3, gin);
    if ((r & GMR_VERIFY) && (act & 1)) post(iw, IDCMP_GADGETUP, rd32(term) & 0xFFFF, qual, g);
    gfx_after_draw();
    return (r & GMR_REUSE) ? 2 : 0;
}

/* a string gadget (STRGADGET or strgclass) finished editing */
static void bo_string_done(iwin_t *iw, uint32_t g)
{
    if (!bo_isa(g, BC_STRG)) return;
    uint32_t si = rd32(g + G_SPECIAL);
    uint32_t pairs[4] = { (rd16(g + G_ACTIVATION) & GACT_LONGINT) ? STRINGA_LongVal : STRINGA_TextVal,
                          (rd16(g + G_ACTIVATION) & GACT_LONGINT) ? rd32(si + 28) : rd32(si), GA_ID, rd16(g + G_GADGETID) };
    bo_notify(g, gad_info(iw), 0, pairs, 2);
}

/* DrawImage / DrawImageState / EraseImage on BOOPSI images */
static void bo_draw_image(uint32_t rp, uint32_t img, int x, int y, int state, uint32_t dri)
{
    for (int guard = 0; img && guard < 64; guard++) {
        uint32_t next = rd32(img + 16);                   /* the NextImage chain, BOOPSI images included */
        if ((int16_t)rd16(img + 8) == -1) {
            draw_image_state(rp, img, x, y, state, dri, 0, 0);
            img = next;
            continue;
        }
        wr32(img + 16, 0);
        gfx_rp_image(rp, img, x, y);
        wr32(img + 16, next);
        img = next;
    }
}
