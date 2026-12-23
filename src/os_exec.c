/* exec.library, implemented natively. */
#include "os.h"
#include <stdlib.h>
#include <unistd.h>
#include <signal.h>
#include <time.h>

uint32_t g_execbase, g_this_task;
volatile int g_sigint;

#define EB_THISTASK 276
#define EB_IDNEST 294
#define EB_TDNEST 295
#define EB_ATTNFLAGS 296
#define EB_DEVICELIST 350
#define EB_LIBLIST 378
#define EB_RESLIST 336
#define EB_PORTLIST 392
#define EB_SEMLIST 532

uint32_t exec_this_task(void) { return g_this_task; }

/* ------------------------------------------------------------------ */
/* Signals                                                             */

void os_check_break(void)
{
    if (g_sigint && g_this_task) {
        g_sigint = 0;
        exec_signal(exec_main_task(), SIGBREAKF_CTRL_C);
    }
}

uint32_t exec_wait(cpu_t *c, uint32_t mask)
{
    for (;;) {
        os_check_break();
        exec_timer_poll();
        uint32_t t = g_this_task, r = rd32(t + TC_SIGRECVD);
        if (r & mask) {
            wr32(t + TC_SIGRECVD, r & ~mask);
            return r & mask;
        }
        if (exec_mt_active()) { exec_block(mask, 0); continue; }   /* other tasks run meanwhile */
        uint64_t tw = exec_timer_wait_us();
        int ms = tw ? (int)((tw + 999) / 1000) : 20;
        if (ms > 20) ms = 20;
        if (g_gui_pump) {     /* windows are open: their input can send the signal */
            dos_flush_all();
            g_gui_pump(ms);
            continue;
        }
        if (!tw && !(mask & 0xF000))
            guru(c, "Wait($%08x): the program waits for signals that can never arrive "
                    "(another task, a window or a device would have to send them)", mask);
        dos_flush_all();
        usleep((useconds_t)ms * 1000);    /* a timer request, or Ctrl-C/D/E/F from the terminal */
    }
}

NATIVE(ex_SetSignal)
{
    os_check_break();
    uint32_t t = g_this_task, old = rd32(t + TC_SIGRECVD);
    wr32(t + TC_SIGRECVD, (old & ~D(1)) | (D(0) & D(1)));
    D(0) = old;
    return 0;
}

NATIVE(ex_Wait)   { D(0) = exec_wait(c, D(0)); return 0; }
NATIVE(ex_Signal) { exec_signal(A(1), D(0)); return 0; }

NATIVE(ex_AllocSignal)
{
    uint32_t t = g_this_task, alloc = rd32(t + TC_SIGALLOC);
    int32_t n = (int8_t)D(0);
    if (n == -1) {
        for (n = 31; n >= 16; n--) if (!(alloc & (1u << n))) break;
        if (n < 16) { D(0) = (uint32_t)-1; return 0; }
    } else if (alloc & (1u << (n & 31))) {
        D(0) = (uint32_t)-1;
        return 0;
    }
    wr32(t + TC_SIGALLOC, alloc | (1u << n));
    wr32(t + TC_SIGRECVD, rd32(t + TC_SIGRECVD) & ~(1u << n));
    D(0) = (uint32_t)n;
    return 0;
}

NATIVE(ex_FreeSignal)
{
    int32_t n = (int32_t)D(0);
    if (n >= 0 && n < 32) wr32(g_this_task + TC_SIGALLOC, rd32(g_this_task + TC_SIGALLOC) & ~(1u << n));
    return 0;
}

NATIVE(ex_AllocTrap) { D(0) = (int32_t)D(0) == -1 ? 15 : D(0); return 0; }
NATIVE(ex_FreeTrap)  { return 0; }
NATIVE(ex_SetExcept) { D(0) = 0; return 0; }

/* ------------------------------------------------------------------ */
/* Interrupts, supervisor                                              */

NATIVE(ex_Disable) { wr8(g_execbase + EB_IDNEST, rd8(g_execbase + EB_IDNEST) + 1); return 0; }
NATIVE(ex_Enable)  { wr8(g_execbase + EB_IDNEST, rd8(g_execbase + EB_IDNEST) - 1); return 0; }
NATIVE(ex_Forbid)  { wr8(g_execbase + EB_TDNEST, rd8(g_execbase + EB_TDNEST) + 1); return 0; }
NATIVE(ex_Permit)  { wr8(g_execbase + EB_TDNEST, rd8(g_execbase + EB_TDNEST) - 1); return 0; }

NATIVE(ex_SetSR)
{
    uint32_t old = get_sr(c);
    set_sr(c, (old & ~D(1)) | (D(0) & D(1)));
    D(0) = old;
    return 0;
}

NATIVE(ex_GetCC) { D(0) = get_sr(c) & 0xFF; return 0; }

NATIVE(ex_Supervisor)
{
    /* Build a 68010+ exception frame that returns to our caller, then run
     * the user function in "supervisor mode" (same stack: no real MMU). */
    uint32_t ret = pop32(c);
    uint32_t sr = get_sr(c);
    push16(c, 0x0020);          /* format 0, vector 8 */
    push32(c, ret);
    push16(c, sr);
    set_sr(c, sr | 0x2000);
    c->pc = A(5);
    return 1;
}

NATIVE(ex_SuperState) { D(0) = A(7); set_sr(c, get_sr(c) | 0x2000); return 0; }
NATIVE(ex_UserState)  { set_sr(c, get_sr(c) & ~0x2000u); return 0; }
NATIVE(ex_Nop)        { return 0; }
NATIVE(ex_Zero)       { D(0) = 0; return 0; }

NATIVE(ex_Alert)
{
    fflush(stdout);
    fprintf(stderr, "*** Alert $%08x\n", D(7));
    if (D(7) & 0x80000000u) os_exit(20);
    return 0;
}

/* Allocate/Deallocate: a MemHeader's free list of MemChunks (8-byte units) */
NATIVE(ex_Allocate)
{
    uint32_t mh = A(0), size = (D(0) + 7) & ~7u;
    D(0) = 0;
    if (!mh || !size || rd32(mh + 28) < size) return 0;
    for (uint32_t prev = mh + 16, mc = rd32(mh + 16); mc; prev = mc, mc = rd32(mc)) {
        uint32_t n = rd32(mc + 4);
        if (n < size) continue;
        if (n == size) wr32(prev, rd32(mc));
        else { uint32_t rest = mc + size; wr32(rest, rd32(mc)); wr32(rest + 4, n - size); wr32(prev, rest); }
        wr32(mh + 28, rd32(mh + 28) - size);
        D(0) = mc;
        return 0;
    }
    return 0;
}

NATIVE(ex_Deallocate)
{
    uint32_t mh = A(0), blk = A(1) & ~7u, size = (D(0) + (A(1) & 7) + 7) & ~7u;
    if (!mh || !blk || !size) return 0;
    uint32_t prev = mh + 16, mc = rd32(mh + 16);
    while (mc && mc < blk) { prev = mc; mc = rd32(mc); }
    wr32(blk, mc); wr32(blk + 4, size);
    if (mc && blk + size == mc) { wr32(blk, rd32(mc)); wr32(blk + 4, size + rd32(mc + 4)); }   /* joins the next */
    if (prev != mh + 16 && prev + rd32(prev + 4) == blk) { wr32(prev, rd32(blk)); wr32(prev + 4, rd32(prev + 4) + rd32(blk + 4)); }
    else wr32(prev, blk);
    wr32(mh + 28, rd32(mh + 28) + size);
    return 0;
}

