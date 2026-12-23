/* WHDLoad mode: the game's state saved to a file and loaded back (the
 * toolbar's "Save state" and "Load state"), in one of six slots
 * (whd_panel.c shows them); and at the start, on from the last one.
 *
 * The state is taken between two blocks, where the 68k's registers are all
 * in g_cpu and no resload function is half done: the memory the Slave can
 * reach (BaseMem, the tower and WHDLoad's private data, the Slave, ExpMem),
 * the CPU, and the state of each part of the machine (custom chips, CIAs,
 * copper and sprites, Paula, the ports), which each module gives as a list
 * of fields through whd_sio. The file is for this build of ami68x and this
 * Slave: its header says which, and a state of another one is refused
 * before anything changes. Files the game wrote itself (high scores, its
 * own saves) are not part of the state. */
#include "whd.h"
#include "cpu.h"
#include "mem.h"
#include "util.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>

#define MAGIC   "AMI68XS1"
#define VERSION 1u
#define PAGE    4096u

struct whd_sio {
    int mode;                   /* 0 write, 1 read, 2 count */
    uint8_t *buf;
    size_t len, cap, pos;
    int bad;
};

void whd_sio(whd_sio_t *s, void *p, size_t n)
{
    if (s->mode == 2) { s->len += n; return; }
    if (s->mode == 0) {
        if (s->len + n > s->cap) {
            size_t c = s->cap ? s->cap : 1 << 20;
            while (c < s->len + n) c *= 2;
            uint8_t *b = realloc(s->buf, c);
            if (!b) { s->bad = 1; return; }
            s->buf = b; s->cap = c;
        }
        memcpy(s->buf + s->len, p, n);
        s->len += n;
        return;
    }
    if (s->pos + n > s->len) { s->bad = 1; return; }
    memcpy(p, s->buf + s->pos, n);
    s->pos += n;
}

int whd_sio_loading(const whd_sio_t *s) { return s->mode == 1; }

static void put32(whd_sio_t *s, uint32_t v) { whd_sio(s, &v, 4); }
static uint32_t get32(whd_sio_t *s) { uint32_t v = 0; whd_sio(s, &v, 4); return v; }

/* what the game is: its Slave and the machine it asked for */
static uint32_t slave_hash(void)
{
    const whd_slave_t *sl = &g_whd.s;
    uint32_t h = 2166136261u;
    for (uint32_t i = 0; i < sl->code_len; i++) h = (h ^ sl->code[i]) * 16777619u;
    return h;
}

static uint32_t machine_flags(void)
{
    return (g_whd.aga ? 1u : 0) | (g_whd.ntsc ? 2u : 0) | (g_whd.fullchip ? 4u : 0);
}

/* the machine's parts, in a fixed order */
static void parts(whd_sio_t *s, cpu_t *c)
{
    whd_t *w = &g_whd;
    WHD_SIO(s, c->d); WHD_SIO(s, c->a); WHD_SIO(s, c->pc);
    WHD_SIO(s, c->n); WHD_SIO(s, c->z); WHD_SIO(s, c->v); WHD_SIO(s, c->c); WHD_SIO(s, c->x);
    WHD_SIO(s, c->sr_hi); WHD_SIO(s, c->vbr); WHD_SIO(s, c->cacr); WHD_SIO(s, c->other_sp);
    WHD_SIO(s, c->fp); WHD_SIO(s, c->fpcr); WHD_SIO(s, c->fpsr); WHD_SIO(s, c->fpiar);
    WHD_SIO(s, c->stopped); WHD_SIO(s, c->icount); WHD_SIO(s, c->cycles);
    WHD_SIO(s, w->key_pressed); WHD_SIO(s, w->delay_end); WHD_SIO(s, w->ioerr);
    WHD_SIO(s, w->cacr); WHD_SIO(s, w->cpu); WHD_SIO(s, w->cbswitch); WHD_SIO(s, w->cbaf); WHD_SIO(s, w->dbgadr);
    chip_whd_state(s);
    whd_chips_state(s);
    whd_display_state(s);
    whd_paula_state(s);
    whd_input_state(s);
}

