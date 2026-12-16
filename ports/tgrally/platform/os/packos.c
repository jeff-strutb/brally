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

int pkos_commit(void *base, size_t from, size_t to)
{
    return VirtualAlloc((char *)base + from, to - from, MEM_COMMIT, PAGE_READWRITE) != NULL;
}

int pkos_exe_path(char *path, size_t n)
{
    DWORD k = GetModuleFileNameA(NULL, path, (DWORD)n);
    return k > 0 && k < n;
}

void pkos_setenv(const char *name, const char *value)
{
    char e[1100];
    snprintf(e, sizeof e, "%s=%s", name, value ? value : "");
    _putenv(e);
}

intptr_t pkos_spawn(const char *exe, const char *const *argv)
{
    char cmd[4096];
    size_t k = 0;
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    int i;
    for (i = 0; argv[i]; i++) {
        k += (size_t)snprintf(cmd + k, sizeof cmd - k, "%s\"%s\"", i ? " " : "", argv[i]);
        if (k >= sizeof cmd)
            return 0;
    }
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    if (!CreateProcessA(exe, cmd, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi))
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
#include <spawn.h>
#ifdef __APPLE__
#include <TargetConditionals.h>
#include <mach-o/dyld.h>
#endif
extern char **environ;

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
#if defined(__APPLE__) && TARGET_OS_IPHONE
    (void)exe, (void)argv;                  /* an app cannot start another process */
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
