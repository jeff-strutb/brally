/* util.c: files and folders by UTF-8 path, on POSIX and Windows. */
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include "rb_int.h"

#ifdef _WIN32
#include <windows.h>
#include <io.h>
#include <bcrypt.h>
#else
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

void rb_err(char *err, size_t errlen, const char *fmt, ...)
{
    va_list ap;
    if (!err || !errlen)
        return;
    va_start(ap, fmt);
    vsnprintf(err, errlen, fmt, ap);
    va_end(ap);
}

void rb_join(char *out, size_t n, const char *a, const char *b)
{
    size_t la = strlen(a);
    if (la && (a[la - 1] == '/' || a[la - 1] == '\\'))
        snprintf(out, n, "%s%s", a, b);
    else
        snprintf(out, n, "%s%c%s", a, RB_SEP, b);
}

void rb_dirname(char *out, size_t n, const char *path)
{
    const char *s = strrchr(path, '/');
#ifdef _WIN32
    const char *t = strrchr(path, '\\');
    if (t && (!s || t > s))
        s = t;
#endif
    if (!s) {
        snprintf(out, n, ".");
        return;
    }
    snprintf(out, n, "%.*s", (int)(s - path), path);
    if (!out[0])
        snprintf(out, n, "%c", RB_SEP);
}

static int add_name(char **all, size_t *n, int *k, const char *name)
{
    size_t l = strlen(name) + 1;
    char *p = realloc(*all, *n + l);
    if (!p)
        return 0;
    memcpy(p + *n, name, l);
    *all = p;
    *n += l;
    ++*k;
    return 1;
}

#ifdef _WIN32
static wchar_t *wide(const char *s)
{
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    wchar_t *w = malloc(sizeof(wchar_t) * (size_t)(n > 0 ? n : 1));
    if (w)
        MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n > 0 ? n : 1);
    return w;
}

FILE *rb_fopen(const char *path, const char *mode)
{
    wchar_t *wp = wide(path), *wm = wide(mode);
    FILE *f = wp && wm ? _wfopen(wp, wm) : NULL;
    free(wp);
    free(wm);
    return f;
}

int rb_seek(FILE *f, uint64_t off) { return _fseeki64(f, (long long)off, SEEK_SET) == 0; }

uint64_t rb_file_size(const char *path)
{
    WIN32_FILE_ATTRIBUTE_DATA a;
    wchar_t *w = wide(path);
    int ok = w && GetFileAttributesExW(w, GetFileExInfoStandard, &a);
    free(w);
    return ok && !(a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        ? ((uint64_t)a.nFileSizeHigh << 32 | a.nFileSizeLow) : 0;
}

static DWORD attrs(const char *path)
{
    wchar_t *w = wide(path);
    DWORD a = w ? GetFileAttributesW(w) : INVALID_FILE_ATTRIBUTES;
    free(w);
    return a;
}

int rb_is_dir(const char *path)
{
    DWORD a = attrs(path);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

int rb_exists(const char *path) { return attrs(path) != INVALID_FILE_ATTRIBUTES; }

static int mkdir1(const char *path)
{
    wchar_t *w = wide(path);
    int ok = w && (CreateDirectoryW(w, NULL) || GetLastError() == ERROR_ALREADY_EXISTS);
    free(w);
    return ok;
}

int rb_rename(const char *from, const char *to)
{
    wchar_t *a = wide(from), *b = wide(to);
    int ok = a && b && MoveFileExW(a, b, MOVEFILE_REPLACE_EXISTING);
    free(a);
    free(b);
    return ok;
}

int rb_rmtree(const char *path)
{
    char pat[2048], child[2048];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    wchar_t *w;
    int ok = 1;
    DWORD a = attrs(path);
    if (a == INVALID_FILE_ATTRIBUTES)
        return 1;
    if (!(a & FILE_ATTRIBUTE_DIRECTORY)) {
        w = wide(path);
        SetFileAttributesW(w, FILE_ATTRIBUTE_NORMAL);
        ok = DeleteFileW(w) != 0;
        free(w);
        return ok;
    }
    rb_join(pat, sizeof pat, path, "*");
    w = wide(pat);
    h = FindFirstFileW(w, &fd);
    free(w);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            char name[1024];
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L".."))
                continue;
            WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, name, sizeof name, NULL, NULL);
            rb_join(child, sizeof child, path, name);
            ok &= rb_rmtree(child);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    w = wide(path);
    ok &= RemoveDirectoryW(w) != 0;
    free(w);
    return ok;
}

