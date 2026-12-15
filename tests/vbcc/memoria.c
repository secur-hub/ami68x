/* Un handler AmigaDOS scritto in C: un disco in memoria ("MemDisk").
 * Si compila senza la startup di vbcc (start.s): AmigaDOS lo avvia come
 * processo e gli manda il pacchetto di avvio sulla pr_MsgPort.
 * Serve file e cartelle: Open/Read/Write/Seek, Lock/Examine/ExNext,
 * CreateDir, DeleteFile, Rename, Info, SetProtection, SetComment... */
#include <exec/types.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/filehandler.h>
#include <proto/exec.h>
#include <proto/dos.h>

struct DosLibrary *DOSBase;

struct MFile {
    struct MFile *next, *parent, *child;
    char name[32];
    char comment[80];
    LONG dir, prot, size, cap;
    UBYTE *data;
    struct DateStamp date;
};

struct OFile { struct MFile *f; LONG pos; };

static struct MFile root;
static struct MsgPort *port;
static struct DosList *vol;
static LONG nlocks;

static LONG slen(const char *s) { LONG n = 0; while (s[n]) n++; return n; }
static void mcopy(void *d, const void *s, LONG n) { UBYTE *a = d; const UBYTE *b = s; while (n-- > 0) *a++ = *b++; }
static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int same(const char *a, const char *b, LONG n)
{
    LONG i;
    for (i = 0; i < n; i++) if (!a[i] || lower(a[i]) != lower(b[i])) return 0;
    return a[n] == 0;
}

static void reply(struct DosPacket *dp, LONG r1, LONG r2)
{
    struct MsgPort *rp = dp->dp_Port;
    dp->dp_Res1 = r1;
    dp->dp_Res2 = r2;
    dp->dp_Port = port;
    PutMsg(rp, dp->dp_Link);
}

static struct MFile *new_file(struct MFile *dir, const char *name, LONG n, LONG isdir)
{
    struct MFile *f = AllocMem(sizeof *f, MEMF_PUBLIC | MEMF_CLEAR);
    if (!f) return 0;
    if (n > 30) n = 30;
    mcopy(f->name, name, n);
    f->dir = isdir;
    f->parent = dir;
    f->next = dir->child;
    dir->child = f;
    DateStamp(&f->date);
    return f;
}

static void unlink_file(struct MFile *f)
{
    struct MFile **pp = &f->parent->child;
    while (*pp && *pp != f) pp = &(*pp)->next;
    if (*pp) *pp = f->next;
}

/* the object a BSTR path names, relative to a lock: *dirp and *namep get
 * the directory and the last component when that is missing */
static struct MFile *lookup(BPTR lock, BSTR bname, struct MFile **dirp, const char **namep, LONG *nlenp)
{
    UBYTE *b = BADDR(bname);
    LONG len = b ? b[0] : 0, i = 0, k;
    const char *s = (const char *)b + 1;
    struct MFile *cur = lock ? (struct MFile *)((struct FileLock *)BADDR(lock))->fl_Key : &root;
    for (k = 0; k < len; k++) if (s[k] == ':') { cur = &root; i = k + 1; }
    if (dirp) *dirp = 0;
    while (i < len) {
        LONG st = i, n;
        struct MFile *f;
        while (i < len && s[i] != '/') i++;
        n = i - st;
        if (i < len) i++;
        if (n == 0) { if (!cur->parent) return 0; cur = cur->parent; continue; }
        for (f = cur->child; f; f = f->next) if (same(f->name, s + st, n)) break;
        if (!f) {
            if (i >= len && dirp) { *dirp = cur; *namep = s + st; *nlenp = n; }
            return 0;
        }
        if (i < len && !f->dir) return 0;
        cur = f;
    }
    return cur;
}

static BPTR make_lock(struct MFile *f, LONG access)
{
    struct FileLock *fl = AllocMem(sizeof *fl, MEMF_PUBLIC | MEMF_CLEAR);
    if (!fl) return 0;
    fl->fl_Key = (LONG)f;
    fl->fl_Access = access;
    fl->fl_Task = port;
    fl->fl_Volume = MKBADDR(vol);
    nlocks++;
    return MKBADDR(fl);
}

static void free_lock(BPTR l)
{
    if (!l) return;
    FreeMem(BADDR(l), sizeof(struct FileLock));
    nlocks--;
}

