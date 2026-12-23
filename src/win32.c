/* ami68x on Windows: the Win32 side of src/win/compat.h */
#ifdef _WIN32
#pragma GCC diagnostic ignored "-Warray-bounds"   /* GetCurrentFiber() in the mingw headers */
#undef getenv
#undef getcwd
#undef rename
#include <windows.h>
#include <conio.h>
#include <io.h>
#include <errno.h>
#include <string.h>
#include "win/sys/mman.h"
#include "win/sys/statvfs.h"
#include "win/sys/select.h"

int win_dclick_ms(void) { return (int)GetDoubleClickTime(); }
int win_lang_italian(void) { return PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_ITALIAN; }

static void slashes(char *p) { for (; *p; p++) if (*p == '\\') *p = '/'; }

/* --- another ami68x (util.h: host_spawn_self) --- */

static void cmd_quote(char *out, size_t max, size_t *o, const char *a)
{
    /* CommandLineToArgvW's rules: backslashes double only before a quote */
    if (*o + 1 < max) out[(*o)++] = '"';
    for (const char *p = a; *p; p++) {
        size_t bs = 0;
        while (*p == '\\') { bs++; p++; }
        size_t times = !*p ? bs * 2 : *p == '"' ? bs * 2 + 1 : bs;
        for (size_t k = 0; k < times && *o + 1 < max; k++) out[(*o)++] = '\\';
        if (!*p) break;
        if (*o + 1 < max) out[(*o)++] = *p;
    }
    if (*o + 2 < max) { out[(*o)++] = '"'; out[(*o)++] = ' '; }
    out[*o] = 0;
}

static int spawn(const char *const *args, int n, const char *cwd, HANDLE *proc)
{
    char self[MAX_PATH];
    DWORD l = GetModuleFileNameA(NULL, self, sizeof self);
    if (!l || l >= sizeof self) return -1;
    char line[32768];
    size_t o = 0;
    cmd_quote(line, sizeof line, &o, self);
    for (int i = 0; i < n; i++) cmd_quote(line, sizeof line, &o, args[i]);
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    /* with no console window of our own (started by a double click), the
     * other ami68x would open one: a game from the Workbench with a console
     * window behind it. Without: what it writes goes into its log */
    DWORD flags = GetConsoleWindow() == NULL ? CREATE_NO_WINDOW : 0;
    if (!CreateProcessA(self, line, NULL, NULL, FALSE, flags, NULL, cwd, &si, &pi)) return -1;
    AllowSetForegroundWindow(pi.dwProcessId);     /* its window in front */
    CloseHandle(pi.hThread);
    if (proc) *proc = pi.hProcess;
    else CloseHandle(pi.hProcess);
    return 0;
}

int host_spawn_self(const char *const *args, int n, const char *cwd) { return spawn(args, n, cwd, NULL); }

int host_hold_file(const char *path)
{
    /* shared with nobody, and never closed: Windows does it at the end */
    HANDLE h = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    return h != INVALID_HANDLE_VALUE || GetLastError() != ERROR_SHARING_VIOLATION;
}

int host_spawn_self_h(const char *const *args, int n, const char *cwd, intptr_t *h)
{
    HANDLE p = NULL;
    int r = spawn(args, n, cwd, &p);
    *h = (intptr_t)p;
    return r;
}

int host_spawn_ended(intptr_t h, int *code)
{
    if (WaitForSingleObject((HANDLE)h, 0) != WAIT_OBJECT_0) return 0;
    DWORD c = 0;
    *code = GetExitCodeProcess((HANDLE)h, &c) ? (int)c : -1;
    CloseHandle((HANDLE)h);
    return 1;
}

/* --- memory --- */

static DWORD win_prot(int prot)
{
    if (prot & PROT_EXEC) return prot & PROT_WRITE ? PAGE_EXECUTE_READWRITE : PAGE_EXECUTE_READ;
    if (prot & PROT_WRITE) return PAGE_READWRITE;
    if (prot & PROT_READ) return PAGE_READONLY;
    return PAGE_NOACCESS;
}

void *mmap(void *addr, size_t len, int prot, int flags, int fd, off_t off)
{
    (void)flags; (void)fd; (void)off;
    void *p = prot == PROT_NONE ? VirtualAlloc(addr, len, MEM_RESERVE, PAGE_NOACCESS)
                                : VirtualAlloc(addr, len, MEM_RESERVE | MEM_COMMIT, win_prot(prot));
    return p ? p : MAP_FAILED;
}

int host_mem_protect(void *p, size_t n, int mode)
{
    DWORD old;
    return VirtualProtect(p, n, mode == 0 ? PAGE_NOACCESS : mode == 1 ? PAGE_READONLY : PAGE_READWRITE, &old) ? 0 : -1;
}

int munmap(void *addr, size_t len) { (void)len; return VirtualFree(addr, 0, MEM_RELEASE) ? 0 : -1; }

