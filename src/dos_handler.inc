/* ------------------------------------------------------------------ */
/* AmigaDOS handlers loaded from disk  (included by os_dos.c)          */
/*
 * Files and directories of the host are served by ami68x itself.  A device
 * mounted with "-M NAME=file", the Mount command or AddDosEntry() instead
 * gets a DeviceNode in the DosList, and at its first use the handler named
 * there is loaded with LoadSeg, started as a process of its own and given
 * the startup packet, as AmigaDOS does for a handler written in C
 * (dn_GlobalVec -1).  From then on Open, Read, Lock, Examine... on that
 * device, on the volumes it adds and on the files and locks it hands out
 * become packets sent to the handler's port, and the caller waits for the
 * reply while the other tasks (the handler among them) run.
 */

#define ACTION_STARTUP        0
#define ACTION_READ           82
#define ACTION_WRITE          87
#define ACTION_SEEK           1008
#define ACTION_END            1007
#define ACTION_IS_FILESYSTEM  1027
#define ACTION_DIE            5
#define ACTION_LOCATE_OBJECT  8
#define ACTION_FREE_LOCK      15
#define ACTION_DELETE_OBJECT  16
#define ACTION_RENAME_OBJECT  17
#define ACTION_COPY_DIR       19
#define ACTION_SET_PROTECT    21
#define ACTION_CREATE_DIR     22
#define ACTION_EXAMINE_OBJECT 23
#define ACTION_EXAMINE_NEXT   24
#define ACTION_DISK_INFO      25
#define ACTION_INFO           26
#define ACTION_SET_COMMENT    28
#define ACTION_PARENT         29
#define ACTION_SET_DATE       34
#define ACTION_SCREEN_MODE    994
#define ACTION_FINDUPDATE     1004
#define ACTION_FINDINPUT      1005
#define ACTION_FINDOUTPUT     1006
#define ACTION_FH_FROM_LOCK   1026
#define ACTION_COPY_DIR_FH    1030
#define ACTION_PARENT_FH      1031
#define ACTION_EXAMINE_FH     1034

#define DLT_DEVICE    0
#define DLT_DIRECTORY 1
#define DLT_VOLUME    2

#define DOE_SIZE (DOL_SIZE + 260)     /* a DosList entry of MakeDosEntry/Mount, with its name */
#define FIB_SIZE 260

typedef struct {
    uint32_t dn;          /* the DosList entry (guest memory) */
    char *handler;        /* host path of the handler to load ("\001" + an Amiga name: on a disk), NULL: none */
    int failed;           /* the handler did not start: do not try again */
    char *image;          /* a disk image that ami68x's own file system serves (adffs.inc) */
    uint32_t devdn;       /* a volume of such a disk: the device it is in */
    uint64_t imgoff;      /* where its partition starts in the image */
} hmount_t;

#define MAXMOUNT 32
static hmount_t mounts[MAXMOUNT];
static int nmounts;   /* also declared earlier in os_dos.c */

/* adffs.inc */
static int afs_is_image(const char *path);
static int afs_mount(const char *name, const char *file);
static int afs_image_volname(const char *file, char *vn, size_t max);
static uint32_t afs_seglist(void);

/* the name of a DosList entry (a BSTR at dol_Name) equals name[0..n) */
static int dn_name_is(uint32_t dn, const char *name, size_t n)
{
    uint32_t b = BADDR(rd32(dn + 40));
    if (!b || rd8(b) != n) return 0;
    for (size_t k = 0; k < n; k++)
        if (tolower(rd8(b + 1 + (uint32_t)k)) != tolower((unsigned char)name[k])) return 0;
    return 1;
}

static int hd_find(const char *name, size_t n)
{
    for (int i = 0; i < nmounts; i++) if (dn_name_is(mounts[i].dn, name, n)) return i;
    return -1;
}

static char *dn_name(uint32_t dn)
{
    uint32_t b = BADDR(rd32(dn + 40));
    return b ? host_bstr(rd32(dn + 40)) : strdup("?");
}

/* a port of a running handler */
static int hd_known_port(uint32_t port)
{
    if (!port || port == dummy_port) return 0;
    for (int i = 0; i < nmounts; i++) if (rd32(mounts[i].dn + 8) == port) return 1;
    return 0;
}

/* the handler port of a lock that one of them gave out, 0 for our own locks */
static uint32_t hd_lock_port(uint32_t lock)
{
    if (!lock || !nmounts) return 0;
    uint32_t a = BADDR(lock);
    if (!mem_valid(a, 20) || lk_get(lock)) return 0;
    uint32_t p = rd32(a + 12);
    return hd_known_port(p) ? p : 0;
}

/* a temporary BSTR */
static uint32_t hd_bstr(const char *s)
{
    size_t n = strlen(s);
    if (n > 255) n = 255;
    uint32_t a = mem_alloc((uint32_t)n + 2, MEMF_PUBLIC | MEMF_CLEAR);
    wr8(a, (uint32_t)n);
    memcpy(H(a + 1), s, n);
    return a;
}
static void hd_bfree(uint32_t a) { if (a) mem_free(a, rd8(a) + 2u); }

/* Send a packet and wait for the reply, like DoPkt(): returns dp_Res1,
 * IoErr becomes dp_Res2.  The reply comes to a port of the calling task. */
static int32_t hd_pkt(uint32_t port, uint32_t type, uint32_t a1, uint32_t a2, uint32_t a3, uint32_t a4, int32_t *res2)
{
    return hd_pkt5(port, type, a1, a2, a3, a4, 0, res2);
}

static int32_t hd_pkt5(uint32_t port, uint32_t type, uint32_t a1, uint32_t a2, uint32_t a3, uint32_t a4, uint32_t a5, int32_t *res2)
{
    cpu_t *c = &g_cpu;
    uint32_t me = g_this_task;
    if (rd32(port + MP_SIGTASK) == me) {
        /* a handler asking itself: it would wait for ever */
        dos_ioerr_set(ERROR_OBJECT_IN_USE);
        if (res2) *res2 = ERROR_OBJECT_IN_USE;
        return 0;
    }
    uint32_t rp = mem_alloc(34, MEMF_PUBLIC | MEMF_CLEAR);
    uint32_t sp = mem_alloc(68, MEMF_PUBLIC | MEMF_CLEAR), dp = sp + 20;
    wr8(rp + LN_TYPE, NT_MSGPORT);
    wr8(rp + MP_SIGBIT, 8);                        /* SIGB_DOS */
    wr32(rp + MP_SIGTASK, me);
    list_init(rp + MP_MSGLIST);
    wr8(sp + LN_TYPE, NT_MESSAGE);
    wr32(sp + LN_NAME, dp);
    wr32(sp + MN_REPLYPORT, rp);
    wr16(sp + MN_LENGTH, 68);
    wr32(dp, sp);                                  /* dp_Link */
    wr32(dp + 4, rp);                              /* dp_Port: where the reply goes */
    wr32(dp + 8, type);
    wr32(dp + 20, a1); wr32(dp + 24, a2); wr32(dp + 28, a3); wr32(dp + 32, a4); wr32(dp + 36, a5);
    uint32_t had = rd32(me + TC_SIGRECVD) & 0x100;
    exec_put_msg(port, sp);
    for (;;) {
        uint32_t m = list_remhead(rp + MP_MSGLIST);
        if (m == sp) break;
        if (!m) exec_wait(c, 0x100);
    }
    if (had) wr32(me + TC_SIGRECVD, rd32(me + TC_SIGRECVD) | had);
    int32_t r1 = (int32_t)rd32(dp + 12), r2 = (int32_t)rd32(dp + 16);
    mem_free(sp, 68);
    mem_free(rp, 34);
    dos_ioerr_set((uint32_t)r2);
    if (res2) *res2 = r2;
    return r1;
}