NATIVE(ex_ColdReboot) { fprintf(stderr, "*** ColdReboot() called\n"); os_exit(0); }

NATIVE(ex_RawPutChar) { if (D(0) & 0xFF) fputc((int)(D(0) & 0xFF), stderr); return 0; }
NATIVE(ex_RawMayGetChar) { D(0) = (uint32_t)-1; return 0; }

/* ------------------------------------------------------------------ */
/* Memory                                                              */

NATIVE(ex_AllocMem) { D(0) = mem_alloc(D(0), D(1)); return 0; }
NATIVE(ex_FreeMem)  { mem_free(A(1), D(0)); return 0; }
/* -a: what AvailMem tells is at most g_avail_cap bytes (not the MEMF_TOTAL
 * size): programs of the early 1990s multiply the free memory in 32 bits and
 * go negative with more than about 32 MB (Deluxe Paint IV: "Not enough
 * memory to animate"), as on an Amiga expanded that far. Deluxe Paint gets
 * 30 MB without the option too: started from its icon there is no option */
uint32_t g_avail_cap;

/* the running program is Deluxe Paint: the process' name (from the
 * Workbench) or the CLI's command */
static int is_dpaint(void)
{
    char s[2][64] = { "", "" };
    uint32_t t = g_this_task, n = t ? rd32(t + LN_NAME) : 0;
    for (uint32_t i = 0; n && i < 63 && mem_valid(n + i, 1) && rd8(n + i); i++) s[0][i] = (char)rd8(n + i);
    uint32_t cli = t && rd8(t + LN_TYPE) == NT_PROCESS ? BADDR(rd32(t + PR_CLI)) : 0;
    uint32_t b = cli && mem_valid(cli, 64) ? BADDR(rd32(cli + 16)) : 0;     /* cli_CommandName */
    for (uint32_t i = 0; b && mem_valid(b, 64) && i < rd8(b) && i < 62; i++) s[1][i] = (char)rd8(b + 1 + i);
    for (int k = 0; k < 2; k++) {
        const char *p = strrchr(s[k], '/');
        if (!p) p = strrchr(s[k], ':');
        p = p ? p + 1 : s[k];
        if (!strncasecmp(p, "dpaint", 6) || !strncasecmp(p, "deluxepaint", 11) || !strncasecmp(p, "deluxe paint", 12)) return 1;
    }
    return 0;
}

NATIVE(ex_AvailMem)
{
    uint32_t v = mem_avail(D(1));
    uint32_t cap = g_avail_cap ? g_avail_cap : 30u << 20;
    if (!(D(1) & 0x80000) && v > cap && (g_avail_cap || is_dpaint())) v = cap;
    D(0) = v;
    return 0;
}
NATIVE(ex_TypeOfMem){ D(0) = mem_type(A(1)); return 0; }
NATIVE(ex_AllocAbs) { D(0) = 0; return 0; }

NATIVE(ex_AllocVec)
{
    uint32_t a = mem_alloc(D(0) + 8, D(1));
    if (a) { wr32(a + 4, D(0) + 8); a += 8; }
    D(0) = a;
    return 0;
}

NATIVE(ex_FreeVec)
{
    uint32_t a = A(1);
    if (a) mem_free(a - 8, rd32(a - 4));
    return 0;
}

static void copy_guest(uint32_t src, uint32_t dst, uint32_t n)
{
    if (!n) return;
    memmove(H(dst), H(src), n);
    for (uint32_t pg = dst >> SMC_SHIFT; pg <= (dst + n - 1) >> SMC_SHIFT; pg++)
        if (g_codepage[pg]) { smc_write(dst, n); break; }
}

NATIVE(ex_CopyMem) { copy_guest(A(0), A(1), D(0)); return 0; }

NATIVE(ex_CacheClearU) { return 0; }   /* writes into code are tracked page by page */
NATIVE(ex_CacheClearE) { return 0; }
NATIVE(ex_CacheControl) { D(0) = 0x0101; return 0; }

NATIVE(ex_AllocEntry)
{
    uint32_t in = A(0), n = rd16(in + 14);
    uint32_t out = mem_alloc(16 + 8 * n, MEMF_PUBLIC | MEMF_CLEAR);
    wr16(out + 14, n);
    for (uint32_t i = 0; i < n; i++) {
        uint32_t req = rd32(in + 16 + 8 * i), len = rd32(in + 20 + 8 * i);
        uint32_t a = mem_alloc(len, req);
        if (!a && len) {
            for (uint32_t j = 0; j < i; j++) mem_free(rd32(out + 16 + 8 * j), rd32(out + 20 + 8 * j));
            mem_free(out, 16 + 8 * n);
            D(0) = req | 0x80000000u;
            return 0;
        }
        wr32(out + 16 + 8 * i, a);
        wr32(out + 20 + 8 * i, len);
    }
    D(0) = out;
    return 0;
}

NATIVE(ex_FreeEntry)
{
    uint32_t ml = A(0), n = rd16(ml + 14);
    for (uint32_t i = 0; i < n; i++) mem_free(rd32(ml + 16 + 8 * i), rd32(ml + 20 + 8 * i));
    mem_free(ml, 16 + 8 * n);
    return 0;
}

/* Pools: every allocation carries a 16-byte header linking it into the
 * pool, so FreePooled and DeletePool need no host-side bookkeeping. */
#define POOL_HDR 16
NATIVE(ex_CreatePool)
{
    uint32_t p = mem_alloc(16, MEMF_PUBLIC | MEMF_CLEAR);
    if (p) wr32(p + 8, D(0));    /* +0 first alloc, +8 flags */
    D(0) = p;
    return 0;
}

NATIVE(ex_AllocPooled)
{
    uint32_t pool = A(0), size = D(0);
    if (!pool || !size) { D(0) = 0; return 0; }
    uint32_t a = mem_alloc(size + POOL_HDR, rd32(pool + 8));
    if (!a) { D(0) = 0; return 0; }
    uint32_t first = rd32(pool);
    wr32(a, first);             /* next */
    wr32(a + 4, 0);             /* prev */
    wr32(a + 8, size + POOL_HDR);
    wr32(a + 12, pool);
    if (first) wr32(first + 4, a);
    wr32(pool, a);
    D(0) = a + POOL_HDR;
    return 0;
}

static void pool_unlink(uint32_t pool, uint32_t a)
{
    uint32_t next = rd32(a), prev = rd32(a + 4);
    if (prev) wr32(prev, next); else wr32(pool, next);
    if (next) wr32(next + 4, prev);
}

NATIVE(ex_FreePooled)
{
    uint32_t pool = A(0), mem = A(1);
    if (!pool || !mem) return 0;
    uint32_t a = mem - POOL_HDR;
    pool_unlink(pool, a);
    mem_free(a, rd32(a + 8));
    return 0;
}

NATIVE(ex_DeletePool)
{
    uint32_t pool = A(0);
    if (!pool) return 0;
    for (uint32_t a = rd32(pool); a;) {
        uint32_t next = rd32(a);
        mem_free(a, rd32(a + 8));
        a = next;
    }
    mem_free(pool, 16);
    return 0;
}

NATIVE(ex_StackSwap)
{
    uint32_t sss = A(0), t = g_this_task;
    uint32_t ret = pop32(c);
    uint32_t lo = rd32(t + TC_SPLOWER), hi = rd32(t + TC_SPUPPER), sp = A(7);
    wr32(t + TC_SPLOWER, rd32(sss));
    wr32(t + TC_SPUPPER, rd32(sss + 4));
    A(7) = rd32(sss + 8);
    wr32(sss, lo);
    wr32(sss + 4, hi);
    wr32(sss + 8, sp);
    c->pc = ret;
    return 1;
}

