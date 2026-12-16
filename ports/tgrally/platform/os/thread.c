/* thread.c: the game's run: its host thread, the display's retrace, the
 * clock and the mixer's tick (tgr_os.h).
 *
 * The game runs on one host thread of its own, calling its frame, input and
 * drawing steps directly; the host's own thread keeps the window and the
 * keyboard.  The display has a thread of its own too: 60 times a second (50 in
 * Europe) it shows the finished frame and lets the game's wait for the retrace
 * go.  The mixer is a third, woken every tick the game sets.  The clock is the
 * host's: tgr_clock counts 46.875 MHz ticks since the start, and while the
 * window is in the background it stands still. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "host.h"
#include "plat.h"

#define TICKS_HZ 46875000ull
#if TGR_REGION_EUR
#define VI_HZ 50                    /* Europe's PAL console retraces 50 times a second */
#else
#define VI_HZ 60
#endif

static host_mutex *G;               /* the clock's pause, the retrace, the input */
static host_cond *s_changed;        /* a retrace came, or the run ended */
static uint64_t s_t0;               /* host ns at tick 0, moved on while paused */
static uint64_t s_stopped;          /* host ns when the clock stopped, while it is stopped */
static int s_stopped_on;
static volatile uint32_t s_frame;   /* retraces so far */
static uint32_t s_seen;             /* the retrace the game last waited for */
static int s_finished;

volatile int tgr_paused;            /* set by the host loop while the window is not in front */

/* the clock: host time, in the N64 counter's ticks; the window in the
 * background stops it, and it goes on from where it stopped */
static uint64_t now_ticks(void)
{
    uint64_t h = host_ticks_ns(), ns;
    host_mutex_lock(G);
    if (tgr_paused) {
        if (!s_stopped_on) {
            s_stopped_on = 1;
            s_stopped = h;
        }
        h = s_stopped;
    } else if (s_stopped_on) {
        s_t0 += h - s_stopped;
        s_stopped_on = 0;
    }
    ns = h - s_t0;
    host_mutex_unlock(G);
    return ns / 1000000000ull * TICKS_HZ + ns % 1000000000ull * TICKS_HZ / 1000000000ull;
}

uint64_t tgr_count(void) { return now_ticks(); }
uint32_t tgr_frame(void) { return s_frame; }
uint32_t tgr_clock(void) { return (uint32_t)now_ticks(); }

/* TGR_STATS: once a second of retraces, how they kept time and what reached
 * the window: retraces and frames finished, the worst gap between retraces,
 * the time spent presenting, and the audio the host has buffered */
extern uint32_t tgr_rcp_frames;
extern uint64_t tgr_rcp_end_ns, tgr_rcp_end_max_ns;
/* frames the screen actually showed, counted by a renderer that is told
 * (render/metal: the drawable's presented time); -1 by one that is not */
volatile int tgr_frames_shown = -1;
int tgr_audio_buffered_ms(void);

static void stats(void)
{
    static int on = -1;
    static uint64_t t0, last, worst;
    static uint32_t f0, r0;
    static int s0;
    uint64_t now;
    if (on < 0)
        on = getenv("TGR_STATS") != NULL;
    if (!on)
        return;
    now = host_ticks_ns();
    if (last && now - last > worst)
        worst = now - last;
    last = now;
    if (!t0) {
        t0 = now;
        f0 = s_frame;
        r0 = tgr_rcp_frames;
        s0 = tgr_frames_shown;
        return;
    }
    if (s_frame - f0 >= 60) {
        uint32_t frames = tgr_rcp_frames - r0;
        int shown = tgr_frames_shown;
        char sh[32] = "";
        if (shown >= 0)
            snprintf(sh, sizeof sh, " (%d shown)", shown - s0);
        fprintf(stderr, "stats: %u retraces in %.3f s, %u frames%s, worst gap %.1f ms, present %.2f ms avg %.1f max, audio %d ms\n",
                s_frame - f0, (now - t0) / 1e9, frames, sh, worst / 1e6,
                frames ? tgr_rcp_end_ns / 1e6 / frames : 0.0, tgr_rcp_end_max_ns / 1e6, tgr_audio_buffered_ms());
        s0 = shown;
        t0 = now;
        f0 = s_frame;
        r0 = tgr_rcp_frames;
        worst = 0;
        tgr_rcp_end_ns = tgr_rcp_end_max_ns = 0;
    }
}

