/* WHDLoad mode: the game's state saved to a file and loaded back (the
 * toolbar's "Save state" and "Load state").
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

static void state_path(char *out, size_t n)
{
    const char *e = getenv("AMI68X_WHDSTATEFILE");
    if (e && *e) { snprintf(out, n, "%s", e); return; }
    /* next to the Slave, its name without .slave: OscarAGA.Slave -> OscarAGA.state
       (a game copied from a disk image: back onto the image at the end) */
    const char *slave = g_whd.slavedir;
    char base[256];
    snprintf(base, sizeof base, "%s", g_whd.slavefile);
    char *dot = strrchr(base, '.');
    if (dot && dot != base) *dot = 0;
    snprintf(out, n, "%.3800s/%.200s.state", slave, base);
}

static int save(cpu_t *c, char *err, size_t errn)
{
    whd_t *w = &g_whd;
    if (whd_prot_active()) {
        snprintf(err, errn, "%s", w->it ? "il gioco usa resload_Protect: niente stato" : "the game uses resload_Protect: no state");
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
    if (s.bad) { free(s.buf); snprintf(err, errn, "%s", w->it ? "memoria esaurita" : "out of memory"); return 0; }
    char path[4096], tmp[4200];
    state_path(path, sizeof path);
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

static int load(cpu_t *c, char *err, size_t errn)
{
    whd_t *w = &g_whd;
    char path[4096];
    state_path(path, sizeof path);
    FILE *f = fopen(path, "rb");
    if (!f) { snprintf(err, errn, "%s", w->it ? "nessuno stato salvato" : "no state saved"); return 0; }
    whd_sio_t s = { .mode = 1 };
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    s.buf = sz > 0 ? malloc((size_t)sz) : NULL;
    s.len = s.buf && fread(s.buf, 1, (size_t)sz, f) == (size_t)sz ? (size_t)sz : 0;
    fclose(f);
    char magic[8] = { 0 };
    whd_sio(&s, magic, 8);
    whd_sio_t cnt = { .mode = 2 };
    parts(&cnt, c);
    const char *bad = NULL;
    if (s.bad || memcmp(magic, MAGIC, 8) || get32(&s) != VERSION || get32(&s) != cnt.len)
        bad = w->it ? "stato di un'altra versione di ami68x" : "the state is from another version of ami68x";
    else if (get32(&s) != slave_hash() || get32(&s) != w->basemem || get32(&s) != w->expsize || get32(&s) != machine_flags())
        bad = w->it ? "stato di un altro gioco" : "the state is of another game";
    size_t at = s.pos;
    uint32_t st[4], len[4], fst[4] = { 0 }, flen[4] = { 0 };
    int na = areas(st, len), fna = 0;
    if (!bad) {                                        /* all of it there, and the same areas, before anything changes */
        s.pos += cnt.len;
        fna = (int)get32(&s);
        if (fna != na) bad = "";
        for (int i = 0; !bad && i < na; i++) {
            fst[i] = get32(&s); flen[i] = get32(&s);
            if (flen[i] != len[i] || (i < 3 && fst[i] != st[i]) ||
                (i == 3 && fst[i] != st[i] && fst[i] != KICK_EXP && fst[i] != whd_kick_base(0x80000) && fst[i] != whd_kick_base(0x40000)
                        && fst[i] != w->slave + ((w->slave_end - w->slave + PAGE - 1) & ~(PAGE - 1)) + 0x10000))
                bad = "";
            else if (!mem_in(&s, fst[i], flen[i], 0)) bad = "";
        }
        if (bad || s.bad || s.pos != s.len) bad = w->it ? "file dello stato rovinato" : "the state file is damaged";
    }
    if (bad) { free(s.buf); snprintf(err, errn, "%s", bad); return 0; }
    if (na == 4 && fst[3] != w->exp) whd_move_expmem(fst[3]);   /* saved before or after resload_LoadKick */
    s.pos = at;
    parts(&s, c);
    get32(&s);
    for (int i = 0; i < na; i++) { get32(&s); get32(&s); mem_in(&s, fst[i], flen[i], 1); }
    free(s.buf);
    c->cur = NULL;
    c->last_slot = NULL;
    c->exit_req = 0;
    blocks_flush_range(0, 0xFFFFFFFFu);                 /* the code in memory is another */
    whd_kick_remirror();                                /* kickemu: the image at the ROM's address as in ExpMem */
    blocks_flush_dead();
    if (w->trace) fprintf(stderr, "[whd] state loaded: %s\n", path);
    return 1;
}

static volatile int req;

void whd_state_request(int op) { req = op; }

/* before a block (whd_cpu.c): a state saved or loaded, if asked */
void whd_state_run(cpu_t *c)
{
    int op = req;
    req = 0;
    if (!op || c->call_depth) { req = op; return; }
    char err[4400];
    whd_t *w = &g_whd;
    if (op == 1) {
        if (save(c, err, sizeof err)) whd_display_msg(w->it ? "Stato salvato" : "State saved");
        else whd_display_msg(err);
    } else {
        if (load(c, err, sizeof err)) whd_display_msg(w->it ? "Stato caricato" : "State loaded");
        else whd_display_msg(err);
    }
}
