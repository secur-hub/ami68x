/* ami68x.com: ami68x for the Command Prompt and PowerShell.
 *
 * ami68x.exe is a Windows program with no console of its own, so that a
 * double click, a file opened with it and a game from the Workbench open no
 * console window. Started from the Command Prompt or PowerShell it writes
 * and reads in theirs (win32.c), but they do not wait for a Windows
 * program: the prompt would come back at once. ami68x.com is a console
 * program, which they wait for: it starts the ami68x.exe next to it with
 * the same arguments, the same console and the same standard handles (a
 * pipe or a file stays one), waits for it and gives back its exit code.
 * Typed as "ami68x", without the extension, .com comes before .exe. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wchar.h>

/* the command line after the program's own name */
static const wchar_t *rest(const wchar_t *c)
{
    if (*c == L'"') { c++; while (*c && *c != L'"') c++; if (*c) c++; }
    else while (*c && *c != L' ' && *c != L'\t') c++;
    while (*c == L' ' || *c == L'\t') c++;
    return c;
}

static HANDLE inherited(DWORD which)
{
    HANDLE h = GetStdHandle(which);
    if (h && h != INVALID_HANDLE_VALUE) SetHandleInformation(h, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
    return h;
}

int main(void)
{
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
    wcscpy(line, L"\"");
    wcscat(line, exe);
    wcscat(line, L"\"");
    if (*r) { wcscat(line, L" "); wcscat(line, r); }
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof si);
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = inherited(STD_INPUT_HANDLE);
    si.hStdOutput = inherited(STD_OUTPUT_HANDLE);
    si.hStdError = inherited(STD_ERROR_HANDLE);
    SetConsoleCtrlHandler(NULL, TRUE);            /* Ctrl+C is ami68x's: it shares the console; this one waits */
    if (!CreateProcessW(exe, line, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi)) {
        LANGID lang = PRIMARYLANGID(GetUserDefaultUILanguage());
        DWORD w;
        const wchar_t *m = lang == LANG_ITALIAN ? L"ami68x.com: non trovo ami68x.exe nella stessa cartella\r\n"
                                                : L"ami68x.com: ami68x.exe is not in the same folder\r\n";
        HANDLE e = GetStdHandle(STD_ERROR_HANDLE);
        if (!WriteConsoleW(e, m, (DWORD)wcslen(m), &w, NULL)) {
            char a[160];
            int k = WideCharToMultiByte(CP_UTF8, 0, m, -1, a, sizeof a, NULL, NULL);
            if (k > 1) WriteFile(e, a, (DWORD)k - 1, &w, NULL);
        }
        return 20;
    }
    CloseHandle(pi.hThread);
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    return (int)code;
}