static uint32_t hd_new_process(const char *name, uint32_t seglist, uint32_t stack, int pri)
{
    uint32_t gname = guest_strdup(name);
    uint32_t pairs[][2] = {
        { NP_Seglist, seglist }, { NP_FreeSeglist, 0 }, { NP_Name, gname }, { NP_StackSize, stack },
        { NP_Priority, (uint32_t)pri }, { NP_CurrentDir, 0 }, { 0, 0 } };
    uint32_t n = sizeof pairs / sizeof *pairs, t = mem_alloc(8 * n, MEMF_PUBLIC | MEMF_CLEAR);
    for (uint32_t i = 0; i < n; i++) { wr32(t + 8 * i, pairs[i][0]); wr32(t + 8 * i + 4, pairs[i][1]); }
    int ok;
    uint32_t pr = new_process(&g_cpu, t, &ok);
    mem_free(t, 8 * n);
    return pr;
}

/* the port of mounts[i], starting its handler the first time */
static uint32_t hd_start(int i)
{
    hmount_t *m = &mounts[i];
    uint32_t dn = m->dn, port = rd32(dn + 8);
    if (port) return port;
    int type = (int32_t)rd32(dn + 4);
    if (type == DLT_VOLUME && m->devdn) {          /* a disk's volume: start its device */
        for (int k = 0; k < nmounts; k++) if (mounts[k].dn == m->devdn) return hd_start(k);
        dos_ioerr_set(ERROR_DEVICE_NOT_MOUNTED);
        return 0;
    }
    if (type == DLT_DIRECTORY) {                   /* an assign to one of the handler's directories */
        uint32_t p = hd_lock_port(rd32(dn + 12));
        if (!p) dos_ioerr_set(ERROR_DEVICE_NOT_MOUNTED);
        return p;
    }
    if (type != DLT_DEVICE || (!m->handler && !m->image) || m->failed) { dos_ioerr_set(ERROR_DEVICE_NOT_MOUNTED); return 0; }
    char *name = dn_name(dn);
    int32_t gv = (int32_t)rd32(dn + 36);
    if (gv != -1 && gv != -2)
        warn("%s: GlobVec %d is for a BCPL handler; starting it as a C handler", name, gv);
    uint32_t seg = rd32(dn + 32);
    if (!seg && m->image) seg = afs_seglist();
    if (!seg) {
        int err = 0;
        seg = m->handler[0] == 1 ? dos_load_seg_any(m->handler + 1, &err) : load_seg(m->handler, &err);
        if (!seg) {
            warn("%s: cannot load the handler %s", name, m->handler + (m->handler[0] == 1));
            m->failed = 1;
            free(name);
            dos_ioerr_set(err ? (uint32_t)err : ERROR_OBJECT_NOT_FOUND);
            return 0;
        }
        wr32(dn + 32, seg);
    }
    uint32_t stack = rd32(dn + 20);
    if (stack < 4096) stack = 4096;
    uint32_t pr = hd_new_process(name, seg, stack, (int)(int32_t)rd32(dn + 24));
    if (!pr) { m->failed = 1; free(name); dos_ioerr_set(ERROR_NO_FREE_STORE); return 0; }
    if (g_verbose && m->handler) warn("handler %s: started from %s", name, m->handler);
    /* the startup packet: the device name, dn_Startup and the DeviceNode */
    char full[300];
    snprintf(full, sizeof full, "%s:", name);
    uint32_t bname = guest_bstr(full);             /* the handler may keep it */
    int32_t r2;
    int32_t r1 = hd_pkt(pr + PR_MSGPORT, ACTION_STARTUP, bname, rd32(dn + 28), MKBADDR(dn), 0, &r2);
    if (!r1) {
        warn("%s: the handler refused to start (error %d)", name, (int)r2);
        m->failed = 1;
        wr32(dn + 8, 0);
        free(name);
        dos_ioerr_set(r2 ? (uint32_t)r2 : ERROR_DEVICE_NOT_MOUNTED);
        return 0;
    }
    port = rd32(dn + 8);
    if (!port) { port = pr + PR_MSGPORT; wr32(dn + 8, port); }
    free(name);
    return port;
}

/* Disks in drives are running: their handler is started the first time
 * a program looks at the volumes, so the Workbench finds the volume with
 * its handler (dol_Task) instead of asking for the disk to be inserted. */
void dos_wake_disks(void)
{
    static int busy;
    if (busy) return;
    busy = 1;
    for (int i = 0; i < nmounts; i++)
        if (mounts[i].image && !mounts[i].failed && !rd32(mounts[i].dn + 8) && (int32_t)rd32(mounts[i].dn + 4) == DLT_DEVICE)
            hd_start(i);
    busy = 0;
}

/* Which handler serves an Amiga path: 0 = ours (the host), 1 = a handler
 * (its port, and the lock the name is relative to), -1 = an error. */
static int hd_route(const char *aname, uint32_t *port, uint32_t *lock)
{
    if (!nmounts) return 0;
    const char *colon = strchr(aname, ':');
    if (colon && colon - aname == 7 && !strncasecmp(aname, "PROGDIR", 7)) {
        uint32_t home = rd32(cur_proc() + PR_HOMEDIR), p = hd_lock_port(home);
        if (!p) return 0;                          /* the program is in a directory of ours */
        *port = p;
        *lock = home;
        return 1;
    }
    if (colon && colon != aname) {
        int i = hd_find(aname, (size_t)(colon - aname));
        if (i < 0) return 0;
        uint32_t p = hd_start(i);
        if (!p) return -1;
        *port = p;
        *lock = (int32_t)rd32(mounts[i].dn + 4) == DLT_DIRECTORY ? rd32(mounts[i].dn + 12) : 0;
        return 1;
    }
    uint32_t cd = rd32(cur_proc() + PR_CURRENTDIR), p = hd_lock_port(cd);
    if (!p) return 0;
    *port = p;
    *lock = cd;
    return 1;
}

/* a name argument of a dos call, routed */
typedef struct { uint32_t port, lock, bname; char *name; } hdn_t;

static int hd_name(uint32_t gname, hdn_t *x)
{
    if (!nmounts) return 0;
    x->name = host_str(gname);
    int r = hd_route(x->name, &x->port, &x->lock);
    if (r <= 0) { free(x->name); x->name = NULL; return r; }
    x->bname = hd_bstr(x->name);
    return 1;
}
static void hd_name_end(hdn_t *x) { hd_bfree(x->bname); free(x->name); }