int mprotect(void *addr, size_t len, int prot)
{
    if (prot == PROT_NONE) return VirtualFree(addr, len, MEM_DECOMMIT) ? 0 : -1;
    if (!VirtualAlloc(addr, len, MEM_COMMIT, win_prot(prot))) return -1;
    DWORD old;
    return VirtualProtect(addr, len, win_prot(prot), &old) ? 0 : -1;
}

/* --- files --- */

char *realpath(const char *path, char *resolved)
{
    char buf[MAX_PATH * 2];
    if (!_fullpath(buf, path, sizeof buf)) return NULL;
    if (GetFileAttributesA(buf) == INVALID_FILE_ATTRIBUTES) { errno = ENOENT; return NULL; }
    slashes(buf);
    size_t n = strlen(buf);
    if (n > 3 && buf[n - 1] == '/') buf[n - 1] = 0;   /* "C:/" keeps its slash */
    if (!resolved) return _strdup(buf);
    snprintf(resolved, 4096, "%s", buf);
    return resolved;
}

ssize_t pread(int fd, void *buf, size_t n, off_t off)
{
    if (_lseeki64(fd, off, SEEK_SET) < 0) return -1;
    return read(fd, buf, (unsigned)n);
}

ssize_t pwrite(int fd, const void *buf, size_t n, off_t off)
{
    if (_lseeki64(fd, off, SEEK_SET) < 0) return -1;
    return write(fd, buf, (unsigned)n);
}

char *strndup(const char *s, size_t n)
{
    size_t l = strnlen(s, n);
    char *d = malloc(l + 1);
    if (d) { memcpy(d, s, l); d[l] = 0; }
    return d;
}

char *win_getcwd(char *buf, size_t size)
{
    if (!_getcwd(buf, (int)size)) return NULL;
    slashes(buf);
    return buf;
}

char *win_getenv(const char *name)
{
    static char home[MAX_PATH], tmp[MAX_PATH];
    char *v = getenv(name);
    if (v && *v) return v;
    if (!strcmp(name, "HOME") && (v = getenv("USERPROFILE"))) { snprintf(home, sizeof home, "%s", v); slashes(home); return home; }
    if (!strcmp(name, "TMPDIR") && ((v = getenv("TEMP")) || (v = getenv("TMP")))) { snprintf(tmp, sizeof tmp, "%s", v); slashes(tmp); return tmp; }
    return v;
}

int win_rename(const char *from, const char *to)
{
    if (MoveFileExA(from, to, MOVEFILE_REPLACE_EXISTING)) return 0;
    errno = GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND ? ENOENT : EACCES;
    return -1;
}

int statvfs(const char *path, struct statvfs *sv)
{
    ULARGE_INTEGER avail, total, freeb;
    if (!GetDiskFreeSpaceExA(path, &avail, &total, &freeb)) return -1;
    sv->f_bsize = sv->f_frsize = 512;
    sv->f_blocks = total.QuadPart / 512;
    sv->f_bfree = freeb.QuadPart / 512;
    sv->f_bavail = avail.QuadPart / 512;
    return 0;
}

int win_select(int n, fd_set *r, void *w, void *e, struct timeval *tv)
{
    (void)n; (void)w; (void)e;
    if (!r || r->fd != 0) return 1;
    HANDLE h = GetStdHandle(STD_INPUT_HANDLE);
    DWORD ms = tv ? (DWORD)(tv->tv_sec * 1000 + tv->tv_usec / 1000) : INFINITE;
    DWORD mode;
    if (!GetConsoleMode(h, &mode)) return 1;          /* a pipe or a file: there is data or EOF */
    DWORD start = GetTickCount();
    for (;;) {
        if (_kbhit()) return 1;
        DWORD el = GetTickCount() - start;
        if (ms != INFINITE && el >= ms) return 0;
        Sleep(10);
    }
}

/* --- fibers --- */

void *win_fiber_main(void)
{
    void *f = GetCurrentFiber();
    if (f && f != (void *)0x1E00) return f;          /* already a fiber */
    return ConvertThreadToFiber(NULL);
}

static void (*fiber_fn)(void);
static VOID CALLBACK fiber_start(LPVOID arg) { void (*fn)(void) = (void (*)(void))arg; fn(); }
void *win_fiber_new(size_t stack, void (*fn)(void)) { (void)fiber_fn; return CreateFiber(stack, fiber_start, (LPVOID)fn); }
void win_fiber_switch(void *fiber) { SwitchToFiber(fiber); }
void win_fiber_free(void *fiber) { DeleteFiber(fiber); }

/* --- faults --- */