static void bstr_put(UBYTE *dst, const char *s, LONG max)
{
    LONG n = slen(s);
    if (n > max - 1) n = max - 1;
    dst[0] = (UBYTE)n;
    mcopy(dst + 1, s, n);
}

static void fill_fib(struct FileInfoBlock *fib, struct MFile *f)
{
    LONG type = f == &root ? ST_ROOT : f->dir ? ST_USERDIR : ST_FILE;
    fib->fib_DirEntryType = fib->fib_EntryType = type;
    bstr_put((UBYTE *)fib->fib_FileName, f->name, 108);
    bstr_put((UBYTE *)fib->fib_Comment, f->comment, 80);
    fib->fib_Protection = f->prot;
    fib->fib_Size = f->size;
    fib->fib_NumBlocks = (f->size + 511) >> 9;
    fib->fib_Date.ds_Days = f->date.ds_Days;
    fib->fib_Date.ds_Minute = f->date.ds_Minute;
    fib->fib_Date.ds_Tick = f->date.ds_Tick;
}

static LONG grow(struct MFile *f, LONG need)
{
    UBYTE *nd;
    LONG cap;
    if (need <= f->cap) return 1;
    cap = f->cap ? f->cap : 256;
    while (cap < need) cap <<= 1;
    nd = AllocMem(cap, MEMF_PUBLIC | MEMF_CLEAR);
    if (!nd) return 0;
    if (f->data) { mcopy(nd, f->data, f->size); FreeMem(f->data, f->cap); }
    f->data = nd;
    f->cap = cap;
    return 1;
}

static LONG used_blocks(struct MFile *d)
{
    LONG n = 0;
    struct MFile *f;
    for (f = d->child; f; f = f->next) n += 1 + (f->dir ? used_blocks(f) : (f->size + 511) >> 9);
    return n;
}

