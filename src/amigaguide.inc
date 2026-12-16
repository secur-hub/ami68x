/* AmigaGuide documents in datatypes.library (included by datatypes.inc):
 * what amigaguide.datatype shows in MultiView. A document is a set of
 * nodes (@node name "title" ... @endnode); the text of a node may carry
 * attributes (@{b} @{i} @{u} @{fg shine} @{bg fill} @{plain}...) and links
 * drawn as buttons (@{" Label " link node}), which go to another node of
 * the same file or of another one (file/node). Above the text, the row of
 * buttons Contents, Index, Help, Retrace, Browse < and Browse >.
 * @wordwrap and @smartwrap nodes are wrapped to the width of the gadget. */

enum { GD_UL = 1, GD_BOLD = 2, GD_ITAL = 4 };          /* FSF_UNDERLINED, FSF_BOLD, FSF_ITALIC */

typedef struct { uint8_t ch, st, fg, bg; int16_t link; } gcell_t;   /* fg, bg: a P_ pen + 1, 0 the default */
typedef struct { gcell_t *c; int n, cap, wrap; } gline_t;
typedef struct { char *label, *target; int line, kind; } glink_t;   /* kind 1: link, 0: anything else */
typedef struct { char *name, *title, *toc, *prev, *next; size_t beg, end; int wrap; } gnode_t;
typedef struct { char *path, *node; int top; } ghist_t;

#define AG_NBUT 6
#define AG_HIST 64

typedef struct guide {
    char *src;                        /* the document, Latin-1 */
    size_t len;
    char *path;                       /* its Amiga path, for the links to other files */
    gnode_t *nodes;
    int nnodes, gwrap;                /* gwrap: @wordwrap (1) / @smartwrap (2) for every node */
    char *index, *help;
    int cur;                          /* the node shown */
    gline_t *lines;                   /* its text, a logical line each */
    int nl;
    glink_t *links;
    int nlinks;
    struct { int line, start, len; } *vis;   /* the lines as shown: wrapped to viscols */
    int nvis, viscols;
    ghist_t hist[AG_HIST];            /* for Retrace */
    int nhist;
    int bx[AG_NBUT], bw[AG_NBUT];     /* the buttons as last drawn, from the gadget's left */
} guide_t;

static const char *const ag_labels[AG_NBUT] = { "Contents", "Index", "Help", "Retrace", "Browse <", "Browse >" };

static int ag_is_guide(const uint8_t *b, size_t n)
{
    size_t i = 0;
    while (i < n && (b[i] == ' ' || b[i] == '\t' || b[i] == '\n' || b[i] == '\r')) i++;
    return n - i >= 9 && !strncasecmp((const char *)b + i, "@database", 9);
}

/* a word of a command line: "quoted" or up to the next blank; *p moves past it */
static char *ag_word(const char **p)
{
    const char *s = *p;
    while (*s == ' ' || *s == '\t') s++;
    if (!*s || *s == '\n') { *p = s; return NULL; }
    const char *b = s, *e;
    if (*s == '"') {
        b = ++s;
        while (*s && *s != '"' && *s != '\n') s++;
        e = s;
        if (*s == '"') s++;
    } else {
        while (*s && *s != ' ' && *s != '\t' && *s != '\n' && *s != '}') s++;
        e = s;
    }
    *p = s;
    char *w = malloc((size_t)(e - b) + 1);
    memcpy(w, b, (size_t)(e - b));
    w[e - b] = 0;
    return w;
}

static int ag_cmd(const char *line, const char *cmd)
{
    size_t n = strlen(cmd);
    return !strncasecmp(line, cmd, n) && (line[n] == ' ' || line[n] == '\t' || line[n] == '\n' || line[n] == 0 || line[n] == '\r');
}

static void ag_free_doc(guide_t *g)
{
    for (int i = 0; i < g->nnodes; i++) {
        gnode_t *nd = &g->nodes[i];
        free(nd->name); free(nd->title); free(nd->toc); free(nd->prev); free(nd->next);
    }
    free(g->nodes); g->nodes = NULL; g->nnodes = 0;
    free(g->index); free(g->help); g->index = g->help = NULL;
    free(g->src); g->src = NULL;
    free(g->path); g->path = NULL;
}

