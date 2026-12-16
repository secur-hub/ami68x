/* WHDLoad Slave: reading and checking the file (see whd.h, WHDLOAD.md).
 *
 * Everything here works on the host copy of the file: a Slave that is not
 * valid is refused before any of its code is placed in guest memory.
 * The rules come from WHDLoad's autodoc, "WHDLoad.Slave/--Overview--":
 *  - one hunk only, 100% PC-relative (no relocations), debug and symbol
 *    hunks allowed and ignored;
 *  - the WHDLoadSlave structure at its start, as long as its ws_Version
 *    says (ws_SIZEOF_pre_v4 ... ws_SIZEOF);
 *  - ws_BaseMemSize a multiple of $1000, from $2000 to $200000;
 *  - ws_ExpMem a multiple of $1000, negative if optional;
 *  - ws_ExecInstall 0;
 *  - RPTRs: 16-bit offsets from the start of the structure, 0 if unused;
 *  - ws_CurrentDir relative (no ':');
 *  - ws_config: the syntax given in the autodoc (only warned about: WHDLoad
 *    20.1 ignores a bad one and starts the program anyway). */
#include "whd.h"
#include "util.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HUNK_NAME         0x3E8
#define HUNK_CODE         0x3E9
#define HUNK_DATA         0x3EA
#define HUNK_BSS          0x3EB
#define HUNK_RELOC32      0x3EC
#define HUNK_RELOC16      0x3ED
#define HUNK_RELOC8       0x3EE
#define HUNK_SYMBOL       0x3F0
#define HUNK_DEBUG        0x3F1
#define HUNK_END          0x3F2
#define HUNK_HEADER       0x3F3
#define HUNK_DREL32       0x3F7
#define HUNK_DREL16       0x3F8
#define HUNK_DREL8        0x3F9
#define HUNK_RELOC32SHORT 0x3FC
#define HUNK_RELRELOC32   0x3FD
#define HUNK_ABSRELOC16   0x3FE

#define MAX_SLAVE  0x100000u     /* 1 MB: no real Slave comes near it */
#define MAX_STRING 4096u
#define MAX_EXPMEM 0x10000000u   /* 256 MB */

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }

/* a message in the host's language */
static void say(char *buf, size_t n, const char *it, const char *en, ...)
{
    va_list ap;
    va_start(ap, en);
    vsnprintf(buf, n, host_italian() ? it : en, ap);
    va_end(ap);
}
#define FAIL(...) do { say(err, errlen, __VA_ARGS__); goto bad; } while (0)

static void warnf(whd_slave_t *s, const char *it, const char *en, ...)
{
    if (s->nwarn >= WHD_MAX_WARN) return;
    va_list ap;
    va_start(ap, en);
    vsnprintf(s->warn[s->nwarn++], sizeof s->warn[0], host_italian() ? it : en, ap);
    va_end(ap);
}

/* ---- the hunk file ---- */

typedef struct { const uint8_t *p; size_t n, pos; } rd_t;

static int get32(rd_t *r, uint32_t *v)
{
    if (r->n - r->pos < 4) return 0;
    *v = be32(r->p + r->pos);
    r->pos += 4;
    return 1;
}
static int skip32(rd_t *r, uint32_t count)
{
    if ((r->n - r->pos) / 4 < count) return 0;
    r->pos += (size_t)count * 4;
    return 1;
}

/* a relocation block: 1 if it holds at least one entry, 0 if empty,
 * -1 if the file ends inside it */
static int reloc_block(rd_t *r, uint32_t type)
{
    int any = 0;
    if (type == HUNK_RELOC32SHORT || type == HUNK_RELRELOC32 || type == HUNK_ABSRELOC16) {
        size_t start = r->pos;
        for (;;) {                              /* words: count, hunk, offsets */
            if (r->n - r->pos < 2) return -1;
            uint16_t n = be16(r->p + r->pos);
            r->pos += 2;
            if (!n) break;
            any = 1;
            if ((r->n - r->pos) / 2 < (size_t)n + 1) return -1;
            r->pos += ((size_t)n + 1) * 2;
        }
        if ((r->pos - start) & 2) {             /* padded to a long */
            if (r->n - r->pos < 2) return -1;
            r->pos += 2;
        }
        return any;
    }
    for (;;) {                                  /* longs: count, hunk, offsets */
        uint32_t n;
        if (!get32(r, &n)) return -1;
        if (!n) break;
        any = 1;
        if (n > MAX_SLAVE || !skip32(r, n + 1)) return -1;
    }
    return any;
}