static void (*fault_fn)(uintptr_t, uintptr_t);
static int (*mmio_fn)(uintptr_t, uint64_t *, uint64_t *const[16]);
static LONG CALLBACK on_fault(EXCEPTION_POINTERS *ep)
{
    DWORD code = ep->ExceptionRecord->ExceptionCode;
    if (code != EXCEPTION_ACCESS_VIOLATION && code != EXCEPTION_IN_PAGE_ERROR) return EXCEPTION_CONTINUE_SEARCH;
    uintptr_t addr = ep->ExceptionRecord->NumberParameters >= 2 ? (uintptr_t)ep->ExceptionRecord->ExceptionInformation[1] : 0;
    CONTEXT *x = ep->ContextRecord;
    uint64_t *const regs[16] = { &x->Rax, &x->Rcx, &x->Rdx, &x->Rbx, &x->Rsp, &x->Rbp, &x->Rsi, &x->Rdi,
                                 &x->R8, &x->R9, &x->R10, &x->R11, &x->R12, &x->R13, &x->R14, &x->R15 };
    if (mmio_fn && mmio_fn(addr, &x->Rip, regs)) return EXCEPTION_CONTINUE_EXECUTION;
    if (fault_fn) fault_fn(addr, (uintptr_t)ep->ContextRecord->Rip);
    return EXCEPTION_CONTINUE_SEARCH;
}
void win_fault_handler(void (*fn)(uintptr_t, uintptr_t)) { fault_fn = fn; AddVectoredExceptionHandler(1, on_fault); }
void win_mmio_handler(int (*fn)(uintptr_t, uint64_t *, uint64_t *const[16])) { mmio_fn = fn; }

/* stdin, stdout and stderr on the console ami68x has now, where they go
 * nowhere (a Windows program gets no handles of its own); a pipe or a file
 * given to it stays */
static void reopen(FILE *f, int fd, DWORD which, const char *dev, const char *mode)
{
    DWORD t = GetFileType(GetStdHandle(which));
    if (t != FILE_TYPE_UNKNOWN && t != FILE_TYPE_CHAR) return;
    if (!freopen(dev, mode, f)) return;
    if (_fileno(f) != fd) _dup2(_fileno(f), fd);  /* the Amiga's Input()/Output() use the descriptors 0, 1, 2 */
    SetStdHandle(which, (HANDLE)_get_osfhandle(fd));
}

void win_console_streams(void)
{
    reopen(stdin, 0, STD_INPUT_HANDLE, "CONIN$", "rb");
    reopen(stdout, 1, STD_OUTPUT_HANDLE, "CONOUT$", "wb");
    reopen(stderr, 2, STD_ERROR_HANDLE, "CONOUT$", "wb");
    setvbuf(stderr, NULL, _IONBF, 0);
}

/* ami68x.exe is a Windows program, with no console of its own: a double
 * click, a file opened with it and a game from the Workbench open no
 * console window. Started from the Command Prompt or PowerShell (or by
 * ami68x.com, which waits for it there), it writes and reads in theirs */
int win_console_new(void)
{
    DWORD t = GetFileType(GetStdHandle(STD_OUTPUT_HANDLE));
    if (GetConsoleWindow() || t != FILE_TYPE_UNKNOWN) return 0;   /* a console, a pipe or a file: it has somewhere to write */
    if (!AllocConsole()) return 0;
    win_console_streams();
    return 1;
}

/* the console as a terminal: each key at once, unread by Windows (Ctrl+C
 * too), the arrows as escape sequences */
void win_console_raw(int on)
{
    static DWORD old;
    static int have;
    static HANDLE in;
    if (on) {
        _setmode(0, _O_BINARY); _setmode(1, _O_BINARY);     /* the CRs are NetBSD's own */
        if (!GetConsoleMode((HANDLE)_get_osfhandle(0), &old)) return;       /* a pipe or a file */
        /* not stdin's handle: it can be for reading only, and changing the mode asks for writing too */
        in = CreateFileA("CONIN$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        HANDLE out = CreateFileA("CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        DWORD m;
        if (out != INVALID_HANDLE_VALUE && GetConsoleMode(out, &m)) SetConsoleMode(out, m | 0x0004);        /* vi's sequences */
        have = in != INVALID_HANDLE_VALUE && SetConsoleMode(in, 0x0200 /* ENABLE_VIRTUAL_TERMINAL_INPUT */);
    } else if (have) { SetConsoleMode(in, old); have = 0; }
}

void win_init(void)
{
    _fmode = _O_BINARY;                               /* Amiga files are bytes: no CR/LF translation */
    if (AttachConsole(ATTACH_PARENT_PROCESS)) win_console_streams();
    SetConsoleOutputCP(CP_UTF8);                      /* ami68x writes the Amiga's Latin-1 as UTF-8 */
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode;
    if (GetConsoleMode(out, &mode))                   /* the console's ANSI sequences (CSI) */
        SetConsoleMode(out, mode | 0x0004 /* ENABLE_VIRTUAL_TERMINAL_PROCESSING */);
}
#endif