int rb_set_exec(const char *path) { (void)path; return 1; }
int rb_random(void *p, size_t n) { return BCryptGenRandom(NULL, p, (ULONG)n, BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0; }

void rb_user_dir(char *out, size_t n)
{
    wchar_t w[2048];
    char a[2048] = ".";
    DWORD k = GetEnvironmentVariableW(L"APPDATA", w, 2048);
    if (k && k < 2048)
        WideCharToMultiByte(CP_UTF8, 0, w, -1, a, sizeof a, NULL, NULL);
    rb_join(out, n, a, RB_BUILDER);
}

/* (the user's own folder is theirs alone already) */
int rb_write_private(const char *path, const void *p, size_t n) { return !rb_exists(path) && rb_write_file(path, p, n); }

/* the names in a folder, one after another, each ended by a 0; how many */
static int names(const char *dir, char **out)
{
    char pat[2048], name[1024];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    wchar_t *w;
    size_t n = 0;
    int k = 0;
    *out = NULL;
    rb_join(pat, sizeof pat, dir, "*");
    w = wide(pat);
    h = FindFirstFileW(w, &fd);
    free(w);
    if (h == INVALID_HANDLE_VALUE)
        return -1;
    do {
        if (wcscmp(fd.cFileName, L".") && wcscmp(fd.cFileName, L"..") &&
            WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, name, sizeof name, NULL, NULL) && !add_name(out, &n, &k, name))
            k = -1;
    } while (k >= 0 && FindNextFileW(h, &fd));
    FindClose(h);
    return k;
}
#else
FILE *rb_fopen(const char *path, const char *mode) { return fopen(path, mode); }
int rb_seek(FILE *f, uint64_t off) { return fseeko(f, (off_t)off, SEEK_SET) == 0; }

uint64_t rb_file_size(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode) ? (uint64_t)st.st_size : 0;
}

int rb_is_dir(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

int rb_exists(const char *path)
{
    struct stat st;
    return lstat(path, &st) == 0;
}

static int mkdir1(const char *path) { return mkdir(path, 0755) == 0 || rb_is_dir(path); }
int rb_rename(const char *from, const char *to) { return rename(from, to) == 0; }

int rb_rmtree(const char *path)
{
    struct stat st;
    DIR *d;
    struct dirent *e;
    int ok = 1;
    if (lstat(path, &st) != 0)
        return 1;
    if (!S_ISDIR(st.st_mode))
        return unlink(path) == 0;
    if ((d = opendir(path)) != NULL) {
        while ((e = readdir(d)) != NULL) {
            char child[2048];
            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
                continue;
            rb_join(child, sizeof child, path, e->d_name);
            ok &= rb_rmtree(child);
        }
        closedir(d);
    }
    return ok & (rmdir(path) == 0);
}

int rb_set_exec(const char *path) { return chmod(path, 0755) == 0; }

static int names(const char *dir, char **out)
{
    DIR *d = opendir(dir);
    struct dirent *e;
    size_t n = 0;
    int k = 0;
    *out = NULL;
    if (!d)
        return -1;
    while (k >= 0 && (e = readdir(d)) != NULL)
        if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..") && !add_name(out, &n, &k, e->d_name))
            k = -1;
    closedir(d);
    return k;
}

int rb_random(void *p, size_t n)
{
    FILE *f = fopen("/dev/urandom", "rb");
    int ok = f && fread(p, 1, n, f) == n;
    if (f)
        fclose(f);
    return ok;
}

void rb_user_dir(char *out, size_t n)
{
    const char *home = getenv("HOME");
#ifdef __APPLE__
    snprintf(out, n, "%s/Library/Application Support/" RB_BUILDER, home ? home : ".");
#else
    const char *data = getenv("XDG_DATA_HOME");
    if (data && data[0] == '/')
        snprintf(out, n, "%s/rally-builder", data);
    else
        snprintf(out, n, "%s/.local/share/rally-builder", home ? home : ".");
#endif
}

int rb_write_private(const char *path, const void *p, size_t n)
{
    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0600);
    FILE *f = fd >= 0 ? fdopen(fd, "wb") : NULL;
    int ok;
    if (!f) {
        if (fd >= 0)
            close(fd);
        return 0;
    }
    ok = fwrite(p, 1, n, f) == n;
    ok = fclose(f) == 0 && ok;
    if (!ok)
        unlink(path);
    return ok;
}