/* the memory the Slave can reach: start and length of each area */
static int areas(uint32_t *st, uint32_t *len)
{
    whd_t *w = &g_whd;
    int n = 0;
    st[n] = 0; len[n++] = w->fullchip ? CHIP_SIZE : w->basemem;
    st[n] = FAST_BASE; len[n++] = w->priv + 0x1000 - FAST_BASE;
    st[n] = w->slave; len[n++] = ((w->slave_end + PAGE - 1) & ~(PAGE - 1)) - w->slave;
    if (w->expsize) { st[n] = w->exp; len[n++] = (w->expsize + PAGE - 1) & ~(PAGE - 1); }
    return n;
}

/* each page: 0 and a byte when it is all that byte, else 1 and the page */
static void mem_out(whd_sio_t *s, uint32_t a, uint32_t n)
{
    for (uint32_t o = 0; o < n; o += PAGE) {
        uint32_t k = n - o < PAGE ? n - o : PAGE;
        const uint8_t *p = H(a + o);
        uint32_t i = 1;
        while (i < k && p[i] == p[0]) i++;
        uint8_t tag = i == k ? 0 : 1;
        whd_sio(s, &tag, 1);
        if (tag == 0) whd_sio(s, (void *)p, 1);
        else whd_sio(s, (void *)p, k);
    }
}

/* apply 0: only checks that the pages are all there */
static int mem_in(whd_sio_t *s, uint32_t a, uint32_t n, int apply)
{
    uint8_t page[PAGE];
    for (uint32_t o = 0; o < n; o += PAGE) {
        uint32_t k = n - o < PAGE ? n - o : PAGE;
        uint8_t tag = 2;
        whd_sio(s, &tag, 1);
        if (tag == 0) { whd_sio(s, page, 1); if (apply) memset(H(a + o), page[0], k); }
        else if (tag == 1) { whd_sio(s, page, k); if (apply) memcpy(H(a + o), page, k); }
        else return 0;
        if (s->bad) return 0;
    }
    return 1;
}

/* slot n's file */
static void state_path(int n, char *out, size_t max)
{
    const char *e = getenv("AMI68X_WHDSTATEFILE");
    char base[4096], num[16] = "";
    if (e && *e) snprintf(base, sizeof base, "%s", e);
    /* next to the Slave, its name without .slave: OscarAGA.Slave -> OscarAGA.state,
       the others OscarAGA.2.state to OscarAGA.6.state (a game copied from a disk
       image: back onto the image at the end) */
    else snprintf(base, sizeof base, "%.3800s/%.200s", g_whd.slavedir, g_whd.slavefile);
    char *dot = strrchr(base, '.'), *sl = strrchr(base, '/'), ext[64] = "";
    if (dot && dot > base && dot[-1] != '/' && (!sl || dot > sl) && !strchr(dot, '\\')) {
        if (e && *e) snprintf(ext, sizeof ext, "%.60s", dot);
        *dot = 0;
    }
    if (!e || !*e) snprintf(ext, sizeof ext, ".state");
    if (n > 1) snprintf(num, sizeof num, ".%d", n);
    snprintf(out, max, "%.3900s%s%s", base, num, ext);
}

/* after the state, for the slots' panel (older states do not have
 * it): the picture, 3 bytes a pixel, then this. The panel reads only the
 * first bytes of the file and these */
typedef struct {
    int64_t when;               /* saved then: ms from 1970 */
    uint32_t tw, th;            /* the picture's size, 0: none */
    uint32_t body, sum;         /* the state's bytes, and their sum */
    uint32_t kick;              /* kickemu: the size of the image at the ROM's address */
    uint32_t zero;
    char magic[8];
} tail_t;
#define TMAGIC "AMI68XT1"

static uint32_t sum(const uint8_t *p, size_t n)
{
    uint32_t h = 2166136261u;
    while (n--) h = (h ^ *p++) * 16777619u;
    return h;
}

static uint32_t *shot;                  /* the picture for the next state saved (whd_state_request) */
static int shot_w, shot_h;
static int used;                        /* the last slot saved or loaded in this run */