/* ------------------------------------------------------------------ */
/* Lists                                                               */

NATIVE(ex_AddHead) { list_addhead(A(0), A(1)); return 0; }
NATIVE(ex_AddTail) { list_addtail(A(0), A(1)); return 0; }
NATIVE(ex_Remove)  { list_remove(A(1)); return 0; }
NATIVE(ex_RemHead) { D(0) = list_remhead(A(0)); return 0; }

NATIVE(ex_RemTail)
{
    uint32_t l = A(0), n = rd32(l + LH_TAILPRED);
    if (!rd32(n + LN_PRED)) { D(0) = 0; return 0; }
    list_remove(n);
    D(0) = n;
    return 0;
}

NATIVE(ex_Insert)
{
    uint32_t l = A(0), n = A(1), pred = A(2);
    if (!pred) { list_addhead(l, n); return 0; }
    uint32_t succ = rd32(pred + LN_SUCC);
    if (!succ) { list_addtail(l, n); return 0; }   /* pred is the list tail */
    wr32(n + LN_SUCC, succ);
    wr32(n + LN_PRED, pred);
    wr32(succ + LN_PRED, n);
    wr32(pred + LN_SUCC, n);
    return 0;
}

static void enqueue(uint32_t l, uint32_t n)
{
    int8_t pri = (int8_t)rd8(n + LN_PRI);
    uint32_t x = rd32(l + LH_HEAD);
    while (rd32(x + LN_SUCC) && (int8_t)rd8(x + LN_PRI) >= pri) x = rd32(x + LN_SUCC);
    uint32_t pred = rd32(x + LN_PRED);
    wr32(n + LN_SUCC, x);
    wr32(n + LN_PRED, pred);
    wr32(pred + LN_SUCC, n);
    wr32(x + LN_PRED, n);
}

NATIVE(ex_Enqueue) { enqueue(A(0), A(1)); return 0; }

static uint32_t find_name(uint32_t start, uint32_t name)
{
    char *want = host_str(name);
    uint32_t found = 0;
    for (uint32_t n = rd32(start); n && rd32(n + LN_SUCC); n = rd32(n + LN_SUCC)) {
        uint32_t nm = rd32(n + LN_NAME);
        if (!nm) continue;
        char *s = host_str(nm);
        int eq = !strcmp(s, want);
        free(s);
        if (eq) { found = n; break; }
    }
    free(want);
    return found;
}

NATIVE(ex_FindName) { D(0) = find_name(A(0), A(1)); return 0; }

/* ------------------------------------------------------------------ */
/* Tasks, ports, messages                                              */

NATIVE(ex_FindTask)
{
    uint32_t t = g_this_task;
    if (A(1)) {
        char *want = host_str(A(1));
        t = exec_find_task(want);
        free(want);
    }
    D(0) = t;
    return 0;
}

NATIVE(ex_SetTaskPri)
{
    uint32_t t = A(1) ? A(1) : g_this_task;
    uint32_t old = (uint32_t)(int8_t)rd8(t + LN_PRI);
    wr8(t + LN_PRI, D(0));
    exec_priority_changed();
    D(0) = old;
    return 0;
}

/* AddTask(task, initPC, finalPC): the caller has set up tc_SPReg and the rest */
NATIVE(ex_TaskExit) { exec_task_exit(); }

NATIVE(ex_AddTask)
{
    static uint32_t exit_stub;
    if (!exit_stub) exit_stub = hle_stub_for("exec.library", "__task_exit");
    uint32_t t = A(1), sp = rd32(t + 54);
    if (!sp) sp = rd32(t + TC_SPUPPER);
    sp -= 4;
    wr32(sp, A(3) ? A(3) : exit_stub);              /* where the task returns to */
    if (!rd32(t + TC_SIGALLOC)) wr32(t + TC_SIGALLOC, 0xFFFF);
    if (!rd32(t + 74)) list_init(t + 74);           /* tc_MemEntry */
    cpu_t init;
    cpu_reset(&init);
    init.a[7] = sp;
    init.a[6] = g_execbase;
    init.pc = A(2);
    D(0) = exec_spawn(t, &init, NULL);
    return 0;
}

NATIVE(ex_RemTask)
{
    if (!A(1) || A(1) == g_this_task) exec_task_exit();
    exec_kill_task(A(1));
    return 0;
}

static void put_msg(uint32_t port, uint32_t msg, int type)
{
    if (port && (port == g_dos_handler_port || port == g_dos_ram_port) && type == NT_MESSAGE) { dos_packet(port, msg); return; }   /* a DOS packet */
    wr8(msg + LN_TYPE, type);
    list_addtail(port + MP_MSGLIST, msg);
    if ((rd8(port + MP_FLAGS) & 3) == 0)   /* PA_SIGNAL */
        exec_signal(rd32(port + MP_SIGTASK), 1u << (rd8(port + MP_SIGBIT) & 31));
}

void exec_put_msg(uint32_t port, uint32_t msg) { put_msg(port, msg, NT_MESSAGE); }

void exec_reply_msg(uint32_t msg)
{
    uint32_t rp = rd32(msg + MN_REPLYPORT);
    if (!rp) wr8(msg + LN_TYPE, NT_FREEMSG);
    else put_msg(rp, msg, NT_REPLYMSG);
}

void (*g_put_spy)(uint32_t port, uint32_t msg);
NATIVE(ex_PutMsg)
{
    if (g_put_spy && A(0) && A(1)) g_put_spy(A(0), A(1));
    put_msg(A(0), A(1), NT_MESSAGE);
    return 0;
}

NATIVE(ex_GetMsg)
{
    uint32_t port = A(0);
    if (g_gui_pump && !rd32(rd32(port + MP_MSGLIST) + LN_SUCC)) {
        /* programs that poll their window port: keep the windows alive */
        static struct timespec last;
        struct timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        long dms = (ts.tv_sec - last.tv_sec) * 1000 + (ts.tv_nsec - last.tv_nsec) / 1000000;
        if (dms >= 5) { last = ts; g_gui_pump(0); }
    }
    D(0) = list_remhead(port + MP_MSGLIST);
    return 0;
}

NATIVE(ex_ReplyMsg)
{
    uint32_t msg = A(1), rp = rd32(msg + MN_REPLYPORT);
    if (!rp) wr8(msg + LN_TYPE, NT_FREEMSG);
    else put_msg(rp, msg, NT_REPLYMSG);
    return 0;
}

NATIVE(ex_WaitPort)
{
    uint32_t port = A(0), l = port + MP_MSGLIST;
    while (!rd32(rd32(l + LH_HEAD) + LN_SUCC))
        exec_wait(c, 1u << (rd8(port + MP_SIGBIT) & 31));
    D(0) = rd32(l + LH_HEAD);
    return 0;
}

NATIVE(ex_AddPort)
{
    list_init(A(1) + MP_MSGLIST);
    wr8(A(1) + LN_TYPE, NT_MSGPORT);
    enqueue(g_execbase + EB_PORTLIST, A(1));
    return 0;
}

NATIVE(ex_RemPort)  { list_remove(A(1)); return 0; }
NATIVE(ex_AddResource)  { enqueue(g_execbase + EB_RESLIST, A(1)); return 0; }
NATIVE(ex_OpenResource) { D(0) = find_name(g_execbase + EB_RESLIST, A(1)); return 0; }
NATIVE(ex_FindPort) { D(0) = find_name(g_execbase + EB_PORTLIST, A(1)); return 0; }

