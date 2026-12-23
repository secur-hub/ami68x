/* WHDLoad mode: kickemu, the Kickstart image a Slave asks for (WHDLOAD.md §20).
 *
 * A Slave built on kick13.s, kick31.s... names an image (ws_kickname, or a
 * table of CRC16 and names when ws_kickcrc is -1) that WHDLoad loads from
 * DEVS:Kickstarts at the start of ExpMem, relocated there with the .RTB
 * file; the Slave patches it and jumps to its entry.  ami68x has no .RTB:
 * the image runs where the ROM is on the Amiga ($FC0000 for 256 KB, $F80000
 * for 512 KB), as it is.  ExpMem is at $200000 (fast memory of a Zorro II
 * board), below 16 MB like WHDLoad's: the fast memory kick13.s makes of the
 * rest of ExpMem has addresses whose high byte is 0, which some Slaves
 * check (Monkey Island 1, by JOTD, reads a strip of the room only from
 * addresses whose high byte is 0 or ExpMem's).  So the image is in two
 * places, ExpMem (where the Slave patches it and jumps to its entry) and
 * the ROM's address (where its absolute jumps go), kept the same: a store
 * into either, or memory written by resload, goes to the other too.
 *
 * The images are the user's (Amiga Forever, or read from an Amiga):
 * ami68x does not provide any.  They are looked for in the directories of
 * AMI68X_KICKSTARTS (separated by ';'; the Workbench's launcher gives its
 * DEVS:Kickstarts), then in ~/.ami68x/Kickstarts: first by name (case
 * ignored), then any file of the right size whose CRC16 matches, so that
 * an "amiga-os-130.rom" serves for "kick34005.A500".  Cloanto's encrypted
 * images ("AMIROMTYPE1" and the data XORed with rom.key, in the same
 * directory) and word-swapped dumps are read too. */
#include "whd.h"
#include "cpu.h"
#include "mem.h"
#include "util.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <dirent.h>
#include <sys/stat.h>

#define MAXDIRS 8

static char dirs[MAXDIRS][1024];
static int ndirs;

static void add_dir(const char *d, size_t n)
{
    while (n && (d[n - 1] == '/' || d[n - 1] == '\\') && n > 1) n--;
    if (!n || ndirs >= MAXDIRS || n >= sizeof dirs[0]) return;
    memcpy(dirs[ndirs], d, n);
    dirs[ndirs][n] = 0;
    for (int i = 0; i < ndirs; i++) if (!strcmp(dirs[i], dirs[ndirs])) return;
    ndirs++;
}

static void find_dirs(void)
{
    ndirs = 0;
    const char *e = getenv("AMI68X_KICKSTARTS");
    while (e && *e) {
        const char *s = strchr(e, ';');
        size_t n = s ? (size_t)(s - e) : strlen(e);
        add_dir(e, n);
        e = s ? s + 1 : NULL;
    }
    const char *home = getenv("HOME");
    if (!home || !*home) home = getenv("USERPROFILE");
    if (home && *home) {
        char d[1024];
        snprintf(d, sizeof d, "%.990s/.ami68x/Kickstarts", home);
        add_dir(d, strlen(d));
    }
}

static uint16_t crc16(const uint8_t *p, uint32_t n)
{
    uint16_t crc = 0;                             /* CRC-16/ARC, as resload_CRC16 */
    for (uint32_t i = 0; i < n; i++) {
        crc ^= p[i];
        for (int b = 0; b < 8; b++) crc = (crc & 1) ? (uint16_t)((crc >> 1) ^ 0xA001) : (uint16_t)(crc >> 1);
    }
    return crc;
}

/* a file of dir by name, case ignored: its path in out */
static int find_name(const char *dir, const char *name, char *out, size_t n)
{
    DIR *d = opendir(dir);
    if (!d) return 0;
    struct dirent *de;
    int found = 0;
    while (!found && (de = readdir(d)))
        if (!strcasecmp(de->d_name, name)) { snprintf(out, n, "%s/%s", dir, de->d_name); found = 1; }
    closedir(d);
    return found;
}