static void serve(struct DosPacket *dp)
{
    LONG a1 = dp->dp_Arg1, a2 = dp->dp_Arg2, a3 = dp->dp_Arg3, a4 = dp->dp_Arg4;
    struct MFile *f, *dir;
    const char *nm;
    LONG nl;
    struct OFile *of;
    switch (dp->dp_Type) {
    case ACTION_LOCATE_OBJECT:
        f = lookup(a1, a2, 0, 0, 0);
        if (!f) { reply(dp, 0, ERROR_OBJECT_NOT_FOUND); return; }
        reply(dp, make_lock(f, a3), 0);
        return;
    case ACTION_FREE_LOCK:
        free_lock(a1);
        reply(dp, DOSTRUE, 0);
        return;
    case ACTION_COPY_DIR:
        f = a1 ? (struct MFile *)((struct FileLock *)BADDR(a1))->fl_Key : &root;
        reply(dp, make_lock(f, SHARED_LOCK), 0);
        return;
    case ACTION_PARENT:
        f = a1 ? (struct MFile *)((struct FileLock *)BADDR(a1))->fl_Key : &root;
        reply(dp, f->parent ? make_lock(f->parent, SHARED_LOCK) : 0, 0);
        return;
    case ACTION_EXAMINE_OBJECT:
        f = a1 ? (struct MFile *)((struct FileLock *)BADDR(a1))->fl_Key : &root;
        fill_fib(BADDR(a2), f);
        ((struct FileInfoBlock *)BADDR(a2))->fib_DiskKey = f->dir ? (LONG)f->child : 0;
        reply(dp, DOSTRUE, 0);
        return;
    case ACTION_EXAMINE_NEXT: {
        struct FileInfoBlock *fib = BADDR(a2);
        f = (struct MFile *)fib->fib_DiskKey;
        if (!f) { reply(dp, 0, ERROR_NO_MORE_ENTRIES); return; }
        fill_fib(fib, f);
        fib->fib_DiskKey = (LONG)f->next;
        reply(dp, DOSTRUE, 0);
        return;
    }
    case ACTION_FINDINPUT: case ACTION_FINDOUTPUT: case ACTION_FINDUPDATE: {
        struct FileHandle *fh = BADDR(a1);
        f = lookup(a2, a3, &dir, &nm, &nl);
        if (f && f->dir) { reply(dp, 0, ERROR_OBJECT_WRONG_TYPE); return; }
        if (!f) {
            if (dp->dp_Type == ACTION_FINDINPUT || !dir) { reply(dp, 0, ERROR_OBJECT_NOT_FOUND); return; }
            f = new_file(dir, nm, nl, 0);
        } else if (dp->dp_Type == ACTION_FINDOUTPUT) {
            f->size = 0;
            DateStamp(&f->date);
        }
        of = AllocMem(sizeof *of, MEMF_PUBLIC | MEMF_CLEAR);
        of->f = f;
        fh->fh_Arg1 = (LONG)of;
        fh->fh_Port = 0;                            /* non interattivo */
        reply(dp, DOSTRUE, 0);
        return;
    }
    case ACTION_FH_FROM_LOCK: {
        struct FileHandle *fh = BADDR(a1);
        f = (struct MFile *)((struct FileLock *)BADDR(a2))->fl_Key;
        if (f->dir) { reply(dp, 0, ERROR_OBJECT_WRONG_TYPE); return; }
        of = AllocMem(sizeof *of, MEMF_PUBLIC | MEMF_CLEAR);
        of->f = f;
        fh->fh_Arg1 = (LONG)of;
        free_lock(a2);
        reply(dp, DOSTRUE, 0);
        return;
    }
    case ACTION_READ: {
        LONG n;
        of = (struct OFile *)a1;
        n = of->f->size - of->pos;
        if (n > a3) n = a3;
        if (n < 0) n = 0;
        mcopy((void *)a2, of->f->data + of->pos, n);
        of->pos += n;
        reply(dp, n, 0);
        return;
    }
    case ACTION_WRITE:
        of = (struct OFile *)a1;
        if (of->f->prot & FIBF_WRITE) { reply(dp, -1, ERROR_WRITE_PROTECTED); return; }
        if (!grow(of->f, of->pos + a3)) { reply(dp, -1, ERROR_DISK_FULL); return; }
        mcopy(of->f->data + of->pos, (void *)a2, a3);
        of->pos += a3;
        if (of->pos > of->f->size) of->f->size = of->pos;
        reply(dp, a3, 0);
        return;
    case ACTION_SEEK: {
        LONG old, np;
        of = (struct OFile *)a1;
        old = of->pos;
        np = a3 == OFFSET_BEGINNING ? a2 : a3 == OFFSET_END ? of->f->size + a2 : old + a2;
        if (np < 0 || np > of->f->size) { reply(dp, -1, ERROR_SEEK_ERROR); return; }
        of->pos = np;
        reply(dp, old, 0);
        return;
    }
    case ACTION_SET_FILE_SIZE: {
        LONG ns;
        of = (struct OFile *)a1;
        ns = a3 == OFFSET_BEGINNING ? a2 : a3 == OFFSET_END ? of->f->size + a2 : of->pos + a2;
        if (ns < 0 || !grow(of->f, ns)) { reply(dp, -1, ERROR_SEEK_ERROR); return; }
        of->f->size = ns;
        if (of->pos > ns) of->pos = ns;
        reply(dp, ns, 0);
        return;
    }
    case ACTION_END:
        FreeMem((void *)a1, sizeof(struct OFile));
        reply(dp, DOSTRUE, 0);
        return;
    case ACTION_EXAMINE_FH:
        of = (struct OFile *)a1;
        fill_fib(BADDR(a2), of->f);
        reply(dp, DOSTRUE, 0);
        return;
    case ACTION_COPY_DIR_FH:
        reply(dp, make_lock(((struct OFile *)a1)->f, SHARED_LOCK), 0);
        return;
    case ACTION_PARENT_FH:
        reply(dp, make_lock(((struct OFile *)a1)->f->parent, SHARED_LOCK), 0);
        return;
    case ACTION_CREATE_DIR:
        f = lookup(a1, a2, &dir, &nm, &nl);
        if (f) { reply(dp, 0, ERROR_OBJECT_EXISTS); return; }
        if (!dir) { reply(dp, 0, ERROR_DIR_NOT_FOUND); return; }
        reply(dp, make_lock(new_file(dir, nm, nl, 1), EXCLUSIVE_LOCK), 0);
        return;
    case ACTION_DELETE_OBJECT:
        f = lookup(a1, a2, 0, 0, 0);
        if (!f || f == &root) { reply(dp, 0, ERROR_OBJECT_NOT_FOUND); return; }
        if (f->child) { reply(dp, 0, ERROR_DIRECTORY_NOT_EMPTY); return; }
        if (f->prot & FIBF_DELETE) { reply(dp, 0, ERROR_DELETE_PROTECTED); return; }
        unlink_file(f);
        if (f->data) FreeMem(f->data, f->cap);
        FreeMem(f, sizeof *f);
        reply(dp, DOSTRUE, 0);
        return;
    case ACTION_RENAME_OBJECT: {
        struct MFile *g;
        f = lookup(a1, a2, 0, 0, 0);
        if (!f || f == &root) { reply(dp, 0, ERROR_OBJECT_NOT_FOUND); return; }
        g = lookup(a3, a4, &dir, &nm, &nl);
        if (g) { reply(dp, 0, ERROR_OBJECT_EXISTS); return; }
        if (!dir) { reply(dp, 0, ERROR_DIR_NOT_FOUND); return; }
        unlink_file(f);
        if (nl > 30) nl = 30;
        mcopy(f->name, nm, nl);
        f->name[nl] = 0;
        f->parent = dir;
        f->next = dir->child;
        dir->child = f;
        reply(dp, DOSTRUE, 0);
        return;
    }
    case ACTION_SET_PROTECT:
        f = lookup(a2, a3, 0, 0, 0);
        if (!f) { reply(dp, 0, ERROR_OBJECT_NOT_FOUND); return; }
        f->prot = a4;
        reply(dp, DOSTRUE, 0);
        return;
    case ACTION_SET_COMMENT: {
        UBYTE *c = BADDR(a4);
        LONG n = c[0] > 79 ? 79 : c[0];
        f = lookup(a2, a3, 0, 0, 0);
        if (!f) { reply(dp, 0, ERROR_OBJECT_NOT_FOUND); return; }
        mcopy(f->comment, c + 1, n);
        f->comment[n] = 0;
        reply(dp, DOSTRUE, 0);
        return;
    }
    case ACTION_INFO: case ACTION_DISK_INFO: {
        struct InfoData *id = BADDR(dp->dp_Type == ACTION_INFO ? a2 : a1);
        id->id_NumSoftErrors = 0;
        id->id_UnitNumber = 0;
        id->id_DiskState = ID_VALIDATED;
        id->id_NumBlocks = 2048;
        id->id_NumBlocksUsed = 1 + used_blocks(&root);
        id->id_BytesPerBlock = 512;
        id->id_DiskType = ID_DOS_DISK;
        id->id_VolumeNode = MKBADDR(vol);
        id->id_InUse = nlocks;
        reply(dp, DOSTRUE, 0);
        return;
    }
    case ACTION_IS_FILESYSTEM:
        reply(dp, DOSTRUE, 0);
        return;
    default:
        reply(dp, 0, ERROR_ACTION_NOT_KNOWN);
    }
}