static const char *in_slave(const whd_slave_t *s, uint32_t off, int *bad)
{
    /* a 0-terminated string at an RPTR: NULL if 0, *bad if it does not fit */
    if (!off) return NULL;
    if (off >= s->code_len) { *bad = 1; return NULL; }
    const uint8_t *p = s->code + off;
    size_t room = s->code_len - off, l = 0;
    while (l < room && l < MAX_STRING && p[l]) l++;
    if (l >= room || l >= MAX_STRING) { *bad = 2; return NULL; }
    return (const char *)p;
}

static int memsize_ok(uint32_t v) { return v >= 0x2000 && v <= 0x200000 && !(v & 0xFFF); }
static int expsize_ok(int32_t v)
{
    uint32_t a = v < 0 ? (uint32_t)0 - (uint32_t)v : (uint32_t)v;
    return !(a & 0xFFF) && a <= MAX_EXPMEM;
}

/* ---- ws_config ---- */

static int label_ok(const char *a, const char *b)
{
    if (a >= b) return 0;
    for (; a < b; a++) {
        unsigned char ch = (unsigned char)*a;
        if (ch < 32 || ch == ',' || ch == ':' || ch == ';') return 0;
    }
    return 1;
}
static int number(const char *a, const char *b, int *v)
{
    if (a >= b || b - a > 2) return 0;
    *v = 0;
    for (; a < b; a++) { if (*a < '0' || *a > '9') return 0; *v = *v * 10 + (*a - '0'); }
    return 1;
}
static int count_labels(const char *a, const char *b)
{
    int n = 0;
    for (const char *s = a;; ) {
        const char *e = memchr(s, ',', (size_t)(b - s));
        if (!e) e = b;
        if (!label_ok(s, e)) return -1;
        n++;
        if (e == b) return n;
        s = e + 1;
    }
}

/* 0 = good; else a warning was added */
static int check_config(whd_slave_t *s, const char *cfg)
{
    int seen = 0;
    for (const char *item = cfg; *item; ) {
        const char *end = strchr(item, ';');
        if (!end) end = item + strlen(item);
        const char *f[5];                       /* fields split at ':' */
        int nf = 0;
        f[nf++] = item;
        for (const char *p = item; p < end && nf < 5; p++)
            if (*p == ':') f[nf++] = p + 1;
        /* the field k is [f[k], fend(k)) */
#define FEND(k) ((k) + 1 < nf ? f[(k) + 1] - 1 : end)
        size_t ol = (size_t)(FEND(0) - f[0]);
        int opt, shared = 0;                    /* shared: M and X entries may share a Custom?/N */
        if (ol == 2 && !memcmp(f[0], "BW", 2)) opt = 0;
        else if (ol == 2 && f[0][0] == 'C' && f[0][1] >= '1' && f[0][1] <= '5') opt = f[0][1] - '0';
        else goto bad;
        if (nf >= 2 && FEND(1) - f[1] == 1 && (f[1][0] == 'M' || f[1][0] == 'X')) shared = 1;
        if (!shared && (seen & (1 << opt))) {
            warnf(s, "ws_config: l'opzione %.2s compare più di una volta", "ws_config: option %.2s appears more than once", f[0]);
            return 1;
        }
        if (opt == 0) { if (nf != 1) goto bad; }
        else {
            if (nf < 3 || FEND(1) - f[1] != 1 || !label_ok(f[2], FEND(2))) goto bad;
            char type = f[1][0];
            int lo, hi, n;
            if (type == 'B') { if (nf != 3) goto bad; }
            else if (type == 'X') { if (nf != 4 || !number(f[3], FEND(3), &lo) || lo > 31) goto bad; }
            else if (type == 'L') { if (nf != 4 || count_labels(f[3], FEND(3)) < 1) goto bad; }
            else if (type == 'M') {
                if (nf != 5 || (n = count_labels(f[3], FEND(3))) < 1) goto bad;
                const char *dash = memchr(f[4], '-', (size_t)(end - f[4]));
                if (!dash || !number(f[4], dash, &lo) || !number(dash + 1, end, &hi) || lo > 31 || hi > 31) goto bad;
                int bits = hi - lo + 1;
                if (bits < 2 || bits > 31 || (bits < 31 && n > (1 << bits))) goto bad;
            }
            else goto bad;
        }
#undef FEND
        if (!shared) seen |= 1 << opt;
        item = *end ? end + 1 : end;
        continue;
bad:
        warnf(s, "ws_config non valido vicino a \"%.*s\": WHDLoad ignorerebbe la configurazione",
                 "ws_config is malformed near \"%.*s\": WHDLoad would ignore the configuration", (int)(end - item), item);
        return 1;
    }
    return 0;
}

