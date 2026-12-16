/* br_os.c: what the game asks of the system (br_os.h) -- its threads,
 * events and mutexes, its locks, the clock, sleeping, debug output and the
 * few facts it reads about the machine.
 *
 * Every waitable object shares one lock and one condition: a state change
 * wakes every waiter, and each re-checks what it waits for. The game waits
 * on a handful of objects at a time, so this is simple and enough. */
#include <ctype.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "plat.h"
#include "br_os.h"

int g_plat_log;

/* ---- mutexes, signals and threads ----------------------------------------------- */
/* Every one shares one lock and one condition: a state change wakes every
 * waiter, and each re-checks what it waits for.  The game waits on a handful
 * of them at a time, so this is simple and enough.
 *
 * A handle is a small number (the object's place in a table, plus one),
 * carried in a pointer-sized value: the game keeps them in fields of its
 * records that are 32 bits wide in some records and pointers in others, so a
 * real pointer would not fit every one.  A freed object's number is not
 * handed out again, so a stale handle finds nothing. */
enum { K_SIGNAL = 0x4B45, K_MUTEX, K_THREAD };

typedef struct kobj {
    int        type;
    int        signaled;       /* signal: set; thread: finished */
    uintptr_t  owner;          /* mutex: owning thread, 0 = free */
    int        depth;          /* mutex: recursion */
    uint32_t (*fn)(void *);    /* thread */
    void      *arg;
} kobj;

static host_mutex *s_k;
static host_cond  *s_kc;

static void kinit(void)
{
    if (!s_k) {
        s_k = host_mutex_new();
        s_kc = host_cond_new();
    }
}

#define KMAX 4096
static kobj *s_ktab[KMAX];
static int   s_kn;

static kobj *knew(int type)
{
    kobj *o = (kobj *)calloc(1, sizeof *o);
    kinit();
    o->type = type;
    return o;
}

static void *khandle(kobj *o)
{
    int i;
    host_mutex_lock(s_k);
    i = s_kn < KMAX ? s_kn++ : -1;
    if (i >= 0)
        s_ktab[i] = o;
    host_mutex_unlock(s_k);
    if (i < 0) {
        free(o);
        return NULL;
    }
    return (void *)(uintptr_t)(i + 1);
}

static kobj *kget(void *h)
{
    uintptr_t v = (uintptr_t)h;
    if (v == 0 || v > (uintptr_t)s_kn)
        return NULL;
    return s_ktab[v - 1];
}

static void kfree(void *h)
{
    kobj *o = kget(h);
    if (!o)
        return;
    host_mutex_lock(s_k);
    s_ktab[(uintptr_t)h - 1] = NULL;
    host_mutex_unlock(s_k);
    if (o->type != K_THREAD)       /* (a running thread still uses its own) */
        free(o);
}

BrSignal br_signal_new(void) { return khandle(knew(K_SIGNAL)); }

BrMutex br_mutex_new(void) { return khandle(knew(K_MUTEX)); }

void br_signal_set(BrSignal h)
{
    kobj *o;
    plat_vclock_import();
    o = kget(h);
    if (!o || o->type != K_SIGNAL)
        return;
    host_mutex_lock(s_k);
    o->signaled = 1;
    host_cond_broadcast(s_kc);
    host_mutex_unlock(s_k);
}

void br_mutex_unlock(BrMutex h)
{
    kobj *o;
    plat_vclock_import();
    o = kget(h);
    if (!o || o->type != K_MUTEX)
        return;
    host_mutex_lock(s_k);
    if (o->owner == host_thread_self() && o->depth > 0) {
        if (--o->depth == 0)
            o->owner = 0;
        host_cond_broadcast(s_kc);
    }
    host_mutex_unlock(s_k);
}

/* can this thread take o now (and if so, take it) -- under s_k */
static int ktake(kobj *o, int take)
{
    uintptr_t self = host_thread_self();
    if (!o)
        return 0;
    switch (o->type) {
    case K_SIGNAL:               /* taking a signal clears it */
        if (!o->signaled)
            return 0;
        if (take)
            o->signaled = 0;
        return 1;
    case K_MUTEX:
        if (o->owner != 0 && o->owner != self)
            return 0;
        if (take) {
            o->owner = self;
            o->depth++;
        }
        return 1;
    case K_THREAD:
        return o->signaled;
    }
    return 0;
}

/* wait until one of h[0..n) can be taken (all of them, when all) and take it:
 * the index taken, or -1 when a handle is no object */