static void ag_free_text(guide_t *g)
{
    for (int i = 0; i < g->nl; i++) free(g->lines[i].c);
    free(g->lines); g->lines = NULL; g->nl = 0;
    for (int i = 0; i < g->nlinks; i++) { free(g->links[i].label); free(g->links[i].target); }
    free(g->links); g->links = NULL; g->nlinks = 0;
    free(g->vis); g->vis = NULL; g->nvis = 0;
}

static void ag_free(guide_t *g)
{
    if (!g) return;
    ag_free_text(g);
    ag_free_doc(g);
    for (int i = 0; i < g->nhist; i++) { free(g->hist[i].path); free(g->hist[i].node); }
    free(g);
}

/* the nodes of the document in g->src */
static void ag_index(guide_t *g)
{
    const char *s = g->src;
    size_t pos = 0;
    int cap = 0, open = -1;
    while (pos < g->len) {
        const char *l = s + pos;
        const char *nl = memchr(l, '\n', g->len - pos);
        size_t next = nl ? (size_t)(nl - s) + 1 : g->len;
        if (l[0] == '@' && l[1] != '{') {
            const char *a = l + 1;
            if (ag_cmd(a, "node")) {
                if (open >= 0) g->nodes[open].end = pos;
                if (g->nnodes == cap) { cap = cap ? cap * 2 : 32; g->nodes = realloc(g->nodes, sizeof *g->nodes * (size_t)cap); }
                gnode_t *nd = &g->nodes[g->nnodes];
                memset(nd, 0, sizeof *nd);
                const char *p = a + 4;
                nd->name = ag_word(&p);
                if (!nd->name) nd->name = strdup("main");
                nd->title = ag_word(&p);
                nd->beg = next;
                nd->end = g->len;
                nd->wrap = g->gwrap;
                open = g->nnodes++;
            } else if (ag_cmd(a, "endnode")) {
                if (open >= 0) { g->nodes[open].end = pos; open = -1; }
            } else if (open < 0) {                             /* the global commands */
                const char *p = a;
                if (ag_cmd(a, "index")) { p += 5; free(g->index); g->index = ag_word(&p); }
                else if (ag_cmd(a, "help")) { p += 4; free(g->help); g->help = ag_word(&p); }
                else if (ag_cmd(a, "wordwrap")) g->gwrap = 1;
                else if (ag_cmd(a, "smartwrap")) g->gwrap = 2;
            } else {                                           /* the node's own */
                gnode_t *nd = &g->nodes[open];
                const char *p = a;
                char **slot = ag_cmd(a, "title") ? &nd->title : ag_cmd(a, "toc") ? &nd->toc :
                              ag_cmd(a, "prev") ? &nd->prev : ag_cmd(a, "next") ? &nd->next : NULL;
                if (slot) { while (*p && *p != ' ' && *p != '\t') p++; free(*slot); *slot = ag_word(&p); }
                else if (ag_cmd(a, "wordwrap")) nd->wrap = 1;
                else if (ag_cmd(a, "smartwrap")) nd->wrap = 2;
            }
        }
        pos = next;
    }
}

static int ag_find(guide_t *g, const char *name)
{
    if (!name) return -1;
    for (int i = 0; i < g->nnodes; i++) if (!strcasecmp(g->nodes[i].name, name)) return i;
    return -1;
}

/* ---- a node's text ---- */

typedef struct { guide_t *g; gline_t *cur; uint8_t st, fg, bg; int16_t link; } agb_t;

static void ag_newline(agb_t *b, int wrap)
{
    guide_t *g = b->g;
    g->lines = realloc(g->lines, sizeof *g->lines * (size_t)(g->nl + 1));
    b->cur = &g->lines[g->nl++];
    memset(b->cur, 0, sizeof *b->cur);
    b->cur->wrap = wrap;
}

static void ag_put(agb_t *b, int ch)
{
    gline_t *l = b->cur;
    if (ch == '\t') { int n = 8 - l->n % 8; while (n--) ag_put(b, ' '); return; }
    if (l->n == l->cap) { l->cap = l->cap ? l->cap * 2 : 64; l->c = realloc(l->c, sizeof *l->c * (size_t)l->cap); }
    l->c[l->n++] = (gcell_t){ (uint8_t)(ch < 32 ? ' ' : ch), b->st, b->fg, b->bg, b->link };
}