static uint8_t *read_all(const char *path, long *len)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    uint8_t *b = NULL;
    if (fseek(f, 0, SEEK_END) == 0 && (*len = ftell(f)) > 0 && *len <= 0x200000 && fseek(f, 0, SEEK_SET) == 0) {
        b = malloc((size_t)*len);
        if (b && fread(b, 1, (size_t)*len, f) != (size_t)*len) { free(b); b = NULL; }
    }
    fclose(f);
    return b;
}

/* the image of size bytes in path, decrypted or unswapped as needed; 1 ok,
 * 0 not an image of that size, -1 encrypted without rom.key */
static int read_image(const char *dir, const char *path, uint32_t size, uint8_t *out)
{
    long len = 0;
    uint8_t *b = read_all(path, &len);
    if (!b) return 0;
    int r = 0;
    if ((uint32_t)len == size) { memcpy(out, b, size); r = 1; }
    else if ((uint32_t)len == size + 11 && !memcmp(b, "AMIROMTYPE1", 11)) {
        char kp[1200];
        long kl = 0;
        uint8_t *key = find_name(dir, "rom.key", kp, sizeof kp) ? read_all(kp, &kl) : NULL;
        if (!key) r = -1;
        else {
            for (uint32_t i = 0; i < size; i++) out[i] = b[11 + i] ^ key[i % (uint32_t)kl];
            free(key);
            r = 1;
        }
    }
    free(b);
    if (r == 1 && out[2] == 0xF9 && out[3] == 0x4E)        /* "jmp" byte-swapped: a word-swapped dump */
        for (uint32_t i = 0; i + 1 < size; i += 2) { uint8_t t = out[i]; out[i] = out[i + 1]; out[i + 1] = t; }
    return r;
}

static int is_dir(const char *p)
{
    struct stat st;
    return stat(p, &st) == 0 && S_ISDIR(st.st_mode);
}

/* the image into out: by name, then by CRC16 among the files of the right
 * size; the index of the table entry found, or stop with LOADKICK* */
static int load_image(uint32_t size, const uint16_t *crcs, const char *const *names, int n, uint8_t *out)
{
    whd_t *w = &g_whd;
    find_dirs();
    char path[1200], bad[1200] = "";
    uint16_t badcrc = 0, badwant = 0;
    int nokey = 0;
    for (int k = 0; k < n; k++)
        for (int i = 0; i < ndirs; i++) {
            if (!find_name(dirs[i], names[k], path, sizeof path)) continue;
            int r = read_image(dirs[i], path, size, out);
            if (r < 0) { nokey = 1; snprintf(bad, sizeof bad, "%s", path); continue; }
            if (!r) continue;
            uint16_t c = crc16(out, size);
            if (c == crcs[k]) {
                if (w->trace) fprintf(stderr, "[whd] Kickstart %s (CRC16 $%04X)\n", path, c);
                snprintf(w->kickpath, sizeof w->kickpath, "%s", path);
                return k;
            }
            snprintf(bad, sizeof bad, "%s", path); badcrc = c; badwant = crcs[k];
        }
    for (int i = 0; i < ndirs; i++) {                      /* by contents: any file of the right size */
        DIR *d = opendir(dirs[i]);
        if (!d) continue;
        struct dirent *de;
        while ((de = readdir(d))) {
            if (de->d_name[0] == '.') continue;
            snprintf(path, sizeof path, "%s/%s", dirs[i], de->d_name);
            if (is_dir(path) || read_image(dirs[i], path, size, out) != 1) continue;
            uint16_t c = crc16(out, size);
            for (int k = 0; k < n; k++)
                if (c == crcs[k]) {
                    if (w->trace) fprintf(stderr, "[whd] Kickstart %s for %s (CRC16 $%04X)\n", path, names[k], c);
                    snprintf(w->kickpath, sizeof w->kickpath, "%s", path);
                    closedir(d);
                    return k;
                }
        }
        closedir(d);
    }
    if (nokey)
        whd_fail(TDREASON_LOADKICKLOAD, w->it ? "%s è cifrato (Amiga Forever) e manca rom.key nella stessa cartella"
                                              : "%s is encrypted (Amiga Forever) and rom.key is missing from its directory", bad);
    if (*bad)
        whd_fail(TDREASON_LOADKICKCRC, w->it ? "%s ha il CRC16 $%04X, lo Slave vuole $%04X: è un altro Kickstart"
                                             : "%s has CRC16 $%04X, the Slave wants $%04X: it is another Kickstart", bad, badcrc, badwant);
    char what[WHD_MAX_KICKS * 40] = "";
    for (int k = 0; k < n; k++)
        snprintf(what + strlen(what), sizeof what - strlen(what), "%s%s (CRC16 $%04X)", k ? (w->it ? " o " : " or ") : "", names[k], crcs[k]);
    char where[MAXDIRS * 1030] = "";
    for (int i = 0; i < ndirs; i++)
        snprintf(where + strlen(where), sizeof where - strlen(where), "%s%s", i ? ", " : "", dirs[i]);
    whd_fail(TDREASON_LOADKICKLOAD,
             w->it ? "il Kickstart %s, %u KB, non c'è in %s: copiaci la ROM, da Amiga Forever o da un Amiga "
                     "(ami68x non può darla), o indica la cartella con AMI68X_KICKSTARTS"
                   : "the Kickstart %s, %u KB, is not in %s: copy the ROM there, from Amiga Forever or an Amiga "
                     "(ami68x cannot provide it), or name its directory with AMI68X_KICKSTARTS",
             what, size >> 10, ndirs ? where : "-");
}