static uint32_t create_port(void)
{
    uint32_t t = g_this_task, alloc = rd32(t + TC_SIGALLOC);
    int n;
    for (n = 31; n >= 16; n--) if (!(alloc & (1u << n))) break;
    if (n < 16) return 0;
    uint32_t p = mem_alloc(34, MEMF_PUBLIC | MEMF_CLEAR);
    wr32(t + TC_SIGALLOC, alloc | (1u << n));
    wr8(p + LN_TYPE, NT_MSGPORT);
    wr8(p + MP_FLAGS, 0);
    wr8(p + MP_SIGBIT, n);
    wr32(p + MP_SIGTASK, t);
    list_init(p + MP_MSGLIST);
    return p;
}

NATIVE(ex_CreateMsgPort) { D(0) = create_port(); return 0; }

NATIVE(ex_DeleteMsgPort)
{
    uint32_t p = A(0);
    if (!p) return 0;
    int n = rd8(p + MP_SIGBIT) & 31;
    wr32(g_this_task + TC_SIGALLOC, rd32(g_this_task + TC_SIGALLOC) & ~(1u << n));
    mem_free(p, 34);
    return 0;
}

NATIVE(ex_CreateIORequest)
{
    uint32_t port = A(0), size = D(0);
    if (!port || size < 20) { D(0) = 0; return 0; }
    uint32_t io = mem_alloc(size, MEMF_PUBLIC | MEMF_CLEAR);
    if (io) {
        wr8(io + LN_TYPE, NT_REPLYMSG);
        wr32(io + MN_REPLYPORT, port);
        wr16(io + MN_LENGTH, size);
    }
    D(0) = io;
    return 0;
}

NATIVE(ex_DeleteIORequest)
{
    if (A(0)) mem_free(A(0), rd16(A(0) + MN_LENGTH));
    return 0;
}

/* ------------------------------------------------------------------ */
/* Semaphores (one task: they never block)                             */

#define SS_NESTCOUNT 14
#define SS_WAITQUEUE 16
#define SS_OWNER 40
#define SS_QUEUECOUNT 44

static void sem_init(uint32_t s)
{
    wr8(s + LN_TYPE, NT_SEMAPHORE);
    wr16(s + SS_NESTCOUNT, 0);
    list_init(s + SS_WAITQUEUE);
    wr32(s + SS_OWNER, 0);
    wr16(s + SS_QUEUECOUNT, 0xFFFF);
}

static void sem_obtain(uint32_t s)
{
    wr16(s + SS_NESTCOUNT, rd16(s + SS_NESTCOUNT) + 1);
    wr16(s + SS_QUEUECOUNT, rd16(s + SS_QUEUECOUNT) + 1);
    wr32(s + SS_OWNER, g_this_task);
}

NATIVE(ex_InitSemaphore)    { sem_init(A(0)); return 0; }
NATIVE(ex_ObtainSemaphore)  { sem_obtain(A(0)); return 0; }
NATIVE(ex_AttemptSemaphore) { sem_obtain(A(0)); D(0) = 1; return 0; }

NATIVE(ex_ReleaseSemaphore)
{
    uint32_t s = A(0), n = rd16(s + SS_NESTCOUNT);
    if (n) wr16(s + SS_NESTCOUNT, --n);
    wr16(s + SS_QUEUECOUNT, rd16(s + SS_QUEUECOUNT) - 1);
    if (!n) wr32(s + SS_OWNER, 0);
    return 0;
}

NATIVE(ex_AddSemaphore)  { sem_init(A(1)); enqueue(g_execbase + EB_SEMLIST, A(1)); return 0; }
NATIVE(ex_RemSemaphore)  { list_remove(A(1)); return 0; }
NATIVE(ex_FindSemaphore) { D(0) = find_name(g_execbase + EB_SEMLIST, A(1)); return 0; }

/* ------------------------------------------------------------------ */
/* Libraries and devices                                               */

/* Libraries on disk: real 68k code, loaded with LoadSeg and started through
 * their RomTag exactly as ramlib does on an Amiga.  Their functions are then
 * translated like any other guest code. */

#define RT_MATCHWORD 0
#define RT_MATCHTAG 2
#define RT_FLAGS 10
#define RT_VERSION 11
#define RT_TYPE 12
#define RT_NAME 14
#define RT_IDSTRING 18
#define RT_INIT 22
#define RTF_AUTOINIT 0x80

/* call 68k code at addr with the given registers; returns D0, keeps the rest */
static uint32_t call68k(cpu_t *c, uint32_t addr, uint32_t d0, uint32_t d1, uint32_t a0, uint32_t a1, uint32_t a6)
{
    uint32_t sd[8], sa[8];
    memcpy(sd, c->d, sizeof sd);
    memcpy(sa, c->a, sizeof sa);
    c->d[0] = d0; c->d[1] = d1; c->a[0] = a0; c->a[1] = a1; c->a[6] = a6;
    cpu_call(c, addr);
    uint32_t r = c->d[0];
    sa[7] = c->a[7];
    memcpy(c->d, sd, sizeof sd);
    memcpy(c->a, sa, sizeof sa);
    return r;
}

static void init_struct(uint32_t table, uint32_t mem, uint32_t size)
{
    for (uint32_t i = 0; i < size; i++) wr8(mem + i, 0);
    uint32_t p = table, dst = mem;
    for (int guard = 0; guard < 100000; guard++) {
        p = (p + 1) & ~1u;                         /* commands are word aligned */
        uint32_t cmd = rd8(p++);
        if (!cmd) break;
        uint32_t dd = cmd >> 6, ss = (cmd >> 4) & 3, n = (cmd & 15) + 1;
        if (ss == 3) break;
        uint32_t sz = ss == 0 ? 4 : ss == 1 ? 2 : 1;
        if (dd == 2) { dst = mem + rd8(p); p++; }
        else if (dd == 3) { dst = mem + ((uint32_t)rd8(p) << 16 | (uint32_t)rd8(p + 1) << 8 | rd8(p + 2)); p += 3; }
        if (sz > 1) p = (p + 1) & ~1u;
        for (uint32_t k = 0; k < n; k++) {
            uint32_t src = dd == 1 ? p : p + k * sz;
            uint32_t v = sz == 4 ? rd32(src) : sz == 2 ? rd16(src) : rd8(src);
            if (sz == 4) wr32(dst, v); else if (sz == 2) wr16(dst, v); else wr8(dst, v);
            dst += sz;
        }
        p += dd == 1 ? sz : n * sz;
    }
}

NATIVE(ex_InitStruct) { init_struct(A(1), A(2), D(0)); return 0; }

static uint32_t make_functions(uint32_t target, uint32_t arr, uint32_t base)
{
    uint32_t n = 0;
    for (;; n++) {
        uint32_t fn;
        if (base) {
            int16_t off = (int16_t)rd16(arr + 2 * n);
            if (off == -1) break;
            fn = base + (uint32_t)(int32_t)off;
        } else {
            fn = rd32(arr + 4 * n);
            if (fn == 0xFFFFFFFFu) break;
        }
        uint32_t slot = target - 6 * (n + 1);
        wr16(slot, 0x4EF9);
        wr32(slot + 2, fn);
    }
    return n;
}

static uint32_t count_vectors(uint32_t arr)
{
    uint32_t n = 0;
    if (rd16(arr) == 0xFFFF) { while (rd16(arr + 2 + 2 * n) != 0xFFFF && n < 4096) n++; }
    else while (rd32(arr + 4 * n) != 0xFFFFFFFFu && n < 4096) n++;
    return n;
}