static int kwait(int n, void *const *h, int all)
{
    int i, r = -1;
    plat_vclock_import();
    kinit();
    for (i = 0; i < n; i++) {
        kobj *o = kget(h[i]);
        if (!o)
            return -1;
    }
    host_mutex_lock(s_k);
    for (;;) {
        if (all) {
            for (i = 0; i < n && ktake(kget(h[i]), 0); i++)
                ;
            if (i == n) {
                for (i = 0; i < n; i++)
                    ktake(kget(h[i]), 1);
                r = 0;
                break;
            }
        } else {
            for (i = 0; i < n; i++)
                if (ktake(kget(h[i]), 1))
                    break;
            if (i < n) {
                r = i;
                break;
            }
        }
        host_cond_wait(s_kc, s_k, 0xFFFFFFFFu);
    }
    host_mutex_unlock(s_k);
    return r;
}

void br_mutex_lock(BrMutex m)
{
    void *h[1];
    h[0] = m;
    kwait(1, h, 0);
}

/* both at once: neither is held while the other is waited for */
void br_mutex_lock2(BrMutex a, BrMutex b)
{
    void *h[2];
    h[0] = a;
    h[1] = b;
    kwait(2, h, 1);
}

/* the mutex, unless quit is signalled first: 1 locked, 0 quit (not locked) */
int br_mutex_lock_unless(BrMutex m, BrSignal quit)
{
    void *h[2];
    h[0] = quit;
    h[1] = m;
    return kwait(2, h, 0) == 1;
}

/* waits for either signal and clears it: 0 the first, 1 the second */
int br_signal_wait2(BrSignal first, BrSignal second)
{
    void *h[2];
    int r;
    h[0] = first;
    h[1] = second;
    r = kwait(2, h, 0);
    return r == 0 ? 0 : 1;
}

void br_mutex_free(BrMutex m) { kfree(m); }
void br_signal_free(BrSignal s) { kfree(s); }

/* the thread object of the calling thread, for br_thread_exit */
static _Thread_local kobj *s_kself;

/* a thread finishing, by returning or by br_thread_exit: its handle signals */
static void kthread_done(kobj *o)
{
    host_mutex_lock(s_k);
    o->signaled = 1;
    host_cond_broadcast(s_kc);
    host_mutex_unlock(s_k);
}

static void *kthread_main(void *p)
{
    kobj *o = (kobj *)p;
    s_kself = o;
    o->fn(o->arg);
    kthread_done(o);
    return NULL;
}

BrThread br_thread_start(uint32_t (*fn)(void *), void *arg)
{
    kobj *o = knew(K_THREAD);
    o->fn = fn;
    o->arg = arg;
    if (!host_thread_start(kthread_main, o)) {
        free(o);
        return NULL;
    }
    return khandle(o);
}

void br_thread_exit(void)
{
    if (s_kself)
        kthread_done(s_kself);
    host_thread_exit();
}

/* waits for the thread to finish */
void br_thread_join(BrThread t)
{
    void *h[1];
    h[0] = t;
    kwait(1, h, 0);
}

/* a thread's handle lets go (the thread's own object stays until it ends) */
void br_thread_free(BrThread t)
{
    kobj *o = kget(t);
    if (o) {
        host_mutex_lock(s_k);
        s_ktab[(uintptr_t)t - 1] = NULL;
        host_mutex_unlock(s_k);
    }
}

void br_os_sleep(uint32_t ms)
{
    plat_pump(0);
    if (plat_vclock_main())
        plat_vclock_advance((uint64_t)ms * 1000u);
    else
        host_sleep_ms(ms);
}

/* ---- critical sections ------------------------------------------------------------ */
/* a lock the game keeps in a block of its own (its first pointer holds it) */
void br_os_lock_init(void *cs) { *(host_mutex **)cs = host_mutex_new(); }
void br_os_lock_free(void *cs)
{
    host_mutex_free(*(host_mutex **)cs);
    *(host_mutex **)cs = NULL;
}
void br_os_lock(void *cs) { host_mutex_lock(*(host_mutex **)cs); }
void br_os_unlock(void *cs) { host_mutex_unlock(*(host_mutex **)cs); }

/* ---- time ------------------------------------------------------------------------------ */
/* BR_VCLOCK=ms: virtual time, kept the way the wasm lane keeps it
 * (ports/brally-wasm/wasm/host/host_win.c) so the two lanes run a script frame for
 * frame: a clock read on the main thread costs ms, br_os_sleep(n) there costs n
 * instead of sleeping, a message wait costs its wait; other threads read the
 * clock without moving it. The counter then runs at the wasm lane's 1 MHz
 * from its base, so a dump or a Glide log compares exactly. */