/* a copy of the Workbench's DEVS:Kickstarts made for this game (os_dos.c):
 * removed when ami68x ends */
static char kick_tmp[1024];
static void kick_tmp_rm(void) { host_rm_tree(kick_tmp); }

void whd_kick_init(void)
{
    const char *t = getenv("AMI68X_KICKTMP");
    const char *b = t ? t + strlen(t) : NULL;
    while (b && b > t && b[-1] != '/' && b[-1] != '\\') b--;
    if (!t || !*t || strncmp(b, "ami68x-kick-", 12) || strlen(t) >= sizeof kick_tmp) return;
    snprintf(kick_tmp, sizeof kick_tmp, "%s", t);
    atexit(kick_tmp_rm);
}

uint32_t whd_kick_base(uint32_t size)
{
    return size && size <= 0x80000 ? 0x1000000u - size : 0;
}

/* the image in ExpMem and at the ROM's address: one copy each */
static uint32_t mir_exp, mir_rom, mir_len;
static int mir_busy;

static void mirror_part(uint32_t a, uint64_t e, uint32_t from, uint32_t to)
{
    uint64_t lo = a > from ? a : from, hi = e < (uint64_t)from + mir_len ? e : (uint64_t)from + mir_len;
    if (lo >= hi) return;
    uint32_t n = (uint32_t)(hi - lo), d = to + (uint32_t)(lo - from);
    memmove(H(d), H((uint32_t)lo), n);
    blocks_flush_range(d, n);
}

static void kick_mirror(uint32_t a, uint32_t n)
{
    if (mir_busy || !mir_len || !n) return;
    mir_busy = 1;
    uint64_t e = (uint64_t)a + n;
    mirror_part(a, e, mir_exp, mir_rom);
    mirror_part(a, e, mir_rom, mir_exp);
    mir_busy = 0;
}

static void mark(uint32_t a, uint32_t n)
{
    for (uint32_t ch = a >> SMC_SHIFT; ch <= (a + n - 1) >> SMC_SHIFT; ch++) g_codepage[ch] |= 2;
}

/* the image is in ExpMem: its copy at the ROM's address, kept the same */
static void kick_remirror(void);