static int save(cpu_t *c, int slot, char *err, size_t errn)
{
    whd_t *w = &g_whd;
    if (whd_prot_active()) {
        snprintf(err, errn, "%s", whd_state_refused());
        return 0;
    }
    whd_sio_t cnt = { .mode = 2 }, s = { .mode = 0 };
    parts(&cnt, c);
    whd_sio(&s, MAGIC, 8);
    put32(&s, VERSION);
    put32(&s, (uint32_t)cnt.len);
    put32(&s, slave_hash());
    put32(&s, w->basemem);
    put32(&s, w->expsize);
    put32(&s, machine_flags());
    parts(&s, c);
    uint32_t st[4], len[4];
    int na = areas(st, len);
    put32(&s, (uint32_t)na);
    for (int i = 0; i < na; i++) { put32(&s, st[i]); put32(&s, len[i]); mem_out(&s, st[i], len[i]); }
    struct timeval tv;
    gettimeofday(&tv, NULL);
    tail_t t = { .when = (int64_t)tv.tv_sec * 1000 + tv.tv_usec / 1000, .body = (uint32_t)s.len, .kick = whd_kick_mirrored() };
    memcpy(t.magic, TMAGIC, 8);
    if (!s.bad) t.sum = sum(s.buf, s.len);
    if (shot) {
        t.tw = (uint32_t)shot_w; t.th = (uint32_t)shot_h;
        for (int i = 0; i < shot_w * shot_h; i++) {
            uint8_t q[3] = { (uint8_t)(shot[i] >> 16), (uint8_t)(shot[i] >> 8), (uint8_t)shot[i] };
            whd_sio(&s, q, 3);
        }
    }
    WHD_SIO(&s, t);
    if (s.bad) { free(s.buf); snprintf(err, errn, "%s", w->it ? "memoria esaurita" : "out of memory"); return 0; }
    char path[4096], tmp[4200];
    state_path(slot, path, sizeof path);
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "wb");
    int ok = f && fwrite(s.buf, 1, s.len, f) == s.len;
    if (f && fclose(f)) ok = 0;
    free(s.buf);
    if (ok) {
        remove(path);                                  /* Windows' rename does not replace */
        ok = rename(tmp, path) == 0;
    }
    if (!ok) {
        remove(tmp);
        snprintf(err, errn, w->it ? "non riesco a scrivere %s" : "cannot write %s", path);
        return 0;
    }
    if (w->trace) fprintf(stderr, "[whd] state saved: %s, %zu bytes\n", path, s.len);
    return 1;
}

/* a state read from its file, looked at before anything changes */
typedef struct {
    whd_sio_t s;                        /* all the file; s.len the state, without what follows it */
    int tailed;                         /* t is the file's */
    tail_t t;
    size_t at;                          /* where the parts begin */
    int na;                             /* the memory areas as saved */
    uint32_t fst[4], flen[4];
} state_file_t;

/* the file's end: 1 = t is there, and what it says fits a file of size bytes */
static int tail_read(FILE *f, long size, tail_t *t)
{
    if (size < (long)sizeof *t || fseek(f, size - (long)sizeof *t, SEEK_SET) || fread(t, sizeof *t, 1, f) != 1) return 0;
    return !memcmp(t->magic, TMAGIC, 8) && t->tw <= 1024 && t->th <= 1024
        && (uint64_t)t->body + (uint64_t)t->tw * t->th * 3 + sizeof *t == (uint64_t)size;
}

/* the first bytes: WHD_SLOT_OK, _VERSION, _GAME, _BAD; s goes on to the parts */
static int head_check(whd_sio_t *s, uint32_t nparts)
{
    char magic[8] = { 0 };
    whd_sio(s, magic, 8);
    uint32_t v = get32(s), n = get32(s), hash = get32(s), base = get32(s), exp = get32(s), fl = get32(s);
    if (s->bad) return WHD_SLOT_BAD;
    if (memcmp(magic, MAGIC, 8) || v != VERSION || n != nparts) return WHD_SLOT_VERSION;
    if (hash != slave_hash() || base != g_whd.basemem || exp != g_whd.expsize || fl != machine_flags()) return WHD_SLOT_GAME;
    return WHD_SLOT_OK;
}

static uint32_t parts_len(cpu_t *c)
{
    whd_sio_t cnt = { .mode = 2 };
    parts(&cnt, c);
    return (uint32_t)cnt.len;
}