/* the input's lock: the host's thread sets the keys the game thread reads */
void tgr_os_lock(void)   { host_mutex_lock(G); }
void tgr_os_unlock(void) { host_mutex_unlock(G); }

/* ---- the display's thread: the retrace ---------------------------------------- */
static void retrace(void)
{
    s_frame++;
    tgr_gfx_present();                          /* the finished frame shown */
    stats();
    host_mutex_lock(G);
    if (g_tgr.frames && s_frame >= (uint32_t)g_tgr.frames)
        s_finished = 1;
    host_cond_broadcast(s_changed);
    host_mutex_unlock(G);
}

static void *vsync_main(void *v)
{
    (void)v;
    host_thread_interactive();
    while (!s_finished) {
        uint64_t next = (uint64_t)(s_frame + 1) * TICKS_HZ / VI_HZ, now = now_ticks();
        if (tgr_paused) {
            host_sleep_ms(10);                  /* in the background: time stands still */
            continue;
        }
        if (now > next + TICKS_HZ / 5) {
            /* fell behind by more than 200 ms (the host stalled): time stood
               still meanwhile, rather than racing to catch up */
            host_mutex_lock(G);
            s_t0 += (now - next) * 1000000000ull / TICKS_HZ;
            host_mutex_unlock(G);
            continue;
        }
        if (now < next) {
            uint32_t ms = (uint32_t)((next - now) * 1000ull / TICKS_HZ);
            if (ms > 1)
                host_sleep_ms(ms - 1);          /* to within a millisecond, */
            else
                while (now_ticks() < next && !tgr_paused)   /* then waited out exactly */
                    ;
            continue;
        }
        retrace();
    }
    return NULL;
}

/* the game waits for the next retrace; one that came while it was busy is
 * waiting for it (at most one: a retrace the game missed is gone) */
void tgr_retrace_wait(void)
{
    host_mutex_lock(G);
    while (s_finished || s_seen == s_frame)     /* a finished run holds the game here */
        host_cond_wait(s_changed, G, 0xFFFFFFFFu);
    s_seen = s_frame;
    host_mutex_unlock(G);
}

/* ---- the mixer's tick ---------------------------------------------------------- */
static uint64_t s_tick_len, s_tick_t0, s_tick_done;
static void (*s_mixer)(void *);

/* the mixer's period, counted from now */
void tgr_audio_tick(uint32_t usec)
{
    s_tick_len = (uint64_t)usec * TICKS_HZ / 1000000ull;
    s_tick_t0 = now_ticks();
    s_tick_done = 0;
}

/* the mixer's next tick: the one it is owed, at once; if it ran more than two
 * ticks late, the others are gone */
void tgr_audio_wait(void)
{
    for (;;) {
        uint64_t now = now_ticks(), owed = (now - s_tick_t0) / s_tick_len, at;
        uint32_t ms;
        if (owed > s_tick_done + 2)
            s_tick_done = owed - 2;
        if (owed > s_tick_done) {
            s_tick_done++;
            return;
        }
        at = s_tick_t0 + (s_tick_done + 1) * s_tick_len;
        ms = (uint32_t)((at - now) * 1000ull / TICKS_HZ);
        host_sleep_ms(ms ? ms : 1);
    }
}

static void *audio_main(void *v)
{
    (void)v;
    host_thread_interactive();
    s_mixer(NULL);
    fprintf(stderr, "tgr: the mixer returned\n");
    abort();
}

void tgr_audio_start(void (*mixer)(void *))
{
    s_mixer = mixer;
    host_thread_start(audio_main, NULL);
}

/* ---- the run ------------------------------------------------------------------- */
static void (*s_boot)(void);

static void *game_main(void *v)
{
    (void)v;
    host_thread_interactive();
    s_boot();
    fprintf(stderr, "tgr: the game returned\n");
    abort();
}

/* the game on a host thread of its own, and the display's */
void tgr_os_start(void (*boot)(void))
{
    G = host_mutex_new();
    s_changed = host_cond_new();
    s_boot = boot;
    s_t0 = host_ticks_ns();
    host_thread_start(vsync_main, NULL);
    host_thread_start(game_main, NULL);
}

/* 1 once the run is over (--frames reached) */
int tgr_os_finished(void)
{
    return s_finished;
}

void tgr_os_wait(void)
{
    host_mutex_lock(G);
    while (!s_finished)
        host_cond_wait(s_changed, G, 0xFFFFFFFFu);
    host_mutex_unlock(G);
}