static int ag_pen(const char *w)
{
    static const struct { const char *n; int p; } t[] = {
        { "text", P_TEXT }, { "shine", P_SHINE }, { "shadow", P_SHADOW }, { "fill", P_FILL },
        { "filltext", P_FILLTEXT }, { "background", P_BACKGROUND }, { "back", P_BACKGROUND },
        { "highlight", P_HIGHLIGHT }, { "detail", P_DETAIL }, { "block", P_BLOCK } };
    for (unsigned i = 0; w && i < sizeof t / sizeof *t; i++) if (!strcasecmp(w, t[i].n)) return t[i].p + 1;
    return 0;
}

/* @{...}: s just after the brace, returns the position after the closing one */
static const char *ag_inline(agb_t *b, const char *s, const char *end, int wrap)
{
    const char *p = s;
    while (p < end && *p != '}' && *p != '\n') { if (*p == '"') { p++; while (p < end && *p != '"' && *p != '\n') p++; } if (p < end && *p != '}' && *p != '\n') p++; }
    size_t n = (size_t)(p - s);
    char *in = malloc(n + 1);
    memcpy(in, s, n);
    in[n] = 0;
    const char *after = p < end && *p == '}' ? p + 1 : p;
    const char *q = in;
    while (*q == ' ') q++;
    if (*q == '"') {                                   /* a button: "label" command args */
        const char *r = q;
        char *label = ag_word(&r), *cmd = ag_word(&r), *target = ag_word(&r), *line = ag_word(&r);
        guide_t *g = b->g;
        g->links = realloc(g->links, sizeof *g->links * (size_t)(g->nlinks + 1));
        glink_t *lk = &g->links[g->nlinks];
        lk->label = label ? label : strdup("");
        lk->kind = cmd && (!strcasecmp(cmd, "link") || !strcasecmp(cmd, "alink"));
        lk->target = target ? target : strdup("main");
        lk->line = line ? atoi(line) : 0;
        free(cmd); free(line);
        b->link = (int16_t)g->nlinks++;
        for (const char *c = lk->label; *c; c++) ag_put(b, (uint8_t)*c);
        b->link = -1;
    } else {
        const char *r = q;
        char *w = ag_word(&r), *arg = ag_word(&r);
        if (!w) ;
        else if (!strcasecmp(w, "b")) b->st |= GD_BOLD;
        else if (!strcasecmp(w, "ub")) b->st &= (uint8_t)~GD_BOLD;
        else if (!strcasecmp(w, "i")) b->st |= GD_ITAL;
        else if (!strcasecmp(w, "ui")) b->st &= (uint8_t)~GD_ITAL;
        else if (!strcasecmp(w, "u")) b->st |= GD_UL;
        else if (!strcasecmp(w, "uu")) b->st &= (uint8_t)~GD_UL;
        else if (!strcasecmp(w, "fg")) b->fg = (uint8_t)ag_pen(arg);
        else if (!strcasecmp(w, "bg")) b->bg = (uint8_t)ag_pen(arg);
        else if (!strcasecmp(w, "plain")) b->st = 0;
        else if (!strcasecmp(w, "body")) { b->st = 0; b->fg = b->bg = 0; }
        else if (!strcasecmp(w, "line")) ag_newline(b, wrap);
        else if (!strcasecmp(w, "par")) { ag_newline(b, wrap); ag_newline(b, wrap); }
        else if (!strcasecmp(w, "tab")) ag_put(b, '\t');
        else if (!strcasecmp(w, "amigaguide")) {
            uint8_t st = b->st;
            b->st |= GD_BOLD;
            for (const char *c = "Amigaguide\xAE"; *c; c++) ag_put(b, (uint8_t)*c);
            b->st = st;
        }
        free(w); free(arg);
    }
    free(in);
    return after;
}