/* ---- the Slave ---- */

void whd_slave_free(whd_slave_t *s)
{
    free(s->code);
    s->code = NULL;
}

int whd_slave_parse(const uint8_t *file, size_t len, whd_slave_t *s, char *err, size_t errlen)
{
    memset(s, 0, sizeof *s);
    if (errlen) err[0] = 0;
    rd_t r = { file, len, 0 };
    uint32_t v, nhunks, first, last, size;

    /* hunk header: no resident libraries, one hunk */
    if (!get32(&r, &v) || v != HUNK_HEADER)
        FAIL("non è un eseguibile AmigaDOS (manca HUNK_HEADER)", "not an AmigaDOS executable (no HUNK_HEADER)");
    if (!get32(&r, &v)) goto trunc;
    if (v) FAIL("nomi di librerie residenti nell'header: uno Slave non ne ha", "resident library names in the header: a Slave has none");
    if (!get32(&r, &nhunks) || !get32(&r, &first) || !get32(&r, &last)) goto trunc;
    if (nhunks != 1 || first != 0 || last != 0)
        FAIL("lo Slave deve avere un solo hunk, questo ne ha %u", "a Slave must have one hunk only, this one has %u", nhunks);
    if (!get32(&r, &size)) goto trunc;
    if ((size >> 30) == 3 && !get32(&r, &v)) goto trunc;      /* memory attributes in an extra long */
    size &= 0x3FFFFFFF;
    if ((uint64_t)size * 4 > MAX_SLAVE)
        FAIL("hunk troppo grande (%llu byte)", "hunk too large (%llu bytes)", (unsigned long long)size * 4);
    s->alloc_len = size * 4;

    int have_code = 0, ended = 0;
    while (r.pos < r.n) {
        if (!get32(&r, &v)) goto trunc;
        uint32_t type = v & 0x1FFFFFFF;
        if (ended) {
            if (!v) continue;                   /* padding */
            FAIL("dati dopo HUNK_END: lo Slave deve avere un solo hunk", "data after HUNK_END: a Slave must have one hunk only");
        }
        if ((v & 0x20000000) && type != HUNK_CODE && type != HUNK_END) {    /* HUNKF_ADVISORY: a block to skip */
            if (!get32(&r, &v) || !skip32(&r, v)) goto trunc;
            continue;
        }
        switch (type) {
        case HUNK_NAME:
            if (!get32(&r, &v) || !skip32(&r, v)) goto trunc;
            break;
        case HUNK_CODE:
            if (have_code) FAIL("due hunk di codice", "two code hunks");
            if (!get32(&r, &v)) goto trunc;
            v &= 0x3FFFFFFF;
            if (v > size) FAIL("l'hunk di codice (%u byte) è più grande della dimensione dichiarata (%u)",
                               "the code hunk (%u bytes) is larger than its declared size (%u)", v * 4, size * 4);
            if (!skip32(&r, v)) goto trunc;
            s->code_len = v * 4;
            s->code = calloc(1, s->alloc_len ? s->alloc_len : 4);
            if (!s->code) FAIL("memoria esaurita", "out of memory");
            memcpy(s->code, file + r.pos - s->code_len, s->code_len);
            have_code = 1;
            break;
        case HUNK_DATA: case HUNK_BSS:
            FAIL("lo Slave deve essere un hunk di codice, non di dati", "a Slave must be a code hunk, not a data hunk");
        case HUNK_RELOC32: case HUNK_RELOC16: case HUNK_RELOC8:
        case HUNK_DREL32: case HUNK_DREL16: case HUNK_DREL8:
        case HUNK_RELOC32SHORT: case HUNK_RELRELOC32: case HUNK_ABSRELOC16: {
            int any = reloc_block(&r, type);
            if (any < 0) goto trunc;
            if (any) FAIL("lo Slave ha delle rilocazioni: deve essere tutto PC-relativo",
                          "the Slave has relocations: it must be fully PC-relative");
            break;
        }
        case HUNK_SYMBOL:
            for (;;) {
                if (!get32(&r, &v)) goto trunc;
                if (!v) break;
                if (!skip32(&r, (v & 0xFFFFFF) + 1)) goto trunc;
            }
            break;
        case HUNK_DEBUG:
            if (!get32(&r, &v) || !skip32(&r, v)) goto trunc;
            break;
        case HUNK_END:
            if (!have_code) FAIL("HUNK_END prima del codice", "HUNK_END before any code");
            ended = 1;
            break;
        default:
            FAIL("tipo di hunk sconosciuto $%X all'offset %zu", "unknown hunk type $%X at offset %zu", v, r.pos - 4);
        }
    }
    if (!have_code) FAIL("nessun hunk di codice", "no code hunk");
    if (!ended) warnf(s, "manca HUNK_END alla fine del file", "HUNK_END is missing at the end of the file");

    /* the WHDLoadSlave structure */
    const uint8_t *c = s->code;
    if (s->code_len < 30) FAIL("lo Slave è troppo corto per la struttura WHDLoadSlave", "the Slave is too short for the WHDLoadSlave structure");
    if (memcmp(c + 4, "WHDLOADS", 8)) FAIL("manca l'identificativo \"WHDLOADS\": non è uno Slave di WHDLoad",
                                           "no \"WHDLOADS\" identifier: not a WHDLoad Slave");
    if (be32(c) != 0x70FF4E75)
        warnf(s, "ws_Security non è \"moveq #-1,d0 / rts\"", "ws_Security is not \"moveq #-1,d0 / rts\"");
    s->version = be16(c + 12);
    s->flags = be16(c + 14);
    if (!s->version) FAIL("ws_Version è 0", "ws_Version is 0");
    s->newer = s->version > WHD_MAX_VERSION;
    if (s->newer)
        warnf(s, "lo Slave chiede WHDLoad %u: ami68x conosce la struttura fino alla versione %u, i campi in più non sono letti",
                 "the Slave asks for WHDLoad %u: ami68x knows the structure up to version %u, further fields are not read",
                 s->version, WHD_MAX_VERSION);
    s->hdr_size = s->version < 4 ? 30 : s->version < 8 ? 32 : s->version < 10 ? 36 : s->version < 16 ? 42
                : s->version < 17 ? 50 : s->version < 20 ? 52 : 54;
    if (s->code_len < s->hdr_size)
        FAIL("lo Slave è troppo corto (%u byte) per la struttura della versione %u (%u byte)",
             "the Slave is too short (%u bytes) for the version %u structure (%u bytes)", s->code_len, s->version, s->hdr_size);

    s->basemem = be32(c + 16);
    if (!memsize_ok(s->basemem))
        FAIL("ws_BaseMemSize $%X non valido: deve essere un multiplo di $1000 fra $2000 e $200000",
             "ws_BaseMemSize $%X is not valid: it must be a multiple of $1000 from $2000 to $200000", s->basemem);
    if (be32(c + 20)) FAIL("ws_ExecInstall deve essere 0", "ws_ExecInstall must be 0");
    s->gameloader = be16(c + 24);
    if (!s->gameloader || (s->gameloader & 1) || s->gameloader < s->hdr_size || s->gameloader + 2u > s->code_len)
        FAIL("ws_GameLoader ($%X) non punta al codice dello Slave", "ws_GameLoader ($%X) does not point into the Slave's code", s->gameloader);

    int bad = 0;
#define STR(field, off, label) do { \
        s->field = in_slave(s, be16(c + (off)), &bad); \
        if (bad) FAIL("%s ($%X) non è una stringa terminata da 0 dentro lo Slave", \
                      "%s ($%X) is not a 0-terminated string inside the Slave", label, be16(c + (off))); \
    } while (0)
    STR(currentdir, 26, "ws_CurrentDir");
    STR(dontcache, 28, "ws_DontCache");
    if (s->currentdir) {
        const char *d = s->currentdir;
        if (strchr(d, ':') || d[0] == '/' || strstr(d, "//") || !strcmp(d, "..") || !strncmp(d, "../", 3) || strstr(d, "/../")
            || (strlen(d) >= 3 && !strcmp(d + strlen(d) - 3, "/..")))
            FAIL("ws_CurrentDir \"%s\" deve essere un percorso relativo, dentro la cartella del gioco",
                 "ws_CurrentDir \"%s\" must be a relative path, inside the game's folder", d);
    }
    if (s->version >= 4) {
        s->has_keys = 1;
        s->keydebug = c[30];
        s->keyexit = c[31];
        if (s->keyexit >= 0x80) warnf(s, "ws_keyexit $%02X non è il codice di un tasto premuto", "ws_keyexit $%02X is not the code of a key press", s->keyexit);
    }
    if (s->version >= 8) {
        s->has_expmem = 1;
        s->expmem = (int32_t)be32(c + 32);
        if (!expsize_ok(s->expmem))
            FAIL("ws_ExpMem $%X non valido: deve essere un multiplo di $1000, al massimo 256 MB",
                 "ws_ExpMem $%X is not valid: it must be a multiple of $1000, 256 MB at most", (uint32_t)s->expmem);
    }
    if (s->version >= 10) {
        STR(name, 36, "ws_name");
        STR(copy, 38, "ws_copy");
        STR(info, 40, "ws_info");
    }
    if (s->version >= 16) {
        uint16_t kn = be16(c + 42);
        s->kicksize = be32(c + 44);
        s->kickcrc = be16(c + 48);
        if (kn && s->kickcrc == 0xFFFF) {       /* a table: CRC16, RPTR name ... 0 */
            for (uint32_t t = kn;; t += 4) {
                if ((t & 1) || t + 2 > s->code_len)
                    FAIL("la tabella dei Kickstart ($%X) esce dallo Slave", "the Kickstart table ($%X) runs out of the Slave", kn);
                uint16_t crc = be16(c + t);
                if (!crc) break;
                if (t + 4 > s->code_len)
                    FAIL("la tabella dei Kickstart ($%X) esce dallo Slave", "the Kickstart table ($%X) runs out of the Slave", kn);
                if (s->nkick >= WHD_MAX_KICKS)
                    FAIL("troppi Kickstart nella tabella", "too many Kickstarts in the table");
                const char *nm = in_slave(s, be16(c + t + 2), &bad);
                if (bad || !nm) FAIL("un nome della tabella dei Kickstart non è valido", "a name in the Kickstart table is not valid");
                s->kick[s->nkick].crc = crc;
                s->kick[s->nkick++].name = nm;
            }
            if (!s->nkick) FAIL("la tabella dei Kickstart è vuota", "the Kickstart table is empty");
        } else if (kn) {
            const char *nm = in_slave(s, kn, &bad);
            if (bad) FAIL("ws_kickname ($%X) non è una stringa terminata da 0 dentro lo Slave",
                          "ws_kickname ($%X) is not a 0-terminated string inside the Slave", kn);
            s->kick[0].crc = s->kickcrc;
            s->kick[0].name = nm;
            s->nkick = 1;
        }
        if (s->nkick) {
            for (int k = 0; k < s->nkick; k++)
                if (strchr(s->kick[k].name, ':') || strchr(s->kick[k].name, '/'))
                    FAIL("il nome del Kickstart \"%s\" non deve contenere un percorso",
                         "the Kickstart name \"%s\" must not contain a path", s->kick[k].name);
            if (!s->kicksize || s->kicksize > 0x100000 || (s->kicksize & 0x3FFF))
                FAIL("ws_kicksize $%X non è la dimensione di un Kickstart", "ws_kicksize $%X is not the size of a Kickstart", s->kicksize);
        }
    }
    if (s->version >= 17) {
        STR(config, 50, "ws_config");
        if (s->config) check_config(s, s->config);
    }
    if (s->version >= 20) {
        uint16_t mc = be16(c + 52);
        if (mc) {
            for (uint32_t t = mc;; t += 8) {
                if ((t & 1) || t + 4 > s->code_len)
                    FAIL("ws_MemConfig ($%X) esce dallo Slave", "ws_MemConfig ($%X) runs out of the Slave", mc);
                uint32_t base = be32(c + t);
                if (!base) break;
                if (t + 8 > s->code_len)
                    FAIL("ws_MemConfig ($%X) esce dallo Slave", "ws_MemConfig ($%X) runs out of the Slave", mc);
                if (s->nmemcfg >= WHD_MAX_MEMCFG) FAIL("troppe configurazioni in ws_MemConfig", "too many configurations in ws_MemConfig");
                int32_t exp = (int32_t)be32(c + t + 4);
                if (!memsize_ok(base) || !expsize_ok(exp))
                    FAIL("ws_MemConfig: la configurazione %d ($%X, $%X) non è valida",
                         "ws_MemConfig: configuration %d ($%X, $%X) is not valid", s->nmemcfg + 1, base, (uint32_t)exp);
                s->memcfg[s->nmemcfg].base = base;
                s->memcfg[s->nmemcfg++].exp = exp;
            }
        }
    }