int rb_copy_tree(const char *from, const char *to)
{
    struct stat st;
    DIR *d;
    struct dirent *e;
    int ok;
    if (stat(from, &st) != 0)
        return 0;
    if (!S_ISDIR(st.st_mode))
        return rb_copy_file(from, to) && chmod(to, st.st_mode & 0777) == 0;
    if (!rb_mkdirs(to) || !(d = opendir(from)))
        return 0;
    ok = 1;
    while (ok && (e = readdir(d)) != NULL) {
        char a[2048], b[2048];
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
            continue;
        rb_join(a, sizeof a, from, e->d_name);
        rb_join(b, sizeof b, to, e->d_name);
        ok = rb_copy_tree(a, b);
    }
    closedir(d);
    return ok;
}
#endif

/* ---- a folder's files ------------------------------------------------------------------------ */
static int by_name(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

static int walk(const char *dir, const char *rel, void (*fn)(void *, const char *, const char *), void *ctx)
{
    char *all, **list = NULL, *s;
    int n = names(dir, &all), i, ok = n >= 0;
    if (n > 0 && (list = malloc(sizeof *list * (size_t)n)) == NULL)
        ok = 0;
    for (i = 0, s = all; ok && i < n; i++, s += strlen(s) + 1)
        list[i] = s;
    if (ok && n > 0)
        qsort(list, (size_t)n, sizeof *list, by_name);
    for (i = 0; ok && i < n; i++) {
        char path[2048], sub[2048];
        rb_join(path, sizeof path, dir, list[i]);
        if (rel[0])
            rb_join(sub, sizeof sub, rel, list[i]);
        else
            snprintf(sub, sizeof sub, "%s", list[i]);
        if (rb_is_dir(path))
            ok = walk(path, sub, fn, ctx);
        else
            fn(ctx, path, sub);
    }
    free(list);
    free(all);
    return ok;
}

int rb_walk(const char *dir, void (*fn)(void *ctx, const char *path, const char *rel), void *ctx) { return walk(dir, "", fn, ctx); }

int rb_copy_file(const char *from, const char *to)
{
    size_t n;
    void *d = rb_read_file(from, &n);
    int ok = d && rb_write_file(to, d, n);
    free(d);
    return ok;
}

int rb_mkdirs(const char *path)
{
    char p[2048];
    size_t i, n;
    snprintf(p, sizeof p, "%s", path);
    n = strlen(p);
    for (i = 1; i < n; i++) {
        if (p[i] == '/' || p[i] == '\\') {
            char c = p[i];
#ifdef _WIN32
            if (i == 2 && p[1] == ':')
                continue;                       /* C:\ */
#endif
            p[i] = 0;
            if (!rb_is_dir(p) && !mkdir1(p))
                return 0;
            p[i] = c;
        }
    }
    return rb_is_dir(p) || mkdir1(p);
}

int rb_write_file(const char *path, const void *p, size_t n)
{
    FILE *f = rb_fopen(path, "wb");
    int ok;
    if (!f)
        return 0;
    ok = fwrite(p, 1, n, f) == n;
    return (fclose(f) == 0) & ok;
}

void *rb_read_file(const char *path, size_t *n)
{
    uint64_t sz = rb_file_size(path);
    FILE *f;
    void *p;
    if (!sz || sz > ((uint64_t)1 << 31) || !(f = rb_fopen(path, "rb")))
        return NULL;
    p = malloc((size_t)sz);
    if (p && fread(p, 1, (size_t)sz, f) != (size_t)sz) {
        free(p);
        p = NULL;
    }
    fclose(f);
    if (p && n)
        *n = (size_t)sz;
    return p;
}

/* ---- running a program --------------------------------------------------------------- */
/* the tail of a program's output kept for the error shown (what it said last is what failed) */
static void out_keep(char *out, size_t n, size_t *got, const char *p, size_t k)
{
    if (!out || n < 2)
        return;
    while (k > 0) {
        size_t room = n - 1 - *got, t = k < room ? k : room;
        if (!t) {                                       /* full: drop the older half */
            size_t half = *got / 2;
            memmove(out, out + half, *got - half);
            *got -= half;
            continue;
        }
        memcpy(out + *got, p, t);
        *got += t;
        p += t;
        k -= t;
    }
    out[*got] = 0;
}

#ifdef _WIN32
int rb_run(const char *exe, const char *const argv[], const char *cwd, const char *const env[], char *out, size_t n)
{
    wchar_t *wexe = wide(exe), *wcwd = cwd ? wide(cwd) : NULL, *cmd, *blk, *old, *q;
    size_t cl = 1, bl = 1, got = 0, i;
    SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE };
    HANDLE rd = NULL, wr = NULL, nul;
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    DWORD st = (DWORD)-1;
    int ok;
    if (out && n)
        out[0] = 0;
    for (i = 0; argv[i]; i++)
        cl += strlen(argv[i]) * 2 + 3;
    for (i = 0; env && env[i]; i++)
        bl += strlen(env[i]) * 2 + 2;
    old = GetEnvironmentStringsW();
    for (q = old; *q; q += wcslen(q) + 1)
        bl += wcslen(q) + 1;
    cmd = (wchar_t *)calloc(cl, sizeof(wchar_t));
    blk = (wchar_t *)calloc(bl, sizeof(wchar_t));
    if (!wexe || !cmd || !blk || !CreatePipe(&rd, &wr, &sa, 0)) {
        free(wexe); free(wcwd); free(cmd); free(blk);
        FreeEnvironmentStringsW(old);
        return -1;
    }
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    for (i = 0; argv[i]; i++) {                  /* (arguments of ours: no quote inside) */
        wchar_t *w = wide(argv[i]);
        if (w) {
            wcscat(cmd, i ? L" \"" : L"\"");
            wcscat(cmd, w);
            wcscat(cmd, L"\"");
            free(w);
        }
    }
    q = blk;
    for (i = 0; env && env[i]; i++) {            /* ours first, then the builder's own */
        wchar_t *w = wide(env[i]);
        if (w) {
            wcscpy(q, w);
            q += wcslen(w) + 1;
            free(w);
        }
    }
    {
        wchar_t *s;
        for (s = old; *s; s += wcslen(s) + 1) {
            wcscpy(q, s);
            q += wcslen(s) + 1;
        }
    }
    FreeEnvironmentStringsW(old);
    nul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, NULL);
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = nul;
    si.hStdOutput = wr;
    si.hStdError = wr;
    ok = CreateProcessW(wexe, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT, blk, wcwd, &si, &pi);
    CloseHandle(wr);
    if (nul != INVALID_HANDLE_VALUE)
        CloseHandle(nul);
    if (ok) {
        char buf[1024];
        DWORD k;
        CloseHandle(pi.hThread);
        while (ReadFile(rd, buf, sizeof buf, &k, NULL) && k > 0)
            out_keep(out, n, &got, buf, k);
        WaitForSingleObject(pi.hProcess, INFINITE);
        if (!GetExitCodeProcess(pi.hProcess, &st))
            st = (DWORD)-1;
        CloseHandle(pi.hProcess);
    }
    CloseHandle(rd);
    free(wexe); free(wcwd); free(cmd); free(blk);
    return ok ? (int)st : -1;
}
#else
#include <sys/wait.h>
extern char **environ;

