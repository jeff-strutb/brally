/* packos.c: the operating system's side of the converter (packrt.h), with the
 * system's own headers: address space for the pack's arena, this program's
 * file, and the second run of the converter as a process. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <sys/stat.h>
#include "packrt.h"

#ifdef _WIN32
#include <windows.h>

void *pkos_reserve(size_t n, uintptr_t hint)
{
    void *p = hint ? VirtualAlloc((void *)hint, n, MEM_RESERVE, PAGE_READWRITE) : NULL;
    return p ? p : VirtualAlloc(NULL, n, MEM_RESERVE, PAGE_READWRITE);
}

void pkos_release(void *base, size_t n) { (void)n; VirtualFree(base, 0, MEM_RELEASE); }

int pkos_commit(void *base, size_t from, size_t to)
{
    return VirtualAlloc((char *)base + from, to - from, MEM_COMMIT, PAGE_READWRITE) != NULL;
}

/* paths are UTF-8 here, the system's wide strings below */
static wchar_t *wide(const char *s)
{
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    wchar_t *w = (wchar_t *)malloc(sizeof(wchar_t) * (size_t)(n > 0 ? n : 1));
    if (w)
        MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n > 0 ? n : 1);
    return w;
}

int pkos_exe_path(char *path, size_t n)
{
    wchar_t w[2048];
    DWORD k = GetModuleFileNameW(NULL, w, 2048);
    return k > 0 && k < 2048 && WideCharToMultiByte(CP_UTF8, 0, w, -1, path, (int)n, NULL, NULL) > 0;
}

void pkos_setenv(const char *name, const char *value)
{
    char e[1100];
    snprintf(e, sizeof e, "%s=%s", name, value ? value : "");
    _putenv(e);
}

intptr_t pkos_spawn(const char *exe, const char *const *argv)
{
    wchar_t *wexe = wide(exe), *cmd, *w;
    size_t len = 1;
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    int i, ok;
    for (i = 0; argv[i]; i++)
        len += strlen(argv[i]) * 2 + 3;
    cmd = (wchar_t *)calloc(len, sizeof(wchar_t));
    if (!wexe || !cmd) {
        free(wexe);
        free(cmd);
        return 0;
    }
    for (i = 0; argv[i]; i++) {
        if ((w = wide(argv[i]))) {
            wcscat(cmd, i ? L" \"" : L"\"");
            wcscat(cmd, w);
            wcscat(cmd, L"\"");
            free(w);
        }
    }
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    ok = CreateProcessW(wexe, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi);
    free(wexe);
    free(cmd);
    if (!ok)
        return 0;
    CloseHandle(pi.hThread);
    return (intptr_t)pi.hProcess;
}

int pkos_wait(intptr_t proc)
{
    DWORD st = 0;
    if (WaitForSingleObject((HANDLE)proc, INFINITE) != WAIT_OBJECT_0 || !GetExitCodeProcess((HANDLE)proc, &st))
        st = (DWORD)-1;
    CloseHandle((HANDLE)proc);
    return (int)st;
}
#else
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __APPLE__
#include <TargetConditionals.h>
#include <mach-o/dyld.h>
#endif
/* (an app on a phone cannot start another process) */
#if (defined(__APPLE__) && TARGET_OS_IPHONE) || defined(__ANDROID__)
#define NO_SPAWN 1
#else
#include <spawn.h>
extern char **environ;
#endif

void *pkos_reserve(size_t n, uintptr_t hint)
{
    int fl = MAP_PRIVATE | MAP_ANON;
    void *p;
#ifdef MAP_NORESERVE
    fl |= MAP_NORESERVE;
#endif
    p = mmap((void *)hint, n, PROT_READ | PROT_WRITE, fl, -1, 0);
    return p == MAP_FAILED ? NULL : p;
}

void pkos_release(void *base, size_t n) { munmap(base, n); }

int pkos_commit(void *base, size_t from, size_t to)
{
    (void)base, (void)from, (void)to;
    return 1;
}

int pkos_exe_path(char *path, size_t n)
{
#ifdef __APPLE__
    uint32_t sz = (uint32_t)n;
    char tmp[4096];
    if (_NSGetExecutablePath(path, &sz) != 0)
        return 0;
    if (realpath(path, tmp) && strlen(tmp) < n)
        strcpy(path, tmp);
    return 1;
#else
    ssize_t k = readlink("/proc/self/exe", path, n - 1);
    if (k <= 0)
        return 0;
    path[k] = 0;
    return 1;
#endif
}

void pkos_setenv(const char *name, const char *value)
{
    if (value)
        setenv(name, value, 1);
    else
        unsetenv(name);
}

intptr_t pkos_spawn(const char *exe, const char *const *argv)
{
#ifdef NO_SPAWN
    (void)exe, (void)argv;
    return 0;
#else
    pid_t pid;
    if (posix_spawn(&pid, exe, NULL, NULL, (char *const *)argv, environ) != 0)
        return 0;
    return (intptr_t)pid;
#endif
}

int pkos_wait(intptr_t proc)
{
    int st = 0;
    if (waitpid((pid_t)proc, &st, 0) < 0)
        return -1;
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}
#endif

int pkos_is_dir(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0 && (st.st_mode & S_IFMT) == S_IFDIR;
}