/* FileInfoBlock names come from handlers as BSTRs; programs read C strings */
static void fib_to_c(uint32_t fib)
{
    for (uint32_t off = 8, max = 108; off; off = off == 8 ? 144 : 0, max = 80) {
        uint32_t n = rd8(fib + off);
        if (n >= max) n = max - 1;
        memmove(H(fib + off), H(fib + off + 1), n);
        wr8(fib + off + n, 0);
    }
}
static void fib_to_b(uint32_t fib)
{
    for (uint32_t off = 8, max = 108; off; off = off == 8 ? 144 : 0, max = 80) {
        uint32_t n = 0;
        while (n < max - 1 && rd8(fib + off + n)) n++;
        memmove(H(fib + off + 1), H(fib + off), n);
        wr8(fib + off, n);
    }
}

/* ---- files ---- */

static uint32_t hd_open(uint32_t port, uint32_t lock, uint32_t bname, int mode, uint32_t action, const char *aname)
{
    uint32_t b = hf_new(-1, -1, 0, NULL);
    hfile_t *h = hf_get(b);
    if (!h) { dos_ioerr_set(ERROR_NO_FREE_STORE); return 0; }
    h->port = port;
    h->gbuf = mem_alloc(BUFSZ, MEMF_PUBLIC);
    h->aname = aname ? strdup(aname) : NULL;
    wr32(h->fh + 4, 0);
    wr32(h->fh + 8, port);
    wr32(h->fh + 36, 0);                           /* fh_Arg1: the handler's */
    if (!action) action = mode == MODE_NEWFILE ? ACTION_FINDOUTPUT : mode == MODE_READWRITE ? ACTION_FINDUPDATE : ACTION_FINDINPUT;
    int32_t r2;
    int32_t r1 = action == ACTION_FH_FROM_LOCK ? hd_pkt(port, action, b, lock, 0, 0, &r2)
                                               : hd_pkt(port, action, b, lock, bname, 0, &r2);
    if (!r1) {
        h->port = 0;                               /* nothing to close at the handler */
        hf_close(h);
        dos_ioerr_set(r2 ? (uint32_t)r2 : ERROR_OBJECT_NOT_FOUND);
        return 0;
    }
    h->arg1 = rd32(h->fh + 36);
    h->interactive = rd32(h->fh + 4) != 0;
    return b;
}

/* ACTION_READ into host memory, through the handle's guest buffer */
static int32_t hd_read_raw(hfile_t *h, uint8_t *dst, uint32_t n)
{
    uint32_t got = 0;
    while (got < n) {
        uint32_t k = n - got > BUFSZ ? BUFSZ : n - got;
        int32_t r = hd_pkt(h->port, ACTION_READ, h->arg1, h->gbuf, k, 0, NULL);
        if (r < 0) return got ? (int32_t)got : -1;
        if (r > (int32_t)k) r = (int32_t)k;
        memcpy(dst + got, H(h->gbuf), (size_t)r);
        got += (uint32_t)r;
        if ((uint32_t)r < k || h->interactive) break;
    }
    return (int32_t)got;
}

static int32_t hd_write_guest(hfile_t *h, uint32_t src, uint32_t n)
{
    if (!n) return 0;
    return hd_pkt(h->port, ACTION_WRITE, h->arg1, src, n, 0, NULL);
}

static void hd_write_host(hfile_t *h, const uint8_t *p, size_t n)
{
    while (n) {
        uint32_t k = n > BUFSZ ? BUFSZ : (uint32_t)n;
        memcpy(H(h->gbuf), p, k);
        if (hd_write_guest(h, h->gbuf, k) != (int32_t)k) return;
        p += k;
        n -= k;
    }
}

/* give back to the handler what was read ahead into the buffer */
static void hd_unread(hfile_t *h)
{
    if (h->rpos < h->rlen && !h->interactive)
        hd_pkt(h->port, ACTION_SEEK, h->arg1, (uint32_t)-(int32_t)(h->rlen - h->rpos), 0, 0, NULL);
    h->rpos = h->rlen = 0;
}

/* Seek(): returns the old position, as the program sees it */
static int32_t hd_seek(hfile_t *h, int32_t off, int32_t mode)
{
    hf_flush(h);
    int32_t ahead = h->interactive ? 0 : (int32_t)(h->rlen - h->rpos);
    if (mode == 0) off -= ahead;                   /* OFFSET_CURRENT */
    int32_t r = hd_pkt(h->port, ACTION_SEEK, h->arg1, (uint32_t)off, (uint32_t)mode, 0, NULL);
    if (r == -1) return -1;
    h->rpos = h->rlen = 0;
    return r - ahead;
}

static void hd_close(hfile_t *h)
{
    if (h->port) hd_pkt(h->port, ACTION_END, h->arg1, 0, 0, 0, NULL);
    if (h->gbuf) mem_free(h->gbuf, BUFSZ);
    free(h->aname);
}

/* ---- the dos.library calls, when a handler serves them ---- */

#define HD_NAMECALL(c, gname, x) \
    hdn_t x; { int r_ = hd_name(gname, &x); if (!r_) return 0; if (r_ < 0) { D(0) = 0; return 1; } }

static int hd_Lock(cpu_t *c)
{
    HD_NAMECALL(c, D(1), x);
    D(0) = (uint32_t)hd_pkt(x.port, ACTION_LOCATE_OBJECT, x.lock, MKBADDR(x.bname), D(2), 0, NULL);
    hd_name_end(&x);
    return 1;
}

static int hd_UnLock(cpu_t *c)
{
    uint32_t p = hd_lock_port(D(1));
    if (!p) return 0;
    hd_pkt(p, ACTION_FREE_LOCK, D(1), 0, 0, 0, NULL);
    D(0) = DOSTRUE;
    return 1;
}

static __attribute__((noinline)) uint32_t hd_duplock(uint32_t lock)
{
    uint32_t p = hd_lock_port(lock);
    return p ? (uint32_t)hd_pkt(p, ACTION_COPY_DIR, lock, 0, 0, 0, NULL) : 0;
}

static int hd_DupLock(cpu_t *c)
{
    if (!hd_lock_port(D(1))) return 0;
    D(0) = hd_duplock(D(1));
    return 1;
}

static int hd_ParentDir(cpu_t *c)
{
    uint32_t p = hd_lock_port(D(1));
    if (!p) return 0;
    D(0) = (uint32_t)hd_pkt(p, ACTION_PARENT, D(1), 0, 0, 0, NULL);
    return 1;
}

static int hd_SameLock(cpu_t *c)
{
    uint32_t p1 = hd_lock_port(D(1)), p2 = hd_lock_port(D(2));
    if (!p1 && !p2) return 0;
    if (p1 != p2) { D(0) = (uint32_t)-1; return 1; }       /* LOCK_DIFFERENT */
    uint32_t a = BADDR(D(1)), b = BADDR(D(2));
    D(0) = rd32(a + 4) == rd32(b + 4) && rd32(a + 16) == rd32(b + 16) ? 0 : 1;   /* LOCK_SAME / LOCK_SAME_VOLUME */
    return 1;
}