/* slot n's file read and checked, all of it: WHD_SLOT_*; o->s.buf is the caller's to free */
static int state_read(int n, state_file_t *o, cpu_t *c)
{
    whd_t *w = &g_whd;
    char path[4096];
    memset(o, 0, sizeof *o);
    o->s.mode = 1;
    state_path(n, path, sizeof path);
    FILE *f = fopen(path, "rb");
    if (!f) return WHD_SLOT_EMPTY;
    whd_sio_t *s = &o->s;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    o->tailed = tail_read(f, sz, &o->t);
    fseek(f, 0, SEEK_SET);
    s->buf = sz > 0 ? malloc((size_t)sz) : NULL;
    s->len = s->buf && fread(s->buf, 1, (size_t)sz, f) == (size_t)sz ? (size_t)sz : 0;
    fclose(f);
    if (o->tailed && s->len) s->len = o->t.body;
    uint32_t np = parts_len(c);
    int r = head_check(s, np);
    if (r != WHD_SLOT_OK) return r;
    if (o->tailed && (sum(s->buf, s->len) != o->t.sum || o->t.kick > w->expsize || (o->t.kick && !whd_kick_base(o->t.kick)))) return WHD_SLOT_BAD;
    o->at = s->pos;
    uint32_t st[4], len[4], slave_n = (w->slave_end - w->slave + PAGE - 1) & ~(PAGE - 1);
    s->pos += np;                                      /* all of it there, and the same areas */
    o->na = areas(st, len);
    if ((int)get32(s) != o->na) return WHD_SLOT_BAD;
    for (int i = 0; i < o->na; i++) {
        uint32_t a = o->fst[i] = get32(s), l = o->flen[i] = get32(s);
        if (l != len[i] || (i < 3 && a != st[i])) return WHD_SLOT_BAD;
        if (i == 3 && a != st[i] && a != KICK_EXP && a != whd_kick_base(0x80000) && a != whd_kick_base(0x40000)
                   && a != w->slave + slave_n + 0x10000) return WHD_SLOT_BAD;
        if (!mem_in(s, a, l, 0)) return WHD_SLOT_BAD;
    }
    return s->bad || s->pos != s->len ? WHD_SLOT_BAD : WHD_SLOT_OK;
}

static int load(cpu_t *c, int slot, char *err, size_t errn)
{
    whd_t *w = &g_whd;
    state_file_t f;
    int r = state_read(slot, &f, c);
    if (r != WHD_SLOT_OK) {
        free(f.s.buf);
        if (r == WHD_SLOT_EMPTY && slot > 1) snprintf(err, errn, w->it ? "nessuno stato salvato nello slot %d" : "no state saved in slot %d", slot);
        else snprintf(err, errn, "%s", r == WHD_SLOT_EMPTY ? (w->it ? "nessuno stato salvato" : "no state saved")
            : r == WHD_SLOT_VERSION ? (w->it ? "stato di un'altra versione di ami68x" : "the state is from another version of ami68x")
            : r == WHD_SLOT_GAME ? (w->it ? "stato di un altro gioco" : "the state is of another game")
            : (w->it ? "file dello stato rovinato" : "the state file is damaged"));
        return 0;
    }
    if (f.na == 4 && f.fst[3] != w->exp) whd_move_expmem(f.fst[3]);   /* saved before or after resload_LoadKick */
    f.s.pos = f.at;
    parts(&f.s, c);
    get32(&f.s);
    for (int i = 0; i < f.na; i++) { get32(&f.s); get32(&f.s); mem_in(&f.s, f.fst[i], f.flen[i], 1); }
    free(f.s.buf);
    c->cur = NULL;
    c->last_slot = NULL;
    c->exit_req = 0;
    blocks_flush_range(0, 0xFFFFFFFFu);                 /* the code in memory is another */
    whd_kick_state(f.tailed ? f.t.kick : whd_kick_guess());   /* kickemu: the image at the ROM's address as in ExpMem */
    blocks_flush_dead();
    if (w->trace) fprintf(stderr, "[whd] state loaded: slot %d\n", slot);
    return 1;
}

/* what slot n holds. Its first and last bytes only, unless full (or it has
 * no last ones): then all of it is checked. o->thumb is the caller's to free */