static uint32_t make_library68k(cpu_t *c, uint32_t funcs, uint32_t sinit, uint32_t linit, uint32_t dsize, uint32_t seg)
{
    uint32_t nv = count_vectors(funcs);
    uint32_t neg = (nv * 6 + 3) & ~3u, pos = (dsize + 3) & ~3u;
    uint32_t mem = mem_alloc(neg + pos, MEMF_PUBLIC | MEMF_CLEAR);
    if (!mem) return 0;
    uint32_t base = mem + neg;
    if (rd16(funcs) == 0xFFFF) make_functions(base, funcs + 2, funcs);
    else make_functions(base, funcs, 0);
    if (sinit) init_struct(sinit, base, 0);
    wr16(base + LIB_NEGSIZE, neg);
    wr16(base + LIB_POSSIZE, dsize);
    if (linit) base = call68k(c, linit, base, 0, seg, 0, g_execbase);
    return base;
}

NATIVE(ex_MakeLibrary) { D(0) = make_library68k(c, A(0), A(1), A(2), D(0), D(1)); return 0; }

static uint32_t init_resident(cpu_t *c, uint32_t rt, uint32_t seg)
{
    uint32_t init = rd32(rt + RT_INIT);
    if (!(rd8(rt + RT_FLAGS) & RTF_AUTOINIT)) return init ? call68k(c, init, 0, 0, seg, 0, g_execbase) : 0;
    uint32_t lib = make_library68k(c, rd32(init + 4), rd32(init + 8), 0, rd32(init), seg);
    if (lib) {                               /* as exec does: the node from the RomTag, then its init */
        wr8(lib + LN_TYPE, rd8(rt + RT_TYPE));
        wr32(lib + LN_NAME, rd32(rt + RT_NAME));
        wr16(lib + LIB_VERSION, rd8(rt + RT_VERSION));
        wr32(lib + LIB_IDSTRING, rd32(rt + RT_IDSTRING));
        wr8(lib + LIB_FLAGS, 6);             /* LIBF_SUMUSED | LIBF_CHANGED */
        if (rd32(init + 12)) lib = call68k(c, rd32(init + 12), lib, 0, seg, 0, g_execbase);
    }
    if (lib) {
        int dev = rd8(rt + RT_TYPE) == NT_DEVICE;
        list_addtail(g_execbase + (dev ? EB_DEVICELIST : EB_LIBLIST), lib);
    }
    return lib;
}

NATIVE(ex_InitResident) { D(0) = init_resident(c, A(1), D(1)); return 0; }

/* FindResident: of the ROM's modules only "workbench.task", which the LoadWB
 * of 1.2 and 1.3 looks for (the bootable program floppies of those years:
 * Deluxe Paint IV). It does not use its rt_Init: the module's program is a
 * segment right after the RomTag, which it finds at (RomTag + 42) >> 2 and
 * gives to CreateProc; then it sends the process a message, the path's BPTR
 * at 20 and the -debug flag at 24, and waits for its reply. Here the process
 * hands both to workbench.library's StartWorkbench(flags, path), as the
 * LoadWB of 2.0 and later does by itself. */
NATIVE(ex_FindResident)
{
    static const uint16_t code[] = {
        0x2C78, 0x0004,                 /*  0 move.l 4.w,a6 */
        0x93C9, 0x4EAE, 0xFEDA,         /*  4 FindTask(0) */
        0x2440, 0x45EA, 0x005C,         /* 10 a2 = its pr_MsgPort */
        0x204A, 0x4EAE, 0xFE80,         /* 16 WaitPort */
        0x204A, 0x4EAE, 0xFE8C,         /* 22 GetMsg */
        0x2640,                         /* 28 a3 = the message */
        0x43FA, 0x0030,                 /* 30 lea name(pc),a1 */
        0x7000, 0x4EAE, 0xFDD8,         /* 34 OpenLibrary */
        0x4A80, 0x671A,                 /* 40 none: only reply */
        0x2C40, 0x2440,                 /* 44 a6 = a2 = the library */
        0x202B, 0x0018, 0x222B, 0x0014, /* 48 the flag, the path */
        0x4EAE, 0xFFD6,                 /* 56 StartWorkbench */
        0x2C78, 0x0004,                 /* 60 move.l 4.w,a6 */
        0x224A, 0x4EAE, 0xFE62,         /* 64 CloseLibrary */
        0x224B, 0x4EAE, 0xFE86,         /* 70 ReplyMsg(a3) */
        0x4E75, 0x4E71                  /* 76 rts */
    };                                  /* 80 name */
    static const char lib[] = "workbench.library";
    static uint32_t rt;
    char *name = A(1) ? host_str(A(1)) : strdup("");
    int wb = !strcmp(name, "workbench.task");
    free(name);
    if (wb && !rt) {
        uint32_t len = 8 + sizeof code + ((sizeof lib + 3) & ~3u);   /* the segment, its length first */
        uint32_t m = mem_alloc(40 + len, MEMF_PUBLIC | MEMF_CLEAR);
        if (m) {
            uint32_t r = m + 2, seg = m + 44;        /* (r + 42) is on a longword */
            wr16(r + RT_MATCHWORD, 0x4AFC);
            wr32(r + RT_MATCHTAG, r);
            wr32(r + 6, m + 40 + len);               /* rt_EndSkip */
            wr8(r + RT_VERSION, 40);
            wr8(r + RT_TYPE, 1);                     /* NT_TASK */
            wr32(r + RT_NAME, guest_strdup("workbench.task"));
            wr32(r + RT_IDSTRING, guest_strdup("workbench.task 40.1 (ami68x)\r\n"));
            wr32(seg - 4, len);
            for (uint32_t i = 0; i < sizeof code / 2; i++) wr16(seg + 4 + i * 2, code[i]);
            for (uint32_t i = 0; i < sizeof lib; i++) wr8(seg + 4 + sizeof code + i, (uint8_t)lib[i]);
            rt = r;
        }
    }
    D(0) = wb ? rt : 0;
    return 0;
}

static uint32_t find_romtag(uint32_t seglist)
{
    for (uint32_t s = seglist; s; s = rd32(BADDR(s))) {
        uint32_t start = BADDR(s) + 4, len = rd32(BADDR(s) - 4);
        if (len < 8) continue;
        for (uint32_t p = start; p + 26 <= BADDR(s) - 4 + len; p += 2)
            if (rd16(p) == 0x4AFC && rd32(p + RT_MATCHTAG) == p) return p;
    }
    return 0;
}

/* libraries loaded from disk, so CloseLibrary knows to call their Close */
static uint32_t disk_libs[64];
static int ndisk_libs;

static int is_disk_lib(uint32_t b)
{
    for (int i = 0; i < ndisk_libs; i++) if (disk_libs[i] == b) return 1;
    return 0;
}

static uint32_t find_lib_by_name(uint32_t list, const char *name)
{
    for (uint32_t n = rd32(list); n && rd32(n); n = rd32(n)) {
        uint32_t nm = rd32(n + LN_NAME);
        if (!nm) continue;
        char *h = host_str(nm);
        int eq = !strcasecmp(h, name);
        free(h);
        if (eq) return n;
    }
    return 0;
}