static int hd_Examine(cpu_t *c)
{
    uint32_t p = hd_lock_port(D(1));
    if (!p) return 0;
    memset(H(D(2)), 0, FIB_SIZE);
    D(0) = (uint32_t)hd_pkt(p, ACTION_EXAMINE_OBJECT, D(1), MKBADDR(D(2)), 0, 0, NULL);
    if (D(0)) fib_to_c(D(2));
    return 1;
}

static int hd_ExNext(cpu_t *c)
{
    uint32_t p = hd_lock_port(D(1));
    if (!p) return 0;
    fib_to_b(D(2));
    D(0) = (uint32_t)hd_pkt(p, ACTION_EXAMINE_NEXT, D(1), MKBADDR(D(2)), 0, 0, NULL);
    fib_to_c(D(2));
    return 1;
}

/* ExAll() on a handler's directory, with ExNext: eac_LastKey keeps our
 * FileInfoBlock, bit 0 set when its entry did not fit the last buffer */
static int hd_ExAll(cpu_t *c)
{
    uint32_t p = hd_lock_port(D(1));
    if (!p) return 0;
    uint32_t lock = D(1), buf = D(2), size = D(3), type = D(4), eac = D(5);
    if (type < 1 || type > 7) { fail(c, ERROR_BAD_NUMBER); return 1; }
    uint32_t key = rd32(eac + 4), fib = key & ~3u;
    int pending = key & 1;
    if (!fib) {
        fib = mem_alloc(FIB_SIZE, MEMF_PUBLIC | MEMF_CLEAR);
        if (!hd_pkt(p, ACTION_EXAMINE_OBJECT, lock, MKBADDR(fib), 0, 0, NULL)) {
            uint32_t e = rd32(cur_proc() + PR_RESULT2);
            mem_free(fib, FIB_SIZE);
            wr32(eac, 0);
            fail(c, e);
            return 1;
        }        fib_to_c(fib);
    }
    static const uint32_t esize[8] = { 0, 8, 12, 16, 20, 32, 36, 40 };
    uint32_t matchstr = rd32(eac + 8);
    char *pat = matchstr ? host_str(matchstr) : NULL;
    uint32_t pos = buf, prev = 0, count = 0;
    int more = 1;
    for (;;) {
        if (!pending) {
            fib_to_b(fib);
            int ok = hd_pkt(p, ACTION_EXAMINE_NEXT, lock, MKBADDR(fib), 0, 0, NULL) != 0;
            fib_to_c(fib);
            if (!ok) { more = 0; break; }
        }
        pending = 0;
        char nm[108], cm[80];
        for (uint32_t k = 0; k < 107; k++) if (!(nm[k] = (char)rd8(fib + 8 + k))) break;
        nm[107] = 0;
        for (uint32_t k = 0; k < 79; k++) if (!(cm[k] = (char)rd8(fib + 144 + k))) break;
        cm[79] = 0;
        extern int amiga_match(const char *pat, const char *s, int nocase);
        if (pat && !amiga_match(pat, nm, 1)) continue;
        uint32_t nl = (uint32_t)strlen(nm), cl = (uint32_t)strlen(cm);
        uint32_t need = (esize[type] + nl + 1 + (type >= 6 ? cl + 1 : 0) + 3) & ~3u;
        if (pos + need > buf + size) { pending = 1; break; }
        memset(H(pos), 0, need);
        uint32_t name = pos + esize[type];
        guest_strncpy(name, nm, nl + 1);
        wr32(pos + 4, name);
        if (type >= 2) wr32(pos + 8, rd32(fib + 4));
        if (type >= 3) wr32(pos + 12, rd32(fib + 124));
        if (type >= 4) wr32(pos + 16, rd32(fib + 116));
        if (type >= 5) { wr32(pos + 20, rd32(fib + 132)); wr32(pos + 24, rd32(fib + 136)); wr32(pos + 28, rd32(fib + 140)); }
        if (type >= 6) { guest_strncpy(name + nl + 1, cm, cl + 1); wr32(pos + 32, name + nl + 1); }
        if (type >= 7) { wr16(pos + 36, rd16(fib + 224)); wr16(pos + 38, rd16(fib + 226)); }
        if (prev) wr32(prev, pos);
        prev = pos;
        pos += need;
        count++;
    }
    free(pat);
    wr32(eac, count);
    if (!more) {
        mem_free(fib, FIB_SIZE);
        wr32(eac + 4, 0);
        fail(c, ERROR_NO_MORE_ENTRIES);
    } else if (!count) {                           /* not even one entry fits */
        mem_free(fib, FIB_SIZE);
        wr32(eac + 4, 0);
        fail(c, ERROR_NO_FREE_STORE);
    } else {
        wr32(eac + 4, fib | (uint32_t)pending);
        D(0) = DOSTRUE;
    }
    return 1;
}

static int hd_ExAllEnd(cpu_t *c)
{
    if (!hd_lock_port(D(1))) return 0;
    uint32_t fib = rd32(D(5) + 4) & ~3u;
    if (fib) mem_free(fib, FIB_SIZE);
    wr32(D(5) + 4, 0);
    return 1;
}

static int hd_Info(cpu_t *c)
{
    uint32_t p = hd_lock_port(D(1));
    if (!p) return 0;
    memset(H(D(2)), 0, 36);
    D(0) = (uint32_t)hd_pkt(p, ACTION_INFO, D(1), MKBADDR(D(2)), 0, 0, NULL);
    return 1;
}

/* the full name of a handler's lock: its parents up to the volume */
static int hd_lock_name(uint32_t lock, char *out, size_t max)
{
    uint32_t p = hd_lock_port(lock);
    uint32_t fib = mem_alloc(FIB_SIZE, MEMF_PUBLIC | MEMF_CLEAR);
    char path[1024] = "";
    uint32_t l = hd_duplock(lock);
    int ok = l != 0;
    while (l) {
        if (!hd_pkt(p, ACTION_EXAMINE_OBJECT, l, MKBADDR(fib), 0, 0, NULL)) { ok = 0; hd_pkt(p, ACTION_FREE_LOCK, l, 0, 0, 0, NULL); break; }
        fib_to_c(fib);
        char nm[108], tmp[1024];
        for (uint32_t k = 0; k < 107; k++) if (!(nm[k] = (char)rd8(fib + 8 + k))) break;
        nm[107] = 0;
        uint32_t parent = (uint32_t)hd_pkt(p, ACTION_PARENT, l, 0, 0, 0, NULL);
        hd_pkt(p, ACTION_FREE_LOCK, l, 0, 0, 0, NULL);
        if (!parent) snprintf(tmp, sizeof tmp, "%s:%s", nm, path);
        else snprintf(tmp, sizeof tmp, "%s%s%s", nm, *path ? "/" : "", path);
        snprintf(path, sizeof path, "%s", tmp);
        l = parent;
    }
    mem_free(fib, FIB_SIZE);
    if (!ok) return 0;
    if (strlen(path) + 1 > max) { dos_ioerr_set(ERROR_LINE_TOO_LONG); return 0; }
    snprintf(out, max, "%s", path);
    dos_ioerr_set(0);
    return 1;
}