void whd_state_slot(int n, whd_slot_t *o, int full)
{
    char path[4096];
    struct stat st;
    memset(o, 0, sizeof *o);
    state_path(n, path, sizeof path);
    FILE *f = fopen(path, "rb");
    if (!f) return;                                    /* WHD_SLOT_EMPTY */
    uint8_t h[32];
    whd_sio_t s = { .mode = 1, .buf = h, .len = fread(h, 1, sizeof h, f) };
    tail_t t;
    fseek(f, 0, SEEK_END);
    int tailed = tail_read(f, ftell(f), &t);
    o->st = head_check(&s, parts_len(&g_cpu));
    if (tailed) o->when = t.when;
    else if (!stat(path, &st)) o->when = (int64_t)st.st_mtime * 1000;
    if (o->st == WHD_SLOT_OK && tailed && t.tw && t.th) {
        size_t np = (size_t)t.tw * t.th;
        uint8_t *q = malloc(np * 3);
        o->thumb = malloc(np * 4);
        if (q && o->thumb && !fseek(f, (long)t.body, SEEK_SET) && fread(q, 3, np, f) == np) {
            for (size_t i = 0; i < np; i++) o->thumb[i] = (uint32_t)q[3 * i] << 16 | (uint32_t)q[3 * i + 1] << 8 | q[3 * i + 2];
            o->tw = (int)t.tw; o->th = (int)t.th;
        } else { free(o->thumb); o->thumb = NULL; }
        free(q);
    }
    fclose(f);
    if (o->st == WHD_SLOT_OK && (full || !tailed)) {
        state_file_t sf;
        o->st = state_read(n, &sf, &g_cpu);
        free(sf.s.buf);
    }
}

/* the last slot used: in this run, or the newest that can be loaded; 0 none */
int whd_state_last(const whd_slot_t s[WHD_SLOTS + 1])
{
    int best = 0;
    if (used && s[used].st != WHD_SLOT_EMPTY) return used;
    for (int n = 1; n <= WHD_SLOTS; n++)
        if (s[n].st == WHD_SLOT_OK && (!best || s[n].when > s[best].when)) best = n;
    return best;
}

/* why the game's state cannot be saved now, NULL: it can */
const char *whd_state_refused(void)
{
    if (!whd_prot_active()) return NULL;
    return g_whd.it ? "il gioco usa resload_Protect: niente stato" : "the game uses resload_Protect: no state";
}

static volatile int req;
static int req_slot = 1;

void whd_state_request(int op, int slot)
{
    if (op == 1) {
        free(shot);                                    /* the picture on the screen now, for the slots' panel */
        shot = whd_display_thumb(256, 192, &shot_w, &shot_h);
    }
    req_slot = slot;
    req = op;
}

/* before the Slave's first instruction: on from the last state saved, with
 * Resume=Yes or if the player says so. The machine is set up and nothing has
 * run, so the state goes in as it would later; what the Slave had done on
 * the host's side (resload_LoadKick) load() does again */
void whd_state_resume(void)
{
    whd_t *w = &g_whd;
    if (w->resume == WHD_RESUME_NO || (w->resume == WHD_RESUME_ASK && !whd_display_asks())) return;
    whd_slot_t s[WHD_SLOTS + 1];
    memset(s, 0, sizeof s);
    for (int n = 1; n <= WHD_SLOTS; n++) whd_state_slot(n, &s[n], 0);
    int best;
    while ((best = whd_state_last(s))) {               /* the newest one that is whole */
        free(s[best].thumb);
        whd_state_slot(best, &s[best], 1);
        if (s[best].st == WHD_SLOT_OK) break;
    }
    for (int n = 1; n <= WHD_SLOTS; n++) if (n != best) free(s[n].thumb);
    if (!best) return;
    if (w->resume == WHD_RESUME_ASK) {
        int always, yes = whd_display_ask(best, &s[best], &always);   /* its picture freed there */
        if (always) whd_resume_pref_write(yes ? WHD_RESUME_YES : WHD_RESUME_NO);
        if (!yes) return;
    } else free(s[best].thumb);
    whd_state_request(2, best);
}

/* before a block (whd_cpu.c): a state saved or loaded, if asked */
void whd_state_run(cpu_t *c)
{
    int op = req, slot = req_slot;
    req = 0;
    if (!op || c->call_depth) { req = op; return; }
    char err[4400];
    whd_t *w = &g_whd;
    int ok = op == 1 ? save(c, slot, err, sizeof err) : load(c, slot, err, sizeof err);
    if (ok) {
        used = slot;
        snprintf(err, sizeof err, op == 1 ? (w->it ? "Stato %d salvato" : "State %d saved") : (w->it ? "Stato %d caricato" : "State %d loaded"), slot);
    }
    if (op == 1) { free(shot); shot = NULL; }
    whd_display_msg(err);
}