/* load "name" from LIBS: (or DEVS:), PROGDIR:libs, PROGDIR: or a path */
static uint32_t load_disk_module(cpu_t *c, const char *name, int device)
{
    const char *base = strrchr(name, '/');
    base = base ? base + 1 : strchr(name, ':') ? strchr(name, ':') + 1 : name;
    uint32_t have = find_lib_by_name(g_execbase + (device ? EB_DEVICELIST : EB_LIBLIST), base);
    if (have) return have;
    char cand[12][300];
    int nc = 0;
    if (strchr(name, ':')) snprintf(cand[nc++], sizeof cand[0], "%s", name);
    else {                                   /* "mui/Gauge.mui" is LIBS:mui/Gauge.mui, like exec does */
        snprintf(cand[nc++], sizeof cand[0], "%s:%s", device ? "DEVS" : "LIBS", name);
        for (int k = 0; nc < 8 && dos_multi_alt(cand[0], k, cand[nc], sizeof cand[0]); k++) nc++;   /* LIBS: MUI:Libs ADD */
        snprintf(cand[nc++], sizeof cand[0], "PROGDIR:%s/%s", device ? "devs" : "libs", name);
        snprintf(cand[nc++], sizeof cand[0], "PROGDIR:%s", name);
        snprintf(cand[nc++], sizeof cand[0], "%s/%s", device ? "devs" : "libs", name);
    }
    for (int i = 0; i < nc; i++) {
        uint32_t saved = rd32(g_this_task + PR_RESULT2);
        int err = 0, handled = 0;
        uint32_t seg = dos_load_seg_handler(cand[i], &err, &handled);   /* on a disk image, say */
        if (handled) {
            wr32(g_this_task + PR_RESULT2, saved);
            if (!seg) continue;
            if (g_verbose) warn("%s: loading %s from %s", device ? "OpenDevice" : "OpenLibrary", name, cand[i]);
        } else {
            char *h = dos_to_host(cand[i]);
            wr32(g_this_task + PR_RESULT2, saved);
            if (!h) continue;
            if (access(h, R_OK) != 0) { free(h); continue; }
            seg = load_seg(h, &err);
            if (g_verbose) warn("%s: loading %s from %s", device ? "OpenDevice" : "OpenLibrary", name, h);
            free(h);
        }
        if (!seg) continue;
        uint32_t rt = find_romtag(seg);
        if (!rt) { warn("%s: no RomTag", cand[i]); unload_seg(seg); continue; }
        uint32_t lib = init_resident(c, rt, seg);
        if (!lib) { warn("%s: initialisation failed", cand[i]); continue; }
        if (ndisk_libs < 64) disk_libs[ndisk_libs++] = lib;
        return lib;
    }
    return 0;
}

uint32_t exec_open_disk_device(cpu_t *c, const char *name)
{
    return load_disk_module(c, name, 1);
}

int exec_is_disk_lib(uint32_t b) { return is_disk_lib(b); }

static uint32_t open_library(cpu_t *c, uint32_t namep, uint32_t version)
{
    char *name = host_str(namep);
    uint32_t b = os_open_library(name, version);
    if (!b) {
        uint32_t lib = load_disk_module(c, name, 0);
        if (lib && rd16(lib + LIB_VERSION) >= version)
            b = call68k(c, lib - 6, version, 0, 0, 0, lib);          /* the library's Open() */
        else if (lib && g_verbose)
            warn("OpenLibrary(\"%s\", %u): only version %u on disk", name, version, rd16(lib + LIB_VERSION));
    }
    free(name);
    return b;
}

NATIVE(ex_OpenLibrary) { D(0) = open_library(c, A(1), D(0)); return 0; }
NATIVE(ex_OldOpenLibrary) { D(0) = open_library(c, A(1), 0); return 0; }

/* TaggedOpenLibrary(tag): exec V39 private, the ROM libraries by number */
NATIVE(ex_TaggedOpenLibrary)
{
    static const char *const names[] = { "graphics.library", "layers.library", "intuition.library", "dos.library",
        "icon.library", "expansion.library", "utility.library", "keymap.library", "gadtools.library", "workbench.library" };
    static const char *const strs[] = { "ami68x ROM Operating System and Libraries", "Copyright \xa9 1985-1994 ",
        "Commodore-Amiga, Inc. ", "All Rights Reserved.", "ami68x" };
    static uint32_t gstr[5];
    int32_t tag = (int32_t)D(0);
    D(0) = 0;
    if (tag <= -1 && tag >= -5) {                  /* negative tags: strings for About requesters */
        if (!gstr[-tag - 1]) gstr[-tag - 1] = guest_strdup(strs[-tag - 1]);
        D(0) = gstr[-tag - 1];
        return 0;
    }
    if (tag >= 1 && tag <= 10) {
        uint32_t n = guest_strdup(names[tag - 1]);
        D(0) = open_library(c, n, 0);
        mem_free(n, (uint32_t)strlen(names[tag - 1]) + 1);
    }
    return 0;
}

NATIVE(ex_CloseLibrary)
{
    uint32_t b = A(1);
    if (b && is_disk_lib(b)) { call68k(c, b - 12, 0, 0, 0, 0, b); return 0; }   /* its Close(); never expunged */
    if (b) {
        uint32_t n = rd16(b + LIB_OPENCNT);
        if (n) wr16(b + LIB_OPENCNT, n - 1);
    }
    return 0;
}

NATIVE(ex_SetFunction)
{
    uint32_t slot = A(1) + (uint32_t)(int32_t)(int16_t)A(0);
    uint32_t old = rd16(slot) == 0x4EF9 ? rd32(slot + 2) : hle_stub_of_op(rd16(slot));
    if (!old) old = slot;
    wr16(slot, 0x4EF9);
    wr32(slot + 2, D(0));
    D(0) = old;
    return 0;
}

NATIVE(ex_AddLibrary) { list_addtail(g_execbase + EB_LIBLIST, A(1)); return 0; }
NATIVE(ex_AddDevice) { list_addtail(g_execbase + EB_DEVICELIST, A(1)); return 0; }

NATIVE(ex_MakeFunctions)
{
    D(0) = 6 * make_functions(A(0), A(1), A(2));
    return 0;
}

/* Devices: only the ones a CLI program typically needs. */
uint32_t dev_open(const char *name, uint32_t unit, uint32_t io, uint32_t flags);
void     dev_beginio(cpu_t *c, uint32_t io);

NATIVE(ex_OpenDevice)
{
    /* the ROM's workbench.library opens timer.device with a NULL name */
    char *name = A(0) ? host_str(A(0)) : strdup("timer.device");
    uint32_t unit = D(0), io = A(1), flags = D(1);
    D(0) = dev_open(name, unit, io, flags);
    if (D(0) == (uint32_t)-1) {
        /* not one of ours: a 68k device from DEVS: */
        uint32_t dev = load_disk_module(c, name, 1);
        if (dev) {
            wr8(io + IO_ERROR, 0);
            wr32(io + IO_DEVICE, dev);
            call68k(c, dev - 6, unit, flags, 0, io, dev);              /* the device's Open() */
            if (rd8(io + IO_ERROR)) wr32(io + IO_DEVICE, 0);
            D(0) = (uint32_t)(int8_t)rd8(io + IO_ERROR);
        }
    }
    free(name);
    return 0;
}

NATIVE(ex_CloseDevice)
{
    uint32_t io = A(1), dev = rd32(io + IO_DEVICE);
    if (audio_owns(dev)) audio_close(io);
    condev_close(io);
    if (dev && is_disk_lib(dev)) call68k(c, dev - 12, 0, 0, 0, io, dev);
    return 0;
}

/* BeginIO of a device from disk; it must complete the request synchronously */
static int disk_beginio(cpu_t *c, uint32_t io)
{
    uint32_t dev = rd32(io + IO_DEVICE);
    if (!dev || !is_disk_lib(dev)) return 0;
    call68k(c, dev - 30, 0, 0, 0, io, dev);
    if (!(rd8(io + IO_FLAGS) & 1) && rd8(io + LN_TYPE) != NT_REPLYMSG)
        warn("a device from DEVS: queued a request; without multitasking it will not complete");
    return 1;
}