static int hd_NameFromLock(cpu_t *c)
{
    if (!hd_lock_port(D(1))) return 0;
    char out[1024];
    if (!hd_lock_name(D(1), out, D(3) < sizeof out ? D(3) : sizeof out)) { D(0) = 0; return 1; }
    guest_strncpy(D(2), out, D(3));
    D(0) = DOSTRUE;
    return 1;
}

static int hd_NameFromFH(cpu_t *c, hfile_t *h)
{
    if (!h || !h->port) return 0;
    uint32_t l = (uint32_t)hd_pkt(h->port, ACTION_COPY_DIR_FH, h->arg1, 0, 0, 0, NULL);
    char out[1024];
    int ok = l && hd_lock_name(l, out, D(3) < sizeof out ? D(3) : sizeof out);
    if (l) hd_pkt(h->port, ACTION_FREE_LOCK, l, 0, 0, 0, NULL);
    if (!ok && h->aname) { snprintf(out, sizeof out, "%s", h->aname); ok = 1; }
    if (ok) guest_strncpy(D(2), out, D(3));
    D(0) = ok ? DOSTRUE : 0;
    return 1;
}

static int hd_fh_call(cpu_t *c, hfile_t *h, uint32_t action, uint32_t a2, uint32_t a3)
{
    if (!h || !h->port) return 0;
    hf_flush(h);
    D(0) = (uint32_t)hd_pkt(h->port, action, h->arg1, a2, a3, 0, NULL);
    return 1;
}

static int hd_ExamineFH(cpu_t *c, hfile_t *h)
{
    if (!h || !h->port) return 0;
    memset(H(D(2)), 0, FIB_SIZE);
    hd_fh_call(c, h, ACTION_EXAMINE_FH, MKBADDR(D(2)), 0);
    if (D(0)) fib_to_c(D(2));
    return 1;
}

static int hd_OpenFromLock(cpu_t *c)
{
    uint32_t p = hd_lock_port(D(1));
    if (!p) return 0;
    D(0) = hd_open(p, D(1), 0, 0, ACTION_FH_FROM_LOCK, NULL);
    return 1;
}

static int hd_CreateDir(cpu_t *c)
{
    HD_NAMECALL(c, D(1), x);
    D(0) = (uint32_t)hd_pkt(x.port, ACTION_CREATE_DIR, x.lock, MKBADDR(x.bname), 0, 0, NULL);
    hd_name_end(&x);
    return 1;
}

static int hd_DeleteFile(cpu_t *c)
{
    HD_NAMECALL(c, D(1), x);
    D(0) = hd_pkt(x.port, ACTION_DELETE_OBJECT, x.lock, MKBADDR(x.bname), 0, 0, NULL) ? DOSTRUE : 0;
    hd_name_end(&x);
    return 1;
}

static int hd_Rename(cpu_t *c)
{
    if (!nmounts) return 0;
    hdn_t x, y;
    int r1 = hd_name(D(1), &x), r2 = hd_name(D(2), &y);
    if (!r1 && !r2) return 0;
    if (r1 > 0 && r2 > 0 && x.port == y.port)
        D(0) = hd_pkt(x.port, ACTION_RENAME_OBJECT, x.lock, MKBADDR(x.bname), y.lock, MKBADDR(y.bname), NULL) ? DOSTRUE : 0;
    else {
        D(0) = 0;
        if (r1 >= 0 && r2 >= 0) dos_ioerr_set(ERROR_RENAME_ACROSS_DEVICES);
    }
    if (r1 > 0) hd_name_end(&x);
    if (r2 > 0) hd_name_end(&y);
    return 1;
}

static int hd_SetProtection(cpu_t *c)
{
    HD_NAMECALL(c, D(1), x);
    D(0) = hd_pkt(x.port, ACTION_SET_PROTECT, 0, x.lock, MKBADDR(x.bname), D(2), NULL) ? DOSTRUE : 0;
    hd_name_end(&x);
    return 1;
}

static int hd_SetComment(cpu_t *c)
{
    HD_NAMECALL(c, D(1), x);
    char *cm = host_str(D(2));
    uint32_t bc = hd_bstr(cm);
    D(0) = hd_pkt(x.port, ACTION_SET_COMMENT, 0, x.lock, MKBADDR(x.bname), MKBADDR(bc), NULL) ? DOSTRUE : 0;
    hd_bfree(bc);
    free(cm);
    hd_name_end(&x);
    return 1;
}

static int hd_SetFileDate(cpu_t *c)
{
    HD_NAMECALL(c, D(1), x);
    D(0) = hd_pkt(x.port, ACTION_SET_DATE, 0, x.lock, MKBADDR(x.bname), D(2), NULL) ? DOSTRUE : 0;
    hd_name_end(&x);
    return 1;
}

static int hd_IsFileSystem(cpu_t *c)
{
    HD_NAMECALL(c, D(1), x);
    D(0) = hd_pkt(x.port, ACTION_IS_FILESYSTEM, 0, 0, 0, 0, NULL) ? DOSTRUE : 0;
    hd_name_end(&x);
    return 1;
}

/* Open() of a name a handler serves: 0 = not one, else the result (or -1: failed) */
static uint32_t hd_open_name(const char *aname, int mode, int *handled)
{
    uint32_t port, lock;
    *handled = 0;
    int r = hd_route(aname, &port, &lock);
    if (!r) return 0;
    *handled = 1;
    if (r < 0) return 0;
    uint32_t b = hd_bstr(aname);
    uint32_t fh = hd_open(port, lock, MKBADDR(b), mode, 0, aname);
    hd_bfree(b);
    return fh;
}

/* the whole contents of a file a handler serves (malloc'd); *handled = 0
 * when the name is not a handler's */
static uint8_t *hd_slurp(const char *aname, size_t *len, int *handled, int *err)
{
    *len = 0;
    *err = 0;
    uint32_t fh = hd_open_name(aname, MODE_OLDFILE, handled);
    if (!*handled) return NULL;
    if (!fh) {
        *err = (int)rd32(cur_proc() + PR_RESULT2);
        if (!*err) *err = ERROR_OBJECT_NOT_FOUND;
        return NULL;
    }
    hfile_t *h = hf_get(fh);
    size_t cap = 65536, n = 0;
    uint8_t *b = malloc(cap);
    for (;;) {
        if (n + 32768 > cap) { cap *= 2; b = realloc(b, cap); }
        int32_t r = hd_read_raw(h, b + n, 32768);
        if (r <= 0) break;
        n += (size_t)r;
    }
    hf_close(h);
    *len = n;
    return b;
}

/* write a whole file through a handler: 1 done, 0 failed, -1 not a handler's name */
static int hd_spill(const char *aname, const uint8_t *p, size_t n)
{
    int handled = 0;
    uint32_t fh = hd_open_name(aname, MODE_NEWFILE, &handled);
    if (!handled) return -1;
    if (!fh) return 0;
    hfile_t *h = hf_get(fh);
    hd_write_host(h, p, n);
    hf_close(h);
    return 1;
}

