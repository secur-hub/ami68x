/* ami68xw.exe: ami68x for the double click, with no console window.
 *
 * ami68x.exe is a console program, so that it can run Amiga CLI programs in
 * the Command Prompt and PowerShell and be waited for there. Started from
 * Explorer, Windows gives it a console window before it even starts: it
 * lets it go at once, but the window flashes for a moment. ami68xw.exe is a
 * Windows program (no console): the double click on it, on a disk or a game
 * associated with it, and Send To start ami68x.exe next to it with no
 * console window (CREATE_NO_WINDOW), the same arguments, and wait for it.
 * What ami68x writes goes into its log (%USERPROFILE%\.ami68x). A file that
 * is not a disk or a game (an Amiga CLI program) gets a console window, as
 * from ami68x.exe, to show what it writes. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <wchar.h>

static int ends(const wchar_t *s, const wchar_t *e)
{
    size_t n = wcslen(s), m = wcslen(e);
    return n >= m && !_wcsicmp(s + n - m, e);
}

/* 1: no console window for these arguments */
static int quiet(void)
{
    int n = 0;
    wchar_t **a = CommandLineToArgvW(GetCommandLineW(), &n);
    int q = 1;
    if (a && n >= 2 && a[1][0] != L'-') {
        static const wchar_t *const ext[] = { L".adf", L".hdf", L".slave", L".lha", L".lzh", L".info" };
        q = 0;
        for (size_t k = 0; k < sizeof ext / sizeof ext[0]; k++) if (ends(a[1], ext[k])) q = 1;
    }
    if (a) LocalFree(a);
    return q;
}

/* the command line after the program's own name */
static const wchar_t *rest(const wchar_t *c)
{
    if (*c == L'"') { c++; while (*c && *c != L'"') c++; if (*c) c++; }
    else while (*c && *c != L' ' && *c != L'\t') c++;
    while (*c == L' ' || *c == L'\t') c++;
    return c;
}

int WINAPI WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmd, int show)
{
    (void)inst; (void)prev; (void)cmd; (void)show;
    wchar_t exe[MAX_PATH];
    DWORD l = GetModuleFileNameW(NULL, exe, MAX_PATH);
    if (!l || l >= MAX_PATH - 16) return 20;
    wchar_t *b = wcsrchr(exe, L'\\');
    b = b ? b + 1 : exe;
    wcscpy(b, L"ami68x.exe");
    const wchar_t *r = rest(GetCommandLineW());
    size_t n = wcslen(exe) + wcslen(r) + 4;
    wchar_t *line = HeapAlloc(GetProcessHeap(), 0, n * sizeof(wchar_t));
    if (!line) return 20;
    wcscpy(line, L"\"");                          /* not wsprintfW: it stops at 1024 */
    wcscat(line, exe);
    wcscat(line, L"\"");
    if (*r) { wcscat(line, L" "); wcscat(line, r); }
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof si);
    si.cb = sizeof si;
    if (!CreateProcessW(exe, line, NULL, NULL, FALSE, quiet() ? CREATE_NO_WINDOW : CREATE_NEW_CONSOLE, NULL, NULL, &si, &pi)) {
        wchar_t m[MAX_PATH + 160];
        LANGID lang = PRIMARYLANGID(GetUserDefaultUILanguage());
        wsprintfW(m, lang == LANG_ITALIAN ? L"Non riesco ad avviare %s: deve stare nella stessa cartella di ami68xw.exe."
                                          : L"Cannot start %s: it must be in the same folder as ami68xw.exe.", exe);
        MessageBoxW(NULL, m, L"ami68x", MB_OK | MB_ICONERROR);
        return 20;
    }
    AllowSetForegroundWindow(pi.dwProcessId);     /* its windows in front */
    CloseHandle(pi.hThread);
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    return (int)code;
}