/* the text of node i, in logical lines */
static void ag_build(guide_t *g, int i)
{
    ag_free_text(g);
    gnode_t *nd = &g->nodes[i];
    agb_t b = { g, NULL, 0, 0, 0, -1 };
    int wrap = nd->wrap;
    ag_newline(&b, wrap != 0);
    const char *s = g->src + nd->beg, *end = g->src + nd->end;
    int para = 0;                                      /* smartwrap: in a paragraph */
    while (s < end) {
        const char *e = memchr(s, '\n', (size_t)(end - s));
        if (!e) e = end;
        const char *le = e;
        if (le > s && le[-1] == '\r') le--;
        if (s[0] == '@' && s + 1 < le && s[1] != '{') { s = e + 1; continue; }   /* a command */
        if (wrap == 2) {                               /* blank lines part paragraphs, the others join */
            if (le == s) {
                if (para) ag_newline(&b, 1);
                ag_newline(&b, 1);
                para = 0;
                s = e + 1;
                continue;
            }
            if (para) ag_put(&b, ' ');
            para = 1;
        }
        for (const char *p = s; p < le;) {
            if (*p == '\\' && p + 1 < le && (p[1] == '@' || p[1] == '\\')) { ag_put(&b, (uint8_t)p[1]); p += 2; continue; }
            if (*p == '@' && p + 1 < le && p[1] == '{') { p = ag_inline(&b, p + 2, le, wrap != 0); continue; }
            ag_put(&b, (uint8_t)*p++);
        }
        if (wrap != 2) ag_newline(&b, wrap != 0);
        s = e + 1;
    }
    while (g->nl > 1 && !g->lines[g->nl - 1].n) { free(g->lines[g->nl - 1].c); g->nl--; }   /* trailing empty lines */
    g->cur = i;
    g->viscols = -1;
}

/* the lines as shown, the wrapped ones broken at a blank before cols */
static void ag_wrap(dto_t *d, int cols)
{
    guide_t *g = d->ag;
    if (cols < 8) cols = 8;
    if (cols == g->viscols && g->vis) return;
    free(g->vis);
    int cap = g->nl + 16;
    g->vis = malloc(sizeof *g->vis * (size_t)cap);
    g->nvis = 0;
    int maxlen = 0;
    for (int i = 0; i < g->nl; i++) {
        gline_t *l = &g->lines[i];
        int st = 0;
        do {
            int n = l->n - st;
            if (l->wrap && n > cols) {
                int k = cols;
                while (k > 0 && l->c[st + k].ch != ' ') k--;
                n = k > 0 ? k : cols;
            }
            if (g->nvis == cap) { cap *= 2; g->vis = realloc(g->vis, sizeof *g->vis * (size_t)cap); }
            g->vis[g->nvis].line = i; g->vis[g->nvis].start = st; g->vis[g->nvis].len = n;
            g->nvis++;
            if (n > maxlen) maxlen = n;
            st += n;
            if (l->wrap) while (st < l->n && l->c[st].ch == ' ') st++;
        } while (st < l->n);
    }
    g->viscols = cols;
    d->nlines = g->nvis;
    d->maxlen = maxlen;
}

/* ---- loading and going places ---- */

static int ag_open_doc(guide_t *g, const char *path, const uint8_t *b, size_t n)
{
    size_t ln;
    char *src = txt_latin1(b, n, &ln);
    ag_free_text(g);
    ag_free_doc(g);
    g->src = src;
    g->len = ln;
    g->path = strdup(path ? path : "");
    ag_index(g);
    if (!g->nnodes) {                                  /* no @node: all of it, as one */
        g->nodes = calloc(1, sizeof *g->nodes);
        g->nodes[0].name = strdup("main");
        g->nodes[0].end = g->len;
        g->nnodes = 1;
    }
    return 1;
}

/* another document, path relative to the drawer of this one */
static int ag_load_file(guide_t *g, const char *file)
{
    char p[1024];
    if (strchr(file, ':') || !g->path[0]) snprintf(p, sizeof p, "%s", file);
    else {
        const char *sl = strrchr(g->path, '/'), *co = strrchr(g->path, ':');
        const char *cut = sl && (!co || sl > co) ? sl + 1 : co ? co + 1 : g->path;
        snprintf(p, sizeof p, "%.*s%s", (int)(cut - g->path), g->path, file);
    }
    size_t n;
    uint32_t err = 0;
    uint8_t *b = read_host_file(p, &n, &err);
    if (!b) return 0;
    ag_open_doc(g, p, b, n);
    free(b);
    return 1;
}

static void ag_push(guide_t *g, int top)
{
    if (g->nhist == AG_HIST) {
        free(g->hist[0].path); free(g->hist[0].node);
        memmove(g->hist, g->hist + 1, sizeof *g->hist * (AG_HIST - 1));
        g->nhist--;
    }
    g->hist[g->nhist].path = strdup(g->path);
    g->hist[g->nhist].node = strdup(g->nodes[g->cur].name);
    g->hist[g->nhist].top = top;
    g->nhist++;
}