static int dev_pending(uint32_t io) { return exec_timer_pending(io) || audio_pending(io) || condev_pending(io); }
static void wait_io(cpu_t *c, uint32_t io);

NATIVE(ex_DoIO)
{
    uint32_t io = A(1);
    wr8(io + IO_FLAGS, rd8(io + IO_FLAGS) | 1);   /* IOF_QUICK */
    if (!disk_beginio(c, io)) {
        dev_beginio(c, io);
        if (!(rd8(io + IO_FLAGS) & 1)) wait_io(c, io);   /* queued by the device (audio): wait for it */
    }
    else if (!(rd8(io + IO_FLAGS) & 1)) {           /* replied through its port: take it back */
        uint32_t rp = rd32(io + MN_REPLYPORT);
        if (rp && rd8(io + LN_TYPE) == NT_REPLYMSG) list_remove(io);
    }
    D(0) = (uint32_t)(int8_t)rd8(io + IO_ERROR);
    return 0;
}

NATIVE(ex_SendIO)
{
    uint32_t io = A(1);
    wr8(io + IO_FLAGS, rd8(io + IO_FLAGS) & ~1u);
    if (disk_beginio(c, io)) return 0;             /* the device replies itself */
    dev_beginio(c, io);
    if (dev_pending(io) || (rd8(io + LN_TYPE) == NT_REPLYMSG)) return 0;   /* replied when it completes */
    /* everything else completes synchronously: reply right away */
    uint32_t rp = rd32(io + MN_REPLYPORT);
    if (rp) put_msg(rp, io, NT_REPLYMSG); else wr8(io + LN_TYPE, NT_REPLYMSG);
    return 0;
}

NATIVE(ex_CheckIO)
{
    uint32_t io = A(1);
    exec_timer_poll();
    D(0) = (rd8(io + IO_FLAGS) & 1) || rd8(io + LN_TYPE) == NT_REPLYMSG ? io : 0;
    return 0;
}

NATIVE(ex_WaitIO)
{
    uint32_t io = A(1);
    wait_io(c, io);
    D(0) = (uint32_t)(int8_t)rd8(io + IO_ERROR);
    return 0;
}

static void wait_io(cpu_t *c, uint32_t io)
{
    while (!(rd8(io + IO_FLAGS) & 1) && rd8(io + LN_TYPE) != NT_REPLYMSG && rd32(io + MN_REPLYPORT)
           && (dev_pending(io) || exec_mt_active())) {
        uint32_t rp = rd32(io + MN_REPLYPORT);
        exec_wait(c, 1u << (rd8(rp + MP_SIGBIT) & 31));
    }
    if (!(rd8(io + IO_FLAGS) & 1) && rd8(io + LN_TYPE) == NT_REPLYMSG) {
        uint32_t rp = rd32(io + MN_REPLYPORT);
        /* remove it from the reply port if it is still queued there */
        if (rp) {
            for (uint32_t n = rd32(rp + MP_MSGLIST); rd32(n + LN_SUCC); n = rd32(n + LN_SUCC))
                if (n == io) { list_remove(io); break; }
        }
    }
}

NATIVE(ex_AbortIO)
{
    uint32_t io = A(1);
    if (audio_abort(io) || condev_abort(io)) { D(0) = 0; return 0; }
    if (exec_timer_remove(io)) {
        wr8(io + IO_ERROR, (uint32_t)-2);          /* IOERR_ABORTED */
        exec_reply_msg(io);
    }
    D(0) = 0;
    return 0;
}

/* ------------------------------------------------------------------ */
/* RawDoFmt                                                            */

typedef struct { cpu_t *c; uint32_t proc; } rdf_ctx_t;

static void rdf_put(void *vctx, int ch)
{
    rdf_ctx_t *x = vctx;
    cpu_t *c = x->c;
    if (rd16(x->proc) == 0x16C0 && rd16(x->proc + 2) == 0x4E75) {   /* move.b d0,(a3)+ ; rts */
        wr8(A(3), ch);
        A(3)++;
        return;
    }
    D(0) = (uint32_t)ch & 0xFF;
    cpu_call(c, x->proc);
}

NATIVE(ex_RawDoFmt)
{
    rdf_ctx_t x = { c, A(2) };
    uint32_t fmt = A(0), data = A(1);
    uint32_t save[4] = { A(0), A(1), A(2), D(1) };
    uint32_t end = raw_do_fmt(fmt, data, rdf_put, &x);
    rdf_put(&x, 0);
    A(0) = save[0]; A(1) = save[1]; A(2) = save[2]; D(1) = save[3];
    D(0) = end;
    return 0;
}

/* ------------------------------------------------------------------ */