#undef STR
    return 0;

trunc:
    say(err, errlen, "il file finisce a metà (offset %zu di %zu)", "the file ends too early (offset %zu of %zu)", r.pos, r.n);
bad:
    whd_slave_free(s);
    return -1;
}

/* ---- names of the raw key codes, for the exit and debug keys ---- */

const char *whd_rawkey_name(int code, char *buf, size_t n)
{
    static const char *const row1 = "`1234567890-=\\", *row2 = "QWERTYUIOP[]", *row3 = "ASDFGHJKL;'", *row4 = "<ZXCVBNM,./";
    static const struct { int code; const char *name; } named[] = {
        { 0x40, "Space" }, { 0x41, "Backspace" }, { 0x42, "Tab" }, { 0x43, "Enter" }, { 0x44, "Return" },
        { 0x45, "Esc" }, { 0x46, "Del" }, { 0x4A, "Num -" }, { 0x4C, "Up" }, { 0x4D, "Down" }, { 0x4E, "Right" },
        { 0x4F, "Left" }, { 0x5A, "Num (" }, { 0x5B, "Num )" }, { 0x5C, "Num /" }, { 0x5D, "Num *" }, { 0x5E, "Num +" },
        { 0x5F, "Help" }, { 0x60, "Left Shift" }, { 0x61, "Right Shift" }, { 0x62, "Caps Lock" }, { 0x63, "Ctrl" },
        { 0x64, "Left Alt" }, { 0x65, "Right Alt" }, { 0x66, "Left Amiga" }, { 0x67, "Right Amiga" },
        { 0x0F, "Num 0" }, { 0x3C, "Num ." },
    };
    for (size_t i = 0; i < sizeof named / sizeof named[0]; i++)
        if (named[i].code == code) { snprintf(buf, n, "%s", named[i].name); return buf; }
    if (code >= 0x50 && code <= 0x59) snprintf(buf, n, "F%d", code - 0x4F);
    else if (code >= 0x1D && code <= 0x1F) snprintf(buf, n, "Num %d", code - 0x1C);
    else if (code >= 0x2D && code <= 0x2F) snprintf(buf, n, "Num %d", code - 0x29);
    else if (code >= 0x3D && code <= 0x3F) snprintf(buf, n, "Num %d", code - 0x36);
    else if (code >= 0x00 && code <= 0x0D) snprintf(buf, n, "%c", row1[code]);
    else if (code >= 0x10 && code <= 0x1B) snprintf(buf, n, "%c", row2[code - 0x10]);
    else if (code >= 0x20 && code <= 0x2A) snprintf(buf, n, "%c", row3[code - 0x20]);
    else if (code >= 0x30 && code <= 0x3A) snprintf(buf, n, "%c", row4[code - 0x30]);
    else snprintf(buf, n, "?");
    return buf;
}

