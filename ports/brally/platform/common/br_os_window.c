/* br_os_window.c: the game's window, the host's events and the calls
 * waiting to run on the main loop (br_os.h).
 *
 * Host events (platform/host) -- focus, typed characters, close -- and what
 * the game defers to itself (a chat line from the network, the CD ending)
 * and the timers it sets all become calls on one queue; the main loop runs
 * them one at a time, between frames, never inside whatever the game was
 * doing when the event came. The keyboard and the mouse are state the game
 * reads (br_os_key_*, g_plat_dik, plat_mouse_*); they queue nothing. */
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "plat.h"
#include "br_os.h"

/* ---- the window ------------------------------------------------------------------ */
typedef struct pwnd {
    int visible;
} pwnd;

static pwnd         s_wnd;
static pwnd        *s_main;
static BrOsHandlers s_h;
static int          s_active;

void *plat_main_window(void) { return s_main; }

/* the host's mouse positions come in the units of the size its window was
 * opened at (host.h: the whole window that size), whatever the game's
 * resolution is now (plat_pointer_to_game) */
static int s_unit_w = 640, s_unit_h = 480;

void plat_pointer_units(int *w, int *h)
{
    *w = s_unit_w;
    *h = s_unit_h;
}

/* the game's window: w x h, its events to h; the window, or NULL */
void *br_os_window_open(int cx, int cy, const char *title, const BrOsHandlers *h)
{
    if (s_main)
        return s_main;
    s_main = &s_wnd;
    if (h)
        s_h = *h;
    s_unit_w = cx > 0 ? cx : 640;
    s_unit_h = cy > 0 ? cy : 480;
    host_window_open(s_unit_w, s_unit_h, title);
    host_window_lock_aspect(1);
    return s_main;
}

/* ---- the queue --------------------------------------------------------------------- */
typedef struct qent {
    br_os_call fn;
    uintptr_t  a;
    intptr_t   b;
} qent;
#define QN 512
static qent s_q[QN];
static int s_qh, s_qt;
static int s_quit = -1;
static host_mutex *s_qm;

static void qinit(void)
{
    if (!s_qm)
        s_qm = host_mutex_new();
}

static int qempty(void) { return s_qh == s_qt; }

static void qpush(br_os_call fn, uintptr_t a, intptr_t b)
{
    int n;
    qinit();
    host_mutex_lock(s_qm);
    n = (s_qt + 1) % QN;
    if (n != s_qh) {          /* full: the call is lost */
        s_q[s_qt].fn = fn;
        s_q[s_qt].a = a;
        s_q[s_qt].b = b;
        s_qt = n;
    }
    host_mutex_unlock(s_qm);
}

void br_os_defer(br_os_call fn, uintptr_t a, intptr_t b)
{
    if (fn)
        qpush(fn, a, b);
}

void br_os_quit(int code) { s_quit = code; }
int  br_os_quit_asked(void) { return s_quit >= 0; }

/* ---- timers -------------------------------------------------------------------------- */
/* a timer calls its function every ms milliseconds; set again, it starts over */
typedef struct ptimer { br_os_call fn; uint32_t ms; uint32_t due; int live; } ptimer;
static ptimer s_timer[16];

void br_os_every(br_os_call fn, uint32_t ms)
{
    int i, free_ = -1;
    for (i = 0; i < 16; i++) {
        if (s_timer[i].live && s_timer[i].fn == fn)
            break;
        if (!s_timer[i].live && free_ < 0)
            free_ = i;
    }
    if (i == 16)
        i = free_;
    if (i < 0)
        return;
    s_timer[i].fn = fn;
    s_timer[i].ms = ms;
    s_timer[i].due = plat_time_ms() + ms;
    s_timer[i].live = 1;
}

void br_os_every_stop(br_os_call fn)
{
    int i;
    for (i = 0; i < 16; i++)
        if (s_timer[i].live && s_timer[i].fn == fn)
            s_timer[i].live = 0;
}

static void timers(void)
{
    uint32_t now = plat_time_ms();
    int i;
    for (i = 0; i < 16; i++) {
        ptimer *t = &s_timer[i];
        if (t->live && (int32_t)(now - t->due) >= 0) {
            t->due = now + t->ms;
            qpush(t->fn, 0, 0);
        }
    }
}

/* A scripted run owns the input: the desktop pointer passing over the window
 * would steer the game's cursor away from the script's, and another window
 * taking the focus would park the game in br_os_idle. */