int main(void)
{
    struct Process *me = (struct Process *)FindTask(0);
    struct DosPacket *dp;
    struct DeviceNode *dn;
    LONG n = 7;
    port = &me->pr_MsgPort;
    WaitPort(port);
    dp = (struct DosPacket *)GetMsg(port)->mn_Node.ln_Name;
    DOSBase = (struct DosLibrary *)OpenLibrary("dos.library", 37);
    dn = BADDR(dp->dp_Arg3);
    dn->dn_Task = port;
    root.dir = 1;
    mcopy(root.name, "MemDisk", 8);
    if (dp->dp_Arg2) {                              /* Startup = "nome del volume" */
        UBYTE *b = BADDR(dp->dp_Arg2);
        n = b[0] > 30 ? 30 : b[0];
        mcopy(root.name, b + 1, n);
        root.name[n] = 0;
    }
    DateStamp(&root.date);
    vol = MakeDosEntry(root.name, DLT_VOLUME);
    vol->dol_Task = port;
    vol->dol_misc.dol_volume.dol_DiskType = ID_DOS_DISK;
    DateStamp(&vol->dol_misc.dol_volume.dol_VolumeDate);
    AddDosEntry(vol);
    reply(dp, DOSTRUE, 0);
    for (;;) {
        struct Message *m;
        WaitPort(port);
        while ((m = GetMsg(port))) serve((struct DosPacket *)m->mn_Node.ln_Name);
    }
}