/* ---- ami68x --whdinfo ---- */

static void print_text(const char *label, const char *t)
{
    printf("%-14s", label);
    if (!t || !*t) { printf("-\n"); return; }
    /* ws_info: $0a is a new line, -1 a new line with a half line of space */
    for (const unsigned char *p = (const unsigned char *)t; *p; p++) {
        if (*p == 10 || *p == 0xFF) { printf("\n%-14s", ""); continue; }
        putchar(*p < 32 ? '?' : *p);
    }
    putchar('\n');
}

static void print_mem(uint32_t v)
{
    if (v >= 0x100000 && !(v & 0xFFFFF)) printf("$%X (%u MB)", v, v >> 20);
    else printf("$%X (%u KB)", v, v >> 10);
}

int whd_info(const char *path)
{
    int it = host_italian();
    FILE *f = fopen(path, "rb");
    if (!f) { fprintf(stderr, it ? "ami68x: non riesco ad aprire %s\n" : "ami68x: cannot open %s\n", path); return 20; }
    uint8_t *buf = malloc(MAX_SLAVE + 64);
    size_t len = buf ? fread(buf, 1, MAX_SLAVE + 64, f) : 0;
    fclose(f);
    if (!buf) { fprintf(stderr, "ami68x: out of memory\n"); return 20; }
    if (len > MAX_SLAVE) { free(buf); fprintf(stderr, it ? "%s: troppo grande per uno Slave\n" : "%s: too large for a Slave\n", path); return 10; }

    whd_slave_t s;
    char err[256];
    int r = whd_slave_parse(buf, len, &s, err, sizeof err);
    free(buf);
    if (r) { fprintf(stderr, it ? "%s: Slave non valido: %s\n" : "%s: not a valid Slave: %s\n", path, err); return 10; }

    static const char *const flagnames[16] = {
        "Disk", "NoError", "EmulTrap", "NoDivZero", "Req68020", "ReqAGA", "NoKbd", "EmulLineA",
        "EmulTrapV", "EmulChk", "EmulPriv", "EmulLineF", "ClearMem", "Examine", "EmulDivZero", "EmulIllegal",
    };
    char kb[24];
    printf("%-14s%s (%u %s, %u %s)\n", "Slave", path, s.code_len, it ? "byte di codice" : "bytes of code",
           s.alloc_len, it ? "allocati" : "allocated");
    printf("%-14s%u\n", "ws_Version", s.version);
    printf("%-14s$%04X", "ws_Flags", s.flags);
    for (int b = 0, first = 1; b < 16; b++)
        if (s.flags & (1u << b)) { printf("%s%s", first ? " (" : " ", flagnames[b]); first = 0; }
    printf("%s\n", s.flags ? ")" : "");
    printf("%-14s", "BaseMem"); print_mem(s.basemem); printf("\n");
    printf("%-14s+$%X\n", "GameLoader", s.gameloader);
    print_text("CurrentDir", s.currentdir);
    print_text("DontCache", s.dontcache);
    if (s.has_keys) {
        printf("%-14s$%02X (%s)\n", "keyexit", s.keyexit, whd_rawkey_name(s.keyexit, kb, sizeof kb));
        if (s.keydebug) printf("%-14s$%02X (%s)\n", "keydebug", s.keydebug, whd_rawkey_name(s.keydebug, kb, sizeof kb));
        else printf("%-14s-\n", "keydebug");
    }
    if (s.has_expmem) {
        printf("%-14s", "ExpMem");
        if (!s.expmem) printf("-\n");
        else {
            print_mem(s.expmem < 0 ? (uint32_t)0 - (uint32_t)s.expmem : (uint32_t)s.expmem);
            printf(", %s\n", s.expmem < 0 ? (it ? "facoltativa" : "optional") : (it ? "obbligatoria" : "required"));
        }
    }
    if (s.version >= 10) {
        print_text("name", s.name);
        print_text("copy", s.copy);
        print_text("info", s.info);
    }
    if (s.version >= 16) {
        if (!s.nkick) printf("%-14s-\n", "Kickstart");
        for (int k = 0; k < s.nkick; k++)
            printf("%-14s%s (CRC16 $%04X, $%X %s)\n", k ? "" : "Kickstart", s.kick[k].name, s.kick[k].crc, s.kicksize, "byte");
    }
    if (s.version >= 17) print_text("config", s.config);
    if (s.version >= 20)
        for (int k = 0; k < s.nmemcfg; k++) {
            printf("%-14s", k ? "" : "MemConfig");
            printf("BaseMem "); print_mem(s.memcfg[k].base);
            printf(", ExpMem ");
            if (s.memcfg[k].exp) print_mem(s.memcfg[k].exp < 0 ? (uint32_t)0 - (uint32_t)s.memcfg[k].exp : (uint32_t)s.memcfg[k].exp);
            else printf("-");
            printf("\n");
        }
    for (int k = 0; k < s.nwarn; k++) printf("%s %s\n", it ? "attenzione:" : "warning:", s.warn[k]);
    if (s.flags & WHDLF_ReqAGA)
        printf("%s\n", it ? "nota: lo Slave chiede il chipset AGA" : "note: the Slave asks for the AGA chipset");
    int newer = s.newer;
    whd_slave_free(&s);
    return newer ? 5 : 0;
}