static int scripted(void)
{
    static int on = -1;
    if (on < 0)
        on = getenv("BR_SCRIPT") != NULL;
    return on;
}

/* ---- keys ----------------------------------------------------------------------------- */
static uint8_t s_key[256];        /* bit 7 down, bit 0 pressed since the last query */

/* a key by the game's key number (the Windows virtual keys) */
int br_os_key_held(int vk)
{
    return (s_key[vk & 0xFF] & 0x80) != 0;
}

/* went down since last asked (asking clears it) */
int br_os_key_pressed(int vk)
{
    int r;
    vk &= 0xFF;
    r = s_key[vk] & 1;
    s_key[vk] &= 0x80;
    return r;
}

/* the keyboard by scan code (br_in.c reads it) */
uint8_t g_plat_dik[256];

/* ---- host events -> calls ---------------------------------------------------------------- */
static void call_focus(uintptr_t a, intptr_t b)
{
    (void)b;
    if (s_h.focus)
        s_h.focus((int)a);
}

static void call_character(uintptr_t a, intptr_t b)
{
    (void)b;
    if (s_h.character)
        s_h.character((uint32_t)a);
}

static void call_cd_ended(uintptr_t a, intptr_t b)
{
    (void)a;
    if (s_h.cd_ended)
        s_h.cd_ended((int)b);
}

static void call_ear_cd(uintptr_t a, intptr_t b)
{
    (void)b;
    if (s_h.ear_cd)
        s_h.ear_cd((int)a);
}

/* the CD music ended (cdaudio.c), and an EAR event finished (ear.c) */
void br_os_cd_ended(int device) { qpush(call_cd_ended, 1, device); }
void br_os_ear_cd(int event) { qpush(call_ear_cd, (uintptr_t)event, 0); }

void plat_deliver(const host_event *e)
{
    host_event ev = *e;
    switch (ev.type) {
    case HOST_EV_KEY:
        if (ev.vk > 0 && ev.vk < 256)
            s_key[ev.vk] = ev.down ? (uint8_t)(0x80 | 1 | s_key[ev.vk]) : 0;
        if (ev.scan > 0 && ev.scan < 256)
            g_plat_dik[ev.scan] = ev.down ? 0x80 : 0;
        break;
    case HOST_EV_CHAR:
        if (s_main)
            qpush(call_character, (uintptr_t)ev.ch, 0);
        break;
    case HOST_EV_MOUSE:
        if (scripted())
            break;
        /* the game reads the mouse as a device: its cursor is steered to
         * the pointer (plat_mouse_abs), and the left button */
        plat_pointer_to_game(&ev.x, &ev.y);
        plat_mouse_abs(ev.x, ev.y);
        plat_mouse_button(ev.buttons & 1);
        break;
    case HOST_EV_FOCUS:
        if (scripted())
            break;
        s_active = ev.down;
        if (s_main)
            qpush(call_focus, (uintptr_t)(ev.down ? 1 : 0), 0);
        break;
    case HOST_EV_CLOSE:
        br_os_quit(0);
        break;
    }
}

void plat_pump(uint32_t wait_ms)
{
    host_event ev;
    uint32_t w = wait_ms;
    if (w && plat_vclock_main()) {       /* virtual time: the wait costs its length */
        plat_vclock_advance((uint64_t)w * 1000u);
        w = 0;
    }
    while (host_poll_event(&ev, w)) {
        w = 0;
        plat_deliver(&ev);
    }
    timers();
    plat_cd_poll();
}

/* shown: the window is the active one and has the keyboard */
void br_os_window_show(void)
{
    if (!s_main || s_main->visible)
        return;
    s_main->visible = 1;
    s_active = 1;
    if (s_h.focus)
        s_h.focus(1);
}

int br_os_poll(void)
{
    qent e;
    plat_pump(0);
    qinit();
    host_mutex_lock(s_qm);
    if (qempty()) {
        host_mutex_unlock(s_qm);
        return 0;
    }
    e = s_q[s_qh];
    s_qh = (s_qh + 1) % QN;
    host_mutex_unlock(s_qm);
    e.fn(e.a, e.b);
    return 1;
}

/* waits until a call is queued or the game is asked to quit */
void br_os_idle(void)
{
    while (qempty() && s_quit < 0)
        plat_pump(5);
}

/* ---- message boxes ---------------------------------------------------------------------------- */
int br_os_message_box(const char *text, const char *caption)
{
    host_message_box(text, caption);
    return 1;
}