/* a handler's lock on aname, 0 if it is not a handler's or not there */
static uint32_t hd_lock_name_of(const char *aname, uint32_t *port)
{
    uint32_t lock;
    if (hd_route(aname, port, &lock) <= 0) return 0;
    uint32_t b = hd_bstr(aname);
    uint32_t l = (uint32_t)hd_pkt(*port, ACTION_LOCATE_OBJECT, lock, MKBADDR(b), (uint32_t)SHARED_LOCK, 0, NULL);
    hd_bfree(b);
    return l;
}

/* Examine name in a handler's directory into fib (MatchFirst/MatchNext) */
static int hd_examine_in(uint32_t port, uint32_t dir, const char *name, uint32_t fib)
{
    uint32_t b = hd_bstr(name);
    uint32_t l = (uint32_t)hd_pkt(port, ACTION_LOCATE_OBJECT, dir, MKBADDR(b), (uint32_t)SHARED_LOCK, 0, NULL);
    hd_bfree(b);
    if (!l) return 0;
    uint32_t t = mem_alloc(FIB_SIZE, MEMF_PUBLIC | MEMF_CLEAR);   /* a BPTR needs it aligned */
    int ok = hd_pkt(port, ACTION_EXAMINE_OBJECT, l, MKBADDR(t), 0, 0, NULL) != 0;
    hd_pkt(port, ACTION_FREE_LOCK, l, 0, 0, 0, NULL);
    if (ok) { fib_to_c(t); memcpy(H(fib), H(t), FIB_SIZE); }
    mem_free(t, FIB_SIZE);
    return ok;
}

/* the directory of a file a handler serves, locked */
static __attribute__((noinline)) uint32_t hd_parent_lock(const char *aname)
{
    uint32_t port = 0, l = hd_lock_name_of(aname, &port);
    if (!l) return 0;
    uint32_t p = (uint32_t)hd_pkt(port, ACTION_PARENT, l, 0, 0, 0, NULL);
    hd_pkt(port, ACTION_FREE_LOCK, l, 0, 0, 0, NULL);
    return p;
}

static int hd_exists(const char *aname)
{
    uint32_t port = 0, l = hd_lock_name_of(aname, &port);
    if (!l) return 0;
    hd_pkt(port, ACTION_FREE_LOCK, l, 0, 0, 0, NULL);
    return 1;
}

/* UnLock() of our locks and of a handler's */
static void any_unlock(uint32_t l)
{
    uint32_t p = hd_lock_port(l);
    if (p) hd_pkt(p, ACTION_FREE_LOCK, l, 0, 0, 0, NULL);
    else lk_free(l);
}

/* ---- GetDeviceProc(), DeviceProc() ---- */

static int hd_GetDeviceProc(cpu_t *c)
{
    if (D(2)) { mem_free(D(2), 16); fail(c, ERROR_NO_MORE_ENTRIES); return 1; }   /* no multi-directory assigns */
    char *name = host_str(D(1));
    uint32_t port = 0, lock = 0, dn = 0;
    int r = hd_route(name, &port, &lock);
    if (r < 0) { free(name); D(0) = 0; return 1; }
    if (r > 0) {
        const char *colon = strchr(name, ':');
        int i = colon && colon != name ? hd_find(name, (size_t)(colon - name)) : -1;
        if (i >= 0) dn = mounts[i].dn;
    } else {
        char *h = amiga_to_host(name, cur_dir_host());
        if (!h) { free(name); D(0) = 0; return 1; }
        free(h);
        port = dummy_port;
    }
    free(name);
    uint32_t dvp = mem_alloc(16, MEMF_PUBLIC | MEMF_CLEAR);
    wr32(dvp, port);
    wr32(dvp + 4, lock);
    wr32(dvp + 12, dn);
    D(0) = dvp;
    return 1;
}

NATIVE(dos_GetDeviceProc) { hd_GetDeviceProc(c); return 0; }
NATIVE(dos_FreeDeviceProc) { if (D(1)) mem_free(D(1), 16); return 0; }

NATIVE(dos_DeviceProc)
{
    char *name = host_str(D(1));
    uint32_t port = 0, lock = 0;
    int r = hd_route(name, &port, &lock);
    D(0) = r > 0 ? port : r < 0 ? 0 : dummy_port;
    if (r > 0) dos_ioerr_set(lock);               /* the assign's lock, as AmigaDOS does */
    free(name);
    return 0;
}

/* ---- the DosList entries of handlers ---- */

static char *hd_handler_path(const char *value, const char *dir)
{
    char *hp = amiga_to_host(value, dir ? dir : cur_dir_host());
    if (hp && is_file(hp)) return hp;
    free(hp);
    if (dir) {
        const char *fp = strrchr(value, '/');
        if (!fp) fp = strrchr(value, ':');
        fp = fp ? fp + 1 : value;
        char buf[PATH_MAX];
        snprintf(buf, sizeof buf, "%s/%s", dir, fp);
        if (is_file(buf)) return strdup(buf);
    }
    return handler_command(value);                 /* on a disk: L:Queue-Handler loaded from it */
}

static int hd_add(uint32_t dn, char *handler)
{
    char *name = dn_name(dn);
    int dup = hd_find(name, strlen(name)) >= 0;
    free(name);
    if (dup) { dos_ioerr_set(ERROR_OBJECT_EXISTS); free(handler); return 0; }
    if (nmounts == MAXMOUNT) { dos_ioerr_set(ERROR_NO_FREE_STORE); free(handler); return 0; }
    mounts[nmounts].dn = dn;
    mounts[nmounts].handler = handler;
    mounts[nmounts].failed = 0;
    mounts[nmounts].image = NULL;
    mounts[nmounts].devdn = 0;
    mounts[nmounts].imgoff = 0;
    nmounts++;
    return 1;
}

static uint32_t hd_make_entry(const char *name, int type)
{
    uint32_t e = mem_alloc(DOE_SIZE, MEMF_PUBLIC | MEMF_CLEAR);
    size_t n = strlen(name);
    if (n && name[n - 1] == ':') n--;
    if (n > 254) n = 254;
    wr32(e + 4, (uint32_t)type);
    wr8(e + DOL_SIZE, (uint32_t)n);
    for (size_t k = 0; k < n; k++) wr8(e + DOL_SIZE + 1 + (uint32_t)k, (unsigned char)name[k]);
    wr32(e + 40, MKBADDR(e + DOL_SIZE));
    return e;
}

NATIVE(dos_MakeDosEntry)
{
    char *name = host_str(D(1));
    D(0) = hd_make_entry(name, (int)(int32_t)D(2));
    free(name);
    return 0;
}

NATIVE(dos_FreeDosEntry)
{
    uint32_t e = D(1);
    if (e && rd32(e + 40) == MKBADDR(e + DOL_SIZE)) mem_free(e, DOE_SIZE);
    return 0;
}

NATIVE(dos_AddDosEntry)
{
    uint32_t e = D(1);
    char *handler = NULL;
    if ((int32_t)rd32(e + 4) == DLT_DEVICE && !rd32(e + 8) && !rd32(e + 32) && rd32(e + 16)) {
        char *hn = host_bstr(rd32(e + 16));
        handler = hd_handler_path(hn, NULL);
        if (!handler) warn("AddDosEntry: handler %s not found", hn);
        free(hn);
    }
    D(0) = hd_add(e, handler) ? DOSTRUE : 0;
    return 0;
}