static const native_def_t exec_natives[] = {
    { "Supervisor", ex_Supervisor }, { "Alert", ex_Alert }, { "Debug", ex_Nop },
    { "Disable", ex_Disable }, { "Enable", ex_Enable }, { "Forbid", ex_Forbid }, { "Permit", ex_Permit },
    { "SetSR", ex_SetSR }, { "SuperState", ex_SuperState }, { "UserState", ex_UserState },
    { "SetIntVector", ex_Zero }, { "AddIntServer", ex_Nop }, { "RemIntServer", ex_Nop }, { "Cause", ex_Nop },
    { "AllocMem", ex_AllocMem }, { "AllocAbs", ex_AllocAbs }, { "FreeMem", ex_FreeMem },
    { "AvailMem", ex_AvailMem }, { "AllocEntry", ex_AllocEntry }, { "FreeEntry", ex_FreeEntry },
    { "Insert", ex_Insert }, { "AddHead", ex_AddHead }, { "AddTail", ex_AddTail }, { "Remove", ex_Remove },
    { "RemHead", ex_RemHead }, { "RemTail", ex_RemTail }, { "Enqueue", ex_Enqueue }, { "FindName", ex_FindName },
    { "AddTask", ex_AddTask }, { "__task_exit", ex_TaskExit }, { "RemTask", ex_RemTask }, { "FindTask", ex_FindTask }, { "SetTaskPri", ex_SetTaskPri },
    { "SetSignal", ex_SetSignal }, { "SetExcept", ex_SetExcept }, { "Wait", ex_Wait }, { "Signal", ex_Signal },
    { "AllocSignal", ex_AllocSignal }, { "FreeSignal", ex_FreeSignal }, { "AllocTrap", ex_AllocTrap }, { "FreeTrap", ex_FreeTrap },
    { "AddPort", ex_AddPort }, { "RemPort", ex_RemPort }, { "PutMsg", ex_PutMsg }, { "GetMsg", ex_GetMsg },
    { "ReplyMsg", ex_ReplyMsg }, { "WaitPort", ex_WaitPort }, { "FindPort", ex_FindPort },
    { "AddLibrary", ex_AddLibrary }, { "RemLibrary", ex_Zero }, { "OldOpenLibrary", ex_OldOpenLibrary },
    { "TaggedOpenLibrary", ex_TaggedOpenLibrary },
    { "CloseLibrary", ex_CloseLibrary }, { "SetFunction", ex_SetFunction }, { "SumLibrary", ex_Nop },
    { "AddDevice", ex_AddDevice }, { "RemDevice", ex_Zero }, { "OpenDevice", ex_OpenDevice }, { "CloseDevice", ex_CloseDevice },
    { "DoIO", ex_DoIO }, { "SendIO", ex_SendIO }, { "CheckIO", ex_CheckIO }, { "WaitIO", ex_WaitIO }, { "AbortIO", ex_AbortIO },
    { "AddResource", ex_AddResource }, { "RemResource", ex_Remove }, { "OpenResource", ex_OpenResource },
    { "RawIOInit", ex_Nop }, { "RawMayGetChar", ex_RawMayGetChar }, { "RawPutChar", ex_RawPutChar },
    { "RawDoFmt", ex_RawDoFmt }, { "GetCC", ex_GetCC }, { "TypeOfMem", ex_TypeOfMem },
    { "Procure", ex_Zero }, { "Vacate", ex_Nop }, { "OpenLibrary", ex_OpenLibrary },
    { "InitSemaphore", ex_InitSemaphore }, { "ObtainSemaphore", ex_ObtainSemaphore },
    { "ReleaseSemaphore", ex_ReleaseSemaphore }, { "AttemptSemaphore", ex_AttemptSemaphore },
    { "ObtainSemaphoreList", ex_Nop }, { "ReleaseSemaphoreList", ex_Nop }, { "FindSemaphore", ex_FindSemaphore },
    { "AddSemaphore", ex_AddSemaphore }, { "RemSemaphore", ex_RemSemaphore }, { "SumKickData", ex_Zero },
    { "AddMemList", ex_Nop }, { "CopyMem", ex_CopyMem }, { "CopyMemQuick", ex_CopyMem },
    { "CacheClearU", ex_CacheClearU }, { "CacheClearE", ex_CacheClearE }, { "CacheControl", ex_CacheControl },
    { "CreateIORequest", ex_CreateIORequest }, { "DeleteIORequest", ex_DeleteIORequest },
    { "CreateMsgPort", ex_CreateMsgPort }, { "DeleteMsgPort", ex_DeleteMsgPort },
    { "ObtainSemaphoreShared", ex_ObtainSemaphore }, { "AllocVec", ex_AllocVec }, { "FreeVec", ex_FreeVec },
    { "CreatePool", ex_CreatePool }, { "DeletePool", ex_DeletePool }, { "AllocPooled", ex_AllocPooled },
    { "FreePooled", ex_FreePooled }, { "AttemptSemaphoreShared", ex_AttemptSemaphore },
    { "ColdReboot", ex_ColdReboot }, { "Allocate", ex_Allocate }, { "Deallocate", ex_Deallocate }, { "StackSwap", ex_StackSwap },
    { "CachePreDMA", ex_Zero }, { "CachePostDMA", ex_Nop }, { "AddMemHandler", ex_Nop }, { "RemMemHandler", ex_Nop },
    { "MakeFunctions", ex_MakeFunctions }, { "MakeLibrary", ex_MakeLibrary },
    { "InitStruct", ex_InitStruct }, { "InitResident", ex_InitResident },
    { "FindResident", ex_FindResident },
    { 0, 0 }
};

static void on_sigint(int sig)
{
    (void)sig;
#ifdef _WIN32
    signal(SIGINT, on_sigint);       /* Windows resets the handler after each signal */
#endif
    if (g_sigint) {   /* second Ctrl-C while the first is still unhandled */
        static const char m[] = "\n*** Break (program did not react to Ctrl-C)\n";
        if (write(2, m, sizeof m - 1)) {}
        _exit(130);
    }
    g_sigint = 1;
}

/* tc_TrapCode of the running task: its exception handler, if it set one */
static uint32_t task_trap_code(void) { return g_this_task ? rd32(g_this_task + 50) : 0; }

static const char *guru_who(void)
{
    uint32_t t = g_execbase ? rd32(g_execbase + 276) : 0;      /* ThisTask */
    uint32_t n = t && mem_valid(t, 14) ? rd32(t + 10) : 0;
    if (!n || !mem_valid(n, 1)) return NULL;
    static char u[128];                                         /* Latin-1 to UTF-8 */
    size_t k = 0;
    for (const unsigned char *p = H(n); *p && k < sizeof u - 3; p++)
        if (*p < 0x80) u[k++] = (char)*p;
        else { u[k++] = (char)(0xC0 | *p >> 6); u[k++] = (char)(0x80 | (*p & 0x3F)); }
    u[k] = 0;
    return u;
}

void exec_init(void)
{
    g_guru_who = guru_who;
    g_trap_code = task_trap_code;
    hle_register("exec.library", exec_natives);
    uint32_t eb = make_library("exec.library", 632, 40, 68);
    g_execbase = eb;
    wr32_raw(4, eb);    /* AbsExecBase */
    wr16(eb + 34, 40);  /* SoftVer */
    wr32(eb + 62, CHIP_BASE + CHIP_SIZE);              /* MaxLocMem */
    wr32(eb + 78, FAST_BASE + g_fast_size);            /* MaxExtMem */
    wr8(eb + EB_IDNEST, 0xFF);
    wr8(eb + EB_TDNEST, 0xFF);
    wr16(eb + EB_ATTNFLAGS, 0x33);   /* 68010 | 68020 | 68881 | 68882 */
    wr8(eb + 530, 50);               /* VBlankFrequency */
    wr8(eb + 531, 50);               /* PowerSupplyFrequency */
    wr32(eb + 568, 709379);          /* ex_EClockFrequency (PAL) */
    static const int lists[] = { 322, 336, 350, 364, 378, 392, 406, 420, 532 };
    for (unsigned i = 0; i < sizeof lists / sizeof *lists; i++) list_init(eb + lists[i]);
    list_addtail(eb + EB_LIBLIST, eb);
    {   /* MemList: fast RAM first, as exec sorts it by priority */
        static const char *const nm[2] = { "chip memory", "expansion memory" };
        uint32_t h[2];
        for (int i = 1; i >= 0; i--) {
            h[i] = mem_alloc(32, MEMF_PUBLIC | MEMF_CLEAR | (i ? 0 : MEMF_CHIP));   /* in its own RAM, as on an Amiga */
            wr8(h[i] + LN_TYPE, 10);                       /* NT_MEMORY */
            wr8(h[i] + LN_PRI, i ? 0 : (uint32_t)-10);
            wr32(h[i] + LN_NAME, guest_strdup(nm[i]));
            wr16(h[i] + 14, i ? 1 | 4 : 1 | 2);            /* MEMF_PUBLIC|MEMF_FAST / |MEMF_CHIP */
            wr32(h[i] + 20, i ? FAST_BASE : 0x1000);       /* mh_Lower */
            wr32(h[i] + 24, i ? FAST_BASE + g_fast_size : CHIP_BASE + CHIP_SIZE);   /* mh_Upper */
            list_addtail(eb + 322, h[i]);
        }
        mem_set_headers(h[0], h[1]);
    }
    {   /* draco.resource: the DraCo is the Amiga-compatible machine without
           custom chips, as ami68x is. Programs that look for it (Personal
           Paint's blitting libraries, for one) then do all their drawing with
           the CPU and graphics.library instead of programming the blitter. */
        uint32_t r = mem_alloc(34, MEMF_PUBLIC | MEMF_CLEAR);
        wr8(r + LN_TYPE, 8);                                   /* NT_RESOURCE */
        wr32(r + LN_NAME, guest_strdup("draco.resource"));
        wr16(r + 16, 34);                                      /* lib_PosSize */
        enqueue(eb + EB_RESLIST, r);
    }

#ifdef _WIN32
    signal(SIGINT, on_sigint);
#else
    struct sigaction sa = { 0 };
    sa.sa_handler = on_sigint;
    sigaction(SIGINT, &sa, NULL);
#endif
}