static _Thread_local int s_main_thread;
static int64_t  s_vtick = -1;
static uint64_t s_vus;

void plat_mark_main_thread(void) { s_main_thread = 1; }

int plat_vclock(void)
{
    if (s_vtick < 0) {
        const char *e = getenv("BR_VCLOCK");
        s_vtick = e ? (int64_t)(atof(e) * 1000.0) : 0;
    }
    return s_vtick != 0;
}

int plat_vclock_main(void) { return plat_vclock() && s_main_thread; }

void plat_vclock_advance(uint64_t us)
{
    if (plat_vclock_main()) {
        s_vus += us;
        plat_peersync(s_vus);
    }
}

/* BR_VCLOCK_IMPORTS: every call into the platform costs a tick too, as in
 * the brbox oracle (each import advances its clock 0.25 ms). Scripts
 * written against it -- the multiplayer pairs -- are timed by that clock; a
 * `peer` pair turns it on (script.c). Off, time moves only when read. */
static int s_vimports = -1;

void plat_vclock_imports(int on) { s_vimports = on; }

void plat_vclock_import(void)
{
    if (s_vimports < 0)
        s_vimports = getenv("BR_VCLOCK_IMPORTS") != NULL;
    if (s_vimports && plat_vclock_main())
        plat_vclock_advance((uint64_t)s_vtick);
}

/* ... and, as there, each frame costs 1/30 s on top: a machine that presents
 * exactly 30 frames a second (brbox_drive.py FRAME_MS) */
void plat_vclock_frame(void)
{
    static uint64_t frames;
    if (s_vimports < 0)
        s_vimports = getenv("BR_VCLOCK_IMPORTS") != NULL;
    if (s_vimports && plat_vclock_main()) {
        frames++;
        plat_vclock_advance(frames * 1000000u / 30u - (frames - 1) * 1000000u / 30u);
    }
}

static uint64_t vclock_read_us(void)
{
    plat_vclock_advance((uint64_t)s_vtick);
    return s_vus;
}

static uint64_t s_t0;
static uint64_t since_start(void)
{
    if (!s_t0)
        s_t0 = host_ticks_ns();
    return host_ticks_ns() - s_t0;
}

/* the performance counter at a PC-typical 1.193182 MHz, so values the game
 * keeps in 32 bits wrap no sooner than they did on the original */
#define PERF_HZ 1193182u
int64_t br_os_tick_hz(void)
{
    return plat_vclock() ? 1000000 : PERF_HZ;
}

int64_t br_os_ticks(void)
{
    uint64_t ns;
    if (plat_vclock())
        return (int64_t)(vclock_read_us() + 1000000u);
    ns = since_start();
    return (int64_t)(ns / 1000000000u * PERF_HZ + ns % 1000000000u * PERF_HZ / 1000000000u);
}

/* the clock as br_os_ms reads it, without spending a virtual tick: the
 * platform's own bookkeeping (timers, message stamps) is not a game read */
uint32_t plat_time_ms(void)
{
    if (plat_vclock())
        return (uint32_t)(s_vus / 1000u) + 1000u;
    return (uint32_t)(since_start() / 1000000u);
}

/* milliseconds since the start */
uint32_t br_os_ms(void)
{
    if (plat_vclock())
        return (uint32_t)(vclock_read_us() / 1000u) + 1000u;
    return (uint32_t)(since_start() / 1000000u);
}
/* whether the drive (1 = A:) is the CD drive with its disc in, and the disc's label */
int br_os_disc_in_drive(int drive, char *label, uint32_t n)
{
    if (drive != PLAT_CD_DRIVE)
        return 0;
    if (label && n)
        snprintf(label, n, "%s", PLAT_CD_LABEL);
    return 1;
}

/* the player's name: the host user's */
int br_os_user_name(char *out, uint32_t *n)
{
    const char *u = getenv("USER");
    if (!u)
        u = "Player";
    if (!out || !n || *n <= strlen(u))
        return 0;
    strcpy(out, u);
    *n = (uint32_t)strlen(u) + 1;
    return 1;
}


void br_os_debug(const char *s) { PLOG("%s", s ? s : ""); }
int  br_os_strlen(const char *s) { return s ? (int)strlen(s) : 0; }