NATIVE(dos_RemDosEntry)
{
    D(0) = 0;
    for (int i = 0; i < nmounts; i++) {
        if (mounts[i].dn != D(1)) continue;
        free(mounts[i].handler);
        free(mounts[i].image);
        mounts[i] = mounts[--nmounts];
        D(0) = DOSTRUE;
        break;
    }
    return 0;
}

static uint32_t hd_mount_dn(int i) { return mounts[i].dn; }

/* an assign to a handler's directory goes: removed, or now a host directory */
static void hd_unassign(const char *name)
{
    int i = nmounts ? hd_find(name, strlen(name)) : -1;
    if (i < 0) return;
    uint32_t e = mounts[i].dn, old = rd32(e + 12);
    if ((int32_t)rd32(e + 4) != DLT_DIRECTORY) return;
    if (old && hd_lock_port(old)) hd_pkt(hd_lock_port(old), ACTION_FREE_LOCK, old, 0, 0, 0, NULL);
    free(mounts[i].handler);
    free(mounts[i].image);
    mounts[i] = mounts[--nmounts];
    if (rd32(e + 40) == MKBADDR(e + DOL_SIZE)) mem_free(e, DOE_SIZE);
}

/* AssignLock() to a lock of a handler */
static int hd_assign_lock(const char *name, uint32_t lock)
{
    if (!hd_lock_port(lock)) return 0;
    int i = hd_find(name, strlen(name));
    if (i >= 0) {
        if ((int32_t)rd32(mounts[i].dn + 4) != DLT_DIRECTORY) return 1;
        uint32_t old = rd32(mounts[i].dn + 12);
        if (old) hd_pkt(hd_lock_port(old), ACTION_FREE_LOCK, old, 0, 0, 0, NULL);
        wr32(mounts[i].dn + 8, rd32(BADDR(lock) + 12));   /* perhaps on another disk now (FONTS: from the hard disk to a floppy) */
        wr32(mounts[i].dn + 12, lock);
        return 1;
    }
    uint32_t e = hd_make_entry(name, DLT_DIRECTORY);
    wr32(e + 8, rd32(BADDR(lock) + 12));
    wr32(e + 12, lock);
    hd_add(e, NULL);
    return 1;
}

/* the handler entries after the assigns in the DosList */
static void hd_dl_append(uint32_t prev)
{
    for (int i = 0; i < nmounts; i++) {
        wr32(prev, MKBADDR(mounts[i].dn));
        prev = mounts[i].dn;
    }
    wr32(prev, 0);
}

/* ---- mounting ---- */

/* the next token of a MountList / DOSDrivers file: a word, a quoted string, '=' or '#' */
static int mnt_token(const char **pp, char *out, size_t max, int *quoted)
{
    const char *p = *pp;
    *quoted = 0;
    for (;;) {
        while (*p && (isspace((unsigned char)*p) || *p == ';')) p++;
        if (p[0] == '/' && p[1] == '*') {
            const char *e = strstr(p + 2, "*/");
            p = e ? e + 2 : p + strlen(p);
            continue;
        }
        break;
    }
    if (!*p) { *pp = p; return 0; }
    size_t n = 0;
    if (*p == '=' || *p == '#') { out[n++] = *p++; }
    else if (*p == '"') {
        *quoted = 1;
        p++;
        while (*p && *p != '"' && *p != '\n') { if (n < max - 1) out[n++] = *p; p++; }
        if (*p == '"') p++;
    } else {
        while (*p && !isspace((unsigned char)*p) && *p != '=' && *p != ';' && !(p[0] == '/' && p[1] == '*')) {
            if (n < max - 1) out[n++] = *p;
            p++;
        }
    }
    out[n] = 0;
    *pp = p;
    return 1;
}

static int32_t mnt_number(const char *s)
{
    if (*s == '$') return (int32_t)strtoul(s + 1, NULL, 16);
    return (int32_t)strtol(s, NULL, 0);
}

/* Mount device 'dev' from 'file': a DOSDrivers file (key = value lines), a
 * MountList (entries "NAME: ... #") or the handler program itself.
 * Returns 0, or an AmigaDOS error code (and says why on stderr). */
int dos_mount(const char *dev, const char *file)
{
    char name[64];
    snprintf(name, sizeof name, "%s", dev);
    size_t nl = strlen(name);
    if (nl && name[nl - 1] == ':') name[--nl] = 0;
    if (!nl) return ERROR_BAD_NUMBER;
    if (hd_find(name, nl) >= 0) return ERROR_OBJECT_EXISTS;
    if (afs_is_image(file)) return afs_mount(name, file);   /* an ADF or HDF */
    FILE *f = fopen(file, "rb");
    if (!f) { warn("Mount %s: %s not found", name, file); return ERROR_OBJECT_NOT_FOUND; }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *text = malloc((size_t)sz + 1);
    size_t got = fread(text, 1, (size_t)sz, f);
    fclose(f);
    text[got] = 0;
    char dir[PATH_MAX];
    snprintf(dir, sizeof dir, "%s", file);
    char *sl = strrchr(dir, '/');
    if (sl) *sl = 0; else snprintf(dir, sizeof dir, ".");
    char real[PATH_MAX];
    if (realpath(dir, real)) snprintf(dir, sizeof dir, "%s", real);

    char *handler = NULL, hvalue[256] = "", startup[256] = "";
    int32_t stack = 4096, pri = 5, globvec = -1, startnum = 0, filesys = 0, found = 0, headers = 0, inentry = 0;
    if (got >= 4 && !memcmp(text, "\0\0\x03\xF3", 4)) {          /* the handler program itself */
        handler = realpath(file, NULL);
        found = 1;
    } else {
        const char *p = text;
        char tok[256], key[256], val[256];
        int q;
        int use = 1;                               /* the keys of a DOSDrivers file apply */
        while (mnt_token(&p, tok, sizeof tok, &q)) {
            size_t tl = strlen(tok);
            if (!q && !strcmp(tok, "#")) { inentry = 0; use = 0; continue; }
            if (!q && tl > 1 && tok[tl - 1] == ':') {
                /* "NAME:" starts a MountList entry, unless it is a value (Handler = L:x) */
                const char *save = p;
                char nx[256];
                int q2;
                if (!mnt_token(&p, nx, sizeof nx, &q2) || strcmp(nx, "=") || q2) {
                    p = save;
                    if (!headers) found = 0;
                    headers = 1;
                    inentry = 1;
                    tok[tl - 1] = 0;
                    use = !strcasecmp(tok, name);
                    if (use) found = 1;
                    continue;
                }
                p = save;
            }
            snprintf(key, sizeof key, "%s", tok);
            const char *save = p;
            char eq[8];
            int q2;
            if (!mnt_token(&p, eq, sizeof eq, &q2) || strcmp(eq, "=")) { p = save; continue; }
            if (!mnt_token(&p, val, sizeof val, &q)) break;
            if (headers && !inentry) continue;
            if (!use) continue;
            if (!headers) found = 1;
            if (!strcasecmp(key, "Handler") || !strcasecmp(key, "EHandler")) snprintf(hvalue, sizeof hvalue, "%s", val);
            else if (!strcasecmp(key, "FileSystem")) filesys = 1;
            else if (!strcasecmp(key, "Stack") || !strcasecmp(key, "StackSize")) stack = mnt_number(val);
            else if (!strcasecmp(key, "Priority")) pri = mnt_number(val);
            else if (!strcasecmp(key, "GlobVec")) globvec = mnt_number(val);
            else if (!strcasecmp(key, "Startup")) {
                if (q || !(isdigit((unsigned char)val[0]) || val[0] == '-' || val[0] == '$')) snprintf(startup, sizeof startup, "%s", val);
                else { startnum = mnt_number(val); startup[0] = 0; }
            }
        }
        if (*hvalue) {
            handler = hd_handler_path(hvalue, dir);
            if (!handler) { warn("Mount %s: handler %s not found", name, hvalue); free(text); return ERROR_OBJECT_NOT_FOUND; }
        }
    }
    free(text);
    if (!found) { warn("Mount %s: no entry for %s: in %s", name, name, file); return ERROR_OBJECT_NOT_FOUND; }
    if (!handler) {
        warn("Mount %s: %s", name, filesys ? "file systems (FileSystem =) are not supported, only handlers (Handler =)"
                                           : "no Handler = in the mount entry");
        return ERROR_OBJECT_WRONG_TYPE;
    }
    uint32_t dn = hd_make_entry(name, DLT_DEVICE);
    wr32(dn + 16, guest_bstr(*hvalue ? hvalue : handler));   /* dn_Handler */
    wr32(dn + 20, (uint32_t)stack);
    wr32(dn + 24, (uint32_t)pri);
    wr32(dn + 28, *startup ? guest_bstr(startup) : (uint32_t)startnum);
    wr32(dn + 36, (uint32_t)globvec);
    if (!hd_add(dn, handler)) return (int)rd32(cur_proc() + PR_RESULT2);
    return 0;
}