static void ag_pop(guide_t *g)
{
    g->nhist--;
    free(g->hist[g->nhist].path);
    free(g->hist[g->nhist].node);
}

/* go to "node", "file/node" or "file": 1 if it is there; remember: what is
 * shown now goes into the history, for Retrace */
static int ag_goto(dto_t *d, const char *target, int line, int remember)
{
    guide_t *g = d->ag;
    if (remember) ag_push(g, d->topv);
    int i = ag_find(g, target);
    if (i < 0) {                                       /* file/node, or a file */
        char *t = strdup(target), *sl = strrchr(t, '/');
        const char *node = "main";
        if (sl && !strchr(sl, ':')) { *sl = 0; node = sl + 1; }
        int ok = ag_load_file(g, t);
        free(t);
        if (!ok) { if (remember) ag_pop(g); return 0; }
        i = ag_find(g, node);
        if (i < 0) i = 0;
    }
    ag_build(g, i);
    d->topv = line > 0 ? line : 0;
    d->toph = 0;
    return 1;
}

/* Retrace: back to the last place in the history */
static int ag_retrace(dto_t *d)
{
    guide_t *g = d->ag;
    if (!g->nhist) return 0;
    ghist_t *h = &g->hist[g->nhist - 1];
    if (strcmp(h->path, g->path)) {
        size_t n;
        uint32_t err = 0;
        uint8_t *b = read_host_file(h->path, &n, &err);
        if (!b) { ag_pop(g); return 0; }
        ag_open_doc(g, h->path, b, n);
        free(b);
    }
    int i = ag_find(g, h->node);
    int top = h->top;
    ag_pop(g);
    ag_build(g, i < 0 ? 0 : i);
    d->topv = top;
    d->toph = 0;
    return 1;
}

/* the node a button of the row goes to, NULL if none (shown ghosted) */
static const char *ag_button_target(guide_t *g, int k, int *step)
{
    gnode_t *nd = &g->nodes[g->cur];
    *step = 0;
    switch (k) {
    case 0: return nd->toc ? nd->toc : ag_find(g, "main") >= 0 && strcasecmp(nd->name, "main") ? "main" : NULL;
    case 1: return g->index && ag_find(g, g->index) >= 0 ? g->index : NULL;
    case 2: return g->help;
    case 4: if (nd->prev) return nd->prev; *step = -1; return g->cur > 0 ? g->nodes[g->cur - 1].name : NULL;
    case 5: if (nd->next) return nd->next; *step = 1; return g->cur + 1 < g->nnodes ? g->nodes[g->cur + 1].name : NULL;
    }
    return NULL;
}

static int ag_button_on(guide_t *g, int k)
{
    int step;
    if (k == 3) return g->nhist > 0;
    return ag_button_target(g, k, &step) != NULL;
}

/* a new guide object for the document b */
static guide_t *ag_new(const char *path, const uint8_t *b, size_t n)
{
    guide_t *g = calloc(1, sizeof *g);
    ag_open_doc(g, path, b, n);
    int m = ag_find(g, "main");
    ag_build(g, m >= 0 ? m : 0);
    return g;
}

/* ---- drawing ---- */

#define AG_BAR(d) ((d)->fh + 6)                        /* the row of buttons */

static void ag_box(uint32_t rp, gscreen_t *s, int x0, int y0, int x1, int y1)
{
    gfx_rp_line(rp, x0, y0, x1, y0, pen(s, P_SHINE), JAM1);
    gfx_rp_line(rp, x0, y0, x0, y1, pen(s, P_SHINE), JAM1);
    gfx_rp_line(rp, x1, y0, x1, y1, pen(s, P_SHADOW), JAM1);
    gfx_rp_line(rp, x0, y1, x1, y1, pen(s, P_SHADOW), JAM1);
}