static void mirror_setup(uint32_t size)
{
    whd_t *w = &g_whd;
    uint32_t rom = whd_kick_base(size);
    if (!rom || w->exp == rom) { mir_len = 0; return; }
    if (mir_rom != rom || mir_len != size) mem_map(rom, size);
    mir_exp = w->exp; mir_rom = rom; mir_len = size;
    mark(mir_exp, size);
    mark(mir_rom, size);
    g_mirror_hook = kick_mirror;
    kick_remirror();
}

/* a state (whd_state.c): it may have been saved after a resload_LoadKick
 * this run has not come to yet (a game resumed at its start), or before one
 * that is done */
uint32_t whd_kick_mirrored(void) { return mir_len; }

void whd_kick_state(uint32_t size)
{
    if (size) mirror_setup(size);
    else mir_len = 0;
}

/* an old state does not say the image's size: a Kickstart does, 20 bytes
 * before its end */
uint32_t whd_kick_guess(void)
{
    const whd_t *w = &g_whd;
    if (w->s.nkick) return mir_len;
    for (uint32_t n = 0x80000; n >= 0x40000; n >>= 1)
        if (w->expsize >= n && rd32(w->exp + n - 20) == n) return n;
    return mir_len;
}

int whd_kick_rom(uint32_t a, uint32_t *start, uint32_t *end)
{
    if (!mir_len || a < mir_rom || a - mir_rom >= mir_len) return 0;
    *start = mir_rom; *end = mir_rom + mir_len;
    return 1;
}

/* the image in ExpMem copied to the ROM's address again */
static void kick_remirror(void)
{
    if (!mir_len) return;
    mir_busy = 1;
    memcpy(H(mir_rom), H(mir_exp), mir_len);
    blocks_flush_range(mir_rom, mir_len);
    mir_busy = 0;
}

/* where ExpMem goes for kickemu (0: too big for the Zorro II space, then at
 * the ROM's address as before, with no copy) */
uint32_t whd_kick_exp(uint32_t expsize)
{
    return expsize <= KICK_EXP_MAX ? KICK_EXP : 0;
}

/* at the start: the Slave's ws_kickname into ExpMem, and its copy at the ROM's address */
void whd_kick_setup(void)
{
    whd_t *w = &g_whd;
    const whd_slave_t *s = &w->s;
    uint16_t crcs[WHD_MAX_KICKS];
    const char *names[WHD_MAX_KICKS];
    for (int k = 0; k < s->nkick; k++) { crcs[k] = s->kick[k].crc; names[k] = s->kick[k].name; }
    int k = load_image(s->kicksize, crcs, names, s->nkick, H(w->exp));
    if (s->kickcrc == 0xFFFF) wr16_raw(w->slave + 48, crcs[k]);   /* ws_kickcrc: which one was loaded */
    mirror_setup(s->kicksize);
    whd_wrote(w->exp, s->kicksize);
}

/* resload_LoadKick(size D0, crc16 D1, name A0), from before ws_kickname:
 * ExpMem moves first to where it goes for kickemu, if it is not there */
int whd_LoadKick(struct cpu *c)
{
    whd_t *w = &g_whd;
    uint32_t size = c->d[0];
    uint16_t crc = (uint16_t)c->d[1];
    char *name = whd_gstr(c->a[0]);
    uint32_t base = whd_kick_base(size);
    if (!base || (size & 0x3FFF))
        whd_fail(TDREASON_ILLEGALARGS, w->it ? "resload_LoadKick: $%X non è la dimensione di un Kickstart"
                                             : "resload_LoadKick: $%X is not the size of a Kickstart", size);
    if (w->expsize < size)
        whd_fail(TDREASON_ILLEGALARGS, w->it ? "resload_LoadKick: la ExpMem ($%X) è più piccola del Kickstart ($%X)"
                                             : "resload_LoadKick: ExpMem ($%X) is smaller than the Kickstart ($%X)", w->expsize, size);
    uint32_t to = whd_kick_exp(w->expsize);
    if (!to) to = base;
    if (w->exp != to) whd_move_expmem(to);
    const char *names[1] = { name };
    load_image(size, &crc, names, 1, H(w->exp));
    mirror_setup(size);
    whd_wrote(w->exp, size);
    free(name);
    return 0;
}
