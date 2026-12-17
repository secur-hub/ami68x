/* WHDLoad mode: kickemu, the Kickstart image a Slave asks for (WHDLOAD.md §20).
 *
 * A Slave built on kick13.s, kick31.s... names an image (ws_kickname, or a
 * table of CRC16 and names when ws_kickcrc is -1) that WHDLoad loads from
 * DEVS:Kickstarts at the start of ExpMem, relocated there with the .RTB
 * file; the Slave patches it and jumps to its entry.  ami68x has the whole
 * address space to itself: it puts ExpMem where the ROM is on the Amiga
 * ($FC0000 for 256 KB, $F80000 for 512 KB), so the image runs as it is,
 * with no .RTB, and the Slave's patches by offset land on the same bytes.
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
            if (c == crcs[k]) { if (w->trace) fprintf(stderr, "[whd] Kickstart %s (CRC16 $%04X)\n", path, c); return k; }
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

/* at the start: the Slave's ws_kickname into ExpMem (already at the ROM's address) */
void whd_kick_setup(void)
{
    whd_t *w = &g_whd;
    const whd_slave_t *s = &w->s;
    uint16_t crcs[WHD_MAX_KICKS];
    const char *names[WHD_MAX_KICKS];
    for (int k = 0; k < s->nkick; k++) { crcs[k] = s->kick[k].crc; names[k] = s->kick[k].name; }
    int k = load_image(s->kicksize, crcs, names, s->nkick, H(w->exp));
    if (s->kickcrc == 0xFFFF) wr16_raw(w->slave + 48, crcs[k]);   /* ws_kickcrc: which one was loaded */
    whd_wrote(w->exp, s->kicksize);
}

/* resload_LoadKick(size D0, crc16 D1, name A0), from before ws_kickname:
 * ExpMem moves to the ROM's address first, if it is not there */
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
    if (w->exp != base) whd_move_expmem(base);
    const char *names[1] = { name };
    load_image(size, &crc, names, 1, H(w->exp));
    whd_wrote(w->exp, size);
    free(name);
    return 0;
}