static void ag_render(dto_t *d, gscreen_t *s, uint32_t rp, int x, int y, int w, int h)
{
    guide_t *g = d->ag;
    uint32_t tf = rd32(rp + RP_FONT);
    int fw = d->fw, fh = d->fh, rowh = fh + 2, bar = AG_BAR(d);
    gfx_rp_fill(rp, x, y, x + w - 1, y + h - 1, pen(s, P_BACKGROUND), JAM2);
    /* the buttons */
    int bx = x + 2;
    for (int k = 0; k < AG_NBUT; k++) {
        int n = (int)strlen(ag_labels[k]), tw = gfx_text_width(tf, (const uint8_t *)ag_labels[k], n), bw = tw + 12;
        if (bx + bw > x + w) { g->bw[k] = 0; continue; }
        g->bx[k] = bx - x; g->bw[k] = bw;
        ag_box(rp, s, bx, y + 1, bx + bw - 1, y + bar - 3);
        int on = ag_button_on(g, k);
        gfx_rp_text_font(rp, tf, bx + 6, y + 3, (const uint8_t *)ag_labels[k], n, pen(s, on ? P_TEXT : P_SHADOW), 0, JAM1, 0);
        bx += bw + 3;
    }
    gfx_rp_line(rp, x, y + bar - 1, x + w - 1, y + bar - 1, pen(s, P_SHADOW), JAM1);
    /* the text */
    if (!g->vis || g->viscols != (w - 4) / fw) ag_wrap(d, (w - 4) / fw);
    int ty = y + bar + 1, rows = (h - bar - 1) / rowh;
    for (int r = 0; r < rows; r++) {
        int vl = d->topv + r;
        if (vl < 0) continue;
        if (vl >= g->nvis) break;
        gline_t *l = &g->lines[g->vis[vl].line];
        int st = g->vis[vl].start + d->toph, en = g->vis[vl].start + g->vis[vl].len;
        int cx = x + 2, cy = ty + r * rowh + 1;
        for (int c = st; c < en;) {
            gcell_t *a = &l->c[c];
            int e = c + 1;
            while (e < en && l->c[e].st == a->st && l->c[e].fg == a->fg && l->c[e].bg == a->bg && l->c[e].link == a->link) e++;
            uint8_t buf[512];
            int n = e - c > 512 ? 512 : e - c;
            for (int k = 0; k < n; k++) buf[k] = l->c[c + k].ch;
            int tw = gfx_text_width(tf, buf, n);
            if (cx >= x + w) break;
            if (a->link >= 0) {
                ag_box(rp, s, cx - 1, cy - 1, cx + tw, cy + fh);
                gfx_rp_text_font(rp, tf, cx, cy, buf, n, pen(s, P_TEXT), 0, JAM1, a->st);
            } else {
                if (a->bg) gfx_rp_fill(rp, cx, cy, cx + tw - 1, cy + fh - 1, pen(s, a->bg - 1), JAM2);
                gfx_rp_text_font(rp, tf, cx, cy, buf, n, pen(s, a->fg ? a->fg - 1 : P_TEXT), 0, JAM1, a->st);
            }
            cx += tw;
            c = e;
        }
    }
}

/* a click at (mx, my) from the gadget's corner: 1 if it went somewhere */
static int ag_click(dto_t *d, uint32_t tf, int mx, int my, int w)
{
    guide_t *g = d->ag;
    int fh = d->fh, rowh = fh + 2, bar = AG_BAR(d);
    if (my < bar) {
        for (int k = 0; k < AG_NBUT; k++) {
            if (!g->bw[k] || mx < g->bx[k] || mx >= g->bx[k] + g->bw[k]) continue;
            if (k == 3) return ag_retrace(d);
            int step;
            const char *t = ag_button_target(g, k, &step);
            if (!t) return 0;
            char *tt = strdup(t);
            int ok = ag_goto(d, tt, 0, 1);
            free(tt);
            return ok;
        }
        return 0;
    }
    int vl = d->topv + (my - bar - 1) / rowh;
    if (vl < 0 || vl >= g->nvis) return 0;
    gline_t *l = &g->lines[g->vis[vl].line];
    int st = g->vis[vl].start + d->toph, en = g->vis[vl].start + g->vis[vl].len, cx = 2;
    for (int c = st; c < en; c++) {
        int cw = gfx_text_width(tf, &l->c[c].ch, 1);
        if (mx >= cx && mx < cx + cw) {
            int lk = l->c[c].link;
            if (lk < 0 || !g->links[lk].kind) return 0;
            char *t = strdup(g->links[lk].target);
            int ok = ag_goto(d, t, g->links[lk].line, 1);
            free(t);
            return ok;
        }
        cx += cw;
    }
    (void)w;
    return 0;
}