static int img_name_cmp(const void *a, const void *b) { return strcasecmp(*(char *const *)a, *(char *const *)b); }

/* Every ADF and HDF in a host directory (Work:) becomes a disk, as if it
 * were in a drive: ADFs in the first free DF0:..DF9:, HDFs in DH0:..DH9:,
 * in alphabetical order. Images already mounted (-M), files that are not
 * AmigaDOS disks (games with their own format) and a second disk with the
 * name of one already in a drive are left out. */
int dos_automount_dir(const char *dir)
{
    DIR *d = opendir(dir);
    if (!d) return 0;
    char **names = NULL;
    size_t n = 0, cap = 0;
    struct dirent *de;
    while ((de = readdir(d))) {
        size_t l = strlen(de->d_name);
        if (l < 5 || de->d_name[0] == '.') continue;
        const char *ext = de->d_name + l - 4;
        if (strcasecmp(ext, ".adf") && strcasecmp(ext, ".hdf")) continue;
        if (n == cap) { cap = cap ? cap * 2 : 16; names = realloc(names, cap * sizeof *names); }
        names[n++] = strdup(de->d_name);
    }
    closedir(d);
    if (n) qsort(names, n, sizeof *names, img_name_cmp);
    int mounted = 0;
    for (size_t k = 0; k < n; k++) {
        char path[PATH_MAX];
        snprintf(path, sizeof path, "%s/%s", dir, names[k]);
        char *real = realpath(path, NULL);
        int dup = !real;
        for (int i = 0; i < nmounts && !dup; i++) if (mounts[i].image && !strcmp(mounts[i].image, real)) dup = 1;
        free(real);
        if (dup || !is_file(path) || !afs_is_image(path)) continue;
        char vn[32];
        if (!afs_image_volname(path, vn, sizeof vn)) continue;
        if (hd_find(vn, strlen(vn)) >= 0) {       /* two disks with one name: the first one only */
            warn("%s: a disk named %s is already in a drive; not mounted", names[k], vn);
            continue;
        }
        int hdf = !strcasecmp(names[k] + strlen(names[k]) - 4, ".hdf");
        char dev[8];
        int u;
        for (u = 0; u < 10; u++) {
            snprintf(dev, sizeof dev, "%s%d", hdf ? "DH" : "DF", u);
            if (hd_find(dev, strlen(dev)) < 0) break;
        }
        if (u == 10) continue;
        if (!afs_mount(dev, path)) mounted++;
    }
    for (size_t k = 0; k < n; k++) free(names[k]);
    free(names);
    return mounted;
}

/* the Mount command of the shell: Mount DEV: [FROM file] */
static int32_t builtin_mount(const char *args, uint32_t out)
{
    char dev[64] = "", from[PATH_MAX] = "", word[PATH_MAX];
    const char *p = args;
    int want_from = 0;
    while (*p) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        size_t n = 0;
        int q = *p == '"';
        if (q) p++;
        while (*p && (q ? *p != '"' : (*p != ' ' && *p != '\t')) && n < sizeof word - 1) word[n++] = *p++;
        if (q && *p == '"') p++;
        word[n] = 0;
        if (want_from) { snprintf(from, sizeof from, "%s", word); want_from = 0; }
        else if (!strcasecmp(word, "FROM")) want_from = 1;
        else if (!*dev) snprintf(dev, sizeof dev, "%.63s", word);
    }
    if (!*dev) { out_str(out, "Mount: device name missing\n"); return 20; }
    char bare[64];
    snprintf(bare, sizeof bare, "%s", dev);
    if (strchr(bare, ':')) *strchr(bare, ':') = 0;
    char *host = NULL;
    if (*from) host = amiga_to_host(from, cur_dir_host());
    else {
        char cand[4][PATH_MAX];
        snprintf(cand[0], PATH_MAX, "DEVS:DOSDrivers/%s", bare);
        snprintf(cand[1], PATH_MAX, "SYS:Storage/DOSDrivers/%s", bare);
        snprintf(cand[2], PATH_MAX, "DEVS:MountList");
        snprintf(cand[3], PATH_MAX, "SYS:Devs/MountList");
        for (int k = 0; k < 4 && !host; k++) {
            char *h = amiga_to_host(cand[k], cur_dir_host());
            if (h && is_file(h)) host = h; else free(h);
        }
    }
    if (!host) { out_str(out, "Mount: no mount entry found\n"); return 20; }
    int e = dos_mount(dev, host);
    free(host);
    if (e) {
        char msg[200], ft[80];
        fault_text((uint32_t)e, ft, sizeof ft);
        snprintf(msg, sizeof msg, "Mount: %s: %s\n", bare, ft);
        out_str(out, msg);
        dos_ioerr_set((uint32_t)e);
        return 20;
    }
    return 0;
}

static const native_def_t dos_handler_natives[] = {
    { "DeviceProc", dos_DeviceProc }, { "GetDeviceProc", dos_GetDeviceProc }, { "FreeDeviceProc", dos_FreeDeviceProc },
    { "MakeDosEntry", dos_MakeDosEntry }, { "FreeDosEntry", dos_FreeDosEntry },
    { "AddDosEntry", dos_AddDosEntry }, { "RemDosEntry", dos_RemDosEntry },
    { 0, 0 }
};