int rb_run(const char *exe, const char *const argv[], const char *cwd, const char *const env[], char *out, size_t n)
{
    int fd[2], st = 0, ne = 0, no = 0, i;
    size_t got = 0;
    char **envp;
    pid_t pid;
    if (out && n)
        out[0] = 0;
    for (i = 0; env && env[i]; i++)
        ne++;
    while (environ && environ[no])
        no++;
    if (!(envp = (char **)calloc((size_t)(ne + no + 1), sizeof *envp)) || pipe(fd) != 0) {
        free(envp);
        return -1;
    }
    for (i = 0; i < ne; i++)
        envp[i] = (char *)env[i];                /* (first: the program's getenv finds ours) */
    for (i = 0; i < no; i++)
        envp[ne + i] = environ[i];
    pid = fork();
    if (pid == 0) {                              /* only calls fork-safe: chdir, dup2, execve */
        if (cwd && chdir(cwd) != 0)
            _exit(126);
        dup2(fd[1], 1);
        dup2(fd[1], 2);
        close(fd[0]);
        close(fd[1]);
        execve(exe, (char *const *)argv, envp);
        _exit(127);
    }
    close(fd[1]);
    if (pid > 0) {
        char buf[1024];
        ssize_t k;
        while ((k = read(fd[0], buf, sizeof buf)) > 0)
            out_keep(out, n, &got, buf, (size_t)k);
        close(fd[0]);
        if (waitpid(pid, &st, 0) < 0)
            st = -1;
        else
            st = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
    } else {
        close(fd[0]);
        st = -1;
    }
    free(envp);
    return st;
}
#endif
